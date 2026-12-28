#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace ParamIDs
{
    // ---- global / editor -------------------------------------------------
    inline constexpr const char* metersEnabled        = "metersEnabled";
    inline constexpr const char* useTruePeak          = "useTruePeak";
    inline constexpr const char* peakMeterScale       = "peakMeterScale";
    inline constexpr const char* drMeterIsMono        = "drMeterIsMono";
    inline constexpr const char* monitoringMode       = "monitoringMode";
    inline constexpr const char* standardReference    = "standardReference";
    inline constexpr const char* targetEnabled        = "targetEnabled";
    inline constexpr const char* loudnessTarget       = "loudnessTarget";
    inline constexpr const char* loudnessUpdateBlocks = "loudnessUpdateBlocks";

    // ---- spectrum analyzer (shared FFT engine) ---------------------------
    inline constexpr const char* analyzerEnabled      = "analyzerEnabled";
    inline constexpr const char* analyzerFreqLow      = "analyzerFreqLow";
    inline constexpr const char* analyzerFreqHigh     = "analyzerFreqHigh";
    inline constexpr const char* analyzerMagLow       = "analyzerMagLow";
    inline constexpr const char* analyzerMagHigh      = "analyzerMagHigh";
    inline constexpr const char* analyzerFFTSize      = "analyzerFFTSize";
    inline constexpr const char* analyzerFFTOverlap   = "analyzerFFTOverlap";
    inline constexpr const char* analyzerFFTWindow    = "analyzerFFTWindow";
    inline constexpr const char* analyzerChannelMode  = "analyzerChannelMode";
    inline constexpr const char* analyzerTimeMode     = "analyzerTimeMode";
    inline constexpr const char* analyzerStorePeak    = "analyzerStorePeak";
    inline constexpr const char* analyzerHold         = "analyzerHold";
    inline constexpr const char* analyzerAveraging    = "analyzerAveraging";
    inline constexpr const char* analyzerRelease      = "analyzerRelease";
    inline constexpr const char* analyzerNumBars      = "analyzerNumBars";
    inline constexpr const char* analyzerTilt         = "analyzerTilt";
    inline constexpr const char* analyzerShowCurve    = "analyzerShowCurve";

    // ---- analyzer display mode (Logic vs T-Racks aesthetics) ------------
    inline constexpr const char* analyzerDisplayMode  = "analyzerDisplayMode"; // 0=Logic, 1=T-Racks

    // ---- spectrogram -----------------------------------------------------
    inline constexpr const char* spectrogramEnabled    = "spectrogramEnabled";
    inline constexpr const char* spectrogramFreqLow    = "spectrogramFreqLow";
    inline constexpr const char* spectrogramFreqHigh   = "spectrogramFreqHigh";
    inline constexpr const char* spectrogramMagLow     = "spectrogramMagLow";
    inline constexpr const char* spectrogramMagHigh    = "spectrogramMagHigh";
    inline constexpr const char* spectrogramFFTSize    = "spectrogramFFTSize";
    inline constexpr const char* spectrogramFFTOverlap = "spectrogramFFTOverlap";
    inline constexpr const char* spectrogramFFTWindow  = "spectrogramFFTWindow";
    inline constexpr const char* spectrogramChannelMode= "spectrogramChannelMode";
    inline constexpr const char* spectrogramHold       = "spectrogramHold";

    // ---- RTA -------------------------------------------------------------
    inline constexpr const char* rtaEnabled        = "rtaEnabled";
    inline constexpr const char* rtaFiltersPerOct  = "rtaFiltersPerOct";
    inline constexpr const char* rtaFreqLow        = "rtaFreqLow";
    inline constexpr const char* rtaFreqHigh       = "rtaFreqHigh";
    inline constexpr const char* rtaMagLow         = "rtaMagLow";
    inline constexpr const char* rtaMagHigh        = "rtaMagHigh";
    inline constexpr const char* rtaChannelMode    = "rtaChannelMode";
    inline constexpr const char* rtaAttackTime     = "rtaAttackTime";
    inline constexpr const char* rtaReleaseTime    = "rtaReleaseTime";
    inline constexpr const char* rtaPeakHoldTime   = "rtaPeakHoldTime";
    inline constexpr const char* rtaHold           = "rtaHold";
    inline constexpr const char* rtaTilt           = "rtaTilt";
    inline constexpr const char* rtaOverlapCoeff   = "rtaOverlapCoeff";

    // ---- LUFS ------------------------------------------------------------
    inline constexpr const char* lufsMeterMode  = "lufsMeterMode";
    inline constexpr const char* lufsLabelMode  = "lufsLabelMode";
    inline constexpr const char* lufsReset      = "lufsReset";

    // ---- phase scope -----------------------------------------------------
    inline constexpr const char* phaseScopeEnabled      = "phaseScopeEnabled";
    inline constexpr const char* phaseScopeDisplayMode  = "phaseScopeDisplayMode";
    inline constexpr const char* phaseScopeResolution   = "phaseScopeResolution";
    inline constexpr const char* phaseScopePersistance  = "phaseScopePersistance";
    inline constexpr const char* phaseScopeNormalization= "phaseScopeNormalization";

    // ---- VU / PPM --------------------------------------------------------
    inline constexpr const char* vuMetersEnabled       = "vuMetersEnabled";
    inline constexpr const char* vuMeterVUCalibration  = "vuMeterVUCalibration";
    inline constexpr const char* vuMeterPPMCalibration = "vuMeterPPMCalibration";
    // v0.45: modo RMS de ventana movil del panel VU (ventana, suavizado y referencia).
    inline constexpr const char* vuMeterRmsWindowMs    = "vuMeterRmsWindowMs";
    inline constexpr const char* vuMeterRmsSmoothingMs = "vuMeterRmsSmoothingMs";
    inline constexpr const char* vuMeterRmsCalibration = "vuMeterRmsCalibration";
    // v0.56: opciones de detector/balistica VU para ensayo en cadena contra
    // la referencia (defaults de fabrica = Standard VU de VUMT: detector RMS,
    // resorte spec 300 ms / 1 %). Ver VuPpm.h.
    inline constexpr const char* vuMeterDetector       = "vuMeterDetector";
    inline constexpr const char* vuMeterPeakReleaseMs  = "vuMeterPeakReleaseMs";
    inline constexpr const char* vuMeterDetectorP      = "vuMeterDetectorP"; // v0.60 exponente P-norm
    inline constexpr const char* vuMeterValueReleaseMs = "vuMeterValueReleaseMs"; // v0.63 release del valor VU actual
    // v0.57: umbrales LED Peak/Clip del panel VU — SOLO visualizacion (sin
    // ganancia, limitacion ni modificacion del audio). Defaults de la
    // captura Standard VU: Peak -6.0 dBFS, Clip 0.00 dBFS, Clip Hold 5.0 s.
    inline constexpr const char* vuMeterLedPeakDb      = "vuMeterLedPeakDb";
    inline constexpr const char* vuMeterLedClipDb      = "vuMeterLedClipDb";
    inline constexpr const char* vuMeterClipHoldS      = "vuMeterClipHoldS";
    // v0.58: Meter Settings completo (como la captura de VUMT): tipo de
    // medidor, VU-mode, RISE/FALLBACK/OVERSHOOT y holds de aguja/display
    // con opcion inf. Defaults = captura Standard VU.
    inline constexpr const char* vuMeterType           = "vuMeterType";
    inline constexpr const char* vuMeterVuMode         = "vuMeterVuMode";
    inline constexpr const char* vuMeterRiseMs         = "vuMeterRiseMs";
    inline constexpr const char* vuMeterFallbackMs     = "vuMeterFallbackMs";
    inline constexpr const char* vuMeterOvershootPct   = "vuMeterOvershootPct";
    inline constexpr const char* vuMeterHoldNeedleS    = "vuMeterHoldNeedleS";
    inline constexpr const char* vuMeterHoldNeedleInf  = "vuMeterHoldNeedleInf";
    inline constexpr const char* vuMeterDisplayHoldS   = "vuMeterDisplayHoldS";
    inline constexpr const char* vuMeterDisplayHoldInf = "vuMeterDisplayHoldInf";
    inline constexpr const char* vuMeterClipHoldInf    = "vuMeterClipHoldInf";

    // ---- reference track -------------------------------------------------
    inline constexpr const char* referenceEnabled     = "referenceEnabled";
    inline constexpr const char* referenceAudition    = "referenceAudition";
    inline constexpr const char* referenceGain        = "referenceGain";

    // ---- signal meter ----------------------------------------------------
    inline constexpr const char* meterShowTruePeak    = "meterShowTruePeak";
    inline constexpr const char* meterShowRms         = "meterShowRms";
    inline constexpr const char* meterShowLufsShort   = "meterShowLufsShort";
}

// Builds the APVTS layout.
juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
