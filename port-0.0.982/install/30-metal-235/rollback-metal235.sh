#!/bin/sh
# Undo of install-metal235.sh: Metal 234 from backup/preMetal235. Run as root, restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
/bin/sh $HOME/rdna4-build/r982d/rollback-metal.sh 234 $HOME/rdna4-build/backup/preMetal235
