#!/bin/sh
# Like arm-evidence-115.sh, for the case "0.1.15 was just installed, 0.1.14 is still the loaded one": the check is the kernel in the EFI
# (it is the one that reads the switch at the next boot), not the loaded version. 0.1.15 differs from 0.1.14 only inside the witness.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
S=$HOME/rdna4-build/navi44/stage115
U=<YOUR-EFI-PARTITION-UUID>
dev=$(/usr/sbin/diskutil info "$U" | /usr/bin/awk '/Device Identifier/{print $3}'); /usr/sbin/diskutil mount "$dev" >/dev/null 2>&1 || true
E=$(/usr/sbin/diskutil info "$dev" | /usr/bin/sed -n 's/^ *Mount Point: *//p'); [ -n "$E" ] || { echo "DURDUM: WD EFI yok"; exit 1; }
[ "$(/usr/bin/shasum -a 256 "$E/EFI/OC/Kexts/Navi48Bringup.kext/Contents/MacOS/Navi48Bringup" | cut -d' ' -f1)" = be190a1f58e438d7d12b7c83596cdf9761178e0cd7a5aeb83b07e57dcadae2fd ] || { echo "DURDUM: EFI'deki cekirdek 0.1.15 degil"; exit 1; }
ks=$(/usr/sbin/kextstat 2>/dev/null)
echo "$ks" | /usr/bin/grep -q 'com.navi48.bringup (0.1.14)' || { echo "DURDUM: yuklu cekirdek 0.1.14 degil"; exit 1; }
echo "$ks" | /usr/bin/grep -q 'com.hackintosh.RDNA4FB (0.0.37)' || { echo "DURDUM: yuklu RDNA4FB 0.0.37 degil"; exit 1; }
[ "$(/usr/bin/head -1 /usr/local/navi48/nb/state 2>/dev/null)" = verified ] || { echo "DURDUM: nb/state verified degil"; exit 1; }
/usr/sbin/nvram -p | /usr/bin/grep -E '^navi48-' | /usr/bin/grep -vE '^navi48-(s3probe|s3log)' > "$S/nvram-before-probe.txt"
[ -s "$S/nvram-before-probe.txt" ] || { echo "DURDUM: NVRAM anahtarlari okunamadi"; exit 1; }
chmod 644 "$S/nvram-before-probe.txt"
/usr/sbin/nvram navi48-s3probe=2; /usr/sbin/nvram -s; /bin/sync
echo "KURULDU: sonraki acilis identify-only + S3 kaydedicisi (cekirdek 0.1.15). $(/usr/bin/wc -l < "$S/nvram-before-probe.txt" | /usr/bin/tr -d ' ') anahtar kaydedildi."
