#pragma once
// v0.42: pestanas de visualizacion (Meter / Phase Scope / VU Meter /
// Spectrum / Spectrogram) y modo oscuro. Header-only para no tocar el
// sistema de build. Los datos llegan del procesador (ver processBlock).
#include <JuceHeader.h>
#include <array>
#include <cmath>
#include <functional>
#include <mutex>
#include <vector>
#include "PluginProcessor.h"

enum class VizTab { meter = 0, phase = 1, vu = 2, spectrum = 3, spectrogram = 4 };

namespace VizUi
{
    // Modo oscuro: tono de la captura de referencia (#1F1E1E) + rejilla gris.
    inline juce::Colour darkBg()       { return juce::Colour (0xff1f1e1e); }
    inline juce::Colour darkTop()      { return juce::Colour (0xff1f1e1e); }
    inline juce::Colour grid()         { return juce::Colour (0xff4d4d4d); }
    inline juce::Colour gridSoft()     { return juce::Colour (0xff484848); }
    // Modo claro: colores actuales del grafico.
    inline juce::Colour lightBg()      { return juce::Colour (0xff1f1e1e); }
    inline juce::Colour lightGrid()    { return juce::Colour (0xff4d4d4d); }
    inline juce::Colour lightGridSoft(){ return juce::Colour (0xff3a3a3a); }
    inline juce::Colour text()         { return juce::Colour (0xffc2ccd2); }
    inline juce::Colour dim()          { return juce::Colour (0xff8a959c); }
    inline juce::Colour accent()       { return juce::Colour (0xffeea63a); }
    inline juce::Colour blue()         { return juce::Colour (0xff1f8fd6); }
    inline juce::Colour cream()        { return juce::Colour (0xffcfc0a2); }
    inline juce::String fmt (float v)  { return v <= -99.0f ? juce::String ("--") : juce::String (v, 1); }
}

// Barra de pestanas + boton de modo oscuro (icono sol/luna).
class VizTabBar : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr int kCount = 5;
    static constexpr bool kShowDarkToggle = false;  // v0.43: solo modo oscuro
    std::function<void (VizTab)> onSelect;
    std::function<void()> onDarkToggle;

    static juce::Rectangle<int> tabRect (int i)    { return { i * 34, 0, 32, 26 }; }
    static juce::Rectangle<int> toggleRect()       { return { kCount * 34 + 10, 0, 32, 26 }; }
    static int preferredWidth()                    { return kShowDarkToggle ? toggleRect().getRight() : kCount * 34 - 2; }

    void setShownState (const std::array<bool, 5>& s) { shown = s; repaint(); } // v0.69: multi-modulo
    void setDark (bool d)       { dark = d; repaint(); }

    void paint (juce::Graphics& g) override
    {
        const juce::Colour ink = dark ? juce::Colour (0xff9a9a9a) : juce::Colour (0xff9fb6c6);
        for (int i = 0; i < kCount; ++i)
        {
            const auto r = tabRect (i).toFloat();
            const bool on = shown[i]; // v0.69: multi-modulo
            if (on)
            {
                g.setColour (juce::Colour (0xff3a3020));
                g.fillRoundedRectangle (r, 5.0f);
                g.setColour (VizUi::accent());
                g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);
            }
            drawIcon (g, i, r.reduced (6.0f), on ? VizUi::accent() : ink);
        }

        if (! kShowDarkToggle) return;
        const auto t = toggleRect().toFloat();
        g.setColour (ink);
        g.drawRoundedRectangle (t.reduced (0.5f), 5.0f, 1.0f);
        const auto ic = t.reduced (7.0f);
        if (dark)
        {
            // Modo oscuro activo -> el boton ofrece pasar a claro (sol).
            g.drawEllipse (ic.reduced (3.0f), 1.2f);
            for (int k = 0; k < 8; ++k)
            {
                const float a = juce::MathConstants<float>::twoPi * (float) k / 8.0f;
                const auto c = ic.getCentre();
                g.drawLine (c.x + 7.0f * std::cos (a), c.y + 7.0f * std::sin (a),
                            c.x + 9.5f * std::cos (a), c.y + 9.5f * std::sin (a), 1.2f);
            }
        }
        else
        {
            // Modo claro -> el boton ofrece pasar a oscuro (luna).
            juce::Path moon;
            moon.addCentredArc (ic.getCentreX(), ic.getCentreY(), ic.getWidth() * 0.5f, ic.getHeight() * 0.5f,
                                0.0f, 0.6f, 5.7f, true);
            moon.addCentredArc (ic.getCentreX() + 3.0f, ic.getCentreY() - 2.0f, ic.getWidth() * 0.42f,
                                ic.getHeight() * 0.42f, 0.0f, 0.2f, 5.0f, true);
            g.setColour (ink);
            g.fillPath (moon);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        setTooltip (tooltipFor (e.x, e.y));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < kCount; ++i)
            if (tabRect (i).contains (e.x, e.y))
            {
                if (onSelect) onSelect ((VizTab) i);
                return;
            }
        if (kShowDarkToggle && toggleRect().contains (e.x, e.y) && onDarkToggle)
            onDarkToggle();
    }

private:
    std::array<bool, 5> shown { false, false, false, true, false }; // v0.69: modulos visibles
    bool dark = false;

    juce::String tooltipFor (int x, int y) const
    {
        static const char* names[kCount] = { "Meter", "Phase Scope", "VU Meter",
                                             "Spectrum Analyzer", "Spectrogram" };
        for (int i = 0; i < kCount; ++i)
            if (tabRect (i).contains (x, y)) return names[i];
        if (toggleRect().contains (x, y)) return "Modo oscuro / claro";
        (void) y;
        return {};
    }

    static void drawIcon (juce::Graphics& g, int idx, juce::Rectangle<float> r, juce::Colour col)
    {
        g.setColour (col);
        switch (idx)
        {
            case 0: // Meter: tres barras
            {
                const float w = r.getWidth() / 5.0f;
                const float hs[3] = { 0.90f, 0.55f, 0.75f };
                for (int k = 0; k < 3; ++k)
                {
                    const float x = r.getX() + w * (1.0f + 1.5f * (float) k);
                    const float h = r.getHeight() * hs[k];
                    g.fillRect (x, r.getBottom() - h, w, h);
                }
                break;
            }
            case 1: // Phase: rombo dentro de cuadrado
            {
                g.drawRect (r, 1.2f);
                juce::Path d;
                d.startNewSubPath (r.getCentreX(), r.getY() + 2.0f);
                d.lineTo (r.getRight() - 2.0f, r.getCentreY());
                d.lineTo (r.getCentreX(), r.getBottom() - 2.0f);
                d.lineTo (r.getX() + 2.0f, r.getCentreY());
                d.closeSubPath();
                g.strokePath (d, juce::PathStrokeType (1.2f));
                break;
            }
            case 2: // VU: arco con aguja
            {
                juce::Path arc;
                const float R = r.getHeight() * 0.95f;
                const float px = r.getCentreX(), py = r.getBottom();
                arc.addCentredArc (px, py, R, R, 0.0f, -0.9f, 0.9f, true);
                g.strokePath (arc, juce::PathStrokeType (1.3f));
                g.drawLine (px, py, px + R * 0.55f * std::sin (0.5f), py - R * 0.55f * std::cos (0.5f), 1.3f);
                break;
            }
            case 3: // Spectrum: curva
            {
                juce::Path c;
                const float ys[7] = { 0.80f, 0.35f, 0.55f, 0.15f, 0.45f, 0.30f, 0.60f };
                for (int k = 0; k < 7; ++k)
                {
                    const float x = r.getX() + r.getWidth() * (float) k / 6.0f;
                    const float y = r.getY() + r.getHeight() * ys[k];
                    if (k == 0) c.startNewSubPath (x, y); else c.lineTo (x, y);
                }
                g.strokePath (c, juce::PathStrokeType (1.4f));
                break;
            }
            default: // Spectrogram: tres ondas
            {
                for (int k = 0; k < 3; ++k)
                {
                    juce::Path w;
                    for (int s = 0; s <= 12; ++s)
                    {
                        const float x = r.getX() + r.getWidth() * (float) s / 12.0f;
                        const float y = r.getY() + r.getHeight() * (0.22f + 0.28f * (float) k)
                                      + 2.0f * std::sin ((float) s * 1.2f + (float) k);
                        if (s == 0) w.startNewSubPath (x, y); else w.lineTo (x, y);
                    }
                    g.strokePath (w, juce::PathStrokeType (1.1f));
                }
                break;
            }
        }
    }
};

