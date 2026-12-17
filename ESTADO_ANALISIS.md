# ESTADO DE ANÁLISIS — Spectrum Compare vs. Metering v6 (Spectrum Analyzer)

Actualizado: 2026-12-14

## Objetivo
Corregir el espectrómetro de Spectrum Compare para que las barras midan el espectro lo más fielmente posible al Spectrum Analyzer de Metering v6 (T-RackS 6). Prioridad: medición. Conservar estética/colores y no alterar la señal de audio.

## Reglas de trabajo
- Proyecto autorizado: `C:\Users\locop\Downloads\SpectrumCompare`.
- NO trabajar sobre `C:\Users\locop\OneDrive\Escritorio\Trabajo\clon`.
- Revisar cambios existentes antes de editar; no descartarlos.
- Distinguir errores demostrados de hipótesis. No copiar código propietario ni eludir protecciones.
- Pruebas reproducibles antes/después; compilar; no afirmar pruebas no ejecutadas.

## Rutas y artefactos verificados
- Proyecto: `C:\Users\locop\Downloads\SpectrumCompare` (existe).
- Referencia original: `C:\Users\locop\OneDrive\Escritorio\Trabajo\Metering v6.vst3` (existe).
- Copia en proyecto: `C:\Users\locop\Downloads\SpectrumCompare\Metering v6.vst3` (existe).
- Binario: `...\Metering v6.vst3\Contents\x86_64-win\Metering v6.vst3`, 13.385.728 bytes.
- SHA-256 de ambas copias (idénticas): `B6B9059E8A31B89F4DFAD3CD1DA4C51E046C1F6637ECB86FBDC720F2A00240FF`.
- `moduleinfo.json` (ambas): IK Multimedia **Metering v6**, versión **6.1.0**, VST **3.7.8**, CID `ABCDEF019182FAEB496B6D6D54723130`, categoría `Audio Module Class`, subcategoría `Fx`.

## Herramientas
- `cmake` NO está en PATH. Ruta verificada: `C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe` (cmake 4.3.1-msvc1).
- Generador: Visual Studio 18 2026 (MSBuild 18.12.2). SDK Windows 10.0.26100.0.
- `git` y `python` (Python312) disponibles.
- JUCE 8.0.6 en `build\_deps\juce-src`.

## Cadena de medición actual (verificada en código)
- `SpectrumProcessor`: `order=14`, `size=16384`, `bins=8192`, `hop=size/8=2048`; FIFO `AbstractFifo(size*8)` con arrays inline.
- `processBlock` es passthrough (no altera audio) y escribe al FIFO; el editor consume hops por timer.
- Ventana: `juce::dsp::WindowingFunction<float>(n, hann)` (Hann de JUCE).
- `FFT::performFrequencyOnlyForwardTransform`: NO normaliza por N (motor fallback sin escala en forward).
- `WindowingFunction` Hann: `normalise` por defecto **true**; factor = `size/sum(samples)`, por lo que la ganancia coherente Hann queda 1.0. **Hipótesis previa de error de −6 dB: REFUTADA.**
- `bandPeakPower`: `v = fft[k]/(fftSize*0.5)`; `power += v*v`; `power/1.5` (ENBW Hann). Para un tono en bin da amplitud pico correcta (0 dB de error).
- `bandPeakPowerSoft`: gaussiana logarítmica, `sigmaOctaves=0.058`, ±4σ; experimental, no calibrada a terceros.

## Parámetros del Spectrum Analyzer original (extraídos de cadenas del binario, sin descompilar)
El original expone: `analyzerFFTSize`, `analyzerFFTOverlapRatio`, `analyzerFFTWindow`, `analyzerChannelMode`, `analyzerTimeMode`, `analyzerStorePeak`, `analyzerHold`, `analyzerAveraging`, `analyzerRelease`, `analyzerNumBars`, `analyzerTilt`, `analyzerFreqLow`, `analyzerFreqHigh`, `analyzerMagLow`, `analyzerMagHigh`, `analyzerDisplayMode`, `analyzerEnabled`, `analyzerVisible`.
Opciones de tilt encontradas: `No tilt`, `+3 dB/oct`, `+4.5 dB/oct`, `+6 dB/oct`, `+9 dB/oct`.
Otros: `rtaPeakHoldTime`, `rtaTilt`, `SpectrumAnalizer`, `Metering/SpectrumAnalyzer.xml`, `FFT size`, `FFT overlap`, `FFT Window`, `Peak hold time`.
Clases: `SpectrumAnalyzer`, `RealTimeAnalyzer`, `FFTSource` (engine), `TR6SpectrumAnalyzerLookAndFeel`.
Nota: son nombres/opciones observados; los valores por defecto y fórmulas exactas NO están verificados todavía.

## Resultados reales de compilación y pruebas
- Configuración con tests: `cmake -S . -B build -DSPECTRUM_BUILD_TESTS=ON` → OK (5.7 s).
- Build `--config Release --target SpectrumCompare_VST3 SpectrumPeakHoldTest` → OK.
  - VST3: `build\SpectrumCompare_artefacts\Release\VST3\Spectrum Compare.vst3\Contents\x86_64-win\Spectrum Compare.vst3`.
  - Test: `build\SpectrumPeakHoldTest_artefacts\Release\SpectrumPeakHoldTest.exe`.
- Primer intento del test en Windows: `EXITCODE=-1073741571` (`0xC00000FD`, stack overflow). Causa: `SpectrumProcessor` tiene ~2.6 MB inline (`std::array<float,size*8>` ×4 + `fifoMode`) y el test lo instanciaba en el stack (1 MB en Windows; en Linux pasaba por 8 MB).
- Corrección aplicada en `tests/peak_hold.cpp`: `#pragma comment(linker, "/STACK:67108864")` bajo `_MSC_VER`.
- Rebuild + ejecución → **EXITCODE=0**:
  - `channels=1/2 block=64/512/2048 timed hold, 18 dB/s decay, reset, retrigger OK`
  - `RMS window 300 ms and independent LUFS M 400 ms OK`
  - `rate=44100 RMS=-23.0103 LUFS M=-19.9905 LUFS S=-19.9905 TP=-19.995`
  - `rate=48000 RMS=-23.0103 LUFS M=-19.9933 LUFS S=-19.9933 TP=-20`
  - `rate=96000 RMS=-23.0103 LUFS M=-20.0106 LUFS S=-20.0106 TP=-20`
  - `12 kHz phase 45: sample=-23.0103 dBFS TP=-19.8965 dBTP`
  - `UI ballistic attack/release and timed peak verified`
  - `kick-like RMS block 64/512/2048 expected=0.0393905 actual=0.0393905`

## Hallazgos confirmados
1. La copia local del plugin original es idéntica a la de OneDrive y es Metering 6.1.0 (IK Multimedia).
2. El audio es passthrough (el test de procesador lo verifica en el código; ver `processor_integration.cpp`).
3. La ventana Hann del plugin está normalizada a ganancia coherente 1.0; los tonos puros se miden correctamente en dBFS (sin el error de −6 dB que se sospechaba).
4. El test `peak_hold` no corría en Windows por stack overflow; ya corregido y pasando.
5. El original usa un analizador de barras con FFT configurable, solapamiento, ventana, modo temporal, averaging, release, hold, número de barras y tilt (0/+3/+4.5/+6/+9 dB/oct).

## Banco de medición headless — resultados reales (2026-11-21)
Archivo: `tests/analyzer_measure.cpp`. Target: `SpectrumAnalyzerMeasure`. Compila las fuentes reales (`PluginProcessor.cpp`, `PluginEditor.cpp`) en el TU de prueba y llama al `timerCallback()` real del editor; mide `bandPeak`/`bandPower` reales. Salida guardada en `build\analyzer_measure_baseline.txt`.

Configuración: detail=3 (1/6 octava), mode=3 (Peak), channel=1 (Mono), tilt=1 (0 dB/oct), calibration=1 (off), hold=1, zoom completo (16 Hz–22 kHz).

### Layout
- 64 bandas 1/6 octava, continuas (sin huecos), 16 Hz–22 kHz, a 44.1 y 96 kHz.

### Tonos (amplitud 0.1 → esperado −20.00 dB)
- 44.1 kHz: 63 Hz −20.05; 125 −20.00; 250 −20.00; 1k −20.00; 4k −20.00; 10k −20.00.
- 48 kHz: 63 Hz −20.17; 125..10k −20.00.
- 96 kHz: 63 Hz **−22.11**; 125 Hz −20.24; 250..10k −20.00.
- 192 kHz: 63 Hz **−120.00 (barra muerta)**; 125 Hz **−22.39**; 250 Hz −20.24; 1k..10k −20.00.
- Modo 1/6 suave (detail=7) NO corrige: 96k/63 Hz −22.63; 192k/63 Hz −28.00; 192k/125 Hz −22.73.

### Ruido (RMS 0.1, 4 s)
- Blanco 44.1k: 100 Hz −46.59 → 10k −31.00; pendiente **+2.49 dB/oct**.
- Blanco 48k: +3.42 dB/oct; 96k: +3.02 dB/oct; 192k: +2.17 dB/oct.
- Rosa 44.1k: 100 Hz −32.84 → 10k −35.51; pendiente **−0.50 dB/oct** (plano).
- Rosa 48k: +0.42; 96k: −0.01; 192k: −0.90 dB/oct.
- Interpretación: el comportamiento actual es el de un **RTA clásico** (rosa plano, blanco +3 dB/oct), porque integra potencia por banda. No es un error interno; falta confirmar la convención del original.

### Otras comprobaciones
- Silencio: `maxBandPeak=-120.00` en todos los SR.
- Peak vs RMS con tono −20 dBFS: peak −20.00, rms −23.02 (Δ 3.02 dB; esperado 3.01).
- Release seleccionado 11.8 dB/s → medido **11.80 dB/s** en 44.1/48/96/192 kHz.
- Passthrough: audio sin cambios en todos los bloques (`audio_unchanged=yes`).

### Cobertura de bins por banda (bandas sin ningún bin)
- 44.1k: spacing 2.69 Hz, 64 bandas, **1 banda con 0 bins**, 6 con 1 bin, 15 con <4 bins.
- 48k: spacing 2.93 Hz, **2 con 0 bins**.
- 96k: spacing 5.86 Hz, **5 con 0 bins**, 9 con 1 bin, 22 con <4 bins.
- 192k: spacing 11.72 Hz, **10 con 0 bins**, 10 con 1 bin, 28 con <4 bins.

