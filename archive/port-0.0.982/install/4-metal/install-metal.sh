#!/bin/sh
# Replaces /Library/GPUBundles/Navi48Metal.bundle by a newer build and brings the desktop service's manifest in line (text edits only).
#   install-metal.sh <new version> <unsigned input bundle> <version that must be installed now> <backup dir>
# N48M_ROOT=<dir> (testing): every system path is under <dir>, nothing is signed. A failure after the first change puts everything back.
# Run as root, then RESTART AT ONCE (the service's watcher closes the applications' GPU access until the next start).
set -eu
NEW=$1; MIN=$2; CUR=$3; BK=$4
R=${N48M_ROOT:-}
[ -n "$R" ] || [ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
I="$HOME/Downloads/RDNA4-9060XT-test-rc4k/RDNA4 Install.app/Contents/Resources/Installer"
PB=/usr/libexec/PlistBuddy
K="$R/Library/Extensions/Navi48Accel.kext"; D="$R/Library/GPUBundles/Navi48Metal.bundle"; M="$R/usr/local/navi48/desktop/manifest.json"
uuid_of() { /usr/bin/otool -l "$1" | /usr/bin/awk '/LC_UUID/ {f=1} f && /uuid/ {print toupper($2); exit}'; }
own() { [ -n "$R" ] || chown -R 0:0 "$1"; chmod -R go-w "$1"; chmod -R a+rX "$1"; }
die() { echo "DURDUM: $*"; exit 1; }
[ "$($PB -c 'Print :CFBundleVersion' "$MIN/Contents/Info.plist")" = "$NEW" ] || die "Metal girisi $NEW degil"
[ "$($PB -c 'Print :CFBundleVersion' "$D/Contents/Info.plist")" = "$CUR" ] || die "kurulu Metal $CUR degil"
AV=$($PB -c 'Print :CFBundleVersion' "$K/Contents/Info.plist"); AU=$(uuid_of "$K/Contents/MacOS/Navi48Accel"); [ ${#AU} = 36 ] || die "Accel UUID okunamadi"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "$R" >/dev/null || die "su anki liste dosyalarla uyusmuyor (baslangic durumu tutarsiz)"
[ -n "$R" ] || [ -d "/Library/Application Support/RDNA4/Signing" ] || die "bu Mac'in imza anahtari yok"
mkdir -p "$BK"
[ -d "$BK/Navi48Metal-$CUR.bundle" ] || cp -R "$D" "$BK/Navi48Metal-$CUR.bundle"
[ -f "$BK/manifest.json" ] || cp -p "$M" "$BK/manifest.json"
/usr/bin/diff -rq "$BK/Navi48Metal-$CUR.bundle" "$D" >/dev/null || die "yedek, kurulu Metal $CUR ile ayni degil"
W=$(mktemp -d)
if [ -n "$R" ]; then cp -R "$MIN" "$W/Navi48Metal.bundle"
else
  N48_KEYS="/Library/Application Support/RDNA4/Signing" N48_RCODESIGN="$I/payload/tools/rcodesign" sh "$I/n48-sign.sh" sign "$MIN" "$W/Navi48Metal.bundle"
  /usr/bin/codesign --verify --strict "$W/Navi48Metal.bundle" || { rm -rf "$W"; die "Metal $NEW imzasi dogrulanamadi"; }
fi
restore() { rm -rf "$D"; cp -R "$BK/Navi48Metal-$CUR.bundle" "$D"; own "$D"; cp -p "$BK/manifest.json" "$M"; rm -f "$M.tmp"; [ -n "$R" ] || { chown 0:0 "$M"; chmod 644 "$M"; }; }
ok=0
trap 'rm -rf "$W"; [ "$ok" = 1 ] || { restore; echo "HATA: her sey geri kondu (Metal $CUR ve eski liste)"; }' EXIT
rm -rf "$D"; cp -R "$W/Navi48Metal.bundle" "$D"; own "$D"
/usr/bin/perl "$B/r982b/update-manifest.pl" "$M" "$R" "$AV" "$AU"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M.tmp" "$R"
[ -n "$R" ] || chown 0:0 "$M.tmp"; chmod 644 "$M.tmp"; mv -f "$M.tmp" "$M"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "$R" >/dev/null
ok=1
echo "KURULDU: Metal $($PB -c 'Print :CFBundleVersion' "$D/Contents/Info.plist") (onceki $CUR yedegi: $BK). Simdi hemen yeniden baslat."
