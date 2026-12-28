#!/bin/bash
# Host unit tests of the Navi48 Metal bundle.
#
# Each test-*.c / test-*.m here includes the bundle's n48_*.h logic (and some read
# bundle sources (SOURCES, through n48_test_source.h) to check how they are wired) and runs on any Mac, without the GPU.
#
#   ./run-host-tests.sh          run the maintained tests (exit 1 if any fails)
#   ./run-host-tests.sh --all    also run the tests listed under STALE below
#   ./run-host-tests.sh -v       print each test's full output
set -u
cd "$(dirname "$0")" || exit 2
ALL=0; VERBOSE=0
for a in "$@"; do
  case "$a" in
    --all) ALL=1 ;;
    -v) VERBOSE=1 ;;
    *) echo "usage: $0 [--all] [-v]" >&2; exit 2 ;;
  esac
done

OUT=$(mktemp -d "${TMPDIR:-/tmp}/n48-metal-tests.XXXXXX") || exit 2
trap 'rm -rf "${OUT:?}"' EXIT

CFLAGS=(-O1 -Wall -Wextra -Werror -Wno-missing-field-initializers -pthread -D_GNU_SOURCE -I.)
OBJCFLAGS=(-fobjc-arc -Wall -Wextra -Werror -I. -framework Foundation)

TESTS=(
  test-dispatch.c test-glblit.m
  test-argenc.c test-cblog.c test-cienv.c test-computehazard.c test-crc.c test-dispflip.c test-dplate.c test-down247.c test-drawcache.c
  test-dumpacl.c test-fbcache.c test-fresh250.c test-geom248.c test-geom249.c test-heapalloc.c
  test-hotswap.c test-impcache.c test-mac1.c test-mode-busy.c test-plane.c test-pool.c
  test-t1.c test-psodiag.m test-depth.c test-texdesc.c test-storageview.c test-viewtype.c test-rootflag.c test-gate.c test-hdr302.c test-tonereuse.c test-shadow305.c test-shadow306.c test-lazy307.c
  test-setcache.c test-heapseen.c test-census.m test-intfmt.c test-ioalias.c test-ledger.c
  test-argenc-desc.c test-m6route.c test-m6x.c test-scaled298.c test-metacheck.m test-newsurf.c test-occ.c test-shadowtoken.c test-spvrefl.c test-spvcanon.c test-switchfile.c test-texmemo.c test-xlate.c test-xlate-linked.c
)

# Tests whose expectations predate later bundle builds go here until they are updated
# (they build; their failures are known). None at present: keep it that way by updating
# a test's source pins in the same change that moves the code they match.
STALE=()

# Not run here:
#   test-xlate-corpus.c, test-xlate-linked-real.{c,m}  need a built libn48xlate.dylib and AIR inputs
#   test-vkdepth.c, test-vkimage.c                     need a Vulkan loader and a GPU
#   test-intclear-semantics.m, test-occlusion-semantics.m, test-airrefl-cl.m
#                                                      run real Metal work on the default GPU
#   test-airrefl.m                                     needs a capture helper kept outside the tree

pass=0; fail=0
run_one() {
  local t=$1 name=${1%.*} extra=() log exe
  exe="$OUT/$name"; log="$OUT/$name.log"
  [ "$name" = test-xlate ] && extra=(-DN48X_TESTHOOKS)
  [ "$name" = test-glblit ] && extra=(-framework Metal)
  [ "$name" = test-shadowtoken ] && extra=(-framework IOSurface -framework CoreFoundation)
  [ "$name" = test-setcache ] && extra=(-O2 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
  [ "$name" = test-spvrefl ] && extra=(-g -fsanitize=address,undefined -fno-sanitize-recover=undefined)   # a read outside the module must stop the test
  case "$t" in
    *.m) clang "${OBJCFLAGS[@]}" ${extra[@]+"${extra[@]}"} -o "$exe" "$t" > "$log" 2>&1 ;;
    *)   cc "${CFLAGS[@]}" ${extra[@]+"${extra[@]}"} -o "$exe" "$t" > "$log" 2>&1 ;;
  esac || { printf 'BUILD FAIL  %s\n' "$t"; sed 's/^/    /' "$log" | head -20; fail=$((fail + 1)); return 0; }
  if "$exe" . >> "$log" 2>&1; then
    printf 'pass        %s\n' "$t"; pass=$((pass + 1))
  else
    printf 'FAIL        %s\n' "$t"; /usr/bin/grep -m5 -i 'fail' "$log" | sed 's/^/    /'
    fail=$((fail + 1))
  fi
  [ "$VERBOSE" = 1 ] && sed 's/^/    /' "$log"
  return 0
}