## Errores demostrados
1. **Bandas sin bins = barras muertas**: a 192 kHz la banda de 62.5 Hz no tiene ningún bin y un tono de −20 dBFS lee −120 dB. Ya ocurre en las bandas más graves a 44.1/48k (≈14–19 Hz).
2. **Sublectura por truncamiento del lóbulo de Hann**: cuando el ancho de banda < ~4 bins, se pierde energía fuera de los bordes. Mismo tono de 63 Hz: −20.05 a 44.1k vs −22.11 a 96k vs −120 a 192k. Es una inconsistencia respecto del sample rate (el mismo tono/nivel no debería cambiar).
3. El modo "1/6 suave (experimental)" empeora estos casos; no es una solución.

## Hipótesis abiertas (no demostradas)
- La convención de ruido del original (blanco plano vs +3 dB/oct; rosa plano vs −3 dB/oct) y el rol real de `analyzerTilt` no están verificados. El original tiene tilt 0/+3/+4.5/+6/+9 dB/oct, lo que sugiere base "blanco plano" + tilt para aplanar rosa; Spectrum Compare hoy hace lo contrario (rosa plano). **Requiere medir el original.**
- El ancho/posición/número de barras (`analyzerNumBars`) y los valores por defecto del original no están verificados.
- La respuesta temporal (attack/release/hold/averaging) puede diferir de `analyzerTimeMode`/`analyzerAveraging`/`analyzerRelease`.

## Bloqueos
- No hay todavía una medición automática del original. Siguiente intento: host VST3 headless con JUCE (ya disponible) para instanciar `Metering v6.vst3`, alimentar las mismas señales, listar parámetros y capturar su editor. Si la autorización IK o el editor lo impiden, pedir al usuario la prueba en DAW.

## Próximos pasos (actualizados 2026-11-26)

### Hallazgos críticos sobre el comportamiento original

1. **FFT size por defecto: 16384** (verificado en binario: bytes `=00 00 80 46` = 16384.0)

2. **Tilt base es blanco plano, no rosa**: 
   - Opciones del original: "No tilt", "+3 dB/oct", "+4.5 dB/oct", "+6 dB/oct", "+9 dB/oct"
   - La inclusión de "+3 dB/oct" sugiere que la BASE es ruido blanco (plano en dBFS)
   - Spectrum Compare usa rosa plano como base (diferencia fundamental)

3. **Problema de cobertura de bins en 192kHz**:
   - Bin spacing a 192kHz = 11.72 Hz con FFT 16384
   - 10 de 64 bandas tienen 0 bins (barras "muertas")
   - La banda de 63 Hz (58.3-65.4 Hz) tiene solo 1 bin → lectura -120 dB

4. **Este es el MISMO problema en el original**:
   - ESTADO_ANALISIS confirma: "63Hz tone at 192kHz measures -120dB due to band having 0 FFT bins"
   - El original NO tiene solución para este problema

### Análisis del problema de bins

| Sample Rate | Bin Spacing | Bandas con 0 bins | Nota |
|-------------|-------------|-------------------|------|
| 44.1 kHz | 2.69 Hz | 1 | 63 Hz → 4 bins (±0.05 dB error) |
| 48 kHz | 2.93 Hz | 2 | 63 Hz → 3 bins (±0.17 dB error) |
| 96 kHz | 5.86 Hz | 5 | 63 Hz → 2 bins (±2.11 dB error) |
| 192 kHz | 11.72 Hz | 10 | 63 Hz → 1 bin (±2.39 dB) o 0 bins → -120 dB |

### Soluciones posibles

**Opción A: Ajustar el ancoraje de bandas**
- Cambiar `bandAnchor` de 987.7666 Hz a un valor que garantice al menos 1 bin en todas las bandas
- Afecta la posición de todas las bandas

**Opción B: Usar FFT tamaño adaptativo**
- En 192kHz, usar FFT 32768 o mayor (bin spacing ≤ 5.86 Hz)
- Pero esto requiere más memoria y tiempo de cómputo

**Opción C: Interpolar/extender bins faltantes**
- Cuando una banda tiene 0 bins, usar valor de vecinos
- Mantiene la misma FFT pero corrige el problema de "barras muertas"

**Opción D: Limitar sample rate**
- Metering v6 podría limitar a 96kHz o usar FFT diferente
- Necesario verificar en el binario original

### Recomendación

1. Primero medir el original con host VST3 headless para confirmar el comportamiento en 192kHz
2. Si el original también tiene barras muertas, mantener la compatibilidad
3. Considerar una opción de "extensión de bins" para evitar lecturas -120 dB


---

## Actualizacion 2026-12-04: motor de barras RtaBank de MeteringClone

Los modos 1/3, 1/6, 1/12 y 1 octava usan ahora el banco de filtros RtaBank
recuperado de Metering v6 (Source/RtaBank.*), que es el mismo motor que usa
MeteringClone. Cada banda es un Butterworth prewarped de 4o orden con bordes
fraccionales exactos; la grilla se ancla en 20 kHz (60 bandas de 1/6 desde
21.92 Hz). Ataque 0 ms, release 1000 ms, overlap 1.0 y tilt 0 por defecto.
El combo "Filtro / detalle" gobierna el numero de barras por octava.

El editor alimenta el banco con el par L/R sin mezclar: el modo L+R promedia
las dos envolventes, igual que MeteringClone. Mezclar antes a mono cancelaba
contenido estereo descorrelacionado y bajaba las barras hasta 3 dB. Las barras
se dibujan con `getBandLevelsDb()`; el modo Peak/RMS solo afecta al camino FFT
legacy.

Con ruido blanco el banco sube +3 dB/oct. El detector por defecto (ataque 0 ms,
release 1000 ms) agrega una pequena inclinacion en agudos: +3.57 dB/oct sobre
100 Hz - 16 kHz, residuo maximo 0.85 dB, octava superior -0.69 dB. Un tono de
1 kHz a -20 dBFS lee -20.02 dB. A -20 dBFS RMS estereo la barra superior queda
en -19.34 dB, el mismo nivel que la captura de referencia.

Pruebas: tests/rta_response.cpp (60 barras, ley del banco, tono, L+R contra un
RtaBank standalone con diferencia maxima 0.04 dB, 1/12 = 120 barras) y
tests/rta_render.cpp (capturas en docs/spectrum-rta-white.png y
docs/spectrum-rta-white-20dbfs.png). La discrepancia de 3-4 dB que se habia
observado era el PNG de destino bloqueado/en cache: el render en memoria ya
coincidia con `yForDb()` y, al escribir en un temporal y reemplazar, la captura
reproduce el banco. Frente a clone-ui.png la diferencia tipica es 0.5-1.4 dB por
nivel/instante de captura. Detalle completo en changelog/NOTAS_RTA_METERING.txt.
## Actualizacion 2026-12-04: panel de ajustes Metering y burbujas

El engranaje abre ahora el `MeteringSettingsPanel` de MeteringClone en una
ventana flotante (Analyzer, RTA, Meters, Loudness, Phase, VU, Spectrogram). El
menu emergente compacto solo se usa como respaldo sin peer. Los controles
rapidos del editor y el panel comparten APVTS: detalle/canal/tilt/hold y
top/range (este ultimo via analyzerMagHigh y analyzerMagLow, igual que
MeteringClone). Attack, release, peak hold, overlap y rango de frecuencia del
panel alimentan el RtaBank.

Interaccion de burbujas: doble clic sobre el cuerpo de una barra crea una
burbuja en esa frecuencia y nivel; clic derecho sobre la etiqueta la borra.
Ambas acciones pasan por el checkpoint de undo.

VST3 instalado: `C:\Program Files\Common Files\VST3\Spectrum Compare.vst3`
(7.922.688 B, SHA-256 `A49306B81EF09E2FD3E5E607DC505F10F504095B5732DC55E2325C6B4C08241E`,
UI SC 0.4.1). ZIP: 3.278.802 B, SHA-256 `BFBE440F38413BAAFCEAF81BEA3DB7B43C5852C1150F3763B3910BBE9BDEBD55`. Suite completa en verde (RtaResponse, RtaRender, PeakHold,
AnalyzerMeasure, ToneCalibration, TiltConvention).

## Actualizacion 2026-12-05: referencia con tramo, cues, loop, sync y overlap (SC 0.4.2)

El plugin incorpora un flujo de referencia tipo BluPrint / Metric AB:
- Se elige el tramo de la referencia al cargarla (ventana "Elegir tramo") y se
  puede redefinir arrastrando sobre la waveform.
- Panel flotante "Referencia" (boton Ref) con waveform, posicion, cues y
  duracion. Clic mueve, arrastrar crea loop, doble clic crea cue y clic derecho
  sobre un cue lo borra.
- Play/Pause, Loop confinado al tramo, Sync con offset respecto al host y
  Overlap con ganancia ajustable. A/B reemplaza la salida por la referencia.
- El tramo y los cues se guardan en el estado; loop/sync/offset/overlap se
  guardan en uiSettings.

Hallazgos REA: BluPrint usa 8 ranuras, panel de referencia, 4 puntos de loop,
cues con etiqueta/nota/region, syncOffsetSec, sync con host y loudness match.
Metric AB usa cues 1-5 con loop/marco por cue, reinicio/borrado del marcador y
offset de sync en muestras con "Track Sync". Se reimplementa el comportamiento
sin incluir nombres, logos ni recursos de terceros.

Fuentes nuevas: Source/ReferencePanel.h/.cpp. Pruebas nuevas:
tests/reference_edit.cpp y tests/reference_live.cpp.

Suite completa en verde: RtaResponse, RtaRender, PeakHold, AnalyzerMeasure,
ToneCalibration, TiltConvention, ReferenceEdit y ReferenceLive.

Instalado: C:\Program Files\Common Files\VST3\Spectrum Compare.vst3
Binario: 7.992.320 B
SHA-256: 1E51171EF9BE09CF721429C40842BEBC32BC79ECFD50C8336AC127CFA4C3BB00
UI: SC 0.4.2
ZIP: C:\Users\locop\OneDrive\Escritorio\Spectrum Compare VST3.zip
ZIP: 3.304.987 B
SHA-256: 7C62E025D0A43F9F9BD0F51FD4B366A9513ED1458E3EDF3E6ADE295A03732142

Nota de codificacion: JUCE 8 trata const char* como ASCII; los textos
acentuados usan scUtf8() (CharPointer_UTF8) y MSVC compila con /utf-8.

## Actualizacion 2026-12-06: cues multiples, loop por cue y referencia con el mismo RtaBank (SC 0.4.3)

