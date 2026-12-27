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
    for (int k = 0; k < 4; ++k) { vuEnv[k] = 0.0f; ppmEnv[k] = 0.0f; }
    result = Result{};
}

void VuPpm::process (const float* left, const float* right, int numSamples)
{
    const float vuOffset  = vuCal;    // dBFS que marca 0 VU
    const float ppmOffset = ppmCal;   // dBFS que marca PPM 4

    for (int i = 0; i < numSamples; ++i)
    {
        const float l = left  ? left[i]  : 0.0f;
        const float r = right ? right[i] : l;
        const float x[4] = { std::fabs (l), std::fabs (r),
                             std::fabs (0.5f * (l + r)), std::fabs (0.5f * (l - r)) };

        for (int k = 0; k < 4; ++k)
        {
            vuEnv[k] = vuCoef * vuEnv[k] + (1.0f - vuCoef) * x[k];
            const float a = (x[k] > ppmEnv[k]) ? ppmAttack : ppmRelease;
            ppmEnv[k] = a * ppmEnv[k] + (1.0f - a) * x[k];
        }
    }

    auto toDb = [] (float v) { return 20.0f * std::log10 (std::max (1e-6f, v)); };
    result.vuL = toDb (vuEnv[0]) - vuOffset;
    result.vuR = toDb (vuEnv[1]) - vuOffset;
    result.vuM = toDb (vuEnv[2]) - vuOffset;
    result.vuS = toDb (vuEnv[3]) - vuOffset;
    result.ppmL = toDb (ppmEnv[0]) - ppmOffset;
    result.ppmR = toDb (ppmEnv[1]) - ppmOffset;
    result.ppmM = toDb (ppmEnv[2]) - ppmOffset;
    result.ppmS = toDb (ppmEnv[3]) - ppmOffset;
}
