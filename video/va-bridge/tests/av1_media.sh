#!/bin/sh
# Makes the AV1 test streams locally with FFmpeg's encoders (libaom-av1, libsvtav1, librav1e); nothing is downloaded.
# Usage: av1_media.sh <ffmpeg> <out dir>. Existing files are kept. Lines of streams.txt: name flags (u = must be refused).
set -eu
FF=$1; OUT=$2
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$OUT"
cd "$OUT"
src() { echo "testsrc2=s=$1:r=30"; }
enc() { # name frames size vf-or-'-' pixfmt encoder args...
  name=$1; frames=$2; size=$3; vf=$4; pix=$5; shift 5
  [ -s "$name.ivf" ] && return 0
  rm -f "$name.ivf"
  if [ "$vf" = - ]; then
    "$FF" -v error -y -f lavfi -i "$(src "$size")" -frames:v "$frames" -pix_fmt "$pix" "$@" "$name.ivf"
  else
    "$FF" -v error -y -f lavfi -i "$(src "$size")" -frames:v "$frames" -vf "$vf" -pix_fmt "$pix" "$@" "$name.ivf"
  fi
}
AOM="-c:v libaom-av1 -cpu-used 8 -crf 40"
enc aom8        40 352x288  - yuv420p      $AOM -g 20
enc aom10       40 352x288  - yuv420p10le  $AOM -g 20
enc aom_grain   24 352x288  noise=alls=25:allf=t yuv420p $AOM -denoise-noise-level 30
enc aom_grain10 16 352x288  noise=alls=25:allf=t yuv420p10le $AOM -denoise-noise-level 30
enc aom_tiles   16 1280x720 - yuv420p      $AOM -tile-columns 2 -tile-rows 1 -row-mt 1
enc aom_seg     24 640x360  - yuv420p      $AOM -aq-mode 1
enc aom_sb128   12 1280x720 - yuv420p      $AOM -aom-params sb-size=128:enable-restoration=1
enc aom_lr      12 640x360  noise=alls=12:allf=t,gblur=sigma=1.2 yuv420p -c:v libaom-av1 -cpu-used 4 -crf 30 -aom-params enable-restoration=1
enc aom_er      16 352x288  - yuv420p      $AOM -error-resilience default -aom-params frame-parallel=0
enc svt8        48 640x360  - yuv420p      -c:v libsvtav1 -preset 10 -crf 40 -g 32
enc svt_grain   32 640x360  noise=alls=20:allf=t yuv420p -c:v libsvtav1 -preset 10 -crf 40 -svtav1-params film-grain=8
enc svt10       32 640x360  - yuv420p10le  -c:v libsvtav1 -preset 10 -crf 40
enc svt_1080    12 1920x1080 - yuv420p     -c:v libsvtav1 -preset 12 -crf 40
enc svt_4k      8  3840x2160 - yuv420p     -c:v libsvtav1 -preset 12 -crf 45
enc svt_4k10    6  3840x2160 - yuv420p10le -c:v libsvtav1 -preset 12 -crf 45
enc rav1e8      32 640x360  - yuv420p      -c:v librav1e -speed 10 -qp 120 -tiles 4
enc rav1e10     16 352x288  - yuv420p10le  -c:v librav1e -speed 10 -qp 120
# must be refused (software decode): 4:4:4 (profile 1), superres, 12-bit
enc aom444      4  352x288  - yuv444p      $AOM
enc svt_superres 6 640x360  - yuv420p      -c:v libsvtav1 -preset 10 -crf 40 -svtav1-params superres-mode=1:superres-denom=12
enc aom12       4  352x288  - yuv420p12le  $AOM
# an av1C record (ISO-BMFF) for the config path
if [ ! -s aom10.av1C ]; then
  "$FF" -v error -y -i aom10.ivf -c copy aom10.mp4
  python3 -B -c "
import sys; d=open('aom10.mp4','rb').read(); i=d.find(b'av1C'); n=int.from_bytes(d[i-4:i],'big'); open('aom10.av1C','wb').write(d[i+4:i-4+n])"
fi
# intra block copy (decoded since plug-in 0.2.2)
sh "$HERE/av1_media_ibc.sh" "$FF" "$OUT" >/dev/null
cat > streams.txt <<'LIST'
aom8 -
aom10 c
aom_grain -
aom_grain10 -
aom_tiles -
aom_seg -
aom_sb128 -
aom_lr -
aom_er -
svt8 -
svt_grain -
svt10 -
svt_1080 -
svt_4k -
svt_4k10 -
rav1e8 -
rav1e10 -
aom_ibc -
aom_ibc10 -
aom_ibc480 -
aom_ibc1080 -
aom_ibc4k -
aom444 u
svt_superres u
aom12 u
LIST
