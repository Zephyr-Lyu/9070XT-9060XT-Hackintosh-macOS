#!/bin/sh
# Replaces an installed Navi48Accel 0.0.16 by the current 0.0.16 build (second build: the statistics refresh) and fixes the manifest.
# The 0.0.15 backup and backup/preA16/manifest.json stay as they are (rollback-accel015.sh). Run as root; then the user's Allow and a restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
NEW=$B/accel013/native/navi48accel/build/Navi48Accel.kext
M=/usr/local/navi48/desktop/manifest.json
PB=/usr/libexec/PlistBuddy
[ "$($PB -c 'Print :CFBundleVersion' "$NEW/Contents/Info.plist")" = 0.0.16 ] || { echo "DURDUM: derleme 0.0.16 degil"; exit 1; }
[ "$($PB -c 'Print :CFBundleVersion' /Library/Extensions/Navi48Accel.kext/Contents/Info.plist)" = 0.0.16 ] || { echo "DURDUM: kurulu surum 0.0.16 degil"; exit 1; }
[ -d "$B/backup/Navi48Accel-0.0.15.kext" ] || { echo "DURDUM: 0.0.15 yedegi yok"; exit 1; }
/usr/bin/codesign --verify "$NEW"
AU=$(/usr/bin/otool -l "$NEW/Contents/MacOS/Navi48Accel" | /usr/bin/awk '/LC_UUID/ {f=1} f && /uuid/ {print toupper($2); exit}')
rm -rf /Library/Extensions/Navi48Accel.kext
cp -R "$NEW" /Library/Extensions/Navi48Accel.kext
chown -R 0:0 /Library/Extensions/Navi48Accel.kext; chmod -R go-w /Library/Extensions/Navi48Accel.kext; chmod -R a+rX /Library/Extensions/Navi48Accel.kext; xattr -cr /Library/Extensions/Navi48Accel.kext
/usr/bin/perl "$B/r982b/update-manifest.pl" "$M" "" 0.0.16 "$AU"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M.tmp" ""
chown 0:0 "$M.tmp"; chmod 644 "$M.tmp"; mv -f "$M.tmp" "$M"
echo "KURULDU: Accel 0.0.16 ($AU). kmutil:"
/usr/bin/kmutil load -p /Library/Extensions/Navi48Accel.kext 2>&1 | tail -5 || true
