#include "PluginEditor.h"
#include "Engine/MixPresets.h"

namespace kumdrums
{

KumDrumsAudioProcessorEditor::KumDrumsAudioProcessorEditor (KumDrumsAudioProcessor& p)
    : AudioProcessorEditor (p),
      audioProcessor (p),
      channelStrip (p.getParameters(), [&p] (int channel) { return &p.getChannelEq (channel); }),
      busStrip (p.getParameters()),
      mixerPanel (p.getParameters()),
      piecePanel (p),
      channelsPanel (p.getParameters()),
      masterFxPanel (p.getParameters()),
      kitBrowser (p)
{
    setLookAndFeel (&lookAndFeel);
    auto trigger = [this] (int instrument, int velocity) { audioProcessor.triggerInstrument (instrument, velocity); };
    kitView.onTrigger = trigger;
    articulationPanel.onTrigger = trigger;
    kitView.onSelect = [this] (int index) { selectPiece (index); };

    loadButton.onClick = [this] { chooseKit(); };
    kitsButton.onClick = [this] { showBrowser (! kitBrowser.isVisible()); };
    kitBrowser.onClose = [this] { showBrowser (false); };
    addAndMakeVisible (kitsButton);
    addChildComponent (kitBrowser);

    for (int preset = 0; preset < numMidiMapPresets; ++preset)
        midiMapBox.addItem (juce::String (getMidiMapPresetName ((MidiMapPreset) preset)).toUpperCase(), preset + 1);
    midiMapAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        audioProcessor.getParameters(), ParamID::midiMap, midiMapBox);
    addAndMakeVisible (midiMapBox);

    addAndMakeVisible (kitView);
    addAndMakeVisible (articulationPanel);
    addAndMakeVisible (piecePanel);
    addChildComponent (channelsPanel);
    addChildComponent (channelStrip);
    addChildComponent (busStrip);
    addChildComponent (mixerPanel);
    addChildComponent (masterFxPanel);
    addAndMakeVisible (loadButton);

    channelsPanel.onSelect = [this] (int channel) { selectChannel (channel); };
    mixerPanel.onBusSelected = [this] (int bus) { selectBus (bus); };

    // Mix presets: the whole mix at once (not the kit, the MIDI map or each drum's tune / volume / decay)
    {
        int id = 1;
        for (auto& preset : getMixPresets())
            mixPresetBox.addItem (preset.name.toUpperCase(), id++);
        mixPresetBox.setTextWhenNothingSelected ("CHOOSE...");
        mixPresetBox.setTooltip ("Replaces the whole mix: channel strips, OH / room processing, buses, reverb, master bus, boost and synth layers");
        mixPresetBox.onChange = [this]
        {
            if (const int index = mixPresetBox.getSelectedId() - 1; index >= 0)
                applyMixPreset (audioProcessor.getParameters(), index);
        };
        addAndMakeVisible (mixPresetBox);
    }

    for (auto* tab : { &kitTab, &mixerTab })
    {
        tab->setRadioGroupId (1);
        tab->setClickingTogglesState (true);
        addAndMakeVisible (*tab);
    }
    kitTab.onClick   = [this] { showMixerPage (false); };
    mixerTab.onClick = [this] { showMixerPage (true); };
    kitTab.setToggleState (true, juce::dontSendNotification);

    setResizable (true, true);
    setResizeLimits (1100, 760, 1920, 1300);
    setSize (1320, 860);

    updateFromProcessor();
    startTimerHz (60);

    // Nothing loaded and no kits installed yet: start in the library
    if (audioProcessor.getKitFile() == juce::File() && KitLibrary::scan().empty())
        showBrowser (true);
}

KumDrumsAudioProcessorEditor::~KumDrumsAudioProcessorEditor()
{
    setLookAndFeel (nullptr);
}

