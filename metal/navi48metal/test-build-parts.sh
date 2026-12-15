#!/bin/bash
# test-build-parts.sh — automated safety & regression test suite for:
#   - metal/navi48metal/check-parts.sh (Section 3.5 counterexamples + dual-arch matrix)
#   - metal/navi48metal/build.sh       (Section 3.5 output/work dir protection + sentinel preservation)
#   - metal/navi48metal/fixtures/* & probe-1a-abi.c (Section 5.1 reproducible 1A AIR & ABI checks)
#
# Usage:
#   ./test-build-parts.sh
#   ./test-build-parts.sh --with-e2e <candidate-libn48xlate.dylib> [--radv <libvulkan_radeon.dylib>] [--vk-inc <"-I/path">]
set -euo pipefail

D="$(cd "$(dirname "$0")" && pwd)"
REPO_ROOT="$(git -C "$D" rev-parse --show-toplevel 2>/dev/null || (cd "$D/../.." && pwd))"
CHECK_PARTS="$D/check-parts.sh"
BUILD_SH="$D/build.sh"

E2E_XLATE="${N48_TEST_XLATE_LIB:-}"
E2E_RADV="${N48_RADV_LIB:-/Library/GPUBundles/.Navi48Metal.bundle.real/Contents/Resources/libvulkan_radeon.dylib}"
E2E_VK_INC="${N48_VK_INC:--I/Users/zephyr/hackintosh-for-265k-9070xt/upstream/Vulkan-Headers/include}"

while [ "$#" -gt 0 ]; do
  case "$1" in
    --with-e2e)
      [ "$#" -ge 2 ] || { echo "missing value for --with-e2e" >&2; exit 2; }
      E2E_XLATE="$2"; shift 2
      ;;
    --radv)
      [ "$#" -ge 2 ] || { echo "missing value for --radv" >&2; exit 2; }
      E2E_RADV="$2"; shift 2
      ;;
    --vk-inc)
      [ "$#" -ge 2 ] || { echo "missing value for --vk-inc" >&2; exit 2; }
      E2E_VK_INC="$2"; shift 2
      ;;
    --help|-h)
      echo "usage: $0 [--with-e2e <libn48xlate.dylib>] [--radv <libvulkan_radeon.dylib>] [--vk-inc <-I/path>]"
      exit 0
      ;;
    *)
      echo "unknown argument: $1" >&2; exit 2
      ;;
  esac
done

TMP="$(mktemp -d "${TMPDIR:-/tmp}/n48-build-parts-test.XXXXXX")"
trap 'if [ -n "${TMP:-}" ] && [ -d "$TMP" ]; then rm -rf -- "$TMP"; fi' EXIT

PASS=0
FAIL=0

ok() {
  printf 'PASS  %s\n' "$1"
  PASS=$((PASS + 1))
}

fail() {
  printf 'FAIL  %s\n' "$1" >&2
  FAIL=$((FAIL + 1))
}

expect_zero() {
  local name="$1"; shift
  local log="$TMP/last.log"
  if "$@" >"$log" 2>&1; then
    ok "$name"
  else
    local rc=$?
    fail "$name (expected rc=0, got rc=$rc)"
    sed 's/^/      /' "$log" >&2
  fi
}

expect_nonzero() {
  local name="$1"; shift
  local log="$TMP/last.log"
  if "$@" >"$log" 2>&1; then
    fail "$name (expected non-zero, got rc=0)"
    sed 's/^/      /' "$log" >&2
  else
    ok "$name"
  fi
}

sentinel_sig() {
  local f="$1"
  [ -f "$f" ] || { echo "MISSING:$f"; return 1; }
  local h ino
  h="$(shasum -a 256 "$f" | awk '{print $1}')"
  ino="$(stat -f '%i' "$f")"
  echo "${ino}:${h}"
}

assert_sentinel_intact() {
  local label="$1" f="$2" before="$3"
  local after
  if ! after="$(sentinel_sig "$f")"; then
    fail "$label (sentinel MISSING: $f)"
    return 1
  fi
  if [ "$after" != "$before" ]; then
    fail "$label (sentinel MUTATED: before=$before after=$after)"
    return 1
  fi
  ok "$label (sentinel intact)"
}

echo "=== Section 1: check-parts.sh Counterexample & Dual-Arch Tests ==="

# 1A. Auditor parts.sh exact scenarios (valid=0, missing_binary!=0, invalid_object!=0)
PDIR="$TMP/parts-counterexample"
mkdir -p "$PDIR/obj"
printf 'static int one; __attribute__((visibility("hidden"))) int get_one(void) {return ++one;}\n' > "$PDIR/demo.c"
clang -c "$PDIR/demo.c" -o "$PDIR/obj/a.o"
clang -dynamiclib "$PDIR/obj/a.o" -o "$PDIR/valid.dylib"

