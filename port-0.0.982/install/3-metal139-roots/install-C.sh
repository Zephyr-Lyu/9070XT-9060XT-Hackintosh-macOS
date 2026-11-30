#!/bin/sh
# STAGE C (20 Nov 2026), two small parts installed together:
#   Navi48Metal 139   /Library/GPUBundles     an application whose VRAM budget is the whole of the pools is told the CARD's size
#                                             (16304 MiB, what Linux and System Information show) as recommendedMaxWorkingSetSize
#   roots.txt         /usr/local/navi48/apps  the automatic application discovery also looks where Riot Games keeps its applications
#                                             (League of Legends: <app>/Contents/LoL, Riot Client: /Users/Shared/Riot Games)
# The desktop service's manifest is brought in line with the new Metal bundle (text edits, never re-encoded).
# N48C_ROOT=<dir> (testing): every system path is under <dir>, nothing is signed.
# Any failure after the first file changed puts every file back. Run as root, then RESTART AT ONCE (the service's watcher closes the
# applications' GPU access until the next start as soon as the installed files change).
set -eu
R=${N48C_ROOT:-}
[ -n "$R" ] || [ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
I="$HOME/Downloads/RDNA4-9060XT-test-rc4k/RDNA4 Install.app/Contents/Resources/Installer"
MIN=${N48C_METAL:-$B/metal-build/in139/Navi48Metal.bundle}
ROOTS=$B/apps/roots.txt
BK=${N48C_BACKUP:-$B/backup/preC}
PB=/usr/libexec/PlistBuddy
K="$R/Library/Extensions/Navi48Accel.kext"
D="$R/Library/GPUBundles/Navi48Metal.bundle"
M="$R/usr/local/navi48/desktop/manifest.json"
RT="$R/usr/local/navi48/apps/roots.txt"
uuid_of() { /usr/bin/otool -l "$1" | /usr/bin/awk '/LC_UUID/ {f=1} f && /uuid/ {print toupper($2); exit}'; }
own() { [ -n "$R" ] || chown -R 0:0 "$1"; chmod -R go-w "$1"; chmod -R a+rX "$1"; }
die() { echo "DURDUM: $*"; exit 1; }

# ---- checks: nothing has been changed yet
[ "$($PB -c 'Print :CFBundleVersion' "$MIN/Contents/Info.plist")" = 139 ] || die "Metal girisi 139 degil"
[ "$($PB -c 'Print :CFBundleVersion' "$D/Contents/Info.plist")" = 138 ] || die "kurulu Metal 138 degil"
AV=$($PB -c 'Print :CFBundleVersion' "$K/Contents/Info.plist"); AU=$(uuid_of "$K/Contents/MacOS/Navi48Accel")
[ "$AV" = 0.0.15 ] && [ ${#AU} = 36 ] || die "kurulu Accel 0.0.15 degil"
/usr/bin/grep -q '^/Applications$' "$ROOTS" && /usr/bin/grep -q 'Contents/LoL' "$ROOTS" || die "roots.txt beklenen gibi degil"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "$R" >/dev/null || die "su anki liste dosyalarla uyusmuyor (baslangic durumu tutarsiz)"
[ -n "$R" ] || [ -d "/Library/Application Support/RDNA4/Signing" ] || die "bu Mac'in imza anahtari yok"
[ -d "$(dirname "$RT")" ] || die "apps klasoru yok"

# ---- backups (the installed, signed Metal 138 and the manifest as it is now)
mkdir -p "$BK"
[ -d "$BK/Navi48Metal-138.bundle" ] || cp -R "$D" "$BK/Navi48Metal-138.bundle"
[ -f "$BK/manifest.json" ] || cp -p "$M" "$BK/manifest.json"
/usr/bin/diff -rq "$BK/Navi48Metal-138.bundle" "$D" >/dev/null || die "yedek, kurulu Metal 138 ile ayni degil"

# ---- the signed Metal bundle (a copy; the input is never changed)
W=$(mktemp -d)
if [ -n "$R" ]; then cp -R "$MIN" "$W/Navi48Metal.bundle"
else
  N48_KEYS="/Library/Application Support/RDNA4/Signing" N48_RCODESIGN="$I/payload/tools/rcodesign" sh "$I/n48-sign.sh" sign "$MIN" "$W/Navi48Metal.bundle"
  /usr/bin/codesign --verify --strict "$W/Navi48Metal.bundle" || { rm -rf "$W"; die "Metal 139 imzasi dogrulanamadi"; }
fi

# ---- from here on a failure puts every file back
HAD_ROOTS=0; [ -f "$RT" ] && { HAD_ROOTS=1; cp -p "$RT" "$BK/roots.txt.before"; }
restore() {
  rm -rf "$D"; cp -R "$BK/Navi48Metal-138.bundle" "$D"; own "$D"
  cp -p "$BK/manifest.json" "$M"; rm -f "$M.tmp"
  [ -n "$R" ] || { chown 0:0 "$M"; chmod 644 "$M"; }
  if [ "$HAD_ROOTS" = 1 ]; then cp -p "$BK/roots.txt.before" "$RT"; else rm -f "$RT"; fi
}
ok=0
trap 'rm -rf "$W"; [ "$ok" = 1 ] || { restore; echo "HATA: her sey geri kondu (Metal 138, eski liste, eski roots.txt)"; }' EXIT

rm -rf "$D"; cp -R "$W/Navi48Metal.bundle" "$D"; own "$D"
/usr/bin/perl "$B/r982b/update-manifest.pl" "$M" "$R" "$AV" "$AU"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M.tmp" "$R"
[ -n "$R" ] || chown 0:0 "$M.tmp"; chmod 644 "$M.tmp"; mv -f "$M.tmp" "$M"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "$R" >/dev/null
cp "$ROOTS" "$RT.new"; [ -n "$R" ] || chown 0:0 "$RT.new"; chmod 644 "$RT.new"; mv -f "$RT.new" "$RT"
ok=1
echo "KURULDU: Metal $($PB -c 'Print :CFBundleVersion' "$D/Contents/Info.plist"), roots.txt ($(/usr/bin/grep -c '^/' "$RT") klasor kalibi), liste guncel"
echo "Simdi hemen yeniden baslat."
