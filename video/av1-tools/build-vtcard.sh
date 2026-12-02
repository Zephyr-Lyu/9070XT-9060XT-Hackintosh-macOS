#!/bin/sh
# Builds build/card/av1card: the plug-in host test (../vtav1/plugin_test.c) under the allow-listed name av1card, for
#   build/card/av1card card <Navi48AV1Decoder.bundle> file.ivf   the bundle's vp09 decoder through VideoToolbox on the card (real kernel)
#   build/card/av1card hw                                        VTIsHardwareDecodeSupported(vp09 / av01) as a browser sees it
# Ad-hoc signature only; nothing is installed. Usage: build-vtcard.sh [kernel src/amd dir]
set -eu
here=$(cd "$(dirname "$0")" && pwd)
VB=$here/../va-bridge
K=${1:-$here/../../kernel/navi48-bringup/src/amd}
OUT=$here/build/card
export TMPDIR=$here/build/.tmp CLANG_MODULE_CACHE_PATH=$here/build/.tmp/clang-module-cache
mkdir -p "$TMPDIR" "$OUT"
xcrun clang -arch x86_64 -std=c11 -Wall -Wextra -Werror -Wno-misleading-indentation -Wno-four-char-constants -Wno-unguarded-availability-new \
  -Wno-deprecated-declarations -g -O1 -I"$VB/include" -I"$VB/tests" -I"$K" "$here/../vtav1/plugin_test.c" "$VB/tests/av1_fake_kernel.c" \
  "$VB/src/av1_stream.c" "$VB/src/av1_grain.c" "$VB/src/vp9_stream.c" -framework CoreFoundation -framework CoreMedia -framework CoreVideo \
  -framework VideoToolbox -o "$OUT/av1card"
rm -rf "$OUT/av1card.dSYM"
codesign --force --sign - "$OUT/av1card"
echo "built $OUT/av1card"
