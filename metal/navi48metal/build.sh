#!/bin/zsh
# Build Navi48Metal.bundle (x86_64, ad-hoc signed) into a clean target directory (N48_OUT_DIR / N48_BUILD_DIR / $1,
# or a fresh exclusive temp directory under TMPDIR when omitted).
#   N48_OUT_DIR=/tmp/batch/out build.sh -> Navi48Metal.bundle + Navi48Metal.bundle.tar + sanity/Navi48Metal-arm64.NOT-SHIPPED
#   N48_LAZY=0 build.sh                 -> 9e variant (supportLazyInitialization not YES)
#   N48_9D=0  build.sh                  -> without the 9d feature overrides
# Safety contract:
#   - Never rm -rf a caller-supplied output directory or N48_WORK_DIR.
#   - Reject symlinks, non-empty targets, and targets overlapping source/repo/inputs/system roots.
#   - Stage exclusively inside a self-created mktemp -d work subdirectory and trap-clean ONLY that subdir.
set -euo pipefail

if [ "$#" -gt 1 ]; then
  echo "usage: build.sh [clean-output-dir]" >&2
  exit 1
fi

D="$(cd "$(dirname "$0")" && pwd)"
SRC_CANON="${D:A}"
if REPO_RAW="$(git -C "$D" rev-parse --show-toplevel 2>/dev/null)"; then
  REPO_CANON="${REPO_RAW:A}"
else
  REPO_RAW="$(cd "$D/../.." && pwd)"
  REPO_CANON="${REPO_RAW:A}"
fi
HOME_CANON="${HOME:A}"

# Validate caller-supplied output and work directory variables (never silently accept empty strings).
B_EXPLICIT=0
B_RAW=""
if [ -n "${N48_OUT_DIR+x}" ]; then
  [ -n "$N48_OUT_DIR" ] || { echo "build.sh: N48_OUT_DIR is set but empty" >&2; exit 1; }
  B_RAW="$N48_OUT_DIR"; B_EXPLICIT=1
elif [ -n "${N48_BUILD_DIR+x}" ]; then
  [ -n "$N48_BUILD_DIR" ] || { echo "build.sh: N48_BUILD_DIR is set but empty" >&2; exit 1; }
  B_RAW="$N48_BUILD_DIR"; B_EXPLICIT=1
elif [ "$#" -eq 1 ]; then
  [ -n "$1" ] || { echo "build.sh: output directory argument is empty" >&2; exit 1; }
  B_RAW="$1"; B_EXPLICIT=1
fi

WORK_EXPLICIT=0
WORK_RAW=""
if [ -n "${N48_WORK_DIR+x}" ]; then
  [ -n "$N48_WORK_DIR" ] || { echo "build.sh: N48_WORK_DIR is set but empty" >&2; exit 1; }
  WORK_RAW="$N48_WORK_DIR"; WORK_EXPLICIT=1
fi

LAZY="${N48_LAZY:-1}"; F9D="${N48_9D:-1}"
RADV="${N48_RADV_LIB:-$HOME/navi48-native/mesa-mac/build-x86_64/src/amd/vulkan/libvulkan_radeon.dylib}"
M2V="${N48_M2V_DIR:-$D/../../translator/metal2vulkan}"
VKINC="${N48_VK_INC:--I/opt/homebrew/include}"

RADV_CANON="${RADV:A}"
M2V_CANON="${M2V:A}"
CARGO_CANON=""
if [ -n "${CARGO_TARGET_DIR:-}" ]; then
  CARGO_CANON="${CARGO_TARGET_DIR:A}"
fi
XL_PRE_CANON=""
if [ -n "${N48_XLATE_LIB:-}" ]; then
  XL_PRE_CANON="${N48_XLATE_LIB:A}"
elif [ -n "${CARGO_TARGET_DIR:-}" ]; then
  XL_PRE_CANON="${${CARGO_TARGET_DIR%/}/x86_64-apple-darwin/release/libn48xlate.dylib:A}"
else
  XL_PRE_CANON="${${M2V%/}/target/x86_64-apple-darwin/release/libn48xlate.dylib:A}"
fi

