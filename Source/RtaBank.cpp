#include "RtaBank.h"
#include <cmath>
#include <algorithm>

// SSE2 group processing (x86/x64 only): four bands run in parallel with
// the exact same IEEE float operations as the scalar loops, so every
// envelope/peak/biquad value stays bit-identical. Other targets fall
// back to the scalar loops below.
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
 #include <xmmintrin.h>
 #define RTABANK_SSE 1
#endif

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

    // Inverse of the display mapping db = 20*log10(peakS) + gainDb, used to
    // seed the linear held-peak state with the historical -200 dB floor.
    inline float peakSFromDb (float db, float gainDb) noexcept
    {
        return std::pow (10.0f, (db - gainDb) * 0.05f);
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
    {
        for (auto& b : bands)
            b.peakS = peakSFromDb (-200.0f, b.gainDb);
        std::fill (peaksDb.begin(), peaksDb.end(), -200.0f);
    }
}

void RtaBank::reset()
{
    for (auto& b : bands)
    {
        for (int s = 0; s < kSections; ++s) { b.bqL[s].reset(); b.bqR[s].reset(); }
        b.envL = b.envR = 0.0f;
        b.peakS = peakSFromDb (-200.0f, b.gainDb);
        b.holdCount = 0.0f;
        b.powL = b.powR = 0.0f;
        for (int s = 0; s < kSections; ++s) { b.rqL[s].reset(); b.rqR[s].reset(); }
    }
    std::fill (peaksDb.begin(), peaksDb.end(), -200.0f);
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
    peaksDb.assign ((size_t) count, -200.0f);

    for (int k = 0; k < count; ++k)
    {
        const double idx = lo + k;
        const double fc  = std::pow (2.0, idx / N);
        if (fc >= nyq) break;

        Band b;
        b.fc = (float) fc;

        const double octFrom1k = (idx - N * std::log2 (1000.0)) / N;
        // Normalizacion por ancho de banda: la energia de ruido en una banda crece con su
        // ancho (1/N oct). Sin esto 127 bandas leen ~6 dB menos que 31 para el mismo material.
        // Se refiere a 1/3 de octava: +10*log10(N/3) dB.
        const double bandwidthDb = cfg.normalizeBandwidth ? 10.0 * std::log10 ((double) N / 3.0) : 0.0;
        double gdb = octFrom1k * (double) cfg.tiltSlopeDbPerOct + bandwidthDb;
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
            b.rqL[s] = b.bqL[s]; b.rqL[s].reset();
            b.rqR[s] = b.bqL[s]; b.rqR[s].reset();
        }

        b.peakS = peakSFromDb (-200.0f, b.gainDb);
        b.envL = b.envR = 0.0f;
        b.holdCount = 0.0f;

        bands.push_back (b);
        centers.push_back (b.fc);
    }

    coefA = attackCoefficient  (cfg.attackMs,  sr);
    coefR = releaseCoefficient (cfg.releaseMs, sr);

    holdSamples    = std::max (0.0f, cfg.peakHoldMs) * 0.001f * (float) sr;
    decayPerSample = 60.0f / (float) sr;   // 60 dB/s after hold expires

    // RMS window: the averaged power falls 20 dB in rmsWindowMs (exponential average).
    coefP = (float) std::pow (0.1, 1.0 / (std::max (1.0f, cfg.rmsWindowMs) * 0.001 * sr) * 2.0);
    rawRmsDb.assign ((size_t) bands.size(), -200.0f);
}

