#pragma once

#include "Streaming/StreamCursor.h"

namespace kumdrums
{

/**
    Plays a SampleSource at the host sample rate.

    Same rate: reads straight from the StreamCursor (bit-exact).
    Different rate (44.1 kHz kit in a 48 kHz session...): 4-point Hermite
    interpolation over the cursor's output. Good enough for drums; there is
    no anti-alias filter when downsampling (e.g. 96 kHz kits at 48 kHz).

    Realtime-safe. Fixed inline storage, so it can live in a voice pool.
*/
class ResamplingReader
{
public:
    static constexpr int maxChannels = 16;
    static constexpr int chunkFrames = 64;

    /** Returns false if the stream could not get a disk slot (head only).
        pitchRatio > 1 plays higher and shorter (2 = one octave up). */
    bool start (DiskStreamer& streamer, const SampleSource& source, int64_t startFrame, double hostSampleRate,
                double pitchRatio = 1.0) noexcept;

    void stop() noexcept;

    /**
        Overwrites out[0..numChannels()) with numFrames frames.
        Returns frames with content; fewer than numFrames means the sample
        ended in this call (the rest is silence).
    */
    int read (float* const* out, int numFrames) noexcept;

    bool isFinished() const noexcept { return finished; }
    int getNumChannels() const noexcept { return numChannels; }
    double getRatio() const noexcept { return ratio; }

private:
    void pullInputFrame() noexcept;

    StreamCursor cursor;
    int numChannels = 0;
    bool finished = true;
    bool bypass = true;

    double ratio = 1.0;     // source frames per output frame
    double frac = 0.0;      // position between window[1] and window[2]
    int64_t windowIndex = 0;    // source frame held in window[1], relative to start
    int64_t inputLength = 0;    // playable source frames from the start frame

    float window[maxChannels][4] {};
    float chunk[maxChannels][chunkFrames] {};
    int chunkPos = chunkFrames;
};

} // namespace kumdrums
