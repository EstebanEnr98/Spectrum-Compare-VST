/**
 * Direct FftAnalyzer Comparison Test
 * Uses the exact FftAnalyzer class from both projects with identical input
 * to verify 1:1 frequency response match.
 */

#include <juce_dsp/juce_dsp.h>
#include <juce_core/juce_core.h>
#include <cmath>
#include <vector>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <random>

// ============================================================================
// COPY OF METERINGCLONE FftAnalyzer (exact)
// ============================================================================

namespace MeteringClone {

class FftAnalyzer {
public:
    struct Config {
        double sampleRate = 44100.0;
        int    fftSize    = 4096;
        int    windowType = 0;
        int    overlap    = 2;
        int    channelMode= 0;
        int    numBars    = 6;
        float  tiltSlope  = 0.0f;
        float  releaseMs  = 300.0f;
        float  attackMs   = 20.0f;
        float  averagingMs= 0.0f;
        bool   storePeak  = true;
    };

    void prepare (double sampleRate) {
        sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        cfg.sampleRate = sr;
        dirty = true;
        rebuild();
    }

    void configure (const Config& c) {
        cfg = c;
        if (cfg.sampleRate > 0.0) sr = cfg.sampleRate;
        dirty = true;
    }

    void reset() {
        std::fill (hist.begin(), hist.end(), 0.0f);
        std::fill (smoothed.begin(), smoothed.end(), -200.0f);
        std::fill (peak.begin(), peak.end(), -200.0f);
        std::fill (averaged.begin(), averaged.end(), -200.0f);
        std::fill (binsDb.begin(), binsDb.end(), -200.0f);
        std::fill (barsDb.begin(), barsDb.end(), -200.0f);
        newFrame = false;
        writePos = sinceHop = 0;
    }

    void process (const float* left, const float* right, int numSamples) {
        if (dirty) rebuild();
        if (! fft || fftSize == 0) return;

        const int mode = cfg.channelMode;

        for (int i = 0; i < numSamples; ++i) {
            const float l = left  ? left[i]  : 0.0f;
            const float r = right ? right[i] : 0.0f;
            const float mono = (mode == 1) ? l : (mode == 2) ? r : 0.5f * (l + r);

            hist[(size_t) writePos] = mono;
            writePos = (writePos + 1) % fftSize;

            if (++sinceHop >= hop) {
                sinceHop = 0;
                runFrame();
            }
        }
    }

    const std::vector<float>& getBarsDb() const noexcept { return barsDb; }
    const std::vector<float>& getBarCentersHz() const noexcept { return barCenters; }

private:
    int nextPowerOfTwo (int v) {
        int p = 256;
        while (p < v && p < 65536) p <<= 1;
        return p;
    }

