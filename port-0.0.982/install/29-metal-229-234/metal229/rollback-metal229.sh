#!/bin/sh
# Undo of install-metal229.sh: Metal 228 and the manifest from backup/preMetal229. Run as root, restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
/bin/sh $HOME/rdna4-build/r982d/rollback-metal.sh 228 $HOME/rdna4-build/backup/preMetal229
