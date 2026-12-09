#!/bin/sh
# Replaces /Library/GPUBundles/Navi48VADriver.bundle (the hardware video plug-in loaded by VTDecoderXPCService / VTEncoderXPCService) by a newer build.
#   install-vadriver.sh <new CFBundleVersion> <unsigned input bundle> <CFBundleVersion that must be installed now> <backup dir>
# The bundle is signed on this Mac with the installer's own key, as the project's installer does. It is not in the desktop manifest.
# Run as root. Video services started afterwards load the new plug-in; restart to be sure nothing keeps the old one.
set -eu
NEW=$1; IN=$2; CUR=$3; BK=$4
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
I="$HOME/Downloads/RDNA4-9060XT-test-rc4k/RDNA4 Install.app/Contents/Resources/Installer"
PB=/usr/libexec/PlistBuddy; D=/Library/GPUBundles/Navi48VADriver.bundle
die() { echo "DURDUM: $*"; exit 1; }
[ "$($PB -c 'Print :CFBundleVersion' "$IN/Contents/Info.plist")" = "$NEW" ] || die "girdi $NEW degil"
[ "$($PB -c 'Print :CFBundleVersion' "$D/Contents/Info.plist")" = "$CUR" ] || die "kurulu surum $CUR degil"
[ -d "/Library/Application Support/RDNA4/Signing" ] || die "bu Mac'in imza anahtari yok"
mkdir -p "$BK"
[ -d "$BK/Navi48VADriver-$CUR.bundle" ] || cp -R "$D" "$BK/Navi48VADriver-$CUR.bundle"
/usr/bin/diff -rq "$BK/Navi48VADriver-$CUR.bundle" "$D" >/dev/null || die "yedek, kurulu surumle ayni degil"
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
N48_KEYS="/Library/Application Support/RDNA4/Signing" N48_RCODESIGN="$I/payload/tools/rcodesign" sh "$I/n48-sign.sh" sign "$IN" "$W/Navi48VADriver.bundle"
/usr/bin/codesign --verify --strict "$W/Navi48VADriver.bundle" || die "imza dogrulanamadi"
rm -rf "$D"; cp -R "$W/Navi48VADriver.bundle" "$D"; chown -R 0:0 "$D"; chmod -R go-w "$D"; chmod -R a+rX "$D"
/usr/bin/codesign --verify --strict "$D" || { rm -rf "$D"; cp -R "$BK/Navi48VADriver-$CUR.bundle" "$D"; chown -R 0:0 "$D"; die "kurulan paket dogrulanamadi, eskisi geri kondu"; }
echo "KURULDU: Navi48VADriver $($PB -c 'Print :CFBundleVersion' "$D/Contents/Info.plist") (onceki $CUR yedegi: $BK)"
