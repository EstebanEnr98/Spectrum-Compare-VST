#pragma once

#include <vector>
#include <algorithm>
#include "Biquad.h"

// Fractional-octave filter-bank analyzer (the "RTA" / bands engine).
//
// Recovered from T-RackS 6 Metering v6.1.0. Each band is a Butterworth
// band-pass whose -3 dB edges are the exact fractional-octave band edges
// fc/2^(1/(2N)) .. fc*2^(1/(2N)). The edges are prewarped with
// tan(pi*f/sampleRate) before deriving the biquad, so the band edges land on
// those frequencies at *every* band, including the top octave. This is what
// removes the high-frequency droop of a plain RBJ design.
//
// The recovered designer (FUN_1808405c0) supports any section count; the
// original's *measured* display response (1/6-octave tone skirt and broadband
// noise level) matches two sections, so that is what is built here.
//
// Recovered layout:
//   band centres 2^((lo+k)/N) with the grid anchored so freqHigh is the top
//   centre; tilt referenced to 1 kHz (dB, log2(f/1000)*tilt); ballistics
//   coef = 0.1^(1000/(time*sr)); attack time 0 means instant attack.
class RtaBank
{
public:
    struct Config
    {
        double sampleRate      = 44100.0;
        float  freqLow         = 20.0f;
        float  freqHigh        = 20000.0f;
        int    filtersPerOct   = 6;        // 3, 6 or 12
        float  overlapCoeff    = 1.0f;
        float  attackMs        = 0.0f;     // 0 = instant attack
        float  releaseMs       = 1000.0f;
        float  tiltSlopeDbPerOct = 0.0f;   // 0, 3, 4.5, 6, 9
        float  peakHoldMs      = 0.0f;
        int    channelMode     = 0;        // 0 L+R, 1 L, 2 R
        bool   normalizeBandwidth = false; // +10*log10(N/3) dB per band (bandwidth normalization)
        bool   rmsMode = false;           // true: levelsDb = RMS of the filtered band
        bool   rmsSineCal = true;         // true (rmsMode only): +3.0103 dB so a sine reads its peak
        float  rmsWindowMs = 1000.0f;     // exponential RMS averaging, 20 dB per window like the detector law
    };

    void prepare (double sampleRate);
    void setConfig (const Config& c);
    void reset();

    // Ballistics-only update: keeps filter states and band levels, so dragging
    // Attack / Release / Peak hold updates the bars without a reset.
    void setBallistics (float attackMs, float releaseMs, float peakHoldMs);

    void process (const float* left, const float* right, int numSamples);

    const std::vector<float>& getBandCentersHz() const noexcept { return centers; }
    const std::vector<float>& getBandLevelsDb()  const noexcept { return levelsDb; }
    const std::vector<float>& getBandPeaksDb()   const noexcept { return peaksDb; }
    // RMS of the band without the sine calibration (only valid when rmsMode is on).
    const std::vector<float>& getBandRawRmsDb()  const noexcept { return rawRmsDb; }

    // Recovered ballistics law: coef = 0.1^(1000 / (timeMs * sampleRate)).
    static double ballisticsCoefficient (double timeMs, double sampleRate) noexcept
    {
        const double t = std::max (1e-6, timeMs);
        const double sr2 = std::max (1.0, sampleRate);
        return std::pow (0.1, 1000.0 / (t * sr2));
    }

private:
    static constexpr int kSections = 2;

    struct Band
    {
        Biquad bqL[kSections], bqR[kSections];
        int   numSections = 0;
        float fc = 1000.0f;
        float gainDb = 0.0f;
        float envL = 0.0f, envR = 0.0f;
        // Held peak in linear "lvl + 1e-9" units (monotonic image of the old
        // dB-domain state): dB = 20*log10(peakS) + gainDb. Kept linear so the
        // per-sample peak logic never needs a log10(); the dB value is computed
        // once per band when the levels are read.
        float peakS = 1.0e-10f;
        float holdCount = 0.0f;
        // RMS path: its own filter states so the peak detector is untouched.
        Biquad rqL[kSections], rqR[kSections];
        float powL = 0.0f, powR = 0.0f;
    };

    void rebuild();

    Config cfg;
    double sr = 44100.0;
    std::vector<Band> bands;
    std::vector<float> centers, levelsDb, peaksDb, rawRmsDb;
    float coefP = 0.0f;   // RMS averaging coefficient (per sample)

    float coefA = 0.0f, coefR = 0.0f;
    float holdSamples = 0.0f;
    float decayPerSample = 0.0f;
    bool  dirty = true;
};
