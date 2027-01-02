#pragma once
// Stem Fission host DSP (offline, non-realtime).
//
// Reimplemented from the published algorithms of:
//   - Meta Stem Fission (MIT, facebookresearch/stem-fission: encoder.py,
//     pipeline.py, separator.py)
//   - torchaudio (BSD-3-Clause: functional.resample sinc kernel,
//     functional.melscale_fbanks slaney/slaney)
// Verified against the ONNX pack gold vectors (fission-dsp-gold):
//   encoder resample 44.1k->24k  maxerr ~1.6e-6
//   pipeline resample 48k/96k->44.1k (kaiser w64 b14.77) maxerr ~3e-6
//   log-mel (official recipe)    maxerr ~1.2e-4 end-to-end, rmse ~3e-6
//   separator STFT packing       [ReL, ReR, ImL, ImR] exact
//   separator iSTFT              exact
//
// Plain C++ (no JUCE): usable from the plugin worker and from tests.

#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>
#include <algorithm>

namespace stemdsp
{

// ------------------------------------------------------------------ FFT (radix-2)
struct FftPlan
{
    int n = 0;
    std::vector<int> rev;
    std::vector<std::complex<float>> roots; // exp(-2pi i k/n), k < n/2
};

inline FftPlan makeFftPlan (int n)
{
    FftPlan p;
    p.n = n;
    p.rev.assign (size_t (n), 0);
    int bits = 0;
    while ((1 << bits) < n)
        ++bits;
    for (int i = 0; i < n; ++i)
    {
        int r = 0;
        for (int b = 0; b < bits; ++b)
            if (i & (1 << b))
                r |= 1 << (bits - 1 - b);
        p.rev[size_t (i)] = r;
    }
    p.roots.resize (size_t (n / 2));
    const double pi = std::acos (-1.0);
    for (int k = 0; k < n / 2; ++k)
    {
        const double a = -2.0 * pi * double (k) / double (n);
        p.roots[size_t (k)] = std::complex<float> (float (std::cos (a)), float (std::sin (a)));
    }
    return p;
}

inline void fftInPlace (std::complex<float>* a, const FftPlan& p, bool inverse)
{
    const int n = p.n;
    for (int i = 0; i < n; ++i)
    {
        const int j = p.rev[size_t (i)];
        if (j > i)
            std::swap (a[size_t (i)], a[size_t (j)]);
    }
    for (int len = 2; len <= n; len <<= 1)
    {
        const int half = len / 2;
        const int step = n / len;
        for (int base = 0; base < n; base += len)
        {
            for (int k = 0; k < half; ++k)
            {
                auto w = p.roots[size_t (k * step)];
                if (inverse)
                    w = std::conj (w);
                const auto u = a[size_t (base + k)];
                const auto v = a[size_t (base + k + half)] * w;
                a[size_t (base + k)] = u + v;
                a[size_t (base + k + half)] = u - v;
            }
        }
    }
    if (inverse)
    {
        const float s = 1.0f / float (n);
        for (int i = 0; i < n; ++i)
            a[size_t (i)] *= s;
    }
}

inline std::vector<float> hannPeriodic (int n)
{
    std::vector<float> w; w.resize (size_t (n));
    const double pi = std::acos (-1.0);
    for (int i = 0; i < n; ++i)
        w[size_t (i)] = float (0.5 - 0.5 * std::cos (2.0 * pi * double (i) / double (n)));
    return w;
}

// Reflect-pad like torch F.pad(mode="reflect") (edge sample not repeated).
inline std::vector<float> padReflect (const float* x, int len, int padL, int padR)
{
    std::vector<float> out (size_t (len + padL + padR), 0.0f);
    if (len <= 1)
    {
        for (auto& v : out)
            v = len > 0 ? x[0] : 0.0f;
        return out;
    }
    const int period = 2 * (len - 1);
    for (int i = 0; i < len + padL + padR; ++i)
    {
        int q = (i - padL) % period;
        if (q < 0)
            q += period;
        if (q >= len)
            q = period - q;
        out[size_t (i)] = x[q];
    }
    return out;
}

struct HalfSpec
{
    int frames = 0;
    int bins = 0;
    std::vector<std::complex<float>> data; // [frames][bins]
};

// STFT with reflect padding on both sides (torch center=True semantics when
// padBoth = nfft/2; center=False framing when called with explicit small pad).
inline HalfSpec stftHalf (const float* x, int len, int nfft, int hop, int padBoth)
{
    HalfSpec hs;
    hs.bins = nfft / 2 + 1;
    const std::vector<float> xp = padBoth > 0 ? padReflect (x, len, padBoth, padBoth)
                                              : std::vector<float> (x, x + len);
    if (int (xp.size()) < nfft)
        return hs;
    hs.frames = 1 + (int (xp.size()) - nfft) / hop;
    hs.data.assign (size_t (hs.frames * hs.bins), {});
    const auto win = hannPeriodic (nfft);
    const auto plan = makeFftPlan (nfft);
    std::vector<std::complex<float>> buf; buf.resize (size_t (nfft));
    for (int f = 0; f < hs.frames; ++f)
    {
        const float* fr = xp.data() + size_t (f * hop);
        for (int i = 0; i < nfft; ++i)
            buf[size_t (i)] = std::complex<float> (fr[size_t (i)] * win[size_t (i)], 0.0f);
        fftInPlace (buf.data(), plan, false);
        for (int b = 0; b < hs.bins; ++b)
            hs.data[size_t (f * hs.bins + b)] = buf[size_t (b)];
    }
    return hs;
}

// iSTFT (torch center=True semantics): overlap-add with the same Hann window,
// envelope normalization, then trim `centerTrim` samples from the start.
inline std::vector<float> istftHalf (const std::complex<float>* spec, int frames, int nfft, int hop,
                                     int length, int centerTrim)
{
    const int bins = nfft / 2 + 1;
    const auto win = hannPeriodic (nfft);
    const auto plan = makeFftPlan (nfft);
    const int outLen = nfft + hop * (frames - 1);
    std::vector<float> out (size_t (outLen), 0.0f), env (size_t (outLen), 0.0f);
    std::vector<std::complex<float>> buf; buf.resize (size_t (nfft));
    for (int f = 0; f < frames; ++f)
    {
        for (int b = 0; b < bins; ++b)
        {
            buf[size_t (b)] = spec[size_t (f * bins + b)];
            if (b > 0 && b < nfft / 2)
                buf[size_t (nfft - b)] = std::conj (spec[size_t (f * bins + b)]);
        }
        buf[0] = std::complex<float> (spec[size_t (f * bins)].real(), 0.0f);
        buf[size_t (nfft / 2)] = std::complex<float> (spec[size_t (f * bins + nfft / 2)].real(), 0.0f);
        fftInPlace (buf.data(), plan, true);
        float* dst = out.data() + size_t (f * hop);
        float* dstE = env.data() + size_t (f * hop);
        for (int i = 0; i < nfft; ++i)
        {
            dst[size_t (i)] += buf[size_t (i)].real() * win[size_t (i)];
            dstE[size_t (i)] += win[size_t (i)] * win[size_t (i)];
        }
    }
    std::vector<float> trimmed (size_t (length), 0.0f);
    for (int i = 0; i < length; ++i)
    {
        const int src = centerTrim + i;
        if (src >= 0 && src < outLen)
            trimmed[size_t (i)] = out[size_t (src)] / std::max (env[size_t (src)], 1e-12f);
    }
    return trimmed;
}

// ------------------------------------------------------- torchaudio sinc resample
inline double i0Bessel (double x)
{
    double sum = 1.0, term = 1.0;
    const double y = (x * x) / 4.0;
    for (int k = 1; k < 100; ++k)
    {
        term *= y / (double (k) * double (k));
        sum += term;
        if (term < sum * 1e-16)
            break;
    }
    return sum;
}

// Exact port of torchaudio.functional.resample (sinc kernel + strided conv1d).
inline std::vector<float> resampleTorchaudio (const float* x, int len, int origFreq, int newFreq,
                                              int widthLp, double rolloff, bool kaiser, double beta)
{
    if (origFreq == newFreq || len <= 0)
        return std::vector<float> (x, x + std::max (0, len));

    auto igcd = [] (int a, int b) { while (b) { const int t = a % b; a = b; b = t; } return a; };
    const int g = igcd (origFreq, newFreq);
    const int o = origFreq / g, n = newFreq / g;
    const double baseFreq = double (std::min (o, n)) * rolloff;
    const int width = int (std::ceil (widthLp * double (o) / baseFreq));
    const int L = o + 2 * width;

    std::vector<std::vector<double>> kern (size_t (n), std::vector<double> (size_t (L), 0.0));
    const double pi = std::acos (-1.0);
    const double scale = baseFreq / double (o);
    const double i0beta = kaiser ? i0Bessel (beta) : 1.0;
    for (int j = 0; j < n; ++j)
    {
        const double t0 = -double (j) / double (n);
        for (int i = 0; i < L; ++i)
        {
            const double idxv = double (i - width) / double (o);
            double t = (t0 + idxv) * baseFreq;
            t = std::max (-double (widthLp), std::min (double (widthLp), t));
            double win;
            if (kaiser)
            {
                const double r = t / double (widthLp);
                win = i0Bessel (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0beta;
            }
            else
            {
                const double c = std::cos (t * pi / double (widthLp) / 2.0);
                win = c * c;
            }
            const double tt = t * pi;
            const double sinc = tt == 0.0 ? 1.0 : std::sin (tt) / tt;
            kern[size_t (j)][size_t (i)] = sinc * win * scale;
        }
    }

    std::vector<float> xp (size_t (len + 2 * width + o), 0.0f);
    for (int i = 0; i < len; ++i)
        xp[size_t (width + i)] = x[size_t (i)];

    const int target = int (std::ceil (double (n) * double (len) / double (o)));
    std::vector<float> out (size_t (target), 0.0f);
    const int frames = (int (xp.size()) - L) / o + 1;
    for (int f = 0; f < frames; ++f)
    {
        const float* base = xp.data() + size_t (f * o);
        for (int j = 0; j < n; ++j)
        {
            const int dst = f * n + j;
            if (dst >= target)
                continue;
            double acc = 0.0;
            const double* krow = kern[size_t (j)].data();
            for (int i = 0; i < L; ++i)
                acc += krow[size_t (i)] * double (base[size_t (i)]);
            out[size_t (dst)] = float (acc);
        }
    }
    return out;
}

// ------------------------------------------------------------- mel (slaney/slaney)
inline double hzToMelSlaney (double f)
{
    const double fSp = 200.0 / 3.0;
    if (f >= 1000.0)
        return 15.0 + std::log (f / 1000.0) / (std::log (6.4) / 27.0);
    return f / fSp;
}

inline double melToHzSlaney (double m)
{
    const double fSp = 200.0 / 3.0;
    if (m >= 15.0)
        return 1000.0 * std::exp ((std::log (6.4) / 27.0) * (m - 15.0));
    return fSp * m;
}

// torchaudio melscale_fbanks(513, 0, 12000, 128, 24000, "slaney", "slaney"), row-major [513][128].
inline std::vector<float> melFilterbankSlaney()
{
    const int nFreqs = 513, nMels = 128;
    std::vector<float> allFreqs; allFreqs.resize (size_t (nFreqs));
    for (int i = 0; i < nFreqs; ++i)
        allFreqs[size_t (i)] = 12000.0f * float (i) / float (nFreqs - 1);
    std::vector<double> fPts; fPts.resize (size_t (nMels + 2));
    const double mMin = hzToMelSlaney (0.0), mMax = hzToMelSlaney (12000.0);
    for (int i = 0; i < nMels + 2; ++i)
        fPts[size_t (i)] = melToHzSlaney (mMin + (mMax - mMin) * double (i) / double (nMels + 1));

    std::vector<float> fb (size_t (nFreqs * nMels), 0.0f);
    for (int f = 0; f < nFreqs; ++f)
    {
        for (int m = 0; m < nMels; ++m)
        {
            const double down = -(fPts[size_t (m)] - double (allFreqs[size_t (f)])) / (fPts[size_t (m + 1)] - fPts[size_t (m)]);
            const double up = (fPts[size_t (m + 2)] - double (allFreqs[size_t (f)])) / (fPts[size_t (m + 2)] - fPts[size_t (m + 1)]);
            double v = std::min (down, up);
            if (v < 0.0)
                v = 0.0;
            const double enorm = 2.0 / (fPts[size_t (m + 2)] - fPts[size_t (m)]);
            fb[size_t (f * nMels + m)] = float (v * enorm);
        }
    }
    return fb;
}

// Official encoder log-mel: mono44.1k chunk -> [800][128] for an 8 s chunk.
inline std::vector<float> logMelSpectrogram (const float* mono24, int len, int& framesOut)
{
    const int nfft = 1024, hop = 240, nMels = 128;
    const float melMean = -4.089994845986366f, melStd = 2.0242277159094813f;
    const int pad = (nfft - hop) / 2; // 392, reflect (encoder.py)
    const HalfSpec hs = stftHalf (mono24, len, nfft, hop, pad);
    framesOut = hs.frames;
    const auto fb = melFilterbankSlaney();
    std::vector<float> out (size_t (hs.frames * nMels), 0.0f);
    for (int fr = 0; fr < hs.frames; ++fr)
    {
        for (int m = 0; m < nMels; ++m)
        {
            double acc = 0.0;
            for (int b = 0; b < hs.bins; ++b)
            {
                const auto c = hs.data[size_t (fr * hs.bins + b)];
                const double mag = std::sqrt (double (c.real()) * double (c.real())
                                              + double (c.imag()) * double (c.imag()) + 1e-9);
                acc += mag * double (fb[size_t (b * nMels + m)]);
            }
            const double v = std::log (std::max (acc, 1e-5));
            out[size_t (fr * nMels + m)] = float ((v - double (melMean)) / double (melStd));
        }
    }
    return out;
}

// ------------------------------------------------------- separator spectrogram
// ONNX spec_in plane order is the PyTorch internal flatten order
// [ReL, ImL, ReR, ImR] (inputs=1, channels=2, real/imag fastest). Verified by
// comparing the pack's conv_in/decoder.conv_out weights channel-by-channel
// against the original PyTorch checkpoint (identity permutation, fp16
// rounding only): the graph consumes spec_in directly in the conv with no
// permutation nodes. NOTE: the pack README/gold vectors label the planes
// [ReL, ReR, ImL, ImR]; that order does NOT match the graph.
struct SepSpec
{
    int frames = 0;
    int bins = 0;
    std::vector<float> planes; // size 4 * frames * bins, order above
};

inline SepSpec separatorSTFT (const float* chL, const float* chR, int len)
{
    const int nfft = 2048, hop = 441;
    const HalfSpec L = stftHalf (chL, len, nfft, hop, nfft / 2);
    const HalfSpec R = stftHalf (chR, len, nfft, hop, nfft / 2);
    SepSpec s;
    s.frames = L.frames;
    s.bins = L.bins;
    s.planes.assign (size_t (4 * s.frames * s.bins), 0.0f);
    const size_t stride = size_t (s.frames * s.bins);
    for (int i = 0; i < s.frames * s.bins; ++i)
    {
        s.planes[size_t (i)] = L.data[size_t (i)].real();                  // ReL
        s.planes[stride + size_t (i)] = L.data[size_t (i)].imag();          // ImL
        s.planes[2 * stride + size_t (i)] = R.data[size_t (i)].real();      // ReR
        s.planes[3 * stride + size_t (i)] = R.data[size_t (i)].imag();      // ImR
    }
    return s;
}

inline void separatorISTFT (const float* reL, const float* reR, const float* imL, const float* imR,
                            int frames, int len, float* outL, float* outR)
{
    const int nfft = 2048, hop = 441, bins = nfft / 2 + 1;
    std::vector<std::complex<float>> specL; specL.resize (size_t (frames * bins));
    std::vector<std::complex<float>> specR; specR.resize (size_t (frames * bins));
    for (int i = 0; i < frames * bins; ++i)
    {
        specL[size_t (i)] = { reL[size_t (i)], imL[size_t (i)] };
        specR[size_t (i)] = { reR[size_t (i)], imR[size_t (i)] };
    }
    const auto yL = istftHalf (specL.data(), frames, nfft, hop, len, nfft / 2);
    const auto yR = istftHalf (specR.data(), frames, nfft, hop, len, nfft / 2);
    for (int i = 0; i < len; ++i)
    {
        outL[size_t (i)] = yL[size_t (i)];
        outR[size_t (i)] = yR[size_t (i)];
    }
}

} // namespace stemdsp
