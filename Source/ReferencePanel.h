#pragma once

#include "PluginProcessor.h"

//==============================================================================
// Professional reference waveform with a zoomable timeline.
//
//   Wheel ............. zoom around the mouse
//   Shift + wheel ..... scroll horizontally
//   Drag empty plot ... define the loop region
//   Drag loop edge .... move the loop start/end
//   Drag a cue ........ move that cue
//   Click cue chip .... jump to the cue
//   Double click ...... add a cue at that time
//   Right click ....... cue menu / loop menu
//   Overview strip .... drag to pan, click to centre
class ReferenceWaveform;

// Playhead layer: draws only the moving playhead marks (overview strip line,
// plot line and head triangle) on a transparent child component. The waveform
// then skips repainting when only the playhead moved — this layer repaints
// two thin lines instead of the whole pane.
class ReferencePlayheadLayer : public juce::Component
{
public:
    explicit ReferencePlayheadLayer (ReferenceWaveform& w) : owner (w)
    {
        setInterceptsMouseClicks (false, false);
    }

    void paint (juce::Graphics& g) override;

private:
    ReferenceWaveform& owner;
};

class ReferenceWaveform : public juce::Component,
                          public juce::TooltipClient
{
public:
    explicit ReferenceWaveform (SpectrumProcessor& p) : processor (p)
    {
        setWantsKeyboardFocus (true);
        setMouseClickGrabsKeyboardFocus (true);
        addAndMakeVisible (playheadLayer);
    }

    std::function<void (double)> onSeek;
    std::function<void (double, double)> onLoopChanged;
    std::function<void (double, double)> onFreeLoopChanged;
    std::function<void (double)> onAddCue;
    std::function<void (int)> onRemoveCue;
    std::function<void (int)> onSelectCue;
    std::function<void (int, double)> onCueMoved;
    std::function<void (int, const juce::String&)> onRenameCue;
    std::function<void (int)> onCueLoop;
    std::function<void()> onDeleteLoop;
    std::function<void()> onResetLoop;
    std::function<void()> onViewChanged;

    void refresh();
    void setReadOnly (bool shouldBeReadOnly) { readOnly = shouldBeReadOnly; repaint(); }
    void setPreviewRegion (double startSeconds, double endSeconds);
    void clearPreview();

    // Zoom / scroll API.
    void setViewRange (double startSeconds, double endSeconds);
    void zoomAt (double factor, double anchorSeconds);
    void zoomIn();
    void zoomOut();
    void fitAll();
    void zoomToRegion();
    void ensureVisible (double seconds);
    void setFollowing (bool shouldFollow) { followPlayhead = shouldFollow; }
    bool isFollowing() const { return followPlayhead; }
    double visibleStart() const { return viewStart; }
    double visibleEnd() const { return viewEnd; }
    double zoomFactor() const;

    void resized() override;
    void repaintPlayhead() { playheadLayer.repaint(); }

    // Temporary aggregated perf counters (measurement build; see
    // ReferencePanel::dumpPerfCounters). Removed once the paint-cache
    // decision is made from measured data.
    int getPaintCount() const noexcept { return paintCount; }
    double getPaintTotalMs() const noexcept { return paintTotalMs; }
    double getPaintMaxMs() const noexcept { return paintMaxMs; }
    int getMouseMoveCount() const noexcept { return mouseMoveCount; }
    int getMouseMoveRepaintCount() const noexcept { return mouseMoveRepaintCount; }
    void resetPerfStats()
    {
        paintCount = 0; paintTotalMs = 0.0; paintMaxMs = 0.0;
        mouseMoveCount = 0; mouseMoveRepaintCount = 0;
    }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;
    juce::String getTooltip() override;

private:
    juce::Rectangle<float> cueLane() const;
    juce::Rectangle<float> rulerArea() const;
    juce::Rectangle<float> loopLane() const;
    juce::Rectangle<float> plotArea() const;
    juce::Rectangle<float> overviewArea() const;

    float xForTime (double seconds) const;
    double timeAt (float x) const;
    float xForOverview (double seconds) const;
    double overviewTimeAt (float x) const;

    int cueAt (float x) const;
    int cueAtPoint (juce::Point<float>) const;
    double quantizeCueTime (double seconds) const;
    juce::Rectangle<float> cueChipBounds (int index) const;
    juce::Rectangle<float> cueLoopBarBounds (int slot) const;
    int cueLoopBarAt (juce::Point<float>) const;
    bool nearLoopStart (float x) const;
    bool nearLoopEnd (float x) const;

    void showLoopMenu (double atSeconds);
    void showCueMenu (int index);
    void promptRename (int index);
    void drawCue (juce::Graphics&, int index) const;
    void drawTimeRuler (juce::Graphics&, const juce::Rectangle<float>&) const;
    void drawOverview (juce::Graphics&, const juce::Rectangle<float>&) const;
    double niceStep (double span, float pixels) const;
    void clampView();
    void notifyViewChanged();

    SpectrumProcessor& processor;
    std::vector<float> waveMin, waveMax;
    int cachedRevision = -1;
    double duration = 0.0;

    double viewStart = 0.0, viewEnd = 0.0;
    double panViewStart = 0.0, moveBaseA = 0.0, moveBaseB = 0.0;
    bool followPlayhead = true;

    friend class ReferencePlayheadLayer;

    bool readOnly = false;
    bool previewActive = false;
    double previewStart = 0.0, previewEnd = 0.0;

    enum class DragMode { None, Seek, NewLoop, MoveLoop, LoopStart, LoopEnd, Cue, OverviewPan, ViewPan };
    DragMode dragMode = DragMode::None;

    bool mouseDownOnPlot = false;
    float pressX = 0.0f;
    double pressTime = 0.0;
    double dragA = 0.0, dragB = 0.0;
    double overviewAnchor = 0.0;

    int dragCue = -1;
    bool cueDragged = false;
    double cueDragTime = 0.0;

    float hoverX = -1.0f;
    bool hoverPlot = false;
    int hoverCue = -1;
    // Last hover state that actually reached paint(): mouseMove repaints only
    // when the hover readout changes (see mouseMove).
    float lastPaintHoverX = -100000.0f;
    int lastPaintHoverCue = -2;
    bool lastPaintHoverPlot = false;
    bool lastPaintValid = false;

    int paintCount = 0, mouseMoveCount = 0, mouseMoveRepaintCount = 0;
    double paintTotalMs = 0.0, paintMaxMs = 0.0;

    ReferencePlayheadLayer playheadLayer { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReferenceWaveform)
};

