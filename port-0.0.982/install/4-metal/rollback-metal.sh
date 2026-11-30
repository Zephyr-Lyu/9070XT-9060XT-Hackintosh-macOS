#!/bin/sh
# rollback-metal.sh <version to put back> <backup dir>: the signed Metal bundle and the manifest saved by install-metal.sh. Run as root, then restart.
set -eu
CUR=$1; BK=$2
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
[ -d "$BK/Navi48Metal-$CUR.bundle" ] && [ -f "$BK/manifest.json" ] || { echo "yedekler eksik"; exit 1; }
D=/Library/GPUBundles/Navi48Metal.bundle; M=/usr/local/navi48/desktop/manifest.json
rm -rf "$D"; cp -R "$BK/Navi48Metal-$CUR.bundle" "$D"; chown -R 0:0 "$D"; chmod -R go-w "$D"; chmod -R a+rX "$D"
cp -p "$BK/manifest.json" "$M"; chown 0:0 "$M"; chmod 644 "$M"
/usr/bin/perl $HOME/rdna4-build/r982b/check-manifest.pl "$M" "" || echo "UYARI: liste dosyalarla uyusmuyor"
echo "geri alindi: Metal $CUR ve eski liste - simdi yeniden baslat"