expect_zero    "check-parts: parts.sh valid"          /bin/zsh "$CHECK_PARTS" "$PDIR/obj" "$PDIR/valid.dylib"
expect_nonzero "check-parts: parts.sh missing_binary" /bin/zsh "$CHECK_PARTS" "$PDIR/obj" "$PDIR/absent.dylib"
: > "$PDIR/obj/empty.o"
expect_nonzero "check-parts: parts.sh invalid_object (0-byte empty.o)" /bin/zsh "$CHECK_PARTS" "$PDIR/obj" "$PDIR/valid.dylib"
rm -f "$PDIR/obj/empty.o"

# 1B. Empty dir, missing dir, empty binary, garbage binary/object, truncated Mach-O, wrong filetype
mkdir -p "$TMP/empty-obj"
expect_nonzero "check-parts: empty object dir"   /bin/zsh "$CHECK_PARTS" "$TMP/empty-obj" "$PDIR/valid.dylib"
expect_nonzero "check-parts: missing object dir" /bin/zsh "$CHECK_PARTS" "$TMP/no-such-obj-dir" "$PDIR/valid.dylib"

: > "$TMP/empty.dylib"
expect_nonzero "check-parts: 0-byte empty binary" /bin/zsh "$CHECK_PARTS" "$PDIR/obj" "$TMP/empty.dylib"

printf 'not a macho binary\n' > "$TMP/garbage.dylib"
expect_nonzero "check-parts: non-Mach-O garbage binary" /bin/zsh "$CHECK_PARTS" "$PDIR/obj" "$TMP/garbage.dylib"

head -c 64 "$PDIR/valid.dylib" > "$TMP/trunc.dylib"
expect_nonzero "check-parts: truncated Mach-O binary (nm -gU fails)" /bin/zsh "$CHECK_PARTS" "$PDIR/obj" "$TMP/trunc.dylib"

mkdir -p "$TMP/bad-garbage-obj"
cp "$PDIR/obj/a.o" "$TMP/bad-garbage-obj/a.o"
printf 'not a macho object\n' > "$TMP/bad-garbage-obj/corrupt.o"
expect_nonzero "check-parts: non-Mach-O garbage .o" /bin/zsh "$CHECK_PARTS" "$TMP/bad-garbage-obj" "$PDIR/valid.dylib"

mkdir -p "$TMP/bad-trunc-obj"
cp "$PDIR/obj/a.o" "$TMP/bad-trunc-obj/a.o"
head -c 64 "$PDIR/obj/a.o" > "$TMP/bad-trunc-obj/trunc.o"
expect_nonzero "check-parts: truncated Mach-O .o (nm -m fails)" /bin/zsh "$CHECK_PARTS" "$TMP/bad-trunc-obj" "$PDIR/valid.dylib"

mkdir -p "$TMP/multi-bad-obj"
printf 'not macho 1\n' > "$TMP/multi-bad-obj/bad1.o"
head -c 64 "$PDIR/obj/a.o" > "$TMP/multi-bad-obj/bad2.o"
expect_nonzero "check-parts: multiple invalid .o files checked cleanly without early TMPW cleanup" \
  /bin/zsh "$CHECK_PARTS" "$TMP/multi-bad-obj" "$PDIR/valid.dylib"

mkdir -p "$TMP/bad-ftype-obj"
cp "$PDIR/valid.dylib" "$TMP/bad-ftype-obj/fake.o"
expect_nonzero "check-parts: dylib disguised as .o rejected" /bin/zsh "$CHECK_PARTS" "$TMP/bad-ftype-obj" "$PDIR/valid.dylib"
expect_nonzero "check-parts: .o passed as linked binary rejected" /bin/zsh "$CHECK_PARTS" "$PDIR/obj" "$PDIR/obj/a.o"

# 1C. Full dual-arch matrix (x86_64 and arm64): valid, wrong arch, duplicate __bss/__data/__thread_*, exported C symbol
cat > "$TMP/part1_ok.m" <<'EOF'
#import <Foundation/Foundation.h>
static const int ro_tbl[] = { 1, 2, 3 };
static const char *const ro_ptrs[] = { "alpha", "beta" };
__attribute__((visibility("hidden"))) int n48_shared_counter = 1;
@interface N48TestDummy : NSObject
@end
@implementation N48TestDummy
@end
__attribute__((visibility("hidden"))) int part1_fn(void) {
    return ++n48_shared_counter + ro_tbl[0] + (int)ro_ptrs[0][0];
}
EOF
cat > "$TMP/part2_ok.m" <<'EOF'
#import <Foundation/Foundation.h>
static const int ro_tbl[] = { 1, 2, 3 };
static const char *const ro_ptrs[] = { "alpha", "beta" };
__attribute__((visibility("hidden"))) extern int n48_shared_counter;
__attribute__((visibility("hidden"))) int part2_fn(void) {
    return n48_shared_counter + ro_tbl[1] + (int)ro_ptrs[1][0];
}
EOF

