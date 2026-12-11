#include "ChannelMixer.h"

namespace kumdrums
{

static const char* const paramNames[] = {
    ChannelParamIds::level, ChannelParamIds::pan, ChannelParamIds::mute, ChannelParamIds::solo,
    ChannelParamIds::compOn, ChannelParamIds::compThreshold, ChannelParamIds::compRatio, ChannelParamIds::compAttack,
    ChannelParamIds::compRelease, ChannelParamIds::compMakeup,
    ChannelParamIds::satOn, ChannelParamIds::satDrive, ChannelParamIds::satMix, ChannelParamIds::send,
    ChannelParamIds::gateOn, ChannelParamIds::gateThreshold, ChannelParamIds::gateRelease,
    ChannelParamIds::transAttack, ChannelParamIds::transSustain
};
static_assert (std::size (paramNames) == 19);

void ChannelMixer::addParameters (juce::AudioProcessorValueTreeState::ParameterLayout& layout)
{
    using namespace juce;

    auto range = [] (float lo, float hi, float step, float centre)
    {
        NormalisableRange<float> r (lo, hi, step);
        if (centre > lo && centre < hi)
            r.setSkewForCentre (centre);
        return r;
    };

    auto db = [] (int decimals) { return AudioParameterFloatAttributes().withLabel ("dB").withStringFromValueFunction (
                                      [decimals] (float v, int) { return v <= -60.0f ? String ("-inf") : String (v, decimals); }); };
    auto unit = [] (const char* label) { return AudioParameterFloatAttributes().withLabel (label); };

    for (int ch = 0; ch < numChannels; ++ch)
    {
        const String name = getChannelName (ch);
        auto group = std::make_unique<AudioProcessorParameterGroup> ("ch" + String (ch), name, " / ");
        auto id = [ch] (const char* p) { return ParameterID { ChannelParamIds::id (ch, p), 1 }; };
        auto label = [&name] (const char* p) { return name + " " + p; };

        group->addChild (std::make_unique<AudioParameterFloat> (id (ChannelParamIds::level), label ("Level"), range (-60, 12, 0.1f, -12), 0.0f, db (1)));
        group->addChild (std::make_unique<AudioParameterFloat> (id (ChannelParamIds::pan), label ("Pan"), NormalisableRange<float> (-1, 1, 0.01f), 0.0f,
            AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
            {
                const int percent = roundToInt (std::abs (v) * 100.0f);
                return percent == 0 ? String ("C") : (v < 0 ? "L" : "R") + String (percent);
            })
            .withValueFromStringFunction ([] (const String& t)
            {
                const auto s = t.trim().toUpperCase();
                if (s.startsWith ("L")) return -s.substring (1).getFloatValue() / 100.0f;
                if (s.startsWith ("R")) return s.substring (1).getFloatValue() / 100.0f;
                return s == "C" ? 0.0f : s.getFloatValue();
            })));
        group->addChild (std::make_unique<AudioParameterBool> (id (ChannelParamIds::mute), label ("Mute"), false));
        group->addChild (std::make_unique<AudioParameterBool> (id (ChannelParamIds::solo), label ("Solo"), false));

        ParametricEq::addParameters (*group, ch, name);

        group->addChild (std::make_unique<AudioParameterBool> (id (ChannelParamIds::compOn), label ("Comp On"), false));
        group->addChild (std::make_unique<AudioParameterFloat> (id (ChannelParamIds::compThreshold), label ("Comp Threshold"), NormalisableRange<float> (-48, 0, 0.1f), -18.0f, db (1)));
        group->addChild (std::make_unique<AudioParameterFloat> (id (ChannelParamIds::compRatio), label ("Comp Ratio"), range (1, 20, 0.1f, 4), 4.0f, unit (":1")));
        group->addChild (std::make_unique<AudioParameterFloat> (id (ChannelParamIds::compAttack), label ("Comp Attack"), range (0.1f, 100, 0.1f, 10), 10.0f, unit ("ms")));
        group->addChild (std::make_unique<AudioParameterFloat> (id (ChannelParamIds::compRelease), label ("Comp Release"), range (10, 1000, 1, 150), 150.0f, unit ("ms")));
        group->addChild (std::make_unique<AudioParameterFloat> (id (ChannelParamIds::compMakeup), label ("Comp Makeup"), NormalisableRange<float> (0, 24, 0.1f), 0.0f, db (1)));

        group->addChild (std::make_unique<AudioParameterBool> (id (ChannelParamIds::satOn), label ("Sat On"), false));
        group->addChild (std::make_unique<AudioParameterFloat> (id (ChannelParamIds::satDrive), label ("Sat Drive"), NormalisableRange<float> (0, 24, 0.1f), 6.0f, db (1)));
        group->addChild (std::make_unique<AudioParameterFloat> (id (ChannelParamIds::satMix), label ("Sat Mix"), NormalisableRange<float> (0, 100, 1), 100.0f, unit ("%")));

        group->addChild (std::make_unique<AudioParameterFloat> (id (ChannelParamIds::send), label ("Reverb Send"), range (-60, 6, 0.1f, -18), -60.0f, db (1)));

        group->addChild (std::make_unique<AudioParameterBool> (id (ChannelParamIds::gateOn), label ("Gate On"), false));
        group->addChild (std::make_unique<AudioParameterFloat> (id (ChannelParamIds::gateThreshold), label ("Gate Threshold"), NormalisableRange<float> (-80, 0, 0.1f), -40.0f, db (1)));
        group->addChild (std::make_unique<AudioParameterFloat> (id (ChannelParamIds::gateRelease), label ("Gate Release"), range (5, 1000, 1, 100), 80.0f, unit ("ms")));
        auto percent = AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction ([] (float v, int)
        {
            const int i = roundToInt (v);
            return i == 0 ? String ("0") : (i > 0 ? "+" : "") + String (i);
        });
        group->addChild (std::make_unique<AudioParameterFloat> (id (ChannelParamIds::transAttack), label ("Transient Attack"), NormalisableRange<float> (-100, 100, 1), 0.0f, percent));
        group->addChild (std::make_unique<AudioParameterFloat> (id (ChannelParamIds::transSustain), label ("Transient Sustain"), NormalisableRange<float> (-100, 100, 1), 0.0f, percent));

        layout.add (std::move (group));
    }

