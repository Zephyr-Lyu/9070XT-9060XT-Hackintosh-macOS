#!/bin/sh
# Undo of install-985-kernel.sh: puts 0.0.983 back on the WD disk EFI and the desktop manifest from backup/pre985. Run as root, then restart.
set -eu
B=$HOME/rdna4-build; BK=$B/backup/pre985; M=/usr/local/navi48/desktop/manifest.json
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || { echo "WD EFI bulunamadi"; exit 1; }
rm -rf "$E/EFI/OC/Kexts/Navi48Bringup.kext"; cp -R "$BK/Navi48Bringup.kext" "$E/EFI/OC/Kexts/Navi48Bringup.kext"; /bin/sync
cp -p "$BK/manifest.json" "$M"; chown 0:0 "$M"; chmod 644 "$M"
echo "0.0.983 geri kondu. Metal'i geri almak icin: sh $B/r982d/rollback-metal.sh 190 $B/backup/pre191"
