#pragma once

#include "Core/KitModel.h"

namespace kumdrums
{

struct ParseOptions
{
    int preloadFrames = 32768;        // maximum head per file (~0.7 s at 44.1 kHz)
    int minPreloadFrames = 8192;      // never shorter (~0.19 s): time the disk has to catch up
    size_t memoryBudgetBytes = (size_t) 256 * 1024 * 1024;   // all heads of a kit; 0 = unlimited

    // DrumGizmo
    juce::File midimapFile;           // empty = look for *midimap*.xml next to the kit
    int variantsPerLayer = 4;         // power-based kits: hits grouped per velocity layer
    float powerExponent = 0.5f;       // power -> velocity curve; DrumGizmo power behaves like energy,
                                      // so sqrt (amplitude) spreads layers evenly over 0..127
    float drumGizmoVelTrack = 0.0f;   // DrumGizmo picks soft samples instead of scaling gain
};

struct ParseResult
{
    std::unique_ptr<KitModel> kit;
    juce::String error;

    bool ok() const noexcept { return kit != nullptr; }

    static ParseResult fail (const juce::String& message)
    {
        ParseResult r;
        r.error = message;
        return r;
    }
};

/**
    A kit file format. Parsers run off the audio thread (KitLoader) and only
    register sample files in the pool; they never read audio data.
*/
class IKitParser
{
public:
    virtual ~IKitParser() = default;
    virtual bool canParse (const juce::File& file) const = 0;
    virtual ParseResult parse (const juce::File& file, const ParseOptions& options) = 0;
};

/** Picks the right parser for the file (.sfz or DrumGizmo drumkit .xml). */
ParseResult parseKitFile (const juce::File& file, const ParseOptions& options = {});

} // namespace kumdrums
