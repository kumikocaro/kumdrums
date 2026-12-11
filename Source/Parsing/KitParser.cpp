#include "IKitParser.h"
#include "SfzParser.h"
#include "DrumGizmoParser.h"

namespace kumdrums
{

ParseResult parseKitFile (const juce::File& file, const ParseOptions& options)
{
    if (! file.existsAsFile())
        return ParseResult::fail ("File not found: " + file.getFullPathName());

    SfzParser sfz;
    if (sfz.canParse (file))
        return sfz.parse (file, options);

    DrumGizmoParser drumGizmo;
    if (drumGizmo.canParse (file))
        return drumGizmo.parse (file, options);

    return ParseResult::fail ("Unsupported kit format: " + file.getFileName());
}

} // namespace kumdrums
