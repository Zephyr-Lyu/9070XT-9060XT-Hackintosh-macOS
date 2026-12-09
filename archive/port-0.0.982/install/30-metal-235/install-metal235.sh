#!/bin/sh
# Metal 235 (29 Nov 2026): the Metal 227 final-pass rule also in SDR on the main monitor: a composite is presented only into a surface a
# final pass (GPUPass) has targeted since that IOSurface id was last identified. In a scaled HiDPI mode (3008x1692 on the 4K) a working
# surface that had inherited a former scanout surface's id was presented: Finder / System Settings glass sidebars faded or vanished on
# hover until a display-mode change. Kill file (live, 1 s): /private/tmp/n48m-nofinalrule235. Metal 234 + that only.
# Run as root, restart.   Undo: rollback-metal235.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
/bin/sh "$B/r982d/install-metal.sh" 235 "$B/metal-build/in235/Navi48Metal.bundle" 234 "$B/backup/preMetal235"
echo "Metal 235 KURULDU. Simdi yeniden baslat."
