#!/bin/sh
# Undo of install-s0.sh: kernel 0.1.10 (WD EFI), RDNA4FB 0.0.36 and the manifest from wrongstack/sleep/s3/step0/backup; the probe
# switch is written to 0. Run as root, Allow RDNA4FB if asked, restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; BK=$B/wrongstack/sleep/s3/step0/backup; M=/usr/local/navi48/desktop/manifest.json; TF=/Library/Extensions/RDNA4FB.kext
OLDK=341b3d2cab210a4a85df2aa63e5a24944bb9df974ad4ca22dc78c1b12ad8c7e2
OLDF=776613e8d41d93a0dcabf515d1594c631ebe7331ed7ab7468dc0d0fb1f67ebbe
sha_of() { /usr/bin/shasum -a 256 "$1" | cut -d' ' -f1; }
[ -d "$BK/Navi48Bringup.kext" ] && [ -d "$BK/RDNA4FB.kext" ] && [ -f "$BK/manifest.json" ] || { echo "DURDUM: yedek yok"; exit 1; }
[ "$(sha_of "$BK/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup")" = "$OLDK" ] || { echo "DURDUM: yedekteki cekirdek 0.1.10 degil"; exit 1; }
[ "$(sha_of "$BK/RDNA4FB.kext/Contents/MacOS/RDNA4FB")" = "$OLDF" ] || { echo "DURDUM: yedekteki RDNA4FB 0.0.36 degil"; exit 1; }
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || { echo "WD EFI bulunamadi"; exit 1; }
/usr/sbin/nvram navi48-s3probe=0 2>/dev/null || true; /usr/sbin/nvram -s 2>/dev/null || true
/bin/rm -rf "$E/EFI/OC/Kexts/Navi48Bringup-111.staging" /Library/Extensions/.RDNA4FB-037.staging
/bin/rm -rf "$E/EFI/OC/Kexts/Navi48Bringup.kext"; cp -R "$BK/Navi48Bringup.kext" "$E/EFI/OC/Kexts/Navi48Bringup.kext"; /bin/sync
/bin/rm -rf "$TF"; cp -Rp "$BK/RDNA4FB.kext" "$TF"
cp -p "$BK/manifest.json" "$M"; chown 0:0 "$M"; chmod 644 "$M"; /bin/sync
/usr/bin/perl "$B/r982b/check-manifest.pl" "$M" "" >/dev/null && echo "liste dosyalarla uyusuyor"
/usr/bin/kmutil load -p "$TF" 2>&1 | tail -3 || true
echo "geri alindi: cekirdek 0.1.10, RDNA4FB 0.0.36, navi48-s3probe=0. Simdi yeniden baslat."
