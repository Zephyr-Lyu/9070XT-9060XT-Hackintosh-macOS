#!/bin/sh
# 0.1.39 experiment (the variant that takes the device from MTLCopyAllDevices: no WindowServer query): seven tiny Metal tests (each its own process = a NEW session), run as the user right after the resume, while the
# sessions from before the sleep still wait at the door. Each test is cut off after 4 s.
cd $HOME/rdna4-build/lol-test/suite-nows || exit 1
for t in clear solid_and_uv bgra_target depth_test blend sample_filter_mips indexed_and_indirect; do
  echo "== $t $(/bin/date +%H:%M:%S)"
  /usr/bin/perl -e 'alarm 4; exec @ARGV' ./Resolve "$t" 2>&1 | /usr/bin/grep -aE '^(PASS|FAIL|  \[)' | /usr/bin/head -4
  echo "   done $(/bin/date +%H:%M:%S)"
done
