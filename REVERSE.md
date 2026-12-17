# Reverse-Engineering Report — IK Multimedia T-RackS 6 “Metering” (VST3)

> Target: `Metering v6.vst3` — IK Multimedia T-RackS 6 **Metering** module
> Version **6.1.0** · VST **3.7.8** · 64-bit Windows PE DLL
> SHA-256 `b6b9059e8a31b89f4dfad3cd1da4c51e046c1f6637ecb86fbdc720f2a00240ff`
> Size **13,385,728 bytes** · Image base `0x180000000`
> Analyzed statically with REA/Ghidra: **31,036 procedures**, **19,608 strings**, 8 segments.

This document inventories every file in the bundle, explains what each one is for, and then
documents how the metering DSP actually works — the fractional-octave **bands**, the **FFT**
analyzer/spectrogram, the **tilt** law, loudness (LUFS), true-peak, dynamic range, phase scope,
VU/PPM and peak meters — with the exact algorithms recovered from the decompiler.

Everything below was recovered from the shipped binary. Where a value is a reasoned inference
rather than a directly observed constant, it is marked **(inferred)**.

---

## 0. TL;DR — what this plugin is

“Metering” is a **measurement-only** VST3 effect (it does not alter audio). It contains several
independent meters that all tap the same input/output signal:

1. **Spectrum Analyzer** — real-time FFT spectrum with fractional-octave bar smoothing, tilt, peak-hold.
2. **Spectrogram** — scrolling FFT time/frequency waterfall.
3. **RTA** — a separate true fractional-octave **filter-bank** analyzer (1/3, 1/6, 1/12 octave).
4. **LUFS / Loudness** — EBU R128 / ITU-R BS.1770 K-weighted momentary, short-term, integrated, max values.
5. **True-Peak / Peak / Clip** meters with scalable ballistics.
6. **DR (Dynamic Range)** meter.
7. **Phase Scope** (goniometer / Lissajous) + correlation meter.
8. **VU and PPM** analog-style meters.

The UI is built with **JUCE** (component tree stored as embedded XML/ValueTree, not on disk).
All FFTs use **Intel IPP** (`ippsFFTFwd_RToPerm_32f`, `ippsFFTInitAlloc_R_32f`, `cFftFwd_BlkStep`, …).

---

## 1. Bundle inventory — every file

The installed VST3 bundle contains exactly **two files** (verified by recursive directory listing):

| # | Path (relative to bundle root) | Size (bytes) | Type | Purpose |
|---|--------------------------------|-------------:|------|---------|
| 1 | `Contents/Resources/moduleinfo.json` | 1,402 | JSON | VST3 module descriptor: plugin name, version, vendor, and the three class IDs (Audio Module, Component Controller, Plugin Compatibility). Read by the VST3 host to register the plugin without loading the DLL. |
| 2 | `Contents/x86_64-win/Metering v6.vst3` | 13,385,728 | PE32+ DLL (x86-64) | The actual plugin binary. Exports the VST3 `GetPluginFactory` entry point, contains all DSP, the embedded UI, the JUCE runtime and statically-linked Intel IPP FFT code. |

```
Metering v6.vst3/
└─ Contents/
   ├─ Resources/
   │  └─ moduleinfo.json          1,402 B
   └─ x86_64-win/
      └─ Metering v6.vst3        13,385,728 B
```

There are **no** loose images, fonts, XML layouts or IR files on disk — the entire UI, all graphics
and the settings schema are compiled into the DLL. (The strings `Metering/SpectrumAnalyzer.xml`,
`Metering/Spectrogram.xml`, `Metering/VUMeters.xml`, `Metering/PhaseScope.xml` are JUCE
`ValueTree`/component identifiers emitted at runtime, not files that ship in the bundle.)

---

## 2. `moduleinfo.json` (verbatim)

```json
{
  "Name": "Metering v6",
  "Version": "6.1.0",
  "Factory Info": {
    "Vendor": "IK Multimedia",
    "URL": "https://www.ikmultimedia.com",
    "E-Mail": "",
    "Flags": {
      "Unicode": true,
      "Classes Discardable": false,
      "Component Non Discardable": false,
    },
  },
  "Classes": [
    {
      "CID": "ABCDEF019182FAEB496B6D6D54723130",
      "Category": "Audio Module Class",
      "Name": "Metering",
      "Vendor": "IK Multimedia",
      "Version": "6.1.0",
      "SDKVersion": "VST 3.7.8",
      "Sub Categories": ["Fx"],
      "Class Flags": 0,
      "Cardinality": 2147483647,
      "Snapshots": [],
    },
    {
      "CID": "ABCDEF011234ABCD496B6D6D54723130",
      "Category": "Component Controller Class",
      "Name": "Metering",
      "Vendor": "IK Multimedia",
      "Version": "6.1.0",
      "SDKVersion": "VST 3.7.8",
      "Sub Categories": ["Fx"],
      "Class Flags": 0,
      "Cardinality": 2147483647,
      "Snapshots": [],
    },
    {
      "CID": "ABCDEF01C0DEF00D496B6D6D54723130",
      "Category": "Plugin Compatibility Class",
      "Name": "Metering",
      "Vendor": "IK Multimedia",
      "Version": "6.1.0",
      "SDKVersion": "VST 3.7.8",
      "Class Flags": 0,
      "Cardinality": 2147483647,
      "Snapshots": [],
    },
  ],
}
```

### What the three classes mean

* **Audio Module Class** (`ABCDEF019182FAEB…`) — the audio processor (`Steinberg::Vst::AudioEffect`).
  Receives the audio buffers and runs all metering.
* **Component Controller Class** (`ABCDEF011234ABCD…`) — the edit controller; owns parameters and
  builds the editor (UI). Split so the host can read/write parameters without the audio object.
* **Plugin Compatibility Class** (`ABCDEF01C0DEF00D…`) — VST3 compatibility wrapper used for
  migration/legacy state. `Cardinality 2147483647` (INT_MAX) simply means “unlimited instances”.

The CIDs are clearly hand-authored constants (readable ASCII `496B6D6D54723130` = `"IkmmTr10"`),
i.e. IK builds them from a template rather than random UUIDs.

---

## 3. Binary profile

| Property | Value |
|----------|-------|
| Format | PE32+ (PE64), DLL |
| Architecture | x86-64 |
| Size | 13,385,728 bytes |
| Image base | `0x180000000` |
| Sections | 8 |
| Functions (Ghidra) | 31,036 |
| Strings | 19,608 |
| UI framework | JUCE (component XML, `ComboBox`, `Slider`, `ImageComponent`, …) |
| FFT backend | Intel IPP (`ippsFFT*`, `cFftFwd*`, `ipps_cFFTfwd_*`) |
| Toolchain markers | MSVC security cookie (`__security_check_cookie`), `_Init_thread_header` (MSVC TLS/static init), `_aligned_malloc` (32-byte aligned DSP buffers) |

The DSP is a mix of hand-written C++ and inlined Intel IPP FFT routines. Filter coefficients are
computed with `tanf/atanf/sinf/cosf/sqrtf` at parameter-change time (not per sample).

---

## 4. High-level signal flow

```
audio in ─┬─► [peak / true-peak / clip] ──────────────► peak meters
          ├─► [K-weighting biquads] ─► [M/S/I integration] ► LUFS
          ├─► [DR: peak & RMS] ──────────────────────────► DR meter
          ├─► [correlation / Lissajous] ──────────────────► phase scope
          ├─► [VU ballistics] / [PPM ballistics] ─────────► VU / PPM
          ├─► [FFT + window + overlap] ─► [bars/tilt/hold] ► spectrum + spectrogram
          └─► [fractional-octave filter bank] ───────────► RTA bars
```

All meters run in parallel on the same input (or output, per `monitoringMode`). The plugin is
transparent: no processing is applied to the audio path.

---

## 5. Complete parameter catalog

Parameter IDs are stored as a contiguous table of C-strings (observed at `0x180a362c0`…). They are
grouped below exactly as they appear.

### 5.1 Global / editor
`isCompactMode`, `mainLayoutState`, `editorWidth`, `editorHeight`,
`compactEditorWidth`, `compactEditorHeight`,
`metersVisible`, `phaseScopeVisible`, `vuMetersVisible`, `analyzerVisible`, `spectrogramVisible`,
`metersEnabled`, `useTruePeak`, `peakMeterScale`, `drMeterIsMono`,
`lufsLabelMode`, `lufsMeterMode`, `lufsReset`, `loudnessTarget`,
`monitoringMode`, `clipL`, `clipR`, `targetEnabled`, `standardReference`.

### 5.2 Phase scope
`phaseScopeEnabled`, `phaseScopeDisplayMode`, `phaseScopeResolution`,
`phaseScopePersistance`, `phaseScopeNormalization`, `correlation`.

