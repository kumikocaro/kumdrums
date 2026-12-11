#pragma once

#include "Dsp/Biquad.h"
#include "Dsp/Compressor.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>

namespace kumdrums
{

/**
    Processing of the overheads or room bus, before its fader and reverb send:

        HPF -> low shelf (100 Hz) -> high shelf (8 kHz) -> compressor (dry / wet MIX)

    The compressor with fast attack, high ratio and makeup is the classic
    "crushed room"; MIX blends it with the uncompressed bus.

    Parameter ids: "{prefix}Hpf", "{prefix}Low", "{prefix}High", "{prefix}CompOn",
    "{prefix}CompThreshold", "{prefix}CompRatio", "{prefix}CompAttack",
    "{prefix}CompRelease", "{prefix}CompMakeup", "{prefix}CompMix",
    with prefix "oh" or "room".
*/
class BusProcessor
{
public:
    static constexpr const char* hpf = "Hpf";
    static constexpr const char* low = "Low";
    static constexpr const char* high = "High";
    static constexpr const char* compOn = "CompOn";
    static constexpr const char* compThreshold = "CompThreshold";
    static constexpr const char* compRatio = "CompRatio";
    static constexpr const char* compAttack = "CompAttack";
    static constexpr const char* compRelease = "CompRelease";
    static constexpr const char* compMakeup = "CompMakeup";
    static constexpr const char* compMix = "CompMix";

    static const char* prefix (int k) noexcept { return k == 0 ? "oh" : "room"; }
    static juce::String id (int k, const char* name) { return juce::String (prefix (k)) + name; }

    static void addParameters (juce::AudioProcessorValueTreeState::ParameterLayout& layout)
    {
        using namespace juce;

        auto range = [] (float lo, float hi, float step, float centre)
        {
            NormalisableRange<float> r (lo, hi, step);
            r.setSkewForCentre (centre);
            return r;
        };
        auto db = [] { return AudioParameterFloatAttributes().withLabel ("dB")
                                  .withStringFromValueFunction ([] (float v, int) { return String (v, 1); }); };
        auto unit = [] (const char* label) { return AudioParameterFloatAttributes().withLabel (label); };

        for (int k = 0; k < 2; ++k)
        {
            const String name (k == 0 ? "Overheads" : "Room");
            auto group = std::make_unique<AudioProcessorParameterGroup> (String (prefix (k)) + "Bus", name + " bus", " / ");
            auto pid = [k] (const char* n) { return ParameterID { id (k, n), 1 }; };
            auto fl = [&] (const char* n, const char* label, NormalisableRange<float> r, float def, AudioParameterFloatAttributes a)
            {
                group->addChild (std::make_unique<AudioParameterFloat> (pid (n), name + " " + label, r, def, a));
            };

            fl (hpf, "HPF", range (20, 1000, 1, 150), 20.0f, unit ("Hz"));
            fl (low, "Low", NormalisableRange<float> (-15, 15, 0.1f), 0.0f, db());
            fl (high, "High", NormalisableRange<float> (-15, 15, 0.1f), 0.0f, db());
            group->addChild (std::make_unique<AudioParameterBool> (pid (compOn), name + " Comp On", false));
            fl (compThreshold, "Comp Threshold", NormalisableRange<float> (-48, 0, 0.1f), -24.0f, db());
            fl (compRatio, "Comp Ratio", range (1, 20, 0.1f, 4), 8.0f, unit (":1"));
            fl (compAttack, "Comp Attack", range (0.1f, 100, 0.1f, 10), 1.0f, unit ("ms"));
            fl (compRelease, "Comp Release", range (10, 1000, 1, 150), 120.0f, unit ("ms"));
            fl (compMakeup, "Comp Makeup", NormalisableRange<float> (0, 24, 0.1f), 0.0f, db());
            fl (compMix, "Comp Mix", NormalisableRange<float> (0, 100, 1), 100.0f, unit ("%"));

            layout.add (std::move (group));
        }
    }

