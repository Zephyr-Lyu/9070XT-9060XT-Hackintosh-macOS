#!/bin/sh
# Undo of install-metal234.sh: Metal 233 from backup/preMetal234. Run as root, restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
/bin/sh $HOME/rdna4-build/r982d/rollback-metal.sh 233 $HOME/rdna4-build/backup/preMetal234
