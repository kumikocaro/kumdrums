#include "KitLibrary.h"

#include <algorithm>

namespace kumdrums
{

juce::File KitLibrary::getFolder()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("KumDrums").getChildFile ("Kits");
}

static bool isDrumGizmoKitFile (const juce::File& f)
{
    if (! f.hasFileExtension ("xml") || f.getFileName().containsIgnoreCase ("midimap"))
        return false;

    // Only look at the start of the file: drumkit.xml has <drumkit near the top
    juce::FileInputStream in (f);
    if (! in.openedOk())
        return false;

    juce::MemoryBlock head;
    in.readIntoMemoryBlock (head, 1024);
    return head.toString().contains ("<drumkit");
}

static void collect (const juce::File& dir, const juce::String& kitName, int depth, std::vector<LibraryKit>& out)
{
    // Deep enough for GitHub archives ("Kit/<repo>-<commit>/Author/Kit/Stereo/kit.sfz")
    if (depth > 5)
        return;

    for (const auto& entry : juce::RangedDirectoryIterator (dir, false, "*", juce::File::findFilesAndDirectories))
    {
        const auto f = entry.getFile();

        if (f.getFileName().startsWithChar ('.'))
            continue;

        if (entry.isDirectory())
        {
            // Per-microphone SFZ files ("Multi/Kick In.sfz") only play one mic: not a kit on their own
            if (f.getFileName().equalsIgnoreCase ("Multi"))
                continue;

            // Instrument folders of DrumGizmo kits hold no kit files: no need to go deep
            collect (f, kitName, depth + 1, out);
        }
        else if (f.hasFileExtension ("sfz"))
        {
            out.push_back ({ kitName, f.getFileNameWithoutExtension(), "SFZ", f });
        }
        else if (isDrumGizmoKitFile (f))
        {
            out.push_back ({ kitName, f.getFileNameWithoutExtension(), "DrumGizmo", f });
        }
    }
}

std::vector<LibraryKit> KitLibrary::scan (const juce::File& folder)
{
    std::vector<LibraryKit> kits;

    if (! folder.isDirectory())
        return kits;

    juce::Array<juce::File> dirs;
    for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "*", juce::File::findDirectories))
        if (! entry.getFile().getFileName().startsWithChar ('.'))
            dirs.add (entry.getFile());
    dirs.sort();

    for (auto& dir : dirs)
    {
        std::vector<LibraryKit> found;
        collect (dir, dir.getFileName(), 0, found);

        // Variant names: drop the kit name prefix ("DRSKit_full" -> "full")
        for (auto& k : found)
        {
            auto v = k.variant;
            for (auto prefix : { k.name, k.name.replace ("Kit", ""), juce::String ("drumkit") })
                if (prefix.isNotEmpty() && v.startsWithIgnoreCase (prefix))
                    v = v.substring (prefix.length()).trimCharactersAtStart ("_- ");
            k.variant = found.size() > 1 ? (v.isEmpty() ? juce::String ("main") : v) : juce::String();
        }

        std::sort (found.begin(), found.end(), [] (auto& a, auto& b) { return a.variant < b.variant; });
        kits.insert (kits.end(), found.begin(), found.end());
    }

    return kits;
}

juce::File KitLibrary::chooseDefault (const std::vector<LibraryKit>& kits)
{
    for (auto& k : kits)
        if (k.format == "DrumGizmo" && k.variant.equalsIgnoreCase ("full"))
            return k.file;

    for (auto& k : kits)
        if (k.format == "DrumGizmo")
            return k.file;

    // An SFZ named like its kit folder ("Naked Drums/.../Naked Drums.sfz") is the main one
    for (auto& k : kits)
        if (k.variant.isEmpty() || k.variant == "main")
            return k.file;

    return kits.empty() ? juce::File() : kits.front().file;
}

std::vector<LibraryKitGroup> KitLibrary::group (const std::vector<LibraryKit>& kits)
{
    std::vector<LibraryKitGroup> groups;

    for (auto& k : kits)
    {
        if (groups.empty() || groups.back().name != k.name)
            groups.push_back ({ k.name, {}, {}, {} });
        groups.back().variants.push_back (k);
    }

    for (auto& g : groups)
    {
        g.defaultFile = chooseDefault (g.variants);
        std::stable_partition (g.variants.begin(), g.variants.end(), [&] (auto& v) { return v.file == g.defaultFile; });

        juce::StringArray formats;
        for (auto& v : g.variants)
            formats.addIfNotAlreadyThere (v.format);
        g.format = formats.joinIntoString (" + ");
    }

    return groups;
}

bool KitLibrary::isInstalled (const juce::String& folderName, const juce::File& folder)
{
    return folder.getChildFile (folderName).isDirectory();
}

} // namespace kumdrums
