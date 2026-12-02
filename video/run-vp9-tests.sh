#!/bin/sh
# All VP9 host tests of the VideoToolbox plug-in (vp09 entry of Navi48AV1Decoder.bundle), no GPU and nothing installed:
#  1 header parser + n48_vp9_peek (synthetic profile 0 / 2 / 1 / 3, 12-bit, RGB, intra-only headers)
#  2 parser over locally encoded streams: peek vs prepare, reference map, shown count vs FFmpeg's vp9 decoder (framemd5)
#  3 the 10-bit streams decode (FFmpeg) to their 8-bit sources x4 (vp9_ivf.py to10 made them; see vp9_media.sh)
#  4 plug-in: bundle load (both Info.plist entries, factories); VideoToolbox decodes every stream with the fake kernel (surface
#    and view paths, superframes, hidden-only samples, show_existing, in-band and format-description size switches, joining in
#    the middle of a GOP, full-range vpcC), StartSession refusals (4:4:4 vpcC, odd size, kernel CREATE refused), mid-stream malfunction
# Usage: run-vp9-tests.sh
#   FFMPEG = an ffmpeg with libvpx-vp9 (default: ffmpeg from PATH); the test streams are encoded locally into
#            va-bridge/build/media (never downloaded, never committed)
#   KAMD   = kernel ABI headers (default: this repo's kernel/navi48-bringup/src/amd)
set -eu
U=$(cd "$(dirname "$0")" && pwd)
VB=$U/va-bridge
FFMPEG=${FFMPEG:-ffmpeg}
KAMD=${KAMD:-$U/../kernel/navi48-bringup/src/amd}
command -v "$FFMPEG" >/dev/null 2>&1 || { echo "ffmpeg not found (set FFMPEG=/path/to/ffmpeg)" >&2; exit 2; }
T=$VB/build/t
MEDIA=$VB/build/media
mkdir -p "$T"
export TMPDIR=$T/.tmp CLANG_MODULE_CACHE_PATH=$T/.tmp/clang-module-cache ASAN_OPTIONS=detect_leaks=0:abort_on_error=1 UBSAN_OPTIONS=halt_on_error=1
mkdir -p "$TMPDIR"
CC="xcrun clang -arch x86_64"
W="-std=c11 -Wall -Wextra -Werror -Wno-misleading-indentation -Wno-four-char-constants"
SAN="-g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer"
fail=0
run() { if "$@"; then :; else echo "FAILED: $*"; fail=1; fi; }

echo "== build"
$CC $W $SAN -I"$VB/include" -I"$KAMD" "$VB/tests/vp9_header_test.c" "$VB/src/vp9_stream.c" -o "$T/vp9_header_test"
$CC $W $SAN -I"$VB/include" -I"$KAMD" "$VB/tests/vp9_stream_test.c" "$VB/src/vp9_stream.c" -o "$T/vp9_stream_test"
sh "$U/vtav1/build.sh" "$KAMD" 2>&1 | grep -v "ld: warning" || true
$CC $W -Wno-unguarded-availability-new -Wno-deprecated-declarations -g -O1 -I"$VB/include" -I"$VB/tests" -I"$KAMD" "$U/vtav1/plugin_test.c" "$VB/tests/av1_fake_kernel.c" \
  "$VB/src/av1_stream.c" "$VB/src/av1_grain.c" "$VB/src/vp9_stream.c" -framework CoreFoundation -framework CoreMedia -framework CoreVideo \
  -framework VideoToolbox -o "$T/plugin_test"

echo "== media (local libvpx-vp9)"
sh "$VB/tests/vp9_media.sh" "$FFMPEG" "$MEDIA" >/dev/null 2>&1 || { echo "FAILED: media"; fail=1; }

echo "== 1 header"; run "$T/vp9_header_test"
echo "== 2 parser / FFmpeg"
while read -r name flags; do
  f=$MEDIA/$name.ivf
  if [ "$flags" = u ]; then run "$T/vp9_stream_test" -u "$f" >/dev/null && echo "PASS refused $name"; continue; fi
  if "$T/vp9_stream_test" "$f" > "$T/$name.txt"; then :; else fail=1; fi
  grep -v '^SHOWN' "$T/$name.txt"
  n=$("$FFMPEG" -v error -c:v vp9 -i "$f" -fps_mode passthrough -f framemd5 - 2>/dev/null | grep -vc '^#')
  ours=$(sed -n 's/^SHOWN //p' "$T/$name.txt")
  if [ "$n" = "$ours" ]; then echo "PASS ffmpeg $name: $n pictures"; else echo "FAIL ffmpeg $name: FFmpeg $n pictures, we show $ours"; fail=1; fi
done < "$MEDIA/vp9_streams.txt"
echo "== 3 10-bit streams"
for n in vp9_10 vp9_1080_10 vp9_4k10; do run python3 -B "$VB/tests/vp9_ivf.py" check10 "$FFMPEG" "$MEDIA/$n.ivf" "$MEDIA/${n}src.ivf"; done
echo "== 4 plug-in"
run "$T/plugin_test" load "$U/vtav1/build/Navi48AV1Decoder.bundle"
M=$MEDIA
run "$T/plugin_test" vp9 "$U/vtav1/build/Navi48AV1Decoder-test.bundle" "$M/vp9_8.ivf" "$M/vp9_10.ivf" "$M/vp9_seg.ivf" "$M/vp9_er.ivf" \
  "$M/vp9_1080.ivf" "$M/vp9_4k10.ivf" "$M/vp9_1080_10.ivf" "$M/vp9_split.ivf" "$M/vp9_sx.ivf" "$M/vp9_sx10.ivf" \
  -switch "$M/vp9_switch.ivf" -join "$M/vp9_8.ivf" -join "$M/vp9_10.ivf" -full "$M/vp9_8.ivf" -full "$M/vp9_10.ivf" -refuse "$M/vp9_444.ivf"
if [ $fail = 0 ]; then echo "ALL VP9 HOST TESTS PASSED"; else echo "SOME VP9 HOST TESTS FAILED"; exit 1; fi
