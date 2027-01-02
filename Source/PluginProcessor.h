#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "../third_party/libebur128/ebur128.h"

#include "Parameters.h"

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
 #include <xmmintrin.h>
#endif

// Flush-to-zero + denormals-are-zero guard for the DSP threads. Silent tails
// (filter states, envelopes, ebur128) decay into the subnormal range, where
// x86 multiply/add can stall hard (measured 17x slower on denormal ops).
// Nothing we display can reach that range: the bars floor is -200 dB (1e-10)
// while subnormals live below -758 dB, so every rendered value and reading
// is unchanged.
struct DspFtzScope
{
#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
    DspFtzScope() noexcept : previous (_mm_getcsr()) { _mm_setcsr (previous | 0x8040u); }
    ~DspFtzScope() noexcept { _mm_setcsr (previous); }
    DspFtzScope (const DspFtzScope&) = delete;
    DspFtzScope& operator= (const DspFtzScope&) = delete;

private:
    unsigned previous = 0;
#else
    DspFtzScope() noexcept = default;
#endif
};
#include "Spectrogram.h"
#include "DynamicRange.h"
#include "PhaseScope.h"
#include "VuPpm.h"
#include "MovingRms.h"
#include "PeakMeter.h"
#include "Biquad.h"

#if JUCE_WINDOWS
// v0.84: formato MP4/ALAC/AAC via Windows Media Foundation (JUCE no trae uno).
class MediaFoundationAudioFormat final : public juce::AudioFormat
{
public:
    MediaFoundationAudioFormat();
    ~MediaFoundationAudioFormat() override = default;
    juce::Array<int> getPossibleSampleRates() override;
    juce::Array<int> getPossibleBitDepths() override;
    bool canDoStereo() override;
    bool canDoMono() override;
    juce::AudioFormatReader* createReaderFor (juce::InputStream* input, bool ignoreError) override;
    juce::AudioFormatWriter* createWriterFor (juce::OutputStream*, double, unsigned int, int, const juce::StringPairArray&, int) override;
    using juce::AudioFormat::createWriterFor;
private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MediaFoundationAudioFormat)
};
#endif

class SpectrumProcessor : public juce::AudioProcessor
{
public:
    // SpectrumProcessor constants (for reference track FFT)
    static constexpr int order = 12;
    static constexpr int size = 1 << order;
    static constexpr int bins = size / 2;
    static constexpr int hop = size / 4;

    // Metric AB keeps five fixed cue slots, each with its own loop frame.
    // A negative loop end means "no loop frame stored"; active is false for an
    // empty slot. Slots never renumber when a cue is moved or removed.
    static constexpr int maxReferenceCues = 5;
    static constexpr int maxReferenceSlots = 8;
    static constexpr int referenceLoopPoints = 4;

    struct Cue
    {
        double seconds = 0.0;
        double loopEndSec = -1.0;
        bool loop = false;
        bool active = false;
        juce::String name;
    };

    // Metric AB playback methods: Manual, Latch, Cue and Sync.
    enum class RefPlaybackMode { Manual = 0, Latch = 1, Cue = 2, Sync = 3 };

    // Metric AB loudness matching modes.
    enum class LoudnessMatchMode { ToA = 0, ToB = 1, ToLowest = 2, ToLufs = 3 };

    // BluPrint style saved loops: four recallable loop regions per reference.
    struct LoopPoint
    {
        double startSec = -1.0;
        double endSec = -1.0;
        bool set = false;
    };

    struct Reference
    {
        juce::String name, path;
        juce::AudioBuffer<float> audio;
        double sampleRate = 44100;
        std::array<float, bins> spectrum{};

        // Waveform overview for the reference pane (min/max per bucket).
        std::vector<float> waveMin, waveMax;
        // Fixed five-slot cue bank (Metric AB). Empty slots keep active=false.
        std::array<Cue, maxReferenceCues> cues{};
        // Selected region of the file (the part the user chose to work with).
        double regionStartSec = 0.0, regionEndSec = 0.0;
        // Tempo used to snap cue points to the beat grid. Zero means "use the
        // host tempo, or 120 BPM when no host tempo is available".
        double bpm = 0.0;

        // Per-reference trim so every slot can be loudness matched.
        float gainDb = 0.0f;
        // Cached mean level of the decoded file (dBFS), computed once on load.
        float levelDb = -120.0f;
        // Cached Integrated LUFS of the complete file (BS.1770 gated). Used by
        // Match when no region is marked, so a reference can be matched from
        // its full-song loudness instead of its peak/RMS level.
        float integratedLufsDb = -120.0f;

        // ---- Fingerprint (cached on load, comparable without the audio) ----
        // Crest factor = true-ish peak minus RMS, in dB.
        float crestDb = 0.0f;
        // Mid/side width in 0..1 (sqrt(side / (mid + side))).
        float stereoWidth = 0.0f;
        // L/R correlation in -1..1.
        float correlation = 1.0f;
        // Highest absolute sample value of the file.
        float peakDb = -120.0f;

        // Four saved loops (I-IV) and the last recalled one.
        std::array<LoopPoint, referenceLoopPoints> loopPoints{};
        int activeLoopPoint = -1;
        // Metric AB remembers the selected cue per reference track.
        int selectedCue = -1;

        double durationSec() const noexcept
        {
            return sampleRate > 0.0 ? double (audio.getNumSamples()) / sampleRate : 0.0;
        }
    };

    SpectrumProcessor();
    ~SpectrumProcessor() override;

    // AudioProcessor overrides
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Ultimate Reference"; }
    bool acceptsMidi()  const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // Reference track management
    bool loadReference (const juce::File&, juce::String& error);
    // Loads into a specific slot (replaces it if occupied, otherwise appends).
    bool loadReferenceIntoSlot (const juce::File&, int slotIndex, juce::String& error);
    void selectReference (int index);
    void selectNextReference (int direction = 1);
    bool removeReference (int index);
    void clearReferences();
    int referenceCount() const;

    // Cached whole-file spectrum of one slot (used to average references).
    bool referenceSpectrumSnapshot (int index, std::array<float, bins>& outSpectrum,
                                    double& outSampleRate, float& outGainDb) const;

