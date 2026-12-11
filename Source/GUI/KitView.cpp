#include "KitView.h"

#include <cmath>

namespace kumdrums
{

static KitInfo makeGhostKit()
{
    // A generic GM kit, drawn faint while nothing is loaded
    KitInfo info;
    for (int note : { 36, 38, 42, 48, 45, 43, 49, 57, 51 })
    {
        ArticulationInfo a;
        a.name = "Note " + juce::String (note);
        a.notes = { note };
        info.articulations.push_back (a);
    }
    return info;
}

KitView::KitView()
{
    ghostPieces = buildDrumPieces (makeGhostKit());
    setRepaintsOnMouseActivity (false);
}

void KitView::setKit (const KitInfo& newKit)
{
    kit = newKit;
    pieces = buildDrumPieces (kit);
    flash.assign (pieces.size(), 0.0f);
    hovered = -1;
    selected = pieces.empty() ? -1 : 0;

    // Start on the snare if there is one: it usually has the most articulations
    for (int i = 0; i < (int) pieces.size(); ++i)
        if (pieces[(size_t) i].kind == PieceKind::Snare)
            selected = i;

    repaint();
}

void KitView::setSelectedPiece (int index)
{
    selected = juce::isPositiveAndBelow (index, (int) pieces.size()) ? index : -1;
    repaint();
}

void KitView::flashArticulation (int articulationIndex, float velocity01)
{
    for (size_t p = 0; p < pieces.size(); ++p)
        for (auto a : pieces[p].articulations)
            if (a == articulationIndex)
                flash[p] = juce::jmax (flash[p], 0.35f + 0.65f * velocity01);
}

bool KitView::tick()
{
    bool animating = false;

    for (auto& f : flash)
    {
        if (f > 0.01f)
        {
            f *= 0.86f;
            animating = true;
        }
        else
        {
            f = 0.0f;
        }
    }

    return animating;
}

//==============================================================================
juce::Rectangle<float> KitView::getPieceBounds (const DrumPiece& p) const
{
    const auto area = getLocalBounds().toFloat().reduced (theme::grid * 2.0f);
    const float minSide = juce::jmin (area.getWidth(), area.getHeight());
    const float r = p.size * minSide;
    const auto c = juce::Point<float> (area.getX() + p.centre.x * area.getWidth(),
                                       area.getY() + p.centre.y * area.getHeight());

    if (p.kind == PieceKind::Kick)
        return juce::Rectangle<float> (r * 2.0f, r * 2.5f).withCentre (c);

    if (p.kind == PieceKind::Other || p.kind == PieceKind::Cowbell)
        return juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c);

    return juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c);
}

int KitView::pieceAt (juce::Point<float> pos) const
{
    // Topmost first (drawn last)
    for (int i = (int) pieces.size() - 1; i >= 0; --i)
    {
        const auto& p = pieces[(size_t) i];
        const auto b = getPieceBounds (p);

        if (p.kind == PieceKind::Kick || p.kind == PieceKind::Other || p.kind == PieceKind::Cowbell)
        {
            if (b.contains (pos))
                return i;
        }
        else if (b.getCentre().getDistanceFrom (pos) <= b.getWidth() * 0.5f)
        {
            return i;
        }
    }

    return -1;
}

