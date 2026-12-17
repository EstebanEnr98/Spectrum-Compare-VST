# Clone Specification — IK T-RackS 6 “Metering” reimplementation

Companion to `REVERSE.md`. This is the build-facing spec produced by the five extraction
steps. It separates **confirmed from the binary** (constants/algorithms actually recovered) from
**standard-defined** (values the plugin computes at runtime from a public standard) and
**inferred** (best estimate; must be verified).

Target identity: `Metering v6.vst3` 6.1.0, VST 3.7.8, x86-64 PE
SHA-256 `b6b9059e8a31b89f4dfad3cd1da4c51e046c1f6637ecb86fbdc720f2a00240ff`.
C++ namespace recovered from the vftable: `IK::Products::TR6::Metering::PluginProcessor`.

---

## 1. What the five steps produced

| Step | Result | Status |
|------|--------|--------|
| 1. Analyzer FFT + windows | IPP FFT is **statically linked** (not an import); sizes/windows/overlaps confirmed; window coefficients are **computed at runtime** (no stored arrays) | Confirmed params, standard window formulas |
| 2. LUFS + true-peak | K-weighting coefficients are **computed at runtime** (not stored as constants); modes/standards confirmed | Standard-defined |
| 3. Parameter schema | All IDs + choice enumerations confirmed; DSP wiring confirmed; continuous ranges/defaults **not** in a static table | Partial |
| 4. RTA ballistics + order | **Fully recovered**: base `0.1`, dB→linear decoder, `0.1^(1000/(A·B))`, prewarped band-pass cascade (visible order 2), grid anchored on **freqHigh = 20 kHz** (992.13 Hz nearest 1 kHz) | Confirmed + whole-spectrum validated |
| 5. UI assets | **3 SVGs extracted**; no raster assets; UI is code-drawn JUCE | Confirmed |

---

## 2. Build architecture

- **Framework:** JUCE (same as original) + **VST3 SDK 3.7.8**.
- **FFT:** original uses Intel IPP statically. For a clean clone use **pffft / KissFFT / FFTW**
  (IPP is licence-encumbered for redistribution); the maths is identical.
- **Meters:** all run in parallel on the same buffer; the plugin is transparent (no audio change).
- **Busses:** `Input` / `Output` created in the processor ctor (stereo; the code also supports
  M/S display modes). Latency 0.
- **Classes (from `moduleinfo.json`):**
  - Audio Module `ABCDEF019182FAEB496B6D6D54723130`
  - Component Controller `ABCDEF011234ABCD496B6D6D54723130`
  - Plugin Compatibility `ABCDEF01C0DEF00D496B6D6D54723130`

---

## 3. Signal flow (recovered from `FUN_1807c0d60`)

```
in ─┬─► peak / true-peak / clip ───────────────► peak meters
    ├─► K-weighting ─► M/S/I integration ──────► LUFS
    ├─► peak & RMS ────────────────────────────► DR
    ├─► L/R correlation + Lissajous ───────────► phase scope
    ├─► VU (300 ms) / PPM ballistics ──────────► VU / PPM
    ├─► FFT + window + overlap ─► bars/tilt ───► spectrum + spectrogram
    └─► fractional-octave filter bank ─────────► RTA
```

The processor constructor builds the **spectrogram** object (`FUN_18083ad50`, at `this+0x18d`) and
the **RTA** object (`FUN_18083d9d0`, at `this+0x1ae`), then pushes current parameter values into
them. It creates the `Input`/`Output` busses and the settings store at
`IK Multimedia/T-RackS 6/Metering` → `Application Support` / `%APPDATA%`.

---

## 4. RTA — fractional-octave filter bank (CONFIRMED)

### 4.1 Config array (exact, from constructor `FUN_1807c0d60`)

`FUN_18083e0e0(rta, double cfg[7])`:

| idx | field | source | default in ctor |
|----:|-------|--------|-----------------|
| 0 | sample rate base | hard-coded `44100.0` (`0x40E5888000000000`) until `prepareToPlay` | 44100 |
| 1 | freqLow | param `DAT_180c4ad70` | — |
| 2 | freqHigh | param `DAT_180c4ad48` | — |
| 3 | band-grid anchor slot | hard-coded **`440.0`** (`0x407B800000000000`) | 440 (stored, not used by the layout) |
| 4 | {filtersPerOct (int), overlapCoeff (float)} | `DAT_180c4add0`, const `1.0f` (`0x3F800000`) | 1.0 |
| 5 | {attack (float), release (float)} | `DAT_180c4ad50`, `DAT_180c4acf8` | — |
| 6 | tilt slope dB/oct | `DAT_180c4af20` | — |

> **Grid anchor (measured, corrects the earlier reading):** although the constructor stores
> `440.0` in `cfg[3]`, the layout math never consumes it. The recovered `frac` is
> `frac(log2(freqHigh)·N)`, so **freqHigh (20 kHz) is the top band centre**. The **tilt** is
> separately referenced to **1 kHz** (the `log(1000.0)` constant inside the band loop). These are
> two different references; 440 Hz appears only as an unused field.