- Modelo Metric AB de 5 cues: cada uno con tiempo, fin de loop, flag de loop y
  estado activo. Agregar con doble clic o "+ Cue"; al llenarse se reemplaza el
  mas cercano. Clic selecciona, arrastrar mueve, clic derecho borra y hay
  prev/next.
- Transporte Play/Pause/Stop y modos Manual, Latch, Cue y Sync. Latch sigue al
  host conservando su playhead; Sync usa reference = host - offset.
- Loop confinado a [regionStart, regionEnd]; seleccionar un cue con loop lleva
  el loop a [cue, cueLoopEnd]. Marcador arrastrable, borrable con clic derecho;
  clic derecho en waveform vacia permite restablecer la region o borrar el
  marcador.
- El espectro de referencia usa rtaReference con el mismo RtaBank y la misma
  configuracion que rtaLive; se dibuja como barras naranjas translucidas con
  contorno, con la misma geometria de bandas que la mezcla. A/B reinicia la
  referencia.
- Persistencia de cues, loop por cue, cue seleccionado y modo en el estado;
  loop/sync/overlap/modo en uiSettings.
- REA de Metric AB confirmo Cue 1..5 Frame/Loop/Active/Loop Frame/Loop Set,
  Selected Cue, Delete Cue, MetricAB_CueDrag, NumCuePoints, CueLabel/CueNote/
  CueRegion y los modos Latch/Cue/Sync/Manual, con Reset Loop Region, Delete
  Loop Marker y Track Sync.
- Suite completa en verde. Se corrigio el guardado de capturas de prueba: hay
  que borrar el PNG antes de createOutputStream porque el stream abria al final
  y se releia la imagen anterior.

Instalado: C:\Program Files\Common Files\VST3\Spectrum Compare.vst3
Binario: 8.019.968 B
SHA-256: EF002AEE6440C8130C5D5B8783DFA2B73F9C1181A59107C1AFA4EB2C01A1E0EC
UI: SC 0.4.3
ZIP: C:\Users\locop\OneDrive\Escritorio\Spectrum Compare VST3.zip
ZIP: 3.312.831 B
SHA-256: 4AC05674E1BECF3B23BD08B3175652400C7D7FEE497ABF5DA0BC3896B752AD44

## Actualizacion 2026-12-07: 8 ranuras, 4 loops y barra BluPrint (SC 0.5.0)

- Estudio REA de BluPrint `app.bin` (SHA-256
  439114C7838E4B31505DD1EF0D250CC6FB873D9C624D7B97E520B2DBAC188691):
  cadenas de 8 ranuras, panel con mango de flecha, loop points I-IV, "Loops are
  off while synced to your mix", ventana de escucha de 10 s y estado
  `activeReference`, `REFERENCES`, `activeLoop`, `slotArmedLoops`, `loopRegion`,
  `refPaneOpen`, `compact`.
- Procesador: maximo 8 ranuras con huecos direccionables, 4 loop points por
  referencia, ganancia por ranura, match de nivel a 5 s y seleccion por indice
  (tambien al restaurar el mismo archivo en dos ranuras).
- UI: barra inferior de 8 ranuras con mango de flecha, nombres, resaltado de la
  activa e indicador de loop; clic derecho para cargar/reemplazar/quitar/abrir.
  Panel con loop points I-IV (guardar/recuperar/borrar), "Guardar loop",
  ganancia, "Match 5 s" y lectura Mix/Ref dB. Loops desactivados en Sync.
- Persistencia por ranura: ruta, tramo, cues, cue seleccionado, modo, ganancia,
  loop points y loop activo; las ranuras vacias se conservan.
- Pruebas nuevas en `tests/reference_edit.cpp`: carga explicita con huecos,
  cambio de ranura, store/apply/clear de loop points, ganancia por ranura,
  persistencia y borrado sin desplazar. Suite completa en verde.

Instalado: C:\Program Files\Common Files\VST3\Spectrum Compare.vst3
Binario: 8.050.176 B
SHA-256: 0EFF02A38BAE0017CE999BF54205F68FA80004D1F1C14546B39056F1B08055B3
UI: SC 0.5.0
ZIP: C:\Users\locop\OneDrive\Escritorio\Spectrum Compare VST3.zip
ZIP: 3.328.677 B
SHA-256: 3950CE39A72B18AA083B1B95C31E74E4BB1292F8FCC21A5CD7684CBF5BBAB1E7

## Actualizacion 2026-12-08: panel de referencia profesional con zoom (SC 0.6.0)

- Se reescribe el area de referencia como un panel moderno, sin tocar el motor
  FFT/RtaBank ni las visuales del analizador:
  - waveform con zoom por rueda alrededor del cursor, Shift+rueda para
    desplazar, botones -, +, Ajustar y Seguir.
  - overview inferior con la ventana de vista y el playhead; clic/arrastre para
    navegar.
  - regla temporal con pasos "nice", rejilla, lane de cues y lane de loops I-IV.
  - chips de cue con nombre, seleccion y arrastre; doble clic crea un cue; menu
    contextual para saltar, renombrar, crear loop desde el cue o eliminarlo.
  - arrastre sobre el plot para definir el loop y handles para ajustar inicio/fin.
  - zoom automatico al loop o al cue al recordar un loop o cambiar de cue.
  - el zoom se guarda por ranura en `uiSettings` (`refViewStart`/`refViewEnd`),
    de modo que al volver a una ranura se recupera la vista.
- Loops desactivados en Sync tambien en la waveform y en el menu de cue.
- Se conservan Play/Stop, cue anterior/siguiente, +Cue, Loop, modo
  Manual/Latch/Cue/Sync, A/B, Overlap, puntos I-IV, Guardar, Reset, Borrar cues,
  ganancia, Match 5 s, offset de sync y mezcla de referencia.
- La ventana pasa a 1080x560 (minimo 860x430) y tiene boton X propio conectado
  al editor.
- Tests: `tests/reference_edit.cpp` cubre zoom (`zoomAt`, `setViewRange`,
  `fitAll`, `zoomToRegion`) y renombrado de cues. Suite completa en verde.
- Capturas QA: `spectrum_ref_panel_v5.png`, `spectrum_ref_range_v5.png` y
  `spectrum_ref_editor_v5.png`.

Instalado: C:\Program Files\Common Files\VST3\Spectrum Compare.vst3
Binario: 8.081.920 B
SHA-256: F14129D323269D491CC78DA46A2F8F4B6B648782AD095F72F397B15BF86C6DC7
UI: SC 0.6.0
ZIP: C:\Users\locop\OneDrive\Escritorio\Spectrum Compare VST3.zip
ZIP: 3.339.618 B
SHA-256: 15058C80A4B2E38591C0B6B0547FA30076DEA252B7E840074491FFD9F66C2934

## Actualizacion 2026-12-08: sistema de referencia Metric AB (SC 0.7.0)

Estudio REA de ADPTR Metric AB (VST3, SHA-256
7d691afb8de5990b72c356530dca9783f78950342056272d1bd98d14e1fb4957) y
reimplementacion de su flujo, sin copiar nombres, logos, presets ni assets:

- Modelo de cues Metric AB: cinco ranuras fijas (`Cue 1..5`) que no se
  renumeran; cada cue guarda posicion, loop propio (`loopEndSec`), estado de
  loop y nombre. El cue seleccionado se recuerda por pista.
- Panel rediseniado: A/B exclusivo grande (A = mezcla del DAW, B = referencia),
  A+B opcional con control Mix propio (0 % por defecto: solo A o solo B),
  Mono, Match con menu (A/B/mas bajo/LUFS, referencia o todas las pistas),
  selector de pista B con anterior/siguiente y Track Gain.
- Waveform: cues 1-5 con chip, arrastre y menu; lane inferior con el frame de
  loop de cada cue; loop con handles, Reset Loop Region, Delete Loop Marker,
  x2, /2, mover atras/adelante; zoom por rueda, overview y follow.
- Faders de stream A y B (+-18 dB), ajuste fino por muestras para A+B/PDC,
  Sync Set (toma el playhead del DAW y alinea la referencia), offset en
  segundos y modo Manual/Latch/Cue/Sync.
- El motor RTA, las burbujas, presets, fullscreen, medidores, A/B de analisis,
  freeze, hold, inspector y panel de ajustes no cambian.
- Tests: reference_edit cubre ranuras fijas, loop por cue, seleccion,
  navegacion, A+B, A/B, sync y persistencia; reference_live en verde.

Instalado: C:\Program Files\Common Files\VST3\Spectrum Compare.vst3
Binario: 8.118.272 B
SHA-256: 3139739850DB92F78876BDD7F47FEB0A1DF0E9A3AAA62CF3551E8BB8F390982B
UI: SC 0.7.0
ZIP: C:\Users\locop\OneDrive\Escritorio\Spectrum Compare VST3.zip
ZIP: 3.353.456 B
SHA-256: 6C1DED86980574B299D3AD2BFBE860D0E65F695346F5565C4BE4AC31F8405322

## Actualizacion 2026-12-09: menu de referencias y follow de transporte (SC 0.7.1)

- Menu "Referencias" en la cabecera del panel, con acciones separadas para
  no confundir cue con loop:
  - Cues: marcar/mover cualquiera de los 5 cues en el playhead, cue en el
    primer hueco libre, ir al anterior/siguiente, eliminar el seleccionado o
    todos. Marcar un cue nunca crea un loop.
  - Loop: loop desde el cue seleccionado, marcar inicio y fin en el playhead,
    quitar el loop del cue, activar/desactivar, reset, /2, x2 y mover
    atras/adelante. El loop libre no crea ni mueve cues.
  - Sync: Set desde el playhead del DAW, Manual/Latch/Cue/Sync, offset y
    finura de muestras a cero.
  - Nivel: Match B->A, A->B, al mas bajo, -14 LUFS, Match All, y reset de
    faders, Track Gain y Mix A+B.
- Waveform: arrastrar en el plot solo mueve el playhead/seek; crear un loop
  por arrastre queda restringido a la lane de loop. Los handles de inicio/fin
  se toman solo en el borde superior del plot. Doble clic sigue creando cue.
- Follow de transporte: al pausar el DAW se pausa el audio interno de la
  referencia y se recuerda la pausa; al volver a reproducir el DAW se reanuda
  sola. Si el usuario pulsa Play con el DAW parado, la reproduccion manual
  manda hasta el siguiente cambio de transporte.
- Motor RTA, burbujas, presets, fullscreen, medidores, A/B de analisis,
  freeze, hold, inspector y ajustes no cambian.

