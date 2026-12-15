#!/bin/zsh
# Build Navi48Metal.bundle (x86_64, ad-hoc signed) into metal/navi48metal/build/ (or N48_OUT_DIR / $1).
#   build.sh            -> build/Navi48Metal.bundle (x86_64, for the PC) + arm64 compile/link sanity build (NOT shipped)
#   N48_LAZY=0 build.sh -> 9e variant (supportLazyInitialization not YES)
#   N48_9D=0  build.sh  -> without the 9d feature overrides
set -euo pipefail
D="$(cd "$(dirname "$0")" && pwd)"
# Work dir is OUTSIDE the repo: the repo lives in a file-provider folder that stamps com.apple.FinderInfo on
# *.bundle directories, which codesign --verify rejects ("detritus not allowed").  The shippable artefact is
# build/Navi48Metal.bundle.tar (bsdtar --no-xattrs); extract it on the PC.
B="${N48_OUT_DIR:-${N48_BUILD_DIR:-${1:-$D/build}}}"
LAZY="${N48_LAZY:-1}"; F9D="${N48_9D:-1}"
# x86_64 RADV (shipped in Resources): Mesa built with the patches in mesa/ (see mesa/new-files.txt).
RADV="${N48_RADV_LIB:-$HOME/navi48-native/mesa-mac/build-x86_64/src/amd/vulkan/libvulkan_radeon.dylib}"
[ -f "$RADV" ] || { echo "build.sh: RADV dylib not found: $RADV (build Mesa with mesa/*.patch, then set N48_RADV_LIB)" >&2; exit 1; }
# libn48xlate.dylib (x86_64): the LGPL in-process shader translator.
#   - When N48_XLATE_LIB is set, require that exact file to exist.
#   - When N48_XLATE_LIB is unset and CARGO_TARGET_DIR is set, look ONLY in
#     $CARGO_TARGET_DIR/x86_64-apple-darwin/release/libn48xlate.dylib (never fall back to a stale $M2V/target/...).
#   - Otherwise build from translator/metal2vulkan in this repo (or N48_M2V_DIR).
if [ -n "${N48_XLATE_LIB+x}" ]; then
  [ -n "$N48_XLATE_LIB" ] || { echo "build.sh: N48_XLATE_LIB is set but empty" >&2; exit 1; }
  XL="$N48_XLATE_LIB"
  [ -f "$XL" ] || { echo "build.sh: N48_XLATE_LIB not found: $XL" >&2; exit 1; }
elif [ -n "${CARGO_TARGET_DIR+x}" ]; then
  [ -n "$CARGO_TARGET_DIR" ] || { echo "build.sh: CARGO_TARGET_DIR is set but empty" >&2; exit 1; }
  XL="$CARGO_TARGET_DIR/x86_64-apple-darwin/release/libn48xlate.dylib"
  [ -f "$XL" ] || { echo "build.sh: libn48xlate.dylib not found in CARGO_TARGET_DIR: $XL (build n48xlate into CARGO_TARGET_DIR first, or set N48_XLATE_LIB)" >&2; exit 1; }
else
  M2V="${N48_M2V_DIR:-$D/../../translator/metal2vulkan}"
  [ -f "$M2V/n48xlate/Cargo.toml" ] || { echo "build.sh: no n48xlate crate at $M2V (set N48_M2V_DIR or N48_XLATE_LIB)" >&2; exit 1; }
  ( cd "$M2V" && PATH="$HOME/.cargo/bin:/opt/homebrew/opt/rustup/bin:/opt/homebrew/bin:$PATH" MACOSX_DEPLOYMENT_TARGET=12.0 cargo build --locked --release -p n48xlate --target x86_64-apple-darwin >&2 ) || { echo "build.sh: cargo build of n48xlate failed" >&2; exit 1; }
  XL="$M2V/target/x86_64-apple-darwin/release/libn48xlate.dylib"
  [ -f "$XL" ] || { echo "build.sh: libn48xlate.dylib not found: $XL" >&2; exit 1; }