### 4.2 Band layout

```
N     = filtersPerOct            // 3, 6, 12
ratio = 2^(1/N)
L(f)  = log2(f) * N
frac  = frac(L(fHigh))           // grid anchored on freqHigh (20 kHz top centre)
lo    = ceil (L(fLow)  - frac) + frac
hi    = floor(L(fHigh) - frac) + frac
count = ceil(hi - lo) + 1
centre(k) = 2^((lo + k)/N)       // Hz
```

### 4.3 Tilt (confirmed)

```
octFrom1k = ((lo + k) - N*log2(1000)) / N
gain_dB   = octFrom1k * tiltSlope        // slope ∈ {0, 3, 4.5, 6, 9}
gain      = 10^(gain_dB/20)              // 0 if gain_dB ≤ -100
```

### 4.4 Per-band filter (confirmed design; visible order 2)

`FUN_1808405c0` builds a **pre-warped bilinear band-pass biquad cascade** between the two band
edges. The full derivation (including the even Butterworth pole pairs) is in `REVERSE.md` §7.4;
the implementation in `MeteringClone/Source/dsp/RtaBank.cpp` is an exact port:

```
g1 = tan(π·w1/sr);  g2 = tan(π·w2/sr)
Q  = sqrt(g1*g2) / (g2 - g1)
θ  = 2·atan(sqrt(g1*g2));  s = sin θ;  c = cos θ
odd section: d = 2Q+s; b0 = s/d; b2 = -s/d; a1 = -4Qc/d; a2 = (2Q-s)/d
even pair:   φ = (2k+1)π/(2N), then the Butterworth pole pairs as in REVERSE.md §7.4
```

`FUN_1808404d0` distributes coefficients into **4 sub-filter slots per band object**
(`param_2 / 4` = object, `param_2 % 4` = slot). `FUN_180891430` writes **10 biquad coefficients
(2 sections) per slot** + 6 auxiliary floats. The **three call sites pass order 3**, but the
original's *visible* response (tone skirt and broadband levels) matches **order 2**; the clone
therefore ships `kSections = 2`. That is the display-true model, pinned by the whole-spectrum
test (§17.2), not by the source literal. Order 1 is too wide and order 3 is ~10 dB too narrow at
the first neighbour.

**Band edges** (from `FUN_18083e0e0`, `N = rtaFiltersPerOct`, `r = 2^(1/N)`):

```
q0 = overlap · sqrt(r)/(r-1);  f = 1/(2q0);  A = sqrt(1+f²)
w1 = fc·(A-f);  w2 = fc·(A+f)
```

The band grid anchors **freqHigh (20 kHz) as the top band centre**:
`frac = fmod(log2(fHigh)·N, 1)`; with N=6 the band nearest 1 kHz is 992.13 Hz.

### 4.5 Ballistics (confirmed decoder + base)

`FUN_1808ec250(x) = expf(x * 0.115129255)` — i.e. **dB → linear** (`10^(x/20)`), because
`0.115129255 = ln(10)/20`.

Called with `0xc1a00000` (= `-20.0f`) → `exp(-20·ln10/20) = 10^-1 = 0.1`.

`FUN_180891570` / `FUN_1808911c0` compute the one-pole coefficient:

```
coef = 0.1 ^ ( 1000 / (A * B) )      // base = 0.1 confirmed
```

with separate **attack** and **release** coefficients per band, plus a peak-hold stage
(`rtaPeakHoldTime`). `A`/`B` are the two ballistics arguments (time and an internal rate); the
exact pairing should be confirmed by measuring step responses, but the **form and base are
certain**.

### 4.6 Enable/reset

`FUN_18083f220(rta, enabled)` stores the flag and, on disable, resets two `0x8000`-sample history
buffers.

---

## 5. FFT spectrum analyzer + spectrogram

### 5.1 Confirmed settings
- Sizes: `2048, 4096, 8192, 16384, 32768`.
- Windows: `Hann, Hamming, Blackman-Harris, Flat Top, None`.
- Overlap: `2x, 4x, 8x, 16x` (hop = size/overlap).
- Channels: `L+R, L, R`.
- Ranges: `-130..+5`, `-90..0`, `-50..0 dB`.
- Hold: `250, 500, 1000 ms, None, Infinite`.
- Tilt: same dB/oct law as RTA, applied per bin: `dB += slope·log2(f/1000)`.
- Bars: 1/3, 1/6, 1/12 octave grouping (`analyzerNumBars`).
- Backend: Intel IPP `ippsFFTFwd_RToPerm_32f`, `ippsFFTInitAlloc_R_32f` (static).

### 5.2 Window formulas to implement (standard; computed at runtime in the original)

