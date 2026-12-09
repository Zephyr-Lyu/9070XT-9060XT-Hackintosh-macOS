#!/bin/sh
# Navi48Accel 0.0.16: the accelerator publishes "Temperature(C)" and "Fan Speed(RPM)" in its PerformanceStatistics (iStat Menus reads them).
# Replaces /Library/Extensions/Navi48Accel.kext (0.0.15 kept in backup/Navi48Accel-0.0.15.kext), brings the desktop service's manifest in line
# (r982b/update-manifest.pl, text edits only) and asks the kernel to load it: a CHANGED kext needs the user's Allow in System Settings before the
# auxiliary collection picks it up. Any failure after the first change puts 0.0.15 and the old manifest back. Run as root, then restart.
# Undo: rollback-accel015.sh.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
NEW=$B/accel013/native/navi48accel/build/Navi48Accel.kext
OLD=$B/backup/Navi48Accel-0.0.15.kext
BK=$B/backup/preA16
M=/usr/local/navi48/desktop/manifest.json
PB=/usr/libexec/PlistBuddy
uuid_of() { /usr/bin/otool -l "$1" | /usr/bin/awk '/LC_UUID/ {f=1} f && /uuid/ {print toupper($2); exit}'; }
die() { echo "DURDUM: $*"; exit 1; }
[ "$($PB -c 'Print :CFBundleVersion' "$NEW/Contents/Info.plist")" = 0.0.16 ] || die "yeni derleme 0.0.16 degil"
[ "$($PB -c 'Print :CFBundleVersion' /Library/Extensions/Navi48Accel.kext/Contents/Info.plist)" = 0.0.15 ] || die "kurulu Accel 0.0.15 degil"
/usr/bin/kmutil showloaded 2>/dev/null | /usr/bin/grep -q 'com.navi48.accelprobe (0.0.15)' || die "yuklu Accel 0.0.15 degil"
AU=$(uuid_of "$NEW/Contents/MacOS/Navi48Accel"); [ ${#AU} = 36 ] || die "yeni UUID okunamadi"
/usr/bin/codesign --verify "$NEW" || die "yeni kext imzasi"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "" >/dev/null || die "su anki liste dosyalarla uyusmuyor"
mkdir -p "$BK"
[ -d "$OLD" ] || cp -R /Library/Extensions/Navi48Accel.kext "$OLD"
/usr/bin/diff -rq "$OLD" /Library/Extensions/Navi48Accel.kext >/dev/null || die "yedek, kurulu 0.0.15 ile ayni degil"
[ -f "$BK/manifest.json" ] || cp -p "$M" "$BK/manifest.json"
ok=0
restore() {
  rm -rf /Library/Extensions/Navi48Accel.kext; cp -R "$OLD" /Library/Extensions/Navi48Accel.kext
  chown -R 0:0 /Library/Extensions/Navi48Accel.kext; chmod -R go-w /Library/Extensions/Navi48Accel.kext; xattr -cr /Library/Extensions/Navi48Accel.kext
  cp -p "$BK/manifest.json" "$M"; rm -f "$M.tmp"; chown 0:0 "$M"; chmod 644 "$M"
}
trap '[ "$ok" = 1 ] || { restore; echo "HATA: 0.0.15 ve eski liste geri kondu"; }' EXIT
rm -rf /Library/Extensions/Navi48Accel.kext
cp -R "$NEW" /Library/Extensions/Navi48Accel.kext
chown -R 0:0 /Library/Extensions/Navi48Accel.kext; chmod -R go-w /Library/Extensions/Navi48Accel.kext; chmod -R a+rX /Library/Extensions/Navi48Accel.kext; xattr -cr /Library/Extensions/Navi48Accel.kext
/usr/bin/codesign --verify /Library/Extensions/Navi48Accel.kext
/usr/bin/perl "$B/r982b/update-manifest.pl" "$M" "" 0.0.16 "$AU"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M.tmp" ""
chown 0:0 "$M.tmp"; chmod 644 "$M.tmp"; mv -f "$M.tmp" "$M"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "" >/dev/null
ok=1
echo "KURULDU: Accel 0.0.16 ($AU) diskte; liste guncel. kmutil:"
/usr/bin/kmutil load -p /Library/Extensions/Navi48Accel.kext 2>&1 | tail -5 || true
