#pragma once

#include "Theme.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace kumdrums
{

/** Flat vertical peak meter: -60..+6 dB, ochre above -6 dB, red at 0 dB, 1 s peak hold. */
class BusMeter final : public juce::Component
{
public:
    void pushPeak (float linear);
    bool tick (double seconds);
    void paint (juce::Graphics&) override;

private:
    static float toProportion (float db) { return juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f); }

    float levelDb = -100.0f;
    float holdDb = -100.0f;
    double holdAge = 0.0;
    bool clipped = false;
};

/** Master / Direct / OH / Room: fader + meter, and the mix-to-main switch. */
class MixerPanel final : public juce::Component
{
public:
    explicit MixerPanel (juce::AudioProcessorValueTreeState& parameters);

    /** Clicking OH / ROOM / MASTER: 0 = overheads, 1 = room, 2 = master bus (to edit its processing). */
    std::function<void (int)> onBusSelected;
    void setSelectedBus (int bus);   // -1 = none

    /** Peaks (linear): main output after the master bus, Direct, Overheads, Room. */
    void pushPeaks (float master, float direct, float overheads, float room);
    bool tick (double seconds);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Strip
    {
        juce::String name;
        juce::Slider fader;
        BusMeter meter;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
        juce::Rectangle<int> nameArea;
    };

    std::array<Strip, 5> strips;   // master, direct, OH, room, reverb return
    std::array<juce::TextButton, 3> busButtons;   // OH, ROOM, MASTER: open their processing
    juce::ToggleButton mixToMain { "Mix to main" };

    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> mixToMainAttachment;
    juce::Rectangle<int> titleArea;
};

} // namespace kumdrums
