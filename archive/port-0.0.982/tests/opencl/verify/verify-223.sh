#!/bin/sh
# After installing Metal 223: pieced twins (> 256 MiB), renderer Managed twins in OpenCL processes, plain Metal unchanged.
L=~/rdna4-build/lol-test; O=$L/verify-223.txt; : > $O
v=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' /Library/GPUBundles/Navi48Metal.bundle/Contents/Info.plist); echo "installed Metal $v" | tee -a $O
echo "== 600 MiB OpenCL buffer" | tee -a $O; (cd $L/ocl/bench/big && N48M_STDERR=1 ./Resolve 2>&1 | grep -E "Metal 22[23]|copy kernel|PASS|FAIL|buffers" | cut -c1-170) | tee -a $O
echo "== plain Metal program (expect no Metal 222 line)" | tee -a $O; (cd $L/ocl/bench/lat && N48M_STDERR=1 ./Resolve 1 2000 2>&1 | grep -E "Metal 222|Metal 178: plain|per command" | cut -c1-140) | tee -a $O
echo "== OpenCL suite" | tee -a $O; (cd $L/ocl/suite && ./Resolve 2>/dev/null | grep passed) | tee -a $O
echo "== cl1" | tee -a $O; (cd $L/ocl && ./bin/Resolve 2>/dev/null | grep -E "PASS|FAIL") | tee -a $O
echo "== Metal suite" | tee -a $O; (cd $L/suite && ./Resolve all 2>/dev/null) > $L/suite-223.txt; echo "suite: $(grep -c '^PASS' $L/suite-223.txt) PASS, $(grep -c '^FAIL' $L/suite-223.txt) FAIL" | tee -a $O
R="$L/gbcopy/Geekbench 7.app/Contents/Resources"; G=$L/gb223; rm -rf $G; mkdir -p $G
(cd $G && N48M_STDERR=1 sandbox-exec -p '(version 1)(allow default)(deny network-outbound (remote ip))' "$R/geekbench_avx2" --gpu OpenCL --save-validation > $G/cl.out 2> $G/cl.err)
echo "== Geekbench OpenCL offline: set-arg errors $(grep -c 'returned -' $G/cl.err), validation failures $(grep -c 'failed validation' $G/cl.err); $(grep -c 'Metal 223: no-copy Managed buffer of' $G/cl.err) pieced twins; $(grep -m1 'Metal 222: this process' $G/cl.err | cut -c1-60)" | tee -a $O
