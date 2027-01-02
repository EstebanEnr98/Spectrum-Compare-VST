#include "PluginEditor.h"
#include "Parameters.h"
#include "FissionEngine.h" // Fase 1b: stems IA (Fission)
#include <vector>
#include <utility>
#include <algorithm>
#include <functional>
#include <cmath>
#include <fstream>

/* Release peakcheck marker
0.23
*/

//==============================================================================
// Bubble identity colour. The colour is derived from the instrument name only,
// so the same instrument keeps its colour across sessions and projects while
// every different name gets a different hue.
namespace
{
    juce::uint32 stableNameHash (const juce::String& text)
    {
        juce::uint32 h = 2166136261u;
        for (auto* p = text.toRawUTF8(); *p != 0; ++p)
        {
            h ^= (juce::uint32) (juce::uint8) *p;
            h *= 16777619u;
        }
        return h;
    }

    juce::String canonicalInstrumentName (const juce::String& raw)
    {
        auto lower = raw.trim().toLowerCase();
        juce::String out;
        for (int i = 0; i < lower.length(); ++i)
        {
            const auto c = lower[i];
            if (juce::CharacterFunctions::isLetterOrDigit (c))
                out += juce::String::charToString (c);
        }
        return out;
    }

    juce::Colour instrumentColourFor (const juce::String& raw)
    {
        const auto key = canonicalInstrumentName (raw);

        struct Entry { const char* name; float hue; };
        static const Entry entries[] =
        {
            { "sub",    0.66f }, { "kick",   0.03f }, { "bass",   0.77f },
            { "bajo",   0.77f }, { "snare",  0.34f }, { "caja",   0.34f },
            { "voz",    0.92f }, { "vocal",  0.92f }, { "lead",   0.52f },
            { "hihat",  0.14f }, { "hat",    0.14f }, { "otro",   0.58f },
            { "other",  0.58f }, { "clap",   0.10f }, { "fx",     0.60f },
            { "cymbal", 0.18f }, { "percussion", 0.21f }, { "pad", 0.72f },
            { "piano",  0.48f }, { "keys",   0.48f }, { "guitar", 0.08f },
            { "vocals", 0.92f }
        };

        for (const auto& e : entries)
        {
            const juce::String needle (e.name);
            if (key == needle || key.startsWith (needle))
                return juce::Colour::fromHSV (e.hue, 0.62f, 0.88f, 1.0f);
        }

        const float hue = float (stableNameHash (key) % 360u) / 360.0f;
        return juce::Colour::fromHSV (hue, 0.55f, 0.84f, 1.0f);
    }

    // Best-effort genre for the built-in song presets. The user can override
    // it from the preset menu and the choice is persisted per song index.
    juce::String inferSongGenre (const juce::String& name)
    {
        const auto n = name.toLowerCase();
        if (n.contains ("illenium") || n.contains ("melodic")) return "Melodic Bass";
        if (n.contains ("charlotte") || n.contains ("techno"))   return "Techno";
        if (n.contains ("sigma") || n.contains ("sub focus")
            || n.contains ("culture shock") || n.contains ("drum")) return "Drum & Bass";
        if (n.contains ("sub zero") || n.contains ("sound rush")
            || n.contains ("project one") || n.contains ("hardstyle")) return "Hardstyle";
        if (n.contains ("rauw") || n.contains ("floyy")
            || n.contains ("bad bunny") || n.contains ("reggaeton")) return "Reggaeton";
        if (n.contains ("skrillex") || n.contains ("travis scott")
            || n.contains ("trap")) return "Trap";
        if (n.contains ("swedish house") || n.contains ("fred again")
            || n.contains ("disclosure") || n.contains ("house")) return "House";
        if (n.contains ("sabrina") || n.contains ("halo")) return "Pop";
        return "General";
    }

    juce::uint32 bubbleColourOption (int id)
    {
        switch (id)
        {
            case 1: return 0;                         // automatic
            case 2: return juce::Colour (0xff5aa9e6).getARGB();
            case 3: return juce::Colour (0xff63d29a).getARGB();
            case 4: return juce::Colour (0xffe57070).getARGB();
            case 5: return juce::Colour (0xffe0b84f).getARGB();
            case 6: return juce::Colour (0xffb48df0).getARGB();
            case 7: return juce::Colour (0xffe88fc4).getARGB();
            default: return 0;
        }
    }

    // Groups preset labels like "Vocals Lows", "Vocals Mids" and "Vocals Highs"
    // under one element. Bubbles created by the editor store their element
    // explicitly; this is the fallback for old presets and built-in songs.
    juce::String bubbleElementName (juce::String raw)
    {
        raw = raw.trim();
        const int paren = raw.indexOfChar ('(');
        if (paren > 0)
            raw = raw.substring (0, paren).trim();

        static const char* suffixes[] =
        {
            " lows", " mids", " highs",
            " graves", " medios", " agudos"
        };

        bool changed = true;
        while (changed && raw.isNotEmpty())
        {
            changed = false;
            const auto lower = raw.toLowerCase();
            for (auto* suffix : suffixes)
            {
                const juce::String s (suffix);
                if (lower.endsWith (s))
                {
                    raw = raw.dropLastCharacters (s.length()).trim();
                    changed = true;
                    break;
                }
            }
        }

        return raw;
    }

    juce::String markElementName (const PresetMark& mark)
    {
        const auto element = bubbleElementName (mark.name);
        return element.isNotEmpty() ? element : juce::String ("Otro");
    }

    // v0.84: elementos duplicados eliminados de la lista (sinónimos en dos
    // idiomas o abreviaturas). Los IDs y nombres guardados en sesiones,
    // presets y burbujas viejas se traducen al término que quedó:
    // Bajo->Bass (3->16), Caja->Snare (4->11), Voz->Vocals (5->22),
    // Hat->Hi-hat (10->7), Lead Synth->Lead (17->6). Nuevo: Background Vx (23).
    int migratedElementId (int id)
    {
        switch (id)
        {
            case 3: return 16;
            case 4: return 11;
            case 5: return 22;
            case 10: return 7;
            case 17: return 6;
            default: return id;
        }
    }

    juce::String canonicalElementName (const juce::String& raw)
    {
        const juce::String lower = raw.trim().toLowerCase();
        if (lower == "bajo") return "Bass";
        if (lower == "caja") return "Snare";
        if (lower == "voz") return "Vocals";
        if (lower == "hat") return "Hi-hat";
        if (lower == "lead synth") return "Lead";
        if (lower == "background vocals" || lower == "backing vocals"
            || lower == "bkg vocals" || lower == "background vx")
            return "Background Vx";
        return raw.trim();
    }

    constexpr double kGraphZoomMinHz = 20.0;
    constexpr double kGraphZoomMaxHz = 20000.0;
}

//==============================================================================
// v0.84 (auditoria): el estado por-binario vive ahora en LegacyBinState
// (miembro del editor, ver PluginEditor.h). Antes eran globales
// `inline static` compartidos entre instancias: dos editores abiertos se
// pisaban las curvas entre si.

// Fixed analysis ranges used by the band view and the band audition menu.
static constexpr int kBandRangeCount = 10;
static const float kBandRangeLow[kBandRangeCount]  = { 20, 60, 120, 250, 500, 1000, 2000, 4000, 8000, 12000 };
static const float kBandRangeHigh[kBandRangeCount] = { 60, 120, 250, 500, 1000, 2000, 4000, 8000, 12000, 20000 };

static juce::String bandRangeLabel (int index)
{
    if (index < 0 || index >= kBandRangeCount) return {};
    return juce::String (int (kBandRangeLow[index]))
         + juce::String::fromUTF8 ("\xe2\x80\x93")
         + juce::String (int (kBandRangeHigh[index])) + " Hz";
}

static constexpr int kNumBins = SpectrumProcessor::bins;

void initBinState (LegacyBinState& st)
{
    if (st.initialized) return;
    for (int i = 0; i < SpectrumProcessor::bins; ++i)
    {
        st.binSmoothed[size_t (i)] = -200.0f;
        st.binPeak[size_t (i)] = -200.0f;
        st.binAveraged[size_t (i)] = -200.0f;
        st.binPower[size_t (i)] = -200.0f;
        st.binHeld[size_t (i)] = -200.0f;
        st.binHeldUntil[size_t (i)] = 0.0;
        st.refBinSmoothed[size_t (i)] = -200.0f;
        st.refBinPeak[size_t (i)] = -200.0f;
        st.refBinPower[size_t (i)] = -200.0f;
        st.refBinHeld[size_t (i)] = -200.0f;
        st.refBinHeldUntil[size_t (i)] = 0.0;
        st.binInfPower[size_t (i)] = 0.0;
        st.refBinInfPower[size_t (i)] = 0.0;
    }
    st.infFrames = 0;
    st.initialized = true;
}

//==============================================================================
// Color palettes for Logic vs T-Racks modes
namespace Colors
{
    // Shared
    const juce::Colour panelBg { 0xff2b2b2b };
    const juce::Colour textMain { 0xffd7e7df };
    const juce::Colour textDim { 0xff9bafbd };

    // Logic mode (UltimateReference original - Logic spectrometer look)
    const juce::Colour logicBarGradTop { 0xff6da8d0 };
    const juce::Colour logicBarGradBot { 0xff6da8d0 };
    const juce::Colour logicBarEdge { 0xff6da8d0 };
    const juce::Colour logicHoldLine { 0xffd7edf8 };
    const juce::Colour logicOverlay { 0xffddb766 };
    const juce::Colour logicPresetBar { 0x8851d8ae };
    const juce::Colour logicSepGradTop { 0xff156068 };
    const juce::Colour logicSepGradBot { 0xff153753 };

    // T-Racks mode (MeteringClone RTA look - same FFT engine, different aesthetic)
    const juce::Colour trBarGradTop { 0xff00e8ff };
    const juce::Colour trBarGradBot { 0xff0069be };
    const juce::Colour trBarEdge { 0xff107783 };
    const juce::Colour trHoldLine { 0xffd7edf8 };
    const juce::Colour trOverlay { 0xffffaa00 };
    const juce::Colour trPresetBar { 0x8851d8ae };
    const juce::Colour trSepGradTop { 0xff156068 };
    const juce::Colour trSepGradBot { 0xff153753 };
}

//==============================================================================
// Bottom reference slot strip (BluPrint model: 8 slots + arrow handle).
void ReferenceSlotBar::refresh()
{
    repaint();
}

juce::Rectangle<int> ReferenceSlotBar::arrowBounds() const
{
    return getLocalBounds().removeFromLeft (26);
}

juce::Rectangle<int> ReferenceSlotBar::slotBounds (int index) const
{
    const int slots = SpectrumProcessor::maxReferenceSlots;
    auto area = getLocalBounds().withTrimmedLeft (30).reduced (2, 3);
    const int w = juce::jmax (1, area.getWidth() / slots);
    auto r = area.removeFromLeft (w * (index + 1));
    return r.removeFromRight (w).reduced (2, 0);
}

int ReferenceSlotBar::slotAt (juce::Point<int> p) const
{
    for (int i = 0; i < SpectrumProcessor::maxReferenceSlots; ++i)
        if (slotBounds (i).contains (p))
            return i;
    return -1;
}

void ReferenceSlotBar::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff1a1a1a)); // v0.84: paleta C
    g.fillRoundedRectangle (b.reduced (1.0f), 5.0f);
    g.setColour (juce::Colour (0xff333333));
    g.drawRoundedRectangle (b.reduced (1.0f), 5.0f, 1.0f);

    // Arrow handle: up when the pane is closed, down when it is open.
    auto a = arrowBounds().toFloat().reduced (6.0f, 7.0f);
    g.setColour (hoverArrow ? juce::Colours::white : juce::Colour (0xff9a9a9a)); // v0.84: paleta C (sin naranja)
    juce::Path arrow;
    const float cx = a.getCentreX(), cy = a.getCentreY();
    if (paneOpen)
    {
        arrow.addTriangle (cx - 6.0f, cy - 3.0f, cx + 6.0f, cy - 3.0f, cx, cy + 5.0f);
    }
    else
    {
        arrow.addTriangle (cx - 6.0f, cy + 3.0f, cx + 6.0f, cy + 3.0f, cx, cy - 5.0f);
    }
    g.fillPath (arrow);

    const int activeIndex = processor.activeReferenceIndex();

    for (int i = 0; i < SpectrumProcessor::maxReferenceSlots; ++i)
    {
        auto r = slotBounds (i).toFloat();
        const auto name = processor.referenceName (i);
        const bool loaded = name.isNotEmpty();
        const bool isActive = loaded && i == activeIndex;

        // v0.84: misma paleta C que el resto de la interfaz (relleno plano
        // 232323 / vacio 1a1a1a, borde 333333); la ranura activa se marca
        // solo con texto blanco en negrita y la raya de acento inferior,
        // como los JoinedButton (chau marron 3a3020 / naranja eea63a).
        auto fill = loaded ? juce::Colour (0xff232323) : juce::Colour (0xff1a1a1a);
        if (hoverSlot == i) fill = fill.brighter (0.18f);

        g.setColour (fill);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (loaded ? juce::Colour (0xff333333) : juce::Colour (0xff2b2b2b));
        g.drawRoundedRectangle (r, 4.0f, 1.0f);

        if (isActive)
        {
            const float uy = r.getBottom() - 3.5f;
            g.setColour (accentColourValue.withAlpha (0.30f));
            g.fillRect (r.getX() + 3.0f, uy - 1.0f, juce::jmax (0.0f, r.getWidth() - 6.0f), 4.0f);
            g.setColour (accentColourValue.withAlpha (0.95f));
            g.fillRect (r.getX() + 3.0f, uy, juce::jmax (0.0f, r.getWidth() - 6.0f), 2.0f);
        }

        auto text = r.reduced (6.0f, 1.0f);
        g.setFont (juce::Font (juce::FontOptions (9.5f)));
        g.setColour (isActive ? juce::Colours::white : juce::Colour (0xff8a8a8a)); // v0.84: paleta C
        g.drawText (juce::String (i + 1),
                    text.removeFromLeft (11.0f).toNearestInt(),
                    juce::Justification::centredLeft, false);

        g.setFont (juce::Font (juce::FontOptions (10.5f, isActive ? juce::Font::bold
                                                                  : juce::Font::plain)));
        g.setColour (loaded ? juce::Colour (0xffe0e0e0) : juce::Colour (0xff7a7a7a));
        g.drawText (loaded ? name : juce::String (juce::CharPointer_UTF8 ("Vac\xc3\xado")),
                    text.toNearestInt(), juce::Justification::centredLeft, true);

        if (loaded)
        {
            for (int lp = 0; lp < SpectrumProcessor::referenceLoopPoints; ++lp)
                if (processor.referenceLoopPointSet (lp))
                {
                    g.setColour (accentColourValue.withAlpha (0.85f)); // v0.84: paleta C (acento del engranaje)
                    g.fillEllipse (r.getRight() - 9.0f, r.getCentreY() - 1.6f, 3.2f, 3.2f);
                    break;
                }
        }
    }
}

void ReferenceSlotBar::mouseDown (const juce::MouseEvent& e)
{
    if (arrowBounds().contains (e.getPosition()))
    {
        if (onTogglePane) onTogglePane();
        return;
    }

    const int index = slotAt (e.getPosition());
    if (index < 0)
        return;

    const bool loaded = processor.referenceName (index).isNotEmpty();

    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu menu;
        menu.addItem (1, loaded ? juce::String (juce::CharPointer_UTF8 ("Reemplazar referencia..."))
                                : juce::String (juce::CharPointer_UTF8 ("Cargar referencia...")));
        if (loaded)
            menu.addItem (2, juce::String (juce::CharPointer_UTF8 ("Quitar de la ranura")));
        menu.addItem (3, juce::String (juce::CharPointer_UTF8 ("Abrir panel de referencia")));
        menu.addItem (4, scUtf8 ("Recomendar desde el banco...")); // v0.82
        if (loaded)
            menu.addItem (5, scUtf8 ("Agregar esta referencia al banco")); // v0.82

        juce::Component::SafePointer<ReferenceSlotBar> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                            [safe, index] (int chosen)
                            {
                                if (! safe) return;
                                if (chosen == 1 && safe->onLoadSlot) safe->onLoadSlot (index);
                                else if (chosen == 2 && safe->onRemoveSlot) safe->onRemoveSlot (index);
                                else if (chosen == 3)
                                {
                                    if (safe->onSelectSlot) safe->onSelectSlot (index);
                                    if (safe->onOpenPane) safe->onOpenPane (); // v0.84: este item abre si o si
                                }
                                else if (chosen == 4 && safe->onRecommendBank) safe->onRecommendBank();
                                else if (chosen == 5 && safe->onAddSlotToBank) safe->onAddSlotToBank (index);
                            });
        return;
    }

    if (! loaded)
    {
        if (onLoadSlot) onLoadSlot (index);
    }
    else if (onSelectSlot)
    {
        onSelectSlot (index);
    }
}

void ReferenceSlotBar::mouseMove (const juce::MouseEvent& e)
{
    const bool nowArrow = arrowBounds().contains (e.getPosition());
    const int nowSlot = slotAt (e.getPosition());
    if (nowArrow != hoverArrow || nowSlot != hoverSlot)
    {
        hoverArrow = nowArrow;
        hoverSlot = nowSlot;
        repaint();
    }
}

void ReferenceSlotBar::mouseExit (const juce::MouseEvent&)
{
    if (hoverArrow || hoverSlot >= 0)
    {
        hoverArrow = false;
        hoverSlot = -1;
        repaint();
    }
}

juce::String ReferenceSlotBar::getTooltip()
{
    if (hoverArrow)
        return juce::String (juce::CharPointer_UTF8 ("Clic para abrir/cerrar el \xc3\xa1rea de referencia"));

    if (hoverSlot >= 0)
    {
        const auto name = processor.referenceName (hoverSlot);
        if (name.isEmpty())
            return juce::String (juce::CharPointer_UTF8 ("Ranura ")) + juce::String (hoverSlot + 1)
                 + juce::String (juce::CharPointer_UTF8 (" vac\xc3\xad" "a. Clic para cargar una referencia."));

        return juce::String (juce::CharPointer_UTF8 ("Ranura ")) + juce::String (hoverSlot + 1)
             + ": " + name
             + juce::String (juce::CharPointer_UTF8 (". Clic para comparar; clic derecho para m\xc3\xa1s opciones."));
    }
    return {};
}

//==============================================================================
SpectrumEditor::SpectrumEditor (SpectrumProcessor& p)
    : AudioProcessorEditor (&p), processor (p), settingsPanel (processor.getApvts())
{
    // Wire the custom (non-APVTS) settings rows: Delta view + General actions.
    settingsPanel.customToggleState = [this] (const juce::String& k) -> bool
    {
        if (k == "deltaCurve") return deltaCurveEnabled;
        if (k == "deltaAvg")   return referenceAverageEnabled;
        if (k == "tonal")      return tonalEnabled;
        if (k == "tonalOnly")  return tonalOnly; // v0.81
        if (k == "eqSuggest")  return eqSuggestEnabled;
        if (k == "eqWide")     return eqWideZone; // v0.81
        if (k == "snapShow")   return snapEnabled;
        if (k == "refNormLufs") return int (processor.getUiSetting ("refNormLufs", 1)) != 0;
        return false;
    };
    settingsPanel.onCustomToggle = [this] (const juce::String& k, bool v)
    {
        if      (k == "deltaCurve") setDeltaCurveEnabled (v);
        else if (k == "deltaAvg")   setReferenceAverageEnabled (v);
        else if (k == "refNormLufs") { processor.setUiSetting ("refNormLufs", v); repaint(); }
        else if (k == "tonal")       setTonalEnabled (v);
        else if (k == "tonalOnly")   setTonalOnly (v); // v0.81
        else if (k == "eqSuggest")  setEqSuggestEnabled (v);
        else if (k == "eqWide")     setEqWideZone (v); // v0.81
        else if (k == "snapShow")   setSnapEnabled (v);
    };
    settingsPanel.onCustomAction = [this] (const juce::String& k)
    {
        if      (k == "about")        showAboutBox();
        else if (k == "png")          exportGraphPng();
        else if (k == "csv")          exportGraphCsv();
        else if (k == "fingerprints") showFingerprintTable();
        else if (k == "state")        showStatusDump();
        else if (k == "coach")        showReferenceCoach();
        else if (k == "qcHtml")       exportQcHtml();
        else if (k == "qcPdf")        exportQcPdf();
        else if (k == "abx")          startAbxTrial();
        else if (k == "lufsReset")    { processor.resetLoudnessMeasurement(); status.setText ("Medicion LUFS reiniciada", juce::dontSendNotification); }
        else if (k == "resetBands")   { resetBandState(); repaint(); status.setText ("Estado de bandas reiniciado", juce::dontSendNotification); } // v0.84: reemplaza el botón Reset de la franja normal
        else if (k == "snapCapture")  captureSnapshot();
        else if (k == "eqCopy")       copyEqSuggestToClipboard();
    };
    refOpacityMul = juce::jlimit (0.1f, 1.6f, float (int (processor.getUiSetting ("refOpacity", 100))) * 0.01f); // v0.84: Ajustes > Analyzer (defecto 100 %, maximo 160 %)
    { static const float menuSizes[] = { 17.0f, 20.0f, 23.0f, 26.0f }; menuLookAndFeel.itemFontSize = menuSizes[juce::jlimit (0, 3, int (processor.getUiSetting ("menuTextSizeIdx", 1)))]; } // v0.84: Ajustes > General (defecto Grande 20 px: la letra era poco legible)
    partsMenuLookAndFeel.itemFontSize = 14.0f; // v0.84: menu de partes y renombre de stems, fijo chico (antes salia enorme)
    settingsPanel.customComboState = [this] (const juce::String& key) -> int
    {
        if (key == "eqAvg")     return eqAvgIdx; // v0.81
        if (key == "eqDead")    return eqDeadIdx; // v0.81
        if (key == "deltaView")   return deltaViewMode;
        if (key == "deltaRead")   return int (processor.getUiSetting ("deltaReadMode", 0));
        if (key == "deltaWindow") return int (processor.getUiSetting ("deltaWindow", 0));
        if (key == "accent")    return juce::jlimit (0, 5, int (processor.getUiSetting ("uiAccent", 0))); // v0.84: Ajustes > General
        if (key == "refColour")
        {
            static const juce::uint32 palette[] = { 0xffeaa63a, 0xff6cc0e0, 0xff63d29a, 0xffe88fc4, 0xffe0b84f, 0xfff0f6fa };
            const int custom = int (processor.getUiSetting ("refGraphColour", 0));
            for (int i = 0; i < 6; ++i)
                if (custom == int (palette[i])) return i + 1;
            return 0;
        }
        if (key == "refOpacity") // v0.84: 160 % (maximo) .. 10 %; defecto 100 %
        {
            const int pct = juce::jlimit (10, 160, int (processor.getUiSetting ("refOpacity", 100)));
            if (pct >= 160) return 0;
            if (pct >= 140) return 1;
            if (pct >= 120) return 2;
            return juce::jlimit (3, 12, 3 + (100 - pct) / 10);
        }
        if (key == "menuText") return juce::jlimit (0, 3, int (processor.getUiSetting ("menuTextSizeIdx", 1))); // v0.84: Ajustes > General
        return 0;
    };
    settingsPanel.onCustomCombo = [this] (const juce::String& key, int v)
    {
        if      (key == "eqAvg")       setEqAvgIdx (v); // v0.81
        else if (key == "eqDead")      setEqDeadIdx (v); // v0.81
        if      (key == "deltaView")   setDeltaViewMode (v);
        else if (key == "deltaRead")   { processor.setUiSetting ("deltaReadMode", v); repaint(); }
        else if (key == "deltaWindow") { processor.setUiSetting ("deltaWindow", v);   repaint(); }
        else if (key == "accent")      setAccentColor (v); // v0.84: clampa 0..5, aplica y repinta
        else if (key == "refColour")
        {
            static const juce::uint32 palette[] = { 0xffeaa63a, 0xff6cc0e0, 0xff63d29a, 0xffe88fc4, 0xffe0b84f, 0xfff0f6fa };
            processor.setUiSetting ("refGraphColour", v >= 1 && v <= 6 ? int (palette[v - 1]) : 0);
            repaint();
        }
        else if (key == "refOpacity") // v0.84: Ajustes > Analyzer (160 % el mas opaco, 10 % el mas transparente)
        {
            static const int pcts[] = { 160, 140, 120, 100, 90, 80, 70, 60, 50, 40, 30, 20, 10 };
            const int pct = pcts[juce::jlimit (0, 12, v)];
            processor.setUiSetting ("refOpacity", pct);
            refOpacityMul = float (pct) * 0.01f;
            repaint();
        }
        else if (key == "menuText") // v0.84: Ajustes > General, tamano del texto de menus
        {
            static const float menuSizes[] = { 17.0f, 20.0f, 23.0f, 26.0f };
            const int idx = juce::jlimit (0, 3, v);
            processor.setUiSetting ("menuTextSizeIdx", idx);
            menuLookAndFeel.itemFontSize = menuSizes[idx];
        }
    };

    // Add all UI components
    addAndMakeVisible (signalMeter);
    addAndMakeVisible (meterArrow);
    meterArrow.onClick = [this] { setMeterCollapsed (! meterCollapsed); };
    signalMeter.style = juce::jlimit (0, 2, int (processor.getUiSetting ("meterStyle", 0)));
    meterCollapsed = bool (processor.getUiSetting ("meterCollapsed", false));
    signalMeter.setVisible (! meterCollapsed);
    meterArrow.setCollapsed (meterCollapsed);

    // v0.42: pestanas de visualizacion y modo oscuro (preferencia guardada).
    addAndMakeVisible (vizTabBar);
    for (auto* c : vizPanelPtrs()) addChildComponent (*c);
    {   // Stereo Image: fuente de datos del panel (arrays fijos, direcciones estables)
        stereoData.mixBal = widthMixBal.data();
        stereoData.refBal = widthRefBal.data();
        stereoData.mixWid = widthMixBand.data();
        stereoData.refWid = widthRefBand.data();
        stereoData.mixHas = widthMixValid.data();
        stereoData.refHas = widthRefValid.data();
        stereoData.bandHz = widthBandHz.data();
        stereoPanel.setSource (&stereoData);
    }
    vizTabBar.onSelect = [this] (VizTab t) { toggleModule (t); }; // v0.69: cada icono muestra/oculta su modulo
    vizTabBar.onCollapseToggle = [this] (bool c) { processor.setUiSetting ("vizTabsCollapsed", c); resized(); }; // v0.84: al minimizar, los modulos ganan el alto
    vizTabBar.setCollapsed (bool (processor.getUiSetting ("vizTabsCollapsed", false))); // v0.84

    // v0.80: sub-menus visuales por modulo (franja bajo su modulo en la pila).
    addAndMakeVisible (meterSubBar);
    addAndMakeVisible (phaseSubBar);
    addAndMakeVisible (spectroSubBar);
    meterSubBar.addAndMakeVisible (meterPreset);
    phaseSubBar.addAndMakeVisible (phaseModeBtn);
    phaseSubBar.addAndMakeVisible (phaseResetBtn);
    spectroSubBar.addAndMakeVisible (spectroFftBtn);
    spectroSubBar.addAndMakeVisible (spectroWinBtn);
    spectroSubBar.addAndMakeVisible (spectroChanBtn);
    spectroSubBar.addAndMakeVisible (spectroHoldBtn); // v0.84
    spectroSubBar.addAndMakeVisible (spectroClearBtn); // v0.84 opcion C
    spectroSubBar.addAndMakeVisible (spectroDrLabel); // v0.84 opcion C
    spectroSubBar.addAndMakeVisible (spectroLufsLabel); // v0.84 opcion C
    phaseSubBar.addAndMakeVisible (phaseCorrLabel); // v0.84
    meterSubBar.addAndMakeVisible (meterDeltaLabel); // v0.84
    phaseCorrLabel.setFont (juce::Font (juce::FontOptions (12.0f)));
    phaseCorrLabel.setColour (juce::Label::textColourId, juce::Colour (0xffa8a8a8));
    phaseCorrLabel.setInterceptsMouseClicks (false, false);
    meterDeltaLabel.setFont (juce::Font (juce::FontOptions (12.0f)));
    meterDeltaLabel.setColour (juce::Label::textColourId, juce::Colour (0xffa8a8a8));
    meterDeltaLabel.setInterceptsMouseClicks (false, false);
    // v0.84 opcion C: lecturas del espectrograma en celeste (como el eje)
    spectroDrLabel.setFont (juce::Font (juce::FontOptions (12.0f)));
    spectroDrLabel.setColour (juce::Label::textColourId, juce::Colour (0xff9fd8ff));
    spectroDrLabel.setInterceptsMouseClicks (false, false);
    spectroDrLabel.setText ("DR14: --", juce::dontSendNotification);
    spectroLufsLabel.setFont (juce::Font (juce::FontOptions (12.0f)));
    spectroLufsLabel.setColour (juce::Label::textColourId, juce::Colour (0xff9fd8ff));
    spectroLufsLabel.setInterceptsMouseClicks (false, false);
    spectroLufsLabel.setText ("LUFS-M: --", juce::dontSendNotification);

    meterPreset.addItemList (juce::StringArray ("Personalizado", "EBU R128 (-23 LUFS)",
                                                "ATSC A/85 (-24 LUFS)", "Streaming (-14 LUFS)",
                                                "Podcast (-16 LUFS)", "Ref. B (en vivo)"), 1); // v0.84: id 6 = preset idx 5, sigue el LUFS/TP de B en vivo
    meterPreset.setSelectedId (processor.uiChoice (ParamIDs::loudnessTargetPreset) + 1,
                               juce::dontSendNotification);
    meterPreset.setTooltip (scUtf8 ("Preset de entrega LUFS (aplica target y techo true-peak)"));
    meterPreset.onChange = [this]
    {
        processor.getApvts().getParameterAsValue (ParamIDs::loudnessTargetPreset) = meterPreset.getSelectedId() - 1;
    };
    auto cycleChoiceParam = [this] (const char* id, int count, int dir = 1)
    {
        auto* par = dynamic_cast<juce::AudioParameterChoice*> (processor.getApvts().getParameter (id));
        const int idx = par != nullptr ? par->getIndex() : 0;
        const int next = count > 0 ? ((idx + dir) % count + count) % count : 0;
        processor.getApvts().getParameterAsValue (id) = next;
        return next;
    };
    phaseModeBtn.setTooltip (scUtf8 ("Modo del scope de fase (clic o rueda: Lissajous / Polar / XY)"));
    phaseModeBtn.onClick = [this, cycleChoiceParam] { cycleChoiceParam (ParamIDs::phaseScopeDisplayMode, 3); };
    phaseModeBtn.onWheel = [this, cycleChoiceParam] (int dir) { cycleChoiceParam (ParamIDs::phaseScopeDisplayMode, 3, dir); };
    phaseResetBtn.setTooltip (scUtf8 ("Reiniciar el chequeo de fase/mono (correlacion, caida a mono, energia de lado)"));
    phaseResetBtn.onClick = [this]
    {
        processor.requestPhaseStatsReset();
        status.setText (scUtf8 ("Chequeo de fase reiniciado"), juce::dontSendNotification);
    };
    spectroFftBtn.setTooltip (scUtf8 ("Tamano FFT del espectrograma (cicla)"));
    spectroFftBtn.onClick = [this, cycleChoiceParam] { cycleChoiceParam (ParamIDs::spectrogramFFTSize, 5); };
    spectroWinBtn.setTooltip (scUtf8 ("Ventana del espectrograma (cicla)"));
    spectroWinBtn.onClick = [this, cycleChoiceParam] { cycleChoiceParam (ParamIDs::spectrogramFFTWindow, 5); };
    spectroChanBtn.setTooltip (scUtf8 ("Canal del espectrograma (cicla: L+R / L / R)"));
    spectroChanBtn.onClick = [this, cycleChoiceParam] { cycleChoiceParam (ParamIDs::spectrogramChannelMode, 3); };
    // v0.84: congelar (hold infinito on/off) y solape FFT a mano en la sub-bar.
    spectroHoldBtn.setClickingTogglesState (true);
    spectroHoldBtn.setTooltip (scUtf8 ("Congelar el espectrograma (hold infinito). Los tiempos finos (1s/2s/3s/10s) estan en Ajustes > Spectrogram > Hold"));
    spectroHoldBtn.onClick = [this]
    {
        processor.getApvts().getParameterAsValue (ParamIDs::spectrogramHold) = spectroHoldBtn.getToggleState() ? 5 : 0;
    };
    // v0.84 opcion C: Limpiar borra la historia (mismo mecanismo que al
    // cambiar la configuracion: specClearPending lo aplica el hilo spec).
    spectroClearBtn.setTooltip (scUtf8 ("Borra toda la historia del espectrograma"));
    spectroClearBtn.onClick = [this] { processor.specClearPending.store (true, std::memory_order_relaxed); };
    syncSubBarLabels();
    for (auto& sp : modSplitters)
        addAndMakeVisible (sp); // v0.69: divisores entre modulos, arriba de los paneles
    for (int i = 0; i < 5; ++i)
    {
        const int idx = i;
        modSplitters[i].onDrag = [this, idx] (int dy) { dragModuleBoundary (idx, dy); };
        modSplitters[i].onDragEnd = [this] { saveModSettings(); };
    }
    // v0.84: manijas de layout libre 2D (mover / lock / resize) por modulo.
    for (int i = 0; i < 6; ++i)
    {
        const int idx = i;
        // v0.84: 8 zonas invisibles (esquinas y bordes estilo Windows).
        static const int zoneMasks[8] = { 5, 4, 6, 2, 10, 8, 9, 1 }; // NW N NE E SE S SW W
        static const juce::MouseCursor::StandardCursorType zoneCursors[8] =
        {
            juce::MouseCursor::TopLeftCornerResizeCursor,    // NW
            juce::MouseCursor::TopEdgeResizeCursor,          // N
            juce::MouseCursor::TopRightCornerResizeCursor,   // NE
            juce::MouseCursor::RightEdgeResizeCursor,        // E
            juce::MouseCursor::BottomRightCornerResizeCursor,// SE
            juce::MouseCursor::BottomEdgeResizeCursor,       // S
            juce::MouseCursor::BottomLeftCornerResizeCursor, // SW
            juce::MouseCursor::LeftEdgeResizeCursor          // W
        };
        for (int z = 0; z < 8; ++z)
        {
            auto& zh = modResizeZones[size_t (i)][size_t (z)];
            addAndMakeVisible (zh);
            zh.modIdx = idx;
            zh.mode = zoneMasks[z];
            zh.setMouseCursor (zoneCursors[z]);
            zh.onResize = [this] (int m, int dx, int dy, int mask) { resizeModuleBy (m, dx, dy, mask); };
            zh.onDragEnd = [this] (int) { saveModSettings(); };
            zh.onHover = [this] (int m, bool entered) { setHoveredModule (m, entered); };
        }
    }

    layoutChooser.templates = layoutTemplateDefs(); // v0.84: selector Snap
    layoutChooser.onPick = [this] (int t) { applyLayoutTemplate (t); };
    addAndMakeVisible (layoutChooser);
    layoutChooser.setVisible (false);

    restoreModSettings(); // v0.69: visibilidad/alturas de la ultima sesion (o migracion v0.68)
    applyModVisibility();
    setSize (1040, 780);
    setResizable (true, true);
    setResizeLimits (800, 650, 1800, 1200);
    setOpaque (true);
    setLookAndFeel (&menuLookAndFeel);
    juce::LookAndFeel::setDefaultLookAndFeel (&menuLookAndFeel); // v0.84: todo PopupMenu (engranaje, presets, references) usa el tema neutro, no el default azulado de JUCE

    // Style combo boxes
    juce::ComboBox* comboBoxes[] = {&analyzerProfile, &mode, &hold, &refs, &element,
                                    &bands, &top, &range, &rate, &songs, &tilt, &anchor, &zoom, &detail, &channel, &axis, &graphHeight,
                                    &plotStyle, &smoothing, &presetAdapt, &meterPreset};
    for (auto* c : comboBoxes)
    {
        if (c->getParentComponent() == nullptr) // v0.80: no reparentar hijos de sub-barras
            addAndMakeVisible (c);
        c->setColour (juce::ComboBox::backgroundColourId, Colors::panelBg);
        c->setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff333333)); // borde C
        c->setColour (juce::ComboBox::textColourId, Colors::textMain);
        // v0.39: la rueda cambia la opcion sin desplegar el menu.
        c->setScrollWheelEnabled (true);
    }

    // Style buttons
    juce::Button* buttons[] = {&load, &ab, &add, &clear, &reset, &graphOnly, &settings,
                               &presetPrev, &presetNext, &presetActions, &saveButton, &favoriteButton,
                               &undoButton, &redoButton, &editButton, &topStemsButton, &graphMenuToggle, &layoutButton,
                               &peakHoldButton,
                               &stereoButton, &monoButton, &sideButton, &hpFilterBtn, &bpFilterBtn, &lpFilterBtn, &filterBoxBtn, &tonalButton, &tonalOnlyButton,
                               &listenPresetBtns[0], &listenPresetBtns[1], &listenPresetBtns[2], &listenPresetBtns[3], &listenPresetBtns[4], &listenPresetBtns[5], // v0.84: misma gama neutra que HP/BP/LP (sin el azulado default de JUCE)
                               &eqButton, &snapButton, &midQuickButton, &sideQuickButton, &stereoQuickButton, &leftQuickButton, &rightQuickButton, &channelMonoIconBtn, &channelStereoIconBtn, &phaseModeBtn, &phaseResetBtn, &spectroFftBtn, &spectroWinBtn, &spectroChanBtn, &spectroHoldBtn, &spectroClearBtn, &freezeButton, &overlayButton, &deltaButton, &widthButton, // P1 ancho
                               &refEditor};
    for (auto* b : buttons)
    {
        if (b->getParentComponent() == nullptr) // v0.80: no reparentar hijos de sub-barras
            addAndMakeVisible (b);
        b->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff232323)); // estilo C: plano
        b->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff232323));
        b->setColour (juce::TextButton::textColourOffId, juce::Colour (0xff969696)); // estilo C: tenue
        b->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    }

    for (auto* s : { &menuGainA, &menuGainB, &menuGainTrack })
        addAndMakeVisible (s);
    // v0.84: status y displayGain ya no se muestran (sin fader ni leyenda
    // sobre el grafico); quedan como estado interno no visible: el valor
    // de displayGain (bubbleGain) se sigue guardando/cargando igual para
    // que sesiones y presets se vean tal cual.
    addAndMakeVisible (referenceSlots);
    displayGain.setSliderStyle (juce::Slider::LinearHorizontal);
    displayGain.setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 24);
    displayGain.setRange (-36.0, 36.0, 0.5);
    displayGain.setValue (0.0, juce::dontSendNotification);
    displayGain.setTextValueSuffix (" dB");
    displayGain.setColour (juce::Slider::textBoxTextColourId, Colors::textMain);
    displayGain.setColour (juce::Slider::trackColourId, juce::Colour (0xff72add0));
    displayGain.onValueChange = [this] { repaint(); };
    displayGain.setTooltip (scUtf8 ("Ganancia burbujas: desplaza las burbujas y marcas del preset en dB"));

    // Populate combo boxes
    // Explicit IDs keep saved sessions readable. The four RMS timings follow
    // TDR Prism's plot detection timing: Fast, Default, Gentle, Slow and
    // Infinite (the latter integrates the input to infinity). IDs 1/2/5 keep
    // their old meaning (slow/fast/default), so saved sessions stay valid.
    mode.addItem ("RMS Slow (1 s)", 1);
    mode.addItem (scUtf8 ("RMS Default (300 ms)"), 5);
    mode.addItem (scUtf8 ("RMS Fast (100 ms)"), 2);
    mode.addItem ("RMS Gentle (600 ms)", 6);
    mode.addItem ("RMS Infinite", 7);
    mode.addItem ("Peak", 3);
    mode.addItem ("Peak + RMS", 4);
    mode.setSelectedId (3);

    // Plot styles recovered from TDR Prism (Line|Half Fill|Fill|XRay) plus
    // the classic bar view of this plugin.
    plotStyle.addItem ("Barras", 1);
    plotStyle.addItem (scUtf8 ("Línea"), 2);
    plotStyle.addItem ("Fill", 3);
    plotStyle.addItem ("Half Fill", 4);
    plotStyle.addItem ("XRay", 5);
    plotStyle.setSelectedId (1);
    plotStyle.setTooltip (scUtf8 ("Forma del trazado: barras, línea o relleno bajo la curva"));

    // Spectral smoothing, also recovered from TDR Prism. Human uses an ERB
    // auditory-filter kernel instead of a fixed fractional-octave width.
    smoothing.addItem (scUtf8 ("Sin suavizado"), 1);
    smoothing.addItem ("1 octava", 2);
    smoothing.addItem (scUtf8 ("1/3 octava"), 3);
    smoothing.addItem (scUtf8 ("1/6 octava"), 4);
    smoothing.addItem (scUtf8 ("1/12 octava"), 5);
    smoothing.addItem (scUtf8 ("Humano (ERB)"), 6);
    smoothing.setSelectedId (1);
    smoothing.setTooltip (scUtf8 ("Suavizado espectral del trazado; Humano usa el modelo auditivo ERB"));

    hold.addItemList ({"Apagado", "1 s", "2 s", "3 s", "10 s", "Infinito"}, 1);
    hold.setSelectedId (1);

    // v0.50: el desplegable de hold ya no se muestra (era redundante con el
    // boton Hold ON/OFF, que ahora muestra el tiempo y lo cambia con la
    // rueda del mouse; el combo queda como estado interno oculto).
    // v0.76 (rebuild 3): eliminado el selector de filtros (1/3, 1/6, 1/12 oct)
    // de la barra rapida: era dependiente de barras/detalle (mismo parametro
    // RTA); la densidad se cambia una sola vez desde alli.

    peakHoldButton.setClickingTogglesState (true);
    peakHoldButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff4b3b1f));
    peakHoldButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffffd98a));
    // Apagado bien visible: fondo casi negro y texto gris (antes el estado
    // apagado se confundia con el encendido).
    peakHoldButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1d1d1d));
    peakHoldButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff6a6a6a));
    peakHoldButton.setTooltip (scUtf8 ("Peak hold: rueda del mouse para cambiar el tiempo "
                                       "(Apagado, 1 s, 2 s, 3 s, 10 s, Infinito); clic: encender/apagar"));
    peakHoldButton.onClick = [this]
    {
        if (peakHoldButton.getToggleState())
        {
            if (hold.getSelectedId() == 1)
                hold.setSelectedId (holdBeforeOff > 1 ? holdBeforeOff : 3,
                                    juce::sendNotificationSync);
        }
        else
        {
            if (hold.getSelectedId() != 1)
                holdBeforeOff = hold.getSelectedId();
            hold.setSelectedId (1, juce::sendNotificationSync);
        }
        updatePeakHoldButton();
    };
    updatePeakHoldButton();

    bands.addItemList ({"31", "63", "127"}, 1);
    bands.setSelectedId (2);

    top.addItemList ({"+10 dB", "+5 dB", "0 dB", "-5 dB"}, 1);
    top.setSelectedId (3);

    range.addItemList ({"40 dB", "60 dB", "80 dB", "100 dB", "50 dB", "90 dB", "130 dB"}, 1);
    range.setSelectedId (5);

    rate.addItemList ({"5 dB/s", "11.8 dB/s", "24 dB/s", "48 dB/s", "250 ms (240 dB/s)",
                       "500 ms (120 dB/s)", "1000 ms (60 dB/s)", "18 dB/s (exp)", "20 dB/s (exp)", "22 dB/s (exp)"}, 1);
    rate.setSelectedId (2);

    analyzerProfile.addItem ("Logic", 1);
    analyzerProfile.addItem ("T-Racks", 2);
    analyzerProfile.setTextWhenNothingSelected ("Personalizado");
    analyzerProfile.setTooltip (scUtf8 ("Selecciona ajustes iniciales del analizador; no cambia la estética ni el audio"));

    genre.addItemList ({"General", "Pop", "Rock", "Hip-hop", "House", "Techno", "Drum & Bass"}, 1);
    genre.setSelectedId (1);

    element.addItem ("Todos", kAllInstrumentsId);
    // v0.84: IDs explícitos estables (sesiones y presets guardan el ID).
    // Sin duplicados: Bajo/Bass, Caja/Snare, Voz/Vocals, Hat/Hi-hat y
    // Lead Synth/Lead quedaron en un solo término; nuevo: Background Vx.
    element.addItem ("Sub", 1);
    element.addItem ("Kick", 2);
    element.addItem ("Bass", 16);
    element.addItem ("Snare", 11);
    element.addItem ("Vocals", 22);
    element.addItem ("Background Vx", 23);
    element.addItem ("Lead", 6);
    element.addItem ("Hi-hat", 7);
    element.addItem ("Otro", 8);
    element.addItem ("Clap", 9);
    element.addItem ("FX", 12);
    element.addItem ("Cymbal", 13);
    element.addItem ("Percussion - High", 14);
    element.addItem ("Percussion - Low", 15);
    element.addItem ("Pad", 18);
    element.addItem ("Piano / Keys", 19);
    element.addItem ("Guitar - Lead", 20);
    element.addItem ("Guitar - Rhythm", 21);
    element.setSelectedId (kAllInstrumentsId);
    // Sectioned instrument menu (same item IDs as the combo list). The stock
    // combo list still backs selection, saved sessions and tests; only the
    // opened popup is grouped with headers and the shared dark skin.
    element.popupLookAndFeel = &partsMenuLookAndFeel; // v0.84: letra chica en el menu de partes
    element.buildMenu = [this] (juce::PopupMenu& menu)
    {
        const int selected = element.getSelectedId();
        auto addGroup = [&] (const juce::String& title, std::initializer_list<int> ids)
        {
            menu.addSectionHeader (title);
            for (int id : ids)
                if (element.indexOfItemId (id) >= 0)
                    menu.addItem (id, element.getItemText (element.indexOfItemId (id)),
                                  true, id == selected);
        };

        addGroup (scUtf8 ("Vista"), { kAllInstrumentsId });
        addGroup (scUtf8 ("Batería y percusión"), { 2, 11, 7, 9, 13, 14, 15 });
        addGroup (scUtf8 ("Graves y bajos"), { 1, 16 });
        addGroup (scUtf8 ("Voces y sintetizadores"), { 22, 23, 6, 18 });
        addGroup (scUtf8 ("Armónicos y otros"), { 19, 20, 21, 12, 8 });
    };

    songPresets = makeSongPresets();
    for (int i = 0; i < int (songPresets.size()); ++i)
    {
        auto& sp = songPresets[size_t (i)];
        sp.genre = inferSongGenre (sp.name);
        const auto key = juce::Identifier ("songGenre" + juce::String (i));
        const auto savedGenre = processor.getUiSetting (key, juce::var()).toString().trim();
        if (savedGenre.isNotEmpty())
            sp.genre = savedGenre;
    }
    songs.addItem ("Sin preset", 1);
    for (int i = 0; i < int (songPresets.size()); ++i)
    {
        auto& sp = songPresets[size_t (i)];
        songs.addItem (sp.name + "  [" + sp.genre + "]", i + 2);
    }
    songs.setSelectedId (1);

    tilt.addItemList ({"Tilt 0 dB/oct", "Tilt +3 dB/oct", "+4.5 dB/oct", "+6 dB/oct", "+9 dB/oct"}, 1);
    tilt.setSelectedId (1);

    zoom.addItemList ({"Completo: 16 Hz - 22 kHz", "Graves: 16 - 250 Hz", "Graves: 16 - 500 Hz"}, 1);
    zoom.setSelectedId (1);

    detail.addItemList ({"Normal", "Alta: 255 bandas", "1/6 octava", "1 octava", "1/3 octava", "1/12 octava", "1/6 suave (exp)"}, 1);
    detail.setSelectedId (3);

    anchor.addItemList ({"Ancla -20 dBFS", "Ancla -15 dBFS", "Ancla -10 dBFS", "Ancla -5 dBFS", "Ancla 0 dBFS"}, 1);
    anchor.setSelectedId (3);

    // Reference adaptation control. The labels are kept short so the combo
    // fits both the normal panel and the graph quick-controls row.
    presetAdapt.addItem ("Refs originales", kPresetAdaptOriginal);
    presetAdapt.addItem (scUtf8 ("Comp. 3 dB/oct"), kPresetAdapt3);
    presetAdapt.addItem (scUtf8 ("Comp. 4,5 dB/oct"), kPresetAdapt45);
    presetAdapt.addItem (scUtf8 ("Comp. 6 dB/oct"), kPresetAdapt6);
    presetAdapt.setSelectedId (kPresetAdaptDefault);
    presetAdapt.setTooltip (scUtf8 (
        "Adapta solo la visualizacion de las referencias Reffrey a la escala del RTA "
        "de Ultimate Reference (compensacion de pendiente anclada en 1 kHz). No cambia "
        "la medicion ni el audio; conserva las diferencias entre instrumentos."));

    channel.addItem ("Mono (L+R)/2", 1);
    channel.addItem ("L", 2);
    channel.addItem ("R", 3);
    channel.addItem (scUtf8 ("Estéreo (potencia L/R)"), 4);
    channel.addItem (scUtf8 ("Side mono (L-R)/2"), 6); // v0.84 fix: el Side mono es el definitivo; la variante matriz antifase (id 5) se elimino (id 6 conservado para no renumerar sesiones)
    channel.setSelectedId (4); // v0.84: default Stereo (antes Mono: arrancaba el audio en mono)

    // v0.78/v0.81/v0.83: toggles HP/BP/LP de monitor (solo escucha). La
    // frecuencia se mueve arrastrando el nodo de la curva (o escribiendo en
    // el panel Filtros…); la Q quedo FIJA en 1.0 real (sin pico) y se cambia
    // en Ajustes > Monitor.
    hpFilterBtn.setClickingTogglesState (true);
    bpFilterBtn.setClickingTogglesState (true);
    lpFilterBtn.setClickingTogglesState (true);
    refreshMonitorFilterButtons();
    hpFilterBtn.setTooltip (scUtf8 ("High-pass de escucha (afecta solo la salida). Arrastrar el nodo HP: horizontal = frecuencia. Q fija 1.0 real; se cambia en Ajustes > Monitor. Panel completo: boton Filtros…"));
    bpFilterBtn.setTooltip (scUtf8 ("Band-pass de escucha (afecta solo la salida): aisla la banda alrededor del centro. Arrastrar el nodo BP: horizontal = centro. Q en Ajustes > Monitor. Panel completo: boton Filtros…"));
    lpFilterBtn.setTooltip (scUtf8 ("Low-pass de escucha (afecta solo la salida). Arrastrar el nodo LP: horizontal = frecuencia. Q fija 1.0 real; se cambia en Ajustes > Monitor. Panel completo: boton Filtros…"));
    filterBoxBtn.setTooltip (scUtf8 ("Panel de filtros de escucha: frecuencias escritas (HP/BP/LP), link HP-LP, pendiente 12 a 96 dB/oct, fase minima/lineal y secciones predefinidas (Sub/Bass/Low Mid/Mid/High).")); // v0.84
    hpFilterBtn.onClick = [this]
    {
        processor.uiSetBool (ParamIDs::monitorHpEnabled, hpFilterBtn.getToggleState());
        repaint();
    };
    bpFilterBtn.onClick = [this]
    {
        processor.uiSetBool (ParamIDs::monitorBpEnabled, bpFilterBtn.getToggleState());
        repaint();
    };
    lpFilterBtn.onClick = [this]
    {
        processor.uiSetBool (ParamIDs::monitorLpEnabled, lpFilterBtn.getToggleState());
        repaint();
    };
    filterBoxBtn.onClick = [this] { showMonitorFilterBox(); };
    {   // v0.84: Secciones de escucha directas en la caja FILTROS (sin abrir el panel)
        const juce::String names[6] = { "Sub", "Bass", scUtf8 ("Low Mid"), "Mid", "High", scUtf8 ("Restablecer") };
        for (int i = 0; i < 6; ++i)
        {
            auto& b = listenPresetBtns[i];
            b.setButtonText (names[i]);
            b.setTooltip (scUtf8 ("Seccion de escucha: ajusta HP/LP al instante (mismo preset que en el panel Filtros)"));
            b.onClick = [this, i] { applyListenPreset (i); };
            addAndMakeVisible (b);
        }
    }

    // v0.78: mapa tonal estilo Tonal Balance Control sobre el grafico.
    tonalEnabled = bool (processor.getUiSetting ("tonalBalance", false));
    tonalButton.setClickingTogglesState (true);
    tonalButton.setToggleState (tonalEnabled, juce::dontSendNotification);
    tonalButton.setTooltip (scUtf8 ("Mapa Tonal Balance: contornos p10-p90 de mezcla y referencia (ultimos 5 min), nivelados en banda ancha"));
    tonalButton.onClick = [this] { setTonalEnabled (tonalButton.getToggleState()); };
    // v0.81: "Solo tonal": esconde las barras/curvas en vivo de mezcla y
    // referencia (y el snapshot); queda solo el mapa tonal sobre la grilla.
    tonalOnly = bool (processor.getUiSetting ("tonalOnly", false));
    tonalOnlyButton.setClickingTogglesState (true);
    tonalOnlyButton.setToggleState (tonalOnly, juce::dontSendNotification);
    tonalOnlyButton.setTooltip (scUtf8 ("Solo tonal: oculta las barras/curvas en vivo de la mezcla y la referencia; se ve solo el mapa tonal (requiere el mapa tonal activo)"));
    tonalOnlyButton.onClick = [this] { setTonalOnly (tonalOnlyButton.getToggleState()); };
    // v0.79: EQ sugerida por octavas + snapshot de curvas + M/S rapido.
    eqSuggestEnabled = bool (processor.getUiSetting ("eqSuggest", false));
    eqAvgIdx = juce::jlimit (0, 5, int (processor.getUiSetting ("eqAvgIdx", 2))); // v0.81: 15 s
    eqDeadIdx = juce::jlimit (0, 3, int (processor.getUiSetting ("eqDeadIdx", 1))); // v0.81: 1 dB
    eqWideZone = bool (processor.getUiSetting ("eqWideZone", true)); // v0.81: zona ancha
    eqButton.setClickingTogglesState (true);
    eqButton.setToggleState (eqSuggestEnabled, juce::dontSendNotification);
    eqButton.setTooltip (scUtf8 ("Curva de EQ sugerida por octavas: ganancia para igualar el tono de la mezcla a la referencia (nivelada en banda ancha). Promedio temporal, zona muerta y zona ancha: menu del engranaje (EQ sug.)"));
    eqButton.onClick = [this] { setEqSuggestEnabled (eqButton.getToggleState()); };

    snapEnabled = bool (processor.getUiSetting ("snapShow", false));
    snapButton.setClickingTogglesState (true);
    snapButton.setToggleState (snapEnabled, juce::dontSendNotification);
    snapButton.setTooltip (scUtf8 ("Capturar snapshot de las curvas actuales (mix punteada / ref punteada) para comparar despues"));
    snapButton.onClick = [this]
    {
        if (snapButton.getToggleState())
            captureSnapshot();
        else
            setSnapEnabled (false);
    };

    // M/S rapido del panel del grafo: reutiliza el canal de analisis
    // (1 = Mid (L+R)/2, 6 = Side mono (L-R)/2) para mezcla y referencia.
    midQuickButton.setClickingTogglesState (true);
    midQuickButton.setToggleState (channel.getSelectedId() == 1, juce::dontSendNotification);
    midQuickButton.setTooltip (scUtf8 ("Canal Mono/Mid (L+R)/2 de mezcla y referencia: se ve y se escucha en mono. Volver a tocarlo vuelve a Stereo"));
    midQuickButton.onClick = [this]
    {
        // v0.84 fix: tocar Mid ya seleccionado = deseleccion -> Stereo (id 4);
        // el modo de monitor lo fija channel.onChange en ambos casos
        this->channel.setSelectedId (channel.getSelectedId() == 1 ? 4 : 1, juce::sendNotificationSync);
    };
    // v0.84: S NO es un canal: es el modificador "Solo in-place monitor" de
    // la referencia. Con S activo, L/R se escuchan solo en su auricular;
    // con Mono o Sides no afecta en nada (el modo lo resuelve channel.onChange).
    soloInPlace = bool (processor.getUiSetting ("canalSoloInPlace", false));
    sideQuickButton.setClickingTogglesState (true);
    sideQuickButton.setToggleState (soloInPlace, juce::dontSendNotification);
    sideQuickButton.setTooltip (scUtf8 ("S - Solo in-place monitor: L o R siempre traen solo ese canal; con S activo suena solo en su auricular, sin S se pliega a mono en ambos. Con Mono o Sides no afecta. No es Stereo ni Side."));
    sideQuickButton.onClick = [this]
    {
        soloInPlace = sideQuickButton.getToggleState();
        processor.setUiSetting ("canalSoloInPlace", soloInPlace);
        const int chanSelId = channel.getSelectedId();
        if (chanSelId == 2)      processor.setMonitorMode (soloInPlace ? 4 : 6);
        else if (chanSelId == 3) processor.setMonitorMode (soloInPlace ? 5 : 7);
        status.setText (soloInPlace ? scUtf8 ("Solo in-place activado: L/R se escuchan solo en su auricular")
                                    : scUtf8 ("Solo in-place desactivado"),
                        juce::dontSendNotification);
        repaint();
    };
    stereoQuickButton.setClickingTogglesState (true); // v0.84: Sides = solo Side mono (id 6), como estaba marcado antes
    stereoQuickButton.setToggleState (channel.getSelectedId() == 6, juce::dontSendNotification);
    stereoQuickButton.setTooltip (scUtf8 ("Sides: se escucha solo el Side (L-R)/2 plegado a mono, estilo Metric AB (correlacion +1). Volver a tocarlo vuelve a Stereo"));
    stereoQuickButton.onClick = [this]
    {
        // Tocar Sides ya seleccionado = deseleccion -> Stereo (id 4);
        // el modo de monitor (Side mono) lo fija channel.onChange.
        this->channel.setSelectedId (channel.getSelectedId() == 6 ? 4 : 6, juce::sendNotificationSync);
    };

    // v0.84: fondo continuo de la tira CANAL (detras de los 7 segmentos)
    addAndMakeVisible (channelStripBackground);
    channelStripBackground.setInterceptsMouseClicks (false, false);
    channelStripBackground.toBack();

    // v0.84: segmentos L/R de la fila CANAL (mismo patron toggle -> Stereo id 4)
    leftQuickButton.setClickingTogglesState (true);
    leftQuickButton.setToggleState (channel.getSelectedId() == 2, juce::dontSendNotification);
    leftQuickButton.setTooltip (scUtf8 ("Canal izquierdo: se analiza y se escucha solo L. Con S (Solo in-place) activo suena solo en el auricular izquierdo; sin S se pliega a mono en ambos. Volver a tocarlo vuelve a Stereo"));
    leftQuickButton.onClick = [this]
    {
        this->channel.setSelectedId (channel.getSelectedId() == 2 ? 4 : 2, juce::sendNotificationSync);
    };

    rightQuickButton.setClickingTogglesState (true);
    rightQuickButton.setToggleState (channel.getSelectedId() == 3, juce::dontSendNotification);
    rightQuickButton.setTooltip (scUtf8 ("Canal derecho: se analiza y se escucha solo R. Con S (Solo in-place) activo suena solo en el auricular derecho; sin S se pliega a mono en ambos. Volver a tocarlo vuelve a Stereo"));
    rightQuickButton.onClick = [this]
    {
        this->channel.setSelectedId (channel.getSelectedId() == 3 ? 4 : 3, juce::sendNotificationSync);
    };

    // Iconos de los extremos de la tira CANAL: NO son de canal — son los
    // botones de Loudness Match de la captura original (izquierdo =
    // referencia activa al A; derecho = todas las referencias al A), con el
    // mismo menu Match del panel de referencia al clic derecho.
    channelMonoIconBtn.setTooltip (scUtf8 ("Match: iguala el loudness de la referencia activa a la mezcla A. Con volumenes similares se compara mejor la referencia contra la mezcla del DAW. Clic derecho (Control+clic): menu Match para elegir otro modo."));
    channelMonoIconBtn.setClickingTogglesState (false); // accion Match: el encendido lo marca el timer tras aplicar
    channelMonoIconBtn.onClick = [this] { applyLoudnessMatch (false); };
    channelMonoIconBtn.onRightClick = [this] { showLoudnessMatchMenu (channelMonoIconBtn); };

    channelStereoIconBtn.setTooltip (scUtf8 ("Match: iguala el loudness de TODAS las referencias a la mezcla A, con compensacion aproximada para las demas referencias. Con volumenes similares se compara mejor contra la mezcla del DAW. Clic derecho (Control+clic): menu Match para elegir otro modo."));
    channelStereoIconBtn.setClickingTogglesState (false);
    channelStereoIconBtn.onClick = [this] { applyLoudnessMatch (true); };
    channelStereoIconBtn.onRightClick = [this] { showLoudnessMatchMenu (channelStereoIconBtn); };

    lastTargetPreset = processor.uiChoice (ParamIDs::loudnessTargetPreset);

    // v0.39: las tres ganancias del panel de referencia, tambien en el menu.
    for (auto* s : { &menuGainA, &menuGainB, &menuGainTrack })
    {
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s->setRange (-18.0, 18.0, 0.1);
        s->setPopupDisplayEnabled (true, true, this);
    }
    menuGainA.setTooltip (scUtf8 ("Gain A: mezcla del DAW (-18 a +18 dB)"));
    menuGainB.setTooltip (scUtf8 ("Gain B: todas las referencias (-18 a +18 dB)"));
    menuGainTrack.setTooltip (scUtf8 ("Track Gain: pista de referencia activa (-18 a +18 dB)"));
    menuGainA.setValue (processor.mixGainDb(), juce::dontSendNotification);
    menuGainB.setValue (processor.referenceStreamGainDb(), juce::dontSendNotification);
    menuGainTrack.setValue (processor.referenceGainDb(), juce::dontSendNotification);
    menuGainA.onValueChange = [this]
    {
        processor.setMixGainDb (float (menuGainA.getValue()));
        processor.setUiSetting ("refMixGain", menuGainA.getValue());
    };
    menuGainB.onValueChange = [this]
    {
        processor.setReferenceStreamGainDb (float (menuGainB.getValue()));
        processor.setUiSetting ("refStreamGain", menuGainB.getValue());
    };
    menuGainTrack.onValueChange = [this]
    {
        processor.setReferenceGainDb (float (menuGainTrack.getValue()));
    };

    axis.addItemList ({"Logic", "T-RackS"}, 1);
    axis.setSelectedId (1);

    graphHeight.addItemList ({"97 %", "98 %", "99 %", "99.5 %", "100 %", "100.5 %", "101 %", "102 %", "103 %"}, 1);
    graphHeight.setSelectedId (3);

    // Restored sessions already have their references loaded by the processor;
    // rebuild the selector so the editor reflects them.
    rebuildReferenceSelector();

    setWantsKeyboardFocus (true);

    // Custom presets library
    auto libraryResult = customPresets.load();
    customLibraryReady = libraryResult.wasOk();
    if (!customLibraryReady) reportPresetResult (libraryResult);
    refreshCustomPresets (1);
    // Export the built-in songs to Presets\<Genero>\ (root genre folders) so
    // every preset (personal and built-in) is browsable from Explorer.
    syncBuiltinPresetFiles();

    // v0.84: los presets clasicos (burbujas/canciones) son del ANALIZADOR:
    // solo afectan la curva del Espectro. El layout general vive en su propio
    // menu (boton Layout), con biblioteca global independiente.
    presetActions.setTooltip (scUtf8 ("Analizador: crear, guardar, editar o renombrar preset de burbujas/canciones; abrir carpeta de presets (personales e integradas)"));
    presetActions.onClick = [this] { showPresetMenu(); };
    songs.setTooltip (scUtf8 ("Preset del analizador (curva de referencia y burbujas): solo afecta al Espectro. El layout general se guarda con el boton Layout."));
    layoutButton.setTooltip (scUtf8 ("Layout general: guardar y aplicar distribuciones de modulos (y ajustes a eleccion) en una biblioteca global reutilizable en todos los proyectos"));
    layoutButton.onClick = [this] { showLayoutPresetMenu(); };
    // v0.84: posiciones de segmento fijas (grupos unidos sin huecos)
    undoButton.setSegmentPosition (JoinedButton::first);
    redoButton.setSegmentPosition (JoinedButton::last);
    add.setSegmentPosition (JoinedButton::first);
    clear.setSegmentPosition (JoinedButton::last);
    load.setSegmentPosition (JoinedButton::first);
    reset.setSegmentPosition (JoinedButton::middle);
    presetPrev.setSegmentPosition (JoinedButton::first);
    presetNext.setSegmentPosition (JoinedButton::middle);
    layoutButton.setSegmentPosition (JoinedButton::middle);
    presetActions.setSegmentPosition (JoinedButton::last);
    favoriteButton.setSegmentPosition (JoinedButton::last); // pegado al combo de elemento

    saveButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b2b));
    saveButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3d3d3d));
    saveButton.onClick = [this] { quickSavePreset(); };

    favoriteButton.setTooltip (scUtf8 ("Marcar o quitar el preset personal de favoritos"));
    favoriteButton.onClick = [this] { toggleFavorite(); };
    favoriteButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff4b3b1f));
    songs.onOpenLibrary = [this] { showPresetLibrary(); }; // v0.84: el selector de presets abre la Biblioteca (el menu de carpetas deja de aparecer)
    songs.onLibraryRequested = [this] { showReferenceLibrary(); }; // v0.84: atajo desde el menu de presets
    updateFavoriteButton();

    songs.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff2b2b2b));
    songs.setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);

    for (auto* b : {&presetPrev, &presetNext})
        b->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b2b));

    presetPrev.setTooltip ("Preset anterior");
    presetNext.setTooltip ("Preset siguiente");
    presetPrev.onClick = [this]
    {
        syncCustomPresetsFromDisk();
        int index = songs.getSelectedItemIndex();
        if (index > 0) songs.setSelectedItemIndex (index - 1, juce::sendNotificationSync);
    };
    presetNext.onClick = [this]
    {
        syncCustomPresetsFromDisk();
        int index = songs.getSelectedItemIndex();
        if (index + 1 < songs.getNumItems()) songs.setSelectedItemIndex (index + 1, juce::sendNotificationSync);
    };

    undoButton.setTitle ("Deshacer burbujas");
    undoButton.setTooltip ("Deshacer cambio de burbujas");
    redoButton.setTitle ("Rehacer burbujas");
    redoButton.setTooltip ("Rehacer cambio de burbujas");
    undoButton.onClick = [this] { undoBubbles(); };
    redoButton.onClick = [this] { redoBubbles(); };
    updateUndoButtons();

    freezeButton.setTitle ("Freeze");
    freezeButton.setTooltip (scUtf8 ("Click: congelar espectro; clic derecho: retención infinita"));
    freezeButton.onClick = [this]
    {
        frozen = !frozen;
        signalMeter.frozen = frozen;
        freezeButton.setToggleState (frozen || infiniteByButton, juce::dontSendNotification);
        repaint();
    };
    freezeButton.onRightClick = [this]
    {
        if (!infiniteByButton)
        {
            holdBeforeInfinite = hold.getSelectedId();
            hold.setSelectedId (6, juce::sendNotificationSync);
            infiniteByButton = true;
        }
        else
        {
            hold.setSelectedId (holdBeforeInfinite, juce::sendNotificationSync);
            infiniteByButton = false;
        }
        freezeButton.setToggleState (frozen || infiniteByButton, juce::dontSendNotification);
        repaint();
    };

    overlayButton.setTitle ("Overlay");
    overlayButton.setTooltip (scUtf8 ("Enlazar graficos: activo superpone A y B; apagado muestra solo A o B. Clic derecho: color de la referencia"));
    graphLinkEnabled = bool (processor.getUiSetting ("graphLinkEnabled",
        bool (processor.getUiSetting ("mixGraphEnabled", true))
        && bool (processor.getUiSetting ("referenceGraphEnabled",
                                         processor.getUiSetting ("overlayEnabled", true)))));

    overlayButton.setToggleState (graphLinkEnabled, juce::dontSendNotification);
    overlayButton.onClick = [this] { setGraphLinkEnabled (! graphLinkEnabled); };
    overlayButton.onRightClick = [this] { showGraphColourMenu(); };

    ab.mixColour = [this] { return mixGraphColour(); };
    ab.refColour = [this] { return referenceGraphColour(); };

    deltaButton.setTitle ("Delta");
    deltaButton.setTooltip (scUtf8 ("Delta A-B: Franja aparte, Solo delta o Barras por zona. Low: 20-320 Hz, Mid: 320 Hz-3 kHz, High: 3-20 kHz. Escala: ±2/±5/±10/±20 dB."));
    deltaButton.setToggleState (deltaCurveEnabled, juce::dontSendNotification);
    deltaButton.onClick = [this] { setDeltaCurveEnabled (! deltaCurveEnabled); };
    deltaButton.onRightClick = [this] { showDeltaViewMenu(); };

    // P1 width-by-frequency: toggle del estimador Mid/Side por banda.
    widthCurveEnabled = bool (processor.getUiSetting ("widthCurveEnabled", false));
    widthButton.setButtonText (scUtf8 ("Ancho"));
    widthButton.setTooltip (scUtf8 ("Ancho por frecuencia: violeta mezcla / cian referencia, 0 (mono) abajo a 1 (ancho maximo) al centro del grafico. Estimador FFT Mid/Side de solo lectura; apagado no gasta CPU."));
    widthButton.setToggleState (widthCurveEnabled, juce::dontSendNotification);
    widthButton.onClick = [this]
    {
        widthCurveEnabled = ! widthCurveEnabled;
        processor.setUiSetting ("widthCurveEnabled", widthCurveEnabled);
        widthButton.setToggleState (widthCurveEnabled, juce::dontSendNotification);
        resetWidthAnalysis();
        status.setText (widthCurveEnabled ? "Ancho por frecuencia activado"
                                          : "Ancho por frecuencia desactivado",
                        juce::dontSendNotification);
        repaint();
    };

 
    deltaCurveEnabled = bool (processor.getUiSetting ("deltaCurveEnabled", false));
    referenceAverageEnabled = bool (processor.getUiSetting ("referenceAverageEnabled", false));
    deltaViewMode = int (processor.getUiSetting ("deltaViewMode", 0));
    deltaViewMode = juce::jlimit (0, 2, deltaViewMode);
    deltaSpanDb = int (processor.getUiSetting ("deltaSpan", 5));
    if (deltaSpanDb != 2 && deltaSpanDb != 5 && deltaSpanDb != 10 && deltaSpanDb != 20)
        deltaSpanDb = 5;
    settingsPanel.refreshCustom();
    deltaButton.setToggleState (deltaCurveEnabled, juce::dontSendNotification);
    resized();

    editMode = bool (processor.getUiSetting ("presetEditMode", false));
    editButton.setClickingTogglesState (true);
    editButton.setToggleState (editMode, juce::dontSendNotification);
    editButton.setTooltip (scUtf8 ("Edit: permite modificar y sobrescribir presets guardados"));
    editButton.onClick = [this] { toggleEditMode(); };
    updateEditButton();

    // v0.84: boton Stems en el lugar del combo General. El genero sigue
    // existiendo como estado invisible (presets y burbujas lo usan por dentro).
    genre.setVisible (false);
    topStemsButton.setTooltip (scUtf8 ("Stems: abre el panel de stems del banco"));
    topStemsButton.onClick = [this] { showStemPopup(); };

    graphMenuExpanded = bool (processor.getUiSetting ("graphMenuExpanded", false));
    graphMenuToggle.setClickingTogglesState (true);
    graphMenuToggle.setToggleState (graphMenuExpanded, juce::dontSendNotification);
    graphMenuToggle.setTooltip (scUtf8 ("Mostrar u ocultar Barras, Suavizado y referencias"));
    // v0.81: flecha apagada, casi del color del fondo (no debe resaltar).
    graphMenuToggle.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1a1712));
    graphMenuToggle.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff221e18));
    graphMenuToggle.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff5a5348));
    graphMenuToggle.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff756a5a));
    graphMenuToggle.setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff453d33)); // v0.84: borde acorde al fondo calido
    graphMenuToggle.onClick = [this]
    {
        graphMenuExpanded = graphMenuToggle.getToggleState();
        processor.setUiSetting ("graphMenuExpanded", graphMenuExpanded);
        updateVisibility();
        resized();
        repaint();
    };
    graphMenuToggle.setVisible (false);

    refreshGraphVisibility();

    // Band view is off by default. Solo-band audition is keyboard driven:
    // keys 1-9 and 0 isolate the ten fixed ranges, Escape turns it off.
    bandViewEnabled = bool (processor.getUiSetting ("bandViewEnabled", false));
    scopeEnabled = bool (processor.getUiSetting ("scopeEnabled", false));
    {
        const int savedBandMode = int (processor.getUiSetting ("bandAuditionMode", 0));
        const int savedBandIndex = int (processor.getUiSetting ("bandAuditionIndex", -1));
        if (savedBandMode == 1 && savedBandIndex >= 0 && savedBandIndex < kBandRangeCount)
            processor.setBandAudition (1, kBandRangeLow[savedBandIndex], kBandRangeHigh[savedBandIndex]);
        else
            processor.setBandAudition (0, 20.0f, 20000.0f);
    }

    auto* channelSelector = &channel;
    stereoButton.onClick = [channelSelector] { channelSelector->setSelectedId (4, juce::sendNotificationSync); };
    monoButton.onClick = [channelSelector] { channelSelector->setSelectedId (channelSelector->getSelectedId() == 1 ? 4 : 1, juce::sendNotificationSync); }; // v0.84 fix: segundo toque = Stereo
    sideButton.onClick = [channelSelector] { channelSelector->setSelectedId (channelSelector->getSelectedId() == 6 ? 4 : 6, juce::sendNotificationSync); }; // v0.84 fix: Side mono, segundo toque = Stereo

    // Gear button: MeteringClone's full settings view (floating window). The
    // compact popup remains only as an offscreen/no-peer fallback.
    settings.onClick = [this]
    {
        if (getPeer() == nullptr) showSettingsMenu();
        else showSettings (! settingsVisible);
    };
    channel.onChange = [this]
    {
        // v0.84: el canal tambien manda en el audio (Mid=mono, Side=solo side).
        // Id 6 = Side mono estilo Metric AB: misma vista que Side (canal 4)
        // y audio (L-R)/2 plegado a mono (modo monitor 3).
        const int chanSelId = channel.getSelectedId();
        processor.analysisChannel.store (chanSelId == 6 ? 4 : chanSelId - 1);
        int monMode = 0;
        if (chanSelId == 1) monMode = 1;
        else if (chanSelId == 6) monMode = 3;
        else if (chanSelId == 2) monMode = soloInPlace ? 4 : 6; // L: solo ese canal; S = in-place, sin S plegado a mono
        else if (chanSelId == 3) monMode = soloInPlace ? 5 : 7; // R: solo ese canal; S = in-place, sin S plegado a mono
        processor.setMonitorMode (monMode);
        history.fill (0);
        historyRight.fill (0);
        historyRef.fill (0);
        historyRefRight.fill (0);
        historySamples = 0;
        resetBandState();
        stereoButton.setToggleState (channel.getSelectedId() == 4, juce::dontSendNotification);
        monoButton.setToggleState (channel.getSelectedId() == 1, juce::dontSendNotification);
        sideButton.setToggleState (channel.getSelectedId() == 6, juce::dontSendNotification);
        juce::String chanStatus;
        if (chanSelId == 1)       chanStatus = scUtf8 ("Canal Mid: se ve y se escucha en mono");
        else if (chanSelId == 6)  chanStatus = scUtf8 ("Canal Side mono (estilo Metric AB): se ve y se escucha (L-R)/2 plegado a mono");
        else if (chanSelId == 2 && soloInPlace) chanStatus = scUtf8 ("Solo in-place L: solo se escucha el canal izquierdo, en su auricular");
        else if (chanSelId == 3 && soloInPlace) chanStatus = scUtf8 ("Solo in-place R: solo se escucha el canal derecho, en su auricular");
        else if (chanSelId == 2) chanStatus = scUtf8 ("Canal L: se ve y se escucha solo el canal izquierdo, plegado a mono");
        else if (chanSelId == 3) chanStatus = scUtf8 ("Canal R: se ve y se escucha solo el canal derecho, plegado a mono");
        else                      chanStatus = scUtf8 ("Canal de análisis cambiado; el audio no se modifica");
        status.setText (chanStatus, juce::dontSendNotification);
    };

    graphOnly.onClick = [this] { setGraphView (!graphView); };

    songs.onChange = [this]
    {
        int id = songs.getSelectedId(), i = id - 2;
        // A newly selected preset starts by showing all of its bubbles and
        // marks. The "Burbujas visibles" submenu can then narrow it down.
        bubbleViewElement.clear();
        if (id >= 10000) loadUserPreset (id - 10000);
        else if (i >= 0 && i < int (songPresets.size()))
        {
            const float slope = presetAdaptSlope();
            status.setText ("Preset: " + songPresets[size_t (i)].type
                                + " | niveles transcritos, no calibrados"
                                + (slope > 0.0f
                                       ? " | refs Reffrey adaptadas " + juce::String (slope, 1) + " dB/oct"
                                       : " | refs Reffrey originales"),
                            juce::dontSendNotification);
        }
        updateFavoriteButton();
        repaint();
    };

    tilt.onChange = [this] { repaint(); };
    zoom.onChange = [this] { repaint(); };
    detail.onChange = [this] { repaint(); };
    anchor.onChange = [this] { repaint(); };

    status.setColour (juce::Label::textColourId, Colors::textDim);
    status.setText ("Peak equiv. senoidal | RMS por banda | referencia en tiempo real | teclas 1-0: solo por banda", juce::dontSendNotification);

    load.onClick = [this] { chooseReferenceFile (-1); };

    refs.onChange = [this]
    {
        rtaReference.reset();
        processor.selectReference (refs.getSelectedId() - 1);
        stopBankCompare(); // v0.84: elegir otra referencia cancela la suelta del Banco
        referencePanel.refreshFromProcessor();
        referenceSlots.refresh();
    };

    refEditor.setTooltip ("Panel de referencia: waveform, loop, cues, sync y overlap");
    refEditor.onClick = [this] { showReferencePane (! referencePaneOpen); };

    referenceSlots.onTogglePane = [this] { showReferencePane (! referencePaneOpen); };
    referenceSlots.onSelectSlot = [this] (int index) { activateReferenceSlot (index); };
    referenceSlots.onOpenPane = [this] { showReferencePane (true); }; // v0.84
    referenceSlots.onLoadSlot = [this] (int index) { chooseReferenceFile (index); };
    referenceSlots.onRemoveSlot = [this] (int index)
    {
        if (processor.removeReference (index))
        {
            rtaReference.reset();
            rebuildReferenceSelector();
            referencePanel.refreshFromProcessor();
            referenceSlots.refresh();
        }
    };
    referenceSlots.onRecommendBank = [this] { showBankRecommendations(); }; // v0.82
    referenceSlots.onAddSlotToBank = [this] (int index) { addSlotReferenceToBank (index); }; // v0.82
    loadRefBank(); // v0.82
    loadPresetMeta(); // v0.84: metadatos de presets (PresetMeta.json)
    loadStemBankIndex(); // Fase 1a stems: banco portable (StemBank/index.json)

    // Restore the reference transport preferences.
    processor.setReferenceLoop (bool (processor.getUiSetting ("refLoop", true)));
    processor.setReferencePlaying (bool (processor.getUiSetting ("refPlaying", true)));
    int savedMode = int (processor.getUiSetting ("refMode", -1));
    if (savedMode < 0)
        savedMode = bool (processor.getUiSetting ("refSync", false)) ? 3 : 0;
    savedMode = juce::jlimit (0, 3, savedMode);
    processor.setReferencePlaybackMode (static_cast<SpectrumProcessor::RefPlaybackMode> (savedMode));
    processor.setReferenceSyncOffset (double (processor.getUiSetting ("refSyncOffset", 0.0)));
    processor.setReferenceWaveViewMode (int (processor.getUiSetting ("refWaveView", 0.0)));
    processor.setReferenceOverlap (bool (processor.getUiSetting ("refOverlap", false)));
    processor.setReferenceOverlapGain (float (double (processor.getUiSetting ("refOverlapGain", 0.0))));

    referencePanel.onAuditionChanged = [this] (bool state)
    {
        ab.setToggleState (state, juce::dontSendNotification);
        ab.setButtonText (state ? "B: referencia" : "A: mezcla");
        refreshGraphVisibility();
    };

    referencePanel.onCloseRequested = [this] { showReferencePane (false); };
    referencePanel.onLibraryRequested = [this] { showReferenceLibrary(); }; // v0.84
    referencePanel.onStemsRequested = [this] { showStemPopup(); }; // Fase 1a stems

    ab.onClick = [this]
    {
        if (! processor.hasLoadedReference())
        {
            status.setText ("Carga una referencia antes de activar B.", juce::dontSendNotification);
            if (graphView)
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Referencia", "Carga una referencia antes de activar B.");
            return;
        }
        bool state = !processor.audition.load();
        processor.audition.store (state);
        rtaReference.reset();
        ab.setToggleState (state, juce::dontSendNotification);
        ab.setButtonText (state ? "B: referencia" : "A: mezcla");
        refreshGraphVisibility();
        referencePanel.refreshFromProcessor();
    };

    add.setTooltip (scUtf8 ("Doble clic en el grafico para crear una burbuja; clic derecho sobre una burbuja para borrarla"));
    add.onClick = [this] { addBubble(); };

    // Visible brush tool: toggles freehand annotations on the graph. The
    // right-click menu holds the line mode, colour and erasing.
    addAndMakeVisible (brushButton);
    brushButton.setClickingTogglesState (true);
    brushButton.onClick = [this] { setBrushEnabled (brushButton.getToggleState()); };
    brushButton.onRightClick = [this] (const juce::MouseEvent& e)
    { showBrushMenu (e.getScreenPosition()); };

    clear.onClick = [this]
    {
        if (! canEditBubblesNow())
        {
            status.setText (scUtf8 ("Activa Edit para modificar un preset guardado"),
                            juce::dontSendNotification);
            return;
        }
        if (bubbles.empty()) return;
        checkpointBubbles();
        bubbles.clear();
        saveBubbles();
        repaint();
    };
    reset.onClick = [this] { resetBandState(); repaint(); };

    hold.onChange = [this]
    {
        bandHeld.fill (-120);
        bandHeldUntil.fill (0);
    };

    genre.onChange = [this] { repaint(); };

    // The instrument selector doubles as the bubble workspace filter: picking
    // "Kick" hides the bubbles of the other elements and lets the user create
    // several kick marks without the rest of the preset getting in the way.
    // "Todos" clears the filter so the whole preset is visible again.
    element.onChange = [this]
    {
        if (element.getSelectedId() == kAllInstrumentsId)
            setBubbleViewElement ({});
        else
            setBubbleViewElement (element.getText());
    };

    for (auto* c : {&mode, &bands, &top, &range, &rate, &tilt, &anchor, &zoom, &detail, &axis, &plotStyle, &smoothing})
        c->onChange = [this] { repaint(); };

    // Restore editor settings from processor
    bool hadSavedAnalyzerSettings = false;
    for (const char* key : {"mode", "hold", "bands", "top", "range", "rate", "tilt", "zoom", "detail", "channel", "axis", "graphHeight", "anchor", "genre", "element", "songs", "style", "smoothing"})
        if (int (processor.getUiSetting (juce::Identifier (key), -987654)) != -987654)
        {
            hadSavedAnalyzerSettings = true;
            break;
        }

    const int savedProfile = int (processor.getUiSetting ("analyzerProfile", 0));
    const bool newInstance = savedProfile == 0 && !hadSavedAnalyzerSettings;

    analyzerProfile.setSelectedId (savedProfile == 1 || savedProfile == 2 ? savedProfile : (newInstance ? 2 : 0), juce::dontSendNotification);

    if (int (processor.getUiSetting ("channel", 4)) == 5)
        processor.setUiSetting ("channel", 6); // v0.84 fix: migracion Side matriz -> Side mono

    // v0.84: migracion unica del default — el perfil inicial guardaba
    // canal=Mono(1) en instalaciones existentes aunque el usuario nunca lo
    // hubiera elegido. Una sola vez pasa a Stereo(4); despues manda lo
    // guardado (si elegis Mono de nuevo, queda Mono).
    if (! bool (processor.getUiSetting ("channelStereoDefaultMigrated", false)))
    {
        processor.setUiSetting ("channelStereoDefaultMigrated", true);
        if (int (processor.getUiSetting ("channel", 4)) == 1)
            processor.setUiSetting ("channel", 4);
    }

    // v0.84: migración de elementos duplicados eliminados de la lista.
    {
        const int elId = int (processor.getUiSetting ("element", kAllInstrumentsId));
        const int migrated = migratedElementId (elId);
        if (migrated != elId)
            processor.setUiSetting ("element", migrated);
    }

    const std::pair<juce::ComboBox*, const char*> saved[] =
    {
        {&mode, "mode"}, {&hold, "hold"}, {&genre, "genre"}, {&element, "element"},
        {&bands, "bands"}, {&top, "top"}, {&range, "range"}, {&rate, "rate"},
        {&songs, "songs"}, {&tilt, "tilt"}, {&anchor, "anchor"}, {&zoom, "zoom"},
        {&detail, "detail"}, {&channel, "channel"}, {&axis, "axis"}, {&graphHeight, "graphHeight"},
        {&plotStyle, "style"}, {&smoothing, "smoothing"},
        {&presetAdapt, "presetReffreyAdapt"}
    };

    for (auto entry : saved)
    {
        auto* box = entry.first;
        juce::Identifier key (entry.second);
        int id = int (processor.getUiSetting (key, box->getSelectedId()));
        if (box->indexOfItemId (id) >= 0)
            box->setSelectedId (id, juce::dontSendNotification);

        auto previous = box->onChange;
        box->onChange = [this, box, key, previous]
        {
            if (previous) previous();
            processor.setUiSetting (key, box->getSelectedId());
            repaint();
        };
    }

    // Changing the visible frequency range invalidates the wheel zoom.
    {
        auto previous = zoom.onChange;
        zoom.onChange = [this, previous]
        {
            resetGraphZoom();
            if (previous) previous();
            repaint();
        };
    }

    // Mirror the visible quick controls into the APVTS. That keeps the
    // MeteringClone settings panel and the editor's own combos consistent and
    // makes the panel's RTA page drive the same values as the bar engine.
    const auto chainChange = [] (juce::ComboBox& box, std::function<void(int)> after)
    {
        auto previous = box.onChange;
        juce::ComboBox* boxPtr = &box;
        box.onChange = [previous, after, boxPtr]
        {
            if (previous) previous();
            if (after) after (boxPtr->getSelectedId());
        };
    };

    chainChange (detail, [this] (int id)
    {
        const int idx = id == 5 ? 0 : id == 3 ? 1 : id == 6 ? 2 : -1;
        if (idx >= 0) setChoiceParam (ParamIDs::rtaFiltersPerOct, idx);

        // Keep the "Cantidad de barras" selector in step with the RTA filter
        // density. The band engine is driven by `detail`, so both controls must
        // describe the same grid or one of them looks inactive.
        const int b = id == 5 ? 1 : id == 6 ? 3 : id == 3 ? 2 : 0;
        if (b > 0 && bands.getSelectedId() != b)
            bands.setSelectedId (b, juce::dontSendNotification);
    });

    // The bar-count quick control used to be ignored whenever the RTA engine
    // was active (the default). Route it through `detail`, which rebuilds the
    // filter bank: 31 -> 1/3 octave, 63 -> 1/6 octave, 127 -> 1/12 octave.
    bands.onChange = [this]
    {
        const int b = bands.getSelectedId();
        const int d = b == 1 ? 5 : b == 3 ? 6 : 3;
        if (detail.getSelectedId() != d)
            detail.setSelectedId (d, juce::sendNotificationSync);
        processor.setUiSetting ("bands", b);
        repaint();
    };
    chainChange (channel, [this] (int id)
    {
        const int idx = id == 1 ? 0 : id == 2 ? 1 : id == 3 ? 2 : -1;
        if (idx >= 0) { setChoiceParam (ParamIDs::rtaChannelMode, idx); lastChannelParam = idx; } // v0.84: sin esto, syncEditorFromParams creia que el parametro habia cambiado "solo" y pisaba el monitor (mono al abrir Ajustes)
    });
    chainChange (tilt, [this] (int id)
    {
        setChoiceParam (ParamIDs::rtaTilt, juce::jlimit (0, 4, id - 1));
    });
    chainChange (hold, [this] (int id)
    {
        setChoiceParam (ParamIDs::rtaHold, juce::jlimit (0, 5, id - 1));
    });
    {
        auto previous = hold.onChange;
        hold.onChange = [this, previous]
        {
            if (previous) previous();
            if (hold.getSelectedId() != 1)
                holdBeforeOff = hold.getSelectedId();
            updatePeakHoldButton();
        };
    }
    static const float topValues[]   = { 10.0f, 5.0f, 0.0f, -5.0f };
    static const float rangeValues[] = { 40.0f, 60.0f, 80.0f, 100.0f, 50.0f, 90.0f, 130.0f };
    const auto readFloat = [this] (const char* id, float fallback)
    {
        if (auto* p = dynamic_cast<juce::AudioParameterFloat*> (
                processor.getApvts().getParameter (id)))
            return p->get();
        return fallback;
    };

    chainChange (top, [this, readFloat] (int id)
    {
        const int ti = juce::jlimit (0, 3, id - 1);
        const float curRange = readFloat (ParamIDs::analyzerMagHigh, 0.0f)
                             - readFloat (ParamIDs::analyzerMagLow, -50.0f);
        setFloatParam (ParamIDs::analyzerMagHigh, topValues[ti]);
        setFloatParam (ParamIDs::analyzerMagLow, topValues[ti] - juce::jmax (10.0f, curRange));
    });
    chainChange (range, [this, readFloat] (int id)
    {
        const int ri = juce::jlimit (0, 6, id - 1);
        const float curTop = readFloat (ParamIDs::analyzerMagHigh, 0.0f);
        setFloatParam (ParamIDs::analyzerMagHigh, curTop);
        setFloatParam (ParamIDs::analyzerMagLow, curTop - rangeValues[ri]);
    });

    // Push the restored UI state once, then remember it: the panel should only
    // override the quick controls when the user actually edits it.
    {
        const int d = detail.getSelectedId();
        const int di = d == 5 ? 0 : d == 3 ? 1 : d == 6 ? 2 : -1;
        if (di >= 0) setChoiceParam (ParamIDs::rtaFiltersPerOct, di);

        const int c = channel.getSelectedId();
        const int ci = c == 1 ? 0 : c == 2 ? 1 : c == 3 ? 2 : -1;
        if (ci >= 0) setChoiceParam (ParamIDs::rtaChannelMode, ci);

        setChoiceParam (ParamIDs::rtaTilt, juce::jlimit (0, 4, tilt.getSelectedId() - 1));
        setChoiceParam (ParamIDs::rtaHold, juce::jlimit (0, 5, hold.getSelectedId() - 1));

        const int ti = juce::jlimit (0, 3, top.getSelectedId() - 1);
        const int ri = juce::jlimit (0, 6, range.getSelectedId() - 1);
        setFloatParam (ParamIDs::analyzerMagHigh, topValues[ti]);
        setFloatParam (ParamIDs::analyzerMagLow, topValues[ti] - rangeValues[ri]);
    }

    const auto currentChoice = [this] (const char* id) -> int
    {
        if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (processor.getApvts().getParameter (id)))
            return p->getIndex();
        return -2;
    };
    lastFiltersParam = currentChoice (ParamIDs::rtaFiltersPerOct);
    lastChannelParam = currentChoice (ParamIDs::rtaChannelMode);
    lastTiltParam    = currentChoice (ParamIDs::rtaTilt);
    lastHoldParam    = currentChoice (ParamIDs::rtaHold);

    analyzerProfile.onChange = [this]
    {
        const int id = analyzerProfile.getSelectedId();
        if (id == 1 || id == 2)
        {
            processor.setUiSetting ("analyzerProfile", id);
            applyAnalyzerProfile (id);
        }
    };

    if (newInstance)
    {
        processor.setUiSetting ("analyzerProfile", 2);
        applyAnalyzerProfile (2);
    }

    processor.analysisChannel.store (channel.getSelectedId() == 6 ? 4 : channel.getSelectedId() - 1); // v0.84: id 6 = side mono (vista side)
    {   // v0.84: modo de monitor inicial desde el combo restaurado (el panel
        // de referencia ya no pisa con refMono al construirse).
        const int cid = channel.getSelectedId();
        processor.setMonitorMode (cid == 1 ? 1 : cid == 6 ? 3 : cid == 2 ? (soloInPlace ? 4 : 6) : cid == 3 ? (soloInPlace ? 5 : 7) : 0);
    }
    stereoButton.setToggleState (channel.getSelectedId() == 4, juce::dontSendNotification);
    monoButton.setToggleState (channel.getSelectedId() == 1, juce::dontSendNotification);
    sideButton.setToggleState (channel.getSelectedId() == 6, juce::dontSendNotification);

    double savedGain = double (processor.getUiSetting ("bubbleGain", 0.0));
    displayGain.setValue (savedGain, juce::dontSendNotification);
    displayGain.onValueChange = [this]
    {
        processor.setUiSetting ("bubbleGain", displayGain.getValue());
        repaint();
    };

    // Settings panel (MeteringClone style) - kept as hidden child for offscreen fallback
    addChildComponent (settingsPanel);

    resetBandState();
    loadBubbles();
    loadStrokes();
    updateVisibility();
    resized();
    applyAccentColour();
    tooltips.toFront (false);
    startTimerHz (30);
}

SpectrumEditor::~SpectrumEditor()
{
    bankImportAbort.store (true); // v0.82
    if (bankThread.joinable())
        bankThread.join();
    if (stemOffsetPending)
    {
        stemOffsetPending = false;
        saveStemBankIndex(); // Fase 1b+: no perder el ultimo ajuste
    }
    if (stemAiJob)
        stemAiJob->cancel.store (true); // Fase 1b
    if (stemAiThread.joinable())
        stemAiThread.join();
    processor.vizTab.store (3);   // v0.42: no seguir analizando al cerrar
    processor.setUiVizMask (0);   // v0.84 opt: editor destruido => nada a la vista
    processor.setScopeCaptureOn (false);   // tier B
    processor.setLatencyCaptureOn (false); // tier B
    if (&juce::LookAndFeel::getDefaultLookAndFeel() == &menuLookAndFeel)
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr); // v0.84
    setLookAndFeel (nullptr);
}

//==============================================================================
// Analyzer Profiles (Logic vs T-Racks)
void SpectrumEditor::applyAnalyzerProfile (int profileId)
{
    if (profileId != 1 && profileId != 2) return;

    const auto apply = [this] (juce::ComboBox& box, const char* key, int id)
    {
        box.setSelectedId (id, juce::sendNotificationSync);
        processor.setUiSetting (juce::Identifier (key), id);
    };

    apply (mode, "mode", 3);
    apply (bands, "bands", 2);
    apply (tilt, "tilt", 1);
    apply (zoom, "zoom", 1);

    if (profileId == 1) // Logic
    {
        // Same response as T-Racks: identical engine (RTA bands) and
        // identical ballistics; only the colour palette and the X-axis
        // labels differ.
        apply (detail, "detail", 3);
        apply (channel, "channel", 4); // v0.84: los perfiles ya no fuerzan Mono al arrancar
        apply (hold, "hold", 1);
        apply (rate, "rate", 7);
        apply (top, "top", 3);
        apply (range, "range", 5);
        apply (axis, "axis", 1);
        status.setText ("Logic: 1/6, Stereo, Peak, hold off, 1000 ms", juce::dontSendNotification);
        axis.setSelectedId (1, juce::dontSendNotification);
    }
    else // T-Racks
    {
        apply (detail, "detail", 3);
        apply (channel, "channel", 4); // v0.84: los perfiles ya no fuerzan Mono al arrancar
        apply (hold, "hold", 1);
        apply (rate, "rate", 7);
        apply (top, "top", 3);
        apply (range, "range", 5);
        apply (axis, "axis", 2);
        status.setText ("T-Racks: 1/6, Stereo, Peak, hold off, 1000 ms", juce::dontSendNotification);
        axis.setSelectedId (2, juce::dontSendNotification);
    }

    infiniteByButton = false;
    frozen = false;
    signalMeter.frozen = false;
    freezeButton.setToggleState (false, juce::dontSendNotification);
    bandSignature = -1;
    resetBandState();
    repaint();
}

void SpectrumEditor::resetBandState()
{
    for (int i = 0; i < 512; ++i)
    {
        bandPower[i] = 0;
        bandPeak[i] = -120;
        referenceBandPower[i] = 0;
        referenceBandPeak[i] = -120;
        referenceBandSmoothed[i] = -120;
        bandHeld[i] = -120;
        bandHeldUntil[i] = 0;
        bandSmoothed[i] = -120;
        bandAveraged[i] = -120;
        bandRmsCurve[i] = -120;
        referenceBandRmsCurve[i] = -120;
        bandInfPower[i] = 0.0;
        referenceBandInfPower[i] = 0.0;
    }
    infFrames = 0;
    lastRmsMode = -1;
    rtaLive.reset();
    rtaReference.reset();
    resetWidthAnalysis(); // P1
}

int SpectrumEditor::plotStyleId() const
{
    return juce::jlimit (1, 5, plotStyle.getSelectedId());
}

void SpectrumEditor::displayCurveInto (std::vector<float>& out, const float* src, int n,
                                       const std::vector<float>& centres) const
{
    out.assign (size_t (juce::jmax (0, n)), -120.0f);
    if (n <= 0 || src == nullptr) return;

    const int sm = smoothing.getSelectedId();
    if (sm <= 1 || int (centres.size()) < n)
    {
        for (int i = 0; i < n; ++i) out[size_t (i)] = src[i];
        return;
    }

    // Fixed fractional-octave widths, or an ERB (human auditory filter) kernel.
    const bool erb = sm == 6;
    const float widthOct = sm == 2 ? 1.0f
                         : sm == 3 ? 1.0f / 3.0f
                         : sm == 4 ? 1.0f / 6.0f
                                   : 1.0f / 12.0f;
    const double sigmaOct = double (widthOct) / 2.355; // Gaussian FWHM

    for (int i = 0; i < n; ++i)
    {
        const double fi = double (centres[size_t (i)]);
        if (! (fi > 0.0)) { out[size_t (i)] = src[i]; continue; }
        const double erbHz = 24.7 * (4.37 * fi / 1000.0 + 1.0);
        double powerSum = 0.0, weightSum = 0.0;

        for (int j = 0; j < n; ++j)
        {
            const double fj = double (centres[size_t (j)]);
            if (! (fj > 0.0)) continue;

            double d, w;
            if (erb)
            {
                d = (fj - fi) / erbHz;
                if (std::abs (d) > 4.0) continue;
            }
            else
            {
                d = std::log2 (fj / fi) / sigmaOct;
                if (std::abs (d) > 4.0) continue;
            }
            w = std::exp (-0.5 * d * d);
            powerSum += w * std::pow (10.0, double (src[j]) / 10.0);
            weightSum += w;
        }

        out[size_t (i)] = weightSum > 0.0
            ? float (10.0 * std::log10 (powerSum / weightSum + 1.0e-12))
            : src[i];
    }
}

std::vector<float> SpectrumEditor::displayCurve (const float* src, int n,
                                                 const std::vector<float>& centres) const
{
    std::vector<float> out;
    displayCurveInto (out, src, n, centres);
    return out;
}

juce::Path SpectrumEditor::makeShadowPath (const float* hi, const float* lo, int n,
                                          const std::vector<float>& centres,
                                          float viewLo, float viewHi, float tiltDbPerOct) const
{
    std::vector<juce::Point<float>> up, down;
    for (int i = 0; i < n && i < int (centres.size()); ++i)
    {
        const float center = centres[size_t (i)];
        if (center < viewLo || center > viewHi) continue;
        if (hi[i] <= -150.0f || lo[i] <= -150.0f) continue;
        const float tilt = tiltDbPerOct * std::log2 (center / 1000.0f);
        const float x = xForHz (center);
        up.emplace_back (x, yForDb (hi[i] + tilt));
        down.emplace_back (x, yForDb (lo[i] + tilt));
    }
    juce::Path path;
    if (up.size() < 2) return path;
    path.startNewSubPath (up.front());
    for (size_t k = 1; k < up.size(); ++k) path.lineTo (up[k]);
    for (size_t k = down.size(); k-- > 0;) path.lineTo (down[k]);
    path.closeSubPath();
    return path;
}

juce::Path SpectrumEditor::makeCurvePath (const float* db, int n,
                                          const std::vector<float>& centres,
                                          float viewLo, float viewHi,
                                          float tiltDbPerOct) const
{
    juce::Path path;
    bool first = true;
    for (int i = 0; i < n; ++i)
    {
        const float center = centres[size_t (i)];
        if (center < viewLo || center > viewHi) continue;
        const float value = db[i] + tiltDbPerOct * std::log2 (center / 1000.0f);
        if (! std::isfinite (value)) continue;
        const float x = xForHz (center);
        const float y = yForDb (value);
        if (first) { path.startNewSubPath (x, y); first = false; }
        else path.lineTo (x, y);
    }
    return path;
}

bool SpectrumEditor::shouldUseRta() const
{
    const int id = detail.getSelectedId();
    return id >= 3 && id <= 6;
}

void SpectrumEditor::prepareRtaIfNeeded()
{
    if (!shouldUseRta()) return;

    const double sr = processor.getCurrentSampleRate();
    if (sr < 1000.0) return;

    auto& apvts = processor.getApvts();
    auto param = [&apvts] (const char* id) -> float
    {
        if (auto* p = dynamic_cast<juce::AudioParameterFloat*> (apvts.getParameter (id)))
            return p->get();
        return 0.0f;
    };
    // The RTA page of the Metering settings panel edits these APVTS values;
    // the visible bars read the same ones so both stay 1:1.
    const float attack   = param (ParamIDs::rtaAttackTime);
    const float release  = param (ParamIDs::rtaReleaseTime);
    const float peakHold = param (ParamIDs::rtaPeakHoldTime);
    const float overlap  = param (ParamIDs::rtaOverlapCoeff);
    const float fLow     = param (ParamIDs::rtaFreqLow);
    const float fHigh    = param (ParamIDs::rtaFreqHigh);

    const bool rmsOnCfg  = static_cast<bool> (processor.getUiSetting ("rtaRms", false));
    const bool rmsTrueCfg = static_cast<bool> (processor.getUiSetting ("rmsTrue", false));
    const int  rmsWinCfg = juce::jlimit (0, 2, static_cast<int> (processor.getUiSetting ("rmsWinIdx", 1)));
    const int sig = (static_cast<bool> (processor.getUiSetting ("bandNorm", false)) ? 1000000000 : 0)
                  + (rmsOnCfg ? 500000000 : 0) + (rmsTrueCfg ? 250000000 : 0) + rmsWinCfg * 1000000
                  + detail.getSelectedId() * 10000000
                  + channel.getSelectedId() * 100000
                  + juce::jlimit (0, 2000, int (release)) * 10
                  + juce::jlimit (0, 1000, int (attack))
                  + juce::jlimit (0, 20000, int (fLow)) * 3
                  + juce::jlimit (0, 22000, int (fHigh)) * 7
                  + juce::jlimit (0, 10000, int (peakHold))
                  + juce::jlimit (0, 400, int (overlap * 100.0f));
    if (sig == rtaConfigSignature && sr == rtaConfiguredRate) return;

    // The visible "Filtro / detalle" combo is the RTA filter selector:
    // id 3 = 1/6, id 4 = 1 octave, id 5 = 1/3, id 6 = 1/12.
    const int detailId = detail.getSelectedId();
    const int filtersPerOct = detailId == 4 ? 1
                            : detailId == 5 ? 3
                            : detailId == 6 ? 12
                                            : 6;

    // MeteringClone's exact bar engine. The grid is anchored so 20 kHz is the
    // top band centre (60 bands at 1/6 from 21.92 Hz), the bands are prewarped
    // 4th-order Butterworth, attack is instant, release 1000 ms by default.
    float lo = juce::jlimit (20.0f, 20000.0f, fLow);
    float hi = juce::jlimit (20.0f, 20000.0f, fHigh);
    if (hi <= lo * 1.05f) hi = juce::jmin (20000.0f, lo * 1.05f + 1.0f);

    RtaBank::Config rc;
    rc.sampleRate        = sr;
    rc.freqLow           = lo;
    rc.freqHigh          = hi;
    rc.filtersPerOct     = filtersPerOct;
    rc.overlapCoeff      = juce::jlimit (0.5f, 4.0f, overlap);
    rc.attackMs          = juce::jmax (0.0f, attack);
    rc.releaseMs         = juce::jmax (1.0f, release);
    rc.peakHoldMs        = juce::jmax (0.0f, peakHold);
    rc.tiltSlopeDbPerOct = 0.0f;                 // editor applies the UI tilt once
    rc.channelMode       = 0;                    // popFFT already selected the channel
    rc.normalizeBandwidth = static_cast<bool> (processor.getUiSetting ("bandNorm", false));
    rc.rmsMode           = rmsOnCfg || rmsTrueCfg;
    rc.rmsSineCal        = ! rmsTrueCfg;
    rc.rmsWindowMs       = (rmsWinCfg == 0) ? 500.0f : (rmsWinCfg == 2) ? 2000.0f : 1000.0f;

    rtaLive.setConfig (rc);
    rtaLive.prepare (sr);
    rtaReference.setConfig (rc);
    rtaReference.prepare (sr);

    rtaConfigSignature = sig;
    rtaConfiguredRate = sr;
    resetBandState();
}

void SpectrumEditor::getBandLayout (int& count, int& first, float& divisions) const
{
    divisions = detail.getSelectedId() == 4 ? 1.0f : detail.getSelectedId() == 5 ? 3.0f : detail.getSelectedId() == 6 ? 12.0f : 6.0f;

    if (shouldUseRta() && !rtaLive.getBandCentersHz().empty())
    {
        count = std::min (512, int (rtaLive.getBandCentersHz().size()));
        first = 0;
        return;
    }

    bool fractional = detail.getSelectedId() >= 3;
    const float bandAnchor = detail.getSelectedId() == 3 ? 987.7666f : 1000.0f;
    first = fractional ? int (std::floor (divisions * std::log2 (lowHz() / bandAnchor) + 0.5f)) : 0;
    int last = fractional ? int (std::floor (divisions * std::log2 (highHz() / bandAnchor) + 0.5f)) : 0;
    count = fractional ? last - first + 1 : numBands();
    count = juce::jlimit (1, 512, count);
}

void SpectrumEditor::getBandEdges (int index, int count, int first, float divisions, float& low, float& high) const
{
    if (shouldUseRta() && index >= 0 && index < int (rtaLive.getBandCentersHz().size()))
    {
        const float center = rtaLive.getBandCentersHz()[size_t (index)];
        low = center * std::pow (2.0f, -0.5f / divisions);
        high = center * std::pow (2.0f, 0.5f / divisions);
        return;
    }

    if (detail.getSelectedId() >= 3)
    {
        const float bandAnchor = detail.getSelectedId() == 3 ? 987.7666f : 1000.0f;
        low = bandAnchor * std::pow (2.0f, (float (first + index) - 0.5f) / divisions);
        high = bandAnchor * std::pow (2.0f, (float (first + index) + 0.5f) / divisions);
    }
    else
    {
        low = lowHz() * std::pow (highHz() / lowHz(), float (index) / count);
        high = lowHz() * std::pow (highHz() / lowHz(), float (index + 1) / count);
    }
}

float SpectrumEditor::topDb() const
{
    // The Metering settings panel edits analyzerMagHigh/Low; read those so the
    // panel controls the graph exactly. The combos remain quick presets that
    // write the same parameters.
    if (auto* p = dynamic_cast<juce::AudioParameterFloat*> (
            processor.getApvts().getParameter (ParamIDs::analyzerMagHigh)))
        return p->get();

    switch (top.getSelectedId())
    {
        case 1: return 10;
        case 2: return 5;
        case 3: return 0;
        default: return -5;
    }
}

float SpectrumEditor::rangeDb() const
{
    if (auto* hi = dynamic_cast<juce::AudioParameterFloat*> (
            processor.getApvts().getParameter (ParamIDs::analyzerMagHigh)))
        if (auto* lo = dynamic_cast<juce::AudioParameterFloat*> (
                processor.getApvts().getParameter (ParamIDs::analyzerMagLow)))
            return juce::jmax (10.0f, hi->get() - lo->get());

    switch (range.getSelectedId())
    {
        case 1: return 40;
        case 2: return 60;
        case 3: return 80;
        case 5: return 50;
        case 6: return 90;
        case 7: return 130;
        default: return 100;
    }
}

float SpectrumEditor::releaseDb() const
{
    switch (rate.getSelectedId())
    {
        case 1: return 5;
        case 2: return 11.8f;
        case 3: return 24;
        case 5: return 240;
        case 6: return 120;
        case 7: return 60;
        case 8: return 18;
        case 9: return 20;
        case 10: return 22;
        default: return 48;
    }
}

int SpectrumEditor::numBands() const
{
    return detail.getSelectedId() == 2 ? 255 : (bands.getSelectedId() == 1 ? 31 : bands.getSelectedId() == 3 ? 127 : 63);
}

float SpectrumEditor::lowHz() const { return 16.0f; }

float SpectrumEditor::highHz() const
{
    return zoom.getSelectedId() == 2 ? 250.0f : zoom.getSelectedId() == 3 ? 500.0f : 22000.0f;
}

float SpectrumEditor::tiltSlope() const
{
    switch (tilt.getSelectedId())
    {
        case 2: return 3.0f;
        case 3: return 4.5f;
        case 4: return 6.0f;
        case 5: return 9.0f;
        default: return 0.0f;
    }
}

//==============================================================================
// Reffrey -> Ultimate Reference reference adaptation
//
// The captures from reffrey.com use an analyzer with a SPAN-like default
// display slope (4.5 dB/oct). Our RTA shows pink noise flat, so a transcribed
// Reffrey axis appears to fall steeply towards the highs and the marks sit
// very low in our graph. We do NOT touch the analyzer or its measurements:
// only the preset marks are projected onto our display axis.
//
//   delta(f) = slope * log2(f / 1000)
//
// All marks of a song receive the same frequency-dependent shift (anchored at
// 1 kHz). For "Relativo al mas alto" the set is then renormalised so the
// highest mark still lands on the chosen relative anchor. This preserves the
// cohesion of the capture: marks at the same frequency keep their exact gap,
// and every instrument is shifted by the same rule.
float SpectrumEditor::presetAdaptSlopeForId (int id)
{
    switch (id)
    {
        case kPresetAdapt3:  return 3.0f;
        case kPresetAdapt45: return 4.5f;
        case kPresetAdapt6:  return 6.0f;
        default:             return 0.0f;
    }
}

float SpectrumEditor::presetAdaptSlope() const
{
    return presetAdaptSlopeForId (presetAdapt.getSelectedId());
}

float SpectrumEditor::reffreyCompensationDb (float hz, float slopeDbPerOct)
{
    if (! (hz > 0.0f) || ! std::isfinite (hz) || slopeDbPerOct == 0.0f)
        return 0.0f;
    return slopeDbPerOct * float (std::log2 (double (hz) / 1000.0));
}

float SpectrumEditor::songAnchorBaseDb (const SongPreset& song) const
{
    return song.type == "Relativo al mas alto"
               ? float ((anchor.getSelectedId() - 1) * 5 - 20)
               : 0.0f;
}

float SpectrumEditor::adaptedPresetMarkDb (const SongPreset& song, const PresetMark& mark) const
{
    const float slope = presetAdaptSlope();
    auto adaptedRelative = [slope] (const PresetMark& m)
    {
        const float low = juce::jmax (1.0f, m.low);
        const float high = juce::jmax (low, m.high);
        const float centerHz = std::sqrt (low * high);
        return m.db + reffreyCompensationDb (centerHz, slope);
    };

    float value = adaptedRelative (mark);
    if (song.type == "Relativo al mas alto" && ! song.marks.empty())
    {
        float highest = -1.0e30f;
        for (const auto& m : song.marks)
            highest = juce::jmax (highest, adaptedRelative (m));
        if (highest > -1.0e29f)
            value -= highest;
    }
    return value + songAnchorBaseDb (song);
}

void SpectrumEditor::setPresetAdaptation (int id)
{
    const int clamped = juce::jlimit (kPresetAdaptOriginal, kPresetAdapt6, id);
    if (presetAdapt.indexOfItemId (clamped) < 0)
        return;
    presetAdapt.setSelectedId (clamped, juce::sendNotificationSync);
    processor.setUiSetting ("presetReffreyAdapt", presetAdapt.getSelectedId());
    repaint();
}

//==============================================================================
// Settings Menu (MeteringClone style - gear button)
//==============================================================================
// Hover help for the settings popup menu (showSettingsMenu).
//
// JUCE PopupMenu items have no tooltip support, so this polls the component
// under the mouse while the settings menu is open (timerCallback drives it).
// Menu items are components whose accessibility title is the item text, and
// their window component is named "menu"; the title is matched against the
// help table below. After ~0.9 s hovering the same item, a small top-level
// tooltip window appears next to the cursor explaining what the option
// changes. The native menu is untouched: clicks, submenus and keyboard
// navigation behave exactly as before.
namespace
{

class MenuHelpTip final : public juce::Component
{
public:
    void setTipText (const juce::String& newText)
    {
        text = newText;
        repaint();
    }

    int heightForWidth (int width) const
    {
        const juce::Font font (juce::FontOptions (13.0f));
        const float maxTextWidth = float (juce::jmax (40, width - 16));
        const float spaceWidth = font.getStringWidthFloat (juce::String (" "));

        int lines = 1;
        float currentLineWidth = 0.0f;
        int index = 0;
        const int length = text.length();

        while (index < length)
        {
            while (index < length && text[index] == ' ')
                ++index;

            if (index >= length)
                break;

            int end = index;
            while (end < length && text[end] != ' ')
                ++end;

            const float wordWidth = font.getStringWidthFloat (text.substring (index, end));

            if (currentLineWidth > 0.0f && currentLineWidth + spaceWidth + wordWidth > maxTextWidth)
            {
                ++lines;
                currentLineWidth = wordWidth;
            }
            else
            {
                currentLineWidth += (currentLineWidth > 0.0f ? spaceWidth : 0.0f) + wordWidth;
            }

            index = end;
        }

        return int (std::ceil (float (lines) * font.getHeight() * 1.3f)) + 14;
    }

    void paint (juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat();
        g.setColour (juce::Colour (0xf21a1a1a));
        g.fillRoundedRectangle (bounds, 4.0f);
        g.setColour (juce::Colour (0xff4d4d4d));
        g.drawRoundedRectangle (bounds.reduced (0.5f), 4.0f, 1.0f);
        g.setColour (juce::Colours::white);
        g.setFont (juce::Font (juce::FontOptions (13.0f)));
        g.drawFittedText (text, getLocalBounds().reduced (8, 7), juce::Justification::topLeft, 10);
    }

private:
    juce::String text;
};

// Help text per settings-menu item, keyed by the exact item text (the
// accessibility title of the popup item component).
juce::String menuHelpTextForTitle (const juce::String& title)
{
    using Entry = std::pair<juce::String, juce::String>;
    static const Entry entries[] =
    {
        // Sub-menu headers (root of the settings menu)
        { "Filtro / detalle", "Resolucion del analisis: Normal por FFT o filtrobank de 1, 1/3, 1/6, 1/12 de octava o 1/6 suavizada. Mas detalle = mas bandas y picos mas finos." },
        { "Canal", "Senal que alimenta el analizador: mono (L+R)/2, L, R, estereo por potencia L/R o Side mono (L-R)/2." },
        { "Rango de frecuencia", "Ventana de frecuencias del eje X: completo 16 Hz-22 kHz o zoom en graves (16-250 / 16-500 Hz)." },
        { "Top", "Techo de la escala vertical en dB." },
        { "Range", "Rango vertical total de la escala en dB, desde el techo hacia abajo." },
        { "Tilt visual", "Inclinacion aplicada solo a la presentacion (realza los agudos por octava). No cambia el audio ni la medicion." },
        { "Return rate", "Velocidad de caida del trazado despues de los picos, en dB por segundo." },
        { "Peak hold", "Tiempo que el pico retenido se mantiene antes de empezar a caer." },
        { "Etiquetas eje X", "Formato de las etiquetas de frecuencia del eje horizontal." },
        { scUtf8 ("Altura del gráfico"), "Altura del area del grafico respecto del panel (97 a 103 %)." },
        { "Ancla relativa", "Nivel de ancla en dBFS para la escala relativa de las marcas de preset." },
        { "Refs Reffrey (adaptacion)", "Como se proyectan las referencias Reffrey sobre la escala RTA al dibujar sus marcas (solo visual)." },
        { "Cantidad de barras (normal)", "Cantidad de barras del modo normal: 31, 63 o 127." },
        { "Bandas, burbujas y reporte", "Ajustes de bandas RTA (normalizacion y nivel RMS), snap de burbujas, sombra min/max y reportes." },
        { scUtf8 ("Actualización LUFS"), "Cada cuantos bloques de audio se recalcula el medidor LUFS. Mas frecuente = lectura mas inmediata y mas CPU." },
        { "Estilo del medidor", "Apariencia del medidor de nivel de entrada." },
        { "Color del acento", "Color de acento de la interfaz y del analizador (espectro, subrayados, Lissajous). La aguja del VU no cambia. Por defecto: cian actual del analizador." },

        // Root items
        { scUtf8 ("Vista por bandas (mezcla / ref / delta)"), "Activa la vista por bandas: resumen por banda de la mezcla, la referencia y la delta A-B." },
        { "Curva Delta (A-B)", "Dibuja la curva de diferencia entre mezcla y referencia (A menos B) en el carril delta." },
        { "Promedio de slots cargados", "La referencia mostrada es el promedio de todas las ranuras cargadas." },
        { scUtf8 ("Osciloscopio (mezcla / ref)"), "Muestra el osciloscopio de la mezcla y de la referencia activa." },
        { scUtf8 ("Estado de medición"), "Abre el diagnostico con el estado de la medicion: niveles, rangos y ajustes activos." },
        { "Diagnostico de mezcla", "Abre el diagnostico de la mezcla: niveles, correlacion y ajustes aplicados." },
        { "Tabla de fingerprints", "Abre la tabla de huellas digitales (fingerprints) de las referencias." },
        { "Exportar PNG", "Guarda una captura PNG del grafico actual." },
        { "Exportar CSV", "Exporta los datos del grafico (frecuencia/nivel) a un archivo CSV." },
        { "Acerca de", "Muestra la informacion del plugin." },

        // Filtro / detalle
        { "Normal", "Analisis normal por FFT (sin filtrobank por bandas): respuesta rapida y general." },
        { "Alta: 255 bandas", "255 bandas: maxima resolucion en modo normal." },
        { "1/6 octava", "Filtrobank de 1/6 de octava (unas 63 bandas): buen balance entre detalle y estabilidad." },
        { "1 octava", "Filtrobank de 1 octava (unas 10 bandas): curva gruesa y muy estable." },
        { "1/3 octava", "Filtrobank de 1/3 de octava (unas 31 bandas): el estandar de los RTA clasicos. Con la normalizacion activada, esta es la referencia (0 dB de offset)." },
        { "1/12 octava", "Filtrobank de 1/12 de octava (unas 127 bandas): maximo detalle, curva mas dentada." },
        { "1/6 suave (exp)", "1/6 de octava con suavizado exponencial: detalle de 1/6 con una curva mas sedosa." },

        // Canal
        { "Mono (L+R)/2", "Suma L+R y divide por 2: una senal mono promediada de ambos canales." },
        { "L", "Analiza solo el canal izquierdo." },
        { "R", "Analiza solo el canal derecho." },
        { scUtf8 ("Estéreo (potencia L/R)"), "Suma la potencia de L y R sin mezclar sus fases (ideal para material estereo ancho)." },
        { "Side mono (L-R)/2", "Analiza y escucha la senal Side: la diferencia entre canales dividida por 2, plegada a mono (estilo Metric AB)." },

        // Rango de frecuencia
        { "Completo: 16 Hz - 22 kHz", "Muestra todo el espectro, de 16 Hz a 22 kHz." },
        { "Graves: 16 - 250 Hz", "Zoom en graves: solo de 16 a 250 Hz, con mas detalle en los bajos." },
        { "Graves: 16 - 500 Hz", "Zoom en graves y medios-bajos: de 16 a 500 Hz." },

        // Top / Range
        { "+10 dB", "Techo de la escala vertical en +10 dB: mas margen arriba, los picos ocupan menos pantalla." },
        { "+5 dB", "Techo de la escala vertical en +5 dB." },
        { "0 dB", "Techo de la escala vertical en 0 dB." },
        { "-5 dB", "Techo de la escala vertical en -5 dB: todo lo que pase de ahi queda pegado al borde superior." },
        { "40 dB", "Rango vertical de 40 dB: la curva se ve muy amplificada en altura." },
        { "60 dB", "Rango vertical de 60 dB." },
        { "80 dB", "Rango vertical de 80 dB." },
        { "100 dB", "Rango vertical de 100 dB: se ven los detalles finos cerca del piso." },
        { "50 dB", "Rango vertical de 50 dB." },
        { "90 dB", "Rango vertical de 90 dB." },
        { "130 dB", "Rango vertical de 130 dB: maxima profundidad visible." },

        // Tilt visual
        { "Tilt 0 dB/oct", "Sin inclinacion: la curva se muestra tal cual mide." },
        { "Tilt +3 dB/oct", "Realza 3 dB por octava hacia los agudos (solo visual)." },
        { "+4.5 dB/oct", "Realza 4,5 dB por octava hacia los agudos (solo visual)." },
        { "+6 dB/oct", "Realza 6 dB por octava hacia los agudos (solo visual)." },
        { "+9 dB/oct", "Realza 9 dB por octava hacia los agudos (solo visual)." },

        // Return rate
        { "5 dB/s", "Caida lenta despues de los picos: 5 dB por segundo. Curva suave y persistente." },
        { "11.8 dB/s", "Caida de 11,8 dB por segundo despues de los picos." },
        { "24 dB/s", "Caida de 24 dB por segundo despues de los picos." },
        { "48 dB/s", "Caida rapida: 48 dB por segundo despues de los picos." },
        { "250 ms (240 dB/s)", "Caida rapidisima: -60 dB en 250 ms (el trazado sigue casi al instante)." },
        { "500 ms (120 dB/s)", "Caida de -60 dB en 500 ms." },
        { "1000 ms (60 dB/s)", "Caida de -60 dB en 1 segundo (el clasico de 60 dB/s)." },
        { "18 dB/s (exp)", "Caida exponencial de 18 dB/s: rapida al principio y suave al final." },
        { "20 dB/s (exp)", "Caida exponencial de 20 dB/s: rapida al principio y suave al final." },
        { "22 dB/s (exp)", "Caida exponencial de 22 dB/s: rapida al principio y suave al final." },

        // Peak hold
        { "Apagado", "Sin retencion de picos: la marca de pico sigue a la curva en vivo." },
        { "1 s", "El pico retenido se mantiene 1 segundo antes de caer." },
        { "2 s", "El pico retenido se mantiene 2 segundos antes de caer." },
        { "3 s", "El pico retenido se mantiene 3 segundos antes de caer." },
        { "10 s", "El pico retenido se mantiene 10 segundos antes de caer." },
        { "Infinito", "El pico retenido no cae nunca, hasta que lo resetees." },

        // Etiquetas eje X
        { "Logic", "Etiquetas de frecuencia del eje X con el formato de Logic." },
        { "T-RackS", "Etiquetas de frecuencia del eje X con el formato de T-RackS." },

        // Altura del grafico
        { "97 %", "El grafico ocupa el 97 % de la altura del panel." },
        { "98 %", "El grafico ocupa el 98 % de la altura del panel." },
        { "99 %", "El grafico ocupa el 99 % de la altura del panel." },
        { "99.5 %", "El grafico ocupa el 99,5 % de la altura del panel." },
        { "100 %", "El grafico ocupa el 100 % de la altura del panel." },
        { "100.5 %", "El grafico ocupa el 100,5 % de la altura del panel." },
        { "101 %", "El grafico ocupa el 101 % de la altura del panel." },
        { "102 %", "El grafico ocupa el 102 % de la altura del panel." },
        { "103 %", "El grafico ocupa el 103 % de la altura del panel." },

        // Ancla relativa
        { "Ancla -20 dBFS", "Ancla relativa en -20 dBFS para las marcas de preset." },
        { "Ancla -15 dBFS", "Ancla relativa en -15 dBFS para las marcas de preset." },
        { "Ancla -10 dBFS", "Ancla relativa en -10 dBFS para las marcas de preset." },
        { "Ancla -5 dBFS", "Ancla relativa en -5 dBFS para las marcas de preset." },
        { "Ancla 0 dBFS", "Ancla relativa en 0 dBFS para las marcas de preset." },

        // Refs Reffrey (adaptacion)
        { "Refs originales", "Las marcas Reffrey se dibujan con sus valores originales, sin adaptar." },
        { scUtf8 ("Comp. 3 dB/oct"), "Adapta solo la visualizacion Reffrey a la escala RTA con compensacion de 3 dB/octava anclada en 1 kHz. No cambia el audio ni la medicion." },
        { scUtf8 ("Comp. 4,5 dB/oct"), "Adapta solo la visualizacion Reffrey a la escala RTA con compensacion de 4,5 dB/octava anclada en 1 kHz. No cambia el audio ni la medicion." },
        { scUtf8 ("Comp. 6 dB/oct"), "Adapta solo la visualizacion Reffrey a la escala RTA con compensacion de 6 dB/octava anclada en 1 kHz. No cambia el audio ni la medicion." },

        // Cantidad de barras (normal)
        { "31", "31 barras en modo normal." },
        { "63", "63 barras en modo normal." },
        { "127", "127 barras en modo normal." },

        // Bandas, burbujas y reporte
        { "Normalizar bandas por ancho (ruido igual en 31, 63 y 127)", "Suma 10*log10(N/3) dB a cada banda (referido a 1/3 de octava): el mismo ruido mide igual en 31, 63 y 127 bandas. Apagada, cada banda mide su energia real y las bandas finas leen mas bajo." },
        { "Nivel principal en RMS (en vez de pico)", "El nivel principal pasa del detector de pico a RMS (con la ventana elegida), sumando +3,01 dB de calibracion de seno para que una senal senoidal lea su pico." },
        { "RMS verdadero (sin +3,01 dB)", "Nivel principal RMS sin los +3,01 dB: es el RMS verdadero de cada banda. Al marcarla se activa tambien el nivel RMS; al desmarcarla vuelve el RMS calibrado." },
        { "Ventana RMS", "Tiempo de promediado de potencia del nivel RMS: 0,5, 1 o 2 segundos." },
        { scUtf8 ("0,5 s (responde rapido)"), "Promedio de 0,5 s: responde rapido, con una curva mas nerviosa." },
        { "1 s (recomendado)", "Promedio de 1 s: buen balance entre estabilidad y velocidad de respuesta." },
        { "2 s (mas estable)", "Promedio de 2 s: curva muy estable, pero tarda en reaccionar a los cambios." },
        { "Snap de burbujas", "Ajuste magnetico de las burbujas al crearlas o moverlas." },
        { "Sin snap", "Sin ajuste: la burbuja queda exactamente donde la dibujas." },
        { "1/3 de octava", "La burbuja se ajusta a la frecuencia central de 1/3 de octava mas cercana." },
        { "1/6 de octava", "La burbuja se ajusta a la frecuencia central de 1/6 de octava mas cercana." },
        { "1/12 de octava", "La burbuja se ajusta a la frecuencia central de 1/12 de octava mas cercana." },
        { "Nota musical (temperamento igual, A4 = 440 Hz)", "La burbuja se ajusta a la nota musical mas cercana (A4 = 440 Hz)." },
        { "Bloquear todas las burbujas", "Bloquea todas las burbujas: no se pueden mover ni editar hasta desbloquearlas." },
        { "Desbloquear todas las burbujas", "Desbloquea todas las burbujas para poder moverlas y editarlas." },
        { "Notas del preset...", "Abre la ventana para ver y editar las notas del preset guardado." },
        { "Exportar reporte (.md)", "Exporta un reporte en Markdown con las burbujas, los ajustes de bandas y las mediciones." },
        { "Generar burbujas desde la delta (8 mayores)", "Crea burbujas automaticamente en las 8 bandas con mayor diferencia (delta) entre mezcla y referencia." },
        { "Sombra de maximo y minimo (curva de mezcla)", "Dibuja la banda sombreada entre el minimo y el maximo historicos de la curva de mezcla." },

        // Actualizacion LUFS
        { scUtf8 ("Cada bloque (10 ms)"), "Recalcula LUFS en cada bloque de audio (unos 10 ms): lo mas inmediato, a costa de mas CPU." },
        { scUtf8 ("Cada 2 bloques (21 ms)"), "Recalcula LUFS cada unos 21 ms." },
        { scUtf8 ("Cada 4 bloques (43 ms)"), "Recalcula LUFS cada unos 43 ms." },
        { scUtf8 ("Cada 8 bloques (85 ms)"), "Recalcula LUFS cada unos 85 ms." },
        { scUtf8 ("Cada 16 bloques (171 ms)"), "Recalcula LUFS cada unos 171 ms." },
        { scUtf8 ("Cada 32 bloques (310 ms)"), "Recalcula LUFS cada unos 310 ms: minimo consumo, lectura mas lenta." },

        // Estilo del medidor
        { "Segmentado", "Medidor de nivel con segmentos tipo LED." },
        { "Cristal", "Medidor de nivel con estilo cristal continuo." },
        { "Pulido", "Medidor de nivel continuo con acabado pulido." }
    };

    for (const auto& entry : entries)
        if (title == entry.first)
            return entry.second;

    if (title.startsWith (juce::String ("Versi")))
        return "Muestra el numero de version actual del plugin.";

    return {};
}

} // namespace

void SpectrumEditor::hideMenuHelpTip()
{
    if (menuHelpTip != nullptr)
        menuHelpTip->setVisible (false);

    menuHelpShownTitle.clear();
}

void SpectrumEditor::updateMenuHelpTip()
{
    if (! settingsMenuHelpActive)
        return;

    const auto mousePos = juce::Desktop::getInstance().getMainMouseSource().getScreenPosition();
    auto* comp = juce::Desktop::getInstance().findComponentAt (mousePos.toInt());

    if (comp == nullptr)
    {
        menuHelpHoverTitle.clear();
        hideMenuHelpTip();
        return;
    }

    if (comp == menuHelpTip.get())
        return;

    // Only popup-menu items qualify: their window component is named "menu".
    bool inPopupMenu = false;
    for (auto* ancestor = comp; ancestor != nullptr; ancestor = ancestor->getParentComponent())
    {
        if (ancestor->getName() == "menu")
        {
            inPopupMenu = true;
            break;
        }
    }

    juce::String title;

    if (inPopupMenu)
    {
        if (auto* handler = comp->getAccessibilityHandler())
            title = handler->getTitle().trim();
    }

    const auto helpText = title.isEmpty() ? juce::String() : menuHelpTextForTitle (title);

    if (helpText.isEmpty())
    {
        menuHelpHoverTitle.clear();
        hideMenuHelpTip();
        return;
    }

    const auto nowMs = juce::int64 (juce::Time::getMillisecondCounter());

    if (title != menuHelpHoverTitle)
    {
        menuHelpHoverTitle = title;
        menuHelpHoverSinceMs = nowMs;

        if (menuHelpShownTitle != title)
            hideMenuHelpTip();
    }

    if (menuHelpShownTitle == title)
        return;

    if (nowMs - menuHelpHoverSinceMs < 900)
        return;

    if (menuHelpTip == nullptr)
    {
        menuHelpTip = std::make_unique<MenuHelpTip>();
        menuHelpTip->setInterceptsMouseClicks (false, false);
        menuHelpTip->addToDesktop (false);
        menuHelpTip->setAlwaysOnTop (true);
    }

    auto* tip = static_cast<MenuHelpTip*> (menuHelpTip.get());
    tip->setTipText (helpText);

    const int tipWidth = 300;
    const int tipHeight = tip->heightForWidth (tipWidth);
    tip->setSize (tipWidth, tipHeight);

    const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (
        juce::Rectangle<int> (int (mousePos.x), int (mousePos.y), 1, 1));
    const juce::Rectangle<int> area = display != nullptr
        ? display->userArea
        : juce::Rectangle<int> (int (mousePos.x) - 100, int (mousePos.y) - 100, 1000, 1000);

    int x = int (mousePos.x) + 16;
    int y = int (mousePos.y) + 18;

    if (x + tipWidth > area.getRight())
        x = int (mousePos.x) - tipWidth - 16;

    if (y + tipHeight > area.getBottom())
        y = int (mousePos.y) - tipHeight - 10;

    x = juce::jlimit (area.getX(), juce::jmax (area.getX(), area.getRight() - tipWidth), x);
    y = juce::jlimit (area.getY(), juce::jmax (area.getY(), area.getBottom() - tipHeight), y);

    tip->setBounds (x, y, tipWidth, tipHeight);
    tip->toFront (false);
    tip->setVisible (true);

    menuHelpShownTitle = title;
}

juce::Colour SpectrumEditor::accentColour() const
{
    switch (juce::jlimit (0, 5, int (processor.getUiSetting ("uiAccent", 0))))
    {
        case 1: return juce::Colour (0xff00f2ff);
        case 2: return juce::Colour (0xffffffff);
        case 3: return juce::Colour (0xffff2040);
        case 4: return juce::Colour (0xffa64dff);
        case 5: return juce::Colour (0xffffb000);
        default: return juce::Colour (0xff00e8ff);
    }
}

void SpectrumEditor::applyAccentColour()
{
    const auto acc = accentColour();
    std::function<void (juce::Component*)> walk = [&] (juce::Component* c)
    {
        if (auto* jb = dynamic_cast<JoinedButton*> (c)) jb->accentColourValue = acc;
        else if (auto* sb = dynamic_cast<ChannelSegmentButton*> (c)) sb->accentColourValue = acc;
        else if (auto* ib = dynamic_cast<ChannelIconButton*> (c)) ib->accentColourValue = acc;
        else if (auto* bb = dynamic_cast<BrushIconButton*> (c)) bb->accentColourValue = acc;
        else if (auto* rs = dynamic_cast<ReferenceSlotBar*> (c)) rs->accentColourValue = acc; // v0.84: raya de la ranura activa
        for (auto* child : c->getChildren())
            walk (child);
        c->repaint();
    };
    walk (this);
}

void SpectrumEditor::setAccentColor (int idx)
{
    processor.setUiSetting ("uiAccent", juce::jlimit (0, 5, idx));
    applyAccentColour();
    repaint();
}

void SpectrumEditor::showSettingsMenu()
{
    juce::PopupMenu menu;

    auto addOptions = [&menu] (const juce::String& title, juce::ComboBox& box, int group)
    {
        juce::PopupMenu sub;
        for (int i = 0; i < box.getNumItems(); ++i)
        {
            int id = box.getItemId (i);
            if (id > 0)
                sub.addItem (group * 1000 + id, box.getItemText (i), true, box.getSelectedId() == id);
        }
        menu.addSubMenu (title, sub);
    };

    addOptions ("Filtro / detalle", detail, 1);
    addOptions ("Canal", channel, 2);
    addOptions ("Rango de frecuencia", zoom, 3);
    addOptions ("Top", top, 4);
    addOptions ("Range", range, 5);
    addOptions ("Tilt visual", tilt, 6);
    addOptions ("Return rate", rate, 7);
    addOptions ("Peak hold", hold, 8);
    addOptions ("Etiquetas eje X", axis, 9);
    addOptions (scUtf8 ("Altura del gráfico"), graphHeight, 12);
    addOptions ("Ancla relativa", anchor, 14);
    addOptions ("Refs Reffrey (adaptacion)", presetAdapt, 11);
    addOptions ("Perfil del analizador", analyzerProfile, 19); // v0.84: el combo ya no se muestra en la ventana
    addOptions ("Cantidad de barras (normal)", bands, 10);

    menu.addItem (15208, scUtf8 ("Biblioteca de referencias...")); // v0.84: directo en la raiz del engranaje (ademas del submenu Banco)
    menu.addSeparator();
    // Band view toggle lives at the root of the front menu, not in a submenu.
    menu.addItem (14001, scUtf8 ("Vista por bandas (mezcla / ref / delta)"),
                  true, bandViewEnabled);
    menu.addItem (15004, scUtf8 ("Curva Delta (A-B)"), true, deltaCurveEnabled);
    menu.addItem (15005, scUtf8 ("Promedio de slots cargados"), true, referenceAverageEnabled);
    {
        juce::PopupMenu bandMenu;
        bandMenu.addItem (18001, scUtf8 ("Normalizar bandas por ancho (ruido igual en 31, 63 y 127)"), true,
                          static_cast<bool> (processor.getUiSetting ("bandNorm", false)));
        bandMenu.addItem (18070, scUtf8 ("Nivel principal en RMS (en vez de pico)"), true,
                          static_cast<bool> (processor.getUiSetting ("rtaRms", false)));
        bandMenu.addItem (18074, scUtf8 ("RMS verdadero (sin +3,01 dB)"), true,
                          static_cast<bool> (processor.getUiSetting ("rmsTrue", false)));
        {
            juce::PopupMenu rmsWinMenu;
            const int winNow = juce::jlimit (0, 2, static_cast<int> (processor.getUiSetting ("rmsWinIdx", 1)));
            rmsWinMenu.addItem (18071, scUtf8 ("0,5 s (responde rapido)"), true, winNow == 0);
            rmsWinMenu.addItem (18072, scUtf8 ("1 s (recomendado)"), true, winNow == 1);
            rmsWinMenu.addItem (18073, scUtf8 ("2 s (mas estable)"), true, winNow == 2);
            bandMenu.addSubMenu (scUtf8 ("Ventana RMS"), rmsWinMenu);
        }
        juce::PopupMenu snapMenu;
        const int snapNow = static_cast<int> (processor.getUiSetting ("bubbleSnap", 0));
        snapMenu.addItem (18010, "Sin snap", true, snapNow == 0);
        snapMenu.addItem (18011, "1/3 de octava", true, snapNow == 1);
        snapMenu.addItem (18012, "1/6 de octava", true, snapNow == 2);
        snapMenu.addItem (18013, "1/12 de octava", true, snapNow == 3);
        snapMenu.addItem (18014, "Nota musical (temperamento igual, A4 = 440 Hz)", true, snapNow == 4);
        bandMenu.addSubMenu ("Snap de burbujas", snapMenu);
        bandMenu.addSeparator();
        bandMenu.addItem (18020, "Bloquear todas las burbujas", canEditBubblesNow());
        bandMenu.addItem (18021, "Desbloquear todas las burbujas", canEditBubblesNow());
        bandMenu.addSeparator();
        bandMenu.addItem (18030, "Notas del preset...", true);
        bandMenu.addItem (18040, "Exportar reporte (.md)", true);
        bandMenu.addItem (18050, "Generar burbujas desde la delta (8 mayores)", canEditBubblesNow());
        bandMenu.addItem (18060, "Sombra de maximo y minimo (curva de mezcla)", true,
                          static_cast<bool> (processor.getUiSetting ("bandShade", false)));
        menu.addSubMenu (scUtf8 ("Bandas, burbujas y reporte"), bandMenu);
    }
    {
        juce::PopupMenu upd;
        const juce::String updLabels[] = { scUtf8 ("Cada bloque (10 ms)"),
                                           scUtf8 ("Cada 2 bloques (21 ms)"),
                                           scUtf8 ("Cada 4 bloques (43 ms)"),
                                           scUtf8 ("Cada 8 bloques (85 ms)"),
                                           scUtf8 ("Cada 16 bloques (171 ms)"),
                                           scUtf8 ("Cada 32 bloques (310 ms)") };
        const int updCur = int (std::lround (
            processor.getApvts().getRawParameterValue (ParamIDs::loudnessUpdateBlocks)->load()));
        for (int i = 0; i < 6; ++i)
            upd.addItem (16001 + i, updLabels[i], true, updCur == i);
        menu.addSubMenu (scUtf8 ("Actualización LUFS"), upd);
    }
    {
        juce::PopupMenu st;
        const juce::String styleLabels[] = { "Segmentado", "Cristal", "Pulido" };
        for (int i = 0; i < 3; ++i)
            st.addItem (17001 + i, styleLabels[i], true, signalMeter.style == i);
        menu.addSubMenu ("Estilo del medidor", st);
    }
    {
        juce::PopupMenu accentMenu;
        const int accentCur = juce::jlimit (0, 5, int (processor.getUiSetting ("uiAccent", 0)));
        const char* accentLabels[] = { "Cian actual (default)", "Cian neon", "Blanco neon",
                                       "Rojo intenso neon", "Violeta neon", "Ambar neon" };
        for (int i = 0; i < 6; ++i)
            accentMenu.addItem (16501 + i, scUtf8 (accentLabels[i]), true, accentCur == i);
        menu.addSubMenu (scUtf8 ("Color del acento"), accentMenu);
    }
    menu.addItem (15008, scUtf8 ("Osciloscopio (mezcla / ref)"), true, scopeEnabled);
    menu.addItem (18080, scUtf8 ("Líneas sobre las barras (hilos)"), true,
                  static_cast<bool> (processor.getUiSetting ("barThreads", false))); // v0.77
    // v0.78: Coach / Mapa tonal / ABX / QC
    menu.addItem (15010, scUtf8 ("Coach de referencia"));
    menu.addItem (15011, scUtf8 ("Mapa tonal (Tonal Balance)"), true, tonalEnabled);
    menu.addItem (15022, scUtf8 ("Solo tonal (ocultar curvas en vivo)"), true, tonalOnly); // v0.81
    menu.addItem (15014, scUtf8 ("ABX ciego (nuevo ensayo)"));
    menu.addItem (15015, scUtf8 ("Reiniciar medición LUFS"));
    // v0.79: EQ sugerida / snapshot / M-S rapido
    menu.addItem (15016, scUtf8 ("EQ sugerida por octavas"), true, eqSuggestEnabled);
    { // v0.81: preferencias de la EQ sugerida
        juce::PopupMenu avgMenu;
        static const char* avgLabels[] = { "En vivo", "5 s", "15 s", "30 s", "60 s", "120 s" };
        for (int i = 0; i < 6; ++i)
            avgMenu.addItem (15101 + i, avgLabels[i], true, eqAvgIdx == i);
        menu.addSubMenu (scUtf8 ("EQ sug.: promedio temporal"), avgMenu);
        juce::PopupMenu deadMenu;
        static const char* deadLabels[] = { "0 dB", "1 dB", "2 dB", "3 dB" };
        for (int i = 0; i < 4; ++i)
            deadMenu.addItem (15111 + i, deadLabels[i], true, eqDeadIdx == i);
        menu.addSubMenu (scUtf8 ("EQ sug.: zona muerta"), deadMenu);
    }
    menu.addItem (15023, scUtf8 ("EQ sug.: comparar por zona ancha (±1 oct)"), true, eqWideZone); // v0.81
    { // v0.82: banco de referencias
        juce::PopupMenu bankMenu;
        bankMenu.addItem (15208, scUtf8 ("Biblioteca de referencias...")); // v0.84
        bankMenu.addItem (15201, scUtf8 ("Agregar archivos al banco..."));
        bankMenu.addItem (15202, scUtf8 ("Agregar carpeta al banco..."));
        bankMenu.addItem (15203, scUtf8 ("Recomendar para mi mezcla..."));
        bankMenu.addItem (15204, scUtf8 ("Ver banco (analisis)"));
        juce::PopupMenu removeMenu;
        if (refBank.empty())
        {
            removeMenu.addItem (0, scUtf8 ("(banco vacio)"), false);
        }
        else
        {
            for (int i = 0; i < int (refBank.size()); ++i)
                // v0.84 (auditoria): base 20000 (antes 15400: con mas de
                // 601 entradas los IDs pisaban 16001-16006 de LUFS-update
                // y el click hacia otra cosa). 20000+ no lo usa nadie mas
                // en este menu.
                removeMenu.addItem (20000 + i, refBank[size_t (i)].name.substring (0, 48));
        }
        bankMenu.addSubMenu (scUtf8 ("Quitar del banco"), removeMenu);
        bankMenu.addSeparator();
        bankMenu.addItem (15206, scUtf8 ("Vaciar el banco"), ! refBank.empty());
        bankMenu.addItem (15207, scUtf8 ("Corregir Key/BPM a mano..."), ! refBank.empty()); // v0.82 metadatos
        menu.addSubMenu (scUtf8 ("Banco de referencias"), bankMenu);
    }
    menu.addItem (15017, scUtf8 ("Capturar snapshot de curvas"));
    menu.addItem (15018, scUtf8 ("Mostrar snapshot"), true, snapEnabled);
    menu.addItem (15019, scUtf8 ("Copiar curva EQ sugerida"));
    menu.addItem (15020, scUtf8 ("Canal Mid (L+R)/2"), true, channel.getSelectedId() == 1);
    menu.addItem (15029, scUtf8 ("Canal Side mono (L-R)/2 estilo Metric AB"), true, channel.getSelectedId() == 6); // v0.84
    menu.addItem (15024, scUtf8 ("Canal Stereo (potencia L/R)"), true, channel.getSelectedId() == 4); // v0.82
    menu.addItem (15025, scUtf8 ("Panel de filtros de escucha…"), true, false); // v0.83
    menu.addItem (15026, scUtf8 ("Restablecer layout de módulos"), true, false); // v0.84
    menu.addItem (15027, scUtf8 ("Layout libre 2D"), true, modFreeLayout); // v0.84
    menu.addItem (15028, scUtf8 ("Elegir layout…"), true, false); // v0.84
    menu.addItem (15012, scUtf8 ("Informe QC (HTML)..."));
    menu.addItem (15013, scUtf8 ("Informe QC (PDF)..."));

    menu.addSeparator();
    menu.addItem (13001, scUtf8 ("Estado de medición"));
    menu.addItem (15009, scUtf8 ("Diagnostico de mezcla"));
    menu.addItem (15006, scUtf8 ("Tabla de fingerprints"));
    menu.addItem (15002, scUtf8 ("Exportar PNG"));
    menu.addItem (15003, scUtf8 ("Exportar CSV"));

    menu.addSeparator();
    menu.addItem (15001, scUtf8 ("Acerca de"));
    menu.addItem (9001, scUtf8 ("Versión ") + juce::String (kReleaseVersion), false);

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    settingsMenuHelpActive = true;
    menuHelpHoverTitle.clear();
    menuHelpHoverSinceMs = 0;
    hideMenuHelpTip();
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&settings),
                        [safe] (int choice)
    {
        if (!safe) return;

        safe->settingsMenuHelpActive = false;
        safe->hideMenuHelpTip();

        if (choice <= 0) return;

        if (choice >= 18001 && choice <= 18080)
        {
            safe->handleBandMenu (choice);
            return;
        }

        if (choice == 14001)
        {
            safe->setBandViewEnabled (! safe->bandViewEnabled);
            return;
        }

        if (choice == 15004)
        {
            safe->setDeltaCurveEnabled (! safe->deltaCurveEnabled);
            return;
        }
        if (choice == 15005)
        {
            safe->setReferenceAverageEnabled (! safe->referenceAverageEnabled);
            return;
        }
        if (choice == 15006)
        {
            safe->showFingerprintTable();
            return;
        }
        if (choice >= 17001 && choice <= 17003)
        {
            safe->setMeterStyle (choice - 17001);
            return;
        }
        if (choice >= 16501 && choice <= 16506)
        {
            safe->setAccentColor (choice - 16501);
            return;
        }

        if (choice >= 16001 && choice <= 16006)
        {
            safe->setLoudnessUpdate (choice - 16001);
            return;
        }

        if (choice == 15008)
        {
            safe->setScopeEnabled (! safe->scopeEnabled);
            return;
        }
        if (choice == 15009)
        {
            safe->showMixDiagnosis();
            return;
        }
        if (choice == 15010)
        {
            safe->showReferenceCoach();
            return;
        }
        if (choice == 15011)
        {
            safe->setTonalEnabled (! safe->tonalEnabled);
            return;
        }
        if (choice == 15022) // v0.81
        {
            safe->setTonalOnly (! safe->tonalOnly);
            return;
        }
        if (choice == 15012)
        {
            safe->exportQcHtml();
            return;
        }
        if (choice == 15013)
        {
            safe->exportQcPdf();
            return;
        }
        if (choice == 15014)
        {
            safe->startAbxTrial();
            return;
        }
        if (choice == 15015)
        {
            safe->processor.resetLoudnessMeasurement();
            safe->status.setText (scUtf8 ("Medición LUFS reiniciada"), juce::dontSendNotification);
            return;
        }
        if (choice == 15016)
        {
            safe->setEqSuggestEnabled (! safe->eqSuggestEnabled);
            return;
        }
        if (choice >= 15101 && choice <= 15106) // v0.81
        {
            safe->setEqAvgIdx (choice - 15101);
            return;
        }
        if (choice >= 15111 && choice <= 15114) // v0.81
        {
            safe->setEqDeadIdx (choice - 15111);
            return;
        }
        if (choice == 15023) // v0.81
        {
            safe->setEqWideZone (! safe->eqWideZone);
            return;
        }
        if (choice == 15208) // v0.84
        {
            safe->showReferenceLibrary();
            return;
        }
        if (choice == 15201) // v0.82
        {
            safe->chooseBankFiles();
            return;
        }
        if (choice == 15202) // v0.82
        {
            safe->chooseBankFolder();
            return;
        }
        if (choice == 15203) // v0.82
        {
            safe->showBankRecommendations();
            return;
        }
        if (choice == 15204) // v0.82
        {
            safe->showRefBankTable();
            return;
        }
        if (choice == 15206) // v0.82
        {
            safe->clearRefBank();
            return;
        }
        if (choice == 15207) // v0.82 metadatos: correccion manual de una entrada
        {
            auto* dialog = new juce::AlertWindow (scUtf8 ("Banco de referencias"),
                                                  scUtf8 ("Numero de entrada a corregir (segun 'Ver banco'):"),
                                                  juce::AlertWindow::QuestionIcon);
            dialog->addTextEditor ("idx", juce::String(), "Nro.");
            dialog->addButton (scUtf8 ("Continuar"), 1, juce::KeyPress (juce::KeyPress::returnKey));
            dialog->addButton (scUtf8 ("Cancelar"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
            dialog->enterModalState (true,
                juce::ModalCallbackFunction::create ([dialog, safe] (int result)
                {
                    juce::String txt;
                    if (result == 1)
                        txt = dialog->getTextEditorContents ("idx");
                    delete dialog;
                    if (! safe || result != 1)
                        return;
                    const int n = txt.getIntValue();
                    if (n >= 1 && n <= int (safe->refBank.size()))
                        safe->editBankEntry (n - 1);
                    else
                        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                                scUtf8 ("Banco de referencias"),
                                                                scUtf8 ("Numero fuera de rango."));
                }));
            return;
        }
        if (choice >= 20000) // v0.82: quitar del banco (base v0.84, ver arriba)
        {
            const int idx = choice - 20000;
            if (idx >= 0 && idx < int (safe->refBank.size()))
            {
                const auto removedName = safe->refBank[size_t (idx)].name;
                safe->refBank.erase (safe->refBank.begin() + idx);
                safe->saveRefBank();
                safe->status.setText (scUtf8 ("Banco: quitada: ") + removedName,
                                      juce::dontSendNotification);
                safe->repaint();
            }
            return;
        }
        if (choice == 15017)
        {
            safe->captureSnapshot();
            return;
        }
        if (choice == 15018)
        {
            safe->setSnapEnabled (! safe->snapEnabled);
            return;
        }
        if (choice == 15019)
        {
            safe->copyEqSuggestToClipboard();
            return;
        }
        if (choice == 15020)
        {
            safe->channel.setSelectedId (1, juce::sendNotificationSync);
            return;
        }
        if (choice == 15029) // v0.84: Side mono plegado (estilo Metric AB)
        {
            safe->channel.setSelectedId (6, juce::sendNotificationSync);
            return;
        }
        if (choice == 15025) // v0.83
        {
            safe->showMonitorFilterBox();
            return;
        }
        if (choice == 15026) // v0.84: reset a la pila clasica + desbloqueo total
        {
            safe->resetModuleLayout();
            return;
        }
        if (choice == 15027) // v0.84: alterna libre 2D / pila clasica
        {
            safe->modFreeLayout = ! safe->modFreeLayout;
            safe->saveModSettings();
            safe->resized();
            return;
        }
        if (choice == 15028) // v0.84: deselecciona todo y muestra el selector
        {
            safe->showLayoutChooser();
            return;
        }
        if (choice == 15024) // v0.82
        {
            safe->channel.setSelectedId (4, juce::sendNotificationSync);
            return;
        }

        if (choice == 15001)
        {
            safe->showAboutBox();
            return;
        }
        if (choice == 15002)
        {
            safe->exportGraphPng();
            return;
        }
        if (choice == 15003)
        {
            safe->exportGraphCsv();
            return;
        }

        int group = choice / 1000, id = choice % 1000;

        if (group == 13)
        {
            safe->showStatusDump();
            return;
        }

        juce::ComboBox* box = nullptr;
        switch (group)
        {
            case 1: box = &safe->detail; break;
            case 2: box = &safe->channel; break;
            case 3: box = &safe->zoom; break;
            case 4: box = &safe->top; break;
            case 5: box = &safe->range; break;
            case 6: box = &safe->tilt; break;
            case 7: box = &safe->rate; break;
            case 8: box = &safe->hold; break;
            case 9: box = &safe->axis; break;
            case 10: box = &safe->bands; break;
            case 11: box = &safe->presetAdapt; break;
            case 12: box = &safe->graphHeight; break;
            case 14: box = &safe->anchor; break;
            default: break;
        }

        if (box) box->setSelectedId (id, juce::sendNotificationSync);
        if (group == 12) safe->resized();
        if (group == 5 && id == 5) safe->top.setSelectedId (3, juce::sendNotificationSync);
        safe->repaint();
    });
}

//==============================================================================
void SpectrumEditor::updateVisibility()
{
    const bool showGraphPanel = graphMenuExpanded && modVisible[3]; // v0.80: sub-menu junto a su modulo (v0.84: graphView siempre true)

    for (auto* c : {&analyzerProfile, &refs, &zoom})
        c->setVisible (false); // v0.84: perfil/zoom en Ajustes; refs reemplazado por la barra de ranuras

    mode.setVisible (showGraphPanel);

    for (auto* c : {&top, &range, &rate, &tilt, &axis, &detail, &graphHeight, &anchor})
        c->setVisible (false);

    // v0.39: el menu del grafo lleva escucha (canal) y ganancias.
    channel.setVisible (false); // v0.84: el combo ya no vive en la seccion CANAL (quedan los botones rapidos); en graphView quedaba visible flotando con bounds de la vista normal
    // v0.78: mono de audio + HP/LP + tonal (acceso rapido en ambas vistas).
    hpFilterBtn.setVisible (showGraphPanel); // v0.81
    lpFilterBtn.setVisible (showGraphPanel); // v0.81
    bpFilterBtn.setVisible (showGraphPanel);   // v0.84 fix: solo sección FILTROS del panel expandido (en vista normal no tiene bounds y quedaba flotando)
    filterBoxBtn.setVisible (showGraphPanel);  // v0.84 fix: idem BP
    for (auto& b : listenPresetBtns) b.setVisible (showGraphPanel); // v0.84: secciones directas
    tonalButton.setVisible (showGraphPanel);
    tonalOnlyButton.setVisible (showGraphPanel); // v0.81
    eqButton.setVisible (showGraphPanel);       // v0.79
    snapButton.setVisible (showGraphPanel);     // v0.79
    midQuickButton.setVisible (showGraphPanel);  // v0.79 (vista normal: botones M/S existentes)
    sideQuickButton.setVisible (showGraphPanel); // v0.79
    stereoQuickButton.setVisible (showGraphPanel); // v0.82
    leftQuickButton.setVisible (showGraphPanel); // v0.84: segmento L
    rightQuickButton.setVisible (showGraphPanel); // v0.84: segmento R
    channelMonoIconBtn.setVisible (showGraphPanel); // v0.84: icono Mono
    channelStereoIconBtn.setVisible (showGraphPanel); // v0.84: icono Stereo
    channelStripBackground.setVisible (showGraphPanel); // v0.84: fondo continuo de la tira
    for (auto* s : { &menuGainA, &menuGainB, &menuGainTrack })
        s->setVisible (showGraphPanel);

    for (juce::Component* c : { (juce::Component*) &load, (juce::Component*) &refEditor, (juce::Component*) &reset, (juce::Component*) &stereoButton, (juce::Component*) &monoButton, (juce::Component*) &sideButton })
        c->setVisible (false); // v0.84: cargar/abrir panel por la barra de ranuras; reset en Ajustes

    status.setVisible (false); // v0.84: sin leyenda de estado visible
    displayGain.setVisible (false); // v0.84: sin fader de ganancia visible
    presetAdapt.setVisible (false); // v0.84: solo menú de Ajustes // v0.39: fuera del menu del grafo

    // In graph view the bar/smoothing and reference controls live in a small
    // collapsible panel opened with the arrow at the bottom. The same panel
    // carries the plot style, detection mode and peak-hold quick controls.
    bands.setVisible (showGraphPanel);
    smoothing.setVisible (showGraphPanel);
    plotStyle.setVisible (showGraphPanel);
    hold.setVisible (false); // v0.50: estado interno oculto; manda el boton Hold con rueda
    peakHoldButton.setVisible (showGraphPanel);
    referenceSlots.setVisible (showGraphPanel);
    graphMenuToggle.setVisible (modVisible[3]); // v0.80
    graphOnly.setVisible (false); // v0.84: sin botón de salir de pantalla completa
    updateGraphMenuToggle();
}

void SpectrumEditor::updateGraphMenuToggle()
{
    graphMenuToggle.setButtonText (graphMenuExpanded
                                       ? juce::String::fromUTF8 ("\xE2\x96\xBC")
                                       : juce::String::fromUTF8 ("\xE2\x96\xB2"));
    graphMenuToggle.setTooltip (graphMenuExpanded
                                    ? scUtf8 ("Ocultar barras, suavizado y referencias")
                                    : scUtf8 ("Mostrar barras, suavizado y referencias"));
    graphMenuToggle.setToggleState (graphMenuExpanded, juce::dontSendNotification);
}

void SpectrumEditor::updatePeakHoldButton()
{
    // v0.50: el boton muestra el tiempo vigente ("Hold 2 s") o "Hold OFF" en
    // gris. La rueda del mouse cicla Apagado/1s/2s/3s/10s/Infinito; el clic
    // alterna encendido/apagado (recupera el ultimo tiempo).
    const bool on = hold.getSelectedId() != 1;
    peakHoldButton.setToggleState (on, juce::dontSendNotification);
    peakHoldButton.setButtonText (on ? juce::String ("Hold ") + hold.getText()
                                    : juce::String ("Hold OFF"));
    peakHoldButton.setTooltip (on
        ? scUtf8 ("Peak hold activo: rueda del mouse para cambiar el tiempo; clic para apagarlo")
        : scUtf8 ("Peak hold apagado: rueda del mouse para encenderlo con otro tiempo; clic para recuperar el ultimo"));
}

void SpectrumEditor::setGraphView (bool)
{
    // v0.84: la pantalla completa es la ÚNICA vista del analyzer; el
    // argumento se ignora (sesiones/presets viejos con graphView=false
    // también quedan en gráfico).
    graphView = true;
    updateVisibility();
    resized();
    repaint();
}

//==============================================================================
void SpectrumEditor::setGraphLinkEnabled (bool shouldLink)
{
    graphLinkEnabled = shouldLink;
    overlayButton.setToggleState (graphLinkEnabled, juce::dontSendNotification);
    processor.setUiSetting ("graphLinkEnabled", graphLinkEnabled);
    // Legacy keys kept in sync for older sessions and older builds.
    processor.setUiSetting ("overlayEnabled", graphLinkEnabled);
    refreshGraphVisibility();
}

void SpectrumEditor::refreshGraphVisibility()
{
    const bool referenceSelected = processor.audition.load();
    mixGraphEnabled = graphLinkEnabled || ! referenceSelected;
    referenceGraphEnabled = graphLinkEnabled || referenceSelected;

    if (! referenceGraphEnabled)
        rtaReference.reset();

    processor.setUiSetting ("mixGraphEnabled", mixGraphEnabled);
    processor.setUiSetting ("referenceGraphEnabled", referenceGraphEnabled);
    repaint();
}

void SpectrumEditor::setScopeEnabled (bool shouldShow)
{
    scopeEnabled = shouldShow;
    processor.setUiSetting ("scopeEnabled", scopeEnabled);
    processor.setScopeCaptureOn (scopeEnabled && isVisible() && ! (getPeer() != nullptr && getPeer()->isMinimised())); // tier B
    status.setText (scopeEnabled ? "Osciloscopio activado (mezcla / ref)"
                                 : "Osciloscopio desactivado",
                    juce::dontSendNotification);
    if (scopeEnabled)
        copyScopeView();
    repaint();
}

void SpectrumEditor::setBandViewEnabled (bool shouldShow)
{
    bandViewEnabled = shouldShow;
    processor.setUiSetting ("bandViewEnabled", bandViewEnabled);
    resized();  // re-positions the brush around the band-view panel
    status.setText (bandViewEnabled
                        ? (processor.hasLoadedReference()
                               ? "Vista por bandas: mezcla / referencia / delta"
                               : "Vista por bandas activada; carga una referencia para ver B y el delta")
                        : "Vista por bandas desactivada",
                    juce::dontSendNotification);
    repaint();
}

void SpectrumEditor::setDeltaCurveEnabled (bool shouldShow)
{
    deltaCurveEnabled = shouldShow;
    processor.setUiSetting ("deltaCurveEnabled", deltaCurveEnabled);
    status.setText (deltaCurveEnabled ? "Curva Delta (A-B) activada"
                                      : "Curva Delta (A-B) desactivada",
                    juce::dontSendNotification);
    settingsPanel.refreshCustom();
    deltaButton.setToggleState (deltaCurveEnabled, juce::dontSendNotification);
    resized();   // the delta lane appears/disappears with the curve
    repaint();
}

void SpectrumEditor::setReferenceAverageEnabled (bool shouldShow)
{
    referenceAverageEnabled = shouldShow;
    processor.setUiSetting ("referenceAverageEnabled", referenceAverageEnabled);
    avgRefRevision = -1;  // force a fresh average on the next analysis tick
    refRangeRevision = -1; // P1: idem banda min-max
    status.setText (referenceAverageEnabled
                        ? (processor.referenceCount() > 1
                               ? "Promedio de slots: curva B = media de las referencias cargadas"
                               : "Promedio de slots: carga al menos dos referencias")
                        : "Promedio de slots desactivado",
                    juce::dontSendNotification);
    settingsPanel.refreshCustom();
    repaint();
}

// v0.83: helpers de filtros de monitor. kind: 0=HP, 1=LP, 2=BP (centro).
static float monFilterFreqClamp (int kind, float freq)
{
    if (kind == 0)
        return juce::jlimit (10.0f, 10000.0f, freq); // v0.84: High usa HP 4 kHz
    if (kind == 1)
        return juce::jlimit (30.0f, 22050.0f, freq); // v0.84: Sub 60 Hz / High 22050
    return juce::jlimit (20.0f, 18000.0f, freq);
}

static const char* monFreqParamId (int kind)
{
    return kind == 0 ? ParamIDs::monitorHpFreq
                     : (kind == 1 ? ParamIDs::monitorLpFreq : ParamIDs::monitorBpFreq);
}

// Fija la frecuencia de un filtro de monitor; con link activo, HP y LP se
// mueven conservando la proporcion entre ambos (como el link de la imagen 2).
static void monSetFreqByKind (SpectrumProcessor& proc, int kind, float freq, bool link)
{
    freq = monFilterFreqClamp (kind, freq);
    auto setP = [&proc] (const char* id, float v)
    {
        proc.getApvts().getParameterAsValue (id) = v;
    };

    if (link && (kind == 0 || kind == 1))
    {
        const float oldHp = proc.uiFloat (ParamIDs::monitorHpFreq);
        const float oldLp = proc.uiFloat (ParamIDs::monitorLpFreq);
        setP (monFreqParamId (kind), freq);
        if (kind == 0 && oldHp > 0.0f)
            setP (ParamIDs::monitorLpFreq, monFilterFreqClamp (1, oldLp * freq / oldHp));
        else if (kind == 1 && oldLp > 0.0f)
            setP (ParamIDs::monitorHpFreq, monFilterFreqClamp (0, oldHp * freq / oldLp));
    }
    else
    {
        setP (monFreqParamId (kind), freq);
    }
}

// v0.81: respuesta en dB de un biquad HP/LP generico con Q ajustable.
// v0.82: BUG corregido — antes diseniaba el filtro en `freq` y lo evaluaba en
// la misma `freq` (w = w0), asi que la curva dibujada era una recta plana en
// el valor del corte en vez de la forma real del filtro. Ahora el diseno usa
// cutoffFreq y la evaluacion usa analysisFreq, como corresponde.
float SpectrumEditor::monitorFilterResponseDb (bool isHighPass, float cutoffFreq, float displayQ, float analysisFreq) const
{
    const float sr = processor.getSampleRate() > 0.0 ? float (processor.getSampleRate()) : 48000.0f;
    const float q = displayQ * 0.70710678f; // v0.83: Q mostrada 1.0 = Butterworth real (sin pico)
    const float w0 = 2.0f * 3.14159265358979323846f * cutoffFreq / sr;
    const float cosw = std::cos (w0);
    const float alpha = std::sin (w0) / (2.0f * (q < 0.05f ? 0.05f : q));
    float b0, b1, b2;
    if (isHighPass)
    {
        const float a0v = 1.0f / (1.0f + alpha);
        b0 = ((1.0f + cosw) * 0.5f) * a0v;
        b1 = (-(1.0f + cosw)) * a0v;
        b2 = ((1.0f + cosw) * 0.5f) * a0v;
    }
    else
    {
        const float a0v = 1.0f / (1.0f + alpha);
        b0 = ((1.0f - cosw) * 0.5f) * a0v;
        b1 = (1.0f - cosw) * a0v;
        b2 = ((1.0f - cosw) * 0.5f) * a0v;
    }
    const float a1 = (-2.0f * cosw) / (1.0f + alpha);
    const float a2 = (1.0f - alpha) / (1.0f + alpha);
    // Magnitud al cuadrado evaluada en analysisFreq.
    const float w = 2.0f * 3.14159265358979323846f * analysisFreq / sr;
    const float cw = std::cos (w), sw = std::sin (w);
    const float cw2 = std::cos (2.0f * w), sw2 = std::sin (2.0f * w);
    const float nr = b0 + b1 * cw + b2 * cw2;
    const float ni = -(b1 * sw + b2 * sw2);
    const float dr = 1.0f + a1 * cw + a2 * cw2;
    const float di = -(a1 * sw + a2 * sw2);
    const float num = nr * nr + ni * ni;
    const float den = dr * dr + di * di;
    if (num <= 0.0f || den <= 0.0f)
        return -240.0f;
    return 10.0f * std::log10 (num / den);
}

// v0.82: respuesta en dB del band-pass RBJ (skirt constante) usado por la
// audicion por banda; mismo calculo de magnitud, coeficientes de Biquad::bandPass.
float SpectrumEditor::bandPassResponseDb (float fc, float q, float analysisFreq) const
{
    const float sr = processor.getSampleRate() > 0.0 ? float (processor.getSampleRate()) : 48000.0f;
    const float w0 = 2.0f * 3.14159265358979323846f * fc / sr;
    const float cosw = std::cos (w0);
    const float alpha = std::sin (w0) / (2.0f * (q < 0.05f ? 0.05f : q));
    const float a0v = 1.0f / (1.0f + alpha);
    const float b0 = alpha * a0v;
    const float b1 = 0.0f;
    const float b2 = -alpha * a0v;
    const float a1 = (-2.0f * cosw) * a0v;
    const float a2 = (1.0f - alpha) * a0v;
    const float w = 2.0f * 3.14159265358979323846f * analysisFreq / sr;
    const float cw = std::cos (w), sw = std::sin (w);
    const float cw2 = std::cos (2.0f * w), sw2 = std::sin (2.0f * w);
    const float nr = b0 + b1 * cw + b2 * cw2;
    const float ni = -(b1 * sw + b2 * sw2);
    const float dr = 1.0f + a1 * cw + a2 * cw2;
    const float di = -(a1 * sw + a2 * sw2);
    const float num = nr * nr + ni * ni;
    const float den = dr * dr + di * di;
    if (num <= 0.0f || den <= 0.0f)
        return -240.0f;
    return 10.0f * std::log10 (num / den);
}

int SpectrumEditor::monitorSlopeIndex() const // v0.83
{
    return juce::jlimit (0, 7, int (processor.getApvts().getRawParameterValue (ParamIDs::monitorSlope)->load() + 0.5f)); // v0.84: 12..96 dB/oct
}

void SpectrumEditor::filterNodeScreenPos (int kind, float& px, float& py) const // v0.83: kind 0=HP 1=LP 2=BP
{
    // v0.84: manija inferior arrastrable sobre el borde de la region (sin
    // curva dibujada). hitFilterNode usa esta misma posicion para agarrar.
    const float f = kind == 0 ? processor.uiFloat (ParamIDs::monitorHpFreq)
                  : kind == 1 ? processor.uiFloat (ParamIDs::monitorLpFreq)
                              : processor.uiFloat (ParamIDs::monitorBpFreq);
    px = xForHz (f);
    py = float (graph.getBottom()) - 11.0f;
}

bool SpectrumEditor::hitFilterNode (juce::Point<float> pt, int& kind) const // v0.83
{
    if (! graphView || ! modVisible[3] || graph.isEmpty())
        return false;
    float bestDist = 14.0f;
    bool hit = false;
    const bool on[3] = { processor.uiFlag (ParamIDs::monitorHpEnabled),
                         processor.uiFlag (ParamIDs::monitorLpEnabled),
                         processor.uiFlag (ParamIDs::monitorBpEnabled) };
    for (int k = 0; k < 3; ++k)
    {
        if (! on[k])
            continue;
        float nx, ny;
        filterNodeScreenPos (k, nx, ny);
        const float d = juce::Point<float> (nx, ny).getDistanceFrom (pt);
        if (d < bestDist)
        {
            bestDist = d;
            kind = k;
            hit = true;
        }
    }
    return hit;
}

void SpectrumEditor::updateFilterFromDrag (int kind, juce::Point<float> pt) // v0.83
{
    const auto gr = graph.toFloat();
    pt.x = juce::jlimit (gr.getX(), gr.getRight(), pt.x);
    const float freq = hzForX (pt.x); // hzForX espera x absoluta del editor
    // El arrastre mueve SOLO la frecuencia. La Q es fija en 1.0 real y se
    // cambia en Ajustes > Monitor. Con Link, HP/LP se mueven en proporción.
    monSetFreqByKind (processor, kind, freq,
                      bool (processor.getUiSetting ("monitorFilterLink", false)));
    repaint();
}

// v0.84: formato completo de frecuencia para las etiquetas sobre las manijas
// del grafico ("250 Hz", "22.05 kHz"). Los botones HP/BP/LP van sin numeros.
static juce::String monFreqText (float f)
{
    if (f < 1000.0f)
        return juce::String (int (f + 0.5f)) + " Hz";
    auto s = juce::String (f / 1000.0f, 2);
    while (s.endsWithChar ('0')) s = s.dropLastCharacters (1);
    if (s.endsWithChar ('.')) s = s.dropLastCharacters (1);
    return s + " kHz";
}

// v0.84: seccion de escucha activa segun los parametros actuales (-1 si
// ninguna). Tocar la misma seccion la desactiva (equivaente a Restablecer).
static int activeListenPresetIndex (const SpectrumProcessor& proc)
{
    if (proc.uiFlag (ParamIDs::monitorBpEnabled))
        return -1; // las secciones predefinidas nunca usan BP
    const bool hp = proc.uiFlag (ParamIDs::monitorHpEnabled);
    const bool lp = proc.uiFlag (ParamIDs::monitorLpEnabled);
    const float hf = proc.uiFloat (ParamIDs::monitorHpFreq);
    const float lf = proc.uiFloat (ParamIDs::monitorLpFreq);
    auto close = [] (float a, float b) { return std::abs (a - b) <= std::max (1.0f, 0.02f * b); };
    if ( hp &&  lp && close (hf, 10.0f) && close (lf, 60.0f)) return 0;
    if ( hp &&  lp && close (hf, 10.0f) && close (lf, 250.0f)) return 1;
    if ( hp &&  lp && close (hf, 250.0f) && close (lf, 800.0f)) return 2;
    if ( hp &&  lp && close (hf, 800.0f) && close (lf, 4000.0f)) return 3;
    if ( hp &&  lp && close (hf, 4000.0f) && close (lf, 22050.0f)) return 4;
    return -1;
}

void SpectrumEditor::refreshMonitorFilterButtons() // v0.83
{
    // Botones HP/BP/LP con texto plano: la frecuencia ocupada se ve en las
    // etiquetas sobre las manijas del grafico del analyzer (monFreqText).
    hpFilterBtn.setButtonText ("HP");
    bpFilterBtn.setButtonText ("BP");
    lpFilterBtn.setButtonText ("LP");
    hpFilterBtn.setToggleState (processor.uiFlag (ParamIDs::monitorHpEnabled), juce::dontSendNotification);
    bpFilterBtn.setToggleState (processor.uiFlag (ParamIDs::monitorBpEnabled), juce::dontSendNotification);
    lpFilterBtn.setToggleState (processor.uiFlag (ParamIDs::monitorLpEnabled), juce::dontSendNotification);
    {   // v0.84: seccion de escucha activa con texto blanco (toggle state)
        const int active = activeListenPresetIndex (processor);
        for (int i = 0; i < 5; ++i)
            listenPresetBtns[i].setToggleState (i == active, juce::dontSendNotification);
        listenPresetBtns[5].setToggleState (! processor.uiFlag (ParamIDs::monitorHpEnabled)
                                            && ! processor.uiFlag (ParamIDs::monitorLpEnabled)
                                            && ! processor.uiFlag (ParamIDs::monitorBpEnabled),
                                            juce::dontSendNotification);
    }
}

// v0.84: mismas secciones predefinidas que el panel Filtros, desde la caja principal
void SpectrumEditor::applyListenPreset (int idx)
{
    if (idx >= 0 && idx <= 4 && activeListenPresetIndex (processor) == idx)
        idx = 5; // v0.84: tocar la seccion activa la desactiva (Restablecer)
    auto setEn = [this] (const char* id, bool v) { processor.uiSetBool (id, v); };
    auto setF = [this] (int kind, float f) { monSetFreqByKind (processor, kind, f, false); };
    switch (idx)
    {
        case 0: // Sub: 10-60 Hz
            setEn (ParamIDs::monitorHpEnabled, true);
            setEn (ParamIDs::monitorLpEnabled, true);
            setEn (ParamIDs::monitorBpEnabled, false);
            setF (0, 10.0f);
            setF (1, 60.0f);
            break;
        case 1: // Bass: 10-250 Hz
            setEn (ParamIDs::monitorHpEnabled, true);
            setEn (ParamIDs::monitorLpEnabled, true);
            setEn (ParamIDs::monitorBpEnabled, false);
            setF (0, 10.0f);
            setF (1, 250.0f);
            break;
        case 2: // Low Mid: 250-800 Hz
            setEn (ParamIDs::monitorHpEnabled, true);
            setEn (ParamIDs::monitorLpEnabled, true);
            setEn (ParamIDs::monitorBpEnabled, false);
            setF (0, 250.0f);
            setF (1, 800.0f);
            break;
        case 3: // Mid: 800 Hz-4 kHz
            setEn (ParamIDs::monitorHpEnabled, true);
            setEn (ParamIDs::monitorLpEnabled, true);
            setEn (ParamIDs::monitorBpEnabled, false);
            setF (0, 800.0f);
            setF (1, 4000.0f);
            break;
        case 4: // High: 4 kHz-22050 Hz
            setEn (ParamIDs::monitorHpEnabled, true);
            setEn (ParamIDs::monitorLpEnabled, true);
            setEn (ParamIDs::monitorBpEnabled, false);
            setF (0, 4000.0f);
            setF (1, 22050.0f);
            break;
        default: // Restablecer: todo apagado
            setEn (ParamIDs::monitorHpEnabled, false);
            setEn (ParamIDs::monitorLpEnabled, false);
            setEn (ParamIDs::monitorBpEnabled, false);
            break;
    }
    refreshMonitorFilterButtons();
    repaint();
}

// v0.83: panel de filtros de escucha estilo imagen de referencia: frecuencias
// escritas HP/BP/LP, link HP-LP, pendiente 12/24 dB y secciones predefinidas.
class MonitorFilterBox final : public juce::Component
{
public:
    MonitorFilterBox (SpectrumProcessor& p, std::function<void()> onChangedCb)
        : proc (p), onChanged (std::move (onChangedCb))
    {
        kindToggles[0] = &hpT;
        kindToggles[1] = &lpT;
        kindToggles[2] = &bpT;
        kindEditors[0] = &hpE;
        kindEditors[1] = &lpE;
        kindEditors[2] = &bpE;

        title.setText (scUtf8 ("Filtros de escucha"), juce::dontSendNotification);
        title.setColour (juce::Label::textColourId, juce::Colour (0xffececec));
        title.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
        addAndMakeVisible (title);

        closeBtn.setButtonText (scUtf8 ("Cerrar"));
        closeBtn.onClick = [this] { exitModalState (0); };
        addAndMakeVisible (closeBtn);

        slopeLabel.setText (scUtf8 ("Pendiente"), juce::dontSendNotification);
        slopeLabel.setColour (juce::Label::textColourId, juce::Colour (0xffa8a8a8));
        addAndMakeVisible (slopeLabel);
        slopeBox.addItemList ({ "12 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct", "60 dB/oct", "72 dB/oct", "84 dB/oct", "96 dB/oct" }, 1); // v0.84
        slopeBox.setSelectedId (slopeIndexNow() + 1, juce::dontSendNotification);
        slopeBox.onChange = [this]
        {
            proc.getApvts().getParameterAsValue (ParamIDs::monitorSlope) = float (slopeBox.getSelectedId() - 1);
            changed();
        };
        addAndMakeVisible (slopeBox);

        phaseLabel.setText (scUtf8 ("Fase"), juce::dontSendNotification);
        phaseLabel.setColour (juce::Label::textColourId, juce::Colour (0xffa8a8a8));
        addAndMakeVisible (phaseLabel);
        phaseBox.addItemList ({ "Minimum phase", "Linear phase" }, 1);
        phaseBox.setSelectedId (phaseIndexNow() + 1, juce::dontSendNotification);
        phaseBox.onChange = [this]
        {
            proc.getApvts().getParameterAsValue (ParamIDs::monitorPhase) = float (phaseBox.getSelectedId() - 1);
            changed();
        };
        addAndMakeVisible (phaseBox);

        linkBtn.setClickingTogglesState (true);
        linkBtn.setButtonText (scUtf8 ("Link HP-LP"));
        linkBtn.setToggleState (linkOn(), juce::dontSendNotification);
        linkBtn.onClick = [this] { proc.setUiSetting ("monitorFilterLink", linkBtn.getToggleState()); };
        addAndMakeVisible (linkBtn);
        linkHint.setText (scUtf8 ("Con link, mover HP o LP arrastra el otro conservando la proporción."), juce::dontSendNotification);
        linkHint.setColour (juce::Label::textColourId, juce::Colour (0xff9a9a9a));
        linkHint.setFont (juce::Font (juce::FontOptions (11.0f)));
        addAndMakeVisible (linkHint);

        setupToggle (hpT, "HP", ParamIDs::monitorHpEnabled, 0, juce::Colour (0xffffb84d));
        setupToggle (lpT, "LP", ParamIDs::monitorLpEnabled, 1, juce::Colour (0xff4dd2ff));
        setupToggle (bpT, "BP", ParamIDs::monitorBpEnabled, 2, juce::Colour (0xff63d68a));
        setupEditor (hpE, 0, juce::Colour (0xffffb84d));
        setupEditor (lpE, 1, juce::Colour (0xff4dd2ff));
        setupEditor (bpE, 2, juce::Colour (0xff63d68a));

        rangeHints[0].setText ("10 Hz - 10 kHz", juce::dontSendNotification);
        rangeHints[1].setText ("30 Hz - 22050 Hz", juce::dontSendNotification);
        rangeHints[2].setText ("20 Hz - 18 kHz (centro)", juce::dontSendNotification);
        for (auto& h : rangeHints)
        {
            h.setColour (juce::Label::textColourId, juce::Colour (0xff9a9a9a));
            h.setFont (juce::Font (juce::FontOptions (11.0f)));
            addAndMakeVisible (h);
        }

        presetLabel.setText (scUtf8 ("Secciones de escucha"), juce::dontSendNotification);
        presetLabel.setColour (juce::Label::textColourId, juce::Colour (0xffa8a8a8));
        addAndMakeVisible (presetLabel);
        const juce::String names[6] = { "Sub", "Bass", scUtf8 ("Low Mid"), "Mid", "High", scUtf8 ("Restablecer") };
        for (int i = 0; i < 6; ++i)
        {
            presetBtns[i].setButtonText (names[i]);
            presetBtns[i].onClick = [this, i] { applyPreset (i); };
            addAndMakeVisible (presetBtns[i]);
        }

        hint.setText (scUtf8 ("La Q es fija en 1.0 real (sin pico en el corte) y se ajusta en Ajustes > Monitor."), juce::dontSendNotification);
        hint.setColour (juce::Label::textColourId, juce::Colour (0xff9a9a9a));
        hint.setFont (juce::Font (juce::FontOptions (11.0f)));
        addAndMakeVisible (hint);

        refreshAll();
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (juce::Colour (0xff1a1a1a));
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 8.0f);
        g.setColour (juce::Colour (0xff3d3d3d));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 8.0f, 1.0f);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 12);
        auto top = r.removeFromTop (26);
        title.setBounds (top.withWidth (top.getWidth() - 90));
        closeBtn.setBounds (top.removeFromRight (80));
        r.removeFromTop (10);
        auto slopeRow = r.removeFromTop (28);
        slopeLabel.setBounds (slopeRow.removeFromLeft (110));
        slopeBox.setBounds (slopeRow.removeFromLeft (170));
        r.removeFromTop (8);
        auto phaseRow = r.removeFromTop (28); // v0.84
        phaseLabel.setBounds (phaseRow.removeFromLeft (110));
        phaseBox.setBounds (phaseRow.removeFromLeft (170));
        r.removeFromTop (8);
        auto linkRow = r.removeFromTop (28);
        linkBtn.setBounds (linkRow.removeFromLeft (150));
        linkHint.setBounds (linkRow.reduced (8, 0));
        r.removeFromTop (12);
        for (int k = 0; k < 3; ++k)
        {
            auto row = r.removeFromTop (30);
            kindToggles[k]->setBounds (row.removeFromLeft (64));
            row.removeFromLeft (6);
            kindEditors[k]->setBounds (row.removeFromLeft (150));
            row.removeFromLeft (6);
            rangeHints[k].setBounds (row);
            r.removeFromTop (6);
        }
        r.removeFromTop (6);
        presetLabel.setBounds (r.removeFromTop (20));
        r.removeFromTop (4);
        for (int rowI = 0; rowI < 2; ++rowI)
        {
            auto prow = r.removeFromTop (30);
            const int bw = (prow.getWidth() - 12) / 3;
            for (int colI = 0; colI < 3; ++colI)
            {
                auto cell = prow.removeFromLeft (bw);
                if (colI > 0)
                    cell.setX (cell.getX() + 3);
                if (colI < 2)
                    cell.setRight (cell.getRight() - 3);
                presetBtns[rowI * 3 + colI].setBounds (cell);
            }
            r.removeFromTop (6);
        }
        hint.setBounds (r.removeFromTop (20));
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            exitModalState (0);
            return true;
        }
        return juce::Component::keyPressed (key);
    }

private:
    bool linkOn() const { return bool (proc.getUiSetting ("monitorFilterLink", false)); }

    int slopeIndexNow() const
    {
        return juce::jlimit (0, 7, int (proc.getApvts().getRawParameterValue (ParamIDs::monitorSlope)->load() + 0.5f)); // v0.84
    }

    int phaseIndexNow() const // v0.84
    {
        return juce::jlimit (0, 1, int (proc.getApvts().getRawParameterValue (ParamIDs::monitorPhase)->load() + 0.5f));
    }

    void changed()
    {
        if (onChanged)
            onChanged();
    }

    void setupToggle (juce::TextButton& btn, const char* text, const char* paramId, int kind, juce::Colour colour)
    {
        btn.setButtonText (text);
        btn.setClickingTogglesState (true);
        btn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff232323));
        btn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3d3d3d));
        btn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffa8a8a8));
        btn.setColour (juce::TextButton::textColourOnId, colour);
        btn.setTooltip (scUtf8 ("Activa/desactiva este filtro de escucha. El nodo del grafico se arrastra en horizontal para la frecuencia."));
        btn.onClick = [this, paramId, kind]
        {
            proc.uiSetBool (paramId, kindToggles[kind]->getToggleState());
            changed();
        };
        addAndMakeVisible (btn);
    }

    void setupEditor (juce::TextEditor& ed, int kind, juce::Colour colour)
    {
        ed.setFont (juce::Font (juce::FontOptions (14.0f)));
        ed.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff232323));
        ed.setColour (juce::TextEditor::textColourId, juce::Colour (0xffececec));
        ed.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff3d3d3d));
        ed.setColour (juce::TextEditor::focusedOutlineColourId, colour);
        ed.onFocusLost = [this, kind] { commitEditor (kind); };
        ed.onReturnKey = [this, kind] { commitEditor (kind); };
        addAndMakeVisible (ed);
    }

    static juce::String freqDisplay (float v)
    {
        return v >= 1000.0f ? juce::String (v / 1000.0, 2) + "k"
                            : juce::String (int (v + 0.5f));
    }

    static float parseFreqText (const juce::String& raw)
    {
        auto t = raw.trim().replace (" ", "");
        if (t.endsWithIgnoreCase ("khz"))
            return float (t.dropLastCharacters (3).getDoubleValue() * 1000.0);
        if (t.endsWithIgnoreCase ("k"))
            return float (t.dropLastCharacters (1).getDoubleValue() * 1000.0);
        if (t.endsWithIgnoreCase ("hz"))
            t = t.dropLastCharacters (2);
        return float (t.getDoubleValue());
    }

    void commitEditor (int kind)
    {
        const float v = parseFreqText (kindEditors[kind]->getText());
        if (v > 0.0f)
            monSetFreqByKind (proc, kind, v, linkBtn.getToggleState());
        refreshEditors();
        changed();
    }

    void refreshEditors()
    {
        const float freqs[3] = { proc.uiFloat (ParamIDs::monitorHpFreq),
                                 proc.uiFloat (ParamIDs::monitorLpFreq),
                                 proc.uiFloat (ParamIDs::monitorBpFreq) };
        for (int k = 0; k < 3; ++k)
            kindEditors[k]->setText (freqDisplay (freqs[k]), juce::dontSendNotification);
    }

    void refreshAll()
    {
        const bool on[3] = { proc.uiFlag (ParamIDs::monitorHpEnabled),
                             proc.uiFlag (ParamIDs::monitorLpEnabled),
                             proc.uiFlag (ParamIDs::monitorBpEnabled) };
        for (int k = 0; k < 3; ++k)
            kindToggles[k]->setToggleState (on[k], juce::dontSendNotification);
        linkBtn.setToggleState (linkOn(), juce::dontSendNotification);
        slopeBox.setSelectedId (slopeIndexNow() + 1, juce::dontSendNotification);
        phaseBox.setSelectedId (phaseIndexNow() + 1, juce::dontSendNotification); // v0.84
        {   // v0.84: seccion activa resaltada (misma deteccion que la tira)
            const int active = activeListenPresetIndex (proc);
            for (int i = 0; i < 5; ++i)
                presetBtns[i].setToggleState (i == active, juce::dontSendNotification);
            presetBtns[5].setToggleState (! on[0] && ! on[1] && ! on[2], juce::dontSendNotification);
        }
        refreshEditors();
    }

    void applyPreset (int idx)
    {
        if (idx >= 0 && idx <= 4 && activeListenPresetIndex (proc) == idx)
            idx = 5; // v0.84: tocar la seccion activa la desactiva
        auto setEn = [this] (const char* id, bool v) { proc.uiSetBool (id, v); };
        auto setF = [this] (int kind, float f) { monSetFreqByKind (proc, kind, f, false); };
        switch (idx)
        {
            case 0: // Sub: 10-60 Hz
                setEn (ParamIDs::monitorHpEnabled, true);
                setEn (ParamIDs::monitorLpEnabled, true);
                setEn (ParamIDs::monitorBpEnabled, false);
                setF (0, 10.0f);
                setF (1, 60.0f);
                break;
            case 1: // Bass: 10-250 Hz
                setEn (ParamIDs::monitorHpEnabled, true);
                setEn (ParamIDs::monitorLpEnabled, true);
                setEn (ParamIDs::monitorBpEnabled, false);
                setF (0, 10.0f);
                setF (1, 250.0f);
                break;
            case 2: // Low Mid: 250-800 Hz
                setEn (ParamIDs::monitorHpEnabled, true);
                setEn (ParamIDs::monitorLpEnabled, true);
                setEn (ParamIDs::monitorBpEnabled, false);
                setF (0, 250.0f);
                setF (1, 800.0f);
                break;
            case 3: // Mid: 800 Hz-4 kHz
                setEn (ParamIDs::monitorHpEnabled, true);
                setEn (ParamIDs::monitorLpEnabled, true);
                setEn (ParamIDs::monitorBpEnabled, false);
                setF (0, 800.0f);
                setF (1, 4000.0f);
                break;
            case 4: // High: 4 kHz-22050 Hz
                setEn (ParamIDs::monitorHpEnabled, true);
                setEn (ParamIDs::monitorLpEnabled, true);
                setEn (ParamIDs::monitorBpEnabled, false);
                setF (0, 4000.0f);
                setF (1, 22050.0f);
                break;
            default: // Restablecer: todo apagado
                setEn (ParamIDs::monitorHpEnabled, false);
                setEn (ParamIDs::monitorLpEnabled, false);
                setEn (ParamIDs::monitorBpEnabled, false);
                break;
        }
        refreshAll();
        changed();
    }

    SpectrumProcessor& proc;
    std::function<void()> onChanged;
    juce::Label title, slopeLabel, phaseLabel, linkHint, presetLabel, hint; // v0.84: + phaseLabel
    juce::Label rangeHints[3];
    juce::TextButton hpT{ "HP" }, bpT{ "BP" }, lpT{ "LP" };
    juce::TextButton linkBtn, closeBtn;
    juce::TextEditor hpE, bpE, lpE;
    WheelComboBox slopeBox; // v0.84: rueda por detent
    WheelComboBox phaseBox; // v0.84: rueda por detent
    juce::TextButton presetBtns[6];
    juce::TextButton* kindToggles[3] = {};
    juce::TextEditor* kindEditors[3] = {};
};

void SpectrumEditor::showMonitorFilterBox() // v0.83
{
    auto* box = new MonitorFilterBox (processor, [this]
    {
        refreshMonitorFilterButtons();
        repaint();
    });
    const int w = 470, h = 400; // v0.84: + fila Fase
    box->setBounds (juce::jlimit (4, juce::jmax (4, getWidth() - w - 4), (getWidth() - w) / 2),
                    juce::jlimit (4, juce::jmax (4, getHeight() - h - 4), (getHeight() - h) / 2), w, h);
    addAndMakeVisible (box);

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    box->enterModalState (true,
        juce::ModalCallbackFunction::create ([box, safe] (int)
        {
            delete box;
            if (safe)
            {
                safe->refreshMonitorFilterButtons();
                safe->repaint();
            }
        }));
}

// v0.84: posiciona las secciones del Espectro (cajas + controles) dentro de
// spectrumBarRect. Antes este codigo vivia solo en la rama de pantalla
// completa: en vista normal los controles quedaban en posiciones viejas y
// se montaban sobre la barra inferior.
void SpectrumEditor::layoutSpectrumSectionControls()
{
    if (! (graphMenuExpanded && modVisible[3] && ! spectrumBarRect.isEmpty()))
        return;

            auto panel = spectrumBarRect.toType<int>(); // v0.80: pegado debajo del grafico
            auto arrowRow = panel.removeFromTop (18);
            graphMenuToggle.setBounds (arrowRow.getCentreX() - 11, arrowRow.getY(), 22, 18);

            // v0.81: panel del Espectro reorganizado en secciones simetricas
            // (estilo Metric AB): dos filas de tres cajas con rotulo.
            //   ANALISIS | MAPA | ESCUCHA  /  FILTROS | TONAL | M/S RAPIDO
            const int colGap = 8;
            const float colW = float (panel.getWidth() - 12 - 2 * colGap) / 3.0f;
            auto colX = [&] (int c) { return panel.getX() + 6 + int (float (c) * (colW + float (colGap))); };
            const int secH = 44, secGap = 4;
            auto secRect = [&] (int row, int col)
            {
                juce::Rectangle<int> r;
                r.setX (colX (col));
                r.setWidth (int (colW));
                r.setY (panel.getY() + row * (secH + secGap));
                r.setHeight (secH);
                return r;
            };
            for (int rI = 0; rI < 2; ++rI)
                for (int cI = 0; cI < 3; ++cI)
                    spectrumSectionRects[rI * 3 + cI] = secRect (rI, cI).toFloat();
            // v0.84: la columna derecha es UNA caja alta "FILTROS" (HP/BP/LP/Filtros
            // arriba y Secciones de escucha abajo); CANAL va compacto bajo ANALISIS.
            // La entrada [5] queda vacia y no se dibuja.
            spectrumSectionRects[2].setHeight (2.0f * float (secH + secGap) - float (secGap));
            spectrumSectionRects[5] = {};

            // v0.83 (fix): ajuste responsivo — si el total preferido supera el
            // ancho de la seccion, los items se achican en proporcion (con
            // piso) para que NUNCA se derramen sobre la seccion vecina ni
            // invadan el grafico, a cualquier ancho de ventana.
            auto placeInSection = [] (juce::Rectangle<int> sec,
                                      std::initializer_list<std::pair<juce::Component*, int>> items,
                                      int gap = 6)
            {
                const int n = int (items.size());
                std::vector<std::pair<juce::Component*, int>> list (items);
                const int avail = juce::jmax (48, sec.getWidth() - 8);
                int total = gap * juce::jmax (0, n - 1);
                for (auto& it : list)
                    total += it.second;

                // v0.84 (auditoria): el piso fijo de 40 px derramaba los
                // items fuera de la seccion cuando el modulo Espectro era
                // angosto (p. ej. al lado de la columna VU). Piso adaptativo:
                // nunca mas de lo que entra en el ancho disponible.
                const int floorW = juce::jmax (16, juce::jmin (40, avail / juce::jmax (1, n)));
                if (total > avail && total > 0)
                {
                    const float scale = float (avail) / float (total);
                    int sum = gap * juce::jmax (0, n - 1);
                    for (auto& it : list)
                    {
                        it.second = juce::jmax (floorW, int (float (it.second) * scale));
                        sum += it.second;
                    }
                    while (sum > avail)
                    {
                        int widest = 0;
                        for (int i = 1; i < n; ++i)
                            if (list[size_t (i)].second > list[size_t (widest)].second)
                                widest = i;
                        if (list[size_t (widest)].second <= floorW)
                            break;
                        --list[size_t (widest)].second;
                        --sum;
                    }
                    total = sum;
                }

                int x = sec.getCentreX() - total / 2;
                const int y = sec.getY() + 15;
                for (auto& it : list)
                {
                    it.first->setBounds (x, y, it.second, 26);
                    x += it.second + gap;
                }
            };

            // v0.84: todos los grupos del panel unidos sin huecos (gap 0)
            hpFilterBtn.setSegmentPosition (JoinedButton::first);
            bpFilterBtn.setSegmentPosition (JoinedButton::middle);
            lpFilterBtn.setSegmentPosition (JoinedButton::middle);
            filterBoxBtn.setSegmentPosition (JoinedButton::last);
            tonalButton.setSegmentPosition (JoinedButton::first);
            tonalOnlyButton.setSegmentPosition (JoinedButton::middle);
            eqButton.setSegmentPosition (JoinedButton::middle);
            snapButton.setSegmentPosition (JoinedButton::last);
            peakHoldButton.setSegmentPosition (JoinedButton::standalone);
            placeInSection (secRect (0, 0), { { &plotStyle, 112 }, { &mode, 158 } }, 0);
            placeInSection (secRect (0, 1), { { &bands, 104 }, { &smoothing, 104 }, { &peakHoldButton, 84 } }, 0);
            // v0.84: combos de canal/opacidad eliminados del panel (el canal
            // vive en la barra inferior; opacidad de referencia fija en 100%).
            // Los botones rapidos de canal quedan centrados en la caja CANAL.
            {
                // v0.84: tira CANAL continua estilo captura — ancho de la caja
                // (margen 8 por lado), alto proporcional a la imagen (47-48 px
                // sobre 372) y centrada bajo el rotulo CANAL. Sin huecos.
                auto canalBox = secRect (1, 0); // v0.84: CANAL compacto bajo ANALISIS (alto de una fila, sin forzar caja alta)
                const int stripW = juce::jmax (48, canalBox.getWidth() - 16);
                const int stripH = juce::jlimit (20, 26, juce::roundToInt (float (stripW) * 0.09f)); // v0.84: mas bajo, simetrico con las demas secciones
                const int stripX = canalBox.getCentreX() - stripW / 2;
                const int stripY = canalBox.getY() + 15 + juce::jmax (0, (canalBox.getHeight() - 15 - stripH) / 2);
                channelStripBackground.setBounds (stripX, stripY, stripW, stripH);
                juce::Component* segs[7] = { &channelMonoIconBtn, &midQuickButton, &leftQuickButton,
                                             &sideQuickButton, &rightQuickButton, &stereoQuickButton, &channelStereoIconBtn };
                static const float relW[7] = { 48.0f, 80.0f, 33.0f, 35.0f, 34.0f, 79.0f, 47.0f }; // proporciones medidas de la captura (iconos casi cuadrados)
                int segX = stripX;
                for (int i = 0; i < 7; ++i)
                {
                    const int segW = (i == 6) ? (stripX + stripW - segX)
                                              : juce::roundToInt (float (stripW) * relW[i] / 356.0f);
                    segs[i]->setBounds (segX, stripY, segW, stripH);
                    segX += segW;
                }
            }
            placeInSection (secRect (0, 2), { { &hpFilterBtn, 52 }, { &bpFilterBtn, 52 }, { &lpFilterBtn, 52 }, { &filterBoxBtn, 76 } }, 0); // v0.84: FILTROS en la caja alta derecha
            {   // v0.84: Secciones de escucha a la vista en la caja alta FILTROS (sin abrir el panel)
                auto box = secRect (0, 2);
                box.setHeight (2 * (secH + secGap) - secGap);
                const int bw = juce::jmax (40, (box.getWidth() - 12 - 2 * 6) / 3);
                const int by = box.getY() + secH + secGap;
                for (int i = 0; i < 6; ++i)
                {
                    const int cx = box.getX() + 6 + (i % 3) * (bw + 6);
                    const int cy = by + (i / 3) * 22;
                    listenPresetBtns[i].setBounds (cx, cy, bw, 20);
                }
            }
            placeInSection (secRect (1, 1), { { &tonalButton, 62 }, { &tonalOnlyButton, 88 }, { &eqButton, 84 }, { &snapButton, 72 } }, 0); // v0.81: + Solo tonal; v0.84 unido

}

void SpectrumEditor::drawSpectrumSections (juce::Graphics& g)
{
    static const char* labels[6] = { "ANALISIS", "MAPA", "FILTROS", "CANAL", "TONAL", "" }; // v0.84: CANAL bajo ANALISIS; FILTROS alto a la derecha
    for (int i = 0; i < 6; ++i)
    {
        const auto& r = spectrumSectionRects[i];
        if (r.isEmpty())
            continue;
        g.setColour (juce::Colour (0xff333333));
        g.drawRoundedRectangle (r, 2.0f, 1.0f);
        g.setFont (10.0f);
        g.setColour (juce::Colour (0xff6f6f6f));
        g.drawText (juce::String (labels[i]), r.getX() + 8.0f, r.getY() + 2.0f,
                    r.getWidth() - 16.0f, 11.0f, juce::Justification::centredLeft);
    }
}

void SpectrumEditor::drawMonitorFilterResponses (juce::Graphics& g)
{
    // v0.84: estilo imagen de referencia — nada de curvas dibujadas. La zona
    // de frecuencias que dejan pasar los filtros de escucha (o la audicion
    // por banda) se aclara sobre el grafico, con bordes finos y manijas
    // inferiores arrastrables; afuera de la zona el espectro se atenua un poco.
    if (! graphView || graph.isEmpty())
        return;
    const bool panelOn = modVisible[3];
    const float left = float (graph.getX()), right = float (graph.getRight());
    const float topY = float (graph.getY()), botY = float (graph.getBottom());

    auto drawRegion = [&] (float loHz, float hiHz, juce::Colour edgeColour)
    {
        const float x0 = juce::jlimit (left, right, xForHz (juce::jmax (0.1f, loHz)));
        const float x1 = juce::jlimit (left, right, xForHz (juce::jmax (0.1f, hiHz)));
        if (x1 <= x0 + 1.0f)
            return;
        g.saveState();
        g.reduceClipRegion (graph.toType<int>());
        g.setColour (juce::Colours::white.withAlpha (0.055f));
        g.fillRect (x0, topY, x1 - x0, botY - topY);
        // v0.84: con un filtro activo, el resto de las zonas se atenua un poco
        // para que la banda que pasa se lea como foco; vale para HP/LP/BP,
        // secciones de escucha y la audicion por banda (todas usan drawRegion).
        g.setColour (juce::Colours::black.withAlpha (0.30f));
        if (x0 > left + 0.5f)
            g.fillRect (left, topY, x0 - left, botY - topY);
        if (x1 < right - 0.5f)
            g.fillRect (x1, topY, right - x1, botY - topY);
        g.setColour (edgeColour.withAlpha (0.5f));
        if (x0 > left + 1.0f)
            g.drawVerticalLine (int (x0), topY, botY);
        if (x1 < right - 1.0f)
            g.drawVerticalLine (int (x1), topY, botY);
        g.restoreState();
    };

    auto drawHandle = [&] (int kind)
    {
        float nx, ny;
        filterNodeScreenPos (kind, nx, ny);
        g.setColour (juce::Colour (0xff3d3d3d));
        g.fillEllipse (nx - 6.0f, ny - 6.0f, 12.0f, 12.0f);
        g.setColour (juce::Colour (0xff9c9c9c));
        g.drawEllipse (nx - 6.0f, ny - 6.0f, 12.0f, 12.0f, 1.0f);
        // v0.84: frecuencia ocupada visible sobre la manija, sin abrir menus
        const float f = kind == 0 ? processor.uiFloat (ParamIDs::monitorHpFreq)
                      : kind == 1 ? processor.uiFloat (ParamIDs::monitorLpFreq)
                                  : processor.uiFloat (ParamIDs::monitorBpFreq);
        const juce::String txt = monFreqText (f);
        g.setFont (10.0f);
        const float tw = g.getCurrentFont().getStringWidth (txt);
        const float tx = juce::jlimit (left + 2.0f, right - tw - 2.0f, nx - tw * 0.5f);
        const float ty = ny - 27.0f;
        g.setColour (juce::Colour (0xdd1a1a1a));
        g.fillRoundedRectangle (tx - 3.0f, ty - 1.0f, tw + 6.0f, 13.0f, 3.0f);
        g.setColour (juce::Colour (0xffececec));
        g.drawText (txt, juce::Rectangle<float> (tx, ty, tw, 11.0f), juce::Justification::centredLeft);
    };

    if (panelOn)
    {
        const bool hpOn = processor.uiFlag (ParamIDs::monitorHpEnabled);
        const bool lpOn = processor.uiFlag (ParamIDs::monitorLpEnabled);
        const bool bpOn = processor.uiFlag (ParamIDs::monitorBpEnabled);
        if (hpOn || lpOn || bpOn)
        {
            float lo = hzForX (left), hi = hzForX (right);
            if (hpOn) lo = processor.uiFloat (ParamIDs::monitorHpFreq);
            if (lpOn) hi = processor.uiFloat (ParamIDs::monitorLpFreq);
            if (bpOn)
            {
                // Bordes a -3 dB del BP de monitor (mismo calculo que el audio).
                const float fc = processor.uiFloat (ParamIDs::monitorBpFreq);
                const float q = processor.uiFloat (ParamIDs::monitorBpQ) * 0.70710678f;
                const float secBp = 2.0f * float (monitorSlopeIndex() + 1);
                float blo = 0.0f, bhi = 0.0f;
                for (int i = 0; i <= 200; ++i)
                {
                    const float hz = hzForX (left + float (graph.getWidth()) * float (i) / 200.0f);
                    if (secBp * bandPassResponseDb (fc, q, hz) >= -3.0f)
                    {
                        if (blo == 0.0f) blo = hz;
                        bhi = hz;
                    }
                }
                if (bhi > blo) { lo = juce::jmax (lo, blo); hi = juce::jmin (hi, bhi); }
            }
            drawRegion (lo, hi, juce::Colours::white);
            if (hpOn) drawHandle (0);
            if (lpOn) drawHandle (1);
            if (bpOn) drawHandle (2);
        }
    }

    if (bandAuditionActive() && ! soloFromKeyboard) // v0.84: con 1-9 tampoco se dibuja la region
    {
        drawRegion (processor.bandAuditionLow(), processor.bandAuditionHigh(), juce::Colour (0xffd67aff));
    }
}

void SpectrumEditor::setTonalEnabled (bool shouldShow)
{
    tonalEnabled = shouldShow;
    processor.setUiSetting ("tonalBalance", shouldShow);
    tonalButton.setToggleState (shouldShow, juce::dontSendNotification);
    if (shouldShow)
    {
        tonalMixHist.clear();
        tonalRefHist.clear();
        tonalCentres.clear(); // v0.82
        tonalBandCount = 0; // v0.82
        tonalLastCaptureMs = 0;
        tonalLastPercentileMs = 0;
        tonalValidBands = 0;
    }
    settingsPanel.refreshCustom();
    repaint();
}

void SpectrumEditor::setTonalOnly (bool shouldSolo) // v0.81
{
    tonalOnly = shouldSolo;
    processor.setUiSetting ("tonalOnly", shouldSolo);
    tonalOnlyButton.setToggleState (shouldSolo, juce::dontSendNotification);
    if (shouldSolo && ! tonalEnabled)
        setTonalEnabled (true); // el mapa tonal es el contenido; se enciende solo
    settingsPanel.refreshCustom();
    repaint();
}

void SpectrumEditor::setLoudnessUpdate (int idx)
{
    idx = juce::jlimit (0, 5, idx);
    processor.getApvts().getParameterAsValue (ParamIDs::loudnessUpdateBlocks) = idx;
    static const char* ms[] = { "10 ms", "21 ms", "43 ms", "85 ms", "171 ms", "310 ms" };
    status.setText (scUtf8 ("Actualización LUFS: cada ") + juce::String (ms[idx]),
                    juce::dontSendNotification);
    repaint();
}

void SpectrumEditor::showStatusDump()
{
        auto& p = processor;
        juce::String text = juce::String (kReleaseVersion) + "\nModo: " + mode.getText()
            + "\nFiltro: " + detail.getText() + "\nCanal: " + channel.getText()
            + "\nTilt: " + tilt.getText() + "\nGanancia burbujas: " + juce::String (displayGain.getValue(), 1) + " dB"
            + "\nRefs Reffrey: " + presetAdapt.getText()
            + "\nAltura: " + graphHeight.getText() + "\nFrecuencia de muestreo: " + juce::String (p.getCurrentSampleRate(), 0) + " Hz"
            + "\nSR del archivo: " + (p.hasLoadedReference()
                ? juce::String (p.referenceSampleRate(), 0) + " Hz"
                : juce::String ("sin referencia"))
            + "\nResampleo: " + (p.hasLoadedReference()
                && std::abs (p.referenceSampleRate() - p.getCurrentSampleRate()) > 1.0e-6
                ? "ON" : "OFF")
            + "\nPico de entrada (bloque actual): " + juce::String (juce::Decibels::gainToDecibels (p.inPeak.load(), -100.0f), 1) + " dBFS"
            + "\nA/B: " + (p.audition.load() ? juce::String ("B referencia") : juce::String ("A mezcla"));
        text += scUtf8 ("\n\nDiagnóstico (aproximado):\nCola actual: ") + juce::String (1000.0 * p.analysisQueueSamples() / std::max (1.0, p.getCurrentSampleRate()), 1) + " ms"
            + scUtf8 ("\nMuestras descartadas del análisis desde prepareToPlay: ") + juce::String (static_cast<juce::int64> (p.analysisDroppedSamples()))
            + scUtf8 ("\nÚltimo callback del editor: ") + juce::String (diagnosticLastCallbackMs, 1) + " ms"
            + "\nMayor callback desde abrir editor: " + juce::String (diagnosticMaxCallbackMs, 1) + " ms";
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::InfoIcon, scUtf8 ("Estado de medición"), text);
}

void SpectrumEditor::setDeltaViewMode (int mode)
{
    deltaViewMode = juce::jlimit (0, 2, mode);
    processor.setUiSetting ("deltaViewMode", deltaViewMode);
    const char* message = deltaViewMode == 0 ? "Delta: franja aparte (por defecto)"
                         : deltaViewMode == 1 ? "Delta: solo delta"
                                              : "Delta: barras por zona";
    status.setText (message, juce::dontSendNotification);
    settingsPanel.refreshCustom();
    resized();
    repaint();
}

int SpectrumEditor::deltaSpan() const
{
    return deltaSpanDb;
}

void SpectrumEditor::setDeltaSpan (int spanDb)
{
    if (spanDb != 2 && spanDb != 5 && spanDb != 10 && spanDb != 20)
        spanDb = 5;
    if (deltaSpanDb == spanDb)
        return;
    deltaSpanDb = spanDb;
    processor.setUiSetting ("deltaSpan", deltaSpanDb);
    repaint();
}

void SpectrumEditor::cycleDeltaSpan (int dir)
{
    const int spans[4] = { 2, 5, 10, 20 };
    int idx = 1;   // defecto +/-5
    const int cur = deltaSpan();
    for (int i = 0; i < 4; ++i)
        if (spans[i] == cur) idx = i;
    idx = juce::jlimit (0, 3, idx + (dir >= 0 ? 1 : -1));
    setDeltaSpan (spans[idx]);
}

bool SpectrumEditor::deltaStripActive() const
{
    return deltaCurveEnabled && (deltaViewMode == 0 || deltaViewMode == 2);
}

bool SpectrumEditor::soloDeltaActive() const
{
    return deltaCurveEnabled && deltaViewMode == 1
        && mixGraphEnabled && referenceGraphEnabled
        && processor.hasLoadedReference();
}

juce::Colour SpectrumEditor::mixGraphColour() const
{
    if (int (processor.getUiSetting ("uiAccent", 0)) > 0)
        return accentColour();
    return axis.getSelectedId() == 2 ? Colors::trBarGradTop : Colors::logicBarGradTop;
}

juce::Colour SpectrumEditor::referenceGraphColour() const
{
    juce::Colour c = axis.getSelectedId() == 2 ? Colors::trOverlay : Colors::logicOverlay;
    const int custom = int (processor.getUiSetting ("refGraphColour", 0));
    if (custom != 0)
        c = juce::Colour (juce::uint32 (custom));
    return c;
}

void SpectrumEditor::showDeltaViewMenu()
{
    juce::PopupMenu m;
    m.addItem (1, scUtf8 ("Franja aparte"), true, deltaViewMode == 0);
    m.addItem (2, scUtf8 ("Solo delta"), true, deltaViewMode == 1);
    m.addItem (3, scUtf8 ("Barras por zona"), true, deltaViewMode == 2);
    m.addSeparator();
    m.addItem (10, scUtf8 ("Escala ±2 dB"), true, deltaSpan() == 2);
    m.addItem (11, scUtf8 ("Escala ±5 dB (RESET)"), true, deltaSpan() == 5);
    m.addItem (12, scUtf8 ("Escala ±10 dB"), true, deltaSpan() == 10);
    m.addItem (13, scUtf8 ("Escala ±20 dB"), true, deltaSpan() == 20);
    // v0.84 (auditoria): SafePointer (antes [this] crudo: si el editor se
    // cerraba con el menu abierto, el callback tocaba memoria muerta).
    juce::Component::SafePointer<SpectrumEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&deltaButton),
                     [safe] (int choice)
                     {
                         if (! safe) return;
                         if (choice >= 1 && choice <= 3)
                             safe->setDeltaViewMode (choice - 1);
                         else if (choice == 10) safe->setDeltaSpan (2);
                         else if (choice == 11) safe->setDeltaSpan (5);
                         else if (choice == 12) safe->setDeltaSpan (10);
                         else if (choice == 13) safe->setDeltaSpan (20);
                     });
}

// v0.22 Diagnostico de mezcla: lineas cortas con la diferencia medida
// contra la referencia activa (mismas fuentes que Match %). Nombres
// genericos: sin branding de terceros.
void SpectrumEditor::showMixDiagnosis()
{
    const bool hasRef = processor.hasLoadedReference();
    if (! hasRef)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                "Diagnostico de mezcla",
                                                "Carga una referencia para comparar la mezcla.");
        return;
    }

    juce::String t;

    // Tono por grupos de frecuencia sobre las mismas bandas del Match %.
    struct Group { const char* name; float lo, hi; };
    const Group groups[] = {
        { "Graves 40-160 Hz",  40.0f,   160.0f },
        { "Medios 160-2k Hz",  160.0f,  2000.0f },
        { "Agudos 2k-16k Hz", 2000.0f, 16000.0f }
    };
    const auto& centres = rtaLive.getBandCentersHz();
    if (shouldUseRta() && ! centres.empty())
    {
        t << "Tono (mix vs ref):\n";
        for (const auto& grp : groups)
        {
            double acc = 0.0;
            int cnt = 0;
            for (size_t i = 0; i < centres.size() && i < bandSmoothed.size(); ++i)
            {
                const float c = centres[i];
                if (c < grp.lo || c >= grp.hi)
                    continue;
                const float a = bandSmoothed[i];
                const float b = referenceBandSmoothed[i];
                if (a < -100.0f && b < -100.0f)
                    continue;
                acc += juce::jlimit (-40.0, 40.0, double (a) - double (b));
                ++cnt;
            }
            if (cnt == 0)
            {
                t << "  " << grp.name << ": sin datos\n";
                continue;
            }
            const double avg = acc / double (cnt);
            if (std::abs (avg) < 1.0)
                t << "  " << grp.name << ": ok (" << juce::String (avg, 1) << " dB)\n";
            else if (avg > 0.0)
                t << "  " << grp.name << ": +" << juce::String (avg, 1)
                  << " dB sobre ref - bajar " << juce::String (avg, 1) << " dB\n";
            else
                t << "  " << grp.name << ": " << juce::String (avg, 1)
                  << " dB bajo ref - subir " << juce::String (-avg, 1) << " dB\n";
        }
    }
    else
        t << "Tono: sin datos (activa el RTA).\n";

    // Loudness integrado.
    {
        const float mixLufs = processor.meterLufsIntegrated.load();
        const float refLufs = processor.referenceIntegratedLufsLive();
        if (mixLufs > -70.0f && refLufs > -70.0f)
        {
            const double d = double (mixLufs) - double (refLufs);
            t << "Loudness: " << juce::String (mixLufs, 1) << " vs "
              << juce::String (refLufs, 1) << " LUFS -> ";
            if (std::abs (d) <= 1.0)
                t << "ok (+/-1 LU)\n";
            else if (d > 0.0)
                t << juce::String (d, 1) << " LU sobre ref - bajar nivel\n";
            else
                t << juce::String (-d, 1) << " LU bajo ref - subir nivel\n";
        }
        else
            t << "Loudness: sin datos\n";
    }

    // Ancho mid/side.
    {
        const float refW = processor.refWidthVal.load();
        if (refW >= 0.0f)
        {
            const double d = double (processor.inWidth.load()) - double (refW);
            t << "Ancho: " << juce::String (processor.inWidth.load(), 2) << " vs "
              << juce::String (refW, 2) << " -> ";
            if (std::abs (d) < 0.08)
                t << "ok\n";
            else if (d < 0.0)
                t << "mas estrecha - abrir panoramas\n";
            else
                t << "mas ancha - cerrar panoramas\n";
        }
        else
            t << "Ancho: sin datos de ref\n";
    }

    // Dinamica (crest = peak - RMS en dB).
    {
        const float inPk = processor.inPeak.load();
        const float inRm = processor.inRms.load();
        const float rfPk = processor.refPeakDb.load();
        const float rfRm = processor.refRmsDb.load();
        if (inPk > 0.0f && inRm > 0.0f && rfPk > -110.0f && rfRm > -110.0f)
        {
            const double crestMix = double (juce::Decibels::gainToDecibels (inPk, -120.0f))
                                     - double (juce::Decibels::gainToDecibels (inRm, -120.0f));
            const double crestRef = double (rfPk) - double (rfRm);
            const double d = crestMix - crestRef;
            t << "Dinamica: crest " << juce::String (crestMix, 1) << " vs "
              << juce::String (crestRef, 1) << " dB -> ";
            if (std::abs (d) < 1.5)
                t << "ok\n";
            else if (d < 0.0)
                t << juce::String (-d, 1) << " dB mas comprimida - soltar compresion\n";
            else
                t << juce::String (d, 1) << " dB mas dinamica que la ref\n";
        }
        else
            t << "Dinamica: sin datos\n";
    }

    if (matchOverallPct >= 0)
        t << "Match general: " << matchOverallPct << " %\n";

    t << "\nRef: " << processor.activeReferenceName();

    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                            "Diagnostico de mezcla", t);
}

// v0.78: captura de snapshots (0.5 s) y percentiles p10/p50/p90 por banda
// para el mapa tonal estilo Tonal Balance Control (ultimos ~5 min).
void SpectrumEditor::tonalCaptureAndPercentiles()
{
    if (! shouldUseRta() || rtaLive.getBandCentersHz().empty())
        return;
    const int n = std::min (512, int (rtaLive.getBandCentersHz().size()));
    if (n <= 0)
        return;
    if (n != tonalBandCount)
    {
        // v0.82: no perder el historial si el layout de bandas es el mismo.
        // Minimizar/restaurar la ventana (o cambiar de canal) resetea las
        // bandas y reconstruye los mismos centros: ahi el historial vale.
        // Solo se limpia si el layout cambio de verdad (otro detalle/RTA).
        bool sameLayout = int (tonalCentres.size()) == n;
        if (sameLayout)
        {
            const auto& cents = rtaLive.getBandCentersHz();
            for (int i = 0; i < n; ++i)
            {
                const float a = tonalCentres[size_t (i)], b = cents[size_t (i)];
                if (a <= 0.0f || std::abs (b - a) / a > 0.02f)
                {
                    sameLayout = false;
                    break;
                }
            }
        }
        if (! sameLayout)
        {
            tonalMixHist.clear();
            tonalRefHist.clear();
            tonalCentres.assign (rtaLive.getBandCentersHz().begin(),
                                 rtaLive.getBandCentersHz().begin() + n);
        }
        tonalBandCount = n;
        tonalLastPercentileMs = 0;
    }

    const juce::int64 nowMs = juce::Time::getMillisecondCounter();
    if (nowMs - tonalLastCaptureMs >= 500)
    {
        tonalLastCaptureMs = nowMs;
        std::array<float, 512> mixSnap {}, refSnap {};
        mixSnap.fill (-120.0f);
        refSnap.fill (-120.0f);
        for (int i = 0; i < n; ++i)
        {
            mixSnap[size_t (i)] = bandSmoothed[size_t (i)];
            refSnap[size_t (i)] = referenceBandSmoothed[size_t (i)];
        }
        // v0.82: no capturar bandas muertas (recien reseteadas, todo -120)
        // para no envenenar los percentiles tras minimizar/restaurar o ante
        // un reset de bandas: esa ventana de refill se descarta.
        float mixMax = -120.0f, refMax = -120.0f;
        for (int i = 0; i < n; ++i)
        {
            mixMax = juce::jmax (mixMax, mixSnap[size_t (i)]);
            refMax = juce::jmax (refMax, refSnap[size_t (i)]);
        }
        if (mixMax > -100.0f)
        {
            tonalMixHist.push_back (mixSnap);
            while (tonalMixHist.size() > 600)
                tonalMixHist.pop_front();
        }
        if (processor.hasLoadedReference() && refMax > -100.0f)
        {
            tonalRefHist.push_back (refSnap);
            while (tonalRefHist.size() > 600)
                tonalRefHist.pop_front();
        }
    }

    if (nowMs - tonalLastPercentileMs < 1000 || tonalMixHist.empty())
        return;
    tonalLastPercentileMs = nowMs;

    auto computeBand = [] (const std::deque<std::array<float, 512>>& hist, int i,
                           float& p10, float& p50, float& p90)
    {
        std::vector<float> vals;
        vals.reserve (hist.size());
        for (const auto& snap : hist)
        {
            const float v = snap[size_t (i)];
            if (v > -100.0f)
                vals.push_back (v);
        }
        if (vals.size() < 8)
        {
            p10 = p50 = p90 = -120.0f;
            return;
        }
        std::sort (vals.begin(), vals.end());
        const size_t c = vals.size();
        p10 = vals[size_t (0.10 * double (c - 1))];
        p50 = vals[size_t (0.50 * double (c - 1))];
        p90 = vals[size_t (0.90 * double (c - 1))];
    };

    tonalValidBands = 0;
    for (int i = 0; i < n; ++i)
    {
        computeBand (tonalMixHist, i, tonalMixP10[size_t (i)], tonalMixP50[size_t (i)], tonalMixP90[size_t (i)]);
        if (tonalMixP50[size_t (i)] > -100.0f)
            ++tonalValidBands;
    }

    tonalHaveRef = false;
    if (tonalRefHist.size() >= 8)
    {
        for (int i = 0; i < n; ++i)
        {
            computeBand (tonalRefHist, i, tonalRefP10[size_t (i)], tonalRefP50[size_t (i)], tonalRefP90[size_t (i)]);
            if (tonalRefP50[size_t (i)] > -100.0f)
                tonalHaveRef = true;
        }
    }
    else if (processor.hasLoadedReference())
    {
        // Sin historial suficiente: banda angosta alrededor de la curva viva.
        for (int i = 0; i < n; ++i)
        {
            const float v = referenceBandSmoothed[size_t (i)];
            if (v > -100.0f)
            {
                tonalHaveRef = true;
                tonalRefP50[size_t (i)] = v;
                tonalRefP10[size_t (i)] = v - 4.0f;
                tonalRefP90[size_t (i)] = v + 4.0f;
            }
            else
            {
                tonalRefP10[size_t (i)] = tonalRefP50[size_t (i)] = tonalRefP90[size_t (i)] = -120.0f;
            }
        }
    }

    // Nivelado en banda ancha (100 Hz - 10 kHz): el mapa compara TONO, no nivel.
    auto broadband = [&] (const std::array<float, 512>& p50)
    {
        const auto& centres = rtaLive.getBandCentersHz();
        double sum = 0.0;
        int cnt = 0;
        for (int i = 0; i < n && i < int (centres.size()); ++i)
        {
            const float f = centres[size_t (i)];
            if (f < 100.0f || f > 10000.0f)
                continue;
            const float v = p50[size_t (i)];
            if (v <= -100.0f)
                continue;
            sum += std::pow (10.0, double (v) / 10.0);
            ++cnt;
        }
        return cnt > 0 ? float (10.0 * std::log10 (sum / double (cnt))) : 0.0f;
    };
    tonalMixOffsetDb = broadband (tonalMixP50);
    tonalRefOffsetDb = broadband (tonalRefP50);
}

// v0.78: dibujo del mapa tonal (p10-p90 + mediana). v0.84: cada curva con
// el color de su grafico (mixGraphColour / referenceGraphColour).
void SpectrumEditor::drawTonalBalance (juce::Graphics& g)
{
    if (! shouldUseRta() || rtaLive.getBandCentersHz().empty() || tonalValidBands <= 0)
        return;
    const auto& centres = rtaLive.getBandCentersHz();
    const int n = std::min ({ 512, tonalBandCount, int (centres.size()) });
    if (n < 4)
        return;

    const float shift = tonalHaveRef ? tonalRefOffsetDb - tonalMixOffsetDb : 0.0f;

    g.saveState();
    g.reduceClipRegion (graph.toNearestInt());

    auto bandPath = [&] (const std::array<float, 512>& lo, const std::array<float, 512>& hi, float sh)
    {
        juce::Path path;
        bool started = false;
        for (int i = 0; i < n; ++i)
        {
            const float f = centres[size_t (i)];
            const float v = lo[size_t (i)] + sh;
            if (v <= -100.0f)
                continue;
            const float x = xForHz (f), y = yForDb (v);
            if (! started) { path.startNewSubPath (x, y); started = true; }
            else path.lineTo (x, y);
        }
        for (int i = n - 1; i >= 0; --i)
        {
            const float f = centres[size_t (i)];
            const float v = hi[size_t (i)] + sh;
            if (v <= -100.0f)
                continue;
            path.lineTo (xForHz (f), yForDb (v));
        }
        path.closeSubPath();
        return path;
    };
    auto medianPath = [&] (const std::array<float, 512>& mid, float sh)
    {
        juce::Path path;
        bool started = false;
        for (int i = 0; i < n; ++i)
        {
            const float v = mid[size_t (i)] + sh;
            if (v <= -100.0f)
                continue;
            const float x = xForHz (centres[size_t (i)]), y = yForDb (v);
            if (! started) { path.startNewSubPath (x, y); started = true; }
            else path.lineTo (x, y);
        }
        return path;
    };

    if (tonalHaveRef)
    {
        const juce::Colour refC = referenceGraphColour(); // v0.84: el color elegido para la referencia
        g.setColour (refC.withAlpha (0.20f));
        g.fillPath (bandPath (tonalRefP10, tonalRefP90, 0.0f));
        g.setColour (refC);
        g.strokePath (medianPath (tonalRefP50, 0.0f), juce::PathStrokeType (1.4f));
    }
    const juce::Colour mixC = mixGraphColour(); // v0.84: el color elegido para las barras A
    g.setColour (mixC.withAlpha (0.22f));
    g.fillPath (bandPath (tonalMixP10, tonalMixP90, shift));
    g.setColour (mixC);
    g.strokePath (medianPath (tonalMixP50, shift), juce::PathStrokeType (1.6f));

    // v0.84: leyenda tonal eliminada (pedido: sin ese texto sobre el grafico).
    g.restoreState();
}

// v0.78: resumen QC en texto (misma base del informe HTML/PDF).
juce::String SpectrumEditor::buildQcSummaryText() const
{
    const auto& p = processor;
    juce::String t;
    t << "## Resumen QC\n\n";
    const float integ = p.meterLufsIntegrated.load();
    const float tp = juce::Decibels::gainToDecibels (p.meterTruePeak.load(), -120.0f);
    t << "- Integrado: " << (integ > -70.0f ? juce::String (integ, 1) + " LUFS" : juce::String ("--")) << "\n";
    t << "- Loudness range (LRA): " << (p.meterLra.load() > 0.01f ? juce::String (p.meterLra.load(), 1) + " LU" : juce::String ("--")) << "\n";
    t << "- Tiempo de medicion: " << juce::String (p.loudnessElapsedSec.load(), 0).trimStart() << " s\n";
    t << "- True peak max: " << juce::String (tp, 2) << " dBTP\n";

    const float target = p.uiFloat (ParamIDs::loudnessTargetLufs);
    const float ceiling = p.uiFloat (ParamIDs::loudnessTruePeakCeiling);
    t << "- Objetivo: " << juce::String (target, 1) << " LUFS, techo TP " << juce::String (ceiling, 1) << " dBTP\n";
    if (integ > -70.0f)
    {
        const float gainW = target - integ;
        t << "- Ganancia al normalizar: " << juce::String (gainW, 1) << " dB";
        if (gainW > 0.0f)
        {
            const float need = tp + gainW;
            t << " (TP resultante " << juce::String (need, 2) << " dBTP: "
              << (need > ceiling ? "SUPERA el techo" : "dentro del techo") << ")";
        }
        t << "\n";
    }

    t << "- Pico de muestra: " << juce::String (juce::Decibels::gainToDecibels (std::max (p.measPeakDbL.load(), p.measPeakDbR.load()), -120.0f), 2) << " dBFS";
    if (std::max (p.measPeakDbL.load(), p.measPeakDbR.load()) > 0.0f)
        t << " (OVER)";
    t << "\n";
    t << "- RMS: " << juce::String (juce::Decibels::gainToDecibels (std::max (p.measRmsDbL.load(), p.measRmsDbR.load()), -120.0f), 2) << " dBFS, crest "
      << juce::String (std::max (p.measCrestDbL.load(), p.measCrestDbR.load()), 1) << " dB\n";
    t << "- DC offset: " << juce::String (juce::Decibels::gainToDecibels (float (std::max (std::abs (p.qcDcLinL.load()), std::abs (p.qcDcLinR.load()))), -120.0f), 1) << " dBFS\n";

    const float silence = p.qcLongestSilenceSec.load();
    t << "- Silencio mas largo: " << juce::String (silence, 1) << " s (gaps " << juce::String (int (p.qcSilenceGaps.load())) << ")"
      << (silence > 4.0f ? " — revisar" : "") << "\n";
    t << "- Clicks detectados: " << juce::String (int (p.qcClicksL.load() + p.qcClicksR.load()))
      << " (max " << juce::String (p.qcClickMaxDb.load(), 1) << " dBFS)\n";
    t << "- Sobre techo TP: " << juce::String (int (p.measTruePeakOverCeiling.load()))
      << " muestras · Sobre 0 dBTP: " << juce::String (int (p.measTruePeakOver0.load())) << "\n";
    t << "- Correlacion: min " << juce::String (p.chkCorrMin.load(), 2)
      << ", " << juce::String (p.chkBelowZeroSec.load(), 1) << " s < 0, caida mono maxima "
      << juce::String (p.chkMonoDropDb.load(), 1) << " dB, energia de lado "
      << juce::String (p.chkSideRatio.load(), 1) << " %\n";
    t << "- Canales L/R: " << (p.meterLufsL.load() > -70.0f ? juce::String (p.meterLufsL.load(), 1) : juce::String ("--"))
      << " / " << (p.meterLufsR.load() > -70.0f ? juce::String (p.meterLufsR.load(), 1) : juce::String ("--")) << " LUFS\n";
    t << "- Historial QC: " << juce::String (int (qcHistory.size())) << " s registradas (timeline 1/s)\n";
    return t;
}

void SpectrumEditor::showQcSummary()
{
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                            "Informe QC",
                                            buildQcSummaryText());
}

void SpectrumEditor::exportQcHtml()
{
    const juce::File file = juce::File::getCurrentWorkingDirectory()
        .getChildFile ("UltimateReference-QC-" + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S") + ".html");
    if (! file.replaceWithText (buildQcHtml()))
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Informe QC",
                                                "No se pudo escribir: " + file.getFullPathName());
        return;
    }
    status.setText (scUtf8 ("Informe QC guardado: ") + file.getFileName(),
                    juce::dontSendNotification);
}

void SpectrumEditor::exportQcPdf()
{
    const juce::File file = juce::File::getCurrentWorkingDirectory()
        .getChildFile ("UltimateReference-QC-" + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S") + ".pdf");
    const auto bytes = buildQcPdfBytes();
    if (! file.replaceWithData (bytes.data(), bytes.size()))
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Informe QC",
                                                "No se pudo escribir: " + file.getFullPathName());
        return;
    }
    status.setText (scUtf8 ("PDF QC guardado: ") + file.getFileName(),
                    juce::dontSendNotification);
}

juce::String makeSvgTimeline (const std::vector<SpectrumEditor::QcSample>& hist)
{
    if (hist.empty())
        return juce::String();

    struct Range { float lo, hi; };
    float lo = 1.0e9f, hi = -1.0e9f;
    const float tMax = std::max (1.0f, hist.back().tSec);
    for (const auto& q : hist)
    {
        lo = std::min ({ lo, q.peakDb, q.rmsDb, q.truePeakDb, q.lufsShort });
        hi = std::max ({ hi, q.peakDb, q.rmsDb, q.truePeakDb, q.lufsShort });
    }
    lo = std::floor (lo) - 3.0f;
    hi = std::ceil (hi) + 3.0f;

    const float W = 920.0f, H = 240.0f;
    const float mx = 44.0f, my = 14.0f, mw = W - mx - 12.0f, mh = H - my - 26.0f;
    auto X = [&] (float t) { return mx + mw * t / tMax; };
    auto Y = [&] (float v) { return my + mh * (hi - v) / (hi - lo); };

    juce::String svg;
    auto add = [&] (const juce::String& row) { svg << row << "\n"; };
    add ("<svg viewBox=\"0 0 920 240\" width=\"920\" height=\"240\" xmlns=\"http://www.w3.org/2000/svg\">");
    add ("<rect x=\"0\" y=\"0\" width=\"920\" height=\"240\" fill=\"#14161a\"/>");
    // Gridlines cada 10 dB.
    for (float v = std::ceil (lo / 10.0f) * 10.0f; v <= hi; v += 10.0f)
    {
        add ("<line x1=\"" + juce::String (mx, 1) + "\" y1=\"" + juce::String (Y (v), 1)
             + "\" x2=\"" + juce::String (mx + mw, 1) + "\" y2=\"" + juce::String (Y (v), 1)
             + "\" stroke=\"#2c2f36\" stroke-width=\"1\"/>");
        add ("<text x=\"" + juce::String (mx - 6.0f, 1) + "\" y=\"" + juce::String (Y (v) + 3.0f, 1)
             + "\" fill=\"#9aa0a8\" font-size=\"10\" text-anchor=\"end\">" + juce::String (int (v)) + "</text>");
    }
    // Referencias: 0 dBFS y -1 dBTP (techo comun).
    auto refLine = [&] (float v, const char* col, const char* label)
    {
        if (v < lo || v > hi) return;
        add ("<line x1=\"" + juce::String (mx, 1) + "\" y1=\"" + juce::String (Y (v), 1)
             + "\" x2=\"" + juce::String (mx + mw, 1) + "\" y2=\"" + juce::String (Y (v), 1)
             + "\" stroke=\"" + col + "\" stroke-width=\"1\" stroke-dasharray=\"4,3\"/>");
        add ("<text x=\"" + juce::String (mx + mw - 4.0f, 1) + "\" y=\"" + juce::String (Y (v) - 3.0f, 1)
             + "\" fill=\"" + col + "\" font-size=\"10\" text-anchor=\"end\">" + label + "</text>");
    };
    refLine (0.0f, "#e5484d", "0 dBFS");
    refLine (-1.0f, "#e8a52e", "-1 dBTP");

    struct Series { const char* col; float SpectrumEditor::QcSample::*member; };
    const Series series[] = {
        { "#e5484d", &SpectrumEditor::QcSample::peakDb },
        { "#ff8a3d", &SpectrumEditor::QcSample::truePeakDb },
        { "#e8a52e", &SpectrumEditor::QcSample::rmsDb },
        { "#3d8fd1", &SpectrumEditor::QcSample::lufsShort },
    };
    for (const auto& se : series)
    {
        juce::String d;
        bool started = false;
        for (const auto& q : hist)
        {
            const float v = q.*se.member;
            if (v <= -115.0f)
                continue;
            const float x = X (q.tSec), y = Y (v);
            if (! started)
            {
                d << "M" << juce::String (x, 1) << "," << juce::String (y, 1);
                started = true;
            }
            else
                d << "L" << juce::String (x, 1) << "," << juce::String (y, 1);
        }
        if (started)
            add ("<path d=\"" + d + "\" fill=\"none\" stroke=\"" + se.col + "\" stroke-width=\"1.4\"/>");
    }
    add ("<text x=\"" + juce::String (mx, 1) + "\" y=\"" + juce::String (H - 6.0f, 1)
         + "\" fill=\"#9aa0a8\" font-size=\"10\">0 s</text>");
    add ("<text x=\"" + juce::String (mx + mw, 1) + "\" y=\"" + juce::String (H - 6.0f, 1)
         + "\" fill=\"#9aa0a8\" font-size=\"10\" text-anchor=\"end\">" + juce::String (int (tMax)) + " s</text>");
    add ("<text x=\"" + juce::String (mx + mw, 1) + "\" y=\"" + juce::String (my - 4.0f, 1)
         + "\" fill=\"#e8e8e8\" font-size=\"10\" text-anchor=\"end\">pico rojo / TP naranja / RMS ambar / LUFS-S azul</text>");
    add ("</svg>");
    return svg;
}

juce::String SpectrumEditor::buildQcHtml() const
{
    const auto& p = processor;
    juce::String html;
    html << "<!DOCTYPE html><html lang=\"es\"><head><meta charset=\"utf-8\">";
    html << "<title>Informe QC - Ultimate Reference</title>";
    html << "<style>body{background:#0e1013;color:#e8e9eb;font-family:system-ui,Segoe UI,Arial,sans-serif;margin:24px;line-height:1.45}"
           "h1{font-size:20px} h2{font-size:15px;margin-top:26px;color:#f0b84a}"
           "table{border-collapse:collapse;min-width:460px} td,th{border:1px solid #333842;padding:5px 10px;font-size:13px}"
           "th{background:#1b1f26;text-align:left} .bad{color:#ff7b7b;font-weight:600} .ok{color:#7dd87d}"
           ".warn{color:#f0b84a;font-weight:600}</style></head><body>";
    html << "<h1>Informe QC — Ultimate Reference v" << kReleaseVersion << "</h1>";
    html << "<p>Generado: " << juce::Time::getCurrentTime().toString (true, true)
         << " · Referencia: " << (p.hasLoadedReference() ? p.activeReferenceName() : juce::String ("sin referencia")) << "</p>";

    const float integ = p.meterLufsIntegrated.load();
    const float tp = juce::Decibels::gainToDecibels (p.meterTruePeak.load(), -120.0f);
    const float target = p.uiFloat (ParamIDs::loudnessTargetLufs);
    const float ceiling = p.uiFloat (ParamIDs::loudnessTruePeakCeiling);
    const float gainW = integ > -70.0f ? target - integ : 0.0f;
    const float tpNorm = tp + gainW;
    const float peakDb = juce::Decibels::gainToDecibels (std::max (p.measPeakDbL.load(), p.measPeakDbR.load()), -120.0f);
    const float rmsDb = juce::Decibels::gainToDecibels (std::max (p.measRmsDbL.load(), p.measRmsDbR.load()), -120.0f);
    const float silence = p.qcLongestSilenceSec.load();

    html << "<h2>Loudness y picos</h2><table>";
    html << "<tr><th>Medida</th><th>Valor</th><th>Observacion</th></tr>";
    auto row = [&] (const juce::String& name, const juce::String& value, const juce::String& note, const char* cls)
    {
        html << "<tr><td>" << name << "</td><td>" << value << "</td><td class=\"" << cls << "\">" << note << "</td></tr>";
    };
    row ("Integrado", integ > -70.0f ? juce::String (integ, 1) + " LUFS" : juce::String ("--"), "", "");
    row ("Loudness range (LRA)", p.meterLra.load() > 0.01f ? juce::String (p.meterLra.load(), 1) + " LU" : juce::String ("--"), "", "");
    row ("Tiempo de medicion", juce::String (int (p.loudnessElapsedSec.load())) + " s", "", "");
    row ("True peak max", juce::String (tp, 2) + " dBTP", integ > -70.0f && tpNorm > ceiling ? "Supera el techo al normalizar" : "", integ > -70.0f && tpNorm > ceiling ? "bad" : "ok");
    row ("Objetivo", juce::String (target, 1) + " LUFS / techo TP " + juce::String (ceiling, 1) + " dBTP", "", "");
    row ("Ganancia al normalizar", integ > -70.0f ? juce::String (gainW, 1) + " dB" : juce::String ("--"),
         integ > -70.0f ? (juce::String ("TP resultante ") + juce::String (tpNorm, 2) + " dBTP") : juce::String (""), "");
    row ("Pico de muestra", juce::String (peakDb, 2) + " dBFS", peakDb > 0.0f ? "OVER" : "", peakDb > 0.0f ? "bad" : "ok");
    row ("RMS / Crest", juce::String (rmsDb, 2) + " dBFS / " + juce::String (std::max (p.measCrestDbL.load(), p.measCrestDbR.load()), 1) + " dB", "", "");
    row ("Muestras TP sobre techo / sobre 0", juce::String (int (p.measTruePeakOverCeiling.load())) + " / "
         + juce::String (int (p.measTruePeakOver0.load())), "", "");
    html << "</table>";

    html << "<h2>Detectores</h2><table>";
    html << "<tr><th>Detector</th><th>Valor</th><th>Observacion</th></tr>";
    row ("Offset DC", juce::String (juce::Decibels::gainToDecibels (float (std::max (std::abs (p.qcDcLinL.load()), std::abs (p.qcDcLinR.load()))), -120.0f), 1) + " dBFS",
         juce::Decibels::gainToDecibels (float (std::max (std::abs (p.qcDcLinL.load()), std::abs (p.qcDcLinR.load()))), -120.0f) > -50.0f ? "Revisar (DC alto)" : "OK",
         juce::Decibels::gainToDecibels (float (std::max (std::abs (p.qcDcLinL.load()), std::abs (p.qcDcLinR.load()))), -120.0f) > -50.0f ? "warn" : "ok");
    row ("Silencio mas largo", juce::String (silence, 1) + " s", silence > 4.0f ? "Revisar" : "OK", silence > 4.0f ? "warn" : "ok");
    row ("Gaps de silencio", juce::String (int (p.qcSilenceGaps.load())), "", "");
    row ("Clicks", juce::String (int (p.qcClicksL.load() + p.qcClicksR.load())),
         "pico " + juce::String (p.qcClickMaxDb.load(), 1) + " dBFS", p.qcClicksL.load() + p.qcClicksR.load() > 0 ? "warn" : "ok");
    row ("Correlacion minima", juce::String (p.chkCorrMin.load(), 2),
         p.chkMonoDropDb.load() > 3.0f ? "Caida mono fuerte" : "OK",
         p.chkMonoDropDb.load() > 3.0f ? "warn" : "ok");
    row ("Tiempo correlacion < 0", juce::String (p.chkBelowZeroSec.load(), 1) + " s", "", "");
    row ("Caida al plegar a mono (max)", juce::String (p.chkMonoDropDb.load(), 1) + " dB", "", "");
    row ("Energia de lado", juce::String (p.chkSideRatio.load(), 1) + " %", "", "");
    row ("LUFS por canal L / R",
         (p.meterLufsL.load() > -70.0f ? juce::String (p.meterLufsL.load(), 1) : juce::String ("--")) + " / "
         + (p.meterLufsR.load() > -70.0f ? juce::String (p.meterLufsR.load(), 1) : juce::String ("--")) + " LUFS", "", "");
    html << "</table>";

    html << "<h2>Timeline (pico / true-peak / RMS / LUFS-S, 1 muestra/s)</h2>";
    const juce::String svg = makeSvgTimeline (qcHistory);
    html << (svg.isNotEmpty() ? svg : scUtf8 ("<p>Sin historial todavia. Reproducí audio un par de segundos y volvé a exportar.</p>"));

    html << "<h2>Resumen rapido</h2><p style=\"white-space:pre-wrap\">" << buildQcSummaryText().replace ("\n", "<br>") << "</p>";
    html << "<p style=\"color:#8a9099;font-size:12px\">Generado por Ultimate Reference v" << kReleaseVersion
         << " · Mediciones sobre el audio de la mezcla (sin referencia). Reset con doble clic en LUFS o el boton de reinicio.</p>";
    html << "</body></html>";
    return html;
}

std::vector<char> SpectrumEditor::buildQcPdfBytes() const
{
    // v0.78: PDF minimalista propio (sin dependencia nueva): dos paginas A4
    // con el resumen QC y la timeline en vectores. Solo ASCII (Helvetica).
    const auto& p = processor;
    const float integ = p.meterLufsIntegrated.load();
    const float tp = juce::Decibels::gainToDecibels (p.meterTruePeak.load(), -120.0f);
    const float target = p.uiFloat (ParamIDs::loudnessTargetLufs);
    const float ceiling = p.uiFloat (ParamIDs::loudnessTruePeakCeiling);
    const float gainW = integ > -70.0f ? target - integ : 0.0f;
    const float tpNorm = tp + gainW;

    const auto clean = [] (juce::String t)
    {
        juce::String out;
        for (int i = 0; i < t.length(); ++i)
        {
            const juce::uint8 c = juce::uint8 (t[i]);
            out << (c >= 32 && c < 127 ? char (c) : '?');
        }
        return out;
    };
    const auto esc = [&] (const juce::String& t)
    {
        juce::String out;
        for (int i = 0; i < t.length(); ++i)
        {
            const juce::uint8 c = juce::uint8 (t[i]);
            const char ch = (c == '(' || c == ')' || c == 92) ? '?' : char (c);
            out << (c >= 32 && c < 127 ? ch : '?');
        }
        return out;
    };

    juce::String content1, content2;
    auto line = [&] (juce::String& c, float x, float y, const juce::String& text, int size)
    {
        c << "BT /F1 " << size << " Tf " << x << " " << y << " Td (" << esc (text) << ") Tj ET\n";
    };

    line (content1, 48, 806, "Ultimate Reference v" + juce::String (kReleaseVersion) + " - QC Report", 16);
    line (content1, 48, 786, "Generated: " + juce::Time::getCurrentTime().toString (true, true), 10);
    line (content1, 48, 764, "Reference: " + clean (p.hasLoadedReference() ? p.activeReferenceName() : juce::String ("(none)")), 10);
    float y = 736.0f;
    auto row = [&] (const char* name, const juce::String& value)
    {
        line (content1, 48, y, name, 11);
        line (content1, 250, y, value, 11);
        y -= 20.0f;
    };
    row ("Integrated:", integ > -70.0f ? juce::String (integ, 1) + " LUFS" : juce::String ("--"));
    row ("LRA:", p.meterLra.load() > 0.01f ? juce::String (p.meterLra.load(), 1) + " LU" : juce::String ("--"));
    row ("Measurement time:", juce::String (int (p.loudnessElapsedSec.load())) + " s");
    row ("True peak max:", juce::String (tp, 2) + " dBTP");
    row ("Target:", juce::String (target, 1) + " LUFS / ceiling " + juce::String (ceiling, 1) + " dBTP");
    row ("Normalization gain:", integ > -70.0f ? juce::String (gainW, 1) + " dB" : juce::String ("--"));
    row ("TP after normalization:", integ > -70.0f ? juce::String (tpNorm, 2) + " dBTP" + (tpNorm > ceiling ? "  OVER CEILING" : "") : juce::String ("--"));
    row ("Sample peak:", juce::String (juce::Decibels::gainToDecibels (std::max (p.measPeakDbL.load(), p.measPeakDbR.load()), -120.0f), 2) + " dBFS");
    row ("RMS / Crest:", juce::String (juce::Decibels::gainToDecibels (std::max (p.measRmsDbL.load(), p.measRmsDbR.load()), -120.0f), 2) + " dBFS / " + juce::String (std::max (p.measCrestDbL.load(), p.measCrestDbR.load()), 1) + " dB");
    row ("TP samples over ceiling / over 0:", juce::String (int (p.measTruePeakOverCeiling.load())) + " / " + juce::String (int (p.measTruePeakOver0.load())));
    row ("DC offset:", juce::String (juce::Decibels::gainToDecibels (float (std::max (std::abs (p.qcDcLinL.load()), std::abs (p.qcDcLinR.load()))), -120.0f), 1) + " dBFS");
    row ("Longest silence:", juce::String (p.qcLongestSilenceSec.load(), 1) + " s");
    row ("Clicks:", juce::String (int (p.qcClicksL.load() + p.qcClicksR.load())) + " (max " + juce::String (p.qcClickMaxDb.load(), 1) + " dBFS)");
    row ("Correlation min:", juce::String (p.chkCorrMin.load(), 2) + " (" + juce::String (p.chkBelowZeroSec.load(), 1) + " s < 0)");
    row ("Mono fold-down drop max:", juce::String (p.chkMonoDropDb.load(), 1) + " dB");
    row ("Side energy:", juce::String (p.chkSideRatio.load(), 1) + " %");
    row ("LUFS per channel L / R:", (p.meterLufsL.load() > -70.0f ? juce::String (p.meterLufsL.load(), 1) : juce::String ("--"))
                                     + " / " + (p.meterLufsR.load() > -70.0f ? juce::String (p.meterLufsR.load(), 1) : juce::String ("--")) + " LUFS");
    line (content1, 48, y - 6, "Timeline on page 2 (peak / true-peak / RMS / LUFS-S, 1 sample/s).", 10);

    // Pagina 2: timeline vectorial.
    line (content2, 48, 806, "QC timeline (1 sample/s)", 14);
    if (qcHistory.empty())
    {
        line (content2, 48, 770, "No history yet.", 11);
    }
    else
    {
        float lo = 1.0e9f, hi = -1.0e9f;
        const float tMax = std::max (1.0f, qcHistory.back().tSec);
        for (const auto& q : qcHistory)
        {
            lo = std::min ({ lo, q.peakDb, q.rmsDb, q.truePeakDb, q.lufsShort });
            hi = std::max ({ hi, q.peakDb, q.rmsDb, q.truePeakDb, q.lufsShort });
        }
        lo = std::floor (lo) - 3.0f;
        hi = std::ceil (hi) + 3.0f;
        const float ox = 48.0f, oy = 120.0f, ow = 499.0f, oh = 560.0f;
        auto X = [&] (float t) { return ox + ow * t / tMax; };
        auto Y = [&] (float v) { return oy + oh * (v - lo) / (hi - lo); };

        content2 << "0.55 G\n";
        for (float v = std::ceil (lo / 10.0f) * 10.0f; v <= hi; v += 10.0f)
        {
            content2 << juce::String (ox, 1) << " " << juce::String (Y (v), 1) << " m "
                     << juce::String (ox + ow, 1) << " " << juce::String (Y (v), 1) << " l S\n";
            line (content2, ox - 8, Y (v) - 3, juce::String (int (v)), 9);
        }
        // Sin calificar: MSVC no acepta SpectrumEditor::QcSample:: en punteros
        // a miembro dentro de una funcion miembro (error C2039/C2326).
        struct Series { float r, gg, b; float QcSample::*member; };
        const Series series[] = {
            { 0.90f, 0.28f, 0.30f, &QcSample::peakDb },
            { 1.00f, 0.54f, 0.24f, &QcSample::truePeakDb },
            { 0.91f, 0.65f, 0.18f, &QcSample::rmsDb },
            { 0.24f, 0.56f, 0.82f, &QcSample::lufsShort },
        };
        for (const auto& se : series)
        {
            content2 << se.r << " " << se.gg << " " << se.b << " RG\n1.2 w\n";
            bool started = false;
            for (const auto& q : qcHistory)
            {
                const float v = q.*se.member;
                if (v <= -115.0f)
                    continue;
                if (! started)
                {
                    content2 << juce::String (X (q.tSec), 1) << " " << juce::String (Y (v), 1) << " m\n";
                    started = true;
                }
                else
                    content2 << juce::String (X (q.tSec), 1) << " " << juce::String (Y (v), 1) << " l\n";
            }
            content2 << "S\n";
        }
        line (content2, ox, 92, "peak (red) / true-peak (orange) / RMS (amber) / LUFS-S (blue)", 10);
        line (content2, ox, 72, juce::String (int (tMax)) + " s total", 10);
    }

    // Ensamblado con offsets reales.
    const juce::String obj1 = "<< /Type /Catalog /Pages 2 0 R >>";
    const juce::String obj2 = "<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 >>";
    const juce::String dict33 = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>";
    auto pageDict = [] (int contentObj)
    {
        return juce::String ("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] /Contents ")
               + juce::String (contentObj) + " 0 R /Resources << /Font << /F1 5 0 R >> >> >>";
    };
    const juce::String obj3 = pageDict (6);
    const juce::String obj4 = pageDict (7);
    const juce::String obj5 = dict33;
    const juce::String obj6 = "<< /Length " + juce::String (content1.length()) + " >>\nstream\n" + content1 + "\nendstream";
    const juce::String obj7 = "<< /Length " + juce::String (content2.length()) + " >>\nstream\n" + content2 + "\nendstream";
    const juce::String bodies[] = { obj1, obj2, obj3, obj4, obj5, obj6, obj7 };

    juce::String out = "%PDF-1.4\n";
    std::vector<int> offsets;
    for (int i = 0; i < 7; ++i)
    {
        offsets.push_back (out.length());
        out << (i + 1) << " 0 obj\n" << bodies[i] << "\nendobj\n";
    }
    const int xrefPos = out.length();
    out << "xref\n0 8\n0000000000 65535 f \n";
    for (int off : offsets)
        out << juce::String (off).paddedLeft ('0', 10) << " 00000 n \n";
    out << "trailer\n<< /Size 8 /Root 1 0 R >>\nstartxref\n" << xrefPos << "\n%%EOF";
    const auto cp = out.getCharPointer();
    return std::vector<char> (cp.getAddress(), cp.getAddress() + cp.sizeInBytes());
}

// v0.78: Coach de referencia. Consejos accionables priorizados
// (alertas QC/TP/fase > tono > loudness > dinamica > estereo),
// reutilizando el diagnostico, el mapa tonal y los atomicos QC.
void SpectrumEditor::showReferenceCoach()
{
    if (! processor.hasLoadedReference())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                scUtf8 ("Coach de referencia"),
                                                scUtf8 ("Carga una referencia para recibir coaching contra ella."));
        return;
    }

    juce::String t;
    t << scUtf8 ("Coach de referencia\n");
    t << scUtf8 ("Prioridad: alertas > tono > loudness > dinamica > estereo.\n\n");

    const auto& p = processor;

    // ---- Alertas (primero lo que puede invalidar la entrega) ----
    {
        float tpDb = p.measTruePeakDb.load();
        if (tpDb < -119.0f)
            tpDb = juce::Decibels::gainToDecibels (p.meterTruePeakMax.load(), -120.0f);
        const float ceiling = p.uiFloat (ParamIDs::loudnessTruePeakCeiling);
        bool anyAlert = false;
        if (tpDb > 0.0f)
        {
            t << scUtf8 ("ALERTA True-peak por encima de 0 dBTP (") << juce::String (tpDb, 2)
              << scUtf8 (" dBTP): bajar nivel o limitar antes de entregar.\n");
            anyAlert = true;
        }
        else if (tpDb > ceiling)
        {
            t << scUtf8 ("ALERTA True-peak (") << juce::String (tpDb, 2)
              << scUtf8 (" dBTP) por encima del techo de entrega (") << juce::String (ceiling, 1) << " dBTP).\n";
            anyAlert = true;
        }
        if (p.measTruePeakOver0.load() > 0)
        {
            t << scUtf8 ("  Muestras TP sobre 0 dBTP: ") << juce::String (p.measTruePeakOver0.load()) << "\n";
            anyAlert = true;
        }
        const int clicks = int (p.qcClicksL.load() + p.qcClicksR.load());
        if (clicks > 0)
        {
            t << scUtf8 ("ALERTA Clicks detectados: ") << juce::String (clicks)
              << scUtf8 (" (max ") << juce::String (p.qcClickMaxDb.load(), 1) << " dBFS): revisar edicion y fundidos.\n";
            anyAlert = true;
        }
        const float dcDb = std::max (p.qcDcDbL.load(), p.qcDcDbR.load());
        if (dcDb > -50.0f)
        {
            t << scUtf8 ("ALERTA Offset DC alto (") << juce::String (dcDb, 1)
              << " dBFS): revisar origen de la mezcla.\n";
            anyAlert = true;
        }
        if (p.chkBelowZeroSec.load() > 0.05 || p.chkMonoDropDb.load() > 3.0f)
        {
            t << scUtf8 ("ALERTA Fase/mono: correlacion < 0 durante ")
              << juce::String (p.chkBelowZeroSec.load(), 1) << " s, caida al plegar a mono de hasta "
              << juce::String (p.chkMonoDropDb.load(), 1)
              << scUtf8 (" dB. Revisar panoramas, delays y elementos fuera de fase.\n");
            anyAlert = true;
        }
        if (p.qcLongestSilenceSec.load() > 4.0)
        {
            t << scUtf8 ("Silencio largo: ") << juce::String (p.qcLongestSilenceSec.load(), 1)
              << scUtf8 (" s sin audio (revisar si es intencional).\n");
            anyAlert = true;
        }
        if (! anyAlert)
            t << scUtf8 ("Sin alertas QC/TP/fase.\n");
        t << "\n";
    }

    // ---- Tono por zona (mapa tonal si esta activo; si no, bandas en vivo) ----
    {
        struct Group { const char* name; float lo, hi; };
        const Group groups[] = {
            { "Graves 40-160 Hz",     40.0f,   160.0f },
            { "Medios bajos 160-800", 160.0f,  800.0f },
            { "Presencia 800-4k",     800.0f,  4000.0f },
            { "Agudos 4k-10k",        4000.0f, 10000.0f },
            { "Aire 10k-16k",         10000.0f, 16000.0f }
        };
        const auto& centres = rtaLive.getBandCentersHz();
        const bool tonalReady = tonalEnabled && tonalValidBands > 0 && tonalHaveRef && ! centres.empty();

        auto toneLine = [&] (const auto& mixArr, const auto& refArr, float mixShift, float refShift,
                             bool useSpread, const auto& mixHiArr, const auto& mixLoArr)
        {
            t << (tonalReady ? scUtf8 ("Tono (mapa tonal p50, nivelado en banda ancha):\n")
                             : scUtf8 ("Tono (bandas en vivo):\n"));
            for (const auto& grp : groups)
            {
                double acc = 0.0, accSpread = 0.0;
                int cnt = 0;
                for (size_t i = 0; i < centres.size() && i < mixArr.size() && i < refArr.size(); ++i)
                {
                    const float c = centres[i];
                    if (c < grp.lo || c >= grp.hi)
                        continue;
                    const float a = mixArr[i] + mixShift;
                    const float b = refArr[i] + refShift;
                    if (a < -100.0f && b < -100.0f)
                        continue;
                    acc += juce::jlimit (-40.0, 40.0, double (a) - double (b));
                    if (useSpread)
                        accSpread += double (mixHiArr[i] - mixLoArr[i]);
                    ++cnt;
                }
                t << "  " << grp.name << ": ";
                if (cnt == 0)
                {
                    t << scUtf8 ("sin datos\n");
                    continue;
                }
                const double avg = acc / double (cnt);
                if (std::abs (avg) < 2.0)
                    t << "ok (" << juce::String (avg, 1) << " dB)";
                else if (avg > 0.0)
                    t << "+" << juce::String (avg, 1) << " dB sobre ref - bajar ~"
                      << juce::String (avg, 1) << scUtf8 (" dB en esa zona");
                else
                    t << juce::String (avg, 1) << " dB bajo ref - subir ~"
                      << juce::String (-avg, 1) << scUtf8 (" dB en esa zona");
                if (useSpread && cnt > 0 && accSpread / double (cnt) > 14.0)
                    t << scUtf8 (" (rango tonal ancho: depende del arreglo)");
                t << "\n";
            }
        };

        if (tonalReady)
        {
            const float shift = tonalRefOffsetDb - tonalMixOffsetDb;
            toneLine (tonalMixP50, tonalRefP50, shift, 0.0f, true, tonalMixP90, tonalMixP10);
        }
        else if (shouldUseRta() && ! centres.empty())
        {
            toneLine (bandSmoothed, referenceBandSmoothed, 0.0f, 0.0f, false, bandSmoothed, bandSmoothed);
            t << scUtf8 ("  Tip: activa el Mapa tonal para promedios p10-p50-p90 de los ultimos 5 min.\n");
        }
        else
            t << scUtf8 ("Tono: sin datos (activa el RTA y reproduce audio).\n");
        t << "\n";
    }

    // ---- Loudness ----
    {
        const float mixLufs = p.meterLufsIntegrated.load();
        const float refLufs = p.referenceIntegratedLufsLive();
        const float target = p.uiFloat (ParamIDs::loudnessTargetLufs);
        const float ceiling = p.uiFloat (ParamIDs::loudnessTruePeakCeiling);
        if (mixLufs > -70.0f && refLufs > -70.0f)
        {
            const double d = double (mixLufs) - double (refLufs);
            t << scUtf8 ("Loudness: ") << juce::String (mixLufs, 1) << " vs ref " << juce::String (refLufs, 1) << " LUFS -> ";
            if (std::abs (d) <= 1.0)
                t << "ok (+/-1 LU)\n";
            else if (d > 0.0)
                t << "+" << juce::String (d, 1) << " LU sobre ref - bajar nivel\n";
            else
                t << juce::String (d, 1) << " LU bajo ref - subir nivel\n";
        }
        else
            t << scUtf8 ("Loudness: sin datos suficientes todavia.\n");

        if (mixLufs > -70.0f)
        {
            const float tpDb = p.measTruePeakDb.load() < -119.0f
                ? juce::Decibels::gainToDecibels (p.meterTruePeakMax.load(), -120.0f)
                : p.measTruePeakDb.load();
            const float gainW = target - mixLufs;
            t << scUtf8 ("  Entrega: objetivo ") << juce::String (target, 1) << " LUFS -> ganancia "
              << juce::String (gainW, 1) << " dB";
            if (gainW > 0.0f)
                t << scUtf8 (" (TP resultante ") << juce::String (tpDb + gainW, 2) << " dBTP: "
                  << (tpDb + gainW > ceiling ? scUtf8 ("SUPERA el techo, limitar antes de normalizar")
                                             : scUtf8 ("dentro del techo")) << ")";
            t << "\n";
        }
        if (p.meterLra.load() > 0.01f)
            t << scUtf8 ("  LRA: ") << juce::String (p.meterLra.load(), 1) << " LU\n";
        t << "\n";
    }

    // ---- Dinamica (crest) ----
    {
        const float crestMixL = p.measCrestDbL.load(), crestMixR = p.measCrestDbR.load();
        const float crestMix = (crestMixL > -100.0f && crestMixR > -100.0f)
            ? 0.5f * (crestMixL + crestMixR) : std::max (crestMixL, crestMixR);
        const float rfPk = p.refPeakDb.load(), rfRm = p.refRmsDb.load();
        if (crestMix > -100.0f && rfPk > -110.0f && rfRm > -110.0f)
        {
            const double crestRef = double (rfPk) - double (rfRm);
            const double d = double (crestMix) - crestRef;
            t << scUtf8 ("Dinamica: crest ") << juce::String (crestMix, 1) << " vs ref "
              << juce::String (crestRef, 1) << " dB -> ";
            if (std::abs (d) < 1.5)
                t << "ok\n";
            else if (d < 0.0)
                t << juce::String (-d, 1) << scUtf8 (" dB mas comprimida - soltar compresion/limitacion\n");
            else
                t << juce::String (d, 1) << scUtf8 (" dB mas dinamica que la ref - mas compresion si buscas ese golpe\n");
        }
        else
            t << scUtf8 ("Dinamica: sin datos comparables todavia.\n");
        t << "\n";
    }

    // ---- Estereo ----
    {
        const float refW = p.refWidthVal.load();
        if (refW >= 0.0f)
        {
            const double d = double (p.inWidth.load()) - double (refW);
            t << scUtf8 ("Ancho: ") << juce::String (p.inWidth.load(), 2) << " vs ref " << juce::String (refW, 2) << " -> ";
            if (std::abs (d) < 0.08)
                t << "ok\n";
            else if (d < 0.0)
                t << scUtf8 ("mas estrecha - abrir panoramas o procesar laterales\n");
            else
                t << scUtf8 ("mas ancha - cerrar panoramas o bajar laterales\n");
        }
        else
            t << scUtf8 ("Ancho: sin datos de ref.\n");
        t << scUtf8 ("  Energia de lado: ") << juce::String (p.chkSideRatio.load(), 1) << " %";
        if (p.chkSideRatio.load() > 60.0f)
            t << scUtf8 (" (muy lateral: vigilar mono)");
        t << "\n\n";
    }

    if (matchOverallPct >= 0)
        t << scUtf8 ("Match general: ") << matchOverallPct << " %\n";
    t << "\nRef: " << p.activeReferenceName();

    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                            scUtf8 ("Coach de referencia"), t);
}

// v0.78: ABX ciego. X arranca al azar (A mezcla o B referencia) con el nivel
// igualado por el procesador; el usuario escucha X/A/B y decide.
void SpectrumEditor::startAbxTrial()
{
    if (! processor.hasLoadedReference())
    {
        status.setText (scUtf8 ("ABX: carga una referencia antes de empezar."), juce::dontSendNotification);
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "ABX",
                                                scUtf8 ("Carga una referencia para hacer el ABX ciego."));
        return;
    }
    if (! processor.startAbxTrial())
    {
        status.setText (scUtf8 ("ABX: no se pudo iniciar el ensayo."), juce::dontSendNotification);
        return;
    }
    status.setText (scUtf8 ("ABX ciego: escucha X y decide si es A o B."), juce::dontSendNotification);
    showAbxDialog();
}

void SpectrumEditor::showAbxDialog()
{
    if (! processor.abxActive.load (std::memory_order_relaxed))
    {
        status.setText (scUtf8 ("ABX: sin ensayo activo."), juce::dontSendNotification);
        return;
    }

    const int trials = processor.abxTrials.load (std::memory_order_relaxed);
    const int correct = processor.abxCorrect.load (std::memory_order_relaxed);
    const bool listeningRef = processor.audition.load (std::memory_order_relaxed);
    const bool answerIsB = processor.abxAnswerIsB.load (std::memory_order_relaxed);
    const juce::String now = (listeningRef == answerIsB)
        ? juce::String ("X")
        : (listeningRef ? juce::String ("B (referencia)") : juce::String ("A (mezcla)"));

    juce::String msg;
    msg << scUtf8 ("Ensayo ciego: X es A (mezcla) o B (referencia), elegido al azar y nivelado.\n\n");
    msg << scUtf8 ("Ahora escuchas: ") << now << "\n";
    msg << scUtf8 ("Puntaje: ") << correct << "/" << trials;
    if (trials > 0)
        msg << " (" << juce::String (100.0 * double (correct) / double (trials), 0) << " %)";
    msg << scUtf8 ("\n\nEscucha X/A/B las veces que quieras y decide.");

    auto* dialog = new juce::AlertWindow (scUtf8 ("ABX ciego"), msg, juce::MessageBoxIconType::NoIcon);
    dialog->addButton (scUtf8 ("X es A"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton (scUtf8 ("X es B"), 2);
    dialog->addButton (scUtf8 ("Escuchar X"), 3);
    dialog->addButton (scUtf8 ("Escuchar A"), 4);
    dialog->addButton (scUtf8 ("Escuchar B"), 5);
    dialog->addButton (scUtf8 ("Cerrar"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<SpectrumEditor> safe (this);
    dialog->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe] (int result)
    {
        if (safe == nullptr)
            return;
        if (result == 1 || result == 2)
        {
            const bool correctAnswer = safe->processor.answerAbx (result == 2);
            // Diferir: el modal actual se esta cerrando dentro del callback.
            juce::MessageManager::callAsync ([safe, correctAnswer] { safe->showAbxResult (correctAnswer); });
        }
        else if (result == 3)
        {
            safe->processor.audition.store (safe->processor.abxAnswerIsB.load (std::memory_order_relaxed),
                                             std::memory_order_relaxed);
            safe->processor.setReferencePlaying (true);
            juce::MessageManager::callAsync ([safe] { safe->showAbxDialog(); });
        }
        else if (result == 4)
        {
            safe->processor.audition.store (false, std::memory_order_relaxed);
            safe->processor.setReferencePlaying (true);
            juce::MessageManager::callAsync ([safe] { safe->showAbxDialog(); });
        }
        else if (result == 5)
        {
            if (safe->processor.hasLoadedReference())
            {
                safe->processor.audition.store (true, std::memory_order_relaxed);
                safe->processor.setReferencePlaying (true);
            }
            juce::MessageManager::callAsync ([safe] { safe->showAbxDialog(); });
        }
        else
        {
            safe->processor.endAbx();
            const int tr = safe->processor.abxTrials.load (std::memory_order_relaxed);
            const int co = safe->processor.abxCorrect.load (std::memory_order_relaxed);
            safe->status.setText (scUtf8 ("ABX cancelado · Puntaje: ") + juce::String (co) + "/" + juce::String (tr),
                                  juce::dontSendNotification);
        }
    }), true);
}

void SpectrumEditor::showAbxResult (bool correct)
{
    const int trials = processor.abxTrials.load (std::memory_order_relaxed);
    const int correctCount = processor.abxCorrect.load (std::memory_order_relaxed);
    const bool wasB = processor.abxAnswerIsB.load (std::memory_order_relaxed);

    juce::String msg;
    msg << (correct ? scUtf8 ("Correcto.") : scUtf8 ("Incorrecto."))
        << "\n\nX era " << (wasB ? "B (referencia)" : "A (mezcla)") << "\n";
    msg << scUtf8 ("Puntaje: ") << correctCount << "/" << trials;
    if (trials > 0)
        msg << " (" << juce::String (100.0 * double (correctCount) / double (trials), 0) << " %)";
    if (trials >= 8)
        msg << scUtf8 ("\nCon 8+ ensayos ya podes intuir si la diferencia es audible para vos.");

    auto* dialog = new juce::AlertWindow (scUtf8 ("ABX — resultado"), msg, juce::MessageBoxIconType::InfoIcon);
    dialog->addButton (scUtf8 ("Siguiente ensayo"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton (scUtf8 ("Terminar"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<SpectrumEditor> safe (this);
    dialog->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe] (int result)
    {
        if (safe == nullptr)
            return;
        if (result == 1)
            safe->startAbxTrial();
        else
        {
            safe->processor.endAbx();
            const int tr = safe->processor.abxTrials.load (std::memory_order_relaxed);
            const int co = safe->processor.abxCorrect.load (std::memory_order_relaxed);
            safe->status.setText (scUtf8 ("ABX terminado · Puntaje: ") + juce::String (co) + "/" + juce::String (tr),
                                  juce::dontSendNotification);
        }
    }), true);
}

// v0.79: EQ sugerida por octavas. Ganancia (dB) que habria que aplicar a la
// mezcla para igualar el tono de la referencia, nivelada en banda ancha
// (100 Hz - 10 kHz) para comparar TONO y no nivel. Se calcula cada 0.5 s
// desde las bandas RTA vivas; sesgo de tilt no incluido.
void SpectrumEditor::setEqSuggestEnabled (bool shouldShow)
{
    eqSuggestEnabled = shouldShow;
    processor.setUiSetting ("eqSuggest", shouldShow);
    eqButton.setToggleState (shouldShow, juce::dontSendNotification);
    if (shouldShow)
    {
        eqLastMs = 0;
        eqAccValid = false; // v0.81: re-sembrar el promedio
        computeEqSuggest();
    }
    settingsPanel.refreshCustom();
    repaint();
}

void SpectrumEditor::setEqAvgIdx (int idx) // v0.81
{
    eqAvgIdx = juce::jlimit (0, 5, idx);
    processor.setUiSetting ("eqAvgIdx", eqAvgIdx);
    eqAccValid = false; // re-sembrar con la ventana nueva
    eqLastMs = 0;
    computeEqSuggest();
    settingsPanel.refreshCustom();
    repaint();
    static const char* labels[] = { "en vivo", "5 s", "15 s", "30 s", "60 s", "120 s" };
    status.setText (scUtf8 ("EQ sug.: promedio ") + juce::String (labels[eqAvgIdx]),
                    juce::dontSendNotification);
}

void SpectrumEditor::setEqDeadIdx (int idx) // v0.81
{
    eqDeadIdx = juce::jlimit (0, 3, idx);
    processor.setUiSetting ("eqDeadIdx", eqDeadIdx);
    eqLastMs = 0;
    computeEqSuggest();
    settingsPanel.refreshCustom();
    repaint();
    static const char* labels[] = { "0 dB", "1 dB", "2 dB", "3 dB" };
    status.setText (scUtf8 ("EQ sug.: zona muerta ") + juce::String (labels[eqDeadIdx]),
                    juce::dontSendNotification);
}

void SpectrumEditor::setEqWideZone (bool wide) // v0.81
{
    eqWideZone = wide;
    processor.setUiSetting ("eqWideZone", wide);
    eqLastMs = 0;
    computeEqSuggest();
    settingsPanel.refreshCustom();
    repaint();
    status.setText (wide ? scUtf8 ("EQ sug.: comparacion por zona ancha (±1 oct)")
                         : scUtf8 ("EQ sug.: comparacion por octava (±1/2 oct)"),
                    juce::dontSendNotification);
}
//==============================================================================
// v0.82: banco de referencias. Analisis offline por archivo (sin tocar los
// slots): espectro promedio por octavas y en bandas finas (para picos
// graves/agudos), cromagrama -> key (Krumhansl-Schmuckler) y flujo de
// onset -> autocorrelacion -> BPM. Todo en el hilo de importacion; el hilo
// de mensajes solo lee resultados ya terminados.

int SpectrumEditor::bankPitchClass (float freq)
{
    const double midi = 69.0 + 12.0 * std::log2 (double (freq) / 440.0);
    int pc = int (std::round (midi)) % 12;
    return pc < 0 ? pc + 12 : pc;
}

void SpectrumEditor::bankKeyFromChroma (const double chromaIn[12], int& tonicOut, int& modeOut,
                                        float& confidenceOut)
{
    tonicOut = -1;
    modeOut = -1;
    confidenceOut = 0.0f;
    static const double majorProfile[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09,
                                             2.53, 5.19, 2.39, 3.66, 2.29, 2.88 };
    static const double minorProfile[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.35,
                                             4.53, 2.54, 3.17, 2.69, 3.34, 3.17 };
    double chroma[12] = {};
    double sum = 0.0;
    for (int i = 0; i < 12; ++i)
    {
        chroma[i] = juce::jmax (0.0, chromaIn[i]);
        sum += chroma[i];
    }
    if (sum <= 0.0)
        return;
    for (int i = 0; i < 12; ++i)
        chroma[i] /= sum;

    auto correlation = [&] (const double* profile, int tonic)
    {
        double mp = 0.0, mc = 0.0;
        for (int i = 0; i < 12; ++i)
        {
            mp += profile[i] / 12.0;
            mc += chroma[i];
        }
        mc /= 12.0;
        double num = 0.0, dp = 0.0, dc = 0.0;
        for (int pc = 0; pc < 12; ++pc)
        {
            const double pv = profile[((pc - tonic) % 12 + 12) % 12] - mp;
            const double cv = chroma[pc] - mc;
            num += pv * cv;
            dp += pv * pv;
            dc += cv * cv;
        }
        return (dp > 0.0 && dc > 0.0) ? num / std::sqrt (dp * dc) : 0.0;
    };

    double best = -2.0, second = -2.0;
    int bestTonic = -1, bestMode = -1;
    for (int mode = 0; mode < 2; ++mode)
    {
        const double* profile = mode == 0 ? majorProfile : minorProfile;
        for (int tonic = 0; tonic < 12; ++tonic)
        {
            const double c = correlation (profile, tonic);
            if (c > best)
            {
                second = best;
                best = c;
                bestTonic = tonic;
                bestMode = mode;
            }
            else if (c > second)
            {
                second = c;
            }
        }
    }
    tonicOut = bestTonic;
    modeOut = bestMode;
    const float margin = second > -1.5 ? juce::jlimit (0.0f, 1.0f, float ((best - second) * 2.0)) : 0.0f;
    confidenceOut = juce::jlimit (0.0f, 1.0f, 0.5f * juce::jmax (0.0f, float (best)) + 0.5f * margin);
}

juce::String SpectrumEditor::bankKeyName (int tonic, int mode)
{
    if (tonic < 0 || tonic > 11)
        return juce::String ("--");
    static const char* names[12] = { "C", "C#", "D", "D#", "E", "F",
                                     "F#", "G", "G#", "A", "A#", "B" }; // v0.84: formato internacional (F/Fm)
    return juce::String (names[tonic]) + (mode == 1 ? "m" : "");
}

juce::String SpectrumEditor::bankFreqLabel (float freq)
{
    if (freq <= 0.0f)
        return juce::String ("--");
    if (freq >= 1000.0f)
        return juce::String (freq / 1000.0f, 1) + " kHz";
    return juce::String (int (freq + 0.5f)) + " Hz";
}

void SpectrumEditor::bankFindPeak (const std::vector<float>& centres, const std::vector<float>& db,
                                   float lo, float hi, float& freqOut, float& relOut,
                                   float broadbandAvgDb)
{
    freqOut = 0.0f;
    relOut = -120.0f;
    const int n = juce::jmin (int (centres.size()), int (db.size()));
    int best = -1;
    float bestV = -1.0e30f;
    for (int i = 0; i < n; ++i)
    {
        if (centres[size_t (i)] >= lo && centres[size_t (i)] <= hi && db[size_t (i)] > bestV)
        {
            bestV = db[size_t (i)];
            best = i;
        }
    }
    if (best < 0)
        return;

    float freq = centres[size_t (best)];
    if (best > 0 && best + 1 < n && centres[size_t (best - 1)] > 0.0f && centres[size_t (best + 1)] > 0.0f)
    {
        const float y0 = db[size_t (best - 1)], y1 = db[size_t (best)], y2 = db[size_t (best + 1)];
        const float den = y0 - 2.0f * y1 + y2;
        if (std::abs (den) > 1.0e-9f)
        {
            const float off = juce::jlimit (-1.0f, 1.0f, 0.5f * (y0 - y2) / den);
            const float spacing = 0.5f * float (std::log2 (double (centres[size_t (best + 1)])
                                                            / double (centres[size_t (best - 1)])));
            freq = float (double (freq) * std::pow (2.0, double (off * spacing)));
        }
    }
    freqOut = freq;
    relOut = bestV - broadbandAvgDb;
}

float SpectrumEditor::bankEntryScore (const BankEntry& cand, const BankEntry& mix, float scores[5])
{
    for (int i = 0; i < 5; ++i)
        scores[i] = -1.0f;

    static const float centres10[10] = { 31.5f, 63.0f, 125.0f, 250.0f, 500.0f,
                                         1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f };
    auto broadbandDbOf = [&] (const BankEntry& e)
    {
        double p = 0.0;
        for (int k = 0; k < 10; ++k)
            if (centres10[k] >= 100.0f && centres10[k] <= 10000.0f)
                p += std::pow (10.0, double (e.octaveDb[k]) / 10.0);
        return float (10.0 * std::log10 (p + 1.0e-12));
    };

    // Tono: distancia RMS entre perfiles por octava, nivelados en banda ancha.
    if (cand.octaveValid && mix.octaveValid)
    {
        const float bbC = broadbandDbOf (cand), bbM = broadbandDbOf (mix);
        double acc = 0.0;
        int cnt = 0;
        for (int k = 0; k < 10; ++k)
        {
            if (cand.octaveDb[k] <= -100.0f || mix.octaveDb[k] <= -100.0f)
                continue;
            const double d = double (cand.octaveDb[k] - bbC) - double (mix.octaveDb[k] - bbM);
            acc += d * d;
            ++cnt;
        }
        if (cnt >= 5)
        {
            const float rms = float (std::sqrt (acc / double (cnt)));
            scores[0] = juce::jlimit (0.0f, 1.0f, 1.0f - rms * 0.16f) * 100.0f;
        }
    }

    auto peakScore = [] (float mixHz, float mixRel, float candHz, float candRel)
    {
        if (mixHz <= 0.0f || candHz <= 0.0f)
            return -1.0f;
        const float fScore = float (std::exp (-2.0 * std::abs (std::log2 (double (mixHz) / double (candHz)))));
        const float lScore = float (std::exp (-std::abs (double (mixRel - candRel)) / 5.0));
        return (0.65f * fScore + 0.35f * lScore) * 100.0f;
    };
    scores[1] = peakScore (mix.lowPeakHz, mix.lowPeakRelDb, cand.lowPeakHz, cand.lowPeakRelDb);
    scores[2] = peakScore (mix.highPeakHz, mix.highPeakRelDb, cand.highPeakHz, cand.highPeakRelDb);

    // Key: distancia en el circulo de quintas sobre la tonica mayor relativa
    // (misma armadura = 1.0, incluye relativo mayor/menor; quintas = 0.78...).
    if (mix.keyTonic >= 0 && cand.keyTonic >= 0 && mix.keyConfidence > 0.08f)
    {
        static const int fifths[12] = { 0, 7, 2, 9, 4, 11, 6, 1, 8, 3, 10, 5 };
        auto fifthsOf = [&] (int tonic, int mode)
        {
            int relMajor = tonic + (mode == 1 ? 3 : 0);
            relMajor = ((relMajor % 12) + 12) % 12;
            return fifths[relMajor];
        };
        int d = std::abs (fifthsOf (mix.keyTonic, mix.keyMode) - fifthsOf (cand.keyTonic, cand.keyMode));
        d = juce::jmin (d, 12 - d);
        float sc = juce::jmax (0.05f, 1.0f - 0.22f * float (d));
        if (d == 0)
            sc = 1.0f;
        sc *= 0.65f + 0.35f * cand.keyConfidence; // v0.82: key estimada pesa menos que tag/manual
        scores[3] = sc * 100.0f;
    }

    // BPM: razon de tempos plegada a la octava (mitad/doble cuentan cerca).
    if (mix.bpm > 1.0f && cand.bpm > 1.0f)
    {
        double r = double (cand.bpm) / double (mix.bpm);
        while (r > 1.41421356)
            r *= 0.5;
        while (r < 0.70710678)
            r *= 2.0;
        const float sc = float (std::exp (-std::abs (std::log2 (r)) * 3.5))
                         * (0.7f + 0.3f * cand.bpmConfidence);
        scores[4] = juce::jlimit (0.0f, 1.0f, sc) * 100.0f;
    }

    static const float weights[5] = { 0.50f, 0.15f, 0.15f, 0.10f, 0.10f };
    float wsum = 0.0f, total = 0.0f;
    for (int i = 0; i < 5; ++i)
    {
        if (scores[i] >= 0.0f)
        {
            total += weights[i] * scores[i];
            wsum += weights[i];
        }
    }
    return wsum > 0.0f ? total / wsum : 0.0f;
}

//==============================================================================
// v0.82: metadatos del banco. Precedencia para BPM/Key: tag (ID3/Vorbis/
// LIST) > nombre de archivo > estimacion por audio > correccion manual.

juce::String SpectrumEditor::bankSourceLabel (int src)
{
    switch (src)
    {
        case BankEntry::srcTag:      return "tag";
        case BankEntry::srcFile:     return "archivo";
        case BankEntry::srcEstimate: return "estimado";
        case BankEntry::srcManual:   return "manual";
        default:          return {};
    }
}

juce::String SpectrumEditor::bankMetaValue (const juce::StringPairArray& tags, const char* key)
{
    const juce::String want (key);
    const auto& keys = tags.getAllKeys();
    const auto& vals = tags.getAllValues();
    for (int i = 0; i < keys.size(); ++i)
        if (keys.getReference (i).equalsIgnoreCase (want))
            return vals.getReference (i).trim();
    return {};
}

float SpectrumEditor::bankParseBpmText (const juce::String& text)
{
    for (int i = 0; i < text.length(); ++i)
    {
        const char32_t c = text[i];
        if (c < '0' || c > '9')
            continue;
        int j = i;
        while (j < text.length())
        {
            const char32_t d = text[j];
            if ((d >= '0' && d <= '9') || d == '.' || d == ',')
                ++j;
            else
                break;
        }
        const juce::String token = text.substring (i, j).replace (",", ".");
        const double v = token.getDoubleValue();
        return (v >= 40.0 && v <= 300.0) ? float (v) : 0.0f;
    }
    return 0.0f;
}

float SpectrumEditor::bankFindBpmInText (const juce::String& textIn)
{
    const juce::String lower = textIn.toLowerCase();
    int at = 0;
    while (at >= 0 && at < lower.length())
    {
        at = lower.indexOf (at, "bpm");
        if (at < 0)
            break;
        int end = at;
        while (end > 0)
        {
            const char32_t c = lower[end - 1];
            if (c == ' ' || c == '-' || c == '_')
                --end;
            else
                break;
        }
        int start = end;
        while (start > 0)
        {
            const char32_t c = lower[start - 1];
            if ((c >= '0' && c <= '9') || c == '.' || c == ',')
                --start;
            else
                break;
        }
        if (start < end)
        {
            const double v = lower.substring (start, end).replace (",", ".").getDoubleValue();
            if (v >= 40.0 && v <= 300.0)
                return float (v);
        }
        at += 3;
    }
    return 0.0f;
}

bool SpectrumEditor::bankFindKeyInText (const juce::String& textIn, int& tonicOut, int& modeOut,
                                        bool allowBareNote)
{
    tonicOut = -1;
    modeOut = -1;
    const juce::String lower = textIn.toLowerCase();
    const int len = lower.length();
    auto chAt = [&] (int idx) -> char32_t { return lower[idx]; };
    auto isDigit = [] (char32_t c) { return c >= '0' && c <= '9'; };
    auto isSep = [] (char32_t c)
    {
        return ! ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'));
    };

    // Camelot: 8A = La menor, 8B = Do mayor, etc.
    static const int camelotMinor[12] = { 8, 3, 10, 5, 0, 7, 2, 9, 4, 11, 6, 1 };
    static const int camelotMajor[12] = { 11, 6, 1, 8, 3, 10, 5, 0, 7, 2, 9, 4 };
    for (int i = 0; i < len; ++i)
    {
        if (! isDigit (chAt (i)) || (i > 0 && ! isSep (chAt (i - 1))))
            continue;
        int j = i;
        while (j < len && isDigit (chAt (j)))
            ++j;
        if (j - i > 2 || j >= len)
            continue;
        const char32_t c = chAt (j);
        if (c != 'a' && c != 'b')
            continue;
        if (j + 1 < len && ! isSep (chAt (j + 1)))
            continue;
        const int num = lower.substring (i, j).getIntValue();
        if (num < 1 || num > 12)
            continue;
        if (c == 'b') { tonicOut = camelotMajor[num - 1]; modeOut = 0; }
        else          { tonicOut = camelotMinor[num - 1]; modeOut = 1; }
        return true;
    }

    // Nota con nombre: C, C#, Db, F#m, Amin, G major... (A B C D E F G)
    static const int basePc[7] = { 9, 11, 0, 2, 4, 5, 7 };
    for (int i = 0; i < len; ++i)
    {
        const char32_t c = chAt (i);
        if (c < 'a' || c > 'g' || (i > 0 && ! isSep (chAt (i - 1))))
            continue;

        int pc = basePc[c - 'a'];
        int j = i + 1;
        if (j < len && chAt (j) == '#')
        {
            ++pc;
            ++j;
        }
        else if (j < len && chAt (j) == 'b')
        {
            const bool flatOk = (j + 1 >= len) || isSep (chAt (j + 1)) || chAt (j + 1) == 'm';
            if (flatOk)
            {
                --pc;
                ++j;
            }
        }
        while (j < len && chAt (j) == ' ')
            ++j;

        int mode = -1;
        int end = j;
        if (lower.substring (j).startsWith ("major"))      { mode = 0; end = j + 5; }
        else if (lower.substring (j).startsWith ("minor")) { mode = 1; end = j + 5; }
        else if (lower.substring (j).startsWith ("maj"))   { mode = 0; end = j + 3; }
        else if (lower.substring (j).startsWith ("min"))   { mode = 1; end = j + 3; }
        else if (j < len && chAt (j) == 'm' && (j + 1 >= len || isSep (chAt (j + 1))))
        {
            mode = 1;
            end = j + 1;
        }

        if (mode < 0)
        {
            if (allowBareNote && j == len)
            {
                mode = 0;
                end = j;
            }
            else
            {
                continue;
            }
        }
        if (end < len && ! isSep (chAt (end)))
            continue;

        tonicOut = ((pc % 12) + 12) % 12;
        modeOut = mode;
        return true;
    }
    return false;
}

bool SpectrumEditor::bankParseKeyText (const juce::String& text, int& tonic, int& mode)
{
    const juce::String t = text.trim();
    if (t.isEmpty())
        return false;
    return bankFindKeyInText (t, tonic, mode, true);
}

void SpectrumEditor::bankReadId3Tags (const juce::File& file, juce::StringPairArray& out)
{
    juce::FileInputStream in (file);
    if (! in.openedOk())
        return;

    auto appendUtf8 = [] (std::string& dst, unsigned int cp)
    {
        if (cp < 0x80)         dst += char (cp);
        else if (cp < 0x800)   { dst += char (0xC0 | (cp >> 6)); dst += char (0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { dst += char (0xE0 | (cp >> 12)); dst += char (0x80 | ((cp >> 6) & 0x3F)); dst += char (0x80 | (cp & 0x3F)); }
        else                   { dst += char (0xF0 | (cp >> 18)); dst += char (0x80 | ((cp >> 12) & 0x3F)); dst += char (0x80 | ((cp >> 6) & 0x3F)); dst += char (0x80 | (cp & 0x3F)); }
    };

    auto decodeText = [&] (const unsigned char* data, int len, int enc) -> juce::String
    {
        std::string utf8;
        if (enc == 3)
        {
            for (int i = 0; i < len && data[i] != 0; ++i)
                utf8 += char (data[i]);
        }
        else if (enc == 1 || enc == 2)
        {
            bool little = (enc == 1);
            int i = 0;
            if (enc == 1 && len >= 2)
            {
                if (data[0] == 0xFF && data[1] == 0xFE)      { little = true;  i = 2; }
                else if (data[0] == 0xFE && data[1] == 0xFF) { little = false; i = 2; }
            }
            while (i + 1 < len)
            {
                unsigned int cp = little ? (unsigned (data[i]) | (unsigned (data[i + 1]) << 8))
                                         : ((unsigned (data[i]) << 8) | unsigned (data[i + 1]));
                i += 2;
                if (cp == 0)
                    break;
                if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < len)
                {
                    const unsigned int lo = little ? (unsigned (data[i]) | (unsigned (data[i + 1]) << 8))
                                                   : ((unsigned (data[i]) << 8) | unsigned (data[i + 1]));
                    if (lo >= 0xDC00 && lo <= 0xDFFF)
                    {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        i += 2;
                    }
                }
                appendUtf8 (utf8, cp);
            }
        }
        else // 0: ISO-8859-1
        {
            for (int i = 0; i < len && data[i] != 0; ++i)
                appendUtf8 (utf8, data[i]);
        }
        return juce::String (juce::CharPointer_UTF8 (utf8.c_str())).trim();
    };

    // Divide descriptor/texto (COMM, TXXX) segun la terminacion de la codificacion.
    auto splitFirst = [&] (const unsigned char* data, int len, int enc,
                           juce::String& first, juce::String& rest)
    {
        first.clear();
        rest.clear();
        int termAt = -1, termLen = 0;
        if (enc == 1 || enc == 2)
        {
            for (int i = 0; i + 1 < len; i += 2)
                if (data[i] == 0 && data[i + 1] == 0) { termAt = i; termLen = 2; break; }
            if (termAt < 0)
                for (int i = 0; i + 1 < len; ++i)
                    if (data[i] == 0 && data[i + 1] == 0) { termAt = i; termLen = 2; break; }
        }
        else
        {
            for (int i = 0; i < len; ++i)
                if (data[i] == 0) { termAt = i; termLen = 1; break; }
        }
        if (termAt < 0)
        {
            first = decodeText (data, len, enc);
            return;
        }
        first = decodeText (data, termAt, enc);
        const int restAt = termAt + termLen;
        if (restAt < len)
            rest = decodeText (data + restAt, len - restAt, enc);
    };

    // ---- ID3v2 (al inicio del archivo: MP3, AIFF con ID3) ----
    unsigned char hdr[10] = {};
    if (in.read (hdr, 10) == 10 && std::memcmp (hdr, "ID3", 3) == 0)
    {
        const int version = hdr[3];
        const int flags = hdr[5];
        auto syncsafe = [&] (const unsigned char* b)
        {
            return (int (b[0] & 0x7F) << 21) | (int (b[1] & 0x7F) << 14)
                 | (int (b[2] & 0x7F) << 7) | int (b[3] & 0x7F);
        };
        const juce::int64 declared = syncsafe (hdr + 6);
        const juce::int64 take = std::min (declared, juce::int64 (16) << 20);
        if (take > 0)
        {
            std::vector<unsigned char> buf;
            buf.resize (size_t (take));
            if (in.read (buf.data(), int (take)) == take)
            {
                const unsigned char* d = buf.data();
                const int total = int (take);
                int pos = 0;
                if ((flags & 0x40) != 0 && total >= 4) // extended header
                {
                    if (version >= 4)
                        pos = juce::jlimit (0, total, syncsafe (d));
                    else
                        pos = juce::jlimit (0, total, 4 + (d[0] << 24 | d[1] << 16 | d[2] << 8 | d[3]));
                }

                while (pos + 10 <= total)
                {
                    if (d[pos] == 0)
                        break;
                    char idBuf[5] = {};
                    for (int k = 0; k < 4; ++k)
                        idBuf[k] = char (d[pos + k]);
                    const juce::String id (idBuf);
                    int fsize = 0;
                    if (version >= 4)
                    {
                        fsize = syncsafe (d + pos + 4);
                    }
                    else
                    {
                        fsize = (d[pos + 4] << 24) | (d[pos + 5] << 16) | (d[pos + 6] << 8) | d[pos + 7];
                    }
                    const unsigned char* payload = d + pos + 10;
                    const int plen = fsize;
                    pos += 10;
                    if (plen < 0 || pos + plen > total)
                        break;

                    auto textFrame = [&] (const char* key)
                    {
                        if (plen >= 1)
                            out.set (key, decodeText (payload + 1, plen - 1, payload[0]));
                    };

                    if (id == "TIT2")      textFrame ("title");
                    else if (id == "TPE1") textFrame ("artist");
                    else if (id == "TALB") textFrame ("album");
                    else if (id == "TCON") textFrame ("genre");
                    else if (id == "TDRC" || id == "TYER") textFrame ("date");
                    else if (id == "TBPM") textFrame ("bpm");
                    else if (id == "TKEY") textFrame ("key");
                    else if (id == "COMM" && plen >= 4)
                    {
                        juce::String desc, text;
                        splitFirst (payload + 4, plen - 4, payload[0], desc, text);
                        if (text.isNotEmpty() && bankMetaValue (out, "comment").isEmpty())
                            out.set ("comment", text);
                    }
                    else if (id == "TXXX" && plen >= 1)
                    {
                        juce::String desc, text;
                        splitFirst (payload + 1, plen - 1, payload[0], desc, text);
                        const juce::String dl = desc.toLowerCase();
                        if (text.isNotEmpty() && dl.contains ("bpm"))
                            out.set ("bpm", text);
                        else if (text.isNotEmpty() && (dl.contains ("key") || dl.contains ("initialkey")))
                            out.set ("key", text);
                    }
                    pos += plen;
                }
            }
        }
    }

    // ---- ID3v1 (ultimos 128 bytes) ----
    const juce::int64 fileSize = in.getTotalLength();
    if (fileSize >= 128 && in.setPosition (fileSize - 128))
    {
        unsigned char tag[128] = {};
        if (in.read (tag, 128) == 128 && std::memcmp (tag, "TAG", 3) == 0)
        {
            auto field = [&] (int offset, int len)
            {
                std::string bytes;
                for (int i = 0; i < len && tag[offset + i] != 0; ++i)
                    bytes += char (tag[offset + i]);
                return juce::String (juce::CharPointer_UTF8 (bytes.c_str())).trim();
            };
            const juce::String title = field (3, 30);
            const juce::String artist = field (33, 30);
            const juce::String album = field (63, 30);
            const juce::String year = field (93, 4);
            if (title.isNotEmpty() && bankMetaValue (out, "title").isEmpty())
                out.set ("title", title);
            if (artist.isNotEmpty() && bankMetaValue (out, "artist").isEmpty())
                out.set ("artist", artist);
            if (album.isNotEmpty() && bankMetaValue (out, "album").isEmpty())
                out.set ("album", album);
            if (year.isNotEmpty() && bankMetaValue (out, "date").isEmpty())
                out.set ("date", year);
        }
    }
}

void SpectrumEditor::bankReadFlacTags (const juce::File& file, juce::StringPairArray& out)
{
    juce::FileInputStream in (file);
    if (! in.openedOk())
        return;

    unsigned char magic[4] = {};
    if (in.read (magic, 4) != 4 || std::memcmp (magic, "fLaC", 4) != 0)
        return;

    for (int guard = 0; guard < 64; ++guard)
    {
        unsigned char hdr[4] = {};
        if (in.read (hdr, 4) != 4)
            return;
        const bool last = (hdr[0] & 0x80) != 0;
        const int type = hdr[0] & 0x7F;
        const juce::int64 len = (juce::int64 (hdr[1]) << 16) | (juce::int64 (hdr[2]) << 8) | hdr[3];
        if (len < 0 || len > (juce::int64 (1) << 28))
            return;

        if (type == 4 && len <= (juce::int64 (16) << 20))
        {
            std::vector<unsigned char> block;
            block.resize (size_t (len));
            if (len > 0 && in.read (block.data(), int (len)) != len)
                return;

            size_t pos = 0;
            auto u32le = [&] (juce::int64& v) -> bool
            {
                if (pos + 4 > block.size())
                    return false;
                v = juce::int64 (block[pos]) | (juce::int64 (block[pos + 1]) << 8)
                  | (juce::int64 (block[pos + 2]) << 16) | (juce::int64 (block[pos + 3]) << 24);
                pos += 4;
                return true;
            };

            juce::int64 vendorLen = 0, count = 0;
            if (! u32le (vendorLen) || vendorLen < 0 || pos + size_t (vendorLen) > block.size())
                return;
            pos += size_t (vendorLen);
            if (! u32le (count))
                return;

            for (juce::int64 c = 0; c < count; ++c)
            {
                juce::int64 entryLen = 0;
                if (! u32le (entryLen) || entryLen < 0 || pos + size_t (entryLen) > block.size())
                    return;
                const auto* entryData = block.data() + pos;
                const int entryLenInt = int (entryLen);
                pos += size_t (entryLen);

                int eqAt = -1;
                for (int i = 0; i < entryLenInt; ++i)
                    if (entryData[i] == '=')
                    {
                        eqAt = i;
                        break;
                    }
                if (eqAt <= 0)
                    continue;
                const juce::String key (juce::CharPointer_UTF8 (std::string ((const char*) entryData, size_t (eqAt)).c_str()));
                const juce::String value (juce::CharPointer_UTF8 (std::string ((const char*) (entryData + eqAt + 1), size_t (entryLenInt - eqAt - 1)).c_str()));
                out.set (key.trim(), value.trim());
            }
            return;
        }

        if (last)
            return;
        if (! in.setPosition (in.getPosition() + len))
            return;
    }
}

bool SpectrumEditor::analyseBankFile (const juce::File& file, BankEntry& out)
{
    out = BankEntry();
    out.name = file.getFileNameWithoutExtension();
    out.path = file.getFullPathName();

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
#if JUCE_WINDOWS
    fm.registerFormat (new MediaFoundationAudioFormat(), false); // v0.84: MP4/ALAC/AAC via Media Foundation
#endif
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
    if (! reader || reader->lengthInSamples < 2 || reader->numChannels == 0 || reader->sampleRate <= 0)
        return false;

    const double sr = reader->sampleRate;
    out.durationSec = double (reader->lengthInSamples) / sr;

    // v0.82: metadatos primero (tags del lector + ID3 + FLAC), despues el
    // nombre de archivo; la estimacion por audio completa lo que falta.
    {
        juce::StringPairArray tags = reader->metadataValues;
        bankReadId3Tags (file, tags);
        bankReadFlacTags (file, tags);

        auto firstMeta = [&tags] (std::initializer_list<const char*> keys)
        {
            for (const char* k : keys)
            {
                const auto v = bankMetaValue (tags, k);
                if (v.isNotEmpty())
                    return v;
            }
            return juce::String();
        };

        const juce::String title = firstMeta ({ "title", juce::WavAudioFormat::riffInfoTitle, "INAM", "name" });
        const juce::String artist = firstMeta ({ "artist", juce::WavAudioFormat::riffInfoArtist, "IART", "originator", "Originator" });
        out.artist = artist;
        out.album = firstMeta ({ "album", juce::WavAudioFormat::riffInfoProductName, "IPRD" });
        out.genre = firstMeta ({ "genre", juce::WavAudioFormat::riffInfoGenre, "IGNR" });
        const juce::String dateText = firstMeta ({ "date", "year", juce::WavAudioFormat::riffInfoDateCreated, "ICRD", "TDRC", "TYER" });
        const juce::String comment = firstMeta ({ "comment", juce::WavAudioFormat::riffInfoComment2, juce::WavAudioFormat::riffInfoComment, "ICMT", "CMNT" });

        for (int i = 0; i + 3 < dateText.length() && out.year == 0; ++i)
        {
            bool digits = true;
            for (int k = 0; k < 4; ++k)
            {
                const char32_t dc = dateText[i + k];
                if (dc < '0' || dc > '9')
                    digits = false;
            }
            if (digits)
            {
                const int y = dateText.substring (i, i + 4).getIntValue();
                if (y >= 1900 && y <= 2099)
                    out.year = y;
            }
        }

        if (title.isNotEmpty() || artist.isNotEmpty())
            out.name = (artist.isNotEmpty() && title.isNotEmpty())
                           ? artist + " - " + title
                           : (title.isNotEmpty() ? title : artist);

        float bpmTag = 0.0f;
        for (const char* k : { "bpm", "tbpm", "tempo" })
        {
            const auto v = bankMetaValue (tags, k);
            if (v.isNotEmpty() && (bpmTag = bankParseBpmText (v)) > 0.0f)
                break;
        }
        if (bpmTag <= 0.0f && comment.isNotEmpty())
            bpmTag = bankFindBpmInText (comment);
        if (bpmTag > 0.0f)
        {
            out.bpm = bpmTag;
            out.bpmConfidence = 1.0f;
            out.bpmSrc = BankEntry::srcTag;
        }

        int tagTonic = -1, tagMode = -1;
        bool hasKeyTag = false;
        for (const char* k : { "initialkey", "key", "tkey", "musicalkey" })
        {
            const auto v = bankMetaValue (tags, k);
            if (v.isNotEmpty() && bankParseKeyText (v, tagTonic, tagMode))
            {
                hasKeyTag = true;
                break;
            }
        }
        if (! hasKeyTag && comment.isNotEmpty())
            hasKeyTag = bankFindKeyInText (comment, tagTonic, tagMode, false);
        if (hasKeyTag)
        {
            out.keyTonic = tagTonic;
            out.keyMode = tagMode;
            out.keyConfidence = 1.0f;
            out.keySrc = BankEntry::srcTag;
        }

        const juce::String fileBase = file.getFileNameWithoutExtension();
        if (out.bpm <= 0.0f)
        {
            const float fb = bankFindBpmInText (fileBase);
            if (fb > 0.0f)
            {
                out.bpm = fb;
                out.bpmConfidence = 0.9f;
                out.bpmSrc = BankEntry::srcFile;
            }
        }
        if (out.keyTonic < 0)
        {
            int fTonic = -1, fMode = -1;
            if (bankFindKeyInText (fileBase, fTonic, fMode, false))
            {
                out.keyTonic = fTonic;
                out.keyMode = fMode;
                out.keyConfidence = 0.9f;
                out.keySrc = BankEntry::srcFile;
            }
        }
    }

    // v0.84: loudness de la cancion COMPLETA (LUFS integrado BS.1770 y RMS)
    // para la biblioteca: se streamea el archivo entero por el lector (sin
    // cargarlo en memoria) antes de extraer el fragmento de analisis.
    {
        const int lch = juce::jlimit (1, 2, int (reader->numChannels));
        double sumSq = 0.0;
        juce::int64 sampleCount = 0;
        float lufs = -120.0f;
        ebur128_state* state = ebur128_init (unsigned (lch),
                                             (unsigned long) std::llround (sr),
                                             int (EBUR128_MODE_I | EBUR128_MODE_HISTOGRAM));
        if (state != nullptr)
        {
            constexpr int chunk = 65536;
            juce::AudioBuffer<float> tmp (lch, chunk);
            std::vector<float> inter (size_t (chunk * lch), 0.0f);
            bool ok = true;
            for (juce::int64 pos = 0; pos < reader->lengthInSamples && ok; pos += chunk)
            {
                const int num = int (juce::jmin (juce::int64 (chunk), reader->lengthInSamples - pos));
                if (! reader->read (&tmp, 0, num, pos, true, true))
                {
                    ok = false;
                    break;
                }
                for (int c = 0; c < lch; ++c)
                    for (int i = 0; i < num; ++i)
                    {
                        const double x = double (tmp.getSample (c, i));
                        sumSq += x * x;
                        inter[size_t (i * lch + c)] = float (x);
                    }
                sampleCount += juce::int64 (num) * lch;
                if (ebur128_add_frames_float (state, inter.data(), size_t (num)) != EBUR128_SUCCESS)
                    ok = false;
            }
            double measured = -120.0;
            if (ok && ebur128_loudness_global (state, &measured) == EBUR128_SUCCESS
                && std::isfinite (measured) && measured > -119.0)
                lufs = float (measured);
            ebur128_destroy (&state);
        }
        if (lufs > -119.0f)
            out.lufsDb = lufs;
        if (sampleCount > 0)
            out.rmsDb = juce::Decibels::gainToDecibels (float (std::sqrt (sumSq / double (sampleCount))), -120.0f);
    }

    // Extracto de hasta 75 s corrido un 30 % (el centro del tema, sin intro
    // ni outro): alcanza para espectro/key/BPM sin leer temas enteros.
    const juce::int64 maxSamples = juce::int64 (sr * 75.0);
    const juce::int64 take = juce::jmin (reader->lengthInSamples, maxSamples);
    juce::int64 startPos = 0;
    if (reader->lengthInSamples > take)
        startPos = juce::int64 (double (reader->lengthInSamples - take) * 0.30);

    juce::AudioBuffer<float> buf (int (std::min (2u, reader->numChannels)), int (take));
    if (! reader->read (&buf, 0, int (take), startPos, true, true))
        return false;

    std::vector<float> mono;
    mono.resize (size_t (take));
    const int chs = buf.getNumChannels();
    for (juce::int64 i = 0; i < take; ++i)
    {
        float x = buf.getSample (0, int (i));
        if (chs > 1)
            x = 0.5f * (x + buf.getSample (1, int (i)));
        mono[size_t (i)] = x;
    }

    // ---- Espectro promedio + cromagrama (FFT 8192, solape 50 %) ----
    const int fftSize = sr >= 22050.0 ? 8192 : 4096;
    const int fftOrder = sr >= 22050.0 ? 13 : 12;
    const int hop = fftSize / 2;
    const int bins = fftSize / 2;
    juce::dsp::FFT fft (fftOrder);
    juce::dsp::WindowingFunction<float> window (size_t (fftSize), juce::dsp::WindowingFunction<float>::hann);
    std::vector<double> powerAcc (size_t (bins), 0.0);
    double chroma[12] = {};
    std::array<float, 16384> data {};
    const double binHz = sr / double (fftSize);

    for (juce::int64 pos = 0; pos + fftSize <= take; pos += hop)
    {
        data.fill (0.0f);
        float peak = 0.0f;
        for (int i = 0; i < fftSize; ++i)
        {
            const float x = mono[size_t (pos + i)];
            data[size_t (i)] = x;
            peak = juce::jmax (peak, std::abs (x));
        }
        if (peak < 1.0e-7f)
            continue;
        window.multiplyWithWindowingTable (data.data(), size_t (fftSize));
        fft.performFrequencyOnlyForwardTransform (data.data());
        for (int b = 1; b < bins; ++b)
        {
            const double mag = std::abs (double (data[size_t (b)]));
            powerAcc[size_t (b)] += mag * mag;
            const double f = double (b) * binHz;
            if (f >= 55.0 && f <= 4000.0)
                chroma[bankPitchClass (float (f))] += mag;
        }
    }

    // Bandas finas de 1/12 de octava (16 Hz a Nyquist), suavizadas.
    std::vector<float> fineCentres, fineDb;
    const double halfSemi = std::pow (2.0, 1.0 / 24.0);
    for (int i = 0; i < 140; ++i)
    {
        const double c = 16.0 * std::pow (2.0, double (i) / 12.0);
        if (c > sr * 0.5)
            break;
        double p = 0.0;
        const int b0 = juce::jmax (1, int (std::floor (c / halfSemi / binHz)));
        const int b1 = juce::jmin (bins - 1, int (std::ceil (c * halfSemi / binHz)));
        for (int b = b0; b <= b1; ++b)
            p += powerAcc[size_t (b)];
        fineCentres.push_back (float (c));
        fineDb.push_back (float (10.0 * std::log10 (p + 1.0e-12)));
    }
    {
        std::vector<float> sm = fineDb;
        static const float w[5] = { 1.0f, 2.0f, 3.0f, 2.0f, 1.0f };
        for (int i = 0; i < int (fineDb.size()); ++i)
        {
            float acc = 0.0f, ws = 0.0f;
            for (int k = -2; k <= 2; ++k)
            {
                const int idx = i + k;
                if (idx < 0 || idx >= int (fineDb.size()))
                    continue;
                acc += w[k + 2] * fineDb[size_t (idx)];
                ws += w[k + 2];
            }
            if (ws > 0.0f)
                sm[size_t (i)] = acc / ws;
        }
        fineDb.swap (sm);
    }

    double bbSum = 0.0;
    int bbCnt = 0;
    for (size_t i = 0; i < fineCentres.size(); ++i)
    {
        if (fineCentres[i] >= 100.0f && fineCentres[i] <= 10000.0f)
        {
            bbSum += std::pow (10.0, double (fineDb[i]) / 10.0);
            ++bbCnt;
        }
    }
    const float bbAvgDb = bbCnt > 0 ? float (10.0 * std::log10 (bbSum / double (bbCnt) + 1.0e-12)) : -120.0f;

    const float sqrt2 = 1.41421356f;
    for (int k = 0; k < 10; ++k)
    {
        double p = 0.0;
        for (size_t i = 0; i < fineCentres.size(); ++i)
            if (fineCentres[i] >= eqCentres[k] / sqrt2 && fineCentres[i] < eqCentres[k] * sqrt2)
                p += std::pow (10.0, double (fineDb[i]) / 10.0);
        out.octaveDb[k] = float (10.0 * std::log10 (p + 1.0e-12));
    }
    out.octaveValid = bbCnt >= 4;

    bankFindPeak (fineCentres, fineDb, 20.0f, 250.0f, out.lowPeakHz, out.lowPeakRelDb, bbAvgDb);
    bankFindPeak (fineCentres, fineDb, 3000.0f, 17000.0f, out.highPeakHz, out.highPeakRelDb, bbAvgDb);
    {
        int estTonic = -1, estMode = -1;
        float estConf = 0.0f;
        bankKeyFromChroma (chroma, estTonic, estMode, estConf);
        if (out.keyTonic < 0 && estTonic >= 0) // v0.82: solo si no vino de tag/archivo
        {
            out.keyTonic = estTonic;
            out.keyMode = estMode;
            out.keyConfidence = estConf;
            out.keySrc = BankEntry::srcEstimate;
        }
    }

    // ---- BPM: flujo espectral (FFT 2048, hop 512) + autocorrelacion ----
    {
        const int fft2 = 2048, hop2 = 512, bins2 = fft2 / 2;
        juce::dsp::FFT fftB (11);
        juce::dsp::WindowingFunction<float> win2 (size_t (fft2), juce::dsp::WindowingFunction<float>::hann);
        std::array<float, 4096> d2 {};
        std::vector<float> prevMag (size_t (bins2), 0.0f);
        std::vector<float> env;
        const double binHz2 = sr / double (fft2);
        const int binLo = juce::jmax (1, int (20.0 / binHz2));
        const int binHi = juce::jmin (bins2 - 1, int (8000.0 / binHz2));

        for (juce::int64 pos = 0; pos + fft2 <= take; pos += hop2)
        {
            d2.fill (0.0f);
            for (int i = 0; i < fft2; ++i)
                d2[size_t (i)] = mono[size_t (pos + i)];
            win2.multiplyWithWindowingTable (d2.data(), size_t (fft2));
            fftB.performFrequencyOnlyForwardTransform (d2.data());
            float flux = 0.0f;
            for (int b = binLo; b <= binHi; ++b)
            {
                const float mag = std::abs (d2[size_t (b)]);
                flux += juce::jmax (0.0f, mag - prevMag[size_t (b)]);
                prevMag[size_t (b)] = mag;
            }
            env.push_back (flux);
        }

        const double envRate = sr / double (hop2);
        const int nEnv = int (env.size());
        if (nEnv > int (envRate * 3.0))
        {
            double mean = 0.0;
            for (float v : env)
                mean += double (v);
            mean /= double (nEnv);
            for (float& v : env)
                v = float (double (v) - mean);

            const int lagMin = juce::jmax (2, int (envRate * 60.0 / 240.0));
            const int lagMax = juce::jmax (lagMin + 1, int (envRate * 60.0 / 40.0));
            const int lagCap = juce::jmin (nEnv - 1, lagMax * 2);
            std::vector<double> ac (size_t (lagCap + 1), 0.0);
            double e0 = 0.0;
            for (float v : env)
                e0 += double (v) * double (v);
            if (e0 > 0.0)
            {
                for (int lag = 0; lag <= lagCap; ++lag)
                {
                    double acc = 0.0;
                    for (int i = 0; i + lag < nEnv; ++i)
                        acc += double (env[size_t (i)]) * double (env[size_t (i + lag)]);
                    ac[size_t (lag)] = acc * double (nEnv) / (e0 * double (nEnv - lag)); // v0.84: sin sesgo hacia lags chicos
                }

                int peakLag = lagMin;
                for (int lag = lagMin; lag <= lagMax; ++lag)
                    if (ac[size_t (lag)] > ac[size_t (peakLag)])
                        peakLag = lag;

                double lagRef = double (peakLag);
                if (peakLag > 0 && peakLag + 1 <= lagCap)
                {
                    const double y0 = ac[size_t (peakLag - 1)], y1 = ac[size_t (peakLag)], y2 = ac[size_t (peakLag + 1)];
                    const double den = y0 - 2.0 * y1 + y2;
                    if (std::abs (den) > 1.0e-12)
                        lagRef += juce::jlimit (-1.0, 1.0, 0.5 * (y0 - y2) / den);
                }

                auto acAt = [&] (double lag)
                {
                    const double l = juce::jlimit (0.0, double (lagCap), lag);
                    const int lo = int (std::floor (l));
                    const int hi = juce::jmin (lagCap, lo + 1);
                    const double fr = l - double (lo);
                    return ac[size_t (lo)] * (1.0 - fr) + ac[size_t (hi)] * fr;
                };

                const double bpm0 = 60.0 * envRate / juce::jmax (1.0, lagRef);
                double bestScore = -1.0, bestBpm = 0.0, bestAc = 0.0;
                static const double mults[3] = { 0.5, 1.0, 2.0 };
                for (double m : mults)
                {
                    const double bpmC = bpm0 * m;
                    if (bpmC < 40.0 || bpmC > 240.0)
                        continue;
                    const double acC = acAt (60.0 * envRate / bpmC);
                    const double pref = (bpmC >= 65.0 && bpmC <= 180.0) ? 1.0 : 0.9;
                    const double score = acC * pref;
                    if (score > bestScore)
                    {
                        bestScore = score;
                        bestBpm = bpmC;
                        bestAc = acC;
                    }
                }
                if (bestBpm > 0.0 && out.bpm <= 0.0f) // v0.82: tag/archivo mandan
                {
                    // v0.84: refinamiento fino por rejilla de beats — la
                    // autocorrelacion con salto de 512 muestras dejaba ±0.2 BPM
                    // de error (129.2 en vez de 129.00). Se busca el periodo
                    // (±3 %) cuya rejilla (fase optimizada) maximiza el flujo.
                    {
                        const double period0 = 60.0 * envRate / bestBpm;
                        double bestComb = -1.0, bestPeriod = period0;
                        for (double period = period0 * 0.97; period <= period0 * 1.03; period += period0 * 0.0005)
                        {
                            const int nBeats = int (double (nEnv) / period);
                            if (nBeats < 8)
                                continue;
                            for (int ph = 0; ph < 16; ++ph)
                            {
                                const double phase = period * double (ph) / 16.0;
                                double score = 0.0;
                                for (int b = 0; b < nBeats; ++b)
                                {
                                    const double t = phase + double (b) * period;
                                    const int ti = int (t);
                                    if (ti < 0 || ti + 1 >= nEnv)
                                        continue;
                                    const double fr = t - double (ti);
                                    score += double (env[size_t (ti)]) * (1.0 - fr)
                                           + double (env[size_t (ti + 1)]) * fr;
                                }
                                score /= double (nBeats);
                                if (score > bestComb)
                                {
                                    bestComb = score;
                                    bestPeriod = period;
                                }
                            }
                        }
                        if (bestComb > 0.0)
                            bestBpm = 60.0 * envRate / bestPeriod;
                    }
                    out.bpm = float (bestBpm);
                    out.bpmConfidence = juce::jlimit (0.0f, 1.0f, float (bestAc) * 1.6f);
                    out.bpmSrc = BankEntry::srcEstimate;
                }
            }
        }
    }

    return out.octaveValid || out.lowPeakHz > 0.0f || out.keyTonic >= 0;
}

bool SpectrumEditor::buildMixProfile (BankEntry& mix) const
{
    mix = BankEntry();
    mix.name = "Mezcla";

    std::vector<float> centres, values;
    const auto& rtaCentres = rtaLive.getBandCentersHz();
    if (tonalValidBands > 0 && tonalBandCount >= 8 && ! rtaCentres.empty())
    {
        const int n = std::min ({ 512, tonalBandCount, int (rtaCentres.size()) });
        for (int i = 0; i < n; ++i)
        {
            centres.push_back (rtaCentres[size_t (i)]);
            values.push_back (tonalMixP50[size_t (i)]);
        }
    }
    else if (shouldUseRta() && int (bandSmoothed.size()) >= 8 && ! rtaCentres.empty())
    {
        const int n = std::min ({ 512, int (rtaCentres.size()), int (bandSmoothed.size()) });
        for (int i = 0; i < n; ++i)
        {
            centres.push_back (rtaCentres[size_t (i)]);
            values.push_back (bandSmoothed[size_t (i)]);
        }
    }
    else
    {
        return false;
    }

    const float sqrt2 = 1.41421356f;
    int validOct = 0;
    for (int k = 0; k < 10; ++k)
    {
        double p = 0.0;
        int cnt = 0;
        for (size_t i = 0; i < centres.size(); ++i)
        {
            if (centres[i] >= eqCentres[k] / sqrt2 && centres[i] < eqCentres[k] * sqrt2
                && values[i] > -100.0f)
            {
                p += std::pow (10.0, double (values[i]) / 10.0);
                ++cnt;
            }
        }
        mix.octaveDb[k] = float (10.0 * std::log10 (p + 1.0e-12));
        if (cnt >= 1 && p > 0.0)
            ++validOct;
    }
    mix.octaveValid = validOct >= 5;

    double bbSum = 0.0;
    int bbCnt = 0;
    for (size_t i = 0; i < centres.size(); ++i)
    {
        if (centres[i] >= 100.0f && centres[i] <= 10000.0f && values[i] > -100.0f)
        {
            bbSum += std::pow (10.0, double (values[i]) / 10.0);
            ++bbCnt;
        }
    }
    const float bbAvgDb = bbCnt > 0 ? float (10.0 * std::log10 (bbSum / double (bbCnt) + 1.0e-12)) : -120.0f;

    std::vector<float> smoothed = values;
    for (int pass = 0; pass < 2; ++pass)
    {
        std::vector<float> sm = smoothed;
        for (int i = 0; i < int (smoothed.size()); ++i)
        {
            float acc = smoothed[size_t (i)] * 2.0f;
            float ws = 2.0f;
            if (i > 0) { acc += smoothed[size_t (i - 1)]; ws += 1.0f; }
            if (i + 1 < int (smoothed.size())) { acc += smoothed[size_t (i + 1)]; ws += 1.0f; }
            sm[size_t (i)] = acc / ws;
        }
        smoothed.swap (sm);
    }

    bankFindPeak (centres, smoothed, 20.0f, 250.0f, mix.lowPeakHz, mix.lowPeakRelDb, bbAvgDb);
    bankFindPeak (centres, smoothed, 3000.0f, 17000.0f, mix.highPeakHz, mix.highPeakRelDb, bbAvgDb);

    double chroma[12] = {};
    for (size_t i = 0; i < centres.size(); ++i)
    {
        if (centres[i] >= 55.0f && centres[i] <= 4000.0f && values[i] > -100.0f)
            chroma[bankPitchClass (centres[i])] += std::pow (10.0, double (values[i]) / 10.0);
    }
    bankKeyFromChroma (chroma, mix.keyTonic, mix.keyMode, mix.keyConfidence);

    mix.bpm = float (processor.hostBpm());
    return mix.octaveValid || mix.lowPeakHz > 0.0f;
}
//==============================================================================
// v0.84: metadatos de presets (PresetMeta.json junto a ReferenceBank.json).
// Se llenan adjuntando un audio una vez en la Biblioteca de presets y quedan
// guardados sin necesidad del archivo original.
// ---- Fase 1a stems: banco portable por hash de contenido + multitracks ----
juce::File SpectrumEditor::stemBankRoot() const
{
    return getUltimateReferenceDataDir().getChildFile ("StemBank");
}

juce::String SpectrumEditor::stemKeyForFile (const juce::File& f) const
{
    // FNV-1a 64 sobre el tamano + primer/ultimo 1 MB: clave de contenido
    // estable entre PCs sin leer el archivo entero.
    const juce::int64 total = f.getSize();
    if (total <= 0)
        return juce::String();
    juce::FileInputStream in (f);
    if (! in.setPosition (0))
        return juce::String();
    unsigned long long h = 1469598103934665603ull;
    auto mix = [&h] (const void* ptr, size_t n)
    {
        const auto* b = static_cast<const unsigned char*> (ptr);
        for (size_t i = 0; i < n; ++i)
        {
            h ^= b[i];
            h *= 1099511628211ull;
        }
    };
    std::vector<char> buf (1024 * 1024);
    auto readChunk = [&] (juce::int64 pos, juce::int64 len)
    {
        in.setPosition (pos);
        juce::int64 left = len;
        while (left > 0)
        {
            const int got = in.read (buf.data(), int (std::min<juce::int64> (left, juce::int64 (buf.size()))));
            if (got <= 0)
                break;
            mix (buf.data(), size_t (got));
            left -= got;
        }
    };
    readChunk (0, std::min<juce::int64> (total, 1 << 20));
    if (total > (1 << 20))
        readChunk (total - (1 << 20), 1 << 20);
    {
        unsigned char tb[8];
        for (int i = 0; i < 8; ++i)
            tb[i] = static_cast<unsigned char> ((total >> (8 * i)) & 0xff);
        mix (tb, sizeof (tb));
    }
    return juce::String::formatted ("%016llx", h);
}

juce::String SpectrumEditor::currentStemKey()
{
    const int idx = processor.activeReferenceIndex();
    if (idx < 0)
        return juce::String();
    const juce::String path = processor.referencePath (idx);
    if (path.isEmpty())
        return juce::String();
    if (path == stemAudPath && stemKeyCache.isNotEmpty())
        return stemKeyCache;
    stemAudPath = path;
    stemKeyCache = stemKeyForFile (juce::File (path));
    return stemKeyCache;
}

void SpectrumEditor::loadStemBankIndex()
{
    stemBank.clear();
    loadBankCustomGenres(); // v0.84: vocabulario de generos (genres.json)
    const auto file = stemBankRoot().getChildFile ("index.json");
    if (! file.existsAsFile())
        return;
    if (auto parsed = juce::JSON::parse (file.loadFileAsString()))
        if (auto* arr = parsed.getArray())
            for (const auto& item : *arr)
                if (auto* obj = item.getDynamicObject())
                {
                    StemBankEntry e;
                    e.key = obj->getProperty ("key");
                    e.name = obj->getProperty ("name");
                    e.origin = obj->getProperty ("origin");
                    { const double offD = obj->getProperty ("offset"); e.offsetSamples = juce::int64 (offD); }
                    { const bool al = obj->getProperty ("aligned"); e.aligned = al; }
                    e.refPath = obj->getProperty ("ref").toString(); // v0.84: banco explorable
                    e.genre = obj->getProperty ("genre").toString(); // v0.84
                    if (auto* st = obj->getProperty ("stems").getArray())
                        for (const auto& s : *st)
                            if (auto* so = s.getDynamicObject())
                                e.stems.push_back ({ so->getProperty ("role").toString(),
                                                       so->getProperty ("file").toString(),
                                                       so->getProperty ("label").toString() }); // v0.84: nombre editable
                    if (e.key.isNotEmpty())
                        stemBank.push_back (std::move (e));
                }
}

void SpectrumEditor::saveStemBankIndex()
{
    juce::Array<juce::var> arr;
    for (const auto& e : stemBank)
    {
        juce::Array<juce::var> st;
        for (const auto& s : e.stems)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("role", s.role);
            o->setProperty ("file", s.file);
            o->setProperty ("label", s.label); // v0.84: nombre editable
            st.add (juce::var (o));
        }
        auto* o = new juce::DynamicObject();
        o->setProperty ("key", e.key);
        o->setProperty ("name", e.name);
        o->setProperty ("origin", e.origin);
        o->setProperty ("offset", double (e.offsetSamples)); // Fase 1a.1
        o->setProperty ("aligned", e.aligned);
        o->setProperty ("ref", e.refPath); // v0.84
        o->setProperty ("genre", e.genre); // v0.84
        o->setProperty ("stems", st);
        arr.add (juce::var (o));
    }
    const auto file = stemBankRoot().getChildFile ("index.json");
    file.getParentDirectory().createDirectory();
    file.replaceWithText (juce::JSON::toString (juce::var (arr), true));
}

SpectrumEditor::StemBankEntry* SpectrumEditor::stemBankEntryForKey (const juce::String& key)
{
    for (auto& e : stemBank)
        if (e.key == key)
            return &e;
    return nullptr;
}

juce::String SpectrumEditor::stemRoleForName (const juce::String& fileName)
{
    const juce::String n = fileName.toLowerCase();
    auto has = [&n] (const char* w) { return n.contains (w); };
    if (has ("kick") || has ("snare") || has ("hat") || has ("perc") || has ("drum") || has ("tom") || has ("clap"))
        return "drums";
    if (has ("bass") || has ("sub"))
        return "bass";
    if (has ("vocal") || has ("vox") || has ("voice") || has ("lead"))
        return "vocals";
    if (has ("guitar") || has ("piano") || has ("keys") || has ("synth") || has ("pad")
        || has ("string") || has ("brass") || has ("other") || has ("music"))
        return "other";
    if (has ("mix") || has ("master") || has ("full"))
        return "mix";
    return juce::File (fileName).getFileNameWithoutExtension();
}

void SpectrumEditor::stemDebugLog (const juce::String& msg) const
{
    const auto f = getUltimateReferenceDataDir().getChildFile ("StemDebug.log");
    f.getParentDirectory().createDirectory();
    std::ofstream out (f.getFullPathName().toStdString(), std::ios::app);
    if (! out.is_open())
        return;
    out << juce::Time::getCurrentTime().formatted ("%H:%M:%S").toStdString()
        << " " << msg.toStdString() << "\n";
    out.flush();
}

// Fase 1a.1 v2: desplazamiento (samples de la referencia) a aplicar a los
// stems para que coincidan con el mix: pos_mix = pos_stem + offset. El mix
// se decodifica UNA sola vez en forma secuencial a mono (sin seeks ni
// lecturas aleatorias). Grueso por primer audio sobre -50 dB relativos;
// refino por correlacion normalizada (paso 16 + fino sample a sample).
juce::int64 SpectrumEditor::computeStemAlignmentOffset (const juce::File& refFile) const
{
    using i64 = juce::int64;
    stemDebugLog ("compute: start ref=" + refFile.getFileName());
    if (stemAudBuffers.empty() || ! refFile.existsAsFile())
        return 0;

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (refFile));
    if (reader == nullptr || reader->numChannels <= 0 || reader->sampleRate <= 0)
    {
        stemDebugLog ("compute: no reader");
        return 0;
    }
    const i64 sr = i64 (std::lround (reader->sampleRate));
    const i64 refLen = reader->lengthInSamples;
    stemDebugLog (juce::String::formatted ("compute: sr=%lld refLen=%lld ch=%d",
                                           (long long) sr, (long long) refLen, int (reader->numChannels)));
    if (sr <= 0 || refLen <= 0 || refLen > (i64 (1) << 27))
        return 0;

    std::vector<float> refMono;
    {
        const int chUse = juce::jmin (2, int (reader->numChannels));
        juce::AudioBuffer<float> tmp (chUse, int (refLen));
        if (! reader->read (&tmp, 0, int (refLen), 0, true, true))
        {
            stemDebugLog ("compute: ref read failed");
            return 0;
        }
        refMono.assign (size_t (refLen), 0.0f);
        const float* pl = tmp.getReadPointer (0);
        const float* pr = chUse > 1 ? tmp.getReadPointer (1) : pl;
        for (i64 i = 0; i < refLen; ++i)
            refMono[size_t (i)] = 0.5f * (pl[i] + pr[i]);
    }
    stemDebugLog ("compute: ref decoded");

    double peakRef = 0.0;
    for (float v : refMono)
        peakRef = std::max (peakRef, double (std::abs (v)));
    if (peakRef <= 0.0)
        return 0;
    const float thrRef = float (peakRef * 0.0031623); // -50 dB relativos al pico
    i64 firstRef = -1;
    for (i64 i = 0; i < refLen; ++i)
        if (std::abs (refMono[size_t (i)]) > thrRef)
        {
            firstRef = i;
            break;
        }
    if (firstRef < 0)
        return 0;

    std::vector<const float*> ch0;
    std::vector<i64> lens;
    i64 stemLen = 0;
    for (const auto& buf : stemAudBuffers)
    {
        ch0.push_back (buf->getReadPointer (0));
        lens.push_back (i64 (buf->getNumSamples()));
        stemLen = std::max (stemLen, lens.back());
    }
    if (stemLen <= 0)
        return 0;
    auto stemSumAt = [&ch0, &lens] (i64 i) -> float
    {
        double s = 0.0;
        for (size_t j = 0; j < ch0.size(); ++j)
            if (i < lens[j])
                s += double (ch0[j][size_t (i)]);
        return float (s);
    };

    double peakStem = 0.0;
    for (i64 i = 0; i < stemLen; ++i)
        peakStem = std::max (peakStem, double (std::abs (stemSumAt (i))));
    if (peakStem <= 0.0)
        return 0;
    const float thrStem = float (peakStem * 0.0031623);
    i64 firstStem = -1;
    for (i64 i = 0; i < stemLen; ++i)
        if (std::abs (stemSumAt (i)) > thrStem)
        {
            firstStem = i;
            break;
        }
    if (firstStem < 0)
        return 0;

    const i64 approx = firstRef - firstStem;
    stemDebugLog (juce::String::formatted ("compute: firstRef=%lld firstStem=%lld approx=%lld",
                                           (long long) firstRef, (long long) firstStem, (long long) approx));

    i64 segStart = firstStem + 2 * sr;
    if (segStart + 2 * sr > stemLen)
        segStart = firstStem;
    segStart &= ~i64 (15);
    const i64 segLen = std::min (6 * sr, stemLen - segStart);
    if (segLen < sr)
        return approx;

    std::vector<float> stemSeg;
    stemSeg.assign (size_t (segLen), 0.0f);
    for (i64 i = 0; i < segLen; ++i)
        stemSeg[size_t (i)] = stemSumAt (segStart + i);

    const i64 searchHalf = sr; // +-1 s alrededor del offset grueso
    i64 winStart = segStart + approx - searchHalf;
    winStart = juce::jlimit<i64> (0, std::max<i64> (0, refLen - 1), winStart);
    winStart &= ~i64 (15);
    const i64 winLen = std::min (segLen + 2 * searchHalf + 64, refLen - winStart);
    stemDebugLog (juce::String::formatted ("compute: segStart=%lld segLen=%lld winStart=%lld winLen=%lld",
                                           (long long) segStart, (long long) segLen,
                                           (long long) winStart, (long long) winLen));
    if (winLen <= segLen)
        return approx;
    const float* refBase = refMono.data() + size_t (winStart);

    const i64 D = 16;
    const size_t segDec = size_t (segLen / D);
    if (segDec < 64)
        return approx;
    std::vector<float> sd, rd;
    sd.assign (segDec, 0.0f);
    rd.assign (size_t (winLen / D), 0.0f);
    for (size_t j = 0; j < segDec; ++j)
    {
        float a = 0.0f;
        for (i64 k = 0; k < D; ++k)
            a += stemSeg[j * size_t (D) + size_t (k)];
        sd[j] = a * (1.0f / float (D));
    }
    for (size_t j = 0; j < rd.size(); ++j)
    {
        float a = 0.0f;
        for (i64 k = 0; k < D; ++k)
            a += refBase[j * size_t (D) + size_t (k)];
        rd[j] = a * (1.0f / float (D));
    }
    std::vector<double> preRd (rd.size() + 1, 0.0);
    for (size_t j = 0; j < rd.size(); ++j)
        preRd[j + 1] = preRd[j] + double (rd[j]) * double (rd[j]);
    double energySd = 0.0;
    for (float v : sd)
        energySd += double (v) * double (v);
    if (energySd <= 0.0)
        return approx;

    double bestScore = -2.0;
    i64 bestLag = approx;
    const i64 lagBegin = ((approx - searchHalf) / D) * D;
    const i64 lagEnd = lagBegin + (2 * searchHalf / D + 1) * D;
    for (i64 lag = lagBegin; lag <= lagEnd; lag += D)
    {
        const i64 rs = segStart + lag - winStart;
        if (rs < 0)
            continue;
        const size_t rdi = size_t (rs / D);
        if (rdi + segDec > rd.size())
            continue;
        double dot = 0.0;
        for (size_t j = 0; j < segDec; ++j)
            dot += double (sd[j]) * double (rd[rdi + j]);
        const double refE = preRd[rdi + segDec] - preRd[rdi];
        if (refE <= 0.0)
            continue;
        const double score = dot / std::sqrt (refE * energySd);
        if (score > bestScore)
        {
            bestScore = score;
            bestLag = lag;
        }
    }
    stemDebugLog (juce::String::formatted ("compute: coarse best=%lld score=%.3f",
                                           (long long) bestLag, bestScore));
    if (bestScore <= 0.0)
        return approx;

    std::vector<double> preF (size_t (winLen) + 1, 0.0);
    for (i64 j = 0; j < winLen; ++j)
        preF[size_t (j) + 1] = preF[size_t (j)] + double (refBase[size_t (j)]) * double (refBase[size_t (j)]);
    double energySeg = 0.0;
    for (float v : stemSeg)
        energySeg += double (v) * double (v);
    if (energySeg <= 0.0)
        return bestLag;
    double bestFineScore = -2.0;
    i64 bestFineLag = bestLag;
    for (i64 lag = bestLag - (D - 1); lag <= bestLag + (D - 1); ++lag)
    {
        const i64 rs = segStart + lag - winStart;
        if (rs < 0 || rs + segLen > winLen)
            continue;
        double dot = 0.0;
        for (i64 i = 0; i < segLen; ++i)
            dot += double (stemSeg[size_t (i)]) * double (refBase[size_t (rs + i)]);
        const double refE = preF[size_t (rs + segLen)] - preF[size_t (rs)];
        if (refE <= 0.0)
            continue;
        const double score = dot / std::sqrt (refE * energySeg);
        if (score > bestFineScore)
        {
            bestFineScore = score;
            bestFineLag = lag;
        }
    }
    const i64 result = bestFineScore > 0.0 ? bestFineLag : bestLag;
    stemDebugLog (juce::String::formatted ("compute: fine best=%lld score=%.3f result=%lld",
                                           (long long) bestFineLag, bestFineScore, (long long) result));
    return result;
}

void SpectrumEditor::loadStemEntryAudio (const StemBankEntry& entry)
{
    stemDebugLog ("loadEntry: key=" + entry.key + " stems=" + juce::String (int (entry.stems.size())));
    stemAudBuffers.clear();
    stemAudLabels.clear(); stemAudEntryIdx.clear(); // v0.84
    stemAudGains.clear();
    stemSoloStates.clear();
    stemAudOffset = entry.offsetSamples; // Fase 1a.1
    const auto dir = stemBankRoot().getChildFile (entry.key);
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    for (int si = 0; si < int (entry.stems.size()); ++si)
    {
        const auto& s = entry.stems[size_t (si)];
        const juce::File f = dir.getChildFile (s.file);
        if (! f.existsAsFile())
            continue;
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
        if (reader == nullptr || reader->numChannels <= 0)
            continue;
        const int len = int (reader->lengthInSamples);
        auto buf = std::make_unique<juce::AudioBuffer<float>> (2, len);
        if (reader->numChannels > 1)
        {
            if (! reader->read (buf.get(), 0, len, 0, true, true))
                continue;
        }
        else
        {
            juce::AudioBuffer<float> tmp (1, len); // mono: duplicar recien al buffer final
            if (! reader->read (&tmp, 0, len, 0, true, true))
                continue;
            buf->copyFrom (0, 0, tmp, 0, 0, len);
            buf->copyFrom (1, 0, tmp, 0, 0, len);
        }
        stemAudBuffers.push_back (std::move (buf));
        stemDebugLog ("  loaded " + s.file + " len=" + juce::String (len));
        stemAudLabels.push_back (s.label.isNotEmpty() ? s.label : s.role); // v0.84: nombre editable
        stemAudEntryIdx.push_back (si); // v0.84
        stemAudGains.push_back (1.0f);
    }
    stemSoloStates.assign (stemAudBuffers.size(), 0); // Fase 1b+: solo multiple, arranca vacio
}

void SpectrumEditor::renameStemLabel (int audIdx, const juce::String& newName)
{
    if (! juce::isPositiveAndBelow (audIdx, int (stemAudLabels.size()))
        || audIdx >= int (stemAudEntryIdx.size()))
        return;
    const int si = stemAudEntryIdx[size_t (audIdx)];
    auto* e = stemBankEntryForKey (stemAudKey);
    if (e == nullptr || ! juce::isPositiveAndBelow (si, int (e->stems.size())))
        return;
    juce::String shown = newName.trim();
    e->stems[size_t (si)].label = shown; // vacio = vuelve al nombre original (role)
    if (shown.isEmpty())
        shown = e->stems[size_t (si)].role;
    saveStemBankIndex();
    stemAudLabels[size_t (audIdx)] = shown;
    stemDebugLog ("renameStem: fila=" + juce::String (audIdx) + " -> " + shown);
    if (stemPopup)
    {
        stemPopup->labels = stemAudLabels;
        if (audIdx < int (stemPopup->nameBtns.size()) && stemPopup->nameBtns[size_t (audIdx)] != nullptr)
            stemPopup->nameBtns[size_t (audIdx)]->setButtonText (shown);
    }
}

void SpectrumEditor::rebuildStemAuditionMix()
{
    if (stemAudBuffers.empty() || stemAudKey.isEmpty())
    {
        processor.clearStemAudition();
        return;
    }
    // Fase 1a.1: la mezcla nace con el largo de la referencia activa y cada
    // stem se coloca desplazado por stemAudOffset (recorte/relleno con
    // silencio en los bordes). Con offset 0 y stems alineados el resultado
    // es identico a la Fase 1a (mismas muestras, mismo orden de suma).
    using i64 = juce::int64;
    i64 targetLen64 = processor.referenceLengthSamples();
    i64 longest = 0;
    for (const auto& b : stemAudBuffers)
        longest = std::max (longest, i64 (b->getNumSamples()));
    if (targetLen64 <= 0)
        targetLen64 = longest + std::max<i64> (0, stemAudOffset);
    auto mixBuf = std::make_shared<juce::AudioBuffer<float>> (2, int (targetLen64));
    const bool anySolo = std::any_of (stemSoloStates.begin(), stemSoloStates.end(),
                                      [] (char c) { return c != 0; }); // Fase 1b+: solo multiple
    for (int i = 0; i < int (stemAudBuffers.size()); ++i)
    {
        if (anySolo && (i >= int (stemSoloStates.size()) || stemSoloStates[size_t (i)] == 0))
            continue;
        const float g = anySolo ? 1.0f : stemAudGains[size_t (i)];
        if (g <= 0.0f)
            continue;
        const auto& src = *stemAudBuffers[size_t (i)];
        const i64 srcLen = i64 (src.getNumSamples());
        i64 dstStart = stemAudOffset, srcStart = 0;
        if (stemAudOffset < 0)
        {
            srcStart = -stemAudOffset;
            dstStart = 0;
        }
        const i64 count = std::min (srcLen - srcStart, targetLen64 - dstStart);
        if (count <= 0)
            continue;
        if (g == 1.0f)
        {
            // Fast path (ganancia 1, el caso normal): sumar directo desde el
            // stem, sin la copia temporal por stem de la version anterior.
            mixBuf->addFrom (0, int (dstStart), src, 0, int (srcStart), int (count));
            mixBuf->addFrom (1, int (dstStart), src, 1, int (srcStart), int (count));
        }
        else
        {
            juce::AudioBuffer<float> region (2, int (count));
            region.copyFrom (0, 0, src, 0, int (srcStart), int (count));
            region.copyFrom (1, 0, src, 1, int (srcStart), int (count));
            region.applyGain (g);
            mixBuf->addFrom (0, int (dstStart), region, 0, 0, int (count));
            mixBuf->addFrom (1, int (dstStart), region, 1, 0, int (count));
        }
    }
    processor.setStemAuditionBuffer (mixBuf);
}

// Fase 1b+ ajuste fino sin congelar la UI: cada nudge/slider solo cambia el
// offset en memoria y el label (barato). La reconstruccion de la mezcla
// (buffer completo), el guardado del indice y el log ocurren una vez por
// rafaga, en commitPendingStemOffset() (debounce 150 ms desde el timer, o al
// soltar el slider). Antes cada click reconstruia todo en el hilo de UI.
void SpectrumEditor::applyStemOffsetDelta (juce::int64 delta)
{
    if (delta == 0 || stemAudBuffers.empty())
        return;
    if (! processor.stemAuditionActive())
        stemOffsetAuditionWanted = true; // al confirmar encendemos la audicion para poder escucharlo
    stemAudOffset += delta;
    if (auto* e = stemBankEntryForKey (stemAudKey))
    {
        e->offsetSamples = stemAudOffset;
        e->aligned = true;
    }
    stemOffsetPending = true;
    stemOffsetLastChangeMs = juce::int64 (juce::Time::getMillisecondCounter());
    if (stemPopup)
    {
        stemPopup->offsetSamples = stemAudOffset;
        stemPopup->sampleRate = processor.referenceSampleRate();
        stemPopup->updateOffsetDisplay();
    }
}

void SpectrumEditor::applyStemOffsetSeconds (double seconds)
{
    const double srNow = processor.referenceSampleRate();
    const double srUse = srNow > 0.0 ? srNow : 44100.0;
    const juce::int64 target = juce::int64 (std::llround (seconds * srUse));
    applyStemOffsetDelta (target - stemAudOffset);
}

void SpectrumEditor::commitPendingStemOffset()
{
    if (! stemOffsetPending)
        return;
    stemOffsetPending = false;
    const bool shouldAudition = processor.stemAuditionActive() || stemOffsetAuditionWanted;
    stemOffsetAuditionWanted = false;
    saveStemBankIndex();
    stemDebugLog ("nudge: offset=" + juce::String ((double) stemAudOffset));
    if (shouldAudition)
        rebuildStemAuditionMix();
    if (stemPopup)
    {
        stemPopup->offsetSamples = stemAudOffset;
        stemPopup->sampleRate = processor.referenceSampleRate();
        stemPopup->masterOn = processor.stemAuditionActive();
        topStemsButton.setButtonText (stemPopup->masterOn ? juce::String ("Stems ON") : juce::String ("Stems")); // v0.84
        if (! stemPopup->offsetSliderDragging)
            refreshStemPopup(); // repinta master/origen confirmados (una vez por rafaga)
        else
            stemPopup->updateOffsetDisplay();
    }
}

void SpectrumEditor::clearStemAuditionState()
{
    stemAudBuffers.clear();
    stemAudLabels.clear(); stemAudEntryIdx.clear(); // v0.84
    stemAudGains.clear();
    stemSoloStates.clear();
    stemAudOffset = 0;
    stemAudKey.clear();
    processor.clearStemAudition();
}


//==============================================================================
// v0.84: preview de stems sueltos del Banco + editar/borrar del Banco.
// La preview decodifica el WAV (remuestreado a la SR del host si hace falta)
// y el procesador la reproduce reescribiendo la salida SOLO mientras esta
// activa (inactivo: passthrough bit-identico, el motor de medicion no toca).

static std::shared_ptr<juce::AudioBuffer<float>> decodeBankPreviewBuffer (const juce::File& file,
                                                                           double hostSR)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples < 2 || reader->numChannels <= 0
        || reader->sampleRate <= 0 || reader->lengthInSamples > juce::int64 (hostSR * 1800.0))
        return nullptr;

    const int ch = juce::jlimit (1, 2, int (reader->numChannels));
    const int len = int (reader->lengthInSamples);
    juce::AudioBuffer<float> decoded (ch, len);
    if (! reader->read (&decoded, 0, len, 0, true, true))
        return nullptr;

    if (hostSR <= 0.0 || juce::approximatelyEqual (reader->sampleRate, hostSR))
        return std::make_shared<juce::AudioBuffer<float>> (std::move (decoded));

    juce::MemoryAudioSource mem (decoded, false, false);
    juce::ResamplingAudioSource resampler (&mem, false, ch);
    resampler.setResamplingRatio (reader->sampleRate / hostSR);
    resampler.prepareToPlay (8192, hostSR);
    const int outLen = int (std::llround (double (len) * hostSR / reader->sampleRate));
    juce::AudioBuffer<float> out (ch, outLen + 8192);
    int filled = 0;
    while (filled < outLen + 8192)
    {
        const int block = juce::jmin (8192, outLen + 8192 - filled);
        juce::AudioSourceChannelInfo info (&out, filled, block);
        resampler.getNextAudioBlock (info);
        filled += block;
    }
    resampler.releaseResources();
    if (outLen > 2)
        out.setSize (ch, outLen);
    return std::make_shared<juce::AudioBuffer<float>> (std::move (out));
}

static std::vector<float> decodeBankPeaks (const juce::File& file)
{
    std::vector<float> peaks;
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples < 2 || reader->numChannels <= 0)
        return peaks;

    constexpr int cols = 320;
    peaks.assign (size_t (cols), 0.0f);
    const int lch = juce::jlimit (1, 2, int (reader->numChannels));
    juce::AudioBuffer<float> tmp (lch, 65536);
    const juce::int64 total = reader->lengthInSamples;
    float peakMax = 0.0f;
    for (juce::int64 pos = 0; pos < total; pos += 65536)
    {
        const int num = int (juce::jmin (juce::int64 (65536), total - pos));
        if (! reader->read (&tmp, 0, num, pos, true, true))
            break;
        for (int i = 0; i < num; ++i)
        {
            float m = 0.0f;
            for (int c = 0; c < lch; ++c)
                m = juce::jmax (m, std::fabs (tmp.getSample (c, i)));
            const int col = juce::jmin (cols - 1,
                                        int (double (pos + i) * double (cols) / double (total)));
            if (m > peaks[size_t (col)])
                peaks[size_t (col)] = m;
            peakMax = juce::jmax (peakMax, m);
        }
    }
    if (peakMax > 0.0f)
        for (auto& p : peaks)
            p /= peakMax;
    return peaks;
}

bool SpectrumEditor::toggleBankPreview (const juce::File& file)
{
    const double hostSR = processor.getSampleRate() > 0.0 ? processor.getSampleRate() : 44100.0;
    const juce::String path = file.getFullPathName();
    const bool sameBuffer = path == bankPreviewPath && processor.getPreviewLengthSamples() > 0
                         && std::fabs (bankPreviewHostSR - hostSR) < 1.0;
    if (sameBuffer)
    {
        if (processor.previewActive())
        {
            processor.setPreviewActive (false);
            return false;
        }
        if (processor.getPreviewPositionSamples() >= processor.getPreviewLengthSamples())
            processor.setPreviewPositionSamples (0);
        processor.setPreviewActive (true);
        return true;
    }

    auto buf = decodeBankPreviewBuffer (file, hostSR);
    if (buf == nullptr)
    {
        stemDebugLog ("bank preview: no se pudo decodificar " + path);
        return false;
    }
    bankPreviewPath = path;
    bankPreviewHostSR = hostSR;
    processor.setPreviewBuffer (buf);
    stemDebugLog ("bank preview: " + file.getFileName() + " @hostSR " + juce::String (hostSR));
    return true;
}

bool SpectrumEditor::seekBankPreview (const juce::File& file, double fraction)
{
    const double hostSR = processor.getSampleRate() > 0.0 ? processor.getSampleRate() : 44100.0;
    const juce::String path = file.getFullPathName();
    const bool sameBuffer = path == bankPreviewPath && processor.getPreviewLengthSamples() > 0
                         && std::fabs (bankPreviewHostSR - hostSR) < 1.0;
    if (! sameBuffer)
    {
        auto buf = decodeBankPreviewBuffer (file, hostSR);
        if (buf == nullptr)
        {
            stemDebugLog ("bank preview: no se pudo decodificar " + path);
            return false;
        }
        bankPreviewPath = path;
        bankPreviewHostSR = hostSR;
        processor.setPreviewBuffer (buf);
    }
    const juce::int64 len = processor.getPreviewLengthSamples();
    if (len <= 0)
        return false;
    processor.setPreviewPositionSamples (juce::int64 (juce::jlimit (0.0, 1.0, fraction) * double (len)));
    processor.setPreviewActive (true);
    return true;
}

void SpectrumEditor::stopBankPreview()
{
    processor.clearPreview();
    bankPreviewPath.clear();
    bankPreviewHostSR = 0.0;
    if (stemPopup)
        stemPopup->resetBankPreviewDisplay();
}

double SpectrumEditor::bankPreviewFraction() const
{
    const juce::int64 len = processor.getPreviewLengthSamples();
    if (len <= 0)
        return 0.0;
    return juce::jlimit (0.0, 1.0, double (processor.getPreviewPositionSamples()) / double (len));
}


//==============================================================================
// v0.84: comparar contra un elemento suelto del Banco (sin cargar la cancion
// ni ocupar una ranura) + generos agregables del filtro (genres.json).

bool SpectrumEditor::toggleBankCompare (const juce::File& file, const juce::String& displayName)
{
    const juce::String path = file.getFullPathName();
    if (path == bankComparePath && processor.standaloneReferenceActive())
    {
        stopBankCompare();
        return false;
    }

    juce::String err;
    if (! processor.setStandaloneReferenceFromFile (file, displayName, err))
    {
        stemDebugLog ("bank compare: error " + err + " (" + path + ")");
        status.setText (scUtf8 ("Banco: no se pudo comparar: ") + err,
                        juce::dontSendNotification);
        return false;
    }
    bankComparePath = path;
    clearStemAuditionState(); // la mezcla de stems cargada ya no aplica a esta referencia suelta
    stemDebugLog ("bank compare: ON " + displayName + " <- " + path);
    status.setText (scUtf8 ("Comparando con: ") + displayName
                        + scUtf8 (" (elemento del banco, sin cargar la cancion)"),
                    juce::dontSendNotification);
    rebuildReferenceSelector();
    referencePanel.refreshFromProcessor();
    refreshStemPopup();
    return true;
}

void SpectrumEditor::stopBankCompare()
{
    const bool wasActive = processor.standaloneReferenceActive();
    bankComparePath.clear();
    if (stemPopup)
        stemPopup->resetBankCompareDisplay();
    if (! wasActive)
        return;
    processor.clearStandaloneReference();
    rebuildReferenceSelector();
    referencePanel.refreshFromProcessor();
    stemDebugLog ("bank compare: OFF (restaurada la referencia anterior)");
}

void SpectrumEditor::loadBankCustomGenres()
{
    bankCustomGenres.clear();
    const auto file = stemBankRoot().getChildFile ("genres.json");
    if (! file.existsAsFile())
        return;
    if (auto parsed = juce::JSON::parse (file.loadFileAsString()))
        if (auto* arr = parsed.getArray())
            for (const auto& item : *arr)
            {
                const juce::String g = item.toString().trim();
                if (g.isNotEmpty())
                    bankCustomGenres.add (g);
            }
}

void SpectrumEditor::saveBankCustomGenres()
{
    juce::Array<juce::var> arr;
    for (auto& g : bankCustomGenres)
        arr.add (juce::var (g));
    const auto file = stemBankRoot().getChildFile ("genres.json");
    file.getParentDirectory().createDirectory();
    file.replaceWithText (juce::JSON::toString (juce::var (arr), true));
}

void SpectrumEditor::addBankCustomGenre()
{
    auto* dialog = new juce::AlertWindow (scUtf8 ("Banco de stems - agregar genero"),
                                          scUtf8 ("El genero queda en el filtro (aunque todavia no haya "
                                                  "canciones con ese genero). Despues se lo podes asignar "
                                                  "a una cancion con el lapiz."),
                                          juce::AlertWindow::QuestionIcon);
    dialog->addTextEditor ("genre", juce::String(), scUtf8 ("Genero"));
    dialog->addButton (scUtf8 ("Agregar"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton (scUtf8 ("Cancelar"), 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    dialog->enterModalState (true,
        juce::ModalCallbackFunction::create ([dialog, safe] (int result)
        {
            juce::String txt;
            if (result == 1)
                txt = dialog->getTextEditorContents ("genre").trim();
            delete dialog;
            if (! safe || result != 1 || txt.isEmpty())
                return;
            bool dup = false;
            for (auto& g : safe->bankCustomGenres)
                if (g.equalsIgnoreCase (txt)) { dup = true; break; }
            if (! dup)
            {
                safe->bankCustomGenres.add (txt);
                safe->saveBankCustomGenres();
            }
            if (safe->stemPopup)
                safe->stemPopup->bankGenre = txt; // filtrar por el genero recien agregado
            safe->stemDebugLog ("bank: genero agregado al filtro: " + txt);
            safe->refreshStemPopup();
        }));
}

void SpectrumEditor::editStemBankEntry (int entryIndex)
{
    if (entryIndex < 0 || entryIndex >= int (stemBank.size()))
        return;
    stopBankPreview();
    const juce::String key = stemBank[size_t (entryIndex)].key;
    const auto& e0 = stemBank[size_t (entryIndex)];

    auto* dialog = new juce::AlertWindow (scUtf8 ("Banco de stems - editar cancion"),
                                          scUtf8 ("Nombre de la cancion y de cada elemento. "
                                                  "Vacio en un elemento vuelve a su nombre original (el rol)."),
                                          juce::AlertWindow::QuestionIcon);
    dialog->addTextEditor ("songname", e0.name, scUtf8 ("Cancion"));
    dialog->addTextEditor ("genre", e0.genre, scUtf8 ("Genero")); // v0.84
    for (int i = 0; i < int (e0.stems.size()); ++i)
    {
        const auto& s = e0.stems[size_t (i)];
        dialog->addTextEditor ("stem" + juce::String (i),
                               s.label.isNotEmpty() ? s.label : s.role,
                               s.role + " (" + s.file + ")");
    }
    dialog->addButton (scUtf8 ("Guardar"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton (scUtf8 ("Cancelar"), 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    dialog->enterModalState (true,
        juce::ModalCallbackFunction::create ([dialog, safe, key] (int result)
        {
            juce::String newName, genreText;
            std::vector<juce::String> newLabels;
            if (result == 1)
            {
                newName = dialog->getTextEditorContents ("songname").trim();
                genreText = dialog->getTextEditorContents ("genre").trim(); // v0.84
                for (int i = 0; dialog->getTextEditor ("stem" + juce::String (i)) != nullptr; ++i)
                    newLabels.push_back (dialog->getTextEditorContents ("stem" + juce::String (i)).trim());
            }
            delete dialog;
            if (! safe || result != 1)
                return;
            auto* e = safe->stemBankEntryForKey (key);
            if (e == nullptr)
                return;
            if (newName.isNotEmpty())
                e->name = newName;
            for (int i = 0; i < int (newLabels.size()) && i < int (e->stems.size()); ++i)
                e->stems[size_t (i)].label = newLabels[size_t (i)]; // vacio = rol original
            const juce::String g = genreText.trim(); // v0.84
            e->genre = g.isNotEmpty() ? g : inferSongGenre (e->name);
            if (g.isNotEmpty())
            {
                bool dupG = false;
                for (auto& cg : safe->bankCustomGenres)
                    if (cg.equalsIgnoreCase (g)) { dupG = true; break; }
                if (! dupG)
                {
                    safe->bankCustomGenres.add (g);
                    safe->saveBankCustomGenres();
                }
            }
            safe->saveStemBankIndex();
            if (safe->stemAudKey == key)
            {
                for (int ai = 0; ai < int (safe->stemAudEntryIdx.size())
                                && ai < int (safe->stemAudLabels.size()); ++ai)
                {
                    const int si = safe->stemAudEntryIdx[size_t (ai)];
                    if (juce::isPositiveAndBelow (si, int (e->stems.size())))
                    {
                        const auto& s = e->stems[size_t (si)];
                        safe->stemAudLabels[size_t (ai)] = s.label.isNotEmpty() ? s.label : s.role;
                    }
                }
            }
            safe->stemDebugLog ("bank: editada '" + e->name + "' (key " + key + ")");
            safe->refreshStemPopup();
        }));
}

void SpectrumEditor::deleteStemBankEntry (int entryIndex)
{
    if (entryIndex < 0 || entryIndex >= int (stemBank.size()))
        return;
    stopBankPreview();
    const auto& e0 = stemBank[size_t (entryIndex)];
    const juce::String key = e0.key;
    const juce::String name = e0.name;
    const int nStems = int (e0.stems.size());

    juce::String msg = "\"" + name + "\"\n\n";
    msg += scUtf8 ("Se borra la cancion completa del banco y sus ") + juce::String (nStems)
         + scUtf8 (" archivos de stems del disco. Esta accion no se puede deshacer.");
    auto* dialog = new juce::AlertWindow (scUtf8 ("Banco de stems - eliminar cancion"),
                                          msg, juce::AlertWindow::QuestionIcon);
    dialog->addButton (scUtf8 ("Eliminar todo"), 1);
    dialog->addButton (scUtf8 ("Cancelar"), 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    dialog->enterModalState (true,
        juce::ModalCallbackFunction::create ([dialog, safe, key, name] (int result)
        {
            delete dialog;
            if (! safe || result != 1)
                return;
            int found = -1;
            for (int i = 0; i < int (safe->stemBank.size()); ++i)
                if (safe->stemBank[size_t (i)].key == key)
                    found = i;
            if (found < 0)
                return;
            if (safe->stemAudKey == key)
                safe->clearStemAuditionState();
            int removedView = -1;
            if (safe->stemPopup)
            {
                for (int i = 0; i < int (safe->stemPopup->bankEntries.size()); ++i)
                    if (safe->stemPopup->bankEntries[size_t (i)].entryIndex == found)
                        removedView = i;
            }
            safe->stemBankRoot().getChildFile (key).deleteRecursively();
            safe->stemBank.erase (safe->stemBank.begin() + found);
            safe->saveStemBankIndex();
            if (safe->stemPopup && removedView >= 0)
            {
                if (safe->stemPopup->bankExpanded == removedView)
                    safe->stemPopup->bankExpanded = -1;
                else if (safe->stemPopup->bankExpanded > removedView)
                    --safe->stemPopup->bankExpanded;
            }
            safe->stemDebugLog ("bank: eliminada cancion '" + name + "' (key " + key + ")");
            safe->status.setText (scUtf8 ("Banco: eliminada \"") + name + scUtf8 ("\""),
                                  juce::dontSendNotification);
            safe->refreshStemPopup();
        }));
}

void SpectrumEditor::deleteStemBankItem (int entryIndex, int stemEntryIndex)
{
    if (entryIndex < 0 || entryIndex >= int (stemBank.size()))
        return;
    const auto& e0 = stemBank[size_t (entryIndex)];
    if (! juce::isPositiveAndBelow (stemEntryIndex, int (e0.stems.size())))
        return;
    stopBankPreview();
    const juce::String key = e0.key;
    const auto& s0 = e0.stems[size_t (stemEntryIndex)];
    const juce::String fileName = s0.file;
    const juce::String shown = s0.label.isNotEmpty() ? s0.label : s0.role;
    const juce::String role = s0.role;

    juce::String msg = "\"" + shown + "\" (" + role + ")\n\n";
    msg += scUtf8 ("Se borra el archivo ") + fileName
         + scUtf8 (" del banco (no se puede deshacer).");
    auto* dialog = new juce::AlertWindow (scUtf8 ("Banco de stems - eliminar elemento"),
                                          msg, juce::AlertWindow::QuestionIcon);
    dialog->addButton (scUtf8 ("Eliminar elemento"), 1);
    dialog->addButton (scUtf8 ("Cancelar"), 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    dialog->enterModalState (true,
        juce::ModalCallbackFunction::create ([dialog, safe, key, fileName, shown] (int result)
        {
            delete dialog;
            if (! safe || result != 1)
                return;
            StemBankEntry* e = safe->stemBankEntryForKey (key);
            if (e == nullptr)
                return;
            int stemPos = -1, entryIdx = -1;
            for (int i = 0; i < int (safe->stemBank.size()); ++i)
                if (safe->stemBank[size_t (i)].key == key)
                    entryIdx = i;
            for (int i = 0; i < int (e->stems.size()); ++i)
                if (e->stems[size_t (i)].file == fileName)
                    stemPos = i;
            if (stemPos < 0)
                return;
            if (safe->stemAudKey == key)
                safe->clearStemAuditionState();
            const auto dir = safe->stemBankRoot().getChildFile (key);
            dir.getChildFile (fileName).deleteFile();
            e->stems.erase (e->stems.begin() + stemPos);
            bool entryGone = false;
            if (e->stems.empty())
            {
                dir.deleteRecursively();
                if (entryIdx >= 0)
                    safe->stemBank.erase (safe->stemBank.begin() + entryIdx);
                entryGone = true;
            }
            safe->saveStemBankIndex();
            if (entryGone && entryIdx >= 0 && safe->stemPopup)
            {
                int removedView = -1;
                for (int i = 0; i < int (safe->stemPopup->bankEntries.size()); ++i)
                    if (safe->stemPopup->bankEntries[size_t (i)].entryIndex == entryIdx)
                        removedView = i;
                if (removedView >= 0)
                {
                    if (safe->stemPopup->bankExpanded == removedView)
                        safe->stemPopup->bankExpanded = -1;
                    else if (safe->stemPopup->bankExpanded > removedView)
                        --safe->stemPopup->bankExpanded;
                }
            }
            safe->stemDebugLog ("bank: eliminado elemento '" + shown + "' (" + fileName + ", key " + key + ")");
            safe->status.setText (scUtf8 ("Banco: eliminado \"") + shown + scUtf8 ("\""),
                                  juce::dontSendNotification);
            safe->refreshStemPopup();
        }));
}

void SpectrumEditor::loadStemBankEntry (int entryIndex)
{
    if (entryIndex < 0 || entryIndex >= int (stemBank.size()))
        return;
    stopBankPreview(); // v0.84: la preview no pisa la cancion cargada
    stopBankCompare(); // v0.84: Cargar una cancion reemplaza la comparacion suelta
    const auto& e = stemBank[size_t (entryIndex)];
    const juce::File rf (e.refPath);
    stemDebugLog ("bank: cargar '" + e.name + "' ref=" + e.refPath);
    if (rf.existsAsFile())
    {
        int found = -1;
        for (int i = 0; i < processor.referenceCount(); ++i)
            if (juce::File (processor.referencePath (i)).getFullPathName().equalsIgnoreCase (rf.getFullPathName()))
                found = i;

        if (found >= 0)
        {
            rtaReference.reset();
            processor.selectReference (found);
            rebuildReferenceSelector();
            referencePanel.refreshFromProcessor();
            referenceSlots.refresh();
        }
        else if (processor.referenceCount() < SpectrumProcessor::maxReferenceSlots)
        {
            loadReferenceFile (rf, -1);
        }
        else
        {
            loadReferenceFile (rf, processor.activeReferenceIndex());
        }
    }
    if (stemPopup)
        stemPopup->bankView = false;
    refreshStemPopup();
}

void SpectrumEditor::showStemPopup()
{
    if (! stemPopup)
    {
        stemPopup = std::make_unique<StemBankPopup>();
        addAndMakeVisible (*stemPopup);
        stemPopup->onClose = [this] { stopBankPreview(); if (stemPopup) stemPopup->setVisible (false); }; // v0.84: cerrar corta la preview
        stemPopup->onAttach = [this] { attachMultitrackToBank(); };
        stemPopup->onRename = [this] (int i, const juce::String& n) { renameStemLabel (i, n); }; // v0.84
        stemPopup->renameMenuLF = &partsMenuLookAndFeel; // v0.84: menu de partes con letra chica
        stemPopup->onExternalDrag = [this] (const juce::StringArray& fs) // v0.84: drag de stems a FL/explorador
        {
            stemDebugLog ("drag-out: " + juce::String (fs.size()) + " archivo(s), primero: " + (fs.size() > 0 ? fs[0] : juce::String()));
            juce::DragAndDropContainer::performExternalDragDropOfFiles (fs, false, stemPopup.get());
        };
        stemPopup->bankMenuLF = &partsMenuLookAndFeel; // v0.84: menus del Banco con letra chica
        stemPopup->onBankLoad = [this] (int entryIndex) { loadStemBankEntry (entryIndex); }; // v0.84
        stemPopup->onBankEdit = [this] (int ei) { editStemBankEntry (ei); }; // v0.84 lapiz
        stemPopup->onBankDeleteEntry = [this] (int ei) { deleteStemBankEntry (ei); }; // v0.84 tacho (set)
        stemPopup->onBankDeleteItem = [this] (int ei, int si) { deleteStemBankItem (ei, si); }; // v0.84 tacho (elemento)
        stemPopup->onBankPreviewToggle = [this] (const juce::File& f) { return toggleBankPreview (f); }; // v0.84
        stemPopup->onBankPreviewSeek = [this] (const juce::File& f, double fr) { return seekBankPreview (f, fr); }; // v0.84
        stemPopup->onBankPreviewStop = [this] { stopBankPreview(); }; // v0.84
        stemPopup->onBankPreviewFraction = [this] { return bankPreviewFraction(); }; // v0.84
        stemPopup->onBankPreviewPlaying = [this] { return processor.previewActive(); }; // v0.84
        stemPopup->onBankPeaks = [] (const juce::File& f) { return decodeBankPeaks (f); }; // v0.84
        stemPopup->onBankCompareToggle = [this] (const juce::File& f, const juce::String& d) { return toggleBankCompare (f, d); }; // v0.84
        stemPopup->onBankAddGenre = [this] { addBankCustomGenre(); }; // v0.84
        stemPopup->onAiGenerate = [this] { startStemAiGeneration(); }; // Fase 1b
        stemPopup->onAiCancel = [this] { if (stemAiJob) stemAiJob->cancel.store (true); };
        stemPopup->onMaster = [this]
        {
            if (processor.stemAuditionActive())
                processor.clearStemAudition();
            else
                rebuildStemAuditionMix();
            refreshStemPopup();
        };
        stemPopup->onSolo = [this] (int i, bool exclusive)
        {
            // Fase 1b+: solo multiple (cada S suma/quita ese stem del conjunto).
            // Con Shift: solo exclusivo (queda solo ese stem en el conjunto).
            if (i >= 0 && i < int (stemSoloStates.size()))
            {
                if (exclusive)
                    for (auto& c : stemSoloStates)
                        c = 0;
                char& s = stemSoloStates[size_t (i)];
                s = exclusive ? char (1) : (s != 0 ? char (0) : char (1));
            }
            if (processor.stemAuditionActive())
                rebuildStemAuditionMix();
            refreshStemPopup();
        };
        stemPopup->onMute = [this] (int i, bool exclusive)
        {
            bool anySolo = false;
            for (char c : stemSoloStates)
                if (c != 0)
                    anySolo = true;

            if (exclusive && i >= 0 && i < int (stemAudGains.size()))
            {
                // Shift+click: mutear solo este stem; el resto vuelve a normal
                // (se limpian los solos y los demas muteos).
                for (auto& c : stemSoloStates)
                    c = 0;
                for (int j = 0; j < int (stemAudGains.size()); ++j)
                    stemAudGains[size_t (j)] = j == i ? 0.0f : 1.0f;
            }
            else if (! exclusive && ! anySolo && i >= 0 && i < int (stemAudGains.size()))
            {
                float& g = stemAudGains[size_t (i)];
                g = g > 0.0f ? 0.0f : 1.0f;
            }

            if (processor.stemAuditionActive())
                rebuildStemAuditionMix();
            refreshStemPopup();
        };
        // Fase 1a.1 + 1b+: ajuste fino (persistente por cancion, con debounce).
        stemPopup->onNudgeSamples = [this] (int d) { applyStemOffsetDelta (juce::int64 (d)); };
        stemPopup->onNudgeMs = [this] (double ms)
        {
            const double srNow = processor.referenceSampleRate();
            const double srUse = srNow > 0.0 ? srNow : 44100.0;
            applyStemOffsetDelta (juce::int64 (std::llround (ms * srUse / 1000.0)));
        };
        stemPopup->onOffsetSliderSeconds = [this] (double sec) { applyStemOffsetSeconds (sec); };
        stemPopup->onOffsetSliderDragEnd = [this] { commitPendingStemOffset(); };
        stemPopup->onRecalc = [this]
        {
            if (stemAudBuffers.empty())
                return;
            const int ai3 = processor.activeReferenceIndex();
            const juce::File refFile3 (ai3 >= 0 ? processor.referencePath (ai3) : juce::String());
            try
            {
                const juce::int64 off = computeStemAlignmentOffset (refFile3);
                stemAudOffset = off;
                stemOffsetPending = false;
                stemOffsetAuditionWanted = false;
                if (auto* e = stemBankEntryForKey (stemAudKey))
                {
                    e->offsetSamples = off;
                    e->aligned = true;
                    saveStemBankIndex();
                }
                if (processor.stemAuditionActive())
                    rebuildStemAuditionMix();
            }
            catch (...) {}
            refreshStemPopup();
        };
    }
    stemPopup->setVisible (true);
    stemPopup->toFront (true);
    refreshStemPopup();
}

void SpectrumEditor::refreshStemPopup()
{
    if (! stemPopup)
        return;
    const int idx = processor.activeReferenceIndex();
    stemPopup->refName = idx >= 0 ? processor.referenceName (idx) : juce::String();
    const juce::String key = currentStemKey();
    stemPopup->hasEntry = false;
    stemPopup->originText.clear();
    if (key.isNotEmpty())
    {
        if (key != stemAudKey)
        {
            stemAudKey = key;
            stemAudBuffers.clear();
            stemAudLabels.clear(); stemAudEntryIdx.clear(); // v0.84
            stemAudGains.clear();
            stemSoloStates.clear();
            processor.clearStemAudition();
            if (auto* e = stemBankEntryForKey (key))
            {
                try
                {
                    loadStemEntryAudio (*e);
                    if (! e->aligned) // Fase 1a.1: entradas viejas, alinear la primera vez
                    {
                        const int ai2 = processor.activeReferenceIndex();
                        const juce::File refFile2 (ai2 >= 0 ? processor.referencePath (ai2) : juce::String());
                        e->offsetSamples = computeStemAlignmentOffset (refFile2);
                        e->aligned = true;
                        stemAudOffset = e->offsetSamples;
                        saveStemBankIndex();
                    }
                }
                catch (...)
                {
                    stemAudBuffers.clear();
                    stemAudLabels.clear(); stemAudEntryIdx.clear(); // v0.84
                    stemAudGains.clear();
                    stemSoloStates.clear();
                    stemAudOffset = 0;
                }
            }
        }
        if (auto* e = stemBankEntryForKey (key))
        {
            if (e->refPath.isEmpty() && idx >= 0)
            {
                e->refPath = processor.referencePath (idx); // v0.84: sanar entradas viejas
                if (e->genre.isEmpty())
                    e->genre = inferSongGenre (e->name);
                saveStemBankIndex();
            }
            stemPopup->hasEntry = ! stemAudBuffers.empty();
            stemPopup->originText = scUtf8 ("Origen: ") + e->origin + scUtf8 (" · ")
                                  + juce::String (int (stemAudBuffers.size())) + scUtf8 (" stems");
            if (stemAudOffset != 0) // Fase 1a.1: mostrar el desplazamiento aplicado
            {
                const double srNow = processor.referenceSampleRate();
                if (srNow > 0.0)
                    stemPopup->originText += scUtf8 (" · alineado ") + juce::String (double (stemAudOffset) / srNow, 2) + scUtf8 (" s");
            }
        }
    }
    stemPopup->aiRunning = stemAiJob && ! stemAiJob->finished.load(); // Fase 1b
    stemPopup->aiHasUserEntry = false;
    if (key.isNotEmpty())
        if (auto* e2 = stemBankEntryForKey (key))
            stemPopup->aiHasUserEntry = e2->origin == "user";
    if (! (stemAiJob && ! stemAiJob->finished.load()))
    {
        stemPopup->aiStatusText.clear();
        if (! findFissionPackDir().isDirectory())
            stemPopup->aiStatusText = scUtf8 ("Motor IA: se descarga solo la 1ª vez (~850 MB, una sola vez) y separa esta referencia.");
    }
    stemPopup->labels = stemAudLabels;
    stemPopup->gains = stemAudGains;
    stemPopup->offsetSamples = stemAudOffset; // Fase 1a.1 ajuste fino
    stemPopup->sampleRate = processor.referenceSampleRate();
    stemPopup->soloStates = stemSoloStates; // Fase 1b+: solo multiple
    stemPopup->rowFiles.assign (stemAudLabels.size(), juce::File()); // v0.84: archivos para drag & drop
    stemPopup->allFiles.clear();
    if (auto* e = stemBankEntryForKey (stemAudKey))
    {
        const auto bankDir = stemBankRoot().getChildFile (stemAudKey);
        for (const auto& s : e->stems)
        {
            const auto f = bankDir.getChildFile (s.file);
            if (f.existsAsFile())
                stemPopup->allFiles.push_back (f);
        }
        for (int i = 0; i < int (stemAudLabels.size()) && i < int (stemAudEntryIdx.size()); ++i)
        {
            const int si = stemAudEntryIdx[size_t (i)];
            if (juce::isPositiveAndBelow (si, int (e->stems.size())))
            {
                const auto f = bankDir.getChildFile (e->stems[size_t (si)].file);
                if (f.existsAsFile())
                    stemPopup->rowFiles[size_t (i)] = f;
            }
        }
    }
    stemPopup->bankCustomGenres = bankCustomGenres; // v0.84: generos agregados por el usuario
    stemPopup->bankEntries.clear(); // v0.84: explorador del banco (se llena en cada refresh)
    for (int ei = 0; ei < int (stemBank.size()); ++ei)
    {
        const auto& e = stemBank[size_t (ei)];
        StemBankPopup::BankEntryView v;
        v.name = e.name;
        v.genre = e.genre;
        v.origin = e.origin;
        v.entryIndex = ei;
        v.hasRef = e.refPath.isNotEmpty() && juce::File (e.refPath).existsAsFile();
        const auto bankDirE = stemBankRoot().getChildFile (e.key);
        for (int si = 0; si < int (e.stems.size()); ++si)
        {
            const auto& s = e.stems[size_t (si)];
            const auto sf = bankDirE.getChildFile (s.file);
            if (sf.existsAsFile())
            {
                v.stemNames.push_back (s.label.isNotEmpty() ? s.label : s.role);
                v.stemFiles.push_back (sf);
                v.stemEntryIdx.push_back (si); // v0.84: indice real en la entrada
            }
        }
        if (! v.stemNames.empty())
            stemPopup->bankEntries.push_back (std::move (v));
    }
    stemPopup->masterOn = processor.stemAuditionActive();
        topStemsButton.setButtonText (stemPopup->masterOn ? juce::String ("Stems ON") : juce::String ("Stems")); // v0.84
    const int w = 420;
    const int h = stemPopup->bankView ? stemPopup->getHeight() : stemPopup->idealHeight(); // v0.84: en vista Banco no tocar el alto
    if (! stemPopupPlaced)
    {
        stemPopup->setBounds (juce::jmax (0, getWidth() - w - 16), 120, w, h);
        stemPopupPlaced = true;
    }
    else
    {
        auto b = stemPopup->getBounds();
        b.setWidth (w);
        b.setHeight (h);
        b.setX (juce::jlimit (0, juce::jmax (0, getWidth() - w), b.getX()));
        b.setY (juce::jlimit (0, juce::jmax (0, getHeight() - h), b.getY()));
        stemPopup->setBounds (b);
    }
    stemPopup->refresh();
}

void SpectrumEditor::attachMultitrackToBank()
{
    const int idx = processor.activeReferenceIndex();
    if (idx < 0)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                 "Ultimate Reference",
                                                 scUtf8 ("Carga una referencia primero."));
        return;
    }
    const juce::File refFile (processor.referencePath (idx));
    auto chooser = std::make_shared<juce::FileChooser> (
        scUtf8 ("Carpeta del multitrack (stems de esta cancion)"),
        refFile.getParentDirectory());
    chooser->launchAsync (juce::FileBrowserComponent::canSelectDirectories
                              | juce::FileBrowserComponent::openMode,
                          [this, chooser, refFile] (const juce::FileChooser& fc)
                          {
                              const juce::File folder = fc.getResult();
                              stemDebugLog ("attach: folder=" + folder.getFullPathName());
                              if (folder.exists())
                                  importMultitrackFolder (refFile, folder);
                          });
}

void SpectrumEditor::importMultitrackFolder (const juce::File& refFile, const juce::File& folder)
{
    const juce::String key = stemKeyForFile (refFile);
    stemDebugLog ("import: ref=" + refFile.getFullPathName() + " key=" + key);
    if (key.isEmpty())
        return;

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    const double refSr = processor.referenceSampleRate();
    struct Found { juce::File file; juce::String role; };
    std::vector<Found> found;
    for (const auto entry : juce::RangedDirectoryIterator (folder, true, "*"))
    {
        const juce::File f = entry.getFile();
        if (f == refFile)
            continue;
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
        if (reader == nullptr || reader->numChannels <= 0)
            continue;
        if (refSr > 0.0 && std::abs (reader->sampleRate - refSr) > 0.5)
            continue; // Fase 1a: la SR debe coincidir con la del mix (sin resampleo silencioso)
        found.push_back ({ f, stemRoleForName (f.getFileName()) });
    }

    stemDebugLog ("import: found " + juce::String (int (found.size())) + " audio files");
    if (found.empty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                 "Ultimate Reference",
                                                 scUtf8 ("No se encontraron archivos de audio de stems en esa carpeta "
                                                         "(misma SR que el mix)."));
        return;
    }

    const auto dir = stemBankRoot().getChildFile (key);
    dir.createDirectory();
    StemBankEntry entry;
    entry.key = key;
    entry.name = refFile.getFileNameWithoutExtension();
    entry.origin = "user";
    entry.refPath = refFile.getFullPathName(); // v0.84: banco explorable
    entry.genre = inferSongGenre (entry.name); // v0.84
    int n = 0;
    for (const auto& fd : found)
    {
        const juce::String destName = juce::String (n + 1) + "_" + fd.file.getFileName();
        if (fd.file.copyFileTo (dir.getChildFile (destName)))
        {
            entry.stems.push_back ({ fd.role, destName });
            ++n;
        }
    }
    stemDebugLog ("import: copied " + juce::String (int (entry.stems.size())) + " files");
    if (entry.stems.empty())
    {
        dir.deleteRecursively();
        return;
    }
    stemBank.erase (std::remove_if (stemBank.begin(), stemBank.end(),
                                    [&key] (const StemBankEntry& e) { return e.key == key; }),
                    stemBank.end());
    stemBank.push_back (std::move (entry));
    try
    {
        stemDebugLog ("import: loading stems for alignment");
        loadStemEntryAudio (stemBank.back()); // Fase 1a.1: calcular el desplazamiento
        stemBank.back().offsetSamples = computeStemAlignmentOffset (refFile);
        stemDebugLog ("import: offset=" + juce::String ((double) stemBank.back().offsetSamples));
        stemBank.back().aligned = true;
    }
    catch (...)
    {
        // Hotfix crash: ante falta de memoria en la carga masiva, la entrada
        // queda guardada sin alinear y se reintenta al abrir el popup.
        stemAudBuffers.clear();
        stemAudLabels.clear(); stemAudEntryIdx.clear(); // v0.84
        stemAudGains.clear();
        stemBank.back().aligned = false;
    }
    saveStemBankIndex();

    clearStemAuditionState();
    if (stemPopup)
        refreshStemPopup();
    juce::String importMsg = scUtf8 ("Multitrack importado al banco: ")
                           + juce::String (int (stemAudBuffers.size())) + scUtf8 (" stems.");
    if (stemAudOffset != 0) // Fase 1a.1
    {
        const double srNow = processor.referenceSampleRate();
        if (srNow > 0.0)
            importMsg += scUtf8 (" Stems alineados automaticamente (desplaza ")
                       + juce::String (double (stemAudOffset) / srNow, 2) + scUtf8 (" s).");
    }
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                             "Ultimate Reference", importMsg);
}

// ---- Fase 1b stems IA (Stem Fission v1-Small ONNX) -------------------------
juce::File SpectrumEditor::findFissionPackDir() const
{
    std::vector<juce::File> candidates;
    const auto envDir = juce::SystemStats::getEnvironmentVariable ("ULTIMATE_REFERENCE_STEM_MODELS", {});
    if (envDir.isNotEmpty())
        candidates.push_back (juce::File (envDir));
    const auto saved = getUltimateReferenceDataDir().getChildFile ("StemModelsPath.txt");
    if (saved.existsAsFile())
    {
        const auto pathText = saved.loadFileAsString().trim();
        if (pathText.isNotEmpty())
            candidates.push_back (juce::File (pathText));
    }
    candidates.push_back (getUltimateReferenceDataDir().getChildFile ("StemModels").getChildFile ("fission-small"));
    candidates.push_back (getUltimateReferenceDataDir().getChildFile ("StemModels"));
    candidates.push_back (fissionModuleDir().getChildFile ("fission-small"));
    candidates.push_back (fissionModuleDir());
    for (const auto& c : candidates)
        if (fissionPackComplete (c))
            return c;
    return juce::File();
}

void SpectrumEditor::startStemAiGeneration()
{
    if (stemAiJob && ! stemAiJob->finished.load())
        return;
    const int idx = processor.activeReferenceIndex();
    if (idx < 0)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                 "Ultimate Reference",
                                                 scUtf8 ("Carga una referencia primero."));
        return;
    }
    const juce::File refFile (processor.referencePath (idx));
    const juce::String key = currentStemKey();
    if (key.isEmpty())
        return;
    if (auto* e = stemBankEntryForKey (key))
    {
        if (e->origin == "user")
        {
            // Precedencia de diseno: el multitrack de usuario gana siempre.
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                     "Ultimate Reference",
                                                     scUtf8 ("Esta cancion ya tiene un multitrack de usuario en el banco, "
                                                             "que tiene precedencia sobre los stems IA."));
            stemDebugLog ("ai: blocked, user entry exists key=" + key);
            return;
        }
    }

    auto launch = [this, refFile, key] (const juce::File& packDir, bool needsDownload)
    {
        getUltimateReferenceDataDir().getChildFile ("StemModelsPath.txt").replaceWithText (packDir.getFullPathName());
        stemDebugLog ("ai: start ref=" + refFile.getFullPathName() + " pack=" + packDir.getFullPathName());
        if (stemAiThread.joinable())
            stemAiThread.join();
        auto job = std::make_shared<StemAiJobState>();
        {
            std::lock_guard<std::mutex> lock (job->mutex);
            job->key = key;
            job->refFile = refFile;
            job->packDir = packDir;
            job->tmpDir = stemBankRoot().getChildFile (key + ".ai-tmp");
            job->needsDownload = needsDownload;
        }
        stemAiJob = job;
        stemAiLastShown = -1;
        const juce::File tmpDirLocal = job->tmpDir;
        stemAiThread = std::thread ([this, job, refFile, packDir, tmpDirLocal]
        {
            juce::String err;
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            FissionResult res = FissionResult::Failed;

            bool needDl = false;
            { std::lock_guard<std::mutex> lock (job->mutex); needDl = job->needsDownload; }

            if (needDl)
            {
                job->stage.store (90); // descarga del pack (ver pollStemAiJob)
                const bool okDl = downloadFissionPack (packDir, job->cancel,
                                                       [job] (double received, double total, double speedDl)
                                                       {
                                                           job->dlReceived.store (received);
                                                           job->dlTotal.store (total);
                                                           job->dlSpeed.store (speedDl);
                                                           job->progress.store (total > 0.0 ? float (received / total) : 0.0f);
                                                       },
                                                       [this] (const juce::String& m) { stemDebugLog (m); },
                                                       err);
                if (! okDl)
                    res = job->cancel.load() ? FissionResult::Cancelled : FissionResult::Failed;
            }

            if (res != FissionResult::Cancelled && err.isEmpty())
            {
                FissionCallbacks cbs;
                cbs.onProgress = [job] (int st, float frac)
                {
                    job->stage.store (st);
                    job->progress.store (frac);
                };
                cbs.isCancelled = [job] { return job->cancel.load(); };
                cbs.log = [this] (const juce::String& m) { stemDebugLog (m); };
                res = runFissionSeparation (refFile, packDir, tmpDirLocal, err, cbs);
            }
            {
                std::lock_guard<std::mutex> lock (job->mutex);
                job->result = int (res);
                job->error = err;
                job->seconds = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
            }
            job->finished.store (true);
        });
    };

    juce::File packDir = findFissionPackDir();
    if (packDir.isDirectory())
    {
        launch (packDir, false);
        if (stemPopup)
            refreshStemPopup();
        return;
    }

    // Sin pack en ninguna carpeta conocida: descarga automatica a la carpeta
    // interna del plugin (una sola vez, ~850 MB, con progreso y cancelacion).
    const juce::File dlDir = getUltimateReferenceDataDir().getChildFile ("StemModels").getChildFile ("fission-small");
    stemDebugLog ("ai: no pack found, auto-download to " + dlDir.getFullPathName());
    launch (dlDir, true);
    if (stemPopup)
        refreshStemPopup();
}

void SpectrumEditor::pollStemAiJob()
{
    auto job = stemAiJob;
    if (! job)
        return;

    if (! job->finished.load())
    {
        if (stemPopup && stemPopup->isVisible())
        {
            const int stage = job->stage.load();
            const int pct = juce::jlimit (0, 100, int (job->progress.load() * 100.0f));
            const int shown = stage * 1000 + pct;
            if (shown != stemAiLastShown)
            {
                stemAiLastShown = shown;
                juce::String txt;
                switch (stage)
                {
                    case 90:
                    {
                        const double mb = 1048576.0;
                        txt = scUtf8 ("Descargando motor IA (1ª vez, ~850 MB)... ")
                            + juce::String::formatted ("%.0f / %.0f MB", job->dlReceived.load() / mb, job->dlTotal.load() / mb)
                            + scUtf8 (" · ") + juce::String (pct) + "%" + scUtf8 (" · ")
                            + juce::String::formatted ("%.1f", job->dlSpeed.load() / mb) + " MB/s";
                        break;
                    }
                    case 0:  txt = scUtf8 ("Cargando modelo IA (Fission Small)..."); break;
                    case 1:  txt = scUtf8 ("Decodificando y remuestreando la referencia..."); break;
                    case 3:  txt = scUtf8 ("Escribiendo stems... ") + juce::String (pct) + "%"; break;
                    default: txt = scUtf8 ("Separando stems con IA... ") + juce::String (pct) + "%"; break;
                }
                stemPopup->setAiStatusText (txt);
            }
        }
        return;
    }

    // Finalizado: cerrar el job una sola vez y volcar el resultado.
    stemAiJob.reset();
    if (stemAiThread.joinable())
        stemAiThread.join();
    stemAiLastShown = -1;

    int result = 1;
    juce::String err, key;
    juce::File refFile, tmpDir;
    double secs = 0.0;
    {
        std::lock_guard<std::mutex> lock (job->mutex);
        result = job->result;
        err = job->error;
        key = job->key;
        refFile = job->refFile;
        tmpDir = job->tmpDir;
        secs = job->seconds;
    }
    stemDebugLog (juce::String::formatted ("ai: finished key=%s result=%d secs=%.1f err=%s",
                                           key.toRawUTF8(), result, secs, err.toRawUTF8()));

    if (result == int (FissionResult::Cancelled))
    {
        tmpDir.deleteRecursively();
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                 "Ultimate Reference",
                                                 scUtf8 ("Generacion de stems IA cancelada (no se guardo nada)."));
        if (stemPopup)
            refreshStemPopup();
        return;
    }
    if (result != int (FissionResult::Ok))
    {
        tmpDir.deleteRecursively();
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                 "Ultimate Reference",
                                                 scUtf8 ("No se pudieron generar los stems IA:\n") + err
                                                     + scUtf8 ("\n\nHay detalle en StemDebug.log."));
        if (stemPopup)
            refreshStemPopup();
        return;
    }

    // Precedencia: si mientras tanto llego un multitrack de usuario, gana el
    // de usuario y se descarta lo generado por IA.
    if (auto* existing = stemBankEntryForKey (key))
    {
        if (existing->origin == "user")
        {
            tmpDir.deleteRecursively();
            stemDebugLog ("ai: discarded at finish, user entry appeared key=" + key);
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                     "Ultimate Reference",
                                                     scUtf8 ("Se adjunto un multitrack de usuario mientras tanto: "
                                                             "tiene precedencia y se descartaron los stems IA."));
            if (stemPopup)
                refreshStemPopup();
            return;
        }
    }

    const auto dir = stemBankRoot().getChildFile (key);
    dir.createDirectory();
    StemBankEntry entry;
    entry.key = key;
    entry.name = refFile.getFileNameWithoutExtension();
    entry.origin = "ai:fission-small";
    entry.offsetSamples = 0; // los stems IA nacen alineados con la referencia
    entry.aligned = true;
    entry.refPath = refFile.getFullPathName(); // v0.84: banco explorable
    entry.genre = inferSongGenre (entry.name); // v0.84
    const char* roles[4] = { "drums", "bass", "other", "vocals" };
    for (const char* role : roles)
    {
        const juce::String destName = juce::String (role) + ".wav";
        const juce::File src = tmpDir.getChildFile (destName);
        const juce::File dest = dir.getChildFile (destName);
        if (! src.existsAsFile())
            continue;
        if (dest.existsAsFile())
            dest.deleteFile();
        if (src.copyFileTo (dest))
            entry.stems.push_back ({ juce::String (role), destName });
    }
    tmpDir.deleteRecursively();
    if (entry.stems.size() != 4)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                 "Ultimate Reference",
                                                 scUtf8 ("La separacion IA termino pero faltan archivos de stems en el banco."));
        return;
    }
    stemBank.erase (std::remove_if (stemBank.begin(), stemBank.end(),
                                    [&key] (const StemBankEntry& e) { return e.key == key; }),
                    stemBank.end());
    stemBank.push_back (std::move (entry));
    saveStemBankIndex();

    if (currentStemKey() == key)
        stemAudKey.clear(); // forzar la recarga desde el banco en el refresh
    processor.clearStemAudition();
    if (stemPopup)
        refreshStemPopup();
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                             "Ultimate Reference",
                                             scUtf8 ("Stems IA generados con Fission Small en ")
                                                 + juce::String (secs, 1) + scUtf8 (" s y guardados en el banco.\n")
                                                 + scUtf8 ("Activa \"Audicion de stems\" y usa S/M por stem."));
}

void SpectrumEditor::loadPresetMeta()
{
    presetMeta.clear();
    const auto file = getUltimateReferenceDataDir().getChildFile ("PresetMeta.json");
    if (! file.existsAsFile())
        return;
    if (auto parsed = juce::JSON::parse (file.loadFileAsString()))
    {
        if (auto* arr = parsed.getArray())
        {
            for (const auto& item : *arr)
            {
                if (auto* obj = item.getDynamicObject())
                {
                    PresetMetaEntry e;
                    e.key = obj->getProperty ("key").toString();
                    if (e.key.isEmpty())
                        continue;
                    e.genre       = obj->getProperty ("genre").toString();
                    e.artist      = obj->getProperty ("artist").toString();
                    e.album       = obj->getProperty ("album").toString();
                    e.keyText     = obj->getProperty ("keyText").toString();
                    e.sourceName  = obj->getProperty ("sourceName").toString();
                    e.bpm         = obj->getProperty ("bpm").isVoid()        ? 0.0f     : float (double (obj->getProperty ("bpm")));
                    e.lufsDb      = obj->getProperty ("lufsDb").isVoid()     ? -120.0f  : float (double (obj->getProperty ("lufsDb")));
                    e.rmsDb       = obj->getProperty ("rmsDb").isVoid()      ? -120.0f  : float (double (obj->getProperty ("rmsDb")));
                    e.rating      = obj->getProperty ("rating").isVoid()     ? 0        : int (obj->getProperty ("rating"));
                    presetMeta.push_back (e);
                }
            }
        }
    }
}

void SpectrumEditor::savePresetMeta()
{
    juce::Array<juce::var> items;
    for (const auto& e : presetMeta)
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("key",        e.key);
        obj->setProperty ("genre",      e.genre);
        obj->setProperty ("artist",     e.artist);
        obj->setProperty ("album",      e.album);
        obj->setProperty ("keyText",    e.keyText);
        obj->setProperty ("sourceName", e.sourceName);
        obj->setProperty ("bpm",        e.bpm);
        obj->setProperty ("lufsDb",     e.lufsDb);
        obj->setProperty ("rmsDb",      e.rmsDb);
        obj->setProperty ("rating",     e.rating);
        items.add (juce::var (obj));
    }
    getUltimateReferenceDataDir().getChildFile ("PresetMeta.json")
        .replaceWithText (juce::JSON::toString (juce::var (items), true));
}

int SpectrumEditor::presetMetaIndex (const juce::String& key) const
{
    for (int i = 0; i < int (presetMeta.size()); ++i)
        if (presetMeta[size_t (i)].key == key)
            return i;
    return -1;
}

SpectrumEditor::PresetMetaEntry& SpectrumEditor::getOrCreatePresetMeta (const juce::String& key)
{
    const int idx = presetMetaIndex (key);
    if (idx >= 0)
        return presetMeta[size_t (idx)];
    presetMeta.push_back ({});
    presetMeta.back().key = key;
    return presetMeta.back();
}

void SpectrumEditor::loadRefBank() // v0.82
{
    refBank.clear();
    const auto file = getUltimateReferenceDataDir().getChildFile ("ReferenceBank.json");
    if (! file.existsAsFile())
        return;
    if (auto parsed = juce::JSON::parse (file.loadFileAsString()))
    {
        if (auto* arr = parsed.getArray())
        {
            for (const auto& item : *arr)
            {
                auto* obj = item.getDynamicObject();
                if (obj == nullptr)
                    continue;
                BankEntry e;
                e.name = obj->getProperty ("name").toString();
                e.path = obj->getProperty ("path").toString();
                if (e.path.isEmpty())
                    continue;
                e.durationSec = double (obj->getProperty ("durationSec"));
                e.octaveValid = bool (obj->getProperty ("octaveValid"));
                e.lowPeakHz = float (double (obj->getProperty ("lowPeakHz")));
                e.lowPeakRelDb = float (double (obj->getProperty ("lowPeakRelDb")));
                e.highPeakHz = float (double (obj->getProperty ("highPeakHz")));
                e.highPeakRelDb = float (double (obj->getProperty ("highPeakRelDb")));
                e.keyTonic = int (obj->getProperty ("keyTonic"));
                e.keyMode = int (obj->getProperty ("keyMode"));
                e.keyConfidence = float (double (obj->getProperty ("keyConfidence")));
                e.bpm = float (double (obj->getProperty ("bpm")));
                e.bpmConfidence = float (double (obj->getProperty ("bpmConfidence")));
                e.artist = obj->getProperty ("artist").toString();
                e.album = obj->getProperty ("album").toString();
                e.genre = obj->getProperty ("genre").toString();
                e.year = int (obj->getProperty ("year"));
                e.bpmSrc = int (obj->getProperty ("bpmSrc"));
                e.keySrc = int (obj->getProperty ("keySrc"));
                e.lufsDb = obj->getProperty ("lufsDb").isVoid() ? -120.0f : float (double (obj->getProperty ("lufsDb"))); // v0.84
                e.rmsDb = obj->getProperty ("rmsDb").isVoid() ? -120.0f : float (double (obj->getProperty ("rmsDb"))); // v0.84
                e.rating = juce::jlimit (0, 5, int (obj->getProperty ("rating"))); // v0.84
                e.tags = obj->getProperty ("tags").toString(); // v0.84
                if (e.bpmSrc == 0 && e.bpm > 0.0f)
                    e.bpmSrc = BankEntry::srcEstimate;
                if (e.keySrc == 0 && e.keyTonic >= 0)
                    e.keySrc = BankEntry::srcEstimate;
                if (auto* oct = obj->getProperty ("octaveDb").getArray())
                    for (int k = 0; k < 10 && k < oct->size(); ++k)
                        e.octaveDb[k] = float (double (oct->getUnchecked (k)));
                refBank.push_back (e);
            }
        }
    }
}

void SpectrumEditor::saveRefBank() // v0.82
{
    juce::Array<juce::var> arr;
    for (const auto& e : refBank)
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("name", e.name);
        obj->setProperty ("path", e.path);
        obj->setProperty ("durationSec", e.durationSec);
        obj->setProperty ("octaveValid", e.octaveValid);
        juce::Array<juce::var> oct;
        for (int k = 0; k < 10; ++k)
            oct.add (juce::var (double (e.octaveDb[k])));
        obj->setProperty ("octaveDb", juce::var (oct));
        obj->setProperty ("lowPeakHz", double (e.lowPeakHz));
        obj->setProperty ("lowPeakRelDb", double (e.lowPeakRelDb));
        obj->setProperty ("highPeakHz", double (e.highPeakHz));
        obj->setProperty ("highPeakRelDb", double (e.highPeakRelDb));
        obj->setProperty ("keyTonic", e.keyTonic);
        obj->setProperty ("keyMode", e.keyMode);
        obj->setProperty ("keyConfidence", double (e.keyConfidence));
        obj->setProperty ("bpm", double (e.bpm));
        obj->setProperty ("bpmConfidence", double (e.bpmConfidence));
        obj->setProperty ("artist", e.artist);
        obj->setProperty ("album", e.album);
        obj->setProperty ("genre", e.genre);
        obj->setProperty ("year", e.year);
        obj->setProperty ("bpmSrc", e.bpmSrc);
        obj->setProperty ("keySrc", e.keySrc);
        obj->setProperty ("lufsDb", double (e.lufsDb)); // v0.84
        obj->setProperty ("rmsDb", double (e.rmsDb)); // v0.84
        obj->setProperty ("rating", e.rating); // v0.84
        obj->setProperty ("tags", e.tags); // v0.84
        arr.add (juce::var (obj));
    }

    auto dir = getUltimateReferenceDataDir();
    dir.createDirectory();
    dir.getChildFile ("ReferenceBank.json")
        .replaceWithText (juce::JSON::toString (juce::var (arr)));
}

void SpectrumEditor::refreshBankLoudness() // v0.84: completa LUFS/RMS faltantes
{
    if (bankImportActive)
    {
        status.setText (scUtf8 ("Banco: ya hay una importacion en curso..."),
                        juce::dontSendNotification);
        return;
    }
    std::vector<juce::File> files;
    for (const auto& e : refBank)
        if (e.lufsDb <= -119.0f)
        {
            const juce::File f (e.path);
            if (f.existsAsFile())
                files.push_back (f);
        }
    if (files.empty())
    {
        status.setText (scUtf8 ("Biblioteca: todos los temas ya tienen LUFS/RMS cargados"),
                        juce::dontSendNotification);
        return;
    }
    startBankImport (files, true);
}

void SpectrumEditor::startBankImport (std::vector<juce::File> files, bool updateExisting) // v0.82
{
    if (bankImportActive)
    {
        status.setText (scUtf8 ("Banco: ya hay una importacion en curso..."),
                        juce::dontSendNotification);
        return;
    }

    std::vector<juce::File> todo;
    for (const auto& f : files)
    {
        if (! f.existsAsFile())
            continue;
        bool dup = false;
        for (const auto& e : refBank)
            if (e.path.equalsIgnoreCase (f.getFullPathName()))
                dup = true;
        for (const auto& t : todo)
            if (t.getFullPathName().equalsIgnoreCase (f.getFullPathName()))
                dup = true;
        if (! dup || updateExisting) // v0.84: el refresco re-analiza entradas presentes
            todo.push_back (f);
    }

    if (todo.empty())
    {
        status.setText (scUtf8 ("Banco: esos temas ya estan en el banco (o no se encontraron)"),
                        juce::dontSendNotification);
        return;
    }

    {
        std::lock_guard<std::mutex> lock (bankMutex);
        bankImportResults.clear();
    }
    bankImportDone.store (0);
    bankImportTotal = int (todo.size());
    bankImportAbort.store (false);
    bankImportRunning.store (true);
    bankImportActive = true;

    bankThread = std::thread ([this, todo]()
    {
        for (const auto& f : todo)
        {
            if (bankImportAbort.load())
                break;
            BankEntry e;
            if (analyseBankFile (f, e))
            {
                std::lock_guard<std::mutex> lock (bankMutex);
                bankImportResults.push_back (e);
            }
            bankImportDone.fetch_add (1);
        }
        bankImportRunning.store (false);
    });

    status.setText (scUtf8 ("Banco: analizando 0/") + juce::String (bankImportTotal) + "...",
                    juce::dontSendNotification);
}

void SpectrumEditor::finishBankImport() // v0.82 (hilo de mensajes)
{
    std::vector<BankEntry> results;
    {
        std::lock_guard<std::mutex> lock (bankMutex);
        results.swap (bankImportResults);
    }
    const bool aborted = bankImportAbort.load();
    bankImportAbort.store (false);

    int added = 0;
    int updated = 0; // v0.84: refresco de entradas existentes
    for (const auto& r : results)
    {
        BankEntry* existing = nullptr;
        for (auto& e : refBank)
            if (e.path.equalsIgnoreCase (r.path))
                existing = &e;
        if (existing != nullptr)
        {
            // Conserva lo del usuario: puntaje, tags y correcciones manuales
            // de Key/BPM; completa genero/artista/album que vengan vacios.
            const int rating = existing->rating;
            const juce::String tags = existing->tags;
            const bool manualKey = existing->keySrc == BankEntry::srcManual;
            const bool manualBpm = existing->bpmSrc == BankEntry::srcManual;
            const int oldTonic = existing->keyTonic, oldMode = existing->keyMode;
            const float oldKeyConf = existing->keyConfidence;
            const float oldBpm = existing->bpm, oldBpmConf = existing->bpmConfidence;
            const juce::String oldGenre = existing->genre, oldArtist = existing->artist, oldAlbum = existing->album;
            *existing = r;
            existing->rating = rating;
            existing->tags = tags;
            if (manualKey)
            {
                existing->keyTonic = oldTonic;
                existing->keyMode = oldMode;
                existing->keyConfidence = oldKeyConf;
                existing->keySrc = BankEntry::srcManual;
            }
            if (manualBpm)
            {
                existing->bpm = oldBpm;
                existing->bpmConfidence = oldBpmConf;
                existing->bpmSrc = BankEntry::srcManual;
            }
            if (existing->genre.isEmpty()) existing->genre = oldGenre;
            if (existing->artist.isEmpty()) existing->artist = oldArtist;
            if (existing->album.isEmpty()) existing->album = oldAlbum;
            ++updated;
        }
        else
        {
            refBank.push_back (r);
            ++added;
        }
    }
    saveRefBank();

    const int failed = bankImportTotal - int (results.size());
    juce::String msg = scUtf8 ("Banco: +") + juce::String (added) + scUtf8 (" temas (total ")
                       + juce::String (int (refBank.size())) + ")";
    if (updated > 0)
        msg += scUtf8 (" · actualizados: ") + juce::String (updated);
    if (failed > 0)
        msg += scUtf8 (" · omitidos: ") + juce::String (failed)
               + scUtf8 (" (formato no soportado o ilegible)");
    if (aborted)
        msg += scUtf8 (" · importacion cancelada");
    status.setText (msg, juce::dontSendNotification);
}

void SpectrumEditor::chooseBankFiles() // v0.82
{
    auto chooser = std::make_shared<juce::FileChooser> (
        scUtf8 ("Agregar archivos al banco de referencias"), juce::File(),
        "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
    juce::Component::SafePointer<SpectrumEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode
                              | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [safe, chooser] (const juce::FileChooser& fc)
    {
        if (! safe)
            return;
        std::vector<juce::File> files;
        for (const auto& f : fc.getResults())
            files.push_back (f);
        if (! files.empty())
            safe->startBankImport (files);
    });
}

void SpectrumEditor::chooseBankFolder() // v0.82
{
    auto chooser = std::make_shared<juce::FileChooser> (
        scUtf8 ("Agregar una carpeta al banco de referencias (busca adentro)"), juce::File(), "");
    juce::Component::SafePointer<SpectrumEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode
                              | juce::FileBrowserComponent::canSelectDirectories,
                          [safe, chooser] (const juce::FileChooser& fc)
    {
        if (! safe)
            return;
        const auto folder = fc.getResult();
        if (! folder.isDirectory())
            return;
        static const char* exts[] = { ".wav", ".aif", ".aiff", ".flac", ".mp3", ".ogg" };
        std::vector<juce::File> files;
        for (const auto& f : folder.findChildFiles (juce::File::findFiles, true, "*.*"))
        {
            const auto ext = f.getFileExtension().toLowerCase();
            for (const char* e : exts)
                if (ext == e)
                    files.push_back (f);
        }
        if (files.empty())
        {
            safe->status.setText (scUtf8 ("Banco: no se encontro audio en esa carpeta"),
                                  juce::dontSendNotification);
            return;
        }
        safe->startBankImport (files);
    });
}

void SpectrumEditor::clearRefBank() // v0.82
{
    refBank.clear();
    bankRanking.clear();
    bankRankingScores.clear();
    saveRefBank();
    status.setText (scUtf8 ("Banco de referencias vaciado"), juce::dontSendNotification);
}

void SpectrumEditor::addSlotReferenceToBank (int slot) // v0.82
{
    const auto path = processor.referencePath (slot);
    if (path.isEmpty())
    {
        status.setText (scUtf8 ("Esa ranura no tiene una referencia cargada"),
                        juce::dontSendNotification);
        return;
    }
    startBankImport ({ juce::File (path) });
}

void SpectrumEditor::loadBankEntry (int bankIndex) // v0.82
{
    if (bankIndex < 0 || bankIndex >= int (refBank.size()))
        return;
    const auto& e = refBank[size_t (bankIndex)];
    const juce::File f (e.path);
    if (! f.existsAsFile())
    {
        status.setText (scUtf8 ("Banco: no se encontro el archivo: ") + e.name,
                        juce::dontSendNotification);
        return;
    }

    juce::String err;
    const int slot = processor.activeReferenceIndex();
    const bool ok = slot >= 0 ? processor.loadReferenceIntoSlot (f, slot, err)
                              : processor.loadReference (f, err);
    if (! ok)
    {
        status.setText (scUtf8 ("Banco: ") + err, juce::dontSendNotification);
        return;
    }
    if (e.bpm > 1.0f)
        processor.setReferenceBpm (e.bpm);

    status.setText (scUtf8 ("Banco: cargada \"") + e.name + scUtf8 ("\"")
                        + (slot >= 0 ? juce::String (" en la ranura ") + juce::String (slot + 1)
                                     : juce::String()),
                    juce::dontSendNotification);
    repaint();
}

void SpectrumEditor::editBankEntry (int bankIndex) // v0.82 metadatos: correccion manual
{
    if (bankIndex < 0 || bankIndex >= int (refBank.size()))
        return;

    const auto& e0 = refBank[size_t (bankIndex)];
    auto* dialog = new juce::AlertWindow (scUtf8 ("Banco de referencias — correccion manual"),
                                          e0.name + "\n\n" + scUtf8 ("Escriba la Key (Am, C, F#, 8A...) y/o el BPM correctos. "
                                                                      "Vacio o 0 quita el dato. Lo escrito queda guardado como [manual]."),
                                          juce::AlertWindow::QuestionIcon);
    dialog->addTextEditor ("key", bankKeyName (e0.keyTonic, e0.keyMode), scUtf8 ("Key"));
    dialog->addTextEditor ("bpm", e0.bpm > 1.0f ? juce::String (e0.bpm, 1) : juce::String ("0"), "BPM");
    dialog->addButton (scUtf8 ("Aplicar"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton (scUtf8 ("Cancelar"), 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    dialog->enterModalState (true,
        juce::ModalCallbackFunction::create ([dialog, safe, bankIndex] (int result)
        {
            juce::String keyText, bpmText;
            if (result == 1)
            {
                keyText = dialog->getTextEditorContents ("key").trim();
                bpmText = dialog->getTextEditorContents ("bpm").trim();
            }
            delete dialog;

            if (! safe || result != 1)
                return;
            if (bankIndex < 0 || bankIndex >= int (safe->refBank.size()))
                return;

            auto& e = safe->refBank[size_t (bankIndex)];

            int tonic = -1, mode = -1;
            if (keyText.isEmpty())
            {
                e.keyTonic = -1;
                e.keyMode = -1;
                e.keyConfidence = 0.0f;
                e.keySrc = BankEntry::srcNone;
            }
            else if (bankParseKeyText (keyText, tonic, mode))
            {
                e.keyTonic = tonic;
                e.keyMode = mode;
                e.keyConfidence = 1.0f;
                e.keySrc = BankEntry::srcManual;
            }
            else
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                        scUtf8 ("Banco de referencias"),
                                                        scUtf8 ("No pude interpretar esa Key. Ejemplos validos: C, Am, F#, F#m, 8A, 11B."));
                return;
            }

            const float newBpm = bankParseBpmText (bpmText);
            if (newBpm > 0.0f)
            {
                e.bpm = newBpm;
                e.bpmConfidence = 1.0f;
                e.bpmSrc = BankEntry::srcManual;
            }
            else
            {
                e.bpm = 0.0f;
                e.bpmConfidence = 0.0f;
                e.bpmSrc = BankEntry::srcNone;
            }

            safe->saveRefBank();
            safe->status.setText (scUtf8 ("Banco: corregida: ") + e.name, juce::dontSendNotification);
            safe->repaint();
        }));
}

void SpectrumEditor::editBankEntryData (int bankIndex) // v0.84: edicion completa desde la biblioteca
{
    if (bankIndex < 0 || bankIndex >= int (refBank.size()))
        return;

    const auto& e0 = refBank[size_t (bankIndex)];

    juce::StringArray knownGenres;
    for (const auto& e : refBank)
        if (e.genre.isNotEmpty() && ! knownGenres.contains (e.genre))
            knownGenres.add (e.genre);
    if (knownGenres.isEmpty())
        knownGenres.add (scUtf8 ("(sin genero)"));

    auto* dialog = new juce::AlertWindow (scUtf8 ("Banco de referencias - editar datos"),
                                          e0.name + "\n\n" + scUtf8 ("Nombre, artista, album, genero, año, tags, valoracion, Key y BPM. "
                                                                      "Se guarda en la biblioteca del plugin (no modifica el archivo de audio). "
                                                                      "Key vacia o BPM 0 quitan el dato; lo escrito queda como [manual]."),
                                          juce::MessageBoxIconType::NoIcon);
    dialog->addTextEditor ("name", e0.name, scUtf8 ("Nombre"));
    dialog->addTextEditor ("artist", e0.artist, scUtf8 ("Artista"));
    dialog->addTextEditor ("album", e0.album, scUtf8 ("Album"));
    dialog->addComboBox ("genre", knownGenres, scUtf8 ("Genero"));
    if (auto* genreBox = dialog->getComboBoxComponent ("genre"))
    {
        genreBox->setEditableText (true);
        genreBox->setScrollWheelEnabled (true);
        genreBox->setText (e0.genre, juce::dontSendNotification);
    }
    dialog->addTextEditor ("year", e0.year > 0 ? juce::String (e0.year) : juce::String(),
                           scUtf8 ("Año"));
    dialog->addTextEditor ("tags", e0.tags, "Tags");
    dialog->addComboBox ("rating", { "Sin valorar", "1 estrella", "2 estrellas",
                                     "3 estrellas", "4 estrellas", "5 estrellas" },
                         scUtf8 ("Valoracion"));
    if (auto* ratingBox = dialog->getComboBoxComponent ("rating"))
    {
        ratingBox->setScrollWheelEnabled (true);
        ratingBox->setSelectedId (1 + juce::jlimit (0, 5, e0.rating), juce::dontSendNotification);
    }
    dialog->addTextEditor ("key", e0.keyTonic >= 0 ? bankKeyName (e0.keyTonic, e0.keyMode) : juce::String(),
                           scUtf8 ("Key (ej. Am, F#, 8A)"));
    dialog->addTextEditor ("bpm", e0.bpm > 1.0f ? juce::String (e0.bpm, 1) : juce::String ("0"), "BPM");
    dialog->addButton (scUtf8 ("Guardar"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton (scUtf8 ("Cancelar"), 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    juce::Component::SafePointer<juce::AlertWindow> safeDialog (dialog);
    dialog->enterModalState (true,
        juce::ModalCallbackFunction::create ([safe, safeDialog, bankIndex] (int result)
        {
            if (result != 1 || ! safe || ! safeDialog)
                return;
            if (bankIndex < 0 || bankIndex >= int (safe->refBank.size()))
                return;

            const juce::String keyText = safeDialog->getTextEditorContents ("key").trim();
            int tonic = -1, mode = -1;
            if (keyText.isNotEmpty() && ! bankParseKeyText (keyText, tonic, mode))
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                        scUtf8 ("Banco de referencias"),
                                                        scUtf8 ("No pude interpretar esa Key. Ejemplos validos: C, Am, F#, F#m, 8A, 11B. No se guardo nada."));
                return;
            }

            auto& e = safe->refBank[size_t (bankIndex)];
            const juce::String newName = safeDialog->getTextEditorContents ("name").trim();
            if (newName.isNotEmpty())
                e.name = newName;
            e.artist = safeDialog->getTextEditorContents ("artist").trim();
            e.album = safeDialog->getTextEditorContents ("album").trim();
            juce::String genreText;
            if (auto* genreBox = safeDialog->getComboBoxComponent ("genre"))
                genreText = genreBox->getText().trim();
            e.genre = (genreText == scUtf8 ("(sin genero)")) ? juce::String() : genreText;
            e.year = juce::jlimit (0, 9999, safeDialog->getTextEditorContents ("year").trim().getIntValue());
            e.tags = safeDialog->getTextEditorContents ("tags").trim();
            if (auto* ratingBox = safeDialog->getComboBoxComponent ("rating"))
                e.rating = juce::jlimit (0, 5, ratingBox->getSelectedId() - 1);

            if (keyText.isEmpty())
            {
                e.keyTonic = -1;
                e.keyMode = -1;
                e.keyConfidence = 0.0f;
                e.keySrc = BankEntry::srcNone;
            }
            else
            {
                e.keyTonic = tonic;
                e.keyMode = mode;
                e.keyConfidence = 1.0f;
                e.keySrc = BankEntry::srcManual;
            }

            const float newBpm = bankParseBpmText (safeDialog->getTextEditorContents ("bpm").trim());
            if (newBpm > 0.0f)
            {
                e.bpm = newBpm;
                e.bpmConfidence = 1.0f;
                e.bpmSrc = BankEntry::srcManual;
            }
            else
            {
                e.bpm = 0.0f;
                e.bpmConfidence = 0.0f;
                e.bpmSrc = BankEntry::srcNone;
            }

            safe->saveRefBank();
            safe->status.setText (scUtf8 ("Banco: datos actualizados: ") + e.name,
                                  juce::dontSendNotification);
            if (safe->refLibraryPanel != nullptr)
                safe->refLibraryPanel->refreshAfterEdit();
            safe->repaint();
        }), true);
}

void SpectrumEditor::showRefBankTable() // v0.82
{
    if (refBank.empty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                scUtf8 ("Banco de referencias"),
                                                scUtf8 ("El banco esta vacio. Agrega archivos o una carpeta desde el menu del engranaje (Banco de referencias)."));
        return;
    }

    juce::String text;
    text << scUtf8 ("Banco de referencias (") << juce::String (int (refBank.size())) << scUtf8 (")\n\n");
    const int shown = juce::jmin (int (refBank.size()), 60);
    for (int i = 0; i < shown; ++i)
    {
        const auto& e = refBank[size_t (i)];
        const juce::String dur = juce::String (int (e.durationSec) / 60) + ":"
            + (int (e.durationSec) % 60 < 10 ? "0" : "") + juce::String (int (e.durationSec) % 60);
        text << juce::String (i + 1) << ". " << e.name.substring (0, 42) << "\n";
        const juce::String keySrcL = bankSourceLabel (e.keySrc);
        const juce::String bpmSrcL = bankSourceLabel (e.bpmSrc);
        text << "   " << scUtf8 ("Key: ") << bankKeyName (e.keyTonic, e.keyMode)
             << (keySrcL.isNotEmpty() ? " [" + keySrcL + "]" : juce::String())
             << " · BPM: " << (e.bpm > 1.0f ? juce::String (e.bpm, 1) : juce::String ("--"))
             << (bpmSrcL.isNotEmpty() ? " [" + bpmSrcL + "]" : juce::String())
             << " · " << scUtf8 ("pico graves: ") << bankFreqLabel (e.lowPeakHz)
             << " · " << scUtf8 ("pico agudos: ") << bankFreqLabel (e.highPeakHz)
             << " · " << dur;
        if (e.genre.isNotEmpty())
            text << " · " << e.genre;
        if (e.year > 0)
            text << " (" << juce::String (e.year) << ")";
        text << "\n";
    }
    if (int (refBank.size()) > shown)
        text << "... " << scUtf8 ("y ") << juce::String (int (refBank.size()) - shown) << scUtf8 (" mas\n");
    text << "\n" << scUtf8 ("Si el archivo trae Key/BPM en sus etiquetas se usan tal cual "
                            "[tag]; si estan en el nombre, [archivo]; si no, se estiman "
                            "por audio [estimado]. Para corregir: engranaje > Banco > "
                            "'Corregir Key/BPM a mano'. El analisis usa un extracto "
                            "central de hasta 75 s.");

    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                            scUtf8 ("Banco de referencias"), text);
}

void SpectrumEditor::showBankRankingMenu() // v0.82
{
    juce::PopupMenu menu;
    const int shown = std::min ({ 12, int (bankRanking.size()), int (bankRankingScores.size()) });
    for (int r = 0; r < shown; ++r)
    {
        const int idx = bankRanking[size_t (r)];
        if (idx < 0 || idx >= int (refBank.size()))
            continue;
        menu.addItem (15501 + r, juce::String (r + 1) + ". " + refBank[size_t (idx)].name.substring (0, 48)
                                  + " — " + juce::String (bankRankingScores[size_t (r)]) + " pts");
    }
    if (shown == 0)
        return;

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                        [safe] (int choice)
    {
        if (! safe || choice < 15501)
            return;
        const int rank = choice - 15501;
        if (rank >= 0 && rank < int (safe->bankRanking.size()))
            safe->loadBankEntry (safe->bankRanking[size_t (rank)]);
    });
}

//==============================================================================
// v0.84: Biblioteca de referencias (ventana grande estilo preset-browser).
// Filtros por genero/carpeta/key/valoracion a la izquierda; a la derecha la
// lista de temas del banco con genero, BPM, Key, LUFS, RMS y estrellas
// clicables (1-5; clic en la misma estrella la quita). Doble clic (o el
// boton Cargar) carga el tema en la ranura activa via loadBankEntry().
namespace
{
    constexpr const char* refLibNoneToken = "\x01none";

    // Columnas de la lista principal: referencia, genero, BPM, key,
    // LUFS, RMS, valoracion. Devuelve rects con x/ancho (y=0, alto=1).
    std::array<juce::Rectangle<int>, 7> refLibColumns (int width)
    {
        static const float fr[8] = { 0.0f, 0.30f, 0.43f, 0.50f, 0.60f, 0.69f, 0.78f, 1.0f };
        std::array<juce::Rectangle<int>, 7> cols;
        for (int i = 0; i < 7; ++i)
        {
            const int x0 = int (float (width) * fr[i]);
            const int x1 = i == 6 ? width : int (float (width) * fr[i + 1]);
            cols[size_t (i)] = { x0, 0, juce::jmax (0, x1 - x0), 1 };
        }
        return cols;
    }

    juce::Path refLibStarPath (juce::Point<float> centre, float radius)
    {
        juce::Path p;
        for (int i = 0; i < 10; ++i)
        {
            const double ang = -juce::MathConstants<double>::pi * 0.5
                             + double (i) * juce::MathConstants<double>::pi / 5.0;
            const double r = (i % 2 == 0) ? double (radius) : double (radius) * 0.48;
            const juce::Point<float> pt (centre.x + float (std::cos (ang) * r),
                                         centre.y + float (std::sin (ang) * r));
            if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
        }
        p.closeSubPath();
        return p;
    }

    juce::String refLibRatingText (int row)
    {
        static const char* texts[] = { "Todas", "5 estrellas", "4+ estrellas", "3+ estrellas", "Sin puntuar" };
        return (row >= 0 && row < 5) ? juce::String (texts[row]) : juce::String();
    }

    juce::String refLibFolderName (const juce::String& path)
    {
        const juce::File parent = juce::File (path).getParentDirectory();
        const juce::String n = parent.getFileName();
        return n.isNotEmpty() ? n : parent.getFullPathName();
    }

    juce::String refLibDb (float v)
    {
        return v > -119.0f ? juce::String (v, 1) : juce::String ("-");
    }
}

//------------------------------------------------------------------------------
// Panel

SpectrumEditor::ReferenceLibraryPanel::ReferenceLibraryPanel (SpectrumEditor& ownerRef)
    : owner (ownerRef)
{
    countLabel.setFont (juce::Font (juce::FontOptions (15.0f)).boldened());
    countLabel.setColour (juce::Label::textColourId, juce::Colour (0xffd7d7d7));
    countLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (countLabel);

    detailLabel.setFont (juce::Font (juce::FontOptions (14.0f)));
    detailLabel.setColour (juce::Label::textColourId, juce::Colour (0xffb5b5b5));
    detailLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (detailLabel);

    tagsCaption.setText ("Tags:", juce::dontSendNotification);
    tagsCaption.setFont (juce::Font (juce::FontOptions (14.0f)));
    tagsCaption.setColour (juce::Label::textColourId, juce::Colour (0xff969696));
    tagsCaption.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (tagsCaption);

    tagsEditor.setFont (juce::Font (juce::FontOptions (14.0f)));
    tagsEditor.setMultiLine (false);
    tagsEditor.setReturnKeyStartsNewLine (false);
    tagsEditor.setTextToShowWhenEmpty (scUtf8 ("ej.: pegadizo, para drive, con sub"), juce::Colour (0xff6d6d6d));
    tagsEditor.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff232323));
    tagsEditor.setColour (juce::TextEditor::textColourId, juce::Colour (0xffd7d7d7));
    tagsEditor.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff383838));
    tagsEditor.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff00e8ff));
    tagsEditor.setTooltip (scUtf8 ("Tags libres del tema (separados por comas). Se guardan en el banco y entran en la busqueda."));
    addAndMakeVisible (tagsEditor);
    tagsEditor.onTextChange = [this]
    {
        if (updatingDetail)
            return;
        const int idx = selectedBankIndex();
        if (idx < 0)
            return;
        owner.refBank[size_t (idx)].tags = tagsEditor.getText().trim();
        mainList.repaint(); // el guardado a disco va en onFocusLost (no en cada tecla)
    };
    tagsEditor.onFocusLost = [this] { owner.saveRefBank(); };

    searchEditor.setFont (juce::Font (juce::FontOptions (14.0f)));
    searchEditor.setMultiLine (false);
    searchEditor.setReturnKeyStartsNewLine (false);
    searchEditor.setTextToShowWhenEmpty (scUtf8 ("Buscar nombre, artista, tag, genero..."), juce::Colour (0xff6d6d6d));
    searchEditor.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff232323));
    searchEditor.setColour (juce::TextEditor::textColourId, juce::Colour (0xffd7d7d7));
    searchEditor.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff383838));
    searchEditor.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff00e8ff));
    searchEditor.setTooltip (scUtf8 ("Busca en nombre, artista, album, genero, tags y ruta."));
    addAndMakeVisible (searchEditor);
    searchEditor.onTextChange = [this] { rebuildList (true); };

    loadButton.setButtonText (scUtf8 ("Cargar referencia"));
    removeButton.setButtonText (scUtf8 ("Quitar del banco"));
    keyBpmButton.setButtonText (scUtf8 ("Corregir Key/BPM..."));
    refreshButton.setButtonText (scUtf8 ("Actualizar LUFS/RMS faltantes"));
    addFilesButton.setButtonText (scUtf8 ("Agregar archivos..."));
    addFolderButton.setButtonText (scUtf8 ("Agregar carpeta..."));
    loadButton.setTooltip (scUtf8 ("Carga el tema seleccionado en la ranura activa (o doble clic en la lista)."));
    keyBpmButton.setTooltip (scUtf8 ("Corrige a mano la Key y/o el BPM del tema seleccionado."));
    refreshButton.setTooltip (scUtf8 ("Mide LUFS y RMS de la cancion completa en los temas que todavia no los tienen, sin perder puntajes, tags ni correcciones manuales."));
    for (auto* b : { &loadButton, &removeButton, &keyBpmButton, &refreshButton, &addFilesButton, &addFolderButton })
    {
        b->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b2b));
        b->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff383838));
        b->setColour (juce::TextButton::textColourOffId, juce::Colour (0xffd7d7d7));
        b->setColour (juce::TextButton::textColourOnId, juce::Colour (0xffffffff));
        addAndMakeVisible (*b);
    }
    loadButton.onClick = [this]
    {
        const int idx = selectedBankIndex();
        if (idx >= 0)
            owner.loadBankEntry (idx);
    };
    removeButton.onClick = [this]
    {
        const int idx = selectedBankIndex();
        if (idx < 0)
            return;
        const juce::String removedName = owner.refBank[size_t (idx)].name;
        owner.refBank.erase (owner.refBank.begin() + idx);
        owner.saveRefBank();
        owner.status.setText (scUtf8 ("Biblioteca: quitada: ") + removedName,
                              juce::dontSendNotification);
        rebuildFilters();
        rebuildList (false);
    };
    keyBpmButton.onClick = [this]
    {
        const int idx = selectedBankIndex();
        if (idx >= 0)
            owner.editBankEntry (idx);
    };
    refreshButton.onClick = [this] { owner.refreshBankLoudness(); };
    addFilesButton.onClick = [this] { owner.chooseBankFiles(); };
    addFolderButton.onClick = [this] { owner.chooseBankFolder(); };

    genreList.setModel (&genreModel);
    folderList.setModel (&folderModel);
    keyList.setModel (&keyModel);
    ratingList.setModel (&ratingModel);
    mainList.setModel (this);
    for (auto* l : { &genreList, &folderList, &keyList, &ratingList })
    {
        l->setMultipleSelectionEnabled (false);
        l->setRowHeight (28); // letra legible sin ser enorme
        l->setColour (juce::ListBox::backgroundColourId, juce::Colour (0xff242424));
        l->setColour (juce::ListBox::outlineColourId, juce::Colour (0xff383838));
        l->setColour (juce::ListBox::textColourId, juce::Colour (0xffc9c9c9));
        addAndMakeVisible (*l);
    }
    mainList.setMultipleSelectionEnabled (false);
    mainList.setRowHeight (42); // fila mas alta para la letra legible
    mainList.setColour (juce::ListBox::backgroundColourId, juce::Colour (0xff242424));
    mainList.setColour (juce::ListBox::outlineColourId, juce::Colour (0xff383838));
    mainList.setColour (juce::ListBox::textColourId, juce::Colour (0xffc9c9c9));
    addAndMakeVisible (mainList);

    tipWindow.toFront (false);
    startTimer (700);
    refreshLibrary();
}

void SpectrumEditor::ReferenceLibraryPanel::refreshLibrary()
{
    lastSignature = bankSignature();
    rebuildFilters();
    rebuildList (false);
}

void SpectrumEditor::ReferenceLibraryPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff1c1c1c));

    const juce::Colour headerCol (0xff8a8a8a);
    g.setFont (juce::Font (juce::FontOptions (12.5f)).boldened()); // titulos legibles (antes 11)
    g.setColour (headerCol);
    const char* filterHeaders[] = { "GENERO", "CARPETA", "KEY", "VALORACION" };
    for (int i = 0; i < 4; ++i)
        g.drawText (scUtf8 (filterHeaders[i]), headerRects[i],
                    juce::Justification::centredLeft, false);

    const auto cols = refLibColumns (mainRect.getWidth());
    const char* mainHeaders[] = { "REFERENCIA", "GENERO", "BPM", "KEY", "LUFS", "RMS", "VALORACION" };
    for (int i = 0; i < 7; ++i)
    {
        juce::Rectangle<int> r (mainRect.getX() + cols[size_t (i)].getX() + 6,
                                mainHeaderRect.getY(), cols[size_t (i)].getWidth() - 8,
                                mainHeaderRect.getHeight());
        g.drawText (scUtf8 (mainHeaders[i]), r, juce::Justification::centredLeft, false);
    }

    if (! detailRect.isEmpty())
    {
        g.setColour (juce::Colour (0xff383838));
        g.drawHorizontalLine (detailRect.getY() - 5, detailRect.getX(), detailRect.getRight());
    }
}

void SpectrumEditor::ReferenceLibraryPanel::resized()
{
    auto r = getLocalBounds().reduced (10, 8);
    auto toolbar = r.removeFromTop (28);
    r.removeFromTop (6);
    auto headers = r.removeFromTop (22);
    r.removeFromTop (4);
    auto bottom = r.removeFromBottom (30);
    r.removeFromBottom (6);
    detailRect = r.removeFromBottom (86);
    r.removeFromBottom (8);

    const int filtersW = juce::jlimit (290, 410, getWidth() * 32 / 100);
    const int gap = 6;
    const int colW = (filtersW - 3 * gap) / 4;
    for (int i = 0; i < 4; ++i)
    {
        filterRects[i] = { r.getX() + i * (colW + gap), r.getY(), colW, r.getHeight() };
        headerRects[i] = { filterRects[i].getX(), headers.getY(), colW, headers.getHeight() };
    }
    mainRect = { r.getX() + filtersW + 12, r.getY(), r.getWidth() - filtersW - 12, r.getHeight() };
    mainHeaderRect = { mainRect.getX(), headers.getY(), mainRect.getWidth(), headers.getHeight() };

    genreList.setBounds (filterRects[0]);
    folderList.setBounds (filterRects[1]);
    keyList.setBounds (filterRects[2]);
    ratingList.setBounds (filterRects[3]);
    mainList.setBounds (mainRect);

    int bx = toolbar.getRight();
    auto placeBtn = [&bx, &toolbar] (juce::TextButton& b, int w)
    {
        bx -= w;
        b.setBounds (bx, toolbar.getY() + 1, w, 26);
        bx -= 6;
    };
    placeBtn (refreshButton, 196);
    placeBtn (addFolderButton, 142);
    placeBtn (addFilesButton, 152);
    countLabel.setBounds (toolbar.getX(), toolbar.getY(), juce::jmax (120, bx - toolbar.getX() - 6), 28);

    detailLabel.setBounds (detailRect.getX(), detailRect.getY(), detailRect.getWidth(), 54);
    const int tagsY = detailRect.getY() + 58;
    tagsCaption.setBounds (detailRect.getX(), tagsY, 58, 26);
    tagsEditor.setBounds (detailRect.getX() + 64, tagsY, detailRect.getWidth() - 64, 26);

    loadButton.setBounds (bottom.getX(), bottom.getY(), 152, 28);
    removeButton.setBounds (bottom.getX() + 158, bottom.getY(), 152, 28);
    keyBpmButton.setBounds (bottom.getX() + 316, bottom.getY(), 176, 28);
    searchEditor.setBounds (bottom.removeFromRight (250));
}

void SpectrumEditor::ReferenceLibraryPanel::timerCallback()
{
    const juce::int64 sig = bankSignature();
    if (sig == lastSignature)
        return;
    lastSignature = sig;
    if (tagsEditor.hasKeyboardFocus (false))
        return; // escribiendo tags: no reconstruir (moveria el cursor)
    if (owner.bankImportActive)
    {
        updateCountLabel();
        return;
    }
    rebuildFilters();
    rebuildList (true);
}

int SpectrumEditor::ReferenceLibraryPanel::selectedBankIndex() const
{
    const int row = mainList.getSelectedRow();
    return (row >= 0 && row < int (filtered.size())) ? filtered[size_t (row)] : -1;
}

juce::int64 SpectrumEditor::ReferenceLibraryPanel::bankSignature() const
{
    juce::uint64 h = 1469598103934665603ULL;
    auto mix = [&h] (juce::uint64 v) { h = (h ^ v) * 1099511628211ULL; };
    for (const auto& e : owner.refBank)
    {
        mix (juce::uint64 (e.path.hashCode ()));
        mix (juce::uint64 (e.rating + 11));
        mix (juce::uint64 (int (e.lufsDb * 10.0f) + 2000));
        mix (juce::uint64 (int (e.bpm * 10.0f)));
        mix (juce::uint64 (e.keyTonic * 31 + e.keyMode + 100));
        mix (juce::uint64 (e.tags.hashCode ()));
        mix (juce::uint64 (e.genre.hashCode ()));
    }
    mix (juce::uint64 (owner.bankImportActive ? 1 : 0));
    if (owner.bankImportActive)
        mix (juce::uint64 (owner.bankImportDone.load () + 7));
    return juce::int64 (h);
}

void SpectrumEditor::ReferenceLibraryPanel::updateCountLabel()
{
    juce::String t;
    t << scUtf8 ("Biblioteca de referencias — ") << owner.refBank.size() << scUtf8 (" temas");
    if (! filtered.empty() && int (filtered.size()) != int (owner.refBank.size()))
        t << " (" << filtered.size() << scUtf8 (" visibles)");
    if (owner.bankImportActive)
        t << " · " << scUtf8 ("analizando ") << owner.bankImportDone.load ()
          << "/" << owner.bankImportTotal << "...";
    countLabel.setText (t, juce::dontSendNotification);
}

void SpectrumEditor::ReferenceLibraryPanel::rebuildFilters()
{
    rebuilding = true;

    auto curValue = [] (juce::ListBox& l, const juce::StringArray& vals)
    {
        const int r = l.getSelectedRow();
        return (r >= 0 && r < vals.size()) ? vals[r] : juce::String();
    };
    const juce::String oldG = curValue (genreList, genreValues);
    const juce::String oldF = curValue (folderList, folderValues);
    const juce::String oldK = curValue (keyList, keyValues);
    const int oldR = ratingList.getSelectedRow();

    genreItems = { "Todos" };
    genreValues = { "" };
    folderItems = { "Todas" };
    folderValues = { "" };
    keyItems = { "Todas" };
    keyValues = { "" };

    juce::StringArray genres, folderPaths, keys;
    for (const auto& e : owner.refBank)
    {
        if (! genres.contains (e.genre))
            genres.add (e.genre);
        juce::String fp = juce::File (e.path).getParentDirectory().getFullPathName();
        if (fp.isEmpty())
            fp = juce::String (refLibNoneToken);
        if (! folderPaths.contains (fp))
            folderPaths.add (fp);
        if (e.keyTonic >= 0)
        {
            const juce::String kn = bankKeyName (e.keyTonic, e.keyMode);
            if (! keys.contains (kn))
                keys.add (kn);
        }
    }
    genres.sort (true);
    folderPaths.sort (true);
    keys.sort (true);

    for (const auto& g : genres)
    {
        genreItems.add (g.isEmpty() ? scUtf8 ("(sin genero)") : g);
        genreValues.add (g.isEmpty() ? juce::String (refLibNoneToken) : g);
    }
    for (const auto& fp : folderPaths)
    {
        folderItems.add (fp == refLibNoneToken ? scUtf8 ("(sin carpeta)")
                                               : refLibFolderName (fp + "/dummy"));
        folderValues.add (fp);
    }
    {
        // "(sin key)" va al final si hay temas sin key detectada.
        bool anyNoKey = false;
        for (const auto& e : owner.refBank)
            anyNoKey = anyNoKey || e.keyTonic < 0;
        for (const auto& k : keys)
        {
            keyItems.add (k);
            keyValues.add (k);
        }
        if (anyNoKey)
        {
            keyItems.add (scUtf8 ("(sin key)"));
            keyValues.add (juce::String (refLibNoneToken));
        }
    }

    auto restore = [] (juce::ListBox& l, const juce::StringArray& vals, const juce::String& old)
    {
        int idx = vals.indexOf (old);
        if (idx < 0 || idx >= vals.size())
            idx = 0;
        l.selectRow (idx, false, false);
        l.updateContent();
    };
    restore (genreList, genreValues, oldG);
    restore (folderList, folderValues, oldF);
    restore (keyList, keyValues, oldK);
    ratingList.selectRow (juce::jlimit (0, 4, oldR), false, false);
    ratingList.updateContent();

    rebuilding = false;
}

void SpectrumEditor::ReferenceLibraryPanel::rebuildList (bool keepSelection)
{
    const int prev = keepSelection ? selectedBankIndex() : -1;

    auto valueAt = [] (juce::ListBox& l, const juce::StringArray& vals)
    {
        const int r = l.getSelectedRow();
        return (r >= 0 && r < vals.size()) ? vals[r] : juce::String();
    };
    const juce::String g = valueAt (genreList, genreValues);
    const juce::String f = valueAt (folderList, folderValues);
    const juce::String k = valueAt (keyList, keyValues);
    const int ratingKind = juce::jlimit (0, 4, ratingList.getSelectedRow());
    const juce::String search = searchEditor.getText().trim().toLowerCase();

    filtered.clear();
    for (int i = 0; i < int (owner.refBank.size()); ++i)
    {
        const auto& e = owner.refBank[size_t (i)];

        if (! g.isEmpty())
        {
            if (g == refLibNoneToken)
            {
                if (! e.genre.isEmpty())
                    continue;
            }
            else if (e.genre != g)
                continue;
        }
        if (! f.isEmpty())
        {
            juce::String fp = juce::File (e.path).getParentDirectory().getFullPathName();
            if (fp.isEmpty())
                fp = juce::String (refLibNoneToken);
            if (fp != f)
                continue;
        }
        if (! k.isEmpty())
        {
            if (k == refLibNoneToken)
            {
                if (e.keyTonic >= 0)
                    continue;
            }
            else if (e.keyTonic < 0 || bankKeyName (e.keyTonic, e.keyMode) != k)
                continue;
        }
        switch (ratingKind)
        {
            case 1: if (e.rating != 5) continue; break;
            case 2: if (e.rating < 4) continue; break;
            case 3: if (e.rating < 3) continue; break;
            case 4: if (e.rating != 0) continue; break;
            default: break;
        }
        if (search.isNotEmpty())
        {
            juce::String hay;
            hay << e.name << " " << e.artist << " " << e.album << " " << e.genre
                << " " << e.tags << " " << e.path;
            if (! hay.toLowerCase().contains (search))
                continue;
        }
        filtered.push_back (i);
    }

    mainList.updateContent();

    int selRow = -1;
    if (prev >= 0)
        for (int r = 0; r < int (filtered.size()); ++r)
            if (filtered[size_t (r)] == prev)
                selRow = r;
    if (selRow < 0 && ! filtered.empty())
        selRow = 0;
    mainList.selectRow (selRow, false, false);

    updateCountLabel();
    updateDetail();
}

void SpectrumEditor::ReferenceLibraryPanel::updateDetail()
{
    updatingDetail = true;
    const int idx = selectedBankIndex();
    loadButton.setEnabled (idx >= 0);
    removeButton.setEnabled (idx >= 0);
    keyBpmButton.setEnabled (idx >= 0);
    tagsEditor.setEnabled (idx >= 0);

    if (idx < 0)
    {
        detailLabel.setText (owner.refBank.empty()
                                 ? scUtf8 ("El banco esta vacio: usa \"Agregar archivos...\" o \"Agregar carpeta...\" para sumar temas (se analizan solos: genero, BPM, Key, LUFS y RMS).")
                                 : scUtf8 ("Sin resultados con estos filtros."),
                             juce::dontSendNotification);
        tagsEditor.setText ({}, juce::dontSendNotification);
        updatingDetail = false;
        return;
    }

    const auto& e = owner.refBank[size_t (idx)];
    juce::String t;
    t << e.name << "\n";
    juce::String sub;
    if (e.artist.isNotEmpty()) sub << e.artist;
    if (e.album.isNotEmpty()) sub << (sub.isNotEmpty() ? " · " : "") << e.album;
    if (e.year > 0) sub << (sub.isNotEmpty() ? " · " : "") << e.year;
    if (e.durationSec > 0.0)
    {
        const int mins = int (e.durationSec) / 60;
        const int secs = int (e.durationSec) % 60;
        sub << (sub.isNotEmpty() ? " · " : "") << mins << ":" << (secs < 10 ? "0" : "") << secs;
    }
    if (sub.isNotEmpty())
        t << sub << "\n";
    t << juce::File (e.path).getFileName ();
    if (e.keySrc == BankEntry::srcManual)
        t << " · Key/BPM manual";
    detailLabel.setText (t, juce::dontSendNotification);
    detailLabel.setTooltip (e.path);
    tagsEditor.setText (e.tags, juce::dontSendNotification);
    updatingDetail = false;
}

//------------------------------------------------------------------------------
// Modelo de la lista principal

int SpectrumEditor::ReferenceLibraryPanel::getNumRows()
{
    return int (filtered.size());
}

void SpectrumEditor::ReferenceLibraryPanel::paintListBoxItem (int row, juce::Graphics& g,
                                                              int width, int height,
                                                              bool rowIsSelected)
{
    // Fallback si una fila no tuviera componente (normalmente dibuja la fila).
    if (rowIsSelected)
        g.fillAll (juce::Colour (0xff454545));
    if (row >= 0 && row < int (filtered.size()))
    {
        g.setColour (rowIsSelected ? juce::Colours::white : juce::Colour (0xffd7d7d7));
        g.setFont (juce::Font (juce::FontOptions (14.0f)));
        g.drawText (owner.refBank[size_t (filtered[size_t (row)])].name,
                    juce::Rectangle<int> (8, 0, width - 16, height),
                    juce::Justification::centredLeft, false);
    }
}

juce::Component* SpectrumEditor::ReferenceLibraryPanel::refreshComponentForRow (int row, bool, juce::Component* existing)
{
    if (row < 0 || row >= int (filtered.size()))
    {
        delete existing;
        return nullptr;
    }
    auto* rc = dynamic_cast<RowComponent*> (existing);
    if (rc == nullptr)
    {
        delete existing;
        rc = new RowComponent (*this);
    }
    rc->bankIndex = filtered[size_t (row)];
    rc->row = row;
    rc->repaint();
    return rc;
}

void SpectrumEditor::ReferenceLibraryPanel::selectedRowsChanged (int)
{
    updateDetail();
}

//------------------------------------------------------------------------------
// Fila: columnas + estrellas

void SpectrumEditor::ReferenceLibraryPanel::drawRow (RowComponent& rc, juce::Graphics& g)
{
    const int idx = rc.bankIndex;
    if (idx < 0 || idx >= int (owner.refBank.size()))
        return;
    const auto& e = owner.refBank[size_t (idx)];
    const bool selected = mainList.getSelectedRow() == rc.row;
    const int w = rc.getWidth();
    const int h = rc.getHeight();

    g.fillAll (selected ? juce::Colour (0xff454545)
                        : (rc.row % 2 == 0 ? juce::Colour (0xff262626)
                                           : juce::Colour (0xff222222)));
    g.setColour (juce::Colour (0xff383838));
    g.drawHorizontalLine (h - 1, 0.0f, float (w));

    const juce::Colour mainText = selected ? juce::Colours::white : juce::Colour (0xffd7d7d7);
    const juce::Colour dimText = selected ? juce::Colour (0xffc9c9c9) : juce::Colour (0xff969696);
    const auto cols = refLibColumns (w);

    // Nombre (+ subtitulo: tags, o artista si no hay tags).
    const juce::String subtitle = e.tags.isNotEmpty() ? e.tags : e.artist;
    g.setColour (mainText);
    g.setFont (juce::Font (juce::FontOptions (14.0f)));
    if (subtitle.isNotEmpty())
    {
        g.drawText (e.name, juce::Rectangle<int> (cols[0].getX() + 8, 4, cols[0].getWidth() - 14, 18),
                    juce::Justification::centredLeft, false);
        g.setColour (dimText);
        g.setFont (juce::Font (juce::FontOptions (12.0f)));
        g.drawText (subtitle, juce::Rectangle<int> (cols[0].getX() + 8, 24, cols[0].getWidth() - 14, 15),
                    juce::Justification::centredLeft, false);
    }
    else
    {
        g.drawText (e.name, juce::Rectangle<int> (cols[0].getX() + 8, 0, cols[0].getWidth() - 14, h),
                    juce::Justification::centredLeft, false);
    }

    g.setFont (juce::Font (juce::FontOptions (13.0f)));
    g.setColour (e.genre.isNotEmpty() ? mainText : dimText);
    g.drawText (e.genre.isEmpty() ? juce::String ("-") : e.genre,
                juce::Rectangle<int> (cols[1].getX() + 6, 0, cols[1].getWidth() - 10, h),
                juce::Justification::centredLeft, false);

    g.setColour (dimText);
    g.drawText (e.bpm > 1.0f ? juce::String (e.bpm, e.bpm == float (int (e.bpm)) ? 0 : 1) : juce::String ("-"),
                juce::Rectangle<int> (cols[2].getX() + 6, 0, cols[2].getWidth() - 8, h),
                juce::Justification::centredLeft, false);
    g.setColour (e.keyTonic >= 0 ? mainText : dimText);
    g.drawText (e.keyTonic >= 0 ? bankKeyName (e.keyTonic, e.keyMode) : juce::String ("-"),
                juce::Rectangle<int> (cols[3].getX() + 6, 0, cols[3].getWidth() - 10, h),
                juce::Justification::centredLeft, false);
    g.setColour (e.lufsDb > -119.0f ? mainText : dimText);
    g.drawText (refLibDb (e.lufsDb),
                juce::Rectangle<int> (cols[4].getX() + 6, 0, cols[4].getWidth() - 8, h),
                juce::Justification::centredLeft, false);
    g.setColour (e.rmsDb > -119.0f ? mainText : dimText);
    g.drawText (refLibDb (e.rmsDb),
                juce::Rectangle<int> (cols[5].getX() + 6, 0, cols[5].getWidth() - 8, h),
                juce::Justification::centredLeft, false);

    // Estrellas 1-5 (clicables; ver rowClicked).
    const juce::Colour accent = owner.accentColour();
    const int pitch = 21;
    const int total = pitch * 5;
    const int startX = cols[6].getX() + (cols[6].getWidth() - total) / 2;
    for (int s = 0; s < 5; ++s)
    {
        const juce::Point<float> c (float (startX + s * pitch + pitch / 2), float (h) * 0.5f);
        const juce::Path star = refLibStarPath (c, 8.0f);
        if (s < e.rating)
        {
            g.setColour (accent);
            g.fillPath (star);
        }
        else
        {
            g.setColour (dimText.withAlpha (0.55f));
            g.strokePath (star, juce::PathStrokeType (1.2f));
        }
    }
}

void SpectrumEditor::ReferenceLibraryPanel::rowClicked (RowComponent& rc, const juce::MouseEvent& e, bool doubleClick)
{
    const int idx = rc.bankIndex;
    if (idx < 0 || idx >= int (owner.refBank.size()))
        return;

    mainList.selectRow (rc.row, false, true);

    if (e.mods.isRightButtonDown()) // v0.84: click derecho abre el menu de la fila
    {
        showRowContextMenu (rc, e);
        return;
    }

    const auto cols = refLibColumns (rc.getWidth());
    const int pitch = 21;
    const int total = pitch * 5;
    const int startX = cols[6].getX() + (cols[6].getWidth() - total) / 2;
    const juce::Point<int> p = e.getPosition();
    if (p.x >= startX - 2 && p.x < startX + total + 2)
    {
        if (doubleClick)
            return; // en las estrellas el doble clic no carga
        const int star = juce::jlimit (1, 5, (p.x - startX) / pitch + 1);
        auto& entry = owner.refBank[size_t (idx)];
        entry.rating = entry.rating == star ? 0 : star;
        owner.saveRefBank();
        rebuildList (true);
        return;
    }

    if (doubleClick)
        owner.loadBankEntry (idx);
}

void SpectrumEditor::ReferenceLibraryPanel::RowComponent::paint (juce::Graphics& g)
{
    panel.drawRow (*this, g);
}

void SpectrumEditor::ReferenceLibraryPanel::RowComponent::mouseDown (const juce::MouseEvent& e)
{
    panel.rowClicked (*this, e, false);
}

void SpectrumEditor::ReferenceLibraryPanel::RowComponent::mouseDoubleClick (const juce::MouseEvent& e)
{
    panel.rowClicked (*this, e, true);
}

void SpectrumEditor::ReferenceLibraryPanel::showRowContextMenu (RowComponent& rc, const juce::MouseEvent& e)
{
    const int idx = rc.bankIndex;
    if (idx < 0 || idx >= int (owner.refBank.size()))
        return;
    (void) e;

    juce::PopupMenu menu;
    menu.addItem (1, scUtf8 ("Editar datos\u2026"));
    menu.addItem (2, scUtf8 ("Cargar referencia"));
    menu.addItem (3, scUtf8 ("Quitar del banco"));

    juce::Component::SafePointer<ReferenceLibraryPanel> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&rc).withMousePosition(),
        juce::ModalCallbackFunction::create ([safe, idx] (int result)
        {
            if (! safe || idx < 0 || idx >= int (safe->owner.refBank.size()))
                return;
            if (result == 1)
                safe->owner.editBankEntryData (idx);
            else if (result == 2)
                safe->owner.loadBankEntry (idx);
            else if (result == 3)
            {
                const juce::String removedName = safe->owner.refBank[size_t (idx)].name;
                safe->owner.refBank.erase (safe->owner.refBank.begin() + idx);
                safe->owner.saveRefBank();
                safe->owner.status.setText (scUtf8 ("Biblioteca: quitada: ") + removedName,
                                            juce::dontSendNotification);
                safe->rebuildFilters();
                safe->rebuildList (false);
            }
        }));
}

void SpectrumEditor::ReferenceLibraryPanel::refreshAfterEdit()
{
    rebuildFilters();
    rebuildList (true);
}

//------------------------------------------------------------------------------
// Modelos de las listas de filtro

int SpectrumEditor::ReferenceLibraryPanel::FilterModel::getNumRows()
{
    switch (kind)
    {
        case 0: return panel.genreItems.size();
        case 1: return panel.folderItems.size();
        case 2: return panel.keyItems.size();
        default: return 5;
    }
}

void SpectrumEditor::ReferenceLibraryPanel::FilterModel::paintListBoxItem (int row, juce::Graphics& g,
                                                                           int, int height,
                                                                           bool rowIsSelected)
{
    juce::String text;
    switch (kind)
    {
        case 0: text = (row >= 0 && row < panel.genreItems.size()) ? panel.genreItems[row] : juce::String(); break;
        case 1: text = (row >= 0 && row < panel.folderItems.size()) ? panel.folderItems[row] : juce::String(); break;
        case 2: text = (row >= 0 && row < panel.keyItems.size()) ? panel.keyItems[row] : juce::String(); break;
        default: text = refLibRatingText (row); break;
    }

    if (rowIsSelected)
    {
        g.fillAll (juce::Colour (0xffd8d8d8));
        g.setColour (juce::Colour (0xff1a1a1a));
    }
    else
    {
        g.setColour (text.startsWith ("(") ? juce::Colour (0xff7d7d7d)
                                           : juce::Colour (0xffc9c9c9));
    }
    g.setFont (juce::Font (juce::FontOptions (14.0f)));
    g.drawText (text, juce::Rectangle<int> (8, 0, g.getClipBounds().getWidth() - 12, height),
                juce::Justification::centredLeft, false);
}

void SpectrumEditor::ReferenceLibraryPanel::FilterModel::selectedRowsChanged (int)
{
    if (! panel.rebuilding)
        panel.rebuildList (true);
}

//==============================================================================
// Ventana de la biblioteca

// v0.84: barra de titulo propia oscura para las ventanas del plugin; con la
// barra nativa de Windows salia blanca y no combinaba con la interfaz.
class DarkTitleLookAndFeel : public ScMenuLookAndFeel // v0.84: hereda el tema de menus neutro para los popups dentro de estas ventanas
{
public:
    DarkTitleLookAndFeel ()
    {
        getCurrentColourScheme().setUIColour (juce::LookAndFeel_V4::ColourScheme::widgetBackground,
                                              juce::Colour (0xff2e2e2e)); // v0.84: botones de titulo neutros, sin el azulado default
    }

    void drawDocumentWindowTitleBar (juce::DocumentWindow& window, juce::Graphics& g,
                                     int w, int h, int titleX, int titleW,
                                     const juce::Image*, bool) override
    {
        g.fillAll (juce::Colour (0xff202020));
        g.setColour (juce::Colour (0xff3a3a3a));
        g.drawHorizontalLine (h - 1, 0.0f, float (w));
        g.setColour (juce::Colour (0xffc9c9c9));
        g.setFont (juce::FontOptions (float (h) * 0.52f));
        g.drawText (window.getName(), titleX, 0, titleW, h, juce::Justification::centredLeft);
    }
};

class RefLibraryWindow : public juce::DocumentWindow
{
public:
    RefLibraryWindow (SpectrumEditor& o, juce::Component& panel)
        : DocumentWindow (scUtf8 ("Biblioteca de referencias — Ultimate Reference"),
                          juce::Colour (0xff1a1a1a),
                          DocumentWindow::closeButton),
          owner (o)
    {
        setLookAndFeel (&titleLookAndFeel);
        setUsingNativeTitleBar (false); // v0.84: sin barra blanca nativa de Windows
        setTitleBarHeight (26);
        if (auto* cb = getCloseButton()) // v0.84: la X neutra (antes fondo azulado y X roja del tema default)
        {
            cb->setColour (juce::TextButton::buttonColourId,   juce::Colour (0xff2e2e2e));
            cb->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff454545));
            cb->setColour (juce::TextButton::textColourOffId,  juce::Colour (0xffd0d0d0));
            cb->setColour (juce::TextButton::textColourOnId,   juce::Colour (0xffffffff));
        }
        setContentNonOwned (&panel, false);
        setResizable (true, true);
        setResizeLimits (740, 420, 2400, 1600);
        setSize (1120, 640);
    }

    void closeButtonPressed() override { owner.refLibraryWindowClosed(); }

private:
    DarkTitleLookAndFeel titleLookAndFeel;
    SpectrumEditor& owner;
};


//==============================================================================
// v0.84: Biblioteca de presets (integradas + personales). Reemplaza el menu
// desplegable de carpetas del selector de presets.
SpectrumEditor::PresetLibraryPanel::PresetLibraryPanel (SpectrumEditor& ownerRef)
    : owner (ownerRef)
{
    setOpaque (true);

    search.setTextToShowWhenEmpty (scUtf8 ("Buscar preset, genero, artista, album..."), juce::Colours::grey);
    search.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff232323));
    search.setColour (juce::TextEditor::textColourId,       juce::Colour (0xffececec));
    search.setColour (juce::TextEditor::outlineColourId,    juce::Colour (0xff3a3a3a));
    search.setFont (juce::Font (14.0f)); // v0.84: letra legible (un punto menor)
    search.onTextChange = [this] { rebuildRows(); };
    addAndMakeVisible (search);

    originFilter.addItem (scUtf8 ("Todos"), 1);
    originFilter.addItem ("factory", 2); // v0.84: origen en la biblioteca = factory/user
    originFilter.addItem ("user", 3);
    originFilter.setSelectedId (1, juce::dontSendNotification);
    originFilter.onChange = [this] { rebuildRows(); };
    addAndMakeVisible (originFilter);
    genreFilter.onChange = [this] { rebuildRows(); };
    addAndMakeVisible (genreFilter);
    artistFilter.onChange = [this] { rebuildRows(); };
    addAndMakeVisible (artistFilter);
    for (auto* b : { &genreFilter, &artistFilter, &originFilter })
    {
        b->setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff232323));
        b->setColour (juce::ComboBox::outlineColourId,    juce::Colour (0xff3a3a3a));
        b->setColour (juce::ComboBox::textColourId,       juce::Colour (0xffececec));
        b->setColour (juce::ComboBox::arrowColourId,      juce::Colour (0xffeea63a));
    }

    list.setModel (this);
    list.setColour (juce::ListBox::backgroundColourId, juce::Colour (0xff242424));
    list.setColour (juce::ListBox::outlineColourId,    juce::Colour (0xff3a3a3a));
    list.setMultipleSelectionEnabled (false);
    list.setRowHeight (24); // v0.84: fila para letra 14 (un punto menor que antes)
    addAndMakeVisible (list);

    loadButton.setButtonText (scUtf8 ("Cargar preset"));
    loadButton.setTooltip (scUtf8 ("Carga el preset seleccionado (doble click en la lista tambien)"));
    loadButton.onClick = [this] { loadRow (selectedRow()); };
    addAndMakeVisible (loadButton);

    attachButton.setButtonText (scUtf8 ("Adjuntar audio (metadatos)..."));
    attachButton.setTooltip (scUtf8 ("Extrae genero/artista/album/BPM/key y LUFS/RMS de un audio una sola vez y los guarda con el preset; despues no hace falta el archivo"));
    attachButton.onClick = [this] { attachAudioToRow (selectedRow()); };
    addAndMakeVisible (attachButton);

    statusLabel.setColour (juce::Label::textColourId, juce::Colour (0xff9c9c9c));
    statusLabel.setFont (juce::Font (13.0f)); // v0.84
    addAndMakeVisible (statusLabel);

    refreshLibrary();
}

void SpectrumEditor::PresetLibraryPanel::refreshLibrary()
{
    rebuildRows();
}

int SpectrumEditor::PresetLibraryPanel::getNumRows()
{
    return int (rows.size());
}

void SpectrumEditor::PresetLibraryPanel::rebuildRows()
{
    owner.syncCustomPresetsFromDisk();

    // Filtro de generos: todos los conocidos (integradas ya traen el suyo).
    juce::StringArray genres;
    auto addGenre = [&genres] (juce::String g)
    {
        g = g.trim();
        bool dup = false;
        for (const auto& e : genres)
            if (e.equalsIgnoreCase (g)) { dup = true; break; }
        if (g.isNotEmpty() && ! dup)
            genres.add (g);
    };
    for (const auto& sp : owner.songPresets)
        addGenre (sp.genre.isNotEmpty() ? sp.genre : juce::String ("General"));
    for (int i = 0; i < owner.customPresets.size(); ++i)
        addGenre (owner.customPresets.genreAt (i));

    const auto prevGenre = genreFilter.getText();
    genreFilter.clear (juce::dontSendNotification);
    genreFilter.addItem (scUtf8 ("Todos los generos"), 1);
    for (int i = 0; i < genres.size(); ++i)
        genreFilter.addItem (genres[i], i + 2);
    int prevId = 1;
    for (int i = 0; i < genreFilter.getNumItems(); ++i)
        if (genreFilter.getItemText (i).equalsIgnoreCase (prevGenre)) { prevId = genreFilter.getItemId (i); break; }
    genreFilter.setSelectedId (prevId, juce::dontSendNotification);

    // v0.84: titulo y artista separados. Integradas: "Artista — “Titulo”";
    // personales: artista guardado en el preset o en PresetMeta.json.
    auto splitName = [] (const juce::String& full, juce::String& artistOut, juce::String& titleOut)
    {
        const juce::String dash = juce::String::fromUTF8 (" \xe2\x80\x94 ");
        int pos = full.indexOf (dash);
        if (pos > 0)
        {
            artistOut = full.substring (0, pos).trim();
            titleOut = full.substring (pos + dash.length()).trim();
        }
        else if ((pos = full.indexOf (" - ")) > 0)
        {
            artistOut = full.substring (0, pos).trim();
            titleOut = full.substring (pos + 3).trim();
        }
        else
        {
            artistOut.clear();
            titleOut = full;
        }
    };

    juce::StringArray artists;
    auto addArtist = [&artists] (juce::String a)
    {
        a = a.trim();
        bool dup = false;
        for (const auto& e : artists)
            if (e.equalsIgnoreCase (a)) { dup = true; break; }
        if (a.isNotEmpty() && ! dup)
            artists.add (a);
    };
    for (const auto& sp : owner.songPresets)
    {
        juce::String a, t;
        splitName (sp.name, a, t);
        addArtist (a);
    }
    for (int i = 0; i < owner.customPresets.size(); ++i)
    {
        addArtist (owner.customPresets.artistAt (i));
        juce::String a, t;
        splitName (owner.customPresets.get (i)["name"].toString(), a, t);
        addArtist (a);
    }
    for (const auto& m : owner.presetMeta)
        addArtist (m.artist);

    const auto prevArtist = artistFilter.getText();
    artistFilter.clear (juce::dontSendNotification);
    artistFilter.addItem (scUtf8 ("Todos los artistas"), 1);
    for (int i = 0; i < artists.size(); ++i)
        artistFilter.addItem (artists[i], i + 2);
    int prevArtistId = 1;
    for (int i = 0; i < artistFilter.getNumItems(); ++i)
        if (artistFilter.getItemText (i).equalsIgnoreCase (prevArtist)) { prevArtistId = artistFilter.getItemId (i); break; }
    artistFilter.setSelectedId (prevArtistId, juce::dontSendNotification);

    const auto q = search.getText().trim().toLowerCase();
    const auto selGenre = genreFilter.getText();
    const bool allGenres = genreFilter.getSelectedId() == 1;
    const auto selArtist = artistFilter.getText();
    const bool allArtists = artistFilter.getSelectedId() == 1;
    const int wantOrigin = originFilter.getSelectedId(); // 1 todos, 2 factory, 3 user

    auto metaSearchText = [this] (const juce::String& key)
    {
        juce::String t;
        const int mi = owner.presetMetaIndex (key);
        if (mi >= 0)
        {
            const auto& m = owner.presetMeta[size_t (mi)];
            t = m.artist + " " + m.album + " " + m.genre + " " + m.keyText + " " + m.sourceName;
        }
        return t;
    };
    auto passes = [&] (const juce::String& name, const juce::String& artist, const juce::String& genre, const juce::String& key)
    {
        if (! allGenres && ! genre.equalsIgnoreCase (selGenre))
            return false;
        if (! allArtists && ! artist.equalsIgnoreCase (selArtist))
            return false;
        if (q.isEmpty())
            return true;
        return (name + " " + artist + " " + genre + " " + metaSearchText (key)).toLowerCase().contains (q);
    };

    rows.clear();
    if (wantOrigin == 1 && allArtists && (q.isEmpty() || juce::String ("sin preset").contains (q)))
    {
        Row r;
        r.key = "none"; r.name = scUtf8 ("Sin preset"); r.genre = "-"; r.origin = "-"; r.comboId = 1;
        rows.push_back (r);
    }
    if (wantOrigin != 3)
    {
        for (int i = 0; i < int (owner.songPresets.size()); ++i)
        {
            const auto& sp = owner.songPresets[size_t (i)];
            const auto genre = sp.genre.isNotEmpty() ? sp.genre : juce::String ("General");
            const auto key = "b:" + juce::String (i);
            juce::String parsedArtist, parsedTitle;
            splitName (sp.name, parsedArtist, parsedTitle);
            const int mi = owner.presetMetaIndex (key);
            const juce::String artist = (mi >= 0 && owner.presetMeta[size_t (mi)].artist.isNotEmpty())
                                      ? owner.presetMeta[size_t (mi)].artist : parsedArtist;
            const juce::String title = parsedArtist.isNotEmpty() ? parsedTitle : sp.name;
            if (passes (title, artist, genre, key))
                rows.push_back ({ key, title, artist, genre, "factory", i + 2, -1, false });
        }
    }
    if (wantOrigin != 2)
    {
        for (int i = 0; i < owner.customPresets.size(); ++i)
        {
            const auto name = owner.customPresets.get (i)["name"].toString(); // nameAt es privado; mismo acceso que el menu de presets
            const auto genre = owner.customPresets.genreAt (i);
            const auto key = "c:" + genre + "/" + name;
            juce::String parsedArtist, parsedTitle;
            splitName (name, parsedArtist, parsedTitle);
            const int mi = owner.presetMetaIndex (key);
            juce::String artist = (mi >= 0 && owner.presetMeta[size_t (mi)].artist.isNotEmpty())
                                ? owner.presetMeta[size_t (mi)].artist
                                : owner.customPresets.artistAt (i);
            if (artist.isEmpty())
                artist = parsedArtist;
            const juce::String title = parsedArtist.isNotEmpty() ? parsedTitle : name;
            if (passes (title, artist, genre, key))
                rows.push_back ({ key, title, artist, genre, "user", 10000 + i, i,
                                   owner.customPresets.isFavoriteAt (i) });
        }
    }

    list.updateContent();
    for (int i = 0; i < int (rows.size()); ++i)
        if (rows[size_t (i)].comboId == owner.songs.getSelectedId())
        {
            list.selectRow (i, juce::dontSendNotification);
            break;
        }
    statusLabel.setText (juce::String (rows.size()) + scUtf8 (" presets"), juce::dontSendNotification);
}

int SpectrumEditor::PresetLibraryPanel::selectedRow() const
{
    return list.getSelectedRow();
}

void SpectrumEditor::PresetLibraryPanel::loadRow (int row)
{
    if (! juce::isPositiveAndBelow (row, int (rows.size())))
        return;
    owner.songs.setSelectedId (rows[size_t (row)].comboId, juce::sendNotificationSync);
    owner.presetLibraryWindowClosed();
}

void SpectrumEditor::PresetLibraryPanel::attachAudioToRow (int row)
{
    if (! juce::isPositiveAndBelow (row, int (rows.size())))
        return;
    const auto key = rows[size_t (row)].key;
    if (key == "none")
        return;

    auto chooser = std::make_shared<juce::FileChooser> (
        scUtf8 ("Audio para extraer metadatos del preset"),
        juce::File{},
        "*.wav;*.aif;*.aiff;*.mp3;*.flac;*.m4a;*.ogg");
    juce::Component::SafePointer<PresetLibraryPanel> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode
                            | juce::FileBrowserComponent::canSelectFiles,
        [safe, chooser, key] (const juce::FileChooser& c)
        {
            if (! safe)
                return;
            const auto file = c.getResult();
            if (! file.existsAsFile())
                return;

            safe->statusLabel.setText (scUtf8 ("Analizando audio para metadatos..."), juce::dontSendNotification);
            std::thread ([safe, file, key]
            {
                BankEntry e;
                const bool ok = SpectrumEditor::analyseBankFile (file, e);
                juce::MessageManager::callAsync ([safe, file, key, e, ok]
                {
                    if (! safe)
                        return;
                    if (! ok)
                    {
                        safe->statusLabel.setText (scUtf8 ("No se pudo analizar el audio"), juce::dontSendNotification);
                        return;
                    }
                    auto& m = safe->owner.getOrCreatePresetMeta (key);
                    if (e.genre.isNotEmpty())  m.genre = e.genre;
                    if (e.artist.isNotEmpty()) m.artist = e.artist;
                    if (e.album.isNotEmpty())  m.album = e.album;
                    if (e.bpm > 0.0f)          m.bpm = e.bpm;
                    if (e.keyTonic >= 0)       m.keyText = SpectrumEditor::bankKeyName (e.keyTonic, e.keyMode);
                    if (e.lufsDb > -119.0f)    m.lufsDb = e.lufsDb;
                    if (e.rmsDb > -119.0f)     m.rmsDb = e.rmsDb;
                    m.sourceName = file.getFileName();
                    safe->owner.savePresetMeta();
                    safe->rebuildRows();
                    safe->statusLabel.setText (scUtf8 ("Metadatos guardados: ya no hace falta el audio"), juce::dontSendNotification);
                });
            }).detach();
        });
}

void SpectrumEditor::PresetLibraryPanel::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (! juce::isPositiveAndBelow (row, int (rows.size())))
        return;
    const int ratingX = int (0.87f * float (list.getWidth())); // v0.84: click en las estrellas cicla 1..5 -> 0
    if (e.x >= ratingX)
    {
        auto& m = owner.getOrCreatePresetMeta (rows[size_t (row)].key);
        m.rating = m.rating >= 5 ? 0 : m.rating + 1;
        owner.savePresetMeta();
        list.repaint();
    }
}

void SpectrumEditor::PresetLibraryPanel::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    loadRow (row);
}

void SpectrumEditor::PresetLibraryPanel::paintListBoxItem (int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected)
{
    if (! juce::isPositiveAndBelow (rowNumber, int (rows.size())))
        return;
    const auto& r = rows[size_t (rowNumber)];

    if (rowIsSelected)
        g.setColour (juce::Colour (0xff3d3d3d));
    else
        g.setColour (juce::Colour (rowNumber % 2 == 0 ? 0xff262626 : 0xff222222));
    g.fillAll();

    const int mi = owner.presetMetaIndex (r.key);
    const PresetMetaEntry* m = mi >= 0 ? &owner.presetMeta[size_t (mi)] : nullptr;

    static const float fr[] = { 0.0f, 0.24f, 0.38f, 0.50f, 0.58f, 0.65f, 0.71f, 0.79f, 0.87f, 1.0f }; // v0.84: PRESET/ARTISTA/GENERO/ORIGEN/BPM/KEY/LUFS/RMS/VALORACION
    auto colRect = [&width, &height] (int c)
    {
        const int x0 = juce::roundToInt (fr[c] * float (width));
        const int x1 = juce::roundToInt (fr[c + 1] * float (width));
        return juce::Rectangle<int> (x0, 0, juce::jmax (0, x1 - x0), height);
    };

    g.setFont (juce::FontOptions (14.0f)); // v0.84: letra legible (un punto menor que el 15 anterior)
    auto drawCol = [&] (int c, const juce::String& t, juce::Colour col)
    {
        g.setColour (col);
        g.drawText (t, colRect (c).reduced (6, 0), juce::Justification::centredLeft, true);
    };

    const auto star = juce::String::fromUTF8 ("\xe2\x98\x85");
    drawCol (0, (r.favourite ? star + " " : juce::String()) + r.name, juce::Colour (0xffececec));
    drawCol (1, r.artist.isNotEmpty() ? r.artist : juce::String ("-"), juce::Colour (0xffececec)); // v0.84: artista separado del titulo
    drawCol (2, (m != nullptr && m->genre.isNotEmpty()) ? m->genre : r.genre, juce::Colour (0xffbdbdbd));
    drawCol (3, r.origin, juce::Colour (0xff9c9c9c));
    drawCol (4, (m != nullptr && m->bpm > 0.0f) ? juce::String (m->bpm, 1) : juce::String ("-"), juce::Colour (0xffececec));
    drawCol (5, (m != nullptr && m->keyText.isNotEmpty()) ? m->keyText : juce::String ("-"), juce::Colour (0xffececec));
    drawCol (6, (m != nullptr && m->lufsDb > -119.0f) ? juce::String (m->lufsDb, 1) + " dB" : juce::String ("-"), juce::Colour (0xffececec));
    drawCol (7, (m != nullptr && m->rmsDb > -119.0f) ? juce::String (m->rmsDb, 1) + " dB" : juce::String ("-"), juce::Colour (0xffececec));

    juce::String stars;
    for (int i = 1; i <= 5; ++i)
        stars << juce::String::fromUTF8 (m != nullptr && i <= m->rating ? "\xe2\x98\x85" : "\xe2\x98\x86");
    drawCol (8, stars, (m != nullptr && m->rating > 0) ? juce::Colour (0xffffc857) : juce::Colour (0xff777777));

    g.setColour (juce::Colour (0xff333333));
    g.drawHorizontalLine (height - 1, 0.0f, float (width));
}

void SpectrumEditor::PresetLibraryPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff1c1c1c));

    // Titulos de columna sobre la lista (mismas fracciones que paintListBoxItem)
    static const char* titles[] = { "PRESET", "ARTISTA", "GENERO", "ORIGEN", "BPM", "KEY", "LUFS", "RMS", "VALORACION (click)" };
    static const float fr[] = { 0.0f, 0.24f, 0.38f, 0.50f, 0.58f, 0.65f, 0.71f, 0.79f, 0.87f, 1.0f };
    const auto listBounds = list.getBounds();
    const int ty = juce::jmax (2, listBounds.getY() - 22);
    g.setFont (juce::FontOptions (12.5f, juce::Font::bold)); // v0.84: titulos legibles (un punto menor)
    g.setColour (juce::Colour (0xff8f8f8f));
    for (int c = 0; c < 9; ++c)
    {
        const int x = listBounds.getX() + juce::roundToInt (fr[c] * float (listBounds.getWidth())) + 6;
        const int w = juce::roundToInt (fr[c + 1] * float (listBounds.getWidth()))
                    - juce::roundToInt (fr[c] * float (listBounds.getWidth())) - 8;
        g.drawText (scUtf8 (titles[c]), x, ty, juce::jmax (0, w), 16, juce::Justification::centredLeft, true);
    }
}

void SpectrumEditor::PresetLibraryPanel::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (38).reduced (4, 4);
    search.setBounds (top.removeFromLeft (250));
    top.removeFromLeft (8);
    genreFilter.setBounds (top.removeFromLeft (165));
    top.removeFromLeft (8);
    artistFilter.setBounds (top.removeFromLeft (175)); // v0.84: filtro por artista
    top.removeFromLeft (8);
    originFilter.setBounds (top.removeFromLeft (110));
    r.removeFromTop (22); // v0.84: fila de titulos de columna (la dibuja paint())
    auto bottom = r.removeFromBottom (38).reduced (4, 4);
    loadButton.setBounds (bottom.removeFromLeft (140));
    bottom.removeFromLeft (8);
    attachButton.setBounds (bottom.removeFromLeft (230));
    bottom.removeFromLeft (8);
    statusLabel.setBounds (bottom);
    list.setBounds (r.reduced (4, 2));
}

//==============================================================================
// v0.84: ventana de la Biblioteca de presets
class PresetLibraryWindow : public juce::DocumentWindow
{
public:
    PresetLibraryWindow (SpectrumEditor& o, juce::Component& panel)
        : DocumentWindow (scUtf8 ("Biblioteca de presets \xe2\x80\x94 Ultimate Reference"),
                          juce::Colour (0xff1a1a1a),
                          DocumentWindow::closeButton),
          owner (o)
    {
        setLookAndFeel (&titleLookAndFeel);
        setUsingNativeTitleBar (false); // v0.84: sin barra blanca nativa de Windows
        setTitleBarHeight (26);
        if (auto* cb = getCloseButton()) // v0.84: la X neutra (antes fondo azulado y X roja del tema default)
        {
            cb->setColour (juce::TextButton::buttonColourId,   juce::Colour (0xff2e2e2e));
            cb->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff454545));
            cb->setColour (juce::TextButton::textColourOffId,  juce::Colour (0xffd0d0d0));
            cb->setColour (juce::TextButton::textColourOnId,   juce::Colour (0xffffffff));
        }
        setContentNonOwned (&panel, false);
        setResizable (true, true);
        setResizeLimits (760, 420, 2400, 1600);
        setSize (1060, 620);
    }

    void closeButtonPressed() override { owner.presetLibraryWindowClosed(); }

private:
    DarkTitleLookAndFeel titleLookAndFeel;
    SpectrumEditor& owner;
};

void SpectrumEditor::showPresetLibrary()
{
    if (presetLibraryWindow == nullptr && getPeer() == nullptr)
        return;

    if (presetLibraryPanel == nullptr)
        presetLibraryPanel = std::make_unique<PresetLibraryPanel> (*this);

    if (presetLibraryWindow == nullptr)
    {
        presetLibraryWindow = std::make_unique<PresetLibraryWindow> (*this, *presetLibraryPanel);

        const auto ed = getScreenBounds();
        const auto* disp = juce::Desktop::getInstance().getDisplays().getDisplayForRect (ed);
        const auto area = disp != nullptr ? disp->userArea : juce::Rectangle<int> (0, 0, 1920, 1080);
        const int w = presetLibraryWindow->getWidth();
        const int h = presetLibraryWindow->getHeight();
        const int x = juce::jlimit (area.getX(), juce::jmax (area.getX(), area.getRight() - w),
                                    ed.getCentreX() - w / 2);
        const int y = juce::jlimit (area.getY(), juce::jmax (area.getY(), area.getBottom() - h),
                                    ed.getCentreY() - h / 2);
        presetLibraryWindow->setTopLeftPosition (x, y);
    }

    presetLibraryPanel->refreshLibrary();
    presetLibraryWindow->setVisible (true);
    presetLibraryWindow->toFront (true);
}

void SpectrumEditor::presetLibraryWindowClosed()
{
    if (presetLibraryWindow != nullptr)
        presetLibraryWindow->setVisible (false);
}

void SpectrumEditor::showReferenceLibrary()
{
    if (refLibraryWindow == nullptr && getPeer() == nullptr)
        return;

    if (refLibraryPanel == nullptr)
        refLibraryPanel = std::make_unique<ReferenceLibraryPanel> (*this);

    if (refLibraryWindow == nullptr)
    {
        refLibraryWindow = std::make_unique<RefLibraryWindow> (*this, *refLibraryPanel);

        const auto ed = getScreenBounds();
        const auto* disp = juce::Desktop::getInstance().getDisplays().getDisplayForRect (ed);
        const auto area = disp != nullptr ? disp->userArea : juce::Rectangle<int> (0, 0, 1920, 1080);
        const int w = refLibraryWindow->getWidth();
        const int h = refLibraryWindow->getHeight();
        const int x = juce::jlimit (area.getX(), juce::jmax (area.getX(), area.getRight() - w),
                                    ed.getCentreX() - w / 2);
        const int y = juce::jlimit (area.getY(), juce::jmax (area.getY(), area.getBottom() - h),
                                    ed.getCentreY() - h / 2);
        refLibraryWindow->setTopLeftPosition (x, y);
    }

    refLibraryPanel->refreshLibrary();
    refLibraryWindow->setVisible (true);
    refLibraryWindow->toFront (true);
}

void SpectrumEditor::refLibraryWindowClosed()
{
    saveRefBank(); // v0.84: persiste tags tipeados justo antes de cerrar
    if (refLibraryWindow != nullptr)
        refLibraryWindow->setVisible (false);
}


void SpectrumEditor::showBankRecommendations() // v0.82
{
    if (refBank.empty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                scUtf8 ("Banco de referencias"),
                                                scUtf8 ("El banco esta vacio. Agrega archivos o una carpeta primero (engranaje > Banco de referencias)."));
        return;
    }

    BankEntry mix;
    if (! buildMixProfile (mix))
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                scUtf8 ("Banco de referencias"),
                                                scUtf8 ("No pude armar el perfil de tu mezcla. Reproducí audio unos segundos (ideal: con el Mapa tonal activo, que promedia los ultimos ~5 min) e intentá de nuevo."));
        return;
    }

    struct Scored { int idx; float total; float scores[5]; };
    std::vector<Scored> scored;
    scored.reserve (refBank.size());
    for (int i = 0; i < int (refBank.size()); ++i)
    {
        Scored s;
        s.idx = i;
        s.total = bankEntryScore (refBank[size_t (i)], mix, s.scores);
        scored.push_back (s);
    }
    std::sort (scored.begin(), scored.end(),
               [] (const Scored& a, const Scored& b) { return a.total > b.total; });

    bankRanking.clear();
    bankRankingScores.clear();
    for (const auto& s : scored)
    {
        bankRanking.push_back (s.idx);
        bankRankingScores.push_back (int (s.total + 0.5f));
    }

    auto partLabel = [] (float v) { return v >= 0.0f ? juce::String (int (v + 0.5f)) : juce::String ("--"); };

    juce::String text;
    text << scUtf8 ("Tu mezcla: ") << bankKeyName (mix.keyTonic, mix.keyMode)
         << " · BPM: " << (mix.bpm > 1.0f ? juce::String (mix.bpm, 1) : juce::String ("-- (sin tempo del host)"))
         << " · " << scUtf8 ("pico graves: ") << bankFreqLabel (mix.lowPeakHz)
         << " · " << scUtf8 ("pico agudos: ") << bankFreqLabel (mix.highPeakHz) << "\n";
    text << (tonalValidBands > 0
                 ? scUtf8 ("Perfil desde el mapa tonal (p50, ultimos ~5 min).\n")
                 : scUtf8 ("Perfil desde el RTA actual (foto del momento).\n"));
    text << scUtf8 ("Puntaje: Tono 50% · Pico graves 15% · Pico agudos 15% · Key 10% · BPM 10%\n\n");

    const int shown = juce::jmin (int (scored.size()), 8);
    for (int r = 0; r < shown; ++r)
    {
        const auto& s = scored[size_t (r)];
        const auto& e = refBank[size_t (s.idx)];
        text << juce::String (r + 1) << ". " << e.name.substring (0, 44)
             << " — " << juce::String (int (s.total + 0.5f)) << "/100\n"
             << "   " << scUtf8 ("Tono: ") << partLabel (s.scores[0])
             << " · " << scUtf8 ("Graves: ") << partLabel (s.scores[1]) << " (" << bankFreqLabel (e.lowPeakHz) << ")"
             << " · " << scUtf8 ("Agudos: ") << partLabel (s.scores[2]) << " (" << bankFreqLabel (e.highPeakHz) << ")"
             << " · Key: " << partLabel (s.scores[3]) << " (" << bankKeyName (e.keyTonic, e.keyMode) << (bankSourceLabel (e.keySrc).isNotEmpty() ? " [" + bankSourceLabel (e.keySrc) + "]" : juce::String()) << ")"
             << " · BPM: " << partLabel (s.scores[4]) << (e.bpm > 1.0f ? " (" + juce::String (e.bpm, 1) + ")" : juce::String()) << (bankSourceLabel (e.bpmSrc).isNotEmpty() ? " [" + bankSourceLabel (e.bpmSrc) + "]" : juce::String()) << "\n";
    }

    auto* dialog = new juce::AlertWindow (scUtf8 ("Banco de referencias — recomendadas para tu mezcla"),
                                          text, juce::AlertWindow::InfoIcon);
    dialog->addButton (scUtf8 ("Cargar la mejor"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton (scUtf8 ("Elegir otra..."), 2, juce::KeyPress());
    dialog->addButton (scUtf8 ("Cerrar"), 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    dialog->enterModalState (true,
        juce::ModalCallbackFunction::create ([safe] (int result)
        {
            if (! safe)
                return;
            if (result == 1)
            {
                if (! safe->bankRanking.empty())
                    safe->loadBankEntry (safe->bankRanking.front());
            }
            else if (result == 2)
            {
                safe->showBankRankingMenu();
            }
        }), true);
}



void SpectrumEditor::computeEqSuggest()
{
    const juce::int64 nowMs = juce::Time::getMillisecondCounter();
    if (nowMs - eqLastMs < 500)
        return;
    eqLastMs = nowMs;
    eqValid = false;
    for (int k = 0; k < 10; ++k)
    {
        eqBandValid[k] = false;
        eqDb[k] = 0.0f;
    }

    if (! shouldUseRta() || ! processor.hasLoadedReference())
        return;
    const auto& centres = rtaLive.getBandCentersHz();
    const int n = std::min ({ 512, int (centres.size()), int (bandSmoothed.size()),
                              int (referenceBandSmoothed.size()) });
    if (n < 8)
        return;

    // v0.81: fuente de datos. Por defecto, promedio exponencial en potencia
    // con la ventana elegible (15 s); 0 = en vivo sobre las bandas RTA tal
    // cual (comportamiento v0.79). El promedio se siembra con el valor
    // actual: el primer calculo muestra valores al instante y luego se
    // estabiliza con la constante elegida.
    std::array<float, 512> mixDb{}, refDb{};
    const int avgSec = eqAvgSecs[juce::jlimit (0, 5, eqAvgIdx)];
    if (avgSec > 0)
    {
        auto toPow = [] (float db) { return std::pow (10.0, double (db) / 10.0); };
        if (! eqAccValid || eqAccBands != n)
        {
            for (int i = 0; i < n; ++i)
            {
                eqMixAcc[size_t (i)] = toPow (bandSmoothed[size_t (i)]);
                eqRefAcc[size_t (i)] = toPow (referenceBandSmoothed[size_t (i)]);
            }
            eqAccValid = true;
            eqAccBands = n;
            eqAccLastMs = nowMs;
        }
        else
        {
            const double dt = double (std::min (nowMs - eqAccLastMs, juce::int64 (10000))) * 0.001; // tope 10 s
            eqAccLastMs = nowMs;
            if (dt > 0.0)
            {
                const double keep = std::exp (-dt / double (avgSec));
                const double fresh = 1.0 - keep;
                for (int i = 0; i < n; ++i)
                {
                    eqMixAcc[size_t (i)] = keep * eqMixAcc[size_t (i)] + fresh * toPow (bandSmoothed[size_t (i)]);
                    eqRefAcc[size_t (i)] = keep * eqRefAcc[size_t (i)] + fresh * toPow (referenceBandSmoothed[size_t (i)]);
                }
            }
        }
        for (int i = 0; i < n; ++i)
        {
            mixDb[size_t (i)] = float (10.0 * std::log10 (eqMixAcc[size_t (i)] + 1.0e-12));
            refDb[size_t (i)] = float (10.0 * std::log10 (eqRefAcc[size_t (i)] + 1.0e-12));
        }
    }
    else
    {
        eqAccValid = false;
        for (int i = 0; i < n; ++i)
        {
            mixDb[size_t (i)] = bandSmoothed[size_t (i)];
            refDb[size_t (i)] = referenceBandSmoothed[size_t (i)];
        }
    }

    const float sqrt2 = 1.41421356f;
    // v0.81: zona ancha (por defecto). La energia de cada banda se compara
    // en ±1 octava alrededor del centro, ventana solapada con las vecinas.
    // Si tu kick concentra la energia en 40 Hz y el de la referencia en
    // 60 Hz (misma zona, fuerza similar repartida), las ventanas solapadas
    // ya contienen casi lo mismo de los dos lados: no se pide realzar 60 Hz.
    // Apagado: comparacion clasica por octava (±1/2 octava, v0.79).
    const float halfWidth = eqWideZone ? 2.0f : sqrt2;
    auto deltaForRange = [&] (float lo, float hi, bool& ok) -> float
    {
        double mixPow = 0.0, refPow = 0.0;
        int cnt = 0;
        for (int i = 0; i < n; ++i)
        {
            const float f = centres[size_t (i)];
            if (f < lo || f >= hi)
                continue;
            const float mv = mixDb[size_t (i)];
            const float rv = refDb[size_t (i)];
            if (mv <= -100.0f || rv <= -100.0f)
                continue;
            mixPow += std::pow (10.0, double (mv) / 10.0);
            refPow += std::pow (10.0, double (rv) / 10.0);
            ++cnt;
        }
        ok = cnt >= 2 && mixPow > 0.0 && refPow > 0.0;
        return ok ? float (10.0 * std::log10 (refPow / mixPow)) : 0.0f;
    };

    bool bbOk = false;
    const float broadband = deltaForRange (100.0f, 10000.0f, bbOk);
    if (! bbOk)
        return;

    float raw[10] = {};
    int validCount = 0;
    for (int k = 0; k < 10; ++k)
    {
        bool ok = false;
        const float d = deltaForRange (eqCentres[k] / halfWidth, eqCentres[k] * halfWidth, ok);
        eqBandValid[k] = ok;
        raw[k] = ok ? juce::jlimit (-18.0f, 18.0f, d - broadband) : 0.0f;
        if (ok)
            ++validCount;
    }
    if (validCount < 3)
        return;

    // Suavizado 3 puntos (bordes con el vecino valido mas cercano).
    for (int k = 0; k < 10; ++k)
    {
        if (! eqBandValid[k])
            continue;
        float sum = raw[k] * 2.0f;
        float wsum = 2.0f;
        if (k > 0 && eqBandValid[k - 1]) { sum += raw[k - 1]; wsum += 1.0f; }
        if (k < 9 && eqBandValid[k + 1]) { sum += raw[k + 1]; wsum += 1.0f; }
        eqDb[k] = juce::jlimit (-12.0f, 12.0f, sum / wsum);
    }

    // v0.81: zona muerta. Diferencias menores al umbral se muestran en 0;
    // por encima se descuenta el umbral (encogimiento suave, sin saltos).
    static const float deadDbByIdx[4] = { 0.0f, 1.0f, 2.0f, 3.0f };
    const float dead = deadDbByIdx[juce::jlimit (0, 3, eqDeadIdx)];
    if (dead > 0.0f)
    {
        for (int k = 0; k < 10; ++k)
        {
            if (! eqBandValid[k])
                continue;
            const float v = eqDb[k];
            eqDb[k] = v > dead ? v - dead : (v < -dead ? v + dead : 0.0f);
        }
    }
    eqValid = true;
}

void SpectrumEditor::copyEqSuggestToClipboard()
{
    if (! eqValid)
    {
        eqLastMs = 0;
        computeEqSuggest();
    }
    if (! eqValid)
    {
        status.setText (scUtf8 ("EQ sugerida: sin datos (carga una referencia y reproduce audio con el RTA activo)"),
                        juce::dontSendNotification);
        return;
    }
    static const char* labels[] = { "31 Hz", "63 Hz", "125 Hz", "250 Hz", "500 Hz",
                                    "1 kHz", "2 kHz", "4 kHz", "8 kHz", "16 kHz" };
    juce::String text;
    text << scUtf8 ("EQ sugerida (dB, nivelada en banda ancha");
    text << " · prom. " << (eqAvgIdx > 0 ? juce::String (eqAvgSecs[juce::jlimit (0, 5, eqAvgIdx)]) + " s" : juce::String ("en vivo"));
    text << " · zona muerta " << juce::String (float (eqDeadIdx), 0) << " dB";
    text << (eqWideZone ? " · zona ancha ±1 oct" : " · por octava") << "):\n"; // v0.81
    bool first = true;
    for (int k = 0; k < 10; ++k)
    {
        if (! eqBandValid[k])
            continue;
        if (! first)
            text << " · ";
        first = false;
        text << labels[k] << " " << (eqDb[k] >= 0.0f ? "+" : "") << juce::String (eqDb[k], 1);
    }
    text << "\n";
    juce::SystemClipboard::copyTextToClipboard (text);
    status.setText (scUtf8 ("Curva EQ sugerida copiada al portapapeles"), juce::dontSendNotification);
}

void SpectrumEditor::drawEqSuggest (juce::Graphics& g)
{
    if (! eqSuggestEnabled || ! eqValid)
        return;
    float viewLo = 0.0f, viewHi = 0.0f;
    viewRangeHz (viewLo, viewHi);

    const float zeroY = graph.getBottom() - 24.0f;
    if (zeroY < graph.getY() + 60.0f)
        return;
    const float pxPerDb = 1.5f;
    const float sqrt2 = 1.41421356f;
    // En graphView los botones A/B ocupan la esquina inferior izquierda.
    const float leftLimit = graphView ? graph.getX() + 168.0f : graph.getX() + 8.0f;

    g.saveState();
    g.reduceClipRegion (graph.toNearestInt());
    g.setColour (juce::Colour (0xaa14161a));
    g.fillRect (graph.getX(), zeroY - 27.0f, graph.getWidth(), 54.0f);
    g.setColour (juce::Colours::white.withAlpha (0.45f));
    g.drawHorizontalLine (int (zeroY), graph.getX(), graph.getRight());

    g.setFont (9.5f);
    g.setColour (juce::Colour (0xff9adcff));
    const juce::String eqStripLabel = scUtf8 ("EQ sug. (dB)") + (eqAvgIdx > 0 ? scUtf8 (" · prom. ") + juce::String (eqAvgSecs[juce::jlimit (0, 5, eqAvgIdx)]) + " s" : scUtf8 (" · vivo")); // v0.81 (fix mojibake)
    g.drawText (eqStripLabel, juce::Rectangle<float> (leftLimit, zeroY - 26.0f, 220.0f, 12.0f),
                juce::Justification::centredLeft, false);

    for (int k = 0; k < 10; ++k)
    {
        if (! eqBandValid[k])
            continue;
        const float c = eqCentres[k];
        if (c < viewLo || c > viewHi)
            continue;
        const float x = xForHz (c);
        if (x < leftLimit || x > graph.getRight() - 8.0f)
            continue;
        const float lo = c / sqrt2;
        const float hi = juce::jmin (viewHi, c * sqrt2);
        float w = (xForHz (hi) - xForHz (lo)) * 0.55f;
        w = juce::jlimit (12.0f, 64.0f, w);
        const float db = eqDb[k];
        const float h = std::abs (db) * pxPerDb;
        const float y0 = juce::jmin (zeroY, zeroY - db * pxPerDb);
        g.setColour ((db >= 0.0f ? juce::Colour (0xff35c4b5) : juce::Colour (0xffe8833a)).withAlpha (0.85f));
        g.fillRect (x - w * 0.5f, y0, w, juce::jmax (1.5f, h));
        g.setColour (juce::Colour (0xffececec));
        const juce::String label = (db >= 0.0f ? "+" : "") + juce::String (db, 1);
        const float ly = db >= 0.0f ? y0 - 12.0f : zeroY + 2.0f;
        g.drawText (label, juce::Rectangle<float> (x - 20.0f, ly, 40.0f, 11.0f),
                    juce::Justification::centred, false);
    }
    g.restoreState();
}

// v0.79: snapshot de curvas. Copia las bandas RTA actuales (mix y ref) para
// superponerlas despues como guia punteada, con la misma inclinacion (tilt)
// que las curvas vivas del momento de la captura... se redibuja con el tilt
// actual, igual que el resto de las curvas.
void SpectrumEditor::captureSnapshot()
{
    const auto& centres = rtaLive.getBandCentersHz();
    const int n = std::min ({ 512, int (centres.size()), int (bandSmoothed.size()),
                              int (referenceBandSmoothed.size()) });
    if (! shouldUseRta() || n < 4)
    {
        status.setText (scUtf8 ("Snapshot: sin datos de RTA (reproduce audio primero)"),
                        juce::dontSendNotification);
        snapButton.setToggleState (false, juce::dontSendNotification);
        return;
    }
    snapMix.fill (-200.0f);
    snapRef.fill (-200.0f);
    snapHaveRef = false;
    for (int i = 0; i < n; ++i)
    {
        snapMix[size_t (i)] = bandSmoothed[size_t (i)];
        snapRef[size_t (i)] = referenceBandSmoothed[size_t (i)];
        if (snapRef[size_t (i)] > -150.0f)
            snapHaveRef = true;
    }
    snapBandCount = n;
    snapValid = true;
    snapTimeMs = juce::Time::getCurrentTime().toMilliseconds();
    setSnapEnabled (true);
    status.setText (juce::String ("Snapshot capturado ") + juce::Time (snapTimeMs).formatted ("%H:%M:%S"),
                    juce::dontSendNotification);
}

void SpectrumEditor::setSnapEnabled (bool shouldShow)
{
    snapEnabled = shouldShow;
    processor.setUiSetting ("snapShow", shouldShow);
    snapButton.setToggleState (shouldShow, juce::dontSendNotification);
    settingsPanel.refreshCustom();
    repaint();
}

void SpectrumEditor::drawSnapshots (juce::Graphics& g)
{
    if (! snapEnabled || ! snapValid)
        return;
    const auto& centres = rtaLive.getBandCentersHz();
    if (centres.empty())
        return;
    float viewLo = 0.0f, viewHi = 0.0f;
    viewRangeHz (viewLo, viewHi);
    const int n = std::min ({ 512, snapBandCount, int (centres.size()) });
    if (n < 4)
        return;

    const float tiltDbPerOct = tiltSlope(); // igual que en paint()
    auto makePath = [&] (const std::array<float, 512>& arr)
    {
        juce::Path path;
        bool started = false;
        for (int i = 0; i < n; ++i)
        {
            const float v0 = arr[size_t (i)];
            if (v0 <= -150.0f || ! std::isfinite (v0))
                continue;
            const float f = centres[size_t (i)];
            if (f < viewLo || f > viewHi)
                continue;
            const float v = v0 + tiltDbPerOct * std::log2 (f / 1000.0f);
            const float x = xForHz (f), y = yForDb (v);
            if (! started) { path.startNewSubPath (x, y); started = true; }
            else path.lineTo (x, y);
        }
        return path;
    };

    g.saveState();
    g.reduceClipRegion (graph.toNearestInt());

    static const float dashMix[] = { 7.0f, 4.0f };
    static const float dashRef[] = { 2.0f, 3.0f };
    // createDashedStroke (JUCE 8) rellena destPath con el contorno guionado.
    const juce::Path refPath = makePath (snapRef);
    if (snapHaveRef && ! refPath.isEmpty())
    {
        juce::Path dashed;
        juce::PathStrokeType (1.1f).createDashedStroke (dashed, refPath, dashRef, 2);
        g.setColour (juce::Colour (0xff6db9ec).withAlpha (0.85f));
        g.fillPath (dashed);
    }
    const juce::Path mixPath = makePath (snapMix);
    if (! mixPath.isEmpty())
    {
        juce::Path dashed;
        juce::PathStrokeType (1.2f).createDashedStroke (dashed, mixPath, dashMix, 2);
        g.setColour (juce::Colour (0xffd8d8d8).withAlpha (0.9f));
        g.fillPath (dashed);
    }

    const juce::String label = "Snap " + juce::Time (snapTimeMs).formatted ("%H:%M:%S");
    g.setFont (10.0f);
    const float lw = 108.0f;
    g.setColour (juce::Colour (0xcc14161a));
    g.fillRoundedRectangle (graph.getX() + 8.0f, graph.getY() + 26.0f, lw, 16.0f, 4.0f);
    g.setColour (juce::Colour (0xffececec));
    g.drawText (label, juce::Rectangle<float> (graph.getX() + 8.0f, graph.getY() + 26.0f, lw, 16.0f),
                juce::Justification::centred, false);
    g.restoreState();
}

void SpectrumEditor::showFingerprintTable()
{
    juce::String text;
    text << "Slot  Nombre                Crest   Ancho   Corr    Pico    LUFS\n";
    auto L = [] (juce::String s, int n)
    {
        while (s.length() < n) s += ' ';
        return s;
    };
    auto R = [] (juce::String s, int n)
    {
        juce::String pad;
        while (pad.length() + s.length() < n) pad += ' ';
        return pad + s;
    };
    int shown = 0;
    for (int i = 0; i < SpectrumProcessor::maxReferenceSlots; ++i)
    {
        SpectrumProcessor::ReferenceFingerprint fp;
        if (! processor.referenceFingerprint (i, fp))
            continue;
        ++shown;
        text << L (juce::String (i + 1), 6)
             << L (fp.name.substring (0, 22), 23)
             << R (juce::String (fp.crestDb, 1), 8)
             << R (juce::String (fp.stereoWidth, 2), 8)
             << R (juce::String (fp.correlation, 2), 8)
             << R (juce::String (fp.peakDb, 1), 8)
             << R (juce::String (fp.integratedLufsDb, 1), 7) << '\n';
    }
    if (shown == 0)
        text = scUtf8 ("Cargá al menos una referencia para ver sus fingerprints.");
    else
        text << "\nCrest = pico - RMS del archivo. Ancho = energia L-R sobre total."
             << "\nCorr = correlacion L/R (-1 a 1). LUFS = loudness integrado del archivo.";
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                            "Fingerprints de referencias", text);
}

void SpectrumEditor::setSoloBand (int index, bool enable)
{
    if (! enable || index < 0 || index >= kBandRangeCount)
    {
        soloFromKeyboard = false; // v0.84
        processor.setBandAudition (0, 20.0f, 20000.0f);
        processor.setUiSetting ("bandAuditionMode", 0);
        processor.setUiSetting ("bandAuditionIndex", -1);
        status.setText ("Solo por banda desactivado", juce::dontSendNotification);
        repaint();
        return;
    }

    processor.setBandAudition (1, kBandRangeLow[index], kBandRangeHigh[index]);
    processor.setUiSetting ("bandAuditionMode", 1);
    processor.setUiSetting ("bandAuditionIndex", index);
    status.setText ("Solo banda " + juce::String (index + 1) + ": " + bandRangeLabel (index)
                    + " (Esc para salir)", juce::dontSendNotification);
    repaint();
}

//==============================================================================
void SpectrumEditor::resized()
{
    auto all = getLocalBounds();
    const float bottomTrim = (graphMenuExpanded && modVisible[3]) ? 8.0f : 38.0f; // v0.84: expandido, la franja de 38 bajo el panel la aprovecha el grafico
    const int meterHeight = getHeight() - 105 - (graphMenuExpanded ? kGraphPanelHeight : 0)
                          + (graphMenuExpanded && modVisible[3] ? int (38.0f - bottomTrim) : 0); // el medidor acompana la nueva altura util
    signalMeter.setBounds (getWidth() - 82, 76, 72, meterHeight);
    // Flecha entre el gráfico y el medidor; si está oculto, queda pegada al borde.
    meterArrow.setCollapsed (meterCollapsed);
    meterArrow.setBounds (meterCollapsed ? getWidth() - 14 : getWidth() - 92,
                          76 + meterHeight / 2 - 14, 10, 28);
    settings.setBounds (getWidth() - 41, 5, 36, 34); // v0.84: el engranaje ocupa el borde (sin botón de pantalla completa)
    undoButton.setBounds (5, 7, 30, 30);
    redoButton.setBounds (35, 7, 30, 30); // v0.84: grupos unidos sin hueco
    add.setBounds (71, 7, 82, 30);
    clear.setBounds (153, 7, 68, 30);
    freezeButton.setBounds (227, 5, 36, 34);
    overlayButton.setBounds (263, 5, 36, 34);
    deltaButton.setBounds (299, 5, 36, 34);
    editButton.setBounds (312, 7, 48, 30);

    topStemsButton.setBounds (364, 7, 82, 30); // v0.84: en el lugar del combo General
    element.setBounds (450, 7, 82, 30);
    favoriteButton.setBounds (536, 7, 30, 30);
    auto presetSpace = juce::Rectangle<int> (570, 7, getWidth() - 657, 30);
    presetActions.setBounds (presetSpace.removeFromRight (30));
    saveButton.setBounds (presetSpace.removeFromRight (30));
    layoutButton.setBounds (presetSpace.removeFromRight (58)); // v0.84: layouts generales junto al preset del analizador
    presetPrev.setBounds (presetSpace.removeFromLeft (30));
    presetNext.setBounds (presetSpace.removeFromRight (30));
    songs.setBounds (presetSpace);

    auto gh = graphHeight.getText();
    auto pct = gh.upToFirstOccurrenceOf (" %", false, false).getDoubleValue() / 100.0;

    if (graphView)
    {
        auto panelArea = all;

        // v0.69/v0.80: pila modular; el rect del Espectro y su sub-menu pegado
        // debajo vuelven de layoutModules (la reserva se descuenta del area).
        auto areaFull = panelArea.toFloat().withTrimmedLeft (54).withTrimmedRight (meterCollapsed ? 16 : 96).withTrimmedTop (vizTabBar.isCollapsed() ? 48.0f : 76.0f).withTrimmedBottom (bottomTrim); // v0.84: sin fader/estado, con pestanas colapsadas el grafico aprovecha la franja 44-76; expandido, 76 deja la fila de pestanas libre y bottomTrim 8 pega el panel al borde inferior
        const float reservedGraph = reservedSubmenuHeight();
        if (! modFreeLayout && reservedGraph > 0.0f) // v0.84: en libre las sub-barras van dentro de cada rect
            areaFull = areaFull.withHeight (juce::jmax (10.0f, areaFull.getHeight() - reservedGraph));
        graph = layoutModules (areaFull);
        if (modVisible[3])
        {
            if (! modFreeLayout && onlySpectrumModule() && spectrumBarRect.isEmpty()) // legado: % de altura cuando el Espectro es el unico modulo
                graph = graph.withHeight (juce::jmin (graph.getHeight() + 30.0f, graph.getHeight() * static_cast<float> (pct)));
            // The delta lane geometry is shared by the curve and zone-bar views.
            if (deltaCurveEnabled && (deltaViewMode == 0 || deltaViewMode == 2) && graph.getHeight() >= 200.0f) // v0.84 widgets: sin carril delta en el grafico chico
            {
                const float laneH = juce::jmax (56.0f, graph.getHeight() * 0.30f);
                deltaLane = graph.withTrimmedTop (graph.getHeight() - laneH);
                graph = graph.withHeight (graph.getHeight() - laneH);
            }
            else
            {
                deltaLane = {};
            }
        }
        else
        {
            graph = juce::Rectangle<float> (areaFull.getX(), areaFull.getY(), areaFull.getWidth(), 1.0f);
            deltaLane = {};
        }
        // The brush sits in the top-right corner of the plot (top-left while
        // the band-view panel is open), always visible and outside the gear
        // settings window.
        const int brushX = bandViewEnabled ? int (graph.getX()) + 6 : int (graph.getRight()) - 36;
        brushButton.setBounds (brushX, int (graph.getY()) + 6, 30, 24);
        ab.setBounds (int (graph.getX() + 7), int (graph.getBottom() - 38), 88, 30);
        overlayButton.setBounds (int (graph.getX() + 101), int (graph.getBottom() - 36), 26, 26);
        deltaButton.setBounds (int (graph.getX() + 133), int (graph.getBottom() - 36), 26, 26);
        widthButton.setBounds (int (graph.getX() + 165), int (graph.getBottom() - 36), 52, 26); // P1 ancho
        brushButton.toFront (false); ab.toFront (false); overlayButton.toFront (false); deltaButton.toFront (false); widthButton.toFront (false); // v0.84: sobre las zonas de resize

        layoutSpectrumSectionControls(); // v0.84: secciones tambien en vista normal
 
        if (graphMenuExpanded && modVisible[3] && ! spectrumBarRect.isEmpty())
        {
            layoutSpectrumSectionControls();

            auto panel = spectrumBarRect.toType<int>();
            panel.removeFromTop (18);
            panel.removeFromTop (2 * 44 + 4 + 2); // secciones (44+4)*2 + 2

            // v0.39: las tres ganancias del panel de referencia, en el menu.
            // v0.84: a todo el ancho del panel (mismos margenes que las
            // ranuras): antes quedaban centradas en ~466 px con todo el
            // aire muerto a los lados.
            auto gainRow = panel.removeFromTop (30);
            const int gMargin = 25, gGap = 8;
            const int gW = juce::jmax (48, (gainRow.getWidth() - 2 * gMargin - 2 * gGap) / 3);
            int gx = gainRow.getX() + gMargin;
            menuGainA.setBounds (gx, gainRow.getY() + 3, gW, 24); gx += gW + gGap;
            menuGainB.setBounds (gx, gainRow.getY() + 3, gW, 24); gx += gW + gGap;
            menuGainTrack.setBounds (gx, gainRow.getY() + 3, gW, 24);
            menuGainA.toFront (false); menuGainB.toFront (false); menuGainTrack.toFront (false); // v0.84: sobre las zonas de resize

            // v0.84: ranuras pegadas bajo las ganancias (sin hueco muerto)
            referenceSlots.setBounds (panel.removeFromTop (28).reduced (25, 1)); // v0.84: alto exacto (componente 26, sin aire)
            referenceSlots.toFront (false); // v0.84: sobre las zonas de resize
        }
        else
        {
            graphMenuToggle.setBounds (getWidth() / 2 - 11, getHeight() - 22, 22, 18);
        }
        // v0.84: sin fader de ganancia ni leyenda de estado; ese espacio
        // lo aprovecha el dibujo (trimTop 48 con pestanas colapsadas).
        layoutVizArea();
        return;
    }

}

//==============================================================================
// Coordinate mapping
bool SpectrumEditor::graphZoomActive() const
{
    return graphZoomLo > 0.0 && graphZoomHi > graphZoomLo;
}

void SpectrumEditor::viewRangeHz (float& lo, float& hi) const
{
    const bool full = shouldUseRta() && zoom.getSelectedId() == 1;
    lo = full ? 20.0f : lowHz();
    hi = full ? 20000.0f : highHz();
    if (graphZoomActive())
    {
        lo = float (graphZoomLo);
        hi = float (graphZoomHi);
    }
}

std::vector<float> SpectrumEditor::viewTickFrequencies (float viewLo, float viewHi) const
{
    std::vector<float> ticks;
    if (! graphZoomActive() || ! (viewHi > viewLo) || viewLo <= 0.0f)
        return ticks;

    // 1/3-octave ticks anchored at 1 kHz: 1000 * 2^(k/3). The fixed tick
    // lists have gaps of up to an octave in the highs, so a zoomed view
    // would otherwise show one or two labels (or none).
    const double loOct = std::log2 (double (viewLo) / 1000.0);
    const double hiOct = std::log2 (double (viewHi) / 1000.0);
    const int k0 = int (std::ceil (loOct * 3.0 - 1.0e-9));
    const int k1 = int (std::floor (hiOct * 3.0 + 1.0e-9));
    if (k1 < k0)
        return ticks;

    // Thin out when barely zoomed so labels do not overlap (max ~14).
    int step = 1;
    while ((k1 - k0) / step > 14)
        ++step;

    for (int k = k0; k <= k1; k += step)
        ticks.push_back (float (1000.0 * std::pow (2.0, double (k) / 3.0)));
    return ticks;
}

float SpectrumEditor::xForHz (float hz) const
{
    const bool rta = shouldUseRta();
    const bool full = rta && zoom.getSelectedId() == 1;
    float lo = 0.0f, hi = 0.0f;
    viewRangeHz (lo, hi);
    const float w = std::max (1.0f, graph.getWidth() - (full ? 9.0f : 0.0f));
    return graph.getX() + w * std::log (juce::jlimit (lo, hi, hz) / lo) / std::log (hi / lo);
}

float SpectrumEditor::hzForX (float x) const
{
    const bool rta = shouldUseRta();
    const bool full = rta && zoom.getSelectedId() == 1;
    float lo = 0.0f, hi = 0.0f;
    viewRangeHz (lo, hi);
    const float w = std::max (1.0f, graph.getWidth() - (full ? 9.0f : 0.0f));
    const float t = juce::jlimit (0.0f, 1.0f, (x - graph.getX()) / w);
    return lo * std::pow (hi / lo, t);
}

float SpectrumEditor::yForDb (float db) const
{
    return graph.getBottom() - graph.getHeight() * juce::jlimit (0.0f, 1.0f, (db - (topDb() - rangeDb())) / rangeDb());
}

void SpectrumEditor::resetGraphZoom()
{
    graphZoomLo = 0.0;
    graphZoomHi = 0.0;
}

void SpectrumEditor::zoomGraphAt (float factor, float anchorX)
{
    // Same base as viewRangeHz (full RTA range only in RTA mode), so the
    // first zoom step does not jump in non-RTA full-range mode.
    const bool fullBase = shouldUseRta() && zoom.getSelectedId() == 1;
    const float baseLo = fullBase ? 20.0f : lowHz();
    const float baseHi = fullBase ? 20000.0f : highHz();
    const bool active = graphZoomLo > 0.0 && graphZoomHi > graphZoomLo;
    const double curLo = active ? graphZoomLo : baseLo;
    const double curHi = active ? graphZoomHi : baseHi;
    const double curSpan = std::log2 (curHi / curLo);
    const double minSpan = 0.35;             // about a third of an octave
    const double maxSpan = std::log2 (kGraphZoomMaxHz / kGraphZoomMinHz);
    const double newSpan = juce::jlimit (minSpan, maxSpan, curSpan * double (factor));

    const double anchor = juce::jlimit (kGraphZoomMinHz, kGraphZoomMaxHz, double (hzForX (anchorX)));
    const double t = juce::jlimit (0.0, 1.0,
                                  (std::log2 (anchor) - std::log2 (curLo)) / curSpan);
    double loOct = std::log2 (anchor) - t * newSpan;
    double hiOct = loOct + newSpan;

    const double absLo = std::log2 (kGraphZoomMinHz);
    const double absHi = std::log2 (kGraphZoomMaxHz);
    if (loOct < absLo) { loOct = absLo; hiOct = juce::jmin (absHi, loOct + newSpan); }
    if (hiOct > absHi) { hiOct = absHi; loOct = juce::jmax (absLo, hiOct - newSpan); }

    graphZoomLo = std::pow (2.0, loOct);
    graphZoomHi = std::pow (2.0, hiOct);
    status.setText ("Zoom del grafico: " + juce::String (graphZoomLo, 0) + " - "
                    + juce::String (graphZoomHi, 0) + " Hz (arrastra para desplazar; Ctrl+rueda restablece)",
                    juce::dontSendNotification);
}

void SpectrumEditor::panGraphZoom (int direction)
{
    if (! (graphZoomLo > 0.0 && graphZoomHi > graphZoomLo))
        return;

    const double span = std::log2 (graphZoomHi / graphZoomLo);
    const double absLo = std::log2 (kGraphZoomMinHz);
    const double absHi = std::log2 (kGraphZoomMaxHz);
    if (span >= absHi - absLo)
        return;

    const double step = span * 0.18 * double (direction);
    double loOct = juce::jlimit (absLo, absHi - span, std::log2 (graphZoomLo) + step);
    graphZoomLo = std::pow (2.0, loOct);
    graphZoomHi = std::pow (2.0, loOct + span);

    status.setText ("Vista: " + juce::String (graphZoomLo, 0) + " - "
                    + juce::String (graphZoomHi, 0) + " Hz",
                    juce::dontSendNotification);
}

void SpectrumEditor::panGraphByPixels (float dx)
{
    if (! (graphZoomLo > 0.0 && graphZoomHi > graphZoomLo))
        return;

    const double span = std::log2 (graphZoomHi / graphZoomLo);
    const double absLo = std::log2 (kGraphZoomMinHz);
    const double absHi = std::log2 (kGraphZoomMaxHz);
    if (span >= absHi - absLo)
        return;

    // Drag right to bring lower frequencies into view, like grabbing the plot.
    const double deltaOct = double (dx) / juce::jmax (1.0, double (graph.getWidth())) * span;
    double loOct = juce::jlimit (absLo, absHi - span, std::log2 (graphZoomLo) - deltaOct);
    loOct = juce::jmax (absLo, juce::jmin (absHi - span, loOct));

    graphZoomLo = std::pow (2.0, loOct);
    graphZoomHi = std::pow (2.0, loOct + span);

    status.setText ("Vista: " + juce::String (graphZoomLo, 0) + " - "
                    + juce::String (graphZoomHi, 0) + " Hz (20 Hz - 20 kHz)",
                    juce::dontSendNotification);
}

void SpectrumEditor::showGraphColourMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader (scUtf8 ("Color del grafico de referencia"));
    menu.addItem (1, "Naranja (original)");
    menu.addItem (2, "Cian");
    menu.addItem (3, "Verde");
    menu.addItem (4, "Magenta");
    menu.addItem (5, "Amarillo");
    menu.addItem (6, "Blanco");
    menu.addSeparator();
    menu.addItem (9, scUtf8 ("Restablecer color"));

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&overlayButton),
                        [safe] (int choice)
    {
        if (safe == nullptr || choice == 0)
            return;

        juce::uint32 argb = 0;
        switch (choice)
        {
            case 1: argb = juce::Colour (0xffeaa63a).getARGB(); break;
            case 2: argb = juce::Colour (0xff6cc0e0).getARGB(); break;
            case 3: argb = juce::Colour (0xff63d29a).getARGB(); break;
            case 4: argb = juce::Colour (0xffe88fc4).getARGB(); break;
            case 5: argb = juce::Colour (0xffe0b84f).getARGB(); break;
            case 6: argb = juce::Colour (0xfff0f6fa).getARGB(); break;
            default: break;
        }
        safe->processor.setUiSetting ("refGraphColour", int (argb));
        safe->status.setText (choice == 9 ? "Color de referencia restablecido"
                                          : "Color de referencia actualizado",
                              juce::dontSendNotification);
        safe->repaint();
    });
}

//==============================================================================
// Paint - Main rendering with Logic vs T-Racks aesthetics
void SpectrumEditor::paintStaticSection (juce::Graphics& g)
{
    g.fillAll (VizUi::darkBg());

    // Top bar (v0.84: sin vista normal, no hay panel inferior que pintar aquí)

    g.setColour (VizUi::darkTop());
    g.fillRect (0, 0, getWidth(), 44);
    g.setColour (juce::Colour (0xff3d3d3d));
    g.drawHorizontalLine (43, 0.0f, float (getWidth()));

    g.setColour (Colors::textMain);
    g.setFont (14.0f);

    // (v0.84: los rótulos de la franja inferior normal desaparecen con esa vista)

    if (modVisible[3]) // v0.75: sin modulo Espectro no se dibuja el mobiliario del grafico en la capa estatica (con el rect ficticio de alto 1 quedaban restos visibles en la franja superior)
    {
    // Graph background
    g.setColour (VizUi::darkBg());
    g.fillRect (graph.expanded (0, 1));
    g.setFont (12.0f);
    const bool smallGraph = graph.getWidth() < 340.0f || graph.getHeight() < 200.0f; // v0.84 widgets: sin rotulos de ejes en el grafico chico

    float lo = topDb() - rangeDb();
    for (float d = std::ceil (lo / 5) * 5; d <= topDb(); d += 5)
    {
        float y = yForDb (d);
        g.setColour (d == 0 ? VizUi::grid() : VizUi::gridSoft());
        g.drawHorizontalLine (int (y), graph.getX(), graph.getRight());
        g.setColour (juce::Colour (0xff8799a7));
        if (! smallGraph) g.drawText (juce::String (int (d)), 5, int (y - 7), int (graph.getX() - 14), 14, juce::Justification::right);
    }

    if (range.getSelectedId() == 5)
    {
        g.setColour (juce::Colour (0xff64717a));
        for (float d = std::ceil (lo / 2.5f) * 2.5f; d <= topDb(); d += 2.5f)
        {
            if (std::abs (std::remainder (d, 5.0f)) < 0.01f) continue;
            float y = yForDb (d);
            g.drawHorizontalLine (int (y), graph.getX(), graph.getX() + 9.0f);
        }
    }

    g.setColour (juce::Colour (0xffa8b9c3));
    g.setFont (12.0f);
    if (! smallGraph && graph.getY() >= 64.0f) g.drawText ("dB", 15, int (graph.getY() - 20), 28, 18, juce::Justification::left); // v0.84: con el grafico pegado a la barra superior (pestanas colapsadas) el rotulo no se dibuja cortado

    // Frequency ticks. When the graph is zoomed the fixed lists are too
    // sparse (and, filtered by lowHz/highHz, their out-of-view entries
    // were clamped to the edges by xForHz), so use 1/3-octave ticks
    // generated for the actual view. The filter below is the view range,
    // not lowHz/highHz, for the same reason.
    float viewLo = 0.0f, viewHi = 0.0f;
    viewRangeHz (viewLo, viewHi);
    g.setFont (12.0f);
    std::vector<float> ticks;
    if (graphZoomActive())
        ticks = viewTickFrequencies (viewLo, viewHi);
    else if (zoom.getSelectedId() == 1)
        // v0.83 (fix): en el zoom completo las frecuencias originales son la
        // lista por octavas (16, 31, 62, 125, 250, 500, 1k...16k). La lista
        // densa 20/30/50/70... queda solo para el estilo de eje "T-RackS";
        // antes una condicion de RTA la imponia siempre y pisaba el estilo.
        ticks = (axis.getSelectedId() == 2)
            ? std::vector<float> {20.f, 30.f, 50.f, 70.f, 100.f, 200.f, 300.f, 500.f, 700.f, 1000.f, 2000.f, 3000.f, 5000.f, 7000.f, 10000.f, 20000.f}
            : std::vector<float> {16.f, 31.25f, 62.5f, 125.f, 250.f, 500.f, 1000.f, 2000.f, 4000.f, 8000.f, 16000.f};
    else
        ticks = {16.f, 20.f, 31.25f, 40.f, 50.f, 62.5f, 80.f, 100.f, 125.f, 160.f, 200.f, 250.f, 315.f, 400.f, 500.f};

    // RTA grid lines
    if (shouldUseRta())
    {
        std::vector<float> grid;
        if (graphZoomActive())
        {
            // The fixed grid has no lines inside e.g. 1200-1800 Hz; the
            // zoom ticks give a usable grid at any span.
            grid = ticks;
        }
        else
        {
            for (float hz = 20.f; hz <= 100.f; hz += 10.f) grid.push_back (hz);
            for (float hz = 200.f; hz <= 1000.f; hz += 100.f) grid.push_back (hz);
            for (float hz = 2000.f; hz <= 10000.f; hz += 1000.f) grid.push_back (hz);
            grid.push_back (12000.f);
            grid.push_back (15000.f);
            grid.push_back (20000.f);
        }
        g.setColour (juce::Colour (0xff394856));
        for (float hz : grid)
        {
            if (hz < viewLo || hz > viewHi) continue;
            float x = xForHz (hz);
            g.fillRect (x, graph.getY(), 1.0f,
                        (deltaStripActive() ? deltaLane.getBottom() : graph.getBottom()) - graph.getY());
        }
    }

    for (float hz : ticks)
    {
        if (hz > viewHi || hz < viewLo) continue;
        float x = xForHz (hz);
        juce::String text;
        if (graphZoomActive() && hz >= 1000.0f
            && std::abs (hz / 1000.0f - std::round (hz / 1000.0f)) > 0.01f)
            text = juce::String (hz / 1000.0f, 2) + " k";
        else
            text = hz >= 1000 ? juce::String (int (hz / 1000)) + " k" : juce::String (int (hz));
        g.setColour (juce::Colour (0xff8598a6));
        if (! smallGraph) g.drawText (text, int (x - 18),
                    int ((deltaStripActive() ? deltaLane.getBottom() : graph.getBottom()) + 8),
                    40, 16, juce::Justification::centred);
    }
    } // if (modVisible[3]) v0.75
}

//==============================================================================
// v0.20: la parte estatica del paint (fondo, barra superior, etiquetas,
// grilla y ticks de frecuencia) se renderiza una sola vez a staticLayer y
// se reutiliza; las trazas con datos se dibujan encima. La capa se
// reconstruye solo cuando cambia alguna de sus entradas (sig).
void SpectrumEditor::paint (juce::Graphics& g)
{
    const juce::uint64 sig = computeStaticLayerSig();
    if (sig != staticLayerSig || ! staticLayer.isValid()
        || staticLayer.getWidth() != getWidth() || staticLayer.getHeight() != getHeight())
    {
        staticLayerSig = sig;
        staticLayer = juce::Image (juce::Image::ARGB,
                                   juce::jmax (1, getWidth()), juce::jmax (1, getHeight()), true);
        juce::Graphics sg (staticLayer);
        paintStaticSection (sg);
    }
    // v0.42: en las otras pestanas solo se dibuja la barra superior (y la
    // inferior en vista normal); el panel de la pestana cubre el area del grafico.
    if (! modVisible[3]) // v0.69: sin modulo Espectro no se dibuja el grafico
    {
        g.fillAll (VizUi::darkBg());
        g.drawImage (staticLayer, 0, 0, getWidth(), 76, 0, 0, getWidth(), 76);
        return;
    }
    g.drawImageAt (staticLayer, 0, 0);
    if (graphView && graphMenuExpanded && modVisible[3]) // v0.84 fix: en vista normal los rects de sección son viejos (de pantalla completa) y se montaban sobre la franja inferior
    {
        if (! spectrumBarRect.isEmpty()) // v0.84: fondo opaco (overlay en libre 2D)
        {
            g.setColour (VizUi::darkBg());
            g.fillRect (spectrumBarRect);
        }
        drawSpectrumSections (g); // v0.81: cajas de seccion del panel
    }
    // Restaura el estado que la seccion estatica dejaba antes (ultimo
    // color de los labels de tick + fuente de 12 px) para la parte dinamica.
    g.setColour (juce::Colour (0xff8598a6));
    g.setFont (12.0f);

    bool sixth = detail.getSelectedId() >= 3;
    int count, firstBand;
    float divisions;
    getBandLayout (count, firstBand, divisions);
    float slot = graph.getWidth() / count;
    int md = mode.getSelectedId();
    const bool barThreads = static_cast<bool> (processor.getUiSetting ("barThreads", false)); // v0.77: hilos sobre las barras (menu del engranaje, apagado por defecto)

    const float tiltDbPerOct = tiltSlope();
    std::vector<juce::Rectangle<float>> meteringBars;

    // While a fixed band is soloed the audio is filtered, so the graph should
    // only show that band. Bars outside the solo range are skipped and traces
    // are pushed to the floor, keeping the picture honest about what is heard.
    const bool soloBand = bandAuditionActive();
    auto dimOutsideSolo = [&] (std::vector<float>& values, const std::vector<float>& centres)
    {
        if (! soloBand)
            return;

        const float floorDb = topDb() - rangeDb() - 20.0f;
        for (size_t i = 0; i < values.size() && i < centres.size(); ++i)
            if (! bandAuditionIncludes (centres[i]))
                values[i] = floorDb;
    };

    // Determine current mode (Logic vs T-Racks)
    bool isTRacks = axis.getSelectedId() == 2;

    // Select color palette
    juce::Colour barGradTop = mixGraphColour();
    juce::Colour barGradBot = isTRacks ? Colors::trBarGradBot : Colors::logicBarGradBot;
    if (int (processor.getUiSetting ("uiAccent", 0)) > 0)
        barGradBot = barGradTop.darker (0.55f);
    juce::Colour barEdge = isTRacks ? Colors::trBarEdge : Colors::logicBarEdge;
    juce::Colour holdLine = isTRacks ? Colors::trHoldLine : Colors::logicHoldLine;
    juce::Colour overlayCol = isTRacks ? Colors::trOverlay : Colors::logicOverlay;
    {
        const int custom = int (processor.getUiSetting ("refGraphColour", 0));
        if (custom != 0)
            overlayCol = juce::Colour (juce::uint32 (custom));
    }
    juce::Colour sepGradTop = isTRacks ? Colors::trSepGradTop : Colors::logicSepGradTop;
    juce::Colour sepGradBot = isTRacks ? Colors::trSepGradBot : Colors::logicSepGradBot;

    // v0.21 Match %: lectura estilo REFERENCE3 arriba a la derecha del
    // grafico (solo con referencia cargada; el gate FNV del timer ya
    // repinta cuando los valores cambian).
    // v0.27: la fila de match vive en la SECCION DELTA (centrada sobre el
    // lane), que es donde REFERENCE3 muestra su MATCH; si no hay delta se
    // queda arriba del grafico. Texto cian sin caja, un solo lugar.
    // v0.42: la fila MATCH solo aparece cuando el boton Delta esta activo.
    if (matchOverallPct >= 0 && deltaCurveEnabled)
    {
        struct Item { const char* label; int value; int slot; };
        Item items[5];
        int n = 0;
        items[n++] = { "MATCH", matchOverallPct, 74 };
        if (matchTonoPct  >= 0) items[n++] = { "tono",   matchTonoPct,  66 };
        if (matchLoudPct  >= 0) items[n++] = { "loud",   matchLoudPct,  66 };
        if (matchAnchoPct >= 0) items[n++] = { "ancho",  matchAnchoPct, 74 };
        if (matchDinPct   >= 0) items[n++] = { "din",    matchDinPct,   58 };
        int total = 0;
        for (int i = 0; i < n; ++i) total += items[i].slot;
        const bool inLane = deltaStripActive() && ! deltaLane.isEmpty();
        const int rowY = inLane ? int (deltaLane.getY()) + 3 : graph.getY() + 4;
        const float centreX = inLane ? deltaLane.getCentreX() : graph.getCentreX();
        float x = centreX - total * 0.5f;
        for (int i = 0; i < n; ++i)
        {
            const bool isGlobal = (i == 0);
            g.setFont (isGlobal ? 13.0f : 10.5f);
            g.setColour (juce::Colour (0xff4fc3f7).withAlpha (isGlobal ? 1.0f : 0.85f));
            const auto txt = juce::String (items[i].label)
                           + (isGlobal ? juce::String (" ") : juce::String (" "))
                           + juce::String (items[i].value)
                           + (isGlobal ? juce::String ("%") : juce::String ());
            g.drawText (txt, int (x), rowY, items[i].slot, 16,
                        juce::Justification::centredLeft);
            x += float (items[i].slot);
        }
    }

    // Mix trace (A). Hidden independently from the reference overlay so the
    // user can look at one graph at a time. Drawn through a callable so the
    // order can be swapped with the reference overlay: whichever source is
    // being monitored (A: mix, B: reference) sits on top in the overlap.
    auto drawMixTrace = [&]
    {
    if (mixGraphEnabled)
    {
    if (shouldUseRta())
    {

        const auto& centres = rtaLive.getBandCentersHz();
        const int n = std::min (count, int (centres.size()));
        const float floorDb = topDb() - rangeDb();
        float viewLo = 0.0f, viewHi = 0.0f;
        viewRangeHz (viewLo, viewHi);
        const int bottomY = int (std::ceil (graph.getBottom()));

        g.saveState();
        g.reduceClipRegion (graph.toNearestInt());

        const int styleId = plotStyleId();
        const bool barsStyle = styleId == 1;
        const bool fillStyle = styleId >= 3;
        const bool peakOnly = md == 3;
        const bool both = md == 4;
        const bool showPeak = peakOnly || both;
        const bool showRms = ! peakOnly;
        const float fillAlpha = styleId == 3 ? 0.55f : styleId == 4 ? 0.28f : 0.16f;

        // Detection and spectral smoothing are applied to the display copies;
        // the engine state and the band table keep their own values.
        displayCurveInto (dispCurveScratchRms, bandRmsCurve.data(), n, centres);
        displayCurveInto (dispCurveScratchPeak, bandPeak.data(), n, centres);
        std::vector<float>& rmsCurve = dispCurveScratchRms;
        std::vector<float>& peakCurve = dispCurveScratchPeak;
        dimOutsideSolo (rmsCurve, centres);
        dimOutsideSolo (peakCurve, centres);

        if (barsStyle)
        {
            for (int i = 0; i < n; ++i)
            {
                const float center = centres[size_t (i)];
                if (center < viewLo || center > viewHi) continue;
                if (! bandAuditionIncludes (center)) continue;

                const float tiltOffset = tiltDbPerOct * std::log2 (center / 1000.0f);
                // Peak mode shows the peak detector; RMS modes never show the
                // peak bars, and Peak + RMS shows peak bars plus the RMS line.
                const float v = (showPeak ? peakCurve[size_t (i)] : rmsCurve[size_t (i)])
                              + tiltOffset;
                if (!std::isfinite (v) || v <= floorDb - 0.05f) continue;

                const float f0 = i == 0 ? centres[0] / 1.12f : std::sqrt (centres[size_t (i-1)] * center);
                const float f1 = i == n-1 ? centres[size_t (n-1)] * 1.12f : std::sqrt (center * centres[size_t (i+1)]);
                const int slotL = int (std::floor (xForHz (f0)));
                const int slotR = int (std::floor (xForHz (f1)));
                const int topY = int (std::floor (yForDb (v)));
                const int wI = std::max (1, slotR - slotL - 1);

                const juce::Rectangle<int> barI (slotL + 1, topY, wI, std::max (0, bottomY - topY));
                if (barI.getHeight() > 0)
                {
                    // The block clip already covers the graph; only bars that
                    // poke above it need their own clip (identical pixels,
                    // far fewer save/restore pairs per frame).
                    const bool overRange = barI.getY() < int (std::ceil (graph.getY()));
                    if (overRange)
                    {
                        g.saveState();
                        g.reduceClipRegion (barI);
                    }
                    g.setGradientFill (juce::ColourGradient (barGradTop, 0.0f, float (topY), barGradBot, 0.0f, graph.getBottom(), false));
                    g.fillRect (barI);
                    g.setColour (barEdge);
                    g.fillRect (barI.getX(), topY, barI.getWidth(), 1);
                    if (overRange)
                        g.restoreState();
                }

                if (!meteringBars.empty())
                {
                    const int sepY = std::max (topY, int (meteringBars.back().getY()));
                    if (sepY < bottomY)
                    {
                        const bool sepOver = sepY < int (std::ceil (graph.getY()));
                        if (sepOver)
                        {
                            g.saveState();
                            g.reduceClipRegion (juce::Rectangle<int> (slotL, sepY, 1, bottomY - sepY));
                        }
                        g.setGradientFill (juce::ColourGradient (sepGradTop, 0.0f, float (sepY), sepGradBot, 0.0f, graph.getBottom(), false));
                        g.fillRect (slotL, sepY, 1, bottomY - sepY);
                        if (sepOver)
                            g.restoreState();
                    }
                }
                meteringBars.push_back (barI.toFloat());
            }
        }
        else
        {
            if (static_cast<bool> (processor.getUiSetting ("bandShade", false)) && shadeValid)
            {
                const auto shade = makeShadowPath (bandShadeMax.data(), bandShadeMin.data(), n, centres,
                                                   viewLo, viewHi, tiltDbPerOct);
                if (! shade.isEmpty())
                {
                    g.setColour (juce::Colour (0xffeea63a).withAlpha (0.16f));
                    g.fillPath (shade);
                }
            }

            // Line / Fill / Half Fill / XRay. Fill closes the trace down to the
            // graph floor, so the area under the spectrum is shaded.
            auto drawTrace = [&] (const std::vector<float>& values, juce::Colour colour,
                                  float alpha, float thickness, bool fill)
            {
                juce::Path path = makeCurvePath (values.data(), n, centres, viewLo, viewHi, tiltDbPerOct);
                if (path.isEmpty()) return;

                if (fill)
                {
                    const auto bounds = path.getBounds();
                    juce::Path filled = path;
                    filled.lineTo (bounds.getRight(), graph.getBottom());
                    filled.lineTo (bounds.getX(), graph.getBottom());
                    filled.closeSubPath();
                    g.setGradientFill (juce::ColourGradient (colour.withAlpha (alpha), 0.0f, graph.getY(),
                                                             colour.withAlpha (0.04f), 0.0f, graph.getBottom(), false));
                    g.fillPath (filled);
                }
                g.setColour (colour.withAlpha (0.95f));
                g.strokePath (path, juce::PathStrokeType (thickness));
            };

            if (showPeak)
                drawTrace (peakCurve, barGradTop, fillAlpha, both ? 1.3f : 1.7f, fillStyle);
            if (showRms)
                drawTrace (rmsCurve, barGradTop.brighter (0.55f), fillAlpha, 1.7f,
                           fillStyle && ! both);
        }

        // Peak hold lines
        if (hold.getSelectedId() != 1)
        {
            for (int i = 0; i < n; ++i)
            {
                if (centres[size_t (i)] < viewLo || centres[size_t (i)] > viewHi) continue;
                if (! bandAuditionIncludes (centres[size_t (i)])) continue;
                const float tiltOffset = tiltDbPerOct * std::log2 (centres[size_t (i)] / 1000.0f);
                const float db = bandHeld[i] + tiltOffset;
                if (!std::isfinite (db) || db <= floorDb) continue;
                const float f0 = i == 0 ? centres[0] / 1.12f : std::sqrt (centres[size_t (i-1)] * centres[size_t (i)]);
                const float f1 = i == n-1 ? centres[size_t (n-1)] * 1.12f : std::sqrt (centres[size_t (i)] * centres[size_t (i+1)]);
                const float x = xForHz (f0), x2 = xForHz (f1), hy = yForDb (db);
                g.setColour (holdLine);
                g.fillRect (x, hy, std::max (1.0f, x2 - x), 2.0f);
            }
        }

        // In bar styles the RMS line rides on top of the bars. In line/fill
        // styles it was already stroked above.
        if (barsStyle && showRms && barThreads) // v0.76
        {
            juce::Path rmsPath = makeCurvePath (rmsCurve.data(), n, centres, viewLo, viewHi, tiltDbPerOct);
            g.setColour (barGradTop.brighter (0.55f).withAlpha (0.95f));
            g.strokePath (rmsPath, juce::PathStrokeType (1.6f));
        }

        g.restoreState();

    }
    else
    {
        // Legacy FFT rendering. Bars keep their old geometry; line/fill styles
        // draw the same band values as a trace without touching the FFT/peak
        // maths.
        const int styleId = plotStyleId();
        const bool barsStyle = styleId == 1;
        const bool fillStyle = styleId >= 3;
        const bool peakOnly = md == 3;
        const bool both = md == 4;
        const bool showPeak = peakOnly || both;
        const bool showRms = ! peakOnly;
        const float fillAlpha = styleId == 3 ? 0.55f : styleId == 4 ? 0.28f : 0.16f;
        float viewLo = 0.0f, viewHi = 0.0f;
        viewRangeHz (viewLo, viewHi);
        // With a zoomed view the linear slot geometry is wrong: bars must
        // be placed by frequency like in sixth mode.
        const bool freqGeom = sixth || graphZoomActive();

        std::vector<float> centres (size_t (count), 0.0f), rmsVals (size_t (count), 0.0f), peakVals (size_t (count), 0.0f);
        for (int i = 0; i < count; ++i)
        {
            float low, high;
            getBandEdges (i, count, firstBand, divisions, low, high);
            centres[size_t (i)] = std::sqrt (low * high);
            rmsVals[size_t (i)] = bandSmoothed[i];
            peakVals[size_t (i)] = bandPeak[i];
        }
        rmsVals = displayCurve (rmsVals.data(), count, centres);
        peakVals = displayCurve (peakVals.data(), count, centres);
        dimOutsideSolo (rmsVals, centres);
        dimOutsideSolo (peakVals, centres);

        if (barsStyle)
        {
            juce::Path rmsOverlay;
            if (both)
                rmsOverlay = makeCurvePath (rmsVals.data(), count, centres,
                                            viewLo, viewHi, tiltDbPerOct);

            for (int i = 0; i < count; ++i)
            {
                float low, high;
                getBandEdges (i, count, firstBand, divisions, low, high);
                float center = std::sqrt (low * high);
                if (center < viewLo || center > viewHi) continue;
                if (! bandAuditionIncludes (center)) continue;
                float tiltOffset = tiltDbPerOct * std::log2 (center / 1000.0f);
                float rmsDb = showPeak ? peakVals[size_t (i)] + tiltOffset
                                       : rmsVals[size_t (i)] + tiltOffset;
                float v = rmsDb;
                float x = freqGeom ? xForHz (low) + 0.6f : graph.getX() + i * slot + 0.6f;
                float barWidth = freqGeom ? xForHz (high) - xForHz (low) : slot;
                float y = yForDb (v);

                g.setColour (barGradTop);
                g.fillRect (x, y, std::max (1.0f, barWidth - 1.2f), graph.getBottom() - y);

                if (hold.getSelectedId() != 1)
                {
                    float hy = yForDb (bandHeld[i] + tiltOffset);
                    g.setColour (holdLine);
                    g.fillRect (x, hy, std::max (1.0f, barWidth - 1.2f), 2.0f);
                }
            }

            if (both && barThreads && ! rmsOverlay.isEmpty()) // v0.76
            {
                g.setColour (barGradTop.brighter (0.55f).withAlpha (0.95f));
                g.strokePath (rmsOverlay, juce::PathStrokeType (1.4f));
            }
        }
        else
        {
            auto drawTrace = [&] (const std::vector<float>& values, juce::Colour colour,
                                  float alpha, float thickness, bool fill)
            {
                juce::Path path = makeCurvePath (values.data(), count, centres,
                                                 viewLo, viewHi, tiltDbPerOct);
                if (path.isEmpty()) return;
                if (fill)
                {
                    const auto bounds = path.getBounds();
                    juce::Path filled = path;
                    filled.lineTo (bounds.getRight(), graph.getBottom());
                    filled.lineTo (bounds.getX(), graph.getBottom());
                    filled.closeSubPath();
                    g.setGradientFill (juce::ColourGradient (colour.withAlpha (alpha), 0.0f, graph.getY(),
                                                             colour.withAlpha (0.04f), 0.0f, graph.getBottom(), false));
                    g.fillPath (filled);
                }
                g.setColour (colour.withAlpha (0.95f));
                g.strokePath (path, juce::PathStrokeType (thickness));
            };

            if (showPeak)
                drawTrace (peakVals, barGradTop, fillAlpha, both ? 1.3f : 1.7f, fillStyle);
            if (showRms)
                drawTrace (rmsVals, barGradTop.brighter (0.55f), fillAlpha, 1.7f,
                           fillStyle && ! both);
        }
    }
    }
    };

    auto drawGridOverlay = [&]
    {
    // Grid overlay on bars (RTA mode)
    if (shouldUseRta() && !meteringBars.empty())
    {
        const float floorDb = topDb() - rangeDb();
        const int top = int (std::ceil (topDb() / 5.0f) * 5.0f);
        const int bottom = int (std::floor (floorDb / 5.0f) * 5.0f);
        const int step = (top - bottom) > 80 ? 10 : 5;

        auto gridRow = [top, bottom] (int db, float y)
        {
            if (db == bottom) return int (std::floor (y));
            if (db == top) return int (std::round (y));
            return int (std::floor (y)) + 1;
        };

        g.setColour (juce::Colours::black.withAlpha (0.40f));
        for (const auto& bar : meteringBars)
        {
            const int bx = int (std::floor (bar.getX()));
            const int bw = int (std::round (bar.getRight())) - bx;
            for (int db = top; db >= bottom; db -= step)
            {
                const int row = gridRow (db, yForDb (float (db)));
                if (float (row) > bar.getBottom() || float (row + 1) < bar.getY()) continue;
                g.fillRect (bx, row, bw, 1);
            }
        }
    }
    };

    // Reference overlay: the same RtaBank engine as the mix, drawn as bars so
    // A and B can be compared band by band with identical geometry/ballistics.
    const bool showReference = referenceGraphEnabled && processor.hasLoadedReference();
    auto drawReferenceOverlay = [&]
    {
    if (showReference)
    {
        // v0.84: transparencia de la referencia desde Ajustes > Analyzer
        // (refOpacity 160..10 %, por defecto 100 % = aspecto habitual; >100 %
        // refuerza los alfas de fabrica que vienen suaves, con clamp en 1.0).
        // El multiplicador va en CADA alfa de abajo: withAlpha() es absoluto,
        // por eso el withAlpha inicial de v0.39 no tenia efecto real.
        const float refMul = juce::jlimit (0.0f, 1.6f, refOpacityMul);
        const float floorDb = topDb() - rangeDb();

        if (shouldUseRta())
        {
            const auto& centres = rtaLive.getBandCentersHz();
            const int n = std::min (count, int (centres.size()));
            float viewLo = 0.0f, viewHi = 0.0f;
            viewRangeHz (viewLo, viewHi);
            const int bottomY = int (std::ceil (graph.getBottom()));

            g.saveState();
            g.reduceClipRegion (graph.toNearestInt());

            const int styleId = plotStyleId();
            const bool barsStyle = styleId == 1;
            const bool fillStyle = styleId >= 3;
            const bool peakOnly = md == 3;
            const bool both = md == 4;
            const bool showPeak = peakOnly || both;
            const bool showRms = ! peakOnly;
            const float fillAlpha = styleId == 3 ? 0.55f : styleId == 4 ? 0.28f : 0.16f;

            displayCurveInto (dispCurveScratchRms, referenceBandRmsCurve.data(), n, centres);
            displayCurveInto (dispCurveScratchPeak, referenceBandPeak.data(), n, centres);
            std::vector<float>& refRms = dispCurveScratchRms;
            std::vector<float>& refPeak = dispCurveScratchPeak;
            dimOutsideSolo (refRms, centres);
            dimOutsideSolo (refPeak, centres);

            // P1 (REFFREY BAND): envolvente min-max entre slots cargados,
            // alrededor del promedio B. Solo display (cache de slots).
            if (referenceAverageEnabled && processor.referenceCount() >= 2
                && int (refBandMinDb.size()) == n && int (refBandMaxDb.size()) == n)
            {
                std::vector<float> loV (refBandMinDb.begin(), refBandMinDb.end());
                std::vector<float> hiV (refBandMaxDb.begin(), refBandMaxDb.end());
                loV = displayCurve (loV.data(), n, centres);
                hiV = displayCurve (hiV.data(), n, centres);
                dimOutsideSolo (loV, centres);
                dimOutsideSolo (hiV, centres);
                juce::Path env;
                bool started = false;
                for (int i = 0; i < n; ++i)
                {
                    const float c = centres[size_t (i)];
                    if (c < viewLo || c > viewHi) continue;
                    const float tilt = tiltDbPerOct * std::log2 (c / 1000.0f);
                    const float x = xForHz (c);
                    const float y = yForDb (hiV[size_t (i)] + tilt);
                    if (! started) { env.startNewSubPath (x, y); started = true; }
                    else env.lineTo (x, y);
                }
                for (int i = n - 1; i >= 0; --i)
                {
                    const float c = centres[size_t (i)];
                    if (c < viewLo || c > viewHi) continue;
                    const float tilt = tiltDbPerOct * std::log2 (c / 1000.0f);
                    const float x = xForHz (c);
                    const float y = yForDb (loV[size_t (i)] + tilt);
                    env.lineTo (x, y);
                }
                env.closeSubPath();
                g.setColour (overlayCol.withAlpha (0.13f * refMul));
                g.fillPath (env);
            }

            if (barsStyle)
            {
                for (int i = 0; i < n; ++i)
                {
                    const float center = centres[size_t (i)];
                    if (center < viewLo || center > viewHi) continue;
                    if (! bandAuditionIncludes (center)) continue;

                    const float tiltOffset = tiltDbPerOct * std::log2 (center / 1000.0f);
                    const float v = (showPeak ? refPeak[size_t (i)] : refRms[size_t (i)]) + tiltOffset;
                    if (! std::isfinite (v) || v <= floorDb - 0.05f) continue;

                    const float f0 = i == 0 ? centres[0] / 1.12f : std::sqrt (centres[size_t (i-1)] * center);
                    const float f1 = i == n-1 ? centres[size_t (n-1)] * 1.12f : std::sqrt (center * centres[size_t (i+1)]);
                    const int slotL = int (std::floor (xForHz (f0)));
                    const int slotR = int (std::floor (xForHz (f1)));
                    const int topY = int (std::floor (yForDb (v)));
                    const int wI = std::max (1, slotR - slotL - 1);
                    const int hI = std::max (0, bottomY - topY);

                    if (hI > 0)
                    {
                        const juce::Rectangle<int> barI (slotL + 1, topY, wI, hI);
                        g.setColour (overlayCol.withAlpha (0.20f * refMul));
                        g.fillRect (barI);
                        g.setColour (overlayCol.withAlpha (0.95f * refMul));
                        g.fillRect (barI.getX(), topY, barI.getWidth(), 2);
                        g.setColour (overlayCol.withAlpha (0.55f * refMul));
                        g.drawVerticalLine (barI.getX(), float (topY), float (bottomY));
                        g.drawVerticalLine (barI.getRight() - 1, float (topY), float (bottomY));
                    }
                }

                if (barThreads && showRms) // v0.76
                {
                    juce::Path path = makeCurvePath (refRms.data(), n, centres, viewLo, viewHi, tiltDbPerOct);
                    g.setColour (overlayCol.withAlpha (0.95f * refMul));
                    g.strokePath (path, juce::PathStrokeType (1.5f));
                }
                else if (barThreads && showPeak) // v0.76
                {
                    juce::Path path = makeCurvePath (refPeak.data(), n, centres, viewLo, viewHi, tiltDbPerOct);
                    g.setColour (overlayCol.withAlpha (0.8f * refMul));
                    g.strokePath (path, juce::PathStrokeType (1.1f));
                }
            }
            else
            {
                auto drawTrace = [&] (const std::vector<float>& values, float alpha,
                                      float thickness, bool fill)
                {
                    juce::Path path = makeCurvePath (values.data(), n, centres, viewLo, viewHi, tiltDbPerOct);
                    if (path.isEmpty()) return;
                    if (fill)
                    {
                        const auto bounds = path.getBounds();
                        juce::Path filled = path;
                        filled.lineTo (bounds.getRight(), graph.getBottom());
                        filled.lineTo (bounds.getX(), graph.getBottom());
                        filled.closeSubPath();
                        g.setGradientFill (juce::ColourGradient (overlayCol.withAlpha (alpha * refMul), 0.0f, graph.getY(),
                                                                 overlayCol.withAlpha (0.03f * refMul), 0.0f, graph.getBottom(), false));
                        g.fillPath (filled);
                    }
                    g.setColour (overlayCol.withAlpha (0.95f * refMul));
                    g.strokePath (path, juce::PathStrokeType (thickness));
                };

                if (showPeak)
                    drawTrace (refPeak, fillAlpha, both ? 1.2f : 1.6f, fillStyle);
                if (showRms)
                    drawTrace (refRms, fillAlpha, 1.6f, fillStyle && ! both);
            }
            g.restoreState();
        }
        else
        {
            const int styleId = plotStyleId();
            const bool barsStyle = styleId == 1;
            const bool fillStyle = styleId >= 3;
            const bool peakOnly = md == 3;
            const bool both = md == 4;
            const bool showPeak = peakOnly || both;
            const bool showRms = ! peakOnly;
            const float fillAlpha = styleId == 3 ? 0.55f : styleId == 4 ? 0.28f : 0.16f;
            float viewLo = 0.0f, viewHi = 0.0f;
            viewRangeHz (viewLo, viewHi);
            const bool freqGeom = sixth || graphZoomActive();

            std::vector<float> centres (size_t (count), 0.0f), rmsVals (size_t (count), 0.0f), peakVals (size_t (count), 0.0f);
            for (int i = 0; i < count; ++i)
            {
                float low, high;
                getBandEdges (i, count, firstBand, divisions, low, high);
                centres[size_t (i)] = std::sqrt (low * high);
                rmsVals[size_t (i)] = referenceBandSmoothed[i];
                peakVals[size_t (i)] = referenceBandPeak[i];
            }
            rmsVals = displayCurve (rmsVals.data(), count, centres);
            peakVals = displayCurve (peakVals.data(), count, centres);
            // Same visibility as the mix: a soloed band hides the reference
            // bands that are not being heard either.
            dimOutsideSolo (rmsVals, centres);
            dimOutsideSolo (peakVals, centres);

            if (barsStyle)
            {
                for (int i = 0; i < count; ++i)
                {
                    float low, high;
                    getBandEdges (i, count, firstBand, divisions, low, high);
                    const float center = std::sqrt (low * high);
                    if (center < viewLo || center > viewHi) continue;
                    if (! bandAuditionIncludes (center)) continue;

                    const float tiltOffset = tiltDbPerOct * std::log2 (center / 1000.0f);
                    const float db = (showPeak ? peakVals[size_t (i)] : rmsVals[size_t (i)]) + tiltOffset;
                    if (! std::isfinite (db) || db <= floorDb - 0.05f) continue;

                    const float x = freqGeom ? xForHz (low) + 0.6f : graph.getX() + i * slot + 0.6f;
                    const float barWidth = freqGeom ? xForHz (high) - xForHz (low) : slot;
                    const float y = yForDb (db);

                    g.setColour (overlayCol.withAlpha (0.20f * refMul));
                    g.fillRect (x, y, std::max (1.0f, barWidth - 1.2f), graph.getBottom() - y);
                    g.setColour (overlayCol.withAlpha (0.95f * refMul));
                    g.fillRect (x, y, std::max (1.0f, barWidth - 1.2f), 2.0f);
                }
            }
            else
            {
                auto drawTrace = [&] (const std::vector<float>& values, float alpha,
                                      float thickness, bool fill)
                {
                    juce::Path path = makeCurvePath (values.data(), count, centres,
                                                     viewLo, viewHi, tiltDbPerOct);
                    if (path.isEmpty()) return;
                    if (fill)
                    {
                        const auto bounds = path.getBounds();
                        juce::Path filled = path;
                        filled.lineTo (bounds.getRight(), graph.getBottom());
                        filled.lineTo (bounds.getX(), graph.getBottom());
                        filled.closeSubPath();
                        g.setGradientFill (juce::ColourGradient (overlayCol.withAlpha (alpha * refMul), 0.0f, graph.getY(),
                                                                 overlayCol.withAlpha (0.03f * refMul), 0.0f, graph.getBottom(), false));
                        g.fillPath (filled);
                    }
                    g.setColour (overlayCol.withAlpha (0.95f * refMul));
                    g.strokePath (path, juce::PathStrokeType (thickness));
                };

                if (showPeak)
                    drawTrace (peakVals, fillAlpha, both ? 1.2f : 1.6f, fillStyle);
                if (showRms)
                    drawTrace (rmsVals, fillAlpha, 1.6f, fillStyle && ! both);
            }
        }
    }
    };

    // The monitored source wins the overlap: A (mix) is stroked over the
    // reference, B (reference) over the mix. In "solo delta" view the traces
    // step aside so only the delta curve (drawn below) remains.
    const bool soloDeltaView = soloDeltaActive();
    const bool tonalSoloView = tonalEnabled && tonalOnly; // v0.81: sin trazas en vivo
    if (! soloDeltaView && ! tonalSoloView)
    {
        if (! processor.audition.load())
            drawReferenceOverlay();
        drawMixTrace();
        drawGridOverlay();
        if (processor.audition.load())
            drawReferenceOverlay();
    }

    // P1 (REFFREY XRAY): la curva de mezcla fuera de la banda del grupo se
    // resalta en rojo (arriba) o azul (abajo). Solo display; md==3 (peak)
    // no se compara contra la banda de potencia de los slots.
    if (referenceAverageEnabled && processor.referenceCount() >= 2 && mixGraphEnabled
        && ! soloDeltaView && ! tonalSoloView && md != 3 && shouldUseRta()
        && int (refBandMinDb.size()) == count && int (refBandMaxDb.size()) == count)
    {
        std::vector<float> centres2 (size_t (count), 0.0f), mixVals (size_t (count), 0.0f);
        float vlo = 0.0f, vhi = 0.0f;
        viewRangeHz (vlo, vhi);
        const auto& rc = rtaLive.getBandCentersHz();
        for (int i = 0; i < count; ++i)
        {
            centres2[size_t (i)] = i < int (rc.size()) ? rc[size_t (i)] : 0.0f;
            mixVals[size_t (i)] = bandRmsCurve[i];
        }
        mixVals = displayCurve (mixVals.data(), count, centres2);
        std::vector<float> loV2 (refBandMinDb.begin(), refBandMinDb.end());
        std::vector<float> hiV2 (refBandMaxDb.begin(), refBandMaxDb.end());
        loV2 = displayCurve (loV2.data(), count, centres2);
        hiV2 = displayCurve (hiV2.data(), count, centres2);

        auto bandState = [&] (int i)
        {
            const float v = mixVals[size_t (i)];
            return v > hiV2[size_t (i)] ? 1 : (v < loV2[size_t (i)] ? -1 : 0);
        };
        auto bandPoint = [&] (int i)
        {
            const float c = centres2[size_t (i)];
            const float tilt = tiltDbPerOct * std::log2 (c / 1000.0f);
            return juce::Point<float> (xForHz (c), yForDb (mixVals[size_t (i)] + tilt));
        };

        g.saveState();
        g.reduceClipRegion (graph.toNearestInt());
        for (int i = 0; i + 1 < count; ++i)
        {
            const int st = bandState (i) != 0 ? bandState (i) : bandState (i + 1);
            if (st == 0) continue;
            const float c0 = centres2[size_t (i)], c1 = centres2[size_t (i + 1)];
            if (c0 < vlo || c0 > vhi || c1 < vlo || c1 > vhi) continue;
            if (bandAuditionActive() && (! bandAuditionIncludes (c0) || ! bandAuditionIncludes (c1))) continue;
            juce::Path segPath;
            const auto p0 = bandPoint (i), p1 = bandPoint (i + 1);
            segPath.startNewSubPath (p0);
            segPath.lineTo (p1);
            g.setColour (st > 0 ? juce::Colour (0xffff5a3c) : juce::Colour (0xff4da3ff));
            g.strokePath (segPath, juce::PathStrokeType (2.2f));
        }
        g.restoreState();
    }

    // P1 width-by-frequency: 0 en el piso del grafico, 1 en el centro.
    // Violeta = mezcla, cian (overlayCol) = referencia en vivo. Solo display.
    if (widthCurveEnabled && shouldUseRta() && ! soloDeltaView && ! tonalSoloView
        && widthMapCount == count)
    {
        const auto& centresW = rtaLive.getBandCentersHz();
        const int nW = juce::jmin (count, int (centresW.size()));
        float vloW = 0.0f, vhiW = 0.0f;
        viewRangeHz (vloW, vhiW);

        auto drawWidthCurve = [&] (const std::array<float, 512>& vals,
                                   const std::array<bool, 512>& valid, juce::Colour col)
        {
            g.saveState();
            g.reduceClipRegion (graph.toNearestInt());
            juce::Path path;
            bool started = false;
            for (int i = 0; i < nW; ++i)
            {
                const float c = centresW[size_t (i)];
                if (! valid[size_t (i)] || c < vloW || c > vhiW
                    || (bandAuditionActive() && ! bandAuditionIncludes (c)))
                {
                    started = false;
                    continue;
                }
                const float x = xForHz (c);
                const float y = graph.getBottom()
                              - juce::jlimit (0.0f, 1.0f, vals[size_t (i)]) * graph.getHeight() * 0.5f;
                if (! started) { path.startNewSubPath (x, y); started = true; }
                else path.lineTo (x, y);
            }
            g.setColour (col);
            g.strokePath (path, juce::PathStrokeType (1.6f));
            g.restoreState();
        };

        drawWidthCurve (widthRefBand, widthRefValid, overlayCol.withAlpha (0.9f));
        drawWidthCurve (widthMixBand, widthMixValid, juce::Colour (0xffc792ff).withAlpha (0.95f));

        g.setColour (Colors::textDim.withAlpha (0.85f));
        g.setFont (11.0f);
        g.drawText ("Ancho: violeta mezcla / cian ref (0 mono abajo, 1 al centro)",
                    int (graph.getX()) + 8, int (graph.getY()) + 6, 430, 16,
                    juce::Justification::centredLeft);
    }

    // v0.79: snapshot congelado + mapa tonal (contornos p10-p90).
    if (snapEnabled && ! tonalSoloView) // v0.81: el snapshot tambien dibuja mix/ref
        drawSnapshots (g);
    if (tonalEnabled)
        drawTonalBalance (g);
    // v0.84: sin marcadores HP/LP/BP arriba; la region sombreada los reemplaza.


    // v0.79: barras de EQ sugerida (abajo del grafo, arriba del carril delta).
    if (eqSuggestEnabled)
        drawEqSuggest (g);

    // Master Scope: delta curve or zone bars share this lane; in curve view
    // the selected deltaSpan maps to the half-height. Orange = mix above ref.
    if (deltaCurveEnabled && mixGraphEnabled && referenceGraphEnabled
        && processor.hasLoadedReference())
    {
        std::vector<float> dCentres, dLows, dHighs;
        getDisplayBands (dCentres, dLows, dHighs);
        const int dn = int (dCentres.size());
        if (dn > 1)
        {
            g.saveState();
            const auto deltaArea = deltaStripActive() ? deltaLane : graph;
            g.reduceClipRegion (deltaArea.toNearestInt());

            if (deltaStripActive())
            {
                g.setColour (juce::Colour (0xff3e3d3d));
                g.drawHorizontalLine (int (std::round (deltaArea.getY())),
                                      deltaArea.getX(), deltaArea.getRight());
                if (deltaViewMode == 0)
                {
                    spanUpBtn = { deltaArea.getX() + 6.0f, deltaArea.getY() + 3.0f, 31.0f, 16.0f };
                    spanDnBtn = { deltaArea.getX() + 40.0f, deltaArea.getY() + 3.0f, 31.0f, 16.0f };
                    // v0.25 estilo REFERENCE3: chips de escala en blanco con
                    // texto oscuro (antes caja oscura con texto claro).
                    const auto drawSpanButton = [&] (juce::Rectangle<float> r, const juce::String& text)
                    {
                        g.setColour (juce::Colours::white);
                        g.fillRoundedRectangle (r, 3.0f);
                        g.setColour (juce::Colour (0xff1a1a1a));
                        g.setFont (10.0f);
                        g.drawText (text, r.toNearestInt(), juce::Justification::centred);
                    };
                    drawSpanButton (spanUpBtn, "+" + juce::String (deltaSpan()));
                    drawSpanButton (spanDnBtn, "-" + juce::String (deltaSpan()));
                }
                else
                {
                    spanUpBtn = {};
                    spanDnBtn = {};
                }
            }
            else
            {
                spanUpBtn = {};
                spanDnBtn = {};
            }

            // v0.25: la fila de match vive arriba del grafico; aqui ya no
            // se dibuja la pildora duplicada.
            const float midY = deltaArea.getCentreY();
            // v0.23: escala propia del delta (+/-span dB al borde de la franja).
            const float pxPerDb = (deltaArea.getHeight() * 0.5f)
                                / juce::jmax (1.0f, float (deltaSpan()));
            const float lMix = processor.meterLufsIntegrated.load();
            const float lRef = processor.referenceIntegratedLufsLive();

            // v0.84 fix: loudness de banda ancha de la MISMA ventana del
            // delta (series ya suavizadas por "Ventana delta", mismo tramo
            // en ambos lados) para la nivelacion interna. Antes se usaban
            // los LUFS integrados historicos, que acumulan desde momentos/
            // secciones distintas en cada transporte: con la misma cancion
            // sincronizada eso agregaba un corrimiento constante (A-B +1.3
            // -> todas las pildoras -1.3) que desaparecia al apagar la
            // nivelacion. Banda ancha = suma de potencias de las bandas
            // visibles; senales identicas danlo mismo valor por construccion.
            float deltaViewLo = 0.0f, deltaViewHi = 0.0f;
            viewRangeHz (deltaViewLo, deltaViewHi);
            auto deltaBroadband = [&] (bool isRef) -> float
            {
                double sum = 0.0;
                int cnt = 0;
                for (int i = 0; i < dn; ++i)
                {
                    const float hz = dCentres[size_t (i)];
                    if (hz < deltaViewLo || hz > deltaViewHi) continue;
                    const float v = deltaSeriesValid
                        ? (isRef ? deltaRefSeries[size_t (i)] : deltaMixSeries[size_t (i)])
                        : (isRef ? referenceBandSmoothed[size_t (i)] : bandSmoothed[size_t (i)]);
                    if (v <= -100.0f) continue;
                    sum += std::pow (10.0, double (v) / 10.0);
                    ++cnt;
                }
                return cnt > 0 ? float (10.0 * std::log10 (sum + 1.0e-12)) : -120.0f;
            };
            const float mixBroad = deltaBroadband (false);
            const float refBroad = deltaBroadband (true);
            const bool broadValid = mixBroad > -100.0f && refBroad > -100.0f;

            if (deltaViewMode == 2)
            {
                // Three fixed analysis bands (20-320 / 320-3000 / 3000-20000 Hz),
                // with a fixed +/-6 dB scale and a neutral +/-1 dB deadband.
                const float rowsTop = deltaArea.getY() + 20.0f;
                const float rowsBottom = deltaArea.getBottom() - 2.0f;
                const float rowH = juce::jmax (7.0f, (rowsBottom - rowsTop) / 4.0f);
                const float barLeft = deltaArea.getX() + 73.0f;
                const float barRight = deltaArea.getRight() - 65.0f;
                const float barMid = (barLeft + barRight) * 0.5f;
                const float halfW = juce::jmax (1.0f, (barRight - barLeft) * 0.5f);
                const char* labels[3] = { "Low", "Mid", "High" };
                for (int z = 0; z < 3; ++z)
                {
                    const float y = rowsTop + rowH * float (z);
                    const float textH = juce::jmax (8.0f, rowH);
                    const float barH = juce::jmin (9.0f, rowH * 0.48f);
                    const float barY = y + (rowH - barH) * 0.5f;
                    g.setColour (juce::Colour (0xff9a9a9a));
                    g.setFont (9.0f);
                    g.drawText (labels[z], int (deltaArea.getX()) + 6, int (y), 58, int (textH),
                                juce::Justification::centredLeft);
                    g.setColour (juce::Colour (0xff222222));
                    g.fillRoundedRectangle (barLeft, barY, barRight - barLeft, barH, 2.0f);
                    g.setColour (juce::Colours::white.withAlpha (0.48f));
                    g.drawVerticalLine (int (std::round (barMid)), barY - 1.0f, barY + barH + 1.0f);
                    if (zoneValid)
                    {
                        const float value = juce::jlimit (-6.0f, 6.0f, zoneDb[z]);
                        const float width = std::abs (value) / 6.0f * halfW;
                        const auto neutral = std::abs (zoneDb[z]) <= 1.0f;
                        // v0.25 estilo REFERENCE3: barra azul unica; el signo
                        // lo indica el texto (+/- dB) de la derecha.
                        const auto colour = neutral ? juce::Colour (0xff9a9a9a)
                                                    : juce::Colour (0xff2f9be0);
                        g.setColour (colour);
                        if (value >= 0.0f)
                            g.fillRoundedRectangle (barMid, barY, width, barH, 2.0f);
                        else
                            g.fillRoundedRectangle (barMid - width, barY, width, barH, 2.0f);
                        const auto valueText = (zoneDb[z] >= 0.0f ? juce::String ("+") : juce::String ())
                                             + juce::String (zoneDb[z], 1) + " dB";
                        g.setColour (colour);
                        g.drawText (valueText, int (deltaArea.getRight()) - 60, int (y), 56, int (textH),
                                    juce::Justification::centredRight);
                    }
                    else
                    {
                        g.setColour (juce::Colour (0xff9a9a9a));
                        g.drawText ("-%", int (deltaArea.getRight()) - 60, int (y), 56, int (textH),
                                    juce::Justification::centredRight);
                    }
                }

                // Fourth row: stereo phase correlation. Mix and reference share
                // a fixed -1..+1 axis centred on zero; no new paint-time analysis.
                const float y = rowsTop + rowH * 3.0f;
                g.setFont (10.0f);
                g.setColour (juce::Colour (0xff9a9a9a));
                const float textH = juce::jmax (8.0f, rowH);
                const float phaseGap = juce::jmin (8.0f, rowH * 0.32f);
                const float mixTrackY = y + rowH * 0.5f - phaseGap;
                const float refTrackY = y + rowH * 0.5f + phaseGap;
                g.drawText ("Fase", int (deltaArea.getX()) + 6, int (y), 43, int (textH),
                            juce::Justification::centredLeft);
                const float phaseLeft = deltaArea.getX() + 73.0f;
                const float phaseRight = deltaArea.getRight() - 65.0f;
                const float phaseMid = (phaseLeft + phaseRight) * 0.5f;
                const float phaseHalf = juce::jmax (1.0f, (phaseRight - phaseLeft) * 0.5f);
                g.setColour (juce::Colour (0xff222222));
                g.drawLine (phaseLeft, mixTrackY, phaseRight, mixTrackY, 3.0f);
                g.drawLine (phaseLeft, refTrackY, phaseRight, refTrackY, 3.0f);
                g.setColour (juce::Colours::white.withAlpha (0.48f));
                g.drawLine (phaseMid, mixTrackY - 2.0f, phaseMid, refTrackY + 2.0f, 1.0f);
                const float mixCorr = juce::jlimit (-1.0f, 1.0f, processor.inCorr.load (std::memory_order_relaxed));
                const float refCorr = processor.refCorr.load (std::memory_order_relaxed);
                const auto drawPhase = [&] (float value, float yy, juce::Colour colour)
                {
                    const float x = phaseMid + value * phaseHalf;
                    g.setColour (colour);
                    g.drawLine (phaseMid, yy, x, yy, 2.4f);
                    g.fillEllipse (x - 2.5f, yy - 2.5f, 5.0f, 5.0f);
                };
                drawPhase (mixCorr, mixTrackY, juce::Colour (0xff4fc3f7));
                if (refCorr >= -1.0f && refCorr <= 1.0f)
                    drawPhase (refCorr, refTrackY, juce::Colour (0xff9a9a9a));
                g.setColour (juce::Colour (0xff9a9a9a));
                const auto mixText = "M " + juce::String (mixCorr >= 0.0f ? "+" : "") + juce::String (mixCorr, 2);
                const auto refText = refCorr >= -1.0f && refCorr <= 1.0f
                    ? "R " + juce::String (refCorr >= 0.0f ? "+" : "") + juce::String (refCorr, 2)
                    : juce::String ("R -");
                g.drawText (mixText + " / " + refText, int (deltaArea.getRight()) - 106,
                            int (y), 102, int (textH), juce::Justification::centredRight);
            }
            else
            {
                // v0.25 estilo REFERENCE3: banda neutra gris alrededor de 0 dB
                // (+/-1 dB, la misma zona muerta que usan las barras de zona).
                {
                    const float bandPx = juce::jmax (2.0f, 1.0f * pxPerDb);
                    g.setColour (juce::Colour (0xff9a9a9a).withAlpha (0.22f));
                    g.fillRect (deltaArea.getX(), midY - bandPx,
                                deltaArea.getWidth(), bandPx * 2.0f);
                }
                g.setColour (juce::Colours::white.withAlpha (0.55f));
                g.drawHorizontalLine (int (std::round (midY)),
                                      deltaArea.getX(), deltaArea.getRight());

                // Internal levelling for the delta ONLY: relative shift from
                // the window broadband difference computed above (only the
                // difference matters for A-B, absolute target does not).
                float mixSh = 0.0f, refSh = 0.0f;
                if (broadValid && int (processor.getUiSetting ("refNormLufs", 1)) != 0)
                    mixSh = -juce::jlimit (-24.0f, 24.0f, mixBroad - refBroad);
                for (int i = 0; i < dn - 1; ++i)
                {
                    // Skip segments outside the (possibly zoomed) view:
                    // xForHz clamps out-of-view centres to the edges and
                    // would draw a spurious line along the border.
                    if (dCentres[size_t (i)] < deltaViewLo || dCentres[size_t (i)] > deltaViewHi
                        || dCentres[size_t (i + 1)] < deltaViewLo || dCentres[size_t (i + 1)] > deltaViewHi)
                        continue;
                    const float m0 = (deltaSeriesValid ? deltaMixSeries[size_t (i)] : bandSmoothed[size_t (i)]) + mixSh;
                    const float r0 = (deltaSeriesValid ? deltaRefSeries[size_t (i)] : referenceBandSmoothed[size_t (i)]) + refSh;
                    const float m1 = (deltaSeriesValid ? deltaMixSeries[size_t (i + 1)] : bandSmoothed[size_t (i + 1)]) + mixSh;
                    const float r1 = (deltaSeriesValid ? deltaRefSeries[size_t (i + 1)] : referenceBandSmoothed[size_t (i + 1)]) + refSh;
                    const float d0 = m0 - r0;
                    const float d1 = m1 - r1;
                    if (d0 <= -100.0f || d1 <= -100.0f) continue;
                    const float x0 = xForHz (dCentres[size_t (i)]);
                    const float x1 = xForHz (dCentres[size_t (i + 1)]);
                    // v0.25 estilo REFERENCE3: curva cian unica (el signo ya
                    // lo dan las pildoras por rango y las barras de zona).
                    g.setColour (juce::Colour (0xff4fc3f7));
                    g.drawLine (x0, midY - d0 * pxPerDb, x1, midY - d1 * pxPerDb, 1.8f);
                }

                // Existing fixed per-range readout remains in curve mode only.
                const bool strip = deltaStripActive();
                const int valueY = strip ? int (deltaArea.getBottom()) - 15
                                          : int (deltaArea.getY()) + 17;
                const int pillW = 54;
                g.setFont (10.0f);
                for (int b = 0; b < kBandRangeCount; ++b)
                {
                    const float bx0 = xForHz (kBandRangeLow[b]);
                    const float bx1 = xForHz (kBandRangeHigh[b]);
                    const float bcx = (bx0 + bx1) * 0.5f;
                    if (bcx < deltaArea.getX() || bcx > deltaArea.getRight()) continue;
                    g.setColour (juce::Colours::white.withAlpha (0.13f));
                    if (bx0 >= deltaArea.getX() && bx0 <= deltaArea.getRight())
                        g.drawVerticalLine (int (std::round (bx0)), deltaArea.getY(), deltaArea.getBottom());
                    if (bx1 >= deltaArea.getX() && bx1 <= deltaArea.getRight())
                        g.drawVerticalLine (int (std::round (bx1)), deltaArea.getY(), deltaArea.getBottom());
                    double sum = 0.0;
                    int count = 0;
                    for (int i = 0; i < dn; ++i)
                    {
                        const float hz = dCentres[size_t (i)];
                        if (hz < kBandRangeLow[b] || hz >= kBandRangeHigh[b]) continue;
                        const float mv = (deltaSeriesValid ? deltaMixSeries[size_t (i)] : bandSmoothed[size_t (i)]) + mixSh;
                        const float rv = (deltaSeriesValid ? deltaRefSeries[size_t (i)] : referenceBandSmoothed[size_t (i)]) + refSh;
                        const float dv = mv - rv;
                        if (dv <= -100.0f) continue;
                        sum += dv;
                        ++count;
                    }
                    if (count == 0) continue;
                    const float avg = float (sum / count);
                    const auto txt = (avg >= 0.0f ? juce::String ("+") : juce::String ())
                                   + juce::String (avg, 1) + " dB";
                    const auto col = avg >= 0.0f ? juce::Colour (0xffe8a52e)
                                                 : juce::Colour (0xff5aa9e6);
                    const float px = bcx - pillW * 0.5f;
                    g.setColour (juce::Colour (0xff0e1216).withAlpha (0.70f));
                    g.fillRoundedRectangle (px, float (valueY) - 1.5f, float (pillW), 16.0f, 3.0f);
                    g.setColour (col);
                    g.drawText (txt, int (px), valueY, pillW, 13, juce::Justification::centred);
                }
            }

            // v0.25: sin pildora duplicada; el match se muestra arriba.

            // Small marker: loudness difference between A and B over the
            // delta window (consistent with the levelling); falls back to
            // the integrated values when a side has no signal in the window.
            if (broadValid || (lMix > -119.0f && lRef > -119.0f))
            {
                const float diffDb = broadValid ? (mixBroad - refBroad) : (lMix - lRef);
                g.setFont (10.0f);
                g.setColour (juce::Colour (0xff4fc3f7));
                const auto txt = juce::String ("A-B ")
                               + (diffDb >= 0.0f ? juce::String ("+") : juce::String ())
                               + juce::String (diffDb, 1) + " dB";
                g.drawText (txt, int (deltaArea.getRight()) - 136,
                            int (deltaArea.getY()) + 3, 130, 14,
                            juce::Justification::centredRight);
            }
            g.restoreState();
        }
    }

    // Band view: current mix vs reference vs delta per range. Off by default,
    // enabled from the front menu.
    if (bandViewEnabled && shouldUseRta()
        && ! rtaLive.getBandCentersHz().empty())
    {
        const auto& centres = rtaLive.getBandCentersHz();
        const int n = std::min (512, int (centres.size()));
        float viewLo = 0.0f, viewHi = 0.0f;
        viewRangeHz (viewLo, viewHi);

        auto averageInRange = [&] (const std::array<float, 512>& values, float lo, float hi)
        {
            double sum = 0.0;
            int count = 0;
            for (int i = 0; i < n; ++i)
            {
                const float centre = centres[size_t (i)];
                if (centre < lo || centre >= hi) continue;
                if (centre < viewLo || centre > viewHi) continue;
                if (! bandAuditionIncludes (centre)) continue;
                sum += std::pow (10.0, double (values[size_t (i)]) / 10.0);
                ++count;
            }
            return count > 0 ? float (10.0 * std::log10 (sum / count + 1.0e-12)) : -120.0f;
        };

        const int rowH = 19;
        const int panelW = 374;
        const int panelH = rowH * kBandRangeCount + 34;
        const int panelX = juce::jmax (int (graph.getX()) + 8, int (graph.getRight()) - panelW - 10);
        const juce::Rectangle<int> panel (panelX, int (graph.getY()) + 8, panelW, panelH);

        g.setColour (Colors::panelBg.withAlpha (0.88f));
        g.fillRoundedRectangle (panel.toFloat(), 6.0f);
        g.setColour (Colors::textDim);
        g.setFont (11.0f);
        g.drawText ("Banda            A (mezcla)   B (ref)   Delta      EQ",
                    panel.reduced (10, 3).removeFromTop (18),
                    juce::Justification::centredLeft);

        g.setFont (11.0f);
        for (int r = 0; r < kBandRangeCount; ++r)
        {
            const float mixDb = averageInRange (bandSmoothed, kBandRangeLow[r], kBandRangeHigh[r]);
            const float refDb = averageInRange (referenceBandSmoothed, kBandRangeLow[r], kBandRangeHigh[r]);
            // -120 dB means that side is silent or not playing: show a dash
            // instead of a meaningless delta against the noise floor.
            const bool hasMix = mixDb > -100.0f;
            const bool hasRef = refDb > -100.0f;
            const float delta = mixDb - refDb;
            const auto dash = juce::String::fromUTF8 ("\xe2\x80\x94");

            const juce::Colour colour = ! hasMix || ! hasRef ? Colors::textDim
                                     : delta > 0.5f ? juce::Colour (0xffe8a52e)
                                     : delta < -0.5f ? juce::Colour (0xff5aa9e6)
                                                     : Colors::textMain;
            const int y = panel.getY() + 30 + r * rowH;

            g.setColour (Colors::textMain);
            g.drawText (bandRangeLabel (r), panel.getX() + 10, y, 88, rowH,
                        juce::Justification::centredLeft);

            g.setColour (Colors::textDim);
            g.drawText (hasMix ? juce::String (mixDb, 1) : dash,
                        panel.getX() + 100, y, 58, rowH,
                        juce::Justification::centredRight);
            g.drawText (hasRef ? juce::String (refDb, 1) : dash,
                        panel.getX() + 164, y, 58, rowH,
                        juce::Justification::centredRight);

            g.setColour (colour);
            g.drawText (hasMix && hasRef
                            ? (delta >= 0.0f ? "+" : "") + juce::String (delta, 1)
                            : dash,
                        panel.getX() + 228, y, 68, rowH,
                        juce::Justification::centredRight);

            // Suggested EQ correction per range: bring A to B, clamped to
            // +/-6 dB so the hint never asks for extreme moves.
            const float suggestion = juce::jlimit (-6.0f, 6.0f, -delta);
            const bool showSuggestion = hasMix && hasRef && std::abs (delta) > 0.5f;
            g.setColour (! showSuggestion ? Colors::textDim
                         : suggestion > 0.0f ? juce::Colour (0xffe8a52e)
                                             : juce::Colour (0xff5aa9e6));
            g.drawText (showSuggestion
                            ? (suggestion >= 0.0f ? "+" : "") + juce::String (suggestion, 1)
                            : dash,
                        panel.getX() + 300, y, 64, rowH,
                        juce::Justification::centredRight);
        }
    }

    // Preset markers
    std::vector<juce::Rectangle<float>> placedPresetLabels;
    auto placePresetLabel = [&] (float center, float y)
    {
        float initial = juce::jlimit (graph.getX() + 52.0f, graph.getRight() - 52.0f, center);
        for (int step = 0; step < 12; ++step)
        {
            int direction = step % 2 ? 1 : -1;
            float offset = step == 0 ? 0.0f : direction * float ((step + 1) / 2) * 104.0f;
            float x = juce::jlimit (graph.getX() + 52.0f, graph.getRight() - 52.0f, initial + offset);
            juce::Rectangle<float> rect (x - 50, y - 17, 100, 34);
            bool overlap = false;
            for (const auto& used : placedPresetLabels)
                if (rect.expanded (2).intersects (used)) { overlap = true; break; }
            if (!overlap) { placedPresetLabels.push_back (rect); return x; }
        }
        placedPresetLabels.emplace_back (initial - 50, y - 17, 100, 34);
        return initial;
    };

    int selectedPreset = songs.getSelectedId();
    if (selectedPreset >= 10000)
    {
        const int customIndex = selectedPreset - 10000;
        selectedPreset = juce::isPositiveAndBelow (customIndex, customPresets.size())
            ? int (customPresets.get (customIndex).getChildWithName ("PresetContent").getProperty ("baseSong", 1))
            : 1;
    }

    int songIndex = selectedPreset - 2;
    if (songIndex >= 0 && songIndex < int (songPresets.size()))
    {
        auto& song = songPresets[size_t (songIndex)];

        float viewLo = 0.0f, viewHi = 0.0f;
        viewRangeHz (viewLo, viewHi);
        for (const auto& m : song.marks)
        {
            if (! markMatchesFilter (m)) continue;
            if (m.high < viewLo || m.low > viewHi) continue;
            // Reffrey references are projected onto our RTA scale here, at
            // paint time only; stored mark values remain the originals.
            float db = adaptedPresetMarkDb (song, m) + float (displayGain.getValue());
            if (db < topDb() - rangeDb() || db > topDb()) continue;

            float x1 = xForHz (m.low), x2 = xForHz (m.high), y = yForDb (db);
            g.setColour (isTRacks ? Colors::trPresetBar : Colors::logicPresetBar);
            g.drawHorizontalLine (int (y), x1, x2);

            float x = placePresetLabel ((x1 + x2) * 0.5f, y);
            g.drawHorizontalLine (int (y), std::min (x, (x1 + x2) * 0.5f), std::max (x, (x1 + x2) * 0.5f));
            g.fillRoundedRectangle (x - 50, y - 17, 100, 34, 8);
            g.setColour (juce::Colours::white);
            g.setFont (10.0f);
            if (graph.getWidth() >= 340.0f && graph.getHeight() >= 200.0f) g.drawText (m.name, int (x - 48), int (y - 16), 96, 16, juce::Justification::centred, true); // v0.84 widgets
            g.setFont (9.0f);
            g.drawText (juce::String (int (std::round (m.low))) + " - " + juce::String (int (std::round (m.high))) + " Hz",
                        int (x - 48), int (y), 96, 15, juce::Justification::centred, true);
        }
    }

    // Bubbles. Each instrument gets its own stable colour and the label width
    // follows the stored octave span, so broad sounds can be made wider.
    // While a built-in song preset is selected the workspace bubbles are hidden.
    auto paintBubbleHandles = [&] (const Bubble& b)
    {
        const auto r = bubbleRect (b);
        const juce::Colour grip (0xffeea63a);
        const float s = 8.0f;
        auto handle = [&] (float cx, float cy)
        {
            const juce::Rectangle<float> h (cx - s * 0.5f, cy - s * 0.5f, s, s);
            g.setColour (juce::Colour (0xff1a1a1a));
            g.fillRoundedRectangle (h, 2.0f);
            g.setColour (grip);
            g.drawRoundedRectangle (h, 2.0f, 1.4f);
        };
        handle (r.getX(), r.getCentreY());
        handle (r.getRight(), r.getCentreY());
        handle (r.getCentreX(), r.getY());
        handle (r.getCentreX(), r.getBottom());
    };

    if (bubblesAllowedForPreset())
    {
        for (auto& b : bubbles)
        {
            if (! bubbleMatchesFilter (b) || ! bubbleVisibleInZoom (b)) continue;
            float db = b.db + float (displayGain.getValue());
            if (db < topDb() - rangeDb() || db > topDb()) continue;

            const auto r = bubbleRect (b);
            const auto base = b.colour != 0 ? juce::Colour (b.colour)
                                            : instrumentColourFor (b.name);
            const auto textColour = base.contrasting (0.92f);

            // More transparent than before so the curve stays readable behind the
            // labels; the border keeps the bubble identifiable.
            // Short guide line sitting exactly on the top edge of the bubble and
            // spanning only its frequency range plus a small margin, so it reads
            // as the bubble's own marker instead of a full-width ruler.
            g.setColour (base.withAlpha (0.45f));
            g.drawLine (r.getX() - 8.0f, r.getY(), r.getRight() + 8.0f, r.getY(), 1.3f);
            g.setColour (base.withAlpha (0.52f));
            g.fillRoundedRectangle (r, 8.0f);
            g.setColour (base.withAlpha (0.78f));
            g.drawRoundedRectangle (r, 8.0f, 1.0f);

            // v0.84 widgets: en el grafico chico las burbujas se dibujan sin rotulos
            if (graph.getWidth() >= 340.0f && graph.getHeight() >= 200.0f)
            {
            g.setColour (textColour.withAlpha (0.92f));
            g.setFont (10.0f);
            g.drawText (b.name, r.reduced (5.0f, 1.0f).removeFromTop (17.0f),
                        juce::Justification::centred, true);

            const auto detail = juce::String (int (std::round (b.hz))) + " Hz  |  "
                              + juce::String (b.widthOct, 2) + " oct";
            g.setFont (9.0f);
            g.drawText (detail, r.reduced (5.0f, 1.0f).removeFromBottom (15.0f),
                        juce::Justification::centred, true);
            }
        }
    }

    const int gripsFor = resizingBubble >= 0 ? resizingBubble : hoverBubble;
    if (gripsFor >= 0 && juce::isPositiveAndBelow (gripsFor, int (bubbles.size()))
        && bubblesAllowedForPreset())
    {
        const auto& b = bubbles[(size_t) gripsFor];
        if (bubbleMatchesFilter (b) && bubbleVisibleInZoom (b))
        {
            const float db = b.db + float (displayGain.getValue());
            if (db >= topDb() - rangeDb() && db <= topDb())
                paintBubbleHandles (b);
        }
    }

    // Hand-drawn annotations sit above the bubbles; the inspect tooltip still
    // wins, so a hovered band keeps its readout readable.
    paintStrokes (g);
    drawMonitorFilterResponses (g); // v0.81: curvas HP/LP arrastrables

    // Inspect tooltip
    // v0.22 Osciloscopio (opcional): ultimos samples mono de mezcla y
    // referencia encima del grafico. Off por defecto: sin cambio visual
    // hasta que se activa desde el menu del engranaje.
    if (scopeEnabled && scopeViewN > 1)
    {
        const int x0 = graph.getX();
        const int x1 = graph.getRight();
        const int cy = graph.getCentreY();
        const float amp = graph.getHeight() * 0.45f;

        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRect (graph);

        g.saveState();
        g.reduceClipRegion (graph.toNearestInt());

        g.setColour (juce::Colours::white.withAlpha (0.20f));
        g.drawHorizontalLine (cy, x0, x1);

        auto trace = [&] (const std::array<float, 1024>& data, juce::Colour col, float alpha)
        {
            juce::Path p;
            for (int i = 0; i < scopeViewN; ++i)
            {
                const float v = juce::jlimit (-1.0f, 1.0f, data[size_t (i)]);
                const float x = float (x0) + float (x1 - x0) * float (i) / float (scopeViewN - 1);
                const float y = float (cy) - v * amp;
                if (i == 0) p.startNewSubPath (x, y);
                else         p.lineTo (x, y);
            }
            g.setColour (col.withAlpha (alpha));
            g.strokePath (p, juce::PathStrokeType (1.2f));
        };
        if (scopeHasRef)
            trace (scopeRefView, juce::Colours::orange, 0.75f);
        trace (scopeMixView, juce::Colours::white, 0.9f);
        g.restoreState();

        g.setColour (juce::Colour (0xff8598a6));
        g.setFont (10.0f);
        g.drawText ("scope: mix (blanco) / ref (naranja)", x0 + 6, graph.getBottom() - 15,
                    260, 12, juce::Justification::centredLeft);
    }

    if (inspecting && graph.contains (inspectPoint))
    {
        float hz = hzForX (inspectPoint.x);
        int selected = -1;
        float low = 0, high = 0;

        for (int i = 0; i < count; ++i)
        {
            getBandEdges (i, count, firstBand, divisions, low, high);
            if (hz >= low && hz <= high) { selected = i; break; }
        }

        if (selected >= 0)
        {
            float center = std::sqrt (low * high);
            float tiltOffset = tiltDbPerOct * std::log2 (center / 1000.0f);
            float db = (md == 3 ? bandPeak[selected] : bandSmoothed[selected]) + tiltOffset;

            double midi = 69.0 + 12.0 * std::log2 (hz / 440.0);
            int rounded = int (std::round (midi));
            int cents = int (std::round ((midi - rounded) * 100));
            const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
            int pc = ((rounded % 12) + 12) % 12;
            juce::String note = juce::String (names[pc]) + juce::String (int (std::floor (rounded / 12.0)) - 1) + " " + (cents >= 0 ? "+" : "") + juce::String (cents) + " cents";

            float refDb = -120.0f;
            bool hasRef = referenceGraphEnabled && processor.hasLoadedReference();
            if (hasRef)
                refDb = (md == 3 ? referenceBandPower[selected] : referenceBandSmoothed[selected]) + tiltDbPerOct * std::log2 (hz / 1000.0f);

            const bool rangeAvail = hasRef && referenceAverageEnabled && processor.referenceCount() >= 2
                && selected < int (refBandMinDb.size())
                && int (refBandMinDb.size()) == count;
            const bool widthAvail = widthCurveEnabled && shouldUseRta() && selected < 512
                && widthMapCount == count && widthMixValid[size_t (selected)]; // P1 ancho
            const float bandaOff = 84.0f + (hasRef ? 18.0f : 0.0f)
                                 + (rangeAvail ? 21.0f : 0.0f) + (widthAvail ? 21.0f : 0.0f); // P1: sin lineas nuevas, geometria identica a la previa
            const float boxH = bandaOff + 26.0f; // P1: lineas delta/rango/ancho
            float bx = juce::jlimit (graph.getX(), graph.getRight() - 160.0f, inspectPoint.x + 12.0f);
            float by = juce::jlimit (graph.getY(), graph.getBottom() - boxH, inspectPoint.y + 12.0f);

            g.setColour (juce::Colour (0xe61a1a1a));
            g.fillRoundedRectangle (bx, by, 160, boxH, 7);
            g.setColour (juce::Colour (0xff4d4d4d));
            g.drawRoundedRectangle (bx, by, 160, boxH, 7, 1);
            g.setColour (juce::Colours::white);
            g.setFont (13.0f);
            g.drawText (juce::String (hz, 1) + " Hz", int (bx + 8), int (by + 6), 144, 18, juce::Justification::centredLeft);
            g.setFont (11.0f);
            g.drawText (note, int (bx + 8), int (by + 26), 144, 17, juce::Justification::centredLeft);

            if (mixGraphEnabled)
                g.drawText ("Mezcla: " + juce::String (db, 1) + " dB", int (bx + 8), int (by + 45), 144, 17, juce::Justification::centredLeft);

            if (hasRef)
            {
                g.setColour (overlayCol);
                g.drawText ("Referencia: " + juce::String (refDb, 1) + " dB", int (bx + 8), int (by + 63), 144, 17, juce::Justification::centredLeft);

                // P1: delta numerico mezcla-vs-ref y rango del grupo en esta banda.
                const float deltaDb = db - refDb;
                g.setColour (deltaDb > 0.25f ? juce::Colour (0xffff8a5c)
                             : deltaDb < -0.25f ? juce::Colour (0xff6cc0e0)
                                                : juce::Colour (0xffe8e8e8));
                g.drawText (scUtf8 ("Δ vs ref: ") + juce::String (deltaDb >= 0 ? "+" : "") + juce::String (deltaDb, 1) + " dB", int (bx + 8), int (by + 84), 144, 17, juce::Justification::centredLeft);

                if (rangeAvail)
                {
                    g.setColour (Colors::textDim);
                    g.drawText ("Rango refs: " + juce::String (refBandMinDb[size_t (selected)] + tiltOffset, 1)
                                + " a " + juce::String (refBandMaxDb[size_t (selected)] + tiltOffset, 1) + " dB",
                                int (bx + 8), int (by + 105), 144, 17, juce::Justification::centredLeft);
                }
            }

            if (widthAvail)
            {
                const float widthOff = hasRef ? (rangeAvail ? 126.0f : 105.0f) : 66.0f;
                g.setColour (juce::Colour (0xffc792ff));
                juce::String widthText = "Ancho mezcla: " + juce::String (widthMixBand[size_t (selected)], 2);
                if (hasRef)
                    widthText += (widthRefValid[size_t (selected)] && widthMapCount == count)
                        ? juce::String (" - ref ") + juce::String (widthRefBand[size_t (selected)], 2)
                        : juce::String (" - ref --");
                g.drawText (widthText, int (bx + 8), int (by + widthOff), 144, 17, juce::Justification::centredLeft);
            }

            g.setColour (Colors::textDim);
            g.drawText ("Banda " + juce::String (int (low)) + "-" + juce::String (int (high)) + " Hz", int (bx + 8), int (by + bandaOff), 144, 17, juce::Justification::centredLeft);
        }
    }
}

juce::uint64 SpectrumEditor::computeStaticLayerSig()
{
    juce::uint64 sig = 14695981039346656037ull;   // FNV-1a offset basis
    sig = (sig ^ 1ull) * 1099511628211ull;             // v0.42
    sig = (sig ^ (juce::uint64) (int) vizTab) * 1099511628211ull;          // v0.42
    auto mix = [&sig] (juce::uint64 v)
    {
        for (int i = 0; i < 8; ++i)
            sig = (sig ^ ((v >> (i * 8)) & 0xffull)) * 1099511628211ull;
    };
    auto mixInt = [&mix] (int v) { mix (juce::uint64 (juce::uint32 (v))); };
    auto mixFloat = [&mixInt] (float v) { mixInt (int (v * 1000.0f)); };
    auto mixRectF = [&mixFloat] (juce::Rectangle<float> r)
    {
        mixFloat (r.getX()); mixFloat (r.getY());
        mixFloat (r.getWidth()); mixFloat (r.getHeight());
    };
    auto mixBounds = [&mixInt] (const juce::Component& c)
    {
        const auto r = c.getBounds();
        mixInt (r.getX()); mixInt (r.getY());
        mixInt (r.getWidth()); mixInt (r.getHeight());
    };

    mixInt (getWidth());
    mixInt (getHeight());
    mixInt (graphView ? 1 : 0);
    mixInt (modVisible[3] ? 1 : 0); // v0.75: el mobiliario del grafico entra/sale de la capa estatica
    mixRectF (graph);
    mixInt (deltaStripActive() ? 1 : 0);
    mixRectF (deltaLane);
    mixFloat (topDb());
    mixFloat (rangeDb());
    mixFloat (lowHz());
    mixFloat (highHz());
    // v0.43: the static layer draws ticks/grid through xForHz, which
    // follows graphZoom. Without the zoom in the signature the layer
    // was reused after zooming and the labels stayed at the old
    // positions while the traces moved (distorted view after zoom).
    mixFloat (float (graphZoomLo));
    mixFloat (float (graphZoomHi));
    mixInt (shouldUseRta() ? 1 : 0);
    mixInt (range.getSelectedId());
    mixInt (zoom.getSelectedId());
    mixInt (axis.getSelectedId());
    for (const auto* c : { &mode, &bands, &rate, &hold, &top, &range, &tilt,
                            &channel, &axis, &anchor, &zoom, &detail, &presetAdapt })
    {
        mixInt (c->getSelectedId());
        mixBounds (*c);
    }
    mixBounds (displayGain);
    return sig;
}

//==============================================================================
// Settings-panel <-> quick-controls bridge
void SpectrumEditor::setChoiceParam (const char* id, int index)
{
    if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (processor.getApvts().getParameter (id)))
    {
        index = juce::jlimit (0, p->choices.size() - 1, index);
        if (p->getIndex() != index)
            p->setValueNotifyingHost (p->convertTo0to1 (float (index)));
    }
}

void SpectrumEditor::setFloatParam (const char* id, float value)
{
    if (auto* p = dynamic_cast<juce::AudioParameterFloat*> (processor.getApvts().getParameter (id)))
    {
        value = juce::jlimit (p->range.start, p->range.end, value);
        if (std::abs (p->get() - value) > 1.0e-4f)
            p->setValueNotifyingHost (p->convertTo0to1 (value));
    }
}

void SpectrumEditor::syncEditorFromParams()
{
    if (! settingsVisible) return;

    auto& apvts = processor.getApvts();
    auto readChoice = [&apvts] (const char* id) -> int
    {
        if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (apvts.getParameter (id)))
            return p->getIndex();
        return -2;
    };

    const int filt = readChoice (ParamIDs::rtaFiltersPerOct);
    if (filt != lastFiltersParam)
    {
        lastFiltersParam = filt;
        static const int map[] = { 5, 3, 6 };   // 1/3, 1/6, 1/12
        if (filt >= 0 && filt < 3 && detail.getSelectedId() != map[filt])
            detail.setSelectedId (map[filt], juce::dontSendNotification);
    }

    const int chan = readChoice (ParamIDs::rtaChannelMode);
    if (chan != lastChannelParam)
    {
        lastChannelParam = chan;
        static const int map[] = { 1, 2, 3 };   // L+R, L, R
        if (chan >= 0 && chan < 3)
        {
            // v0.84: Stereo (4) y Sides (6) de la tira CANAL no existen en
            // este parametro (solo L+R/L/R): si estan activos, el parametro
            // no manda. Antes quedaba el valor viejo y al abrir Ajustes el
            // sync volteaba combo+monitor a Mono ("a veces mono al engranaje").
            const int comboId = channel.getSelectedId();
            if (comboId != 4 && comboId != 6)
            {
                if (comboId != map[chan])
                    channel.setSelectedId (map[chan], juce::dontSendNotification);
                // The legacy FFT path reads analysisChannel; keep it aligned with
                // the panel even though the combo change was silent.
                processor.analysisChannel.store (chan);
                processor.setMonitorMode (chan == 0 ? 1 : chan == 1 ? (soloInPlace ? 4 : 6) : (soloInPlace ? 5 : 7)); // L/R mandan en el audio; S = in-place
            }
        }
    }

    const int tlt = readChoice (ParamIDs::rtaTilt);
    if (tlt != lastTiltParam)
    {
        lastTiltParam = tlt;
        if (tlt >= 0 && tilt.getSelectedId() != tlt + 1)
            tilt.setSelectedId (tlt + 1, juce::dontSendNotification);
    }

    const int hld = readChoice (ParamIDs::rtaHold);
    if (hld != lastHoldParam)
    {
        lastHoldParam = hld;
        if (hld >= 0 && hold.getSelectedId() != hld + 1)
        {
            hold.setSelectedId (hld + 1, juce::dontSendNotification);
            bandHeld.fill (-120);
            bandHeldUntil.fill (0);
        }
    }

    auto readFloat = [&apvts] (const char* id) -> float
    {
        if (auto* p = dynamic_cast<juce::AudioParameterFloat*> (apvts.getParameter (id)))
            return p->get();
        return 0.0f;
    };

    const float magHigh = readFloat (ParamIDs::analyzerMagHigh);
    const float magLow  = readFloat (ParamIDs::analyzerMagLow);

    static const float tops[]   = { 10.0f, 5.0f, 0.0f, -5.0f };
    static const float ranges[] = { 40.0f, 60.0f, 80.0f, 100.0f, 50.0f, 90.0f, 130.0f };

    int bestTop = 0;
    float bestErr = 1.0e9f;
    for (int i = 0; i < 4; ++i)
    {
        const float e = std::abs (tops[i] - magHigh);
        if (e < bestErr) { bestErr = e; bestTop = i; }
    }
    if (top.getSelectedId() != bestTop + 1)
        top.setSelectedId (bestTop + 1, juce::dontSendNotification);

    const float wantRange = magHigh - magLow;
    int bestRange = 0;
    bestErr = 1.0e9f;
    for (int i = 0; i < 7; ++i)
    {
        const float e = std::abs (ranges[i] - wantRange);
        if (e < bestErr) { bestErr = e; bestRange = i; }
    }
    if (range.getSelectedId() != bestRange + 1)
        range.setSelectedId (bestRange + 1, juce::dontSendNotification);
}

//==============================================================================
// Band audition and bubble visibility helpers
bool SpectrumEditor::bandAuditionActive() const
{
    return processor.bandAuditionMode() != 0;
}

bool SpectrumEditor::bandAuditionIncludes (float hz) const
{
    if (! bandAuditionActive())
        return true;

    const float lo = processor.bandAuditionLow();
    const float hi = processor.bandAuditionHigh();
    return hz >= juce::jmin (lo, hi) && hz <= juce::jmax (lo, hi);
}

juce::String SpectrumEditor::newBubbleElement() const
{
    if (bubbleViewElement.isNotEmpty())
        return bubbleViewElement;

    // "Todos" is a visibility filter, not an instrument. Creating a bubble
    // while every element is shown keeps the historical default ("Sub") so the
    // new label never ends up called "Todos".
    if (element.getSelectedId() == kAllInstrumentsId)
        return "Sub";

    return element.getText();
}

bool SpectrumEditor::bubbleMatchesFilter (const Bubble& b) const
{
    if (b.genre != genre.getText())
        return false;

    if (bubbleViewElement.isEmpty())
        return true;

    if (b.element.isNotEmpty() && canonicalElementName (b.element).equalsIgnoreCase (bubbleViewElement))
        return true;

    return canonicalElementName (bubbleElementName (b.name)).equalsIgnoreCase (bubbleViewElement);
}

bool SpectrumEditor::bubbleVisibleInZoom (const Bubble& b) const
{
    const float hzLo = b.hz * std::pow (2.0f, -0.5f * b.widthOct);
    const float hzHi = b.hz * std::pow (2.0f,  0.5f * b.widthOct);
    return hzHi >= hzForX (graph.getX()) && hzLo <= hzForX (graph.getRight());
}

bool SpectrumEditor::markMatchesFilter (const PresetMark& m) const
{
    return bubbleViewElement.isEmpty()
        || canonicalElementName (markElementName (m)).equalsIgnoreCase (bubbleViewElement);
}

juce::StringArray SpectrumEditor::buildBubbleFilterMenu (juce::PopupMenu& submenu) const
{
    juce::StringArray elements;
    std::vector<int> counts;

    auto addElement = [&] (juce::String name)
    {
        name = canonicalElementName (name);
        if (name.isEmpty())
            return;

        const int existing = elements.indexOf (name, true);
        if (existing >= 0)
        {
            ++counts[size_t (existing)];
            return;
        }

        elements.add (name);
        counts.push_back (1);
    };

    int total = 0;
    for (const auto& b : bubbles)
        if (b.genre == genre.getText())
        {
            addElement (b.element.isNotEmpty() ? b.element : bubbleElementName (b.name));
            ++total;
        }

    int selectedPreset = songs.getSelectedId();
    if (selectedPreset >= 10000)
    {
        const int customIndex = selectedPreset - 10000;
        selectedPreset = juce::isPositiveAndBelow (customIndex, customPresets.size())
            ? int (customPresets.get (customIndex)
                       .getChildWithName ("PresetContent")
                       .getProperty ("baseSong", 1))
            : 1;
    }

    const int songIndex = selectedPreset - 2;
    if (juce::isPositiveAndBelow (songIndex, int (songPresets.size())))
        for (const auto& m : songPresets[size_t (songIndex)].marks)
        {
            addElement (markElementName (m));
            ++total;
        }

    submenu.addItem (30000, scUtf8 ("Todas las burbujas") + " (" + juce::String (total) + ")",
                     total > 0 || bubbleViewElement.isNotEmpty(), bubbleViewElement.isEmpty());
    if (! elements.isEmpty())
        submenu.addSeparator();

    for (int i = 0; i < elements.size(); ++i)
        submenu.addItem (30001 + i,
                         scUtf8 ("Solo ") + elements[i] + " (" + juce::String (counts[size_t (i)]) + ")",
                         true,
                         bubbleViewElement.equalsIgnoreCase (elements[i]));

    return elements;
}

void SpectrumEditor::setBubbleViewElement (const juce::String& name)
{
    bubbleViewElement = canonicalElementName (name);
    if (bubbleViewElement.isEmpty())
    {
        // Keep the instrument selector on "Todos" when the graph shows the
        // whole preset, so the next bubble is not silently tied to the last
        // isolated element.
        if (element.getSelectedId() != kAllInstrumentsId)
        {
            element.setSelectedId (kAllInstrumentsId, juce::dontSendNotification);
            processor.setUiSetting ("element", kAllInstrumentsId);
        }

        status.setText (scUtf8 ("Mostrando todas las burbujas del preset"),
                        juce::dontSendNotification);
    }
    else
    {
        status.setText (scUtf8 ("Mostrando solo burbujas de ") + bubbleViewElement
                            + scUtf8 ("; elige \"Todas\" en Burbujas visibles para ver el preset completo"),
                        juce::dontSendNotification);

        // Keep the instrument selector in step when the element exists there,
        // so a new bubble created from the graph belongs to the visible group.
        for (int i = 0; i < element.getNumItems(); ++i)
            if (element.getItemText (i).equalsIgnoreCase (bubbleViewElement))
            {
                element.setSelectedItemIndex (i, juce::dontSendNotification);
                processor.setUiSetting ("element", element.getSelectedId());
                break;
            }
    }

    repaint();
}

//==============================================================================
// Freehand annotations (brush)
void SpectrumEditor::setBrushEnabled (bool shouldDraw)
{
    brushEnabled = shouldDraw;
    brushButton.setToggleState (brushEnabled, juce::dontSendNotification);

    if (brushEnabled)
        status.setText (scUtf8 ("Pincel activo: arrastra sobre el grafico para marcar; "
                                "Shift dibuja lineas rectas. Clic derecho en el pincel para color, "
                                "deshacer o borrar"),
                        juce::dontSendNotification);
    else
        status.setText (scUtf8 ("Pincel desactivado"), juce::dontSendNotification);

    repaint();
}

void SpectrumEditor::showBrushMenu (const juce::Point<int>& screenPos)
{
    juce::PopupMenu menu;
    menu.addSectionHeader (scUtf8 ("Pincel de anotaciones"));
    menu.addItem (1, scUtf8 ("Trazo libre a mano alzada"), true, brushTool == BrushTool::freehand);
    menu.addItem (2, scUtf8 ("Lineas rectas (o Shift al dibujar)"), true, brushTool == BrushTool::line);
    menu.addSeparator();

    struct ColourEntry { const char* name; juce::uint32 argb; };
    static const ColourEntry palette[] = {
        { "Ambar",   0xffeea63a },
        { "Blanco",  0xfff0f6fa },
        { "Cian",    0xff6cc0e0 },
        { "Verde",   0xff63d29a },
        { "Magenta", 0xffe88fc4 },
        { "Rojo",    0xffe06c6c }
    };

    juce::PopupMenu colours;
    for (int i = 0; i < 6; ++i)
        colours.addItem (10 + i, scUtf8 (palette[i].name), true, brushColour == palette[i].argb);
    menu.addSubMenu (scUtf8 ("Color del trazo"), colours);

    menu.addSeparator();
    menu.addItem (3, scUtf8 ("Deshacer ultimo trazo"), ! strokes.empty());
    menu.addItem (4, scUtf8 ("Borrar todos los trazos"), ! strokes.empty());
    menu.addSeparator();
    menu.addItem (5, brushEnabled ? scUtf8 ("Desactivar pincel") : scUtf8 ("Activar pincel"));

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options()
                             .withTargetScreenArea (juce::Rectangle<int> (screenPos.x, screenPos.y, 2, 2)),
                        [safe] (int choice)
    {
        if (safe == nullptr || choice == 0)
            return;

        if (choice >= 10 && choice < 16)
        {
            safe->brushColour = palette[choice - 10].argb;
            safe->status.setText (scUtf8 ("Color del pincel actualizado"), juce::dontSendNotification);
            safe->repaint();
            return;
        }

        if (choice == 1 || choice == 2)
        {
            safe->brushTool = choice == 1 ? BrushTool::freehand : BrushTool::line;
            if (! safe->brushEnabled)
                safe->setBrushEnabled (true);
            safe->status.setText (choice == 1 ? scUtf8 ("Pincel: trazo libre")
                                              : scUtf8 ("Pincel: lineas rectas"),
                                  juce::dontSendNotification);
        }
        else if (choice == 3)
            safe->undoLastStroke();
        else if (choice == 4)
            safe->clearStrokes();
        else if (choice == 5)
            safe->setBrushEnabled (! safe->brushEnabled);

        safe->repaint();
    });
}

juce::Point<float> SpectrumEditor::strokePointFor (juce::Point<float> pixel) const
{
    const float hz = hzForX (juce::jlimit (graph.getX(), graph.getRight(), pixel.x));
    const float t = juce::jlimit (0.0f, 1.0f,
                                  (graph.getBottom() - pixel.y) / juce::jmax (1.0f, graph.getHeight()));
    const float db = topDb() - rangeDb() + t * rangeDb() - float (displayGain.getValue());
    return { hz, db };
}

void SpectrumEditor::beginStroke (juce::Point<float> pos, bool forceLine)
{
    if (! canEditSavedPreset())
    {
        status.setText (scUtf8 ("Activa Edit para modificar un preset guardado"),
                        juce::dontSendNotification);
        return;
    }

    checkpointBubbles();

    Stroke s;
    s.colour = brushColour;
    s.width = brushWidth;
    s.points.push_back (strokePointFor (pos));
    strokeDraft = std::move (s);
    drawingStroke = true;
    strokeIsLine = forceLine || brushTool == BrushTool::line;
    lastStrokePixel = pos;
    repaint();
}

void SpectrumEditor::extendStroke (juce::Point<float> pos)
{
    if (! drawingStroke || strokeDraft.points.empty())
        return;

    const auto p = strokePointFor (pos);
    if (strokeIsLine)
    {
        if (strokeDraft.points.size() == 1)
            strokeDraft.points.push_back (p);
        else
            strokeDraft.points.back() = p;
    }
    else
    {
        // Skip sub-pixel jitter so a long freehand stroke stays compact in the
        // preset while the curve still follows the pointer.
        if (pos.getDistanceFrom (lastStrokePixel) < 2.0f)
            return;
        strokeDraft.points.push_back (p);
        lastStrokePixel = pos;
    }

    repaint();
}

void SpectrumEditor::endStroke()
{
    if (! drawingStroke)
        return;

    drawingStroke = false;
    if (! strokeDraft.points.empty())
    {
        strokes.push_back (strokeDraft);
        saveStrokes();
        status.setText ((strokeIsLine ? scUtf8 ("Linea anadida") : scUtf8 ("Trazo anadido"))
                            + " (" + juce::String (int (strokes.size()))
                            + scUtf8 (strokes.size() == 1 ? " marca)" : " marcas)"),
                        juce::dontSendNotification);
    }

    strokeDraft = {};
    strokeIsLine = false;
    repaint();
}

void SpectrumEditor::paintStrokes (juce::Graphics& g) const
{
    const float visLo = hzForX (graph.getX());
    const float visHi = hzForX (graph.getRight());
    const float gain = float (displayGain.getValue());

    auto xOf = [this] (float hz) { return xForHz (hz); };
    auto yOf = [this, gain] (float db) { return yForDb (db + gain); };

    // The frequency axis is logarithmic: clip each segment in log space so an
    // annotation drawn before zooming/panning is cut at the plot edge instead
    // of collapsing onto the border.
    auto edgePoint = [] (juce::Point<float> a, juce::Point<float> b, float edgeHz)
    {
        const float t = (std::log (edgeHz) - std::log (a.x)) / (std::log (b.x) - std::log (a.x));
        return juce::Point<float> (edgeHz, a.y + (b.y - a.y) * t);
    };

    auto sideOf = [visLo, visHi] (float hz)
    {
        return hz < visLo ? -1 : (hz > visHi ? 1 : 0);
    };

    g.saveState();
    g.reduceClipRegion (graph.toNearestInt());

    auto drawOne = [&] (const Stroke& s)
    {
        if (s.points.empty())
            return;

        g.setColour (juce::Colour (s.colour));

        if (s.points.size() == 1)
        {
            const auto& p = s.points.front();
            if (p.x >= visLo && p.x <= visHi)
                g.fillEllipse (xOf (p.x) - s.width, yOf (p.y) - s.width,
                               s.width * 2.0f, s.width * 2.0f);
            return;
        }

        juce::Path path;
        bool open = false;

        auto add = [&] (juce::Point<float> p)
        {
            if (! open) { path.startNewSubPath (xOf (p.x), yOf (p.y)); open = true; }
            else         path.lineTo (xOf (p.x), yOf (p.y));
        };

        for (size_t i = 1; i < s.points.size(); ++i)
        {
            const auto a = s.points[i - 1];
            const auto b = s.points[i];
            const int sa = sideOf (a.x), sb = sideOf (b.x);

            if (sa == 0 && sb == 0)
            {
                add (a);
                add (b);
            }
            else if (sa == 0 && sb != 0)
            {
                add (a);
                add (edgePoint (a, b, sb < 0 ? visLo : visHi));
                open = false;
            }
            else if (sa != 0 && sb == 0)
            {
                add (edgePoint (a, b, sa < 0 ? visLo : visHi));
                add (b);
            }
            else if (sa != sb)
            {
                add (edgePoint (a, b, sa < 0 ? visLo : visHi));
                add (edgePoint (a, b, sb < 0 ? visLo : visHi));
                open = false;
            }
            else
            {
                open = false; // Both ends outside on the same side.
            }
        }

        g.strokePath (path, juce::PathStrokeType (s.width,
                                                  juce::PathStrokeType::curved,
                                                  juce::PathStrokeType::rounded));
    };

    for (const auto& s : strokes)
        drawOne (s);

    if (drawingStroke)
        drawOne (strokeDraft);

    g.restoreState();
}

void SpectrumEditor::saveStrokes()
{
    // Only the Stroke children are rewritten: bubbles and any future nodes in
    // the same Preset tree must survive untouched.
    for (int i = processor.preset.getNumChildren(); --i >= 0;)
        if (processor.preset.getChild (i).hasType ("Stroke"))
            processor.preset.removeChild (i, nullptr);

    for (const auto& s : strokes)
    {
        juce::ValueTree n ("Stroke");
        n.setProperty ("colour", int (s.colour), nullptr);
        n.setProperty ("width", s.width, nullptr);

        juce::String encoded;
        for (const auto& p : s.points)
        {
            if (encoded.isNotEmpty())
                encoded << ";";
            encoded << juce::String (p.x, 2) << " " << juce::String (p.y, 3);
        }

        n.setProperty ("points", encoded, nullptr);
        processor.preset.addChild (n, -1, nullptr);
    }
}

void SpectrumEditor::loadStrokes()
{
    strokes.clear();

    for (auto n : processor.preset)
    {
        if (! n.hasType ("Stroke"))
            continue;

        Stroke s;
        s.colour = juce::uint32 (int (n.getProperty ("colour", int (0xffeea63a))));
        s.width = juce::jlimit (0.8f, 12.0f, float (n.getProperty ("width", 2.5)));

        for (const auto& token : juce::StringArray::fromTokens (n["points"].toString(), ";", ""))
        {
            const auto coords = juce::StringArray::fromTokens (token.trim(), " ", "");
            if (coords.size() < 2)
                continue;

            const float hz = coords[0].getFloatValue();
            const float db = coords[1].getFloatValue();
            if (hz > 0.0f)
                s.points.push_back ({ hz, db });
        }

        if (! s.points.empty())
            strokes.push_back (std::move (s));
    }
}

void SpectrumEditor::clearStrokes()
{
    if (strokes.empty())
        return;

    if (! canEditSavedPreset())
    {
        status.setText (scUtf8 ("Activa Edit para modificar un preset guardado"),
                        juce::dontSendNotification);
        return;
    }

    checkpointBubbles();
    strokes.clear();
    saveStrokes();
    status.setText (scUtf8 ("Trazos borrados"), juce::dontSendNotification);
    repaint();
}

void SpectrumEditor::undoLastStroke()
{
    if (strokes.empty())
        return;

    if (! canEditSavedPreset())
    {
        status.setText (scUtf8 ("Activa Edit para modificar un preset guardado"),
                        juce::dontSendNotification);
        return;
    }

    checkpointBubbles();
    strokes.pop_back();
    saveStrokes();
    status.setText (scUtf8 ("Ultimo trazo deshecho"), juce::dontSendNotification);
    repaint();
}

//==============================================================================
// Bubble hit testing
juce::Rectangle<float> SpectrumEditor::bubbleRect (const Bubble& b) const
{
    const float db = b.db + float (displayGain.getValue());
    const float hzLo = b.hz * std::pow (2.0f, -0.5f * b.widthOct);
    const float hzHi = b.hz * std::pow (2.0f,  0.5f * b.widthOct);

    // Keep a legible minimum, but small enough that narrowing a bubble below
    // the default 0.5 octave is actually visible on screen.
    float w = xForHz (hzHi) - xForHz (hzLo);
    w = juce::jlimit (40.0f, juce::jmax (40.0f, graph.getWidth()), w);

    const float cx = juce::jlimit (graph.getX() + w * 0.5f,
                                   juce::jmax (graph.getX() + w * 0.5f,
                                               graph.getRight() - w * 0.5f),
                                   xForHz (b.hz));
    const float y = yForDb (db);

    // heightDb == 0 keeps the historical 34 px label; once the user drags a
    // top/bottom edge the span is stored in dB so it scales with the axis.
    float h = 34.0f;
    if (b.heightDb > 0.0f)
    {
        const float top = yForDb (db + b.heightDb * 0.5f);
        const float bottom = yForDb (db - b.heightDb * 0.5f);
        h = juce::jlimit (22.0f, juce::jmax (22.0f, graph.getHeight()),
                          std::abs (bottom - top));
    }

    return { cx - w * 0.5f, y - h * 0.5f, w, h };
}

int SpectrumEditor::bubbleAt (juce::Point<float> p) const
{
    if (! bubblesAllowedForPreset())
        return -1;

    for (int i = int (bubbles.size()) - 1; i >= 0; --i)
    {
        const auto& b = bubbles[(size_t) i];
        if (! bubbleMatchesFilter (b) || ! bubbleVisibleInZoom (b)) continue;

        const float db = b.db + float (displayGain.getValue());
        if (db < topDb() - rangeDb() || db > topDb()) continue;

        if (bubbleRect (b).contains (p))
            return i;
    }
    return -1;
}

int SpectrumEditor::bubbleEdgeAt (juce::Point<float> p, int& edge) const
{
    edge = 0;
    if (! bubblesAllowedForPreset() || brushEnabled)
        return -1;

    for (int i = int (bubbles.size()) - 1; i >= 0; --i)
    {
        const auto& b = bubbles[(size_t) i];
        if (! bubbleMatchesFilter (b) || ! bubbleVisibleInZoom (b)) continue;

        const float db = b.db + float (displayGain.getValue());
        if (db < topDb() - rangeDb() || db > topDb()) continue;

        const auto r = bubbleRect (b);
        const float band = 7.0f;
        if (! r.expanded (3.0f).contains (p))
            continue;

        const bool inMiddleX = p.x > r.getX() + band && p.x < r.getRight() - band;
        const bool inMiddleY = p.y > r.getY() + band && p.y < r.getBottom() - band;

        if (inMiddleY && p.x <= r.getX() + band)      { edge = 1; return i; }
        if (inMiddleY && p.x >= r.getRight() - band)  { edge = 2; return i; }
        if (inMiddleX && p.y <= r.getY() + band)      { edge = 3; return i; }
        if (inMiddleX && p.y >= r.getBottom() - band) { edge = 4; return i; }
    }
    return -1;
}

bool SpectrumEditor::bubblesAllowedForPreset() const
{
    // Built-in song presets have their own reference marks. Bubbles created in
    // the editor are the "Sin preset" workspace, so they disappear while a
    // built-in song is selected and come back when "Sin preset" is chosen.
    // Personal presets load their own bubble tree, so they stay visible.
    const int id = songs.getSelectedId();
    return id <= 1 || id >= 10000;
}

bool SpectrumEditor::canEditBubblesNow() const
{
    return canEditSavedPreset() && bubblesAllowedForPreset();
}

bool SpectrumEditor::isOnBarBody (juce::Point<float> p) const
{
    if (! graph.contains (p)) return false;

    int count = 0, first = 0;
    float divisions = 1.0f;
    getBandLayout (count, first, divisions);

    const float hz = hzForX (p.x);
    const float floorDb = topDb() - rangeDb();
    const float tiltDbPerOct = tiltSlope();
    const int md = mode.getSelectedId();

    for (int i = 0; i < count; ++i)
    {
        float low = 0.0f, high = 0.0f;
        getBandEdges (i, count, first, divisions, low, high);
        if (hz < low || hz > high) continue;

        const float center = std::sqrt (low * high);
        float v = shouldUseRta() ? bandSmoothed[i]
                                 : (md == 3 ? bandPeak[i] : bandSmoothed[i]);
        v += tiltDbPerOct * std::log2 (center / 1000.0f);

        if (! std::isfinite (v) || v <= floorDb - 0.05f)
            return false;

        return p.y >= yForDb (v) - 2.0f && p.y <= graph.getBottom();
    }
    return false;
}

//==============================================================================
// Timer Callback - Main analysis loop
// v0.21: maps a difference to a 0-100 match percentage (fullScale = the
// difference that scores 0; diffs are used as absolute values).
static int matchPctFromDiff (double diff, double fullScale)
{
    if (! std::isfinite (diff))
        return -1;
    const double pct = 100.0 * (1.0 - std::abs (diff) / fullScale);
    return int (std::lround (juce::jlimit (0.0, 100.0, pct)));
}

// v0.22 Osciloscopio: trae los ultimos samples mono del procesador
// para paint() cuando el osciloscopio esta habilitado.
void SpectrumEditor::copyScopeView()
{
    scopeViewN = 1024;
    processor.copyScopeWindow (scopeMixView.data(), scopeRefView.data(), scopeViewN);
    scopeHasRef = false;
    for (int i = 0; i < scopeViewN; ++i)
    {
        if (std::abs (scopeRefView[size_t (i)]) > 1.0e-4f)
        {
            scopeHasRef = true;
            break;
        }
    }
}

void SpectrumEditor::timerCallback()
{
    // v0.84 opt CPU: publicar la mascara de visibilidad para el hilo de
    // audio ANTES de los early-outs de abajo — con la ventana oculta o
    // minimizada el audio saltea todo calculo de pestanas no visibles.
    {
        int mask = 0;
        const bool windowShown = isVisible() && ! (getPeer() != nullptr && getPeer()->isMinimised());
        if (windowShown)
        {
            if (modVisible[0]) mask |= SpectrumProcessor::kVizMeter;
            if (modVisible[1]) mask |= SpectrumProcessor::kVizPhase;
            if (modVisible[2]) mask |= SpectrumProcessor::kVizVu;
            if (modVisible[3]) mask |= SpectrumProcessor::kVizSpectrum;
            if (modVisible[4]) mask |= SpectrumProcessor::kVizSpectrogram;
            if (modVisible[5]) mask |= SpectrumProcessor::kVizStereo;
        }
        processor.setUiVizMask (mask);
        processor.setScopeCaptureOn (scopeEnabled && windowShown); // tier B: anillo del osciloscopio solo a la vista
        processor.setLatencyCaptureOn (windowShown); // tier B: captura de latencia armada con el editor visible
    }

    // Paused while the window is minimised: analysis, repaints and
    // bookkeeping below only matter while the editor can be seen. The
    // FNV/signature gates self-heal on the first tick after restore.
    if (getPeer() != nullptr && getPeer()->isMinimised())
        return;

    // Fase 1a stems: si cambia la referencia activa (slot o archivo), la
    // audicion de stems deja de valer (el largo ya no coincide) y se apaga;
    // el popup, si esta abierto, recarga para la nueva clave.
    {
        const int ai = processor.activeReferenceIndex();
        const juce::String p = ai >= 0 ? processor.referencePath (ai) : juce::String();
        if (p != stemWatchPath)
        {
            stemWatchPath = p;
            if (processor.stemAuditionActive())
                processor.clearStemAudition();
            if (stemPopup != nullptr && stemPopup->isVisible())
                refreshStemPopup();
        }
    }

    pollStemAiJob(); // Fase 1b: progreso/fin del job IA (tambien con la ventana oculta)
    if (stemOffsetPending
        && juce::int64 (juce::Time::getMillisecondCounter()) - stemOffsetLastChangeMs >= 150)
        commitPendingStemOffset(); // Fase 1b+: debounce del ajuste fino de stems
        { const juce::String wantStemsTxt = processor.stemAuditionActive() ? juce::String ("Stems ON") : juce::String ("Stems"); if (topStemsButton.getButtonText() != wantStemsTxt) topStemsButton.setButtonText (wantStemsTxt); } // v0.84: etiqueta al dia aun con el popup cerrado

    // v0.20: el analisis de abajo solo importa mientras la ventana esta
    // en pantalla - FL oculta el editor al cerrar el wrapper (no lo
    // destruye), asi que sin este guard el timer seguia analizando un
    // grafico invisible (medido: cerrar la ventana no bajaba el %).
    // Se evalua peer+isVisible (no isShowing): los tests crean el editor
    // sin ventana (peer nulo) y su tick manual debe seguir corriendo.
    if (getPeer() != nullptr && ! isVisible())
        return;

    updateMenuHelpTip();

    // Denormal-free analysis (filterbank, FFT, envelopes) for this tick.
    const DspFtzScope ftzScope;
    initBinState (binState);
    const double diagnosticStartMs = juce::Time::getMillisecondCounterHiRes();
    bool displayDirty = false;
    signalMeter.updateValues ();

    syncEditorFromParams ();

    // v0.39: el menu del grafo refleja las ganancias del panel de referencia.
    if (graphMenuExpanded)
    {
        if (! menuGainA.isMouseButtonDown()
            && std::abs (menuGainA.getValue() - processor.mixGainDb()) > 1.0e-6)
            menuGainA.setValue (processor.mixGainDb(), juce::dontSendNotification);
        if (! menuGainB.isMouseButtonDown()
            && std::abs (menuGainB.getValue() - processor.referenceStreamGainDb()) > 1.0e-6)
            menuGainB.setValue (processor.referenceStreamGainDb(), juce::dontSendNotification);
        if (! menuGainTrack.isMouseButtonDown()
            && std::abs (menuGainTrack.getValue() - processor.referenceGainDb()) > 1.0e-6)
            menuGainTrack.setValue (processor.referenceGainDb(), juce::dontSendNotification);
    }

    // Preset folder scans run only when a preset menu opens (showPresetMenu
    // and buildPresetFolderMenu) and right after mutations — not on a timer.

    // v0.78: preset de entrega elegido -> target LUFS + techo true-peak.
    {
        const int preset = processor.uiChoice (ParamIDs::loudnessTargetPreset);
        if (preset != lastTargetPreset)
        {
            lastTargetPreset = preset;
            static const float presetLufs[] = { -14.0f, -23.0f, -24.0f, -14.0f, -16.0f };
            static const float presetCeil[] = { -1.0f, -1.0f, -2.0f, -1.0f, -2.0f };
            if (preset >= 1 && preset <= 4)
            {
                setFloatParam (ParamIDs::loudnessTargetLufs, presetLufs[preset]);
                setFloatParam (ParamIDs::loudnessTruePeakCeiling, presetCeil[preset]);
            }
        }
    }

    // v0.84: preset "Ref. B (en vivo)" (idx 5): el target LUFS y el techo
    // true-peak SIGUEN en vivo a la referencia B (loop/stream), adoptando
    // ambos valores; cuantizado a 0.1 dB para no escribir el parametro en
    // cada tick. Sin B valida no se toca nada (queda el ultimo objetivo).
    if (processor.uiChoice (ParamIDs::loudnessTargetPreset) == 5)
    {
        const float refLufs = processor.referenceIntegratedLufsLive();
        if (refLufs > -70.0f && refLufs < 10.0f
            && std::abs (refLufs - processor.uiFloat (ParamIDs::loudnessTargetLufs)) > 0.05f)
            setFloatParam (ParamIDs::loudnessTargetLufs, refLufs);

        float refTp = processor.referenceTruePeakLive();
        if (refTp <= -119.0f)
            refTp = processor.referencePeakDb (-1); // fallback: pico de muestra del archivo cargado
        if (refTp > -119.0f
            && std::abs (refTp - processor.uiFloat (ParamIDs::loudnessTruePeakCeiling)) > 0.05f)
            setFloatParam (ParamIDs::loudnessTruePeakCeiling, refTp);
    }

    // v0.80: sync de las sub-barras por modulo (etiquetas, historial, preset).
    syncSubBarLabels();
    {
        const int presetIdx = processor.uiChoice (ParamIDs::loudnessTargetPreset);
        if (meterPreset.getSelectedId() != presetIdx + 1)
            meterPreset.setSelectedId (presetIdx + 1, juce::dontSendNotification);
        if (presetIdx == 5) // v0.84: el item muestra el LUFS vivo de B
        {
            const float refLufs = processor.referenceIntegratedLufsLive();
            const juce::String t = (refLufs > -70.0f && refLufs < 10.0f)
                ? "Ref. B: " + juce::String (refLufs, 1) + " LUFS"
                : juce::String ("Ref. B (en vivo)");
            if (meterPreset.getItemText (6) != t)
                meterPreset.changeItemText (6, t);
        }
    }

    // v0.78: captura para el mapa tonal (percentiles p10/p50/p90).
    if (tonalEnabled)
        tonalCaptureAndPercentiles();

    // v0.79: refresco de la EQ sugerida y sync de botones M/S rapidos.
    if (eqSuggestEnabled)
        computeEqSuggest();

    // v0.82: progreso/fin de la importacion del banco (hilo secundario).
    if (bankImportActive)
    {
        if (bankImportRunning.load())
        {
            status.setText (scUtf8 ("Banco: analizando ") + juce::String (bankImportDone.load())
                                + "/" + juce::String (bankImportTotal) + "...",
                            juce::dontSendNotification);
        }
        else
        {
            if (bankThread.joinable())
                bankThread.join();
            bankImportActive = false;
            finishBankImport();
        }
    }
    if (midQuickButton.getToggleState() != (channel.getSelectedId() == 1))
        midQuickButton.setToggleState (channel.getSelectedId() == 1, juce::dontSendNotification);
    if (sideQuickButton.getToggleState() != soloInPlace)
        sideQuickButton.setToggleState (soloInPlace, juce::dontSendNotification);
    {
        const juce::String wantSideText = "S"; // v0.84: segmento Solo in-place de la fila CANAL
        if (sideQuickButton.getButtonText() != wantSideText)
            sideQuickButton.setButtonText (wantSideText);
    }
    if (stereoQuickButton.getToggleState() != (channel.getSelectedId() == 6)) // v0.84: Sides = Side mono
        stereoQuickButton.setToggleState (channel.getSelectedId() == 6, juce::dontSendNotification);
    if (leftQuickButton.getToggleState() != (channel.getSelectedId() == 2))
        leftQuickButton.setToggleState (channel.getSelectedId() == 2, juce::dontSendNotification);
    if (rightQuickButton.getToggleState() != (channel.getSelectedId() == 3))
        rightQuickButton.setToggleState (channel.getSelectedId() == 3, juce::dontSendNotification);
    // v0.84: los iconos de parlante se encienden solo tras aplicar el Match
    // desde la tira (flags canalMatchSingle/canalMatchAll), nunca por el
    // canal elegido; se apagan si las ganancias se alejan de las del match.
    {
        bool matchSingle = bool (processor.getUiSetting ("canalMatchSingle", false));
        bool matchAll = bool (processor.getUiSetting ("canalMatchAll", false));
        if ((matchSingle || matchAll)
            && ! processor.getUiSetting ("canalMatchGainA", juce::var()).isVoid())
        {
            const double gainA = double (processor.getUiSetting ("canalMatchGainA", 0.0));
            const double gainB = double (processor.getUiSetting ("canalMatchGainB", 0.0));
            bool mismatch = std::abs (processor.mixGainDb() - float (gainA)) > 0.1f
                || std::abs (processor.referenceStreamGainDb() - float (gainB)) > 0.1f;

            // v0.84 (fix Match): también mandan los gains de pista. La foto
            // "índice:gain;..." trae solo la activa (match simple) o cada
            // pista igualada (todas); si la activa no está en la foto o
            // cualquier gain se alejó >0,1 dB, el icono se apaga.
            {
                const juce::String snap = processor.getUiSetting ("canalMatchTracks", juce::var()).toString();
                if (snap.isNotEmpty())
                {
                    const int activeIdx = processor.activeReferenceIndex();
                    bool activeInSnap = false;
                    for (const auto& token : juce::StringArray::fromTokens (snap, ";", ""))
                    {
                        const int sep = token.indexOfChar (':');
                        if (sep <= 0)
                            continue;
                        const int idx = token.substring (0, sep).getIntValue();
                        const double expected = token.substring (sep + 1).getDoubleValue();
                        if (idx == activeIdx)
                            activeInSnap = true;
                        if (idx < 0 || idx >= processor.referenceCount()
                            || std::abs (processor.referenceGainDb (idx) - float (expected)) > 0.1f)
                            mismatch = true;
                    }
                    if (! activeInSnap)
                        mismatch = true;
                }
            }

            if (mismatch)
            {
                matchSingle = matchAll = false;
                processor.setUiSetting ("canalMatchSingle", false);
                processor.setUiSetting ("canalMatchAll", false);
                processor.setUiSetting ("canalMatchTracks", juce::String());
            }
        }
        if (channelMonoIconBtn.getToggleState() != matchSingle)
            channelMonoIconBtn.setToggleState (matchSingle, juce::dontSendNotification);
        if (channelStereoIconBtn.getToggleState() != matchAll)
            channelStereoIconBtn.setToggleState (matchAll, juce::dontSendNotification);
    }
        refreshMonitorFilterButtons(); // v0.83: toggles HP/BP/LP sincronizados con Ajustes/panel

    // v0.78: timeline QC alineado (1 muestra/s).
    {
        const juce::int64 nowMs = juce::Time::getMillisecondCounter();
        if (nowMs - qcLastMs >= 1000)
        {
            qcLastMs = nowMs;
            QcSample qs;
            qs.tSec = qcClockSec;
            qcClockSec += 1.0f;
            qs.peakDb = juce::Decibels::gainToDecibels (processor.meterPeak.load(), -120.0f);
            qs.truePeakDb = juce::Decibels::gainToDecibels (processor.meterTruePeak.load(), -120.0f);
            qs.rmsDb = juce::Decibels::gainToDecibels (processor.meterRms.load(), -120.0f);
            qs.lufsShort = processor.meterLufsShort.load();
            qs.vuDb = processor.vizVu[0].load();
            qcHistory.push_back (qs);
            if (qcHistory.size() > 3600)
                qcHistory.erase (qcHistory.begin());
        }
    }

    // The reference menu can toggle the band view; keep the editor in sync.
    {
        const bool fromSettings = bool (processor.getUiSetting ("bandViewEnabled", bandViewEnabled));
        if (fromSettings != bandViewEnabled)
        {
            bandViewEnabled = fromSettings;
            repaint();
        }
    }

    const bool useRta = shouldUseRta();
    if (lastRtaPath != useRta) { resetBandState(); bandSignature = -1; rtaConfigSignature = -1; lastRtaPath = useRta; displayDirty = true; }
    prepareRtaIfNeeded();

    const bool hasReference = referenceGraphEnabled && processor.hasLoadedReference();
    const int h = hold.getSelectedId();
    const double holdSec = h == 2 ? 1.0 : h == 3 ? 2.0 : h == 4 ? 3.0 : h == 5 ? 10.0 : 1e9;
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;

    std::array<float, SpectrumProcessor::hop> samples{}, samplesRight{}, samplesRef{}, samplesRefRight{};
    std::array<float, SpectrumProcessor::hop> samplesRawL{}, samplesRawR{};
    std::array<float, SpectrumProcessor::hop> samplesRawRefL{}, samplesRawRefR{}, refSideBuf{};
    int processed = 0;
    bool sameMode = true;

    // Per-tick analysis settings. The editor timer runs on the message
    // thread, so the combos and UI settings cannot change while this callback
    // runs: reading them once (instead of once per hop) keeps every value
    // identical while skipping redundant exp/log calls and setting lookups.
    bool infiniteTiming = false;
    int deltaReadTick = 0;
    float deltaCoefTick = 0.0f;
    if (useRta)
    {
        // RMS curve speed follows TDR Prism's detection timing: Fast
        // 100 ms, Default 300 ms, Gentle 600 ms, Slow 1 s. Peak + RMS uses
        // the fast window. Infinite is a running power average over every
        // hop (integrates the input to infinity), not an exponential one.
        const int mdSel = mode.getSelectedId();
        infiniteTiming = mdSel == 7;
        const float rmsWindowMs = mdSel == 1 ? 1000.0f
                                : mdSel == 5 ? 300.0f
                                : mdSel == 6 ? 600.0f
                                : (mdSel == 2 || mdSel == 4) ? 100.0f
                                                             : 0.0f;
        rmsCurveCoef = 0.0f;
        if (rmsWindowMs > 0.5f)
        {
            const double srNow = juce::jmax (1000.0, processor.getCurrentSampleRate());
            const float hopSec = float (double (SpectrumProcessor::hop) / srNow);
            rmsCurveCoef = std::exp (std::log (0.1f) * hopSec / (rmsWindowMs * 0.001f));
        }
        if (mdSel != lastRmsMode)
        {
            if (mdSel == 7)
            {
                bandInfPower.fill (0.0);
                referenceBandInfPower.fill (0.0);
                infFrames = 0;
            }
            lastRmsMode = mdSel;
        }

        // Delta reading series settings (Peaks / LUFS + window), hoisted the
        // same way: one read per tick instead of one per hop, same values.
        deltaReadTick = int (processor.getUiSetting ("deltaReadMode", 0));
        const int deltaWinTick = int (processor.getUiSetting ("deltaWindow", 0));
        static const float kWindowSecTick[4] = { 0.0f, 1.0f, 3.0f, 10.0f };
        const float deltaWinSec = kWindowSecTick[juce::jlimit (0, 3, deltaWinTick)];
        if (deltaCurveEnabled && deltaWinSec > 0.0f)
        {
            const double srNow = juce::jmax (1000.0, processor.getCurrentSampleRate());
            const float hopSec = float (double (SpectrumProcessor::hop) / srNow);
            deltaCoefTick = std::exp (std::log (0.1f) * hopSec / deltaWinSec);
        }
    }

    // 8 hops per 30 Hz tick = 245,760 samples/s, enough for 192 kHz audio.
    while (processed++ < 8 && processor.popFFT (samples, &samplesRight, &samplesRef, &samplesRefRight,
                                                &sameMode, &samplesRawL, &samplesRawR,
                                                &samplesRawRefL, &samplesRawRefR))
    {
        displayDirty = true;   // a hop arrived: the curves may change
        if (!sameMode) continue;

        if (useRta && !rtaLive.getBandCentersHz().empty())
        {
            if (frozen) continue;

            // Feed the filter bank exactly like MeteringClone: raw L/R for the
            // L+R mode (average of the two envelopes), the selected channel
            // duplicated for L or R, and the pre-mixed side signal for Side.
            const int chMode = channel.getSelectedId();
            const float* rtaL = samplesRawL.data();
            const float* rtaR = samplesRawR.data();
            if (chMode == 2)      rtaR = rtaL;                       // L
            else if (chMode == 3) rtaL = rtaR;                       // R
            else if (chMode == 5 || chMode == 6) { rtaL = samples.data(); rtaR = samples.data(); } // Side (6 = side mono, misma vista)

            rtaLive.process (rtaL, rtaR, SpectrumProcessor::hop);
            if (hasReference)
            {
                // v0.23 fix: el banco de la referencia corre en el MISMO dominio
                // de canales que el live (par estereo crudo + mismo mapeo del
                // combo). Antes entraba el downmix mono (fifoRef) y el promedio
                // de envolventes del live superaba al env del downmix donde el
                // contenido es ancho: la ref parecia filtrada desde ~200 Hz.
                const float* rtaRefL = samplesRawRefL.data();
                const float* rtaRefR = samplesRawRefR.data();
                if (chMode == 2)      rtaRefR = rtaRefL;
                else if (chMode == 3) rtaRefL = rtaRefR;
                else if (chMode == 5 || chMode == 6)
                {
                    for (int s = 0; s < SpectrumProcessor::hop; ++s)
                        refSideBuf[size_t (s)] = 0.5f * (samplesRawRefL[size_t (s)]
                                                       - samplesRawRefR[size_t (s)]);
                    rtaRefL = refSideBuf.data();
                    rtaRefR = refSideBuf.data();
                }
                rtaReference.process (rtaRefL, rtaRefR, SpectrumProcessor::hop);
            }

            const auto& vals = rtaLive.getBandLevelsDb();
            const auto& peaks = rtaLive.getBandPeaksDb();
            const auto& refVals = rtaReference.getBandLevelsDb();
            const auto& refPeaks = rtaReference.getBandPeaksDb();
            const int n = std::min (512, int (vals.size()));

            auto smoothDb = [this] (float prev, float value) -> float
            {
                if (rmsCurveCoef <= 0.0f) return value;
                const double p = rmsCurveCoef * std::pow (10.0, prev / 10.0)
                               + (1.0 - rmsCurveCoef) * std::pow (10.0, value / 10.0);
                return float (10.0 * std::log10 (juce::jmax (1.0e-12, p)));
            };

            if (shadeReset || ! shadeValid)
            {
                bandShadeMin.fill (-200.0f);
                bandShadeMax.fill (-200.0f);
                shadeReset = false;
                shadeValid = true;
            }

            for (int i = 0; i < n; ++i)
            {
                bandSmoothed[i] = vals[size_t (i)];
                if (bandSmoothed[i] > -150.0f)
                {
                    bandShadeMax[i] = juce::jmax (bandShadeMax[i], bandSmoothed[i]);
                    bandShadeMin[i] = bandShadeMin[i] <= -199.0f ? bandSmoothed[i]
                                                                 : juce::jmin (bandShadeMin[i], bandSmoothed[i]);
                }
                bandPower[i] = vals[size_t (i)];
                bandPeak[i] = i < int (peaks.size()) ? peaks[size_t (i)] : vals[size_t (i)];

                if (infiniteTiming)
                {
                    const double pNow = std::pow (10.0, double (vals[size_t (i)]) / 10.0);
                    const double pAvg = (bandInfPower[i] * double (infFrames) + pNow)
                                      / double (infFrames + 1);
                    bandRmsCurve[i] = float (10.0 * std::log10 (pAvg + 1.0e-12));
                    bandInfPower[i] = pAvg;
                }
                else
                {
                    bandRmsCurve[i] = smoothDb (bandRmsCurve[i], vals[size_t (i)]);
                }

                if (hasReference && i < int (refVals.size()))
                {
                    referenceBandSmoothed[i] = refVals[size_t (i)];
                    referenceBandPower[i] = i < int (refPeaks.size()) ? refPeaks[size_t (i)] : refVals[size_t (i)];
                    referenceBandPeak[i] = referenceBandPower[i];

                    if (infiniteTiming)
                    {
                        const double rNow = std::pow (10.0, double (refVals[size_t (i)]) / 10.0);
                        const double rAvg = (referenceBandInfPower[i] * double (infFrames) + rNow)
                                          / double (infFrames + 1);
                        referenceBandRmsCurve[i] = float (10.0 * std::log10 (rAvg + 1.0e-12));
                        referenceBandInfPower[i] = rAvg;
                    }
                    else
                    {
                        referenceBandRmsCurve[i] = smoothDb (referenceBandRmsCurve[i], refVals[size_t (i)]);
                    }
                }

                if (h != 1 && (vals[size_t (i)] >= bandHeld[i] || now > bandHeldUntil[i]))
                {
                    bandHeld[i] = vals[size_t (i)];
                    bandHeldUntil[i] = now + holdSec;
                }
            }

            // Reference average mode: with two or more slots loaded, the B
            // curve becomes the power-mean of the cached slot spectra (trim
            // applied), recomputed only when the slot list changes.
            if (referenceAverageEnabled && processor.referenceCount() > 1)
            {
                const int rev = processor.referenceRevision();
                if (rev != avgRefRevision)
                {
                    avgRefRevision = rev;
                    const auto avg = computeAverageReferenceBands();
                    const int an = std::min (512, int (avg.size()));
                    for (int i = 0; i < an; ++i)
                    {
                        referenceBandSmoothed[i] = avg[size_t (i)];
                        referenceBandPower[i] = avg[size_t (i)];
                        referenceBandPeak[i] = avg[size_t (i)];
                        referenceBandRmsCurve[i] = avg[size_t (i)];
                    }
                }
            }

            // P1: banda min-max del grupo, misma revision de slots que el promedio.
            if (referenceAverageEnabled && processor.referenceCount() >= 2)
            {
                const int rev2 = processor.referenceRevision();
                std::vector<float> dc, dl, dh;
                getDisplayBands (dc, dl, dh);
                if (rev2 != refRangeRevision || int (refBandMinDb.size()) != int (dc.size()))
                {
                    refRangeRevision = rev2;
                    computeReferenceBandRange (refBandMinDb, refBandMaxDb);
                }
            }

            // Delta reading series (Peaks / LUFS) with its measurement
            // window. The window smooths both sides in the power domain so a
            // temporal desphase between A and B stops reading as missing
            // energy; Instantaneo keeps the raw frame (identical to the
            // previous behaviour). Settings are the per-tick values hoisted
            // above the hop loop.
            if (deltaCurveEnabled)
            {
                const int readMode = deltaReadTick;
                float coef = deltaCoefTick;
                const int dn = std::min (512, n);
                for (int i = 0; i < dn; ++i)
                {
                    const float mv = vals[size_t (i)];
                    const float rv = (hasReference && i < int (refVals.size()))
                                         ? refVals[size_t (i)]
                                         : -120.0f;
                    auto step = [&coef, readMode] (float prev, float value) -> float
                    {
                        if (readMode == 1)   // LUFS: average of the energy
                        {
                            const double p = coef * std::pow (10.0, prev / 10.0)
                                           + (1.0 - coef) * std::pow (10.0, value / 10.0);
                            return float (10.0 * std::log10 (juce::jmax (1.0e-12, p)));
                        }
                        return coef * prev + (1.0f - coef) * value;   // Peaks
                    };
                    if (! deltaSeriesValid || coef <= 0.0f)
                    {
                        deltaMixSeries[size_t (i)] = mv;
                        deltaRefSeries[size_t (i)] = rv;
                    }
                    else
                    {
                        deltaMixSeries[size_t (i)] = step (deltaMixSeries[size_t (i)], mv);
                        deltaRefSeries[size_t (i)]  = step (deltaRefSeries[size_t (i)], rv);
                    }
                }
                deltaSeriesValid = true;
            }

            // P1 width-by-frequency: FFT 4096 Mid/Side por hop (solo display;
            // apagado por defecto y sin tocar ninguna medicion existente).
            // Stereo Image reusa este estimador (+ FFTs L/R): corre tambien
            // con el modulo Stereo visible aunque el overlay este apagado.
            if (widthCurveEnabled || modVisible[5])
            {
                const int hopN = SpectrumProcessor::hop;
                const int fftN = SpectrumProcessor::size;
                const double srW = juce::jmax (1000.0, processor.getCurrentSampleRate());
                const float hopSecW = float (hopN) / float (srW);
                const float wCoef = std::exp (std::log (0.1f) * hopSecW / 0.3f); // ~300 ms por potencia

                if (widthMapSig != rtaConfigSignature || widthMapRate != srW || widthMapCount == 0)
                {
                    std::vector<float> wc, wl, wh;
                    getDisplayBands (wc, wl, wh);
                    widthBinBand.assign (size_t (SpectrumProcessor::bins), -1);
                    const double binHzW = srW / double (fftN);
                    for (size_t b = 0; b < wc.size(); ++b)
                    {
                        int k0 = int (std::ceil (wl[b] / binHzW));
                        int k1 = int (std::floor (wh[b] / binHzW));
                        k0 = juce::jlimit (0, SpectrumProcessor::bins - 1, k0);
                        k1 = juce::jlimit (k0, SpectrumProcessor::bins - 1, k1);
                        for (int k = k0; k <= k1; ++k)
                            widthBinBand[size_t (k)] = int (b);
                    }
                    widthMapCount = int (wc.size());
                    widthMapSig = rtaConfigSignature;
                    widthMapRate = srW;
                    widthMixValid.fill (false);
                    widthRefValid.fill (false);
                    for (size_t b = 0; b < wc.size() && b < widthBandHz.size(); ++b)
                        widthBandHz[b] = wc[b];
                    stereoData.nBands = juce::jmin (512, int (wc.size()));
                }

                auto shiftHist = [&] (std::array<float, SpectrumProcessor::size>& hist,
                                      const float* left, const float* right, bool sideOnly)
                {
                    std::copy (hist.begin() + hopN, hist.end(), hist.begin());
                    float* tail = hist.data() + (fftN - hopN);
                    for (int s = 0; s < hopN; ++s)
                        tail[s] = sideOnly ? 0.5f * (left[s] - right[s])
                                           : 0.5f * (left[s] + right[s]);
                };
                auto accumulate = [&] (const std::array<float, SpectrumProcessor::size>& hist,
                                       std::array<double, SpectrumProcessor::bins>& powSm)
                {
                    std::copy (hist.begin(), hist.end(), widthScratch.begin());
                    widthWindow.multiplyWithWindowingTable (widthScratch.data(), fftN);
                    widthFft.performFrequencyOnlyForwardTransform (widthScratch.data()); // JUCE: buffer 2*getSize()
                    const double normW = 2.0 / (double (fftN) * 0.5);
                    for (int k = 0; k < SpectrumProcessor::bins; ++k)
                    {
                        const double v = double (widthScratch[size_t (k)]) * normW;
                        const double p = v * v;
                        powSm[size_t (k)] = wCoef * powSm[size_t (k)] + (1.0 - wCoef) * p;
                    }
                };

                auto shiftHistLR = [&] (std::array<float, SpectrumProcessor::size>& hist,
                                        const float* ch)
                {
                    std::copy (hist.begin() + hopN, hist.end(), hist.begin());
                    float* tail = hist.data() + (fftN - hopN);
                    for (int s = 0; s < hopN; ++s)
                        tail[s] = ch[s];
                };

                shiftHist (widthHistMixMid, samplesRawL.data(), samplesRawR.data(), false);
                shiftHist (widthHistMixSide, samplesRawL.data(), samplesRawR.data(), true);
                accumulate (widthHistMixMid, widthPowMixMid);
                accumulate (widthHistMixSide, widthPowMixSide);
                shiftHistLR (widthHistMixL, samplesRawL.data());
                shiftHistLR (widthHistMixR, samplesRawR.data());
                accumulate (widthHistMixL, widthPowMixL);
                accumulate (widthHistMixR, widthPowMixR);
                if (hasReference)
                {
                    shiftHist (widthHistRefMid, samplesRawRefL.data(), samplesRawRefR.data(), false);
                    shiftHist (widthHistRefSide, samplesRawRefL.data(), samplesRawRefR.data(), true);
                    accumulate (widthHistRefMid, widthPowRefMid);
                    accumulate (widthHistRefSide, widthPowRefSide);
                    shiftHistLR (widthHistRefL, samplesRawRefL.data());
                    shiftHistLR (widthHistRefR, samplesRawRefR.data());
                    accumulate (widthHistRefL, widthPowRefL);
                    accumulate (widthHistRefR, widthPowRefR);
                }

                const int nbW = juce::jmin (512, widthMapCount);
                std::array<double, 512> mixMidSum {}, mixSideSum {}, refMidSum {}, refSideSum {}, mixLSum {}, mixRSum {}, refLSum {}, refRSum {};
                for (int k = 0; k < SpectrumProcessor::bins; ++k)
                {
                    const int b = k < int (widthBinBand.size()) ? widthBinBand[size_t (k)] : -1;
                    if (b < 0 || b >= nbW) continue;
                    mixMidSum[size_t (b)]  += widthPowMixMid[size_t (k)];
                    mixSideSum[size_t (b)] += widthPowMixSide[size_t (k)];
                    mixLSum[size_t (b)] += widthPowMixL[size_t (k)];
                    mixRSum[size_t (b)] += widthPowMixR[size_t (k)];
                    if (hasReference)
                    {
                        refMidSum[size_t (b)]  += widthPowRefMid[size_t (k)];
                        refSideSum[size_t (b)] += widthPowRefSide[size_t (k)];
                        refLSum[size_t (b)] += widthPowRefL[size_t (k)];
                        refRSum[size_t (b)] += widthPowRefR[size_t (k)];
                    }
                }
                for (int b = 0; b < nbW; ++b)
                {
                    const double totM = mixMidSum[size_t (b)] + mixSideSum[size_t (b)];
                    if (totM > 1.0e-9)
                    {
                        widthMixBand[size_t (b)] = juce::jlimit (0.0f, 1.0f, float (mixSideSum[size_t (b)] / totM));
                        widthMixValid[size_t (b)] = true;
                    }
                    else
                        widthMixValid[size_t (b)] = false;

                    const double totR = refMidSum[size_t (b)] + refSideSum[size_t (b)];
                    if (hasReference && totR > 1.0e-9)
                    {
                        widthRefBand[size_t (b)] = juce::jlimit (0.0f, 1.0f, float (refSideSum[size_t (b)] / totR));
                        widthRefValid[size_t (b)] = true;
                    }
                    else
                        widthRefValid[size_t (b)] = false;

                    // Stereo Image: balance L/R por banda desde las potencias L/R.
                    const double totLM = mixLSum[size_t (b)] + mixRSum[size_t (b)];
                    if (totLM > 1.0e-9)
                        widthMixBal[size_t (b)] = juce::jlimit (-1.0f, 1.0f, float ((mixRSum[size_t (b)] - mixLSum[size_t (b)]) / totLM));
                    const double totLR = refLSum[size_t (b)] + refRSum[size_t (b)];
                    if (hasReference && totLR > 1.0e-9)
                        widthRefBal[size_t (b)] = juce::jlimit (-1.0f, 1.0f, float ((refRSum[size_t (b)] - refLSum[size_t (b)]) / totLR));
                }
            }

            if (infiniteTiming) ++infFrames;
            continue;
        }

        // Legacy FFT processing (non-RTA mode)
        std::move (history.begin() + SpectrumProcessor::hop, history.end(), history.begin());
        std::copy (samples.begin(), samples.end(), history.end() - SpectrumProcessor::hop);
        std::move (historyRight.begin() + SpectrumProcessor::hop, historyRight.end(), historyRight.begin());
        std::copy (samplesRight.begin(), samplesRight.end(), historyRight.end() - SpectrumProcessor::hop);
        std::move (historyRef.begin() + SpectrumProcessor::hop, historyRef.end(), historyRef.begin());
        std::copy (samplesRef.begin(), samplesRef.end(), historyRef.end() - SpectrumProcessor::hop);
        std::move (historyRefRight.begin() + SpectrumProcessor::hop, historyRefRight.end(), historyRefRight.begin());
        std::copy (samplesRefRight.begin(), samplesRefRight.end(), historyRefRight.end() - SpectrumProcessor::hop);
        historySamples = std::min (SpectrumProcessor::size, historySamples + SpectrumProcessor::hop);
        if (historySamples < SpectrumProcessor::size || frozen) continue;

        std::array<float, SpectrumProcessor::size * 2> d{};
        std::copy (history.begin(), history.end(), d.begin());
        window.multiplyWithWindowingTable (d.data(), SpectrumProcessor::size);
        fft.performFrequencyOnlyForwardTransform (d.data());

        std::array<float, SpectrumProcessor::size * 2> dr{};
        if (channel.getSelectedId() == 4)
        {
            std::copy (historyRight.begin(), historyRight.end(), dr.begin());
            window.multiplyWithWindowingTable (dr.data(), SpectrumProcessor::size);
            fft.performFrequencyOnlyForwardTransform (dr.data());
        }

        std::array<float, SpectrumProcessor::size * 2> refD{}, refR{};
        if (hasReference)
        {
            std::copy (historyRef.begin(), historyRef.end(), refD.begin());
            window.multiplyWithWindowingTable (refD.data(), SpectrumProcessor::size);
            fft.performFrequencyOnlyForwardTransform (refD.data());
            if (channel.getSelectedId() == 4)
            {
                std::copy (historyRefRight.begin(), historyRefRight.end(), refR.begin());
                window.multiplyWithWindowingTable (refR.data(), SpectrumProcessor::size);
                fft.performFrequencyOnlyForwardTransform (refR.data());
            }
        }

        int count, first;
        float divisions;
        getBandLayout (count, first, divisions);
        int sig = detail.getSelectedId() * 10000 + bands.getSelectedId() * 1000 + zoom.getSelectedId() * 100 + count;
        if (sig != bandSignature) { resetBandState(); bandSignature = sig; }

        double sr = processor.getCurrentSampleRate();
        const float fftSize = float (SpectrumProcessor::size);
        const float hop = float (SpectrumProcessor::hop);
        const float hopSec = hop / sr;
        const float winGain = 0.5f;
        const float norm = 2.0f / (fftSize * winGain);

        // RMS modes use a fast attack plus a power-average window:
        // slow 1 s, default 300 ms, fast 100 ms, gentle 600 ms; infinite uses
        // a running average over every frame.
        const int modeId = mode.getSelectedId();
        const bool fftInfinite = modeId == 7;
        if (fftInfinite && lastRmsMode != 7)
        {
            for (int k = 0; k < kNumBins; ++k)
            {
                binState.binInfPower[k] = 0.0;
                binState.refBinInfPower[k] = 0.0;
            }
            binState.infFrames = 0;
        }
        lastRmsMode = modeId;
        const float attackMs = modeId == 1 ? 60.0f
                             : modeId == 5 ? 40.0f
                             : modeId == 6 ? 50.0f
                             : modeId == 7 ? 60.0f
                             : modeId == 2 ? 20.0f
                                           : 5.0f;
        static const float releaseMsForRate[10] = { 5000, 1000, 500, 250, 4, 8, 16, 55, 50, 45 };
        int rateIdx = juce::jlimit (0, 9, rate.getSelectedId() - 1);
        float releaseMs = releaseMsForRate[rateIdx];
        const float averagingMs = modeId == 1 ? 1000.0f
                                : modeId == 5 ? 300.0f
                                : modeId == 6 ? 600.0f
                                : modeId == 2 ? 100.0f
                                              : 0.0f;

        float atkCoef = (float) std::exp (std::log (0.1) * hopSec / (attackMs * 0.001f));
        float relCoef = (float) std::exp (std::log (0.1) * hopSec / (releaseMs * 0.001f));
        float avgCoef = 0.0f;
        if (averagingMs > 0.5f)
            avgCoef = (float) std::exp (std::log (0.1) * hopSec / (averagingMs * 0.001f));

        float tiltDbPerOct = tiltSlope();
        const int nBins = kNumBins;
        const float binWidth = sr / fftSize;

        // The tilt term is a pure function of (sample rate, tilt): fill the
        // table once and reuse it instead of a log2 per bin per hop. Entries
        // are built with the exact original expression, so every value is
        // bit-identical to the inline computation.
        if (tiltDbPerOct != 0.0f && (tiltTableTilt != tiltDbPerOct || tiltTableRate != sr))
        {
            tiltTableTilt = tiltDbPerOct;
            tiltTableRate = sr;
            tiltTable.resize (size_t (nBins));
            for (int k = 0; k < nBins; ++k)
            {
                const float freq = float (k) * binWidth;
                tiltTable[size_t (k)] = freq > 0.0f ? tiltDbPerOct * std::log2 (freq / 1000.0f)
                                                    : 0.0f;
            }
        }

        for (int k = 0; k < nBins; ++k)
        {
            float mag = d[size_t (k)] * norm;
            float db = 20.0f * std::log10 (mag + 1e-9f);
            float freq = k * binWidth;
            if (freq > 0.0f && tiltDbPerOct != 0.0f)
                db += tiltTable[size_t (k)];

            if (fftInfinite)
            {
                const double p = std::pow (10.0, double (db) / 10.0);
                const double avg = (binState.binInfPower[k] * double (binState.infFrames) + p)
                                 / double (binState.infFrames + 1);
                binState.binAveraged[k] = float (10.0 * std::log10 (avg + 1.0e-12));
                binState.binInfPower[k] = avg;
            }
            else if (avgCoef > 0.0f)
                binState.binAveraged[k] = avgCoef * binState.binAveraged[k] + (1.0f - avgCoef) * db;
            else
                binState.binAveraged[k] = db;

            float target = binState.binAveraged[k];
            float atkRelCoef = target > binState.binSmoothed[k] ? atkCoef : relCoef;
            binState.binSmoothed[k] = atkRelCoef * binState.binSmoothed[k] + (1.0f - atkRelCoef) * target;

            if (binState.binSmoothed[k] > binState.binPeak[k])
                binState.binPeak[k] = binState.binSmoothed[k];
            else
                binState.binPeak[k] -= 0.5f;

            binState.binPower[k] = std::max (binState.binSmoothed[k], binState.binPeak[k]);

            if (h != 1 && (binState.binPower[k] >= binState.binHeld[k] || now > binState.binHeldUntil[k]))
            {
                binState.binHeld[k] = binState.binPower[k];
                binState.binHeldUntil[k] = now + holdSec;
            }

            if (hasReference)
            {
                float rmag = refD[size_t (k)] * norm;
                float rdb = 20.0f * std::log10 (rmag + 1e-9f);
                if (freq > 0.0f && tiltDbPerOct != 0.0f)
                    rdb += tiltTable[size_t (k)];

                if (fftInfinite)
                {
                    const double p = std::pow (10.0, double (rdb) / 10.0);
                    const double avg = (binState.refBinInfPower[k] * double (binState.infFrames) + p)
                                     / double (binState.infFrames + 1);
                    binState.refBinAveraged[k] = float (10.0 * std::log10 (avg + 1.0e-12));
                    binState.refBinInfPower[k] = avg;
                }
                else if (avgCoef > 0.0f)
                    binState.refBinAveraged[k] = avgCoef * binState.refBinAveraged[k] + (1.0f - avgCoef) * rdb;
                else
                    binState.refBinAveraged[k] = rdb;

                float rtarget = binState.refBinAveraged[k];
                float rAtkRelCoef = rtarget > binState.refBinSmoothed[k] ? atkCoef : relCoef;
                binState.refBinSmoothed[k] = rAtkRelCoef * binState.refBinSmoothed[k] + (1.0f - rAtkRelCoef) * rtarget;

                if (binState.refBinSmoothed[k] > binState.refBinPeak[k])
                    binState.refBinPeak[k] = binState.refBinSmoothed[k];
                else
                    binState.refBinPeak[k] -= 0.5f;

                binState.refBinPower[k] = std::max (binState.refBinSmoothed[k], binState.refBinPeak[k]);

                if (h != 1 && (binState.refBinPower[k] >= binState.refBinHeld[k] || now > binState.refBinHeldUntil[k]))
                {
                    binState.refBinHeld[k] = binState.refBinPower[k];
                    binState.refBinHeldUntil[k] = now + holdSec;
                }
            }
        }

        if (fftInfinite) ++binState.infFrames;

        for (int i = 0; i < count; ++i)
        {
            float low, high;
            getBandEdges (i, count, first, divisions, low, high);
            if (low >= sr * 0.5)
            {
                bandPeak[i] = -200;
                bandPower[i] = -200;
                bandSmoothed[i] = -200;
                bandAveraged[i] = -200;
                bandHeld[i] = -200;
                if (hasReference)
                {
                    referenceBandPeak[i] = -200;
                    referenceBandPower[i] = -200;
                    referenceBandSmoothed[i] = -200;
                }
                continue;
            }

            int startBin = (int) std::ceil (low / binWidth);
            int endBin = (int) std::floor (high / binWidth);
            startBin = juce::jlimit (0, nBins - 1, startBin);
            endBin = juce::jlimit (0, nBins - 1, endBin);

            // One pass over the bin range feeding the three aggregates. Each
            // sum still accumulates ascending in k, so every value is
            // bit-identical to the three separate loops it replaces; only the
            // memory traffic shrinks (one traversal instead of three).
            double bandPowerSum = 0.0;
            double bandSmoothedSum = 0.0;
            float bandPeakDb = -200.0f;
            for (int k = startBin; k <= endBin; ++k)
            {
                bandPowerSum    += std::pow (10.0, binState.binPower[k] / 10.0);
                if (binState.binPeak[k] > bandPeakDb) bandPeakDb = binState.binPeak[k];
                bandSmoothedSum += std::pow (10.0, binState.binSmoothed[k] / 10.0);
            }
            float db = (bandPowerSum > 0.0) ? float (10.0 * std::log10 (bandPowerSum + 1e-12)) : -200.0f;
            bandPower[i] = db;
            bandPeak[i] = bandPeakDb;
            bandSmoothed[i] = (bandSmoothedSum > 0.0) ? float (10.0 * std::log10 (bandSmoothedSum + 1e-12)) : -200.0f;

            if (h != 1 && (db >= bandHeld[i] || now > bandHeldUntil[i]))
            {
                bandHeld[i] = db;
                bandHeldUntil[i] = now + holdSec;
            }

            if (hasReference)
            {
                // Same single-pass merge as the mix side: identical sums,
                // one traversal instead of three.
                double rBandPowerSum = 0.0;
                double rBandSmoothedSum = 0.0;
                float rBandPeakDb = -200.0f;
                for (int k = startBin; k <= endBin; ++k)
                {
                    rBandPowerSum    += std::pow (10.0, binState.refBinPower[k] / 10.0);
                    if (binState.refBinPeak[k] > rBandPeakDb) rBandPeakDb = binState.refBinPeak[k];
                    rBandSmoothedSum += std::pow (10.0, binState.refBinSmoothed[k] / 10.0);
                }
                float rdb = (rBandPowerSum > 0.0) ? float (10.0 * std::log10 (rBandPowerSum + 1e-12)) : -200.0f;
                referenceBandPower[i] = rdb;
                referenceBandPeak[i] = rBandPeakDb;
                referenceBandSmoothed[i] = (rBandSmoothedSum > 0.0) ? float (10.0 * std::log10 (rBandSmoothedSum + 1e-12)) : -200.0f;
            }
        }
    }

    diagnosticLastCallbackMs = juce::Time::getMillisecondCounterHiRes() - diagnosticStartMs;
    diagnosticMaxCallbackMs = std::max (diagnosticMaxCallbackMs, diagnosticLastCallbackMs);

    const int refRev = processor.referenceRevision();
    if (refRev != lastReferenceRevision)
    {
        lastReferenceRevision = refRev;
        referenceSlots.refresh();
    }

    // v0.21 Match % (estilo REFERENCE3): tono, loudness, ancho y dinamica
    // mapeados a 0-100 contra la referencia; -1 = sin datos. Se actualiza
    // a 1 Hz para que los numeros no titilen bloque a bloque.
    {
        const juce::int64 nowMatchMs = juce::Time::getMillisecondCounter();
        if (! hasReference)
        {
            matchOverallPct = matchTonoPct = matchLoudPct = matchAnchoPct = matchDinPct = -1;
            matchLastMs = 0;
            zoneValid = false;
            zoneDb[0] = zoneDb[1] = zoneDb[2] = 0.0f;
        }
        else if (matchLastMs == 0 || nowMatchMs - matchLastMs >= 1000)
        {
            matchLastMs = nowMatchMs;
            // v0.25: sin senal no se recalcula nada. Antes el global se
            // promediaba con menos dimensiones al parar (tono y din se caen
            // con las bandas en el piso) y el Match saltaba p. ej. de 87 a 49
            // con la misma cancion. Ahora se conservan los ultimos valores.
            if (processor.inRms.load() <= 1.0e-6f)
            {
                zoneValid = false;
            }
            else
            {
            matchTonoPct = matchLoudPct = matchAnchoPct = matchDinPct = -1;
            zoneValid = false;
            zoneDb[0] = zoneDb[1] = zoneDb[2] = 0.0f;
            int sum = 0, dims = 0;

            // v0.84 fix: correccion de nivelacion por banda ancha de la
            // misma ventana (curvas RMS de ~300 ms) para tono y zonas,
            // igual que en la pintura del delta. Solo con la nivelacion
            // interna activada; apagada, todo crudo como antes.
            float levCorr = 0.0f;
            float broadDiff = 0.0f;
            bool broadDiffValid = false;
            if (useRta && ! rtaLive.getBandCentersHz().empty())
            {
                const auto& centresB = rtaLive.getBandCentersHz();
                const int nb = std::min ({ int (centresB.size()),
                                           int (bandSmoothed.size()),
                                           int (referenceBandSmoothed.size()) });
                double sumM = 0.0, sumR = 0.0;
                int cntB = 0;
                for (int i = 0; i < nb; ++i)
                {
                    const float hz = centresB[size_t (i)];
                    if (hz < 20.0f || hz > 20000.0f) continue;
                    const float a = bandSmoothed[size_t (i)];
                    const float b = referenceBandSmoothed[size_t (i)];
                    if (a <= -100.0f && b <= -100.0f) continue;
                    sumM += a > -100.0f ? std::pow (10.0, double (a) / 10.0) : 0.0;
                    sumR += b > -100.0f ? std::pow (10.0, double (b) / 10.0) : 0.0;
                    ++cntB;
                }
                if (cntB > 0)
                {
                    const float broadM = float (10.0 * std::log10 (sumM + 1.0e-12));
                    const float broadR = float (10.0 * std::log10 (sumR + 1.0e-12));
                    if (broadM > -100.0f && broadR > -100.0f)
                    {
                        broadDiff = broadM - broadR;
                        broadDiffValid = true;
                        if (int (processor.getUiSetting ("refNormLufs", 1)) != 0)
                            levCorr = juce::jlimit (-24.0f, 24.0f, broadDiff);
                    }
                }
            }

            // Tono: RMS (dB) de la diferencia A-B por banda; bandas en
            // silencio de ambos lados se ignoran y el diff se recorta a +-40 dB.
            if (useRta && ! rtaLive.getBandCentersHz().empty())
            {
                const int n = std::min (int (bandSmoothed.size()), int (referenceBandSmoothed.size()));
                double acc = 0.0;
                int cnt = 0;
                for (int i = 0; i < n; ++i)
                {
                    const float a = bandSmoothed[size_t (i)];
                    const float b = referenceBandSmoothed[size_t (i)];
                    if (a < -100.0f && b < -100.0f)
                        continue;
                    const double d = juce::jlimit (-40.0, 40.0, double (a) - double (b) - double (levCorr)); // v0.84
                    acc += d * d;
                    ++cnt;
                }
                if (cnt > 0)
                {
                    matchTonoPct = matchPctFromDiff (std::sqrt (acc / double (cnt)), 6.0);
                    sum += matchTonoPct;
                    ++dims;
                }
            }

            // Master Scope zones: arithmetic average of mix-reference dB
            // deltas, calculated with the same 1 Hz analysis cadence as Match.
            if (useRta)
            {
                const auto& centres = rtaLive.getBandCentersHz();
                const float lows[3]  = { 20.0f, 320.0f, 3000.0f };
                const float highs[3] = { 320.0f, 3000.0f, 20000.0f };
                const int n = std::min (int (centres.size()),
                               std::min (int (bandSmoothed.size()), int (referenceBandSmoothed.size())));
                for (int z = 0; z < 3; ++z)
                {
                    double sum = 0.0;
                    int count = 0;
                    for (int i = 0; i < n; ++i)
                    {
                        const float hz = centres[size_t (i)];
                        if (hz < lows[z] || hz > highs[z] || (z < 2 && hz == highs[z])) continue;
                        const float mixDb = bandSmoothed[size_t (i)];
                        const float refDb = referenceBandSmoothed[size_t (i)];
                        if (mixDb < -100.0f && refDb < -100.0f) continue;
                        sum += juce::jlimit (-40.0f, 40.0f, mixDb - refDb - levCorr); // v0.84
                        ++count;
                    }
                    if (count > 0)
                    {
                        zoneDb[z] = float (sum / count);
                        zoneValid = true;
                    }
                }
            }

            // Loudness: v0.84 fix — diferencia de banda ancha de la ventana
            // actual (misma ventana en ambos lados); antes el LUFS
            // integrado historico, que penalizaba la misma cancion
            // sincronizada solo por tener historias de acumulacion distintas.
            // Fallback al integrado cuando una ventana no tiene senal.
            if (broadDiffValid)
            {
                matchLoudPct = matchPctFromDiff (double (broadDiff), 6.0);
                sum += matchLoudPct;
                ++dims;
            }
            else
            {
                const float mixLufs = processor.meterLufsIntegrated.load();
                const float refLufs = processor.referenceIntegratedLufsLive();
                if (mixLufs > -70.0f && refLufs > -70.0f)
                {
                    matchLoudPct = matchPctFromDiff (double (mixLufs) - double (refLufs), 6.0);
                    sum += matchLoudPct;
                    ++dims;
                }
            }

            // Ancho: ratio mid/side con ventana larga (~1 s) en ambos lados,
            // para que no dependa de un solo bloque de 11.6 ms.
            const float refW = processor.matchWidthRef.load();
            const float mixW = processor.matchWidthMix.load();
            if (refW >= 0.0f && mixW >= 0.0f)
            {
                matchAnchoPct = matchPctFromDiff (double (mixW) - double (refW), 0.5);
                sum += matchAnchoPct;
                ++dims;
            }

            // Dinamica: crest (peak-RMS) con ventana larga (~1 s) en ambos
            // lados. El crest de un bloque de 11.6 ms dependia de si la
            // ventana caia en un redoble o en un pad: devolvia 0-50% por azar.
            const float crestMix = processor.matchCrestMixDb.load();
            const float crestRef = processor.matchCrestRefDb.load();
            if (crestMix > -110.0f && crestRef > -110.0f)
            {
                matchDinPct = matchPctFromDiff (double (crestMix) - double (crestRef), 6.0);
                sum += matchDinPct;
                ++dims;
            }

            if (dims > 0)
                matchOverallPct = sum / dims;
            }
        }
    }

    // v0.22 Osciloscopio: copia la ventana solo cuando hay pintura
    // pendiente; el FNV de abajo la incluye en la firma del frame.
    if (scopeEnabled && displayDirty)
        copyScopeView();
    // Repaint only when fresh analysis data arrived or the display was reset,
    // and only over the zone that can change with data: the top bar (0-44) and
    // the bottom panel (static gradient + child components) never depend on
    // analysis values, so they stay out of the damage region.
    if (displayDirty)
    {
        auto damage = getLocalBounds();
        damage.removeFromTop (44);
        if (! graphView)
            damage.removeFromBottom (255);
        // Skip frames that would be pixel-identical: with the same series
        // and the same LUFS values the paint draws exactly the same picture.
        // The 500 ms fallback tick guarantees no stale frame can ever stick.
        {
            juce::uint32 sig = 2166136261u;
            const auto mix = [&sig] (const void* p, size_t n)
            {
                const auto* b = static_cast<const unsigned char*> (p);
                for (size_t i = 0; i < n; ++i)
                    sig = (sig ^ b[i]) * 16777619u;
            };
            mix (bandPower.data(),             bandPower.size()             * sizeof (float));
            mix (bandSmoothed.data(),          bandSmoothed.size()          * sizeof (float));
            mix (bandPeak.data(),              bandPeak.size()              * sizeof (float));
            mix (bandHeld.data(),              bandHeld.size()              * sizeof (float));
            mix (bandRmsCurve.data(),          bandRmsCurve.size()          * sizeof (float));
            mix (bandAveraged.data(),          bandAveraged.size()          * sizeof (float));
            mix (referenceBandSmoothed.data(), referenceBandSmoothed.size() * sizeof (float));
            mix (referenceBandPower.data(),    referenceBandPower.size()    * sizeof (float));
            mix (referenceBandPeak.data(),     referenceBandPeak.size()     * sizeof (float));
            mix (referenceBandRmsCurve.data(), referenceBandRmsCurve.size() * sizeof (float));
            if (deltaCurveEnabled)
            {
                mix (deltaMixSeries.data(), deltaMixSeries.size() * sizeof (float));
                mix (deltaRefSeries.data(), deltaRefSeries.size() * sizeof (float));
            }
            const float lufs[2] = { processor.meterLufsIntegrated.load(),
                                    processor.referenceIntegratedLufsLive() };
            mix (lufs, sizeof (lufs));
            const int matchVals[5] = { matchOverallPct, matchTonoPct, matchLoudPct,
                                       matchAnchoPct, matchDinPct };
            mix (matchVals, sizeof (matchVals));
            mix (zoneDb, sizeof (zoneDb));
            mix (&zoneValid, sizeof (zoneValid));
            const float phaseVals[2] = { processor.inCorr.load (std::memory_order_relaxed),
                                         processor.refCorr.load (std::memory_order_relaxed) };
            mix (phaseVals, sizeof (phaseVals));
            if (scopeEnabled)
            {
                mix (scopeMixView.data(), scopeMixView.size() * sizeof (float));
                mix (scopeRefView.data(), scopeRefView.size() * sizeof (float));
            }

            const juce::uint32 nowMs = juce::Time::getMillisecondCounter();
            if (sig != lastFrameSig || nowMs - lastFrameMs >= 500u)
            {
                lastFrameSig = sig;
                lastFrameMs  = nowMs;
                repaint (damage);
            }
        }
    }
}

//==============================================================================
// Bubble / Preset handling
void SpectrumEditor::addBubble()
{
    if (! canEditBubblesNow())
    {
        status.setText (scUtf8 ("Activa Edit para modificar un preset guardado"),
                        juce::dontSendNotification);
        return;
    }
    checkpointBubbles();
    const auto name = newBubbleElement();
    bubbles.push_back ({genre.getText(), name, name, 1000.0f, -30.0f, 0.5f, 0});
    saveBubbles();
    repaint();
}

void SpectrumEditor::mouseMove (const juce::MouseEvent& e)
{
    lastGraphPos = e.position;
    int hover = -1;
    bool onEdge = false;
    int edge = 0;

    if (canEditBubblesNow() && graph.contains (e.position))
    {
        const int edgeHit = bubbleEdgeAt (e.position, edge);
        if (edgeHit >= 0)
        {
            hover = edgeHit;
            onEdge = true;
        }
        else
        {
            hover = bubbleAt (e.position);
        }
    }

    if (onEdge)
        setMouseCursor (edge <= 2 ? juce::MouseCursor::LeftRightResizeCursor
                                  : juce::MouseCursor::UpDownResizeCursor);
    else if (hover >= 0)
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    else
        setMouseCursor (juce::MouseCursor::NormalCursor);

    if (hover != hoverBubble)
    {
        hoverBubble = hover;
        repaint();
    }
}

void SpectrumEditor::mouseExit (const juce::MouseEvent&)
{
    // Do not cancel an active resize just because the pointer left the editor.
    if (resizingBubble < 0)
    {
        if (hoverBubble >= 0)
        {
            hoverBubble = -1;
            repaint();
        }
        setMouseCursor (juce::MouseCursor::NormalCursor);
    }
}

void SpectrumEditor::mouseDown (const juce::MouseEvent& e)
{

    // v0.81: agarrar un nodo HP/LP del grafico tiene prioridad.
    if (e.mods.isLeftButtonDown()) // v0.81
    {
        int filterKind = 0;
        if (hitFilterNode (e.getPosition().toFloat(), filterKind))
        {
            filterDragActive = true;
            filterDragKind = filterKind;
            updateFilterFromDrag (filterKind, e.getPosition().toFloat());
            return;
        }
    }    dragRecorded = false;
    inspecting = false;
    dragging = -1;
    panPending = false;
    panningGraph = false;

    if (e.mods.isLeftButtonDown() && deltaStripActive() && deltaViewMode == 0)
    {
        const int spans[] = { 2, 5, 10, 20 };
        int index = 1;
        for (int i = 0; i < 4; ++i) if (spans[i] == deltaSpan()) index = i;
        if (spanUpBtn.contains (e.position))
        {
            setDeltaSpan (spans[(index + 1) % 4]);
            return;
        }
        if (spanDnBtn.contains (e.position))
        {
            setDeltaSpan (spans[(index + 3) % 4]);
            return;
        }
    }

    // Brush mode takes over the plot: left-drag draws, right-click opens the
    // brush menu (tool, colour, erase) instead of the bubble menu.
    if (brushEnabled && graph.contains (e.position))
    {
        if (e.mods.isRightButtonDown())
        {
            showBrushMenu (e.getScreenPosition());
            return;
        }

        beginStroke (e.position, e.mods.isShiftDown());
        return;
    }

    // Right-click on a bubble deletes it; elsewhere in the graph it opens a
    // small context menu (create bubble here / graph colour / reset zoom).
    if (e.mods.isRightButtonDown())
    {
        const int hit = bubbleAt (e.position);
        if (hit >= 0)
        {
            if (! canEditBubblesNow())
            {
                status.setText (scUtf8 ("Activa Edit para modificar un preset guardado"),
                                juce::dontSendNotification);
                return;
            }
            if (bubbles[(size_t) hit].locked)
            {
                status.setText ("Burbuja bloqueada (tecla L para desbloquear)", juce::dontSendNotification);
                return;
            }
            checkpointBubbles();
            bubbles.erase (bubbles.begin() + hit);
            saveBubbles();
            status.setText ("Burbuja eliminada", juce::dontSendNotification);
            repaint();
            return;
        }

        if (graph.contains (e.position))
        {
            const auto pos = e.position;
            juce::PopupMenu menu;
            menu.addItem (1, scUtf8 ("Restablecer zoom del grafico"),
                          graphZoomLo > 0.0 && graphZoomHi > graphZoomLo);
            menu.addItem (2, scUtf8 ("Crear burbuja aqui"), canEditBubblesNow());
            menu.addSeparator();
            juce::PopupMenu bubbleFilter;
            const auto elements = buildBubbleFilterMenu (bubbleFilter);
            menu.addSubMenu (scUtf8 ("Burbujas visibles"), bubbleFilter);
            menu.addItem (3, scUtf8 ("Color del grafico de referencia..."));

            juce::Component::SafePointer<SpectrumEditor> safe (this);
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                                [safe, pos, elements] (int result)
            {
                if (safe == nullptr || result == 0)
                    return;
                if (result >= 30000)
                {
                    if (result == 30000)
                        safe->setBubbleViewElement ({});
                    else if (juce::isPositiveAndBelow (result - 30001, elements.size()))
                        safe->setBubbleViewElement (elements[result - 30001]);
                    safe->repaint();
                    return;
                }
                if (result == 1)
                    safe->resetGraphZoom();
                else if (result == 2 && safe->canEditBubblesNow())
                {
                    const float hz = safe->hzForX (pos.x);
                    const float y = juce::jlimit (0.0f, 1.0f,
                                                  (safe->graph.getBottom() - pos.y)
                                                      / safe->graph.getHeight());
                    const float db = safe->topDb() - safe->rangeDb() + y * safe->rangeDb()
                                   - float (safe->displayGain.getValue());
                    safe->checkpointBubbles();
                    const auto name = safe->newBubbleElement();
                    safe->bubbles.push_back ({ safe->genre.getText(), name, name,
                                               hz, db, 0.5f, 0 });
                    safe->saveBubbles();
                }
                else if (result == 3)
                    safe->showGraphColourMenu();

                safe->repaint();
            });
        }
        return;
    }

    // Edge grips take precedence over moving the bubble. They only exist while
    // the current preset can be edited, so locked presets behave as before.
    resizingBubble = -1;
    resizeEdge = 0;
    if (canEditBubblesNow())
    {
        int edge = 0;
        const int edgeHit = bubbleEdgeAt (e.position, edge);
        if (edgeHit >= 0 && ! bubbles[(size_t) edgeHit].locked)
        {
            resizingBubble = edgeHit;
            resizeEdge = edge;
            hoverBubble = edgeHit;
            repaint();
            return;
        }
    }

    dragging = bubbleAt (e.position);
    if (dragging >= 0 && bubbles[(size_t) dragging].locked)
        dragging = -1;

    if (dragging < 0 && graph.contains (e.position))
    {
        inspecting = true;
        inspectPoint = e.position;

        // A plain click inspects; dragging the empty graph pans the zoomed
        // frequency axis. This works as soon as the user zooms in, no need to
        // zoom back out first.
        if (graphZoomLo > 0.0 && graphZoomHi > graphZoomLo)
        {
            panPending = true;
            panStartX = e.position.x;
            panLastX = e.position.x;
        }

        repaint();
    }
}

void SpectrumEditor::mouseDrag (const juce::MouseEvent& e)
{

    // v0.81: arrastre del nodo HP/LP (horizontal = frecuencia, vertical = Q).
    if (filterDragActive)
    {
        updateFilterFromDrag (filterDragKind, e.getPosition().toFloat());
        return;
    }    if (drawingStroke)
    {
        extendStroke (e.position);
        return;
    }

    if (resizingBubble >= 0)
    {
        if (! canEditBubblesNow()
            || ! juce::isPositiveAndBelow (resizingBubble, int (bubbles.size())))
        {
            resizingBubble = -1;
            resizeEdge = 0;
            return;
        }

        if (! dragRecorded) { checkpointBubbles(); dragRecorded = true; }

        auto& b = bubbles[size_t (resizingBubble)];
        if (resizeEdge == 1 || resizeEdge == 2)
        {
            // Horizontal edges follow the pointer and keep the centre fixed.
            const float edgeHz = hzForX (e.position.x);
            if (edgeHz > 0.0f && b.hz > 0.0f)
            {
                const float span = 2.0f * std::abs (std::log2 (edgeHz / b.hz));
                b.widthOct = juce::jlimit (0.05f, 4.0f, span);
            }
        }
        else if (resizeEdge == 3 || resizeEdge == 4)
        {
            // Vertical edges store the span in dB so it follows the level axis.
            const float y = juce::jlimit (0.0f, 1.0f,
                                          (graph.getBottom() - e.position.y) / graph.getHeight());
            const float pointerDb = topDb() - rangeDb() + y * rangeDb()
                                  - float (displayGain.getValue());
            b.heightDb = juce::jlimit (1.0f, 60.0f, 2.0f * std::abs (pointerDb - b.db));
        }

        saveBubbles();
        repaint();
        return;
    }

    if (dragging < 0)
    {
        if (panPending)
        {
            if (! panningGraph && std::abs (e.position.x - panStartX) > 4.0f)
                panningGraph = true;

            if (panningGraph)
            {
                inspecting = false;
                panGraphByPixels (e.position.x - panLastX);
                panLastX = e.position.x;
                repaint();
                return;
            }
        }

        if (inspecting) { inspectPoint = e.position; repaint(); }
        return;
    }

    if (! canEditBubblesNow())
        return;

    if (!dragRecorded) { checkpointBubbles(); dragRecorded = true; }

    auto& b = bubbles[size_t (dragging)];
    float y = juce::jlimit (0.0f, 1.0f, (graph.getBottom() - e.position.y) / graph.getHeight());
    b.hz = snapBubbleHz (hzForX (e.position.x));
    b.db = topDb() - rangeDb() + y * rangeDb() - float (displayGain.getValue());
    saveBubbles();
    repaint();
}

void SpectrumEditor::mouseUp (const juce::MouseEvent&)
{
    if (filterDragActive) // v0.81
    {
        filterDragActive = false;
        return;
    }
    if (drawingStroke)
    {
        endStroke();
        return;
    }

    dragging = -1;
    resizingBubble = -1;
    resizeEdge = 0;
    dragRecorded = false;
    inspecting = false;
    panPending = false;
    panningGraph = false;
    repaint();
}

void SpectrumEditor::mouseWheelMove (const juce::MouseEvent& e,
                                     const juce::MouseWheelDetails& wheel)
{
    // Wheel over a bubble widens or narrows its frequency span. Ctrl/Shift are
    // reserved for the graph (reset / pan), so they never resize a bubble.
    const bool graphModifier = e.mods.isCtrlDown() || e.mods.isCommandDown()
                            || e.mods.isShiftDown();
    // v0.50: rueda sobre el boton Hold = ciclar el tiempo de retencion
    // (Apagado -> 1 s -> 2 s -> 3 s -> 10 s -> Infinito) sin abrir menus.
    // v0.76 (rebuild): el ciclo es circular/infinito en ambos sentidos.
    if (peakHoldButton.isVisible() && peakHoldButton.getBoundsInParent().contains (e.position.toInt()))
    {
        const int count = hold.getNumItems();
        if (count > 0)
        {
            const int dir = wheel.deltaY >= 0.0f ? 1 : -1;
            const int cur = juce::jlimit (0, count - 1, hold.getSelectedItemIndex());
            const int nid = hold.getItemId ((cur + dir + count) % count); // v0.76: infinito entre extremos

            if (nid != hold.getSelectedId())
            {
                hold.setSelectedId (nid, juce::sendNotificationSync);
                status.setText ("Peak hold: " + hold.getText(), juce::dontSendNotification);
            }
        }

        return;
    }

    const int hit = (graphModifier || brushEnabled) ? -1 : bubbleAt (e.position);
    if (hit >= 0)
    {
        if (! canEditBubblesNow())
        {
            status.setText (scUtf8 ("Activa Edit para modificar un preset guardado"),
                            juce::dontSendNotification);
            return;
        }
        checkpointBubbles();
        auto& b = bubbles[(size_t) hit];
        const float step = (wheel.deltaY >= 0.0f ? 1.0f : -1.0f) * 0.1f;
        b.widthOct = juce::jlimit (0.05f, 4.0f, b.widthOct + step);
        saveBubbles();
        status.setText ("Ancho de burbuja: " + juce::String (b.widthOct, 2) + " octavas",
                        juce::dontSendNotification);
        repaint();
        return;
    }

    // Wheel over the spectrum graph zooms the frequency axis around the
    // pointer. Shift, a horizontal trackpad wheel or a drag on the empty graph
    // pans when zoomed; Ctrl resets.
    if (graph.contains (e.position))
    {
        if (e.mods.isCtrlDown() || e.mods.isCommandDown())
        {
            resetGraphZoom();
        }
        else if (e.mods.isShiftDown() || std::abs (wheel.deltaX) > std::abs (wheel.deltaY))
        {
            if (std::abs (wheel.deltaX) > std::abs (wheel.deltaY) * 0.5f)
                panGraphByPixels (-wheel.deltaX * graph.getWidth() * 2.0f);
            else
                panGraphZoom (wheel.deltaY >= 0.0f ? -1 : 1);
        }
        else
        {
            zoomGraphAt (wheel.deltaY >= 0.0f ? 0.82f : 1.22f, e.position.x);
        }

        repaint();
        return;
    }

    juce::Component::mouseWheelMove (e, wheel);
}

void SpectrumEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! graph.contains (e.position)) return;

    // Double-clicking while the brush is on would otherwise create a bubble in
    // the middle of a drawing; the brush owns the plot until it is switched off.
    if (brushEnabled) return;

    // v0.83: el doble clic vuelve a ser de las burbujas; la Q ya no se edita
    // en el nodo (fija en 1.0 real, Ajustes > Monitor) y las frecuencias
    // escritas viven en el panel Filtros….

    // Double-click on an existing label edits its name and frequency span.
    if (const int hit = bubbleAt (e.position); hit >= 0)
    {
        promptBubbleEdit (hit);
        return;
    }

    // Anywhere else inside the graph creates a new bubble. The old build only
    // reacted over the body of a drawn bar, which made the feature feel gone.
    if (! canEditBubblesNow())
    {
        status.setText (scUtf8 ("Activa Edit para modificar un preset guardado"),
                        juce::dontSendNotification);
        return;
    }

    const float hz = hzForX (e.position.x);
    const float y = juce::jlimit (0.0f, 1.0f, (graph.getBottom() - e.position.y) / graph.getHeight());
    const float db = topDb() - rangeDb() + y * rangeDb() - float (displayGain.getValue());

    checkpointBubbles();
    const auto name = newBubbleElement();
    bubbles.push_back ({ genre.getText(), name, name, hz, db, 0.5f, 0 });
    saveBubbles();
    status.setText ("Burbuja creada: " + juce::String (int (std::round (hz))) + " Hz, "
                    + juce::String (db, 1) + " dB", juce::dontSendNotification);
    repaint();
}

float SpectrumEditor::snapBubbleHz (float hz) const
{
    const int mode = static_cast<int> (processor.getUiSetting ("bubbleSnap", 0));
    if (mode <= 0 || ! (hz > 0.0f))
        return hz;
    if (mode == 4)
    {
        const double k = std::round (12.0 * std::log2 (hz / 440.0));
        return (float) (440.0 * std::pow (2.0, k / 12.0));
    }
    // Misma rejilla que el banco: 20 kHz es un centro de banda.
    const double N = mode == 1 ? 3.0 : mode == 2 ? 6.0 : 12.0;
    const double k = std::round (std::log2 (hz / 20000.0) * N);
    return (float) (20000.0 * std::pow (2.0, k / N));
}

void SpectrumEditor::generateBubblesFromDelta()
{
    if (! canEditBubblesNow())
    {
        status.setText (scUtf8 ("Activa Edit para modificar un preset guardado"), juce::dontSendNotification);
        return;
    }
    if (! processor.hasLoadedReference())
    {
        status.setText ("Carga una referencia para generar burbujas desde la delta", juce::dontSendNotification);
        return;
    }

    int count = 0, first = 0;
    float divisions = 6.0f;
    getBandLayout (count, first, divisions);
    count = juce::jmin (count, int (bandSmoothed.size()), int (referenceBandSmoothed.size()));
    const bool useRtaCentres = shouldUseRta() && ! rtaLive.getBandCentersHz().empty();
    const float tilt = tiltSlope();

    struct Candidate { float delta, hz, refDb, widthOct; };
    std::vector<Candidate> cands;
    for (int i = 0; i < count; ++i)
    {
        float low = 0.0f, high = 0.0f, hz = 0.0f;
        if (useRtaCentres && i < int (rtaLive.getBandCentersHz().size()))
        {
            hz = rtaLive.getBandCentersHz()[(size_t) i];
        }
        else
        {
            getBandEdges (i, count, first, divisions, low, high);
            hz = std::sqrt (low * high);
        }
        const float mixDb = bandSmoothed[(size_t) i];
        const float refDb = referenceBandSmoothed[(size_t) i];
        if (! (hz > 0.0f) || mixDb <= -100.0f || refDb <= -100.0f)
            continue;
        cands.push_back ({ mixDb - refDb, hz, refDb + tilt * std::log2 (hz / 1000.0f), 1.0f / divisions });
    }

    std::sort (cands.begin(), cands.end(), [] (const Candidate& a, const Candidate& b)
               { return std::abs (a.delta) > std::abs (b.delta); });

    checkpointBubbles();
    int made = 0;
    for (const auto& c : cands)
    {
        if (made >= 8 || std::abs (c.delta) < 2.0f)
            break;
        Bubble b;
        b.genre = genre.getText();
        b.element = "Delta";
        b.name = "Delta " + juce::String (int (std::round (c.hz))) + " Hz";
        b.hz = c.hz;
        b.db = c.refDb - float (displayGain.getValue());
        b.widthOct = juce::jlimit (0.05f, 4.0f, c.widthOct);
        bubbles.push_back (b);
        ++made;
    }

    if (made == 0)
    {
        status.setText ("Sin diferencias de 2 dB o mas para generar burbujas", juce::dontSendNotification);
        return;
    }
    saveBubbles();
    status.setText (juce::String (made) + " burbujas generadas desde la delta (nivel de la referencia)",
                    juce::dontSendNotification);
    repaint();
}

void SpectrumEditor::handleBandMenu (int id)
{
    if (id == 18070)
    {
        const bool on = ! static_cast<bool> (processor.getUiSetting ("rtaRms", false));
        processor.setUiSetting ("rtaRms", on);
        processor.setUiSetting ("rmsTrue", false);
        rtaConfigSignature = -1;
        status.setText (on ? "Nivel principal: RMS (+3,01 dB)" : "Nivel principal: pico", juce::dontSendNotification);
        repaint();
        return;
    }
    if (id == 18074)
    {
        const bool on = ! static_cast<bool> (processor.getUiSetting ("rmsTrue", false));
        processor.setUiSetting ("rmsTrue", on);
        if (on)
            processor.setUiSetting ("rtaRms", true);
        rtaConfigSignature = -1;
        status.setText (on ? "Nivel principal: RMS verdadero (sin +3,01 dB)" : "RMS verdadero desactivado", juce::dontSendNotification);
        repaint();
        return;
    }
    if (id >= 18071 && id <= 18073)
    {
        processor.setUiSetting ("rmsWinIdx", id - 18071);
        rtaConfigSignature = -1;
        status.setText ("Ventana RMS actualizada", juce::dontSendNotification);
        repaint();
        return;
    }
    if (id == 18001)
    {
        const bool on = ! static_cast<bool> (processor.getUiSetting ("bandNorm", false));
        processor.setUiSetting ("bandNorm", on);
        status.setText (on ? "Normalizacion por ancho: activa" : "Normalizacion por ancho: desactivada",
                        juce::dontSendNotification);
        repaint();
        return;
    }
    if (id >= 18010 && id <= 18014)
    {
        processor.setUiSetting ("bubbleSnap", id - 18010);
        status.setText ("Snap de burbujas actualizado", juce::dontSendNotification);
        return;
    }
    if (id == 18020 || id == 18021)
    {
        if (! canEditBubblesNow())
        {
            status.setText (scUtf8 ("Activa Edit para modificar un preset guardado"), juce::dontSendNotification);
            return;
        }
        checkpointBubbles();
        for (auto& b : bubbles)
            b.locked = (id == 18020);
        saveBubbles();
        status.setText (id == 18020 ? "Burbujas bloqueadas" : "Burbujas desbloqueadas", juce::dontSendNotification);
        repaint();
        return;
    }
    if (id == 18030)
    {
        auto* dialog = new juce::AlertWindow ("Notas del preset",
                                              scUtf8 ("Texto libre dentro del preset. Se conserva al guardar el preset."),
                                              juce::MessageBoxIconType::NoIcon);
        dialog->addTextEditor ("notes", processor.preset.getProperty ("notes", juce::String()).toString(), "Notas");
        dialog->addButton ("Guardar", 1, juce::KeyPress (juce::KeyPress::returnKey));
        dialog->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<SpectrumEditor> safe (this);
        juce::Component::SafePointer<juce::AlertWindow> safeDialog (dialog);
        dialog->enterModalState (true, juce::ModalCallbackFunction::create (
            [safe, safeDialog] (int result)
        {
            if (result != 1 || safe == nullptr || safeDialog == nullptr)
                return;
            safe->processor.preset.setProperty ("notes", safeDialog->getTextEditorContents ("notes"), nullptr);
            safe->status.setText ("Notas guardadas en el preset", juce::dontSendNotification);
        }), true);
        return;
    }
    if (id == 18050)
    {
        generateBubblesFromDelta();
        return;
    }
    if (id == 18060)
    {
        const bool on = ! static_cast<bool> (processor.getUiSetting ("bandShade", false));
        processor.setUiSetting ("bandShade", on);
        shadeReset = true;
        status.setText (on ? "Sombra de maximo y minimo: activa" : "Sombra de maximo y minimo: desactivada",
                        juce::dontSendNotification);
        repaint();
        return;
    }
    if (id == 18080) // v0.77: hilos sobre las barras (solo estilo Barras)
    {
        const bool on = ! static_cast<bool> (processor.getUiSetting ("barThreads", false));
        processor.setUiSetting ("barThreads", on);
        status.setText (on ? scUtf8 ("Líneas sobre las barras: activas") : scUtf8 ("Líneas sobre las barras: desactivadas"),
                        juce::dontSendNotification);
        repaint();
        return;
    }
    if (id == 18040)
    {
        const auto now = juce::Time::getCurrentTime();
        const int snapMode = static_cast<int> (processor.getUiSetting ("bubbleSnap", 0));
        const char* snapNames[] = { "sin snap", "1/3 oct", "1/6 oct", "1/12 oct", "nota" };
        const float dr = processor.vizDrDb.load();
        juce::String md;
        md << "# Reporte Ultimate Reference\n\n";
        md << "Generado: " << now.toString (true, true) << "\n\n";
        md << "## Medidas en vivo\n\n| Medida | Valor |\n|---|---|\n";
        md << "| Pico L (dBFS) | " << juce::String (processor.vizPeakL.load(), 2) << " |\n";
        md << "| Pico R (dBFS) | " << juce::String (processor.vizPeakR.load(), 2) << " |\n";
        md << "| RMS (dB) | " << juce::String (processor.vizRmsDb.load(), 2) << " |\n";
        md << "| Correlacion | " << juce::String (processor.vizCorr.load(), 3) << " |\n";
        md << "| DR (dB) | " << (dr > -99.0f ? juce::String (dr, 1) : juce::String ("--")) << " |\n\n";
        md << "## Ajustes de bandas\n\n";
        md << "- Normalizacion por ancho: " << (static_cast<bool> (processor.getUiSetting ("bandNorm", false)) ? "si" : "no") << "\n";
        md << "- RMS verdadero (sin +3,01 dB): " << (static_cast<bool> (processor.getUiSetting ("rmsTrue", false)) ? "si" : "no") << "\n";
        md << "- Snap de burbujas: " << snapNames[juce::jlimit (0, 4, snapMode)] << "\n\n";
        md << "## Burbujas (" << juce::String ((int) bubbles.size()) << ")\n\n";
        md << "| Nombre | Hz | dB | Ancho (oct) | Bloqueada |\n|---|---|---|---|---|\n";
        for (const auto& b : bubbles)
            md << "| " << b.name << " | " << juce::String (b.hz, 1) << " | " << juce::String (b.db, 1)
               << " | " << juce::String (b.widthOct, 2) << " | " << (b.locked ? "si" : "no") << " |\n";
        md << "\n## Notas\n\n" << processor.preset.getProperty ("notes", juce::String()).toString() << "\n";
        const auto file = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                              .getChildFile ("UltimateReference_reporte_" + now.formatted ("%Y%m%d_%H%M%S") + ".md");
        if (file.replaceWithText (md))
            status.setText ("Reporte guardado: " + file.getFullPathName(), juce::dontSendNotification);
        else
            status.setText ("No se pudo guardar el reporte", juce::dontSendNotification);
        return;
    }
}

bool SpectrumEditor::keyPressed (const juce::KeyPress& k)
{
    // Digits 1-9 and 0 isolate one of the ten fixed bands while the editor has
    // keyboard focus. Escape leaves solo mode, then exits the graph view.
    if (auto* focused = juce::Component::getCurrentlyFocusedComponent())
        if (isParentOf (focused) && dynamic_cast<juce::TextEditor*> (focused) != nullptr)
            return false;

    const auto mods = k.getModifiers();

    // Alt + 1..8 activates a reference slot; the plain 1-0 digits stay
    // reserved for band solo.
    if (mods.isAltDown() && ! mods.isCommandDown() && ! mods.isCtrlDown())
    {
        const int slotCode = k.getKeyCode();
        int slot = -1;
        if (slotCode >= '1' && slotCode <= '8')
            slot = slotCode - '1';
        else if (slotCode >= juce::KeyPress::numberPad1 && slotCode <= juce::KeyPress::numberPad8)
            slot = slotCode - juce::KeyPress::numberPad1;

        if (slot >= 0)
        {
            activateReferenceSlot (slot);
            return true;
        }
    }

    if (! mods.isCommandDown() && ! mods.isCtrlDown() && ! mods.isAltDown())
    {
        if (k.getKeyCode() == 'B')
        {
            setBrushEnabled (! brushEnabled);
            return true;
        }

        const int code = k.getKeyCode();
        int index = -1;

        if (code >= '1' && code <= '9')
            index = code - '1';
        else if (code == '0')
            index = 9;
        else if (code >= juce::KeyPress::numberPad1 && code <= juce::KeyPress::numberPad9)
            index = code - juce::KeyPress::numberPad1;
        else if (code == juce::KeyPress::numberPad0)
            index = 9;

        // A1: Shift+digits never trigger band solo (Shift+1..5 is reserved
        // for cue jumps in the reference waveform).
        if (index >= 0 && ! mods.isShiftDown())
        {
            soloFromKeyboard = true; // v0.84: activado con 1-9 -> sin el dibujo grande de la curva
            setSoloBand (index, true);
            return true;
        }
    }

    // Burbujas: Ctrl+C copia la de debajo del cursor, Ctrl+V pega en el cursor,
    // Ctrl+D duplica un tercio de octava mas arriba, y L bloquea o desbloquea.
    {
        const int code = k.getKeyCode();
        const bool cmd = mods.isCommandDown() || mods.isCtrlDown();
        const bool validHover = juce::isPositiveAndBelow (hoverBubble, int (bubbles.size()));
        if (cmd && ! mods.isAltDown() && (code == 'c' || code == 'C'))
        {
            if (validHover)
            {
                bubbleClipboard = { bubbles[(size_t) hoverBubble] };
                status.setText ("Burbuja copiada", juce::dontSendNotification);
            }
            return true;
        }
        if (cmd && ! mods.isAltDown() && (code == 'v' || code == 'V'))
        {
            if (bubbleClipboard.empty())
                return true;
            if (! canEditBubblesNow())
            {
                status.setText (scUtf8 ("Activa Edit para modificar un preset guardado"), juce::dontSendNotification);
                return true;
            }
            checkpointBubbles();
            const bool atCursor = graph.contains (lastGraphPos);
            for (auto b : bubbleClipboard)
            {
                b.hz = atCursor ? snapBubbleHz (hzForX (lastGraphPos.x)) : b.hz * 1.1892f;
                b.locked = false;
                bubbles.push_back (b);
            }
            saveBubbles();
            status.setText ("Burbuja pegada", juce::dontSendNotification);
            repaint();
            return true;
        }
        if (cmd && ! mods.isAltDown() && (code == 'd' || code == 'D') && validHover)
        {
            if (! canEditBubblesNow())
            {
                status.setText (scUtf8 ("Activa Edit para modificar un preset guardado"), juce::dontSendNotification);
                return true;
            }
            checkpointBubbles();
            auto copy = bubbles[(size_t) hoverBubble];
            copy.hz *= 1.1892f;
            copy.locked = false;
            bubbles.push_back (copy);
            saveBubbles();
            status.setText ("Burbuja duplicada", juce::dontSendNotification);
            repaint();
            return true;
        }
        if (! cmd && ! mods.isAltDown() && (code == 'l' || code == 'L') && validHover)
        {
            if (! canEditBubblesNow())
            {
                status.setText (scUtf8 ("Activa Edit para modificar un preset guardado"), juce::dontSendNotification);
                return true;
            }
            checkpointBubbles();
            bubbles[(size_t) hoverBubble].locked = ! bubbles[(size_t) hoverBubble].locked;
            saveBubbles();
            status.setText (bubbles[(size_t) hoverBubble].locked ? "Burbuja bloqueada" : "Burbuja desbloqueada",
                            juce::dontSendNotification);
            repaint();
            return true;
        }
    }

    if (k == juce::KeyPress::escapeKey)
    {
        if (processor.bandAuditionMode() != 0)
        {
            setSoloBand (-1, false);
            return true;
        }
        if (brushEnabled)
        {
            setBrushEnabled (false);
            return true;
        }
    }

    return false;
}

void SpectrumEditor::visibilityChanged()
{
    if (isVisible())
        grabKeyboardFocus();
}

void SpectrumEditor::updateUndoButtons()
{
    undoButton.setEnabled (!undoHistory.empty());
    redoButton.setEnabled (!redoHistory.empty());
}

void SpectrumEditor::checkpointBubbles()
{
    if (undoHistory.size() >= 100) undoHistory.erase (undoHistory.begin());
    undoHistory.push_back ({ bubbles, strokes });
    redoHistory.clear();
    updateUndoButtons();
}

void SpectrumEditor::undoBubbles()
{
    if (undoHistory.empty()) return;
    if (! canEditSavedPreset())
    {
        status.setText (scUtf8 ("Activa Edit para modificar un preset guardado"),
                        juce::dontSendNotification);
        return;
    }
    redoHistory.push_back ({ bubbles, strokes });
    bubbles = std::move (undoHistory.back().bubbles);
    strokes = std::move (undoHistory.back().strokes);
    undoHistory.pop_back();
    dragging = -1;
    saveBubbles();
    saveStrokes();
    updateUndoButtons();
    repaint();
}

void SpectrumEditor::redoBubbles()
{
    if (redoHistory.empty()) return;
    if (! canEditSavedPreset())
    {
        status.setText (scUtf8 ("Activa Edit para modificar un preset guardado"),
                        juce::dontSendNotification);
        return;
    }
    undoHistory.push_back ({ bubbles, strokes });
    bubbles = std::move (redoHistory.back().bubbles);
    strokes = std::move (redoHistory.back().strokes);
    redoHistory.pop_back();
    dragging = -1;
    saveBubbles();
    saveStrokes();
    updateUndoButtons();
    repaint();
}

void SpectrumEditor::saveBubbles()
{
    // Preserve the Stroke children: bubbles and brush marks share the same
    // Preset tree and are saved independently.
    for (int i = processor.preset.getNumChildren(); --i >= 0;)
        if (processor.preset.getChild (i).hasType ("Bubble"))
            processor.preset.removeChild (i, nullptr);

    for (auto& b : bubbles)
    {
        juce::ValueTree n ("Bubble");
        n.setProperty ("genre", b.genre, nullptr);
        n.setProperty ("element", b.element, nullptr);
        n.setProperty ("name", b.name, nullptr);
        n.setProperty ("hz", b.hz, nullptr);
        n.setProperty ("db", b.db, nullptr);
        n.setProperty ("widthOct", b.widthOct, nullptr);
        n.setProperty ("colour", int (b.colour), nullptr);
        n.setProperty ("heightDb", b.heightDb, nullptr);
        n.setProperty ("locked", b.locked, nullptr);
        processor.preset.addChild (n, -1, nullptr);
    }
}

void SpectrumEditor::loadBubbles()
{
    bubbles.clear();
    for (auto n : processor.preset)
    {
        if (! n.hasType ("Bubble"))
            continue;

        const float stored = n.hasProperty ("widthOct") ? float (n["widthOct"]) : 0.5f;
        const float width = juce::jlimit (0.05f, 4.0f, stored > 0.0f ? stored : 0.5f);
        // Older presets do not store heightDb: 0 keeps the historical 34 px
        // label, so their layout is unchanged.
        const float storedHeight = n.hasProperty ("heightDb") ? float (n["heightDb"]) : 0.0f;
        const float heightDb = storedHeight > 0.0f ? juce::jlimit (0.0f, 60.0f, storedHeight)
                                                  : 0.0f;
        const auto name = n["name"].toString();
        auto elementName = n["element"].toString().trim();
        if (elementName.isEmpty())
            elementName = bubbleElementName (name);
        bubbles.push_back ({n["genre"].toString(), elementName, name,
                            float (n["hz"]), float (n["db"]), width,
                            juce::uint32 (int (n.getProperty ("colour", 0))),
                            heightDb, static_cast<bool> (n.getProperty ("locked", false))});
    }
}

void SpectrumEditor::reportPresetResult (const juce::Result& result)
{
    if (result.failed())
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Presets personales", result.getErrorMessage());
}

void SpectrumEditor::refreshCustomPresets (int selection)
{
    songs.clear (juce::dontSendNotification);
    songs.addItem ("Sin preset", 1);
    for (int i = 0; i < int (songPresets.size()); ++i)
    {
        const auto& sp = songPresets[size_t (i)];
        songs.addItem (sp.name + (sp.genre.isNotEmpty() ? "  [" + sp.genre + "]" : juce::String()),
                       i + 2);
    }
    for (int i = 0; i < customPresets.size(); ++i)
    {
        const auto star = customPresets.isFavoriteAt (i)
                        ? juce::String::fromUTF8 ("\xE2\x98\x85 ")
                        : juce::String();
        songs.addItem (star + customPresets.get (i)["name"].toString()
                            + "  [" + customPresets.genreAt (i) + "]",
                       10000 + i);
    }
    if (songs.indexOfItemId (selection) >= 0)
        songs.setSelectedId (selection, juce::dontSendNotification);
    else if (songs.indexOfItemId (songs.getSelectedId()) < 0)
        songs.setSelectedId (1, juce::dontSendNotification);
    updateFavoriteButton();
}

void SpectrumEditor::syncCustomPresetsFromDisk()
{
    // Built-in songs live in Presets\<Genero> and can be moved
    // between genre folders from Explorer just like personal presets.
    syncBuiltinPresetFiles();

    const int oldId = songs.getSelectedId();
    juce::String selectedName;
    if (oldId >= 10000 && juce::isPositiveAndBelow (oldId - 10000, customPresets.size()))
        selectedName = customPresets.get (oldId - 10000).getProperty ("name").toString();

    if (! customLibraryReady)
    {
        const auto result = customPresets.load();
        if (result.failed())
            return;
        customLibraryReady = true;
        refreshCustomPresets (oldId);
        repaint();
        return;
    }

    if (! customPresets.refreshIfChanged())
        return;

    // The folder changed on disk (files moved between genre folders, edited,
    // added or removed). Keep the selected preset pointing at the same entry
    // by name instead of relying on its old index.
    int newId = oldId;
    if (oldId >= 10000)
    {
        const int found = selectedName.isNotEmpty() ? customPresets.indexOfName (selectedName) : -1;
        newId = found >= 0 ? 10000 + found : 1;
    }
    refreshCustomPresets (newId);
    if (newId != oldId)
        processor.setUiSetting ("songs", newId);
    repaint();
}

namespace
{
    juce::String computeFolderSignature (const juce::File& dir, const juce::String& extension)
    {
        struct Item { juce::String path; juce::int64 size = 0; juce::int64 mtime = 0; };
        std::vector<Item> items;

        auto collect = [&items, &extension] (const juce::File& d)
        {
            const auto files = d.findChildFiles (juce::File::findFiles, false,
                                                 juce::String ("*") + extension);
            for (const auto& f : files)
            {
                if (f.isHidden() || f.getFileName().startsWith ("."))
                    continue;
                items.push_back ({ f.getFullPathName(), f.getSize(),
                                   f.getLastModificationTime().toMilliseconds() });
            }
        };

        if (dir.isDirectory())
        {
            collect (dir);
            for (const auto& sub : dir.findChildFiles (juce::File::findDirectories, false))
                if (! sub.isHidden() && ! sub.getFileName().startsWith ("."))
                    collect (sub);
        }

        std::sort (items.begin(), items.end(), [] (const Item& a, const Item& b)
        {
            return a.path.compareIgnoreCase (b.path) < 0;
        });

        juce::String out;
        for (const auto& i : items)
            out << i.path << '|' << i.size << '|' << i.mtime << '\n';
        return out;
    }

    juce::File uniquePresetFile (const juce::File& dir, const juce::String& baseName,
                                 const juce::File& except = {})
    {
        const auto cleanBase = baseName.isEmpty() ? juce::String ("Preset") : baseName;
        for (int n = 1; n < 100000; ++n)
        {
            const auto suffix = n == 1 ? juce::String() : " (" + juce::String (n) + ")";
            const auto candidate = dir.getChildFile (cleanBase + suffix + CustomPresets::presetExtension);
            if (candidate == except || ! candidate.exists())
                return candidate;
        }
        return dir.getChildFile (cleanBase + " (" + juce::String (juce::Time::currentTimeMillis())
                                 + ")" + CustomPresets::presetExtension);
    }

    bool writePresetTree (const juce::File& target, const juce::ValueTree& preset)
    {
        if (target.getParentDirectory().createDirectory().failed())
            return false;
        auto xml = preset.createXml();
        if (xml == nullptr)
            return false;
        return target.replaceWithText (xml->toString());
    }
}

juce::File SpectrumEditor::builtinPresetsFolder() const
{
    // Built-ins are exported into the root genre folders next to the
    // personal presets; the builtinIndex mark tells them apart.
    return customPresets.getFolder();
}

juce::ValueTree SpectrumEditor::makeBuiltinPresetFile (const SongPreset& song, int index,
                                                       const juce::String& genre,
                                                       const juce::String& artist)
{
    const auto cleanGenre = CustomPresets::normalizeGenre (genre);
    juce::ValueTree v ("UserPreset");
    v.setProperty ("name", song.name, nullptr);
    v.setProperty ("artist", CustomPresets::normalizeArtist (artist), nullptr);
    v.setProperty ("genre", cleanGenre, nullptr);
    v.setProperty ("favorite", false, nullptr);
    v.setProperty ("order", index, nullptr);
    v.setProperty ("builtin", true, nullptr);
    v.setProperty ("builtinIndex", index, nullptr);
    v.setProperty ("builtinType", song.type, nullptr);

    juce::ValueTree content ("PresetContent");
    content.setProperty ("builtin", true, nullptr);
    content.setProperty ("builtinType", song.type, nullptr);
    content.setProperty ("baseSong", 1, nullptr);
    content.setProperty ("bubbleGain", 0.0, nullptr);
    content.setProperty ("genre", 1, nullptr);
    content.setProperty ("element", 1, nullptr);
    content.setProperty ("anchor", 3, nullptr);
    // The archived marks below keep the original transcribed Reffrey levels.
    // The projection onto Ultimate Reference's RTA scale is applied when the
    // built-in reference is drawn, so the original source data stays intact.
    content.setProperty ("referenceSource", "Reffrey", nullptr);
    content.setProperty ("anchorHz", 1000.0, nullptr);
    content.setProperty ("reffreySuggestedCompensationDbPerOct", 4.5, nullptr);
    content.setProperty ("reffreyAdaptDefault", kPresetAdaptDefault, nullptr);

    juce::ValueTree preset ("Preset");
    for (const auto& m : song.marks)
    {
        const auto low = juce::jmax (1.0f, m.low);
        const auto high = juce::jmax (low, m.high);
        const double hz = std::sqrt (double (low) * double (high));
        const float widthOct = juce::jlimit (0.05f, 4.0f,
                                             float (std::log2 (double (high) / double (low))));
        juce::ValueTree b ("Bubble");
        b.setProperty ("genre", "General", nullptr);
        b.setProperty ("element", markElementName (m), nullptr);
        b.setProperty ("name", m.name, nullptr);
        b.setProperty ("hz", hz, nullptr);
        b.setProperty ("db", double (m.db), nullptr);
        b.setProperty ("widthOct", double (widthOct), nullptr);
        b.setProperty ("colour", 0, nullptr);
        b.setProperty ("heightDb", 0.0, nullptr);
        b.setProperty ("lowHz", double (m.low), nullptr);
        b.setProperty ("highHz", double (m.high), nullptr);
        preset.addChild (b, -1, nullptr);
    }
    content.addChild (preset, -1, nullptr);
    v.addChild (content, -1, nullptr);
    return v;
}

void SpectrumEditor::syncBuiltinPresetFiles (bool forceRescan)
{
    if (songPresets.empty())
        return;

    const auto root = builtinPresetsFolder();
    root.createDirectory();

    // One-time migration: older builds exported the built-ins into the
    // reserved Presets\Canciones integradas folder. They now live in the root
    // genre folders, so move any leftovers and drop the empty reserved tree.
    // Files the user put there by hand (not built-in marked) stay untouched.
    const auto legacy = customPresets.getBuiltinFolder();
    if (legacy.isDirectory())
    {
        const auto leftovers = legacy.findChildFiles (juce::File::findFiles, true,
                                                      juce::String ("*") + CustomPresets::presetExtension);
        for (const auto& f : leftovers)
        {
            auto xml = juce::XmlDocument::parse (f);
            auto v = xml != nullptr ? juce::ValueTree::fromXml (*xml) : juce::ValueTree();
            if (! v.isValid() || ! v.hasType ("UserPreset")
                || (! bool (v.getProperty ("builtin", false)) && ! v.hasProperty ("builtinIndex")))
                continue;
            const auto parent = f.getParentDirectory();
            const auto destDir = (parent == legacy) ? root : root.getChildFile (parent.getFileName());
            if (destDir.createDirectory().failed())
                continue;
            auto target = destDir.getChildFile (f.getFileName());
            if (target.existsAsFile())
                target = uniquePresetFile (destDir, f.getFileNameWithoutExtension());
            f.moveFileTo (target);
        }
        if (legacy.findChildFiles (juce::File::findFiles, true,
                                   juce::String ("*") + CustomPresets::presetExtension).isEmpty())
            legacy.deleteRecursively();
    }

    const auto sig = computeFolderSignature (root, CustomPresets::presetExtension);
    if (! forceRescan && sig == builtinPresetSignature)
        return;
    builtinPresetSignature = sig;

    struct FoundBuiltin { juce::File file; juce::String genre; int index = -1; };
    std::vector<FoundBuiltin> found;
    auto scanDir = [&found, this] (const juce::File& dir, const juce::String& genre)
    {
        for (const auto& f : dir.findChildFiles (juce::File::findFiles, false,
                                                 juce::String ("*") + CustomPresets::presetExtension))
        {
            if (f.isHidden() || f.getFileName().startsWith ("."))
                continue;
            auto xml = juce::XmlDocument::parse (f);
            if (xml == nullptr || ! xml->hasTagName ("UserPreset"))
                continue;
            auto v = juce::ValueTree::fromXml (*xml);
            if (! v.isValid() || ! v.hasType ("UserPreset"))
                continue;
            if (! bool (v.getProperty ("builtin", false)) && ! v.hasProperty ("builtinIndex"))
                continue;
            const int idx = int (v.getProperty ("builtinIndex", -1));
            if (juce::isPositiveAndBelow (idx, int (songPresets.size())))
                found.push_back ({ f, CustomPresets::normalizeGenre (genre), idx });
        }
    };

    scanDir (root, {});
    for (const auto& sub : root.findChildFiles (juce::File::findDirectories, false))
    {
        if (sub.isHidden() || sub.getFileName().startsWith ("."))
            continue;
        scanDir (sub, sub.getFileName());
    }

    std::sort (found.begin(), found.end(), [] (const FoundBuiltin& a, const FoundBuiltin& b)
    {
        return a.file.getFullPathName().compareIgnoreCase (b.file.getFullPathName()) < 0;
    });

    // One file per built-in; if duplicate copies exist prefer the one in the
    // folder matching the song's current genre.
    std::vector<int> chosen (songPresets.size(), -1);
    for (int k = 0; k < int (found.size()); ++k)
    {
        const int idx = found[(size_t) k].index;
        if (chosen[(size_t) idx] < 0)
        {
            chosen[(size_t) idx] = k;
            continue;
        }
        const auto currentGenre = CustomPresets::normalizeGenre (songPresets[(size_t) idx].genre);
        const auto& previous = found[(size_t) chosen[(size_t) idx]];
        if (found[(size_t) k].genre == currentGenre && previous.genre != currentGenre)
            chosen[(size_t) idx] = k;
    }

    bool changed = false;
    for (int i = 0; i < int (songPresets.size()); ++i)
    {
        auto& song = songPresets[(size_t) i];
        if (juce::isPositiveAndBelow (chosen[(size_t) i], int (found.size())))
        {
            const auto& item = found[(size_t) chosen[(size_t) i]];
            if (song.genre != item.genre)
            {
                song.genre = item.genre;
                processor.setUiSetting (juce::Identifier ("songGenre" + juce::String (i)), song.genre);
                changed = true;
            }
            continue;
        }

        const auto genre = CustomPresets::normalizeGenre (song.genre);
        const auto dir = root.getChildFile (genre);
        if (dir.createDirectory().failed())
            continue;
        const auto target = uniquePresetFile (dir, CustomPresets::sanitizeFileName (song.name));
        const auto tree = makeBuiltinPresetFile (song, i, genre, "Integrada");
        if (writePresetTree (target, tree))
            changed = true;
    }

    // Short readme next to the folders (not part of the library itself).
    const auto readme = customPresets.getFolder().getChildFile ("LEEME.txt");
    const juce::String readmeText = scUtf8 (
        "ULTIMATE REFERENCE - CARPETA LOCAL DE PRESETS\n"
        "==========================================\n\n"
        "Cada preset es un archivo .scpreset. La carpeta que lo contiene define\n"
        "su genero:\n"
        "  Presets\\<Genero>\\Mi preset.scpreset  -> genero \"<Genero>\"\n"
        "Mover el archivo a otra carpeta de genero lo recategoriza automaticamente\n"
        "(tanto presets personales como canciones integradas).\n\n"
        "Las carpetas de genero de la raiz de Presets mezclan tus presets\n"
        "personales y las canciones integradas; el plugin los muestra cada cosa\n"
        "en su seccion del menu. Las integradas se reconocen solas y puedes\n"
        "abrir, copiar o mover los archivos igual que los personales.\n\n"
        "Referencias Reffrey: los archivos integrados guardan los niveles originales\n"
        "transcritos de las capturas. El plugin los adapta solo al dibujarlos en la\n"
        "escala del RTA de Ultimate Reference (compensacion de pendiente anclada en\n"
        "1 kHz; por defecto +4,5 dB/oct, ajustable en \"Refs Reffrey\"). Esto no cambia\n"
        "la medicion ni el audio.\n\n"
        "Tambien puedes abrir esta carpeta desde el plugin: boton \"...\" del\n"
        "preset > \"Abrir carpeta de presets (todos)\" o \"Abrir carpeta de canciones\n"
        "integradas\".\n\n"
        "No borres .migrated_from_xml: evita reimportar el antiguo UserPresets.xml.\n");
    if (! readme.existsAsFile() || readme.loadFileAsString() != readmeText)
        readme.replaceWithText (readmeText);

    builtinPresetSignature = computeFolderSignature (root, CustomPresets::presetExtension);
    if (changed)
    {
        refreshCustomPresets (songs.getSelectedId());
        repaint();
    }
}

void SpectrumEditor::setBuiltinSongGenre (int songIndex, const juce::String& genre)
{
    if (! juce::isPositiveAndBelow (songIndex, int (songPresets.size())))
        return;

    syncBuiltinPresetFiles();

    const auto newGenre = CustomPresets::normalizeGenre (genre);
    const auto oldGenre = CustomPresets::normalizeGenre (songPresets[(size_t) songIndex].genre);
    const auto root = builtinPresetsFolder();

    // Locate the exported file for this built-in, preferring the folder that
    // matches its current genre if there are duplicated copies.
    juce::File current;
    auto consider = [&current] (const juce::File& candidate, bool preferred)
    {
        if (candidate.existsAsFile() && (preferred || ! current.existsAsFile()))
            current = candidate;
    };
    auto scan = [&] (const juce::File& dir, const juce::String& folderGenre)
    {
        const bool preferred = CustomPresets::normalizeGenre (folderGenre) == oldGenre;
        for (const auto& f : dir.findChildFiles (juce::File::findFiles, false,
                                                 juce::String ("*") + CustomPresets::presetExtension))
        {
            if (f.isHidden() || f.getFileName().startsWith ("."))
                continue;
            auto xml = juce::XmlDocument::parse (f);
            if (xml == nullptr || ! xml->hasTagName ("UserPreset"))
                continue;
            auto v = juce::ValueTree::fromXml (*xml);
            if (v.isValid() && int (v.getProperty ("builtinIndex", -1)) == songIndex)
                consider (f, preferred);
        }
    };
    scan (root, {});
    for (const auto& sub : root.findChildFiles (juce::File::findDirectories, false))
    {
        if (sub.isHidden() || sub.getFileName().startsWith ("."))
            continue;
        scan (sub, sub.getFileName());
    }

    const auto newDir = root.getChildFile (newGenre);
    if (newDir.createDirectory().failed())
        return;

    juce::File target = current.existsAsFile()
                            ? newDir.getChildFile (current.getFileName())
                            : uniquePresetFile (newDir, CustomPresets::sanitizeFileName (songPresets[(size_t) songIndex].name));
    if (target != current && target.existsAsFile())
        target = uniquePresetFile (newDir, target.getFileNameWithoutExtension());

    if (current.existsAsFile())
    {
        auto xml = juce::XmlDocument::parse (current);
        auto v = xml != nullptr ? juce::ValueTree::fromXml (*xml) : juce::ValueTree();
        if (v.isValid() && v.hasType ("UserPreset"))
        {
            v.setProperty ("genre", newGenre, nullptr);
            if (target == current)
            {
                writePresetTree (current, v);
            }
            else if (! writePresetTree (target, v) || ! current.deleteFile())
            {
                if (target != current) target.deleteFile();
                return;
            }
        }
        else if (target != current)
        {
            if (! current.moveFileTo (target))
                return;
        }
    }
    else
    {
        const auto tree = makeBuiltinPresetFile (songPresets[(size_t) songIndex], songIndex,
                                                 newGenre, "Integrada");
        writePresetTree (target, tree);
    }

    songPresets[(size_t) songIndex].genre = newGenre;
    processor.setUiSetting (juce::Identifier ("songGenre" + juce::String (songIndex)), newGenre);
    syncBuiltinPresetFiles (true);
    refreshCustomPresets (songs.getSelectedId());
    repaint();
}

// Builds the folder-style drop-down: favourites first, then one submenu per
// genre, plus the built-in song presets. Item IDs match the flat combo list so
// the selection and the previous/next buttons stay in sync.
void SpectrumEditor::buildPresetFolderMenu (juce::PopupMenu& menu)
{
    // Refresh from disk right before building the folders so moving a preset
    // file to another genre folder is reflected immediately.
    syncCustomPresetsFromDisk();
    const int selected = songs.getSelectedId();

    auto addEntry = [&] (juce::PopupMenu& target, int id, const juce::String& text, bool favourite)
    {
        const auto prefix = favourite ? juce::String::fromUTF8 ("\xE2\x98\x85 ") : juce::String();
        target.addItem (id, prefix + text, true, id == selected);
    };

    if (customPresets.size() > 0)
    {
        menu.addSectionHeader (scUtf8 ("Mis presets"));
        juce::PopupMenu favourites;
        int count = 0;
        for (int i = 0; i < customPresets.size(); ++i)
            if (customPresets.isFavoriteAt (i))
            {
                addEntry (favourites, 10000 + i, customPresets.get (i)["name"].toString(), true);
                ++count;
            }

        menu.addSubMenu (scUtf8 ("Favoritos"), favourites, count > 0);
    }

    if (! songPresets.empty())
    {
        if (customPresets.size() > 0)
            menu.addSeparator();
        menu.addSectionHeader (scUtf8 ("Canciones integradas"));
        juce::StringArray songGenres, songKeys;

        for (int i = 0; i < int (songPresets.size()); ++i)
        {
            const auto g = songPresets[size_t (i)].genre.isNotEmpty()
                         ? songPresets[size_t (i)].genre
                         : juce::String ("General");
            const auto key = g.toLowerCase();
            if (! songKeys.contains (key))
            {
                songKeys.add (key);
                songGenres.add (g);
            }
        }

        // Group the built-in songs by genre so the folder stays readable as
        // the library grows. Selecting a song index still uses the same IDs.
        for (int gi = 0; gi < songGenres.size(); ++gi)
        {
            juce::PopupMenu folder;
            for (int i = 0; i < int (songPresets.size()); ++i)
            {
                const auto g = songPresets[size_t (i)].genre.isNotEmpty()
                             ? songPresets[size_t (i)].genre
                             : juce::String ("General");
                if (g.toLowerCase() == songKeys[gi])
                    addEntry (folder, i + 2, songPresets[size_t (i)].name, false);
            }
            menu.addSubMenu (songGenres[gi], folder);
        }

    }

    juce::StringArray genres, genreKeys;
    for (int i = 0; i < customPresets.size(); ++i)
    {
        const auto g = customPresets.genreAt (i);
        const auto key = g.toLowerCase();
        if (! genreKeys.contains (key))
        {
            genreKeys.add (key);
            genres.add (g);
        }
    }

    for (int gi = 0; gi < genres.size(); ++gi)
    {
        juce::PopupMenu folder;
        for (int i = 0; i < customPresets.size(); ++i)
            if (customPresets.genreAt (i).toLowerCase() == genreKeys[gi])
                addEntry (folder, 10000 + i, customPresets.get (i)["name"].toString(),
                          customPresets.isFavoriteAt (i));
        menu.addSubMenu (genres[gi], folder);
    }

    menu.addSeparator();
    if (customPresets.size() > 0)
        menu.addSectionHeader (scUtf8 ("Espacio de trabajo"));
    menu.addItem (1, "Sin preset", true, selected == 1);
    menu.addSeparator();
    menu.addItem (19001, scUtf8 ("Biblioteca de referencias...")); // v0.84: atajo visible; PresetComboBox lo intercepta (no es un preset)
}

void SpectrumEditor::updateFavoriteButton()
{
    const int index = songs.getSelectedId() - 10000;
    const bool personal = juce::isPositiveAndBelow (index, customPresets.size());
    const bool favourite = personal && customPresets.isFavoriteAt (index);

    favoriteButton.setEnabled (personal);
    favoriteButton.setButtonText (favourite ? juce::String::fromUTF8 ("\xE2\x99\xA5")
                                            : juce::String::fromUTF8 ("\xE2\x99\xA1"));
    favoriteButton.setTooltip (personal
        ? (favourite ? scUtf8 ("Quitar de favoritos") : scUtf8 ("Añadir a favoritos"))
        : scUtf8 ("Selecciona un preset personal para marcarlo como favorito"));
    favoriteButton.setColour (juce::TextButton::textColourOffId,
                              favourite ? juce::Colour (0xffffc857) : Colors::textMain);
    favoriteButton.repaint();
}

void SpectrumEditor::toggleFavorite()
{
    syncCustomPresetsFromDisk();
    const int index = songs.getSelectedId() - 10000;
    if (! juce::isPositiveAndBelow (index, customPresets.size()))
    {
        updateFavoriteButton();
        return;
    }

    const bool next = ! customPresets.isFavoriteAt (index);
    auto response = customPresets.setFavorite (index, next);
    reportPresetResult (response);
    if (response.failed())
        return;

    refreshCustomPresets (10000 + index);
    status.setText (next ? scUtf8 ("Preset a\xC3\xB1" "adido a favoritos") : scUtf8 ("Preset quitado de favoritos"),
                    juce::dontSendNotification);
    repaint();
}

bool SpectrumEditor::canEditSavedPreset() const
{
    const int id = songs.getSelectedId();
    const bool personal = id >= 10000
                       && juce::isPositiveAndBelow (id - 10000, customPresets.size());
    return ! personal || editMode;
}

void SpectrumEditor::updateEditButton()
{
    // v0.84: el texto nunca cambia ("Edit"); el estado activo lo marca
    // unicamente la raya de acento que JoinedButton dibuja en todo
    // boton activo (sin fondo verde ni texto "Edit ON").
    editButton.setToggleState (editMode, juce::dontSendNotification);
    editButton.setButtonText ("Edit");
    editButton.repaint();
}

void SpectrumEditor::toggleEditMode()
{
    editMode = editButton.getToggleState();
    processor.setUiSetting ("presetEditMode", editMode);
    updateEditButton();
    status.setText (editMode
                        ? scUtf8 ("Edit activado: puedes modificar presets guardados")
                        : scUtf8 ("Edit desactivado: los presets guardados están bloqueados"),
                    juce::dontSendNotification);
    repaint();
}

void SpectrumEditor::promptSongGenreEdit()
{
    const int id = songs.getSelectedId();
    const int index = id - 2;
    if (! juce::isPositiveAndBelow (index, int (songPresets.size())))
        return;

    auto* dialog = new juce::AlertWindow (scUtf8 ("Género de la canción"),
                                          scUtf8 ("Elige la carpeta de género para esta canción."),
                                          juce::MessageBoxIconType::NoIcon);
    juce::StringArray known { "General", "Pop", "Rock", "Hip-hop", "House", "Techno",
                              "Drum & Bass", "Melodic Bass", "Hardstyle", "Reggaeton",
                              "Trap", "Sin genero" };
    for (const auto& sp : songPresets)
        if (sp.genre.isNotEmpty() && ! known.contains (sp.genre))
            known.add (sp.genre);

    dialog->addComboBox ("genre", known, "Genre (carpeta)");
    if (auto* genreBox = dialog->getComboBoxComponent ("genre"))
    {
        genreBox->setEditableText (true);
        genreBox->setScrollWheelEnabled (true); // v0.84: rueda sin abrir el menu
        genreBox->setText (songPresets[size_t (index)].genre, juce::dontSendNotification);
    }
    dialog->addButton ("Guardar", 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    juce::Component::SafePointer<juce::AlertWindow> safeDialog (dialog);
    dialog->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe, safeDialog, index] (int result)
    {
        if (result != 1 || safe == nullptr || safeDialog == nullptr)
            return;
        auto* genreBox = safeDialog->getComboBoxComponent ("genre");
        const auto chosen = genreBox != nullptr ? genreBox->getText().trim() : juce::String();
        if (chosen.isEmpty() || ! juce::isPositiveAndBelow (index, int (safe->songPresets.size())))
            return;

        safe->setBuiltinSongGenre (index, chosen);
        safe->status.setText (scUtf8 ("Género actualizado: ") + CustomPresets::normalizeGenre (chosen),
                              juce::dontSendNotification);
        safe->repaint();
    }), true);
}


//==============================================================================
// v0.40: constructor de presets por instrumentos. Cada fila describe una
// burbuja (nombre + dBFS + frecuencia) y el importador .txt interpreta lineas
// tipo "kick -10 50-54 Hz", "bajo -13 100 Hz" o "voz en300 a1khz a -9".
namespace
{
    bool isUnitStart (const juce::String& s, int i, int& unitLen, bool& kilo)
    {
        const auto rest = s.substring (i);
        if (rest.startsWith ("khz")) { unitLen = 3; kilo = true;  return true; }
        if (rest.startsWith ("hz"))  { unitLen = 2; kilo = false; return true; }
        if (rest.startsWith ("k"))   { unitLen = 1; kilo = true;  return true; }
        return false;
    }

    bool isRangeSep (juce::String between)
    {
        between = between.trim();
        if (between.isEmpty()) return false;
        if (between == "-" || between == "--" || between == ".."
            || juce::String::fromUTF8 ("\xE2\x80\x93") == between)
            return true;
        return between.equalsIgnoreCase ("a") || between.equalsIgnoreCase ("to");
    }

    // "50-54", "100 Hz", "300-1k", "50 a54", "1.5 kHz" -> lo/hi en Hz.
    bool parseFreqSpec (juce::String s, double& lo, double& hi)
    {
        s = s.toLowerCase().trim();
        if (s.isEmpty()) return false;

        auto parsePart = [] (juce::String p, double& v) -> bool
        {
            p = p.trim();
            if (p.isEmpty()) return false;
            bool kilo = false;
            if (p.endsWithIgnoreCase ("khz"))      { kilo = true;  p = p.dropLastCharacters (3).trim(); }
            else if (p.endsWithIgnoreCase ("hz"))  {               p = p.dropLastCharacters (2).trim(); }
            else if (p.endsWithIgnoreCase ("k"))   { kilo = true;  p = p.dropLastCharacters (1).trim(); }
            if (p.isEmpty()) return false;
            int dots = 0;
            for (int i = 0; i < p.length(); ++i)
            {
                const auto c = p[i];
                if (c == '.') { if (++dots > 1) return false; }
                else if (! juce::CharacterFunctions::isDigit (c)) return false;
            }
            v = p.getDoubleValue();
            if (kilo) v *= 1000.0;
            return v > 0.0;
        };

        // Busca el primer separador de rango: '-', '..' o la palabra "a"/"to".
        int sepPos = -1, sepLen = 0;
        for (int i = 0; i < s.length(); ++i)
        {
            const auto c = s[i];
            if (c == '-') { sepPos = i; sepLen = 1; break; }
            if (c == '.' && i + 1 < s.length() && s[i + 1] == '.') { sepPos = i; sepLen = 2; break; }
            if (c == 'a' || c == 't')
            {
                const bool prevOk = i > 0
                    && ! juce::CharacterFunctions::isLetter (s[i - 1]);
                const auto word = (c == 'a') ? juce::String ("a") : juce::String ("to");
                const bool starts = s.substring (i).startsWith (word);
                const int after = i + word.length();
                const bool nextOk = after >= s.length()
                    || ! juce::CharacterFunctions::isLetter (s[after]);
                if (prevOk && starts && nextOk
                    && (i == 0 || juce::CharacterFunctions::isDigit (s[i - 1]) || s[i - 1] == ' '))
                {
                    sepPos = i; sepLen = word.length(); break;
                }
            }
        }

        if (sepPos >= 0)
        {
            double a = 0, b = 0;
            if (! parsePart (s.substring (0, sepPos), a)) return false;
            if (! parsePart (s.substring (sepPos + sepLen), b)) return false;
            lo = juce::jmin (a, b);
            hi = juce::jmax (a, b);
            return true;
        }
        double v = 0;
        if (! parsePart (s, v)) return false;
        lo = hi = v;
        return true;
    }

    struct FreqTok { int start = 0, end = 0; double value = 0; bool unit = false; };

    // Encuentra la especificacion de frecuencia (con unidad obligatoria) en una
    // linea en minusculas: primer rango "X sep Y" o primer token con unidad.
    bool findFreqInLine (const juce::String& low, int& fS, int& fE,
                         double& lo, double& hi)
    {
        std::vector<FreqTok> toks;
        const int n = low.length();
        int i = 0;
        while (i < n)
        {
            if (! juce::CharacterFunctions::isDigit (low[i])) { ++i; continue; }
            const int numStart = i;
            while (i < n && (juce::CharacterFunctions::isDigit (low[i]) || low[i] == '.')) ++i;
            const int numEnd = i;
            int j = i;
            while (j < n && low[j] == ' ') ++j;
            int unitLen = 0; bool kilo = false;
            bool hasUnit = false;
            if (isUnitStart (low, j, unitLen, kilo))
            {
                const int after = j + unitLen;
                const bool kOk = unitLen != 1 || after >= n
                    || ! juce::CharacterFunctions::isLetter (low[after]);
                if (kOk) { hasUnit = true; i = after; }
            }
            FreqTok t;
            t.start = numStart;
            t.end = i;
            t.value = low.substring (numStart, numEnd).getDoubleValue();
            if (hasUnit && kilo) t.value *= 1000.0;
            t.unit = hasUnit;
            toks.push_back (t);
        }
        if (toks.empty()) return false;

        for (int k = 0; k + 1 < (int) toks.size(); ++k)
        {
            const auto& a = toks[(size_t) k];
            const auto& b = toks[(size_t) (k + 1)];
            if (! (a.unit || b.unit)) continue;
            if (! isRangeSep (low.substring (a.end, b.start))) continue;
            lo = juce::jmin (a.value, b.value);
            hi = juce::jmax (a.value, b.value);
            if (lo <= 0.0) continue;
            fS = a.start;
            fE = b.end;
            return true;
        }
        for (const auto& t : toks)
            if (t.unit && t.value > 0.0)
            {
                lo = hi = t.value;
                fS = t.start;
                fE = t.end;
                return true;
            }
        return false;
    }

    // Nivel en dB: primer "-N" (fuera de la frecuencia) o "N db"/"N dbfs".
    bool findDbInLine (const juce::String& low, int freqS, int freqE,
                       double& db, int& dS, int& dE)
    {
        const int n = low.length();
        auto overlaps = [freqS, freqE] (int s, int e)
        {
            return s < freqE && e > freqS;
        };
        int i = 0;
        while (i < n)
        {
            if (low[i] == '-')
            {
                int j = i + 1;
                while (j < n && low[j] == ' ') ++j;
                if (j < n && juce::CharacterFunctions::isDigit (low[j]))
                {
                    const int numStart = j;
                    while (j < n && (juce::CharacterFunctions::isDigit (low[j]) || low[j] == '.')) ++j;
                    if (! overlaps (i, j))
                    {
                        db = - low.substring (numStart, j).getDoubleValue();
                        dS = i; dE = j;
                        return true;
                    }
                }
                ++i;
                continue;
            }
            if (juce::CharacterFunctions::isDigit (low[i]))
            {
                int j = i;
                while (j < n && (juce::CharacterFunctions::isDigit (low[j]) || low[j] == '.')) ++j;
                const int numEnd = j;
                int k = j;
                while (k < n && low[k] == ' ') ++k;
                int tagLen = 0;
                if (low.substring (k).startsWith ("dbfs")) tagLen = 5;
                else if (low.substring (k).startsWith ("db")) tagLen = 2;
                if (tagLen > 0 && ! overlaps (i, k + tagLen))
                {
                    db = low.substring (i, numEnd).getDoubleValue();
                    dS = i; dE = k + tagLen;
                    return true;
                }
                i = numEnd > i ? numEnd : i + 1;
                continue;
            }
            ++i;
        }
        return false;
    }

    juce::String cleanSpecName (juce::String s)
    {
        static const char* stop[] = { "a", "en", "de", "del", "el", "la", "los",
                                      "las", "con", "y", "db", "dbfs" };
        const juce::String edges (" \t,;:=@|");
        for (;;)
        {
            s = s.trim();
            while (s.isNotEmpty() && edges.containsChar (s[0]))
                s = s.substring (1).trim();
            while (s.isNotEmpty() && edges.containsChar (s[s.length() - 1]))
                s = s.dropLastCharacters (1).trim();
            if (s.isEmpty()) return s;
            const int sp = s.indexOfChar (' ');
            const auto first = sp > 0 ? s.substring (0, sp) : s;
            const int lsp = s.lastIndexOfChar (' ');
            const auto last = lsp >= 0 ? s.substring (lsp + 1) : s;
            bool cut = false;
            for (auto* w : stop)
                if (first.equalsIgnoreCase (w))
                {
                    s = sp > 0 ? s.substring (sp + 1) : juce::String();
                    cut = true;
                    break;
                }
            if (cut) continue;
            for (auto* w : stop)
                if (last.equalsIgnoreCase (w))
                {
                    s = lsp >= 0 ? s.substring (0, lsp) : juce::String();
                    cut = true;
                    break;
                }
            if (cut) continue;
            break;
        }
        return s.trim();
    }

    bool parseSpecLine (const juce::String& rawLine, PresetBuilderSpec& out,
                        juce::String& err)
    {
        const auto line = rawLine.trim();
        if (line.isEmpty()) { err = "vacia"; return false; }
        const auto low = line.toLowerCase();
        int fS = 0, fE = 0, dS = 0, dE = 0;
        double lo = 0, hi = 0, db = 0;
        if (! findFreqInLine (low, fS, fE, lo, hi))
        { err = "falta la frecuencia (ej:50-54 Hz o100 Hz)"; return false; }
        if (! findDbInLine (low, fS, fE, db, dS, dE))
        { err = "falta el nivel en dB (ej: -10 o -10 dB)"; return false; }

        // Nombre = linea original sin los dos tramos (low conserva la longitud).
        int aS = fS, aE = fE, bS = dS, bE = dE;
        if (bS < aS) { std::swap (aS, bS); std::swap (aE, bE); }
        juce::String name;
        if (bS >= aE)
        {
            name = line.substring (0, aS) + " " + line.substring (aE, bS)
                 + " " + line.substring (bE);
        }
        else
        {
            name = line.substring (0, aS) + " " + line.substring (aE);
        }
        name = cleanSpecName (name);
        if (name.isEmpty()) { err = "falta el nombre del instrumento"; return false; }

        out.name = name;
        out.db = db;
        out.lo = lo;
        out.hi = hi;
        out.colour = 0;
        return true;
    }

    void parseSpecFile (const juce::String& text,
                        std::vector<PresetBuilderSpec>& ok,
                        std::vector<juce::String>& bad)
    {
        for (const auto& raw : juce::StringArray::fromLines (text))
        {
            auto line = raw;
            const int hash = line.indexOfChar ('#');
            if (hash >= 0) line = line.substring (0, hash);
            line = line.trim();
            if (line.isEmpty()) continue;
            PresetBuilderSpec s;
            juce::String err;
            if (parseSpecLine (line, s, err))
                ok.push_back (s);
            else
                bad.push_back (line + " -> " + err);
        }
    }

    bool parseDbField (juce::String s, double& v)
    {
        s = s.trim().replaceCharacter (',', '.');
        if (s.isEmpty()) return false;
        int dots = 0;
        for (int i = 0; i < s.length(); ++i)
        {
            const auto c = s[i];
            if (c == '-') { if (i != 0) return false; }
            else if (c == '.') { if (++dots > 1) return false; }
            else if (! juce::CharacterFunctions::isDigit (c)) return false;
        }
        if (s == "-" || s == ".") return false;
        v = s.getDoubleValue();
        return std::isfinite (v);
    }

    juce::String dbTextFor (double db)
    {
        const auto r = std::round (db);
        if (std::abs (db - r) < 0.05) return juce::String ((int) r);
        return juce::String (db, 1);
    }

    juce::String freqTextFor (double lo, double hi)
    {
        auto num = [] (double v)
        {
            const auto r = std::round (v);
            if (std::abs (v - r) < 0.05) return juce::String ((int) r);
            return juce::String (v, 1);
        };
        if (hi > lo * 1.0001)
            return num (lo) + "-" + num (hi) + " Hz";
        return num (lo) + " Hz";
    }

    juce::Colour paletteColour (int index)
    {
        static const float hues[] = { 0.00f, 0.06f, 0.11f, 0.30f, 0.46f, 0.52f,
                                      0.58f, 0.66f, 0.76f, 0.90f, 0.00f, 0.00f };
        static const float sat[]  = { 0.78f, 0.85f, 0.80f, 0.70f, 0.70f, 0.75f,
                                      0.78f, 0.70f, 0.65f, 0.60f, 0.00f, 0.00f };
        static const float bri[]  = { 0.92f, 0.95f, 0.95f, 0.90f, 0.92f, 0.95f,
                                      0.95f, 0.92f, 0.92f, 0.92f, 0.55f, 1.00f };
        index = juce::jlimit (0, 11, index);
        return juce::Colour::fromHSV (hues[index], sat[index], bri[index], 1.0f);
    }

    // Dialogo: una fila por burbuja (instrumento + dB + frecuencia), con
    // importacion de .txt y colores por instrumento editables.
    class PresetBuilderComponent : public juce::Component
    {
    public:
        std::vector<PresetBuilderSpec> lastSpecs;

        explicit PresetBuilderComponent (const juce::StringArray& instruments)
            : stock (instruments)
        {
            help.setText (scUtf8 ("Cada fila crea una burbuja: dBFS y rango de frecuencias (Hz o kHz). "
                                  "Ejemplos: kick -10 50-54 Hz | bass -13 100 Hz | vocals 300-1 kHz -9"),
                          juce::dontSendNotification);
            help.setFont (juce::Font (juce::FontOptions (11.0f)));
            help.setColour (juce::Label::textColourId, juce::Colour (0xffa8a8a8));
            help.setJustificationType (juce::Justification::centredLeft);
            addAndMakeVisible (help);

            addRow ("Kick");
            addRow ("Bass");
            addRow ("Vocals");

            status.setFont (juce::Font (juce::FontOptions (10.0f)));
            status.setColour (juce::Label::textColourId, juce::Colour (0xffeaa63a));
            status.setJustificationType (juce::Justification::centredLeft);
            addAndMakeVisible (status);

            setupButton (addRowBtn, scUtf8 ("+ Agregar fila"));
            setupButton (importBtn, scUtf8 ("Importar .txt..."));
            setupButton (clearBtn, scUtf8 ("Limpiar"));
            setupButton (createBtn, scUtf8 ("Crear preset"));
            setupButton (cancelBtn, scUtf8 ("Cancelar"));
            addAndMakeVisible (addRowBtn);
            addAndMakeVisible (importBtn);
            addAndMakeVisible (clearBtn);
            addAndMakeVisible (createBtn);
            addAndMakeVisible (cancelBtn);

            addRowBtn.onClick = [this]
            {
                if ((int) rows.size() >= 14)
                {
                    setStatus (scUtf8 ("Maximo14 filas"));
                    return;
                }
                addRow ({});
            };
            importBtn.onClick = [this] { importTxt(); };
            clearBtn.onClick = [this]
            {
                rows.clear();
                addRow ("Kick");
                addRow ("Bass");
                addRow ("Vocals");
            };
            createBtn.onClick = [this] { tryCreate(); };
            cancelBtn.onClick = [this] { closeWith (0); };

            setupButton (closeBtn, juce::String::fromUTF8 ("\xC3\x97")); // x (cerrar)
            closeBtn.setTooltip (scUtf8 ("Cerrar el cuadro (Esc tambien cierra)"));
            addAndMakeVisible (closeBtn);
            closeBtn.onClick = [this] { closeWith (0); };

            setSize (680, 520);
        }

        void resized() override
        {
            auto b = getLocalBounds().reduced (8);
            auto head = b.removeFromTop (34);
            closeBtn.setBounds (head.removeFromRight (26));
            head.removeFromRight (4);
            help.setBounds (head);
            b.removeFromTop (4);

            auto statusRow = b.removeFromBottom (18);
            status.setBounds (statusRow);

            auto bottom = b.removeFromBottom (30);
            addRowBtn.setBounds (bottom.removeFromLeft (118));
            bottom.removeFromLeft (6);
            importBtn.setBounds (bottom.removeFromLeft (128));
            bottom.removeFromLeft (6);
            clearBtn.setBounds (bottom.removeFromLeft (78));
            createBtn.setBounds (bottom.removeFromRight (118));
            bottom.removeFromRight (6);
            cancelBtn.setBounds (bottom.removeFromRight (84));

            const int rowH = 26, gap = 4;
            for (auto& r : rows)
            {
                auto row = b.removeFromTop (rowH);
                auto& rr = *r;
                rr.swatch.setBounds (row.removeFromLeft (22));
                row.removeFromLeft (6);
                rr.instrument.setBounds (row.removeFromLeft (176));
                row.removeFromLeft (6);
                rr.db.setBounds (row.removeFromLeft (64));
                row.removeFromLeft (6);
                rr.freq.setBounds (row.removeFromLeft (150));
                row.removeFromLeft (6);
                rr.removeBtn.setBounds (row.removeFromLeft (24));
                b.removeFromTop (gap);
            }
        }

        void fillFrom (const std::vector<PresetBuilderSpec>& specs,
                       const juce::String& note)
        {
            rows.clear();
            for (const auto& s : specs)
                addRow (s.name, dbTextFor (s.db), freqTextFor (s.lo, s.hi), s.colour);
            if (rows.empty()) addRow ({});
            setStatus (note.isNotEmpty()
                       ? note
                       : juce::String ((int) specs.size()) + scUtf8 (" filas"));
            resized();
        }

        std::vector<PresetBuilderSpec> collect (bool showErrors)
        {
            std::vector<PresetBuilderSpec> out;
            for (size_t i = 0; i < rows.size(); ++i)
            {
                auto* r = rows[i].get();
                const auto n = juce::String ((int) i + 1);
                const auto name = r->instrument.getText().trim();
                if (name.isEmpty())
                {
                    if (showErrors)
                        setStatus ("Fila " + n + scUtf8 (": falta el instrumento"));
                    return {};
                }
                double db = 0.0;
                if (! parseDbField (r->db.getText(), db))
                {
                    if (showErrors)
                        setStatus ("Fila " + n + scUtf8 (": dB invalido (ej: -10)"));
                    return {};
                }
                double lo = 0.0, hi = 0.0;
                if (! parseFreqSpec (r->freq.getText(), lo, hi))
                {
                    if (showErrors)
                        setStatus ("Fila " + n
                                   + scUtf8 (": frecuencia invalida (ej: 50-54 Hz o 100 Hz)"));
                    return {};
                }
                PresetBuilderSpec s;
                s.name = name;
                s.db = db;
                s.lo = lo;
                s.hi = hi;
                s.colour = r->colourTouched ? r->customColour : 0;
                out.push_back (s);
            }
            if (out.empty())
            {
                if (showErrors)
                    setStatus (scUtf8 ("Agrega al menos una fila"));
                return {};
            }
            return out;
        }

    private:
        struct Row
        {
            WheelComboBox instrument; // v0.84: rueda por detent
            juce::TextEditor db, freq;
            juce::TextButton swatch { "" }, removeBtn { "x" };
            juce::uint32 customColour = 0;
            bool colourTouched = false;
        };

        juce::StringArray stock;
        std::vector<std::unique_ptr<Row>> rows;
        juce::Label help, status;
        juce::TextButton addRowBtn, importBtn, clearBtn, createBtn, cancelBtn, closeBtn;

        static void setupButton (juce::TextButton& b, const juce::String& text)
        {
            b.setButtonText (text);
        }

        void setStatus (const juce::String& text)
        {
            status.setText (text, juce::dontSendNotification);
        }

        bool isRowPresent (Row* r) const
        {
            for (auto& x : rows)
                if (x.get() == r) return true;
            return false;
        }

        void updateSwatch (Row* r)
        {
            const auto c = r->colourTouched ? juce::Colour (r->customColour)
                                            : instrumentColourFor (r->instrument.getText());
            r->swatch.setColour (juce::TextButton::buttonColourId, c);
            r->swatch.setColour (juce::TextButton::buttonOnColourId, c);
        }

        void showPalette (Row* r)
        {
            juce::PopupMenu m;
            m.addItem (1, scUtf8 ("Color por defecto"));
            m.addSeparator();
            static const char* colNames[] = { "Rojo", "Naranja", "Ambar", "Verde",
                                              "Turquesa", "Cian", "Azul", "Indigo",
                                              "Violeta", "Rosa", "Gris", "Blanco" };
            for (int i = 0; i < 12; ++i)
                m.addItem (100 + i, colNames[i]);
            juce::Component::SafePointer<PresetBuilderComponent> safe (this);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&r->swatch),
                             [safe, r] (int choice)
            {
                if (! safe || choice == 0 || ! safe->isRowPresent (r)) return;
                if (choice == 1)
                {
                    r->colourTouched = false;
                    r->customColour = 0;
                }
                else
                {
                    r->colourTouched = true;
                    r->customColour = paletteColour (choice - 100).getARGB();
                }
                safe->updateSwatch (r);
            });
        }

        void addRow (const juce::String& name, const juce::String& dbText = {},
                     const juce::String& freqText = {}, juce::uint32 colour = 0)
        {
            auto r = std::make_unique<Row>();
            auto* raw = r.get();

            raw->instrument.addItemList (stock, 1);
            raw->instrument.setEditableText (true);
            raw->instrument.setTextWhenNothingSelected (scUtf8 ("Instrumento"));
            if (name.isNotEmpty())
                raw->instrument.setText (name, juce::dontSendNotification);
            raw->instrument.onChange = [this, raw]
            {
                if (! isRowPresent (raw)) return;
                if (! raw->colourTouched) updateSwatch (raw);
            };

            raw->db.setTextToShowWhenEmpty ("-10", juce::Colour (0xffa8a8a8));
            if (dbText.isNotEmpty())
                raw->db.setText (dbText, juce::dontSendNotification);
            raw->freq.setTextToShowWhenEmpty (scUtf8 ("50-54 Hz"),
                                              juce::Colour (0xffa8a8a8));
            if (freqText.isNotEmpty())
                raw->freq.setText (freqText, juce::dontSendNotification);

            if (colour != 0)
            {
                raw->colourTouched = true;
                raw->customColour = colour;
            }

            raw->swatch.onClick = [this, raw] { showPalette (raw); };
            raw->removeBtn.onClick = [this, raw]
            {
                if (! isRowPresent (raw)) return;
                for (size_t i = 0; i < rows.size(); ++i)
                    if (rows[i].get() == raw)
                    {
                        rows.erase (rows.begin() + (std::ptrdiff_t) i);
                        break;
                    }
                resized();
            };

            addAndMakeVisible (raw->instrument);
            addAndMakeVisible (raw->db);
            addAndMakeVisible (raw->freq);
            addAndMakeVisible (raw->swatch);
            addAndMakeVisible (raw->removeBtn);
            updateSwatch (raw);

            rows.push_back (std::move (r));
            resized();
        }

        void closeWith (int result)
        {
            if (auto* aw = findParentComponentOfClass<juce::AlertWindow>())
                aw->exitModalState (result);
        }

        void tryCreate()
        {
            lastSpecs = collect (true);
            if (lastSpecs.empty()) return;
            closeWith (1);
            // 'this' puede haberse destruido junto con el dialogo: no tocar mas miembros.
        }

        void importTxt()
        {
            auto chooser = std::make_shared<juce::FileChooser> (
                scUtf8 ("Importar preset desde .txt"), juce::File(), "*.txt");
            juce::Component::SafePointer<PresetBuilderComponent> safe (this);
            chooser->launchAsync (juce::FileBrowserComponent::openMode
                                      | juce::FileBrowserComponent::canSelectFiles,
                                  [safe, chooser] (const juce::FileChooser& fc)
            {
                const auto file = fc.getResult();
                if (! safe || file == juce::File()) return;
                std::vector<PresetBuilderSpec> ok;
                std::vector<juce::String> bad;
                parseSpecFile (file.loadFileAsString(), ok, bad);
                if (ok.empty())
                {
                    safe->setStatus (bad.empty()
                        ? scUtf8 ("No se encontraron lineas validas.")
                        : scUtf8 ("Error: ") + bad.front());
                    return;
                }
                juce::String note = juce::String ((int) ok.size())
                                  + scUtf8 (" filas importadas");
                if (! bad.empty())
                    note += ", " + juce::String ((int) bad.size())
                          + scUtf8 (" con error omitidas");
                safe->fillFrom (ok, note);
            });
        }
    };
} // namespace

void SpectrumEditor::openPresetBuilder (const std::vector<PresetBuilderSpec>& prefill,
                                        const juce::String& importNote)
{
    if (! customLibraryReady)
    {
        status.setText (scUtf8 ("Biblioteca de presets no disponible"),
                        juce::dontSendNotification);
        return;
    }
    if (! canEditSavedPreset())
    {
        status.setText (scUtf8 ("Activa Edit para modificar un preset guardado"),
                        juce::dontSendNotification);
        return;
    }

    juce::StringArray stock;
    for (int i = 0; i < element.getNumItems(); ++i)
        if (element.getItemId (i) != kAllInstrumentsId)
            stock.add (element.getItemText (i));

    auto* comp = new PresetBuilderComponent (stock);
    if (! prefill.empty())
        comp->fillFrom (prefill, importNote);

    auto* dialog = new juce::AlertWindow (
        scUtf8 ("Crear preset con instrumentos"),
        scUtf8 ("Nivel en dBFS y frecuencia por fila; el color es el del instrumento salvo que lo cambies."),
        juce::MessageBoxIconType::NoIcon);
    dialog->addCustomComponent (comp);

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    juce::Component::SafePointer<PresetBuilderComponent> safeComp (comp);
    dialog->enterModalState (true,
        juce::ModalCallbackFunction::create ([safe, safeComp] (int result)
        {
            if (result != 1 || ! safe || ! safeComp) return;
            const auto specs = safeComp->lastSpecs;
            if (specs.empty()) return;
            if (safe->applyBuilderBubbles (specs))
                safe->promptPresetMetadata (false);
        }),
        true); // se borra al cerrar (y el componente junto con el)
}

void SpectrumEditor::importPresetFromTxt()
{
    if (! customLibraryReady) return;

    auto txtPicker = std::make_shared<juce::FileChooser> (
        scUtf8 ("Importar preset desde .txt"), juce::File(), "*.txt");
    juce::Component::SafePointer<SpectrumEditor> safe (this);
    txtPicker->launchAsync (juce::FileBrowserComponent::openMode
                                | juce::FileBrowserComponent::canSelectFiles,
                            [safe, txtPicker] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();
        if (! safe || file == juce::File()) return;
        std::vector<PresetBuilderSpec> ok;
        std::vector<juce::String> bad;
        parseSpecFile (file.loadFileAsString(), ok, bad);
        if (ok.empty())
        {
            juce::AlertWindow::showMessageBoxAsync (
                juce::MessageBoxIconType::WarningIcon,
                scUtf8 ("Importar preset"),
                bad.empty() ? scUtf8 ("No se encontraron lineas validas.")
                            : (scUtf8 ("No se encontraron lineas validas. Primera: ")
                               + bad.front()));
            return;
        }
        juce::String note = juce::String ((int) ok.size()) + scUtf8 (" filas importadas");
        if (! bad.empty())
            note += ", " + juce::String ((int) bad.size())
                  + scUtf8 (" con error omitidas (ej: ") + bad.front() + ")";
        safe->openPresetBuilder (ok, note);
    });
}

bool SpectrumEditor::applyBuilderBubbles (const std::vector<PresetBuilderSpec>& specs)
{
    if (specs.empty()) return false;
    if (! canEditSavedPreset())
    {
        status.setText (scUtf8 ("Activa Edit para modificar un preset guardado"),
                        juce::dontSendNotification);
        return false;
    }

    checkpointBubbles();
    bubbles.clear();
    for (const auto& s : specs)
    {
        const double lo = juce::jmax (1.0, s.lo);
        const double hi = juce::jmax (lo, s.hi);
        const float width = (hi > lo * 1.0001)
            ? juce::jlimit (0.05f, 4.0f, float (std::log2 (hi / lo)))
            : 0.5f;
        const float centre = float (std::sqrt (lo * hi));
        auto elementName = bubbleElementName (s.name);
        if (elementName.isEmpty()) elementName = s.name;
        bubbles.push_back ({ genre.getText(), elementName, s.name,
                             centre, float (s.db), width, s.colour, 0.0f });
    }
    saveBubbles();
    repaint();
    status.setText (juce::String ((int) specs.size())
                        + scUtf8 (" burbujas creadas; guardalo con nombre en el siguiente paso"),
                    juce::dontSendNotification);
    return true;
}

void SpectrumEditor::promptPresetMetadata (bool editSelected, bool captureContent)
{
    if (! customLibraryReady)
        return;

    syncCustomPresetsFromDisk();
    const int index = songs.getSelectedId() - 10000;
    const bool editing = editSelected
                      && juce::isPositiveAndBelow (index, customPresets.size());

    // v0.84: al Guardar se piden TODOS los datos (Song/Artist/Genre/Album/
    // BPM/Key/Valoracion) para que el preset quede lo mas completo posible
    // en la biblioteca, sin depender del audio adjunto (LUFS/RMS se suman
    // despues desde "Adjuntar audio" de la biblioteca de presets).
    juce::String oldKey, exAlbum, exKeyText;
    float exBpm = 0.0f;
    int exRating = 0;
    if (editing)
    {
        oldKey = "c:" + customPresets.genreAt (index) + "/"
               + customPresets.get (index)["name"].toString();
        const int mi = presetMetaIndex (oldKey);
        if (mi >= 0)
        {
            exAlbum = presetMeta[size_t (mi)].album;
            exKeyText = presetMeta[size_t (mi)].keyText;
            exBpm = presetMeta[size_t (mi)].bpm;
            exRating = presetMeta[size_t (mi)].rating;
        }
    }

    auto* dialog = new juce::AlertWindow (editing ? "Editar preset personal"
                                                  : "Crear preset personal",
                                          scUtf8 ("Song, Artist, Genre, Album, BPM, Key y valoración: completa todo lo que puedas. El preset se archiva en la carpeta del género elegido."),
                                          juce::MessageBoxIconType::NoIcon);
    dialog->addTextEditor ("name",
                           editing ? customPresets.get (index)["name"].toString() : juce::String(),
                           "Song (nombre)");
    dialog->addTextEditor ("artist",
                           editing ? customPresets.artistAt (index) : juce::String(),
                           "Artist");

    juce::StringArray known { "General", "Pop", "Rock", "Hip-hop", "House",
                              "Techno", "Drum & Bass", "Sin genero" };
    for (int i = 0; i < customPresets.size(); ++i)
    {
        const auto g = customPresets.genreAt (i);
        if (! known.contains (g))
            known.add (g);
    }

    dialog->addComboBox ("genre", known, "Genre (carpeta)");
    if (auto* genreBox = dialog->getComboBoxComponent ("genre"))
    {
        genreBox->setEditableText (true);
        genreBox->setScrollWheelEnabled (true); // v0.84: rueda sin abrir el menu
        genreBox->setText (editing ? customPresets.genreAt (index) : genre.getText(),
                           juce::dontSendNotification);
    }

    dialog->addTextEditor ("album", editing ? exAlbum : juce::String(), "Album");
    dialog->addTextEditor ("bpm", editing && exBpm > 0.0f ? juce::String (exBpm, 1) : juce::String(), "BPM (opcional)");
    dialog->addTextEditor ("key", editing ? exKeyText : juce::String(), "Key (ej. 8A, Am, F#m)");
    dialog->addComboBox ("rating", { "Sin valorar", "1 estrella", "2 estrellas",
                                     "3 estrellas", "4 estrellas", "5 estrellas" }, "Valoracion");
    if (auto* ratingBox = dialog->getComboBoxComponent ("rating"))
    {
        ratingBox->setScrollWheelEnabled (true); // v0.84: rueda sin abrir el menu
        ratingBox->setSelectedId (1 + juce::jlimit (0, 5, exRating), juce::dontSendNotification);
    }

    dialog->addButton ("Guardar", 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    juce::Component::SafePointer<juce::AlertWindow> safeDialog (dialog);
    dialog->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe, safeDialog, editing, captureContent, index, oldKey] (int result)
    {
        if (result != 1 || ! safe || ! safeDialog)
            return;

        auto name   = safeDialog->getTextEditorContents ("name").trim();
        auto artist = safeDialog->getTextEditorContents ("artist").trim();
        auto folder = juce::String ("Sin genero");
        if (auto* genreBox = safeDialog->getComboBoxComponent ("genre"))
        {
            const auto typed = genreBox->getText().trim();
            if (typed.isNotEmpty())
                folder = typed;
        }

        auto response = editing
            ? safe->customPresets.setMetadata (index, name, artist, folder)
            : safe->customPresets.add (name, safe->captureUserPreset(), artist, folder);
        if (response.failed())
        {
            safe->reportPresetResult (response);
            return;
        }
        if (editing && captureContent) // v0.84: Guardar recaptura el contenido actual
        {
            response = safe->customPresets.overwrite (index, safe->captureUserPreset());
            if (response.failed())
            {
                safe->reportPresetResult (response);
                return;
            }
        }

        int targetIndex = editing ? index : safe->customPresets.indexOfName (name);
        if (targetIndex < 0)
            targetIndex = juce::jmax (0, safe->customPresets.size() - 1);
        const int id = 10000 + targetIndex;
        safe->refreshCustomPresets (id);
        safe->processor.setUiSetting ("songs", id);
        {   // v0.84: Album/BPM/Key/Valoracion (+Artist) a PresetMeta.json con
            // la clave final (genero/nombre ya guardados en el preset)
            const auto newKey = "c:" + safe->customPresets.genreAt (targetIndex) + "/"
                              + safe->customPresets.get (targetIndex)["name"].toString();
            if (editing && oldKey.isNotEmpty() && oldKey != newKey)
            {
                const int oi = safe->presetMetaIndex (oldKey);
                if (oi >= 0)
                {
                    auto moved = safe->presetMeta[size_t (oi)];
                    moved.key = newKey;
                    safe->presetMeta.erase (safe->presetMeta.begin() + oi);
                    if (safe->presetMetaIndex (newKey) < 0)
                        safe->presetMeta.push_back (moved);
                }
            }
            auto& m = safe->getOrCreatePresetMeta (newKey);
            m.artist = artist;
            m.album = safeDialog->getTextEditorContents ("album").trim();
            m.keyText = safeDialog->getTextEditorContents ("key").trim();
            const float bpmValue = safeDialog->getTextEditorContents ("bpm").getFloatValue();
            m.bpm = (bpmValue > 0.0f && bpmValue <= 400.0f) ? bpmValue : 0.0f;
            m.rating = 0;
            if (auto* ratingBox = safeDialog->getComboBoxComponent ("rating"))
                m.rating = juce::jlimit (0, 5, ratingBox->getSelectedId() - 1);
            safe->savePresetMeta();
        }
        safe->status.setText (editing ? scUtf8 ("Preset actualizado y archivado en su género")
                                      : "Preset creado en la carpeta " + folder,
                              juce::dontSendNotification);
        safe->repaint();
    }), true);
}

void SpectrumEditor::promptBubbleEdit (int index)
{
    if (! juce::isPositiveAndBelow (index, int (bubbles.size())))
        return;

    if (! canEditBubblesNow())
    {
        status.setText (scUtf8 ("Activa Edit para modificar un preset guardado"),
                        juce::dontSendNotification);
        return;
    }

    auto& target = bubbles[(size_t) index];
    auto* dialog = new juce::AlertWindow ("Editar burbuja",
                                          scUtf8 ("Nombre, zona (Hz y nivel), ancho y color. También puedes arrastrar la burbuja y usar la rueda del ratón."),
                                          juce::MessageBoxIconType::NoIcon);
    dialog->addTextEditor ("name", target.name, "Nombre / instrumento");
    dialog->addTextEditor ("element", target.element, scUtf8 ("Elemento (agrupación)"));
    dialog->addTextEditor ("genre", target.genre, scUtf8 ("Género / etiqueta"));
    dialog->addTextEditor ("hz", juce::String (target.hz, 1), "Centro (Hz)");
    dialog->addTextEditor ("db", juce::String (target.db, 1), "Nivel (dB)");
    dialog->addTextEditor ("width", juce::String (target.widthOct, 2),
                           "Ancho (octavas, 0.05 - 4.00)");
    dialog->addComboBox ("colour", { "Automatico", "Azul", "Verde", "Rojo",
                                     "Amarillo", "Morado", "Rosa" }, "Color");
    if (auto* colourBox = dialog->getComboBoxComponent ("colour"))
    {
        colourBox->setScrollWheelEnabled (true); // v0.84: rueda sin abrir el menu
        int id = 1;
        const auto argb = target.colour;
        if (argb == juce::Colour (0xff5aa9e6).getARGB()) id = 2;
        else if (argb == juce::Colour (0xff63d29a).getARGB()) id = 3;
        else if (argb == juce::Colour (0xffe57070).getARGB()) id = 4;
        else if (argb == juce::Colour (0xffe0b84f).getARGB()) id = 5;
        else if (argb == juce::Colour (0xffb48df0).getARGB()) id = 6;
        else if (argb == juce::Colour (0xffe88fc4).getARGB()) id = 7;
        colourBox->setSelectedId (id, juce::dontSendNotification);
    }
    dialog->addButton ("Guardar", 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton ("Eliminar", 2);
    dialog->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    juce::Component::SafePointer<juce::AlertWindow> safeDialog (dialog);
    dialog->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe, safeDialog, index] (int result)
    {
        if (! safe || ! safeDialog || result == 0)
            return;
        if (! juce::isPositiveAndBelow (index, int (safe->bubbles.size())))
            return;

        safe->checkpointBubbles();

        if (result == 2)
        {
            safe->bubbles.erase (safe->bubbles.begin() + index);
            safe->saveBubbles();
            safe->status.setText ("Burbuja eliminada", juce::dontSendNotification);
            safe->repaint();
            return;
        }

        auto& b = safe->bubbles[(size_t) index];
        const auto newName = safeDialog->getTextEditorContents ("name").trim();
        if (newName.isNotEmpty())
            b.name = newName;

        const auto newElement = safeDialog->getTextEditorContents ("element").trim();
        b.element = newElement.isNotEmpty() ? newElement : bubbleElementName (b.name);

        const auto newGenre = safeDialog->getTextEditorContents ("genre").trim();
        if (newGenre.isNotEmpty())
            b.genre = newGenre;

        const float hz = safeDialog->getTextEditorContents ("hz").getFloatValue();
        if (hz > 0.0f)
            b.hz = juce::jlimit (16.0f, 22000.0f, hz);

        const float db = safeDialog->getTextEditorContents ("db").getFloatValue();
        if (std::isfinite (db))
            b.db = juce::jlimit (-160.0f, 30.0f, db);

        const float width = safeDialog->getTextEditorContents ("width").getFloatValue();
        if (width > 0.0f)
            b.widthOct = juce::jlimit (0.05f, 4.0f, width);

        if (auto* colourBox = safeDialog->getComboBoxComponent ("colour"))
            b.colour = bubbleColourOption (colourBox->getSelectedId());

        safe->saveBubbles();
        safe->status.setText ("Burbuja actualizada: " + b.name + " (" + juce::String (b.widthOct, 2) + " oct)",
                              juce::dontSendNotification);
        safe->repaint();
    }), true);
}

juce::ValueTree SpectrumEditor::captureUserPreset() const
{
    juce::ValueTree content ("PresetContent");
    content.addChild (processor.preset.createCopy(), -1, nullptr);
    content.setProperty ("bubbleGain", displayGain.getValue(), nullptr);
    content.setProperty ("genre", genre.getSelectedId(), nullptr);
    content.setProperty ("element", element.getSelectedId(), nullptr);
    content.setProperty ("anchor", anchor.getSelectedId(), nullptr);
    content.setProperty ("reffreyAdapt", presetAdapt.getSelectedId(), nullptr);

    int id = songs.getSelectedId();
    if (id >= 10000)
    {
        auto item = customPresets.get (id - 10000);
        auto previous = item.getChildWithName ("PresetContent");
        id = int (previous.getProperty ("baseSong", 1));
    }
    content.setProperty ("baseSong", id, nullptr);
    return content;
}

void SpectrumEditor::loadUserPreset (int index)
{
    if (! juce::isPositiveAndBelow (index, customPresets.size()))
    {
        status.setText (scUtf8 ("Preset personal inválido"), juce::dontSendNotification);
        return;
    }
    auto v = customPresets.get (index).getChildWithName ("PresetContent");
    if (!v.isValid()) { status.setText (scUtf8 ("Preset personal inválido"), juce::dontSendNotification); return; }

    auto bubbleTree = v.getChildWithName ("Preset");
    if (!bubbleTree.isValid()) return;

    checkpointBubbles();
    processor.preset = bubbleTree.createCopy();
    loadBubbles();
    loadStrokes();

    genre.setSelectedId (int (v.getProperty ("genre", 1)), juce::sendNotificationSync);
    element.setSelectedId (migratedElementId (int (v.getProperty ("element", 1))), juce::sendNotificationSync);
    anchor.setSelectedId (int (v.getProperty ("anchor", 3)), juce::sendNotificationSync);
    displayGain.setValue (double (v.getProperty ("bubbleGain", 0)), juce::sendNotificationSync);
    // Older personal presets do not carry this key; in that case keep the
    // current global choice so loading them never resets the user's setting.
    if (v.hasProperty ("reffreyAdapt"))
    {
        const int savedAdapt = int (v.getProperty ("reffreyAdapt"));
        if (savedAdapt >= kPresetAdaptOriginal && savedAdapt <= kPresetAdapt6)
            presetAdapt.setSelectedId (savedAdapt, juce::sendNotificationSync);
    }
    // Selecting a preset always starts with every bubble visible. The user can
    // then use the "Burbujas visibles" submenu to isolate one element.
    bubbleViewElement.clear();

    status.setText ("Preset personal cargado; guarda los cambios con...", juce::dontSendNotification);
    repaint();
}

void SpectrumEditor::promptPresetName (bool rename)
{
    if (!customLibraryReady) return;
    syncCustomPresetsFromDisk();
    int index = songs.getSelectedId() - 10000;
    if (rename && !juce::isPositiveAndBelow (index, customPresets.size())) return;

    if (rename && ! editMode)
    {
        status.setText (scUtf8 ("Activa Edit para modificar un preset guardado"),
                        juce::dontSendNotification);
        return;
    }

    auto* dialog = new juce::AlertWindow (rename ? "Renombrar preset" : "Crear preset personal",
                                          "Escribe un nombre para el preset.",
                                          juce::MessageBoxIconType::NoIcon);
    dialog->addTextEditor ("name", rename ? customPresets.get (index)["name"].toString() : juce::String(), "Nombre");
    dialog->addButton ("Guardar", 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    juce::Component::SafePointer<juce::AlertWindow> safeDialog (dialog);
    dialog->enterModalState (true, juce::ModalCallbackFunction::create ([safe, safeDialog, rename, index] (int result)
    {
        if (result != 1 || !safe || !safeDialog) return;
        auto name = safeDialog->getTextEditorContents ("name");
        auto response = rename ? safe->customPresets.rename (index, name) : safe->customPresets.add (name, safe->captureUserPreset());
        if (response.failed()) { safe->reportPresetResult (response); return; }
        int targetIndex = rename ? index : safe->customPresets.indexOfName (name);
        if (targetIndex < 0)
            targetIndex = juce::jmax (0, safe->customPresets.size() - 1);
        int id = 10000 + targetIndex;
        safe->refreshCustomPresets (id);
        safe->processor.setUiSetting ("songs", id);
        safe->status.setText ("Preset personal guardado", juce::dontSendNotification);
        safe->repaint();
    }), true);
}

void SpectrumEditor::quickSavePreset()
{
    syncCustomPresetsFromDisk();
    if (! customLibraryReady)
    {
        status.setText (scUtf8 ("La biblioteca de presets no esta disponible"),
                        juce::dontSendNotification);
        return;
    }

    const int id = songs.getSelectedId();
    const int index = id - 10000;
    if (juce::isPositiveAndBelow (index, customPresets.size()))
    {
        // v0.84: Guardar pide TODOS los datos y recaptura el contenido.
        promptPresetMetadata (true, true);
        return;
    }

    // No personal preset selected: create with the full metadata dialog.
    promptPresetMetadata (false);
}

bool SpectrumEditor::overwriteSelectedPreset()
{
    syncCustomPresetsFromDisk();
    const int id = songs.getSelectedId();
    const int index = id - 10000;
    if (! customLibraryReady
        || ! juce::isPositiveAndBelow (index, customPresets.size()))
    {
        status.setText (scUtf8 ("Selecciona un preset personal para sobrescribirlo"),
                        juce::dontSendNotification);
        return false;
    }

    auto response = customPresets.overwrite (index, captureUserPreset());
    reportPresetResult (response);
    if (response.failed())
        return false;

    // Rebuild the selector from the freshly written library, keeping the same
    // selected preset and the Edit state. Without this refresh the popup could
    // keep stale data and a second overwrite appeared to be disabled.
    refreshCustomPresets (id);
    processor.setUiSetting ("songs", id);
    updateEditButton();
    repaint();
    return true;
}

void SpectrumEditor::showPresetMenu()
{
    syncCustomPresetsFromDisk();
    juce::PopupMenu menu;
    menu.addSectionHeader (scUtf8 ("Analizador (burbujas)")); // v0.84: presets actuales = solo analizador
    const int id = songs.getSelectedId();
    const int index = id - 10000;
    const bool personal = juce::isPositiveAndBelow (index, customPresets.size());
    const bool editable = personal && editMode;
    const bool favourite = personal && customPresets.isFavoriteAt (index);
    const int songIndex = id - 2;
    const bool builtinSong = juce::isPositiveAndBelow (songIndex, int (songPresets.size()));

    menu.addItem (1, "Crear preset personal...", customLibraryReady);
    menu.addItem (9, scUtf8 ("Crear preset con instrumentos..."), customLibraryReady);
    menu.addItem (10, scUtf8 ("Importar preset desde .txt..."), customLibraryReady);
    menu.addItem (4, "Editar Song, Artist y Genre...", customLibraryReady && editable);
    menu.addItem (6, scUtf8 ("Editar género de la canción..."), builtinSong);
    menu.addItem (5, scUtf8 (favourite ? "Quitar de favoritos" : "Añadir a favoritos"),
                  customLibraryReady && personal, favourite);
    menu.addSeparator();

    juce::PopupMenu bubbleFilter;
    const auto bubbleElements = buildBubbleFilterMenu (bubbleFilter);
    menu.addSubMenu (scUtf8 ("Burbujas visibles"), bubbleFilter);

    juce::PopupMenu reffreyMenu;
    for (int adaptId = kPresetAdaptOriginal; adaptId <= kPresetAdapt6; ++adaptId)
        reffreyMenu.addItem (50000 + adaptId, presetAdapt.getItemText (adaptId - 1),
                             true, presetAdapt.getSelectedId() == adaptId);
    menu.addSubMenu (scUtf8 ("Refs Reffrey (adaptación)"), reffreyMenu);

    menu.addSeparator();
    menu.addItem (2, "Sobrescribir preset personal", customLibraryReady && editable);
    menu.addItem (3, "Renombrar preset personal...", customLibraryReady && editable);
    menu.addSeparator();
    menu.addItem (7, scUtf8 ("Abrir carpeta de presets (todos)"), true);
    menu.addItem (8, scUtf8 ("Abrir carpeta de canciones integradas"), true);

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetActions),
                        [safe, index, bubbleElements] (int choice)
    {
        if (!safe) return;
        if (choice >= 50001 && choice <= 50004)
        {
            safe->setPresetAdaptation (choice - 50000);
            return;
        }
        if (choice >= 30000)
        {
            if (choice == 30000)
                safe->setBubbleViewElement ({});
            else if (juce::isPositiveAndBelow (choice - 30001, bubbleElements.size()))
                safe->setBubbleViewElement (bubbleElements[choice - 30001]);
            return;
        }
        if (choice == 1) safe->promptPresetMetadata (false);
        else if (choice == 9) safe->openPresetBuilder();
        else if (choice == 10) safe->importPresetFromTxt();
        else if (choice == 4) safe->promptPresetMetadata (true);
        else if (choice == 6) safe->promptSongGenreEdit();
        else if (choice == 5) safe->toggleFavorite();
        else if (choice == 3) safe->promptPresetName (true);
        else if (choice == 7)
        {
            safe->syncBuiltinPresetFiles();
            auto dir = safe->customPresets.getFolder();
            dir.createDirectory();
            dir.revealToUser();
        }
        else if (choice == 8)
        {
            safe->syncBuiltinPresetFiles();
            auto dir = safe->builtinPresetsFolder();
            dir.createDirectory();
            dir.revealToUser();
        }
        else if (choice == 2)
        {
            if (! safe->canEditSavedPreset())
            {
                safe->status.setText (scUtf8 ("Activa Edit para modificar un preset guardado"),
                                      juce::dontSendNotification);
                return;
            }
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Sobrescribir preset",
                                                scUtf8 ("Se guardarán las burbujas y ajustes actuales en el preset seleccionado."),
                                                "Sobrescribir", "Cancelar", safe.getComponent(),
                                                juce::ModalCallbackFunction::create ([safe] (int result)
            {
                if (!safe || result != 1) return;
                safe->overwriteSelectedPreset();
            }));
        }
    });
}


//==============================================================================
// Save dialog for general layout presets: the user independently chooses what
// each preset includes (distribution / analyzer settings / other modules /
// view+window). At least one section must stay ticked.
class LayoutPresetSaveDialog : public juce::Component
{
public:
    LayoutPresetSaveDialog (bool overwriteMode, const juce::String& initialName)
    {
        titleLabel.setText (overwriteMode ? scUtf8 ("Sobrescribir layout") : scUtf8 ("Guardar layout general"),
                            juce::dontSendNotification);
        titleLabel.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
        titleLabel.setColour (juce::Label::textColourId, juce::Colour (0xffececec));
        addAndMakeVisible (titleLabel);

        nameEditor.setText (initialName);
        nameEditor.setFont (juce::Font (14.0f));
        nameEditor.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff232323));
        nameEditor.setColour (juce::TextEditor::textColourId, juce::Colours::white);
        nameEditor.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff3d3d3d));
        nameEditor.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xffeea63a));
        nameEditor.setTooltip (scUtf8 ("Nombre del layout (unico en la biblioteca)"));
        addAndMakeVisible (nameEditor);

        auto setupToggle = [this] (juce::TextButton& btn, const char* text, const char* tip, bool on)
        {
            btn.setButtonText (scUtf8 (text));
            btn.setClickingTogglesState (true);
            btn.setToggleState (on, juce::dontSendNotification);
            btn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff232323));
            btn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3d3d3d));
            btn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffa8a8a8));
            btn.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
            btn.setTooltip (scUtf8 (tip));
            addAndMakeVisible (btn);
        };
        setupToggle (distToggle, "Distribucion de modulos",
                     "Que modulos se ven, si el layout es libre 2D o en pila, y la posicion/tamano de cada modulo.", true);
        setupToggle (analyzerToggle, "Ajustes del analizador (Espectro)",
                     "Forma/modo/bandas/suavizado/canal, panel de secciones abierto y toggles del panel (filtros de escucha, tonal, EQ sugerida, snapshot, overlay, delta, pincel).", false);
        setupToggle (modulesToggle, "Ajustes de los demas modulos",
                     "Parametros de Meter/LUFS, Fase, VU y Espectrograma guardados en el plugin.", false);
        setupToggle (workspaceToggle, "Vista y tamano de ventana",
                     "Vista normal o de grafo completo y el tamano del editor al aplicar.", false);

        hintLabel.setText (scUtf8 ("Elegi que incluye este preset. Lo demas queda como esta al aplicar."),
                           juce::dontSendNotification);
        hintLabel.setColour (juce::Label::textColourId, juce::Colour (0xffa8a8a8));
        hintLabel.setFont (juce::Font (11.0f));
        addAndMakeVisible (hintLabel);

        saveButton.onClick = [this]
        {
            if (nameEditor.getText().trim().isEmpty()
                || ! (distToggle.getToggleState() || analyzerToggle.getToggleState()
                      || modulesToggle.getToggleState() || workspaceToggle.getToggleState()))
            {
                hintLabel.setText (scUtf8 ("Escribi un nombre y marca al menos una seccion."),
                                   juce::dontSendNotification);
                hintLabel.setColour (juce::Label::textColourId, juce::Colour (0xffff8080));
                return;
            }
            exitModalState (1);
        };
        saveButton.setButtonText ("Guardar");
        addAndMakeVisible (saveButton);

        cancelButton.onClick = [this] { exitModalState (0); };
        cancelButton.setButtonText ("Cancelar");
        addAndMakeVisible (cancelButton);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (juce::Colour (0xff1a1a1a));
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 8.0f);
        g.setColour (juce::Colour (0xff3d3d3d));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 8.0f, 1.0f);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 14);
        titleLabel.setBounds (r.removeFromTop (24));
        r.removeFromTop (8);
        nameEditor.setBounds (r.removeFromTop (30));
        r.removeFromTop (10);
        for (auto* b : { &distToggle, &analyzerToggle, &modulesToggle, &workspaceToggle })
        {
            b->setBounds (r.removeFromTop (27));
            r.removeFromTop (5);
        }
        r.removeFromTop (4);
        hintLabel.setBounds (r.removeFromTop (30));
        r.removeFromTop (10);
        auto buttons = r.removeFromTop (30);
        cancelButton.setBounds (buttons.removeFromRight (95));
        buttons.removeFromRight (8);
        saveButton.setBounds (buttons.removeFromRight (110));
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            exitModalState (0);
            return true;
        }
        if (key == juce::KeyPress::returnKey)
        {
            saveButton.triggerClick();
            return true;
        }
        return juce::Component::keyPressed (key);
    }

    juce::Label titleLabel, hintLabel;
    juce::TextEditor nameEditor;
    juce::TextButton distToggle, analyzerToggle, modulesToggle, workspaceToggle, saveButton, cancelButton;
};

juce::File SpectrumEditor::layoutPresetsFile() const
{
    return getUltimateReferenceDataDir().getChildFile ("LayoutPresets.xml");
}

juce::ValueTree SpectrumEditor::loadLayoutPresets() const
{
    juce::ValueTree root ("LayoutPresets");
    const auto file = layoutPresetsFile();
    if (file.existsAsFile())
    {
        if (auto xml = juce::XmlDocument::parse (file))
        {
            auto parsed = juce::ValueTree::fromXml (*xml);
            if (parsed.isValid() && parsed.hasType ("LayoutPresets"))
                return parsed;
        }
    }
    return root;
}

bool SpectrumEditor::saveLayoutPresets (const juce::ValueTree& root) const
{
    const auto file = layoutPresetsFile();
    if (file.getParentDirectory().createDirectory().failed())
        return false;
    auto xml = root.createXml();
    return xml != nullptr && file.replaceWithText (xml->toString());
}

int SpectrumEditor::layoutPresetIndex (const juce::ValueTree& root, const juce::String& name) const
{
    const auto clean = name.trim();
    for (int i = 0; i < root.getNumChildren(); ++i)
        if (root.getChild (i).getProperty ("name").toString().equalsIgnoreCase (clean))
            return i;
    return -1;
}

juce::ValueTree SpectrumEditor::captureLayoutPreset (bool withDistribution, bool withAnalyzer,
                                                     bool withModules, bool withWorkspace) const
{
    juce::ValueTree preset ("LayoutPreset");
    preset.setProperty ("version", 1, nullptr);

    if (withDistribution)
    {
        juce::ValueTree dist ("Distribution");
        dist.setProperty ("free", modFreeLayout, nullptr);
        for (int i = 0; i < 6; ++i)
        {
            const juce::String suf (i);
            dist.setProperty ("vis" + suf, modVisible[size_t (i)], nullptr);
            dist.setProperty ("h" + suf, modHeights[size_t (i)], nullptr);
            const auto& nr = modRectsNorm[size_t (i)];
            dist.setProperty ("x" + suf, double (nr.getX()), nullptr);
            dist.setProperty ("y" + suf, double (nr.getY()), nullptr);
            dist.setProperty ("w" + suf, double (nr.getWidth()), nullptr);
            dist.setProperty ("hh" + suf, double (nr.getHeight()), nullptr);
        }
        preset.addChild (dist, -1, nullptr);
    }

    if (withAnalyzer)
    {
        juce::ValueTree ana ("Analyzer");
        const std::pair<const juce::ComboBox*, const char*> combos[] =
        {
            { &mode, "mode" }, { &hold, "hold" }, { &bands, "bands" }, { &top, "top" },
            { &range, "range" }, { &rate, "rate" }, { &tilt, "tilt" }, { &zoom, "zoom" },
            { &detail, "detail" }, { &channel, "channel" }, { &axis, "axis" },
            { &graphHeight, "graphHeight" }, { &plotStyle, "style" }, { &smoothing, "smoothing" },
            { &analyzerProfile, "profile" }
        };
        for (const auto& entry : combos)
            ana.setProperty (entry.second, entry.first->getSelectedId(), nullptr);

        ana.setProperty ("panel", graphMenuExpanded, nullptr);
        ana.setProperty ("soloInPlace", soloInPlace, nullptr);
        ana.setProperty ("tonal", tonalEnabled, nullptr);
        ana.setProperty ("tonalOnly", tonalOnly, nullptr);
        ana.setProperty ("eq", eqSuggestEnabled, nullptr);
        ana.setProperty ("snap", snapEnabled, nullptr);
        ana.setProperty ("overlay", graphLinkEnabled, nullptr);
        ana.setProperty ("delta", deltaCurveEnabled, nullptr);
        ana.setProperty ("deltaMode", deltaViewMode, nullptr);
        ana.setProperty ("deltaSpan", deltaSpanDb, nullptr);
        ana.setProperty ("brush", brushEnabled, nullptr);
        ana.setProperty ("hp", processor.uiFlag (ParamIDs::monitorHpEnabled), nullptr);
        ana.setProperty ("bp", processor.uiFlag (ParamIDs::monitorBpEnabled), nullptr);
        ana.setProperty ("lp", processor.uiFlag (ParamIDs::monitorLpEnabled), nullptr);
        preset.addChild (ana, -1, nullptr);
    }

    if (withModules)
    {
        juce::ValueTree mods ("ModuleParams");
        const auto state = processor.getApvts().copyState();
        for (int i = 0; i < state.getNumChildren(); ++i)
        {
            auto child = state.getChild (i);
            const juce::String id = child.getType().toString();
            if (id.startsWith ("loudness") || id == "useTruePeak" || id == "peakMeterScale"
                || id.startsWith ("phaseScope") || id.startsWith ("spectrogram")
                || id.startsWith ("vuMeter") || id == "vuTestMode")
                mods.addChild (child.createCopy(), -1, nullptr);
        }
        preset.addChild (mods, -1, nullptr);
    }

    if (withWorkspace)
    {
        juce::ValueTree ws ("Workspace");
        ws.setProperty ("graphView", graphView, nullptr);
        ws.setProperty ("width", getWidth(), nullptr);
        ws.setProperty ("height", getHeight(), nullptr);
        preset.addChild (ws, -1, nullptr);
    }

    return preset;
}

void SpectrumEditor::applyLayoutPreset (const juce::ValueTree& preset)
{
    if (! preset.isValid())
    {
        status.setText (scUtf8 ("Layout invalido"), juce::dontSendNotification);
        return;
    }

    if (auto dist = preset.getChildWithName ("Distribution"); dist.isValid())
    {
        modFreeLayout = bool (dist.getProperty ("free", modFreeLayout));
        for (int i = 0; i < 6; ++i)
        {
            const juce::String suf (i);
            auto& vis = modVisible[size_t (i)];
            if (dist.hasProperty ("vis" + suf))
                vis = bool (dist.getProperty ("vis" + suf));

            const double hh = double (dist.getProperty ("h" + suf, modHeights[size_t (i)]));
            if (std::isfinite (hh) && hh > 40.0 && hh < 10000.0)
                modHeights[size_t (i)] = hh;

            const double vx = double (dist.getProperty ("x" + suf, modRectsNorm[size_t (i)].getX()));
            const double vy = double (dist.getProperty ("y" + suf, modRectsNorm[size_t (i)].getY()));
            const double vw = double (dist.getProperty ("w" + suf, modRectsNorm[size_t (i)].getWidth()));
            const double vh = double (dist.getProperty ("hh" + suf, modRectsNorm[size_t (i)].getHeight()));
            const bool finite = std::isfinite (vx) && std::isfinite (vy) && std::isfinite (vw) && std::isfinite (vh);
            const bool inRange = vx >= -2.0 && vx <= 2.0 && vy >= -2.0 && vy <= 2.0
                              && vw > 0.001 && vw <= 2.0 && vh > 0.001 && vh <= 2.0;
            if (finite && inRange)
                modRectsNorm[size_t (i)] = { float (vx), float (vy), float (vw), float (vh) };
        }
        saveModSettings();
        applyModVisibility();
    }

    if (auto ana = preset.getChildWithName ("Analyzer"); ana.isValid())
    {
        auto setCombo = [&] (juce::ComboBox& box, const char* prop)
        {
            if (! ana.hasProperty (prop))
                return;
            const int id = int (ana.getProperty (prop));
            if (box.indexOfItemId (id) >= 0)
                box.setSelectedId (id, juce::sendNotificationSync);
        };
        if (ana.hasProperty ("soloInPlace"))
        {
            soloInPlace = bool (ana.getProperty ("soloInPlace"));
            processor.setUiSetting ("canalSoloInPlace", soloInPlace);
            sideQuickButton.setToggleState (soloInPlace, juce::dontSendNotification);
        }
        // Order matters: bands/detail/channel mirror into the RTA APVTS
        // through their chained onChange handlers; profile goes last and
        // silent so it cannot override the rest via applyAnalyzerProfile.
        setCombo (mode, "mode");
        setCombo (bands, "bands");
        setCombo (tilt, "tilt");
        setCombo (zoom, "zoom");
        setCombo (detail, "detail");
        setCombo (channel, "channel");
        setCombo (hold, "hold");
        setCombo (rate, "rate");
        setCombo (top, "top");
        setCombo (range, "range");
        setCombo (axis, "axis");
        setCombo (graphHeight, "graphHeight");
        setCombo (plotStyle, "style");
        setCombo (smoothing, "smoothing");
        if (ana.hasProperty ("profile"))
        {
            const int id = int (ana.getProperty ("profile"));
            if (analyzerProfile.indexOfItemId (id) >= 0)
                analyzerProfile.setSelectedId (id, juce::dontSendNotification);
        }

        if (ana.hasProperty ("tonal"))     setTonalEnabled (bool (ana.getProperty ("tonal")));
        if (ana.hasProperty ("tonalOnly")) setTonalOnly (bool (ana.getProperty ("tonalOnly")));
        if (ana.hasProperty ("eq"))        setEqSuggestEnabled (bool (ana.getProperty ("eq")));
        if (ana.hasProperty ("snap"))      setSnapEnabled (bool (ana.getProperty ("snap")));
        if (ana.hasProperty ("overlay"))   setGraphLinkEnabled (bool (ana.getProperty ("overlay")));
        if (ana.hasProperty ("delta"))     setDeltaCurveEnabled (bool (ana.getProperty ("delta")));
        if (ana.hasProperty ("deltaMode")) setDeltaViewMode (int (ana.getProperty ("deltaMode")));
        if (ana.hasProperty ("deltaSpan")) setDeltaSpan (int (ana.getProperty ("deltaSpan")));
        if (ana.hasProperty ("brush"))     setBrushEnabled (bool (ana.getProperty ("brush")));
        if (ana.hasProperty ("hp")) processor.uiSetBool (ParamIDs::monitorHpEnabled, bool (ana.getProperty ("hp")));
        if (ana.hasProperty ("bp")) processor.uiSetBool (ParamIDs::monitorBpEnabled, bool (ana.getProperty ("bp")));
        if (ana.hasProperty ("lp")) processor.uiSetBool (ParamIDs::monitorLpEnabled, bool (ana.getProperty ("lp")));
        refreshMonitorFilterButtons();

        if (ana.hasProperty ("panel"))
        {
            graphMenuExpanded = bool (ana.getProperty ("panel"));
            graphMenuToggle.setToggleState (graphMenuExpanded, juce::dontSendNotification);
            processor.setUiSetting ("graphMenuExpanded", graphMenuExpanded);
        }
    }

    if (auto mods = preset.getChildWithName ("ModuleParams"); mods.isValid())
    {
        auto& apvts = processor.getApvts();
        for (int i = 0; i < mods.getNumChildren(); ++i)
        {
            auto child = mods.getChild (i);
            if (auto* param = apvts.getParameter (child.getType().toString()))
                param->setValueNotifyingHost (double (child.getProperty ("value", 0.0)));
        }
        refreshMonitorFilterButtons();
    }

    if (auto ws = preset.getChildWithName ("Workspace"); ws.isValid())
    {
        if (ws.hasProperty ("graphView"))
        {
            const bool wantGraph = bool (ws.getProperty ("graphView"));
            if (wantGraph != graphView)
                setGraphView (wantGraph);
        }
        if (ws.hasProperty ("width") && ws.hasProperty ("height"))
        {
            const int w = juce::jlimit (800, 1800, int (ws.getProperty ("width")));
            const int hh = juce::jlimit (650, 1200, int (ws.getProperty ("height")));
            setSize (w, hh);
        }
    }

    updateVisibility();
    resized();
    repaint();

    const juce::String layoutName = preset.getProperty ("name").toString();
    status.setText (scUtf8 ("Layout aplicado") + (layoutName.isNotEmpty() ? ": " + layoutName : juce::String()),
                    juce::dontSendNotification);
}

void SpectrumEditor::promptSaveLayoutPreset (bool overwrite, const juce::String& initialName)
{
    auto* dialog = new LayoutPresetSaveDialog (overwrite, initialName);
    addAndMakeVisible (dialog); // sin esto el modal no se muestra (no tiene peer ni padre)
    dialog->toFront (true);
    const int w = 460, hh = 300;
    dialog->setBounds (juce::jlimit (4, juce::jmax (4, getWidth() - w - 4), (getWidth() - w) / 2),
                       juce::jlimit (4, juce::jmax (4, getHeight() - hh - 4), (getHeight() - hh) / 2), w, hh);

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    juce::Component::SafePointer<LayoutPresetSaveDialog> safeDialog (dialog);
    dialog->enterModalState (true, juce::ModalCallbackFunction::create ([safe, safeDialog, overwrite] (int result)
    {
        if (! safe || ! safeDialog || result != 1)
            return;

        const juce::String name = safeDialog->nameEditor.getText().trim();
        if (name.isEmpty())
            return;
        const bool withDist = safeDialog->distToggle.getToggleState();
        const bool withAna = safeDialog->analyzerToggle.getToggleState();
        const bool withMods = safeDialog->modulesToggle.getToggleState();
        const bool withWs = safeDialog->workspaceToggle.getToggleState();

        auto doSave = [safe, name, withDist, withAna, withMods, withWs]
        {
            auto root = safe->loadLayoutPresets();
            auto preset = safe->captureLayoutPreset (withDist, withAna, withMods, withWs);
            preset.setProperty ("name", name, nullptr);
            const int idx = safe->layoutPresetIndex (root, name);
            if (idx >= 0)
            {
                root.removeChild (root.getChild (idx), nullptr);
                root.addChild (preset, idx, nullptr);
            }
            else
            {
                root.addChild (preset, -1, nullptr);
            }
            if (! safe->saveLayoutPresets (root))
            {
                safe->status.setText (scUtf8 ("No se pudo guardar el layout"), juce::dontSendNotification);
                return;
            }
            safe->processor.setUiSetting ("layoutPresetCurrent", name);
            safe->status.setText (scUtf8 ("Layout guardado: ") + name, juce::dontSendNotification);
            safe->repaint();
        };

        const bool exists = safe->layoutPresetIndex (safe->loadLayoutPresets(), name) >= 0;
        if (exists && ! overwrite)
        {
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, scUtf8 ("Sobrescribir layout"),
                                                scUtf8 ("Ya existe un layout con ese nombre. Sobrescribirlo?"),
                                                "Sobrescribir", "Cancelar", safe.getComponent(),
                                                juce::ModalCallbackFunction::create ([doSave] (int r)
            {
                if (r == 1)
                    doSave();
            }));
        }
        else
        {
            doSave();
        }
    }), true);

    if (safeDialog != nullptr)
    {
        safeDialog->nameEditor.grabKeyboardFocus();
        if (initialName.isNotEmpty())
            safeDialog->nameEditor.selectAll();
    }
}


//==============================================================================
// Loudness Match from the CANAL strip end icons (same behaviour as the
// Reference panel Match button): left icon matches the active reference,
// right icon matches all references, both with the current Match mode.
// Right-click on either icon opens the same Match menu as the panel.
void SpectrumEditor::applyLoudnessMatch (bool allReferences)
{
    const auto mode = processor.loudnessMatchMode();
    const bool ok = allReferences ? processor.matchAllReferences (mode)
                                  : processor.matchReferenceLevel (mode);

    // Persist the resulting gains exactly like the Reference panel does.
    processor.setUiSetting ("refMixGain", processor.mixGainDb());
    processor.setUiSetting ("refStreamGain", processor.referenceStreamGainDb());
    menuGainA.setValue (processor.mixGainDb(), juce::dontSendNotification);
    menuGainB.setValue (processor.referenceStreamGainDb(), juce::dontSendNotification);
    menuGainTrack.setValue (processor.referenceGainDb(), juce::dontSendNotification);
    // Encendido de los iconos de la tira: solo tras un Match aplicado; el
    // timer los apaga si las ganancias dejan de coincidir con las del match.
    processor.setUiSetting ("canalMatchSingle", ok && ! allReferences);
    processor.setUiSetting ("canalMatchAll", ok && allReferences);
    processor.setUiSetting ("canalMatchGainA", double (processor.mixGainDb()));
    processor.setUiSetting ("canalMatchGainB", double (processor.referenceStreamGainDb()));
    // Foto de los gains de pista del match: el timer apaga el icono si
    // cualquiera se aleja (antes no miraba el Track Gain).
    processor.setUiSetting ("canalMatchTracks", ok ? processor.referenceGainsSnapshot (allReferences) : juce::String());

    status.setText (ok ? (allReferences ? scUtf8 ("Loudness match aplicado a todas las referencias")
                                       : scUtf8 ("Loudness match aplicado a la referencia activa"))
                      : scUtf8 ("Match no aplicado: falta referencia o medicion de la mezcla"),
                    juce::dontSendNotification);
    repaint();
}

void SpectrumEditor::showLoudnessMatchMenu (juce::Button& target)
{
    const int modeId = int (processor.loudnessMatchMode());
    juce::PopupMenu menu;
    menu.addSectionHeader (scUtf8 ("Loudness Match"));
    menu.addItem (1, scUtf8 ("Match referencia B -> A (mezcla)"), true, modeId == 0);
    menu.addItem (2, scUtf8 ("Match mezcla A -> B (referencia)"), true, modeId == 1);
    menu.addItem (3, scUtf8 ("Match ambos al mas bajo"), true, modeId == 2);
    menu.addItem (4, scUtf8 ("Match referencia a -14 LUFS"), true, modeId == 3);
    menu.addSeparator();
    menu.addItem (5, scUtf8 ("Match todas las pistas -> A"), true, modeId == 0);
    menu.addItem (6, scUtf8 ("Match todas las pistas -> B"), true, modeId == 1);
    menu.addItem (7, scUtf8 ("Match todas las pistas -> mas bajo"), true, modeId == 2);
    menu.addSeparator();
    menu.addItem (8, scUtf8 ("Medir con RMS (en vez de LUFS)"), true,
                  bool (processor.getUiSetting ("matchRms", false)));

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target),
                        [safe] (int result)
    {
        if (! safe || result == 0)
            return;

        if (result == 8)
        {
            const bool on = ! bool (safe->processor.getUiSetting ("matchRms", false));
            safe->processor.setUiSetting ("matchRms", on);
            safe->status.setText (on ? scUtf8 ("Match: medicion RMS activada")
                                     : scUtf8 ("Match: medicion LUFS activada"),
                                  juce::dontSendNotification);
            return;
        }

        using Mode = SpectrumProcessor::LoudnessMatchMode;
        Mode mode = Mode::ToA;
        if (result == 2 || result == 6) mode = Mode::ToB;
        else if (result == 3 || result == 7) mode = Mode::ToLowest;
        else if (result == 4) mode = Mode::ToLufs;

        safe->processor.setLoudnessMatchMode (mode);
        safe->processor.setUiSetting ("refMatchMode", int (mode));
        safe->applyLoudnessMatch (result > 4);
    });
}

void SpectrumEditor::showLayoutPresetMenu()
{
    auto root = loadLayoutPresets();
    juce::PopupMenu menu;
    menu.addSectionHeader (scUtf8 ("Layout general"));

    const juce::String current = processor.getUiSetting ("layoutPresetCurrent", juce::var()).toString();
    const bool currentValid = current.isNotEmpty() && layoutPresetIndex (root, current) >= 0;

    if (root.getNumChildren() == 0)
    {
        menu.addItem (40999, scUtf8 ("(sin layouts guardados)"), false);
    }
    else
    {
        for (int i = 0; i < root.getNumChildren(); ++i)
        {
            const juce::String layoutName = root.getChild (i).getProperty ("name").toString();
            menu.addItem (40000 + i, layoutName, true, layoutName == current);
        }
    }

    menu.addSeparator();
    menu.addItem (41001, scUtf8 ("Guardar layout actual..."), true);
    menu.addItem (41002, scUtf8 ("Sobrescribir layout actual..."), currentValid);
    menu.addItem (41003, scUtf8 ("Eliminar layout actual..."), currentValid);

    menu.addSeparator();
    juce::PopupMenu templates;
    const auto& defs = layoutTemplateDefs();
    for (int ti = 0; ti < int (defs.size()); ++ti)
        templates.addItem (42000 + ti, scUtf8 (defs[size_t (ti)].name));
    menu.addSubMenu (scUtf8 ("Plantillas"), templates);
    menu.addItem (42801, scUtf8 ("Layout libre 2D"), true, modFreeLayout);
    menu.addItem (42802, scUtf8 ("Restablecer layout de modulos"), true);
    menu.addItem (42803, scUtf8 ("Elegir layout... (selector)"), true);
    menu.addItem (42804, scUtf8 ("Abrir carpeta de layouts"), true);

    juce::Component::SafePointer<SpectrumEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&layoutButton),
                        [safe] (int choice)
    {
        if (! safe)
            return;

        if (choice >= 40000 && choice < 41000)
        {
            auto savedRoot = safe->loadLayoutPresets();
            const int idx = choice - 40000;
            if (juce::isPositiveAndBelow (idx, savedRoot.getNumChildren()))
            {
                auto preset = savedRoot.getChild (idx);
                safe->processor.setUiSetting ("layoutPresetCurrent", preset.getProperty ("name").toString());
                safe->applyLayoutPreset (preset);
            }
            return;
        }
        if (choice == 41001)
        {
            safe->promptSaveLayoutPreset (false, {});
            return;
        }
        if (choice == 41002)
        {
            safe->promptSaveLayoutPreset (true, safe->processor.getUiSetting ("layoutPresetCurrent", juce::var()).toString());
            return;
        }
        if (choice == 41003)
        {
            const juce::String name = safe->processor.getUiSetting ("layoutPresetCurrent", juce::var()).toString();
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, scUtf8 ("Eliminar layout"),
                                                scUtf8 ("Eliminar el layout guardado ") + name + "?",
                                                scUtf8 ("Eliminar"), "Cancelar", safe.getComponent(),
                                                juce::ModalCallbackFunction::create ([safe, name] (int result)
            {
                if (! safe || result != 1)
                    return;
                auto savedRoot = safe->loadLayoutPresets();
                const int idx = safe->layoutPresetIndex (savedRoot, name);
                if (idx < 0)
                    return;
                savedRoot.removeChild (savedRoot.getChild (idx), nullptr);
                if (safe->saveLayoutPresets (savedRoot))
                {
                    safe->processor.setUiSetting ("layoutPresetCurrent", {});
                    safe->status.setText (scUtf8 ("Layout eliminado: ") + name, juce::dontSendNotification);
                    safe->repaint();
                }
            }));
            return;
        }
        if (choice >= 42000 && choice < 42800)
        {
            safe->applyLayoutTemplate (choice - 42000);
            safe->processor.setUiSetting ("layoutPresetCurrent", {}); // plantilla: no es un preset guardado
            return;
        }
        if (choice == 42801)
        {
            safe->modFreeLayout = ! safe->modFreeLayout;
            safe->saveModSettings();
            safe->resized();
            return;
        }
        if (choice == 42802)
        {
            safe->resetModuleLayout();
            safe->processor.setUiSetting ("layoutPresetCurrent", {});
            return;
        }
        if (choice == 42803)
        {
            safe->showLayoutChooser();
            return;
        }
        if (choice == 42804)
        {
            auto dir = safe->layoutPresetsFile().getParentDirectory();
            dir.createDirectory();
            dir.revealToUser();
            return;
        }
    });
}

//==============================================================================
// Settings Window (MeteringClone style)
void SpectrumEditor::showSettings (bool shouldShow)
{
    if (settingsVisible == shouldShow &&
        (settingsWindow == nullptr || settingsWindow->isVisible() == shouldShow))
        return;

    settingsVisible = shouldShow;

    if (shouldShow)
    {
        if (settingsWindow == nullptr && getPeer() != nullptr)
            createSettingsWindow();

        if (settingsWindow != nullptr)
        {
            settingsPanel.refreshCustom(); // v0.84: acento/color de referencia al dia al abrir
            settingsWindow->setVisible (true);
            settingsWindow->toFront (true);
        }
    }
    else if (settingsWindow != nullptr)
    {
        settingsWindow->setVisible (false);
    }

    resized();
    repaint();
}

// SettingsWindow implementation (inline)
class SettingsWindow : public juce::DocumentWindow
{
public:
    SettingsWindow (SpectrumEditor& o, MeteringSettingsPanel& panel)
        : DocumentWindow ("Ajustes de Ultimate Reference  v" + juce::String (SpectrumEditor::kReleaseVersion),
                          juce::Colour (0xff1a1a1a),
                          DocumentWindow::closeButton),
          owner (o)
    {
        setLookAndFeel (&titleLookAndFeel);
        setUsingNativeTitleBar (false); // v0.84: sin barra blanca nativa de Windows
        setTitleBarHeight (26);
        if (auto* cb = getCloseButton()) // v0.84: la X neutra (antes fondo azulado y X roja del tema default)
        {
            cb->setColour (juce::TextButton::buttonColourId,   juce::Colour (0xff2e2e2e));
            cb->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff454545));
            cb->setColour (juce::TextButton::textColourOffId,  juce::Colour (0xffd0d0d0));
            cb->setColour (juce::TextButton::textColourOnId,   juce::Colour (0xffffffff));
        }
        setContentNonOwned (&panel, false);
        setResizable (true, false);
        setResizeLimits (360, 380, 760, 1400);
        setSize (450, 700);
    }

    void closeButtonPressed() override { owner.settingsWindowClosed(); }

private:
    DarkTitleLookAndFeel titleLookAndFeel;
    SpectrumEditor& owner;
};

void SpectrumEditor::createSettingsWindow()
{
    settingsWindow = std::make_unique<SettingsWindow> (*this, settingsPanel);

    const auto ed = getScreenBounds();
    const auto* disp = juce::Desktop::getInstance().getDisplays().getDisplayForRect (ed);
    const auto area = disp != nullptr ? disp->userArea : juce::Rectangle<int> (0, 0, 1920, 1080);

    const int w = settingsWindow->getWidth();
    const int h = settingsWindow->getHeight();

    int x = ed.getRight() + 12;
    if (x + w > area.getRight())
        x = juce::jmax (area.getX(), ed.getRight() - w - 12);

    const int y = juce::jlimit (area.getY(),
                                juce::jmax (area.getY(), area.getBottom() - h),
                                ed.getY() + 40);

    settingsWindow->setTopLeftPosition (x, y);
}

void SpectrumEditor::settingsWindowClosed()
{
    if (settingsWindow != nullptr)
        settingsWindow->setVisible (false);

    settingsVisible = false;
    repaint();
}

//==============================================================================
// Reference pane (waveform, loop, cues, sync and overlap)
class ReferenceWindow : public juce::DocumentWindow
{
public:
    ReferenceWindow (SpectrumEditor& o, ReferencePanel& panel)
        : DocumentWindow ("Referencia - Ultimate Reference",
                          juce::Colour (0xff1a1a1a),
                          DocumentWindow::closeButton),
          owner (o)
    {
        setLookAndFeel (&titleLookAndFeel);
        setUsingNativeTitleBar (false); // v0.84: sin barra blanca nativa de Windows
        setTitleBarHeight (26);
        if (auto* cb = getCloseButton()) // v0.84: la X neutra (antes fondo azulado y X roja del tema default)
        {
            cb->setColour (juce::TextButton::buttonColourId,   juce::Colour (0xff2e2e2e));
            cb->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff454545));
            cb->setColour (juce::TextButton::textColourOffId,  juce::Colour (0xffd0d0d0));
            cb->setColour (juce::TextButton::textColourOnId,   juce::Colour (0xffffffff));
        }
        setContentNonOwned (&panel, false);
        setResizable (true, true);
        setResizeLimits (860, 430, 1700, 980);
        setSize (1080, 560);
    }

    void closeButtonPressed() override { owner.referenceWindowClosed(); }

private:
    DarkTitleLookAndFeel titleLookAndFeel;
    SpectrumEditor& owner;
};


bool SpectrumEditor::loadReferenceFile (const juce::File& file, int slotIndex)
{
    if (! file.existsAsFile())
        return false;
    stopBankCompare(); // v0.84: cargar una referencia reemplaza la comparacion suelta

    juce::String error;
    const bool ok = slotIndex >= 0
        ? processor.loadReferenceIntoSlot (file, slotIndex, error)
        : processor.loadReference (file, error);

    if (! ok)
    {
        status.setText (error.isNotEmpty() ? error
                                           : scUtf8 ("No se pudo cargar la referencia"),
                        juce::dontSendNotification);
        return false;
    }

    rtaReference.reset();
    rebuildReferenceSelector();
    referencePanel.refreshFromProcessor();
    referenceSlots.refresh();
    status.setText (scUtf8 ("Referencia cargada: ") + file.getFileName(),
                    juce::dontSendNotification);
    return true;
}

int SpectrumEditor::firstFreeReferenceSlot() const
{
    const int count = juce::jmin (processor.referenceCount(), SpectrumProcessor::maxReferenceSlots);
    for (int i = 0; i < count; ++i)
        if (processor.referenceName (i).isEmpty())
            return i;
    return -1;
}

bool SpectrumEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    static const juce::StringArray extensions { "wav", "aif", "aiff", "aifc",
                                                "mp3", "flac", "m4a", "ogg" };
    for (const auto& path : files)
        if (extensions.contains (juce::File (path).getFileExtension()
                                     .trimCharactersAtStart (".")
                                     .toLowerCase()))
            return true;
    return false;
}

void SpectrumEditor::filesDropped (const juce::StringArray& files, int x, int y)
{
    int slot = -1;
    if (referenceSlots.isVisible()
        && referenceSlots.getBounds().contains (x, y))
        slot = referenceSlots.slotAtPosition (referenceSlots.getLocalPoint (this, juce::Point<int> (x, y)));

    int loaded = 0;
    static const juce::StringArray extensions { "wav", "aif", "aiff", "aifc",
                                                "mp3", "flac", "m4a", "ogg" };
    for (const auto& path : files)
    {
        juce::File file (path);
        const auto ext = file.getFileExtension().trimCharactersAtStart (".").toLowerCase();
        if (! file.existsAsFile() || ! extensions.contains (ext))
            continue;

        int target = slot;
        if (target < 0)
            target = firstFreeReferenceSlot();
        if (target < 0)
            target = juce::jlimit (0, SpectrumProcessor::maxReferenceSlots - 1,
                                   juce::jmax (0, processor.activeReferenceIndex()));

        if (loadReferenceFile (file, target))
            ++loaded;

        // Additional files go to the next free slot instead of replacing the
        // slot under the pointer.
        slot = -1;
    }

    if (loaded > 0)
        status.setText (juce::String (loaded) + scUtf8 (" referencia(s) cargada(s) al arrastrar"),
                        juce::dontSendNotification);
    else
        status.setText (scUtf8 ("No se pudo cargar el archivo arrastrado"),
                        juce::dontSendNotification);
}

void SpectrumEditor::chooseReferenceFile (int slotIndex)
{
    chooser = std::make_unique<juce::FileChooser> ("Seleccionar referencia", juce::File{},
                                                   "*.wav;*.aif;*.aiff;*.mp3;*.flac;*.m4a;*.ogg");
    juce::Component::SafePointer<SpectrumEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe, slotIndex] (const juce::FileChooser& c)
    {
        if (!safe) return;
        auto file = c.getResult();
        if (!file.existsAsFile()) return;

        // v0.84: sin ventana de tramo al cargar; entra completa (como al
        // arrastrar) y se abre directamente el panel de referencia.
        if (safe->loadReferenceFile (file, slotIndex))
            safe->showReferencePane (true);
    });
}

void SpectrumEditor::activateReferenceSlot (int index)
{
    if (index == processor.activeReferenceIndex())
    {
        showReferencePane (! referencePaneOpen);
        return;
    }
    rtaReference.reset();
    processor.selectReference (index);
    refs.setSelectedId (index + 1, juce::dontSendNotification);
    referencePanel.refreshFromProcessor();
    referenceSlots.refresh();
    // v0.84: al rotar entre referencias el panel NO se abre solo (si ya
    // estaba abierto queda abierto con la nueva referencia). Solo abre
    // al hacer click sobre la referencia que ya esta activa (arriba).
}

void SpectrumEditor::showAboutBox()
{
    const juce::String text = scUtf8 ("Ultimate Reference\nVersión ") + juce::String (kReleaseVersion)
        + "\n\nAnalizador de espectro A/B: compará tu mezcla con tus referencias en tiempo real."
        + "\n\n© 2026 Independent Audio";
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                            "Acerca de", text);
}

void SpectrumEditor::exportGraphPng()
{
    const juce::Image img = createComponentSnapshot (getLocalBounds(), false, 1.0f);
    chooser = std::make_unique<juce::FileChooser> (
        "Guardar PNG",
        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
            .getChildFile ("Ultimate Reference "
                           + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S") + ".png"),
        "*.png");
    juce::Component::SafePointer<SpectrumEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe, img] (const juce::FileChooser& c)
    {
        if (! safe) return;
        const auto file = c.getResult();
        if (file == juce::File()) return;
        juce::FileOutputStream out (file);
        if (! out.openedOk())
        {
            safe->status.setText ("No se pudo escribir el PNG", juce::dontSendNotification);
            return;
        }
        juce::PNGImageFormat fmt;
        const bool ok = fmt.writeImageToStream (img, out);
        out.flush();
        safe->status.setText (ok ? "PNG exportado: " + file.getFileName()
                                 : "Error al exportar el PNG",
                              juce::dontSendNotification);
    });
}

void SpectrumEditor::getDisplayBands (std::vector<float>& centres,
                                      std::vector<float>& lows,
                                      std::vector<float>& highs) const
{
    centres.clear(); lows.clear(); highs.clear();
    if (shouldUseRta() && ! rtaLive.getBandCentersHz().empty())
    {
        const auto& rc = rtaLive.getBandCentersHz();
        const int n = std::min (512, int (rc.size()));
        centres.assign (rc.begin(), rc.begin() + n);
        for (int i = 0; i < n; ++i)
        {
            const float c = centres[size_t (i)];
            const float lo = i == 0 ? c / 1.12f : std::sqrt (centres[size_t (i - 1)] * c);
            const float hi = i == n - 1 ? c * 1.12f : std::sqrt (c * centres[size_t (i + 1)]);
            lows.push_back (lo);
            highs.push_back (hi);
        }
        return;
    }
    int n = 0, first = 0;
    float divisions = 0.0f;
    getBandLayout (n, first, divisions);
    n = juce::jlimit (1, 512, n);
    for (int i = 0; i < n; ++i)
    {
        float low, high;
        getBandEdges (i, n, first, divisions, low, high);
        centres.push_back (std::sqrt (low * high));
        lows.push_back (low);
        highs.push_back (high);
    }
}

std::vector<float> SpectrumEditor::computeAverageReferenceBands ()
{
    std::vector<float> centres, lows, highs;
    getDisplayBands (centres, lows, highs);
    if (centres.empty())
        return {};

    std::vector<double> powerSum (centres.size(), 0.0);
    int refsUsed = 0;

    for (int idx = 0; idx < processor.referenceCount(); ++idx)
    {
        std::array<float, SpectrumProcessor::bins> spec {};
        double sr = 0.0;
        float gain = 0.0f;
        if (! processor.referenceSpectrumSnapshot (idx, spec, sr, gain) || sr <= 0.0)
            continue;
        ++refsUsed;
        const double binHz = sr / double (SpectrumProcessor::size);

        for (size_t b = 0; b < centres.size(); ++b)
        {
            int k0 = int (std::ceil (lows[b] / binHz));
            int k1 = int (std::floor (highs[b] / binHz));
            k0 = juce::jlimit (0, SpectrumProcessor::bins - 1, k0);
            k1 = juce::jlimit (k0, SpectrumProcessor::bins - 1, k1);
            double p = 0.0;
            int c = 0;
            for (int k = k0; k <= k1; ++k)
            {
                p += std::pow (10.0, double (spec[size_t (k)] + gain) / 10.0);
                ++c;
            }
            if (c > 0)
                powerSum[b] += p / double (c);
        }
    }

    if (refsUsed == 0)
        return {};

    std::vector<float> out (centres.size(), -120.0f);
    for (size_t b = 0; b < centres.size(); ++b)
        out[b] = float (10.0 * std::log10 (powerSum[b] / double (refsUsed) + 1.0e-12));
    return out;
}

// P1 (REFFREY BAND/XRAY): per-band min/max across loaded slots, integrating
// each cached slot spectrum exactly like computeAverageReferenceBands does.
void SpectrumEditor::computeReferenceBandRange (std::vector<float>& lowsOut, std::vector<float>& highsOut)
{
    std::vector<float> centres, lows, highs;
    getDisplayBands (centres, lows, highs);
    lowsOut.assign (centres.size(), -120.0f);
    highsOut.assign (centres.size(), -120.0f);
    bool firstSlot = true;

    for (int idx = 0; idx < processor.referenceCount(); ++idx)
    {
        std::array<float, SpectrumProcessor::bins> spec {};
        double sr = 0.0;
        float gain = 0.0f;
        if (! processor.referenceSpectrumSnapshot (idx, spec, sr, gain) || sr <= 0.0)
            continue;
        const double binHz = sr / double (SpectrumProcessor::size);

        for (size_t b = 0; b < centres.size(); ++b)
        {
            int k0 = int (std::ceil (lows[b] / binHz));
            int k1 = int (std::floor (highs[b] / binHz));
            k0 = juce::jlimit (0, SpectrumProcessor::bins - 1, k0);
            k1 = juce::jlimit (k0, SpectrumProcessor::bins - 1, k1);
            double p = 0.0;
            int c = 0;
            for (int k = k0; k <= k1; ++k)
            {
                p += std::pow (10.0, double (spec[size_t (k)] + gain) / 10.0);
                ++c;
            }
            if (c > 0)
            {
                const float v = float (10.0 * std::log10 (p / double (c) + 1.0e-12));
                if (firstSlot) { lowsOut[b] = highsOut[b] = v; }
                else
                {
                    lowsOut[b]  = std::min (lowsOut[b], v);
                    highsOut[b] = std::max (highsOut[b], v);
                }
            }
        }
        firstSlot = false;
    }
}

// P1: limpia el estimador de ancho (historias, potencias y validez). Display-only.
void SpectrumEditor::resetWidthAnalysis()
{
    widthHistMixMid.fill (0.0f);
    widthHistMixSide.fill (0.0f);
    widthHistRefMid.fill (0.0f);
    widthHistRefSide.fill (0.0f);
    widthPowMixMid.fill (0.0);
    widthPowMixSide.fill (0.0);
    widthPowRefMid.fill (0.0);
    widthPowRefSide.fill (0.0);
    widthMixBand.fill (0.0f);
    widthRefBand.fill (0.0f);
    widthMixValid.fill (false);
    widthRefValid.fill (false);
    widthHistMixL.fill (0.0f);
    widthHistMixR.fill (0.0f);
    widthHistRefL.fill (0.0f);
    widthHistRefR.fill (0.0f);
    widthPowMixL.fill (0.0);
    widthPowMixR.fill (0.0);
    widthPowRefL.fill (0.0);
    widthPowRefR.fill (0.0);
    widthMixBal.fill (0.0f);
    widthRefBal.fill (0.0f);
    widthBandHz.fill (0.0f);
    stereoData.nBands = 0;
    widthBinBand.clear();
    widthMapCount = 0;
    widthMapSig = -1;
    widthMapRate = 0.0;
}

void SpectrumEditor::exportGraphCsv()
{
    std::vector<float> centres, mixRms, mixPeak, refRms, refPeak;
    const bool hasRef = processor.hasLoadedReference();

    if (shouldUseRta() && ! rtaLive.getBandCentersHz().empty())
    {
        const auto& rc = rtaLive.getBandCentersHz();
        const int n = std::min (512, int (rc.size()));
        centres.assign (rc.begin(), rc.begin() + n);
        mixRms.assign (bandSmoothed.begin(), bandSmoothed.begin() + n);
        mixPeak.assign (bandPeak.begin(), bandPeak.begin() + n);
        refRms.assign (referenceBandSmoothed.begin(), referenceBandSmoothed.begin() + n);
        refPeak.assign (referenceBandPeak.begin(), referenceBandPeak.begin() + n);
    }
    else
    {
        int n = 0, first = 0;
        float divisions = 0.0f;
        getBandLayout (n, first, divisions);
        n = juce::jlimit (1, 512, n);
        for (int i = 0; i < n; ++i)
        {
            float low, high;
            getBandEdges (i, n, first, divisions, low, high);
            centres.push_back (std::sqrt (low * high));
            mixRms.push_back (bandSmoothed[size_t (i)]);
            mixPeak.push_back (bandPeak[size_t (i)]);
            refRms.push_back (referenceBandSmoothed[size_t (i)]);
            refPeak.push_back (referenceBandPeak[size_t (i)]);
        }
    }

    if (centres.empty())
    {
        status.setText ("Sin datos que exportar", juce::dontSendNotification);
        return;
    }

    juce::String csv = "Hz,Mix_RMS_dB,Mix_Peak_dB,Ref_RMS_dB,Ref_Peak_dB,Delta_dB\n";
    for (size_t i = 0; i < centres.size(); ++i)
    {
        const float mr = mixRms[i], mp = mixPeak[i];
        const float rr = refRms[i], rp = refPeak[i];
        const bool mixOk = mr > -100.0f;
        const bool refOk = hasRef && rr > -100.0f;
        csv << juce::String (centres[i], 2) << ','
            << (mixOk ? juce::String (mr, 2) : juce::String()) << ','
            << (mixOk && mp > -100.0f ? juce::String (mp, 2) : juce::String()) << ','
            << (refOk ? juce::String (rr, 2) : juce::String()) << ','
            << (refOk && rp > -100.0f ? juce::String (rp, 2) : juce::String()) << ','
            << (mixOk && refOk ? juce::String (mr - rr, 2) : juce::String()) << '\n';
    }

    chooser = std::make_unique<juce::FileChooser> (
        "Guardar CSV",
        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
            .getChildFile ("Ultimate Reference "
                           + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S") + ".csv"),
        "*.csv");
    juce::Component::SafePointer<SpectrumEditor> safe (this);
    const juce::String text = csv;
    chooser->launchAsync (juce::FileBrowserComponent::saveMode
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe, text] (const juce::FileChooser& c)
    {
        if (! safe) return;
        const auto file = c.getResult();
        if (file == juce::File()) return;
        if (! file.replaceWithText (text))
        {
            safe->status.setText ("No se pudo escribir el CSV", juce::dontSendNotification);
            return;
        }
        safe->status.setText ("CSV exportado: " + file.getFileName(), juce::dontSendNotification);
    });
}

void SpectrumEditor::rebuildReferenceSelector()
{
    refs.clear (juce::dontSendNotification);
    const int count = processor.referenceCount();
    for (int i = 0; i < count; ++i)
    {
        const auto name = processor.referenceName (i);
        const auto text = name.isNotEmpty()
            ? name
            : ("Ranura " + juce::String (i + 1) + " (vac\xc3\xad" "a)");
        refs.addItem (text, i + 1);
    }

    const int activeIndex = processor.activeReferenceIndex();
    if (activeIndex >= 0)
        refs.setSelectedId (activeIndex + 1, juce::dontSendNotification);
    else
        refs.setSelectedId (0, juce::dontSendNotification);

    referenceSlots.refresh();
}

void SpectrumEditor::showReferencePane (bool shouldShow)
{
    if (referencePaneOpen == shouldShow)
    {
        if (referenceWindow != nullptr)
            referenceWindow->setVisible (shouldShow);
        referenceSlots.setPaneOpen (shouldShow);
        return;
    }

    referencePaneOpen = shouldShow;
    referenceSlots.setPaneOpen (shouldShow);

    if (shouldShow)
    {
        if (referenceWindow == nullptr && getPeer() != nullptr)
            createReferenceWindow();

        referencePanel.refreshFromProcessor();

        if (referenceWindow != nullptr)
        {
            referenceWindow->setVisible (true);
            referenceWindow->toFront (true);
        }
    }
    else if (referenceWindow != nullptr)
    {
        referenceWindow->setVisible (false);
    }

    repaint();
}

void SpectrumEditor::createReferenceWindow()
{
    referenceWindow = std::make_unique<ReferenceWindow> (*this, referencePanel);

    const auto ed = getScreenBounds();
    const auto* disp = juce::Desktop::getInstance().getDisplays().getDisplayForRect (ed);
    const auto area = disp != nullptr ? disp->userArea : juce::Rectangle<int> (0, 0, 1920, 1080);

    const int w = referenceWindow->getWidth();
    const int h = referenceWindow->getHeight();

    int x = ed.getX() - w - 12;
    if (x < area.getX())
        x = juce::jlimit (area.getX(), juce::jmax (area.getX(), area.getRight() - w), ed.getCentreX() - w / 2);

    const int y = juce::jlimit (area.getY(),
                                juce::jmax (area.getY(), area.getBottom() - h),
                                ed.getY() + 60);

    referenceWindow->setTopLeftPosition (x, y);
}

void SpectrumEditor::referenceWindowClosed()
{
    if (referenceWindow != nullptr)
        referenceWindow->setVisible (false);

    referencePaneOpen = false;
    referenceSlots.setPaneOpen (false);
    repaint();
}

//==============================================================================
// v0.42: pestanas de visualizacion y modo oscuro.
std::array<VizPanelBase*, 5> SpectrumEditor::vizPanelPtrs()
{
    return { &meterPanel, &phasePanel, &vuPanel, &spectroPanel, &stereoPanel };
}

// v0.69: modulos simultaneos tipo Metering (ver VU + Espectro a la vez).
// Orden de pila: Meter, Phase, VU, Spectrogram, Spectrum (el grafico).
void SpectrumEditor::applyModVisibility()
{
    const auto panels = vizPanelPtrs(); // meter, phase, vu, spectro
    panels[0]->setVisible (modVisible[0]);
    panels[1]->setVisible (modVisible[1]);
    panels[2]->setVisible (modVisible[2]);
    panels[3]->setVisible (modVisible[4]);
    panels[4]->setVisible (modVisible[5]); // Stereo Image
    // Tier B: los timers de paneles ocultos se paran (no despiertan en vacio).
    panels[0]->setPanelTimerActive (modVisible[0]);
    panels[1]->setPanelTimerActive (modVisible[1]);
    panels[2]->setPanelTimerActive (modVisible[2]);
    panels[3]->setPanelTimerActive (modVisible[4]);
    panels[4]->setPanelTimerActive (modVisible[5]); // Tier B
    vizTabBar.setShownState (modVisible);

    // v0.84: con mas de un modulo visible se quitan los textos de titulo de
    // los paneles (p. ej. "VU Meter", "Spectrum Analyzer") y los nombres de
    // la tab bar; en solitario se mantienen.
    int visCount = 0;
    for (int i = 0; i < 6; ++i)
        visCount += modVisible[i] ? 1 : 0;
    const bool multiMod = visCount > 1;
    for (auto* panel : panels)
        panel->setHideTitle (multiMod);
    vizTabBar.setNamesEnabled (! multiMod);

    // vizTab legacy (compatibilidad): primer modulo visible
    int firstVis = 3;
    for (int i = 0; i < 6; ++i)
        if (modVisible[i]) { firstVis = i; break; }
    vizTab = static_cast<VizTab> (firstVis);
    processor.vizTab.store (firstVis, std::memory_order_relaxed);

    // Controles del analizador que viven sobre el grafico: solo con Espectro visible.
    ab.setVisible (modVisible[3]);
    overlayButton.setVisible (modVisible[3]);
    deltaButton.setVisible (modVisible[3]);
    widthButton.setVisible (modVisible[3]); // P1 ancho
     brushButton.setVisible (modVisible[3]);
    repaint();
}

void SpectrumEditor::toggleModule (VizTab t)
{
    const int idx = (int) t;
    if (idx < 0 || idx > 5)
        return;

    // v0.84: se puede deseleccionar todo (el area muestra el selector de layout).
    // v0.84 fix: al ENCENDER en layout libre, el modulo va al hueco vacio mas
    // grande (antes caia en su rect guardado y el resolver lo encajaba sobre
    // los demas). Se calcula ANTES del flip (idx todavia no cuenta como ocupado).
    if (! modVisible[idx] && modFreeLayout)
        placeModuleInFreeArea (idx);
    modVisible[idx] = ! modVisible[idx];
    saveModSettings();
    applyModVisibility();
    updateVisibility(); // v0.84 fix: sin esto quedaban visibles los controles del Espectro al apagarlo
    resized();
}

void SpectrumEditor::dragModuleBoundary (int which, int dy)
{
    const int top = splitTop[which], bot = splitBot[which];
    if (top < 0 || bot < 0 || modScale <= 0.0)
        return;

    const double dh = double (dy) / modScale;
    const double newTop = juce::jmax (60.0, modHeights[top] + dh);
    const double applied = newTop - modHeights[top];
    modHeights[top] = newTop;
    modHeights[bot] = juce::jmax (60.0, modHeights[bot] - applied);
    resized();
}

void SpectrumEditor::saveModSettings()
{
    for (int i = 0; i < 6; ++i)
    {
        processor.setUiSetting (juce::String ("vizModVis") + juce::String (i), modVisible[i]);
        processor.setUiSetting (juce::String ("vizModH") + juce::String (i), modHeights[i]);
        // v0.84: layout libre 2D (rects normalizados + lock por modulo).
        const auto& nr = modRectsNorm[i];
        processor.setUiSetting (juce::String ("vizModX") + juce::String (i), double (nr.getX()));
        processor.setUiSetting (juce::String ("vizModY") + juce::String (i), double (nr.getY()));
        processor.setUiSetting (juce::String ("vizModW") + juce::String (i), double (nr.getWidth()));
        processor.setUiSetting (juce::String ("vizModHgt") + juce::String (i), double (nr.getHeight()));
    }
    processor.setUiSetting ("vizModFree", modFreeLayout);
}

void SpectrumEditor::restoreModSettings()
{
    modFreeLayout = bool (processor.getUiSetting ("vizModFree", true)); // v0.84: libre 2D por defecto

    const bool hasMod = ! processor.getUiSetting ("vizModVis3", juce::var()).isVoid();

    if (! hasMod)
    {
        // Migracion v0.68: se guardaba una sola pestana ("vizTab")
        const int oldTab = juce::jlimit (0, 4, int (processor.getUiSetting ("vizTab", 3)));
        for (int i = 0; i < 6; ++i)
            modVisible[i] = (i == oldTab);
        defaultModuleRects(); // v0.84: pila clasica como layout libre inicial
        return;
    }

    bool any = false;
    for (int i = 0; i < 6; ++i)
    {
        modVisible[i] = bool (processor.getUiSetting (juce::String ("vizModVis") + juce::String (i), false));
        const double h = double (processor.getUiSetting (juce::String ("vizModH") + juce::String (i), modHeights[i]));
        if (h > 40.0 && h < 10000.0 && std::isfinite (h)) // v0.84: estado corrupto -> altura default
            modHeights[i] = h;
        any = any || modVisible[i];
    }

    (void) any; // v0.84: sin modulos visibles se muestra el selector de layout al abrir

    // v0.84: rects/locks del layout libre; sin datos guardados, la pila
    // clasica (segun visibilidad y alturas) es el punto de partida.
    const bool haveRects = ! processor.getUiSetting ("vizModX0", juce::var()).isVoid();
    if (haveRects)
    {
        // v0.84 (auditoria): validar lo restaurado. Un estado viejo/corrupto
        // (NaN, tamanos <= 0, fuera de rango) dejaba modulos invisibles o
        // con rects imposibles; ante cualquier duda, pila default.
        std::array<juce::Rectangle<float>, 6> restored;
        bool rectsOk = true;
        for (int i = 0; i < 6; ++i)
        {
            const juce::String suf = juce::String (i);
            const double vx = double (processor.getUiSetting (juce::String ("vizModX") + suf, double (modRectsNorm[i].getX())));
            const double vy = double (processor.getUiSetting (juce::String ("vizModY") + suf, double (modRectsNorm[i].getY())));
            const double vw = double (processor.getUiSetting (juce::String ("vizModW") + suf, double (modRectsNorm[i].getWidth())));
            const double vh = double (processor.getUiSetting (juce::String ("vizModHgt") + suf, double (modRectsNorm[i].getHeight())));
            const bool finite = std::isfinite (vx) && std::isfinite (vy) && std::isfinite (vw) && std::isfinite (vh);
            const bool inRange = vx >= -2.0 && vx <= 2.0 && vy >= -2.0 && vy <= 2.0
                              && vw > 0.001 && vw <= 2.0 && vh > 0.001 && vh <= 2.0;
            if (! finite || ! inRange)
                rectsOk = false;
            restored[size_t (i)] = { float (vx), float (vy), float (vw), float (vh) };
        }
        if (rectsOk)
        {
            for (int i = 0; i < 6; ++i)
                modRectsNorm[i] = restored[size_t (i)];
        }
        else
        {
            defaultModuleRects();
        }
    }
    else
    {
        defaultModuleRects();
    }
}

// v0.80: sub-menus visuales por modulo. Cada modulo visible reserva una
// franja justo debajo de su rectangulo en la pila: Medidor (preset LUFS +
// historial + reset), Fase (modo + reset del chequeo) y Espectrograma
// (FFT/ventana/canal). El Espectro reserva su panel clasico de controles
// solo en graphView con el menu desplegado; el VU ya lleva sus chips
// (VU/PPM/RMS/LINK) dentro de su propio panel.
float SpectrumEditor::submenuHeightFor (int modIdx) const
{
    if (modIdx < 0 || modIdx > 5 || ! modVisible[modIdx])
        return 0.0f;
    if (modIdx == 0 || modIdx == 1 || modIdx == 4)
        return 26.0f;
    if (modIdx == 3 && graphView && graphMenuExpanded)
        return float (kGraphPanelHeight);
    return 0.0f;
}

float SpectrumEditor::reservedSubmenuHeight() const
{
    float h = 0.0f;
    for (int i = 0; i < 6; ++i)
        h += submenuHeightFor (i);
    return h;
}

int SpectrumEditor::phaseCorrTextWidth() const
{
    // Ancho del peor caso del label (signos + y digitos tabulares): la caja
    // de la sub-barra de Fase termina poco despues de este texto.
    return phaseCorrLabel.getFont().getStringWidth ("Corr +1.00  \u00b7  min +1.00");
}

void SpectrumEditor::layoutSubBarButtons (int modIdx, juce::Rectangle<float> bar)
{
    const int w = int (bar.getWidth());
    // v0.84 (auditoria): los items se juntan primero y se colocan al final
    // con escala proporcional si la franja es angosta. Antes cada boton
    // con x fijo mas alla del ancho del modulo quedaba invisible/cortado
    // (p. ej. Solape a x=609 en un espectrograma de 500 px).
    struct Item { juce::Component* c; int x; int width; };
    std::vector<Item> items;
    auto put = [&] (juce::Component& c, int x, int width) { items.push_back ({ &c, x, width }); };
    if (modIdx == 0)
    {
        put (meterPreset, 6, 215);
        put (meterDeltaLabel, 227, 200); // v0.84: "Delta" al target (Hist. LUFS eliminado de la sub-barra)
    }
    else if (modIdx == 1)
    {
        put (phaseModeBtn, 6, 118);
        put (phaseResetBtn, 124, 76);
        phaseModeBtn.setSegmentPosition (JoinedButton::first);
        phaseResetBtn.setSegmentPosition (JoinedButton::last);
        put (phaseCorrLabel, 212, phaseCorrTextWidth() + 8); // v0.84: ancho medido del texto real (+ slack)
    }
    else if (modIdx == 4)
    {
        put (spectroFftBtn, 6, 150);
        put (spectroWinBtn, 156, 185);
        put (spectroChanBtn, 341, 140);
        spectroFftBtn.setSegmentPosition (JoinedButton::first);
        spectroWinBtn.setSegmentPosition (JoinedButton::middle);
        spectroChanBtn.setSegmentPosition (JoinedButton::middle);
        // v0.84 opcion C: entre Canal y los botones finales va el bloque
        // de lecturas DR14/LUFS-M (se coloca despues de la escala, abajo).
        put (spectroHoldBtn, 675, 104);
        put (spectroClearBtn, 779, 96);
        spectroHoldBtn.setSegmentPosition (JoinedButton::first);
        spectroClearBtn.setSegmentPosition (JoinedButton::last);
    }

    int lastRight = 0;
    for (const auto& it : items)
        lastRight = juce::jmax (lastRight, it.x + it.width);
    const float scale = (lastRight > w && lastRight > 0) ? float (w) / float (lastRight) : 1.0f;
    for (const auto& it : items)
    {
        const int lx = juce::jlimit (0, w, int (float (it.x) * scale));
        const int iw = juce::jmax (0, juce::jmin (int (float (it.width) * scale), w - lx));
        it.c->setBounds (lx, 2, iw, 22);
    }

    if (modIdx == 4)
    {
        // v0.84 opcion C: lecturas en dos lineas de 13 px (sub-barra de 26)
        const int rx = juce::jlimit (0, w, int (499.0f * scale));
        const int rw = juce::jmax (0, juce::jmin (int (170.0f * scale), w - rx));
        spectroDrLabel.setBounds (rx, 0, rw, 13);
        spectroLufsLabel.setBounds (rx, 13, rw, 13);
    }
}

void SpectrumEditor::syncSubBarLabels()
{
    static const char* phaseModes[] = { "Lissajous", "Polar", "XY" };
    static const char* fftSizes[]   = { "2048", "4096", "8192", "16384", "32768" };
    static const char* winNames[]   = { "Hann", "Hamming", "Blackman-Harris", "Flat Top", "No window" };
    static const char* chanNames[]  = { "L+R", "L", "R" };

    const int pm = processor.uiChoice (ParamIDs::phaseScopeDisplayMode);
    if (pm != subPhaseModeIdx)
    {
        subPhaseModeIdx = pm;
        phaseModeBtn.setButtonText (juce::String (phaseModes[juce::jlimit (0, 2, pm)])); // v0.84: solo el tipo (Lissajous/Polar/XY)
    }
    const int fft = processor.uiChoice (ParamIDs::spectrogramFFTSize);
    if (fft != subSpectroFftIdx)
    {
        subSpectroFftIdx = fft;
        spectroFftBtn.setButtonText ("FFT: " + juce::String (fftSizes[juce::jlimit (0, 4, fft)]));
    }
    const int win = processor.uiChoice (ParamIDs::spectrogramFFTWindow);
    if (win != subSpectroWinIdx)
    {
        subSpectroWinIdx = win;
        spectroWinBtn.setButtonText ("Ventana: " + juce::String (winNames[juce::jlimit (0, 4, win)]));
    }
    const int chn = processor.uiChoice (ParamIDs::spectrogramChannelMode);
    if (chn != subSpectroChanIdx)
    {
        subSpectroChanIdx = chn;
        spectroChanBtn.setButtonText ("Canal: " + juce::String (chanNames[juce::jlimit (0, 2, chn)]));
    }
    // v0.84 opcion C: congelado del espectrograma (el solape quedo en
    // Ajustes; en su lugar van las lecturas DR14/LUFS-M).
    const bool holdOn = processor.uiChoice (ParamIDs::spectrogramHold) != 0;
    if (spectroHoldBtn.getToggleState() != holdOn)
    {
        spectroHoldBtn.setToggleState (holdOn, juce::dontSendNotification);
        spectroHoldBtn.setButtonText (holdOn ? scUtf8 ("Congelado") : scUtf8 ("Congelar"));
    }
    // v0.84 opcion C: DR14 + LUFS momentaneo en la sub-barra del espectrograma
    {
        const float drDb = processor.vizDrDb.load (std::memory_order_relaxed);
        const int drKey = drDb <= -99.0f ? -999999 : int (std::lround (drDb * 10.0f));
        if (drKey != lastDrKey)
        {
            lastDrKey = drKey;
            spectroDrLabel.setText (drKey == -999999
                                        ? juce::String ("DR14: --")
                                        : "DR14: " + juce::String (float (drKey) / 10.0f, 1) + " dB",
                                    juce::dontSendNotification);
        }
        const float lufsM = processor.meterLufs.load (std::memory_order_relaxed);
        const int lk = lufsM <= -70.0f ? -999999 : int (std::lround (lufsM * 10.0f));
        if (lk != lastSpectroLufsKey)
        {
            lastSpectroLufsKey = lk;
            spectroLufsLabel.setText (lk == -999999
                                          ? juce::String ("LUFS-M: --")
                                          : "LUFS-M: " + juce::String (float (lk) / 10.0f, 1),
                                      juce::dontSendNotification);
        }
    }
    // v0.84: correlacion numerica en la sub-bar de Fase
    {
        const int corrKey = int (std::lround (processor.vizCorr.load() * 100.0f));
        const int corrMinKey = int (std::lround (processor.chkCorrMin.load() * 100.0f));
        if (corrKey != lastCorrKey || corrMinKey != lastCorrMinKey)
        {
            lastCorrKey = corrKey;
            lastCorrMinKey = corrMinKey;
            auto sgn = [] (int k) { return juce::String (k >= 0 ? "+" : "") + juce::String (float (k) / 100.0f, 2); };
            phaseCorrLabel.setText ("Corr " + sgn (corrKey) + "  \u00b7  min " + sgn (corrMinKey),
                                    juce::dontSendNotification);
        }
    }
    // v0.84: distancia al target LUFS en la sub-barra del Meter ("Delta: X dB")
    {
        const float lufsI = processor.meterLufsIntegrated.load();
        juce::String t;
        if (lufsI <= -70.0f)
            t = "Delta: --";
        else
        {
            const float d = processor.uiFloat (ParamIDs::loudnessTargetLufs) - lufsI;
            t = "Delta: " + juce::String (d >= 0.0f ? "+" : "") + juce::String (d, 1) + " dB";
        }
        if (meterDeltaLabel.getText() != t)
            meterDeltaLabel.setText (t, juce::dontSendNotification);
    }
}

//==============================================================================
// v0.84: layout libre 2D de modulos. Rects normalizados al area de
// visualizacion (sobreviven al resize de la ventana), lock independiente
// por modulo, snap magnetico a bordes del area y de otros modulos (8 px).
juce::Rectangle<float> SpectrumEditor::moduleRectPx (int idx) const
{
    const auto n = modRectsNorm[size_t (idx)];
    const auto& a = lastVizArea;
    return { a.getX() + n.getX() * a.getWidth(), a.getY() + n.getY() * a.getHeight(),
             n.getWidth() * a.getWidth(), n.getHeight() * a.getHeight() };
}

void SpectrumEditor::setModuleRectNorm (int idx, juce::Rectangle<float> px)
{
    const auto& a = lastVizArea;
    if (a.getWidth() <= 0.0f || a.getHeight() <= 0.0f)
        return;
    modRectsNorm[size_t (idx)] = { (px.getX() - a.getX()) / a.getWidth(),
                                   (px.getY() - a.getY()) / a.getHeight(),
                                   px.getWidth() / a.getWidth(),
                                   px.getHeight() / a.getHeight() };
}

void SpectrumEditor::resizeModuleBy (int idx, int dwPx, int dhPx, int mask)
{
    if (idx < 0 || idx > 5 || ! modFreeLayout || lastVizArea.isEmpty())
        return;

    const auto& a = lastVizArea;
    // v0.84 (auditoria): el arrastre parte de los rects MOSTRADOS
    // (resueltos), no de los guardados: si la resolucion transitoria los
    // difiere (ventana chica), agarrar un borde no salta a otro lugar.
    // Minimos escalados igual que en el resolver (sin saltos a 190/140 px
    // en areas chicas).
    float sumMinW = 0.0f, sumMinH = 0.0f;
    for (int i = 0; i < 6; ++i)
    {
        if (! modVisible[i] && i != idx) continue;
        const float rw = i == 3 ? 190.0f : 110.0f;
        const float rh = i == 3 ? 140.0f : 70.0f;
        sumMinW += rw;
        sumMinH += rh;
    }
    const float scaleW = (sumMinW > a.getWidth() && sumMinW > 0.0f) ? a.getWidth() / sumMinW : 1.0f;
    const float scaleH = (sumMinH > a.getHeight() && sumMinH > 0.0f) ? a.getHeight() / sumMinH : 1.0f;
    auto minWOf = [&] (int i)
    {
        const float raw = i == 3 ? 190.0f : 110.0f;
        return juce::jmin (raw * scaleW, a.getWidth());
    };
    auto minHOf = [&] (int i)
    {
        const float raw = i == 3 ? 140.0f : 70.0f;
        return juce::jmin (raw * scaleH, a.getHeight());
    };
    const float minW = minWOf (idx);
    const float minH = minHOf (idx);

    auto rects = resolvedModuleRects (idx);
    const auto oldR = rects[size_t (idx)];
    auto r = oldR;

    // 1) aplicar el arrastre segun la mascara de bordes agarrados
    //    (mascara: 1 izq, 2 der, 4 arr, 8 abajo; como las ventanas de Windows)
    if (mask & 2) r.setRight (r.getRight() + float (dwPx));
    if (mask & 1) r.setX (r.getX() + float (dwPx));
    if (mask & 8) r.setBottom (r.getBottom() + float (dhPx));
    if (mask & 4) r.setY (r.getY() + float (dhPx));

    // 2) minimos y limites del area, por borde movido
    if ((mask & 2) && r.getWidth() < minW)  r.setRight (r.getX() + minW);
    if ((mask & 1) && r.getWidth() < minW)  r.setX (r.getRight() - minW);
    if ((mask & 8) && r.getHeight() < minH) r.setBottom (r.getY() + minH);
    if ((mask & 4) && r.getHeight() < minH) r.setY (r.getBottom() - minH);
    if ((mask & 2) && r.getRight() > a.getRight())   r.setRight (a.getRight());
    if ((mask & 1) && r.getX() < a.getX())           r.setX (a.getX());
    if ((mask & 8) && r.getBottom() > a.getBottom()) r.setBottom (a.getBottom());
    if ((mask & 4) && r.getY() < a.getY())           r.setY (a.getY());

    // 3) snap magnetico de los bordes movidos (area y vecinos)
    std::vector<float> candX { a.getX(), a.getRight() }, candY { a.getY(), a.getBottom() };
    for (int j = 0; j < 6; ++j)
    {
        if (j == idx || ! modVisible[j]) continue;
        const auto o = rects[size_t (j)];
        candX.push_back (o.getX()); candX.push_back (o.getRight());
        candY.push_back (o.getY()); candY.push_back (o.getBottom());
    }
    const float snapT = 8.0f;
    if (mask & 2)
        for (float c : candX)
            if (std::abs (r.getRight() - c) <= snapT && c - r.getX() >= minW) r.setRight (c);
    if (mask & 1)
        for (float c : candX)
            if (std::abs (r.getX() - c) <= snapT && r.getRight() - c >= minW) r.setX (c);
    if (mask & 8)
        for (float c : candY)
            if (std::abs (r.getBottom() - c) <= snapT && c - r.getY() >= minH) r.setBottom (c);
    if (mask & 4)
        for (float c : candY)
            if (std::abs (r.getY() - c) <= snapT && r.getBottom() - c >= minH) r.setY (c);

    // 4) divisor compartido: el vecino pegado al borde arrastrado sigue el
    //    movimiento (si el protagonista crece hacia el, se achica; si se
    //    aleja, crece y cierra el hueco). Respeta minimos, bloqueos y area.
    auto spanOverlap = [] (float a0, float a1, float b0, float b1)
    {
        return juce::jmin (a1, b1) - juce::jmax (a0, b0);
    };
    auto nearEdgeOf = [] (const juce::Rectangle<float>& o, int borde)
    {
        return borde == 0 ? o.getX() : borde == 1 ? o.getRight() : borde == 2 ? o.getY() : o.getBottom();
    };
    auto farEdgeOf = [] (const juce::Rectangle<float>& o, int borde)
    {
        return borde == 0 ? o.getRight() : borde == 1 ? o.getX() : borde == 2 ? o.getBottom() : o.getY();
    };
    auto abutted = [&] (const juce::Rectangle<float>& o, int borde, float oldCoord)
    {
        if (std::abs (nearEdgeOf (o, borde) - oldCoord) > 1.5f)
            return false;
        return borde <= 1 ? spanOverlap (r.getY(), r.getBottom(), o.getY(), o.getBottom()) > 2.0f
                          : spanOverlap (r.getX(), r.getRight(), o.getX(), o.getRight()) > 2.0f;
    };
    auto followEdge = [&] (int borde) // 0 der, 1 izq, 2 abajo, 3 arr
    {
        const float oldCoord = borde == 0 ? oldR.getRight() : borde == 1 ? oldR.getX()
                               : borde == 2 ? oldR.getBottom() : oldR.getY();
        const float newCoord = borde == 0 ? r.getRight() : borde == 1 ? r.getX()
                               : borde == 2 ? r.getBottom() : r.getY();
        float d = newCoord - oldCoord;
        if (std::abs (d) < 0.01f)
            return;
        const bool protIsMax = (borde == 0 || borde == 2);
        const bool intrudes = protIsMax ? (d > 0.0f) : (d < 0.0f);
        const float areaLo = borde <= 1 ? a.getX() : a.getY();
        const float areaHi = borde <= 1 ? a.getRight() : a.getBottom();

        float allowed = d; // fase A: cuanto puede moverse el divisor
        for (int j = 0; j < 6; ++j)
        {
            if (j == idx || ! modVisible[j]) continue;
            const auto& o = rects[size_t (j)];
            if (! abutted (o, borde, oldCoord)) continue;
            // v0.84 (auditoria): el espectrograma esta ANCLADO: si el que se
            // arrastra es otro modulo, el divisor no lo empuja (el que se
            // recorta es el protagonista, fase B). El espectrograma solo se
            // mueve cuando lo arrastra el usuario a el mismo.
            if (j == kSpectroMod && idx != kSpectroMod)
            {
                allowed = 0.0f;
                continue;
            }
            const float minS = borde <= 1 ? minWOf (j) : minHOf (j);
            float cand = nearEdgeOf (o, borde) + allowed;
            if (intrudes) // el vecino se achica: respetar su minimo
                cand = protIsMax ? juce::jmin (cand, farEdgeOf (o, borde) - minS)
                                 : juce::jmax (cand, farEdgeOf (o, borde) + minS);
            else // el vecino crece hacia el hueco: respetar el area
                cand = protIsMax ? juce::jmax (cand, areaLo) : juce::jmin (cand, areaHi);
            allowed = cand - nearEdgeOf (o, borde);
        }
        if (std::abs (allowed - d) > 0.01f) // fase B: recortar al protagonista
        {
            if (borde == 0) r.setRight (r.getRight() - (d - allowed));
            else if (borde == 1) r.setX (r.getX() - (d - allowed));
            else if (borde == 2) r.setBottom (r.getBottom() - (d - allowed));
            else r.setY (r.getY() - (d - allowed));
            d = allowed;
        }
        for (int j = 0; j < 6; ++j) // fase C: mover a los vecinos desbloqueados
        {
            if (j == idx || ! modVisible[j]) continue;
            auto& o = rects[size_t (j)];
            if (! abutted (o, borde, oldCoord)) continue;
            const float ne = nearEdgeOf (o, borde) + d;
            // v0.84 (auditoria): ANTES solo se movia el borde cercano
            // (setX/setY trasladan el rect entero): el vecino se desplazaba
            // en vez de achicarse/agrandarse, salia del area o dejaba huecos
            // y el resolver tenia que salir a apagar incendios. Ahora el
            // borde LEJANO queda fijo y el vecino se achica o crece de verdad.
            const float farE = farEdgeOf (o, borde);
            if (borde == 0)      o.setBounds (ne, o.getY(), juce::jmax (1.0f, farE - ne), o.getHeight());
            else if (borde == 1) o.setBounds (farE, o.getY(), juce::jmax (1.0f, ne - farE), o.getHeight());
            else if (borde == 2) o.setBounds (o.getX(), ne, o.getWidth(), juce::jmax (1.0f, farE - ne));
            else                 o.setBounds (o.getX(), farE, o.getWidth(), juce::jmax (1.0f, ne - farE));
        }
    };
    if (mask & 2) followEdge (0);
    if (mask & 1) followEdge (1);
    if (mask & 8) followEdge (2);
    if (mask & 4) followEdge (3);

    // 5) guardar protagonista y seguidores; encaje final sin solapes
    rects[size_t (idx)] = r;
    for (int i = 0; i < 6; ++i)
        if (modVisible[i])
            setModuleRectNorm (i, rects[size_t (i)]);
    resolveModuleOverlaps (idx);
    staticLayerSig = 0; // v0.84: regenera la capa estatica (sin fantasmas al mover)
    resized();
    repaint();
}

void SpectrumEditor::placeModuleInFreeArea (int idx)
{
    // v0.84 fix: busca el rectangulo vacio mas grande del area de visualizacion
    // (restando los rects resueltos de los modulos ya visibles) y ubica ahi el
    // modulo que se esta encendiendo, con su tamano guardado clampeado al hueco.
    if (idx < 0 || idx > 5 || ! modFreeLayout || lastVizArea.isEmpty())
        return;

    const auto& a = lastVizArea;
    if (a.getWidth() <= 0.0f || a.getHeight() <= 0.0f)
        return;

    int visCount = 0;
    for (int i = 0; i < 6; ++i)
        if (modVisible[i] && i != idx)
            ++visCount;
    if (visCount == 0)
        return; // area vacia: el modulo usa su rect guardado tal cual

    const auto disp = resolvedModuleRects (-1);

    // Minimos escalados igual que el resolver (para que el hueco elegido
    // siempre sea realizable sin solapes).
    float sumMinW = 0.0f, sumMinH = 0.0f;
    for (int i = 0; i < 6; ++i)
    {
        if (! modVisible[i] && i != idx) continue;
        sumMinW += i == 3 ? 190.0f : 110.0f;
        sumMinH += i == 3 ? 140.0f : 70.0f;
    }
    const float scaleW = (sumMinW > a.getWidth() && sumMinW > 0.0f) ? a.getWidth() / sumMinW : 1.0f;
    const float scaleH = (sumMinH > a.getHeight() && sumMinH > 0.0f) ? a.getHeight() / sumMinH : 1.0f;
    const float minW = juce::jmin ((idx == 3 ? 190.0f : 110.0f) * scaleW, a.getWidth());
    const float minH = juce::jmin ((idx == 3 ? 140.0f : 70.0f) * scaleH, a.getHeight());

    // Resta cada ocupado de la lista de libres (guillotina simple).
    std::vector<juce::Rectangle<float>> freeRects { a };
    auto subtractRect = [] (std::vector<juce::Rectangle<float>>& rects, juce::Rectangle<float> occ)
    {
        std::vector<juce::Rectangle<float>> out;
        for (const auto fr : rects)
        {
            if (! fr.intersects (occ))
            {
                out.push_back (fr);
                continue;
            }
            const float ix0 = juce::jmax (fr.getX(), occ.getX()), ix1 = juce::jmin (fr.getRight(), occ.getRight());
            const float iy0 = juce::jmax (fr.getY(), occ.getY()), iy1 = juce::jmin (fr.getBottom(), occ.getBottom());
            auto add = [&out] (juce::Rectangle<float> r)
            {
                if (r.getWidth() > 1.0f && r.getHeight() > 1.0f)
                    out.push_back (r);
            };
            add ({ fr.getX(), fr.getY(), occ.getX() - fr.getX(), fr.getHeight() });            // izquierda
            add ({ occ.getRight(), fr.getY(), fr.getRight() - occ.getRight(), fr.getHeight() }); // derecha
            add ({ ix0, fr.getY(), ix1 - ix0, occ.getY() - fr.getY() });                        // arriba (centro)
            add ({ ix0, occ.getBottom(), ix1 - ix0, fr.getBottom() - occ.getBottom() });        // abajo (centro)
        }
        rects.swap (out);
    };
    for (int i = 0; i < 6; ++i)
        if (modVisible[i] && i != idx)
            subtractRect (freeRects, disp[size_t (i)]);

    // Hueco mas grande que quepa el minimo del modulo. Prioridad a los de la
    // fila superior (tocan el borde de arriba del area): es el hueco "al lado"
    // del modulo minimizado que el usuario ve vacio a la derecha.
    juce::Rectangle<float> best;
    float bestArea = 0.0f;
    auto consider = [&] (bool topRowOnly)
    {
        for (const auto& fr : freeRects)
        {
            if (fr.getWidth() < minW || fr.getHeight() < minH)
                continue;
            if (topRowOnly && fr.getY() > a.getY() + 1.0f)
                continue;
            const float ar = fr.getWidth() * fr.getHeight();
            if (ar > bestArea)
            {
                bestArea = ar;
                best = fr;
            }
        }
    };
    consider (true);
    if (best.isEmpty())
        consider (false);
    if (best.isEmpty())
        return; // sin hueco realizable: queda el rect guardado y resuelve el resolver

    const auto stored = moduleRectPx (idx);
    const float w = stored.getWidth() > 0.0f ? juce::jlimit (minW, best.getWidth(), stored.getWidth())
                                             : best.getWidth();
    const float h = stored.getHeight() > 0.0f ? juce::jlimit (minH, best.getHeight(), stored.getHeight())
                                              : best.getHeight();
    setModuleRectNorm (idx, { best.getX(), best.getY(), w, h });
}

std::array<juce::Rectangle<float>, 6> SpectrumEditor::resolvedModuleRects (int protagonist)
{
    std::array<juce::Rectangle<float>, 6> rects;
    for (int i = 0; i < 6; ++i)
        rects[size_t (i)] = moduleRectPx (i);

    if (lastVizArea.isEmpty())
        return rects;

    const auto& a = lastVizArea;
    auto rawMinW = [] (int i) { return i == 3 ? 190.0f : 110.0f; };
    auto rawMinH = [] (int i) { return i == 3 ? 140.0f : 70.0f; };
    // v0.84 (auditoria): minimos ESCALADOS al area. Con los minimos crudos,
    // en ventanas chicas la suma de minimos superaba el area y el solape era
    // geometricamente inevitable (el resolver se rendia en silencio).
    // Escalando proporcionalmente, la suma de minimos siempre entra.
    float sumMinW = 0.0f, sumMinH = 0.0f;
    for (int i = 0; i < 6; ++i)
        if (modVisible[i]) { sumMinW += rawMinW (i); sumMinH += rawMinH (i); }
    const float scaleW = (sumMinW > a.getWidth() && sumMinW > 0.0f) ? a.getWidth() / sumMinW : 1.0f;
    const float scaleH = (sumMinH > a.getHeight() && sumMinH > 0.0f) ? a.getHeight() / sumMinH : 1.0f;
    auto minWOf = [&] (int i) { return juce::jmin (rawMinW (i) * scaleW, a.getWidth()); };
    auto minHOf = [&] (int i) { return juce::jmin (rawMinH (i) * scaleH, a.getHeight()); };

    for (int i = 0; i < 6; ++i)
    {
        auto r = rects[size_t (i)];
        // v0.84 (auditoria): rect corrupto (NaN/inf desde un estado viejo)
        // -> esquina del area con tamano minimo: nunca un modulo invisible.
        if (! std::isfinite (r.getX()) || ! std::isfinite (r.getY())
            || ! std::isfinite (r.getWidth()) || ! std::isfinite (r.getHeight()))
            r = { a.getX(), a.getY(), minWOf (i), minHOf (i) };
        // Mismo clamp que la visualizacion en layoutModules (minimos
        // escalados + dentro del area): lo resuelto coincide con lo dibujado.
        r.setWidth (juce::jmin (a.getWidth(), juce::jmax (r.getWidth(), minWOf (i))));
        r.setHeight (juce::jmin (a.getHeight(), juce::jmax (r.getHeight(), minHOf (i))));
        r.setX (juce::jlimit (a.getX(), juce::jmax (a.getX(), a.getRight() - r.getWidth()), r.getX()));
        r.setY (juce::jlimit (a.getY(), juce::jmax (a.getY(), a.getBottom() - r.getHeight()), r.getY()));
        rects[size_t (i)] = r;
    }

    auto overlaps = [] (const juce::Rectangle<float>& p, const juce::Rectangle<float>& q)
    {
        const auto in = p.getIntersection (q);
        return in.getWidth() > 1.0f && in.getHeight() > 1.0f;
    };

    // v0.84: coloca a la victima entera de un lado del otro (eje 0=X, 1=Y;
    // ladoBajo = queda antes del otro en ese eje). Si al apoyar el borde
    // cercano el tamano cae bajo el minimo, extiende el borde lejano sin
    // salir del area. True si logro separarlos en ese eje.
    auto tryPlace = [&] (int victim, int other, int axis, bool ladoBajo) -> bool
    {
        auto& v = rects[size_t (victim)];
        const auto& o = rects[size_t (other)];
        const bool esX = axis == 0;
        const float vLo = esX ? v.getX() : v.getY();
        const float vHi = esX ? v.getRight() : v.getBottom();
        const float oLo = esX ? o.getX() : o.getY();
        const float oHi = esX ? o.getRight() : o.getBottom();
        const float minS = esX ? minWOf (victim) : minHOf (victim);
        const float areaLo = esX ? a.getX() : a.getY();
        const float areaHi = esX ? a.getRight() : a.getBottom();

        float nLo, nHi;
        if (ladoBajo)
        {
            nHi = oLo;
            nLo = juce::jmin (vLo, nHi - minS);
            if (nLo < areaLo)
                nLo = areaLo;
        }
        else
        {
            nLo = oHi;
            nHi = juce::jmax (vHi, nLo + minS);
            if (nHi > areaHi)
                nHi = areaHi;
        }
        if (nHi - nLo < minS)
            return false;
        if (std::abs (nLo - vLo) < 0.01f && std::abs (nHi - vHi) < 0.01f)
            return false; // no se movio nada

        if (esX) { v.setX (nLo); v.setWidth (nHi - nLo); }
        else     { v.setY (nLo); v.setHeight (nHi - nLo); }
        return true;
    };

    for (int pass = 0; pass < 16; ++pass)
    {
        bool changed = false;
        for (int p = 0; p < 6; ++p)
        {
            if (! modVisible[p]) continue;
            for (int q = p + 1; q < 6; ++q)
            {
                if (! modVisible[q]) continue;
                auto& rp = rects[size_t (p)];
                auto& rq = rects[size_t (q)];
                if (! overlaps (rp, rq)) continue;
                const auto in = rp.getIntersection (rq);
                const int axisSmall = in.getWidth() <= in.getHeight() ? 0 : 1;

                int first = -1, second = -1;
                if (protagonist == p)      { first = q; second = p; }
                else if (protagonist == q) { first = p; second = q; }
                else // al cargar: pierde el modulo invadido por el borde cercano
                {
                    first = q; second = p;
                    if (rq.getY() > rp.getY() && rq.getY() < rp.getBottom())
                        { first = q; second = p; }
                    else if (rp.getY() > rq.getY() && rp.getY() < rq.getBottom())
                        { first = p; second = q; }
                    else if (rq.getX() > rp.getX() && rq.getX() < rp.getRight())
                        { first = q; second = p; }
                    else if (rp.getX() > rq.getX() && rp.getX() < rq.getRight())
                        { first = p; second = q; }
                }

                // v0.84 (auditoria): espectrograma ANCLADO. Salvo que el
                // protagonista sea el propio espectrograma (lo esta
                // redimensionando el usuario), el espectrograma nunca es la
                // victima: los demas modulos se reacomodan a su alrededor.
                // (Queda como ultimo recurso en la segunda vuelta si el otro
                // no entra en ningun lado sin moverlo.)
                if (protagonist != kSpectroMod)
                {
                    if (p == kSpectroMod)      { first = q; second = p; }
                    else if (q == kSpectroMod) { first = p; second = q; }
                }

                auto ladoNatural = [&] (int victim, int other, int axis)
                {
                    const auto& v = rects[size_t (victim)];
                    const auto& o = rects[size_t (other)];
                    return axis == 0 ? (v.getCentreX() <= o.getCentreX())
                                     : (v.getCentreY() <= o.getCentreY());
                };

                const int victims[2] = { first, second };
                bool done = false;
                for (int vi = 0; vi < 2 && ! done; ++vi)
                {
                    const int victim = victims[vi];
                    // v0.84: anclaje estricto del espectrograma (ver arriba):
                    // ni como segunda opcion se lo mueve en las pasadas; solo
                    // cede en el fallback de apilado de areas imposibles.
                    if (victim == kSpectroMod && protagonist != kSpectroMod)
                        continue;
                    const int other = victim == p ? q : p;
                    const int axes[2] = { axisSmall, 1 - axisSmall };
                    for (int ai = 0; ai < 2 && ! done; ++ai)
                    {
                        const int axis = axes[ai];
                        const bool lado = ladoNatural (victim, other, axis);
                        done = tryPlace (victim, other, axis, lado)
                            || tryPlace (victim, other, axis, ! lado);
                    }
                }
                if (done)
                    changed = true;
            }
        }
        if (! changed)
            break;
    }

    // v0.84 (auditoria): GARANTIA final. Si despues de las pasadas quedara
    // algun solape (area imposible), se apila todo en vertical respetando
    // los minimos escalados: por construccion la suma de minimos entra en
    // el area, asi que este fallback nunca deja solapes. Es el ultimo
    // recurso visual (solo se ve en ventanas extremas); en uso normal el
    // resolver de arriba ya separo todo sin tocar el acomodo 2D.
    {
        bool anyOverlap = false;
        for (int p = 0; p < 6 && ! anyOverlap; ++p)
        {
            if (! modVisible[p]) continue;
            for (int q = p + 1; q < 6; ++q)
                if (modVisible[q] && overlaps (rects[size_t (p)], rects[size_t (q)]))
                    { anyOverlap = true; break; }
        }
        if (anyOverlap)
        {
            // v0.84 (auditoria): ANCLAJE en el fallback. Si el espectrograma
            // esta visible y no es el protagonista, queda FIJO y los demas
            // se apilan en las franjas libres a su alrededor (arriba/abajo/
            // izquierda/derecha), achicandose si hace falta: la garantia
            // "sin solapes" se mantiene sin moverlo. Solo si el
            // espectrograma llena toda el area (sin franjas) se usa la
            // pila global de abajo, que si lo mueve.
            bool pinned = false;
            if (modVisible[kSpectroMod] && protagonist != kSpectroMod)
            {
                const auto sp = rects[size_t (kSpectroMod)];
                const std::array<juce::Rectangle<float>, 4> strips = { {
                    { a.getX(), a.getY(), a.getWidth(), juce::jmax (0.0f, sp.getY() - a.getY()) },
                    { a.getX(), sp.getBottom(), a.getWidth(), juce::jmax (0.0f, a.getBottom() - sp.getBottom()) },
                    { a.getX(), sp.getY(), juce::jmax (0.0f, sp.getX() - a.getX()), sp.getHeight() },
                    { sp.getRight(), sp.getY(), juce::jmax (0.0f, a.getRight() - sp.getRight()), sp.getHeight() }
                } };
                int bestStrip = 0;
                float bestArea = -1.0f;
                for (int si = 0; si < 4; ++si)
                {
                    const float ar = strips[size_t (si)].getWidth() * strips[size_t (si)].getHeight();
                    if (ar > bestArea) { bestArea = ar; bestStrip = si; }
                }
                if (bestArea > 0.0f)
                {
                    int stripOf[6] = { -1, -1, -1, -1, -1, -1 };
                    int stripCount[4] = { 0, 0, 0, 0 };
                    int stripPlaced[4] = { 0, 0, 0, 0 };
                    float stripDesH[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
                    for (int i = 0; i < 6; ++i)
                    {
                        if (i == kSpectroMod || ! modVisible[i]) continue;
                        const auto c = rects[size_t (i)].getCentre();
                        int si = bestStrip;
                        if (c.getY() < sp.getY()) si = 0;
                        else if (c.getY() > sp.getBottom()) si = 1;
                        else if (c.getX() < sp.getX()) si = 2;
                        else if (c.getX() > sp.getRight()) si = 3;
                        if (strips[size_t (si)].getWidth() <= 0.0f || strips[size_t (si)].getHeight() <= 0.0f)
                            si = bestStrip;
                        stripOf[i] = si;
                        ++stripCount[si];
                        stripDesH[si] += rects[size_t (i)].getHeight();
                    }
                    float placedY[4] = { strips[0].getY(), strips[1].getY(), strips[2].getY(), strips[3].getY() };
                    for (int i = 0; i < 6; ++i)
                    {
                        const int si = stripOf[i];
                        if (si < 0) continue;
                        const auto& st = strips[size_t (si)];
                        float hh = 0.0f;
                        if (stripPlaced[si] + 1 >= stripCount[si])
                            hh = juce::jmax (0.0f, st.getBottom() - placedY[si]);
                        else if (stripDesH[si] > 0.0f)
                            hh = rects[size_t (i)].getHeight() / stripDesH[si] * st.getHeight();
                        else
                            hh = st.getHeight() / float (juce::jmax (1, stripCount[si]));
                        rects[size_t (i)] = { st.getX(), placedY[si], st.getWidth(), hh };
                        placedY[si] += hh;
                        ++stripPlaced[si];
                    }
                    pinned = true;
                }
            }

            if (! pinned)
            {
float sumBase = 0.0f, sumExtra = 0.0f;
            for (int i = 0; i < 6; ++i)
                if (modVisible[i])
                {
                    sumBase += minHOf (i);
                    sumExtra += juce::jmax (0.0f, rects[size_t (i)].getHeight() - minHOf (i));
                }
            const float frac = sumExtra > 0.0f ? juce::jmax (0.0f, a.getHeight() - sumBase) / sumExtra : 0.0f;
            float yy = a.getY();
            int lastVis = -1;
            for (int i = 0; i < 6; ++i)
                if (modVisible[i]) lastVis = i;
            for (int i = 0; i < 6; ++i)
            {
                if (! modVisible[i]) continue;
                float hh = minHOf (i) + juce::jmax (0.0f, rects[size_t (i)].getHeight() - minHOf (i)) * frac;
                if (i == lastVis)
                    hh = juce::jmax (minHOf (i), a.getBottom() - yy);
                rects[size_t (i)] = { a.getX(), yy, a.getWidth(), hh };
                yy += hh;
            }
        }
            }
        }

    return rects;
}

void SpectrumEditor::resolveModuleOverlaps (int protagonist)
{
    if (lastVizArea.isEmpty())
        return;
    const auto rects = resolvedModuleRects (protagonist);
    for (int i = 0; i < 6; ++i)
        if (modVisible[i] && rects[size_t (i)] != moduleRectPx (i))
            setModuleRectNorm (i, rects[size_t (i)]);
}

void SpectrumEditor::setHoveredModule (int idx, bool entered)
{
    auto apply = [this] (int m, bool on)
    {
        if (m < 0 || m > 5)
            return;
        for (auto& zh : modResizeZones[size_t (m)])
        {
            zh.moduleHighlighted = on;
            zh.repaint();
        }
    };

    if (entered)
    {
        if (hoveredModule == idx)
            return;
        apply (hoveredModule, false);
        hoveredModule = idx;
        apply (idx, true);
    }
    else if (hoveredModule == idx)
    {
        hoveredModule = -1;
        apply (idx, false);
    }
}

void SpectrumEditor::resetModuleLayout()
{
    defaultModuleRects();
    saveModSettings();
    resized();
}

void SpectrumEditor::defaultModuleRects()
{
    // Pila vertical clasica sobre los modulos visibles (punto de partida y
    // reset): alturas proporcionales a modHeights, ancho completo.
    double sum = 0.0;
    for (int i = 0; i < 6; ++i)
        if (modVisible[i])
            sum += modHeights[i];
    if (sum <= 0.0)
        return;

    float y = 0.0f;
    for (int i = 0; i < 6; ++i)
    {
        if (! modVisible[i]) continue;
        const float hh = float (modHeights[i] / sum);
        modRectsNorm[size_t (i)] = { 0.0f, y, 1.0f, hh };
        y += hh;
    }
}

//==============================================================================
// v0.84: plantillas de layout estilo Snap (Windows 11). Indices de modulo:
// 0 Meter, 1 Phase, 2 VU, 3 Espectro, 4 Spectrogram.
const std::array<LayoutTemplateDef, 6>& SpectrumEditor::layoutTemplateDefs() const
{
    static const std::array<LayoutTemplateDef, 6> defs = []
    {
        std::array<LayoutTemplateDef, 6> d {};
        auto R = [] (float x, float y, float w, float h) { return juce::Rectangle<float> (x, y, w, h); };

        d[0].name = "Espectro solo";
        d[0].vis = { false, false, false, true, false, false };
        d[0].rects[3] = R (0.0f, 0.0f, 1.0f, 1.0f);

        d[1].name = "Espectro + VU";
        d[1].vis = { false, false, true, true, false, false };
        d[1].rects[3] = R (0.0f, 0.0f, 1.0f, 0.66f);
        d[1].rects[2] = R (0.0f, 0.66f, 1.0f, 0.34f);

        d[2].name = "Espectro | VU";
        d[2].vis = { false, false, true, true, false, false };
        d[2].rects[3] = R (0.0f, 0.0f, 0.62f, 1.0f);
        d[2].rects[2] = R (0.62f, 0.0f, 0.38f, 1.0f);

        d[3].name = "Espectro + Meter + VU";
        d[3].vis = { true, false, true, true, false, false };
        d[3].rects[3] = R (0.0f, 0.0f, 1.0f, 0.54f);
        d[3].rects[0] = R (0.0f, 0.54f, 1.0f, 0.19f);
        d[3].rects[2] = R (0.0f, 0.73f, 1.0f, 0.27f);

        d[4].name = "Espectro + columna";
        d[4].vis = { true, true, true, true, false, false };
        d[4].rects[3] = R (0.0f, 0.0f, 0.6f, 1.0f);
        d[4].rects[0] = R (0.6f, 0.0f, 0.4f, 0.33f);
        d[4].rects[2] = R (0.6f, 0.33f, 0.4f, 0.34f);
        d[4].rects[1] = R (0.6f, 0.67f, 0.4f, 0.33f);

        d[5].name = "Todos (pila)";
        d[5].vis = { true, true, true, true, true, true };
        d[5].rects[0] = R (0.0f, 0.0f, 1.0f, 0.15f);
        d[5].rects[1] = R (0.0f, 0.15f, 1.0f, 0.15f);
        d[5].rects[2] = R (0.0f, 0.30f, 1.0f, 0.24f);
        d[5].rects[4] = R (0.0f, 0.54f, 1.0f, 0.13f);
        d[5].rects[5] = R (0.0f, 0.67f, 1.0f, 0.15f);
        d[5].rects[3] = R (0.0f, 0.82f, 1.0f, 0.18f);

        return d;
    }();
    return defs;
}

void SpectrumEditor::applyLayoutTemplate (int t)
{
    const auto& defs = layoutTemplateDefs();
    if (t < 0 || t >= int (defs.size()))
        return;

    const auto& d = defs[size_t (t)];
    modFreeLayout = true; // las plantillas son posiciones libres
    for (int i = 0; i < 6; ++i)
    {
        modVisible[i] = d.vis[size_t (i)];
        if (d.vis[size_t (i)])
            modRectsNorm[size_t (i)] = d.rects[size_t (i)];
    }
    saveModSettings();
    applyModVisibility();
    updateVisibility(); // v0.84 fix: las plantillas tambien deben ocultar el panel del Espectro si no va
    resized();
}

void SpectrumEditor::showLayoutChooser()
{
    for (int i = 0; i < 6; ++i)
        modVisible[i] = false;
    saveModSettings();
    applyModVisibility();
    updateVisibility(); // v0.84 fix: sin modulos no debe quedar flotando el panel del Espectro
    resized(); // layoutModules muestra el selector sin modulos
}

juce::Rectangle<float> SpectrumEditor::layoutModules (juce::Rectangle<float> area)
{
    const auto panels = vizPanelPtrs(); // meter, phase, vu, spectro
    const int panelOfMod[6] = { 0, 1, 2, -1, 3, 4 }; // Spectrum(3) = rect del grafico

    // v0.80: las franjas de sub-menu se reubican en cada layout.
    meterSubBar.setVisible (false);
    phaseSubBar.setVisible (false);
    spectroSubBar.setVisible (false);
    spectrumBarRect = {};

    lastVizArea = area;

    {
        int visCountAll = 0;
        for (int i = 0; i < 6; ++i)
            visCountAll += modVisible[i] ? 1 : 0;
        layoutChooser.setVisible (visCountAll == 0); // v0.84: selector estilo Snap
        if (visCountAll == 0)
        {
            layoutChooser.setBounds (area.toType<int>());
            layoutChooser.toFront (false);
        }
    }

    if (modFreeLayout)
    {
        // v0.84: cada modulo visible ocupa su rect libre (normalizado);
        // las sub-barras van DENTRO del rect (Meter/Phase arriba, como en
        // la pila; Spectrograma abajo) y el panel de secciones del Espectro
        // abajo de su grafico, dentro de su rect.
        for (auto& sp : modSplitters)
            sp.setVisible (false);

        juce::Rectangle<float> spectrumGraph;

        // v0.84 (auditoria): la resolucion es SOLO PARA MOSTRAR. Antes se
        // persistia en cada resized(): achicar la ventana reacomodaba (y
        // guardaba) los rects, y al volver a agrandar el layout se habia
        // perdido. Los rects guardados solo cambian con acciones del
        // usuario (resize de modulo, plantillas, toggles via resolver).
        const auto dispRects = resolvedModuleRects (-1);

        for (int i = 0; i < 6; ++i)
        {
            for (auto& zh : modResizeZones[size_t (i)])
                zh.setVisible (false);
            if (! modVisible[i])
                continue;

            // v0.84 (auditoria): se confia en dispRects tal cual (ya viene
            // clampeado/resuelto; el fallback anclado puede achicar un
            // modulo bajo su minimo para no mover el espectrograma).
            // Re-expandir aca reintroduceria solapes.
            auto r = dispRects[size_t (i)];
            r.setX (juce::jlimit (area.getX(), juce::jmax (area.getX(), area.getRight() - r.getWidth()), r.getX()));
            r.setY (juce::jlimit (area.getY(), juce::jmax (area.getY(), area.getBottom() - r.getHeight()), r.getY()));

            const float subH = submenuHeightFor (i);
            if (i == 0 || i == 1)
            {
                auto& bar = i == 0 ? meterSubBar : phaseSubBar;
                auto barR = juce::Rectangle<float> (r.getX(), r.getY(), r.getWidth(), subH);
                // Fase: la caja termina tras Corr/min (212 + texto + 16);
                // sin franja vacia a la derecha hasta el borde del modulo.
                if (i == 1)
                    barR.setWidth (juce::jmin (barR.getWidth(), float (228 + phaseCorrTextWidth())));
                bar.setBounds (barR.toType<int>());
                bar.setVisible (true);
                layoutSubBarButtons (i, barR);
                panels[panelOfMod[i]]->setBounds (r.withTrimmedTop (subH).toType<int>());
            }
            else if (i == 4)
            {
                const juce::Rectangle<float> barR (r.getX(), r.getBottom() - subH, r.getWidth(), subH);
                spectroSubBar.setBounds (barR.toType<int>());
                spectroSubBar.setVisible (true);
                layoutSubBarButtons (4, barR);
                panels[panelOfMod[i]]->setBounds (r.withTrimmedBottom (subH).toType<int>());
            }
            else if (i == 3)
            {
                auto graphOuter = r;
                if (subH > 0.0f)
                {
                    spectrumBarRect = { r.getX(), r.getBottom() - subH, r.getWidth(), subH };
                    // v0.84: con altura de sobra el grafico se achica; si no,
                    // el panel se monta sobre el grafico (overlay opaco) en
                    // vez de empujar el rect sobre modulos vecinos.
                    if (r.getHeight() - subH >= 130.0f)
                        graphOuter = r.withTrimmedBottom (subH);
                }
                spectrumGraph = graphOuter;
            }
            else
            {
                panels[panelOfMod[i]]->setBounds (r.toType<int>());
            }

            // v0.84: zonas de resize invisibles en esquinas y bordes (como
            // las ventanas de Windows: sin solapa ni indicador visible).
            {
                const int cz = 18, ez = 9; // esquina / borde (v0.84: mas sensibles)
                const int x0 = int (r.getX()), y0 = int (r.getY());
                const int x1 = int (r.getRight()), y1 = int (r.getBottom());
                const int w = x1 - x0, h = y1 - y0;
                auto& zones = modResizeZones[size_t (i)];
                auto setZone = [&] (int z, int zx, int zy, int zw, int zhgt)
                {
                    zones[size_t (z)].setBounds (zx, zy, juce::jmax (0, zw), juce::jmax (0, zhgt));
                    zones[size_t (z)].setVisible (true);
                    zones[size_t (z)].toFront (false);
                };
                setZone (0, x0, y0, cz, cz);                    // NW
                setZone (1, x0 + cz, y0, w - 2 * cz, ez);       // N
                setZone (2, x1 - cz, y0, cz, cz);               // NE
                setZone (3, x1 - ez, y0 + cz, ez, h - 2 * cz);  // E
                setZone (4, x1 - cz, y1 - cz, cz, cz);          // SE
                setZone (5, x0 + cz, y1 - ez, w - 2 * cz, ez);  // S
                setZone (6, x0, y1 - cz, cz, cz);               // SW
                setZone (7, x0, y0 + cz, ez, h - 2 * cz);       // W
            }
        }

        return spectrumGraph.isEmpty() ? spectrumGraph : spectrumGraph.withTrimmedBottom (26.0f);
    }

    for (int i = 0; i < 6; ++i)
    {
        for (auto& zh : modResizeZones[size_t (i)])
            zh.setVisible (false);
    }

    double sumH = 0.0;
    for (int i = 0; i < 6; ++i)
        if (modVisible[i])
            sumH += modHeights[i];

    modScale = sumH > 1.0 ? double (area.getHeight()) / sumH : 1.0;

    for (auto& sp : modSplitters)
        sp.setVisible (false);

    juce::Rectangle<float> spectrumRect;
    float y = area.getY();
    int prevVis = -1, splitIdx = 0;

    for (int i = 0; i < 6; ++i)
    {
        if (! modVisible[i])
            continue;

        const float h = float (modHeights[i] * modScale);
        const juce::Rectangle<float> r (area.getX(), y, area.getWidth(), h);

        // v0.84: las sub-barras del Meter (preset Streaming / Hist. / Reset
        // LUFS) y de Phase (Modo / Reset fase) van ARRIBA de su modulo,
        // dentro del mismo slot (misma altura total, el resto no se mueve).
        juce::Rectangle<float> pr = r;
        if ((i == 0 || i == 1) && submenuHeightFor (i) > 0.0f)
            pr = { r.getX(), r.getY() + submenuHeightFor (i), r.getWidth(), r.getHeight() };

        if (panelOfMod[i] >= 0)
            panels[panelOfMod[i]]->setBounds (pr.toType<int>());
        else
            spectrumRect = r;

        if (prevVis >= 0 && splitIdx < 5)
        {
            splitTop[splitIdx] = prevVis;
            splitBot[splitIdx] = i;
            auto& sp = modSplitters[splitIdx];
            sp.setBounds (area.getX(), int (y) - 4, area.getWidth(), 8);
            sp.setVisible (true);
            ++splitIdx;
        }

        prevVis = i;

        // v0.80: reserva el sub-menu visual justo debajo de este modulo.
        const float subH = submenuHeightFor (i);
        if (subH > 0.0f)
        {
            const float barY = (i == 0 || i == 1) ? y : y + h; // v0.84: Meter y Phase arriba; Spectrogram debajo (como siempre)
            const juce::Rectangle<float> barR (area.getX(), barY, area.getWidth(), subH);
            if (i == 0)
            {
                meterSubBar.setBounds (barR.toType<int>());
                meterSubBar.setVisible (true);
                layoutSubBarButtons (0, barR);
            }
            else if (i == 1)
            {
                // Fase: caja recortada tras Corr/min (ver layout libre).
                const auto phaseBarR = barR.withWidth (juce::jmin (barR.getWidth(), float (228 + phaseCorrTextWidth())));
                phaseSubBar.setBounds (phaseBarR.toType<int>());
                phaseSubBar.setVisible (true);
                layoutSubBarButtons (1, phaseBarR);
            }
            else if (i == 4)
            {
                spectroSubBar.setBounds (barR.toType<int>());
                spectroSubBar.setVisible (true);
                layoutSubBarButtons (4, barR);
            }
            else if (i == 3)
            {
                spectrumBarRect = barR;
            }
            y += h + subH;
        }
        else
        {
            y += h;
        }
    }

    // v0.83 (fix): franja propia para las etiquetas del eje X dentro del
    // modulo; antes se dibujaban graph.getBottom()+8 y se montaban sobre la
    // barra inferior (la pildora del menu tapaba la etiqueta central).
    return spectrumRect.isEmpty() ? spectrumRect : spectrumRect.withTrimmedBottom (26.0f);
}


void SpectrumEditor::layoutVizArea()
{
    // v0.69: los modulos los ubica layoutModules() durante resized();
    // aca solo queda la barra de iconos de modulos.
    const int tabW = VizTabBar::preferredWidth();
    vizTabBar.setBounds (juce::jmax (0, (getWidth() - tabW) / 2), 46, tabW, 26);
    vizTabBar.toFront (false); // v0.84: la flecha queda visible sobre los modulos al minimizar
}

//==============================================================================
void SpectrumEditor::setMeterCollapsed (bool collapsed)
{
    meterCollapsed = collapsed;
    signalMeter.setVisible (! collapsed);
    processor.setUiSetting ("meterCollapsed", collapsed);
    resized();
    repaint();
}

void SpectrumEditor::setMeterStyle (int style)
{
    signalMeter.style = juce::jlimit (0, 2, style);
    processor.setUiSetting ("meterStyle", signalMeter.style);
    signalMeter.repaint();
}
