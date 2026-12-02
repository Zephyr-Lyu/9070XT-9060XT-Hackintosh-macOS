/* 0.1.91 AV1 host test: Mesa's own AV1 context code (VER_2 = VCN 5.0), built from Mesa's headers and its functions copied verbatim
 * by extract_mesa.py, behind three plain C entry points for av1_test.cpp. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "ac_vcn_dec.h"
#include "ac_vcn_av1_default.h"
static inline uint32_t align(uint32_t value, uint32_t alignment) { return (value + alignment - 1) & ~(alignment - 1); }
#ifndef MAX2
#define MAX2(a, b) ((a) > (b) ? (a) : (b))
#endif
#include "mesa_av1_fns.inc"
unsigned mesa_av1_frame_ctx_size(unsigned version) { return ac_vcn_dec_frame_ctx_size_av1(version); }
unsigned mesa_av1_ctx_size(unsigned version) { return ac_vcn_dec_calc_ctx_size_av1(version); }
void mesa_av1_init_probs(unsigned version, uint8_t *prob) { ac_vcn_av1_init_probs(version, prob); }
unsigned mesa_av1_ver2(void) { return RDECODE_AV1_VER_2; }
