#!/bin/sh
# Puts back what was installed before the Resolve fix: Navi48Metal 137 (this Mac's signed copy) and Navi48Accel 0.0.13. Run with sudo, then restart.
# From a black screen: boot macOS in safe mode (OpenCore picker: Shift+Enter), open Terminal, run this.
set -eu
[ "$(id -u)" = 0 ] || { echo "sudo ile calistir: sudo sh $0"; exit 1; }
B=$HOME/rdna4-build/backup
[ -d "$B/Navi48Metal-137.bundle" ] && [ -d "$B/Navi48Accel-0.0.13.kext" ] || { echo "yedek yok"; exit 1; }
D=/Library/GPUBundles/Navi48Metal.bundle
rm -rf "$D"; cp -R "$B/Navi48Metal-137.bundle" "$D"; chown -R 0:0 "$D"; chmod -R go-w "$D"; chmod -R a+rX "$D"
K=/Library/Extensions/Navi48Accel.kext
rm -rf "$K"; cp -R "$B/Navi48Accel-0.0.13.kext" "$K"; chown -R 0:0 "$K"; chmod -R go-w "$K"; chmod -R a+rX "$K"; xattr -cr "$K"
kmutil load -p "$K" 2>&1 | tail -3 || true
echo "geri alindi: Metal $(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$D/Contents/Info.plist"), Accel $(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$K/Contents/Info.plist") - simdi yeniden baslat"