    auto reverb = std::make_unique<AudioProcessorParameterGroup> ("reverb", "Reverb", " / ");
    reverb->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ReverbParamIds::size, 1 }, "Reverb Size", NormalisableRange<float> (0, 100, 1), 55.0f, unit ("%")));
    reverb->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ReverbParamIds::damping, 1 }, "Reverb Damping", NormalisableRange<float> (0, 100, 1), 45.0f, unit ("%")));
    reverb->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ReverbParamIds::width, 1 }, "Reverb Width", NormalisableRange<float> (0, 100, 1), 100.0f, unit ("%")));
    reverb->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ReverbParamIds::level, 1 }, "Reverb Return", range (-60, 6, 0.1f, -12), 0.0f, db (1)));
    reverb->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ReverbParamIds::sendOh, 1 }, "Overheads Reverb Send", range (-60, 6, 0.1f, -18), -60.0f, db (1)));
    reverb->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ReverbParamIds::sendRoom, 1 }, "Room Reverb Send", range (-60, 6, 0.1f, -18), -60.0f, db (1)));
    layout.add (std::move (reverb));

    BusProcessor::addParameters (layout);
}

void ChannelMixer::bindParameters (juce::AudioProcessorValueTreeState& state)
{
    for (int ch = 0; ch < numChannels; ++ch)
        for (int i = 0; i < numStripParams; ++i)
            strips[(size_t) ch].params.p[i] = state.getRawParameterValue (ChannelParamIds::id (ch, paramNames[i]));
    for (int ch = 0; ch < numChannels; ++ch)
        strips[(size_t) ch].eq.bind (state, ch);

    reverbParams[0] = state.getRawParameterValue (ReverbParamIds::size);
    reverbParams[1] = state.getRawParameterValue (ReverbParamIds::damping);
    reverbParams[2] = state.getRawParameterValue (ReverbParamIds::width);
    reverbParams[3] = state.getRawParameterValue (ReverbParamIds::level);
    busSendParams[0] = state.getRawParameterValue (ReverbParamIds::sendOh);
    busSendParams[1] = state.getRawParameterValue (ReverbParamIds::sendRoom);

    for (int k = 0; k < 2; ++k)
        busFx[(size_t) k].bind (state, k);
}

