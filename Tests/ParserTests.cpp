// SFZ / DrumGizmo parsing and layer selection tests.
// Parsers only check that sample files exist, so empty placeholder files are enough.

#include "Parsing/IKitParser.h"
#include "Parsing/SfzParser.h"
#include "Parsing/DrumGizmoParser.h"
#include "Engine/LayerSelector.h"
#include "Core/MidiMap.h"

#include "TestHarness.h"

#include <set>

using namespace kumdrums;

static void writeText (const juce::File& file, const juce::String& text)
{
    file.getParentDirectory().createDirectory();
    file.replaceWithText (text);
}

static void touch (const juce::File& file)
{
    writeText (file, {});
}

static bool hasWarning (const KitModel& kit, const char* fragment)
{
    for (auto& w : kit.warnings)
        if (w.containsIgnoreCase (fragment))
            return true;
    return false;
}

static bool near (float a, float b, float tolerance = 1.0e-3f) { return std::abs (a - b) <= tolerance; }

//==============================================================================
static void testHelpers()
{
    std::printf ("[helpers] note names, tokenizer, bus and pan guessing\n");

    CHECK (SfzParser::parseNote ("36") == 36, "numeric");
    CHECK (SfzParser::parseNote ("c4") == 60, "c4");
    CHECK (SfzParser::parseNote ("C1") == 24, "C1");
    CHECK (SfzParser::parseNote ("f#2") == 42, "f#2");
    CHECK (SfzParser::parseNote ("db2") == 37, "db2");
    CHECK (SfzParser::parseNote ("bb1") == 34, "bb1");
    CHECK (SfzParser::parseNote ("c-1") == 0, "c-1");
    CHECK (SfzParser::parseNote ("g9") == 127, "g9");
    CHECK (SfzParser::parseNote ("h3") == -1 && SfzParser::parseNote ("200") == -1, "invalid");

    std::map<juce::String, juce::String> defines;
    std::vector<SfzParser::Event> events;
    juce::StringArray warnings;
    SfzParser::tokenize ("<region>sample=My Kick 01.wav lovel=3   hivel=10 // comment", {}, defines, events, warnings);

    CHECK (events.size() == 4, "%d events", (int) events.size());
    if (events.size() == 4)
    {
        CHECK (events[0].isHeader && events[0].name == "region", "header");
        CHECK (events[1].name == "sample" && events[1].value == "My Kick 01.wav", "value '%s'", events[1].value.toRawUTF8());
        CHECK (events[3].name == "hivel" && events[3].value == "10", "last opcode");
    }

    CHECK (guessBusFromName ("OHL") == Bus::Overheads, "OHL");
    CHECK (guessBusFromName ("Overhead R") == Bus::Overheads, "Overhead R");
    CHECK (guessBusFromName ("AmbL") == Bus::Room, "AmbL");
    CHECK (guessBusFromName ("Room") == Bus::Room, "Room");
    CHECK (guessBusFromName ("Ambience_2") == Bus::Room, "Ambience_2");
    CHECK (guessBusFromName ("Kdrum_back") == Bus::Direct, "Kdrum_back");
    CHECK (guessBusFromName ("Snare_bottom") == Bus::Direct, "Snare_bottom");
    CHECK (guessBusFromName ("Hihat") == Bus::Direct, "Hihat");

    const juce::StringArray channels { "Kick", "OHL", "OHR", "AmbLeft", "AmbRight", "Small" };
    CHECK (DrumGizmoParser::guessPan ("OHL", channels) == -1.0f, "OHL pan");
    CHECK (DrumGizmoParser::guessPan ("OHR", channels) == 1.0f, "OHR pan");
    CHECK (DrumGizmoParser::guessPan ("AmbRight", channels) == 1.0f, "AmbRight pan");
    CHECK (DrumGizmoParser::guessPan ("Small", channels) == 0.0f, "no partner -> centre");
    CHECK (DrumGizmoParser::guessPan ("Kick", channels) == 0.0f, "Kick centre");
}