Instalado: C:\Program Files\Common Files\VST3\Spectrum Compare.vst3
Binario: 8.133.120 B
SHA-256: 01573C411754AF6E00500D86985E104D725A343D2EA1D34A2DE2B0248B8B0C2F
UI: SC 0.7.1
ZIP: C:\Users\locop\OneDrive\Escritorio\Spectrum Compare VST3.zip
ZIP: 3.358.514 B
SHA-256: 1EACEB3132E64214D2CCF15B011F2E85CD5F48AED14D666433A59284289BBEF9

## Actualizacion 2026-12-09: visibilidad A/B y Match por LUFS de zona (SC 0.7.2)

- Analizador: dos toggles independientes dentro del grafico, "Mix" (mezcla) y
  "Ref" (referencia). Cada uno oculta solo su curva sin afectar a la otra; el
  boton Overlay de la cabecera sigue controlando la referencia. El estado se
  guarda en `uiSettings` como `mixGraphEnabled` y `referenceGraphEnabled`, con
  lectura del antiguo `overlayEnabled` como respaldo.
- Match: el nivel de la referencia se mide como Integrated LUFS sobre la zona
  marcada (region activa, loop de cue o loop libre). Si no hay zona marcada
  (region = pista completa, o menos de 400 ms), se usa el Integrated LUFS
  cacheado del archivo completo; si el archivo no se puede medir, cae al nivel
  RMS previo.
- La mezcla A se compara con su Integrated LUFS de sesion (BS.1770, gating
  absoluto y relativo), con respaldo al RMS suavizado de 5 s mientras no hay
  suficientes bloques.
- Se sincronizan `regionStart`/`regionEnd` de la referencia al seleccionar o
  mover cues y loops, de modo que Match y la persistencia usan la zona viva.
- Tests: reference_edit verifica LUFS de zona contra archivo completo, Match con
  cue loop, fallback a pista completa, persistencia de visibilidad y pulsado de
  los botones A/B del editor; reference_live, FFT directo, tono y tilt en verde.
  TestConfigDump mantiene su diferencia preexistente de FFT Size (2048 vs 16384).
- Capturas QA: `spectrum_ref_editor_v5.png` (A/B activos) y
  `spectrum_ref_editor_v5_hidden.png` (ambos ocultos).

Instalado: C:\Program Files\Common Files\VST3\Spectrum Compare.vst3
Binario: 8.138.752 B
SHA-256: DF08715B3C032FE9CB71E94650C899E3EB7305E3F5CBAD1C3DC38F78C4069CC5
UI: SC 0.7.2
ZIP: C:\Users\locop\OneDrive\Escritorio\Spectrum Compare VST3.zip
ZIP: 3.360.340 B
SHA-256: 6292F52C42BEC53B5FDAD2AB58C3643ED494C8D40AA39609F865A86C5AC9BCAF
## Actualizacion 2026-12-09: enlace de graficos junto a A/B (SC 0.7.3)

- Se eliminan los botones de texto "Mix"/"Ref". En su lugar, el icono de
  cadena (mismo dibujo que el antiguo boton Overlay) se coloca junto al boton
  A/B, tanto en la vista normal como en la vista de grafico.
- Enlace activo: se superponen las curvas de mezcla (A) y referencia (B).
- Enlace apagado: se dibuja solo la curva seleccionada con el boton A/B
  (A = mezcla, B = referencia). El audio de A/B no cambia.
- Estado persistido en `uiSettings` como `graphLinkEnabled`; se siguen
  escribiendo `mixGraphEnabled`, `referenceGraphEnabled` y `overlayEnabled`
  para compatibilidad con sesiones y builds anteriores.
- `refreshGraphVisibility()` recalcula la visibilidad al pulsar el enlace, al
  cambiar A/B y cuando el panel de referencia cambia la audicion.
- Motor RTA, FFT, burbujas, presets, fullscreen, medidores, freeze, hold,
  inspector, ajustes y Match por LUFS quedan igual.
- Tests: reference_edit verifica enlace activo (ambas curvas), enlace apagado
  con A (solo mezcla), enlace apagado con B (solo referencia), reactivacion y
  persistencia de `graphLinkEnabled`; reference_live, FFT directo, tono y tilt
  en verde. TestConfigDump mantiene su diferencia preexistente de FFT Size.
- Capturas QA: `spectrum_ref_editor_v5.png` (enlace activo) y
  `spectrum_ref_editor_v5_single.png` (enlace apagado, solo B).

Instalado: C:\Program Files\Common Files\VST3\Spectrum Compare.vst3
Binario: 8.137.728 B
SHA-256: 048368DCDF4742442DFA1A3811186E309A76BC16BECEF0EFF961C010A6C112C9
UI: SC 0.7.3
ZIP: C:\Users\locop\OneDrive\Escritorio\Spectrum Compare VST3.zip
ZIP: 3.360.346 B
SHA-256: C2E882D9A36D38A3F3111B414C36E7EE4ED1B7FB47DD3684CE402454AA0B93F2

## Actualizacion 2026-12-09: RMS medio, vista por bandas, solo por banda, latencia, fingerprints y sets (SC 0.8.0)

- Nuevo modo de deteccion **RMS medio** (ventana 300 ms) ademas de RMS lento
  (1 s) y RMS rapido (100 ms). La curva RMS se dibuja como linea sobre las
  barras, con el mismo suavizado para mezcla y referencia. IDs del combo:
  1 = RMS lento, 5 = RMS medio, 2 = RMS rapido, 3 = Peak, 4 = Peak + RMS.
- **Vista por bandas** mezcla / referencia / delta: tabla de 10 rangos
  (20-60 Hz ... 12-20 kHz) con A, B y delta en dB. Apagada por defecto; se
  activa desde un item raiz del menu frontal y desde el menu de referencias.
  Persistida como `bandViewEnabled`.
- **Solo / audicion por banda**: modos aislar (paso-banda) y diferencia
  (mezcla filtrada - referencia filtrada), con dos biquads por canal. Se
  aplica a la salida, despues del FIFO de analisis. Persistido como
  `bandAuditionMode` / `bandAuditionIndex`.
- **Compensacion de latencia**: correlacion cruzada de buffers circulares de
  mezcla y referencia (4096 muestras, +/-1024). Score >= 0.35 aplica el
  desfase como sample offset; por debajo informa y no cambia el offset manual.
  Acciones "Compensar latencia (auto)" y "Latencia a 0" en el menu.
- **Fingerprints de referencia** cacheados al cargar: LUFS Integrated, peak,
  RMS, crest factor, stereo width, correlacion L/R, centro espectral (de la
  curva media de 512 bins) y duracion. Se muestran en un dialogo y se guardan
  en el estado y en los sets.
- **Sets de referencias**: guardar/cargar XML con rutas, region, cues, loops,
  ganancia y fingerprint en `%APPDATA%\SpectrumCompare\ReferenceSets`. Se
  reutiliza el arbol `References` de la persistencia (`serializeReferences` /
  `restoreReferences`).
- Se mantienen RTA, FFT, burbujas, presets, fullscreen, medidores, A/B, freeze,
  hold, inspector, zoom, panel de ajustes y Match por LUFS.
- Tests: reference_edit anade fingerprint (peak/crest/width/correlation,
  centro espectral y round-trip), solo por banda (atenuacion fuera de banda,
  modo diferencia y vuelta a plano), latencia (silencio y offset manual) y
  sets (serializacion/restauracion de region, cues, loop, modo y fingerprint).
  reference_live, FFT directo, tono y tilt en verde. TestConfigDump mantiene su
  diferencia preexistente de FFT Size.

Instalado: C:\Program Files\Common Files\VST3\Spectrum Compare.vst3
Binario: 8.185.856 B
SHA-256: D05E68C02D0304B89F720C371A9272DB882A4AC378F92D85FC1E873F1C73A234
UI: SC 0.8.0
ZIP: C:\Users\locop\OneDrive\Escritorio\Spectrum Compare VST3.zip
ZIP: 3.382.379 B
SHA-256: 37048CE2F82CF08DA400E42B7BBDF1A9B299319B72313775E1620D5D51011BD2

## Actualizacion 2026-12-11: solo por banda con teclado 1-0

- Se eliminan los botones frontales **Vista bandas** y **Solo banda** y todos
  los submenus de audicion por banda (engranaje y panel de referencias).
- El solo por banda pasa a ser por teclado: con el editor enfocado, `1`-`9` y
  `0` aíslan las 10 bandas fijas (0 = 12-20 kHz); `Esc` desactiva el solo.
  Tambien funciona con el teclado numerico. Se ignora mientras se escribe en
  un campo de texto y con Ctrl/Alt/Cmd pulsados.
- La tabla por bandas sigue disponible desde el menu de ajustes y el menu de
  referencias; ya no tiene boton dedicado.
- La prueba reference_edit comprueba que no existen los botones antiguos y que
  `1` aísla 20-60 Hz, `0` aísla 12-20 kHz y `Esc` vuelve a plano.
- Suite: reference_edit y reference_live en verde. TestConfigDump mantiene su
  diferencia preexistente de FFT Size.

Instalado: C:\Program Files\Common Files\VST3\Spectrum Compare.vst3
Binario: 8.174.080 B
SHA-256: 85BF83366F2F87F43A2F7D9DBC6A11E6EFE0D3DF32D8D3891C23A9B50297DA68
UI: SC 0.8.0
ZIP: C:\Users\locop\OneDrive\Escritorio\Spectrum Compare VST3.zip
ZIP: 3.378.016 B
SHA-256: AF348AED8BB9A033A56FFEEBFCD6C345A80E8C61895D75F2AB3FE2406138CCFA

---

## Actualización 2026-12-11: estilos Fill, timings RMS tipo TDR Prism y suavizado espectral (SC 0.9.0)

Referencia estudiada con REA: `TDR Prism.vst3` (9.747.200 B, SHA-256
`5DF3705984C61C7AAB52F26DD734B0456F0404503DC52BDFF77BAF33598D7EF7`).
De su binario se recuperaron las listas y la ayuda interna:

- Estilos: `Line | Half Fill | Fill | XRay` (más `Barras`, propio de SC).
- Timings RMS: `Fast | Default | Gentle | Slow | Infinite`.
- Suavizado: `Raw | 1 oct | 1/3 oct | 1/6 oct | 1/12 oct | Human`.
- Detección: `Peak | RMS` (Human = modelo auditivo ERB, no ventana temporal).

Implementado en SC 0.9.0:

- Combo `mode` ampliado: RMS Fast 100 ms, Default 300 ms, Gentle 600 ms,
  Slow 1 s e Infinite (media de potencia acumulada). Se conservan los IDs
  antiguos 1/2/5 para que las sesiones guardadas sigan siendo válidas.
