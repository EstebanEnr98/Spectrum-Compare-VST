#pragma once

// VU (300 ms integration) and PPM (fast attack / slow decay) meters.
// L y R se miden sobre la señal de cada canal; M y S se miden sobre las
// señales mid = (L+R)/2 y side = (L-R)/2, no sobre L/R.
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
    // 0 VU = senoidal de -18 dBFS RMS. Para ella, la media rectificada vale
    // 2*sqrt(2)/pi * RMS = -0.915 dB respecto al RMS: calibracion exacta -18.912 dBFS.
    float  vuCal = -18.912f, ppmCal = -18.0f;
    bool   usePpm = false;

    // Envolventes: L, R, M, S.
    float vuEnv[4] { 0.0f, 0.0f, 0.0f, 0.0f };
    float ppmEnv[4] { 0.0f, 0.0f, 0.0f, 0.0f };

    float vuCoef = 0.0f;
    float ppmAttack = 0.0f, ppmRelease = 0.0f;

    Result result;
};
