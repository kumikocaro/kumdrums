#include "SfzParser.h"

#include <algorithm>

namespace kumdrums
{

namespace
{
    using Chars = std::vector<juce::juce_wchar>;

    Chars toChars (const juce::String& s)
    {
        Chars v;
        v.reserve ((size_t) s.length());
        for (auto p = s.getCharPointer(); ! p.isEmpty();)
            v.push_back (p.getAndAdvance());
        return v;
    }

    juce::String fromChars (const Chars& v, size_t start, size_t end)
    {
        if (end <= start)
            return {};
        return juce::String (juce::CharPointer_UTF32 (v.data() + start), end - start);
    }

    bool isIdentChar (juce::juce_wchar c) noexcept
    {
        return juce::CharacterFunctions::isLetterOrDigit (c) || c == '_' || c == '$';
    }

    bool isSpace (juce::juce_wchar c) noexcept
    {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    }

    /** Removes // line comments and block comments, keeping line breaks. */
    juce::String stripComments (const juce::String& text)
    {
        const auto in = toChars (text);
        Chars out;
        out.reserve (in.size() + 1);

        for (size_t i = 0; i < in.size(); ++i)
        {
            if (in[i] == '/' && i + 1 < in.size())
            {
                if (in[i + 1] == '/')
                {
                    while (i < in.size() && in[i] != '\n')
                        ++i;
                    out.push_back ('\n');
                    continue;
                }

                if (in[i + 1] == '*')
                {
                    i += 2;
                    while (i + 1 < in.size() && ! (in[i] == '*' && in[i + 1] == '/'))
                    {
                        if (in[i] == '\n')
                            out.push_back ('\n');
                        ++i;
                    }
                    ++i;   // skip the '/'
                    continue;
                }
            }

            out.push_back (in[i]);
        }

        return fromChars (out, 0, out.size());
    }

    juce::String applyDefines (juce::String line, const std::map<juce::String, juce::String>& defines)
    {
        if (defines.empty() || ! line.containsChar ('$'))
            return line;

        // Longest names first so $KICK_2 is not eaten by $KICK.
        std::vector<std::pair<juce::String, juce::String>> sorted (defines.begin(), defines.end());
        std::sort (sorted.begin(), sorted.end(),
                   [] (auto& a, auto& b) { return a.first.length() > b.first.length(); });

        for (auto& [name, value] : sorted)
            line = line.replace (name, value);

        return line;
    }

    void lexLine (const juce::String& line, std::vector<SfzParser::Event>& events, juce::StringArray& warnings)
    {
        const auto c = toChars (line);
        const size_t len = c.size();
        size_t pos = 0;

        while (pos < len)
        {
            while (pos < len && isSpace (c[pos]))
                ++pos;

            if (pos >= len)
                break;

            if (c[pos] == '<')
            {
                size_t end = pos + 1;
                while (end < len && c[end] != '>')
                    ++end;

                if (end >= len)
                {
                    warnings.add ("Unclosed header: " + line.trim());
                    return;
                }

                events.push_back ({ true, fromChars (c, pos + 1, end).trim().toLowerCase(), {} });
                pos = end + 1;
                continue;
            }

            const size_t nameStart = pos;
            while (pos < len && isIdentChar (c[pos]))
                ++pos;

            if (pos == nameStart || pos >= len || c[pos] != '=')
            {
                warnings.add ("Unexpected text: " + fromChars (c, nameStart, len).trim());
                return;
            }

            const auto name = fromChars (c, nameStart, pos).toLowerCase();
            const size_t valueStart = ++pos;
            size_t valueEnd = len;

            // A value runs until the next "<header>" or " opcode=", so paths may contain spaces.
            for (size_t p = valueStart; p < len; ++p)
            {
                if (c[p] == '<')
                {
                    valueEnd = p;
                    break;
                }

                if (isSpace (c[p]))
                {
                    size_t q = p;
                    while (q < len && isSpace (c[q]))
                        ++q;

                    size_t r = q;
                    while (r < len && isIdentChar (c[r]))
                        ++r;

                    if (r > q && r < len && c[r] == '=')
                    {
                        valueEnd = p;
                        break;
                    }
                }
            }

            events.push_back ({ false, name, fromChars (c, valueStart, valueEnd).trim() });
            pos = valueEnd;
        }
    }

