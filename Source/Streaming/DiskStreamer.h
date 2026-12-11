#pragma once

#include "StreamRing.h"
#include "SampleSource.h"

#include <atomic>
#include <memory>
#include <vector>

namespace kumdrums
{

struct StreamerConfig
{
    int numSlots              = 128;    // max simultaneous streamed voices
    int maxChannels           = 2;      // channels per slot (use SamplePool::getMaxChannels())
    int ringFrames            = 16384;  // per slot, rounded up to a power of two
    int chunkFrames           = 4096;   // frames per disk read
    int numThreads            = 2;      // disk worker threads
    int maxOpenFilesPerThread = 64;
    int idleWaitMs            = 1;      // worker sleep when there is nothing to do
};

/** Ticket the audio thread gets from DiskStreamer::open(). */
struct StreamHandle
{
    int slot = -1;
    uint32_t generation = 0;
    bool isValid() const noexcept { return slot >= 0; }
};

/**
    Real-time disk streaming engine.

    A fixed pool of slots, each with its own StreamRing. The audio thread
    claims a slot when a voice starts; disk workers fill the ring with the
    frames that come after the source's preloaded head.

    Slot state machine (one owner per transition, no locks):

        Free  --(audio: open)-->  Active  --(audio: close)-->  Released
          ^                                                       |
          +-------------------(disk worker: recycle)--------------+

    - Only the audio thread moves Free -> Active and Active -> Released.
    - Only the slot's disk worker moves Released -> Free, so it never recycles
      a slot it is still writing to.
    - Slot i is always served by worker (i % numThreads): one producer per ring.

    Thread rules:
    - prepare() / release(): message or loader thread, with audio stopped.
    - open() / close() / getRing() / reportUnderrun(): audio thread only.
    - stats getters: any thread.
*/
class DiskStreamer
{
public:
    DiskStreamer();
    ~DiskStreamer();

    /** Allocates slots and starts the workers. No streams may be open. */
    void prepare (const StreamerConfig& config);

    /** Stops the workers and frees memory. */
    void release();

    bool isPrepared() const noexcept { return ! slots.empty(); }
    const StreamerConfig& getConfig() const noexcept { return config; }

    //==========================================================================
    // Audio thread

    /** Starts streaming the source from max(head length, startFrame).
        Returns an invalid handle if no slot is free or the source has too
        many channels. */
    StreamHandle open (const SampleSource& source, int64_t startFrame = 0) noexcept;

    /** Gives the slot back. The handle is invalidated. */
    void close (StreamHandle& handle) noexcept;

    /** The slot's ring, or nullptr if the handle is stale. */
    StreamRing* getRing (const StreamHandle& handle) noexcept;

    void reportUnderrun() noexcept { underruns.fetch_add (1, std::memory_order_relaxed); }

    //==========================================================================
    // Stats (any thread)

    int getNumOpenStreams() const noexcept     { return openStreams.load (std::memory_order_relaxed); }
    uint64_t getUnderrunCount() const noexcept { return underruns.load (std::memory_order_relaxed); }
    uint64_t getStarvationCount() const noexcept { return starvations.load (std::memory_order_relaxed); }
    uint64_t getReadErrorCount() const noexcept { return readErrors.load (std::memory_order_relaxed); }
    uint64_t getFramesRead() const noexcept    { return framesRead.load (std::memory_order_relaxed); }

private:
    enum State : int { Free = 0, Active = 1, Released = 2 };

    struct Slot
    {
        std::atomic<int> state { Free };
        const SampleSource* source = nullptr;   // written by audio thread before Active
        int64_t endFrame = 0;
        uint32_t generation = 0;                // audio thread only
        StreamRing ring;
    };

    class Worker;

    StreamerConfig config;
    std::vector<std::unique_ptr<Slot>> slots;
    std::vector<std::unique_ptr<Worker>> workers;
    int searchHint = 0;                         // audio thread only

    std::atomic<int> openStreams { 0 };
    std::atomic<uint64_t> underruns { 0 }, starvations { 0 }, readErrors { 0 }, framesRead { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DiskStreamer)
};

} // namespace kumdrums
