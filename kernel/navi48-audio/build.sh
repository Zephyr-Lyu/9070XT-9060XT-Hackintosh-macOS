#!/bin/sh
# Navi48Audio.kext: HDMI / DisplayPort audio (see src/Navi48Audio.cpp).
#   build.sh test                      host tests only
#   build.sh /path/to/MacKernelSDK     build/Navi48Audio.kext (macOS)
set -eu
cd "$(dirname "$0")"; mkdir -p build
if [ "${1:-}" = test ]; then
  for t in hda_test pcm_test target_test multi_test; do
    c++ -std=c++17 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc tests/$t.cpp -o build/$t; build/$t
  done
  exit 0
fi
M=${1:?usage: build.sh test, or build.sh /path/to/MacKernelSDK}; [ -d "$M/Headers/IOKit" ] || { echo "no MacKernelSDK at $M" >&2; exit 1; }
K=build/Navi48Audio.kext; X=$K/Contents/MacOS/Navi48Audio; S=$(xcrun --sdk macosx --show-sdk-path)
T="-arch x86_64 -target x86_64-apple-macos11.0 -mmacosx-version-min=11.0"
D="-DKERNEL -DKERNEL_PRIVATE -DDRIVER_PRIVATE -DAPPLE -DNeXT -D_FORTIFY_SOURCE=0 -nostdinc -fno-builtin -fno-common -fno-stack-protector -mkernel -Wall -Wno-deprecated-declarations -Os -g"
rm -rf "$K"; mkdir -p "$K/Contents/MacOS"
clang++ $T -isysroot "$S" -isystem "$M/Headers" $D -fapple-kext -std=c++17 -fno-exceptions -fno-rtti -fcheck-new -fno-c++-static-destructors -c src/Navi48Audio.cpp -o build/audio.o
clang $T -isysroot "$S" -isystem "$M/Headers" $D -c src/kmod_info.c -o build/kmod_info.o
clang++ $T -isysroot "$S" -nostdlib -Xlinker -kext build/audio.o build/kmod_info.o -L"$M/Library/x86_64" -lkmodc++ -lkmod -Wl,-no_deduplicate -o "$X"
if nm -u "$X" | c++filt | grep -E 'Navi48|N48|n48hda'; then echo "our own symbols are undefined" >&2; exit 1; fi
cp Info.plist "$K/Contents/Info.plist"
xattr -cr "$K"; codesign --force --sign - "$K"
echo "built $K"