//==============================================================================
// Small button that reports right clicks so loop points can be cleared.
class ReferenceLoopButton : public juce::TextButton
{
public:
    std::function<void()> onRightClick;

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() && onRightClick != nullptr)
        {
            onRightClick();
            return;
        }
        juce::TextButton::mouseDown (e);
    }
};

//==============================================================================
// Cue slot button. Left click selects (or creates when empty); right click
// opens the cue menu, mirroring Metric AB's five cue frames.
class ReferenceCueButton : public juce::TextButton
{
public:
    std::function<void()> onRightClick;

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() && onRightClick != nullptr)
        {
            onRightClick();
            return;
        }
        juce::TextButton::mouseDown (e);
    }
};

//==============================================================================
// Embedded reference workspace modelled on ADPTR Metric AB: exclusive A/B
// streams, optional A+B, five cue frames with per-cue loops, loop tools,
// track selector, stream faders, track gain, loudness match and sync.
class ReferencePanel : public juce::Component,
                       private juce::Timer
{
public:
    explicit ReferencePanel (SpectrumProcessor& p);

    std::function<void (bool)> onAuditionChanged;
    std::function<void()> onCloseRequested;

    void refreshFromProcessor();
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void updateControls();
    void updateInfo();
    void dumpPerfCounters();
    void commitLoop (double start, double end);
    void commitFreeLoop (double start, double end);
    void restoreViewForSlot (int slot);
    void showCueMenu (int slot);
    void showMatchMenu();
    void showReferenceMenu();
    void selectStream (bool reference);
    void applyCueSlot (int slot);
    static juce::String timeText (double seconds);

    SpectrumProcessor& processor;
    ReferenceWaveform wave { processor };

    juce::Label title, info;
    juce::Label trackLabel;
    juce::ComboBox trackBox;
    juce::TextButton prevTrackButton {"<"}, nextTrackButton {">"};
    juce::TextButton referenceMenuButton {"Referencias"};

    juce::ComboBox modeBox;
    juce::TextButton playButton {"Play"}, stopButton {"Stop"},
                     prevCueButton {"<"}, nextCueButton {">"};

    // A = DAW mix, B = reference. Exclusive by default, A+B optional.
    juce::TextButton streamAButton {"A"}, streamBButton {"B"},
                     abButton {"A+B"}, monoButton {"Mono"},
                     matchButton {"Match A"};

    // A+B blend: 0 % by default, so enabling A+B starts as mix only.
    juce::Label mixLabel;
    juce::Slider mixSlider;

    ReferenceCueButton cueButtons[SpectrumProcessor::maxReferenceCues];

    juce::TextButton loopButton {"Loop"},
                     resetLoopButton {"Reset loop"},
                     deleteLoopButton {"Del loop"},
                     halfLoopButton {"/2"},
                     doubleLoopButton {"x2"},
                     loopBackButton {"<<"},
                     loopForwardButton {">>"};

    juce::TextButton zoomOutButton {"-"}, zoomInButton {"+"},
                     fitButton {"Ajustar"}, followButton {"Seguir"},
                     closeButton {"X"};

    // Tempo used to snap cues onto the beat grid.
    juce::Label bpmLabel;
    juce::Slider bpmSlider;

    juce::Slider faderASlider, faderBSlider, trackGainSlider;
    juce::Label faderALabel, faderBLabel, trackGainLabel, levelLabel;

    juce::TextButton syncSetButton {"Set"};
    juce::Slider syncOffsetSlider, syncFineSlider;
    juce::TextButton waveViewButton {"Onda: Ref"};
    juce::TextButton bar1Button {"Barra1"};
    juce::Label syncLabel, syncFineLabel;

    int lastRevision = -1;
    int lastMixRevision = 0;
    int lastSlot = -2;

    // Timer-path gating for updateControls(): cheap scalar signature of every
    // value updateControls() reads; direct calls from handlers always run.
    juce::uint64 lastControlsSignature = 0;
    bool lastControlsSignatureValid = false;

    // Temporary aggregated perf counters (measurement build).
    int timerTicks = 0, updateControlsCalls = 0, updateInfoCalls = 0;
    double timerTotalMs = 0.0, timerMaxMs = 0.0;
    double updateControlsTotalMs = 0.0, updateControlsMaxMs = 0.0;
    double updateInfoTotalMs = 0.0, updateInfoMaxMs = 0.0;
    juce::uint32 lastPerfDumpMs = 0;

    // Last view reported through onViewChanged (avoids rebuilding Identifiers
    // and rewriting uiSettings when the view did not actually change).
    double lastReportedViewStart = -1.0, lastReportedViewEnd = -1.0;
    int lastReportedViewSlot = -2;
    bool hasReportedView = false;

    // Waveform repaint gating (timerCallback): redraw only when the playhead,
    // zoom, loop region, duration or content changed; 500 ms fallback tick.
    double lastWavePos = -1.0, lastWaveZoom = -1.0;
    double lastWaveRegionStart = -1.0, lastWaveRegionEnd = -1.0, lastWaveDuration = -1.0;
    juce::uint32 lastWaveTick = 0;
    double lastWaveViewStart = -1.0, lastWaveViewEnd = -1.0;
    // Start marked from the reference menu, resolved when the user marks the
    // loop end. Keeping it here makes cue and loop actions independent.
    double pendingLoopStart = -1.0;

    // Reference set presets (paths + regions + cues + loops + fingerprints).
    std::unique_ptr<juce::FileChooser> setChooser;
    void saveReferenceSet();
    void loadReferenceSet (const juce::File&);
    juce::File referenceSetsFolder() const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReferencePanel)
};

//==============================================================================
// Small range chooser kept for compatibility and quick range picking tests.
class ReferenceRangePanel : public juce::Component
{
public:
    explicit ReferenceRangePanel (SpectrumProcessor& p);

    std::function<void (double, double)> onAccept;
    std::function<void()> onCancel;

    void refresh();
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void updateLabels();

    SpectrumProcessor& processor;
    ReferenceWaveform wave { processor };
    juce::Label title, rangeLabel, hint;
    juce::Slider startSlider, endSlider;
    juce::Label startLabel, endLabel;
    juce::TextButton useAll {"Usar todo"}, useRange {"Usar tramo"}, cancel {"Cancelar"};
    double duration = 0.0;
    bool updating = false;
};