void RtaBank::process (const float* left, const float* right, int numSamples)
{
    if (dirty) rebuild();
    if (bands.empty()) return;

    // RMS path: mean power of the band output per channel. Tier A fusion:
    // rqL/rqR carry copies of the bq coefficients and are reset together with
    // them (rebuild/reset), and rmsMode only changes via setConfig, which
    // rebuilds every state to zero. So when the rq states equal the bq
    // states at entry AND both channels are present, the RMS filter output
    // is exactly the peak path's y: update powL/powR inline below and
    // re-sync rq from bq once per hop. Otherwise run the original separate
    // loop unchanged (bit-exact fallback, e.g. after a nullptr-channel hop).
    const bool fuseRms = cfg.rmsMode && left != nullptr && right != nullptr && [this]
    {
        for (const auto& bd : bands)
            for (int s = 0; s < bd.numSections; ++s)
                if (bd.rqL[s].z1 != bd.bqL[s].z1 || bd.rqL[s].z2 != bd.bqL[s].z2
                    || bd.rqR[s].z1 != bd.bqR[s].z1 || bd.rqR[s].z2 != bd.bqR[s].z2)
                    return false;
        return true;
    }();
    const float rmsCp = coefP, rmsOm = 1.0f - coefP;
    if (cfg.rmsMode && ! fuseRms)
    {
        const float cp = rmsCp, om = rmsOm;
        for (auto& bd : bands)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                float yl = left[i];
                for (int s = 0; s < bd.numSections; ++s) yl = bd.rqL[s].process (yl);
                bd.powL = cp * bd.powL + om * yl * yl;
                if (right != nullptr)
                {
                    float yr = right[i];
                    for (int s = 0; s < bd.numSections; ++s) yr = bd.rqR[s].process (yr);
                    bd.powR = cp * bd.powR + om * yr * yr;
                }
            }
        }
    }

    const int mode = cfg.channelMode;

    // The reference path (and the mono channel modes) feed the same buffer on
    // both inputs. When the two channel states are bit-identical the R channel
    // would reproduce L exactly, so run half the filters and share the
    // envelope — the output is bit-for-bit the same as the stereo path.
    const bool monoIn = left != nullptr && left == right && [this]
    {
        for (const auto& b : bands)
        {
            if (b.envL != b.envR)
                return false;
            for (int s = 0; s < b.numSections; ++s)
                if (b.bqL[s].z1 != b.bqR[s].z1 || b.bqL[s].z2 != b.bqR[s].z2)
                    return false;
        }
        return true;
    }();

    // Peak-hold decay lives in the linear domain now: db - d per sample maps
    // to (lvl + 1e-9) * 10^(-d/20), which is the same law without the log10
    // that used to run for every band on every sample.
    const float decayFactor = std::pow (10.0f, -decayPerSample * 0.05f);

    // One sample of peak bookkeeping; `l` is the linear envelope plus the same
    // 1e-9 floor the old dB path had inside its log10.
    auto trackPeak = [this, decayFactor] (Band& bd, float l) noexcept
    {
        if (l > bd.peakS)
        {
            bd.peakS     = l;
            bd.holdCount = holdSamples;
        }
        else
        {
            if (bd.holdCount > 0.0f) bd.holdCount -= 1.0f;
            else                     bd.peakS     *= decayFactor;
            if (bd.peakS < l) bd.peakS = l;
        }
    };

    const int nBands = int (bands.size());
    int b = 0;

