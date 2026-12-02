/* Film grain template: src/av1_grain.c against Mesa's own ac_vcn_av1_init_film_grain_buffer (extracted, tests/av1_mesa_ref.c)
 * for random valid parameter sets, both bit depths, every AR lag; VER_2 (VCN 5.0) only: Mesa's VER_0/1 layout copies columns
 * 73..79 of its luma temp block, which it never writes (stack bytes), so those outputs are not reproducible even in Mesa. */
#include "av1_wire.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void mesa_av1_grain(unsigned version, const void *params, void *buf);
static uint32_t rng = 12345;
static unsigned rnd(unsigned n) { rng = rng * 1664525u + 1013904223u; return (rng >> 8) % n; }
static void points(unsigned char p[][2], unsigned char *num, unsigned max) {
    *num = (unsigned char)rnd(max + 1);
    unsigned v = rnd(16);
    for (unsigned i = 0; i < *num; i++) { p[i][0] = (unsigned char)v; p[i][1] = (unsigned char)rnd(256); v += 1 + rnd(255 / (max + 1)); if (v > 255) { *num = (unsigned char)(i + 1); break; } }
}
int main(void) {
    static rvcn_dec_av1_fg_init_buf_t a, b;
    int bad = 0, runs = 0;
    for (int it = 0; it < 400; it++) {
        rvcn_dec_film_grain_params_t p;
        memset(&p, 0, sizeof p);
        p.apply_grain = 1;
        points(p.scaling_points_y, &p.num_y_points, 14);
        p.chroma_scaling_from_luma = (unsigned char)(rnd(4) == 0);
        if (!p.chroma_scaling_from_luma) { points(p.scaling_points_cb, &p.num_cb_points, 10); points(p.scaling_points_cr, &p.num_cr_points, 10); }
        p.scaling_shift = (unsigned char)(8 + rnd(4));
        p.ar_coeff_lag = (unsigned char)rnd(4);
        for (int i = 0; i < 24; i++) p.ar_coeffs_y[i] = (signed char)(rnd(256) - 128);
        for (int i = 0; i < 25; i++) { p.ar_coeffs_cb[i] = (signed char)(rnd(256) - 128); p.ar_coeffs_cr[i] = (signed char)(rnd(256) - 128); }
        p.ar_coeff_shift = (unsigned char)(6 + rnd(4));
        p.bit_depth_minus_8 = (unsigned char)(rnd(2) * 2);
        p.grain_scale_shift = (unsigned char)rnd(4);
        p.random_seed = (unsigned short)rnd(65536);
        const unsigned version = RDECODE_AV1_VER_2;
        memset(&a, 0, sizeof a); memset(&b, 0, sizeof b);
        n48_av1_film_grain_buffer(version, &p, &a);
        mesa_av1_grain(version, &p, &b);
        runs++;
        if (memcmp(&a, &b, sizeof a)) { if (bad++ < 5) printf("FAIL grain set %d (version %u, lag %u, %u-bit)\n", it, version, p.ar_coeff_lag, 8 + p.bit_depth_minus_8); }
    }
    printf("%s: %d film grain templates byte-identical to Mesa's (%d differ)\n", bad ? "FAIL" : "PASS", runs - bad, bad);
    return bad != 0;
}
