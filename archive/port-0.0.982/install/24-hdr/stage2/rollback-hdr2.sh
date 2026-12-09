#!/bin/sh
# Undo of install-hdr2.sh: kernel 0.0.993 (WD EFI), RDNA4FB 0.0.27, the manifest and NVRAM rdna4-hdr from backup/preHDR2. Run as root,
# Allow RDNA4FB if asked, restart.   (Quick off without reinstalling: nvram rdna4-hdr=31 = no HDR signal; nvram -d rdna4-hdr = no HDR.)
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; BK=$B/backup/preHDR2; M=/usr/local/navi48/desktop/manifest.json
[ -d "$BK/Navi48Bringup.kext" ] && [ -d "$BK/RDNA4FB.kext" ] || { echo "DURDUM: yedek yok"; exit 1; }
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || { echo "WD EFI bulunamadi"; exit 1; }
rm -rf "$E/EFI/OC/Kexts/Navi48Bringup.kext"; cp -R "$BK/Navi48Bringup.kext" "$E/EFI/OC/Kexts/Navi48Bringup.kext"; /bin/sync
rm -rf /Library/Extensions/RDNA4FB.kext; cp -Rp "$BK/RDNA4FB.kext" /Library/Extensions/RDNA4FB.kext
cp -p "$BK/manifest.json" "$M"; chown 0:0 "$M"; chmod 644 "$M"; /bin/sync
SW=$(cat "$BK/rdna4-hdr" 2>/dev/null || true); if [ -n "$SW" ]; then /usr/sbin/nvram rdna4-hdr="$SW"; else /usr/sbin/nvram -d rdna4-hdr 2>/dev/null || true; fi
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "" >/dev/null && echo "liste dosyalarla uyusuyor"
echo "cekirdek 0.0.993 ve RDNA4FB 0.0.27 geri kondu (rdna4-hdr=${SW:-yok})"; /usr/bin/kmutil load -p /Library/Extensions/RDNA4FB.kext 2>&1 | tail -3 || true