    // Cached fingerprint summary of one slot (table view).
    struct ReferenceFingerprint
    {
        juce::String name;
        float gainDb = 0.0f;
        float levelDb = -120.0f;
        float integratedLufsDb = -120.0f;
        float crestDb = 0.0f;
        float stereoWidth = 0.0f;
        float correlation = 1.0f;
        float peakDb = -120.0f;
    };
    bool referenceFingerprint (int index, ReferenceFingerprint& out) const;
    // True when at least one slot holds a decoded reference (holes do not count).
    bool hasLoadedReference() const;
    juce::String referenceName (int index) const;
    juce::String referencePath (int index) const; // v0.82: ruta del archivo del slot
    // Stems Fase 1a: mezcla de stems pre-renderizada para audicion (el largo
    // se valida contra la referencia activa; sin buffer valido queda
    // inactivo y el camino de audio es identico al de siempre).
    void setStemAuditionBuffer (std::shared_ptr<juce::AudioBuffer<float>> buf);
    void clearStemAudition();
    bool stemAuditionActive() const { return stemAuditionOn.load (std::memory_order_relaxed); }
    // v0.84: preview de un stem suelto del Banco (fuera del camino de medicion:
    // solo reescribe la salida al final de processBlock si esta activo;
    // inactivo el audio es bit-identico al de siempre).
    void setPreviewBuffer (std::shared_ptr<juce::AudioBuffer<float>> buf); // pos=0 y suena
    void clearPreview();
    void setPreviewActive (bool on);
    bool previewActive() const { return previewOn.load (std::memory_order_relaxed); }
    void setPreviewPositionSamples (juce::int64 pos);
    juce::int64 getPreviewPositionSamples() const { return previewPos.load (std::memory_order_relaxed); }
    juce::int64 getPreviewLengthSamples() const { return previewLen.load (std::memory_order_relaxed); }
    // v0.84: referencia suelta de un stem del Banco (compara sin cargar la
    // cancion ni ocupar una ranura). Al activarla se guarda la ranura activa
    // y al quitarla se restaura. Inactiva el camino es identico al de siempre.
    bool setStandaloneReferenceFromFile (const juce::File& file, const juce::String& displayName,
                                         juce::String& error);
    void clearStandaloneReference();
    bool standaloneReferenceActive() const { return standaloneOn_.load (std::memory_order_relaxed); }
    juce::String activeReferenceName() const;
    int activeReferenceIndex() const;
    std::array<float, bins> referenceSpectrum() const;
    double referenceSampleRate() const;
    juce::int64 referenceLengthSamples() const; // Fase 1a.1 stems: largo de la referencia activa

    // ---- Reference transport -------------------------------------------
    // The active region is the part of the file the user chose at load time
    // (or selected later in the reference pane). Playback is always confined
    // to it; Loop wraps inside it, otherwise playback stops at its end.
    double referenceDuration() const;
    double referencePosition() const;
    void   setReferencePosition (double seconds);

    void   setReferenceRegion (double startSeconds, double endSeconds);
    double referenceRegionStart() const;
    double referenceRegionEnd() const;
    // v0.21: mueve el loop a la seccion mas fuerte de la referencia activa
    // (preferredSpanSec <= 0 = ventana de 8 s o la mitad de la pista).
    bool autoLoopLoudestSection (double preferredSpanSec);
    // v0.22: copia los ultimos n samples mono (mezcla y ref) para el scope.
    void copyScopeWindow (float* mixOut, float* refOut, int n) const;

    void setReferenceLoop (bool shouldLoop);
    bool isReferenceLoop() const;
    void setReferencePlaying (bool shouldPlay);
    bool isReferencePlaying() const;

    // Tempo used to quantize cue points onto the beat grid. When the loaded
    // reference has no explicit BPM, the host tempo is used, then 120 BPM.
    double referenceBpm() const;
    double hostBpm() const; // v0.82: tempo del host (0 si no hay playhead)
    bool referenceHasTempo() const;
    double referenceBarSeconds() const;
    void   setReferenceBpm (double bpm);
    double quantizeReferenceTime (double seconds) const;

    // Follows the host transport with a user offset (reference = host - offset).
    void setReferenceSync (bool shouldSync);
    bool isReferenceSync() const;
    void setReferenceSyncOffset (double seconds);
    double referenceSyncOffset() const;
    void setReferenceWaveViewMode (int mode);
    int referenceWaveViewMode() const;
    int referenceMixWaveRevision() const;
    const std::vector<float>& referenceMixWaveMin() const;
    const std::vector<float>& referenceMixWaveMax() const;

    // Overlap: add the reference to the plugin output so both can be heard.
    // Metric AB calls this the A+B stream. The blend defaults to 0 (A or B
    // only) and can be raised later.
    void setReferenceOverlap (bool shouldOverlap);
    bool isReferenceOverlap() const;
    void setReferenceOverlapGain (float gain);
    float referenceOverlapGain() const;

    // Metric AB stream faders (A = DAW/mix, B = all reference tracks).
    void setMixGainDb (float decibels);
    float mixGainDb() const;
    void setReferenceStreamGainDb (float decibels);
    float referenceStreamGainDb() const;
    float referenceIntegratedLufs() const;
    // v0.23 fix: integrado EN VIVO de la referencia (fallback al de archivo)
    // mientras no haya frames de ref medidos).
    float referenceIntegratedLufsLive() const;
    float referenceTruePeakLive() const; // v0.84: TP en vivo de la referencia (dBTP, -120 = sin medicion)

