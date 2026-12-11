#pragma once

#include "Core/DrumTaxonomy.h"
#include "Core/KitInfo.h"

#include <juce_graphics/juce_graphics.h>

namespace kumdrums
{


/**
    One physical piece of the kit (a snare, a crash...) with every
    articulation that belongs to it (snare: hit, rim, rest, whisker...).

    Geometry is normalised: x and y are fractions of the view's width and
    height, `size` is a fraction of the view's smaller side (radius for round
    pieces, half-width for the kick).
*/
struct DrumPiece
{
    PieceKind kind = PieceKind::Other;
    juce::String key;                   // grouping key, e.g. "crash_left", "tom2"
    juce::String label;                 // "CRASH L", "TOM 2"
    std::vector<int> articulations;     // indices into KitInfo::articulations
    int primary = -1;                   // the articulation a click plays
    int channel = -1;                   // mixer channel (ChannelId)

    juce::Point<float> centre;
    float size = 0.05f;

    bool isCymbal() const noexcept
    {
        return kind == PieceKind::Ride || kind == PieceKind::Crash || kind == PieceKind::China
            || kind == PieceKind::Splash || kind == PieceKind::HiHat;
    }
};

/** Groups the kit's articulations into pieces and lays them out like a kit seen from above. */
std::vector<DrumPiece> buildDrumPieces (const KitInfo& kit);

/** Articulation name without the piece words: "Hihat_closed_shank" -> "CLOSED SHANK". */
juce::String getArticulationLabel (const DrumPiece& piece, const ArticulationInfo& articulation);

} // namespace kumdrums