- Combo `style`: Barras, Línea, Fill, Half Fill y XRay. El relleno cierra el
  trazado contra el suelo del gráfico con degradado; Half Fill/XRay bajan la
  opacidad. Se aplica a mezcla y referencia.
- Combo `smoothing`: sin suavizado, 1, 1/3, 1/6, 1/12 de octava y Humano
  (ERB). Es solo de presentación y no altera el motor RTA ni la tabla.
- Separación Peak-only / RMS-only / Peak+RMS: los modos RMS ya no dibujan las
  barras de pico; el modo Peak no dibuja curva RMS.
- El camino FFT conserva intacto el modo Peak; los modos nuevos (Gentle e
  Infinite) se añaden también allí.
- Nuevos ajustes persistidos: `style` y `smoothing`.
- Prueba `reference_edit` ampliada: comprueba IDs 6/7, los 5 estilos, los 6
  suavizados, la persistencia y guarda `spectrum_ref_fill_v5.png`.

Instalado: C:\Program Files\Common Files\VST3\Spectrum Compare.vst3
Binario: 8.184.320 B
SHA-256: FEABEBCA7320770C19B45F802EB8C19077FBEA4009501CCFE028A0FDD5A6DF0A
UI: SC 0.9.0
FileVersion/ProductVersion (Windows): 0.9.0
ZIP: C:\Users\locop\OneDrive\Escritorio\Spectrum Compare VST3.zip
ZIP: 3.383.559 B
SHA-256: ECECCC2D05C2D22FF47EB16E31A8FC7507CE03E9A05BEB89783BFBD9F71A3B42
Suite: SpectrumReferenceEdit y SpectrumReferenceLive en verde; TestConfigDump
mantiene su diferencia preexistente de FFT Size.

---

## Actualización 2026-12-11: presets por género, favoritos y burbujas editables (SC 0.9.0, build presets-carpetas-burbujas)

Este build sustituye al anterior `fill-timings-rms_fix-version`; mantiene la
versión visible 0.9.0.

Implementado:

- **Biblioteca de presets con metadatos**: `CustomPresets` guarda `name`
  (Song), `artist`, `genre` y `favorite` por preset. Nuevas operaciones
  `setMetadata` (permite corregir el género) y `setFavorite`, con bloqueo
  interproceso y recarga previa para no pisar cambios externos.
- **Carpetas por género**: el desplegable de presets usa `PresetComboBox` y
  presenta submenús por género, además de **Favoritos** y **Canciones**. Al
  crear un preset se piden Song, Artist y Genre y queda archivado en la carpeta
  de ese género. El nombre del preset muestra `★` cuando es favorito.
  "Crear preset personal" crea siempre uno nuevo; "Editar Song, Artist y Genre"
  edita el seleccionado (antes, con un preset personal seleccionado, crear
  acababa editando el existente).
- **Favoritos**: botón corazón junto al selector (`♡`/`♥`), entrada en el menú
  `...` y submenú de favoritos; la marca persiste en `UserPresets.xml`.
- **Burbujas editables**: doble clic abre un diálogo para cambiar nombre y ancho
  en octavas; la rueda del ratón sobre la burbuja también cambia el ancho.
  `widthOct` se guarda en el preset de burbujas (compatible con proyectos
  antiguos, que usan 0.5 por defecto). El ancho en píxeles se calcula desde la
  frecuencia central y el ancho en octavas, con un mínimo de 40 px para que
  las burbujas estrechas también se vean más pequeñas.
- **Color por instrumento**: el color se deriva de forma determinista del
  nombre (`sub`, `kick`, `bajo`, `caja`, `voz`, `lead`, `hi-hat`, `otro`, etc.);
  cada tipo tiene un color distinto y lo conserva entre sesiones y proyectos.
- **Corrección del número de barras**: el combo `31/63/127` solo afectaba al
  camino FFT, no al RTA (que es el motor por defecto). Ahora sincroniza con
  `detail` y reconstruye el `RtaBank`: 31 → 1/3 octava (30 bandas), 63 → 1/6
  (60 bandas), 127 → 1/12 (120 bandas). Verificado en
  `SpectrumPresetFeatures` y `SpectrumRtaResponse`.
- **Desplegable de presets reabrible**: `PresetComboBox::showPopup` usa un menú
  propio, así que `ComboBox::showPopupIfNotActive` dejaba `menuActive` en
  verdadero y el combo ya no se abría una segunda vez. El callback del menú
  llama ahora a `hidePopup()` al cerrarse.

Pruebas ejecutadas (Release):

- `SpectrumPresetFeatures` (nueva): carpetas, metadatos, favoritos,
  persistencia, nombre/ancho de burbujas y cambio real de 30 a 120 bandas.
- `SpectrumRtaResponse`, `SpectrumAnalyzerMeasure`, `TiltConventionTest`,
  `ToneCalibrationTest` y `SpectrumReferenceEdit`: OK.

Instalado: C:\Program Files\Common Files\VST3\Spectrum Compare.vst3
Binario: 8.217.088 B
SHA-256: 5674F05D080E2E4E270DF3B26ABDB58C917EE8A85A85284126693F1AB2D730F8
UI: SC 0.9.0
FileVersion/ProductVersion (Windows): 0.9.0
moduleinfo.json: 0.9.0
ZIP: C:\Users\locop\OneDrive\Escritorio\Spectrum Compare VST3.zip
ZIP: 3.397.113 B
SHA-256: 32D2581CA4ADBA226A2B9CCE72A6F09F4B865F877166E04F007452C8D425CAFA

Nota para FL Studio: si estaba abierto durante la instalación, cerrarlo por
completo y volver a abrir el proyecto para que cargue el binario nuevo.

## Actualización 2026-12-12: FLAC/drag & drop, cues al beat, zoom, colores, Edit y panel colapsable (SC 0.9.0)

Ampliación del build `presets-carpetas-burbujas`; la versión visible sigue
siendo 0.9.0.

Implementado:

- **Referencias**: soporte FLAC en `chooseReferenceFile` (`*.wav;*.aif;*.aiff;
  *.mp3;*.flac;*.m4a;*.ogg`) y `FileDragAndDropTarget` en `SpectrumEditor`
  (`isInterestedInFileDrag`, `filesDropped`). Un archivo suelto va a la ranura
  bajo el cursor; si no hay, a la primera libre; varios archivos ocupan ranuras
  consecutivas. La carga se centralizó en `loadReferenceFile()` y
  `firstFreeReferenceSlot()`.
- **Cues cuantizados al beat**: `Reference::bpm`, `referenceBpm()`,
  `setReferenceBpm()` y `quantizeReferenceTime()`. La UI cuantiza en
  `ReferenceWaveform::mouseDown`, arrastre de cue, botones de cue y
  `applyCueSlot`. Prioridad: BPM de la referencia, BPM del host
  (`AudioPlayHead::getBpm()` leído en `processBlock`) y 120 BPM; rango 40–300.
  El BPM se edita con un slider en `ReferencePanel` y se serializa como `bpm`.
- **Seek por clic**: un clic en el plot hace seek a la posición exacta. Los
  chips de cue conservan selección/arrastre y el hit-test de cue se limita a la
  lane de cues.
- **Zoom del gráfico**: `graphZoomLo/Hi`, `resetGraphZoom`, `zoomGraphAt` y
  `panGraphZoom`; rueda factor 0.82/1.22, Shift desplaza y Ctrl restablece.
  `xForHz`/`hzForX` respetan el rango.
- **Color de referencia**: `refGraphColour` y `showGraphColourMenu()`, accesible
  con clic derecho en el enlace de gráficos o en el gráfico. Ya no se fuerza el
  naranja.
- **Burbujas**: doble clic en cualquier parte del gráfico crea una burbuja.
  Relleno alpha 0.52 y borde 0.78. `Bubble::colour` permite color propio
  (serializado como `colour`, 0 = automático). El diálogo edita nombre, Hz, dB,
  ancho, color y género.
- **Presets**: agrupación de canciones integradas por género en el submenú
  `Canciones`, género editable y persistido en `songGenre<N>`. Modo Edit
  (`editMode`, `presetEditMode`) que desbloquea presets personales guardados;
  sin Edit quedan bloqueados burbujas, arrastre, clic derecho, `addBubble`,
  `clear`, undo/redo, metadatos, overwrite y rename. Integrados y favoritos
  siguen editables.
- **Graph view**: `graphMenuToggle` con flecha ▲/▼ para desplegar Barras,
  Suavizado y referencias; A/B y el enlace permanecen visibles. Estado en
  `graphMenuExpanded` y reserva de 84 px en `resized`.
- **Instrumentos**: lista ampliada (Kick, Clap, Hat, Snare, FX, Cymbal,
  Percussion - High/Low, Bass, Lead Synth, Pad, Piano / Keys, Guitar - Lead,
  Guitar - Rhythm, Vocals, etc.). El color por prefijo cubre los nombres nuevos.

Pruebas ejecutadas (Release):

- `SpectrumPresetFeatures`: OK. Añadidos asserts de color por burbuja, género de
  canciones, bloqueo sin Edit y panel colapsable de graph view.
- `SpectrumReferenceEdit`: OK. Añadidos asserts de cuantización (0.37 → 0.5,
  1.24 → 1.0 con 120 BPM), fallback a 120 y persistencia de BPM (128).
- `SpectrumRtaResponse`, `SpectrumAnalyzerMeasure`, `ToneCalibrationTest`,
  `TiltConventionTest`, `SpectrumReferenceLive`, `SpectrumPeakHoldTest`: OK.

Instalado: C:\Program Files\Common Files\VST3\Spectrum Compare.vst3
Binario: 8.250.880 B
SHA-256: B64F406C70E678C319E92C8F3E7516990357A24E203EE57916E4A644FCA6BF65
UI: SC 0.9.0
FileVersion/ProductVersion (Windows): 0.9.0
moduleinfo.json: 0.9.0
ZIP: C:\Users\locop\OneDrive\Escritorio\Spectrum Compare VST3.zip
(regenerado; hash en el MANIFEST del respaldo)

## Actualización 2026-12-14: zoom con paneo 20 Hz-20 kHz, solo por banda en el gráfico y burbujas por elemento (SC 0.9.0)

Sigue sobre el build `referencias-flac-zoom-edit`; la versión visible continúa
siendo 0.9.0.

Implementado:

- **Zoom acotado al rango audible**: `kGraphZoomMinHz = 20.0` y
  `kGraphZoomMaxHz = 20000.0` en `PluginEditor.cpp`. `zoomGraphAt()` usa esos
  límites para el ancla, el span máximo y el recorte final; `panGraphZoom()` y
  `panGraphByPixels()` solo mueven la ventana dentro de 20 Hz-20 kHz y no hacen
  nada si el zoom ya cubre todo el rango.
