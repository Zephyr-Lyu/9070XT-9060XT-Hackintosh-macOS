#!/bin/sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
/bin/sh $HOME/rdna4-build/repo/port-0.0.982/install/17-vadriver-0.5.6/rollback-vadriver.sh 508 $HOME/rdna4-build/backup/preVA509
/usr/bin/killall VTDecoderXPCService 2>/dev/null || true
