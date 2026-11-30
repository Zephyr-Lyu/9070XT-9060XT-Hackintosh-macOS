#!/bin/sh
# Undo of install-fb31.sh: RDNA4FB 0.0.30, the manifest from backup/preFB31 and the NVRAM variable rdna4-hdr (127 if none was saved).
# Run as root, Allow RDNA4FB if asked, restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; BK=$B/backup/preFB31; M=/usr/local/navi48/desktop/manifest.json
[ -d "$BK/RDNA4FB.kext" ] && [ -f "$BK/manifest.json" ] || { echo "DURDUM: yedek yok"; exit 1; }
rm -rf /Library/Extensions/RDNA4FB.kext; cp -Rp "$BK/RDNA4FB.kext" /Library/Extensions/RDNA4FB.kext
cp -p "$BK/manifest.json" "$M"; chown 0:0 "$M"; chmod 644 "$M"; /bin/sync
V=$(cat "$BK/rdna4-hdr" 2>/dev/null || true); case "$V" in ''|*[!0-9]*) V=127;; esac
/usr/sbin/nvram rdna4-hdr="$V"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "" >/dev/null && echo "liste dosyalarla uyusuyor"
/usr/bin/kmutil load -p /Library/Extensions/RDNA4FB.kext 2>&1 | tail -3 || true
echo "geri alindi: RDNA4FB 0.0.30, rdna4-hdr=$V. Simdi yeniden baslat."