for arch in x86_64 arm64; do
  other_arch="arm64"
  [ "$arch" = "arm64" ] && other_arch="x86_64"
  AD="$TMP/arch-$arch"
  mkdir -p "$AD/ok" "$AD/dup-bss" "$AD/dup-data" "$AD/dup-tls-bss" "$AD/dup-tls-data" "$AD/exp"

  clang -arch "$arch" -mmacosx-version-min=12.0 -fobjc-arc -O2 -c "$TMP/part1_ok.m" -o "$AD/ok/part1.o"
  clang -arch "$arch" -mmacosx-version-min=12.0 -fobjc-arc -O2 -c "$TMP/part2_ok.m" -o "$AD/ok/part2.o"
  clang -arch "$arch" -mmacosx-version-min=12.0 -fobjc-arc -bundle -framework Foundation \
    -o "$AD/ok.bundle" "$AD/ok/part1.o" "$AD/ok/part2.o"

  expect_zero    "check-parts ($arch): valid bundle + ObjC class + ro const + hidden shared" \
    /bin/zsh "$CHECK_PARTS" "$AD/ok" "$AD/ok.bundle" "$arch"
  expect_zero    "check-parts ($arch): valid bundle (2-arg arch inference)" \
    /bin/zsh "$CHECK_PARTS" "$AD/ok" "$AD/ok.bundle"
  expect_nonzero "check-parts ($arch): expected-arch mismatch ($other_arch)" \
    /bin/zsh "$CHECK_PARTS" "$AD/ok" "$AD/ok.bundle" "$other_arch"

  # Duplicate __DATA,__bss
  printf 'static int dup_bss; __attribute__((visibility("hidden"))) int f1(void){return ++dup_bss;}\n' > "$AD/db1.c"
  printf 'static int dup_bss; __attribute__((visibility("hidden"))) int f2(void){return ++dup_bss;}\n' > "$AD/db2.c"
  clang -arch "$arch" -mmacosx-version-min=12.0 -O2 -c "$AD/db1.c" -o "$AD/dup-bss/a.o"
  clang -arch "$arch" -mmacosx-version-min=12.0 -O2 -c "$AD/db2.c" -o "$AD/dup-bss/b.o"
  clang -arch "$arch" -mmacosx-version-min=12.0 -bundle -o "$AD/dup-bss.bundle" "$AD/dup-bss/a.o" "$AD/dup-bss/b.o"
  expect_nonzero "check-parts ($arch): duplicate __DATA,__bss rejected" \
    /bin/zsh "$CHECK_PARTS" "$AD/dup-bss" "$AD/dup-bss.bundle" "$arch"

  # Duplicate __DATA,__data
  printf 'static int dup_data = 11; __attribute__((visibility("hidden"))) int f1(void){return ++dup_data;}\n' > "$AD/dd1.c"
  printf 'static int dup_data = 11; __attribute__((visibility("hidden"))) int f2(void){return ++dup_data;}\n' > "$AD/dd2.c"
  clang -arch "$arch" -mmacosx-version-min=12.0 -O2 -c "$AD/dd1.c" -o "$AD/dup-data/a.o"
  clang -arch "$arch" -mmacosx-version-min=12.0 -O2 -c "$AD/dd2.c" -o "$AD/dup-data/b.o"
  clang -arch "$arch" -mmacosx-version-min=12.0 -bundle -o "$AD/dup-data.bundle" "$AD/dup-data/a.o" "$AD/dup-data/b.o"
  expect_nonzero "check-parts ($arch): duplicate __DATA,__data rejected" \
    /bin/zsh "$CHECK_PARTS" "$AD/dup-data" "$AD/dup-data.bundle" "$arch"

  # Duplicate __DATA,__thread_bss / __thread_vars
  printf 'static _Thread_local int dup_tb; __attribute__((visibility("hidden"))) int f1(void){return ++dup_tb;}\n' > "$AD/tb1.c"
  printf 'static _Thread_local int dup_tb; __attribute__((visibility("hidden"))) int f2(void){return ++dup_tb;}\n' > "$AD/tb2.c"
  clang -arch "$arch" -mmacosx-version-min=12.0 -O2 -c "$AD/tb1.c" -o "$AD/dup-tls-bss/a.o"
  clang -arch "$arch" -mmacosx-version-min=12.0 -O2 -c "$AD/tb2.c" -o "$AD/dup-tls-bss/b.o"
  clang -arch "$arch" -mmacosx-version-min=12.0 -bundle -o "$AD/dup-tls-bss.bundle" "$AD/dup-tls-bss/a.o" "$AD/dup-tls-bss/b.o"
  expect_nonzero "check-parts ($arch): duplicate __thread_bss rejected" \
    /bin/zsh "$CHECK_PARTS" "$AD/dup-tls-bss" "$AD/dup-tls-bss.bundle" "$arch"

  # Duplicate __DATA,__thread_data / __thread_vars
  printf 'static _Thread_local int dup_td = 5; __attribute__((visibility("hidden"))) int f1(void){return ++dup_td;}\n' > "$AD/td1.c"
  printf 'static _Thread_local int dup_td = 5; __attribute__((visibility("hidden"))) int f2(void){return ++dup_td;}\n' > "$AD/td2.c"
  clang -arch "$arch" -mmacosx-version-min=12.0 -O2 -c "$AD/td1.c" -o "$AD/dup-tls-data/a.o"
  clang -arch "$arch" -mmacosx-version-min=12.0 -O2 -c "$AD/td2.c" -o "$AD/dup-tls-data/b.o"
  clang -arch "$arch" -mmacosx-version-min=12.0 -bundle -o "$AD/dup-tls-data.bundle" "$AD/dup-tls-data/a.o" "$AD/dup-tls-data/b.o"
  expect_nonzero "check-parts ($arch): duplicate __thread_data rejected" \
    /bin/zsh "$CHECK_PARTS" "$AD/dup-tls-data" "$AD/dup-tls-data.bundle" "$arch"

  # Exported C symbol
  printf 'int leaked_export_%s(void) { return 7; }\n' "$arch" > "$AD/exp.c"
  clang -arch "$arch" -mmacosx-version-min=12.0 -O2 -c "$AD/exp.c" -o "$AD/exp/exp.o"
  clang -arch "$arch" -mmacosx-version-min=12.0 -bundle -o "$AD/exp.bundle" "$AD/exp/exp.o"
  expect_nonzero "check-parts ($arch): exported C symbol rejected" \
    /bin/zsh "$CHECK_PARTS" "$AD/exp" "$AD/exp.bundle" "$arch"
