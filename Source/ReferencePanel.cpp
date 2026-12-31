#include "ReferencePanel.h"
#include "DataDirs.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace
{
    const juce::Colour refBg      { 0xff111b24 };
    const juce::Colour refPanel   { 0xff1b2a37 };
    const juce::Colour refPanel2  { 0xff223443 };
    const juce::Colour refLine    { 0xff344c60 };
    const juce::Colour refText    { 0xffe2eef5 };
    const juce::Colour refDim     { 0xff8fa6b6 };
    const juce::Colour refAccent  { 0xffeaa63a };
    const juce::Colour refWave    { 0xff6cc0e0 };
    const juce::Colour refRegion  { 0x5549c7ff };
    const juce::Colour refCue     { 0xffe57070 };
    const juce::Colour refCueSel  { 0xffffd166 };
    const juce::Colour refPlay    { 0xff7ef0b0 };

    juce::String u8 (const char* text)
    {
        return juce::String (juce::CharPointer_UTF8 (text));
    }

    // Fonts usados por frame en los paints del waveform: construirlos una vez
    // en vez de por item/frame.
    const juce::Font refFont9      { juce::FontOptions (9.0f) };
    const juce::Font refFont9Bold  { juce::FontOptions (9.0f, juce::Font::bold) };
    const juce::Font refFont12     { juce::FontOptions (12.0f) };

    // Temporary measurement scope: aggregates call count, total and max time
    // without any per-callback I/O.
    struct PerfScope
    {
        double& totalMs;
        int& count;
        double& maxMs;
        const double startMs = juce::Time::getMillisecondCounterHiRes();

        PerfScope (double& total, int& c, double& maxValue)
            : totalMs (total), count (c), maxMs (maxValue) {}
        ~PerfScope()
        {
            const double elapsed = juce::Time::getMillisecondCounterHiRes() - startMs;
            totalMs += elapsed;
            ++count;
            if (elapsed > maxMs)
                maxMs = elapsed;
        }
        JUCE_DECLARE_NON_COPYABLE (PerfScope)
    };

    juce::String clockText (double seconds)
    {
        if (! std::isfinite (seconds) || seconds < 0.0)
            seconds = 0.0;

        const int totalTenths = int (std::llround (seconds * 10.0));
        const int minutes = totalTenths / 600;
        const int secs = (totalTenths / 10) % 60;
        const int tenths = totalTenths % 10;
        return juce::String (minutes) + ":" + juce::String (secs).paddedLeft ('0', 2)
             + "." + juce::String (tenths);
    }

    void styleButton (juce::TextButton& b)
    {
        b.setColour (juce::TextButton::buttonColourId, refPanel2);
        b.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3f6d8c));
        b.setColour (juce::TextButton::textColourOffId, refText);
        b.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    }

    // Fixed ranges shared by the band view.
}

//==============================================================================
// Geometry. The waveform is split into four fixed lanes so the interaction
// model stays predictable while the middle plot keeps all the room it can.
juce::Rectangle<float> ReferenceWaveform::rulerArea() const
{
    auto b = getLocalBounds().toFloat().reduced (6.0f);
    return b.removeFromTop (18.0f);
}

juce::Rectangle<float> ReferenceWaveform::cueLane() const
{
    auto b = getLocalBounds().toFloat().reduced (6.0f);
    b.removeFromTop (18.0f);
    return b.removeFromTop (20.0f);
}

juce::Rectangle<float> ReferenceWaveform::loopLane() const
{
    auto b = getLocalBounds().toFloat().reduced (6.0f);
    b.removeFromBottom (24.0f);
    b.removeFromBottom (4.0f);
    return b.removeFromBottom (16.0f);
}

juce::Rectangle<float> ReferenceWaveform::overviewArea() const
{
    auto b = getLocalBounds().toFloat().reduced (6.0f);
    return b.removeFromBottom (24.0f);
}

juce::Rectangle<float> ReferenceWaveform::plotArea() const
{
    auto b = getLocalBounds().toFloat().reduced (6.0f);
    b.removeFromTop (38.0f);
    b.removeFromBottom (44.0f);
    return b;
}

float ReferenceWaveform::xForTime (double seconds) const
{
    const auto p = plotArea();
    const double span = juce::jmax (1.0e-9, viewEnd - viewStart);
    return p.getX() + p.getWidth() * float ((seconds - viewStart) / span);
}

double ReferenceWaveform::timeAt (float x) const
{
    const auto p = plotArea();
    if (duration <= 1.0e-9 || p.getWidth() <= 0.0f)
        return 0.0;

    const double rel = double (juce::jlimit (0.0f, 1.0f, (x - p.getX()) / p.getWidth()));
    return juce::jlimit (0.0, duration, viewStart + rel * (viewEnd - viewStart));
}

float ReferenceWaveform::xForOverview (double seconds) const
{
    const auto o = overviewArea();
    if (duration <= 1.0e-9)
        return o.getX();
    return o.getX() + o.getWidth() * float (juce::jlimit (0.0, duration, seconds) / duration);
}

double ReferenceWaveform::overviewTimeAt (float x) const
{
    const auto o = overviewArea();
    if (duration <= 1.0e-9 || o.getWidth() <= 0.0f)
        return 0.0;
    return duration * double (juce::jlimit (0.0f, 1.0f, (x - o.getX()) / o.getWidth()));
}

//==============================================================================
double ReferenceWaveform::niceStep (double span, float pixels) const
{
    if (span <= 0.0 || pixels <= 1.0f)
        return 1.0;

    const double target = span * 90.0 / double (pixels);
    const double magnitude = std::pow (10.0, std::floor (std::log10 (juce::jmax (1.0e-6, target))));
    const double normalised = target / magnitude;

    double nice = 1.0;
    if (normalised > 5.0)      nice = 10.0;
    else if (normalised > 2.0) nice = 5.0;
    else if (normalised > 1.0) nice = 2.0;

    return juce::jmax (1.0e-4, nice * magnitude);
}

void ReferenceWaveform::clampView()
{
    if (duration <= 1.0e-9)
    {
        viewStart = 0.0;
        viewEnd = 0.0;
        return;
    }

    double span = viewEnd - viewStart;
    if (! (span > 0.0) || span > duration)
    {
        viewStart = 0.0;
        viewEnd = duration;
        return;
    }

    const double minSpan = juce::jmin (duration, 0.05);
    if (span < minSpan)
    {
        const double centre = (viewStart + viewEnd) * 0.5;
        span = minSpan;
        viewStart = centre - span * 0.5;
        viewEnd = viewStart + span;
    }

    if (viewStart < 0.0)
    {
        viewEnd -= viewStart;
        viewStart = 0.0;
    }

    if (viewEnd > duration)
    {
        viewStart -= (viewEnd - duration);
        viewEnd = duration;
    }

    viewStart = juce::jlimit (0.0, duration, viewStart);
    viewEnd = juce::jlimit (viewStart, duration, viewEnd);

    if (viewEnd - viewStart < 1.0e-6)
        viewEnd = juce::jmin (duration, viewStart + minSpan);
}

void ReferenceWaveform::notifyViewChanged()
{
    if (onViewChanged != nullptr)
        onViewChanged();
}

double ReferenceWaveform::zoomFactor() const
{
    const double span = viewEnd - viewStart;
    if (duration <= 1.0e-9 || span <= 1.0e-9)
        return 1.0;
    return duration / span;
}

void ReferenceWaveform::setViewRange (double startSeconds, double endSeconds)
{
    if (duration <= 1.0e-9)
        return;

    if (endSeconds < startSeconds)
        std::swap (startSeconds, endSeconds);

    if (endSeconds - startSeconds < 1.0e-4)
        return;

    viewStart = juce::jlimit (0.0, duration, startSeconds);
    viewEnd = juce::jlimit (0.0, duration, endSeconds);
    clampView();
    notifyViewChanged();
    repaint();
}

void ReferenceWaveform::zoomAt (double factor, double anchorSeconds)
{
    if (duration <= 1.0e-9 || factor <= 0.0)
        return;

    const double span = juce::jmax (1.0e-6, viewEnd - viewStart);
    const double minSpan = juce::jmin (duration, 0.05);
    const double newSpan = juce::jlimit (minSpan, duration, span * factor);

    if (newSpan >= duration - 1.0e-9)
    {
        viewStart = 0.0;
        viewEnd = duration;
    }
    else
    {
        const double rel = juce::jlimit (0.0, 1.0, (anchorSeconds - viewStart) / span);
        viewStart = anchorSeconds - rel * newSpan;
        viewEnd = viewStart + newSpan;
    }

    clampView();
    notifyViewChanged();
    repaint();
}

void ReferenceWaveform::zoomIn()  { zoomAt (1.0 / 1.6, (viewStart + viewEnd) * 0.5); }
void ReferenceWaveform::zoomOut() { zoomAt (1.6, (viewStart + viewEnd) * 0.5); }

void ReferenceWaveform::fitAll()
{
    viewStart = 0.0;
    viewEnd = duration;
    followPlayhead = true;
    notifyViewChanged();
    repaint();
}

void ReferenceWaveform::zoomToRegion()
{
    double s = previewActive ? previewStart : processor.referenceRegionStart();
    double e = previewActive ? previewEnd   : processor.referenceRegionEnd();

    if (e <= s)
    {
        fitAll();
        return;
    }

    const double pad = juce::jmax (0.02, (e - s) * 0.08);
    setViewRange (s - pad, e + pad);
    followPlayhead = false;
    notifyViewChanged();
}

void ReferenceWaveform::ensureVisible (double seconds)
{
    if (duration <= 1.0e-9)
        return;

    const double span = viewEnd - viewStart;
    if (span >= duration - 1.0e-9)
        return;

    const double margin = span * 0.08;
    if (seconds > viewEnd - margin)
    {
        viewEnd = seconds + margin;
        viewStart = viewEnd - span;
        clampView();
    }
    else if (seconds < viewStart + margin)
    {
        viewStart = seconds - margin;
        viewEnd = viewStart + span;
        clampView();
    }
}

//==============================================================================
int ReferenceWaveform::cueAt (float x) const
{
    const int selected = processor.referenceSelectedCue();

    if (selected >= 0 && selected < SpectrumProcessor::maxReferenceCues
        && processor.referenceCueActive (selected)
        && std::abs (xForTime (processor.referenceCueTime (selected)) - x) <= 7.0f)
        return selected;

    int best = -1;
    float bestDistance = 8.0f;
    for (int i = 0; i < SpectrumProcessor::maxReferenceCues; ++i)
    {
        if (! processor.referenceCueActive (i))
            continue;

        const float distance = std::abs (xForTime (processor.referenceCueTime (i)) - x);
        if (distance <= bestDistance)
        {
            bestDistance = distance;
            best = i;
        }
    }
    return best;
}

juce::Rectangle<float> ReferenceWaveform::cueChipBounds (int index) const
{
    const auto lane = cueLane();
    const auto p = plotArea();
    const float w = 66.0f;
    const float h = juce::jmax (12.0f, lane.getHeight() - 3.0f);
    const float centre = xForTime (processor.referenceCueTime (index));
    const float x = juce::jlimit (p.getX(), juce::jmax (p.getX(), p.getRight() - w), centre - w * 0.5f);
    return { x, lane.getY() + 1.5f, w, h };
}

double ReferenceWaveform::quantizeCueTime (double seconds) const
{
    return processor.quantizeReferenceTime (seconds);
}

int ReferenceWaveform::cueAtPoint (juce::Point<float> point) const
{
    const int selected = processor.referenceSelectedCue();

    if (selected >= 0 && selected < SpectrumProcessor::maxReferenceCues
        && processor.referenceCueActive (selected)
        && cueChipBounds (selected).contains (point))
        return selected;

    for (int i = SpectrumProcessor::maxReferenceCues - 1; i >= 0; --i)
        if (processor.referenceCueActive (i) && cueChipBounds (i).contains (point))
            return i;

    if (plotArea().contains (point))
        return cueAt (point.x);

    return -1;
}

juce::Rectangle<float> ReferenceWaveform::cueLoopBarBounds (int slot) const
{
    const auto lane = loopLane();
    const double s = processor.referenceCueTime (slot);
    const double e = processor.referenceCueLoopEnd (slot);
    float x1 = xForTime (juce::jmin (s, e));
    float x2 = xForTime (juce::jmax (s, e));
    float w = juce::jmax (16.0f, x2 - x1);
    float x = juce::jlimit (lane.getX(), juce::jmax (lane.getX(), lane.getRight() - w), x1);
    return { x, lane.getY() + 1.0f, w, lane.getHeight() - 2.0f };
}

int ReferenceWaveform::cueLoopBarAt (juce::Point<float> point) const
{
    for (int i = 0; i < SpectrumProcessor::maxReferenceCues; ++i)
        if (processor.referenceCueActive (i) && processor.referenceCueLoopSet (i)
            && cueLoopBarBounds (i).contains (point))
            return i;
    return -1;
}

bool ReferenceWaveform::nearLoopStart (float x) const
{
    if (duration <= 1.0e-9)
        return false;
    return std::abs (xForTime (processor.referenceRegionStart()) - x) <= 14.0f;
}

bool ReferenceWaveform::nearLoopEnd (float x) const
{
    if (duration <= 1.0e-9)
        return false;
    return std::abs (xForTime (processor.referenceRegionEnd()) - x) <= 14.0f;
}

//==============================================================================
void ReferenceWaveform::refresh()
{
    const int rev = processor.referenceRevision();
    if (rev == cachedRevision)
        return;

    cachedRevision = rev;
    waveMin = processor.referenceWaveMin();
    waveMax = processor.referenceWaveMax();

    const double previousDuration = duration;
    duration = processor.referenceDuration();

    if (duration <= 1.0e-9)
    {
        viewStart = viewEnd = 0.0;
    }
    else if (previousDuration <= 1.0e-9 || viewEnd <= viewStart || viewEnd > duration + 1.0e-6)
    {
        viewStart = 0.0;
        viewEnd = duration;
    }
    else
    {
        clampView();
    }

    repaint();
}

void ReferenceWaveform::setPreviewRegion (double startSeconds, double endSeconds)
{
    previewActive = true;
    const double limit = juce::jmax (0.0, duration);
    previewStart = juce::jlimit (0.0, limit, startSeconds);
    previewEnd = juce::jlimit (previewStart, limit, endSeconds);
    repaint();
}

void ReferenceWaveform::clearPreview()
{
    previewActive = false;
    repaint();
}

//==============================================================================
void ReferenceWaveform::showLoopMenu (double atSeconds)
{
    juce::PopupMenu menu;
    menu.addSectionHeader (u8 ("Loop y navegacion"));
    menu.addItem (1, u8 ("Crear loop desde aqui"), atSeconds >= 0.0 && atSeconds < duration);
    menu.addItem (2, u8 ("Zoom al loop"));
    menu.addItem (3, u8 ("Ver todo"));
    menu.addSeparator();
    menu.addItem (4, u8 ("Restablecer region"));
    menu.addItem (5, u8 ("Borrar marcador de loop"));

    auto safe = juce::Component::SafePointer<ReferenceWaveform> (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                        [safe, atSeconds] (int result)
                        {
                            if (safe == nullptr)
                                return;

                            if (result == 1 && safe->onLoopChanged != nullptr)
                                safe->onLoopChanged (atSeconds,
                                                     juce::jmax (atSeconds + 0.05,
                                                                 safe->processor.referenceRegionEnd()));
                            else if (result == 2)
                                safe->zoomToRegion();
                            else if (result == 3)
                                safe->fitAll();
                            else if (result == 4 && safe->onResetLoop != nullptr)
                                safe->onResetLoop();
                            else if (result == 5 && safe->onDeleteLoop != nullptr)
                                safe->onDeleteLoop();
                        });
}

void ReferenceWaveform::showCueMenu (int index)
{
    if (! processor.referenceCueActive (index))
        return;

    const bool hasLoop = processor.referenceCueLoopEnabled (index);
    const bool loopsAllowed = processor.referencePlaybackMode()
                                != SpectrumProcessor::RefPlaybackMode::Sync;

    juce::PopupMenu menu;
    menu.addSectionHeader (processor.referenceCueName (index));
    menu.addItem (1, u8 ("Saltar al cue"));
    menu.addItem (2, u8 ("Renombrar cue"));
    menu.addSeparator();
    menu.addItem (3, u8 ("Loop desde este cue"), hasLoop, loopsAllowed);
    menu.addItem (4, u8 ("Quitar loop del cue"), false, hasLoop);
    menu.addSeparator();
    menu.addItem (5, u8 ("Eliminar cue"));

    auto safe = juce::Component::SafePointer<ReferenceWaveform> (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                        [safe, index] (int result)
                        {
                            if (safe == nullptr || result == 0)
                                return;

                            if (result == 1 && safe->onSelectCue != nullptr)
                                safe->onSelectCue (index);
                            else if (result == 2)
                                safe->promptRename (index);
                            else if (result == 3 && safe->onCueLoop != nullptr)
                                safe->onCueLoop (index);
                            else if (result == 4)
                            {
                                safe->processor.setReferenceCueLoopEnabled (index, false);
                                safe->repaint();
                            }
                            else if (result == 5 && safe->onRemoveCue != nullptr)
                                safe->onRemoveCue (index);
                        });
}

