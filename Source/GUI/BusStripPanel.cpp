#include "BusStripPanel.h"
#include "Engine/BusProcessor.h"

namespace kumdrums
{

namespace
{
    constexpr int numColumns = 6;
}

BusStripPanel::BusStripPanel (juce::AudioProcessorValueTreeState& s)
    : state (s)
{
    struct Def { const char* param; const char* label; int row, column; };
    const Def defs[] = {
        { BusProcessor::hpf, "HPF", 0, 0 }, { BusProcessor::low, "LOW", 0, 1 }, { BusProcessor::high, "HIGH", 0, 2 },
        { BusProcessor::compThreshold, "THR", 1, 0 }, { BusProcessor::compRatio, "RATIO", 1, 1 },
        { BusProcessor::compAttack, "ATK", 1, 2 }, { BusProcessor::compRelease, "REL", 1, 3 },
        { BusProcessor::compMakeup, "GAIN", 1, 4 }, { BusProcessor::compMix, "MIX", 1, 5 },
    };
    static_assert (std::size (defs) == std::tuple_size_v<decltype (knobs)>);

    for (size_t i = 0; i < knobs.size(); ++i)
    {
        auto& k = knobs[i];
        k.param = defs[i].param;
        k.label = defs[i].label;
        k.row = defs[i].row;
        k.column = defs[i].column;
        k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 56, 14);
        k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (k.slider);
    }

    compOn.setClickingTogglesState (true);
    addAndMakeVisible (compOn);
    setBus (1);
}

void BusStripPanel::setBus (int newBus)
{
    if (newBus == bus || (newBus != 0 && newBus != 1))
        return;

    bus = newBus;
    for (auto& k : knobs)
    {
        k.attachment.reset();
        k.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, BusProcessor::id (bus, k.param), k.slider);
    }
    compAttachment.reset();
    compAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, BusProcessor::id (bus, BusProcessor::compOn), compOn);
    repaint();
}

void BusStripPanel::update (float gainReductionDb)
{
    if (std::abs (gainReductionDb - gainReduction) > 0.05f)
    {
        gainReduction = gainReductionDb;
        repaint (grArea);
    }
}

void BusStripPanel::resized()
{
    using namespace theme;

    auto r = getLocalBounds().reduced (grid * 2, grid * 2);
    headerArea = r.removeFromTop (grid * 4);
    noteArea = r.removeFromBottom (grid * 3);

    const int rowH = juce::jmin (r.getHeight() / 2, grid * 18);
    const int sectionW = grid * 7;
    const int knobW = (r.getWidth() - sectionW) / numColumns;

    for (auto& k : knobs)
    {
        juce::Rectangle<int> cell (r.getX() + sectionW + k.column * knobW, r.getY() + k.row * rowH, knobW, rowH);
        k.labelArea = cell.removeFromTop (12);
        const int size = juce::jmin (cell.getWidth() - 4, grid * 9);
        k.slider.setBounds (cell.withSizeKeepingCentre (size, juce::jmin (cell.getHeight(), size + 18)).withY (cell.getY()));
    }

    eqLabel = juce::Rectangle<int> (r.getX(), r.getY() + 12, sectionW - grid, grid * 3);
    compOn.setBounds (r.getX(), r.getY() + rowH + 12, sectionW - grid, grid * 3);
    grArea = compOn.getBounds().translated (0, grid * 4).withHeight (grid * 2 + 4);
}

void BusStripPanel::paint (juce::Graphics& g)
{
    using namespace theme;

    auto h = headerArea;
    g.setColour (inkMuted());
    g.setFont (mono (10.0f));
    g.drawText ("BUS", h.removeFromLeft (grid * 11), juce::Justification::centredLeft, false);
    g.setColour (ink);
    g.setFont (heading (16.0f));
    g.drawText (bus == 0 ? "OVERHEADS" : "ROOM", h, juce::Justification::centredLeft, false);

    g.setColour (ink);
    g.setFont (mono (11.0f, true));
    g.drawText ("EQ", eqLabel, juce::Justification::centredLeft, false);

    g.setFont (mono (9.0f));
    g.setColour (inkMuted());
    for (auto& k : knobs)
        g.drawText (k.label, k.labelArea, juce::Justification::centred, false);

    auto gr = grArea.toFloat();
    g.setColour (inkFaint());
    g.drawRect (gr, line);
    const float amount = juce::jlimit (0.0f, 1.0f, -gainReduction / 24.0f);
    if (amount > 0.0f)
    {
        g.setColour (accent);
        g.fillRect (gr.reduced (2.0f).withWidth ((gr.getWidth() - 4.0f) * amount));
    }
    g.setColour (amount > 0.15f ? background : inkMuted());
    g.setFont (mono (8.0f));
    g.drawText ("GR " + juce::String (gainReduction, 1), grArea.reduced (4, 0), juce::Justification::centredLeft, false);

    g.setColour (inkMuted());
    g.setFont (mono (9.0f));
    g.drawText (bus == 1 ? "CRUSHED ROOM: FAST ATTACK, HIGH RATIO, LOTS OF GAIN, THEN BLEND WITH MIX.  BEFORE THE BUS FADER AND REVERB SEND."
                         : "OVERHEADS: HPF TO KEEP THEM ON THE CYMBALS.  BEFORE THE BUS FADER AND REVERB SEND.",
                noteArea, juce::Justification::centredLeft, true);
}

} // namespace kumdrums
