#!/bin/sh
# Kernel 0.1.68 into the EFI, then NVRAM navi48-s3=1 for the NEXT boot only, in one step. Run as root; wait ~30 s; Apple menu > Restart;
# in that boot: evidence-s3r.sh --sleep-in 30 --wake-in 75 --restart-after 150
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
S=$HOME/rdna4-build/navi44/stage169
/bin/sh "$S/install-k169.sh"
/usr/sbin/nvram navi48-s3=1; /usr/sbin/nvram -s; /bin/sync
echo "KURULDU: sonraki acilista uyku izni var (tek acilis). ~30 s bekleyip Elma menusu > Yeniden Baslat."
