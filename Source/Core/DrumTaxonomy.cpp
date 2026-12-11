#include "DrumTaxonomy.h"

#include <algorithm>
#include <map>

namespace kumdrums
{

namespace
{
    /** "Crash_left-tip2" -> { "crash", "left", "tip", "2" } (letters and digits split). */
    juce::StringArray tokenize (const juce::String& name)
    {
        juce::StringArray tokens;
        juce::String current;
        int currentType = 0;   // 1 letter, 2 digit

        const auto lower = name.toLowerCase();   // keep alive while iterating

        for (auto p = lower.getCharPointer(); ! p.isEmpty();)
        {
            const auto c = p.getAndAdvance();
            const int type = juce::CharacterFunctions::isDigit (c) ? 2 : (juce::CharacterFunctions::isLetter (c) ? 1 : 0);

            if (type != currentType && current.isNotEmpty())
            {
                tokens.add (current);
                current.clear();
            }

            if (type != 0)
                current << juce::String::charToString (c);

            currentType = type;
        }

        if (current.isNotEmpty())
            tokens.add (current);

        return tokens;
    }

    bool hasAny (const juce::StringArray& tokens, std::initializer_list<const char*> words)
    {
        for (auto* w : words)
            if (tokens.contains (w))
                return true;
        return false;
    }

    juce::String firstNumber (const juce::StringArray& tokens)
    {
        for (auto& t : tokens)
            if (t.containsOnly ("0123456789"))
                return t;
        return {};
    }

    juce::String side (const juce::StringArray& tokens)
    {
        if (hasAny (tokens, { "left", "l", "lt" }))  return "left";
        if (hasAny (tokens, { "right", "r", "rt" })) return "right";
        return firstNumber (tokens);
    }

    struct Classified
    {
        PieceKind kind = PieceKind::Other;
        juce::String key;
        int order = 0;   // sort key inside a family (tom number, crash side...)
    };

    /** General MIDI drum map, for kits whose names say nothing ("Note 38 (D2)"). */
    Classified classifyByNote (int note)
    {
        switch (note)
        {
            case 35: case 36:                     return { PieceKind::Kick, "kick", 0 };
            case 37: case 38: case 40:            return { PieceKind::Snare, "snare", 0 };
            case 42: case 44: case 46:            return { PieceKind::HiHat, "hihat", 0 };
            case 41:                              return { PieceKind::FloorTom, "ftom2", 2 };
            case 43:                              return { PieceKind::FloorTom, "ftom1", 1 };
            case 45:                              return { PieceKind::RackTom, "tom3", 3 };
            case 47:                              return { PieceKind::RackTom, "tom2", 2 };
            case 48:                              return { PieceKind::RackTom, "tom1", 1 };
            case 50:                              return { PieceKind::RackTom, "tom0", 0 };
            case 49:                              return { PieceKind::Crash, "crash1", 1 };
            case 57:                              return { PieceKind::Crash, "crash2", 2 };
            case 51: case 53: case 59:            return { PieceKind::Ride, "ride", 0 };
            case 52:                              return { PieceKind::China, "china", 0 };
            case 55:                              return { PieceKind::Splash, "splash", 0 };
            case 56:                              return { PieceKind::Cowbell, "cowbell", 0 };
            default: break;
        }
        return { PieceKind::Other, "note" + juce::String (note), note };
    }

    Classified classify (const NamedSound& a)
    {
        const auto t = tokenize (a.name);
        const auto lower = a.name.toLowerCase();
        const int note = a.note;

        if (lower.startsWith ("note ") && note >= 0)
            return classifyByNote (note);

        if (hasAny (t, { "hihat", "hh", "hat", "hats", "hihats" }) || lower.contains ("hi-hat") || lower.contains ("hi hat"))
            return { PieceKind::HiHat, "hihat", 0 };

        if (hasAny (t, { "kick", "kdrum", "bd", "bassdrum", "kik", "bass" }))
            return { PieceKind::Kick, "kick", 0 };

        if (hasAny (t, { "snare", "sd", "sidestick", "xstick" }))
            return { PieceKind::Snare, "snare", 0 };

        const bool isTom = std::any_of (t.begin(), t.end(), [] (const juce::String& w)
        {
            return w == "tom" || w == "toms" || (w.endsWith ("tom") && w != "bottom" && w != "custom");
        });

        if (isTom)
        {
            const auto n = firstNumber (t);
            const bool floor = hasAny (t, { "floor", "ftom", "ft", "floortom", "lowtom" });
            return { floor ? PieceKind::FloorTom : PieceKind::RackTom, (floor ? "ftom" : "tom") + n, n.getIntValue() };
        }

        if (hasAny (t, { "ride" }))
            return { PieceKind::Ride, "ride" + firstNumber (t), firstNumber (t).getIntValue() };

        if (hasAny (t, { "crash" }))
        {
            const auto s = side (t);
            return { PieceKind::Crash, "crash_" + s, s == "left" ? 0 : (s == "right" ? 9 : s.getIntValue()) };
        }

        if (hasAny (t, { "china" }))   return { PieceKind::China, "china", 0 };
        if (hasAny (t, { "splash" }))  return { PieceKind::Splash, "splash", 0 };
        if (hasAny (t, { "cowbell" })) return { PieceKind::Cowbell, "cowbell", 0 };

        // Name says nothing we know: try the GM note before giving up.
        if (note >= 0)
        {
            auto byNote = classifyByNote (note);
            if (byNote.kind != PieceKind::Other)
                return byNote;
        }

        return { PieceKind::Other, "other_" + lower, note };
    }