// Base comun: fondo segun modo, titulo y repintado periodico si esta visible.
class VizPanelBase : public juce::Component, public juce::Timer
{
public:
    VizPanelBase (SpectrumProcessor& p, juce::String t, int hz)
        : proc (p), title (std::move (t))
    {
        setOpaque (true);
        startTimerHz (hz);
    }
    ~VizPanelBase() override { stopTimer(); }

    void setDark (bool d) { dark = d; repaint(); }

protected:
    juce::Colour bg() const       { return dark ? VizUi::darkBg() : VizUi::lightBg(); }
    juce::Colour gridCol() const  { return dark ? VizUi::grid() : VizUi::lightGrid(); }
    juce::Colour gridSoft() const { return dark ? VizUi::gridSoft() : VizUi::lightGridSoft(); }

    void paintTitle (juce::Graphics& g) const
    {
        g.setColour (VizUi::text());
        g.setFont (14.0f);
        g.drawText (title, juce::Rectangle<float> (0.0f, 6.0f, (float) getWidth(), 18.0f),
                    juce::Justification::centred, false);
    }

    SpectrumProcessor& proc;
    juce::String title;
    bool dark = false;
};

// ---------------------------------------------------------------------------
// METER: barras L/R (peak dBFS), lecturas PEAK / RMS / LUFS I / DR y barra
// de LUFS momentaneo. Escala 0 .. -50 dB en barras, -36 .. 0 LUFS.
class MeterPanel : public VizPanelBase
{
public:
    explicit MeterPanel (SpectrumProcessor& p) : VizPanelBase (p, "Meter", 30) {}

    void timerCallback() override { if (isVisible()) repaint(); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (bg());
        paintTitle (g);

        const auto area = getLocalBounds().withTrimmedTop (30).reduced (14, 8);
        auto group = area.withSizeKeepingCentre (juce::jmin (area.getWidth(), 480), area.getHeight());
        auto bars  = group.removeFromLeft (150);
        auto lufsA = group.removeFromRight (96);
        auto boxes = group;

        const float pkL = proc.vizPeakL.load(), pkR = proc.vizPeakR.load();
        const float pkMax = juce::jmax (pkL, pkR);
        const float rms = proc.vizRmsDb.load();
        const float lufsM = proc.meterLufs.load();
        const float lufsI = proc.meterLufsIntegrated.load();

        const float top = (float) bars.getY() + 22.0f;
        const float bot = (float) bars.getBottom() - 22.0f;
        auto yOf = [top, bot] (float db) { return top + (bot - top) * juce::jlimit (0.0f, 1.0f, -db / 50.0f); };

        // Escala dB (0 .. -50) a la derecha de las barras.
        g.setFont (10.0f);
        for (int i = 0; i <= 10; ++i)
        {
            const float db = -5.0f * (float) i;
            const float y = yOf (db);
            g.setColour (gridCol());
            g.drawHorizontalLine (int (y), (float) bars.getX() + 66.0f, (float) bars.getX() + 80.0f);
            g.setColour (VizUi::dim());
            g.drawText (juce::String ((int) db), juce::Rectangle<float> ((float) bars.getX() + 84.0f, y - 7.0f, 40.0f, 14.0f),
                        juce::Justification::left, false);
        }

        // Barras L y R
        const float barX[2] = { (float) bars.getX() + 6.0f, (float) bars.getX() + 34.0f };
        const float pk[2] = { pkL, pkR };
        const juce::Colour overRed (0xffd23a3a);
        for (int k = 0; k < 2; ++k)
        {
            const bool over = pk[k] > 0.0f;   // pico por encima de 0 dBFS
            g.setColour (gridSoft());
            g.fillRect (barX[k], top, 22.0f, bot - top);
            // Tonos de la captura de referencia: azul intenso de 0 a -12 dB y
            // cian debajo. Solo la punta superior se marca en rojo sobre 0 dBFS.
            const float yLevel = yOf (pk[k]);
            const float yZone  = yOf (-12.0f);
            g.setColour (juce::Colour (0xff299cd3));
            g.fillRect (barX[k], yLevel, 22.0f, bot - yLevel);
            if (yZone > yLevel)
            {
                juce::ColourGradient zone (juce::Colour (0xff0166fd), barX[k], top,
                                           juce::Colour (0xff006fba), barX[k], yZone, false);
                g.setGradientFill (zone);
                g.fillRect (barX[k], yLevel, 22.0f, yZone - yLevel);
            }
            if (over)
            {
                g.setColour (overRed);
                g.fillRect (barX[k], top, 22.0f, 4.0f);
            }

            // Lectura del pico encima de cada barra; fondo rojo si pasa de 0 dBFS.
            const juce::Rectangle<float> tag (barX[k] - 3.0f, (float) bars.getY() + 2.0f, 28.0f, 16.0f);
            if (over)
            {
                g.setColour (overRed);
                g.fillRoundedRectangle (tag, 3.0f);
            }
            g.setColour (over ? juce::Colours::white : VizUi::accent());
            g.setFont (10.0f);
            g.drawText (VizUi::fmt (pk[k]), tag, juce::Justification::centred, false);
        }
        g.setColour (VizUi::text());
        g.drawText ("L", juce::Rectangle<float> (barX[0], bot + 4.0f, 22.0f, 14.0f), juce::Justification::centred, false);
        g.drawText ("R", juce::Rectangle<float> (barX[1], bot + 4.0f, 22.0f, 14.0f), juce::Justification::centred, false);

        // Lecturas
        struct Row { const char* label; float value; };
        const Row rows[4] = { { "PEAK dBFS", pkMax }, { "RMS dBFS", rms }, { "LUFS I", lufsI }, { "DR", proc.vizDrDb.load() } };
        const float boxH = 52.0f, gap = 12.0f;
        const float totalH = 4.0f * boxH + 3.0f * gap;
        const float y0 = (float) boxes.getCentreY() - totalH * 0.5f;
        for (int i = 0; i < 4; ++i)
        {
            const juce::Rectangle<float> box ((float) boxes.getCentreX() - 65.0f, y0 + (float) i * (boxH + gap), 130.0f, boxH);
            g.setColour (dark ? juce::Colour (0xff2a2a2a) : juce::Colour (0xff2a2a2a));
            g.fillRoundedRectangle (box, 4.0f);
            g.setColour (VizUi::dim());
            g.setFont (10.0f);
            g.drawText (rows[i].label, box.withTrimmedTop (4.0f).withHeight (14.0f), juce::Justification::centred, false);
            g.setColour (VizUi::accent());
            g.setFont (20.0f);
            g.drawText (VizUi::fmt (rows[i].value), box.withTrimmedTop (18.0f), juce::Justification::centred, false);
        }

        // Barra LUFS momentaneo (-36 .. 0)
        const float lx = (float) lufsA.getX() + 10.0f;
        g.setColour (gridSoft());
        g.fillRect (lx, top, 22.0f, bot - top);
        const float frac = juce::jlimit (0.0f, 1.0f, (lufsM + 36.0f) / 36.0f);
        g.setColour (VizUi::blue());
        g.fillRect (lx, bot - (bot - top) * frac, 22.0f, (bot - top) * frac);
        g.setColour (VizUi::text());
        g.setFont (10.0f);
        g.drawText ("LUFS M", juce::Rectangle<float> (lx - 14.0f, bot + 4.0f, 50.0f, 14.0f), juce::Justification::left, false);
        g.setColour (VizUi::accent());
        g.drawText (VizUi::fmt (lufsM), juce::Rectangle<float> (lx - 14.0f, top - 20.0f, 50.0f, 16.0f), juce::Justification::left, false);
    }
};

