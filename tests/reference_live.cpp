#ifdef NDEBUG
 #undef NDEBUG
#endif

#include "../Source/PluginProcessor.h"

#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <memory>

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;

    auto p = std::make_unique<SpectrumProcessor>();
    p->prepareToPlay (48000.0, 1024);
    p->analysisChannel.store (1); // left channel

    const auto file = juce::File::getCurrentWorkingDirectory()
                          .getChildFile ("tests")
                          .getChildFile ("reference_live.wav");
    assert (file.existsAsFile());

    juce::String error;
    assert (p->loadReference (file, error));
    assert (p->referenceDuration() > 0.5);

    juce::MidiBuffer midi;
    juce::AudioBuffer<float> block (2, 1024);
    for (int i = 0; i < 1024; ++i)
    {
        block.setSample (0, i, 0.35f);
        block.setSample (1, i, 0.20f);
    }

    p->processBlock (block, midi);
    assert (block.getSample (0, 500) == 0.35f);

    std::array<float, 1024> x {}, y {}, a {}, z {};
    assert (p->popFFT (x, &y, &a, &z));
    assert (std::abs (std::abs (a[500]) - 0.1f) < 0.001f);
    assert (std::abs (std::abs (z[500]) - 0.1f) < 0.001f);

    // A/B: the reference replaces the mix without altering the analysis feed.
    p->audition.store (true);
    p->processBlock (block, midi);
    assert (std::abs (std::abs (block.getSample (0, 500)) - 0.1f) < 0.001f);
    assert (std::abs (std::abs (block.getSample (1, 500)) - 0.1f) < 0.001f);
    assert (p->popFFT (x, &y, &a, &z));
    assert (std::abs (x[500] - 0.35f) < 0.001f);
    p->audition.store (false);

    // The reference must keep advancing across blocks.
    for (int j = 0; j < 12; ++j)
    {
        for (int i = 0; i < 1024; ++i)
        {
            block.setSample (0, i, 0.35f);
            block.setSample (1, i, 0.20f);
        }

        p->processBlock (block, midi);
        assert (p->popFFT (x, &y, &a, &z));
    }

    assert (std::abs (x[500] - 0.35f) < 0.001f);
    assert (std::abs (std::abs (a[500]) - 0.1f) < 0.02f);
    assert (p->referencePosition() > 0.25);

    std::cout << "OK referencia viva stereo, avance y audio A/B\n";
    return 0;
}
