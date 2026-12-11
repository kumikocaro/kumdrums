#pragma once

#include "Core/Channels.h"
#include "Engine/VoiceManager.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <cmath>

namespace kumdrums
{

/**
    Sound of each drum (like a drum module's instrument page), separate from the
    mixer: tuning, volume and decay of the whole piece, every mic included
    (close, overheads, room). Changes apply to the next hits.

    Parameter ids: "pc{channel}_tune" (semitones), "pc{channel}_volume" (dB),
    "pc{channel}_decay" (%, 100 = natural length), "pc{channel}_boost" (%,
    velocity levelling). Kick and snare also get synthesized layers:
    "pc{channel}_attack" (CLICK / CRACK, %), "pc{channel}_body" (SUB / BODY, %)
    and "pc{channel}_tone" (Hz).
*/
struct PieceControls
{
    static juce::String id (int channel, const char* name) { return "pc" + juce::String (channel) + "_" + name; }

    static constexpr const char* tune = "tune";
    static constexpr const char* volume = "volume";
    static constexpr const char* decay = "decay";
    static constexpr const char* boost = "boost";
    static constexpr const char* attack = "attack";
    static constexpr const char* body = "body";
    static constexpr const char* tone = "tone";

    /** Names of the synthesized layers on a channel (CLICK / SUB, CRACK / BODY). */
    static const char* attackName (int channel) noexcept { return channel == KickChannel ? "Click" : "Crack"; }
    static const char* bodyName (int channel) noexcept   { return channel == KickChannel ? "Sub" : "Body"; }
    static float defaultToneHz (int channel) noexcept    { return channel == KickChannel ? 55.0f : 190.0f; }

    /** 0..100 % -> linear peak gain (squared: fine control at low levels). */
    static float layerPercentToGain (float percent) noexcept
    {
        const float x = juce::jlimit (0.0f, 100.0f, percent) / 100.0f;
        return 0.8f * x * x;
    }

    static constexpr float maxSemitones = 12.0f;

    /** 100 % = natural; below that, the time to fall 60 dB goes from 4 s down to 50 ms. */
    static float decayPercentToSeconds (float percent) noexcept
    {
        if (percent >= 99.95f)
            return 0.0f;
        return 0.05f * std::pow (80.0f, juce::jlimit (0.0f, 100.0f, percent) / 100.0f);
    }

    static void addParameters (juce::AudioProcessorValueTreeState::ParameterLayout& layout)
    {
        using namespace juce;

        for (int c = 0; c < numChannels; ++c)
        {
            const String piece (getChannelName (c));
            auto group = std::make_unique<AudioProcessorParameterGroup> ("piece" + String (c), piece + " drum", "|");

            group->addChild (std::make_unique<AudioParameterFloat> (
                ParameterID { id (c, tune), 1 }, piece + " tune",
                NormalisableRange<float> (-maxSemitones, maxSemitones, 0.01f), 0.0f,
                AudioParameterFloatAttributes().withLabel ("st")
                    .withStringFromValueFunction ([] (float v, int)
                    {
                        if (std::abs (v) < 0.005f) return String ("0.00");
                        return (v > 0.0f ? "+" : "") + String (v, 2);
                    })));

            group->addChild (std::make_unique<AudioParameterFloat> (
                ParameterID { id (c, volume), 1 }, piece + " volume",
                NormalisableRange<float> (-30.0f, 6.0f, 0.1f), 0.0f,
                AudioParameterFloatAttributes().withLabel ("dB")
                    .withStringFromValueFunction ([] (float v, int) { return v <= -30.0f ? String ("-inf") : String (v, 1); })));

            group->addChild (std::make_unique<AudioParameterFloat> (
                ParameterID { id (c, decay), 1 }, piece + " decay",
                NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,
                AudioParameterFloatAttributes().withLabel ("%")
                    .withStringFromValueFunction ([] (float v, int)
                    {
                        const float s = decayPercentToSeconds (v);
                        return s <= 0.0f ? String ("NAT") : (s < 1.0f ? String (roundToInt (s * 1000.0f)) + " ms" : String (s, 2) + " s");
                    })));

            group->addChild (std::make_unique<AudioParameterFloat> (
                ParameterID { id (c, boost), 1 }, piece + " boost",
                NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f,
                AudioParameterFloatAttributes().withLabel ("%")
                    .withStringFromValueFunction ([] (float v, int) { return v < 0.05f ? String ("OFF") : String (roundToInt (v)) + " %"; })));

            if (Reinforcer::isReinforced (c))
            {
                auto percent = AudioParameterFloatAttributes().withLabel ("%")
                    .withStringFromValueFunction ([] (float v, int) { return v < 0.05f ? String ("OFF") : String (roundToInt (v)) + " %"; });
                const bool kick = c == KickChannel;

                group->addChild (std::make_unique<AudioParameterFloat> (
                    ParameterID { id (c, attack), 1 }, piece + " " + attackName (c),
                    NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f, percent));
                group->addChild (std::make_unique<AudioParameterFloat> (
                    ParameterID { id (c, body), 1 }, piece + " " + bodyName (c),
                    NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f, percent));

                NormalisableRange<float> range (kick ? 35.0f : 120.0f, kick ? 90.0f : 320.0f, 0.1f);
                group->addChild (std::make_unique<AudioParameterFloat> (
                    ParameterID { id (c, tone), 1 }, piece + " " + bodyName (c) + " tone",
                    range, defaultToneHz (c),
                    AudioParameterFloatAttributes().withLabel ("Hz")
                        .withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)) + " Hz"; })));
            }

            layout.add (std::move (group));
        }
    }

    void bind (juce::AudioProcessorValueTreeState& state)
    {
        for (int c = 0; c < numChannels; ++c)
        {
            params[(size_t) c][0] = state.getRawParameterValue (id (c, tune));
            params[(size_t) c][1] = state.getRawParameterValue (id (c, volume));
            params[(size_t) c][2] = state.getRawParameterValue (id (c, decay));
            params[(size_t) c][3] = state.getRawParameterValue (id (c, boost));
            params[(size_t) c][4] = state.getRawParameterValue (id (c, attack));   // null except kick / snare
            params[(size_t) c][5] = state.getRawParameterValue (id (c, body));
            params[(size_t) c][6] = state.getRawParameterValue (id (c, tone));
        }
    }

    /** Audio thread, before rendering. */
    void apply (VoiceManager& voices) const noexcept
    {
        for (int c = 0; c < numChannels; ++c)
        {
            const auto& p = params[(size_t) c];
            if (p[0] == nullptr)
                continue;

            PieceSettings s;
            s.semitones = p[0]->load (std::memory_order_relaxed);
            const float db = p[1]->load (std::memory_order_relaxed);
            s.gain = db <= -30.0f ? 0.0f : juce::Decibels::decibelsToGain (db);
            s.decaySeconds = decayPercentToSeconds (p[2]->load (std::memory_order_relaxed));
            s.boost = p[3] != nullptr ? p[3]->load (std::memory_order_relaxed) / 100.0f : 0.0f;

            if (p[4] != nullptr && p[5] != nullptr && p[6] != nullptr)
            {
                s.layers.attack = layerPercentToGain (p[4]->load (std::memory_order_relaxed));
                s.layers.body   = layerPercentToGain (p[5]->load (std::memory_order_relaxed));
                s.layers.toneHz = p[6]->load (std::memory_order_relaxed);
            }
            voices.setPieceSettings (c, s);
        }
    }

private:
    std::array<std::array<std::atomic<float>*, 7>, numChannels> params {};
};

} // namespace kumdrums
