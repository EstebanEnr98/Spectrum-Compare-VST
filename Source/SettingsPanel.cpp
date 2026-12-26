#include "SettingsPanel.h"
#include "WheelComboBox.h"

#include "Parameters.h"

namespace
{
    const juce::Colour kPanel { 0xff1f1e1e };
    const juce::Colour kRail  { 0xff242323 };
    const juce::Colour kGrid  { 0xff3e3d3d };
    const juce::Colour kText  { 0xffececec };
    const juce::Colour kDim   { 0xff9a9a9a };
    const juce::Colour kAccent{ 0xffe8a52e };

    constexpr int kRailW = 110;

    struct Def
    {
        const char* group;
        const char* id;
        const char* label;
    };

    // Human-readable value text, matching the units the original displays.
    juce::String formatValue (const juce::String& id, double v)
    {
        if (id.containsIgnoreCase ("Freq"))
        {
            if (v >= 1000.0)
                return juce::String (v / 1000.0, v >= 10000.0 ? 0 : 1) + " kHz";

            return juce::String (v, v < 100.0 ? 1 : 0) + " Hz";
        }

        if (id.containsIgnoreCase ("Mag") || id.containsIgnoreCase ("Calibration"))
            return juce::String (v, 1) + " dB";

        if (id == ParamIDs::loudnessTarget)
            return juce::String (v, 1) + " LUFS";

        if (id.containsIgnoreCase ("Attack") || id.containsIgnoreCase ("Release")
            || id.containsIgnoreCase ("PeakHold"))
            return juce::String (juce::roundToInt (v)) + " ms";

        if (id.containsIgnoreCase ("OverlapCoeff"))
            return juce::String (v, 2) + "x";

        return juce::String (v, 1);
    }

    double parseValue (const juce::String& text)
    {
        auto s = text.trim();
        double mult = 1.0;

        if (s.endsWithIgnoreCase ("kHz"))       { mult = 1000.0; s = s.dropLastCharacters (3); }
        else if (s.endsWithIgnoreCase ("Hz"))   { s = s.dropLastCharacters (2); }
        else if (s.endsWithIgnoreCase ("ms"))   { s = s.dropLastCharacters (2); }
        else if (s.endsWithIgnoreCase ("dB"))   { s = s.dropLastCharacters (2); }
        else if (s.endsWithIgnoreCase ("LUFS")) { s = s.dropLastCharacters (4); }
        else if (s.endsWithIgnoreCase ("x"))    { s = s.dropLastCharacters (1); }

        return s.getDoubleValue() * mult;
    }

