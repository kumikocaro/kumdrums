#include "MidiMap.h"
#include "DrumTaxonomy.h"

#include <cmath>

namespace kumdrums
{

const char* getMidiMapPresetName (MidiMapPreset preset)
{
    switch (preset)
    {
        case MidiMapPreset::GeneralMidi:      return "General MIDI";
        case MidiMapPreset::SuperiorDrummer3: return "Superior Drummer 3";
        case MidiMapPreset::Kit:              break;
    }
    return "Kit";
}

namespace
{
    enum class Slot { Kick, Snare, HiHat, Tom, Ride, Crash1, Crash2, Crash3, Splash, China, Cowbell };

    /** What a note means: which piece, and words that describe the articulation. */
    struct Target
    {
        Slot slot;
        const char* want = "";    // words that should appear in the articulation name
        const char* avoid = "";   // words that should not
        int tom = 0, tomCount = 0;  // for toms: position (0 = highest) among tomCount
    };

    // Shared word lists
    constexpr const char* special = "whisker brush brushes chain swirl";

    Target kick()                         { return { Slot::Kick, "", "whisker brush" }; }
    Target snare (const char* want, const char* avoid) { return { Slot::Snare, want, avoid }; }
    Target hat (const char* want, const char* avoid)   { return { Slot::HiHat, want, avoid }; }
    Target tom (int index, int count, const char* want = "center", const char* avoid = "rim rimshot whisker brush")
    {
        return { Slot::Tom, want, avoid, index, count };
    }
    Target cym (Slot slot, const char* want, const char* avoid) { return { slot, want, avoid }; }

    // Articulation flavours
    Target snCenter()   { return snare ("center centre hit", "rim side stick sidestick rest mute edge flam ruff circle whisker brush swirl"); }
    Target snRimshot()  { return snare ("rimshot rim shot", "only side stick sidestick whisker brush"); }
    Target snSide()     { return snare ("sidestick side stick xstick cross rim", "shot whisker brush"); }
    Target snEdge()     { return snare ("edge", "rim side stick whisker brush"); }
    Target snRimOnly()  { return snare ("rim only", "shot whisker brush"); }
    Target snFlam()     { return snare ("flam ruff drag", "rim side whisker brush"); }
    Target snMuted()    { return snare ("mute muted rest choke dead", "rim whisker brush"); }
    Target snBrush()    { return snare ("swirl brush whisker", ""); }

    Target hhClosed()   { return hat ("closed tip", "open semi half foot pedal shank edge bell whisker brush"); }
    Target hhClosedEdge() { return hat ("closed edge shank", "open semi foot pedal bell whisker brush"); }
    Target hhTight()    { return hat ("tight closed", "open semi foot pedal whisker brush"); }
    Target hhPedal()    { return hat ("foot pedal", "open splash whisker brush"); }
    Target hhSplash()   { return hat ("splash foot pedal open", "whisker brush"); }
    Target hhSemi()     { return hat ("semi half open", "closed foot pedal whisker brush"); }
    Target hhOpen()     { return hat ("open edge shank", "closed semi half foot pedal whisker brush"); }
    Target hhOpenTip()  { return hat ("open tip", "closed semi half foot pedal whisker brush"); }
    Target hhBell()     { return hat ("bell closed", "open foot pedal whisker brush"); }

    Target rideBow()      { return cym (Slot::Ride, "tip bow", "bell chain rest mute crash whisker brush"); }
    Target rideShank()    { return cym (Slot::Ride, "shank bow", "bell chain rest mute whisker brush"); }
    Target rideBell()     { return cym (Slot::Ride, "bell tip", "chain whisker brush"); }
    Target rideBellShank(){ return cym (Slot::Ride, "bell shank", "chain whisker brush"); }
    Target rideCrash()    { return cym (Slot::Ride, "crash edge shank", "bell chain whisker brush"); }
    Target rideMute()     { return cym (Slot::Ride, "rest mute choke grab", "whisker brush"); }

