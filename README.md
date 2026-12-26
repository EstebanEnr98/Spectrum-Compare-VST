# Ultimate-Reference-VST

Este plugin debe llamarse **Ultimate Reference** (antes *Spectrum Compare*).

Plugin VST3 de análisis espectral y comparación A/B contra pistas de referencia
(JUCE 8.0.6, C++17, Windows x64). Estilo ADPTR Metric AB / T-RackS Metering.

## Compilar sin instalar nada (GitHub Actions)

Cada push a `main` compila el plugin en Windows automáticamente:

1. Pestaña **Actions** → workflow **Build VST3 (Windows)** → último run.
2. Esperar a que quede en verde (≈10–15 min la primera vez).
3. Abajo de la página, en **Artifacts**, bajar `Ultimate-Reference-VST3`.
4. Descomprimir y copiar la carpeta `Ultimate Reference.vst3` a
   `C:\Program Files\Common Files\VST3\` (cerrando el DAW antes).
5. En el DAW: *Find more plugins* / rescan.

> Los artifacts los puede descargar cualquiera con acceso al repo; hace falta
> estar logueado en GitHub.

## Compilar localmente (opcional)

Ver `GUIA_PARA_IA.md`: Visual Studio 2026 (v145) + CMake ≥ 3.22.
La primera ejecución descarga JUCE 8.0.6 por CMake (FetchContent).

## Estructura

- `Source/` — código del plugin (PluginProcessor, PluginEditor, RtaBank, presets…)
- `tests/` — pruebas de regresión
- `changelog/` — historial de cambios
- `FUNCIONES.md` — inventario funcional completo
- `GUIA_PARA_IA.md` — mapa del proyecto para quien lo retome

## Historial

- **0.43 (2026-12-25)** - Pestanas de visualizacion en la fila superior (de izq. a der.):
  **Meter** (barras L/R con PEAK, RMS, LUFS I y DR; barra de LUFS momentaneo),
  **Phase Scope** (rombo mid/side, correlacion y balance L-R), **VU Meter**
  (VU/PPM de L, R, M, S con referencia -18 dBFS), **Spectrum Analyzer** (por defecto)
  y **Spectrogram**. El modo oscuro (fondo #1f1e1e como la referencia, lineas de rejilla #4d4d4d y #484848) reemplaza
  al claro; ya no hay boton de cambio.
  - DR14 (Pleasurize): bloques de 3 s por canal; RMS del 20 % de bloques mas fuertes;
    pico = segundo pico mas alto; DR = 20*log10(pico/RMS), promedio de L y R.
    Se acumula desde que carga el plugin (se reinicia al preparar audio).
    Implementacion propia segun la descripcion publica; no comparada aun con la
    herramienta DR14 original ni con T-RackS (el manual no nombra su estandar).
  - Los medidores nuevos solo leen la entrada; el A/B del harness no cambio.
  - Espectrograma: el Hold por defecto estaba en "1s", y cualquier valor distinto de Off
    congelaba la imagen antes de dibujar nada (pantalla azul). Ahora el default es Off.
    Nota: el hold no respeta la duracion (1s, 10s, Infinite se comportan igual); pendiente.
- **0.42 (2026-12-25)** — La fila de MATCH (general, tono, loud, ancho, din) solo
  aparece cuando el boton **Delta** esta activado; con Delta apagado el grafico
  queda limpio.
- **0.41 (2026-12-16)** — Vista de gráfico por defecto: el plugin ahora abre en
  pantalla completa (solo el analizador); el botón de la esquina lo minimiza para
  ver las opciones de nuevo. Botón **×** para cerrar el cuadro "Crear preset"
  (además de Esc) y fix: "Crear preset" y "Cancelar" ahora se colocan en el pie
  del diálogo (quedaban sin posición y no se veían).
- **0.40 (2026-12-16)** — Constructor de presets por instrumentos: nuevo
  diálogo "Crear preset con instrumentos..." en el menú de presets con una
  fila por burbuja (instrumento + nivel dBFS + frecuencia en Hz/kHz, ej.
  "kick -10 50-54 Hz"), color por defecto del instrumento editable por
  fila (clic en el muestrito = paleta), y botón "Importar .txt..." que
  interpreta líneas con comentarios (#), unidades Hz/kHz, rangos con "-"
  o "a" y niveles "-10" o "-10 dB", y llena las filas para revisarlas
  antes de crear. Al crear, las burbujas se dibujan solas en el gráfico y
  se abre el diálogo normal de nombre/genre para guardarlo en la
  biblioteca. También desde el menú: "Importar preset desde .txt...".
- **0.39 (2026-12-16)** — Referencia: tocar para reproducir + menú del grafo:
  un clic en la onda, la regla de tiempo o la miniatura reproduce desde
  ese punto; la rueda del ratón cambia cualquier opción del menú del grafo
  sin desplegarlo (combos nativos + Hold ON/OFF); escucha (Mono/L/R/
  Estéreo/Side), transparencia de la referencia en el analizador
  (10–100 %) y las tres ganancias (A/B/Track) ahora viven en ese menú;
  se quitó el desplegable de compensación Reffrey de ahí (sigue en la
  barra lateral de la vista de referencia); los extremos del loop se
  agarran con tolerancia de 14 px también sobre la franja del cuerpo,
  con halo de resaltado más ancho.
- **0.38 (2026-12-16)** — Referencia: onda de la mezcla + compás real
  (Task47): botón "Onda: Ref/Mezcla/Ambas" que superpone la forma de onda
  de la mezcla (blanca) sobre la referencia (cian), capturada en la línea
  de tiempo de la referencia mientras ésta suena; la rejilla y las flechas
  del loop ahora usan el compás del DAW (time signature) en vez de asumir
  4/4; botón "Barra1" que reinicia el offset de sincronización; Shift+
  dígitos ya no activan solos de banda; Alt+arrastrar/clic crea cues sin
  cuantizar. El drop de archivos sobre la onda ya existía (verificado en
  JUCE: burbujea hasta el editor), igual que el ajuste fino por muestras.
- **0.37 (2026-12-16)** — Restyle del panel de referencia (Task47 Fase2):
  rejilla de compases cuando hay tempo (beats tenues + barras fuertes +
  numeración b1…, fallback a la rejilla en segundos), región de loop con
  relleno naranja translúcido + barra superior + banderitas más grandes y
  halo al hover de los bordes, etiqueta "arrastrar el cuerpo = mover"
  (con lectura de tiempos al mover), playhead con bandera de tiempo
  siempre visible, cues con brillo al pasar el mouse, guía punteada +
  burbuja de tiempo durante los arrastres y Shift+1..5 = saltar al cue.
  Solo pintura/hover/teclado: sin cambios de audio.
- **0.36 (2026-12-16)** — Panel de referencia más cómodo (Task47 Fase1):
  el arrastre por defecto desplaza la vista (como Metric AB) y
  Shift+arrastrar mueve la posición con seguimiento en vivo; un clic sin
  arrastrar salta (umbral4 px). Los bordes del loop se agarran a
  cualquier altura del plot (antes: franja de12 px) y arrastrar dentro
  del tramo en el carril mueve la región completa (antes: creaba otro
  loop). Teclado en la onda: flechas ±5 s (Shift ±30 s), Inicio/Fin =
  extremos. Los botones <, > mueven el loop de a compases (BPM pista →
  host →120; si no, la longitud del loop). Tooltips y cursores
  actualizados.
- **0.35 (2026-12-23)** — True peak más rápido: el interpolador de
  sobremuestreo (49 taps, ×4; ×2 a ≥96 kHz) ahora usa SIMD (SSE2) con
  pesos densos sin ramas y acumulación en float, y se salta el cálculo
  durante silencio digital exacto ya purgado. Mismo diseño de filtro y
  misma semántica de medición (máximos por canal); valores de TP
  verificados idénticos a0.34 en los tests.
- **0.34 (2026-12-23)** — Fix de rendimiento del integrated (LUFS
  global): se activa el histograma BS.1770 de libebur128 en los3 estados
  de medición. Antes integrated recorría una lista enlazada que crece sin
  límite con el tiempo de sesión (cada vez más lento); ahora usa1000 bins
  en tiempo constante. El valor integrated se redondea al bin del
  histograma (desviación típica ≤0,03 LU, método estándar de la
  librería). Momento, short-term, filtros K y true-peak sin cambios.
- **0.33 (2026-12-23)** — Rendimiento: los LUFS de momento (400 ms) y
  short-term (3 s) ahora se calculan en tiempo constante con sumas corridas
  de energía BS.1770 (mismo resultado verificado: valores de medición
  idénticos a0.32). CPU por bloque en el modo por defecto:226 →170 µs
  (−25%); en consulta por cada bloque (rate1):595 →204 µs (−66%). El
  integrated (histograma), los filtros K y el true-peak no se tocaron.
- **0.32 (2026-12-23)** — Fix de etiquetas de "Update rate": el cálculo
  usaba la *posición* del choice (0..5) en vez del valor real, así que las
  opciones hacían períodos {1,1,2,3,4,5} en vez de {1,2,4,8,16,32}
  ("2 bloques" era idéntico a "1 bloque"). Ahora `loudnessN = 1 << índice`
  = exactamente los períodos que dicen las etiquetas; el default sigue en
  "8 bloques (85 ms)" y realmente consulta cada 8. A/B: audio idéntico,
  solo cambian los atomics LUFS (período default 3→8). CPU default
  estimada ~281 → ~200 µs/bloque (medido en la entrega).
  Además: fix del canal **"Estéreo (potencia L/R)"** del analizador —
  `choose()` devolvía Mid (0.5·(L+R)) en el modo3 en vez de L, así que
  la etiqueta Estéreo mostraba Mono con señales antifase (main=L,
  second=R ya estaba bien en `fifoDataRight`). Los tests huérfanos
  `meter_stereo` (línea7) y `channel_spectrum_e2e` esperaban L ✓.

- **0.31 (2026-12-22)** — Switch visible + fix del pico. (1) El ajuste de
  cadencia LUFS ahora es un combo **"Update rate"** en la pestaña
  **Loudness** de la ventana de Ajustes (además del submenú del engranaje),
  con las mismas6 opciones y default "8 bloques (85 ms)". (2) Fix del bug
  preexistente desde v0.19: el envelope del pico se calculaba antes de que
  el loop de samples llenara `pk` (siempre veía `pk=0`, así que `meterPeak`
  decaía a −100). El bloque se movió para después del loop; `meterPeak` ahora
  muestra el pico real (la barra de pico y `meterPeakMax` usaban otro camino
  y no se tocaron). Prueba: `meter_stereo` (que fallaba) pasa.
- **0.30 (2026-12-22)** — Cadencia de queries LUFS configurable (ajuste
  "Actualización LUFS" en el menú del engranaje, junto a "Historial LUFS";
  default cada 8 bloques ≈ 85 ms): momentary/short-term/integrated se
  consultan a libebur128 cada N bloques y entre actualizaciones los valores
  se mantienen (zero-order hold). El audio no se toca: add_frames, true
  peak, RMS y barras siguen por bloque, y ningún consumidor de audio lee
  esos atomics (solo display/Match en el editor). Estudio de tolerancia:
  Match % error medio ≤ 0,07 % y momentary 0,57 dB de media a N=8.
  Resultado: ~541 → ~289 µs/bloque (−47 %; −61 % vs el original de 733),
  salida y arrays bit-idénticos (A/B con N=1 da el hash histórico; N=8 solo
  difiere en los atomics LUFS) y suite 13/13.
- **0.29 (2026-12-22)** — Fix del ping-pong de `fftChannel`: `syncConfigs`
  (rtaChannelMode) y `syncAnalyzerConfig` (analyzerChannelMode) usaban el
  mismo campo de snapshot (`snap.fftChannel`), así que con canales distintos
  cada bloque reconstruía ambos en ping-pong (rebuilds crecientes). El RTA
  ahora tiene su propio `snap.rtaChannel` y `fftChannel` es exclusivo del
  analyzer. Regresión cubierta por `tests/config_rebuild.cpp`
  (ConfigRebuildTest en la suite): pre-fix falla (+1/bloque), post-fix
  estable; audio sin cambios con los defaults. Suite 13/13.
- **0.28 (2026-12-22)** — Fase 1 del diagnóstico de CPU: se eliminaron las
  siete llamadas `.process()` del fan-out de medidores en `processBlock`
  (peakMeter, loudness, dr, phaseScope, vuPpm, analyzer, spectrogram). Un
  perfilado por muestreo (Fase 0) midió ~27% del callback para salidas sin
  lectores (0 usos de sus miembros/getters en Source/ y tests/): las barras
  vienen de la FIFO+popFFT, LUFS/TP/Match de los atomics de libebur128 y las
  referencias de su propio camino. Resultado: ~733 → ~541 µs por bloque
  (−26%) con salida, atomics y datos de barras idénticos bit-a-bit (hash
  A/B) y suite 12/12 en cada paso. La configuración barata de esos objetos
  se conserva por si aparece un consumidor.
- **0.27 (2026-12-22)** — Fix del sesgo de 3.01 dB en Dinámica: los dos
  acumuladores de RMS no usaban la misma normalización — `sq` de la mezcla
  acumulaba `(L²+R²)*0.5` (media) mientras `refSq` de la referencia
  acumulaba `L²+R²` (suma, √2 veces más). El pico sí era comparable, pero
  el RMS de B leía +3.01 dB de más y dejaba el crest de B 3.01 dB bajo:
  `matchPctFromDiff(3.01, 6.0) = 49.83 → 50`, así que `din` se clavaba en
  50 aunque la dinámica real coincidiera (diff ≈ 0 dB → debería marcar
  ≈100 y el Match ≈99%). `refSq` ahora acumula `*0.5`, misma convención
  que `sq`. Además la fila de match pasa a la sección delta (centrada
  sobre el lane), que es donde REFERENCE3 muestra su MATCH.
- **0.26 (2026-12-22)** — Match fiable + restyle delta estilo REFERENCE3:
  dos bugs en el Match %. (1) Al parar el DAW las bandas caian al piso y
  `inRms` llegaba a 0, asi que el promedio se calculaba sobre 2 dimensiones
  en vez de 4 y el Match saltaba de 87 a 49 con la misma cancion; ahora sin
 senal no se recalcula y se conservan los ultimos valores. (2) `ancho` y
  `din` se leian de un solo processBlock (11.6 ms): el ancho daba 0 o 100 y
  el crest 0-50% por azar; ahora ambos se publican con EMA de tau=1 s en
  `PluginProcessor`. UI: fila de match centrada arriba del grafico con cada
  sub-score en su hueco (antes una linea corrida en la esquina), sin las dos
  pildoras duplicadas del lane, y estilo REFERENCE3 (curva cian unica,
  banda neutra gris, chips de escala blancos, barras de zona azules sobre
  linea base blanca, fase mix cian / ref gris).
- **0.25 (2026-12-21)** — Display vivo tras Stop: al pulsar Stop en el DAW
  el analizador se congelaba en el ultimo frame (barras clavadas con picos
  fantasma) en lugar de decaer a la linea de piso. El DAW deja de llamar a
  `processBlock`, la FIFO nunca llega a `hop` y `popFFT` devolvia false, asi
  que el display no se volvia a repintar; no existia ningun mecanismo idle.
  Ahora `popFFT` sintetiza hops de silencio limitados a tiempo real (gracia
  de 150 ms para no pisar audio real) cuando la FIFO viene corta, de modo que
  la pelota de release existente lleve las barras al suelo. No toca
  `processBlock` (el invariante de transparencia sigue intacto) y el boton
  de congelar sigue funcionando.
- **0.24 (2026-12-21)** — Fix de Match LUFS: la ganancia de la mezcla
  (`mixGainDb`) solo se aplicaba a la salida de audio, mientras que la de la
  referencia (`refGainDb`) entraba ademas en el espectro y en el medidor; al
  usar "Match referencia a -14 LUFS" el audio quedaba igualado pero el
  grafico mostraba la mezcla ~5.5 dB por encima de la referencia (chips del
  delta) mientras el marcador A-B marcaba 0.0. Ahora `mixGainDb` entra
  tambien en el analisis de A (espectro, LUFS ebur128, peak/RMS/ancho),
  simetrico con `refTrim` en B, y dejo de re-aplicarse en la salida.
- **0.23 (2026-12-16)** — Panel de medicion (Master Scope, estilo
  REFERENCE3, sin branding) + fix de audio: pildora **MATCH** centrada
  arriba de la franja delta (reemplaza el texto de la esquina mientras hay
  delta activo), vista **"Barras por zona"** nueva en el menu Delta (Low
  20-320 / Mid 320-3k / High 3k-20k con el promedio mix-ref a 1 Hz, escala
  +/-6 y umbral +/-1 de alerta, actualizacion con gate FNV) mas fila
  **Fase** (correlacion mix y ref -1..+1 en dos pistas), controles +/- para
  elegir escala del delta +/-2/5/10/20 dB (defecto +/-5, radios en el menu,
  persistidos en ajustes de UI). Fix de audio: el lector de la referencia ya
  no aplica el filtro lineal de agudos (muestra exacta con el mismo sample
  rate, Catmull-Rom cuando los SR difieren) y el delta de LUFS / MATCH
  ahora comparan el integrado **en vivo** de la mezcla contra el integrado
  **en vivo** de la referencia (antes: vivo vs archivo completo), con la
  referencia midida por su propio ebur128.
- **0.22 (2026-12-16)** — Osciloscopio + Diagnostico de mezcla (estilo
  REFERENCE3, sin branding): opcion "Osciloscopio (mezcla / ref)" en el
  menu del engranaje que dibuja las ultimas muestras mono de la mezcla y de
  la referencia encima del grafico (ventana de 2048 samples escrita en el
  hilo de audio, repintado por firma FNV, off por defecto), y accion
  "Diagnostico de mezcla" que muestra lineas cortas con la diferencia
  medida contra la referencia activa: tono por bandas (40-160 / 160-2k /
  2k-16k Hz), loudness (LUFS), ancho (mid/side) y dinamica (crest), con la
  sugerencia de ajuste.
- **0.21 (2026-12-16)** — Match % + auto-loop (funciones estilo
  REFERENCE3): lectura **Match** en la esquina del gráfico con el % de
  coincidencia de tono (RMS de la diferencia por banda), loudness (LUFS
  integrado), ancho (mid/side) y dinámica (crest) contra la referencia,
  actualizada a 1 Hz; y **Loop: sección más fuerte** en el menú de
  referencia (envolvente RMS + ventana deslizante sobre el PCM en memoria,
  sin bloquear el hilo de audio).
- **0.20 (2026-12-16)** — CPU: idle-0 + ventana oculta + capa
  estática. El processBlock deja de alimentar la cola de análisis
  después de 2 s de silencio de entrada (el timer encuentra la cola
  vacía y no analiza ni repinta, al estilo REFERENCE3); el timer del
  editor y del panel se pausa mientras la ventana no está visible (FL
  oculta el editor al cerrar el wrapper); y el fondo del gráfico (barra,
  etiquetas, grilla y ticks) se dibuja una sola vez en una imagen y se
  reutiliza en cada repintado.
- **0.19 (2026-12-19)** — CPU (paquete1-4): el playhead de la referencia se
  dibuja en una capa propia (al moverse solo se repintan dos lineas finas, no
  toda la forma de onda); con la ventana minimizada se pausa el analisis del
  timer; el escaneo de la carpeta de presets corre solo al abrir un menu de
  presets (no cada 2.5 s); y processBlock recorre el buffer una sola vez
  (medicion + mezcla en el mismo ciclo, misma aritmetica = bits identicos).
- **0.18 (2026-12-19)** — FTZ/DAZ en los hilos de DSP (audio + análisis):
  activa flush-to-zero/denormals-are-zero al estilo lsp-dsp-lib; las colas de
  silencio dejan de caer en denormales (operaciones ~17× más lentas medidas);
  ningún valor mostrado llega a ese rango (piso de barras −200 dB vs
  subnormales < −758 dB) → lecturas y barras sin cambios.
- **0.17 (2026-12-19)** — CPU: repintado condicional — el gráfico se redibuja
  solo cuando cambian las series que dibuja (fallback de 500 ms) y la forma de
  onda de referencia solo cuando cambia el playhead/zoom/región/duración
  (antes: ambos se repintaban 30 veces por segundo incondicionalmente).
- **0.16 (2026-12-16)** — CPU: filterbank SSE2 (4 bandas en paralelo, misma
  aritmética = bits idénticos: 174.000 valores verificados vs la versión
  anterior) + repintado de la forma de onda solo cuando cambia algo.
- **0.15 (2026-12-19)** — Optimización de CPU (bit-exact: mismas lecturas
  y mismos píxeles): el bank de filtros RTA procesa banda por banda en
  vez de muestra por muestra (coeficientes en registros), los ajustes por
  tick se leen una sola vez en lugar de por hop, la tabla de tilt del
  camino FFT se memoriza, la agregación de bandas hace una sola pasada,
  y el escaneo de la carpeta de presets baja a cada 2.5 s.
- **0.14 (2026-12-19)** — Icono del botón Delta: el Δ de texto pasa a un
  triángulo vectorial bitono — mitad naranja (#e8a52e) y mitad azul
  (#5aa9e6) con corte vertical limpio — con los mismos colores de la
  curva delta y esquinas redondeadas.
- **0.13 (2026-12-19)** — Delta por bandas: la franja (y Solo delta) se
  divide en los rangos fijos 20–60 … 12k–20k Hz con líneas separadoras y,
  en cada rango, una celda con el promedio A-B en dB (mismo color que la
  curva: naranja si A es más fuerte, azul si lo es B), estilo panel de
  mastering de la referencia.
- **0.12 (2026-12-19)** — El switch A/B ahora toma todo el color del lado
  seleccionado (la mezcla para A, la referencia para B, con tus colores
  custom incluidos) y las letras se oscurecen o aclaran solas para que siempre
  se lean con buen contraste, con un separador fino en el medio. La
  normalizacion a -14 LUFS ahora es SOLO
  interna del delta: las barras del grafico siguen mostrando las mediciones
  reales y el delta ignora la diferencia de volumen entre A y B (el nivelador
  aplica a las dos canciones). Nueva marca chica "A-B +x.x dB" arriba a la derecha del area
  delta con la diferencia de loudness actual entre ambas canciones (naranja
  si A es mas fuerte, azul si B). El interruptor cambio de nombre a
  "Nivelar A/B a -14 LUFS (interno)".

- **0.11 (2026-12-18)** — Delta alineado: la lectura del delta se cambia
  entre Peaks y LUFS, y la ventana de medicion entre Instantaneo, Corto (1 s),
  Medio (3 s) y Largo (10 s) para suavizar el desfase temporal entre A y B
  (aparece en Ajustes > Delta). Normalizacion interna de las referencias a
  -14 LUFS (apagable en Ajustes > Delta) para que el delta compare equilibrio
  tonal y no diferencias de loudness entre archivos.

- **0.10 (2026-12-18)** — Menu de presets simplificado: sin el submenú
  "Canciones" y sin el prefijo "Género:" en las carpetas (cada género queda
  directo con sus canciones). Las canciones integradas se exportan ahora a
  las carpetas de género de la raíz de Presets, junto a las personales (el
  plugin las distingue por su marca interna y una migración mueve los
  archivos de la carpeta antigua "Canciones integradas"). Además, la línea
  guía de cada burbuja abarca solo el ancho de la burbuja (con un pequeño
  margen) y se dibuja exactamente en su borde superior, en vez de cruzar
  todo el gráfico.

- **0.9 (2026-12-18)** — Boton Delta (triangulo) al lado del A/B: clic
  activa o apaga la curva delta; clic derecho abre el menu para cambiar la
  vista (franja aparte / solo delta). Las letras del switch A/B se pintan
  con el color de su grafo: A con el color de la mezcla y B con el color de
  la referencia (custom incluido), en cualquier modo de analizador.

- **0.8 (2026-12-18)** — Nuevo apartado "Delta" en Ajustes (junto a VU, RTA,
  etc.): menu "Vista Delta" con Franja aparte (por defecto) y Solo delta, mas
  los toggles de Curva Delta y Promedio. La franja muestra la curva delta en su
  propia banda debajo del grafico; el modo solo delta oculta mezcla y
  referencia. Apartado "General" en Ajustes con Acerca de, Export PNG/CSV,
  Tabla de fingerprints, Historial LUFS y Estado de medicion. El boton del
  engranaje vuelve a abrir la ventana de Ajustes (menu como antes).

- **0.7 (2026-12-18)** — El boton del engranaje abre el menu completo con
  todas las funciones (Acerca de, Curva Delta, Promedio, Historial LUFS,
  Tabla de fingerprints, Exportar PNG/CSV, Version) mas una entrada
  "Ajustes de Ultimate Reference" que abre la ventana flotante de ajustes.
  Antes el menu solo aparecia en hosts sin ventana y las funciones eran
  inalcanzables.

- **0.6 (2026-12-18)** — La ventana de Ajustes muestra la version en el titulo
  (v0.6) para confirmar que build esta cargado; la version tambien sigue en la
  ultima entrada del menu del engranaje y en la caja "Acerca de".

- **0.5 (2026-12-18)** — Suite de tests automatizada con baseline: los 12 tests
  se comparan contra un valor esperado y el runner levanta su propia ventana de
  prueba (Xvfb + window manager) para que el diálogo de presets corra igual que
  en el DAW. Rendimiento: las curvas del espectro reutilizan buffers internos en
  vez de asignar memoria en cada cuadro, con la misma imagen en pantalla.

- **0.4 (2026-12-16)** — Tabla de fingerprints por ranura (crest, ancho estéreo,
  correlación L/R, pico y LUFS integrado) en el menú del engranaje. Historial de
  LUFS de corto plazo (10 min, muestreo por segundo) en un panel del gráfico.
- **0.3 (2026-12-16)** — Curva Delta (A-B) en el gráfico (naranja = mezcla arriba,
  azul = abajo, 0 dB al centro). Promedio de slots: la curva B pasa a ser la media
  de las referencias cargadas. Columna "EQ" en la tabla por bandas con la
  corrección sugerida por rango (+/-6 dB máximo).
- **0.2 (2026-12-16)** — Pincel en la esquina derecha del gráfico (cede el lugar a la
  vista por bandas). Al escuchar A la mezcla se dibuja sobre la referencia y al
  escuchar B al revés. Menú de Configuración: caja "Acerca de" y exportar PNG/CSV
  del análisis. Atajos Alt+1..8 para cargar slots de referencia. Tests:
  ConfigDump actualizado y MeteringReference salta si falta el plugin externo.
- **0.1 (2026-12-17)** — Versión visible en Configuración (al final del menú).
  Perfil Logic con el mismo motor y respuesta que T-Racks (solo cambian colores
  y números del eje X). Pincel: icono nuevo, ubicado sobre el gráfico, menú
  anclado al cursor, líneas rectas por defecto, y undo/redo ahora también
  afecta a los trazos. Línea guía horizontal en las burbujas. Repintado
  parcial del editor (la barra superior y el panel inferior ya no se repintan
  con cada dato nuevo) + optimizaciones del hilo de audio.
- **V0.03 (2026-12-16)** — Optimización de CPU: motor RTA (`RtaBank`) 2–4×
  más rápido con salida prácticamente idéntica (niveles bit a bit; picos con
  desvío máximo < 0.00001 dB), eliminando los `log10` por banda por muestra.
  El tick del editor solo repinta cuando llegan datos nuevos o cambia el
  estado del display.
- **V0.02 (2026-12-17)** — Renombrado completo a *Ultimate Reference*
  (PRODUCT_NAME, BUNDLE_ID, PLUGIN_CODE `UlRf`, textos de UI). Migración
  automática de presets desde `%APPDATA%\SpectrumCompare` y compatibilidad con
  sesiones antiguas. Detalle: `changelog/RENOMBRE_ULTIMATE_REFERENCE.txt`.
