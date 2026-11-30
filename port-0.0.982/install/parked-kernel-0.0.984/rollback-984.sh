#!/bin/sh
# Back to Navi48Bringup 0.0.983: the EFI kext and the manifest as they were before 0.0.984. Run as root, then restart.
# If macOS does not reach the desktop with 0.0.984: OpenCore picker -> "RDNA4: Remove the driver" (boots without the driver), then run
# this; afterwards r982/rearm-native.sh arms the boot switches again. Quicker, without rollback: boot-arg navi48-thermal-window=0.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
BK=$HOME/rdna4-build/backup/pre984
M=/usr/local/navi48/desktop/manifest.json
EFIUUID=<YOUR-EFI-PARTITION-UUID>
[ -d "$BK/Navi48Bringup.kext" ] && [ -f "$BK/manifest.json" ] || { echo "yedek yok: $BK"; exit 1; }
DEV=$(/usr/sbin/diskutil info "$EFIUUID" 2>/dev/null | /usr/bin/awk '/Device Identifier:/ {print $3}')
[ -n "$DEV" ] || { echo "etkin EFI bolumu bulunamadi"; exit 1; }
/usr/sbin/diskutil mount "$DEV" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$DEV" | /usr/bin/sed -n 's/^ *Mount Point: *//p')
T="$E/EFI/OC/Kexts/Navi48Bringup.kext"
[ -n "$E" ] && [ -d "$T" ] || { echo "EFI'de surucu klasoru yok ($DEV)"; exit 1; }
rm -rf "$T"; cp -R "$BK/Navi48Bringup.kext" "$T"; /bin/sync
cp -p "$BK/manifest.json" "$M"; chown 0:0 "$M"; chmod 644 "$M"
/usr/bin/perl $HOME/rdna4-build/r982b/check-manifest.pl "$M" "" || echo "UYARI: liste dosyalarla uyusmuyor"
echo "geri alindi: Navi48Bringup $(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$T/Contents/Info.plist") - simdi yeniden baslat"
