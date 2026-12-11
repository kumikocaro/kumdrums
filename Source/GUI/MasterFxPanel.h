#pragma once

#include "Theme.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace kumdrums
{

/**
    Effects of the general mix (MIXER page, next to the bus faders):

      EQ     LOW  MID F  MID  HIGH        [LIMIT]  CEIL
      COMP   THR  RATIO  ATK  REL  GAIN  MIX
      SAT    DRIVE  MIX   VERB  SIZE  DAMP  WIDTH  OH  ROOM

    The reverb is the shared one: every drum channel sends to it (VERB on the
    channels) and so can the overheads and room buses (OH / ROOM here).
*/
class MasterFxPanel final : public juce::Component
{
public:
    explicit MasterFxPanel (juce::AudioProcessorValueTreeState& state);

    /** Gain reduction of the bus compressor and the limiter (dB, <= 0), at the GUI frame rate. */
    void update (float compReductionDb, float limitReductionDb);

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

    std::array<Knob, 18> knobs;
    juce::TextButton compOn { "COMP" }, satOn { "SAT" }, limitOn { "LIMIT" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> compAttachment, satAttachment, limitAttachment;
    float compReduction = 0.0f, limitReduction = 0.0f;
    juce::Rectangle<int> titleArea, eqLabel, verbLabel, compGrArea, limitGrArea;
};

} // namespace kumdrums
