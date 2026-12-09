#!/bin/sh
# Undo of install-metal231.sh: Metal 230 and the manifest from backup/preMetal231. Run as root, restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
/bin/sh $HOME/rdna4-build/r982d/rollback-metal.sh 230 $HOME/rdna4-build/backup/preMetal231
