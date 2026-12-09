#!/bin/sh
# Kernel 0.1.66 / RDNA4FB 0.0.42 / Navi48Accel 0.0.19 must be the LOADED ones; only the one-boot sleep switch for the NEXT boot.
# Run as root; wait ~30 s; Apple menu > Restart. (28 Nov 2026: manual sleep test from the Apple menu, then a second sleep in the same boot.)
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
/usr/sbin/kextstat 2>/dev/null | /usr/bin/grep -q 'com.navi48.bringup (0.1.66)' || { echo "DURDUM: yuklu cekirdek 0.1.66 degil"; exit 1; }
/usr/sbin/kextstat 2>/dev/null | /usr/bin/grep -q 'com.hackintosh.RDNA4FB (0.0.42)' || { echo "DURDUM: yuklu RDNA4FB 0.0.42 degil"; exit 1; }
/usr/sbin/kextstat 2>/dev/null | /usr/bin/grep -q 'com.navi48.accelprobe (0.0.19)' || { echo "DURDUM: yuklu Navi48Accel 0.0.19 degil"; exit 1; }
st=$(/usr/bin/head -1 /usr/local/navi48/nb/state 2>/dev/null)
[ "$st" = verified ] || [ "$st" = healed ] || { echo "DURDUM: nb/state '$st' (verified/healed degil)"; exit 1; }
[ "$(/usr/sbin/nvram navi48-nativeboot 2>/dev/null | /usr/bin/awk '{print $2}')" = 1 ] || { echo "DURDUM: navi48-nativeboot 1 degil"; exit 1; }
/usr/sbin/nvram navi48-s3=1; /usr/sbin/nvram -s 2>/dev/null || true; /bin/sync
echo "KURULDU: sonraki acilista uyku izni var (tek acilis). ~30 s bekleyip Elma menusu > Yeniden Baslat."
