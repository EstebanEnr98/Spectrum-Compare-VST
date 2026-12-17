#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
#include <memory>
#include <random>

// The editor declares this as a friend, so the regression can inspect the
// recovered RTA filter bank without changing the plugin's private ABI.
struct SpectrumAnalyzerTestAccess
{
    static const RtaBank& bank(SpectrumEditor& e) { return e.rtaLive; }
    static const std::array<float, 512>& levels(SpectrumEditor& e) { return e.bandSmoothed; }
    static void tick(SpectrumEditor& e) { e.timerCallback(); }
    static void setZoom(SpectrumEditor& e, int id) { e.zoom.setSelectedId(id, juce::sendNotificationSync); }
    static void setMode(SpectrumEditor& e, int id) { e.mode.setSelectedId(id, juce::sendNotificationSync); }
    static void setDetail(SpectrumEditor& e, int id) { e.detail.setSelectedId(id, juce::sendNotificationSync); }
    static bool rta(SpectrumEditor& e) { return e.shouldUseRta(); }
    static int detailId(SpectrumEditor& e) { return e.detail.getSelectedId(); }
};

static float nearestBandLevel(SpectrumEditor& e, float hz)
{
    const auto& c = SpectrumAnalyzerTestAccess::bank(e).getBandCentersHz();
    const auto& lv = SpectrumAnalyzerTestAccess::levels(e);
    int best = 0;
    for (int i = 1; i < (int) c.size(); ++i)
        if (std::abs(c[(size_t) i] - hz) < std::abs(c[(size_t) best] - hz))
            best = i;
    return lv[(size_t) best];
}

static void feed(SpectrumProcessor& p, SpectrumEditor& e, int kind, double seconds, double sampleRate)
{
    juce::MidiBuffer midi;
    const int total = int(seconds * sampleRate);
    const int block = 512;
    std::mt19937 rng(12345);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    double phase = 0.0;
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min(block, total - pos);
        juce::AudioBuffer<float> b(2, n);
        for (int i = 0; i < n; ++i)
        {
            float x = 0.0f;
            if (kind == 0)      x = 0.1f * noise(rng);
            else if (kind == 1) x = 0.1f * float(std::sin(phase));
            else                x = 0.1f * float(std::sin(2.0 * juce::MathConstants<double>::pi * 4000.0 * (pos + i) / sampleRate));
            phase += 2.0 * juce::MathConstants<double>::pi * 1000.0 / sampleRate;
            b.setSample(0, i, x);
            b.setSample(1, i, x);
        }
        p.processBlock(b, midi);
        SpectrumAnalyzerTestAccess::tick(e);
    }
}

// Feed white noise, let the 1 s release settle, then average bar power over
// the remaining time. MeteringClone's testRtaWholeSpectrum does the same so
// that finite-noise variance does not masquerade as a response error.
static std::vector<double> feedAverage(SpectrumProcessor& p, SpectrumEditor& e,
                                       double seconds, double sampleRate)
{
    juce::MidiBuffer midi;
    const int total = int(seconds * sampleRate);
    const int block = 512;
    const int settle = total / 3;
    std::mt19937 rng(12345);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    std::vector<double> power;
    long frames = 0;

    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min(block, total - pos);
        juce::AudioBuffer<float> b(2, n);
        for (int i = 0; i < n; ++i)
        {
            const float x = 0.1f * noise(rng);
            b.setSample(0, i, x);
            b.setSample(1, i, x);
        }
        p.processBlock(b, midi);
        SpectrumAnalyzerTestAccess::tick(e);

        if (pos >= settle)
        {
            const auto& lv = SpectrumAnalyzerTestAccess::levels(e);
            if (power.empty()) power.assign(lv.size(), 0.0);
            for (size_t i = 0; i < lv.size(); ++i)
                power[i] += std::pow(10.0, (double) lv[i] / 10.0);
            ++frames;
        }
    }

    for (auto& v : power)
        v = 10.0 * std::log10(v / (double) std::max(1L, frames) + 1e-20);
    return power;
}