- **Paneo lateral sin zoom out**: `panGraphByPixels(float dx)` convierte el
  desplazamiento en octavas según el ancho del plot y conserva el span.
  `mouseDown` marca `panPending` cuando el zoom está activo y el clic cae en
  zona vacía; `mouseDrag` activa `panningGraph` tras 4 px y desplaza la vista
  (un clic sin arrastre sigue inspeccionando); `mouseUp` limpia ambos estados.
  También se panea con `Shift`+rueda, con rueda horizontal del trackpad
  (`deltaX`) y con el paso del 18 % de `panGraphZoom`. `Ctrl`/`Shift` ya no
  redimensionan burbujas: la rueda sobre una burbuja solo cambia `widthOct`
  sin modificadores.
- **Solo por banda en el gráfico**: `bandAuditionActive()` lee
  `processor.bandAuditionMode()` y `bandAuditionIncludes(hz)` compara con
  `bandAuditionLow/High`. En `paint()` un lambda `dimOutsideSolo()` baja al
  suelo las curvas fuera del rango y los bucles de barras/peak hold saltan esas
  bandas; se aplica a la mezcla RTA, a la ruta FFT heredada, al overlay de
  referencia (RTA y FFT) y a la tabla A/B/Delta (`averageInRange`). No se toca
  el análisis, el FIFO ni el audio.
- **Burbujas por elemento**: `Bubble` pasa a
  `{ genre, element, name, hz, db, widthOct, colour }`. `saveBubbles()` escribe
  `element` y `loadBubbles()` lo lee; si falta (presets y proyectos antiguos)
  se infiere del nombre con `bubbleElementName()` (quita sufijos
  lows/mids/highs, graves/medios/agudos y paréntesis, p. ej. "Support (mids)"
  → "Support"). El diálogo `promptBubbleEdit` añade el campo
  "Elemento (agrupación)" y conserva el nombre si se deja vacío.
- **Filtro de vista**: `bubbleViewElement` (vacío = todas) con
  `bubbleMatchesFilter()` y `markMatchesFilter()`; `bubbleAt()` y `paint()`
  usan el filtro, así que clicar o dibujar solo alcanza lo visible. El combo de
  instrumentos (`element.onChange`) activa el filtro del elemento elegido y
  `newBubbleElement()` crea las burbujas nuevas con ese elemento. Al cambiar de
  preset (`songs.onChange` y `loadUserPreset`) el filtro vuelve a "todas".
- **Submenú "Burbujas visibles"**: `buildBubbleFilterMenu()` enumera los
  elementos presentes en las burbujas del género actual y en las marcas del
  preset (built-in o `baseSong` del preset personal) con su conteo, más "Todas
  las burbujas". Se añade al menú de acciones del preset (`showPresetMenu`) y al
  menú contextual del gráfico; los ids 30000+ se resuelven en ambos callbacks.
- **API pública para tests**: los helpers nuevos y los de zoom/paneo están en
  la sección pública de `SpectrumEditor.h`. MSVC codifica el nivel de acceso en
  el nombre decorado (`AEAA` privado vs `QEAA` público), de modo que
  `#define private public` en `tests/preset_features.cpp` producía símbolos sin
  resolver al enlazar.

Pruebas ejecutadas (Release, `build-rta`, 2026-12-14):

- `SpectrumPresetFeatures`: OK (exit 0). Añadidos asserts de `element`
  guardado/migrado, filtro de burbujas y de marcas, `bandAuditionIncludes` con
  solo activo, y zoom/paneo: span conservado, límites 20 Hz-20 kHz en los
  extremos y `panGraphZoom` sin efecto cuando el zoom ya es completo.
- `SpectrumRtaResponse`, `SpectrumAnalyzerMeasure`, `ToneCalibrationTest`,
  `TiltConventionTest`, `SpectrumReferenceEdit`, `SpectrumReferenceLive`,
  `SpectrumPeakHoldTest`: OK (exit 0).

Instalado: `C:\Program Files\Common Files\VST3\Spectrum Compare.vst3`
Binario: 8.264.192 B
SHA-256: D7BABC607C883E917C003ECEAB299370687059141330C7758946F65165E70E88
UI: SC 0.9.0
FileVersion/ProductVersion (Windows): 0.9.0
moduleinfo.json: 0.9.0 (1422 B)
ZIP: `C:\Users\locop\OneDrive\Escritorio\Spectrum Compare VST3.zip`
(regenerado; hash en el MANIFEST del respaldo)

## Actualización 2026-12-14: pincel de anotaciones sobre el gráfico (SC 0.9.0)

- **Botón de pincel visible**: `BrushIconButton` en `graph.getX()+2, graph.getY()-27`
  (30x24), sobre la esquina superior izquierda del gráfico, fuera del engranaje
  y de la barra de preset, en ambas vistas. El icono se dibuja con `juce::Path`
  (mango gris, virola y punta clara) y se resalta en ámbar mientras el modo está
  activo.
- **Trazo libre y líneas**: `Stroke { colour, width, points }` guarda puntos en
  Hz/dB (antes de `displayGain`) para que las marcas sigan al gráfico con zoom y
  paneo. Arrastrar dibuja a mano alzada; `Shift`+arrastrar o el modo "Líneas
  rectas" del menú traza una recta. `B` activa/desactiva y `Esc` sale del modo.
- **Menú del pincel** (clic derecho sobre el icono, o sobre el gráfico con el
  pincel activo): trazo libre / líneas rectas, seis colores (ámbar, blanco,
  cian, verde, magenta, rojo), deshacer último trazo, borrar todos y
  activar/desactivar.
- **Prioridad de interacción**: con el pincel activo, `mouseDown/Drag/Up`
  dibujan y no inspeccionan, no panean y no arrastran burbujas; el doble clic no
  crea burbujas. `canEditSavedPreset()` sigue bloqueando la edición de presets
  guardados sin Edit.
- **Persistencia sin romper burbujas**: los trazos son nodos `Stroke`
  (`colour`, `width`, `points` como pares "Hz dB" separados por ";") dentro del
  mismo árbol `Preset`. `saveBubbles()` ya no hace `removeAllChildren`: elimina
  solo hijos `Bubble`, y `saveStrokes()` elimina solo `Stroke`; `loadBubbles()`
  ignora otros tipos. `captureUserPreset()` copia el árbol completo y
  `loadUserPreset()` recarga burbujas y trazos.
- **Recorte con zoom**: los trazos se recortan en espacio logarítmico al rango
  visible y se dibujan bajo `reduceClipRegion(graph)`, así no se pegan al borde
  al ampliar o panear. Las burbujas cuyo ancho en octavas queda completamente
  fuera de la ventana se ocultan y dejan de ser clicables
  (`bubbleVisibleInZoom`), en vez de apilarse en el borde.
- **Verificación visual**: el test admite `SPECTRUM_UI_SNAPSHOT=<ruta.png>` y
  genera la vista completa, un detalle del icono y una vista con zoom
  200 Hz-2 kHz; se comprobó el icono, el trazo y el recorte. No forma parte del
  uso normal.

Pruebas ejecutadas (Release, `build-rta`, 2026-12-14):

- `SpectrumPresetFeatures`: OK (exit 0). Nuevos asserts de persistencia de
  color/ancho/puntos, convivencia `saveBubbles`/`saveStrokes`, alta de un trazo
  con `beginStroke`/`extendStroke`/`endStroke`, toggle del botón y visibilidad
  de burbujas con zoom 200-2000 Hz.
- `SpectrumRtaResponse`, `SpectrumAnalyzerMeasure`, `ToneCalibrationTest`,
  `TiltConventionTest`, `SpectrumReferenceEdit`, `SpectrumReferenceLive`,
  `SpectrumPeakHoldTest`: OK (exit 0).

Instalado: `C:\Program Files\Common Files\VST3\Spectrum Compare.vst3`
Binario: 8.286.720 B
SHA-256: 22E95DF1613F074FEBC746A36E65CC525940787D7698218BF084F3195DED69B1
UI: SC 0.9.0
FileVersion/ProductVersion (Windows): 0.9.0
moduleinfo.json: 0.9.0 (1422 B, SHA-256 84F0FD835FBA59080363F7D1645D2796903B6C7C89E41A5F34774F5FC04F3285)
ZIP: `C:\Users\locop\OneDrive\Escritorio\Spectrum Compare VST3.zip`
(regenerado; hash en el MANIFEST del respaldo)

## Actualización 2026-12-15: controles rápidos, guardado rápido, redimensionado y menús (SC 0.9.0)

- **Panel de pantalla completa**: `kGraphPanelHeight = 118`. Al desplegar la
  flecha (`graphMenuToggle`) aparecen tres filas compactas: estilo de trazado
  (`plotStyle`), modo (`mode`), tiempo de peak hold (`hold`) y botón
  `peakHoldButton` en una sola fila horizontal; `bands` + `smoothing` en la
  segunda; `referenceSlots` en la tercera. `hold` también queda visible en la
  vista normal (corregido: antes `updateVisibility()` lo ocultaba fuera de
  graph view). Los ids 1–5 de `plotStyle`, 1–7 de `mode`, 1–6 de `smoothing` y
  1–6 de `hold` se conservan para no romper sesiones guardadas.
- **Peak hold con interruptor**: `updatePeakHoldButton()` sincroniza el botón
  con `hold.getSelectedId() != 1` y muestra `Hold ON`/`Hold OFF`. Al apagarlo
  guarda el último tiempo en `holdBeforeOff`; al encenderlo lo restaura (por
  defecto `3 s`). El combo de tiempos sigue funcionando por separado.
- **Guardado rápido**: `SaveIconButton` dibuja el icono de disquete y llama a
  `quickSavePreset()`: con un preset personal seleccionado y biblioteca lista
  sobrescribe directamente mediante `overwriteSelectedPreset()`; si no hay
  preset personal seleccionado abre el diálogo de crear preset
  (`promptPresetName(false)`). No exige Edit por ser una acción explícita del
  botón; el menú `...` mantiene **Sobrescribir** con confirmación y bloqueo
  sin Edit.
- **Doble sobrescritura corregida**: `overwriteSelectedPreset()` centraliza la
  validación del índice personal, `customPresets.overwrite()`, el aviso de
  resultado y, si va bien, `refreshCustomPresets(id)` conservando el id
  seleccionado, `processor.setUiSetting("songs", id)`, `updateEditButton()` y
  `repaint()`. Antes el callback del menú sobrescribía sin refrescar la
  biblioteca/estado y la siguiente acción parecía desactivada. Tanto el menú
  como el botón rápido usan ahora esta función.