    // Every setting the original exposes, grouped the same way.
    const Def kDefs[] =
    {
        // ---- Analyzer ----------------------------------------------------
        { "Analyzer", ParamIDs::analyzerFFTSize,        "FFT size"        },
        { "Analyzer", ParamIDs::analyzerFFTOverlap,     "FFT overlap"     },
        { "Analyzer", ParamIDs::analyzerFFTWindow,      "FFT window"      },
        { "Analyzer", ParamIDs::analyzerChannelMode,    "Channel mode"    },
        { "Analyzer", ParamIDs::analyzerTimeMode,       "Time mode"       },
        { "Analyzer", ParamIDs::analyzerStorePeak,      "Store peak"      },
        { "Analyzer", ParamIDs::analyzerHold,           "Hold display"    },
        { "Analyzer", ParamIDs::analyzerAveraging,      "Averaging"       },
        { "Analyzer", ParamIDs::analyzerRelease,        "Release"         },
        { "Analyzer", ParamIDs::analyzerNumBars,        "Number of bars"  },
        { "Analyzer", ParamIDs::analyzerTilt,           "Tilt"            },
        { "Analyzer", ParamIDs::analyzerShowCurve,      "Spectrum curve"  },
        { "Analyzer", ParamIDs::analyzerFreqLow,        "Freq low"        },
        { "Analyzer", ParamIDs::analyzerFreqHigh,       "Freq high"       },
        { "Analyzer", ParamIDs::analyzerMagLow,         "Range low"       },
        { "Analyzer", ParamIDs::analyzerMagHigh,        "Range high"      },

        // ---- RTA ---------------------------------------------------------
        { "RTA", ParamIDs::rtaFiltersPerOct,   "Filter size"    },
        { "RTA", ParamIDs::rtaAttackTime,      "Attack"         },
        { "RTA", ParamIDs::rtaReleaseTime,     "Release"        },
        { "RTA", ParamIDs::rtaPeakHoldTime,    "Peak hold time" },
        { "RTA", ParamIDs::rtaHold,            "Hold"           },
        { "RTA", ParamIDs::rtaTilt,            "Tilt"           },
        { "RTA", ParamIDs::rtaOverlapCoeff,    "Overlap"        },
        { "RTA", ParamIDs::rtaChannelMode,     "Channel mode"   },
        { "RTA", ParamIDs::rtaFreqLow,         "Freq low"       },
        { "RTA", ParamIDs::rtaFreqHigh,        "Freq high"      },

        // ---- Meters ------------------------------------------------------
        { "Meters", ParamIDs::metersEnabled,  "Meters enabled" },
        { "Meters", ParamIDs::peakMeterScale, "Peak scale"     },
        { "Meters", ParamIDs::useTruePeak,    "Use true peak"  },
        { "Meters", ParamIDs::drMeterIsMono,  "DR meter mono"  },
        { "Meters", ParamIDs::monitoringMode, "Monitoring"     },

        // ---- Loudness ----------------------------------------------------
        { "Loudness", ParamIDs::lufsMeterMode,     "LUFS meter"   },
        { "Loudness", ParamIDs::lufsLabelMode,     "Label"        },
        { "Loudness", ParamIDs::standardReference, "Standard"     },
        { "Loudness", ParamIDs::targetEnabled,     "Target"       },
        { "Loudness", ParamIDs::loudnessTarget,    "Target level" },
        { "Loudness", ParamIDs::loudnessUpdateBlocks, "Update rate"  },
        { "Loudness", ParamIDs::lufsReset,         "Reset"        },

        // ---- Phase -------------------------------------------------------
        { "Phase", ParamIDs::phaseScopeEnabled,       "Phase scope" },
        { "Phase", ParamIDs::phaseScopeDisplayMode,   "Display"     },
        { "Phase", ParamIDs::phaseScopeResolution,    "Resolution"  },
        { "Phase", ParamIDs::phaseScopePersistance,   "Persistence" },
        { "Phase", ParamIDs::phaseScopeNormalization, "Normalize"   },

        // ---- VU ----------------------------------------------------------
        { "VU", ParamIDs::vuMetersEnabled,       "VU meters"      },
        { "VU", ParamIDs::vuMeterMode,           "Mode"           },
        { "VU", ParamIDs::vuMeterVUCalibration,  "VU calibration" },
        { "VU", ParamIDs::vuMeterPPMCalibration, "PPM calibration"},

        // ---- Spectrogram -------------------------------------------------
        { "Spectrogram", ParamIDs::spectrogramEnabled,     "Spectrogram"  },
        { "Spectrogram", ParamIDs::spectrogramFFTSize,     "FFT size"     },
        { "Spectrogram", ParamIDs::spectrogramFFTOverlap,  "FFT overlap"  },
        { "Spectrogram", ParamIDs::spectrogramFFTWindow,   "FFT window"   },
        { "Spectrogram", ParamIDs::spectrogramChannelMode, "Channel mode" },
        { "Spectrogram", ParamIDs::spectrogramHold,        "Hold"         }
    };
}

//==============================================================================
MeteringSettingsPanel::MeteringSettingsPanel (juce::AudioProcessorValueTreeState& s)
    : apvts (s)
{
    build();
}

MeteringSettingsPanel::~MeteringSettingsPanel() = default;

