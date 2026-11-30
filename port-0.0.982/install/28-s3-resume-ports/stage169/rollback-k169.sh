#!/bin/sh
# Undo of install-k169.sh: kernel 0.1.67 (WD EFI) and the manifest from backup/preK169. Run as root, restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; BK=$B/backup/preK169; M=/usr/local/navi48/desktop/manifest.json
[ -d "$BK/Navi48Bringup.kext" ] && [ -f "$BK/manifest.json" ] || { echo "DURDUM: yedek yok"; exit 1; }
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || { echo "WD EFI bulunamadi"; exit 1; }
/bin/rm -rf "$E/EFI/OC/Kexts/Navi48Bringup.kext"; cp -R "$BK/Navi48Bringup.kext" "$E/EFI/OC/Kexts/Navi48Bringup.kext"; /bin/sync
cp -p "$BK/manifest.json" "$M"; chown 0:0 "$M"; chmod 644 "$M"; /bin/sync
echo "cekirdek 0.1.67 ve eski liste geri kondu. Simdi yeniden baslat."
