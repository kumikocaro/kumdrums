#pragma once

#include "Theme.h"
#include "Library/KitCatalog.h"
#include "Library/KitLibrary.h"
#include "Library/KitInstaller.h"

namespace kumdrums
{

class KumDrumsAudioProcessor;

/**
    The kit library, shown over the kit view:

      INSTALLED (~/Music/KumDrums/Kits)      |  FREE KITS (drumgizmo.org)
      DRSKIT     [FULL v]  -> click          |  name, size, mics  [INSTALL] / progress [CANCEL]

    One row per kit folder; kits with several variants (DRSKit full / basic,
    Naked Drums mic mixes...) get a selector: picking a variant loads it,
    clicking the row loads the selected one and closes the library.

    Installing downloads, checks and unpacks the kit, then loads it.
*/
class KitBrowser final : public juce::Component
{
public:
    explicit KitBrowser (KumDrumsAudioProcessor& processor);

    std::function<void()> onClose;

    void refresh();                  // rescan the library folder
    void update();                   // installer progress, at the GUI frame rate

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    struct Hit { int kind = 0; int index = -1; };   // 1 installed row, 2 catalog button
    Hit findItemAt (juce::Point<int>) const;

    KumDrumsAudioProcessor& processor;
    void syncVariantSelectors();
    juce::File selectedFile (size_t group) const;

    std::vector<LibraryKit> installed;
    std::vector<LibraryKitGroup> groups;
    std::vector<std::unique_ptr<juce::ComboBox>> variantBoxes;   // one per group, null when it has one variant
    juce::File lastKitFile;
    std::vector<juce::Rectangle<int>> installedRows, catalogRows, catalogButtons;
    juce::Rectangle<int> leftArea, rightArea, footerArea;
    Hit hovered;

    juce::TextButton closeButton { "Close" }, openFolderButton { "Open folder" },
                     rescanButton { "Rescan" }, moreButton { "More kits" };

    KitInstaller::Status lastStatus = KitInstaller::Status::Idle;
};

} // namespace kumdrums
