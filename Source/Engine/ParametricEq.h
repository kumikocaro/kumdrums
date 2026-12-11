#pragma once

#include "Dsp/EqDesign.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <vector>

namespace kumdrums
{

/**
    8-band parametric EQ of a drum channel (the KumAmp EQ): bell, shelves,
    cuts (12..48 dB/oct), notch, band pass, plus an output gain.

    Parameter ids: "ch{c}_eq{1..8}_on / _type / _freq / _gain / _q / _slope"
    and "ch{c}_eqOut".

    Band listen: only the region a band works on is heard (bell / notch /
    band pass: a band pass at its frequency and Q; low shelf / low cut: below
    it; high shelf / high cut: above it), crossfaded over 15 ms. Live GUI
    state, never saved.

    Analyser taps (pre / post EQ) run only while the display asks for them.
    prepare() allocates; process() is realtime-safe.
*/
class ParametricEq
{
public:
    static constexpr int numBands = 8;
    enum BandParam { BandOn, BandType, BandFreq, BandGain, BandQ, BandSlope, numBandParams };
    static constexpr int analyserSize = 8192;
    using Ring = dsp::SampleRing<analyserSize>;

    static juce::String paramId (int channel, int band, BandParam p)
    {
        static const char* names[] = { "on", "type", "freq", "gain", "q", "slope" };
        return "ch" + juce::String (channel) + "_eq" + juce::String (band + 1) + "_" + names[p];
    }
    static juce::String outputId (int channel) { return "ch" + juce::String (channel) + "_eqOut"; }

    /** Default band layout for drums (all bands off). */
    static dsp::EqBand defaultBand (int band)
    {
        using T = dsp::EqBandType;
        static const struct { T type; float freq, q; } d[] = {
            { T::LowCut, 30, 0.7071f }, { T::LowShelf, 80, 0.7071f }, { T::Bell, 250, 1 }, { T::Bell, 500, 1 },
            { T::Bell, 1500, 1 }, { T::Bell, 4000, 1 }, { T::HighShelf, 8000, 0.7071f }, { T::HighCut, 18000, 0.7071f },
        };
        dsp::EqBand b;
        b.type = d[band].type;
        b.frequency = d[band].freq;
        b.q = d[band].q;
        return b;
    }