    bool isUnsupportedCondition (const juce::String& opcode)
    {
        static const char* prefixes[] = { "locc", "hicc", "lohdcc", "hihdcc", "on_locc", "on_hicc", "sw_",
                                          "loprog", "hiprog", "lobend", "hibend", "lochanaft", "hichanaft",
                                          "lopolyaft", "hipolyaft", "lobpm", "hibpm", "lotimer", "hitimer" };

        for (auto* p : prefixes)
            if (opcode.startsWith (p))
                return true;

        return false;
    }
}

//==============================================================================
int SfzParser::parseNote (const juce::String& text)
{
    const auto t = text.trim().toLowerCase();

    if (t.isEmpty())
        return -1;

    if (t.containsOnly ("-0123456789"))
    {
        const int n = t.getIntValue();
        return juce::isPositiveAndBelow (n, 128) ? n : -1;
    }

    static const int pitchClass[] = { 9, 11, 0, 2, 4, 5, 7 };   // a b c d e f g
    const auto letter = t[0];

    if (letter < 'a' || letter > 'g')
        return -1;

    int pc = pitchClass[letter - 'a'];
    int index = 1;

    if (t[index] == '#')      { ++pc; ++index; }
    else if (t[index] == 'b') { --pc; ++index; }

    const auto octaveText = t.substring (index);

    if (octaveText.isEmpty() || ! octaveText.containsOnly ("-0123456789"))
        return -1;

    const int note = (octaveText.getIntValue() + 1) * 12 + pc;
    return juce::isPositiveAndBelow (note, 128) ? note : -1;
}

void SfzParser::tokenize (const juce::String& text, const juce::File& baseDirectory,
                          std::map<juce::String, juce::String>& defines,
                          std::vector<Event>& events, juce::StringArray& warnings, int includeDepth)
{
    const auto lines = juce::StringArray::fromLines (stripComments (text));

    for (auto& rawLine : lines)
    {
        const auto line = rawLine.trim();

        if (line.isEmpty())
            continue;

        if (line.startsWith ("#define"))
        {
            // Some kits put several #define on one line ("#define $A 1   #define $B 43")
            auto remaining = line;

            while (remaining.startsWith ("#define"))
            {
                const int next = remaining.indexOf (7, "#define");
                const auto one = (next > 0 ? remaining.substring (0, next) : remaining).trim();
                remaining = next > 0 ? remaining.substring (next).trim() : juce::String();

                const auto rest  = one.substring (7).trim();
                const auto name  = rest.initialSectionNotContaining (" \t");
                const auto value = rest.substring (name.length()).trim();

                if (name.startsWithChar ('$'))
                    defines[name] = value;
                else
                    warnings.add ("Ignored #define without $: " + one);
            }

            continue;
        }

        if (line.startsWith ("#include"))
        {
            auto path = line.fromFirstOccurrenceOf ("\"", false, false).upToLastOccurrenceOf ("\"", false, false);
            path = applyDefines (path, defines).replaceCharacter ('\\', '/');
            const auto file = baseDirectory.getChildFile (path);

            if (includeDepth >= 8)
                warnings.add ("#include nested too deeply: " + path);
            else if (! file.existsAsFile())
                warnings.add ("#include not found: " + path);
            else
                tokenize (file.loadFileAsString(), baseDirectory, defines, events, warnings, includeDepth + 1);

            continue;
        }

        lexLine (applyDefines (line, defines), events, warnings);
    }
}

//==============================================================================
bool SfzParser::canParse (const juce::File& file) const
{
    return file.hasFileExtension ("sfz");
}

ParseResult SfzParser::parse (const juce::File& file, const ParseOptions& options)
{
    if (! file.existsAsFile())
        return ParseResult::fail ("File not found: " + file.getFullPathName());

    auto result = parseText (file.loadFileAsString(), file.getParentDirectory(),
                             file.getFileNameWithoutExtension(), options);

    if (result.ok())
        result.kit->file = file;

    return result;
}

namespace
{
    /** Builds the kit from the flattened regions. */
    struct SfzBuilder
    {
        KitModel& kit;
        const juce::File baseDirectory;
        const SfzParser::OpcodeMap& control;