void ReferenceWaveform::promptRename (int index)
{
    if (! processor.referenceCueActive (index))
        return;

    auto* window = new juce::AlertWindow (u8 ("Renombrar cue"),
                                          u8 ("Nombre del cue:"),
                                          juce::MessageBoxIconType::NoIcon,
                                          this);
    window->addTextEditor ("name", processor.referenceCueName (index));
    window->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton (u8 ("Cancelar"), 0, juce::KeyPress (juce::KeyPress::escapeKey));

    auto safe = juce::Component::SafePointer<ReferenceWaveform> (this);
    window->enterModalState (true,
        juce::ModalCallbackFunction::create ([safe, window, index] (int result)
        {
            if (result == 1 && safe != nullptr && safe->onRenameCue != nullptr)
                safe->onRenameCue (index, window->getTextEditorContents ("name"));
        }),
        true);
}

//==============================================================================
void ReferenceWaveform::drawCue (juce::Graphics& g, int index) const
{
    const auto p = plotArea();
    const auto chip = cueChipBounds (index);
    const bool selected = index == processor.referenceSelectedCue();
    const float x = xForTime (processor.referenceCueTime (index));

    // Cues outside the zoomed view are hidden instead of piling up at the
    // edges; selecting a cue zooms to its region.
    if (x < p.getX() - 1.0f || x > p.getRight() + 1.0f)
        return;

    const bool hovered = index == hoverCue;
    if (hovered && ! selected)
    {
        g.setColour (refCue.withAlpha (0.18f));
        g.fillRect (juce::Rectangle<float> (x - 2.0f, p.getY(), 5.0f, p.getHeight()));
    }
    g.setColour (selected ? refCueSel : (hovered ? refCue : refCue.withAlpha (0.85f)));
    g.drawVerticalLine (int (x), p.getY(), p.getBottom());

    juce::Path triangle;
    triangle.addTriangle (x - 4.5f, p.getY(), x + 4.5f, p.getY(), x, p.getY() + 7.0f);
    g.fillPath (triangle);

    g.setColour (selected ? refCueSel.withAlpha (0.32f)
                           : refCue.withAlpha (hovered ? 0.30f : 0.16f));
    g.fillRoundedRectangle (chip, 3.0f);
    g.setColour (selected ? refCueSel : refCue.withAlpha (hovered ? 0.95f : 0.7f));
    g.drawRoundedRectangle (chip, hovered ? 1.5f : 1.0f, 1.0f);

    g.setColour (selected ? juce::Colours::black : refText);
    g.setFont (selected ? refFont9Bold : refFont9);
    g.drawFittedText (processor.referenceCueName (index),
                      chip.toNearestInt().reduced (3, 0),
                      juce::Justification::centred, 1, 0.7f);
}

void ReferenceWaveform::drawTimeRuler (juce::Graphics& g, const juce::Rectangle<float>& area) const
{
    g.setColour (refPanel);
    g.fillRect (area);

    const double span = viewEnd - viewStart;
    if (span <= 0.0)
        return;

    const double step = niceStep (span, area.getWidth());
    const double first = std::ceil (viewStart / step) * step;

    g.setFont (refFont9);

    const int tickCount = int (std::floor ((viewEnd - first) / step + 1.0e-6));
    for (int i = 0; i <= tickCount; ++i)
    {
        const double t = first + double (i) * step;
        const float x = xForTime (t);
        if (x < area.getX() - 1.0f || x > area.getRight() + 1.0f)
            continue;

        g.setColour (refDim.withAlpha (0.55f));
        g.drawVerticalLine (int (x), area.getBottom() - 5.0f, area.getBottom());

        const juce::String label = clockText (t);
        g.setColour (refDim);
        g.drawText (label, int (x) - 26, int (area.getY()) + 1, 52, 12,
                    juce::Justification::centred, false);
    }

    g.setColour (refLine.withAlpha (0.7f));
    g.drawHorizontalLine (int (area.getBottom()), area.getX(), area.getRight());
}

void ReferenceWaveform::drawOverview (juce::Graphics& g, const juce::Rectangle<float>& area) const
{
    g.setColour (refPanel);
    g.fillRoundedRectangle (area, 3.0f);
    g.setColour (refLine.withAlpha (0.7f));
    g.drawRoundedRectangle (area, 3.0f, 1.0f);

    if (waveMin.empty() || waveMax.empty() || duration <= 1.0e-9)
        return;

    const int columns = juce::jmax (1, int (area.getWidth()));
    const int points = int (waveMin.size());
    const float mid = area.getCentreY();
    const float scale = area.getHeight() * 0.42f;

    for (int c = 0; c < columns; ++c)
    {
        const int idx = juce::jlimit (0, points - 1, c * points / columns);
        const float mn = juce::jlimit (-1.0f, 1.0f, waveMin[size_t (idx)]);
        const float mx = juce::jlimit (-1.0f, 1.0f, waveMax[size_t (idx)]);
        const float y1 = mid - mx * scale;
        const float y2 = mid - mn * scale;
        g.setColour (refWave.withAlpha (0.45f));
        g.drawVerticalLine (int (area.getX() + float (c)),
                            juce::jmin (y1, y2),
                            juce::jmax (y1, y2) + 1.0f);
    }

    // Loop region tint.
    const double rs = previewActive ? previewStart : processor.referenceRegionStart();
    const double re = previewActive ? previewEnd   : processor.referenceRegionEnd();
    if (re > rs)
    {
        const float x1 = xForOverview (rs);
        const float x2 = xForOverview (re);
        g.setColour (refAccent.withAlpha (0.18f));
        g.fillRect (juce::Rectangle<float> (x1, area.getY(), juce::jmax (1.0f, x2 - x1), area.getHeight()));
    }

    // Current view window.
    const float vx1 = xForOverview (viewStart);
    const float vx2 = xForOverview (viewEnd);
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    g.fillRect (juce::Rectangle<float> (vx1, area.getY(), juce::jmax (2.0f, vx2 - vx1), area.getHeight()));
    g.setColour (juce::Colours::white.withAlpha (0.55f));
    g.drawRect (juce::Rectangle<float> (vx1, area.getY(), juce::jmax (2.0f, vx2 - vx1), area.getHeight()), 1.0f);

}

void ReferencePlayheadLayer::paint (juce::Graphics& g)
{
    const auto& w = owner;
    if (w.waveMin.empty() || w.waveMax.empty() || w.duration <= 1.0e-9)
        return;

    // Overview strip playhead.
    {
        const auto area = w.overviewArea();
        const float px = w.xForOverview (w.processor.referencePosition());
        g.setColour (refPlay);
        g.drawVerticalLine (int (px), area.getY(), area.getBottom());
    }

    // Plot playhead and head marker.
    {
        const auto p = w.plotArea();
        const double position = w.processor.referencePosition();
        if (position >= w.viewStart && position <= w.viewEnd)
        {
            const float px = w.xForTime (position);
            g.setColour (refPlay);
            g.drawVerticalLine (int (px), p.getY() - 1.0f, p.getBottom());

            juce::Path head;
            head.addTriangle (px - 4.0f, p.getY() - 1.0f, px + 4.0f, p.getY() - 1.0f,
                              px, p.getY() + 5.0f);
            g.fillPath (head);

            // Time flag, always visible (Fase2 item3).
            const int boxW = 46;
            const int bx = juce::jlimit (int (p.getX()) + 1, int (p.getRight()) - boxW - 1,
                                         int (px) - boxW / 2);
            g.setColour (refPlay);
            g.fillRoundedRectangle (juce::Rectangle<float> (float (bx), p.getY() + 8.0f,
                                                            float (boxW), 14.0f), 3.0f);
            g.setColour (juce::Colours::black);
            g.setFont (refFont9Bold);
            g.drawText (clockText (position), bx, int (p.getY()) + 8, boxW, 14,
                        juce::Justification::centred, false);
        }
    }
}

void ReferenceWaveform::resized()
{
    playheadLayer.setBounds (getLocalBounds());
}

void ReferenceWaveform::paint (juce::Graphics& g)
{
    PerfScope paintPerf (paintTotalMs, paintCount, paintMaxMs);
    const auto bounds = getLocalBounds().toFloat();

    g.setColour (refBg);
    g.fillRoundedRectangle (bounds, 5.0f);
    g.setColour (refLine);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 5.0f, 1.0f);

    if (waveMin.empty() || waveMax.empty() || duration <= 1.0e-9)
    {
        g.setColour (refDim);
        g.setFont (refFont12);
        g.drawText (u8 ("Sin referencia cargada. Carga un archivo en una ranura."),
                    getLocalBounds(), juce::Justification::centred);
        return;
    }

    const auto ruler = rulerArea();
    const auto cues = cueLane();
    const auto loops = loopLane();
    const auto overview = overviewArea();
    const auto p = plotArea();

    drawTimeRuler (g, ruler);

    // Cue lane background.
    g.setColour (refPanel.darker (0.25f));
    g.fillRect (cues);
    g.setColour (refLine.withAlpha (0.5f));
    g.drawHorizontalLine (int (cues.getBottom()), cues.getX(), cues.getRight());

    // Loop lane background.
    g.setColour (refPanel.darker (0.25f));
    g.fillRect (loops);

    // Plot background and grid.
    g.setColour (refPanel.darker (0.35f));
    g.fillRect (p);

    const double span = juce::jmax (1.0e-9, viewEnd - viewStart);
    const double pps = double (p.getWidth()) / span;

    // Beat/bar grid when a tempo is known and the bars are wide enough to
    // read (Metric AB has no snapping at all; this is our own aid for
    // placing cues and loops). Falls back to the adaptive seconds grid.
    const double barSec = processor.referenceBarSeconds();
    const bool musical = processor.referenceHasTempo() && barSec * pps >= 8.0;
    if (musical)
    {
        const double beatSec = barSec / 4.0;
        const double firstBeat = std::ceil (viewStart / beatSec - 1.0e-9) * beatSec;
        for (double t = firstBeat; t <= viewEnd + 1.0e-9; t += beatSec)
        {
            const float x = xForTime (t);
            if (x < p.getX() - 1.0f || x > p.getRight() + 1.0f)
                continue;
            const double barPos = t / barSec;
            const bool isBar = std::abs (barPos - std::round (barPos)) < 1.0e-6;
            if (isBar)
                continue; // drawn below with the strong style
            g.setColour (refText.withAlpha (0.10f));
            g.drawVerticalLine (int (x), p.getY(), p.getBottom());
        }

        const double firstBar = std::ceil (viewStart / barSec - 1.0e-9) * barSec;
        g.setFont (refFont9);
        for (double t = firstBar; t <= viewEnd + 1.0e-9; t += barSec)
        {
            const float x = xForTime (t);
            if (x < p.getX() - 1.0f || x > p.getRight() + 1.0f)
                continue;
            g.setColour (refText.withAlpha (0.28f));
            g.drawVerticalLine (int (x), p.getY(), p.getBottom());
            if (barSec * pps >= 46.0f)
            {
                const int barNo = int (std::floor (t / barSec + 1.0e-9)) + 1;
                g.setColour (refDim.withAlpha (0.55f));
                g.drawText ("b" + juce::String (barNo), int (x) + 3, int (p.getY()) + 4,
                            40, 11, juce::Justification::centredLeft, false);
            }
        }
    }
    else
    {
        const double step = niceStep (span, p.getWidth());
        const double firstGrid = std::ceil (viewStart / step) * step;
        const int gridCount = int (std::floor ((viewEnd - firstGrid) / step + 1.0e-6));
        for (int i = 0; i <= gridCount; ++i)
        {
            const double t = firstGrid + double (i) * step;
            const float x = xForTime (t);
            if (x < p.getX() - 1.0f || x > p.getRight() + 1.0f)
                continue;
            g.setColour (refLine.withAlpha (0.22f));
            g.drawVerticalLine (int (x), p.getY(), p.getBottom());
        }
    }

    g.setColour (refLine.withAlpha (0.55f));
    g.drawHorizontalLine (int (p.getCentreY()), p.getX(), p.getRight());

    // Region (or preview region for the range chooser).
    double regionStart = previewActive ? previewStart : processor.referenceRegionStart();
    double regionEnd   = previewActive ? previewEnd   : processor.referenceRegionEnd();
    if (regionEnd <= regionStart)
    {
        regionStart = 0.0;
        regionEnd = duration;
    }
    if (dragMode == DragMode::MoveLoop)
    {
        regionStart = juce::jmax (0.0, dragA);
        regionEnd = juce::jmin (duration, dragB);
    }

    const bool loopOn = previewActive || processor.isReferenceLoop();
    const float rx1 = xForTime (regionStart);
    const float rx2 = xForTime (regionEnd);

    g.setColour (juce::Colours::black.withAlpha (0.40f));
    if (rx1 > p.getX())
        g.fillRect (juce::Rectangle<float> (p.getX(), p.getY(), rx1 - p.getX(), p.getHeight()));
    if (rx2 < p.getRight())
        g.fillRect (juce::Rectangle<float> (rx2, p.getY(), p.getRight() - rx2, p.getHeight()));

    g.setColour (refAccent.withAlpha (loopOn ? 0.16f : 0.10f));
    g.fillRect (juce::Rectangle<float> (rx1, p.getY(), juce::jmax (1.0f, rx2 - rx1), p.getHeight()));

    const int waveMode = processor.referenceWaveViewMode();

    // Mix waveform (v0.38): warm white, captured on the reference timeline.
    if (waveMode >= 1)
    {
        const auto& mixMin = processor.referenceMixWaveMin();
        const auto& mixMax = processor.referenceMixWaveMax();
        const int mpoints = int (mixMin.size());
        if (mpoints > 0 && duration > 1.0e-9)
        {
            const int mixColumns = juce::jmax (1, int (p.getWidth()));
            for (int c = 0; c < mixColumns; ++c)
            {
                const double t0 = viewStart + span * double (c) / double (mixColumns);
                const double t1 = viewStart + span * double (c + 1) / double (mixColumns);
                int i0 = int (std::floor (t0 / duration * double (mpoints)));
                int i1 = int (std::ceil  (t1 / duration * double (mpoints)));
                i0 = juce::jlimit (0, mpoints - 1, i0);
                i1 = juce::jlimit (i0, mpoints - 1, i1);

                float mn = 0.0f, mx = 0.0f;
                for (int i = i0; i <= i1; ++i)
                {
                    mn = juce::jmin (mn, mixMin[size_t (i)]);
                    mx = juce::jmax (mx, mixMax[size_t (i)]);
                }

                const float x = p.getX() + float (c);
                const float y1 = p.getCentreY() - juce::jlimit (-1.0f, 1.0f, mx) * p.getHeight() * 0.45f;
                const float y2 = p.getCentreY() - juce::jlimit (-1.0f, 1.0f, mn) * p.getHeight() * 0.45f;

                g.setColour (juce::Colour (0xfff3f7fb).withAlpha (0.60f));
                g.drawVerticalLine (int (x), juce::jmin (y1, y2), juce::jmax (y1, y2) + 1.0f);
            }
        }
    }

    // Waveform envelope for the visible range (reference).
    if (waveMode != 1)
    {
    const int columns = juce::jmax (1, int (p.getWidth()));
    const int points = int (waveMin.size());
    for (int c = 0; c < columns; ++c)
    {
        const double t0 = viewStart + span * double (c) / double (columns);
        const double t1 = viewStart + span * double (c + 1) / double (columns);

        int i0 = int (std::floor (t0 / duration * double (points)));
        int i1 = int (std::ceil  (t1 / duration * double (points)));
        i0 = juce::jlimit (0, points - 1, i0);
        i1 = juce::jlimit (i0, points - 1, i1);

        float mn = 0.0f, mx = 0.0f;
        for (int i = i0; i <= i1; ++i)
        {
            mn = juce::jmin (mn, waveMin[size_t (i)]);
            mx = juce::jmax (mx, waveMax[size_t (i)]);
        }

        const float x = p.getX() + float (c);
        const float y1 = p.getCentreY() - juce::jlimit (-1.0f, 1.0f, mx) * p.getHeight() * 0.45f;
        const float y2 = p.getCentreY() - juce::jlimit (-1.0f, 1.0f, mn) * p.getHeight() * 0.45f;

        g.setColour (refWave.withAlpha (0.92f));
        g.drawVerticalLine (int (x), juce::jmin (y1, y2), juce::jmax (y1, y2) + 1.0f);
    }
    } // waveMode != 1

    // Legend for the layered view.
    if (waveMode == 2)
    {
        g.setFont (refFont9);
        g.setColour (juce::Colour (0xfff3f7fb).withAlpha (0.85f));
        g.drawText (u8 ("mezcla"), int (p.getRight()) - 108, int (p.getY()) + 4,
                    46, 11, juce::Justification::centredLeft, false);
        g.setColour (refWave);
        g.drawText (u8 ("referencia"), int (p.getRight()) - 58, int (p.getY()) + 4,
                    58, 11, juce::Justification::centredLeft, false);
    }

    // Loop brackets: top bar (Metric AB style), grab flags at any height,
    // and a hover halo so micro-adjusting start/end never needs hunting.
    const bool hovStart = hoverPlot && nearLoopStart (hoverX);
    const bool hovEnd = hoverPlot && nearLoopEnd (hoverX);
    const float flagSize = (hovStart || hovEnd) ? 11.0f : 8.0f;

    if (loopOn)
    {
        g.setColour (refAccent.withAlpha (0.85f));
        g.fillRect (juce::Rectangle<float> (rx1, p.getY(), juce::jmax (1.0f, rx2 - rx1), 5.0f));
    }

    if (hovStart)
    {
        g.setColour (refAccent.withAlpha (0.18f));
        g.fillRect (juce::Rectangle<float> (rx1 - 7.0f, p.getY(), 15.0f, p.getHeight()));
    }
    if (hovEnd)
    {
        g.setColour (refAccent.withAlpha (0.18f));
        g.fillRect (juce::Rectangle<float> (rx2 - 7.0f, p.getY(), 15.0f, p.getHeight()));
    }

    g.setColour (loopOn ? refAccent : refDim);
    g.drawVerticalLine (int (rx1), p.getY(), p.getBottom());
    g.drawVerticalLine (int (rx2), p.getY(), p.getBottom());
    g.drawHorizontalLine (int (p.getY()), rx1, rx2);

    juce::Path startHandle, endHandle;
    startHandle.addTriangle (rx1, p.getY(), rx1 + flagSize, p.getY(),
                             rx1, p.getY() + flagSize);
    endHandle.addTriangle (rx2, p.getY(), rx2 - flagSize, p.getY(),
                           rx2, p.getY() + flagSize);
    g.fillPath (startHandle);
    g.fillPath (endHandle);

    // Body hint / move readout.
    if (rx2 - rx1 >= 140.0f)
    {
        g.setFont (refFont9);
        const juce::String bodyLabel = dragMode == DragMode::MoveLoop
            ? (u8 ("moviendo  ") + clockText (juce::jmin (dragA, dragB)) + u8 ("  →  ")
               + clockText (juce::jmax (dragA, dragB)))
            : u8 ("arrastrar el cuerpo = mover la región");
        g.setColour (refAccent.withAlpha (dragMode == DragMode::MoveLoop ? 0.95f : 0.70f));
        g.drawText (bodyLabel, int (rx1) + 12, int (p.getY()) + 10,
                    int (rx2 - rx1) - 24, 13, juce::Justification::centredLeft, false);
    }

    // Cue markers.
    for (int i = 0; i < SpectrumProcessor::maxReferenceCues; ++i)
        if (processor.referenceCueActive (i))
            drawCue (g, i);

    // Provisional drag region.
    if (dragMode == DragMode::NewLoop || dragMode == DragMode::LoopStart || dragMode == DragMode::LoopEnd)
    {
        const float dx1 = xForTime (juce::jmin (dragA, dragB));
        const float dx2 = xForTime (juce::jmax (dragA, dragB));
        g.setColour (refAccent.withAlpha (0.22f));
        g.fillRect (juce::Rectangle<float> (dx1, p.getY(), juce::jmax (1.0f, dx2 - dx1), p.getHeight()));
        g.setColour (refAccent);
        g.drawRect (juce::Rectangle<float> (dx1, p.getY(), juce::jmax (1.0f, dx2 - dx1), p.getHeight()), 1.0f);
    }

    // Cue being dragged.
    if (dragMode == DragMode::Cue && dragCue >= 0 && cueDragged)
    {
        const float x = xForTime (cueDragTime);
        g.setColour (refCueSel.withAlpha (0.85f));
        g.drawVerticalLine (int (x), p.getY(), p.getBottom());
        g.setFont (refFont9);
        g.drawText (clockText (cueDragTime), int (x) - 28, int (p.getBottom()) - 16, 56, 12,
                    juce::Justification::centred, false);
    }

    // Hover readout; while dragging (seek / loop edits) the line becomes a
    // dashed guide and the time bubble stays pinned to the bottom edge.
    const bool guideDragging = dragMode == DragMode::Seek || dragMode == DragMode::NewLoop
        || dragMode == DragMode::LoopStart || dragMode == DragMode::LoopEnd
        || dragMode == DragMode::MoveLoop;
    const bool showReadout = (hoverPlot || guideDragging)
        && hoverX >= p.getX() && hoverX <= p.getRight();
    if (showReadout)
    {
        if (guideDragging)
        {
            g.setColour (juce::Colours::white.withAlpha (0.75f));
            const float dash[] = { 4.0f, 4.0f };
            g.drawDashedLine (juce::Line<float> (hoverX, p.getY(), hoverX, p.getBottom()),
                              dash, 2, 0.0f, 1.2f);
        }
        else
        {
            g.setColour (juce::Colours::white.withAlpha (0.28f));
            g.drawVerticalLine (int (hoverX), p.getY(), p.getBottom());
        }

        const juce::String label = clockText (timeAt (hoverX));
        const int boxW = 52;
        const int bx = juce::jlimit (int (p.getX()), int (p.getRight()) - boxW, int (hoverX) - boxW / 2);
        g.setColour (juce::Colours::black.withAlpha (0.72f));
        g.fillRoundedRectangle (juce::Rectangle<float> (float (bx), p.getBottom() - 17.0f,
                                                        float (boxW), 14.0f), 2.0f);
        g.setColour (refText);
        g.setFont (refFont9);
        g.drawText (label, bx, int (p.getBottom()) - 17, boxW, 14,
                    juce::Justification::centred, false);
    }

    // Cue loop frames (slots 1-5). Each cue keeps its own loop end.
    g.setFont (refFont9Bold);
    const int selectedCue = processor.referenceSelectedCue();
    for (int i = 0; i < SpectrumProcessor::maxReferenceCues; ++i)
    {
        if (! processor.referenceCueActive (i) || ! processor.referenceCueLoopSet (i))
            continue;

        const auto bar = cueLoopBarBounds (i);
        const bool active = i == selectedCue;
        g.setColour (active ? refAccent.withAlpha (0.55f) : juce::Colour (0xff3f6d8c).withAlpha (0.45f));
        g.fillRoundedRectangle (bar, 2.0f);
        g.setColour (active ? refAccent : refLine.brighter (0.3f));
        g.drawRoundedRectangle (bar, 2.0f, 1.0f);
        g.setColour (active ? juce::Colours::black : refText);
        g.drawText (juce::String (i + 1), bar.toNearestInt(), juce::Justification::centred, false);
    }

    drawOverview (g, overview);
}

