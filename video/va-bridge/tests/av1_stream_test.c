/* Host test of src/av1_stream.c over an IVF file (one temporal unit per IVF frame):
 *  - every frame parses (or the file is expected to be refused: -u), the shown frame count is printed for the caller;
 *  - cancel semantics: each frame is parsed, cancelled, parsed again from the same place: identical request / message / seg+fg / tiles;
 *  - the request obeys the kernel's AV1 rules (vcn_service_pure.h av1Valid / av1SideValid as KERNEL-STATUS.md lists them);
 *  - message (3584 B) and seg/fg buffer (20736 B) are byte-identical to what Mesa's own build_av1_msg makes from the same
 *    header fed the radeonsi / VA way (tests/av1_mesa_ref.c);
 *  - one line per frame header (-v) for tests/av1_check_trace.py (compared with FFmpeg's trace_headers).
 * Usage: av1_stream_test [-v] [-u] [-c av1C.bin] file.ivf */
#include "av1_stream.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int mesa_av1_build(const struct n48_av1_hdr *h, const struct n48_av1_seq_info *s, int slot, const int ref_slot[8],
                   const uint32_t *toff, const uint32_t *tsize, int ntiles, void *msg, void *segfg);

static uint8_t *load(const char *path, size_t *n) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    fseek(fp, 0, SEEK_END);
    long len = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    uint8_t *d = malloc(len > 0 ? (size_t)len : 1);
    if (d && fread(d, 1, (size_t)len, fp) != (size_t)len) { free(d); d = NULL; }
    fclose(fp);
    *n = (size_t)len;
    return d;
}
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; if (fails < 20) { printf("FAIL frame %d: ", frame); printf(__VA_ARGS__); printf("\n"); } } } while (0)

static const char *field_at(size_t off) {
    static const struct { size_t off; const char *name; } map[] = {
        {0, "frame_header_flags"}, {8, "frame_offset"}, {12, "profile.."}, {17, "sb_size.."}, {24, "ref_deltas"}, {32, "mode_deltas"},
        {34, "q"}, {45, "tile_cols.."}, {52, "tile_size_bytes"}, {56, "context_update_tile_id"}, {60, "tile_col_start_sb"},
        {320, "tile_row_start_sb"}, {580, "sizes"}, {600, "superres/order_hint_bits"}, {602, "ref_frame_map"}, {612, "ref_frame_offset"},
        {644, "frame_refs"}, {651, "sign_bias"}, {658, "bit_depth"}, {660, "feature_data"}, {916, "feature_mask"}, {924, "cdef"},
        {990, "lr"}, {996, "p010.."}, {1004, "film_grain"}, {1170, "uncompressed_header_size"}, {1176, "global_motion"},
        {1528, "tile_info"}, {3576, "reserved"}, {3584, "end"}};
    const char *n = "?";
    for (size_t i = 0; i < sizeof map / sizeof map[0]; i++) if (map[i].off <= off) n = map[i].name;
    return n;
}

