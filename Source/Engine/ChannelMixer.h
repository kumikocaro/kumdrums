#pragma once

#include "Core/Channels.h"
#include "Core/OutputBus.h"
#include "Dsp/Biquad.h"
#include "Dsp/Compressor.h"
#include "Dsp/Dynamics.h"
#include "BusProcessor.h"
#include "ParametricEq.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>

namespace kumdrums
{

/** Parameter ids of one channel: "ch3_compRatio"... */
struct ChannelParamIds
{
    static juce::String id (int channel, const char* name) { return "ch" + juce::String (channel) + "_" + name; }

    static constexpr const char* level = "level";
    static constexpr const char* pan = "pan";
    static constexpr const char* mute = "mute";
    static constexpr const char* solo = "solo";
    static constexpr const char* compOn = "compOn";
    static constexpr const char* compThreshold = "compThreshold";
    static constexpr const char* compRatio = "compRatio";
    static constexpr const char* compAttack = "compAttack";
    static constexpr const char* compRelease = "compRelease";
    static constexpr const char* compMakeup = "compMakeup";
    static constexpr const char* satOn = "satOn";
    static constexpr const char* satDrive = "satDrive";
    static constexpr const char* satMix = "satMix";
    static constexpr const char* send = "send";
    static constexpr const char* gateOn = "gateOn";
    static constexpr const char* gateThreshold = "gateThreshold";
    static constexpr const char* gateRelease = "gateRelease";
    static constexpr const char* transAttack = "transAttack";
    static constexpr const char* transSustain = "transSustain";
};

namespace ReverbParamIds
{
    inline constexpr const char* sendOh   = "reverbSendOh";     // overheads bus -> reverb
    inline constexpr const char* sendRoom = "reverbSendRoom";   // room bus -> reverb
    inline constexpr const char* size    = "reverbSize";
    inline constexpr const char* damping = "reverbDamping";
    inline constexpr const char* width   = "reverbWidth";
    inline constexpr const char* level   = "reverbReturn";
}

/**
    The per-piece channel strips (close mics only) and the shared reverb.

        voices -> channel buffer -> gate -> 8-band parametric EQ (ParametricEq)
               -> transient shaper -> compressor -> saturator -> level / pan / mute / solo
               -> Direct bus  (+ post-fader send -> reverb -> Direct bus)

        voices -> piece overheads / room -> mute / solo -> OH / Room buses
               -> bus processing (HPF, EQ, compressor with dry / wet) (+ bus sends -> reverb)

    Mute and solo act on the whole drum: close mic, overheads and room.
    While an EQ band is being listened to, only that channel's close mic is
    heard (every other channel, the overheads and the room are silenced).

    prepare() allocates; process() is realtime-safe. Parameters are read
    from the APVTS each block; EQ / compressor coefficients are recomputed
    only when they change.
*/
class ChannelMixer
{
public:
    static void addParameters (juce::AudioProcessorValueTreeState::ParameterLayout& layout);

    void bindParameters (juce::AudioProcessorValueTreeState& state);
    void prepare (double sampleRate, int maxBlockSize);

    /** Channel buffers the voices write into (valid after prepare). */
    float* getChannelLeft (int channel) noexcept  { return buffer.getWritePointer (2 * channel); }
    float* getChannelRight (int channel) noexcept { return buffer.getWritePointer (2 * channel + 1); }

    /** Overheads / room feeds of one piece (bus = Overheads or Room). */
    float* getPieceBusLeft (int channel, Bus bus) noexcept  { return ambient.getWritePointer (ambientIndex (channel, bus)); }
    float* getPieceBusRight (int channel, Bus bus) noexcept { return ambient.getWritePointer (ambientIndex (channel, bus) + 1); }

    void clear (int numSamples) noexcept;

    /** Runs every strip and the reverb into the Direct bus, and adds each piece's overheads /
        room into those buses (busLeft / busRight: numBuses pointers each). */
    void process (float* const* busLeft, float* const* busRight, int numSamples) noexcept;

    // Meters (GUI, any thread)
    float consumeChannelPeak (int channel) noexcept { return peaks[(size_t) channel].exchange (0.0f); }
    float getGainReductionDb (int channel) const noexcept { return gainReduction[(size_t) channel].load (std::memory_order_relaxed); }
    /** The parametric EQ of a channel (GUI: display, band listen, analyser). */
    ParametricEq& getEq (int channel) noexcept { return strips[(size_t) channel].eq; }

    /** Channel whose EQ band is being listened to, -1 = none. */
    int getListenChannel() const noexcept
    {
        for (int c = 0; c < numChannels; ++c)
            if (strips[(size_t) c].eq.getListenBand() >= 0)
                return c;
        return -1;
    }

    /** Gate of a channel: 1 open, 0 closed (GUI). */
    float getGateGain (int channel) const noexcept { return gateGains[(size_t) channel].load (std::memory_order_relaxed); }
    /** Compressor gain reduction of the overheads (0) / room (1) bus. */
    float getBusGainReductionDb (int k) const noexcept { return busFx[(size_t) k].getGainReductionDb(); }

private:
    struct Params
    {
        std::atomic<float>* p[19] {};
        float get (int i) const noexcept { return p[i] != nullptr ? p[i]->load (std::memory_order_relaxed) : 0.0f; }
    };

    enum { pLevel, pPan, pMute, pSolo,
           pCompOn, pCompThreshold, pCompRatio, pCompAttack, pCompRelease, pCompMakeup,
           pSatOn, pSatDrive, pSatMix, pSend, pGateOn, pGateThreshold, pGateRelease, pTransAttack, pTransSustain,
           numStripParams };

    struct Strip
    {
        Params params;
        ParametricEq eq;
        dsp::Compressor comp;
        dsp::Saturator sat;
        dsp::Gate gate;
        dsp::TransientShaper transient;
        juce::SmoothedValue<float> gainL, gainR, send, audible;
        std::array<float, 5> lastComp { -1, -1, -1, -1, -1 };
        bool active = false;   // something was written this block
    };

    void updateStrip (Strip& s, int channel, bool soloActive, int listenChannel) noexcept;

    double sampleRate = 44100.0;
    int maxBlock = 0;
    juce::AudioBuffer<float> buffer;       // 2 per channel
    juce::AudioBuffer<float> reverbBuffer; // send bus
    juce::AudioBuffer<float> ambient;      // 2 per piece per ambient bus (OH, Room)
    static int ambientIndex (int channel, Bus bus) noexcept { return (channel * 2 + ((int) bus - 1)) * 2; }
    std::array<Strip, numChannels> strips;
    std::array<BusProcessor, 2> busFx;   // overheads, room

    juce::Reverb reverb;
    juce::Reverb::Parameters lastReverb;
    std::atomic<float>* reverbParams[4] {};
    std::atomic<float>* busSendParams[2] {};   // OH, Room
    juce::SmoothedValue<float> busSends[2];
    juce::SmoothedValue<float> reverbReturn;
    int reverbTail = 0;   // samples left to run the reverb after the last send

    std::array<std::atomic<float>, numChannels> peaks {};
    std::array<std::atomic<float>, numChannels> gainReduction {};
    std::array<std::atomic<float>, numChannels> gateGains {};
};

} // namespace kumdrums
