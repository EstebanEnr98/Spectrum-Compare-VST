#include "SettingsPanel.h"
#include "WheelComboBox.h"

#include "Parameters.h"

namespace
{
    const juce::Colour kPanel { 0xff1f1e1e };
    const juce::Colour kRail  { 0xff242323 };
    const juce::Colour kGrid  { 0xff3e3d3d };
    const juce::Colour kText  { 0xffececec };
    const juce::Colour kDim   { 0xff9a9a9a };
    const juce::Colour kAccent{ 0xffe8a52e };

    // v0.84 fix mojibake: String(const char*) es ASCII; los literales con
    // ±/…/acentos van por aca (CharPointer_UTF8).
    juce::String stUtf8 (const char* text) { return juce::String (juce::CharPointer_UTF8 (text)); }

    constexpr int kRailW = 110;

    struct Def
    {
        const char* group;
        const char* id;
        const char* label;
    };

    // Human-readable value text, matching the units the original displays.
    juce::String formatValue (const juce::String& id, double v)
    {
        if (id.containsIgnoreCase ("Freq"))
        {
            if (v >= 1000.0)
                return juce::String (v / 1000.0, v >= 10000.0 ? 0 : 1) + " kHz";

            return juce::String (v, v < 100.0 ? 1 : 0) + " Hz";
        }

        if (id == ParamIDs::vuMeterRmsWindowMs || id == ParamIDs::vuMeterRmsSmoothingMs)
            return juce::String (juce::roundToInt (v)) + " ms";

        if (id == ParamIDs::loudnessTruePeakCeiling)
            return juce::String (v, 1) + " dBTP";

        if (id.containsIgnoreCase ("Lufs"))
            return juce::String (v, 1) + " LUFS";

        if (id.containsIgnoreCase ("Mag") || id.containsIgnoreCase ("Calibration"))
            return juce::String (v, 1) + " dB";

        if (id.containsIgnoreCase ("Attack") || id.containsIgnoreCase ("Release")
            || id.containsIgnoreCase ("PeakHold"))
            return juce::String (juce::roundToInt (v)) + " ms";

        if (id.containsIgnoreCase ("OverlapCoeff"))
            return juce::String (v, 2) + "x";

        if (id.containsIgnoreCase ("monitor") && id.endsWith ("Q")) // v0.83
            return juce::String (v, 2);

        return juce::String (v, 1);
    }

    double parseValue (const juce::String& text)
    {
        auto s = text.trim();
        double mult = 1.0;

        if (s.endsWithIgnoreCase ("kHz"))       { mult = 1000.0; s = s.dropLastCharacters (3); }
        else if (s.endsWithIgnoreCase ("Hz"))   { s = s.dropLastCharacters (2); }
        else if (s.endsWithIgnoreCase ("ms"))   { s = s.dropLastCharacters (2); }
        else if (s.endsWithIgnoreCase ("dB"))   { s = s.dropLastCharacters (2); }
        else if (s.endsWithIgnoreCase ("x"))    { s = s.dropLastCharacters (1); }

        return s.getDoubleValue() * mult;
    }

