/* av1card: decodes an AV1 or VP9 IVF file on the card through the Navi48 kernel service (bridge library, no VideoToolbox) and prints
 * one MD5 per SHOWN picture, of the picture as planar 4:2:0 (yuv420p, or yuv420p10le for 10-bit), so it compares line by line with
 *   ffmpeg -c:v libdav1d -i x.ivf -f framemd5 -                         (AV1, md5 column)
 *   ffmpeg -c:v vp9 -i x.ivf -fps_mode passthrough -f framemd5 -         (VP9: superframes split, show_existing_frame shown again)
 * Usage: av1card file.ivf [max_frames]. Exit 0 = every picture decoded. Test tool only. */
#include "bridge.h"
#include "native_iokit.h"
#include <CommonCrypto/CommonDigest.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SLOTS 9
static uint8_t *slotPic[SLOTS];
static size_t picBytes;

static void md5_planar(const uint8_t *pic, uint32_t w, uint32_t h, size_t pitch, size_t uvOff, int ten, char out[33]) {
    CC_MD5_CTX c; CC_MD5_Init(&c);
    const size_t bpp = ten ? 2 : 1;
    uint8_t *row = malloc((size_t)w * bpp);
    for (uint32_t y = 0; y < h; y++) {               /* Y */
        const uint8_t *s = pic + (size_t)y * pitch;
        if (!ten) CC_MD5_Update(&c, s, w);
        else { for (uint32_t x = 0; x < w; x++) { uint16_t v = (uint16_t)(s[2*x] | s[2*x+1] << 8) >> 6; row[2*x] = (uint8_t)v; row[2*x+1] = (uint8_t)(v >> 8); } CC_MD5_Update(&c, row, w * 2); }
    }
    const uint32_t cw = (w + 1) / 2, ch = (h + 1) / 2;
    for (int plane = 0; plane < 2; plane++)           /* U then V from the interleaved plane */
        for (uint32_t y = 0; y < ch; y++) {
            const uint8_t *s = pic + uvOff + (size_t)y * pitch;
            for (uint32_t x = 0; x < cw; x++) {
                if (!ten) row[x] = s[2*x + plane];
                else { uint16_t v = (uint16_t)(s[4*x + 2*plane] | s[4*x + 2*plane + 1] << 8) >> 6; row[2*x] = (uint8_t)v; row[2*x+1] = (uint8_t)(v >> 8); }
            }
            CC_MD5_Update(&c, row, cw * bpp);
        }
    free(row);
    unsigned char d[16]; CC_MD5_Final(d, &c);
    for (int i = 0; i < 16; i++) sprintf(out + 2*i, "%02x", d[i]);
}

/* VP9 (kernel 0.0.939+; profile 2 = 10-bit: 0.0.998+): every frame of every superframe goes to n48_bridge_decode_vp9; a key frame of
 * another size or bit depth gets pictures of its size (the bridge replaces the kernel session there). */