    // Monitor utilities.
    void setMonitorMode (int mode); // v0.84: 0 passthrough, 1 mid (mono), 2 side matriz, 3 side mono (Metric AB), 4 solo L in-place, 5 solo R in-place, 6 solo L plegado a mono, 7 solo R plegado a mono
    int getMonitorMode() const;
    // v0.78: reinicio REAL de la medicion LUFS (recrea el estado ebur128 en
    // el hilo de audio en el proximo bloque) y de las estadisticas QC/fase.
    void resetLoudnessMeasurement();
    void requestPhaseStatsReset() { chkResetRequested.store (true, std::memory_order_relaxed); }
    // v0.78: valores VU de fabrica (solo parametros APVTS + trims/holds).
    // v0.78: ABX ciego (X = A o B al azar, igualado en loudness al arrancar).
    bool startAbxTrial();
    bool answerAbx (bool guessIsB);
    void endAbx();
    std::atomic<bool> abxActive { false };
    std::atomic<bool> abxAnswerIsB { false };
    std::atomic<bool> abxRevealed { false };
    std::atomic<int>  abxTrials { 0 };
    std::atomic<int>  abxCorrect { 0 };
    // Sample alignment for the A+B stream (Metric AB PDC / sample trim).
    void setReferenceSampleOffset (int samples);
    int referenceSampleOffset() const;

    // Loudness matching (Metric AB Match menu).
    void setLoudnessMatchMode (LoudnessMatchMode mode);
    LoudnessMatchMode loudnessMatchMode() const;
    bool matchReferenceLevel (LoudnessMatchMode mode = LoudnessMatchMode::ToA);
    bool matchAllReferences (LoudnessMatchMode mode = LoudnessMatchMode::ToA);
    // Integrated LUFS of the active reference over its marked region. When the
    // region covers the whole file (or is too short to measure), the cached
    // full-song Integrated LUFS is returned instead.
    float referenceRegionLufs() const;
    // Integrated LUFS of the DAW/mix captured during this session (falls back
    // to the 5 s smoothed RMS level while the first blocks accumulate).
    float mixIntegratedLufs() const;

    // Waveform overview and cues (message thread).
    std::vector<float> referenceWaveMin() const;
    std::vector<float> referenceWaveMax() const;
    // Fixed Metric AB cue bank. Inactive slots are skipped by navigation.
    int referenceCueCount() const;
    bool referenceCueActive (int index) const;
    int referenceCueSlotCount() const { return maxReferenceCues; }
    double referenceCueTime (int index) const;
    juce::String referenceCueName (int index) const;
    void addReferenceCue (double seconds, const juce::String& name);
    void setReferenceCue (int slot, double seconds, const juce::String& name);
    void removeReferenceCue (int index);
    void clearReferenceCues();
    void renameReferenceCue (int index, const juce::String& name);

    // Metric AB style cue slots: each cue carries its own loop frame, the
    // selected cue jumps the playhead and confines loop playback to
    // [cue, cueLoopEnd]. Cue operations are safe to call from the UI thread.
    int  referenceSelectedCue() const;
    void selectReferenceCue (int index, bool startPlayback = true);
    void selectAdjacentReferenceCue (int direction);
    void clearReferenceCueSelection();
    double referenceCueLoopEnd (int index) const;
    bool referenceCueLoopEnabled (int index) const;
    bool referenceCueLoopSet (int index) const;
    void setReferenceCueLoopEnd (int index, double seconds);
    void setReferenceCueLoopEnabled (int index, bool shouldLoop);
    void moveReferenceCue (int index, double seconds);

    // Loop region helpers. Reset restores the full track as loop region;
    // delete removes the marker (and the per-cue loop frame).
    void resetReferenceLoop();
    void deleteReferenceLoopMarker();
    // Metric AB loop editing tools (work on the selected cue or the region).
    void doubleReferenceLoop();
    void halveReferenceLoop();
    void moveReferenceLoop (int direction);
    bool referenceLoopIsFullTrack() const;

    // Four saved loops per reference (BluPrint style Loop point I-IV).
    bool referenceLoopPointSet (int point) const;
    double referenceLoopPointStart (int point) const;
    double referenceLoopPointEnd (int point) const;
    int referenceActiveLoopPoint() const;
    void storeReferenceLoopPoint (int point);
    void applyReferenceLoopPoint (int point);
    void clearReferenceLoopPoint (int point);

    // Per-reference output trim and a 5 second loudness match against the mix.
    float referenceGainDb (int index = -1) const;
    void setReferenceGainDb (float decibels, int index = -1);
    // Foto "índice:gain;..." de los gains de pista tras un Match (solo la
    // activa o todas): la tira CANAL la compara para apagar su icono si
    // algún Track Gain se aleja del valor igualado.
    juce::String referenceGainsSnapshot (bool allReferences) const;
    float mixLevelDb() const;
    float referenceLevelDb() const;

    // ---- Reference fingerprint (cached at load time) -------------------
    // These values are cheap to read from the UI and can be stored in a
    // reference set preset so profiles can be compared without audio.
    float referenceCrestDb (int index = -1) const;
    float referenceStereoWidth (int index = -1) const;
    float referenceCorrelation (int index = -1) const;
    float referencePeakDb (int index = -1) const;
    juce::String referenceFingerprintText (int index = -1) const;

    // ---- Band audition (solo / mix-minus-reference) --------------------
    // mode 0 = off, 1 = isolate the band, 2 = difference (filtered A - B).
    void setBandAudition (int mode, float lowHz, float highHz);
    int   bandAuditionMode() const;
    float bandAuditionLow() const;
    float bandAuditionHigh() const;

    // ---- Automatic latency compensation --------------------------------
    // Estimates the sample delay between the DAW/mix and the reference by
    // cross-correlating the live ring buffers. Returns the lag in samples
    // (positive = reference arrives later) and applies it as sample trim.
    int estimateReferenceLatency (int maxLagSamples = 1024);
    // Normalised correlation score of the last estimate (0..1). Values below
    // ~0.35 mean the material differed and the offset was left untouched.
    float lastLatencyScore() const { return lastLatencyScoreValue.load(); }
    // Convenience wrapper used by the reference menu.
    int autoCompensateLatency() { return estimateReferenceLatency(); }

    // ---- Reference set serialization -----------------------------------
    // Reusable tree of Reference nodes (paths, regions, cues, loops, gains,
    // fingerprints). Used by getStateInformation and by saved sets.
    juce::ValueTree serializeReferences() const;
    bool restoreReferences (const juce::ValueTree& root, juce::String& error);

