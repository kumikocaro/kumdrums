// KumDrumsHostCheck: runs the full plugin like a DAW would (default parameters,
// real-time paced blocks) with a kit and a MIDI file, and reports what sounded:
// hits per instrument and peak per mixer channel.
//
//   KumDrumsHostCheck <kit> <file.mid> [--map 0|1|2] [--speed N]
//                     [--piece kick=<kit>]... [--set paramId=value]... [--wav out.wav]
//
//   --piece   kit builder: take a slot (kick, snare, hihat, toms, ride, cymbals) from another kit
//   --preset  mix preset index (applied before --set)
//   --set     parameter in its own units (dB, %, Hz...)
//   --wav     writes the main output (24-bit)

#include "PluginProcessor.h"
#include "Engine/MixPresets.h"

#include <cstdio>
#include <map>

using namespace kumdrums;

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    KumDrumsAudioProcessor::autoLoadDefaultKit = false;

    if (argc < 3)
    {
        std::printf ("usage: KumDrumsHostCheck <kit> <file.mid> [--map 0|1|2] [--speed N] [--piece slot=kit]... [--preset N] [--set id=value]... [--wav out.wav]\n");
        return 2;
    }

    const auto cwd = juce::File::getCurrentWorkingDirectory();
    const auto kitFile = cwd.getChildFile (argv[1]);
    const auto midiFile = cwd.getChildFile (argv[2]);
    int map = -1;
    double speed = 4.0;
    juce::StringArray pieces, sets;
    juce::File wavFile;
    int preset = -1;

    for (int i = 3; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        if (a == "--map" && i + 1 < argc)   map = juce::String (argv[++i]).getIntValue();
        if (a == "--speed" && i + 1 < argc) speed = juce::String (argv[++i]).getDoubleValue();
        if (a == "--piece" && i + 1 < argc) pieces.add (argv[++i]);
        if (a == "--set" && i + 1 < argc)   sets.add (argv[++i]);
        if (a == "--preset" && i + 1 < argc) preset = juce::String (argv[++i]).getIntValue();
        if (a == "--wav" && i + 1 < argc)   wavFile = cwd.getChildFile (argv[++i]);
    }

    KumDrumsAudioProcessor processor;
    const double rate = 48000.0;
    const int block = 256;
    processor.prepareToPlay (rate, block);

    if (map >= 0)
    {
        auto* p = processor.getParameters().getParameter (ParamID::midiMap);
        p->setValueNotifyingHost (p->convertTo0to1 ((float) map));
    }

    if (preset >= 0)
    {
        applyMixPreset (processor.getParameters(), preset);
        std::printf ("Mix preset: %s\n", getMixPresets()[(size_t) preset].name.toRawUTF8());
    }

    for (auto& s : sets)
    {
        auto* p = processor.getParameters().getParameter (s.upToFirstOccurrenceOf ("=", false, false));
        if (p == nullptr) { std::printf ("unknown parameter: %s\n", s.toRawUTF8()); return 2; }
        p->setValueNotifyingHost (p->convertTo0to1 (s.fromFirstOccurrenceOf ("=", false, false).getFloatValue()));
    }

    processor.loadKit (kitFile);
    processor.getKitLoader().waitUntilFinished (60000);

    for (auto& pc : pieces)
        for (int slot = 0; slot < numKitSlots; ++slot)
            if (pc.upToFirstOccurrenceOf ("=", false, false) == getKitSlotId (slot))
                processor.setKitPiece (slot, cwd.getChildFile (pc.fromFirstOccurrenceOf ("=", false, false)));
    if (! pieces.isEmpty())
        processor.getKitLoader().waitUntilFinished (120000);
    for (auto& w : processor.getKitLoader().getWarnings())
        std::printf ("warning: %s\n", w.toRawUTF8());
    std::printf ("Kit: %s\n", processor.getKitLoader().getStatusText().toRawUTF8());
    std::printf ("MIDI map: %s\n", getMidiMapPresetName ((MidiMapPreset) processor.getMidiMapPreset()));

    juce::MidiFile mf;
    juce::FileInputStream in (midiFile);
    mf.readFrom (in);
    mf.convertTimestampTicksToSeconds();

    struct Ev { int64_t sample; juce::MidiMessage msg; };
    std::vector<Ev> events;
    for (int t = 0; t < mf.getNumTracks(); ++t)
        for (auto* e : *mf.getTrack (t))
            if (e->message.isNoteOnOrOff())
                events.push_back ({ (int64_t) (e->message.getTimeStamp() * rate), e->message });
    std::sort (events.begin(), events.end(), [] (auto& a, auto& b) { return a.sample < b.sample; });

    const auto info = processor.getKitInfo();
    std::vector<uint32_t> before;
    for (int i = 0; i < 256; ++i)
        before.push_back (processor.getInstrumentHitCount (i));

    std::array<float, numChannels> channelPeak {};
    std::array<float, numBuses> busPeak {};
    juce::AudioBuffer<float> buffer (processor.getTotalNumOutputChannels(), block);
    const int64_t total = (events.empty() ? 0 : events.back().sample) + (int64_t) rate;
    size_t next = 0;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();

    std::unique_ptr<juce::AudioFormatWriter> writer;
    if (wavFile != juce::File())
    {
        wavFile.deleteFile();
        std::unique_ptr<juce::OutputStream> os (wavFile.createOutputStream().release());
        writer = juce::WavAudioFormat().createWriterFor (os, juce::AudioFormatWriterOptions {}
                                                                 .withSampleRate (rate).withNumChannels (2).withBitsPerSample (24));
    }

    for (int64_t pos = 0; pos < total; pos += block)
    {
        juce::MidiBuffer midi;
        while (next < events.size() && events[next].sample < pos + block)
        {
            midi.addEvent (events[next].msg, (int) (events[next].sample - pos));
            ++next;
        }

        {
            const juce::ScopedLock sl (processor.getCallbackLock());
            processor.processBlock (buffer, midi);
        }

        if (writer != nullptr)
            writer->writeFromAudioSampleBuffer (buffer, 0, block);

        for (int c = 0; c < numChannels; ++c)
            channelPeak[(size_t) c] = juce::jmax (channelPeak[(size_t) c], processor.consumeChannelPeak (c));
        for (int b = 0; b < numBuses; ++b)
            busPeak[(size_t) b] = juce::jmax (busPeak[(size_t) b], processor.consumeBusPeak (b));

        if (speed > 0.0)
        {
            const double due = t0 + (double) (pos + block) / rate * 1000.0 / speed;
            const double now = juce::Time::getMillisecondCounterHiRes();
            if (due > now) juce::Thread::sleep ((int) (due - now));
        }
    }

    std::printf ("\nHits per instrument:\n");
    for (auto& a : info.articulations)
    {
        const auto hits = processor.getInstrumentHitCount (a.instrument) - before[(size_t) a.instrument];
        if (hits > 0)
            std::printf ("  %-24s ch %-8s x%u\n", a.name.toRawUTF8(), getChannelName (a.channel), hits);
    }

    std::printf ("\nPeak per channel (dBFS):\n");
    for (int c = 0; c < numChannels; ++c)
        std::printf ("  %-8s %7.1f\n", getChannelName (c), juce::Decibels::gainToDecibels (channelPeak[(size_t) c], -120.0f));
    std::printf ("Buses: Direct %.1f  OH %.1f  Room %.1f dBFS\n",
                 juce::Decibels::gainToDecibels (busPeak[0], -120.0f), juce::Decibels::gainToDecibels (busPeak[1], -120.0f),
                 juce::Decibels::gainToDecibels (busPeak[2], -120.0f));
    std::printf ("Underruns: %llu\n", (unsigned long long) processor.getUnderrunCount());

    juce::StringArray ignored;
    for (int n = 0; n < 128; ++n)
        if (const auto c = processor.getIgnoredNoteCount (n); c > 0)
            ignored.add (juce::String (n) + " " + getMidiNoteName (n) + " x" + juce::String (c));
    std::printf ("Silent notes (not in the MIDI map): %s\n", ignored.isEmpty() ? "none" : ignored.joinIntoString (", ").toRawUTF8());

    writer.reset();
    if (wavFile != juce::File())
        std::printf ("Wrote %s\n", wavFile.getFullPathName().toRawUTF8());

    processor.releaseResources();
    return 0;
}