//==============================================================================
void ReferenceWaveform::mouseDown (const juce::MouseEvent& e)
{
    hoverX = e.position.x;
    hoverPlot = plotArea().contains (e.position);

    // Overview always works, even in read-only mode.
    if (overviewArea().contains (e.position))
    {
        dragMode = DragMode::OverviewPan;
        overviewAnchor = overviewTimeAt (e.position.x) - viewStart;
        pressX = e.position.x;
        return;
    }

    if (readOnly)
        return;

    if (e.mods.isRightButtonDown())
    {
        const int cue = cueAtPoint (e.position);
        if (cue >= 0)
            showCueMenu (cue);
        else
            showLoopMenu (plotArea().contains (e.position) ? timeAt (e.position.x) : -1.0);
        return;
    }

    // v0.39: tocar la regla de tiempo busca y reproduce desde ese punto.
    if (rulerArea().contains (e.position))
    {
        pressX = e.position.x;
        pressTime = timeAt (e.position.x);
        dragA = dragB = pressTime;
        dragMode = DragMode::Seek;
        if (onSeek != nullptr)
            onSeek (pressTime);
        return;
    }

    // Clicking the plot always seeks to the clicked time. Cue chips still
    // behave as handles (click to jump, drag to move), so a click near a cue
    // line no longer teleports to that cue.
    const int cue = cueLane().contains (e.position) ? cueAtPoint (e.position) : -1;
    if (cue >= 0)
    {
        dragMode = DragMode::Cue;
        dragCue = cue;
        cueDragged = false;
        cueDragTime = processor.referenceCueTime (cue);
        pressX = e.position.x;
        return;
    }

    const int cueLoop = cueLoopBarAt (e.position);
    if (cueLoop >= 0
        && processor.referencePlaybackMode() != SpectrumProcessor::RefPlaybackMode::Sync)
    {
        dragMode = DragMode::None;
        if (onSelectCue != nullptr)
            onSelectCue (cueLoop);
        return;
    }

    // The loop lane: dragging inside the current loop moves the whole
    // region (Metric AB style); dragging anywhere else in the lane defines
    // a new region. The plot never creates loops, so marking a cue
    // (double click) can't become an accidental loop selection.
    if (loopLane().contains (e.position)
        && processor.referencePlaybackMode() != SpectrumProcessor::RefPlaybackMode::Sync)
    {
        pressX = e.position.x;
        pressTime = timeAt (e.position.x);
        const double rs = processor.referenceRegionStart();
        const double re = processor.referenceRegionEnd();
        // v0.39: los extremos se agarran primero (tolerancia amplia, Metric AB).
        if (nearLoopEnd (e.position.x))
            dragMode = DragMode::LoopEnd;
        else if (nearLoopStart (e.position.x))
            dragMode = DragMode::LoopStart;
        else if (re > rs && pressTime >= rs && pressTime <= re)
        {
            moveBaseA = rs;
            moveBaseB = re;
            dragMode = DragMode::MoveLoop;
        }
        else
        {
            dragA = dragB = pressTime;
            dragMode = DragMode::NewLoop;
        }
        repaint();
        return;
    }

    if (! plotArea().contains (e.position))
        return;

    pressX = e.position.x;
    pressTime = timeAt (e.position.x);
    dragA = dragB = pressTime;

    const bool loopsAllowed = processor.referencePlaybackMode()
                                != SpectrumProcessor::RefPlaybackMode::Sync;

    // Loop edges are grab handles at ANY height of the plot (the old12 px
    // strip made micro-adjustments painful), so start/end corrections never
    // need hunting for the pixel.
    if (loopsAllowed && nearLoopEnd (e.position.x))
        dragMode = DragMode::LoopEnd;
    else if (loopsAllowed && nearLoopStart (e.position.x))
        dragMode = DragMode::LoopStart;
    else if (e.mods.isShiftDown())
    {
        // Shift+drag scrubs the playback position with live follow.
        dragMode = DragMode::Seek;
        if (onSeek != nullptr)
            onSeek (pressTime);
    }
    else
    {
        // Default drag scrolls the view (Metric AB: "Drag to scroll
        // left/right"); a click without dragging still seeks on mouse-up.
        dragMode = DragMode::ViewPan;
        panViewStart = viewStart;
    }

    repaint();
}

void ReferenceWaveform::mouseDrag (const juce::MouseEvent& e)
{
    hoverX = e.position.x;
    hoverPlot = plotArea().contains (e.position);

    if (dragMode == DragMode::OverviewPan)
    {
        const double span = viewEnd - viewStart;
        viewStart = overviewTimeAt (e.position.x) - overviewAnchor;
        viewEnd = viewStart + span;
        clampView();
        followPlayhead = false;
        notifyViewChanged();
        repaint();
        return;
    }

    if (readOnly)
        return;

    if (dragMode == DragMode::Cue)
    {
        if (std::abs (e.position.x - pressX) > 3.0f)
        {
            cueDragged = true;
            cueDragTime = e.mods.isAltDown() ? timeAt (e.position.x)
                                             : quantizeCueTime (timeAt (e.position.x));
            repaint();
        }
        return;
    }

    if (dragMode == DragMode::ViewPan)
    {
        const double span = viewEnd - viewStart;
        const double plotW = juce::jmax (1.0f, plotArea().getWidth());
        viewStart = panViewStart - double (e.position.x - pressX) * span / plotW;
        viewEnd = viewStart + span;
        clampView();
        followPlayhead = false;
        notifyViewChanged();
        repaint();
        return;
    }

    if (dragMode == DragMode::MoveLoop)
    {
        const double delta = timeAt (e.position.x) - pressTime;
        const double length = moveBaseB - moveBaseA;
        const double na = juce::jlimit (0.0, juce::jmax (0.0, duration - length),
                                        moveBaseA + delta);
        dragA = na;
        dragB = na + length;
        repaint();
        return;
    }

    if (dragMode == DragMode::LoopStart)
    {
        dragB = processor.referenceRegionEnd();
        dragA = juce::jmin (dragB - 0.05, timeAt (e.position.x));
        repaint();
        return;
    }

    if (dragMode == DragMode::LoopEnd)
    {
        dragA = processor.referenceRegionStart();
        dragB = juce::jmax (dragA + 0.05, timeAt (e.position.x));
        repaint();
        return;
    }

    if (dragMode == DragMode::Seek)
    {
        dragB = timeAt (e.position.x);
        if (onSeek != nullptr && std::abs (e.position.x - pressX) > 1.0f)
            onSeek (dragB);
        repaint();
        return;
    }

    if (dragMode == DragMode::NewLoop)
    {
        const double t = timeAt (e.position.x);
        dragA = juce::jmin (pressTime, t);
        dragB = juce::jmax (pressTime, t);
        repaint();
    }
}

void ReferenceWaveform::mouseUp (const juce::MouseEvent& e)
{
    const auto mode = dragMode;
    dragMode = DragMode::None;

    if (mode == DragMode::OverviewPan)
    {
        // v0.39: un toque sin arrastrar en la miniatura reproduce desde ahi.
        if (std::abs (e.position.x - pressX) < 4.0f && onSeek != nullptr)
            onSeek (overviewTimeAt (e.position.x));
        return;
    }

    if (readOnly)
        return;

    if (mode == DragMode::ViewPan)
    {
        // A click without a real drag seeks; a drag only moved the view.
        if (std::abs (e.position.x - pressX) < 4.0f && onSeek != nullptr)
            onSeek (pressTime);
        repaint();
        return;
    }

    if (mode == DragMode::MoveLoop)
    {
        if (dragB - dragA > 0.05 && onFreeLoopChanged != nullptr)
            onFreeLoopChanged (dragA, dragB);
        else if (std::abs (e.position.x - pressX) < 4.0f && onSeek != nullptr)
            onSeek (pressTime); // v0.39: tocar el cuerpo sin arrastrar = reproducir
        repaint();
        return;
    }

    if (mode == DragMode::Cue)
    {
        const int index = dragCue;
        const bool moved = cueDragged;
        const double target = cueDragTime;
        dragCue = -1;
        cueDragged = false;

        if (index >= 0)
        {
            if (moved && onCueMoved != nullptr)
                onCueMoved (index, target);
            else if (! moved && onSelectCue != nullptr)
                onSelectCue (index);
        }

        repaint();
        return;
    }

    if (mode == DragMode::LoopStart || mode == DragMode::LoopEnd || mode == DragMode::NewLoop)
    {
        if (dragB - dragA > 0.05)
        {
            if (mode == DragMode::NewLoop)
            {
                if (onFreeLoopChanged != nullptr)
                    onFreeLoopChanged (dragA, dragB);
            }
            else if (onLoopChanged != nullptr)
            {
                onLoopChanged (dragA, dragB);
            }
        }
        else if (onSeek != nullptr)
        {
            onSeek (pressTime);
        }
    }
    else if (mode == DragMode::Seek && onSeek != nullptr)
    {
        onSeek (dragB);
    }

    repaint();
}

void ReferenceWaveform::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (readOnly || ! plotArea().contains (e.position))
        return;

    if (onAddCue != nullptr)
        onAddCue (e.mods.isAltDown() ? timeAt (e.position.x)
                                     : quantizeCueTime (timeAt (e.position.x)));
}

void ReferenceWaveform::mouseMove (const juce::MouseEvent& e)
{
    ++mouseMoveCount;
    hoverX = e.position.x;
    hoverPlot = plotArea().contains (e.position);

    hoverCue = cueAtPoint (e.position);
    const double hoverT = timeAt (e.position.x);
    const bool overLoopBody = ! readOnly
        && processor.referenceRegionEnd() > processor.referenceRegionStart()
        && hoverT >= processor.referenceRegionStart()
        && hoverT <= processor.referenceRegionEnd();

    if (overviewArea().contains (e.position))
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    else if (! readOnly && (nearLoopStart (e.position.x) || nearLoopEnd (e.position.x)))
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
    else if (! readOnly && hoverCue >= 0)
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    else if (! readOnly && overLoopBody
             && (loopLane().contains (e.position) || plotArea().contains (e.position)))
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    else if (! readOnly && plotArea().contains (e.position))
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    else
        setMouseCursor (juce::MouseCursor::NormalCursor);

    // Repaint only when the hover readout actually changes: a bare mouseMove
    // used to repaint the whole (expensive) waveform paint per event.
    if (! lastPaintValid || hoverCue != lastPaintHoverCue || hoverPlot != lastPaintHoverPlot
        || std::abs (hoverX - lastPaintHoverX) >= 2.0f)
    {
        lastPaintHoverX = hoverX;
        lastPaintHoverCue = hoverCue;
        lastPaintHoverPlot = hoverPlot;
        lastPaintValid = true;
        ++mouseMoveRepaintCount;
        repaint();
    }
}

