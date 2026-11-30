#!/bin/sh
# Copy-free video decode that is also faster than the copy (24 Nov 2026): kernel 0.1.1 (a session's picture surfaces stay wired between
# decodes: the wired-surface cache) + Navi48VADriver 0.5.11 (surface output on by itself on such a kernel; pitch rule from the card: a
# multiple of 128 samples). Run as root, restart.  Undo: rollback-v101.sh.  Off for one boot: touch /private/tmp/n48va-nosurface
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; S=$B/video10/stage101; BK=$B/backup/preV101
VA=$B/repo/port-0.0.982/install/17-vadriver-0.5.6
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' /Library/GPUBundles/Navi48VADriver.bundle/Contents/Info.plist)" = 510 ] || { echo "DURDUM: kurulu video surucusu 510 degil"; exit 1; }
/bin/sh "$S/install-k101.sh"
if ! /bin/sh "$VA/install-vadriver.sh" 511 "$S/Navi48VADriver.bundle" 510 "$BK-va"; then
  echo "HATA: video surucusu kurulamadi; cekirdek de geri aliniyor"; /bin/sh "$S/rollback-k101.sh" || true; exit 1
fi
echo "KURULDU: cekirdek 0.1.1, Navi48VADriver 511. Simdi yeniden baslat."