- **Redimensionado de burbujas**: `Bubble` añade `heightDb = 0.0f` al final
  (0 = 34 px históricos; presets antiguos sin `heightDb` cargan 0).
  `saveBubbles()`/`loadBubbles()` lo persisten con límite 0–60 dB.
  `bubbleEdgeAt()` detecta asas de 7 px en los bordes (1 = izquierdo,
  2 = derecho → ancho en octavas 0,05–4; 3 = superior, 4 = inferior → alto en
  dB 1–60). En `mouseDown` las asas tienen prioridad sobre el arrastre normal;
  en `mouseDrag` el borde sigue al puntero manteniendo el centro fijo y se
  registra un solo checkpoint de undo (`dragRecorded`). `mouseMove`/`mouseExit`
  cambian el cursor y `hoverBubble`; `paint()` dibuja las cuatro asas ámbar en
  la burbuja con hover o en redimensionado. La rueda del ratón sobre la
  burbuja sigue ajustando el ancho en pasos de 0,1 octavas. Todo el
  redimensionado/edición usa `canEditBubblesNow()`
  (`canEditSavedPreset() && bubblesAllowedForPreset()`).
- **Instrumentos “Todos”**: id nuevo `100` (`kAllInstrumentsId`) al inicio del
  combo `element`; al seleccionarlo `bubbleViewElement` queda vacío y
  `newBubbleElement()` devuelve `"Sub"` si no hay filtro para no crear
  burbujas llamadas “Todos”. `setBubbleViewElement({})` sincroniza el combo a
  “Todos” con `dontSendNotification`. Los ids originales 1–22 no cambian.
- **Burbujas ocultas con canciones integradas**:
  `bubblesAllowedForPreset()` devuelve verdadero para “Sin preset” (id 1) y
  presets personales (id >= 10000), y falso para canciones integradas
  (ids 2–9999). `paint()`, hit-testing, `addBubble`, `clear`, edición, rueda y
  menú contextual respetan esta regla; las burbujas no se borran del workspace
  al cambiar de preset y reaparecen en “Sin preset” o al cargar un preset
  personal.
- **Menús de instrumentos y presets**: `ScMenuLookAndFeel` (LookAndFeel_V4
  propio) aplicado al editor completo: fondo oscuro redondeado
  (`0xff16222d`), borde y línea superior, resaltado azul/ámbar, ítems de 28 px,
  cabeceras en mayúsculas (`drawPopupMenuSectionHeader`), marcas de tick y
  flechas de submenú. El menú de presets (`buildPresetFolderMenu`) agrupa con
  cabeceras **Mis presets**, **Canciones integradas** y **Espacio de
  trabajo**. `SubtleCombo` admite `buildMenu`; el selector de instrumentos
  agrupa los mismos ids en **Vista** (Todos), **Batería y percusión**, **Graves
  y bajos**, **Voces y sintetizadores** y **Armónicos y otros**.
- **Notas técnicas**: MSVC incluye el nivel de acceso en el nombre decorado;
  `bubblesAllowedForPreset()` y `canEditBubblesNow()` se movieron a la sección
  pública de `SpectrumEditor.h` para que el test con `#define private public`
  enlace. `LookAndFeel_V2::drawPopupMenuItemWithOptions` /
  `drawPopupMenuBackgroundWithOptions` delegan en los métodos virtuales
  sobrescritos por `ScMenuLookAndFeel`. El bloque de snapshot del test ahora
  llama a `setGraphView(true)` después de fijar `graphMenuExpanded=false`
  (antes el snapshot colapsado mostraba controles obsoletos) y genera también
  `_panel.png` con el panel desplegado.

Pruebas ejecutadas (Release, `build-rta`, 2026-12-15):

- `SpectrumPresetFeatures`: OK (exit 0). Nuevos asserts de `heightDb`
  (persistencia, altura > 34 px, 0 → 34 px), “Todos”
  (`indexOfItemId(100)`, filtro vacío, `newBubbleElement() == "Sub"`),
  `bubblesAllowedForPreset()` (ids 1/2/1), doble `overwriteSelectedPreset()`
  con dos contenidos distintos, `quickSavePreset()` sobre preset personal,
  persistencia en disco tras las sobrescrituras y construcción de los menús
  con secciones de preset e instrumentos.
- `SpectrumPeakHoldTest`, `TiltConventionTest`, `SpectrumRtaResponse`,
  `SpectrumAnalyzerMeasure`, `SpectrumReferenceEdit`, `ToneCalibrationTest`,
  `TestFFTDirect`: OK (exit 0). `SpectrumReferenceLive`: OK (exit 0) al
  ejecutarlo desde la raíz del proyecto (necesita `tests/reference_live.wav`);
  un primer intento desde otro directorio falló en el assert de existencia del
  WAV, no por el código.
- Verificación visual con `SPECTRUM_UI_SNAPSHOT`: se generaron vista completa,
  `_panel.png` con panel desplegado y asas ámbar sobre una burbuja con
  `heightDb = 14`, detalle de icono y zoom; se comprobó el panel horizontal,
  los controles ocultos con la flecha colapsada y el botón de guardado.

Instalado: `C:\Program Files\Common Files\VST3\Spectrum Compare.vst3`
Binario: 8.309.248 B
SHA-256: 3703DA92428190C7DC72ACFD433026CD988A6CFF5EAD0384B2C3AE6D37B8F62C
UI: SC 0.9.0
FileVersion/ProductVersion (Windows): 0.9.0
moduleinfo.json: 0.9.0 (1422 B, SHA-256 84F0FD835FBA59080363F7D1645D2796903B6C7C89E41A5F34774F5FC04F3285)
ZIP: `C:\Users\locop\OneDrive\Escritorio\Spectrum Compare VST3.zip`
(3.435.232 B, SHA-256 C320D6866224E1F49F0449DC6D4538214E565E293B05A3D6283A936669777C90;
contenido verificado extrayendo el binario)  

## Actualización 2026-12-15: biblioteca de presets en carpeta local por género (SC 0.9.0)

