#!/bin/sh
# One-boot trial of the 10-bit desktop on RDNA4FB 0.0.31 + Metal 227: NVRAM rdna4-hdr=255 for the NEXT boot only. The launchd job deletes
# the variable as soon as RDNA4FB has read it (the built-in 127 is back at the boot after) and removes itself. Run as root, restart.
# Keep it: nvram rdna4-hdr=255 (as root). Cancel before the restart: nvram -d rdna4-hdr; rm /Library/LaunchDaemons/com.navi48.hdr10trial.plist
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
S=$HOME/rdna4-build/hdr/stage3e; P=/Library/LaunchDaemons/com.navi48.hdr10trial.plist
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' /Library/GPUBundles/Navi48Metal.bundle/Contents/Info.plist)" = 227 ] || { echo "DURDUM: kurulu Metal 227 degil"; exit 1; }
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' /Library/Extensions/RDNA4FB.kext/Contents/Info.plist)" = 0.0.31 ] || { echo "DURDUM: RDNA4FB 0.0.31 degil"; exit 1; }
cp "$S/com.navi48.hdr10trial.plist" "$P"; chown 0:0 "$P"; chmod 644 "$P"
/usr/bin/plutil -lint "$P" >/dev/null || { rm -f "$P"; echo "DURDUM: deneme isi yazilamadi, hicbir sey degismedi"; exit 1; }
/usr/sbin/nvram rdna4-hdr=255
echo "HAZIR: rdna4-hdr=$(/usr/sbin/nvram rdna4-hdr | cut -f2) yalnizca SONRAKI acilis icin; ondan sonraki acilis yine yerlesik 127."