void ReferenceWaveform::mouseExit (const juce::MouseEvent&)
{
    hoverX = -1.0f;
    hoverPlot = false;
    hoverCue = -1;
    lastPaintValid = false;
    repaint();
}

void ReferenceWaveform::mouseWheelMove (const juce::MouseEvent& e,
                                        const juce::MouseWheelDetails& wheel)
{
    if (duration <= 1.0e-9)
        return;

    const bool horizontal = e.mods.isShiftDown() || std::abs (wheel.deltaX) > std::abs (wheel.deltaY);

    if (horizontal)
    {
        const double amount = (wheel.deltaX != 0.0f ? double (wheel.deltaX) : double (wheel.deltaY));
        const double span = viewEnd - viewStart;
        viewStart += amount * span * 0.9;
        viewEnd = viewStart + span;
        clampView();
        followPlayhead = false;
    }
    else
    {
        const double factor = wheel.deltaY > 0.0f ? (1.0 / 1.25) : 1.25;
        zoomAt (factor, timeAt (e.position.x));
        return;
    }

    notifyViewChanged();
    repaint();
}

bool ReferenceWaveform::keyPressed (const juce::KeyPress& k)
{
    if (readOnly || duration <= 1.0e-9)
        return false;

    // KeyPress::leftKey and friends are plain ints, not constexpr, so this
    // is an if-chain instead of a switch. Digits fall through untouched and
    // keep bubbling up to the editor (band solo / reference slots).
    const auto mods = k.getModifiers();
    const double step = mods.isShiftDown() ? 30.0 : 5.0;
    const double pos = processor.referencePosition();
    const int code = k.getKeyCode();

    // Shift+1..5 jumps to that cue (digits alone keep bubbling to the
    // editor for band solo; Alt stays reserved for reference slots).
    if (mods.isShiftDown() && ! mods.isAltDown() && ! mods.isCommandDown()
        && ! mods.isCtrlDown())
    {
        int cueIndex = -1;
        if (code >= '1' && code <= '5')
            cueIndex = code - '1';
        else if (code >= juce::KeyPress::numberPad1 && code <= juce::KeyPress::numberPad5)
            cueIndex = code - juce::KeyPress::numberPad1;

        if (cueIndex >= 0)
        {
            if (processor.referenceCueActive (cueIndex) && onSelectCue != nullptr)
                onSelectCue (cueIndex);
            return true; // consumed: never falls into band solo with Shift
        }
    }

    if (code == juce::KeyPress::leftKey)
    {
        if (onSeek != nullptr) onSeek (juce::jmax (0.0, pos - step));
        return true;
    }
    if (code == juce::KeyPress::rightKey)
    {
        if (onSeek != nullptr) onSeek (juce::jmin (duration, pos + step));
        return true;
    }
    if (code == juce::KeyPress::homeKey)
    {
        if (onSeek != nullptr) onSeek (0.0);
        return true;
    }
    if (code == juce::KeyPress::endKey)
    {
        if (onSeek != nullptr) onSeek (duration);
        return true;
    }
    return false;
}

juce::String ReferenceWaveform::getTooltip()
{
    static const juce::String tip = u8 ("Rueda: zoom  |  Shift+rueda: desplazar vista  |  Arrastrar: desplazar vista  |  "
                                        "Shift+arrastrar: mover posición  |  Clic: saltar  |  Carril de loop: crear/mover  |  "
                                        "Bordes: redimensionar (a cualquier altura)  |  Doble clic: cue  |  "
                                        "Clic derecho: menú  |  Flechas: ±5 s (Shift ±30 s)  |  Inicio/Fin: extremos  |  "
                                        "Shift+1..5: saltar al cue");
    return tip;
}

//==============================================================================
namespace
{
    void styleFader (juce::Slider& s, double minValue, double maxValue, double step,
                     const juce::String& suffix, int textWidth)
    {
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::TextBoxRight, false, textWidth, 20);
        s.setRange (minValue, maxValue, step);
        s.setTextValueSuffix (suffix);
        s.setColour (juce::Slider::textBoxTextColourId, refText);
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.setColour (juce::Slider::trackColourId, refAccent);
        s.setColour (juce::Slider::thumbColourId, refText);
    }

    juce::String matchModeName (SpectrumProcessor::LoudnessMatchMode mode)
    {
        switch (mode)
        {
            case SpectrumProcessor::LoudnessMatchMode::ToA:      return "Match A";
            case SpectrumProcessor::LoudnessMatchMode::ToB:      return "Match B";
            case SpectrumProcessor::LoudnessMatchMode::ToLowest: return "Match Low";
            case SpectrumProcessor::LoudnessMatchMode::ToLufs:   return "Match LUFS";
        }
        return "Match A";
    }
}

//==============================================================================
ReferencePanel::ReferencePanel (SpectrumProcessor& p)
    : processor (p)
{
    setOpaque (true);

    addAndMakeVisible (wave);
    addAndMakeVisible (title);
    addAndMakeVisible (info);
    addAndMakeVisible (trackLabel);
    addAndMakeVisible (trackBox);
    addAndMakeVisible (prevTrackButton);
    addAndMakeVisible (nextTrackButton);
    addAndMakeVisible (referenceMenuButton);
    addAndMakeVisible (modeBox);

    for (auto* b : { &playButton, &stopButton, &prevCueButton, &nextCueButton,
                     &streamAButton, &streamBButton, &abButton, &monoButton,
                     &matchButton, &loopButton, &resetLoopButton, &deleteLoopButton,
                     &halfLoopButton, &doubleLoopButton, &loopBackButton,
                     &loopForwardButton, &zoomOutButton, &zoomInButton,
                     &fitButton, &followButton, &closeButton, &syncSetButton,
                     &waveViewButton, &bar1Button })
        addAndMakeVisible (b);

    for (auto& b : cueButtons)
        addAndMakeVisible (b);

    addAndMakeVisible (faderASlider);
    addAndMakeVisible (faderBSlider);
    addAndMakeVisible (trackGainSlider);
    addAndMakeVisible (faderALabel);
    addAndMakeVisible (faderBLabel);
    addAndMakeVisible (trackGainLabel);
    addAndMakeVisible (levelLabel);
    addAndMakeVisible (syncOffsetSlider);
    addAndMakeVisible (syncFineSlider);
    addAndMakeVisible (syncLabel);
    addAndMakeVisible (syncFineLabel);
    addAndMakeVisible (mixLabel);
    addAndMakeVisible (mixSlider);
    addAndMakeVisible (bpmLabel);
    addAndMakeVisible (bpmSlider);

    title.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    title.setColour (juce::Label::textColourId, refText);

    info.setFont (juce::Font (juce::FontOptions (10.0f)));
    info.setColour (juce::Label::textColourId, refDim);

    trackLabel.setText ("Pista B", juce::dontSendNotification);
    trackLabel.setFont (juce::Font (juce::FontOptions (10.0f)));
    trackLabel.setColour (juce::Label::textColourId, refDim);

    trackBox.setColour (juce::ComboBox::backgroundColourId, refPanel2);
    trackBox.setColour (juce::ComboBox::textColourId, refText);
    trackBox.setColour (juce::ComboBox::outlineColourId, refLine);
    trackBox.setColour (juce::ComboBox::arrowColourId, refDim);
    trackBox.setTooltip (u8 ("Lista de pistas de referencia (B) cargadas en las ranuras"));
    trackBox.onChange = [this]
    {
        const int slot = trackBox.getSelectedId() - 1;
        if (slot >= 0 && slot != processor.activeReferenceIndex())
        {
            processor.selectReference (slot);
            wave.refresh();
            wave.fitAll();
            updateControls();
            updateInfo();
        }
    };

    prevTrackButton.setTooltip (u8 ("Pista de referencia anterior"));
    prevTrackButton.onClick = [this]
    {
        processor.selectNextReference (-1);
        wave.refresh();
        wave.fitAll();
        updateControls();
        updateInfo();
    };
    nextTrackButton.setTooltip (u8 ("Pista de referencia siguiente"));
    nextTrackButton.onClick = [this]
    {
        processor.selectNextReference (1);
        wave.refresh();
        wave.fitAll();
        updateControls();
        updateInfo();
    };

    modeBox.addItemList ({ "Manual", "Latch", "Cue", "Sync" }, 1);
    modeBox.setSelectedId (1, juce::dontSendNotification);
    modeBox.setColour (juce::ComboBox::backgroundColourId, refPanel2);
    modeBox.setColour (juce::ComboBox::textColourId, refText);
    modeBox.setColour (juce::ComboBox::outlineColourId, refLine);
    modeBox.setColour (juce::ComboBox::arrowColourId, refDim);
    modeBox.setTooltip (u8 ("Metodo de reproduccion: Manual, Latch, Cue o Sync"));

    for (auto* b : { &playButton, &stopButton, &prevCueButton, &nextCueButton,
                     &streamAButton, &streamBButton, &abButton, &monoButton,
                     &matchButton, &loopButton, &resetLoopButton, &deleteLoopButton,
                     &halfLoopButton, &doubleLoopButton, &loopBackButton,
                     &loopForwardButton, &zoomOutButton, &zoomInButton,
                     &fitButton, &followButton, &closeButton, &syncSetButton,
                     &waveViewButton, &bar1Button })
        styleButton (*b);

    for (auto* b : { &playButton, &abButton, &monoButton, &loopButton, &followButton })
        b->setClickingTogglesState (true);

    styleButton (referenceMenuButton);
    referenceMenuButton.setTooltip (u8 ("Menu de referencias: marcar cues, definir loops, sync y nivel"));
    referenceMenuButton.onClick = [this] { showReferenceMenu(); };

    playButton.setTooltip (u8 ("Reproducir o pausar la referencia"));
    stopButton.setTooltip (u8 ("Detener y volver al inicio del loop"));
    prevCueButton.setTooltip (u8 ("Cue anterior"));
    nextCueButton.setTooltip (u8 ("Cue siguiente"));
    streamAButton.setTooltip (u8 ("Escuchar la mezcla del DAW (stream A)"));
    streamBButton.setTooltip (u8 ("Escuchar la referencia (stream B)"));
    abButton.setTooltip (u8 ("Escuchar A+B a la vez. El mix empieza en 0: sube el fader B para oir la referencia"));
    monoButton.setTooltip (u8 ("Escucha mono (suma L+R)"));
    matchButton.setTooltip (u8 ("Igualar niveles: referencia a mezcla, mezcla a referencia, al mas bajo o a LUFS"));
    loopButton.setTooltip (u8 ("Activar o desactivar el loop del cue seleccionado"));
    resetLoopButton.setTooltip (u8 ("Reset Loop Region: volver a la pista completa"));
    deleteLoopButton.setTooltip (u8 ("Delete Loop Marker: quitar el loop del cue seleccionado"));
    halfLoopButton.setTooltip (u8 ("Reducir el loop a la mitad"));
    doubleLoopButton.setTooltip (u8 ("Duplicar la longitud del loop"));
    loopBackButton.setTooltip (u8 ("Mover el loop una longitud hacia atras"));
    loopForwardButton.setTooltip (u8 ("Mover el loop una longitud hacia delante"));
    zoomOutButton.setTooltip (u8 ("Alejar"));
    zoomInButton.setTooltip (u8 ("Acercar"));
    fitButton.setTooltip (u8 ("Ver toda la pista"));
    followButton.setTooltip (u8 ("Seguir el playhead automaticamente"));
    closeButton.setTooltip (u8 ("Cerrar el panel de referencia"));
    syncSetButton.setTooltip (u8 ("Set: toma el playhead del DAW como punto de sincronizacion"));
    bar1Button.setTooltip (u8 ("Reinicia el offset de sincronizacion: la referencia empieza en la barra 1 (0 s) del DAW"));
    waveViewButton.setTooltip (u8 ("Forma de onda del panel: solo referencia, solo mezcla o ambas superpuestas"));

    for (auto& b : cueButtons)
    {
        b.setColour (juce::TextButton::buttonColourId, refPanel2);
        b.setColour (juce::TextButton::buttonOnColourId, refCueSel.withAlpha (0.85f));
        b.setColour (juce::TextButton::textColourOffId, refText);
        b.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        b.setTooltip (u8 ("Clic: seleccionar o crear el cue en el playhead. "
                          "Clic derecho: menu del cue."));
    }

    for (int i = 0; i < SpectrumProcessor::maxReferenceCues; ++i)
    {
        cueButtons[i].onClick = [this, i] { applyCueSlot (i); };
        cueButtons[i].onRightClick = [this, i] { showCueMenu (i); };
    }

    playButton.onClick = [this]
    {
        processor.setReferencePlaying (playButton.getToggleState());
        processor.setUiSetting ("refPlaying", playButton.getToggleState());
        updateControls();
    };

    stopButton.onClick = [this]
    {
        processor.setReferencePlaying (false);
        processor.setUiSetting ("refPlaying", false);
        const int selected = processor.referenceSelectedCue();
        const double target = selected >= 0 ? processor.referenceCueTime (selected)
                                            : processor.referenceRegionStart();
        processor.setReferencePosition (target);
        wave.repaint();
        updateControls();
    };

    prevCueButton.onClick = [this]
    {
        processor.selectAdjacentReferenceCue (-1);
        processor.setUiSetting ("refPlaying", true);
        wave.refresh();
        wave.zoomToRegion();
        updateControls();
        updateInfo();
    };

    nextCueButton.onClick = [this]
    {
        processor.selectAdjacentReferenceCue (1);
        processor.setUiSetting ("refPlaying", true);
        wave.refresh();
        wave.zoomToRegion();
        updateControls();
        updateInfo();
    };

    streamAButton.onClick = [this] { selectStream (false); };
    streamBButton.onClick = [this] { selectStream (true); };

    abButton.onClick = [this]
    {
        const bool state = abButton.getToggleState();
        processor.setReferenceOverlap (state);
        processor.setUiSetting ("refOverlap", state);
        if (state)
        {
            processor.audition.store (false);
            if (onAuditionChanged != nullptr)
                onAuditionChanged (false);
        }
        updateControls();
        updateInfo();
    };

    monoButton.onClick = [this]
    {
        processor.setMonitorMode (monoButton.getToggleState() ? 1 : 0); // v0.84: mono del panel = modo Mid
        processor.setUiSetting ("refMono", monoButton.getToggleState());
        updateControls();
    };

    matchButton.onClick = [this] { showMatchMenu(); };

    loopButton.onClick = [this]
    {
        const int selected = processor.referenceSelectedCue();
        if (selected >= 0)
            processor.setReferenceCueLoopEnabled (selected, loopButton.getToggleState());
        else
            processor.setReferenceLoop (loopButton.getToggleState());
        processor.setUiSetting ("refLoop", loopButton.getToggleState());
        wave.refresh();
        updateControls();
        updateInfo();
    };

    resetLoopButton.onClick = [this]
    {
        processor.resetReferenceLoop();
        processor.setUiSetting ("refLoop", true);
        wave.refresh();
        wave.zoomToRegion();
        updateControls();
        updateInfo();
    };

    deleteLoopButton.onClick = [this]
    {
        processor.deleteReferenceLoopMarker();
        processor.setUiSetting ("refLoop", false);
        wave.refresh();
        updateControls();
        updateInfo();
    };

    halfLoopButton.onClick = [this]
    {
        processor.halveReferenceLoop();
        wave.refresh();
        wave.zoomToRegion();
        updateControls();
        updateInfo();
    };

    doubleLoopButton.onClick = [this]
    {
        processor.doubleReferenceLoop();
        wave.refresh();
        wave.zoomToRegion();
        updateControls();
        updateInfo();
    };

    loopBackButton.onClick = [this]
    {
        processor.moveReferenceLoop (-1);
        wave.refresh();
        wave.zoomToRegion();
        updateControls();
        updateInfo();
    };

    loopForwardButton.onClick = [this]
    {
        processor.moveReferenceLoop (1);
        wave.refresh();
        wave.zoomToRegion();
        updateControls();
        updateInfo();
    };

    modeBox.onChange = [this]
    {
        const int id = juce::jlimit (1, 4, modeBox.getSelectedId());
        processor.setReferencePlaybackMode (static_cast<SpectrumProcessor::RefPlaybackMode> (id - 1));
        processor.setUiSetting ("refMode", id - 1);
        processor.setUiSetting ("refSync", id == 4);
        updateControls();
        updateInfo();
    };

    zoomOutButton.onClick = [this] { wave.zoomOut(); updateInfo(); };
    zoomInButton.onClick  = [this] { wave.zoomIn();  updateInfo(); };
    fitButton.onClick     = [this] { wave.fitAll();  updateInfo(); };
    followButton.onClick  = [this] { wave.setFollowing (followButton.getToggleState()); updateInfo(); };

    closeButton.onClick = [this]
    {
        if (onCloseRequested != nullptr)
            onCloseRequested();
    };

    faderALabel.setText ("A", juce::dontSendNotification);
    faderBLabel.setText ("B", juce::dontSendNotification);
    trackGainLabel.setText (u8 ("Gain B"), juce::dontSendNotification);
    for (auto* l : { &faderALabel, &faderBLabel, &trackGainLabel })
    {
        l->setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
        l->setColour (juce::Label::textColourId, refDim);
    }

    levelLabel.setFont (juce::Font (juce::FontOptions (10.0f)));
    levelLabel.setColour (juce::Label::textColourId, refDim);

    styleFader (faderASlider, -18.0, 18.0, 0.1, " dB", 58);
    styleFader (faderBSlider, -18.0, 18.0, 0.1, " dB", 58);
    styleFader (trackGainSlider, -18.0, 18.0, 0.1, " dB", 58);
    faderASlider.setValue (processor.mixGainDb(), juce::dontSendNotification);
    faderBSlider.setValue (processor.referenceStreamGainDb(), juce::dontSendNotification);
    trackGainSlider.setValue (processor.referenceGainDb(), juce::dontSendNotification);

    faderASlider.setTooltip (u8 ("Fader del stream A (mezcla del DAW)"));
    faderBSlider.setTooltip (u8 ("Fader del stream B (todas las referencias)"));
    trackGainSlider.setTooltip (u8 ("Track Gain: ajuste de la pista de referencia activa"));

    faderASlider.onValueChange = [this]
    {
        processor.setMixGainDb (float (faderASlider.getValue()));
        processor.setUiSetting ("refMixGain", faderASlider.getValue());
        updateInfo();
    };
    faderBSlider.onValueChange = [this]
    {
        processor.setReferenceStreamGainDb (float (faderBSlider.getValue()));
        processor.setUiSetting ("refStreamGain", faderBSlider.getValue());
        updateInfo();
    };
    trackGainSlider.onValueChange = [this]
    {
        processor.setReferenceGainDb (float (trackGainSlider.getValue()));
        updateInfo();
    };

    mixLabel.setText ("Mix", juce::dontSendNotification);
    mixLabel.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
    mixLabel.setColour (juce::Label::textColourId, refDim);

    styleFader (mixSlider, 0.0, 100.0, 1.0, " %", 50);
    mixSlider.setValue (100.0 * processor.referenceOverlapGain(), juce::dontSendNotification);
    mixSlider.setTooltip (u8 ("Cantidad de referencia sumada en A+B (0 % por defecto)"));
    mixSlider.onValueChange = [this]
    {
        processor.setReferenceOverlapGain (float (mixSlider.getValue() / 100.0));
        processor.setUiSetting ("refOverlapGain", mixSlider.getValue() / 100.0);
        updateInfo();
    };

    bpmLabel.setText ("BPM", juce::dontSendNotification);
    bpmLabel.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
    bpmLabel.setColour (juce::Label::textColourId, refDim);

    styleFader (bpmSlider, 40.0, 300.0, 0.01, " BPM", 58);
    bpmSlider.setValue (processor.referenceBpm(), juce::dontSendNotification);
    bpmSlider.setTooltip (u8 ("Tempo de la referencia. Los cues se cuantizan a este beat; "
                              "si no se indica, se usa el tempo del DAW."));
    bpmSlider.onValueChange = [this]
    {
        processor.setReferenceBpm (bpmSlider.getValue());
        processor.setUiSetting ("refBpm", bpmSlider.getValue());
        updateInfo();
        wave.repaint();
    };

    syncLabel.setText ("Sync", juce::dontSendNotification);    syncLabel.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
    syncLabel.setColour (juce::Label::textColourId, refDim);
    syncFineLabel.setText (u8 ("Finura"), juce::dontSendNotification);
    syncFineLabel.setFont (juce::Font (juce::FontOptions (10.0f)));
    syncFineLabel.setColour (juce::Label::textColourId, refDim);

    styleFader (syncOffsetSlider, -600.0, 600.0, 0.001, " s", 66);
    syncOffsetSlider.setValue (processor.referenceSyncOffset(), juce::dontSendNotification);
    syncOffsetSlider.setTooltip (u8 ("Offset de sincronizacion (HH:MM:SS:ms) respecto al transporte"));
    syncOffsetSlider.onValueChange = [this]
    {
        processor.setReferenceSyncOffset (syncOffsetSlider.getValue());
        processor.setUiSetting ("refSyncOffset", syncOffsetSlider.getValue());
        updateInfo();
    };

    styleFader (syncFineSlider, -4800.0, 4800.0, 1.0, " smp", 64);
    syncFineSlider.setValue (processor.referenceSampleOffset(), juce::dontSendNotification);
    syncFineSlider.setTooltip (u8 ("Ajuste fino por muestras (A+B / PDC)"));
    syncFineSlider.onValueChange = [this]
    {
        processor.setReferenceSampleOffset (int (std::lround (syncFineSlider.getValue())));
        processor.setUiSetting ("refFine", syncFineSlider.getValue());
        updateInfo();
    };

    syncSetButton.onClick = [this]
    {
        processor.setReferenceSyncFromHost();
        processor.setReferencePlaybackMode (SpectrumProcessor::RefPlaybackMode::Sync);
        processor.setUiSetting ("refMode", 3);
        processor.setUiSetting ("refSync", true);
        updateControls();
        updateInfo();
    };

    bar1Button.onClick = [this]
    {
        processor.setReferenceSyncOffset (0.0);
        processor.setUiSetting ("refSyncOffset", 0.0);
        syncOffsetSlider.setValue (0.0, juce::dontSendNotification);
        updateInfo();
    };

    waveViewButton.onClick = [this]
    {
        const int next = (processor.referenceWaveViewMode() + 1) % 3;
        processor.setReferenceWaveViewMode (next);
        processor.setUiSetting ("refWaveView", double (next));
        updateControls();
        wave.refresh();
        wave.repaint();
    };

    wave.onSeek = [this] (double seconds)
    {
        processor.setReferencePosition (seconds);
        // v0.39: tocar la onda (o regla/miniatura) reproduce desde ahi.
        const bool wasPlaying = processor.isReferencePlaying();
        processor.setReferencePlaying (true);
        if (! wasPlaying)
            processor.setUiSetting ("refPlaying", true);
        wave.repaint();
        updateControls();
        updateInfo();
    };

    wave.onLoopChanged = [this] (double start, double end) { commitLoop (start, end); };
    wave.onFreeLoopChanged = [this] (double start, double end) { commitFreeLoop (start, end); };

    wave.onAddCue = [this] (double seconds)
    {
        int slot = -1;
        for (int i = 0; i < SpectrumProcessor::maxReferenceCues && slot < 0; ++i)
            if (! processor.referenceCueActive (i))
                slot = i;
        if (slot < 0)
            slot = juce::jmax (0, processor.referenceSelectedCue());

        processor.setReferenceCue (slot, seconds, "Cue " + juce::String (slot + 1));
        wave.refresh();
        updateControls();
        updateInfo();
    };

    wave.onRemoveCue = [this] (int index)
    {
        processor.removeReferenceCue (index);
        wave.refresh();
        updateControls();
        updateInfo();
    };

    wave.onSelectCue = [this] (int index)
    {
        processor.selectReferenceCue (index, true);
        processor.setUiSetting ("refPlaying", true);
        wave.refresh();
        wave.zoomToRegion();
        updateControls();
        updateInfo();
    };

    wave.onCueMoved = [this] (int index, double seconds)
    {
        processor.moveReferenceCue (index, seconds);
        wave.refresh();
        updateControls();
        updateInfo();
    };

    wave.onRenameCue = [this] (int index, const juce::String& name)
    {
        processor.renameReferenceCue (index, name);
        wave.refresh();
        updateControls();
        updateInfo();
    };

    wave.onCueLoop = [this] (int index)
    {
        if (processor.referencePlaybackMode() == SpectrumProcessor::RefPlaybackMode::Sync)
            return;

        processor.selectReferenceCue (index, true);
        const double end = juce::jmax (processor.referenceRegionEnd(),
                                       processor.referenceCueTime (index) + 0.1);
        processor.setReferenceCueLoopEnd (index, end);
        processor.setReferenceCueLoopEnabled (index, true);
        processor.setReferenceLoop (true);
        processor.setUiSetting ("refPlaying", true);
        wave.refresh();
        updateControls();
        updateInfo();
    };

    wave.onDeleteLoop = [this]
    {
        processor.deleteReferenceLoopMarker();
        processor.setUiSetting ("refLoop", false);
        wave.refresh();
        updateControls();
        updateInfo();
    };

    wave.onResetLoop = [this]
    {
        processor.resetReferenceLoop();
        processor.setUiSetting ("refLoop", true);
        wave.refresh();
        updateControls();
        updateInfo();
    };

    wave.onViewChanged = [this]
    {
        followButton.setToggleState (wave.isFollowing(), juce::dontSendNotification);

        const int slot = processor.activeReferenceIndex();
        const double start = wave.visibleStart();
        const double end = wave.visibleEnd();
        const bool viewChanged = slot >= 0
                                 && (! hasReportedView || slot != lastReportedViewSlot
                                     || start != lastReportedViewStart || end != lastReportedViewEnd);

        if (viewChanged)
        {
            processor.setUiSetting (juce::Identifier (juce::String ("refViewStart") + juce::String (slot)), start);
            processor.setUiSetting (juce::Identifier (juce::String ("refViewEnd") + juce::String (slot)), end);
            lastReportedViewStart = start;
            lastReportedViewEnd = end;
            lastReportedViewSlot = slot;
            hasReportedView = true;
        }

        if (viewChanged || slot < 0)
            updateInfo();
    };

    // Restore stream / monitor settings saved in the session.
    processor.setMixGainDb (float (double (processor.getUiSetting ("refMixGain", processor.mixGainDb()))));
    processor.setReferenceStreamGainDb (float (double (processor.getUiSetting ("refStreamGain",
                                                                               processor.referenceStreamGainDb()))));
    if (bool (processor.getUiSetting ("refMono", false))) processor.setMonitorMode (1); // v0.84
    processor.setReferenceSampleOffset (int (processor.getUiSetting ("refFine",
                                                                     processor.referenceSampleOffset())));

    faderASlider.setValue (processor.mixGainDb(), juce::dontSendNotification);
    faderBSlider.setValue (processor.referenceStreamGainDb(), juce::dontSendNotification);
    syncFineSlider.setValue (processor.referenceSampleOffset(), juce::dontSendNotification);
    monoButton.setToggleState (processor.getMonitorMode() == 1, juce::dontSendNotification);

    refreshFromProcessor();
    lastSlot = processor.activeReferenceIndex();
    restoreViewForSlot (lastSlot);
    startTimerHz (30);
}