//==============================================================================
static void testSfz (const juce::File& dir)
{
    std::printf ("[sfz] hierarchy, layers, round-robin, chokes, routing\n");

    const auto samples = dir.getChildFile ("Samples/Kit A");
    for (auto* name : { "kick v1 rr1.wav", "kick v1 rr2.wav", "kick v2.wav", "OH/hh open.wav", "hh closed.wav",
                        "hh pedal.wav", "snare a.wav", "snare b.wav", "tom.wav", "crash.wav" })
        touch (samples.getChildFile (name));

    writeText (dir.getChildFile ("extra.sfz"),
               "<region> sample=tom.wav key=45 pan=-50 kumdrums_bus=room amp_velcurve_64=0.8 amp_velcurve_127=1\n");

    writeText (dir.getChildFile ("kit.sfz"), R"SFZ(
// Test kit
/* block
   comment <region> sample=ignored.wav */
#define $KICK 36
#define $KICK_ALT 99

<control> default_path=Samples\Kit A/
<global> amp_veltrack=100

<group> key=$KICK group_label=Kick
<region> sample=kick v1 rr1.wav lovel=1 hivel=63 seq_length=2 seq_position=1
<region> sample=kick v1 rr2.wav lovel=1 hivel=63 seq_length=2 seq_position=2
<region> sample=kick v2.wav lovel=64 hivel=127 volume=-6

<group> group=1 off_by=2 off_mode=normal ampeg_release=0.05 group_label=HH Open
<region> sample=OH/hh open.wav key=46

<group> group=2 group_label=HH Closed
<region> sample=hh closed.wav key=f#2 output=2
<region> sample=hh pedal.wav key=44 trigger=release

<group> key=38 lorand=0 hirand=0.5 <region> sample=snare a.wav
<group> key=38 lorand=0.5 hirand=1 <region> sample=snare b.wav

<group>
#include "extra.sfz"
<region> sample=missing.wav key=50
<region> sample=*sine key=51
<region> sample=crash.wav key=49 locc64=0
<region> sample=crash.wav key=57 locc64=100
)SFZ");

    auto result = parseKitFile (dir.getChildFile ("kit.sfz"));
    CHECK (result.ok(), "%s", result.error.toRawUTF8());
    if (! result.ok())
        return;

    const auto& kit = *result.kit;
    CHECK (kit.format == KitFormat::Sfz && kit.name == "kit", "format/name");
    CHECK (kit.samples->size() == 9, "%d sample files", kit.samples->size());

    for (int note : { 36, 38, 42, 45, 46, 49 })
        CHECK (kit.getInstrumentForNote (note) != nullptr, "note %d unmapped", note);
    for (int note : { 44, 50, 51, 57, 99 })
        CHECK (kit.getInstrumentForNote (note) == nullptr, "note %d should be unmapped", note);

    CHECK (hasWarning (kit, "missing"), "missing-sample warning");
    CHECK (hasWarning (kit, "release"), "release-trigger warning");
    CHECK (hasWarning (kit, "generator"), "generator warning");
    CHECK (hasWarning (kit, "CC"), "CC warning");

    // Kick: two round-robin zones in the soft layer, one hard layer at -6 dB
    const auto& kick = *kit.getInstrumentForNote (36);
    CHECK (kick.name == "Kick", "kick name '%s'", kick.name.toRawUTF8());
    CHECK (kick.zones.size() == 3, "kick zones %d", (int) kick.zones.size());
    if (kick.zones.size() == 3)
    {
        CHECK (kick.zones[0].loVel == 1 && kick.zones[0].hiVel == 63, "soft layer range");
        CHECK (kick.zones[1].seqLength == 2 && kick.zones[1].seqPosition == 2, "seq");
        CHECK (near (kick.zones[2].gain, 0.5012f), "volume -6 dB -> %f", kick.zones[2].gain);
        CHECK (near (kick.zones[2].velocityGain (127), 0.5012f), "full velocity");
        CHECK (near (kick.zones[0].velocityGain (64), (64.0f / 127.0f) * (64.0f / 127.0f)), "quadratic curve");
    }

    LayerSelector selector;
    selector.prepare (kit);
    LayerSelector::Selection sel[LayerSelector::maxSelections];
    const int kickIndex = kit.noteToInstrument[36];

    juce::String softPattern, hardPattern;
    for (int i = 0; i < 6; ++i)
    {
        const int n = selector.select (kit, kickIndex, 50, sel);
        softPattern << (n == 1 ? juce::String (sel[0].zoneIndex) : juce::String ("x"));
    }
    for (int i = 0; i < 3; ++i)
    {
        const int n = selector.select (kit, kickIndex, 100, sel);
        hardPattern << (n == 1 ? juce::String (sel[0].zoneIndex) : juce::String ("x"));
    }
    CHECK (softPattern == "010101", "soft round-robin '%s'", softPattern.toRawUTF8());
    CHECK (hardPattern == "222", "hard layer '%s'", hardPattern.toRawUTF8());

    // Hi-hat chokes and routing
    const auto& hhOpen   = *kit.getInstrumentForNote (46);
    const auto& hhClosed = *kit.getInstrumentForNote (42);
    CHECK (hhOpen.name == "HH Open" && hhClosed.name == "HH Closed", "hh names");
    CHECK (hhOpen.zones[0].group == 1 && hhOpen.zones[0].offBy == std::vector<int> { 2 }, "open: group 1 off_by 2");
    CHECK (near (hhOpen.zones[0].offTimeMs, 50.0f), "off_mode=normal uses ampeg_release (%f)", hhOpen.zones[0].offTimeMs);
    CHECK (hhClosed.zones[0].group == 2 && hhClosed.zones[0].offBy.empty(), "closed: group 2");
    CHECK (hhOpen.zones[0].variants[0].mics[0].bus == Bus::Overheads, "OH/ path -> Overheads");
    CHECK (hhClosed.zones[0].variants[0].mics[0].bus == Bus::Room, "output=2 -> Room");
    CHECK (kick.zones[0].variants[0].mics[0].bus == Bus::Direct, "kick -> Direct");

    // Snare: lorand / hirand split, exactly one zone per hit, both used
    const int snareIndex = kit.noteToInstrument[38];
    int counts[2] = { 0, 0 };
    bool alwaysOne = true;

    for (int i = 0; i < 2000; ++i)
    {
        const int n = selector.select (kit, snareIndex, 90, sel);
        alwaysOne &= (n == 1);
        if (n == 1) ++counts[sel[0].zoneIndex];
    }
    CHECK (alwaysOne, "lorand/hirand must pick exactly one zone");
    CHECK (counts[0] > 850 && counts[1] > 850, "random split %d / %d", counts[0], counts[1]);

    // #include'd tom: pan, custom bus, velocity curve
    const auto& tom = kit.getInstrumentForNote (45)->zones[0];
    CHECK (near (tom.variants[0].mics[0].pan, -0.5f), "pan");
    CHECK (tom.variants[0].mics[0].bus == Bus::Room, "kumdrums_bus=room");
    CHECK (near (tom.velocityGain (64), 0.8f) && near (tom.velocityGain (127), 1.0f), "velcurve points");
    CHECK (near (tom.velocityGain (32), 0.4f), "velcurve interpolation %f", tom.velocityGain (32));
}


