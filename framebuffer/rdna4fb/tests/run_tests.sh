#!/bin/bash
# Host unit tests of the RDNA4FB kernel extension.
#
# Builds every tests/*_test.cpp with the host compiler (address and undefined-behaviour sanitizers on) and runs it.
# Nothing here touches the GPU, the kernel or the installed driver. A new *_test.cpp file runs without being listed.
#
#   tests/run_tests.sh       run the tests (exit 1 if any fails to build or run)
#   tests/run_tests.sh -v    print each test's full output
#
# Needs: clang++ (Xcode Command Line Tools). Run from anywhere.
set -u
cd "$(dirname "$0")/.." || exit 2
VERBOSE=0; [ "${1:-}" = "-v" ] && VERBOSE=1

# test name | why it does not run here
SKIP=(
  "modelist_compat_test|compares against the previous release's modelist.hpp, which is not kept in the tree"
)

OUT=$(mktemp -d "${TMPDIR:-/tmp}/rdna4fb-tests.XXXXXX") || exit 2
trap 'rm -rf "${OUT:?}"' EXIT
# -I . : src/i2cowner.hpp reaches the kernel driver's shared header by a path relative to this folder, as the kext build does
CXXFLAGS=(-std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I src -I .)

pass=0; fail=0; skipped=0
for t in tests/*_test.cpp; do
  n=$(basename "$t" .cpp); why=
  for s in "${SKIP[@]}"; do [ "${s%%|*}" = "$n" ] && why=${s#*|}; done
  if [ -n "$why" ]; then echo "skip  $n ($why)"; skipped=$((skipped + 1)); continue; fi
  if ! clang++ "${CXXFLAGS[@]}" "$t" -o "$OUT/$n" > "$OUT/$n.build" 2>&1; then
    echo "FAIL  $n (does not build)"; sed -n '1,20p' "$OUT/$n.build"; fail=$((fail + 1)); continue
  fi
  if "$OUT/$n" > "$OUT/$n.out" 2>&1; then
    pass=$((pass + 1)); echo "ok    $n: $(tail -1 "$OUT/$n.out")"
    grep '^# skip' "$OUT/$n.out" | sed 's/^# skip/      part skipped/' || true
    [ "$VERBOSE" = 1 ] && cat "$OUT/$n.out"
  else
    echo "FAIL  $n (exit $?)"; tail -20 "$OUT/$n.out"; fail=$((fail + 1))
  fi
done
echo "RDNA4FB host tests: $pass passed, $fail failed, $skipped skipped"
[ "$fail" = 0 ] && [ "$pass" -gt 0 ]
