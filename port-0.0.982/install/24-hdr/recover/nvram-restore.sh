#!/bin/sh
# After the Reset NVRAM of 24 Nov 2026 04:18: the persistent navi48 values (installer defaults + boost + fan curve) and rdna4-hdr=127 (HDR + VSC,
# no 10-bit: a test boot that isolates the 10-bit path), then the one-boot switches (r982/rearm-native.sh checks the manifest first). No file changes.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
N=/usr/sbin/nvram
for kv in navi48-gva=1 navi48-vcnrt=2 navi48-dp2idle=1 navi48-dp2hdmi=1 navi48-dp2hidpi=1 navi48-hdmirate=1 navi48-hdmiedid=1 \
          navi48-foreign2=1 navi48-foreign-clk=1 navi48-foreign-pref=1 navi48-boost=2 navi48-fan-zero=0 \
          navi48-fan-curve=56:30,66:37,76:46,84:62,90:85 rdna4-hdr=127; do $N "$kv"; done
/bin/sh $HOME/rdna4-build/r982/rearm-native.sh
$N -s 2>/dev/null || true; /bin/sync
echo "NVRAM: $($N rdna4-hdr | tr '\t' '=') $($N navi48-boost | tr '\t' '=') $($N navi48-fan-curve | tr '\t' '=')"