        juce::StringArray missingSamples;
        int skippedTriggers = 0;
        int skippedGenerators = 0;
        bool sawUnsupportedConditions = false;
        int skippedByCondition = 0;
        std::vector<std::pair<int, Zone>> pendingChokes;

        /** Default value of a CC (0..127) from set_ccN / set_hdccN, else 0. */
        float getDefaultCc (int cc) const
        {
            if (auto* v = find (control, ("set_cc" + juce::String (cc)).toRawUTF8()))
                return v->getFloatValue();
            if (auto* v = find (control, ("set_hdcc" + juce::String (cc)).toRawUTF8()))
                return v->getFloatValue() * 127.0f;
            return 0.0f;
        }

        /** KumDrums has no live CCs or keyswitches: regions play as they would with
            every CC at its default value and the default keyswitch held. */
        bool passesStaticConditions (const SfzParser::OpcodeMap& r)
        {
            for (auto& [opcode, value] : r)
            {
                const bool hd = opcode.startsWith ("lohdcc") || opcode.startsWith ("hihdcc");
                const bool lo = opcode.startsWith ("locc") || opcode.startsWith ("lohdcc");
                const bool hi = opcode.startsWith ("hicc") || opcode.startsWith ("hihdcc");

                if (lo || hi)
                {
                    const int cc = opcode.substring (hd ? 6 : 4).getIntValue();
                    const float limit = value.getFloatValue() * (hd ? 127.0f : 1.0f);
                    const float current = getDefaultCc (cc);

                    if ((lo && current < limit) || (hi && current > limit))
                        return false;

                    continue;
                }

                if (opcode == "sw_last")
                {
                    // Without sw_default the region plays (older behaviour, avoids a silent kit)
                    if (auto* def = find (r, "sw_default"))
                        if (SfzParser::parseNote (value) != SfzParser::parseNote (*def))
                            return false;

                    continue;
                }

                if (opcode == "sw_down" || opcode == "sw_up" || opcode == "sw_previous")
                {
                    sawUnsupportedConditions = true;
                    continue;
                }

                if (isUnsupportedCondition (opcode) && ! opcode.startsWith ("sw_"))
                    sawUnsupportedConditions = true;
            }

            return true;
        }

        const juce::String* find (const SfzParser::OpcodeMap& m, const char* name) const
        {
            auto it = m.find (name);
            return it != m.end() ? &it->second : nullptr;
        }

        int getOrCreateInstrument (int note, const juce::String& label)
        {
            auto& index = kit.noteToInstrument[(size_t) note];

            if (index < 0)
            {
                index = (int16_t) kit.instruments.size();
                Instrument inst;
                inst.name = label.isNotEmpty() ? label
                                               : "Note " + juce::String (note) + " (" + getMidiNoteName (note) + ")";
                kit.instruments.push_back (std::move (inst));
            }
            else if (label.isNotEmpty() && kit.instruments[(size_t) index].name.startsWith ("Note "))
            {
                kit.instruments[(size_t) index].name = label;
            }

            return index;
        }

