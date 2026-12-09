#!/bin/sh
# Undo of install-fb36.sh: RDNA4FB 0.0.35 and the manifest saved in stage111/pre. Run as root, Allow RDNA4FB if asked, restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; BK=$B/navi44/stage111/pre; M=/usr/local/navi48/desktop/manifest.json
[ -d "$BK/RDNA4FB.kext" ] && [ -f "$BK/manifest.json" ] || { echo "DURDUM: yedek yok"; exit 1; }
/bin/rm -rf /Library/Extensions/RDNA4FB.kext; cp -Rp "$BK/RDNA4FB.kext" /Library/Extensions/RDNA4FB.kext
cp -p "$BK/manifest.json" "$M"; chown 0:0 "$M"; chmod 644 "$M"; /bin/sync
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "" >/dev/null && echo "liste dosyalarla uyusuyor"
/usr/bin/kmutil load -p /Library/Extensions/RDNA4FB.kext 2>&1 | tail -3 || true
echo "geri alindi: RDNA4FB 0.0.35. Simdi yeniden baslat."
