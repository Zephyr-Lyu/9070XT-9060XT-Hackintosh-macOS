#!/bin/sh
# Undo of usb-off-install.sh: puts the WD disk EFI's config.plist back from backup/preUSBOFF-989 (byte for byte). Run as root, then restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
BK=$HOME/rdna4-build/backup/preUSBOFF-989/config.plist; [ -f "$BK" ] || { echo "DURDUM: yedek yok"; exit 1; }
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || { echo "DURDUM: WD EFI bulunamadi"; exit 1; }
cp -p "$BK" "$E/EFI/OC/config.plist"; /bin/sync
/usr/bin/cmp -s "$BK" "$E/EFI/OC/config.plist" && echo "geri alindi: config.plist yedekle ayni - simdi yeniden baslat" || echo "HATA: kopya dogrulanamadi"
