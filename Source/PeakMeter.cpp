#include "PeakMeter.h"
#include <cmath>
#include <algorithm>

// BS.1770-4 Annex 2 interpolation coefficients (12 taps x 4 phases).
const std::array<std::array<float, PeakMeter::kTaps>, PeakMeter::kPhases>& PeakMeter::phases()
{
    static const std::array<std::array<float, kTaps>, kPhases> p {{
        {{  0.0017089843750f,  0.0109863281250f, -0.0196533203125f,  0.0332031250000f,
           -0.0594482421875f,  0.1373291015625f,  0.9721679687500f, -0.1022949218750f,
            0.0476074218750f, -0.0266113281250f,  0.0148925781250f, -0.0083007812500f }},
        {{ -0.0291748046875f,  0.0292968750000f, -0.0517578125000f,  0.0891113281250f,
           -0.1665039062500f,  0.4650878906250f,  0.7797851562500f, -0.2003173828125f,
            0.1015625000000f, -0.0582275390625f,  0.0330810546875f, -0.0189208984375f }},
        {{ -0.0189208984375f,  0.0330810546875f, -0.0582275390625f,  0.1015625000000f,
           -0.2003173828125f,  0.7797851562500f,  0.4650878906250f, -0.1665039062500f,
            0.0891113281250f, -0.0517578125000f,  0.0292968750000f, -0.0291748046875f }},
        {{ -0.0083007812500f,  0.0148925781250f, -0.0266113281250f,  0.0476074218750f,
           -0.1022949218750f,  0.9721679687500f,  0.1373291015625f, -0.0594482421875f,
            0.0332031250000f, -0.0196533203125f,  0.0109863281250f,  0.0017089843750f }}
    }};
    return p;
}

void PeakMeter::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    decayDbPerSample = 20.0f / (float) sr;   // 20 dB/s peak-hold fallback
    reset();
}

void PeakMeter::reset()
{
    holdL = holdR = -100.0f;
    tpL = tpR = -100.0f;
    clipL = clipR = false;
    histL.fill (0.0f);
    histR.fill (0.0f);
    histPos = 0;
}

void PeakMeter::process (const float* left, const float* right, int numSamples)
{
    const auto& ph = phases();

    for (int i = 0; i < numSamples; ++i)
    {
        const float l = left  ? left[i]  : 0.0f;
        const float r = right ? right[i] : l;

        histL[(size_t) histPos] = l;
        histR[(size_t) histPos] = r;

        float blockL = std::fabs (l);
        float blockR = std::fabs (r);

        if (truePeakOn)
        {
            for (int p = 0; p < kPhases; ++p)
            {
                float accL = 0.0f, accR = 0.0f;
                for (int t = 0; t < kTaps; ++t)
                {
                    // v0.84 opt: histPos,t < kTaps => un ajuste condicional da
                    // el mismo indice que (histPos - t + 4*kTaps) % kTaps, sin
                    // division por tap (misma suma, mismos valores TP).
                    int idx = histPos - t;
                    if (idx < 0) idx += kTaps;
                    accL += ph[(size_t) p][(size_t) t] * histL[(size_t) idx];
                    accR += ph[(size_t) p][(size_t) t] * histR[(size_t) idx];
                }
                blockL = std::max (blockL, std::fabs (accL));
                blockR = std::max (blockR, std::fabs (accR));
            }
        }

        if (++histPos >= kTaps) histPos = 0; // v0.84 opt: misma secuencia que % kTaps

        if (l >= 1.0f || l <= -1.0f) clipL = true;
        if (r >= 1.0f || r <= -1.0f) clipR = true;

        const float dbL = 20.0f * std::log10 (std::max (1e-6f, blockL));
        const float dbR = 20.0f * std::log10 (std::max (1e-6f, blockR));

        // Slow fall-back, applied per sample so the meter tracks continuously.
        tpL   = std::max (dbL, tpL   - decayDbPerSample);
        tpR   = std::max (dbR, tpR   - decayDbPerSample);
        holdL = std::max (dbL, holdL - decayDbPerSample);
        holdR = std::max (dbR, holdR - decayDbPerSample);
    }
}

PeakMeter::Result PeakMeter::getResult() const
{
    Result res;
    const float s = std::max (0.01f, scale);

    // Scale expands the visible dB range (0.5x = double headroom).
    res.peakL     = holdL / s;
    res.peakR     = holdR / s;
    res.truePeakL = tpL   / s;
    res.truePeakR = tpR   / s;
    res.clipL     = clipL;
    res.clipR     = clipR;
    return res;
}
