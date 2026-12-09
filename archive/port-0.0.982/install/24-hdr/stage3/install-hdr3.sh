#!/bin/sh
# HDR stage 3 (24 Nov 2026): the 10-bit desktop. Kernel 0.0.996 + RDNA4FB 0.0.30 (install-kfb3.sh), then Metal 225 (r982d/install-metal.sh,
# signed with this Mac's RDNA4 key), then NVRAM rdna4-hdr=255 (argument; 127 = everything of stage 2b, no 10-bit). The switch is written LAST:
# a kernel that lists 10-bit beside a Metal that cannot present it would freeze an HDR desktop.
# Run as root, the user Allows RDNA4FB, restart.   Undo: rollback-hdr3.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
SW=${1:-255}
case "$SW" in ''|*[!0-9]*) echo "DURDUM: anahtar sayi olmali"; exit 1;; esac
B=$HOME/rdna4-build; S=$B/hdr/stage3
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' /Library/GPUBundles/Navi48Metal.bundle/Contents/Info.plist)" = 224 ] || { echo "DURDUM: kurulu Metal 224 degil"; exit 1; }
/bin/sh "$S/install-kfb3.sh"
if ! /bin/sh "$B/r982d/install-metal.sh" 225 "$B/metal-build/in225/Navi48Metal.bundle" 224 "$B/backup/preHDR3metal"; then
  echo "HATA: Metal 225 kurulamadi; cekirdek ve RDNA4FB de geri aliniyor"
  /bin/sh "$S/rollback-kfb3.sh" || true
  exit 1
fi
/usr/sbin/nvram rdna4-hdr="$SW"
echo "HDR asama 3 KURULDU: cekirdek 0.0.996, RDNA4FB 0.0.30, Metal 225, rdna4-hdr=$(/usr/sbin/nvram rdna4-hdr | cut -f2)"