//==============================================================================
static void testSfzStaticConditions (const juce::File& dir)
{
    std::printf ("[sfz] several #define per line, default CC / keyswitch, *silence chokes, labels\n");

    for (auto* name : { "Samples/OH_open.wav", "Samples/HatMic_closed.wav", "Samples/HatMic_pedal.wav",
                        "Samples/CloseRoom_snare.wav", "Samples/MidSide_snare.wav", "Samples/TopOne_snare.wav",
                        "Samples/var_open.wav", "Samples/var_closed.wav" })
        touch (dir.getChildFile (name));

    writeText (dir.getChildFile ("kit.sfz"), R"SFZ(
#define $LO 1      #define $HI 90   #define $GRP 7
set_hdcc4=1
<global> sw_lokey=12 sw_hikey=13 sw_default=12
<master> master_label=Snare
<group> key=38 group_label=Center
<region> sample=Samples/TopOne_snare.wav lovel=$LO hivel=$HI
<region> sample=Samples/CloseRoom_snare.wav lovel=$LO hivel=$HI
<region> sample=Samples/MidSide_snare.wav lovel=$LO hivel=$HI
<master> master_label=Hats
<group> key=44 group_label=Pedal
<region> sample=*silence group=$GRP
<region> sample=Samples/HatMic_pedal.wav
<group> key=46 group_label=Open group=1 off_by=$GRP sw_last=12
<region> sample=Samples/OH_open.wav
<group> key=42 group_label=Hats Closed sw_last=13
<region> sample=Samples/HatMic_closed.wav
<group> key=26 group_label=Var hicc4=43
<region> sample=Samples/var_open.wav
<group> key=27 group_label=Var2 locc4=86
<region> sample=Samples/var_closed.wav
)SFZ");

    auto result = parseKitFile (dir.getChildFile ("kit.sfz"));
    CHECK (result.ok(), "%s", result.error.toRawUTF8());
    if (! result.ok())
        return;

    const auto& kit = *result.kit;

    const auto* snare = kit.getInstrumentForNote (38);
    CHECK (snare != nullptr && snare->name == "Snare Center", "master + group label");
    if (snare != nullptr && snare->zones.size() == 3)
    {
        CHECK (snare->zones[0].loVel == 1 && snare->zones[0].hiVel == 90, "second #define on the line");
        CHECK (snare->zones[0].variants[0].mics[0].bus == Bus::Direct, "TopOne -> Direct");
        CHECK (snare->zones[1].variants[0].mics[0].bus == Bus::Room, "CloseRoom -> Room");
        CHECK (snare->zones[2].variants[0].mics[0].bus == Bus::Room, "MidSide -> Room");
    }

    // Default keyswitch 12: the "fixed" open hat plays, the sw_last=13 closed hat does not
    CHECK (kit.getInstrumentForNote (46) != nullptr, "sw_last = sw_default plays");
    CHECK (kit.getInstrumentForNote (42) == nullptr, "other keyswitch skipped");
    // CC4 defaults to 127 (set_hdcc4=1): only the region with locc4=86 plays
    CHECK (kit.getInstrumentForNote (26) == nullptr, "hicc4=43 skipped at default 127");
    CHECK (kit.getInstrumentForNote (27) != nullptr, "locc4=86 plays at default 127");
    CHECK (hasWarning (kit, "CC"), "skipped-by-condition warning");

    // Pedal: the *silence region is a choke-only zone in front of the real sample
    const auto* pedal = kit.getInstrumentForNote (44);
    CHECK (pedal != nullptr && pedal->name == "Hats Pedal", "pedal");
    if (pedal != nullptr)
    {
        CHECK (pedal->zones.size() == 2, "pedal zones %d", (int) pedal->zones.size());
        int chokeOnly = 0;
        for (auto& z : pedal->zones)
            chokeOnly += z.variants.empty() && z.group == 7 ? 1 : 0;
        CHECK (chokeOnly == 1, "choke-only zone with group 7");

        LayerSelector selector;
        selector.prepare (kit);
        LayerSelector::Selection sel[LayerSelector::maxSelections];
        const int n = selector.select (kit, kit.noteToInstrument[44], 100, sel);
        int silent = 0;
        for (int i = 0; i < n; ++i)
            silent += sel[i].variantIndex < 0 ? 1 : 0;
        CHECK (n == 2 && silent == 1, "selector returns the choke zone (%d, %d)", n, silent);
    }
}
//==============================================================================
static void testPowerLayers()
{
    std::printf ("[drumgizmo] power -> velocity layers\n");

    auto covers = [] (const std::vector<DrumGizmoParser::LayerRange>& layers)
    {
        if (layers.empty() || layers.front().loVel != 0 || layers.back().hiVel != 127)
            return false;

        for (size_t k = 0; k < layers.size(); ++k)
        {
            if (layers[k].loVel > layers[k].hiVel || layers[k].hits.empty())
                return false;
            if (k > 0 && layers[k].loVel != layers[k - 1].hiVel + 1)
                return false;
        }
        return true;
    };

    auto make = [] (std::vector<float> powers)
    {
        std::vector<DrumGizmoParser::PoweredHit> hits;
        for (int i = 0; i < (int) powers.size(); ++i)
            hits.push_back ({ powers[(size_t) i], i });
        return hits;
    };

    std::vector<float> linear;
    for (int i = 0; i < 12; ++i)
        linear.push_back (0.1f * (float) (i + 1));

    auto layers = DrumGizmoParser::buildPowerLayers (make (linear), 4);
    CHECK (layers.size() == 3 && covers (layers), "linear 12 hits -> 3 layers");
    if (layers.size() == 3)
        CHECK (layers[0].hiVel == 40 && layers[1].hiVel == 87, "boundaries %d %d", layers[0].hiVel, layers[1].hiVel);

    CHECK (covers (DrumGizmoParser::buildPowerLayers (make (std::vector<float> (10, 0.5f)), 4)), "equal powers");
    CHECK (covers (DrumGizmoParser::buildPowerLayers (make ({ 0.3f }), 4)), "single hit");

    std::vector<float> many;
    for (int i = 0; i < 300; ++i)
        many.push_back ((float) ((i * 37) % 300));
    const auto dense = DrumGizmoParser::buildPowerLayers (make (many), 1);
    CHECK (dense.size() == 128 && covers (dense), "300 hits, 1 per layer -> 128 layers (%d)", (int) dense.size());

    // sqrt curve: energy-like powers (x^2) become evenly spaced layers
    std::vector<float> energy;
    for (int i = 1; i <= 8; ++i)
        energy.push_back ((float) (i * i));
    const auto even = DrumGizmoParser::buildPowerLayers (make (energy), 1, 0.5f);
    CHECK (even.size() == 8 && covers (even), "sqrt layers");
    if (even.size() == 8)
        CHECK (std::abs ((int) even[3].hiVel - 63) <= 1, "sqrt: middle boundary %d", even[3].hiVel);

    // Shuffled input is sorted by power
    const auto shuffled = DrumGizmoParser::buildPowerLayers (make ({ 0.9f, 0.1f, 0.5f, 0.2f }), 1);
    CHECK (shuffled.size() == 4 && shuffled.front().hits[0] == 1 && shuffled.back().hits[0] == 0, "sorted by power");
}

