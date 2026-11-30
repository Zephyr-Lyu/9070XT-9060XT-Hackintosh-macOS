#!/bin/zsh
# retrans.sh <lib> <dir of <sha>.bc> <xlate cache dir>: translates each bitcode with <lib> (xl.py) and installs <sha>.spv/.meta.json in the cache
LIB=$1; BC=$2; CACHE=$3; T=$(mktemp -d)
python3 -I ~/rdna4-build/lol-test/ocl/tools/xl2.py "$LIB" "$T" $BC/*.bc | grep -v " ok" | head -20
n=0; for f in $T/*.spv; do b=${f:t:r}; sha=${b}; [ -f "$T/$b.meta.json" ] || continue
  rm -f "$CACHE/$sha.spv" "$CACHE/$sha.meta.json" "$CACHE/$sha.fail" "$CACHE/$sha.crash"; cp "$f" "$CACHE/$sha.spv"; cp "$T/$b.meta.json" "$CACHE/$sha.meta.json"; n=$((n+1)); done
echo "installed $n translations into $CACHE"; rm -rf $T
