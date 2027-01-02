#pragma once

#include <atomic>
#include <mutex>
#include <memory>
#include <thread>
#include <map>
#include <vector>

#include "WheelComboBox.h"

#include "PluginProcessor.h"
#include "DataDirs.h"
#include "CustomPresets.h"
#include "PresetData.h"
#include "FftAnalyzer.h"
#include "RtaBank.h"
#include "SettingsPanel.h"
#include "ReferencePanel.h"
#include "MeterBallistics.h"
#include "Parameters.h"
#include "VizPanels.h"
#include <deque>

//==============================================================================
// JUCE 8 treats plain const char* literals as ASCII. Spanish text needs an
// explicit UTF-8 decode so accents do not turn into mojibake in the UI.
inline juce::String scUtf8 (const char* text)
{
    return juce::String (juce::CharPointer_UTF8 (text));
}

//==============================================================================
// Preset selector. The combo keeps the historical flat item list (so the
// previous/next buttons and saved UI state keep working) but the drop-down is
// presented as folders: one submenu per genre, plus a favourites folder. The
// item text also carries the favourite star so the selected preset shows it.
class PresetComboBox : public WheelComboBox // v0.76 (rebuild): rueda circular
{
public:
    std::function<void (juce::PopupMenu&)> buildFolders;
    std::function<void()> onLibraryRequested; // v0.84: atajo a la biblioteca desde este menu
    std::function<void()> onOpenLibrary; // v0.84: el selector abre la Biblioteca de presets (sin menu desplegable)

    void showPopup() override
    {
        if (onOpenLibrary != nullptr) // v0.84: directo a la biblioteca de presets; el menu de carpetas deja de aparecer
        {
            onOpenLibrary();
            hidePopup(); // la base marco el popup activo (showPopupIfNotActive); limpiarlo
            return;
        }

        if (buildFolders == nullptr)
        {
            juce::ComboBox::showPopup();
            return;
        }

        juce::PopupMenu menu;
        buildFolders (menu);

        juce::Component::SafePointer<PresetComboBox> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options()
                                .withTargetComponent (this)
                                .withMinimumWidth (juce::jmax (230, getWidth())),
                            [safe] (int result)
                            {
                                if (safe == nullptr)
                                    return;

                                if (result == 19001) // v0.84: Biblioteca de referencias (no es un preset)
                                {
                                    if (safe->onLibraryRequested != nullptr)
                                        safe->onLibraryRequested();
                                }
                                else if (result > 0)
                                    safe->setSelectedId (result, juce::sendNotificationSync);

                                // ComboBox::showPopupIfNotActive() marked the
                                // popup active before calling this override; the
                                // base implementation normally clears it in its
                                // own finished callback. Do it here too, or the
                                // combo would stop opening after the first use.
                                safe->hidePopup();
                            });
    }
};

//==============================================================================
// Custom UI Components (from UltimateReference)
class SubtleCombo : public WheelComboBox
{
public:
    // Optional sectioned menu: when set, the drop-down uses the shared menu
    // skin and section headers while the combo keeps its plain item list (so
    // selected text, IDs and saved sessions are unchanged).
    std::function<void (juce::PopupMenu&)> buildMenu;
    juce::LookAndFeel* popupLookAndFeel = nullptr; // v0.84: LF propio del menu (menu de partes: letra chica)

    SubtleCombo() { setAlpha (0.58f); }
    void mouseEnter (const juce::MouseEvent& e) override { setAlpha (1.0f); juce::ComboBox::mouseEnter (e); }
    void mouseExit  (const juce::MouseEvent& e) override { setAlpha (0.58f); juce::ComboBox::mouseExit (e); }

    void showPopup() override
    {
        if (buildMenu == nullptr)
        {
            juce::ComboBox::showPopup();
            return;
        }

        juce::PopupMenu menu;
        buildMenu (menu);
        if (popupLookAndFeel != nullptr)
            menu.setLookAndFeel (popupLookAndFeel);

        juce::Component::SafePointer<SubtleCombo> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options()
                                .withTargetComponent (this)
                                .withMinimumWidth (juce::jmax (200, getWidth())),
                            [safe] (int result)
                            {
                                if (safe == nullptr)
                                    return;

                                if (result > 0)
                                    safe->setSelectedId (result, juce::sendNotificationSync);

                                // Clear the active flag marked by
                                // ComboBox::showPopupIfNotActive(); its base
                                // callback normally does this, but it is
                                // replaced by the async menu above.
                                safe->hidePopup();
                            });
    }
};

// v0.69: divisor arrastrable entre dos modulos del area de visualizacion
// (re-dimensiona alturas; coordenadas de pantalla para no saltar al moverlo).
struct ModuleSplitter : public juce::Component
{
    std::function<void (int)> onDrag;
    std::function<void()> onDragEnd;
    int lastScreenY = 0;

    ModuleSplitter() { setMouseCursor (juce::MouseCursor::UpDownResizeCursor); }

    void paint (juce::Graphics& g) override
    {
        const float cy = getHeight() * 0.5f;
        g.setColour (juce::Colour (0xff555555));
        g.drawLine (getWidth() * 0.5f - 18.0f, cy, getWidth() * 0.5f + 18.0f, cy, 2.0f);
    }

    void mouseDown (const juce::MouseEvent& e) override { lastScreenY = e.getScreenY(); }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const int sy = e.getScreenY();
        const int dy = sy - lastScreenY;
        lastScreenY = sy;
        if (dy != 0 && onDrag)
            onDrag (dy);
    }

    void mouseUp (const juce::MouseEvent&) override { if (onDragEnd) onDragEnd(); }
};

// v0.84: zona de redimension invisible en layout libre 2D (como las
// ventanas de Windows: esquinas y bordes agarran sin ningun indicador;
// solo cambia el cursor). mode = mascara de bordes que se mueven:
// 1 izq, 2 der, 4 arr, 8 abajo (esquina = dos bordes).
struct ModuleResizeHandle : public juce::Component
{
    int modIdx = -1;
    int mode = 0; // mascara: 1 izq, 2 der, 4 arr, 8 abajo
    bool moduleHighlighted = false; // v0.84: el mouse esta sobre algun borde de este modulo
    std::function<void (int, int, int, int)> onResize; // idx, dx, dy, mascara
    std::function<void (int)> onDragEnd;
    std::function<void (int, bool)> onHover; // v0.84: idx, entro/salio del borde
    int lastSX = 0, lastSY = 0;
    bool dragging = false;
    bool hovered = false;

    ModuleResizeHandle() { setMouseCursor (juce::MouseCursor::BottomRightCornerResizeCursor); }

    void paint (juce::Graphics& g) override
    {
        // v0.84: sin mouse no se dibuja nada (el conjunto se ve como un
        // bloque unico); al acercar a un borde, ese limite se marca fuerte
        // y el resto del modulo tenue, para ver donde agarrar.
        float alpha = 0.0f;
        if (dragging)            alpha = 1.0f;
        else if (hovered)        alpha = 0.9f;
        else if (moduleHighlighted) alpha = 0.32f;
        if (alpha <= 0.0f)
            return;

        const float w = float (getWidth()), h = float (getHeight());
        const juce::Colour amber (0xffffb84d);
        g.setColour (amber.withAlpha (alpha * 0.25f)); // halo
        if (mode & 1) g.fillRect (0.0f, 0.0f, 5.0f, h);
        if (mode & 2) g.fillRect (w - 5.0f, 0.0f, 5.0f, h);
        if (mode & 4) g.fillRect (0.0f, 0.0f, w, 5.0f);
        if (mode & 8) g.fillRect (0.0f, h - 5.0f, w, 5.0f);
        g.setColour (amber.withAlpha (alpha)); // nucleo
        if (mode & 1) g.fillRect (0.0f, 0.0f, 2.0f, h);
        if (mode & 2) g.fillRect (w - 2.0f, 0.0f, 2.0f, h);
        if (mode & 4) g.fillRect (0.0f, 0.0f, w, 2.0f);
        if (mode & 8) g.fillRect (0.0f, h - 2.0f, w, 2.0f);
    }

    void mouseEnter (const juce::MouseEvent&) override
    {
        hovered = true;
        repaint();
        if (onHover) onHover (modIdx, true);
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        hovered = false;
        repaint();
        if (! dragging && onHover) onHover (modIdx, false);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragging = true;
        repaint();
        lastSX = e.getScreenX(); lastSY = e.getScreenY();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging) return;
        const int sx = e.getScreenX(), sy = e.getScreenY();
        int dx = sx - lastSX, dy = sy - lastSY;
        lastSX = sx; lastSY = sy;
        if (! (mode & 3)) dx = 0; // sin bordes izq/der: solo alto
        if (! (mode & 12)) dy = 0; // sin bordes arr/abajo: solo ancho
        if ((dx != 0 || dy != 0) && onResize) onResize (modIdx, dx, dy, mode);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragging && onDragEnd) onDragEnd (modIdx);
        dragging = false;
        repaint();
        if (! isMouseOver() && onHover) onHover (modIdx, false);
    }
};

// v0.84: plantilla de layout estilo Snap (Windows 11): visibilidad y rects
// normalizados por modulo (indices 0 Meter, 1 Phase, 2 VU, 3 Espectro, 4 Spectrogram).
struct LayoutTemplateDef
{
    const char* name = "";
    std::array<juce::Rectangle<float>, 6> rects {};
    std::array<bool, 6> vis {};
};

// v0.84: selector de layout cuando no hay ningun modulo visible (como el
// menu Snap de Windows 11): grilla de miniaturas; click aplica la plantilla.
// Fase 1a stems: popup de audicion del banco de stems. El editor pone los
// datos/ganancias y recibe los callbacks; el motor IA (Fase 1b) reutiliza
// el mismo banco con origen "ai:<modelo>".
struct StemBankPopup : public juce::Component, public juce::Timer // v0.84: Timer = playhead de las onditas del Banco
{
    juce::String refName;
    bool hasEntry = false;
    juce::String originText;
    std::vector<juce::String> labels;
    std::vector<juce::File> rowFiles, allFiles; // v0.84: archivos del banco para drag & drop externo (uno por fila / todos)
    std::vector<float> gains;
    std::vector<char> soloStates; // uno por fila: 1 = incluido en el solo (puede haber varios)
    bool masterOn = false;

    bool anySolo() const
    {
        for (char c : soloStates)
            if (c != 0)
                return true;
        return false;
    }

    std::function<void()> onClose, onAttach, onMaster;
    std::function<void(int, bool)> onMute, onSolo; // (fila, desplazamiento = accion exclusiva en esa fila)
    std::function<void(int, const juce::String&)> onRename; // v0.84: renombre de fila (libre o parte)
    std::function<void(const juce::StringArray&)> onExternalDrag; // v0.84: drag a FL/explorador (lo cablea el editor)
    juce::LookAndFeel* renameMenuLF = nullptr; // v0.84: LF del menu de partes (letra chica)
    std::function<void()> onAiGenerate, onAiCancel; // Fase 1b: stems IA (Fission)
    bool aiRunning = false;
    bool aiHasUserEntry = false;
    juce::String aiStatusText;
    std::function<void(double)> onNudgeMs; // ajuste fino: ms (signo = direccion en la linea de tiempo)
    std::function<void(int)> onNudgeSamples;
    std::function<void(double)> onOffsetSliderSeconds; // slider absoluto en segundos
    std::function<void()> onOffsetSliderDragEnd;
    std::function<void()> onRecalc;

    juce::Label titleLbl, infoLbl;
    juce::TextButton masterBtn, attachBtn, closeBtn, recalcBtn, aiBtn, aiCancelBtn;
    juce::TextButton dragAllBtn; // v0.84: grip "Todos" (arrastrar todos los stems a FL)
    juce::TextButton nudgeM10ms, nudgeM1ms, nudgeM1, nudgeP1, nudgeP1ms, nudgeP10ms;
    juce::TextButton nudgeM1s, nudgeM100ms, nudgeP100ms, nudgeP1s; // pasos gruesos (Fase 1b+)
    juce::Slider offsetSlider;
    bool offsetSliderDragging = false;
    juce::Label offsetLbl, aiLbl;
    juce::int64 offsetSamples = 0;
    double sampleRate = 44100.0;
    std::vector<std::unique_ptr<juce::TextButton>> soloBtns, muteBtns, nameBtns;
    std::unique_ptr<juce::TextEditor> renameEditor; // v0.84: editor inline de nombre de fila
    int renameIdx = -1;
    int dragCandidate = -1; // v0.84: -2 = todos (grip), >=0 = fila, -1 = ninguno
    juce::Point<int> dragStartPos;
    bool externalDragStarted = false;
    juce::Point<int> dragStartScreen; // v0.84: origen del drag en coords de pantalla (vista Banco)
    // v0.84: vista Banco (explorador estilo Referencias: buscar + filtrar por genero/elemento)
    struct BankEntryView
    {
        juce::String name, genre, origin;
        bool hasRef = false;
        std::vector<juce::String> stemNames;
        std::vector<juce::File> stemFiles;
        std::vector<int> stemEntryIdx; // indice en StemBankEntry.stems (puede haber archivos faltantes)
        int entryIndex = -1;
    };

    // v0.84: ondita reproducible de un elemento del Banco (click/arrastre = seek + play)
    struct BankWaveView : public juce::Component
    {
        std::vector<float> peaks; // max abs por columna, normalizado 0..1
        float position = 0.0f; // 0..1
        bool playing = false;
        std::function<void(float)> onSeek;

        void paint (juce::Graphics& g) override
        {
            auto b = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (juce::Colour (0xff232323));
            g.fillRoundedRectangle (b, 3.0f);
            g.setColour (juce::Colour (0xff3d382e));
            g.drawRoundedRectangle (b, 3.0f, 1.0f);
            const float mid = float (getHeight()) * 0.5f;
            const float innerW = float (juce::jmax (1, getWidth() - 6));
            g.setColour (juce::Colour (0xff6b5f45));
            g.drawHorizontalLine (int (mid), 3.0f, float (getWidth() - 3));
            if (! peaks.empty())
            {
                const float playedX = 3.0f + position * innerW;
                for (int x = 3; x < getWidth() - 3; ++x)
                {
                    const float frac = float (x - 3) / innerW;
                    const int col = juce::jmin (int (peaks.size()) - 1, int (frac * float (peaks.size())));
                    const float hh = peaks[size_t (col)] * (mid - 2.0f);
                    g.setColour (float (x) < playedX ? juce::Colour (0xffff9f1a) : juce::Colour (0xffc9a86a));
                    g.drawVerticalLine (x, mid - hh, mid + hh);
                }
            }
            if (position > 0.001f)
            {
                g.setColour (juce::Colours::white);
                g.drawVerticalLine (int (3.0f + position * innerW), 1.0f, float (getHeight() - 1));
            }
            if (playing)
            {
                g.setColour (juce::Colour (0xffff9f1a));
                g.drawRoundedRectangle (b, 3.0f, 1.5f);
            }
        }

        float fracAt (const juce::MouseEvent& e) const
        {
            return juce::jlimit (0.0f, 1.0f,
                                 float (e.getPosition().x - 3) / float (juce::jmax (1, getWidth() - 6)));
        }

        void mouseDown (const juce::MouseEvent& e) override { if (onSeek) onSeek (fracAt (e)); }
        void mouseDrag (const juce::MouseEvent& e) override { if (onSeek) onSeek (fracAt (e)); }
    };

    std::vector<BankEntryView> bankEntries;
    bool bankView = false;
    int bankExpanded = -1; // indice en bankEntries (vista), -1 = ninguno expandido
    juce::String bankSearch, bankGenre { "Todos" }, bankElement { "Todos" };
    juce::StringArray bankGenreItems;
    std::function<void(int)> onBankLoad; // entryIndex -> cargar referencia + stems
    std::function<void(int)> onBankEdit; // v0.84: lapiz -> editar cancion/stems del banco
    std::function<void(int)> onBankDeleteEntry; // v0.84: tacho del header -> eliminar el set entero
    std::function<void(int, int)> onBankDeleteItem; // v0.84: tacho de la fila -> (entryIndex, stemEntryIndex)
    std::function<bool(const juce::File&)> onBankPreviewToggle; // v0.84: play/pausa de un elemento
    std::function<bool(const juce::File&, double)> onBankPreviewSeek; // v0.84: seek+play (fraccion 0..1)
    std::function<void()> onBankPreviewStop; // v0.84: cortar la preview
    std::function<double()> onBankPreviewFraction; // v0.84: posicion 0..1 del que suena
    std::function<bool()> onBankPreviewPlaying; // v0.84: esta sonando?
    std::function<std::vector<float>(const juce::File&)> onBankPeaks; // v0.84: picos de la ondita
    int bankPreviewView = -1, bankPreviewStem = -1; // v0.84: que fila (vista) esta en preview
    bool bankPreviewPlaying = false; // v0.84
    std::map<juce::String, std::vector<float>> bankPeaksCache; // v0.84: ruta|size|mtime -> picos
    std::vector<juce::TextButton*> bankEditBtns, bankTrashBtns, bankPlayBtns, bankStemTrashBtns;
    std::vector<int> bankEditView, bankTrashView; // v0.84
    std::function<bool(const juce::File&, const juce::String&)> onBankCompareToggle; // v0.84: (archivo, nombre a mostrar)
    std::function<void()> onBankAddGenre; // v0.84: boton '+' del filtro de generos
    int bankCompareView = -1, bankCompareStem = -1; // v0.84: fila (vista) en comparacion
    std::vector<juce::TextButton*> bankCompareBtns; // v0.84
    std::vector<int> bankCompareBtnView, bankCompareBtnStem; // v0.84
    juce::StringArray bankCustomGenres; // v0.84: vocabulario de generos (del editor, persistido)
    juce::StringArray bankElementItems; // v0.84: items actuales del filtro de elementos
    juce::TextButton bankAddGenreBtn; // v0.84: '+' junto al filtro de generos
    juce::LookAndFeel* bankMenuLF = nullptr;
    juce::TextButton bankBtn;
    juce::TextEditor bankSearchBox;
    SubtleCombo bankGenreBox, bankElementBox;
    juce::Viewport bankViewport;
    juce::Component bankContent;
    bool bankListenerAdded = false;
    std::vector<juce::Component*> bankHeaders, bankStemRows;
    std::vector<int> bankHeaderView, bankStemView, bankStemStem;
    std::vector<juce::TextButton*> bankGripBtns, bankLoadBtns;
    std::vector<int> bankGripView, bankLoadEntry;
    std::vector<BankWaveView*> bankWaveViews; // v0.84
    std::vector<int> bankWaveView, bankWaveStem, bankPlayView, bankPlayStem; // v0.84
    int bankDragKind = 0; // 1 = grip Todos, 2 = fila de stem, 3 = header de cancion
    int bankDragView = -1, bankDragStem = -1;

