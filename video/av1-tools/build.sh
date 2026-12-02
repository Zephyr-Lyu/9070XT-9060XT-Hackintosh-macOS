#!/bin/sh
# Builds build/av1card (card AV1 / VP9 decode test tool: bridge library -> kernel VCN service, no VideoToolbox). Ad-hoc signature
# only; nothing is installed. Needs kernel 0.1.91+ on the card to run. Usage: build.sh [kernel src/amd dir]
set -eu
here=$(cd "$(dirname "$0")" && pwd)
VB=$here/../va-bridge
K=${1:-$here/../../kernel/navi48-bringup/src/amd}
OUT=$here/build
export TMPDIR=$OUT/.tmp CLANG_MODULE_CACHE_PATH=$OUT/.tmp/clang-module-cache
mkdir -p "$TMPDIR"
SRC="$here/av1card.c $VB/src/bridge.c $VB/src/av1_stream.c $VB/src/av1_grain.c $VB/src/h264_stream.c $VB/src/vp9_stream.c
     $VB/src/hevc_stream.c $VB/src/validate.c $VB/src/nv12.c $VB/src/native_iokit.c $VB/src/surface_iokit.c"
xcrun clang -arch x86_64 -std=c11 -O2 -g -Wall -Wextra -Wno-misleading-indentation -Wno-four-char-constants -Wno-deprecated-declarations \
  -mmacosx-version-min=13.0 -I"$VB/include" -I"$K" $SRC -framework CoreFoundation -framework IOKit -framework IOSurface -o "$OUT/av1card"
rm -rf "$OUT/av1card.dSYM"
codesign --force --sign - "$OUT/av1card"
echo "built $OUT/av1card"