#if RTABANK_SSE
    // ---- helpers shared by both SIMD paths ---------------------------------
    const __m128 fabsMask = _mm_castsi128_ps (_mm_set1_epi32 (0x7fffffff));
    const __m128 zero4    = _mm_setzero_ps();
    const __m128 one4     = _mm_set1_ps (1.0f);
    const __m128 coefAv   = _mm_set1_ps (coefA);
    const __m128 coefRv   = _mm_set1_ps (coefR);
    const __m128 invAv    = _mm_set1_ps (1.0f - coefA);
    const __m128 invRv    = _mm_set1_ps (1.0f - coefR);
    const __m128 holdSv   = _mm_set1_ps (holdSamples);
    const __m128 decayv   = _mm_set1_ps (decayFactor);
    const __m128 rmsCpV   = _mm_set1_ps (rmsCp); // Tier A RMS fusion (unused when !fuseRms)
    const __m128 rmsOmV   = _mm_set1_ps (rmsOm);

    // Same-section groups only; anything else falls back to the scalar loop.
    auto uniformGroup = [&] (int g) noexcept
    {
        const int ns = bands[size_t (g)].numSections;
        for (int k = 1; k < 4; ++k)
            if (bands[size_t (g + k)].numSections != ns)
                return false;
        return true;
    };
    auto load4 = [] (const float* p) noexcept
    {
        return _mm_set_ps (p[3 * sizeof (Band) / sizeof (float)],
                           p[2 * sizeof (Band) / sizeof (float)],
                           p[1 * sizeof (Band) / sizeof (float)],
                           p[0]);
    };
    auto store4 = [] (__m128 v, float* p) noexcept
    {
        float t[4];
        _mm_storeu_ps (t, v);
        p[0] = t[0];
        p[1 * sizeof (Band) / sizeof (float)] = t[1];
        p[2 * sizeof (Band) / sizeof (float)] = t[2];
        p[3 * sizeof (Band) / sizeof (float)] = t[3];
    };

    // Envelope ballistics, lane-wise: (r > env) ? coefA-attack : coefR-release.
    auto simdEnv = [&] (__m128 r, __m128 env) noexcept
    {
        const __m128 cmp  = _mm_cmpgt_ps (r, env);
        const __m128 vAtt = _mm_add_ps (_mm_mul_ps (coefAv, env), _mm_mul_ps (invAv, r));
        const __m128 vRel = _mm_add_ps (_mm_mul_ps (coefRv, env), _mm_mul_ps (invRv, r));
        return _mm_or_ps (_mm_and_ps (cmp, vAtt), _mm_andnot_ps (cmp, vRel));
    };

    // trackPeak, lane-wise (selects only whole lanes of the scalar values).
    auto simdPeak = [&] (__m128 l, __m128 peak, __m128 hold) noexcept
    {
        const __m128 gt      = _mm_cmpgt_ps (l, peak);
        const __m128 holdGt0 = _mm_cmpgt_ps (hold, zero4);
        const __m128 peakElse = _mm_or_ps (_mm_and_ps (holdGt0, peak),
                                           _mm_andnot_ps (holdGt0, _mm_mul_ps (peak, decayv)));
        __m128 peakNew = _mm_or_ps (_mm_and_ps (gt, l), _mm_andnot_ps (gt, peakElse));
        peakNew = _mm_max_ps (peakNew, l);
        const __m128 holdElse = _mm_or_ps (_mm_and_ps (holdGt0, _mm_sub_ps (hold, one4)),
                                           _mm_andnot_ps (holdGt0, hold));
        const __m128 holdNew  = _mm_or_ps (_mm_and_ps (gt, holdSv), _mm_andnot_ps (gt, holdElse));
        return _mm_unpacklo_ps (peakNew, holdNew);   // pack peak+hold? -- replaced below
    };
