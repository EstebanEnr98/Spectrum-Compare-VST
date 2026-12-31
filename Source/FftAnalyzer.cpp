#include "FftAnalyzer.h"
#include <cmath>
#include <algorithm>

namespace
{
    int nextPowerOfTwo (int v)
    {
        int p = 256;
        while (p < v && p < 65536) p <<= 1;
        return p;
    }
}

void FftAnalyzer::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 44100.0;
    cfg.sampleRate = sr;
    dirty = true;
    rebuild();
}

void FftAnalyzer::configure (const Config& c)
{
    cfg = c;
    if (cfg.sampleRate > 0.0) sr = cfg.sampleRate;
    dirty = true;
}

void FftAnalyzer::setEnvelope (float attackMs, float releaseMs, float averagingMs)
{
    cfg.attackMs    = attackMs;
    cfg.releaseMs   = releaseMs;
    cfg.averagingMs = averagingMs;

    const double hopSec = (double) hop / sr;
    const double relSec = std::max (1.0f, cfg.releaseMs) * 0.001;
    const double atkSec = std::max (0.5f, cfg.attackMs)  * 0.001;

    coefAttack  = (float) std::exp (std::log (0.1) * hopSec / atkSec);
    coefRelease = (float) std::exp (std::log (0.1) * hopSec / relSec);

    coefAverage = 0.0f;
    if (cfg.averagingMs > 0.5f)
        coefAverage = (float) std::exp (std::log (0.1) * hopSec
                                        / (cfg.averagingMs * 0.001));
}

void FftAnalyzer::setStorePeak (bool shouldStore)
{
    cfg.storePeak = shouldStore;
    if (! shouldStore)
        std::fill (peak.begin(), peak.end(), -200.0f);
}

void FftAnalyzer::reset()
{
    std::fill (hist.begin(), hist.end(), 0.0f);
    std::fill (smoothed.begin(), smoothed.end(), -200.0f);
    std::fill (peak.begin(), peak.end(), -200.0f);
    std::fill (averaged.begin(), averaged.end(), -200.0f);
    std::fill (binsDb.begin(), binsDb.end(), -200.0f);
    std::fill (barsDb.begin(), barsDb.end(), -200.0f);
    newFrame = false;
    writePos = sinceHop = 0;
}

