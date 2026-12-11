#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "Core/KitInfo.h"
#include "Engine/ChannelMixer.h"
#include "Engine/PieceControls.h"
#include "Engine/MasterBus.h"
#include "Engine/DrumEngine.h"
#include "Parsing/KitLoader.h"
#include "Library/KitInstaller.h"

namespace kumdrums
{

namespace ParamID
{
    inline constexpr const char* master    = "master";
    inline constexpr const char* direct    = "direct";
    inline constexpr const char* overheads = "overheads";
    inline constexpr const char* room      = "room";
    inline constexpr const char* mixToMain = "mixToMain";
    inline constexpr const char* midiMap   = "midiMap";
}

/**
    KumDrums drum sampler.

    Outputs: three stereo buses, Direct (main), Overheads and Room. The aux
    buses start disabled so a plain stereo instrument track hears the full
    kit; enable them in the DAW for multi-out mixing. Any disabled bus (or
    the "Mix to main" switch) folds into Direct.

    Kit changes: KitLoader parses and preloads on its own thread, then
    installKit() suspends processing for the swap (a short gap in audio).
*/
class KumDrumsAudioProcessor final : public juce::AudioProcessor
{
public:
    KumDrumsAudioProcessor();
    ~KumDrumsAudioProcessor() override;

    //==========================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    //==========================================================================
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "KumDrums"; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==========================================================================
    /** Starts loading a kit (.sfz or DrumGizmo drumkit .xml). Any thread. */
    void loadKit (const juce::File& file);

    juce::File getKitFile() const;

    /** Kit builder: the loaded kit plus pieces taken from other kits. loadKit() clears the pieces. */
    KitRecipe getKitRecipe() const;

    /** Takes a slot (kick, snare, toms...) from another kit; an empty file puts back the base kit's.
        Reloads the kit. Message thread. */
    void setKitPiece (int slot, const juce::File& kitFile);
    KitLoader& getKitLoader() noexcept                      { return loader; }
    juce::AudioProcessorValueTreeState& getParameters() noexcept { return parameters; }

    // Live stats for the GUI (atomics; any thread)
    int getNumActiveVoices() const noexcept;
    int getMaxPolyphony() const noexcept                    { return engineConfig.voices.maxPolyphony; }
    int getNumOpenStreams() noexcept                        { return engine.getStreamer().getNumOpenStreams(); }
    uint64_t getUnderrunCount() noexcept                    { return engine.getStreamer().getUnderrunCount(); }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    /** When nothing is loaded shortly after creation (no saved session), load the library's
        default kit. Tests and tools turn this off before creating processors. */
    static inline bool autoLoadDefaultKit = true;

    /** Downloads / installs catalog kits; the installed kit is loaded when done. */
    KitInstaller& getKitInstaller() noexcept { return installer; }

    /** Loads the library's default kit if no kit is set. Returns true if one was found. */
    bool loadDefaultKitIfNone();

    //==========================================================================
    // GUI <-> audio (lock-free)

    /** Plays an instrument from the GUI (pads, kit view), whatever the MIDI map. Message thread. */
    void triggerInstrument (int instrument, int velocity);

    /** Each hit of an instrument bumps a counter (MIDI or GUI); the GUI flashes when it changes. */
    uint32_t getInstrumentHitCount (int instrument) const noexcept   { return engine.getVoices().getInstrumentHitCount (instrument); }
    int getInstrumentHitVelocity (int instrument) const noexcept     { return engine.getVoices().getInstrumentHitVelocity (instrument); }

    /** Per-piece channel meters (post-fader peak, compressor gain reduction). */
    float consumeChannelPeak (int channel) noexcept       { return channelMixer.consumeChannelPeak (channel); }
    float getChannelGainReductionDb (int channel) const noexcept { return channelMixer.getGainReductionDb (channel); }
    float getChannelGateGain (int channel) const noexcept         { return channelMixer.getGateGain (channel); }
    /** A channel's parametric EQ (display, band listen, analyser). */
    ParametricEq& getChannelEq (int channel) noexcept             { return channelMixer.getEq (channel); }
    /** Overheads (0) / room (1) bus compressor. */
    float getBusGainReductionDb (int k) const noexcept            { return channelMixer.getBusGainReductionDb (k); }

    /** Note-ons that the MIDI map sends nowhere, counted per note (the GUI warns about them). */
    uint32_t getIgnoredNoteCount (int note) const noexcept   { return engine.getVoices().getIgnoredNoteCount (note); }

    /** The MIDI map in use (MidiMapPreset as int). */
    int getMidiMapPreset() const noexcept                { return (int) midiMapParam->load(); }

    /** Main output after the master bus (linear peak since the last call) and its gain reduction. */
    float consumeMasterPeak() noexcept                   { return masterBus.consumePeak(); }
    float getMasterCompReductionDb() const noexcept      { return masterBus.getCompReductionDb(); }
    float getMasterLimitReductionDb() const noexcept     { return masterBus.getLimitReductionDb(); }

    /** Peak (linear, after bus gain) since the last call. */
    float consumeBusPeak (int bus) noexcept              { return busPeaks[(size_t) bus].exchange (0.0f); }

    /** Structure of the loaded kit; the version changes when a new kit is installed. */
    KitInfo getKitInfo() const;
    int getKitInfoVersion() const noexcept               { return kitInfoVersion.load(); }

private:
    static BusesProperties makeBuses();
    void installKit (std::unique_ptr<KitModel> kit);
    int getBusChannel (int bus) const noexcept;   // first channel in the process buffer, or -1

    juce::AudioProcessorValueTreeState parameters;
    std::array<std::atomic<float>*, numBuses> busGainParams {};
    std::atomic<float>* masterParam = nullptr;
    std::atomic<float>* mixToMainParam = nullptr;
    std::atomic<float>* midiMapParam = nullptr;

    EngineConfig engineConfig;
    DrumEngine engine;
    ChannelMixer channelMixer;
    PieceControls pieceControls;
    MasterBus masterBus;
    juce::CriticalSection engineLock;   // non-realtime engine changes (prepare / kit swap)

    juce::AudioBuffer<float> mixBuffer;   // 2 channels per bus
    juce::MidiBuffer chunkMidi, combinedMidi;

    // GUI-triggered hits: single producer (message thread), single consumer (audio)
    juce::AbstractFifo uiHitFifo { 256 };
    std::array<std::pair<int16_t, uint8_t>, 256> uiHits {};
    std::array<std::atomic<float>, numBuses> busPeaks {};

    mutable juce::CriticalSection kitInfoLock;
    KitInfo kitInfo;
    std::atomic<int> kitInfoVersion { 0 };
    std::array<juce::SmoothedValue<float>, numBuses> busGains;
    int maxBlockSize = 0;

    // Declared last: destroyed first, so their callbacks never see a dead engine.
    KitLoader loader;
    KitInstaller installer;

    struct AutoLoader final : juce::Timer
    {
        explicit AutoLoader (KumDrumsAudioProcessor& p) : owner (p) {}
        void timerCallback() override { stopTimer(); owner.loadDefaultKitIfNone(); }
        KumDrumsAudioProcessor& owner;
    };
    AutoLoader autoLoader { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KumDrumsAudioProcessor)
};

} // namespace kumdrums
