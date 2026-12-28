#include "VuPpm.h"
#include <cmath>
#include <algorithm>

void VuPpm::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;

    // v0.48: detector de potencia RAPIDO (tau ~10 ms): solo promedia x^2
    // para entregar la tension RMS instantanea al resorte de la aguja, que
    // aporta la balistica completa (~300 ms). En v0.46 el propio detector
    // era el de 300 ms (tau = 0.300/ln(100)) y en v0.47 quedo en serie con
    // el resorte: doble suavizado, picos aplastados.
    vuCoef = (float) std::exp (-1.0 / (0.010 * sr));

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
    }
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
            // VU v0.46: un polo sobre la potencia (x^2).
            const double p = double (s[k]) * double (s[k]);
            vuPowEnv[k] = vuC * vuPowEnv[k] + (1.0 - vuC) * p;

            // v0.47/v0.49: aguja analogica de segundo orden (resorte
            // subamortiguado sobre la tension del detector sqrt(potencia)),
            // asimetrica ataque/caida. Euler explicito: wn*dt << 1 a
            // cualquier SR de audio, estable.
            {
                const double target = std::sqrt (std::max (0.0, vuPowEnv[k]));
                const double dt = 1.0 / sr;
                const bool attacking = target > needlePos[k];
                const double om = attacking ? vuOmegaAtk : vuOmegaRel;
                const double zt = attacking ? vuZetaAtk : vuZetaRel;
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

            const float a = std::fabs (s[k]);
            const float c = (a > ppmEnv[k]) ? ppmAttack : ppmRelease;
            ppmEnv[k] = c * ppmEnv[k] + (1.0f - c) * a;
        }
    }

    auto toDb = [] (float v) { return 20.0f * std::log10 (std::max (1e-6f, v)); };
    // La lectura VU sale de la posicion de la aguja (tension), no del detector:
    // en regimen permanente ambas coinciden (aguja asentada = sqrt(potencia)).
    result.vuL = toDb (float (needlePos[0])) - vuOffset;
    result.vuR = toDb (float (needlePos[1])) - vuOffset;
    result.vuM = toDb (float (needlePos[2])) - vuOffset;
    result.vuS = toDb (float (needlePos[3])) - vuOffset;
    result.ppmL = toDb (ppmEnv[0]) - ppmOffset;
    result.ppmR = toDb (ppmEnv[1]) - ppmOffset;
    result.ppmM = toDb (ppmEnv[2]) - ppmOffset;
    result.ppmS = toDb (ppmEnv[3]) - ppmOffset;
}
