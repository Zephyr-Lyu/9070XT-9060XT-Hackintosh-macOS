#!/bin/sh
# Undo of install-metal227.sh: Metal 226 and the manifest from backup/preMetal227. Run as root, restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
/bin/sh $HOME/rdna4-build/r982d/rollback-metal.sh 226 $HOME/rdna4-build/backup/preMetal227
