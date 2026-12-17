#include "VuPpm.h"
#include <cmath>
#include <algorithm>

void VuPpm::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;

    // VU: 300 ms integration -> one-pole with time constant 0.3 s.
    vuCoef = (float) std::exp (-1.0 / (0.300 * sr));

    // PPM: ~10 ms attack, ~1.5 s release (IEC/DIN-style quasi peak).
    ppmAttack  = (float) std::exp (-1.0 / (0.010 * sr));
    ppmRelease = (float) std::exp (-1.0 / (1.500 * sr));

    reset();
}

void VuPpm::reset()
{
    vuEnvL = vuEnvR = 0.0f;
    ppmEnvL = ppmEnvR = 0.0f;
    result = Result{};
}

void VuPpm::process (const float* left, const float* right, int numSamples)
{
    const float vuOffset  = vuCal;    // dBFS that reads 0 VU
    const float ppmOffset = ppmCal;   // dBFS that reads PPM 4

    for (int i = 0; i < numSamples; ++i)
    {
        const float l = std::fabs (left  ? left[i]  : 0.0f);
        const float r = std::fabs (right ? right[i] : (left ? left[i] : 0.0f));

        vuEnvL = vuCoef * vuEnvL + (1.0f - vuCoef) * l;
        vuEnvR = vuCoef * vuEnvR + (1.0f - vuCoef) * r;

        const float aL = (l > ppmEnvL) ? ppmAttack : ppmRelease;
        const float aR = (r > ppmEnvR) ? ppmAttack : ppmRelease;
        ppmEnvL = aL * ppmEnvL + (1.0f - aL) * l;
        ppmEnvR = aR * ppmEnvR + (1.0f - aR) * r;

        if (i == numSamples - 1)
        {
            auto toDb = [] (float v) { return 20.0f * std::log10 (std::max (1e-6f, v)); };

            result.vuL = toDb (vuEnvL) - vuOffset;
            result.vuR = toDb (vuEnvR) - vuOffset;
            result.vuM = 0.5f * (result.vuL + result.vuR);
            result.vuS = std::max (result.vuL, result.vuR);

            result.ppmL = toDb (ppmEnvL) - ppmOffset;
            result.ppmR = toDb (ppmEnvR) - ppmOffset;
            result.ppmM = 0.5f * (result.ppmL + result.ppmR);
            result.ppmS = std::max (result.ppmL, result.ppmR);
        }
    }

    (void) usePpm;
}
