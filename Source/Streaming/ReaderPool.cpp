#include "ReaderPool.h"

#include <algorithm>

namespace kumdrums
{

ReaderPool::ReaderPool (int maxOpenReaders)
    : maxOpen (juce::jmax (1, maxOpenReaders))
{
    formats.registerBasicFormats();
    entries.reserve ((size_t) maxOpen);
}

juce::AudioFormatReader* ReaderPool::get (const SampleSource& source)
{
    ++clock;

    for (auto& e : entries)
    {
        if (e.source == &source)
        {
            e.lastUse = clock;
            return e.reader.get();
        }
    }

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (source.getFile()));

    if (reader == nullptr)
        return nullptr;

    if ((int) entries.size() >= maxOpen)
    {
        auto lru = std::min_element (entries.begin(), entries.end(),
                                     [] (const Entry& a, const Entry& b) { return a.lastUse < b.lastUse; });
        *lru = Entry { &source, std::move (reader), clock };
        return lru->reader.get();
    }

    entries.push_back ({ &source, std::move (reader), clock });
    return entries.back().reader.get();
}

void ReaderPool::clear()
{
    entries.clear();
}

} // namespace kumdrums
