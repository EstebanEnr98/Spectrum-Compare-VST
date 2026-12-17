# Investigación de BluPrint y diferencias de medición

Investigación de fuentes públicas y auditoría de Spectrum Compare. Las fuentes públicas de la demostración web no son el código C++ completo del plugin. Los datos se aplican a la versión de la web consultada y no necesariamente a la versión instalada en el DAW.

## 1. Lo que muestra la captura

En image-58.png: BluPrint indica TRUE PEAK −2,0 dB y RMS −5,7 dB; Spectrum Compare indica TRUE PEAK MAX +0,1 dB y RMS −10,1 dB. Diferencias observadas: 2,1 dB en TP y −4,4 dB en RMS. Las cifras son instantáneas visuales, no un registro temporal de las muestras ni prueba de que las ventanas sean idénticas.

La etiqueta «TRUE PEAK MAX» no existe en la fuente 0.3.2 entregada: esta dibuja «TRUE PEAK». Sí aparece en la 0.3.1. Es una señal fuerte de que la captura muestra un binario anterior o una copia diferente; no demuestra cuál es la causa. Los valores de esa captura no validan el comportamiento de la 0.3.2. Además, nuestros paquetes se identifican en CMake como proyecto 0.3.0: falta una marca de versión visible y única que permita verificar qué binario se cargó.

## 2. Medidor: datos publicados

El archivo público https://www.bigzstudios.com/bluprint-demo/src/mv-meter.js describe y muestra el comportamiento de la interfaz:

- Escala de barras de −48 a 0 dB; los números superiores pueden sobrepasar 0.
- Las barras siguen Peak o True Peak. El número y la marca retienen el pico durante ~1 s; luego descienden a 18 dB/s, sin bajar de la barra.
- El relleno de la barra usa ataque instantáneo y suavizado de caída en dominio dB de 0,16 s.
- El comentario indica ventanas C++ de 300 ms para RMS y 3 s para LUFS. Esto no revela la forma exacta de esas ventanas ni cómo combina canales o normaliza RMS.
- El valor mostrado al pie lo envía el motor de medición. La interfaz no demuestra la fórmula de RMS ni la implementación de true peak.

https://www.bigzstudios.com/bluprint-demo/src/bridge-engine.js dice que la medida proviene de la señal finalmente monitoreada, después de A/B, matriz de monitoreo y aislamiento de bandas; el motor C++ acumula máximos Peak/True Peak entre consultas de la interfaz. En Spectrum Compare 0.3.2, por el contrario, el medidor analiza la mezcla de entrada antes de reemplazarla por la referencia B. Por tanto el punto de medición puede importar. No afirmamos que eso explique estas capturas: se desconoce el estado concreto de A/B y monitoreo mostrado.

La web https://www.bigzstudios.com/bluprint-demo/src/stub-engine.js contiene un medidor de simulación que inventa valores visuales a partir del espectro. Explicita que sus diferencias y desplazamientos son cosméticos. ¡No usar esos +9, +0,4, −3 o −7 como algoritmos o calibración del VST real!

## 3. Espectro: pistas públicas y límites

https://www.bigzstudios.com/bluprint-demo/src/spec.js declara en la web de demostración: 1024 buckets logarítmicos, eje 10 Hz–30 kHz, FFT 8192, tilt +4,5 dB/oct con pivote 1 kHz, suavizado 1/48 octava y constantes de ataque/caída de 50/480 ms para Fast. Importante: el propio encabezado menciona una especificación de comportamiento basada en Pro-Q 4, no una validación independiente del plugin instalado. No confundir extensión del eje visual con contenido real por encima de Nyquist.

El stub de https://www.bigzstudios.com/bluprint-demo/src/stub-engine.js describe como aproximación al motor una agrupación por máximo de bins en buckets densos, interpolación Catmull-Rom en buckets dispersos, suavizado de potencia y balística en dB. Es una descripción útil para construir una hipótesis verificable, no el código C++ real ni una prueba de normalización FFT, ventana Hann, solapamiento o exactitud en todas las versiones. No se ha comprobado que el VST instalado tenga esos parámetros.

