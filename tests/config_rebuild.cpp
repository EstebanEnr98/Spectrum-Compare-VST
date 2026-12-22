/**
 * Config Rebuild Test (v0.29) — regresion del bug de transicion fftChannel.
 *
 * syncConfigs() corre en CADA processBlock y usa el MISMO campo de snapshot
 * (snap.fftChannel) que syncAnalyzerConfig(), pero con DOS parametros distintos
 * (rtaChannelMode vs analyzerChannelMode). Cuando difieren, cada bloque
 * reconfigura ambos objetos en ping-pong (rebuilds crecientes por bloque);
 * con los defaults iguales (ambos 0) el bug no se manifiesta.
 *
 * El test exige:
 *   1) con canales distintos, N bloques sin cambios de config NO reconstruyen
 *      ninguno de los dos (falla con el bug: +1 bloque a bloque);
 *   2) un cambio real del analyzer reconstruye SOLO el analyzer.
 */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../Source/PluginProcessor.h"
#include "../Source/Parameters.h"
#include <cassert>
#include <iostream>

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    SpectrumProcessor p;
    auto& apvts = p.getApvts();

    // RTA en "L" (indice 1 de 3) vs analyzer en "L+R" (indice 0): difieren.
    if (auto* param = apvts.getParameter (ParamIDs::rtaChannelMode))
        param->setValueNotifyingHost (0.5f);

    p.prepareToPlay (48000.0, 512);

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    buffer.clear();
    p.processBlock (buffer, midi);  // warm-up (prepare ya sincronizo)

    const int an0 = p.configRebuildsAnalyzer.load();
    const int rta0 = p.configRebuildsRta.load();

    for (int i = 0; i < 64; ++i)
    {
        buffer.clear();
        p.processBlock (buffer, midi);
    }

    // Sin cambios de config: ninguno debe reconstruir, aunque los canales difieran.
    assert (p.configRebuildsAnalyzer.load() == an0);
    assert (p.configRebuildsRta.load() == rta0);

    // Cambio real del analyzer (fftSize) -> SOLO el analyzer reconstruye.
    if (auto* param = apvts.getParameter (ParamIDs::analyzerFFTSize))
    {
        const int cur = int (std::lround (apvts.getRawParameterValue (ParamIDs::analyzerFFTSize)->load()));
        const int nxt = (cur + 1) % 5;
        param->setValueNotifyingHost (float (nxt) / 4.0f);
    }
    p.processBlock (buffer, midi);
    assert (p.configRebuildsAnalyzer.load() == an0 + 1);
    assert (p.configRebuildsRta.load() == rta0);

    std::cout << "OK config rebuild sin ping-pong con canales distintos"
              << " (analyzer=" << p.configRebuildsAnalyzer.load()
              << " rta=" << p.configRebuildsRta.load() << ")\n";
    return 0;
}