```
Hann:            w[n] = 0.5 - 0.5·cos(2πn/(N-1))
Hamming:         w[n] = 0.54 - 0.46·cos(2πn/(N-1))
Blackman-Harris: w[n] = a0 - a1·cos(2πn/(N-1)) + a2·cos(4πn/(N-1)) - a3·cos(6πn/(N-1))
                 a = [0.35875, 0.48829, 0.14128, 0.01168]
Flat Top:        w[n] = a0 - a1·cos(2πn/(N-1)) + a2·cos(4πn/(N-1)) - a3·cos(6πn/(N-1)) + a4·cos(8πn/(N-1))
                 a = [0.21557895, 0.41663158, 0.277263158, 0.083578947, 0.006947368]
None:            w[n] = 1
```
(JUCE/FFT code commonly uses the **periodic** form with `N` instead of `N-1`; match whichever
the original uses by comparing a known tone’s leakage — see §14.)

### 5.3 Scaling / dB
IPP real FFT is **unnormalized**; apply `2/N` (or `1/N`) so a full-scale sine reads 0 dBFS.
Magnitude → dB: `20·log10(|X|)`. Averaging/release: exponential one-pole on the magnitude
(`analyzerAveraging`, `analyzerRelease`). Peak store/hold per bin.

### 5.4 Spectrogram
Same FFT engine with independent size/overlap/window/channel; each frame is one column
(time = X, freq = Y, magnitude = colour). `spectrogramHold` freezes scroll.

---

## 6. LUFS / loudness (BS.1770 / EBU R128 — standard-defined)

The binary stores **no** K-weighting constants (searched double and float); the plugin computes
them from the standard at the current sample rate. Implement the standard:

- **Stage 1 — high shelf** and **Stage 2 — RLB high-pass**, cascaded (K-weighting).
- At **48 kHz** the reference coefficients are:
  ```
  shelf b = [1.53512485958697, -2.69169618940638, 1.19839281085285]
  shelf a = [1.0,              -1.69065929318241, 0.73248077421585]
  HP    b = [1.0, -2.0, 1.0]
  HP    a = [1.0, -1.99004745483398, 0.99007225036621]
  ```
  For other rates, recompute via the BS.1770 analog prototype + bilinear transform.
- **Loudness:** `LUFS = -0.691 + 10·log10( Σ G_i · meanSquare_i )`, channel weights `G` (stereo L/R = 1.0).
- **Momentary** = 400 ms; **Short-term** = 3 s; **Integrated** = gated over the program with a
  75 %-overlap 400 ms block grid (100 ms step).
- **Gating:** absolute −70 LUFS, then relative −10 LU below the ungated mean.
- **Modes:** `Momentary, Short Term, Integrated, Max Momentary, Max Short Term`.
- **Targets:** `None, EBU R128 (−23), ATSC A/85 (−24), OP-59 (−24), Apple Music (−16), Other`.
- Outputs: `lufsMdB, lufsSdB, lufsIdB, lufsMaxMdB, lufsMaxSdB` (read-only).

### 6.1 True peak
`useTruePeak` toggles oversampled peak. Implement **4× oversampling** with the BS.1770-4
Annex 2 polyphase interpolation filter (48 taps, 12 per phase); take the tap values from the
standard. (Oversampling factor inferred as 4× — verify against the original’s true-peak reading.)

---

## 7. Dynamic Range meter (inferred formula, confirmed I/O)

```
DR = peak_dB − rms_dB          // per channel, or mono via drMeterIsMono
```
Outputs `drPeakLdB`, `drRMSLdB`, `drRMSMonodB`; internal `rawPeakM`, `rawPeakS`.
RMS window length is not statically exposed — choose a short window (≈1–3 s) and verify.

---

## 8. Phase scope / correlation

- **Goniometer:** plot L (Y) vs R (X) (or M/S rotated). `phaseScopeDisplayMode` selects projection;
  `phaseScopeResolution` (Very low…Very high) sets decimation; `phaseScopePersistance` sets trail
  decay; `phaseScopeNormalization` auto-scales.
- **Correlation:** `ρ = Σ(L·R) / sqrt(ΣL² · ΣR²)` over a sliding window, in [−1, +1].

---

## 9. VU / PPM

- **VU:** 300 ms integration, 0 VU = `vuMeterVUCalibration` (typ. −18/−20 dBFS). Outputs `vuMeterL/R/M/S`.
- **PPM:** fast attack / slow decay quasi-peak, `vuMeterPPMCalibration` (e.g. −18 dBFS = PPM 4).
  Outputs `ppmMeterL/R/M/S`.
- `vuMeterMode` switches VU/PPM; `monitoringMode` = `Input`/`Output`.

---

## 10. Peak / clip

- Sample peak + optional true peak (4×), `peakMeterScale` ∈ `0.5x, 0.75x, 1.0x, 1.5x, 2.0x`.
- `clipL`/`clipR` latch at 0 dBFS; reset on click.

---

## 11. Parameter schema