for t in "${TESTS[@]}"; do run_one "$t"; done
if [ "$ALL" = 1 ]; then
  echo "--- stale tests (known failures) ---"
  for t in ${STALE[@]+"${STALE[@]}"}; do run_one "$t"; done
fi

run_reverify_cli() {
  local cli="$OUT/n48-reverify-one" log="$OUT/n48-reverify-one.log" work="$OUT/reverify-e2e"
  if ! cc -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers -pthread -I. -o "$cli" n48-reverify-one.c > "$log" 2>&1; then
    printf 'BUILD FAIL  n48-reverify-one.c\n'; sed 's/^/    /' "$log" | head -20; fail=$((fail + 1)); return 0
  fi
  mkdir -p "$work/1111111111111111"
  local sha_a="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
  local sha_b="bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
  # 1. --help must succeed and include required flags + isolated example
  if ! "$cli" --help >> "$log" 2>&1 || ! /usr/bin/grep -q -- '--sample-count' "$log" || ! /usr/bin/grep -q -- '--spirv-val' "$log"; then
    printf 'FAIL        n48-reverify-one.c (--help)\n'; fail=$((fail + 1)); return 0
  fi
  # 2. Invalid CLI args must exit 2
  local rc=0; "$cli" --sha bad --dir "$work/1111111111111111" --air "$work/missing.air" >> "$log" 2>&1 || rc=$?
  if [ "$rc" != 2 ]; then
    printf 'FAIL        n48-reverify-one.c (bad args rc=%s)\n' "$rc"; fail=$((fail + 1)); return 0
  fi
  # 3. End-to-end against real libn48xlate.dylib + spirv-val when installed on host (read-only invocation)
  if [ -f /usr/local/navi48/libn48xlate.dylib ] && [ -x /usr/local/navi48/spirv-val ]; then
    printf 'stopped automatic retries after 3 unexplained terminations under this key\n' > "$work/1111111111111111/$sha_a.crash"
    printf 'stopped automatic retries after 3 unexplained terminations under this key\n' > "$work/1111111111111111/$sha_b.crash"
    printf 'CORRUPT_AIR_INPUT' > "$work/bad.air"
    rc=0
    "$cli" --dir "$work/1111111111111111" --sha "$sha_a" --air "$work/bad.air" --name test_add --stage kernel \
      --dylib /usr/local/navi48/libn48xlate.dylib --spirv-val /usr/local/navi48/spirv-val --sample-count 0 >> "$log" 2>&1 || rc=$?
    if [ "$rc" = 0 ] || [ ! -f "$work/1111111111111111/$sha_a.crash" ] || [ -f "$work/1111111111111111/$sha_a.pub" ]; then
      printf 'FAIL        n48-reverify-one.c (bad AIR did not preserve quarantine)\n'; fail=$((fail + 1)); return 0
    fi
    # Assemble real AIR bitcode using OS GPUCompiler libLLVM (read-only) and verify failure (stage mismatch) + success (quarantine lifted)
    cat > "$OUT/gen_air.c" <<'EOF'
#define _DARWIN_C_SOURCE
#include <stdio.h>
#include <string.h>
#include <dlfcn.h>
#include "n48_xlate.h"
static const char *KLL =
"target triple = \"air64_v28-apple-macosx15.0.0\"\n"
"define void @test_add(ptr addrspace(1) %out) {\n"
"entry:\n"
"  store i32 42, ptr addrspace(1) %out, align 4\n"
"  ret void\n"
"}\n"
"!air.kernel = !{!0}\n"
"!0 = !{ptr @test_add, !1, !2}\n"
"!1 = !{}\n"
"!2 = !{!3}\n"
"!3 = !{i32 0, !\"air.buffer\", !\"air.buffer_size\", i32 4, !\"air.location_index\", i32 0, i32 1, !\"air.read_write\", !\"air.arg_type_name\", !\"uint\", !\"air.arg_name\", !\"out\"}\n";
int main(int argc, char **argv) {
    if (argc < 2) return 2;
    n48x_reader rd; char err[256] = "";
    if (n48x_reader_load(&rd, N48X_GPUC_BASE, NULL, err, sizeof err) != 0) return 3;
    int (*ParseIR)(void *, void *, void **, char **) = dlsym(rd.h, "LLVMParseIRInContext");
    void *(*WriteBC)(void *) = dlsym(rd.h, "LLVMWriteBitcodeToMemoryBuffer");
    const char *(*BufStart)(void *) = dlsym(rd.h, "LLVMGetBufferStart");
    size_t (*BufSize)(void *) = dlsym(rd.h, "LLVMGetBufferSize");
    if (!ParseIR || !WriteBC || !BufStart || !BufSize) return 4;
    void *ctx = rd.ContextCreate();
    if (rd.SetOpaquePointers) rd.SetOpaquePointers(ctx, 1);
    void *mb = rd.CreateMemoryBufferWithMemoryRangeCopy(KLL, strlen(KLL), "k.ll");
    void *mod = NULL; char *msg = NULL;
    if (ParseIR(ctx, mb, &mod, &msg) != 0) return 5;
    void *bc = WriteBC(mod);
    FILE *f = fopen(argv[1], "wb");
    if (!f) return 6;
    fwrite(BufStart(bc), 1, BufSize(bc), f);
    fclose(f);
    rd.DisposeMemoryBuffer(bc); rd.DisposeModule(mod); rd.ContextDispose(ctx);
    return 0;
}
EOF
    if cc -O1 -I. -o "$OUT/gen_air" "$OUT/gen_air.c" >> "$log" 2>&1 && "$OUT/gen_air" "$work/ok.air" >> "$log" 2>&1; then
      local real_sha
      real_sha=$(shasum -a 256 "$work/ok.air" | awk '{print $1}')
      printf 'stopped automatic retries after 3 unexplained terminations under this key\n' > "$work/1111111111111111/$real_sha.crash"
      # 3a. Mismatched --sha (valid AIR under wrong quarantined key) MUST fail and preserve quarantine!
      rc=0
      "$cli" --dir "$work/1111111111111111" --sha "$sha_a" --air "$work/ok.air" --name test_add --stage kernel \
        --dylib /usr/local/navi48/libn48xlate.dylib --spirv-val /usr/local/navi48/spirv-val --sample-count 0 >> "$log" 2>&1 || rc=$?
      if [ "$rc" = 0 ] || [ ! -f "$work/1111111111111111/$sha_a.crash" ] || [ -f "$work/1111111111111111/$sha_a.pub" ]; then
        printf 'FAIL        n48-reverify-one.c (key mismatch did not preserve quarantine)\n'; fail=$((fail + 1)); return 0
      fi
      # 3b. Inconsistent --sample-count > 0 for kernel stage MUST fail!
      rc=0
      "$cli" --dir "$work/1111111111111111" --sha "$real_sha" --air "$work/ok.air" --name test_add --stage kernel \
        --dylib /usr/local/navi48/libn48xlate.dylib --spirv-val /usr/local/navi48/spirv-val --sample-count 4 >> "$log" 2>&1 || rc=$?
      if [ "$rc" = 0 ] || [ ! -f "$work/1111111111111111/$real_sha.crash" ] || [ -f "$work/1111111111111111/$real_sha.pub" ]; then
        printf 'FAIL        n48-reverify-one.c (kernel sample-count mismatch did not fail)\n'; fail=$((fail + 1)); return 0
      fi
      # 3c. --verify-dir-key against synthetic 1111111111111111 MUST fail!
      rc=0
      "$cli" --dir "$work/1111111111111111" --sha "$real_sha" --air "$work/ok.air" --name test_add --stage kernel \
        --dylib /usr/local/navi48/libn48xlate.dylib --spirv-val /usr/local/navi48/spirv-val --sample-count 0 --verify-dir-key >> "$log" 2>&1 || rc=$?
      if [ "$rc" = 0 ] || [ ! -f "$work/1111111111111111/$real_sha.crash" ] || [ -f "$work/1111111111111111/$real_sha.pub" ]; then
        printf 'FAIL        n48-reverify-one.c (dir key mismatch did not fail)\n'; fail=$((fail + 1)); return 0
      fi
      # 3c-2. Path-canonicalization bypasses under com.navi48.xlate-v2/1111111111111111 (absolute, relative ./<ver>, '.', trailing '/.', parent symlink, symlink leaf + '/.') MUST ALL fail and preserve quarantine!
      mkdir -p "$work/com.navi48.xlate-v2/1111111111111111"
      ln -s "$work/com.navi48.xlate-v2" "$work/alias-parent"
      ln -s "$work/1111111111111111" "$work/sym-leaf"
      printf 'stopped automatic retries after 3 unexplained terminations under this key\n' > "$work/com.navi48.xlate-v2/1111111111111111/$real_sha.crash"
      for mode in abs rel dot traildot alias symdot; do
        rc=0
        case "$mode" in
          abs)      "$cli" --dir "$work/com.navi48.xlate-v2/1111111111111111" --sha "$real_sha" --air "$work/ok.air" --name test_add --stage kernel --dylib /usr/local/navi48/libn48xlate.dylib --spirv-val /usr/local/navi48/spirv-val --sample-count 0 >> "$log" 2>&1 || rc=$? ;;
          rel)      (cd "$work/com.navi48.xlate-v2" && "$cli" --dir "./1111111111111111" --sha "$real_sha" --air "$work/ok.air" --name test_add --stage kernel --dylib /usr/local/navi48/libn48xlate.dylib --spirv-val /usr/local/navi48/spirv-val --sample-count 0) >> "$log" 2>&1 || rc=$? ;;
          dot)      (cd "$work/com.navi48.xlate-v2/1111111111111111" && "$cli" --dir "." --sha "$real_sha" --air "$work/ok.air" --name test_add --stage kernel --dylib /usr/local/navi48/libn48xlate.dylib --spirv-val /usr/local/navi48/spirv-val --sample-count 0) >> "$log" 2>&1 || rc=$? ;;
          traildot) "$cli" --dir "$work/com.navi48.xlate-v2/1111111111111111/." --sha "$real_sha" --air "$work/ok.air" --name test_add --stage kernel --dylib /usr/local/navi48/libn48xlate.dylib --spirv-val /usr/local/navi48/spirv-val --sample-count 0 >> "$log" 2>&1 || rc=$? ;;
          alias)    "$cli" --dir "$work/alias-parent/1111111111111111" --sha "$real_sha" --air "$work/ok.air" --name test_add --stage kernel --dylib /usr/local/navi48/libn48xlate.dylib --spirv-val /usr/local/navi48/spirv-val --sample-count 0 >> "$log" 2>&1 || rc=$? ;;
          symdot)   "$cli" --dir "$work/sym-leaf/." --sha "$real_sha" --air "$work/ok.air" --name test_add --stage kernel --dylib /usr/local/navi48/libn48xlate.dylib --spirv-val /usr/local/navi48/spirv-val --sample-count 0 >> "$log" 2>&1 || rc=$? ;;
        esac
        if [ "$rc" = 0 ] || [ ! -f "$work/com.navi48.xlate-v2/1111111111111111/$real_sha.crash" ] || [ -f "$work/com.navi48.xlate-v2/1111111111111111/$real_sha.pub" ] || [ -f "$work/1111111111111111/$real_sha.pub" ]; then
          printf 'FAIL        n48-reverify-one.c (path-canonicalization bypass mode=%s rc=%s)\n' "$mode" "$rc"; fail=$((fail + 1)); return 0
        fi
      done
      # 3d. Stage mismatch with matching --sha MUST preserve quarantine!
      rc=0
      "$cli" --dir "$work/1111111111111111" --sha "$real_sha" --air "$work/ok.air" --name test_add --stage vertex \
        --dylib /usr/local/navi48/libn48xlate.dylib --spirv-val /usr/local/navi48/spirv-val --sample-count 0 >> "$log" 2>&1 || rc=$?
      if [ "$rc" = 0 ] || [ ! -f "$work/1111111111111111/$real_sha.crash" ] || [ -f "$work/1111111111111111/$real_sha.pub" ]; then
        printf 'FAIL        n48-reverify-one.c (stage mismatch did not preserve quarantine)\n'; fail=$((fail + 1)); return 0
      fi
      # 3e. Exact matching --sha + AIR + stage PASSES and lifts ONLY real_sha quarantine (leaving sha_a & sha_b intact, and writing NO bare .spv/.meta.json)!
      if ! "$cli" --dir "$work/1111111111111111" --sha "$real_sha" --air "$work/ok.air" --name test_add --stage kernel \
        --dylib /usr/local/navi48/libn48xlate.dylib --spirv-val /usr/local/navi48/spirv-val --sample-count 0 >> "$log" 2>&1; then
        printf 'FAIL        n48-reverify-one.c (real kernel AIR failed)\n'; fail=$((fail + 1)); return 0
      fi
      if [ -f "$work/1111111111111111/$real_sha.crash" ] || [ ! -f "$work/1111111111111111/$sha_a.crash" ] || [ ! -f "$work/1111111111111111/$sha_b.crash" ] || [ ! -f "$work/1111111111111111/$real_sha.pub" ] || [ -f "$work/1111111111111111/$real_sha.spv" ] || [ -f "$work/1111111111111111/$real_sha.meta.json" ]; then
        printf 'FAIL        n48-reverify-one.c (post-success quarantine/pub/no-double-write state invalid)\n'; fail=$((fail + 1)); return 0
      fi
    fi
  fi
  printf 'pass        n48-reverify-one.c\n'; pass=$((pass + 1))
  [ "$VERBOSE" = 1 ] && sed 's/^/    /' "$log"
  return 0
}
run_reverify_cli

echo "metal host tests: $pass passed, $fail failed"
[ "$fail" = 0 ]
