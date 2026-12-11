#pragma once

#include "SampleSource.h"

#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace kumdrums
{

/**
    Owns every SampleSource of a kit. Paths are de-duplicated, so a WAV used
    by several regions is preloaded once.

    Built and loaded off the audio thread (KitLoader). The pool must outlive
    every open stream that points into it.
*/
class SamplePool
{
public:
    /**
        preloadFrames: head size per file (the maximum when a budget is set).
        memoryBudgetBytes: 0 = unlimited. Otherwise loadAll() shrinks the head
        so all heads fit the budget, never below minPreloadFrames.
    */
    explicit SamplePool (int preloadFrames = 32768, size_t memoryBudgetBytes = 0, int minPreloadFrames = 8192);

    /** Registers a file and returns its id. Does not read it yet. */
    int add (const juce::File& file);

    struct LoadResult
    {
        int numLoaded = 0;
        bool cancelled = false;
        int preloadFrames = 0;        // head size actually used
        bool budgetExceeded = false;  // even the minimum head doesn't fit the budget
        juce::StringArray errors;
    };

    /** Non-realtime. progress(0..1) may return false to cancel. */
    LoadResult loadAll (const std::function<bool (float)>& progress = {});

    const SampleSource* get (int id) const noexcept
    {
        return juce::isPositiveAndBelow (id, (int) sources.size()) ? sources[(size_t) id].get() : nullptr;
    }

    int size() const noexcept               { return (int) sources.size(); }
    /** Head size in use (after loadAll(), possibly reduced by the budget). */
    int getPreloadFrames() const noexcept   { return effectivePreload; }
    int getMaxPreloadFrames() const noexcept { return preloadFrames; }
    size_t getMemoryBudget() const noexcept { return memoryBudget; }

    /** Largest head (between min and max) whose total size fits the budget. Needs probed sources. */
    int computePreloadForBudget() const noexcept;
    int getMaxChannels() const noexcept;
    size_t getResidentBytes() const noexcept;

private:
    const int preloadFrames;
    const size_t memoryBudget;
    const int minPreloadFrames;
    int effectivePreload;
    juce::AudioFormatManager formats;
    std::vector<std::unique_ptr<SampleSource>> sources;
    std::map<juce::String, int> idsByPath;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SamplePool)
};

} // namespace kumdrums