### 5.3 VU / PPM
`vuMetersEnabled`, `vuMeterMode`, `vuMeterVUCalibration`, `vuMeterPPMCalibration`,
`vuMeterL`, `vuMeterR`, `vuMeterM`, `vuMeterS`,
`ppmMeterL`, `ppmMeterR`, `ppmMeterM`, `ppmMeterS`.

### 5.4 Spectrum analyzer (FFT)
`analyzerEnabled`, `analyzerFreqLow`, `analyzerFreqHigh`, `analyzerMagLow`, `analyzerMagHigh`,
`analyzerDisplayMode`, `analyzerFFTSize`, `analyzerFFTOverlapRatio`, `analyzerFFTWindow`,
`analyzerChannelMode`, `analyzerTimeMode`, `analyzerStorePeak`, `analyzerHold`,
`analyzerAveraging`, `analyzerRelease`, `analyzerNumBars`, `analyzerTilt`.

### 5.5 Spectrogram
`spectrogramEnabled`, `spectrogramFreqLow`, `spectrogramFreqHigh`,
`spectrogramMagLow`, `spectrogramMagHigh`, `spectrogramFFTSize`,
`spectrogramFFTOverlapRatio`, `spectrogramFFTWindow`, `spectrogramChannelMode`,
`spectrogramHold`.

### 5.6 RTA (fractional-octave filter bank)
`rtaEnabled`, `rtaFiltersPerOct`, `rtaFreqLow`, `rtaFreqHigh`, `rtaMagLow`, `rtaMagHigh`,
`rtaChannelMode`, `rtaAttackTime`, `rtaReleaseTime`, `rtaPeakHoldTime`, `rtaHold`,
`rtaTilt`, `rtaOverlapCoeff`.

### 5.7 Loudness / LUFS
`lufsIdB`, `lufsSdB`, `lufsMdB`, `lufsMaxSdB`, `lufsMaxMdB` (output values, read-only),
`lufsMeterMode`, `lufsLabelMode`, `loudnessTarget`, `useTruePeak`,
`monitoringMode`, `standardReference`, `targetEnabled`.

### 5.8 Dynamic range
`drPeakLdB`, `drRMSLdB`, `drRMSMonodB`, `drMeterIsMono`,
plus internal `rawPeakM`, `rawPeakS`.

### 5.9 Theme/widget-only keys
`NumberBand`, `WidthBands`, `BandColour` — these are **UI/theme** properties of the band
display widget, not DSP controls. The real band engine is the RTA filter bank driven by
`rtaFiltersPerOct`.

---

## 6. Option lists (exact enumerations)

Recovered from the string tables at `0x180a6b7b0`, `0x180a6c190`, `0x180a6c300`, `0x180a6c4f0`.

| Control | Options (in order) |
|---------|--------------------|
| **FFT size** (`analyzerFFTSize`, `spectrogramFFTSize`) | `2048`, `4096`, `8192`, `16384`, `32768` |
| **FFT window** | `Hann`, `Hamming`, `Blackman-Harris`, `Flat Top`, `No window` |
| **FFT overlap** | `2x`, `4x`, `8x`, `16x` |
| **Channel mode** | `L+R`, `L`, `R` |
| **Magnitude range** | `-130 .. +5 dB`, `-90 .. 0 dB`, `-50 .. 0 dB` |
| **Peak hold** | `250 ms`, `500 ms`, `1000 ms`, `None`, `Infinite` |
| **Tilt** | `No tilt`, `+3 dB/oct`, `+4.5 dB/oct`, `+6 dB/oct`, `+9 dB/oct` |
| **RTA bands** (`rtaFiltersPerOct`) | `1/3`, `1/6`, `1/12` octave (i.e. 3, 6, 12 filters/octave) |
| **LUFS meter mode** | `Momentary`, `Short Term`, `Integrated`, `Max Momentary`, `Max Short Term` |
| **Standard reference** | `None`, `EBU R128`, `ATSC A/85`, `OP-59`, `Apple Music`, `Other` |
| **Peak scale** (`peakMeterScale`) | `0.5x`, `0.75x`, `1.0x`, `1.5x`, `2.0x` |
| **Phase scope resolution** | `Very low`, `Medium`, `High`, `Very high` |
| **Phase scope persistence** | `None` … `Persistant` |
| **Monitoring** (`monitoringMode`) | `Input`, `Output` |

Standard reference targets (LUFS): EBU R128 = **−23**, ATSC A/85 = **−24**, OP-59 = **−24**,
Apple Music = **−16**; `Other` = user `loudnessTarget`.

---

## 7. DSP — RTA fractional-octave band engine (deep dive)

This is the heart of the “bands”. It is a **true filter bank**, not an FFT-derived bar graph:
one band-pass filter per band, per channel, running on every sample. The setup routine is
`FUN_18083e0e0` (decompiled in full); the per-band filter objects are created by
`FUN_1808911c0` / `FUN_180891390` / `FUN_1808913e0`, and the biquad coefficients by `FUN_1808405c0`.

### 7.1 Configuration block

`FUN_18083e0e0(this, double cfg[7])` reads a 7-double config and stores it at `this+0x28…0x58`:

| Offset | Field | Meaning |
|-------:|-------|---------|
| `0x28` | `cfg[0]` | **sample rate** (used for Nyquist clamp and buffer sizing) |
| `0x30` | `cfg[1]` | **freqLow** (Hz), clamped to `[1, sr/2 − 200]` |
| `0x38` | `cfg[2]` | **freqHigh** (Hz), clamped to `[1, sr/2 − 100]` |
| `0x40` | `cfg[3]` | **band-grid anchor slot** (hard-coded `440.0` = `0x407B800000000000` in the ctor). It is stored but does **not** drive the grid: the recovered `frac` in §7.2 is `frac(log2(freqHigh)·N)`, so `freqHigh` (20 kHz) is the top band centre. The **tilt** uses its own 1 kHz reference (`log(1000.0)`) |
| `0x48` | `cfg[4]` low 32 bits | **filtersPerOctave N** (3, 6 or 12) |
| `0x4c` | `cfg[4]` high 32 bits | **overlap coefficient** (float; controls filter Q/overlap) |
| `0x50` | `cfg[5]` low 32 bits | **attack time** (float) |
| `0x54` | `cfg[5]` high 32 bits | **release time** (float) |
| `0x58` | `cfg[6]` | **tilt slope** in dB/oct (0, 3, 4.5, 6 or 9) |

The frequency pair is sanity-clamped against Nyquist before use.

### 7.2 Band layout math (recovered exactly)

Let `N = filtersPerOctave`, and define the fractional-octave index of a frequency:

```
ratio   = 2^(1/N)                 // band ratio  (pow(2, 1/N))
L(f)    = log2(f) * N             // index in 1/N-octave units
frac    = frac( L(fHigh) )        // fractional part, anchors the grid on freqHigh
lo      = ceil ( L(fLow)  - frac ) + frac
hi      = floor( L(fHigh) - frac ) + frac
count   = ceil(hi - lo) + 1        // +1 extra if an edge is not grid-aligned
```

Band `k` (k = 0 … count−1) is centred at:

```
f_k = 2^( (lo + k) / N )  [Hz]
```

The decompiler shows exactly this: `dVar20 = 1/N`, `dVar21 = pow(2, dVar20)`,
`dVar22 = 1/log(ratio)`, `dVar25 = ceil(log(fLow)*dVar22 − frac) + frac`,
`dVar29 = floor(log(fHigh)*dVar22 − frac) + frac`, `count = ceil(dVar29 − dVar25) + 1`.

So with N=3 you get 1/3-octave bands, N=6 → 1/6, N=12 → 1/12. Band centres are perfectly
log-spaced and aligned so that **`freqHigh` is a band centre** (20 kHz by default, giving the
60-band default view and a 992.13 Hz band nearest 1 kHz). The `cfg[3]` = 440 Hz slot in §7.1 is
a stored constant that is not used by this math. (The tilt gain is separately referenced to
1 kHz — see §7.3.)

**Implementation trap (fixed):** `fLow`/`fHigh` are `float` in `RtaBank::Config`. Writing
`std::log2(fHigh)` selects the `float` overload, so `log2(20000.0f)*6` rounds to
85.7262726 instead of 85.7262743; `floor(L − frac)` then yields 84, the 20 kHz band is
dropped and the display has 59 bars. The faithful implementation casts to `double` before
`log2` and keeps a 1e-9 tolerance on the floor/ceil:
`floor((double)log2(fHigh)*N − frac + 1e-9)`. Both `MeteringClone` and
`SpectrumCompare/ImportedRta` now use the corrected form and produce 60 bands
(21.92 Hz … 20 kHz) at 44.1/48 kHz.

### 7.3 Tilt — exact formula

The tilt is applied as a **per-band gain** computed in the same loop that lays out the bands:

```
octavesFrom1k = ( (lo + k) - N*log2(1000) ) / N
gain_dB       = octavesFrom1k * tiltSlope        // tiltSlope ∈ {0, 3, 4.5, 6, 9}
gain_lin      = 10^(gain_dB / 20)
if gain_dB <= -100:  gain_lin = 0                // floor to silence
```

