#!/bin/sh
# Undo of install-hdr3b.sh: NVRAM rdna4-hdr=127, the trial job removed, Metal 224 (backup/preHDR3bmetal), kernel 0.0.996 and the manifest
# (backup/preHDR3b). Run as root, restart.   Quick off without reinstalling: nvram rdna4-hdr=127 + restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
/usr/sbin/nvram rdna4-hdr=127
rm -f /Library/LaunchDaemons/com.navi48.hdr10trial.plist
[ -d "$B/backup/preHDR3bmetal" ] && /bin/sh "$B/r982d/rollback-metal.sh" 224 "$B/backup/preHDR3bmetal"
/bin/sh "$B/hdr/stage3b/rollback-k3b.sh"
/usr/bin/perl "$B/r982b/check-manifest.pl" /usr/local/navi48/desktop/manifest.json "" >/dev/null && echo "liste dosyalarla uyusuyor"
echo "geri alindi: cekirdek 0.0.996, Metal 224, rdna4-hdr=127. Simdi yeniden baslat."
