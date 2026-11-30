#!/bin/sh
# After installing Metal 222: a plain Metal program must keep batching (not an OpenCL process); an OpenCL program must switch.
L=~/rdna4-build/lol-test; O=$L/verify-222.txt; : > $O
v=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' /Library/GPUBundles/Navi48Metal.bundle/Contents/Info.plist); echo "installed Metal $v" | tee -a $O
echo "== plain Metal program (expect NO 'Metal 222' line, batching on)" | tee -a $O; (cd $L/ocl/bench/lat && N48M_STDERR=1 ./Resolve 1 3000 2>&1 | grep -E "Metal 222|Metal 178: plain|Metal 204: big|per command" | cut -c1-140) | tee -a $O
echo "== OpenCL program (expect the 'Metal 222' line)" | tee -a $O; (cd $L/ocl && N48M_STDERR=1 ./bin/Resolve 2>&1 | grep -E "Metal 222|PASS|FAIL" | cut -c1-140) | tee -a $O
echo "== OpenCL launch+finish x3" | tee -a $O; for i in 1 2 3; do (cd $L/ocl/bench && ./Resolve 20000 2>/dev/null | grep '^B'); done | tee -a $O
echo "== Metal suite" | tee -a $O; (cd $L/suite && ./Resolve all 2>/dev/null) > $L/suite-222.txt; echo "suite: $(grep -c '^PASS' $L/suite-222.txt) PASS, $(grep -c '^FAIL' $L/suite-222.txt) FAIL" | tee -a $O
R="$L/gbcopy/Geekbench 7.app/Contents/Resources"; G=$L/gb222; rm -rf $G; mkdir -p $G
(cd $G && sandbox-exec -p '(version 1)(allow default)(deny network-outbound (remote ip))' "$R/geekbench_avx2" --gpu OpenCL --save-validation > $G/cl.out 2> $G/cl.err)
echo "== Geekbench OpenCL offline: set-arg errors $(grep -c 'returned -' $G/cl.err), validation failures $(grep -c 'failed validation' $G/cl.err)" | tee -a $O
