#!/bin/bash
# Boot-args into the drivers, phase 1 (24 Nov 2026): kernel Navi48Bringup 0.0.991 (WD EFI), RDNA4FB 0.0.26 + Navi48Accel 0.0.17
# (/Library/Extensions), startup.py + apps2.py that accept the driver's built-in switches, and the desktop manifest. Nothing else.
# Run as root; then the user Allows the extensions; the new versions must be in the Auxiliary KC BEFORE the restart.   Undo: rollback-991.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; S=$B/svc991; BK=$B/backup/pre991; M=/usr/local/navi48/desktop/manifest.json
NK=$B/r991/Navi48Bringup.kext; OK=$B/r990/Navi48Bringup.kext
die() { echo "DURDUM: $*"; exit 1; }
sha_of() { /usr/bin/shasum -a 256 "$1" | cut -d' ' -f1; }
uuid_of() { /usr/bin/otool -l "$1" | /usr/bin/awk '/LC_UUID/ {f=1} f && /uuid/ {print toupper($2); exit}'; }
for k in "$NK" "$S/RDNA4FB.kext" "$S/Navi48Accel.kext"; do /usr/bin/codesign --verify --strict "$k" || die "muhur: $k"; done
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "" >/dev/null || die "su anki liste dosyalarla uyusmuyor"
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || die "WD EFI yok"
T="$E/EFI/OC/Kexts/Navi48Bringup.kext"
[ "$(sha_of "$T/Contents/MacOS/Navi48Bringup")" = "$(sha_of "$OK/Contents/MacOS/Navi48Bringup")" ] || die "EFI'deki surucu 0.0.990 degil"
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' /Library/Extensions/RDNA4FB.kext/Contents/Info.plist)" = 0.0.25 ] || die "kurulu RDNA4FB 0.0.25 degil"
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' /Library/Extensions/Navi48Accel.kext/Contents/Info.plist)" = 0.0.16 ] || die "kurulu Accel 0.0.16 degil"
/usr/bin/cmp -s /usr/local/navi48/desktop/startup.py "$S/startup.py.orig" && /usr/bin/cmp -s /usr/local/navi48/apps/apps2.py "$S/apps2.py.orig" || die "startup.py/apps2.py beklenen surum degil"
if [ ! -d "$BK" ]; then
  mkdir -p "$BK"; cp -R "$T" "$BK/Navi48Bringup.kext"; cp -Rp /Library/Extensions/RDNA4FB.kext "$BK/RDNA4FB.kext"; cp -Rp /Library/Extensions/Navi48Accel.kext "$BK/Navi48Accel.kext"
  cp -p /usr/local/navi48/desktop/startup.py "$BK/startup.py"; cp -p /usr/local/navi48/apps/apps2.py "$BK/apps2.py"; cp -p "$M" "$BK/manifest.json"
fi
restore() { rm -rf "$T"; cp -R "$BK/Navi48Bringup.kext" "$T"; for k in RDNA4FB Navi48Accel; do rm -rf "/Library/Extensions/$k.kext"; cp -Rp "$BK/$k.kext" "/Library/Extensions/$k.kext"; done
  cp -p "$BK/startup.py" /usr/local/navi48/desktop/startup.py; cp -p "$BK/apps2.py" /usr/local/navi48/apps/apps2.py; cp -p "$BK/manifest.json" "$M"; rm -f "$M.tmp"; /bin/sync; }
ok=0; trap '[ "$ok" = 1 ] || { restore; echo "HATA: hepsi eski haline geri kondu"; }' EXIT
# kernel (EFI)
STG="$E/EFI/OC/Navi48Bringup-991.staging"; rm -rf "$STG"; cp -R "$NK" "$STG"; /bin/sync
[ "$(sha_of "$STG/Contents/MacOS/Navi48Bringup")" = "$(sha_of "$NK/Contents/MacOS/Navi48Bringup")" ] || exit 1
rm -rf "$T"; mv "$STG" "$T"; /bin/sync
# /Library/Extensions
for k in RDNA4FB Navi48Accel; do
  STG="/Library/Extensions/.$k-991.staging"; rm -rf "$STG"; cp -R "$S/$k.kext" "$STG"; chown -R 0:0 "$STG"; chmod -R go-w "$STG"
  rm -rf "/Library/Extensions/$k.kext"; mv "$STG" "/Library/Extensions/$k.kext"
done
# services
install -o 0 -g 0 -m 755 "$S/startup.py" /usr/local/navi48/desktop/startup.py
install -o 0 -g 0 -m 644 "$S/apps2.py" /usr/local/navi48/apps/apps2.py
rm -rf /usr/local/navi48/desktop/__pycache__ /usr/local/navi48/apps/__pycache__ 2>/dev/null || true
# manifest
X=/Library/Extensions
/usr/bin/python3 -I "$S/manifest-991.py" "$M" "$M.tmp" "$(uuid_of "$NK/Contents/MacOS/Navi48Bringup")" "$(uuid_of "$X/RDNA4FB.kext/Contents/MacOS/RDNA4FB")" "$(uuid_of "$X/Navi48Accel.kext/Contents/MacOS/Navi48Accel")" \
  "$X/RDNA4FB.kext/Contents/Info.plist=$(sha_of "$X/RDNA4FB.kext/Contents/Info.plist")" "$X/RDNA4FB.kext/Contents/MacOS/RDNA4FB=$(sha_of "$X/RDNA4FB.kext/Contents/MacOS/RDNA4FB")" \
  "$X/Navi48Accel.kext/Contents/Info.plist=$(sha_of "$X/Navi48Accel.kext/Contents/Info.plist")" "$X/Navi48Accel.kext/Contents/MacOS/Navi48Accel=$(sha_of "$X/Navi48Accel.kext/Contents/MacOS/Navi48Accel")" \
  "startup.py=$(sha_of /usr/local/navi48/desktop/startup.py)"
# aux_sha256 = the accel binary too
OLDAUX=$(/usr/bin/python3 -I -c 'import json,sys;print(json.load(open(sys.argv[1]))["aux_sha256"])' "$M.tmp"); NEWAUX=$(sha_of "$X/Navi48Accel.kext/Contents/MacOS/Navi48Accel")
/usr/bin/sed -i '' "s/$OLDAUX/$NEWAUX/" "$M.tmp"
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M.tmp" "" >/dev/null || { /usr/bin/perl "$B/r982b/check-manifest.pl" "$M.tmp" ""; exit 1; }
chown 0:0 "$M.tmp"; chmod 644 "$M.tmp"; mv -f "$M.tmp" "$M"; ok=1
echo "KURULDU: cekirdek 0.0.991 (EFI), RDNA4FB 0.0.26, Accel 0.0.17, startup.py, apps2.py, liste. Yedek: $BK"
echo "== kmutil:"; for k in RDNA4FB Navi48Accel; do /usr/bin/kmutil load -p "$X/$k.kext" 2>&1 | tail -2 || true; done