In the decompiler:

```
dVar26 = log(1000.0);
dVar29 = (((double)iVar17 + dVar25) - dVar26*dVar22) * dVar20 * dVar21;
if (dVar29 <= -100.0) dVar29 = 0.0;
else dVar29 = pow(10.0, dVar29 * 0.05);
```

i.e. `gain = 10^( (octaves_from_1kHz × slope) / 20 )`. This is the classic **spectral tilt**
(+3/+4.5/+6/+9 dB per octave above 1 kHz, with the mirror below). “No tilt” = slope 0.

### 7.4 Per-band filter design (band-pass biquad cascade)

`FUN_1808405c0(order, &w1, &w2, &sr)` designs a band-pass filter between the two band edges
`w1`,`w2` using a **pre-warped bilinear transform**:

```
g1 = tan(π · w1 / sr)
g2 = tan(π · w2 / sr)
Q  = sqrt(g1·g2) / (g2 − g1)
θ  = 2·atan(sqrt(g1·g2))
s  = sin θ,  c = cos θ
```

It then emits a **cascade of second-order sections** (5 coefficients each: `b0,b1,b2,a1,a2`),
plus an optional first-order section when the order is odd (`order & 1`). The odd section is

```
d = 2Q + s
b0 =  s/d,  b1 = 0,  b2 = −s/d,  a1 = −4Qc/d,  a2 = (2Q − s)/d
```

and every even pair uses the Butterworth pole angle `φ = (2k+1)π/(2N)` with

```
u = cos(2φ)/(4Q²) − 1,  v = sin(2φ)/(4Q²)
p = sqrt((|v,u| + u)/2),  m = sqrt((|v,u| − u)/2),  t = −cos φ/(2Q)
```

which yields the two complex pole pairs of the band-pass. The exact C++ port is
`MeteringClone/Source/dsp/RtaBank.cpp:designBandPass()`; coefficients are written directly to
`Biquad` (no RBJ shortcuts), so the band edges land on the requested frequencies at every band,
including the top octave. This is what removes the high-frequency droop of a plain RBJ design.

The band edges themselves come from `FUN_18083e0e0` (`N = rtaFiltersPerOct`, `r = 2^(1/N)`):

```
q0 = overlap · sqrt(r)/(r − 1)      f = 1/(2·q0)
A  = sqrt(1 + f²)
w1 = fc·(A − f),  w2 = fc·(A + f)   // −3 dB edges, fc = band centre
```

Two independent filter chains are built (decompiler variables `plVar1` at `this+0x98` and
`plVar2` at `this+0xe0`) → **left and right channels**. Each band filter object is **0x340 bytes**
(832 B) and holds the biquad state + coefficients + level/ballistics state. The bank is rebuilt
whenever any config field changes (the big `if (…!= local_…)` guard).

**Grid anchor.** The band centres are not referenced to 440 Hz; `frac` in Appendix A.1 is
`fmod(log2(fHigh)·N, 1)`, so **`freqHigh` (20 kHz by default) is exactly the top band centre**.
With N=6 the band nearest 1 kHz is 992.13 Hz. For the default 20 Hz…20 kHz view that yields 60
bands, and the display maps 20 Hz to the plot's left border and 20 kHz to 9 px inside its right
border (the 20k label needs the margin).

**Measured order.** The three call sites in `FUN_18083e0e0` pass the literal `3`, but the
*visible* response of the original (1 kHz tone skirt and broadband white/pink levels) is wider
than an order-3 cascade by several dB at every neighbour and matches **order 2** closely. The
original therefore applies additional smoothing/decimation on the display path that was not
recovered; the clone models the visible response and ships `kSections = 2`. This choice is
pinned by `testRtaWholeSpectrum` (see §7.4.1), not by the REA literal.

### 7.4.1 Full-spectrum calibration (not a single tone)

A single tone only probes the skirt of one band; the whole spectrum was validated against the
original's own rendering with white noise, pink noise and a 1 kHz tone at 842×718:

| Excitation | Original | Clone (order 2) | Result |
|---|---|---|---|
| White noise, 48 bands, 80 Hz…20 kHz | +3.1 dB/oct, −45 dB → −20 dB | +3.2 dB/oct, same endpoints | mean **−0.22 dB**, max 2.22 dB |
| Pink noise, 48 bands | flat ≈ −35 dB | flat ≈ −34 dB | mean **−0.36 dB**, max 1.59 dB |
| 1 kHz tone | peak at x=479, −12.1 dB | peak at x=480, −12.1 dB | 1 px offset (see below) |

The tone peak lands one image column to the right of the original's; with 48 bands
a whole band slot is 13 px, so this is sub-band and does not move any band level.
The bar slot edges are floored to whole pixels (`floor(x0)`, `floor(x1)`), which
minimises the pixel MAE of the whole spectrum (white 4.29, pink 5.34 on 0…255
luminance) compared with rounding.

The offline test `testRtaWholeSpectrum` checks the laws rather than one tone: white noise must
rise **+3.01 dB/oct** with <1.5 dB residual from the fitted line, pink noise must be flat
(<0.6 dB/oct), and the top octave must stay on that line (no droop). Current run:
`white +3.19 dB/oct (max resid 1.2, top −0.4); pink +0.16 dB/oct (max resid 1.2, top −0.7)`.

**Display geometry** (matched pixel-for-pixel at 842×718): plot top y=79, bottom y=701 in editor
coordinates (0…−50 dB over 622 px); vertical ruler at 1-2-…-9 per decade (20…90, 200…900,
2 000…9 000), plus **12 kHz and 15 kHz** in the partial top decade and 20 kHz, 2.5 dB ticks on the
left axis, no label on the bottom border.

**Compositing order (measured on the original).** The vertical ruler is painted *behind* the
bars, while the horizontal 5 dB lines are painted *over* them: on a bar the line is black at
≈23.5 % plus an antialiased ≈11.7 % row below, so the lines stay continuous across the whole
spectrum instead of being hidden by the bars. The clone draws the background grid first, the
bars second, and then a black `alpha 0.40` 1 px overlay per bar for every 5 dB row.

**Bar layout.** Each 13 px band slot contains a 12 px cyan gradient column (top `#00e8ff` →
bottom `#0069be`) with a 1 px teal cap `#107783` on its top row; the slot's left pixel is a
1 px separator, not an outline. In the original that pixel is the antialiased bar edge over the
background (≈21,65,88), i.e. a dark teal that fades with the gradient; the clone reproduces it
explicitly with a vertical gradient `#156068` → `#153753`. There is no separate outline, and the
bars are clipped to whole pixels so fill and separator stay exactly 1 px.

**Summary of the RTA:** log-spaced band centres (fHigh-anchored) → per-band prewarped band-pass
biquad cascade → per-band tilt gain → per-band attack/release envelope + peak hold → bar graph.

### 7.4.2 Port in SpectrumCompare

SpectrumCompare now measures the fractional-octave bars with the **recovered RtaBank filter
bank** - the same engine MeteringClone uses - for detail modes 1/3, 1/6, 1/12 and 1 octave.
`Source/RtaBank.{h,cpp}` is the MeteringClone implementation (identical prewarped Butterworth
design, ballistics and fHigh-anchored grid) plus a `getBandPeaksDb()` accessor. The earlier
FFT-bar approximation (`FftAnalyzer`) remains only for the spectrogram and the Normal/Alta
modes; it is no longer used for the RTA bars.

`SpectrumEditor` owns `rtaLive`/`rtaReference` and configures them from
`prepareRtaIfNeeded()` with the MeteringClone defaults: 20 Hz…20 kHz, 1/6, attack 0 ms,
release 1000 ms, overlap 1.0, tilt 0 (the UI tilt is applied once in the editor), channel
L+R. The engine is fed from `popFFT()` in `timerCallback()` with the **unmixed L/R pair**:
the L+R mode averages the two envelopes exactly like MeteringClone, while L and R duplicate
the selected channel and Side uses `(L−R)/2`. Feeding the mono mix instead would cancel
uncorrelated stereo and read up to 3 dB low. The bar height is `getBandLevelsDb()`; the
Mode combo only affects the legacy FFT path.

The grid is independent of the display zoom; zoom only clips the view, and the full view
draws 20 Hz…20 kHz. Bars use the recovered geometry (1 px left separator, cyan gradient
`#00e8ff`→`#0069be`, 1 px teal cap `#107783`), the vertical ruler is painted before the
bars and the horizontal 5 dB rows over them.

