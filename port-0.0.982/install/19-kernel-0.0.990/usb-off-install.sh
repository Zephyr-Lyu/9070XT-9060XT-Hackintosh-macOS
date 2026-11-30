#!/bin/sh
# Hides ALL THREE AM5 CPU xHCI controllers (XHC0, XHC1, XHC2) from macOS for the Shut Down test of 23 Nov 2026 (OpenCore DeviceProperties
# class-code = FFFFFFFF; r983/xhci-off.py). Only the WD disk EFI (UUID <EFI-UUID>) and only its config.plist change. Under macOS only the
# chipset / front-panel ports (XH00) keep working. Run as root, then restart.        Undo: usb-off-rollback.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; BK=$B/backup/preUSBOFF-989
die() { echo "DURDUM: $*"; exit 1; }
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); [ -n "$dev" ] || die "WD EFI bulunamadi"
/usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || die "WD EFI baglanamadi"
C="$E/EFI/OC/config.plist"
[ -f "$C" ] && [ -f "$E/EFI/OC/Kexts/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup" ] || die "WD EFI'de OpenCore bulunamadi"
/usr/bin/plutil -lint "$C" >/dev/null || die "su anki config.plist okunamiyor"
/usr/bin/grep -q '<key>class-code</key>' "$C" && die "config.plist'te zaten class-code girdisi var, hicbir sey degistirmedim"
mkdir -p "$BK"; [ -f "$BK/config.plist" ] || cp -p "$C" "$BK/config.plist"
/usr/bin/cmp -s "$BK/config.plist" "$C" || die "yedek ($BK) su anki config.plist ile ayni degil"
T="$E/EFI/OC/config.usboff.tmp"; rm -f "$T"
/usr/bin/python3 -I "$B/r983/xhci-off.py" "$C" "$T" 'PciRoot(0x0)/Pci(0x8,0x1)/Pci(0x0,0x3)' 'PciRoot(0x0)/Pci(0x8,0x1)/Pci(0x0,0x4)' 'PciRoot(0x0)/Pci(0x8,0x3)/Pci(0x0,0x0)'
/usr/bin/plutil -lint "$T" >/dev/null || { rm -f "$T"; die "yeni config.plist gecerli degil, hicbir sey degismedi"; }
[ "$(/usr/bin/grep -c '<key>class-code</key>' "$T")" = 3 ] || { rm -f "$T"; die "beklenen 3 girdi yok, hicbir sey degismedi"; }
/bin/sync; mv -f "$T" "$C"; /bin/sync
/usr/bin/plutil -lint "$C" >/dev/null || { cp -p "$BK/config.plist" "$C"; /bin/sync; die "yerlestirme dogrulanamadi: eski config.plist geri kondu"; }
echo "KURULDU: $C (3 islemci USB denetleyicisi macOS'te gizli). Yedek: $BK/config.plist. Klavye ve fareyi ON paneldeki girislere tak, sonra yeniden baslat."