# Collect -I<dir> include roots from VKINC so output/work dirs cannot overlap Vulkan headers.
typeset -a VK_INC_DIRS
VK_INC_DIRS=()
_prev_flag=""
for tok in ${=VKINC}; do
  if [ "$_prev_flag" = "-I" ]; then
    VK_INC_DIRS+=("${tok:A}")
    _prev_flag=""
  elif [ "$tok" = "-I" ] || [ "$tok" = "-isystem" ]; then
    _prev_flag="-I"
  elif [[ "$tok" == -I?* ]]; then
    VK_INC_DIRS+=("${${tok#-I}:A}")
  fi
done

paths_overlap() {
  local a="$1" b="$2"
  [ -n "$a" ] && [ -n "$b" ] || return 1
  if [ "$a" = "/" ] || [ "$b" = "/" ]; then return 0; fi
  if [ "$a" = "$b" ]; then return 0; fi
  if [[ "$a" == "${b%/}/"* ]] || [[ "$b" == "${a%/}/"* ]]; then return 0; fi
  return 1
}

path_is_same_or_ancestor() {
  local target="$1" protected="$2"
  [ -n "$target" ] && [ -n "$protected" ] || return 1
  if [ "$target" = "/" ] || [ "$target" = "$protected" ]; then return 0; fi
  if [[ "$protected" == "${target%/}/"* ]]; then return 0; fi
  return 1
}

check_no_overlap_protected() {
  local label="$1" canon="$2" p=""

  for p in /System /Library /usr /bin /sbin /etc /private/etc; do
    if paths_overlap "$canon" "$p"; then
      echo "build.sh: refusing $label ($canon): overlaps protected system path $p" >&2
      return 1
    fi
  done

  local -a protected_roots
  protected_roots=(/ "$HOME_CANON" /Users /tmp /private /private/tmp /var /private/var /var/folders /private/var/folders)
  if [ -n "${TMPDIR:-}" ]; then
    protected_roots+=("${TMPDIR:A}")
  fi
  for p in "${protected_roots[@]}"; do
    if path_is_same_or_ancestor "$canon" "$p"; then
      echo "build.sh: refusing $label ($canon): equals or contains protected root $p" >&2
      return 1
    fi
  done

  local -a protected_inputs
  protected_inputs=("$SRC_CANON" "$REPO_CANON" "$M2V_CANON" "$RADV_CANON" "$XL_PRE_CANON")
  if [ -n "$CARGO_CANON" ]; then
    protected_inputs+=("$CARGO_CANON")
  fi
  for p in "${VK_INC_DIRS[@]}"; do
    protected_inputs+=("$p")
  done
  for p in "${protected_inputs[@]}"; do
    if [ -n "$p" ] && paths_overlap "$canon" "$p"; then
      echo "build.sh: refusing $label ($canon): overlaps source/repo/input path $p" >&2
      return 1
    fi
  done
  return 0
}