Spectrum Compare usa FFT 16384 y, en su modo habitual, suma potencias por bandas con corrección de ventana Hann; su pivote del tilt es 50 Hz. Esto es una arquitectura diferente de la descrita por el stub. Puede contribuir a las discrepancias del gráfico, pero no explica automáticamente discrepancias de Peak/TP/RMS: el medidor de Spectrum Compare calcula esas magnitudes directamente del audio y no de los valores FFT del gráfico.

## 4. Diagnóstico

- Pico: la versión 0.3.1 retiene el máximo sin límite; 0.3.2 aplica retención temporal. La captura nueva parece de 0.3.1. Aun con 0.3.2, el descenso en muestras/bloques no es idéntico a toda la cadena C++/UI de BluPrint.
- RMS: 0.3.2 calcula una ventana rectangular de 300 ms sobre el promedio de potencias L/R. El comentario público de BluPrint dice 300 ms, pero no especifica integración rectangular/exponencial, calibración de seno, reducción de canales ni inicialización. No se puede justificar añadir +4,4 dB o +3 dB por una captura.
- LUFS: Spectrum Compare muestra momentáneo (400 ms); el comentario público de BluPrint indica 3 s. No son necesariamente la misma métrica. La similitud casual entre capturas no los hace equivalentes.
- True peak: libebur128 usa un sobremuestreo cuya implementación puede diferir de otro medidor; además pueden influir la duración de retención, la ruta de señal, filtrado y estado previo. Un desplazamiento de 2,1 dB en una captura no identifica la causa. Nuestro TP se omite a ≥192 kHz.
- Comparación anterior con T-RackS y video del usuario: ambos plugins recibían el mismo audio y estaban en L según la información del usuario. No volver a cuestionar eso ni pedir repetir esa prueba. Una diferencia en el espectro no constituye evidencia automática de un error del medidor temporal.

## 5. Plan para corregir sin calibración a ojo

1. Añadir una versión inequívoca dentro de la propia interfaz y un mecanismo reproducible para localizar el binario cargado. Confirmar con el texto visible que no se esté usando una copia antigua.
2. Pruebas automatizadas al procesador real, con archivo idéntico y reloj común: impulso aislado; tonos a −1,7 y −20 dBFS con distintas fases; tonos por canal, dual-mono y antífase; tonos de alta frecuencia con sobrepicos; tren de kicks; silencio. Comprobar tiempos de ataque, retención y caída por bloques a 44,1/48/96 kHz.
3. Comparar valores sin representación gráfica frente a referencias independientes: cálculos por muestra para sample peak y RMS y un medidor externo de true peak y LUFS. Distinguir ventana rectangular/exponencial y referencia RMS de tono. Validar salida A/B y etapa elegida para medir.
4. Ofrecer explícitamente LUFS M 400 ms y LUFS S 3 s y etiquetarlos correctamente, sin sustituir silenciosamente un modo por el otro. Mantener RMS con convenciones descritas y sin sesgo inventado.
5. En espectro, construir un modo experimental basado en las pistas públicas separadamente del modo actual, contrastando tonos, ruido blanco/rosa y transitorios. Solo declarar coincidencia después de validación con datos medidos. No trasladar las correcciones visuales al audio.
6. Identificar y manejar muestras no finitas y riesgos de actualización de estados; verificar que no altere audio salvo las funciones A/B expresamente solicitadas.

No hay comparación automatizada contra el DSP propietario de BluPrint disponible aquí. Su EULA publicado prohíbe descompilación e ingeniería inversa y también dice que no se use el software para desarrollar o asistir a un producto competidor; ver https://www.bigzstudios.com/legal/eula. Esto no determina el alcance jurídico en cada jurisdicción. Esta investigación utiliza observaciones del usuario y materiales públicos, no pretende reproducir ni incorporar código propietario del plugin.
