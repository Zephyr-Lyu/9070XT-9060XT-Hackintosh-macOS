/* Kernel 0.1.170 / 8K HEVC: the bridge's own preflight bounds. HEVC sessions up to 8192x4352 pass n48_create_valid (H.264, VP9 and AV1
 * keep 4096x2304); a two-plane view up to 8192 P010 samples per row (16384 bytes) and 4352 rows passes n48_nv12_valid. */
#include "bridge.h"
#include <stdio.h>
#include <stdlib.h>
static int fails, checks;
#define T(c) do { ++checks; if (!(c)) { printf("FAIL %s (line %d)\n", #c, __LINE__); fails++; } } while (0)
static struct n48v_create hevc(uint32_t w, uint32_t h, uint32_t profile) {
    struct n48v_create c = {N48V_VERSION, N48V_CODEC_HEVC, w, h, profile, 0, 7, 0}; return c;
}
int main(void) {
    struct n48v_create c;
    T(n48_create_valid((c = hevc(8192, 4352, 2), &c)) && n48_create_valid((c = hevc(7652, 4304, 2), &c)) && n48_create_valid((c = hevc(7704, 4320, 1), &c)));
    T(n48_create_valid((c = hevc(3840, 2160, 2), &c)) && n48_create_valid((c = hevc(5120, 2160, 2), &c)));
    T(!n48_create_valid((c = hevc(8194, 4320, 2), &c)) && !n48_create_valid((c = hevc(7680, 4354, 2), &c)));
    struct n48v_create v = {N48V_VERSION, N48V_CODEC_VP9, 7680, 4320, 2, 0, N48V_VP9_SLOTS, 0}; T(!n48_create_valid(&v));
    struct n48v_create a = {N48V_VERSION, N48V_CODEC_AV1, 7680, 4320, 2, 0, N48V_AV1_SLOTS, 0}; T(!n48_create_valid(&a));
    struct n48v_create h = {N48V_VERSION, N48V_CODEC_H264, 7680, 4320, 100, 52, 5, 0}; T(!n48_create_valid(&h));
    /* an 8K P010 IOSurface: 32-byte header, pitch 15360, the second plane align(4320, 16) rows later */
    const size_t pitch = 15360, rows = 4320, bytes = 32 + pitch * rows + pitch * rows / 2;
    uint8_t *mem = malloc(bytes);
    struct n48_nv12_view s = {mem, bytes, 32, 32 + pitch * rows, pitch, pitch, 7680 * 2, (uint32_t)rows};
    T(mem && n48_nv12_valid(&s));
    struct n48_nv12_view big = s; big.width = 16386; T(!n48_nv12_valid(&big));
    struct n48_nv12_view tall = s; tall.height = 4354; T(!n48_nv12_valid(&tall));
    free(mem);
    printf("hevc8k bridge: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
