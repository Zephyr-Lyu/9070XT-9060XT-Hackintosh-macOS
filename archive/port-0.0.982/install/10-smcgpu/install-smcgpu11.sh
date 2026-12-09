#!/bin/sh
# install-smcgpu11.sh: SMCNavi48GPU 1.0.0 -> 1.1.0 on the ACTIVE OpenCore EFI (partition UUID below, never a disk number) + the root
# service local.n48smu that feeds it edge / memory temperature. config.plist is NOT changed (same bundle, same entry). Lilu, VirtualSMC,
# AMFIAnchor and every other EFI file stay untouched. Full EFI backup first. Run as root, then restart. Undo: rollback-smcgpu11.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; S=$B/smcgpu; BK=$B/backup/efi-pre-smcgpu11
EFIUUID=<YOUR-EFI-PARTITION-UUID>
NEW=$S/build/SMCNavi48GPU.kext; OLD=$B/backup/smcgpu-1.0.0-src/SMCNavi48GPU.kext
sha_of() { /usr/bin/shasum -a 256 "$1" | cut -d' ' -f1; }
die() { echo "DURDUM: $*"; exit 1; }
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$NEW/Contents/Info.plist")" = 1.1.0 ] || die "yeni eklenti 1.1.0 degil"
/usr/bin/codesign --verify --strict "$NEW" || die "yeni eklentinin muhru dogrulanamadi"
DEV=$(/usr/sbin/diskutil info "$EFIUUID" 2>/dev/null | /usr/bin/awk '/Device Identifier:/ {print $3}')
[ -n "$DEV" ] || die "etkin EFI bolumu ($EFIUUID) bulunamadi"
/usr/sbin/diskutil mount "$DEV" >/dev/null 2>&1 || true
MP=$(/usr/sbin/diskutil info "$DEV" | /usr/bin/sed -n 's/^ *Mount Point: *//p')
K="$MP/EFI/OC/Kexts"; T="$K/SMCNavi48GPU.kext"
[ -n "$MP" ] && [ -f "$MP/EFI/OC/config.plist" ] && [ -d "$T" ] || die "etkin EFI'de ($DEV) SMCNavi48GPU.kext yok"
echo "etkin EFI: $DEV -> $MP"
CUR=$(sha_of "$T/Contents/MacOS/SMCNavi48GPU")
case "$CUR" in
  "$(sha_of "$NEW/Contents/MacOS/SMCNavi48GPU")") echo "1.1.0 zaten EFI'de" ;;
  "$(sha_of "$OLD/Contents/MacOS/SMCNavi48GPU")")
    if [ ! -d "$BK/EFI" ]; then mkdir -p "$BK"; cp -R "$MP/EFI" "$BK/EFI"; fi
    /usr/bin/diff -rq "$BK/EFI" "$MP/EFI" >/dev/null || die "yedek EFI ile ayni degil ($BK)"
    echo "yedek: $BK/EFI (EFI ile ayni)"
    /usr/bin/nm -gU "$K/VirtualSMC.kext/Contents/MacOS/VirtualSMC" "$K/Lilu.kext/Contents/MacOS/Lilu" 2>/dev/null | awk '{print $NF}' | sort -u > /tmp/n48smc-exports.txt
    missing=0; while read -r s; do grep -qx "$s" /tmp/n48smc-exports.txt || { echo "EKSIK: $s"; missing=1; }; done < "$S/need-symbols.txt"
    [ "$missing" = 0 ] || die "gereken semboller EFI'deki VirtualSMC/Lilu'da yok; hicbir sey degismedi"
    STG="$MP/EFI/OC/SMCNavi48GPU-110.staging"; rm -rf "$STG"; cp -R "$NEW" "$STG"; xattr -cr "$STG"; /bin/sync
    [ "$(sha_of "$STG/Contents/MacOS/SMCNavi48GPU")" = "$(sha_of "$NEW/Contents/MacOS/SMCNavi48GPU")" ] || { rm -rf "$STG"; die "kopya dogrulanamadi"; }
    rm -rf "$T"; mv "$STG" "$T"; /bin/sync
    [ "$(sha_of "$T/Contents/MacOS/SMCNavi48GPU")" = "$(sha_of "$NEW/Contents/MacOS/SMCNavi48GPU")" ] || die "EFI'deki kopya bozuk: rollback-smcgpu11.sh calistir"
    /usr/bin/plutil -lint "$MP/EFI/OC/config.plist" >/dev/null || die "config.plist bozuk?"
    echo "EFI: SMCNavi48GPU 1.1.0 kuruldu (config.plist degismedi)" ;;
  *) die "EFI'deki eklenti beklenen 1.0.0 degil ($CUR); hicbir sey degismedi" ;;
esac
# the service (starts at the next boot after the guard verified it; loaded now it only waits)
mkdir -p /usr/local/libexec
cp "$S/svc/n48smu" /usr/local/libexec/n48smu; chown 0:0 /usr/local/libexec/n48smu; chmod 755 /usr/local/libexec/n48smu
cp "$S/svc/local.n48smu.plist" /Library/LaunchDaemons/local.n48smu.plist; chown 0:0 /Library/LaunchDaemons/local.n48smu.plist; chmod 644 /Library/LaunchDaemons/local.n48smu.plist
/bin/launchctl bootout system/local.n48smu 2>/dev/null || true
/bin/launchctl bootstrap system /Library/LaunchDaemons/local.n48smu.plist
echo "servis: local.n48smu yuklendi. Simdi yeniden baslat."