    // Playback method (Manual / Latch / Cue / Sync).
    void setReferencePlaybackMode (RefPlaybackMode mode);
    RefPlaybackMode referencePlaybackMode() const;

    // Captures the DAW playhead as the sync start ("Set" in Metric AB) and
    // exposes the last host time for the UI.
    void setReferenceSyncFromHost();
    double lastHostTime() const;

    // Bumped whenever the reference list / region / cues change, so the pane
    // knows when to refresh its cached waveform.
    int referenceRevision() const;

    // Analysis FIFO for editor (reference track FFT)
    bool popFFT (std::array<float, hop>& dst,
                 std::array<float, hop>* second = nullptr,
                 std::array<float, hop>* refLeft = nullptr,
                 std::array<float, hop>* refRight = nullptr,
                 bool* matchesCurrentMode = nullptr,
                 std::array<float, hop>* rawLeft = nullptr,
                 std::array<float, hop>* rawRight = nullptr,
                 std::array<float, hop>* rawRefLeft = nullptr,
                 std::array<float, hop>* rawRefRight = nullptr);

    // v0.25 idle: popFFT emite hops de silencio cuando el DAW dejo de
    // alimentar la FIFO, para que el display del editor decaiga al piso.
    bool         popSeenRealHop   = false;
    juce::uint32 lastRealHopMs    = 0;
    juce::uint32 nextSilentHopMs  = 0;

    // Atomic state for editor (lock-free readouts)
    std::atomic<bool> audition{false};
    std::atomic<int> analysisChannel{0};
    std::atomic<bool> resetMeterPeaks{false};

    // Meter readouts (updated from audio thread)
    std::atomic<float> inPeak{0}, inRms{0}, inWidth{0};
    // v0.23: correlacion mix (Emid-Eside)/(Emid+Eside) en -1..+1 (fila Fase).
    std::atomic<float> inCorr{0.0f};
    // v0.21 Match %: referencia-side width + peak/RMS (fuente del crest),
    // misma escala que inPeak/inRms/inWidth de la mezcla.
    std::atomic<float> refWidthVal{-1.0f};
    std::atomic<float> refPeakDb{-120.0f}, refRmsDb{-120.0f};
    // v0.23: correlacion de la referencia (-2 = sin datos).
    std::atomic<float> refCorr{-2.0f};
    // v0.25 Match %: ancho y crest con ventana larga (~1 s). Antes se
    // leian de un solo processBlock (11.6 ms) y el match saltaba entre
    // valores opuestos con la misma cancion. -1 / -120 = sin datos.
    std::atomic<float> matchWidthMix{-1.0f}, matchWidthRef{-1.0f};
    std::atomic<float> matchCrestMixDb{-120.0f}, matchCrestRefDb{-120.0f};
    // Estado de suavizado (solo lo escribe el hilo de audio).
    float matchWidthSm = 0.0f, matchWidthRefSm = 0.0f;
    float matchCrestMixSm = -120.0f, matchCrestRefSm = -120.0f;
    bool  matchMixInit = false, matchRefInit = false;
    std::atomic<float> mixRmsDb{-120.0f};   // 5 s smoothed mix level for matching
    std::atomic<float> meterPeak{0}, meterTruePeak{0};
    std::atomic<float> meterPeakMax{0}, meterTruePeakMax{0};
    std::atomic<float> meterRms{0};
    std::atomic<float> meterLufs{-120}, meterLufsShort{-120}, meterLufsIntegrated{-120};
    // v0.84 (glitches): telemetria del hilo de audio (log de perf): peor
    // bloque de processBlock y bloques que excedieron su presupuesto.
    std::atomic<double> audioBlockMaxMs {0.0};
    std::atomic<unsigned long long> audioBlocksOverBudget {0};
    std::atomic<unsigned long long> audioRefLockMisses {0};
    // v0.78: LUFS completo (LRA, maximos simultaneos, por canal, TP/QC/fase).
    std::atomic<float> meterLra{-120.0f};
    std::atomic<float> lufsMomentaryMax{-120.0f}, lufsMomentaryMaxSec{0.0f};
    std::atomic<float> lufsShortMax{-120.0f}, lufsShortMaxSec{0.0f};
    std::atomic<double> loudnessElapsedSec{0.0};
    std::atomic<float> meterLufsL{-120.0f}, meterLufsR{-120.0f};
    std::atomic<float> measPeakDbL{-120.0f}, measPeakDbR{-120.0f};
    std::atomic<float> measRmsDbL{-120.0f}, measRmsDbR{-120.0f};
    std::atomic<float> measCrestDbL{-120.0f}, measCrestDbR{-120.0f};
    std::atomic<float> measTruePeakDb{-120.0f};
    std::atomic<int> measTruePeakOverCeiling{0}, measTruePeakOver0{0};
    std::atomic<double> qcDcLinL{0.0}, qcDcLinR{0.0};
    std::atomic<float> qcDcDbL{-120.0f}, qcDcDbR{-120.0f};
    std::atomic<double> qcLongestSilenceSec{0.0};
    std::atomic<int> qcSilenceGaps{0};
    std::atomic<int> qcClicksL{0}, qcClicksR{0};
    std::atomic<float> qcClickMaxDb{-120.0f};
    std::atomic<double> qcLastClickSec{-1.0};
    // Mono & Phase Checker (desde el ultimo reset de medicion).
    std::atomic<float> chkCorrMin{1.0f};
    std::atomic<double> chkBelowZeroSec{0.0}, chkBelow02Sec{0.0};
    std::atomic<float> chkMonoDropDb{0.0f};
    std::atomic<float> chkSideRatio{0.0f};
    std::atomic<bool> loudnessResetRequested{false};
    std::atomic<bool> chkResetRequested{false};
    std::atomic<float> pendingSamplePeak{0}, pendingTruePeak{0};
    std::atomic<float> pendingPeakL{0}, pendingPeakR{0};   // pico de muestra por canal (medidor lateral)

    double getCurrentSampleRate() const { return sampleRate.load(); }

    // Diagnostic snapshots
    int analysisQueueSamples() const noexcept { return fifo.getNumReady(); }
    unsigned long long analysisDroppedSamples() const noexcept { return analysisDropped.load(std::memory_order_relaxed); }