// ---------------------------------------------------------------------------
// PHASE SCOPE: rombo mid/side (mono = linea vertical) + barra de correlacion
// (-1..+1) y de balance (L..R).
class PhasePanel : public VizPanelBase
{
public:
    explicit PhasePanel (SpectrumProcessor& p) : VizPanelBase (p, "Phase Scope", 30)
    {
        phL.assign (SpectrumProcessor::phaseFifoSize, 0.0f);
        phR.assign (SpectrumProcessor::phaseFifoSize, 0.0f);
    }

    // Densidad en rejilla NxN. Resolucion (ajuste): Very low 128, Medium 256, Very high 384.
    // Cada muestra L/R se cuenta UNA sola vez, asi que la nube muestra todas las
    // muestras del audio (sin submuestreo ni repetir puntos entre repintados).
    void timerCallback() override
    {
        if (! isVisible()) { proc.popPhaseSamples (phL.data(), phR.data(), (int) phL.size()); return; }
        updateDensity();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (bg());
        paintTitle (g);

        auto area = getLocalBounds().withTrimmedTop (30).reduced (14, 8);
        const int bottomH = 58;
        auto plotArea = area.withTrimmedBottom (bottomH);
        const int side = juce::jmax (10, juce::jmin (plotArea.getWidth(), plotArea.getHeight()) - 10);
        const auto sq = plotArea.withSizeKeepingCentre (side, side).toFloat();
        const float cx = sq.getCentreX(), cy = sq.getCentreY(), half = (float) side * 0.5f;

        // Lissajous y Polar: rombo (mid vertical, side horizontal). XY: cuadrado (L, R).
        const bool xyMode = proc.uiChoice (ParamIDs::phaseScopeDisplayMode) == 2;
        juce::Path shape;
        if (xyMode)
            shape.addRectangle (sq);
        else
        {
            shape.startNewSubPath (cx, cy - half);
            shape.lineTo (cx + half, cy);
            shape.lineTo (cx, cy + half);
            shape.lineTo (cx - half, cy);
            shape.closeSubPath();
        }

        g.setColour (gridCol());
        g.strokePath (shape, juce::PathStrokeType (1.0f));
        g.setColour (gridSoft());
        g.drawLine (cx, sq.getY(), cx, sq.getBottom(), 1.0f);
        g.drawLine (sq.getX(), cy, sq.getRight(), cy, 1.0f);

        // Recorte a la forma: nada se dibuja fuera del phase scope.
        g.saveState();
        g.reduceClipRegion (shape);
        g.drawImage (phaseImg, sq);
        g.restoreState();

        // Barra de correlacion (-1 .. +1)
        const auto bottomArea = area.removeFromBottom (bottomH).toFloat().withTrimmedLeft (0.0f);
        const float bx = sq.getX(), bw = sq.getWidth();
        const float corr = juce::jlimit (-1.0f, 1.0f, proc.vizCorr.load());
        const float y1 = bottomArea.getY() + 6.0f;
        g.setColour (gridSoft());
        g.fillRect (bx, y1, bw, 8.0f);
        g.setColour (VizUi::accent());
        g.fillRect (bx + bw * (corr + 1.0f) * 0.5f - 2.0f, y1 - 3.0f, 4.0f, 14.0f);
        g.setColour (VizUi::dim());
        g.setFont (10.0f);
        g.drawText ("-1", juce::Rectangle<float> (bx, y1 + 14.0f, 30.0f, 12.0f), juce::Justification::left, false);
        g.drawText ("0", juce::Rectangle<float> (bx + bw * 0.5f - 15.0f, y1 + 14.0f, 30.0f, 12.0f), juce::Justification::centred, false);
        g.drawText ("+1", juce::Rectangle<float> (bx + bw - 30.0f, y1 + 14.0f, 30.0f, 12.0f), juce::Justification::right, false);

        // Barra de balance (L .. R) a partir de los picos L/R.
        const float pl = std::pow (10.0f, proc.vizPeakL.load() / 20.0f);
        const float pr = std::pow (10.0f, proc.vizPeakR.load() / 20.0f);
        const float bal = (pl + pr > 1e-6f) ? juce::jlimit (-1.0f, 1.0f, (pr - pl) / (pr + pl)) : 0.0f;
        const float y2 = y1 + 34.0f;
        g.setColour (gridSoft());
        g.fillRect (bx, y2, bw, 8.0f);
        g.setColour (VizUi::blue());
        g.fillRect (bx + bw * (bal + 1.0f) * 0.5f - 2.0f, y2 - 3.0f, 4.0f, 14.0f);
        g.setColour (VizUi::dim());
        g.drawText ("L", juce::Rectangle<float> (bx, y2 + 14.0f, 30.0f, 12.0f), juce::Justification::left, false);
        g.drawText ("C", juce::Rectangle<float> (bx + bw * 0.5f - 15.0f, y2 + 14.0f, 30.0f, 12.0f), juce::Justification::centred, false);
        g.drawText ("R", juce::Rectangle<float> (bx + bw - 30.0f, y2 + 14.0f, 30.0f, 12.0f), juce::Justification::right, false);
    }

private:
    void updateDensity()
    {
        const int resIdx  = proc.uiChoice (ParamIDs::phaseScopeResolution);    // 0 very low, 1 medium, 2 very high
        const int persIdx = proc.uiChoice (ParamIDs::phaseScopePersistance);   // 0 none .. 4 persistent
        const bool normalize = proc.uiFlag (ParamIDs::phaseScopeNormalization);

        const int kN = resIdx == 0 ? 128 : (resIdx == 1 ? 256 : 384);
        // Fraccion que queda de la densidad en cada repintado (30 Hz).
        const float keep = persIdx <= 0 ? 0.0f : persIdx == 1 ? 0.70f : persIdx == 2 ? 0.85f
                         : persIdx == 3 ? 0.95f : 0.985f;

        if (phaseDens.size() != (size_t) kN * (size_t) kN)
        {
            phaseDens.assign ((size_t) kN * (size_t) kN, 0.0f);
            phaseImg = juce::Image (juce::Image::ARGB, kN, kN, true);
        }
        for (auto& v : phaseDens) v *= keep;

        // Lissajous / Polar: horizontal = side (L-R)/2, vertical = mid (L+R)/2.
        // XY: horizontal = L, vertical = R.
        const bool xyMode = proc.uiChoice (ParamIDs::phaseScopeDisplayMode) == 2;
        const int n = proc.popPhaseSamples (phL.data(), phR.data(), (int) phL.size());
        for (int i = 0; i < n; ++i)
        {
            const float l = phL[(size_t) i], r = phR[(size_t) i];
            const float sx = xyMode ? l : (l - r) * 0.5f;
            const float sy = xyMode ? r : (l + r) * 0.5f;
            const int ix = juce::jlimit (0, kN - 1, (int) ((sx + 1.0f) * 0.5f * (kN - 1) + 0.5f));
            const int iy = juce::jlimit (0, kN - 1, (int) ((1.0f - sy) * 0.5f * (kN - 1) + 0.5f));
            phaseDens[(size_t) iy * (size_t) kN + (size_t) ix] += 1.0f;
        }

        float maxD = 0.0f;
        if (normalize)
            for (float v : phaseDens) maxD = juce::jmax (maxD, v);

        juce::Image::BitmapData bd (phaseImg, juce::Image::BitmapData::writeOnly);
        const juce::Colour base = VizUi::blue();
        for (int y = 0; y < kN; ++y)
            for (int x = 0; x < kN; ++x)
            {
                const float d = phaseDens[(size_t) y * (size_t) kN + (size_t) x];
                float a = 0.0f;
                if (d > 0.0f)
                    a = normalize ? (maxD > 0.0f ? std::sqrt (d / maxD) : 0.0f)
                                  : juce::jlimit (0.0f, 1.0f, 0.25f * d);
                bd.setPixelColour (x, y, a > 0.0f ? base.withAlpha (a * 0.9f) : juce::Colours::transparentBlack);
            }
    }

