#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../Source/PluginProcessor.h"
#define private public
#include "../Source/PluginEditor.h"
#undef private
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>

// Counts the personal .scpreset files in a genre folder. Built-in songs are
// exported into the same root genre folders now, so raw file counts would
// mix both kinds.
static int countPersonalPresets (const juce::File& dir)
{
    int n = 0;
    for (const auto& f : dir.findChildFiles (juce::File::findFiles, false, "*.scpreset"))
    {
        auto xml = juce::XmlDocument::parse (f);
        auto v = xml != nullptr ? juce::ValueTree::fromXml (*xml) : juce::ValueTree();
        if (v.isValid() && v.hasType ("UserPreset")
            && ! bool (v.getProperty ("builtin", false)) && ! v.hasProperty ("builtinIndex"))
            ++n;
    }
    return n;
}

// Regression for the library folders, favourites, metadata, editable bubbles
// and the bar-count selector reaching the RTA bank.
int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                   .getChildFile ("spectrum_preset_features");
    dir.deleteRecursively();
    auto presetsFolder = dir.getChildFile ("Presets");

    SpectrumProcessor p;
    p.prepareToPlay (48000.0, 256);
    std::unique_ptr<SpectrumEditor> e (new SpectrumEditor (p));
    e->setVisible (true);
    e->customPresets = CustomPresets (presetsFolder);
    assert (e->customPresets.load().wasOk());
    e->customLibraryReady = true;
    e->syncBuiltinPresetFiles (true);
    e->refreshCustomPresets (1);

    // Bubble name and octave width survive save/load.
    e->addBubble();
    assert (e->bubbles.size() == 1);
    e->bubbles[0].name = "Kick";
    e->bubbles[0].widthOct = 1.5f;
    e->saveBubbles();
    e->bubbles.clear();
    e->loadBubbles();
    assert (e->bubbles.size() == 1 && e->bubbles[0].name == "Kick");
    assert (std::abs (e->bubbles[0].widthOct - 1.5f) < 1.0e-5f);
    assert (e->bubbleRect (e->bubbles[0]).getWidth() > 72.0f);

    // Per-bubble colour survives save/load (0 means automatic by instrument).
    e->bubbles[0].colour = juce::Colour (0xff5aa9e6).getARGB();
    e->saveBubbles();
    e->bubbles.clear();
    e->loadBubbles();
    assert (e->bubbles.size() == 1 && e->bubbles[0].colour == juce::Colour (0xff5aa9e6).getARGB());
    e->bubbles[0].colour = 0;

    // Wider octave spans must draw wider, and narrower ones narrower.
    const auto wide = e->bubbleRect (e->bubbles[0]).getWidth();
    e->bubbles[0].widthOct = 2.5f;
    const auto wider = e->bubbleRect (e->bubbles[0]).getWidth();
    e->bubbles[0].widthOct = 0.5f;
    const auto narrow = e->bubbleRect (e->bubbles[0]).getWidth();
    assert (wider > wide && wide > narrow);

    // Height resize: the dB span survives save/load and grows the label; 0
    // keeps the historical 34 px height for older presets.
    e->bubbles[0].heightDb = 12.0f;
    e->saveBubbles();
    e->bubbles.clear();
    e->loadBubbles();
    assert (e->bubbles.size() == 1 && std::abs (e->bubbles[0].heightDb - 12.0f) < 1.0e-5f);
    const auto tall = e->bubbleRect (e->bubbles[0]).getHeight();
    assert (tall > 34.0f);
    e->bubbles[0].heightDb = 0.0f;
    e->saveBubbles();
    e->bubbles.clear();
    e->loadBubbles();
    assert (e->bubbles.size() == 1 && std::abs (e->bubbles[0].heightDb) < 1.0e-6f);
    assert (std::abs (e->bubbleRect (e->bubbles[0]).getHeight() - 34.0f) < 0.01f);

    // "Todos" is the instrument selector's all-elements filter, not a bubble
    // name: it clears the filter and new bubbles keep the historical default.
    assert (e->element.indexOfItemId (SpectrumEditor::kAllInstrumentsId) >= 0);
    e->element.setSelectedId (SpectrumEditor::kAllInstrumentsId, juce::sendNotificationSync);
    assert (e->bubbleViewElement.isEmpty());
    assert (e->newBubbleElement() == "Sub");

    // Workspace bubbles are hidden while a built-in song is selected and come
    // back for "Sin preset" or personal presets.
    e->songs.setSelectedId (1, juce::dontSendNotification);
    assert (e->bubblesAllowedForPreset());
    e->songs.setSelectedId (2, juce::dontSendNotification);
    assert (! e->bubblesAllowedForPreset());
    e->songs.setSelectedId (1, juce::dontSendNotification);
    assert (e->bubblesAllowedForPreset());

    // Element grouping survives save/load and the element selector filters the
    // graph to one workspace without touching the stored bubbles.
    assert (e->bubbles[0].element == "Sub");
    e->bubbles[0].element = "Kick";
    e->saveBubbles();
    e->bubbles.clear();
    e->loadBubbles();
    assert (e->bubbles.size() == 1 && e->bubbles[0].element == "Kick");
    e->bubbles.push_back ({ "General", "Bajo", "Sub grave", 80.0f, -30.0f, 0.5f, 0 });
    e->element.setSelectedId (2, juce::sendNotificationSync); // Kick
    assert (e->bubbleViewElement == "Kick");
    assert (e->bubbleMatchesFilter (e->bubbles[0]));
    assert (! e->bubbleMatchesFilter (e->bubbles[1]));
    e->setBubbleViewElement ("Bajo");
    assert (! e->bubbleMatchesFilter (e->bubbles[0]));
    assert (e->bubbleMatchesFilter (e->bubbles[1]));
    e->setBubbleViewElement ({});
    assert (e->bubbleMatchesFilter (e->bubbles[0]) && e->bubbleMatchesFilter (e->bubbles[1]));

    // Built-in preset marks follow the same filter, so "Vocals Lows / Mids /
    // Highs" can be compared together without the drums and bass marks.
    PresetMark vocalsLows { "Vocals Lows", 20.0f, 250.0f, -61.0f };
    e->setBubbleViewElement ("Vocals");
    assert (e->markMatchesFilter (vocalsLows));
    e->setBubbleViewElement ("Drums");
    assert (! e->markMatchesFilter (vocalsLows));
    e->setBubbleViewElement ({});
    assert (e->markMatchesFilter (vocalsLows));

    // Fixed-band audition drives the same visibility check the graph uses.
    e->processor.setBandAudition (1, 60.0f, 120.0f);
    assert (e->bandAuditionActive());
    assert (e->bandAuditionIncludes (100.0f));
    assert (! e->bandAuditionIncludes (1000.0f));
    e->processor.setBandAudition (0, 20.0f, 20000.0f);
    assert (! e->bandAuditionActive() && e->bandAuditionIncludes (1000.0f));

    // Brush annotations: freehand/line strokes live in the same Preset tree as
    // the bubbles, keep their colour/width/points and survive either save.
    e->strokes.clear();
    SpectrumEditor::Stroke stroke;
    stroke.colour = juce::Colour (0xff63d29a).getARGB();
    stroke.width = 3.0f;
    stroke.points = { { 120.0f, -12.5f }, { 640.0f, -24.0f }, { 3100.0f, -8.0f } };
    e->strokes.push_back (stroke);
    e->saveStrokes();
    e->strokes.clear();
    e->loadStrokes();
    assert (e->strokes.size() == 1 && e->strokes[0].points.size() == 3);
    assert (std::abs (e->strokes[0].points[1].x - 640.0f) < 0.01f);
    assert (std::abs (e->strokes[0].points[2].y + 8.0f) < 0.001f);
    assert (e->strokes[0].colour == juce::Colour (0xff63d29a).getARGB());
    assert (std::abs (e->strokes[0].width - 3.0f) < 1.0e-6f);

    // Saving bubbles must not delete strokes and saving strokes must not
    // resurrect or erase bubbles.
    e->saveBubbles();
    e->strokes.clear();
    e->loadStrokes();
    assert (e->strokes.size() == 1);
    const auto storedBubbles = e->bubbles.size();
    e->saveStrokes();
    e->bubbles.clear();
    e->loadBubbles();
    assert (e->bubbles.size() == storedBubbles && e->strokes.size() == 1);

    // A live drag commits one annotation, and the visible toggle drives it.
    e->setBrushEnabled (true);
    assert (e->brushEnabled && e->brushButton.getToggleState());
    const auto strokesBefore = e->strokes.size();
    e->beginStroke ({ e->graph.getCentreX(), e->graph.getCentreY() }, false);
    e->extendStroke ({ e->graph.getCentreX() + 40.0f, e->graph.getCentreY() - 20.0f });
    e->endStroke();
    assert (e->strokes.size() == strokesBefore + 1);
    assert (e->strokes.back().points.size() >= 2);
    e->setBrushEnabled (false);
    assert (! e->brushEnabled && ! e->brushButton.getToggleState());

    // Create with Song / Artist / Genre and check the genre folder text.
    auto content = e->captureUserPreset();
    assert (e->customPresets.add ("Preset Techno", content, "Artista", "Techno").wasOk());
    e->refreshCustomPresets (10000);
    assert (e->songs.getSelectedId() == 10000);
    assert (e->songs.getText().contains ("Techno"));
    assert (! e->customPresets.isFavoriteAt (0));
    {
        // The library is a local folder with one file per preset inside its
        // genre sub-folder.
        const auto techDir = presetsFolder.getChildFile ("Techno");
        assert (techDir.isDirectory());
        assert (countPersonalPresets (techDir) == 1);
    }

    // Saved presets are read-only until Edit mode is enabled.
    assert (! e->canEditSavedPreset());
    e->editMode = true;
    assert (e->canEditSavedPreset());
    e->editMode = false;
    assert (! e->canEditSavedPreset());

    // Built-in songs carry a genre so the menu can group them.
    for (const auto& sp : e->songPresets)
        assert (sp.genre.isNotEmpty());

    // Built-in songs are also exported as .scpreset files under
    // Presets\<Genero>\, one per song, with their marks as bubbles; the
    // personal-preset scanner skips them by their builtinIndex mark.
    {
        const auto builtinRoot = presetsFolder;
        int builtinFileCount = 0;
        bool foundFirst = false;
        for (const auto& sub : builtinRoot.findChildFiles (juce::File::findDirectories, false))
        {
            if (CustomPresets::isReservedFolderName (sub.getFileName()))
                continue;
            const auto files = sub.findChildFiles (juce::File::findFiles, false, "*.scpreset");
            for (const auto& f : files)
            {
                auto xml = juce::XmlDocument::parse (f);
                assert (xml != nullptr && xml->hasTagName ("UserPreset"));
                auto v = juce::ValueTree::fromXml (*xml);
                if (! bool (v.getProperty ("builtin", false)) && ! v.hasProperty ("builtinIndex"))
                    continue;   // personal preset sharing the genre folder
                ++builtinFileCount;
                const int idx = int (v.getProperty ("builtinIndex", -1));
                assert (juce::isPositiveAndBelow (idx, int (e->songPresets.size())));
                assert (sub.getFileName()
                        == CustomPresets::normalizeGenre (e->songPresets[(size_t) idx].genre));
                auto contentMeta = v.getChildWithName ("PresetContent");
                assert (contentMeta.getProperty ("referenceSource").toString() == "Reffrey");
                assert (std::abs (double (contentMeta.getProperty ("reffreySuggestedCompensationDbPerOct", 0.0)) - 4.5) < 1.0e-6);
                assert (int (contentMeta.getProperty ("reffreyAdaptDefault", 0)) == SpectrumEditor::kPresetAdaptDefault);
                int bubbleCount = 0;
                auto presetTree = contentMeta.getChildWithName ("Preset");
                const auto& sourceMarks = e->songPresets[(size_t) idx].marks;
                for (auto b : presetTree)
                    if (b.hasType ("Bubble"))
                    {
                        // The archive keeps the original Reffrey transcription,
                        // never the adapted display value.
                        if (bubbleCount < int (sourceMarks.size()))
                            assert (std::abs (float (b["db"]) - sourceMarks[(size_t) bubbleCount].db) < 1.0e-4f);
                        ++bubbleCount;
                    }
                assert (bubbleCount == int (sourceMarks.size()));
                if (idx == 0)
                    foundFirst = true;
            }
        }
        assert (builtinFileCount == int (e->songPresets.size()));
        assert (foundFirst);
        assert (e->customPresets.size() == 1); // only the personal preset so far
        CustomPresets userOnly (presetsFolder);
        assert (userOnly.load().wasOk() && userOnly.size() == 1);
    }

    // Reffrey references -> Ultimate Reference scale. The adaptation is only a
    // display projection of the transcribed marks: default +4.5 dB/oct
    // (SPAN-like slope) anchored at 1 kHz, with the relative-to-loudest songs
    // re-anchored on their selected anchor.
    {
        assert (e->presetAdapt.getSelectedId() == SpectrumEditor::kPresetAdaptDefault);
        assert (std::abs (e->presetAdaptSlope() - 4.5f) < 1.0e-6f);
        assert (std::abs (SpectrumEditor::presetAdaptSlopeForId (SpectrumEditor::kPresetAdaptOriginal)) < 1.0e-6f);
        assert (std::abs (SpectrumEditor::presetAdaptSlopeForId (SpectrumEditor::kPresetAdapt3) - 3.0f) < 1.0e-6f);
        assert (std::abs (SpectrumEditor::presetAdaptSlopeForId (SpectrumEditor::kPresetAdapt45) - 4.5f) < 1.0e-6f);
        assert (std::abs (SpectrumEditor::presetAdaptSlopeForId (SpectrumEditor::kPresetAdapt6) - 6.0f) < 1.0e-6f);

        const auto& halo = e->songPresets[0];
        assert (halo.type == "Relativo al mas alto");
        float highestAdapted = -1000.0f;
        for (const auto& m : halo.marks)
            highestAdapted = std::max (highestAdapted, e->adaptedPresetMarkDb (halo, m));
        assert (std::abs (highestAdapted - (-10.0f)) < 1.0e-4f);

        // Marks sharing a frequency keep their exact original gap (Air/Splash
        // in HALO cover the same 6-22 kHz range).
        const float airGap = halo.marks[5].db - halo.marks[4].db;
        const float adaptedGap = e->adaptedPresetMarkDb (halo, halo.marks[5])
                               - e->adaptedPresetMarkDb (halo, halo.marks[4]);
        assert (std::abs (airGap - adaptedGap) < 1.0e-4f);
        assert (airGap > 0.0f && adaptedGap > 0.0f);

        // Peak Level references are not re-anchored: each mark gets the same
        // 1 kHz-anchored frequency compensation. The high Prominence mark
        // rises above the low Kick while same-band marks retain their gap.
        const auto& espresso = e->songPresets[16];
        assert (espresso.type == "Peak Level");
        const auto& subMark = espresso.marks[0];
        const auto& kickMark = espresso.marks[1];
        const auto& promMark = espresso.marks[4];
        const float fLow = std::sqrt (kickMark.low * kickMark.high);
        const float fHigh = std::sqrt (promMark.low * promMark.high);
        const float expectedKick = kickMark.db + 4.5f * float (std::log2 (double (fLow) / 1000.0));
        const float expectedProm = promMark.db + 4.5f * float (std::log2 (double (fHigh) / 1000.0));
        const float kickAdapted = e->adaptedPresetMarkDb (espresso, kickMark);
        const float promAdapted = e->adaptedPresetMarkDb (espresso, promMark);
        assert (std::abs (kickAdapted - expectedKick) < 1.0e-4f);
        assert (std::abs (promAdapted - expectedProm) < 1.0e-4f);
        assert (promAdapted > kickAdapted + 10.0f);
        assert (std::abs ((e->adaptedPresetMarkDb (espresso, subMark) - kickAdapted)
                          - (subMark.db - kickMark.db)) < 1.0e-4f);

        // Stems share the same low band; their relative differences survive
        // the common frequency compensation.
        const auto& stems = e->songPresets[1];
        assert (stems.type.startsWith ("Stems"));
        assert (std::abs ((e->adaptedPresetMarkDb (stems, stems.marks[0])
                           - e->adaptedPresetMarkDb (stems, stems.marks[3]))
                          - (stems.marks[0].db - stems.marks[3].db)) < 1.0e-4f);

        // The original option is exactly the old behaviour (stored marks plus
        // the relative anchor), and every slope choice persists in UI state.
        e->setPresetAdaptation (SpectrumEditor::kPresetAdaptOriginal);
        assert (e->presetAdaptSlope() == 0.0f);
        assert (std::abs (e->adaptedPresetMarkDb (halo, halo.marks[1])
                          - (halo.marks[1].db + e->songAnchorBaseDb (halo))) < 1.0e-4f);
        assert (std::abs (e->adaptedPresetMarkDb (espresso, kickMark) - kickMark.db) < 1.0e-4f);
        assert (int (e->processor.getUiSetting ("presetReffreyAdapt", 0)) == SpectrumEditor::kPresetAdaptOriginal);

        e->setPresetAdaptation (SpectrumEditor::kPresetAdapt3);
        assert (std::abs (e->presetAdaptSlope() - 3.0f) < 1.0e-6f);
        e->setPresetAdaptation (SpectrumEditor::kPresetAdapt6);
        assert (std::abs (e->presetAdaptSlope() - 6.0f) < 1.0e-6f);
        e->setPresetAdaptation (SpectrumEditor::kPresetAdapt45);

        // Moving the relative anchor shifts all marks of the song together.
        const float promAtDefault = e->adaptedPresetMarkDb (halo, halo.marks[3]);
        const float kickAtDefault = e->adaptedPresetMarkDb (halo, halo.marks[1]);
        e->anchor.setSelectedId (2, juce::sendNotificationSync); // -15 dBFS
        assert (std::abs (e->adaptedPresetMarkDb (halo, halo.marks[3]) - (promAtDefault - 5.0f)) < 1.0e-4f);
        assert (std::abs (e->adaptedPresetMarkDb (halo, halo.marks[1]) - (kickAtDefault - 5.0f)) < 1.0e-4f);
        e->anchor.setSelectedId (3, juce::sendNotificationSync); // -10 dBFS

        // The adaptation must not touch the analyzer's measurement settings.
        assert (e->tilt.getSelectedId() == 1); // "Tilt 0 dB/oct"
        assert (e->tilt.getText().contains ("0"));
    }

    // Graph view: bars/smoothing/references live behind the collapsible arrow;
    // A/B and the link stay in place.
    e->graphMenuExpanded = false;
    e->setGraphView (true);
    e->resized();
    assert (e->graphMenuToggle.isVisible());
    assert (! e->referenceSlots.isVisible());
    assert (! e->bands.isVisible());
    assert (! e->smoothing.isVisible());

    // Expanding the panel is persisted and flips the arrow to point down.
    e->graphMenuExpanded = true;
    e->setGraphView (true);
    e->resized();
    assert (e->referenceSlots.isVisible());
    assert (e->bands.isVisible());
    assert (e->smoothing.isVisible());
    assert (e->graphMenuToggle.getButtonText() == juce::String::fromUTF8 ("\xE2\x96\xBC"));
    e->setGraphView (false);
    e->setSize (1040, 780);
    e->resized();
    assert (e->graph.getWidth() > 100.0f);

    // Frequency zoom can be dragged sideways immediately, and every view stays
    // inside the 20 Hz - 20 kHz range instead of running off to infinity.
    e->zoom.setSelectedId (1, juce::sendNotificationSync);
    e->resetGraphZoom();
    const auto insideAudibleRange = [] (double lo, double hi)
    {
        return lo >= 20.0 - 1.0e-6 && hi <= 20000.0 + 1.0e-6;
    };
    e->zoomGraphAt (0.35f, e->graph.getCentreX());
    assert (insideAudibleRange (e->graphZoomLo, e->graphZoomHi));
    const double zoomedSpan = std::log2 (e->graphZoomHi / e->graphZoomLo);
    assert (zoomedSpan > 0.34 && zoomedSpan < 10.0);
    const double zoomedLo = e->graphZoomLo;
    e->panGraphByPixels (60.0f);
    assert (std::abs (std::log2 (e->graphZoomHi / e->graphZoomLo) - zoomedSpan) < 1.0e-9);
    assert (e->graphZoomLo < zoomedLo);            // dragging right goes lower
    assert (insideAudibleRange (e->graphZoomLo, e->graphZoomHi));
    e->panGraphByPixels (-100000.0f);
    assert (e->graphZoomHi <= 20000.0 + 1.0e-6);
    e->panGraphByPixels (100000.0f);
    assert (e->graphZoomLo >= 20.0 - 1.0e-6);
    e->graphZoomLo = 20.0;
    e->graphZoomHi = 20000.0;
    e->panGraphZoom (1);
    assert (std::abs (e->graphZoomLo - 20.0) < 1.0e-6
            && std::abs (e->graphZoomHi - 20000.0) < 1.0e-6);

    // Bubbles fully outside the zoom window are hidden instead of piling up on
    // the plot edge; one overlapping the window stays visible.
    e->bubbles.clear();
    e->bubbles.push_back ({ "General", "Sub", "Grave", 80.0f, -30.0f, 0.5f, 0 });
    e->bubbles.push_back ({ "General", "Kick", "Cuerpo", 1000.0f, -20.0f, 0.5f, 0 });
    e->bubbles.push_back ({ "General", "Air", "Aire", 12000.0f, -20.0f, 0.5f, 0 });
    e->graphZoomLo = 200.0;
    e->graphZoomHi = 2000.0;
    assert (! e->bubbleVisibleInZoom (e->bubbles[0]));
    assert (e->bubbleVisibleInZoom (e->bubbles[1]));
    assert (! e->bubbleVisibleInZoom (e->bubbles[2]));
    e->resetGraphZoom();
    assert (e->bubbleVisibleInZoom (e->bubbles[0])
            && e->bubbleVisibleInZoom (e->bubbles[1])
            && e->bubbleVisibleInZoom (e->bubbles[2]));

    // Favourite through the heart button path.
    e->toggleFavorite();
    assert (e->customPresets.isFavoriteAt (0));
    assert (e->songs.getText().startsWith (juce::String::fromUTF8 ("\xE2\x98\x85")));

    // Genre can be corrected later.
    assert (e->customPresets.setMetadata (0, "Cancion", "Otro artista", "House").wasOk());
    e->refreshCustomPresets (10000);
    assert (e->customPresets.genreAt (0) == "House");
    assert (e->customPresets.artistAt (0) == "Otro artista");
    {
        // Correcting the genre moves the preset file to the new genre folder.
        assert (presetsFolder.getChildFile ("House").isDirectory());
        assert (countPersonalPresets (presetsFolder.getChildFile ("House")) == 1);
        assert (countPersonalPresets (presetsFolder.getChildFile ("Techno")) == 0);
    }

    // "Cantidad de barras" must rebuild the RTA grid (31 / 63 / 127).
    e->detail.setSelectedId (3, juce::sendNotificationSync);
    e->bands.setSelectedId (1, juce::sendNotificationSync);
    assert (e->detail.getSelectedId() == 5);
    e->timerCallback();
    const auto smallCount = e->rtaLive.getBandCentersHz().size();
    assert (smallCount > 20 && smallCount < 45);

    e->bands.setSelectedId (3, juce::sendNotificationSync);
    assert (e->detail.getSelectedId() == 6);
    e->timerCallback();
    assert (e->rtaLive.getBandCentersHz().size() >= 115);

    // "Crear" must create a new preset even when a personal one is selected
    // (before this fix it silently edited the selected preset instead).
    e->promptPresetMetadata (false);
    auto* createDialog = dynamic_cast<juce::AlertWindow*> (juce::Component::getCurrentlyModalComponent());
    assert (createDialog != nullptr);
    assert (createDialog->getName() == "Crear preset personal");
    createDialog->getTextEditor ("name")->setText ("Tema nuevo");
    if (auto* genreBox = createDialog->getComboBoxComponent ("genre"))
        genreBox->setText ("Ambient", juce::dontSendNotification);
    createDialog->exitModalState (1);
    juce::MessageManager::callAsync ([&]
    {
        assert (e->customPresets.size() == 2);
        assert (e->customPresets.genreAt (1) == "Ambient");
        assert (e->songs.getSelectedId() == 10001);
        juce::MessageManager::getInstance()->stopDispatchLoop();
    });
    juce::MessageManager::getInstance()->runDispatchLoop();

    // Metadata and favourites persist in the library file.
    CustomPresets reopened (presetsFolder);
    assert (reopened.load().wasOk() && reopened.size() == 2);
    assert (reopened.genreAt (0) == "House" && reopened.isFavoriteAt (0));
    assert (reopened.genreAt (1) == "Ambient");

    // Overwriting a personal preset must stay repeatable: after the first
    // overwrite the selection, Edit mode and library entry remain usable, so a
    // second overwrite (menu or quick-save button) updates the content again.
    {
        e->songs.setSelectedId (10000, juce::dontSendNotification);
        e->editMode = true;
        e->updateEditButton();
        assert (e->canEditSavedPreset() && e->songs.getSelectedId() == 10000);

        e->bubbles.clear();
        e->bubbles.push_back ({ "General", "Sub", "Primera", 60.0f, -24.0f, 0.5f, 0, 0.0f });
        e->saveBubbles();
        assert (e->overwriteSelectedPreset());
        assert (e->songs.getSelectedId() == 10000);
        assert (e->editMode && e->canEditSavedPreset());
        assert (e->customPresets.size() == 2);
        {
            auto stored = e->customPresets.get (0).getChildWithName ("PresetContent");
            auto tree = stored.getChildWithName ("Preset");
            int count = 0;
            juce::String first;
            for (auto n : tree)
                if (n.hasType ("Bubble")) { ++count; first = n["name"].toString(); }
            assert (count == 1 && first == "Primera");
        }

        e->bubbles.clear();
        e->bubbles.push_back ({ "General", "Kick", "Segunda", 100.0f, -18.0f, 0.8f, 0, 4.0f });
        e->bubbles.push_back ({ "General", "Bajo", "Tercera", 250.0f, -22.0f, 0.6f, 0, 6.0f });
        e->saveBubbles();
        assert (e->overwriteSelectedPreset());
        assert (e->songs.getSelectedId() == 10000);
        assert (e->editMode && e->canEditSavedPreset());
        assert (e->customPresets.size() == 2);
        {
            auto stored = e->customPresets.get (0).getChildWithName ("PresetContent");
            auto tree = stored.getChildWithName ("Preset");
            int count = 0;
            juce::String secondName;
            float storedHeight = 0.0f;
            for (auto n : tree)
                if (n.hasType ("Bubble"))
                {
                    if (n["name"].toString() == "Segunda")
                    {
                        secondName = n["name"].toString();
                        storedHeight = float (n["heightDb"]);
                    }
                    ++count;
                }
            assert (count == 2 && secondName == "Segunda");
            assert (std::abs (storedHeight - 4.0f) < 0.001f);
        }

        // The quick-save button overwrites again without any extra prompt.
        e->bubbles.clear();
        e->bubbles.push_back ({ "General", "Air", "Cuarta", 12000.0f, -30.0f, 0.5f, 0, 0.0f });
        e->saveBubbles();
        e->quickSavePreset();
        assert (e->songs.getSelectedId() == 10000);
        assert (e->customPresets.size() == 2);
        {
            auto stored = e->customPresets.get (0).getChildWithName ("PresetContent");
            auto tree = stored.getChildWithName ("Preset");
            int count = 0;
            juce::String latestName;
            for (auto n : tree)
                if (n.hasType ("Bubble")) { ++count; latestName = n["name"].toString(); }
            assert (count == 1 && latestName == "Cuarta");
        }

        // The latest content reached disk and the other preset is untouched.
        CustomPresets afterOverwrite (presetsFolder);
        assert (afterOverwrite.load().wasOk() && afterOverwrite.size() == 2);
        assert (afterOverwrite.get (0)["name"].toString() == "Cancion");
        assert (afterOverwrite.genreAt (1) == "Ambient");
        const auto persistedTree = afterOverwrite.get (0)
                                       .getChildWithName ("PresetContent")
                                       .getChildWithName ("Preset");
        int persistedCount = 0;
        juce::String persistedName;
        for (auto n : persistedTree)
            if (n.hasType ("Bubble")) { ++persistedCount; persistedName = n["name"].toString(); }
        assert (persistedCount == 1 && persistedName == "Cuarta");
    }

    // The chosen Reffrey adaptation travels inside personal .scpreset files,
    // and loading a preset restores it.
    {
        e->songs.setSelectedId (10000, juce::dontSendNotification);
        e->editMode = true;
        e->setPresetAdaptation (SpectrumEditor::kPresetAdapt3);
        auto contentWithAdapt = e->captureUserPreset();
        assert (int (contentWithAdapt.getProperty ("reffreyAdapt", 0)) == SpectrumEditor::kPresetAdapt3);
        assert (e->overwriteSelectedPreset());
        e->setPresetAdaptation (SpectrumEditor::kPresetAdapt6);
        e->loadUserPreset (0);
        assert (e->presetAdapt.getSelectedId() == SpectrumEditor::kPresetAdapt3);
        e->setPresetAdaptation (SpectrumEditor::kPresetAdapt45);
    }

    // The provider menus (presets / instruments) use the shared sectioned
    // popup layout and still build cleanly with the current library.
    {
        juce::PopupMenu presetMenu;
        e->buildPresetFolderMenu (presetMenu);
        assert (presetMenu.getNumItems() > 0);

        assert (bool (e->element.buildMenu));
        juce::PopupMenu instrumentMenu;
        e->element.buildMenu (instrumentMenu);
        assert (instrumentMenu.getNumItems() > 0);
    }

    // Moving a .scpreset file to another genre folder directly on disk changes
    // its category on the next sync and keeps the same preset selected.
    {
        e->songs.setSelectedId (10001, juce::dontSendNotification);
        assert (e->songs.getText().contains ("Ambient"));

        const auto ambientDir = presetsFolder.getChildFile ("Ambient");
        const auto ambientFiles = ambientDir.findChildFiles (juce::File::findFiles, false, "*.scpreset");
        assert (ambientFiles.size() == 1);
        const auto technoDir = presetsFolder.getChildFile ("Techno");
        assert (technoDir.createDirectory().wasOk());
        const auto movedFile = technoDir.getChildFile (ambientFiles[0].getFileName());
        assert (ambientFiles[0].moveFileTo (movedFile));

        e->syncCustomPresetsFromDisk();
        assert (e->songs.getSelectedId() == 10001);
        assert (e->songs.getText().contains ("Techno"));
        assert (e->customPresets.genreAt (1) == "Techno");
        assert (e->customPresets.get (1)["name"].toString() == "Tema nuevo");
        assert (! e->customPresets.refreshIfChanged());

        const auto backFile = ambientDir.getChildFile (movedFile.getFileName());
        assert (movedFile.moveFileTo (backFile));
        e->syncCustomPresetsFromDisk();
        assert (e->songs.getSelectedId() == 10001);
        assert (e->songs.getText().contains ("Ambient"));
        assert (e->customPresets.genreAt (1) == "Ambient");
    }

    // Built-in .scpreset files behave the same way: moving one to another
    // genre folder recategorises the song and updates the selector/menu, and
    // editing the genre from the plugin moves the exported file too.
    {
        const auto builtinRoot = presetsFolder;
        juce::File firstFile;
        for (const auto& sub : builtinRoot.findChildFiles (juce::File::findDirectories, false))
            for (const auto& f : sub.findChildFiles (juce::File::findFiles, false, "*.scpreset"))
            {
                auto xml = juce::XmlDocument::parse (f);
                if (xml == nullptr)
                    continue;
                auto v = juce::ValueTree::fromXml (*xml);
                if (int (v.getProperty ("builtinIndex", -1)) == 0)
                    firstFile = f;
            }
        assert (firstFile.existsAsFile());
        const auto originalGenre = firstFile.getParentDirectory().getFileName();
        const auto movedDir = builtinRoot.getChildFile ("Techno");
        assert (movedDir.createDirectory().wasOk());
        const auto movedFile = movedDir.getChildFile (firstFile.getFileName());
        assert (firstFile.moveFileTo (movedFile));

        e->syncCustomPresetsFromDisk();
        assert (e->songPresets[0].genre == "Techno");
        e->songs.setSelectedId (1, juce::dontSendNotification);
        e->refreshCustomPresets (1);
        assert (e->songs.getItemText (e->songs.indexOfItemId (2)).contains ("Techno"));

        e->setBuiltinSongGenre (0, "House");
        assert (e->songPresets[0].genre == "House");
        assert (! movedFile.existsAsFile());
        const auto houseFile = builtinRoot.getChildFile ("House").getChildFile (movedFile.getFileName());
        assert (houseFile.existsAsFile());
        assert (e->songs.getItemText (e->songs.indexOfItemId (2)).contains ("House"));

        e->setBuiltinSongGenre (0, originalGenre);
        assert (e->songPresets[0].genre == originalGenre);
        assert (! houseFile.existsAsFile());
        assert (builtinRoot.getChildFile (originalGenre).getChildFile (movedFile.getFileName()).existsAsFile());
    }

    // Optional visual dump (only with SPECTRUM_UI_SNAPSHOT set): renders the
    // editor so the brush icon and strokes can be inspected without a host.
    if (auto shot = juce::SystemStats::getEnvironmentVariable ("SPECTRUM_UI_SNAPSHOT", {});
        shot.isNotEmpty())
    {
        e->graphMenuExpanded = false;
        e->setGraphView (true);
        e->setBrushEnabled (true);

        e->strokes.clear();
        SpectrumEditor::Stroke demo;
        demo.colour = juce::Colour (0xffeea63a).getARGB();
        demo.width = 3.0f;
        demo.points = { { 60.0f, -18.0f }, { 220.0f, -6.0f }, { 1400.0f, -26.0f },
                        { 4200.0f, -10.0f } };
        e->strokes.push_back (demo);

        juce::PNGImageFormat png;
        auto save = [&png] (const juce::Image& img, const juce::File& file)
        {
            file.deleteFile();
            juce::FileOutputStream stream (file);
            if (stream.openedOk())
                png.writeImageToStream (img, stream);
        };

        const juce::File out (shot);
        save (e->createComponentSnapshot (e->getLocalBounds(), false, 1.0f), out);
        save (e->createComponentSnapshot ({ 30, 20, 180, 80 }, false, 4.0f),
              out.getSiblingFile (out.getFileNameWithoutExtension() + "_icon.png"));

        // Same strokes seen through a 200 Hz - 2 kHz zoom: they must be cut at
        // the plot edges instead of sticking to the border.
        e->graphZoomLo = 200.0;
        e->graphZoomHi = 2000.0;
        save (e->createComponentSnapshot ({ (int) e->graph.getX() - 6, (int) e->graph.getY() - 6,
                                            (int) e->graph.getWidth() + 12,
                                            (int) e->graph.getHeight() + 12 },
                                          false, 1.0f),
              out.getSiblingFile (out.getFileNameWithoutExtension() + "_zoom.png"));
        e->resetGraphZoom();

        // Expanded quick-controls panel with a tall bubble hovered so the edge
        // grips are visible in the capture.
        e->graphMenuExpanded = true;
        e->setGraphView (true);
        e->bubbles.clear();
        e->bubbles.push_back ({ "General", "Sub", "Grave", 80.0f, -28.0f, 1.1f, 0, 14.0f });
        e->bubbles.push_back ({ "General", "Kick", "Cuerpo", 180.0f, -18.0f, 0.6f, 0, 0.0f });
        e->hoverBubble = 0;
        save (e->createComponentSnapshot (e->getLocalBounds(), false, 1.0f),
              out.getSiblingFile (out.getFileNameWithoutExtension() + "_panel.png"));

        std::cout << "snapshot " << out.getFullPathName() << "\n";
    }

    // A legacy UserPresets.xml is migrated once into the genre folders,
    // keeping the old XML untouched as a backup.
    {
        auto legacyDir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getChildFile ("spectrum_preset_legacy");
        legacyDir.deleteRecursively();
        assert (legacyDir.createDirectory().wasOk());
        auto legacyXml = legacyDir.getChildFile ("UserPresets.xml");
        const juce::String legacyText = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<UserPresets>
  <UserPreset name="Viejo" artist="Artista viejo" genre="Tech House" favorite="1">
    <PresetContent bubbleGain="1.5" genre="1" element="1" anchor="3" baseSong="1">
      <Preset>
        <Bubble genre="General" element="Sub" name="Sub" hz="55.0" db="-12.0" widthOct="0.5" colour="0"/>
      </Preset>
    </PresetContent>
  </UserPreset>
</UserPresets>)xml";
        assert (legacyXml.replaceWithText (legacyText));
        const auto legacyFolder = legacyDir.getChildFile ("Presets");
        CustomPresets migrated (legacyFolder);
        assert (migrated.load().wasOk());
        assert (migrated.size() == 1);
        assert (migrated.get (0)["name"].toString() == "Viejo");
        assert (migrated.genreAt (0) == "Tech House");
        assert (migrated.isFavoriteAt (0));
        const auto migratedFiles = legacyFolder.getChildFile ("Tech House")
                                       .findChildFiles (juce::File::findFiles, false, "*.scpreset");
        assert (migratedFiles.size() == 1);
        assert (legacyXml.existsAsFile());
        assert (legacyFolder.getChildFile (".migrated_from_xml").existsAsFile());
        // Reloading must not import the legacy file again.
        assert (migrated.load().wasOk());
        assert (migrated.size() == 1);
        legacyDir.deleteRecursively();
    }

    std::cout << "OK carpetas por genero, favoritos, metadatos, burbujas por elemento, "
                 "burbujas visibles, solo por banda, zoom 20 Hz-20 kHz con paneo, "
                 "pincel de anotaciones y barras\n";
    dir.deleteRecursively();
}