# Validate a caller-supplied directory path BEFORE creating/writing anything.
# Sets REPLY to the normalized absolute path and REPLY_CANON to its canonical path.
REPLY=""
REPLY_CANON=""
validate_target_dir() {
  local label="$1" raw="$2"
  if [ -z "$raw" ] || [[ "$raw" == *$'\n'* ]] || [[ "$raw" == *$'\r'* ]]; then
    echo "build.sh: refusing $label: invalid path" >&2
    return 1
  fi

  local abs="${raw:a}"

  # Reject if the target path itself is a symlink (including trailing-slash or broken symlinks).
  if [ -L "$abs" ]; then
    echo "build.sh: refusing $label ($raw): target is a symlink" >&2
    return 1
  fi

  # Reject if any non-system ancestor component is a symlink (prevents redirecting writes into existing data).
  local cur="${abs:h}"
  while [ -n "$cur" ] && [ "$cur" != "/" ]; do
    if [ -L "$cur" ]; then
      case "$cur" in
        /tmp|/var|/etc) ;;
        *)
          echo "build.sh: refusing $label ($raw): traverses symlink ancestor $cur" >&2
          return 1
          ;;
      esac
    fi
    cur="${cur:h}"
  done

  local canon="${abs:A}"
  check_no_overlap_protected "$label" "$canon" || return 1

  if [ -e "$abs" ]; then
    if [ ! -d "$abs" ]; then
      echo "build.sh: refusing $label ($raw): exists and is not a directory" >&2
      return 1
    fi
    local -a existing
    existing=("$abs"/*(DN))
    if [ "${#existing[@]}" -gt 0 ]; then
      echo "build.sh: refusing $label ($raw): target directory is not empty (${#existing[@]} existing item(s))" >&2
      return 1
    fi
  else
    # Verify nearest existing ancestor is a writable directory.
    local anc="${abs:h}"
    while [ ! -e "$anc" ] && [ "$anc" != "/" ]; do
      anc="${anc:h}"
    done
    if [ ! -d "$anc" ] || [ ! -w "$anc" ]; then
      echo "build.sh: refusing $label ($raw): parent path $anc is not a writable directory" >&2
      return 1
    fi
  fi

  REPLY="$abs"
  REPLY_CANON="$canon"
  return 0
}

B_ABS=""
B_CANON=""
if [ "$B_EXPLICIT" -eq 1 ]; then
  validate_target_dir "output directory" "$B_RAW" || exit 1
  B_ABS="$REPLY"
  B_CANON="$REPLY_CANON"
fi

WORK_ABS=""
WORK_CANON=""
if [ "$WORK_EXPLICIT" -eq 1 ]; then
  validate_target_dir "N48_WORK_DIR" "$WORK_RAW" || exit 1
  WORK_ABS="$REPLY"
  WORK_CANON="$REPLY_CANON"
fi

if [ "$B_EXPLICIT" -eq 1 ] && [ "$WORK_EXPLICIT" -eq 1 ]; then
  if paths_overlap "$B_CANON" "$WORK_CANON"; then
    echo "build.sh: refusing output directory ($B_CANON) overlapping N48_WORK_DIR ($WORK_CANON)" >&2
    exit 1
  fi
fi

# Validate input libraries (x86_64 RADV and libn48xlate.dylib).
[ -f "$RADV" ] || { echo "build.sh: RADV dylib not found: $RADV (build Mesa with mesa/*.patch, then set N48_RADV_LIB)" >&2; exit 1; }
[ "$(lipo -archs "$RADV" 2>/dev/null)" = "x86_64" ] || { echo "build.sh: $RADV is not a thin x86_64 library" >&2; exit 1; }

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
  [ -f "$M2V/n48xlate/Cargo.toml" ] || { echo "build.sh: no n48xlate crate at $M2V (set N48_M2V_DIR or N48_XLATE_LIB)" >&2; exit 1; }
  ( cd "$M2V" && PATH="$HOME/.cargo/bin:/opt/homebrew/opt/rustup/bin:/opt/homebrew/bin:$PATH" MACOSX_DEPLOYMENT_TARGET=12.0 cargo build --locked --release -p n48xlate --target x86_64-apple-darwin >&2 ) || { echo "build.sh: cargo build of n48xlate failed" >&2; exit 1; }
  XL="$M2V/target/x86_64-apple-darwin/release/libn48xlate.dylib"
  [ -f "$XL" ] || { echo "build.sh: libn48xlate.dylib not found: $XL" >&2; exit 1; }
fi
[ "$(lipo -archs "$XL" 2>/dev/null)" = "x86_64" ] || { echo "build.sh: $XL is not a thin x86_64 library" >&2; exit 1; }

XL_CANON="${XL:A}"
if [ "$B_EXPLICIT" -eq 1 ] && paths_overlap "$B_CANON" "$XL_CANON"; then
  echo "build.sh: refusing output directory ($B_CANON): overlaps resolved libn48xlate ($XL_CANON)" >&2
  exit 1
fi
if [ "$WORK_EXPLICIT" -eq 1 ] && paths_overlap "$WORK_CANON" "$XL_CANON"; then
  echo "build.sh: refusing N48_WORK_DIR ($WORK_CANON): overlaps resolved libn48xlate ($XL_CANON)" >&2
  exit 1
fi

# Create an exclusive per-build temporary work subdirectory; trap-clean ONLY this self-created subdir.
# Note: in macOS zsh 5.9, `trap ... EXIT` alone does not fire when `set -e` aborts inside a function,
# so trap EXIT + ZERR (idempotently) plus INT/TERM/HUP to guarantee zero leaked work subdirs.
SELF_CREATED_WORK=""
cleanup_work() {
  local w="${SELF_CREATED_WORK:-}"
  SELF_CREATED_WORK=""
  if [ -n "$w" ] && [ -d "$w" ] && [[ "$w" == */navi48metal.run.* ]]; then
    rm -rf -- "$w"
  fi
}
trap cleanup_work EXIT ZERR
trap 'cleanup_work; exit 130' INT
trap 'cleanup_work; exit 143' TERM
trap 'cleanup_work; exit 129' HUP