    // Every setting the original exposes, grouped the same way.
    const Def kDefs[] =
    {
        // ---- Analyzer ----------------------------------------------------
        { "Analyzer", ParamIDs::analyzerMagLow,         "Range low"       },
        { "Analyzer", ParamIDs::analyzerMagHigh,        "Range high"      },

        // ---- RTA ---------------------------------------------------------
        { "RTA", ParamIDs::rtaFiltersPerOct,   "Filter size"    },
        { "RTA", ParamIDs::rtaAttackTime,      "Attack"         },
        { "RTA", ParamIDs::rtaReleaseTime,     "Release"        },
        { "RTA", ParamIDs::rtaPeakHoldTime,    "Peak hold time" },
        { "RTA", ParamIDs::rtaHold,            "Hold"           },
        { "RTA", ParamIDs::rtaTilt,            "Tilt"           },
        { "RTA", ParamIDs::rtaOverlapCoeff,    "Overlap"        },
        { "RTA", ParamIDs::rtaChannelMode,     "Channel mode"   },
        { "RTA", ParamIDs::rtaFreqLow,         "Freq low"       },
        { "RTA", ParamIDs::rtaFreqHigh,        "Freq high"      },

        // ---- Meters ------------------------------------------------------
        { "Meters", ParamIDs::peakMeterScale, "Peak scale"     },
        { "Meters", ParamIDs::useTruePeak,    "Use true peak"  },

        // ---- Loudness ----------------------------------------------------
        { "Loudness", ParamIDs::loudnessUpdateBlocks, "Update rate"  },
        { "Loudness", ParamIDs::loudnessTargetPreset, "Target preset" },
        { "Loudness", ParamIDs::loudnessTargetLufs, "Target (LUFS)" },
        { "Loudness", ParamIDs::loudnessTruePeakCeiling, "True-peak ceiling" },

        // ---- Monitor (escucha) -------------------------------------------
        { "Monitor", ParamIDs::monitorHpEnabled, "HP filter on"  },
        { "Monitor", ParamIDs::monitorHpFreq,    "HP frequency"  },
        { "Monitor", ParamIDs::monitorLpEnabled, "LP filter on"  },
        { "Monitor", ParamIDs::monitorLpFreq,    "LP frequency"  },
        { "Monitor", ParamIDs::monitorBpEnabled, "BP filter on"  }, // v0.83
        { "Monitor", ParamIDs::monitorBpFreq,    "BP frequency"  }, // v0.83
        { "Monitor", ParamIDs::monitorHpQ,       "HP Q"          }, // v0.83: Q fija 1.0 real, ajustable aca
        { "Monitor", ParamIDs::monitorLpQ,       "LP Q"          }, // v0.83
        { "Monitor", ParamIDs::monitorBpQ,       "BP Q"          }, // v0.83
        { "Monitor", ParamIDs::monitorSlope,     "Slope"         }, // v0.83
        { "Monitor", ParamIDs::monitorPhase,     "Phase"         }, // v0.84

        // ---- Phase -------------------------------------------------------
        { "Phase", ParamIDs::phaseScopeDisplayMode,   "Display"     },
        { "Phase", ParamIDs::phaseScopeResolution,    "Resolution"  },
        { "Phase", ParamIDs::phaseScopePersistance,   "Persistence" },
        { "Phase", ParamIDs::phaseScopeNormalization, "Normalize"   },

        // ---- VU ----------------------------------------------------------
        { "VU", ParamIDs::vuMeterType,           "Meter type"     },
        { "VU", ParamIDs::vuMeterVuMode,         "VU mode"        },
        { "VU", ParamIDs::vuMeterRiseMs,         "Rise (ms)"      },
        { "VU", ParamIDs::vuMeterFallbackMs,     "Fallback (ms)"  },
        { "VU", ParamIDs::vuMeterOvershootPct,   "Overshoot (%)"  },
        { "VU", ParamIDs::vuMeterVUCalibration,  "VU calibration" },
        { "VU", ParamIDs::vuMeterPPMCalibration, "PPM calibration"},
        { "VU", ParamIDs::vuMeterDetector,       "VU detector"    },
        { "VU", ParamIDs::vuMeterPeakReleaseMs,  "Peak release"   },
        { "VU", ParamIDs::vuMeterDetectorP,      "Detector exponent (p)" },
        { "VU", ParamIDs::vuMeterValueReleaseMs, "Peak release (ms)" },
        { "VU", ParamIDs::vuMeterLedPeakDb,      "LED peak (dBFS)" },
        { "VU", ParamIDs::vuMeterLedClipDb,      "LED clip (dBFS)" },
        { "VU", ParamIDs::vuMeterClipHoldS,      "LED clip hold (s)" },
        { "VU", ParamIDs::vuMeterClipHoldInf,    "LED clip hold inf" },
        { "VU", ParamIDs::vuMeterHoldNeedleS,    "Hold needle (s)" },
        { "VU", ParamIDs::vuMeterHoldNeedleInf,  "Hold needle inf" },
        { "VU", ParamIDs::vuMeterDisplayHoldS,   "Display hold (s)" },
        { "VU", ParamIDs::vuMeterDisplayHoldInf, "Display hold inf" },

        { "VU", ParamIDs::vuTestMode,              "Test signal (meter only)" },

        // ---- Spectrogram -------------------------------------------------
        { "Spectrogram", ParamIDs::spectrogramFFTSize,     "FFT size"     },
        { "Spectrogram", ParamIDs::spectrogramFFTOverlap,  "FFT overlap"  },
        { "Spectrogram", ParamIDs::spectrogramFFTWindow,   "FFT window"   },
        { "Spectrogram", ParamIDs::spectrogramChannelMode, "Channel mode" },
        { "Spectrogram", ParamIDs::spectrogramHold,        "Hold"         }
    };

