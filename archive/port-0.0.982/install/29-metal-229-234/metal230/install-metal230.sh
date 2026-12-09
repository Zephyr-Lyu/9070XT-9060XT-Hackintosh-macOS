#!/bin/sh
# Metal 230 (28 Nov 2026): Apple's OpenGL layer (League of Legends client and every other GL application) gets real answers to
# -isComplete / -waitUntilComplete: it rewrote its staging buffers before the GPU had copied them (title-bar icons swapped with their
# neighbours). Metal 229 + that only. Kill file: /private/tmp/n48m-noreswait230.
# Run as root, then restart at once.   Undo: rollback-metal230.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
/bin/sh "$B/r982d/install-metal.sh" 230 "$B/metal-build/in230/Navi48Metal.bundle" 229 "$B/backup/preMetal230"
echo "Metal 230 KURULDU. Simdi yeniden baslat."
