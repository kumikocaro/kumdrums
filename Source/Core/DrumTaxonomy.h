#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace kumdrums
{

enum class PieceKind { Kick, Snare, HiHat, RackTom, FloorTom, Ride, Crash, China, Splash, Cowbell, Other };

/** A sound of the kit as the taxonomy sees it: its name and its main note. */
struct NamedSound
{
    juce::String name;
    int note = -1;
};

/** One physical piece (a snare, a crash...) and the sounds that belong to it. */
struct PieceGroup
{
    PieceKind kind = PieceKind::Other;
    juce::String key;             // "crash_left", "tom2"...
    std::vector<int> members;     // indices into the input list
    int primary = -1;             // the plain hit (what a click plays)
};

/** The kit split into families, each ordered (toms high to low, crashes left to right). */
struct KitPieces
{
    std::vector<PieceGroup> kicks, snares, hats, racks, floors, rides, crashes, chinas, splashes, bells, others;

    /** Rack toms then floor toms: highest pitch first. */
    std::vector<const PieceGroup*> tomsHighToLow() const;
};

/** Groups a kit's sounds into pieces from their names (GM note as fallback). */
KitPieces groupKitPieces (const std::vector<NamedSound>& sounds);

/** Lower-case words of a name, letters and digits split: "Crash_left-tip2" -> crash left tip 2. */
juce::StringArray tokenizeName (const juce::String& name);

/** The name without the piece words: "Hihat_closed_shank" -> "CLOSED SHANK" ("HIT" when nothing is left). */
juce::String getArticulationLabel (const juce::String& name);

} // namespace kumdrums