done

# Mixed-arch objects and universal fat binary rejected
mkdir -p "$TMP/mixed-obj"
cp "$TMP/arch-x86_64/ok/part1.o" "$TMP/mixed-obj/p1.o"
cp "$TMP/arch-arm64/ok/part2.o" "$TMP/mixed-obj/p2.o"
expect_nonzero "check-parts: mixed x86_64+arm64 objects rejected" \
  /bin/zsh "$CHECK_PARTS" "$TMP/mixed-obj" "$TMP/arch-x86_64/ok.bundle"

lipo -create "$TMP/arch-x86_64/ok.bundle" "$TMP/arch-arm64/ok.bundle" -output "$TMP/fat.bundle"
expect_nonzero "check-parts: universal fat binary rejected when thin expected" \
  /bin/zsh "$CHECK_PARTS" "$TMP/arch-x86_64/ok" "$TMP/fat.bundle" x86_64

echo "=== Section 2: build.sh Output Directory & N48_WORK_DIR Safety Tests ==="

# Create minimal valid thin x86_64 dummy inputs inside disposable temp dir so safety tests
# exercise build.sh's own path guards without touching /Library or running cargo.
IND="$TMP/fake-inputs"
mkdir -p "$IND/vk" "$IND/cargo"
printf 'int stub_dylib(void) { return 0; }\n' > "$IND/stub.c"
clang -arch x86_64 -dynamiclib "$IND/stub.c" -o "$IND/libvulkan_radeon.dylib"
clang -arch x86_64 -dynamiclib "$IND/stub.c" -o "$IND/libn48xlate.dylib"
printf 'radv-sentinel-bytes\n' > "$IND/radv_sibling.sentinel"
S_IND_SIG="$(sentinel_sig "$IND/radv_sibling.sentinel")"

# Disposable batch parent with sibling sentinels
BATCH="$TMP/batch-parent"
mkdir -p "$BATCH/sibling-product" "$BATCH/existing-empty" "$BATCH/dot-only" "$BATCH/pop-work"
printf 'DO-NOT-DELETE-SIBLING-1\n' > "$BATCH/sibling.sentinel"
printf 'DO-NOT-DELETE-SIBLING-2\n' > "$BATCH/sibling-product/nested.sentinel"
printf 'DO-NOT-DELETE-DOTFILE\n'   > "$BATCH/dot-only/.hidden.sentinel"
printf 'DO-NOT-DELETE-WORK\n'      > "$BATCH/pop-work/work.sentinel"
printf 'DO-NOT-DELETE-FILE\n'      > "$BATCH/regular.file"