int main()
{
    std::cout.setf(std::ios::unitbuf);
    juce::ScopedJuceInitialiser_GUI gui;

    {
        auto p = std::make_unique<SpectrumProcessor>();
        p->prepareToPlay(48000.0, 512);
        auto e = std::make_unique<SpectrumEditor>(*p);
        assert(SpectrumAnalyzerTestAccess::detailId(*e) == 3);
        assert(SpectrumAnalyzerTestAccess::rta(*e));
        const auto lv = feedAverage(*p, *e, 6.0, 48000.0);

        const auto& c = SpectrumAnalyzerTestAccess::bank(*e).getBandCentersHz();
        assert(c.size() >= 55 && c.size() <= 70);
        assert(c.front() > 20.0f && c.front() < 25.0f);
        // RtaBank anchors the top band exactly on freqHigh (20 kHz).
        assert(c.back() >= 19999.0f && c.back() <= 20001.0f);

        // White noise through fractional-octave bars rises ~3 dB per octave
        // because each band integrates a wider slice of a flat spectrum.
        double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
        int n = 0;
        for (int i = 0; i < (int) c.size(); ++i)
        {
            if (c[(size_t) i] < 100.0f || c[(size_t) i] > 16000.0f) continue;
            const double x = std::log2((double) c[(size_t) i]);
            const double y = lv[(size_t) i];
            sx += x; sy += y; sxx += x * x; sxy += x * y; ++n;
        }
        const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
        const double intercept = (sy - slope * sx) / n;
        double maxResidual = 0.0, topResidual = 0.0, worstF = 0.0;
        for (int i = 0; i < (int) c.size(); ++i)
        {
            const double f = c[(size_t) i];
            // The recovered bank is a filter bank, not a binned FFT, so the
            // law can be checked over the whole 100 Hz-16 kHz range.
            if (f < 100.0 || f > 16000.0) continue;
            const double resid = lv[(size_t) i]
                               - (slope * std::log2(f) + intercept);
            if (std::abs(resid) > maxResidual)
            {
                maxResidual = std::abs(resid);
                worstF = f;
            }
            if (f > 12000.0) topResidual = resid;
        }
        std::cout << "white: bands=" << c.size() << " slope=" << slope
                  << " dB/oct maxResid=" << maxResidual
                  << " at " << worstF << " Hz"
                  << " topResid=" << topResidual
                  << " top=" << lv[c.size() - 1] << " dB\n";
        // The filter bank itself follows MeteringClone's +3 dB/oct law. The
        // default 0 ms attack / 1000 ms release detector adds a small
        // high-frequency bias, so the displayed slope sits near +3.2 dB/oct.
        assert(std::abs(slope - 3.2) < 0.7);
        assert(maxResidual < 1.5);
        assert(std::abs(topResidual) < 1.0);
        assert(lv[c.size() - 1] > -55.0f);

        // The display zoom only clips; the bar engine keeps its own grid.
        const size_t bandsBefore = c.size();
        const float backBefore = c.back();
        SpectrumAnalyzerTestAccess::setZoom(*e, 2);
        SpectrumAnalyzerTestAccess::tick(*e);
        assert(SpectrumAnalyzerTestAccess::bank(*e).getBandCentersHz().size() == bandsBefore);
        assert(std::abs(SpectrumAnalyzerTestAccess::bank(*e).getBandCentersHz().back() - backBefore) < 0.01f);

        // Mode is independent of the bar grid.
        SpectrumAnalyzerTestAccess::setMode(*e, 1);
        SpectrumAnalyzerTestAccess::tick(*e);
        assert(SpectrumAnalyzerTestAccess::bank(*e).getBandCentersHz().size() == bandsBefore);

        // 1/12 octave doubles the band count.
        SpectrumAnalyzerTestAccess::setDetail(*e, 6);
        SpectrumAnalyzerTestAccess::tick(*e);
        assert(SpectrumAnalyzerTestAccess::bank(*e).getBandCentersHz().size() >= 115);
        std::cout << "zoom/mode/detail: grid independent, 1/12 has "
                  << SpectrumAnalyzerTestAccess::bank(*e).getBandCentersHz().size() << " bands\n";
    }

    {
        auto p = std::make_unique<SpectrumProcessor>();
        p->prepareToPlay(48000.0, 512);
        auto e = std::make_unique<SpectrumEditor>(*p);
        feed(*p, *e, 1, 3.0, 48000.0);
        const float tone = nearestBandLevel(*e, 1000.0f);
        std::cout << "1 kHz tone at -20 dBFS reads " << tone << " dB\n";
        assert(std::abs(tone + 20.0f) < 1.5f);
    }

    // MeteringClone's RTA L+R mode averages the L and R envelopes. The editor
    // must therefore feed the raw pair to the bank, not the mono mix: for
    // uncorrelated stereo the two differ by up to 3 dB. Compare the editor's
    // live bank against a standalone bank fed the same stereo noise.
    {
        auto p = std::make_unique<SpectrumProcessor>();
        p->prepareToPlay(48000.0, 512);
        auto e = std::make_unique<SpectrumEditor>(*p);

        RtaBank ref;
        RtaBank::Config rc;
        rc.sampleRate        = 48000.0;
        rc.freqLow           = 20.0f;
        rc.freqHigh          = 20000.0f;
        rc.filtersPerOct     = 6;
        rc.overlapCoeff      = 1.0f;
        rc.attackMs          = 0.0f;
        rc.releaseMs         = 1000.0f;
        rc.peakHoldMs        = 0.0f;
        rc.tiltSlopeDbPerOct = 0.0f;
        rc.channelMode       = 0;
        ref.setConfig (rc);
        ref.prepare (48000.0);

        juce::MidiBuffer midi;
        std::mt19937 rng(777);
        std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
        const int block = 512;
        const int total = 48000 * 4;
        const int settle = 48000 * 2;
        std::vector<float> L((size_t) block), R((size_t) block);
        std::vector<double> ePow, rPow;
        long frames = 0;

        for (int pos = 0; pos < total; pos += block)
        {
            const int n = std::min(block, total - pos);
            juce::AudioBuffer<float> b(2, n);
            for (int i = 0; i < n; ++i)
            {
                L[(size_t) i] = 0.1f * noise(rng);
                R[(size_t) i] = 0.1f * noise(rng);
                b.setSample(0, i, L[(size_t) i]);
                b.setSample(1, i, R[(size_t) i]);
            }
            p->processBlock(b, midi);
            ref.process(L.data(), R.data(), n);
            SpectrumAnalyzerTestAccess::tick(*e);

            if (pos >= settle)
            {
                const auto& el = e->rtaLive.getBandLevelsDb();
                const auto& rl = ref.getBandLevelsDb();
                if (ePow.empty()) { ePow.assign(el.size(), 0.0); rPow.assign(rl.size(), 0.0); }
                for (size_t i = 0; i < el.size(); ++i)
                {
                    ePow[i] += std::pow(10.0, (double) el[i] / 10.0);
                    rPow[i] += std::pow(10.0, (double) rl[i] / 10.0);
                }
                ++frames;
            }
        }

        float maxDiff = 0.0f;
        size_t worst = 0;
        for (size_t i = 0; i < ePow.size(); ++i)
        {
            const double eDb = 10.0 * std::log10(ePow[i] / (double) std::max(1L, frames) + 1e-20);
            const double rDb = 10.0 * std::log10(rPow[i] / (double) std::max(1L, frames) + 1e-20);
            if (rDb > -45.0)
                if (std::abs(eDb - rDb) > maxDiff)
                {
                    maxDiff = (float) std::abs(eDb - rDb);
                    worst = i;
                }
        }
        std::cout << "editor L+R vs standalone RtaBank: max diff "
                  << maxDiff << " dB at " << ref.getBandCentersHz()[worst] << " Hz\n";
        assert(maxDiff < 1.0f);
    }

    std::cout << "OK: Metering RTA filter bank, bars, zoom and modes\n";
    return 0;
}
