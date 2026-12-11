#pragma once

#include "Theme.h"
#include "Core/Channels.h"
#include "Library/KitLibrary.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace kumdrums
{

class KumDrumsAudioProcessor;

/**
    Sound of the selected drum, on the KIT page (the mixing is on the MIXER page):

      DRUM SOUND   SNARE                                  [RESET]
      FROM  [ BASE KIT  /  DRSKIT FULL                v ]
        TUNE      VOLUME      DECAY      BOOST
      SYNTH LAYER (kick / snare only)
        CLICK     SUB         TONE           (snare: CRACK  BODY  TONE)

    FROM is the kit builder: the piece (or the toms / cymbals set) can come
    from any installed kit. BOOST levels the velocity (every hit moves toward
    127, like "boosted" metal kits). The synth layers sit under the sample.
*/
class PiecePanel final : public juce::Component
{
public:
    explicit PiecePanel (KumDrumsAudioProcessor& processor);

    void setChannel (int channel, const juce::String& pieceLabel);
    int getChannel() const noexcept { return channel; }

    /** Rescans the library and shows the current kit builder choice (after a kit change). */
    void refreshSources();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        juce::String param;
        juce::String label;
        juce::String hint;
        juce::Slider slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
        juce::Rectangle<int> labelArea, hintArea;
    };

    void resetPiece();
    void attach (Knob& k);
    void layoutKnobs (std::initializer_list<Knob*> row, juce::Rectangle<int> area, int columns);
    void showSourceSelection();
    void sourceChosen();

    KumDrumsAudioProcessor& processor;
    juce::AudioProcessorValueTreeState& state;
    int channel = -1;
    juce::String title;

    std::array<Knob, 4> knobs;    // tune, volume, decay, boost
    std::array<Knob, 3> layers;   // attack, body, tone (kick / snare)
    juce::TextButton reset { "Reset" };

    juce::ComboBox source;
    std::vector<LibraryKit> sourceKits;   // combo id = index + 2 (1 = base kit)

    juce::Rectangle<int> headerArea, sourceLabelArea, layerTitleArea, noteArea;
};

} // namespace kumdrums
