// Voice engine tests: routing, sample-accurate starts, chokes, polyphony,
// resampling and streaming through the full DrumEngine.

#include "Engine/DrumEngine.h"
#include "Parsing/IKitParser.h"
#include "Parsing/KitMerger.h"

#include "TestHarness.h"

#include <cmath>
#include <functional>

using namespace kumdrums;

namespace
{
    constexpr double hostRate = 48000.0;
    constexpr int blockSize = 256;

    juce::File writeWav (const juce::File& file, int channels, int frames, double rate,
                         const std::function<float (int, int)>& value)
    {
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::AudioBuffer<float> buffer (channels, frames);
        for (int ch = 0; ch < channels; ++ch)
            for (int i = 0; i < frames; ++i)
                buffer.setSample (ch, i, value (ch, i));

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}
                                                       .withSampleRate (rate)
                                                       .withNumChannels (channels)
                                                       .withBitsPerSample (32)
                                                       .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        if (writer != nullptr)
            writer->writeFromAudioSampleBuffer (buffer, 0, frames);
        return file;
    }

    float ramp (int i) { return (float) ((i * 7) % 65536) / 65536.0f - 0.5f; }

    /** Builds kits by hand: one instrument per note, one zone, one variant. */
    struct KitBuilder
    {
        std::unique_ptr<KitModel> kit = std::make_unique<KitModel>();

        explicit KitBuilder (int preloadFrames)
        {
            kit->samples = std::make_unique<SamplePool> (preloadFrames);
        }

        MicSample mic (const juce::File& f, Bus bus = Bus::Direct, float pan = 0.0f, int channel = 0, int numChannels = 0)
        {
            MicSample m;
            m.sourceId = kit->samples->add (f);
            m.bus = bus;
            m.pan = pan;
            m.sourceChannel = channel;
            m.numChannels = numChannels;
            return m;
        }

        Zone& add (int note, std::vector<MicSample> mics, int group = 0, std::vector<int> offBy = {},
                   bool groupChokesSelf = true, float velTrack = 0.0f)
        {
            Zone z;
            z.velTrack = velTrack;
            z.group = group;
            z.offBy = std::move (offBy);
            Variant v;
            v.mics = std::move (mics);
            z.variants.push_back (std::move (v));

            Instrument inst;
            inst.name = "Note " + juce::String (note);
            inst.groupChokesSelf = groupChokesSelf;
            inst.zones.push_back (std::move (z));

            kit->noteToInstrument[(size_t) note] = (int16_t) kit->instruments.size();
            kit->instruments.push_back (std::move (inst));
            return kit->instruments.back().zones.back();
        }

        std::unique_ptr<KitModel> build()
        {
            const auto result = kit->samples->loadAll();
            CHECK (result.errors.isEmpty(), "%s", result.errors.joinIntoString ("; ").toRawUTF8());
            return std::move (kit);
        }
    };

    struct Event { int position, note, velocity; bool cc123 = false; };

    /** Renders numSamples in blocks; returns 6 channels (Direct L/R, OH L/R, Room L/R). */
    juce::AudioBuffer<float> run (DrumEngine& engine, int numSamples, std::vector<Event> events,
                                  int sleepMsPerBlock = 0, std::function<void (int)> afterBlock = {})
    {
        juce::AudioBuffer<float> out (2 * numBuses, numSamples);
        out.clear();

        for (int start = 0; start < numSamples; start += blockSize)
        {
            const int n = juce::jmin (blockSize, numSamples - start);
            juce::MidiBuffer midi;

            for (auto& e : events)
                if (e.position >= start && e.position < start + n)
                    midi.addEvent (e.cc123 ? juce::MidiMessage::allNotesOff (1)
                                           : juce::MidiMessage::noteOn (1, e.note, (juce::uint8) e.velocity),
                                   e.position - start);

            BusOutputs buses;
            for (int b = 0; b < numBuses; ++b)
            {
                buses.left[(size_t) b]  = out.getWritePointer (2 * b) + start;
                buses.right[(size_t) b] = out.getWritePointer (2 * b + 1) + start;
            }

            engine.process (buses, midi, n);

            if (afterBlock)
                afterBlock (start + n);

            if (sleepMsPerBlock > 0)
                juce::Thread::sleep (sleepMsPerBlock);
        }

        return out;
    }

    bool near (float a, float b, float tol = 1.0e-5f) { return std::abs (a - b) <= tol; }

    EngineConfig smallConfig (int polyphony = 16, int fadeVoices = 8)
    {
        EngineConfig c;
        c.voices.maxPolyphony = polyphony;
        c.voices.fadeVoices = fadeVoices;
        return c;
    }
}

