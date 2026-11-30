#!/bin/sh
# After installing Metal 214 and restarting: every check of this round, in order. Output: ~/rdna4-build/lol-test/verify-214.txt
L=~/rdna4-build/lol-test; O=$L/verify-214.txt; : > $O
v=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' /Library/GPUBundles/Navi48Metal.bundle/Contents/Info.plist); echo "installed Metal $v" | tee -a $O
run() { echo "== $1" | tee -a $O; (cd "$L/$1" && shift && ./Resolve "$@" 2>/dev/null) | tail -${N:-3} | tee -a $O; }
N=50 run mlops
run mlcat; run kpsort; run minmax; run bartest; run icbpos; run xdisp; N=18 run lintex
run msync; run gemm; run icbtg; run bvh; run manybuf
N=60 run suite all
echo "== suite summary: $(grep -c '^PASS' $O) PASS lines, $(grep -c '^FAIL' $O) FAIL lines" | tee -a $O
# Metal 214: twins for every application that keeps the Managed contract (run as "Resolve", no Adobe name): expect ~0.015 ms after the mark
echo "== twin214" | tee -a $O; (cd $L/twin214 && ./Resolve 2>/dev/null) | tee -a $O
# Geekbench 7 GPU offline, normal name: workload times (213 normal: Photo Filter 14.7 s, Fluid 43.4 s; Adobe name twins: 8.8 / 18.3 s)
R="$L/gbcopy/Geekbench 7.app/Contents/Resources"; G=$L/gb214; mkdir -p $G
(cd $G && sandbox-exec -p '(version 1)(allow default)(deny network-outbound (remote ip))' "$R/geekbench_avx2" --gpu Metal 2> $G/time.err | perl -MTime::HiRes=time -ne 'BEGIN{$|=1} printf "%.1f %s", time, $_' > $G/time.tl)
echo "== Geekbench workload seconds" | tee -a $O; awk '/Running/{if(p)printf "%-22s %.1f\n",n,$1-p; p=$1; n=$3" "$4} /Uploading/{printf "%-22s %.1f\n",n,$1-p}' $G/time.tl | tee -a $O
# validation (writes the images too, slower)
(cd $G && sandbox-exec -p '(version 1)(allow default)(deny network-outbound (remote ip))' "$R/geekbench_avx2" --gpu Metal --save-visualization --save-validation 2> $G/val.err > $G/val.out)
echo "== Geekbench validation failures: $(grep -c 'failed validation' $G/val.err) (expect 0)" | tee -a $O
