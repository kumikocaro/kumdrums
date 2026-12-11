#pragma once

#include "DrumPieces.h"
#include "Theme.h"

namespace kumdrums
{

/**
    The kit seen from above, drawn flat: shells as thick rings with lugs,
    cymbals as thin concentric rings with a bell. Each piece is built from
    the loaded kit.

    Click a piece to play its main articulation (centre = loud, edge = soft)
    and select it. Pieces flash orange when they sound, whether the hit came
    from MIDI or from the GUI.
*/
class KitView final : public juce::Component
{
public:
    KitView();

    std::function<void (int instrument, int velocity)> onTrigger;
    std::function<void (int pieceIndex)> onSelect;

    void setKit (const KitInfo& kit);
    const std::vector<DrumPiece>& getPieces() const noexcept { return pieces; }

    void setSelectedPiece (int index);
    int getSelectedPiece() const noexcept { return selected; }

    /** A note sounded: flash the piece that owns this articulation. */
    void flashArticulation (int articulationIndex, float velocity01);

    /** Decays the flashes; call at the GUI frame rate. Returns true while animating. */
    bool tick();

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> getPieceBounds (const DrumPiece&) const;
    int pieceAt (juce::Point<float> position) const;
    void drawPiece (juce::Graphics&, const DrumPiece&, int index) const;
    void drawEmptyState (juce::Graphics&) const;

    KitInfo kit;
    std::vector<DrumPiece> pieces;
    std::vector<DrumPiece> ghostPieces;   // shown when no kit is loaded
    std::vector<float> flash;
    int hovered = -1, selected = -1;
};

} // namespace kumdrums