    void refresh()
    {
        renameEditor.reset(); // v0.84: antes de removeAllChildren (si no, borra el editor y el unique_ptr queda colgado)
        renameIdx = -1;
        dragCandidate = -1;
        bankDragKind = 0;
        externalDragStarted = false;
        bankBtn.onClick = [this] { setBankView (! bankView); };

        if (bankView)
        {
            refreshBankView();
            resized();
            return;
        }

        removeAllChildren();
        soloBtns.clear();
        muteBtns.clear();
        nameBtns.clear();

        titleLbl.setFont (juce::Font (juce::FontOptions (15.0f)));
        titleLbl.setColour (juce::Label::textColourId, juce::Colour (0xffece5d3));
        titleLbl.setText (scUtf8 ("Stems") + (refName.isNotEmpty() ? juce::String (" - ") + refName : juce::String()),
                          juce::dontSendNotification);
        infoLbl.setFont (juce::Font (juce::FontOptions (12.0f)));
        infoLbl.setColour (juce::Label::textColourId, juce::Colour (0xffa89f8d));
        infoLbl.setText (hasEntry ? originText
                                  : (refName.isNotEmpty() ? scUtf8 ("Sin stems en el banco para esta referencia")
                                                          : scUtf8 ("Carga una referencia primero")),
                         juce::dontSendNotification);
        addAndMakeVisible (titleLbl);
        addAndMakeVisible (infoLbl);

        bankBtn.setButtonText (scUtf8 ("Banco"));
        bankBtn.setTooltip (scUtf8 ("Explorar el banco de stems guardados (todas las canciones)"));
        bankBtn.setClickingTogglesState (false);
        bankBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b2b));
        bankBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffd7d7d7));
        bankBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        addAndMakeVisible (bankBtn);
        titleLbl.setInterceptsMouseClicks (false, false); // el arrastre lo maneja el popup
        infoLbl.setInterceptsMouseClicks (false, false);

        masterBtn.setButtonText (masterOn ? scUtf8 ("Audicion de stems: ON") : scUtf8 ("Audicion de stems: OFF"));
        masterBtn.setEnabled (hasEntry);
        masterBtn.setClickingTogglesState (true);
        masterBtn.setToggleState (masterOn, juce::dontSendNotification);
        masterBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b2b));
        masterBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffff9f1a));
        masterBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffd7d7d7));
        masterBtn.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff201405));
        masterBtn.onClick = [this] { if (onMaster) onMaster(); };
        addAndMakeVisible (masterBtn);

        attachBtn.setButtonText (hasEntry ? scUtf8 ("Reemplazar multitrack adjunto...")
                                          : scUtf8 ("Adjuntar multitrack..."));
        attachBtn.setEnabled (refName.isNotEmpty());
        attachBtn.onClick = [this] { if (onAttach) onAttach(); };
        addAndMakeVisible (attachBtn);

        closeBtn.setButtonText (scUtf8 ("Cerrar"));
        closeBtn.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (closeBtn);

        // v0.84: grip para arrastrar TODOS los stems afuera (FL, explorador...)
        dragAllBtn.setButtonText (scUtf8 ("Todos"));
        dragAllBtn.setTooltip (scUtf8 ("Arrastrar a FL: lleva todos los stems de esta cancion a la playlist"));
        dragAllBtn.setClickingTogglesState (false);
        dragAllBtn.setEnabled (hasEntry && ! allFiles.empty());
        dragAllBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b2b));
        dragAllBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffd7d7d7));
        dragAllBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        dragAllBtn.addMouseListener (this, true); // el drag externo arranca desde mouseDrag
        addAndMakeVisible (dragAllBtn);

        const bool anySoloNow = anySolo();
        for (int i = 0; i < int (labels.size()); ++i)
        {
            const int idx = i;
            const bool isSolo = idx < int (soloStates.size()) && soloStates[size_t (idx)] != 0;
            const juce::Colour btnOff (0xff2b2b2b), btnTxtOff (0xffd7d7d7);
            const juce::Colour soloOn (0xffff9f1a), muteOn (0xffd8443c), txtOnDark (0xff201405);

            auto solo = std::make_unique<juce::TextButton> (scUtf8 ("S"));
            solo->setTooltip (scUtf8 ("Solo: incluir/quitar este stem del solo (puede haber varios solos a la vez). Shift+clic: solo este stem"));
            solo->setClickingTogglesState (true);
            solo->setToggleState (isSolo, juce::dontSendNotification);
            solo->setEnabled (hasEntry && masterOn);
            solo->setColour (juce::TextButton::buttonColourId, btnOff);
            solo->setColour (juce::TextButton::buttonOnColourId, soloOn);
            solo->setColour (juce::TextButton::textColourOffId, btnTxtOff);
            solo->setColour (juce::TextButton::textColourOnId, txtOnDark);
            solo->onClick = [this, idx] { if (onSolo) onSolo (idx, juce::ModifierKeys::getCurrentModifiers().isShiftDown()); };
            addAndMakeVisible (*solo);
            soloBtns.push_back (std::move (solo));

            auto name = std::make_unique<juce::TextButton>();
            name->setButtonText (labels[size_t (i)]);
            name->setTooltip (scUtf8 ("Solo: incluir/quitar este stem del solo. Shift+clic: solo este stem. Doble clic o clic derecho: renombrar. Arrastrar: llevar el stem a FL"));
            name->addMouseListener (this, true); // v0.84: doble clic = editor de nombre; clic derecho = menu de partes
            name->setClickingTogglesState (true);
            name->setToggleState (isSolo, juce::dontSendNotification);
            name->setEnabled (hasEntry && masterOn);
            name->setColour (juce::TextButton::buttonColourId, btnOff);
            name->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff8a5a1a));
            name->setColour (juce::TextButton::textColourOffId, btnTxtOff);
            name->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
            name->onClick = [this, idx] { if (onSolo) onSolo (idx, juce::ModifierKeys::getCurrentModifiers().isShiftDown()); };
            addAndMakeVisible (*name);
            nameBtns.push_back (std::move (name));

            auto mute = std::make_unique<juce::TextButton> (scUtf8 ("M"));
            mute->setTooltip (scUtf8 ("Silenciar/restaurar este stem. Shift+clic: mutear solo este y limpiar los solos"));
            const bool muted = ! anySoloNow && idx < int (gains.size()) && gains[size_t (idx)] <= 0.0f;
            mute->setClickingTogglesState (true);
            mute->setToggleState (muted, juce::dontSendNotification);
            mute->setEnabled (hasEntry && masterOn); // con solo activo, M pelado se ignora (ver editor); Shift+M si actua
            mute->setColour (juce::TextButton::buttonColourId, btnOff);
            mute->setColour (juce::TextButton::buttonOnColourId, muteOn);
            mute->setColour (juce::TextButton::textColourOffId, btnTxtOff);
            mute->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
            mute->onClick = [this, idx] { if (onMute) onMute (idx, juce::ModifierKeys::getCurrentModifiers().isShiftDown()); };
            addAndMakeVisible (*mute);
            muteBtns.push_back (std::move (mute));
        }

        // Fase 1a.1: ajuste fino manual del desplazamiento (se guarda por cancion).
        offsetLbl.setFont (juce::Font (juce::FontOptions (12.0f)));
        offsetLbl.setJustificationType (juce::Justification::centred);
        offsetLbl.setColour (juce::Label::textColourId, juce::Colour (0xffa89f8d));
        {
            const double srUse = sampleRate > 0.0 ? sampleRate : 44100.0;
            offsetLbl.setText (hasEntry ? juce::String::formatted (scUtf8 ("Ajuste fino: %+lld samples (%+.3f s)"),
                                                                   (long long) offsetSamples,
                                                                   double (offsetSamples) / srUse)
                                        : scUtf8 ("Ajuste fino: -"),
                               juce::dontSendNotification);
        }
        addAndMakeVisible (offsetLbl);
        offsetLbl.setInterceptsMouseClicks (false, false);

        // Slider absoluto de desplazamiento (+-60 s alrededor del offset
        // actual; el rango se recentra en cada refresh). Los cambios se
        // confirman con debounce en el editor (ver commitPendingStemOffset).
        {
            const double srUse2 = sampleRate > 0.0 ? sampleRate : 44100.0;
            const double offSec = double (offsetSamples) / srUse2;
            offsetSlider.setSliderStyle (juce::Slider::LinearHorizontal);
            offsetSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
            offsetSlider.setRange (offSec - 60.0, offSec + 60.0, 0.001);
            offsetSlider.setValue (offSec, juce::dontSendNotification);
            offsetSlider.setTextValueSuffix (" s");
            offsetSlider.setTooltip (scUtf8 ("Desplazar todos los stems (segundos; tambien acepta texto). Sync del panel de referencias mueve referencia y stems juntos: no cancela este desplazamiento, se suma."));
            offsetSlider.setEnabled (hasEntry);
            offsetSlider.setColour (juce::Slider::thumbColourId, juce::Colour (0xffff9f1a));
            offsetSlider.setColour (juce::Slider::trackColourId, juce::Colour (0xff4a4234));
            offsetSlider.onValueChange = [this] { if (onOffsetSliderSeconds) onOffsetSliderSeconds (offsetSlider.getValue()); };
            offsetSlider.onDragStart = [this] { offsetSliderDragging = true; };
            offsetSlider.onDragEnd = [this] { offsetSliderDragging = false; if (onOffsetSliderDragEnd) onOffsetSliderDragEnd(); };
            addAndMakeVisible (offsetSlider);
        }

        auto setupNudge = [this] (juce::TextButton& b, const char* txt, const char* tip)
        {
            b.setButtonText (scUtf8 (txt));
            b.setTooltip (scUtf8 (tip));
            b.setEnabled (hasEntry);
            b.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b2b));
            b.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffd7d7d7));
            addAndMakeVisible (b);
        };
        setupNudge (nudgeM10ms, "-10 ms", "Mover stems 10 ms antes");
        setupNudge (nudgeM1ms, "-1 ms", "Mover stems 1 ms antes");
        setupNudge (nudgeM1, "-1", "Mover stems 1 sample antes");
        setupNudge (nudgeP1, "+1", "Mover stems 1 sample despues");
        setupNudge (nudgeP1ms, "+1 ms", "Mover stems 1 ms despues");
        setupNudge (nudgeP10ms, "+10 ms", "Mover stems 10 ms despues");
        nudgeM10ms.onClick = [this] { if (onNudgeMs) onNudgeMs (-10.0); };
        nudgeM1ms.onClick = [this] { if (onNudgeMs) onNudgeMs (-1.0); };
        nudgeM1.onClick = [this] { if (onNudgeSamples) onNudgeSamples (-1); };
        nudgeP1.onClick = [this] { if (onNudgeSamples) onNudgeSamples (1); };
        nudgeP1ms.onClick = [this] { if (onNudgeMs) onNudgeMs (1.0); };
        nudgeP10ms.onClick = [this] { if (onNudgeMs) onNudgeMs (10.0); };
        setupNudge (nudgeM1s, "-1 s", "Mover stems 1 segundo antes");
        setupNudge (nudgeM100ms, "-100 ms", "Mover stems 100 ms antes");
        setupNudge (nudgeP100ms, "+100 ms", "Mover stems 100 ms despues");
        setupNudge (nudgeP1s, "+1 s", "Mover stems 1 segundo despues");
        nudgeM1s.onClick = [this] { if (onNudgeMs) onNudgeMs (-1000.0); };
        nudgeM100ms.onClick = [this] { if (onNudgeMs) onNudgeMs (-100.0); };
        nudgeP100ms.onClick = [this] { if (onNudgeMs) onNudgeMs (100.0); };
        nudgeP1s.onClick = [this] { if (onNudgeMs) onNudgeMs (1000.0); };

        recalcBtn.setButtonText (scUtf8 ("Recalcular alineacion automatica"));
        recalcBtn.setTooltip (scUtf8 ("Vuelve a calcular el desplazamiento desde cero"));
        recalcBtn.setEnabled (hasEntry);
        recalcBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b2b));
        recalcBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffd7d7d7));
        recalcBtn.onClick = [this] { if (onRecalc) onRecalc(); };
        addAndMakeVisible (recalcBtn);

        // Fase 1b: generacion de stems IA (Fission Small) en background.
        aiBtn.setButtonText (aiHasUserEntry ? scUtf8 ("Stems IA: ya hay multitrack de usuario")
                                            : scUtf8 ("Generar stems IA (Fission Small)..."));
        aiBtn.setTooltip (scUtf8 ("Separa la referencia con Stem Fission v1-Small (pack ONNX externo) y guarda los stems en el banco"));
        aiBtn.setEnabled (refName.isNotEmpty() && ! aiRunning && ! aiHasUserEntry);
        aiBtn.setClickingTogglesState (false);
        aiBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b2b));
        aiBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffd7d7d7));
        aiBtn.onClick = [this] { if (onAiGenerate) onAiGenerate(); };
        addAndMakeVisible (aiBtn);

        aiLbl.setFont (juce::Font (juce::FontOptions (12.0f)));
        aiLbl.setJustificationType (juce::Justification::centred);
        aiLbl.setColour (juce::Label::textColourId, juce::Colour (0xffa89f8d));
        aiLbl.setText (aiStatusText.isNotEmpty() ? aiStatusText
                                                 : (aiRunning ? scUtf8 ("Generando stems IA...")
                                                              : (aiHasUserEntry ? scUtf8 ("El multitrack de usuario tiene precedencia sobre la IA.")
                                                                                : scUtf8 ("Motor IA: Stem Fission v1-Small (descarga automatica la primera vez)"))),
                       juce::dontSendNotification);
        addAndMakeVisible (aiLbl);
        aiLbl.setInterceptsMouseClicks (false, false);

        aiCancelBtn.setButtonText (scUtf8 ("Cancelar generacion"));
        aiCancelBtn.setTooltip (scUtf8 ("Detiene la generacion de stems IA (no se guarda nada)"));
        aiCancelBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b2b));
        aiCancelBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffd7d7d7));
        aiCancelBtn.onClick = [this] { if (onAiCancel) onAiCancel(); };
        addAndMakeVisible (aiCancelBtn);
        aiCancelBtn.setVisible (aiRunning);

        resized();
    }

    void setAiStatusText (const juce::String& txt)
    {
        aiStatusText = txt;
        aiLbl.setText (txt, juce::dontSendNotification);
    }

    void updateOffsetDisplay()
    {
        const double srUse = sampleRate > 0.0 ? sampleRate : 44100.0;
        offsetLbl.setText (hasEntry ? juce::String::formatted (scUtf8 ("Ajuste fino: %+lld samples (%+.3f s)"),
                                                               (long long) offsetSamples,
                                                               double (offsetSamples) / srUse)
                                    : scUtf8 ("Ajuste fino: -"),
                           juce::dontSendNotification);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff211d18));
        g.setColour (juce::Colour (0xff4a4234));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 8.0f, 1.0f);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (12, 10);

        if (bankView)
        {
            auto titleRowB = area.removeFromTop (22);
            bankBtn.setBounds (titleRowB.removeFromRight (56));
            titleRowB.removeFromLeft (6);
            titleLbl.setBounds (titleRowB);
            infoLbl.setBounds (area.removeFromTop (18));
            area.removeFromTop (4);
            auto filterRow = area.removeFromTop (26);
            bankElementBox.setBounds (filterRow.removeFromRight (118));
            filterRow.removeFromLeft (6);
            bankGenreBox.setBounds (filterRow.removeFromRight (118));
            filterRow.removeFromLeft (6);
            bankAddGenreBtn.setBounds (filterRow.removeFromRight (26)); // v0.84: '+' agregar genero
            filterRow.removeFromLeft (6);
            bankSearchBox.setBounds (filterRow);
            area.removeFromTop (6);
            bankViewport.setBounds (area);
            if (bankContent.getWidth() != juce::jmax (280, bankViewport.getWidth()))
                refreshBankRows();
            return;
        }

        auto titleRow = area.removeFromTop (22);
        dragAllBtn.setBounds (titleRow.removeFromRight (64));
        titleRow.removeFromLeft (6);
        bankBtn.setBounds (titleRow.removeFromRight (56));
        titleRow.removeFromLeft (6);
        titleLbl.setBounds (titleRow);
        infoLbl.setBounds (area.removeFromTop (18));
        area.removeFromTop (4);
        auto row = area.removeFromTop (28);
        masterBtn.setBounds (row.removeFromLeft (int (row.getWidth() * 0.55f)));
        row.removeFromLeft (8);
        attachBtn.setBounds (row);
        area.removeFromTop (6);
        for (int i = 0; i < int (soloBtns.size()); ++i)
        {
            auto r = area.removeFromTop (26);
            auto mr = r.removeFromRight (34);
            r.removeFromRight (6);
            auto sr = r.removeFromLeft (34);
            r.removeFromLeft (6);
            soloBtns[size_t (i)]->setBounds (sr);
            nameBtns[size_t (i)]->setBounds (r);
            muteBtns[size_t (i)]->setBounds (mr);
            area.removeFromTop (4);
        }
        area.removeFromTop (6);
        offsetLbl.setBounds (area.removeFromTop (18));
        area.removeFromTop (4);
        offsetSlider.setBounds (area.removeFromTop (26));
        area.removeFromTop (4);
        {
            auto cr = area.removeFromTop (26);
            juce::TextButton* cbtns[4] = { &nudgeM1s, &nudgeM100ms, &nudgeP100ms, &nudgeP1s };
            const int cwidths[4] = { 84, 84, 84, 84 };
            const int cgap = 6;
            int ctotal = cgap * 3;
            for (int wdt : cwidths)
                ctotal += wdt;
            auto crow = cr.withX (cr.getX() + (cr.getWidth() - ctotal) / 2);
            for (int i = 0; i < 4; ++i)
            {
                cbtns[i]->setBounds (crow.removeFromLeft (cwidths[i]));
                crow.removeFromLeft (cgap);
            }
        }
        area.removeFromTop (4);
        {
            auto nr = area.removeFromTop (26);
            juce::TextButton* btns[6] = { &nudgeM10ms, &nudgeM1ms, &nudgeM1, &nudgeP1, &nudgeP1ms, &nudgeP10ms };
            const int widths[6] = { 62, 58, 44, 44, 58, 62 };
            const int gap = 6;
            int total = gap * 5;
            for (int wdt : widths)
                total += wdt;
            auto row2 = nr.withX (nr.getX() + (nr.getWidth() - total) / 2);
            for (int i = 0; i < 6; ++i)
            {
                btns[i]->setBounds (row2.removeFromLeft (widths[i]));
                row2.removeFromLeft (gap);
            }
        }
        area.removeFromTop (4);
        recalcBtn.setBounds (area.removeFromTop (26));
        area.removeFromTop (6);
        aiBtn.setBounds (area.removeFromTop (26));
        area.removeFromTop (3);
        {
            auto aiRow = area.removeFromTop (18);
            if (aiCancelBtn.isVisible())
            {
                aiCancelBtn.setBounds (aiRow.removeFromRight (150));
                aiRow.removeFromRight (8);
            }
            aiLbl.setBounds (aiRow);
        }
        area.removeFromTop (4);
        closeBtn.setBounds (area.removeFromTop (26));
    }

    int idealHeight() const { return 212 + 53 + 60 + int (labels.size()) * 30; } // +53 IA (1b), +60 slider+gruesos (1b+)

    // Arrastrar el popup desde el titulo/fondo (los botones hijos conservan sus clicks).
    juce::Point<int> dragOffset;
    bool dragging = false;

    void mouseDown (const juce::MouseEvent& e) override
    {
        // v0.84: clic derecho sobre el nombre de un stem = menu de renombre
        if (e.mods.isRightButtonDown() && e.eventComponent != nullptr)
        {
            for (int i = 0; i < int (nameBtns.size()); ++i)
            {
                if (e.eventComponent == nameBtns[size_t (i)].get())
                {
                    showRenameMenu (i);
                    return;
                }
            }
        }

        if (e.mods.isLeftButtonDown() && e.eventComponent != nullptr)
        {
            if (e.eventComponent == &dragAllBtn)
            {
                dragCandidate = -2;
                dragStartPos = e.getPosition();
            }
            else
            {
                for (int i = 0; i < int (nameBtns.size()); ++i)
                {
                    if (e.eventComponent == nameBtns[size_t (i)].get())
                    {
                        dragCandidate = i;
                        dragStartPos = e.getPosition();
                        break;
                    }
                }
            }
        }

        if (bankView && e.mods.isLeftButtonDown() && e.eventComponent != nullptr)
        {
            bankDragKind = 0;
            for (size_t i = 0; i < bankGripBtns.size(); ++i)
                if (e.eventComponent == bankGripBtns[i])
                {
                    bankDragKind = 1;
                    bankDragView = bankGripView[i];
                    bankDragStem = -1;
                    dragStartScreen = e.getScreenPosition();
                    break;
                }
            if (bankDragKind == 0)
                for (size_t i = 0; i < bankStemRows.size(); ++i)
                    if (e.eventComponent == bankStemRows[i])
                    {
                        bankDragKind = 2;
                        bankDragView = bankStemView[i];
                        bankDragStem = bankStemStem[i];
                        dragStartScreen = e.getScreenPosition();
                        break;
                    }
            if (bankDragKind == 0)
                for (size_t i = 0; i < bankHeaders.size(); ++i)
                    if (e.eventComponent == bankHeaders[i])
                    {
                        bankDragKind = 3;
                        bankDragView = bankHeaderView[i];
                        bankDragStem = -1;
                        dragStartScreen = e.getScreenPosition();
                        break;
                    }
        }

        if (e.mods.isLeftButtonDown() && e.eventComponent == this)
        {
            dragging = true;
            dragOffset = e.getPosition();
        }
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (e.eventComponent == nullptr)
            return;
        for (int i = 0; i < int (nameBtns.size()); ++i)
        {
            if (e.eventComponent == nameBtns[size_t (i)].get())
            {
                openRenameEditor (i);
                return;
            }
        }
    }

    void cancelRenameEditor()
    {
        renameEditor.reset();
        renameIdx = -1;
    }

    void commitRename (bool apply)
    {
        if (renameEditor == nullptr)
            return;
        const juce::String txt = renameEditor->getText().trim();
        const int idx = renameIdx;
        cancelRenameEditor();
        if (apply && idx >= 0 && onRename)
            onRename (idx, txt);
    }

    void openRenameEditor (int idx)
    {
        cancelRenameEditor();
        if (idx < 0 || idx >= int (nameBtns.size()))
            return;
        renameIdx = idx;
        renameEditor = std::make_unique<juce::TextEditor>();
        renameEditor->setMultiLine (false); // una sola linea
        renameEditor->setJustification (juce::Justification::centredLeft);
        renameEditor->setFont (juce::Font (14.0f));
        renameEditor->setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff1a1a1a));
        renameEditor->setColour (juce::TextEditor::textColourId, juce::Colour (0xffececec));
        renameEditor->setColour (juce::TextEditor::outlineColourId, juce::Colour (0xffff9f1a));
        renameEditor->setText (idx < int (labels.size()) ? labels[size_t (idx)] : juce::String());
        renameEditor->setBounds (nameBtns[size_t (idx)]->getBounds().expanded (2, 2));
        renameEditor->onReturnKey = [this] { juce::Component::SafePointer<StemBankPopup> safe (this); juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->commitRename (true); }); };
        renameEditor->onEscapeKey = [this] { juce::Component::SafePointer<StemBankPopup> safe (this); juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->commitRename (false); }); };
        renameEditor->onFocusLost = [this] { juce::Component::SafePointer<StemBankPopup> safe (this); juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->commitRename (true); }); };
        addAndMakeVisible (*renameEditor);
        renameEditor->grabKeyboardFocus();
        renameEditor->selectAll();
    }

    void showRenameMenu (int idx)
    {
        if (idx < 0 || idx >= int (nameBtns.size()) || ! hasEntry)
            return;
        cancelRenameEditor();
        static const char* partNames[] = { "Sub", "Kick", "Bass", "Snare", "Hi-hat", "Clap", "Cymbal", "Percussion-High", "Percussion-Low", "Vocals", "Background Vx", "Lead", "Pad", "Piano / Keys", "Guitar-Lead", "Guitar-Rhythm", "FX", "Otro" };
        juce::PopupMenu menu;
        if (renameMenuLF != nullptr)
            menu.setLookAndFeel (renameMenuLF);
        const juce::String current = idx < int (labels.size()) ? labels[size_t (idx)] : juce::String();
        menu.addItem (9001, scUtf8 ("Escribir nombre..."));
        menu.addSeparator();
        for (int i = 0; i < 18; ++i)
            menu.addItem (100 + i, partNames[i], true, current.equalsIgnoreCase (partNames[i]));
        juce::Component::SafePointer<StemBankPopup> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (nameBtns[size_t (idx)].get()),
                            [safe, idx] (int result)
                            {
                                if (safe == nullptr)
                                    return;
                                if (result == 9001)
                                    safe->openRenameEditor (idx);
                                else if (result >= 100 && result < 118 && safe->onRename != nullptr)
                                    safe->onRename (idx, partNames[result - 100]);
                            });
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (bankView && bankDragKind != 0 && ! externalDragStarted
            && e.getScreenPosition().getDistanceFrom (dragStartScreen) > 6.0f)
        {
            startBankDrag();
            return;
        }

        // v0.84: drag externo (a FL) desde el nombre de un stem o desde el grip "Todos"
        if (dragCandidate != -1 && ! externalDragStarted
            && e.getPosition().getDistanceFrom (dragStartPos) > 6.0f)
        {
            startExternalDrag();
            return;
        }

        if (! dragging || getParentComponent() == nullptr)
            return;
        auto* parent = getParentComponent();
        const auto mouseInParent = getPosition() + e.getPosition();
        const auto newPos = mouseInParent - dragOffset;
        setTopLeftPosition (juce::jlimit (-(getWidth() - 80), parent->getWidth() - 80, newPos.x),
                            juce::jlimit (0, juce::jmax (0, parent->getHeight() - 24), newPos.y));
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        // v0.84: clic (sin arrastre) en la vista Banco: header expande, fila de stem carga la cancion
        if (bankView && bankDragKind != 0 && ! externalDragStarted
            && e.getScreenPosition().getDistanceFrom (dragStartScreen) <= 6.0f)
        {
            if (bankDragKind == 3)
            {
                bankExpanded = bankExpanded == bankDragView ? -1 : bankDragView;
                refreshBankRows();
                resized();
            }
            else if (bankDragKind == 2 && bankDragView >= 0 && bankDragView < int (bankEntries.size()))
            {
                if (onBankLoad)
                    onBankLoad (bankEntries[size_t (bankDragView)].entryIndex);
            }
        }

        dragging = false;
        dragCandidate = -1;
        bankDragKind = 0;
        externalDragStarted = false;
    }

    void startExternalDrag()
    {
        externalDragStarted = true;
        juce::StringArray files;
        if (dragCandidate == -2)
        {
            for (auto& f : allFiles)
                if (f.existsAsFile())
                    files.add (f.getFullPathName());
        }
        else if (dragCandidate >= 0 && dragCandidate < int (rowFiles.size()))
        {
            const auto& f = rowFiles[size_t (dragCandidate)];
            if (f.existsAsFile())
                files.add (f.getFullPathName());
        }
        if (files.isEmpty())
            return;
        if (onExternalDrag != nullptr)
            onExternalDrag (files);
        else
            juce::DragAndDropContainer::performExternalDragDropOfFiles (files, false, this);
    }

    void startBankDrag()
    {
        externalDragStarted = true;
        juce::StringArray files;
        if (bankDragView >= 0 && bankDragView < int (bankEntries.size()))
        {
            const auto& v = bankEntries[size_t (bankDragView)];
            if (bankDragKind == 2)
            {
                if (bankDragStem >= 0 && bankDragStem < int (v.stemFiles.size())
                    && v.stemFiles[size_t (bankDragStem)].existsAsFile())
                    files.add (v.stemFiles[size_t (bankDragStem)].getFullPathName());
            }
            else
            {
                for (const auto& f : v.stemFiles)
                    if (f.existsAsFile())
                        files.add (f.getFullPathName());
            }
        }
        if (files.isEmpty())
            return;
        if (onExternalDrag != nullptr)
            onExternalDrag (files);
        else
            juce::DragAndDropContainer::performExternalDragDropOfFiles (files, false, this);
    }

    void setBankView (bool vb)
    {
        bankView = vb;
        if (! vb && onBankPreviewStop)
            onBankPreviewStop(); // v0.84: salir del Banco corta la preview
        if (auto* p = getParentComponent())
        {
            const int wantH = vb ? juce::jmin (560, juce::jmax (240, p->getHeight() - 24))
                                 : idealHeight();
            setSize (getWidth(), juce::jmax (200, wantH));
            setTopLeftPosition (juce::jlimit (0, juce::jmax (0, p->getWidth() - getWidth()), getX()),
                                juce::jlimit (0, juce::jmax (0, p->getHeight() - getHeight()), getY()));
        }
        refresh();
    }

    void refreshBankView()
    {
        // Ocultar los controles de la vista Cancion (quedan como hijos invisibles).
        masterBtn.setVisible (false);
        attachBtn.setVisible (false);
        closeBtn.setVisible (false);
        recalcBtn.setVisible (false);
        aiBtn.setVisible (false);
        aiLbl.setVisible (false);
        aiCancelBtn.setVisible (false);
        offsetLbl.setVisible (false);
        offsetSlider.setVisible (false);
        dragAllBtn.setVisible (false);
        juce::TextButton* nudgeAll[] = { &nudgeM10ms, &nudgeM1ms, &nudgeM1, &nudgeP1, &nudgeP1ms, &nudgeP10ms,
                                         &nudgeM1s, &nudgeM100ms, &nudgeP100ms, &nudgeP1s };
        for (auto* b : nudgeAll)
            b->setVisible (false);
        for (auto& b : soloBtns) b->setVisible (false);
        for (auto& b : muteBtns) b->setVisible (false);
        for (auto& b : nameBtns) b->setVisible (false);

        if (bankBtn.getParentComponent() == nullptr)
            addAndMakeVisible (bankBtn);
        bankBtn.setButtonText (scUtf8 ("Volver"));
        bankBtn.setTooltip (scUtf8 ("Volver a la cancion actual"));
        bankBtn.setClickingTogglesState (false);
        bankBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b2b));
        bankBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffd7d7d7));
        bankBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        bankBtn.setVisible (true);

        titleLbl.setText (scUtf8 ("Banco de stems"), juce::dontSendNotification);

        ensureBankChrome();
        refreshBankRows();
    }

    void ensureBankChrome()
    {
        if (bankSearchBox.getParentComponent() == nullptr)
        {
            bankSearchBox.setMultiLine (false);
            bankSearchBox.setTextToShowWhenEmpty (scUtf8 ("Buscar cancion..."), juce::Colour (0xff8a8378));
            bankSearchBox.setFont (juce::Font (juce::FontOptions (13.0f)));
            bankSearchBox.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff232323));
            bankSearchBox.setColour (juce::TextEditor::textColourId, juce::Colour (0xffececec));
            bankSearchBox.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff3a3a3a));
            bankSearchBox.onTextChange = [this] { bankSearch = bankSearchBox.getText(); refreshBankRows(); };
            addAndMakeVisible (bankSearchBox);
        }
        bankSearchBox.setVisible (true);

        if (bankGenreBox.getParentComponent() == nullptr)
        {
            if (bankMenuLF != nullptr)
                bankGenreBox.popupLookAndFeel = bankMenuLF;
            bankGenreBox.setTooltip (scUtf8 ("Filtrar por genero"));
            bankGenreBox.onChange = [this] { bankGenre = bankGenreBox.getText(); refreshBankRows(); };
            addAndMakeVisible (bankGenreBox);
        }
        bankGenreBox.setVisible (true);

        if (bankAddGenreBtn.getParentComponent() == nullptr) // v0.84
        {
            bankAddGenreBtn.setButtonText ("+");
            bankAddGenreBtn.setTooltip (scUtf8 ("Agregar un genero al filtro"));
            bankAddGenreBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b2b));
            bankAddGenreBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffd7d7d7));
            bankAddGenreBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
            bankAddGenreBtn.onClick = [this] { if (onBankAddGenre) onBankAddGenre(); };
            addAndMakeVisible (bankAddGenreBtn);
        }
        bankAddGenreBtn.setVisible (true);

        if (bankElementBox.getParentComponent() == nullptr)
        {
            if (bankMenuLF != nullptr)
                bankElementBox.popupLookAndFeel = bankMenuLF;
            bankElementBox.setTooltip (scUtf8 ("Filtrar por elemento (parte)"));
            bankElementBox.onChange = [this] { bankElement = bankElementBox.getText(); refreshBankRows(); };
            bankElementBox.addItemList ({ "Todos", "Sub", "Kick", "Bass", "Snare", "Hi-hat", "Clap", "Cymbal",
                                          "Percussion-High", "Percussion-Low", "Vocals", "Background Vx", "Lead", "Pad",
                                          "Piano / Keys", "Guitar-Lead", "Guitar-Rhythm", "FX", "Otro" }, 1);
            bankElementBox.setSelectedId (1, juce::dontSendNotification);
            addAndMakeVisible (bankElementBox);
        }
        bankElementBox.setVisible (true);

        if (bankViewport.getParentComponent() == nullptr)
        {
            bankViewport.setScrollBarsShown (true, false);
            bankViewport.setViewedComponent (&bankContent, false);
            addAndMakeVisible (bankViewport);
        }
        bankViewport.setVisible (true);

        if (! bankListenerAdded)
        {
            bankContent.addMouseListener (this, true);
            bankListenerAdded = true;
        }
    }

    void refreshBankRows()
    {
        bankContent.deleteAllChildren();
        bankGripBtns.clear(); bankGripView.clear();
        bankLoadBtns.clear(); bankLoadEntry.clear();
        bankHeaders.clear(); bankHeaderView.clear();
        bankStemRows.clear(); bankStemView.clear(); bankStemStem.clear();
        bankEditBtns.clear(); bankEditView.clear();
        bankTrashBtns.clear(); bankTrashView.clear();
        bankPlayBtns.clear(); bankPlayView.clear(); bankPlayStem.clear();
        bankStemTrashBtns.clear();
        bankWaveViews.clear(); bankWaveView.clear(); bankWaveStem.clear();
        bankCompareBtns.clear(); bankCompareBtnView.clear(); bankCompareBtnStem.clear();

        // Generos disponibles (se reconstruyen solo si cambio el conjunto)
        {
            juce::StringArray gs;
            auto addGenreItem = [&gs] (const juce::String& g)
            {
                const juce::String t = g.trim();
                if (t.isEmpty())
                    return;
                for (auto& e : gs)
                    if (e.equalsIgnoreCase (t))
                        return;
                gs.add (t);
            };
            for (auto& v : bankEntries)
                addGenreItem (v.genre);
            for (auto& g : bankCustomGenres)
                addGenreItem (g);
            gs.sort (true);
            juce::StringArray items { "Todos" };
            for (auto& g : gs)
                items.add (g);
            if (items != bankGenreItems)
            {
                bankGenreItems = items;
                bankGenreBox.clear (juce::dontSendNotification);
                bankGenreBox.addItemList (items, 1);
                int sel = 1;
                for (int i = 0; i < items.size(); ++i)
                    if (items[i].equalsIgnoreCase (bankGenre))
                        sel = i + 1;
                bankGenreBox.setSelectedId (sel, juce::dontSendNotification);
            }
        }

        // v0.84: filtro de elementos = canonicos + nombres reales del banco
        // (los renombrados aparecen solos), sin distinguir mayusculas.
        {
            static const juce::StringArray canonical { "Sub", "Kick", "Bass", "Snare", "Hi-hat", "Clap", "Cymbal",
                                                        "Percussion-High", "Percussion-Low", "Vocals", "Background Vx",
                                                        "Lead", "Pad", "Piano / Keys", "Guitar-Lead",
                                                        "Guitar-Rhythm", "FX", "Otro" };
            juce::StringArray items { "Todos" };
            for (auto& c : canonical)
                items.add (c);
            juce::StringArray extras;
            for (auto& v : bankEntries)
            {
                for (auto& sn : v.stemNames)
                {
                    const juce::String t = sn.trim();
                    if (t.isEmpty())
                        continue;
                    bool known = false;
                    for (auto& c : canonical)
                        if (t.equalsIgnoreCase (c)) { known = true; break; }
                    if (known)
                        continue;
                    bool dup = false;
                    for (auto& e2 : extras)
                        if (e2.equalsIgnoreCase (t)) { dup = true; break; }
                    if (! dup)
                        extras.add (t);
                }
            }
            extras.sort (true);
            for (auto& e2 : extras)
                items.add (e2);
            if (items != bankElementItems)
            {
                bankElementItems = items;
                bankElementBox.clear (juce::dontSendNotification);
                bankElementBox.addItemList (items, 1);
                int sel = 1;
                for (int i = 0; i < items.size(); ++i)
                    if (items[i].equalsIgnoreCase (bankElement))
                        sel = i + 1;
                bankElementBox.setSelectedId (sel, juce::dontSendNotification);
            }
        }

        std::vector<int> visible;
        for (int i = 0; i < int (bankEntries.size()); ++i)
        {
            const auto& v = bankEntries[size_t (i)];
            if (! bankGenre.equalsIgnoreCase ("Todos") && ! v.genre.equalsIgnoreCase (bankGenre))
                continue;
            if (bankSearch.isNotEmpty() && ! v.name.containsIgnoreCase (bankSearch))
                continue;
            if (! bankElement.equalsIgnoreCase ("Todos"))
            {
                bool has = false;
                for (auto& sn : v.stemNames)
                    if (sn.containsIgnoreCase (bankElement)) { has = true; break; }
                if (! has)
                    continue;
            }
            visible.push_back (i);
        }

        const int w = juce::jmax (280, bankViewport.getWidth()); // v0.84
        int y = 0;
        for (int vi : visible)
        {
            const auto& v = bankEntries[size_t (vi)];
            auto* head = new juce::Component();
            bankContent.addAndMakeVisible (head);
            head->setBounds (2, y, w - 4, 38);

            auto* nameLbl = new juce::Label ({}, v.name);
            nameLbl->setFont (juce::Font (14.0f, juce::Font::bold));
            nameLbl->setColour (juce::Label::textColourId, juce::Colour (0xffece5d3));
            nameLbl->setInterceptsMouseClicks (false, false);
            nameLbl->setBounds (8, 2, w - 238, 18);
            head->addAndMakeVisible (nameLbl);

            juce::String sub = v.genre;
            if (v.origin == "user")
                sub += (sub.isEmpty() ? juce::String() : juce::String (" - ")) + scUtf8 ("multitrack de usuario");
            else if (v.origin.startsWith ("ai:"))
                sub += (sub.isEmpty() ? juce::String() : juce::String (" - ")) + scUtf8 ("stems IA");
            sub += (sub.isEmpty() ? juce::String() : juce::String (" - ")) + juce::String (int (v.stemNames.size())) + scUtf8 (" stems");
            if (! v.hasRef)
                sub += scUtf8 (" - sin referencia vinculada");
            auto* subLbl = new juce::Label ({}, sub);
            subLbl->setFont (juce::Font (juce::FontOptions (11.0f)));
            subLbl->setColour (juce::Label::textColourId, juce::Colour (0xffa89f8d));
            subLbl->setInterceptsMouseClicks (false, false);
            subLbl->setBounds (8, 20, w - 238, 14);
            head->addAndMakeVisible (subLbl);

            auto* loadBtn = new juce::TextButton (scUtf8 ("Cargar"));
            loadBtn->setEnabled (v.hasRef);
            loadBtn->setTooltip (v.hasRef ? scUtf8 ("Cargar esta cancion (referencia + stems)")
                                          : scUtf8 ("Sin referencia vinculada: solo se pueden arrastrar los stems"));
            loadBtn->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b2b));
            loadBtn->setColour (juce::TextButton::textColourOffId, juce::Colour (0xffd7d7d7));
            loadBtn->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
            loadBtn->setBounds (w - 218, 7, 62, 24);
            const int entryIdxLoad = v.entryIndex;
            loadBtn->onClick = [this, entryIdxLoad] { if (onBankLoad) onBankLoad (entryIdxLoad); };
            head->addAndMakeVisible (loadBtn);
            bankLoadBtns.push_back (loadBtn);
            bankLoadEntry.push_back (entryIdxLoad);

            auto* grip = new juce::TextButton (scUtf8 ("Todos"));
            grip->setTooltip (scUtf8 ("Arrastrar a FL: todos los stems de esta cancion"));
            grip->setEnabled (! v.stemFiles.empty());
            grip->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b2b));
            grip->setColour (juce::TextButton::textColourOffId, juce::Colour (0xffd7d7d7));
            grip->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
            grip->setBounds (w - 150, 7, 62, 24);
            head->addAndMakeVisible (grip);
            bankGripBtns.push_back (grip);
            bankGripView.push_back (vi);

            auto* editBtn = new juce::TextButton (scUtf8 ("\xE2\x9C\x8E")); // lapiz
            editBtn->setTooltip (scUtf8 ("Editar esta cancion del banco (nombre y elementos)"));
            editBtn->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b2b));
            editBtn->setColour (juce::TextButton::textColourOffId, juce::Colour (0xffd7d7d7));
            editBtn->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
            editBtn->setBounds (w - 82, 7, 30, 24);
            const int editEntryIdx = v.entryIndex;
            editBtn->onClick = [this, editEntryIdx] { if (onBankEdit) onBankEdit (editEntryIdx); };
            head->addAndMakeVisible (editBtn);
            bankEditBtns.push_back (editBtn);
            bankEditView.push_back (vi);

            auto* delBtn = new juce::TextButton (scUtf8 ("\xF0\x9F\x97\xAF")); // tacho
            delBtn->setTooltip (scUtf8 ("Eliminar esta cancion del banco (todos sus elementos)"));
            delBtn->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b2b));
            delBtn->setColour (juce::TextButton::textColourOffId, juce::Colour (0xffd7d7d7));
            delBtn->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
            delBtn->setBounds (w - 46, 7, 30, 24);
            const int delEntryIdx = v.entryIndex;
            delBtn->onClick = [this, delEntryIdx] { if (onBankDeleteEntry) onBankDeleteEntry (delEntryIdx); };
            head->addAndMakeVisible (delBtn);
            bankTrashBtns.push_back (delBtn);
            bankTrashView.push_back (vi);

            bankHeaders.push_back (head);
            bankHeaderView.push_back (vi);
            y += 38;

            if (bankExpanded == vi)
            {
                for (int si2 = 0; si2 < int (v.stemNames.size()); ++si2)
                {
                    const juce::File stemFile = v.stemFiles[size_t (si2)];
                    const int stemEntryIdx = si2 < int (v.stemEntryIdx.size())
                                                 ? v.stemEntryIdx[size_t (si2)] : si2;
                    const int rowW = w - 20;

                    auto* row = new juce::Component();
                    bankContent.addAndMakeVisible (row);
                    row->setBounds (18, y, rowW, 50);

                    auto* lbl = new juce::Label ({}, v.stemNames[size_t (si2)]);
                    lbl->setFont (juce::Font (juce::FontOptions (13.0f)));
                    lbl->setColour (juce::Label::textColourId, juce::Colour (0xffececec));
                    lbl->setInterceptsMouseClicks (false, false);
                    lbl->setBounds (8, 1, juce::jmax (40, rowW - 166), 16);
                    row->addAndMakeVisible (lbl);

                    auto* cmpBtn = new juce::TextButton (scUtf8 ("Comparar")); // v0.84: comparar sin cargar la cancion
                    cmpBtn->setTooltip (scUtf8 ("Comparar contra este elemento del banco (sin cargar la cancion)"));
                    cmpBtn->setBounds (rowW - 150, 1, 104, 18);
                    const int cmpView = vi, cmpStem = si2;
                    const juce::File cmpFile = stemFile;
                    const juce::String cmpDisplay = v.name + " - " + v.stemNames[size_t (si2)];
                    cmpBtn->onClick = [this, cmpView, cmpStem, cmpFile, cmpDisplay]
                    {
                        const bool now = onBankCompareToggle ? onBankCompareToggle (cmpFile, cmpDisplay) : false;
                        bankCompareView = now ? cmpView : -1;
                        bankCompareStem = now ? cmpStem : -1;
                        updateBankCompareButtons();
                    };
                    row->addAndMakeVisible (cmpBtn);
                    bankCompareBtns.push_back (cmpBtn);
                    bankCompareBtnView.push_back (vi);
                    bankCompareBtnStem.push_back (si2);

                    auto* playBtn = new juce::TextButton (scUtf8 ("\xE2\x96\xB6")); // play
                    playBtn->setTooltip (scUtf8 ("Escuchar este elemento (preview)"));
                    playBtn->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b2b));
                    playBtn->setColour (juce::TextButton::textColourOffId, juce::Colour (0xffd7d7d7));
                    playBtn->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
                    playBtn->setBounds (6, 20, 24, 24);
                    const int playView = vi, playStem = si2;
                    const juce::File playFile = stemFile;
                    playBtn->onClick = [this, playView, playStem, playFile]
                    {
                        const bool now = onBankPreviewToggle ? onBankPreviewToggle (playFile) : false;
                        bankPreviewView = playView;
                        bankPreviewStem = playStem;
                        bankPreviewPlaying = now;
                        updateBankPlayButtons();
                        syncBankWavePositions();
                        if (now) startTimerHz (30); else stopTimer();
                    };
                    row->addAndMakeVisible (playBtn);
                    bankPlayBtns.push_back (playBtn);
                    bankPlayView.push_back (vi);
                    bankPlayStem.push_back (si2);

                    auto* wave = new BankWaveView();
                    wave->peaks = bankPeaksFor (stemFile);
                    wave->setBounds (36, 19, rowW - 84, 27);
                    const int waveView = vi, waveStem = si2;
                    const juce::File waveFile = stemFile;
                    wave->onSeek = [this, waveView, waveStem, waveFile] (float fr)
                    {
                        const bool now = onBankPreviewSeek ? onBankPreviewSeek (waveFile, double (fr)) : false;
                        bankPreviewView = waveView;
                        bankPreviewStem = waveStem;
                        bankPreviewPlaying = now;
                        updateBankPlayButtons();
                        syncBankWavePositions();
                        if (now) startTimerHz (30);
                    };
                    row->addAndMakeVisible (wave);
                    bankWaveViews.push_back (wave);
                    bankWaveView.push_back (vi);
                    bankWaveStem.push_back (si2);

                    auto* trashBtn = new juce::TextButton (scUtf8 ("\xF0\x9F\x97\xAF")); // tacho
                    trashBtn->setTooltip (scUtf8 ("Eliminar este elemento del banco"));
                    trashBtn->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b2b));
                    trashBtn->setColour (juce::TextButton::textColourOffId, juce::Colour (0xffd7d7d7));
                    trashBtn->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
                    trashBtn->setBounds (rowW - 40, 17, 26, 24);
                    const int trashEntryIdx = v.entryIndex;
                    trashBtn->onClick = [this, trashEntryIdx, stemEntryIdx]
                    {
                        if (onBankDeleteItem)
                            onBankDeleteItem (trashEntryIdx, stemEntryIdx);
                    };
                    row->addAndMakeVisible (trashBtn);
                    bankStemTrashBtns.push_back (trashBtn);

                    bankStemRows.push_back (row);
                    bankStemView.push_back (vi);
                    bankStemStem.push_back (si2);
                    y += 50;
                }
            }
            y += 4;
        }
        bankContent.setSize (w, juce::jmax (1, y));
        updateBankCompareButtons(); // v0.84: texto/color segun estado (incl. recien creados)

        infoLbl.setText (juce::String (int (visible.size())) + " de " + juce::String (int (bankEntries.size()))
                             + scUtf8 (" canciones en el banco - arrastrar = llevar a FL"),
                         juce::dontSendNotification);
    }

    // v0.84: playhead de la ondita en preview (Timer a 30 Hz solo mientras suena)
    void timerCallback() override
    {
        if (! bankPreviewPlaying)
        {
            stopTimer();
            return;
        }
        const bool still = onBankPreviewPlaying && onBankPreviewPlaying();
        const double frac = onBankPreviewFraction ? onBankPreviewFraction() : 0.0;
        syncBankWavePositions();
        if (! still || frac >= 1.0)
        {
            bankPreviewPlaying = false;
            stopTimer();
            updateBankPlayButtons();
            syncBankWavePositions();
        }
    }

    void updateBankPlayButtons()
    {
        const juce::String playGlyph = scUtf8 ("\xE2\x96\xB6");
        const juce::String pauseGlyph = scUtf8 ("\xE2\x9D\x9A\xE2\x9D\x9A");
        for (size_t i = 0; i < bankPlayBtns.size(); ++i)
        {
            const bool active = bankPreviewPlaying
                                 && i < bankPlayView.size() && bankPlayView[i] == bankPreviewView
                                 && i < bankPlayStem.size() && bankPlayStem[i] == bankPreviewStem;
            const juce::String want = active ? pauseGlyph : playGlyph;
            if (bankPlayBtns[i]->getButtonText() != want)
                bankPlayBtns[i]->setButtonText (want);
        }
    }

    void syncBankWavePositions()
    {
        const double frac = (bankPreviewView >= 0 && onBankPreviewFraction)
                                ? onBankPreviewFraction() : 0.0;
        for (size_t i = 0; i < bankWaveViews.size(); ++i)
        {
            const bool mine = i < bankWaveView.size() && bankWaveView[i] == bankPreviewView
                           && i < bankWaveStem.size() && bankWaveStem[i] == bankPreviewStem;
            if (mine)
            {
                bankWaveViews[i]->position = float (frac);
                bankWaveViews[i]->playing = bankPreviewPlaying;
            }
            else
            {
                bankWaveViews[i]->position = 0.0f;
                bankWaveViews[i]->playing = false;
            }
            bankWaveViews[i]->repaint();
        }
    }

    void updateBankCompareButtons() // v0.84
    {
        for (size_t i = 0; i < bankCompareBtns.size(); ++i)
        {
            const bool active = bankCompareView >= 0
                             && i < bankCompareBtnView.size() && bankCompareBtnView[i] == bankCompareView
                             && i < bankCompareBtnStem.size() && bankCompareBtnStem[i] == bankCompareStem;
            bankCompareBtns[i]->setButtonText (active ? scUtf8 ("Comparando") : scUtf8 ("Comparar"));
            bankCompareBtns[i]->setColour (juce::TextButton::buttonColourId,
                                           active ? juce::Colour (0xffff9f1a) : juce::Colour (0xff2b2b2b));
            bankCompareBtns[i]->setColour (juce::TextButton::textColourOffId,
                                           active ? juce::Colours::black : juce::Colour (0xffd7d7d7));
            bankCompareBtns[i]->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        }
    }

    void resetBankCompareDisplay() // v0.84
    {
        bankCompareView = -1;
        bankCompareStem = -1;
        updateBankCompareButtons();
    }

    void resetBankPreviewDisplay()
    {
        bankPreviewView = -1;
        bankPreviewStem = -1;
        bankPreviewPlaying = false;
        stopTimer();
        updateBankPlayButtons();
        for (auto* wv : bankWaveViews)
        {
            wv->position = 0.0f;
            wv->playing = false;
            wv->repaint();
        }
    }

    std::vector<float> bankPeaksFor (const juce::File& f)
    {
        const juce::String key = f.getFullPathName() + "|" + juce::String (f.getSize())
                               + "|" + juce::String (f.getLastModificationTime().toMilliseconds());
        const auto it = bankPeaksCache.find (key);
        if (it != bankPeaksCache.end())
            return it->second;
        std::vector<float> peaks;
        if (onBankPeaks)
            peaks = onBankPeaks (f);
        bankPeaksCache[key] = peaks;
        return peaks;
    }
};

