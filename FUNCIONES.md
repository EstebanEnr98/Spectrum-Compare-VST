# Ultimate Reference — Inventario funcional (0.9.0)

Documento pensado para entregar a una IA o a un colaborador nuevo. Describe **qué hace el plugin**, no la estética. Para el detalle de implementación, ver `REVERSE.md` y el código fuente.

---

## 1. Qué es

Analyzer/referencing VST3 de análisis espectral y comparación A/B contra pistas de referencia, al estilo ADPTR Metric AB. Mide la mezcla del DAW en tiempo real y permite compararla con una o varias referencias cargadas, con el mismo motor RTA y opciones de nivelado, sincronización y navegación por cues/loops.

---

## 2. Análisis espectral de la mezcla

- **RTA de bandas fraccionales de octava** (motor `RtaBank`): rejilla anclada a 20 kHz, filtros Butterworth prewarped, ataque/release por banda y peak hold.
- **Resoluciones**: 3, 6 y 12 filtros por octava; bandas Normal, 255 bandas, 1/6, 1/3, 1/12 de octava y 1/6 suave (exponencial).
- **Modos de detección (timings tipo TDR Prism)**: RMS Fast (100 ms), RMS Default (300 ms), RMS Gentle (600 ms), RMS Slow (1 s), RMS Infinite (media de potencia acumulada) y Peak. `Peak + RMS` combina barras de pico con la curva RMS rápida.
- **RMS solo / Peak solo**: los modos RMS no dibujan barras de pico (solo curva/relleno RMS); el modo Peak dibuja solo el detector de pico. `Peak + RMS` muestra ambos.
- **Curva RMS**: en los modos RMS se dibuja la curva suavizada; la referencia usa exactamente el mismo suavizado y timing para comparar A y B 1:1.
- **Estilos de trazado (tipo TDR Prism)**: `Barras`, `Línea`, `Fill`, `Half Fill` y `XRay`. `Fill` rellena el área bajo la curva con degradado; `Half Fill` y `XRay` reducen la opacidad para no tapar los datos. Se aplican a mezcla y referencia.
- **Suavizado espectral (tipo TDR Prism)**: `Sin suavizado`, `1 octava`, `1/3`, `1/6`, `1/12 de octava` y `Humano (ERB)`. Humano usa un kernel de filtro auditivo ERB en lugar de un ancho fraccional fijo. Es solo de presentación: no altera la medición ni la tabla de bandas.
- **Curva/barras** con relleno degradado, pico sostenido (hold) configurable: Apagado, 1 s, 2 s, 3 s, 10 s, Infinito.
- **Escala vertical**: rango 40/50/60/80/90/100/130 dB y ancla superior +10/+5/0/−5 dB.
- **Tilt** espectral: 0, +3, +4.5, +6, +9 dB/oct.
- **Perfiles visuales**: Logic / T-Racks y ejes Logic / T-RackS.
- **Zoom horizontal**: completo (16 Hz–22 kHz), graves 16–250 Hz, graves 16–500 Hz.
- **Altura del gráfico** ajustable (97 %–103 %).
- **Canales**: Mono (L+R)/2, L, R, Estéreo (potencia L/R), Side (L−R)/2.
- **Freeze** de la captura y **hold/infinito**.
- **Inspector** de puntos: lectura de frecuencia y nivel al pasar el cursor.
- **Etiquetas/estado** de medición y diagnóstico de callback.

---

## 3. Comparación con referencias (A/B)

- **Slots de referencia múltiples** (8 ranuras tipo BluPrint) con selector, cargar/reemplazar/quitar y nombre por slot.
- **A/B exclusivo**: `A` = mezcla, `B` = referencia. Botón `A: mezcla` / `B: referencia`.
- **Enlace de gráficos** (icono de cadena junto al A/B):
  - **Activo**: superpone la curva de mezcla (A) y la de referencia (B).
  - **Apagado**: dibuja solo la curva seleccionada (A o B).
