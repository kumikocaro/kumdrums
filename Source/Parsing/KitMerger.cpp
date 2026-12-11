#include "KitMerger.h"

namespace kumdrums
{

namespace
{
    constexpr int groupOffsetPerKit = 100000;

    struct Source
    {
        juce::File file;
        std::unique_ptr<KitModel> kit;
        std::vector<int> channels;
        std::vector<int> mergedIndex;   // instrument -> merged instrument, -1 = not used
    };

    bool hasSlot (const Source& s, int slot)
    {
        for (auto c : s.channels)
            if (getSlotForChannel (c) == slot)
                return true;
        return false;
    }
}

ParseResult buildKit (const KitRecipe& recipe, const ParseOptions& options)
{
    auto baseResult = parseKitFile (recipe.base, options);

    if (! baseResult.ok() || ! recipe.hasCustomPieces())
        return baseResult;

    std::vector<Source> sources;
    sources.push_back ({ recipe.base, std::move (baseResult.kit), {}, {} });

    juce::StringArray warnings (sources[0].kit->warnings);
    std::array<int, numKitSlots> slotSource {};   // index into sources, 0 = base

    for (int slot = 0; slot < numKitSlots; ++slot)
    {
        const auto file = recipe.sourceFor (slot);
        if (file == recipe.base)
            continue;

        int index = -1;
        for (size_t i = 0; i < sources.size(); ++i)
            if (sources[i].file == file)
                index = (int) i;

        if (index < 0)
        {
            auto result = parseKitFile (file, options);
            if (! result.ok())
            {
                warnings.add (juce::String (getKitSlotName (slot)) + " from " + file.getFileName() + ": " + result.error
                              + " (kept the base kit's)");
                continue;
            }

            for (auto& w : result.kit->warnings)
                warnings.addIfNotAlreadyThere (result.kit->name + ": " + w);

            index = (int) sources.size();
            sources.push_back ({ file, std::move (result.kit), {}, {} });
        }

        slotSource[(size_t) slot] = index;
    }

    for (auto& s : sources)
    {
        s.channels = computeInstrumentChannels (*s.kit);
        s.mergedIndex.assign (s.kit->instruments.size(), -1);
    }

    for (int slot = 0; slot < numKitSlots; ++slot)
    {
        auto& index = slotSource[(size_t) slot];
        if (index > 0 && ! hasSlot (sources[(size_t) index], slot))
        {
            warnings.add (sources[(size_t) index].kit->name + " has no " + juce::String (getKitSlotName (slot)).toLowerCase()
                          + ": kept " + sources[0].kit->name + "'s");
            index = 0;
        }
    }

    const auto& base = *sources[0].kit;
    auto kit = std::make_unique<KitModel>();
    kit->file = base.file;
    kit->format = base.format;
    kit->samples = std::make_unique<SamplePool> (options.preloadFrames, options.memoryBudgetBytes, options.minPreloadFrames);

    juce::StringArray borrowed;
    for (int slot = 0; slot < numKitSlots; ++slot)
        if (slotSource[(size_t) slot] > 0)
            borrowed.add (juce::String (getKitSlotName (slot)).toLowerCase() + " " + sources[(size_t) slotSource[(size_t) slot]].kit->name);
    kit->name = base.name + (borrowed.isEmpty() ? juce::String() : " + " + borrowed.joinIntoString (", "));

    // Instruments: each one from the kit that owns its slot
    for (size_t k = 0; k < sources.size(); ++k)
    {
        auto& src = sources[k];
        const int groupOffset = (int) k * groupOffsetPerKit;

        for (size_t i = 0; i < src.kit->instruments.size(); ++i)
        {
            const int slot = getSlotForChannel (src.channels[i]);
            const int owner = slot < 0 ? 0 : slotSource[(size_t) slot];
            if (owner != (int) k)
                continue;

            Instrument inst = src.kit->instruments[i];
            for (auto& zone : inst.zones)
            {
                if (zone.group != 0)
                    zone.group += groupOffset;
                for (auto& g : zone.offBy)
                    if (g != 0)
                        g += groupOffset;

                for (auto& variant : zone.variants)
                    for (auto& mic : variant.mics)
                        if (const auto* sample = src.kit->samples->get (mic.sourceId))
                            mic.sourceId = kit->samples->add (sample->getFile());
            }

            src.mergedIndex[i] = (int) kit->instruments.size();
            kit->instruments.push_back (std::move (inst));
        }
    }

    // Notes: base first, then the others where free
    for (size_t k = 0; k < sources.size(); ++k)
    {
        const auto& src = sources[k];
        for (int n = 0; n < 128; ++n)
        {
            const int i = src.kit->noteToInstrument[(size_t) n];
            if (i >= 0 && src.mergedIndex[(size_t) i] >= 0 && kit->noteToInstrument[(size_t) n] < 0)
                kit->noteToInstrument[(size_t) n] = (int16_t) src.mergedIndex[(size_t) i];
        }
    }

    // Instruments whose notes were all taken: a free note each
    for (int i = 0; i < (int) kit->instruments.size(); ++i)
    {
        bool mapped = false;
        for (auto v : kit->noteToInstrument)
            mapped |= v == i;

        bool wasMapped = false;
        for (auto& src : sources)
            for (size_t j = 0; j < src.mergedIndex.size(); ++j)
                if (src.mergedIndex[j] == i)
                    for (auto v : src.kit->noteToInstrument)
                        wasMapped |= v == (int) j;

        if (mapped || ! wasMapped)
            continue;

        for (int n = 0; n < 128; ++n)
            if (kit->noteToInstrument[(size_t) n] < 0)
            {
                kit->noteToInstrument[(size_t) n] = (int16_t) i;
                break;
            }
    }

    kit->warnings = warnings;
    ParseResult result;
    result.kit = std::move (kit);
    return result;
}

} // namespace kumdrums
