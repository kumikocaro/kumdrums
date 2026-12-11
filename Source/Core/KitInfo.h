#pragma once

#include "KitModel.h"
#include "MidiMap.h"
#include "Channels.h"

#include <algorithm>
#include <tuple>

namespace kumdrums
{

/** What the GUI needs to know about one instrument (a drum articulation). */
struct ArticulationInfo
{
    int instrument = -1;          // index in KitModel::instruments
    juce::String name;
    std::vector<int> notes;       // MIDI notes that play it (first = main)
    int numLayers = 0;            // velocity zones
    int numVariants = 0;          // total round-robin hits
    int chokeGroup = 0;           // 0 = none
    int channel = -1;             // mixer channel (ChannelId)
    bool chokable = false;        // something can silence it
};

/**
    A copy of the kit's structure for the GUI. Built once per kit on the
    loader thread, so the editor never touches the live KitModel.
*/
struct KitInfo
{
    juce::String name;
    KitFormat format = KitFormat::Sfz;
    std::vector<ArticulationInfo> articulations;
    size_t residentBytes = 0;
    int preloadFrames = 0;
    NoteMaps noteMaps {};   // per MIDI map preset: note -> instrument

    /** Notes that play an instrument under a preset. The first one is the one to show:
        notes in the common drum range (35..81) come before the extended ones. */
    std::vector<int> notesFor (int instrument, int preset) const
    {
        std::vector<int> notes;
        const auto& map = noteMaps[(size_t) juce::jlimit (0, numMidiMapPresets - 1, preset)];
        for (int n = 0; n < 128; ++n)
            if (map[(size_t) n] == instrument)
                notes.push_back (n);

        std::stable_sort (notes.begin(), notes.end(), [] (int a, int b)
        {
            const bool mainA = a >= 35 && a <= 81, mainB = b >= 35 && b <= 81;
            return mainA != mainB ? mainA : a < b;
        });
        return notes;
    }

    bool isEmpty() const noexcept { return articulations.empty(); }
};

inline KitInfo makeKitInfo (const KitModel& kit)
{
    KitInfo info;
    info.name = kit.name;
    info.format = kit.format;

    info.noteMaps = buildAllNoteMaps (kit);

    const auto channels = computeInstrumentChannels (kit);

    if (kit.samples != nullptr)
    {
        info.residentBytes = kit.samples->getResidentBytes();
        info.preloadFrames = kit.samples->getPreloadFrames();
    }

    for (int i = 0; i < (int) kit.instruments.size(); ++i)
    {
        const auto& inst = kit.instruments[(size_t) i];
        ArticulationInfo a;
        a.instrument = i;
        a.name = inst.name;
        a.channel = channels[(size_t) i];

        // Multi-mic SFZ kits have one zone per mic: count velocity ranges and
        // distinct takes (round-robin slot x variant), not zones.
        std::vector<std::pair<int, int>> layers;
        std::vector<std::tuple<int, int, int, float, size_t>> takes;

        for (auto& z : inst.zones)
        {
            if (z.group != 0) a.chokeGroup = z.group % 100000;   // kit builder offsets other kits by 100000
            if (! z.offBy.empty()) a.chokable = true;

            if (z.variants.empty())
                continue;   // choke-only

            const std::pair<int, int> range { z.loVel, z.hiVel };
            if (std::find (layers.begin(), layers.end(), range) == layers.end())
                layers.push_back (range);

            for (size_t v = 0; v < z.variants.size(); ++v)
            {
                const auto take = std::make_tuple ((int) z.loVel, (int) z.hiVel, z.seqPosition, z.loRand, v);
                if (std::find (takes.begin(), takes.end(), take) == takes.end())
                    takes.push_back (take);
            }
        }

        a.numLayers = (int) layers.size();
        a.numVariants = (int) takes.size();

        for (int note = 0; note < 128; ++note)
            if (kit.noteToInstrument[(size_t) note] == i)
                a.notes.push_back (note);

        if (! a.notes.empty())   // unmapped instruments can't be played
            info.articulations.push_back (std::move (a));
    }

    return info;
}

} // namespace kumdrums
