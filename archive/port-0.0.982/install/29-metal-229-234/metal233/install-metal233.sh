#!/bin/sh
# Metal 233 (28 Nov 2026): (1) a non-normalized integer vertex format (Short2, UChar4, ...) feeding a float shader input is converted
# like Metal does (Vulkan SSCALED / USCALED): WebGL vertexAttribPointer(SHORT/BYTE, normalized=false) drew nothing (Google Maps in
# Edge: labels only, no land / water). Kill file /private/tmp/n48m-noscaled233. (2) a view of a combined depth/stencil texture can be a
# render-pass attachment (both aspects). Metal 232 + that only.   Run as root, restart.   Undo: rollback-metal233.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
/bin/sh "$B/r982d/install-metal.sh" 233 "$B/metal-build/in233/Navi48Metal.bundle" 232 "$B/backup/preMetal233"
echo "Metal 233 KURULDU. Simdi yeniden baslat."
