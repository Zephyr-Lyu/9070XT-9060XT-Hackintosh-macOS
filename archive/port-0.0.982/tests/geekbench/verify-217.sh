#!/bin/sh
# After installing Metal 217 and restarting: every check of this round, in order. Output: ~/rdna4-build/lol-test/verify-217.txt
L=~/rdna4-build/lol-test; O=$L/verify-217.txt; : > $O
v=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' /Library/GPUBundles/Navi48Metal.bundle/Contents/Info.plist); echo "installed Metal $v" | tee -a $O
run() { echo "== $1" | tee -a $O; (cd "$L/$1" && shift && ./Resolve "$@" 2>/dev/null) | tail -${N:-3} | tee -a $O; }
N=50 run mlops
run mlcat; run kpsort; run minmax; run bartest; run icbpos; run xdisp; N=18 run lintex
run msync; run gemm; run icbtg; run bvh; run manybuf
N=60 run suite all
echo "== suite summary: $(grep -c '^PASS' $O) PASS lines, $(grep -c '^FAIL' $O) FAIL lines" | tee -a $O
# Metal 215: textures over buffers share the buffer's memory (linear image). The log must show "LINEAR image" lines; lintex as an Adobe name = twin buffers
for nm in Resolve "Adobe Premiere Pro 2026"; do
  echo "== lintex as '$nm' (Metal 215 alias)" | tee -a $O
  (cd $L/lintex && { [ "$nm" = Resolve ] || cp Resolve "$nm"; } && N48M_STDERR=1 "./$nm" 2> $L/lintex/err215.txt | tail -1) | tee -a $O
  echo "   Metal 215 LINEAR textures: $(grep -c 'Metal 215: texture .*LINEAR' $L/lintex/err215.txt), kept copy path b: $(grep -c 'keeps copy path b' $L/lintex/err215.txt)" | tee -a $O
  grep 'Metal 215' $L/lintex/err215.txt | head -2 | cut -c1-220 | tee -a $O
done
# Metal 214: twins for every application that keeps the Managed contract (run as "Resolve", no Adobe name): expect ~0.015 ms after the mark
echo "== twin214" | tee -a $O; (cd $L/twin214 && ./Resolve 2>/dev/null) | tee -a $O
# Metal 217: repeated compute pipeline creation (216: ~140 us each; expect a few tens of us for "same function" / "new function object")
echo "== psorep (pipeline re-creation)" | tee -a $O; (cd $L/psorep && ./Resolve 2>/dev/null) | tee -a $O
R="$L/gbcopy/Geekbench 7.app/Contents/Resources"; G=$L/gb217; mkdir -p $G
# validation (offline, writes the images)
(cd $G && sandbox-exec -p '(version 1)(allow default)(deny network-outbound (remote ip))' "$R/geekbench_avx2" --gpu Metal --save-visualization --save-validation 2> $G/val.err > $G/val.out)
echo "== Geekbench validation failures: $(grep -c 'failed validation' $G/val.err) (expect 0)" | tee -a $O
# two scored runs, uploaded (the user allowed uploads 23 Nov): result links
for k in 1 2; do (cd $G && "$R/geekbench_avx2" --gpu Metal > $G/up$k.txt 2> $G/up$k.err); echo "== Geekbench run $k: $(grep -o 'https://browser.geekbench.com/v7/gpu/[0-9]*' $G/up$k.txt | head -1)  $(grep 'GPU Score' $G/up$k.txt)" | tee -a $O; done
