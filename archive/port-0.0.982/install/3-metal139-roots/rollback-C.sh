#!/bin/sh
# Undo of STAGE C: Navi48Metal 138 (this Mac's signed copy), the manifest as it was before stage C, and no roots.txt (the automatic
# discovery goes back to its default folders). Kernel 0.0.982, Accel 0.0.15 and startup.py stay. Run as root, then restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
BK=$B/backup/preC
[ -d "$BK/Navi48Metal-138.bundle" ] && [ -f "$BK/manifest.json" ] || { echo "yedekler eksik"; exit 1; }
D=/Library/GPUBundles/Navi48Metal.bundle; M=/usr/local/navi48/desktop/manifest.json; RT=/usr/local/navi48/apps/roots.txt
rm -rf "$D"; cp -R "$BK/Navi48Metal-138.bundle" "$D"; chown -R 0:0 "$D"; chmod -R go-w "$D"; chmod -R a+rX "$D"
cp -p "$BK/manifest.json" "$M"; chown 0:0 "$M"; chmod 644 "$M"
if [ -f "$BK/roots.txt.before" ]; then cp -p "$BK/roots.txt.before" "$RT"; else rm -f "$RT"; fi
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "" || echo "UYARI: liste dosyalarla uyusmuyor"
echo "geri alindi: Metal 138, eski liste, roots.txt kaldirildi - simdi yeniden baslat"
