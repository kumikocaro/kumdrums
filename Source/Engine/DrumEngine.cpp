#include "DrumEngine.h"

namespace kumdrums
{

DrumEngine::DrumEngine() = default;

DrumEngine::~DrumEngine()
{
    voices.setKit (nullptr);
    streamer.release();
    kit.reset();
}

void DrumEngine::prepare (double newSampleRate, int maxBlockSize, const EngineConfig& newConfig)
{
    juce::ignoreUnused (maxBlockSize);   // voices render in fixed sub-blocks

    voices.setKit (nullptr);
    streamer.release();

    sampleRate = newSampleRate;
    config = newConfig;
    voices.prepare (sampleRate, config.voices);

    configureForKit();
}

void DrumEngine::releaseResources()
{
    voices.setKit (nullptr);
    streamer.release();
}

void DrumEngine::setKit (std::unique_ptr<KitModel> newKit)
{
    voices.setKit (nullptr);   // closes every stream slot
    streamer.release();        // joins disk threads: nothing references the old pool now
    kit = std::move (newKit);

    if (kit != nullptr)
    {
        noteMaps = buildAllNoteMaps (*kit);
        instrumentChannels = computeInstrumentChannels (*kit);
    }

    if (sampleRate > 0.0)
        configureForKit();
}

void DrumEngine::configureForKit()
{
    if (kit == nullptr || kit->samples == nullptr || sampleRate <= 0.0)
        return;

    // Most files any single hit streams at once (1 for SFZ, up to one per mic for DrumGizmo).
    int maxFilesPerVariant = 1;

    for (auto& inst : kit->instruments)
        for (auto& zone : inst.zones)
            for (auto& variant : zone.variants)
            {
                int files = 0;
                for (size_t m = 0; m < variant.mics.size(); ++m)
                {
                    bool seen = false;
                    for (size_t k = 0; k < m; ++k)
                        seen |= variant.mics[k].sourceId == variant.mics[m].sourceId;
                    files += seen ? 0 : 1;
                }
                maxFilesPerVariant = juce::jmax (maxFilesPerVariant, juce::jmin (files, DrumVoice::maxSources));
            }

    StreamerConfig sc;
    sc.maxChannels = juce::jlimit (1, ResamplingReader::maxChannels, kit->samples->getMaxChannels());
    sc.numSlots    = juce::jlimit (16, config.maxSlots, voices.getNumVoices() * maxFilesPerVariant);
    sc.ringFrames  = config.ringFrames;
    sc.chunkFrames = config.chunkFrames;
    sc.numThreads  = config.diskThreads;
    streamer.prepare (sc);

    voices.setKit (kit.get());
    voices.setNoteMaps (&noteMaps);
    voices.setInstrumentChannels (&instrumentChannels);
}

void DrumEngine::process (const BusOutputs& out, const juce::MidiBuffer& midi, int numSamples) noexcept
{
    voices.process (out, midi, numSamples);
}

size_t DrumEngine::getStreamBufferBytes() const noexcept
{
    if (! streamer.isPrepared())
        return 0;

    const auto& c = streamer.getConfig();
    return (size_t) c.numSlots * (size_t) c.maxChannels * (size_t) c.ringFrames * sizeof (float);
}

} // namespace kumdrums
