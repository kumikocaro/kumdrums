#pragma once

#include "OutputBus.h"
#include "Streaming/SamplePool.h"

#include <array>
#include <memory>
#include <vector>

namespace kumdrums
{

/** One channel (or channel pair) of a sample file, routed to a bus. */
struct MicSample
{
    int sourceId = -1;      // SamplePool id
    int sourceChannel = 0;  // first channel inside the file
    int numChannels = 0;    // 0 = every channel of the file (mono or stereo)
    Bus bus = Bus::Direct;
    float gain = 1.0f;      // linear
    float pan = 0.0f;       // -1..1 (balance for stereo, position for mono)
};

/**
    One recorded hit. SFZ: one stereo WAV. DrumGizmo: all the mics of one
    hit (kick in, kick out, OH L/R, room L/R...), played together.
*/
struct Variant
{
    juce::String name;
    std::vector<MicSample> mics;
    float gain = 1.0f;
};

enum class VariantMode : uint8_t
{
    Cycle,           // 1, 2, 3, 1, 2, 3...
    RandomNoRepeat   // random, never the same twice in a row
};

struct VelocityPoint
{
    int velocity;
    float gain;
};

/**
    A velocity layer. Equivalent to one SFZ <region> or one DrumGizmo
    velocity range. Several zones of the same instrument can trigger at once
    (e.g. multi-mic SFZ kits with one region per mic).
*/
struct Zone
{
    // Selection
    uint8_t loVel = 0, hiVel = 127;
    float loRand = 0.0f, hiRand = 1.0f;     // SFZ lorand / hirand
    int seqLength = 1, seqPosition = 1;     // SFZ round-robin
    std::vector<Variant> variants;          // round-robin pool inside the layer
    VariantMode variantMode = VariantMode::Cycle;

    // Amplitude
    float gain = 1.0f;                      // linear (SFZ volume)
    float velTrack = 1.0f;                  // 0..1 (SFZ amp_veltrack / 100)
    std::vector<VelocityPoint> velCurve;    // SFZ amp_velcurve_N, sorted

    // Voice control
    int group = 0;                          // choke group this zone belongs to (0 = none)
    std::vector<int> offBy;                 // groups that silence this zone
    float offTimeMs = 5.0f;                 // choke fade
    int polyphony = 0;                      // max voices of this zone (0 = unlimited)
    int64_t sampleOffset = 0;               // start frame (SFZ offset)

    juce::String label;

    bool matchesVelocity (int velocity) const noexcept { return velocity >= loVel && velocity <= hiVel; }

    /** Gain for a velocity (1..127), following SFZ semantics. */
    float velocityGain (int velocity) const noexcept;
};

/** Everything that answers to one MIDI note (a drum piece / articulation). */
struct Instrument
{
    juce::String name;
    std::vector<Zone> zones;
    int notePolyphony = 0;         // 0 = unlimited
    bool groupChokesSelf = true;   // SFZ: yes. DrumGizmo: a group only chokes *other* instruments.
};

enum class KitFormat : uint8_t { Sfz, DrumGizmo };

/**
    A parsed kit. Built by a parser, then made immutable and handed to the
    audio thread. Owns the SamplePool so sample ids stay valid while the
    model lives.
*/
struct KitModel
{
    juce::String name;
    juce::File file;
    KitFormat format = KitFormat::Sfz;

    std::vector<Instrument> instruments;
    std::array<int16_t, 128> noteToInstrument;   // -1 = unmapped
    std::unique_ptr<SamplePool> samples;
    juce::StringArray warnings;

    KitModel() { noteToInstrument.fill (-1); }

    const Instrument* getInstrumentForNote (int note) const noexcept
    {
        if (! juce::isPositiveAndBelow (note, 128))
            return nullptr;

        const auto index = noteToInstrument[(size_t) note];
        return index >= 0 ? &instruments[(size_t) index] : nullptr;
    }

    int getNumZones() const noexcept;
    int getNumVariants() const noexcept;

    /** Multi-line human-readable dump (debugging / tests). */
    juce::String describe() const;
};

/** "C1", "F#2"... with C4 = 60 (SFZ convention). */
juce::String getMidiNoteName (int note);

} // namespace kumdrums