struct LayoutChooser : public juce::Component
{
    std::array<LayoutTemplateDef, 6> templates {};
    std::function<void (int)> onPick;
    int hoverIdx = -1;

    juce::Rectangle<int> thumbRect (int i) const
    {
        const int margin = 16, gap = 14, cols = 3;
        const int panelW = juce::jmin (780, getWidth() - 24);
        const int thumbW = (panelW - 2 * margin - (cols - 1) * gap) / cols;
        const int thumbH = int (float (thumbW) * 0.60f);
        const int panelH = 46 + 2 * (thumbH + 24) + 30;
        const int px = juce::jmax (8, (getWidth() - panelW) / 2);
        const int py = juce::jmax (8, (getHeight() - panelH) / 2);
        return { px + margin + (i % cols) * (thumbW + gap),
                 py + 46 + (i / cols) * (thumbH + 24), thumbW, thumbH };
    }

    int hitThumb (int x, int y) const
    {
        for (int i = 0; i < 6; ++i)
            if (templates[size_t (i)].name[0] != 0 && thumbRect (i).contains (x, y))
                return i;
        return -1;
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff1a1815));
        const int panelW = juce::jmin (780, getWidth() - 24);
        const int thumbW = (panelW - 32 - 28) / 3;
        const int thumbH = int (float (thumbW) * 0.60f);
        const int panelH = 46 + 2 * (thumbH + 24) + 30;
        const juce::Rectangle<int> panel (juce::jmax (8, (getWidth() - panelW) / 2),
                                          juce::jmax (8, (getHeight() - panelH) / 2), panelW, panelH);
        g.setColour (juce::Colour (0xff211d18));
        g.fillRoundedRectangle (panel.toFloat(), 10.0f);
        g.setColour (juce::Colour (0xff4a4234));
        g.drawRoundedRectangle (panel.toFloat().reduced (0.5f), 10.0f, 1.0f);

        g.setColour (juce::Colour (0xffece5d3));
        g.setFont (15.0f);
        g.drawText (scUtf8 ("Sin módulos visibles — elegí un layout"),
                    juce::Rectangle<int> (panel.getX(), panel.getY() + 8, panelW, 22),
                    juce::Justification::centred, false);

        for (int i = 0; i < 6; ++i)
        {
            const auto& def = templates[size_t (i)];
            if (def.name[0] == 0) continue;
            const auto tr = thumbRect (i);
            const bool hov = i == hoverIdx;
            g.setColour (juce::Colour (0xff141311));
            g.fillRoundedRectangle (tr.toFloat(), 6.0f);
            for (int m = 0; m < 6; ++m)
            {
                if (! def.vis[size_t (m)]) continue;
                const auto nr = def.rects[size_t (m)];
                const juce::Rectangle<float> cell (tr.getX() + 5.0f + nr.getX() * float (tr.getWidth() - 10),
                                                   tr.getY() + 5.0f + nr.getY() * float (tr.getHeight() - 10),
                                                   nr.getWidth() * float (tr.getWidth() - 10),
                                                   nr.getHeight() * float (tr.getHeight() - 10));
                if (m == 3)
                {
                    g.setColour (juce::Colour (0xff4b3b1f));
                    g.fillRoundedRectangle (cell, 3.0f);
                    g.setColour (juce::Colour (0xffffb84d));
                    g.drawRoundedRectangle (cell, 3.0f, 1.2f);
                }
                else
                {
                    g.setColour (juce::Colour (0xff2c2822));
                    g.fillRoundedRectangle (cell, 3.0f);
                    g.setColour (juce::Colour (0xff6b6252));
                    g.drawRoundedRectangle (cell, 3.0f, 1.0f);
                }
            }
            g.setColour (hov ? juce::Colour (0xffffb84d) : juce::Colour (0xffa89f8d));
            g.setFont (11.5f);
            g.drawText (juce::String (def.name),
                        juce::Rectangle<int> (tr.getX(), tr.getBottom() + 3, tr.getWidth(), 16),
                        juce::Justification::centred, false);
            if (hov)
            {
                g.setColour (juce::Colour (0xffffb84d));
                g.drawRoundedRectangle (tr.toFloat().expanded (2.0f), 7.0f, 1.6f);
            }
        }

        g.setColour (juce::Colour (0xffa89f8d));
        g.setFont (11.5f);
        g.drawText (scUtf8 ("Click en un layout para aplicarlo · después podés mover y bloquear cada módulo desde su manija"),
                    juce::Rectangle<int> (panel.getX(), panel.getBottom() - 24, panelW, 16),
                    juce::Justification::centred, false);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int h = hitThumb (e.x, e.y);
        if (h != hoverIdx) { hoverIdx = h; repaint(); }
        setMouseCursor (h >= 0 ? juce::MouseCursor (juce::MouseCursor::PointingHandCursor)
                               : juce::MouseCursor (juce::MouseCursor::NormalCursor));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int h = hitThumb (e.x, e.y);
        if (h >= 0 && onPick) onPick (h);
    }
};