void MeteringSettingsPanel::build()
{
    for (const auto& d : kDefs)
        if (! groupNames.contains (d.group))
            groupNames.add (d.group);

    // Groups whose rows are owned by the editor (uiSettings / commands)
    // instead of the APVTS.
    for (const char* g : { "Delta", "General" })
        if (! groupNames.contains (g))
            groupNames.add (g);

    for (int g = 0; g < groupNames.size(); ++g)
    {
        auto* b = groupButtons.add (new juce::TextButton (groupNames[g]));

        b->setColour (juce::TextButton::buttonColourId, kRail);
        b->setColour (juce::TextButton::buttonOnColourId, kPanel);
        b->setColour (juce::TextButton::textColourOffId, kDim);
        b->setColour (juce::TextButton::textColourOnId,  kAccent);

        b->setClickingTogglesState (false);
        b->onClick = [this, g] { selectGroup (g); };

        addAndMakeVisible (b);
    }

    for (const auto& d : kDefs)
    {
        auto* p = apvts.getParameter (d.id);
        if (p == nullptr)
            continue;

        auto* label = itemLabels.add (new juce::Label ({}, d.label));
        label->setColour (juce::Label::textColourId, kDim);
        label->setFont (juce::Font (juce::FontOptions (12.0f)));
        label->setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (label);

        if (auto* ch = dynamic_cast<juce::AudioParameterChoice*> (p))
        {
            auto* box = new WheelComboBox();
            box->addItemList (ch->getAllValueStrings(), 1);
            box->setColour (juce::ComboBox::backgroundColourId, kPanel);
            box->setColour (juce::ComboBox::outlineColourId,    kGrid);
            box->setColour (juce::ComboBox::textColourId,       kText);
            box->setColour (juce::ComboBox::arrowColourId,      kAccent);

            addAndMakeVisible (box);
            itemControls.add (box);
            comboAtt.add (new juce::AudioProcessorValueTreeState::ComboBoxAttachment (
                              apvts, d.id, *box));
        }
        else if (dynamic_cast<juce::AudioParameterBool*> (p) != nullptr)
        {
            auto* t = new juce::ToggleButton ("On");
            t->setColour (juce::ToggleButton::textColourId, kText);
            t->setColour (juce::ToggleButton::tickColourId, kAccent);

            addAndMakeVisible (t);
            itemControls.add (t);
            buttonAtt.add (new juce::AudioProcessorValueTreeState::ButtonAttachment (
                               apvts, d.id, *t));

            // Show the state in the text too: a bare tick on a dark panel reads
            // as "on" even when it is off.
            t->setButtonText (t->getToggleState() ? "On" : "Off");
            t->onClick = [t] { t->setButtonText (t->getToggleState() ? "On" : "Off"); };
        }
        else
        {
            auto* sl = new juce::Slider (juce::Slider::LinearHorizontal,
                                         juce::Slider::TextBoxRight);
            sl->setColour (juce::Slider::trackColourId,      kAccent.withAlpha (0.6f));
            sl->setColour (juce::Slider::backgroundColourId, kGrid);
            sl->setColour (juce::Slider::thumbColourId,      kAccent);
            sl->setColour (juce::Slider::textBoxTextColourId, kText);
            sl->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            sl->setTextBoxStyle (juce::Slider::TextBoxRight, false, 84, 20);

            if (auto* f = dynamic_cast<juce::AudioParameterFloat*> (p))
                sl->setRange (f->range.start, f->range.end, f->range.interval);

            const juce::String pid { d.id };

            addAndMakeVisible (sl);
            itemControls.add (sl);
            sliderAtt.add (new juce::AudioProcessorValueTreeState::SliderAttachment (
                               apvts, d.id, *sl));

            // Must come after the attachment: it installs its own text functions.
            sl->textFromValueFunction = [pid] (double v) { return formatValue (pid, v); };
            sl->valueFromTextFunction = [] (const juce::String& t) { return parseValue (t); };
            sl->updateText();
        }

        itemGroup.push_back (groupNames.indexOf (d.group));
    }

    // ---- Custom rows: Delta view + General actions (editor-owned) --------
    auto addCustomLabel = [this] (const juce::String& text, int g)
    {
        auto* l = itemLabels.add (new juce::Label ({}, text));
        l->setColour (juce::Label::textColourId, kDim);
        l->setFont (juce::Font (juce::FontOptions (12.0f)));
        l->setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (l);
        itemGroup.push_back (g);
    };

    auto addToggleRow = [this, &addCustomLabel] (const juce::String& text,
                                                const juce::String& key, int g)
    {
        addCustomLabel (text, g);
        auto* t = new juce::ToggleButton ("Off");
        t->setColour (juce::ToggleButton::textColourId, kText);
        t->setColour (juce::ToggleButton::tickColourId, kAccent);
        addAndMakeVisible (t);
        itemControls.add (t);
        customToggles.emplace_back (key, t);
        t->onClick = [this, key, t]
        {
            t->setButtonText (t->getToggleState() ? "On" : "Off");
            if (onCustomToggle)
                onCustomToggle (key, t->getToggleState());
        };
    };

    auto addComboRow = [this, &addCustomLabel] (const juce::String& text,
                                                const juce::String& key,
                                                const juce::StringArray& items, int g)
    {
        addCustomLabel (text, g);
        auto* box = new WheelComboBox();
        box->addItemList (items, 1);
        box->setColour (juce::ComboBox::backgroundColourId, kPanel);
        box->setColour (juce::ComboBox::outlineColourId,    kGrid);
        box->setColour (juce::ComboBox::textColourId,       kText);
        box->setColour (juce::ComboBox::arrowColourId,      kAccent);
        addAndMakeVisible (box);
        itemControls.add (box);
        customCombos.emplace_back (key, box);
        box->onChange = [this, key, box]
        {
            if (onCustomCombo != nullptr)
                onCustomCombo (key, box->getSelectedId() - 1);
        };
    };

    auto addActionRow = [this, &addCustomLabel] (const juce::String& text,
                                                const juce::String& key, int g)
    {
        addCustomLabel (text, g);
        auto* b = new juce::TextButton (juce::String());
        b->setColour (juce::TextButton::buttonColourId, kRail);
        b->setColour (juce::TextButton::textColourOffId, kText);
        addAndMakeVisible (b);
        itemControls.add (b);
        b->onClick = [this, key] { if (onCustomAction) onCustomAction (key); };
    };

    {
        const int gDelta = groupNames.indexOf ("Delta");
        const int gGen   = groupNames.indexOf ("General");

        addComboRow ("Vista Delta", "deltaView",
                     { "Franja aparte", "Solo delta", "Barras por zona" }, gDelta);
        addComboRow ("Lectura delta", "deltaRead",
                     { "Peaks", "LUFS" }, gDelta);
        addComboRow ("Ventana delta", "deltaWindow",
                     { "Instant\u00e1neo", "Corto (1 s)", "Medio (3 s)", "Largo (10 s)" }, gDelta);

        addToggleRow ("Curva Delta (A-B)", "deltaCurve", gDelta);
        addToggleRow ("Promedio de slots", "deltaAvg",   gDelta);
        addToggleRow ("Nivelar A/B a -14 LUFS (interno)", "refNormLufs", gDelta);

        addActionRow ("Acerca de",             "about",        gGen);
        addActionRow ("Exportar PNG",          "png",          gGen);
        addActionRow ("Exportar CSV",          "csv",          gGen);
        addActionRow ("Tabla de fingerprints", "fingerprints", gGen);
        addToggleRow ("Historial LUFS",        "lufs",         gGen);
        addActionRow ("Estado de medici\u00f3n", "state", gGen);
    }

    if (! groupNames.isEmpty())
        selectGroup (0);
}

