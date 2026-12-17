#pragma once

#include <vector>
#include <array>

// Sample peak + 4x oversampled true peak, with clip latch.
class PeakMeter
{
public:
    struct Result
    {
        float peakL = -100.0f, peakR = -100.0f;
        float truePeakL = -100.0f, truePeakR = -100.0f;
        bool  clipL = false, clipR = false;
    };

    void prepare (double sampleRate);
    void reset();
    void process (const float* left, const float* right, int numSamples);

    void setTruePeak (bool on) noexcept { truePeakOn = on; }
    void setScale (float s) noexcept { scale = s; }
    void resetClip() noexcept { clipL = clipR = false; }

    Result getResult() const;

private:
    // 4x polyphase interpolation (BS.1770-4 Annex 2 style, 48-tap).
    static constexpr int kPhases = 4;
    static constexpr int kTaps   = 12;
    static const std::array<std::array<float, kTaps>, kPhases>& phases();

    double sr = 48000.0;
    bool   truePeakOn = false;
    float  scale = 1.0f;

    float  holdL = -100.0f, holdR = -100.0f;
    float  tpL = -100.0f, tpR = -100.0f;
    float  decayDbPerSample = 0.0f;
    bool   clipL = false, clipR = false;

    std::array<float, kTaps> histL {}, histR {};
    int histPos = 0;
};
