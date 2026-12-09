#!/bin/sh
# Undo of install-k110.sh: kernel 0.1.9 (WD EFI) and the manifest from wrongstack/sleep/dark/backup-preK110. Run as root, restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; BK=$B/wrongstack/sleep/dark/backup-preK110; M=/usr/local/navi48/desktop/manifest.json
OLDK=ec02e149138ac6e94ee40e24b4145fcc938ce0f75188e91d2b8c6341b026c4f7
[ -d "$BK/Navi48Bringup.kext" ] && [ -f "$BK/manifest.json" ] || { echo "DURDUM: yedek yok"; exit 1; }
[ "$(/usr/bin/shasum -a 256 "$BK/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup" | cut -d' ' -f1)" = "$OLDK" ] || { echo "DURDUM: yedek 0.1.9 degil"; exit 1; }
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || { echo "WD EFI bulunamadi"; exit 1; }
/bin/rm -rf "$E/EFI/OC/Kexts/Navi48Bringup-110.staging"
/bin/rm -rf "$E/EFI/OC/Kexts/Navi48Bringup.kext"; cp -R "$BK/Navi48Bringup.kext" "$E/EFI/OC/Kexts/Navi48Bringup.kext"; /bin/sync
cp -p "$BK/manifest.json" "$M"; chown 0:0 "$M"; chmod 644 "$M"; /bin/sync
echo "cekirdek 0.1.9 ve eski liste geri kondu. Simdi yeniden baslat."