Validation at 48 kHz (`tests/rta_response.cpp`): 60 bands in 1/6 from 21.92 Hz to exactly
20 kHz; white noise **+3.57 dB/oct** over 100 Hz…16 kHz, max residual **0.85 dB**,
top-octave residual **−0.69 dB**, top bar **−24.11 dB** for 0.1 FS noise; a −20 dBFS 1 kHz
tone reads **−20.02 dB**; 1/12 octave yields 120 bars. The default 0 ms attack / 1000 ms
release detector adds the small HF bias on top of the bank's inherent +3 dB/oct law.
A stereo −20 dBFS RMS capture puts the top bar at **−19.34 dB**, matching MeteringClone's
reference. The editor's live bank and a standalone `RtaBank` fed the same stereo noise agree
within **0.04 dB**, which validates the raw L/R feed. The deterministic renders
`SpectrumCompare/docs/spectrum-rta-white.png` and `spectrum-rta-white-20dbfs.png` match the
MeteringClone white-noise shape and level.

A transient 3–4 dB discrepancy in an earlier capture was traced to the PNG destination being
held open/cached (viewer or OneDrive): the in-memory render already placed the top bar at the
exact `yForDb(−19.34 dB)` row, while the stale file kept an older frame. The test now writes to
a sibling temp file and replaces the target, so captures reproduce the bank. After correcting
this, the normalized dB envelopes of `spectrum-rta-white-20dbfs.png` and `docs/clone-ui.png`
differ by roughly 0.5–1.4 dB, explained by capture level/settling rather than the engine; the
filter bank and the bar geometry (`slotL`/`slotR`, 1 px gap, teal cap, separator, gradient) are
the same as MeteringClone's `paintRta()`.

`Source/ImportedRta/*` and `Source/ImportedFft/*` remain in the tree as recovered reference
copies; the active build uses `Source/RtaBank.*` for the bars and `Source/FftAnalyzer.*` for
the legacy/spectrogram paths.

### 7.5 Per-band ballistics (attack / release / peak-hold)

`FUN_1808911c0(band, timeMs)` pre-computes one-pole smoothing coefficients per band:

```
coef = base ^ ( 1000 / (f_band · timeMs) )
```

with `base` loaded from constant `0xc1a00000` (a negative-float bit pattern decoded through
`FUN_1808ec250`; **(inferred)** `base = e^(−1)` or `0.001`, i.e. a time-constant integrator).
Separate attack and release coefficients are stored, giving the asymmetric “fast attack / slow
release” RTA response. `rtaPeakHoldTime` adds a peak-hold stage. `FUN_18083f220` is the
enable/disable path and allocates `0x8000`-sample history buffers when enabled.

The original's default is **attack 0 ms** (a peak follower): with `timeMs = 0` the coefficient is
1 and the displayed level jumps to the current band power on every frame. The clone treats
`attackMs <= 0` as instant attack; with the default 1000 ms release this reproduces the original's
noise levels (a 10 ms attack read ~3.5 dB low on broadband noise).

---

## 8. DSP — FFT spectrum analyzer

### 8.1 FFT and windowing

* Transform: real FFT via **Intel IPP** — imports `ippsFFTFwd_RToPerm_32f`,
  `ippsFFTInitAlloc_R_32f`, `ippsFFTInit_R_32f`, plus complex helpers
  `ippsFFTFwd_CToC_32fc`, `cFftFwd_BlkStep`, `ipps_cFFTfwd_*`.
* Sizes: **2048, 4096, 8192, 16384, 32768** samples.
* Windows: **Hann, Hamming, Blackman-Harris, Flat Top, None** (a “rectangular”/no-window option).
  Window coefficients are generated at runtime (the strings are only the combo-box labels; the
  DSP multiplies the block by the window before the FFT).
* The result is a magnitude spectrum (`|X[k]|`), typically converted to dB.

### 8.2 Overlap and averaging

* Overlap factors **2×, 4×, 8×, 16×** → hop size = `FFTSize / overlap`. A 16× overlap at 8192
  points is a 512-sample hop, giving a smooth, fast-updating display.
* `analyzerAveraging` and `analyzerRelease` control temporal smoothing of the magnitude trace
  (exponential averaging with a release time, same idea as the RTA ballistics).
* `analyzerChannelMode` selects `L+R` (sum/average), `L`, or `R`.

### 8.3 Display transform and tilt

The dB magnitude is mapped to the vertical axis using `analyzerMagLow/High` (one of the three
ranges). Horizontal axis is logarithmic frequency between `analyzerFreqLow/High`.

`analyzerTilt` applies the **same dB/oct law** as the RTA but directly to the FFT bins:

```
dB_display[k] = dB[k] + tiltSlope * log2( f[k] / 1000 )
```

`analyzerNumBars` (1/3, 1/6, 1/12 octave) groups FFT bins into fractional-octave bars for the
bar-graph display mode; `analyzerDisplayMode` switches line vs. bars.

### 8.4 Peak hold / store peak

`analyzerStorePeak` + `analyzerHold` (250/500/1000 ms, None, Infinite) keep a decaying peak
envelope per bin/bar. `Infinite` = never decay until reset.

---

## 9. DSP — Spectrogram

The spectrogram is the **same FFT engine** as the analyzer, with its own independent settings:
`spectrogramFFTSize`, `spectrogramFFTOverlapRatio`, `spectrogramFFTWindow`,
`spectrogramChannelMode`, and the same `FreqLow/High`, `MagLow/High` mapping. Each new FFT frame
becomes one column of a scrolling bitmap (time on X, frequency on Y, magnitude = colour).
`spectrogramHold` freezes the scroll. It runs in parallel with the analyzer (separate FFT
instance) so both can use different sizes/windows.

---

## 10. DSP — Loudness / LUFS (EBU R128 / ITU-R BS.1770)

### 10.1 K-weighting

The signal passes through the standard **K-weighting** pre-filter (two biquads: a high-shelf
“head” filter + a high-pass “RLB” filter, per BS.1770) before mean-square integration.
`useTruePeak` optionally applies 4× oversampling for the peak component.

### 10.2 Measurement windows

| Mode | Window | Notes |
|------|--------|-------|
| **Momentary** | 400 ms | sliding mean-square, K-weighted |
| **Short Term** | 3 s | sliding mean-square |
| **Integrated** | whole program | gated (absolute −70 LUFS + relative −10 LU gate), BS.1770-4 |
| **Max Momentary** | — | peak-hold of momentary |
| **Max Short Term** | — | peak-hold of short-term |

Values are reported as `lufsMdB` (momentary), `lufsSdB` (short-term), `lufsIdB` (integrated),
`lufsMaxMdB`, `lufsMaxSdB`. `lufsReset` clears integration.

### 10.3 Targets / standards

`standardReference` picks the target: None, EBU R128 (−23), ATSC A/85 (−24), OP-59 (−24),
Apple Music (−16), Other (`loudnessTarget`). `targetEnabled` shows the target line; `lufsLabelMode`
chooses LUFS vs. LU labelling; `lufsMeterMode` selects which of the five values the bar shows.

---

## 11. DSP — Dynamic Range (DR) meter

The DR meter computes, per channel (or mono via `drMeterIsMono`):

```
DR = peak_dB − RMS_dB
```

Outputs: `drPeakLdB`, `drRMSLdB`, `drRMSMonodB`, with internal `rawPeakM` / `rawPeakS` for the
max-hold peaks. Peak is the sample (or true) peak; RMS is over a short window. This matches the
common “DR” loudness-war metric.

---

## 12. DSP — Phase Scope / correlation

* **Goniometer / Lissajous**: plots L (Y) against R (X) (or M/S rotated) as a 2-D cloud.
  `phaseScopeDisplayMode` selects the projection; `phaseScopeResolution` (Very low…Very high)
  sets the point density/decimation; `phaseScopePersistance` controls trail decay;
  `phaseScopeNormalization` auto-scales the display to the signal level.
* **Correlation meter** (`correlation`): normalized cross-correlation of L and R in
  `[−1, +1]`; `+1` = mono-coherent, `0` = uncorrelated, `−1` = out of phase.

---

## 13. DSP — VU and PPM meters

* **VU**: classic 300 ms integration ballistics, 0 VU calibration via `vuMeterVUCalibration`
  (typically −18 or −20 dBFS). Outputs `vuMeterL/R/M/S`.
* **PPM**: fast-attack/slow-decay quasi-peak with `vuMeterPPMCalibration` (e.g. −18 dBFS = PPM 4).
  Outputs `ppmMeterL/R/M/S`.
* `vuMeterMode` switches VU/PPM display; `monitoringMode` chooses Input vs. Output tap.

---

## 14. DSP — Peak / clip meters

* Sample peak and **true peak** (`useTruePeak`) with oversampling (typically 4×).
* `peakMeterScale` (0.5×…2.0×) zooms the peak scale.
* `clipL` / `clipR` latch a clip indicator when a sample hits 0 dBFS; reset on click.
* `rawPeakM` / `rawPeakS` hold the max peaks for the numeric readout.

---

## 15. UI layer (embedded JUCE)

The editor is a JUCE component tree. Recovered panel/component identifiers include:

* Panels: `Spectrum Analyzer`, `Spectrogram`, `Phase Scope`, `VU Meters`, `Meters`.
* Controls: `ComboBox` (FFT size / overlap / window / channel / range / hold / tilt / bands),
  `Slider` (freq/mag ranges, calibrations), `ImageComponent` (meter backgrounds / needles),
  `HyperlinkButton`, `ImageButton` (IK logo / links).