//==============================================================================
static void testRoutingAndTiming (const juce::File& dir)
{
    std::printf ("[voices] stereo + multi-mic routing, sample-accurate start, offset\n");

    KitBuilder kb (65536);
    const auto stereo = writeWav (dir.getChildFile ("stereo.wav"), 2, 1000, hostRate,
                                  [] (int ch, int) { return ch == 0 ? 0.5f : 0.25f; });
    const auto multi  = writeWav (dir.getChildFile ("multi.wav"), 3, 1000, hostRate,
                                  [] (int ch, int) { return 0.1f * (float) (ch + 1); });
    const auto ramped = writeWav (dir.getChildFile ("ramp.wav"), 1, 5000, hostRate, [] (int, int i) { return ramp (i); });

    kb.add (36, { kb.mic (stereo) });
    kb.add (38, { kb.mic (multi, Bus::Direct, 0.0f, 0, 1),
                  kb.mic (multi, Bus::Overheads, -1.0f, 1, 1),
                  kb.mic (multi, Bus::Room, 1.0f, 2, 1) });
    kb.add (40, { kb.mic (ramped, Bus::Direct, -1.0f) }).sampleOffset = 100;

    DrumEngine engine;
    engine.prepare (hostRate, blockSize, smallConfig());
    engine.setKit (kb.build());
    CHECK (engine.getKit()->samples->size() == 3, "multi-mic file registered once");

    // Stereo, starting mid-block at 300
    auto out = run (engine, 2048, { { 300, 36, 100 } });
    CHECK (out.getSample (0, 299) == 0.0f && out.getSample (0, 300) == 0.5f && out.getSample (1, 300) == 0.25f, "start at 300");
    CHECK (out.getSample (0, 1299) == 0.5f && out.getSample (0, 1300) == 0.0f, "ends after 1000 frames");
    CHECK (out.getMagnitude (2, 0, 2048) == 0.0f && out.getMagnitude (4, 0, 2048) == 0.0f, "nothing on OH/Room");

    // One 3-channel file, three mics, three buses
    engine.getVoices().allNotesOff (true);
    out = run (engine, 512, { { 0, 38, 100 } });
    const float centre = 0.1f * std::sqrt (0.5f);
    CHECK (near (out.getSample (0, 10), centre) && near (out.getSample (1, 10), centre), "mono centre -3 dB");
    CHECK (near (out.getSample (2, 10), 0.2f) && near (out.getSample (3, 10), 0.0f), "OH hard left");
    CHECK (near (out.getSample (4, 10), 0.0f) && near (out.getSample (5, 10), 0.3f), "Room hard right");

    // SFZ offset: playback starts at frame 100
    engine.getVoices().allNotesOff (true);
    out = run (engine, 512, { { 0, 40, 100 } });
    CHECK (near (out.getSample (0, 0), ramp (100)) && near (out.getSample (0, 50), ramp (150)), "sampleOffset");

    run (engine, 5000, {});
    CHECK (engine.getVoices().getNumActiveVoices() == 0, "all voices finished");
}

