#pragma once

#include <juce_dsp/juce_dsp.h>
#include <memory>
#include <vector>

// Real-FFT spectrum analyzer with fractional-octave bars, tilt and peak hold.
class FftAnalyzer
{
public:
    struct Config
    {
        double sampleRate = 44100.0;
        int    fftSize    = 4096;
        int    windowType = 0;   // 0 Hann, 1 Hamming, 2 Blackman-Harris, 3 Flat Top, 4 None
        int    overlap    = 2;   // 2, 4, 8, 16
        int    channelMode= 0;   // 0 L+R, 1 L, 2 R, 3 Side (L-R)
        int    numBars    = 3;   // 3, 6, 12 bars per octave
        float  tiltSlope  = 0.0f;// dB/oct (referenced to 1 kHz)
        float  releaseMs  = 300.0f;
        float  attackMs   = 20.0f;   // rise time; must be much faster than release
        float  averagingMs= 0.0f;    // extra symmetric smoothing (0 = off)
        bool   storePeak  = true;
    };

    void prepare (double sampleRate);
    void configure (const Config& c);
    void reset();

    // Envelope-only update: keeps the current spectrum on screen (no reset),
    // so dragging Attack / Release / Averaging is visible in real time.
    void setEnvelope (float attackMs, float releaseMs, float averagingMs);
    void setStorePeak (bool shouldStore);

    void process (const float* left, const float* right, int numSamples);

    const std::vector<float>& getBinsDb()      const noexcept { return binsDb; }
    const std::vector<float>& getBarsDb()      const noexcept { return barsDb; }
    const std::vector<float>& getBarPeaksDb()  const noexcept { return barsPeakDb; }
    const std::vector<float>& getBarCentersHz()const noexcept { return barCenters; }

    bool consumeNewFrame() noexcept { const bool f = newFrame; newFrame = false; return f; }

    double getSampleRate() const noexcept { return sr; }

private:
    void rebuild();
    void runFrame();

    Config cfg;
    double sr = 44100.0;

    std::unique_ptr<juce::dsp::FFT> fft;
    std::unique_ptr<juce::dsp::WindowingFunction<float>> window;
    int fftSize = 4096, hop = 2048;
    std::vector<float> hist, frame, scratch;
    std::vector<float> smoothed, peak, averaged;
    std::vector<float> binsDb, barsDb, barsPeakDb, barCenters;
    std::vector<int>   barStart, barEnd;
    std::vector<int>   barBinIdx, barWeightOff; // tier A: integracion precalculada en rebuild()
    std::vector<double> barWeights;
    std::vector<double> binPow, binPeakPow;     // tier A: potencias por bin, una vez por frame

    int writePos = 0, sinceHop = 0;
    float coefAttack = 0.0f, coefRelease = 0.0f, coefAverage = 0.0f;
    float winGain = 0.5f;      // window coherent gain (mean of w[n])
    float winEnbw = 1.5f;      // window equivalent noise bandwidth (bins)
    float  barCorrectionDb = 0.0f; // v0.84 opt: constantes por frame precalculadas en rebuild()
    double barEdge = 1.0;        // pow(2, 1/(2*numBars)) — misma expresion que en runFrame
    bool  newFrame = false;
    bool  dirty = true;
};