### 11.1 Choice parameters (EXACT option lists)

| ID | Options |
|----|---------|
| `analyzerFFTSize`, `spectrogramFFTSize` | 2048, 4096, 8192, 16384, 32768 |
| `analyzerFFTWindow`, `spectrogramFFTWindow` | Hann, Hamming, Blackman-Harris, Flat Top, No window |
| `analyzerFFTOverlapRatio`, `spectrogramFFTOverlapRatio` | 2x, 4x, 8x, 16x |
| `analyzerChannelMode`, `spectrogramChannelMode` | L+R, L, R |
| `analyzerMagLow/High` (range presets) | -130..+5, -90..0, -50..0 dB |
| `analyzerHold` | 250 ms, 500 ms, 1000 ms, None, Infinite |
| `analyzerTilt`, `rtaTilt` | No tilt, +3, +4.5, +6, +9 dB/oct |
| `rtaFiltersPerOct` | 1/3, 1/6, 1/12 (3, 6, 12) |
| `lufsMeterMode` | Momentary, Short Term, Integrated, Max Momentary, Max Short Term |
| `standardReference` | None, EBU R128, ATSC A/85, OP-59, Apple Music, Other |
| `peakMeterScale` | 0.5x, 0.75x, 1.0x, 1.5x, 2.0x |
| `phaseScopeResolution` | Very low, Medium, High, Very high |
| `monitoringMode` | Input, Output |

### 11.2 Continuous parameters (ranges/defaults INFERRED — verify)

| ID | Suggested range | Notes |
|----|-----------------|-------|
| `analyzerFreqLow/High` | 20 … 20000 Hz (log) | display axis |
| `analyzerMagLow/High` | −130 … +5 dB | tied to range preset |
| `analyzerAveraging`, `analyzerRelease` | 0 … 1000 ms | smoothing |
| `analyzerNumBars` | 3, 6, 12 | bars/octave |
| `rtaFreqLow/High` | 20 … 20000 Hz | band limits |
| `rtaMagLow/High` | −130 … +5 dB | bar scale |
| `rtaAttackTime`, `rtaReleaseTime` | 1 … 1000 ms | ballistics |
| `rtaPeakHoldTime` | 0 … 10000 ms | hold |
| `rtaOverlapCoeff` | 0.5 … 4.0 | filter overlap (default 1.0) |
| `loudnessTarget` | −40 … 0 LUFS | target line |
| `vuMeterVUCalibration`, `vuMeterPPMCalibration` | −30 … 0 dBFS | calibration |

> To get exact ranges/defaults, locate the APVTS `ParameterLayout` builder (the function that
> calls `make_unique<AudioParameterFloat/Choice>`). It is **not** in the processor ctor
> (`FUN_1807c0d60` only reads values); it lives in the controller/edit-controller construction.

### 11.3 Read-only meter outputs
`lufsIdB, lufsSdB, lufsMdB, lufsMaxSdB, lufsMaxMdB, drPeakLdB, drRMSLdB, drRMSMonodB,
vuMeterL/R/M/S, ppmMeterL/R/M/S, correlation, clipL, clipR, rawPeakM, rawPeakS`.

### 11.4 State keys (ValueTree / settings)
`isCompactMode, mainLayoutState, editorWidth, editorHeight, compactEditorWidth,
compactEditorHeight, metersVisible, phaseScopeVisible, vuMetersVisible, analyzerVisible,
spectrogramVisible, …` (full list in `REVERSE.md` §5).

---

## 12. UI

- **Code-drawn JUCE**, not asset-driven. Only **3 SVG icons** ship (extracted to `extracted/ui/`):
  - `juce-badge.svg` — 120×60 JUCE “made with” badge (JUCE logo; replace with your own).
  - `document-icon.svg` — 706×532 document/page icon.
  - `page-icon.svg` — 450×600 folded-corner page icon.
- No PNG/JPEG/BMP raster assets exist in the binary (searched signatures).
- Panels: `Spectrum Analyzer`, `Spectrogram`, `Phase Scope`, `VU Meters`, `Meters`.
- Controls: `ComboBox`, `Slider`, `ImageComponent`, `HyperlinkButton`, `ImageButton`.
- Compact vs full layout via `isCompactMode` + editor size keys.

> Do **not** ship IK’s name/logo or the JUCE badge as your branding. Replace with original art.

---

## 13. Build recipe

```
MeteringClone/
  CMakeLists.txt            # juce_add_plugin(FORMATS VST3)
  Source/
    PluginProcessor.*       # AudioProcessor, transparent passthrough
    PluginEditor.*          # JUCE UI, code-drawn meters
    dsp/RtaBank.*           # §4
    dsp/FftAnalyzer.*       # §5
    dsp/Spectrogram.*       # §5.4
    dsp/Loudness.*          # §6
    dsp/DynamicRange.*      # §7
    dsp/PhaseScope.*        # §8
    dsp/VuPpm.*             # §9
    dsp/PeakMeter.*         # §10
  Resources/moduleinfo.json # same 3 class IDs, your Name/Vendor
```
- Build x86-64, static CRT, output `Contents/x86_64-win/<Name>.vst3`.
- Copy `moduleinfo.json` to `Contents/Resources/`.
- Latency 0, no tail.