* Layout state persisted in `mainLayoutState`, `editorWidth/Height`,
  `compactEditorWidth/Height`, `isCompactMode`, and per-panel `*Visible` flags.
* Settings path string: `IK Multimedia/T-RackS 6/Metering` → `Application Support` (macOS) /
  `%APPDATA%` (Windows), i.e. user settings live outside the bundle.

No external image/XML assets ship; everything is compiled in.

---

## 16. Rebuild blueprint for FL Studio (VST3)

To reproduce this plugin faithfully:

1. **Framework**: JUCE (matches the original) or the VST3 SDK directly. Implement an
   `AudioEffect` + `EditController`, one `Audio Module Class` / `Component Controller Class` /
   `Plugin Compatibility Class` as in `moduleinfo.json`.
2. **RTA band engine** (the “bands”):
   * `N ∈ {3,6,12}`; `ratio = 2^(1/N)`; band centres `2^((lo+k)/N)` with **freqHigh as the top centre**.
   * Per band: prewarped bilinear **band-pass biquad cascade** between adjacent band edges;
     order/Q from `rtaOverlapCoeff`.
   * Per-band gain `10^((octavesFrom1kHz·slope)/20)`, slope ∈ {0,3,4.5,6,9}.
   * Per-band attack/release one-pole (`coef = base^(1000/(f·timeMs))`) + peak hold.
3. **FFT analyzer/spectrogram**: Intel IPP (or FFTW/KissFFT) real FFT, sizes 2048–32768,
   windows Hann/Hamming/Blackman-Harris/Flat Top/None, overlap 2×–16×, exponential averaging +
   release, dB mapping with the three ranges, log-frequency axis, tilt `slope·log2(f/1k)`.
4. **LUFS**: BS.1770 K-weighting biquads, 400 ms momentary, 3 s short-term, gated integrated,
   max-hold, standards targets, optional true peak.
5. **DR**: `peak_dB − RMS_dB` per channel/mono.
6. **Phase scope**: L/R Lissajous + normalized correlation, resolution/persistence/normalize.
7. **VU/PPM**: 300 ms VU + quasi-peak PPM with dBFS calibrations.
8. **Peak/clip**: sample & oversampled true peak, 0.5×–2× scale, clip latch.
9. **UI**: JUCE `ComboBox`/`Slider`/`ImageComponent` panels matching the option lists in §6,
   compact mode and resizable editor.

---

## 17. File count by type

The shipped VST3 bundle contains **2 files** total:

| Type | Count | Files |
|------|------:|-------|
| `.json` | **1** | `Contents/Resources/moduleinfo.json` |
| `.vst3` (PE32+ DLL, x86-64) | **1** | `Contents/x86_64-win/Metering v6.vst3` |
| **Total** | **2** | |

> This report (`REVERSE.md`) is documentation added to the workspace and is **not** part of the
> original plugin bundle.

### 17.1 Clone source tree (this workspace)

The reimplementation is a normal CMake/JUCE project - one source file per DSP block, plus
the build/tooling scripts. Counting every tracked file outside `build/` (49 in total):

| Type | Count | Where / purpose |
|------|------:|-----------------|
| `.cpp` | **15** | 8 DSP blocks (`Source/dsp/*.cpp`), 4 plugin/editor files (`Parameters`, `PluginProcessor`, `PluginEditor`, `SettingsPanel`), the offline tests, and the 2 host/UI tools |
| `.h` | **13** | One header per DSP block (9, including `Biquad.h`), the 4 plugin/editor headers |
| `.png` | **7** | `docs/`: original and clone UI, meters, settings (Analyzer + RTA), meters-panel, compact |
| `.md` | **4** | `REVERSE.md` (this report), `CLONE_SPEC.md`, `MeteringClone/BUILD.md`, `MeteringClone/AB_TESTING.md` |
| `.svg` | **3** | `extracted/ui/`: the original's `document-icon`, `page-icon` and `juce-badge` artwork |
| `.ps1` | **2** | `MeteringClone/Tools/capture-window.ps1` (window snapshot), `probe-ui.ps1` (control probing) |
| `.json` | **1** | `Metering v6.vst3/Contents/Resources/moduleinfo.json` (original bundle manifest) |
| `.txt` | **1** | `MeteringClone/CMakeLists.txt` (build definition) |
| `.cmd` | **1** | `MeteringClone/run-tests.cmd` |
| `.vst3` | **1** | `Metering v6.vst3/Contents/x86_64-win/Metering v6.vst3` - the analyzed original (13,385,728 B) |
| `.gitignore` | **1** | Ignores `build/` |
| **Total** | **49** | |

`Source/` alone is 25 files (12 `.cpp` + 13 `.h`): `PluginProcessor` runs the chains,
`RtaBank`/`FftAnalyzer` produce the spectrum (bands, FFT, tilt, ballistics),
`Loudness`/`DynamicRange`/`VuPpm`/`PeakMeter`/`PhaseScope`/`Spectrogram` are the other
meters, and `PluginEditor`/`SettingsPanel` draw them.

---

## Appendix A — key decompiled excerpts

### A.1 Band count / layout + tilt gain (`FUN_18083e0e0`)

```c
dVar20 = 1.0 / (double)*(int *)(this + 0x48);   // 1/N
dVar21 = pow(2.0, dVar20);                       // band ratio 2^(1/N)
dVar22 = 1.0 / log(dVar21);                      // N/log(2)
dVar26 = log(1000.0);                            // tilt reference = 1 kHz
dVar21 = this[0x58];                             // tilt slope dB/oct
dVar25 = ceil(log(fLow)  * dVar22 - frac) + frac;
dVar29 = floor(log(fHigh)* dVar22 - frac) + frac;
count  = ceil(dVar29 - dVar25) + 1;
for (k = 0; k < count; k++) {
    double dB = (((double)k + dVar25) - dVar26*dVar22) * dVar20 * dVar21;
    if (dB <= -100.0) dB = 0.0;
    else              dB = pow(10.0, dB * 0.05);  // linear gain
    tiltGain[k] = (float)dB;
}
```

### A.2 Band-pass biquad design (`FUN_1808405c0`)

```c
fVar8  = tanf((w1/sr) * PI);          // prewarp low edge
fVar9  = tanf((w2/sr) * PI);          // prewarp high edge
Q      = sqrtf(fVar9*fVar8) / (fVar9 - fVar8);
// … emits 2nd-order sections b0,b1,b2,a1,a2 (cascade), + 1st-order if order is odd
```

### A.3 Enable path (`FUN_18083f220`)

```c
LOCK(); old = *(byte*)(this+0x60); *(byte*)(this+0x60) = enable; UNLOCK();
if (enable == 0) {
    FUN_1804f63c0(this+0x68, 0x8000, …);   // reset 0x8000-sample history
    FUN_1804f63c0(this+0x80, 0x8000, …);
}
return old;
```

---

## Appendix B — evidence / addresses

| Item | Location |
|------|----------|
| Parameter-ID string block | `0x180a362c0` (contiguous C-strings) |
| Option lists (FFT/window/overlap) | `0x180a6b7b0` |
| LUFS / standards / phase-scope options | `0x180a6c190`, `0x180a6c300` |
| Tilt / range / hold options | `0x180a6c4f0` |
| RTA config + band engine | `FUN_18083e0e0` |
| RTA enable/buffers | `FUN_18083f220` |
| Band object init | `FUN_1808911c0`, `FUN_180891390`, `FUN_1808913e0` |
| Biquad coefficient design | `FUN_1808405c0` |
| IPP FFT imports | `.xdata$e9_ippsFFTFwd_RToPerm_32f`, `…InitAlloc_R_32f`, `cFftFwd_BlkStep` |
| `analyzerTilt` global | `0x180c4b2c8` |
| `rtaFiltersPerOct` global | `0x180c4add0` |
| `NumberBand` (UI) global | `0x180c54cd0` |

*Method: REA (Ghidra 12.2) static analysis — full import, 31,036 procedures, 19,608 strings.
All pseudocode above is decompiler output, lightly reformatted for readability.*

---

## Appendix C - Reference-track workflow observed in BluPrint and Metric AB (2026-12-05)

Targets analysed with REA:
- `BluPrint.vst3/Contents/x86_64-win/app.bin` (Big Z / United Plugins).
- `ADPTR MetricAB.vst3` (ADPTR Audio).

Observed behaviour (strings, UI model and transport ordering; no code copied):
- BluPrint keeps 8 reference slots and a dedicated reference pane. It exposes
  up to 4 loop points, cue labels/notes/regions, `syncOffsetSec`, host sync and
  a loudness-match stage. The reference is treated as a movable segment with
  its own playhead, not as a static full-file overlay.
- Metric AB exposes cue slots 1-5, each with a loop flag and a frame/marker.
  It can reset or delete the loop marker, stores the sync offset in samples and
  offers "Track Sync" against the host transport.
