#pragma once

// Parametric EQ building blocks, ported from KumAmp (same author, GPLv3):
// RBJ biquad, band model and cascade design, and a lock-free sample ring
// for the analyser. The display draws with the same design code that runs.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace kumdrums::dsp
{

inline constexpr float kPi = 3.14159265358979323846f;

/** Transposed direct form II biquad with RBJ cookbook designs.
    Coefficient updates are plain arithmetic: safe on the audio thread. */
class RbjBiquad
{
public:
    void setHighPass (double sampleRate, float frequency, float q = 0.7071f) noexcept { design (Type::HighPass, sampleRate, frequency, q, 0.0f); }
    void setLowPass (double sampleRate, float frequency, float q = 0.7071f) noexcept  { design (Type::LowPass, sampleRate, frequency, q, 0.0f); }
    void setBandPass (double sampleRate, float frequency, float q) noexcept           { design (Type::BandPass, sampleRate, frequency, q, 0.0f); }
    void setPeak (double sampleRate, float frequency, float q, float gainDb) noexcept { design (Type::Peak, sampleRate, frequency, q, gainDb); }
    void setLowShelf (double sampleRate, float frequency, float gainDb, float q = 0.7071f) noexcept  { design (Type::LowShelf, sampleRate, frequency, q, gainDb); }
    void setHighShelf (double sampleRate, float frequency, float gainDb, float q = 0.7071f) noexcept { design (Type::HighShelf, sampleRate, frequency, q, gainDb); }
    void setNotch (double sampleRate, float frequency, float q) noexcept              { design (Type::Notch, sampleRate, frequency, q, 0.0f); }

    void reset() noexcept { z1 = z2 = 0.0f; }

    /** Takes another filter's coefficients, keeps this filter's state (no clicks). */
    void copyCoefficientsFrom (const RbjBiquad& other) noexcept
    {
        b0 = other.b0; b1 = other.b1; b2 = other.b2; a1 = other.a1; a2 = other.a2;
    }

    float process (float x) noexcept
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

    /** Magnitude response (linear) at `frequency`, for tests and displays. */
    float magnitudeAt (double sampleRate, float frequency) const noexcept
    {
        const double w = 2.0 * 3.14159265358979323846 * frequency / sampleRate;
        const double c1 = std::cos (w), s1 = std::sin (w), c2 = std::cos (2 * w), s2 = std::sin (2 * w);
        const double nr = b0 + b1 * c1 + b2 * c2, ni = -(b1 * s1 + b2 * s2);
        const double dr = 1.0 + a1 * c1 + a2 * c2, di = -(a1 * s1 + a2 * s2);
        return (float) std::sqrt ((nr * nr + ni * ni) / (dr * dr + di * di));
    }

private:
    enum class Type { LowPass, HighPass, BandPass, Peak, LowShelf, HighShelf, Notch };

    void design (Type type, double sampleRate, float frequency, float q, float gainDb) noexcept
    {
        const float f = std::clamp (frequency, 10.0f, 0.49f * (float) sampleRate);
        const float w = 2.0f * kPi * f / (float) sampleRate;
        const float cosw = std::cos (w), sinw = std::sin (w);
        const float alpha = sinw / (2.0f * std::max (q, 0.05f));
        const float A = std::pow (10.0f, gainDb / 40.0f);

        float nb0 = 1, nb1 = 0, nb2 = 0, na0 = 1, na1 = 0, na2 = 0;
        switch (type)
        {
            case Type::LowPass:
                nb0 = (1 - cosw) * 0.5f; nb1 = 1 - cosw; nb2 = nb0;
                na0 = 1 + alpha; na1 = -2 * cosw; na2 = 1 - alpha;
                break;
            case Type::HighPass:
                nb0 = (1 + cosw) * 0.5f; nb1 = -(1 + cosw); nb2 = nb0;
                na0 = 1 + alpha; na1 = -2 * cosw; na2 = 1 - alpha;
                break;
            case Type::BandPass:   // constant 0 dB peak gain
                nb0 = alpha; nb1 = 0; nb2 = -alpha;
                na0 = 1 + alpha; na1 = -2 * cosw; na2 = 1 - alpha;
                break;
            case Type::Notch:
                nb0 = 1; nb1 = -2 * cosw; nb2 = 1;
                na0 = 1 + alpha; na1 = -2 * cosw; na2 = 1 - alpha;
                break;
            case Type::Peak:
                nb0 = 1 + alpha * A; nb1 = -2 * cosw; nb2 = 1 - alpha * A;
                na0 = 1 + alpha / A; na1 = -2 * cosw; na2 = 1 - alpha / A;
                break;
            case Type::LowShelf:
            {
                const float s = 2 * std::sqrt (A) * alpha;
                nb0 = A * ((A + 1) - (A - 1) * cosw + s);
                nb1 = 2 * A * ((A - 1) - (A + 1) * cosw);
                nb2 = A * ((A + 1) - (A - 1) * cosw - s);
                na0 = (A + 1) + (A - 1) * cosw + s;
                na1 = -2 * ((A - 1) + (A + 1) * cosw);
                na2 = (A + 1) + (A - 1) * cosw - s;
                break;
            }
            case Type::HighShelf:
            {
                const float s = 2 * std::sqrt (A) * alpha;
                nb0 = A * ((A + 1) + (A - 1) * cosw + s);
                nb1 = -2 * A * ((A - 1) + (A + 1) * cosw);
                nb2 = A * ((A + 1) + (A - 1) * cosw - s);
                na0 = (A + 1) - (A - 1) * cosw + s;
                na1 = 2 * ((A - 1) - (A + 1) * cosw);
                na2 = (A + 1) - (A - 1) * cosw - s;
                break;
            }
        }

        b0 = nb0 / na0; b1 = nb1 / na0; b2 = nb2 / na0;
        a1 = na1 / na0; a2 = na2 / na0;
    }

    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    float z1 = 0.0f, z2 = 0.0f;
};

/** Band model shared by the EQ DSP and the EQ display. */
enum class EqBandType { Bell, LowShelf, HighShelf, LowCut, HighCut, Notch, BandPass, NumTypes };

struct EqBand
{
    bool on = false;
    EqBandType type = EqBandType::Bell;
    float frequency = 1000.0f, gainDb = 0.0f, q = 1.0f;
    int slope = 1;   // cuts: 0..3 = 12 / 24 / 36 / 48 dB/oct
};

inline constexpr int kMaxEqStages = 4;

/** True for the band types with a gain (the node moves up / down). */
inline bool eqBandHasGain (EqBandType type) noexcept
{
    return type == EqBandType::Bell || type == EqBandType::LowShelf || type == EqBandType::HighShelf;
}

/** Designs the cascade for a band; returns the number of active stages. */
inline int designEqBand (const EqBand& band, double sampleRate, std::array<RbjBiquad, kMaxEqStages>& stages) noexcept
{
    if (! band.on)
        return 0;

    switch (band.type)
    {
        case EqBandType::Bell:      stages[0].setPeak (sampleRate, band.frequency, band.q, band.gainDb); return 1;
        case EqBandType::LowShelf:  stages[0].setLowShelf (sampleRate, band.frequency, band.gainDb, std::min (band.q, 2.0f)); return 1;
        case EqBandType::HighShelf: stages[0].setHighShelf (sampleRate, band.frequency, band.gainDb, std::min (band.q, 2.0f)); return 1;
        case EqBandType::Notch:     stages[0].setNotch (sampleRate, band.frequency, band.q); return 1;
        case EqBandType::BandPass:  stages[0].setBandPass (sampleRate, band.frequency, band.q); return 1;
        case EqBandType::LowCut:
        case EqBandType::HighCut:
        {
            // Butterworth cascade of order 2 * n; the band's Q adds resonance to the sharpest stage.
            const int n = std::clamp (band.slope, 0, 3) + 1;
            const int order = 2 * n;
            for (int k = 0; k < n; ++k)
            {
                float q = 1.0f / (2.0f * std::sin ((2.0f * (float) k + 1.0f) * kPi / (2.0f * (float) order)));
                if (k == 0)
                    q *= band.q / 0.7071f;
                if (band.type == EqBandType::LowCut) stages[(size_t) k].setHighPass (sampleRate, band.frequency, q);
                else                                 stages[(size_t) k].setLowPass (sampleRate, band.frequency, q);
            }
            return n;
        }
        case EqBandType::NumTypes: break;
    }
    return 0;
}

/** Magnitude (dB) of one band at `frequency`, for drawing. */
inline float eqBandMagnitudeDb (const EqBand& band, double sampleRate, float frequency) noexcept
{
    std::array<RbjBiquad, kMaxEqStages> stages;
    const int n = designEqBand (band, sampleRate, stages);
    float magnitude = 1.0f;
    for (int s = 0; s < n; ++s)
        magnitude *= stages[(size_t) s].magnitudeAt (sampleRate, frequency);
    return 20.0f * std::log10 (std::max (magnitude, 1.0e-6f));
}

/**
    Lock-free "latest samples" ring for visualisation (spectrum analysers).
    One writer (audio thread) continuously overwrites; readers copy the most
    recent N samples. A reader racing the writer may see a few samples from
    the next block at the oldest end of its window: harmless for a display.
*/
template <int Capacity>
class SampleRing
{
public:
    static_assert ((Capacity & (Capacity - 1)) == 0, "capacity must be a power of two");

    void push (const float* samples, int numSamples) noexcept
    {
        const uint32_t w = writeIndex.load (std::memory_order_relaxed);
        for (int i = 0; i < numSamples; ++i)
            buffer[(size_t) ((w + (uint32_t) i) & (uint32_t) (Capacity - 1))].store (samples[i], std::memory_order_relaxed);
        writeIndex.store (w + (uint32_t) numSamples, std::memory_order_release);   // wraps: unsigned, masked
    }

    /** Copies the latest `numSamples` (<= Capacity), oldest first. */
    void readLatest (float* destination, int numSamples) const noexcept
    {
        const uint32_t w = writeIndex.load (std::memory_order_acquire);
        for (int i = 0; i < numSamples; ++i)
            destination[i] = buffer[(size_t) ((w - (uint32_t) numSamples + (uint32_t) i) & (uint32_t) (Capacity - 1))].load (std::memory_order_relaxed);
    }

private:
    std::array<std::atomic<float>, Capacity> buffer {};
    std::atomic<uint32_t> writeIndex { 0 };
};

} // namespace kumdrums::dsp
