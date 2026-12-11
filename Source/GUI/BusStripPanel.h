#pragma once

#include "Theme.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace kumdrums
{

/**
    Processing of the overheads or room bus (MIXER page, shown when the bus
    name is clicked), before its fader:

      EQ    HPF  LOW  HIGH
      COMP  THR  RATIO  ATK  REL  GAIN  MIX      [GR]
*/
class BusStripPanel final : public juce::Component
{
public:
    explicit BusStripPanel (juce::AudioProcessorValueTreeState& state);

    /** 0 = overheads, 1 = room. */
    void setBus (int bus);
    int getBus() const noexcept { return bus; }

    void update (float gainReductionDb);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        const char* param = nullptr;
        const char* label = nullptr;
        int row = 0, column = 0;
        juce::Slider slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
        juce::Rectangle<int> labelArea;
    };

    juce::AudioProcessorValueTreeState& state;
    int bus = -1;
    std::array<Knob, 9> knobs;
    juce::TextButton compOn { "COMP" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> compAttachment;
    float gainReduction = 0.0f;
    juce::Rectangle<int> headerArea, eqLabel, grArea, noteArea;
};

} // namespace kumdrums
