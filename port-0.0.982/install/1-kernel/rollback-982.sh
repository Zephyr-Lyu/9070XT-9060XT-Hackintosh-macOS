#!/bin/sh
# Back to what was installed before 0.0.982: the EFI kext (0.0.981), OpenCore's config.plist if it was changed by the boot picker's
# "RDNA4: Remove the driver", the desktop manifest, and the one-boot NVRAM switches armed again. Run with sudo, then restart.
# If macOS does not reach the desktop with 0.0.982: OpenCore picker -> "RDNA4: Remove the driver" (boots without the driver),
# then run this.
set -eu
[ "$(id -u)" = 0 ] || { echo "sudo ile calistir: sudo sh $0"; exit 1; }
BK=$HOME/rdna4-build/backup/pre982
M=/usr/local/navi48/desktop/manifest.json
[ -d "$BK/Navi48Bringup.kext" ] && [ -f "$BK/manifest.json" ] && [ -f "$BK/config.plist" ] || { echo "yedek yok: $BK"; exit 1; }
E=""
for dev in $(/usr/sbin/diskutil list | /usr/bin/awk '$2 == "EFI" {print $NF}'); do
  /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || continue
  mp=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p')
  [ -n "$mp" ] && [ -d "$mp/EFI/OC/Kexts" ] && [ -f "$mp/EFI/OC/config.before-982.plist" ] && { E="$mp"; break; }
done
[ -n "$E" ] || { echo "OpenCore EFI'si bulunamadi"; exit 1; }
T="$E/EFI/OC/Kexts/Navi48Bringup.kext"
rm -rf "$T"; cp -R "$BK/Navi48Bringup.kext" "$T"
if ! /usr/bin/cmp -s "$E/EFI/OC/config.plist" "$BK/config.plist"; then
  cp -p "$E/EFI/OC/config.plist" "$E/EFI/OC/config.replaced-by-rollback982.plist"
  cp -p "$BK/config.plist" "$E/EFI/OC/config.plist"; echo "config.plist geri kondu"
fi
/bin/sync
cp -p "$BK/manifest.json" "$M"; chown 0:0 "$M"; chmod 644 "$M"
N=/usr/sbin/nvram
$N navi48-nativeboot=1; $N navi48-bootrates=1; $N navi48-dp2boot=1
$N navi48-gfxcg=1; $N navi48-surfalign=1; $N navi48-gfxmax=1
$N navi48-idlex=680; $N navi48-gfxmin=1500
$N navi48-vcnhint=0x406407d0,0xa0000000
$N -s 2>/dev/null || true; /bin/sync
echo "geri alindi: EFI surucusu $(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$T/Contents/Info.plist"), manifest ve NVRAM anahtarlari - simdi yeniden baslat"
