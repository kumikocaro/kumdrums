#pragma once

#include "MixerPanel.h"
#include "Core/Channels.h"

namespace kumdrums
{

/**
    The twelve piece channels side by side, like a console (MIXER page):
    name (click to edit its EQ / comp / sat below), pan, reverb send,
    mute / solo, fader and meter. Channels the loaded kit doesn't use are dimmed.
*/
class ChannelsPanel final : public juce::Component
{
public:
    explicit ChannelsPanel (juce::AudioProcessorValueTreeState& state);

    std::function<void (int channel)> onSelect;

    void setSelected (int channel);
    void setUsedChannels (const std::array<bool, numChannels>& used);

    void pushPeak (int channel, float linear);
    void tick (double seconds);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Column
    {
        juce::TextButton name;
        juce::Slider pan, send, fader;
        juce::TextButton mute { "M" }, solo { "S" };
        BusMeter meter;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> panAttachment, sendAttachment, faderAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> muteAttachment, soloAttachment;
        juce::Rectangle<int> panLabel, sendLabel, area;
        bool used = true;
    };

    std::array<Column, numChannels> columns;
    int selected = -1;
    juce::Rectangle<int> titleArea;
};

} // namespace kumdrums