class GraphViewButton : public juce::TextButton
{
public:
    GraphViewButton() { setTooltip (scUtf8 ("Alternar vista de gráfico")); setTitle (scUtf8 ("Alternar vista de gráfico")); }
    void paintButton (juce::Graphics& g, bool hover, bool down) override
    {
        if (hover || down) { g.setColour (juce::Colour (0xff474747)); g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2), 4.0f); }
        g.setColour (juce::Colour (0xffe3e3e3));
        const float cx = getWidth() * 0.5f, cy = getHeight() * 0.5f, r = 7.0f, l = 4.0f;
        for (int sx : {-1, 1}) for (int sy : {-1, 1})
        {
            float x = cx + sx * r, y = cy + sy * r;
            g.drawLine (x, y, x - sx * l, y, 1.6f);
            g.drawLine (x, y, x, y - sy * l, 1.6f);
        }
    }
};

//==============================================================================
// BluPrint style bottom strip: eight reference slots plus an arrow handle that
// opens or closes the reference pane. Clicking the loaded slot toggles the
// pane, clicking another loaded slot switches comparison, and clicking an
// empty slot loads a file into it.
class ReferenceSlotBar : public juce::Component,
                         public juce::TooltipClient
{
public:
    explicit ReferenceSlotBar (SpectrumProcessor& p) : processor (p) {}

    juce::Colour accentColourValue = juce::Colour (0xff00e8ff); // acento del engranaje (default cian actual)

    std::function<void (int)> onSelectSlot;
    std::function<void (int)> onLoadSlot;
    std::function<void (int)> onRemoveSlot;
    std::function<void()> onTogglePane;
    std::function<void()> onOpenPane; // v0.84: abrir el panel si o si (menu contextual)
    std::function<void()> onRecommendBank; // v0.82
    std::function<void (int)> onAddSlotToBank; // v0.82

    void refresh();
    void setPaneOpen (bool open) { paneOpen = open; repaint(); }
    int slotAtPosition (juce::Point<int> p) const { return slotAt (p); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    juce::String getTooltip() override;

private:
    juce::Rectangle<int> arrowBounds() const;
    juce::Rectangle<int> slotBounds (int index) const;
    int slotAt (juce::Point<int>) const;

    SpectrumProcessor& processor;
    int hoverSlot = -1;
    bool hoverArrow = false;
    bool paneOpen = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReferenceSlotBar)
};

class SettingsIconButton : public juce::TextButton
{
public:
    SettingsIconButton() { setTooltip ("Ajustes"); setTitle ("Ajustes"); }
    void paintButton (juce::Graphics& g, bool hover, bool down) override
    {
        if (hover || down) { g.setColour (juce::Colour (0xff474747)); g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2), 4.0f); }
        const float x = getWidth() * 0.5f, y = getHeight() * 0.5f;
        juce::Path gear;
        gear.addEllipse (x - 6.0f, y - 6.0f, 12.0f, 12.0f);
        for (int i = 0; i < 8; ++i)
        {
            juce::Path tooth;
            tooth.addRoundedRectangle (x - 2.0f, y - 9.0f, 4.0f, 5.0f, 0.8f);
            tooth.applyTransform (juce::AffineTransform::rotation (float (i) * juce::MathConstants<float>::pi / 4.0f, x, y));
            gear.addPath (tooth);
        }
        g.setColour (juce::Colour (0xffe3e3e3));
        g.fillPath (gear);
        g.setColour (juce::Colour (0xff2b2b2b));
        g.fillEllipse (x - 2.7f, y - 2.7f, 5.4f, 5.4f);
    }
};

class GraphActionButton : public juce::TextButton
{
public:
    enum Kind { snowflake, overlay, delta };
    explicit GraphActionButton (Kind k) : kind (k) {}
    std::function<void()> onRightClick;
    void mouseDown (const juce::MouseEvent& e) override { if (e.mods.isRightButtonDown()) { if (onRightClick) onRightClick(); } else juce::TextButton::mouseDown (e); }
    void mouseUp (const juce::MouseEvent& e) override { if (!e.mods.isRightButtonDown()) juce::TextButton::mouseUp (e); }
    void paintButton (juce::Graphics& g, bool hover, bool down) override
    {
        const bool on = getToggleState();
        const bool reveal = hover || down;
        const bool ghost = kind != snowflake && ! reveal; // Link/Delta: casi traslucidos salvo hover

        if (! ghost && (on || hover || down))
        {
            g.setColour (on ? juce::Colour (0xff585858) : juce::Colour (0xff474747));
            g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2), 5.0f);
        }

        const juce::Colour baseInk = juce::Colour (0xffe3e3e3);
        g.setColour (kind == overlay && ghost ? baseInk.withAlpha (on ? 0.38f : 0.20f) : baseInk);
        float x = getWidth() * 0.5f, y = getHeight() * 0.5f;
        if (kind == snowflake)
        {
            // Copo redibujado (v0.84): 6 brazos con barbas en la punta y
            // ramas medias, hexagono central, trazo unico de path con
            // extremos redondeados (antes: 3 lineas rectas con V chicas).
            g.setColour (on ? juce::Colours::white : baseInk);
            const float R = 9.0f;
            const juce::Point<float> c (x, y);
            juce::Path flake;

            juce::Path hex;
            for (int k = 0; k < 6; ++k)
            {
                const float a = -juce::MathConstants<float>::pi * 0.5f
                              + float (k) * juce::MathConstants<float>::pi / 3.0f;
                const juce::Point<float> hv (c.x + 2.1f * std::cos (a), c.y + 2.1f * std::sin (a));
                if (k == 0) hex.startNewSubPath (hv.x, hv.y);
                else        hex.lineTo (hv.x, hv.y);
            }
            hex.closeSubPath();
            flake.addPath (hex);

            for (int k = 0; k < 6; ++k)
            {
                const float a = -juce::MathConstants<float>::pi * 0.5f
                              + float (k) * juce::MathConstants<float>::pi / 3.0f;
                const juce::Point<float> dir (std::cos (a), std::sin (a));
                const juce::Point<float> perp (-dir.y, dir.x);
                const auto at = [&] (float along, float side)
                {
                    return c + dir * along + perp * side;
                };

                const auto tip = at (R, 0.0f);
                const auto shaftStart = at (1.6f, 0.0f);
                flake.startNewSubPath (shaftStart.x, shaftStart.y);
                flake.lineTo (tip.x, tip.y);

                for (int sign : {-1, 1})
                {
                    // Barba de la punta: desde la punta hacia atras y afuera.
                    const auto barbEnd = at (R - 3.1f, sign * 2.6f);
                    flake.startNewSubPath (tip.x, tip.y);
                    flake.lineTo (barbEnd.x, barbEnd.y);

                    // Rama media: desde mitad del brazo hacia adelante y afuera.
                    const auto midBase = at (R * 0.55f, 0.0f);
                    const auto midEnd = at (R * 0.55f + 1.9f, sign * 2.3f);
                    flake.startNewSubPath (midBase.x, midBase.y);
                    flake.lineTo (midEnd.x, midEnd.y);
                }
            }
            g.strokePath (flake, juce::PathStrokeType (1.35f,
                                                        juce::PathStrokeType::curved,
                                                        juce::PathStrokeType::rounded));
        }
        else if (kind == overlay)
        {
            juce::Path p;
            p.addRoundedRectangle (-8.0f, -4.0f, 12.0f, 8.0f, 4.0f);
            p.addRoundedRectangle (-4.0f, -4.0f, 12.0f, 8.0f, 4.0f);
            p.applyTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::pi / 4.0f).translated (x, y));
            g.strokePath (p, juce::PathStrokeType (1.6f));
        }
        else
        {
            // Two-tone delta triangle: full outline in amber, then the
            // right half re-stroked in blue through a clip so the seam
            // is a clean vertical split — same colours as the delta curve.
            juce::Path tri;
            tri.startNewSubPath (x, y - 7.0f);
            tri.lineTo (x - 8.0f, y + 7.0f);
            tri.lineTo (x + 8.0f, y + 7.0f);
            tri.closeSubPath();
            const juce::PathStrokeType stroke (2.6f,
                                               juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded);
            const float a = ghost ? (on ? 0.55f : 0.30f) : 1.0f;
            g.setColour (juce::Colour (0xffe8a52e).withAlpha (a));
            g.strokePath (tri, stroke);
            g.saveState();
            const int rx = int (std::round (x));
            g.reduceClipRegion (juce::Rectangle<int> (rx, 0,
                                                      juce::jmax (1, getWidth() - rx),
                                                      getHeight()));
            g.setColour (juce::Colour (0xff5aa9e6).withAlpha (a));
            g.strokePath (tri, stroke);
            g.restoreState();
        }
    }
private:
    Kind kind;
};

// Brush icon used by the freehand annotation tool: outline paintbrush from
// the reference sheet (second from the top), adapted to flat style C. Grey
// while off; white with the gear accent underline while active.
class BrushIconButton : public juce::TextButton
{
public:
    BrushIconButton()
    {
        setTitle (scUtf8 ("Pincel de anotaciones"));
        setTooltip (scUtf8 ("Pincel: dibuja sobre el grafico (trazo libre o lineas rectas). "
                            "Clic derecho: modo, color, deshacer y borrar"));
    }

    juce::Colour accentColourValue = juce::Colour (0xff00e8ff); // acento del engranaje (default cian actual)
    std::function<void (const juce::MouseEvent&)> onRightClick;

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isRightButtonDown())
        {
            if (onRightClick) onRightClick (e);
            return;
        }
        juce::TextButton::mouseDown (e);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! e.mods.isRightButtonDown())
            juce::TextButton::mouseUp (e);
    }

    void paintButton (juce::Graphics& g, bool hover, bool down) override
    {
        const bool on = getToggleState();
        const bool reveal = hover || down; // casi invisible salvo con el cursor encima
        auto r = getLocalBounds().toFloat().reduced (0.5f);

        if (reveal)
        {
            g.setColour (juce::Colour (0xff232323)); // estilo C: plano
            g.fillRoundedRectangle (r, 2.0f);
            if (down)
            {
                g.setColour (juce::Colours::white.withAlpha (0.07f));
                g.fillRoundedRectangle (r, 2.0f);
            }
            g.setColour (juce::Colour (0xff333333)); // borde C
            g.drawRoundedRectangle (r, 2.0f, 1.0f);

            if (on)
            {
                const float uy = r.getBottom() - 3.5f;
                g.setColour (accentColourValue.withAlpha (0.30f));
                g.fillRect (r.getX() + 3.5f, uy - 1.0f, r.getWidth() - 7.0f, 4.0f);
                g.setColour (accentColourValue.withAlpha (0.95f));
                g.fillRect (r.getX() + 3.5f, uy, r.getWidth() - 7.0f, 2.0f);
            }
        }
        else if (on)
        {
            // Activo pero sin hover: solo queda un rastro tenue del subrayado.
            const float uy = r.getBottom() - 3.5f;
            g.setColour (accentColourValue.withAlpha (0.10f));
            g.fillRect (r.getX() + 3.5f, uy - 1.0f, r.getWidth() - 7.0f, 4.0f);
            g.setColour (accentColourValue.withAlpha (0.38f));
            g.fillRect (r.getX() + 3.5f, uy, r.getWidth() - 7.0f, 2.0f);
        }

        const float u = juce::jmin (float (getWidth()), float (getHeight())) * 0.44f;
        const float cx = getWidth() * 0.5f;
        const float cy = getHeight() * 0.5f + (on ? -1.0f : 0.0f);
        const auto pt = [&] (float a, float p)
        {
            return juce::Point<float> (cx + (0.7071f * a + 0.7071f * p) * u,
                                       cy + (-0.7071f * a + 0.7071f * p) * u);
        };

        const float pts[][2] = {
            { -1.02f, 0.08f }, { -0.95f, -0.05f }, { -0.78f, -0.20f }, { -0.55f, -0.29f },
            { -0.35f, -0.31f }, { -0.20f, -0.28f }, { -0.18f, -0.25f }, { 0.06f, -0.22f },
            { 0.25f, -0.23f }, { 0.55f, -0.25f }, { 0.85f, -0.22f }, { 0.97f, -0.15f },
            { 1.03f, -0.06f }, { 1.04f, 0.03f }, { 0.98f, 0.14f }, { 0.85f, 0.21f },
            { 0.55f, 0.24f }, { 0.25f, 0.22f }, { 0.06f, 0.21f }, { -0.18f, 0.25f },
            { -0.35f, 0.30f }, { -0.55f, 0.29f }, { -0.75f, 0.22f }, { -0.90f, 0.12f }
        };

        juce::Path outline;
        outline.startNewSubPath (pt (pts[0][0], pts[0][1]));
        for (int i = 1; i < 24; ++i)
            outline.lineTo (pt (pts[i][0], pts[i][1]));
        outline.closeSubPath();

        const float outlineW = juce::jmax (1.25f, u * 0.11f);
        const float innerW = juce::jmax (0.9f, u * 0.07f);
        const juce::Colour ink = reveal ? (on ? juce::Colours::white : juce::Colour (0xff969696))
                                        : (on ? juce::Colours::white.withAlpha (0.30f)
                                              : juce::Colour (0xff969696).withAlpha (0.14f));
        g.setColour (ink);
        g.strokePath (outline, juce::PathStrokeType (outlineW, juce::PathStrokeType::curved,
                                                     juce::PathStrokeType::rounded));

        const auto seg = [&] (juce::Point<float> a, juce::Point<float> b)
        {
            g.drawLine (a.x, a.y, b.x, b.y, innerW);
        };
        seg (pt (0.06f, -0.22f), pt (0.06f, 0.21f));    // virola / mango
        seg (pt (-0.24f, -0.29f), pt (-0.16f, 0.28f));  // virola / cerda

        juce::Path strand;
        const auto s0 = pt (-0.94f, 0.03f);
        const auto s1 = pt (-0.66f, -0.16f);
        const auto s2 = pt (-0.38f, -0.18f);
        strand.startNewSubPath (s0);
        strand.quadraticTo (s1.x, s1.y, s2.x, s2.y);
        g.strokePath (strand, juce::PathStrokeType (innerW, juce::PathStrokeType::curved,
                                                    juce::PathStrokeType::rounded));
    }
};

class ABButton : public juce::TextButton
{
public:
    ABButton() : juce::TextButton ("A: mezcla") { setTitle ("Alternar A/B"); setTooltip ("A: mezcla / B: referencia"); }
    std::function<juce::Colour()> mixColour;  // A letter = mix graph colour
    std::function<juce::Colour()> refColour;  // B letter = reference graph colour
    void paintButton (juce::Graphics& g, bool hover, bool down) override
    {
        // Con hover se pinta como siempre: todo el switch toma el color del
        // lado seleccionado (mezcla para A, referencia para B) con las letras
        // en contraste alto. Sin hover queda casi traslucido sobre el grafico
        // (sin relleno ni borde; solo se insinuan las letras A/B).
        auto r = getLocalBounds().toFloat().reduced (2);
        const bool bSide = getToggleState();
        const juce::Colour mixC = mixColour != nullptr ? mixColour() : juce::Colour (0xffe3e3e3);
        const juce::Colour refC = refColour != nullptr ? refColour() : juce::Colour (0xffe3e3e3);
        const juce::Colour fill = bSide ? refC : mixC;
        const bool reveal = hover || down;

        g.setFont (13.0f);
        if (! reveal)
        {
            const juce::Colour sel = fill.withAlpha (0.50f);
            const juce::Colour dim = juce::Colour (0xffe3e3e3).withAlpha (0.20f);
            g.setColour (juce::Colours::white.withAlpha (0.16f));
            g.drawVerticalLine (int (getWidth() * 0.5f), r.getY() + 6.0f, r.getBottom() - 6.0f);
            g.setColour (bSide ? dim : sel);
            g.drawText ("A", 0, 0, getWidth() / 2, getHeight(), juce::Justification::centred);
            g.setColour (bSide ? sel : dim);
            g.drawText ("B", getWidth() / 2, 0, getWidth() / 2, getHeight(), juce::Justification::centred);
            return;
        }

        g.setColour (fill);
        g.fillRoundedRectangle (r, 8);
        g.setColour (fill.darker (0.4f));
        g.drawRoundedRectangle (r, 8, 1);
        if (hover || down)
        {
            g.setColour (juce::Colours::white.withAlpha (0.12f));
            g.fillRoundedRectangle (r, 8);
        }
        const float luma = fill.getFloatRed() * 0.2126f + fill.getFloatGreen() * 0.7152f
                         + fill.getFloatBlue() * 0.0722f;
        const bool lightFill = luma > 0.55f;
        const juce::Colour ink = lightFill ? juce::Colour (0xff1a1a1a)
                                          : juce::Colour (0xfff2f6fa);
        g.setColour (ink.withAlpha (0.35f));
        g.drawVerticalLine (int (getWidth() * 0.5f), r.getY() + 6.0f, r.getBottom() - 6.0f);
        g.setColour (bSide ? ink.withAlpha (0.45f) : ink);
        g.drawText ("A", 0, 0, getWidth() / 2, getHeight(), juce::Justification::centred);
        g.setColour (bSide ? ink : ink.withAlpha (0.45f));
        g.drawText ("B", getWidth() / 2, 0, getWidth() / 2, getHeight(), juce::Justification::centred);
    }
};

