#!/bin/sh
# S3 step 1: arm ONE identify-only boot WITH the S3 witness (NVRAM navi48-s3probe=2). Needs kernel 0.1.15 + RDNA4FB 0.0.37 LOADED
# (install-k115.sh, then one normal restart). Run as root, then restart. The kernel driver writes the switch back to 0 at the start
# of that boot. Saves the navi48-* NVRAM switches first (evidence-run.sh puts them back; see step0/arm-probe.sh for why).
# Disarm without restarting: arm-evidence-115.sh off
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
S=$HOME/rdna4-build/navi44/stage115
if [ "${1:-}" = off ]; then /usr/sbin/nvram navi48-s3probe=0; /usr/sbin/nvram -s; echo "navi48-s3probe=0 yazildi (kurulu degil)"; exit 0; fi
ks=$(/usr/sbin/kextstat 2>/dev/null)
echo "$ks" | /usr/bin/grep -q 'com.navi48.bringup (0.1.15)' || { echo "DURDUM: yuklu cekirdek 0.1.15 degil (once install-k115.sh + yeniden baslatma)"; exit 1; }
echo "$ks" | /usr/bin/grep -q 'com.hackintosh.RDNA4FB (0.0.37)' || { echo "DURDUM: yuklu RDNA4FB 0.0.37 degil"; exit 1; }
[ "$(/usr/bin/head -1 /usr/local/navi48/nb/state 2>/dev/null)" = verified ] || { echo "DURDUM: nb/state verified degil (bu acilis dogrulanmadan deneme yapma)"; exit 1; }
/usr/sbin/nvram -p | /usr/bin/grep -E '^navi48-' | /usr/bin/grep -vE '^navi48-(s3probe|s3log)' > "$S/nvram-before-probe.txt"
[ -s "$S/nvram-before-probe.txt" ] || { echo "DURDUM: NVRAM anahtarlari okunamadi"; exit 1; }
chmod 644 "$S/nvram-before-probe.txt"
/usr/sbin/nvram navi48-s3probe=2; /usr/sbin/nvram -s; /bin/sync
echo "KURULDU: sonraki acilis identify-only + S3 kaydedicisi. $(/usr/bin/wc -l < "$S/nvram-before-probe.txt" | /usr/bin/tr -d ' ') anahtar kaydedildi."
echo "Simdi yeniden baslat; acilinca: sudo sh $S/evidence-run-115.sh --sleep-in 30 --wake-in 75 --restart-after 90"
