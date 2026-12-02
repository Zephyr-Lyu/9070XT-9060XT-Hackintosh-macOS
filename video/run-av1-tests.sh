#!/bin/sh
# All AV1 host tests of the user-space side, no GPU and nothing installed:
#  1 wire structs vs Mesa's ac_vcn_dec.h          4 bridge vs a fake kernel (rules, slots / fences, refusals)
#  2 film grain template vs Mesa's own code        5 VT plug-in: bundle load + factory; VideoToolbox runs with the fake kernel
#  3 parser over locally encoded streams: FFmpeg trace_headers, dav1d frame counts, message + seg/fg bytes vs Mesa build_av1_msg
# Usage: MESA=<mesa-26.2.5>/src run-av1-tests.sh
#   FFMPEG = an ffmpeg with libaom-av1, libsvtav1, librav1e and libdav1d (default: ffmpeg from PATH); the test streams are
#            encoded locally into va-bridge/build/media (never downloaded, never committed)
#   MESA   = the src/ directory of a Mesa 26.2.5 source tree (required: the tests compare with Mesa's own header and code)
#   KAMD   = kernel ABI headers (default: this repo's kernel/navi48-bringup/src/amd)
set -eu
U=$(cd "$(dirname "$0")" && pwd)
VB=$U/va-bridge
FFMPEG=${FFMPEG:-ffmpeg}
MESA=${MESA:-}
KAMD=${KAMD:-$U/../kernel/navi48-bringup/src/amd}
[ -n "$MESA" ] && [ -f "$MESA/amd/common/ac_vcn_dec.h" ] || { echo "set MESA=<mesa-26.2.5 tree>/src" >&2; exit 2; }
command -v "$FFMPEG" >/dev/null 2>&1 || { echo "ffmpeg not found (set FFMPEG=/path/to/ffmpeg)" >&2; exit 2; }
T=$VB/build/t
MEDIA=$VB/build/media
mkdir -p "$T"
export TMPDIR=$T/.tmp CLANG_MODULE_CACHE_PATH=$T/.tmp/clang-module-cache ASAN_OPTIONS=detect_leaks=0:abort_on_error=1 UBSAN_OPTIONS=halt_on_error=1
mkdir -p "$TMPDIR"
CC="xcrun clang -arch x86_64"
W="-std=c11 -Wall -Wextra -Werror -Wno-misleading-indentation -Wno-four-char-constants"
SAN="-g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer"
MI="-I$VB/tests/mesa_stub -I$MESA/amd/common -I$MESA -I$MESA/../include -I$MESA/amd"
fail=0
run() { if "$@"; then :; else echo "FAILED: $*"; fail=1; fi; }

echo "== build"
"$VB/tests/extract_mesa.sh" "$MESA/amd/common/ac_vcn_dec.c" "$T/mesa_av1_extract.inc"
$CC -std=gnu11 -w $SAN -fno-sanitize=shift -I"$T" -I"$VB/include" $MI -c "$VB/tests/av1_mesa_ref.c" -o "$T/mesa_ref.o"   # Mesa's own code: its 1 << 31 is not ours
$CC -std=c11 -w -I"$VB/tests" $MI -c "$VB/tests/av1_wire_mesa.c" -o "$T/wire_mesa.o"
$CC $W $SAN -I"$VB/include" -I"$VB/tests" -I"$KAMD" "$VB/tests/av1_wire_test.c" "$T/wire_mesa.o" -o "$T/av1_wire_test"
$CC $W $SAN -I"$VB/include" "$VB/tests/av1_grain_test.c" "$VB/src/av1_grain.c" "$T/mesa_ref.o" -o "$T/av1_grain_test"
$CC $W $SAN -I"$VB/include" -I"$KAMD" "$VB/tests/av1_stream_test.c" "$VB/src/av1_stream.c" "$VB/src/av1_grain.c" "$T/mesa_ref.o" -o "$T/av1_stream_test"
$CC $W $SAN -I"$VB/include" -I"$VB/tests" -I"$KAMD" "$VB/tests/av1_bridge_test.c" "$VB/tests/av1_fake_kernel.c" "$VB/src/bridge.c" \
  "$VB/src/h264_stream.c" "$VB/src/vp9_stream.c" "$VB/src/hevc_stream.c" "$VB/src/validate.c" "$VB/src/nv12.c" "$VB/src/av1_stream.c" \
  "$VB/src/av1_grain.c" -o "$T/av1_bridge_test"
