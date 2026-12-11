#pragma once

#include "BusRouter.h"
#include "ResamplingReader.h"
#include "Core/KitModel.h"

#include <array>

namespace kumdrums
{

/** Shared render scratch, owned by the VoiceManager (voices render one at a time). */
struct VoiceScratch
{
    static constexpr int maxChannels = 32;    // all source channels of one voice
    static constexpr int blockFrames = 128;   // render sub-block

    float channels[maxChannels][blockFrames] {};
    float envelope[blockFrames] {};
};

/**
    Plays one Variant of one Zone: every mic of the hit, each routed to its
    bus with its own gain and pan.

    Mics that share a file (DrumGizmo multichannel WAVs) share one reader, so
    each file is streamed once per voice.

    Lifecycle: Idle -> Playing -> (Releasing: choke / steal fade) -> Idle.
    Realtime-safe; voices are preallocated by the VoiceManager.
*/
class DrumVoice
{
public:
    static constexpr int maxSources = 16;
    static constexpr int maxRoutes  = 32;

    struct StartParams
    {
        const KitModel* kit = nullptr;
        int instrument = -1;
        int zone = -1;
        int variant = -1;
        int note = -1;
        int channel = -1;      // mixer channel for the close mics (-1 = Direct)
        float gain = 1.0f;     // velocity gain from the LayerSelector (x piece volume)
        double pitchRatio = 1.0;   // piece tuning (1 = as recorded)
        float decaySeconds = 0.0f; // piece decay: time to fall 60 dB (0 = natural length)
        uint64_t age = 0;      // trigger order, for stealing
        double sampleRate = 44100.0;
    };

    /** Returns false if nothing could be started. */
    bool start (DiskStreamer& streamer, const StartParams& params) noexcept;

    /** Fades out over fadeMs and frees itself. Calling again only shortens the fade. */
    void choke (float fadeMs) noexcept;

    /** Stops immediately (may click). */
    void kill() noexcept;

    /** Adds numSamples into the buses, starting at their pointers. */
    void render (const BusOutputs& out, int numSamples, VoiceScratch& scratch) noexcept;

    bool isActive() const noexcept     { return active; }
    bool isReleasing() const noexcept  { return releasing; }
    int getInstrument() const noexcept { return instrument; }
    int getZone() const noexcept       { return zoneIndex; }
    int getNote() const noexcept       { return note; }
    uint64_t getAge() const noexcept   { return age; }
    float getEnvelope() const noexcept { return envelope; }

    /** True if this voice's zone lists `group` in off_by. */
    bool isChokedBy (int group) const noexcept;

    /** Choke fade of this voice's zone. */
    float getOffTimeMs() const noexcept { return zone != nullptr ? zone->offTimeMs : 5.0f; }

private:
    struct Source
    {
        int sourceId = -1;
        int scratchChannel = 0;
        ResamplingReader reader;
    };

    struct Route
    {
        int scratchChannel = 0;   // first channel in scratch
        bool stereo = false;
        Bus bus = Bus::Direct;
        float gainL = 0.0f, gainR = 0.0f;
    };

    std::array<Source, maxSources> sources;
    std::array<Route, maxRoutes> routes;
    int numSources = 0, numRoutes = 0;

    const Zone* zone = nullptr;
    int instrument = -1, zoneIndex = -1, note = -1, channel = -1;
    uint64_t age = 0;
    double sampleRate = 44100.0;

    bool active = false;
    bool releasing = false;
    float envelope = 1.0f;
    float envelopeStep = 0.0f;
    float decayGain = 1.0f;       // piece decay envelope (exponential)
    float decayCoeff = 1.0f;      // per sample, 1 = off
    int holdSamples = 0;          // the attack plays untouched before the decay starts
};

} // namespace kumdrums
