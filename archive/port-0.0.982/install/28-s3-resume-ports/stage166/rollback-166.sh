#!/bin/sh
# Undo of install-166.sh: kernel 0.1.65, RDNA4FB 0.0.41 and the manifest from backup/pre166. Run as root, restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; BK=$B/backup/pre166; M=/usr/local/navi48/desktop/manifest.json
[ -d "$BK/Navi48Bringup.kext" ] && [ -d "$BK/RDNA4FB.kext" ] && [ -f "$BK/manifest.json" ] || { echo "DURDUM: yedek yok"; exit 1; }
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || { echo "WD EFI bulunamadi"; exit 1; }
/bin/rm -rf "$E/EFI/OC/Kexts/Navi48Bringup.kext"; cp -R "$BK/Navi48Bringup.kext" "$E/EFI/OC/Kexts/Navi48Bringup.kext"
/bin/rm -rf /Library/Extensions/RDNA4FB.kext
cp -Rp "$BK/RDNA4FB.kext" /Library/Extensions/RDNA4FB.kext
cp -p "$BK/manifest.json" "$M"; chown 0:0 "$M"; chmod 644 "$M"; /bin/sync
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "" >/dev/null && echo "liste dosyalarla uyusuyor"
/usr/bin/kmutil load -p /Library/Extensions/RDNA4FB.kext 2>&1 | tail -2 || true
/usr/sbin/nvram -d navi48-s3 2>/dev/null || true
echo "geri alindi: cekirdek 0.1.65, RDNA4FB 0.0.41. Simdi yeniden baslat."