sh "$U/vtav1/build.sh" "$KAMD" 2>&1 | grep -v "ld: warning" || true
$CC $W -g -O1 -I"$VB/include" -I"$VB/tests" -I"$KAMD" "$U/vtav1/plugin_test.c" "$VB/tests/av1_fake_kernel.c" "$VB/src/av1_stream.c" \
  "$VB/src/av1_grain.c" "$VB/src/vp9_stream.c" -Wno-unguarded-availability-new -Wno-deprecated-declarations -framework CoreFoundation -framework CoreMedia -framework CoreVideo -framework VideoToolbox -o "$T/plugin_test"

echo "== media (local encoders)"
sh "$VB/tests/av1_media.sh" "$FFMPEG" "$MEDIA" >/dev/null 2>&1 || { echo "FAILED: media"; fail=1; }

echo "== 1 wire";  run "$T/av1_wire_test"
echo "== 2 grain"; run "$T/av1_grain_test"
echo "== 3 parser / message"
while read -r name flags; do
  f=$MEDIA/$name.ivf
  if [ "$flags" = u ]; then run "$T/av1_stream_test" -u "$f" >/dev/null && echo "PASS refused $name"; continue; fi
  c=""; [ "$flags" = c ] && c="-c $MEDIA/$name.av1C"
  if "$T/av1_stream_test" -v $c "$f" > "$T/$name.txt"; then :; else fail=1; fi
  grep -v '^F \|^SHOWN\|^av1C' "$T/$name.txt"
  run python3 -B "$VB/tests/av1_check_trace.py" "$FFMPEG" "$f" "$T/$name.txt"
  n=$("$FFMPEG" -v error -c:v libdav1d -i "$f" -f framemd5 - 2>/dev/null | grep -vc '^#')
  ours=$(sed -n 's/^SHOWN //p' "$T/$name.txt")
  if [ "$n" = "$ours" ]; then echo "PASS dav1d $name: $n frames"; else echo "FAIL dav1d $name: dav1d $n frames, we show $ours"; fail=1; fi
done < "$MEDIA/streams.txt"
echo "== 4 bridge"
run "$T/av1_bridge_test" "$MEDIA/aom8.ivf" "$MEDIA/aom10.ivf" "$MEDIA/aom_grain.ivf" "$MEDIA/aom_tiles.ivf" "$MEDIA/aom_seg.ivf" \
  "$MEDIA/svt8.ivf" "$MEDIA/svt_grain.ivf" "$MEDIA/svt10.ivf" "$MEDIA/svt_1080.ivf" "$MEDIA/svt_4k.ivf" "$MEDIA/svt_4k10.ivf" "$MEDIA/rav1e8.ivf"
echo "== 5 plug-in"
run "$T/plugin_test" load "$U/vtav1/build/Navi48AV1Decoder.bundle"
run "$T/plugin_test" vt "$U/vtav1/build/Navi48AV1Decoder-test.bundle" "$MEDIA/aom8.ivf" "$MEDIA/aom10.ivf" "$MEDIA/aom_grain.ivf" \
  "$MEDIA/svt10.ivf" "$MEDIA/svt_1080.ivf" "$MEDIA/svt8.ivf" "$MEDIA/svt_4k10.ivf" "$MEDIA/rav1e8.ivf" "$MEDIA/aom_tiles.ivf"
if [ $fail = 0 ]; then echo "ALL AV1 HOST TESTS PASSED"; else echo "SOME AV1 HOST TESTS FAILED"; exit 1; fi
