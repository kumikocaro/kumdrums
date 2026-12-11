#include "SamplePool.h"

namespace kumdrums
{

SamplePool::SamplePool (int preload, size_t budgetBytes, int minPreload)
    : preloadFrames (juce::jmax (0, preload)),
      memoryBudget (budgetBytes),
      minPreloadFrames (juce::jlimit (0, juce::jmax (0, preload), minPreload)),
      effectivePreload (preloadFrames)
{
    formats.registerBasicFormats();   // WAV, AIFF, FLAC, Ogg, CAF on macOS
}

int SamplePool::add (const juce::File& file)
{
    const auto key = file.getFullPathName();

    if (auto it = idsByPath.find (key); it != idsByPath.end())
        return it->second;

    const int id = (int) sources.size();
    sources.push_back (std::make_unique<SampleSource> (id, file));
    idsByPath.emplace (key, id);
    return id;
}

int SamplePool::computePreloadForBudget() const noexcept
{
    if (memoryBudget == 0)
        return preloadFrames;

    auto bytesFor = [this] (int frames)
    {
        size_t bytes = 0;
        for (auto& s : sources)
            if (s->isProbed())
                bytes += s->getHeadBytesFor (frames);
        return bytes;
    };

    if (bytesFor (preloadFrames) <= memoryBudget)
        return preloadFrames;

    // Total size grows monotonically with the head: binary search the largest that fits.
    int lo = minPreloadFrames, hi = preloadFrames;
    while (lo < hi)
    {
        const int mid = lo + (hi - lo + 1) / 2;
        if (bytesFor (mid) <= memoryBudget) lo = mid;
        else                                hi = mid - 1;
    }

    return lo;
}

SamplePool::LoadResult SamplePool::loadAll (const std::function<bool (float)>& progress)
{
    LoadResult result;
    const auto total = (float) juce::jmax<size_t> (1, sources.size());

    // Pass 1 (budget only): read metadata so the head size can be chosen.
    // Progress 0..10 %.
    if (memoryBudget > 0)
    {
        for (size_t i = 0; i < sources.size(); ++i)
        {
            if (progress && ! progress (0.1f * (float) i / total))
            {
                result.cancelled = true;
                return result;
            }

            juce::String ignored;   // errors are reported by pass 2
            if (! sources[i]->isProbed())
                sources[i]->probe (formats, ignored);
        }

        effectivePreload = computePreloadForBudget();

        size_t minimumBytes = 0;
        for (auto& s : sources)
            if (s->isProbed())
                minimumBytes += s->getHeadBytesFor (minPreloadFrames);
        result.budgetExceeded = minimumBytes > memoryBudget;
    }

    result.preloadFrames = effectivePreload;
    const float base = memoryBudget > 0 ? 0.1f : 0.0f;

    // Pass 2: heads
    for (size_t i = 0; i < sources.size(); ++i)
    {
        if (progress && ! progress (base + (1.0f - base) * (float) i / total))
        {
            result.cancelled = true;
            return result;
        }

        auto& source = *sources[i];

        if (source.isLoaded())
        {
            ++result.numLoaded;
            continue;
        }

        juce::String error;

        if (source.load (formats, effectivePreload, error))
            ++result.numLoaded;
        else
            result.errors.add (error);
    }

    if (progress)
        progress (1.0f);

    return result;
}

int SamplePool::getMaxChannels() const noexcept
{
    int maxChannels = 0;

    for (auto& s : sources)
        maxChannels = juce::jmax (maxChannels, s->getNumChannels());

    return maxChannels;
}

size_t SamplePool::getResidentBytes() const noexcept
{
    size_t bytes = 0;

    for (auto& s : sources)
        bytes += s->getResidentBytes();

    return bytes;
}

} // namespace kumdrums