    // UI settings persistence (ValueTree for non-APVTS settings)
    juce::ValueTree preset{"Preset"};          // Bubbles, custom presets
    juce::ValueTree uiSettings{"UiSettings"};  // Editor UI state

    void setUiSetting (const juce::Identifier&, const juce::var&);
    juce::var getUiSetting (const juce::Identifier&, const juce::var&) const;

    // Access to DSP objects for editor
    Spectrogram& getSpectrogram() { return spectrogram; }
    // Lock del espectrograma: lo usan el hilo de consumo y el dibujo.
    std::mutex& getSpectrogramLock() { return specLock; }
    // Lecturas de ajustes para la UI (hilo de UI).
    int  uiChoice (const char* id) const { return choice (id); }
    bool uiFlag   (const char* id) const { return flag (id); }
    float uiFloat (const char* id) const { return param (id); } // v0.53: header con calibracion real
    // v0.58: escribir un choice desde la UI (panel VU: chips -> Meter Type).
    void uiSetChoice (const char* id, int idx)
    {
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
        {
            const int steps = juce::jmax (1, p->getNumSteps() - 1);
            p->beginChangeGesture();
            p->setValueNotifyingHost (float (idx) / float (steps));
            p->endChangeGesture();
        }
    }
    // v0.78: escribir un float desde la UI (targets de entrega, presets VU).
    void uiSetFloat (const char* id, float value)
    {
        if (auto* p = dynamic_cast<juce::AudioParameterFloat*> (apvts.getParameter (id)))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (p->range.start, p->range.end, value)));
            p->endChangeGesture();
        }
    }
    void uiSetBool (const char* id, bool value)
    {
        if (auto* par = dynamic_cast<juce::AudioParameterBool*> (apvts.getParameter (id)))
        {
            par->beginChangeGesture();
            par->setValueNotifyingHost (value ? 1.0f : 0.0f);
            par->endChangeGesture();
        }
    }
    // Phase scope: la UI saca todas las muestras L/R enviadas por el audio.
    int  popPhaseSamples (float* outL, float* outR, int maxN);
    // Hilo de UI: aplica la configuracion del espectrograma y procesa la FIFO.
    void drainSpectrogram();

    // ---- v0.42: visualizaciones (pestanas del editor) ----
    // El editor escribe vizTab/vizPpm; el audio publica los atomicos o, para
    // phase (muestras por FIFO) y espectrograma (FIFO + hilo de consumo).
    std::atomic<int>   vizTab { 3 };      // 0 meter, 1 phase, 2 vu, 3 spectrum, 4 spectrogram, 5 stereo
    // v0.84 opt CPU: mascara de visibilidad de la UI (la escribe el editor
    // desde su timer; 0 = nada a la vista / sin editor). El hilo de audio
    // saltea los calculos de las pestanas no visibles y resetea cada
    // medidor en el flanco de subida (arranca fresco, sin mezclar el hueco).
    static constexpr int kVizMeter       = 1 << 0;
    static constexpr int kVizPhase       = 1 << 1;
    static constexpr int kVizVu          = 1 << 2;
    static constexpr int kVizSpectrum    = 1 << 3;
    static constexpr int kVizSpectrogram = 1 << 4;
    static constexpr int kVizStereo      = 1 << 5; // Stereo Image: mismos hops crudos que Spectrum
    void setUiVizMask (int mask) noexcept { uiVizMask.store (mask, std::memory_order_relaxed); }
    int  getUiVizMask() const noexcept    { return uiVizMask.load (std::memory_order_relaxed); }
    bool spectrogramUiActive() const noexcept
    {
        return (uiVizMask.load (std::memory_order_relaxed) & kVizSpectrogram) != 0;
    }
    void setScopeCaptureOn (bool on) noexcept { scopeCaptureOn.store (on ? 1 : 0, std::memory_order_relaxed); }
    void setLatencyCaptureOn (bool on) noexcept { latencyCaptureOn.store (on ? 1 : 0, std::memory_order_relaxed); }
    std::atomic<int> scopeCaptureOn { 0 };   // tier B: espejo (scopeEnabled && ventana visible)
    std::atomic<int> latencyCaptureOn { 0 }; // tier B: captura armada con el editor visible
    std::atomic<int> uiVizMask { 0 };
    int prevUiVizMask = 0; // solo hilo de audio
    std::atomic<bool>  vizPpm { false };  // VU (false) / PPM (true); espejo de vizVuMode==1
    std::atomic<int>   vizVuMode { 0 };   // v0.45: 0 VU, 1 PPM, 2 RMS movil (chips del panel VU)
    std::atomic<float> vizPeakL { -100.0f }, vizPeakR { -100.0f };
    std::atomic<float> vizPeakDb[4] { -100.0f, -100.0f, -100.0f, -100.0f }; // v0.68: pico de bloque dBFS L/R/M/S
    std::atomic<int>   vizVuResetCh { -1 }; // v0.71: canal a reiniciar por clic en LED/numero (-1 = ninguno)
    std::atomic<float> vizRmsDb { -100.0f }, vizCorr { 0.0f };
    std::atomic<float> vizVu[8] { { -100.0f }, { -100.0f }, { -100.0f }, { -100.0f },
                                  { -100.0f }, { -100.0f }, { -100.0f }, { -100.0f } };
    // v0.63: valor VU actual con release de display (numero inferior
    // izquierdo); solo VU L/R/M/S. La aguja usa vizVu (sin release extra).
    std::atomic<float> vizVuVal[4] { { -100.0f }, { -100.0f }, { -100.0f }, { -100.0f } };
    // v0.45: RMS de ventana movil L/R/M/S en unidades de la escala del panel
    // (dBFS RMS menos la referencia RMS: con -18 dBFS de referencia, un RMS de
    // -18 dBFS lee 0). -100 = silencio/piso, igual que vizVu.
    std::atomic<float> vizVuRms[4] { { -100.0f }, { -100.0f }, { -100.0f }, { -100.0f } };
    // v0.51: trims de medidor por canal L/R/M/S en dB (solo lectura del panel
    // VU; no alteran el audio). El editor escribe; el audio suma al publicar.
    std::atomic<float> vizVuTrim[4] { { 0.0f }, { 0.0f }, { 0.0f }, { 0.0f } };
    std::atomic<bool>  vizVuLink { false }; // LINK: L<->R y M<->S se ajustan juntos
    // v0.53: hold de aguja calculado en el hilo de audio (pico intra-bloque,
    // retencion 5 s, caida con tau del medidor). Antes se capturaba en la UI
    // a 30 Hz y perdia picos entre frames. indices: 0-3 VU, 4-7 PPM.
    std::atomic<float> vizVuHeld[8] { { -100.0f }, { -100.0f }, { -100.0f }, { -100.0f },
                                      { -100.0f }, { -100.0f }, { -100.0f }, { -100.0f } };
    std::atomic<float> vizVuRmsHeld[4] { { -100.0f }, { -100.0f }, { -100.0f }, { -100.0f } };
    // v0.58: valor retenido del DISPLAY (numero inferior izquierdo), con su
    // propia retencion (Meter Values Display Hold), separado del hold de
    // aguja de arriba. Mismos indices: 0-3 VU, 4-7 PPM (+RMS aparte).
    std::atomic<float> vizVuDispHeld[8] { { -100.0f }, { -100.0f }, { -100.0f }, { -100.0f },
                                          { -100.0f }, { -100.0f }, { -100.0f }, { -100.0f } };
    std::atomic<float> vizVuRmsDispHeld[4] { { -100.0f }, { -100.0f }, { -100.0f }, { -100.0f } };
    std::atomic<bool>  vizHoldReset { false }; // UI: reiniciar holds en el proximo bloque
    // Espectrograma (v0.44): el audio solo copia muestras a esta FIFO, sin lock.
    // El hilo de UI (drainSpectrogram) las procesa y dibuja. Asi no se pierde audio.
    static constexpr int specFifoSize = 1 << 17;
    juce::AbstractFifo specFifo { specFifoSize };
    std::array<float, specFifoSize> specFifoL {}, specFifoR {};
    std::mutex specLock;                              // protege 'spectrogram'
    struct SpecDrainThread;                           // consume la FIFO sin depender de la UI
    std::unique_ptr<SpecDrainThread> specThread;
    static constexpr int phaseFifoSize = 1 << 15;     // ~0.68 s a 48 kHz
    juce::AbstractFifo phaseFifo { phaseFifoSize };
    std::array<float, phaseFifoSize> phaseFifoL {}, phaseFifoR {};
    void pushPhaseInput (const float* l, const float* r, int n);
    std::vector<float> specScratchL, specScratchR;   // solo hilo de UI
    std::atomic<unsigned> specOverflow { 0 };         // muestras que no cupieron en la FIFO
    std::atomic<unsigned long long> specIn { 0 };     // DEBUG: muestras ofrecidas a la FIFO por el audio
    std::atomic<unsigned long long> specDone { 0 };   // DEBUG: muestras consumidas por el hilo de UI
    std::atomic<bool>     specClearPending { false };
    Spectrogram::Config   specCfg {};                 // solo hilo de UI
    bool                  specHaveCfg = false;        // solo hilo de UI
    int                   specHoldChoice = -1;        // solo hilo spec (v0.84: hold temporizado)
    juce::int64           specHoldUntilMs = 0;        // solo hilo spec
    float detPCache = -1.0f, peakRelCache = -1.0f, valueRelCache = -1.0f; // solo audio (v0.84)
    void pushSpectrogramInput (const float* l, const float* r, int n);
    // v0.43: DR14 (bloques de 3 s por canal; RMS del 20 % mas fuerte; pico = 2do pico).
    // Solo lo toca el hilo de audio.
    std::atomic<float> vizDrDb { -100.0f };
    std::vector<float> drPowL, drPowR, drPkL, drPkR;
    std::vector<float> drScratchPow, drScratchPk; // v0.84: scratch DR14 (solo audio, sin alloc)
    double drAccL = 0.0, drAccR = 0.0;
    float drPkAccL = 0.0f, drPkAccR = 0.0f;
    int drBlockN = 0;
    juce::AudioProcessorValueTreeState& getApvts() { return apvts; }

