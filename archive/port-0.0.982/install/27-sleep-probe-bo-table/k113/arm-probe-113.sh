#!/bin/sh
# S3 step 0: arm ONE identify-only boot (NVRAM navi48-s3probe=1). Needs kernel 0.1.11 + RDNA4FB 0.0.37 LOADED (install-s0.sh, then
# one normal restart). Run as root, then restart. The kernel driver writes the switch back to 0 at the start of that boot.
# Saves the navi48-* NVRAM switches first: the boot guard (nb/nbguard.sh) clears its one-boot switches in a boot where the driver
# shows no state, and probe-run.sh puts them back from this file.   Disarm without restarting: arm-probe.sh off
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
S=$HOME/rdna4-build/wrongstack/sleep/s3/step0
if [ "${1:-}" = off ]; then /usr/sbin/nvram navi48-s3probe=0; /usr/sbin/nvram -s; echo "navi48-s3probe=0 yazildi (kurulu degil)"; exit 0; fi
ks=$(/usr/sbin/kextstat 2>/dev/null)
echo "$ks" | /usr/bin/grep -q 'com.navi48.bringup (0.1.13)' || { echo "DURDUM: yuklu cekirdek 0.1.13 degil (once install-k113.sh + yeniden baslatma)"; exit 1; }
echo "$ks" | /usr/bin/grep -q 'com.hackintosh.RDNA4FB (0.0.37)' || { echo "DURDUM: yuklu RDNA4FB 0.0.37 degil"; exit 1; }
[ "$(/usr/bin/head -1 /usr/local/navi48/nb/state 2>/dev/null)" = verified ] || { echo "DURDUM: nb/state verified degil (bu acilis dogrulanmadan deneme yapma)"; exit 1; }
/usr/sbin/nvram -p | /usr/bin/grep -E '^navi48-' | /usr/bin/grep -v '^navi48-s3probe' > "$S/nvram-before-probe.txt"
[ -s "$S/nvram-before-probe.txt" ] || { echo "DURDUM: NVRAM anahtarlari okunamadi"; exit 1; }
chmod 644 "$S/nvram-before-probe.txt"
/usr/sbin/nvram navi48-s3probe=1; /usr/sbin/nvram -s; /bin/sync
echo "KURULDU: sonraki acilis identify-only (surucu karta baglanmaz, RDNA4FB uykuyu engellemez). $(/usr/bin/wc -l < "$S/nvram-before-probe.txt" | /usr/bin/tr -d ' ') anahtar kaydedildi."
echo "Simdi yeniden baslat; acilinca: sudo sh $S/probe-run.sh"
