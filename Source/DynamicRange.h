#pragma once

#include <vector>

// Dynamic-range meter: DR = peak_dB - rms_dB.
class DynamicRange
{
public:
    struct Result
    {
        float peakLdb   = -100.0f;
        float rmsLdb    = -100.0f;
        float rmsMonoDb = -100.0f;
    };

    void prepare (double sampleRate);
    void reset();
    void process (const float* left, const float* right, int numSamples);
    Result getResult() const noexcept { return result; }

private:
    double sr = 48000.0;
    std::vector<double> ringL, ringR;
    double sumL = 0.0, sumR = 0.0;
    int idx = 0, len = 0;
    float peakL = 0.0f, peakR = 0.0f;
    Result result;
};
