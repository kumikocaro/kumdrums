#include "MasterFxPanel.h"
#include "Engine/MasterBus.h"
#include "Engine/ChannelMixer.h"

namespace kumdrums
{

namespace
{
    constexpr int numColumns = 8;

    struct KnobDef { const char* param; const char* label; int row, column; };

    const KnobDef knobDefs[] = {
        { MasterParamIds::low,           "LOW",   0, 0 },
        { MasterParamIds::midFreq,       "MID F", 0, 1 },
        { MasterParamIds::mid,           "MID",   0, 2 },
        { MasterParamIds::high,          "HIGH",  0, 3 },
        { MasterParamIds::limitCeiling,  "CEIL",  0, 7 },
        { MasterParamIds::compThreshold, "THR",   1, 0 },
        { MasterParamIds::compRatio,     "RATIO", 1, 1 },
        { MasterParamIds::compAttack,    "ATK",   1, 2 },
        { MasterParamIds::compRelease,   "REL",   1, 3 },
        { MasterParamIds::compMakeup,    "GAIN",  1, 4 },
        { MasterParamIds::compMix,       "MIX",   1, 5 },
        { MasterParamIds::satDrive,      "DRIVE", 2, 0 },
        { MasterParamIds::satMix,        "MIX",   2, 1 },
        { ReverbParamIds::size,          "SIZE",  2, 3 },
        { ReverbParamIds::damping,       "DAMP",  2, 4 },
        { ReverbParamIds::width,         "WIDTH", 2, 5 },
        { ReverbParamIds::sendOh,        "OH",    2, 6 },
        { ReverbParamIds::sendRoom,      "ROOM",  2, 7 },
    };
}

MasterFxPanel::MasterFxPanel (juce::AudioProcessorValueTreeState& state)
{
    static_assert (std::size (knobDefs) == std::tuple_size_v<decltype (knobs)>);

    for (size_t i = 0; i < knobs.size(); ++i)
    {
        auto& k = knobs[i];
        k.param = knobDefs[i].param;
        k.label = knobDefs[i].label;
        k.row = knobDefs[i].row;
        k.column = knobDefs[i].column;
        k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 52, 14);
        k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (k.slider);
        k.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, k.param, k.slider);
    }

    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;
    for (auto* b : { &compOn, &satOn, &limitOn })
    {
        b->setClickingTogglesState (true);
        addAndMakeVisible (*b);
    }
    compAttachment  = std::make_unique<BA> (state, MasterParamIds::compOn, compOn);
    satAttachment   = std::make_unique<BA> (state, MasterParamIds::satOn, satOn);
    limitAttachment = std::make_unique<BA> (state, MasterParamIds::limitOn, limitOn);
}

void MasterFxPanel::update (float compReductionDb, float limitReductionDb)
{
    if (std::abs (compReductionDb - compReduction) > 0.05f || std::abs (limitReductionDb - limitReduction) > 0.05f)
    {
        compReduction = compReductionDb;
        limitReduction = limitReductionDb;
        repaint (compGrArea);
        repaint (limitGrArea);
    }
}

void MasterFxPanel::resized()
{
    using namespace theme;

    auto r = getLocalBounds().reduced (grid * 2, grid * 2);
    titleArea = r.removeFromTop (grid * 3);

    const int rowH = r.getHeight() / 3;
    const int sectionW = grid * 7;
    const int knobW = (r.getWidth() - sectionW) / numColumns;

    auto cellFor = [&] (int row, int column)
    {
        return juce::Rectangle<int> (r.getX() + sectionW + column * knobW, r.getY() + row * rowH, knobW, rowH);
    };

    for (auto& k : knobs)
    {
        auto cell = cellFor (k.row, k.column);
        k.labelArea = cell.removeFromTop (12);
        k.slider.setBounds (cell.reduced (2, 0));
    }

    auto section = [&] (int row) { return juce::Rectangle<int> (r.getX(), r.getY() + row * rowH, sectionW - grid, rowH); };
    eqLabel = section (0).withTrimmedTop (12).withHeight (grid * 3);
    compOn.setBounds (section (1).withTrimmedTop (12).withHeight (grid * 3));
    compGrArea = compOn.getBounds().translated (0, grid * 4);
    satOn.setBounds (section (2).withTrimmedTop (12).withHeight (grid * 3));

    // LIMIT switch in the empty columns of the EQ row, its meter under it
    auto lim = cellFor (0, 5).getUnion (cellFor (0, 6)).withTrimmedTop (12).reduced (grid, 0);
    limitOn.setBounds (lim.withHeight (grid * 3));
    limitGrArea = limitOn.getBounds().translated (0, grid * 4);

    verbLabel = cellFor (2, 2).withTrimmedTop (12).withHeight (grid * 3);
}

void MasterFxPanel::paint (juce::Graphics& g)
{
    using namespace theme;

    g.setColour (inkMuted());
    g.setFont (mono (10.0f));
    g.drawText ("MASTER BUS  /  MAIN OUTPUT  +  SHARED REVERB", titleArea, juce::Justification::centredLeft, false);

    g.setColour (ink);
    g.setFont (mono (11.0f, true));
    g.drawText ("EQ", eqLabel, juce::Justification::centredLeft, false);
    g.drawText ("VERB", verbLabel, juce::Justification::centred, false);

    g.setFont (mono (9.0f));
    for (auto& k : knobs)
    {
        g.setColour (inkMuted());
        g.drawText (k.label, k.labelArea, juce::Justification::centred, false);
    }

    auto drawGr = [&] (juce::Rectangle<int> area, float db, const char* label)
    {
        auto b = area.toFloat();
        g.setColour (inkFaint());
        g.drawRect (b, line);
        const float amount = juce::jlimit (0.0f, 1.0f, -db / 18.0f);
        if (amount > 0.0f)
        {
            g.setColour (accent);
            g.fillRect (b.reduced (2.0f).withWidth ((b.getWidth() - 4.0f) * amount));
        }
        g.setColour (amount > 0.15f ? background : inkMuted());
        g.setFont (mono (8.0f));
        g.drawText (juce::String (label) + " " + juce::String (db, 1), area.reduced (4, 0), juce::Justification::centredLeft, false);
    };

    drawGr (compGrArea, compReduction, "GR");
    drawGr (limitGrArea, limitReduction, "LIM");
}

} // namespace kumdrums
