#include "Loudness.h"
#include <cmath>
#include <algorithm>

void Loudness::designKWeighting (double fs)
{
    // Stage 1: high-shelf ("head") filter.
    {
        const double f0 = 1681.974450955533;
        const double G  = 3.999843853973347;
        const double Q  = 0.7071752369554196;
        const double K  = std::tan (3.14159265358979323846 * f0 / fs);
        const double Vh = std::pow (10.0, G / 20.0);
        const double Vb = std::pow (Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;

        shelfL.b0 = shelfR.b0 = (Vh + Vb * K / Q + K * K) / a0;
        shelfL.b1 = shelfR.b1 = 2.0 * (K * K - Vh) / a0;
        shelfL.b2 = shelfR.b2 = (Vh - Vb * K / Q + K * K) / a0;
        shelfL.a1 = shelfR.a1 = 2.0 * (K * K - 1.0) / a0;
        shelfL.a2 = shelfR.a2 = (1.0 - K / Q + K * K) / a0;
    }

    // Stage 2: RLB high-pass.
    {
        const double f0 = 38.13547087602444;
        const double Q  = 0.5003270373238773;
        const double K  = std::tan (3.14159265358979323846 * f0 / fs);

        hpL.b0 = hpR.b0 = 1.0;
        hpL.b1 = hpR.b1 = -2.0;
        hpL.b2 = hpR.b2 = 1.0;
        hpL.a1 = hpR.a1 = 2.0 * (K * K - 1.0) / (1.0 + K / Q + K * K);
        hpL.a2 = hpR.a2 = (1.0 - K / Q + K * K) / (1.0 + K / Q + K * K);
    }
}

void Loudness::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    designKWeighting (sr);

    momLen = std::max (1, (int) std::lround (0.400 * sr));
    stLen  = std::max (1, (int) std::lround (3.000 * sr));
    blockLen = std::max (1, (int) std::lround (0.100 * sr));

    momRing.assign ((size_t) momLen, 0.0);
    stRing.assign  ((size_t) stLen, 0.0);
    blockEnergy.clear();
    blockEnergy.reserve (36000);

    reset();
}

void Loudness::reset()
{
    shelfL.reset(); shelfR.reset(); hpL.reset(); hpR.reset();
    std::fill (momRing.begin(), momRing.end(), 0.0);
    std::fill (stRing.begin(), stRing.end(), 0.0);
    momSum = stSum = 0.0;
    momIdx = stIdx = 0;
    blockAccum = 0.0;
    blockSamples = 0;
    blockEnergy.clear();
    result = Result{};
}

void Loudness::process (const float* left, const float* right, int numSamples)
{
    if (momLen == 0) return;

    for (int i = 0; i < numSamples; ++i)
    {
        const double l = left  ? (double) left[i]  : 0.0;
        const double r = right ? (double) right[i] : l;

        const double yl = hpL.process (shelfL.process (l));
        const double yr = hpR.process (shelfR.process (r));
        const double s  = yl * yl + yr * yr;   // stereo channel weights = 1.0

        // Momentary ring (400 ms).
        momSum += s - momRing[(size_t) momIdx];
        momRing[(size_t) momIdx] = s;
        momIdx = (momIdx + 1) % momLen;

        // Short-term ring (3 s).
        stSum += s - stRing[(size_t) stIdx];
        stRing[(size_t) stIdx] = s;
        stIdx = (stIdx + 1) % stLen;

        // 100 ms blocks for integrated gating.
        blockAccum += s;
        if (++blockSamples >= blockLen)
        {
            blockEnergy.push_back (blockAccum / (double) blockLen);
            blockAccum = 0.0;
            blockSamples = 0;
            updateResult();
        }
    }

    // Keep a fast-responding readout between blocks.
    updateResult();
}

void Loudness::updateResult()
{
    auto loudnessOf = [] (double meanSquare)
    {
        return -0.691 + 10.0 * std::log10 (std::max (1e-12, meanSquare));
    };

    result.momentary = (float) loudnessOf (momSum / (double) momLen);
    result.shortTerm = (float) loudnessOf (stSum  / (double) stLen);

    result.maxMomentary = std::max (result.maxMomentary, result.momentary);
    result.maxShortTerm = std::max (result.maxShortTerm, result.shortTerm);

    // Integrated loudness with absolute (-70 LUFS) and relative (-10 LU) gating.
    if (! blockEnergy.empty())
    {
        std::vector<double> absGated;
        absGated.reserve (blockEnergy.size());

        for (double z : blockEnergy)
            if (loudnessOf (z) > -70.0)
                absGated.push_back (z);

        if (! absGated.empty())
        {
            double sum = 0.0;
            for (double z : absGated) sum += z;
            const double absMean = sum / (double) absGated.size();
            const double relGate = loudnessOf (absMean) - 10.0;

            double sum2 = 0.0;
            int n = 0;
            for (double z : absGated)
            {
                if (loudnessOf (z) > relGate) { sum2 += z; ++n; }
            }

            if (n > 0)
                result.integrated = (float) loudnessOf (sum2 / (double) n);
        }
    }
}