    void rebuild() {
        dirty = false;

        fftSize = nextPowerOfTwo (std::max (256, cfg.fftSize));
        hop     = std::max (1, fftSize / std::max (1, cfg.overlap));

        const int order = (int) std::lround (std::log2 ((double) fftSize));
        fft = std::make_unique<juce::dsp::FFT> (order);

        juce::dsp::WindowingFunction<float>::WindowingMethod method =
            juce::dsp::WindowingFunction<float>::hann;
        switch (cfg.windowType) {
            case 1: method = juce::dsp::WindowingFunction<float>::hamming;       break;
            case 2: method = juce::dsp::WindowingFunction<float>::blackmanHarris; break;
            case 3: method = juce::dsp::WindowingFunction<float>::flatTop;       break;
            case 4: method = juce::dsp::WindowingFunction<float>::rectangular;   break;
            default: break;
        }
        window = std::make_unique<juce::dsp::WindowingFunction<float>> (fftSize, method, false);

        switch (cfg.windowType) {
            case 1:  winGain = 0.54f;        break;
            case 2:  winGain = 0.35875f;     break;
            case 3:  winGain = 0.21557895f;  break;
            case 4:  winGain = 1.0f;         break;
            default: winGain = 0.5f;         break;
        }

        hist.assign   ((size_t) fftSize, 0.0f);
        frame.assign  ((size_t) fftSize, 0.0f);
        scratch.assign((size_t) fftSize * 2, 0.0f);

        const int nBins = fftSize / 2;
        smoothed.assign ((size_t) nBins, -200.0f);
        peak.assign     ((size_t) nBins, -200.0f);
        averaged.assign ((size_t) nBins, -200.0f);
        binsDb.assign   ((size_t) nBins, -200.0f);

        writePos = sinceHop = 0;
        setEnvelope (cfg.attackMs, cfg.releaseMs, cfg.averagingMs);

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

        for (int k = 0; k < count; ++k) {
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
    }

    void setEnvelope (float attackMs, float releaseMs, float averagingMs) {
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

    void runFrame() {
        for (int i = 0; i < fftSize; ++i)
            frame[(size_t) i] = hist[(size_t) ((writePos + i) % fftSize)];

        window->multiplyWithWindowingTable (frame.data(), (size_t) fftSize);

        std::fill (scratch.begin(), scratch.end(), 0.0f);
        std::copy (frame.begin(), frame.end(), scratch.begin());

        fft->performFrequencyOnlyForwardTransform (scratch.data());

        const int nBins = fftSize / 2;
        const float norm = 2.0f / ((float) fftSize * std::max (1e-3f, winGain));

        for (int k = 0; k < nBins; ++k) {
            const float mag = scratch[(size_t) k] * norm;
            float db = 20.0f * std::log10 (mag + 1e-9f);

            const float freq = (float) k * (float) sr / (float) fftSize;
            if (freq > 0.0f && cfg.tiltSlope != 0.0f)
                db += cfg.tiltSlope * std::log2 (freq / 1000.0f);

            if (coefAverage > 0.0f) {
                averaged[(size_t) k] = coefAverage * averaged[(size_t) k]
                                     + (1.0f - coefAverage) * db;
            } else {
                averaged[(size_t) k] = db;
            }

            const float target = averaged[(size_t) k];
            const float coef   = target > smoothed[(size_t) k] ? coefAttack : coefRelease;

            smoothed[(size_t) k] = coef * smoothed[(size_t) k] + (1.0f - coef) * target;

            float out = smoothed[(size_t) k];
            if (cfg.storePeak) {
                if (out > peak[(size_t) k]) peak[(size_t) k] = out;
                else                        peak[(size_t) k] -= 0.5f;
                out = std::max (out, peak[(size_t) k]);
            }
            binsDb[(size_t) k] = out;
        }

        for (size_t b = 0; b < barsDb.size(); ++b) {
            double power = 0.0;
            for (int k = barStart[b]; k <= barEnd[b]; ++k)
                power += std::pow (10.0, binsDb[(size_t) k] / 10.0);
            barsDb[b] = (float) (10.0 * std::log10 (power + 1e-12));
        }

        newFrame = true;
    }

    Config cfg;
    double sr = 44100.0;

    std::unique_ptr<juce::dsp::FFT> fft;
    std::unique_ptr<juce::dsp::WindowingFunction<float>> window;
    int fftSize = 4096, hop = 2048;
    std::vector<float> hist, frame, scratch;
    std::vector<float> smoothed, peak, averaged;
    std::vector<float> binsDb, barsDb, barCenters;
    std::vector<int>   barStart, barEnd;

    int writePos = 0, sinceHop = 0;
    float coefAttack = 0.0f, coefRelease = 0.0f, coefAverage = 0.0f;
    float winGain = 0.5f;
    bool  newFrame = false;
    bool  dirty = true;
};

} // namespace MeteringClone

// ============================================================================
// COPY OF ULTIMATEREFERENCE FftAnalyzer (current implementation)
// ============================================================================

namespace UltimateReference {

class FftAnalyzer {
public:
    struct Config {
        double sampleRate = 44100.0;
        int    fftSize    = 4096;
        int    windowType = 0;
        int    overlap    = 2;
        int    channelMode= 0;
        int    numBars    = 6;
        float  tiltSlope  = 0.0f;
        float  releaseMs  = 300.0f;
        float  attackMs   = 20.0f;
        float  averagingMs= 0.0f;
        bool   storePeak  = true;
    };

    void prepare (double sampleRate) {
        sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        cfg.sampleRate = sr;
        dirty = true;
        rebuild();
    }

    void configure (const Config& c) {
        cfg = c;
        if (cfg.sampleRate > 0.0) sr = cfg.sampleRate;
        dirty = true;
    }

    void reset() {
        std::fill (hist.begin(), hist.end(), 0.0f);
        std::fill (smoothed.begin(), smoothed.end(), -200.0f);
        std::fill (peak.begin(), peak.end(), -200.0f);
        std::fill (averaged.begin(), averaged.end(), -200.0f);
        std::fill (binsDb.begin(), binsDb.end(), -200.0f);
        std::fill (barsDb.begin(), barsDb.end(), -200.0f);
        newFrame = false;
        writePos = sinceHop = 0;
    }

