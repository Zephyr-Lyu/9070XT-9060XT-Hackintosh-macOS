#!/bin/sh
# Video decode without the plug-in's copy (24 Nov 2026): kernel 0.0.999 (the decoder writes the picture straight into the caller's
# surface, N48V_OUT_SURFACE) + Navi48VADriver 0.5.8 (asks for it, skips its copy when served). Run as root, restart.  Undo: rollback-v999.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; S=$B/video10/stage999; BK=$B/backup/preV999
VA=$B/repo/port-0.0.982/install/17-vadriver-0.5.6
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' /Library/GPUBundles/Navi48VADriver.bundle/Contents/Info.plist)" = 507 ] || { echo "DURDUM: kurulu video surucusu 507 degil"; exit 1; }
/bin/sh "$S/install-k999.sh"
if ! /bin/sh "$VA/install-vadriver.sh" 508 "$S/Navi48VADriver.bundle" 507 "$BK-va"; then
  echo "HATA: video surucusu kurulamadi; cekirdek de geri aliniyor"; /bin/sh "$S/rollback-k999.sh" || true; exit 1
fi
echo "KURULDU: cekirdek 0.0.999, Navi48VADriver 508. Simdi yeniden baslat. (Kapatma: touch /private/tmp/n48va-nosurface, video servisini yeniden acar)"
