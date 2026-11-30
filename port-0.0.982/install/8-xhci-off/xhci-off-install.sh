#!/bin/sh
# Hides AM5 CPU xHCI controllers from macOS (OpenCore DeviceProperties: class-code = FFFFFFFF), as a cure for "Shut Down switches the PC
# off and it comes straight back on" (reported for AM5 boards since AGESA 1.2.0.2; see the README). Default: only the USB 2.0 controller
# \_SB.PCI0.GP19.XHC2 (1022:15b8), i.e. the rear USB 2.0 ports stop working UNDER macOS (firmware, OpenCore picker, other systems keep
# them).   xhci-off-install.sh [all]     "all" = XHC0, XHC1 and XHC2 (every rear port; only the chipset / front-panel ports remain)
# Only OpenCore's config.plist changes (one text insertion; backups beside it and in backup/preXHC). Run as root, then restart.
# Undo: xhci-off-rollback.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
BK=$B/backup/preXHC
die() { echo "DURDUM: $*"; exit 1; }
P2='PciRoot(0x0)/Pci(0x8,0x3)/Pci(0x0,0x0)'      # GP19.XHC2  1022:15b8  USB 2.0 (rear USB 2.0 ports through the on-board hub)
P0='PciRoot(0x0)/Pci(0x8,0x1)/Pci(0x0,0x3)'      # GP17.XHC0  1022:15b6  rear USB-A
P1='PciRoot(0x0)/Pci(0x8,0x1)/Pci(0x0,0x4)'      # GP17.XHC1  1022:15b7  rear Type-C + USB-A
E=""
for dev in $(/usr/sbin/diskutil list | /usr/bin/awk '$2 == "EFI" {print $NF}'); do
  /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || continue
  mp=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p')
  [ -n "$mp" ] && [ -f "$mp/EFI/OC/config.plist" ] && [ -f "$mp/EFI/OC/Kexts/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup" ] && { E="$mp"; break; }
done
[ -n "$E" ] || die "OpenCore EFI'si bulunamadi"
C="$E/EFI/OC/config.plist"
/usr/bin/plutil -lint "$C" >/dev/null || die "su anki config.plist okunamiyor"
mkdir -p "$BK"
[ -f "$BK/config.plist" ] || cp -p "$C" "$BK/config.plist"
[ -f "$E/EFI/OC/config.before-xhci-off.plist" ] || cp -p "$C" "$E/EFI/OC/config.before-xhci-off.plist"
T="$E/EFI/OC/config.xhci-off.tmp"
rm -f "$T"
if [ "${1:-}" = all ]; then /usr/bin/python3 -I "$B/r983/xhci-off.py" "$C" "$T" "$P0" "$P1" "$P2"
else /usr/bin/python3 -I "$B/r983/xhci-off.py" "$C" "$T" "$P2"; fi
/usr/bin/plutil -lint "$T" >/dev/null || { rm -f "$T"; die "yeni config.plist gecerli degil, hicbir sey degismedi"; }
/bin/sync; mv -f "$T" "$C"; /bin/sync
/usr/bin/plutil -lint "$C" >/dev/null || { cp -p "$BK/config.plist" "$C"; /bin/sync; die "yerlestirme dogrulanamadi: eski config.plist geri kondu"; }
echo "KURULDU: $C ($(/usr/bin/grep -c '<key>class-code</key>' "$C") denetleyici macOS'te kapali). Yedek: $BK/config.plist ve $E/EFI/OC/config.before-xhci-off.plist"
echo "Simdi yeniden baslat. Klavye ve fareyi arka paneldeki mavi (USB 3) girislere tak."
