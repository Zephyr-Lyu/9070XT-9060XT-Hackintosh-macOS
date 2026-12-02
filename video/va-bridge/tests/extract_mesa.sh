#!/bin/sh
# Copies Mesa's own AV1 message / film grain code (src/amd/common/ac_vcn_dec.c, MIT, Copyright 2017 Advanced Micro Devices,
# Inc.) out of the Mesa tree for the host comparison tests: build_av1_msg, ac_vcn_av1_init_film_grain_buffer and helpers,
# unchanged. Usage: extract_mesa.sh <mesa ac_vcn_dec.c> <out.inc>
set -eu
src=$1; out=$2
{
  echo "/* extracted from $src (Mesa, MIT, Copyright 2017 Advanced Micro Devices, Inc.) by tests/extract_mesa.sh */"
  grep -E '^#define RDECODE_DITHERING_' "$src"
  awk '/^#define LUMA_BLOCK_SIZE_Y/{on=1} on{print} on && /^ac_vcn_av1_init_film_grain_buffer\(/{f=1} f && /^}/{exit}' "$src"
  awk '/^build_av1_msg\(/{print "static uint32_t"; on=1} on{print} on && /^}/{exit}' "$src"
} > "$out"
grep -q '^build_av1_msg(' "$out" && grep -q '^ac_vcn_av1_init_film_grain_buffer(' "$out"
