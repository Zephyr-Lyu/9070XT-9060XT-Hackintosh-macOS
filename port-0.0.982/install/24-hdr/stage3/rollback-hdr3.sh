#!/bin/sh
# Undo of install-hdr3.sh: first NVRAM rdna4-hdr=127 (no 10-bit), then Metal 224 (backup/preHDR3metal), then kernel 0.0.995 + RDNA4FB 0.0.29 and the
# original manifest (backup/preHDR3). Run as root, Allow RDNA4FB if asked, restart.   Quick off without reinstalling: nvram rdna4-hdr=127 + restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
/usr/sbin/nvram rdna4-hdr=127
[ -d "$B/backup/preHDR3metal" ] && /bin/sh "$B/r982d/rollback-metal.sh" 224 "$B/backup/preHDR3metal"
/bin/sh "$B/hdr/stage3/rollback-kfb3.sh"
/usr/bin/perl "$B/r982b/check-manifest.pl" /usr/local/navi48/desktop/manifest.json "" >/dev/null && echo "liste dosyalarla uyusuyor"
/usr/bin/kmutil load -p /Library/Extensions/RDNA4FB.kext 2>&1 | tail -3 || true
echo "geri alindi: cekirdek 0.0.995, RDNA4FB 0.0.29, Metal 224, rdna4-hdr=127. Simdi yeniden baslat."
