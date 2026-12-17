#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <random>

struct SpectrumAnalyzerTestAccess
{
    static void tick(SpectrumEditor& e) { e.timerCallback(); }
    static const RtaBank& bank(SpectrumEditor& e) { return e.rtaLive; }
    static float smoothed(SpectrumEditor& e, int i) { return e.bandSmoothed[i]; }
    static float yForDb(SpectrumEditor& e, float db) { return e.yForDb (db); }
    static float xForHz(SpectrumEditor& e, float hz) { return e.xForHz (hz); }
};

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    auto p = std::make_unique<SpectrumProcessor>();
    p->setUiSetting("analyzerProfile", 2);
    p->setUiSetting("mode", 3);
    p->setUiSetting("detail", 3);
    p->setUiSetting("channel", 1);
    p->setUiSetting("hold", 1);
    p->setUiSetting("rate", 7);
    p->setUiSetting("top", 3);
    p->setUiSetting("range", 5);
    p->setUiSetting("zoom", 1);
    p->setUiSetting("axis", 2);
    p->prepareToPlay(48000.0, 512);

    auto e = std::make_unique<SpectrumEditor>(*p);
    e->setVisible(true);

    juce::MidiBuffer midi;
    std::mt19937 rng(2026);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    // Optional second argument: peak amplitude of the uniform white noise.
    // 0.1 FS (RMS -24.8 dBFS) is the default capture; 0.173205 gives -20 dBFS
    // RMS, the level used by the MeteringClone reference capture.
    const float amp = argc > 2 ? (float) std::atof(argv[2]) : 0.1f;
    const int total = 48000 * 3;
    for (int pos = 0; pos < total; pos += 512)
    {
        const int n = std::min(512, total - pos);
        juce::AudioBuffer<float> b(2, n);
        for (int i = 0; i < n; ++i)
        {
            // MeteringClone's reference capture excites the plug-in with
            // independent L/R white noise. The RTA L+R mode averages the two
            // envelopes, so identical channels would read ~3 dB lower.
            b.setSample(0, i, amp * dist(rng));
            b.setSample(1, i, amp * dist(rng));
        }
        p->processBlock(b, midi);
        SpectrumAnalyzerTestAccess::tick(*e);
    }

    const auto& centres = SpectrumAnalyzerTestAccess::bank(*e).getBandCentersHz();
    const auto& levels = SpectrumAnalyzerTestAccess::bank(*e).getBandLevelsDb();
    if (!levels.empty())
    {
        std::cout << "top band " << levels.back() << " dB, 1k band "
                  << levels[centres.size() / 2] << " dB\n";
        const int last = (int) centres.size() - 1;
        std::cout << "  bank[" << last << "]=" << levels[(size_t) last]
                  << " smoothed=" << SpectrumAnalyzerTestAccess::smoothed(*e, last)
                  << " y=" << SpectrumAnalyzerTestAccess::yForDb(*e, levels[(size_t) last])
                  << " x=" << SpectrumAnalyzerTestAccess::xForHz(*e, centres[(size_t) last]) << "\n";
        const int mid = (int) centres.size() / 2;
        std::cout << "  bank[" << mid << "]=" << levels[(size_t) mid]
                  << " smoothed=" << SpectrumAnalyzerTestAccess::smoothed(*e, mid)
                  << " y=" << SpectrumAnalyzerTestAccess::yForDb(*e, levels[(size_t) mid])
                  << " x=" << SpectrumAnalyzerTestAccess::xForHz(*e, centres[(size_t) mid]) << "\n";
    }
    assert(centres.size() >= 55 && centres.size() <= 70);
    assert(centres.front() > 20.0f && centres.front() < 25.0f);
    assert(centres.back() >= 19999.0f && centres.back() <= 20001.0f);

    const auto img = e->createComponentSnapshot(e->getLocalBounds());
    const juce::File dest(argc > 1 ? argv[1] : "spectrum-rta-white.png");
    // Write to a sibling temp file first: if a viewer/OneDrive holds the target
    // open, encoding straight into it can leave the previous PNG in place.
    const juce::File temp(dest.getSiblingFile(dest.getFileNameWithoutExtension() + "-tmp.png"));
    {
        juce::FileOutputStream os(temp);
        juce::PNGImageFormat png;
        if (!os.openedOk() || !png.writeImageToStream(img, os))
            return 1;
        os.flush();
    }
    temp.moveFileTo(dest);

    std::cout << "captura: " << dest.getFullPathName() << " "
              << img.getWidth() << "x" << img.getHeight() << "\n";
    return 0;
}