ln -s "$BATCH/sibling-product" "$TMP/sym-to-populated"
ln -s "$BATCH/existing-empty"  "$TMP/sym-to-empty"

S_SIB1="$(sentinel_sig "$BATCH/sibling.sentinel")"
S_SIB2="$(sentinel_sig "$BATCH/sibling-product/nested.sentinel")"
S_DOT="$(sentinel_sig "$BATCH/dot-only/.hidden.sentinel")"
S_WORK="$(sentinel_sig "$BATCH/pop-work/work.sentinel")"
S_REG="$(sentinel_sig "$BATCH/regular.file")"

run_build_env() {
  env -u N48_OUT_DIR -u N48_BUILD_DIR -u N48_WORK_DIR -u CARGO_TARGET_DIR \
    N48_RADV_LIB="$IND/libvulkan_radeon.dylib" \
    N48_XLATE_LIB="$IND/libn48xlate.dylib" \
    N48_VK_INC="-I$IND/vk" \
    "$@"
}

# 2A. Populated parent / sibling dir via N48_OUT_DIR, N48_BUILD_DIR, and positional $1
expect_nonzero "build.sh: refuses parent dir with sibling files (N48_OUT_DIR)" \
  run_build_env N48_OUT_DIR="$BATCH" /bin/zsh "$BUILD_SH"
assert_sentinel_intact "build.sh: parent N48_OUT_DIR sibling.sentinel" "$BATCH/sibling.sentinel" "$S_SIB1"
assert_sentinel_intact "build.sh: parent N48_OUT_DIR nested.sentinel"  "$BATCH/sibling-product/nested.sentinel" "$S_SIB2"

expect_nonzero "build.sh: refuses parent dir with sibling files (N48_BUILD_DIR)" \
  run_build_env N48_BUILD_DIR="$BATCH" /bin/zsh "$BUILD_SH"
assert_sentinel_intact "build.sh: parent N48_BUILD_DIR sibling.sentinel" "$BATCH/sibling.sentinel" "$S_SIB1"

expect_nonzero "build.sh: refuses parent dir with sibling files (positional \$1)" \
  run_build_env /bin/zsh "$BUILD_SH" "$BATCH"
assert_sentinel_intact "build.sh: positional \$1 sibling.sentinel" "$BATCH/sibling.sentinel" "$S_SIB1"

expect_nonzero "build.sh: refuses dir containing only hidden dotfile" \
  run_build_env N48_OUT_DIR="$BATCH/dot-only" /bin/zsh "$BUILD_SH"
assert_sentinel_intact "build.sh: dot-only .hidden.sentinel" "$BATCH/dot-only/.hidden.sentinel" "$S_DOT"

expect_nonzero "build.sh: refuses regular file as N48_OUT_DIR" \
  run_build_env N48_OUT_DIR="$BATCH/regular.file" /bin/zsh "$BUILD_SH"
assert_sentinel_intact "build.sh: regular.file untouched" "$BATCH/regular.file" "$S_REG"

# 2B. Symlinks (direct, trailing slash, empty target, ancestor traversal)
expect_nonzero "build.sh: refuses symlink to existing populated dir" \
  run_build_env N48_OUT_DIR="$TMP/sym-to-populated" /bin/zsh "$BUILD_SH"
assert_sentinel_intact "build.sh: symlink target nested.sentinel" "$BATCH/sibling-product/nested.sentinel" "$S_SIB2"

expect_nonzero "build.sh: refuses symlink to existing populated dir (trailing slash)" \
  run_build_env N48_OUT_DIR="$TMP/sym-to-populated/" /bin/zsh "$BUILD_SH"
assert_sentinel_intact "build.sh: symlink/ target nested.sentinel" "$BATCH/sibling-product/nested.sentinel" "$S_SIB2"

expect_nonzero "build.sh: refuses symlink to existing empty dir" \
  run_build_env N48_OUT_DIR="$TMP/sym-to-empty" /bin/zsh "$BUILD_SH"

expect_nonzero "build.sh: refuses N48_OUT_DIR traversing symlink ancestor" \
  run_build_env N48_OUT_DIR="$TMP/sym-to-populated/fresh-sub" /bin/zsh "$BUILD_SH"
assert_sentinel_intact "build.sh: symlink ancestor nested.sentinel" "$BATCH/sibling-product/nested.sentinel" "$S_SIB2"

