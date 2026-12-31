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

enum class VizTab { meter = 0, phase = 1, vu = 2, spectrum = 3, spectrogram = 4, stereo = 5 };

namespace VizUi
{
    // Modo oscuro: tono de la captura de referencia (#1F1E1E) + rejilla gris.
    inline juce::Colour darkBg()       { return juce::Colour (0xff1f1e1e); }
    inline juce::Colour darkTop()      { return juce::Colour (0xff1f1e1e); }
    inline juce::Colour grid()         { return juce::Colour (0xff4d4d4d); }
    inline juce::Colour gridSoft()     { return juce::Colour (0xff484848); }
    inline juce::Colour text()         { return juce::Colour (0xffc2ccd2); }
    inline juce::Colour dim()          { return juce::Colour (0xff8a959c); }
    inline juce::Colour accent()       { return juce::Colour (0xffeea63a); }
    // Selector de acento del engranaje (uiAccent 0..5): 0 = cian actual del
    // analizador. La aguja del VU no usa esto: sigue con su tinta neutra.
    inline juce::Colour accentForIndex (int idx)
    {
        switch (juce::jlimit (0, 5, idx))
        {
            case 1: return juce::Colour (0xff00f2ff);
            case 2: return juce::Colour (0xffffffff);
            case 3: return juce::Colour (0xffff2040);
            case 4: return juce::Colour (0xffa64dff);
            case 5: return juce::Colour (0xffffb000);
            default: return juce::Colour (0xff00e8ff);
        }
    }
    inline juce::Colour blue()         { return juce::Colour (0xff1f8fd6); }
    inline juce::Colour cream()        { return juce::Colour (0xffcfc0a2); }
    inline juce::String fmt (float v)  { return v <= -99.0f ? juce::String ("--") : juce::String (v, 1); }
    // v0.84 fix mojibake: String(const char*) trata los bytes como ASCII y un
    // literal UTF-8 (o \u00b7) se rompe (Â·). Todo literal con caracteres
    // fuera de ASCII va por aca (CharPointer_UTF8) o como String + literal.
    inline juce::String u8 (const char* text) { return juce::String (juce::CharPointer_UTF8 (text)); }
}

// Barra de pestanas de visualizacion (tema oscuro unico).
class VizTabBar : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr int kCount = 6;
    std::function<void (VizTab)> onSelect;
    std::function<void (bool)> onCollapseToggle; // v0.84: persistir estado minimizado

    static juce::Rectangle<int> tabRect (int i)    { return { i * 32, 0, 32, 26 }; } // v0.84: sin huecos entre modulos
    static juce::Rectangle<int> arrowRect()        { return { kCount * 32, 0, 26, 26 }; } // v0.84: minimizar junto al ultimo modulo, unido
    static int preferredWidth()                    { return kCount * 32 + 26; }

    void setShownState (const std::array<bool, 6>& s) { shown = s; repaint(); } // v0.69: multi-modulo

    void setNamesEnabled (bool v) { namesEnabled = v; } // v0.84: sin tooltips con mas de un modulo

    void setCollapsed (bool c) { collapsed = c; repaint(); } // v0.84
    bool isCollapsed() const { return collapsed; }

    void paint (juce::Graphics& g) override
    {
        const juce::Colour ink = juce::Colour (0xff9a9a9a);
        const auto cellPath = [] (juce::Rectangle<float> r, float c)
        {
            juce::Path p;
            p.startNewSubPath (r.getX() + c, r.getY());
            p.lineTo (r.getRight() - c, r.getY());
            p.lineTo (r.getRight(), r.getY() + c);
            p.lineTo (r.getRight(), r.getBottom() - c);
            p.lineTo (r.getRight() - c, r.getBottom());
            p.lineTo (r.getX() + c, r.getBottom());
            p.lineTo (r.getX(), r.getBottom() - c);
            p.lineTo (r.getX(), r.getY() + c);
            p.closeSubPath();
            return p;
        };

        if (! collapsed)
        {
            for (int i = 0; i < kCount; ++i)
            {
                const auto r = tabRect (i).toFloat();
                const bool on = shown[i]; // v0.69: multi-modulo
                const auto path = cellPath (r, 6.0f); // bordes recortados, celdas pegadas sin huecos
                if (on)
                {
                    g.setColour (juce::Colour (0xff3a3020));
                    g.fillPath (path);
                    g.setColour (VizUi::accent());
                    g.strokePath (path, juce::PathStrokeType (1.2f));
                }
                else
                {
                    g.setColour (juce::Colour (0xff232323));
                    g.fillPath (path);
                    g.setColour (juce::Colour (0xff3d3d3d));
                    g.strokePath (path, juce::PathStrokeType (1.0f));
                }
                drawIcon (g, i, r.reduced (6.0f), on ? VizUi::accent() : ink);
            }
        }

        // v0.84: flecha de minimizar junto al ultimo modulo (misma fila,
        // sin agregar alto). Arriba = minimizar, abajo = restaurar.
        const auto ar = arrowRect().toFloat();
        const auto apath = cellPath (ar, 6.0f);
        g.setColour (juce::Colour (0xff232323));
        g.fillPath (apath);
        g.setColour (juce::Colour (0xff3d3d3d));
        g.strokePath (apath, juce::PathStrokeType (1.0f));

        const float cx = ar.getCentreX(), cy = ar.getCentreY();
        juce::Path tri;
        if (collapsed) { tri.startNewSubPath (cx - 5.0f, cy - 3.0f); tri.lineTo (cx + 5.0f, cy - 3.0f); tri.lineTo (cx, cy + 4.0f); }
        else           { tri.startNewSubPath (cx - 5.0f, cy + 3.0f); tri.lineTo (cx + 5.0f, cy + 3.0f); tri.lineTo (cx, cy - 4.0f); }
        tri.closeSubPath();
        g.setColour (ink);
        g.fillPath (tri);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        setTooltip (tooltipFor (e.x, e.y));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (arrowRect().contains (e.x, e.y)) // v0.84: minimizar/restaurar
        {
            collapsed = ! collapsed;
            repaint();
            if (onCollapseToggle) onCollapseToggle (collapsed);
            return;
        }
        if (collapsed)
            return;
        for (int i = 0; i < kCount; ++i)
            if (tabRect (i).contains (e.x, e.y))
            {
                if (onSelect) onSelect ((VizTab) i);
                return;
            }
    }

