#include "MasterBus.h"

namespace kumdrums
{

static const char* const masterParamNames[] = {
    MasterParamIds::low, MasterParamIds::midFreq, MasterParamIds::mid, MasterParamIds::high,
    MasterParamIds::compOn, MasterParamIds::compThreshold, MasterParamIds::compRatio, MasterParamIds::compAttack,
    MasterParamIds::compRelease, MasterParamIds::compMakeup, MasterParamIds::compMix,
    MasterParamIds::satOn, MasterParamIds::satDrive, MasterParamIds::satMix,
    MasterParamIds::limitOn, MasterParamIds::limitCeiling
};

void MasterBus::addParameters (juce::AudioProcessorValueTreeState::ParameterLayout& layout)
{
    using namespace juce;

    auto range = [] (float lo, float hi, float step, float centre)
    {
        NormalisableRange<float> r (lo, hi, step);
        if (centre > lo && centre < hi)
            r.setSkewForCentre (centre);
        return r;
    };
    auto db = [] { return AudioParameterFloatAttributes().withLabel ("dB")
                              .withStringFromValueFunction ([] (float v, int) { return String (v, 1); }); };
    auto unit = [] (const char* label) { return AudioParameterFloatAttributes().withLabel (label); };
    auto fl = [] (const char* id, const char* name, NormalisableRange<float> r, float def, AudioParameterFloatAttributes a)
    {
        return std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def, a);
    };
    auto onOff = [] (const char* id, const char* name, bool def)
    {
        return std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def);
    };

    auto group = std::make_unique<AudioProcessorParameterGroup> ("masterBus", "Master bus", " / ");
    group->addChild (fl (MasterParamIds::low,     "Master EQ Low",      NormalisableRange<float> (-12, 12, 0.1f), 0.0f, db()));
    group->addChild (fl (MasterParamIds::midFreq, "Master EQ Mid Freq", range (200, 8000, 1, 1000), 1000.0f, unit ("Hz")));
    group->addChild (fl (MasterParamIds::mid,     "Master EQ Mid",      NormalisableRange<float> (-12, 12, 0.1f), 0.0f, db()));
    group->addChild (fl (MasterParamIds::high,    "Master EQ High",     NormalisableRange<float> (-12, 12, 0.1f), 0.0f, db()));

    group->addChild (onOff (MasterParamIds::compOn, "Master Comp On", false));
    group->addChild (fl (MasterParamIds::compThreshold, "Master Comp Threshold", NormalisableRange<float> (-40, 0, 0.1f), -12.0f, db()));
    group->addChild (fl (MasterParamIds::compRatio,     "Master Comp Ratio",     range (1, 10, 0.1f, 3), 2.0f, unit (":1")));
    group->addChild (fl (MasterParamIds::compAttack,    "Master Comp Attack",    range (0.1f, 100, 0.1f, 10), 30.0f, unit ("ms")));
    group->addChild (fl (MasterParamIds::compRelease,   "Master Comp Release",   range (20, 1200, 1, 200), 200.0f, unit ("ms")));
    group->addChild (fl (MasterParamIds::compMakeup,    "Master Comp Makeup",    NormalisableRange<float> (0, 18, 0.1f), 0.0f, db()));
    group->addChild (fl (MasterParamIds::compMix,       "Master Comp Mix",       NormalisableRange<float> (0, 100, 1), 100.0f, unit ("%")));

    group->addChild (onOff (MasterParamIds::satOn, "Master Sat On", false));
    group->addChild (fl (MasterParamIds::satDrive, "Master Sat Drive", NormalisableRange<float> (0, 18, 0.1f), 3.0f, db()));
    group->addChild (fl (MasterParamIds::satMix,   "Master Sat Mix",   NormalisableRange<float> (0, 100, 1), 100.0f, unit ("%")));

    group->addChild (onOff (MasterParamIds::limitOn, "Master Limiter On", false));
    group->addChild (fl (MasterParamIds::limitCeiling, "Master Limiter Ceiling", NormalisableRange<float> (-12, 0, 0.1f), -0.3f, db()));

    layout.add (std::move (group));
}

void MasterBus::bindParameters (juce::AudioProcessorValueTreeState& state)
{
    for (int i = 0; i < numParams; ++i)
        params[i] = state.getRawParameterValue (masterParamNames[i]);
}