//==============================================================================
static void testChokes (const juce::File& dir)
{
    std::printf ("[voices] choke groups (SFZ and DrumGizmo semantics)\n");

    const auto open   = writeWav (dir.getChildFile ("open.wav"), 2, 48000, hostRate, [] (int, int) { return 0.3f; });
    const auto closed = writeWav (dir.getChildFile ("closed.wav"), 2, 48000, hostRate, [] (int, int) { return 0.1f; });

    // SFZ: open = group 1 off_by 2 (10 ms); closed = group 2. Open also self-chokes (off_by 1 on note 47).
    KitBuilder kb (65536);
    kb.add (46, { kb.mic (open) }, 1, { 2 }).offTimeMs = 10.0f;
    kb.add (42, { kb.mic (closed) }, 2);
    kb.add (47, { kb.mic (open) }, 3, { 3 }, true).offTimeMs = 10.0f;      // SFZ self-choke
    kb.add (48, { kb.mic (open) }, 4, { 4 }, false).offTimeMs = 10.0f;     // DrumGizmo: no self-choke

    DrumEngine engine;
    engine.prepare (hostRate, blockSize, smallConfig());
    engine.setKit (kb.build());

    auto out = run (engine, 4096, { { 0, 46, 100 }, { 1000, 42, 100 } });
    CHECK (near (out.getSample (0, 999), 0.3f), "open alone");
    CHECK (near (out.getSample (0, 1000), 0.4f), "closed starts, open still at full level");
    const float mid = out.getSample (0, 1240);
    CHECK (mid > 0.1f && mid < 0.4f, "fading at 5 ms (%f)", mid);
    CHECK (near (out.getSample (0, 1000 + 481), 0.1f), "open gone after 10 ms (%f)", out.getSample (0, 1481));
    CHECK (engine.getVoices().getNumActiveVoices() == 1, "only closed left");

    engine.getVoices().allNotesOff (true);

    out = run (engine, 4096, { { 0, 47, 100 }, { 1000, 47, 100 } });
    CHECK (near (out.getSample (0, 1600), 0.3f), "SFZ self-choke leaves one voice (%f)", out.getSample (0, 1600));

    engine.getVoices().allNotesOff (true);

    out = run (engine, 4096, { { 0, 48, 100 }, { 1000, 48, 100 } });
    CHECK (near (out.getSample (0, 1600), 0.6f), "DrumGizmo group doesn't choke itself (%f)", out.getSample (0, 1600));
    CHECK (engine.getVoices().getNumActiveVoices() == 2, "two voices");

    // CC 123 fades everything
    out = run (engine, 1024, { { 0, 123, 0, true } });
    CHECK (engine.getVoices().getNumActiveVoices() == 0, "all notes off");
}

//==============================================================================
static void testPolyphony (const juce::File& dir)
{
    std::printf ("[voices] global, zone and note polyphony + stealing\n");

    const auto longFile = writeWav (dir.getChildFile ("long.wav"), 2, 48000, hostRate, [] (int, int) { return 0.01f; });

    KitBuilder kb (65536);
    kb.add (36, { kb.mic (longFile) });
    kb.add (37, { kb.mic (longFile) }).polyphony = 1;
    kb.add (38, { kb.mic (longFile) });
    kb.kit->instruments.back().notePolyphony = 2;

    DrumEngine engine;
    engine.prepare (hostRate, blockSize, smallConfig (4, 2));
    engine.setKit (kb.build());
    auto& vm = engine.getVoices();
    CHECK (vm.getNumVoices() == 6, "4 + 2 fade voices");

    std::vector<Event> hits;
    for (int i = 0; i < 10; ++i)
        hits.push_back ({ i * blockSize, 36, 100 });

    int maxActive = 0;
    run (engine, 12 * blockSize, hits, 0, [&] (int) { maxActive = juce::jmax (maxActive, vm.getNumActiveVoices()); });
    CHECK (maxActive <= 6, "never more than the pool (%d)", maxActive);
    CHECK (vm.getNumActiveVoices() == 4, "settles at maxPolyphony (%d)", vm.getNumActiveVoices());

    vm.allNotesOff (true);
    run (engine, 2 * blockSize, { { 0, 37, 100 }, { 300, 37, 100 } });
    CHECK (vm.getNumActiveVoices() == 1, "zone polyphony=1 (%d)", vm.getNumActiveVoices());

    vm.allNotesOff (true);
    run (engine, 4 * blockSize, { { 0, 38, 100 }, { 256, 38, 100 }, { 512, 38, 100 } });
    CHECK (vm.getNumActiveVoices() == 2, "note_polyphony=2 (%d)", vm.getNumActiveVoices());
}

