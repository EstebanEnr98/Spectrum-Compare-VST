#pragma once
#include <cmath>
#include <vector>   // v0.62: anillo del detector de ventana (modo medido)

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
// v0.53 (auditoria de calculos): ESA FORMULA ERA INCORRECTA. wn se habia
// despejado de ts ~= 4/(zeta*wn) (asentamiento al 2 %, aproximacion de
// manual): el t99 real de ese resorte es 260 ms, no 300 ms, y el valor
// exacto para 99 % a los 300 ms con zeta=0.8263 es wn=13.98 rad/s. Pero
// corregir solo eso ALEJABA la lectura en musica: en cadena, la brecha
// contra VUMT bajo de ~3.3 dB (v0.48, resorte simetrico) a ~1.8 dB
// (v0.49, ataque rapido asimetrico) al acelerar el ataque, evidencia de
// que la aguja de referencia NO es un resorte inercial puro: ataca las
// rafagas como un integrador de primer orden (alcanza 99 % a los 300 ms
// sin la inercia de velocidad de un segundo orden). v0.53 pasa a ese
// modelo: UN polo sobre la potencia con tau = 0.300/ln(100) = 65.14 ms
// (99 % de potencia a los 300 ms, RISE=FALLBACK de VUMT 2), sin resorte
// en serie (en v0.47 el resorte + detector de 300 ms era doble
// suavizado y aplanaba los picos ~1.4-3 dB). El overshoot del 1 % de
// VUMT equivale a +0.086 dB, por debajo del paso de lectura (0.1 dB):
// un primer orden no sobreoscila y el efecto es numericamente nulo en
// el valor mostrado. En regimen permanente (seno/DC/cuadrada) el valor
// es identico al de todas las versiones anteriores: exacto al centesimo.
class VuPpm
{
public:
    struct Result
    {
        float vuL = -100.0f, vuR = -100.0f;
        float ppmL = -100.0f, ppmR = -100.0f;
        float vuM = -100.0f, vuS = -100.0f;
        float vuValL = -100.0f, vuValR = -100.0f; // v0.66: pico dBFS con release (numero derecho)
        float vuValM = -100.0f, vuValS = -100.0f;
        float blkPeakDbL = -100.0f, blkPeakDbR = -100.0f; // v0.68: pico de bloque dBFS (LEDs por modulo)
        float blkPeakDbM = -100.0f, blkPeakDbS = -100.0f;
        float ppmM = -100.0f, ppmS = -100.0f;
        // v0.53: maximo intra-bloque del nivel VU/PPM (misma calibracion),
        // para que el hold del panel se capture en el hilo de audio y no
        // pierda picos entre frames de UI (30 Hz).
        float vuPeakL = -100.0f, vuPeakR = -100.0f;
        float ppmPeakL = -100.0f, ppmPeakR = -100.0f;
        float vuPeakM = -100.0f, vuPeakS = -100.0f;
        float ppmPeakM = -100.0f, ppmPeakS = -100.0f;
    };

    void prepare (double sampleRate);
    void reset();
    void process (const float* left, const float* right, int numSamples);

    void setMode (bool ppm) noexcept { usePpm = ppm; }
    void setVUCalibration (float db) noexcept { vuCal = db; }
    void setPPMCalibration (float db) noexcept { ppmCal = db; }
    // v0.56: opciones de ensayo (defaults = fabrica Standard VU). El
    // procesador las alimenta cada bloque desde los parametros.
    // Detector: 0 RMS(potencia tau10ms) | 1 Rectificado (media abs., factor
    // seno pi/(2*sqrt2)) | 2 Pico (envolvente ataque instantaneo, release ms).
    void setDetectorMode (int m) noexcept { detectorMode = m; }
    // v0.60: exponente del detector P-norm (1 = rectificado, 2 = RMS,
    // tender a inf = pico). Identificado en cadena con vu-test-2 (ruido
    // sostenido a -18 dBFS RMS): VUMT lee +2.1 VU; RMS da 0.0 y Pico +6:
    // p~4.7 reproduce el retenido +2.1. La calibracion se ajusta para que el seno lea
    // 0 VU: factor 1/(sqrt2 * E|sin|^p^(1/p)).
    void setDetectorP (float p) noexcept
    {
        pNormP = p < 1.0f ? 1.0f : (p > 12.0f ? 12.0f : p);
        const double mp = std::tgamma (0.5 * (double (pNormP) + 1.0))
                        / (std::sqrt (3.141592653589793) * std::tgamma (0.5 * (double (pNormP) + 2.0)));
        pNormCal = float (1.0 / (std::sqrt (2.0) * std::pow (mp, 1.0 / double (pNormP))));
    }
    void setPeakReleaseMs (float ms) noexcept
    {
        peakReleaseMs = ms;
        peakCoef = (float) std::exp (-1.0 / ((double (ms) / 1000.0) * sr));
    }
    // v0.63: release del VALOR VU actual que muestra el numero inferior
    // izquierdo (display): seguidor de pico con caida exponencial en
    // tension sobre la aguja. 0 = sigue a la aguja tal cual. No toca la
    // aguja ni el retenido (Display hold), solo el numero actual.
    void setValueReleaseMs (float ms) noexcept
    {
        valueReleaseMs = ms;
        valueReleaseCoef = ms > 0.5f ? (float) std::exp (-1.0 / (((double) ms / 1000.0) * sr)) : 0.0f;
    }