    std::vector<float> phaseDens;
    juce::Image phaseImg;
    std::vector<float> phL, phR;   // buffers para sacar muestras de la FIFO
};

// ---------------------------------------------------------------------------
// VU METER: cuatro gauges (L, R, M, S). Chips VU / PPM / RMS (arriba a la izquierda).
// v0.45: RMS = ventana movil de cuadrados (L/R/M/S independientes), medido en
// la misma entrada pre-DSP que VU/PPM; en la escala lee dBFS RMS sobre la
// referencia de calibracion RMS (default -18 dBFS -> 0).
class VuPanel : public VizPanelBase
{
public:
    // v0.54: 60 Hz (antes 30 Hz: la aguja dibujada podia ir ~33 ms atrasada
    // frente a la referencia, lo que en ataques rapidos se lee como 1-3 dB)
    explicit VuPanel (SpectrumProcessor& p) : VizPanelBase (p, "VU Meter", 60) {}

    void timerCallback() override
    {
        // v0.53: el hold ahora se calcula en el hilo de audio (pico
        // intra-bloque, retencion 5 s). La UI solo repinta: antes el
        // muestreo a 30 Hz perdia picos de aguja entre frames.
        // v0.57: LEDs Peak/Clip (solo visualizacion). El pico dBFS ya viene
        // publicado por el hilo de audio (vizPeakL/R); aca solo se comparan
        // contra los umbrales y se retiene el CLIP el tiempo configurado.
        // v0.68: LEDs Peak/Clip por modulo (L/R/M/S) contra el pico de
        // bloque dBFS de cada canal (antes: un solo LED global L/R)
        {
            const float pkThresh   = proc.uiFloat (ParamIDs::vuMeterLedPeakDb);
            const float clipThresh = proc.uiFloat (ParamIDs::vuMeterLedClipDb);
            const bool clipInf = proc.uiFlag (ParamIDs::vuMeterClipHoldInf); // latch hasta clic en el indicador
            const juce::int64 nowMs = juce::Time::getCurrentTime().toMilliseconds();

            for (int k = 0; k < 4; ++k)
            {
                const float pk = proc.vizPeakDb[k].load (std::memory_order_relaxed);
                peakLed[k] = pk >= pkThresh;

                if (! clipInf)
                    clipLatched[k] = false;

                if (pk >= clipThresh)
                {
                    clipUntilMs[k] = nowMs + (juce::int64) (proc.uiFloat (ParamIDs::vuMeterClipHoldS) * 1000.0f);

                    if (clipInf)
                        clipLatched[k] = true;
                }

                clipLed[k] = clipLatched[k] || nowMs < clipUntilMs[k];
            }
        }

        if (isVisible())
            repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.y < 34)
        {
            // v0.68: clic en el indicador de esquina de un modulo = soltar su latch de clip
            for (int k = 0; k < 4; ++k)
            {
                const auto cell = gaugeCell (k);
                if (e.x >= cell.getRight() - 26.0f && e.x < cell.getRight() - 2.0f
                    && e.y >= cell.getY() + 4.0f && e.y < cell.getY() + 28.0f)
                {
                    clipLatched[k] = false;
                    proc.vizVuResetCh.store (k, std::memory_order_relaxed); // v0.71: reinicia la medicion del modulo
                    repaint();
                    return;
                }
            }

            // v0.51: LINK (L<->R y M<->S juntos) como el de VUMT
            if (e.x >= 172 && e.x < 222)
            {
                proc.vizVuLink.store (! proc.vizVuLink.load (std::memory_order_relaxed),
                                      std::memory_order_relaxed);
                repaint();
                return;
            }

            int mode = -1;
            if (e.x >= 8 && e.x < 58)        mode = 0; // VU
            else if (e.x >= 62 && e.x < 112)  mode = 1; // PPM
            else if (e.x >= 116 && e.x < 166) mode = 2; // RMS

            if (mode >= 0)
            {
                proc.vizVuMode.store (mode, std::memory_order_relaxed);

                // v0.58: los chips tambien fijan Meter Type (Ajustes -> VU)
                const int curType = proc.uiChoice (ParamIDs::vuMeterType);
                if (mode == 0)
                    proc.uiSetChoice (ParamIDs::vuMeterType, 0); // VU
                else if (mode == 2)
                    proc.uiSetChoice (ParamIDs::vuMeterType, 5); // RMS
                else if (mode == 1 && curType == 5)
                    proc.uiSetChoice (ParamIDs::vuMeterType, 0); // PPM generico

                proc.vizPpm.store (effectiveMode() == 1, std::memory_order_relaxed);
                proc.vizHoldReset.store (true, std::memory_order_relaxed); // v0.53

                repaint();
            }

            return;
        }

        // v0.51: arrastre vertical sobre un gauge = trim de ese canal
        const int k = gaugeAt (e.position);

