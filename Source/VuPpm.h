#pragma once

// VU (300 ms integration) and PPM (fast attack / slow decay) meters.
// L y R se miden sobre la señal de cada canal; M y S se miden sobre las
// señales mid = (L+R)/2 y side = (L-R)/2, no sobre L/R.
// v0.46: el detector VU paso de media rectificada (calibrado para seno) a
// potencia/RMS con la misma balistica IEC (un polo sobre x^2, tau para
// llegar al 99 % en 300 ms): en seno lee igual (0 VU a -18 dBFS RMS) pero
// en musica ya no subestima frente a un medidor basado en RMS. El PPM
// sigue siendo un detector de pico rectificado (ataque/liberacion).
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
    // 0 VU = senoidal de -18 dBFS RMS. Con detector de potencia:
    // 10*log10(potencia) - vuCal, y un seno de -18 dBFS RMS tiene
    // potencia -18 dB -> calibracion exacta -18.0 dBFS.
    float  vuCal = -18.0f, ppmCal = -18.0f;
    bool   usePpm = false;

    // Envolventes: L, R, M, S. vuPowEnv es potencia media (x^2 filtrado).
    double vuPowEnv[4] { 0.0, 0.0, 0.0, 0.0 };
    float  ppmEnv[4] { 0.0f, 0.0f, 0.0f, 0.0f };

    float vuCoef = 0.0f;
    float ppmAttack = 0.0f, ppmRelease = 0.0f;

    Result result;
};