    /** Words that name the piece itself, removed from articulation labels. */
    const juce::StringArray& pieceWords()
    {
        static const juce::StringArray words { "kick", "kdrum", "bd", "bassdrum", "kik", "bass", "drum",
                                               "snare", "sd", "hihat", "hh", "hat", "hats", "hi",
                                               "tom", "toms", "ftom", "floor", "ft", "rtom",
                                               "ride", "crash", "china", "splash", "cowbell",
                                               "left", "right", "l", "r" };
        return words;
    }

    int gmPriority (PieceKind kind, int note)
    {
        // Lower is better: the articulation a plain click should play.
        static const std::map<PieceKind, std::vector<int>> mains {
            { PieceKind::Kick,  { 36, 35 } },
            { PieceKind::Snare, { 38, 40, 37 } },
            { PieceKind::HiHat, { 42, 46, 44 } },
            { PieceKind::Ride,  { 51, 59, 53 } },
            { PieceKind::Crash, { 49, 57 } },
        };

        if (auto it = mains.find (kind); it != mains.end())
            for (size_t i = 0; i < it->second.size(); ++i)
                if (it->second[i] == note)
                    return (int) i;

        return 100;
    }
}

juce::StringArray tokenizeName (const juce::String& name)
{
    return tokenize (name);
}

juce::String getArticulationLabel (const juce::String& name)
{
    if (name.startsWith ("Note "))
        return "HIT";

    juce::StringArray words;
    for (auto& t : tokenize (name))
        if (! pieceWords().contains (t) && ! t.containsOnly ("0123456789"))
            words.add (t);

    return words.isEmpty() ? juce::String ("HIT") : words.joinIntoString (" ").toUpperCase();
}

std::vector<const PieceGroup*> KitPieces::tomsHighToLow() const
{
    std::vector<const PieceGroup*> toms;
    for (auto& p : racks)  toms.push_back (&p);
    for (auto& p : floors) toms.push_back (&p);
    return toms;
}

KitPieces groupKitPieces (const std::vector<NamedSound>& sounds)
{
    // 1. Group by piece
    std::map<juce::String, PieceGroup> byKey;
    std::map<juce::String, int> orderByKey;

    for (int i = 0; i < (int) sounds.size(); ++i)
    {
        const auto c = classify (sounds[(size_t) i]);
        auto& piece = byKey[c.key];
        piece.kind = c.kind;
        piece.key = c.key;
        piece.members.push_back (i);
        orderByKey[c.key] = c.order;
    }

    // 2. Main sound: GM main note first, then the plainest name, then the lowest note
    for (auto& [key, piece] : byKey)
    {
        auto score = [&] (int index)
        {
            const auto& s = sounds[(size_t) index];
            const auto label = getArticulationLabel (s.name);
            const int extraWords = label == "HIT" ? 0 : tokenize (label).size();
            return std::make_tuple (gmPriority (piece.kind, s.note), extraWords, s.note < 0 ? 127 : s.note);
        };

        piece.primary = *std::min_element (piece.members.begin(), piece.members.end(),
                                           [&] (int a, int b) { return score (a) < score (b); });
    }

    // 3. Families, ordered
    KitPieces kit;
    std::vector<std::pair<int, PieceGroup>> racks, floors, rides, crashes;

    for (auto& [key, piece] : byKey)
    {
        const int order = orderByKey[key];
        switch (piece.kind)
        {
            case PieceKind::Kick:     kit.kicks.push_back (piece); break;
            case PieceKind::Snare:    kit.snares.push_back (piece); break;
            case PieceKind::HiHat:    kit.hats.push_back (piece); break;
            case PieceKind::RackTom:  racks.push_back ({ order, piece }); break;
            case PieceKind::FloorTom: floors.push_back ({ order, piece }); break;
            case PieceKind::Ride:     rides.push_back ({ order, piece }); break;
            case PieceKind::Crash:    crashes.push_back ({ order, piece }); break;
            case PieceKind::China:    kit.chinas.push_back (piece); break;
            case PieceKind::Splash:   kit.splashes.push_back (piece); break;
            case PieceKind::Cowbell:  kit.bells.push_back (piece); break;
            case PieceKind::Other:    kit.others.push_back (piece); break;
        }
    }

    auto sorted = [] (std::vector<std::pair<int, PieceGroup>>& v, std::vector<PieceGroup>& out)
    {
        std::stable_sort (v.begin(), v.end(), [] (auto& a, auto& b) { return a.first < b.first; });
        for (auto& [order, p] : v)
            out.push_back (p);
    };
    sorted (racks, kit.racks);
    sorted (floors, kit.floors);
    sorted (rides, kit.rides);
    sorted (crashes, kit.crashes);

    // Numbered toms with no explicit floor tom: with 3+ toms the last ones are floor toms
    if (kit.floors.empty() && kit.racks.size() >= 3)
    {
        const size_t numFloor = kit.racks.size() >= 5 ? 2 : 1;
        for (size_t i = 0; i < numFloor; ++i)
        {
            kit.racks.back().kind = PieceKind::FloorTom;
            kit.floors.insert (kit.floors.begin(), kit.racks.back());
            kit.racks.pop_back();
        }
    }

    return kit;
}

} // namespace kumdrums
