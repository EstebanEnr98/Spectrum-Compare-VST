#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <random>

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

    static void runTiltComparisonTest()
    {
        const double sr = 44100.0;
        const int blockSize = 512;
        const float testPowerDb = -12.0f; // Target power level

        // Create processor and editor
        auto processor = std::make_unique<SpectrumProcessor>();
        processor->prepareToPlay(sr, blockSize);
        auto editor = std::make_unique<SpectrumEditor>(*processor);

        // Configure for pink noise comparison
        editor->detail.setSelectedId(3, juce::sendNotificationSync); // 1/6 octave
        editor->mode.setSelectedId(3, juce::sendNotificationSync);   // Peak
        editor->hold.setSelectedId(1, juce::sendNotificationSync);   // off
        editor->zoom.setSelectedId(1, juce::sendNotificationSync); // full range
        editor->channel.setSelectedId(1, juce::sendNotificationSync); // (L+R)/2
        editor->frozen = false;
        editor->resetBandState();

        int count = 0, firstBand = 0;
        float divisions = 0.0f;
        editor->getBandLayout(count, firstBand, divisions);

        std::cout << "=== TILT COMPARISON TEST ===\n";
        std::cout << "Sample rate: " << sr << " Hz\n";
        std::cout << "Bands: " << count << "\n\n";

        juce::AudioBuffer<float> block(2, blockSize);
        juce::MidiBuffer midi;

        // Test each tilt option
        struct TiltOption {
            int id;
            const char* name;
        };
        TiltOption tilts[] = {
            {1, "No tilt"},
            {2, "+3 dB/oct"},
            {3, "+4.5 dB/oct"},
            {4, "+6 dB/oct"},
            {5, "+9 dB/oct"}
        };

        std::cout << "Testing each tilt option with pink noise (target: -12 dB power):\n\n";

        for (const auto& tilt : tilts) {
            editor->tilt.setSelectedId(tilt.id, juce::sendNotificationSync);
            editor->resetBandState();

            // Generate 3 seconds of pink noise
            const double seconds = 3.0;
            const auto totalSamples = static_cast<std::int64_t>(seconds * sr);
            std::int64_t sampleIndex = 0;

            // Simple pink noise generator (Voss-McCartney algorithm approximation)
            // Fixed seed: every tilt setting measures the IDENTICAL noise realization,
            // so any displayed difference is attributable to the tilt alone.
            std::mt19937 rng(42);
            std::uniform_real_distribution<float> dist(0.0f, 1.0f);

            while (sampleIndex + blockSize <= totalSamples) {
                for (int i = 0; i < blockSize; ++i) {
                    // Voss-McCartney pink noise approximation
                    float sum = 0.0f;
                    for (int d = 0; d < 12; ++d) {
                        if ((sampleIndex + i) % (1 << d) == 0) {
                            sum += dist(rng) * 0.5f;
                        }
                    }
                    sum -= 0.5f;
                    block.setSample(0, i, sum);
                    block.setSample(1, i, sum);
                }
                processor->processBlock(block, midi);
                editor->timerCallback();
                sampleIndex += blockSize;
            }
            editor->timerCallback();

            std::cout << "--- " << tilt.name << " ---\n";

            // Find bands around key frequencies to show tilt behavior
            int keyFreqs[] = {50, 100, 200, 400, 800, 1000, 2000, 4000, 8000, 10000, 20000};
            for (int freq : keyFreqs) {
                int bandIdx = -1;
                for (int i = 0; i < count; ++i) {
                    float low = 0.0f, high = 0.0f;
                    editor->getBandEdges(i, count, firstBand, divisions, low, high);
                    if (freq >= low && freq < high) {
                        bandIdx = i;
                        break;
                    }
                }
                if (bandIdx >= 0 && bandIdx < static_cast<int>(editor->bandPeak.size())) {
                    float low = 0.0f, high = 0.0f;
                    editor->getBandEdges(bandIdx, count, firstBand, divisions, low, high);
                    const float center = std::sqrt(low * high);
                    // Displayed value, exactly as SpectrumEditor::paint computes it:
                    // pkDb = bandPeak[i] + tiltSlope()*log2(center/1000)  (calibration off)
                    const float displayed = editor->bandPeak[static_cast<std::size_t>(bandIdx)]
                                            + editor->tiltSlope() * std::log2(center / 1000.0f);
                    std::cout << "  " << freq << " Hz: peak = " << displayed << " dB (displayed)\n";
                }
            }

            // Reset for next test
            editor->resetBandState();
            for (int i = 0; i < count; ++i) {
                editor->history[i] = 0.0f;
                editor->peakTrace[i] = -120.0f;
            }
        }

        std::cout << "\n=== EXPECTED BEHAVIOR (REA-verified from Metering v6) ===\n";
        std::cout << "REA evidence: menu GetRTAPopupMenu writes rtaTilt 0.0/3.0/4.5/6.0/9.0;\n";
        std::cout << "RTA engine apply (FUN_18083e0e0): gain_dB(i) = tilt * log2(f_i / 1000);\n";
        std::cout << "engine process (FUN_18083f2e0): mag[i] = gain[i] * mag[i] per bar.\n\n";
        std::cout << "Therefore, with 'No tilt' (0.0) the spectrum is UNMODIFIED: pink noise\n";
        std::cout << "shows its natural -3 dB/oct roll-off, white noise its natural flat/+3 dB/oct\n";
        std::cout << "(vs pink) spectrum. With '+N dB/oct', the display rises N dB per octave\n";
        std::cout << "above 1 kHz and falls N dB per octave below 1 kHz (anchor = 1000 Hz).\n";
        std::cout << "Pink noise with '+3 dB/oct' appears flat (compensates its roll-off).\n\n";

        std::cout << "Clone mapping (PluginEditor.cpp tiltSlope): ID1=0.0, ID2=3.0, ID3=4.5,\n";
        std::cout << "ID4=6.0, ID5=9.0, anchor 1000 Hz (tiltSlope*log2(center/1000)).\n";
    }
};

int main()
{
    juce::ScopedJuceInitialiser_GUI init;

    std::cout << "Ultimate Reference: analyzer_measure test\n\n";

    // Run basic tone test
    if (!SpectrumAnalyzerTestAccess::measure(44100.0, 1000.0, -12.0f)) {
        return 1;
    }

    // Run tilt comparison test
    SpectrumAnalyzerTestAccess::runTiltComparisonTest();

    std::cout << "\nTests completed.\n";
    return 0;
}