//==============================================================================
void KumDrumsAudioProcessorEditor::resized()
{
    using namespace theme;

    auto r = getLocalBounds();
    headerArea = r.removeFromTop (grid * 9);
    footerArea = r.removeFromBottom (grid * 4);

    auto controls = headerArea.withTrimmedRight (grid * 3);
    loadButton.setBounds (controls.removeFromRight (grid * 14).withSizeKeepingCentre (grid * 14, grid * 5));
    controls.removeFromRight (grid);
    kitsButton.setBounds (controls.removeFromRight (grid * 10).withSizeKeepingCentre (grid * 10, grid * 5));
    controls.removeFromRight (grid * 2);
    midiMapBox.setBounds (controls.removeFromRight (grid * 26).withSizeKeepingCentre (grid * 26, grid * 5).withTrimmedTop (grid * 2));
    midiMapLabelArea = midiMapBox.getBounds().withY (midiMapBox.getY() - 16).withHeight (14);

    tabArea = r.removeFromTop (grid * 5);
    {
        auto tabs = tabArea.reduced (grid * 3, grid);
        kitTab.setBounds (tabs.removeFromLeft (grid * 12));
        tabs.removeFromLeft (grid);
        mixerTab.setBounds (tabs.removeFromLeft (grid * 12));
        mixPresetBox.setBounds (tabs.removeFromRight (grid * 30));
        presetLabelArea = tabs.removeFromRight (grid * 14);
    }

    // MIXER page: channels and buses on top, the selected channel's processing below
    mixerArea = r;
    {
        auto m = mixerArea;
        // Bottom, full width: the selected channel, bus or the master bus
        auto bottom = m.removeFromBottom (juce::jmax (grid * 42, m.getHeight() * 53 / 100));
        masterFxPanel.setBounds (bottom);
        channelStrip.setBounds (bottom);
        busStrip.setBounds (bottom);
        mixerPanel.setBounds (m.removeFromRight (juce::jlimit (grid * 44, grid * 56, m.getWidth() * 3 / 10)));
        channelsPanel.setBounds (m);
    }

    // KIT page
    rightColumn = r.removeFromRight (juce::jlimit (grid * 56, grid * 66, getWidth() * 2 / 5));
    kitView.setBounds (r);
    kitBrowser.setBounds (r);

    auto right = rightColumn;
    piecePanel.setBounds (right.removeFromBottom (juce::jmax (grid * 50, right.getHeight() * 11 / 20)));
    articulationPanel.setBounds (right);
}

void KumDrumsAudioProcessorEditor::drawHeader (juce::Graphics& g)
{
    using namespace theme;

    auto h = headerArea.reduced (grid * 3, 0);

    // Wordmark: a solid orange square + KUMDRUMS
    auto mark = h.removeFromLeft (grid * 4).withSizeKeepingCentre (grid * 3, grid * 3).toFloat();
    g.setColour (accent);
    g.fillRect (mark);
    h.removeFromLeft (grid);
    g.setColour (ink);
    g.setFont (display (34.0f));
    g.drawText ("KUMDRUMS", h.removeFromLeft (grid * 21), juce::Justification::centredLeft, false);

    g.setColour (inkFaint());
    g.fillRect (h.getX(), h.getY() + grid * 2, 1, h.getHeight() - grid * 4);
    h.removeFromLeft (grid * 2);

    // MIDI map caption (the combo box sits under it)
    g.setColour (inkMuted());
    g.setFont (mono (9.0f));
    g.drawText ("MIDI MAP", midiMapLabelArea, juce::Justification::centredLeft, false);

    // Stats (right side, before the MIDI map and the kit buttons)
    h.removeFromRight (grid * 55);
    auto drawStat = [&] (const juce::String& label, const juce::String& value, bool alert)
    {
        auto cell = h.removeFromRight (grid * 11).reduced (grid, grid * 2);
        g.setColour (inkMuted());
        g.setFont (mono (9.0f));
        g.drawText (label, cell.removeFromTop (12), juce::Justification::centredLeft, false);
        g.setColour (alert ? accent : ink);
        g.setFont (mono (16.0f, true));
        g.drawText (value, cell, juce::Justification::centredLeft, false);
    };

    drawStat ("XRUNS", juce::String ((juce::int64) underruns), underruns > 0);
    drawStat ("RAM", kitInfo.isEmpty() ? juce::String ("-")
                                      : juce::String (juce::roundToInt ((double) kitInfo.residentBytes / (1024.0 * 1024.0))) + " MB", false);
    drawStat ("STREAMS", juce::String (streams), false);
    drawStat ("VOICES", juce::String (voices) + "/" + juce::String (audioProcessor.getMaxPolyphony()), false);

    // Kit name + status
    const bool failed = status == KitLoader::Status::Failed;
    auto kit = h.reduced (0, grid * 2);
    g.setColour (inkMuted());
    g.setFont (mono (9.0f));
    g.drawText ("KIT", kit.removeFromTop (12), juce::Justification::centredLeft, false);
    g.setColour (failed ? accentDeep : ink);
    g.setFont (heading (17.0f));
    const auto name = ! kitInfo.isEmpty() && status == KitLoader::Status::Ready ? kitInfo.name : statusText;
    g.drawFittedText (name.toUpperCase(), kit.withTrimmedRight (grid * 3), juce::Justification::centredLeft, 1);

    g.setColour (ink);
    g.fillRect (0, headerArea.getBottom() - 1, getWidth(), 1);
}