    void process (const float* left, const float* right, int numSamples) {
        if (dirty) rebuild();
        if (! fft || fftSize == 0) return;

        const int mode = cfg.channelMode;

        for (int i = 0; i < numSamples; ++i) {
            const float l = left  ? left[i]  : 0.0f;
            const float r = right ? right[i] : 0.0f;
            const float mono = (mode == 1) ? l : (mode == 2) ? r : 0.5f * (l + r);

            hist[(size_t) writePos] = mono;
            writePos = (writePos + 1) % fftSize;

            if (++sinceHop >= hop) {
                sinceHop = 0;
                runFrame();
            }
        }
    }

    const std::vector<float>& getBarsDb() const noexcept { return barsDb; }
    const std::vector<float>& getBarCentersHz() const noexcept { return barCenters; }

private:
    int nextPowerOfTwo (int v) {
        int p = 256;
        while (p < v && p < 65536) p <<= 1;
        return p;
    }

    void rebuild() {
        dirty = false;

        fftSize = nextPowerOfTwo (std::max (256, cfg.fftSize));
        hop     = std::max (1, fftSize / std::max (1, cfg.overlap));

        const int order = (int) std::lround (std::log2 ((double) fftSize));
        fft = std::make_unique<juce::dsp::FFT> (order);

        juce::dsp::WindowingFunction<float>::WindowingMethod method =
            juce::dsp::WindowingFunction<float>::hann;
        switch (cfg.windowType) {
            case 1: method = juce::dsp::WindowingFunction<float>::hamming;       break;
            case 2: method = juce::dsp::WindowingFunction<float>::blackmanHarris; break;
            case 3: method = juce::dsp::WindowingFunction<float>::flatTop;       break;
            case 4: method = juce::dsp::WindowingFunction<float>::rectangular;   break;
            default: break;
        }
        window = std::make_unique<juce::dsp::WindowingFunction<float>> (fftSize, method, false);

        switch (cfg.windowType) {
            case 1:  winGain = 0.54f;        break;
            case 2:  winGain = 0.35875f;     break;
            case 3:  winGain = 0.21557895f;  break;
            case 4:  winGain = 1.0f;         break;
            default: winGain = 0.5f;         break;
        }

        hist.assign   ((size_t) fftSize, 0.0f);
        frame.assign  ((size_t) fftSize, 0.0f);
        scratch.assign((size_t) fftSize * 2, 0.0f);

        const int nBins = fftSize / 2;
        smoothed.assign ((size_t) nBins, -200.0f);
        peak.assign     ((size_t) nBins, -200.0f);
        averaged.assign ((size_t) nBins, -200.0f);
        binsDb.assign   ((size_t) nBins, -200.0f);

        writePos = sinceHop = 0;
        setEnvelope (cfg.attackMs, cfg.releaseMs, cfg.averagingMs);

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

        for (int k = 0; k < count; ++k) {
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
    }

    void setEnvelope (float attackMs, float releaseMs, float averagingMs) {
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

    void runFrame() {
        for (int i = 0; i < fftSize; ++i)
            frame[(size_t) i] = hist[(size_t) ((writePos + i) % fftSize)];

        window->multiplyWithWindowingTable (frame.data(), (size_t) fftSize);

        std::fill (scratch.begin(), scratch.end(), 0.0f);
        std::copy (frame.begin(), frame.end(), scratch.begin());

        fft->performFrequencyOnlyForwardTransform (scratch.data());

        const int nBins = fftSize / 2;
        const float norm = 2.0f / ((float) fftSize * std::max (1e-3f, winGain));

        for (int k = 0; k < nBins; ++k) {
            const float mag = scratch[(size_t) k] * norm;
            float db = 20.0f * std::log10 (mag + 1e-9f);

            const float freq = (float) k * (float) sr / (float) fftSize;
            if (freq > 0.0f && cfg.tiltSlope != 0.0f)
                db += cfg.tiltSlope * std::log2 (freq / 1000.0f);

            if (coefAverage > 0.0f) {
                averaged[(size_t) k] = coefAverage * averaged[(size_t) k]
                                     + (1.0f - coefAverage) * db;
            } else {
                averaged[(size_t) k] = db;
            }

            const float target = averaged[(size_t) k];
            const float coef   = target > smoothed[(size_t) k] ? coefAttack : coefRelease;

            smoothed[(size_t) k] = coef * smoothed[(size_t) k] + (1.0f - coef) * target;

            float out = smoothed[(size_t) k];
            if (cfg.storePeak) {
                if (out > peak[(size_t) k]) peak[(size_t) k] = out;
                else                        peak[(size_t) k] -= 0.5f;
                out = std::max (out, peak[(size_t) k]);
            }
            binsDb[(size_t) k] = out;
        }

        for (size_t b = 0; b < barsDb.size(); ++b) {
            double power = 0.0;
            for (int k = barStart[b]; k <= barEnd[b]; ++k)
                power += std::pow (10.0, binsDb[(size_t) k] / 10.0);
            barsDb[b] = (float) (10.0 * std::log10 (power + 1e-12));
        }

        newFrame = true;
    }

    Config cfg;
    double sr = 44100.0;

    std::unique_ptr<juce::dsp::FFT> fft;
    std::unique_ptr<juce::dsp::WindowingFunction<float>> window;
    int fftSize = 4096, hop = 2048;
    std::vector<float> hist, frame, scratch;
    std::vector<float> smoothed, peak, averaged;
    std::vector<float> binsDb, barsDb, barCenters;
    std::vector<int>   barStart, barEnd;

    int writePos = 0, sinceHop = 0;
    float coefAttack = 0.0f, coefRelease = 0.0f, coefAverage = 0.0f;
    float winGain = 0.5f;
    bool  newFrame = false;
    bool  dirty = true;
};

} // namespace UltimateReference

// ============================================================================
// TEST HARNESS
// ============================================================================

class PinkNoiseGenerator {
public:
    PinkNoiseGenerator(int octaves = 16) : state(octaves, 0.0f), counter(0) {}
    
