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
    // v0.58: coeficientes del modo Ideal (RISE/FALLBACK propios, 99 %/1 %
    // de DEFLEXION = tension: -ln(1-0.99^2) en ataque, -ln(0.01^2) en caida).
    ballCoefAtk = (float) std::exp (-1.0 / (((double) idealRiseMs / 1000.0 / 3.9170) * sr));
    ballCoefRel = (float) std::exp (-1.0 / (((double) idealFallMs / 1000.0 / 9.2103) * sr));
    setPeakReleaseMs (peakReleaseMs); // v0.56: coeficiente con el SR actual
    setValueReleaseMs (valueReleaseMs); // v0.63: coeficiente con el SR actual
    peakHoldSamples = 2.0 * sr; // v0.67: retencion del pico de 2 s (clavado en rafagas, como VUMT)
    // v0.62: ventana del detector medido y coeficientes de salida (SR actual)
    detWinN = std::max (1, (int) std::round (detWinMs / 1000.0 * sr));
    winRing.assign ((size_t) 4 * (size_t) detWinN, 0.0);
    updateOutCoefs();

    // PPM: ~10 ms attack, ~1.5 s release (IEC/DIN-style quasi peak).
    // v0.58: desde el preset por tipo cargado (default = el de siempre).
    ppmAttack  = (float) std::exp (-1.0 / (((double) ppmAtkMs / 1000.0) * sr));
    ppmRelease = (float) std::exp (-1.0 / (((double) ppmRelMs / 1000.0) * sr));

    reset();
}