        void addRegion (const SfzParser::OpcodeMap& r)
        {
            auto get = [&] (const char* name) { return find (r, name); };

            if (auto* trigger = get ("trigger"))
                if (*trigger != "attack" && *trigger != "first")
                {
                    ++skippedTriggers;
                    return;
                }

            // Regions started by a CC instead of a note
            for (auto& [opcode, value] : r)
                if (opcode.startsWith ("on_locc") || opcode.startsWith ("on_hicc")
                    || opcode.startsWith ("on_lohdcc") || opcode.startsWith ("on_hihdcc"))
                {
                    ++skippedByCondition;
                    return;
                }

            if (! passesStaticConditions (r))
            {
                ++skippedByCondition;
                return;
            }

            const auto* sample = get ("sample");

            if (sample == nullptr || sample->isEmpty())
                return;

            // *silence with a group: plays nothing but chokes (hi-hat pedal cutting the open hat)
            const bool chokeOnly = sample->equalsIgnoreCase ("*silence") && get ("group") != nullptr
                                   && get ("group")->getIntValue() != 0;

            if (sample->startsWithChar ('*') && ! chokeOnly)   // *sine, *noise...
            {
                ++skippedGenerators;
                return;
            }

            juce::File file;
            juce::String path = *sample;

            if (! chokeOnly)
            {
                if (auto* dp = find (control, "default_path"))
                    path = *dp + path;

                path = path.replaceCharacter ('\\', '/');
                file = baseDirectory.getChildFile (path);

                if (! file.existsAsFile())
                {
                    missingSamples.addIfNotAlreadyThere (path);
                    return;
                }
            }

            // Keys
            int noteOffset = 0;
            if (auto* v = find (control, "note_offset"))   noteOffset += v->getIntValue();
            if (auto* v = find (control, "octave_offset")) noteOffset += 12 * v->getIntValue();

            int loKey = 0, hiKey = 127;

            if (auto* key = get ("key"))
                loKey = hiKey = SfzParser::parseNote (*key);
            if (auto* v = get ("lokey")) loKey = SfzParser::parseNote (*v);
            if (auto* v = get ("hikey")) hiKey = SfzParser::parseNote (*v);

            if (loKey < 0 || hiKey < 0)
            {
                kit.warnings.add ("Invalid key in region: " + path);
                return;
            }

            // Zone
            Zone zone;
            if (auto* v = get ("lovel")) zone.loVel = (uint8_t) juce::jlimit (0, 127, v->getIntValue());
            if (auto* v = get ("hivel")) zone.hiVel = (uint8_t) juce::jlimit (0, 127, v->getIntValue());
            if (auto* v = get ("lorand")) zone.loRand = juce::jlimit (0.0f, 1.0f, v->getFloatValue());
            if (auto* v = get ("hirand")) zone.hiRand = juce::jlimit (0.0f, 1.0f, v->getFloatValue());
            if (auto* v = get ("seq_length"))   zone.seqLength   = juce::jmax (1, v->getIntValue());
            if (auto* v = get ("seq_position")) zone.seqPosition = juce::jlimit (1, zone.seqLength, v->getIntValue());

            if (auto* v = get ("volume"))       zone.gain *= juce::Decibels::decibelsToGain (v->getFloatValue());
            if (auto* v = get ("amplitude"))    zone.gain *= v->getFloatValue() / 100.0f;
            if (auto* v = get ("amp_veltrack")) zone.velTrack = juce::jlimit (-1.0f, 1.0f, v->getFloatValue() / 100.0f);

            for (auto& [opcode, value] : r)
                if (opcode.startsWith ("amp_velcurve_"))
                    zone.velCurve.push_back ({ juce::jlimit (0, 127, opcode.substring (13).getIntValue()),
                                               value.getFloatValue() });

            std::sort (zone.velCurve.begin(), zone.velCurve.end(),
                       [] (auto& a, auto& b) { return a.velocity < b.velocity; });

            // Chokes and polyphony
            if (auto* v = get ("group"))          zone.group = v->getIntValue();
            if (auto* v = get ("polyphony_group")) zone.group = v->getIntValue();

            const auto* offBy = get ("off_by");
            if (offBy == nullptr) offBy = get ("offby");
            if (offBy != nullptr && offBy->getIntValue() != 0)
                zone.offBy.push_back (offBy->getIntValue());

            const auto* offMode = get ("off_mode");
            const auto mode = offMode != nullptr ? offMode->toLowerCase() : juce::String ("fast");

            if (mode == "normal")
                zone.offTimeMs = (get ("ampeg_release") != nullptr ? get ("ampeg_release")->getFloatValue() : 0.001f) * 1000.0f;
            else if (mode == "time")
                zone.offTimeMs = (get ("off_time") != nullptr ? get ("off_time")->getFloatValue() : 0.006f) * 1000.0f;
            else
                zone.offTimeMs = 6.0f;

            zone.offTimeMs = juce::jmax (1.0f, zone.offTimeMs);

            if (auto* v = get ("polyphony")) zone.polyphony = juce::jmax (0, v->getIntValue());
            if (auto* v = get ("offset"))    zone.sampleOffset = juce::jmax<int64_t> (0, v->getLargeIntValue());

            // Label
            for (auto* name : { "region_label", "group_label", "master_label", "global_label" })
                if (auto* v = get (name); v != nullptr && zone.label.isEmpty())
                    zone.label = *v;

            const auto* groupLabel = get ("group_label");
            auto instrumentLabel = groupLabel != nullptr ? *groupLabel : zone.label;

            // "Center" / "Edge" alone does not say which drum: prefix the master's label ("Snare Center")
            if (auto* masterLabel = get ("master_label"); masterLabel != nullptr && groupLabel != nullptr
                && masterLabel->isNotEmpty() && ! groupLabel->containsIgnoreCase (*masterLabel))
                instrumentLabel = *masterLabel + " " + *groupLabel;

            if (chokeOnly)
            {
                for (int key = loKey; key <= hiKey; ++key)
                {
                    const int note = key + noteOffset;

                    // Only on notes that already sound: a key that just chokes does not become a pad
                    if (juce::isPositiveAndBelow (note, 128) && kit.noteToInstrument[(size_t) note] >= 0)
                        kit.instruments[(size_t) kit.noteToInstrument[(size_t) note]].zones.push_back (zone);
                    else if (juce::isPositiveAndBelow (note, 128))
                        pendingChokes.push_back ({ note, zone });
                }
                return;
            }

            // Routing
            MicSample mic;
            mic.sourceId = kit.samples->add (file);
            mic.bus = guessBusFromName (zone.label + " " + path);

            if (auto* v = get ("output"))
            {
                const int out = v->getIntValue();
                if (juce::isPositiveAndBelow (out, numBuses))
                    mic.bus = (Bus) out;
                else
                    kit.warnings.addIfNotAlreadyThere ("output=" + *v + " has no matching bus; using Direct");
            }

            if (auto* v = get ("kumdrums_bus"))
                if (! parseBusName (*v, mic.bus))
                    kit.warnings.addIfNotAlreadyThere ("Unknown kumdrums_bus value: " + *v);

            if (auto* v = get ("pan"))
                mic.pan = juce::jlimit (-1.0f, 1.0f, v->getFloatValue() / 100.0f);

            Variant variant;
            variant.name = file.getFileNameWithoutExtension();
            variant.mics.push_back (mic);
            zone.variants.push_back (std::move (variant));

            const auto* notePoly = get ("note_polyphony");

            for (int key = loKey; key <= hiKey; ++key)
            {
                const int note = key + noteOffset;

                if (! juce::isPositiveAndBelow (note, 128))
                    continue;

                auto& inst = kit.instruments[(size_t) getOrCreateInstrument (note, instrumentLabel)];
                inst.zones.push_back (zone);

                if (notePoly != nullptr)
                    inst.notePolyphony = juce::jmax (0, notePoly->getIntValue());
            }
        }

