#pragma once

#include "Channels.h"

#include <array>

namespace kumdrums
{

/**
    Kit builder slots: parts of the kit that can come from another kit.
    Toms and cymbals move as a set (kits have different numbers of them);
    percussion always stays with the base kit.
*/
enum KitSlot : int
{
    KickSlot = 0, SnareSlot, HiHatSlot, TomsSlot, RideSlot, CymbalsSlot,
    numKitSlots
};

inline const char* getKitSlotId (int slot)
{
    static const char* ids[] = { "kick", "snare", "hihat", "toms", "ride", "cymbals" };
    return juce::isPositiveAndBelow (slot, (int) numKitSlots) ? ids[slot] : "";
}

inline const char* getKitSlotName (int slot)
{
    static const char* names[] = { "Kick", "Snare", "Hi-Hat", "Toms", "Ride", "Cymbals" };
    return juce::isPositiveAndBelow (slot, (int) numKitSlots) ? names[slot] : "";
}

/** Slot of a mixer channel, -1 for percussion (always from the base kit). */
inline int getSlotForChannel (int channel)
{
    switch (channel)
    {
        case KickChannel:   return KickSlot;
        case SnareChannel:  return SnareSlot;
        case HiHatChannel:  return HiHatSlot;
        case Tom1Channel: case Tom2Channel: case Tom3Channel: case Tom4Channel: return TomsSlot;
        case RideChannel:   return RideSlot;
        case Crash1Channel: case Crash2Channel: case CymbalsChannel: return CymbalsSlot;
        default:            return -1;
    }
}

/**
    What to load: a base kit, and optionally other kits for some slots
    (e.g. DRSKit with the Aasimonster kick and the CrocellKit snare).
    An empty slot file, or the base file itself, means "from the base kit".
*/
struct KitRecipe
{
    juce::File base;
    std::array<juce::File, numKitSlots> pieces {};

    juce::File sourceFor (int slot) const
    {
        const auto& f = pieces[(size_t) slot];
        return f == juce::File() ? base : f;
    }

    bool hasCustomPieces() const
    {
        for (auto& f : pieces)
            if (f != juce::File() && f != base)
                return true;
        return false;
    }

    bool operator== (const KitRecipe& o) const { return base == o.base && pieces == o.pieces; }
    bool operator!= (const KitRecipe& o) const { return ! (*this == o); }
};

} // namespace kumdrums
