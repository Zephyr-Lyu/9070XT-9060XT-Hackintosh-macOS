#!/bin/sh
# Undo of xhci-off-install.sh: the class-code entries of XHC0 / XHC1 / XHC2 are taken out of OpenCore's config.plist again (whichever
# are present; nothing else is touched). Run as root, then restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
E=""
for dev in $(/usr/sbin/diskutil list | /usr/bin/awk '$2 == "EFI" {print $NF}'); do
  /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || continue
  mp=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p')
  [ -n "$mp" ] && [ -f "$mp/EFI/OC/config.plist" ] && [ -f "$mp/EFI/OC/Kexts/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup" ] && { E="$mp"; break; }
done
[ -n "$E" ] || { echo "OpenCore EFI'si bulunamadi"; exit 1; }
C="$E/EFI/OC/config.plist"; T="$E/EFI/OC/config.xhci-off.tmp"; n=0
for P in 'PciRoot(0x0)/Pci(0x8,0x1)/Pci(0x0,0x3)' 'PciRoot(0x0)/Pci(0x8,0x1)/Pci(0x0,0x4)' 'PciRoot(0x0)/Pci(0x8,0x3)/Pci(0x0,0x0)'; do
  /usr/bin/grep -qF "<key>$P</key>" "$C" || continue
  rm -f "$T"
  /usr/bin/python3 -I "$B/r983/xhci-off.py" --remove "$C" "$T" "$P" && /usr/bin/plutil -lint "$T" >/dev/null && { /bin/sync; mv -f "$T" "$C"; /bin/sync; n=$((n+1)); }
done
echo "geri alindi: $n denetleyici yeniden acik - simdi yeniden baslat"
