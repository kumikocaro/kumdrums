#pragma once

#include "ChannelMixer.h"
#include "MasterBus.h"
#include "PieceControls.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <map>
#include <vector>

namespace kumdrums
{

/**
    Starting points for the whole mix: channel strips, overheads / room
    processing, buses, reverb, master bus, and the kick / snare boost and
    synth layers. A preset first puts every one of those at its default,
    so presets don't stack.

    Untouched: the kit (and kit builder), the MIDI map, "mix to main", and
    each drum's tune / volume / decay.
*/
struct MixPreset
{
    juce::String name;
    std::vector<std::pair<juce::String, float>> values;   // parameter id -> value in its units
};

namespace mixpresets
{
    inline juce::String ch (int channel, const char* p)         { return ChannelParamIds::id (channel, p); }
    inline juce::String pc (int channel, const char* p)         { return PieceControls::id (channel, p); }
    inline juce::String busId (int k, const char* p)            { return BusProcessor::id (k, p); }

    using Values = std::vector<std::pair<juce::String, float>>;

    inline void add (Values& v, const Values& more) { v.insert (v.end(), more.begin(), more.end()); }

    /** One parametric EQ band switched on (band 0..7; type as dsp::EqBandType). */
    inline Values eq (int c, int band, dsp::EqBandType type, float freq, float gain = 0.0f, float q = 0.7071f, int slope = 1)
    {
        using P = ParametricEq;
        return { { P::paramId (c, band, P::BandOn), 1 }, { P::paramId (c, band, P::BandType), (float) type },
                 { P::paramId (c, band, P::BandFreq), freq }, { P::paramId (c, band, P::BandGain), gain },
                 { P::paramId (c, band, P::BandQ), q }, { P::paramId (c, band, P::BandSlope), (float) slope } };
    }

    using T = dsp::EqBandType;

    /** Low cut, low shelf at 100 Hz, a bell, high shelf at 8 kHz (any of them skipped when 0). */
    inline Values simpleEq (int c, float lowCut, float low, float midFreq, float mid, float high)
    {
        Values v;
        if (lowCut > 0.0f)  add (v, eq (c, 0, T::LowCut, lowCut));
        if (low != 0.0f)    add (v, eq (c, 1, T::LowShelf, 100.0f, low));
        if (mid != 0.0f)    add (v, eq (c, 3, T::Bell, midFreq, mid, 1.0f));
        if (high != 0.0f)   add (v, eq (c, 6, T::HighShelf, 8000.0f, high));
        return v;
    }

    /** Shell drums (kick, snare, toms): EQ, gate, transient, comp. */
    inline Values shell (int c, float hpf, float low, float midFreq, float mid, float high,
                         float gateDb, float attack, float sustain, float thr, float ratio, float makeup)
    {
        Values v = simpleEq (c, hpf, low, midFreq, mid, high);
        add (v, { { ch (c, ChannelParamIds::transAttack), attack }, { ch (c, ChannelParamIds::transSustain), sustain },
                   { ch (c, ChannelParamIds::compOn), 1 }, { ch (c, ChannelParamIds::compThreshold), thr },
                   { ch (c, ChannelParamIds::compRatio), ratio }, { ch (c, ChannelParamIds::compAttack), 8 },
                   { ch (c, ChannelParamIds::compRelease), 100 }, { ch (c, ChannelParamIds::compMakeup), makeup } });
        if (gateDb < 0.0f)
            add (v, { { ch (c, ChannelParamIds::gateOn), 1 }, { ch (c, ChannelParamIds::gateThreshold), gateDb },
                      { ch (c, ChannelParamIds::gateRelease), c == KickChannel ? 60.0f : 150.0f } });
        return v;
    }

    /** Master bus that brings raw multi-mic drums (25 dB crest factor) to a produced level. */
    inline Values loudMaster (float faderDb, float makeupDb)
    {
        return { { MasterParamIds::compOn, 1 }, { MasterParamIds::compThreshold, -26 }, { MasterParamIds::compRatio, 4 },
                 { MasterParamIds::compAttack, 10 }, { MasterParamIds::compRelease, 100 }, { MasterParamIds::compMix, 100 },
                 { MasterParamIds::compMakeup, makeupDb },
                 { MasterParamIds::satOn, 1 }, { MasterParamIds::satDrive, 6 }, { MasterParamIds::satMix, 60 },
                 { MasterParamIds::limitOn, 1 }, { MasterParamIds::limitCeiling, -0.5f }, { "master", faderDb } };
    }