void MeteringSettingsPanel::selectGroup (int index)
{
    current = juce::jlimit (0, juce::jmax (0, groupNames.size() - 1), index);

    for (int i = 0; i < groupButtons.size(); ++i)
        groupButtons[i]->setToggleState (i == current, juce::dontSendNotification);

    for (int i = 0; i < itemControls.size(); ++i)
    {
        const bool on = itemGroup[(size_t) i] == current;
        itemControls[i]->setVisible (on);
        itemLabels[i]->setVisible (on);
    }

    resized();
    repaint();
}

void MeteringSettingsPanel::refreshCustom()
{
    for (auto& entry : customToggles)
    {
        const bool on = customToggleState != nullptr && customToggleState (entry.first);
        entry.second->setToggleState (on, juce::dontSendNotification);
        entry.second->setButtonText (on ? "On" : "Off");
    }

    if (customComboState != nullptr)
        for (auto& entry : customCombos)
            if (entry.second != nullptr)
                entry.second->setSelectedId (juce::jmax (1, customComboState (entry.first) + 1),
                                             juce::dontSendNotification);
}

//==============================================================================
void MeteringSettingsPanel::paint (juce::Graphics& g)
{
    g.fillAll (kPanel);

    // Rail background
    auto rail = getLocalBounds().removeFromLeft (kRailW);
    g.setColour (kRail);
    g.fillRect (rail);

    g.setColour (kGrid);
    g.drawVerticalLine (rail.getRight() - 1, 0.0f, (float) getHeight());

    g.setColour (kText);
    g.setFont (juce::Font (juce::FontOptions (13.0f)).boldened());
    g.drawText ("Settings", rail.reduced (12, 8).removeFromTop (18),
                juce::Justification::centredLeft);
}

void MeteringSettingsPanel::resized()
{
    auto r = getLocalBounds();
    auto rail = r.removeFromLeft (kRailW);

    rail.removeFromTop (34);

    for (auto* b : groupButtons)
        b->setBounds (rail.removeFromTop (28).reduced (7, 2));

    auto body = r.reduced (10, 8);

    // Count the rows of the current group so the height adapts to the panel.
    int rows = 0;
    for (int i = 0; i < itemControls.size(); ++i)
        if (itemGroup[(size_t) i] == current)
            ++rows;

    const int gap    = 4;
    const int labelW = 90;
    const int rowH   = juce::jlimit (18, 30,
                                     (body.getHeight() - gap * juce::jmax (0, rows - 1))
                                     / juce::jmax (1, rows));

    int row = 0;

    for (int i = 0; i < itemControls.size(); ++i)
    {
        auto* c = itemControls[i];
        auto* l = itemLabels[i];

        if (itemGroup[(size_t) i] != current)
        {
            c->setVisible (false);
            l->setVisible (false);
            continue;
        }

        c->setVisible (true);
        l->setVisible (true);

        const int y = body.getY() + row * (rowH + gap);

        l->setBounds (body.getX(), y, labelW, rowH);
        c->setBounds (body.getX() + labelW, y,
                      juce::jmax (80, body.getWidth() - labelW), rowH);

        ++row;
    }
}