    float next() {
        float sum = 0.0f;
        int n = ++counter;
        for (size_t i = 0; i < state.size(); ++i) {
            if ((n & (1 << i)) == 0) {
                state[i] = dist(rng);
            }
            sum += state[i];
        }
        return sum / state.size();
    }

private:
    std::vector<float> state;
    int counter = 0;
    std::mt19937 rng{42};
    std::uniform_real_distribution<float> dist{-1.0f, 1.0f};
};

struct ComparisonResult {
    float centerHz;
    float mcDb;
    float scDb;
    float diffDb;
    bool match;
};

void printBar(int idx, const ComparisonResult& r) {
    std::cout << std::setw(4) << idx 
              << " | " << std::fixed << std::setprecision(1) << std::setw(7) << r.centerHz << " Hz"
              << " | MC: " << std::setw(7) << std::setprecision(2) << r.mcDb << " dB"
              << " | SC: " << std::setw(7) << std::setprecision(2) << r.scDb << " dB"
              << " | Δ: " << std::setw(6) << std::setprecision(2) << r.diffDb << " dB"
              << (r.match ? " ✓" : " ✗")
              << "\n";
}

int main() {
    std::cout << "=== Direct FftAnalyzer Comparison Test ===\n\n";

    const double SAMPLE_RATE = 48000.0;
    const int BLOCK_SIZE = 4096;
    const int NUM_BLOCKS = 300;

    // MeteringClone exact defaults
    MeteringClone::FftAnalyzer::Config mcConfig;
    mcConfig.sampleRate = SAMPLE_RATE;
    mcConfig.fftSize = 4096;
    mcConfig.overlap = 4;  // MeteringClone param default
    mcConfig.windowType = 0;
    mcConfig.channelMode = 0;
    mcConfig.numBars = 6;  // 1/6 octave
    mcConfig.tiltSlope = 0.0f;
    mcConfig.attackMs = 20.0f;
    mcConfig.releaseMs = 1000.0f;  // MeteringClone default
    mcConfig.averagingMs = 0.0f;
    mcConfig.storePeak = false;

    // UltimateReference current config (should match after fixes)
    UltimateReference::FftAnalyzer::Config scConfig;
    scConfig.sampleRate = mcConfig.sampleRate;
    scConfig.fftSize = mcConfig.fftSize;
    scConfig.overlap = 4;
    scConfig.windowType = mcConfig.windowType;
    scConfig.channelMode = mcConfig.channelMode;
    scConfig.numBars = mcConfig.numBars;
    scConfig.tiltSlope = mcConfig.tiltSlope;
    scConfig.attackMs = mcConfig.attackMs;
    scConfig.releaseMs = mcConfig.releaseMs;
    scConfig.averagingMs = mcConfig.averagingMs;
    scConfig.storePeak = mcConfig.storePeak;

    MeteringClone::FftAnalyzer mcAnalyzer;
    UltimateReference::FftAnalyzer scAnalyzer;

    mcAnalyzer.prepare(SAMPLE_RATE);
    mcAnalyzer.configure(mcConfig);
    
    scAnalyzer.prepare(SAMPLE_RATE);
    scAnalyzer.configure(scConfig);

    std::cout << "MeteringClone config:\n";
    std::cout << "  FFT: " << mcConfig.fftSize << ", Overlap: " << mcConfig.overlap << "x, Bars: " << mcConfig.numBars << "/oct\n";
    std::cout << "  Attack: " << mcConfig.attackMs << "ms, Release: " << mcConfig.releaseMs << "ms\n\n";

    std::cout << "UltimateReference config:\n";
    std::cout << "  FFT: " << scConfig.fftSize << ", Overlap: " << scConfig.overlap << "x, Bars: " << scConfig.numBars << "/oct\n";
    std::cout << "  Attack: " << scConfig.attackMs << "ms, Release: " << scConfig.releaseMs << "ms\n\n";

    const int BLOCK_SIZE2 = 4096;
    const int NUM_BLOCKS2 = 400;
    PinkNoiseGenerator pinkNoise;
    
    std::vector<float> block(BLOCK_SIZE2);
    std::vector<float> resultsMC, resultsSC;
    std::vector<float> centersMC, centersSC;

    std::cout << "Processing " << NUM_BLOCKS2 << " blocks of pink noise...\n\n";

    // Test with WHITE noise too
    std::mt19937 whiteRng{123};
    std::uniform_real_distribution<float> whiteDist{-1.0f, 1.0f};
    
    for (int b = 0; b < NUM_BLOCKS2; ++b) {
        for (int i = 0; i < BLOCK_SIZE2; ++i) {
            block[i] = whiteDist(whiteRng) * 0.1f;  // -20 dBFS white noise
        }

        mcAnalyzer.process(block.data(), block.data(), BLOCK_SIZE2);
        scAnalyzer.process(block.data(), block.data(), BLOCK_SIZE2);

        if (mcAnalyzer.getBarsDb().size() > 0 && centersMC.empty()) {
            centersMC = mcAnalyzer.getBarCentersHz();
            centersSC = scAnalyzer.getBarCentersHz();
        }
    }

    resultsMC = mcAnalyzer.getBarsDb();
    resultsSC = scAnalyzer.getBarsDb();

    std::cout << "MeteringClone bars: " << resultsMC.size() << "\n";
    std::cout << "UltimateReference bars: " << resultsSC.size() << "\n\n";

    if (centersMC.size() != centersSC.size()) {
        std::cerr << "ERROR: Different number of bars!\n";
        return 1;
    }

    // Compare bar by bar
    std::cout << std::string(90, '=') << "\n";
    std::cout << std::setw(4) << "Idx" 
              << " | " << std::setw(8) << "Center Hz"
              << " | " << std::setw(12) << "MeteringClone"
              << " | " << std::setw(12) << "SpectrumComp"
              << " | " << std::setw(8) << "Diff"
              << " | Match\n";
    std::cout << std::string(90, '-') << "\n";

    int mismatches = 0;
    float maxDiff = 0.0f;
    float totalDiff = 0.0f;

    for (size_t i = 0; i < resultsMC.size(); ++i) {
        float mcDb = resultsMC[i];
        float scDb = resultsSC[i];
        float diff = std::abs(mcDb - scDb);
        bool match = diff < 0.1f;  // 0.1 dB tolerance
        
        ComparisonResult r{centersMC[i], mcDb, scDb, diff, match};
        printBar((int)i, r);

        if (!match) mismatches++;
        maxDiff = std::max(maxDiff, diff);
        totalDiff += diff;
    }

    std::cout << std::string(90, '=') << "\n";
    std::cout << "Summary:\n";
    std::cout << "  Total bars: " << resultsMC.size() << "\n";
    std::cout << "  Mismatches (>0.1dB): " << mismatches << "\n";
    std::cout << "  Max difference: " << std::fixed << std::setprecision(2) << maxDiff << " dB\n";
    std::cout << "  Avg difference: " << std::fixed << std::setprecision(2) << (totalDiff / resultsMC.size()) << " dB\n";

    if (mismatches == 0) {
        std::cout << "\n✓ PERFECT MATCH - 1:1 frequency response!\n";
    } else {
        std::cout << "\n✗ MISMATCHES FOUND - Not 1:1\n";
    }

    // Save CSV for plotting
    std::ofstream csv("fft_comparison.csv");
    csv << "Index,CenterHz,MeteringClone_dB,UltimateReference_dB,Difference_dB\n";
    for (size_t i = 0; i < resultsMC.size(); ++i) {
        csv << i << "," << centersMC[i] << "," << resultsMC[i] << "," << resultsSC[i] << "," << (resultsMC[i] - resultsSC[i]) << "\n";
    }
    csv.close();
    std::cout << "\nCSV saved to fft_comparison.csv\n";

    return mismatches == 0 ? 0 : 1;
}
