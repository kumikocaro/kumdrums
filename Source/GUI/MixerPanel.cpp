#include "MixerPanel.h"
#include "PluginProcessor.h"
#include "Engine/ChannelMixer.h"

namespace kumdrums
{

//==============================================================================
void BusMeter::pushPeak (float linear)
{
    const float db = juce::Decibels::gainToDecibels (linear, -100.0f);

    if (db > levelDb)
        levelDb = db;

    if (db >= holdDb)
    {
        holdDb = db;
        holdAge = 0.0;
    }

    if (db >= 0.0f)
        clipped = true;
}

bool BusMeter::tick (double seconds)
{
    const float before = levelDb;
    levelDb = juce::jmax (-100.0f, levelDb - (float) (30.0 * seconds));   // 30 dB/s fall

    holdAge += seconds;
    if (holdAge > 1.0)
        holdDb = juce::jmax (-100.0f, holdDb - (float) (40.0 * seconds));

    return levelDb > -100.0f || before > -100.0f || holdDb > -100.0f;
}

void BusMeter::paint (juce::Graphics& g)
{
    using namespace theme;

    auto b = getLocalBounds().toFloat();
    g.setColour (inkFaint());
    g.drawRect (b, line);

    auto inner = b.reduced (3.0f);
    const float h = inner.getHeight();
    const float level = toProportion (levelDb) * h;
    const float yWarn = inner.getBottom() - toProportion (-6.0f) * h;
    const float yZero = inner.getBottom() - toProportion (0.0f) * h;

    // Fill: ink up to -6 dB, ochre to 0 dB, red above
    auto fill = inner.withTop (inner.getBottom() - level);
    g.setColour (ink);
    g.fillRect (fill.withTop (juce::jmax (fill.getY(), yWarn)));
    if (fill.getY() < yWarn)
    {
        g.setColour (ochre);
        g.fillRect (fill.withTop (juce::jmax (fill.getY(), yZero)).withBottom (yWarn));
    }
    if (fill.getY() < yZero)
    {
        g.setColour (accentDeep);
        g.fillRect (fill.withBottom (yZero));
    }

    // Scale ticks every 12 dB
    g.setColour (background);
    for (float db = -48.0f; db <= 0.0f; db += 12.0f)
        g.fillRect (inner.getX(), inner.getBottom() - toProportion (db) * h, inner.getWidth(), 1.0f);

    // Peak hold
    if (holdDb > -60.0f)
    {
        g.setColour (holdDb >= 0.0f ? accentDeep : accent);
        g.fillRect (inner.getX(), inner.getBottom() - toProportion (holdDb) * h - 1.0f, inner.getWidth(), 2.0f);
    }

    if (clipped)
    {
        g.setColour (accentDeep);
        g.fillRect (b.withHeight (4.0f));
    }
}

//==============================================================================
MixerPanel::MixerPanel (juce::AudioProcessorValueTreeState& parameters)
{
    const char* ids[]   = { ParamID::master, ParamID::direct, ParamID::overheads, ParamID::room, ReverbParamIds::level };
    const char* names[] = { "MASTER", "DIRECT", "OH", "ROOM", "VERB" };

    for (size_t i = 0; i < strips.size(); ++i)
    {
        auto& s = strips[i];
        s.name = names[i];
        s.fader.setSliderStyle (juce::Slider::LinearVertical);
        s.fader.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 60, 18);
        addAndMakeVisible (s.fader);
        addAndMakeVisible (s.meter);
        s.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (parameters, ids[i], s.fader);
    }

    mixToMainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (parameters, ParamID::mixToMain, mixToMain);
    addAndMakeVisible (mixToMain);

    for (int k = 0; k < 3; ++k)
    {
        auto& b = busButtons[(size_t) k];
        b.setButtonText (k == 0 ? "OH" : (k == 1 ? "ROOM" : "MASTER"));
        b.setTooltip (k == 2 ? juce::String ("Edit the master bus: EQ, compressor, saturation, limiter, reverb")
                             : "Edit the " + juce::String (k == 0 ? "overheads" : "room") + " bus processing (EQ, compressor)");
        b.onClick = [this, k] { if (onBusSelected) onBusSelected (k); };
        addAndMakeVisible (b);
    }
}

void MixerPanel::setSelectedBus (int bus)
{
    for (int k = 0; k < 3; ++k)
        busButtons[(size_t) k].setToggleState (k == bus, juce::dontSendNotification);
}

void MixerPanel::pushPeaks (float master, float direct, float overheads, float room)
{
    strips[0].meter.pushPeak (master);
    strips[1].meter.pushPeak (direct);
    strips[2].meter.pushPeak (overheads);
    strips[3].meter.pushPeak (room);
}

bool MixerPanel::tick (double seconds)
{
    bool any = false;
    for (auto& s : strips)
        if (s.meter.tick (seconds))
        {
            s.meter.repaint();
            any = true;
        }
    return any;
}

void MixerPanel::resized()
{
    using namespace theme;

    auto r = getLocalBounds().reduced (grid * 2, grid * 2);
    titleArea = r.removeFromTop (grid * 3);

    auto bottom = r.removeFromBottom (grid * 5);
    mixToMain.setBounds (bottom.removeFromLeft (grid * 20).withSizeKeepingCentre (grid * 20, grid * 3));
    r.removeFromBottom (grid);

    const int column = r.getWidth() / (int) strips.size();

    for (size_t i = 0; i < strips.size(); ++i)
    {
        auto& s = strips[i];
        auto c = r.removeFromLeft (column).reduced (grid / 2, 0);
        s.nameArea = c.removeFromTop (grid * 3);
        if (i == 0 || i == 2 || i == 3)
            busButtons[i == 0 ? 2 : i - 2].setBounds (s.nameArea.withWidth (juce::jmin (s.nameArea.getWidth(), grid * (i == 0 ? 10 : 8))));
        c.removeFromTop (grid / 2);
        s.meter.setBounds (c.removeFromRight (grid + 2).withTrimmedBottom (18 + 4));
        s.meter.setVisible (&s != &strips.back());   // no meter on the reverb return
        c.removeFromRight (grid / 2);
        s.fader.setBounds (c);
    }
}

void MixerPanel::paint (juce::Graphics& g)
{
    using namespace theme;

    g.setColour (inkMuted());
    g.setFont (mono (10.0f));
    g.drawText ("BUSES  /  CLICK MASTER, OH OR ROOM TO EDIT THEM", titleArea, juce::Justification::centredLeft, false);

    for (size_t i = 0; i < strips.size(); ++i)
    {
        if (i == 0 || i == 2 || i == 3)
            continue;   // buttons
        g.setColour (ink);
        g.setFont (mono (11.0f, true));
        g.drawText (strips[i].name, strips[i].nameArea, juce::Justification::centredLeft, false);
    }

}

} // namespace kumdrums
