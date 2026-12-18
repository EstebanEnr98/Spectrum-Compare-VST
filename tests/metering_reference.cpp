#include <JuceHeader.h>
#include <cstdio>

static void pump(int ms)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
    while (juce::Time::getMillisecondCounter() < end)
    {
        juce::Thread::sleep(8);
        juce::Timer::callPendingTimersSynchronously();
    }
}

static void fillTone(juce::AudioBuffer<float>& b, double sr, double freq, float amp, juce::int64 startSample)
{
    const int n = b.getNumSamples();
    const int ch = b.getNumChannels();
    for (int i = 0; i < n; ++i)
    {
        const float x = amp * (float) std::sin(2.0 * juce::MathConstants<double>::pi * freq
                                               * (double) (startSample + i) / sr);
        for (int c = 0; c < ch; ++c)
            b.setSample(c, i, x);
    }
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;

    const juce::File pluginFile(argc > 1 ? argv[1]
                                         : "C:\\Users\\locop\\Downloads\\SpectrumCompare\\Metering v6.vst3");
    if (! pluginFile.existsAsFile())
    {
        std::printf ("SKIP: plugin de referencia no encontrado: %s\n",
                     pluginFile.getFullPathName().toRawUTF8());
        return 0;
    }

    const double sr = argc > 2 ? std::atof(argv[2]) : 48000.0;
    const juce::File outPng(argc > 3 ? argv[3]
                                     : "C:\\Users\\locop\\Downloads\\SpectrumCompare\\build\\metering_reference_125hz.png");

    const double testFreq = argc > 5 ? std::atof(argv[5]) : 125.0;
    const float testAmp = argc > 6 ? (float) std::atof(argv[6]) : (float)(std::pow(10.0, -12.0 / 20.0));
    const int minBlocksStable = argc > 7 ? std::atoi(argv[7]) : 2000; // 2000 * 256 / 48000 = 10.67 s

    std::printf("PLUGIN %s\n", pluginFile.getFullPathName().toRawUTF8());
    std::fflush(stdout);

    juce::AudioPluginFormatManager fm;
    fm.addDefaultFormats();

    juce::AudioPluginFormat* vst3 = nullptr;
    for (auto* f : fm.getFormats())
    {
        std::printf("FORMAT %s\n", f->getName().toRawUTF8());
        if (f->getName().containsIgnoreCase("VST3"))
            vst3 = f;
    }
    std::fflush(stdout);

    if (vst3 == nullptr)
    {
        std::printf("NO_VST3_FORMAT\n");
        return 2;
    }

    juce::OwnedArray<juce::PluginDescription> descs;
    vst3->findAllTypesForFile(descs, pluginFile.getFullPathName());
    std::printf("TYPES %d\n", descs.size());
    for (auto* d : descs)
        std::printf("TYPE name='%s' manu='%s' ver='%s' unique='%s'\n",
                    d->name.toRawUTF8(), d->manufacturerName.toRawUTF8(),
                    d->version.toRawUTF8(), d->createIdentifierString().toRawUTF8());
    std::fflush(stdout);

    if (descs.isEmpty())
        return 3;

    juce::String err;
    std::unique_ptr<juce::AudioPluginInstance> inst(
        fm.createPluginInstance(*descs[0], sr, 256, err));
    if (inst == nullptr)
    {
        std::printf("CREATE_FAILED %s\n", err.toRawUTF8());
        return 4;
    }
    std::printf("CREATED wrapperType=%d\n", (int) inst->wrapperType);
    std::fflush(stdout);

    inst->enableAllBuses();
    inst->setRateAndBufferSizeDetails(sr, 256);
    inst->prepareToPlay(sr, 256);

    std::printf("BUSES in=%d out=%d\n", inst->getMainBusNumInputChannels(), inst->getMainBusNumOutputChannels());
    std::printf("PARAMS %d\n", inst->getParameters().size());
    for (auto* p : inst->getParameters())
    {
        const auto* withId = dynamic_cast<const juce::AudioProcessorParameterWithID*>(p);
        std::printf("PARAM idx=%d id='%s' name='%s' value=%.4f text='%s'\n",
                    p->getParameterIndex(), withId != nullptr ? withId->paramID.toRawUTF8() : "",
                    p->getName(80).toRawUTF8(), p->getValue(),
                    p->getText(p->getValue(), 80).toRawUTF8());
    }
    std::fflush(stdout);

    const int inCh = juce::jmax(1, inst->getMainBusNumInputChannels());
    const int outCh = juce::jmax(1, inst->getMainBusNumOutputChannels());
    const int ch = juce::jmax(inCh, outCh);
    juce::AudioBuffer<float> buf(ch, 256);
    juce::MidiBuffer midi;

    juce::int64 pos = 0;

    // Estabilizar SIN editor primero (para compatibilidad con captura anterior)
    float inputPeak = 0.0f;
    for (int block = 0; block < minBlocksStable; ++block)
    {
        buf.clear();
        fillTone(buf, sr, testFreq, testAmp, pos);
        pos += 256;
        inputPeak = juce::jmax(inputPeak, buf.getMagnitude(0, 0, 256));
        inst->processBlock(buf, midi);
    }
    std::printf("STABLE after %d blocks, input peak=%.6f (%.2f dBFS)\n", minBlocksStable,
                inputPeak, 20.0 * std::log10((double) juce::jmax(1.0e-9f, inputPeak)));
    std::fflush(stdout);

    if (auto* ed = inst->createEditorIfNeeded())
    {
        if (ed->getWidth() <= 0 || ed->getHeight() <= 0)
            ed->setSize(1000, 700);
        ed->addToDesktop(0);
        ed->setVisible(true);
        ed->toFront(true);
        ed->setTopLeftPosition(40, 40);
        if (auto* peer = ed->getPeer())
            peer->setTitle("METERING_REF");
        std::printf("EDITOR %dx%d\n", ed->getWidth(), ed->getHeight());
        std::fflush(stdout);

        // Fase de procesamiento continuo mientras la UI se actualiza durante ~10s (para que FFT acumule historia)
        int uiBlocks = (int)(sr / 256 * 10.0);
        for (int block = 0; block < uiBlocks; ++block)
        {
            buf.clear();
            fillTone(buf, sr, testFreq, testAmp, pos);
            pos += 256;
            inst->processBlock(buf, midi);
            if ((block % 8) == 7)
                pump(16);
        }
        std::printf("UI_PROCESSED %d blocks\n", uiBlocks);
        std::fflush(stdout);

        ed->repaint();
        pump(800);

        std::printf("CAPTURE_TIME_MS %lld\n", (long long) juce::Time::currentTimeMillis());
        std::fflush(stdout);

        auto img = ed->createComponentSnapshot(ed->getLocalBounds());
        outPng.deleteFile();
        std::unique_ptr<juce::FileOutputStream> os(outPng.createOutputStream());
        juce::PNGImageFormat png;
        if (os != nullptr && png.writeImageToStream(img, *os))
            std::printf("SNAPSHOT %s %dx%d\n", outPng.getFullPathName().toRawUTF8(), img.getWidth(), img.getHeight());
        else
            std::printf("SNAPSHOT_FAILED\n");
        std::fflush(stdout);

        const int holdMs = argc > 4 ? std::atoi(argv[4]) : 0;
        if (holdMs > 0)
        {
            std::printf("HOLDING %d ms\n", holdMs);
            std::fflush(stdout);
            const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) holdMs;
            int holdBlock = 0;
            while (juce::Time::getMillisecondCounter() < end)
            {
                buf.clear();
                fillTone(buf, sr, testFreq, testAmp, pos);
                pos += 256;
                inst->processBlock(buf, midi);
                pump(16);
                if ((holdBlock % 16) == 15)
                    ed->repaint();
                ++holdBlock;
            }
        }
    }
    else
    {
        std::printf("NO_EDITOR\n");
        std::fflush(stdout);
    }

    inst->releaseResources();
    inst.reset();
    std::printf("DONE\n");
    return 0;
}