    // v0.71: reinicio del seguidor de pico de un canal (clic en LED/numero)
    void resetPeakChannel (int k) noexcept
    {
        if (k >= 0 && k < 4)
        {
            vuPeakDbfs[k] = 0.0;
            peakHoldCnt[k] = 0.0;
        }
    }
    // v0.58: resuelve el resorte desde los ajustes de Meter Settings.
    // VU-mode 0 (VUMT 2): cascada detector RMS tau10ms + resorte — RISE =
    // primer cruce del 99 %, FALLBACK = caida al 1 %, OVERSHOOT = pico de
    // tension %. VU-mode 1 (VUMT 1): resorte puro (sin detector en la
    // simulacion). VU-mode 2 (Ideal): integrador de primer orden, sin
    // overshoot, 99 % a RISE en ataque y a FALLBACK en caida.
    // v0.62: VU-mode 3 (VUMT 2 medido, default de fabrica): constantes
    // fijas identificadas en cadena contra VUMT con vu-tests/ (seno,
    // ruido y rafagas de seno de 100/20 ms): detector P-norm con ventana
    // rectangular de 5 ms en |x|^p + resorte asimetrico rapido (wn~42/46,
    // zeta~0.64/0.17) + dos polos de salida (28/58 ms asimetrico y
    // 20 ms), con p=4.5 por defecto. v0.65: ajuste a tasa completa
    // (fit16) tal que lo RETENIDO coincide display-exacto con VUMT:
    // ruido +2.06 (muestra +2.1), rafaga 100 ms -1.02 (muestra -1.0),
    // rafaga 20 ms -14.00 (muestra -14.0); escalon t99 ~259 ms y
    // caida ~317 ms. RISE/FALLBACK/OVERSHOOT no
    // aplican en este modo. No es la formula interna de VUMT (no
    // publica): es una identificacion aproximada sobre esas senales.
    // Aproximaciones documentadas: la formula interna exacta de VUMT no
    // es publica (ver la ayuda en SettingsPanel).
    void setSpecBallistics (double riseMs, double fallMs, double overshootPct, int vuMode);
    // v0.58: preset PPM por tipo (constantes de la envolvente + offset de
    // escala en dB). El procesador lo alimenta segun Meter Type.
    void setPpmPreset (float atkMs, float relMs, float offsetDb) noexcept
    {
        ppmAtkMs = atkMs; ppmRelMs = relMs; ppmTypeOffset = offsetDb;
        ppmAttack  = (float) std::exp (-1.0 / (((double) atkMs / 1000.0) * sr));
        ppmRelease = (float) std::exp (-1.0 / (((double) relMs / 1000.0) * sr));
    }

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

    // v0.53: sin resorte. Detector VU = integrador de primer orden sobre
    // la potencia, tau = 0.300/ln(100) = 65.143 ms (99 % de potencia a
    // los 300 ms; en tension el 99 % llega a los ~251 ms y el valor a
    // +/-0.05 dB a los 300 ms). Ver analisis completo en el encabezado.
    // v0.54: EL EXPERIMENTO v0.53 FALLO EN CADENA (captura del usuario:
    // retenido -2.1/-1.8 vs -0.2/-0.1 de VUMT, instantaneo ~3.3 dB abajo
    // en ambos canales). Se restaura la dinamica asimetrica rapida de
    // v0.50 (la que mejor coincidio en cadena: brecha 3.3 -> 1.8 dB al
    // acelerar el ataque v0.48->v0.49), ahora combinada con el hold en
    // hilo de audio de 5 s (en v0.50 el hold retenia solo 1.2 s y se
    // capturaba a 30 Hz en la UI). Ley exacta del detector de la
    // referencia: pendiente de identificacion con senales de prueba
    // calibradas (carpeta vu-tests/); no se afirma que estas constantes
    // sean las del plugin de referencia.
    double needlePos[4] { 0.0, 0.0, 0.0, 0.0 };
    double needleVel[4] { 0.0, 0.0, 0.0, 0.0 };
    // v0.55: FABRICA = ajustes Standard VU de VUMT deluxe (VU-mode VUMT 2,
    // RISE 300 ms, FALLBACK 300 ms, OVERSHOOT 1.0 %; verificado por el
    // usuario en Meter Settings). Resorte simetrico resuelto sobre la
    // CASCADA completa (detector RMS tau10ms + resorte, escalon de seno
    // 1 kHz): primer cruce del 99 % a los 300.0 ms y overshoot 1.000 %.
    // Solucion numerica: wn=14.2837126756, zeta=0.8255675541 (el resorte
    // puro equivalente: wn=13.9720383467, zeta=0.8260850546; la diferencia
    // compensa el retardo del detector, ~7 ms). (La v0.54 asimetrica
    // tenia overshoot de escalon +2.98 dB: no correspondia a OVERSHOOT 1.0
    // y no se entrego.) Holds de fabrica 5.0 s en aguja y en display
    // (procesador, v0.52/v0.53).
    // v0.58: estos cuatro valores los resuelve setSpecBallistics() desde
    // RISE/FALLBACK/OVERSHOOT (Meter Settings). Los defaults son la
    // solucion de fabrica v0.55 (300/300/1.0 en cascada) hasta el primer
    // calculo del procesador.
    double vuOmegaAtk = 14.2837126756;
    double vuZetaAtk  = 0.8255675541;
    double vuOmegaRel = 14.2837126756;
    double vuZetaRel  = 0.8255675541;

