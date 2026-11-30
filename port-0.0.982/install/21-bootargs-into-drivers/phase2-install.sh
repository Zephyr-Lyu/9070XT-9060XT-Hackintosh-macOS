#!/bin/bash
# Phase 2: the 31 built-in switches leave OpenCore's boot-args (WD EFI only; bootargs-clean.py). Run as root, then restart. Undo: phase2-rollback.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
P=$HOME/rdna4-build/r992/phase2; BK=$HOME/rdna4-build/backup/preBOOTARGS
die() { echo "DURDUM: $*"; exit 1; }
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || die "WD EFI yok"
C="$E/EFI/OC/config.plist"; [ -f "$C" ] || die "config.plist yok"
/usr/sbin/ioreg -r -c Navi48Bringup -d 1 -w 0 | /usr/bin/grep -q '"Navi48,BootDefaults" = "on' || die "surucunun gomulu ayarlari acik degil, hicbir sey degistirmedim"
mkdir -p "$BK"; [ -f "$BK/config.plist" ] || cp -p "$C" "$BK/config.plist"; /usr/bin/cmp -s "$BK/config.plist" "$C" || die "yedek su anki config.plist ile ayni degil"
T="$E/EFI/OC/config.bootargs.tmp"; rm -f "$T"
/usr/bin/python3 -I "$P/bootargs-clean.py" "$C" "$T" || { rm -f "$T"; die "duzenlenemedi, hicbir sey degismedi"; }
/usr/bin/plutil -lint "$T" >/dev/null || { rm -f "$T"; die "yeni config.plist gecerli degil"; }
/bin/sync; mv -f "$T" "$C"; /bin/sync
echo "KURULDU: config.plist boot-args temizlendi. Yedek: $BK/config.plist. Simdi yeniden baslat."