private:
    // ---- DSP Objects (MeteringClone architecture) ----
    juce::AudioProcessorValueTreeState apvts;

    // v0.84 opt CPU: tabla de punteros crudos APVTS por contenido de id
    // (solo lectura tras el ctor; probing lineal, FNV-1a). param() se llama
    // decenas de veces por bloque desde el hilo de audio y
    // getRawParameterValue busca linealmente por string entre ~200
    // parametros. Miss -> camino original (mismos valores).
    struct ParamCacheEntry { std::string id; std::atomic<float>* raw = nullptr; };
    std::array<ParamCacheEntry, 512> paramCache {};

    Spectrogram   spectrogram;
    DynamicRange  dr;
    PhaseScope    phaseScope;
    VuPpm         vuPpm;
    // v0.53: estado del hold de aguja (SOLO hilo de audio). dB crudos sin
    // trim; el trim se suma al publicar. Ord: 0-3 VU, 4-7 PPM, 8-11 RMS.
    float  vuHoldDb[12]  = { -100.0f, -100.0f, -100.0f, -100.0f, -100.0f, -100.0f,
                             -100.0f, -100.0f, -100.0f, -100.0f, -100.0f, -100.0f };
    double vuHoldAge[12] = { 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 };
    bool   vuHoldInit[12] = { false, false, false, false, false, false,
                              false, false, false, false, false, false };
    // v0.58: estado del hold de display (retencion propia, valores crudos).
    float  vuDispDb[12]  = { -100.0f, -100.0f, -100.0f, -100.0f, -100.0f, -100.0f,
                             -100.0f, -100.0f, -100.0f, -100.0f, -100.0f, -100.0f };
    double vuDispAge[12] = { 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 };
    bool   vuDispInit[12] = { false, false, false, false, false, false,
                              false, false, false, false, false, false };
    // v0.58: cache de ajustes de Meter Settings ya aplicados al VuPpm
    // (el solver de balistica corre solo cuando cambian).
    float specCacheRise = -1.0f, specCacheFall = -1.0f, specCacheOs = -1.0f;
    int   specCacheVuMode = -1, specCacheType = -1;
    MovingRmsEstimator movingRms;   // v0.45: ventana movil (solo hilo de audio tras prepare)
    float lastRmsWindowMs = -1.0f;  // cache para no recalcular la ventana por bloque
    float lastRmsSmoothingMs = -1.0f;
    PeakMeter     peakMeter;

    // ---- Reference Track Handling (UltimateReference) ----
    std::atomic<unsigned long long> analysisDropped{0};
    // v0.20 idle-0: muestras de silencio de entrada desde el ultimo bloque
    // con senal (hilo de audio; relaxed para el gate del commit de la FIFO).
    std::atomic<unsigned long long> quietInputSamples{0};
    // v0.22 Masterscope lite: ultimos samples mono (mezcla y ref) para el
    // osciloscopio del editor; relaxed porque solo sincroniza la vista.
    static constexpr int scopeLen = 2048;
    static constexpr unsigned kScopeMask = static_cast<unsigned> (scopeLen - 1);
    std::array<std::atomic<float>, scopeLen> scopeMixData{}, scopeRefData{};
    std::atomic<unsigned> scopePos{0};
    mutable juce::CriticalSection uiLock;
    mutable juce::CriticalSection refsLock;
    std::vector<std::shared_ptr<Reference>> references;
    std::shared_ptr<Reference> active;
    double refPosition = 0;
    float mixMeanSquare = 0.0f;
    // Last transport state seen from the host (audio thread only) to detect
    // the play -> pause edge and follow it with the reference transport.
    bool lastHostPlaying = false;
    bool lastHostTransportKnown = false;

    // Decodes a file and builds its spectrum/waveform cache. Caller inserts it
    // into the slot list under refsLock.
    std::shared_ptr<Reference> createReferenceFromFile (const juce::File&, juce::String& error);

    // Lock-free transport state shared with the reference pane.
    std::atomic<double> refPlayheadSec{0.0};
    std::atomic<double> refSeekSec{-1.0};
    std::atomic<double> refRegionStartSec{0.0};
    std::atomic<double> refRegionEndSec{-1.0};
    std::atomic<double> refDurationSec{0.0};
    std::atomic<bool>   refLoopEnabled{true};
    std::atomic<bool>   refPlaying{true};
    // True when the reference was paused because the DAW transport stopped, so
    // it can resume by itself when the DAW plays again.
    std::atomic<bool>   refAutoPausedByHost{false};
    std::atomic<bool>   refSyncEnabled{false};
    std::atomic<double> refSyncOffsetSec{0.0};
    // v0.38: mix waveform captured on the reference timeline + display mode.
    std::vector<float> mixWaveMin, mixWaveMax;
    std::atomic<int> mixWaveRevision{0};
    std::atomic<int> refWaveViewMode{0};
    std::atomic<bool>   refOverlapEnabled{false};
    std::atomic<float>  refOverlapGain{0.0f};
    std::atomic<float>  refGainDb{0.0f};
    // v0.23 fix: re-muestreo de la referencia con sinc enventanado (Kaiser
    // beta6.5,49 taps,1024 fases). Con SR igual no se usa (frac=0 = exacto).
    static constexpr int kResTaps = 49;
    static constexpr int kResPhases = 1024;
    std::vector<float> resampleTable;
    double resampleTableSrIn = -1.0, resampleTableSrOut = -1.0;
    void rebuildResampleTable (double srIn, double srOut);
    std::atomic<float>  mixGainDbValue{0.0f};
    std::atomic<float>  refStreamGainDbValue{0.0f};
    std::atomic<float>  refIntegratedLufsDb{-120.0f};
    std::atomic<int>    monitorModeValue{0}; // v0.84: 0 pasa, 1 mid, 2 side matriz, 3 side mono, 4/5 solo L/R in-place, 6/7 solo L/R plegado a mono
    std::atomic<int>    refSampleOffsetValue{0};
    std::atomic<int>    loudnessMatchModeValue{0};
    std::atomic<float>  loudnessTargetLufsValue{-14.0f};
    std::atomic<double> lastHostTimeSec{-1.0};
    std::atomic<double> hostBpmValue{0.0};
    std::atomic<int> hostTimeSigNum{4};
    std::atomic<int> hostTimeSigDenom{4};
    std::atomic<int>    refActiveLoopPoint{-1};
    std::atomic<int>    refSelectedCue{-1};
    std::atomic<int>    refPlaybackMode{0};
    std::atomic<int>    refRevision{0};

    // ---- Band audition -------------------------------------------------
    std::atomic<int>    bandAuditionModeValue{0};
    std::atomic<float>  bandAuditionLowHz{20.0f};
    std::atomic<float>  bandAuditionHighHz{20000.0f};
    std::atomic<bool>   bandAuditionDirty{false};
    // Two cascaded band-pass biquads per channel for the mix and reference.
    // Index 0/1 = mix L/R first/second stage, 2/3 = reference L/R.
    std::array<Biquad, 8> bandAuditionFilters{};
    void rebuildBandAuditionFilters (double sr);

    // ---- Automatic latency compensation --------------------------------
    // Heap buffers keep SpectrumProcessor small enough to stay on the stack
    // in tests and avoid a large per-instance footprint.
    static constexpr int latencyWindow = 4096;
    static constexpr int latencyBlockMax = 8192;
    std::vector<float> latencyMix, latencyRef;       // window rings
    std::vector<float> latencyBlockMix, latencyBlockRef; // per-block scratch
    std::atomic<int> latencyWritePos{0};
    std::atomic<float> lastLatencyScoreValue{0.0f};
    mutable juce::SpinLock latencyLock;
    void ensureLatencyBuffers();

    void resetReferenceTransport (const Reference& r);

    // ---- v0.78: acumuladores de medicion/QC (solo hilo de audio) ----------
    unsigned long long measSamples = 0;
    double measSqL = 0.0, measSqR = 0.0, measSumL = 0.0, measSumR = 0.0;
    float measPeakL = 0.0f, measPeakR = 0.0f, measTruePeakLin = 0.0f;
    int tpOverCeilingCount = 0, tpOver0Count = 0;
    float detPrev1L = 0.0f, detPrev2L = 0.0f, detPrev1R = 0.0f, detPrev2R = 0.0f;
    bool detInit = false;
    unsigned long long silenceRunSamples = 0;
    unsigned long long longestSilenceSamples = 0;
    bool silenceCounted = false;
    int silenceGapCount = 0, clickCountL = 0, clickCountR = 0;
    float clickMaxLin = 0.0f;
    double lastClickSec = -1.0;
    // Phase checker (solo audio).
    float chkCorrMinVal = 1.0f;
    double chkBelow0Sec = 0.0, chkBelow02SecVal = 0.0, chkMonoDropMax = 0.0;
    double chkSideEnergy = 0.0, chkTotalEnergy = 0.0;
    // Monitor HP/LP (solo escucha) y senal de test del VU (solo medidor).
    std::array<Biquad, 64> monitorFilters{}; // v0.83: HP[0..15] LP[16..31] BP[32..63] (secciones x L/R); v0.84: slopes hasta 96 dB/oct
    float monCacheHpKey = -1.0f, monCacheLpKey = -1.0f, monCacheBpKey = -1.0f;
    float monCacheHpQKey = -1.0f, monCacheLpQKey = -1.0f, monCacheBpQKey = -1.0f; // v0.81
    int monCacheSlopeKey = -1; // v0.83
    // v0.84: fase lineal de escucha (FIR post-loop, solo salida; no toca mediciones/FIFO)
    juce::dsp::FIR::Filter<float> monFirHp[2], monFirLp[2], monFirBp[2];
    float monFirHpKey = -1.0f, monFirLpKey = -1.0f, monFirBpKey = -1.0f;
    float monFirHpQKey = -1.0f, monFirLpQKey = -1.0f, monFirBpQKey = -1.0f;
    int monFirSlopeKey = -1;
    bool monFirPhaseKey = false;
    juce::uint32 monFirLastBuildMs = 0;
    std::vector<float> vuTestL, vuTestR;
    double vuTestPhase = 0.0;
    unsigned long long vuTestBurstPos = 0;
    ebur128_state* loudnessState = nullptr;
    int loudnessChannels = 2;
    // v0.23 fix: estado ebur128 propio de la referencia (integrado vivo).
    // v0.78: estados ebur128 mono L/R (LUFS por canal, solo integrado).
    ebur128_state* loudnessStateL = nullptr;
    ebur128_state* loudnessStateR = nullptr;
    void initLoudnessStates (double sr);
    void resetMeasurementStats (double sr);
    ebur128_state* refLoudnessState = nullptr;
    const Reference* refLoudnessOwner = nullptr;
    std::shared_ptr<Reference> cachedActiveRef; // v0.84 (glitches): solo hilo de audio; ultima activa obtenida con lock, se reutiliza si el try_lock falla
    std::shared_ptr<juce::AudioBuffer<float>> stemBufShared; // Fase 1a stems: protegido por refsLock
    std::shared_ptr<juce::AudioBuffer<float>> cachedStemBuf; // Fase 1a stems: solo hilo de audio
    std::atomic<bool> stemAuditionOn { false }; // Fase 1a stems
    std::shared_ptr<juce::AudioBuffer<float>> previewBufShared; // v0.84: protegido por refsLock
    std::shared_ptr<juce::AudioBuffer<float>> cachedPreviewBuf; // v0.84: solo hilo de audio
    std::atomic<bool> previewOn { false }; // v0.84
    std::atomic<juce::int64> previewPos { 0 }; // v0.84: en muestras de la SR del host
    std::atomic<juce::int64> previewLen { 0 }; // v0.84
    std::shared_ptr<Reference> standaloneRef_; // v0.84: protegido por refsLock
    std::atomic<bool> standaloneOn_ { false }; // v0.84
    int standaloneSavedSlot_ = -1; // v0.84: protegido por refsLock
    int refLoudnessChannels = 0;
    size_t refLoudnessSamples = 0;
    std::atomic<float> refLufsIntegratedLive{-120.0f};
    std::atomic<float> refTruePeakLiveDb{-120.0f}; // v0.84: TP vivo de la ref (ebur128 4x, maximo acumulado)
    std::vector<float> refLoudScratch;
    std::vector<float> rmsHistory;
    size_t rmsIndex = 0, rmsCount = 0;
    double rmsSum = 0;
    float peakEnvelope = 0, truePeakEnvelope = 0;
    double peakHoldRemaining = 0, truePeakHoldRemaining = 0;
    size_t loudnessSamples = 0;
    // v0.30: cadencia de queries LUFS (param loudnessUpdateBlocks, default 8)
    uint32_t loudnessQueryCounter = 0;
    bool loudnessWarmMSeen = false;
    bool loudEditorPrevOn = false;        // solo hilo de audio (tier B)
    uint32_t refLoudnessQueryCounter = 0; // solo hilo de audio (tier B)
    bool refLoudGateSeen = false;         // solo hilo de audio (tier B)
    bool loudnessWarmSSeen = false;
    std::atomic<double> sampleRate{44100};

    // Analysis FIFO (shared audio clock for mix + reference)
    juce::AbstractFifo fifo{size * 8};
    std::array<float, size * 8> fifoData{}, fifoDataRight{}, fifoRef{}, fifoRefRight{};
    // Unmixed input pair. The RTA filter bank needs the real L/R so its L+R
    // mode averages the two envelopes exactly like MeteringClone (averaging
    // the mono mix instead cancels uncorrelated stereo content).
    std::array<float, size * 8> fifoRawLeft{}, fifoRawRight{};
    std::array<float, size * 8> fifoRawRefLeft{}, fifoRawRefRight{};
    std::array<unsigned char, size * 8> fifoMode{};


    // Helper methods
    float param (const char* id) const;
    int   choice (const char* id) const;
    bool  flag (const char* id) const;


    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpectrumProcessor)
};