    float vuCoef = 0.0f;     // polo del detector de potencia (v0.54: tau ~10 ms)

    // v0.56: estado de las opciones detector/balistica ensayables.
    int   detectorMode = 0;    // 0 RMS, 1 Rectificado, 2 Pico, 3 P-norm (v0.60, default)
    double powEnvP[4] { 0.0, 0.0, 0.0, 0.0 }; // v0.60: media de |x|^p (ventana tau10ms)
    float pNormP = 5.0f;
    float pNormCal = 0.87768f; // factor seno para p=5 (setDetectorP lo recalcula)
    float peakReleaseMs = 65.0f;
    float peakCoef = 0.0f;     // release de la envolvente de pico
    float peakEnv[4] { 0.0f, 0.0f, 0.0f, 0.0f };
    double ballEnv[4] { 0.0, 0.0, 0.0, 0.0 }; // potencia para modo integrador
    // v0.62: modo medido (VU-mode 3). v0.72: recalibracion completa
    // (vu-tests 1-23): detector casi-rectificado (p=0.975) con ventana
    // rectangular calibrado por PICO de seno (0 VU = pico del seno en
    // CAL; un seno sostenido a -18 dBFS RMS lee +3.0 como VUMT en todo
    // el rango 20 Hz-10 kHz) + resorte asimetrico y TRES polos de
    // salida. v0.73: ajuste fino a frecuencia completa. v0.74: en
    // modo medido el resorte conmuta por error (target>posicion) y el
    // primer polo por la posicion del resorte (fit33/34, por bloques
    // y completo): error maximo 0.076 dB sobre seno/ruido/rafagas/
    // pulsos 2-100 ms/kick/snare/graves (ventana 18.75 ms;
    // aproximacion identificada, no el codigo interno de VUMT).
    bool   measuredMode = false;
    bool   outPolesOn = false;
    float  measuredDetP = 0.975f;   // v0.73: exponente del detector medido
    float  measuredDetCal = 1.57f;  // v0.73: cal. por pico (se recalcula en setSpecBallistics)
    double detWinMs = 5.0;
    int    detWinN = 0;
    std::vector<double> winRing;  // 4 canales x detWinN muestras de |x|^p
    double winSum[4] { 0.0, 0.0, 0.0, 0.0 };
    int    winIdx = 0;
    double outState1[4] { 0.0, 0.0, 0.0, 0.0 };
    double outState2[4] { 0.0, 0.0, 0.0, 0.0 };
    double outState3[4] { 0.0, 0.0, 0.0, 0.0 }; // v0.72
    double needleOut[4] { 0.0, 0.0, 0.0, 0.0 };
    double vuPeakDbfs[4] { 0.0, 0.0, 0.0, 0.0 }; // v0.66: pico (numero derecho, dBFS)
    double peakHoldCnt[4] { 0.0, 0.0, 0.0, 0.0 }; // v0.67: retencion del pico antes de decaer
    double peakHoldSamples = 96000.0; // v0.67: 2 s (se recalcula en prepare)
    float  valueReleaseMs = 0.0f;
    float  valueReleaseCoef = 0.0f;
    float  outPole1AtkMs = 0.0f, outPole1RelMs = 0.0f, outPole2Ms = 0.0f;
    float  outPole3AtkMs = 0.0f, outPole3RelMs = 0.0f; // v0.72
    float  outCoef1Atk = 0.0f, outCoef1Rel = 0.0f, outCoef2 = 0.0f;
    float  outCoef3Atk = 0.0f, outCoef3Rel = 0.0f; // v0.72
    void   updateOutCoefs() noexcept;
    // v0.58: VU-mode Ideal (integrador con RISE/FALLBACK propios) y preset
    // PPM por tipo de medidor (DIN/BBC/EBU/Nordic).
    float ballCoefAtk = 0.0f, ballCoefRel = 0.0f;
    bool  idealMode = false;
    float idealRiseMs = 300.0f, idealFallMs = 300.0f;
    float ppmAtkMs = 10.0f, ppmRelMs = 1500.0f;
    float ppmTypeOffset = 0.0f;
    float ppmAttack = 0.0f, ppmRelease = 0.0f;

    Result result;
};
