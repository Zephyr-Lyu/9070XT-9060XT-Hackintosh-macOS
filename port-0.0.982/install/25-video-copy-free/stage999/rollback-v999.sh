#!/bin/sh
# Undo of install-v999.sh: Navi48VADriver 507 and kernel 0.0.998 + the manifest. Run as root, restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; BK=$B/backup/preV999
[ -d "$BK-va" ] && /bin/sh "$B/repo/port-0.0.982/install/17-vadriver-0.5.6/rollback-vadriver.sh" 507 "$BK-va"
/bin/sh "$B/video10/stage999/rollback-k999.sh"
/usr/bin/perl "$B/r982b/check-manifest.pl" /usr/local/navi48/desktop/manifest.json "" >/dev/null && echo "liste dosyalarla uyusuyor"
echo "geri alindi: cekirdek 0.0.998, Navi48VADriver 507. Simdi yeniden baslat."
