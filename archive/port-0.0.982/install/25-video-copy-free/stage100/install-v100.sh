#!/bin/sh
# Copy-free video decode for real picture surfaces (24 Nov 2026): kernel 0.1.0 (the luma plane may start inside its page: CoreVideo's
# 32-byte header; pitch any multiple of 16) + Navi48VADriver 0.5.10 (asks for it; relaxations off until proven on the card, switch file
# /private/tmp/n48va-surf). Run as root, restart.  Undo: rollback-v100.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; S=$B/video10/stage100; BK=$B/backup/preV100
VA=$B/repo/port-0.0.982/install/17-vadriver-0.5.6
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' /Library/GPUBundles/Navi48VADriver.bundle/Contents/Info.plist)" = 509 ] || { echo "DURDUM: kurulu video surucusu 509 degil"; exit 1; }
/bin/sh "$S/install-k100.sh"
if ! /bin/sh "$VA/install-vadriver.sh" 510 "$S/Navi48VADriver.bundle" 509 "$BK-va"; then
  echo "HATA: video surucusu kurulamadi; cekirdek de geri aliniyor"; /bin/sh "$S/rollback-k100.sh" || true; exit 1
fi
echo "KURULDU: cekirdek 0.1.0, Navi48VADriver 510. Simdi yeniden baslat."