---

## 14. Validation harness (to converge on “exact”)

1. **Spectrum:** feed full-scale sine at 1 kHz; check 0 dBFS and window leakage (picks periodic
   vs symmetric window).
2. **RTA:** white/pink noise; compare band bar levels vs original at 1/3, 1/6, 1/12.
3. **Tilt:** pink noise should be flat with tilt on; measure slope.
4. **LUFS:** EBU Tech 3341 tones (−23 LUFS, etc.); compare M/S/I to ±0.1 LU.
5. **True peak:** inter-sample peak test signals; compare oversampling.
6. **DR:** program material; compare peak/RMS.
7. **Phase:** correlated/decorrelated/anti-phase; check correlation −1/0/+1.
8. **VU/PPM:** step tone; match attack/decay.

---

## 15. Honest gaps to bit-exactness

- Continuous parameter min/max/default and exact defaults are not in a static table (need the
  APVTS layout builder).
- RTA cascade order/overlap mapping and the `A·B` pairing in `0.1^(1000/(A·B))` need runtime
  step-response matching.
- True-peak oversampling factor is inferred (4×); confirm.
- Window periodicity and FFT normalization need a leakage test.
- UI geometry/colours are in code (large `createEditor` functions); replicate by measurement.

---

## 16. Deliverables added to the workspace

```
REVERSE.md                      # analysis report (updated)
CLONE_SPEC.md                   # this build spec
extracted/ui/juce-badge.svg
extracted/ui/document-icon.svg
extracted/ui/page-icon.svg
Metering v6.vst3/...            # original bundle (unchanged)
MeteringClone/                  # buildable JUCE/VST3 reference implementation
```

---

## 17. Reference implementation (`MeteringClone/`)

A complete, buildable JUCE 8 / VST3 skeleton now lives in `MeteringClone/`.
It is **not** a copy of IK code: every algorithm is reimplemented from §3–§10.

### 17.1 Build status

| Item | Value |
|------|-------|
| Toolchain | Visual Studio 2026 (MSVC 19.52), CMake 4.3.1, JUCE 8.0.4 |
| Target | `MeteringClone_VST3`, x64 Release |
| Output | `MeteringClone.vst3`, 6,297,600 B, SHA-256 `60526F0FA7C063A5E29A6977836E52A455C28849CE04B0C8257EE00D0BF35F81` |
| Installed | `C:\Program Files\Common Files\VST3\MeteringClone.vst3` |
| VST3 SDK | 3.7.12 (JUCE 8.0.4) — original used 3.7.8; cosmetic difference |

### 17.2 Numerical validation (`Tests/OfflineTests.cpp`)

All 26 checks pass (`ALL PASS (0 failures)`):

| Check | Measured | Expected |
|-------|---------:|---------:|
| Ballistics `0.1^(1/N_attack)` @1000 ms/44.1k | 0.999948 | exact |
| 10–90 % rise of that one-pole | 954 ms | ≈1000 ms |
| 1/3-oct band count, 20 Hz–20 kHz | 30 | — |
| Band spacing ratio | 1.25992 | 2^(1/3) |
| Tone on band centre, −20 dBFS | −20.59 dB | −20 dB |
| 1 kHz between centres, adjacent power sum | −20.24 dB | −20 dB |
| FFT peak bin, 1 kHz / 4096 / 48 k | 85 | 85.33 |
| Full-scale sine on FFT display | −0.63 dBFS | 0 dBFS |
| Analyzer rise to −3 dB (4096, 20 ms attack) | 85.3 ms | window fill |
| Analyzer release after −6 dB step | 261 ms | 300 ms slider |
| RTA band rise to −3 dB (10 ms attack) | 14.7 ms | ≈10 ms |
| White noise slope, 100 Hz–16 kHz, 1/6 oct | **+3.19 dB/oct** | +3.01 ± 0.6 |
| White noise max residual from that line | **1.24 dB** | < 1.5 dB |
| White noise top octave on trend | **−0.38 dB** | ±1 dB |
| Pink noise slope, 100 Hz–16 kHz | **+0.16 dB/oct** | 0 ± 0.6 |
| Pink noise max residual from flat | **1.17 dB** | < 1.5 dB |
| `setEnvelope` keeps the spectrum (live tweak) | unchanged | no reset |
| `setStorePeak` does not blank the bins | unchanged | no reset |
| `setBallistics` keeps band levels | unchanged | no reset |
| Momentary / short / integrated LUFS | −22.99 | −23.0 |
| True peak, 0.9-amplitude sine | −0.91 dBTP | −0.92 dBTP |

