#!/bin/sh
# Undo of install-993-kernel.sh: puts 0.0.992 back on the WD disk EFI and the desktop manifest from backup/pre993. Run as root, then restart.
set -eu
B=$HOME/rdna4-build; BK=$B/backup/pre993k; M=/usr/local/navi48/desktop/manifest.json
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || { echo "WD EFI bulunamadi"; exit 1; }
rm -rf "$E/EFI/OC/Kexts/Navi48Bringup.kext"; cp -R "$BK/Navi48Bringup.kext" "$E/EFI/OC/Kexts/Navi48Bringup.kext"; /bin/sync
cp -p "$BK/manifest.json" "$M"; chown 0:0 "$M"; chmod 644 "$M"
echo "0.0.992 geri kondu. Simdi yeniden baslat."
[ -f $HOME/rdna4-build/backup/pre993/applist.py ] && cp -p $HOME/rdna4-build/backup/pre993/applist.py /usr/local/navi48/nb/applist.py && echo "applist.py geri kondu"
[ -f $HOME/rdna4-build/backup/pre993/applist_sync.py ] && cp -p $HOME/rdna4-build/backup/pre993/applist_sync.py /usr/local/navi48/local/applist_sync.py && echo "applist_sync.py geri kondu"
