// KumDrumsSnapshot: renders the editor to a PNG, with a kit loaded and a few hits
// in flight, for visual checks without a DAW.
//
//   KumDrumsSnapshot <out.png> [kit.sfz | drumkit.xml] [--size WxH] [--notes 38:120,42:90,...]

#include "PluginEditor.h"
#include "Engine/MixPresets.h"

using namespace kumdrums;

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    KumDrumsAudioProcessor::autoLoadDefaultKit = false;

    if (argc < 2)
    {
        std::printf ("usage: KumDrumsSnapshot <out.png> [kit] [--size WxH] [--notes n:v,...] [--browser] [--mixer]\n");
        return 2;
    }

    const auto cwd = juce::File::getCurrentWorkingDirectory();
    const auto out = cwd.getChildFile (argv[1]);
    juce::File kit;
    bool browser = false, useDefault = false, mixer = false;
    int width = 1320, height = 860;
    juce::StringArray notes { "36:110", "38:127", "42:90", "51:100", "49:120" };
    juce::StringArray pieces;
    int selectChannel = -1, selectBusIndex = -1, presetIndex = -1, eqBand = -1;
    bool listen = false;

    for (int i = 2; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        if (a == "--size" && i + 1 < argc)
        {
            const juce::String s (argv[++i]);
            width = s.upToFirstOccurrenceOf ("x", false, false).getIntValue();
            height = s.fromFirstOccurrenceOf ("x", false, false).getIntValue();
        }
        else if (a == "--browser")
            browser = true;
        else if (a == "--mixer")
            mixer = true;
        else if (a == "--default")
            useDefault = true;
        else if (a == "--piece" && i + 1 < argc)   // --piece kick=/path/to/kit.xml
            pieces.add (juce::String (argv[++i]));
        else if (a == "--bus" && i + 1 < argc)
            selectBusIndex = juce::String (argv[++i]).getIntValue();
        else if (a == "--preset" && i + 1 < argc)
            presetIndex = juce::String (argv[++i]).getIntValue();
        else if (a == "--eq-band" && i + 1 < argc)
            eqBand = juce::String (argv[++i]).getIntValue();
        else if (a == "--listen")
            listen = true;
        else if (a == "--channel" && i + 1 < argc)
            selectChannel = juce::String (argv[++i]).getIntValue();
        else if (a == "--notes" && i + 1 < argc)
            notes = juce::StringArray::fromTokens (juce::String (argv[++i]), ",", "");
        else
            kit = cwd.getChildFile (a);
    }

    KumDrumsAudioProcessor processor;
    auto layout = processor.getBusesLayout();
    for (int b = 1; b < layout.outputBuses.size(); ++b)
        layout.outputBuses.getReference (b) = juce::AudioChannelSet::stereo();
    processor.setBusesLayout (layout);
    processor.prepareToPlay (48000.0, 512);

    if (useDefault)
    {
        std::printf ("default kit found: %s\n", processor.loadDefaultKitIfNone() ? "yes" : "no");
        processor.getKitLoader().waitUntilFinished (60000);
        std::printf ("kit: %s (%s)\n", processor.getKitLoader().getStatusText().toRawUTF8(),
                     processor.getKitFile().getFullPathName().toRawUTF8());
    }
    else if (kit != juce::File())
    {
        processor.loadKit (kit);
        processor.getKitLoader().waitUntilFinished (60000);

        for (auto& p : pieces)
            for (int slot = 0; slot < numKitSlots; ++slot)
                if (p.upToFirstOccurrenceOf ("=", false, false) == getKitSlotId (slot))
                    processor.setKitPiece (slot, juce::File (p.fromFirstOccurrenceOf ("=", false, false)));

        if (! pieces.isEmpty())
        {
            juce::Thread::sleep (50);
            processor.getKitLoader().waitUntilFinished (120000);
            for (auto& w : processor.getKitLoader().getWarnings())
                std::printf ("warning: %s\n", w.toRawUTF8());
        }
        std::printf ("kit: %s\n", processor.getKitLoader().getStatusText().toRawUTF8());
    }

    if (presetIndex >= 0)
        applyMixPreset (processor.getParameters(), presetIndex);

    std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
    editor->setSize (width, height);
    auto* kumEditor = dynamic_cast<KumDrumsAudioProcessorEditor*> (editor.get());

    // Play the notes and let a few blocks run so meters and flashes have something to show
    juce::AudioBuffer<float> buffer (processor.getTotalNumOutputChannels(), 512);
    for (int block = 0; block < 6; ++block)
    {
        juce::MidiBuffer midi;
        if (block == 0)
            for (auto& n : notes)
                midi.addEvent (juce::MidiMessage::noteOn (10, n.upToFirstOccurrenceOf (":", false, false).getIntValue(),
                                                          (juce::uint8) n.fromFirstOccurrenceOf (":", false, false).getIntValue()), 0);

        const juce::ScopedLock sl (processor.getCallbackLock());
        processor.processBlock (buffer, midi);
        juce::Thread::sleep (3);
    }

    if (kumEditor != nullptr)
    {
        kumEditor->updateFromProcessor();
        if (browser)
            kumEditor->showBrowser (true);
        if (mixer)
            kumEditor->showMixerPage (true);
        if (selectChannel >= 0)
            kumEditor->selectPieceOnChannel (selectChannel);
        if (selectBusIndex >= 0)
            kumEditor->selectBus (selectBusIndex);
        if (eqBand >= 0)
            kumEditor->selectEqBand (eqBand, listen);
    }

    auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.5f);
    out.deleteFile();
    juce::FileOutputStream os (out);
    juce::PNGImageFormat().writeImageToStream (image, os);
    std::printf ("wrote %s\n", out.getFullPathName().toRawUTF8());

    editor.reset();
    processor.releaseResources();
    return 0;
}
