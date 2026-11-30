#!/bin/sh
# bench-rec.sh: waits (up to 20 min) for Rise of the Tomb Raider to be started, then every ~22 s records 3 s of CPU samples (sample)
# and one burst of the driver's GPU pass timing (/private/tmp/n48m-passtime) into lol-test/rotr/bench175/, until the game exits or 18 rounds.
O=$HOME/rdna4-build/lol-test/rotr/bench175
mkdir -p "$O"
gpid() { ps -axo pid,comm | awk '/MacOS\/Rise of the Tomb Raider$/ {print $1; exit}'; }
n=0; P=""
while [ $n -lt 600 ]; do P=$(gpid); [ -n "$P" ] && break; sleep 2; n=$((n+1)); done
[ -n "$P" ] || { echo "no game started"; exit 0; }
echo "game pid $P at $(date +%T)" > "$O/rounds.txt"
sleep 25
I=/private/var/tmp/n48m-frames/$P; mkdir -p "$I"
i=1
while [ $i -le 18 ] && [ "$(gpid)" = "$P" ]; do
  rm -f "$I/passtime.txt"; touch /private/tmp/n48m-passtime
  sample "$P" 3 -file "$O/sample-$i.txt" >/dev/null 2>&1
  rm -f /private/tmp/n48m-passtime; sleep 2
  cp "$I/passtime.txt" "$O/passtime-$i.txt" 2>/dev/null
  echo "$i $(date +%T) $(python3 $HOME/rdna4-build/lol-test/fd/passtime.py "$O/passtime-$i.txt" 20 1 2>/dev/null | head -1 | cut -c1-170)" >> "$O/rounds.txt"
  sleep 17; i=$((i+1))
done
rm -f /private/tmp/n48m-passtime
echo "done at $(date +%T)" >> "$O/rounds.txt"
cat "$O/rounds.txt"