//==============================================================================
// Quick-save button: the floppy glyph from the reference design. It writes the
// current workspace into the selected personal preset, or opens the create
// dialog when no personal preset is selected.
class SaveIconButton : public juce::TextButton
{
public:
    SaveIconButton()
    {
        setTitle (scUtf8 ("Guardar preset"));
        setTooltip (scUtf8 ("Guardar rapido: sobrescribe el preset personal seleccionado "
                            "o crea uno nuevo si no hay ninguno"));
    }

    void paintButton (juce::Graphics& g, bool hover, bool down) override
    {
        const auto r = getLocalBounds().toFloat().reduced (2.0f);
        if (hover || down)
        {
            g.setColour (juce::Colour (0xff474747));
            g.fillRoundedRectangle (r, 5.0f);
        }
        if (getToggleState())
        {
            g.setColour (juce::Colour (0xff2f6b4a));
            g.fillRoundedRectangle (r, 5.0f);
        }

        const auto col = getToggleState() ? juce::Colour (0xffb7f2cf)
                                          : juce::Colour (0xffe3e3e3);
        const float cx = getWidth() * 0.5f;
        const float cy = getHeight() * 0.5f;
        const float w = 15.0f, h = 15.0f;
        const juce::Rectangle<float> body (cx - w * 0.5f, cy - h * 0.5f, w, h);

        g.setColour (col);
        g.drawRoundedRectangle (body, 2.0f, 1.4f);
        // Shutter at the top and label at the bottom, like a classic floppy.
        g.fillRect (cx - 3.5f, body.getY() + 1.0f, 7.0f, 4.5f);
        g.fillRect (cx - 4.5f, cy + 1.5f, 9.0f, 5.0f);
        g.setColour (juce::Colour (0xff2b2b2b));
        g.fillRect (cx - 2.0f, body.getY() + 2.0f, 4.0f, 2.5f);
    }
};



//==============================================================================
// Segment outline path for the CANAL strip overlays: internal segments are
// square-edged, only the strip's outer ends are rounded. The continuous
// gradient strip itself is painted by ChannelStripBackground underneath.
inline juce::Path channelSegmentPath (juce::Rectangle<float> r, bool leftRounded, bool rightRounded, float rad = 2.0f)
{
    const float x = r.getX(), y = r.getY(), w = r.getWidth(), hh = r.getHeight();
    const float tl = leftRounded ? rad : 0.0f, tr = rightRounded ? rad : 0.0f;
    const float br = rightRounded ? rad : 0.0f, bl = leftRounded ? rad : 0.0f;
    juce::Path path;
    path.startNewSubPath (x + tl, y);
    path.lineTo (x + w - tr, y);
    if (rightRounded) path.quadraticTo (x + w, y, x + w, y + rad);
    path.lineTo (x + w, y + hh - br);
    if (rightRounded) path.quadraticTo (x + w, y + hh, x + w - rad, y + hh);
    path.lineTo (x + bl, y + hh);
    if (leftRounded) path.quadraticTo (x, y + hh, x, y + hh - rad);
    path.lineTo (x, y + tl);
    if (leftRounded) path.quadraticTo (x, y, x + rad, y);
    path.closeSubPath();
    return path;
}



// Continuous backing strip for the CANAL row, painted exactly like the
// reference capture: one rounded bar with a left-to-right slate gradient,
// 2 px dark separators between segments (no gaps at all) and a thin light
// outline. The seven segment buttons sit transparently on top of it.
class ChannelStripBackground : public juce::Component
{
public:
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        if (r.getWidth() < 8.0f || r.getHeight() < 8.0f)
            return;
        const float rad = juce::jlimit (3.0f, 7.0f, r.getHeight() * 0.14f);
        juce::Path path;
        path.addRoundedRectangle (r, rad);
        g.setGradientFill (juce::ColourGradient::horizontal (juce::Colour (0xff232323), r.getX(),
                                                              juce::Colour (0xff232323), r.getRight())); // estilo C: plano
        g.fillPath (path);

        static const float relW[7] = { 48.0f, 80.0f, 33.0f, 35.0f, 34.0f, 79.0f, 47.0f }; // segment proportions measured from the reference capture
        const float total = 356.0f;
        float bx = r.getX();
        g.setColour (juce::Colour (0xff1a1a1a));
        for (int i = 0; i < 6; ++i)
        {
            bx += r.getWidth() * relW[i] / total;
            g.fillRect (bx - 1.0f, r.getY() + 1.0f, 2.0f, r.getHeight() - 2.0f);
        }

        g.setColour (juce::Colour (0xff333333)); // borde C
        g.strokePath (path, juce::PathStrokeType (1.0f));
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.drawHorizontalLine (juce::roundToInt (r.getY() + 1.5f), r.getX() + rad, r.getRight() - rad);
    }
};

// Text segment of the CANAL strip (Mono / L / S / R / Sides): square internal
// edges so the row reads as one joined bar, like the reference UI.
class ChannelSegmentButton : public juce::TextButton
{
public:
    explicit ChannelSegmentButton (const juce::String& text = juce::String())
        : juce::TextButton (text) {}
    juce::Colour accentColourValue = juce::Colour (0xff00e8ff); // acento del engranaje (default cian actual)

    void paintButton (juce::Graphics& g, bool hover, bool down) override
    {
        const bool on = getToggleState();
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        if (! on && (hover || down))
        {
            g.setColour (juce::Colours::white.withAlpha (0.07f));
            g.fillPath (channelSegmentPath (r, false, false));
        }
        g.setColour (on ? juce::Colours::white : juce::Colour (0xff969696)); // estilo C: tenue
        g.setFont (juce::Font (juce::jlimit (11.0f, 17.0f, float (getHeight()) * 0.40f)).boldened());
        if (on)
        {
            const float uy = r.getBottom() - 3.0f;
            g.setColour (accentColourValue.withAlpha (0.30f));
            g.fillRect (r.getX() + 3.0f, uy - 1.0f, r.getWidth() - 6.0f, 4.0f);
            g.setColour (accentColourValue.withAlpha (0.95f));
            g.fillRect (r.getX() + 3.0f, uy, r.getWidth() - 6.0f, 2.0f);
        }
        g.drawFittedText (getButtonText(), getLocalBounds(), juce::Justification::centred, 1);
    }
};


// Segmented button for joined button groups (whole interface): square inner
// edges so neighbours touch with no gap, only the outer ends of the group are
// rounded, continuous top/bottom hairlines and a dark separator at the inner
// edges. Palette B: flat #222a33, active #34404c, border #4c5c6e.
class JoinedButton : public juce::TextButton
{
public:
    enum SegPos { standalone, first, middle, last };
    explicit JoinedButton (const juce::String& text = juce::String()) : juce::TextButton (text) {}
    juce::Colour accentColourValue = juce::Colour (0xff00e8ff); // acento del engranaje (default cian actual)

    void setSegmentPosition (SegPos pos)
    {
        if (segPos != pos) { segPos = pos; repaint(); }
    }

    void paintButton (juce::Graphics& g, bool hover, bool down) override
    {
        const float rad = 2.0f; // estilo C: casi recto
        const bool leftRounded = (segPos == standalone || segPos == first);
        const bool rightRounded = (segPos == standalone || segPos == last);
        auto r = getLocalBounds().toFloat();
        r.setY (r.getY() + 0.5f);
        r.setBottom (r.getBottom() - 0.5f);
        const bool on = getToggleState() && getClickingTogglesState();
        const auto path = channelSegmentPath (r, leftRounded, rightRounded, rad);
        g.setColour (juce::Colour (0xff232323)); // estilo C: plano, el activo se marca con subrayado
        g.fillPath (path);
        if (hover || down)
        {
            g.setColour (juce::Colours::white.withAlpha (0.07f));
            g.fillPath (path);
        }

        const float x = r.getX(), y = r.getY(), w = r.getWidth(), hh = r.getHeight();
        const float x0 = x + (leftRounded ? rad : 0.0f);
        const float x1 = x + w - (rightRounded ? rad : 0.0f);
        g.setColour (juce::Colour (0xff333333));
        g.drawHorizontalLine (juce::roundToInt (y + 0.5f), x0, x1);
        g.drawHorizontalLine (juce::roundToInt (y + hh - 0.5f), x0, x1);
        const juce::PathStrokeType stroke (1.0f);
        if (leftRounded)
        {
            g.drawVerticalLine (juce::roundToInt (x + 0.5f), y + rad, y + hh - rad);
            juce::Path corners;
            corners.startNewSubPath (x, y + rad);
            corners.quadraticTo (x, y, x + rad, y);
            corners.startNewSubPath (x, y + hh - rad);
            corners.quadraticTo (x, y + hh, x + rad, y + hh);
            g.strokePath (corners, stroke);
        }
        if (rightRounded)
        {
            g.drawVerticalLine (juce::roundToInt (x + w - 0.5f), y + rad, y + hh - rad);
            juce::Path corners;
            corners.startNewSubPath (x + w, y + rad);
            corners.quadraticTo (x + w, y, x + w - rad, y);
            corners.startNewSubPath (x + w, y + hh - rad);
            corners.quadraticTo (x + w, y + hh, x + w - rad, y + hh);
            g.strokePath (corners, stroke);
        }

        // Inner edges: 1 px dark separator per side (2 px at the boundary).
        g.setColour (juce::Colour (0xff1a1a1a));
        if (! leftRounded)
            g.fillRect (x, y + 1.0f, 1.0f, hh - 2.0f);
        if (! rightRounded)
            g.fillRect (x + w - 1.0f, y + 1.0f, 1.0f, hh - 2.0f);

        g.setColour (on ? juce::Colours::white : juce::Colour (0xff969696)); // estilo C: tenue / blanco activo
        g.setFont (on ? juce::Font (13.0f).boldened() : juce::Font (13.0f));
        if (on)
        {
            const float uy = y + hh - 3.5f;
            g.setColour (accentColourValue.withAlpha (0.30f));
            g.fillRect (x0 + 2.0f, uy - 1.0f, juce::jmax (0.0f, (x1 - x0) - 4.0f), 4.0f);
            g.setColour (accentColourValue.withAlpha (0.95f));
            g.fillRect (x0 + 2.0f, uy, juce::jmax (0.0f, (x1 - x0) - 4.0f), 2.0f);
        }
        g.drawFittedText (getButtonText(), getLocalBounds(), juce::Justification::centred, 1);
    }

private:
    SegPos segPos = standalone;
};

// Flechas undo/redo vectoriales (diseno "Curva abierta" elegido): eje
// horizontal + cuarto de curva suave y punta simple, espejadas segun el
// sentido. Reemplazan a los glifos Unicode del sistema.
class UndoRedoButton : public JoinedButton
{
public:
    explicit UndoRedoButton (bool isUndoDir) : undo (isUndoDir) {}

    void paintButton (juce::Graphics& g, bool hover, bool down) override
    {
        JoinedButton::paintButton (g, hover, down);

        auto r = getLocalBounds().toFloat();
        const float cx = r.getCentreX(), cy = r.getCentreY();
        const float s = juce::jmin (r.getWidth(), r.getHeight());
        const float lw = juce::jmax (1.3f, s * 0.055f);
        const float sign = undo ? 1.0f : -1.0f;
        auto X = [&] (float dx) { return cx + sign * dx; };

        juce::Path path;
        path.startNewSubPath (X (-0.34f * s), cy - 0.06f * s);
        path.lineTo (X (0.08f * s), cy - 0.06f * s);
        path.lineTo (X (0.22f * s), cy - 0.02f * s);
        path.lineTo (X (0.30f * s), cy + 0.08f * s);
        path.lineTo (X (0.32f * s), cy + 0.22f * s);

        const juce::Colour ink = isEnabled() ? juce::Colour (0xffe3e3e3)
                                             : juce::Colour (0xff555555); // deshabilitado: gris como en la lamina
        const juce::PathStrokeType stroke (lw);
        g.setColour (ink);
        g.strokePath (path, stroke);

        const float tx = X (-0.34f * s), ty = cy - 0.06f * s;
        const float L = 0.24f * s;
        const float dx = undo ? -1.0f : 1.0f, dy = 0.05f;
        const float n = std::sqrt (dx * dx + dy * dy);
        const float ux = dx / n, uy = dy / n;
        const float px = -uy, py = ux;
        juce::Path head;
        head.startNewSubPath (tx, ty);
        head.lineTo (tx - ux * L + px * L * 0.55f, ty - uy * L + py * L * 0.55f);
        head.startNewSubPath (tx, ty);
        head.lineTo (tx - ux * L - px * L * 0.55f, ty - uy * L - py * L * 0.55f);
        g.strokePath (head, stroke);
    }

private:
    bool undo = true;
};

// Boton de modo del scope de fase: clic cicla como siempre y la rueda del
// raton cicla en ambos sentidos sin abrir menus.
class PhaseModeButton : public JoinedButton
{
public:
    explicit PhaseModeButton (const juce::String& text = juce::String()) : JoinedButton (text) {}
    std::function<void (int)> onWheel;

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (wheel.deltaY != 0.0f)
        {
            // v0.84: acumular por detent (igual que WheelComboBox): las
            // ruedas de alta resolucion parten el detent en varios mensajes.
            const float d = wheel.isReversed ? -wheel.deltaY : wheel.deltaY;
            if ((wheelAccum > 0.0f && d < 0.0f) || (wheelAccum < 0.0f && d > 0.0f))
                wheelAccum = 0.0f;
            wheelAccum += d;
            if (std::abs (wheelAccum) >= 0.2f)
            {
                if (onWheel) onWheel (wheelAccum > 0.0f ? 1 : -1);
                wheelAccum = 0.0f;
            }
            return;
        }
        juce::Component::mouseWheelMove (e, wheel);
    }

private:
    float wheelAccum = 0.0f; // v0.84
};

//==============================================================================
// Channel segment icon buttons (graph panel CANAL section, reference UI):
// left = single-speaker glyph (Mono/Mid), right = twin speakers with "="
// (Stereo). Painted like the neighbouring text segments when toggled on.
class ChannelIconButton : public juce::TextButton
{
public:
    enum Kind { monoSpeaker, stereoSpeakers };
    explicit ChannelIconButton (Kind k) : kind (k) {}
    juce::Colour accentColourValue = juce::Colour (0xff00e8ff); // acento del engranaje (default cian actual)
    std::function<void()> onRightClick; // v0.84: clic derecho abre el menu Match (como en la referencia)
    // v0.84 (fix Match): Control+clic también abre el menú (lo promete el
    // tooltip); en Windows no llega como botón derecho sino como
    // Ctrl+izquierdo, y antes disparaba el Match directo.
    void mouseDown (const juce::MouseEvent& e) override { if (e.mods.isRightButtonDown() || e.mods.isCtrlDown()) { if (onRightClick) onRightClick(); } else juce::TextButton::mouseDown (e); }
    void mouseUp (const juce::MouseEvent& e) override { if (! e.mods.isRightButtonDown() && ! e.mods.isCtrlDown()) juce::TextButton::mouseUp (e); }

    void paintButton (juce::Graphics& g, bool hover, bool down) override
    {
        const bool on = getToggleState();
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        // v0.84: extremo de la tira unida (solo el lado exterior redondeado)
        if (! on && (hover || down))
        {
            g.setColour (juce::Colours::white.withAlpha (0.07f));
            g.fillPath (channelSegmentPath (r, kind == monoSpeaker, kind == stereoSpeakers));
        }

        const juce::Colour glyph = on ? accentColourValue
                                      : juce::Colour (0xffe3e3e3); // Match aplicado: acento del engranaje
        const float cx = r.getCentreX(), cy = r.getCentreY();
        const float hhgt = r.getHeight();

        // Outline speaker cabinets like the reference icons (tweeter dot +
        // woofer ring), scaled to the strip height.
        auto cabinet = [&] (float ccx, float w, float hh)
        {
            const juce::Rectangle<float> body (ccx - w * 0.5f, cy - hh * 0.5f, w, hh);
            const float lw = juce::jmax (1.2f, w * 0.15f);
            g.setColour (glyph);
            g.drawRoundedRectangle (body, 1.5f, lw);
            const float tw = w * 0.34f;
            g.fillEllipse (ccx - tw * 0.5f, body.getY() + hh * 0.10f, tw, tw);
            const float ww = w * 0.64f;
            juce::Path woofer;
            woofer.addEllipse (ccx - ww * 0.5f, body.getBottom() - hh * 0.07f - ww, ww, ww);
            g.strokePath (woofer, juce::PathStrokeType (lw * 0.9f));
        };

        if (kind == monoSpeaker)
        {
            cabinet (cx, hhgt * 0.36f, hhgt * 0.62f);
        }
        else
        {
            cabinet (cx - hhgt * 0.30f, hhgt * 0.27f, hhgt * 0.54f);
            cabinet (cx + hhgt * 0.30f, hhgt * 0.27f, hhgt * 0.54f);
            g.setColour (glyph);
            const float bw = hhgt * 0.16f, bh = juce::jmax (1.4f, hhgt * 0.045f);
            g.fillRect (cx - bw * 0.5f, cy - bh * 0.5f - hhgt * 0.075f, bw, bh);
            g.fillRect (cx - bw * 0.5f, cy - bh * 0.5f + hhgt * 0.075f, bw, bh);
        }
    }

private:
    Kind kind;
};

//==============================================================================
// Drop-down skin shared by the instrument and preset selectors: dark rounded
// panels, amber selection accents and folder rows, so both menus read like the
// same library instead of the stock JUCE popup.
class ScMenuLookAndFeel : public juce::LookAndFeel_V4
{
public:
    float itemFontSize = 17.0f; // v0.84: defecto Grande (20) al abrir; ver menuTextSizeIdx // v0.84: Ajustes > General ("menuText"); antes fijo en 13

    ScMenuLookAndFeel()
    {
        // v0.84: defaults neutros para todo componente sin color explicito
        // (AlertWindow de Guardar preset, combos de paneles, botones): sin
        // esto, el LookAndFeel_V4 de JUCE pinta su gris azulado por defecto.
        setColour (juce::TextButton::buttonColourId,    juce::Colour (0xff232323));
        setColour (juce::TextButton::buttonOnColourId,  juce::Colour (0xff232323));
        setColour (juce::TextButton::textColourOffId,   juce::Colour (0xff969696));
        setColour (juce::TextButton::textColourOnId,    juce::Colours::white);
        setColour (juce::ComboBox::backgroundColourId,  juce::Colour (0xff232323));
        setColour (juce::ComboBox::outlineColourId,     juce::Colour (0xff333333));
        setColour (juce::ComboBox::textColourId,        juce::Colour (0xffececec));
        setColour (juce::ComboBox::arrowColourId,       juce::Colour (0xffbdbdbd));
        setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff232323));
        setColour (juce::TextEditor::textColourId,       juce::Colour (0xffececec));
        setColour (juce::TextEditor::outlineColourId,    juce::Colour (0xff3a3a3a));
        setColour (juce::AlertWindow::backgroundColourId, juce::Colour (0xff1c1c1c));
        setColour (juce::AlertWindow::textColourId,       juce::Colour (0xffececec));
        setColour (juce::AlertWindow::outlineColourId,    juce::Colour (0xff3d3d3d));
        setColour (juce::ToggleButton::tickColourId,         juce::Colour (0xffececec));
        setColour (juce::ToggleButton::tickDisabledColourId, juce::Colour (0xff777777));
    }

    void drawPopupMenuBackground (juce::Graphics& g, int width, int height) override
    {
        g.fillAll (juce::Colours::transparentBlack);
        const juce::Rectangle<float> r (0.5f, 0.5f,
                                       juce::jmax (1.0f, float (width) - 1.0f),
                                       juce::jmax (1.0f, float (height) - 1.0f));
        g.setColour (juce::Colour (0xff1a1a1a));
        g.fillRoundedRectangle (r, 9.0f);
        g.setColour (juce::Colour (0xff3d3d3d)); // v0.84: borde neutro (antes azulado)
        g.drawRoundedRectangle (r, 9.0f, 1.0f);
        g.setColour (juce::Colour (0x14ffffff));
        g.drawHorizontalLine (1, 13.0f, float (juce::jmax (14, width - 13)));
    }

    void drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area,
                                     const juce::String& sectionName) override
    {
        g.setColour (juce::Colour (0xff8f8f8f));
        g.setFont (juce::Font (juce::jmax (12.0f, itemFontSize - 2.0f), juce::Font::bold));
        g.drawFittedText (sectionName.toUpperCase(),
                          area.getX() + 14, area.getY() + 2,
                          area.getWidth() - 20, area.getHeight() - 2,
                          juce::Justification::bottomLeft, 1);
    }

    void drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area,
                            const bool isSeparator, const bool isActive,
                            const bool isHighlighted, const bool isTicked,
                            const bool hasSubMenu, const juce::String& text,
                            const juce::String& shortcutKeyText,
                            const juce::Drawable* icon,
                            const juce::Colour* const textColourToUse) override
    {
        if (isSeparator)
        {
            auto r = area.reduced (10, 0);
            r.removeFromTop (juce::roundToInt (float (r.getHeight()) * 0.5f));
            g.setColour (juce::Colour (0xff3a3a3a));
            g.fillRect (r.removeFromTop (1));
            return;
        }

        auto r = area.reduced (4, 1);
        if (isHighlighted && isActive)
        {
            g.setColour (juce::Colour (0xff2e2e2e)); // v0.84: highlight neutro
            g.fillRoundedRectangle (r.toFloat(), 5.0f);
            g.setColour (juce::Colour (0xff4d4d4d));
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 5.0f, 1.0f);
        }

        auto textArea = r.reduced (8, 0);
        const auto iconArea = textArea.removeFromLeft (18);

        if (isTicked)
        {
            g.setColour (juce::Colour (0xffeea63a));
            g.fillRoundedRectangle (float (r.getX()) + 1.0f, float (r.getY()) + 3.0f,
                                    3.0f, float (juce::jmax (1, r.getHeight() - 6)), 1.5f);
            const auto dot = iconArea.withSizeKeepingCentre (7, 7).toFloat();
            g.fillEllipse (dot);
        }
        else if (icon != nullptr)
        {
            icon->drawWithin (g, iconArea.toFloat(),
                              juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize,
                              1.0f);
        }

        auto textColour = textColourToUse != nullptr ? *textColourToUse
                                                     : juce::Colour (0xffe3e3e3);
        if (! isActive)
            textColour = juce::Colour (0xff7a7a7a);
        else if (isTicked)
            textColour = juce::Colour (0xffffd98a);
        else if (isHighlighted)
            textColour = juce::Colour (0xffffffff);

        g.setColour (textColour);
        g.setFont (juce::Font (itemFontSize)); // v0.84
        g.drawFittedText (text, textArea, juce::Justification::centredLeft, 1);

        if (shortcutKeyText.isNotEmpty())
        {
            g.setColour (juce::Colour (0xff8a8a8a));
            g.setFont (juce::Font (juce::jmax (11.0f, itemFontSize - 2.0f)));
            g.drawFittedText (shortcutKeyText, textArea, juce::Justification::centredRight, 1);
        }

        if (hasSubMenu)
        {
            const float h = 9.0f;
            const float x = float (r.getRight() - 13);
            const float cy = float (r.getCentreY());
            juce::Path chevron;
            chevron.startNewSubPath (x, cy - h * 0.5f);
            chevron.lineTo (x + h * 0.55f, cy);
            chevron.lineTo (x, cy + h * 0.5f);
            g.setColour (isHighlighted ? juce::Colour (0xffeea63a)
                                       : juce::Colour (0xff8f8f8f));
            g.strokePath (chevron, juce::PathStrokeType (1.8f));
        }
    }

    void getIdealPopupMenuItemSize (const juce::String& text, const bool isSeparator,
                                    int standardMenuItemHeight,
                                    int& idealWidth, int& idealHeight) override
    {
        juce::LookAndFeel_V4::getIdealPopupMenuItemSize (text, isSeparator,
                                                         standardMenuItemHeight,
                                                         idealWidth, idealHeight);
        if (! isSeparator)
        {
            idealHeight = juce::roundToInt (28.0f * itemFontSize / 13.0f); // v0.84: la altura escala con el texto
            idealWidth = juce::jmax (200, idealWidth + 34);
        }
    }

    int getPopupMenuBorderSize() override { return 1; }
};

