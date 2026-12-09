#!/bin/sh
# Undo of install-metal233.sh: Metal 232 from backup/preMetal233. Run as root, restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
/bin/sh $HOME/rdna4-build/r982d/rollback-metal.sh 232 $HOME/rdna4-build/backup/preMetal233