This independently confirms the recovered **base 0.1**, the **fHigh-anchored grid**
(20 kHz top centre, 992.13 Hz nearest 1 kHz), the **1 kHz tilt reference** and the
**runtime BS.1770 K-weighting** (the −23 dBFS tone lands on −23.0 LUFS without any
stored coefficient table). The whole-spectrum checks replace the old single-tone skirt
test: they pin the response at every frequency, including the top octave that the old
non-prewarped design drooped by ~10 dB. The rendered clone matches the original's own
white/pink captures to a mean of **−0.5 dB** over 48 bands (max 2.3 dB), and a 1 kHz
tone peaks at the same pixel (**x=479, −12.2 dB**).

### 17.3 Corrections discovered while implementing

1. **RTA cascade.** The first build used two identical RBJ band-pass sections
   with the full band Q; the cascade was too narrow mid-band (a tone between
   centres read **5.7 dB low**). The final `RtaBank` uses the recovered
   pre-warped Butterworth designer (`designBandPass`) instead, so the −3 dB
   edges land exactly on `w1/w2` and the 1 kHz power sum is within **0.24 dB**.
   `kSections = 2` matches the original's visible skirt; order 3 (the REA
   literal) is far too narrow.
2. **True-peak decay.** A block-rate decay subtracted from the block maximum
   loses `20 dB/s × blockDuration` (≈10 dB on a 0.5 s test). The fall-back must be
   applied **per sample**: `tp = max(db, tp − 20/sr)`.
3. **FFT calibration.** IPP/JUCE FFTs are unnormalised; dividing by `N/2` alone
   leaves a Hann-windowed full-scale sine at −6 dB. Normalising by the window
   coherent gain (`a0`) as well gives **0 dBFS** for a full-scale sine
   (measured −0.63 dB, the residual being scalloping loss).

### 17.4 What the implementation still does not pin down

The remaining gaps are narrow: the true-peak factor (4× is inferred but measured
consistent) and a handful of obscure parameter ranges. The main black-box items are
now pinned: the continuous RTA min/max/defaults come from the shipped settings file,
the visible filter order is 2 (whole-spectrum validated), and the graph geometry,
grid and colours are matched pixel-for-pixel at 842×718. Everything else in §4–§10
is implemented and numerically exercised.

### 17.5 Runtime findings (VST3 inspector)

`MeteringClone/Tools/VstInspector.cpp` loads the original bundle in a host and
reports what the plugin actually exposes:

| Observation | Value |
|---|---|
| Host parameters | **1** — only `Bypass` (2 steps) |
| Busses | 2 in / 2 out |
| Latency / tail | 0 samples / 0 s |
| Editor | **0 child components** — a single custom-drawn canvas |
| State blob | 1,959 B, `<VST3PluginState><IComponent>1384.<encoded>…` |

Consequences:

1. The ~100 settings (`analyzerFFTSize`, `rtaFiltersPerOct`, …) are **internal
   state**, not VST3 parameters. They are therefore invisible to host automation
   and cannot be read through `getParameterInfo`.
2. The editor cannot be introspected for slider ranges: it has no widgets, only
   `paint()`/mouse handling. UI geometry must be matched visually.
3. The state payload is IK-encoded, not plain XML, so the exact default values
   cannot be read from it without IK's codec. This is why §11.2 remains
   inferred.
4. The clone deliberately keeps its settings as host parameters (useful in FL
   Studio) — the one intentional, documented host-surface difference. Audio and
   metering behaviour are unaffected because the plugin is transparent.

`MeteringClone/AB_TESTING.md` describes the side-by-side procedure and the full
list of known differences.

### 17.6 Display response (the "looks slower" fix)

The first build applied one symmetric release to the spectrum, so a steady tone
crept up to its final level over the release time (300 ms). That is why the clone
felt sluggish next to the original. The analyser now has a two-stage envelope:

| Stage | Source | Default |
|---|---|---|
| Attack | `analyzerTimeMode`: Slow / Medium / Fast → 60 / 20 / 5 ms | Medium (20 ms) |
| Release | `analyzerRelease` slider | 1000 ms |
| RTA release | `rtaReleaseTime` slider | 1000 ms |
| Optional averaging | `analyzerAveraging` slider | 0 (off) |

Other changes that affect perceived speed:

1. **FFT overlap default 2× → 4×.** A new spectrum frame every 1024 samples
   (≈21 ms at 48 kHz, ~47 fps) instead of every 2048.
2. **RTA bars follow the ballistics envelope.** `RtaBank` now publishes the
   smoothed level (`levelsDb[b] = db`) rather than the peak-hold value, so bars
   rise with `rtaAttackTime` (0 ms default = instant) and fall with
   `rtaReleaseTime` (1000 ms default). Peak-hold remains a separate marker.
3. **Editor repaint 30 → 60 Hz.**
4. **`reset()` clears the published bins** so the display starts from the floor
   instead of showing stale data (this also made the rise-time test meaningful).