    static void addParameters (juce::AudioProcessorParameterGroup& group, int channel, const juce::String& channelName)
    {
        using namespace juce;

        NormalisableRange<float> freq (20.0f, 20000.0f, 0.1f);
        freq.setSkewForCentre (1000.0f);
        NormalisableRange<float> q (0.1f, 18.0f, 0.001f);
        q.setSkewForCentre (1.0f);

        auto hz = AudioParameterFloatAttributes().withLabel ("Hz").withStringFromValueFunction ([] (float v, int)
        {
            return v >= 1000.0f ? String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + "k" : String (roundToInt (v));
        });
        auto db = AudioParameterFloatAttributes().withLabel ("dB").withStringFromValueFunction ([] (float v, int)
        {
            return (v > 0.05f ? "+" : "") + String (v, 1);
        });

        for (int b = 0; b < numBands; ++b)
        {
            const auto def = defaultBand (b);
            const String name = channelName + " EQ " + String (b + 1);
            auto id = [&] (BandParam p) { return ParameterID { paramId (channel, b, p), 1 }; };

            group.addChild (std::make_unique<AudioParameterBool> (id (BandOn), name + " On", false));
            group.addChild (std::make_unique<AudioParameterChoice> (id (BandType), name + " Type",
                StringArray { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Band Pass" }, (int) def.type));
            group.addChild (std::make_unique<AudioParameterFloat> (id (BandFreq), name + " Freq", freq, def.frequency, hz));
            group.addChild (std::make_unique<AudioParameterFloat> (id (BandGain), name + " Gain", NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f, db));
            group.addChild (std::make_unique<AudioParameterFloat> (id (BandQ), name + " Q", q, def.q));
            group.addChild (std::make_unique<AudioParameterChoice> (id (BandSlope), name + " Slope",
                StringArray { "12 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct" }, 1));
        }

        group.addChild (std::make_unique<AudioParameterFloat> (ParameterID { outputId (channel), 1 }, channelName + " EQ Output",
                                                               NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f, db));
    }

    void bind (juce::AudioProcessorValueTreeState& state, int channel)
    {
        for (int b = 0; b < numBands; ++b)
            for (int p = 0; p < numBandParams; ++p)
                params[(size_t) b][(size_t) p] = state.getRawParameterValue (paramId (channel, b, (BandParam) p));
        outputParam = state.getRawParameterValue (outputId (channel));
    }

    /** Band settings straight from the parameters (audio thread and display). */
    dsp::EqBand getBand (int b) const noexcept
    {
        dsp::EqBand band;
        const auto& p = params[(size_t) b];
        if (p[0] == nullptr)
            return band;
        band.on        = p[BandOn]->load (std::memory_order_relaxed) > 0.5f;
        band.type      = (dsp::EqBandType) std::clamp ((int) std::lround (p[BandType]->load (std::memory_order_relaxed)), 0, (int) dsp::EqBandType::NumTypes - 1);
        band.frequency = p[BandFreq]->load (std::memory_order_relaxed);
        band.gainDb    = p[BandGain]->load (std::memory_order_relaxed);
        band.q         = p[BandQ]->load (std::memory_order_relaxed);
        band.slope     = (int) std::lround (p[BandSlope]->load (std::memory_order_relaxed));
        return band;
    }

    float getOutputDb() const noexcept { return outputParam != nullptr ? outputParam->load (std::memory_order_relaxed) : 0.0f; }
    double getSampleRate() const noexcept { return sampleRate; }

    void prepare (double newSampleRate, int maxBlockSize)
    {
        sampleRate = newSampleRate;
        monoScratch.assign ((size_t) juce::jmax (1, maxBlockSize), 0.0f);
        dryLeft.assign ((size_t) juce::jmax (1, maxBlockSize), 0.0f);
        dryRight.assign ((size_t) juce::jmax (1, maxBlockSize), 0.0f);
        listenMix.reset (sampleRate, 0.015);
        output.reset (sampleRate, 0.02);
        reset();
    }

    void reset() noexcept
    {
        for (auto& band : bands)
            for (auto& ch : band.stages)
                for (auto& f : ch)
                    f.reset();
        updateBands (true);
        output.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (getOutputDb()));
        for (auto& ch : listenFilters)
            for (auto& f : ch)
                f.reset();
        listenFilterBand = -1;
        listenMix.setCurrentAndTargetValue (getListenBand() >= 0 ? 1.0f : 0.0f);
    }

    void process (float* left, float* right, int numSamples) noexcept
    {
        const bool analyse = analyserEnabled.load (std::memory_order_relaxed);
        if (analyse)
            pushAnalyser (preTap, left, right, numSamples);

        updateBands (false);
        output.setTargetValue (juce::Decibels::decibelsToGain (getOutputDb()));

        // Band listen: keep the input to filter it (crossfaded in / out)
        int listen = getListenBand();
        if (listen >= 0 && ! bands[(size_t) listen].smoothed.on)
            listen = -1;   // the band was switched off
        if (listen >= 0)
            updateListenFilter (listen);
        listenMix.setTargetValue (listen >= 0 ? 1.0f : 0.0f);
        const bool listening = listen >= 0 || listenMix.isSmoothing() || listenMix.getCurrentValue() > 0.0f;
        if (listening)
        {
            std::copy (left, left + numSamples, dryLeft.begin());
            std::copy (right, right + numSamples, dryRight.begin());
        }

        float* channels[] { left, right };
        for (auto& band : bands)
            for (int s = 0; s < band.numStages; ++s)
                for (int c = 0; c < 2; ++c)
                {
                    auto& f = band.stages[(size_t) c][(size_t) s];
                    float* x = channels[c];
                    for (int i = 0; i < numSamples; ++i)
                        x[i] = f.process (x[i]);
                }

        for (int i = 0; i < numSamples; ++i)
        {
            const float g = output.getNextValue();
            left[i] *= g;
            right[i] *= g;
        }

        if (listening && listenFilterBand >= 0)
        {
            // Cuts and shelves: two stages (24 dB/oct) so the region is clearly isolated
            const bool twoStages = listenType != dsp::EqBandType::Bell && listenType != dsp::EqBandType::Notch
                                && listenType != dsp::EqBandType::BandPass;
            for (int i = 0; i < numSamples; ++i)
            {
                float l = listenFilters[0][0].process (dryLeft[(size_t) i]);
                float r = listenFilters[1][0].process (dryRight[(size_t) i]);
                if (twoStages)
                {
                    l = listenFilters[0][1].process (l);
                    r = listenFilters[1][1].process (r);
                }
                const float m = listenMix.getNextValue();
                left[i]  += (l - left[i]) * m;
                right[i] += (r - right[i]) * m;
            }
        }

        if (analyse)
            pushAnalyser (postTap, left, right, numSamples);
    }

    /** Band listen: -1 = off. Any thread. */
    void setListenBand (int band) noexcept { listenBand.store (band >= 0 && band < numBands ? band : -1, std::memory_order_relaxed); }
    int getListenBand() const noexcept     { return listenBand.load (std::memory_order_relaxed); }

    /** The display turns the analyser taps on only while it is visible. */
    void setAnalyserEnabled (bool enabled) noexcept { analyserEnabled.store (enabled, std::memory_order_relaxed); }
    const Ring& getPreAnalyser() const noexcept     { return preTap; }
    const Ring& getPostAnalyser() const noexcept    { return postTap; }

private:
    struct BandState
    {
        dsp::EqBand smoothed;
        std::array<std::array<dsp::RbjBiquad, dsp::kMaxEqStages>, 2> stages;   // per channel
        int numStages = 0;
    };

    /** Per-block one-pole smoothing of a band value. */
    static bool approach (float& state, float target, bool snap) noexcept
    {
        if (snap || std::abs (target - state) < 1.0e-4f * std::max (1.0f, std::abs (target)))
        {
            const bool changed = std::abs (state - target) > 0.0f;
            state = target;
            return changed;
        }
        state += 0.35f * (target - state);
        return true;
    }

    void updateBands (bool snap) noexcept
    {
        for (int b = 0; b < numBands; ++b)
        {
            auto& state = bands[(size_t) b];
            const auto target = getBand (b);
            auto& s = state.smoothed;

            // Discrete changes apply at once; a band switched on ramps its gain up from 0 dB
            bool changed = snap || target.on != s.on || target.type != s.type || target.slope != s.slope;
            if (target.on && ! s.on && ! snap)
                s.gainDb = 0.0f;
            s.on = target.on;
            s.type = target.type;
            s.slope = target.slope;
            changed |= approach (s.frequency, target.frequency, snap);
            changed |= approach (s.gainDb, target.gainDb, snap);
            changed |= approach (s.q, target.q, snap);

            if (! changed)
                continue;

            // Designing only rewrites coefficients, so filter states survive (no clicks)
            state.numStages = dsp::designEqBand (s, sampleRate, state.stages[0]);
            for (int k = 0; k < dsp::kMaxEqStages; ++k)
                state.stages[1][(size_t) k].copyCoefficientsFrom (state.stages[0][(size_t) k]);
        }
    }

    void updateListenFilter (int band) noexcept
    {
        // Follows the smoothed band, so dragging a node while listening sweeps smoothly
        const auto& b = bands[(size_t) band].smoothed;
        const float hz = std::clamp (b.frequency, 20.0f, 0.45f * (float) sampleRate);
        const float q = std::clamp (b.q, 0.5f, 18.0f);
        const bool newBand = band != listenFilterBand || b.type != listenType;

        for (auto& ch : listenFilters)
            for (auto& f : ch)
            {
                switch (b.type)
                {
                    case dsp::EqBandType::LowShelf:
                    case dsp::EqBandType::LowCut:    f.setLowPass (sampleRate, hz); break;
                    case dsp::EqBandType::HighShelf:
                    case dsp::EqBandType::HighCut:   f.setHighPass (sampleRate, hz); break;
                    case dsp::EqBandType::Bell:
                    case dsp::EqBandType::Notch:
                    case dsp::EqBandType::BandPass:
                    case dsp::EqBandType::NumTypes:  f.setBandPass (sampleRate, hz, q); break;
                }
                if (newBand)
                    f.reset();
            }

        listenFilterBand = band;
        listenType = b.type;
    }

    void pushAnalyser (Ring& ring, const float* left, const float* right, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
            monoScratch[(size_t) i] = 0.5f * (left[i] + right[i]);
        ring.push (monoScratch.data(), n);
    }

    std::array<std::array<std::atomic<float>*, numBandParams>, numBands> params {};
    std::atomic<float>* outputParam = nullptr;
    double sampleRate = 44100.0;

    std::array<BandState, numBands> bands;
    std::vector<float> monoScratch, dryLeft, dryRight;
    std::atomic<int> listenBand { -1 };
    int listenFilterBand = -1;
    dsp::EqBandType listenType = dsp::EqBandType::Bell;
    std::array<std::array<dsp::RbjBiquad, 2>, 2> listenFilters;   // [channel][stage]
    juce::SmoothedValue<float> listenMix, output;
    std::atomic<bool> analyserEnabled { false };
    Ring preTap, postTap;
};

} // namespace kumdrums
