#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace kumdrums::dsp
{

/**
    Stereo-linked look-ahead peak limiter (1.5 ms). The gain reaches the
    needed reduction before the peak leaves the delay line, then recovers
    with the release; a final clamp guarantees the ceiling.

    Adds lookAheadSamples() of latency to what it processes.
*/
class Limiter
{
public:
    static constexpr int maxLookAhead = 512;

    void prepare (double sampleRate) noexcept
    {
        lookAhead = std::clamp ((int) std::lround (0.0015 * sampleRate), 1, maxLookAhead - 1);
        releaseCoeff = (float) std::exp (-1.0 / (0.080 * sampleRate));
        reset();
    }

    void reset() noexcept
    {
        delayL.fill (0.0f);
        delayR.fill (0.0f);
        required.fill (1.0f);
        pos = 0;
        gain = 1.0f;
    }

    void setCeilingDb (float db) noexcept { ceiling = std::pow (10.0f, db * 0.05f); }
    int lookAheadSamples() const noexcept { return lookAhead; }
    float getReductionDb() const noexcept { return 20.0f * std::log10 (std::max (gain, 1.0e-6f)); }

    void process (float* left, float* right, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            const float peak = std::max (std::fabs (left[i]), std::fabs (right[i]));
            required[(size_t) pos] = peak > ceiling ? ceiling / peak : 1.0f;
            delayL[(size_t) pos] = left[i];
            delayR[(size_t) pos] = right[i];

            // Lowest gain needed by anything still in the delay line
            float target = 1.0f;
            for (int k = 0; k <= lookAhead; ++k)
                target = std::min (target, required[(size_t) ((pos - k + maxLookAhead) % maxLookAhead)]);

            if (target < gain)
                gain += (target - gain) / (float) lookAhead * 2.0f;   // reach it within the look-ahead
            else
                gain = target + (gain - target) * releaseCoeff;
            gain = std::min (gain, 1.0f);

            const int out = (pos - lookAhead + maxLookAhead) % maxLookAhead;
            left[i]  = std::clamp (delayL[(size_t) out] * gain, -ceiling, ceiling);
            right[i] = std::clamp (delayR[(size_t) out] * gain, -ceiling, ceiling);

            pos = (pos + 1) % maxLookAhead;
        }
    }

private:
    std::array<float, maxLookAhead> delayL {}, delayR {}, required {};
    int pos = 0, lookAhead = 72;
    float gain = 1.0f, ceiling = 1.0f, releaseCoeff = 0.999f;
};

} // namespace kumdrums::dsp
