#!/bin/sh
# After installing Metal 221 and restarting: OpenCL without any injected library + the Metal suite + Geekbench OpenCL validation.
L=~/rdna4-build/lol-test; O=$L/verify-221.txt; : > $O
v=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' /Library/GPUBundles/Navi48Metal.bundle/Contents/Info.plist); echo "installed Metal $v" | tee -a $O
echo "== OpenCL add (cl1)" | tee -a $O; (cd $L/ocl && ./bin/Resolve 2>/dev/null | grep -E "num args|set |PASS|FAIL") | tee -a $O
echo "== OpenCL CPU-vs-GPU suite" | tee -a $O; (cd $L/ocl/suite && ./Resolve 2>/dev/null | grep -E "^PASS|^FAIL|passed") | tee -a $O
echo "== Metal suite" | tee -a $O; (cd $L/suite && ./Resolve all 2>/dev/null) > $L/suite-221.txt; echo "suite: $(grep -c '^PASS' $L/suite-221.txt) PASS, $(grep -c '^FAIL' $L/suite-221.txt) FAIL" | tee -a $O; grep '^FAIL' $L/suite-221.txt | tee -a $O
R="$L/gbcopy/Geekbench 7.app/Contents/Resources"; G=$L/gb221; rm -rf $G; mkdir -p $G
echo "== Geekbench OpenCL (offline, validation)" | tee -a $O
(cd $G && sandbox-exec -p '(version 1)(allow default)(deny network-outbound (remote ip))' "$R/geekbench_avx2" --gpu OpenCL --save-validation > $G/cl.out 2> $G/cl.err)
echo "   set-arg errors: $(grep -c 'returned -' $G/cl.err), validation failures: $(grep -c 'failed validation' $G/cl.err) $(grep -o 'workload [0-9]* failed' $G/cl.err | tr '\n' ' ')" | tee -a $O
echo "== OpenCL bandwidth / transfers" | tee -a $O; (cd $L/ocl/bench && ./Resolve 1000 2>/dev/null | grep -v N48GL) | tee -a $O; (cd $L/ocl/bench/rw && ./Resolve 2>/dev/null | grep -v N48GL) | tee -a $O
echo "== Metal latency (lat.m)" | tee -a $O; (cd $L/ocl/bench/lat && ./Resolve 2>/dev/null) | tee -a $O
echo "== OpenCL launch+finish x3" | tee -a $O; for i in 1 2 3; do (cd $L/ocl/bench && ./Resolve 20000 2>/dev/null | grep '^B'); done | tee -a $O
