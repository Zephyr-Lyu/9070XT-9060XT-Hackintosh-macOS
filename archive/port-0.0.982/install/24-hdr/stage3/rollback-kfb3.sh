#!/bin/sh
# Undo of install-kfb3.sh: kernel 0.0.995 (WD EFI), RDNA4FB 0.0.29 and the manifest from backup/preHDR3. Run as root.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; BK=$B/backup/preHDR3; M=/usr/local/navi48/desktop/manifest.json
[ -d "$BK/Navi48Bringup.kext" ] && [ -d "$BK/RDNA4FB.kext" ] || { echo "DURDUM: yedek yok"; exit 1; }
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || { echo "WD EFI bulunamadi"; exit 1; }
rm -rf "$E/EFI/OC/Kexts/Navi48Bringup.kext"; cp -R "$BK/Navi48Bringup.kext" "$E/EFI/OC/Kexts/Navi48Bringup.kext"; /bin/sync
rm -rf /Library/Extensions/RDNA4FB.kext; cp -Rp "$BK/RDNA4FB.kext" /Library/Extensions/RDNA4FB.kext
cp -p "$BK/manifest.json" "$M"; chown 0:0 "$M"; chmod 644 "$M"; /bin/sync
echo "cekirdek 0.0.995 ve RDNA4FB 0.0.29 geri kondu"
