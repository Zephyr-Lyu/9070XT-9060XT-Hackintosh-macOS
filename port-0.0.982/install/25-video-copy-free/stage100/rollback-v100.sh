#!/bin/sh
# Undo of install-v100.sh: Navi48VADriver 509 and kernel 0.0.999 + the manifest. Run as root, restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; BK=$B/backup/preV100
[ -d "$BK-va" ] && /bin/sh "$B/repo/port-0.0.982/install/17-vadriver-0.5.6/rollback-vadriver.sh" 509 "$BK-va"
/bin/sh "$B/video10/stage100/rollback-k100.sh"
/usr/bin/perl "$B/r982b/check-manifest.pl" /usr/local/navi48/desktop/manifest.json "" >/dev/null && echo "liste dosyalarla uyusuyor"
echo "geri alindi: cekirdek 0.0.999, Navi48VADriver 509. Simdi yeniden baslat."