    Target crash (Slot s)     { return cym (s, "crash shank edge", "bell mute choke rest whisker brush"); }
    Target crashTip (Slot s)  { return cym (s, "tip bow", "bell mute choke rest whisker brush"); }
    Target crashBell (Slot s) { return cym (s, "bell", "whisker brush"); }
    Target crashMute (Slot s) { return cym (s, "mute choke rest grab", "whisker brush"); }

    using Table = std::vector<std::pair<int, Target>>;

    const Table& generalMidiTable()
    {
        static const Table t {
            { 35, kick() }, { 36, kick() },
            { 37, snSide() }, { 38, snCenter() }, { 40, snCenter() },
            { 42, hhClosed() }, { 44, hhPedal() }, { 46, hhOpen() },
            { 50, tom (0, 6) }, { 48, tom (1, 6) }, { 47, tom (2, 6) }, { 45, tom (3, 6) }, { 43, tom (4, 6) }, { 41, tom (5, 6) },
            { 49, crash (Slot::Crash1) }, { 57, crash (Slot::Crash2) },
            { 51, rideBow() }, { 59, rideBow() }, { 53, rideBell() },
            { 52, crash (Slot::China) }, { 55, crash (Slot::Splash) }, { 56, { Slot::Cowbell } },
        };
        return t;
    }

    /** Superior Drummer 3 default map (community reference: Studio One "Superior Drummer 3.pitchlist"). */
    const Table& superiorDrummer3Table()
    {
        // Cymbal positions: Cy2 = main crash, Cy4 = second crash, Cy3 = splash, Cy5 = china, Cy1 = extra crash
        constexpr Slot cy1 = Slot::Crash3, cy2 = Slot::Crash1, cy3 = Slot::Splash, cy4 = Slot::Crash2, cy5 = Slot::China;

        static const Table t {
            // Kick
            { 34, kick() }, { 35, kick() }, { 36, kick() },
            // Snare
            { 38, snCenter() }, { 125, snCenter() }, { 4, snCenter() },
            { 33, snEdge() }, { 37, snSide() }, { 2, snSide() }, { 3, snSide() },
            { 40, snRimshot() }, { 71, snRimOnly() }, { 39, snFlam() }, { 69, snFlam() },
            { 68, snMuted() }, { 66, snBrush() }, { 67, snBrush() },
            // Hi-hat
            { 11, hhClosed() }, { 42, hhClosed() }, { 61, hhClosed() },
            { 22, hhClosedEdge() }, { 62, hhTight() }, { 63, hhTight() },
            { 10, hhPedal() }, { 21, hhPedal() }, { 44, hhPedal() }, { 23, hhSplash() },
            { 12, hhSemi() }, { 13, hhSemi() }, { 64, hhSemi() }, { 24, hhSemi() },
            { 14, hhOpenTip() }, { 15, hhOpenTip() }, { 16, hhOpenTip() }, { 17, hhOpenTip() },
            { 65, hhClosed() },   // sequenced hits
            { 25, hhOpen() }, { 46, hhOpen() }, { 26, hhOpen() }, { 60, hhOpen() },
            { 119, hhBell() }, { 120, hhBell() }, { 121, hhBell() }, { 122, hhBell() }, { 123, hhBell() }, { 124, hhBell() },
            // Toms: Rt1 Rt2 Rt3 Ft1 Ft2 (high to low)
            { 48, tom (0, 5) }, { 47, tom (1, 5) }, { 45, tom (2, 5) }, { 43, tom (3, 5) }, { 41, tom (4, 5) },
            { 82, tom (0, 5, "rimshot rim", "only whisker") }, { 80, tom (1, 5, "rimshot rim", "only whisker") },
            { 78, tom (2, 5, "rimshot rim", "only whisker") }, { 75, tom (3, 5, "rimshot rim", "only whisker") },
            { 73, tom (4, 5, "rimshot rim", "only whisker") },
            { 81, tom (0, 5, "rim only", "shot whisker") }, { 79, tom (1, 5, "rim only", "shot whisker") },
            { 77, tom (2, 5, "rim only", "shot whisker") }, { 74, tom (3, 5, "rim only", "shot whisker") },
            { 72, tom (4, 5, "rim only", "shot whisker") },
            // Ride
            { 51, rideBow() }, { 113, rideBow() }, { 29, rideShank() }, { 116, rideShank() },
            { 117, rideBell() }, { 53, rideBellShank() }, { 30, rideBellShank() }, { 114, rideBellShank() },
            { 59, rideCrash() }, { 115, rideCrash() }, { 118, rideMute() },
            // Cymbal 1
            { 83, crashMute (cy1) }, { 84, crashTip (cy1) }, { 85, crashBell (cy1) }, { 86, crash (cy1) }, { 87, crashTip (cy1) }, { 88, crashBell (cy1) },
            // Cymbal 2
            { 49, crash (cy2) }, { 91, crash (cy2) }, { 50, crashMute (cy2) }, { 94, crashMute (cy2) },
            { 27, crashTip (cy2) }, { 89, crashTip (cy2) }, { 92, crashTip (cy2) },
            { 28, crashBell (cy2) }, { 90, crashBell (cy2) }, { 93, crashBell (cy2) },
            // Cymbal 3
            { 55, crash (cy3) }, { 98, crash (cy3) }, { 56, crashMute (cy3) }, { 95, crashMute (cy3) },
            { 96, crashTip (cy3) }, { 99, crashTip (cy3) }, { 97, crashBell (cy3) }, { 100, crashBell (cy3) },
            // Cymbal 4
            { 57, crash (cy4) }, { 103, crash (cy4) }, { 58, crashMute (cy4) }, { 106, crashMute (cy4) },
            { 31, crashTip (cy4) }, { 101, crashTip (cy4) }, { 104, crashTip (cy4) },
            { 32, crashBell (cy4) }, { 102, crashBell (cy4) }, { 105, crashBell (cy4) },
            // Cymbal 5
            { 52, crash (cy5) }, { 110, crash (cy5) }, { 54, crashMute (cy5) }, { 107, crashMute (cy5) },
            { 108, crashTip (cy5) }, { 111, crashTip (cy5) }, { 109, crashBell (cy5) }, { 112, crashBell (cy5) },
        };
        return t;
    }

