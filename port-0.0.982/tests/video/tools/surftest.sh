#!/bin/sh
# surftest.sh <mode> <file> [pictures]: decode <file> on the hardware decoder with the copy-free mode <mode> and compare every picture's
# hash with the software decoder's. mode = copy (the plug-in copies, /private/tmp/n48va-nosurface) or letters for the switch files /private/tmp/n48va-surf-<letter>
# (a = luma in its page by target address, o = by plane offsets, p = pitch multiples of 16; "-" = the plug-in's built-in set).
# Shows nothing on screen. Leaves the switch files as set (the last mode stays active for new sessions).
T=$HOME/rdna4-build/video10/tools
mode=$1; f=$2; n=${3:-40}
rm -f /private/tmp/n48va-surf-a /private/tmp/n48va-surf-o /private/tmp/n48va-surf-p /private/tmp/n48va-surf-0 /private/tmp/n48va-nosurface
case "$mode" in copy) touch /private/tmp/n48va-nosurface;; -) ;; *) for l in a o p 0; do case "$mode" in *$l*) touch /private/tmp/n48va-surf-$l;; esac; done;; esac
t0=$(date '+%Y-%m-%d %H:%M:%S')
hw=$("$T/run/Resolve" "$f" "$n" "" -q 2>&1); sw=$("$T/vtdec" "$f" "$n" "" -q 2>&1); ref=software
echo "$hw" | grep -q "hardware decoder: yes" || echo "!! hardware run was NOT on the hardware decoder"
if ! echo "$sw" | grep -q "hardware decoder: no"; then
  # no software decoder for this codec (VP9): the reference is the hardware decoder with the plug-in's copy
  touch /private/tmp/n48va-nosurface; sw=$("$T/run/Resolve" "$f" "$n" "" -q 2>&1); rm -f /private/tmp/n48va-nosurface; ref="hardware+copy"
fi
echo "$hw" | sed -n 1p; echo "$hw" | grep "^buffer"
h=$(echo "$hw" | sed -n 's/.*all \([0-9a-f]*\),.*/\1/p'); s=$(echo "$sw" | sed -n 's/.*all \([0-9a-f]*\),.*/\1/p')
echo "hardware: $(echo "$hw" | tail -1)"; echo "$ref: $(echo "$sw" | tail -1)"
[ -n "$h" ] && [ "$h" = "$s" ] && echo "RESULT mode=$mode: SAME PICTURES" || echo "RESULT mode=$mode: DIFFERENT (or failed)"
sleep 1
/usr/bin/log show --start "$t0" --predicate 'subsystem == "com.navi48.va" AND category == "bridge"' --style compact 2>/dev/null | grep -o "N48VA: surface.*" | sort | uniq -c | cut -c1-230
/usr/sbin/ioreg -l -w0 | grep -o '"Navi48,VCNServiceLastReply" = "[^"]*"'
