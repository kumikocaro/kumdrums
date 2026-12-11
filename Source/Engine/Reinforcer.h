#pragma once

#include "BusRouter.h"

#include <array>
#include <cmath>
#include <cstdint>

namespace kumdrums
{

/**
    Synthesized layers added to kick and snare hits, the way metal mixes
    blend a trigger sample under the real drum (no samples involved):

      Kick   CLICK  beater attack: a fast falling chirp plus band-passed noise, ~3-6 kHz
             SUB    low sine with a short pitch drop, tuned by TONE (Hz)
      Snare  CRACK  noise burst, high-passed: stick attack and wire sizzle
             BODY   shell tone: sine with a pitch drop, tuned by TONE (Hz)

    Written to the piece's close-mic channel, so the channel strip (EQ,
    comp, mute / solo, fader) processes it with the drum.

    Realtime-safe: fixed voice pools, no allocation.
*/
class Reinforcer
{
public:
    struct Layers
    {
        float attack = 0.0f;    // CLICK / CRACK, linear peak gain
        float body = 0.0f;      // SUB / BODY, linear peak gain
        float toneHz = 0.0f;    // SUB / BODY pitch
    };

    static constexpr int voicesPerPiece = 4;   // fast double kick: hits overlap

    void prepare (double newSampleRate) noexcept
    {
        sampleRate = newSampleRate;
        reset();
    }

    void reset() noexcept
    {
        for (auto& piece : voices)
            for (auto& v : piece)
                v = {};
    }

    static bool isReinforced (int channel) noexcept { return channel == KickChannel || channel == SnareChannel; }

    /** velocityGain: 0..1. pitchRatio: the piece's tuning. gain: the piece's volume. */
    void trigger (int channel, const Layers& layers, float velocityGain, double pitchRatio, float gain) noexcept
    {
        if (! isReinforced (channel) || (layers.attack <= 0.0f && layers.body <= 0.0f) || velocityGain <= 0.0f)
            return;

        const bool kick = channel == KickChannel;
        auto& pool = voices[kick ? 0 : 1];

        // Oldest voice (or a free one)
        auto* v = &pool[0];
        for (auto& candidate : pool)
        {
            if (! candidate.active) { v = &candidate; break; }
            if (candidate.age < v->age) v = &candidate;
        }

        const float g = velocityGain * gain;
        const double tone = juce::jlimit (20.0, 2000.0, (double) layers.toneHz * pitchRatio);
        const double sr = sampleRate;
        auto coeff = [sr] (double seconds) { return (float) std::exp (-1.0 / (seconds * sr)); };

        Voice nv;
        nv.active = true;
        nv.kick = kick;
        nv.age = ++ageCounter;
        nv.attackGain = layers.attack * g;
        nv.bodyGain = layers.body * g;

        if (kick)
        {
            nv.bodyFreq = tone;
            nv.bodySweep = tone * 2.5;                 // starts 2.5x higher, settles in ~12 ms
            nv.sweepCoeff = coeff (0.012);
            nv.bodyEnv = 1.0f;  nv.bodyCoeff = coeff (0.16);
            nv.clickFreq = 6000.0 * pitchRatio;        // chirp 6 kHz -> 1.2 kHz
            nv.clickEnd = 1200.0 * pitchRatio;
            nv.clickSweep = coeff (0.003);
            nv.attackEnv = 1.0f; nv.attackCoeff = coeff (0.004);
            nv.noiseFilter.setup (3500.0 * pitchRatio, 1.2, sr);
        }
        else
        {
            nv.bodyFreq = tone;
            nv.bodySweep = tone * 0.6;                 // starts 1.6x higher, settles in ~8 ms
            nv.sweepCoeff = coeff (0.008);
            nv.bodyEnv = 1.0f;  nv.bodyCoeff = coeff (0.07);
            nv.attackEnv = 1.0f; nv.attackCoeff = coeff (0.0035);   // stick
            nv.wireEnv = 1.0f;  nv.wireCoeff = coeff (0.09);          // wires
            nv.noiseFilter.setup (5000.0 * pitchRatio, 0.7, sr);
            nv.highPassCoeff = (float) std::exp (-2.0 * juce::MathConstants<double>::pi * 1800.0 / sr);
        }

        // A retriggered voice fades its tail in 1 ms instead of cutting it
        if (v->active)
            nv.carryOver = v->lastOutput;
        nv.carryCoeff = coeff (0.001);

        *v = nv;
    }

