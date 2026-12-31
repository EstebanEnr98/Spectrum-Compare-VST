#include "DynamicRange.h"
#include <cmath>
#include <algorithm>

void DynamicRange::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    len = std::max (1, (int) std::lround (3.0 * sr));
    ringL.assign ((size_t) len, 0.0);
    ringR.assign ((size_t) len, 0.0);
    reset();
}

void DynamicRange::reset()
{
    std::fill (ringL.begin(), ringL.end(), 0.0);
    std::fill (ringR.begin(), ringR.end(), 0.0);
    sumL = sumR = 0.0;
    idx = 0;
    peakL = peakR = 0.0f;
    result = Result{};
}

void DynamicRange::process (const float* left, const float* right, int numSamples)
{
    if (len == 0) return;

    float blockPeakL = 0.0f, blockPeakR = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const double l = left  ? (double) left[i]  : 0.0;
        const double r = right ? (double) right[i] : l;

        const double l2 = l * l;
        const double r2 = r * r;

        sumL += l2 - ringL[(size_t) idx];
        sumR += r2 - ringR[(size_t) idx];
        ringL[(size_t) idx] = l2;
        ringR[(size_t) idx] = r2;
        if (++idx >= len) idx = 0; // v0.84 opt: misma secuencia que (idx+1)%len, sin division por muestra

        blockPeakL = std::max (blockPeakL, (float) std::fabs (l));
        blockPeakR = std::max (blockPeakR, (float) std::fabs (r));
    }

    // Slow-decaying peak hold (≈ -1 dB/s) so DR tracks the material.
    const float decay = std::pow (10.0f, -1.0f / (20.0f * (float) sr / (float) std::max (1, numSamples)));
    peakL = std::max (peakL * decay, blockPeakL);
    peakR = std::max (peakR * decay, blockPeakR);

    const double rmsL = std::sqrt (std::max (1e-20, sumL / (double) len));
    const double rmsR = std::sqrt (std::max (1e-20, sumR / (double) len));
    const double rmsM = std::sqrt (std::max (1e-20, (sumL + sumR) / (2.0 * (double) len)));

    result.peakLdb   = (float) (20.0 * std::log10 ((double) std::max (peakL, peakR) + 1e-9));
    result.rmsLdb    = (float) (20.0 * std::log10 (0.5 * (rmsL + rmsR) + 1e-12));
    result.rmsMonoDb = (float) (20.0 * std::log10 (rmsM + 1e-12));
}
