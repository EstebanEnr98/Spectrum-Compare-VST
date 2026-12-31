#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace ParamIDs
{
    // ---- global / editor -------------------------------------------------
    inline constexpr const char* useTruePeak          = "useTruePeak";
    inline constexpr const char* peakMeterScale       = "peakMeterScale";
    inline constexpr const char* loudnessUpdateBlocks = "loudnessUpdateBlocks";
    // v0.78: target de entrega + techo true-peak (presets EBU/ATSC/streaming/podcast).
    inline constexpr const char* loudnessTargetPreset     = "loudnessTargetPreset";
    inline constexpr const char* loudnessTargetLufs       = "loudnessTargetLufs";
    inline constexpr const char* loudnessTruePeakCeiling  = "loudnessTruePeakCeiling";
    // v0.78: filtros de monitor HP/LP (solo escucha; no tocan medicion ni analisis).
    inline constexpr const char* monitorHpEnabled = "monitorHpEnabled";
    inline constexpr const char* monitorHpFreq    = "monitorHpFreq";
    inline constexpr const char* monitorLpEnabled = "monitorLpEnabled";
    inline constexpr const char* monitorLpFreq    = "monitorLpFreq";
    inline constexpr const char* monitorHpQ       = "monitorHpQ"; // v0.81
    inline constexpr const char* monitorLpQ       = "monitorLpQ"; // v0.81
    inline constexpr const char* monitorBpEnabled = "monitorBpEnabled"; // v0.83
    inline constexpr const char* monitorBpFreq    = "monitorBpFreq";    // v0.83
    inline constexpr const char* monitorBpQ       = "monitorBpQ";       // v0.83
    inline constexpr const char* monitorSlope     = "monitorSlope";     // v0.83: choice 12..96 dB/oct (v0.84)
    inline constexpr const char* monitorPhase     = "monitorPhase";     // v0.84: choice minimum/linear phase (escucha)
    // v0.78: senal de prueba interna SOLO para el panel VU (no sale por audio).
    inline constexpr const char* vuTestMode       = "vuTestMode";

    // ---- spectrum analyzer vertical range --------------------------------
    // The editor's legacy FFT / RTA scale. The former separate processor-side
    // FFT analyzer was never fed or read, so its parameters were removed.
    inline constexpr const char* analyzerMagLow       = "analyzerMagLow";
    inline constexpr const char* analyzerMagHigh      = "analyzerMagHigh";

    // ---- spectrogram -----------------------------------------------------
    inline constexpr const char* spectrogramFFTSize    = "spectrogramFFTSize";
    inline constexpr const char* spectrogramFFTOverlap = "spectrogramFFTOverlap";
    inline constexpr const char* spectrogramFFTWindow  = "spectrogramFFTWindow";
    inline constexpr const char* spectrogramChannelMode= "spectrogramChannelMode";
    inline constexpr const char* spectrogramHold       = "spectrogramHold";

    // ---- RTA (editor engine) ---------------------------------------------
    inline constexpr const char* rtaFiltersPerOct  = "rtaFiltersPerOct";
    inline constexpr const char* rtaFreqLow        = "rtaFreqLow";
    inline constexpr const char* rtaFreqHigh       = "rtaFreqHigh";
    inline constexpr const char* rtaChannelMode    = "rtaChannelMode";
    inline constexpr const char* rtaAttackTime     = "rtaAttackTime";
    inline constexpr const char* rtaReleaseTime    = "rtaReleaseTime";
    inline constexpr const char* rtaPeakHoldTime   = "rtaPeakHoldTime";
    inline constexpr const char* rtaHold           = "rtaHold";
    inline constexpr const char* rtaTilt           = "rtaTilt";
    inline constexpr const char* rtaOverlapCoeff   = "rtaOverlapCoeff";

    // ---- phase scope -----------------------------------------------------
    inline constexpr const char* phaseScopeDisplayMode  = "phaseScopeDisplayMode";
    inline constexpr const char* phaseScopeResolution   = "phaseScopeResolution";
    inline constexpr const char* phaseScopePersistance  = "phaseScopePersistance";
    inline constexpr const char* phaseScopeNormalization= "phaseScopeNormalization";

    // ---- VU / PPM --------------------------------------------------------
    inline constexpr const char* vuMeterVUCalibration  = "vuMeterVUCalibration";
    inline constexpr const char* vuMeterPPMCalibration = "vuMeterPPMCalibration";
    // v0.45: modo RMS de ventana movil del panel VU (ventana, suavizado y referencia).
    inline constexpr const char* vuMeterRmsWindowMs    = "vuMeterRmsWindowMs";
    inline constexpr const char* vuMeterRmsSmoothingMs = "vuMeterRmsSmoothingMs";
    inline constexpr const char* vuMeterRmsCalibration = "vuMeterRmsCalibration";
    inline constexpr const char* vuMeterDetector       = "vuMeterDetector";
    inline constexpr const char* vuMeterPeakReleaseMs  = "vuMeterPeakReleaseMs";
    inline constexpr const char* vuMeterDetectorP      = "vuMeterDetectorP"; // v0.60 exponente P-norm
    inline constexpr const char* vuMeterValueReleaseMs = "vuMeterValueReleaseMs"; // v0.63 release del valor VU actual
    // v0.57: umbrales LED Peak/Clip del panel VU — SOLO visualizacion (sin
    // ganancia, limitacion ni modificacion del audio).
    inline constexpr const char* vuMeterLedPeakDb      = "vuMeterLedPeakDb";
    inline constexpr const char* vuMeterLedClipDb      = "vuMeterLedClipDb";
    inline constexpr const char* vuMeterClipHoldS      = "vuMeterClipHoldS";
    // v0.58: Meter Settings completo (VU-mode, RISE/FALLBACK/OVERSHOOT y holds).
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

}

// Builds the APVTS layout.
juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