    // Tooltip text per parameter: hand-written for the known params, with a
    // generated fallback (choices / range from the parameter itself) for the rest.
    juce::String paramHelpText (const juce::AudioProcessorParameter* param, const juce::String& id,
                                const juce::String& group, const juce::String& label)
    {
        using Entry = std::pair<juce::String, juce::String>;
        static const Entry entries[] =
        {
            { ParamIDs::analyzerMagLow, "Piso de la escala vertical del analizador en dB (nivel inferior visible)." },
            { ParamIDs::analyzerMagHigh, "Techo de la escala vertical del analizador en dB (nivel superior visible)." },
            { ParamIDs::rtaFiltersPerOct, "Resolucion del banco de filtros RTA: filtros por octava. Mas filtros = mas bandas y mas detalle por frecuencia." },
            { ParamIDs::rtaAttackTime, "Ataque del detector RTA: que tan rapido sube ante un transitorio." },
            { ParamIDs::rtaReleaseTime, "Liberacion del detector RTA: que tan rapido baja despues de un pico." },
            { ParamIDs::rtaPeakHoldTime, "Tiempo que el pico RTA se mantiene retenido antes de caer." },
            { ParamIDs::rtaHold, "Activa la retencion de picos en el RTA." },
            { ParamIDs::rtaTilt, "Inclinacion visual del RTA en dB por octava (solo presentacion)." },
            { ParamIDs::rtaOverlapCoeff, "Solapamiento entre bandas RTA vecinas: suaviza los bordes entre filtros." },
            { ParamIDs::rtaChannelMode, "Canal del RTA: suma L+R, solo L o solo R, segun las opciones." },
            { ParamIDs::rtaFreqLow, "Frecuencia minima (primera banda) del banco RTA." },
            { ParamIDs::rtaFreqHigh, "Frecuencia maxima (ultima banda) del banco RTA." },
            { ParamIDs::peakMeterScale, "Escala y velocidad del medidor de pico (rapido o lento), segun las opciones." },
            { ParamIDs::useTruePeak, "Deteccion True Peak sobremuestreada: detecta picos entre muestras que el pico por muestra puede perder." },
            { ParamIDs::loudnessUpdateBlocks, "Cada cuantos bloques de audio se recalcula el LUFS: menor = mas preciso y mas CPU." },
            { ParamIDs::loudnessTargetPreset, "Preset de entrega: EBU R128 (-23 LUFS, techo -1 dBTP), ATSC A/85 (-24, -2), Streaming (-14, -1) o Podcast (-16, -2). Al elegir un preset se ajustan el target y el techo true-peak de abajo. Personalizado deja los valores manuales." },
            { ParamIDs::loudnessTargetLufs, "Target de loudness integrado (LUFS) para entrega: el panel Meter y el informe QC calculan la ganancia necesaria y el true-peak predicho al normalizar." },
            { ParamIDs::loudnessTruePeakCeiling, "Techo true-peak (dBTP) del target elegido: el conteo de picos lo usa y el informe predice si al normalizar superarias el techo." },
            { ParamIDs::monitorHpEnabled, "High-pass de MONITOR (solo escucha): limpia graves/sonido sin tocar las mediciones ni el analisis. Acceso rapido: fila Mono/HP/LP del panel del grafo." },
            { ParamIDs::monitorHpFreq, "Frecuencia del high-pass de monitor (Hz). Los combos rapidos usan valores redondos (20 a 100 Hz)." },
            { ParamIDs::monitorLpEnabled, "Low-pass de MONITOR (solo escucha): recorta agudos al escuchar sin tocar las mediciones ni el analisis." },
            { ParamIDs::monitorLpFreq, "Frecuencia del low-pass de monitor (Hz/kHz). Los combos rapidos usan pasos de 8 a 20 kHz." },
            { ParamIDs::monitorBpEnabled, stUtf8 ("Band-pass de MONITOR (solo escucha): aisla la banda alrededor de su centro sin tocar mediciones ni analisis. Nodo BP arrastrable en el grafico y frecuencias escritas en el panel Filtros…") },
            { ParamIDs::monitorBpFreq, "Centro del band-pass de monitor (Hz/kHz)." },
            { ParamIDs::monitorHpQ, "Q del high-pass de monitor. 1.0 = Q REAL maximally plana (Butterworth, sin pico junto al corte); la interna del biquad es la mostrada x 0.7071. Valores mayores agregan resonancia en el corte. Fija por defecto: el nodo del grafico ya no la mueve." },
            { ParamIDs::monitorLpQ, "Q del low-pass de monitor. 1.0 = Q REAL maximally plana (Butterworth, sin pico); ver HP Q." },
            { ParamIDs::monitorBpQ, "Q del band-pass de monitor (ancho de banda alrededor del centro). 1.0 = banda ancha suave; valores altos = banda estrecha." },
            { ParamIDs::monitorSlope, "Pendiente de los filtros de monitor: 12 a 96 dB/oct en pasos de 12 (secciones en cascada; el BP usa el doble). A 96 dB/oct el BP son 16 secciones: curva muy cerrada." }, // v0.83, v0.84
            { ParamIDs::monitorPhase, "Fase de los filtros de escucha: minima (biquads, sin latencia) o lineal (FIR sinc con fase lineal; agrega ~511 muestras de retardo solo en la escucha filtrada, no en las mediciones). La magnitud dibujada es la misma." }, // v0.84
            { ParamIDs::vuTestMode, "Senal de prueba INTERNA solo para el panel VU/RMS (no sale por audio, no entra en LUFS ni en el analisis): tono 1 kHz a -18 dBFS RMS (debe leer 0 VU con la calibracion de fabrica), rafagas de 100 ms o tono de 50 Hz." },
            { ParamIDs::phaseScopeDisplayMode, "Modo de dibujo del phase scope (puntos o lineas), segun las opciones." },
            { ParamIDs::phaseScopeResolution, "Resolucion del phase scope: cuantos puntos dibuja por cuadro." },
            { ParamIDs::phaseScopePersistance, "Persistencia del phase scope: cuanto tiempo quedan visibles las trazas anteriores." },
            { ParamIDs::phaseScopeNormalization, "Normaliza la amplitud del phase scope para aprovechar todo el rombo de pantalla." },
            { ParamIDs::vuMeterVUCalibration, "Calibracion del 0 VU en dBFS RMS sinusoidal (por defecto, 0 VU equivale a -18 dBFS)." },
            { ParamIDs::vuMeterPPMCalibration, "Calibracion del PPM en dBFS de pico: que nivel de pico marca el cero de la escala." },
            { ParamIDs::vuMeterRmsWindowMs, "Ventana movil del RMS (ms): promedia los cuadrados de las ultimas N muestras por canal (L/R/M/S independientes, en la entrada). 300 ms por defecto." },
            { ParamIDs::vuMeterRmsSmoothingMs, "Suavizado de un polo sobre la potencia RMS instantanea (constante de tiempo, ms). 0 ms = apagado: la aguja sigue solo la ventana." },
            { ParamIDs::vuMeterRmsCalibration, "Referencia del RMS en dBFS RMS: ese nivel lee 0 en la escala del panel (por defecto -18 dBFS). La lectura es 20*log10(RMS) menos esta referencia." },
            { ParamIDs::vuMeterDetector, "Detector previo a la aguja VU (la captura de VUMT no lo especifica; ley aproximada identificada en cadena). Por defecto P-norm con p=4.7: media de |x|^p en ventana de 10 ms (en modo VUMT 2 medido: ventana rectangular de 5 ms, que es la que reproduce las rafagas de 20/100 ms). Es el unico de los cuatro que reproduce a la vez el seno de calibracion (0 VU), el ruido sostenido a -18 dBFS RMS (+2.1 VU, igual que VUMT en vu-test-2) y los maximos en transitorios de musica. RMS (p=2) lee 0 en ruido y bajo en transitorios; Rectificado (p=1) aun mas bajo; Pico lee +6 en ruido sostenido. Con cualquiera, el seno lee 0 VU." },
            { ParamIDs::vuMeterDetectorP, "Exponente p del detector P-norm (1..10): 1 = media absoluta, 2 = RMS, valores altos tienden al pico. Solo tiene efecto con VU detector = P-norm. Por defecto 4.7 (calibrado contra VUMT: con ruido sostenido a -18 dBFS RMS la aguja asienta en ~+2.0 VU y el retenido en ~+2.1 VU, como en vu-test-2). Ajustalo en cadena si queres igualar otra grabacion de referencia. Ojo: en modo medido, cambiar p mueve sobre todo la lectura con ruido (las rafagas de seno no cambian)." },
            { ParamIDs::vuMeterValueReleaseMs, "Caida del PICO que muestra el numero inferior derecho, en dBFS como VUMT: el pico sube al instante con la muestra, queda retenido 2 s sin bajar (clavado en -15.0 en las rafagas de 100 y 20 ms) y despues decae exponencialmente con esta constante (ms). En ruido marca la cresta. No afecta la aguja ni el retenido de la izquierda. Por defecto 2000 ms (v0.67). Valores muy altos hacen que tras parar el transporte el numero tarde mucho en caer a -inf." },
            { ParamIDs::vuMeterPeakReleaseMs, "Release de la envolvente cuando el detector VU esta en modo Pico (ms). Sin efecto con RMS o Rectificado. Por defecto 15 ms." },
            { ParamIDs::vuMeterLedPeakDb, "Umbral del LED Peak del panel VU (dBFS). SOLO visualizacion: no aplica ganancia, limitacion ni modificacion del audio. Por defecto -6.0 dBFS (captura Standard VU). El LED se enciende cuando el pico del canal mas caliente alcanza el umbral." },
            { ParamIDs::vuMeterLedClipDb, "Umbral del LED Clip del panel VU (dBFS). SOLO visualizacion: no modifica el audio. Por defecto 0.00 dBFS (captura Standard VU)." },
            { ParamIDs::vuMeterClipHoldS, "Tiempo que el LED Clip permanece encendido despues de superar su umbral (s). SOLO visualizacion. Por defecto 5.0 s (captura Standard VU)." },
            { ParamIDs::vuMeterClipHoldInf, "Con esta opcion activa, el LED Clip queda encendido hasta hacer clic sobre el propio LED (o apagarla), sin importar el tiempo de arriba. SOLO visualizacion. Por defecto apagado (captura: 5.0 s)." },
            { ParamIDs::vuMeterType, "Tipo de medidor (como Meter Settings de VUMT). VU = aguja VU con la balistica de abajo; DIN/BBC/EBU/Nordic = balistica PPM aproximada del estandar respectivo sobre la escala visible actual (la escala y los numerales no cambian entre tipos, y no se afirma equivalencia exacta con los estandares); RMS = RMS de ventana movil. Los chips VU/PPM/RMS del panel ajustan este mismo tipo. Por defecto VU (captura)." },
            { ParamIDs::vuMeterVuMode, "Modo de realizacion de la balistica VU (solo con balistica Resorte spec): VUMT 2 medido (default v0.62) = constantes fijas identificadas contra VUMT con las senales de vu-tests (seno, ruido sostenido y rafagas de 100/20 ms): detector P-norm de ventana rectangular de 5 ms + resorte asimetrico rapido + dos polos de salida; reproduce lo medido a ~0.2 dB (ruido retenido +2.2, rafagas -1.2 y -14.0). En este modo RISE/FALLBACK/OVERSHOOT no tienen efecto. VUMT 2 = resorte resuelto simulando la cascada detector+resorte para que RISE sea el primer 99 % y OVERSHOOT el pico de tension; VUMT 1 = resorte puro sin compensar el detector; Ideal = integrador de primer orden (sin overshoot). Aproximaciones: la formula interna exacta de VUMT no es publica." },
            { ParamIDs::vuMeterRiseMs, "RISE (ms): tiempo al primer 99 % de la aguja ante un escalon, con balistica Resorte spec o Ideal (sin efecto en modo VUMT 2 medido). Por defecto 300 ms (captura Standard VU)." },
            { ParamIDs::vuMeterFallbackMs, "FALLBACK (ms): tiempo de caida de la aguja al 1 % ante el fin del escalon, con balistica Resorte spec o Ideal (sin efecto en modo VUMT 2 medido). Por defecto 300 ms (captura)." },
            { ParamIDs::vuMeterOvershootPct, "OVERSHOOT (%): sobreoscilacion de tension del resorte spec sobre el valor final. 0 % = criticamente amortiguado (sin sobreoscilacion). Sin efecto en modo Ideal ni en VUMT 2 medido. Por defecto 1.0 % (captura)." },
            { ParamIDs::vuMeterHoldNeedleS, "HOLD NEEDLE (s): tiempo que la aguja hold naranja permanece retenida en el maximo antes de caer hacia el valor actual. Por defecto 5.0 s (captura Standard VU)." },
            { ParamIDs::vuMeterHoldNeedleInf, "Con esta opcion activa, la aguja hold naranja nunca cae: queda retenida hasta reiniciar el hold (clic en un chip de modo o en el boton Hold). Por defecto apagado (captura: 5.0 s)." },
            { ParamIDs::vuMeterDisplayHoldS, "METER VALUES - DISPLAY HOLD (s): tiempo que el valor digital retenido (numero inferior izquierdo) se mantiene antes de caer hacia el actual. Independiente del hold de aguja. Por defecto 5.0 s (captura)." },
            { ParamIDs::vuMeterDisplayHoldInf, "Con esta opcion activa, el valor digital retenido nunca cae: queda hasta reiniciar el hold (clic en un chip de modo o en el boton Hold). Por defecto apagado (captura: 5.0 s)." },
            { ParamIDs::spectrogramFFTSize, "Tamano de FFT del espectrograma: mayor = mejor resolucion en frecuencia y columnas mas anchas en tiempo." },
            { ParamIDs::spectrogramFFTOverlap, "Solapamiento de FFT del espectrograma: mas solapamiento = columnas mas finas en tiempo, a costa de mas CPU." },
            { ParamIDs::spectrogramFFTWindow, "Ventana matematica del FFT del espectrograma (resolucion contra fuga espectral)." },
            { ParamIDs::spectrogramChannelMode, "Canal del espectrograma (L, R o ambos), segun las opciones." },
            { ParamIDs::spectrogramHold, "Retencion o decaimiento de las columnas del espectrograma." }
        };

        for (const auto& entry : entries)
            if (id == entry.first)
                return entry.second;

        if (param == nullptr)
            return label + " (" + group + ")";

        if (auto* choice = dynamic_cast<const juce::AudioParameterChoice*> (param))
            return label + " (" + group + "): elige una opcion: " + choice->getAllValueStrings().joinIntoString (", ");

        if (dynamic_cast<const juce::AudioParameterBool*> (param) != nullptr)
            return label + " (" + group + "): activa o desactiva esta funcion.";

        if (auto* floatParam = dynamic_cast<const juce::AudioParameterFloat*> (param))
        {
            juce::String tip = label + " (" + group + "): ajusta el valor entre "
                             + juce::String (double (floatParam->range.start), 2) + " y "
                             + juce::String (double (floatParam->range.end), 2);

            if (const auto unit = param->getLabel(); unit.isNotEmpty())
                tip = tip + " " + unit;

            return tip;
        }

        return label + " (" + group + ")";
    }

