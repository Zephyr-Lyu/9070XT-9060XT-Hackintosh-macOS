#!/bin/sh
# After installing Metal 213 and restarting: every check of this round, in order. Output: ~/rdna4-build/lol-test/verify-213.txt
L=~/rdna4-build/lol-test; O=$L/verify-213.txt; : > $O
v=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' /Library/GPUBundles/Navi48Metal.bundle/Contents/Info.plist); echo "installed Metal $v" | tee -a $O
run() { echo "== $1" | tee -a $O; (cd "$L/$1" && shift && ./Resolve "$@" 2>/dev/null) | tail -${N:-3} | tee -a $O; }
N=50 run mlops
run mlcat; run kpsort; run minmax; run bartest; run icbpos; run xdisp; N=18 run lintex
run msync; run gemm; run icbtg; run bvh; run manybuf
N=60 run suite all
echo "== suite summary: $(grep -c '^PASS' $O) PASS lines, $(grep -c '^FAIL' $O) FAIL lines" | tee -a $O
