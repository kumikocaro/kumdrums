#pragma once

#include "MixerPanel.h"
#include "EqView.h"
#include "Core/Channels.h"

#include <functional>

namespace kumdrums
{

/**
    Everything of the selected drum channel (close mic), MIXER page:

      CHANNEL 1  KICK                                                   [M][S]
      +-- EQ (8 bands, analyser, listen) --+  +- GATE ---+ +- TRANSIENT -+  | fader
      |                                    |  +- COMPRESSOR -----------+   | meter
      +------------------------------------+  +- SATURATION -+ +- OUTPUT -+  |

    One box per processor, in signal order: gate, EQ, transient, compressor,
    saturation; each box has its own ON switch. Knobs are re-attached to the
    channel's parameters when the selection changes.
*/
class ChannelStripPanel final : public juce::Component
{
public:
    using EqProvider = std::function<ParametricEq* (int channel)>;

    ChannelStripPanel (juce::AudioProcessorValueTreeState& state, EqProvider eqFor);

    void setChannel (int channel, const juce::String& pieceLabel);
    int getChannel() const noexcept { return channel; }

    /** Meter, gain reduction and gate state, at the GUI frame rate. */
    void update (float peak, float gainReductionDb, float gateGain, double seconds);

    EqView& getEqView() noexcept { return eqView; }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        const char* param = nullptr;
        const char* label = nullptr;
        juce::Slider slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
        juce::Rectangle<int> labelArea;
    };

    /** A framed processor box: title, optional ON switch, a row of knobs. */
    struct Module
    {
        juce::String title;
        juce::TextButton* toggle = nullptr;
        std::vector<int> knobs;   // indices into `knobs`
        juce::Rectangle<int> bounds, titleArea, meterArea;
    };

    void layoutModule (Module& m, juce::Rectangle<int> area);

    juce::AudioProcessorValueTreeState& state;
    EqProvider eqProvider;
    int channel = -1;
    juce::String title;

    EqView eqView;
    std::array<Knob, 13> knobs;
    juce::Slider level;
    juce::TextButton gateOn { "ON" }, compOn { "ON" }, satOn { "ON" }, mute { "M" }, solo { "S" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> levelAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> compAttachment, satAttachment, gateAttachment, muteAttachment, soloAttachment;
    BusMeter meter;
    float gainReduction = 0.0f, gateGain = 1.0f;

    std::array<Module, 5> modules;   // gate, transient, compressor, saturation, output
    juce::Rectangle<int> headerArea, eqTitleArea;
};

} // namespace kumdrums