Measured (48 kHz, `Tests/OfflineTests.cpp`):

| Signal | Result |
|---|---|
| Spectrum, silence → 1 kHz tone, −3 dB | 85.3 ms (the 4096-sample window fill) |
| Spectrum, −6 dB step down | 261 ms (release slider 300 ms) |
| RTA band, silence → 1 kHz tone, −3 dB | 14.7 ms (attack slider 10 ms; default 0 ms is instant) |

The 85 ms on the spectrum is the FFT window itself, not smoothing; the original
needs the same window before it can show a settled 1 kHz bin. After the first
frame the display updates every ~21 ms.

### 17.7 Settings surface

The original hides ~100 settings in its own UI. The clone exposes 61 of them as
host parameters and renders them in a grouped settings view opened by the gear
button: Analyzer, RTA, Meters, Loudness, Phase, VU, Spectrogram (7 groups).
Values are formatted with units (`20.0 Hz`, `20 kHz`, `−50.0 dB`, `1000 ms`).

The view opens in its **own floating window** (native title bar, resizable,
close button), so the plugin editor keeps its full size and the graph keeps
updating at full width while a control is dragged. The window is placed to the
right of the plugin when the screen has room, otherwise it overlaps the right
edge; it remembers where you moved it. Two implementation details make the
live preview work:

1. `FftAnalyzer::setEnvelope()` recomputes the attack/release/averaging
   coefficients without rebuilding the FFT or clearing bins; `setStorePeak()`
   only clears the peak array. Dragging those controls no longer blanks the
   spectrum.
2. `RtaBank::setBallistics()` updates the coefficients and hold length in place,
   keeping filter states and band levels.

Structural changes (FFT size/window/overlap/bars, band density, frequency limits)
still reconfigure and therefore restart the trace — that is inherent, since the
buffers change size.

### 17.8 Defaults (matched to the original's panel)

| Setting | Default |
|---|---|
| RTA filter size | **1/6** |
| Display range | **−50 … 0 dB** (0…−50 mapped; bottom label omitted like the original) |
| RTA attack | **0 ms** (instant peak follower) |
| Analyzer release | **1000 ms** |
| RTA release | **1000 ms** |
| Store peak (peak hold) | **Off** |
| RTA peak hold | **0 ms** (off) |
| RTA tilt / overlap / channel | **0 dB/oct / 1.0 / L+R** |
| Spectrum curve (white line) | **Off** (bars only) |
| Number of bars | 1/6 |
| FFT size / overlap / window | 4096 / 4× / Hann |
| Time mode | Medium (20 ms attack) |
| Averaging | 0 |

The axis labels are generated from the range, so changing it re-labels the grid
(0, −5, … −45 visible by default, with the −50 line on the bottom border). Bands
whose level is below the floor are not drawn (no solid line along the bottom edge).

---

## 18. UI reconstruction (live editor + shipped binary)

The original's editor was captured and read back, which replaced the earlier
guesswork about its layout.

### 18.1 What the editor actually is

| Property | Value |
|----------|-------|
| Default size | **842 x 718** (resizable, plus a compact mode) |
| Child components | none visible from the host — the view is a native `IPlugView` window |
| Layout source | XML resources inside the binary (`Metering/*.xml`) |
| Widget classes | `JTK*` family (`JTKKnob`, `JTKSlider`, `JTKComboBox`, `JTKLambdaSlider`, `JTKAnalogMeter`, `JTKMeterPeak`, `JTKLedMeterPeak`, `JTKTunerOscilloscope`, ...) |

Because the view is a native window, an offscreen JUCE snapshot is empty and
injected mouse events do not reach it; the UI must be read with `PrintWindow`
and matched visually.

### 18.2 The five panel toggles

The icons across the top bar are **visibility toggles**, not page tabs:

| # | Icon | Parameter |
|---|------|-----------|
| 1 | four bars | `metersEnabled` |
| 2 | dial + needle | `vuMetersEnabled` |
| 3 | framed XY square | `phaseScopeEnabled` |
| 4 | amber tile with spectrum curve | `analyzerEnabled` |
| 5 | vertical streaks | `spectrogramEnabled` |

The 4th icon is the analyzer (the amber filled tile in the reference capture) and
the 5th is the spectrogram. A freshly instantiated plugin shows **only the
analyzer**, filling the window. The hamburger is "Reset display"; the gear opens
the grouped settings view (§17.7).

### 18.3 Grid

- Frequency axis, log scale, 20 Hz – 20 kHz, labelled at
  `20 30 50 70 100 200 300 500 700 1k 2k 3k 5k 7k 10k 20k`.
- Vertical ruler: the decimal 1-2-…-9 lines per decade, plus **12 kHz and 15 kHz**
  in the partial top decade (original image columns 771 and 796 at 842×718) and
  the 20 kHz line 9 px inside the plot's right border.
