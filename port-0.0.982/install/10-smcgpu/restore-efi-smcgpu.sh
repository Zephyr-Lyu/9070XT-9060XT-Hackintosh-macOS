#!/bin/sh
# restore-efi-smcgpu.sh: puts the EFI folder back from ~/rdna4-build/backup/efi-pre-smcgpu (taken before SMCNavi48GPU). Run as root.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
DISK=${DISK:-disk2s1}
BK=${BK:-$HOME/rdna4-build/backup/efi-pre-smcgpu-$DISK}
[ -f "$BK/EFI/OC/config.plist" ] || { echo "DURDUM: yedek yok"; exit 1; }
diskutil mount $DISK >/dev/null
MP=$(diskutil info $DISK | awk -F': *' '/Mount Point/ {print $2}')
[ -d "$MP/EFI/OC" ] || { echo "DURDUM: EFI bulunamadi"; exit 1; }
cp -p "$BK/EFI/OC/config.plist" "$MP/EFI/OC/config.plist"
[ -d "$MP/EFI/OC/Kexts/SMCNavi48GPU.kext" ] && mv "$MP/EFI/OC/Kexts/SMCNavi48GPU.kext" "$HOME/rdna4-build/backup/SMCNavi48GPU.kext.removed-$(date +%H%M%S)"
/usr/bin/diff -rq "$BK/EFI" "$MP/EFI" && echo "GERI ALINDI: EFI yedekle ayni"
