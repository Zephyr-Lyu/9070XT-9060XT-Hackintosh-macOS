#!/bin/sh
# Puts Navi48Accel 0.0.13 (the backup taken before 0.0.14) back. Run with sudo, then restart.
set -e
[ "$(id -u)" = 0 ] || { echo "sudo ile calistir: sudo sh $0"; exit 1; }
OLD=$HOME/rdna4-build/backup/Navi48Accel-0.0.13.kext
DST=/Library/Extensions/Navi48Accel.kext
[ -d "$OLD" ] || { echo "yedek yok: $OLD"; exit 1; }
rm -rf "$DST"
cp -R "$OLD" "$DST"
chown -R 0:0 "$DST"; chmod -R go-w "$DST"; chmod -R a+rX "$DST"; xattr -cr "$DST"
kmutil load -p "$DST" 2>&1 | tail -3 || true
echo "geri alindi: $(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$DST/Contents/Info.plist") - simdi yeniden baslat"