    juce::String customHelpText (const juce::String& key)
    {
        using Entry = std::pair<juce::String, juce::String>;
        static const Entry entries[] =
        {
            { "deltaView", "Como se muestra la delta: Franja aparte (carril propio), Solo delta (solo la diferencia) o Barras por zona (Low/Mid/High)." },
            { "deltaRead", "Que se lee en la delta: Peaks (picos por banda) o LUFS (nivel por zona)." },
            { "deltaWindow", "Ventana de promediado de la lectura delta: instantanea, o 1, 3 o 10 segundos." },
            { "deltaCurve", "Dibuja la curva de diferencia entre mezcla y referencia (A menos B)." },
            { "deltaAvg", "La referencia mostrada es el promedio de las ranuras cargadas." },
            { "refNormLufs", "Nivelacion interna de A y B para comparar mezcla y referencia al mismo nivel dentro de la ventana del delta (ajuste Ventana delta): usa el loudness de banda ancha de esa misma ventana en ambos lados, no el LUFS integrado historico (que acumula desde momentos distintos en cada transporte y agregaba un corrimiento constante). Apagada: delta crudo, con la diferencia de nivel real entre canciones." }, // v0.84
            { "about", "Abre el cuadro Acerca de." },
            { "png", "Guarda una captura PNG del grafico actual." },
            { "csv", "Exporta los datos del grafico a un archivo CSV." },
            { "fingerprints", "Abre la tabla de fingerprints de las referencias." },
            { "state", "Abre el diagnostico con el estado de la medicion." },
            { "coach", "Coach de referencia: tono por zonas, loudness, dinamica, ancho, fase/mono y true-peak, con sugerencias accionables contra la referencia." },
            { "qcHtml", "Genera el informe QC/delivery en HTML (una pagina, listo para imprimir a PDF): LUFS/LRA/TP, timeline alineado peak/RMS/LUFS/VU y detectores DC/silencio/clicks." },
            { "qcPdf", "Genera el informe QC/delivery como PDF de dos paginas (resumen + timeline)." },
            { "abx", "Ensayo ABX ciego: iguala la referencia con la mezcla en loudness, pone X (=A o B) al azar y registra aciertos." },
            { "tonal", "Mapa tonal estilo Tonal Balance Control sobre el grafico: contornos p10-p90 de mezcla (ambar) y referencia (azul) de los ultimos 5 minutos." },
            { "tonalOnly", "Solo tonal: oculta las barras/curvas en vivo de la mezcla y la referencia (y el snapshot); sobre el grafico queda solo el mapa tonal p10-p90 contra la grilla. Al activarlo se enciende el mapa tonal." }, // v0.81
            { "lufsReset", "Reinicia la medicion LUFS completa (integrado, maximos, LRA, por canal, TP y detectores QC)." },
            { "resetBands", "Reinicia el estado de bandas del RTA (picos retenidos, RMS y promedios) y limpia las curvas en vivo." }, // v0.84
            { "menuText", "Tamano del texto de los menus (engranaje, presets y referencias): Normal (17), Grande (20), Muy grande (23) o Extra grande (26). Por defecto: Grande (20)." }, // v0.84
            { "accent", "Color de acento de la interfaz y del analizador: curva del espectro, subrayados de botones activos, Lissajous y fase. La aguja del VU y las barras LUFS no cambian. Por defecto: cian actual." }, // v0.84
            { "refColour", "Color de la curva y las barras de la referencia (B), y de su contorno en el mapa tonal. Por defecto: el del eje elegido (Logic/T-Racks)." }, // v0.84
            { "refOpacity", "Opacidad del grafico de la referencia (B) en el analizador: barras y curvas. Por defecto 100 % (el aspecto habitual, con el color por defecto del eje Logic/T-Racks); bajala para hacer el versus contra la mezcla A sin que la referencia tape, o subila a 120/140/160 % si la ves suave (los alfas de fabrica rondan 0,5-0,8). El color se elige en la fila anterior." }, // v0.84
            { "eqSuggest", "Muestra barras de EQ sugerida por octavas (31 Hz a 16 kHz) abajo del grafico: ganancia que igualaria el tono de la mezcla a la referencia, nivelada en banda ancha. Verde: subir esa zona; naranja: bajarla. Valores en dB, sin tilt. El promedio temporal, la zona muerta y la comparacion por zona ancha se ajustan en las filas siguientes." },
            { "eqAvg", "Promedio temporal de la EQ sugerida: En vivo sigue las bandas RTA al instante (recalcula cada 0,5 s); 15 s (por defecto) estabiliza los valores promediando la energia en esa ventana; 60-120 s sirve para leer la seccion completa de la cancion." },
            { "eqDead", "Zona muerta de la EQ sugerida: diferencias menores al umbral (en dB) se muestran en 0 y por encima se descuenta el umbral. Evita sugerencias por diferencias inaudibles o por energia repartida entre frecuencias vecinas." },
            { "eqWide", stUtf8 ("Comparacion por zona ancha: la energia de cada banda se compara en una ventana de ±1 octava solapada con las vecinas (por defecto). Si tu kick esta en 40 Hz y el de la referencia en 60 Hz, la zona tiene una fuerza similar y no se pide realzar 60 Hz. Apagado: comparacion clasica por octava (±1/2 octava).") },
            { "snapShow", "Superpone el snapshot de curvas capturado (mix en guiones claros, referencia en puntos celestes) sobre el analisis en vivo." },
            { "snapCapture", "Congela las curvas RTA actuales de mezcla y referencia como snapshot para comparar despues contra otra parte de la cancion." },
            { "eqCopy", "Copia al portapapeles la curva de EQ sugerida por octavas con sus valores en dB." }
        };

        for (const auto& entry : entries)
            if (key == entry.first)
                return entry.second;

        return {};
    }

