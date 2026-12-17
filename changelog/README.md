# Spectrum Compare — versión de desarrollo con cálculo de bandas revisado

Este paquete es el código fuente completo del proyecto, no un VST3 precompilado. Es una versión de desarrollo: la matemática del núcleo de bandas fue comprobada, pero el plugin completo no ha sido compilado ni validado en Windows/FL Studio ni comparado mediante mediciones automatizadas contra T-RackS. No se puede afirmar que el proyecto esté terminado ni calibrado para igualar otro producto.

## Instalar desde una copia nueva en Windows

1. Extraer el ZIP. Abrir Developer PowerShell de Visual Studio y cambiar a la carpeta extraída `SpectrumCompare`, la que contiene `CMakeLists.txt`.
2. Ejecutar `cmake -S . -B build -A x64`.
3. Si termina sin errores, ejecutar `cmake --build build --config Release --target SpectrumCompare_VST3`.
4. Cerrar el DAW y copiar el paquete completo `build\SpectrumCompare_artefacts\Release\VST3\Spectrum Compare.vst3` a `C:\Program Files\Common Files\VST3\`. Conservar respaldo de cualquier VST3 anterior antes de reemplazarlo. Reabrir el DAW y escanear si es necesario.

Requiere Visual Studio con herramientas C++, Windows SDK, CMake, Git y acceso a GitHub para descargar JUCE. Revisar licencia JUCE antes de distribuir.

## Qué se modificó

- FFT Hann normalizada de 16384 muestras, salto 2048. Se suma potencia por banda y se corrige la energía de la ventana Hann (factor 1,5), en lugar de promediar bins. Peak indica amplitud pico equivalente de una senoide estacionaria contenida en la banda, con caída configurable; **no es true peak ni un medidor de pico temporal**. RMS es la raíz de la potencia media estimada de banda, suavizada. Las bandas 1, 1/3, 1/6 y 1/12 tienen límites geométricos, pero son agrupaciones de FFT, no filtros equivalentes a T-RackS.
- Para una instancia nueva Tilt y ganancia visual comienzan en 0; las compensaciones arbitrarias anteriores fueron retiradas. Se respetan ajustes válidos guardados en el proyecto, que pueden modificar la representación; revisar Tilt y ganancia para observar la escala sin compensar. La base visual oculta anterior de +3 dB fue quitada. La posición de curvas puede cambiar con respecto a versiones anteriores.
- La referencia usa el mismo cálculo de energía por banda usando la frecuencia de muestreo real del archivo, con un promedio a través del archivo; no refleja el segmento reproducido en un momento concreto.
- Las notas/burbujas del archivo de usuario son anotaciones de rangos, no separaciones de fuentes ni mediciones equivalentes a dBFS. Los valores de Reffrey no están calibrados contra el gráfico; no se deben tratar como metas cuantitativas exactas.

## Pruebas realizadas en este entorno

`python3 tests/validar_dsp.py`: 500 comprobaciones que ejecutan la misma función C++ `SpectrumMath.h` utilizada por el editor: tonos senoidales cercanos al centro de banda entre 250 y 8000 Hz, tres niveles, tres fases y tres frecuencias de muestreo; silencio; ruido blanco y rosa. Los resultados de tonos probados tienen tolerancia de 0,85 dB. Esas pruebas no incluyen todas las frecuencias ni todos los casos de borde de banda o transitorios.

Se verificó la sintaxis de ambos archivos del plugin con g++ y cabeceras de JUCE 8.0.6 en Linux. No se completó la compilación/enlace ni hay pruebas del binario VST3, DAW, automatización, seguridad de hilo, carga de CPU o persistencia en Windows. Los tests usan numpy y compilador C++ pero no hace falta ejecutarlos para compilar el plugin en Windows.

## Límites y pendientes conocidos

- La resolución FFT a 44,1 kHz es de 2,69 Hz. En bandas muy estrechas en graves, o cercanas a Nyquist, puede no haber bins o dividirse la energía entre bandas. Sin bins, esa banda no muestra energía. Una senoide en un borde puede repartir su energía, así que no se garantiza el nivel de pico de cada barra individual. T-RackS puede emplear otro banco de filtros y otra normalización; no se asegura equivalencia.
- La comparación local A/B reproduce B a nivel original, sin igualación LUFS. Puede haber saltos de volumen. B reemplaza la salida y puede imprimirse en un bounce: cambiar a A antes de exportar. La carga de referencia bloquea la interfaz y su ruta aún no se restaura automáticamente; no hay biblioteca persistente ni DIFF, PARTS ni medición de LUFS. No está implementado el procesamiento automático por canción.
- La retención y la caída dependen de la actualización de la interfaz; el audio de entrada no se modifica en A. La FFT introduce tiempo de espera visual de aprox. 372 ms al abrir a 44,1 kHz, pero no retardo del audio de paso. Análisis puede consumir CPU; no hay evaluación de rendimiento.
- La persistencia de ajustes y las burbujas siguen sin validarse en FL Studio. La lectura L+R es promedio mono y puede cancelar señal estéreo. Los formatos de audio, entornos y hosts no fueron verificados.

No usar como único medidor para trabajos críticos hasta validar el binario y los niveles en el DAW.
