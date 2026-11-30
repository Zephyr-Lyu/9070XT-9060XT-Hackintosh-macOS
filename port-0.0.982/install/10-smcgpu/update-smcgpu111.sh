#!/bin/sh
# update-smcgpu111.sh: SMCNavi48GPU 1.1.x -> 1.1.2 (keys added in sorted order) on the ACTIVE EFI. Only the kext folder changes.
# The full EFI backup from before 1.1.0 stays in backup/efi-pre-smcgpu11. Run as root, then restart. Undo: rollback-smcgpu11.sh (-> 1.0.0)
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; NEW=$B/smcgpu/build/SMCNavi48GPU.kext; PREV=$B/backup/smcgpu-1.1.1/SMCNavi48GPU.kext
EFIUUID=<YOUR-EFI-PARTITION-UUID>
sha_of() { /usr/bin/shasum -a 256 "$1" | cut -d' ' -f1; }
die() { echo "DURDUM: $*"; exit 1; }
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$NEW/Contents/Info.plist")" = 1.1.2 ] || die "yeni eklenti 1.1.2 degil"
/usr/bin/codesign --verify --strict "$NEW" || die "muhur"
DEV=$(/usr/sbin/diskutil info "$EFIUUID" 2>/dev/null | /usr/bin/awk '/Device Identifier:/ {print $3}'); [ -n "$DEV" ] || die "etkin EFI yok"
/usr/sbin/diskutil mount "$DEV" >/dev/null 2>&1 || true
MP=$(/usr/sbin/diskutil info "$DEV" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); T="$MP/EFI/OC/Kexts/SMCNavi48GPU.kext"
[ -d "$T" ] || die "EFI'de SMCNavi48GPU yok"
[ "$(sha_of "$T/Contents/MacOS/SMCNavi48GPU")" = "$(sha_of "$PREV/Contents/MacOS/SMCNavi48GPU")" ] || die "EFI eklentisi 1.1.1 degil; degistirmedim"
STG="$MP/EFI/OC/SMCNavi48GPU-112.staging"; rm -rf "$STG"; cp -R "$NEW" "$STG"; xattr -cr "$STG"; /bin/sync
[ "$(sha_of "$STG/Contents/MacOS/SMCNavi48GPU")" = "$(sha_of "$NEW/Contents/MacOS/SMCNavi48GPU")" ] || { rm -rf "$STG"; die "kopya"; }
rm -rf "$T"; mv "$STG" "$T"; /bin/sync
echo "KURULDU: $DEV SMCNavi48GPU 1.1.2 - simdi yeniden baslat"