void FftAnalyzer::rebuild()
{
    dirty = false;

    fftSize = nextPowerOfTwo (std::max (256, cfg.fftSize));
    hop     = std::max (1, fftSize / std::max (1, cfg.overlap));

    const int order = (int) std::lround (std::log2 ((double) fftSize));
    fft = std::make_unique<juce::dsp::FFT> (order);

    juce::dsp::WindowingFunction<float>::WindowingMethod method =
        juce::dsp::WindowingFunction<float>::hann;
    switch (cfg.windowType)
    {
        case 1: method = juce::dsp::WindowingFunction<float>::hamming;       break;
        case 2: method = juce::dsp::WindowingFunction<float>::blackmanHarris; break;
        case 3: method = juce::dsp::WindowingFunction<float>::flatTop;       break;
        case 4: method = juce::dsp::WindowingFunction<float>::rectangular;   break;
        default: break;
    }
    window = std::make_unique<juce::dsp::WindowingFunction<float>> (fftSize, method, false);

    // Coherent gain = mean(w[n]) = a0 of the window. Dividing by it makes a
    // full-scale sine read 0 dBFS on the display.
    switch (cfg.windowType)
    {
        case 1:  winGain = 0.54f;        winEnbw = 1.3628f;   break;   // Hamming
        case 2:  winGain = 0.35875f;     winEnbw = 2.0044f;   break;   // Blackman-Harris
        case 3:  winGain = 0.21557895f;  winEnbw = 3.8197f;   break;   // Flat Top
        case 4:  winGain = 1.0f;         winEnbw = 1.0f;      break;   // None
        default: winGain = 0.5f;         winEnbw = 1.5f;      break;   // Hann
    }

    // v0.84 opt: constantes de runFrame que solo dependen de la
    // configuracion (mismas expresiones, evaluadas una vez por rebuild).
    barCorrectionDb = 10.0f * std::log10 (std::max (1.0f, winEnbw));
    barEdge = std::pow (2.0, 1.0 / (2.0 * double (std::max (1, cfg.numBars))));

    hist.assign   ((size_t) fftSize, 0.0f);
    frame.assign  ((size_t) fftSize, 0.0f);
    scratch.assign((size_t) fftSize * 2, 0.0f);

    const int nBins = fftSize / 2;
    smoothed.assign ((size_t) nBins, -200.0f);
    peak.assign     ((size_t) nBins, -200.0f);
    averaged.assign ((size_t) nBins, -200.0f);
    binsDb.assign   ((size_t) nBins, -200.0f);

    writePos = sinceHop = 0;

    // One-pole per hop. The exponent makes the envelope cover 90 % of a step
    // in the stated time, which is the same law the RTA ballistics use.
    setEnvelope (cfg.attackMs, cfg.releaseMs, cfg.averagingMs);

    // Fractional-octave bars (same layout as the RTA, anchored at 440 Hz).
    const int N = std::max (1, cfg.numBars);
    const double Nlog2anchor = std::log2 (440.0) * N;
    double frac = std::fmod (Nlog2anchor, 1.0);
    if (frac < 0.0) frac += 1.0;

    const double fLo = 20.0;
    const double fHi = sr * 0.5;
    const double lo = std::ceil (std::log2 (fLo) * N - frac) + frac;
    const double hi = std::floor (std::log2 (fHi) * N - frac) + frac;
    const int count = std::max (0, (int) std::ceil (hi - lo) + 1);

    barCenters.clear();
    barStart.clear();
    barEnd.clear();

    for (int k = 0; k < count; ++k)
    {
        const double idx = lo + k;
        const double fc  = std::pow (2.0, idx / N);
        if (fc >= fHi) break;

        const double edge = std::pow (2.0, 1.0 / (2.0 * N));
        int s = (int) std::floor (fc / edge * fftSize / sr);
        int e = (int) std::ceil  (fc * edge * fftSize / sr);
        s = juce::jlimit (0, nBins - 1, s);
        e = juce::jlimit (0, nBins - 1, e);

        barCenters.push_back ((float) fc);
        barStart.push_back (s);
        barEnd.push_back (e);
    }

    barsDb.assign (barStart.size(), -200.0f);
    barsPeakDb.assign (barStart.size(), -200.0f);

    // Tier A: pesos de integracion por barra precalculados con las mismas
    // expresiones que evaluaba runFrame por frame (lo/hi/k0/k1/w, mismo orden).
    barBinIdx.clear();
    barWeights.clear();
    barWeightOff.assign (barCenters.size() + 1, 0);
    binPow.assign ((size_t) nBins, 0.0);
    binPeakPow.assign ((size_t) nBins, 0.0);
    {
        const double dfR = sr / (double) fftSize;
        for (size_t b = 0; b < barCenters.size(); ++b)
        {
            const double fc = (double) barCenters[b];
            const double lo = fc / barEdge;
            const double hi = fc * barEdge;
            const int k0 = juce::jmax (0, (int) std::floor (lo / dfR - 0.5));
            const int k1 = juce::jmin (nBins - 1, (int) std::ceil (hi / dfR + 0.5));
            for (int k = k0; k <= k1; ++k)
            {
                const double binLo = ((double) k - 0.5) * dfR;
                const double binHi = ((double) k + 0.5) * dfR;
                const double overlap = juce::jmax (0.0, juce::jmin (hi, binHi)
                                                      - juce::jmax (lo, binLo));
                const double w = overlap / dfR;
                if (w <= 0.0) continue;
                barBinIdx.push_back (k);
                barWeights.push_back (w);
            }
            barWeightOff[b + 1] = (int) barBinIdx.size();
        }
    }
}

void FftAnalyzer::process (const float* left, const float* right, int numSamples)
{
    if (dirty) rebuild();
    if (! fft || fftSize == 0) return;

    const int mode = cfg.channelMode;

    for (int i = 0; i < numSamples; ++i)
    {
        const float l = left  ? left[i]  : 0.0f;
        const float r = right ? right[i] : 0.0f;
        const float mono = (mode == 1) ? l : (mode == 2) ? r
                         : (mode == 3) ? 0.5f * (l - r)
                                       : 0.5f * (l + r);

        hist[(size_t) writePos] = mono;
        if (++writePos >= fftSize) writePos = 0; // v0.84: misma secuencia que (writePos+1)%fftSize, sin modulo por muestra

        if (++sinceHop >= hop)
        {
            sinceHop = 0;
            runFrame();
        }
    }
}

