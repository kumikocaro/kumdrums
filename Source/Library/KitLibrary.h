#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace kumdrums
{

/** A loadable kit file found in the library folder. */
struct LibraryKit
{
    juce::String name;      // kit folder name ("DRSKit")
    juce::String variant;   // "full", "basic"... (empty when there is only one)
    juce::String format;    // "DrumGizmo" or "SFZ"
    juce::File file;
};

/** All the variants of one kit folder, shown as one entry with a variant selector. */
struct LibraryKitGroup
{
    juce::String name;                  // kit folder name
    juce::String format;                // "SFZ", "DrumGizmo", or "SFZ + DrumGizmo"
    std::vector<LibraryKit> variants;   // the default one first
    juce::File defaultFile;

    /** Index of the variant with this file, -1 when it is not part of the group. */
    int indexOf (const juce::File& f) const
    {
        for (size_t i = 0; i < variants.size(); ++i)
            if (variants[i].file == f)
                return (int) i;
        return -1;
    }
};

/**
    The kits folder: ~/Music/KumDrums/Kits. Every subfolder is a kit; its
    .sfz files and DrumGizmo drumkit .xml files are listed (a kit may have
    several variants, like DRSKit_full / DRSKit_basic). Symlinked folders
    are followed.
*/
struct KitLibrary
{
    static juce::File getFolder();

    /** Non-realtime, may take a moment on large folders. */
    static std::vector<LibraryKit> scan (const juce::File& folder = getFolder());

    /** The kit to load when nothing else is: a "full" DrumGizmo variant first. */
    static juce::File chooseDefault (const std::vector<LibraryKit>& kits);

    /** One entry per kit folder, in scan order, default variant first. */
    static std::vector<LibraryKitGroup> group (const std::vector<LibraryKit>& kits);

    /** True when a top-level folder of the library has this name (catalog kits install there). */
    static bool isInstalled (const juce::String& folderName, const juce::File& folder = getFolder());
};

} // namespace kumdrums