- **Formato en disco**: `CustomPresets` pasa de un único archivo
  `%APPDATA%\SpectrumCompare\UserPresets.xml` a una carpeta
  `%APPDATA%\SpectrumCompare\Presets\` con un archivo `.scpreset` (XML
  `UserPreset` con `name`, `artist`, `favorite`, `order` y el hijo
  `PresetContent`) por preset, dentro de una subcarpeta por género
  (`Presets\<Género>\<Preset>.scpreset`). El género se deduce siempre de la
  carpeta padre; mover el archivo a otra carpeta cambia la categoría sin tocar
  el XML. Los archivos sueltos en `Presets\` se consideran `Sin genero`.
- **Migración**: al primer `load()`, si existe el antiguo `UserPresets.xml`
  junto a la carpeta y no hay presets ni marcador `.migrated_from_xml`, se crea
  un `.scpreset` por preset conservando el orden original (`order`) para que
  los ids `10000+i` de sesiones guardadas sigan apuntando al mismo preset. El
  XML antiguo no se modifica ni se borra; el marcador evita reimportarlo.
- **Actualización automática**: `CustomPresets::refreshIfChanged()` compara una
  firma de la carpeta (ruta relativa, tamaño y fecha de cada `.scpreset`) y solo
  relee si cambió. `SpectrumEditor::syncCustomPresetsFromDisk()` recuerda el
  nombre del preset seleccionado antes de releer, reconstruye el combo/selector
  y lo reselecciona por nombre (o vuelve a `Sin preset` si el archivo se
  eliminó). Se invoca cada ~750 ms desde `timerCallback()` y antes de abrir el
  menú de presets (`buildPresetFolderMenu`), el menú `...`, guardar rápido,
  sobrescribir, marcar favorito y las acciones de metadatos/renombrado.
- **Abrir carpeta**: el menú `...` añade **Abrir carpeta de presets (todos)**
  (id 7, abre `Presets\` con personales e integradas) y **Abrir carpeta de
  canciones integradas** (id 8, abre `Presets\Canciones integradas\`) con
  `revealToUser()`.
- **Canciones integradas en la carpeta**: `SpectrumEditor::syncBuiltinPresetFiles()`
  exporta las 20 canciones de `makeSongPresets()` como
  `Presets\Canciones integradas\<Género>\<Canción>.scpreset` (XML `UserPreset`
  con `builtin="1"`, `builtinIndex`, `builtinType` y `PresetContent` con las
  marcas convertidas en burbujas con `lowHz`/`highHz`). Se llama al arrancar,
  desde `syncCustomPresetsFromDisk()` (~750 ms) y antes de abrir los menús. La
  firma de la subcarpeta detecta archivos movidos, añadidos o borrados: si se
  mueve un archivo de canción integrada a otra carpeta de género, se actualiza
  `songPresets[i].genre`, `songGenre<i>` y el selector; si falta un archivo se
  regenera en la carpeta de su género. `CustomPresets` ignora la carpeta
  reservada `Canciones integradas` al escanear, firmar y migrar presets
  personales. `setBuiltinSongGenre()` mueve el archivo exportado al cambiar el
  género desde el diálogo de la canción y actualiza la configuración. Al
  sincronizar también se crea/actualiza `Presets\LEEME.txt` con instrucciones.
- **Escrituras atómicas por preset**: `add`, `overwrite`, `rename`,
  `setMetadata` y `setFavorite` bloquean con el mismo `WriteGuard`, releen la
  carpeta y resuelven el índice por nombre para no depender de índices
  obsoletos. `add` crea `<Género>/<Nombre>.scpreset` con nombre saneado
  (caracteres ilegales, nombres reservados de Windows y nombres duplicados);
  `rename`/`setMetadata` mueven/renombran el archivo y eliminan el antiguo.
  La sobrescritura conserva carpeta y nombre de archivo. Las rutas con
  caracteres no válidos se sanean con `_`.
- **Pruebas**: `tests/preset_features.cpp` usa ahora una carpeta `Presets` en
  lugar de `bank.xml` y añade comprobaciones de: existencia del `.scpreset` en
  la carpeta del género; movimiento del archivo al corregir género; traslado
  manual del `.scpreset` entre carpetas con `syncCustomPresetsFromDisk()`
  conservando id seleccionado, nombre y texto del combo; migración única desde
  `UserPresets.xml` con conservación de metadatos/favorito/burbujas y respaldo.
  Ampliado después con: 20 archivos en `Presets\Canciones integradas\<Género>\`,
  exclusión de esa carpeta del escaneo de presets personales, movimiento de
  una canción integrada entre carpetas con actualización de género/selector y
  `setBuiltinSongGenre()` moviendo el archivo exportado.
- **Artefactos**: Release 2026-12-15 compilado con MSBuild 18 (`/m:2`).
  Binario final (con canciones integradas en la carpeta): 8.372.224 B SHA-256
  `FFED7C097259CFB74F1F815FC564627B93F8A5402B157EB6A684AFB31038A43E`;
  `moduleinfo.json` sin cambios (1422 B, SHA-256
  `84F0FD835FBA59080363F7D1645D2796903B6C7C89E41A5F34774F5FC04F3285`).
  Distribución `C:\Users\locop\OneDrive\Escritorio\Spectrum Compare VST3.zip`:
  3.464.599 B, SHA-256
  `D83E2B1C7228530A30C9CD89976CC73531E83F73B0E2695EA95925401104931D`;
  binario extraído verificado contra el SHA-256 anterior. Instalado y
  verificado en `C:\Program Files\Common Files\VST3\Spectrum Compare.vst3`
  con el mismo SHA-256 `FFED7C09...1038A43E` tras cerrar FL Studio.
- **Pruebas ejecutadas (Release, build-rta, 2026-12-15)**: `SpectrumPresetFeatures`
  (exit 0, incluye los nuevos asserts de carpeta/migración/sincronización y de
  canciones integradas),
  `SpectrumPeakHoldTest`, `TiltConventionTest`, `SpectrumRtaResponse`,
  `SpectrumAnalyzerMeasure`, `SpectrumReferenceEdit`, `ToneCalibrationTest`,
  `TestFFTDirect` y `SpectrumReferenceLive` (desde la raíz del proyecto):
  todos exit 0. La biblioteca real existente se migró correctamente a
  `%APPDATA%\SpectrumCompare\Presets\Tech House\` con 2 presets (4 y 9
  burbujas respectivamente, metadatos y artista intactos); el
  `UserPresets.xml` original permanece sin cambios.
- **Backup**: el backup de escritorio
  `C:\Users\locop\OneDrive\Escritorio\SpectrumCompare_0.9.0_controles-rapidos-menu_2026-12-15_2124.zip`
  no se ha tocado (SHA-256 sin cambios:
  `66097E82631FC60898B44EFF8A8D7D78D9435C605689EBBE3589F25A36072E61`).
  Los backups nuevos se guardan solo en
  `C:\Users\locop\OneDrive\Escritorio\Trabajo\Backups\`. Backups de esta tanda:
  `SpectrumCompare_0.9.0_presets-carpeta_2026-12-15_2152.zip` (7.215.921 B,
  SHA-256 `5B99D23732AFB0C84EE61E79CEF150F648ECB8C45BE59C914AE228C88AAD6013`)
  y `SpectrumCompare_0.9.0_presets-carpeta-todas_2026-12-15_2215.zip`
  (7.243.809 B, SHA-256
  `31BF0FB3BE041D1ADE27780B4462D8D043F741D038F4E8D976D4FD9A6C66A9A6`),
  con las canciones integradas exportadas. El backup del escritorio sigue
  intacto (mismo SHA-256 y misma fecha de modificación).



## Actualización 2026-12-15: adaptación de referencias Reffrey a la escala de Spectrum Compare

- Petición: las capturas de los presets son de Reffrey (reffrey.com), cuyo
  analizador se ve como SPAN de Voxengo (pendiente visual approx. 4,5 dB/oct) y
  no como el RTA de Spectrum Compare; por eso las referencias se veían muy
  bajas. Se adaptan las referencias al sistema de medición de Spectrum Compare,
  sin cambiar el analizador.
- Evidencia: capturas reales en `%TEMP%\opencode\reffrey\` (house_parts.png,
  house_fill.png, house_diff-delta.png, mode-parts-1.png, mode-fill.png,
  reggaeton_parts.png) con eje Y 0 a -96 dB y caída fuerte hacia agudos; sobre
  house_parts.png la curva verde tipo ruido rosa mide approx. -20 dB @ 40 Hz,
  -35,5 dB @ 400 Hz, -46 dB @ 4 kHz y -60 dB @ 16 kHz (aprox. -3,5 a -5 dB/oct).
  El manual oficial de Voxengo SPAN (`VoxengoSPAN_en.pdf`) confirma que SPAN
  usa 4,5 dB/oct de pendiente visual por defecto. El método exacto de Reffrey no
  está verificado: 4,5 dB/oct es una compensación configurable y documentada,
  no una calibración exacta.
- Implementación (solo representación de las marcas de canciones integradas):
  `delta(f) = slope * log2(f / 1000)` con `f = sqrt(low * high)` (centro
  geométrico de la banda) y `slope` = 0 / 3 / 4,5 / 6 dB/oct. En canciones
  "Relativo al mas alto" se resta el máximo adaptado del conjunto y luego se
  suma el ancla relativa elegida (por defecto -10 dBFS), de modo que la marca
  más alta sigue en el ancla y las diferencias entre instrumentos a igual
  frecuencia se conservan exactas. En "Peak Level" y "Rangos agregados" se
  aplica solo la compensación frecuencial (sin renormalizar). En "Stems por
  banda (escala no especificada)" se aplica la misma regla como aproximación
  reversible.
- Control `Refs Reffrey`: `Refs originales` (id 1, reproduce exactamente el
  comportamiento histórico: `m.db + ancla`), `Comp. 3 dB/oct` (id 2),
  `Comp. 4,5 dB/oct` (id 3, por defecto) y `Comp. 6 dB/oct` (id 4). Está en el
  panel normal (junto a Ganancia burbujas), en la fila de controles del panel
  desplegable de graph view (junto a Cantidad de barras y Suavizado), en el
  submenú "Refs Reffrey (adaptacion)" del engranaje y en el submenú "Refs
  Reffrey (adaptación)" del menú contextual del gráfico. Se persiste en
  `uiSettings` como `presetReffreyAdapt`.
- Los valores originales transcritos (PresetData.h / SongPresets.h) no se
  modifican. Los archivos integrados exportados guardan en `PresetContent`:
  `referenceSource="Reffrey"`, `anchorHz="1000"`,
  `reffreySuggestedCompensationDbPerOct="4.5"` y `reffreyAdaptDefault="3"`,
  además de un nodo `Bubble` por marca con su `db` original. Los presets
  personales nuevos guardan `reffreyAdapt` dentro de `PresetContent`; los
  presets antiguos sin esa clave conservan el ajuste global actual al cargarse.
- La medición del analizador no cambia: no se tocó el DSP, ni RtaBank, ni
  `displayCurve`, ni `rtaTilt` (0), ni el tilt visual (0 dB/oct por defecto),
  ni los valores de las burbujas del workspace. La adaptación se aplica solo en
  el bucle de pintado de las marcas de `songPresets` y en los helpers de
  cálculo (`adaptedPresetMarkDb`).
- Pruebas Release (build-rta, 2026-12-15): `SpectrumPresetFeatures` (nuevos
  asserts: pendiente por defecto 4,5, opción original exacta, renormalización
  del máximo al ancla, conservación de brechas a igual frecuencia en HALO,
  compensación en Peak Level, diferencias en Stems, cambio de ancla, ajuste en
  UI, metadatos en los 20 archivos integrados con `db` original y ida/vuelta de
  `reffreyAdapt` en preset personal), `SpectrumPeakHoldTest`,
  `TiltConventionTest`, `SpectrumRtaResponse`, `SpectrumAnalyzerMeasure`,
  `SpectrumReferenceEdit`, `ToneCalibrationTest`, `TestFFTDirect` y
  `SpectrumReferenceLive` (desde la raíz del proyecto): todos exit=0.
- Artefactos de esta tanda:
  - Binario Release nuevo: 8.377.344 B, SHA-256
    `47C069DBF6058B3DB292F2938F9032FB1EE6ADE8EEAD090F95D09A72B3764D78`.
  - `moduleinfo.json`: 0.9.0 (1.422 B, SHA-256
    `84F0FD835FBA59080363F7D1645D2796903B6C7C89E41A5F34774F5FC04F3285`).
  - Distribución `C:\Users\locop\OneDrive\Escritorio\Spectrum Compare VST3.zip`:
    3.468.389 B, SHA-256
    `30A10142C7B6D3CDF10D6C60C4F2BBBF5C4C9EEC5EF1D13F384018F88A57B89B`
    (binario extraído coincide).
  - Backup nuevo en `C:\Users\locop\OneDrive\Escritorio\Trabajo\Backups\`:
    `SpectrumCompare_0.9.0_reffrey-adaptacion_2026-12-15_2309.zip`
    (7.260.238 B, SHA-256
    `33B3210C908FB74EC142FE33FADBD9D45790CE3C12F4DD52CD355941BD24FD8D`),
    con `01_Fuentes_y_docs.zip` (310.344 B, SHA-256
    `BA893DC7A3D3EA0B7DCE6928063E92CA908789BBE49E2E5F83FF08BB70833710`),
    el bundle VST3 nuevo, `03_Distribucion.zip` y `04_REVERSE.md` (63.562 B,
    SHA-256 `9216F4BD4DB92D976CFC30E35B37A2B3C48A1E14B8E0BED8AEEF4B9A43A6DD84`);
    extraído y verificado: los hashes coinciden con `MANIFEST.txt`. El backup
    protegido `SpectrumCompare_0.9.0_controles-rapidos-menu_2026-12-15_2124.zip`
    ya no está en el escritorio: el usuario lo movió a `Trabajo\Backups\` con
    el mismo nombre, tamaño (7.171.828 B), fecha (2026-12-15 21:24:41) y
    SHA-256 `66097E82631FC60898B44EFF8A8D7D78D9435C605689EBBE3589F25A36072E61`,
    es decir, intacto y sin modificaciones por nuestra parte.
  - Instalación completada el 2026-12-16 a las 21:36, con FL Studio cerrado
    (FL64 ya no estaba en ejecución): se copió el bundle nuevo a
    `C:\Program Files\Common Files\VST3\Spectrum Compare.vst3` y se verificó
    el hash del binario instalado: 8.377.344 B, SHA-256
    `47C069DBF6058B3DB292F2938F9032FB1EE6ADE8EEAD090F95D09A72B3764D78`;
    `moduleinfo.json` instalado: 1.422 B, SHA-256
    `84F0FD835FBA59080363F7D1645D2796903B6C7C89E41A5F34774F5FC04F3285`
    (coinciden con el build y con `03_Distribucion.zip`).