static void testDrumGizmo (const juce::File& dir)
{
    std::printf ("[drumgizmo] drumkit + instruments + midimap\n");

    writeText (dir.getChildFile ("drumkit.xml"), R"XML(<?xml version="1.0" encoding="UTF-8"?>
<drumkit name="TestKit" samplerate="48000" version="2.0">
  <channels>
    <channel name="Kick"/><channel name="OHL"/><channel name="OHR"/>
    <channel name="AmbL"/><channel name="AmbR"/><channel name="Hihat"/>
  </channels>
  <instruments>
    <instrument name="Kick" file="Instruments/Kick.xml">
      <channelmap in="KickIn" out="Kick"/>
      <channelmap in="OHL" out="OHL"/><channelmap in="OHR" out="OHR"/>
      <channelmap in="AmbL" out="AmbL"/><channelmap in="AmbR" out="AmbR"/>
    </instrument>
    <instrument name="HHClosed" group="hihat" file="Instruments/HHClosed.xml">
      <channelmap in="Hihat" out="Hihat"/>
    </instrument>
    <instrument name="HHOpen" group="hihat" file="Instruments/HHOpen.xml">
      <channelmap in="Hihat" out="Hihat"/>
    </instrument>
    <instrument name="CrashGrab" file="Instruments/CrashGrab.xml">
      <chokes><choke instrument="Crash" choketime="20"/></chokes>
    </instrument>
    <instrument name="Crash" file="Instruments/Crash.xml"/>
  </instruments>
</drumkit>
)XML");

    // Kick: format 2.0, 12 hits, one 5-channel WAV per hit
    juce::String kick = "<instrument version=\"2.0\" name=\"Kick\"><samples>\n";
    for (int i = 1; i <= 12; ++i)
    {
        const auto wav = "samples/kick-" + juce::String (i) + ".wav";
        touch (dir.getChildFile ("Instruments/" + wav));
        kick << "<sample name=\"Kick-" << i << "\" power=\"" << juce::String (0.1 * i, 3) << "\">";
        int fileChannel = 1;
        for (auto* ch : { "KickIn", "OHL", "OHR", "AmbL", "AmbR" })
            kick << "<audiofile channel=\"" << ch << "\" file=\"" << wav << "\" filechannel=\"" << fileChannel++ << "\"/>";
        kick << "</sample>\n";
    }
    kick << "</samples></instrument>";
    writeText (dir.getChildFile ("Instruments/Kick.xml"), kick);

    auto simpleInstrument = [&] (const juce::String& name, const juce::StringArray& hits, const juce::String& extra = {})
    {
        juce::String xml = "<instrument version=\"1.0\" name=\"" + name + "\"><samples>";
        for (int i = 0; i < hits.size(); ++i)
        {
            touch (dir.getChildFile ("Instruments/samples/" + hits[i] + ".wav"));
            xml << "<sample name=\"" << hits[i] << "\" power=\"" << (i + 1) << "\">"
                << "<audiofile channel=\"Hihat\" file=\"samples/" << hits[i] << ".wav\"/></sample>";
        }
        xml << "</samples>" << extra << "</instrument>";
        writeText (dir.getChildFile ("Instruments/" + name + ".xml"), xml);
    };

    simpleInstrument ("HHClosed", { "hhc1", "hhc2", "hhc3" });
    simpleInstrument ("HHOpen", { "hho1", "hho2", "hho3" },
                      "<velocities>"
                      "<velocity lower=\"0\" upper=\"0.5\"><sampleref name=\"hho1\" probability=\"0.5\"/><sampleref name=\"hho2\" probability=\"0.5\"/></velocity>"
                      "<velocity lower=\"0.5\" upper=\"1\"><sampleref name=\"hho3\" probability=\"1\"/></velocity>"
                      "</velocities>");
    simpleInstrument ("Crash", { "crash1" });
    simpleInstrument ("CrashGrab", { "grab1" });

    writeText (dir.getChildFile ("Midimap_default.xml"), R"XML(<?xml version="1.0"?>
<midimap>
  <map note="36" instr="Kick"/>
  <map note="42" instr="HHClosed"/>
  <map note="46" instr="HHOpen"/>
  <map note="49" instr="Crash"/>
  <map note="50" instr="CrashGrab"/>
  <map note="60" instr="Cowbell"/>
</midimap>
)XML");

    ParseOptions linear;
    linear.powerExponent = 1.0f;   // the expected ranges below assume a linear curve
    auto result = parseKitFile (dir.getChildFile ("drumkit.xml"), linear);
    CHECK (result.ok(), "%s", result.error.toRawUTF8());
    if (! result.ok())
        return;

    const auto& kit = *result.kit;
    CHECK (kit.format == KitFormat::DrumGizmo && kit.name == "TestKit", "format/name");
    CHECK (kit.instruments.size() == 5, "%d instruments", (int) kit.instruments.size());
    CHECK (kit.samples->size() == 12 + 3 + 3 + 1 + 1, "%d files", kit.samples->size());
    CHECK (hasWarning (kit, "Cowbell"), "unknown midimap instrument warned");

    for (auto [note, name] : { std::pair { 36, "Kick" }, { 42, "HHClosed" }, { 46, "HHOpen" }, { 49, "Crash" }, { 50, "CrashGrab" } })
    {
        const auto* inst = kit.getInstrumentForNote (note);
        CHECK (inst != nullptr && inst->name == name, "note %d -> %s", note, name);
    }

    // Kick: 3 power layers x 4 variants, 5 mics each
    const auto& kickInst = *kit.getInstrumentForNote (36);
    CHECK (kickInst.zones.size() == 3, "kick layers %d", (int) kickInst.zones.size());
    if (kickInst.zones.size() == 3)
    {
        CHECK (kickInst.zones[0].loVel == 0 && kickInst.zones[0].hiVel == 40
               && kickInst.zones[1].hiVel == 87 && kickInst.zones[2].hiVel == 127, "kick velocity ranges");
        CHECK (kickInst.zones[0].variants.size() == 4 && kickInst.zones[0].variants[0].name == "Kick-1", "variants");
        CHECK (kickInst.zones[2].variants.back().name == "Kick-12", "loudest in top layer");
        CHECK (kickInst.zones[0].velTrack == 0.0f, "DrumGizmo: no velocity gain by default");

        const auto& mics = kickInst.zones[0].variants[0].mics;
        CHECK (mics.size() == 5, "%d mics", (int) mics.size());
        if (mics.size() == 5)
        {
            const Bus buses[] = { Bus::Direct, Bus::Overheads, Bus::Overheads, Bus::Room, Bus::Room };
            const float pans[] = { 0.0f, -1.0f, 1.0f, -1.0f, 1.0f };
            for (int i = 0; i < 5; ++i)
            {
                CHECK (mics[(size_t) i].bus == buses[i] && mics[(size_t) i].pan == pans[i], "mic %d routing", i);
                CHECK (mics[(size_t) i].sourceChannel == i && mics[(size_t) i].numChannels == 1, "mic %d channel", i);
                CHECK (mics[(size_t) i].sourceId == mics[0].sourceId, "one multichannel file per hit");
            }
        }
    }

    // Format 1.0 velocity ranges
    const auto& hhOpen = *kit.getInstrumentForNote (46);
    CHECK (hhOpen.zones.size() == 2, "hh open zones %d", (int) hhOpen.zones.size());
    if (hhOpen.zones.size() == 2)
    {
        CHECK (hhOpen.zones[0].loVel == 0 && hhOpen.zones[0].hiVel == 64 && hhOpen.zones[0].variants.size() == 2, "v1 range 1");
        CHECK (hhOpen.zones[1].loVel == 65 && hhOpen.zones[1].hiVel == 127 && hhOpen.zones[1].variants.size() == 1, "v1 range 2");
    }

    // Hi-hat group: closed and open choke each other, never themselves
    const auto& hhClosed = *kit.getInstrumentForNote (42);
    CHECK (hhClosed.zones[0].group != 0 && hhClosed.zones[0].group == hhOpen.zones[0].group, "same group");
    CHECK (hhOpen.zones[0].offBy == std::vector<int> { hhClosed.zones[0].group }, "open off_by hihat");
    CHECK (! hhOpen.groupChokesSelf, "DrumGizmo groups don't self-choke");

    // Explicit choke: CrashGrab silences Crash in 20 ms
    const auto& crash = *kit.getInstrumentForNote (49);
    const auto& grab  = *kit.getInstrumentForNote (50);
    CHECK (grab.zones[0].group != 0, "choker got a group");
    CHECK (crash.zones[0].offBy == std::vector<int> { grab.zones[0].group }, "crash off_by grab");
    CHECK (near (crash.zones[0].offTimeMs, 20.0f), "choketime");

    // Variants: random without immediate repeats, all of them used
    LayerSelector selector;
    selector.prepare (kit);
    LayerSelector::Selection sel[LayerSelector::maxSelections];
    std::set<int> used;
    int previous = -1;
    bool repeated = false;

    for (int i = 0; i < 400; ++i)
    {
        CHECK (selector.select (kit, kit.noteToInstrument[36], 20, sel) == 1, "one zone");
        repeated |= (sel[0].variantIndex == previous);
        previous = sel[0].variantIndex;
        used.insert (sel[0].variantIndex);
    }
    CHECK (! repeated, "a variant repeated back to back");
    CHECK (used.size() == 4, "%d of 4 variants used", (int) used.size());

    CHECK (selector.select (kit, kit.noteToInstrument[36], 100, sel) == 1 && sel[0].zoneIndex == 2, "vel 100 -> top layer");
}

