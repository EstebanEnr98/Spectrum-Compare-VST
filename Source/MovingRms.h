#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

// Moving-window RMS estimator (v0.45) for the VU panel "RMS" mode.
//
// For each of the four signals L, R, M=(L+R)/2 and S=(L-R)/2 (the same set
// VuPpm measures) it keeps a running sum of squares over the last N samples:
//
//     S[n] = S[n-1] + x[n]^2 - x[n-N]^2
//     RMS  = sqrt (max (0, S / N))
//
// with N = round (windowMs * sampleRate / 1000), clamped to the capacity
// allocated in prepare(). While the window is still filling, the divisor is
// the number of samples seen so far (own decision: a constant signal reads
// its true RMS from the first sample instead of ramping up over N samples).
//
// An optional one-pole smoothing stage runs on the instantaneous power
// (tau = smoothingMs; 0 ms disables it). On the first sample after prepare()
// or reset() the smoothed power is initialised to the instantaneous power
// so enabling smoothing does not introduce a ramp from silence.
//
// Real-time contract: prepare() is the only allocating function (called from
// prepareToPlay). process(), setWindowMs() and setSmoothingMs() never
// allocate and never lock; setWindowMs() only recomputes the running sums
// over the samples already in the ring buffer, so processor parameter
// changes can be applied from the audio thread.
//
// This is an independent implementation of the generic moving-window RMS
// technique. Window times, smoothing and the dB conversion are own choices
// of this project; nothing here claims to reproduce measured constants of
// any reference plugin.
class MovingRmsEstimator
{
public:
    enum { NumSignals = 4 }; // L, R, M, S

    // Allocates the ring buffers for maxWindowMs at this sample rate and
    // starts with windowMs / smoothingMs configured. Call from
    // prepareToPlay (not from the audio thread).
    void prepare (double sampleRateToUse, float windowMs, float smoothingMs,
                  float maxWindowMs = 1000.0f)
    {
        sampleRate = sampleRateToUse > 0.0 ? sampleRateToUse : 48000.0;
        capacitySamples = std::max (1, int (std::ceil (sampleRate * double (std::max (1.0f, maxWindowMs)) / 1000.0)));

        ring.assign (size_t (NumSignals) * size_t (capacitySamples), 0.0f);
        sumSq.assign (NumSignals, 0.0);
        smoothedPower.assign (NumSignals, 0.0);
        smoothedInit.assign (NumSignals, char (0));

        setSmoothingMs (smoothingMs);
        windowSamples = windowSamplesForMs (windowMs);
        reset();
    }

    void reset() noexcept
    {
        std::fill (ring.begin(), ring.end(), 0.0f);
        std::fill (sumSq.begin(), sumSq.end(), 0.0);
        std::fill (smoothedPower.begin(), smoothedPower.end(), 0.0);
        std::fill (smoothedInit.begin(), smoothedInit.end(), char (0));
        head = 0;
        count = 0;
    }

    void process (const float* left, const float* right, int numSamples) noexcept
    {
        if (capacitySamples <= 0 || numSamples <= 0)
            return;

        const double oneMinusCoef = 1.0 - smoothCoef;
        const bool deferSmooth = smoothCoef == 0.0; // tier A: coef 0 => smoothedPower = instantPower; solo se observa al fin del bloque

        for (int i = 0; i < numSamples; ++i)
        {
            const float l = left != nullptr ? left[i] : 0.0f;
            const float r = right != nullptr ? right[i] : l;
            const float x[NumSignals] = { l, r, 0.5f * (l + r), 0.5f * (l - r) };

            const long long denom = std::min (count + 1, static_cast<long long> (windowSamples));
            const bool evict = count >= windowSamples;

            int outIndex = head - windowSamples;
            if (outIndex < 0)
                outIndex += capacitySamples;

            for (int k = 0; k < NumSignals; ++k)
            {
                const size_t base = size_t (k) * size_t (capacitySamples);
                const double v = double (x[k]);
                double s = sumSq[k] + v * v;

                if (evict)
                {
                    const double old = double (ring[base + size_t (outIndex)]);
                    s -= old * old;
                }

                sumSq[k] = s;
                ring[base + size_t (head)] = x[k];

                if (! deferSmooth || i == numSamples - 1)
                {
                    const double instantPower = s / double (denom);

                    if (smoothedInit[k] == 0)
                    {
                        smoothedPower[k] = instantPower;
                        smoothedInit[k] = 1;
                    }
                    else
                    {
                        smoothedPower[k] = smoothCoef * smoothedPower[k] + oneMinusCoef * instantPower;
                    }
                }
            }

            if (++head >= capacitySamples)
                head = 0;

            ++count;
        }
    }

    // Linear RMS per signal (after the optional smoothing stage).
    void getRms (float out[NumSignals]) const noexcept
    {
        for (int k = 0; k < NumSignals; ++k)
            out[k] = smoothedInit[k] != 0
                        ? float (std::sqrt (std::max (0.0, smoothedPower[k])))
                        : 0.0f;
    }

    // Changes the window length without allocating: the running sums are
    // recomputed over the last newN samples already in the ring buffer.
    void setWindowMs (float newWindowMs) noexcept
    {
        if (capacitySamples <= 0)
            return;

        const int newN = windowSamplesForMs (newWindowMs);

        if (newN == windowSamples)
            return;

        windowSamples = newN;

        const long long m = std::min (std::min (count, static_cast<long long> (capacitySamples)),
                                      static_cast<long long> (windowSamples));

        for (int k = 0; k < NumSignals; ++k)
        {
            const size_t base = size_t (k) * size_t (capacitySamples);
            double s = 0.0;

            for (long long t = 1; t <= m; ++t)
            {
                int idx = head - int (t);
                if (idx < 0)
                    idx += capacitySamples;

                const double v = double (ring[base + size_t (idx)]);
                s += v * v;
            }

            sumSq[k] = s;

            if (smoothedInit[k] != 0)
                smoothedPower[k] = m > 0 ? s / double (m) : 0.0;
        }
    }

    void setSmoothingMs (float newSmoothingMs) noexcept
    {
        smoothingMs = std::max (0.0f, newSmoothingMs);
        smoothCoef = (smoothingMs <= 0.0f || sampleRate <= 0.0)
                        ? 0.0
                        : std::exp (-1.0 / ((double (smoothingMs) / 1000.0) * sampleRate));
    }

    int getWindowSamples() const noexcept    { return windowSamples; }
    int getCapacitySamples() const noexcept  { return capacitySamples; }
    double getSampleRate() const noexcept    { return sampleRate; }

private:
    int windowSamplesForMs (float ms) const noexcept
    {
        const long long n = std::llround (sampleRate * double (ms) / 1000.0);
        return static_cast<int> (std::clamp (n, 1LL, static_cast<long long> (std::max (1, capacitySamples))));
    }

    double sampleRate = 48000.0;
    int windowSamples = 1;
    int capacitySamples = 0;
    int head = 0;              // ring position of the next write (all signals share it)
    long long count = 0;       // total samples processed since prepare()/reset()

    float smoothingMs = 0.0f;
    double smoothCoef = 0.0;   // per-sample pole for the power smoothing (0 = off)

    std::vector<float> ring;   // NumSignals x capacitySamples, signal-major
    std::vector<double> sumSq;
    std::vector<double> smoothedPower;
    std::vector<char> smoothedInit;
};