    /** Tight, clicky, loud: the modern metal starting point. */
    inline Values modernMetal()
    {
        Values v;
        // Makeup stays low: boost, synth layers and the transient attack already add level
        add (v, shell (KickChannel,  30, 4, 400, -6, 5, -38, 40, -20, -20, 4, 0));
        add (v, shell (SnareChannel, 80, 2, 900, -3, 4, 0, 30, 0, -22, 4, 0));
        for (int t = Tom1Channel; t <= Tom4Channel; ++t)
            add (v, shell (t, 50, 2, 500, -4, 3, -40, 25, -10, -20, 3, 0));

        add (v, { { pc (KickChannel, PieceControls::boost), 80 }, { pc (KickChannel, PieceControls::attack), 40 },
                  { pc (KickChannel, PieceControls::body), 30 },  { pc (KickChannel, PieceControls::tone), 50 },
                  { pc (SnareChannel, PieceControls::boost), 50 }, { pc (SnareChannel, PieceControls::attack), 25 },
                  { pc (SnareChannel, PieceControls::body), 15 },  { pc (SnareChannel, PieceControls::tone), 200 },
                  { pc (Tom1Channel, PieceControls::boost), 40 },  { pc (Tom2Channel, PieceControls::boost), 40 },
                  { pc (Tom3Channel, PieceControls::boost), 40 },  { pc (Tom4Channel, PieceControls::boost), 40 } });

        // Cymbals and hats: out of the low end
        add (v, simpleEq (HiHatChannel, 300, 0, 0, 0, 1.5f));
        for (int c : { RideChannel, Crash1Channel, Crash2Channel, CymbalsChannel })
            add (v, simpleEq (c, 250, 0, 0, 0, 0));

        // Snare plate-ish tail
        add (v, { { ch (SnareChannel, ChannelParamIds::send), -18 },
                  { ReverbParamIds::size, 45 }, { ReverbParamIds::damping, 55 } });

        // Overheads: cymbals only. Room: compressed, blended in
        add (v, { { busId (0, BusProcessor::hpf), 250 }, { busId (0, BusProcessor::high), 2 },
                  { busId (1, BusProcessor::hpf), 60 },
                  { busId (1, BusProcessor::compOn), 1 }, { busId (1, BusProcessor::compThreshold), -28 },
                  { busId (1, BusProcessor::compRatio), 8 }, { busId (1, BusProcessor::compAttack), 1 },
                  { busId (1, BusProcessor::compRelease), 120 }, { busId (1, BusProcessor::compMakeup), 8 },
                  { busId (1, BusProcessor::compMix), 50 }, { "room", -4 } });

        // Master: bus compression, saturation, then the fader drives the limiter to a finished-mix
        // level (about -14 dBFS RMS on a full groove with DRSKit, peaks at -0.5 dBFS)
        add (v, loudMaster (12.0f, 5.0f));
        return v;
    }

    /** Light touch: a little EQ and compression, room glued in. */
    inline Values naturalRock()
    {
        Values v = simpleEq (KickChannel, 0, 2, 0, 0, 2);
        add (v, { { ch (KickChannel, ChannelParamIds::compOn), 1 }, { ch (KickChannel, ChannelParamIds::compThreshold), -16 },
                  { ch (KickChannel, ChannelParamIds::compRatio), 3 }, { ch (KickChannel, ChannelParamIds::compMakeup), 2 },
                  { ch (SnareChannel, ChannelParamIds::compOn), 1 }, { ch (SnareChannel, ChannelParamIds::compThreshold), -18 },
                  { ch (SnareChannel, ChannelParamIds::compRatio), 3 }, { ch (SnareChannel, ChannelParamIds::compMakeup), 2 },
                  { ch (SnareChannel, ChannelParamIds::send), -20 },
                  { busId (1, BusProcessor::compOn), 1 }, { busId (1, BusProcessor::compThreshold), -20 },
                  { busId (1, BusProcessor::compRatio), 4 }, { busId (1, BusProcessor::compAttack), 10 },
                  { busId (1, BusProcessor::compMakeup), 3 }, { busId (1, BusProcessor::compMix), 40 },
                  { MasterParamIds::compOn, 1 }, { MasterParamIds::compThreshold, -22 }, { MasterParamIds::compRatio, 2.5f },
                  { MasterParamIds::compAttack, 20 }, { MasterParamIds::compRelease, 150 }, { MasterParamIds::compMakeup, 3 },
                  { MasterParamIds::limitOn, 1 }, { MasterParamIds::limitCeiling, -0.5f }, { "master", 9 } });
        return v;
    }