//==============================================================================
void KitView::drawPiece (juce::Graphics& g, const DrumPiece& p, int index) const
{
    using namespace theme;

    const bool ghost = index < 0;
    const auto b = getPieceBounds (p);
    const auto c = b.getCentre();
    const float r = b.getWidth() * 0.5f;
    const float f = ghost ? 0.0f : flash[(size_t) index];
    const bool isSelected = ! ghost && index == selected;
    const bool isHovered  = ! ghost && index == hovered;

    const auto stroke = ghost ? inkFaint() : ink;
    const auto outline = isSelected ? accent : (isHovered ? ochre : stroke);
    const auto faint = ghost ? ink.withAlpha (0.08f) : inkFaint();

    auto fillFlash = [&] (const juce::Path& shape)
    {
        g.setColour (background);
        g.fillPath (shape);
        if (f > 0.0f)
        {
            g.setColour (accent.withAlpha (juce::jlimit (0.0f, 1.0f, f)));
            g.fillPath (shape);
        }
    };

    auto ticks = [&] (int count, float radius, float length, float width)
    {
        g.setColour (stroke);
        for (int i = 0; i < count; ++i)
        {
            const float a = juce::MathConstants<float>::twoPi * ((float) i + 0.5f) / (float) count;
            const auto dir = juce::Point<float> (std::sin (a), -std::cos (a));
            const auto p1 = c + dir * radius;
            const auto p2 = c + dir * (radius + length);
            g.drawLine ({ p1, p2 }, width);
        }
    };

    juce::Path shape;

    switch (p.kind)
    {
        case PieceKind::Kick:
        {
            shape.addRectangle (b);
            fillFlash (shape);

            // Batter head (drummer side) and pedal
            g.setColour (faint);
            g.drawRect (b.reduced (r * 0.12f), 1.0f);
            g.setColour (stroke);
            g.fillRect (juce::Rectangle<float> (r * 0.9f, lineHeavy).withCentre ({ c.x, b.getBottom() - r * 0.12f }));
            g.drawRect (juce::Rectangle<float> (r * 0.28f, r * 0.42f).withCentre ({ c.x, b.getBottom() + r * 0.3f }), 1.0f);

            // Lugs along both sides
            for (int i = 0; i < 5; ++i)
            {
                const float y = b.getY() + b.getHeight() * ((float) i + 0.5f) / 5.0f;
                g.fillRect (juce::Rectangle<float> (r * 0.12f, 2.0f).withCentre ({ b.getX() - r * 0.06f, y }));
                g.fillRect (juce::Rectangle<float> (r * 0.12f, 2.0f).withCentre ({ b.getRight() + r * 0.06f, y }));
            }

            g.setColour (outline);
            g.drawRect (b, isSelected ? 3.0f : lineHeavy);
            break;
        }

        case PieceKind::Snare:
        case PieceKind::RackTom:
        case PieceKind::FloorTom:
        {
            shape.addEllipse (b);
            fillFlash (shape);

            g.setColour (faint);
            g.drawEllipse (b.reduced (r * 0.14f), 1.0f);

            if (p.kind == PieceKind::Snare)
            {
                // Snare wires
                for (int i = -2; i <= 2; ++i)
                {
                    const float x = c.x + (float) i * r * 0.12f;
                    g.drawLine (x, c.y - r * 0.45f, x, c.y + r * 0.45f, 1.0f);
                }
            }

            ticks (p.kind == PieceKind::Snare ? 10 : (p.kind == PieceKind::FloorTom ? 8 : 6), r, r * 0.12f, 2.0f);

            if (p.kind == PieceKind::FloorTom)
            {
                // Legs
                g.setColour (stroke);
                for (float a : { 0.6f, 2.6f, 4.4f })
                    g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre (c + juce::Point<float> (std::sin (a), -std::cos (a)) * (r + r * 0.25f)));
            }

            g.setColour (outline);
            g.drawEllipse (b, isSelected ? 3.5f : 2.5f);
            break;
        }

        case PieceKind::HiHat:
        {
            // Bottom cymbal peeking out, top cymbal over it
            g.setColour (faint);
            g.drawEllipse (b.translated (r * 0.07f, r * 0.07f), 1.0f);
            shape.addEllipse (b);
            fillFlash (shape);
            g.setColour (faint);
            g.drawEllipse (b.reduced (r * 0.33f), 1.0f);
            g.setColour (stroke);
            g.drawEllipse (b.reduced (r * 0.72f), 1.0f);
            g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre (c));
            g.setColour (outline);
            g.drawEllipse (b, isSelected ? 3.0f : 1.5f);
            break;
        }

        case PieceKind::Ride:
        case PieceKind::Crash:
        case PieceKind::Splash:
        {
            shape.addEllipse (b);
            fillFlash (shape);
            g.setColour (faint);
            for (float k : { 0.22f, 0.44f })
                g.drawEllipse (b.reduced (r * k), 1.0f);

            const float bell = p.kind == PieceKind::Ride ? 0.3f : 0.2f;
            g.setColour (stroke);
            g.drawEllipse (juce::Rectangle<float> (r * 2.0f * bell, r * 2.0f * bell).withCentre (c), 1.0f);
            g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre (c));
            g.setColour (outline);
            g.drawEllipse (b, isSelected ? 3.0f : 1.5f);
            break;
        }

        case PieceKind::China:
        {
            // Octagon: the upturned edge
            for (int i = 0; i < 8; ++i)
            {
                const float a = juce::MathConstants<float>::twoPi * (float) i / 8.0f + 0.39f;
                const auto pt = c + juce::Point<float> (std::sin (a), -std::cos (a)) * r;
                if (i == 0) shape.startNewSubPath (pt); else shape.lineTo (pt);
            }
            shape.closeSubPath();
            fillFlash (shape);
            g.setColour (faint);
            g.drawEllipse (b.reduced (r * 0.35f), 1.0f);
            g.setColour (outline);
            g.strokePath (shape, juce::PathStrokeType (isSelected ? 3.0f : 1.5f));
            break;
        }

        case PieceKind::Cowbell:
        {
            shape.startNewSubPath (b.getX() + r * 0.4f, b.getY());
            shape.lineTo (b.getRight() - r * 0.4f, b.getY());
            shape.lineTo (b.getRight(), b.getBottom());
            shape.lineTo (b.getX(), b.getBottom());
            shape.closeSubPath();
            fillFlash (shape);
            g.setColour (outline);
            g.strokePath (shape, juce::PathStrokeType (isSelected ? 3.0f : 1.5f));
            break;
        }

        case PieceKind::Other:
        {
            shape.addRectangle (b);
            fillFlash (shape);
            g.setColour (outline);
            g.drawRect (b, isSelected ? 3.0f : 1.0f);
            break;
        }
    }

    // Label
    const bool small = p.kind == PieceKind::Other || p.kind == PieceKind::Cowbell;
    auto labelArea = small ? b.withY (b.getBottom() + 2.0f).withHeight (14.0f).expanded (24.0f, 0.0f)
                           : juce::Rectangle<float> (r * 2.2f, 30.0f).withCentre ({ c.x, p.isCymbal() ? c.y + r * 0.62f : c.y });

    if (p.kind == PieceKind::Kick)
        labelArea = labelArea.withCentre ({ c.x, b.getY() + b.getHeight() * 0.38f });

    // Over a strong flash the label switches to black so it stays readable
    const auto text = ghost ? ink.withAlpha (0.18f) : (f > 0.45f ? background : (isSelected ? accent : ink));
    g.setColour (text);
    g.setFont (mono (small ? 9.0f : 11.0f, true));
    g.drawText (p.label, labelArea.removeFromTop (small ? 14.0f : 15.0f), juce::Justification::centred, false);

    if (! ghost && ! small && p.articulations.size() > 1)
    {
        g.setColour (f > 0.45f ? background : (isSelected ? accent.withAlpha (0.8f) : inkMuted()));
        g.setFont (mono (9.0f));
        g.drawText (juce::String ((int) p.articulations.size()) + " ART", labelArea, juce::Justification::centredTop, false);
    }
}