    struct Resolver
    {
        const KitModel& kit;
        std::vector<NamedSound> sounds;   // one per instrument
        KitPieces pieces;

        explicit Resolver (const KitModel& k) : kit (k)
        {
            for (int i = 0; i < (int) kit.instruments.size(); ++i)
            {
                int firstNote = -1;
                for (int n = 0; n < 128 && firstNote < 0; ++n)
                    if (kit.noteToInstrument[(size_t) n] == i)
                        firstNote = n;
                sounds.push_back ({ kit.instruments[(size_t) i].name, firstNote });
            }
            pieces = groupKitPieces (sounds);
        }

        static const PieceGroup* at (const std::vector<PieceGroup>& v, size_t i)
        {
            return i < v.size() ? &v[i] : nullptr;
        }

        /** Candidate pieces for a slot, best first. */
        std::vector<const PieceGroup*> piecesFor (const Target& t) const
        {
            std::vector<const PieceGroup*> out;
            auto add = [&] (const PieceGroup* p) { if (p != nullptr) out.push_back (p); };

            switch (t.slot)
            {
                case Slot::Kick:   add (at (pieces.kicks, 0)); break;
                case Slot::Snare:  add (at (pieces.snares, 0)); break;
                case Slot::HiHat:  add (at (pieces.hats, 0)); break;
                case Slot::Tom:
                {
                    const auto toms = pieces.tomsHighToLow();
                    if (! toms.empty())
                    {
                        const auto m = toms.size();
                        const size_t i = t.tomCount <= 1 ? 0
                                       : (size_t) std::lround ((double) t.tom * (double) (m - 1) / (double) (t.tomCount - 1));
                        add (toms[juce::jmin (i, m - 1)]);
                    }
                    break;
                }
                case Slot::Ride:   add (at (pieces.rides, 0)); add (at (pieces.crashes, 0)); break;
                case Slot::Crash1: add (at (pieces.crashes, 0)); add (at (pieces.rides, 0)); break;
                case Slot::Crash2: add (at (pieces.crashes, 1)); add (at (pieces.crashes, 0)); add (at (pieces.rides, 0)); break;
                case Slot::Crash3: add (at (pieces.crashes, 2)); add (at (pieces.crashes, 0)); add (at (pieces.rides, 0)); break;
                case Slot::Splash: add (at (pieces.splashes, 0)); add (at (pieces.crashes, 0)); break;
                case Slot::China:  add (at (pieces.chinas, 0));
                                   add (pieces.crashes.empty() ? nullptr : &pieces.crashes.back()); break;
                case Slot::Cowbell: add (at (pieces.bells, 0)); break;
            }
            return out;
        }

