#pragma once

#include "FftAnalyzer.h"
#include <vector>

// Scrolling spectrogram built from an internal FFT analyzer.
class Spectrogram
{
public:
    struct Config
    {
        double sampleRate = 44100.0;
        int    fftSize    = 4096;
        int    windowType = 0;
        int    overlap    = 2;
        int    channelMode= 0;
        int    maxColumns = 512;
    };

    void prepare (double sampleRate);
    void configure (const Config& c);
    void process (const float* left, const float* right, int numSamples);
    void setHold (bool h) noexcept { hold = h; }
    void clear();

    int   getNumColumns() const noexcept { return count; }
    int   getNumBins()    const noexcept { return (int) columns.empty() ? 0 : (int) columns[0].size(); }
    float getPixel (int col, int bin) const;

private:
    FftAnalyzer analyzer;
    Config cfg;
    std::vector<std::vector<float>> columns;
    int  head = 0;
    int  count = 0;
    bool hold = false;
};
