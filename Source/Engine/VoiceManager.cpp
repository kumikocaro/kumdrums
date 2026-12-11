#include "VoiceManager.h"

#include <cmath>

namespace kumdrums
{

VoiceManager::VoiceManager (DiskStreamer& s)
    : streamer (s)
{
}

void VoiceManager::prepare (double newSampleRate, const VoiceConfig& newConfig)
{
    for (auto& v : voices)
        v->kill();

    sampleRate = newSampleRate;
    config = newConfig;
    config.maxPolyphony = juce::jmax (1, config.maxPolyphony);
    config.fadeVoices   = juce::jmax (1, config.fadeVoices);

    voices.clear();
    for (int i = 0; i < config.maxPolyphony + config.fadeVoices; ++i)
        voices.push_back (std::make_unique<DrumVoice>());

    if (scratch == nullptr)
        scratch = std::make_unique<VoiceScratch>();

    reinforcer.prepare (sampleRate);

    numActive.store (0);
}

void VoiceManager::setKit (const KitModel* newKit)
{
    for (auto& v : voices)
        v->kill();

    kit = newKit;
    reinforcer.reset();
    reinforceable.clear();

    if (kit != nullptr)
    {
        selector.prepare (*kit);

        // Side stick, cross stick, rim clicks: no synthesized crack / body under them
        for (auto& inst : kit->instruments)
        {
            const auto name = inst.name.toLowerCase();
            reinforceable.push_back (name.contains ("side") || name.contains ("cross") || name.contains ("xstick")
                                     || name.contains ("click") ? 0 : 1);
        }
    }

    numActive.store (0);
}

//==============================================================================
DrumVoice* VoiceManager::findFreeVoice() noexcept
{
    for (auto& v : voices)
        if (! v->isActive())
            return v.get();

    return nullptr;
}

DrumVoice* VoiceManager::findOldest (int instrument, int zone, bool sameZoneOnly) noexcept
{
    DrumVoice* oldest = nullptr;

    for (auto& v : voices)
    {
        if (! v->isActive() || v->isReleasing())
            continue;
        if (instrument >= 0 && v->getInstrument() != instrument)
            continue;
        if (sameZoneOnly && v->getZone() != zone)
            continue;
        if (oldest == nullptr || v->getAge() < oldest->getAge())
            oldest = v.get();
    }

    return oldest;
}

bool VoiceManager::stealOldest (int instrument, int zone, bool sameZoneOnly) noexcept
{
    auto* v = findOldest (instrument, zone, sameZoneOnly);

    if (v == nullptr)
        return false;

    v->choke (config.stealFadeMs);
    return true;
}

int VoiceManager::countPlaying (int instrument, int zone) const noexcept
{
    int n = 0;

    for (auto& v : voices)
        if (v->isActive() && ! v->isReleasing()
            && (instrument < 0 || v->getInstrument() == instrument)
            && (zone < 0 || v->getZone() == zone))
            ++n;

    return n;
}

void VoiceManager::noteOn (int note, int velocity) noexcept
{
    if (kit == nullptr || ! juce::isPositiveAndBelow (note, 128))
        return;

    const int instIndex = noteMaps != nullptr ? (*noteMaps)[(size_t) mapPreset.load (std::memory_order_relaxed)][(size_t) note]
                                              : kit->noteToInstrument[(size_t) note];

    if (instIndex < 0)
    {
        ignoredNotes[(size_t) note].fetch_add (1, std::memory_order_relaxed);
        return;
    }

    playInstrument (instIndex, velocity);
}

void VoiceManager::playInstrument (int instIndex, int velocity) noexcept
{
    if (kit == nullptr || voices.empty() || ! juce::isPositiveAndBelow (instIndex, (int) kit->instruments.size()))
        return;

    const auto* inst = &kit->instruments[(size_t) instIndex];
    const int note = instIndex;   // only used to tag voices

    const int channel = instrumentChannels != nullptr && instIndex < (int) instrumentChannels->size()
                          ? (*instrumentChannels)[(size_t) instIndex] : -1;
    const PieceSettings* piece = juce::isPositiveAndBelow (channel, (int) numChannels) ? &pieces[(size_t) channel] : nullptr;

    if (piece != nullptr)
        velocity = piece->boostVelocity (velocity);

    if (instIndex < maxTrackedInstruments)
    {
        hitVelocities[(size_t) instIndex].store ((uint8_t) juce::jlimit (1, 127, velocity), std::memory_order_relaxed);
        hitCounts[(size_t) instIndex].fetch_add (1, std::memory_order_relaxed);
    }

    LayerSelector::Selection selections[LayerSelector::maxSelections];
    const int numSelected = selector.select (*kit, instIndex, velocity, selections);

    if (numSelected == 0)
        return;

    // 1. Chokes
    for (int s = 0; s < numSelected; ++s)
    {
        const int group = inst->zones[(size_t) selections[s].zoneIndex].group;

        if (group == 0)
            continue;

        for (auto& v : voices)
        {
            if (! v->isActive() || v->isReleasing() || ! v->isChokedBy (group))
                continue;

            if (v->getInstrument() == instIndex && ! inst->groupChokesSelf)
                continue;

            v->choke (v->getOffTimeMs());
        }
    }

    int numPlayable = 0;
    for (int s = 0; s < numSelected; ++s)
        numPlayable += selections[s].variantIndex >= 0 ? 1 : 0;

    // Synthesized kick / snare layers
    if (piece != nullptr && numPlayable > 0 && Reinforcer::isReinforced (channel)
        && instIndex < (int) reinforceable.size() && reinforceable[(size_t) instIndex] != 0)
    {
        const float v = (float) velocity / 127.0f;
        reinforcer.trigger (channel, piece->layers, v * std::sqrt (v),
                            std::pow (2.0, (double) piece->semitones / 12.0), piece->gain);
    }

    // 2. Note polyphony
    if (inst->notePolyphony > 0)
        while (countPlaying (instIndex, -1) + numPlayable > inst->notePolyphony
               && stealOldest (instIndex, -1, false)) {}

    for (int s = 0; s < numSelected; ++s)
    {
        const auto& sel = selections[s];
        const auto& zone = inst->zones[(size_t) sel.zoneIndex];

        if (sel.variantIndex < 0)
            continue;   // choke-only

        // 3. Zone and global polyphony
        if (zone.polyphony > 0)
            while (countPlaying (instIndex, sel.zoneIndex) >= zone.polyphony
                   && stealOldest (instIndex, sel.zoneIndex, true)) {}

        while (countPlaying (-1, -1) >= config.maxPolyphony && stealOldest (-1, -1, false)) {}

        // 4. Allocate
        auto* voice = findFreeVoice();

        if (voice == nullptr)
        {
            // Every voice is busy: cut the quietest fading one.
            for (auto& v : voices)
                if (v->isReleasing() && (voice == nullptr || v->getEnvelope() < voice->getEnvelope()))
                    voice = v.get();

            if (voice == nullptr)
                voice = findOldest (-1, -1, false);

            if (voice == nullptr)
                return;

            voice->kill();
        }

        DrumVoice::StartParams params;
        params.kit        = kit;
        params.instrument = instIndex;
        params.zone       = sel.zoneIndex;
        params.variant    = sel.variantIndex;
        params.note       = note;
        params.channel    = channel;
        params.gain       = sel.gain;

        if (piece != nullptr)
        {
            params.gain        *= piece->gain;
            params.pitchRatio   = std::pow (2.0, (double) piece->semitones / 12.0);
            params.decaySeconds = piece->decaySeconds;
        }
        params.age        = ++ageCounter;
        params.sampleRate = sampleRate;

        voice->start (streamer, params);
    }
}

void VoiceManager::allNotesOff (bool immediately) noexcept
{
    for (auto& v : voices)
    {
        if (immediately)
            v->kill();
        else
            v->choke (config.stealFadeMs);
    }

    if (immediately)
        reinforcer.reset();
}

void VoiceManager::render (const BusOutputs& out, int numSamples) noexcept
{
    if (numSamples <= 0 || scratch == nullptr)
        return;

    for (auto& v : voices)
        if (v->isActive())
            v->render (out, numSamples, *scratch);

    reinforcer.render (out, numSamples);
}

void VoiceManager::handleMidi (const juce::MidiMessage& m) noexcept
{
    if (m.isNoteOn())
        noteOn (m.getNoteNumber(), m.getVelocity());
    else if (m.isAllSoundOff())
        allNotesOff (true);
    else if (m.isAllNotesOff())
        allNotesOff (false);
}

void VoiceManager::process (const BusOutputs& out, const juce::MidiBuffer& midi, int numSamples) noexcept
{
    int position = 0;

    for (const auto meta : midi)
    {
        const int eventPos = juce::jlimit (0, numSamples, meta.samplePosition);

        render (out.offsetBy (position), eventPos - position);
        position = eventPos;

        handleMidi (meta.getMessage());
    }

    render (out.offsetBy (position), numSamples - position);

    int active = 0;
    for (auto& v : voices)
        active += v->isActive() ? 1 : 0;

    numActive.store (active, std::memory_order_relaxed);
}

} // namespace kumdrums
