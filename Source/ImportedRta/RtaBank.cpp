#include "RtaBank.h"
#include <cmath>
#include <algorithm>

namespace
{
    struct Coefficients { float b0, b1, b2, a1, a2; };

    // Recovered filter designer (FUN_1808405c0). Builds an order-N Butterworth
    // band-pass from the *prewarped* band edges w1/w2 (Hz). Returns the number
    // of 2nd-order sections written to `out`. For the RTA the caller uses
    // order 2, which yields two biquads per band.
    int designBandPass (double sr, double w1, double w2, int order, Coefficients* out)
    {
        const double pi = 3.14159265358979323846;
        const double g1 = std::tan (pi * w1 / sr);
        const double g2 = std::tan (pi * w2 / sr);
        if (! (g2 > g1))
            return 0;

        const double q     = std::sqrt (g1 * g2) / (g2 - g1);
        const double theta = 2.0 * std::atan (std::sqrt (g1 * g2));
        const double s     = std::sin (theta);
        const double c     = std::cos (theta);

        int n = 0;

        // Odd part: one plain RBJ constant-skirt band-pass.
        if (order & 1)
        {
            const double d = 2.0 * q + s;
            out[n++] = { (float) ( s / d), 0.0f, (float) (-s / d),
                         (float) (-4.0 * q * c / d), (float) ((2.0 * q - s) / d) };
        }

        // Even part: (order>>1) Butterworth pole pairs.
        const int half = order >> 1;
        for (int k = 0; k < half; ++k)
        {
            const double ang = (double) (((order + 1) & ~1) - order - 1 + 2 * (k + 1))
                             * pi / (2.0 * order);
            const double s1 = std::sin (ang), c1 = std::cos (ang), c2 = std::cos (2.0 * ang);
            const double u  = (c2 * 0.25) / (q * q) - 1.0;
            const double v  = (std::sin (2.0 * ang) * 0.25) / (q * q);
            const double sg = (v < 0.0) ? -1.0 : 1.0;
            const double mag = std::hypot (v, u);
            const double t   = (-c1 * 0.5) / q;
            const double p   = std::sqrt ((mag + u) * 0.5);
            const double m   = std::sqrt ((mag - u) * 0.5);
            const double A = p + t, B = t - p;
            const double C = m * sg - s1 * 0.5 / q;
            const double D = -s1 * 0.5 / q - m * sg;

            const double xy[2][2] = { { A, C }, { B, D } };
            for (int j = 0; j < 2; ++j)
            {
                const double X = xy[j][0], Y = xy[j][1];
                const double b2 = X * X + Y * Y;
                const double a  = X * (-2.0 * s);
                const double bb = (b2 + 1.0 + c) - b2 * c;
                const double d  = (a + bb) * q;
                out[n++] = { (float) ( s / d), 0.0f, (float) (-s / d),
                             (float) (((b2 - 1.0 - c) - b2 * c) * 2.0 * q / d),
                             (float) ((bb - a) * q / d) };
            }
        }

        return n;
    }

    inline float attackCoefficient (float attackMs, double sr)
    {
        if (attackMs <= 0.0f)
            return 0.0f;                       // 0 ms = instant attack
        return (float) RtaBank::ballisticsCoefficient (attackMs, sr);
    }

    inline float releaseCoefficient (float releaseMs, double sr)
    {
        return (float) RtaBank::ballisticsCoefficient (std::max (1.0f, releaseMs), sr);
    }
}

void RtaBank::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 44100.0;
    cfg.sampleRate = sr;
    dirty = true;
    rebuild();
}

void RtaBank::setConfig (const Config& c)
{
    cfg = c;
    if (cfg.sampleRate > 0.0) sr = cfg.sampleRate;
    dirty = true;
}

void RtaBank::setBallistics (float attackMs, float releaseMs, float peakHoldMs)
{
    cfg.attackMs   = attackMs;
    cfg.releaseMs  = releaseMs;
    cfg.peakHoldMs = peakHoldMs;

    coefA = attackCoefficient  (cfg.attackMs,  sr);
    coefR = releaseCoefficient (cfg.releaseMs, sr);

    holdSamples = std::max (0.0f, cfg.peakHoldMs) * 0.001f * (float) sr;

    // Disabling peak hold must not leave a stuck marker on screen.
    if (holdSamples <= 0.0f)
        for (auto& b : bands)
            b.peakDb = -200.0f;
    if (holdSamples <= 0.0f)
        std::fill (peaksDb.begin(), peaksDb.end(), -200.0f);
}

void RtaBank::reset()
{
    for (auto& b : bands)
    {
        for (int s = 0; s < kSections; ++s) { b.bqL[s].reset(); b.bqR[s].reset(); }
        b.envL = b.envR = 0.0f;
        b.peakDb = -200.0f;
        b.holdCount = 0.0f;
    }
    std::fill (levelsDb.begin(), levelsDb.end(), -200.0f);
    std::fill (peaksDb.begin(),  peaksDb.end(),  -200.0f);
}

