/**
 * Config Dump Test - Standalone
 * Ejecuta: test_config_dump.exe
 * Muestra la config FFT exacta que usa el plugin al iniciar
 */

#include <juce_core/juce_core.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <iostream>
#include <iomanip>
#include "../Source/PluginProcessor.h"
#include "../Source/Parameters.h"

int main() {
    std::cout << "\n=====================================================\n";
    std::cout << "  UltimateReference v0.2.0 - Config Dump Test\n";
    std::cout << "=====================================================\n\n";

    // Crear processor
    SpectrumProcessor processor;
    
    // Simular prepareToPlay (48kHz, 512 samples)
    const double sampleRate = 48000.0;
    const int blockSize = 512;
    
    std::cout << "Inicializando processor a " << sampleRate << " Hz...\n";
    processor.prepareToPlay(sampleRate, blockSize);
    
    // Forzar sync con forceRebuild=true para ver config inicial
    // (accedemos al método privado via reflexión o llamando prepareToPlay que lo llama)
    // El prepareToPlay ya llama syncAnalyzerConfig internamente
    
    // Leer parámetros actuales
    auto& apvts = processor.getApvts();
    
    auto getParam = [&](const char* id) -> float {
        if (auto* p = apvts.getRawParameterValue(id)) return p->load();
        return 0.0f;
    };
    
    auto getChoice = [&](const char* id) -> int {
        return int(std::lround(getParam(id)));
    };
    
    auto getBool = [&](const char* id) -> bool {
        return getParam(id) > 0.5f;
    };
    
    std::cout << "\n========== PARÁMETROS ACTUALES ==========\n";
    
    // FFT Settings
    int fftSizeIdx = getChoice(ParamIDs::analyzerFFTSize);
    int fftSize = 1024 << juce::jlimit(0, 4, fftSizeIdx);
    std::cout << "FFT Size:        " << fftSize << " (idx=" << fftSizeIdx << ")\n";
    
    int overlapIdx = getChoice(ParamIDs::analyzerFFTOverlap);
    int overlap = 2 << juce::jlimit(0, 3, overlapIdx);
    std::cout << "Overlap:         " << overlap << "x (idx=" << overlapIdx << ")\n";
    
    int windowIdx = getChoice(ParamIDs::analyzerFFTWindow);
    const char* windows[] = {"Hann", "Hamming", "Blackman-Harris", "Flat Top", "None"};
    std::cout << "Window:          " << windows[juce::jlimit(0, 4, windowIdx)] << " (idx=" << windowIdx << ")\n";
    
    int channelIdx = getChoice(ParamIDs::analyzerChannelMode);
    const char* channels[] = {"L+R", "L", "R", "Side (L-R)"};
    std::cout << "Channel Mode:    " << channels[juce::jlimit(0, 3, channelIdx)] << " (idx=" << channelIdx << ")\n";
    
    int barsIdx = getChoice(ParamIDs::analyzerNumBars);
    int numBars = 3 << juce::jlimit(0, 2, barsIdx);
    std::cout << "Bars/octave:     " << numBars << " (idx=" << barsIdx << ")\n";
    
    int timeMode = getChoice(ParamIDs::analyzerTimeMode);
    const char* timeModes[] = {"Fast", "Medium", "Slow"};
    float attackMs = (timeMode == 0) ? 60.0f : (timeMode == 1) ? 20.0f : 5.0f;
    std::cout << "Time Mode:       " << timeModes[juce::jlimit(0, 2, timeMode)] << " -> Attack=" << attackMs << "ms\n";
    
    int displayMode = getChoice(ParamIDs::analyzerDisplayMode);
    const char* displays[] = {"Logic", "T-Racks"};
    std::cout << "Display Mode:    " << displays[juce::jlimit(0, 1, displayMode)] << "\n";
    
    float averaging = getParam(ParamIDs::analyzerAveraging);
    std::cout << "Averaging:       " << averaging << " ms\n";
    
    float release = getParam(ParamIDs::analyzerRelease);
    std::cout << "Release:         " << release << " ms\n";
    
    bool storePeak = getBool(ParamIDs::analyzerStorePeak);
    std::cout << "Store Peak:      " << (storePeak ? "ON" : "OFF") << "\n";
    
    int fftTiltIdx = getChoice(ParamIDs::analyzerTilt);
    float tilts[] = {0.0f, 3.0f, 4.5f, 6.0f, 9.0f};
    std::cout << "Tilt:            " << tilts[juce::jlimit(0, 4, fftTiltIdx)] << " dB/oct\n";
    
    // Hold
    int holdIdx = getChoice(ParamIDs::analyzerHold);
    const char* holds[] = {"Off", "1s", "2s", "3s", "10s", "Infinite"};
    std::cout << "Hold:            " << holds[juce::jlimit(0, 5, holdIdx)] << "\n";
    
    // Spectrogram
    bool specEnabled = getBool(ParamIDs::spectrogramEnabled);
    std::cout << "\nSpectrogram:     " << (specEnabled ? "ON" : "OFF") << "\n";
    
    // RTA
    bool rtaEnabled = getBool(ParamIDs::rtaEnabled);
    std::cout << "RTA:             " << (rtaEnabled ? "ON" : "OFF") << "\n";
    
    // Comparación con MeteringClone
    std::cout << "\n========== COMPARACIÓN CON METERINGCLONE ==========\n";
    bool ok = true;
    
    auto check = [&](const char* name, int actual, int expected) {
        bool match = actual == expected;
        std::cout << (match ? "✅ " : "❌ ") << name << ": actual=" << actual << " esperado=" << expected << "\n";
        if (!match) ok = false;
    };
    
    auto checkF = [&](const char* name, float actual, float expected, float tol = 0.01f) {
        bool match = std::abs(actual - expected) <= tol;
        std::cout << (match ? "✅ " : "❌ ") << name << ": actual=" << actual << " esperado=" << expected << "\n";
        if (!match) ok = false;
    };
    
    check("FFT Size (idx)", fftSizeIdx, 1);           // 4096
    check("Overlap (idx)", overlapIdx, 1);            // 4x
    check("Window (idx)", windowIdx, 0);              // Hann
    check("Channel (idx)", channelIdx, 0);            // L+R
    check("Bars (idx)", barsIdx, 1);                  // 6/oct
    check("Time Mode (idx)", timeMode, 1);            // Medium
    check("Store Peak", storePeak ? 1 : 0, 0);        // false
    checkF("Averaging", averaging, 0.0f);             // 0
    checkF("Release", release, 1000.0f);              // 1000ms
    
    std::cout << "\n========== RESULTADO ==========\n";
    if (ok) {
        std::cout << "✅ CONFIG IDÉNTICA A METERINGCLONE\n";
    } else {
        std::cout << "❌ DIFERENCIAS DETECTADAS - Revisa los parámetros\n";
    }
    std::cout << "===========================================\n\n";
    
    // Instrucciones
    std::cout << "Para cambiar parámetros en FL Studio:\n";
    std::cout << "1. Abre el plugin → botón ⚙️ (Settings)\n";
    std::cout << "2. Grupo 'Analyzer' → ajusta FFT Overlap, Release, Store Peak, etc.\n";
    std::cout << "3. Los cambios se guardan en el proyecto/preset\n\n";
    
    return ok ? 0 : 1;
}
