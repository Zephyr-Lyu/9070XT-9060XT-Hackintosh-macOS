/* host test (2 Dec 2026, VP9 VT plug-in): the VP9 parser over locally encoded IVF streams (vp9_media.sh), no kernel:
 *   - every sample splits into frames (superframes), every frame parses (or the stream must be refused: -u);
 *   - n48_vp9_peek (the plug-in's look before a decode) agrees with n48_vp9_prepare: profile, key / intra-only size, show_frame,
 *     show_existing, and the shown picture of a show_existing_frame is one a reference names;
 *   - the reference map names at most 8 of the 9 slots, and the slot a frame was written to is named when it refreshed a reference;
 *   - prints "SHOWN n": shown pictures, which the script compares with FFmpeg's framemd5 count.
 * Usage: vp9_stream_test [-u] file.ivf */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vp9_stream.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; if (fails < 20) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } } while (0)

int main(int argc, char **argv) {
    const int unsupported = argc > 2 && !strcmp(argv[1], "-u");
    const char *path = argv[argc - 1];
    FILE *fp = fopen(path, "rb");
    if (argc < 2 || !fp) { printf("usage: vp9_stream_test [-u] file.ivf\n"); return 2; }
    fseek(fp, 0, SEEK_END);
    const size_t n = (size_t)ftell(fp);
    fseek(fp, 0, SEEK_SET);
    uint8_t *d = malloc(n);
    if (!d || fread(d, 1, n, fp) != n || n < 32 || memcmp(d, "DKIF", 4) || memcmp(d + 8, "VP90", 4)) { printf("FAIL: not a VP9 IVF\n"); return 2; }
    fclose(fp);
    struct n48_vp9 *v = n48_vp9_new();
    size_t at = (size_t)(d[6] | d[7] << 8);
    unsigned samples = 0, frames = 0, shown = 0, hidden = 0, existing = 0, keys = 0, refused = 0;
    while (at + 12 <= n) {
        const size_t len = (size_t)d[at] | (size_t)d[at + 1] << 8 | (size_t)d[at + 2] << 16 | (size_t)d[at + 3] << 24;
        at += 12;
        if (len > n - at) break;
        uint32_t off[8], sz[8];
        const unsigned nf = n48_vp9_split(d + at, len, off, sz);
        CHECK(nf >= 1, "sample %u: superframe index corrupt", samples);
        for (unsigned i = 0; i < nf; i++) {
            const uint8_t *fr = d + at + off[i];
            struct n48_vp9_peek pk;
            struct n48_vp9_info info;
            struct n48v_decode req;
            const int ok = n48_vp9_peek(fr, sz[i], &pk);
            const int kind = n48_vp9_prepare(v, fr, sz[i], &info, &req);
            frames++;
            if (kind == N48_VP9_BAD) {
                refused++;
                CHECK(unsupported && pk.unsupported, "sample %u frame %u refused by the parser (peek %d, profile %u)", samples, i, ok, pk.profile);
                continue;
            }
            CHECK(ok && !pk.unsupported && pk.profile == info.profile && pk.show_frame == info.show_frame, "sample %u frame %u: peek / prepare differ", samples, i);
            if (kind == N48_VP9_SHOW) {
                existing++; shown++;
                CHECK(pk.show_existing && (n48_vp9_named_slots(v) >> info.slot & 1), "sample %u: show_existing of a slot no reference names", samples);
                continue;
            }
            CHECK(!pk.show_existing && pk.key == info.key && pk.intra_only == info.intra_only, "sample %u frame %u: key / intra-only", samples, i);
            if (pk.key || pk.intra_only) CHECK(pk.width == info.width && pk.height == info.height && pk.ten == (info.profile == 2),
                                              "sample %u frame %u: peek size %ux%u, parser %ux%u", samples, i, pk.width, pk.height, info.width, info.height);
            else CHECK(!pk.width && !pk.height, "inter frame with a peeked size");
            CHECK(!(n48_vp9_named_slots(v) >> info.slot & 1), "frame written into a slot a reference names");
            n48_vp9_commit(v);
            const uint32_t named = n48_vp9_named_slots(v);
            CHECK(named < (1u << N48V_VP9_SLOTS) && __builtin_popcount(named) <= 8, "reference map names %x", named);
            CHECK(!info.refresh || (named >> info.slot & 1), "refreshing frame's slot not named");
            keys += info.key;
            if (info.show_frame) shown++; else hidden++;
        }
        at += len;
        samples++;
    }
    n48_vp9_free(v);
    free(d);
    if (unsupported) CHECK(refused == frames, "-u: %u of %u frames refused", refused, frames);
    printf("%s %s: %u samples, %u frames (%u key, %u hidden, %u show_existing, %u refused)\nSHOWN %u\n", fails ? "FAIL" : "PASS", path, samples,
           frames, keys, hidden, existing, refused, shown);
    return fails != 0;
}