- Both tools separate three concepts: the loaded reference, the active segment
  (range) and the playhead inside that segment. Looping is confined to the
  segment; sync maps host time to reference time with a user offset.

Reimplementation in Spectrum Compare 0.4.2:
- `Source/ReferencePanel.h/.cpp`: waveform with min/max overview, click to
  seek, drag to set the range and enable loop, double-click to add a cue,
  right-click on a cue to remove it, play/pause, loop, sync, overlap and A/B.
- Range chooser shown after loading: full file by default or a user segment.
- Processor: transport confined to `[regionStart, regionEnd]`; loop wraps
  inside it, otherwise the transport stops at the end. Sync uses
  `reference = host - offset`; if the host is parked the reference holds its
  position. Overlap adds the reference to the plugin output at an adjustable
  gain. A/B replaces the output with the reference.
- State: region and cues are stored in the plugin state; loop/sync/offset/
  overlap are stored in `uiSettings`.
- Tests: `tests/reference_edit.cpp` (range, loop, cues, sync, overlap, state,
  UI snapshots) and `tests/reference_live.cpp` (live stereo reference,
  per-block advance, analysis feed and A/B).

Legal: only behaviour was reimplemented. No IK / ADPTR / Big Z names, logos,
presets or extracted binary assets are shipped with Spectrum Compare.

---


---

## Appendix D - Metric AB cue/loop/sync detail and 0.4.3 implementation (2026-12-06)

Additional REA pass on `ADPTR MetricAB.vst3` (strings and UI model only):

- Cue slots 1-5 are persisted per slot:
  `Cue 1..5 Frame`, `Cue 1..5 Loop`, `Cue 1..5 Active`,
  `Cue 1..5 Loop Frame`, `Cue 1..5 Loop Set`.
- Selection and editing: `Selected Cue`, `Delete Cue`, `MetricAB_CueDrag`,
  `NumCuePoints`, `CueLabel`, `CueNote`, `CueRegion`.
- Playback methods: `Latch`, `Cue`, `Sync`, `Manual`. Tooltips include
  `Reset Loop Region`, `Delete Loop Marker` and `Track Sync`. The sync offset
  is displayed as HH:MM:SS:ms and stored in samples.
- Model: the reference has (a) loaded file, (b) active segment, (c) playhead,
  and (d) per-cue loop end. A cue is both a jump target and an optional loop
  start; the loop flag decides whether selecting it arms the loop.
- Latch follows host play/stop but keeps its own playhead. Sync maps
  `reference = host - offset`. Manual and Cue use the local play/pause state.

Spectrum Compare 0.4.3 reimplementation (behaviour only, no assets or names):
- `Source/PluginProcessor.h/.cpp`: `Cue` gains `loopEndSec` and `loop`;
  `RefPlaybackMode { Manual, Latch, Cue, Sync }`; max 5 cues with add, select,
  move, delete, prev/next, reset loop region, delete loop marker and transport.
- `Source/ReferencePanel.h/.cpp`: waveform with cue slots, per-cue loop,
  draggable loop marker, right-click menus, Play/Pause/Stop, prev/next,
  `+ Cue`, Loop, mode combo, A/B, Overlap, offset/blend and cue info.
- `Source/PluginEditor.cpp`: reference bars come from `rtaReference`, fed by
  the same `RtaBank::Config` as `rtaLive`, drawn with identical band geometry
  as translucent bars plus a top contour. A/B resets `rtaReference`.
- Persistence: cues, per-cue loop end, selected cue and mode in processor
  state; loop/sync/overlap/mode preferences in `uiSettings`.
- Tests: `tests/reference_edit.cpp` covers cue loop, selection, navigation,
  5-slot limit, persistence and real audio; `tests/reference_live.cpp` covers
  live stereo reference, per-block advance and A/B.

---

## Appendix E - BluPrint reference slots, loops and 0.5.0 implementation (2026-12-07)

REA pass on `BluPrint.vst3/Contents/x86_64-win/app.bin`
(SHA-256 `439114c7838e4b31505dd1ef0d250cc6fb873d9c624d7b97e520b2dbac188691`):

- Strings: "All 8 reference slots are full", "Next loaded reference track",
  "Click to open/close reference area", "Click the arrow bar to bring up the
  reference pane", "Click the loaded slot or an empty slot on the bottom bar to
  close the reference pane", "Right-click a reference slot for more options,
  like syncing a rough mix...", "Loops are off while synced to your mix",
  "Loop point I-IV", "Reference synced to your mix", "Your loop is shorter than
  the 10 second listen window" and "Sync canceled".
- State keys: `activeReference`, `referenceName`, `referenceLoaded`,
  `referenceGainDb`, `REFERENCES`, `activeLoop`, `armedLoop`, `loops`,
  `slotArmedLoops`, `loopRegion`, `isLoop`, `looparm:%f`, also stored as JSON.
- UI keys: `refPaneOpen`, `compact`, `compactW`, `compactH`, `compactScale`,
  plus `clearSlot`, `renameSlot`, `syncSlot` and `swapSlots` actions.
- Decompiled procedures used only to confirm ordering: `FUN_1805374c0`
  (slot click/add/full), `FUN_1805383a0` (tooltips and hit-test for 8 slots and
  loop points I-IV), `FUN_1805498d0` (sync status, 10 s listen window),
  `FUN_18048d450` (ReferenceManager / Media Foundation decoding),
  `FUN_18048db70` (browseForReference, "Load reference track").
- Model: a fixed strip of 8 slots; one active reference; a bottom bar whose
  arrow opens the pane; clicking the active loaded slot or an empty slot closes
  it; 4 recallable loop points; sync maps host time to reference time and
  disables loops; a loudness match uses a 5 s listen window.
- Procedure symbol lookup by C++ class/method returned 0 matches: the binary is
  stripped and only RTTI strings remain, so behaviour came from strings,
  state keys and the few named procedures above.

Spectrum Compare 0.5.0 reimplementation (behaviour only, no assets or names):
- `Source/PluginProcessor.h/.cpp`: `maxReferenceSlots = 8`,
  `referenceLoopPoints = 4`; `Reference` gains `gainDb`, `loopPoints[4]` and
  `activeLoopPoint`. New API: `loadReferenceIntoSlot`, `selectNextReference`,
  `removeReference` (leaves the slot empty instead of shifting others),
  `clearReferences`, `store/apply/clearReferenceLoopPoint`,
  `referenceGainDb/setReferenceGainDb`, `matchReferenceLevel`, `mixLevelDb`
  and `referenceLevelDb`. A 5 s one-pole mix RMS feeds the level match and the
  per-reference trim is applied to audition, overlap and the reference RTA
  feed, so bars and audio stay consistent.
- `Source/PluginEditor.h/.cpp`: new `ReferenceSlotBar` strip with 8 slots and
  an arrow handle; loaded slot names, active highlight and a loop indicator.
  Left click on the active slot toggles the pane, another loaded slot switches
  comparison, an empty slot opens the file chooser for that index, and
  right-click offers load/replace, remove and open pane. The selector is
  rebuilt after load/remove and empty slots stay addressable.
- `Source/ReferencePanel.h/.cpp`: loop points I-IV with
  store/recall/right-click clear, "Guardar loop" for the next free point,
  per-reference gain slider, "Match 5 s" against the mix and a Mix/Ref dB
  readout. Loop points are disabled while Sync is active, matching BluPrint.
  The title shows the active slot number.
- Persistence: each slot stores path, region, cues, selected cue, playback
  mode, gain, loop points and active loop point; `activeReferenceSlot` keeps
  the correct slot active even when the same file is loaded twice. Empty slots
  are preserved.
- Tests: `tests/reference_edit.cpp` now covers explicit slot loading with
  holes, slot switching, loop point store/apply/clear, per-slot gain,
  persistence of loop points and gain, and removal without shifting. Suite
  green: RtaResponse, RtaRender, PeakHold, AnalyzerMeasure, ToneCalibration,
  TiltConvention, ReferenceEdit and ReferenceLive.
- Snapshots: `spectrum_ref_panel_v4.png`, `spectrum_ref_range_v4.png` and
  `spectrum_ref_editor_v4.png` (editor shows SC 0.5.0 and the slot strip).

Legal: only behaviour was reimplemented. No IK / ADPTR / Big Z / United
Plugins names, logos, presets or extracted binary assets are shipped.

### 0.6.0 - Professional reference pane with zoom (2026-12-08)

The reference area was rebuilt as a modern workspace without touching the
FFT/RtaBank engine or the analyser visuals:

- Zoomable waveform: wheel zooms around the pointer, Shift+wheel scrolls,
  `-`, `+`, `Fit` and `Follow` buttons, plus an overview strip that shows the
  visible window and the playhead and supports click/drag navigation.
- Time ruler with nice-number ticks, plot grid, a cue chip lane and a saved-loop
  lane (I-IV). Cue chips show names, selection and can be dragged; double click
  adds a cue; the context menu can jump, rename, create a loop from the cue or
  delete it. Dragging the plot defines the loop and edge handles trim it.