void ChannelMixer::prepare (double newSampleRate, int maxBlockSize)
{
    sampleRate = newSampleRate;
    maxBlock = juce::jmax (1, maxBlockSize);
    buffer.setSize (2 * numChannels, maxBlock);
    reverbBuffer.setSize (2, maxBlock);
    ambient.setSize (2 * 2 * numChannels, maxBlock);
    buffer.clear();
    reverbBuffer.clear();
    ambient.clear();

    for (auto& send : busSends)
    {
        send.reset (sampleRate, 0.02);
        send.setCurrentAndTargetValue (0.0f);
    }

    for (auto& s : strips)
    {
        s.eq.prepare (sampleRate, maxBlock);
        s.comp.prepare (sampleRate);
        s.gate.prepare (sampleRate);
        s.transient.prepare (sampleRate);
        s.lastComp.fill (-1.0f);
        for (auto* v : { &s.gainL, &s.gainR, &s.send, &s.audible })
            v->reset (sampleRate, 0.02);
        s.audible.setCurrentAndTargetValue (1.0f);
        s.gainL.setCurrentAndTargetValue (std::sqrt (0.5f) * 1.41421356f);
        s.gainR.setCurrentAndTargetValue (std::sqrt (0.5f) * 1.41421356f);
        s.send.setCurrentAndTargetValue (0.0f);
    }

    for (auto& b : busFx)
        b.prepare (sampleRate, maxBlock);

    reverb.setSampleRate (sampleRate);
    reverb.reset();
    lastReverb = {};
    lastReverb.roomSize = -1.0f;
    reverbReturn.reset (sampleRate, 0.02);
}

void ChannelMixer::clear (int numSamples) noexcept
{
    for (int c = 0; c < buffer.getNumChannels(); ++c)
        juce::FloatVectorOperations::clear (buffer.getWritePointer (c), numSamples);
    for (int c = 0; c < ambient.getNumChannels(); ++c)
        juce::FloatVectorOperations::clear (ambient.getWritePointer (c), numSamples);
    juce::FloatVectorOperations::clear (reverbBuffer.getWritePointer (0), numSamples);
    juce::FloatVectorOperations::clear (reverbBuffer.getWritePointer (1), numSamples);
}

