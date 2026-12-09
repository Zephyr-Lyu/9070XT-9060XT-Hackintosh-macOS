#!/bin/sh
# rollback-smcgpu11.sh: SMCNavi48GPU back to 1.0.0 on the active EFI and the local.n48smu service removed. Run as root, then restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; OLD=$B/backup/smcgpu-1.0.0-src/SMCNavi48GPU.kext
EFIUUID=<YOUR-EFI-PARTITION-UUID>
/bin/launchctl bootout system/local.n48smu 2>/dev/null || true
rm -f /Library/LaunchDaemons/local.n48smu.plist /usr/local/libexec/n48smu
DEV=$(/usr/sbin/diskutil info "$EFIUUID" 2>/dev/null | /usr/bin/awk '/Device Identifier:/ {print $3}')
[ -n "$DEV" ] || { echo "etkin EFI bulunamadi"; exit 1; }
/usr/sbin/diskutil mount "$DEV" >/dev/null 2>&1 || true
MP=$(/usr/sbin/diskutil info "$DEV" | /usr/bin/sed -n 's/^ *Mount Point: *//p')
T="$MP/EFI/OC/Kexts/SMCNavi48GPU.kext"
[ -d "$OLD" ] && [ -d "$T" ] || { echo "yedek ya da EFI kexti yok"; exit 1; }
rm -rf "$T"; cp -R "$OLD" "$T"; xattr -cr "$T"; /bin/sync
echo "geri alindi: SMCNavi48GPU $(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$T/Contents/Info.plist"), servis kaldirildi - simdi yeniden baslat"
