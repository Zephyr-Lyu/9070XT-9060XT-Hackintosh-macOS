/* Bridge AV1 path against a fake kernel VCN service (no IOKit, no GPU). The fake implements the kernel's AV1 rules
 * (vcn_service_abi.h contract + the extra refusals in KERNEL-STATUS.md): it reads struct n48v_av1 from the DECODE and the
 * side area from the view, keeps slot -> fence like the kernel, writes a picture whose bytes name the fence, and the test
 * then checks the bytes the caller got, show_existing pictures, and the refusal paths (no AV1 in the kernel, CREATE refused,
 * a session without the writable view, a DECODE failing mid-stream, a frame of another size).
 * Usage: av1_bridge_test file.ivf [more.ivf ...] */
#include "bridge.h"
#include "av1_fake_kernel.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c, ...) do { if (!(c)) { fails++; if (fails < 30) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } } while (0)
static int fails;

/* ------------------------------------------------------------------ stream */
struct ivf { uint8_t *d; size_t n, at; };
static int ivf_open(struct ivf *f, const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    fseek(fp, 0, SEEK_END); f->n = (size_t)ftell(fp); fseek(fp, 0, SEEK_SET);
    f->d = malloc(f->n);
    const int ok = f->d && fread(f->d, 1, f->n, fp) == f->n && f->n >= 32 && !memcmp(f->d, "DKIF", 4);
    fclose(fp);
    f->at = ok ? (size_t)(f->d[6] | f->d[7] << 8) : 0;
    return ok;
}
static const uint8_t *ivf_next(struct ivf *f, size_t *len) {
    if (f->at + 12 > f->n) return NULL;
    *len = (size_t)f->d[f->at] | (size_t)f->d[f->at + 1] << 8 | (size_t)f->d[f->at + 2] << 16 | (size_t)f->d[f->at + 3] << 24;
    f->at += 12;
    if (*len > f->n - f->at) return NULL;
    const uint8_t *p = f->d + f->at;
    f->at += *len;
    return p;
}
static int seq_of(const char *path, struct n48_av1_seq_info *si) {
    struct ivf f;
    if (!ivf_open(path ? &f : &f, path)) return 0;
    size_t len;
    const uint8_t *tu = ivf_next(&f, &len);
    struct n48_av1 *v = n48_av1_new();
    size_t pos = 0;
    struct n48_av1_info info;
    if (tu) n48_av1_next(v, tu, len, &pos, &info);
    n48_av1_sequence(v, si);
    n48_av1_free(v);
    free(f.d);
    return si->valid;
}

/* plays a stream the way the VT plug-in does; returns the number of shown pictures, -1 on the first error */
static int play(const char *path, struct fake *k, struct n48_bridge *b, int start, int expect_error_at, unsigned *hidden_out, unsigned *existing_out) {
    struct n48_av1_seq_info si;
    if (!seq_of(path, &si)) { CHECK(0, "%s: no sequence header", path); return -1; }
    const uint32_t sample = si.bit_depth > 8 ? 2 : 1, w = si.max_width, h = si.max_height;
    if (start) {
        const int rc = n48_bridge_start_av1(b, w, h, si.bit_depth > 8);
        CHECK(rc == N48_OK, "%s: start %d", path, rc);
        if (rc) return -1;
    }
    struct ivf f;
    ivf_open(&f, path);
    const size_t pitch = ((size_t)w * sample + 63u) & ~(size_t)63u;
    const size_t bytes = pitch * h * 3 / 2;
    uint64_t slot_pic[9] = {0}; /* the fence of the picture this side keeps per slot (the plug-in's retained buffer) */
    int shown = 0;
    unsigned hidden = 0, existing = 0, tu_no = 0;
    size_t len;
    const uint8_t *tu;
    while ((tu = ivf_next(&f, &len))) {
        size_t pos = 0;
        int shown_here = 0;
        for (;;) {
            struct n48_av1_info info;
            const int kind = n48_bridge_av1_next(b, tu, len, &pos, &info);
            if (kind == N48_AV1_END) break;
            if (kind == N48_AV1_SHOW) {
                CHECK(info.slot < 9 && slot_pic[info.slot] == info.fence, "%s TU %u: show_existing slot %u fence %llu, kept %llu", path, tu_no,
                      info.slot, (unsigned long long)info.fence, (unsigned long long)(info.slot < 9 ? slot_pic[info.slot] : 0));
                shown_here++; existing++;
                continue;
            }
            if (kind != N48_AV1_DECODE) { CHECK(0, "%s TU %u: kind %d (%s)", path, tu_no, kind, info.why); free(f.d); return -1; }
            uint8_t *mem = calloc(1, bytes);
            struct n48_nv12_view dst = {mem, bytes, 0, pitch * h, pitch, pitch, w * sample, h};
            struct n48_av1_result res;
            const int rc = n48_bridge_decode_av1(b, &dst, &res);
            if (expect_error_at && k->decodes == (unsigned)expect_error_at) {
                CHECK(rc == N48_ERROR, "%s: injected DECODE failure gave %d", path, rc);
                struct n48_av1_result again;
                CHECK(n48_bridge_decode_av1(b, &dst, &again) == N48_ARGUMENT, "decode without a prepared frame");
                size_t p2 = 0;
                struct n48_av1_info i2;
                const int k2 = n48_bridge_av1_next(b, tu, len, &p2, &i2);
                if (k2 == N48_AV1_DECODE) CHECK(n48_bridge_decode_av1(b, &dst, &again) == N48_DEAD, "a dead bridge decodes");
                free(mem); free(f.d);
                return -2;
            }
            CHECK(rc == N48_OK, "%s TU %u: decode %d (kernel: %s)", path, tu_no, rc, k->why);
            if (rc) { free(mem); free(f.d); return -1; }
            CHECK(res.fence == info.fence && res.slot == info.slot && k->pic.slot == info.slot, "result fence/slot");
            CHECK(mem[0] == (uint8_t)(res.fence & 0xff) && mem[pitch * (h - 1) + w * sample - 1] == (uint8_t)(res.fence & 0xff) &&
                  mem[pitch * h] == (uint8_t)res.slot, "%s TU %u: picture bytes not the decode's", path, tu_no);
            /* what reached the kernel = what the parser built (message, seg/fg, tile bytes) */
            const struct n48_av1 *v = n48_bridge_av1(b);
            size_t tb = 0;
            const uint8_t *tiles = n48_av1_tiles(v, &tb);
            CHECK(!memcmp(&k->msg, n48_av1_message(v), sizeof k->msg) && !memcmp(k->segfg, n48_av1_segfg(v), sizeof k->segfg) &&
                  !memcmp(k->view + k->in_off, tiles, tb) && k->bitstream_bytes == ((tb + 127) & ~(size_t)127), "side area / tiles differ");
            slot_pic[res.slot] = res.fence;
            if (res.show) shown_here++; else hidden++;
            free(mem);
        }
        CHECK(shown_here == 1, "%s TU %u: %d pictures shown", path, tu_no, shown_here);
        shown += shown_here;
        tu_no++;
    }
    free(f.d);
    if (hidden_out) *hidden_out = hidden;
    if (existing_out) *existing_out = existing;
    return shown;
}