//==============================================================================
// Signal Meter (from UltimateReference)
class SignalMeter : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit SignalMeter (SpectrumProcessor& p) : processor (p)
    {
        setTitle ("Medidor de entrada");
        setTooltip (scUtf8 ("Número superior: pico retenido 1 s y con descenso. Clic arriba: Peak / True Peak; clic en el centro: reiniciar máximos; clic abajo: LUFS S / RMS / LUFS M. Entrada."));
        showTruePeak = bool (processor.getUiSetting ("meterTruePeak", false));
        showRms = bool (processor.getUiSetting ("meterShowRms", false));
        showShortTerm = bool (processor.getUiSetting ("meterLufsShort", true));
        processor.pendingSamplePeak.exchange (0.0f);
        processor.pendingTruePeak.exchange (0.0f);
        processor.pendingPeakL.exchange (0.0f);
        processor.pendingPeakR.exchange (0.0f);
    }

    bool showTruePeak = false, showRms = false, showShortTerm = true;
    float peakDb = -120, livePeakDb = -120, levelDb = -120;
    // Barras L y R independientes (caida propia por canal).
    float barL = -120, barR = -120, heldL = -120, heldR = -120;
    // Estilo visual: 0 = segmentado (por defecto), 1 = cristal, 2 = pulido.
    int style = 0;
    // Valores mostrados (dB) con suavizado propio por canal y estado del pico rojo.
    float dispL = -120.0f, dispR = -120.0f;
    bool capL = false, capR = false;
    bool frozen = false;

    void updateValues()
    {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        const double dt = lastUpdateMs > 0 ? (now - lastUpdateMs) / 1000.0 : 0.0;
        lastUpdateMs = now;

        const float sample = processor.pendingSamplePeak.exchange (0.0f, std::memory_order_relaxed);
        const float tp = processor.pendingTruePeak.exchange (0.0f, std::memory_order_relaxed);
        const float sampleL = processor.pendingPeakL.exchange (0.0f, std::memory_order_relaxed);
        const float sampleR = processor.pendingPeakR.exchange (0.0f, std::memory_order_relaxed);

        if (frozen) return;

        const bool unsupported = showTruePeak && processor.getCurrentSampleRate() >= 192000;
        const float level = juce::Decibels::gainToDecibels (showTruePeak ? tp : sample, -200.0f);
        meterDisplay.advance (unsupported ? -200.0f : level, dt);
        peakDb = unsupported ? -120.0f : meterDisplay.held;
        livePeakDb = unsupported ? -120.0f : meterDisplay.bar;

        // En True Peak las dos barras muestran el valor combinado; si no, cada canal.
        const float lvL = juce::Decibels::gainToDecibels (showTruePeak ? tp : sampleL, -200.0f);
        const float lvR = juce::Decibels::gainToDecibels (showTruePeak ? tp : sampleR, -200.0f);
        meterL.advance (unsupported ? -200.0f : lvL, dt);
        meterR.advance (unsupported ? -200.0f : lvR, dt);
        // Suavizado por canal: subida rapida, bajada lenta, para que los segmentos no parpadeen.
        auto follow = [dt] (float& disp, float target)
        {
            const float tau = target > disp ? 0.04f : 0.30f;
            disp += (target - disp) * (1.0f - std::exp (-float (dt) / tau));
        };
        follow (dispL, unsupported ? -120.0f : juce::jmax (-120.0f, lvL));
        follow (dispR, unsupported ? -120.0f : juce::jmax (-120.0f, lvR));
        barL = dispL;
        barR = dispR;

        // Punta roja con histeresis: se enciende al pasar 0 dBFS y se apaga solo al bajar bien.
        if (meterL.held > 0.05f) capL = true; else if (meterL.held < -0.3f) capL = false;
        if (meterR.held > 0.05f) capR = true; else if (meterR.held < -0.3f) capR = false;
        heldL = (capL && ! unsupported) ? 1.0f : -120.0f;
        heldR = (capR && ! unsupported) ? 1.0f : -120.0f;
        levelDb = showRms ? juce::Decibels::gainToDecibels (processor.meterRms.load(), -120.0f)
                          : (showShortTerm ? processor.meterLufsShort.load() : processor.meterLufs.load());
        repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.position.y < 42)
        {
            showTruePeak = !showTruePeak;
            resetDisplay();
            processor.setUiSetting ("meterTruePeak", showTruePeak);
        }
        else if (e.position.y > getHeight() - 42)
        {
            if (!showRms) { showRms = true; }
            else if (showShortTerm) { showRms = false; showShortTerm = false; }
            else { showRms = false; showShortTerm = true; }
            processor.setUiSetting ("meterShowRms", showRms);
            processor.setUiSetting ("meterLufsShort", showShortTerm);
        }
        else
        {
            resetDisplay();
        }
        updateValues();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        // Paleta gris/negra: fondo, textos y segmentos apagados.
        // Rojo solo cuando el pico pasa de 0 dBFS.
        const juce::Colour overRed (0xffd23a3a);
        g.setColour (juce::Colour (0xff222222));
        g.fillRoundedRectangle (b, 8);
        g.setColour (juce::Colour (0xff9a9a9a));
        g.setFont (10.0f);
        g.drawText (showTruePeak ? "TRUE PEAK" : "PEAK", 0, 8, getWidth(), 14, juce::Justification::centred);
        g.setFont (15.0f);
        g.setColour (juce::Colour (0xffeea63a));
        g.drawText (peakDb <= -119.0f ? "--" : juce::String (peakDb, 1), 0, 23, getWidth(), 20, juce::Justification::centred);
        g.setFont (10.0f);
        g.setColour (juce::Colour (0xff9a9a9a));
        g.drawText (showRms ? "RMS" : (showShortTerm ? "LUFS S" : "LUFS M"), 0, getHeight() - 19, getWidth(), 16, juce::Justification::centred);
        g.setFont (15.0f);
        g.setColour (juce::Colours::white);
        g.drawText (levelDb <= -119.0f ? "--" : juce::String (levelDb, 1), 0, getHeight() - 39, getWidth(), 20, juce::Justification::centred);

        // Dos barras (L y R) independientes con los tonos de la referencia:
        // azul intenso de 0 a -12 dB, cian debajo, punta roja si ese canal
        // retiene un pico por encima de 0 dBFS.
        const float top = 49.0f, bottom = float (getHeight() - 44), h = bottom - top;
        const float x0 = 11.0f, w = float (getWidth() - 22);
        const float gap = 4.0f, bw = (w - gap) * 0.5f;
        auto yOfS = [top, bottom, h] (float db) { return bottom - h * juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f); };
        auto dbAtY = [top, bottom, h] (float y) { return (bottom - y) / h * 48.0f - 48.0f; };
        const float yZone = yOfS (-12.0f);
        const juce::Colour segBlue (0xff0166fd), segBlueLow (0xff006fba), segCyan (0xff299cd3), segOff (0xff2c2c2c);

        // Estilo 0 (segmentado): segmentos de 4 px cada 6 px.
        auto drawSegmented = [&] (float x, float barDb, float heldDb)
        {
            const float yLevel = yOfS (barDb);
            const int steps = juce::jmax (1, int (h / 6.0f));
            for (int i = 0; i < steps; ++i)
            {
                const float yb  = bottom - (float) i * 6.0f;  // base del segmento
                const float yt  = yb - 4.0f;                    // parte superior
                const float mid = yb - 2.0f;
                const float db  = dbAtY (mid);
                // Cobertura fraccionaria: el segmento que cruza el nivel se apaga en degradado.
                const float cov = juce::jlimit (0.0f, 1.0f, (yb - yLevel) / 6.0f);
                if (heldDb > 0.0f && i == steps - 1)   // punta = segmento mas alto, sea cual sea la altura
                {
                    g.setColour (overRed);
                    g.fillRect (x, yt, bw, 4.0f);
                    continue;
                }
                g.setColour (segOff);
                g.fillRect (x, yt, bw, 4.0f);
                if (cov > 0.0f)
                {
                    g.setColour ((db >= -12.0f ? segBlue.interpolatedWith (segBlueLow, juce::jlimit (0.0f, 1.0f, -db / 12.0f))
                                               : segCyan).withAlpha (cov));
                    g.fillRect (x, yt, bw, 4.0f);
                }
            }
        };

        // Estilos 1 (cristal) y 2 (pulido): barra continua.
        auto drawContinuous = [&] (float x, float barDb, float heldDb)
        {
            const float yLevel = yOfS (barDb);
            const bool polished = style == 2;
            if (polished)
            {
                g.setColour (juce::Colour (0xff111111));
                g.fillRoundedRectangle (x - 1.0f, top - 1.0f, bw + 2.0f, h + 2.0f, 3.0f);
                g.setColour (juce::Colour (0xff262626));
                g.fillRoundedRectangle (x, top, bw, h, 2.5f);
            }
            else
            {
                g.setColour (juce::Colour (0xff333333));
                g.fillRoundedRectangle (x, top, bw, h, 3.0f);
            }

            g.setColour (segCyan);
            g.fillRect (x, yLevel, bw, bottom - yLevel);
            if (yZone > yLevel)
            {
                juce::ColourGradient zone (segBlue, x, top, segBlueLow, x, yZone, false);
                g.setGradientFill (zone);
                g.fillRect (x, yLevel, bw, yZone - yLevel);
            }
            if (polished)
            {
                // Reflejo a la izquierda y sombra a la derecha, para dar volumen.
                g.setColour (juce::Colours::white.withAlpha (0.10f));
                g.fillRect (x, yLevel, bw * 0.30f, bottom - yLevel);
                g.setColour (juce::Colours::black.withAlpha (0.20f));
                g.fillRect (x + bw * 0.70f, yLevel, bw * 0.30f, bottom - yLevel);
            }

            if (heldDb > 0.0f)
            {
                if (polished)
                {
                    g.setColour (overRed);
                    g.fillRoundedRectangle (x, top, bw, 5.0f, 2.0f);
                }
                else
                {
                    g.setColour (overRed.withAlpha (0.28f));
                    g.fillRect (x - 2.0f, top - 2.0f, bw + 4.0f, 8.0f);
                    g.setColour (overRed);
                    g.fillRect (x, top, bw, 4.0f);
                }
            }
        };

        if (style == 0)
        {
            drawSegmented (x0, barL, heldL);
            drawSegmented (x0 + bw + gap, barR, heldR);
        }
        else
        {
            drawContinuous (x0, barL, heldL);
            drawContinuous (x0 + bw + gap, barR, heldR);
        }
    }

private:
    void resetDisplay()
    {
        meterDisplay.reset();
        processor.pendingSamplePeak.exchange (0.0f, std::memory_order_relaxed);
        processor.pendingTruePeak.exchange (0.0f, std::memory_order_relaxed);
        processor.resetMeterPeaks.store (true);
        meterL.reset();
        meterR.reset();
        dispL = dispR = -120.0f;
        capL = capR = false;
    }

    SpectrumProcessor& processor;
    MeterBallistics meterDisplay;
    MeterBallistics meterL, meterR;
    double lastUpdateMs = 0;
};

// Flecha plegable del medidor lateral: oculta o muestra el medidor.
class MeterCollapseArrow : public juce::Component, public juce::SettableTooltipClient
{
public:
    MeterCollapseArrow() { setTooltip (scUtf8 ("Ocultar / mostrar medidor")); }
    std::function<void()> onClick;

    void setCollapsed (bool c) { collapsed = c; repaint(); }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (juce::Colour (0xff2a2a2a));
        g.fillRoundedRectangle (b, 3.0f);
        g.setColour (hover ? juce::Colour (0xffeea63a) : juce::Colour (0xff9a9a9a));
        const float cx = b.getCentreX(), cy = b.getCentreY();
        juce::Path p;
        // Abierto: apunta a la derecha (ocultar). Oculto: apunta a la izquierda (mostrar).
        if (collapsed) p.addTriangle (cx + 2.5f, cy - 5.0f, cx + 2.5f, cy + 5.0f, cx - 2.5f, cy);
        else           p.addTriangle (cx - 2.5f, cy - 5.0f, cx - 2.5f, cy + 5.0f, cx + 2.5f, cy);
        g.fillPath (p);
    }

    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit  (const juce::MouseEvent&) override { hover = false; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override { if (e.mouseWasClicked() && onClick) onClick(); }

private:
    bool collapsed = false, hover = false;
};

// Fila del constructor de presets: una burbuja a crear (nivel dBFS + rango de
// frecuencias en Hz). colour0 deja el color por defecto del instrumento.
struct PresetBuilderSpec
{
    juce::String name;
    double db = 0.0;
    double lo = 0.0;
    double hi = 0.0;
    juce::uint32 colour = 0;
};

//==============================================================================
// Main Editor (combines MeteringClone architecture + UltimateReference features)
// v0.80: franja de sub-menu propia de un modulo (Medidor/Fase/Espectrograma),
// ubicada justo debajo del rectangulo de ese modulo en la pila.
class ModuleSubBar final : public juce::Component
{
public:
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (juce::Colour (0xff1f1f1f));
        g.fillRoundedRectangle (r, 2.0f);
        g.setColour (juce::Colour (0xff333333));
        g.drawRoundedRectangle (r.reduced (0.5f), 2.0f, 1.0f);
    }
};

// v0.84 (auditoria): estado por-binario del camino FFT legacy. Antes eran
// globales `inline static` compartidos por TODAS las instancias del plugin:
// dos editores abiertos se pisaban las curvas. Ahora cada editor tiene el suyo.
struct LegacyBinState
{
    std::array<float, SpectrumProcessor::bins> binSmoothed {}, binPeak {}, binAveraged {},
        binPower {}, binHeld {}, refBinSmoothed {}, refBinPeak {}, refBinAveraged {},
        refBinPower {}, refBinHeld {};
    std::array<double, SpectrumProcessor::bins> binHeldUntil {}, refBinHeldUntil {},
        binInfPower {}, refBinInfPower {};
    int infFrames = 0;
    bool initialized = false;
};

