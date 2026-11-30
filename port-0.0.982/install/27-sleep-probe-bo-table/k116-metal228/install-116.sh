#!/bin/sh
# BO table 4096 -> 16384 (26 Nov 2026): Metal 228 (= 227 with libvulkan_radeon's handle table enlarged, bo16k/patch-radv-bo16k.py) and
# kernel 0.1.16 (N48N_MAX_BOS / kMaxMaps 16384). Metal first: if the kernel step then fails, Metal 228 on kernel 0.1.15 behaves like 227.
# Run as root, then restart at once.   Undo: rollback-116.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build
/bin/sh "$B/r982d/install-metal.sh" 228 "$B/metal-build/in228/Navi48Metal.bundle" 227 "$B/backup/preMetal228"
/bin/sh "$B/navi44/stage116/install-k116.sh"
echo "HEPSI KURULDU: Metal 228 + cekirdek 0.1.16. Simdi yeniden baslat."