//==============================================================================
static void testVelocityAndResampling (const juce::File& dir)
{
    std::printf ("[voices] velocity gain, 24k/44.1k -> 48k resampling\n");

    const auto dc     = writeWav (dir.getChildFile ("dc.wav"), 2, 2000, hostRate, [] (int, int) { return 1.0f; });
    const auto sine24 = writeWav (dir.getChildFile ("sine24.wav"), 1, 2400, 24000.0,
                                  [] (int, int i) { return std::sin (2.0f * juce::MathConstants<float>::pi * 100.0f * (float) i / 24000.0f); });
    const auto dc441  = writeWav (dir.getChildFile ("dc441.wav"), 2, 4410, 44100.0, [] (int, int) { return 0.5f; });

    KitBuilder kb (65536);
    kb.add (36, { kb.mic (dc) }, 0, {}, true, 1.0f);   // SFZ-style quadratic velocity
    kb.add (38, { kb.mic (sine24, Bus::Direct, -1.0f) });
    kb.add (40, { kb.mic (dc441) });

    DrumEngine engine;
    engine.prepare (hostRate, blockSize, smallConfig());
    engine.setKit (kb.build());

    auto out = run (engine, 512, { { 0, 36, 64 } });
    const float expected = (64.0f / 127.0f) * (64.0f / 127.0f);
    CHECK (near (out.getSample (0, 10), expected), "velocity 64 -> %f (got %f)", expected, out.getSample (0, 10));

    // 2400 frames @ 24 kHz -> 4800 frames @ 48 kHz, same 100 Hz sine
    engine.getVoices().allNotesOff (true);
    out = run (engine, 6000, { { 0, 38, 100 } });
    float maxError = 0.0f;
    for (int i = 4; i < 4790; ++i)   // the first frames interpolate against the silence before x[0]
        maxError = juce::jmax (maxError, std::abs (out.getSample (0, i)
                                                   - std::sin (2.0f * juce::MathConstants<float>::pi * 100.0f * (float) i / 48000.0f)));
    CHECK (maxError < 1.0e-3f, "Hermite error %f", maxError);
    CHECK (out.getMagnitude (0, 4802, 6000 - 4802) == 0.0f, "ends at 2x length");

    // 4410 frames @ 44.1 kHz -> 4800 frames @ 48 kHz
    engine.getVoices().allNotesOff (true);
    out = run (engine, 6000, { { 0, 40, 100 } });
    int lastNonZero = -1;
    for (int i = 0; i < 6000; ++i)
        if (out.getSample (0, i) != 0.0f) lastNonZero = i;
    CHECK (std::abs (lastNonZero - 4799) <= 1, "44.1k length -> %d", lastNonZero + 1);
    CHECK (near (out.getSample (0, 2000), 0.5f), "DC preserved");
}

//==============================================================================
static void testStreamingThroughEngine (const juce::File& dir)
{
    std::printf ("[engine] long samples streamed from disk, bit-exact\n");

    const auto longRamp = writeWav (dir.getChildFile ("longramp.wav"), 2, 200000, hostRate,
                                    [] (int ch, int i) { return ch == 0 ? ramp (i) : -ramp (i); });

    KitBuilder kb (2048);   // tiny head: almost everything comes from disk
    kb.add (36, { kb.mic (longRamp) });

    DrumEngine engine;
    EngineConfig config = smallConfig();
    config.ringFrames = 8192;
    config.chunkFrames = 2048;
    engine.prepare (hostRate, blockSize, config);
    engine.setKit (kb.build());

    // ~5x real time
    const int total = 210000;
    auto out = run (engine, total, { { 0, 36, 100 } }, 1);

    int64_t mismatches = 0;
    for (int i = 0; i < 200000; ++i)
        if (out.getSample (0, i) != ramp (i) || out.getSample (1, i) != -ramp (i))
            ++mismatches;

    std::printf ("  streamed %.1f MB, underruns %llu, slots %d, ring memory %.1f MB\n",
                 (double) engine.getStreamer().getFramesRead() * 8.0 / (1024.0 * 1024.0),
                 (unsigned long long) engine.getStreamer().getUnderrunCount(),
                 engine.getStreamer().getConfig().numSlots,
                 (double) engine.getStreamBufferBytes() / (1024.0 * 1024.0));

    CHECK (mismatches == 0, "%lld mismatched samples", (long long) mismatches);
    CHECK (engine.getStreamer().getUnderrunCount() == 0, "underruns");
    CHECK (engine.getStreamer().getNumOpenStreams() == 0, "slots released");

    // Kit swap while voices play must be clean
    run (engine, 4096, { { 0, 36, 100 } });
    engine.setKit (nullptr);
    CHECK (engine.getStreamer().getNumOpenStreams() == 0 && engine.getVoices().getNumActiveVoices() == 0, "unload");
}