- **A+B simultáneo** (overlap) con ganancia propia y faders separados de stream A y B.
- **Track Gain** y **Mix A+B al 50 %**.
- **Color de la referencia configurable**: clic derecho en el enlace de gráficos o en el propio gráfico abre un menú para elegir el color de la curva B (ya no está forzada al naranja). El color se guarda en el estado.
- **Zoom horizontal del gráfico**: rueda del ratón sobre el plot (factor 0.82/1.22 por paso); `Ctrl` + rueda restablece el zoom completo. El eje de frecuencias se recalcula de forma logarítmica alrededor del puntero y el desplazamiento está acotado al rango audible: **20 Hz - 20 kHz**. Las burbujas cuyo ancho en octavas queda completamente fuera de la ventana visible se ocultan (no se apilan en el borde) y dejan de ser clicables hasta volver a esa zona.
- **Paneo lateral del zoom**: se puede arrastrar sobre la zona vacía del gráfico para desplazar la vista sin hacer zoom out primero (un clic sin arrastre sigue inspeccionando). También con `Shift` + rueda o con la rueda horizontal del trackpad. El arrastre conserva el ancho del zoom y no permite salir de 20 Hz – 20 kHz.
- **Referencia con el mismo motor RTA** que la mezcla: misma rejilla de bandas, mismo ataque/release, mismos colores de análisis. No se toca el motor FFT ni los visuales del analizador.
- La referencia usa el mismo estilo de trazado, detección y suavizado que la mezcla (barras, línea, fill, half fill o x-ray), para que A y B se comparen 1:1.

---

## 4. Panel de referencia (workspace tipo Metric AB)

- **Waveform** con zoom y navegación.
- **Región/tramo de trabajo** marcado sobre la referencia (inicio/fin).
- **Cues**: hasta 5 cues fijos, marcar/mover al playhead, cue anterior/siguiente, eliminar seleccionado, eliminar todos.
- **Loops por cue**: loop desde cue, marcar inicio/fin, quitar, activar/desactivar, reset a pista completa, reducir a la mitad, duplicar, mover atrás/adelante.
- **Modos de reproducción**: Manual, Latch, Cue, Sync. El modo Sync sigue el transporte del DAW.
- **Offset de sync** y **finura de muestras** (sample trim) para alinear transitorios.
- **Pausa del DAW** pausa la reproducción de la referencia.
- **Faders**: A (mezcla), B (referencia), Track Gain, Mix A+B.
- **Match de nivel**:
  - Referencia → A, mezcla → B, ambos al más bajo, referencia a −14 LUFS.
  - Match de todas las pistas → A / B / más bajo.
  - **Match LUFS**: usa el **LUFS Integrated de la zona marcada** de la referencia; si no hay zona marcada, usa el archivo completo.
- **Carga de referencia** desde el botón principal, slots y menú contextual.
- **FLAC y otros formatos**: el selector acepta WAV, AIFF/AIFC, MP3, FLAC, M4A y OGG (siempre que el decodificador de JUCE esté disponible).
- **Arrastrar y soltar**: se pueden arrastrar uno o varios archivos de audio desde el explorador a la ranura bajo el cursor, o al editor para ocupar las primeras ranuras libres.
- **Cues cuantizados al beat**: cada cue se ajusta al pulso más cercano usando el BPM de la referencia, el tempo del DAW o 120 BPM como respaldo. El BPM se edita en el panel de referencia.
- **Clic en el waveform**: hace seek a la posición exacta clicada; ya no salta al cue más cercano. Los chips de cue conservan su comportamiento de selección/arrastre.

---

## 4.1 Vista por bandas (mezcla vs referencia vs delta)

- **Apagada por defecto**. Se activa desde el menú de ajustes (engranaje) o desde el menú de referencias. Ya no hay botón dedicado en el panel frontal.
- Superpone una tabla sobre el gráfico con **10 rangos fijos**: 20–60, 60–120, 120–250, 250–500, 500–1k, 1k–2k, 2k–4k, 4k–8k, 8k–12k y 12k–20k Hz.
- Cada fila muestra **A (mezcla)**, **B (referencia)** y **Δ = A − B** en dB, promediados en potencia dentro del rango. Ejemplo: `250–500 Hz   A −12.3   B −15.1   Δ +2.8`.
- El delta se colorea (naranja si la mezcla está por encima, azul si está por debajo).
- Si una cara está en silencio o no suena (por debajo de −100 dB), su columna y el delta muestran `—` en vez de un valor falso contra el ruido de fondo.
- Funciona sin referencia cargada: la mezcla A se sigue mostrando y B/Δ aparecen como `—`. El estado se guarda en `uiSettings` como `bandViewEnabled`.

