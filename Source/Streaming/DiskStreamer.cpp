#include "DiskStreamer.h"
#include "ReaderPool.h"

namespace kumdrums
{

//==============================================================================
class DiskStreamer::Worker final : public juce::Thread
{
public:
    Worker (DiskStreamer& o, int workerIndex, int workerStride)
        : juce::Thread ("KumDrums Disk " + juce::String (workerIndex)),
          owner (o),
          index (workerIndex),
          stride (workerStride),
          readers (o.config.maxOpenFilesPerThread),
          channelPointers ((size_t) o.config.maxChannels, nullptr)
    {
    }

    ~Worker() override { stopThread (4000); }

    void run() override
    {
        while (! threadShouldExit())
        {
            if (! servicePass())
                wait (owner.config.idleWaitMs);
        }

        readers.clear();
    }

private:
    /** One chunk per slot per pass, so every voice is refilled fairly. */
    bool servicePass()
    {
        bool didWork = false;
        const int numSlots = (int) owner.slots.size();

        for (int i = index; i < numSlots && ! threadShouldExit(); i += stride)
            didWork |= service (*owner.slots[(size_t) i]);

        return didWork;
    }

    bool service (Slot& slot)
    {
        const int state = slot.state.load (std::memory_order_acquire);

        if (state == Released)
        {
            slot.source = nullptr;
            slot.state.store (Free, std::memory_order_release);
            return false;
        }

        if (state != Active)
            return false;

        auto& ring = slot.ring;
        const int64_t writePos  = ring.getWritePosition();
        const int64_t remaining = slot.endFrame - writePos;

        if (remaining <= 0)
            return false;   // whole file already delivered

        const int chunk     = owner.config.chunkFrames;
        const int freeSpace = ring.getFreeSpace();

        // Wait for room for a full chunk (or the final, shorter one) so disk
        // reads stay large and sequential.
        if ((int64_t) freeSpace < std::min<int64_t> (chunk, remaining))
            return false;

        const int numFrames = (int) std::min<int64_t> ({ (int64_t) freeSpace, (int64_t) chunk, remaining });
        const auto& source  = *slot.source;
        const int numChans  = std::min (source.getNumChannels(), ring.getNumChannels());
        auto* reader        = readers.get (source);

        const auto region = ring.prepareWrite (numFrames);
        int64_t filePos = writePos;

        for (auto span : { region.first, region.second })
        {
            if (span.length <= 0)
                continue;

            for (int ch = 0; ch < numChans; ++ch)
                channelPointers[(size_t) ch] = ring.getChannelStorage (ch) + span.offset;

            const bool ok = reader != nullptr
                         && reader->read (channelPointers.data(), numChans, filePos, span.length);

            if (! ok)
            {
                for (int ch = 0; ch < numChans; ++ch)
                    juce::FloatVectorOperations::clear (channelPointers[(size_t) ch], span.length);

                owner.readErrors.fetch_add (1, std::memory_order_relaxed);
            }

            filePos += span.length;
        }

        ring.commitWrite (numFrames);
        owner.framesRead.fetch_add ((uint64_t) numFrames, std::memory_order_relaxed);
        return true;
    }

    DiskStreamer& owner;
    const int index, stride;
    ReaderPool readers;
    std::vector<float*> channelPointers;
};

//==============================================================================
DiskStreamer::DiskStreamer() = default;

DiskStreamer::~DiskStreamer()
{
    release();
}

void DiskStreamer::prepare (const StreamerConfig& newConfig)
{
    release();

    config = newConfig;
    config.numSlots    = juce::jmax (1, config.numSlots);
    config.maxChannels = juce::jmax (1, config.maxChannels);
    config.numThreads  = juce::jlimit (1, config.numSlots, config.numThreads);
    config.idleWaitMs  = juce::jmax (1, config.idleWaitMs);

    slots.reserve ((size_t) config.numSlots);

    for (int i = 0; i < config.numSlots; ++i)
    {
        auto slot = std::make_unique<Slot>();
        slot->ring.allocate (config.maxChannels, config.ringFrames);
        slots.push_back (std::move (slot));
    }

    // A chunk can never be larger than the ring.
    config.ringFrames  = slots.front()->ring.getCapacity();
    config.chunkFrames = juce::jlimit (64, config.ringFrames, config.chunkFrames);

    for (int i = 0; i < config.numThreads; ++i)
    {
        workers.push_back (std::make_unique<Worker> (*this, i, config.numThreads));
        workers.back()->startThread (juce::Thread::Priority::high);
    }
}

void DiskStreamer::release()
{
    for (auto& w : workers)
        w->signalThreadShouldExit();

    workers.clear();   // joins each thread
    slots.clear();
    searchHint = 0;
    openStreams.store (0);
}

StreamHandle DiskStreamer::open (const SampleSource& source, int64_t startFrame) noexcept
{
    const int numSlots = (int) slots.size();

    if (numSlots == 0 || source.getNumChannels() > config.maxChannels)
    {
        starvations.fetch_add (1, std::memory_order_relaxed);
        return {};
    }

    for (int n = 0; n < numSlots; ++n)
    {
        const int i = (searchHint + n) % numSlots;
        auto& slot = *slots[(size_t) i];

        if (slot.state.load (std::memory_order_acquire) != Free)
            continue;

        // The worker never touches a Free slot, so these plain writes are safe.
        // The release-store below publishes them.
        slot.source   = &source;
        slot.endFrame = source.getLengthInFrames();
        slot.ring.reset (std::max<int64_t> (source.getHeadLength(), startFrame));
        ++slot.generation;
        slot.state.store (Active, std::memory_order_release);

        searchHint = (i + 1) % numSlots;
        openStreams.fetch_add (1, std::memory_order_relaxed);
        return { i, slot.generation };
    }

    starvations.fetch_add (1, std::memory_order_relaxed);
    return {};
}

void DiskStreamer::close (StreamHandle& handle) noexcept
{
    if (auto* ring = getRing (handle))
    {
        juce::ignoreUnused (ring);
        slots[(size_t) handle.slot]->state.store (Released, std::memory_order_release);
        openStreams.fetch_sub (1, std::memory_order_relaxed);
    }

    handle = {};
}

StreamRing* DiskStreamer::getRing (const StreamHandle& handle) noexcept
{
    if (! juce::isPositiveAndBelow (handle.slot, (int) slots.size()))
        return nullptr;

    auto& slot = *slots[(size_t) handle.slot];

    if (slot.generation != handle.generation
        || slot.state.load (std::memory_order_relaxed) != Active)
        return nullptr;

    return &slot.ring;
}

} // namespace kumdrums