static uint32_t slotW[SLOTS], slotH[SLOTS]; static int slotTen[SLOTS];
static int run_vp9(FILE *f, long maxFrames) {
    struct n48_io io = n48_iokit_transport();
    struct n48_bridge *b = n48_bridge_new(&io); if (!b) { fprintf(stderr, "bridge\n"); return 1; }
    int started = 0, ten = 0; uint32_t W = 0, H = 0; size_t pitch = 0, uvOff = 0;
    long samples = 0, decoded = 0, shown = 0, failed = 0, sessions = 0; double ms = 0;
    uint8_t fh[12];
    while (samples < maxFrames && fread(fh, 1, 12, f) == 12) {
        const uint32_t n = fh[0] | fh[1] << 8 | fh[2] << 16 | (uint32_t)fh[3] << 24;
        uint8_t *data = malloc(n ? n : 1); if (!data || fread(data, 1, n, f) != n) { fprintf(stderr, "short file\n"); return 2; }
        uint32_t off[8], sz[8];
        const unsigned nf = n48_vp9_split(data, n, off, sz);
        if (!nf) { printf("sample %ld: superframe index corrupt\n", samples); failed++; free(data); break; }
        for (unsigned i = 0; i < nf; i++) {
            const uint8_t *fr = data + off[i];
            struct n48_vp9_peek pk;
            if (!n48_vp9_peek(fr, sz[i], &pk) || pk.unsupported) { printf("sample %ld frame %u: not for the service\n", samples, i); failed++; goto out; }
            struct n48_vp9_result r;
            if (pk.show_existing) {
                char m[33];
                if (n48_bridge_decode_vp9(b, fr, sz[i], NULL, &r) != N48_OK || r.slot >= SLOTS || !slotPic[r.slot]) {
                    printf("sample %ld: show_existing with no picture\n", samples); failed++; goto out;
                }
                const size_t p = (((size_t)slotW[r.slot] + 255) & ~(size_t)255) * (slotTen[r.slot] ? 2 : 1);
                md5_planar(slotPic[r.slot], slotW[r.slot], slotH[r.slot], p, p * ((slotH[r.slot] + 15) & ~15u), slotTen[r.slot], m);
                printf("%ld %s (show_existing slot %u)\n", shown++, m, r.slot);
                continue;
            }
            if (pk.key && (!started || pk.width != W || pk.height != H || pk.ten != ten)) {
                W = pk.width; H = pk.height; ten = pk.ten;
                if (!started) {
                    const int rc = n48_bridge_start_vp9(b, W, H, ten);
                    if (rc != N48_OK) { printf("session %ux%u %s refused: %d\n", W, H, ten ? "10-bit" : "8-bit", rc); return 1; }
                }
                started = 1; sessions++;
                pitch = (((size_t)W + 255) & ~(size_t)255) * (ten ? 2 : 1); uvOff = pitch * ((H + 15) & ~15u);
                picBytes = uvOff + pitch * ((H + 15) & ~15u) / 2;
                fprintf(stderr, "picture size %ux%u %s, pitch %zu\n", W, H, ten ? "10-bit" : "8-bit", pitch);
            }
            if (!started) { printf("sample %ld: no key frame yet\n", samples); failed++; continue; }
            uint8_t *pic = calloc(1, picBytes);
            struct n48_nv12_view v = { pic, picBytes, 0, uvOff, pitch, pitch, W * (ten ? 2u : 1u), H };
            struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0);
            const int rc = n48_bridge_decode_vp9(b, fr, sz[i], &v, &r);
            clock_gettime(CLOCK_MONOTONIC, &t1); ms += (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
            if (rc != N48_OK) { printf("sample %ld frame %u: decode failed %d (key %u)\n", samples, i, rc, pk.key); free(pic); failed++; goto out; }
            decoded++;
            if (r.show) { char m[33]; md5_planar(pic, W, H, pitch, uvOff, ten, m); printf("%ld %s\n", shown++, m); }
            if (r.slot < SLOTS) { free(slotPic[r.slot]); slotPic[r.slot] = pic; slotW[r.slot] = W; slotH[r.slot] = H; slotTen[r.slot] = ten; } else free(pic);
        }
        free(data); samples++;
    }
out:
    fprintf(stderr, "samples %ld, decoded %ld, shown %ld, failed %ld, sizes %ld, decode %.2f ms/picture\n", samples, decoded, shown, failed, sessions,
            decoded ? ms / decoded : 0);
    n48_bridge_free(b);
    return failed ? 1 : 0;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: av1card file.ivf [max_frames]\n"); return 2; }
    const long maxFrames = argc > 2 ? atol(argv[2]) : 1L << 30;
    FILE *f = fopen(argv[1], "rb"); if (!f) { perror(argv[1]); return 2; }
    uint8_t hdr[32]; if (fread(hdr, 1, 32, f) != 32 || memcmp(hdr, "DKIF", 4)) { fprintf(stderr, "not an IVF\n"); return 2; }
    if (!memcmp(hdr + 8, "VP90", 4)) return run_vp9(f, maxFrames);
    if (memcmp(hdr + 8, "AV01", 4)) { fprintf(stderr, "not an AV1 / VP9 IVF\n"); return 2; }
    struct n48_io io = n48_iokit_transport();
    struct n48_bridge *b = n48_bridge_new(&io); if (!b) { fprintf(stderr, "bridge\n"); return 1; }
    int started = 0, ten = 0; uint32_t W = 0, H = 0; size_t pitch = 0, uvOff = 0;
    long tu = 0, decoded = 0, shown = 0, failed = 0; double ms = 0;
    uint8_t fh[12];
    while (tu < maxFrames && fread(fh, 1, 12, f) == 12) {
        const uint32_t n = fh[0] | fh[1] << 8 | fh[2] << 16 | (uint32_t)fh[3] << 24;
        uint8_t *data = malloc(n); if (!data || fread(data, 1, n, f) != n) { fprintf(stderr, "short file\n"); return 2; }
        size_t pos = 0;
        for (;;) {
            struct n48_av1_info info;
            const int kind = n48_bridge_av1_next(b, data, n, &pos, &info);
            if (kind == N48_AV1_END) break;
            if (kind == N48_AV1_SHOW) {
                char m[33];
                if (info.slot >= SLOTS || !slotPic[info.slot]) { printf("tu %ld: show of slot %u with no picture\n", tu, info.slot); failed++; break; }
                md5_planar(slotPic[info.slot], W, H, pitch, uvOff, ten, m); printf("%ld %s (show_existing slot %u)\n", shown++, m, info.slot);
                continue;
            }
            if (kind != N48_AV1_DECODE) { printf("tu %ld: refused %d (%s)\n", tu, kind, info.why ? info.why : "?"); failed++; break; }
            if (!started) {
                W = info.width; H = info.height; ten = info.bit_depth > 8;
                const int rc = n48_bridge_start_av1(b, W, H, ten);
                if (rc != N48_OK) { printf("session %ux%u %s refused: %d\n", W, H, ten ? "10-bit" : "8-bit", rc); return 1; }
                pitch = (((size_t)W + 255) & ~(size_t)255) * (ten ? 2 : 1); uvOff = pitch * ((H + 15) & ~15u);
                picBytes = uvOff + pitch * ((H + 15) & ~15u) / 2;
                started = 1;
                fprintf(stderr, "session %ux%u %s, pitch %zu\n", W, H, ten ? "10-bit" : "8-bit", pitch);
            }
            uint8_t *pic = calloc(1, picBytes);
            struct n48_nv12_view v = { pic, picBytes, 0, uvOff, pitch, pitch, W * (ten ? 2u : 1u), H };
            struct n48_av1_result r;
            struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0);
            const int rc = n48_bridge_decode_av1(b, &v, &r);
            clock_gettime(CLOCK_MONOTONIC, &t1); ms += (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
            if (rc != N48_OK) { printf("tu %ld: decode failed %d (frame_type %u, order_hint %u, tiles %u)\n", tu, rc, info.frame_type, info.order_hint, info.tiles); free(pic); failed++; goto out; }
            decoded++;
            if (r.show) { char m[33]; md5_planar(pic, W, H, pitch, uvOff, ten, m); printf("%ld %s\n", shown++, m); }
            if (r.slot < SLOTS) { free(slotPic[r.slot]); slotPic[r.slot] = pic; } else free(pic);
        }
        free(data); tu++;
    }
out:
    fprintf(stderr, "temporal units %ld, decoded %ld, shown %ld, failed %ld, decode %.2f ms/picture\n", tu, decoded, shown, failed, decoded ? ms / decoded : 0);
    n48_bridge_free(b);
    return failed ? 1 : 0;
}
