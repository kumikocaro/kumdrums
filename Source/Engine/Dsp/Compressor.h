#pragma once

#include <cmath>

namespace kumdrums::dsp
{

/** Stereo-linked feed-forward peak compressor with a 6 dB soft knee. */
class Compressor
{
public:
    void prepare (double newSampleRate) noexcept { sampleRate = newSampleRate; reset(); }
    void reset() noexcept { envelopeDb = 0.0f; }

    void setParameters (float thresholdDb, float ratio, float attackMs, float releaseMs, float makeupDb) noexcept
    {
        threshold = thresholdDb;
        slope = 1.0f / std::fmax (1.0f, ratio) - 1.0f;
        attackCoeff  = (float) std::exp (-1.0 / (std::fmax (0.05, (double) attackMs)  * 0.001 * sampleRate));
        releaseCoeff = (float) std::exp (-1.0 / (std::fmax (1.0,  (double) releaseMs) * 0.001 * sampleRate));
        makeup = makeupDb;
    }

    void process (float* left, float* right, int n) noexcept
    {
        constexpr float knee = 6.0f;

        for (int i = 0; i < n; ++i)
        {
            const float peak = std::fmax (std::fabs (left[i]), std::fabs (right[i]));
            const float levelDb = peak > 1.0e-6f ? 20.0f * std::log10 (peak) : -120.0f;
            const float over = levelDb - threshold;

            float target = 0.0f;
            if (over >= knee * 0.5f)       target = slope * over;
            else if (over > -knee * 0.5f)  target = slope * (over + knee * 0.5f) * (over + knee * 0.5f) / (2.0f * knee);

            const float coeff = target < envelopeDb ? attackCoeff : releaseCoeff;
            envelopeDb = coeff * envelopeDb + (1.0f - coeff) * target;

            const float gain = std::pow (10.0f, (envelopeDb + makeup) * 0.05f);
            left[i] *= gain;
            right[i] *= gain;
        }
    }

    /** Current gain reduction in dB (<= 0). */
    float getGainReductionDb() const noexcept { return envelopeDb; }

private:
    double sampleRate = 44100.0;
    float threshold = 0.0f, slope = 0.0f, makeup = 0.0f;
    float attackCoeff = 0.0f, releaseCoeff = 0.0f;
    float envelopeDb = 0.0f;
};

/** tanh soft clipper. Quiet signals pass unchanged; drive lowers the point where it bends. */
class Saturator
{
public:
    void setParameters (float driveDb, float mix01) noexcept
    {
        drive = std::pow (10.0f, driveDb * 0.05f);
        mix = mix01;
    }

    void process (float* left, float* right, int n) const noexcept
    {
        const float inv = 1.0f / drive;
        for (int i = 0; i < n; ++i)
        {
            left[i]  += mix * (std::tanh (left[i]  * drive) * inv - left[i]);
            right[i] += mix * (std::tanh (right[i] * drive) * inv - right[i]);
        }
    }

private:
    float drive = 1.0f, mix = 1.0f;
};

} // namespace kumdrums::dsp