private:
    std::array<bool, 6> shown { false, false, false, true, false, false }; // v0.69: modulos visibles
    bool namesEnabled = true; // v0.84
    bool collapsed = false; // v0.84: selector minimizado (solo la flecha)

    juce::String tooltipFor (int x, int y) const
    {
        if (arrowRect().contains (x, y)) // v0.84: siempre, aun con nombres desactivados
            return collapsed ? "Mostrar selector de modulos" : "Minimizar selector de modulos";
        if (! namesEnabled) return {}; // v0.84: sin nombres con mas de un modulo visible
        static const char* names[kCount] = { "Meter", "Phase Scope", "VU Meter",
                                             "Spectrum Analyzer", "Spectrogram", "Stereo Image" };
        for (int i = 0; i < kCount; ++i)
            if (tabRect (i).contains (x, y)) return names[i];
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
            case 4: // Stereo Image: barras L/R desde el centro
            {
                const float cxI = r.getCentreX();
                g.drawLine (cxI, r.getY() + 1.0f, cxI, r.getBottom() - 1.0f, 1.2f);
                g.fillRect (cxI - r.getWidth() * 0.34f, r.getY() + r.getHeight() * 0.30f, r.getWidth() * 0.34f, r.getHeight() * 0.18f);
                g.fillRect (cxI, r.getY() + r.getHeight() * 0.56f, r.getWidth() * 0.26f, r.getHeight() * 0.18f);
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
        timerHzValue = hz;
        startTimerHz (hz);
    }
    ~VizPanelBase() override { stopTimer(); }


protected:
    juce::Colour bg() const       { return VizUi::darkBg(); }
    juce::Colour gridCol() const  { return VizUi::grid(); }
    juce::Colour gridSoft() const { return VizUi::gridSoft(); }

    void paintTitle (juce::Graphics& g) const
    {
        if (hideTitle) return; // v0.84: sin titulo con mas de un modulo visible
        g.setColour (VizUi::text());
        g.setFont (14.0f);
        g.drawText (title, juce::Rectangle<float> (0.0f, 6.0f, (float) getWidth(), 18.0f),
                    juce::Justification::centred, false);
    }

    SpectrumProcessor& proc;
    juce::String title;
    bool hideTitle = false; // v0.84: lo pone el editor segun modVisible
    int timerHzValue = 30; // tier B: frecuencia para parar/arrancar el timer
public:
    void setHideTitle (bool v) { hideTitle = v; }
    void setPanelTimerActive (bool active) { if (active) startTimerHz (timerHzValue); else stopTimer(); } // tier B
protected:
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

        // v0.78: LUFS completo — integrado, LRA, maximos M/S con tiempo,
        // true-peak/conteos, target con ganancia y TP predichos, por canal.
        const float pkL = proc.vizPeakL.load(), pkR = proc.vizPeakR.load();
        const float pkMax = juce::jmax (pkL, pkR);
        const float rms = proc.vizRmsDb.load();
        const float lufsI = proc.meterLufsIntegrated.load();
        const float lra = proc.meterLra.load();
        const float lufsS = proc.meterLufsShort.load();
        const float lufsM = proc.meterLufs.load();
        const float tpDb = proc.measTruePeakDb.load();
        const float target = proc.uiFloat (ParamIDs::loudnessTargetLufs);
        const float ceiling = proc.uiFloat (ParamIDs::loudnessTruePeakCeiling);
        const bool haveI = lufsI > -70.0f && lufsI < 10.0f;
        const bool refBMode = proc.uiChoice (ParamIDs::loudnessTargetPreset) == 5; // v0.84: target/techo siguen a B en vivo
        const float gainToTarget = haveI ? target - lufsI : 0.0f;
        const float predTp = tpDb > -119.0f ? tpDb + gainToTarget : -120.0f;

        auto fmtTime = [] (double sec)
        {
            const int t = juce::jmax (0, int (std::lround (sec)));
            return juce::String::formatted ("%d:%02d", t / 60, t % 60);
        };
        auto fmtLUFS = [] (float v) { return v <= -70.0f ? juce::String ("--") : juce::String (v, 1); };

        // v0.84 (auditoria): tier compacto. Con <300 px de ancho o <180 de
        // alto las 6 cajas de medicion se cortaban fuera del panel; en su
        // lugar: barras L/R + LUFS integrado grande + target. Solo dibujo.
        if (getWidth() < 300 || getHeight() < 180)
        {
            // v0.84 widgets: micro tier (<110 px): A (mezcla) y B (referencia)
            // como numeros grandes estilo foto ("A: -4.3 LUFS", con LUFS en
            // letras chicas), uno al lado del otro. Con alto para dos filas,
            // la segunda lleva picos L/R + LUFS-S + TP (y techo B en Ref B).
            if (getHeight() < 110)
            {
                const juce::Colour mRed (0xffd23a3a);
                auto mBody = getLocalBounds().withTrimmedTop (hideTitle ? 4 : 24).reduced (8, 3);
                const float bh = (float) mBody.getHeight();
                if (bh >= 12.0f)
                {
                    const float refLufs = proc.referenceIntegratedLufsLive();
                    const bool haveRef = refLufs > -70.0f && refLufs < 10.0f;
                    const bool haveMix = lufsI > -70.0f;
                    const bool twoRows = bh >= 44.0f;
                    const float headH = twoRows ? bh * 0.58f : bh;
                    const float mx = (float) mBody.getX();
                    const float bodyW = (float) mBody.getWidth();
                    const bool wide = bodyW >= 260.0f;
                    const float valFs = juce::jlimit (15.0f, 30.0f, headH * 0.66f);

                    // "X: valor LUFS" centrado en su columna; si no entra, la
                    // fuente se achica proporcional hasta que entre.
                    auto drawValue = [&] (float colX, float colW, const char* letter, bool have, float v, float fsIn)
                    {
                        const juce::String letTxt = juce::String (letter) + ":";
                        const juce::String valTxt = have ? juce::String (v, 1) : juce::String ("--");
                        float fs = fsIn;
                        auto fLet = juce::Font (juce::jlimit (9.0f, 13.0f, fs * 0.45f)).boldened();
                        auto fVal = juce::Font (fs).boldened();
                        auto fUnit = juce::Font (juce::jlimit (7.5f, 11.0f, fs * 0.38f));
                        float wLet = (float) fLet.getStringWidth (letTxt);
                        float wVal = (float) fVal.getStringWidth (valTxt);
                        float wUnit = (float) fUnit.getStringWidth ("LUFS");
                        float total = wLet + 3.0f + wVal + 4.0f + wUnit;
                        if (total > colW && total > 0.0f)
                        {
                            const float k = colW / total;
                            fs *= k;
                            fLet = juce::Font (juce::jmax (7.5f, fs * 0.45f)).boldened();
                            fVal = juce::Font (juce::jmax (8.0f, fs)).boldened();
                            fUnit = juce::Font (juce::jmax (7.0f, fs * 0.38f));
                            wLet = (float) fLet.getStringWidth (letTxt);
                            wVal = (float) fVal.getStringWidth (valTxt);
                            wUnit = (float) fUnit.getStringWidth ("LUFS");
                            total = wLet + 3.0f + wVal + 4.0f + wUnit;
                        }
                        float x = colX + juce::jmax (0.0f, (colW - total) * 0.5f);
                        const juce::Rectangle<float> row (0.0f, (float) mBody.getY(), 0.0f, headH);
                        g.setColour (VizUi::dim());
                        g.setFont (fLet);
                        g.drawText (letTxt, juce::Rectangle<float> (x, row.getY(), wLet + 2.0f, headH), juce::Justification::centredLeft, false);
                        x += wLet + 3.0f;
                        g.setColour (have ? VizUi::accent() : VizUi::dim());
                        g.setFont (fVal);
                        g.drawText (valTxt, juce::Rectangle<float> (x, row.getY(), wVal + 2.0f, headH), juce::Justification::centredLeft, false);
                        x += wVal + 4.0f;
                        g.setColour (VizUi::dim());
                        g.setFont (fUnit);
                        g.drawText ("LUFS", juce::Rectangle<float> (x, row.getY(), wUnit + 2.0f, headH), juce::Justification::centredLeft, false);
                    };

                    const float colAW = wide ? bodyW * 0.5f : bodyW * 0.58f;
                    drawValue (mx, colAW, "A", haveMix, lufsI, valFs);
                    drawValue (mx + colAW, bodyW - colAW, "B", haveRef, refLufs, wide ? valFs : valFs * 0.7f);
                    if (wide && headH >= 20.0f)
                    {
                        g.setColour (juce::Colour (0xff2c2c2c));
                        g.drawVerticalLine (int (mx + colAW), (float) mBody.getY() + 4.0f, (float) mBody.getY() + headH - 4.0f);
                    }

                    if (twoRows)
                    {
                        const float rowY = (float) mBody.getY() + headH + 2.0f;
                        g.setColour (tpDb > ceiling ? mRed : VizUi::dim());
                        g.setFont (10.0f);
                        juce::String line = "L " + VizUi::fmt (pkL) + "  \u00b7  R " + VizUi::fmt (pkR)
                                          + "  \u00b7  S " + fmtLUFS (lufsS)
                                          + "  \u00b7  TP " + VizUi::fmt (tpDb);
                        line += refBMode ? VizUi::u8 ("  \u00b7  techo B ") + juce::String (ceiling, 1)
                                         : VizUi::u8 ("  \u00b7  target ") + juce::String (target, 1);
                        g.drawText (line,
                                    juce::Rectangle<float> (mx, rowY, bodyW,
                                                            juce::jmax (0.0f, (float) mBody.getBottom() - rowY)),
                                    juce::Justification::centredLeft, false);
                    }
                }
                return;
            }

            auto body = getLocalBounds().withTrimmedTop (hideTitle ? 8 : 30).reduced (10, 6);
            const float topT = (float) body.getY() + 4.0f;
            const float botT = (float) body.getBottom() - 18.0f;
            auto yOfT = [topT, botT] (float db) { return topT + (botT - topT) * juce::jlimit (0.0f, 1.0f, -db / 50.0f); };
            const float bx0 = (float) body.getX() + 2.0f;
            const float pkv[2] = { pkL, pkR };
            for (int k = 0; k < 2; ++k)
            {
                const float bx = bx0 + float (k) * 26.0f;
                g.setColour (gridSoft());
                g.fillRect (bx, topT, 20.0f, juce::jmax (0.0f, botT - topT));
                g.setColour (pkv[k] > 0.0f ? juce::Colour (0xffd23a3a) : juce::Colour (0xff299cd3));
                g.fillRect (bx, yOfT (pkv[k]), 20.0f, juce::jmax (0.0f, botT - yOfT (pkv[k])));
                g.setColour (VizUi::dim());
                g.setFont (9.0f);
                g.drawText (k == 0 ? "L" : "R", juce::Rectangle<float> (bx, botT + 2.0f, 20.0f, 12.0f), juce::Justification::centred, false);
            }
            const float tx = bx0 + 60.0f;
            const float tw = juce::jmax (0.0f, (float) body.getRight() - tx);
            g.setColour (VizUi::dim());
            g.setFont (9.5f);
            g.drawText ("LUFS INTEGRADO", juce::Rectangle<float> (tx, topT, tw, 12.0f), juce::Justification::centredLeft, false);
            g.setColour (VizUi::accent());
            g.setFont (juce::jlimit (14.0f, 24.0f, (botT - topT) * 0.30f));
            g.drawText (fmtLUFS (lufsI), juce::Rectangle<float> (tx, topT + 12.0f, tw, juce::jmax (14.0f, (botT - topT) * 0.40f)),
                        juce::Justification::centredLeft, false);
            g.setColour (VizUi::dim());
            g.setFont (10.0f);
            g.drawText (refBMode ? "target Ref B " + juce::String (target, 1) + " LUFS · TP " + VizUi::fmt (tpDb) + " · techo B " + juce::String (ceiling, 1)
                                 : "target " + juce::String (target, 1) + " LUFS · TP " + VizUi::fmt (tpDb) + " dBTP",
                        juce::Rectangle<float> (tx, botT - 14.0f, tw, 13.0f), juce::Justification::centredLeft, false);
            return;
        }


        const auto area = getLocalBounds().withTrimmedTop (30).reduced (14, 8);
        const float bottomTextH = 34.0f;
        auto body = area.withTrimmedBottom (bottomTextH);
        auto bars = body.removeFromLeft (juce::jmin (150.0f, body.getWidth() * 0.30f));

        const float top = (float) bars.getY() + 22.0f;
        const float bot = (float) bars.getBottom() - 22.0f;
        auto yOf = [top, bot] (float db) { return top + (bot - top) * juce::jlimit (0.0f, 1.0f, -db / 50.0f); };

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

        const float barX[2] = { (float) bars.getX() + 6.0f, (float) bars.getX() + 34.0f };
        const float pk[2] = { pkL, pkR };
        const juce::Colour overRed (0xffd23a3a);
        for (int k = 0; k < 2; ++k)
        {
            const bool over = pk[k] > 0.0f;
            g.setColour (gridSoft());
            g.fillRect (barX[k], top, 22.0f, bot - top);
            const float yLevel = yOf (pk[k]);
            const float yZone = yOf (-12.0f);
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

        // Cajas de medicion (2 columnas x 3 filas).
        struct Box { juce::String label; juce::String value; juce::String sub; bool warn; };
        const Box boxes[6] = {
            { "LUFS INTEGRADO", fmtLUFS (lufsI),
              (lra > 0.01f ? juce::String ("LRA ") + VizUi::fmt (lra) + " LU" : juce::String ("LRA --"))
                  + " \u00b7 DR " + (proc.vizDrDb.load() > -99.0f ? VizUi::fmt (proc.vizDrDb.load()) : juce::String ("--")), false },
            { "CORTO PLAZO (3 s)", fmtLUFS (lufsS),
              "max " + fmtLUFS (proc.lufsShortMax.load()) + " @" + fmtTime (proc.lufsShortMaxSec.load()), false },
            { "MOMENTANEO (400 ms)", fmtLUFS (lufsM),
              "max " + fmtLUFS (proc.lufsMomentaryMax.load()) + " @" + fmtTime (proc.lufsMomentaryMaxSec.load()), false },
            { "TRUE PEAK MAX", VizUi::fmt (tpDb) + " dBTP",
              refBMode ? "techo Ref B " + juce::String (ceiling, 1) + " \u00b7 sobre: " + juce::String (proc.measTruePeakOverCeiling.load())
                       : "sobre techo (" + juce::String (ceiling, 1) + "): " + juce::String (proc.measTruePeakOverCeiling.load()), tpDb > ceiling },
            { refBMode ? juce::String ("TARGET ") + "\u00b7 REF B" : juce::String ("TARGET"), juce::String (target, 1) + " LUFS",
              haveI ? juce::String ("ganancia ") + (gainToTarget >= 0 ? "+" : "") + juce::String (gainToTarget, 1) + " dB" : juce::String ("sin medicion"), false },
            { "TP AL NORMALIZAR", predTp <= -119.0f ? juce::String ("--") : juce::String (predTp, 1) + " dBTP",
              refBMode ? juce::String ("techo Ref B ") + juce::String (ceiling, 1) + " dBTP"
                       : (predTp <= -119.0f ? juce::String ("--") : juce::String ("techo ") + juce::String (ceiling, 1) + " dBTP"), predTp > ceiling },
        };
        const float gap = 8.0f;
        const float boxW = juce::jmax (90.0f, (body.getWidth() - gap) * 0.5f);
        const float boxH = juce::jlimit (30.0f, 56.0f, (body.getHeight() - gap * 2.0f) / 3.0f);
        const float x0 = body.getX() + gap;
        const float y0 = body.getCentreY() - (boxH * 3.0f + gap * 2.0f) * 0.5f;
        for (int i = 0; i < 6; ++i)
        {
            const float bx = x0 + float (i % 2) * (boxW + gap);
            const float by = y0 + float (i / 2) * (boxH + gap);
            const juce::Rectangle<float> box (bx, by, boxW, boxH);
            g.setColour (juce::Colour (0xff2a2a2a));
            g.fillRoundedRectangle (box, 4.0f);
            if (boxes[i].warn)
            {
                g.setColour (overRed);
                g.drawRoundedRectangle (box.reduced (0.5f), 4.0f, 1.2f);
            }
            g.setColour (VizUi::dim());
            g.setFont (9.5f);
            g.drawText (boxes[i].label, box.withTrimmedTop (3.0f).withHeight (12.0f), juce::Justification::centred, false);
            g.setColour (boxes[i].warn ? overRed : VizUi::accent());
            g.setFont (juce::jlimit (13.0f, 19.0f, boxH * 0.42f));
            g.drawText (boxes[i].value, box.withTrimmedTop (15.0f).withHeight (boxH * 0.45f), juce::Justification::centred, false);
            if (boxH > 40.0f)
            {
                g.setColour (VizUi::dim());
                g.setFont (9.5f);
                g.drawText (boxes[i].sub, box.withTrimmedBottom (3.0f).withHeight (12.0f).withY (box.getBottom() - 15.0f),
                            juce::Justification::centred, false);
            }
        }

        // Pie: tiempo de medicion, LUFS/crest por canal y conteos TP.
        auto foot = area.withY (area.getBottom() - bottomTextH); // no const: removeFromTop muta
        g.setColour (VizUi::dim());
        g.setFont (10.5f);
        const float crL = proc.measCrestDbL.load(), crR = proc.measCrestDbR.load();
        g.drawText ("t " + fmtTime (proc.loudnessElapsedSec.load())
                    + "  \u00b7  LUFS L " + fmtLUFS (proc.meterLufsL.load())
                    + " (crest " + VizUi::fmt (crL) + ")"
                    + "  \u00b7  R " + fmtLUFS (proc.meterLufsR.load())
                    + " (crest " + VizUi::fmt (crR) + ")"
                    + "  \u00b7  RMS " + VizUi::fmt (rms) + " dBFS  \u00b7  peak " + VizUi::fmt (pkMax),
                    foot.removeFromTop (16), juce::Justification::centred, false);
        g.drawText (VizUi::u8 ("Doble clic = reiniciar medicion LUFS  \u00b7  TP > techo: ")
                    + juce::String (proc.measTruePeakOverCeiling.load())
                    + "  \u00b7  TP > 0 dBTP: " + juce::String (proc.measTruePeakOver0.load()),
                    foot, juce::Justification::centred, false);
    }

    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        proc.resetLoudnessMeasurement();
        repaint();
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

        // v0.84 widgets: panel bajo/angosto -> correlacion numerica
        // protagonista + barra, mini-rombo y checker en una linea.
        if (getHeight() < 170 || getWidth() < 210)
        {
            paintWidget (g);
            return;
        }

        auto area = getLocalBounds().withTrimmedTop (30).reduced (14, 8);
        // v0.84 (auditoria): con modulos bajos el bloque inferior fijo de
        // 94 px dejaba el area negativa y todo se dibujaba cortado/encima.
        // Tiers: alto -> completo (corr+balance+checker); medio -> corr +
        // balance sin rotulos; bajo -> solo barra de correlacion.
        const int bottomH = getHeight() < 170 ? 30 : (getHeight() < 250 || getWidth() < 260) ? 62 : 94; // v0.78: + linea del Mono & Phase Checker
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
        g.setColour (VizUi::accentForIndex (int (proc.getUiSetting ("uiAccent", 0)))); // acento del engranaje
        g.fillRect (bx + bw * (corr + 1.0f) * 0.5f - 2.0f, y1 - 3.0f, 4.0f, 14.0f);
        g.setColour (VizUi::dim());
        g.setFont (10.0f);
        g.drawText ("-1", juce::Rectangle<float> (bx, y1 + 14.0f, 30.0f, 12.0f), juce::Justification::left, false);
        g.drawText ("0", juce::Rectangle<float> (bx + bw * 0.5f - 15.0f, y1 + 14.0f, 30.0f, 12.0f), juce::Justification::centred, false);
        g.drawText ("+1", juce::Rectangle<float> (bx + bw - 30.0f, y1 + 14.0f, 30.0f, 12.0f), juce::Justification::right, false);

        // Barra de balance (L .. R) a partir de los picos L/R.
        const float y2 = y1 + 34.0f; // v0.84: fuera del bloque tier (lo usa el checker)
        if (bottomH >= 62)
        {
        const float pl = std::pow (10.0f, proc.vizPeakL.load() / 20.0f);
        const float pr = std::pow (10.0f, proc.vizPeakR.load() / 20.0f);
        const float bal = (pl + pr > 1e-6f) ? juce::jlimit (-1.0f, 1.0f, (pr - pl) / (pr + pl)) : 0.0f;
        g.setColour (gridSoft());
        g.fillRect (bx, y2, bw, 8.0f);
        g.setColour (VizUi::blue());
        g.fillRect (bx + bw * (bal + 1.0f) * 0.5f - 2.0f, y2 - 3.0f, 4.0f, 14.0f);
        g.setColour (VizUi::dim());
        if (bottomH >= 94) // v0.84: en tiers bajos los rotulos L/C/R se cortaban
        {
            g.drawText ("L", juce::Rectangle<float> (bx, y2 + 14.0f, 30.0f, 12.0f), juce::Justification::left, false);
            g.drawText ("C", juce::Rectangle<float> (bx + bw * 0.5f - 15.0f, y2 + 14.0f, 30.0f, 12.0f), juce::Justification::centred, false);
            g.drawText ("R", juce::Rectangle<float> (bx + bw - 30.0f, y2 + 14.0f, 30.0f, 12.0f), juce::Justification::right, false);
        }
        } // v0.84: fin bloque balance (tier medio/alto)

        // v0.78: Mono & Phase Checker (estadisticas desde el ultimo reset).
        if (bottomH >= 94)
        {
            const float corrMin = proc.chkCorrMin.load (std::memory_order_relaxed);
            const double below0 = proc.chkBelowZeroSec.load (std::memory_order_relaxed);
            const float monoDrop = proc.chkMonoDropDb.load (std::memory_order_relaxed);
            const float sideRatio = proc.chkSideRatio.load (std::memory_order_relaxed);
            const bool bad = corrMin < 0.0f || below0 > 0.5 || monoDrop > 3.0f;
            const float y3 = y2 + 32.0f;
            g.setColour (bad ? juce::Colour (0xffffa61e) : VizUi::blue());
            g.setFont (10.5f);
            auto sgn = [] (float v) { return juce::String (v >= 0.0f ? "+" : "") + juce::String (v, 2); };
            g.drawText ("Checker: corr min " + sgn (corrMin)
                        + " \u00b7 <0: " + juce::String (below0, 1) + " s"
                        + " \u00b7 caida mono max " + juce::String (monoDrop, 1) + " dB"
                        + " \u00b7 side " + juce::String (int (sideRatio * 100.0f)) + "%",
                        juce::Rectangle<float> (bx, y3, bw, 13.0f), juce::Justification::centred, false);
            g.setColour (VizUi::dim());
            g.setFont (9.5f);
            g.drawText (bad ? VizUi::u8 ("REVISAR fase/mono \u00b7 clic = reiniciar chequeo")
                            : VizUi::u8 ("OK \u00b7 clic = reiniciar chequeo"),
                        juce::Rectangle<float> (bx, y3 + 13.0f, bw, 12.0f), juce::Justification::centred, false);
        }
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        proc.requestPhaseStatsReset();
        repaint();
    }

