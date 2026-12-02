#!/bin/sh
# Builds Navi48AV1Decoder.bundle (VideoToolbox decoders for av01 and vp09 on VCN 5.0 through the Navi48 kernel service) and, for the
# host tests, Navi48AV1Decoder-test.bundle (same code with -DN48AV1_TEST: a test can hand it a fake kernel). Ad-hoc signature
# only; nothing is installed. Usage: build.sh [kernel src/amd dir]   (default: this repo's kernel/navi48-bringup/src/amd)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
VB=$here/../va-bridge
K=${1:-$here/../../kernel/navi48-bringup/src/amd}
OUT=$here/build
export TMPDIR=$OUT/.tmp CLANG_MODULE_CACHE_PATH=$OUT/.tmp/clang-module-cache
mkdir -p "$TMPDIR"
SRC="$here/Navi48AV1Decoder.c $VB/src/bridge.c $VB/src/av1_stream.c $VB/src/av1_grain.c $VB/src/h264_stream.c $VB/src/vp9_stream.c
     $VB/src/hevc_stream.c $VB/src/validate.c $VB/src/nv12.c $VB/src/native_iokit.c $VB/src/surface_iokit.c"
CF="-arch x86_64 -std=c11 -O2 -g -fvisibility=hidden -Wall -Wextra -Werror -Wno-misleading-indentation -Wno-four-char-constants
    -mmacosx-version-min=13.0 -I$VB/include -I$K"
FW="-framework CoreFoundation -framework CoreMedia -framework CoreVideo -framework VideoToolbox -framework IOKit -framework IOSurface"
for kind in rel test; do
  if [ $kind = rel ]; then B=$OUT/Navi48AV1Decoder.bundle; D=""; else B=$OUT/Navi48AV1Decoder-test.bundle; D="-DN48AV1_TEST"; fi
  rm -rf "$B"
  mkdir -p "$B/Contents/MacOS"
  cp "$here/Info.plist" "$B/Contents/Info.plist"
  xcrun clang $CF $D -bundle $SRC $FW -o "$B/Contents/MacOS/Navi48AV1Decoder"
  rm -rf "$B/Contents/MacOS/Navi48AV1Decoder.dSYM"
  codesign --force --sign - "$B"
  codesign --verify --strict "$B"
done
nm -gU "$OUT/Navi48AV1Decoder.bundle/Contents/MacOS/Navi48AV1Decoder" | grep -q _N48AV1_VTDecoder_CreateInstance
nm -gU "$OUT/Navi48AV1Decoder.bundle/Contents/MacOS/Navi48AV1Decoder" | grep -q _N48VP9_VTDecoder_CreateInstance
if nm -gU "$OUT/Navi48AV1Decoder.bundle/Contents/MacOS/Navi48AV1Decoder" | grep -q N48AV1_TestTransport; then echo "test hook in the release bundle" >&2; exit 1; fi
echo "built $OUT/Navi48AV1Decoder.bundle (+ -test)"