#endif

    if (monoIn)
    {
#if RTABANK_SSE
        // ---- SIMD groups: four bands at once, bit-identical arithmetic -----
        for (; b + 4 <= nBands && uniformGroup (b); b += 4)
        {
            const int ns = bands[size_t (b)].numSections;
            __m128 bq0[kSections][2][5];   // [section][side L=0/R=1][coef]
            __m128 z1[kSections][2], z2[kSections][2];
            for (int s = 0; s < ns; ++s)
            {
                for (int c = 0; c < 5; ++c)
                {
                    const float* src0 = &bands[size_t (b)].bqL[s].b0;
                    bq0[s][0][c] = _mm_set_ps (src0[3 * sizeof (Band) / sizeof (float) + c],
                                               src0[2 * sizeof (Band) / sizeof (float) + c],
                                               src0[1 * sizeof (Band) / sizeof (float) + c],
                                               src0[c]);
                }
                z1[s][0] = _mm_set_ps (bands[size_t (b + 3)].bqL[s].z1, bands[size_t (b + 2)].bqL[s].z1,
                                       bands[size_t (b + 1)].bqL[s].z1, bands[size_t (b)].bqL[s].z1);
                z2[s][0] = _mm_set_ps (bands[size_t (b + 3)].bqL[s].z2, bands[size_t (b + 2)].bqL[s].z2,
                                       bands[size_t (b + 1)].bqL[s].z2, bands[size_t (b)].bqL[s].z2);
            }
            __m128 envL = _mm_set_ps (bands[size_t (b + 3)].envL, bands[size_t (b + 2)].envL,
                                      bands[size_t (b + 1)].envL, bands[size_t (b)].envL);
            __m128 peak = _mm_set_ps (bands[size_t (b + 3)].peakS, bands[size_t (b + 2)].peakS,
                                      bands[size_t (b + 1)].peakS, bands[size_t (b)].peakS);
            __m128 hold = _mm_set_ps (bands[size_t (b + 3)].holdCount, bands[size_t (b + 2)].holdCount,
                                      bands[size_t (b + 1)].holdCount, bands[size_t (b)].holdCount);
            __m128 powL = _mm_set_ps (bands[size_t (b + 3)].powL, bands[size_t (b + 2)].powL,
                                      bands[size_t (b + 1)].powL, bands[size_t (b)].powL);
            __m128 powR = _mm_set_ps (bands[size_t (b + 3)].powR, bands[size_t (b + 2)].powR,
                                      bands[size_t (b + 1)].powR, bands[size_t (b)].powR);

            for (int i = 0; i < numSamples; ++i)
            {
                __m128 x = _mm_set1_ps (left[i]);
                for (int s = 0; s < ns; ++s)
                {
                    const __m128 y = _mm_add_ps (_mm_mul_ps (bq0[s][0][0], x), z1[s][0]);
                    z1[s][0] = _mm_add_ps (_mm_sub_ps (_mm_mul_ps (bq0[s][0][1], x),
                                                       _mm_mul_ps (bq0[s][0][3], y)), z2[s][0]);
                    z2[s][0] = _mm_sub_ps (_mm_mul_ps (bq0[s][0][2], x),
                                           _mm_mul_ps (bq0[s][0][4], y));
                    x = y;
                }
                envL = simdEnv (_mm_and_ps (x, fabsMask), envL);
                if (fuseRms)
                {
                    // Same association as the old scalar loop: (om*y)*y, not om*(y*y).
                    const __m128 oy = _mm_mul_ps (rmsOmV, x); // x == yl == yr (mono input)
                    powL = _mm_add_ps (_mm_mul_ps (rmsCpV, powL), _mm_mul_ps (oy, x));
                    powR = _mm_add_ps (_mm_mul_ps (rmsCpV, powR), _mm_mul_ps (oy, x));
                }
                // envR = envL (the scalar mono path does exactly this copy)
                // trackPeak (envL):
                const __m128 l      = envL;
                const __m128 gt     = _mm_cmpgt_ps (l, peak);
                const __m128 holdGt0 = _mm_cmpgt_ps (hold, zero4);
                const __m128 peakElse = _mm_or_ps (_mm_and_ps (holdGt0, peak),
                                                   _mm_andnot_ps (holdGt0, _mm_mul_ps (peak, decayv)));
                __m128 peakNew = _mm_or_ps (_mm_and_ps (gt, l), _mm_andnot_ps (gt, peakElse));
                peakNew = _mm_max_ps (peakNew, l);
                const __m128 holdElse = _mm_or_ps (_mm_and_ps (holdGt0, _mm_sub_ps (hold, one4)),
                                                   _mm_andnot_ps (holdGt0, hold));
                hold = _mm_or_ps (_mm_and_ps (gt, holdSv), _mm_andnot_ps (gt, holdElse));
                peak = peakNew;
            }

            for (int s = 0; s < ns; ++s)
            {
                float t[4];
                _mm_storeu_ps (t, z1[s][0]);
                for (int k = 0; k < 4; ++k) bands[size_t (b + k)].bqL[s].z1 = t[k];
                _mm_storeu_ps (t, z2[s][0]);
                for (int k = 0; k < 4; ++k) bands[size_t (b + k)].bqL[s].z2 = t[k];
            }
            float t[4];
            _mm_storeu_ps (t, envL);
            for (int k = 0; k < 4; ++k) { bands[size_t (b + k)].envL = t[k]; bands[size_t (b + k)].envR = t[k]; }
            if (fuseRms)
            {
                _mm_storeu_ps (t, powL);
                for (int k = 0; k < 4; ++k) bands[size_t (b + k)].powL = t[k];
                _mm_storeu_ps (t, powR);
                for (int k = 0; k < 4; ++k) bands[size_t (b + k)].powR = t[k];
            }
            _mm_storeu_ps (t, peak);
            for (int k = 0; k < 4; ++k) bands[size_t (b + k)].peakS = t[k];
            _mm_storeu_ps (t, hold);
            for (int k = 0; k < 4; ++k) bands[size_t (b + k)].holdCount = t[k];
        }
#endif
        // ---- scalar tail: one band across the whole hop (unchanged maths) ---
        for (; b < nBands; ++b)
        {
            Band& bd = bands[size_t (b)];
            for (int i = 0; i < numSamples; ++i)
            {
                const float x = left[i];

                float y = x;
                for (int s = 0; s < bd.numSections; ++s)
                    y = bd.bqL[s].process (y);

                const float r = std::fabs (y);

                bd.envL = (r > bd.envL) ? coefA * bd.envL + (1.0f - coefA) * r
                                        : coefR * bd.envL + (1.0f - coefR) * r;
                bd.envR = bd.envL;

                if (fuseRms)
                {
                    bd.powL = rmsCp * bd.powL + rmsOm * y * y;
                    bd.powR = rmsCp * bd.powR + rmsOm * y * y;
                }

                // envL == envR, so every channel mode reduces to the shared
                // envelope (0.5f * (e + e) is exactly e in float).
                trackPeak (bd, bd.envL);
            }
        }

        // The stereo path advances both channel states; keep R in lockstep by
        // copying it from L once per hop (not per sample). The states stay
        // bit-identical, so the next hop can take this path again and any
        // later stereo hop resumes exactly where the old code would.
        for (auto& bd : bands)
            for (int s = 0; s < kSections; ++s)
            {
                bd.bqR[s].z1 = bd.bqL[s].z1;
                bd.bqR[s].z2 = bd.bqL[s].z2;
            }
    }
    else
    {
        const bool haveL = left != nullptr;
        const bool haveR = right != nullptr;
#if RTABANK_SSE
        // ---- SIMD groups: four bands at once, bit-identical arithmetic -----
        for (; b + 4 <= nBands && uniformGroup (b); b += 4)
        {
            const int ns = bands[size_t (b)].numSections;
            __m128 co[2][kSections][5];      // [side][section][coef b0..a2]
            __m128 z1[2][kSections], z2[2][kSections];
            for (int side = 0; side < 2; ++side)
            {
                for (int s = 0; s < ns; ++s)
                {
                    for (int c = 0; c < 5; ++c)
                    {
                        const float* src0 = &bands[size_t (b)].bqL[s].b0;
                        const size_t stride = sizeof (Band) / sizeof (float);
                        const float c0 = (side == 0 ? src0 : &bands[size_t (b)].bqR[s].b0)[c];
                        const float c1 = (side == 0 ? src0 : &bands[size_t (b)].bqR[s].b0)[stride + c];
                        const float c2 = (side == 0 ? src0 : &bands[size_t (b)].bqR[s].b0)[2 * stride + c];
                        const float c3 = (side == 0 ? src0 : &bands[size_t (b)].bqR[s].b0)[3 * stride + c];
                        co[side][s][c] = _mm_set_ps (c3, c2, c1, c0);
                    }
                    const float* z1p = (side == 0 ? &bands[size_t (b)].bqL[s].z1 : &bands[size_t (b)].bqR[s].z1);
                    const float* z2p = (side == 0 ? &bands[size_t (b)].bqL[s].z2 : &bands[size_t (b)].bqR[s].z2);
                    const size_t stride = sizeof (Band) / sizeof (float);
                    z1[side][s] = _mm_set_ps (z1p[3 * stride], z1p[2 * stride], z1p[stride], z1p[0]);
                    z2[side][s] = _mm_set_ps (z2p[3 * stride], z2p[2 * stride], z2p[stride], z2p[0]);
                }
            }
            auto loadBand4 = [&] (float Band::*mp)
            {
                return _mm_set_ps ((bands[size_t (b + 3)].*mp), (bands[size_t (b + 2)].*mp),
                                   (bands[size_t (b + 1)].*mp), (bands[size_t (b)].*mp));
            };
            __m128 envL = loadBand4 (&Band::envL);
            __m128 envR = loadBand4 (&Band::envR);
            __m128 peak = loadBand4 (&Band::peakS);
            __m128 hold = loadBand4 (&Band::holdCount);
            __m128 powL = loadBand4 (&Band::powL);
            __m128 powR = loadBand4 (&Band::powR);

            // Channel-mode pick masks (whole-lane selects of computed values).
            const __m128 mL = _mm_set1_ps (mode == 1 ? 1.0f : 0.0f);
            const __m128 mR = _mm_set1_ps (mode == 2 ? 1.0f : 0.0f);
            const __m128 selL = _mm_cmpgt_ps (mL, zero4);
            const __m128 selR = _mm_cmpgt_ps (mR, zero4);
            const __m128 selAvg = _mm_or_ps (selL, selR);

            for (int i = 0; i < numSamples; ++i)
            {
                const float xl = haveL ? left[i]  : 0.0f;
                const float xr = haveR ? right[i] : 0.0f;
                __m128 xL = _mm_set1_ps (xl);
                __m128 xR = _mm_set1_ps (xr);
                for (int s = 0; s < ns; ++s)
                {
                    const __m128 yL = _mm_add_ps (_mm_mul_ps (co[0][s][0], xL), z1[0][s]);
                    z1[0][s] = _mm_add_ps (_mm_sub_ps (_mm_mul_ps (co[0][s][1], xL),
                                                       _mm_mul_ps (co[0][s][3], yL)), z2[0][s]);
                    z2[0][s] = _mm_sub_ps (_mm_mul_ps (co[0][s][2], xL),
                                           _mm_mul_ps (co[0][s][4], yL));
                    xL = yL;
                    const __m128 yR = _mm_add_ps (_mm_mul_ps (co[1][s][0], xR), z1[1][s]);
                    z1[1][s] = _mm_add_ps (_mm_sub_ps (_mm_mul_ps (co[1][s][1], xR),
                                                       _mm_mul_ps (co[1][s][3], yR)), z2[1][s]);
                    z2[1][s] = _mm_sub_ps (_mm_mul_ps (co[1][s][2], xR),
                                           _mm_mul_ps (co[1][s][4], yR));
                    xR = yR;
                }
                envL = simdEnv (_mm_and_ps (xL, fabsMask), envL);
                envR = simdEnv (_mm_and_ps (xR, fabsMask), envR);

                if (fuseRms)
                {
                    // Same association as the old scalar loop: (om*y)*y, not om*(y*y).
                    powL = _mm_add_ps (_mm_mul_ps (rmsCpV, powL), _mm_mul_ps (_mm_mul_ps (rmsOmV, xL), xL));
                    powR = _mm_add_ps (_mm_mul_ps (rmsCpV, powR), _mm_mul_ps (_mm_mul_ps (rmsOmV, xR), xR));
                }

                const __m128 avg  = _mm_mul_ps (_mm_set1_ps (0.5f), _mm_add_ps (envL, envR));
                const __m128 lvl  = _mm_or_ps (_mm_and_ps (selL, envL),
                                   _mm_or_ps (_mm_and_ps (selR, envR),
                                              _mm_andnot_ps (selAvg, avg)));

                // trackPeak (lvl):
                const __m128 l      = lvl;
                const __m128 gt     = _mm_cmpgt_ps (l, peak);
                const __m128 holdGt0 = _mm_cmpgt_ps (hold, zero4);
                const __m128 peakElse = _mm_or_ps (_mm_and_ps (holdGt0, peak),
                                                   _mm_andnot_ps (holdGt0, _mm_mul_ps (peak, decayv)));
                __m128 peakNew = _mm_or_ps (_mm_and_ps (gt, l), _mm_andnot_ps (gt, peakElse));
                peakNew = _mm_max_ps (peakNew, l);
                const __m128 holdElse = _mm_or_ps (_mm_and_ps (holdGt0, _mm_sub_ps (hold, one4)),
                                                   _mm_andnot_ps (holdGt0, hold));
                hold = _mm_or_ps (_mm_and_ps (gt, holdSv), _mm_andnot_ps (gt, holdElse));
                peak = peakNew;
            }

            for (int side = 0; side < 2; ++side)
            {
                for (int s = 0; s < ns; ++s)
                {
                    float t[4];
                    _mm_storeu_ps (t, z1[side][s]);
                    for (int k = 0; k < 4; ++k)
                        (side == 0 ? bands[size_t (b + k)].bqL[s].z1 : bands[size_t (b + k)].bqR[s].z1) = t[k];
                    _mm_storeu_ps (t, z2[side][s]);
                    for (int k = 0; k < 4; ++k)
                        (side == 0 ? bands[size_t (b + k)].bqL[s].z2 : bands[size_t (b + k)].bqR[s].z2) = t[k];
                }
            }
            float t[4];
            _mm_storeu_ps (t, envL);
            for (int k = 0; k < 4; ++k) bands[size_t (b + k)].envL = t[k];
            _mm_storeu_ps (t, envR);
            for (int k = 0; k < 4; ++k) bands[size_t (b + k)].envR = t[k];
            _mm_storeu_ps (t, peak);
            for (int k = 0; k < 4; ++k) bands[size_t (b + k)].peakS = t[k];
            _mm_storeu_ps (t, hold);
            for (int k = 0; k < 4; ++k) bands[size_t (b + k)].holdCount = t[k];
            if (fuseRms)
            {
                _mm_storeu_ps (t, powL);
                for (int k = 0; k < 4; ++k) bands[size_t (b + k)].powL = t[k];
                _mm_storeu_ps (t, powR);
                for (int k = 0; k < 4; ++k) bands[size_t (b + k)].powR = t[k];
            }
        }
#endif
        // ---- scalar tail: one band across the whole hop (unchanged maths) ---
        for (; b < nBands; ++b)
        {
            Band& bd = bands[size_t (b)];
            for (int i = 0; i < numSamples; ++i)
            {
                const float xL = left  ? left[i]  : 0.0f;
                const float xR = right ? right[i] : 0.0f;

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

                trackPeak (bd, lvl);

                if (fuseRms)
                {
                    bd.powL = rmsCp * bd.powL + rmsOm * yL * yL;
                    bd.powR = rmsCp * bd.powR + rmsOm * yR * yR;
                }
            }
        }
    }

    if (fuseRms)
    {
        // Tier A RMS fusion: keep rq synced with the (advanced) bq states so
        // the next hop can fuse again. Sections >= numSections are unused by
        // both paths; copy all kSections like the mono lockstep copy above.
        for (auto& bd : bands)
            for (int s = 0; s < kSections; ++s)
            {
                bd.rqL[s].z1 = bd.bqL[s].z1; bd.rqL[s].z2 = bd.bqL[s].z2;
                bd.rqR[s].z1 = bd.bqR[s].z1; bd.rqR[s].z2 = bd.bqR[s].z2;
            }
    }

    // Publish the display values once per band per call: the bar follows the
    // final envelope of this hop (identical to the old last-sample write) and
    // the held peak converts back to dB with a single log per band.
    const float normOff = (cfg.rmsMode && cfg.normalizeBandwidth)
        ? 10.0f * std::log10 ((float) cfg.filtersPerOct / 3.0f) : 0.0f; // Tier A: same value for every band
    for (size_t b = 0; b < bands.size(); ++b)
    {
        const Band& bd = bands[b];
        const float lvl = (mode == 1) ? bd.envL
                        : (mode == 2) ? bd.envR
                                      : 0.5f * (bd.envL + bd.envR);

        if (cfg.rmsMode)
        {
            const float pw = (mode == 1) ? bd.powL : (mode == 2) ? bd.powR : 0.5f * (bd.powL + bd.powR);
            // Real band RMS (without the bandwidth normalization offset) and the displayed
            // curve (with it), plus the sine calibration so a sine reads its peak.
            rawRmsDb[b] = 10.0f * std::log10 (pw + 1e-12f) + bd.gainDb - normOff;
            levelsDb[b] = rawRmsDb[b] + normOff + (cfg.rmsSineCal ? 3.0103f : 0.0f);
        }
        else
            levelsDb[b] = 20.0f * std::log10 (lvl + 1e-9f) + bd.gainDb;
        peaksDb[b]  = 20.0f * std::log10 (bd.peakS) + bd.gainDb;
    }
}