# 2C. Input-overlapping and protected paths
expect_nonzero "build.sh: refuses N48_OUT_DIR=\$SRC" \
  run_build_env N48_OUT_DIR="$D" /bin/zsh "$BUILD_SH"
expect_nonzero "build.sh: refuses N48_OUT_DIR=\$SRC/build (inside repo)" \
  run_build_env N48_OUT_DIR="$D/build" /bin/zsh "$BUILD_SH"
expect_nonzero "build.sh: refuses N48_OUT_DIR=\$REPO_ROOT" \
  run_build_env N48_OUT_DIR="$REPO_ROOT" /bin/zsh "$BUILD_SH"
expect_nonzero "build.sh: refuses N48_OUT_DIR=\$REPO_ROOT/new-subdir" \
  run_build_env N48_OUT_DIR="$REPO_ROOT/new-subdir-should-not-exist" /bin/zsh "$BUILD_SH"
expect_nonzero "build.sh: refuses N48_OUT_DIR=\$M2V" \
  run_build_env N48_OUT_DIR="$REPO_ROOT/translator/metal2vulkan" /bin/zsh "$BUILD_SH"
expect_nonzero "build.sh: refuses N48_OUT_DIR overlapping N48_XLATE_LIB" \
  run_build_env N48_OUT_DIR="$IND/libn48xlate.dylib" /bin/zsh "$BUILD_SH"
expect_nonzero "build.sh: refuses N48_OUT_DIR containing N48_XLATE_LIB & N48_RADV_LIB" \
  run_build_env N48_OUT_DIR="$IND" /bin/zsh "$BUILD_SH"
assert_sentinel_intact "build.sh: input dir sentinel untouched" "$IND/radv_sibling.sentinel" "$S_IND_SIG"
expect_nonzero "build.sh: refuses N48_OUT_DIR overlapping N48_VK_INC" \
  run_build_env N48_OUT_DIR="$IND/vk" /bin/zsh "$BUILD_SH"
expect_nonzero "build.sh: refuses N48_OUT_DIR overlapping CARGO_TARGET_DIR" \
  run_build_env CARGO_TARGET_DIR="$IND/cargo" N48_OUT_DIR="$IND/cargo/sub" /bin/zsh "$BUILD_SH"
expect_nonzero "build.sh: refuses N48_OUT_DIR=/" \
  run_build_env N48_OUT_DIR="/" /bin/zsh "$BUILD_SH"
expect_nonzero "build.sh: refuses N48_OUT_DIR=\$HOME" \
  run_build_env N48_OUT_DIR="$HOME" /bin/zsh "$BUILD_SH"
expect_nonzero "build.sh: refuses N48_OUT_DIR=/tmp" \
  run_build_env N48_OUT_DIR="/tmp" /bin/zsh "$BUILD_SH"
expect_nonzero "build.sh: refuses N48_OUT_DIR under /Library" \
  run_build_env N48_OUT_DIR="/Library/GPUBundles/nope" /bin/zsh "$BUILD_SH"

# 2D. N48_WORK_DIR protection
expect_nonzero "build.sh: refuses populated N48_WORK_DIR" \
  run_build_env N48_OUT_DIR="$TMP/clean-out-1" N48_WORK_DIR="$BATCH/pop-work" /bin/zsh "$BUILD_SH"
assert_sentinel_intact "build.sh: populated N48_WORK_DIR sentinel" "$BATCH/pop-work/work.sentinel" "$S_WORK"
[ ! -e "$TMP/clean-out-1" ] && ok "build.sh: rejected N48_WORK_DIR left clean-out-1 uncreated" || fail "build.sh: created clean-out-1 on bad work dir"

expect_nonzero "build.sh: refuses symlink N48_WORK_DIR" \
  run_build_env N48_OUT_DIR="$TMP/clean-out-2" N48_WORK_DIR="$TMP/sym-to-populated" /bin/zsh "$BUILD_SH"
assert_sentinel_intact "build.sh: symlink N48_WORK_DIR sentinel" "$BATCH/sibling-product/nested.sentinel" "$S_SIB2"

expect_nonzero "build.sh: refuses N48_WORK_DIR overlapping N48_OUT_DIR" \
  run_build_env N48_OUT_DIR="$TMP/clean-out-3" N48_WORK_DIR="$TMP/clean-out-3" /bin/zsh "$BUILD_SH"

expect_nonzero "build.sh: refuses N48_WORK_DIR inside N48_OUT_DIR" \
  run_build_env N48_OUT_DIR="$TMP/clean-out-4" N48_WORK_DIR="$TMP/clean-out-4/work" /bin/zsh "$BUILD_SH"

