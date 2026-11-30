#!/bin/sh
# Undo of install-v10.sh: the VP9 capability script, Navi48VADriver 506, kernel 0.0.997 and the manifest. Run as root, restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; G=/usr/local/navi48/gva; BK=$B/backup/preV10
[ -f "$BK/gva-boot.py" ] && { cp -p "$BK/gva-boot.py" "$G/gva-boot.py"; chown 0:0 "$G/gva-boot.py"; chmod 644 "$G/gva-boot.py"; }
rm -f "$G/vp9_10.plist"
[ -d "$BK-va" ] && /bin/sh "$B/repo/port-0.0.982/install/17-vadriver-0.5.6/rollback-vadriver.sh" 506 "$BK-va"
/bin/sh "$B/video10/stage/rollback-k998.sh"
/usr/bin/perl "$B/r982b/check-manifest.pl" /usr/local/navi48/desktop/manifest.json "" >/dev/null && echo "liste dosyalarla uyusuyor"
echo "geri alindi: cekirdek 0.0.997, Navi48VADriver 506. Simdi yeniden baslat."