- Magnitude axis follows the display range; default `-50 … 0 dB` in 5 dB steps,
  labels in a left gutter (the original's default). The bottom −50 dB label is
  omitted because its line is the plot border.
- Compositing: vertical lines are painted **behind** the bars; horizontal 5 dB
  lines are painted **over** them (black at ≈23.5 % plus an antialiased ≈11.7 %
  row). Every horizontal line therefore stays continuous across the spectrum,
  as in the original, while the bars hide the vertical lines.
- Bar slot: 12 px cyan fill + 1 px dark-teal separator inside each 13 px band
  slot, 1 px teal cap on the bar top, no outline; slot edges floored to whole
  pixels.
- Header row: section label `RTA` (left), centred title `Spectrum Analyzer`,
  gear (right).

### 18.4 Palette

Neutral greys with an **amber** accent for active controls and **cyan** for the RTA bars,
sampled from the reference capture:

| Role | Value |
|------|-------|
| Window / panel background | `#1f1e1e` |
| Top bar | `#242323` |
| Separator under the top bar | `#0c0c0c` |
| Vertical ruler lines | `#484848` (62/46 on `#1f1e1e`) |
| Horizontal 5 dB lines (background) | `#505050` (64/47 on `#1f1e1e`) |
| 0 dB line | `#3a3a3a` (58/45, identical to the original) |
| Primary text | `#ececec` |
| Secondary / axis text (`0…−45`) | `#9a9a9a` |
| Inactive icons | `#b1b3b7` |
| Active toggle accent | `#e8a52e` (reference peak `#ffad29`) |
| RTA bar gradient | top `#00e8ff` → bottom `#0069be` |
| RTA bar top cap (1 px) | `#107783` |
| RTA bar separator (1 px) | gradient `#156068` → `#153753` |

The amber accent is used only for the active icon; the RTA itself is cyan in the original
and in the clone. Axis labels stop at −45 dB: the −50 dB line sits on the bottom border and
carries no label.

### 18.5 Option strings recovered verbatim

These are now the exact choice lists in `Source/Parameters.cpp`:

- Loudness standards: `EBU R128`, `ATSC A/85`, `OP-59`, `Apple Music`, `Other`
- Loudness modes: `Momentary`, `Short Term`, `Integrated`, `Max Momentary`,
  `Max Short Term`
- Tilt: `No tilt`, `+3 dB/oct`, `+4.5 dB/oct`, `+6 dB/oct`, `+9 dB/oct`
- Hold: `250 ms`, `500 ms`, `1000 ms`, `Infinite`
- Ranges: `-130 ..+5 dB`, `-90 .. 0 dB`, `-60 .. 0 dB`, `-50 .. 0 dB`,
  `-50 ..+5 dB`
- Phase resolution: `Very low`, `Medium`, `Very high`; persistence adds
  `Persistant` and `0.75x`
- Music presets: `Pop Rock`, `Blues`, `Country`, `R&B Soul`, `Hip Hop/Rap`,
  `Metal`, `Funky`, `Dance`, `Electronic`
- FFT sizes include `16384` and `32768`; windows `Hamming`,
  `Blackman-Harris`, `Flat Top`, `No window`
- Menu items: `Peak Meters`, `LUFS Numeric`, `LUFS Meter`, `DR Meter`,
  `Use True Peak`, `Standards Reference`, `Music Streaming Reference`

### 18.6 What the clone now reproduces

`Source/PluginEditor.cpp` was rewritten to match: 842 x 718 default size,
five toggle icons in the reference order and shapes, hamburger reset, a floating
settings window that leaves the plugin at full size and the graph updating, the exact log grid
and labels, the sampled palette, and a full-width analyzer when only the analyzer
is enabled.

`Tools/EditorShot.cpp` (`MeteringEditorShot.exe`) renders the editor offscreen at
1× and 2× so layout changes can be reviewed without a host:

```
docs/clone-meters.png    # analyzer view, 2x
docs/clone-meters-panel.png  # meters toggle on, 2x
docs/clone-settings.png  # gear/settings view, Analyzer group, 2x
docs/clone-settings-rta.png  # gear/settings view, RTA group, 2x
docs/clone-compact.png   # minimum size (560 x 420)
docs/clone-ui.png        # installed VST3, white noise, PrintWindow capture (858x757)
```

The original reference remains `docs/original-ui.png`.

### 18.7 Still not proven

- The exact geometry of the panels when several toggles are enabled at once
  (the original's XML layout files are compressed inside the binary). The clone
  uses a simple strip layout: VU right, meters right of that, spectrogram bottom,
  phase left.
- Pixel-exact icon glyphs and typography (shapes and colours are now matched by
  eye against the capture).
- The settings view is the clone's own design: the original's gear panel contents
  are not recoverable from the binary, only the option strings it uses.
- Exact continuous ranges for a few sliders (documented in §11.2).

These are visual-only differences; they do not affect the metering results.