## 4.2 Solo / audición por banda

- **Desactivado por defecto**. Se activa con las teclas `1`–`9` y `0` (la tecla `0` es la décima banda) cuando el editor del plugin tiene el foco; `Esc` lo desactiva. No hay botones ni menús dedicados.
- **Modo aislar**: filtra la salida con un paso-banda (dos biquads por canal) y deja oír solo esa banda, respetando el routing A/B.
- El procesador conserva internamente el modo diferencia (`mezcla filtrada − referencia filtrada`), pero la interfaz ya no lo expone: el atajo de teclado siempre aísla.
- Rangos: los mismos 10 del apartado 4.1, en orden: `1` 20–60, `2` 60–120, `3` 120–250, `4` 250–500, `5` 500–1k, `6` 1k–2k, `7` 2k–4k, `8` 4k–8k, `9` 8k–12k y `0` 12k–20k Hz. El filtrado se aplica **después** del FIFO de análisis: el analizador sigue midiendo la señal sin filtrar.
- El estado sobrevive al cierre: se persiste como `bandAuditionMode` + `bandAuditionIndex` y se restaura al abrir el editor.
- **El gráfico solo muestra la banda aislada**: con un solo por banda activo, las barras, el peak hold, las trazas de línea/relleno y el overlay de referencia de las bandas fuera del rango se ocultan o se atenúan hasta el suelo, y la tabla A/B/Δ marca `—` en las bandas no escuchadas. El análisis interno y el audio de otras bandas no cambian; solo se ajusta la representación para que coincida con lo que suena.

## 4.3 Compensación de latencia

- Acciones en el menú de referencias → "Sync y modo de reproducción":
  - **Compensar latencia (auto)**: correlación cruzada entre los buffers circulares de mezcla y referencia (ventana 4096 muestras, búsqueda ±1024). Si la correlación normalizada es ≥ 0.35 aplica el desfase como *sample offset*; si es menor, informa y deja el offset manual intacto.
  - **Latencia a 0**: devuelve el *sample offset* a cero.
- Sirve para alinear transitorios entre mezcla y referencia antes de comparar curvas.

## 4.4 Fingerprints de referencia

- Se calculan una sola vez al cargar cada referencia y se cachean:
  - **LUFS Integrated** del archivo completo.
  - **Peak** (muestra) en dBFS.
  - **RMS / nivel** en dBFS.
  - **Crest factor** = peak − RMS.
  - **Stereo width** mid/side en % (0–100).
  - **Correlación L/R** (−1…+1).
  - **Centro espectral** derivado de la curva espectral media (512 bins).
  - **Duración**.
- El menú de referencias muestra el fingerprint completo en un diálogo.
- El fingerprint se guarda en el estado del plugin y en los sets de referencias, de modo que un set puede describir sus pistas sin volver a cargar el audio.

## 4.5 Sets de referencias (presets de sets)

- Menú de referencias → **"Sets de referencias"**:
  - **Guardar set actual...**: guarda un XML con todas las referencias cargadas (rutas, región, cues, loops, ganancia y fingerprint).
  - **Abrir carpeta de sets**: abre `%APPDATA%\UltimateReference\ReferenceSets`.
  - Los sets guardados aparecen listados y se cargan con un clic; al cargar se reemplazan las referencias actuales y se restauran cues, loops, región, ganancia y fingerprint.
- Formato: árbol `References` con nodos `Reference`; es el mismo que usa la persistencia del proyecto.

---

## 5. Medidores

