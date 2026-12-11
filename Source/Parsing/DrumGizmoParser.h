#pragma once

#include "IKitParser.h"

namespace kumdrums
{

/**
    DrumGizmo kit parser (drumkit.xml + instrument .xml + midimap.xml).

    - drumkit.xml: <channels>, <instruments><instrument name group file>,
      <channelmap in out>, and <chokes><choke instrument choketime>.
    - instrument.xml, format 1.0 and 2.0: <samples><sample name power> with
      <audiofile channel file filechannel>. Format 1.0 <velocities> ranges are
      used when present.
    - midimap.xml: <map note instr>.

    Every audiofile is one mono mic. Its kit channel name decides the bus
    (OH... -> Overheads, Amb... or Room... -> Room, the rest -> Direct) and, when a
    matching L/R partner exists, the pan.

    DrumGizmo picks samples by "power". We turn that into discrete velocity
    layers: hits are sorted by power and split into groups of about
    `variantsPerLayer` hits. Each group becomes a zone whose velocity range is
    taken from its normalized power, and its hits are played round-robin
    (random, no immediate repeats).

    Instruments sharing a `group` attribute choke each other (hi-hat).
*/
class DrumGizmoParser final : public IKitParser
{
public:
    bool canParse (const juce::File& file) const override;
    ParseResult parse (const juce::File& file, const ParseOptions& options) override;

    /** Hit power data used by the layer builder (exposed for tests). */
    struct PoweredHit
    {
        float power = 0.0f;
        int index = 0;   // into the instrument's hit list
    };

    struct LayerRange
    {
        uint8_t loVel, hiVel;
        std::vector<int> hits;   // indices into the instrument's hit list
    };

    /** Groups hits into velocity layers covering 0..127 with no gaps or overlaps. */
    static std::vector<LayerRange> buildPowerLayers (std::vector<PoweredHit> hits, int variantsPerLayer,
                                                     float powerExponent = 1.0f);

    /** Midimap next to the kit that best matches its name (Kit_full.xml -> Midimap_full.xml). */
    static juce::File findMidimap (const juce::File& kitFile);

    /** "OHL" with "OHR" present -> -1, "OHR" -> +1, anything else -> 0. */
    static float guessPan (const juce::String& channel, const juce::StringArray& allChannels);
};

} // namespace kumdrums