        if (k >= 0)
        {
            // v0.71: clic sobre un numero digital (retenido izq. / pico
            // der.) = reiniciar la medicion del modulo (se confirma en
            // mouseUp si no hubo arrastre)
            const auto cell = gaugeCell (k);
            const juce::Rectangle<float> leftNum (cell.getX() + 8.0f, cell.getBottom() - 23.0f, 98.0f, 17.0f);
            const juce::Rectangle<float> rightNum (cell.getRight() - 106.0f, cell.getBottom() - 23.0f, 98.0f, 17.0f);

            if (leftNum.contains (e.position) || rightNum.contains (e.position))
            {
                pendingResetCh = k;
                pendingResetX = e.x;
                pendingResetY = e.y;
                return;
            }

            dragChannel = k;
            dragStartY = e.y;
            dragStartTrim = getTrim (k);
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragChannel >= 0)
        {
            adjustTrimTo (dragChannel, dragStartTrim + float (dragStartY - e.y) * 0.08f);
            repaint();
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        // v0.71: clic sin arrastre sobre un numero = reinicio de la medicion
        if (pendingResetCh >= 0
            && std::abs (e.x - pendingResetX) < 6 && std::abs (e.y - pendingResetY) < 6)
        {
            proc.vizVuResetCh.store (pendingResetCh, std::memory_order_relaxed);
            clipLatched[pendingResetCh] = false;
            repaint();
        }

        pendingResetCh = -1;
        dragChannel = -1;
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const int k = gaugeAt (e.position);

        if (k >= 0) // doble clic: trim a 0 (con LINK, el par)
        {
            adjustTrimTo (k, 0.0f);
            repaint();
        }
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        const int k = gaugeAt (e.position);

        if (k >= 0)
        {
            const float step = (e.mods.isShiftDown() ? 0.1f : 0.5f) * (wheel.deltaY >= 0.0f ? 1.0f : -1.0f);
            adjustTrimTo (k, getTrim (k) + step);
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (bg());
        paintTitle (g);
        const int mode = effectiveMode(); // 0 VU, 1 PPM, 2 RMS (segun Meter Type)

        // Selector VU / PPM / RMS
        const juce::Rectangle<float> chips[3] = { juce::Rectangle<float> (8.0f, 6.0f, 50.0f, 22.0f),
                                                  juce::Rectangle<float> (62.0f, 6.0f, 50.0f, 22.0f),
                                                  juce::Rectangle<float> (116.0f, 6.0f, 50.0f, 22.0f) };
        const char* chipNames[3] = { "VU", "PPM", "RMS" };
        g.setFont (12.0f);
        for (int c = 0; c < 3; ++c)
        {
            g.setColour (mode == c ? juce::Colour (0xff4b3b1f) : juce::Colour (0xff222222));
            g.fillRoundedRectangle (chips[c], 4.0f);
            g.setColour (mode == c ? VizUi::accent() : VizUi::dim());
            g.drawText (chipNames[c], chips[c], juce::Justification::centred, false);
        }

        // Chip LINK (v0.51): ajusta L+R y M+S en par
        {
            const bool link = proc.vizVuLink.load (std::memory_order_relaxed);
            const juce::Rectangle<float> chipLink (172.0f, 6.0f, 50.0f, 22.0f);
            g.setColour (link ? juce::Colour (0xff4b3b1f) : juce::Colour (0xff222222));
            g.fillRoundedRectangle (chipLink, 4.0f);
            g.setColour (link ? VizUi::accent() : VizUi::dim());
            g.drawText ("LINK", chipLink, juce::Justification::centred, false);
        }

        // Leyenda de la aguja hold (naranja)
        g.setColour (juce::Colour (0xffffa61e));
        g.drawLine (228.0f, 17.0f, 242.0f, 17.0f, 1.6f);
        g.setColour (VizUi::dim());
        g.setFont (10.0f);
        g.drawText ("hold", juce::Rectangle<float> (245.0f, 8.0f, 42.0f, 18.0f),
                    juce::Justification::centredLeft, false);

        // v0.53: calibracion REAL del parametro (antes texto fijo -18 dBFS
        // aunque el parametro dijera otra cosa).
        {
            const float cal = mode == 2 ? proc.uiFloat (ParamIDs::vuMeterRmsCalibration)
                              : mode == 1 ? proc.uiFloat (ParamIDs::vuMeterPPMCalibration)
                                          : proc.uiFloat (ParamIDs::vuMeterVUCalibration);
            g.setColour (VizUi::dim());
            g.drawText ("Reference " + juce::String (cal, 1) + " dBFS",
                        juce::Rectangle<float> ((float) getWidth() - 170.0f, 8.0f, 160.0f, 18.0f),
                        juce::Justification::right, false);
        }

        // v0.57: LEDs Peak (ambar) y Clip (rojo) — solo visualizacion, sobre
        // la tira superior derecha, sin tocar la escala de los gauges.
        // v0.68: los indicadores Peak/Clip viven en la esquina superior
        // derecha de cada modulo (ver drawGauge); ya no hay LED global.

        const char* names[4] = { "L", "R", "M", "S" };
        for (int k = 0; k < 4; ++k)
        {
            const float value = valueAt (k);
            const float hv = heldAt (k); // v0.53: hold del hilo de audio
            const float dv = heldDispAt (k); // v0.58: numero retenido (display hold propio)
            // v0.63: numero actual con release de display (solo VU; PPM/RMS siguen a su aguja)
            const float tvalue = mode == 0 ? proc.vizVuVal[k].load (std::memory_order_relaxed) : value;
            drawGauge (g, gaugeCell (k), names[k], value, mode == 0 ? "VU" : "dB",
                       hv > -99.0f ? hv : value, hv > -99.0f, dv > -99.0f ? dv : value,
                       tvalue, getTrim (k), peakLed[k], clipLed[k]);
        }
    }

private:
    // v0.58: modo efectivo segun Meter Type (Ajustes): RMS -> 2,
    // DIN/BBC/EBU/Nordic -> 1 (PPM), VU -> los chips del panel.
    int effectiveMode() const
    {
        const int type = proc.uiChoice (ParamIDs::vuMeterType);
        if (type == 5) return 2;
        if (type >= 1 && type <= 4) return 1;
        return proc.vizVuMode.load (std::memory_order_relaxed);
    }

    float valueAt (int k) const
    {
        const int mode = effectiveMode();
        return mode == 2 ? proc.vizVuRms[k].load (std::memory_order_relaxed)
                         : proc.vizVu[(mode == 1 ? 4 : 0) + k].load();
    }

    // v0.53: hold calculado en audio (VU/PPM/RMS segun modo)
    float heldAt (int k) const
    {
        const int mode = effectiveMode();
        return mode == 2 ? proc.vizVuRmsHeld[k].load (std::memory_order_relaxed)
                         : proc.vizVuHeld[(mode == 1 ? 4 : 0) + k].load (std::memory_order_relaxed);
    }

    // v0.58: valor retenido del display (retencion propia de Meter Settings)
    float heldDispAt (int k) const
    {
        const int mode = effectiveMode();
        return mode == 2 ? proc.vizVuRmsDispHeld[k].load (std::memory_order_relaxed)
                         : proc.vizVuDispHeld[(mode == 1 ? 4 : 0) + k].load (std::memory_order_relaxed);
    }

    // v0.51: layout compartido pintura/mouse de los 4 gauges
    // v0.70: elige fila (1x4) o grilla (2x2) segun el radio resultante,
    // para que en modulos anchos y bajos no se aplasten los indicadores.
    juce::Rectangle<float> gaugeCell (int k) const
    {
        const auto area = getLocalBounds().withTrimmedTop (40).reduced (14, 8);
        const float W = (float) area.getWidth(), H = (float) area.getHeight();
        auto radiusFor = [] (float cw, float ch)
        {
            return juce::jmin (ch * 0.74f, juce::jmin (cw * 0.46f, 0.85f * ch - 30.0f));
        };
        const float rRow  = radiusFor ((W - 30.0f) / 4.0f, H);
        const float rGrid = radiusFor ((W - 10.0f) / 2.0f, (H - 10.0f) / 2.0f);

        if (rRow > rGrid)
        {
            const float cw = (W - 30.0f) / 4.0f;
            return juce::Rectangle<float> ((float) area.getX() + (float) k * (cw + 10.0f),
                                           (float) area.getY(), cw, H);
        }

        const int cw = (area.getWidth() - 10) / 2, ch = (area.getHeight() - 10) / 2;
        const int col = k % 2, row = k / 2;
        return juce::Rectangle<float> ((float) (area.getX() + col * (cw + 10)),
                                       (float) (area.getY() + row * (ch + 10)),
                                       (float) cw, (float) ch);
    }

    int gaugeAt (juce::Point<float> p) const
    {
        for (int k = 0; k < 4; ++k)
            if (gaugeCell (k).contains (p))
                return k;

        return -1;
    }

    float getTrim (int k) const
    {
        return proc.vizVuTrim[k].load (std::memory_order_relaxed);
    }

    // Aplica un trim (dB, clamp +-24). Con LINK: L<->R y M<->S en par.
    void adjustTrimTo (int k, float newTrimDb)
    {
        newTrimDb = juce::jlimit (-24.0f, 24.0f, newTrimDb);

        const bool link = proc.vizVuLink.load (std::memory_order_relaxed);

        if (link && (k == 0 || k == 1))
        {
            proc.vizVuTrim[0].store (newTrimDb, std::memory_order_relaxed);
            proc.vizVuTrim[1].store (newTrimDb, std::memory_order_relaxed);
        }
        else if (link)
        {
            proc.vizVuTrim[2].store (newTrimDb, std::memory_order_relaxed);
            proc.vizVuTrim[3].store (newTrimDb, std::memory_order_relaxed);
        }
        else
        {
            proc.vizVuTrim[k].store (newTrimDb, std::memory_order_relaxed);
        }
    }

    static float angleFor (float db)
    {
        // v0.50: escala lineal en TENSION (como el VU analogico y VUMT), no
        // lineal en dB: 0 VU = 100 %, +3 dB = 141 %, -20 dB = 10 %. Por eso
        // en VUMT el -10 cae al ~32 % del recorrido y los numeros de arriba
        // quedan mas juntos que en una escala en dB. Tope izq. -58 deg,
        // derecho +58 deg (la aguja y los % usan la misma funcion).
        const float p = std::pow (10.0f, juce::jlimit (-20.0f, 3.0f, db) / 20.0f);
        const float t = juce::jlimit (0.0f, 1.0f, (p - 0.1f) / (1.4125f - 0.1f));
        return juce::degreesToRadians (-58.0f + 116.0f * t);
    }

    // v0.46: gauge oscuro estilo VUMT (cara negra, numeros blancos fuera del
    // arco, banda roja gruesa 0..+3, escala % interior, aguja principal
    // conica blanca y aguja hold naranja fina).
    static void drawGauge (juce::Graphics& g, juce::Rectangle<float> r, const char* name, float db, const char* unit,
                           float holdDb, bool showHold, float dispDb, float textDb, float trimDb, bool pkOn, bool clipOn)
    {
        const juce::Colour face (0xff171410);
        const juce::Colour ink  (0xffe9e1cf);
        const juce::Colour red  (0xffd92b20);
        const juce::Colour holdCol (0xffffa61e);

        g.setColour (face);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (juce::Colour (0xff4a4234));
        g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);

        const float h = r.getHeight();
        const float px = r.getCentreX(), py = r.getBottom() - h * 0.15f;
        // v0.48: la escala llena el gauge (radio limitado por alto, ancho y
        // por el espacio de los numeros superiores) en vez de flotar chica.
        const float R = juce::jmin (h * 0.74f, juce::jmin (r.getWidth() * 0.46f, 0.85f * h - 30.0f));
        // v0.70: la tipografia escala con R cuando el modulo esta
        // comprimido (varios modulos a la vez) para que los numeros no
        // se solapen; a tamano completo (fs=1) no cambia nada.
        const float fs = juce::jlimit (0.52f, 1.0f, R / 210.0f);

        // Arco principal blanco y banda roja gruesa (0 .. +3)
        juce::Path arc;
        arc.addCentredArc (px, py, R, R, 0.0f, angleFor (-20.0f), angleFor (3.0f), true);
        g.setColour (ink);
        g.strokePath (arc, juce::PathStrokeType (1.6f));
        juce::Path redArc;
        redArc.addCentredArc (px, py, R - 6.5f, R - 6.5f, 0.0f, angleFor (0.0f), angleFor (3.0f), true);
        g.setColour (red);
        g.strokePath (redArc, juce::PathStrokeType (9.0f));

        // Marcas y numeros: blancos y grandes fuera del arco (rojos desde 0).
        // Mayores hacia afuera (como VUMT), menores cortas hacia adentro cada 1 dB.
        const float marks[] = { -20.0f, -10.0f, -7.0f, -5.0f, -3.0f, -2.0f, -1.0f, 0.0f, 1.0f, 2.0f, 3.0f };
        // v0.49: menores HACIA AFUERA, uno entre cada par de mayores (como
        // VUMT: adentro del arco no hay ticks, solo la escala %). Nada de
        // peine cada 1 dB del lado de adentro.
        const float minors[] = { -15.0f, -8.5f, -6.0f, -4.0f, -2.5f, -1.5f, -0.5f };
        g.setColour (ink);
        for (float m : minors)
        {
            const float a = angleFor (m);
            const float s = std::sin (a), c = std::cos (a);
            g.drawLine (px + (R - 1.0f) * s, py - (R - 1.0f) * c, px + (R + 5.0f) * s, py - (R + 5.0f) * c, 1.3f);
        }

        // Tickcitos oscuros sobre la banda roja (+0.5/+1.5/+2.5) y en +1/+2
        const juce::Colour darkOnRed (0xff5e0f0a);
        const float redMinors[] = { 0.5f, 1.5f, 2.5f };
        g.setColour (darkOnRed);
        for (float m : redMinors)
        {
            const float a = angleFor (m);
            const float s = std::sin (a), c = std::cos (a);
            g.drawLine (px + (R - 10.5f) * s, py - (R - 10.5f) * c, px + (R - 2.5f) * s, py - (R - 2.5f) * c, 1.4f);
        }
        const float redMajors[] = { 1.0f, 2.0f };
        for (float m : redMajors)
        {
            const float a = angleFor (m);
            const float s = std::sin (a), c = std::cos (a);
            g.drawLine (px + (R - 10.5f) * s, py - (R - 10.5f) * c, px + (R + 1.0f) * s, py - (R + 1.0f) * c, 1.6f);
        }

        // Ticks mayores hacia afuera (los de +1/+2 ya salieron sobre la
        // banda). Los NUMEROS se dibujan al final, sobre las agujas, para
        // que ninguna aguja los tape nunca (v0.48).
        for (float m : marks)
        {
            if (m == 1.0f || m == 2.0f)
                continue;

            const float a = angleFor (m);
            const float s = std::sin (a), c = std::cos (a);
            g.setColour (m >= 3.0f ? red : ink);
            g.drawLine (px + (R - 1.0f) * s, py - (R - 1.0f) * c, px + (R + 7.0f) * s, py - (R + 7.0f) * c, 1.7f);
        }

        // Tope inferior doble en -20 (clasico de VU analogico)
        {
            const float a = angleFor (-20.0f) - 0.035f;
            const float s = std::sin (a), c = std::cos (a);
            g.setColour (ink);
            g.drawLine (px + (R - 1.0f) * s, py - (R - 1.0f) * c, px + (R + 6.0f) * s, py - (R + 6.0f) * c, 1.6f);
        }

        // Escala de modulacion % interior: punto junto al arco (debajo de la
        // banda roja) y numero grande debajo del punto, como en VUMT.
        g.setFont (10.5f * fs); // v0.70
        // v0.68: punto cada 10% pero numero solo cada 20% (como VUMT);
        // las posiciones ya logradas de los numeros no cambian.
        for (int pct = 0; pct <= 100; pct += 10)
        {
            const bool major = (pct % 20 == 0);
            const float pdb = pct == 0 ? -20.0f : float (20.0 * std::log10 (double (pct) / 100.0));
            const float a = angleFor (pdb);
            const float s = std::sin (a), c = std::cos (a);
            g.setColour (ink); // v0.64: puntos y numeros % blancos, como VUMT
            const float dot = major ? 4.4f : 2.8f;
            g.fillEllipse (px + (R - 16.0f) * s - dot * 0.5f, py - (R - 16.0f) * c - dot * 0.5f, dot, dot);
            if (major && fs >= 0.62f) // v0.70: sin numeros % si esta muy comprimido (quedan los puntos)
            {
                g.setColour (ink);
                g.drawText (juce::String (pct),
                            juce::Rectangle<float> (px + (R - 28.0f) * s - 13.0f, py - (R - 28.0f) * c - 6.5f, 26.0f, 13.0f),
                            juce::Justification::centred, false);
            }
        }

        // Aguja hold (naranja, fina): se dibuja debajo de la principal
        if (showHold)
        {
            const float hv = juce::jlimit (-20.0f, 3.0f, holdDb <= -99.0f ? -20.0f : holdDb);
            const float ha = angleFor (hv);
            g.setColour (holdCol);
            g.drawLine (px, py, px + R * 1.02f * std::sin (ha), py - R * 1.02f * std::cos (ha), 1.6f);
        }

        // Aguja principal: conica (base ancha -> punta que pasa el arco) + contrapeso
        const float v = juce::jlimit (-20.0f, 3.0f, db <= -99.0f ? -20.0f : db);
        const float a = angleFor (v);
        const float dx = std::sin (a), dy = -std::cos (a);  // direccion de la aguja
        const float qx = std::cos (a), qy = std::sin (a);   // perpendicular
        juce::Path needle;
        needle.startNewSubPath (px + qx * 3.4f, py + qy * 3.4f);
        needle.lineTo (px + dx * R * 0.82f + qx * 1.7f, py + dy * R * 0.82f + qy * 1.7f);
        needle.lineTo (px + dx * R * 1.04f + qx * 0.7f, py + dy * R * 1.04f + qy * 0.7f);
        needle.lineTo (px + dx * R * 1.04f - qx * 0.7f, py + dy * R * 1.04f - qy * 0.7f);
        needle.lineTo (px + dx * R * 0.82f - qx * 1.7f, py + dy * R * 0.82f - qy * 1.7f);
        needle.lineTo (px - qx * 3.4f, py - qy * 3.4f);
        needle.lineTo (px - dx * R * 0.17f - qx * 1.6f, py - dy * R * 0.17f - qy * 1.6f);
        needle.lineTo (px - dx * R * 0.17f + qx * 1.6f, py - dy * R * 0.17f + qy * 1.6f);
        needle.closeSubPath();
        g.setColour (ink);
        g.fillPath (needle);
        // Bolita sobre la aguja a la altura del arco (como en VUMT)
        const float bs = 0.65f + 0.35f * fs; // v0.70: escala de bolita/pivote
        g.fillEllipse (px + dx * R - 4.4f * bs, py + dy * R - 4.4f * bs, 8.8f * bs, 8.8f * bs);
        g.fillEllipse (px - 4.5f * bs, py - 4.5f * bs, 9.0f * bs, 9.0f * bs);
        g.setColour (face);
        g.fillEllipse (px - 2.0f * bs, py - 2.0f * bs, 4.0f * bs, 4.0f * bs);

        // Numeros de escala ARRIBA de todo (las agujas nunca los tapan)
        g.setFont (juce::Font (juce::jmax (7.5f, 15.0f * fs)).boldened()); // v0.70
        for (float m : marks)
        {
            const float a = angleFor (m);
            const float s = std::sin (a), c = std::cos (a);
            const float lr = R + 18.0f;
            g.setColour (m >= 0.0f ? red : ink);
            g.drawText (juce::String ((int) m),
                        juce::Rectangle<float> (px + lr * s - 17.0f, py - lr * c - 8.5f, 34.0f, 17.0f),
                        juce::Justification::centred, false);
        }

        // Nombre del canal
        g.setColour (ink);
        g.setFont (20.0f * fs); // v0.70
        g.drawText (name, juce::Rectangle<float> (r.getCentreX() - 40.0f, py - R * 0.40f, 80.0f, 24.0f),
                    juce::Justification::centred, false);

        // v0.51: trim del canal bajo el nombre (solo si != 0)
        if (std::abs (trimDb) > 0.01f)
        {
            g.setColour (holdCol);
            g.setFont (11.0f * fs); // v0.70
            const juce::String tt = (trimDb >= 0.0f ? juce::String ("+") : juce::String ())
                                  + juce::String (trimDb, 1) + " dB";
            g.drawText (tt, juce::Rectangle<float> (r.getCentreX() - 40.0f, py - R * 0.40f + 23.0f, 80.0f, 14.0f),
                        juce::Justification::centred, false);
        }

        // v0.64: lecturas digitales mapeadas como VUMT: RETENIDO
        // (maximo con Display hold; queda clavado en loops) a la
        // IZQUIERDA, blanco y ROJO si supera 0.000 VU (es el unico
        // numero que se pone rojo), y PICO de la senal en dBFS a la
        // derecha (v0.66: seguidor de pico con release propio; en
        // rafagas marca -15.0 como VUMT), siempre blanco.
        // Sin sufijo de unidad, como en VUMT. Nada centrado: la
        // aguja/pivote no tapa ningun numero.
        if (showHold)
        {
            const juce::String htxt = dispDb <= -99.0f ? juce::String ("-inf") : juce::String (dispDb, 1); // v0.65: -inf en silencio, como VUMT
            g.setColour (dispDb > 0.0f ? red : ink);
            g.setFont (juce::Font (juce::jmax (10.0f, 15.0f * fs)).boldened()); // v0.70
            g.drawText (htxt, juce::Rectangle<float> (r.getX() + 8.0f, r.getBottom() - 23.0f, 98.0f, 17.0f),
                        juce::Justification::centredLeft, false);
        }

        {
            const juce::String txt = textDb <= -99.0f ? juce::String ("-inf") : juce::String (textDb, 1); // v0.65
            g.setColour (ink);
            g.setFont (juce::Font (juce::jmax (10.0f, 15.0f * fs)).boldened()); // v0.70
            g.drawText (txt, juce::Rectangle<float> (r.getRight() - 106.0f, r.getBottom() - 23.0f, 98.0f, 17.0f),
                        juce::Justification::centredRight, false);
        }

        // v0.68: indicador Peak/Clip del modulo en la esquina superior
        // derecha (cuadrado como en VUMT): naranja = peak, rojo = clip
        {
            const juce::Rectangle<float> sq (r.getRight() - 17.0f, r.getY() + 6.0f, 9.0f, 9.0f); // v0.71: mas chico, como VUMT
            g.setColour (clipOn ? juce::Colour (0xffff2020) // v0.70: rojo puro, sin borde/sombra
                                : pkOn ? juce::Colour (0xffffa61e)
                                       : juce::Colour (0xff3a3a3a));
            g.fillEllipse (sq); // v0.69: circular
            if (! clipOn && ! pkOn)
            {
                g.setColour (VizUi::dim());
                g.drawEllipse (sq, 1.0f);
            }
        }
    }

