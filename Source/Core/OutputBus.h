#pragma once

#include <juce_core/juce_core.h>

namespace kumdrums
{

/** Stereo output buses exposed to the DAW. Direct is the main bus. */
enum class Bus : uint8_t
{
    Direct    = 0,
    Overheads = 1,
    Room      = 2
};

constexpr int numBuses = 3;

inline const char* getBusName (Bus bus) noexcept
{
    switch (bus)
    {
        case Bus::Overheads: return "Overheads";
        case Bus::Room:      return "Room";
        case Bus::Direct:    break;
    }
    return "Direct";
}

/** Bus from an explicit name ("direct", "oh", "overheads", "room", "amb"...). */
inline bool parseBusName (const juce::String& text, Bus& result)
{
    const auto t = text.trim().toLowerCase();

    if (t == "direct" || t == "close" || t == "main" || t == "0")       { result = Bus::Direct;    return true; }
    if (t == "oh" || t == "overhead" || t == "overheads" || t == "1")  { result = Bus::Overheads; return true; }
    if (t == "room" || t == "amb" || t == "ambience" || t == "2")      { result = Bus::Room;      return true; }
    return false;
}

/**
    Guesses the bus from a mic channel name or sample path, e.g.
    "OHL" / "Overhead_R" -> Overheads, "AmbL" / "Room Mono" -> Room,
    "Kdrum_back" / "Snare top" -> Direct.
*/
inline Bus guessBusFromName (const juce::String& name)
{
    // Split into lowercase alphanumeric words; "OHL" -> "ohl", "AmbL" -> "ambl".
    juce::StringArray words;
    const juce::String separators ("_-./\\()[]");
    words.addTokens (name.toLowerCase().replaceCharacters (separators, juce::String::repeatedString (" ", separators.length())), " ", "");
    words.removeEmptyStrings();

    auto isOverhead = [] (const juce::String& r) { return r == "oh" || r == "ohs" || r == "ovh" || r.startsWith ("overhead"); };
    // Also compound names: "CloseRoom", "FarRooms", "MidSide" / "MS" (stereo room pair)
    auto isRoom     = [] (const juce::String& r) { return r == "rm" || r == "amb" || r == "far" || r.startsWith ("ambien")
                                                          || r.endsWith ("room") || r.endsWith ("rooms")
                                                          || r == "ms" || r == "midside"; };

    for (auto& w : words)
    {
        // Try the word as is and without a trailing L/R/M side marker ("OHL", "AmbR").
        const auto root = w.trimCharactersAtEnd ("0123456789");
        juce::StringArray candidates { root };

        if (root.length() > 2 && (root.endsWith ("l") || root.endsWith ("r") || root.endsWith ("m")))
            candidates.add (root.dropLastCharacters (1));

        for (auto& c : candidates)
        {
            if (isOverhead (c)) return Bus::Overheads;
            if (isRoom (c))     return Bus::Room;
        }
    }

    return Bus::Direct;
}

} // namespace kumdrums
