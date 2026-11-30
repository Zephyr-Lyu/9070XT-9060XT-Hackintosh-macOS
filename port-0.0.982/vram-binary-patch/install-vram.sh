#!/bin/sh
# Navi48Bringup 0.0.981 with the per-application VRAM caps lifted (an application may use the whole VRAM, as on Linux).
# Replaces ONE file on the OpenCore EFI partition: EFI/OC/Kexts/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup (22 bytes differ).
# Run with sudo, then restart.   Undo: sudo sh ~/rdna4-build/vram/rollback-vram.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "sudo ile calistir: sudo sh $0"; exit 1; }
D=$HOME/rdna4-build/vram
ORIG_SHA=$(/usr/bin/shasum -a 256 "$D/Navi48Bringup.orig" | cut -d' ' -f1)
NEW_SHA=$(/usr/bin/shasum -a 256 "$D/Navi48Bringup.vram" | cut -d' ' -f1)
REL=EFI/OC/Kexts/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup
T=""
for dev in $(/usr/sbin/diskutil list | /usr/bin/awk '$2 == "EFI" {print $NF}'); do
  /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || continue
  mp=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p')
  [ -n "$mp" ] && [ -f "$mp/$REL" ] && { T="$mp/$REL"; break; }
done
[ -n "$T" ] || { echo "OpenCore EFI'sinde Navi48Bringup.kext bulunamadi, durdum"; exit 1; }
CUR=$(/usr/bin/shasum -a 256 "$T" | cut -d' ' -f1)
[ "$CUR" = "$NEW_SHA" ] && { echo "zaten kurulu: $T"; exit 0; }
[ "$CUR" = "$ORIG_SHA" ] || { echo "EFI'deki surucu beklenen 0.0.981 degil ($CUR), hicbir sey degistirmedim"; exit 1; }
BK="$(dirname "$(dirname "$(dirname "$(dirname "$T")")")")/Navi48Bringup-0.0.981.orig"     # EFI/OC/Navi48Bringup-0.0.981.orig
[ -f "$BK" ] || /bin/cp "$T" "$BK"
[ "$(/usr/bin/shasum -a 256 "$BK" | cut -d' ' -f1)" = "$ORIG_SHA" ] || { echo "EFI yedegi dogrulanamadi, durdum"; exit 1; }
/bin/cp "$D/Navi48Bringup.vram" "$T.new" && /bin/sync
[ "$(/usr/bin/shasum -a 256 "$T.new" | cut -d' ' -f1)" = "$NEW_SHA" ] || { /bin/rm -f "$T.new"; echo "kopya dogrulanamadi, durdum"; exit 1; }
/bin/mv -f "$T.new" "$T"; /bin/sync
echo "kuruldu: $T"
echo "yedek:   $BK"
echo "Simdi yeniden baslat."
