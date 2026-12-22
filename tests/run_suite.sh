#!/usr/bin/env bash
# Corre la suite completa y la compara contra tests/baseline/expected.txt.
#
#   bash tests/run_suite.sh            -> compara contra el baseline
#   bash tests/run_suite.sh --update   -> reescribe el baseline con lo actual
#
# Cada linea del baseline: "<nombre> <exit code esperado>".
#
# Requisitos: Xvfb y un window manager con EWMH (jwm). Sin window manager,
# SpectrumPresetFeatures falla con "X Error: BadAtom" porque JUCE consulta
# atomos EWMH que solo existen con un WM corriendo (ver baseline/README.md).
# El WM se toma de $JWM_BIN, del PATH, o de /home/user/local-wm/usr/bin/jwm.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$ROOT/src/Spectrum Compare V.0.01/build-linux"
BASELINE="$ROOT/tests/baseline/expected.txt"
UPDATE="${1:-}"
DISPLAY_NUM="${SUITE_DISPLAY:-:97}"

TESTS="
ConfigRebuildTest
SpectrumAnalyzerMeasure
SpectrumMeteringReference
SpectrumPeakHoldTest
SpectrumPresetFeatures
SpectrumReferenceEdit
SpectrumReferenceLive
SpectrumRtaRender
SpectrumRtaResponse
TestConfigDump
TestFFTDirect
TiltConventionTest
ToneCalibrationTest
"

RESULTS="$(mktemp)"
XVFB_PID=""
JWM_PID=""
cleanup() {
    [ -n "$JWM_PID" ] && kill "$JWM_PID" 2>/dev/null
    [ -n "$XVFB_PID" ] && kill "$XVFB_PID" 2>/dev/null
    rm -f "$RESULTS"
}
trap cleanup EXIT

if ! command -v Xvfb >/dev/null 2>&1; then
    echo "FAIL: hace falta Xvfb (xvfb)"
    exit 2
fi

Xvfb "$DISPLAY_NUM" -screen 0 1280x1024x24 >/tmp/suite_xvfb.log 2>&1 &
XVFB_PID=$!
sleep 1

JWM_BIN="${JWM_BIN:-$(command -v jwm 2>/dev/null || true)}"
[ -z "$JWM_BIN" ] && [ -x /home/user/local-wm/usr/bin/jwm ] && JWM_BIN=/home/user/local-wm/usr/bin/jwm
if [ -n "$JWM_BIN" ] && [ -x "$JWM_BIN" ]; then
    DISPLAY="$DISPLAY_NUM" "$JWM_BIN" >/tmp/suite_jwm.log 2>&1 &
    JWM_PID=$!
    sleep 1
    echo "-- window manager: $JWM_BIN"
else
    echo "-- AVISO: sin window manager (jwm); SpectrumPresetFeatures va a fallar"
    echo "--   con BadAtom. Instalar jwm o exportar JWM_BIN=/ruta/a/jwm"
fi

echo "== Ultimate Reference - suite (DISPLAY=$DISPLAY_NUM) =="
for name in $TESTS; do
    exe="$BUILD/${name}_artefacts/Release/${name}"
    if [ ! -x "$exe" ]; then
        echo "$name MISSING" | tee -a "$RESULTS"
        continue
    fi
    (cd "$ROOT" && DISPLAY="$DISPLAY_NUM" timeout 300 "$exe" > "/tmp/test_${name}.log" 2>&1)
    code=$?
    echo "$name $code" | tee -a "$RESULTS"
done

if [ "$UPDATE" = "--update" ]; then
    mkdir -p "$(dirname "$BASELINE")"
    sort "$RESULTS" > "$BASELINE"
    echo "-- baseline actualizado: $BASELINE"
    exit 0
fi

if [ ! -f "$BASELINE" ]; then
    echo "FAIL: no existe $BASELINE (correr con --update una vez)"
    exit 2
fi

FAIL=0
echo "== comparacion contra baseline =="
while read -r name want; do
    [ -z "$name" ] && continue
    got="$(awk -v n="$name" '$1==n {print $2}' "$RESULTS")"
    if [ -z "$got" ]; then
        echo "FAIL $name: no corrió (baseline=$want)"
        FAIL=1
    elif [ "$got" != "$want" ]; then
        echo "FAIL $name: exit=$got baseline=$want (log: /tmp/test_${name}.log)"
        FAIL=1
    else
        echo "OK   $name (exit=$got)"
    fi
done < "$BASELINE"

if [ "$FAIL" = 0 ]; then
    echo "== SUITE OK: todo coincide con el baseline =="
else
    echo "== SUITE CON DIFERENCIAS =="
fi
exit "$FAIL"