void ReferencePanel::selectStream (bool reference)
{
    processor.audition.store (reference);
    if (onAuditionChanged != nullptr)
        onAuditionChanged (reference);

    // A and B are exclusive: picking one leaves the A+B blend.
    processor.setReferenceOverlap (false);
    processor.setUiSetting ("refOverlap", false);

    updateControls();
    updateInfo();
}

void ReferencePanel::applyCueSlot (int slot)
{
    if (processor.referenceCueActive (slot))
    {
        processor.selectReferenceCue (slot, true);
        processor.setUiSetting ("refPlaying", true);
        wave.refresh();
        wave.zoomToRegion();
    }
    else
    {
        processor.setReferenceCue (slot, processor.quantizeReferenceTime (processor.referencePosition()),
                                   "Cue " + juce::String (slot + 1));
        wave.refresh();
    }

    updateControls();
    updateInfo();
}

void ReferencePanel::showCueMenu (int slot)
{
    if (slot < 0 || slot >= SpectrumProcessor::maxReferenceCues)
        return;

    const bool active = processor.referenceCueActive (slot);
    const bool hasLoop = active && processor.referenceCueLoopEnabled (slot);

    juce::PopupMenu menu;
    menu.addSectionHeader ("Cue " + juce::String (slot + 1));
    menu.addItem (1, active ? u8 ("Saltar al cue") : u8 ("Crear cue en el playhead"));
    menu.addItem (2, u8 ("Renombrar cue"), active);
    menu.addSeparator();
    menu.addItem (3, u8 ("Loop desde este cue"), hasLoop, active);
    menu.addItem (4, u8 ("Quitar loop del cue"), false, hasLoop);
    menu.addSeparator();
    menu.addItem (5, u8 ("Eliminar cue"), active);

    auto safe = juce::Component::SafePointer<ReferencePanel> (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&cueButtons[slot]),
                        [safe, slot] (int result)
                        {
                            if (safe == nullptr || result == 0)
                                return;

                            auto& proc = safe->processor;
                            if (result == 1)
                            {
                                if (proc.referenceCueActive (slot))
                                {
                                    proc.selectReferenceCue (slot, true);
                                    proc.setUiSetting ("refPlaying", true);
                                    safe->wave.refresh();
                                    safe->wave.zoomToRegion();
                                }
                                else
                                {
                                    proc.setReferenceCue (slot, proc.quantizeReferenceTime (proc.referencePosition()),
                                                          "Cue " + juce::String (slot + 1));
                                    safe->wave.refresh();
                                }
                            }
                            else if (result == 2)
                            {
                                auto* window = new juce::AlertWindow (u8 ("Renombrar cue"),
                                                                      u8 ("Nombre del cue:"),
                                                                      juce::MessageBoxIconType::NoIcon,
                                                                      safe);
                                window->addTextEditor ("name", proc.referenceCueName (slot));
                                window->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
                                window->addButton (u8 ("Cancelar"), 0,
                                                   juce::KeyPress (juce::KeyPress::escapeKey));
                                auto safe2 = juce::Component::SafePointer<ReferencePanel> (
                                    safe.getComponent());
                                window->enterModalState (true,
                                    juce::ModalCallbackFunction::create (
                                        [safe2, window, slot] (int r)
                                        {
                                            if (r == 1 && safe2 != nullptr)
                                            {
                                                safe2->processor.renameReferenceCue (
                                                    slot, window->getTextEditorContents ("name"));
                                                safe2->wave.refresh();
                                            }
                                        }),
                                    true);
                                return;
                            }
                            else if (result == 3)
                            {
                                if (safe->wave.onCueLoop != nullptr)
                                    safe->wave.onCueLoop (slot);
                            }
                            else if (result == 4)
                            {
                                proc.setReferenceCueLoopEnabled (slot, false);
                                safe->wave.refresh();
                            }
                            else if (result == 5)
                            {
                                proc.removeReferenceCue (slot);
                                safe->wave.refresh();
                            }

                            safe->updateControls();
                            safe->updateInfo();
                        });
}

void ReferencePanel::showMatchMenu()
{
    const int modeId = int (processor.loudnessMatchMode());
    juce::PopupMenu menu;
    menu.addSectionHeader (u8 ("Loudness Match"));
    menu.addItem (1, u8 ("Match referencia B -> A (mezcla)"), true, modeId == 0);
    menu.addItem (2, u8 ("Match mezcla A -> B (referencia)"), true, modeId == 1);
    menu.addItem (3, u8 ("Match ambos al mas bajo"), true, modeId == 2);
    menu.addItem (4, u8 ("Match referencia a -14 LUFS"), true, modeId == 3);
    menu.addSeparator();
    menu.addItem (5, u8 ("Match todas las pistas -> A"), true, modeId == 0);
    menu.addItem (6, u8 ("Match todas las pistas -> B"), true, modeId == 1);
    menu.addItem (7, u8 ("Match todas las pistas -> mas bajo"), true, modeId == 2);
    menu.addSeparator();
    menu.addItem (8, u8 ("Medir con RMS (en vez de LUFS)"), true,
                  static_cast<bool> (processor.getUiSetting ("matchRms", false)));

    auto safe = juce::Component::SafePointer<ReferencePanel> (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&matchButton),
                        [safe] (int result)
                        {
                            if (safe == nullptr || result == 0)
                                return;

                            if (result == 8)
                            {
                                const bool on = ! static_cast<bool> (safe->processor.getUiSetting ("matchRms", false));
                                safe->processor.setUiSetting ("matchRms", on);
                                return;
                            }

                            using Mode = SpectrumProcessor::LoudnessMatchMode;
                            Mode mode = Mode::ToA;
                            // v0.84 (fix Match): 6/7 también; antes "todas
                            // -> B / -> más bajo" caían en ToA.
                            if (result == 2 || result == 6) mode = Mode::ToB;
                            else if (result == 3 || result == 7) mode = Mode::ToLowest;
                            else if (result == 4) mode = Mode::ToLufs;

                            safe->processor.setLoudnessMatchMode (mode);
                            safe->processor.setUiSetting ("refMatchMode", int (mode));

                            const bool allRefs = result > 4;
                            const bool ok = allRefs ? safe->processor.matchAllReferences (mode)
                                                    : safe->processor.matchReferenceLevel (mode);

                            safe->processor.setUiSetting ("refMixGain",
                                                          safe->processor.mixGainDb());
                            safe->processor.setUiSetting ("refStreamGain",
                                                          safe->processor.referenceStreamGainDb());
                            // Paridad con la tira CANAL: este Match también
                            // enciende el parlante que corresponda.
                            safe->processor.setUiSetting ("canalMatchSingle", ok && ! allRefs);
                            safe->processor.setUiSetting ("canalMatchAll", ok && allRefs);
                            safe->processor.setUiSetting ("canalMatchGainA", double (safe->processor.mixGainDb()));
                            safe->processor.setUiSetting ("canalMatchGainB", double (safe->processor.referenceStreamGainDb()));
                            safe->processor.setUiSetting ("canalMatchTracks", ok ? safe->processor.referenceGainsSnapshot (allRefs) : juce::String());
                            safe->updateControls();
                            safe->updateInfo();
                        });
}

