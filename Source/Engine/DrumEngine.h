#pragma once

#include "VoiceManager.h"
#include "Core/Channels.h"

namespace kumdrums
{

struct EngineConfig
{
    VoiceConfig voices;
    int ringFrames  = 16384;   // per stream slot
    int chunkFrames = 4096;
    int diskThreads = 2;
    int maxSlots    = 1024;
};

/**
    The whole sound engine: kit + disk streamer + voices.

    What the AudioProcessor talks to. prepare() / setKit() /
    releaseResources() run with audio stopped (the processor suspends
    processing while a new kit is swapped in). process() is realtime-safe.

    Teardown order matters and is handled here: voices stop first (their
    stream slots close), then the disk threads, then the kit and its
    SamplePool.
*/
class DrumEngine
{
public:
    DrumEngine();
    ~DrumEngine();

    void prepare (double sampleRate, int maxBlockSize, const EngineConfig& config = {});
    void releaseResources();

    /** Takes a kit whose SamplePool is already loaded. Pass nullptr to unload. */
    void setKit (std::unique_ptr<KitModel> kit);

    void process (const BusOutputs& out, const juce::MidiBuffer& midi, int numSamples) noexcept;

    const KitModel* getKit() const noexcept    { return kit.get(); }
    const NoteMaps& getNoteMaps() const noexcept { return noteMaps; }
    const std::vector<int>& getInstrumentChannels() const noexcept { return instrumentChannels; }
    DiskStreamer& getStreamer() noexcept       { return streamer; }
    VoiceManager& getVoices() noexcept         { return voices; }
    const VoiceManager& getVoices() const noexcept { return voices; }
    double getSampleRate() const noexcept      { return sampleRate; }

    /** Memory reserved by the stream rings for the current kit. */
    size_t getStreamBufferBytes() const noexcept;

private:
    void configureForKit();

    DiskStreamer streamer;
    VoiceManager voices { streamer };
    std::unique_ptr<KitModel> kit;
    NoteMaps noteMaps {};
    std::vector<int> instrumentChannels;
    EngineConfig config;
    double sampleRate = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumEngine)
};

} // namespace kumdrums
