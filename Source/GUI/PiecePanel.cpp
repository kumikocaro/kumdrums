#include "PiecePanel.h"
#include "PluginProcessor.h"
#include "Core/KitRecipe.h"
#include "Engine/PieceControls.h"

namespace kumdrums
{

namespace
{
    void styleKnob (juce::Slider& s)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 72, 16);
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    }
}

PiecePanel::PiecePanel (KumDrumsAudioProcessor& p)
    : processor (p), state (p.getParameters())
{
    const char* params[] = { PieceControls::tune, PieceControls::volume, PieceControls::decay, PieceControls::boost };
    const char* labels[] = { "TUNE", "VOLUME", "DECAY", "BOOST" };
    const char* hints[]  = { "SEMITONES", "ALL MICS", "NAT = AS RECORDED", "EVEN VELOCITY" };

    for (size_t i = 0; i < knobs.size(); ++i)
    {
        knobs[i].param = params[i];
        knobs[i].label = labels[i];
        knobs[i].hint = hints[i];
        styleKnob (knobs[i].slider);
        addAndMakeVisible (knobs[i].slider);
    }

    const char* layerParams[] = { PieceControls::attack, PieceControls::body, PieceControls::tone };
    for (size_t i = 0; i < layers.size(); ++i)
    {
        layers[i].param = layerParams[i];
        styleKnob (layers[i].slider);
        addChildComponent (layers[i].slider);
    }

    reset.onClick = [this] { resetPiece(); };
    addAndMakeVisible (reset);

    source.setTooltip ("Kit builder: take this piece from another installed kit");
    source.onChange = [this] { sourceChosen(); };
    addAndMakeVisible (source);

    setChannel (SnareChannel, "SNARE");
    refreshSources();
}

void PiecePanel::attach (Knob& k)
{
    const auto id = PieceControls::id (channel, k.param.toRawUTF8());
    k.attachment.reset();

    if (auto* p = state.getParameter (id))
    {
        k.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, id, k.slider);
        k.slider.setDoubleClickReturnValue (true, (double) p->convertFrom0to1 (p->getDefaultValue()));
    }
}

void PiecePanel::setChannel (int newChannel, const juce::String& pieceLabel)
{
    title = pieceLabel;

    if (newChannel == channel || ! juce::isPositiveAndBelow (newChannel, (int) numChannels))
    {
        repaint();
        return;
    }

    channel = newChannel;

    for (auto& k : knobs)
        attach (k);

    const bool reinforced = Reinforcer::isReinforced (channel);
    layers[0].label = juce::String (PieceControls::attackName (channel)).toUpperCase();
    layers[1].label = juce::String (PieceControls::bodyName (channel)).toUpperCase();
    layers[2].label = "TONE";
    layers[0].hint = channel == KickChannel ? "BEATER ATTACK" : "STICK + WIRES";
    layers[1].hint = channel == KickChannel ? "LOW END" : "SHELL";
    layers[2].hint = juce::String (PieceControls::bodyName (channel)).toUpperCase() + " PITCH";

    for (auto& k : layers)
    {
        k.slider.setVisible (reinforced);
        if (reinforced)
            attach (k);
        else
            k.attachment.reset();
    }

    showSourceSelection();
    resized();
    repaint();
}

void PiecePanel::refreshSources()
{
    sourceKits.clear();
    const auto base = processor.getKitFile();

    for (auto& k : KitLibrary::scan())
        if (k.file != base)
            sourceKits.push_back (k);

    showSourceSelection();
}

void PiecePanel::showSourceSelection()
{
    const int slot = getSlotForChannel (channel);
    const auto recipe = processor.getKitRecipe();

    source.clear (juce::dontSendNotification);

    if (slot < 0)
    {
        source.addItem ("BASE KIT  (PERCUSSION ALWAYS COMES FROM IT)", 1);
        source.setSelectedId (1, juce::dontSendNotification);
        source.setEnabled (false);
        return;
    }

    source.setEnabled (recipe.base != juce::File());
    source.addItem ("BASE KIT  /  " + recipe.base.getFileNameWithoutExtension().toUpperCase(), 1);
    source.addSeparator();

    for (size_t i = 0; i < sourceKits.size(); ++i)
    {
        const auto& k = sourceKits[i];
        source.addItem (k.name.toUpperCase() + (k.variant.isNotEmpty() ? "  /  " + k.variant.toUpperCase() : juce::String()),
                        (int) i + 2);
    }

    int selected = 1;
    const auto chosen = recipe.pieces[(size_t) slot];
    for (size_t i = 0; i < sourceKits.size(); ++i)
        if (chosen != juce::File() && sourceKits[i].file == chosen)
            selected = (int) i + 2;

    source.setSelectedId (selected, juce::dontSendNotification);
}

