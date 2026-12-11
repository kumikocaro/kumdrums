#pragma once

#include "DrumVoice.h"
#include "Reinforcer.h"
#include "LayerSelector.h"
#include "Core/MidiMap.h"
#include "Core/Channels.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
#include <memory>
#include <vector>

namespace kumdrums
{

struct VoiceConfig
{
    int maxPolyphony   = 64;     // voices that can sound at full level
    int fadeVoices     = 16;     // extra voices so stolen / choked voices can fade out
    float stealFadeMs  = 3.0f;   // fade for voices stolen by polyphony limits
};

/**
    Turns MIDI into voices.

    On each note-on:
    1. LayerSelector picks the zones / variants (velocity, round-robin).
    2. Chokes: every playing voice whose zone has the new zone's group in
       off_by fades out with its own off time. DrumGizmo groups skip voices
       of the same instrument (groupChokesSelf = false).
    3. Polyphony: per-zone (SFZ polyphony), per-note (note_polyphony) and
       global (maxPolyphony) limits; the oldest voice is faded out.
    4. A free voice starts. Fading voices live in the extra `fadeVoices`
       pool; if even that runs out, the quietest fading voice is cut.

    Note-offs are ignored (one-shot drums). CC 120 / 123 stop everything.
    Events are sample-accurate: process() splits the block at each event.

    Realtime-safe except prepare() / setKit().
*/
/** Per-piece sound settings (one per mixer channel), applied when a hit starts. */
struct PieceSettings
{
    float semitones = 0.0f;      // tuning, -12..+12
    float gain = 1.0f;           // piece volume, every mic (close, OH, room)
    float decaySeconds = 0.0f;   // 0 = natural
    float boost = 0.0f;          // velocity levelling 0..1: every hit moves this far toward 127
    Reinforcer::Layers layers;   // kick / snare synthesized layers

    /** Velocity after the boost (1..127). */
    int boostVelocity (int velocity) const noexcept
    {
        const float v = (float) juce::jlimit (1, 127, velocity);
        return juce::jlimit (1, 127, juce::roundToInt (v + juce::jlimit (0.0f, 1.0f, boost) * (127.0f - v)));
    }
};

class VoiceManager
{
public:
    explicit VoiceManager (DiskStreamer& streamer);

    /** Non-realtime: allocates voices. */
    void prepare (double sampleRate, const VoiceConfig& config);

    /** Non-realtime, audio stopped: kills every voice and resets round-robin. */
    void setKit (const KitModel* kit);

    void process (const BusOutputs& out, const juce::MidiBuffer& midi, int numSamples) noexcept;

    void noteOn (int note, int velocity) noexcept;

    /** Plays an instrument directly (GUI pads), whatever the MIDI map. */
    void playInstrument (int instrument, int velocity) noexcept;

    /** Note maps for the current kit (owned by the engine); nullptr = the kit's own. */
    void setNoteMaps (const NoteMaps* maps) noexcept       { noteMaps = maps; }
    void setInstrumentChannels (const std::vector<int>* channels) noexcept { instrumentChannels = channels; }
    void setMidiMapPreset (int preset) noexcept            { mapPreset.store (juce::jlimit (0, numMidiMapPresets - 1, preset), std::memory_order_relaxed); }
    int getMidiMapPreset() const noexcept                  { return mapPreset.load (std::memory_order_relaxed); }

    /** Audio thread (before process): settings of each piece channel. New hits use them. */
    void setPieceSettings (int channel, const PieceSettings& s) noexcept
    {
        if (juce::isPositiveAndBelow (channel, (int) numChannels))
            pieces[(size_t) channel] = s;
    }

    static constexpr int maxTrackedInstruments = 256;

    /** Note-ons that the current MIDI map sends nowhere (counter per note). */
    uint32_t getIgnoredNoteCount (int note) const noexcept
    {
        return juce::isPositiveAndBelow (note, 128) ? ignoredNotes[(size_t) note].load (std::memory_order_relaxed) : 0;
    }

    /** Bumped on every hit of an instrument; the GUI flashes when it changes. */
    uint32_t getInstrumentHitCount (int instrument) const noexcept
    {
        return juce::isPositiveAndBelow (instrument, maxTrackedInstruments) ? hitCounts[(size_t) instrument].load (std::memory_order_relaxed) : 0;
    }
    int getInstrumentHitVelocity (int instrument) const noexcept
    {
        return juce::isPositiveAndBelow (instrument, maxTrackedInstruments) ? hitVelocities[(size_t) instrument].load (std::memory_order_relaxed) : 0;
    }
    void allNotesOff (bool immediately) noexcept;
    void render (const BusOutputs& out, int numSamples) noexcept;

    int getNumActiveVoices() const noexcept  { return numActive.load (std::memory_order_relaxed); }
    const Reinforcer& getReinforcer() const noexcept { return reinforcer; }
    int getNumVoices() const noexcept        { return (int) voices.size(); }
    const VoiceConfig& getConfig() const noexcept { return config; }
    LayerSelector& getSelector() noexcept    { return selector; }

private:
    DrumVoice* findFreeVoice() noexcept;
    DrumVoice* findOldest (int instrument, int zone, bool sameZoneOnly) noexcept;
    bool stealOldest (int instrument, int zone, bool sameZoneOnly) noexcept;   // fades it; false if none
    int countPlaying (int instrument, int zone) const noexcept;   // -1 = any
    void handleMidi (const juce::MidiMessage& m) noexcept;

    DiskStreamer& streamer;
    const KitModel* kit = nullptr;
    LayerSelector selector;
    VoiceConfig config;
    double sampleRate = 44100.0;

    std::vector<std::unique_ptr<DrumVoice>> voices;
    std::unique_ptr<VoiceScratch> scratch;
    uint64_t ageCounter = 0;
    std::atomic<int> numActive { 0 };

    const NoteMaps* noteMaps = nullptr;
    const std::vector<int>* instrumentChannels = nullptr;
    std::array<PieceSettings, numChannels> pieces {};
    Reinforcer reinforcer;
    std::vector<uint8_t> reinforceable;   // per instrument: gets the kick / snare layers (not side stick...)
    std::atomic<int> mapPreset { 0 };
    std::array<std::atomic<uint32_t>, maxTrackedInstruments> hitCounts {};
    std::array<std::atomic<uint8_t>, maxTrackedInstruments> hitVelocities {};
    std::array<std::atomic<uint32_t>, 128> ignoredNotes {};
};

} // namespace kumdrums
