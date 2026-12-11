#include "ArticulationPanel.h"

namespace kumdrums
{

ArticulationPanel::ArticulationPanel()
{
    velocity.setSliderStyle (juce::Slider::LinearHorizontal);
    velocity.setRange (1.0, 127.0, 1.0);
    velocity.setValue (100.0, juce::dontSendNotification);
    velocity.setTextBoxStyle (juce::Slider::TextBoxRight, false, 40, 20);
    addAndMakeVisible (velocity);
}

void ArticulationPanel::setPiece (const KitInfo& kit, const DrumPiece* piece, int preset)
{
    pads.clear();
    hovered = -1;
    title = piece != nullptr ? piece->label : juce::String();

    if (piece != nullptr)
    {
        for (auto index : piece->articulations)
        {
            Pad pad;
            pad.articulation = index;
            pad.info = kit.articulations[(size_t) index];
            pad.label = getArticulationLabel (*piece, pad.info);
            pad.isMain = index == piece->primary;
            pad.notes = kit.notesFor (pad.info.instrument, preset);
            pads.push_back (std::move (pad));
        }

        // Main articulation first, then by note
        std::stable_sort (pads.begin(), pads.end(), [] (const Pad& a, const Pad& b)
        {
            if (a.isMain != b.isMain) return a.isMain;
            const int na = a.notes.empty() ? 128 : a.notes.front();
            const int nb = b.notes.empty() ? 128 : b.notes.front();
            return na < nb;
        });
    }

    resized();
    repaint();
}

void ArticulationPanel::flashArticulation (int articulationIndex, float velocity01)
{
    for (auto& p : pads)
        if (p.articulation == articulationIndex)
            p.flash = juce::jmax (p.flash, 0.35f + 0.65f * velocity01);
}

bool ArticulationPanel::tick()
{
    bool animating = false;
    for (auto& p : pads)
    {
        if (p.flash > 0.01f) { p.flash *= 0.84f; animating = true; }
        else                  p.flash = 0.0f;
    }
    return animating;
}

void ArticulationPanel::resized()
{
    using namespace theme;

    auto r = getLocalBounds().reduced (grid * 2, grid * 2);
    headerArea = r.removeFromTop (grid * 5);

    auto velRow = r.removeFromTop (grid * 3);
    velocityLabelArea = velRow.removeFromLeft (grid * 5);
    velocity.setBounds (velRow);
    r.removeFromTop (grid * 2);

    const int columns = pads.size() > 4 ? 3 : 2;
    const int rows = juce::jmax (1, ((int) pads.size() + columns - 1) / columns);
    const int gap = grid;
    const int padHeight = juce::jlimit (grid * 5, grid * 8, (r.getHeight() - (rows - 1) * gap) / rows);
    const int padWidth = (r.getWidth() - gap) / columns;

    for (size_t i = 0; i < pads.size(); ++i)
    {
        const int col = (int) i % columns, row = (int) i / columns;
        pads[i].bounds = { r.getX() + col * (padWidth + gap), r.getY() + row * (padHeight + gap), padWidth, padHeight };
    }
}

void ArticulationPanel::paint (juce::Graphics& g)
{
    using namespace theme;

    // Header
    auto h = headerArea;
    g.setColour (inkMuted());
    g.setFont (mono (10.0f));
    g.drawText ("SELECTED PIECE", h.removeFromTop (14), juce::Justification::centredLeft, false);

    g.setColour (ink);
    g.setFont (display (28.0f));
    g.drawText (title.isNotEmpty() ? title : juce::String ("-"), h, juce::Justification::centredLeft, false);

    if (! pads.empty())
    {
        g.setColour (inkMuted());
        g.setFont (mono (10.0f));
        g.drawText (juce::String ((int) pads.size()) + (pads.size() == 1 ? " ARTICULATION" : " ARTICULATIONS"),
                    h, juce::Justification::centredRight, false);
    }

    g.setColour (inkMuted());
    g.setFont (mono (10.0f));
    g.drawText ("VEL", velocityLabelArea, juce::Justification::centredLeft, false);

    // Pads
    for (int i = 0; i < (int) pads.size(); ++i)
    {
        const auto& p = pads[(size_t) i];
        auto b = p.bounds.toFloat();

        g.setColour (background);
        g.fillRect (b);
        if (p.flash > 0.0f)
        {
            g.setColour (accent.withAlpha (p.flash));
            g.fillRect (b);
        }

        g.setColour (i == hovered ? accent : (p.isMain ? ink : ink.withAlpha (0.45f)));
        g.drawRect (b, p.isMain || i == hovered ? lineHeavy : line);

        auto inner = p.bounds.reduced (grid, grid / 2);
        const int lineH = juce::jmin (14, inner.getHeight() / 3);
        auto lines = inner.withSizeKeepingCentre (inner.getWidth(), lineH * 3 + 2);

        const bool flashed = p.flash > 0.45f;
        g.setColour (flashed ? background : ink);
        g.setFont (mono (12.0f, true));
        g.drawText (p.label, lines.removeFromTop (lineH + 2), juce::Justification::centredLeft, true);

        g.setColour (flashed ? background : inkMuted());
        g.setFont (mono (9.0f));
        juce::String noteText ("NO NOTE IN THIS MAP");
        if (! p.notes.empty())
        {
            noteText = "NOTE " + juce::String (p.notes.front()) + "  " + getMidiNoteName (p.notes.front());
            if (p.notes.size() > 1)
                noteText << "  +" << (int) p.notes.size() - 1;
        }
        g.drawText (noteText, lines.removeFromTop (lineH), juce::Justification::centredLeft, true);
        g.drawText (juce::String (p.info.numLayers) + (p.info.numLayers == 1 ? " LAYER / " : " LAYERS / ")
                        + juce::String (p.info.numVariants) + " HITS",
                    lines.removeFromTop (lineH), juce::Justification::centredLeft, true);

        // Corner markers: MAIN (accent square), choke group (ochre)
        if (p.isMain)
        {
            g.setColour (accent);
            g.fillRect (b.getRight() - 8.0f, b.getY(), 8.0f, 8.0f);
        }

        if (p.info.chokeGroup != 0)
        {
            g.setColour (ochre);
            g.setFont (mono (9.0f, true));
            g.drawText ("CHOKE " + juce::String (p.info.chokeGroup), p.bounds.reduced (grid, grid / 2),
                        juce::Justification::topRight, false);
        }
    }

    if (pads.empty())
    {
        g.setColour (inkMuted());
        g.setFont (mono (11.0f));
        g.drawText ("CLICK A PIECE OF THE KIT", getLocalBounds(), juce::Justification::centred, false);
    }
}

int ArticulationPanel::padAt (juce::Point<int> pos) const
{
    for (int i = 0; i < (int) pads.size(); ++i)
        if (pads[(size_t) i].bounds.contains (pos))
            return i;
    return -1;
}

void ArticulationPanel::mouseDown (const juce::MouseEvent& e)
{
    const int i = padAt (e.getPosition());
    if (i >= 0 && onTrigger)
        onTrigger (pads[(size_t) i].info.instrument, (int) velocity.getValue());
}

void ArticulationPanel::mouseMove (const juce::MouseEvent& e)
{
    const int i = padAt (e.getPosition());
    if (i != hovered)
    {
        hovered = i;
        setMouseCursor (i >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void ArticulationPanel::mouseExit (const juce::MouseEvent&)
{
    hovered = -1;
    repaint();
}

} // namespace kumdrums
