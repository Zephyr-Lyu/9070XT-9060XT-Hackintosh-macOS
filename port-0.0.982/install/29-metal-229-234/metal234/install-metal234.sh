#!/bin/sh
# Metal 234 (28 Nov 2026): the varyings of a function that asks air.get_num_samples (ANGLE's WebGL shaders with multisampling) are read
# for the pipeline's raster sample count. Before, the reader refused them ("no varyings ... declaration order kept") and fragment inputs
# were linked by declaration order: Google Maps in Edge on a 1x (1080p) monitor, where WebGL uses 4x MSAA, drew black blobs only.
# Metal 233 + that only.   Run as root, restart.   Undo: rollback-metal234.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
/bin/sh "$B/r982d/install-metal.sh" 234 "$B/metal-build/in234/Navi48Metal.bundle" 233 "$B/backup/preMetal234"
echo "Metal 234 KURULDU. Simdi yeniden baslat."
