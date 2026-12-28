#pragma once

// VU (300 ms integration) and PPM (fast attack / slow decay) meters.
// L y R se miden sobre la señal de cada canal; M y S se miden sobre las
// señales mid = (L+R)/2 y side = (L-R)/2, no sobre L/R.
// v0.46: el detector VU paso de media rectificada (calibrado para seno) a
// potencia/RMS con la misma balistica IEC (un polo sobre x^2, tau para
// llegar al 99 % en 300 ms): en seno lee igual (0 VU a -18 dBFS RMS) pero
// en musica ya no subestima frente a un medidor basado en RMS. El PPM
// sigue siendo un detector de pico rectificado (ataque/liberacion).
// v0.47: la aguja VU suma un modelo analogico de segundo orden (resorte
// subamortiguado sobre la tension del detector): en regimen permanente
// asienta en el mismo valor calibrado, pero en transitorios oscila con
// overshoot como una aguja real (parametros propios: wn=2*pi*2.2 Hz,
// zeta=0.65, overshoot ~7 % de tension). No reproduce constantes medidas
// de ningun plugin de referencia; es el modelo fisico generico de un VU.
// v0.48: el detector de potencia baja a tau ~10 ms (solo promedia el
// cuadrado para entregar tension RMS instantanea) y toda la balistica
// queda en el resorte. Con detector lento + resorte (v0.47) habia doble
// suavizado y los picos de musica quedaban ~1.4 dB por debajo de la
// aguja de referencia en cadena; el regimen permanente no cambia.
// v0.49: resorte ASIMETRICO (ataque 3.4 Hz/zeta .38, caida 2.0 Hz/zeta
// .65), criterio propio ajustado por comparacion en cadena contra el
// medidor de referencia (maximos ~2.5 dB por encima del simetrico en
// transitorios; simulado offline con senal tipo musica). El regimen
// permanente y la calibracion no cambian. No se afirma que sean las
// constantes del plugin de referencia (no publicas).
// v0.50: ataque 3.8 Hz/zeta .35, caida 2.2 Hz/zeta .60 (simulado: ~+0.6 dB
// mas de maximo que v0.49 en transitorios, en linea con el resto de
// desvio de maximos retenidos visto en cadena, ~1.1-1.7 dB).
// v0.51: balistica segun los defaults publicados de VUMT 2 (RISE 300 ms,
// FALLBACK 300 ms, OVERSHOOT 1 %): resorte simetrico wn=16.14 rad/s,
// zeta=0.8263 (1 % de overshoot de tension, 99 % a los ~300 ms). Esto
// iguala el TIEMPO DE RESPUESTA con la referencia; el valor final en
// musica tambien depende del detector previo (ventana/cascada de la
// referencia, no publicos), para lo cual el panel suma trims por canal.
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

    // v0.47/v0.49: aguja analogica (resorte de segundo orden en tension),
    // asimetrica: ataque rapido/doble-pico, caida lenta.
    double needlePos[4] { 0.0, 0.0, 0.0, 0.0 };
    double needleVel[4] { 0.0, 0.0, 0.0, 0.0 };
    // v0.51: defaults VUMT 2 publicados (RISE 300 ms, FALLBACK 300 ms,
    // OVERSHOOT 1 %): zeta de overshoot 1 % = ln(100)/sqrt(pi^2+ln(100)^2)
    // = 0.8263; wn para asentamiento al 99 % en 300 ms ~= 4/(zeta*0.300)
    // = 16.14 rad/s (2.57 Hz), simetrico ataque/caida.
    static constexpr double vuOmegaAtk = 16.136;
    static constexpr double vuZetaAtk  = 0.8263;
    static constexpr double vuOmegaRel = 16.136;
    static constexpr double vuZetaRel  = 0.8263;

    float vuCoef = 0.0f;     // polo del detector de potencia (v0.48: tau ~10 ms)
    float ppmAttack = 0.0f, ppmRelease = 0.0f;

    Result result;
};