void VuPpm::reset()
{
    for (int k = 0; k < 4; ++k)
    {
        vuPowEnv[k] = 0.0;
        powEnvP[k] = 0.0; // v0.60
        ppmEnv[k] = 0.0f;
        needlePos[k] = 0.0;
        needleVel[k] = 0.0;
        peakEnv[k] = 0.0f;
        ballEnv[k] = 0.0;
        winSum[k] = 0.0;      // v0.62
        outState1[k] = 0.0;   // v0.62
        outState2[k] = 0.0;   // v0.62
        outState3[k] = 0.0;   // v0.72
        needleOut[k] = 0.0;   // v0.62
        vuPeakDbfs[k] = 0.0;     // v0.66
        peakHoldCnt[k] = 0.0;    // v0.67
    }
    winIdx = 0; // v0.62
    std::fill (winRing.begin(), winRing.end(), 0.0); // v0.62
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
    double blkPk[4]      = { 0.0, 0.0, 0.0, 0.0 }; // v0.68: max |s| por canal en el bloque (LEDs)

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
            else if (detectorMode == 3)
            {
                // v0.60: P-norm — media de |x|^p con ventana tau10ms, raiz
                // p-esima y calibracion de seno (ver setDetectorP).
                // v0.62: en modo medido la ventana es rectangular de 5 ms
                // (media movil de |x|^p): su cola en tension tras una
                // rafaga cae rapido, como la aguja de referencia (con la
                // exponencial tau10ms la rafaga de 20 ms leia ~4 dB alto).
                // v0.72/73: en modo medido el detector es casi
                // rectificado promedio (p=0.975) calibrado por pico de
                // seno; fuera de ese modo sigue el P-norm elegible.
                const double pEff = measuredMode ? double (measuredDetP) : double (pNormP);
                const double ap = std::pow (double (std::fabs (s[k])), pEff);
                double meanP;
                if (measuredMode && detWinN > 0 && winRing.size() == (size_t) 4 * (size_t) detWinN)
                {
                    double* ring = winRing.data() + (size_t) k * (size_t) detWinN;
                    winSum[k] += ap - ring[winIdx];
                    ring[winIdx] = ap;
                    meanP = winSum[k] / double (detWinN);
                }
                else
                {
                    powEnvP[k] = vuC * powEnvP[k] + (1.0 - vuC) * ap;
                    meanP = powEnvP[k];
                }
                target = std::pow (std::max (0.0, meanP), 1.0 / pEff)
                       * double (measuredMode ? measuredDetCal : pNormCal); // v0.73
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
            if (idealMode)
            {
                const double t2 = target * target;
                // v0.58: en modo Ideal el polo depende del sentido (RISE/FALLBACK).
                const double bc = double (t2 > ballEnv[k] ? ballCoefAtk : ballCoefRel);
                ballEnv[k] = bc * ballEnv[k] + (1.0 - bc) * t2;
                needlePos[k] = std::sqrt (std::max (0.0, ballEnv[k]));
            }
            else
            {
                const double omA = vuOmegaAtk, ztA = vuZetaAtk, omR = vuOmegaRel, ztR = vuZetaRel;

                const double dt = 1.0 / sr;
                // v0.58: conmutacion por el sentido de la VELOCIDAD, no por
                // el error de posicion. Si manda el error, al cruzar el
                // objetivo pasa a gobernar el resorte de caida y la aguja
                // coastea muy por encima del OVERSHOOT pedido cuando
                // FALLBACK >> RISE (verificado offline: 9.8 % vs 3 % pedido).
                // Con velocidad, el pico de ataque conserva su % y la
                // caida desde el reposo sigue gobernada por FALLBACK.
                // v0.74: el modo medido conmuta por ERROR (identificado
                // en fit33/34); el resto conserva la regla v0.58.
                const bool attacking = measuredMode ? (target > needlePos[k])
                                                     : (needleVel[k] > 0.0);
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

            // v0.62: polos de salida del modo medido (tras el resorte);
            // en el resto de los modos pasan de largo. El sentido
            // ataque/caida del primer polo se decide contra la salida
            // del DETECTOR (target > estado), tal como se identifico
            // el ajuste en cadena (fit11: conmuta mejor las rafagas).
            // v0.74: en modo medido se decide contra la POSICION del
            // resorte (bal > estado), fit33/34.
            double bal = needlePos[k];
            if (outPolesOn)
            {
                const double c1 = (measuredMode ? bal : target) > outState1[k] ? double (outCoef1Atk) : double (outCoef1Rel); // v0.74
                outState1[k] = c1 * outState1[k] + (1.0 - c1) * bal;
                bal = outState1[k];
                if (outPole2Ms > 0.5f)
                {
                    outState2[k] = double (outCoef2) * outState2[k] + (1.0 - double (outCoef2)) * bal;
                    bal = outState2[k];
                }
                if (outPole3AtkMs > 0.5f) // v0.72: tercer polo (solo modo medido)
                {
                    const double c3 = bal > outState3[k] ? double (outCoef3Atk) : double (outCoef3Rel);
                    outState3[k] = c3 * outState3[k] + (1.0 - c3) * bal;
                    bal = outState3[k];
                }
            }
            needleOut[k] = bal;

            // v0.66: el numero derecho es el PICO de la senal en dBFS
            // (como VUMT: -15.0 en rafagas de 100 y 20 ms, cresta en
            // ruido). Ataque instantaneo a la muestra. v0.67: queda
            // RETENIDO 2 s en el pico (clavado en rafagas, como VUMT)
            // y recien entonces decae exponencialmente con la
            // constante vuMeterValueReleaseMs. Sin vuOffset.
            {
                const double pa = std::fabs (double (s[k]));
                if (pa > blkPk[k]) blkPk[k] = pa; // v0.68 (solo lectura; no afecta la medicion)
                if (pa >= vuPeakDbfs[k])
                {
                    vuPeakDbfs[k] = pa;
                    peakHoldCnt[k] = peakHoldSamples;
                }
                else if (peakHoldCnt[k] > 0.0)
                {
                    peakHoldCnt[k] -= 1.0;
                }
                else
                {
                    vuPeakDbfs[k] *= double (valueReleaseCoef);
                }
            }

            if (bal > vuPeakLin[k])
                vuPeakLin[k] = bal;

            const float a = std::fabs (s[k]);
            const float c = (a > ppmEnv[k]) ? ppmAttack : ppmRelease;
            ppmEnv[k] = c * ppmEnv[k] + (1.0f - c) * a;

            if (ppmEnv[k] > ppmPeakLin[k])
                ppmPeakLin[k] = ppmEnv[k];
        }

        if (measuredMode && detWinN > 0) // v0.62: el anillo avanza una vez por muestra
            winIdx = (winIdx + 1 >= detWinN) ? 0 : winIdx + 1;
    }

    auto toDb = [] (float v) { return 20.0f * std::log10 (std::max (1e-6f, v)); };
    result.vuL = toDb (float (needleOut[0])) - vuOffset; // v0.62: tras los polos de salida
    result.vuR = toDb (float (needleOut[1])) - vuOffset;
    result.vuM = toDb (float (needleOut[2])) - vuOffset;
    result.vuS = toDb (float (needleOut[3])) - vuOffset;
    result.vuValL = toDb (float (vuPeakDbfs[0])); // v0.66: pico dBFS (sin vuOffset)
    result.vuValR = toDb (float (vuPeakDbfs[1]));
    result.vuValM = toDb (float (vuPeakDbfs[2]));
    result.vuValS = toDb (float (vuPeakDbfs[3]));
    result.blkPeakDbL = toDb (float (blkPk[0])); // v0.68: dBFS sin offset
    result.blkPeakDbR = toDb (float (blkPk[1]));
    result.blkPeakDbM = toDb (float (blkPk[2]));
    result.blkPeakDbS = toDb (float (blkPk[3]));
    result.ppmL = toDb (ppmEnv[0]) - ppmOffset;
    result.ppmR = toDb (ppmEnv[1]) - ppmOffset;
    result.ppmM = toDb (ppmEnv[2]) - ppmOffset;
    result.ppmS = toDb (ppmEnv[3]) - ppmOffset;
    result.vuPeakL = toDb (float (vuPeakLin[0])) - vuOffset;
    result.vuPeakR = toDb (float (vuPeakLin[1])) - vuOffset;
    result.vuPeakM = toDb (float (vuPeakLin[2])) - vuOffset;
    result.vuPeakS = toDb (float (vuPeakLin[3])) - vuOffset;
    result.ppmPeakL = toDb (ppmPeakLin[0]) - ppmOffset + ppmTypeOffset;
    result.ppmPeakR = toDb (ppmPeakLin[1]) - ppmOffset + ppmTypeOffset;
    result.ppmPeakM = toDb (ppmPeakLin[2]) - ppmOffset + ppmTypeOffset;
    result.ppmPeakS = toDb (ppmPeakLin[3]) - ppmOffset + ppmTypeOffset;
}