void KitView::drawEmptyState (juce::Graphics& g) const
{
    using namespace theme;

    for (const auto& p : ghostPieces)
        drawPiece (g, p, -1);

    auto box = getLocalBounds().toFloat().withSizeKeepingCentre (360.0f, 72.0f);
    g.setColour (background);
    g.fillRect (box);
    g.setColour (accent);
    g.drawRect (box, lineHeavy);
    g.setColour (ink);
    g.setFont (mono (16.0f, true));
    g.drawText ("NO KIT LOADED", box.removeFromTop (40.0f).withTrimmedTop (8.0f), juce::Justification::centred, false);
    g.setColour (inkMuted());
    g.setFont (mono (11.0f));
    g.drawText ("LOAD KIT  /  DROP .SFZ OR DRUMKIT.XML", box, juce::Justification::centredTop, false);
}

void KitView::paint (juce::Graphics& g)
{
    using namespace theme;

    // Bauhaus grid
    g.setColour (ink.withAlpha (0.045f));
    const int step = grid * 5;
    for (int x = step; x < getWidth(); x += step)
        g.fillRect (x, 0, 1, getHeight());
    for (int y = step; y < getHeight(); y += step)
        g.fillRect (0, y, getWidth(), 1);

    if (pieces.empty())
    {
        drawEmptyState (g);
        return;
    }

    for (int i = 0; i < (int) pieces.size(); ++i)
        drawPiece (g, pieces[(size_t) i], i);

    // Corner caption
    g.setColour (inkMuted());
    g.setFont (mono (10.0f));
    g.drawText ("KIT / TOP VIEW  -  CLICK: CENTRE LOUD, EDGE SOFT",
                getLocalBounds().reduced (grid * 2).removeFromTop (14), juce::Justification::topLeft, false);
}

//==============================================================================
void KitView::mouseDown (const juce::MouseEvent& e)
{
    const int index = pieceAt (e.position);

    if (index < 0)
        return;

    const auto& p = pieces[(size_t) index];
    const auto b = getPieceBounds (p);

    // Distance from the centre: 0 (centre) .. 1 (edge)
    float d;
    if (p.kind == PieceKind::Kick || p.kind == PieceKind::Other || p.kind == PieceKind::Cowbell)
        d = juce::jmax (std::abs (e.position.x - b.getCentreX()) / (b.getWidth() * 0.5f),
                        std::abs (e.position.y - b.getCentreY()) / (b.getHeight() * 0.5f));
    else
        d = b.getCentre().getDistanceFrom (e.position) / (b.getWidth() * 0.5f);

    const int velocity = juce::jlimit (1, 127, (int) std::lround (127.0f - 87.0f * juce::jlimit (0.0f, 1.0f, d)));

    setSelectedPiece (index);
    if (onSelect)
        onSelect (index);

    if (onTrigger)
        onTrigger (kit.articulations[(size_t) p.primary].instrument, velocity);
}

void KitView::mouseMove (const juce::MouseEvent& e)
{
    const int index = pieceAt (e.position);
    if (index != hovered)
    {
        hovered = index;
        setMouseCursor (index >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void KitView::mouseExit (const juce::MouseEvent&)
{
    if (hovered >= 0)
    {
        hovered = -1;
        repaint();
    }
}

} // namespace kumdrums
