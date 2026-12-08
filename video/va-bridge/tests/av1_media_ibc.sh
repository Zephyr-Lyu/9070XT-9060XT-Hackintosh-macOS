#!/bin/sh
# AV1 streams whose intra frames use intra block copy (allow_intrabc = 1): libaom, screen content tuning, a picture made of four
# equal quarters (so blocks really copy from the same frame). Nothing is downloaded. Usage: av1_media_ibc.sh <ffmpeg> <out dir>
set -eu
FF=$1; OUT=$2
mkdir -p "$OUT"; cd "$OUT"
Q="split=4[a][b][c][d];[a][b]hstack[t];[c][d]hstack[u];[t][u]vstack"
mk() { # name frames quarter-size pixfmt encoder args...
  n=$1; fr=$2; sz=$3; pix=$4; shift 4
  [ -s "$n.ivf" ] || "$FF" -v error -y -f lavfi -i "testsrc2=s=${sz}:r=30" -frames:v "$fr" -vf "$Q" -pix_fmt "$pix" -c:v libaom-av1 "$@" "$n.ivf"
  c=$("$FF" -v trace -i "$n.ivf" -c copy -bsf:v trace_headers -f null - 2>&1 | grep -c 'allow_intrabc .* = 1$' || true)
  echo "$n: $(stat -f %z "$n.ivf") B, frames with allow_intrabc: $c"
}
# libaom keeps allow_intrabc only when a block really used it, and searches for it only at cpu-used <= 2.
S="-cpu-used 2 -enable-intrabc 1 -threads 6 -aom-params tune-content=screen"
mk aom_ibc      24 320x180   yuv420p     -crf 30 -g 6 $S
mk aom_ibc10    18 320x180   yuv420p10le -crf 30 -g 6 $S
mk aom_ibc480   20 428x240   yuv420p     -crf 35 -g 5 $S
mk aom_ibc1080  8  960x540   yuv420p     -crf 35 -g 4 -tile-columns 1 -row-mt 1 $S
mk aom_ibc4k    4  1920x1080 yuv420p     -crf 40 -g 2 -tile-columns 2 -tile-rows 1 -row-mt 1 $S
