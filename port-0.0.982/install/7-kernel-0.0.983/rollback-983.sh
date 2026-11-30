#!/bin/sh
# Back to Navi48Bringup 0.0.982: the EFI kext and the manifest as they were before 0.0.983. Run as root, then restart.
# If macOS does not reach the desktop with 0.0.983: OpenCore picker -> "RDNA4: Remove the driver" (boots without the driver), then run
# this; afterwards r982/rearm-native.sh arms the boot switches again.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
BK=$HOME/rdna4-build/backup/pre983
M=/usr/local/navi48/desktop/manifest.json
[ -d "$BK/Navi48Bringup.kext" ] && [ -f "$BK/manifest.json" ] || { echo "yedek yok: $BK"; exit 1; }
E=""
for dev in $(/usr/sbin/diskutil list | /usr/bin/awk '$2 == "EFI" {print $NF}'); do
  /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || continue
  mp=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p')
  [ -n "$mp" ] && [ -f "$mp/EFI/OC/Kexts/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup" ] && { E="$mp"; break; }
done
[ -n "$E" ] || { echo "OpenCore EFI'si bulunamadi"; exit 1; }
T="$E/EFI/OC/Kexts/Navi48Bringup.kext"
rm -rf "$T"; cp -R "$BK/Navi48Bringup.kext" "$T"; /bin/sync
cp -p "$BK/manifest.json" "$M"; chown 0:0 "$M"; chmod 644 "$M"
/usr/bin/perl $HOME/rdna4-build/r982b/check-manifest.pl "$M" "" || echo "UYARI: liste dosyalarla uyusmuyor"
echo "geri alindi: Navi48Bringup $(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$T/Contents/Info.plist") - simdi yeniden baslat"
