#include "VuPpm.h"
#include <cmath>
#include <algorithm>

void VuPpm::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;

    // v0.53: integrador de potencia de primer orden, tau = 300/ln(100)
    // = 65.14 ms (99 % de potencia a los 300 ms: RISE/FALLBACK de VUMT 2).
    // Sin resorte en serie: ver el analisis en VuPpm.h.
    vuCoef = (float) std::exp (-1.0 / (vuTauSec * sr));

    // PPM: ~10 ms attack, ~1.5 s release (IEC/DIN-style quasi peak).
    ppmAttack  = (float) std::exp (-1.0 / (0.010 * sr));
    ppmRelease = (float) std::exp (-1.0 / (1.500 * sr));

    reset();
}

void VuPpm::reset()
{
    for (int k = 0; k < 4; ++k)
    {
        vuPowEnv[k] = 0.0;
        ppmEnv[k] = 0.0f;
    }
    result = Result{};
}

void VuPpm::process (const float* left, const float* right, int numSamples)
{
    const float vuOffset  = vuCal;    // dBFS que marca 0 VU
    const float ppmOffset = ppmCal;   // dBFS que marca PPM 4

    const double vuC = double (vuCoef);

    // v0.53: picos intra-bloque (lineales) para el hold en hilo de audio.
    double vuPeakLin[4]  = { 0.0, 0.0, 0.0, 0.0 };
    float  ppmPeakLin[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

    for (int i = 0; i < numSamples; ++i)
    {
        const float l = left  ? left[i]  : 0.0f;
        const float r = right ? right[i] : l;
        const float s[4] = { l, r, 0.5f * (l + r), 0.5f * (l - r) };

        for (int k = 0; k < 4; ++k)
        {
            // VU v0.53: un unico polo sobre la potencia (x^2), tau 65.14 ms.
            // La tension del detector ES la aguja (sin resorte en serie).
            const double p = double (s[k]) * double (s[k]);
            vuPowEnv[k] = vuC * vuPowEnv[k] + (1.0 - vuC) * p;

            const double amp = std::sqrt (std::max (0.0, vuPowEnv[k]));

            if (amp > vuPeakLin[k])
                vuPeakLin[k] = amp;

            const float a = std::fabs (s[k]);
            const float c = (a > ppmEnv[k]) ? ppmAttack : ppmRelease;
            ppmEnv[k] = c * ppmEnv[k] + (1.0f - c) * a;

            if (ppmEnv[k] > ppmPeakLin[k])
                ppmPeakLin[k] = ppmEnv[k];
        }
    }

    auto toDb = [] (float v) { return 20.0f * std::log10 (std::max (1e-6f, v)); };
    result.vuL = toDb (float (std::sqrt (std::max (0.0, vuPowEnv[0])))) - vuOffset;
    result.vuR = toDb (float (std::sqrt (std::max (0.0, vuPowEnv[1])))) - vuOffset;
    result.vuM = toDb (float (std::sqrt (std::max (0.0, vuPowEnv[2])))) - vuOffset;
    result.vuS = toDb (float (std::sqrt (std::max (0.0, vuPowEnv[3])))) - vuOffset;
    result.ppmL = toDb (ppmEnv[0]) - ppmOffset;
    result.ppmR = toDb (ppmEnv[1]) - ppmOffset;
    result.ppmM = toDb (ppmEnv[2]) - ppmOffset;
    result.ppmS = toDb (ppmEnv[3]) - ppmOffset;
    result.vuPeakL = toDb (float (vuPeakLin[0])) - vuOffset;
    result.vuPeakR = toDb (float (vuPeakLin[1])) - vuOffset;
    result.vuPeakM = toDb (float (vuPeakLin[2])) - vuOffset;
    result.vuPeakS = toDb (float (vuPeakLin[3])) - vuOffset;
    result.ppmPeakL = toDb (ppmPeakLin[0]) - ppmOffset;
    result.ppmPeakR = toDb (ppmPeakLin[1]) - ppmOffset;
    result.ppmPeakM = toDb (ppmPeakLin[2]) - ppmOffset;
    result.ppmPeakS = toDb (ppmPeakLin[3]) - ppmOffset;
}
