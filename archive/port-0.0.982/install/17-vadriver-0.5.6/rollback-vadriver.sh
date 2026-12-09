#!/bin/sh
# rollback-vadriver.sh <version to put back> <backup dir>: the signed video plug-in saved by install-vadriver.sh. Run as root, then restart.
set -eu
CUR=$1; BK=$2
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
[ -d "$BK/Navi48VADriver-$CUR.bundle" ] || { echo "yedek yok"; exit 1; }
D=/Library/GPUBundles/Navi48VADriver.bundle
rm -rf "$D"; cp -R "$BK/Navi48VADriver-$CUR.bundle" "$D"; chown -R 0:0 "$D"; chmod -R go-w "$D"; chmod -R a+rX "$D"
/usr/bin/codesign --verify --strict "$D" && echo "geri alindi: Navi48VADriver $CUR"
