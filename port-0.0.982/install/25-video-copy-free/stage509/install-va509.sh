#!/bin/sh
# Navi48VADriver 0.5.9 (24 Nov 2026): surface output also for surfaces whose luma plane starts after a header; logs why a surface is not
# used. Plug-in only (kernel 0.0.999 stays). Run as root; then the video services are restarted (no reboot). Undo: rollback-va509.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
/bin/sh "$B/repo/port-0.0.982/install/17-vadriver-0.5.6/install-vadriver.sh" 509 "$B/video10/stage509/Navi48VADriver.bundle" 508 "$B/backup/preVA509"
/usr/bin/killall VTDecoderXPCService 2>/dev/null || true
echo "KURULDU: Navi48VADriver 509; video servisleri yeniden baslatildi. Videoyu yeniden yukleyin."
