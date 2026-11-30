#!/bin/sh
# Undo of phase2-install.sh: config.plist back from backup/preBOOTARGS (byte for byte). Run as root, then restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
BK=$HOME/rdna4-build/backup/preBOOTARGS/config.plist; [ -f "$BK" ] || { echo "DURDUM: yedek yok"; exit 1; }
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || { echo "DURDUM: WD EFI yok"; exit 1; }
cp -p "$BK" "$E/EFI/OC/config.plist"; /bin/sync; echo "geri alindi - simdi yeniden baslat"