expect_nonzero "build.sh: refuses N48_WORK_DIR overlapping repo root" \
  run_build_env N48_OUT_DIR="$TMP/clean-out-5" N48_WORK_DIR="$REPO_ROOT/bad-work" /bin/zsh "$BUILD_SH"

# 2E. Empty-string env vars and strict CARGO_TARGET_DIR/N48_XLATE_LIB guards
expect_nonzero "build.sh: refuses empty N48_OUT_DIR" \
  run_build_env N48_OUT_DIR="" /bin/zsh "$BUILD_SH"
expect_nonzero "build.sh: refuses empty N48_WORK_DIR" \
  run_build_env N48_OUT_DIR="$TMP/clean-out-6" N48_WORK_DIR="" /bin/zsh "$BUILD_SH"
expect_nonzero "build.sh: refuses empty N48_XLATE_LIB" \
  env -u N48_OUT_DIR -u N48_BUILD_DIR -u N48_WORK_DIR -u CARGO_TARGET_DIR \
    N48_RADV_LIB="$IND/libvulkan_radeon.dylib" N48_XLATE_LIB="" N48_OUT_DIR="$TMP/clean-out-7" /bin/zsh "$BUILD_SH"
expect_nonzero "build.sh: refuses empty CARGO_TARGET_DIR with unset N48_XLATE_LIB" \
  env -u N48_OUT_DIR -u N48_BUILD_DIR -u N48_WORK_DIR -u N48_XLATE_LIB \
    N48_RADV_LIB="$IND/libvulkan_radeon.dylib" CARGO_TARGET_DIR="" N48_OUT_DIR="$TMP/clean-out-8" /bin/zsh "$BUILD_SH"
expect_nonzero "build.sh: refuses missing dylib in CARGO_TARGET_DIR (no fallback)" \
  env -u N48_OUT_DIR -u N48_BUILD_DIR -u N48_WORK_DIR -u N48_XLATE_LIB \
    N48_RADV_LIB="$IND/libvulkan_radeon.dylib" CARGO_TARGET_DIR="$IND/cargo" N48_OUT_DIR="$TMP/clean-out-9" /bin/zsh "$BUILD_SH"

# 2F. Mid-compile failure inside build_bundle (zsh 5.9 ZERR cleanup regression):
#     pass empty N48_WORK_DIR, nonexistent N48_OUT_DIR, sibling sentinel, and N48_VK_INC pointing to empty dir
#     (missing vulkan/vulkan.h) -> must exit non-zero, leave sibling sentinel untouched, leave N48_OUT_DIR uncreated,
#     and clean up navi48metal.run.* so N48_WORK_DIR remains 100% empty.
MID_PARENT="$TMP/mid-fail-batch"
mkdir -p "$MID_PARENT/empty-work" "$MID_PARENT/empty-vk"
printf 'DO-NOT-DELETE-MID-FAIL-SIBLING\n' > "$MID_PARENT/sibling.sentinel"
S_MID_SIB="$(sentinel_sig "$MID_PARENT/sibling.sentinel")"

expect_nonzero "build.sh: mid-compile failure inside build_bundle exits non-zero" \
  env -u N48_BUILD_DIR -u CARGO_TARGET_DIR \
    N48_OUT_DIR="$MID_PARENT/never-created-out" \
    N48_WORK_DIR="$MID_PARENT/empty-work" \
    N48_RADV_LIB="$IND/libvulkan_radeon.dylib" \
    N48_XLATE_LIB="$IND/libn48xlate.dylib" \
    N48_VK_INC="-I$MID_PARENT/empty-vk" \
    /bin/zsh "$BUILD_SH"
assert_sentinel_intact "build.sh mid-fail: sibling sentinel" "$MID_PARENT/sibling.sentinel" "$S_MID_SIB"
if [ ! -e "$MID_PARENT/never-created-out" ]; then
  ok "build.sh mid-fail: nonexistent N48_OUT_DIR remained uncreated"
else
  fail "build.sh mid-fail: N48_OUT_DIR was created despite compile failure"
fi
if [ -d "$MID_PARENT/empty-work" ] && [ -z "$(ls -A "$MID_PARENT/empty-work")" ]; then
  ok "build.sh mid-fail: N48_WORK_DIR left 100% empty (zero leaked navi48metal.run.*)"
else
  fail "build.sh mid-fail: leftover files in N48_WORK_DIR: $(ls -A "$MID_PARENT/empty-work" 2>&1)"
fi

echo "=== Section 3: Reproducible 1A AIR Fixtures & C ABI Probe ==="

expect_zero "fixtures: SHA256SUMS checksum verification" \
  bash -c "cd '$D/fixtures' && shasum -a 256 -c SHA256SUMS"