void MasterBus::prepare (double newSampleRate, int maxBlockSize)
{
    sampleRate = newSampleRate;
    dry.setSize (2, juce::jmax (1, maxBlockSize));

    for (auto* f : { &low, &mid, &high })
        f->reset();
    comp.prepare (sampleRate);
    limiter.prepare (sampleRate);
    lastEq.fill (-1.0f);
    lastComp.fill (-1.0f);
    limiterWasOn = false;

    gain.reset (sampleRate, 0.02);
    compMix.reset (sampleRate, 0.02);
    gain.setCurrentAndTargetValue (-1.0f);   // set from the first block
    compMix.setCurrentAndTargetValue (get (pCompMix) * 0.01f);
}

void MasterBus::process (float* left, float* right, int n, float masterGain) noexcept
{
    if (gain.getTargetValue() < 0.0f)
        gain.setCurrentAndTargetValue (masterGain);
    gain.setTargetValue (masterGain);

    // EQ (a flat band costs nothing audible: unity biquads)
    const std::array<float, 4> eq { get (pLow), get (pMidFreq), get (pMid), get (pHigh) };
    if (eq != lastEq)
    {
        low.setup  (dsp::Biquad::Type::LowShelf,  sampleRate, 100.0,  eq[0], 0.707);
        mid.setup  (dsp::Biquad::Type::Peak,      sampleRate, eq[1],  eq[2], 0.8);
        high.setup (dsp::Biquad::Type::HighShelf, sampleRate, 8000.0, eq[3], 0.707);
        lastEq = eq;
    }
    if (eq[0] != 0.0f) low.process (left, right, n);   else low.reset();
    if (eq[2] != 0.0f) mid.process (left, right, n);   else mid.reset();
    if (eq[3] != 0.0f) high.process (left, right, n);  else high.reset();

    // Bus compressor, parallel mix
    if (get (pCompOn) >= 0.5f)
    {
        const std::array<float, 5> c { get (pCompThreshold), get (pCompRatio), get (pCompAttack), get (pCompRelease), get (pCompMakeup) };
        if (c != lastComp)
        {
            comp.setParameters (c[0], c[1], c[2], c[3], c[4]);
            lastComp = c;
        }

        compMix.setTargetValue (get (pCompMix) * 0.01f);
        juce::FloatVectorOperations::copy (dry.getWritePointer (0), left, n);
        juce::FloatVectorOperations::copy (dry.getWritePointer (1), right, n);
        comp.process (left, right, n);

        const float* dl = dry.getReadPointer (0);
        const float* dr = dry.getReadPointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float m = compMix.getNextValue();
            left[i]  = dl[i] + m * (left[i]  - dl[i]);
            right[i] = dr[i] + m * (right[i] - dr[i]);
        }
        compReduction.store (comp.getGainReductionDb(), std::memory_order_relaxed);
    }
    else
    {
        comp.reset();
        compMix.setCurrentAndTargetValue (get (pCompMix) * 0.01f);
        compReduction.store (0.0f, std::memory_order_relaxed);
    }

    if (get (pSatOn) >= 0.5f)
    {
        sat.setParameters (get (pSatDrive), get (pSatMix) * 0.01f);
        sat.process (left, right, n);
    }

    // Master fader
    for (int i = 0; i < n; ++i)
    {
        const float g = gain.getNextValue();
        left[i]  *= g;
        right[i] *= g;
    }

    // Limiter last, so the ceiling holds whatever the fader does
    if (get (pLimitOn) >= 0.5f)
    {
        if (! limiterWasOn)
            limiter.reset();
        limiter.setCeilingDb (get (pLimitCeiling));
        limiter.process (left, right, n);
        limitReduction.store (limiter.getReductionDb(), std::memory_order_relaxed);
        limiterWasOn = true;
    }
    else
    {
        limiterWasOn = false;
        limitReduction.store (0.0f, std::memory_order_relaxed);
    }

    float p = 0.0f;
    for (int i = 0; i < n; ++i)
        p = juce::jmax (p, std::abs (left[i]), std::abs (right[i]));
    if (p > peak.load (std::memory_order_relaxed))
        peak.store (p, std::memory_order_relaxed);
}

} // namespace kumdrums