static void testMidimapChoice (const juce::File& dir)
{
    std::printf ("[drumgizmo] midimap matching kit variants\n");

    for (auto* name : { "Kit_full.xml", "Kit_no_whiskers.xml", "Kit_whiskers_only.xml", "Midimap_basic.xml",
                        "Midimap_full.xml", "Midimap_no_whiskers.xml", "Midimap_whiskers_only.xml" })
        touch (dir.getChildFile (name));

    auto pick = [&] (const char* kit) { return DrumGizmoParser::findMidimap (dir.getChildFile (kit)).getFileName(); };
    CHECK (pick ("Kit_full.xml") == "Midimap_full.xml", "%s", pick ("Kit_full.xml").toRawUTF8());
    CHECK (pick ("Kit_no_whiskers.xml") == "Midimap_no_whiskers.xml", "%s", pick ("Kit_no_whiskers.xml").toRawUTF8());
    CHECK (pick ("Kit_whiskers_only.xml") == "Midimap_whiskers_only.xml", "%s", pick ("Kit_whiskers_only.xml").toRawUTF8());

    const auto single = dir.getChildFile ("single");
    touch (single.getChildFile ("drumkit.xml"));
    touch (single.getChildFile ("midimap.xml"));
    touch (single.getChildFile ("extras/other_midimap.xml"));
    CHECK (DrumGizmoParser::findMidimap (single.getChildFile ("drumkit.xml")).getFileName() == "midimap.xml", "single");
}