- Recalling a loop or changing cue zooms to the region. Loops stay disabled in
  Sync, both in the waveform hit-testing and in the cue menu.
- The view is stored per slot in `uiSettings` (`refViewStart`/`refViewEnd`) and
  restored when returning to that slot.
- Transport, mode, A/B, Overlap, loop points I-IV, store/reset/clear, gain,
  5 s match, sync offset and reference blend are preserved.
- The pane is 1080x560 (min 860x430) with its own close button wired to the
  editor.
- Tests: `tests/reference_edit.cpp` now exercises `zoomAt`, `setViewRange`,
  `fitAll`, `zoomToRegion` and cue renaming. Full suite green: RtaResponse,
  RtaRender, PeakHold, AnalyzerMeasure, ToneCalibration, TiltConvention,
  ReferenceEdit and ReferenceLive.
- Snapshots: `spectrum_ref_panel_v5.png`, `spectrum_ref_range_v5.png` and
  `spectrum_ref_editor_v5.png`.

Installed binary: 8,081,920 B, SHA-256
`F14129D323269D491CC78DA46A2F8F4B6B648782AD095F72F397B15BF86C6DC7`.
Distribution ZIP: 3,339,618 B, SHA-256
`15058C80A4B2E38591C0B6B0547FA30076DEA252B7E840074491FFD9F66C2934`.

### 0.7.0 - Metric AB reference system (2026-12-08)

REA pass on `Plugin Alliance\ADPTR MetricAB.vst3` (PE x86_64, SHA-256
`7d691afb8de5990b72c356530dca9783f78950342056272d1bd98d14e1fb4957`,
Ghidra 12.2). Evidence came from UI strings, state keys, parameter specs and
RTTI class names; the binary is stripped, so no original code was reused.

Observed model:
- Five fixed cue frames: `Cue 1..5 Frame`, `Cue 1..5 Loop`,
  `Cue 1..5 Loop Set`, `Cue 1..5 Active` and `Selected Cue`. Cues never
  renumber; an empty slot keeps its index.
- Two exclusive streams: A (DAW mix) and B (reference), plus an optional A+B
  stream with sample alignment. Faders A and B are +-18 dB; Track Gain is
  +-18 dB.
- Playback methods Manual, Latch, Cue and Sync. Sync exposes a Set button that
  grabs the DAW playhead, an HH:MM:SS:ms offset and a fine sample trim; loops
  are disabled while synced.
- Loudness Match modes: reference to A, A to B, both to the lowest, to LUFS,
  and Match All. Mono Operation and PDC are separate switches.
- State keys: `Selected Track`, `Track Gain`, `Track Sync`,
  `Track Timeline Offset`, `Track Transport`, `Cue Sync Box Frame`,
  `Cue N Frame/Loop/Loop Set/Active`, `Selected Cue`.
- UI strings: "Organise Tracks", "Apply To All Tracks", "Displays the name of
  the current reference B track", "Reset Loop Region", "Delete Loop Marker",
  waveform zoom with the wheel, cue drag, horizontal scroll, cue overview and
  loop handles (double/half length, move forward/back, right-click menus).
- Classes used to confirm the flow: `TrackDataController`,
  `PlaylistController`, `SyncController`, `LoudnessMatchController`,
  `FilterController`, `StreamFader`, `CueEditor`, `CueOverview`,
  `PdcController`, `ParameterSpec`.

Spectrum Compare 0.7.0 reimplementation (behaviour only):
- `PluginProcessor`: `Cue` gains `active`; `Reference::cues` is
  `std::array<Cue, 5>` and remembers `selectedCue` per track. New APIs:
  `setReferenceCue`, `referenceCueActive`, `referenceCueLoopSet`,
  `resetReferenceLoop`, `deleteReferenceLoopMarker`, `double/halve/move
  ReferenceLoop`, stream faders (`mixGainDb`, `referenceStreamGainDb`), mono,
  sample offset, `LoudnessMatchMode` with `matchReferenceLevel(mode)` and
  `matchAllReferences(mode)`, and `setReferenceSyncFromHost`.
- Output: exclusive A/B, optional A+B blend (`refOverlapGain` defaults to 0 so
  only one source is heard), stream faders, mono and sample trim. The RTA and
  reference RTA feed keep the same engine and configuration.
- `ReferencePanel`: exclusive A/B buttons, A+B with Mix, Mono, Match menu,
  track selector with previous/next, Track Gain, five cue buttons with per-cue
  loop frames, Reset/Delete/x2//2/<<//>> loop tools, waveform cues and loop
  handles, zoom/overview/follow, Sync Set + offset + fine samples.
- Persistence: cue slots, per-cue loop frames, selected cue per track, gain,
  mode, faders, mono and sync settings survive in the plugin state.
- Tests: `reference_edit` covers fixed cue slots, per-cue loop, selection,
  navigation, A+B, A/B, sync and persistence; `reference_live` is green. The
  rest of the suite shows no regressions (TestConfigDump keeps its pre-existing
  FFT Size mismatch against MeteringClone).

Installed binary: 8,118,272 B, SHA-256
`3139739850DB92F78876BDD7F47FEB0A1DF0E9A3AAA62CF3551E8BB8F390982B`.
Distribution ZIP: 3,353,456 B, SHA-256
`6C1DED86980574B299D3AD2BFBE860D0E65F695346F5565C4BE4AC31F8405322`.

### 0.7.1 - Reference menu and transport follow (2026-12-09)

Interaction fix on top of the 0.7.0 Metric AB-style reference system:

- `ReferencePanel` gains a "Referencias" menu with explicit, separated
  actions:
  - Cues: mark/move any of the five fixed cues at the playhead, first free
    slot, previous/next, delete selected, clear all. Marking a cue never
    starts or changes a loop.
  - Loop: loop from the selected cue, mark start/end at the playhead, remove
    the cue loop, enable/disable, reset, half, double and move. A free loop
    deselects the cue (`clearReferenceCueSelection`) and uses the track
    region, so it cannot create or move a cue.
  - Sync: grab the DAW playhead, Manual/Latch/Cue/Sync, offset and fine
    sample trim reset.
  - Level: the four Match modes, Match All and fader/Track Gain/A+B resets.
- `ReferenceWaveform`: dragging the plot only scrubs the playhead now;
  creating a loop by drag is restricted to the loop lane, and the start/end
  handles are only grabbed on the plot's top edge. Double click still adds a
  cue, so cue and loop gestures no longer overlap.
- Transport follow: `processBlock` tracks the host play/pause edge. Pausing
  the DAW pauses the internal reference audio and remembers the automatic
  pause; playing the DAW again resumes it. A manual Play while the host is
  parked is respected until the next host transport change.
- New processor API: `clearReferenceCueSelection()`; new panel hooks
  `onFreeLoopChanged` / `commitFreeLoop`.
- RTA engine, bubbles, presets, fullscreen, meters, analysis A/B, freeze,
  hold, inspector and settings are untouched.
- Tests: `reference_edit` adds transport pause/resume assertions and free
  loop/cue independence; `reference_live` stays green. The rest of the suite
  shows no regressions (TestConfigDump keeps its pre-existing FFT Size
  mismatch against MeteringClone).

Installed binary: 8,133,120 B, SHA-256
`01573C411754AF6E00500D86985E104D725A343D2EA1D34A2DE2B0248B8B0C2F`.
Distribution ZIP: 3,358,514 B, SHA-256
`1EACEB3132E64214D2CCF15B011F2E85CD5F48AED14D666433A59284289BBEF9`.

### 0.7.2 - Independent Mix/Ref graph visibility and region LUFS Match (2026-12-09)

Visual and loudness-match change on top of 0.7.1:

- The analyzer now has two independent in-graph toggles: "Mix" hides the mix
  trace and "Ref" hides the reference overlay. The existing overlay button keeps
  controlling the reference curve. Both flags persist in `uiSettings`
  (`mixGraphEnabled`, `referenceGraphEnabled`) and still read the old
  `overlayEnabled` key as a fallback. The mix bar engine, peak-hold lines and
  grid are skipped when A is hidden; the reference RTA feed is skipped when B
  is hidden, so reopening it starts from a clean reset.
- Match now compares loudness instead of raw RMS. The reference level is the
  Integrated LUFS of its marked region (active region, cue loop or free loop).
  When the region covers the whole file, or is shorter than 400 ms, the cached
  Integrated LUFS of the complete file is used; if no measurement is possible
  it falls back to the previous mean RMS level. The mix side uses its session
  Integrated LUFS (BS.1770 absolute/relative gating) with the 5 s smoothed RMS
  as fallback while the first 400 ms accumulate.