private:
    // v0.84 widgets: datos clave de Phase en poco espacio: numero de
    // correlacion grande (rojo si es negativa), su barra -1..+1, mini
    // rombo/cuadrado Lissajous a la izquierda y checker/balance en una
    // linea tenue (naranja si el checker marca REVISAR).
    void paintWidget (juce::Graphics& g)
    {
        const float corr = juce::jlimit (-1.0f, 1.0f, proc.vizCorr.load());
        const bool xyMode = proc.uiChoice (ParamIDs::phaseScopeDisplayMode) == 2;
        auto body = getLocalBounds().withTrimmedTop (hideTitle ? 6 : 26).reduced (8, 5).toFloat();
        if (body.getHeight() < 10.0f || body.getWidth() < 40.0f)
            return;

        const float diaSide = juce::jlimit (0.0f, juce::jmin (body.getHeight(), 130.0f), body.getWidth() * 0.34f);
        if (diaSide >= 24.0f)
        {
            const juce::Rectangle<float> dia (body.getX(), body.getCentreY() - diaSide * 0.5f, diaSide, diaSide);
            const float cx = dia.getCentreX(), cy = dia.getCentreY(), half = diaSide * 0.5f;
            juce::Path shape;
            if (xyMode)
                shape.addRectangle (dia);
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
            g.drawLine (cx, dia.getY(), cx, dia.getBottom(), 1.0f);
            g.drawLine (dia.getX(), cy, dia.getRight(), cy, 1.0f);
            g.saveState();
            g.reduceClipRegion (shape);
            g.drawImage (phaseImg, dia);
            g.restoreState();
        }

        auto tx = diaSide >= 24.0f ? body.withTrimmedLeft (diaSide + 10.0f) : body;
        const float th = tx.getHeight();
        const bool labelRow = th >= 56.0f;
        const float corrFs = juce::jlimit (16.0f, 54.0f, th * (labelRow ? 0.36f : 0.44f));
        const float valH = labelRow ? corrFs * 1.3f : juce::jmin (th, corrFs * 1.3f);
        // v0.84 fix: bloque centrado en el alto util (sin banda negra sobrante
        // anclada arriba/abajo); la cuenta ya excluye lo que no entra (barra,
        // rotulos -1/+1 y checker son condicionales, como al dibujar).
        float blockH = (labelRow ? 11.0f : 0.0f) + valH + 3.0f;
        const bool barFits = blockH + 14.0f <= th;
        if (barFits) blockH += 14.0f;
        const bool checkerFits = barFits && blockH + 13.0f <= th + 2.0f; // 2 px de tolerancia: el glifo (10 pt en rect 13) entra igual
        if (checkerFits) blockH += 13.0f;
        if (checkerFits && tx.getWidth() >= 170.0f && blockH + 12.0f <= th + 2.0f) blockH += 12.0f; // rotulos -1/+1 solo si no desplazan al checker
        const float yOff = juce::jmax (0.0f, (th - blockH) * 0.5f);
        const float valTop = tx.getY() + yOff + (labelRow ? 11.0f : 0.0f);

        if (labelRow)
        {
            g.setColour (VizUi::dim());
            g.setFont (9.0f);
            g.drawText ("CORRELACION", juce::Rectangle<float> (tx.getX(), tx.getY() + yOff, tx.getWidth(), 11.0f),
                        juce::Justification::left, false);
        }
        g.setColour (corr < 0.0f ? juce::Colour (0xffd23a3a) : VizUi::accentForIndex (int (proc.getUiSetting ("uiAccent", 0))));
        g.setFont (juce::Font (corrFs).boldened());
        g.drawText ((corr >= 0.0f ? juce::String ("+") : juce::String ()) + juce::String (corr, 2),
                    juce::Rectangle<float> (tx.getX(), valTop, tx.getWidth(), valH),
                    juce::Justification::centredLeft, false);

        // Barra de correlacion
        float curY = valTop + valH + 3.0f;
        const float bw = tx.getWidth(); // v0.84 fix: la barra usa todo el ancho util (sin franja negra a la derecha)
        if (curY + 14.0f <= tx.getBottom())
        {
            g.setColour (gridSoft());
            g.fillRect (tx.getX(), curY, bw, 8.0f);
            g.setColour (corr < 0.0f ? juce::Colour (0xffd23a3a) : VizUi::accentForIndex (int (proc.getUiSetting ("uiAccent", 0))));
            g.fillRect (tx.getX() + bw * (corr + 1.0f) * 0.5f - 2.0f, curY - 3.0f, 4.0f, 14.0f);
            curY += 14.0f;
            if (bw >= 170.0f && curY + 12.0f + 13.0f <= tx.getBottom() + 2.0f) // con checker incluido: si no, se lo come
            {
                g.setColour (VizUi::dim());
                g.setFont (9.0f);
                g.drawText ("-1", juce::Rectangle<float> (tx.getX(), curY, 24.0f, 11.0f), juce::Justification::left, false);
                g.drawText ("+1", juce::Rectangle<float> (tx.getX() + bw - 24.0f, curY, 24.0f, 11.0f), juce::Justification::right, false);
                curY += 12.0f;
            }
        }

        // Checker + balance en una linea (si entra)
        if (curY + 13.0f <= tx.getBottom() + 2.0f) // v0.84 fix: entra entero (sin recorte de glifos)
        {
            const float corrMin = proc.chkCorrMin.load (std::memory_order_relaxed);
            const double below0 = proc.chkBelowZeroSec.load (std::memory_order_relaxed);
            const float monoDrop = proc.chkMonoDropDb.load (std::memory_order_relaxed);
            const bool bad = corrMin < 0.0f || below0 > 0.5 || monoDrop > 3.0f;
            const float pl = std::pow (10.0f, proc.vizPeakL.load() / 20.0f);
            const float pr = std::pow (10.0f, proc.vizPeakR.load() / 20.0f);
            const float bal = (pl + pr > 1e-6f) ? juce::jlimit (-1.0f, 1.0f, (pr - pl) / (pr + pl)) : 0.0f;
            auto sgn = [] (float v) { return juce::String (v >= 0.0f ? "+" : "") + juce::String (v, 2); };
            g.setColour (bad ? juce::Colour (0xffffa61e) : VizUi::dim());
            g.setFont (10.0f);
            juce::String line = "min " + sgn (corrMin) + "  \u00b7  bal " + sgn (bal);
            if (tx.getWidth() >= 210.0f)
                line += VizUi::u8 ("  \u00b7  <0: ") + juce::String (below0, 1) + " s  \u00b7  mono -" + juce::String (monoDrop, 1) + " dB";
            g.drawText (line, juce::Rectangle<float> (tx.getX(), curY, tx.getWidth(), 13.0f),
                        juce::Justification::left, false);
        }
    }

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
        const juce::Colour base = VizUi::accentForIndex (int (proc.getUiSetting ("uiAccent", 0))); // Lissajous en acento (no es una aguja)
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
    explicit VuPanel (SpectrumProcessor& p) : VizPanelBase (p, "VU Meter", 60)
    {
        // v0.78: trims L/R/M/S + LINK persistidos (uiSettings de la sesion).
        for (int k = 0; k < 4; ++k)
        {
            const float t = float (double (proc.getUiSetting (juce::String ("vuTrim") + juce::String (k), 0.0)));
            proc.vizVuTrim[k].store (juce::jlimit (-24.0f, 24.0f, t), std::memory_order_relaxed);
        }
        proc.vizVuLink.store (bool (proc.getUiSetting ("vuLink", false)), std::memory_order_relaxed);
    }

    void timerCallback() override
    {
        if (! isVisible()) return; // v0.84 opt CPU: sin vista no hay LEDs que calcular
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
                if (isMinimized()) break; // v0.84: en minimizado no hay indicadores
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
                const bool nv = ! proc.vizVuLink.load (std::memory_order_relaxed);
                proc.vizVuLink.store (nv, std::memory_order_relaxed);
                proc.setUiSetting ("vuLink", nv); // v0.78: persistir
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

        if (isMinimized())
            return; // v0.84: sin gauges no hay trim por arrastre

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
        // v0.84: modo minimizado (panel bajo/apilado o ventana angosta):
        // sin agujas ni arcos; solo etiqueta del modo + numero por canal.
        if (isVeryMinimized())
        {
            paintVeryMinimized (g); // v0.84: version D (ticks sin numeros + valor grande)
            return;
        }
        if (isMinimized())
        {
            paintMinimized (g);
            return;
        }
        // v0.84: titulo a la izquierda tras los chips (el titulo centrado de
        // la base quedaba tapado en paneles angostos). Sin chip FACTORY:
        // no hay presets que restaurar.
        // Con mas de un modulo visible no se dibuja (mismo criterio que la base).
        if (! hideTitle)
        {
        g.setColour (VizUi::text());
        g.setFont (14.0f);
        g.drawText (title, juce::Rectangle<float> (292.0f, 6.0f, 170.0f, 18.0f),
                    juce::Justification::centredLeft, false);
        }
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
            const int meterType = proc.uiChoice (ParamIDs::vuMeterType);
            drawGauge (g, gaugeCell (k), names[k], value, mode == 0 ? "VU" : "dB",
                       hv > -99.0f ? hv : value, hv > -99.0f, dv > -99.0f ? dv : value,
                       tvalue, getTrim (k), peakLed[k], clipLed[k],
                       (mode == 1 && meterType >= 1 && meterType <= 4) ? 1 : 0, meterType);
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

    // v0.84: minimizado = alto de panel bajo (apilado) o celda muy angosta:
    // los diales pierden legibilidad, asi que se dibuja solo el numero.
    bool isMinimized() const
    {
        return getHeight() < 200.0f || gaugeCell (0).getWidth() < 160.0f; // v0.84: el dial completo se mantiene hasta 200 px
    }

    // v0.84: muy minimizado: version D (mini dial sin numeros, aguja corta
    // sin cola bajo el pivote y valor digital protagonista).
    bool isVeryMinimized() const
    {
        return getHeight() < 120.0f; // v0.84: D solo en el minimo extremo
    }

    // v0.84: modo minimizado: chips de modo arriba y, en el cuerpo, la
    // etiqueta del modo (VU/PPM/RMS) + un numero grande por canal (L/R/M/S)
    // con su hold retenido en naranja si hay espacio.
    void paintMinimized (juce::Graphics& g)
    {
        const int mode = effectiveMode(); // 0 VU, 1 PPM, 2 RMS
        const char* chipNames[3] = { "VU", "PPM", "RMS" };

        g.setFont (12.0f);
        for (int c = 0; c < 3; ++c)
        {
            const juce::Rectangle<float> chip (8.0f + float (c) * 54.0f, 6.0f, 50.0f, 22.0f);
            g.setColour (mode == c ? juce::Colour (0xff4b3b1f) : juce::Colour (0xff222222));
            g.fillRoundedRectangle (chip, 4.0f);
            g.setColour (mode == c ? VizUi::accent() : VizUi::dim());
            g.drawText (chipNames[c], chip, juce::Justification::centred, false);
        }

        const float bodyY = 40.0f;
        const float areaX = 58.0f;
        const float areaW = float (getWidth()) - areaX - 14.0f;
        const float areaH = float (getHeight()) - bodyY - 8.0f;
        if (areaW <= 0.0f || areaH <= 0.0f)
            return;

        // Etiqueta del modo a la izquierda del cuerpo ("VU", "PPM", "RMS").
        g.setColour (VizUi::accent());
        g.setFont (juce::Font (juce::jlimit (13.0f, 17.0f, areaH * 0.14f)).boldened());
        g.drawText (chipNames[mode],
                    juce::Rectangle<float> (14.0f, bodyY, 40.0f, areaH),
                    juce::Justification::centredLeft, false);

        const float colW = areaW / 4.0f;
        const float letFs = juce::jlimit (12.0f, 15.0f, areaH * 0.12f);
        const float letBlock = letFs * 1.45f; // franja propia de la letra (sin pisar el valor)
        const float valFs = juce::jlimit (15.0f, 44.0f, (areaH - letBlock - 6.0f) * 0.52f);
        const float valTop = bodyY + letBlock;
        const char* names[4] = { "L", "R", "M", "S" };

        for (int k = 0; k < 4; ++k)
        {
            const float cx = areaX + colW * (float (k) + 0.5f);
            const float value = mode == 0 ? proc.vizVuVal[k].load (std::memory_order_relaxed)
                                          : valueAt (k);
            const float hv = heldDispAt (k);

            if (k > 0)
            {
                g.setColour (juce::Colour (0xff2c2c2c));
                g.drawVerticalLine (int (areaX + colW * float (k)), bodyY + 6.0f, bodyY + areaH - 6.0f);
            }

            g.setColour (VizUi::dim());
            g.setFont (juce::Font (letFs).boldened());
            g.drawText (names[k], juce::Rectangle<float> (cx - colW * 0.5f, bodyY, colW, letBlock),
                        juce::Justification::centred, false);

            g.setColour (value >= 0.0f ? juce::Colour (0xffe0342b) : VizUi::text());
            g.setFont (juce::Font (valFs).boldened());
            g.drawText (juce::String (value, 1),
                        juce::Rectangle<float> (cx - colW * 0.5f, valTop, colW, valFs * 1.3f),
                        juce::Justification::centred, false);

            const bool holdShown = hv > -99.0f && valTop + valFs * 1.3f + 15.0f <= bodyY + areaH;
            if (holdShown)
            {
                g.setColour (juce::Colour (0xffffa61e));
                g.setFont (12.0f);
                g.drawText (juce::String (hv, 1),
                            juce::Rectangle<float> (cx - colW * 0.5f, valTop + valFs * 1.3f + 1.0f, colW, 13.0f),
                            juce::Justification::centred, false);
            }

            const float trm = getTrim (k);
            if (std::abs (trm) > 0.01f)
            {
                const float gainTop = valTop + valFs * 1.3f + (holdShown ? 14.0f : 1.0f);
                if (gainTop + 13.0f <= bodyY + areaH)
                {
                    g.setColour (juce::Colour (0xffffa61e));
                    g.setFont (11.0f);
                    g.drawText ((trm >= 0.0f ? juce::String ("+") : juce::String ()) + juce::String (trm, 1) + " dB",
                                juce::Rectangle<float> (cx - colW * 0.5f, gainTop, colW, 13.0f),
                                juce::Justification::centred, false);
                }
            }
        }
    }

    // v0.84: muy minimizado = version D elegida: arco solo con ticks (sin
    // numeros), aguja corta y SIN cola debajo del pivote, letra del canal
    // arriba a la izquierda y valor digital grande abajo.
    void paintVeryMinimized (juce::Graphics& g)
    {
        const int mode = effectiveMode(); // 0 VU, 1 PPM, 2 RMS
        const char* chipNames[3] = { "VU", "PPM", "RMS" };

        g.setFont (12.0f);
        for (int c = 0; c < 3; ++c)
        {
            const juce::Rectangle<float> chip (8.0f + float (c) * 54.0f, 6.0f, 50.0f, 22.0f);
            g.setColour (mode == c ? juce::Colour (0xff4b3b1f) : juce::Colour (0xff222222));
            g.fillRoundedRectangle (chip, 4.0f);
            g.setColour (mode == c ? VizUi::accent() : VizUi::dim());
            g.drawText (chipNames[c], chip, juce::Justification::centred, false);
        }

        const int meterType = proc.uiChoice (ParamIDs::vuMeterType);
        const bool ppm = mode == 1 && meterType >= 1 && meterType <= 4;
        float arcLoDb = -20.0f, arcHiDb = 3.0f, redFromDb = 0.0f;
        if (ppm)
        {
            if (meterType == 1)      { arcLoDb = -41.0f; arcHiDb = 14.0f; redFromDb = 9.0f; }
            else if (meterType == 4) { arcLoDb = -36.0f; arcHiDb = 9.0f;  redFromDb = 6.0f; }
            else if (meterType == 2) { arcLoDb = -12.0f; arcHiDb = 12.0f; redFromDb = 8.0f; }
            else                     { arcLoDb = -12.0f; arcHiDb = 12.0f; redFromDb = 9.0f; }
        }
        auto ang = [&] (float v) { return ppm ? ppmAngleFor (v, meterType) : angleFor (v); };
        auto valueFor = [&] (int k)
        {
            return mode == 0 ? proc.vizVuVal[k].load (std::memory_order_relaxed) : valueAt (k);
        };

        const float bodyY = 40.0f;
        const float areaX = 14.0f;
        const float areaW = float (getWidth()) - 28.0f;
        const float areaH = float (getHeight()) - bodyY - 8.0f;
        if (areaW <= 0.0f || areaH <= 0.0f)
            return;

        const float colW = areaW / 4.0f;
        const char* names[4] = { "L", "R", "M", "S" };
        const juce::Colour ink (0xffe8e2d5), red (0xffe0342b);

        // v0.84: si el radio del mini dial D no alcanza (panel al minimo),
        // fallback numerico compacto: letra + numero por canal, todo dentro
        // del cuerpo, sin tarjetas ni desborde.
        const float valFsD = juce::jlimit (16.0f, 28.0f, areaH * 0.22f);
        const float pyD = bodyY + areaH - valFsD * 1.35f - 6.0f;
        const float RD = juce::jmin (colW * 0.40f, pyD - bodyY - 12.0f);

        if (RD < 40.0f)
        {
            // v0.84: franjas disjuntas letra -> valor -> hold (nada se pisa);
            // en alturas infimas (< 56 px de cuerpo), una sola fila:
            // letra a la izquierda y valor a su derecha.
            if (areaH < 56.0f)
            {
                const float rowValFs = juce::jlimit (14.0f, 26.0f, areaH * 0.55f);
                const float rowLetFs = juce::jlimit (11.0f, 14.0f, areaH * 0.30f);

                for (int k = 0; k < 4; ++k)
                {
                    const float cx = areaX + colW * (float (k) + 0.5f);
                    const float value = valueFor (k);

                    if (k > 0)
                    {
                        g.setColour (juce::Colour (0xff2c2c2c));
                        g.drawVerticalLine (int (areaX + colW * float (k)), bodyY + 4.0f, bodyY + areaH - 4.0f);
                    }

                    g.setColour (VizUi::dim());
                    g.setFont (juce::Font (rowLetFs).boldened());
                    g.drawText (names[k], juce::Rectangle<float> (cx - colW * 0.5f + 6.0f, bodyY, 22.0f, areaH),
                                juce::Justification::centredLeft, false);

                    g.setColour (value >= 0.0f ? red : VizUi::text());
                    g.setFont (juce::Font (rowValFs).boldened());
                    g.drawText (juce::String (value, 1),
                                juce::Rectangle<float> (cx - 12.0f, bodyY, colW - 24.0f, areaH),
                                juce::Justification::centred, false);
                }
                return;
            }

            const float letFs = juce::jlimit (11.0f, 14.0f, areaH * 0.18f);
            const float letBlock = letFs * 1.45f;
            const float valFs = juce::jlimit (15.0f, 30.0f, (areaH - letBlock - 6.0f) * 0.52f);
            const float valTop = bodyY + letBlock;

            for (int k = 0; k < 4; ++k)
            {
                const float cx = areaX + colW * (float (k) + 0.5f);
                const float value = valueFor (k);
                const float hv = heldDispAt (k);

                if (k > 0)
                {
                    g.setColour (juce::Colour (0xff2c2c2c));
                    g.drawVerticalLine (int (areaX + colW * float (k)), bodyY + 4.0f, bodyY + areaH - 4.0f);
                }

                g.setColour (VizUi::dim());
                g.setFont (juce::Font (letFs).boldened());
                g.drawText (names[k], juce::Rectangle<float> (cx - colW * 0.5f, bodyY, colW, letBlock),
                            juce::Justification::centred, false);

                g.setColour (value >= 0.0f ? red : VizUi::text());
                g.setFont (juce::Font (valFs).boldened());
                g.drawText (juce::String (value, 1),
                            juce::Rectangle<float> (cx - colW * 0.5f, valTop, colW, valFs * 1.3f),
                            juce::Justification::centred, false);

                if (hv > -99.0f && valTop + valFs * 1.3f + 14.0f <= bodyY + areaH)
                {
                    g.setColour (juce::Colour (0xffffa61e));
                    g.setFont (11.0f);
                    g.drawText (juce::String (hv, 1),
                                juce::Rectangle<float> (cx - colW * 0.5f, valTop + valFs * 1.3f + 1.0f, colW, 13.0f),
                                juce::Justification::centred, false);
                }
            }
            return;
        }

        // Version D: arco solo con ticks (sin numeros), aguja corta SIN cola
        // bajo el pivote, letra arriba a la izquierda y valor grande abajo.
        for (int k = 0; k < 4; ++k)
        {
            const juce::Rectangle<float> card (areaX + colW * float (k) + 3.0f, bodyY, colW - 6.0f, areaH);
            g.setColour (juce::Colour (0xff171310));
            g.fillRoundedRectangle (card, 8.0f);
            g.setColour (juce::Colour (0xff3a332a));
            g.drawRoundedRectangle (card, 8.0f, 1.0f);

            const float value = valueFor (k);
            const float hv = heldAt (k);
            const float px = card.getCentreX();
            const float py = pyD;
            const float R = RD;

            const float marksVU[11] = { -20.0f, -10.0f, -7.0f, -5.0f, -3.0f, -2.0f, -1.0f, 0.0f, 1.0f, 2.0f, 3.0f };
            auto tick = [&] (float v, bool major)
            {
                const float a = ang (v), sn = std::sin (a), cs = std::cos (a);
                g.setColour (ink);
                g.drawLine (px + (R - 1.0f) * sn, py - (R - 1.0f) * cs,
                            px + (R + (major ? 6.0f : 3.5f)) * sn, py - (R + (major ? 6.0f : 3.5f)) * cs,
                            major ? 1.6f : 1.1f);
            };
            if (! ppm)
                for (float m : marksVU)
                    tick (m, m == -20.0f || m == -10.0f || m == -5.0f || m == 0.0f || m == 3.0f);
            else
                for (int t = 0; t <= 8; ++t)
                    tick (arcLoDb + (arcHiDb - arcLoDb) * float (t) / 8.0f, t % 4 == 0);

            juce::Path arc;
            arc.addCentredArc (px, py, R, R, 0.0f, ang (arcLoDb), ang (arcHiDb), true);
            g.setColour (ink);
            g.strokePath (arc, juce::PathStrokeType (1.3f));

            juce::Path redArc;
            redArc.addCentredArc (px, py, R - 5.0f, R - 5.0f, 0.0f, ang (redFromDb), ang (arcHiDb), true);
            g.setColour (red);
            g.strokePath (redArc, juce::PathStrokeType (juce::jmax (2.5f, R * 0.06f)));

            if (hv > -99.0f)
            {
                const float ha = ang (juce::jlimit (arcLoDb, arcHiDb, hv));
                g.setColour (juce::Colour (0xffffa61e));
                g.drawLine (px, py, px + R * 0.86f * std::sin (ha), py - R * 0.86f * std::cos (ha), 1.4f);
            }

            // Aguja corta SIN cola bajo el pivote (pedido v0.84).
            const float a = ang (juce::jlimit (arcLoDb, arcHiDb, value));
            const float dx = std::sin (a), dy = -std::cos (a);
            const float qx = std::cos (a), qy = std::sin (a);
            const float w0 = juce::jmin (3.0f, juce::jmax (1.5f, R * 0.045f));
            juce::Path nd;
            nd.startNewSubPath (px + qx * w0, py + qy * w0);
            nd.lineTo (px + dx * R * 0.72f + qx * w0 * 0.55f, py + dy * R * 0.72f + qy * w0 * 0.55f);
            nd.lineTo (px + dx * R * 0.94f, py + dy * R * 0.94f);
            nd.lineTo (px + dx * R * 0.72f - qx * w0 * 0.55f, py + dy * R * 0.72f - qy * w0 * 0.55f);
            nd.lineTo (px - qx * w0, py - qy * w0);
            nd.closeSubPath();
            g.setColour (juce::Colour (0xfff2ead8));
            g.fillPath (nd);

            g.setColour (juce::Colour (0xff0d0b09));
            g.fillEllipse (px - 2.2f, py - 2.2f, 4.4f, 4.4f);

            g.setColour (VizUi::text());
            g.setFont (juce::Font (13.0f).boldened());
            g.drawText (names[k], juce::Rectangle<float> (card.getX() + 8.0f, card.getY() + 5.0f, 30.0f, 16.0f),
                        juce::Justification::centredLeft, false);

            g.setColour (value >= 0.0f ? red : VizUi::text());
            g.setFont (juce::Font (valFsD).boldened());
            g.drawText (juce::String (value, 1),
                        juce::Rectangle<float> (card.getX() + 2.0f, card.getBottom() - valFsD * 1.35f - 6.0f,
                                                card.getWidth() - 4.0f, valFsD * 1.35f),
                        juce::Justification::centred, false);
        }
    }

    // v0.51: layout compartido pintura/mouse de los 4 gauges
    // v0.70: elige fila (1x4) o grilla (2x2) segun el radio resultante,
    // para que en modulos anchos y bajos no se aplasten los indicadores.
    juce::Rectangle<float> gaugeCell (int k) const
    {
        // v0.84: la geometria simetrica que antes daba DWELL (recorte inferior
        // de 38 px) pasa a ser el default cuando el modulo va junto a otros
        // (panel bajo/apilado); en panel alto (VU solo) se conserva el area plena.
        const float bottomTrim = float (getHeight()) < 520.0f ? 38.0f : 0.0f;
        const auto area = getLocalBounds().withTrimmedTop (40)
                                .withTrimmedBottom (bottomTrim).reduced (14, 8);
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

        // v0.78: persistir trims (con LINK, el par tambien queda guardado).
        for (int c = 0; c < 4; ++c)
            proc.setUiSetting (juce::String ("vuTrim") + juce::String (c),
                               double (proc.vizVuTrim[c].load (std::memory_order_relaxed)));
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

    // v0.78: angulo PPM por tipo (IEC 60268-10). El valor db llega relativo
    // a la calibracion PPM (0 = tono de alineamiento). DIN se calibra
    // contra el nivel maximo permitido (AL marca -9); BBC/EBU comparten
    // geometria (4 / TEST = 0) y Nordic usa TEST = 0 con tope +9.
    static float ppmAngleFor (float db, int type)
    {
        float u = 0.0f;
        switch (type)
        {
            case 1:  u = (db + 41.0f) / 55.0f; break; // DIN: -50..+5 (AL=-9)
            case 4:  u = (db + 36.0f) / 45.0f; break; // Nordic: -36..+9
            default: u = (db + 12.0f) / 24.0f; break; // BBC/EBU: -12..+12
        }
        return juce::degreesToRadians (-58.0f + 116.0f * juce::jlimit (0.0f, 1.0f, u));
    }

    // v0.46: gauge oscuro estilo VUMT (cara negra, numeros blancos fuera del
    // arco, banda roja gruesa 0..+3, escala % interior, aguja principal
    // conica blanca y aguja hold naranja fina).
    static void drawGauge (juce::Graphics& g, juce::Rectangle<float> r, const char* name, float db, const char* unit,
                           float holdDb, bool showHold, float dispDb, float textDb, float trimDb, bool pkOn, bool clipOn,
                           int ppmScale = 0, int ppmType = 0) // v0.78: escala PPM IEC por tipo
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

        // v0.78: escala visual segun modo/tipo. VU y RMS conservan exactamente
        // la escala lograda (-20..+3, % interior); PPM DIN/BBC/EBU/Nordic usa
        // las marcas IEC 60268-10 correspondientes (ver ppmAngleFor).
        const bool ppm = ppmScale == 1;
        float arcLoDb = -20.0f, arcHiDb = 3.0f, redFromDb = 0.0f;
        struct ScaleMark { float db; const char* label; };
        std::vector<ScaleMark> scaleMarks;
        std::vector<float> scaleMinors;
        if (! ppm)
        {
            scaleMarks = { { -20.0f, "-20" }, { -10.0f, "-10" }, { -7.0f, "-7" }, { -5.0f, "-5" },
                           { -3.0f, "-3" }, { -2.0f, "-2" }, { -1.0f, "-1" }, { 0.0f, "0" },
                           { 1.0f, "1" }, { 2.0f, "2" }, { 3.0f, "3" } };
            scaleMinors = { -15.0f, -8.5f, -6.0f, -4.0f, -2.5f, -1.5f, -0.5f };
        }
        else if (ppmType == 1) // DIN (Type I): marcas -50..+5 re PML; AL=-9
        {
            arcLoDb = -41.0f; arcHiDb = 14.0f; redFromDb = 9.0f;
            scaleMarks = { { -41.0f, "-50" }, { -31.0f, "-40" }, { -21.0f, "-30" }, { -11.0f, "-20" },
                           { -1.0f, "-10" }, { 4.0f, "-5" }, { 9.0f, "0" }, { 14.0f, "+5" } };
            scaleMinors = { -36.0f, -26.0f, -16.0f, -6.0f, 1.0f, 11.0f };
        }
        else if (ppmType == 4) // Nordic (N9): -36..+9, TEST = 0
        {
            arcLoDb = -36.0f; arcHiDb = 9.0f; redFromDb = 6.0f;
            scaleMarks = { { -36.0f, "-36" }, { -30.0f, "-30" }, { -24.0f, "-24" }, { -18.0f, "-18" },
                           { -12.0f, "-12" }, { -6.0f, "-6" }, { 0.0f, "TEST" }, { 6.0f, "+6" }, { 9.0f, "+9" } };
            scaleMinors = { -33.0f, -27.0f, -21.0f, -15.0f, -9.0f, -3.0f, 3.0f };
        }
        else if (ppmType == 2) // BBC (Type IIa): 1..7, 4 = 0 dB (4 dB/div)
        {
            arcLoDb = -12.0f; arcHiDb = 12.0f; redFromDb = 8.0f;
            scaleMarks = { { -12.0f, "1" }, { -8.0f, "2" }, { -4.0f, "3" }, { 0.0f, "4" },
                           { 4.0f, "5" }, { 8.0f, "6" }, { 12.0f, "7" } };
            scaleMinors = { -10.0f, -6.0f, -2.0f, 2.0f, 6.0f, 10.0f };
        }
        else // EBU (Type IIb): -12..+12, TEST = 0, PML +9
        {
            arcLoDb = -12.0f; arcHiDb = 12.0f; redFromDb = 9.0f;
            scaleMarks = { { -12.0f, "-12" }, { -8.0f, "-8" }, { -4.0f, "-4" }, { 0.0f, "TEST" },
                           { 4.0f, "+4" }, { 8.0f, "+8" }, { 9.0f, "+9" }, { 12.0f, "+12" } };
            scaleMinors = { -10.0f, -6.0f, -2.0f, 2.0f, 6.0f, 10.0f };
        }
        auto ang = [&] (float v) { return ppm ? ppmAngleFor (v, ppmType) : angleFor (v); };

        // Arco principal blanco y banda roja gruesa (0 .. +3)
        juce::Path arc;
        arc.addCentredArc (px, py, R, R, 0.0f, ang (arcLoDb), ang (arcHiDb), true);
        g.setColour (ink);
        g.strokePath (arc, juce::PathStrokeType (1.6f));
        juce::Path redArc;
        redArc.addCentredArc (px, py, R - 6.5f, R - 6.5f, 0.0f, ang (redFromDb), ang (arcHiDb), true);
        g.setColour (red);
        g.strokePath (redArc, juce::PathStrokeType (9.0f));

        // Marcas y numeros: blancos y grandes fuera del arco (rojos desde 0).
        // Mayores hacia afuera (como VUMT), menores cortas hacia adentro cada 1 dB.
        // (marcas/minors de la escala elegida: ver scaleMarks arriba)
        // v0.49: menores HACIA AFUERA, uno entre cada par de mayores (como
        // VUMT: adentro del arco no hay ticks, solo la escala %). Nada de
        // peine cada 1 dB del lado de adentro.
        g.setColour (ink);
        for (float m : scaleMinors)
        {
            const float a = ang (m);
            const float s = std::sin (a), c = std::cos (a);
            g.drawLine (px + (R - 1.0f) * s, py - (R - 1.0f) * c, px + (R + 5.0f) * s, py - (R + 5.0f) * c, 1.3f);
        }

        if (! ppm)
        {
        // Tickcitos oscuros sobre la banda roja (+0.5/+1.5/+2.5) y en +1/+2
        const juce::Colour darkOnRed (0xff5e0f0a);
        const float redMinors[] = { 0.5f, 1.5f, 2.5f };
        g.setColour (darkOnRed);
        for (float m : redMinors)
        {
            const float a = ang (m);
            const float s = std::sin (a), c = std::cos (a);
            g.drawLine (px + (R - 10.5f) * s, py - (R - 10.5f) * c, px + (R - 2.5f) * s, py - (R - 2.5f) * c, 1.4f);
        }
        const float redMajors[] = { 1.0f, 2.0f };
        for (float m : redMajors)
        {
            const float a = ang (m);
            const float s = std::sin (a), c = std::cos (a);
            g.drawLine (px + (R - 10.5f) * s, py - (R - 10.5f) * c, px + (R + 1.0f) * s, py - (R + 1.0f) * c, 1.6f);
        }

        } // fin ticks rojos (solo escala VU)

        // Ticks mayores hacia afuera (los de +1/+2 ya salieron sobre la
        // banda). Los NUMEROS se dibujan al final, sobre las agujas, para
        // que ninguna aguja los tape nunca (v0.48).
        for (const auto& mk : scaleMarks)
        {
            const float m = mk.db;
            if (! ppm && (m == 1.0f || m == 2.0f))
                continue;

            const float a = ang (m);
            const float s = std::sin (a), c = std::cos (a);
            g.setColour (ppm ? (m >= redFromDb ? red : ink) : (m >= 3.0f ? red : ink));
            g.drawLine (px + (R - 1.0f) * s, py - (R - 1.0f) * c, px + (R + 7.0f) * s, py - (R + 7.0f) * c, 1.7f);
        }

        // Tope inferior doble en -20 (clasico de VU analogico)
        if (! ppm)
        {
            const float a = ang (-20.0f) - 0.035f;
            const float s = std::sin (a), c = std::cos (a);
            g.setColour (ink);
            g.drawLine (px + (R - 1.0f) * s, py - (R - 1.0f) * c, px + (R + 6.0f) * s, py - (R + 6.0f) * c, 1.6f);
        }

        // Escala de modulacion % interior: punto junto al arco (debajo de la
        // banda roja) y numero grande debajo del punto, como en VUMT.
        if (! ppm) // la escala % interior es propia del VU analogico
        {
        g.setFont (10.5f * fs); // v0.70
        // v0.68: punto cada 10% pero numero solo cada 20% (como VUMT);
        // las posiciones ya logradas de los numeros no cambian.
        for (int pct = 0; pct <= 100; pct += 10)
        {
            const bool major = (pct % 20 == 0);
            const float pdb = pct == 0 ? -20.0f : float (20.0 * std::log10 (double (pct) / 100.0));
            const float a = ang (pdb);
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

        } // fin escala % (solo VU)

        // Aguja hold (naranja, fina): se dibuja debajo de la principal
        if (showHold)
        {
            const float hv = juce::jlimit (arcLoDb, arcHiDb, holdDb <= -99.0f ? arcLoDb : holdDb);
            const float ha = ang (hv);
            g.setColour (holdCol);
            // v0.84: tick corto junto al arco (sin aguja: nada cruza el
            // nombre ni el GAIN del centro del dial)
            g.drawLine (px + R * 0.84f * std::sin (ha), py - R * 0.84f * std::cos (ha),
                        px + R * 1.04f * std::sin (ha), py - R * 1.04f * std::cos (ha), 1.6f);
        }

        // v0.84: aguja con hueco sobre la banda nombre/GAIN (el tramo que
        // la tapaba se omite; el resto actua como guia visual). Sin el
        // circulo del pivote (en dials bajos tambien tapaba el GAIN).
        const float v = juce::jlimit (arcLoDb, arcHiDb, db <= -99.0f ? arcLoDb : db);
        const float a = ang (v);
        const float dx = std::sin (a), dy = -std::cos (a);  // direccion de la aguja
        const float qx = std::cos (a), qy = std::sin (a);   // perpendicular
        auto widthAt = [&] (float t)
        {
            if (t < 0.0f) // contrapeso: 1.6 en la punta extrema -> 3.4 en el pivote
                return juce::jlimit (1.6f, 3.4f, 1.6f + 1.8f * (1.0f + t / (0.17f * R)));
            if (t <= 0.82f * R)
                return 3.4f - 1.7f * (t / (0.82f * R));
            return juce::jmax (0.7f, 1.7f - 1.0f * ((t - 0.82f * R) / (0.22f * R)));
        };
        juce::Path needle;
        auto quad = [&] (float t0, float t1)
        {
            const float w0 = widthAt (t0), w1 = widthAt (t1);
            needle.startNewSubPath (px + dx * t0 + qx * w0, py + dy * t0 + qy * w0);
            needle.lineTo (px + dx * t1 + qx * w1, py + dy * t1 + qy * w1);
            needle.lineTo (px + dx * t1 - qx * w1, py + dy * t1 - qy * w1);
            needle.lineTo (px + dx * t0 - qx * w0, py + dy * t0 - qy * w0);
            needle.closeSubPath();
        };
        const float cosA = std::cos (a);
        float t1 = 0.0f, t2 = 1.04f * R; // hueco sobre nombre+GAIN (banda a 0.40R del pivote)
        if (cosA > 0.2f)
        {
            t1 = juce::jmax (0.0f, (0.40f * R - 42.0f) / cosA);
            t2 = juce::jmin (1.04f * R, (0.40f * R + 5.0f) / cosA);
        }
        if (t1 > 2.0f)
            quad (0.0f, t1); // tramo bajo (desde el pivote hasta el hueco)
        if (t2 < 1.04f * R - 2.0f)
            quad (t2, 1.04f * R); // tramo alto (del hueco a la punta sobre el arco)
        quad (-0.17f * R, 0.0f); // contrapeso
        g.setColour (ink);
        g.fillPath (needle);
        // Bolita sobre la aguja a la altura del arco (como en VUMT)
        const float bs = 0.65f + 0.35f * fs; // v0.70: escala de bolita
        g.fillEllipse (px + dx * R - 4.4f * bs, py + dy * R - 4.4f * bs, 8.8f * bs, 8.8f * bs);

        // Numeros de escala ARRIBA de todo (las agujas nunca los tapan)
        g.setFont (juce::Font (juce::jmax (7.5f, 15.0f * fs)).boldened()); // v0.70
        for (const auto& mk : scaleMarks)
        {
            const float m = mk.db;
            const float a = ang (m);
            const float s = std::sin (a), c = std::cos (a);
            const float lr = R + 18.0f;
            g.setColour (ppm ? (m >= redFromDb ? red : ink) : (m >= 0.0f ? red : ink));
            g.drawText (juce::String (mk.label),
                        juce::Rectangle<float> (px + lr * s - 17.0f, py - lr * c - 8.5f, 34.0f, 17.0f),
                        juce::Justification::centred, false);
        }

        // Nombre del canal
        g.setColour (ink);
        g.setFont (20.0f * fs); // v0.70
        g.drawText (name, juce::Rectangle<float> (r.getCentreX() - 40.0f, py - R * 0.40f, 80.0f, 24.0f),
                    juce::Justification::centred, false);

        // v0.84: GAIN del canal siempre visible bajo el nombre (antes solo
        // aparecia si != 0 y pasaba desapercibido). Es el gain pre-VU: el
        // processor lo suma a las lecturas antes de publicarlas.
        {
            const bool gainOn = std::abs (trimDb) > 0.01f;
            g.setColour (gainOn ? holdCol : VizUi::dim());
            g.setFont (juce::jmax (9.0f, 11.0f * fs));
            const juce::String tt = "GAIN " + juce::String (gainOn && trimDb >= 0.0f ? "+" : "")
                                  + juce::String (trimDb, 1) + " dB";
            g.drawText (tt, juce::Rectangle<float> (r.getCentreX() - 60.0f, py - R * 0.40f + 23.0f, 120.0f, 14.0f),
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

    // v0.78: histograma de permanencia de la aguja (bins de 0.5 dB, -20..+3).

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
        if (widgetMode()) // v0.84 widgets: solo imagen + borde, sin rejilla ni rotulos
        {
            g.setColour (gridCol());
            g.drawRect (x0, y0, w, h, 1.0f);
            return;
        }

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
                g.drawText (juce::String (s), juce::Rectangle<float> (x - 20.0f, y0 + h + 3.0f, 40.0f, 13.0f),
                            juce::Justification::centred, false);
            }
        }
        g.setColour (gridCol());
        g.drawRect (x0, y0, w, h, 1.0f);
        // v0.84 (auditoria): los numeros de tiempo y el rotulo "Seconds"
        // compartian la misma fila y se pisaban en el centro. Ahora los
        // numeros van arriba y el rotulo centrado debajo (trimBottom 36).
        // Tambien se quito el overlay DEBUG permanente (los contadores
        // quedan en el procesador: specOverflow/specIn/specDone).
        g.setColour (VizUi::dim());
        g.setFont (11.0f);
        g.drawText ("Seconds", juce::Rectangle<float> (x0, y0 + h + 19.0f, w, 13.0f), juce::Justification::centred, false);
    }

private:
    juce::Image img;
    double durationSec = 0.0;
    // v0.84: buffers reutilizados del rebuild (sin allocs por frame)
    std::vector<float> snap;
    std::vector<int> snapLens, rowLo, rowHi;
    std::vector<float> rowFr, acc;

    // v0.84 widgets: panel chico = imagen a pantalla completa, sin ejes
    // (los margenes de ejes dejaban el plot en negativo a 110x70).
    bool widgetMode() const { return getHeight() < 150 || getWidth() < 260; }

    juce::Rectangle<int> plotRect() const
    {
        if (widgetMode())
            return getLocalBounds().reduced (3, 3);
        return getLocalBounds().withTrimmedTop (30).withTrimmedLeft (56).withTrimmedRight (14).withTrimmedBottom (36);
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

        // v0.84 (auditoria): antes TODO el rebuild (w*h*columnas) corria con
        // el lock del espectrograma tomado -> el hilo de drenaje no podia
        // consumir la FIFO, esta se llenaba y el audio descartaba muestras
        // del espectrograma. Ahora el lock solo cubre la COPIA de columnas
        // a un snapshot plano; el armado de la imagen corre sin lock.
        // Mismos datos y mismo mapeo: valores identicos.
        int cols = 0, bins = 0;
        double sr = 0.0, fft = 0.0;
        {
            std::lock_guard<std::mutex> lock (proc.getSpectrogramLock());
            auto& sp = proc.getSpectrogram();
            cols = sp.getNumColumns();
            bins = sp.getNumBins();
            sr = sp.getSampleRate();
            fft = (double) sp.getFftSize();
            durationSec = cols * sp.getHopSeconds();
            snapLens.assign ((size_t) juce::jmax (0, cols), 0);
            if (cols > 0 && bins > 0)
            {
                snap.assign ((size_t) cols * (size_t) bins, -200.0f);
                for (int c = 0; c < cols; ++c)
                {
                    const auto& col = sp.getColumn (c);
                    const int len = juce::jmin (bins, (int) col.size());
                    snapLens[(size_t) c] = len;
                    if (len > 0)
                        std::copy (col.begin(), col.begin() + len,
                                   snap.begin() + (size_t) c * (size_t) bins);
                }
            }
            else
            {
                snap.clear();
            }
        }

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
        if ((int) rowLo.size() != h)
        {
            rowLo.assign ((size_t) h, 0);
            rowHi.assign ((size_t) h, 0);
            rowFr.assign ((size_t) h, 0.0f);
        }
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
        if ((int) acc.size() != h)
            acc.assign ((size_t) h, -200.0f);
        for (int x = 0; x < w; ++x)
        {
            const int c0 = (int) ((long long) x * cols / w);
            const int c1 = juce::jlimit (c0 + 1, cols, (int) ((long long) (x + 1) * cols / w));
            std::fill (acc.begin(), acc.end(), -200.0f);
            for (int c = c0; c < c1; ++c)
            {
                if (snapLens[(size_t) c] < bins) continue; // misma guarda que antes (columna incompleta)
                const float* col = snap.data() + (size_t) c * (size_t) bins;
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


// ---------------------------------------------------------------------------
// STEREO IMAGE (estilo Metric AB): barras horizontales por banda de
// frecuencia que nacen en el centro (balance 0) y se extienden hacia la
// izquierda (predomina L) o la derecha (predomina R). La longitud del
// extremo = balance (R-L)/(R+L) de la banda; el grosor = ancho de banda
// (Side/(Mid+Side), el mismo numero que el overlay "Ancho" del grafico).
// Mezcla en violeta y referencia en celeste, levemente desfasadas en
// vertical (modo Dual de Metric AB). Frecuencias graves abajo, agudas
// arriba. Los datos los calcula el editor en su estimador Mid/Side + L/R
// por hop (arrays fijos; este panel solo lee).
struct StereoImageData
{
    const float* mixBal = nullptr;  // [-1,1] por banda (+ = derecha)
    const float* refBal = nullptr;
    const float* mixWid = nullptr;  // [0,1] por banda
    const float* refWid = nullptr;
    const bool*  mixHas = nullptr;
    const bool*  refHas = nullptr;
    const float* bandHz = nullptr;  // centro de banda (Hz) para las etiquetas
    int nBands = 0;
};

class StereoPanel : public VizPanelBase
{
public:
    explicit StereoPanel (SpectrumProcessor& p) : VizPanelBase (p, "Stereo Image", 20) {}

    void setSource (const StereoImageData* s) { src = s; }

    void timerCallback() override { if (isVisible()) repaint(); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (bg());
        paintTitle (g);

        if (src == nullptr || src->mixBal == nullptr || src->nBands <= 0 || getWidth() < 80 || getHeight() < 60)
            return;

        const int n = juce::jlimit (1, 512, src->nBands);
        const float labW = 38.0f;
        auto area = getLocalBounds().withTrimmedTop (hideTitle ? 4 : 28).toFloat();
        const float labH = 13.0f;
        auto plot = area.withTrimmedTop (labH).withTrimmedLeft (labW).withTrimmedRight (10.0f).withTrimmedBottom (6.0f);
        if (plot.getWidth() < 40.0f || plot.getHeight() < 20.0f)
            return;

        const float cx = plot.getCentreX();
        const float halfW = plot.getWidth() * 0.5f;
        const float rowH = plot.getHeight() / float (n);

        // Rejilla vertical de balance (-1 .. +1) y linea central.
        g.setColour (gridSoft());
        for (float b : { -0.5f, 0.5f })
            g.drawLine (cx + b * halfW, plot.getY(), cx + b * halfW, plot.getBottom(), 1.0f);
        g.setColour (gridCol());
        g.drawLine (cx, plot.getY(), cx, plot.getBottom(), 1.0f);

        // Rotulos L / 0 / R sobre el plot.
        g.setColour (VizUi::text());
        g.setFont (11.0f);
        const float labY = area.getY();
        g.drawText ("L", juce::Rectangle<float> (plot.getX(), labY, 14.0f, labH), juce::Justification::centredLeft, false);
        g.drawText ("0", juce::Rectangle<float> (cx - 7.0f, labY, 14.0f, labH), juce::Justification::centred, false);
        g.drawText ("R", juce::Rectangle<float> (plot.getRight() - 14.0f, labY, 14.0f, labH), juce::Justification::centredRight, false);

        // Etiquetas de frecuencia a la izquierda (graves abajo, como Metric AB).
        if (rowH >= 6.0f && src->bandHz != nullptr)
        {
            static const float kLabHz[9]  = { 50.0f, 100.0f, 200.0f, 400.0f, 800.0f, 1600.0f, 3150.0f, 6300.0f, 12500.0f };
            static const char* kLabTxt[9] = { "50", "100", "200", "400", "800", "1.6k", "3.2k", "6.3k", "12.5k" };
            g.setColour (juce::Colour (0xff9a9a9a));
            g.setFont (10.0f);
            for (int li = 0; li < 9; ++li)
            {
                int bestB = -1;
                float bestD = 1.0e30f;
                for (int b = 0; b < n; ++b)
                {
                    const float hz = src->bandHz[b];
                    if (hz <= 0.0f) continue;
                    const float d = std::abs (std::log (hz / kLabHz[li]));
                    if (d < bestD) { bestD = d; bestB = b; }
                }
                if (bestB < 0) continue;
                const float yC = plot.getBottom() - (float (bestB) + 0.5f) * rowH;
                g.drawText (kLabTxt[li],
                            juce::Rectangle<float> (plot.getX() - labW + 2.0f, yC - 6.0f, labW - 6.0f, 12.0f),
                            juce::Justification::centredRight, false);
            }
        }

        const auto drawBar = [&] (float bal, float wid, float yCentre, float hScale, juce::Colour col)
        {
            const float endX = cx + juce::jlimit (-1.0f, 1.0f, bal) * halfW;
            float bh = juce::jmax (1.0f, rowH * (0.30f + 0.60f * juce::jlimit (0.0f, 1.0f, wid)));
            bh *= hScale;
            const float x0 = juce::jmin (cx, endX), x1 = juce::jmax (cx, endX);
            g.setColour (col);
            if (x1 - x0 < 2.0f)
                g.fillRect (cx - 1.0f, yCentre - bh * 0.5f, 2.0f, bh); // mono: marca en el centro
            else
                g.fillRoundedRectangle (x0, yCentre - bh * 0.5f, x1 - x0, bh, bh * 0.4f);
        };

        const juce::Colour mixCol (0xffc792ff);
        const juce::Colour refCol = juce::Colour (0xff6cc0e0).withAlpha (0.55f);
        for (int b = 0; b < n; ++b)
        {
            const bool hasM = src->mixBal != nullptr && src->mixWid != nullptr
                           && src->mixHas != nullptr && src->mixHas[b];
            const bool hasR = src->refBal != nullptr && src->refWid != nullptr
                           && src->refHas != nullptr && src->refHas[b];
            if (! hasM && ! hasR)
                continue;
            const float yC = plot.getBottom() - (float (b) + 0.5f) * rowH; // banda 0 (grave) abajo
            if (hasM && hasR)
            {
                drawBar (src->refBal[b], src->refWid[b], yC - rowH * 0.24f, 0.58f, refCol);
                drawBar (src->mixBal[b], src->mixWid[b], yC + rowH * 0.24f, 0.58f, mixCol);
            }
            else if (hasM)
                drawBar (src->mixBal[b], src->mixWid[b], yC, 1.0f, mixCol);
            else
                drawBar (src->refBal[b], src->refWid[b], yC, 1.0f, refCol);
        }
    }

private:
    const StereoImageData* src = nullptr;
};
