#!/bin/sh
# Puts the original Navi48Bringup 0.0.981 back on the OpenCore EFI partition. Run with sudo, then restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "sudo ile calistir: sudo sh $0"; exit 1; }
D=$HOME/rdna4-build/vram
ORIG_SHA=$(/usr/bin/shasum -a 256 "$D/Navi48Bringup.orig" | cut -d' ' -f1)
REL=EFI/OC/Kexts/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup
T=""
for dev in $(/usr/sbin/diskutil list | /usr/bin/awk '$2 == "EFI" {print $NF}'); do
  /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || continue
  mp=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p')
  [ -n "$mp" ] && [ -f "$mp/$REL" ] && { T="$mp/$REL"; break; }
done
[ -n "$T" ] || { echo "OpenCore EFI'sinde Navi48Bringup.kext bulunamadi"; exit 1; }
/bin/cp "$D/Navi48Bringup.orig" "$T.new" && /bin/sync
[ "$(/usr/bin/shasum -a 256 "$T.new" | cut -d' ' -f1)" = "$ORIG_SHA" ] || { /bin/rm -f "$T.new"; echo "kopya dogrulanamadi"; exit 1; }
/bin/mv -f "$T.new" "$T"; /bin/sync
echo "orijinal 0.0.981 geri kondu: $T - simdi yeniden baslat"
