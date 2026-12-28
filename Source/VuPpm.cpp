#include "VuPpm.h"
#include <cmath>
#include <algorithm>

void VuPpm::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;

    // VU (IEC 60268-17): subida al 99 % en 300 ms. Para un filtro de un polo,
    // 99 % se alcanza en ln(100) constantes de tiempo -> tau = 0.300 / ln(100).
    vuCoef = (float) std::exp (-1.0 / ((0.300 / std::log (100.0)) * sr));

    // PPM: ~10 ms attack, ~1.5 s release (IEC/DIN-style quasi peak).
    ppmAttack  = (float) std::exp (-1.0 / (0.010 * sr));
    ppmRelease = (float) std::exp (-1.0 / (1.500 * sr));

    reset();
}

void VuPpm::reset()
{
    for (int k = 0; k < 4; ++k) { vuPowEnv[k] = 0.0; ppmEnv[k] = 0.0f; }
    result = Result{};
}

void VuPpm::process (const float* left, const float* right, int numSamples)
{
    const float vuOffset  = vuCal;    // dBFS que marca 0 VU
    const float ppmOffset = ppmCal;   // dBFS que marca PPM 4

    const double vuC = double (vuCoef);

    for (int i = 0; i < numSamples; ++i)
    {
        const float l = left  ? left[i]  : 0.0f;
        const float r = right ? right[i] : l;
        const float s[4] = { l, r, 0.5f * (l + r), 0.5f * (l - r) };

        for (int k = 0; k < 4; ++k)
        {
            // VU v0.46: un polo sobre la potencia (x^2); la lectura es
            // 10*log10(potencia) - calibracion (equivale a 20log10(RMS)).
            const double p = double (s[k]) * double (s[k]);
            vuPowEnv[k] = vuC * vuPowEnv[k] + (1.0 - vuC) * p;

            const float a = std::fabs (s[k]);
            const float c = (a > ppmEnv[k]) ? ppmAttack : ppmRelease;
            ppmEnv[k] = c * ppmEnv[k] + (1.0f - c) * a;
        }
    }

    auto toDb  = [] (float v)  { return 20.0f * std::log10 (std::max (1e-6f, v)); };
    auto powDb = [] (double v) { return float (10.0 * std::log10 (std::max (1e-12, v))); };
    result.vuL = powDb (vuPowEnv[0]) - vuOffset;
    result.vuR = powDb (vuPowEnv[1]) - vuOffset;
    result.vuM = powDb (vuPowEnv[2]) - vuOffset;
    result.vuS = powDb (vuPowEnv[3]) - vuOffset;
    result.ppmL = toDb (ppmEnv[0]) - ppmOffset;
    result.ppmR = toDb (ppmEnv[1]) - ppmOffset;
    result.ppmM = toDb (ppmEnv[2]) - ppmOffset;
    result.ppmS = toDb (ppmEnv[3]) - ppmOffset;
}
