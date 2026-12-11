#pragma once

#include <algorithm>
#include <cmath>

namespace kumdrums::dsp
{

/**
    Stereo-linked noise gate for close mics: opens instantly-ish (0.3 ms)
    when the level passes the threshold, holds 20 ms after it falls 4 dB
    below it, then closes with the release time. Closed = silence.
*/
class Gate
{
public:
    void prepare (double newSampleRate) noexcept
    {
        sampleRate = newSampleRate;
        detectorCoeff = coeff (0.005);
        openCoeff = coeff (0.0003);
        holdLength = (int) (0.02 * sampleRate);
        reset();
    }

    void reset() noexcept { envelope = 0.0f; gain = 1.0f; holdLeft = 0; open = true; }

    void setParameters (float thresholdDb, float releaseMs) noexcept
    {
        openLevel = std::pow (10.0f, thresholdDb * 0.05f);
        closeLevel = openLevel * 0.63f;   // -4 dB hysteresis
        releaseCoeff = coeff (std::max (1.0, (double) releaseMs) * 0.001);
    }

    void process (float* left, float* right, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            const float peak = std::max (std::fabs (left[i]), std::fabs (right[i]));
            envelope = std::max (peak, envelope * detectorCoeff);

            if (envelope >= openLevel)
            {
                open = true;
                holdLeft = holdLength;
            }
            else if (open && envelope < closeLevel)
            {
                if (holdLeft > 0) --holdLeft;
                else open = false;
            }

            if (open)
                gain = 1.0f + (gain - 1.0f) * openCoeff;
            else
                gain *= releaseCoeff;

            left[i] *= gain;
            right[i] *= gain;
        }
    }

    bool isOpen() const noexcept { return open; }
    float getGain() const noexcept { return gain; }

private:
    float coeff (double seconds) const noexcept { return (float) std::exp (-1.0 / (seconds * sampleRate)); }

    double sampleRate = 44100.0;
    float openLevel = 0.01f, closeLevel = 0.0063f;
    float envelope = 0.0f, gain = 1.0f;
    float detectorCoeff = 0.0f, openCoeff = 0.0f, releaseCoeff = 0.0f;
    int holdLength = 0, holdLeft = 0;
    bool open = true;
};

/**
    Transient shaper (level independent): a fast and a slow envelope tell the
    attack (fast above slow) from the sustain (slow above fast). ATTACK and
    SUSTAIN (-1..1) boost or cut each part by up to 12 dB.
*/
class TransientShaper
{
public:
    void prepare (double newSampleRate) noexcept
    {
        sampleRate = newSampleRate;
        fastAttack = coeff (0.0005); fastRelease = coeff (0.030);
        slowAttack = coeff (0.015);  slowRelease = coeff (0.250);
        reset();
    }

    void reset() noexcept { fast = slow = 0.0f; }

    void setParameters (float attack, float sustain) noexcept
    {
        attackDb = std::clamp (attack, -1.0f, 1.0f) * maxDb;
        sustainDb = std::clamp (sustain, -1.0f, 1.0f) * maxDb;
    }

    bool isNeutral() const noexcept { return attackDb == 0.0f && sustainDb == 0.0f; }

    /** Envelopes back at rest: silence can be skipped without freezing a stale state. */
    bool isSettled() const noexcept { return fast < 1.0e-5f && slow < 1.0e-5f; }

    void process (float* left, float* right, int n) noexcept
    {
        constexpr float dbToNeper = 0.11512925f;   // ln (10) / 20

        for (int i = 0; i < n; ++i)
        {
            const float x = std::max (std::fabs (left[i]), std::fabs (right[i]));
            fast = x + (fast - x) * (x > fast ? fastAttack : fastRelease);
            slow = x + (slow - x) * (x > slow ? slowAttack : slowRelease);

            float db = 0.0f;
            if (fast > slow && fast > 1.0e-6f)      db = attackDb * (fast - slow) / fast;
            else if (slow > fast && slow > 1.0e-6f) db = sustainDb * (slow - fast) / slow;

            const float g = std::exp (db * dbToNeper);
            left[i] *= g;
            right[i] *= g;
        }
    }

private:
    static constexpr float maxDb = 12.0f;
    float coeff (double seconds) const noexcept { return (float) std::exp (-1.0 / (seconds * sampleRate)); }

    double sampleRate = 44100.0;
    float fast = 0.0f, slow = 0.0f;
    float fastAttack = 0, fastRelease = 0, slowAttack = 0, slowRelease = 0;
    float attackDb = 0.0f, sustainDb = 0.0f;
};

} // namespace kumdrums::dsp
