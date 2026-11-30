#!/bin/sh
# Undo of install-hdr1.sh: RDNA4FB 0.0.26 and the manifest back from backup/preHDR1, NVRAM rdna4-hdr deleted. Run as root,
# Allow the extension if asked, restart.   (Quick off without reinstall: nvram -d rdna4-hdr + restart = 0.0.26 behaviour.)
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
BK=$HOME/rdna4-build/backup/preHDR1; [ -d "$BK/RDNA4FB.kext" ] || { echo "DURDUM: yedek yok"; exit 1; }
[ "$(/usr/bin/shasum -a 256 "$BK/RDNA4FB.kext/Contents/MacOS/RDNA4FB" | cut -d' ' -f1)" = c65fb875910429eaa4c60c4289e4b3549c711411ef1e92c688eba1fceffbf860 ] || { echo "DURDUM: yedek 0.0.26 degil"; exit 1; }
/usr/sbin/nvram -d rdna4-hdr 2>/dev/null || true
rm -rf /Library/Extensions/RDNA4FB.kext; cp -Rp "$BK/RDNA4FB.kext" /Library/Extensions/RDNA4FB.kext; cp -p "$BK/manifest.json" /usr/local/navi48/desktop/manifest.json; /bin/sync
/usr/bin/perl $HOME/rdna4-build/r982b/check-manifest.pl /usr/local/navi48/desktop/manifest.json "" >/dev/null && echo "liste dosyalarla uyusuyor"
echo "RDNA4FB 0.0.26 geri kondu, rdna4-hdr silindi"; /usr/bin/kmutil load -p /Library/Extensions/RDNA4FB.kext 2>&1 | tail -3 || true
