#pragma once

#include <cmath>

// Direct-form II transposed biquad (5 coefficients).
struct Biquad
{
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    float z1 = 0.0f, z2 = 0.0f;

    void reset() noexcept { z1 = z2 = 0.0f; }

    inline float process (float x) noexcept
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

    // RBJ low-pass / high-pass used by the monitor filters and band
    // audition helpers. v0.82: Q ajustable (default 1.0; antes Butterworth 0.7071).
    static Biquad lowPass (float fc, float sr, float q = 1.0f) noexcept
    {
        fc = fc < 1.0f ? 1.0f : (fc > 0.49f * sr ? 0.49f * sr : fc); // v0.84: estabilidad lejos de Nyquist
        Biquad b;
        const float w0 = 2.0f * 3.14159265358979323846f * fc / sr;
        const float cosw = std::cos (w0);
        const float alpha = std::sin (w0) / (2.0f * (q < 0.05f ? 0.05f : q));
        const float a0 = 1.0f + alpha;
        b.b0 = ((1.0f - cosw) * 0.5f) / a0;
        b.b1 = (1.0f - cosw) / a0;
        b.b2 = ((1.0f - cosw) * 0.5f) / a0;
        b.a1 = (-2.0f * cosw) / a0;
        b.a2 = (1.0f - alpha) / a0;
        return b;
    }

    static Biquad highPass (float fc, float sr, float q = 1.0f) noexcept
    {
        fc = fc < 1.0f ? 1.0f : (fc > 0.49f * sr ? 0.49f * sr : fc); // v0.84: estabilidad lejos de Nyquist
        Biquad b;
        const float w0 = 2.0f * 3.14159265358979323846f * fc / sr;
        const float cosw = std::cos (w0);
        const float alpha = std::sin (w0) / (2.0f * (q < 0.05f ? 0.05f : q));
        const float a0 = 1.0f + alpha;
        b.b0 = ((1.0f + cosw) * 0.5f) / a0;
        b.b1 = (-(1.0f + cosw)) / a0;
        b.b2 = ((1.0f + cosw) * 0.5f) / a0;
        b.a1 = (-2.0f * cosw) / a0;
        b.a2 = (1.0f - alpha) / a0;
        return b;
    }
    // RBJ constant-skirt band-pass.
    static Biquad bandPass (float fc, float q, float sr) noexcept
    {
        Biquad b;
        const float w0    = 2.0f * 3.14159265358979323846f * fc / sr;
        const float cosw  = std::cos (w0);
        const float alpha = std::sin (w0) / (2.0f * q);
        const float a0    = 1.0f + alpha;

        b.b0 =  alpha / a0;
        b.b1 =  0.0f;
        b.b2 = -alpha / a0;
        b.a1 = (-2.0f * cosw) / a0;
        b.a2 = (1.0f - alpha) / a0;
        return b;
    }
};
