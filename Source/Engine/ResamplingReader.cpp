#include "ResamplingReader.h"

#include <cmath>

namespace kumdrums
{

static inline float hermite (float x0, float x1, float x2, float x3, float t) noexcept
{
    const float c1 = 0.5f * (x2 - x0);
    const float c2 = x0 - 2.5f * x1 + 2.0f * x2 - 0.5f * x3;
    const float c3 = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);
    return ((c3 * t + c2) * t + c1) * t + x1;
}

bool ResamplingReader::start (DiskStreamer& streamer, const SampleSource& source,
                              int64_t startFrame, double hostSampleRate, double pitchRatio) noexcept
{
    const bool gotSlot = cursor.start (streamer, source, startFrame);

    numChannels = juce::jmin (source.getNumChannels(), maxChannels);
    inputLength = juce::jmax<int64_t> (0, cursor.getLength() - cursor.getPosition());
    finished    = inputLength == 0;

    ratio  = (hostSampleRate > 0.0 && source.getSampleRate() > 0.0) ? source.getSampleRate() / hostSampleRate : 1.0;
    ratio *= juce::jlimit (0.25, 4.0, pitchRatio > 0.0 ? pitchRatio : 1.0);
    bypass = std::abs (ratio - 1.0) < 1.0e-9;

    if (! bypass)
    {
        frac = 0.0;
        chunkPos = chunkFrames;

        // window = [x(-1)=0, x0, x1, x2]
        for (int ch = 0; ch < maxChannels; ++ch)
            for (auto& w : window[ch])
                w = 0.0f;

        windowIndex = -3;   // becomes 0 (x0 in window[1]) after three pulls
        for (int i = 0; i < 3; ++i)
            pullInputFrame();
    }

    return gotSlot;
}

void ResamplingReader::stop() noexcept
{
    cursor.stop();
    finished = true;
}

void ResamplingReader::pullInputFrame() noexcept
{
    if (chunkPos >= chunkFrames)
    {
        float* ptrs[maxChannels];
        for (int ch = 0; ch < numChannels; ++ch)
            ptrs[ch] = chunk[ch];

        cursor.read (ptrs, numChannels, chunkFrames);   // zero-filled past the end
        chunkPos = 0;
    }

    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto* w = window[ch];
        w[0] = w[1];
        w[1] = w[2];
        w[2] = w[3];
        w[3] = chunk[ch][chunkPos];
    }

    ++chunkPos;
    ++windowIndex;
}

int ResamplingReader::read (float* const* out, int numFrames) noexcept
{
    if (finished)
    {
        for (int ch = 0; ch < numChannels; ++ch)
            juce::FloatVectorOperations::clear (out[ch], numFrames);
        return 0;
    }

    if (bypass)
    {
        const int produced = cursor.read (out, numChannels, numFrames);
        finished = ! cursor.isPlaying();
        return produced;
    }

    int i = 0;

    for (; i < numFrames; ++i)
    {
        if (windowIndex >= inputLength)
        {
            finished = true;
            cursor.stop();
            break;
        }

        const auto t = (float) frac;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto* w = window[ch];
            out[ch][i] = hermite (w[0], w[1], w[2], w[3], t);
        }

        frac += ratio;
        while (frac >= 1.0)
        {
            frac -= 1.0;
            pullInputFrame();
        }
    }

    for (int ch = 0; ch < numChannels; ++ch)
        if (i < numFrames)
            juce::FloatVectorOperations::clear (out[ch] + i, numFrames - i);

    return i;
}

} // namespace kumdrums
