#pragma once

#include "DrumTaxonomy.h"
#include "KitModel.h"

#include <algorithm>

namespace kumdrums
{

/**
    Fixed mixer channels, one per kind of piece. Fixed so every kit exposes
    the same automatable parameters (Kick EQ, Snare comp...).
*/
enum ChannelId : int
{
    KickChannel = 0, SnareChannel, HiHatChannel,
    Tom1Channel, Tom2Channel, Tom3Channel, Tom4Channel,
    RideChannel, Crash1Channel, Crash2Channel, CymbalsChannel, PercChannel,
    numChannels
};

inline const char* getChannelName (int channel)
{
    static const char* names[] = { "Kick", "Snare", "Hi-Hat", "Tom 1", "Tom 2", "Tom 3", "Tom 4",
                                   "Ride", "Crash 1", "Crash 2", "Cymbals", "Perc" };
    return juce::isPositiveAndBelow (channel, (int) numChannels) ? names[channel] : "Perc";
}

/** Channel for every sound of the kit (index = position in the list given to groupKitPieces). */
inline std::vector<int> assignChannels (const KitPieces& pieces, size_t numSounds)
{
    std::vector<int> channel (numSounds, PercChannel);
    auto put = [&] (const PieceGroup& g, int ch) { for (auto m : g.members) channel[(size_t) m] = ch; };

    for (auto& g : pieces.kicks)  put (g, KickChannel);
    for (auto& g : pieces.snares) put (g, SnareChannel);
    for (auto& g : pieces.hats)   put (g, HiHatChannel);
    for (auto& g : pieces.rides)  put (g, RideChannel);

    const auto toms = pieces.tomsHighToLow();
    for (size_t i = 0; i < toms.size(); ++i)
        put (*toms[i], Tom1Channel + (int) std::min<size_t> (i, 3));

    for (size_t i = 0; i < pieces.crashes.size(); ++i)
        put (pieces.crashes[i], i == 0 ? Crash1Channel : (i == 1 ? Crash2Channel : CymbalsChannel));

    for (auto& g : pieces.chinas)   put (g, CymbalsChannel);
    for (auto& g : pieces.splashes) put (g, CymbalsChannel);
    return channel;
}

/** Mixer channel of every instrument of a kit (by piece: kick, snare, toms...). */
inline std::vector<int> computeInstrumentChannels (const KitModel& kit)
{
    std::vector<NamedSound> sounds;
    for (int i = 0; i < (int) kit.instruments.size(); ++i)
    {
        int firstNote = -1;
        for (int n = 0; n < 128 && firstNote < 0; ++n)
            if (kit.noteToInstrument[(size_t) n] == i)
                firstNote = n;
        sounds.push_back ({ kit.instruments[(size_t) i].name, firstNote });
    }
    return assignChannels (groupKitPieces (sounds), sounds.size());
}

} // namespace kumdrums
