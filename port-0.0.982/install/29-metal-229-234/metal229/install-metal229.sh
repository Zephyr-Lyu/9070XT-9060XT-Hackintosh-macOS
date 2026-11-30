#!/bin/sh
# Metal 229 (28 Nov 2026): false colours at the login screen / on monitor 2. An 'l10r' (10-bit) display surface is copied into its scanout
# slot as ARGB8888 (one converting blit) unless it is the main DP monitor's frame in HDR mode. Kill file: /private/tmp/n48m-noconv10.
# Run as root, then restart at once.   Undo: rollback-metal229.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
/bin/sh "$B/r982d/install-metal.sh" 229 "$B/metal-build/in229/Navi48Metal.bundle" 228 "$B/backup/preMetal229"
echo "Metal 229 KURULDU. Simdi yeniden baslat."
