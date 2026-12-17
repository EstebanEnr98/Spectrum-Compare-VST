#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <memory>

// PluginEditor.h declares this struct as a friend. Unlike redefining
// "private", this preserves the editor's actual declaration for MSVC.
struct SpectrumAnalyzerTestAccess {
    static bool measure(double sampleRate, double frequency, float peakDb)
    {
        constexpr int blockSize = 512;
        constexpr double seconds = 3.0;
        // The processor and editor contain large audio buffers. Allocate them
        // on the heap to avoid overflowing the default Windows thread stack.
        auto processor = std::make_unique<SpectrumProcessor>();
        processor->prepareToPlay(sampleRate, blockSize);
        auto editor = std::make_unique<SpectrumEditor>(*processor);

        // Select explicit, documented IDs from this version of PluginEditor.cpp.
        editor->detail.setSelectedId(3, juce::sendNotificationSync); // 1/6 octave
        editor->mode.setSelectedId(3, juce::sendNotificationSync);   // Peak
        editor->tilt.setSelectedId(1, juce::sendNotificationSync);   // no tilt
        editor->hold.setSelectedId(1, juce::sendNotificationSync);   // off
        editor->zoom.setSelectedId(1, juce::sendNotificationSync);   // full range
        // Force a channel change so that the processor's analysis mode is updated.
        editor->channel.setSelectedId(2, juce::sendNotificationSync);
        editor->channel.setSelectedId(1, juce::sendNotificationSync); // (L+R)/2
        editor->frozen = false;
        editor->resetBandState();

        juce::AudioBuffer<float> block(2, blockSize);
        juce::MidiBuffer midi;
        const float amplitude = juce::Decibels::decibelsToGain(peakDb);
        const auto totalSamples = static_cast<std::int64_t>(seconds * sampleRate);
        std::int64_t sampleIndex = 0;
        float maxInputSample = 0.0f;

        // Refill each buffer from the absolute sample index: phase continues
        // across block boundaries rather than restarting every 512 samples.
        while (sampleIndex + blockSize <= totalSamples) {
            for (int i = 0; i < blockSize; ++i) {
                const double phase = 2.0 * juce::MathConstants<double>::pi
                                   * frequency * static_cast<double>(sampleIndex + i) / sampleRate;
                const float sample = amplitude * static_cast<float>(std::sin(phase));
                maxInputSample = std::max(maxInputSample, std::abs(sample));
                block.setSample(0, i, sample);
                block.setSample(1, i, sample);
            }
            processor->processBlock(block, midi);
            editor->timerCallback(); // drain the FIFO during offline processing
            sampleIndex += blockSize;
        }
        editor->timerCallback();

        int count = 0, firstBand = 0;
        float divisions = 0.0f;
        editor->getBandLayout(count, firstBand, divisions);
        int selected = -1;
        for (int i = 0; i < count; ++i) {
            float low = 0.0f, high = 0.0f;
            editor->getBandEdges(i, count, firstBand, divisions, low, high);
            if (frequency >= low && frequency < high) {
                selected = i;
                break;
            }
        }

        std::cout << "\n--- " << frequency << " Hz | " << sampleRate
                  << " Hz sample rate ---\n";
        std::cout << "Input nominal peak: " << peakDb << " dBFS; measured sample peak: "
                  << juce::Decibels::gainToDecibels(maxInputSample, -120.0f) << " dBFS\n";
        std::cout << "Mode: Peak; detail: 1/6 octave; mono (L+R)/2; tilt: 0; "
                  << "experimental calibration: off; hold: off\n";
        std::cout << "Bands: " << count << "; analyzed samples: " << sampleIndex << "\n";

        if (selected < 0) {
            std::cerr << "ERROR: no displayed band contains the test frequency.\n";
            return false;
        }

        const int first = std::max(0, selected - 2);
        const int last = std::min(count - 1, selected + 2);
        for (int i = first; i <= last; ++i) {
            float low = 0.0f, high = 0.0f;
            editor->getBandEdges(i, count, firstBand, divisions, low, high);
            std::cout << "Band " << i << ": " << low << " - " << high << " Hz; "
                      << "peak " << editor->bandPeak[static_cast<std::size_t>(i)] << " dB"
                      << (i == selected ? "  [contains tone]" : "") << "\n";
        }
        return true;
    }
};

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    std::cout << std::fixed << std::setprecision(2);
    std::cout << "Ultimate Reference: diagnostic measurements only.\n"
              << "These numbers do not establish agreement with Metering.\n";

    bool ok = true;
    for (double sampleRate : {44100.0, 48000.0})
        for (double frequency : {125.0, 1000.0, 4000.0})
            ok = SpectrumAnalyzerTestAccess::measure(sampleRate, frequency, -12.0f) && ok;

    if (!ok) {
        std::cerr << "At least one diagnostic setup failed.\n";
        return 1;
    }
    std::cout << "\nMeasurements completed; no pass/fail calibration threshold was applied.\n";
    return 0;
}
