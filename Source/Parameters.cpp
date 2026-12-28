#include "Parameters.h"

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    // Helper lambdas
    auto choice = [] (const char* id, const char* name, juce::StringArray choices, int def = 0)
    {
        return std::make_unique<juce::AudioParameterChoice> (id, name, choices, def);
    };
    auto choiceSync = [] (const char* id, juce::StringArray choices, int def = 0)
    {
        return std::make_unique<juce::AudioParameterChoice> (id, id, choices, def);
    };
    auto boolean = [] (const char* id, const char* name, bool def = false)
    {
        return std::make_unique<juce::AudioParameterBool> (id, name, def);
    };
    auto booleanSync = [] (const char* id, bool def = false)
    {
        return std::make_unique<juce::AudioParameterBool> (id, id, def);
    };
    auto floatParam = [] (const char* id, const char* name, float min, float max, float def, float interval = 0.01f)
    {
        return std::make_unique<juce::AudioParameterFloat> (id, name, juce::NormalisableRange<float> (min, max, interval), def);
    };
    auto floatSync = [] (const char* id, float min, float max, float def, float interval = 0.01f)
    {
        return std::make_unique<juce::AudioParameterFloat> (id, id, juce::NormalisableRange<float> (min, max, interval), def);
    };

    // ---- Global ----------------------------------------------------------
    // MATCH MeteringClone EXACTLY
    params.push_back (booleanSync (ParamIDs::metersEnabled,        false));
    params.push_back (booleanSync (ParamIDs::useTruePeak,          false));
    params.push_back (choiceSync  (ParamIDs::peakMeterScale,       { "0.5x", "0.75x", "1.0x", "1.5x", "2.0x" }, 2));
    params.push_back (booleanSync (ParamIDs::drMeterIsMono,        false));
    params.push_back (choiceSync  (ParamIDs::monitoringMode,       { "Input", "Output" }, 1));
    params.push_back (choiceSync  (ParamIDs::standardReference,    { "EBU R128", "ATSC A/85", "OP-59", "Apple Music", "Other" }, 0));
    params.push_back (booleanSync (ParamIDs::targetEnabled,        true));
    params.push_back (floatSync   (ParamIDs::loudnessTarget,       -40.0f, 0.0f, -23.0f, 0.1f));
    params.push_back (choiceSync  (ParamIDs::loudnessUpdateBlocks, { "1 bloque (10 ms)", "2 bloques (21 ms)", "4 bloques (43 ms)", "8 bloques (85 ms)", "16 bloques (171 ms)", "32 bloques (310 ms)" }, 3));

    // ---- Spectrum Analyzer (shared FFT engine) ---------------------------
    // MATCH MeteringClone EXACTLY: same defaults, same order, same parameter IDs
    params.push_back (booleanSync (ParamIDs::analyzerEnabled,      true));
    params.push_back (floatSync   (ParamIDs::analyzerFreqLow,      20.0f, 20000.0f, 20.0f, 1000.0f));
    params.push_back (floatSync   (ParamIDs::analyzerFreqHigh,     20.0f, 20000.0f, 20000.0f, 1000.0f));
    params.push_back (floatSync   (ParamIDs::analyzerMagLow,       -130.0f, 5.0f, -50.0f, 0.1f));
    params.push_back (floatSync   (ParamIDs::analyzerMagHigh,      -130.0f, 10.0f,  0.0f, 0.1f));
    params.push_back (choiceSync  (ParamIDs::analyzerFFTSize,      { "2048", "4096", "8192", "16384", "32768" }, 1));
    params.push_back (choiceSync  (ParamIDs::analyzerFFTOverlap,   { "2x", "4x", "8x", "16x" }, 1));
    params.push_back (choiceSync  (ParamIDs::analyzerFFTWindow,    { "Hann", "Hamming", "Blackman-Harris", "Flat Top", "No window" }, 0));
    params.push_back (choiceSync  (ParamIDs::analyzerChannelMode,  { "L+R", "L", "R" }, 0));
    params.push_back (choiceSync  (ParamIDs::analyzerTimeMode,     { "Slow", "Medium", "Fast" }, 1));  // MeteringClone order
    params.push_back (booleanSync (ParamIDs::analyzerStorePeak,    false));
    params.push_back (choiceSync  (ParamIDs::analyzerHold,         { "250 ms", "500 ms", "1000 ms", "Infinite" }, 1));
    params.push_back (floatSync   (ParamIDs::analyzerAveraging,    0.0f, 1000.0f, 0.0f, 1.0f));
    params.push_back (floatSync   (ParamIDs::analyzerRelease,      0.0f, 2000.0f, 1000.0f, 1.0f));
    params.push_back (choiceSync  (ParamIDs::analyzerNumBars,      { "1/3", "1/6", "1/12" }, 1));
    params.push_back (choiceSync  (ParamIDs::analyzerTilt,         { "No tilt", "+3 dB/oct", "+4.5 dB/oct", "+6 dB/oct", "+9 dB/oct" }, 0));
    params.push_back (booleanSync (ParamIDs::analyzerShowCurve,    false));

    // ---- Analyzer Display Mode (Logic vs T-Racks aesthetics) ------------
    params.push_back (choiceSync  (ParamIDs::analyzerDisplayMode,  { "Logic", "T-Racks" }, 0));

    // ---- Spectrogram -----------------------------------------------------
    // MATCH MeteringClone EXACTLY
    params.push_back (booleanSync (ParamIDs::spectrogramEnabled,   false));
    params.push_back (floatSync   (ParamIDs::spectrogramFreqLow,   20.0f, 20000.0f, 20.0f, 1000.0f));
    params.push_back (floatSync   (ParamIDs::spectrogramFreqHigh,  20.0f, 20000.0f, 20000.0f, 1000.0f));
    params.push_back (floatSync   (ParamIDs::spectrogramMagLow,    -130.0f, 5.0f, -50.0f, 0.1f));
    params.push_back (floatSync   (ParamIDs::spectrogramMagHigh,   -130.0f, 5.0f,   0.0f, 0.1f));
    params.push_back (choiceSync  (ParamIDs::spectrogramFFTSize,   { "2048", "4096", "8192", "16384", "32768" }, 2));  // igual a T-RackS: 8192
    params.push_back (choiceSync  (ParamIDs::spectrogramFFTOverlap,{ "2x", "4x", "8x", "16x" }, 1));  // igual a T-RackS: 4x
    params.push_back (choiceSync  (ParamIDs::spectrogramFFTWindow, { "Hann", "Hamming", "Blackman-Harris", "Flat Top", "No window" }, 2));  // igual a T-RackS: Blackman-Harris
    params.push_back (choiceSync  (ParamIDs::spectrogramChannelMode,{ "L+R", "L", "R" }, 0));
    params.push_back (choiceSync  (ParamIDs::spectrogramHold,      { "Off", "1s", "2s", "3s", "10s", "Infinite" }, 0));  // v0.43: default Off (antes 1s => hold activo y espectrograma vacio)

    // ---- RTA -------------------------------------------------------------
    // MATCH MeteringClone EXACTLY
    params.push_back (booleanSync (ParamIDs::rtaEnabled,           true));
    params.push_back (choiceSync  (ParamIDs::rtaFiltersPerOct,     { "1/3", "1/6", "1/12" }, 1));
    params.push_back (floatSync   (ParamIDs::rtaFreqLow,           20.0f, 20000.0f, 20.0f, 1000.0f));
    params.push_back (floatSync   (ParamIDs::rtaFreqHigh,          20.0f, 20000.0f, 20000.0f, 1000.0f));
    params.push_back (floatSync   (ParamIDs::rtaMagLow,            -130.0f, 5.0f, -50.0f, 0.1f));
    params.push_back (floatSync   (ParamIDs::rtaMagHigh,           -130.0f, 5.0f,   0.0f, 0.1f));
    params.push_back (choiceSync  (ParamIDs::rtaChannelMode,       { "L+R", "L", "R" }, 0));
    params.push_back (floatSync   (ParamIDs::rtaAttackTime,        0.0f,  1000.0f, 0.0f, 1.0f));
    params.push_back (floatSync   (ParamIDs::rtaReleaseTime,       1.0f,  2000.0f, 1000.0f, 1.0f));
    params.push_back (floatSync   (ParamIDs::rtaPeakHoldTime,      0.0f,  10000.0f, 0.0f, 1.0f));
    params.push_back (choiceSync  (ParamIDs::rtaHold,              { "Off", "1s", "2s", "3s", "10s", "Infinite" }, 1));
    params.push_back (choiceSync  (ParamIDs::rtaTilt,              { "No tilt", "+3 dB/oct", "+4.5 dB/oct", "+6 dB/oct", "+9 dB/oct" }, 0));
    params.push_back (floatSync   (ParamIDs::rtaOverlapCoeff,      0.5f,  4.0f, 1.0f, 0.01f));

    // ---- LUFS ------------------------------------------------------------
    // MATCH MeteringClone EXACTLY
    params.push_back (choiceSync  (ParamIDs::lufsMeterMode,        { "Momentary", "Short Term", "Integrated", "Max Momentary", "Max Short Term" }, 2));
    params.push_back (choiceSync  (ParamIDs::lufsLabelMode,        { "LUFS", "LU" }, 0));
    params.push_back (booleanSync (ParamIDs::lufsReset,            false));

    // ---- Phase Scope -----------------------------------------------------
    // MATCH MeteringClone EXACTLY
    params.push_back (booleanSync (ParamIDs::phaseScopeEnabled,    false));
    params.push_back (choiceSync  (ParamIDs::phaseScopeDisplayMode,{ "Lissajous", "Polar", "XY" }, 0));
    params.push_back (choiceSync  (ParamIDs::phaseScopeResolution, { "Very low", "Medium", "Very high" }, 1));
    params.push_back (choiceSync  (ParamIDs::phaseScopePersistance, { "None", "Short", "Medium", "Long", "Persistant" }, 2));
    params.push_back (booleanSync (ParamIDs::phaseScopeNormalization, true));

    // ---- VU / PPM --------------------------------------------------------
    // MATCH MeteringClone EXACTLY
    params.push_back (booleanSync (ParamIDs::vuMetersEnabled,      false));
    params.push_back (floatSync   (ParamIDs::vuMeterVUCalibration,  -30.0f, 0.0f, -18.0f, 0.1f));
    params.push_back (floatSync   (ParamIDs::vuMeterPPMCalibration, -30.0f, 0.0f, -18.0f, 0.1f));
    // v0.45: RMS movil. Defaults propios: ventana 300 ms, suavizado apagado (0 ms),
    // referencia -18 dBFS (0 en la escala cuando el RMS vale -18 dBFS RMS).
    params.push_back (floatSync   (ParamIDs::vuMeterRmsWindowMs,    10.0f, 1000.0f, 300.0f, 1.0f));
    params.push_back (floatSync   (ParamIDs::vuMeterRmsSmoothingMs, 0.0f, 500.0f, 0.0f, 1.0f));
    params.push_back (floatSync   (ParamIDs::vuMeterRmsCalibration, -30.0f, 0.0f, -18.0f, 0.1f));
    // v0.59: el detector por defecto pasa a Pico (envolvente, release 15 ms):
    // la captura de VUMT no especifica el detector y en cadena el RMS
    // perdia los maximos en transitorios (0.2-2.2 dB segun el pasaje). La
    // balistica de fabrica sigue siendo el resorte spec 300/300/1 %
    // (VU-mode VUMT 2, mas abajo). Se eliminaron los parametros Mode y
    // VU ballistics por redundantes con Meter Type / VU mode.
    params.push_back (choiceSync  (ParamIDs::vuMeterDetector,      { "RMS (potencia)", "Rectificado", "Pico (envolvente)", "P-norm" }, 3));
    params.push_back (floatSync   (ParamIDs::vuMeterPeakReleaseMs,  5.0f, 500.0f, 15.0f, 1.0f));
    params.push_back (floatSync   (ParamIDs::vuMeterDetectorP,       1.0f,   10.0f,  4.5f, 0.1f)); // v0.60 (default 4.5 v0.65: ajuste conjunto del modo medido)
    params.push_back (floatSync   (ParamIDs::vuMeterValueReleaseMs,  0.0f,   60000.0f, 2000.0f,  25.0f)); // v0.63; v0.67: caida del pico dBFS tras la retencion de 2 s, default 2000 ms
    // v0.57: umbrales LED de visualizacion (defaults = captura Standard VU).
    params.push_back (floatSync   (ParamIDs::vuMeterLedPeakDb,      -60.0f, 0.0f, -6.0f, 0.1f));
    params.push_back (floatSync   (ParamIDs::vuMeterLedClipDb,      -60.0f, 0.0f,  0.0f, 0.1f));
    params.push_back (floatSync   (ParamIDs::vuMeterClipHoldS,        0.0f, 30.0f, 5.0f, 0.1f));
    // v0.58: Meter Settings completo. Defaults = captura Standard VU
    // (VU / VUMT 2 / 300 ms / 300 ms / 1.0 % / holds 5.0 s sin inf).
    params.push_back (choiceSync  (ParamIDs::vuMeterType,           { "VU", "DIN", "BBC", "EBU", "Nordic", "RMS" }, 0));
    params.push_back (choiceSync  (ParamIDs::vuMeterVuMode,         { "VUMT 2", "VUMT 1", "Ideal", "VUMT 2 medido" }, 3)); // v0.62: default medido (identificado con vu-tests)
    params.push_back (floatSync   (ParamIDs::vuMeterRiseMs,           50.0f, 2000.0f, 300.0f, 1.0f));
    params.push_back (floatSync   (ParamIDs::vuMeterFallbackMs,       50.0f, 2000.0f, 300.0f, 1.0f));
    params.push_back (floatSync   (ParamIDs::vuMeterOvershootPct,      0.0f,   20.0f,   1.0f, 0.1f));
    params.push_back (floatSync   (ParamIDs::vuMeterHoldNeedleS,       0.0f,   30.0f,   5.0f, 0.1f));
    params.push_back (booleanSync (ParamIDs::vuMeterHoldNeedleInf,    false));
    params.push_back (floatSync   (ParamIDs::vuMeterDisplayHoldS,      0.0f,   30.0f,   5.0f, 0.1f));
    params.push_back (booleanSync (ParamIDs::vuMeterDisplayHoldInf,   false));
    params.push_back (booleanSync (ParamIDs::vuMeterClipHoldInf,      false));

    // ---- Reference Track -------------------------------------------------
    params.push_back (booleanSync (ParamIDs::referenceEnabled,     false));
    params.push_back (booleanSync (ParamIDs::referenceAudition,    false));
    params.push_back (floatSync   (ParamIDs::referenceGain,        -24.0f, 24.0f, 0.0f, 0.1f));

    // ---- Signal Meter ----------------------------------------------------
    params.push_back (booleanSync (ParamIDs::meterShowTruePeak,    false));
    params.push_back (booleanSync (ParamIDs::meterShowRms,         false));
    params.push_back (booleanSync (ParamIDs::meterShowLufsShort,   true));

    return { params.begin(), params.end() };
}
