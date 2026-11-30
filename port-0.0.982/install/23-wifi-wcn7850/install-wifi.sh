#!/bin/bash
# Adds AirportWCN7850 0.0.2 (built here from razvanccr/AirportWCN7850 c3f75e4; same as the author's release) to the WD disk EFI
# (UUID <EFI-UUID>): the kext into EFI/OC/Kexts and ONE new entry at the end of Kernel > Add (MinKernel 25.0.0). Nothing else changes.
# Run as root, then restart.   Undo: rollback-wifi.sh   (boot-arg -qwzoff also disables the driver)
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; NEW=$B/wifi/AirportWCN7850/build/AirportWCN7850.kext; BK=$B/backup/preWIFI; PB=/usr/libexec/PlistBuddy
die() { echo "DURDUM: $*"; exit 1; }
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); [ -n "$dev" ] || die "WD EFI bulunamadi"
/usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || die "WD EFI baglanamadi"
C="$E/EFI/OC/config.plist"; K="$E/EFI/OC/Kexts/AirportWCN7850.kext"
[ -f "$C" ] && [ -f "$E/EFI/OC/Kexts/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup" ] || die "WD EFI'de OpenCore yok"
/usr/bin/plutil -lint "$C" >/dev/null || die "config.plist okunamiyor"
/usr/bin/grep -q "AirportWCN7850.kext" "$C" && die "config.plist'te zaten AirportWCN7850 var"
/usr/bin/grep -q -E "itlwm|AirportItlwm" "$C" && die "itlwm/AirportItlwm ile birlikte kullanilamaz"
mkdir -p "$BK"; [ -f "$BK/config.plist" ] || cp -p "$C" "$BK/config.plist"
/usr/bin/cmp -s "$BK/config.plist" "$C" || die "yedek su anki config.plist ile ayni degil"
rm -rf "$K"; cp -R "$NEW" "$K"; /bin/sync
[ "$(/usr/bin/shasum -a 256 "$K/Contents/MacOS/AirportWCN7850" | cut -c1-64)" = "$(/usr/bin/shasum -a 256 "$NEW/Contents/MacOS/AirportWCN7850" | cut -c1-64)" ] || { rm -rf "$K"; die "kext kopyasi dogrulanamadi"; }
T="$E/EFI/OC/config.wifi.tmp"; rm -f "$T"
/usr/bin/python3 -I "$B/wifi/kext-add.py" "$C" "$T" || { rm -f "$T"; rm -rf "$K"; die "config.plist duzenlenemedi, hicbir sey degismedi"; }
/usr/bin/plutil -lint "$T" >/dev/null || { rm -f "$T"; rm -rf "$K"; die "yeni config.plist gecerli degil, hicbir sey degismedi"; }
n=$(/usr/bin/plutil -extract Kernel.Add raw "$T" 2>/dev/null || echo "?")
/bin/sync; mv -f "$T" "$C"; /bin/sync
echo "KURULDU: $K + Kernel/Add sonuna 1 girdi (toplam $n). Yedek: $BK/config.plist. Simdi yeniden baslat."
