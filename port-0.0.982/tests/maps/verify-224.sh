#!/bin/sh
# After installing Metal 224: Maps (binary archive asked for a specialized function) opens; nothing else changed.
L=~/rdna4-build/lol-test; O=$L/verify-224.txt; : > $O
v=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' /Library/GPUBundles/Navi48Metal.bundle/Contents/Info.plist); echo "installed Metal $v" | tee -a $O
echo "== repro (specialized function + archive)" | tee -a $O; (cd $L/maps && ./Resolve 2>&1 | grep -E "PASS|FAIL|unrecognized" | cut -c1-160) | tee -a $O
echo "== Maps" | tee -a $O; before=$(ls ~/Library/Logs/DiagnosticReports/ | grep -c '^Maps-'); open -a Maps; sleep 20
echo "Maps running: $(pgrep -x Maps >/dev/null && echo yes || echo NO); new Maps crash reports: $(( $(ls ~/Library/Logs/DiagnosticReports/ | grep -c '^Maps-') - before ))" | tee -a $O
echo "== Metal suite" | tee -a $O; (cd $L/suite && ./Resolve all 2>/dev/null) > $L/suite-224.txt; echo "suite: $(grep -c '^PASS' $L/suite-224.txt) PASS, $(grep -c '^FAIL' $L/suite-224.txt) FAIL" | tee -a $O
echo "== OpenCL suite" | tee -a $O; (cd $L/ocl/suite && ./Resolve 2>/dev/null | grep passed) | tee -a $O
