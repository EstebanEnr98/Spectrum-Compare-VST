#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <random>
#include <iomanip>

// PluginEditor.h declares this struct as a friend. Unlike redefining
// "private", this preserves the editor's actual declaration for MSVC.
struct SpectrumAnalyzerTestAccess {
    // Test the tilt convention by analyzing pure white noise
    static void testWhiteNoiseTiltConvention(double sampleRate = 44100.0)
    {
        constexpr int blockSize = 512;
        constexpr double seconds = 5.0;

        auto processor = std::make_unique<SpectrumProcessor>();
        processor->prepareToPlay(sampleRate, blockSize);
        auto editor = std::make_unique<SpectrumEditor>(*processor);

        // Configure analyzer
        editor->detail.setSelectedId(3, juce::sendNotificationSync); // 1/6 octave
        editor->mode.setSelectedId(3, juce::sendNotificationSync);   // Peak
        editor->hold.setSelectedId(1, juce::sendNotificationSync);   // off
        editor->zoom.setSelectedId(1, juce::sendNotificationSync);   // full range
        editor->channel.setSelectedId(1, juce::sendNotificationSync); // (L+R)/2
        editor->frozen = false;
        editor->resetBandState();

        int count = 0, firstBand = 0;
        float divisions = 0.0f;
        editor->getBandLayout(count, firstBand, divisions);

        juce::AudioBuffer<float> block(2, blockSize);
        juce::MidiBuffer midi;

        std::cout << "=== METERING v6 TILT CONVENTION TEST (WHITE NOISE) ===\n";
        std::cout << "Sample rate: " << sampleRate << " Hz\n";
        std::cout << "Bands: " << count << "\n\n";

        // Test each tilt option with WHITE NOISE
        // For Metering v6: "Tilt 0 dB/oct" = white noise flat
        struct TiltOption {
            int id;
            const char* name;
            float expectedSlope;  // For Metering v6: -3, 0, 1.5, 3
        };
        TiltOption tilts[] = {
            {1, "Tilt 0 dB/oct (No tilt)", -3.0f},   // Should make white noise flat
            {2, "Tilt +3 dB/oct", 0.0f},              // Should show white noise rising +3 dB/oct
            {3, "Tilt +4.5 dB/oct", 1.5f},            // Should show white noise rising +4.5 dB/oct
            {4, "Tilt +6 dB/oct", 3.0f}               // Should show white noise rising +6 dB/oct
        };

        std::mt19937 rng(12345);
        std::uniform_real_distribution<float> dist(-1.0f, 1.0f);

        for (const auto& tilt : tilts) {
            editor->tilt.setSelectedId(tilt.id, juce::sendNotificationSync);
            editor->resetBandState();

            // Generate 3 seconds of TRUE white noise (flat spectrum)
            const double seconds = 3.0;
            const auto totalSamples = static_cast<std::int64_t>(seconds * sampleRate);
            std::int64_t sampleIndex = 0;

            while (sampleIndex + blockSize <= totalSamples) {
                for (int i = 0; i < blockSize; ++i) {
                    block.setSample(0, i, dist(rng));
                    block.setSample(1, i, dist(rng));
                }
                processor->processBlock(block, midi);
                editor->timerCallback();
                sampleIndex += blockSize;
            }
            editor->timerCallback();

            std::cout << "--- " << tilt.name << " (expected slope: " << tilt.expectedSlope << " dB/oct) ---\n";

            // Sample bands at key frequencies
            int keyFreqs[] = {50, 100, 200, 400, 800, 1000, 2000, 4000, 8000, 10000, 20000};
            
            // Calculate the slope from low to high frequency
            float lowDb = 0, highDb = 0;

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
                    float db = editor->bandPeak[bandIdx];
                    std::cout << std::fixed << std::setprecision(1);
                    std::cout << "  " << freq << " Hz: peak = " << db << " dB";
                    
                    if (freq == 50) {
                        lowDb = db;
                    } else if (freq == 20000) {
                        highDb = db;
                    }
                    std::cout << "\n";
                }
            }

            // Calculate actual slope (dB per octave)
            // From 50 Hz to 20000 Hz is about 7.64 octaves
            float octaveSpan = std::log2(20000.0 / 50.0);
            float actualSlope = (highDb - lowDb) / octaveSpan;
            
            std::cout << "\n  Measured slope: " << actualSlope << " dB/oct (expected: " << tilt.expectedSlope << " dB/oct)\n";
            std::cout << "  Slope error: " << std::abs(actualSlope - tilt.expectedSlope) << " dB/oct\n\n";

