#!/bin/sh
# Undo of install-fb025.sh: RDNA4FB 0.0.23 and the manifest back from backup/preFB025. Run as root, Allow the extension if asked, restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
BK=$HOME/rdna4-build/backup/preFB025; [ -d "$BK/RDNA4FB.kext" ] || { echo "DURDUM: yedek yok"; exit 1; }
rm -rf /Library/Extensions/RDNA4FB.kext; cp -Rp "$BK/RDNA4FB.kext" /Library/Extensions/RDNA4FB.kext; cp -p "$BK/manifest.json" /usr/local/navi48/desktop/manifest.json; /bin/sync
echo "RDNA4FB 0.0.23 geri kondu"; /usr/bin/kmutil load -p /Library/Extensions/RDNA4FB.kext 2>&1 | tail -3 || true