int main(int argc, char **argv) {
    if (argc < 2) { printf("usage: av1_bridge_test file.ivf ...\n"); return 2; }
    for (int i = 1; i < argc; i++) {
        struct fake *k = fake_new();
        struct n48_io io = fake_io(k);
        struct n48_bridge *b = n48_bridge_new(&io);
        unsigned hidden = 0, existing = 0;
        const int shown = play(argv[i], k, b, i % 2 == 1 /* odd files: session at start, even: at the first frame */, 0, &hidden, &existing);
        CHECK(n48_bridge_free(b) == N48_OK && k->destroys == 1 && !k->bo_live, "%s: free (destroys %u, BOs %u)", argv[i], k->destroys, k->bo_live);
        printf("%s %s: %d shown, %u decoded (%u hidden), %u show_existing, all side areas / slots / fences as the kernel wants\n",
               shown > 0 ? "PASS" : "FAIL", argv[i], shown, k->decodes, hidden, existing);
        fake_free(k);
    }
    const char *s = argv[1];
    struct n48_av1_seq_info si;
    seq_of(s, &si);
    /* 1. the kernel has no AV1: refused before any CREATE, bridge usable */
    {
        struct fake *k = fake_new(); k->status_flags &= ~(uint32_t)N48V_FLAG_AV1;
        struct n48_io io = fake_io(k); struct n48_bridge *b = n48_bridge_new(&io);
        CHECK(n48_bridge_start_av1(b, si.max_width, si.max_height, si.bit_depth > 8) == N48_UNSUPPORTED && !k->creates, "no-AV1 kernel");
        CHECK(n48_bridge_free(b) == N48_OK, "free after no-AV1");
        fake_free(k);
    }
    /* 2. CREATE refused (Resources: no view slot left) */
    {
        struct fake *k = fake_new(); k->create_refuse = 1;
        struct n48_io io = fake_io(k); struct n48_bridge *b = n48_bridge_new(&io);
        CHECK(n48_bridge_start_av1(b, si.max_width, si.max_height, si.bit_depth > 8) == N48_UNSUPPORTED && k->creates == 1 && !k->bo_live,
              "CREATE refused");
        CHECK(n48_bridge_free(b) == N48_OK && !k->destroys, "free after refused CREATE");
        fake_free(k);
    }
    /* 3. a session without the writable view: given back at once */
    {
        struct fake *k = fake_new(); k->no_view = 1;
        struct n48_io io = fake_io(k); struct n48_bridge *b = n48_bridge_new(&io);
        CHECK(n48_bridge_start_av1(b, si.max_width, si.max_height, si.bit_depth > 8) == N48_UNSUPPORTED && k->destroys == 1 && !k->bo_live,
              "session without view");
        CHECK(n48_bridge_free(b) == N48_OK, "free after no-view");
        fake_free(k);
    }
    /* 4. a DECODE failing mid-stream: N48_ERROR, then the bridge is dead */
    {
        struct fake *k = fake_new(); k->fail_decode_at = 5;
        struct n48_io io = fake_io(k); struct n48_bridge *b = n48_bridge_new(&io);
        CHECK(play(s, k, b, 1, 5, NULL, NULL) == -2, "mid-stream failure not seen");
        n48_bridge_free(b);
        fake_free(k);
    }
    /* 5. a session of another size: the first frame is refused as unsupported */
    {
        struct fake *k = fake_new();
        struct n48_io io = fake_io(k); struct n48_bridge *b = n48_bridge_new(&io);
        CHECK(n48_bridge_start_av1(b, si.max_width + 16, si.max_height, si.bit_depth > 8) == N48_OK, "start other size");
        struct ivf f; ivf_open(&f, s); size_t len; const uint8_t *tu = ivf_next(&f, &len); size_t pos = 0; struct n48_av1_info info;
        CHECK(n48_bridge_av1_next(b, tu, len, &pos, &info) == N48_AV1_UNSUPPORTED && !k->decodes, "frame of another size accepted");
        free(f.d);
        n48_bridge_free(b);
        fake_free(k);
    }
    printf("%s: bridge refusal cases (no AV1 kernel, CREATE refused, no writable view, mid-stream failure, size change)\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
