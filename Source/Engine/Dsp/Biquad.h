#pragma once

#include <cmath>

namespace kumdrums::dsp
{

/** Stereo RBJ biquad (transposed direct form II). Coefficients computed on the audio thread, no allocation. */
class Biquad
{
public:
    enum class Type { HighPass, LowShelf, Peak, HighShelf };

    void setup (Type type, double sampleRate, double freq, double gainDb, double q) noexcept
    {
        freq = std::fmin (std::fmax (freq, 10.0), sampleRate * 0.45);
        const double w0 = 2.0 * 3.141592653589793 * freq / sampleRate;
        const double cs = std::cos (w0), sn = std::sin (w0);
        const double A = std::pow (10.0, gainDb / 40.0);
        double b0 = 1, b1 = 0, b2 = 0, a0 = 1, a1 = 0, a2 = 0;

        switch (type)
        {
            case Type::HighPass:
            {
                const double alpha = sn / (2.0 * q);
                b0 = (1.0 + cs) * 0.5; b1 = -(1.0 + cs); b2 = (1.0 + cs) * 0.5;
                a0 = 1.0 + alpha; a1 = -2.0 * cs; a2 = 1.0 - alpha;
                break;
            }
            case Type::Peak:
            {
                const double alpha = sn / (2.0 * q);
                b0 = 1.0 + alpha * A; b1 = -2.0 * cs; b2 = 1.0 - alpha * A;
                a0 = 1.0 + alpha / A; a1 = -2.0 * cs; a2 = 1.0 - alpha / A;
                break;
            }
            case Type::LowShelf:
            {
                const double alpha = sn / 2.0 * std::sqrt (2.0), s = 2.0 * std::sqrt (A) * alpha;
                b0 = A * ((A + 1) - (A - 1) * cs + s);
                b1 = 2 * A * ((A - 1) - (A + 1) * cs);
                b2 = A * ((A + 1) - (A - 1) * cs - s);
                a0 = (A + 1) + (A - 1) * cs + s;
                a1 = -2 * ((A - 1) + (A + 1) * cs);
                a2 = (A + 1) + (A - 1) * cs - s;
                break;
            }
            case Type::HighShelf:
            {
                const double alpha = sn / 2.0 * std::sqrt (2.0), s = 2.0 * std::sqrt (A) * alpha;
                b0 = A * ((A + 1) + (A - 1) * cs + s);
                b1 = -2 * A * ((A - 1) + (A + 1) * cs);
                b2 = A * ((A + 1) + (A - 1) * cs - s);
                a0 = (A + 1) - (A - 1) * cs + s;
                a1 = 2 * ((A - 1) - (A + 1) * cs);
                a2 = (A + 1) - (A - 1) * cs - s;
                break;
            }
        }

        c[0] = (float) (b0 / a0); c[1] = (float) (b1 / a0); c[2] = (float) (b2 / a0);
        c[3] = (float) (a1 / a0); c[4] = (float) (a2 / a0);
    }

    void reset() noexcept { z[0][0] = z[0][1] = z[1][0] = z[1][1] = 0.0f; }

    void process (float* left, float* right, int n) noexcept
    {
        processChannel (left, n, z[0]);
        processChannel (right, n, z[1]);
    }

private:
    void processChannel (float* x, int n, float* s) const noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            const float in = x[i];
            const float out = c[0] * in + s[0];
            s[0] = c[1] * in - c[3] * out + s[1];
            s[1] = c[2] * in - c[4] * out;
            x[i] = out;
        }
        // Flush denormals
        if (std::fabs (s[0]) < 1.0e-15f) s[0] = 0.0f;
        if (std::fabs (s[1]) < 1.0e-15f) s[1] = 0.0f;
    }

    float c[5] { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    float z[2][2] {};
};

} // namespace kumdrums::dsp
