#!/bin/sh
# Undo of install-metal230.sh: Metal 229 and the manifest from backup/preMetal230. Run as root, restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
/bin/sh $HOME/rdna4-build/r982d/rollback-metal.sh 229 $HOME/rdna4-build/backup/preMetal230
