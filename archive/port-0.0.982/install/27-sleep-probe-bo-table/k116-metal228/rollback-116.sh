#!/bin/sh
# Undo of install-116.sh: kernel 0.1.15 and Metal 227 (each from its own backup). Run as root, restart.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
/bin/sh "$B/navi44/stage116/rollback-k116.sh" || echo "cekirdek geri alinamadi (yukariya bak)"
/bin/sh "$B/r982d/rollback-metal.sh" 227 "$B/backup/preMetal228"
