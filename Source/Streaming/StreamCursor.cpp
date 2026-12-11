#include "StreamCursor.h"

#include <array>

namespace kumdrums
{

bool StreamCursor::start (DiskStreamer& ds, const SampleSource& src, int64_t startFrame) noexcept
{
    stop();

    streamer = &ds;
    source   = &src;
    length   = src.getLengthInFrames();
    position = juce::jlimit<int64_t> (0, length, startFrame);

    if (src.isFullyResident() || position >= length)
        return true;

    handle = ds.open (src, position);

    if (handle.isValid())
        return true;

    length = src.getHeadLength();   // no slot: play what is in RAM
    return false;
}

void StreamCursor::stop() noexcept
{
    if (streamer != nullptr && handle.isValid())
        streamer->close (handle);

    source = nullptr;
    handle = {};
}

static void clearChannels (float* const* dest, int fromChannel, int toChannel, int offset, int numFrames) noexcept
{
    if (numFrames <= 0)
        return;

    for (int ch = fromChannel; ch < toChannel; ++ch)
        if (auto* d = dest[ch])
            juce::FloatVectorOperations::clear (d + offset, numFrames);
}

int StreamCursor::read (float* const* dest, int numDestChannels, int numFrames) noexcept
{
    numDestChannels = juce::jmin (numDestChannels, maxChannels);

    if (source == nullptr)
    {
        clearChannels (dest, 0, numDestChannels, 0, numFrames);
        return 0;
    }

    const int numChans   = juce::jmin (numDestChannels, source->getNumChannels());
    const int headLength = source->getHeadLength();
    int done = 0;

    // 1. Head (RAM)
    if (position < headLength)
    {
        const int n = (int) juce::jmin<int64_t> (numFrames, headLength - position, length - position);

        for (int ch = 0; ch < numChans; ++ch)
            if (auto* d = dest[ch])
                juce::FloatVectorOperations::copy (d, source->getHeadChannel (ch) + position, n);

        position += n;
        done += n;
    }

    // 2. Ring (disk)
    if (done < numFrames && position < length)
    {
        const int wanted = (int) juce::jmin<int64_t> (numFrames - done, length - position);
        int got = 0;

        if (auto* ring = streamer->getRing (handle))
        {
            std::array<float*, maxChannels> offsetDest {};

            for (int ch = 0; ch < numChans; ++ch)
                offsetDest[(size_t) ch] = dest[ch] != nullptr ? dest[ch] + done : nullptr;

            got = ring->read (offsetDest.data(), numChans, wanted);
            jassert (ring->getReadPosition() == position + got);
        }

        position += got;
        done += got;

        if (got < wanted)
        {
            // Underrun: pad with silence and keep the playhead where it is.
            clearChannels (dest, 0, numChans, done, wanted - got);
            done += wanted - got;
            streamer->reportUnderrun();
        }
    }

    clearChannels (dest, 0, numChans, done, numFrames - done);
    clearChannels (dest, numChans, numDestChannels, 0, numFrames);

    if (position >= length)
        stop();

    return done;
}

} // namespace kumdrums
