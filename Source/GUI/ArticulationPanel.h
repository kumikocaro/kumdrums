#pragma once

#include "DrumPieces.h"
#include "Theme.h"

namespace kumdrums
{

/**
    Pads for every articulation of the selected piece (snare: hit, rim,
    rest, whisker...). Shows note, velocity layers, round-robin count and
    choke group; plays at the velocity set on the panel.
*/
class ArticulationPanel final : public juce::Component
{
public:
    ArticulationPanel();

    std::function<void (int instrument, int velocity)> onTrigger;

    /** preset: the active MIDI map, for the note numbers shown on the pads. */
    void setPiece (const KitInfo& kit, const DrumPiece* piece, int preset);
    void flashArticulation (int articulationIndex, float velocity01);
    bool tick();

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    struct Pad
    {
        int articulation = -1;   // index into KitInfo::articulations
        ArticulationInfo info;
        juce::String label;
        std::vector<int> notes;   // under the active MIDI map
        bool isMain = false;
        float flash = 0.0f;
        juce::Rectangle<int> bounds;
    };

    int padAt (juce::Point<int>) const;

    juce::String title;
    std::vector<Pad> pads;
    int hovered = -1;

    juce::Slider velocity;
    juce::Rectangle<int> headerArea, velocityLabelArea;
};

} // namespace kumdrums
