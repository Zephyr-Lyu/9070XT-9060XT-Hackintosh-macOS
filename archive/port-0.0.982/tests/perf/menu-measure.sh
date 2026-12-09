#!/bin/sh
# menu-measure.sh <tag>: quits Rise of the Tomb Raider if it runs, starts it (stderr -> lol-test/rotr/err-<tag>.log), waits for the menu
# scene, then takes three rounds of pass timing + a 3 s sample into lol-test/rotr/bench176/ (files <tag>-N) and prints one line per round.
TAG=$1; B=$HOME/rdna4-build/lol-test; L=$B/rotr/err-$TAG.log; O=$B/rotr/bench176; mkdir -p "$O"
gpid() { ps -axo pid,comm | awk '/MacOS\/Rise of the Tomb Raider$/ {print $1; exit}'; }
if [ -n "$(gpid)" ]; then osascript -e 'tell application "Rise of the Tomb Raider" to quit' >/dev/null 2>&1; n=0; while [ -n "$(gpid)" ] && [ $n -lt 30 ]; do sleep 1; n=$((n+1)); done; sleep 2; fi
touch /private/tmp/n48m-stderr; rm -f /private/tmp/n48m-passtime; : > "$L"
open --stderr "$L" --stdout "$L" "$HOME/Library/Application Support/Steam/steamapps/common/Rise of the Tomb Raider/Rise of the Tomb Raider.app"
n=0; while [ "$(grep -ac 'N48ComputePipelineState 0x' "$L")" -lt 40 ] && [ $n -lt 110 ]; do sleep 1; n=$((n+1)); done
sleep 15
P=$(gpid); I=/private/var/tmp/n48m-frames/$P; mkdir -p "$I"
for i in 1 2 3; do
  rm -f "$I/passtime.txt"; touch /private/tmp/n48m-passtime
  sample "$P" 3 -file "$O/sample-$TAG-$i.txt" >/dev/null 2>&1
  rm -f /private/tmp/n48m-passtime; sleep 2; cp "$I/passtime.txt" "$O/passtime-$TAG-$i.txt" 2>/dev/null
  echo "$TAG $i $(python3 $B/fd/passtime.py "$O/passtime-$TAG-$i.txt" 20 1 2>/dev/null | head -1 | cut -c20-175)"
  sleep 4
done
python3 $B/fd/samplethreads.py "$O/sample-$TAG-3.txt" CTaskQueue_2 IdxD3D11 2>/dev/null | grep -E '^==|commit\]|nextDrawable\]' | cut -c1-110
grep -a 'Metal 176: at most\|Metal 177' "$L" | sed -E 's/^.*Navi48Metal: //' | cut -c1-150 | head -2
