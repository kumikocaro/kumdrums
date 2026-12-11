#include "DrumGizmoParser.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace kumdrums
{

//==============================================================================
std::vector<DrumGizmoParser::LayerRange> DrumGizmoParser::buildPowerLayers (std::vector<PoweredHit> hits,
                                                                              int variantsPerLayer,
                                                                              float powerExponent)
{
    std::vector<LayerRange> layers;
    const int n = (int) hits.size();

    if (n == 0)
        return layers;

    for (auto& h : hits)
        h.power = std::pow (juce::jmax (0.0f, h.power), powerExponent);

    std::stable_sort (hits.begin(), hits.end(), [] (auto& a, auto& b) { return a.power < b.power; });

    const float pMin  = hits.front().power;
    const float range = hits.back().power - pMin;
    auto norm = [&] (int i) { return range > 0.0f ? (hits[(size_t) i].power - pMin) / range : 0.0f; };

    // 128 velocity values (0..127) is the hard maximum of layers.
    const int numLayers = juce::jlimit (1, juce::jmin (n, 128),
                                        (int) std::lround ((double) n / (double) juce::jmax (1, variantsPerLayer)));
    int prevHi = -1;

    for (int k = 0; k < numLayers; ++k)
    {
        const int start = k * n / numLayers;
        const int end   = (k + 1) * n / numLayers;   // exclusive
        const int lo    = prevHi + 1;
        int hi = 127;

        if (k < numLayers - 1)
        {
            // Boundary halfway between this group's loudest and the next group's softest hit.
            const float boundary = 127.0f * 0.5f * (norm (end - 1) + norm (end));
            const int maxHi = 127 - (numLayers - 1 - k);   // leave one value for every remaining layer
            hi = juce::jlimit (lo, maxHi, (int) std::lround (boundary));
        }

        LayerRange layer { (uint8_t) lo, (uint8_t) hi, {} };
        for (int i = start; i < end; ++i)
            layer.hits.push_back (hits[(size_t) i].index);

        layers.push_back (std::move (layer));
        prevHi = hi;
    }

    return layers;
}

float DrumGizmoParser::guessPan (const juce::String& channel, const juce::StringArray& allChannels)
{
    const auto c = channel.trim();

    if (c.length() < 2)
        return 0.0f;

    for (auto [side, other, pan] : { std::tuple { "L", "R", -1.0f }, std::tuple { "R", "L", 1.0f },
                                      std::tuple { "Left", "Right", -1.0f }, std::tuple { "Right", "Left", 1.0f } })
    {
        if (! c.endsWithIgnoreCase (side))
            continue;

        const auto partner = c.dropLastCharacters ((int) strlen (side)) + other;

        for (auto& candidate : allChannels)
            if (candidate.equalsIgnoreCase (partner))
                return pan;
    }

    return 0.0f;
}

//==============================================================================
bool DrumGizmoParser::canParse (const juce::File& file) const
{
    if (! file.hasFileExtension ("xml"))
        return false;

    const auto xml = juce::XmlDocument::parse (file);
    return xml != nullptr && xml->hasTagName ("drumkit");
}

namespace
{
    struct Hit
    {
        juce::String name;
        float power = 0.0f;
        Variant variant;
    };

    juce::StringArray nameTokens (const juce::File& f, const char* ignore)
    {
        juce::StringArray tokens;
        tokens.addTokens (f.getFileNameWithoutExtension().toLowerCase(), "_-. ", "");
        tokens.removeEmptyStrings();
        tokens.removeString (ignore);
        return tokens;
    }
}

juce::File DrumGizmoParser::findMidimap (const juce::File& kitFile)
{
    // Kits often ship several variants: DRSKit_full.xml + Midimap_full.xml,
    // DRSKit_no_whiskers.xml + Midimap_no_whiskers.xml... Pick the midimap whose
    // name shares the most words with the kit file; prefer the kit's own folder.
    const auto kitDir = kitFile.getParentDirectory();
    const auto kitTokens = nameTokens (kitFile, "drumkit");

    auto files = kitDir.findChildFiles (juce::File::findFiles, true, "*.xml");
    files.sort();

    juce::File best;
    int bestScore = std::numeric_limits<int>::min();

    for (auto& f : files)
    {
        if (! f.getFileName().containsIgnoreCase ("midimap"))
            continue;

        int score = 0;
        for (auto& t : nameTokens (f, "midimap"))
            score += kitTokens.contains (t) ? 2 : -1;

        if (f.getParentDirectory() == kitDir)
            score += 1;

        if (score > bestScore)
        {
            best = f;
            bestScore = score;
        }
    }

    return best;
}

ParseResult DrumGizmoParser::parse (const juce::File& file, const ParseOptions& options)
{
    const auto root = juce::XmlDocument::parse (file);

    if (root == nullptr || ! root->hasTagName ("drumkit"))
        return ParseResult::fail ("Not a DrumGizmo drumkit file: " + file.getFullPathName());

    auto kit = std::make_unique<KitModel>();
    kit->format  = KitFormat::DrumGizmo;
    kit->file    = file;
    kit->name    = root->getStringAttribute ("name", file.getParentDirectory().getFileName());
    kit->samples = std::make_unique<SamplePool> (options.preloadFrames, options.memoryBudgetBytes, options.minPreloadFrames);

    const auto kitDir = file.getParentDirectory();

    // Kit channels
    juce::StringArray kitChannels;
    if (auto* channels = root->getChildByName ("channels"))
        for (auto* ch : channels->getChildWithTagNameIterator ("channel"))
            kitChannels.add (ch->getStringAttribute ("name"));

    // Choke group ids, by group name
    std::map<juce::String, int> groupIds;
    auto groupId = [&] (const juce::String& name)
    {
        auto [it, inserted] = groupIds.emplace (name, (int) groupIds.size() + 1);
        return it->second;
    };

    std::map<juce::String, int> instrumentIndex;              // name -> index
    std::vector<std::pair<int, juce::XmlElement*>> chokeLists; // instrument -> <chokes>
    int missingFiles = 0;

    auto* instruments = root->getChildByName ("instruments");

    if (instruments == nullptr)
        return ParseResult::fail ("drumkit.xml has no <instruments>");

    for (auto* instEl : instruments->getChildWithTagNameIterator ("instrument"))
    {
        const auto name = instEl->getStringAttribute ("name");
        const auto instFile = kitDir.getChildFile (instEl->getStringAttribute ("file").replaceCharacter ('\\', '/'));
        const auto instXml = juce::XmlDocument::parse (instFile);

        if (instXml == nullptr || ! instXml->hasTagName ("instrument"))
        {
            kit->warnings.add ("Cannot read instrument \"" + name + "\": " + instFile.getFullPathName());
            continue;
        }

        // Instrument channel -> kit channel
        std::map<juce::String, juce::String> channelMap;
        for (auto* cm : instEl->getChildWithTagNameIterator ("channelmap"))
            channelMap[cm->getStringAttribute ("in")] = cm->getStringAttribute ("out");

        // Hits
        std::vector<Hit> hits;
        const auto instDir = instFile.getParentDirectory();

        if (auto* samples = instXml->getChildByName ("samples"))
        {
            for (auto* s : samples->getChildWithTagNameIterator ("sample"))
            {
                Hit hit;
                hit.name = s->getStringAttribute ("name");
                hit.power = (float) s->getDoubleAttribute ("power", 0.0);
                hit.variant.name = hit.name;

                for (auto* af : s->getChildWithTagNameIterator ("audiofile"))
                {
                    const auto audioFile = instDir.getChildFile (af->getStringAttribute ("file").replaceCharacter ('\\', '/'));

                    if (! audioFile.existsAsFile())
                    {
                        ++missingFiles;
                        continue;
                    }

                    const auto instChannel = af->getStringAttribute ("channel");
                    const auto it = channelMap.find (instChannel);
                    const auto kitChannel = it != channelMap.end() ? it->second : instChannel;

                    MicSample mic;
                    mic.sourceId      = kit->samples->add (audioFile);
                    mic.sourceChannel = juce::jmax (0, af->getIntAttribute ("filechannel", 1) - 1);
                    mic.numChannels   = 1;
                    mic.bus           = guessBusFromName (kitChannel);
                    mic.pan           = guessPan (kitChannel, kitChannels);
                    hit.variant.mics.push_back (mic);
                }

                if (! hit.variant.mics.empty())
                    hits.push_back (std::move (hit));
            }
        }

        if (hits.empty())
        {
            kit->warnings.add ("Instrument \"" + name + "\" has no playable samples");
            continue;
        }

        Instrument inst;
        inst.name = name;
        inst.groupChokesSelf = false;

        auto makeZone = [&] (int lo, int hi)
        {
            Zone z;
            z.loVel = (uint8_t) juce::jlimit (0, 127, lo);
            z.hiVel = (uint8_t) juce::jlimit (0, 127, hi);
            z.variantMode = VariantMode::RandomNoRepeat;
            z.velTrack = options.drumGizmoVelTrack;
            z.offTimeMs = 68.0f;
            return z;
        };

        // Format 1.0: explicit velocity ranges in 0..1
        if (auto* velocities = instXml->getChildByName ("velocities"))
        {
            int prevHi = -1;

            for (auto* v : velocities->getChildWithTagNameIterator ("velocity"))
            {
                const int lo = juce::jmax (prevHi + 1, (int) std::lround (v->getDoubleAttribute ("lower") * 127.0));
                const int hi = juce::jmax (lo, (int) std::lround (v->getDoubleAttribute ("upper") * 127.0));
                auto zone = makeZone (lo, hi);

                for (auto* ref : v->getChildWithTagNameIterator ("sampleref"))
                {
                    const auto refName = ref->getStringAttribute ("name");
                    for (auto& h : hits)
                        if (h.name == refName)
                            zone.variants.push_back (h.variant);
                }

                if (! zone.variants.empty() && lo <= 127)
                {
                    inst.zones.push_back (std::move (zone));
                    prevHi = hi;
                }
            }
        }

        // Format 2.0 (or 1.0 without ranges): power-based layers
        if (inst.zones.empty())
        {
            std::vector<PoweredHit> powered;
            for (int i = 0; i < (int) hits.size(); ++i)
                powered.push_back ({ hits[(size_t) i].power, i });

            for (auto& layer : buildPowerLayers (std::move (powered), options.variantsPerLayer, options.powerExponent))
            {
                auto zone = makeZone (layer.loVel, layer.hiVel);
                for (auto i : layer.hits)
                    zone.variants.push_back (hits[(size_t) i].variant);
                inst.zones.push_back (std::move (zone));
            }
        }

        // Choke group (hi-hat open/closed/pedal...)
        const auto group = instEl->getStringAttribute ("group");
        if (group.isNotEmpty())
        {
            const int id = groupId (group);
            for (auto& z : inst.zones)
            {
                z.group = id;
                z.offBy.push_back (id);
            }
        }

        const int index = (int) kit->instruments.size();
        instrumentIndex[name] = index;

        if (auto* chokes = instEl->getChildByName ("chokes"))
            chokeLists.push_back ({ index, chokes });

        kit->instruments.push_back (std::move (inst));
    }

    // Explicit chokes: <instrument name="Crash grab"><chokes><choke instrument="Crash"/>
    for (auto& [chokerIndex, chokes] : chokeLists)
    {
        auto& choker = kit->instruments[(size_t) chokerIndex];
        int chokerGroup = choker.zones.front().group;

        if (chokerGroup == 0)
        {
            chokerGroup = groupId ("__choke__" + choker.name);
            for (auto& z : choker.zones)
                z.group = chokerGroup;
        }

        for (auto* c : chokes->getChildWithTagNameIterator ("choke"))
        {
            const auto it = instrumentIndex.find (c->getStringAttribute ("instrument"));

            if (it == instrumentIndex.end())
            {
                kit->warnings.add ("Choke target not found: " + c->getStringAttribute ("instrument"));
                continue;
            }

            const float chokeTime = (float) c->getDoubleAttribute ("choketime", 68.0);

            for (auto& z : kit->instruments[(size_t) it->second].zones)
            {
                if (std::find (z.offBy.begin(), z.offBy.end(), chokerGroup) == z.offBy.end())
                    z.offBy.push_back (chokerGroup);
                z.offTimeMs = juce::jmax (1.0f, chokeTime);
            }
        }
    }

    if (missingFiles > 0)
        kit->warnings.add (juce::String (missingFiles) + " missing audio file(s)");

    // MIDI map
    const auto midimap = options.midimapFile != juce::File() ? options.midimapFile : findMidimap (file);
    const auto mapXml  = midimap.existsAsFile() ? juce::XmlDocument::parse (midimap) : nullptr;

    if (mapXml != nullptr && mapXml->hasTagName ("midimap"))
    {
        for (auto* m : mapXml->getChildWithTagNameIterator ("map"))
        {
            const int note = m->getIntAttribute ("note", -1);
            const auto it = instrumentIndex.find (m->getStringAttribute ("instr"));

            if (! juce::isPositiveAndBelow (note, 128) || it == instrumentIndex.end())
            {
                kit->warnings.add ("Ignored midimap entry: note " + juce::String (note) + " -> "
                                   + m->getStringAttribute ("instr"));
                continue;
            }

            if (kit->noteToInstrument[(size_t) note] >= 0)
                kit->warnings.add ("Note " + juce::String (note) + " mapped twice; keeping the last one");

            kit->noteToInstrument[(size_t) note] = (int16_t) it->second;
        }
    }
    else
    {
        kit->warnings.add ("No midimap found; instruments mapped from note 36 upwards");

        for (int i = 0; i < (int) kit->instruments.size() && 36 + i < 128; ++i)
            kit->noteToInstrument[(size_t) (36 + i)] = (int16_t) i;
    }

    if (kit->instruments.empty())
        return ParseResult::fail ("No playable instruments. " + kit->warnings.joinIntoString ("; "));

    ParseResult result;
    result.kit = std::move (kit);
    return result;
}

} // namespace kumdrums