    juce::String groupHelpText (const juce::String& group)
    {
        using Entry = std::pair<juce::String, juce::String>;
        static const Entry entries[] =
        {
            { "Analyzer", "Escala vertical del analizador (techo y piso en dB), color y opacidad de la grafica de referencia." },
            { "RTA", "Ajustes del banco de filtros RTA: resolucion por octava, ataque/release, retencion y rango de bandas." },
            { "Meters", "Medidores de nivel: pico, True Peak y DR." },
            { "Loudness", "Velocidad de actualizacion de la medicion LUFS." },
            { "Monitor", "Filtros HP/LP de escucha y mono de audio: solo afectan lo que ois, nunca las mediciones." },
            { "Phase", "Osciloscopio de fase XY (L contra R)." },
            { "VU", "Medidores analogicos VU/PPM y su calibracion en dBFS." },
            { "Spectrogram", "Vista de espectrograma: frecuencia contra tiempo." },
            { "Delta", "Vista y lectura de la diferencia entre mezcla y referencia." },
            { "General", "Acciones generales: acerca de, exportaciones, historial LUFS y diagnostico." }
        };

        for (const auto& entry : entries)
            if (group == entry.first)
                return entry.second;

        return group;
    }
}

//==============================================================================
MeteringSettingsPanel::MeteringSettingsPanel (juce::AudioProcessorValueTreeState& s)
    : apvts (s)
{
    build();
}