class SpectrumEditor : public juce::AudioProcessorEditor,
                       private juce::Timer,
                       public juce::FileDragAndDropTarget
{
public:
    static constexpr const char* kReleaseVersion = "0.84"; // v0.84
    static constexpr int kAllInstrumentsId = 100;
    static constexpr int kGraphPanelHeight = 170; // v0.84: alto exacto del panel (18+94+30+28): sin hueco
    // Reffrey reference adaptation: compensate the display slope of the
    // source analyzer (SPAN-like, 4.5 dB/oct by default) when projecting its
    // transcribed marks onto Ultimate Reference's RTA scale. This is a display
    // transformation only: the analyzer measurement and audio are untouched.
    static constexpr int kPresetAdaptOriginal = 1;
    static constexpr int kPresetAdapt3 = 2;
    static constexpr int kPresetAdapt45 = 3;
    static constexpr int kPresetAdapt6 = 4;
    static constexpr int kPresetAdaptDefault = kPresetAdapt45;
    struct Bubble;
    explicit SpectrumEditor (SpectrumProcessor&);
    ~SpectrumEditor() override;
    void presetLibraryWindowClosed(); // v0.84: publico (lo llama el panel anidado al cargar)

    void paint (juce::Graphics&) override;
    // v0.20: static background layer (barra superior, etiquetas, grilla
    // y ticks) se renderiza una vez a imagen y se reutiliza en cada
    // repintado; solo las trazas con datos se redibujan.
    void paintStaticSection (juce::Graphics& g);
    juce::uint64 computeStaticLayerSig();
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    bool keyPressed (const juce::KeyPress&) override;
    void visibilityChanged() override;

private:
    friend struct SpectrumAnalyzerTestAccess;

    // Timer
    void timerCallback() override;

    // Analyzer profiles (Logic vs T-Racks)
    void applyAnalyzerProfile (int profileId);

    // Coordinate mapping
    float xForHz (float) const;
    float hzForX (float) const;
    float yForDb (float) const;
    // Effective frequency range actually shown: base range (full RTA
    // 20 Hz-20 kHz or lowHz/highHz) overridden by graphZoom when active.
    // Every paint-time filter must use this, not lowHz/highHz directly,
    // otherwise a zoomed view draws clamped ticks/traces at the edges
    // (the "distorted view after zoom" bug).
    void viewRangeHz (float& lo, float& hi) const;
    bool graphZoomActive() const;
    // Tick frequencies to label for the current view. When zoomed, the
    // fixed tick lists are too sparse, so 1/3-octave ticks anchored at
    // 1 kHz are generated inside [viewLo, viewHi]. Empty when not zoomed
    // (the caller then uses its fixed lists).
    std::vector<float> viewTickFrequencies (float viewLo, float viewHi) const;

    // Frequency-axis zoom menu entry (public zoom helpers live below).
    void showGraphColourMenu();

    // RTA/FFT engine
    bool shouldUseRta() const;
    juce::Path makeShadowPath (const float* hi, const float* lo, int n, const std::vector<float>& centres,
                               float viewLo, float viewHi, float tiltDbPerOct) const;
    std::array<float, 512> bandShadeMin{}, bandShadeMax{};
    bool shadeValid = false, shadeReset = true;
    void prepareRtaIfNeeded();
    void getBandLayout (int& count, int& first, float& divisions) const;
    void getBandEdges (int index, int count, int first, float divisions, float& low, float& high) const;
    void resetBandState();

    // Helpers
    float tiltSlope() const;
    float lowHz() const;
    float highHz() const;
    float topDb() const;
    float rangeDb() const;
    float releaseDb() const;
    int numBands() const;
    void getDisplayBands (std::vector<float>& centres, std::vector<float>& lows,
                          std::vector<float>& highs) const;
    void displayCurveInto (std::vector<float>& out, const float* src, int n,
                           const std::vector<float>& centres) const;
    std::vector<float> dispCurveScratchRms, dispCurveScratchPeak;
    std::vector<float> computeAverageReferenceBands ();
    void computeReferenceBandRange (std::vector<float>& lowsOut, std::vector<float>& highsOut); // P1: banda min-max del grupo

    // UI state
    void updateVisibility();
    void updateGraphMenuToggle();
    void updatePeakHoldButton();
    void showSettingsMenu();
    juce::Colour accentColour() const;
    void setAccentColor (int idx);
    void applyAccentColour();
    void updateMenuHelpTip();
    void hideMenuHelpTip();
    void showSettings (bool);
    void createSettingsWindow();
    void setGraphLinkEnabled (bool shouldLink);
    void refreshGraphVisibility();
    void setBandViewEnabled (bool shouldShow);
    void setScopeEnabled (bool shouldShow);
    void setDeltaCurveEnabled (bool shouldShow);
    void setReferenceAverageEnabled (bool shouldShow);
    void setLoudnessUpdate (int idx);
    void setDeltaViewMode (int mode);
    int deltaSpan() const;
    void setDeltaSpan (int span);
    void cycleDeltaSpan (int dir);
    void showStatusDump();
    juce::Colour mixGraphColour() const;
    juce::Colour referenceGraphColour() const;
    void showDeltaViewMenu();
    void showFingerprintTable();
    void showMixDiagnosis();
    // v0.78: Coach / QC / ABX / mapa tonal.
    void showReferenceCoach();
    void showQcSummary();
    juce::String buildQcSummaryText() const;
    juce::String buildQcHtml() const;
    std::vector<char> buildQcPdfBytes() const;
    void exportQcHtml();
    void exportQcPdf();
    void startAbxTrial();
    void showAbxDialog();
    void showAbxResult (bool correct);
    void setTonalEnabled (bool shouldShow);
    void setTonalOnly (bool shouldSolo); // v0.81
    // v0.81: respuesta HP/LP dibujada y arrastrable en el grafico.
    float monitorFilterResponseDb (bool isHighPass, float cutoffFreq, float q, float analysisFreq) const; // v0.82: firma corregida
    void filterNodeScreenPos (int kind, float& x, float& y) const; // v0.83: kind 0=HP 1=LP 2=BP
    bool hitFilterNode (juce::Point<float> p, int& kind) const; // v0.83
    void updateFilterFromDrag (int kind, juce::Point<float> p); // v0.83: solo frecuencia
    void drawMonitorFilterResponses (juce::Graphics&);
    float bandPassResponseDb (float fc, float q, float analysisFreq) const; // v0.82
    int monitorSlopeIndex() const; // v0.83: 0=12 dB/oct, 1=24 dB/oct
    void showMonitorFilterBox(); // v0.83: panel de frecuencias tipo imagen 2
    void refreshMonitorFilterButtons(); // v0.83
    void applyListenPreset (int idx); // v0.84: mismas secciones que el panel Filtros
    void drawSpectrumSections (juce::Graphics&); // v0.81
    void tonalCaptureAndPercentiles();
    void drawTonalBalance (juce::Graphics&);
    // v0.79: EQ sugerida por octavas, snapshot de curvas, M/S rapido.
    void setEqSuggestEnabled (bool shouldShow);
    void setEqAvgIdx (int idx); // v0.81: promedio temporal EQ sug.
    void setEqDeadIdx (int idx); // v0.81: zona muerta EQ sug.
    void setEqWideZone (bool wide); // v0.81: zona ancha ±1 oct
    // v0.82: banco de referencias + recomendador.
    struct BankEntry; // definicion completa junto a los miembros EQ
    // v0.84: metadatos opcionales de un preset, extraidos de un audio que el
    // usuario adjunta una vez y guardados en PresetMeta.json (ya no hace
    // falta el archivo para verlos). Clave: "b:<indice>" integrada,
    // "c:<genero>/<nombre>" personal.
    struct PresetMetaEntry
    {
        juce::String key;
        juce::String genre, artist, album, keyText, sourceName;
        float bpm = 0.0f;
        float lufsDb = -120.0f, rmsDb = -120.0f;
        int rating = 0; // 0..5 estrellas del usuario
    };
    void loadRefBank();
    void loadPresetMeta(); // v0.84: metadatos de presets guardados (PresetMeta.json)
    void savePresetMeta();
    int presetMetaIndex (const juce::String& key) const;
    PresetMetaEntry& getOrCreatePresetMeta (const juce::String& key);
    void saveRefBank();
    static bool analyseBankFile (const juce::File&, BankEntry& out);
    void startBankImport (std::vector<juce::File> files, bool updateExisting = false); // v0.84: updateExisting re-analiza entradas ya presentes
    void refreshBankLoudness(); // v0.84: completa LUFS/RMS faltantes conservando rating/tags/manual
    void finishBankImport();
    void chooseBankFiles();
    void chooseBankFolder();
    void clearRefBank();
    // ---- Fase 1a stems: banco portable por hash de contenido ----
    struct StemBankStem { juce::String role, file, label; }; // label: nombre editable del usuario (vacio = role)
    struct StemBankEntry
    {
        juce::String key, name, origin;
        std::vector<StemBankStem> stems;
        juce::int64 offsetSamples = 0; // Fase 1a.1: mix_pos = stem_pos + offset
        bool aligned = false;
        juce::String refPath, genre; // v0.84: explorador del banco (ruta de la referencia + genero para filtrar)
    };
    std::vector<StemBankEntry> stemBank;
    std::vector<std::unique_ptr<juce::AudioBuffer<float>>> stemAudBuffers;
    juce::int64 stemAudOffset = 0; // Fase 1a.1: offset de la entrada cargada
    std::vector<juce::String> stemAudLabels;
    std::vector<int> stemAudEntryIdx; // v0.84: fila de audicion -> indice en StemBankEntry::stems (renombre)
    std::vector<float> stemAudGains;
    std::vector<char> stemSoloStates; // Fase 1b+: solo multiple por stem (1 = incluido en el solo)
    bool stemOffsetPending = false; // ajuste fino en curso: confirmar con debounce (commitPendingStemOffset)
    bool stemOffsetAuditionWanted = false; // el ajuste pidio escuchar (audicion OFF al empezar): encender al confirmar
    juce::int64 stemOffsetLastChangeMs = 0;
    void applyStemOffsetDelta (juce::int64 delta);
    void applyStemOffsetSeconds (double seconds);
    void commitPendingStemOffset();
    juce::String stemAudKey, stemAudPath, stemWatchPath, stemKeyCache;
    juce::String bankPreviewPath; // v0.84: archivo en preview del Banco
    juce::String bankComparePath; // v0.84: archivo de la referencia suelta en comparacion
    juce::StringArray bankCustomGenres; // v0.84: generos del filtro (persistidos en genres.json)
    double bankPreviewHostSR = 0.0; // v0.84: SR del host al decodificar (bankPreviewPath)
    std::unique_ptr<StemBankPopup> stemPopup;
    bool stemPopupPlaced = false; // Fase 1a.1: no recolocar el popup tras el primer show (arrastre)
    // Fase 1b stems IA (Fission): job en background; el hilo de UI polea el
    // progreso/fin desde timerCallback (pollStemAiJob).
    struct StemAiJobState
    {
        std::atomic<float> progress { 0.0f };
        std::atomic<int> stage { 0 };
        std::atomic<double> dlReceived { 0.0 }, dlTotal { 1.0 }, dlSpeed { 0.0 }; // descarga del pack (stage 90)
        std::atomic<bool> finished { false };
        std::atomic<bool> cancel { false };
        std::mutex mutex;
        juce::String error, key;   // protegidos por mutex
        juce::File refFile, packDir, tmpDir; // protegidos por mutex
        double seconds = 0.0;      // protegido por mutex
        int result = 1;            // FissionResult; protegido por mutex
        bool needsDownload = false; // protegido por mutex: descargar el pack antes de separar
    };
    std::shared_ptr<StemAiJobState> stemAiJob;
    std::thread stemAiThread;
    int stemAiLastShown = -1; // stage*1000+pct ya mostrado en el popup
    void startStemAiGeneration();
    void pollStemAiJob();
    juce::File findFissionPackDir() const;
    juce::File stemBankRoot() const;
    juce::String stemKeyForFile (const juce::File& f) const;
    juce::String currentStemKey();
    void loadStemBankIndex(); void saveStemBankIndex();
    StemBankEntry* stemBankEntryForKey (const juce::String& key); // no-const: refresh puede fijar el offset (1a.1)
    void showStemPopup(); void refreshStemPopup(); void renameStemLabel (int audIdx, const juce::String& newName); // v0.84 renombre
    void loadStemBankEntry (int entryIndex); // v0.84: cargar cancion (stems) desde el explorador Banco
    void editStemBankEntry (int entryIndex); // v0.84: lapiz del Banco (nombre + elementos)
    void deleteStemBankEntry (int entryIndex); // v0.84: tacho del header (set entero)
    void deleteStemBankItem (int entryIndex, int stemEntryIndex); // v0.84: tacho de la fila (un elemento)
    bool toggleBankPreview (const juce::File& file); // v0.84: play/pausa de un stem del Banco
    bool seekBankPreview (const juce::File& file, double fraction); // v0.84: seek+play (0..1)
    void stopBankPreview(); // v0.84
    double bankPreviewFraction() const; // v0.84: 0..1 de lo que suena
    bool toggleBankCompare (const juce::File& file, const juce::String& displayName); // v0.84
    void stopBankCompare(); // v0.84: quita la referencia suelta y restaura la anterior
    void loadBankCustomGenres(); void saveBankCustomGenres(); // v0.84: vocabulario del filtro (genres.json)
    void addBankCustomGenre(); // v0.84: dialogo del '+' de generos
    void attachMultitrackToBank();
    void importMultitrackFolder (const juce::File& refFile, const juce::File& folder);
    void loadStemEntryAudio (const StemBankEntry& entry);
    juce::int64 computeStemAlignmentOffset (const juce::File& refFile) const; // Fase 1a.1
    void stemDebugLog (const juce::String& msg) const; // Fase 1a.1: diagnostico a StemDebug.log
    void rebuildStemAuditionMix();
    void clearStemAuditionState();
    static juce::String stemRoleForName (const juce::String& fileName);
    void addSlotReferenceToBank (int slot);
    void showRefBankTable();
    void showReferenceLibrary(); // v0.84: ventana grande de biblioteca
    void showPresetLibrary(); // v0.84: biblioteca de presets (abre el selector de presets)
    void showBankRecommendations();
    void showBankRankingMenu();
    bool buildMixProfile (BankEntry& mix) const;
    void loadBankEntry (int bankIndex);
    static int bankPitchClass (float freq); // v0.82
    static void bankKeyFromChroma (const double chroma[12], int& tonic, int& mode, float& confidence);
    static juce::String bankKeyName (int tonic, int mode);
    static juce::String bankFreqLabel (float freq);
    static void bankFindPeak (const std::vector<float>& centres, const std::vector<float>& db,
                              float lo, float hi, float& freqOut, float& relOut, float broadbandAvgDb);
    static float bankEntryScore (const BankEntry& cand, const BankEntry& mix, float scores[5]);
    static juce::String bankSourceLabel (int src); // v0.82
    static float bankParseBpmText (const juce::String& text);
    static float bankFindBpmInText (const juce::String& text);
    static bool bankFindKeyInText (const juce::String& text, int& tonic, int& mode, bool allowBareNote);
    static bool bankParseKeyText (const juce::String& text, int& tonic, int& mode);
    static void bankReadId3Tags (const juce::File&, juce::StringPairArray& out);
    static void bankReadFlacTags (const juce::File&, juce::StringPairArray& out);
    static juce::String bankMetaValue (const juce::StringPairArray& tags, const char* key);
    void editBankEntry (int bankIndex); // v0.82
    void editBankEntryData (int bankIndex); // v0.84: edicion completa (click derecho en la biblioteca)
    void computeEqSuggest();
    void drawEqSuggest (juce::Graphics&);
    void captureSnapshot();
    void setSnapEnabled (bool shouldShow);
    void drawSnapshots (juce::Graphics&);
    void copyEqSuggestToClipboard();
    void copyScopeView();
    bool deltaCurveEnabled = false;
    bool referenceAverageEnabled = false;
    int avgRefRevision = -1;
    std::vector<float> refBandMinDb, refBandMaxDb; // P1: envolvente min-max de slots (display bands)
    int refRangeRevision = -1;                     // P1
    // P1 width-by-frequency (display only): estimador FFT Mid/Side desde los
    // hops L/R crudos que ya recibe el editor. Off por defecto (sin costo).
    bool widthCurveEnabled = false;
    juce::TextButton widthButton; // P1 ancho
    juce::dsp::FFT widthFft { SpectrumProcessor::order };
    juce::dsp::WindowingFunction<float> widthWindow { SpectrumProcessor::size, juce::dsp::WindowingFunction<float>::hann };
    std::array<float, 2 * SpectrumProcessor::size> widthScratch {}; // P1: JUCE FFT exige buffer 2*getSize()
    std::array<float, SpectrumProcessor::size> widthHistMixMid {}, widthHistMixSide {}, widthHistRefMid {}, widthHistRefSide {};
    std::array<double, SpectrumProcessor::bins> widthPowMixMid {}, widthPowMixSide {}, widthPowRefMid {}, widthPowRefSide {};
    std::array<float, 512> widthMixBand {}, widthRefBand {};
    // Stereo Image: mismos hops, FFTs L/R ADICIONALES (las de Mid/Side que
    // alimentan el overlay "Ancho" no se tocan: mismos valores bit a bit).
    std::array<float, SpectrumProcessor::size> widthHistMixL {}, widthHistMixR {}, widthHistRefL {}, widthHistRefR {};
    std::array<double, SpectrumProcessor::bins> widthPowMixL {}, widthPowMixR {}, widthPowRefL {}, widthPowRefR {};
    std::array<float, 512> widthMixBal {}, widthRefBal {}; // balance L/R por banda [-1,1] (+ = derecha)
    std::array<float, 512> widthBandHz {}; // centros de banda del estimador (etiquetas del panel Stereo)
    StereoImageData stereoData {}; // vista de solo lectura para StereoPanel (arrays fijos)
    std::array<bool, 512> widthMixValid {}, widthRefValid {};
    std::vector<int> widthBinBand;
    int widthMapCount = 0;
    int widthMapSig = -1;
    double widthMapRate = 0.0;
    void resetWidthAnalysis(); // P1
    int deltaViewMode = 0;  // 0 = franja, 1 = solo delta, 2 = barras por zona
    int deltaSpanDb = 5;    // persisted scale: +/-2, +/-5, +/-10 or +/-20 dB
    juce::Rectangle<float> deltaLane, spanUpBtn, spanDnBtn;
    float zoneDb[3]{};
    bool zoneValid = false;
    bool deltaStripActive() const;
    bool soloDeltaActive() const;
    // v0.78: mapa tonal (percentiles p10/p50/p90 de los ultimos ~5 min).
    bool tonalEnabled = false;
    bool tonalOnly = false; // v0.81: ocultar trazas vivas; solo mapa tonal
    std::deque<std::array<float, 512>> tonalMixHist, tonalRefHist;
    std::array<float, 512> tonalMixP10{}, tonalMixP50{}, tonalMixP90{};
    std::array<float, 512> tonalRefP10{}, tonalRefP50{}, tonalRefP90{};
    int tonalBandCount = 0, tonalValidBands = 0;
    std::vector<float> tonalCentres; // v0.82: layout con el que se capturo el historial tonal
    float tonalMixOffsetDb = 0.0f, tonalRefOffsetDb = 0.0f;
    bool tonalHaveRef = false;
    juce::int64 tonalLastCaptureMs = 0, tonalLastPercentileMs = 0;
    // v0.78: timeline QC (1 muestra/s, alineada peak/RMS/TP/LUFS/VU).
public:
    struct QcSample { float tSec = 0, peakDb = -120, rmsDb = -120, truePeakDb = -120, lufsShort = -120, vuDb = -100; };
private:
    std::vector<QcSample> qcHistory;
    juce::int64 qcLastMs = 0;
    float qcClockSec = 0.0f;
    int lastTargetPreset = -1; // v0.78: ultimo preset LUFS aplicado
    // v0.79: EQ sugerida por octavas (delta nivelado ref-mix) y snapshot.
    static constexpr float eqCentres[10] = { 31.5f, 63.0f, 125.0f, 250.0f, 500.0f,
                                             1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f };
    bool eqSuggestEnabled = false;
    bool eqValid = false;
    bool eqBandValid[10] = {};
    float eqDb[10] = {};
    juce::int64 eqLastMs = 0;
    // v0.81: promedio exponencial en potencia por banda (ventana elegible),
    // zona muerta y comparacion por zona ancha de la EQ sugerida.
    double eqMixAcc[512] = {};
    double eqRefAcc[512] = {};
    bool eqAccValid = false;
    int eqAccBands = 0;
    juce::int64 eqAccLastMs = 0;
    static constexpr int eqAvgSecs[6] = { 0, 5, 15, 30, 60, 120 };
    int eqAvgIdx = 2; // 15 s por defecto
    int eqDeadIdx = 1; // 1 dB por defecto
    bool eqWideZone = true;
    // v0.82: banco de referencias. Cada entrada se analiza offline al
    // importarla (espectro por octavas, picos graves/agudos, key y BPM
    // estimados) y se persiste en ReferenceBank.json junto a los presets.
    struct BankEntry
    {
        juce::String name, path;
        double durationSec = 0.0;
        float octaveDb[10] = {};
        bool octaveValid = false;
        float lowPeakHz = 0.0f, lowPeakRelDb = -120.0f;
        float highPeakHz = 0.0f, highPeakRelDb = -120.0f;
        int keyTonic = -1; // 0=Do .. 11=Si
        int keyMode = -1;  // 0 mayor, 1 menor
        float keyConfidence = 0.0f;
        float bpm = 0.0f;
        float bpmConfidence = 0.0f;
        // v0.84: biblioteca de referencias — loudness de la cancion completa
        // (LUFS integrado BS.1770 y RMS, medidos al importar) + puntaje del
        // usuario (0 = sin puntuar) y tags libres separados por comas.
        float lufsDb = -120.0f;
        float rmsDb = -120.0f;
        int rating = 0;
        juce::String tags;
        // v0.82: metadatos del archivo (tags) y origen de key/BPM.
        // Precedencia: manual > tag > nombre de archivo > estimacion por audio.
        juce::String artist, album, genre;
        int year = 0;
        enum Source { srcNone = 0, srcTag = 1, srcFile = 2, srcEstimate = 3, srcManual = 4 };
        int bpmSrc = srcNone, keySrc = srcNone;
    };

    std::vector<BankEntry> refBank;
    std::vector<int> bankRanking;       // ultimo orden recomendado (indices a refBank)
    std::vector<int> bankRankingScores; // puntaje 0..100 alineado con bankRanking
    std::thread bankThread;
    std::atomic<bool> bankImportRunning{false};
    std::atomic<bool> bankImportAbort{false};
    std::atomic<int> bankImportDone{0};
    bool bankImportActive = false;
    int bankImportTotal = 0;
    std::mutex bankMutex;
    std::vector<BankEntry> bankImportResults;

    // v0.84: Biblioteca de referencias (ventana grande estilo preset-browser:
    // filtros a la izquierda, lista con genero/BPM/Key/LUFS/RMS y estrellas
    // clicables a la derecha; tags editables por tema).
    // v0.84: Biblioteca de presets (reemplaza el menu desplegable de carpetas):
    // integradas + personales con genero conocido, carga con doble click y
    // metadatos desde audio adjunto (ver PresetMetaEntry).
    class PresetLibraryPanel : public juce::Component,
                               public juce::ListBoxModel
    {
    public:
        explicit PresetLibraryPanel (SpectrumEditor& ownerRef);
        ~PresetLibraryPanel() override = default;

        void refreshLibrary();

        int getNumRows() override;
        void paintListBoxItem (int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected) override;
        void listBoxItemClicked (int row, const juce::MouseEvent& e) override;
        void listBoxItemDoubleClicked (int row, const juce::MouseEvent& e) override;
        void selectedRowsChanged (int) override {}

    private:
        struct Row
        {
            juce::String key, name, artist, genre, origin; // v0.84: titulo y artista separados
            int comboId = 1;
            int customIndex = -1;
            bool favourite = false;
        };

        SpectrumEditor& owner;
        juce::ListBox list;
        juce::TextEditor search;
        WheelComboBox genreFilter, artistFilter, originFilter; // v0.84: filtro por artista; rueda circular por detent, sin saltos
        juce::TextButton loadButton, attachButton;
        juce::Label statusLabel;
        std::vector<Row> rows;

        void rebuildRows();
        int selectedRow() const;
        void loadRow (int row);
        void attachAudioToRow (int row);
        void resized() override;
        void paint (juce::Graphics& g) override;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PresetLibraryPanel)
    };

    class ReferenceLibraryPanel : public juce::Component,
                                  private juce::ListBoxModel,
                                  private juce::Timer
    {
    public:
        explicit ReferenceLibraryPanel (SpectrumEditor& ownerRef);
        ~ReferenceLibraryPanel() override = default;

        void refreshLibrary();
        void refreshAfterEdit(); // v0.84: tras editar datos con click derecho (filtros + lista, conserva seleccion)
        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        struct FilterModel : public juce::ListBoxModel
        {
            FilterModel (ReferenceLibraryPanel& p, int k) : panel (p), kind (k) {}
            ReferenceLibraryPanel& panel;
            int kind = 0;
            int getNumRows() override;
            void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool rowIsSelected) override;
            void selectedRowsChanged (int) override;
        };

        struct RowComponent : public juce::Component
        {
            explicit RowComponent (ReferenceLibraryPanel& p) : panel (p) {}
            ReferenceLibraryPanel& panel;
            int bankIndex = -1;
            int row = -1;
            void paint (juce::Graphics&) override;
            void mouseDown (const juce::MouseEvent&) override;
            void mouseDoubleClick (const juce::MouseEvent&) override;
        };

        int getNumRows() override;
        void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool rowIsSelected) override;
        juce::Component* refreshComponentForRow (int row, bool isRowSelected, juce::Component* existing) override;
        void selectedRowsChanged (int) override;
        void timerCallback() override;

        int selectedBankIndex() const;
        juce::int64 bankSignature() const;
        void rebuildFilters();
        void rebuildList (bool keepSelection);
        void updateDetail();
        void updateCountLabel();
        void drawRow (RowComponent&, juce::Graphics&);
        void rowClicked (RowComponent&, const juce::MouseEvent&, bool doubleClick);
        void showRowContextMenu (RowComponent&, const juce::MouseEvent&); // v0.84: menu contextual (click derecho)

        SpectrumEditor& owner;
        juce::ListBox genreList, folderList, keyList, ratingList, mainList;
        FilterModel genreModel { *this, 0 }, folderModel { *this, 1 }, keyModel { *this, 2 }, ratingModel { *this, 3 };
        juce::StringArray genreItems, folderItems, keyItems;
        juce::StringArray genreValues, folderValues, keyValues; // "" = Todos; token "\x01none" = sin dato
        std::vector<int> filtered;
        juce::Label countLabel, detailLabel, tagsCaption;
        juce::TextEditor tagsEditor, searchEditor;
        juce::TextButton loadButton, removeButton, keyBpmButton, refreshButton, addFilesButton, addFolderButton;
        juce::TooltipWindow tipWindow { this, 600 };
        juce::Rectangle<int> filterRects[4], mainRect, headerRects[4], mainHeaderRect, detailRect;
        juce::int64 lastSignature = -1;
        bool updatingDetail = false;
        bool rebuilding = false;
    };
    std::unique_ptr<ReferenceLibraryPanel> refLibraryPanel;
    std::vector<PresetMetaEntry> presetMeta; // v0.84: PresetMeta.json
    std::unique_ptr<PresetLibraryPanel> presetLibraryPanel; // v0.84
    std::unique_ptr<juce::DocumentWindow> presetLibraryWindow; // v0.84 (declarado despues del panel de refs: ver orden de destruccion)
    std::unique_ptr<juce::DocumentWindow> refLibraryWindow; // declarado despues: se destruye antes que el panel

    bool snapEnabled = false;
    bool snapValid = false;
    bool snapHaveRef = false;
    int snapBandCount = 0;
    std::array<float, 512> snapMix{}, snapRef{};
    juce::int64 snapTimeMs = 0;
    // v0.81: arrastre de nodos HP/LP + secciones del panel del Espectro.
    static constexpr float kFilterDrawOffsetDb = -12.0f; // la respuesta se dibuja 12 dB bajo el 0 del eje
    bool filterDragActive = false;
    int filterDragKind = 0; // v0.83: 0=HP 1=LP 2=BP (antes bool isHighPass)
    juce::Rectangle<float> spectrumSectionRects[6]; // v0.81: 2 filas x 3 secciones
    void setSoloBand (int index, bool enable);

    // Plot presentation: TDR Prism-style styles (bars / line / fill / half
    // fill / x-ray) and spectral smoothing (raw ... human ERB).
    int plotStyleId() const;
    std::vector<float> displayCurve (const float* src, int n,
                                     const std::vector<float>& centres) const;
    juce::Path makeCurvePath (const float* db, int n,
                              const std::vector<float>& centres,
                              float viewLo, float viewHi,
                              float tiltDbPerOct) const;

    // Keeps the Metering settings panel and the editor's quick controls in
    // sync. The panel edits the APVTS; the visible bars read the quick combos.
    void syncEditorFromParams();
    void setChoiceParam (const char* id, int index);
    void setFloatParam (const char* id, float value);

    // Bubble hit testing: rect of the drawn label and whether the point lies on
    // a drawn bar body (used by the double-click-to-create shortcut).
    int bubbleAt (juce::Point<float>) const;
    bool isOnBarBody (juce::Point<float>) const;
    // Edge hit testing for resizing: returns the bubble index and sets `edge`
    // to 1=left, 2=right, 3=top, 4=bottom; -1 when no edge is under the point.
    int bubbleEdgeAt (juce::Point<float>, int& edge) const;

