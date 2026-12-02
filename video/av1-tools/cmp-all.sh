#!/bin/sh
# card (av1card) vs dav1d MD5 for every IVF given; prints match counts.
# Usage: cmp-all.sh file.ivf...   (env: FFMPEG = ffmpeg with libdav1d, default ffmpeg; AV1CARD = the tool, default build/av1card here)
here=$(cd "$(dirname "$0")" && pwd)
F=${FFMPEG:-ffmpeg}
CARD=${AV1CARD:-$here/build/av1card}
W=$(mktemp -d "${TMPDIR:-/tmp}/av1cmp.XXXXXX") || exit 1
trap 'rm -rf "$W"' EXIT
for v in "$@"; do
  n=$(basename "$v" .ivf)
  "$F" -v error -c:v libdav1d -i "$v" -f framemd5 - 2>/dev/null | grep -v '^#' | awk -F', *' '{print $6}' > "$W/ref-$n.txt"
  "$CARD" "$v" 2>"$W/err-$n.txt" | awk '{print $2}' > "$W/hw-$n.txt"
  tot=$(wc -l < "$W/ref-$n.txt" | tr -d ' '); got=$(wc -l < "$W/hw-$n.txt" | tr -d ' ')
  same=$(paste "$W/ref-$n.txt" "$W/hw-$n.txt" | awk '$1==$2' | wc -l | tr -d ' ')
  first=$(paste "$W/ref-$n.txt" "$W/hw-$n.txt" | awk '$1!=$2{print NR-1; exit}')
  printf "%-14s frames %4s  card %4s  same %4s  first-diff %-5s %s\n" "$n" "$tot" "$got" "$same" "${first:--}" "$(tail -1 "$W/err-$n.txt" | sed 's/.*failed/failed/')"
done