static void testMidiMaps()
{
    std::printf ("[midimap] GM and Superior Drummer 3 notes -> closest articulation\n");

    // DRSKit-like names and native notes
    const std::vector<std::pair<const char*, int>> sounds {
        { "Kdrum_with_contact", 36 }, { "Snare", 38 }, { "Snare_rim", 37 }, { "Snare_rest", 40 }, { "Snare_whisker", 71 },
        { "Hihat_closed", 56 }, { "Hihat_closed_shank", 42 }, { "Hihat_open", 58 }, { "Hihat_semi_open", 46 },
        { "Hihat_foot", 44 }, { "Hihat_open_whisker", 65 }, { "Tom1", 47 }, { "Tom2", 43 }, { "Tom3", 41 },
        { "Crash_left_shank", 49 }, { "Crash_left_tip", 54 }, { "Crash_right_shank", 57 },
        { "Ride_tip", 51 }, { "Ride_shank", 66 }, { "Ride_tip_bell", 68 }, { "Ride_shank_bell", 53 }, { "Ride_rest", 63 },
    };

    KitModel kit;
    for (auto [name, note] : sounds)
    {
        kit.noteToInstrument[(size_t) note] = (int16_t) kit.instruments.size();
        Instrument inst;
        inst.name = name;
        kit.instruments.push_back (inst);
    }

    auto nameOf = [&] (const NoteMap& map, int note) -> juce::String
    {
        const int i = map[(size_t) note];
        return i >= 0 ? kit.instruments[(size_t) i].name : juce::String ("-");
    };

    const auto native = buildNoteMap (kit, MidiMapPreset::Kit);
    CHECK (native == kit.noteToInstrument, "Kit preset = native map");

    const auto sd = buildNoteMap (kit, MidiMapPreset::SuperiorDrummer3);
    const std::vector<std::pair<int, const char*>> expected {
        { 36, "Kdrum_with_contact" }, { 38, "Snare" }, { 33, "Snare" }, { 37, "Snare_rim" }, { 68, "Snare_rest" },
        { 11, "Hihat_closed" }, { 22, "Hihat_closed_shank" }, { 44, "Hihat_foot" }, { 16, "Hihat_open" }, { 25, "Hihat_open" },
        { 12, "Hihat_semi_open" }, { 65, "Hihat_closed" },
        { 48, "Tom1" }, { 47, "Tom2" }, { 45, "Tom2" }, { 43, "Tom3" }, { 41, "Tom3" },
        { 49, "Crash_left_shank" }, { 57, "Crash_right_shank" }, { 27, "Crash_left_tip" },
        { 51, "Ride_tip" }, { 29, "Ride_shank" }, { 53, "Ride_shank_bell" }, { 117, "Ride_tip_bell" }, { 118, "Ride_rest" },
        { 100, "Ride_tip_bell" },   // cymbal bell on a crash without one -> ride bell
    };
    for (auto [note, name] : expected)
        CHECK (nameOf (sd, note) == name, "SD3 %d -> %s (got %s)", note, name, nameOf (sd, note).toRawUTF8());

    int silent = 0;
    for (int n = 1; n < 128; ++n)
        silent += sd[(size_t) n] < 0 ? 1 : 0;
    CHECK (silent < 15, "SD3 leaves %d notes silent", silent);

    const auto gm = buildNoteMap (kit, MidiMapPreset::GeneralMidi);
    CHECK (nameOf (gm, 42) == "Hihat_closed" && nameOf (gm, 46) == "Hihat_open" && nameOf (gm, 44) == "Hihat_foot", "GM hats");
    CHECK (nameOf (gm, 50) == "Tom1" && nameOf (gm, 41) == "Tom3" && nameOf (gm, 53) == "Ride_tip_bell", "GM toms/ride");
    CHECK (nameOf (gm, 71) == "Snare_whisker", "notes outside GM keep the kit's own mapping");
}

//==============================================================================
void runParserTests (const juce::File& dir)
{
    dir.createDirectory();
    testHelpers();
    testSfz (dir.getChildFile ("sfz"));
    testSfzStaticConditions (dir.getChildFile ("sfz_conditions"));
    testPowerLayers();
    testDrumGizmo (dir.getChildFile ("drumgizmo"));
    testMidimapChoice (dir.getChildFile ("midimaps"));
    testMidiMaps();
}
