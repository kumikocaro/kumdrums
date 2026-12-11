// Plugin-level tests: bus layouts, multi-out routing and folding, kit loading,
// state save/restore, oversized host blocks, editor creation.

#include "PluginProcessor.h"
#include "GUI/DrumPieces.h"
#include "Library/KitCatalog.h"
#include "Engine/MasterBus.h"
#include "Engine/MixPresets.h"
#include "Engine/ParametricEq.h"
#include "Library/KitInstaller.h"
#include "Library/KitLibrary.h"
#include "Parsing/IKitParser.h"

#include "TestHarness.h"

using namespace kumdrums;

namespace
{
    juce::File writeDcWav (const juce::File& file, float value)
    {
        file.getParentDirectory().createDirectory();
        juce::AudioBuffer<float> buffer (2, 9600);
        for (int ch = 0; ch < 2; ++ch)
            juce::FloatVectorOperations::fill (buffer.getWritePointer (ch), value, buffer.getNumSamples());

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}
                                                       .withSampleRate (48000.0)
                                                       .withNumChannels (2)
                                                       .withBitsPerSample (32)
                                                       .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        if (writer != nullptr)
            writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
        return file;
    }

    /** Like a host: under the callback lock, silent while suspended. */
    juce::AudioBuffer<float> processHits (KumDrumsAudioProcessor& p, int numSamples, std::vector<std::pair<int, int>> hits)
    {
        juce::AudioBuffer<float> buffer (p.getTotalNumOutputChannels(), numSamples);
        juce::MidiBuffer midi;
        for (auto [position, note] : hits)
            midi.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), position);

        const juce::ScopedLock sl (p.getCallbackLock());
        if (p.isSuspended())
            buffer.clear();
        else
            p.processBlock (buffer, midi);

        return buffer;
    }

    void setParam (KumDrumsAudioProcessor& p, const char* id, float plainValue)
    {
        auto* param = p.getParameters().getParameter (id);
        param->setValueNotifyingHost (param->convertTo0to1 (plainValue));
    }

    bool near (float a, float b) { return std::abs (a - b) < 1.0e-4f; }

    bool setAuxBuses (KumDrumsAudioProcessor& p, bool enabled)
    {
        auto layout = p.getBusesLayout();
        for (int i = 1; i < layout.outputBuses.size(); ++i)
            layout.outputBuses.getReference (i) = enabled ? juce::AudioChannelSet::stereo()
                                                           : juce::AudioChannelSet::disabled();
        return p.setBusesLayout (layout);
    }
}

static void testDrumPieces()
{
    std::printf ("[gui] drum pieces from articulation names and GM notes\n");

    auto make = [] (std::vector<std::pair<const char*, int>> list)
    {
        KitInfo info;
        for (auto [name, note] : list)
        {
            ArticulationInfo a;
            a.name = name;
            a.notes = { note };
            info.articulations.push_back (a);
        }
        return info;
    };

    // DrumGizmo-style names (DRSKit)
    const auto drs = buildDrumPieces (make ({ { "Kdrum_with_contact", 36 }, { "Kdrum_without_contact", 35 },
                                              { "Snare", 38 }, { "Snare_rim", 37 }, { "Snare_whisker", 71 },
                                              { "Hihat_closed", 56 }, { "Hihat_open", 58 }, { "Hihat_foot", 44 },
                                              { "Tom1", 47 }, { "Tom1_whisker", 72 }, { "Tom2", 43 }, { "Tom3", 41 },
                                              { "Crash_left_shank", 49 }, { "Crash_left_tip", 54 }, { "Crash_right_shank", 57 },
                                              { "Ride_tip", 51 }, { "Ride_shank_bell", 53 }, { "Snare_bottom_mic", 90 } }));

    auto find = [] (const std::vector<DrumPiece>& pieces, const char* label) -> const DrumPiece*
    {
        for (auto& p : pieces)
            if (p.label == label)
                return &p;
        return nullptr;
    };

    juce::StringArray labels;
    for (auto& p : drs) labels.add (p.label + "(" + juce::String ((int) p.articulations.size()) + ")");
    std::printf ("  %s\n", labels.joinIntoString (" ").toRawUTF8());

    CHECK (drs.size() == 9, "%d pieces", (int) drs.size());
    const auto* snare = find (drs, "SNARE");
    CHECK (snare != nullptr && snare->articulations.size() == 4, "snare articulations (bottom is not a tom)");
    CHECK (find (drs, "KICK") != nullptr && find (drs, "KICK")->articulations.size() == 2, "kick");
    CHECK (find (drs, "HI-HAT") != nullptr && find (drs, "HI-HAT")->articulations.size() == 3, "hihat");
    CHECK (find (drs, "TOM 1") != nullptr && find (drs, "TOM 2") != nullptr && find (drs, "FLOOR TOM") != nullptr, "toms");
    CHECK (find (drs, "CRASH L") != nullptr && find (drs, "CRASH L")->articulations.size() == 2 && find (drs, "CRASH R") != nullptr, "crashes");
    CHECK (find (drs, "RIDE") != nullptr && find (drs, "RIDE")->articulations.size() == 2, "ride");

    // Main articulation of the snare is the GM snare note, label without the piece word
    if (snare != nullptr)
    {
        KitInfo info = make ({ { "Snare", 38 }, { "Snare_rim", 37 } });
        const auto pieces = buildDrumPieces (info);
        CHECK (getArticulationLabel (pieces[0], info.articulations[1]) == "RIM", "label");
        CHECK (info.articulations[(size_t) pieces[0].primary].notes[0] == 38, "primary");
    }

    // Unnamed SFZ instruments fall back to the GM map
    const auto gm = buildDrumPieces (make ({ { "Note 36 (C2)", 36 }, { "Note 38 (D2)", 38 }, { "Note 42 (F#2)", 42 },
                                             { "Note 46 (A#2)", 46 }, { "Note 49 (C#3)", 49 }, { "Note 51 (D#3)", 51 } }));
    CHECK (gm.size() == 5 && find (gm, "HI-HAT") != nullptr && find (gm, "HI-HAT")->articulations.size() == 2, "GM fallback");

    // Pieces sit inside the view
    for (auto& p : drs)
        CHECK (p.centre.x > 0.0f && p.centre.x < 1.0f && p.centre.y > 0.0f && p.centre.y < 1.0f, "%s outside", p.label.toRawUTF8());
}