    // v0.51: arrastre de trim en curso (hilo de UI)
    int   dragChannel = -1;
    int   pendingResetCh = -1; // v0.71: clic en numero en curso (se dispara en mouseUp)
    int   pendingResetX = 0, pendingResetY = 0;
    int   dragStartY = 0;
    float dragStartTrim = 0.0f;

    // v0.57: estado de los LEDs Peak/Clip (hilo de UI, solo visualizacion)
    // v0.68: Peak/Clip por modulo (L/R/M/S), ya no globales
    bool        peakLed[4] { false, false, false, false };
    bool        clipLed[4] { false, false, false, false };
    bool        clipLatched[4] { false, false, false, false }; // latch de clip-hold inf por canal
    juce::int64 clipUntilMs[4] { 0, 0, 0, 0 };
};

// ---------------------------------------------------------------------------
// SPECTROGRAM: historial de espectros (columnas = tiempo, eje Y log 20 Hz-20 kHz).
// Lee las columnas del Spectrogram del procesador bajo su lock y genera una
// imagen a ~10 Hz.
class SpectrogramPanel : public VizPanelBase
{
public:
    explicit SpectrogramPanel (SpectrumProcessor& p) : VizPanelBase (p, "Spectrogram", 10) {}

    void timerCallback() override
    {
        if (! isVisible()) return;
        rebuild();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (bg());
        paintTitle (g);

        const auto plot = plotRect();
        if (img.isValid())
            g.drawImage (img, plot.getX(), plot.getY(), plot.getWidth(), plot.getHeight(),
                         0, 0, img.getWidth(), img.getHeight());

        // Rejilla gris (frecuencias y tiempo)
        const float x0 = (float) plot.getX(), y0 = (float) plot.getY();
        const float w = (float) plot.getWidth(), h = (float) plot.getHeight();
        const float freqs[] = { 20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f };
        const char* fl[] = { "20", "50", "100", "200", "500", "1k", "2k", "5k", "10k", "20k" };
        g.setFont (11.0f);
        for (int i = 0; i < 10; ++i)
        {
            const float y = y0 + (1.0f - std::log (freqs[i] / 20.0f) / std::log (1000.0f)) * h;
            g.setColour (gridCol());
            g.drawHorizontalLine ((int) y, x0, x0 + w);
            g.setColour (VizUi::text());
            g.drawText (fl[i], juce::Rectangle<float> (x0 - 48.0f, y - 7.0f, 42.0f, 14.0f), juce::Justification::right, false);
        }

        const double dur = durationSec;
        if (dur > 0.0)
        {
            for (int s = 0; s <= (int) dur; s += 10)
            {
                const float x = x0 + w - (float) (s / dur) * w;
                g.setColour (gridCol());
                g.drawVerticalLine ((int) x, y0, y0 + h);
                g.setColour (VizUi::text());
                g.drawText (juce::String (s), juce::Rectangle<float> (x - 20.0f, y0 + h + 4.0f, 40.0f, 14.0f),
                            juce::Justification::centred, false);
            }
        }
        g.setColour (gridCol());
        g.drawRect (x0, y0, w, h, 1.0f);
        g.setColour (VizUi::dim());
        g.drawText ("Seconds", juce::Rectangle<float> (x0, y0 + h + 4.0f, w, 14.0f), juce::Justification::centred, false);

        // DEBUG: contadores del espectrograma (bloques descartados por lock).
        {
            const unsigned ov = proc.specOverflow.load (std::memory_order_relaxed);
            const unsigned long long in = proc.specIn.load (std::memory_order_relaxed);
            const unsigned long long done = proc.specDone.load (std::memory_order_relaxed);
            g.setColour (ov == 0 ? juce::Colours::yellow : juce::Colours::red);
            g.drawText (juce::String::formatted ("DEBUG perdidas %u (%s) | entrada %llu | procesadas %llu | duracion %.1f s",
                                                 ov, ov == 0 ? "OK" : "HAY PERDIDAS", in, done, durationSec),
                        juce::Rectangle<float> (x0 + 6.0f, y0 + 4.0f, w - 12.0f, 14.0f),
                        juce::Justification::left, false);
        }
    }

private:
    juce::Image img;
    double durationSec = 0.0;

