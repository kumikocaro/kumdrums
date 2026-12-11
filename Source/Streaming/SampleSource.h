#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

namespace kumdrums
{

/**
    One audio file on disk.

    Only the first `preloadFrames` ("head") live in RAM. The head lets a voice
    start instantly while the DiskStreamer fetches the rest. Short files fit
    entirely in the head and never touch the streamer.

    Immutable after load(), so the audio thread can read it without locks.
*/
class SampleSource
{
public:
    SampleSource (int id, juce::File file);

    /** Non-realtime: reads only the metadata (channels, length, rate). */
    bool probe (juce::AudioFormatManager& formats, juce::String& error);

    /** Non-realtime: opens the file, reads metadata and the head. */
    bool load (juce::AudioFormatManager& formats, int preloadFrames, juce::String& error);

    bool isProbed() const noexcept               { return probed; }

    /** Bytes the head would take with this preload (needs probe()). */
    size_t getHeadBytesFor (int preloadFrames) const noexcept
    {
        return (size_t) numChannels * (size_t) std::min<int64_t> (lengthInFrames, preloadFrames) * sizeof (float);
    }

    int getId() const noexcept                   { return id; }
    const juce::File& getFile() const noexcept   { return file; }
    bool isLoaded() const noexcept               { return loaded; }

    int getNumChannels() const noexcept          { return numChannels; }
    int64_t getLengthInFrames() const noexcept   { return lengthInFrames; }
    double getSampleRate() const noexcept        { return sampleRate; }

    int getHeadLength() const noexcept           { return head.getNumSamples(); }
    const float* getHeadChannel (int ch) const noexcept { return head.getReadPointer (ch); }

    /** True when the whole file is in the head (no streaming needed). */
    bool isFullyResident() const noexcept        { return (int64_t) getHeadLength() >= lengthInFrames; }

    size_t getResidentBytes() const noexcept
    {
        return (size_t) head.getNumChannels() * (size_t) head.getNumSamples() * sizeof (float);
    }

private:
    const int id;
    const juce::File file;

    bool loaded = false;
    bool probed = false;
    int numChannels = 0;
    int64_t lengthInFrames = 0;
    double sampleRate = 0.0;
    juce::AudioBuffer<float> head;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleSource)
};

} // namespace kumdrums