public:
    void settingsWindowClosed();
    void refLibraryWindowClosed(); // v0.84
    void setGraphView (bool);
    void showPresetMenu();
    // v0.84: biblioteca global de presets de layout (LayoutPresets.xml en la
    // carpeta de datos). Cada preset guarda las secciones pedidas al guardar:
    // distribucion de modulos, ajustes del analizador, ajustes de los demas
    // modulos (APVTS) y vista/tamano de ventana.
    void showLayoutPresetMenu();
    void applyLoudnessMatch (bool allReferences); // v0.84: botones Match de la tira CANAL
    void showLoudnessMatchMenu (juce::Button& target);
    void promptSaveLayoutPreset (bool overwrite, const juce::String& initialName);
    juce::File layoutPresetsFile() const;
    juce::ValueTree loadLayoutPresets() const;
    bool saveLayoutPresets (const juce::ValueTree& root) const;
    int layoutPresetIndex (const juce::ValueTree& root, const juce::String& name) const;
    juce::ValueTree captureLayoutPreset (bool withDistribution, bool withAnalyzer,
                                         bool withModules, bool withWorkspace) const;
    void applyLayoutPreset (const juce::ValueTree& preset);
    void openPresetBuilder (const std::vector<PresetBuilderSpec>& prefill = {},
                            const juce::String& importNote = {});
    void importPresetFromTxt();
    bool applyBuilderBubbles (const std::vector<PresetBuilderSpec>& specs);
    void promptPresetName (bool rename);
    void promptPresetMetadata (bool editSelected = false, bool captureContent = false); // v0.84: captureContent = recapturar burbujas al Guardar
    void quickSavePreset();
    // Overwrites the selected personal preset with the current workspace while
    // keeping Edit mode and the selection intact, so it can be repeated.
    bool overwriteSelectedPreset();
    void toggleFavorite();
    void updateFavoriteButton();
    void buildPresetFolderMenu (juce::PopupMenu&);
    void promptBubbleEdit (int index);
    void promptSongGenreEdit();
    void toggleEditMode();
    bool canEditSavedPreset() const;
    void updateEditButton();
    juce::ValueTree captureUserPreset() const;
    void loadUserPreset (int index);
    void reportPresetResult (const juce::Result& result);
    void refreshCustomPresets (int selectedId);
    // Rescans the presets folder when it changed on disk (files moved between
    // genre folders, renamed, added or removed) and keeps the selected preset
    // pointing at the same entry by name.
    void syncCustomPresetsFromDisk();
    // Built-in songs are also exported as .scpreset files under
    // Presets\<Genero>\ so every preset (personal and
    // built-in) can be browsed, copied or reorganised from Explorer. Moving a
    // built-in file to another genre folder re-categorises the song too.
    juce::File builtinPresetsFolder() const;
    static juce::ValueTree makeBuiltinPresetFile (const SongPreset& song, int index,
                                                  const juce::String& genre,
                                                  const juce::String& artist);
    void syncBuiltinPresetFiles (bool forceRescan = false);
    void setBuiltinSongGenre (int songIndex, const juce::String& genre);

    // Reffrey -> Ultimate Reference reference adaptation (public so regression
    // tests can verify the formula and that relative gaps are preserved).
    static float presetAdaptSlopeForId (int id);
    float presetAdaptSlope() const;
    static float reffreyCompensationDb (float hz, float slopeDbPerOct);
    float songAnchorBaseDb (const SongPreset& song) const;
    float adaptedPresetMarkDb (const SongPreset& song, const PresetMark& mark) const;
    void setPresetAdaptation (int id);

    // Bubble editing (public so tools and regression tests can drive it).
    void addBubble();
    void saveBubbles();
    void loadBubbles();
    juce::Rectangle<float> bubbleRect (const Bubble&) const;
    // Workspace bubbles are hidden while a built-in song is selected; Edit mode
    // and visibility are both required to create, move, resize or delete them.
    bool bubblesAllowedForPreset() const;
    bool canEditBubblesNow() const;

    // Frequency-axis zoom for precise bubble placement (public so regression
    // tests can verify the 20 Hz - 20 kHz limits and the sideways pan).
    void resetGraphZoom();
    void zoomGraphAt (float factor, float anchorX);
    void panGraphZoom (int direction);
    void panGraphByPixels (float dx);

    // Band audition visibility. While a fixed band is soloed the graph only
    // shows that band so the picture matches what is being heard.
    bool bandAuditionActive() const;
    bool soloFromKeyboard = false; // v0.84: solo por banda activado con 1-9 (sin el dibujo grande de la curva)
    bool bandAuditionIncludes (float hz) const;

    // Bubble/mark visibility. An empty filter shows every bubble and mark in
    // the current genre/preset; a non-empty filter shows only that element.
    bool bubbleMatchesFilter (const Bubble&) const;
    bool markMatchesFilter (const PresetMark&) const;
    // A bubble is only drawn/clickable when its octave span overlaps the
    // visible frequency window; otherwise it would pile up on the plot edge.
    bool bubbleVisibleInZoom (const Bubble&) const;
    juce::StringArray buildBubbleFilterMenu (juce::PopupMenu&) const;
    void setBubbleViewElement (const juce::String& element);
    juce::String newBubbleElement() const;

    // Hand-drawn annotations (brush). Each stroke keeps its points as
    // {frequency, level} pairs so it stays glued to the spectrum while the
    // frequency axis is zoomed or panned. Strokes live in the same Preset tree
    // as the bubbles, so they travel with personal presets and saved sessions.
    struct Stroke
    {
        juce::uint32 colour = 0xffeea63a;
        float width = 2.5f;
        std::vector<juce::Point<float>> points; // x = Hz, y = dB (pre display gain)
    };
    enum class BrushTool { freehand, line };

    void setBrushEnabled (bool);
    void showBrushMenu (const juce::Point<int>& screenPos);
    void showAboutBox();
    void exportGraphPng();
    void exportGraphCsv();
    void activateReferenceSlot (int index);
    void beginStroke (juce::Point<float> pos, bool forceLine);
    void extendStroke (juce::Point<float> pos);
    void endStroke();
    juce::Point<float> strokePointFor (juce::Point<float> pixel) const;
    void paintStrokes (juce::Graphics&) const;
    void saveStrokes();
    void loadStrokes();
    void clearStrokes();
    void undoLastStroke();

    // Undo/Redo for bubbles
    void checkpointBubbles();
    void undoBubbles();
    void redoBubbles();
    void updateUndoButtons();

    // Processor reference
    SpectrumProcessor& processor;

    // Shared popup skin for the instrument and preset libraries. Declared
    // before the components so it outlives every control that points at it.
    ScMenuLookAndFeel menuLookAndFeel;
    ScMenuLookAndFeel partsMenuLookAndFeel; // v0.84: menu de partes (element) y renombre de stems, letra chica fija

    // UI Components (UltimateReference style)
    SignalMeter signalMeter { processor };
    MeterCollapseArrow meterArrow;
    bool meterCollapsed = false;
    void setMeterCollapsed (bool collapsed);
    void setMeterStyle (int style);

    // v0.42: pestanas de visualizacion (Meter / Phase / VU / Spectrum / Spectrogram) y modo oscuro.
    // v0.69: modulos simultaneos tipo Metering: varios visibles a la vez,
    // cada uno reescalable con divisores y ocultable; se persiste todo.
    VizTab vizTab = VizTab::spectrum; // primer modulo visible (compatibilidad)
    std::array<bool, 6> modVisible { false, false, false, true, false, false }; // Meter/Phase/VU/Spectrum/Spectrogram/StereoImage
    std::array<double, 6> modHeights { 200.0, 200.0, 280.0, 360.0, 260.0, 260.0 };
    double modScale = 1.0;
    int splitTop[5] { -1, -1, -1, -1, -1 }, splitBot[5] { -1, -1, -1, -1, -1 };
    VizTabBar vizTabBar;
    MeterPanel meterPanel { processor };
    PhasePanel phasePanel { processor };
    VuPanel vuPanel { processor };
    SpectrogramPanel spectroPanel { processor };
    StereoPanel stereoPanel { processor }; // Stereo Image (estilo Metric AB)
    // v0.80: sub-menus visuales por modulo (debajo de su modulo en la pila).
    ModuleSubBar meterSubBar, phaseSubBar, spectroSubBar;
    WheelComboBox meterPreset;
    PhaseModeButton phaseModeBtn{ "Lissajous" };
    JoinedButton phaseResetBtn{ "Reset" }; // v0.84: sin prefijo "Modo:" ni "fase"
    JoinedButton spectroFftBtn{ "FFT" }, spectroWinBtn{ "Ventana" }, spectroChanBtn{ "Canal" };
    JoinedButton spectroHoldBtn{ "Congelar" }, spectroClearBtn{ "Limpiar" }; // v0.84: hold a mano + limpiar (solape quedo en Ajustes)
    juce::Label spectroDrLabel, spectroLufsLabel; // v0.84 opcion C: DR14 / LUFS-M en dos lineas
    juce::Label phaseCorrLabel, meterDeltaLabel; // v0.84: lecturas numericas en las sub-barras
    juce::Rectangle<float> spectrumBarRect; // rect del sub-menu del Espectro (set por layoutModules)
    int subPhaseModeIdx = -1, subSpectroFftIdx = -1, subSpectroWinIdx = -1, subSpectroChanIdx = -1;
    int lastCorrKey = 999999, lastCorrMinKey = 999999, lastMeterDeltaKey = 999999, lastDrKey = 999999, lastSpectroLufsKey = 999999; // v0.84: caches de labels
    std::array<ModuleSplitter, 5> modSplitters; // 6 modulos -> 5 divisores de pila
    // v0.84: layout libre 2D: rects normalizados al area de visualizacion,
    // resize por esquinas/bordes invisibles (sin lock).
    // v0.84: zonas de resize invisibles por modulo (NW,N,NE,E,SE,S,SW,W),
    // estilo ventanas de Windows: se agarra de esquinas/bordes sin solapa.
    std::array<std::array<ModuleResizeHandle, 8>, 6> modResizeZones;
    int hoveredModule = -1; // v0.84: modulo bajo el mouse (contorno tenue al acercar)
    std::array<juce::Rectangle<float>, 6> modRectsNorm { { { 0.0f, 0.0f, 1.0f, 0.2f }, { 0.0f, 0.2f, 1.0f, 0.2f },
                                                          { 0.0f, 0.4f, 1.0f, 0.3f }, { 0.0f, 0.7f, 1.0f, 0.3f },
                                                          { 0.0f, 0.0f, 1.0f, 0.25f }, { 0.0f, 0.0f, 1.0f, 0.25f } } };
    bool modFreeLayout = true;
    juce::Rectangle<float> lastVizArea;
    juce::Rectangle<float> moduleRectPx (int idx) const;
    void setModuleRectNorm (int idx, juce::Rectangle<float> px);
    void resizeModuleBy (int idx, int dwPx, int dhPx, int mask);
    void placeModuleInFreeArea (int idx); // v0.84 fix: al activar un modulo en layout libre, ubicarlo en el hueco vacio mas grande
    void resolveModuleOverlaps (int protagonist); // v0.84: encaje sin solapes (-1 = al cargar)
    std::array<juce::Rectangle<float>, 6> resolvedModuleRects (int protagonist); // v0.84: igual pero SIN persistir (display)
    static constexpr int kSpectroMod = 4; // v0.84: espectrograma ANCLADO (el sistema nunca lo mueve)
    static constexpr int kStereoMod = 5; // Stereo Image
    void setHoveredModule (int idx, bool entered); // v0.84: contorno del modulo al acercar el mouse
    void resetModuleLayout();
    void defaultModuleRects();
    void applyLayoutTemplate (int t);
    void showLayoutChooser();
    const std::array<LayoutTemplateDef, 6>& layoutTemplateDefs() const;
    LayoutChooser layoutChooser;
    std::array<VizPanelBase*, 5> vizPanelPtrs();
    void applyModVisibility();
    void toggleModule (VizTab t);
    void dragModuleBoundary (int which, int dy);
    void saveModSettings();
    void restoreModSettings();
    juce::Rectangle<float> layoutModules (juce::Rectangle<float> area);
    // v0.80: reservas de sub-menu por modulo dentro de la pila.
    float submenuHeightFor (int modIdx) const;
    float reservedSubmenuHeight() const;
    void layoutSubBarButtons (int modIdx, juce::Rectangle<float> bar);
    int phaseCorrTextWidth() const;
    void layoutSpectrumSectionControls(); // v0.84: secciones del Espectro (ambas vistas)
    void syncSubBarLabels();
    bool onlySpectrumModule() const { return modVisible[3] && ! (modVisible[0] || modVisible[1] || modVisible[2] || modVisible[4] || modVisible[5]); }
    void layoutVizArea();

    // MeteringClone's recovered fractional-octave filter bank. This is the
    // actual bar-measurement engine: 20 kHz-anchored grid, prewarped 4th-order
    // Butterworth bands, per-band attack/release and peak hold.
    RtaBank rtaLive, rtaReference;

    // RTA state
    bool lastRtaPath = false;
    int rtaConfigSignature = -1;
    double rtaConfiguredRate = 0.0;

    // Legacy FFT for non-RTA mode
    juce::dsp::FFT fft { SpectrumProcessor::order };
    juce::dsp::WindowingFunction<float> window { SpectrumProcessor::size, juce::dsp::WindowingFunction<float>::hann };
    std::array<float, SpectrumProcessor::bins> power{}, peakTrace{}, held{};
    LegacyBinState binState; // v0.84: estado FFT legacy por instancia (antes globales)
    std::array<float, 512> bandPower{}, bandPeak{}, bandHeld{},
                           referenceBandPower{}, referenceBandPeak{}, referenceBandSmoothed{};
    std::array<float, 512> bandSmoothed{}, bandAveraged{};
    // Delta reading series (Peaks / LUFS with the delta window).
    std::array<float, 512> deltaMixSeries{}, deltaRefSeries{};
    bool deltaSeriesValid = false;
    // RMS curve (fast / medium / slow) drawn as a line over the bars.
    std::array<float, 512> bandRmsCurve{}, referenceBandRmsCurve{};

    // Frame-signature gate (timerCallback): repaint only when the series
    // that feed the bars/curves/marker actually changed; a 500 ms fallback
    // tick guarantees no stale frame can ever stick.
    juce::uint32 lastFrameSig = 0;

    // v0.21 Match % (-1 = sin datos); se recalcula a 1 Hz en timerCallback.
    int matchOverallPct = -1, matchTonoPct = -1, matchLoudPct = -1,
        matchAnchoPct = -1, matchDinPct = -1;
    juce::int64 matchLastMs = 0;
    juce::uint32 lastFrameMs = 0;
    // v0.22 Osciloscopio: ventana mono copiada del procesador en el
    // timer y dibujada encima del grafico cuando esta habilitado.
    bool scopeEnabled = false;
    std::array<float, 1024> scopeMixView{}, scopeRefView{};
    int scopeViewN = 0;
    bool scopeHasRef = false;
    // Infinite timing: running power average over every processed hop.
    std::array<double, 512> bandInfPower{}, referenceBandInfPower{};
    int infFrames = 0;
    float rmsCurveCoef = 0.0f;
    int lastRmsMode = -1;
    // Legacy FFT path: memoised tilt correction (a pure function of
    // sample rate and tilt), rebuilt only when one of them changes.
    std::vector<float> tiltTable;
    float tiltTableTilt = 0.0f;
    double tiltTableRate = -1.0;
    std::array<double, 512> bandHeldUntil{};
    float coefAttack = 0, coefRelease = 0, coefAverage = 0;
    int bandSignature = -1;
    std::array<float, SpectrumProcessor::size> history{}, historyRight{}, historyRef{}, historyRefRight{};
    int historySamples = 0;
    std::array<double, SpectrumProcessor::bins> heldUntil{};
    double diagnosticLastCallbackMs = 0.0, diagnosticMaxCallbackMs = 0.0;

    // Preset marks and bubbles (defined in PresetData.h). `element` groups
    // several bubbles that describe the same instrument (for example the low,
    // mid and high hits of a kick) so the graph can show one element at a time.
    struct Bubble { juce::String genre, element, name; float hz, db; float widthOct = 0.5f; juce::uint32 colour = 0; float heightDb = 0.0f; bool locked = false; };

    // UI Controls
    WheelComboBox analyzerProfile, mode, hold, refs, bands, top, range, rate, tilt, anchor, zoom, detail, channel, axis, graphHeight, plotStyle, smoothing, presetAdapt; // v0.76 (rebuild): rueda circular. Sin selector de filtros 1/6 (rebuild 3): la densidad se define desde barras/detalle.
    // v0.78/v0.81: monitor HP/LP (escucha). v0.81: toggles; la frecuencia y
    // la Q se arrastran desde la curva del grafico (sin presets fijos).
    JoinedButton hpFilterBtn{ "HP" }, bpFilterBtn{ "BP" }, lpFilterBtn{ "LP" }, filterBoxBtn{ scUtf8 ("Filtros\u2026") }; // v0.83: + BP y panel
    juce::TextButton listenPresetBtns[6]; // v0.84: Secciones de escucha directas en la caja FILTROS
    juce::Slider menuGainA, menuGainB, menuGainTrack;
    float refOpacityMul = 1.0f;
    PresetComboBox songs;
    SubtleCombo genre, element;
    juce::TextButton graphMenuToggle{juce::String::fromUTF8("\xE2\x96\xB2")};
    JoinedButton load{"Cargar referencia"}, add{"+ Burbuja"}, clear{"Limpiar"}, reset{"Reset"},
                   presetPrev{"<"}, presetNext{">"}, presetActions{"..."}, layoutButton{"Layout"}, // v0.84: menu de layouts generales
                   favoriteButton{juce::String::fromUTF8("\xE2\x99\xA1")},
                   editButton{"Edit"},
                   topStemsButton{"Stems"}, // Fase 1b+: acceso directo al banco de stems (reemplaza al combo General)
                   peakHoldButton{"Hold"},
                   stereoButton{scUtf8 ("Estéreo")}, monoButton{"Mono"}, sideButton{"Side"},
                   tonalButton{"Tonal"}, tonalOnlyButton{scUtf8 ("Solo tonal")}, // v0.81
                   eqButton{scUtf8 ("EQ sug.")}, snapButton{"Snap"}; // v0.84: grupos unidos sin huecos (JoinedButton)
    UndoRedoButton undoButton{ true }, redoButton{ false }; // flecha "Curva abierta" vectorial (sin glifo Unicode)
    ChannelSegmentButton midQuickButton{"Mono"}, sideQuickButton{"S"}, stereoQuickButton{"Sides"},
                         leftQuickButton{"L"}, rightQuickButton{"R"}; // v0.84: fila CANAL segmentada estilo referencia [icono][Mono][L][S][R][Sides][icono]
    ChannelStripBackground channelStripBackground; // v0.84: fondo continuo de la tira CANAL
    ChannelIconButton channelMonoIconBtn { ChannelIconButton::monoSpeaker },
                      channelStereoIconBtn { ChannelIconButton::stereoSpeakers };
    SaveIconButton saveButton;
    ABButton ab;
    GraphViewButton graphOnly;
    SettingsIconButton settings;
    GraphActionButton freezeButton{GraphActionButton::snowflake}, overlayButton{GraphActionButton::overlay}, deltaButton{GraphActionButton::delta};
    BrushIconButton brushButton;
    // Link toggle (chain icon): when on, mix A and reference B are drawn
    // together; when off, only the selected A/B curve is drawn.
    bool frozen = false, graphLinkEnabled = true,
         mixGraphEnabled = true, referenceGraphEnabled = true,
         infiniteByButton = false,
         bandViewEnabled = false,
         editMode = false,
         graphMenuExpanded = false,
         brushEnabled = false;
    // Frequency zoom override for the graph (0/0 means no zoom).
    double graphZoomLo = 0.0, graphZoomHi = 0.0;
    // Empty means "every bubble/mark in the current genre/preset". A name
    // limits the graph to the bubbles and preset marks of that element.
    juce::String bubbleViewElement;
    // Empty-graph drag-to-pan while the frequency axis is zoomed.
    bool panPending = false, panningGraph = false;
    float panStartX = 0.0f, panLastX = 0.0f;
    int holdBeforeInfinite = 1;
    juce::Label status;
    juce::Slider displayGain;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<float> graph;

    // v0.20: cache de la capa estatica del paint.
    juce::Image staticLayer;
    juce::uint64 staticLayerSig = 0;

    // State
    std::vector<Bubble> bubbles;
    std::vector<Stroke> strokes;
    Stroke strokeDraft;
    bool drawingStroke = false, strokeIsLine = false;
    juce::Point<float> lastStrokePixel;
    BrushTool brushTool = BrushTool::line;
    juce::uint32 brushColour = 0xffeea63a;
    float brushWidth = 2.5f;
    struct EditSnapshot { std::vector<Bubble> bubbles; std::vector<Stroke> strokes; };
    std::vector<EditSnapshot> undoHistory, redoHistory;
    bool dragRecorded = false, inspecting = false;
    juce::Point<float> inspectPoint;
    int dragging = -1;
    std::vector<Bubble> bubbleClipboard;
    juce::Point<float> lastGraphPos { 0.0f, 0.0f };
    void handleBandMenu (int id);
    float snapBubbleHz (float hz) const;
    void generateBubblesFromDelta();
    int hoverBubble = -1, resizingBubble = -1, resizeEdge = 0;
    int holdBeforeOff = 3;
    double lastFrame = 0;

    // One .scpreset file per preset, arranged in genre sub-folders, so the
    // library can be reorganised directly from Explorer (moving a file to a
    // genre folder re-categorises it).
    CustomPresets customPresets { getUltimateReferenceDataDir().getChildFile ("Presets") };
    bool customLibraryReady = false;
    juce::String builtinPresetSignature { "<uninitialized>" };
    std::vector<SongPreset> songPresets;
    bool graphView = true, settingsOpen = false;
    bool soloInPlace = false; // v0.84: segmento S de la tira CANAL (Solo in-place monitor)

    // Settings Panel (from MeteringClone)
    MeteringSettingsPanel settingsPanel;
    std::unique_ptr<juce::DocumentWindow> settingsWindow;
    // Hover help for the settings popup menu; the TooltipWindow also
    // makes visible the editor setTooltip texts (none was ever added).
    std::unique_ptr<juce::Component> menuHelpTip;
    bool settingsMenuHelpActive = false;
    juce::String menuHelpHoverTitle, menuHelpShownTitle;
    long long menuHelpHoverSinceMs = 0;
    juce::TooltipWindow tooltips { this, 800 };
    bool settingsVisible = false;
    int lastFiltersParam = -2, lastChannelParam = -2, lastTiltParam = -2, lastHoldParam = -2;

    // Reference pane: waveform, loop, cues, sync and overlap.
    juce::TextButton refEditor {"Ref"};
    ReferencePanel referencePanel { processor };
    ReferenceSlotBar referenceSlots { processor };
    std::unique_ptr<juce::DocumentWindow> referenceWindow;
    bool referencePaneOpen = false;

    int lastReferenceRevision = -1;

    void showReferencePane (bool shouldShow);
    void createReferenceWindow();
    void referenceWindowClosed();

    // Loads into a specific BluPrint-style slot (-1 appends) and refreshes the
    // selector, the slot strip and the pane.
    void chooseReferenceFile (int slotIndex);
    bool loadReferenceFile (const juce::File&, int slotIndex);
    int firstFreeReferenceSlot() const;
    void rebuildReferenceSelector();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpectrumEditor)
};