void ReferencePanel::showReferenceMenu()
{
    const bool hasReference = processor.hasLoadedReference();
    const int selected = processor.referenceSelectedCue();
    const bool hasSelected = selected >= 0 && processor.referenceCueActive (selected);
    const bool selectedLoop = hasSelected && processor.referenceCueLoopSet (selected);
    const bool syncMode = processor.referencePlaybackMode() == SpectrumProcessor::RefPlaybackMode::Sync;
    const int cueCount = processor.referenceCueCount();

    juce::PopupMenu cueMenu;
    cueMenu.addSectionHeader (u8 ("Marcar en el playhead"));
    for (int i = 0; i < SpectrumProcessor::maxReferenceCues; ++i)
    {
        juce::String text;
        if (processor.referenceCueActive (i))
            text << u8 ("Mover Cue ") << (i + 1) << u8 (" al playhead");
        else
            text << u8 ("Marcar Cue ") << (i + 1) << u8 (" en el playhead");

        cueMenu.addItem (100 + i, text, hasReference);
    }
    cueMenu.addSeparator();
    cueMenu.addItem (110, u8 ("Cue en el primer hueco libre"), hasReference);
    cueMenu.addItem (111, u8 ("Ir al cue anterior"), hasReference && cueCount > 0);
    cueMenu.addItem (112, u8 ("Ir al cue siguiente"), hasReference && cueCount > 0);
    cueMenu.addSeparator();
    cueMenu.addItem (113, u8 ("Eliminar cue seleccionado"), hasSelected);
    cueMenu.addItem (114, u8 ("Eliminar todos los cues"), cueCount > 0);

    juce::PopupMenu loopMenu;
    loopMenu.addSectionHeader (u8 ("Loop (no crea cues)"));
    loopMenu.addItem (200, u8 ("Loop desde el cue seleccionado"), hasSelected && ! syncMode);
    loopMenu.addItem (201, u8 ("Marcar inicio de loop en el playhead"),
                      hasReference && ! syncMode);
    juce::String endText = u8 ("Marcar fin de loop en el playhead");
    if (pendingLoopStart >= 0.0)
        endText << "  (" << timeText (pendingLoopStart) << ")";
    loopMenu.addItem (202, endText, hasReference && ! syncMode && pendingLoopStart >= 0.0);
    loopMenu.addItem (203, u8 ("Quitar loop del cue seleccionado"), selectedLoop);
    loopMenu.addItem (204, u8 ("Activar / desactivar loop"), hasReference && ! syncMode);
    loopMenu.addSeparator();
    loopMenu.addItem (205, u8 ("Reset loop (pista completa)"), hasReference && ! syncMode);
    loopMenu.addItem (206, u8 ("Reducir loop a la mitad (/2)"), hasReference && ! syncMode);
    loopMenu.addItem (207, u8 ("Duplicar loop (x2)"), hasReference && ! syncMode);
    loopMenu.addItem (208, u8 ("Mover loop atras"), hasReference && ! syncMode);
    loopMenu.addItem (209, u8 ("Mover loop adelante"), hasReference && ! syncMode);
    loopMenu.addSeparator();
    loopMenu.addItem (210, u8 ("Loop: seccion mas fuerte (auto)"), hasReference && ! syncMode);

    juce::PopupMenu syncMenu;
    syncMenu.addItem (300, u8 ("Set: tomar el playhead del DAW"), hasReference);
    syncMenu.addSeparator();
    const int playbackMode = int (processor.referencePlaybackMode());
    syncMenu.addItem (301, "Manual", true, playbackMode == 0);
    syncMenu.addItem (302, "Latch", true, playbackMode == 1);
    syncMenu.addItem (303, "Cue", true, playbackMode == 2);
    syncMenu.addItem (304, "Sync", true, playbackMode == 3);
    syncMenu.addSeparator();
    syncMenu.addItem (305, u8 ("Offset de sync a 0"), hasReference);
    syncMenu.addItem (306, u8 ("Finura de muestras a 0"), hasReference);
    syncMenu.addSeparator();
    syncMenu.addSectionHeader (u8 ("Compensacion de latencia"));
    syncMenu.addItem (307, u8 ("Compensar latencia (auto)"), hasReference);
    syncMenu.addItem (308, u8 ("Latencia a 0"), hasReference);

    juce::PopupMenu levelMenu;
    const int matchMode = int (processor.loudnessMatchMode());
    levelMenu.addSectionHeader (u8 ("Loudness Match"));
    levelMenu.addItem (400, u8 ("Match referencia B -> A (mezcla)"), true, matchMode == 0);
    levelMenu.addItem (401, u8 ("Match mezcla A -> B (referencia)"), true, matchMode == 1);
    levelMenu.addItem (402, u8 ("Match ambos al mas bajo"), true, matchMode == 2);
    levelMenu.addItem (403, u8 ("Match referencia a -14 LUFS"), true, matchMode == 3);
    levelMenu.addSeparator();
    levelMenu.addItem (404, u8 ("Match todas las pistas -> A"), true, matchMode == 0);
    levelMenu.addItem (405, u8 ("Match todas las pistas -> B"), true, matchMode == 1);
    levelMenu.addItem (406, u8 ("Match todas las pistas -> mas bajo"), true, matchMode == 2);
    levelMenu.addSeparator();
    levelMenu.addItem (410, u8 ("Fader A a 0 dB"), hasReference);
    levelMenu.addItem (411, u8 ("Fader B a 0 dB"), hasReference);
    levelMenu.addItem (412, u8 ("Track Gain a 0 dB"), hasReference);
    levelMenu.addItem (413, u8 ("Mix A+B al 50 %"), hasReference);

    const bool bandView = bool (processor.getUiSetting ("bandViewEnabled", false));

    // Reference set presets: scan the app-data folder each time the menu opens.
    juce::PopupMenu setsMenu;
    setsMenu.addItem (961, u8 ("Guardar set actual..."));
    setsMenu.addItem (962, u8 ("Abrir carpeta de sets"));
    setsMenu.addSeparator();
    std::vector<juce::File> setFiles;
    {
        const auto folder = referenceSetsFolder();
        if (folder.isDirectory())
        {
            const auto found = folder.findChildFiles (juce::File::findFiles, false, "*.xml");
            setFiles.reserve (size_t (found.size()));
            for (const auto& f : found)
                setFiles.push_back (f);
        }
        std::sort (setFiles.begin(), setFiles.end(),
                   [] (const juce::File& a, const juce::File& b)
                   { return a.getFileName().compareIgnoreCase (b.getFileName()) < 0; });
    }
    if (setFiles.empty())
        setsMenu.addItem (999, u8 ("Sin sets guardados"), false);
    else
        for (int i = 0; i < int (setFiles.size()); ++i)
            setsMenu.addItem (1000 + i, setFiles[size_t (i)].getFileNameWithoutExtension());

    juce::PopupMenu menu;
    menu.addSectionHeader (u8 ("Referencias"));
    menu.addItem (950, u8 ("Vista por bandas (mezcla / ref / delta)"), true, bandView);
    menu.addItem (970, u8 ("Ver fingerprint de la referencia"), hasReference);
    menu.addSubMenu (u8 ("Sets de referencias"), setsMenu);
    menu.addSeparator();
    menu.addSubMenu (u8 ("Cues: marcar, ir, borrar"), cueMenu);
    menu.addSubMenu (u8 ("Loop: crear, editar, quitar"), loopMenu);
    menu.addSubMenu (u8 ("Sync y modo de reproduccion"), syncMenu);
    menu.addSubMenu (u8 ("Nivel y Match"), levelMenu);
    menu.addSeparator();
    menu.addItem (900, processor.isReferencePlaying() ? u8 ("Pausar referencia")
                                                      : u8 ("Reproducir referencia"),
                  hasReference);
    menu.addItem (901, u8 ("Detener y volver al inicio del loop"), hasReference);

    auto safe = juce::Component::SafePointer<ReferencePanel> (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&referenceMenuButton),
                        [safe, setFiles] (int result)
                        {
                            if (safe == nullptr || result == 0)
                                return;

                            auto& proc = safe->processor;

                            if (result == 950)
                            {
                                const bool now = ! bool (proc.getUiSetting ("bandViewEnabled", false));
                                proc.setUiSetting ("bandViewEnabled", now);
                                return;
                            }
                            if (result == 970)
                            {
                                juce::AlertWindow::showMessageBoxAsync (
                                    juce::AlertWindow::InfoIcon,
                                    u8 ("Fingerprint de referencia"),
                                    proc.referenceFingerprintText());
                                return;
                            }
                            if (result == 961)
                            {
                                safe->saveReferenceSet();
                                return;
                            }
                            if (result == 962)
                            {
                                auto folder = safe->referenceSetsFolder();
                                folder.createDirectory();
                                folder.revealToUser();
                                return;
                            }
                            if (result >= 1000 && result < 1000 + int (setFiles.size()))
                            {
                                safe->loadReferenceSet (setFiles[size_t (result - 1000)]);
                                return;
                            }

                            if (result >= 100 && result < 100 + SpectrumProcessor::maxReferenceCues)
                            {
                                const int slot = result - 100;
                                proc.setReferenceCue (slot, proc.referencePosition(),
                                                      "Cue " + juce::String (slot + 1));
                            }
                            else if (result == 110)
                            {
                                int slot = -1;
                                for (int i = 0; i < SpectrumProcessor::maxReferenceCues && slot < 0; ++i)
                                    if (! proc.referenceCueActive (i))
                                        slot = i;
                                if (slot < 0)
                                    slot = juce::jmax (0, proc.referenceSelectedCue());

                                proc.setReferenceCue (slot, proc.referencePosition(),
                                                      "Cue " + juce::String (slot + 1));
                            }
                            else if (result == 111 || result == 112)
                            {
                                proc.selectAdjacentReferenceCue (result == 111 ? -1 : 1);
                                proc.setUiSetting ("refPlaying", true);
                                safe->wave.zoomToRegion();
                            }
                            else if (result == 113)
                            {
                                const int slot = proc.referenceSelectedCue();
                                if (slot >= 0)
                                    proc.removeReferenceCue (slot);
                            }
                            else if (result == 114)
                            {
                                proc.clearReferenceCues();
                            }
                            else if (result == 200)
                            {
                                const int slot = proc.referenceSelectedCue();
                                if (slot >= 0)
                                {
                                    proc.selectReferenceCue (slot, true);
                                    const double end = juce::jmax (proc.referenceRegionEnd(),
                                                                   proc.referenceCueTime (slot) + 0.1);
                                    proc.setReferenceCueLoopEnd (slot, end);
                                    proc.setReferenceCueLoopEnabled (slot, true);
                                    proc.setReferenceLoop (true);
                                    proc.setUiSetting ("refLoop", true);
                                    proc.setUiSetting ("refPlaying", true);
                                    safe->wave.zoomToRegion();
                                }
                            }
                            else if (result == 201)
                            {
                                safe->pendingLoopStart = proc.referencePosition();
                            }
                            else if (result == 202)
                            {
                                if (safe->pendingLoopStart >= 0.0)
                                {
                                    // Free loop region, independent from any cue.
                                    proc.clearReferenceCueSelection();
                                    proc.setReferenceRegion (safe->pendingLoopStart,
                                                             proc.referencePosition());
                                    proc.setReferenceLoop (true);
                                    proc.setUiSetting ("refLoop", true);
                                    safe->pendingLoopStart = -1.0;
                                    safe->wave.zoomToRegion();
                                }
                            }
                            else if (result == 203)
                            {
                                const int slot = proc.referenceSelectedCue();
                                if (slot >= 0)
                                {
                                    proc.setReferenceCueLoopEnabled (slot, false);
                                    proc.setReferenceLoop (false);
                                    proc.setUiSetting ("refLoop", false);
                                }
                            }
                            else if (result == 204)
                            {
                                const int slot = proc.referenceSelectedCue();
                                const bool current = slot >= 0 ? proc.referenceCueLoopEnabled (slot)
                                                               : proc.isReferenceLoop();
                                if (slot >= 0)
                                    proc.setReferenceCueLoopEnabled (slot, ! current);
                                proc.setReferenceLoop (! current);
                                proc.setUiSetting ("refLoop", ! current);
                            }
                            else if (result == 205)
                            {
                                proc.resetReferenceLoop();
                                proc.setUiSetting ("refLoop", true);
                                safe->wave.zoomToRegion();
                            }
                            else if (result == 206)
                            {
                                proc.halveReferenceLoop();
                                safe->wave.zoomToRegion();
                            }
                            else if (result == 207)
                            {
                                proc.doubleReferenceLoop();
                                safe->wave.zoomToRegion();
                            }
                            else if (result == 208)
                            {
                                proc.moveReferenceLoop (-1);
                                safe->wave.zoomToRegion();
                            }
                            else if (result == 209)
                            {
                                proc.moveReferenceLoop (1);
                                safe->wave.zoomToRegion();
                            }
                            else if (result == 210)
                            {
                                // v0.21: auto-loop de la seccion mas fuerte
                                // (RMS envelope + ventana deslizante dentro
                                // del processor; no bloquea el hilo de audio).
                                const double span = proc.referenceRegionEnd()
                                                  - proc.referenceRegionStart();
                                if (proc.autoLoopLoudestSection (span >= 0.5 ? span : 0.0))
                                {
                                    proc.setReferenceLoop (true);
                                    proc.setUiSetting ("refLoop", true);
                                    safe->wave.zoomToRegion();
                                }
                            }
                            else if (result == 300)
                            {
                                proc.setReferenceSyncFromHost();
                                proc.setReferencePlaybackMode (SpectrumProcessor::RefPlaybackMode::Sync);
                                proc.setUiSetting ("refMode", 3);
                                proc.setUiSetting ("refSync", true);
                            }
                            else if (result >= 301 && result <= 304)
                            {
                                const int mode = result - 301;
                                proc.setReferencePlaybackMode (
                                    static_cast<SpectrumProcessor::RefPlaybackMode> (mode));
                                proc.setUiSetting ("refMode", mode);
                                proc.setUiSetting ("refSync", mode == 3);
                            }
                            else if (result == 305)
                            {
                                proc.setReferenceSyncOffset (0.0);
                                proc.setUiSetting ("refSyncOffset", 0.0);
                            }
                            else if (result == 306)
                            {
                                proc.setReferenceSampleOffset (0);
                                proc.setUiSetting ("refFine", 0.0);
                            }
                            else if (result == 307)
                            {
                                const int lag = proc.estimateReferenceLatency();
                                proc.setReferenceSampleOffset (lag);
                                proc.setUiSetting ("refFine", double (lag));
                                const float score = proc.lastLatencyScore();
                                const juce::String message = score < 0.35f
                                    ? u8 ("No hay correlacion suficiente (mezcla y referencia distintas). Se mantiene el offset actual: ")
                                        + juce::String (lag) + u8 (" muestras")
                                    : u8 ("Latencia compensada: ") + juce::String (lag)
                                        + u8 (" muestras (correlacion ") + juce::String (score, 2) + ")";
                                juce::AlertWindow::showMessageBoxAsync (
                                    juce::AlertWindow::InfoIcon, u8 ("Compensacion de latencia"), message);
                            }
                            else if (result == 308)
                            {
                                proc.setReferenceSampleOffset (0);
                                proc.setUiSetting ("refFine", 0.0);
                            }
                            else if (result >= 400 && result <= 403)
                            {
                                using Mode = SpectrumProcessor::LoudnessMatchMode;
                                const Mode mode = static_cast<Mode> (result - 400);
                                proc.setLoudnessMatchMode (mode);
                                proc.setUiSetting ("refMatchMode", int (mode));
                                const bool okSingle = proc.matchReferenceLevel (mode);
                                proc.setUiSetting ("refMixGain", proc.mixGainDb());
                                proc.setUiSetting ("refStreamGain", proc.referenceStreamGainDb());
                                proc.setUiSetting ("canalMatchSingle", okSingle);
                                proc.setUiSetting ("canalMatchAll", false);
                                proc.setUiSetting ("canalMatchGainA", double (proc.mixGainDb()));
                                proc.setUiSetting ("canalMatchGainB", double (proc.referenceStreamGainDb()));
                                proc.setUiSetting ("canalMatchTracks", okSingle ? proc.referenceGainsSnapshot (false) : juce::String());
                            }
                            else if (result >= 404 && result <= 406)
                            {
                                using Mode = SpectrumProcessor::LoudnessMatchMode;
                                const Mode mode = static_cast<Mode> (result - 404);
                                proc.setLoudnessMatchMode (mode);
                                proc.setUiSetting ("refMatchMode", int (mode));
                                const bool okAll = proc.matchAllReferences (mode);
                                proc.setUiSetting ("refMixGain", proc.mixGainDb());
                                proc.setUiSetting ("refStreamGain", proc.referenceStreamGainDb());
                                proc.setUiSetting ("canalMatchSingle", false);
                                proc.setUiSetting ("canalMatchAll", okAll);
                                proc.setUiSetting ("canalMatchGainA", double (proc.mixGainDb()));
                                proc.setUiSetting ("canalMatchGainB", double (proc.referenceStreamGainDb()));
                                proc.setUiSetting ("canalMatchTracks", okAll ? proc.referenceGainsSnapshot (true) : juce::String());
                            }
                            else if (result == 410)
                            {
                                proc.setMixGainDb (0.0f);
                                proc.setUiSetting ("refMixGain", 0.0);
                            }
                            else if (result == 411)
                            {
                                proc.setReferenceStreamGainDb (0.0f);
                                proc.setUiSetting ("refStreamGain", 0.0);
                            }
                            else if (result == 412)
                            {
                                proc.setReferenceGainDb (0.0f);
                            }
                            else if (result == 413)
                            {
                                proc.setReferenceOverlapGain (0.5f);
                                proc.setUiSetting ("refOverlapGain", 0.5);
                            }
                            else if (result == 900)
                            {
                                const bool play = ! proc.isReferencePlaying();
                                proc.setReferencePlaying (play);
                                proc.setUiSetting ("refPlaying", play);
                            }
                            else if (result == 901)
                            {
                                proc.setReferencePlaying (false);
                                proc.setUiSetting ("refPlaying", false);
                                const int slot = proc.referenceSelectedCue();
                                const double target = slot >= 0 ? proc.referenceCueTime (slot)
                                                                : proc.referenceRegionStart();
                                proc.setReferencePosition (target);
                            }

                            safe->wave.refresh();
                            safe->updateControls();
                            safe->updateInfo();
                            safe->wave.repaint();
                        });
}