- **Peak / RMS** de entrada con escala y ancla.
- **LUFS**: Momentary, Short-term e Integrated (BS.1770 gated).
- **True Peak**.
- **Dynamic Range** (DR = peak − RMS).
- **Fase / correlación** (PhaseScope).
- **Stereo width** (basada en mid/side).
- **VU/PPM**.
- **Espectrograma**.
- Reset de picos y lecturas atómicas sin bloqueo.

---

## 6. Presets

- **Presets de canción/burbujas** incorporados (p. ej. “Relativo al más alto”, “Peak Level”) con marcas por género/elemento.
- **Adaptación de referencias Reffrey → Ultimate Reference**: las capturas originales de reffrey.com usan un analizador de pendiente visual tipo SPAN (≈4,5 dB/oct; confirmado en el manual de SPAN como valor por defecto). Para que las referencias no se vean tan bajas en el RTA de Ultimate Reference sin tocar el analizador, las marcas se proyectan solo al dibujarlas: `delta(f) = slope · log2(f / 1 kHz)` usando el centro geométrico de la banda (`sqrt(low·high)`). En “Relativo al más alto” el conjunto se renormaliza después para que la marca más alta siga cayendo en el ancla relativa elegida (por defecto −10 dBFS), conservando las diferencias entre instrumentos a igual frecuencia; en “Peak Level” y rangos agregados se aplica solo la compensación frecuencial; en Stems (escala no especificada) se aplica la misma regla como aproximación reversible. Control **Refs Reffrey**: `Refs originales` (comportamiento histórico exacto), `Comp. 3 dB/oct`, `Comp. 4,5 dB/oct` (por defecto) y `Comp. 6 dB/oct`; accesible en el panel normal, en la fila de controles del panel desplegable de graph view, en el menú de ajustes y en el submenú “Refs Reffrey (adaptación)” del menú contextual del gráfico. Los valores originales transcritos se conservan intactos en `PresetData.h`, en los archivos `.scpreset` integrados (`referenceSource="Reffrey"`, `anchorHz="1000"`, `reffreySuggestedCompensationDbPerOct="4.5"`, `reffreyAdaptDefault`) y en la memoria; la adaptación no modifica la medición, el audio ni los valores de las burbujas. El porcentaje exacto de Reffrey no está verificado: es una compensación configurable y documentada, no una calibración.
- **Canciones integradas agrupadas por género**: el submenú `Canciones` muestra una carpeta por género y cada canción lleva su género entre corchetes. El género se puede editar manualmente desde el diálogo de la canción y queda guardado (`songGenre<N>`). Además, cada canción integrada se exporta automáticamente como archivo `.scpreset` en `Presets\Canciones integradas\<Género>\<Canción>.scpreset` (con sus marcas como burbujas) para poder verlas, copiarlas o moverlas desde el Explorador; mover una de esas canciones a otra carpeta de género actualiza su género en el plugin y el archivo se mueve también al editar el género desde el diálogo.
- **Biblioteca de presets en carpeta local**: `%APPDATA%\UltimateReference\Presets\`:
  - Un archivo `.scpreset` (XML) por preset dentro de una subcarpeta por género: `Presets\<Género>\<Preset>.scpreset` para los presets personales y `Presets\Canciones integradas\<Género>\<Canción>.scpreset` para las canciones integradas. El género se deduce de la carpeta que contiene el archivo; mover el archivo a otra carpeta de género con el Explorador recategoriza el preset automáticamente. El plugin vigila la carpeta (~1 s) y también la resincroniza al abrir el desplegable, el menú `...`, guardar, marcar favorito o navegar con `<`/`>`, conservando el preset seleccionado por nombre aunque cambien los índices.
  - El menú `...` incluye **Abrir carpeta de presets (todos)** (abre la raíz `Presets` con los personales y `Canciones integradas`) y **Abrir carpeta de canciones integradas** para abrir directamente esa subcarpeta desde el plugin.
  - Los archivos sin carpeta de género (directamente en `Presets\`) se catalogan como `Sin genero`. El flag de favorito, el artista y el contenido viajan dentro del archivo; renombrar o mover el archivo no los pierde. La carpeta reservada `Canciones integradas` no se mezcla con los presets personales.
  - La biblioteca antigua `%APPDATA%\UltimateReference\UserPresets.xml` se migra una sola vez a la carpeta `Presets\` al arrancar (se conserva el XML antiguo intacto como respaldo y se escribe `.migrated_from_xml` para no reimportarlo).
  - Crear con **Song (nombre)**, **Artist** y **Genre**; el preset se archiva en la carpeta de su género.
  - Carpetas por género en el desplegable (`PresetComboBox`), con cabeceras de sección (**Mis presets**, **Canciones integradas**, **Espacio de trabajo**) y submenús **Favoritos** y **Canciones**, bajo el estilo oscuro/ámbar compartido (`ScMenuLookAndFeel`).
  - Editar Song/Artist/Genre (sirve para corregir un género mal asignado; mueve el archivo a la carpeta del nuevo género), sobrescribir y renombrar.
  - **Guardado rápido**: botón de disquete junto al selector. Si hay un preset personal seleccionado lo sobrescribe directamente; si no, abre el diálogo de crear preset. La sobrescritura pasa por `overwriteSelectedPreset()`, que refresca la biblioteca conservando el id seleccionado y el modo Edit, por lo que se puede repetir tantas veces como se quiera (corregido el bloqueo tras la primera sobrescritura). El menú `...` mantiene **Sobrescribir preset personal** con confirmación y sigue exigiendo Edit.
  - **Favoritos** con estrella/corazón: botón junto al selector y `★` en el nombre y en el desplegable.
  - El desplegable se puede reabrir tras elegir un preset (el menú libera el estado del `ComboBox`).
  - Guarda burbujas + `bubbleGain`, `genre`, `element`, `anchor`, `baseSong` y `reffreyAdapt` (elección de adaptación Reffrey; si falta en un preset antiguo se conserva la elección global actual). Cada burbuja guarda además su propio `element`, con migración automática (se infiere del nombre) para presets antiguos.
- **Modo Edit**: botón `Edit` que desbloquea la modificación de presets personales guardados. Sin Edit activo, un preset guardado es de solo lectura: no se pueden añadir/mover/borrar/redimensionar burbujas, ni cambiar metadatos, ni sobrescribir/renombrar. Los presets integrados y los favoritos siguen editables. El estado se persiste en `presetEditMode`.
- **Burbujas**: añadir, mover, redimensionar, borrar; Undo/Redo; Limpiar; Reset. Las burbujas del workspace se ocultan mientras hay una canción integrada seleccionada (solo se muestran sus marcas de referencia) y reaparecen en **Sin preset** o en presets personales; no se borran al cambiar de preset.
- Navegación `<` / `>` y menú `...` de acciones.

---

## 7. Burbujas / marcas objetivo

- **Burbujas por género/elemento** con frecuencia y nivel objetivo. Cada burbuja guarda su `element` (agrupación/instrumento) además de su nombre visible: varios marcadores del mismo elemento (p. ej. grave, medio y agudo de un kick) se editan y comparan juntos.
- **Workspace por elemento**: el selector de instrumentos abre un menú agrupado por secciones (**Vista**, **Batería y percusión**, **Graves y bajos**, **Voces y sintetizadores**, **Armónicos y otros**) con el mismo estilo oscuro/ámbar. **Todos** (id 100) limpia el filtro y muestra todas las burbujas; al elegir un instrumento (p. ej. `Kick`) el gráfico oculta las burbujas de los demás elementos y las nuevas se crean con ese elemento, de modo que se pueden acumular varias sin mezclar instrumentos. Con **Todos** activo, las burbujas nuevas mantienen el elemento por defecto `Sub` (no se llaman “Todos”). Los ids originales 1–22 del combo se conservan para no romper sesiones guardadas.
- **Submenú “Burbujas visibles”** en el menú de acciones del preset y en el menú contextual del gráfico: muestra todas las burbujas y marcas del preset (por defecto) o solo las de un elemento, con el número de marcadores de cada uno. Al cambiar de preset se vuelve a “Todas”.
- **Doble clic en cualquier parte del gráfico** crea una burbuja nueva en ese punto (ya no hace falta acertar en el cuerpo de la barra).
- Comparación visual contra la curva de la mezcla.
- **Nombre editable** (doble clic) y **ancho en octavas** ajustable (rueda del ratón o diálogo), para sonidos que ocupan más rango frecuencial.
- **Redimensionado por bordes**: al pasar el ratón sobre una burbuja editable (con Edit activo y sin canción integrada) aparecen cuatro asas ámbar en los bordes izquierdo/derecho (ancho, en octavas, límite 0,05–4) y superior/inferior (alto, en dB, límite 1–60). Arrastrar un asa mantiene el centro fijo y el borde sigue al puntero; la rueda del ratón sobre la burbuja sigue ajustando el ancho en pasos de 0,1 octavas. El alto se guarda como `heightDb` (0 = altura fija histórica de 34 px para presets antiguos).
- **Color estable por instrumento**, derivado del nombre (`kick`, `sub`, `bajo`, `voz`, etc.); cada tipo recibe un color distinto y lo conserva entre sesiones y proyectos. Una burbuja puede llevar además un **color propio** elegido en el diálogo (0 = automático por instrumento).
- **Burbujas translúcidas**: relleno al ~52 % de opacidad y borde al ~78 %, para no tapar la curva.
- **Instrumentos disponibles** en el selector: Kick, Clap, Hat, Snare, FX, Cymbal, Percussion - High, Percussion - Low, Bass, Lead Synth, Pad, Piano / Keys, Guitar - Lead, Guitar - Rhythm, Vocals y otros de la lista.
- Edición por arrastre, inspección y borrado.
- Historial de undo/redo.
- **Pincel de anotaciones** (icono de pincel siempre visible sobre la esquina superior izquierda del gráfico, fuera del engranaje): activa el dibujo libre sobre el gráfico para marcar formas que no encajan en una burbuja. Con el pincel activo, arrastrar dibuja a mano alzada; `Shift`+arrastrar (o el modo “Líneas rectas” del menú) traza una línea. El clic derecho sobre el icono abre el menú del pincel: trazo libre / líneas rectas, color (ámbar, blanco, cian, verde, magenta, rojo), deshacer último trazo y borrar todos. Atajo `B` para activar/desactivar y `Esc` para salir. Los trazos se guardan con el preset y la sesión y permanecen alineados al hacer zoom o paneo.

---

## 8. Interfaz y ventanas

- **Vista normal** y **vista solo gráfico** (graph-only) con toggle.
- **Panel colapsable en graph view**: una flecha pequeña (▲ oculto / ▼ visible) despliega u oculta un panel de 118 px con controles rápidos: primera fila horizontal **estilo de trazado** (Barras/Línea/Fill/Half Fill/XRay), **modo** (RMS Slow/Default/Fast/Gentle/Infinite, Peak, Peak + RMS), **tiempo de hold** y botón **Hold ON/OFF**; segunda fila **Cantidad de barras**, **Suavizado** y **Refs Reffrey** (adaptación de referencias); tercera fila las **referencias**. El botón de hold enciende/apaga el peak hold recordando el último tiempo elegido. A/B y el enlace permanecen siempre visibles. El estado se guarda en `graphMenuExpanded`.
- **Menús de instrumentos y presets**: `ScMenuLookAndFeel` (LookAndFeel_V4 propio) pinta los popups con fondo oscuro redondeado, resaltado ámbar, ítems de 28 px, cabeceras de sección y flechas de submenú.
- **Fullscreen** y cierre con ESC.
- **Panel de ajustes** (ventana) con perfiles y estado de medición.
- **Ventana de referencia** independiente y **selector de rango** al cargar.
- **Barra de estado** y tooltips.

---

## 9. Persistencia

El estado del plugin (proyecto/DAW) guarda:

- Parámetros APVTS.
- Ajustes de UI (`UiSettings`).
- Preset de burbujas, con nombre, frecuencia, nivel y `widthOct` (ancho en octavas) por burbuja.
- Biblioteca de usuario: carpeta local `Presets\<Género>\*.scpreset` (un `UserPreset` XML por archivo con `name`, `artist`, `favorite`, `order` y `PresetContent`; `genre` se toma de la carpeta). Migración automática desde el antiguo `UserPresets.xml`.
- Una entrada `Reference` por slot ocupado con: `slot`, `path`, `regionStart`, `regionEnd`, `gainDb`, `activeLoopPoint`, `loopPoints` (JSON), `cues` (JSON), `selectedCue`, `playbackMode` y `bpm` (tempo usado para cuantizar cues).
- Fingerprint por referencia: `crestDb`, `stereoWidth`, `correlation`, `peakDb` y `spectrum` (512 valores dB de la curva espectral media).
- Referencia activa y slot activo.
- Ajustes de UI nuevos: `graphLinkEnabled`, `bandViewEnabled`, `bandAuditionMode`, `bandAuditionIndex`, `style` (estilo de trazado), `smoothing` (suavizado espectral), `refGraphColour` (color de la referencia), `graphMenuExpanded` (panel de graph view) y `presetEditMode` (modo Edit).
- Burbujas: `colour` por burbuja (0 = automático), `element` (agrupación/instrumento) además de nombre, frecuencia, nivel, `widthOct` y `heightDb` (alto en dB; ausente/0 en presets antiguos = 34 px).
- Pincel: cada trazo es un nodo `Stroke` dentro del árbol `Preset`, con `colour`, `width` y `points` (pares frecuencia/Hz-nivel dB separados por `;`). Comparte árbol con las burbujas pero se guarda por separado, de modo que guardar burbujas no borra los trazos ni al revés.
- Canciones integradas: género editable en `songGenre<N>`; sus `.scpreset` exportados llevan `referenceSource="Reffrey"`, `anchorHz`, `reffreySuggestedCompensationDbPerOct` y `reffreyAdaptDefault` en `PresetContent`, además de un nodo `Bubble` por marca con el `db` original.
- Ajuste de UI `presetReffreyAdapt` (id del combo Refs Reffrey; 1 original, 2 = 3 dB/oct, 3 = 4,5 dB/oct por defecto, 4 = 6 dB/oct). Se guarda también como `reffreyAdapt` dentro de `PresetContent` de los presets personales nuevos; los presets antiguos sin esa clave no pisan el ajuste global.

> Los slots vacíos no se serializan; el hueco se conserva por índice al cargar.
> Los sets de referencias reutilizan este mismo árbol `References` y viven en `%APPDATA%\UltimateReference\ReferenceSets`.

---

## 10. Compatibilidad / build

- VST3 (JUCE 8), Windows x64.
- Versión actual: **0.9.0**.
- Tests: `SpectrumPresetFeatures`, `SpectrumRtaResponse`, `SpectrumAnalyzerMeasure`, `SpectrumReferenceEdit`, `SpectrumReferenceLive` (ejecutar desde la raíz del proyecto, necesita `tests/reference_live.wav`), `ToneCalibrationTest`, `TiltConventionTest`, `SpectrumPeakHoldTest`, `TestFFTDirect`, `TestConfigDump`.

---

## 11. Archivos recomendados para que una IA entienda las funciones

Orden de prioridad (de más a menos útil para “funciones”, no estética):

1. **`FUNCIONES.md`** (este documento): panorama funcional completo.
2. **`Source/PluginProcessor.h`**: API y estado — referencias, cues, LUFS, `audition`, offsets, medidores, RTA, fingerprints, solo por banda, latencia y serialización de sets.
3. **`Source/ReferencePanel.h`**: clases del panel de referencia, waveform, cues, botones, sets de referencias y callbacks.
4. **`Source/PluginEditor.h`**: controles, combos, A/B, enlace de gráficos, vista por bandas, presets, ventanas.
5. **`REVERSE.md`**: apéndices Metric AB y evolución 0.7.0–0.8.0 (decisiones y comportamiento observado).
6. Opcional, para implementación: `Source/PluginProcessor.cpp`, `Source/PluginEditor.cpp`, `Source/ReferencePanel.cpp`, `Source/RtaBank.h`, `Source/RtaBank.cpp`, `Source/Biquad.h`.

Con esos seis primeros archivos una IA puede describir todas las funciones sin necesidad de leer los `.cpp` grandes.