static void testKitLibrary (const juce::File& dir)
{
    std::printf ("[library] scan, variants, default kit, installer\n");

    const auto lib = dir.getChildFile ("Kits");
    auto write = [] (const juce::File& f, const juce::String& text) { f.getParentDirectory().createDirectory(); f.replaceWithText (text); };

    write (lib.getChildFile ("AcmeKit/AcmeKit_full.xml"), "<?xml version=\"1.0\"?>\n<drumkit name=\"Acme\"></drumkit>");
    write (lib.getChildFile ("AcmeKit/AcmeKit_basic.xml"), "<?xml version=\"1.0\"?>\n<drumkit name=\"Acme\"></drumkit>");
    write (lib.getChildFile ("AcmeKit/Midimap_full.xml"), "<midimap></midimap>");
    write (lib.getChildFile ("AcmeKit/Kick/Kick.xml"), "<instrument></instrument>");
    write (lib.getChildFile ("Brushy/brushes.sfz"), "<region> sample=a.wav");
    // GitHub archive layout: deep folders, per-mic files under Multi/ are not kits
    const auto naked = lib.getChildFile ("Naked/Repo-abc123/Author/Naked");
    write (naked.getChildFile ("Stereo/Naked.sfz"), "<region> sample=a.wav");
    write (naked.getChildFile ("Stereo/Naked OH.sfz"), "<region> sample=a.wav");
    write (naked.getChildFile ("Multi/Kick In.sfz"), "<region> sample=a.wav");
    write (lib.getChildFile (".downloads/partial.zip"), "x");

    const auto kits = KitLibrary::scan (lib);
    juce::StringArray names;
    for (auto& k : kits) names.add (k.name + "/" + k.variant + "/" + k.format);
    std::printf ("  %s\n", names.joinIntoString ("  ").toRawUTF8());

    CHECK (kits.size() == 5, "%d kits", (int) kits.size());
    CHECK (names.contains ("Naked/main/SFZ") && names.contains ("Naked/OH/SFZ"), "deep SFZ variants");
    {
        std::vector<LibraryKit> nakedOnly;
        for (auto& k : kits)
            if (k.name == "Naked")
                nakedOnly.push_back (k);
        CHECK (KitLibrary::chooseDefault (nakedOnly).getFileName() == "Naked.sfz", "main SFZ is the default");
    }
    CHECK (names.contains ("AcmeKit/full/DrumGizmo") && names.contains ("AcmeKit/basic/DrumGizmo"), "variants");
    CHECK (names.contains ("Brushy//SFZ"), "single SFZ kit has no variant");
    CHECK (KitLibrary::chooseDefault (kits).getFileName() == "AcmeKit_full.xml", "default = full DrumGizmo variant");
    {
        const auto groups = KitLibrary::group (kits);
        CHECK (groups.size() == 3, "%d groups (one per kit folder)", (int) groups.size());
        CHECK (groups[0].name == "AcmeKit" && groups[0].variants.size() == 2 && groups[0].variants[0].variant == "full"
                   && groups[0].defaultFile == groups[0].variants[0].file && groups[0].format == "DrumGizmo",
               "AcmeKit grouped, full first");
        CHECK (groups[1].name == "Brushy" && groups[1].variants.size() == 1, "single kit group");
        CHECK (groups[2].name == "Naked" && groups[2].variants[0].variant == "main" && groups[2].indexOf (groups[2].variants[1].file) == 1
                   && groups[2].indexOf (juce::File ("/nope")) == -1,
               "Naked grouped, main first");
    }
    CHECK (KitLibrary::isInstalled ("AcmeKit", lib) && ! KitLibrary::isInstalled ("Nope", lib), "installed check");
    CHECK (KitLibrary::scan (dir.getChildFile ("missing")).empty(), "missing folder");

    // Catalog sanity
    for (auto& k : getKitCatalog())
        CHECK (juce::String (k.url).startsWith ("https://") && juce::String (k.md5).length() == 32 && k.downloadBytes > 0, "%s", k.id);

    // Real download + install of the smallest kit, only when asked (network, writes to ~/Music)
    if (juce::SystemStats::getEnvironmentVariable ("KUMDRUMS_INSTALL_TEST", {}).isNotEmpty())
    {
        const CatalogKit* small = nullptr;
        for (auto& k : getKitCatalog())
            if (juce::String (k.id) == "SommerhackKit")
                small = &k;

        KitInstaller installer;
        juce::File installed;
        installer.onInstalled = [&] (const juce::File& f) { installed = f; };
        CHECK (installer.install (*small), "install starts");

        for (int i = 0; i < 1200 && (installer.isBusy() || installer.getStatus() == KitInstaller::Status::Downloading); ++i)
            juce::Thread::sleep (100);

        std::printf ("  install: %s -> %s\n", installer.getMessage().toRawUTF8(), installed.getFullPathName().toRawUTF8());
        CHECK (installer.getStatus() == KitInstaller::Status::Done, "installed (%s)", installer.getMessage().toRawUTF8());
        CHECK (installed.existsAsFile(), "kit file found after install");

        if (installed.existsAsFile())
        {
            auto parsed = parseKitFile (installed);
            CHECK (parsed.ok() && ! parsed.kit->instruments.empty(), "installed kit parses: %s", parsed.error.toRawUTF8());
        }
    }
}

