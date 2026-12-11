#include "DrumPieces.h"

#include <cmath>

namespace kumdrums
{

juce::String getArticulationLabel (const DrumPiece& piece, const ArticulationInfo& articulation)
{
    juce::ignoreUnused (piece);
    return getArticulationLabel (articulation.name);
}

std::vector<DrumPiece> buildDrumPieces (const KitInfo& kit)
{
    std::vector<NamedSound> sounds;
    for (auto& a : kit.articulations)
        sounds.push_back ({ a.name, a.notes.empty() ? -1 : a.notes.front() });

    const auto groups = groupKitPieces (sounds);

    auto make = [] (const PieceGroup& g)
    {
        DrumPiece p;
        p.kind = g.kind;
        p.key = g.key;
        p.articulations = g.members;
        p.primary = g.primary;
        return p;
    };

    auto convert = [&] (const std::vector<PieceGroup>& v)
    {
        std::vector<DrumPiece> out;
        for (auto& g : v)
            out.push_back (make (g));
        return out;
    };

    auto kicks = convert (groups.kicks), snares = convert (groups.snares), hats = convert (groups.hats),
         racks = convert (groups.racks), floors = convert (groups.floors), rides = convert (groups.rides),
         crashes = convert (groups.crashes), chinas = convert (groups.chinas), splashes = convert (groups.splashes),
         bells = convert (groups.bells), others = convert (groups.others);

    // Labels and positions (drummer sits at the bottom, kit seen from above)
    auto place = [] (DrumPiece& p, float x, float y, float size, const juce::String& label)
    {
        p.centre = { x, y };
        p.size = size;
        p.label = label;
    };
    for (size_t i = 0; i < kicks.size(); ++i)
        place (kicks[i], 0.49f + 0.17f * (float) i, 0.70f, 0.125f, kicks.size() > 1 ? "KICK " + juce::String (i + 1) : "KICK");

    for (size_t i = 0; i < snares.size(); ++i)
        place (snares[i], 0.29f, 0.78f - 0.2f * (float) i, 0.105f, "SNARE");

    for (size_t i = 0; i < hats.size(); ++i)
        place (hats[i], 0.12f, 0.62f, 0.10f, "HI-HAT");

    const int numRack = (int) racks.size();
    for (int i = 0; i < numRack; ++i)
    {
        const float t = numRack == 1 ? 0.5f : (float) i / (float) (numRack - 1);
        const float x = 0.36f + 0.26f * t;
        const float y = 0.42f - 0.04f * std::sin (t * juce::MathConstants<float>::pi);
        place (racks[(size_t) i], x, y, numRack > 3 ? 0.07f : 0.09f, "TOM " + juce::String (i + 1));
    }

    const juce::Point<float> floorSpots[] = { { 0.70f, 0.78f }, { 0.88f, 0.84f }, { 0.58f, 0.92f } };
    for (size_t i = 0; i < floors.size(); ++i)
    {
        const auto spot = floorSpots[juce::jmin (i, (size_t) 2)];
        place (floors[i], spot.x, spot.y, 0.11f - 0.01f * (float) i,
               floors.size() > 1 ? "FLOOR " + juce::String (i + 1) : "FLOOR TOM");
        floors[i].size = 0.125f - 0.02f * (float) i;
    }

    const juce::Point<float> crashSpots[] = { { 0.17f, 0.22f }, { 0.64f, 0.15f }, { 0.41f, 0.12f }, { 0.06f, 0.42f } };
    for (size_t i = 0; i < crashes.size(); ++i)
    {
        juce::String label = "CRASH";
        if (crashes[i].key.endsWith ("left"))       label << " L";
        else if (crashes[i].key.endsWith ("right")) label << " R";
        else if (crashes.size() > 1)                 label << " " << juce::String (i + 1);
        const auto spot = crashSpots[juce::jmin (i, (size_t) 3)];
        place (crashes[i], spot.x, spot.y, 0.145f, label);
    }

    for (size_t i = 0; i < rides.size(); ++i)
        place (rides[i], 0.86f - 0.02f * (float) i, 0.47f - 0.30f * (float) i, 0.17f - 0.03f * (float) i,
               rides.size() > 1 ? "RIDE " + juce::String (i + 1) : "RIDE");

    for (auto& p : chinas)   place (p, 0.94f, 0.14f, 0.10f, "CHINA");
    for (auto& p : splashes) place (p, 0.36f, 0.13f, 0.07f, "SPLASH");
    for (auto& p : bells)    place (p, 0.62f, 0.26f, 0.045f, "COWBELL");

    // Unknown pieces: a row of small pads along the bottom
    for (size_t i = 0; i < others.size(); ++i)
    {
        const auto& a = kit.articulations[(size_t) others[i].primary];
        place (others[i], 0.06f + 0.09f * (float) (i % 10), 0.95f - 0.09f * (float) (i / 10), 0.035f,
               a.name.toUpperCase().substring (0, 10));
    }

    // Draw order: drums first, cymbals on top (as seen from above)
    std::vector<DrumPiece> result;
    for (auto* v : { &kicks, &floors, &racks, &snares, &bells, &others, &hats, &rides, &crashes, &chinas, &splashes })
        for (auto& p : *v)
        {
            if (p.primary >= 0)
                p.channel = kit.articulations[(size_t) p.primary].channel;
            result.push_back (p);
        }

    return result;
}

} // namespace kumdrums