int main(int argc, char **argv) {
    int verbose = 0, expect_refusal = 0;
    const char *cfg = NULL, *path = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-v")) verbose = 1;
        else if (!strcmp(argv[i], "-u")) expect_refusal = 1;
        else if (!strcmp(argv[i], "-c") && i + 1 < argc) cfg = argv[++i];
        else path = argv[i];
    }
    size_t n = 0;
    uint8_t *d = path ? load(path, &n) : NULL;
    if (!d || n < 32 || memcmp(d, "DKIF", 4)) { printf("FAIL cannot read IVF %s\n", path ? path : "(none)"); return 2; }
    struct n48_av1 *v = n48_av1_new();
    int frame = 0;
    if (cfg) {
        size_t cn = 0;
        uint8_t *c = load(cfg, &cn);
        const int r = c ? n48_av1_config(v, c, cn) : N48_AV1_BAD;
        CHECK(r == N48_AV1_END || (expect_refusal && r == N48_AV1_UNSUPPORTED), "av1C refused (%d)", r);
        struct n48_av1_seq_info si;
        n48_av1_sequence(v, &si);
        if (verbose) printf("av1C: valid %u profile %u bits %u %ux%u\n", si.valid, si.profile, si.bit_depth, si.max_width, si.max_height);
        free(c);
        if (r == N48_AV1_UNSUPPORTED && expect_refusal) { printf("REFUSED av1C (as expected)\n"); return 0; }
    }
    static uint8_t msg[3584], segfg[20736], m2[sizeof(rvcn_dec_message_av1_t)];
    static rvcn_dec_av1_segment_fg_t sf2;
    size_t at = 32 + 0 * (size_t)(d[6] | d[7] << 8);
    at = (size_t)(d[6] | d[7] << 8); /* IVF header length */
    unsigned shown = 0, decoded = 0, hidden = 0, existing = 0, grain = 0, tiles_max = 0, tus = 0, mesa_ok = 0;
    int refused = 0;
    while (at + 12 <= n && !refused) {
        const size_t len = (size_t)d[at] | (size_t)d[at + 1] << 8 | (size_t)d[at + 2] << 16 | (size_t)d[at + 3] << 24;
        at += 12;
        if (len > n - at) { printf("FAIL truncated IVF\n"); return 2; }
        const uint8_t *tu = d + at;
        at += len;
        tus++;
        size_t pos = 0;
        for (;;) {
            struct n48_av1_info info;
            const size_t start = pos;
            int kind = n48_av1_next(v, tu, len, &pos, &info);
            if (kind == N48_AV1_END) break;
            if (kind == N48_AV1_UNSUPPORTED || kind == N48_AV1_BAD || kind == N48_AV1_MISSING) {
                if (expect_refusal && kind == N48_AV1_UNSUPPORTED) { printf("REFUSED (as expected): %s\n", info.why); refused = 1; break; }
                CHECK(0, "kind %d: %s", kind, info.why);
                refused = 1;
                break;
            }
            const struct n48_av1_hdr *h = n48_av1_header(v);
            if (kind == N48_AV1_SHOW) {
                existing++; shown++;
                if (verbose) printf("F %d se=1 idx=%d type=%u slot=%u fence=%llu\n", frame, h->frame_to_show_map_idx, info.frame_type,
                                    info.slot, (unsigned long long)info.fence);
                frame++;
                continue;
            }
            /* cancel, parse again: the same result */
            struct n48v_decode req1 = *n48_av1_request(v);
            memcpy(msg, n48_av1_message(v), sizeof msg);
            memcpy(segfg, n48_av1_segfg(v), sizeof segfg);
            size_t tb1 = 0;
            const uint8_t *t1 = n48_av1_tiles(v, &tb1);
            uint8_t *tcopy = malloc(tb1 ? tb1 : 1);
            memcpy(tcopy, t1, tb1);
            n48_av1_cancel(v);
            size_t pos2 = start;
            struct n48_av1_info info2;
            kind = n48_av1_next(v, tu, len, &pos2, &info2);
            size_t tb2 = 0;
            const uint8_t *t2 = n48_av1_tiles(v, &tb2);
            CHECK(kind == N48_AV1_DECODE && pos2 == pos && !memcmp(&req1, n48_av1_request(v), sizeof req1) &&
                  !memcmp(msg, n48_av1_message(v), sizeof msg) && !memcmp(segfg, n48_av1_segfg(v), sizeof segfg) &&
                  tb1 == tb2 && !memcmp(tcopy, t2, tb1), "parse after cancel differs");
            free(tcopy);
            const struct n48v_decode *req = n48_av1_request(v);
            const struct n48v_av1 *p = (const struct n48v_av1 *)(const void *)&req->pic;
            const rvcn_dec_message_av1_t *m = n48_av1_message(v);
            /* kernel rules */
            CHECK(p->slot < N48V_AV1_SLOTS && !p->flags, "slot %u", p->slot);
            for (int i = 0; i < 8; i++) {
                CHECK(p->ref_slot[i] == N48V_AV1_NONE ? p->ref_fence[i] == 0 : (p->ref_slot[i] < N48V_AV1_SLOTS && p->ref_slot[i] != p->slot &&
                      p->ref_fence[i] && p->ref_fence[i] < req->fence), "ref %d slot %u fence %llu", i, p->ref_slot[i], (unsigned long long)p->ref_fence[i]);
                CHECK(m->ref_frame_map[i] == (p->ref_slot[i] == N48V_AV1_NONE ? 0x7f : p->ref_slot[i]), "ref_frame_map");
            }
            const int intra = h->frame_type == 0 || h->frame_type == 2;
            for (int i = 0; i < 7; i++) {
                if (intra) CHECK(p->frame_refs[i] == N48V_AV1_NONE && m->frame_refs[i] == 0x7f, "intra frame names a reference");
                else CHECK(p->frame_refs[i] < 8 && p->ref_slot[p->frame_refs[i]] != N48V_AV1_NONE && m->frame_refs[i] == p->ref_slot[p->frame_refs[i]],
                           "inter frame reference %d", i);
            }
            for (size_t i = 24 + 2 * sizeof(uint32_t) * 0; i < 0; i++) {}
            CHECK(intra ? m->primary_ref_frame == 7 : m->primary_ref_frame <= 7, "primary_ref_frame %u", m->primary_ref_frame);
            CHECK(m->frame_type <= 3 && m->chroma_format == 1 && m->curr_pic_idx == p->slot, "frame_type/chroma/curr");
            const unsigned count = (unsigned)m->tile_cols * m->tile_rows;
            CHECK(m->tile_cols >= 1 && m->tile_rows >= 1 && m->tile_cols <= 64 && m->tile_rows <= 64 && count <= 256 &&
                  m->context_update_tile_id < count, "tiles %ux%u ctx %u", m->tile_cols, m->tile_rows, m->context_update_tile_id);
            for (unsigned i = 0; i < 256; i++) {
                if (i < count) CHECK(m->tile_info[i].size && m->tile_info[i].offset + (uint64_t)m->tile_info[i].size <= tb2, "tile %u outside", i);
                else CHECK(!m->tile_info[i].size && !m->tile_info[i].offset, "tile %u past the count", i);
            }
            CHECK(req->bitstream_bytes == tb2 && tb2 <= N48V_AV1_SIDE_OFFSET && req->fence == info2.fence, "bitstream bytes / fence");
            for (unsigned i = 0; i < sizeof req->pic - sizeof *p; i++) CHECK(!((const uint8_t *)&req->pic)[sizeof *p + i], "pic tail not zero");
            /* Mesa */
            struct n48_av1_seq_info si;
            n48_av1_sequence(v, &si);
            int ref_slot[8];
            for (int i = 0; i < 8; i++) ref_slot[i] = p->ref_slot[i] == N48V_AV1_NONE ? -1 : (int)p->ref_slot[i];
            uint32_t toff[256], tsz[256];
            for (int i = 0; i < 256; i++) { toff[i] = m->tile_info[i].offset; tsz[i] = m->tile_info[i].size; }
            memset(&sf2, 0, sizeof sf2);
            const int mr = mesa_av1_build(h, &si, (int)p->slot, ref_slot, toff, tsz, (int)count, m2, &sf2);
            CHECK(!mr, "Mesa refused the frame");
            if (!mr) {
                size_t diff = sizeof m2;
                for (size_t i = 0; i < sizeof m2; i++) if (((const uint8_t *)m)[i] != m2[i]) { diff = i; break; }
                CHECK(diff == sizeof m2, "message differs from Mesa's at byte %zu (%s): ours %02x Mesa %02x", diff, field_at(diff),
                      diff < sizeof m2 ? ((const uint8_t *)m)[diff] : 0, diff < sizeof m2 ? m2[diff] : 0);
                size_t fd = sizeof sf2;
                for (size_t i = 0; i < sizeof sf2; i++) if (((const uint8_t *)n48_av1_segfg(v))[i] != ((const uint8_t *)&sf2)[i]) { fd = i; break; }
                CHECK(fd == sizeof sf2, "seg/fg buffer differs from Mesa's at byte %zu", fd);
                if (diff == sizeof m2 && fd == sizeof sf2) mesa_ok++;
            }
            if (verbose)
                printf("F %d se=0 type=%d show=%d showable=%d order=%d refresh=%d q=%d prf=%d seg=%d lf=%d,%d cdef=%d grain=%d seed=%d "
                       "tiles=%dx%d w=%u h=%u slot=%u fence=%llu refs=%d,%d,%d,%d,%d,%d,%d\n",
                       frame, h->frame_type, h->show_frame, h->showable_frame, h->order_hint, h->refresh_frame_flags, h->base_q_idx,
                       h->primary_ref_frame, h->segmentation_enabled, h->loop_filter_level[0], h->loop_filter_level[1], h->cdef_bits,
                       h->film_grain.apply_grain, h->film_grain.grain_seed, h->TileCols, h->TileRows, info2.width, info2.height, info2.slot,
                       (unsigned long long)info2.fence, h->ref_frame_idx[0], h->ref_frame_idx[1], h->ref_frame_idx[2], h->ref_frame_idx[3],
                       h->ref_frame_idx[4], h->ref_frame_idx[5], h->ref_frame_idx[6]);
            n48_av1_commit(v);
            decoded++;
            if (info2.show_frame) shown++; else hidden++;
            if (info2.apply_grain) grain++;
            if (count > tiles_max) tiles_max = count;
            frame++;
        }
    }
    if (expect_refusal && !refused) { printf("FAIL expected a refusal\n"); fails++; }
    struct n48_av1_seq_info si;
    n48_av1_sequence(v, &si);
    printf("%s %s: %u TUs, %u decoded (%u hidden), %u show_existing, %u shown, %u with grain, max %u tiles, %u-bit %ux%u, Mesa-identical %u/%u\n",
           fails ? "FAIL" : "PASS", path, tus, decoded, hidden, existing, shown, grain, tiles_max, si.bit_depth, si.max_width, si.max_height,
           mesa_ok, decoded);
    printf("SHOWN %u\n", shown);
    n48_av1_free(v);
    free(d);
    return fails != 0;
}
