#pragma once

#include <vector>

// ITU-R BS.1770 / EBU R128 loudness meter.
// K-weighting coefficients are derived per sample rate (libebur128-style formulas),
// matching the original's runtime computation (no stored constants).
class Loudness
{
public:
    struct Result
    {
        float momentary   = -100.0f;
        float shortTerm   = -100.0f;
        float integrated  = -100.0f;
        float maxMomentary = -100.0f;
        float maxShortTerm = -100.0f;
    };

    void prepare (double sampleRate);
    void reset();
    void process (const float* left, const float* right, int numSamples);

    Result getResult() const noexcept { return result; }

private:
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void reset() { z1 = z2 = 0; }
        inline double process (double x)
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    void designKWeighting (double sr);
    void updateResult();

    double sr = 48000.0;
    Biquad shelfL, shelfR, hpL, hpR;

    std::vector<double> momRing, stRing;
    double momSum = 0.0, stSum = 0.0;
    int momIdx = 0, stIdx = 0, momLen = 0, stLen = 0;

    std::vector<double> blockEnergy;
    double blockAccum = 0.0;
    int blockSamples = 0, blockLen = 0;

    Result result;
};
