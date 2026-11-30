#!/bin/sh
# Undo of install-metal232.sh: Metal 231 from backup/preMetal232. Run as root, restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
/bin/sh $HOME/rdna4-build/r982d/rollback-metal.sh 231 $HOME/rdna4-build/backup/preMetal232