void PiecePanel::sourceChosen()
{
    const int slot = getSlotForChannel (channel);
    const int id = source.getSelectedId();

    if (slot < 0 || id <= 0)
        return;

    const auto file = id >= 2 && id - 2 < (int) sourceKits.size() ? sourceKits[(size_t) (id - 2)].file : juce::File();
    if (file != processor.getKitRecipe().pieces[(size_t) slot])
        processor.setKitPiece (slot, file);
}

void PiecePanel::resetPiece()
{
    auto resetKnob = [this] (Knob& k)
    {
        if (auto* p = state.getParameter (PieceControls::id (channel, k.param.toRawUTF8())))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->getDefaultValue());
            p->endChangeGesture();
        }
    };

    for (auto& k : knobs)
        resetKnob (k);
    if (Reinforcer::isReinforced (channel))
        for (auto& k : layers)
            resetKnob (k);
}

void PiecePanel::layoutKnobs (std::initializer_list<Knob*> row, juce::Rectangle<int> area, int columns)
{
    using namespace theme;

    const int w = area.getWidth() / columns;
    for (auto* k : row)
    {
        auto cell = area.removeFromLeft (w).reduced (grid / 2, 0);
        k->labelArea = cell.removeFromTop (14);
        k->hintArea = cell.removeFromBottom (12);
        const int size = juce::jmin (cell.getWidth(), cell.getHeight() - 18, grid * 12);
        k->slider.setBounds (cell.withSizeKeepingCentre (juce::jmax (size, 40), juce::jmin (cell.getHeight(), size + 20)));
    }
}

void PiecePanel::resized()
{
    using namespace theme;

    auto r = getLocalBounds().reduced (grid * 2, grid * 2);
    headerArea = r.removeFromTop (grid * 4);
    reset.setBounds (headerArea.removeFromRight (grid * 10).withSizeKeepingCentre (grid * 10, grid * 3));
    noteArea = r.removeFromBottom (grid * 3);

    r.removeFromTop (grid);
    auto sourceRow = r.removeFromTop (grid * 4);
    sourceLabelArea = sourceRow.removeFromLeft (grid * 6);
    source.setBounds (sourceRow.withSizeKeepingCentre (sourceRow.getWidth(), grid * 3 + 4));
    r.removeFromTop (grid);

    auto top = r.removeFromTop (r.getHeight() / 2);
    layoutKnobs ({ &knobs[0], &knobs[1], &knobs[2], &knobs[3] }, top, 4);

    layerTitleArea = r.removeFromTop (grid * 3);
    layoutKnobs ({ &layers[0], &layers[1], &layers[2] }, r, 4);
}

void PiecePanel::paint (juce::Graphics& g)
{
    using namespace theme;

    auto h = headerArea;
    g.setColour (inkMuted());
    g.setFont (mono (10.0f));
    g.drawText ("DRUM SOUND", h.removeFromLeft (grid * 11), juce::Justification::centredLeft, false);
    g.setColour (ink);
    g.setFont (heading (16.0f));
    g.drawText (title.isNotEmpty() ? title : juce::String (getChannelName (channel)).toUpperCase(), h,
                juce::Justification::centredLeft, false);

    g.setColour (inkMuted());
    g.setFont (mono (10.0f, true));
    g.drawText ("FROM", sourceLabelArea, juce::Justification::centredLeft, false);

    auto drawKnobLabels = [&] (const Knob& k)
    {
        g.setColour (ink);
        g.setFont (mono (11.0f, true));
        g.drawText (k.label, k.labelArea, juce::Justification::centred, false);
        g.setColour (inkMuted());
        g.setFont (mono (8.0f));
        g.drawText (k.hint, k.hintArea, juce::Justification::centred, false);
    };

    for (auto& k : knobs)
        drawKnobLabels (k);

    g.setColour (inkFaint());
    g.fillRect (layerTitleArea.getX(), layerTitleArea.getY(), layerTitleArea.getWidth(), 1);
    g.setColour (inkMuted());
    g.setFont (mono (10.0f));

    if (Reinforcer::isReinforced (channel))
    {
        g.drawText ("SYNTH LAYER  /  UNDER THE SAMPLE, THROUGH THE CHANNEL STRIP", layerTitleArea, juce::Justification::centredLeft, true);
        for (auto& k : layers)
            drawKnobLabels (k);
    }
    else
    {
        g.drawText ("SYNTH LAYER  /  KICK AND SNARE ONLY", layerTitleArea, juce::Justification::centredLeft, true);
    }

    g.setColour (inkMuted());
    g.setFont (mono (9.0f));
    const int slot = getSlotForChannel (channel);
    const auto note = slot == TomsSlot    ? juce::String ("FROM: ALL TOMS MOVE TOGETHER.  ")
                    : slot == CymbalsSlot ? juce::String ("FROM: ALL CRASHES / CHINAS / SPLASHES MOVE TOGETHER.  ")
                                          : juce::String();
    g.drawText (note + "CHANGES APPLY TO THE NEXT HITS.  DOUBLE-CLICK A KNOB TO RESET IT.",
                noteArea, juce::Justification::centredLeft, true);
}

} // namespace kumdrums