//==============================================================================

//==============================================================================
static void testSilenceChoke (const juce::File& dir)
{
    std::printf ("[voices] SFZ *silence region chokes without playing\n");

    writeWav (dir.getChildFile ("open.wav"), 1, 48000, hostRate, [] (int, int) { return 0.3f; });
    writeWav (dir.getChildFile ("pedal.wav"), 1, 48000, hostRate, [] (int, int) { return 0.1f; });
    dir.getChildFile ("hats.sfz").replaceWithText (
        "<group> key=46 group=1 off_by=2 off_mode=time off_time=0.01\n<region> sample=open.wav\n"
        "<group> key=44\n<region> sample=*silence group=2\n<region> sample=pedal.wav\n");

    auto parsed = parseKitFile (dir.getChildFile ("hats.sfz"));
    CHECK (parsed.ok(), "%s", parsed.error.toRawUTF8());
    if (! parsed.ok())
        return;

    CHECK (parsed.kit->samples->loadAll().errors.isEmpty(), "samples load");

    DrumEngine engine;
    engine.prepare (hostRate, blockSize, smallConfig());
    engine.setKit (std::move (parsed.kit));

    // Mono samples pan to the centre at -3 dB
    const float g = std::cos (juce::MathConstants<float>::pi * 0.25f);
    auto out = run (engine, 4096, { { 0, 46, 127 }, { 1000, 44, 127 } });
    CHECK (near (out.getSample (0, 999), 0.3f * g), "open alone (%f)", out.getSample (0, 999));
    CHECK (near (out.getSample (0, 2000), 0.1f * g), "open choked, only the pedal left (%f)", out.getSample (0, 2000));
    CHECK (engine.getVoices().getNumActiveVoices() == 1, "the silence zone took no voice");
}


//==============================================================================
static void testPieceSettings (const juce::File& dir)
{
    std::printf ("[voices] per-piece tune, volume and decay (every mic of the piece)\n");

    // Linear ramp: Hermite is exact on it, so pitched playback can be checked sample by sample
    const auto rampFile = writeWav (dir.getChildFile ("ramp.wav"), 1, 48000, hostRate, [] (int, int i) { return (float) i / 48000.0f; });
    const auto flat     = writeWav (dir.getChildFile ("flat.wav"), 1, 48000, hostRate, [] (int, int) { return 0.3f; });

    KitBuilder kb (65536);
    kb.add (38, { kb.mic (rampFile, Bus::Direct), kb.mic (rampFile, Bus::Overheads), kb.mic (rampFile, Bus::Room) });
    kb.add (36, { kb.mic (flat) });

    DrumEngine engine;
    engine.prepare (hostRate, blockSize, smallConfig());
    engine.setKit (kb.build());

    const float g = std::cos (juce::MathConstants<float>::pi * 0.25f);   // mono, centred
    auto setAll = [&] (float semitones, float gain, float decay)
    {
        PieceSettings s;
        s.semitones = semitones;
        s.gain = gain;
        s.decaySeconds = decay;
        for (int c = 0; c < numChannels; ++c)
            engine.getVoices().setPieceSettings (c, s);
    };

    // +12 semitones at -6 dB: twice as fast, half as loud, on the close mic, the overheads and the room
    setAll (12.0f, 0.5f, 0.0f);
    auto out = run (engine, 4096, { { 0, 38, 127 } });
    const float expected = 0.5f * g * 2000.0f / 48000.0f;
    for (int bus = 0; bus < numBuses; ++bus)
        CHECK (near (out.getSample (2 * bus, 1000), expected, 1.0e-4f), "bus %d: %f vs %f", bus, out.getSample (2 * bus, 1000), expected);

    // -12 semitones: half speed
    engine.getVoices().allNotesOff (true);
    setAll (-12.0f, 1.0f, 0.0f);
    out = run (engine, 4096, { { 0, 38, 127 } });
    CHECK (near (out.getSample (0, 2000), g * 1000.0f / 48000.0f, 1.0e-4f), "octave down (%f)", out.getSample (0, 2000));

    // Decay: untouched for the 10 ms hold, -60 dB 100 ms later, then the voice frees itself
    engine.getVoices().allNotesOff (true);
    setAll (0.0f, 1.0f, 0.1f);
    out = run (engine, 9600, { { 0, 36, 127 } });
    CHECK (near (out.getSample (0, 400), 0.3f * g, 1.0e-4f), "hold keeps the attack (%f)", out.getSample (0, 400));
    const float at60 = out.getSample (0, 480 + 4800);
    CHECK (at60 > 0.3f * g * 0.0008f && at60 < 0.3f * g * 0.0012f, "-60 dB after the decay time (%f)", at60);
    CHECK (engine.getVoices().getNumActiveVoices() == 0, "decayed voice freed");

    // Back to natural: a new hit lasts the whole sample
    setAll (0.0f, 1.0f, 0.0f);
    out = run (engine, 9600, { { 0, 36, 127 } });
    CHECK (near (out.getSample (0, 9000), 0.3f * g), "natural length again");
    engine.getVoices().allNotesOff (true);
}


