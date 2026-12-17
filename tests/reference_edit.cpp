#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#ifdef NDEBUG
 #undef NDEBUG
#endif
#include <cassert>
#include <cmath>
#include <iostream>

#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/ReferencePanel.h"

namespace
{
    class FakePlayHead : public juce::AudioPlayHead
    {
    public:
        double timeSeconds = 2.0;
        bool playing = true;

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setTimeInSeconds (timeSeconds);
            info.setIsPlaying (playing);
            info.setBpm (120.0);
            info.setPpqPosition (timeSeconds * 2.0);
            return info;
        }
    };

    juce::File makeConstantReference()
    {
        auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                        .getNonexistentChildFile ("spectrum_ref_edit", ".wav", false);

        juce::WavAudioFormat format;
        std::unique_ptr<juce::FileOutputStream> stream (file.createOutputStream());
        assert (stream != nullptr);

        std::unique_ptr<juce::AudioFormatWriter> writer (
            format.createWriterFor (stream.get(), 48000.0, 2, 24, {}, 0));
        assert (writer != nullptr);
        stream.release(); // writer owns the stream now

        juce::AudioBuffer<float> buffer (2, 48000);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < buffer.getNumSamples(); ++i)
                buffer.setSample (ch, i, 0.25f);

        assert (writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples()));
        writer.reset();
        return file;
    }

    // Two-second 1 kHz tone: first second quiet (0.05), second second loud
    // (0.5). Gives a clear difference between the region and full-song LUFS.
    juce::File makeTwoLevelToneReference()
    {
        auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                        .getNonexistentChildFile ("spectrum_ref_tones", ".wav", false);

        juce::WavAudioFormat format;
        std::unique_ptr<juce::FileOutputStream> stream (file.createOutputStream());
        assert (stream != nullptr);

        std::unique_ptr<juce::AudioFormatWriter> writer (
            format.createWriterFor (stream.get(), 48000.0, 2, 24, {}, 0));
        assert (writer != nullptr);
        stream.release();

        const int numSamples = 48000 * 2;
        juce::AudioBuffer<float> buffer (2, numSamples);
        for (int i = 0; i < numSamples; ++i)
        {
            const float amp = i < 48000 ? 0.05f : 0.5f;
            const float s = amp * std::sin (2.0f * juce::MathConstants<float>::pi
                                            * 1000.0f * float (i) / 48000.0f);
            buffer.setSample (0, i, s);
            buffer.setSample (1, i, s);
        }

        assert (writer->writeFromAudioSampleBuffer (buffer, 0, numSamples));
        writer.reset();
        return file;
    }
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;

    const auto file = makeConstantReference();
    assert (file.existsAsFile());

    auto p = std::make_unique<SpectrumProcessor>();
    p->prepareToPlay (48000.0, 512);

    juce::String error;
    assert (p->loadReference (file, error));
    assert (p->referenceCount() == 1);
    assert (std::abs (p->referenceDuration() - 1.0) < 0.01);
    assert (p->activeReferenceName().isNotEmpty());

    // Region + loop: the playhead must stay inside the chosen part.
    p->setReferenceRegion (0.1, 0.3);
    p->setReferenceLoop (true);
    p->setReferencePlaying (true);
    p->setReferenceSync (false);
    p->audition.store (false);
    p->setReferenceOverlap (false);

    // Cues snap to the beat grid. Explicit tempo wins; 0 means host tempo or
    // the 120 BPM fallback when no host tempo is available.
    p->setReferenceBpm (120.0);
    assert (std::abs (p->referenceBpm() - 120.0) < 1.0e-6);
    assert (std::abs (p->quantizeReferenceTime (0.37) - 0.5) < 1.0e-6);
    assert (std::abs (p->quantizeReferenceTime (1.24) - 1.0) < 1.0e-6);
    p->setReferenceBpm (0.0);
    assert (std::abs (p->referenceBpm() - 120.0) < 1.0e-6);
    p->setReferenceBpm (128.0);

    juce::MidiBuffer midi;
    juce::AudioBuffer<float> block (2, 512);

    for (int i = 0; i < 120; ++i)
    {
        block.clear();
        p->processBlock (block, midi);
    }

    double pos = p->referencePosition();
    assert (pos >= 0.099 && pos <= 0.301);

    // Metric AB keeps five fixed cue slots: adding a cue fills the first free
    // slot and never renumbers the bank.
    p->addReferenceCue (0.25, "A");
    p->addReferenceCue (0.15, "B");
    assert (p->referenceCueCount() == 2);
    assert (std::abs (p->referenceCueTime (0) - 0.25) < 1.0e-6);
    assert (p->referenceCueName (0) == "A");
    assert (std::abs (p->referenceCueTime (1) - 0.15) < 1.0e-6);
    assert (p->referenceCueName (1) == "B");
    p->removeReferenceCue (0);
    assert (p->referenceCueCount() == 1);
    assert (p->referenceCueName (1) == "B");
    p->renameReferenceCue (1, "Hook");
    assert (p->referenceCueName (1) == "Hook");
    p->renameReferenceCue (1, "B");
    assert (p->referenceCueName (1) == "B");

    // Metric AB style cue slots: per-cue loop frame and selection.
    p->clearReferenceCues();
    p->addReferenceCue (0.10, "Cue 1");
    p->addReferenceCue (0.20, "Cue 2");
    p->addReferenceCue (0.30, "Cue 3");
    assert (p->referenceCueCount() == 3);

    p->setReferenceCueLoopEnd (0, 0.18);
    p->setReferenceCueLoopEnabled (0, true);
    assert (std::abs (p->referenceCueLoopEnd (0) - 0.18) < 1.0e-6);
    assert (p->referenceCueLoopEnabled (0));

    p->selectReferenceCue (0, false);
    assert (p->referenceSelectedCue() == 0);
    assert (std::abs (p->referenceRegionStart() - 0.10) < 1.0e-6);
    assert (std::abs (p->referenceRegionEnd() - 0.18) < 1.0e-6);
    assert (p->isReferenceLoop());

    p->setReferencePlaybackMode (SpectrumProcessor::RefPlaybackMode::Manual);
    p->setReferencePlaying (true);
    for (int i = 0; i < 60; ++i)
    {
        block.clear();
        p->processBlock (block, midi);
    }
    pos = p->referencePosition();
    assert (pos >= 0.099 && pos <= 0.181);

    // Cue navigation and the five-slot limit.
    p->selectAdjacentReferenceCue (1);
    assert (p->referenceSelectedCue() == 1);
    p->selectAdjacentReferenceCue (-1);
    assert (p->referenceSelectedCue() == 0);

    // Free loops (loop lane / reference menu) deselect the cue without
    // deleting it, so loop editing never creates or moves a cue.
    p->clearReferenceCueSelection();
    assert (p->referenceSelectedCue() == -1);
    assert (p->referenceCueCount() == 3);
    p->selectReferenceCue (0, false);
    assert (p->referenceSelectedCue() == 0);

    p->addReferenceCue (0.40, "Cue 4");
    p->addReferenceCue (0.50, "Cue 5");
    p->addReferenceCue (0.60, "Cue 6");
    assert (p->referenceCueCount() == SpectrumProcessor::maxReferenceCues);

    // Overlap adds the reference to the dry output at the chosen gain.
    p->setReferenceRegion (0.0, 1.0);
    p->setReferenceLoop (true);
    p->setReferencePlaying (true);
    p->setReferencePosition (0.2);
    p->setReferenceOverlap (true);
    p->setReferenceOverlapGain (0.5f);

    block.clear();
    p->processBlock (block, midi);
    assert (std::abs (block.getSample (0, 100) - 0.125f) < 0.01f);
    assert (std::abs (block.getSample (1, 100) - 0.125f) < 0.01f);

    // A/B replaces the output with the reference.
    p->setReferenceOverlap (false);
    p->audition.store (true);
    block.clear();
    p->processBlock (block, midi);
    assert (std::abs (block.getSample (0, 100) - 0.25f) < 0.01f);
    p->audition.store (false);

    // Sync follows the host transport with the user offset.
    FakePlayHead playHead;
    playHead.timeSeconds = 2.0;
    playHead.playing = true;
    p->setPlayHead (&playHead);
    p->setReferenceSync (true);
    p->setReferenceSyncOffset (0.5);
    p->setReferenceLoop (true);
    p->setReferenceRegion (0.0, 1.0);

    block.clear();
    p->processBlock (block, midi);
    const double synced = p->referencePosition();
    assert (synced > 0.45 && synced < 0.56);

    // If the host is parked, sync holds the reference at the same point.
    playHead.playing = false;
    const double before = p->referencePosition();
    block.clear();
    p->processBlock (block, midi);
    assert (std::abs (p->referencePosition() - before) < 1.0e-6);

    // Manual playback follows the DAW transport: pausing the host pauses the
    // internal reference, and playing again resumes it by itself.
    p->setReferencePlaybackMode (SpectrumProcessor::RefPlaybackMode::Manual);
    p->setReferenceLoop (true);
    p->setReferenceRegion (0.0, 1.0);
    p->setReferencePlaying (true);
    playHead.playing = true;
    block.clear();
    p->processBlock (block, midi);
    assert (p->isReferencePlaying());

    playHead.playing = false;
    block.clear();
    p->processBlock (block, midi);
    assert (! p->isReferencePlaying());

    // The internal reference is really silent while the DAW is paused.
    p->audition.store (true);
    block.clear();
    p->processBlock (block, midi);
    assert (std::abs (block.getSample (0, 100)) < 1.0e-6f);
    p->audition.store (false);

    playHead.playing = true;
    block.clear();
    p->processBlock (block, midi);
    assert (p->isReferencePlaying());

    p->setPlayHead (nullptr);

    // Persistence: region, cues (with loop frame) and playback mode survive.
    p->setReferencePlaybackMode (SpectrumProcessor::RefPlaybackMode::Sync);
    p->clearReferenceCues();
    p->addReferenceCue (0.22, "Round");
    p->setReferenceCueLoopEnd (0, 0.28);
    p->setReferenceCueLoopEnabled (0, true);
    p->selectReferenceCue (0, false);
    p->setReferenceRegion (0.1, 0.3);

    juce::MemoryBlock state;
    p->getStateInformation (state);

    auto q = std::make_unique<SpectrumProcessor>();
    q->prepareToPlay (48000.0, 512);
    q->setStateInformation (state.getData(), int (state.getSize()));
    assert (q->referenceCount() == 1);
    assert (std::abs (q->referenceRegionStart() - 0.1) < 0.01);
    assert (std::abs (q->referenceRegionEnd() - 0.3) < 0.01);
    assert (q->referenceCueCount() == 1);
    assert (q->referenceCueName (0) == "Round");
    assert (std::abs (q->referenceCueTime (0) - 0.22) < 0.01);
    assert (std::abs (q->referenceCueLoopEnd (0) - 0.28) < 0.01);
    assert (q->referenceCueLoopEnabled (0));
    assert (q->referencePlaybackMode() == SpectrumProcessor::RefPlaybackMode::Sync);
    assert (std::abs (q->referenceBpm() - 128.0) < 1.0e-6);

    // BluPrint style slots: explicit slot index, holes, switching, loop points,
    // per-reference trim and persistence with empty slots preserved.
    {
        juce::String slotError;
        assert (p->loadReferenceIntoSlot (file, 3, slotError));
        assert (p->referenceCount() == 4);
        assert (p->referenceName (1).isEmpty());
        assert (p->referenceName (2).isEmpty());
        assert (p->referenceName (3).isNotEmpty());
        assert (p->activeReferenceIndex() == 3);

        p->selectReference (0);
        assert (p->activeReferenceIndex() == 0);
        p->selectNextReference (1);
        assert (p->activeReferenceIndex() == 3);

        p->setReferenceRegion (0.2, 0.6);
        p->storeReferenceLoopPoint (0);
        assert (p->referenceLoopPointSet (0));
        assert (std::abs (p->referenceLoopPointStart (0) - 0.2) < 0.01);
        p->setReferenceRegion (0.0, 0.1);
        p->applyReferenceLoopPoint (0);
        assert (std::abs (p->referenceRegionStart() - 0.2) < 0.01);
        assert (p->referenceActiveLoopPoint() == 0);
        p->clearReferenceLoopPoint (0);
        assert (! p->referenceLoopPointSet (0));

        p->storeReferenceLoopPoint (1);
        p->setReferenceGainDb (-6.0f, 3);
        assert (std::abs (p->referenceGainDb (3) + 6.0f) < 0.01f);
        assert (std::abs (p->referenceGainDb() + 6.0f) < 0.01f);

        juce::MemoryBlock slotState;
        p->getStateInformation (slotState);

        auto r = std::make_unique<SpectrumProcessor>();
        r->prepareToPlay (48000.0, 512);
        r->setStateInformation (slotState.getData(), int (slotState.getSize()));
        assert (r->referenceCount() == 4);
        assert (r->referenceName (3).isNotEmpty());
        assert (std::abs (r->referenceGainDb (3) + 6.0f) < 0.01f);
        assert (r->referenceLoopPointSet (1));
        assert (std::abs (r->referenceLoopPointStart (1) - 0.2) < 0.01);

        assert (p->removeReference (3));
        assert (p->referenceCount() == 4);
        assert (p->referenceName (3).isEmpty());
        assert (p->activeReferenceIndex() == 0);
    }

    // Loudness Match: the reference is measured with Integrated LUFS over the
    // marked region. With no marked region it falls back to the complete file.
    {
        const auto toneFile = makeTwoLevelToneReference();

        SpectrumProcessor m;
        m.prepareToPlay (48000.0, 512);
        juce::String toneError;
        assert (m.loadReference (toneFile, toneError));

        m.setReferenceRegion (0.0, 2.0);
        const float fullLufs = m.referenceRegionLufs();
        m.setReferenceRegion (0.05, 0.95);           // quiet first half
        const float quietLufs = m.referenceRegionLufs();

        assert (std::isfinite (fullLufs) && fullLufs > -60.0f);
        assert (std::isfinite (quietLufs) && quietLufs > -60.0f);
        assert (quietLufs < fullLufs - 10.0f);

        // A cue loop over the same zone must produce the same Match level.
        m.addReferenceCue (0.05, "Quiet half");
        m.setReferenceCueLoopEnd (0, 0.95);
        m.setReferenceCueLoopEnabled (0, true);
        m.selectReferenceCue (0, false);
        assert (std::abs (m.referenceRegionLufs() - quietLufs) < 0.2f);

        // Feed a steady 1 kHz mix so the session Integrated LUFS is available.
        juce::MidiBuffer mixMidi;
        juce::AudioBuffer<float> mix (2, 512);
        for (int blk = 0; blk < 100; ++blk)
        {
            for (int i = 0; i < mix.getNumSamples(); ++i)
            {
                const float s = 0.25f
                    * std::sin (2.0f * juce::MathConstants<float>::pi
                                * 1000.0f * float (i) / 48000.0f);
                mix.setSample (0, i, s);
                mix.setSample (1, i, s);
            }
            m.processBlock (mix, mixMidi);
        }
        assert (std::isfinite (m.mixIntegratedLufs()) && m.mixIntegratedLufs() > -40.0f);

        auto clampGain = [] (float value) { return juce::jlimit (-18.0f, 18.0f, value); };

        m.setReferenceRegion (0.05, 0.95);
        assert (m.matchReferenceLevel (SpectrumProcessor::LoudnessMatchMode::ToA));
        const float expectedRegion = clampGain (m.mixIntegratedLufs() - quietLufs);
        assert (std::abs (m.referenceGainDb() - expectedRegion) < 0.2f);

        // Covering the whole track uses the cached full-song Integrated LUFS.
        m.setReferenceRegion (0.0, 2.0);
        assert (m.matchReferenceLevel (SpectrumProcessor::LoudnessMatchMode::ToA));
        const float expectedFull = clampGain (m.mixIntegratedLufs() - fullLufs);
        assert (std::abs (m.referenceGainDb() - expectedFull) < 0.2f);
    }

    // Graph link state persists with the UI state.
    {
        auto visSrc = std::make_unique<SpectrumProcessor>();
        visSrc->prepareToPlay (48000.0, 512);
        visSrc->setUiSetting ("graphLinkEnabled", false);

        juce::MemoryBlock visibilityState;
        visSrc->getStateInformation (visibilityState);

        auto v = std::make_unique<SpectrumProcessor>();
        v->prepareToPlay (48000.0, 512);
        v->setStateInformation (visibilityState.getData(), int (visibilityState.getSize()));
        assert (! bool (v->getUiSetting ("graphLinkEnabled", true)));
    }

    // The pane and range chooser must paint with a real reference loaded.
    // Push a short tone through the mix first so the level readout is real.
    {
        juce::MidiBuffer slotMidi;
        juce::AudioBuffer<float> slotTone (2, 512);
        for (int i = 0; i < 512; ++i)
        {
            const float s = 0.25f * std::sin (2.0f * juce::MathConstants<float>::pi * 1000.0f
                                              * float (i) / 48000.0f);
            slotTone.setSample (0, i, s);
            slotTone.setSample (1, i, s);
        }
        for (int i = 0; i < 40; ++i)
            p->processBlock (slotTone, slotMidi);
    }

    ReferencePanel panel (*p);
    panel.setSize (1080, 560);
    panel.refreshFromProcessor();
    for (int i = 0; i < 4; ++i)
    {
        juce::Thread::sleep (40);
        juce::Timer::callPendingTimersSynchronously();
    }
    auto paneImage = panel.createComponentSnapshot (panel.getLocalBounds());
    assert (paneImage.isValid());

    // Zoom / navigation: the view stays inside the track, fit restores the
    // whole file and the zoomed view keeps the loop region visible.
    {
        ReferenceWaveform wf (*p);
        wf.setSize (900, 300);
        wf.refresh();

        const double fullStart = wf.visibleStart();
        const double fullEnd = wf.visibleEnd();
        assert (fullEnd > fullStart);

        wf.zoomAt (0.5, (fullStart + fullEnd) * 0.5);
        assert (wf.zoomFactor() > 1.5);
        assert (wf.visibleStart() >= fullStart - 1.0e-6);
        assert (wf.visibleEnd() <= fullEnd + 1.0e-6);

        wf.setViewRange (-2.0, 999.0);
        assert (wf.visibleStart() >= -1.0e-6);
        assert (wf.visibleEnd() <= p->referenceDuration() + 1.0e-6);

        wf.fitAll();
        assert (std::abs (wf.visibleStart() - fullStart) < 1.0e-6);
        assert (std::abs (wf.visibleEnd() - fullEnd) < 1.0e-6);

        wf.setViewRange (0.2, 0.4);
        assert (std::abs (wf.visibleStart() - 0.2) < 1.0e-6);
        assert (std::abs (wf.visibleEnd() - 0.4) < 1.0e-6);

        const double regionStart = p->referenceRegionStart();
        const double regionEnd = p->referenceRegionEnd();
        wf.zoomToRegion();
        assert (wf.visibleStart() <= regionStart + 1.0e-6);
        assert (wf.visibleEnd() >= regionEnd - 1.0e-6);
    }

    ReferenceRangePanel range (*p);
    range.setSize (760, 350);
    range.refresh();
    auto rangeImage = range.createComponentSnapshot (range.getLocalBounds());
    assert (rangeImage.isValid());

    // Full editor with the reference loaded and real audio pushed through the
    // RTA path, so the mix and reference bar engines both have data.
    juce::AudioBuffer<float> tone (2, 512);
    for (int i = 0; i < 512; ++i)
    {
        const float s = 0.25f * std::sin (2.0f * juce::MathConstants<float>::pi * 1000.0f
                                          * float (i) / 48000.0f);
        tone.setSample (0, i, s);
        tone.setSample (1, i, s);
    }
    for (int i = 0; i < 40; ++i)
        q->processBlock (tone, midi);
    for (int i = 0; i < 4; ++i)
    {
        juce::Thread::sleep (40);
        juce::Timer::callPendingTimersSynchronously();
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor (q->createEditor());
    editor->setSize (1040, 780);
    for (int i = 0; i < 8; ++i)
    {
        juce::Thread::sleep (40);
        juce::Timer::callPendingTimersSynchronously();
    }
    auto editorImage = editor->createComponentSnapshot (editor->getLocalBounds());
    assert (editorImage.isValid());

    // Write snapshots for manual QA.
    auto snapshotDir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                           .getChildFile ("opencode");
    snapshotDir.createDirectory();
    auto save = [&snapshotDir] (const juce::Image& image, const juce::String& name)
    {
        auto target = snapshotDir.getChildFile (name);
        target.deleteFile();
        auto out = target.createOutputStream();
        if (out != nullptr)
        {
            juce::PNGImageFormat png;
            png.writeImageToStream (image, *out);
        }
    };
    save (paneImage, "spectrum_ref_panel_v5.png");
    save (rangeImage, "spectrum_ref_range_v5.png");
    save (editorImage, "spectrum_ref_editor_v5.png");

    // No dedicated band buttons remain on the front panel: solo-band audition
    // is keyboard driven (1-9 and 0 isolate, Escape leaves), while the band
    // view setting stays available from the settings menu.
    {
        for (auto* child : editor->getChildren())
            if (auto* b = dynamic_cast<juce::TextButton*> (child))
            {
                assert (b->getButtonText() != "Vista bandas");
                assert (b->getButtonText() != "Solo banda");
            }

        auto* ed = dynamic_cast<SpectrumEditor*> (editor.get());
        assert (ed != nullptr);
        assert (! bool (q->getUiSetting ("bandViewEnabled", false)));

        assert (ed->keyPressed (juce::KeyPress (static_cast<int> ('1'))));
        assert (q->bandAuditionMode() == 1);
        assert (std::abs (q->bandAuditionLow() - 20.0f) < 1.0f);
        assert (std::abs (q->bandAuditionHigh() - 60.0f) < 1.0f);

        assert (ed->keyPressed (juce::KeyPress (static_cast<int> ('0'))));
        assert (q->bandAuditionMode() == 1);
        assert (std::abs (q->bandAuditionLow() - 12000.0f) < 1.0f);
        assert (std::abs (q->bandAuditionHigh() - 20000.0f) < 1.0f);

        assert (ed->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
        assert (q->bandAuditionMode() == 0);

        q->setUiSetting ("bandViewEnabled", true);
        assert (bool (q->getUiSetting ("bandViewEnabled", false)));
        q->setUiSetting ("bandViewEnabled", false);
    }

    // TDR Prism-style presentation: plot styles (Fill / Half Fill / XRay),
    // spectral smoothing including the Human ERB kernel, and the five RMS
    // detection timings. The Peak/FFT path keeps working untouched.
    {
        juce::ComboBox* modeBox = nullptr;
        juce::ComboBox* styleBox = nullptr;
        juce::ComboBox* smoothBox = nullptr;
        auto hasItem = [] (juce::ComboBox* c, const juce::String& text)
        {
            for (int i = 0; i < c->getNumItems(); ++i)
                if (c->getItemText (i) == text) return true;
            return false;
        };
        for (auto* child : editor->getChildren())
            if (auto* c = dynamic_cast<juce::ComboBox*> (child))
            {
                if (hasItem (c, "RMS Infinite")) modeBox = c;
                if (hasItem (c, "Half Fill")) styleBox = c;
                if (hasItem (c, "Humano (ERB)")) smoothBox = c;
            }

        assert (modeBox != nullptr && styleBox != nullptr && smoothBox != nullptr);
        assert (modeBox->indexOfItemId (6) >= 0);   // RMS Gentle
        assert (modeBox->indexOfItemId (7) >= 0);   // RMS Infinite
        assert (styleBox->getNumItems() == 5);
        assert (smoothBox->getNumItems() == 6);

        styleBox->setSelectedId (3, juce::sendNotificationSync);   // Fill
        assert (int (q->getUiSetting ("style", 0)) == 3);
        for (int i = 0; i < 3; ++i)
        {
            juce::Thread::sleep (40);
            juce::Timer::callPendingTimersSynchronously();
        }
        auto fillImage = editor->createComponentSnapshot (editor->getLocalBounds());
        assert (fillImage.isValid());
        save (fillImage, "spectrum_ref_fill_v5.png");

        styleBox->setSelectedId (4, juce::sendNotificationSync);   // Half Fill
        assert (int (q->getUiSetting ("style", 0)) == 4);
        styleBox->setSelectedId (1, juce::sendNotificationSync);   // Barras

        smoothBox->setSelectedId (6, juce::sendNotificationSync);  // Human ERB
        assert (int (q->getUiSetting ("smoothing", 0)) == 6);
        smoothBox->setSelectedId (1, juce::sendNotificationSync);

        modeBox->setSelectedId (7, juce::sendNotificationSync);    // RMS Infinite
        assert (int (q->getUiSetting ("mode", 0)) == 7);
        modeBox->setSelectedId (3, juce::sendNotificationSync);    // back to Peak
    }

    // The chain link icon next to the A/B button controls graph overlay:
    // linked draws both curves, unlinked draws only the selected A or B side.
    {
        GraphActionButton* link = nullptr;
        ABButton* abButton = nullptr;
        for (auto* child : editor->getChildren())
        {
            if (auto* b = dynamic_cast<GraphActionButton*> (child))
                if (b->getTitle() == "Overlay")
                    link = b;
            if (auto* b = dynamic_cast<ABButton*> (child))
                abButton = b;
        }

        assert (link != nullptr && abButton != nullptr);
        assert (link->getToggleState());
        assert (bool (q->getUiSetting ("mixGraphEnabled", true)));
        assert (bool (q->getUiSetting ("referenceGraphEnabled", true)));

        // Unlinked with A selected: only the mix graph remains.
        link->onClick();
        assert (! link->getToggleState());
        assert (! bool (q->getUiSetting ("graphLinkEnabled", true)));
        assert (bool (q->getUiSetting ("mixGraphEnabled", true)));
        assert (! bool (q->getUiSetting ("referenceGraphEnabled", true)));

        // Unlinked with B selected: only the reference graph remains.
        abButton->onClick();
        assert (bool (q->getUiSetting ("referenceGraphEnabled", true)));
        assert (! bool (q->getUiSetting ("mixGraphEnabled", true)));

        // Linked again: both curves overlay regardless of the selected side.
        link->onClick();
        assert (bool (q->getUiSetting ("mixGraphEnabled", true)));
        assert (bool (q->getUiSetting ("referenceGraphEnabled", true)));

        // Painting a single graph must still render safely.
        link->onClick();
        auto singleImage = editor->createComponentSnapshot (editor->getLocalBounds());
        assert (singleImage.isValid());
        save (singleImage, "spectrum_ref_editor_v5_single.png");
        link->onClick();
    }

    // Band view: off by default, toggled through uiSettings, painted with a
    // real reference, and persisted across instances.
    {
        assert (! bool (q->getUiSetting ("bandViewEnabled", false)));
        q->setUiSetting ("bandViewEnabled", true);
        for (int i = 0; i < 4; ++i)
        {
            juce::Thread::sleep (40);
            juce::Timer::callPendingTimersSynchronously();
        }
        auto bandImage = editor->createComponentSnapshot (editor->getLocalBounds());
        assert (bandImage.isValid());
        save (bandImage, "spectrum_ref_editor_v5_bands.png");

        juce::MemoryBlock bandState;
        q->getStateInformation (bandState);
        auto bandCopy = std::make_unique<SpectrumProcessor>();
        bandCopy->prepareToPlay (48000.0, 512);
        bandCopy->setStateInformation (bandState.getData(), int (bandState.getSize()));
        assert (bool (bandCopy->getUiSetting ("bandViewEnabled", false)));

        q->setUiSetting ("bandViewEnabled", false);
        for (int i = 0; i < 2; ++i)
        {
            juce::Thread::sleep (40);
            juce::Timer::callPendingTimersSynchronously();
        }
    }

    // ---- Reference fingerprint ------------------------------------------
    {
        const auto tone = makeTwoLevelToneReference();
        auto b = std::make_unique<SpectrumProcessor>();
        b->prepareToPlay (48000.0, 512);

        juce::String fpError;
        assert (b->loadReference (tone, fpError));

        const float peak = b->referencePeakDb();
        const float crest = b->referenceCrestDb();
        const float width = b->referenceStereoWidth();
        const float corr = b->referenceCorrelation();

        // 0.5 amplitude sine: peak about -6 dBFS, crest about 3 dB, both
        // channels identical so width 0 and correlation 1.
        assert (peak > -7.0f && peak < -5.0f);
        assert (crest > 1.0f && crest < 6.0f);
        assert (width >= 0.0f && width < 0.05f);
        assert (corr > 0.99f);

        const auto text = b->referenceFingerprintText();
        assert (text.contains ("Crest factor"));
        assert (text.contains ("Stereo width"));
        assert (text.contains ("LUFS Integrated"));
        assert (text.contains ("Centro espectral"));

        // Fingerprint survives a serialize/restore round trip.
        const auto fpTree = b->serializeReferences();
        auto fpCopy = std::make_unique<SpectrumProcessor>();
        fpCopy->prepareToPlay (48000.0, 512);
        juce::String fpRestoreError;
        assert (fpCopy->restoreReferences (fpTree, fpRestoreError));
        assert (std::abs (fpCopy->referencePeakDb() - peak) < 0.01f);
        assert (std::abs (fpCopy->referenceCrestDb() - crest) < 0.01f);
        assert (std::abs (fpCopy->referenceStereoWidth() - width) < 0.001f);
        assert (std::abs (fpCopy->referenceCorrelation() - corr) < 0.001f);

        tone.deleteFile();
    }

    // ---- Band audition (solo / difference) ------------------------------
    {
        const auto tone = makeTwoLevelToneReference();
        auto b = std::make_unique<SpectrumProcessor>();
        b->prepareToPlay (48000.0, 512);

        juce::String bandError;
        assert (b->loadReference (tone, bandError));
        b->audition.store (false);
        b->setReferenceSync (false);
        b->setReferenceOverlap (false);
        b->setReferencePlaying (false);
        b->setReferenceSampleOffset (0);

        auto runTone = [&b] ()
        {
            juce::MidiBuffer midi;
            juce::AudioBuffer<float> block (2, 512);
            float sum = 0.0f;
            int count = 0;
            for (int blk = 0; blk < 20; ++blk)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float s = 0.25f * std::sin (2.0f * juce::MathConstants<float>::pi
                                              * 1000.0f * float (blk * 512 + i) / 48000.0f);
                    block.setSample (0, i, s);
                    block.setSample (1, i, s);
                }
                b->processBlock (block, midi);
                if (blk >= 15)
                {
                    for (int i = 0; i < 512; ++i)
                    {
                        const float s = block.getSample (0, i);
                        sum += s * s;
                        ++count;
                    }
                }
            }
            return std::sqrt (sum / float (std::max (1, count)));
        };

        // Clamping: inverted frequencies still produce a valid range.
        b->setBandAudition (1, 500.0f, 250.0f);
        assert (b->bandAuditionMode() == 1);
        assert (b->bandAuditionLow() < b->bandAuditionHigh());

        b->setBandAudition (0, 20.0f, 20000.0f);
        const float rmsFull = runTone();
        assert (rmsFull > 0.10f);

        // A 1 kHz tone must be strongly attenuated by a 250-500 Hz solo.
        b->setBandAudition (1, 250.0f, 500.0f);
        const float rmsSolo = runTone();
        assert (rmsSolo < rmsFull * 0.25f);

        // Difference with a silent reference is the filtered mix itself.
        b->setBandAudition (2, 250.0f, 500.0f);
        const float rmsDiff = runTone();
        assert (rmsDiff < rmsFull * 0.25f);

        b->setBandAudition (0, 20.0f, 20000.0f);
        const float rmsBack = runTone();
        assert (rmsBack > rmsFull * 0.7f);

        tone.deleteFile();
    }

    // ---- Automatic latency compensation ---------------------------------
    {
        auto b = std::make_unique<SpectrumProcessor>();
        b->prepareToPlay (48000.0, 512);
        b->setReferenceSampleOffset (0);

        // Nothing played yet: no energy, score 0 and the offset is untouched.
        const int lag = b->estimateReferenceLatency();
        assert (lag == 0);
        assert (b->lastLatencyScore() == 0.0f);

        b->setReferenceSampleOffset (37);
        assert (b->estimateReferenceLatency() == 37);
        b->setReferenceSampleOffset (0);
    }

    // ---- Reference set serialization (paths, regions, cues, loops) ------
    {
        // The editor interactions above may have switched the transport, so
        // pin the mode to verify it travels with the set.
        q->setReferencePlaybackMode (SpectrumProcessor::RefPlaybackMode::Sync);
        const auto setTree = q->serializeReferences();
        assert (setTree.hasType ("References"));
        assert (setTree.getNumChildren() == 1);

        const auto node = setTree.getChild (0);
        assert (node.hasProperty ("path"));
        assert (node.hasProperty ("crestDb"));
        assert (node.hasProperty ("stereoWidth"));
        assert (node.hasProperty ("correlation"));
        assert (node.hasProperty ("peakDb"));
        assert (node.hasProperty ("spectrum"));
        assert (node.getProperty ("spectrum").toString().contains (","));

        auto restored = std::make_unique<SpectrumProcessor>();
        restored->prepareToPlay (48000.0, 512);
        juce::String setError;
        assert (restored->restoreReferences (setTree, setError));
        assert (restored->referenceCount() == 1);
        assert (std::abs (restored->referenceRegionStart() - 0.1) < 0.01);
        assert (std::abs (restored->referenceRegionEnd() - 0.3) < 0.01);
        assert (restored->referenceCueCount() == 1);
        assert (restored->referenceCueName (0) == "Round");
        assert (std::abs (restored->referenceCueTime (0) - 0.22) < 0.01);
        assert (restored->referenceCueLoopEnabled (0));
        assert (restored->referencePlaybackMode() == SpectrumProcessor::RefPlaybackMode::Sync);
        assert (std::abs (restored->referencePeakDb() - q->referencePeakDb()) < 0.01f);
    }

    file.deleteFile();
    std::cout << "OK reference edit: cues, cue loop, modes, region, sync, overlap, zoom, state, UI, "
                 "fingerprint, band audition, latency, reference sets\n";
    return 0;
}