if [ "$WORK_EXPLICIT" -eq 1 ]; then
  if [ -L "$WORK_ABS" ]; then
    echo "build.sh: refusing N48_WORK_DIR ($WORK_RAW): became a symlink" >&2
    exit 1
  fi
  if [ ! -e "$WORK_ABS" ]; then
    mkdir -p -- "$WORK_ABS"
  fi
  W="$(mktemp -d "${WORK_ABS%/}/navi48metal.run.XXXXXX")"
else
  W_PARENT="${TMPDIR:-/tmp}"
  [ -d "$W_PARENT" ] && [ -w "$W_PARENT" ] || { echo "build.sh: TMPDIR is not a writable directory: $W_PARENT" >&2; exit 1; }
  W="$(mktemp -d "${W_PARENT%/}/navi48metal.run.XXXXXX")"
fi
SELF_CREATED_WORK="$W"

APP="$W/Navi48Metal.bundle"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources" "$W/sanity"
cp "$D/Info.plist" "$APP/Contents/Info.plist"
cp "$RADV" "$APP/Contents/Resources/libvulkan_radeon.dylib"
cp "$XL" "$APP/Contents/Resources/libn48xlate.dylib"
mkdir -p "$APP/Contents/Resources/spvcache"
for f in "$D"/spvcache/*.spv(N) "$D"/spvcache/*.meta.json(N); do
  cat "$f" > "$APP/Contents/Resources/spvcache/${f:t}"
done   # cat, not cp: cp(1) hung forever in lseek on spvcache/eee33f36...meta.json   # 10d SPIR-V cache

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
"$D/check-parts.sh" "$W/obj-x86_64" "$APP/Contents/MacOS/Navi48Metal" x86_64
xattr -cr "$APP"
codesign --force --sign - "$APP/Contents/Resources/libvulkan_radeon.dylib"
codesign --force --sign - "$APP/Contents/Resources/libn48xlate.dylib"
codesign --force --sign - "$APP"

# arm64 build of the same source: compile/link sanity only (there is no Rosetta here to load x86_64); never install it.
build_bundle "$W/obj-arm64" "$W/sanity/Navi48Metal-arm64.NOT-SHIPPED" -arch arm64 -mmacosx-version-min=12.0   # the shipped deployment target (a newer one turns deprecations into errors)
"$D/check-parts.sh" "$W/obj-arm64" "$W/sanity/Navi48Metal-arm64.NOT-SHIPPED" arm64
codesign --verify --strict -v "$APP"

# Pack shippable xattr-free tarball inside the isolated work subdir before publishing to target output dir.
tar --no-xattrs --no-mac-metadata -C "$W" -cf "$W/Navi48Metal.bundle.tar" Navi48Metal.bundle 2>/dev/null || \
  tar --no-xattrs -C "$W" -cf "$W/Navi48Metal.bundle.tar" Navi48Metal.bundle

# Publish strictly into a clean target directory (never rm -rf caller's directory).
if [ "$B_EXPLICIT" -eq 1 ]; then
  validate_target_dir "output directory" "$B_RAW" || exit 1
  B="$REPLY"
  if [ ! -e "$B" ]; then
    mkdir -p -- "$B"
  fi
else
  B_PARENT="${TMPDIR:-/tmp}"
  [ -d "$B_PARENT" ] && [ -w "$B_PARENT" ] || { echo "build.sh: TMPDIR is not a writable directory: $B_PARENT" >&2; exit 1; }
  B="$(mktemp -d "${B_PARENT%/}/navi48metal-out.XXXXXX")"
fi

mkdir -- "$B/sanity"
cp -p -- "$W/Navi48Metal.bundle.tar" "$B/Navi48Metal.bundle.tar"
cp -p -- "$W/sanity/Navi48Metal-arm64.NOT-SHIPPED" "$B/sanity/Navi48Metal-arm64.NOT-SHIPPED"
tar --no-xattrs -C "$B" -xf "$B/Navi48Metal.bundle.tar"
codesign --verify --strict -v "$B/Navi48Metal.bundle"

file "$B/Navi48Metal.bundle/Contents/MacOS/Navi48Metal"
echo "built (lazy=$LAZY 9d=$F9D): $B/Navi48Metal.bundle  and  $B/Navi48Metal.bundle.tar ; install: see README.md (Building)"