static void testKitBuilder (const juce::File& dir)
{
    std::printf ("[kit builder] pieces from other kits, chokes kept apart, missing pieces\n");

    // Kit A: kick 0.1, snare 0.2, hats (closed chokes open), two toms. Kit B: kick 0.5, snare 0.6, no ride.
    auto value = [&] (const char* name, float v) { writeWav (dir.getChildFile (name), 1, 4800, hostRate, [v] (int, int) { return v; }); };
    value ("a/kick.wav", 0.1f); value ("a/snare.wav", 0.2f); value ("a/hho.wav", 0.05f); value ("a/hhc.wav", 0.04f);
    value ("a/tom1.wav", 0.07f); value ("a/tom2.wav", 0.08f);
    value ("b/kick.wav", 0.5f); value ("b/snare.wav", 0.6f); value ("b/hho.wav", 0.3f);

    const auto kitA = dir.getChildFile ("a/A.sfz");
    kitA.replaceWithText ("<group> group_label=Kick\n<region> key=36 sample=kick.wav\n"
                          "<group> group_label=Snare\n<region> key=38 sample=snare.wav\n"
                          "<group> group_label=\"Hihat Open\" group=1\n<region> key=46 sample=hho.wav\n"
                          "<group> group_label=\"Hihat Closed\" group=2 off_by=0\n<region> key=42 sample=hhc.wav\n"
                          "<group> group_label=\"Tom 1\"\n<region> key=48 sample=tom1.wav\n"
                          "<group> group_label=\"Tom 2\"\n<region> key=45 sample=tom2.wav\n");
    const auto kitB = dir.getChildFile ("b/B.sfz");
    // B's open hat is choked by B's group 2 (nothing in the merged kit) and sits on note 36 too
    kitB.replaceWithText ("<group> group_label=Kick\n<region> key=36 sample=kick.wav\n"
                          "<group> group_label=Snare\n<region> key=40 sample=snare.wav\n"
                          "<group> group_label=\"Hihat Open\" group=1 off_by=2\n<region> key=47 sample=hho.wav\n");

    KitRecipe recipe;
    recipe.base = kitA;
    CHECK (! recipe.hasCustomPieces(), "plain recipe");
    recipe.pieces[KickSlot] = kitB;
    recipe.pieces[RideSlot] = kitB;        // B has no ride: kept A's (A has none either: nothing)
    recipe.pieces[SnareSlot] = kitA;       // same as base: no change
    CHECK (recipe.hasCustomPieces() && recipe.sourceFor (SnareSlot) == kitA && recipe.sourceFor (KickSlot) == kitB, "recipe sources");

    auto result = buildKit (recipe);
    CHECK (result.ok(), "%s", result.error.toRawUTF8());
    if (! result.ok())
        return;

    auto& kit = *result.kit;
    const auto channels = computeInstrumentChannels (kit);
    std::printf ("  %s  /  %s\n", kit.name.toRawUTF8(), kit.warnings.joinIntoString ("; ").toRawUTF8());
    CHECK (kit.instruments.size() == 6, "%d instruments", (int) kit.instruments.size());
    CHECK (kit.name.contains ("kick B"), "name says where the kick comes from");
    CHECK (kit.warnings.joinIntoString (" ").contains ("has no ride"), "missing piece warned");
    CHECK (kit.samples->size() == 6, "%d sample files", kit.samples->size());

    const int kick = kit.noteToInstrument[36];
    CHECK (kick >= 0 && channels[(size_t) kick] == KickChannel, "kick on its channel");
    if (kick >= 0)
    {
        const auto& mic = kit.instruments[(size_t) kick].zones[0].variants[0].mics[0];
        CHECK (kit.samples->get (mic.sourceId)->getFile().getParentDirectory().getFileName() == "b", "kick sample from B");
    }
    CHECK (kit.noteToInstrument[38] >= 0 && channels[(size_t) kit.noteToInstrument[38]] == SnareChannel, "A's snare kept");
    CHECK (kit.noteToInstrument[40] < 0, "B's snare not used");

    // Hi-hat chokes of A still work inside A
    const int closed = kit.noteToInstrument[42];
    CHECK (closed >= 0 && kit.instruments[(size_t) closed].zones[0].group == 2, "A's groups unchanged");

    // B's groups would be offset: take its hats too
    recipe.pieces[HiHatSlot] = kitB;
    result = buildKit (recipe);
    auto& kit2 = *result.kit;
    int open = -1;
    for (int i = 0; i < (int) kit2.instruments.size(); ++i)
        if (kit2.instruments[(size_t) i].name.containsIgnoreCase ("open"))
            open = i;
    CHECK (open >= 0 && kit2.instruments[(size_t) open].zones[0].group > 1000
               && kit2.instruments[(size_t) open].zones[0].offBy[0] > 1000, "B's choke groups offset");
    CHECK (kit2.noteToInstrument[42] < 0 && kit2.noteToInstrument[46] < 0 && kit2.noteToInstrument[47] == open, "A's hats replaced");

    // Plays: kick from B, snare from A
    DrumEngine engine;
    engine.prepare (hostRate, blockSize, smallConfig());
    kit2.samples->loadAll();
    engine.setKit (std::move (result.kit));
    const float g = std::cos (juce::MathConstants<float>::pi * 0.25f);
    auto out = run (engine, 2048, { { 0, 36, 127 } });
    CHECK (near (out.getSample (0, 500), 0.5f * g, 1.0e-4f), "B's kick plays (%f)", out.getSample (0, 500));
    engine.getVoices().allNotesOff (true);
    out = run (engine, 2048, { { 0, 38, 127 } });
    CHECK (near (out.getSample (0, 500), 0.2f * g, 1.0e-4f), "A's snare plays (%f)", out.getSample (0, 500));
    engine.getVoices().allNotesOff (true);

    // A kit that doesn't exist: base kept, warning
    recipe = {};
    recipe.base = kitA;
    recipe.pieces[SnareSlot] = dir.getChildFile ("missing.sfz");
    result = buildKit (recipe);
    CHECK (result.ok() && result.kit->instruments.size() == 6 && result.kit->warnings.joinIntoString (" ").contains ("Snare from missing.sfz"),
           "missing kit: base kept");
}