- `Reference::integratedLufsDb` is computed once at load with a private
  `measureIntegratedLufs()` helper (temporary libebur128 `EBUR128_MODE_I`
  instance over the requested slice). `processBlock` now also enables
  `EBUR128_MODE_I` on the metering state and publishes
  `meterLufsIntegrated`; `referenceRegionLufs()` and `mixIntegratedLufs()`
  expose the values used by Match.
- Cue selection, cue loop edits, cue moves and loop-marker deletion now also
  write `Reference::regionStartSec/regionEndSec`, so the stored region used by
  Match, persistence and transport is the live marked zone.
- RTA engine, FFT, bubbles, presets, fullscreen, meters, analysis A/B, freeze,
  hold, inspector and settings are untouched.
- Tests: `reference_edit` adds region-vs-full LUFS, cue-loop Match, full-track
  fallback, visibility persistence and real A/B button clicks in the editor;
  `reference_live`, FFT direct, tone calibration and tilt convention stay
  green. `TestConfigDump` keeps its pre-existing FFT Size mismatch. QA
  snapshots: `spectrum_ref_editor_v5.png` (both graphs on) and
  `spectrum_ref_editor_v5_hidden.png` (both hidden).

Installed binary: 8,138,752 B, SHA-256
`DF08715B3C032FE9CB71E94650C899E3EB7305E3F5CBAD1C3DC38F78C4069CC5`.
Distribution ZIP: 3,360,340 B, SHA-256
`6292F52C42BEC53B5FDAD2AB58C3643ED494C8D40AA39609F865A86C5AC9BCAF`.

### 0.7.3 - Chain-link graph toggle next to A/B (2026-12-09)

UI refinement on top of 0.7.2:

- The "Mix" and "Ref" text buttons are gone. The overlay chain icon now sits
  directly next to the in-graph A/B button, in both the normal layout and the
  graph-only view.
- Link on: mix A and reference B are overlaid. Link off: only the curve
  selected by A/B is drawn (A = mix, B = reference). The A/B audio path is
  unchanged.
- `graphLinkEnabled` is persisted; `mixGraphEnabled`, `referenceGraphEnabled`
  and `overlayEnabled` are still written for compatibility with older sessions
  and builds. `refreshGraphVisibility()` recomputes the two derived flags when
  the link is toggled, when A/B changes, and when the reference panel changes
  audition.
- RTA engine, FFT, bubbles, presets, fullscreen, meters, freeze, hold,
  inspector, settings and the region-LUFS Match are untouched.
- Tests: `reference_edit` covers linked/overlaid, unlinked-A, unlinked-B,
  relink and `graphLinkEnabled` persistence; the rest of the suite stays
  green. `TestConfigDump` keeps its pre-existing FFT Size mismatch. QA
  snapshots: `spectrum_ref_editor_v5.png` (linked) and
  `spectrum_ref_editor_v5_single.png` (unlinked, B only).

Installed binary: 8,137,728 B, SHA-256
`048368DCDF4742442DFA1A3811186E309A76BC16BECEF0EFF961C010A6C112C9`.
Distribution ZIP: 3,360,346 B, SHA-256
`C2E882D9A36D38A3F3111B414C36E7EE4ED1B7FB47DD3684CE402454AA0B93F2`.

### 0.8.0 - RMS medium, band view/audition, latency, fingerprints and sets (2026-12-09)

Functional expansion on top of 0.7.3, keeping the RTA engine, FFT path,
bubbles, meters, A/B and Match untouched:

- **RMS medium**: mode combo uses explicit IDs (1 slow 1 s, 5 medium 300 ms,
  2 fast 100 ms, 3 peak, 4 peak+rms) and a power-domain exponential RMS curve
  is drawn over the bars for both mix and reference.
- **Band view**: 10 fixed ranges (20-60 ... 12-20 kHz) averaged in power and
  shown as A, B and delta; off by default, toggled from the root of the front
  menu (`bandViewEnabled`).
- **Band audition**: isolate or mix-minus-reference with two cascaded RBJ
  band-pass biquads per channel, applied to the output after the analysis
  FIFO. Persisted as `bandAuditionMode` / `bandAuditionIndex`.
- **Latency compensation**: cross-correlation of 4096-sample mix/reference
  rings over +/-1024 lags. Score >= 0.35 applies the lag as sample offset;
  below that the manual offset is kept and the menu reports the low score.
- **Reference fingerprint**: integrated LUFS, peak, RMS, crest, mid/side
  width, L/R correlation, spectral centroid from the 512-bin average
  spectrum, and duration; cached at load and shown in a dialog.
- **Reference sets**: `serializeReferences()`/`restoreReferences()` back both
  the project state and XML sets in
  `%APPDATA%\SpectrumCompare\ReferenceSets`, including paths, region, cues,
  loops, gain, playback mode, fingerprint and spectrum.
- Ring buffers moved to heap vectors so `SpectrumProcessor` stays small and
  can be stack-allocated in tests.

Tests: `reference_edit` adds fingerprint ranges and round-trip, band isolation
and difference attenuation, latency silence/manual-offset behaviour and set
serialization/restoration; the rest of the suite stays green (TestConfigDump
keeps its pre-existing FFT Size mismatch).

Band view shows a dash for a side that is silent or not playing (below
-100 dB) instead of a meaningless delta against the noise floor. The band-view
table is toggled from the settings and reference menus; solo-band audition is
keyboard driven: with the editor focused, keys 1-9 and 0 isolate the ten fixed
ranges (0 = 12-20 kHz) and Escape leaves solo mode. Text fields and
Ctrl/Alt/Cmd keep the digits for themselves. "Peak + RMS" now draws the RMS
curve with the fast window, and the reference panel keeps sets, fingerprint and
latency actions.

Installed binary: 8,174,080 B, SHA-256
`85BF83366F2F87F43A2F7D9DBC6A11E6EFE0D3DF32D8D3891C23A9B50297DA68`.
Distribution ZIP: 3,378,016 B, SHA-256
`AF348AED8BB9A033A56FFEEBFCD6C345A80E8C61895D75F2AB3FE2406138CCFA`.

---

## Appendix: TDR Prism study and SC 0.9.0 presentation modes

Target: `TDR Prism.vst3`, 9,747,200 B, SHA-256
`5DF3705984C61C7AAB52F26DD734B0456F0404503DC52BDFF77BAF33598D7EF7`,
x86_64. Opened with REA/Ghidra 12.2. The binary exposes the option lists and
the internal help JSON as plain strings, so no guessing was needed:

- Plot styles at `0x18041f1c0`: `Line | Half Fill | Fill | XRay`.
- Detection timing at `0x18041f1f0`: `Fast | Default | Gentle | Slow |
  Infinite`.
- Spectral smoothing at `0x18041f128`: `Raw | 1 oct | 1/3 oct | 1/6 oct |
  1/12 oct | Human`.
- Detection at the same block: `Peak | RMS`.
- Help JSON at `0x1804931a0` confirms that `Human` is an auditory (ERB)
  smoothing kernel rather than a temporal window, and that `Infinite`
  integrates the input to infinity.

SC 0.9.0 reimplements the presentation layer without touching the FFT peak
path:

- **Styles**: `Barras`, `Línea`, `Fill`, `Half Fill`, `XRay`. `Fill` closes
  the trace against the graph floor and fills it with a vertical gradient;
  `Half Fill` and `XRay` lower the fill alpha. Applied to mix and reference.
- **Timings**: 100 ms (Fast), 300 ms (Default), 600 ms (Gentle), 1 s (Slow)
  and Infinite (running power average over every hop). Legacy IDs 1/2/5 are
  preserved for saved sessions; Gentle = 6 and Infinite = 7.
- **Smoothing**: none, 1, 1/3, 1/6, 1/12 octave (Gaussian in log-frequency,
  FWHM mapped to sigma) and Human (ERB-spaced Gaussian, sigma = ERB bandwidth).
  Only the displayed curve is filtered; `RtaBank` and the band table keep the
  measured values.
- **Detection**: Peak-only draws the peak detector, RMS-only draws the RMS
  curve/fill with no peak bars, Peak+RMS draws peak bars plus the RMS line.
- **Persistence**: `style` and `smoothing` are stored in `UiSettings` next to
  the existing `mode`, `detail` and layout keys.

Tests: `reference_edit` checks the new item IDs, the five styles, the six
smoothing options, the persisted `style`/`smoothing` values and writes
`spectrum_ref_fill_v5.png`; `reference_live` stays green. TestConfigDump keeps
its pre-existing FFT Size mismatch.

Installed binary: 8,184,320 B, SHA-256
`FEABEBCA7320770C19B45F802EB8C19077FBEA4009501CCFE028A0FDD5A6DF0A`.
The UI label (`SC 0.9.0`) and the Windows FileVersion/ProductVersion resource
(0.9.0) were corrected in this build; earlier 0.9.0 binaries still displayed
`SC 0.8.0` and carried a stale 0.3.4 resource.
Distribution ZIP: 3,383,559 B, SHA-256
`ECECCC2D05C2D22FF47EB16E31A8FC7507CE03E9A05BEB89783BFBD9F71A3B42`.
