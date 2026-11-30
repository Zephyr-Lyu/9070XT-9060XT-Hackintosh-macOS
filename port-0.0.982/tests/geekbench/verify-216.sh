#!/bin/sh
# After installing Metal 216 and restarting: every check of this round, in order. Output: ~/rdna4-build/lol-test/verify-216.txt
L=~/rdna4-build/lol-test; O=$L/verify-216.txt; : > $O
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
# Geekbench 7 GPU offline, normal name: workload times (214: Photo Filter 8.5 s, Fluid 17.5 s, Background Blur 11.1 s, Super Resolution 17.1 s)
R="$L/gbcopy/Geekbench 7.app/Contents/Resources"; G=$L/gb216; mkdir -p $G
(cd $G && sandbox-exec -p '(version 1)(allow default)(deny network-outbound (remote ip))' "$R/geekbench_avx2" --gpu Metal 2> $G/time.err | perl -MTime::HiRes=time -ne 'BEGIN{$|=1} printf "%.1f %s", time, $_' > $G/time.tl)
echo "== Geekbench workload seconds" | tee -a $O; awk '/Running/{if(p)printf "%-22s %.1f\n",n,$1-p; p=$1; n=$3" "$4} /Uploading/{printf "%-22s %.1f\n",n,$1-p}' $G/time.tl | tee -a $O
# validation (writes the images too, slower)
(cd $G && sandbox-exec -p '(version 1)(allow default)(deny network-outbound (remote ip))' "$R/geekbench_avx2" --gpu Metal --save-visualization --save-validation 2> $G/val.err > $G/val.out)
echo "== Geekbench validation failures: $(grep -c 'failed validation' $G/val.err) (expect 0)" | tee -a $O
# Metal 216: MPS convolution kernels without scratch. Background Blur with RADV shader statistics: compute shaders that still use scratch
R="$L/gbcopy/Geekbench 7.app/Contents/Resources"; S=$L/shstat216; mkdir -p $S
(cd $S && (RADV_DEBUG=shaderstats sandbox-exec -p '(version 1)(allow default)(deny network-outbound (remote ip))' "$R/geekbench_avx2" --gpu Metal 2> $S/err.txt | perl -MTime::HiRes=time -ne 'BEGIN{$|=1} printf "%.1f %s", time, $_' > $S/tl.txt) & until grep -q "Running Face Tracking" $S/tl.txt 2>/dev/null; do sleep 1; done; pkill -f "Resources/geekbench_avx2")
echo "== Background Blur shaders with scratch (Metal 215: 16): $(grep -c '^Scratch size: [1-9]' $S/err.txt) of $(grep -c 'SHADER STATS' $S/err.txt)" | tee -a $O
grep '^Scratch size: [1-9]' $S/err.txt | sort | uniq -c | tee -a $O
# A/B: the same timing run with /private/tmp/n48m-nounroll216 (Metal 215 behaviour) for comparison
touch /private/tmp/n48m-nounroll216; G2=$L/gb216off; mkdir -p $G2
(cd $G2 && sandbox-exec -p '(version 1)(allow default)(deny network-outbound (remote ip))' "$R/geekbench_avx2" --gpu Metal 2> $G2/time.err | perl -MTime::HiRes=time -ne 'BEGIN{$|=1} printf "%.1f %s", time, $_' > $G2/time.tl)
rm -f /private/tmp/n48m-nounroll216
echo "== Geekbench workload seconds WITHOUT the 216 unrolling (kill file)" | tee -a $O; awk '/Running/{if(p)printf "%-22s %.1f\n",n,$1-p; p=$1; n=$3" "$4} /Uploading/{printf "%-22s %.1f\n",n,$1-p}' $G2/time.tl | tee -a $O
