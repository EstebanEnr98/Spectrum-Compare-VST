#include "VuPpm.h"
#include <cmath>
#include <algorithm>

void VuPpm::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;

    // v0.55: detector de potencia rapido (tau ~10 ms, solo promedia x^2
    // para entregar tension RMS instantanea) + resorte simetrico de
    // fabrica VUMT 2 (99 % a los 300 ms, overshoot 1.00 %). Ver VuPpm.h.
    vuCoef = (float) std::exp (-1.0 / (0.010 * sr));
    ballCoef = (float) std::exp (-1.0 / ((0.300 / 4.605170185988092) * sr)); // v0.56 integrador
    setPeakReleaseMs (peakReleaseMs); // v0.56: coeficiente con el SR actual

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
        needlePos[k] = 0.0;
        needleVel[k] = 0.0;
        peakEnv[k] = 0.0f;
        ballEnv[k] = 0.0;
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
            // v0.56: detector elegible (0 RMS tau10ms [fabrica] | 1 Rectificado
            // | 2 Pico) -> target en tension equivalente RMS de seno.
            double target = 0.0;

            if (detectorMode == 1)
            {
                target = double (std::fabs (s[k])) * 1.1107207345395915; // pi/(2*sqrt2)
            }
            else if (detectorMode == 2)
            {
                const float a = std::fabs (s[k]);
                peakEnv[k] = (a > peakEnv[k]) ? a
                                              : peakCoef * peakEnv[k] + (1.0f - peakCoef) * a;
                target = double (peakEnv[k]) * 0.7071067811865476; // 1/sqrt2 (cal seno)
            }
            else
            {
                const double p = double (s[k]) * double (s[k]);
                vuPowEnv[k] = vuC * vuPowEnv[k] + (1.0 - vuC) * p;
                target = std::sqrt (std::max (0.0, vuPowEnv[k]));
            }

            // v0.56: balistica elegible (0 Spec 300/1% [fabrica] | 1 Integrador
            // 1er orden tau65.14ms sobre target^2 | 2 Asimetrico rapido v0.50 |
            // 3 Resorte wn16.136/zeta.8263 formula 4/(zeta*t)).
            if (ballisticsMode == 1)
            {
                const double bc = double (ballCoef);
                ballEnv[k] = bc * ballEnv[k] + (1.0 - bc) * target * target;
                needlePos[k] = std::sqrt (std::max (0.0, ballEnv[k]));
            }
            else
            {
                double omA = vuOmegaAtk, ztA = vuZetaAtk, omR = vuOmegaRel, ztR = vuZetaRel;

                if (ballisticsMode == 2)
                {
                    omA = 23.87610399507741; ztA = 0.35;
                    omR = 13.823007675149641; ztR = 0.60;
                }
                else if (ballisticsMode == 3)
                {
                    omA = omR = 16.136;
                    ztA = ztR = 0.8263;
                }

                const double dt = 1.0 / sr;
                const bool attacking = target > needlePos[k];
                const double om = attacking ? omA : omR;
                const double zt = attacking ? ztA : ztR;
                const double acc = om * om * (target - needlePos[k])
                                   - 2.0 * zt * om * needleVel[k];
                needleVel[k] += acc * dt;
                needlePos[k] += needleVel[k] * dt;

                if (needlePos[k] < 0.0)
                {
                    needlePos[k] = 0.0;
                    needleVel[k] = std::max (0.0, needleVel[k]);
                }
            }

            if (needlePos[k] > vuPeakLin[k])
                vuPeakLin[k] = needlePos[k];

            const float a = std::fabs (s[k]);
            const float c = (a > ppmEnv[k]) ? ppmAttack : ppmRelease;
            ppmEnv[k] = c * ppmEnv[k] + (1.0f - c) * a;

            if (ppmEnv[k] > ppmPeakLin[k])
                ppmPeakLin[k] = ppmEnv[k];
        }
    }

    auto toDb = [] (float v) { return 20.0f * std::log10 (std::max (1e-6f, v)); };
    result.vuL = toDb (float (needlePos[0])) - vuOffset;
    result.vuR = toDb (float (needlePos[1])) - vuOffset;
    result.vuM = toDb (float (needlePos[2])) - vuOffset;
    result.vuS = toDb (float (needlePos[3])) - vuOffset;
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
