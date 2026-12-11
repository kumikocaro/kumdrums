#include "TestHarness.h"
#include "PluginProcessor.h"

#include <juce_gui_basics/juce_gui_basics.h>

int main()
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);   // see every line even if the process dies
    juce::ScopedJuceInitialiser_GUI juceInit;   // message manager for APVTS timers and the editor
    kumdrums::KumDrumsAudioProcessor::autoLoadDefaultKit = false;

    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("KumDrumsTests");
    dir.deleteRecursively();
    dir.createDirectory();

    runStreamingTests (dir.getChildFile ("streaming"));
    runParserTests (dir.getChildFile ("parsing"));
    runVoiceTests (dir.getChildFile ("voices"));
    runProcessorTests (dir.getChildFile ("processor"));

    dir.deleteRecursively();

    const int failures = kumdrums::test::failures;
    std::printf (failures == 0 ? "\nALL TESTS PASSED\n" : "\n%d FAILURE(S)\n", failures);
    return failures == 0 ? 0 : 1;
}
