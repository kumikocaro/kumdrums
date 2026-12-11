#include "KitBrowser.h"
#include "PluginProcessor.h"

namespace kumdrums
{

KitBrowser::KitBrowser (KumDrumsAudioProcessor& p)
    : processor (p)
{
    closeButton.onClick = [this] { if (onClose) onClose(); };
    rescanButton.onClick = [this] { refresh(); };
    openFolderButton.onClick = []
    {
        const auto folder = KitLibrary::getFolder();
        folder.createDirectory();
        folder.revealToUser();
    };
    moreButton.onClick = [] { juce::URL ("https://drumgizmo.org/wiki/doku.php?id=kits").launchInDefaultBrowser(); };

    for (auto* b : { &closeButton, &openFolderButton, &rescanButton, &moreButton })
        addAndMakeVisible (*b);

    refresh();
}

void KitBrowser::refresh()
{
    installed = KitLibrary::scan();
    groups = KitLibrary::group (installed);

    variantBoxes.clear();
    for (size_t i = 0; i < groups.size(); ++i)
    {
        if (groups[i].variants.size() < 2)
        {
            variantBoxes.push_back (nullptr);
            continue;
        }

        auto box = std::make_unique<juce::ComboBox>();
        int id = 1;
        const bool mixed = groups[i].format.contains ("+");
        for (auto& v : groups[i].variants)
            box->addItem (v.variant.toUpperCase() + (mixed ? "  /  " + v.format.toUpperCase() : juce::String()), id++);
        box->setTooltip ("Variant of " + groups[i].name);
        box->onChange = [this, i]
        {
            const auto f = selectedFile (i);
            if (f != juce::File() && f != processor.getKitFile())
                processor.loadKit (f);
            repaint();
        };
        addAndMakeVisible (*box);
        variantBoxes.push_back (std::move (box));
    }

    syncVariantSelectors();
    resized();
    repaint();
}

void KitBrowser::syncVariantSelectors()
{
    lastKitFile = processor.getKitFile();

    for (size_t i = 0; i < groups.size(); ++i)
        if (auto* box = variantBoxes[i].get())
        {
            // The loaded variant when it is from this kit, otherwise the kit's default (first)
            const int index = groups[i].indexOf (lastKitFile);
            if (index >= 0 || box->getSelectedId() == 0)
                box->setSelectedId (juce::jmax (0, index) + 1, juce::dontSendNotification);
        }
}

juce::File KitBrowser::selectedFile (size_t group) const
{
    const auto& g = groups[group];
    if (auto* box = variantBoxes[group].get())
    {
        const int index = box->getSelectedId() - 1;
        if (juce::isPositiveAndBelow (index, (int) g.variants.size()))
            return g.variants[(size_t) index].file;
    }
    return g.defaultFile;
}

void KitBrowser::update()
{
    const auto status = processor.getKitInstaller().getStatus();

    if (status != lastStatus && status == KitInstaller::Status::Done)
        refresh();

    if (processor.getKitFile() != lastKitFile)
    {
        syncVariantSelectors();
        repaint();
    }

    if (status != lastStatus || processor.getKitInstaller().isBusy())
        repaint();

    lastStatus = status;
}

void KitBrowser::resized()
{
    using namespace theme;

    auto r = getLocalBounds().reduced (grid * 3);
    auto top = r.removeFromTop (grid * 6);
    closeButton.setBounds (top.removeFromRight (grid * 12).withSizeKeepingCentre (grid * 12, grid * 4));
    top.removeFromRight (grid);
    rescanButton.setBounds (top.removeFromRight (grid * 12).withSizeKeepingCentre (grid * 12, grid * 4));
    top.removeFromRight (grid);
    openFolderButton.setBounds (top.removeFromRight (grid * 16).withSizeKeepingCentre (grid * 16, grid * 4));

    footerArea = r.removeFromBottom (grid * 5);
    moreButton.setBounds (footerArea.withLeft (footerArea.getRight() - grid * 14).withSizeKeepingCentre (grid * 14, grid * 4));

    r.removeFromTop (grid * 2);
    leftArea = r.removeFromLeft (r.getWidth() * 2 / 5);
    r.removeFromLeft (grid * 3);
    rightArea = r;

    // Installed: one row per kit folder, variant selector on the right
    installedRows.clear();
    auto list = leftArea.withTrimmedTop (grid * 4);
    for (size_t i = 0; i < groups.size(); ++i)
    {
        const auto row = list.removeFromTop (grid * 6).withTrimmedBottom (grid);
        installedRows.push_back (row);
        if (auto* box = variantBoxes[i].get())
            box->setBounds (row.withLeft (row.getRight() - juce::jmin (grid * 22, row.getWidth() / 2)).reduced (grid, grid));
    }

    // Catalog
    catalogRows.clear();
    catalogButtons.clear();
    auto cat = rightArea.withTrimmedTop (grid * 4);
    const int rowH = juce::jlimit (grid * 7, grid * 10, cat.getHeight() / juce::jmax (1, (int) getKitCatalog().size()));
    for (size_t i = 0; i < getKitCatalog().size(); ++i)
    {
        auto row = cat.removeFromTop (rowH).withTrimmedBottom (grid);
        catalogRows.push_back (row);
        catalogButtons.push_back (row.withLeft (row.getRight() - grid * 16).reduced (grid, grid * 2));
    }
}

void KitBrowser::paint (juce::Graphics& g)
{
    using namespace theme;

    g.fillAll (background);

    // Title
    auto top = getLocalBounds().reduced (grid * 3).removeFromTop (grid * 6);
    g.setColour (ink);
    g.setFont (display (30.0f));
    g.drawText ("KITS", top.removeFromLeft (grid * 12), juce::Justification::centredLeft, false);
    g.setColour (inkMuted());
    g.setFont (mono (10.0f));
    g.drawText (KitLibrary::getFolder().getFullPathName(), top, juce::Justification::centredLeft, true);

    const auto currentKit = processor.getKitFile();

    // Installed
    g.setColour (inkMuted());
    g.setFont (mono (10.0f));
    g.drawText ("INSTALLED  /  CLICK TO LOAD", leftArea.withHeight (grid * 3), juce::Justification::centredLeft, false);

    if (installed.empty())
    {
        g.setColour (inkMuted());
        g.setFont (mono (11.0f));
        g.drawFittedText ("NO KITS YET.\nINSTALL A FREE ONE ON THE RIGHT,\nOR DROP A KIT FOLDER INTO THE LIBRARY.",
                          leftArea.withTrimmedTop (grid * 5).withHeight (grid * 8), juce::Justification::topLeft, 3);
    }

    for (size_t i = 0; i < groups.size() && i < installedRows.size(); ++i)
    {
        const auto& k = groups[i];
        const auto row = installedRows[i];
        const bool isCurrent = k.indexOf (currentKit) >= 0;
        const bool isHot = hovered.kind == 1 && hovered.index == (int) i;

        g.setColour (isCurrent ? accent : background);
        g.fillRect (row);
        g.setColour (isCurrent ? accent : (isHot ? ochre : inkFaint()));
        g.drawRect (row, isHot || isCurrent ? 2 : 1);

        auto t = row.reduced (grid, 0);
        if (auto* box = variantBoxes[i].get())
            t.setRight (box->getX() - grid);

        g.setColour (isCurrent ? background : ink);
        g.setFont (heading (14.0f));
        g.drawText (k.name.toUpperCase(), t.removeFromLeft (t.getWidth() * 3 / 5), juce::Justification::centredLeft, true);
        g.setFont (mono (10.0f));
        g.drawText (k.format.toUpperCase(), t, juce::Justification::centredRight, true);
    }

    // Catalog
    g.setColour (inkMuted());
    g.setFont (mono (10.0f));
    g.drawText ("FREE KITS  /  DRUMGIZMO.ORG + SFZ  /  DOWNLOAD AND INSTALL", rightArea.withHeight (grid * 3), juce::Justification::centredLeft, false);

    auto& installer = processor.getKitInstaller();
    const auto busyId = installer.isBusy() || installer.getStatus() == KitInstaller::Status::Failed
                     || installer.getStatus() == KitInstaller::Status::Cancelled || installer.getStatus() == KitInstaller::Status::Done
                            ? installer.getKitId() : juce::String();

    for (size_t i = 0; i < getKitCatalog().size() && i < catalogRows.size(); ++i)
    {
        const auto& kit = getKitCatalog()[i];
        auto row = catalogRows[i];
        const auto button = catalogButtons[i];
        const bool isInstalled = KitLibrary::isInstalled (kit.id);
        const bool isThis = busyId == kit.id;
        const bool working = isThis && installer.isBusy();
        const bool hot = hovered.kind == 2 && hovered.index == (int) i;

        g.setColour (inkFaint());
        g.drawRect (row, 1);

        auto text = row.reduced (grid, grid / 2).withTrimmedRight (button.getWidth() + grid * 2);
        g.setColour (ink);
        g.setFont (heading (15.0f));
        g.drawText (juce::String (kit.name).toUpperCase(), text.removeFromTop (text.getHeight() / 3), juce::Justification::bottomLeft, true);
        g.setColour (inkMuted());
        g.setFont (mono (10.0f));
        g.drawText (kit.description, text.removeFromTop (text.getHeight() / 2), juce::Justification::centredLeft, true);
        const auto size = kit.downloadBytes >= 1000000000LL ? juce::String ((double) kit.downloadBytes / 1.0e9, 1) + " GB"
                                                            : juce::String (juce::roundToInt ((double) kit.downloadBytes / 1.0e6)) + " MB";
        g.drawText (size + " DOWNLOAD  /  " + juce::String (kit.microphones)
                        + " MICS  /  " + kit.license,
                    text, juce::Justification::topLeft, true);

        // Button / progress
        if (working)
        {
            const auto bar = button.toFloat();
            g.setColour (inkFaint());
            g.drawRect (bar, 1.0f);
            g.setColour (accent);
            g.fillRect (bar.reduced (2.0f).withWidth ((bar.getWidth() - 4.0f) * juce::jlimit (0.0f, 1.0f, installer.getProgress())));
            g.setColour (ink);
            g.setFont (mono (10.0f, true));
            const auto s = installer.getStatus();
            g.drawText (s == KitInstaller::Status::Downloading ? juce::String (juce::roundToInt (installer.getProgress() * 100)) + "%  CANCEL"
                        : s == KitInstaller::Status::Verifying ? juce::String ("CHECKING") : juce::String ("UNPACKING"),
                        button, juce::Justification::centred, false);
        }
        else
        {
            const auto label = isInstalled ? juce::String ("INSTALLED") : juce::String ("INSTALL");
            g.setColour (isInstalled ? background : (hot ? accent : background));
            g.fillRect (button);
            g.setColour (isInstalled ? inkMuted() : (hot ? background : ink));
            g.drawRect (button, 1);
            g.setFont (mono (11.0f, true));
            g.drawText (label, button, juce::Justification::centred, false);
        }

        if (isThis)
        {
            const auto s = installer.getStatus();
            g.setColour (s == KitInstaller::Status::Failed ? accentDeep : (s == KitInstaller::Status::Done ? ochre : inkMuted()));
            g.setFont (mono (9.0f));
            g.drawText (installer.getMessage(), row.withTop (row.getBottom() - 14).withTrimmedLeft (grid).withTrimmedRight (grid),
                        juce::Justification::centredRight, true);
        }
    }

    // Footer: licence note
    g.setColour (inkMuted());
    g.setFont (mono (10.0f));
    g.drawFittedText ("ALL THESE KITS ARE CREATIVE COMMONS BY 4.0: IF YOU RELEASE MUSIC WITH THEM, CREDIT THE AUTHOR "
                      "(\"DRUM SAMPLES PROVIDED BY DRUMGIZMO.ORG\" / \"NAKED DRUMS BY WILKINSON AUDIO\").  "
                      "ANY SFZ OR DRUMKIT.XML FOLDER COPIED INTO THE LIBRARY SHOWS UP HERE.",
                      footerArea.withTrimmedRight (grid * 16), juce::Justification::centredLeft, 2);
}

KitBrowser::Hit KitBrowser::findItemAt (juce::Point<int> pos) const
{
    for (int i = 0; i < (int) installedRows.size(); ++i)
        if (installedRows[(size_t) i].contains (pos))
            return { 1, i };

    for (int i = 0; i < (int) catalogButtons.size(); ++i)
        if (catalogButtons[(size_t) i].contains (pos))
            return { 2, i };

    return {};
}

void KitBrowser::mouseDown (const juce::MouseEvent& e)
{
    const auto hit = findItemAt (e.getPosition());
    auto& installer = processor.getKitInstaller();

    if (hit.kind == 1)
    {
        processor.loadKit (selectedFile ((size_t) hit.index));
        if (onClose)
            onClose();
    }
    else if (hit.kind == 2)
    {
        const auto& kit = getKitCatalog()[(size_t) hit.index];

        if (installer.isBusy())
        {
            if (installer.getKitId() == kit.id)
                installer.cancel();
            return;
        }

        if (KitLibrary::isInstalled (kit.id))
        {
            // Load the installed copy (the variant selected in its row)
            for (size_t i = 0; i < groups.size(); ++i)
                if (groups[i].name == kit.id)
                {
                    processor.loadKit (selectedFile (i));
                    if (onClose)
                        onClose();
                    return;
                }
            return;
        }

        installer.install (kit);
        repaint();
    }
}

void KitBrowser::mouseMove (const juce::MouseEvent& e)
{
    const auto hit = findItemAt (e.getPosition());
    if (hit.kind != hovered.kind || hit.index != hovered.index)
    {
        hovered = hit;
        setMouseCursor (hit.kind != 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void KitBrowser::mouseExit (const juce::MouseEvent&)
{
    hovered = {};
    repaint();
}

} // namespace kumdrums
