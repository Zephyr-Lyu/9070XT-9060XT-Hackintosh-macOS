#!/bin/sh
# STAGE B: the accelerator becomes a direct child of the GPU's IOPCIDevice (first parent), so applications that map a Metal device to
# its PCI device find the card (DaVinci Resolve without the launcher). Four parts, installed together:
#   Navi48Accel 0.0.15   /Library/Extensions            the parent order [IOPCIDevice, Metal nub]
#   Navi48Metal 138      /Library/GPUBundles            finds the nub among ALL parents (signed here with this Mac's key)
#   startup.py           /usr/local/navi48/desktop      counts registry OBJECTS (ioreg prints a two-parent entry twice)
#   manifest.json        the desktop service's list     brought in line with the new files (text edits, never re-encoded)
# Needs the kernel driver 0.0.982 LOADED (its accelerator lookup accepts the nub as any parent).
# N48B_ROOT=<dir> (testing): every system path is under <dir>, nothing is signed or loaded.
# Any failure after the first file changed puts every file back. Run with sudo, then RESTART AT ONCE: the service's watcher closes
# the applications' GPU access until the next start as soon as the installed files change.
set -eu
R=${N48B_ROOT:-}
[ -n "$R" ] || [ "$(id -u)" = 0 ] || { echo "sudo ile calistir: sudo sh $0"; exit 1; }
B=$HOME/rdna4-build
I="$HOME/Downloads/RDNA4-9060XT-test-rc4k/RDNA4 Install.app/Contents/Resources/Installer"
ACC=$B/accel013/native/navi48accel/build/Navi48Accel.kext
MIN=${N48B_METAL:-$B/metal-build/in/Navi48Metal.bundle}
SP=$B/r982b/startup.py
BK=${N48B_BACKUP:-$B/backup/preB}
OLDACC=$B/backup/Navi48Accel-0.0.13.kext
OLDMTL=$B/backup/Navi48Metal-137.bundle
PB=/usr/libexec/PlistBuddy
K="$R/Library/Extensions/Navi48Accel.kext"
D="$R/Library/GPUBundles/Navi48Metal.bundle"
S="$R/usr/local/navi48/desktop/startup.py"
M="$R/usr/local/navi48/desktop/manifest.json"
sha_of() { /usr/bin/shasum -a 256 "$1" | cut -d' ' -f1; }
uuid_of() { /usr/bin/otool -l "$1" | /usr/bin/awk '/LC_UUID/ {f=1} f && /uuid/ {print toupper($2); exit}'; }
own() { [ -n "$R" ] || chown -R 0:0 "$1"; chmod -R go-w "$1"; chmod -R a+rX "$1"; }
die() { echo "DURDUM: $*"; exit 1; }

# ---- checks: nothing has been changed yet
[ "$($PB -c 'Print :CFBundleVersion' "$ACC/Contents/Info.plist")" = 0.0.15 ] || die "Accel derlemesi 0.0.15 degil"
[ "$($PB -c 'Print :CFBundleVersion' "$MIN/Contents/Info.plist")" = 138 ] || die "Metal girisi 138 degil"
AU=$(uuid_of "$ACC/Contents/MacOS/Navi48Accel"); [ ${#AU} = 36 ] || die "Accel UUID okunamadi"
/usr/bin/python3 -c 'import ast,sys; ast.parse(open(sys.argv[1]).read())' "$SP" || die "startup.py sozdizimi"
/usr/bin/grep -q 'count distinct IDs' "$SP" || die "startup.py duzeltmeyi icermiyor"
[ -n "$R" ] || /usr/bin/kmutil showloaded 2>/dev/null | /usr/bin/grep -q 'com.navi48.bringup (0.0.982)' || die "cekirdek surucusu 0.0.982 yuklu degil"
[ -d "$OLDACC" ] && [ -d "$OLDMTL" ] || die "0.0.13 / Metal 137 yedekleri yok"
[ "$(sha_of "$OLDACC/Contents/MacOS/Navi48Accel")" = "$(sha_of "$K/Contents/MacOS/Navi48Accel")" ] || die "kurulu Accel, 0.0.13 yedegiyle ayni degil"
/usr/bin/diff -rq "$OLDMTL" "$D" >/dev/null || die "kurulu Metal paketi, 137 yedegiyle ayni degil"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "$R" >/dev/null || die "su anki liste dosyalarla uyusmuyor (baslangic durumu tutarsiz)"
[ -n "$R" ] || [ -d "/Library/Application Support/RDNA4/Signing" ] || die "bu Mac'in imza anahtari yok"

# ---- backups of what has no backup yet
mkdir -p "$BK"
[ -f "$BK/manifest.json" ] || cp -p "$M" "$BK/manifest.json"
[ -f "$BK/startup.py" ] || cp -p "$S" "$BK/startup.py"

# ---- the signed Metal bundle (a copy; the input is never changed)
W=$(mktemp -d)
if [ -n "$R" ]; then cp -R "$MIN" "$W/Navi48Metal.bundle"
else
  N48_KEYS="/Library/Application Support/RDNA4/Signing" N48_RCODESIGN="$I/payload/tools/rcodesign" sh "$I/n48-sign.sh" sign "$MIN" "$W/Navi48Metal.bundle"
  /usr/bin/codesign --verify --strict "$W/Navi48Metal.bundle" || { rm -rf "$W"; die "Metal 138 imzasi dogrulanamadi"; }
fi

# ---- from here on a failure puts every file back
restore() {
  rm -rf "$K"; cp -R "$OLDACC" "$K"; own "$K"; [ -n "$R" ] || xattr -cr "$K"
  rm -rf "$D"; cp -R "$OLDMTL" "$D"; own "$D"
  cp -p "$BK/startup.py" "$S"; cp -p "$BK/manifest.json" "$M"; rm -f "$M.tmp" "$S.new"
  [ -n "$R" ] || { chown 0:0 "$S" "$M"; chmod 755 "$S"; chmod 644 "$M"; }
}
ok=0
trap 'rm -rf "$W"; [ "$ok" = 1 ] || { restore; echo "HATA: her sey geri kondu (Accel 0.0.13, Metal 137, eski startup.py ve liste)"; }' EXIT

rm -rf "$D"; cp -R "$W/Navi48Metal.bundle" "$D"; own "$D"
rm -rf "$K"; cp -R "$ACC" "$K"; own "$K"; [ -n "$R" ] || xattr -cr "$K"
cp "$SP" "$S.new"; [ -n "$R" ] || chown 0:0 "$S.new"; chmod 755 "$S.new"; mv -f "$S.new" "$S"
[ -n "$R" ] || /usr/bin/codesign --verify "$K"

/usr/bin/perl "$B/r982b/update-manifest.pl" "$M" "$R" 0.0.15 "$AU"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M.tmp" "$R"
[ -n "$R" ] || chown 0:0 "$M.tmp"; chmod 644 "$M.tmp"; mv -f "$M.tmp" "$M"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "$R" >/dev/null
ok=1
[ -n "$R" ] || /usr/bin/kmutil load -p "$K" >/dev/null 2>&1 || true
echo "KURULDU: Accel $($PB -c 'Print :CFBundleVersion' "$K/Contents/Info.plist") ($AU), Metal $($PB -c 'Print :CFBundleVersion' "$D/Contents/Info.plist"), startup.py, liste"
echo "Simdi hemen yeniden baslat."
