#!/bin/sh
# Metal 231 (28 Nov 2026): 3D texture views (3D -> 3D, a level range) for every client, not only OpenGL. Edge's Google Maps asked for
# one, got nil, its upload into it was skipped and the WebGL context was lost (black map). Metal 230 + that only.
# Run as root, then restart at once.   Undo: rollback-metal231.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
/bin/sh "$B/r982d/install-metal.sh" 231 "$B/metal-build/in231/Navi48Metal.bundle" 230 "$B/backup/preMetal231"
echo "Metal 231 KURULDU. Simdi yeniden baslat."
