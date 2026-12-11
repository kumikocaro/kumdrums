#pragma once

#include "IKitParser.h"

#include <map>

namespace kumdrums
{

/**
    SFZ v1/v2 parser focused on drum kits.

    Supported:
    - Headers <control> <global> <master> <group> <region>, with opcode
      inheritance global -> master -> group -> region. <curve>, <effect>,
      <midi> and unknown headers are skipped.
    - Preprocessor: // and block comments, #define $VAR, #include "file".
    - Paths with spaces and backslashes; default_path; note names (C4 = 60);
      note_offset / octave_offset.
    - Mapping: key, lokey/hikey, lovel/hivel.
    - Round-robin: seq_length / seq_position, lorand / hirand.
    - Chokes: group (polyphony_group), off_by, off_mode, off_time,
      ampeg_release; polyphony, note_polyphony.
    - Amplitude: volume, amplitude, amp_veltrack, amp_velcurve_N, pan.
    - Routing: output (ARIA, 0/1/2) or kumdrums_bus=direct|oh|room;
      otherwise guessed from labels and sample path.

    Regions with trigger other than attack/first are skipped. CC and
    keyswitch conditions are ignored (with a warning).
*/
class SfzParser final : public IKitParser
{
public:
    bool canParse (const juce::File& file) const override;
    ParseResult parse (const juce::File& file, const ParseOptions& options) override;

    /** Parses SFZ text. baseDirectory resolves sample paths and #include. */
    ParseResult parseText (const juce::String& text, const juce::File& baseDirectory,
                           const juce::String& kitName, const ParseOptions& options);

    using OpcodeMap = std::map<juce::String, juce::String>;

    struct Event
    {
        bool isHeader = false;
        juce::String name;    // header name or opcode name
        juce::String value;   // opcode value
    };

    /** Comment stripping, #define / #include expansion and tokenizing. Exposed for tests. */
    static void tokenize (const juce::String& text, const juce::File& baseDirectory,
                          std::map<juce::String, juce::String>& defines,
                          std::vector<Event>& events, juce::StringArray& warnings, int includeDepth = 0);

    /** "36", "c1", "C#2", "db-1" -> MIDI note, or -1. */
    static int parseNote (const juce::String& text);
};

} // namespace kumdrums