fi
[ "$(lipo -archs "$XL" 2>/dev/null)" = "x86_64" ] || { echo "build.sh: $XL is not a thin x86_64 library" >&2; exit 1; }
VKINC="${N48_VK_INC:--I/opt/homebrew/include}"
rm -rf "$B"
if [ -n "${N48_WORK_DIR:-}" ]; then
  W="$N48_WORK_DIR"
elif [[ "$B" == /tmp/* || "$B" == /private/tmp/* ]]; then
  W="$B/work"
else
  W="$(mktemp -d "${TMPDIR:-/tmp}/navi48metal.XXXXXX")"
fi
APP="$W/Navi48Metal.bundle"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources" "$B/sanity"
cp "$D/Info.plist" "$APP/Contents/Info.plist"
cp "$RADV" "$APP/Contents/Resources/libvulkan_radeon.dylib"
cp "$XL" "$APP/Contents/Resources/libn48xlate.dylib"
mkdir -p "$APP/Contents/Resources/spvcache"; for f in "$D"/spvcache/*.spv(N) "$D"/spvcache/*.meta.json(N); do cat "$f" > "$APP/Contents/Resources/spvcache/${f:t}"; done   # cat, not cp: cp(1) hung forever in lseek on spvcache/eee33f36...meta.json   # 10d SPIR-V cache
# The bundle is built from the files of SOURCES (one object each, three at a time), linked in that order.
SRCS=(${(f)"$(/usr/bin/grep -v -e '^#' -e '^$' "$D/SOURCES")"})
build_bundle() {   # build_bundle <object dir> <output> <arch flags...>
  local odir="$1" out="$2"; shift 2
  mkdir -p "$odir"
  print -l $SRCS | xargs -P 3 -I{} clang ${=VKINC} "$@" -fobjc-arc -O2 -Wall -Wextra -Werror -DN48_LAZY=$LAZY -DN48_9D=$F9D -I"$D" -c "$D/{}" -o "$odir/{}.o"
  local objs=(); for s in $SRCS; do objs+=("$odir/$s.o"); done
  clang "$@" -fobjc-arc -bundle -framework Foundation -framework Metal -framework IOKit -framework IOSurface -o "$out" $objs
}
build_bundle "$W/obj-x86_64" "$APP/Contents/MacOS/Navi48Metal" -arch x86_64 -mmacosx-version-min=12.0
"$D/check-parts.sh" "$W/obj-x86_64" "$APP/Contents/MacOS/Navi48Metal"
xattr -cr "$APP"
codesign --force --sign - "$APP/Contents/Resources/libvulkan_radeon.dylib"
codesign --force --sign - "$APP/Contents/Resources/libn48xlate.dylib"
codesign --force --sign - "$APP"
# arm64 build of the same source: compile/link sanity only (there is no Rosetta here to load x86_64); never install it.
build_bundle "$W/obj-arm64" "$B/sanity/Navi48Metal-arm64.NOT-SHIPPED" -arch arm64 -mmacosx-version-min=12.0   # the shipped deployment target (a newer one turns deprecations into errors)
"$D/check-parts.sh" "$W/obj-arm64" "$B/sanity/Navi48Metal-arm64.NOT-SHIPPED"
codesign --verify --strict -v "$APP"
tar --no-xattrs --no-mac-metadata -C "$W" -cf "$B/Navi48Metal.bundle.tar" Navi48Metal.bundle 2>/dev/null || \
  tar --no-xattrs -C "$W" -cf "$B/Navi48Metal.bundle.tar" Navi48Metal.bundle
file "$APP/Contents/MacOS/Navi48Metal"
echo "built (lazy=$LAZY 9d=$F9D): $APP  and  $B/Navi48Metal.bundle.tar ; install: see README.md (Building)"