MeteringSettingsPanel::~MeteringSettingsPanel() = default;

void MeteringSettingsPanel::build()
{
    if (! groupNames.contains ("General")) groupNames.add ("General"); // v0.84: General primero, arriba de Analyzer

    for (const auto& d : kDefs)
        if (! groupNames.contains (d.group))
            groupNames.add (d.group);

    // Groups whose rows are owned by the editor (uiSettings / commands)
    // instead of the APVTS.
    for (const char* g : { "Delta", "General" })
        if (! groupNames.contains (g))
            groupNames.add (g);

    for (int g = 0; g < groupNames.size(); ++g)
    {
        auto* b = groupButtons.add (new juce::TextButton (groupNames[g]));

        b->setColour (juce::TextButton::buttonColourId, kRail);
        b->setColour (juce::TextButton::buttonOnColourId, kPanel);
        b->setColour (juce::TextButton::textColourOffId, kDim);
        b->setColour (juce::TextButton::textColourOnId,  kAccent);

        b->setClickingTogglesState (false);
        b->onClick = [this, g] { selectGroup (g); };
        b->setTooltip (groupHelpText (groupNames[g]));

        addAndMakeVisible (b);
    }

    for (const auto& d : kDefs)
    {
        auto* p = apvts.getParameter (d.id);
        if (p == nullptr)
            continue;

        auto* label = itemLabels.add (new juce::Label ({}, d.label));
        const juce::String tip = paramHelpText (p, d.id, d.group, d.label);
        label->setTooltip (tip);
        label->setColour (juce::Label::textColourId, kDim);
        label->setFont (juce::Font (juce::FontOptions (12.0f)));
        label->setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (label);

        if (auto* ch = dynamic_cast<juce::AudioParameterChoice*> (p))
        {
            auto* box = new WheelComboBox();
            box->addItemList (ch->getAllValueStrings(), 1);
            box->setColour (juce::ComboBox::backgroundColourId, kPanel);
            box->setColour (juce::ComboBox::outlineColourId,    kGrid);
            box->setColour (juce::ComboBox::textColourId,       kText);
            box->setColour (juce::ComboBox::arrowColourId,      kAccent);

            addAndMakeVisible (box);
            box->setTooltip (tip);
            itemControls.add (box);
            comboAtt.add (new juce::AudioProcessorValueTreeState::ComboBoxAttachment (
                              apvts, d.id, *box));
        }
        else if (dynamic_cast<juce::AudioParameterBool*> (p) != nullptr)
        {
            auto* t = new juce::ToggleButton ("On");
            t->setColour (juce::ToggleButton::textColourId, kText);
            t->setColour (juce::ToggleButton::tickColourId, kAccent);

            addAndMakeVisible (t);
            t->setTooltip (tip);
            itemControls.add (t);
            buttonAtt.add (new juce::AudioProcessorValueTreeState::ButtonAttachment (
                               apvts, d.id, *t));

            // Show the state in the text too: a bare tick on a dark panel reads
            // as "on" even when it is off.
            t->setButtonText (t->getToggleState() ? "On" : "Off");
            t->onClick = [t] { t->setButtonText (t->getToggleState() ? "On" : "Off"); };
        }
        else
        {
            auto* sl = new juce::Slider (juce::Slider::LinearHorizontal,
                                         juce::Slider::TextBoxRight);
            sl->setColour (juce::Slider::trackColourId,      kAccent.withAlpha (0.6f));
            sl->setColour (juce::Slider::backgroundColourId, kGrid);
            sl->setColour (juce::Slider::thumbColourId,      kAccent);
            sl->setColour (juce::Slider::textBoxTextColourId, kText);
            sl->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            sl->setTextBoxStyle (juce::Slider::TextBoxRight, false, 84, 20);

            if (auto* f = dynamic_cast<juce::AudioParameterFloat*> (p))
                sl->setRange (f->range.start, f->range.end, f->range.interval);

            const juce::String pid { d.id };

            addAndMakeVisible (sl);
            sl->setTooltip (tip);
            itemControls.add (sl);
            sliderAtt.add (new juce::AudioProcessorValueTreeState::SliderAttachment (
                               apvts, d.id, *sl));

            // Must come after the attachment: it installs its own text functions.
            sl->textFromValueFunction = [pid] (double v) { return formatValue (pid, v); };
            sl->valueFromTextFunction = [] (const juce::String& t) { return parseValue (t); };
            sl->updateText();
        }

        itemGroup.push_back (groupNames.indexOf (d.group));
    }

    // ---- Custom rows: Delta view + General actions (editor-owned) --------
    auto addCustomLabel = [this] (const juce::String& text, int g)
    {
        auto* l = itemLabels.add (new juce::Label ({}, text));
        l->setColour (juce::Label::textColourId, kDim);
        l->setFont (juce::Font (juce::FontOptions (12.0f)));
        l->setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (l);
        itemGroup.push_back (g);
        return l;
    };

    auto addToggleRow = [this, &addCustomLabel] (const juce::String& text,
                                                const juce::String& key, int g)
    {
        auto* l = addCustomLabel (text, g);
        l->setTooltip (customHelpText (key));
        auto* t = new juce::ToggleButton ("Off");
        t->setColour (juce::ToggleButton::textColourId, kText);
        t->setColour (juce::ToggleButton::tickColourId, kAccent);
        addAndMakeVisible (t);
        t->setTooltip (customHelpText (key));
        itemControls.add (t);
        customToggles.emplace_back (key, t);
        t->onClick = [this, key, t]
        {
            t->setButtonText (t->getToggleState() ? "On" : "Off");
            if (onCustomToggle)
                onCustomToggle (key, t->getToggleState());
        };
    };

    auto addComboRow = [this, &addCustomLabel] (const juce::String& text,
                                                const juce::String& key,
                                                const juce::StringArray& items, int g)
    {
        auto* l = addCustomLabel (text, g);
        l->setTooltip (customHelpText (key));
        auto* box = new WheelComboBox();
        box->addItemList (items, 1);
        box->setColour (juce::ComboBox::backgroundColourId, kPanel);
        box->setColour (juce::ComboBox::outlineColourId,    kGrid);
        box->setColour (juce::ComboBox::textColourId,       kText);
        box->setColour (juce::ComboBox::arrowColourId,      kAccent);
        addAndMakeVisible (box);
        box->setTooltip (customHelpText (key));
        itemControls.add (box);
        customCombos.emplace_back (key, box);
        box->onChange = [this, key, box]
        {
            if (onCustomCombo != nullptr)
                onCustomCombo (key, box->getSelectedId() - 1);
        };
    };

    auto addActionRow = [this, &addCustomLabel] (const juce::String& text,
                                                const juce::String& key, int g)
    {
        auto* l = addCustomLabel (text, g);
        l->setTooltip (customHelpText (key));
        auto* b = new juce::TextButton (juce::String());
        b->setColour (juce::TextButton::buttonColourId, kRail);
        b->setColour (juce::TextButton::textColourOffId, kText);
        addAndMakeVisible (b);
        b->setTooltip (customHelpText (key));
        itemControls.add (b);
        b->onClick = [this, key] { if (onCustomAction) onCustomAction (key); };
    };

    {
        const int gDelta = groupNames.indexOf ("Delta");
        const int gGen   = groupNames.indexOf ("General");
        const int gAnalyzer = groupNames.indexOf ("Analyzer"); // v0.84

        addComboRow ("Color de la referencia", "refColour", { "Por defecto", "Naranja", "Cian", "Verde", "Magenta", "Amarillo", "Blanco" }, gAnalyzer); // v0.84
        addComboRow ("Opacidad de la referencia", "refOpacity", { "160 %", "140 %", "120 %", "100 %", "90 %", "80 %", "70 %", "60 %", "50 %", "40 %", "30 %", "20 %", "10 %" }, gAnalyzer); // v0.84 (defecto 100 %, maximo 160 %)
        addComboRow ("Vista Delta", "deltaView",
                     { "Franja aparte", "Solo delta", "Barras por zona" }, gDelta);
        addComboRow ("Lectura delta", "deltaRead",
                     { "Peaks", "LUFS" }, gDelta);
        addComboRow ("Ventana delta", "deltaWindow",
                     { stUtf8 ("Instant\u00e1neo"), "Corto (1 s)", "Medio (3 s)", "Largo (10 s)" }, gDelta);

        addToggleRow ("Curva Delta (A-B)", "deltaCurve", gDelta);
        addToggleRow ("Promedio de slots", "deltaAvg",   gDelta);
        addToggleRow ("Nivelar A/B por ventana (interno)", "refNormLufs", gDelta); // v0.84: antes "a -14 LUFS (integrado)"

        addComboRow ("Tamano del texto de menus", "menuText", { "Normal (17)", "Grande (20)", "Muy grande (23)", "Extra grande (26)" }, gGen); // v0.84: engranaje/presets/referencias (defecto Grande)
        addActionRow ("Acerca de",             "about",        gGen);
        addActionRow ("Exportar PNG",          "png",          gGen);
        addActionRow ("Exportar CSV",          "csv",          gGen);
        addActionRow ("Tabla de fingerprints", "fingerprints", gGen);
        addActionRow (stUtf8 ("Estado de medici\u00f3n"), "state", gGen);
        addActionRow ("Coach de referencia", "coach", gGen);
        addActionRow ("Informe QC (HTML)...", "qcHtml", gGen);
        addActionRow ("Informe QC (PDF)...", "qcPdf", gGen);
        addActionRow ("ABX ciego (nuevo ensayo)", "abx", gGen);
        addActionRow (stUtf8 ("Reiniciar medici\u00f3n LUFS"), "lufsReset", gGen);
        addActionRow ("Reiniciar estado de bandas", "resetBands", gGen); // v0.84
        addComboRow ("Color del acento", "accent", { "Cian actual (default)", "Cian neon", "Blanco neon", "Rojo intenso neon", "Violeta neon", "Ambar neon" }, gGen); // v0.84: mismo ajuste que el menu del engranaje
        addToggleRow ("Mapa tonal (Tonal Balance)", "tonal", gGen);
        addToggleRow ("Solo tonal (solo el mapa tonal)", "tonalOnly", gGen); // v0.81
        addToggleRow ("EQ sugerida por octavas", "eqSuggest", gGen); // v0.79
        addComboRow ("EQ sug.: promedio temporal", "eqAvg", { "En vivo", "5 s", "15 s", "30 s", "60 s", "120 s" }, gGen); // v0.81
        addComboRow ("EQ sug.: zona muerta", "eqDead", { "0 dB", "1 dB", "2 dB", "3 dB" }, gGen); // v0.81
        addToggleRow (stUtf8 ("EQ sug.: comparar por zona ancha (±1 oct)"), "eqWide", gGen); // v0.81 (fix mojibake)
        addToggleRow ("Mostrar snapshot de curvas", "snapShow", gGen); // v0.79
        addActionRow ("Capturar snapshot de curvas", "snapCapture", gGen); // v0.79
        addActionRow ("Copiar curva EQ sugerida", "eqCopy", gGen); // v0.79
    }

    if (! groupNames.isEmpty())
        selectGroup (0);

    panelToolTips.toFront (false);
}