static void testBoostAndReinforcement (const juce::File& dir)
{
    std::printf ("[voices] velocity boost, kick / snare synthesized layers\n");

    writeWav (dir.getChildFile ("soft.wav"), 1, 4800, hostRate, [] (int, int) { return 0.1f; });
    writeWav (dir.getChildFile ("hard.wav"), 1, 4800, hostRate, [] (int, int) { return 0.4f; });
    writeWav (dir.getChildFile ("short.wav"), 1, 64, hostRate, [] (int, int) { return 0.0f; });
    const auto sfz = dir.getChildFile ("k.sfz");
    sfz.replaceWithText ("<group> group_label=Kick amp_veltrack=0\n"
                         "<region> key=36 hivel=63 sample=soft.wav\n<region> key=36 lovel=64 sample=hard.wav\n"
                         "<group> group_label=Snare\n<region> key=38 sample=short.wav\n"
                         "<group> group_label=\"Snare Sidestick\"\n<region> key=37 sample=short.wav\n");

    auto parsed = parseKitFile (sfz);
    CHECK (parsed.ok(), "%s", parsed.error.toRawUTF8());
    if (! parsed.ok())
        return;
    parsed.kit->samples->loadAll();

    DrumEngine engine;
    engine.prepare (hostRate, blockSize, smallConfig());
    engine.setKit (std::move (parsed.kit));
    const float g = std::cos (juce::MathConstants<float>::pi * 0.25f);

    PieceSettings s;
    CHECK (s.boostVelocity (10) == 10, "no boost");
    s.boost = 0.5f;
    CHECK (s.boostVelocity (27) == 77 && s.boostVelocity (127) == 127, "half boost: %d", s.boostVelocity (27));

    auto out = run (engine, 1024, { { 0, 36, 30 } });
    CHECK (near (out.getSample (0, 500), 0.1f * g, 1.0e-4f), "soft hit, soft layer");
    engine.getVoices().allNotesOff (true);

    s = {};
    s.boost = 1.0f;
    engine.getVoices().setPieceSettings (KickChannel, s);
    out = run (engine, 1024, { { 0, 36, 30 } });
    CHECK (near (out.getSample (0, 500), 0.4f * g, 1.0e-4f), "boosted soft hit plays the hard layer (%f)", out.getSample (0, 500));
    engine.getVoices().allNotesOff (true);

    // Snare body: a sine at the tone, under a silent sample
    s = {};
    s.layers.body = 0.5f;
    s.layers.toneHz = 200.0f;
    engine.getVoices().setPieceSettings (SnareChannel, s);
    out = run (engine, 9600, { { 0, 38, 127 } });
    const float early = out.getMagnitude (0, 0, 960);
    const float late = out.getMagnitude (0, 8000, 1600);
    CHECK (early > 0.2f && early < 0.6f, "body layer sounds (%f)", early);
    CHECK (late < early * 0.2f, "and decays (%f)", late);

    // Zero crossings of the tail: about 200 Hz once the pitch drop settled
    int crossings = 0;
    for (int i = 2401; i < 7200; ++i)
        crossings += (out.getSample (0, i - 1) < 0.0f) != (out.getSample (0, i) < 0.0f) ? 1 : 0;
    const float hz = (float) crossings / 2.0f / (4800.0f / (float) hostRate);
    CHECK (hz > 185.0f && hz < 215.0f, "body tone %f Hz", hz);

    // Side stick: no layer
    engine.getVoices().allNotesOff (true);
    out = run (engine, 2048, { { 0, 37, 127 } });
    CHECK (out.getMagnitude (0, 0, 2048) < 1.0e-6f, "side stick not reinforced");

    // Kick click + sub with the boost: velocity 1 hits like 127
    s = {};
    s.boost = 1.0f;
    s.layers.attack = 0.3f;
    s.layers.body = 0.3f;
    s.layers.toneHz = 55.0f;
    engine.getVoices().setPieceSettings (KickChannel, s);
    engine.getVoices().setPieceSettings (SnareChannel, {});
    out = run (engine, 4800, { { 0, 36, 1 } });
    juce::AudioBuffer<float> kickOnly (1, 4800);
    for (int i = 0; i < 4800; ++i)
        kickOnly.setSample (0, i, out.getSample (0, i) - 0.4f * g);
    CHECK (kickOnly.getMagnitude (0, 0, 4800) > 0.15f, "kick layers sound at full level (%f)", kickOnly.getMagnitude (0, 0, 4800));

    // High content at the start (click), low content later (sub)
    float diffEarly = 0.0f, diffLate = 0.0f;
    for (int i = 1; i < 240; ++i)    diffEarly = juce::jmax (diffEarly, std::abs (kickOnly.getSample (0, i) - kickOnly.getSample (0, i - 1)));
    for (int i = 2401; i < 4800; ++i) diffLate = juce::jmax (diffLate, std::abs (kickOnly.getSample (0, i) - kickOnly.getSample (0, i - 1)));
    CHECK (diffEarly > 10.0f * diffLate, "click on the attack, smooth sub after (%f vs %f)", diffEarly, diffLate);

    // Voices free themselves
    engine.getVoices().allNotesOff (false);
    run (engine, 96000, {});
    CHECK (engine.getVoices().getReinforcer().getNumActive() == 0, "layers end");
}

void runVoiceTests (const juce::File& dir)
{
    dir.createDirectory();
    testRoutingAndTiming (dir);
    testChokes (dir);
    testSilenceChoke (dir.getChildFile ("silence"));
    testPieceSettings (dir.getChildFile ("pieces"));
    testKitBuilder (dir.getChildFile ("builder"));
    testBoostAndReinforcement (dir.getChildFile ("reinforce"));
    testPolyphony (dir);
    testVelocityAndResampling (dir);
    testStreamingThroughEngine (dir);
}
