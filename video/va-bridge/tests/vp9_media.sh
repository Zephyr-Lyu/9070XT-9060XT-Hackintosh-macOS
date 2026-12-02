#!/bin/sh
# Makes the VP9 test streams locally with FFmpeg's libvpx-vp9 (two-pass: alt-ref frames, i.e. hidden frames in superframes);
# nothing is downloaded. Usage: vp9_media.sh <ffmpeg> <out dir>. Existing files are kept.
# Lines of vp9_streams.txt: name flags (u = the plug-in must refuse it at StartSession, s = has a size switch).
set -eu
FF=$1; OUT=$2
PY="python3 -B $(cd "$(dirname "$0")" && pwd)/vp9_ivf.py"
mkdir -p "$OUT"
cd "$OUT"
enc() { # name frames size pixfmt args...   (two passes: libvpx makes alt-ref = hidden frames, in superframes, only then)
  name=$1; frames=$2; size=$3; pix=$4; shift 4
  [ -s "$name.ivf" ] && return 0
  set -- -f lavfi -i "testsrc2=s=$size:r=30" -frames:v "$frames" -pix_fmt "$pix" -c:v libvpx-vp9 -auto-alt-ref 1 -lag-in-frames 16 "$@"
  "$FF" -v error -y "$@" -pass 1 -passlogfile "$name.pass" -f null - && "$FF" -v error -y "$@" -pass 2 -passlogfile "$name.pass" "$name.ivf"
  rm -f "$name.pass"*
}
# 10-bit: this FFmpeg's libvpx has no high bit depth (profile 2 encode fails), so a profile 0 stream encoded at a high quantizer
# (no CATEGORY6 coefficient tokens: testsrc2 at 1080p / 4K needs q 63) gets a profile 2 header (vp9_ivf.py to10): a valid 10-bit stream, decoded at 10 bits.
VPX="-deadline good -cpu-used 4 -b:v 600k -g 24"
HQ="-deadline good -cpu-used 4 -b:v 300k -qmin 40 -qmax 63 -g 24"
enc vp9_8       48 642x362   yuv420p $VPX
enc vp9_10src   40 352x288   yuv420p $HQ
enc vp9_seg     32 640x360   yuv420p $VPX -aq-mode 1
enc vp9_er      32 640x360   yuv420p $VPX -error-resilient 1
enc vp9_1080    20 1920x1080 yuv420p -deadline good -cpu-used 8 -b:v 3M -g 24 -tile-columns 2
enc vp9_4k10src  8 3840x2160 yuv420p -deadline good -cpu-used 8 -b:v 2M -qmin 63 -qmax 63 -g 24 -tile-columns 2
enc vp9_1080_10src 16 1920x1080 yuv420p -deadline good -cpu-used 8 -b:v 1M -qmin 63 -qmax 63 -g 24 -tile-columns 2
enc vp9_sw_a    24 640x360   yuv420p $VPX
enc vp9_sw_b    24 1280x720  yuv420p $VPX
enc vp9_444     12 352x288   yuv444p $VPX
[ -s vp9_10.ivf ]      || $PY to10   vp9_10.ivf vp9_10src.ivf
[ -s vp9_4k10.ivf ]    || $PY to10   vp9_4k10.ivf vp9_4k10src.ivf
[ -s vp9_1080_10.ivf ] || $PY to10   vp9_1080_10.ivf vp9_1080_10src.ivf
[ -s vp9_switch.ivf ]  || $PY concat vp9_switch.ivf vp9_sw_a.ivf vp9_sw_b.ivf vp9_sw_a.ivf
printf 'vp9_sw_a.ivf\nvp9_sw_b.ivf\nvp9_sw_a.ivf\n' > vp9_switch.ivf.parts   # the reference pictures of vp9_switch (tools/cmp-vp9.sh)
[ -s vp9_split.ivf ]   || $PY split  vp9_split.ivf vp9_8.ivf
[ -s vp9_sx.ivf ]      || $PY inject vp9_sx.ivf vp9_8.ivf 7
[ -s vp9_sx10.ivf ]    || $PY inject vp9_sx10.ivf vp9_10.ivf 5
cat > vp9_streams.txt <<EOF
vp9_8 -
vp9_10 -
vp9_seg -
vp9_er -
vp9_1080 -
vp9_4k10 -
vp9_1080_10 -
vp9_split -
vp9_sx -
vp9_sx10 -
vp9_switch s
vp9_444 u
EOF
