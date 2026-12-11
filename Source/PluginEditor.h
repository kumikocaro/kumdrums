#pragma once

#include "PluginProcessor.h"
#include "GUI/ArticulationPanel.h"
#include "GUI/ChannelStripPanel.h"
#include "GUI/BusStripPanel.h"
#include "GUI/KitBrowser.h"
#include "GUI/BrutalistLookAndFeel.h"
#include "GUI/KitView.h"
#include "GUI/MixerPanel.h"
#include "GUI/ChannelsPanel.h"
#include "GUI/PiecePanel.h"
#include "GUI/MasterFxPanel.h"

namespace kumdrums
{

/**
    KumDrums' main window.

    ┌ KUMDRUMS kit name / status ──── voices streams ram xruns  MIDI MAP [KITS][LOAD] ┐
    │ [KIT] [MIXER]                                                                 │
    │ KIT page                                │ SELECTED PIECE: articulation pads   │
    │   the kit, seen from above              ├─────────────────────────────────────┤
    │   (click to play, flashes on hits)      │ DRUM SOUND: tune, volume, decay     │
    │                                                                               │
    │ MIXER page                                                                    │
    │   12 drum channels (pan, send, M/S, fader)          │ MASTER DIRECT OH ROOM   │
    │   ────────────────────────────────────────────────────────────────────────────│
    │   selected channel: EQ / COMP / SAT      │ master bus: EQ COMP SAT LIMIT VERB  │
    └ warnings ─────────────────────────────────────────── drop .sfz / drumkit.xml ┘
*/
class KumDrumsAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                       public juce::FileDragAndDropTarget,
                                       private juce::Timer
{
public:
    explicit KumDrumsAudioProcessorEditor (KumDrumsAudioProcessor&);
    ~KumDrumsAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override  { dragOver = true;  repaint(); }
    void fileDragExit (const juce::StringArray&) override             { dragOver = false; repaint(); }
    void filesDropped (const juce::StringArray& files, int, int) override;

    /** Pulls kit, hits, meters and status from the processor (the timer calls it). */
    void updateFromProcessor();

    /** Shows the kit library over the kit view. */
    void showBrowser (bool show);

    /** Selects the first piece on this mixer channel (tools / snapshots). */
    void selectPieceOnChannel (int channel);

    /** MIXER page: selects an EQ band of the shown channel, optionally listening to it (tools / snapshots). */
    void selectEqBand (int band, bool listen) { channelStrip.getEqView().selectBandAndListen (band, listen); }

    /** MIXER page: shows the overheads (0) / room (1) bus processing instead of the channel strip. */
    void selectBus (int bus);

    /** KIT page (drums and their sound) or MIXER page (channels, buses, effects). */
    void showMixerPage (bool mixer);
    bool isMixerPageShown() const noexcept { return mixerPage; }

private:
    void timerCallback() override { updateFromProcessor(); }
    void chooseKit();
    void selectPiece (int index);
    void selectChannel (int channel);
    void drawHeader (juce::Graphics&);
    void drawFooter (juce::Graphics&);

    KumDrumsAudioProcessor& audioProcessor;
    BrutalistLookAndFeel lookAndFeel;

    KitView kitView;
    ArticulationPanel articulationPanel;
    ChannelStripPanel channelStrip;
    BusStripPanel busStrip;
    MixerPanel mixerPanel;
    PiecePanel piecePanel;
    ChannelsPanel channelsPanel;
    MasterFxPanel masterFxPanel;
    KitBrowser kitBrowser;
    juce::TextButton kitTab { "Kit" }, mixerTab { "Mixer" };
    bool mixerPage = false;
    int busStripShown = -1;   // bus whose processing replaces the channel strip, -1 = channel strip
    juce::TextButton loadButton { "Load file" };
    juce::TextButton kitsButton { "Kits" };
    juce::ComboBox midiMapBox, mixPresetBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> midiMapAttachment;
    int shownPreset = -1;
    std::unique_ptr<juce::FileChooser> chooser;

    // Kit / hit tracking
    int kitVersion = -1;
    KitInfo kitInfo;
    std::vector<int> instrumentToArticulation;
    std::vector<uint32_t> lastHitCount;
    std::array<uint32_t, 128> ignoredBaseline {};   // counts when the map / kit last changed
    juce::String ignoredText;

    // Status, refreshed by the timer
    juce::String statusText, warningText;
    KitLoader::Status status = KitLoader::Status::Idle;
    float progress = 0.0f;
    int voices = 0, streams = 0;
    uint64_t underruns = 0;
    bool dragOver = false;
    double lastTick = 0.0;

    juce::Rectangle<int> headerArea, footerArea, tabArea, rightColumn, midiMapLabelArea, mixerArea, presetLabelArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KumDrumsAudioProcessorEditor)
};

} // namespace kumdrums
