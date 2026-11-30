#!/bin/sh
# Metal 232 (28 Nov 2026): a compute kernel's writable texture that was never bound gets another bound storage texture as a stand-in
# (Metal allows unused slots; ANGLE's 3D mipmap kernel binds only the levels that exist). The whole command buffer failed before:
# Google Maps in Edge drew labels but no land / water. Metal 231 + that only.   Run as root, restart.   Undo: rollback-metal232.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
/bin/sh "$B/r982d/install-metal.sh" 232 "$B/metal-build/in232/Navi48Metal.bundle" 231 "$B/backup/preMetal232"
echo "Metal 232 KURULDU. Simdi yeniden baslat."
