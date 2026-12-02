#!/bin/sh
# 0.1.91 AV1 host tests of the kernel VCN service. Usage: tests/av1/av1_test.sh [mesa-tree]
# mesa-tree = a Mesa 26.2.5 source tree (argument, else $MESA_SRC). The tests compare our structs and
# tables with Mesa's own header / functions. Builds into tests/av1/build (not tracked).
set -eu
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
K=$(CDPATH= cd -- "$HERE/../.." && pwd)
M=${1:-${MESA_SRC:-}}
[ -n "$M" ] && [ -f "$M/src/amd/common/ac_vcn_dec.h" ] || { echo "usage: $0 <mesa-26.2.5-tree> (or MESA_SRC=...)" >&2; exit 2; }
B=$HERE/build
mkdir -p "$B"
MESA_INC="-I$HERE/stub -I$M/src/amd/common -I$M/src -I$M/include -I$M/src/amd"
FLAGS="-Wall -Wextra -g -fsanitize=address,undefined -fno-omit-frame-pointer"
echo "== (a) wire structs against Mesa's header"
python3 "$HERE/gen_fields.py" "$K/src/amd/vcn_decode_wire.h" "$M/src/amd/common/ac_vcn_dec.h" "$M/src/amd/common/ac_vcn_av1_default.h" "$B/fields.inc"
clang++ -std=c++17 $FLAGS -Wno-missing-field-initializers -Wno-unused-parameter -Wno-unused-const-variable -Wno-unused-function -Wno-invalid-offsetof \
  $MESA_INC -I"$K/src/amd" -I"$B" "$HERE/wire_test.cpp" -o "$B/wire_test"
"$B/wire_test"
echo "== (b)-(d) default frame contexts, pure layer, message"
python3 "$HERE/extract_mesa.py" "$M/src/amd/common/ac_vcn_dec.c" "$B/mesa_av1_fns.inc" \
  ac_vcn_dec_frame_ctx_size_av1 ac_vcn_dec_calc_ctx_size_av1 ac_vcn_av1_init_mode_probs ac_vcn_av1_init_mv_probs \
  ac_vcn_av1_default_coef_probs ac_vcn_vcn4_av1_init_mode_probs ac_vcn_vcn4_av1_init_mv_probs ac_vcn_vcn4_av1_default_coef_probs \
  ac_vcn_av1_init_probs
clang $FLAGS -Wno-unused-function -Wno-unused-const-variable -Wno-unused-parameter $MESA_INC -I"$B" -c "$HERE/mesa_side.c" -o "$B/mesa_side.o"
clang++ -std=c++17 $FLAGS -Wno-missing-field-initializers -I"$K/src/amd" "$HERE/av1_test.cpp" \
  "$K/src/amd/vcn_service_av1.cpp" "$K/src/amd/vcn_service_message.cpp" "$K/src/amd/vcn_ring.cpp" "$K/src/amd/vcn_firmware.cpp" "$K/src/amd/vcn_decode.cpp" \
  "$K/src/amd/vcn_decode_fixture.cpp" "$B/mesa_side.o" -o "$B/av1_test"
"$B/av1_test"
echo "AV1 HOST TESTS PASSED"