void runProcessorTests (const juce::File& dir)
{
    testDrumPieces();
    testKitLibrary (dir.getChildFile ("library"));

    std::printf ("[plugin] buses, kit loading, routing, state\n");
    dir.createDirectory();

    writeDcWav (dir.getChildFile ("samples/kick.wav"), 0.5f);
    writeDcWav (dir.getChildFile ("samples/oh.wav"), 0.2f);
    writeDcWav (dir.getChildFile ("samples/room.wav"), 0.1f);

    const auto kitFile = dir.getChildFile ("kit.sfz");
    kitFile.replaceWithText ("<global> amp_veltrack=0\n"
                             "<region> sample=samples/kick.wav key=36\n"
                             "<region> sample=samples/oh.wav key=38 output=1\n"
                             "<region> sample=samples/room.wav key=40 output=2\n");

    auto pHeap = std::make_unique<KumDrumsAudioProcessor>();   // ~840 KB: too big for a 1 MB Windows stack
    auto& p = *pHeap;

    // Defaults for a real session: Superior Drummer 3 map, master -6 dB
    CHECK (p.getMidiMapPreset() == (int) MidiMapPreset::SuperiorDrummer3, "default MIDI map");
    CHECK (std::abs (p.getParameters().getRawParameterValue (ParamID::master)->load() + 6.0f) < 0.01f, "default master");

    // Drum sound parameters: one set per piece channel, neutral by default
    for (int c = 0; c < numChannels; ++c)
    {
        auto& st = p.getParameters();
        auto* tune = st.getRawParameterValue (PieceControls::id (c, PieceControls::tune));
        auto* volume = st.getRawParameterValue (PieceControls::id (c, PieceControls::volume));
        auto* decay = st.getRawParameterValue (PieceControls::id (c, PieceControls::decay));
        CHECK (tune != nullptr && volume != nullptr && decay != nullptr, "piece %d params", c);
        if (tune != nullptr && volume != nullptr && decay != nullptr)
            CHECK (std::abs (tune->load()) < 1.0e-3f && std::abs (volume->load()) < 1.0e-3f && std::abs (decay->load() - 100.0f) < 1.0e-3f,
                   "piece %d defaults: %f %f %f", c, tune->load(), volume->load(), decay->load());
    }
    CHECK (PieceControls::decayPercentToSeconds (100.0f) == 0.0f, "decay 100%% = natural");
    CHECK (std::abs (PieceControls::decayPercentToSeconds (0.0f) - 0.05f) < 1.0e-6f, "decay 0%% = 50 ms");
    CHECK (std::abs (PieceControls::decayPercentToSeconds (50.0f) - 0.05f * std::sqrt (80.0f)) < 1.0e-4f, "decay 50%%");

    // The routing checks below use exact levels and the kit's own notes
    setParam (p, ParamID::master, 0.0f);
    setParam (p, ParamID::midiMap, 0.0f);

    // Layouts
    CHECK (p.getBusCount (false) == 3 && p.getTotalNumOutputChannels() == 2, "aux buses start disabled");
    auto mono = p.getBusesLayout();
    mono.outputBuses.getReference (0) = juce::AudioChannelSet::mono();
    CHECK (! p.checkBusesLayoutSupported (mono), "mono main rejected");
    CHECK (setAuxBuses (p, true) && p.getTotalNumOutputChannels() == 6, "3 stereo buses");

    p.prepareToPlay (48000.0, 512);
    p.loadKit (kitFile);
    CHECK (p.getKitLoader().waitUntilFinished (5000), "loader timed out");
    CHECK (p.getKitLoader().getStatus() == KitLoader::Status::Ready, "%s", p.getKitLoader().getStatusText().toRawUTF8());

    // Multi-out: each hit on its own bus
    auto out = processHits (p, 512, { { 0, 36 }, { 0, 38 }, { 0, 40 } });
    CHECK (near (out.getSample (0, 100), 0.5f) && near (out.getSample (1, 100), 0.5f), "Direct %f", out.getSample (0, 100));
    CHECK (near (out.getSample (2, 100), 0.2f) && near (out.getSample (3, 100), 0.2f), "Overheads %f", out.getSample (2, 100));
    CHECK (near (out.getSample (4, 100), 0.1f) && near (out.getSample (5, 100), 0.1f), "Room %f", out.getSample (4, 100));

    // "Mix to main" folds everything into Direct
    setParam (p, ParamID::mixToMain, 1.0f);
    out = processHits (p, 512, { { 0, 36 }, { 0, 38 }, { 0, 40 } });
    // Previous hits are still ringing (9600-frame files): 2 x (0.5 + 0.2 + 0.1)
    CHECK (near (out.getSample (0, 100), 1.6f) && out.getMagnitude (2, 0, 512) == 0.0f, "mix to main %f", out.getSample (0, 100));
    setParam (p, ParamID::mixToMain, 0.0f);

    // Stereo-only host: aux buses disabled -> folded into Direct
    p.releaseResources();
    CHECK (setAuxBuses (p, false) && p.getTotalNumOutputChannels() == 2, "back to stereo");
    p.prepareToPlay (48000.0, 512);
    out = processHits (p, 512, { { 0, 36 }, { 0, 38 }, { 0, 40 } });
    CHECK (near (out.getSample (0, 100), 0.8f), "folded %f", out.getSample (0, 100));

    // Bus gain: Direct -6 dB (after the 20 ms smoothing)
    p.releaseResources();
    setAuxBuses (p, true);
    p.prepareToPlay (48000.0, 512);
    setParam (p, ParamID::direct, -6.0f);
    processHits (p, 512, {});
    processHits (p, 1024, {});
    out = processHits (p, 512, { { 0, 36 } });
    CHECK (near (out.getSample (0, 100), 0.5f * juce::Decibels::decibelsToGain (-6.0f)), "Direct -6 dB %f", out.getSample (0, 100));
    CHECK (out.getMagnitude (2, 0, 512) == 0.0f, "-6 dB on Direct only");
    setParam (p, ParamID::direct, 0.0f);

    // Host block larger than prepared, with a note late in the block
    p.releaseResources();
    p.prepareToPlay (48000.0, 512);
    out = processHits (p, 2048, { { 1500, 40 } });
    CHECK (out.getSample (4, 1499) == 0.0f && near (out.getSample (4, 1500), 0.1f), "sample-accurate in oversized block");

    // State: kit path + parameters survive
    setParam (p, ParamID::room, -12.0f);
    juce::MemoryBlock state;
    p.getStateInformation (state);

    auto restoredHeap = std::make_unique<KumDrumsAudioProcessor>();   // ~840 KB: too big for a 1 MB Windows stack
    auto& restored = *restoredHeap;
    restored.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (restored.getKitFile() == kitFile, "kit path restored");
    CHECK (restored.getKitLoader().waitUntilFinished (5000)
           && restored.getKitLoader().getStatus() == KitLoader::Status::Ready, "restored kit loads");
    CHECK (near (restored.getParameters().getRawParameterValue (ParamID::room)->load(), -12.0f), "param restored");

    // Kit builder: pieces from another kit are saved with the session; loading a kit clears them
    {
        const auto other = dir.getChildFile ("other.sfz");
        writeDcWav (dir.getChildFile ("samples/kick2.wav"), 0.2f);
        other.replaceWithText ("<group> group_label=Kick amp_veltrack=0\n<region> sample=samples/kick2.wav key=36\n");

        p.setKitPiece (KickSlot, other);
        CHECK (p.getKitRecipe().pieces[KickSlot] == other && p.getKitRecipe().base == kitFile, "piece set");
        CHECK (p.getKitLoader().waitUntilFinished (5000) && p.getKitLoader().getStatus() == KitLoader::Status::Ready,
               "%s", p.getKitLoader().getStatusText().toRawUTF8());
        CHECK (p.getKitInfo().name.contains ("kick other"), "merged kit: %s", p.getKitInfo().name.toRawUTF8());

        auto hit = processHits (p, 512, { { 0, 36 } });
        CHECK (near (hit.getSample (0, 100), 0.2f), "kick now from the other kit (%f)", hit.getSample (0, 100));

        juce::MemoryBlock withPieces;
        p.getStateInformation (withPieces);
        auto againHeap = std::make_unique<KumDrumsAudioProcessor>();   // ~840 KB: too big for a 1 MB Windows stack
        auto& again = *againHeap;
        again.setStateInformation (withPieces.getData(), (int) withPieces.getSize());
        CHECK (again.getKitRecipe() == p.getKitRecipe(), "pieces restored");
        CHECK (again.getKitLoader().waitUntilFinished (5000) && again.getKitInfo().name.contains ("kick other"), "restored merged kit loads");

        p.setKitPiece (KickSlot, {});
        CHECK (! p.getKitRecipe().hasCustomPieces(), "piece back to the base kit");
        p.setKitPiece (SnareSlot, other);
        p.loadKit (kitFile);
        CHECK (! p.getKitRecipe().hasCustomPieces(), "loading a kit clears the pieces");
        p.getKitLoader().waitUntilFinished (5000);
        processHits (p, 48000, {});   // let the merged kit's hits ring out
    }

    // Boost and synth layer parameters
    for (int c = 0; c < numChannels; ++c)
    {
        const bool reinforced = c == KickChannel || c == SnareChannel;
        auto& st = p.getParameters();
        CHECK (st.getRawParameterValue (PieceControls::id (c, PieceControls::boost)) != nullptr, "boost %d", c);
        CHECK ((st.getRawParameterValue (PieceControls::id (c, PieceControls::attack)) != nullptr) == reinforced, "layers %d", c);
    }

    // GUI-triggered notes: sound, hit counter and bus meter
    {
        const int ohInstrument = 1;   // second region of the kit (note 38, output=1)
        const auto before = p.getInstrumentHitCount (ohInstrument);
        p.consumeBusPeak (1);
        p.triggerInstrument (ohInstrument, 99);
        out = processHits (p, 512, {});
        CHECK (p.getInstrumentHitCount (ohInstrument) == before + 1 && p.getInstrumentHitVelocity (ohInstrument) == 99, "hit counter");
        CHECK (near (out.getSample (2, 100), 0.2f), "UI note plays on OH %f", out.getSample (2, 100));
        CHECK (p.consumeBusPeak (1) > 0.19f && p.consumeBusPeak (1) == 0.0f, "meter peak then reset");
        CHECK (p.getKitInfo().articulations.size() == 3 && p.getKitInfoVersion() > 0, "kit info");
    }

    // Per-piece channel strips (kick = channel 0; its close mic goes through the strip)
    {
        auto set = [&] (int ch, const char* name, float v) { setParam (p, ChannelParamIds::id (ch, name).toRawUTF8(), v); };
        // Let previous hits (9600-frame files) finish and parameter smoothing settle
        auto settle = [&] { for (int i = 0; i < 4; ++i) processHits (p, 4096, {}); };
        auto kickDirect = [&]
        {
            auto o = processHits (p, 1024, { { 0, 36 } });
            return std::make_pair (o.getSample (0, 600), o.getSample (2, 600));
        };

        p.releaseResources();
        p.prepareToPlay (48000.0, 512);
        CHECK (p.getKitInfo().articulations[0].channel == KickChannel, "kick on the Kick channel");

        set (KickChannel, ChannelParamIds::level, -6.0f);
        settle();
        auto [direct, oh] = kickDirect();
        CHECK (near (direct, 0.5f * juce::Decibels::decibelsToGain (-6.0f)), "channel level -6 dB: %f", direct);
        CHECK (oh == 0.0f, "OH untouched");
        set (KickChannel, ChannelParamIds::level, 0.0f);

        set (KickChannel, ChannelParamIds::mute, 1.0f);
        settle();
        CHECK (std::abs (kickDirect().first) < 1.0e-4f, "mute");
        set (KickChannel, ChannelParamIds::mute, 0.0f);

        set (SnareChannel, ChannelParamIds::solo, 1.0f);
        settle();
        CHECK (std::abs (kickDirect().first) < 1.0e-4f, "solo on another channel silences the kick");
        set (SnareChannel, ChannelParamIds::solo, 0.0f);

        // Mute / solo act on the whole drum: the snare (note 38) only has an overhead mic here
        const int snareChannel = p.getKitInfo().articulations[1].channel;
        CHECK (snareChannel == SnareChannel, "note 38 on the Snare channel (%d)", snareChannel);
        auto snareOh = [&] { return processHits (p, 1024, { { 0, 38 } }).getSample (2, 600); };
        settle();
        CHECK (near (snareOh(), 0.2f), "snare on OH");

        set (KickChannel, ChannelParamIds::solo, 1.0f);
        settle();
        CHECK (std::abs (snareOh()) < 1.0e-4f, "kick solo silences the snare in the overheads");
        CHECK (near (kickDirect().first, 0.5f), "soloed kick still plays");
        set (KickChannel, ChannelParamIds::solo, 0.0f);

        set (SnareChannel, ChannelParamIds::mute, 1.0f);
        settle();
        CHECK (std::abs (snareOh()) < 1.0e-4f, "snare mute silences its overheads");
        set (SnareChannel, ChannelParamIds::mute, 0.0f);
        settle();
        CHECK (near (snareOh(), 0.2f), "snare back on OH");

        // Overheads into the reverb
        setParam (p, ReverbParamIds::sendOh, 0.0f);
        settle();
        auto ohWet = processHits (p, 8192, { { 0, 38 } });
        CHECK (ohWet.getMagnitude (0, 2000, 6000) > 1.0e-3f, "OH send reaches the reverb (on Direct)");
        setParam (p, ReverbParamIds::sendOh, -60.0f);
        p.releaseResources();          // drop the reverb tail before the next measurements
        p.prepareToPlay (48000.0, 512);

        set (KickChannel, ChannelParamIds::compThreshold, -30.0f);
        set (KickChannel, ChannelParamIds::compRatio, 10.0f);
        set (KickChannel, ChannelParamIds::compAttack, 0.1f);
        set (KickChannel, ChannelParamIds::compOn, 1.0f);
        settle();
        const float compressed = kickDirect().first;
        CHECK (compressed < 0.1f && compressed > 0.0f, "compressor pulls 0.5 down: %f", compressed);
        CHECK (p.getChannelGainReductionDb (KickChannel) < -10.0f, "gain reduction %f", p.getChannelGainReductionDb (KickChannel));
        set (KickChannel, ChannelParamIds::compOn, 0.0f);

        set (KickChannel, ChannelParamIds::satDrive, 12.0f);
        set (KickChannel, ChannelParamIds::satOn, 1.0f);
        settle();
        const float saturated = kickDirect().first;
        CHECK (saturated < 0.25f && saturated > 0.2f, "saturator bends 0.5 to tanh(2)/4 = %f", saturated);
        set (KickChannel, ChannelParamIds::satOn, 0.0f);

        settle();
        auto dry = processHits (p, 8192, { { 0, 36 } });
        set (KickChannel, ChannelParamIds::send, 0.0f);
        settle();
        auto wet = processHits (p, 8192, { { 0, 36 } });
        CHECK (wet.getRMSLevel (0, 6000, 2000) > dry.getRMSLevel (0, 6000, 2000) + 0.001f, "reverb tail after the hit");
        set (KickChannel, ChannelParamIds::send, -60.0f);
        CHECK (p.consumeChannelPeak (KickChannel) > 0.0f, "channel meter");
    }

    // Master bus on the main output (aux buses on: OH has its own output)
    {
        std::printf ("[processor] master bus: fader after the effects, limiter, parallel comp, multi-out\n");
        auto settle = [&] { for (int i = 0; i < 4; ++i) processHits (p, 4096, {}); };
        p.releaseResources();
        p.prepareToPlay (48000.0, 512);
        auto hit = [&] (int note) { return processHits (p, 1024, { { 0, note } }); };

        setParam (p, ParamID::master, -6.0f);
        settle();
        auto o = hit (36);
        const float minus6 = juce::Decibels::decibelsToGain (-6.0f);
        CHECK (near (o.getSample (0, 600), 0.5f * minus6), "master -6 dB on main: %f", o.getSample (0, 600));
        o = hit (38);
        CHECK (near (o.getSample (2, 600), 0.2f * minus6), "master -6 dB on the OH output too: %f", o.getSample (2, 600));
        setParam (p, ParamID::master, 0.0f);

        // Limiter: kick at 0.5 against a -12 dB ceiling
        setParam (p, MasterParamIds::limitCeiling, -12.0f);
        setParam (p, MasterParamIds::limitOn, 1.0f);
        settle();
        o = hit (36);
        const float ceiling = juce::Decibels::decibelsToGain (-12.0f);
        CHECK (o.getMagnitude (0, 0, 1024) <= ceiling + 1.0e-5f, "limiter holds the ceiling (%f)", o.getMagnitude (0, 0, 1024));
        CHECK (o.getSample (0, 800) > ceiling * 0.9f, "limited, not muted (%f)", o.getSample (0, 800));
        CHECK (p.getMasterLimitReductionDb() < -5.0f, "limiter reduction %f", p.getMasterLimitReductionDb());
        setParam (p, MasterParamIds::limitOn, 0.0f);

        // Bus compressor: hard settings pull it down; MIX 0 is the dry signal
        setParam (p, MasterParamIds::compThreshold, -30.0f);
        setParam (p, MasterParamIds::compRatio, 10.0f);
        setParam (p, MasterParamIds::compAttack, 0.1f);
        setParam (p, MasterParamIds::compOn, 1.0f);
        settle();
        o = hit (36);
        CHECK (o.getSample (0, 600) < 0.15f, "bus comp pulls 0.5 down: %f", o.getSample (0, 600));
        CHECK (p.getMasterCompReductionDb() < -10.0f, "bus comp reduction %f", p.getMasterCompReductionDb());
        setParam (p, MasterParamIds::compMix, 0.0f);
        settle();
        o = hit (36);
        CHECK (near (o.getSample (0, 600), 0.5f), "MIX 0 = dry: %f", o.getSample (0, 600));
        setParam (p, MasterParamIds::compMix, 100.0f);
        setParam (p, MasterParamIds::compOn, 0.0f);

        // EQ: +12 dB low shelf lifts a DC-like 0.5 by ~4x
        setParam (p, MasterParamIds::low, 12.0f);
        settle();
        o = hit (36);
        CHECK (o.getSample (0, 900) > 1.0f, "low shelf boost: %f", o.getSample (0, 900));
        setParam (p, MasterParamIds::low, 0.0f);
        settle();
        CHECK (near (hit (36).getSample (0, 600), 0.5f), "flat again");
        CHECK (p.consumeMasterPeak() > 0.0f, "master meter");
    }

    // Gate, transient shaper, room bus processing, mix presets
    {
        std::printf ("[processor] gate, transient shaper, room bus compressor, mix presets\n");
        auto settle = [&] { for (int i = 0; i < 6; ++i) processHits (p, 4096, {}); };
        auto set = [&] (int ch, const char* name, float v) { setParam (p, ChannelParamIds::id (ch, name).toRawUTF8(), v); };
        p.releaseResources();
        p.prepareToPlay (48000.0, 512);

        // Gate: the kick (0.5) stays under a -3 dB threshold -> closes after the 20 ms hold
        set (KickChannel, ChannelParamIds::gateThreshold, -3.0f);
        set (KickChannel, ChannelParamIds::gateRelease, 5.0f);
        set (KickChannel, ChannelParamIds::gateOn, 1.0f);
        settle();
        auto o = processHits (p, 4096, { { 0, 36 } });
        CHECK (std::abs (o.getSample (0, 3000)) < 1.0e-3f, "gate closed under the threshold (%f)", o.getSample (0, 3000));
        CHECK (p.getChannelGateGain (KickChannel) < 0.01f, "gate gain closed");
        set (KickChannel, ChannelParamIds::gateThreshold, -20.0f);
        settle();
        o = processHits (p, 4096, { { 0, 36 } });
        CHECK (near (o.getSample (0, 3000), 0.5f), "gate open above the threshold (%f)", o.getSample (0, 3000));
        set (KickChannel, ChannelParamIds::gateOn, 0.0f);

        // Transient shaper on a 0.5 step: attack up, then sustain down
        set (KickChannel, ChannelParamIds::transAttack, 100.0f);
        set (KickChannel, ChannelParamIds::transSustain, -100.0f);
        settle();
        o = processHits (p, 8192, { { 0, 36 } });
        CHECK (o.getSample (0, 20) > 0.8f, "attack boosted (%f)", o.getSample (0, 20));
        CHECK (o.getSample (0, 6000) < o.getSample (0, 20), "boost fades as the slow envelope catches up");
        set (KickChannel, ChannelParamIds::transAttack, 0.0f);
        set (KickChannel, ChannelParamIds::transSustain, 0.0f);

        // Sustain on a decaying hit (DSP alone): -100 shortens the tail, +100 lengthens it
        {
            auto tailAt = [] (float sustain)
            {
                dsp::TransientShaper t;
                t.prepare (48000.0);
                t.setParameters (0.0f, sustain);
                std::vector<float> l (24000), r (24000);
                for (size_t i = 0; i < l.size(); ++i)
                    l[i] = r[i] = (float) std::exp (-(double) i / 4800.0);   // 100 ms decay
                t.process (l.data(), r.data(), (int) l.size());
                return l[9600];
            };
            const float natural = (float) std::exp (-2.0);
            CHECK (tailAt (-1.0f) < natural * 0.5f && tailAt (1.0f) > natural * 1.5f, "sustain cut %f / boost %f vs %f",
                   tailAt (-1.0f), tailAt (1.0f), natural);
        }

        // Room bus (note 40 = 0.1 on the room output): crushed, MIX 0 = dry, HPF removes DC
        const auto room = [&] (const char* name, float v) { setParam (p, BusProcessor::id (1, name).toRawUTF8(), v); };
        setParam (p, ParamID::room, 0.0f);   // the state test left it at -12 dB
        room (BusProcessor::compThreshold, -40.0f);
        room (BusProcessor::compRatio, 20.0f);
        room (BusProcessor::compAttack, 0.1f);
        room (BusProcessor::compOn, 1.0f);
        settle();
        o = processHits (p, 1024, { { 0, 40 } });
        CHECK (o.getSample (4, 800) < 0.02f && o.getSample (4, 800) > 0.0f, "room compressed (%f)", o.getSample (4, 800));
        CHECK (p.getBusGainReductionDb (1) < -10.0f, "room GR %f", p.getBusGainReductionDb (1));
        CHECK (near (o.getSample (2, 800), 0.0f), "overheads untouched");
        room (BusProcessor::compMix, 0.0f);
        settle();
        o = processHits (p, 1024, { { 0, 40 } });
        CHECK (near (o.getSample (4, 800), 0.1f), "room MIX 0 = dry (%f)", o.getSample (4, 800));
        room (BusProcessor::compOn, 0.0f);
        room (BusProcessor::compMix, 100.0f);
        room (BusProcessor::hpf, 1000.0f);
        settle();
        o = processHits (p, 4096, { { 0, 40 } });
        CHECK (std::abs (o.getSample (4, 3000)) < 0.005f, "room HPF (%f)", o.getSample (4, 3000));
        room (BusProcessor::hpf, 20.0f);

        // Parametric EQ (DSP): a +12 dB bell at 1 kHz, listen isolates the band region
        {
            auto& eq = p.getChannelEq (SnareChannel);
            auto setEq = [&] (int band, ParametricEq::BandParam prm, float v) { setParam (p, ParametricEq::paramId (SnareChannel, band, prm).toRawUTF8(), v); };
            setEq (2, ParametricEq::BandType, (float) dsp::EqBandType::Bell);
            setEq (2, ParametricEq::BandFreq, 1000.0f);
            setEq (2, ParametricEq::BandGain, 12.0f);
            setEq (2, ParametricEq::BandQ, 2.0f);
            setEq (2, ParametricEq::BandOn, 1.0f);

            ParametricEq test;   // same parameters, own state
            test.bind (p.getParameters(), SnareChannel);
            test.prepare (48000.0, 4800);
            auto level = [&] (float hz)
            {
                std::vector<float> l (4800), r (4800);
                float peak = 0.0f;
                for (int block = 0; block < 4; ++block)
                {
                    for (int i = 0; i < 4800; ++i)
                        l[(size_t) i] = r[(size_t) i] = 0.1f * std::sin (2.0f * juce::MathConstants<float>::pi * hz * (float) (block * 4800 + i) / 48000.0f);
                    test.process (l.data(), r.data(), 4800);
                }
                for (auto v : l) peak = std::max (peak, std::abs (v));
                return juce::Decibels::gainToDecibels (peak / 0.1f);
            };
            CHECK (std::abs (level (1000.0f) - 12.0f) < 0.5f && std::abs (level (100.0f)) < 0.5f, "bell: %f dB at 1k, %f at 100 Hz",
                   level (1000.0f), level (100.0f));

            test.setListenBand (2);
            CHECK (std::abs (level (1000.0f)) < 0.5f && level (100.0f) < -15.0f && level (8000.0f) < -15.0f,
                   "listen: 1k passes (%f), 100 Hz (%f) and 8k (%f) out", level (1000.0f), level (100.0f), level (8000.0f));
            test.setListenBand (-1);
            CHECK (std::abs (level (1000.0f) - 12.0f) < 0.5f, "listen off: EQ again");

            // Response the display draws = what runs
            CHECK (std::abs (dsp::eqBandMagnitudeDb (eq.getBand (2), 48000.0, 1000.0f) - 12.0f) < 0.1f, "display curve");

            // Through the plugin: listening on the snare silences the kick, the overheads and the room
            eq.setListenBand (2);
            settle();
            o = processHits (p, 4096, { { 0, 36 }, { 0, 38 }, { 0, 40 } });
            CHECK (o.getMagnitude (0, 2000, 2000) < 1.0e-3f, "kick silent while listening (%f)", o.getMagnitude (0, 2000, 2000));
            CHECK (o.getMagnitude (2, 0, 4096) < 1.0e-4f && o.getMagnitude (4, 0, 4096) < 1.0e-4f, "overheads and room silent");
            CHECK (p.getChannelEq (KickChannel).getListenBand() < 0, "only the snare listens");
            eq.setListenBand (-1);
            settle();
            o = processHits (p, 4096, { { 0, 36 } });
            CHECK (near (o.getSample (0, 2000), 0.5f), "kick back after listening (%f)", o.getSample (0, 2000));
            setEq (2, ParametricEq::BandOn, 0.0f);
        }

        // Presets: every id exists; a preset sets its values, resets the rest, leaves tune and the map alone
        for (auto& preset : getMixPresets())
            for (auto& [id, value] : preset.values)
                CHECK (p.getParameters().getParameter (id) != nullptr, "%s: unknown parameter %s", preset.name.toRawUTF8(), id.toRawUTF8());

        auto value = [&] (const juce::String& id) { return p.getParameters().getRawParameterValue (id)->load(); };
        setParam (p, PieceControls::id (KickChannel, PieceControls::tune).toRawUTF8(), 3.0f);
        set (HiHatChannel, ChannelParamIds::level, -10.0f);
        const float map = value (ParamID::midiMap);

        CHECK (applyMixPreset (p.getParameters(), 1), "apply");
        CHECK (value (BusProcessor::id (1, BusProcessor::compOn)) > 0.5f && value (ChannelParamIds::id (KickChannel, ChannelParamIds::gateOn)) > 0.5f
                   && std::abs (value (PieceControls::id (KickChannel, PieceControls::boost)) - 80.0f) < 0.1f
                   && value (MasterParamIds::limitOn) > 0.5f,
               "modern metal values");
        CHECK (std::abs (value (ChannelParamIds::id (HiHatChannel, ChannelParamIds::level))) < 0.01f, "unlisted params reset");
        CHECK (std::abs (value (PieceControls::id (KickChannel, PieceControls::tune)) - 3.0f) < 0.01f && value (ParamID::midiMap) == map,
               "tune and MIDI map kept");

        // Loud input through the preset never passes the limiter ceiling
        settle();
        o = processHits (p, 4096, { { 0, 36 }, { 0, 38 }, { 0, 40 }, { 100, 36 } });
        CHECK (o.getMagnitude (0, 0, 4096) <= juce::Decibels::decibelsToGain (-0.5f) + 1.0e-4f, "preset output under the ceiling (%f)",
               o.getMagnitude (0, 0, 4096));

        CHECK (applyMixPreset (p.getParameters(), 0), "clean");
        CHECK (value (BusProcessor::id (1, BusProcessor::compOn)) < 0.5f && value (PieceControls::id (KickChannel, PieceControls::boost)) < 0.01f
                   && value (MasterParamIds::limitOn) < 0.5f && std::abs (value (ParamID::master) + 6.0f) < 0.01f,
               "clean = defaults");
        CHECK (! applyMixPreset (p.getParameters(), 99), "bad index");
        setParam (p, PieceControls::id (KickChannel, PieceControls::tune).toRawUTF8(), 0.0f);
        setParam (p, ParamID::master, 0.0f);
        settle();
    }

    // A state saved before the SD3 default (no stateVersion, map = Kit) migrates to SD3
    {
        juce::MemoryBlock oldState;
        p.getStateInformation (oldState);
        auto xml = juce::AudioProcessor::getXmlFromBinary (oldState.getData(), (int) oldState.getSize());
        xml->removeAttribute ("stateVersion");
        juce::MemoryBlock legacy;
        juce::AudioProcessor::copyXmlToBinary (*xml, legacy);

        auto migratedHeap = std::make_unique<KumDrumsAudioProcessor>();   // ~840 KB: too big for a 1 MB Windows stack
        auto& migrated = *migratedHeap;
        migrated.setStateInformation (legacy.getData(), (int) legacy.getSize());
        CHECK (migrated.getMidiMapPreset() == (int) MidiMapPreset::SuperiorDrummer3, "legacy state -> SD3 map");
        migrated.getKitLoader().waitUntilFinished (5000);

        auto currentHeap = std::make_unique<KumDrumsAudioProcessor>();   // ~840 KB: too big for a 1 MB Windows stack
        auto& current = *currentHeap;
        current.setStateInformation (oldState.getData(), (int) oldState.getSize());
        CHECK (current.getMidiMapPreset() == (int) MidiMapPreset::Kit, "current state keeps the chosen map");
        current.getKitLoader().waitUntilFinished (5000);
    }

    // A note no map entry plays is counted as ignored (Kit map, note 39 is not in this kit)
    {
        const auto before = p.getIgnoredNoteCount (39);
        processHits (p, 256, { { 0, 39 } });
        CHECK (p.getIgnoredNoteCount (39) == before + 1, "ignored note counted");
    }

    // Bad kit path fails cleanly
    p.loadKit (dir.getChildFile ("nope.sfz"));
    p.getKitLoader().waitUntilFinished (5000);
    CHECK (p.getKitLoader().getStatus() == KitLoader::Status::Failed, "missing kit -> Failed");

    // Editor: builds, lays out and paints; optional snapshot for visual checks
    {
        p.loadKit (kitFile);
        p.getKitLoader().waitUntilFinished (5000);

        std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());   // reads loader state on creation
        CHECK (editor != nullptr && editor->getWidth() == 1320 && editor->getHeight() == 860, "editor");
        const auto snapshotPath = juce::SystemStats::getEnvironmentVariable ("KUMDRUMS_SNAPSHOT", {});

        if (snapshotPath.isNotEmpty() && editor != nullptr)
        {
            auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
            juce::FileOutputStream os { juce::File (snapshotPath) };
            os.setPosition (0);
            os.truncate();
            juce::PNGImageFormat().writeImageToStream (image, os);
        }
    }

    p.releaseResources();
}
