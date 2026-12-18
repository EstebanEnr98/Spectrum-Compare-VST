GUIA PARA UNA IA QUE VA A MODIFICAR ESTE PROYECTO
==================================================
Ultimate Reference 0.9.0 (renombrado desde Spectrum Compare) - plugin VST3
de analisis espectral y comparacion A/B (Windows, JUCE 8.0.6, C++17). Este documento es un mapa rapido; la fuente de
verdad son el codigo y los documentos que se citan.

1. Que es el plugin
-------------------
Analizador de espectro (RTA por defecto) con comparacion A/B contra
referencias, medidores (RMS, LUFS, true-peak, DR), vista por bandas, solo por
banda, fingerprints y sets, burbujas/marcas objetivo con presets por genero y
canciones integradas, y una biblioteca de presets en carpeta local.

2. Por donde empezar a leer
---------------------------
- FUNCIONES.md ........... que hace el plugin, seccion por seccion.
- ESTADO_ANALISIS.md ..... decisiones, evidencias y artefactos por tanda;
                            incluye la adaptacion Reffrey y los hashes.
- REVERSE.md ............. ingenieria inversa del Metering v6 de T-RackS
                            (medicion objetivo).
- CLONE_SPEC.md .......... especificacion de build derivada de REVERSE.md
                            (confirmado / estandar / inferido).
- changelog\ ............. historia de cambios por tanda.
- docs\ .................. capturas del plugin y (en docs\referencia-ik\)
                            capturas del Metering original.

3. Mapa del codigo
------------------
- Source\PluginProcessor.* .... DSP, busses, parametros, estado, latencia.
- Source\PluginEditor.* ....... toda la UI: grafico, menus, presets, burbujas,
                                panel desplegable, guardado rapido, etc.
- Source\ImportedRta\RtaBank.*  banco RTA (filtros Butterworth de 4o orden).
- Source\PresetData.h ......... valores originales de las 20 canciones
                                integradas (referencias de Reffrey).
- Source\SongPresets.h ........ copia usada por el editor.
- Source\CustomPresets.h ...... biblioteca local %APPDATA%\UltimateReference\
                                Presets\<Genero>\<Preset>.scpreset.
                                (antes SpectrumCompare; DataDirs.h migra la
                                carpeta vieja en el primer uso)
- tests\ ...................... pruebas de regresion (ver punto 6).

RtaBank (opt. CPU, 2026-12-16)
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
Band::peakS guarda el peak-hold en dominio lineal (nivel + 1e-9) y
process() convierte a dB una sola vez por banda al final del hop en lugar
de un log10 por banda por muestra. Verificado por harness diferencial:
niveles bit-identicos a la version anterior; picos con desvio maximo
< 0.00001 dB. El atajo mono (left == right con estados de canales
identicos) procesa un solo canal y sincroniza bqR <- bqL una vez por hop,
manteniendo la equivalencia exacta con el camino estereo. El tick del
editor solo llama repaint() cuando llegaron hops nuevos o se reseteo el
display (transporte parado: el tick es casi gratis).

4. Reglas del proyecto (importante)
-----------------------------------
- La medicion del analizador es sagrada: no cambiar DSP, RtaBank,
  displayCurve, rtaTilt ni el tilt visual salvo que se pida explicitamente.
  Las funciones visuales (p. ej. la adaptacion Reffrey) se aplican solo al
  dibujar, nunca a los valores guardados ni al audio.
- No romper presets ni sesiones existentes: los formatos XML deben seguir
  leyendo los archivos antiguos (claves nuevas opcionales con valor por
  defecto).
- Mantener el estilo del codigo existente (JUCE, nombres, formato).
- No afirmar pruebas que no se hayan ejecutado.
- Los tests acceden a miembros privados con `#define private public`; si un
  test necesita un miembro nuevo del editor, declaralo en la seccion publica
  de PluginEditor.h.
- Archivos de texto en UTF-8. En Windows, si el proyecto esta en OneDrive,
  actualizar LastWriteTime de los fuentes modificados antes de recompilar
  (OneDrive puede impedir el rebuild si no cambia la fecha).