void KumDrumsAudioProcessorEditor::drawFooter (juce::Graphics& g)
{
    using namespace theme;

    g.setColour (ink);
    g.fillRect (0, footerArea.getY(), getWidth(), 1);

    // Loading progress runs along the footer line
    if (status == KitLoader::Status::Parsing || status == KitLoader::Status::Loading)
    {
        g.setColour (accent);
        g.fillRect (0, footerArea.getY() - 1, (int) ((float) getWidth() * juce::jlimit (0.02f, 1.0f, progress)), 3);
    }

    auto f = footerArea.reduced (grid * 3, 0);
    g.setFont (mono (10.0f));

    g.setColour (inkMuted());
    g.drawText ("DROP .SFZ / DRUMKIT.XML", f.removeFromRight (grid * 26), juce::Justification::centredRight, false);

    if (status == KitLoader::Status::Ready && ! kitInfo.isEmpty())
    {
        g.setColour (inkMuted());
        g.drawText (statusText.toUpperCase(), f.removeFromLeft (f.getWidth() / 2), juce::Justification::centredLeft, true);
    }

    if (ignoredText.isNotEmpty())
    {
        g.setColour (accent);
        g.drawText (ignoredText, f, juce::Justification::centredLeft, true);
    }
    else if (warningText.isNotEmpty())
    {
        g.setColour (ochre);
        g.drawText (warningText, f, juce::Justification::centredLeft, true);
    }
    else if (status == KitLoader::Status::Failed)
    {
        g.setColour (accentDeep);
        g.drawText (statusText, f, juce::Justification::centredLeft, true);
    }
}

void KumDrumsAudioProcessorEditor::paint (juce::Graphics& g)
{
    using namespace theme;

    g.fillAll (background);
    drawHeader (g);
    drawFooter (g);

    g.setColour (ink);
    g.fillRect (0, tabArea.getBottom() - 1, getWidth(), 1);

    g.setColour (inkMuted());
    g.setFont (mono (10.0f));
    g.drawText ("MIX PRESET", presetLabelArea.withTrimmedRight (grid), juce::Justification::centredRight, false);
    g.setColour (ink);

    if (mixerPage)
    {
        g.fillRect (mixerPanel.getX(), mixerPanel.getY(), 1, mixerPanel.getHeight());
        g.fillRect (mixerArea.getX(), channelStrip.getY(), mixerArea.getWidth(), 1);
    }
    else
    {
        // Column divider and the line between pads and drum sound
        g.fillRect (rightColumn.getX(), rightColumn.getY(), 1, rightColumn.getHeight());
        g.fillRect (rightColumn.getX(), piecePanel.getY(), rightColumn.getWidth(), 1);
    }
}

void KumDrumsAudioProcessorEditor::paintOverChildren (juce::Graphics& g)
{
    if (dragOver)
    {
        g.setColour (theme::accent);
        g.drawRect (getLocalBounds().toFloat().reduced (2.0f), 4.0f);
    }
}

//==============================================================================
void KumDrumsAudioProcessorEditor::showMixerPage (bool mixer)
{
    mixerPage = mixer;
    (mixer ? mixerTab : kitTab).setToggleState (true, juce::dontSendNotification);

    for (juce::Component* c : std::initializer_list<juce::Component*> { &channelsPanel, &mixerPanel })
        c->setVisible (mixer);
    channelStrip.setVisible (mixer && busStripShown < 0);
    busStrip.setVisible (mixer && (busStripShown == 0 || busStripShown == 1));
    masterFxPanel.setVisible (mixer && busStripShown == 2);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &articulationPanel, &piecePanel })
        c->setVisible (! mixer);

    kitView.setVisible (! mixer && ! kitBrowser.isVisible());
    if (mixer)
    {
        kitBrowser.setVisible (false);
        kitsButton.setToggleState (false, juce::dontSendNotification);
    }

    repaint();
}

