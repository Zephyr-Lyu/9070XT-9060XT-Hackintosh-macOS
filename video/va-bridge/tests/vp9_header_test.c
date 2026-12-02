/* host test (0.5.7, copied from video10/tests/vp9_profile2_test.c): the VP9 uncompressed-header parser accepts profile 2 (10-bit) key
 * frames and intra-only frames, refuses 12-bit, profiles 1 / 3 and RGB, and reads the same frame from a profile 0 and a profile 2 header
 * (only the profile differs). 2 Dec 2026 (VP9 VT plug-in): n48_vp9_peek says the same about each header. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "vp9_stream.h"
static uint8_t buf[256]; static unsigned bitpos;
static void put(unsigned v, unsigned n) { for (int i = (int)n - 1; i >= 0; i--) { if ((v >> i) & 1) buf[bitpos >> 3] |= (uint8_t)(0x80 >> (bitpos & 7)); bitpos++; } }
/* kind: 0 key frame, 1 intra-only (not shown). twelve: the ten_or_twelve_bit value. cs: color_space. */
static size_t build(unsigned profile, unsigned kind, unsigned twelve, unsigned cs) {
    memset(buf, 0, sizeof buf); bitpos = 0;
    put(2, 2); put(profile & 1, 1); put(profile >> 1, 1); if (profile == 3) put(0, 1);
    put(0, 1);                                   /* show_existing_frame */
    put(kind ? 1 : 0, 1);                        /* frame_type: 0 = key */
    put(kind ? 0 : 1, 1);                        /* show_frame */
    put(0, 1);                                   /* error_resilient_mode */
    if (!kind) { put(0x498342, 24); if (profile >= 2) put(twelve, 1); put(cs, 3); if (cs != 7) { put(0, 1); if (profile == 1 || profile == 3) put(0, 3); } }
    else { put(1, 1); /* intra_only */ put(0, 2); /* reset_frame_context */ put(0x498342, 24);
           if (profile > 0) { if (profile >= 2) put(twelve, 1); put(cs, 3); if (cs != 7) { put(0, 1); if (profile == 1 || profile == 3) put(0, 3); } }
           put(0xff, 8); /* refresh_frame_flags */ }
    put(63, 16); put(63, 16); put(0, 1);         /* 64 x 64, render size = frame size */
    put(1, 1); put(0, 1); put(0, 2);             /* refresh_frame_context, frame_parallel_decoding_mode, frame_context_idx */
    put(10, 6); put(0, 3); put(0, 1);            /* loop filter level, sharpness, mode_ref_delta_enabled */
    put(60, 8); put(0, 1); put(0, 1); put(0, 1); /* base_q_idx, no deltas */
    put(0, 1);                                   /* segmentation_enabled */
    put(0, 1);                                   /* tile_rows_log2 (64 px wide: no column bits) */
    put(8, 16);                                  /* header_size_in_bytes */
    const size_t hdr = (bitpos + 7) / 8;
    memset(buf + hdr, 0x55, 8 + 16);             /* compressed header + some tile data */
    return hdr + 8 + 16;
}
static int fails;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n", __LINE__, #x); fails++; } } while (0)
static int parse(unsigned profile, unsigned kind, unsigned twelve, unsigned cs, struct n48_vp9_info *info) {
    struct n48_vp9 *v = n48_vp9_new(); struct n48v_decode req; const size_t n = build(profile, kind, twelve, cs);
    if (kind) { /* an intra-only frame needs nothing before it for this check; the parser may want a prior key frame: give one */
        struct n48_vp9_info k; uint8_t save[256]; memcpy(save, buf, sizeof buf); const size_t kn = build(profile, 0, 0, 2);
        if (n48_vp9_prepare(v, buf, kn, &k, &req) == N48_VP9_DECODE) n48_vp9_commit(v);
        memcpy(buf, save, sizeof buf); }
    const int r = n48_vp9_prepare(v, buf, n, info, &req); n48_vp9_free(v);
    /* the plug-in's look before decoding: same size / profile, unsupported exactly where prepare refuses (here: always a valid header) */
    struct n48_vp9_peek pk;
    const int pr = n48_vp9_peek(buf, n, &pk);
    if (!pr || pk.profile != profile || pk.key != !kind || pk.intra_only != (kind ? 1 : 0) || pk.unsupported != (r == N48_VP9_BAD) ||
        (r != N48_VP9_BAD && (pk.width != info->width || pk.height != info->height || pk.ten != (profile == 2)))) {
        printf("FAIL peek: profile %u kind %u twelve %u cs %u: peek %d (profile %u key %u intra %u unsupported %u %ux%u)\n", profile, kind, twelve, cs,
               pr, pk.profile, pk.key, pk.intra_only, pk.unsupported, pk.width, pk.height);
        fails++;
    }
    return r;
}
int main(void) {
    struct n48_vp9_info a, b;
    CHECK(parse(0, 0, 0, 2, &a) == N48_VP9_DECODE); CHECK(a.profile == 0 && a.width == 64 && a.height == 64 && a.key == 1);
    CHECK(parse(2, 0, 0, 2, &b) == N48_VP9_DECODE); CHECK(b.profile == 2 && b.width == 64 && b.height == 64 && b.key == 1);
    CHECK(b.header_bytes == a.header_bytes || b.header_bytes == a.header_bytes + 1); CHECK(b.compressed_bytes == a.compressed_bytes);
    CHECK(parse(2, 0, 1, 2, &b) == N48_VP9_BAD);   /* 12-bit */
    CHECK(parse(2, 0, 0, 7, &b) == N48_VP9_BAD);   /* RGB */
    CHECK(parse(1, 0, 0, 2, &b) == N48_VP9_BAD);   /* 4:4:4 8-bit */
    CHECK(parse(3, 0, 0, 2, &b) == N48_VP9_BAD);
    CHECK(parse(0, 1, 0, 2, &a) == N48_VP9_DECODE); CHECK(a.intra_only == 1 && a.width == 64 && a.refresh == 0xff);
    CHECK(parse(2, 1, 0, 2, &b) == N48_VP9_DECODE); CHECK(b.intra_only == 1 && b.profile == 2 && b.width == 64 && b.refresh == 0xff);
    CHECK(parse(2, 1, 1, 2, &b) == N48_VP9_BAD);   /* 12-bit intra-only */
    puts(fails ? "FAIL" : "PASS: VP9 profile 2 header parsing, n48_vp9_peek agrees");
    return fails;
}