5. Compilar (Windows)
---------------------
Requisitos: Visual Studio 2026 (toolset v145), CMake >= 3.22, conexion a
internet la primera vez (CMake descarga JUCE 8.0.6 con FetchContent; JUCE NO
esta incluido en este ZIP).

  cmake -S . -B build-rta -G "Visual Studio 18 2026" -A x64
  & "C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe" `
      build-rta\UltimateReference.slnx /p:Configuration=Release /m

El bundle queda en:
  build-rta\UltimateReference_artefacts\Release\VST3\Ultimate Reference.vst3

6. Pruebas
----------
Cada test es un ejecutable en build-rta\<Nombre>_artefacts\Release\.
Ejecutarlos con el directorio de trabajo en la raiz del proyecto (algunos
leen tests\reference_live.wav). Los principales:

  SpectrumPresetFeatures   presets, carpetas, adaptacion Reffrey, UI
  SpectrumPeakHoldTest     medidores y ballistics
  SpectrumRtaResponse      respuesta del RTA y calibracion
  SpectrumAnalyzerMeasure  comparacion con la referencia
  SpectrumReferenceEdit    edicion de referencias
  ToneCalibrationTest      calibracion de tonos
  TiltConventionTest       convencion de tilt
  TestFFTDirect            FFT
  SpectrumReferenceLive    referencia en vivo (necesita reference_live.wav)

Suite completa (regresion contra un baseline):

  bash tests/run_suite.sh            # corre los 12 tests y los compara contra
                                     # tests/baseline/expected.txt
  bash tests/run_suite.sh --update   # regenera el baseline con lo actual

En Linux el runner levanta su propio Xvfb y un window manager (jwm). Sin WM,
SpectrumPresetFeatures falla con "X Error: BadAtom": JUCE consulta atomos
EWMH que solo existen con un WM corriendo (diagnostico con xtrace en
tests/baseline/README.md). jwm se busca en $JWM_BIN, en el PATH o en
/home/user/local-wm/usr/bin/jwm (instalado con apt-get download + dpkg-deb -x).

7. Estado actual (2026-12-18)
-----------------------------
- Renombrado a Ultimate Reference (antes Spectrum Compare): PRODUCT_NAME,
  BUNDLE_ID com.independentaudio.ultimatereference, PLUGIN_CODE UlRf,
  target de CMake UltimateReference, getName(), textos de UI, comentarios.
  El ValueTree de sesiones escribe "UltimateReference" y aun lee el tipo
  antiguo "SpectrumCompare"; la carpeta de datos se migra sola (Source\
  DataDirs.h). En cada push a main, GitHub Actions compila el VST3 de
  Windows y publica el artefacto Ultimate-Reference-VST3.zip.
- Version de release visible en el menu del engranaje: 0.5
  (kReleaseVersion en PluginEditor.h; historial en README.md). El numero
  de CMake JucePlugin_Version sigue en 0.9.0. El binario instalable se
  baja del artefacto de CI (Ultimate-Reference-VST3.zip).
- Adaptacion de referencias Reffrey: combo "Refs Reffrey" (Refs originales,
  3, 4,5 por defecto y 6 dB/oct). Solo afecta al dibujo de las marcas de las
  canciones integradas; la formula y el detalle estan en ESTADO_ANALISIS.md.
- Presets personales en %APPDATA%\UltimateReference\Presets\<Genero>\ y las 20
  canciones integradas exportadas en Presets\Canciones integradas\<Genero>\.
- Repositorio git en GitHub (EstebanEnr98/Spectrum-Compare-VST): todo se
  commitea en main y la CI compila el VST3 de Windows en cada push.

8. Que NO hay en este ZIP (y por que)
-------------------------------------
- JUCE: se descarga con CMake (FetchContent, tag 8.0.6).
- Carpetas de compilacion intermedias (build, build-rta, build_release, obj):
  se regeneran con CMake.
- El binario propietario Metering v6.vst3 y material de Ghidra: no hacen
  falta para modificar Spectrum Compare; sus conclusiones estan en
  REVERSE.md y CLONE_SPEC.md.
- Presets del usuario en %APPDATA%: son datos de la maquina, no del codigo.

9. Como pedir cambios
---------------------
Conviene dar prompts concretos y acotados ("anade X en el menu Y sin tocar la
medicion", "corrige Z en la vista de bandas"), indicar si se permite cambiar
solo UI o tambien DSP, y pedir que ejecute los tests y reporte hashes. Si un
cambio afecta a la medicion, exigir evidencia antes/despues con
SpectrumRtaResponse o SpectrumAnalyzerMeasure.
