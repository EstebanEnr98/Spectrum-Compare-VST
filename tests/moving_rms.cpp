// Moving-window RMS estimator tests (v0.45).
//
// Estimator checks (DC, sine, silence, block-size independence, window
// resize, smoothing) run anywhere: compile standalone with
//   g++ -DMOVING_RMS_UNIT_ONLY tests/moving_rms.cpp -o moving_rms_test
// The SpectrumProcessor integration checks at the bottom are included
// unless MOVING_RMS_UNIT_ONLY is defined (they need JUCE + the plugin
// code, like the other tests in this folder).

#include "../Source/MovingRms.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>

#ifndef MOVING_RMS_UNIT_ONLY
#include "../Source/PluginProcessor.h"
#endif

namespace
{

int failures = 0;

void check (bool ok, const char* message)
{
    if (! ok)
    {
        std::cerr << "FAIL: " << message << "\n";
        ++failures;
    }
}

void checkNear (double actual, double expected, double tolerance, const char* message)
{
    if (std::abs (actual - expected) > tolerance)
    {
        std::cerr << "FAIL: " << message << " actual=" << actual
                  << " expected=" << expected << " tol=" << tolerance << "\n";
        ++failures;
    }
}

void feedEstimator (MovingRmsEstimator& est, const std::vector<float>& left,
                    const std::vector<float>& right, int blockSize)
{
    const int total = int (std::min (left.size(), right.size()));

    for (int pos = 0; pos < total; pos += blockSize)
    {
        const int n = std::min (blockSize, total - pos);
        est.process (left.data() + pos, right.data() + pos, n);
    }
}

// Reference RMS over the last `window` samples ending at `end`, computed
// the naive way (independent of the estimator's running sum).
double bruteRms (const std::vector<float>& signal, size_t end, int window)
{
    const size_t count = std::min (end, size_t (window));
    const size_t begin = end - count;
    double sum = 0.0;

    for (size_t i = begin; i < end; ++i)
        sum += double (signal[i]) * double (signal[i]);

    return std::sqrt (sum / double (count));
}

std::vector<float> makeSine (int total, double sampleRate, double freq, double amplitude,
                             double phase = 0.0)
{
    std::vector<float> out;
    out.resize (size_t (total));

    for (int i = 0; i < total; ++i)
        out[size_t (i)] = float (amplitude * std::sin (2.0 * 3.141592653589793 * freq * double (i) / sampleRate + phase));

    return out;
}

void runEstimatorTests()
{
    constexpr double sr = 44100.0;

    // Silence -> exactly zero on every signal.
    {
        MovingRmsEstimator est;
        est.prepare (sr, 300.0f, 0.0f);
        const std::vector<float> zeros (48000, 0.0f);
        feedEstimator (est, zeros, zeros, 512);
        float rms[4];
        est.getRms (rms);
        for (int k = 0; k < 4; ++k)
            check (rms[k] == 0.0f, "silence reads zero");
    }

    // DC: RMS == amplitude from the first window on; M follows, S cancels.
    {
        MovingRmsEstimator est;
        est.prepare (sr, 300.0f, 0.0f);
        const std::vector<float> dc (48000, 0.5f);
        feedEstimator (est, dc, dc, 1024);
        float rms[4];
        est.getRms (rms);
        checkNear (rms[0], 0.5, 1e-7, "DC L == amplitude");
        checkNear (rms[1], 0.5, 1e-7, "DC R == amplitude");
        checkNear (rms[2], 0.5, 1e-7, "DC M == amplitude");
        checkNear (rms[3], 0.0, 1e-7, "DC S == 0 for identical channels");
    }

    // Sine: matches a brute-force reference over the last window, and the
    // textbook A/sqrt(2) steady-state value.
    {
        const auto sine = makeSine (200000, sr, 1000.0, 0.8);
        MovingRmsEstimator est;
        est.prepare (sr, 100.0f, 0.0f); // 4410 samples = exactly 100 cycles at 1 kHz
        feedEstimator (est, sine, sine, 1024);
        float rms[4];
        est.getRms (rms);
        checkNear (rms[0], bruteRms (sine, sine.size(), 4410), 1e-6, "sine matches brute-force window RMS");
        checkNear (rms[0], 0.8 / std::sqrt (2.0), 0.004, "sine steady state == A/sqrt(2)");
    }

    // Block-size independence: same signal, same final RMS for block
    // sizes 1, 7, 64, 512 and 8192 (per-sample arithmetic order is fixed).
    {
        const int total = 200000;
        std::vector<float> left, right;
        left.resize (size_t (total));
        right.resize (size_t (total));

        for (int i = 0; i < total; ++i)
        {
            const double t = double (i) / 48000.0;
            left[size_t (i)] = float (0.3 * std::sin (2.0 * 3.141592653589793 * 440.0 * t) + (i > 48000 ? 0.2 : 0.0));
            right[size_t (i)] = float (0.7 * std::sin (2.0 * 3.141592653589793 * 330.0 * t + 1.0));
        }

        float reference[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        bool haveReference = false;

        for (int block : { 1, 7, 64, 512, 8192 })
        {
            MovingRmsEstimator est;
            est.prepare (48000.0, 300.0f, 37.0f);
            feedEstimator (est, left, right, block);
            float rms[4];
            est.getRms (rms);

            if (! haveReference)
            {
                for (int k = 0; k < 4; ++k)
                    reference[k] = rms[k];
                haveReference = true;
            }
            else
            {
                for (int k = 0; k < 4; ++k)
                    checkNear (rms[k], reference[k], 1e-9, "block-size independent result");
            }
        }
    }

    // Stereo independence: DC on L only.
    {
        MovingRmsEstimator est;
        est.prepare (48000.0, 100.0f, 0.0f);
        const std::vector<float> left (48000, 0.5f), right (48000, 0.0f);
        feedEstimator (est, left, right, 512);
        float rms[4];
        est.getRms (rms);
        checkNear (rms[0], 0.5, 1e-7, "L-only DC: L");
        checkNear (rms[1], 0.0, 1e-7, "L-only DC: R silent");
        checkNear (rms[2], 0.25, 1e-7, "L-only DC: M=(L+R)/2");
        checkNear (rms[3], 0.25, 1e-7, "L-only DC: S=(L-R)/2");
    }

    // Window resize mid-stream (no allocation, sums recomputed from ring).
    {
        const auto sine = makeSine (100800, 48000.0, 1000.0, 0.6);
        MovingRmsEstimator est;
        est.prepare (48000.0, 300.0f, 0.0f);

        const std::vector<float> headPart (sine.begin(), sine.begin() + 96000);
        feedEstimator (est, headPart, headPart, 1024);

        float rms[4];
        est.setWindowMs (50.0f); // 2400 samples
        est.getRms (rms);
        checkNear (rms[0], bruteRms (sine, 96000, 2400), 1e-6, "resize to 50 ms matches brute force");

        const std::vector<float> tailPart (sine.begin() + 96000, sine.end());
        feedEstimator (est, tailPart, tailPart, 512);
        est.getRms (rms);
        checkNear (rms[0], bruteRms (sine, sine.size(), 2400), 1e-6, "resized window keeps tracking new samples");

        est.setWindowMs (1000.0f); // 48000 samples == capacity
        est.getRms (rms);
        checkNear (rms[0], bruteRms (sine, sine.size(), 48000), 1e-6, "resize to 1000 ms matches brute force");
    }

    // Smoothing: 0 ms reaches the window value as soon as the window is
    // full of the new signal; 100 ms lags behind a step, then converges.
    {
        const std::vector<float> silence (4800, 0.0f), dc (48000, 0.5f);

        MovingRmsEstimator plain;
        plain.prepare (48000.0, 100.0f, 0.0f);
        feedEstimator (plain, silence, silence, 512);
        const std::vector<float> dcWindow (4800, 0.5f);
        feedEstimator (plain, dcWindow, dcWindow, 512);
        float rms[4];
        plain.getRms (rms);
        checkNear (rms[0], 0.5, 1e-7, "no smoothing: DC step exact after one window");

        MovingRmsEstimator smoothed;
        smoothed.prepare (48000.0, 100.0f, 100.0f);
        feedEstimator (smoothed, silence, silence, 512);
        const std::vector<float> dcShort (480, 0.5f); // 10 ms step
        feedEstimator (smoothed, dcShort, dcShort, 480);
        smoothed.getRms (rms);
        check (rms[0] < 0.30f, "smoothing lags behind a step");

        feedEstimator (smoothed, dc, dc, 1024);
        smoothed.getRms (rms);
        checkNear (rms[0], 0.5, 0.01, "smoothing converges to the DC value");
    }

    // Long-run drift: running sumWithWindow over 2M samples stays exact for DC.
    {
        MovingRmsEstimator est;
        est.prepare (48000.0, 1000.0f, 0.0f);
        const std::vector<float> dc (8192, 0.25f);

        for (int n = 0; n < 2000000 / 8192; ++n)
            est.process (dc.data(), dc.data(), 8192);

        float rms[4];
        est.getRms (rms);
        checkNear (rms[0], 0.25, 1e-6, "no running-sum drift over 2M samples");
    }
}

#ifndef MOVING_RMS_UNIT_ONLY

void feedProcessor (SpectrumProcessor& p, const std::vector<float>& left,
                    const std::vector<float>& right, int blockSize)
{
    juce::MidiBuffer midi;
    const int total = int (std::min (left.size(), right.size()));

    for (int pos = 0; pos < total; pos += blockSize)
    {
        const int n = std::min (blockSize, total - pos);
        juce::AudioBuffer<float> buffer (2, n);

        for (int i = 0; i < n; ++i)
        {
            buffer.setSample (0, i, left[size_t (pos + i)]);
            buffer.setSample (1, i, right[size_t (pos + i)]);
        }

        p.processBlock (buffer, midi);
    }
}

void runProcessorTests()
{
    // DC 0.5 (both channels): RMS = -6.02 dBFS -> +18 = 11.98 VU units.
    {
        SpectrumProcessor p;
        p.prepareToPlay (48000.0, 512);
        const std::vector<float> dc (48000, 0.5f);
        feedProcessor (p, dc, dc, 512);
        checkNear (p.vizVuRms[0].load(), 20.0 * std::log10 (0.5) + 18.0, 0.05, "processor DC -> vizVuRms");
        check (p.vizVuRms[3].load() < -90.0f, "processor DC identical channels -> S silent");
    }

    // Sine 1 kHz, A = 0.25: RMS = A/sqrt(2) = -15.05 dBFS -> 2.95 VU units.
    {
        SpectrumProcessor p;
        p.prepareToPlay (48000.0, 512);
        const auto sine = makeSine (48000, 48000.0, 1000.0, 0.25);
        feedProcessor (p, sine, sine, 512);
        checkNear (p.vizVuRms[0].load(), 20.0 * std::log10 (0.25 / std::sqrt (2.0)) + 18.0, 0.15,
                   "processor sine -> vizVuRms");
    }

    // Silence -> floor.
    {
        SpectrumProcessor p;
        p.prepareToPlay (48000.0, 512);
        const std::vector<float> zeros (4800, 0.0f);
        feedProcessor (p, zeros, zeros, 512);
        check (p.vizVuRms[0].load() < -90.0f, "processor silence -> vizVuRms floor");
    }

    // Block-size independence through the processor.
    {
        const std::vector<float> dc (48000, 0.5f);
        SpectrumProcessor p1, p2;
        p1.prepareToPlay (48000.0, 512);
        p2.prepareToPlay (48000.0, 512);
        feedProcessor (p1, dc, dc, 64);
        feedProcessor (p2, dc, dc, 512);
        checkNear (p1.vizVuRms[0].load(), p2.vizVuRms[0].load(), 0.01,
                   "processor result independent of block size");
    }
}

#endif // MOVING_RMS_UNIT_ONLY

} // namespace

int main()
{
    runEstimatorTests();

#ifndef MOVING_RMS_UNIT_ONLY
    {
        juce::ScopedJuceInitialiser_GUI gui;
        runProcessorTests();
    }
#endif

    if (failures == 0)
        std::cout << "Moving RMS tests PASS\n";

    return failures == 0 ? 0 : 1;
}
