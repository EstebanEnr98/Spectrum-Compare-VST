#pragma once

// VU (300 ms integration) and PPM (fast attack / slow decay) meters.
class VuPpm
{
public:
    struct Result
    {
        float vuL = -100.0f, vuR = -100.0f;
        float ppmL = -100.0f, ppmR = -100.0f;
        float vuM = -100.0f, vuS = -100.0f;
        float ppmM = -100.0f, ppmS = -100.0f;
    };

    void prepare (double sampleRate);
    void reset();
    void process (const float* left, const float* right, int numSamples);

    void setMode (bool ppm) noexcept { usePpm = ppm; }
    void setVUCalibration (float db) noexcept { vuCal = db; }
    void setPPMCalibration (float db) noexcept { ppmCal = db; }

    Result getResult() const noexcept { return result; }

private:
    double sr = 48000.0;
    float  vuCal = -18.0f, ppmCal = -18.0f;
    bool   usePpm = false;

    float vuEnvL = 0.0f, vuEnvR = 0.0f;
    float ppmEnvL = 0.0f, ppmEnvR = 0.0f;

    float vuCoef = 0.0f;
    float ppmAttack = 0.0f, ppmRelease = 0.0f;

    Result result;
};