    void render (const BusOutputs& out, int numSamples) noexcept
    {
        for (int p = 0; p < 2; ++p)
        {
            const int channel = p == 0 ? KickChannel : SnareChannel;
            float* left  = out.channelLeft[(size_t) channel]  != nullptr ? out.channelLeft[(size_t) channel]  : out.left[0];
            float* right = out.channelRight[(size_t) channel] != nullptr ? out.channelRight[(size_t) channel] : out.right[0];

            if (left == nullptr || right == nullptr)
                continue;

            for (auto& v : voices[(size_t) p])
                if (v.active)
                    renderVoice (v, left, right, numSamples);
        }
    }

    int getNumActive() const noexcept
    {
        int n = 0;
        for (auto& piece : voices)
            for (auto& v : piece)
                n += v.active ? 1 : 0;
        return n;
    }

private:
    /** TPT state-variable band-pass. */
    struct BandPass
    {
        float g = 0.0f, k = 1.0f, s1 = 0.0f, s2 = 0.0f;

        void setup (double freq, double q, double sr) noexcept
        {
            g = (float) std::tan (juce::MathConstants<double>::pi * juce::jmin (freq, sr * 0.45) / sr);
            k = (float) (1.0 / q);
            s1 = s2 = 0.0f;
        }

        float process (float x) noexcept
        {
            const float hp = (x - (k + g) * s1 - s2) / (1.0f + g * (g + k));
            const float bp = g * hp + s1;
            s1 = g * hp + bp;
            const float lp = g * bp + s2;
            s2 = g * bp + lp;
            return bp;
        }
    };

    struct Voice
    {
        bool active = false, kick = true;
        uint64_t age = 0;
        float attackGain = 0, bodyGain = 0;

        double bodyFreq = 0, bodySweep = 0, bodyPhase = 0;
        float sweepCoeff = 0, bodyEnv = 0, bodyCoeff = 0;

        double clickFreq = 0, clickEnd = 0, clickPhase = 0;
        float clickSweep = 0;
        float attackEnv = 0, attackCoeff = 0, wireEnv = 0, wireCoeff = 0;
        BandPass noiseFilter;
        float highPassCoeff = 0, hpState = 0, hpLast = 0;

        float carryOver = 0, carryCoeff = 0, lastOutput = 0;
    };

    float nextNoise() noexcept
    {
        noiseState = noiseState * 1664525u + 1013904223u;
        return (float) (int32_t) noiseState * (1.0f / 2147483648.0f);
    }

    void renderVoice (Voice& v, float* left, float* right, int n) noexcept
    {
        const double twoPiOverSr = juce::MathConstants<double>::twoPi / sampleRate;

        for (int i = 0; i < n; ++i)
        {
            // Body: sine whose pitch falls onto the tone
            const double freq = v.bodyFreq + v.bodySweep;
            v.bodySweep *= v.sweepCoeff;
            v.bodyPhase += freq * twoPiOverSr;
            if (v.bodyPhase > juce::MathConstants<double>::twoPi)
                v.bodyPhase -= juce::MathConstants<double>::twoPi;
            float s = v.bodyGain * v.bodyEnv * (float) std::sin (v.bodyPhase);
            v.bodyEnv *= v.bodyCoeff;

            const float noise = nextNoise();

            if (v.kick)
            {
                // Click: falling chirp + band-passed noise
                v.clickPhase += v.clickFreq * twoPiOverSr;
                v.clickFreq = v.clickEnd + (v.clickFreq - v.clickEnd) * v.clickSweep;
                const float click = 0.7f * (float) std::sin (v.clickPhase) + 1.6f * v.noiseFilter.process (noise);
                s += v.attackGain * v.attackEnv * click;
                v.attackEnv *= v.attackCoeff;
            }
            else
            {
                // Crack: high-passed noise, stick spike + wire tail, a little band-passed bite
                const float hp = v.highPassCoeff * (v.hpState + noise - v.hpLast);
                v.hpLast = noise;
                v.hpState = hp;
                const float env = 0.75f * v.attackEnv + 0.35f * v.wireEnv;
                s += v.attackGain * env * (hp + 0.8f * v.noiseFilter.process (noise));
                v.attackEnv *= v.attackCoeff;
                v.wireEnv *= v.wireCoeff;
            }

            s += v.carryOver;
            v.carryOver *= v.carryCoeff;
            v.lastOutput = s;

            left[i]  += s;
            right[i] += s;
        }

        // Done when every envelope is inaudible (-100 dB)
        const float level = juce::jmax (v.bodyEnv * v.bodyGain, v.attackEnv * v.attackGain, v.wireEnv * v.attackGain);
        if (level < 1.0e-5f && std::abs (v.carryOver) < 1.0e-5f)
            v.active = false;
    }

    double sampleRate = 44100.0;
    std::array<std::array<Voice, voicesPerPiece>, 2> voices {};
    uint64_t ageCounter = 0;
    uint32_t noiseState = 0x12345678u;
};

} // namespace kumdrums