void RtaBank::rebuild()
{
    dirty = false;

    const double nyq = sr * 0.5;
    float fLow  = std::max (1.0f, cfg.freqLow);
    float fHigh = std::min ((float) (nyq - 100.0), cfg.freqHigh);
    if (fHigh <= fLow) fHigh = fLow * 2.0f;

    const int N = std::max (1, cfg.filtersPerOct);

    // The grid is anchored so freqHigh lands exactly on a band centre (this is
    // what the original does: 20 kHz is the top bar). Band k sits at
    // 2^((lo + k)/N).
    double frac = std::fmod (std::log2 ((double) fHigh) * N, 1.0);
    if (frac < 0.0) frac += 1.0;

    const double lo = std::ceil  (std::log2 ((double) fLow)  * N - frac - 1.0e-9) + frac;
    const double hi = std::floor (std::log2 ((double) fHigh) * N - frac + 1.0e-9) + frac;
    const int count = std::max (0, (int) std::lround (hi - lo) + 1);

    // -3 dB band edges: fc/2^(1/(2N)) and fc*2^(1/(2N)).
    const double r   = std::pow (2.0, 1.0 / N);
    const double q0  = (double) cfg.overlapCoeff * std::sqrt (r) / (r - 1.0);
    const double f0  = 1.0 / (2.0 * q0);
    const double A   = std::sqrt (1.0 + f0 * f0);

    bands.clear();
    bands.reserve ((size_t) count);
    centers.clear();
    centers.reserve ((size_t) count);
    levelsDb.assign ((size_t) count, -200.0f);
    peaksDb.assign  ((size_t) count, -200.0f);

    for (int k = 0; k < count; ++k)
    {
        const double idx = lo + k;
        const double fc  = std::pow (2.0, idx / N);
        if (fc >= nyq) break;

        Band b;
        b.fc = (float) fc;

        const double octFrom1k = (idx - N * std::log2 (1000.0)) / N;
        double gdb = octFrom1k * (double) cfg.tiltSlopeDbPerOct;
        if (gdb <= -100.0) gdb = -200.0;
        b.gainDb = (float) gdb;

        const double w1 = fc * (A - f0);
        const double w2 = fc * (A + f0);

        Coefficients coef[kSections];
        const int nsec = designBandPass (sr, w1, w2, kSections, coef);
        b.numSections = std::min (nsec, kSections);

        for (int s = 0; s < b.numSections; ++s)
        {
            b.bqL[s].b0 = coef[s].b0; b.bqL[s].b1 = coef[s].b1; b.bqL[s].b2 = coef[s].b2;
            b.bqL[s].a1 = coef[s].a1; b.bqL[s].a2 = coef[s].a2;
            b.bqL[s].reset();
            b.bqR[s] = b.bqL[s];
            b.bqR[s].reset();
        }

        b.peakDb = -200.0f;
        b.envL = b.envR = 0.0f;
        b.holdCount = 0.0f;

        bands.push_back (b);
        centers.push_back (b.fc);
    }

    coefA = attackCoefficient  (cfg.attackMs,  sr);
    coefR = releaseCoefficient (cfg.releaseMs, sr);

    holdSamples    = std::max (0.0f, cfg.peakHoldMs) * 0.001f * (float) sr;
    decayPerSample = 60.0f / (float) sr;   // 60 dB/s after hold expires
}

void RtaBank::process (const float* left, const float* right, int numSamples)
{
    if (dirty) rebuild();
    if (bands.empty()) return;

    const int mode = cfg.channelMode;

    for (int i = 0; i < numSamples; ++i)
    {
        const float xL = left  ? left[i]  : 0.0f;
        const float xR = right ? right[i] : 0.0f;

        for (size_t b = 0; b < bands.size(); ++b)
        {
            Band& bd = bands[b];

            float yL = xL;
            float yR = xR;
            for (int s = 0; s < bd.numSections; ++s)
            {
                yL = bd.bqL[s].process (yL);
                yR = bd.bqR[s].process (yR);
            }

            const float rL = std::fabs (yL);
            const float rR = std::fabs (yR);

            bd.envL = (rL > bd.envL) ? coefA * bd.envL + (1.0f - coefA) * rL
                                     : coefR * bd.envL + (1.0f - coefR) * rL;
            bd.envR = (rR > bd.envR) ? coefA * bd.envR + (1.0f - coefA) * rR
                                     : coefR * bd.envR + (1.0f - coefR) * rR;

            const float lvl = (mode == 1) ? bd.envL
                            : (mode == 2) ? bd.envR
                                          : 0.5f * (bd.envL + bd.envR);

            const float db = 20.0f * std::log10 (lvl + 1e-9f) + bd.gainDb;

            if (db > bd.peakDb)
            {
                bd.peakDb    = db;
                bd.holdCount = holdSamples;
            }
            else
            {
                if (bd.holdCount > 0.0f) bd.holdCount -= 1.0f;
                else                     bd.peakDb   -= decayPerSample;
                if (bd.peakDb < db) bd.peakDb = db;
            }

            // The bar follows the attack/release envelope; the peak-hold value
            // is kept separately so it never makes the bar look stuck.
            levelsDb[b] = db;
            peaksDb[b]  = bd.peakDb;
        }
    }
}