        static int countWords (const juce::StringArray& tokens, const char* words)
        {
            int n = 0;
            for (auto& w : juce::StringArray::fromTokens (words, " ", ""))
                if (w.isNotEmpty() && tokens.contains (w))
                    ++n;
            return n;
        }

        int resolve (const Target& t) const
        {
            const auto candidates = piecesFor (t);
            const bool wantsBell = juce::String (t.want).contains ("bell");
            const bool wantsSpecial = countWords (juce::StringArray::fromTokens (t.want, " ", ""), special) > 0;
            int firstChoice = -1;

            for (size_t c = 0; c < candidates.size(); ++c)
            {
                const auto& piece = *candidates[c];
                int best = -1, bestScore = std::numeric_limits<int>::min(), bestWanted = 0;

                for (auto member : piece.members)
                {
                    const auto tokens = tokenizeName (getArticulationLabel (sounds[(size_t) member].name));
                    const int wanted = countWords (tokens, t.want);
                    int score = 3 * wanted - 4 * countWords (tokens, t.avoid) + (member == piece.primary ? 1 : 0);
                    if (! wantsSpecial)
                        score -= 3 * countWords (tokens, special);

                    if (score > bestScore)
                    {
                        best = member;
                        bestScore = score;
                        bestWanted = wanted;
                    }
                }

                if (firstChoice < 0)
                    firstChoice = best;

                // A bell the piece doesn't have: try the next piece instead of playing a full crash
                if (best >= 0 && (bestWanted > 0 || ! wantsBell))
                    return best;
            }

            // Cymbal bell with no bell on any candidate: the ride bell is the closest sound
            if (wantsBell && t.slot != Slot::Ride && ! pieces.rides.empty())
                return resolve (rideBell());

            return firstChoice;
        }
    };
}

NoteMap buildNoteMap (const KitModel& kit, MidiMapPreset preset)
{
    NoteMap map = kit.noteToInstrument;

    if (preset == MidiMapPreset::Kit || kit.instruments.empty())
        return map;

    const Resolver resolver (kit);
    const auto& table = preset == MidiMapPreset::GeneralMidi ? generalMidiTable() : superiorDrummer3Table();

    for (auto& [note, target] : table)
    {
        const int instrument = resolver.resolve (target);
        if (instrument >= 0)
            map[(size_t) note] = (int16_t) instrument;
    }

    return map;
}

NoteMaps buildAllNoteMaps (const KitModel& kit)
{
    NoteMaps maps;
    for (int p = 0; p < numMidiMapPresets; ++p)
        maps[(size_t) p] = buildNoteMap (kit, (MidiMapPreset) p);
    return maps;
}

} // namespace kumdrums
