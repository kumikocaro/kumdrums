#pragma once

#include "SampleSource.h"

#include <vector>

namespace kumdrums
{

/**
    Per-disk-thread cache of open AudioFormatReaders (LRU).

    Opening a file is slow, so readers stay open between notes. The cap keeps
    us below macOS's default file-descriptor limit (256) even with large kits.
    Not thread-safe by design: each disk worker owns one.
*/
class ReaderPool
{
public:
    explicit ReaderPool (int maxOpenReaders);

    /** Returns an open reader for the source, or nullptr if it can't be opened. */
    juce::AudioFormatReader* get (const SampleSource& source);

    void clear();
    int getNumOpen() const noexcept { return (int) entries.size(); }

private:
    struct Entry
    {
        const SampleSource* source = nullptr;
        std::unique_ptr<juce::AudioFormatReader> reader;
        uint64_t lastUse = 0;
    };

    juce::AudioFormatManager formats;
    std::vector<Entry> entries;
    uint64_t clock = 0;
    const int maxOpen;
};

} // namespace kumdrums
