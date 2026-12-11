#pragma once

#include "Dsp/Biquad.h"
#include "Dsp/Compressor.h"
#include "Dsp/Limiter.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>

namespace kumdrums
{

/** Parameter ids of the master bus. */
namespace MasterParamIds
{
    inline constexpr const char* low           = "masterLow";
    inline constexpr const char* midFreq       = "masterMidFreq";
    inline constexpr const char* mid           = "masterMid";
    inline constexpr const char* high          = "masterHigh";
    inline constexpr const char* compOn        = "masterCompOn";
    inline constexpr const char* compThreshold = "masterCompThreshold";
    inline constexpr const char* compRatio     = "masterCompRatio";
    inline constexpr const char* compAttack    = "masterCompAttack";
    inline constexpr const char* compRelease   = "masterCompRelease";
    inline constexpr const char* compMakeup    = "masterCompMakeup";
    inline constexpr const char* compMix       = "masterCompMix";
    inline constexpr const char* satOn         = "masterSatOn";
    inline constexpr const char* satDrive      = "masterSatDrive";
    inline constexpr const char* satMix        = "masterSatMix";
    inline constexpr const char* limitOn       = "masterLimitOn";
    inline constexpr const char* limitCeiling  = "masterLimitCeiling";
}

/**
    Processing of the main stereo output, after every bus is summed:

        EQ (low shelf 100 Hz, mid peak, high shelf 8 kHz)
        -> bus compressor (with dry / wet mix for parallel compression)
        -> saturator -> master fader -> limiter

    With multi-out, OH / Room on their own outputs skip it (only what lands
    on the main output is processed). The limiter looks 1.5 ms ahead; that
    delay is not reported to the host (too small to matter for drums, and it
    only exists while the limiter is on).

    prepare() allocates; process() is realtime-safe.
*/
class MasterBus
{
public:
    static void addParameters (juce::AudioProcessorValueTreeState::ParameterLayout& layout);
    void bindParameters (juce::AudioProcessorValueTreeState& state);
    void prepare (double sampleRate, int maxBlockSize);

    /** In place on the main output. masterGain: linear, smoothed here. */
    void process (float* left, float* right, int numSamples, float masterGain) noexcept;

    bool isLimiterOn() const noexcept { return get (pLimitOn) >= 0.5f; }
    int getLimiterLatency() const noexcept { return limiter.lookAheadSamples(); }

    // Meters (any thread)
    float consumePeak() noexcept               { return peak.exchange (0.0f); }
    float getCompReductionDb() const noexcept  { return compReduction.load (std::memory_order_relaxed); }
    float getLimitReductionDb() const noexcept { return limitReduction.load (std::memory_order_relaxed); }

private:
    enum { pLow, pMidFreq, pMid, pHigh, pCompOn, pCompThreshold, pCompRatio, pCompAttack, pCompRelease, pCompMakeup,
           pCompMix, pSatOn, pSatDrive, pSatMix, pLimitOn, pLimitCeiling, numParams };

    float get (int i) const noexcept { return params[i] != nullptr ? params[i]->load (std::memory_order_relaxed) : 0.0f; }

    std::atomic<float>* params[numParams] {};
    double sampleRate = 44100.0;

    dsp::Biquad low, mid, high;
    dsp::Compressor comp;
    dsp::Saturator sat;
    dsp::Limiter limiter;
    juce::AudioBuffer<float> dry;
    juce::SmoothedValue<float> gain, compMix;
    std::array<float, 4> lastEq { -1, -1, -1, -1 };
    std::array<float, 5> lastComp { -1, -1, -1, -1, -1 };
    bool limiterWasOn = false;

    std::atomic<float> peak { 0.0f }, compReduction { 0.0f }, limitReduction { 0.0f };
};

} // namespace kumdrums
