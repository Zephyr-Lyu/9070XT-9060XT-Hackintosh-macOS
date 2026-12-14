#!/bin/sh
# build.sh: SMCNavi48GPU.kext (x86_64, macOS 11+) with the RDNA4FB MacKernelSDK and the Lilu / VirtualSMC headers in ../deps.
set -eu
cd "$(dirname "$0")"
SDK=$(xcrun --sdk macosx --show-sdk-path)
MK=${MKSDK:?set MKSDK=/path/to/MacKernelSDK (https://github.com/acidanthera/MacKernelSDK)}
DEPS=${SMC_DEPS:-../deps}
[ -d "$DEPS/Lilu/Lilu" ] && [ -d "$DEPS/VirtualSMC" ] || { echo "build.sh: put the Lilu and VirtualSMC sources in $DEPS (see README.md)" >&2; exit 1; }
OUT=../build; K=$OUT/SMCNavi48GPU.kext
mkdir -p $OUT
version=$(plutil -extract CFBundleVersion raw Info.plist)
set -- -arch x86_64 -target x86_64-apple-macos11.0 -isysroot "$SDK" -I"$MK/Headers" -isystem "$DEPS/Lilu/Lilu" -isystem "$DEPS/VirtualSMC" \
  -mmacosx-version-min=11.0 -DKERNEL -DKERNEL_PRIVATE -DDRIVER_PRIVATE -DAPPLE -DNeXT -D_FORTIFY_SOURCE=0 \
  -nostdinc -fno-builtin -fno-common -fno-stack-protector -mkernel -Wall -Os -g -DPRODUCT_NAME=SMCNavi48GPU -DMODULE_VERSION="$version"
clang++ "$@" -fapple-kext -std=c++17 -fno-exceptions -fno-rtti -fcheck-new -fno-c++-static-destructors -c SMCNavi48GPU.cpp -o $OUT/smc.o
clang "$@" -c kmod_info.c -o $OUT/kmod_info.o
mkdir -p $K/Contents/MacOS
clang++ -arch x86_64 -target x86_64-apple-macos11.0 -isysroot "$SDK" -nostdlib -Xlinker -kext -L"$MK/Library/x86_64" -L"$MK/Library/universal" $OUT/smc.o -lkmodc++ $OUT/kmod_info.o -lkmod -Wl,-no_deduplicate -o $K/Contents/MacOS/SMCNavi48GPU
cp Info.plist $K/Contents/Info.plist
xattr -cr $K; codesign --force --sign - $K
echo "Built $K"