void FftAnalyzer::runFrame()
{
    // Tier A: hist directo al scratch de la FFT (antes: hist -> frame -> scratch,
    // mismos valores en scratch[0..fftSize) antes del transform).
    {
        const int first = juce::jmin (fftSize, fftSize - writePos);
        std::copy (hist.begin() + writePos, hist.begin() + writePos + first, scratch.begin());
        if (first < fftSize)
            std::copy (hist.begin(), hist.begin() + (fftSize - first), scratch.begin() + first);
    }

    window->multiplyWithWindowingTable (scratch.data(), (size_t) fftSize);

    // v0.84 opt: la mitad baja la sobrescribe la copia; solo se cera la
    // mitad imaginaria (mismo buffer de entrada para la FFT).
    std::fill (scratch.begin() + fftSize, scratch.end(), 0.0f);

    fft->performFrequencyOnlyForwardTransform (scratch.data());

    const int nBins = fftSize / 2;
    const float norm = 2.0f / ((float) fftSize * std::max (1e-3f, winGain));

    for (int k = 0; k < nBins; ++k)
    {
        const float mag = scratch[(size_t) k] * norm;
        float db = 20.0f * std::log10 (mag + 1e-9f);

        const float freq = (float) k * (float) sr / (float) fftSize;
        if (freq > 0.0f && cfg.tiltSlope != 0.0f)
            db += cfg.tiltSlope * std::log2 (freq / 1000.0f);

        if (coefAverage > 0.0f)
        {
            // Optional symmetric averaging (the "Averaging" control).
            averaged[(size_t) k] = coefAverage * averaged[(size_t) k]
                                 + (1.0f - coefAverage) * db;
        }
        else
        {
            averaged[(size_t) k] = db;
        }

        const float target = averaged[(size_t) k];
        const float coef   = target > smoothed[(size_t) k] ? coefAttack : coefRelease;

        smoothed[(size_t) k] = coef * smoothed[(size_t) k] + (1.0f - coef) * target;

        float out = smoothed[(size_t) k];
        if (cfg.storePeak)
        {
            if (out > peak[(size_t) k]) peak[(size_t) k] = out;
            else                        peak[(size_t) k] -= 0.5f;
            out = std::max (out, peak[(size_t) k]);
        }
        binsDb[(size_t) k] = out;
        binPow[(size_t) k] = std::pow (10.0, binsDb[(size_t) k] / 10.0); // tier A: una vez por bin (antes una por barra que lo incluia)
        if (cfg.storePeak)
            binPeakPow[(size_t) k] = std::pow (10.0, peak[(size_t) k] / 10.0);
    }

    const float barCorrection = barCorrectionDb; // v0.84 opt: precalculado en rebuild()

    for (size_t b = 0; b < barsDb.size(); ++b)
    {
        // Integrate the exact fractional-octave band instead of rounding its
        // edges outwards. The old floor/ceil window added up to two extra bins
        // at low frequencies, which flattened white noise to ~2.1 dB/oct; the
        // recovered Metering filter bank rises ~3 dB/oct.
        // Tier A: mismos bins, pesos y orden de suma que el calculo por frame
        // anterior, ahora precalculados en rebuild() (ver F1) + binPow.
        double power = 0.0;
        double peakPower = 0.0;
        for (int idx = barWeightOff[b]; idx < barWeightOff[b + 1]; ++idx)
        {
            const int k = barBinIdx[(size_t) idx];
            const double w = barWeights[(size_t) idx];
            power += w * binPow[(size_t) k];
            if (cfg.storePeak)
                peakPower += w * binPeakPow[(size_t) k];
        }
        barsDb[b] = (float) (10.0 * std::log10 (power + 1e-12)) - barCorrection;
        barsPeakDb[b] = cfg.storePeak
                      ? (float) (10.0 * std::log10 (peakPower + 1e-12)) - barCorrection
                      : barsDb[b];
    }

    newFrame = true;
}