    juce::Rectangle<int> plotRect() const
    {
        return getLocalBounds().withTrimmedTop (30).withTrimmedLeft (56).withTrimmedRight (14).withTrimmedBottom (26);
    }

    // Azul (silencio) -> cian -> verde -> amarillo -> rojo (mapa "jet").
    static juce::Colour jet (float t)
    {
        t = juce::jlimit (0.0f, 1.0f, t);
        const float r = juce::jlimit (0.0f, 1.0f, 1.5f - std::abs (4.0f * t - 3.0f));
        const float gg = juce::jlimit (0.0f, 1.0f, 1.5f - std::abs (4.0f * t - 2.0f));
        const float b = juce::jlimit (0.0f, 1.0f, 1.5f - std::abs (4.0f * t - 1.0f));
        return juce::Colour::fromFloatRGBA (r, gg, b, 1.0f);
    }

    void rebuild()
    {
        const auto plot = plotRect();
        const int w = plot.getWidth(), h = plot.getHeight();
        if (w < 4 || h < 4) return;
        if (! img.isValid() || img.getWidth() != w || img.getHeight() != h)
            img = juce::Image (juce::Image::ARGB, w, h, true);

        // Lock del espectrograma: el hilo de consumo escribe bajo el mismo lock.
        std::lock_guard<std::mutex> lock (proc.getSpectrogramLock());
        auto& sp = proc.getSpectrogram();

        const int cols = sp.getNumColumns(), bins = sp.getNumBins();
        const double sr = sp.getSampleRate(), fft = (double) sp.getFftSize();
        durationSec = cols * sp.getHopSeconds();

        juce::Image::BitmapData bd (img, juce::Image::BitmapData::writeOnly);
        if (cols <= 0 || bins <= 0 || sr <= 0.0)
        {
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                    bd.setPixelColour (x, y, jet (0.0f));
            return;
        }

        // Eje Y (log, 20 Hz - 20 kHz): cada fila interpola linealmente entre los
        // dos bins que la rodean, en vez de tomar uno solo (en graves varias
        // filas caian en el mismo bin y se veian bloques).
        std::vector<int>   rowLo ((size_t) h), rowHi ((size_t) h);
        std::vector<float> rowFr ((size_t) h);
        for (int y = 0; y < h; ++y)
        {
            const double f = 20.0 * std::pow (1000.0, 1.0 - (y + 0.5) / (double) h);
            const double pos = f * fft / sr;
            const int lo = juce::jlimit (0, bins - 1, (int) std::floor (pos));
            rowLo[(size_t) y] = lo;
            rowHi[(size_t) y] = juce::jmin (bins - 1, lo + 1);
            rowFr[(size_t) y] = (float) juce::jlimit (0.0, 1.0, pos - lo);
        }

        // Eje X (tiempo): cada pixel cubre el rango de columnas que le toca.
        // Se toma el MAXIMO en dB de todas ellas, asi ninguna columna queda
        // fuera del dibujo (antes se tomaba una de cada varias y se perdian).
        std::vector<float> acc ((size_t) h);
        for (int x = 0; x < w; ++x)
        {
            const int c0 = (int) ((long long) x * cols / w);
            const int c1 = juce::jlimit (c0 + 1, cols, (int) ((long long) (x + 1) * cols / w));
            std::fill (acc.begin(), acc.end(), -200.0f);
            for (int c = c0; c < c1; ++c)
            {
                const auto& col = sp.getColumn (c);
                if ((int) col.size() < bins) continue;
                for (int y = 0; y < h; ++y)
                {
                    const size_t y0 = (size_t) y;
                    const float a = col[(size_t) rowLo[y0]], b = col[(size_t) rowHi[y0]];
                    const float v = a + (b - a) * rowFr[y0];
                    if (v > acc[y0]) acc[y0] = v;
                }
            }
            for (int y = 0; y < h; ++y)
                bd.setPixelColour (x, y, jet ((acc[(size_t) y] + 90.0f) / 90.0f));
        }
    }
};