juce::File ReferencePanel::referenceSetsFolder() const
{
    return getUltimateReferenceDataDir().getChildFile ("ReferenceSets");
}

void ReferencePanel::saveReferenceSet()
{
    auto folder = referenceSetsFolder();
    folder.createDirectory();

    const auto stamp = juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M");
    const auto defaultFile = folder.getChildFile ("Set " + stamp + ".xml");

    setChooser = std::make_unique<juce::FileChooser> (
        u8 ("Guardar set de referencias"), defaultFile, "*.xml");

    juce::Component::SafePointer<ReferencePanel> safe (this);
    setChooser->launchAsync (juce::FileBrowserComponent::saveMode
                                 | juce::FileBrowserComponent::canSelectFiles
                                 | juce::FileBrowserComponent::warnAboutOverwriting,
                             [safe] (const juce::FileChooser& chooser)
    {
        if (! safe) return;
        auto file = chooser.getResult();
        if (file == juce::File()) return;
        if (! file.hasFileExtension ("xml"))
            file = file.withFileExtension ("xml");

        const auto refs = safe->processor.serializeReferences();
        auto xml = refs.createXml();
        const bool ok = xml != nullptr && xml->writeTo (file);

        juce::AlertWindow::showMessageBoxAsync (
            ok ? juce::AlertWindow::InfoIcon : juce::AlertWindow::WarningIcon,
            u8 ("Sets de referencias"),
            ok ? u8 ("Set guardado: ") + file.getFullPathName()
               : u8 ("No se pudo guardar el set."));
    });
}

void ReferencePanel::loadReferenceSet (const juce::File& file)
{
    auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon,
            u8 ("Sets de referencias"), u8 ("No se pudo leer el archivo XML."));
        return;
    }

    auto tree = juce::ValueTree::fromXml (*xml);
    if (! tree.hasType ("References"))
    {
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon,
            u8 ("Sets de referencias"), u8 ("El archivo no es un set de referencias."));
        return;
    }

    juce::String error;
    processor.restoreReferences (tree, error);

    refreshFromProcessor();
    updateControls();
    updateInfo();
    wave.zoomToRegion();
    wave.repaint();
    repaint();
}

void ReferencePanel::commitLoop (double start, double end)
{
    if (processor.referencePlaybackMode() == SpectrumProcessor::RefPlaybackMode::Sync)
        return;

    if (end < start)
        std::swap (start, end);

    const int selected = processor.referenceSelectedCue();
    if (selected >= 0)
        processor.setReferenceCueLoopEnd (selected, end);
    else
        processor.setReferenceRegion (start, end);

    processor.setReferenceLoop (true);
    processor.setUiSetting ("refLoop", true);
    wave.refresh();
    updateControls();
    updateInfo();
}

void ReferencePanel::commitFreeLoop (double start, double end)
{
    if (processor.referencePlaybackMode() == SpectrumProcessor::RefPlaybackMode::Sync)
        return;

    if (end < start)
        std::swap (start, end);

    // Dragging in the loop lane defines a free region: it does not create or
    // move any cue, so the cue and loop workflows stay independent.
    processor.clearReferenceCueSelection();
    processor.setReferenceRegion (start, end);
    processor.setReferenceLoop (true);
    processor.setUiSetting ("refLoop", true);
    wave.refresh();
    updateControls();
    updateInfo();
}

void ReferencePanel::restoreViewForSlot (int slot)
{
    if (slot < 0)
    {
        wave.fitAll();
        return;
    }

    const double start = double (processor.getUiSetting (
        juce::Identifier (juce::String ("refViewStart") + juce::String (slot)), -1.0));
    const double end = double (processor.getUiSetting (
        juce::Identifier (juce::String ("refViewEnd") + juce::String (slot)), -1.0));

    if (start >= 0.0 && end > start)
        wave.setViewRange (start, end);
    else
        wave.fitAll();
}

void ReferencePanel::refreshFromProcessor()
{
    wave.refresh();
    updateControls();
    updateInfo();
    repaint();
}

void ReferencePanel::paint (juce::Graphics& g)
{
    g.fillAll (refBg);

    auto header = getLocalBounds().removeFromTop (44);
    g.setColour (refPanel);
    g.fillRect (header);

    auto mixer = getLocalBounds().withTrimmedTop (44).removeFromTop (46);
    g.setColour (refPanel.darker (0.16f));
    g.fillRect (mixer);

    auto bottom = getLocalBounds().removeFromBottom (82);
    g.setColour (refPanel.darker (0.10f));
    g.fillRect (bottom);

    auto loopRow = getLocalBounds().removeFromBottom (112).removeFromTop (30);
    g.setColour (refPanel.darker (0.05f));
    g.fillRect (loopRow);

    auto cueRow = getLocalBounds().removeFromBottom (146).removeFromTop (34);
    g.setColour (refPanel.darker (0.02f));
    g.fillRect (cueRow);

    g.setColour (refLine.withAlpha (0.6f));
    g.drawHorizontalLine (43, 0.0f, float (getWidth()));
    g.drawHorizontalLine (89, 0.0f, float (getWidth()));
    g.drawHorizontalLine (getHeight() - 147, 0.0f, float (getWidth()));
    g.drawHorizontalLine (getHeight() - 113, 0.0f, float (getWidth()));
    g.drawHorizontalLine (getHeight() - 83, 0.0f, float (getWidth()));
}

void ReferencePanel::resized()
{
    auto r = getLocalBounds();

    auto header = r.removeFromTop (44);
    closeButton.setBounds (header.removeFromRight (32).reduced (3, 8));
    title.setBounds (header.removeFromLeft (110).reduced (8, 10));
    referenceMenuButton.setBounds (header.removeFromLeft (96).reduced (2, 7));
    header.removeFromLeft (4);

    trackLabel.setBounds (header.removeFromLeft (44).reduced (4, 10));
    nextTrackButton.setBounds (header.removeFromRight (28).reduced (2, 7));
    prevTrackButton.setBounds (header.removeFromRight (28).reduced (2, 7));
    trackBox.setBounds (header.reduced (2, 8));

    auto mixer = r.removeFromTop (46);
    auto take = [&mixer] (int w) { return mixer.removeFromLeft (w).reduced (2, 6); };
    playButton.setBounds (take (52));
    stopButton.setBounds (take (46));
    prevCueButton.setBounds (take (26));
    nextCueButton.setBounds (take (26));
    modeBox.setBounds (take (84));
    mixer.removeFromLeft (6);
    streamAButton.setBounds (take (44));
    streamBButton.setBounds (take (44));
    abButton.setBounds (take (48));
    monoButton.setBounds (take (56));
    matchButton.setBounds (take (78));
    mixLabel.setBounds (take (30));
    mixSlider.setBounds (take (112));

    // v0.84 (auditoria): el grupo media max 214 px pero los botones suman
    // 288: waveViewButton ("Onda: Ref") quedaba recortado a ~30 px siempre.
    // Ancho real 296 con reduccion proporcional solo si el panel es angosto.
    auto zoomGroup = mixer.removeFromRight (juce::jmin (296, juce::jmax (16, mixer.getWidth())));
    const float zs = float (zoomGroup.getWidth()) / 296.0f;
    auto takeZ = [&zoomGroup, zs] (int w) { return zoomGroup.removeFromLeft (juce::jmax (16, int (float (w) * zs))).reduced (2, 6); };
    zoomOutButton.setBounds (takeZ (28));
    zoomInButton.setBounds (takeZ (28));
    fitButton.setBounds (takeZ (64));
    followButton.setBounds (takeZ (64));
    waveViewButton.setBounds (takeZ (104));

    auto bottom = r.removeFromBottom (82);
    auto row1 = bottom.removeFromTop (41);
    auto take1 = [&row1] (int w) { return row1.removeFromLeft (w).reduced (3, 4); };
    faderALabel.setBounds (take1 (18));
    faderASlider.setBounds (take1 (juce::jmin (170, juce::jmax (90, row1.getWidth() / 6))));
    faderBLabel.setBounds (take1 (18));
    faderBSlider.setBounds (take1 (juce::jmin (170, juce::jmax (90, row1.getWidth() / 6))));
    trackGainLabel.setBounds (take1 (46));
    trackGainSlider.setBounds (take1 (juce::jmin (150, juce::jmax (90, row1.getWidth() / 3))));
    levelLabel.setBounds (row1.reduced (6, 4));

    auto row2 = bottom;
    auto take2 = [&row2] (int w) { return row2.removeFromLeft (w).reduced (3, 4); };
    syncLabel.setBounds (take2 (36));
    syncSetButton.setBounds (take2 (46));
    syncOffsetSlider.setBounds (take2 (juce::jmin (190, juce::jmax (120, row2.getWidth() / 3))));
    syncFineLabel.setBounds (take2 (44));
    syncFineSlider.setBounds (take2 (juce::jmin (160, juce::jmax (110, row2.getWidth() / 2))));
    bar1Button.setBounds (take2 (64));

    auto loopRow = r.removeFromBottom (30);
    auto takeL = [&loopRow] (int w) { return loopRow.removeFromLeft (w).reduced (2, 3); };
    loopButton.setBounds (takeL (56));
    resetLoopButton.setBounds (takeL (88));
    deleteLoopButton.setBounds (takeL (76));
    halfLoopButton.setBounds (takeL (38));
    doubleLoopButton.setBounds (takeL (38));
    loopBackButton.setBounds (takeL (34));
    loopForwardButton.setBounds (takeL (34));
    bpmLabel.setBounds (takeL (32));
    bpmSlider.setBounds (takeL (92));
    info.setBounds (loopRow.reduced (8, 3));

    auto cueRow = r.removeFromBottom (34);
    auto cueArea = cueRow.reduced (6, 3);
    const int cueW = juce::jmax (1, cueArea.getWidth() / SpectrumProcessor::maxReferenceCues);
    for (int i = 0; i < SpectrumProcessor::maxReferenceCues; ++i)
        cueButtons[i].setBounds (cueArea.removeFromLeft (cueW).reduced (2, 0));

    wave.setBounds (r.reduced (6, 4));
}

void ReferencePanel::timerCallback()
{
    // Paused while the window is minimised: controls, info readout and
    // waveform gates below only matter while the panel can be seen.
    if (getPeer() != nullptr && getPeer()->isMinimised())
        return;

    // v0.20: misma pausa que el editor - con la ventana oculta el panel
    // no necesita controles, info ni playhead.
    if (! isShowing())
        return;

    PerfScope timerPerf (timerTotalMs, timerTicks, timerMaxMs);

    const int revision = processor.referenceRevision();
    if (revision != lastRevision)
    {
        lastRevision = revision;
        wave.refresh();
    }

    const int mixRev = processor.referenceMixWaveRevision();
    if (mixRev != lastMixRevision)
    {
        lastMixRevision = mixRev;
        wave.repaint();
    }

    const int slot = processor.activeReferenceIndex();
    if (slot != lastSlot)
    {
        lastSlot = slot;
        restoreViewForSlot (slot);
    }

    // Perf: updateControls() arms strings per item on every tick. Gate the
    // timer path on a cheap scalar signature of everything it reads (the
    // direct calls from event handlers always execute). updateInfo() keeps
    // running every tick: it is the live readout tied to the playhead.
    {
        juce::uint64 sig = 1469598103934665603ULL;
        auto mixU = [&sig] (juce::uint64 v) { sig ^= v; sig *= 1099511628211ULL; };
        auto mixI = [&mixU] (long long v) { mixU (static_cast<juce::uint64> (v)); };
        auto mixD = [&mixI] (double d, double scale) { mixI (std::llround (d * scale)); };

        mixU (static_cast<juce::uint64> (revision));
        mixU (static_cast<juce::uint64> (mixRev));
        mixI (slot);
        mixU (processor.hasLoadedReference() ? 1u : 0u);
        mixI (static_cast<long long> (processor.referencePlaybackMode()));
        mixU (processor.audition.load() ? 1u : 0u);
        mixI (processor.referenceWaveViewMode());
        mixI (processor.referenceCueCount());
        mixI (processor.referenceSelectedCue());
        mixU (processor.isReferenceLoop() ? 1u : 0u);
        mixU (processor.isReferencePlaying() ? 1u : 0u);
        mixU (processor.isReferenceOverlap() ? 1u : 0u);
        mixD (processor.referenceOverlapGain(), 10000.0);
        mixI (static_cast<long long> (processor.loudnessMatchMode()));
        mixI (processor.getMonitorMode());
        mixU (wave.isFollowing() ? 1u : 0u);
        mixI (processor.referenceCount());
        mixD (processor.referenceBpm(), 100.0);
        mixD (processor.mixGainDb(), 100.0);
        mixD (processor.referenceStreamGainDb(), 100.0);
        mixD (processor.referenceGainDb(), 100.0);
        mixD (processor.referenceSyncOffset(), 1000.0);
        mixD (static_cast<double> (processor.referenceSampleOffset()), 1.0);
        mixD (processor.mixLevelDb(), 10.0);
        mixD (processor.referenceLevelDb(), 10.0);

        for (int i = 0; i < SpectrumProcessor::maxReferenceCues; ++i)
        {
            mixU (processor.referenceCueActive (i) ? 1u : 0u);
            mixU (processor.referenceCueLoopEnabled (i) ? 1u : 0u);
            mixD (processor.referenceCueTime (i), 1000.0);
        }

        if (! lastControlsSignatureValid || sig != lastControlsSignature)
        {
            lastControlsSignature = sig;
            lastControlsSignatureValid = true;
            { PerfScope ucPerf (updateControlsTotalMs, updateControlsCalls, updateControlsMaxMs); updateControls(); }
        }
    }
    { PerfScope uiPerf (updateInfoTotalMs, updateInfoCalls, updateInfoMaxMs); updateInfo(); }

    // Follow the playhead while it is running and the view is zoomed in.
    if (wave.isFollowing() && processor.isReferencePlaying())
        wave.ensureVisible (processor.referencePosition());

    // Redraw the waveform only when something it draws actually changed:
    // zoom, loop region, duration, view range or content (revision repaints
    // itself above). Playhead-only movement repaints just the thin playhead
    // layer — the waveform itself does not draw the playhead any more. The
    // 500 ms fallback tick guarantees no stale frame can ever stick.
    const double posNow  = processor.referencePosition();
    const double zoomNow = wave.zoomFactor();
    const double rStart  = processor.referenceRegionStart();
    const double rEnd    = processor.referenceRegionEnd();
    const double durNow  = processor.referenceDuration();
    const double viewA   = wave.visibleStart();
    const double viewB   = wave.visibleEnd();
    const juce::uint32 tickNow = juce::Time::getMillisecondCounter() / 500u;
    const bool posChanged = posNow != lastWavePos;
    if (zoomNow != lastWaveZoom || rStart != lastWaveRegionStart || rEnd != lastWaveRegionEnd
        || durNow != lastWaveDuration || tickNow != lastWaveTick
        || viewA != lastWaveViewStart || viewB != lastWaveViewEnd)
    {
        lastWavePos = posNow;
        lastWaveZoom = zoomNow;
        lastWaveRegionStart = rStart;
        lastWaveRegionEnd = rEnd;
        lastWaveDuration = durNow;
        lastWaveTick = tickNow;
        lastWaveViewStart = viewA;
        lastWaveViewEnd = viewB;
        wave.repaint();
    }
    else if (posChanged)
    {
        lastWavePos = posNow;
        wave.repaintPlayhead();
    }

    const juce::uint32 nowMs = juce::Time::getMillisecondCounter();
    if (lastPerfDumpMs == 0 || nowMs - lastPerfDumpMs >= 10000u)
    {
        lastPerfDumpMs = nowMs;
        dumpPerfCounters();
    }
}

