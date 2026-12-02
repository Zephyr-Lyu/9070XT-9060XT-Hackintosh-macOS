#!/bin/sh
# card vs FFmpeg's vp9 decoder, MD5 of every shown picture, for every IVF given; prints match counts.
# Usage: cmp-vp9.sh file.ivf...   (env: FFMPEG = ffmpeg with the vp9 decoder, default ffmpeg; CARD = the command that prints
#        "index md5" lines for a file, default build/av1card here; for the plug-in through VideoToolbox on the card:
#        CARD="build/card/av1card card ../vtav1/build/Navi48AV1Decoder.bundle", see build-vtcard.sh)
here=$(cd "$(dirname "$0")" && pwd)
F=${FFMPEG:-ffmpeg}
CARD=${CARD:-$here/build/av1card}
W=$(mktemp -d "${TMPDIR:-/tmp}/vp9cmp.XXXXXX") || exit 1
trap 'rm -rf "$W"' EXIT
for v in "$@"; do
  n=$(basename "$v" .ivf)
  # a stream with a size switch: FFmpeg scales every picture to the first size, so its reference is that of its parts (vp9_media.sh)
  parts="$v"; [ -s "$v.parts" ] && parts=$(sed "s|^|$(dirname "$v")/|" "$v.parts")
  for p in $parts; do
    "$F" -v error -c:v vp9 -i "$p" -fps_mode passthrough -f framemd5 - 2>/dev/null | grep -v '^#' | awk -F', *' '{print $6}'
  done > "$W/ref-$n"
  $CARD "$v" 2>"$W/err-$n" | awk '{print $2}' > "$W/hw-$n"
  tot=$(wc -l < "$W/ref-$n" | tr -d ' '); got=$(wc -l < "$W/hw-$n" | tr -d ' ')
  same=$(paste "$W/ref-$n" "$W/hw-$n" | awk '$1==$2' | wc -l | tr -d ' ')
  first=$(paste "$W/ref-$n" "$W/hw-$n" | awk '$1!=$2{print NR-1; exit}')
  printf "%-14s frames %4s  card %4s  same %4s  first-diff %-5s %s\n" "$n" "$tot" "$got" "$same" "${first:--}" "$(tail -1 "$W/err-$n")"
done
