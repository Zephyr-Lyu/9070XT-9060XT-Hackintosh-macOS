#!/bin/sh
# 24 Nov 2026 04:20: after the stage-3 (10-bit) boot failed (WindowServer stopped drawing after its first surfaces) and the user's Reset NVRAM.
# 1. Stage 3 rolled back: NVRAM rdna4-hdr=127 (HDR with HDR + VSC packets, no 10-bit), Metal 224, kernel 0.0.995, RDNA4FB 0.0.29, manifest.
# 2. The persistent NVRAM values the reset wiped (installer defaults + boost + fan curve; memory: rdna4-shutdown-restarts).
# 3. The one-boot switches re-armed (r982/rearm-native.sh, which checks the manifest first).
# Run as root; Allow RDNA4FB if macOS asks; restart with both monitors on.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
B=$HOME/rdna4-build; N=/usr/sbin/nvram
echo "== 1. Asama 3 geri aliniyor"
/bin/sh "$B/hdr/stage3/rollback-hdr3.sh"
echo "== 2. NVRAM kalici ayarlari"
for kv in navi48-gva=1 navi48-vcnrt=2 navi48-dp2idle=1 navi48-dp2hdmi=1 navi48-dp2hidpi=1 navi48-hdmirate=1 navi48-hdmiedid=1 \
          navi48-foreign2=1 navi48-foreign-clk=1 navi48-foreign-pref=1 navi48-boost=2 navi48-fan-zero=0 \
          navi48-fan-curve=56:30,66:37,76:46,84:62,90:85 rdna4-hdr=127; do $N "$kv"; done
echo "== 3. Tek-acilis anahtarlari"
/bin/sh "$B/r982/rearm-native.sh"
$N -s 2>/dev/null || true; /bin/sync
echo "TAMAM: cekirdek 0.0.995, RDNA4FB 0.0.29, Metal 224, rdna4-hdr=$($N rdna4-hdr | cut -f2). Simdi (gerekirse Izin Ver'den sonra) yeniden baslat; iki monitor de acik olsun."