// v0.58: resuelve (wn, zeta) del resorte spec desde RISE/FALLBACK/OVERSHOOT
// simulando el escalon a 4 kHz y bisecando wn hasta que el primer cruce del
// 99 % (ataque) / la caida al 1 % (release) caigan en el tiempo pedido.
// zeta sale de la formula de sobreoscilacion de tension de un 2o orden
// (os = exp(-pi*zeta/sqrt(1-zeta^2))). VU-mode 0 simula la cascada completa
// (detector de potencia tau 10 ms + resorte, como la solucion de fabrica
// v0.55); VU-mode 1 simula el resorte puro. Se lo llama solo cuando cambian
// los ajustes (el procesador cachea), asi que el costo es ocasional.
void VuPpm::setSpecBallistics (double riseMs, double fallMs, double overshootPct, int vuMode)
{
    riseMs = std::clamp (riseMs, 10.0, 5000.0);
    fallMs = std::clamp (fallMs, 10.0, 5000.0);

    if (vuMode == 2) // Ideal: integrador de primer orden, sin overshoot.
    {
        // Tiempos medidos en DEFLEXION (tension): el polo de potencia debe
        // llegar al 0.99^2 a RISE y al 0.01^2 a FALLBACK.
        idealMode = true;
        idealRiseMs = float (riseMs);
        idealFallMs = float (fallMs);
        ballCoefAtk = (float) std::exp (-1.0 / ((riseMs / 1000.0 / 3.9170) * sr));
        ballCoefRel = (float) std::exp (-1.0 / ((fallMs / 1000.0 / 9.2103) * sr));
        return;
    }

    idealMode = false;

    // v0.62: modo medido — constantes fijas identificadas en cadena
    // (vu-tests/); ver la nota en VuPpm.h. No pasa por el solver.
    measuredMode = (vuMode == 3);
    outPolesOn = measuredMode;
    if (measuredMode)
    {
        // v0.72/73: constantes del ajuste conjunto (ver VuPpm.h)
        vuOmegaAtk = 45.8391; vuZetaAtk = 0.6788;
        vuOmegaRel = 46.1407; vuZetaRel = 0.4387;
        outPole1AtkMs = 32.9009f; outPole1RelMs = 26.5402f; outPole2Ms = 23.5777f;
        outPole3AtkMs = 45.4498f; outPole3RelMs = 42.9395f;
        measuredDetP = 0.975f;
        {
            const double mp = std::tgamma (0.5 * (double (measuredDetP) + 1.0))
                            / (std::sqrt (3.141592653589793) * std::tgamma (0.5 * (double (measuredDetP) + 2.0)));
            measuredDetCal = float (1.0 / std::pow (mp, 1.0 / double (measuredDetP))); // cal. por pico
        }
        detWinMs = 18.75; // v0.74 (N=900 a 48 kHz)
        detWinN = std::max (1, (int) std::round (detWinMs / 1000.0 * sr));
        winRing.assign ((size_t) 4 * (size_t) detWinN, 0.0);
        for (int k = 0; k < 4; ++k)
        {
            winSum[k] = 0.0;
            outState1[k] = 0.0;
            outState2[k] = 0.0;
            outState3[k] = 0.0; // v0.72
        }
        winIdx = 0;
        updateOutCoefs();
        return;
    }
    outPole1AtkMs = outPole1RelMs = outPole2Ms = 0.0f;
    outPole3AtkMs = outPole3RelMs = 0.0f; // v0.72
    updateOutCoefs();

    constexpr double kPi = 3.141592653589793;
    double zeta = 1.0; // overshoot 0 % = criticamente amortiguado
    if (overshootPct > 0.001)
    {
        const double os = std::clamp (overshootPct / 100.0, 0.0005, 0.95);
        const double l = -std::log (os);
        zeta = std::clamp (l / std::sqrt (kPi * kPi + l * l), 0.05, 1.0);
    }

    const bool cascade = (vuMode == 0);
    const double dt = 0.00025; // 0.25 ms

    auto simTimeMs = [&] (double om, bool attack) -> double
    {
        double powEnv = attack ? 0.0 : 1.0;
        double y = attack ? 0.0 : 1.0;
        double v = 0.0;
        const double detA = 1.0 - std::exp (-dt / 0.010);
        const double tMax = 6000.0;
        for (double t = 0.0; t < tMax; t += dt * 1000.0)
        {
            double target;
            if (cascade)
            {
                powEnv += ((attack ? 1.0 : 0.0) - powEnv) * detA;
                target = std::sqrt (std::max (0.0, powEnv));
            }
            else
            {
                target = attack ? 1.0 : 0.0;
            }

            const double acc = om * om * (target - y) - 2.0 * zeta * om * v;
            v += acc * dt;
            y += v * dt;
            if (y < 0.0) { y = 0.0; v = std::max (0.0, v); }
            if (attack ? (y >= 0.99) : (y <= 0.01))
                return t;
        }
        return tMax;
    };

    auto solveOmega = [&] (double wantMs, bool attack) -> double
    {
        double lo = 0.2, hi = 400.0; // simTime decrece al subir wn
        for (int i = 0; i < 30; ++i)
        {
            const double mid = std::sqrt (lo * hi);
            if (simTimeMs (mid, attack) > wantMs) lo = mid; else hi = mid;
        }
        return std::sqrt (lo * hi);
    };

    vuOmegaAtk = solveOmega (riseMs, true);
    vuZetaAtk = zeta;
    vuOmegaRel = solveOmega (fallMs, false);
    vuZetaRel = zeta;
}

// v0.62: coeficientes de los polos de salida segun el SR actual.
void VuPpm::updateOutCoefs() noexcept
{
    outCoef1Atk = outPole1AtkMs > 0.5f ? (float) std::exp (-1.0 / (((double) outPole1AtkMs / 1000.0) * sr)) : 0.0f;
    outCoef1Rel = outPole1RelMs > 0.5f ? (float) std::exp (-1.0 / (((double) outPole1RelMs / 1000.0) * sr)) : 0.0f;
    outCoef2    = outPole2Ms    > 0.5f ? (float) std::exp (-1.0 / (((double) outPole2Ms    / 1000.0) * sr)) : 0.0f;
    outCoef3Atk = outPole3AtkMs > 0.5f ? (float) std::exp (-1.0 / (((double) outPole3AtkMs / 1000.0) * sr)) : 0.0f; // v0.72
    outCoef3Rel = outPole3RelMs > 0.5f ? (float) std::exp (-1.0 / (((double) outPole3RelMs / 1000.0) * sr)) : 0.0f; // v0.72
}