            // Reset for next test
            editor->resetBandState();
            for (int i = 0; i < count; ++i) {
                editor->history[i] = 0.0f;
                editor->peakTrace[i] = -120.0f;
            }
        }

        // Verification summary
        std::cout << "=== VERIFICATION ===\n";
        std::cout << "For Metering v6 convention:\n";
        std::cout << "- 'Tilt 0 dB/oct' should show white noise FLAT (slope ≈ 0 dB/oct)\n";
        std::cout << "- Higher tilt options should show progressively rising response\n";
        std::cout << "  (slope matches the label: +3, +4.5, +6 dB/oct)\n";
    }

    static void testTiltOffsetFormula()
    {
        std::cout << "\n=== TILT OFFSET FORMULA VERIFICATION ===\n";
        std::cout << "Formula: tiltOffset = tiltSlope * log2(center/50)\n";
        std::cout << "At 50 Hz: log2(50/50) = 0, so tiltOffset = 0\n";
        std::cout << "At 100 Hz: log2(100/50) = 1, so tiltOffset = tiltSlope\n";
        std::cout << "At 200 Hz: log2(200/50) = 2, so tiltOffset = 2 * tiltSlope\n";
        std::cout << "At 400 Hz: log2(400/50) = 3, so tiltOffset = 3 * tiltSlope\n\n";

        // Verify the math
        float testFreqs[] = {50, 100, 200, 400, 800, 1000, 2000, 4000, 8000, 10000, 20000};
        std::cout << "tiltOffset for tiltSlope = -3 (Metering v6 'No tilt'):\n";
        for (float freq : testFreqs) {
            float offset = -3.0f * std::log2(freq / 50.0f);
            std::cout << "  " << (int)freq << " Hz: offset = " << std::fixed << std::setprecision(2) << offset << " dB\n";
        }
        std::cout << "\n";
        
        std::cout << "tiltOffset for tiltSlope = 0 ('+3 dB/oct'):\n";
        for (float freq : testFreqs) {
            float offset = 0.0f * std::log2(freq / 50.0f);
            std::cout << "  " << (int)freq << " Hz: offset = " << offset << " dB\n";
        }
    }

    static void testPinkNoiseComparison(double sampleRate = 44100.0)
    {
        // Simple Voss-McCartney pink noise generator
        auto generatePinkNoise = [](juce::AudioBuffer<float>& buffer, int numSamples, std::mt19937& rng) {
            std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
            for (int i = 0; i < numSamples; ++i) {
                float sum = 0.0f;
                for (int d = 0; d < 12; ++d) {
                    if (i % (1 << d) == 0) {
                        sum += dist(rng) * 0.5f;
                    }
                }
                sum -= 0.5f;
                buffer.setSample(0, i, sum);
                buffer.setSample(1, i, sum);
            }
        };

        constexpr int blockSize = 512;
        constexpr double seconds = 5.0;

        auto processor = std::make_unique<SpectrumProcessor>();
        processor->prepareToPlay(sampleRate, blockSize);
        auto editor = std::make_unique<SpectrumEditor>(*processor);

        // Configure analyzer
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

        juce::AudioBuffer<float> block(2, blockSize);
        juce::MidiBuffer midi;

        std::cout << "\n=== PINK NOISE COMPARISON ===\n";
        std::cout << "Pink noise naturally has -3 dB/oct roll-off.\n";
        std::cout << "For Metering v6 'No tilt' (tiltSlope=-3) to show pink noise flat:\n";
        std::cout << "  Measured pink noise: -3 dB/oct\n";
        std::cout << "  Tilt offset: -3 dB/oct at high freqs\n";
        std::cout << "  Displayed: -3 + (-3) = -6 dB/oct slope... WRONG!\n\n";
        std::cout << "Wait - for PINK noise to appear FLAT with 'No tilt':\n";
        std::cout << "  We need tiltOffset = +3 dB/oct at high freqs to compensate pink's -3 dB/oct\n";
        std::cout << "  So tiltSlope should be +3 for 'No tilt' to keep pink flat\n\n";
        std::cout << "But the EDITADO code has: 'No tilt' = tiltSlope = -3\n";
        std::cout << "This makes PINK noise appear to RISE at high frequencies!\n\n";

        // Test with pink noise
        std::mt19937 rng(54321);
        const double seconds_val = 3.0;
        const auto totalSamples = static_cast<std::int64_t>(seconds_val * sampleRate);

        editor->tilt.setSelectedId(1, juce::sendNotificationSync);
        editor->resetBandState();

        std::int64_t sampleIndex = 0;
        while (sampleIndex + blockSize <= totalSamples) {
            generatePinkNoise(block, blockSize, rng);
            processor->processBlock(block, midi);
            editor->timerCallback();
            sampleIndex += blockSize;
        }
        editor->timerCallback();

        std::cout << "Pink noise with 'Tilt 0 dB/oct' (tiltSlope=-3):\n";
        int freqs[] = {50, 100, 200, 20000};
        for (int freq : freqs) {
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
                std::cout << "  " << freq << " Hz: peak = " << editor->bandPeak[bandIdx] << " dB\n";
            }
        }

        // Reset
        editor->resetBandState();
        for (int i = 0; i < count; ++i) {
            editor->history[i] = 0.0f;
            editor->peakTrace[i] = -120.0f;
        }

        std::cout << "\n=== CORRECTED UNDERSTANDING ===\n";
        std::cout << "Looking at the EDITADO comment again:\n";
        std::cout << "'No tilt' = white noise base, pink noise appears flat (-3 dB/oct from pink ref)\n";
        std::cout << "This means the DISPLAY is based on white noise as reference.\n";
        std::cout << "When you see 'pink appears flat', it means pink is -3 dB/oct relative to white.\n\n";
        
        std::cout << "Actual test result shows the bandPeak values - these are the MEASURED values\n";
        std::cout << "before tiltOffset is applied in the draw function.\n";
        std::cout << "We need to verify if the stored bandPeak includes any pre-tilt.\n";
    }
};

int main()
{
    juce::ScopedJuceInitialiser_GUI init;

    std::cout << "Ultimate Reference: tilt_convention_test\n\n";

    SpectrumAnalyzerTestAccess::testWhiteNoiseTiltConvention();
    SpectrumAnalyzerTestAccess::testTiltOffsetFormula();
    SpectrumAnalyzerTestAccess::testPinkNoiseComparison();

    std::cout << "\nTest completed.\n";
    return 0;
}