void ChannelMixer::updateStrip (Strip& s, int channel, bool soloActive, int listenChannel) noexcept
{
    const auto& p = s.params;

    const std::array<float, 5> comp { p.get (pCompThreshold), p.get (pCompRatio), p.get (pCompAttack), p.get (pCompRelease), p.get (pCompMakeup) };
    if (comp != s.lastComp)
    {
        s.comp.setParameters (comp[0], comp[1], comp[2], comp[3], comp[4]);
        s.lastComp = comp;
    }

    s.sat.setParameters (p.get (pSatDrive), p.get (pSatMix) * 0.01f);
    s.gate.setParameters (p.get (pGateThreshold), p.get (pGateRelease));
    s.transient.setParameters (p.get (pTransAttack) * 0.01f, p.get (pTransSustain) * 0.01f);

    // Level and pan (equal power, unity in the centre)
    // EQ band listen: only that channel's close mic (no overheads / room / reverb anywhere)
    const bool listening = listenChannel >= 0;
    const bool audible = listening ? channel == listenChannel
                                   : p.get (pMute) < 0.5f && (! soloActive || p.get (pSolo) >= 0.5f);
    const float level = audible ? juce::Decibels::decibelsToGain (p.get (pLevel), -60.0f) : 0.0f;
    const float angle = (p.get (pPan) + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
    s.gainL.setTargetValue (level * std::cos (angle) * 1.41421356f);
    s.gainR.setTargetValue (level * std::sin (angle) * 1.41421356f);
    s.send.setTargetValue (audible && ! listening ? juce::Decibels::decibelsToGain (p.get (pSend), -60.0f) : 0.0f);
    s.audible.setTargetValue (audible && ! listening ? 1.0f : 0.0f);   // this piece in the overheads / room
}

void ChannelMixer::process (float* const* busLeft, float* const* busRight, int n) noexcept
{
    float* directLeft  = busLeft[(size_t) Bus::Direct];
    float* directRight = busRight[(size_t) Bus::Direct];
    bool soloActive = false;
    for (auto& s : strips)
        soloActive |= s.params.get (pSolo) >= 0.5f;
    const int listenChannel = getListenChannel();

    float* revL = reverbBuffer.getWritePointer (0);
    float* revR = reverbBuffer.getWritePointer (1);
    bool anySend = false;

    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto& s = strips[(size_t) ch];
        float* L = getChannelLeft (ch);
        float* R = getChannelRight (ch);

        updateStrip (s, ch, soloActive, listenChannel);

        // This piece in the overheads and room, silenced when muted / not soloed
        {
            const float start = s.audible.getCurrentValue();
            const float end = s.audible.skip (n);

            for (auto bus : { Bus::Overheads, Bus::Room })
            {
                const float* pl = getPieceBusLeft (ch, bus);
                const float* pr = getPieceBusRight (ch, bus);
                auto silent = [n] (const float* x) { const auto r = juce::FloatVectorOperations::findMinAndMax (x, n);
                                                     return r.getStart() == 0.0f && r.getEnd() == 0.0f; };
                if ((start <= 0.0f && end <= 0.0f) || (silent (pl) && silent (pr)))
                    continue;

                float* outL = busLeft[(size_t) bus];
                float* outR = busRight[(size_t) bus];
                const float step = (end - start) / (float) n;
                for (int i = 0; i < n; ++i)
                {
                    const float g = start + step * (float) i;
                    outL[i] += pl[i] * g;
                    outR[i] += pr[i] * g;
                }
            }
        }

        // Silent channel with nothing ringing in the filters / comp: skip the DSP
        const bool hasSignal = juce::FloatVectorOperations::findMaximum (L, n) > 0.0f
                            || juce::FloatVectorOperations::findMinimum (L, n) < 0.0f
                            || juce::FloatVectorOperations::findMaximum (R, n) > 0.0f
                            || juce::FloatVectorOperations::findMinimum (R, n) < 0.0f;
        if (hasSignal)
            s.active = true;

        if (! s.active)
        {
            for (auto* v : { &s.gainL, &s.gainR, &s.send })
                v->skip (n);
            gainReduction[(size_t) ch].store (0.0f, std::memory_order_relaxed);
            gateGains[(size_t) ch].store (s.params.get (pGateOn) >= 0.5f ? 0.0f : 1.0f, std::memory_order_relaxed);
            continue;
        }

        if (s.params.get (pGateOn) >= 0.5f)
            s.gate.process (L, R, n);
        else
            s.gate.reset();
        gateGains[(size_t) ch].store (s.gate.getGain(), std::memory_order_relaxed);

        s.eq.process (L, R, n);

        if (! s.transient.isNeutral())
            s.transient.process (L, R, n);
        else
            s.transient.reset();

        if (s.params.get (pCompOn) >= 0.5f)
            s.comp.process (L, R, n);
        else
            s.comp.reset();

        gainReduction[(size_t) ch].store (s.params.get (pCompOn) >= 0.5f ? s.comp.getGainReductionDb() : 0.0f, std::memory_order_relaxed);

        if (s.params.get (pSatOn) >= 0.5f)
            s.sat.process (L, R, n);

        float peak = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float l = L[i] * s.gainL.getNextValue();
            const float r = R[i] * s.gainR.getNextValue();
            const float sendGain = s.send.getNextValue();
            directLeft[i]  += l;
            directRight[i] += r;
            revL[i] += l * sendGain;
            revR[i] += r * sendGain;
            peak = juce::jmax (peak, std::abs (l), std::abs (r));
        }

        anySend |= s.send.getCurrentValue() > 0.0f || s.send.isSmoothing();

        if (peak > peaks[(size_t) ch].load (std::memory_order_relaxed))
            peaks[(size_t) ch].store (peak, std::memory_order_relaxed);

        // Go idle once the channel has been quiet for a while (lets filters ring out first)
        if (! hasSignal && peak < 1.0e-6f && std::abs (s.comp.getGainReductionDb()) < 0.01f && s.transient.isSettled())
            s.active = false;
    }

    // Overheads / room bus processing, then into the reverb (pre bus fader)
    for (int k = 0; k < 2; ++k)
    {
        const auto bus = (size_t) (k == 0 ? Bus::Overheads : Bus::Room);
        busFx[(size_t) k].process (busLeft[bus], busRight[bus], n);
    }

    for (int k = 0; k < 2; ++k)
    {
        auto& send = busSends[k];
        send.setTargetValue (busSendParams[k] != nullptr ? juce::Decibels::decibelsToGain (busSendParams[k]->load(), -60.0f) : 0.0f);

        if (send.getCurrentValue() <= 0.0f && ! send.isSmoothing())
            continue;

        const auto bus = (size_t) (k == 0 ? Bus::Overheads : Bus::Room);
        for (int i = 0; i < n; ++i)
        {
            const float g = send.getNextValue();
            revL[i] += busLeft[bus][i] * g;
            revR[i] += busRight[bus][i] * g;
        }
        anySend = true;
    }

    // Shared reverb
    juce::Reverb::Parameters rp;
    rp.roomSize = reverbParams[0] != nullptr ? reverbParams[0]->load() * 0.01f : 0.55f;
    rp.damping  = reverbParams[1] != nullptr ? reverbParams[1]->load() * 0.01f : 0.45f;
    rp.width    = reverbParams[2] != nullptr ? reverbParams[2]->load() * 0.01f : 1.0f;
    rp.wetLevel = 1.0f;
    rp.dryLevel = 0.0f;
    rp.freezeMode = 0.0f;

    auto changed = [] (float a, float b) { return std::abs (a - b) > 1.0e-4f; };
    if (changed (rp.roomSize, lastReverb.roomSize) || changed (rp.damping, lastReverb.damping) || changed (rp.width, lastReverb.width))
    {
        reverb.setParameters (rp);
        lastReverb = rp;
    }

    reverbReturn.setTargetValue (reverbParams[3] != nullptr ? juce::Decibels::decibelsToGain (reverbParams[3]->load(), -60.0f) : 1.0f);

    // Keep running a little after the sends stop so the tail decays naturally
    if (anySend)
        reverbTail = (int) (sampleRate * 8.0);
    else
        reverbTail = juce::jmax (0, reverbTail - n);

    if (reverbTail > 0)
    {
        reverb.processStereo (revL, revR, n);
        for (int i = 0; i < n; ++i)
        {
            const float g = reverbReturn.getNextValue();
            directLeft[i]  += revL[i] * g;
            directRight[i] += revR[i] * g;
        }
    }
    else
    {
        reverbReturn.skip (n);
    }
}

} // namespace kumdrums