        void finish()
        {
            if (! missingSamples.isEmpty())
            {
                juce::StringArray firstFew;
                for (int i = 0; i < juce::jmin (5, missingSamples.size()); ++i)
                    firstFew.add (missingSamples[i]);

                kit.warnings.add (juce::String (missingSamples.size()) + " missing sample file(s), e.g. "
                                  + firstFew.joinIntoString (", "));
            }

            if (skippedTriggers > 0)
                kit.warnings.add (juce::String (skippedTriggers) + " region(s) with release/legato trigger skipped");

            if (skippedGenerators > 0)
                kit.warnings.add (juce::String (skippedGenerators) + " generator region(s) (*sine, *silence...) skipped");

            for (auto& [note, zone] : pendingChokes)
                if (const int index = kit.noteToInstrument[(size_t) note]; index >= 0)
                    kit.instruments[(size_t) index].zones.push_back (zone);

            if (skippedByCondition > 0)
                kit.warnings.add (juce::String (skippedByCondition)
                                  + " region(s) skipped: they need a CC / keyswitch other than the default");

            if (sawUnsupportedConditions)
                kit.warnings.add ("Pitch bend / aftertouch / program conditions are ignored; affected regions always play");
        }
    };
}

ParseResult SfzParser::parseText (const juce::String& text, const juce::File& baseDirectory,
                                  const juce::String& kitName, const ParseOptions& options)
{
    auto kit = std::make_unique<KitModel>();
    kit->name = kitName;
    kit->format = KitFormat::Sfz;
    kit->samples = std::make_unique<SamplePool> (options.preloadFrames, options.memoryBudgetBytes, options.minPreloadFrames);

    std::map<juce::String, juce::String> defines;
    std::vector<Event> events;
    tokenize (text, baseDirectory, defines, events, kit->warnings);

    enum class Level { None, Control, Global, Master, Group, Region, Ignored };

    OpcodeMap control, global, master, group, region;
    Level level = Level::None;
    SfzBuilder builder { *kit, baseDirectory, control, {}, 0, 0, false, 0, {} };

    auto flushRegion = [&]
    {
        if (level != Level::Region)
            return;

        OpcodeMap merged = global;
        for (auto* layer : { &master, &group, &region })
            for (auto& [k, v] : *layer)
                merged[k] = v;

        builder.addRegion (merged);
    };

    for (auto& e : events)
    {
        if (e.isHeader)
        {
            flushRegion();

            if      (e.name == "control") { level = Level::Control; }
            else if (e.name == "global")  { level = Level::Global; global.clear(); master.clear(); group.clear(); }
            else if (e.name == "master")  { level = Level::Master; master.clear(); group.clear(); }
            else if (e.name == "group")   { level = Level::Group;  group.clear(); }
            else if (e.name == "region")  { level = Level::Region; region.clear(); }
            else                          { level = Level::Ignored; }   // <curve>, <effect>, <midi>, <sample>...

            continue;
        }

        switch (level)
        {
            case Level::Control: control[e.name] = e.value; break;
            case Level::Global:  global[e.name]  = e.value; break;
            case Level::Master:  master[e.name]  = e.value; break;
            case Level::Group:   group[e.name]   = e.value; break;
            case Level::Region:  region[e.name]  = e.value; break;
            case Level::None:
                // set_cc / label_cc... written before any header still describe the instrument
                if (e.name.startsWith ("set_") || e.name.startsWith ("label_"))
                {
                    control[e.name] = e.value;
                    break;
                }
                kit->warnings.addIfNotAlreadyThere ("Opcode before any header ignored: " + e.name);
                break;
            case Level::Ignored:
                break;
        }
    }

    flushRegion();
    builder.finish();

    if (kit->instruments.empty())
        return ParseResult::fail ("No playable regions in SFZ. " + kit->warnings.joinIntoString ("; "));

    ParseResult result;
    result.kit = std::move (kit);
    return result;
}

} // namespace kumdrums