    void bind (juce::AudioProcessorValueTreeState& state, int k)
    {
        const char* names[] = { hpf, low, high, compOn, compThreshold, compRatio, compAttack, compRelease, compMakeup, compMix };
        for (int i = 0; i < numParams; ++i)
            params[(size_t) i] = state.getRawParameterValue (id (k, names[i]));
    }

    void prepare (double newSampleRate, int maxBlockSize)
    {
        sampleRate = newSampleRate;
        dry.setSize (2, juce::jmax (1, maxBlockSize));
        for (auto* f : { &hpfFilter, &lowFilter, &highFilter })
            f->reset();
        comp.prepare (sampleRate);
        lastEq.fill (-1.0f);
        lastComp.fill (-1.0f);
        mix.reset (sampleRate, 0.02);
        mix.setCurrentAndTargetValue (get (pMix) * 0.01f);
        reduction.store (0.0f);
    }

    /** In place, realtime-safe. */
    void process (float* left, float* right, int n) noexcept
    {
        const std::array<float, 3> eq { get (pHpf), get (pLow), get (pHigh) };
        if (eq != lastEq)
        {
            hpfFilter.setup (dsp::Biquad::Type::HighPass, sampleRate, eq[0], 0.0, 0.707);
            lowFilter.setup (dsp::Biquad::Type::LowShelf, sampleRate, 100.0, eq[1], 0.707);
            highFilter.setup (dsp::Biquad::Type::HighShelf, sampleRate, 8000.0, eq[2], 0.707);
            lastEq = eq;
        }

        if (eq[0] > 20.5f) hpfFilter.process (left, right, n);  else hpfFilter.reset();
        if (eq[1] != 0.0f) lowFilter.process (left, right, n);  else lowFilter.reset();
        if (eq[2] != 0.0f) highFilter.process (left, right, n); else highFilter.reset();

        if (get (pCompOn) < 0.5f)
        {
            comp.reset();
            mix.setCurrentAndTargetValue (get (pMix) * 0.01f);
            reduction.store (0.0f, std::memory_order_relaxed);
            return;
        }

        const std::array<float, 5> c { get (pThreshold), get (pRatio), get (pAttack), get (pRelease), get (pMakeup) };
        if (c != lastComp)
        {
            comp.setParameters (c[0], c[1], c[2], c[3], c[4]);
            lastComp = c;
        }

        mix.setTargetValue (get (pMix) * 0.01f);
        juce::FloatVectorOperations::copy (dry.getWritePointer (0), left, n);
        juce::FloatVectorOperations::copy (dry.getWritePointer (1), right, n);
        comp.process (left, right, n);

        const float* dl = dry.getReadPointer (0);
        const float* dr = dry.getReadPointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float m = mix.getNextValue();
            left[i]  = dl[i] + m * (left[i]  - dl[i]);
            right[i] = dr[i] + m * (right[i] - dr[i]);
        }
        reduction.store (comp.getGainReductionDb(), std::memory_order_relaxed);
    }

    float getGainReductionDb() const noexcept { return reduction.load (std::memory_order_relaxed); }

private:
    enum { pHpf, pLow, pHigh, pCompOn, pThreshold, pRatio, pAttack, pRelease, pMakeup, pMix, numParams };
    float get (int i) const noexcept { return params[(size_t) i] != nullptr ? params[(size_t) i]->load (std::memory_order_relaxed) : 0.0f; }

    std::array<std::atomic<float>*, numParams> params {};
    double sampleRate = 44100.0;
    dsp::Biquad hpfFilter, lowFilter, highFilter;
    dsp::Compressor comp;
    juce::AudioBuffer<float> dry;
    juce::SmoothedValue<float> mix;
    std::array<float, 3> lastEq { -1, -1, -1 };
    std::array<float, 5> lastComp { -1, -1, -1, -1, -1 };
    std::atomic<float> reduction { 0.0f };
};

} // namespace kumdrums
