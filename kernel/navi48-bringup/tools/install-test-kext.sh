#!/bin/sh
# install-test-kext.sh: put a locally built Navi48Bringup.kext into the OpenCore EFI this Mac booted from, then refresh the
# desktop service's manifest (it pins the driver's UUID). For testing a source change on the developer's own Mac.
#
#   sudo sh kernel/navi48-bringup/tools/install-test-kext.sh kernel/navi48-bringup/build/Navi48Bringup.kext [framebuffer/rdna4fb/build/RDNA4FB.kext]
#
# With the second argument the framebuffer driver is replaced too (/Library/Extensions, then the auxiliary kext collection is rebuilt).
#
# The EFI is the one whose Navi48Bringup.kext has the UUID of the driver macOS runs now, so a second disk's EFI is never touched.
# No copy of the old kext is kept: the way back is the same command with the release's kext
# ("/Volumes/RDNA4 <version>/RDNA4 Install.app/Contents/Resources/Installer/payload/EFI-Kexts/Navi48Bringup.kext").
set -eu
NEW=${1:?usage: install-test-kext.sh <Navi48Bringup.kext>}
REPO=$(cd "$(dirname "$0")/../../.." && pwd)
die() { echo "ERROR: $*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || die "run with sudo"
[ -f "$NEW/Contents/MacOS/Navi48Bringup" ] || die "not a Navi48Bringup.kext: $NEW"
FB=${2:-}
[ -z "$FB" ] || [ -f "$FB/Contents/MacOS/RDNA4FB" ] || die "not a RDNA4FB.kext: $FB"
uuid() { dwarfdump --uuid "$1" 2>/dev/null | awk '{print $2; exit}'; }
LOADED=$(kextstat -l -b com.navi48.bringup 2>/dev/null | grep -o -E '[0-9A-F]{8}-([0-9A-F]{4}-){3}[0-9A-F]{12}' | head -1)
[ -n "$LOADED" ] || die "Navi48Bringup is not loaded: cannot tell which EFI this Mac booted from"
WANT=$(uuid "$NEW/Contents/MacOS/Navi48Bringup")
echo "running driver: $LOADED"
echo "new driver:     $WANT"

EFI=; MOUNTED_HERE=
for dev in $(diskutil list | awk '/EFI/ {print $NF}'); do
  mp=$(diskutil info "$dev" | awk -F': *' '/Mount Point/ {print $2}')
  here=
  if [ -z "$mp" ]; then
    diskutil mount "$dev" >/dev/null 2>&1 || continue
    mp=$(diskutil info "$dev" | awk -F': *' '/Mount Point/ {print $2}'); here=1
    [ -n "$mp" ] || continue
  fi
  k="$mp/EFI/OC/Kexts/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup"
  if [ -f "$k" ] && [ "$(uuid "$k")" = "$LOADED" ]; then EFI=$mp; MOUNTED_HERE=$here; echo "EFI: $dev at $mp"; break; fi
  [ -n "$here" ] && diskutil unmount "$dev" >/dev/null 2>&1 || true
done
[ -n "$EFI" ] || die "no EFI partition holds the running Navi48Bringup.kext"

K="$EFI/EFI/OC/Kexts/Navi48Bringup.kext"
rm -rf "$K.new" && cp -R "$NEW" "$K.new"
[ "$(uuid "$K.new/Contents/MacOS/Navi48Bringup")" = "$WANT" ] || die "the copy on the EFI does not match (nothing replaced)"
rm -rf "$K" && mv "$K.new" "$K"
sync
[ "$(uuid "$K/Contents/MacOS/Navi48Bringup")" = "$WANT" ] || die "replace failed"
echo "installed: $K"

if [ -n "$FB" ]; then
  FBW=$(uuid "$FB/Contents/MacOS/RDNA4FB")
  L=/Library/Extensions/RDNA4FB.kext
  rm -rf "$L.new" && cp -R "$FB" "$L.new" && chown -R root:wheel "$L.new" && chmod -R go-w "$L.new"
  [ "$(uuid "$L.new/Contents/MacOS/RDNA4FB")" = "$FBW" ] || die "the RDNA4FB copy does not match (nothing replaced)"
  rm -rf "$L" && mv "$L.new" "$L"
  echo "installed: $L ($FBW)"
  # macOS puts a changed kext into the auxiliary collection only after the user allowed it. This request is what makes it ask
  # (the installer does the same); "kmutil install --update-all" alone left the old RDNA4FB loaded (10 Dec 2026).
  kmutil load -p "$L" 2>&1 | sed 's/^/  kmutil: /' || true
  kmutil install --update-all >/dev/null 2>&1 || true
  echo "RDNA4FB: if macOS asks, ALLOW it (System Settings -> Privacy & Security) and restart after that."
  echo "         Restarted before allowing: the old RDNA4FB stays loaded; allow it, then restart once more. Check: its UUID $FBW is loaded."
fi

sh "$REPO/installer/n48-install-root.sh" manifest "$EFI"
grep -q "$WANT" /usr/local/navi48/desktop/manifest.json || die "the desktop manifest does not name the new driver"
echo "desktop manifest updated"
[ -n "$MOUNTED_HERE" ] && diskutil unmount "$EFI" >/dev/null 2>&1 || true
echo "DONE: restart the Mac"