    inline Values with (Values base, const Values& changes)
    {
        for (auto& [id, value] : changes)
        {
            bool replaced = false;
            for (auto& entry : base)
                if (entry.first == id) { entry.second = value; replaced = true; }
            if (! replaced)
                base.emplace_back (id, value);
        }
        return base;
    }
}

inline const std::vector<MixPreset>& getMixPresets()
{
    using namespace mixpresets;

    static const std::vector<MixPreset> presets
    {
        { "Clean (all neutral)", {} },

        { "Modern metal", modernMetal() },

        { "Crushed rooms", with (modernMetal(), {
            { busId (1, BusProcessor::compThreshold), -38 }, { busId (1, BusProcessor::compRatio), 20 },
            { busId (1, BusProcessor::compMakeup), 16 }, { busId (1, BusProcessor::compMix), 100 },
            { busId (1, BusProcessor::compRelease), 200 }, { "room", 0 } }) },

        { "Dry and tight", with (modernMetal(), {
            { ch (KickChannel, ChannelParamIds::transSustain), -50 }, { ch (SnareChannel, ChannelParamIds::transSustain), -35 },
            { ch (SnareChannel, ChannelParamIds::gateOn), 1 }, { ch (SnareChannel, ChannelParamIds::gateThreshold), -34 },
            { ch (SnareChannel, ChannelParamIds::gateRelease), 120 },
            { ch (SnareChannel, ChannelParamIds::send), -60 }, { "room", -60 }, { "overheads", -3 } }) },

        { "Saturated", with (modernMetal(), {
            { ch (KickChannel, ChannelParamIds::satOn), 1 },  { ch (KickChannel, ChannelParamIds::satDrive), 9 },
            { ch (KickChannel, ChannelParamIds::satMix), 60 },
            { ch (SnareChannel, ChannelParamIds::satOn), 1 }, { ch (SnareChannel, ChannelParamIds::satDrive), 10 },
            { ch (SnareChannel, ChannelParamIds::satMix), 60 },
            { MasterParamIds::satDrive, 10 }, { MasterParamIds::satMix, 80 } }) },

        { "Natural rock", naturalRock() },
    };
    return presets;
}

/** Parameters a mix preset owns (everything except kit / routing settings and tune / volume / decay). */
inline bool isMixParameter (const juce::String& id)
{
    if (id == "midiMap" || id == "mixToMain")
        return false;

    if (id.startsWith ("pc"))
        return id.endsWith ("_" + juce::String (PieceControls::boost)) || id.endsWith ("_" + juce::String (PieceControls::attack))
            || id.endsWith ("_" + juce::String (PieceControls::body)) || id.endsWith ("_" + juce::String (PieceControls::tone));

    return true;
}

/** Message thread. Every mix parameter back to default, then the preset's values. Returns false for a bad index. */
inline bool applyMixPreset (juce::AudioProcessorValueTreeState& state, int index)
{
    const auto& presets = getMixPresets();
    if (! juce::isPositiveAndBelow (index, (int) presets.size()))
        return false;

    auto set = [] (juce::RangedAudioParameter& p, float normalised)
    {
        if (std::abs (p.getValue() - normalised) < 1.0e-6f)
            return;
        p.beginChangeGesture();
        p.setValueNotifyingHost (normalised);
        p.endChangeGesture();
    };

    // Final value of each parameter first, so nothing jumps through its default on the way
    std::map<juce::String, float> target;
    for (auto* param : state.processor.getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (param); p != nullptr && isMixParameter (p->getParameterID()))
            target[p->getParameterID()] = p->getDefaultValue();

    for (auto& [id, value] : presets[(size_t) index].values)
        if (auto* p = state.getParameter (id))
            target[id] = p->convertTo0to1 (value);
        else
            jassertfalse;   // typo in a preset

    for (auto& [id, normalised] : target)
        if (auto* p = state.getParameter (id))
            set (*p, normalised);

    return true;
}

} // namespace kumdrums