PROBE_BIN="$TMP/probe-1a-abi"
expect_zero "probe-1a-abi.c: compiles cleanly with -Wall -Wextra -Werror" \
  cc -O2 -Wall -Wextra -Werror -I"$D" "$D/probe-1a-abi.c" -o "$PROBE_BIN"

expect_zero "fixtures: bswap16_defect.ll deterministic re-assembly matches committed .air" \
  bash -c "'$PROBE_BIN' --assemble '$D/fixtures/bswap16_defect.ll' '$TMP/re_bswap.air' && cmp '$D/fixtures/bswap16_defect.air' '$TMP/re_bswap.air'"

expect_zero "fixtures: sroa_788ae24.ll deterministic re-assembly matches committed .air" \
  bash -c "'$PROBE_BIN' --assemble '$D/fixtures/sroa_788ae24.ll' '$TMP/re_sroa.air' && cmp '$D/fixtures/sroa_788ae24.air' '$TMP/re_sroa.air'"

if [ -n "$E2E_XLATE" ]; then
  echo "=== Section 4: End-to-End build.sh + Candidate 1A ABI Probe ==="

  expect_zero "probe-1a-abi: candidate libn48xlate passes ABI=2, SROA, bswap16, spirv-val" \
    "$PROBE_BIN" "$E2E_XLATE" \
      --bswap "$D/fixtures/bswap16_defect.air" \
      --sroa "$D/fixtures/sroa_788ae24.air"

  E2E_PARENT="$TMP/e2e-batch"
  mkdir -p "$E2E_PARENT"
  printf 'SIBLING-NEXT-TO-E2E\n' > "$E2E_PARENT/sibling.sentinel"
  S_E2E_SIB="$(sentinel_sig "$E2E_PARENT/sibling.sentinel")"

  expect_zero "build.sh: clean end-to-end build with explicit N48_OUT_DIR + N48_WORK_DIR" \
    env -u N48_BUILD_DIR -u CARGO_TARGET_DIR \
      N48_OUT_DIR="$E2E_PARENT/metal-out" \
      N48_WORK_DIR="$E2E_PARENT/metal-work" \
      N48_XLATE_LIB="$E2E_XLATE" \
      N48_RADV_LIB="$E2E_RADV" \
      N48_VK_INC="$E2E_VK_INC" \
      /bin/zsh "$BUILD_SH"

  assert_sentinel_intact "build.sh e2e: sibling sentinel next to output/work" "$E2E_PARENT/sibling.sentinel" "$S_E2E_SIB"

  # Verify N48_WORK_DIR was preserved itself, while its self-created run subdir was trap-cleaned.
  if [ -d "$E2E_PARENT/metal-work" ] && [ -z "$(ls -A "$E2E_PARENT/metal-work")" ]; then
    ok "build.sh e2e: N48_WORK_DIR preserved empty (only self-created run subdir cleaned)"
  else
    fail "build.sh e2e: N48_WORK_DIR missing or leftover temp files remain"
  fi

  expect_zero "build.sh e2e: codesign --verify --strict on published Navi48Metal.bundle" \
    codesign --verify --strict -v "$E2E_PARENT/metal-out/Navi48Metal.bundle"

  expect_zero "probe-1a-abi: packaged bundle libn48xlate passes ABI=2, SROA, bswap16, spirv-val" \
    "$PROBE_BIN" "$E2E_PARENT/metal-out/Navi48Metal.bundle/Contents/Resources/libn48xlate.dylib" \
      --bswap "$D/fixtures/bswap16_defect.air" \
      --sroa "$D/fixtures/sroa_788ae24.air"

  # Re-running build.sh into the same now-populated output dir MUST fail without touching existing tar!
  S_TAR_BEFORE="$(sentinel_sig "$E2E_PARENT/metal-out/Navi48Metal.bundle.tar")"
  expect_nonzero "build.sh e2e: refuses re-building into already-populated N48_OUT_DIR" \
    env -u N48_BUILD_DIR -u CARGO_TARGET_DIR \
      N48_OUT_DIR="$E2E_PARENT/metal-out" \
      N48_XLATE_LIB="$E2E_XLATE" \
      N48_RADV_LIB="$E2E_RADV" \
      N48_VK_INC="$E2E_VK_INC" \
      /bin/zsh "$BUILD_SH"
  assert_sentinel_intact "build.sh e2e: existing Navi48Metal.bundle.tar untouched on refused rebuild" \
    "$E2E_PARENT/metal-out/Navi48Metal.bundle.tar" "$S_TAR_BEFORE"
fi

echo "test-build-parts: $PASS passed, $FAIL failed"
[ "$FAIL" -eq 0 ]
