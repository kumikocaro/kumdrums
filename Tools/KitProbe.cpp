// KumDrumsKitProbe: loads a real kit with the full engine and renders a test pattern.
//
//   KumDrumsKitProbe <kit.sfz | drumkit.xml> [output-dir] [--speed N] [--preload FRAMES] [--budget MB]
//   (--budget 0 = unlimited)
//
// Prints the note map, warnings, memory use and load time, then plays every
// mapped note at velocities 30 / 80 / 127 (and fast repeats to exercise
// round-robin and polyphony). Writes one stereo WAV per bus. Rendering is paced
// at N x real time (default 4) so disk streaming is exercised realistically.

#include "Engine/DrumEngine.h"
#include "Parsing/IKitParser.h"

#include <cstdio>
#include <map>

using namespace kumdrums;

static void writeStereo (const juce::File& file, const juce::AudioBuffer<float>& buffer, int firstChannel, double rate)
{
    juce::AudioBuffer<float> stereo (2, buffer.getNumSamples());
    stereo.copyFrom (0, 0, buffer, firstChannel, 0, buffer.getNumSamples());
    stereo.copyFrom (1, 0, buffer, firstChannel + 1, 0, buffer.getNumSamples());

    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}
                                                   .withSampleRate (rate)
                                                   .withNumChannels (2)
                                                   .withBitsPerSample (24));
    if (writer != nullptr)
        writer->writeFromAudioSampleBuffer (stereo, 0, stereo.getNumSamples());
}

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("usage: KumDrumsKitProbe <kit.sfz | drumkit.xml> [output-dir] [--speed N] [--preload FRAMES] [--budget MB]\n");
        return 2;
    }

    const juce::File kitFile (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
    juce::File outDir;
    double speed = 4.0;
    juce::File midiFile;
    int mapPreset = 0;   // 0 kit, 1 GM, 2 Superior Drummer 3
    ParseOptions options;

    for (int i = 2; i < argc; ++i)
    {
        const juce::String arg (argv[i]);
        if (arg == "--speed" && i + 1 < argc)        speed = juce::String (argv[++i]).getDoubleValue();
        else if (arg == "--preload" && i + 1 < argc) options.preloadFrames = juce::String (argv[++i]).getIntValue();
        else if (arg == "--map" && i + 1 < argc)     mapPreset = juce::String (argv[++i]).getIntValue();
        else if (arg == "--midi" && i + 1 < argc)    midiFile = juce::File::getCurrentWorkingDirectory().getChildFile (argv[++i]);
        else if (arg == "--budget" && i + 1 < argc)  options.memoryBudgetBytes = (size_t) juce::String (argv[++i]).getIntValue() * 1024 * 1024;
        else                                          outDir = juce::File::getCurrentWorkingDirectory().getChildFile (arg);
    }

    // ── Parse ────────────────────────────────────────────────────────────────
    auto t0 = juce::Time::getMillisecondCounterHiRes();
    auto parsed = parseKitFile (kitFile, options);

    if (! parsed.ok())
    {
        std::printf ("PARSE FAILED: %s\n", parsed.error.toRawUTF8());
        return 1;
    }

    auto kit = std::move (parsed.kit);
    const auto parseMs = juce::Time::getMillisecondCounterHiRes() - t0;

    std::printf ("%s\n", kit->describe().toRawUTF8());
    std::printf ("Parse: %.0f ms\n", parseMs);

    // ── Preload heads ────────────────────────────────────────────────────────
    t0 = juce::Time::getMillisecondCounterHiRes();
    int lastPercent = -1;
    const auto load = kit->samples->loadAll ([&] (float p)
    {
        const int percent = (int) (p * 100.0f);
        if (percent / 10 != lastPercent / 10) { std::printf ("  loading %d%%\n", percent); std::fflush (stdout); }
        lastPercent = percent;
        return true;
    });
    const auto loadMs = juce::Time::getMillisecondCounterHiRes() - t0;

    double sampleRate = 0.0;
    for (int i = 0; i < kit->samples->size(); ++i)
        if (auto* s = kit->samples->get (i); s != nullptr && s->isLoaded())
        {
            sampleRate = s->getSampleRate();
            break;
        }

    std::printf ("Load: %.1f s, %d/%d files, max %d channels, %.0f Hz, %.1f MB resident\n",
                 loadMs / 1000.0, load.numLoaded, kit->samples->size(), kit->samples->getMaxChannels(),
                 sampleRate, (double) kit->samples->getResidentBytes() / (1024.0 * 1024.0));
    std::printf ("Preload: %d frames per file (%.0f ms), budget %s%s\n", load.preloadFrames,
                 sampleRate > 0.0 ? 1000.0 * load.preloadFrames / sampleRate : 0.0,
                 options.memoryBudgetBytes == 0 ? "unlimited"
                                                : (juce::String ((int) (options.memoryBudgetBytes >> 20)) + " MB").toRawUTF8(),
                 load.budgetExceeded ? " (EXCEEDED at minimum preload)" : "");

    juce::StringArray warnings (kit->warnings);
    warnings.addArray (load.errors);
    std::printf ("Warnings (%d):\n", warnings.size());
    for (int i = 0; i < juce::jmin (15, warnings.size()); ++i)
        std::printf ("  - %s\n", warnings[i].toRawUTF8());

    // Bus usage per mic
    int micsPerBus[numBuses] = {};
    for (auto& inst : kit->instruments)
        for (auto& z : inst.zones)
            for (auto& v : z.variants)
                for (auto& m : v.mics)
                    ++micsPerBus[(int) m.bus];
    std::printf ("Mic routings: Direct %d, Overheads %d, Room %d\n", micsPerBus[0], micsPerBus[1], micsPerBus[2]);

    // ── Engine ───────────────────────────────────────────────────────────────
    const double hostRate = 48000.0;
    const int blockSize = 256;
    DrumEngine engine;
    engine.prepare (hostRate, blockSize);
    engine.setKit (std::move (kit));
    const auto* k = engine.getKit();
    engine.getVoices().setMidiMapPreset (mapPreset);
    const auto& noteMap = engine.getNoteMaps()[(size_t) mapPreset];
    auto instrumentFor = [&] (int note) -> const Instrument*
    {
        const int i = noteMap[(size_t) note];
        return i >= 0 ? &k->instruments[(size_t) i] : nullptr;
    };
    std::printf ("MIDI map: %s\n", getMidiMapPresetName ((MidiMapPreset) mapPreset));

    std::printf ("Engine: %d voices, %d stream slots x %d ch, %.1f MB ring buffers\n",
                 engine.getVoices().getNumVoices(), engine.getStreamer().getConfig().numSlots,
                 engine.getStreamer().getConfig().maxChannels,
                 (double) engine.getStreamBufferBytes() / (1024.0 * 1024.0));

    // Pattern: each note at 30 / 80 / 127, then 8 fast hits at 100 (round-robin),
    // or the note-ons of a MIDI file (--midi)
    struct Hit { int64_t position; int note, velocity; };
    std::vector<Hit> hits;
    int64_t t = (int64_t) (0.1 * hostRate);

    if (midiFile.existsAsFile())
    {
        juce::MidiFile mf;
        juce::FileInputStream in (midiFile);
        if (! mf.readFrom (in))
        {
            std::printf ("Cannot read MIDI file\n");
            return 1;
        }
        mf.convertTimestampTicksToSeconds();

        std::map<int, int> played, unmapped;
        for (int tr = 0; tr < mf.getNumTracks(); ++tr)
            for (auto* ev : *mf.getTrack (tr))
                if (ev->message.isNoteOn())
                {
                    const int note = ev->message.getNoteNumber();
                    hits.push_back ({ (int64_t) (ev->message.getTimeStamp() * hostRate) + t, note, ev->message.getVelocity() });
                    (instrumentFor (note) != nullptr ? played : unmapped)[note]++;
                }

        std::sort (hits.begin(), hits.end(), [] (auto& a, auto& b) { return a.position < b.position; });
        t = hits.empty() ? t : hits.back().position;

        int playedHits = 0, unmappedHits = 0;
        std::printf ("MIDI notes that play:\n");
        for (auto [note, count] : played)
        {
            playedHits += count;
            std::printf ("  %3d %-4s x%-4d -> %s\n", note, getMidiNoteName (note).toRawUTF8(), count,
                         instrumentFor (note)->name.toRawUTF8());
        }
        std::printf ("MIDI notes with nothing mapped:");
        for (auto [note, count] : unmapped)
        {
            unmappedHits += count;
            std::printf (" %d(x%d)", note, count);
        }
        std::printf ("\n=> %d of %d hits play, %d are silent\n", playedHits, playedHits + unmappedHits, unmappedHits);
    }
    else for (int note = 0; note < 128; ++note)
    {
        if (k->getInstrumentForNote (note) == nullptr)
            continue;

        for (int vel : { 30, 80, 127 })
        {
            hits.push_back ({ t, note, vel });
            t += (int64_t) (0.6 * hostRate);
        }
        for (int i = 0; i < 8; ++i)
        {
            hits.push_back ({ t, note, 100 });
            t += (int64_t) (0.12 * hostRate);
        }
        t += (int64_t) (0.8 * hostRate);
    }

    const int total = (int) (t + (int64_t) (2.0 * hostRate));
    juce::AudioBuffer<float> out (2 * numBuses, total);
    out.clear();

    std::printf ("Rendering %.1f s of audio (%d hits) at %.1fx real time...\n", total / hostRate, (int) hits.size(), speed);
    std::fflush (stdout);

    size_t nextHit = 0;
    int maxVoices = 0;
    const auto renderStart = juce::Time::getMillisecondCounterHiRes();
    double busiestBlockMs = 0.0;

    for (int start = 0; start < total; start += blockSize)
    {
        const int n = juce::jmin (blockSize, total - start);
        juce::MidiBuffer midi;

        while (nextHit < hits.size() && hits[nextHit].position < start + n)
        {
            const auto& h = hits[nextHit++];
            midi.addEvent (juce::MidiMessage::noteOn (10, h.note, (juce::uint8) h.velocity), (int) (h.position - start));
        }

        BusOutputs buses;
        for (int b = 0; b < numBuses; ++b)
        {
            buses.left[(size_t) b]  = out.getWritePointer (2 * b) + start;
            buses.right[(size_t) b] = out.getWritePointer (2 * b + 1) + start;
        }

        const auto b0 = juce::Time::getMillisecondCounterHiRes();
        engine.process (buses, midi, n);
        busiestBlockMs = juce::jmax (busiestBlockMs, juce::Time::getMillisecondCounterHiRes() - b0);
        maxVoices = juce::jmax (maxVoices, engine.getVoices().getNumActiveVoices());

        // Pace to speed x real time
        if (speed > 0.0)
        {
            const double due = renderStart + (start + n) / hostRate * 1000.0 / speed;
            const double now = juce::Time::getMillisecondCounterHiRes();
            if (due > now)
                juce::Thread::sleep ((int) (due - now));
        }
    }

    const auto& st = engine.getStreamer();
    std::printf ("Done in %.1f s. Max voices %d, slowest block %.2f ms (budget %.2f ms)\n",
                 (juce::Time::getMillisecondCounterHiRes() - renderStart) / 1000.0, maxVoices,
                 busiestBlockMs, blockSize / hostRate * 1000.0);
    std::printf ("Streaming: %.1f M frames read, underruns %llu, starvations %llu, read errors %llu\n",
                 (double) st.getFramesRead() / 1.0e6, (unsigned long long) st.getUnderrunCount(),
                 (unsigned long long) st.getStarvationCount(), (unsigned long long) st.getReadErrorCount());

    for (int b = 0; b < numBuses; ++b)
    {
        const float peak = juce::jmax (out.getMagnitude (2 * b, 0, total), out.getMagnitude (2 * b + 1, 0, total));
        const float rmsL = out.getRMSLevel (2 * b, 0, total), rmsR = out.getRMSLevel (2 * b + 1, 0, total);
        std::printf ("  %-9s peak %6.1f dBFS   RMS L %6.1f / R %6.1f dBFS\n", getBusName ((Bus) b),
                     juce::Decibels::gainToDecibels (peak), juce::Decibels::gainToDecibels (rmsL),
                     juce::Decibels::gainToDecibels (rmsR));
    }

    if (outDir != juce::File())
    {
        outDir.createDirectory();
        for (int b = 0; b < numBuses; ++b)
            writeStereo (outDir.getChildFile (juce::String ("bus_") + getBusName ((Bus) b) + ".wav"), out, 2 * b, hostRate);

        juce::AudioBuffer<float> mix (2, total);
        mix.clear();
        for (int b = 0; b < numBuses; ++b)
            for (int ch = 0; ch < 2; ++ch)
                mix.addFrom (ch, 0, out, 2 * b + ch, 0, total);
        writeStereo (outDir.getChildFile ("mix.wav"), mix, 0, hostRate);
        std::printf ("Wrote WAVs to %s\n", outDir.getFullPathName().toRawUTF8());
    }

    return 0;
}