void KumDrumsAudioProcessorEditor::selectBus (int bus)
{
    busStripShown = bus;
    if (bus == 0 || bus == 1)
        busStrip.setBus (bus);
    mixerPanel.setSelectedBus (bus);
    channelsPanel.setSelected (-1);
    channelStrip.setVisible (false);
    busStrip.setVisible (mixerPage && (bus == 0 || bus == 1));
    masterFxPanel.setVisible (mixerPage && bus == 2);
}

void KumDrumsAudioProcessorEditor::selectChannel (int channel)
{
    busStripShown = -1;
    mixerPanel.setSelectedBus (-1);
    busStrip.setVisible (false);
    masterFxPanel.setVisible (false);
    channelStrip.setVisible (mixerPage);
    channelsPanel.setSelected (channel);
    channelStrip.setChannel (channel, juce::String (getChannelName (channel)).toUpperCase());
}

void KumDrumsAudioProcessorEditor::showBrowser (bool show)
{
    if (show && mixerPage)
        showMixerPage (false);

    if (show)
        kitBrowser.refresh();

    kitBrowser.setVisible (show);
    kitView.setVisible (! show);
    kitsButton.setToggleState (show, juce::dontSendNotification);
}

void KumDrumsAudioProcessorEditor::selectPieceOnChannel (int channel)
{
    const auto& pieces = kitView.getPieces();
    for (int i = 0; i < (int) pieces.size(); ++i)
        if (pieces[(size_t) i].channel == channel)
        {
            kitView.setSelectedPiece (i);
            selectPiece (i);
            return;
        }
}

void KumDrumsAudioProcessorEditor::selectPiece (int index)
{
    const auto& pieces = kitView.getPieces();
    const auto* piece = juce::isPositiveAndBelow (index, (int) pieces.size()) ? &pieces[(size_t) index] : nullptr;
    articulationPanel.setPiece (kitInfo, piece, audioProcessor.getMidiMapPreset());

    if (piece != nullptr && piece->channel >= 0)
    {
        channelStrip.setChannel (piece->channel, piece->label);
        piecePanel.setChannel (piece->channel, piece->label);
        channelsPanel.setSelected (piece->channel);
    }
}

