# Baseline de la suite

`expected.txt` = salida esperada de `bash tests/run_suite.sh`: una línea por
test, `<nombre> <exit code>`.

Cómo se usó: correr `bash tests/run_suite.sh --update` sobre un árbol con
todas las mediciones verificadas y guardar el resultado. Cualquier cambio
futuro de comportamiento que altere un exit code se detecta contra este
archivo (idealmente: la suite queda en `SUITE OK`, exit 0).

## Estado (2026-12-16)

Los 12 tests en **0** — `SpectrumPresetFeatures` incluido.

## Por qué PresetFeatures necesitaba un window manager (histórico)

`SpectrumPresetFeatures` fallaba con `X Error: BadAtom (invalid Atom
parameter)` bajo Xvfb. Causa raíz (capturada con **xtrace**, que finge un
servidor X y decodifica cada petición):

1. El test abre el diálogo "Create preset personal".
2. JUCE consulta/intenta propiedades EWMH (`_MOTIF_WM_HINTS`,
   `_NET_WM_STATE`, ...) con `only-if-exists=true`.
3. En un Xvfb **sin window manager** esos átomos no existen → la respuesta
   es `atom=None (0x0)` → JUCE emite `X_ChangeProperty`/`X_GetProperty`
   con átomo `0x0` → el servidor responde `BadAtom` → abort.

Solución: correr un window manager EWMH junto al Xvfb. El runner
(`tests/run_suite.sh`) lo hace solo: toma `jwm` de `$JWM_BIN`, del PATH o
de `/home/user/local-wm/usr/bin/jwm` (instalado rootless con
`apt-get download jwm + dpkg-deb -x`). Sin WM el runner avisa y
PresetFeatures vuelve a fallar con BadAtom.

Nota histórica: antes de esto la suite reportaba `1` en PresetFeatures y
`SKIP` en MeteringReference (el runner anterior lo omitía); el runner
actual corre los 12 tests y ambos quedaron en `0`.