void ReferencePanel::dumpPerfCounters()
{
    auto dir = getUltimateReferenceDataDir();
    if (! dir.exists())
        dir.createDirectory();

    const juce::String stamp = juce::Time::getCurrentTime().formatted ("%H:%M:%S");
    juce::String line = stamp
        + " timer[calls=" + juce::String (timerTicks)
        + " totalMs=" + juce::String (timerTotalMs, 1)
        + " maxMs=" + juce::String (timerMaxMs, 2) + "]"
        + " updateControls[calls=" + juce::String (updateControlsCalls)
        + " totalMs=" + juce::String (updateControlsTotalMs, 1)
        + " maxMs=" + juce::String (updateControlsMaxMs, 2) + "]"
        + " updateInfo[calls=" + juce::String (updateInfoCalls)
        + " totalMs=" + juce::String (updateInfoTotalMs, 1)
        + " maxMs=" + juce::String (updateInfoMaxMs, 2) + "]"
        + " paint[calls=" + juce::String (wave.getPaintCount())
        + " totalMs=" + juce::String (wave.getPaintTotalMs(), 1)
        + " maxMs=" + juce::String (wave.getPaintMaxMs(), 2) + "]"
        + " mouseMove[moves=" + juce::String (wave.getMouseMoveCount())
        + " repaints=" + juce::String (wave.getMouseMoveRepaintCount()) + "]\n";

    dir.getChildFile ("perf-counters.log").appendText (line);

    timerTicks = 0; timerTotalMs = 0.0; timerMaxMs = 0.0;
    updateControlsCalls = 0; updateControlsTotalMs = 0.0; updateControlsMaxMs = 0.0;
    updateInfoCalls = 0; updateInfoTotalMs = 0.0; updateInfoMaxMs = 0.0;
    wave.resetPerfStats();
}

void ReferencePanel::updateControls()
{
    const bool hasReference = processor.hasLoadedReference();
    const bool syncMode = processor.referencePlaybackMode() == SpectrumProcessor::RefPlaybackMode::Sync;
    const bool auditioning = processor.audition.load();

    juce::Component* controls[] = { &playButton, &stopButton, &prevCueButton, &nextCueButton,
                                    &modeBox, &streamAButton, &streamBButton, &abButton,
                                    &monoButton, &matchButton, &resetLoopButton, &deleteLoopButton,
                                    &halfLoopButton, &doubleLoopButton, &loopBackButton,
                                    &loopForwardButton, &syncSetButton, &syncOffsetSlider,
                                    &syncFineSlider, &faderASlider, &faderBSlider,
                                    &trackGainSlider, &zoomOutButton, &zoomInButton,
                                    &fitButton, &followButton, &referenceMenuButton,
                                    &bpmSlider, &waveViewButton, &bar1Button };
    for (auto* c : controls)
        c->setEnabled (hasReference);

    {
        const int m = processor.referenceWaveViewMode();
        waveViewButton.setButtonText (m == 0 ? "Onda: Ref"
                                     : (m == 1 ? "Onda: Mezcla" : "Onda: Ambas"));
    }
    bpmLabel.setEnabled (hasReference);
    if (! bpmSlider.isMouseButtonDown())
        bpmSlider.setValue (processor.referenceBpm(), juce::dontSendNotification);

    loopButton.setEnabled (hasReference && ! syncMode);

    playButton.setToggleState (processor.isReferencePlaying(), juce::dontSendNotification);
    playButton.setButtonText (processor.isReferencePlaying() ? "Pause" : "Play");

    prevCueButton.setEnabled (hasReference && processor.referenceCueCount() > 0);
    nextCueButton.setEnabled (hasReference && processor.referenceCueCount() > 0);

    const int selected = processor.referenceSelectedCue();
    const bool cueLoop = selected >= 0 ? processor.referenceCueLoopEnabled (selected)
                                       : processor.isReferenceLoop();
    loopButton.setToggleState (cueLoop && ! syncMode, juce::dontSendNotification);

    // Exclusive A/B stream display plus the optional A+B blend.
    streamAButton.setToggleState (! auditioning && ! processor.isReferenceOverlap(),
                                  juce::dontSendNotification);
    streamBButton.setToggleState (auditioning, juce::dontSendNotification);
    abButton.setToggleState (processor.isReferenceOverlap(), juce::dontSendNotification);
    monoButton.setToggleState (processor.getMonitorMode() == 1, juce::dontSendNotification);

    streamAButton.setColour (juce::TextButton::buttonOnColourId, refWave.withAlpha (0.85f));
    streamBButton.setColour (juce::TextButton::buttonOnColourId, refAccent.withAlpha (0.85f));
    abButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff4f9d6d));

    matchButton.setButtonText (matchModeName (processor.loudnessMatchMode()));
    followButton.setToggleState (wave.isFollowing(), juce::dontSendNotification);

    mixSlider.setEnabled (hasReference && processor.isReferenceOverlap());
    mixLabel.setEnabled (hasReference && processor.isReferenceOverlap());
    mixSlider.setVisible (processor.isReferenceOverlap());
    mixLabel.setVisible (processor.isReferenceOverlap());
    if (! mixSlider.isMouseButtonDown())
        mixSlider.setValue (100.0 * processor.referenceOverlapGain(), juce::dontSendNotification);

    const int modeId = juce::jlimit (1, 4, int (processor.referencePlaybackMode()) + 1);
    if (modeBox.getSelectedId() != modeId)
        modeBox.setSelectedId (modeId, juce::dontSendNotification);

    // Cue bank: fixed slots 1-5, selected slot highlighted.
    for (int i = 0; i < SpectrumProcessor::maxReferenceCues; ++i)
    {
        const bool active = processor.referenceCueActive (i);
        juce::String text = juce::String (i + 1);
        if (active)
        {
            text << "  " << timeText (processor.referenceCueTime (i));
            if (processor.referenceCueLoopEnabled (i))
                text << "  L";
        }
        else
        {
            text << "  --";
        }

        cueButtons[i].setButtonText (text);
        cueButtons[i].setEnabled (hasReference);

        const bool isSelected = active && i == selected;
        cueButtons[i].setColour (juce::TextButton::buttonColourId,
                                 isSelected ? refCueSel : refPanel2);
        cueButtons[i].setColour (juce::TextButton::buttonOnColourId,
                                 isSelected ? refCueSel : juce::Colour (0xff3f6d8c));
        cueButtons[i].setColour (juce::TextButton::textColourOffId,
                                 isSelected ? juce::Colours::black
                                            : (active ? refText : refDim));
    }

    // Track selector mirrors the loaded reference slots.
    const int trackCount = processor.referenceCount();
    if (trackBox.getNumItems() != trackCount)
    {
        trackBox.clear (juce::dontSendNotification);
        for (int i = 0; i < trackCount; ++i)
        {
            const auto name = processor.referenceName (i);
            trackBox.addItem ("B" + juce::String (i + 1) + "  "
                                  + (name.isNotEmpty() ? name : juce::String (u8 ("vacio"))),
                              i + 1);
        }
    }
    else
    {
        for (int i = 0; i < trackCount; ++i)
        {
            const auto name = processor.referenceName (i);
            const auto label = "B" + juce::String (i + 1) + "  "
                                   + (name.isNotEmpty() ? name : juce::String (u8 ("vacio")));
            if (trackBox.getItemText (i) != label)
                trackBox.changeItemText (i + 1, label);
        }
    }

    const int activeSlot = processor.activeReferenceIndex();
    if (activeSlot >= 0 && trackBox.getSelectedId() != activeSlot + 1)
        trackBox.setSelectedId (activeSlot + 1, juce::dontSendNotification);

    trackBox.setEnabled (trackCount > 0);
    prevTrackButton.setEnabled (trackCount > 1);
    nextTrackButton.setEnabled (trackCount > 1);

    if (! faderASlider.isMouseButtonDown())
        faderASlider.setValue (processor.mixGainDb(), juce::dontSendNotification);
    if (! faderBSlider.isMouseButtonDown())
        faderBSlider.setValue (processor.referenceStreamGainDb(), juce::dontSendNotification);
    if (! trackGainSlider.isMouseButtonDown())
        trackGainSlider.setValue (processor.referenceGainDb(), juce::dontSendNotification);
    if (! syncOffsetSlider.isMouseButtonDown())
        syncOffsetSlider.setValue (processor.referenceSyncOffset(), juce::dontSendNotification);
    if (! syncFineSlider.isMouseButtonDown())
        syncFineSlider.setValue (processor.referenceSampleOffset(), juce::dontSendNotification);

    levelLabel.setText ("Mix " + juce::String (processor.mixLevelDb(), 1)
                            + " dB   Ref " + juce::String (processor.referenceLevelDb(), 1) + " dB",
                        juce::dontSendNotification);
}

void ReferencePanel::updateInfo()
{
    const auto name = processor.activeReferenceName();
    const double duration = processor.referenceDuration();
    const double position = processor.referencePosition();
    const double regionStart = processor.referenceRegionStart();
    const double regionEnd = processor.referenceRegionEnd();

    juce::String text;
    if (name.isEmpty())
    {
        text = u8 ("Sin referencia. Carga un archivo en una ranura para comparar.");
    }
    else
    {
        text << name << "   " << timeText (position) << " / " << timeText (duration)
             << "   loop " << timeText (regionStart) << " - " << timeText (regionEnd)
             << "   zoom " << juce::String (wave.zoomFactor(), 1) << "x";

        if (processor.isReferenceSync())
            text << "   SYNC";
        if (processor.isReferenceOverlap())
            text << "   A+B";

        const int selected = processor.referenceSelectedCue();
        if (selected >= 0)
            text << "   Cue " << juce::String (selected + 1);
    }

    const int slot = processor.activeReferenceIndex();
    title.setText (slot >= 0 ? ("REFERENCIA  -  B" + juce::String (slot + 1))
                             : juce::String ("REFERENCIA"),
                   juce::dontSendNotification);

    info.setText (text, juce::dontSendNotification);
}

juce::String ReferencePanel::timeText (double seconds)
{
    return clockText (seconds);
}

//==============================================================================
ReferenceRangePanel::ReferenceRangePanel (SpectrumProcessor& p)
    : processor (p)
{
    setOpaque (true);

    addAndMakeVisible (title);
    addAndMakeVisible (rangeLabel);
    addAndMakeVisible (hint);
    addAndMakeVisible (wave);
    addAndMakeVisible (startSlider);
    addAndMakeVisible (endSlider);
    addAndMakeVisible (startLabel);
    addAndMakeVisible (endLabel);
    addAndMakeVisible (useAll);
    addAndMakeVisible (useRange);
    addAndMakeVisible (cancel);

    title.setText (u8 ("Elegir tramo de la referencia"), juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
    title.setColour (juce::Label::textColourId, refText);

    rangeLabel.setFont (juce::Font (juce::FontOptions (11.0f)));
    rangeLabel.setColour (juce::Label::textColourId, refDim);

    hint.setFont (juce::Font (juce::FontOptions (10.0f)));
    hint.setColour (juce::Label::textColourId, refDim);
    hint.setText (u8 ("Elige la parte que quieres analizar y comparar. "
                      "Rueda para hacer zoom, arrastra el overview para moverte."),
                  juce::dontSendNotification);

    wave.setReadOnly (true);

    startLabel.setText ("Inicio", juce::dontSendNotification);
    endLabel.setText ("Fin", juce::dontSendNotification);
    for (auto* l : { &startLabel, &endLabel })
    {
        l->setFont (juce::Font (juce::FontOptions (11.0f)));
        l->setColour (juce::Label::textColourId, refDim);
    }

    for (auto* s : { &startSlider, &endSlider })
    {
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 82, 22);
        s->setColour (juce::Slider::textBoxTextColourId, refText);
        s->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s->setColour (juce::Slider::trackColourId, refWave);
    }

    for (auto* b : { &useAll, &useRange, &cancel })
        styleButton (*b);

    startSlider.onValueChange = [this]
    {
        if (updating)
            return;
        if (startSlider.getValue() >= endSlider.getValue() - 0.05)
            endSlider.setValue (juce::jmin (duration, startSlider.getValue() + 0.05));
        updateLabels();
    };

    endSlider.onValueChange = [this]
    {
        if (updating)
            return;
        if (endSlider.getValue() <= startSlider.getValue() + 0.05)
            startSlider.setValue (juce::jmax (0.0, endSlider.getValue() - 0.05));
        updateLabels();
    };

    useAll.onClick = [this]
    {
        if (onAccept != nullptr)
            onAccept (0.0, duration);
    };

    useRange.onClick = [this]
    {
        if (onAccept != nullptr)
            onAccept (startSlider.getValue(), endSlider.getValue());
    };

    cancel.onClick = [this]
    {
        if (onCancel != nullptr)
            onCancel();
    };

    refresh();
}

void ReferenceRangePanel::refresh()
{
    duration = processor.referenceDuration();
    updating = true;
    startSlider.setRange (0.0, juce::jmax (0.01, duration), 0.01);
    endSlider.setRange (0.0, juce::jmax (0.01, duration), 0.01);
    startSlider.setValue (juce::jlimit (0.0, duration, processor.referenceRegionStart()),
                          juce::dontSendNotification);
    endSlider.setValue (juce::jlimit (0.0, duration, processor.referenceRegionEnd()),
                        juce::dontSendNotification);
    updating = false;

    wave.refresh();
    wave.fitAll();
    wave.setPreviewRegion (startSlider.getValue(), endSlider.getValue());
    updateLabels();
}

void ReferenceRangePanel::updateLabels()
{
    rangeLabel.setText ("Inicio " + clockText (startSlider.getValue())
                        + "    Fin " + clockText (endSlider.getValue())
                        + u8 ("    Duracion ") + clockText (endSlider.getValue() - startSlider.getValue())
                        + " de " + clockText (duration),
                        juce::dontSendNotification);
    wave.setPreviewRegion (startSlider.getValue(), endSlider.getValue());
}

void ReferenceRangePanel::paint (juce::Graphics& g)
{
    g.fillAll (refBg);

    g.setColour (refPanel);
    auto header = getLocalBounds().removeFromTop (38);
    g.fillRect (header);

    g.setColour (refLine.withAlpha (0.6f));
    g.drawHorizontalLine (37, 0.0f, float (getWidth()));
}

void ReferenceRangePanel::resized()
{
    auto r = getLocalBounds().reduced (12);
    auto header = r.removeFromTop (38);
    title.setBounds (header.reduced (0, 8));

    rangeLabel.setBounds (r.removeFromTop (22));
    r.removeFromTop (2);
    wave.setBounds (r.removeFromTop (juce::jmax (90, r.getHeight() - 100)));
    r.removeFromTop (6);

    auto row1 = r.removeFromTop (26);
    startLabel.setBounds (row1.removeFromLeft (46));
    startSlider.setBounds (row1.removeFromLeft (juce::jmax (160, getWidth() - 140)));

    auto row2 = r.removeFromTop (26);
    endLabel.setBounds (row2.removeFromLeft (46));
    endSlider.setBounds (row2.removeFromLeft (juce::jmax (160, getWidth() - 140)));

    auto buttons = r.removeFromTop (30).reduced (0, 2);
    useAll.setBounds (buttons.removeFromLeft (104).reduced (2));
    useRange.setBounds (buttons.removeFromLeft (114).reduced (2));
    cancel.setBounds (buttons.removeFromLeft (90).reduced (2));
    hint.setBounds (buttons.reduced (8, 4));
}