void MeteringSettingsPanel::selectGroup (int index)
{
    current = juce::jlimit (0, juce::jmax (0, groupNames.size() - 1), index);

    for (int i = 0; i < groupButtons.size(); ++i)
        groupButtons[i]->setToggleState (i == current, juce::dontSendNotification);

    for (int i = 0; i < itemControls.size(); ++i)
    {
        const bool on = itemGroup[(size_t) i] == current;
        itemControls[i]->setVisible (on);
        itemLabels[i]->setVisible (on);
    }

    resized();
    repaint();
}

void MeteringSettingsPanel::refreshCustom()
{
    for (auto& entry : customToggles)
    {
        const bool on = customToggleState != nullptr && customToggleState (entry.first);
        entry.second->setToggleState (on, juce::dontSendNotification);
        entry.second->setButtonText (on ? "On" : "Off");
    }

    if (customComboState != nullptr)
        for (auto& entry : customCombos)
            if (entry.second != nullptr)
                entry.second->setSelectedId (juce::jmax (1, customComboState (entry.first) + 1),
                                             juce::dontSendNotification);
}

//==============================================================================
void MeteringSettingsPanel::paint (juce::Graphics& g)
{
    g.fillAll (kPanel);

    // Rail background
    auto rail = getLocalBounds().removeFromLeft (kRailW);
    g.setColour (kRail);
    g.fillRect (rail);

    g.setColour (kGrid);
    g.drawVerticalLine (rail.getRight() - 1, 0.0f, (float) getHeight());

    g.setColour (kText);
    g.setFont (juce::Font (juce::FontOptions (13.0f)).boldened());
    g.drawText ("Settings", rail.reduced (12, 8).removeFromTop (18),
                juce::Justification::centredLeft);
}

