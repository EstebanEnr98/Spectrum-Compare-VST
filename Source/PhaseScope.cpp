#include "PhaseScope.h"
#include <cmath>
#include <algorithm>

void PhaseScope::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    len = std::max (1, (int) std::lround (0.300 * sr));
    ringL.assign ((size_t) len, 0.0);
    ringR.assign ((size_t) len, 0.0);
    ringL2.assign ((size_t) len, 0.0);
    ringR2.assign ((size_t) len, 0.0);
    ringLR.assign ((size_t) len, 0.0);

    points.assign (2048, Point{});
    pointAlpha.assign (2048, 0.0f);
    head = pointCount = 0;
    reset();
}

void PhaseScope::reset()
{
    std::fill (ringL.begin(), ringL.end(), 0.0);
    std::fill (ringR.begin(), ringR.end(), 0.0);
    std::fill (ringL2.begin(), ringL2.end(), 0.0);
    std::fill (ringR2.begin(), ringR2.end(), 0.0);
    std::fill (ringLR.begin(), ringLR.end(), 0.0);
    sumL = sumR = sumLL = sumRR = sumLR = 0.0;
    idx = 0;
    filled = 0;
    corr = 0.0f;
    head = pointCount = 0;
}

void PhaseScope::process (const float* left, const float* right, int numSamples)
{
    if (len == 0 || points.empty()) return;

    const int step = std::max (1, decim);

    for (int i = 0; i < numSamples; ++i)
    {
        const double l = left  ? (double) left[i]  : 0.0;
        const double r = right ? (double) right[i] : l;

        const double l2 = l * l;
        const double r2 = r * r;
        const double lr = l * r;

        // Sliding window of len samples: remove the oldest, add the newest.
        sumL  += l  - ringL[(size_t) idx];
        sumR  += r  - ringR[(size_t) idx];
        sumLL += l2 - ringL2[(size_t) idx];
        sumRR += r2 - ringR2[(size_t) idx];
        sumLR += lr - ringLR[(size_t) idx];

        ringL[(size_t) idx]  = l;
        ringR[(size_t) idx]  = r;
        ringL2[(size_t) idx] = l2;
        ringR2[(size_t) idx] = r2;
        ringLR[(size_t) idx] = lr;
        idx = (idx + 1) % len;
        if (filled < len) ++filled;

        // Lissajous cloud: R on X, L on Y, decimated by the resolution setting.
        if ((i % step) == 0)
        {
            points[(size_t) head] = Point { (float) r, (float) l };
            pointAlpha[(size_t) head] = 1.0f;
            head = (head + 1) % (int) points.size();
            if (pointCount < (int) points.size()) ++pointCount;
        }
    }

    // Trail fade.
    if (trailDecay < 1.0f)
        for (auto& a : pointAlpha) a *= trailDecay;

    corr = pearsonFromSums ((double) filled, sumL, sumR, sumLL, sumRR, sumLR);
}
