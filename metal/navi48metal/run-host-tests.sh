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
  test-cblog.c test-cienv.c test-computehazard.c test-crc.c test-dispflip.c test-down247.c test-drawcache.c
  test-dumpacl.c test-fbcache.c test-fresh250.c test-geom248.c test-geom249.c test-heapalloc.c
  test-hotswap.c test-impcache.c test-mac1.c test-mode-busy.c test-plane.c test-pool.c
  test-t1.c test-psodiag.m test-depth.c test-texdesc.c test-rootflag.c test-gate.c
  test-census.m test-intfmt.c test-ioalias.c test-ledger.c
  test-argenc-desc.c test-m6route.c test-m6x.c test-metacheck.m test-occ.c test-shadowtoken.c test-spvrefl.c test-switchfile.c test-xlate.c test-xlate-linked.c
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
  [ "$name" = test-shadowtoken ] && extra=(-framework IOSurface -framework CoreFoundation)
  [ "$name" = test-spvrefl ] && extra=(-g -fsanitize=address,undefined -fno-sanitize-recover=undefined)   # a read outside the module must stop the test
  case "$t" in
    *.m) clang "${OBJCFLAGS[@]}" -o "$exe" "$t" > "$log" 2>&1 ;;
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
echo "metal host tests: $pass passed, $fail failed"
[ "$fail" = 0 ]
