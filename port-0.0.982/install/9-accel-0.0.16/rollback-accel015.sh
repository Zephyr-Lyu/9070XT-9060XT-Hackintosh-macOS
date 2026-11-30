#!/bin/sh
# Puts Navi48Accel 0.0.15 back (backup/Navi48Accel-0.0.15.kext) with a manifest computed for it, and asks the kernel to load it.
# A changed kext may need the user's Allow in System Settings again. Run as root, then restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
OLD=$B/backup/Navi48Accel-0.0.15.kext
M=/usr/local/navi48/desktop/manifest.json
[ -d "$OLD" ] || { echo "DURDUM: 0.0.15 yedegi yok"; exit 1; }
AU=$(/usr/bin/otool -l "$OLD/Contents/MacOS/Navi48Accel" | /usr/bin/awk '/LC_UUID/ {f=1} f && /uuid/ {print toupper($2); exit}')
rm -rf /Library/Extensions/Navi48Accel.kext
cp -R "$OLD" /Library/Extensions/Navi48Accel.kext
chown -R 0:0 /Library/Extensions/Navi48Accel.kext; chmod -R go-w /Library/Extensions/Navi48Accel.kext; chmod -R a+rX /Library/Extensions/Navi48Accel.kext; xattr -cr /Library/Extensions/Navi48Accel.kext
/usr/bin/perl "$B/r982b/update-manifest.pl" "$M" "" 0.0.15 "$AU"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M.tmp" ""
chown 0:0 "$M.tmp"; chmod 644 "$M.tmp"; mv -f "$M.tmp" "$M"
echo "GERI ALINDI: Accel 0.0.15 ($AU). kmutil:"
/usr/bin/kmutil load -p /Library/Extensions/Navi48Accel.kext 2>&1 | tail -5 || true
