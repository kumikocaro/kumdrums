#include "ChannelsPanel.h"
#include "Engine/ChannelMixer.h"

namespace kumdrums
{

ChannelsPanel::ChannelsPanel (juce::AudioProcessorValueTreeState& state)
{
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;

    for (int c = 0; c < numChannels; ++c)
    {
        auto& col = columns[(size_t) c];
        auto id = [c] (const char* p) { return ChannelParamIds::id (c, p); };

        col.name.setButtonText (juce::String (getChannelName (c)).toUpperCase());
        col.name.setClickingTogglesState (false);
        col.name.onClick = [this, c]
        {
            setSelected (c);
            if (onSelect)
                onSelect (c);
        };

        for (auto* knob : { &col.pan, &col.send })
        {
            knob->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            knob->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            knob->setPopupDisplayEnabled (true, true, nullptr);
        }

        col.fader.setSliderStyle (juce::Slider::LinearVertical);
        col.fader.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 48, 16);

        col.panAttachment   = std::make_unique<SA> (state, id (ChannelParamIds::pan), col.pan);
        col.sendAttachment  = std::make_unique<SA> (state, id (ChannelParamIds::send), col.send);
        col.faderAttachment = std::make_unique<SA> (state, id (ChannelParamIds::level), col.fader);

        for (auto* b : { &col.mute, &col.solo })
            b->setClickingTogglesState (true);
        col.muteAttachment = std::make_unique<BA> (state, id (ChannelParamIds::mute), col.mute);
        col.soloAttachment = std::make_unique<BA> (state, id (ChannelParamIds::solo), col.solo);

        for (juce::Component* comp : std::initializer_list<juce::Component*> { &col.name, &col.pan, &col.send, &col.fader,
                                                                              &col.mute, &col.solo, &col.meter })
            addAndMakeVisible (comp);
    }

    setSelected (SnareChannel);
}

void ChannelsPanel::setSelected (int channel)
{
    selected = channel;
    for (int c = 0; c < numChannels; ++c)
        columns[(size_t) c].name.setToggleState (c == channel, juce::dontSendNotification);
    repaint();
}

void ChannelsPanel::setUsedChannels (const std::array<bool, numChannels>& used)
{
    for (int c = 0; c < numChannels; ++c)
    {
        auto& col = columns[(size_t) c];
        col.used = used[(size_t) c];
        for (juce::Component* comp : std::initializer_list<juce::Component*> { &col.pan, &col.send, &col.fader,
                                                                              &col.mute, &col.solo, &col.meter, &col.name })
            comp->setAlpha (col.used ? 1.0f : 0.35f);
    }
    repaint();
}

void ChannelsPanel::pushPeak (int channel, float linear)
{
    if (juce::isPositiveAndBelow (channel, (int) numChannels))
        columns[(size_t) channel].meter.pushPeak (linear);
}

void ChannelsPanel::tick (double seconds)
{
    for (auto& col : columns)
        if (col.meter.tick (seconds))
            col.meter.repaint();
}

void ChannelsPanel::resized()
{
    using namespace theme;

    auto r = getLocalBounds().reduced (grid * 2, grid * 2);
    titleArea = r.removeFromTop (grid * 3);

    const int w = r.getWidth() / (int) numChannels;

    for (auto& col : columns)
    {
        auto c = r.removeFromLeft (w).reduced (grid / 2, 0);
        col.area = c;
        col.name.setBounds (c.removeFromTop (grid * 3));
        c.removeFromTop (grid / 2);

        auto knobsRow = c.removeFromTop (grid * 6);
        auto left = knobsRow.removeFromLeft (knobsRow.getWidth() / 2);
        col.panLabel = left.removeFromBottom (10);
        col.pan.setBounds (left);
        col.sendLabel = knobsRow.removeFromBottom (10);
        col.send.setBounds (knobsRow);
        c.removeFromTop (grid / 2);

        auto ms = c.removeFromTop (grid * 3);
        col.mute.setBounds (ms.removeFromLeft (ms.getWidth() / 2).reduced (1, 0));
        col.solo.setBounds (ms.reduced (1, 0));
        c.removeFromTop (grid);

        col.meter.setBounds (c.removeFromRight (grid).withTrimmedBottom (20));
        col.fader.setBounds (c);
    }
}

void ChannelsPanel::paint (juce::Graphics& g)
{
    using namespace theme;

    g.setColour (inkMuted());
    g.setFont (mono (10.0f));
    g.drawText ("DRUM CHANNELS  /  CLOSE MICS  /  CLICK A NAME TO EDIT ITS EQ, COMP AND SAT",
                titleArea, juce::Justification::centredLeft, false);

    g.setFont (mono (8.0f));
    for (auto& col : columns)
    {
        g.setColour (inkMuted().withMultipliedAlpha (col.used ? 1.0f : 0.35f));
        g.drawText ("PAN", col.panLabel, juce::Justification::centred, false);
        g.drawText ("VERB", col.sendLabel, juce::Justification::centred, false);
    }

    // Separators between columns
    g.setColour (inkFaint());
    for (size_t i = 1; i < columns.size(); ++i)
        g.fillRect (columns[i].area.getX() - grid / 2, columns[i].area.getY(), 1, columns[i].area.getHeight());
}

} // namespace kumdrums
