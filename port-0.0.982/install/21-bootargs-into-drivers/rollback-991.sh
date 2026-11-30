#!/bin/bash
# Undo of install-991.sh: everything back from backup/pre991. Run as root, Allow the extensions if asked, then restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
BK=$HOME/rdna4-build/backup/pre991; [ -d "$BK/Navi48Bringup.kext" ] || { echo "DURDUM: yedek yok"; exit 1; }
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || { echo "DURDUM: WD EFI yok"; exit 1; }
rm -rf "$E/EFI/OC/Kexts/Navi48Bringup.kext"; cp -R "$BK/Navi48Bringup.kext" "$E/EFI/OC/Kexts/Navi48Bringup.kext"
for k in RDNA4FB Navi48Accel; do rm -rf "/Library/Extensions/$k.kext"; cp -Rp "$BK/$k.kext" "/Library/Extensions/$k.kext"; done
cp -p "$BK/startup.py" /usr/local/navi48/desktop/startup.py; cp -p "$BK/apps2.py" /usr/local/navi48/apps/apps2.py; cp -p "$BK/manifest.json" /usr/local/navi48/desktop/manifest.json; /bin/sync
echo "geri alindi"; for k in RDNA4FB Navi48Accel; do /usr/bin/kmutil load -p "/Library/Extensions/$k.kext" 2>&1 | tail -2 || true; done