void MeteringSettingsPanel::resized()
{
    auto r = getLocalBounds();
    auto rail = r.removeFromLeft (kRailW);

    rail.removeFromTop (34);

    for (auto* b : groupButtons)
        b->setBounds (rail.removeFromTop (28).reduced (7, 2));

    auto body = r.reduced (10, 8);

    // Count the rows of the current group so the height adapts to the panel.
    int rows = 0;
    for (int i = 0; i < itemControls.size(); ++i)
        if (itemGroup[(size_t) i] == current)
            ++rows;

    const int gap    = 4;
    const int labelW = 90;
    // v0.84 (auditoria): con 20-21 filas (VU/General) el piso de 18 px
    // desbordaba la ventana a alturas chicas y las ultimas filas quedaban
    // invisibles. Ahora las filas se comprimen hasta 10 px en vez de salirse.
    const int rowH   = juce::jlimit (10, 30,
                                     (body.getHeight() - gap * juce::jmax (0, rows - 1))
                                     / juce::jmax (1, rows));

    int row = 0;

    for (int i = 0; i < itemControls.size(); ++i)
    {
        auto* c = itemControls[i];
        auto* l = itemLabels[i];

        if (itemGroup[(size_t) i] != current)
        {
            c->setVisible (false);
            l->setVisible (false);
            continue;
        }

        c->setVisible (true);
        l->setVisible (true);

        const int y = body.getY() + row * (rowH + gap);

        l->setBounds (body.getX(), y, labelW, rowH);
        c->setBounds (body.getX() + labelW, y,
                      juce::jmax (80, body.getWidth() - labelW), rowH);

        ++row;
    }
}
