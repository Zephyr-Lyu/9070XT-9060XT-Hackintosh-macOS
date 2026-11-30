#!/bin/sh
# After installing Metal 218 and restarting: OpenCL (air.constant / __local reflection) + the usual suite. Output: lol-test/verify-218.txt
L=~/rdna4-build/lol-test; O=$L/verify-218.txt; : > $O
v=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' /Library/GPUBundles/Navi48Metal.bundle/Contents/Info.plist); echo "installed Metal $v" | tee -a $O
echo "== OpenCL add (cl1)" | tee -a $O; (cd $L/ocl && ./bin/Resolve 2>/dev/null | tail -2) | tee -a $O
for k in k_local k_image k_struct k_img3; do echo "== OpenCL $k" | tee -a $O; (cd $L/ocl && HOOK_DIR=/tmp DYLD_INSERT_LIBRARIES=$L/ocl/hook.dylib bin2/Resolve $k 2>&1 | grep -E "^k_|HOOK  [0-9]|Exception" | cut -c1-160) | tee -a $O; done
echo "== suite" | tee -a $O; (cd $L/suite && ./Resolve all 2>/dev/null) > $L/suite-218.txt; echo "suite: $(grep -c '^PASS' $L/suite-218.txt) PASS, $(grep -c '^FAIL' $L/suite-218.txt) FAIL" | tee -a $O; grep '^FAIL' $L/suite-218.txt | tee -a $O
R="$L/gbcopy/Geekbench 7.app/Contents/Resources"; G=$L/gb218; mkdir -p $G
echo "== Geekbench OpenCL (offline)" | tee -a $O
(cd $G && sandbox-exec -p '(version 1)(allow default)(deny network-outbound (remote ip))' "$R/geekbench_avx2" --gpu OpenCL --save-validation > $G/cl.out 2> $G/cl.err; echo "exit $?" >> $G/cl.out)
grep -E "exit|Score|NSRange|Exception" $G/cl.out $G/cl.err | head -5 | tee -a $O
echo "   validation failures: $(grep -c 'failed validation' $G/cl.err)" | tee -a $O