void KumDrumsAudioProcessorEditor::updateFromProcessor()
{
    // New kit?
    if (const int version = audioProcessor.getKitInfoVersion(); version != kitVersion)
    {
        kitVersion = version;
        kitInfo = audioProcessor.getKitInfo();
        kitView.setKit (kitInfo);

        int numInstruments = 0;
        for (auto& a : kitInfo.articulations)
            numInstruments = juce::jmax (numInstruments, a.instrument + 1);

        instrumentToArticulation.assign ((size_t) numInstruments, -1);
        for (int i = 0; i < (int) kitInfo.articulations.size(); ++i)
            instrumentToArticulation[(size_t) kitInfo.articulations[(size_t) i].instrument] = i;

        // Hits from before this kit / before the editor opened shouldn't flash
        lastHitCount.assign ((size_t) numInstruments, 0);
        for (int i = 0; i < numInstruments; ++i)
            lastHitCount[(size_t) i] = audioProcessor.getInstrumentHitCount (i);

        std::array<bool, numChannels> used {};
        for (auto& a : kitInfo.articulations)
            if (juce::isPositiveAndBelow (a.channel, (int) numChannels))
                used[(size_t) a.channel] = true;
        channelsPanel.setUsedChannels (used);
        piecePanel.refreshSources();

        shownPreset = -1;
        repaint();
    }

    // MIDI map changed: the pads show other note numbers, and old warnings no longer apply
    if (const int preset = audioProcessor.getMidiMapPreset(); preset != shownPreset)
    {
        shownPreset = preset;
        selectPiece (kitView.getSelectedPiece());
        for (int n = 0; n < 128; ++n)
            ignoredBaseline[(size_t) n] = audioProcessor.getIgnoredNoteCount (n);
    }

    // Notes that arrive but play nothing: say which, so a wrong MIDI map is obvious
    {
        juce::StringArray silent;
        for (int n = 0; n < 128; ++n)
            if (audioProcessor.getIgnoredNoteCount (n) != ignoredBaseline[(size_t) n])
                silent.add (juce::String (n) + " " + getMidiNoteName (n));

        const auto text = silent.isEmpty() ? juce::String()
                                           : "SILENT NOTES (NOT IN THIS MIDI MAP): " + silent.joinIntoString (", ");
        if (text != ignoredText)
        {
            ignoredText = text;
            repaint (footerArea.expanded (0, 2));
        }
    }

    // Hits (MIDI and GUI)
    bool hit = false;
    for (int i = 0; i < (int) instrumentToArticulation.size(); ++i)
    {
        const auto count = audioProcessor.getInstrumentHitCount (i);
        if (count == lastHitCount[(size_t) i])
            continue;

        lastHitCount[(size_t) i] = count;
        if (const int a = instrumentToArticulation[(size_t) i]; a >= 0)
        {
            const float v = (float) audioProcessor.getInstrumentHitVelocity (i) / 127.0f;
            kitView.flashArticulation (a, v);
            articulationPanel.flashArticulation (a, v);
            hit = true;
        }
    }

    if (kitBrowser.isVisible())
        kitBrowser.update();

    // Animations only repaint while something moves
    const bool kitMoving = kitView.tick();
    const bool padsMoving = articulationPanel.tick();
    if (hit || kitMoving) kitView.repaint();
    if (hit || padsMoving) articulationPanel.repaint();

    // Meters
    mixerPanel.pushPeaks (audioProcessor.consumeMasterPeak(), audioProcessor.consumeBusPeak (0),
                          audioProcessor.consumeBusPeak (1), audioProcessor.consumeBusPeak (2));
    masterFxPanel.update (audioProcessor.getMasterCompReductionDb(), audioProcessor.getMasterLimitReductionDb());
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const double dt = lastTick > 0.0 ? juce::jlimit (0.0, 0.25, now - lastTick) : 1.0 / 60.0;
    lastTick = now;
    mixerPanel.tick (dt);

    // Channel meters: every channel feeds the console; the strip shows the selected one
    std::array<float, numChannels> channelPeaks {};
    for (int c = 0; c < numChannels; ++c)
    {
        channelPeaks[(size_t) c] = audioProcessor.consumeChannelPeak (c);
        channelsPanel.pushPeak (c, channelPeaks[(size_t) c]);
    }
    channelsPanel.tick (dt);

    if (const int ch = channelStrip.getChannel(); ch >= 0)
        channelStrip.update (channelPeaks[(size_t) ch], audioProcessor.getChannelGainReductionDb (ch),
                             audioProcessor.getChannelGateGain (ch), dt);
    if (busStrip.isVisible())
        busStrip.update (audioProcessor.getBusGainReductionDb (busStrip.getBus()));

    // Status: repaint header / footer only when something changed
    auto& loader = audioProcessor.getKitLoader();
    const auto newStatus = loader.getStatus();
    auto newText = loader.getStatusText();
    const auto newProgress = loader.getProgress();
    const int newVoices = audioProcessor.getNumActiveVoices();
    const int newStreams = audioProcessor.getNumOpenStreams();
    const auto newUnderruns = audioProcessor.getUnderrunCount();
    const auto warnings = loader.getWarnings();
    const auto newWarning = warnings.isEmpty() ? juce::String()
                                               : juce::String (warnings.size()) + " WARNING(S): " + warnings[0];

    if (newStatus == KitLoader::Status::Idle && audioProcessor.getKitFile() == juce::File())
        newText = "No kit loaded";

    if (newStatus != status || newText != statusText || std::abs (newProgress - progress) > 0.001f || newVoices != voices
        || newStreams != streams || newUnderruns != underruns || newWarning != warningText)
    {
        status = newStatus;
        statusText = newText;
        progress = newProgress;
        voices = newVoices;
        streams = newStreams;
        underruns = newUnderruns;
        warningText = newWarning;

        repaint (headerArea);
        repaint (footerArea.expanded (0, 2));
    }
}

//==============================================================================
void KumDrumsAudioProcessorEditor::chooseKit()
{
    const auto current = audioProcessor.getKitFile();
    const auto start = current.existsAsFile() ? current.getParentDirectory()
                                              : juce::File::getSpecialLocation (juce::File::userHomeDirectory);

    chooser = std::make_unique<juce::FileChooser> ("Load drum kit", start, "*.sfz;*.xml");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();
                              if (file.existsAsFile())
                                  audioProcessor.loadKit (file);
                          });
}

bool KumDrumsAudioProcessorEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() == 1 && (files[0].endsWithIgnoreCase (".sfz") || files[0].endsWithIgnoreCase (".xml"));
}

void KumDrumsAudioProcessorEditor::filesDropped (const juce::StringArray& files, int, int)
{
    dragOver = false;

    if (isInterestedInFileDrag (files))
        audioProcessor.loadKit (juce::File (files[0]));

    repaint();
}

} // namespace kumdrums
