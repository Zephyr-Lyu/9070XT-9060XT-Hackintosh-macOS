/* SPDX-License-Identifier: MIT
 * VP9 profile 0 / profile 2 (10-bit, since 0.5.7) uncompressed header (VP9 bitstream specification 6.2 / 7.2; cross-checked against libvpx
 * vp9_decodeframe.c read_uncompressed_header) and the per-stream state behind the kernel's picture request.
 */
#include "vp9_stream.h"
#include <stdlib.h>
#include <string.h>

struct rb { const uint8_t *d; size_t bits, pos; int bad; };
static unsigned f(struct rb *r, unsigned n) {
    unsigned v = 0;
    while (n--) {
        if (r->pos >= r->bits) { r->bad = 1; return 0; }
        v = (v << 1) | ((r->d[r->pos >> 3] >> (7 - (r->pos & 7))) & 1u);
        r->pos++;
    }
    return v;
}
static int su(struct rb *r, unsigned n) { int v = (int)f(r, n); return f(r, 1) ? -v : v; }

struct state {
    int8_t ref_deltas[4], mode_deltas[2];
    uint8_t seg_mask[8], seg_abs;       /* feature enabled bits per segment, abs/delta flag */
    int16_t seg_data[8][4];
    uint32_t last_w, last_h;
    uint8_t have_last, last_show, last_key, last_intra;
    int8_t map_slot[8];                 /* VP9 reference map -> session slot, -1 = nothing yet */
    uint64_t map_fence[8];
    uint32_t map_w[8], map_h[8];
    uint64_t fence;
};
struct n48_vp9 { struct state cur, next; int pending; };

struct n48_vp9 *n48_vp9_new(void) {
    struct n48_vp9 *v = calloc(1, sizeof *v);
    if (v) memset(v->cur.map_slot, -1, sizeof v->cur.map_slot);
    return v;
}
void n48_vp9_free(struct n48_vp9 *v) { free(v); }
void n48_vp9_commit(struct n48_vp9 *v) { if (v && v->pending) { v->cur = v->next; v->pending = 0; } }
void n48_vp9_cancel(struct n48_vp9 *v) { if (v) v->pending = 0; }

unsigned n48_vp9_split(const uint8_t *data, size_t bytes, uint32_t offset[8], uint32_t size[8]) {
    if (!data || !bytes || bytes > UINT32_MAX) return 0;
    const unsigned marker = data[bytes - 1];
    if ((marker & 0xe0u) == 0xc0u) {
        const unsigned frames = (marker & 7u) + 1u, mag = ((marker >> 3) & 3u) + 1u;
        const size_t index = 2u + (size_t)mag * frames;
        if (bytes >= index && data[bytes - index] == marker) {
            const uint8_t *p = data + bytes - index + 1;
            size_t at = 0;
            unsigned n = 0;
            for (unsigned i = 0; i < frames; ++i) {
                uint32_t s = 0;
                for (unsigned k = 0; k < mag; ++k) s |= (uint32_t)p[i * mag + k] << (8 * k);
                if (s > bytes - index - at) return 0;
                if (s) { offset[n] = (uint32_t)at; size[n] = s; ++n; }
                at += s;
            }
            return n;
        }
    }
    offset[0] = 0; size[0] = (uint32_t)bytes;
    return 1;
}

uint32_t n48_vp9_named_slots(const struct n48_vp9 *v) {
    uint32_t named = 0;
    if (v) for (unsigned i = 0; i < 8; ++i) if (v->cur.map_slot[i] >= 0) named |= 1u << v->cur.map_slot[i];
    return named;
}

int n48_vp9_peek(const uint8_t *data, size_t bytes, struct n48_vp9_peek *o) {
    if (!o) return 0;
    memset(o, 0, sizeof *o);
    if (!data || !bytes) return 0;
    struct rb r = {data, bytes * 8, 0, 0};
    if (f(&r, 2) != 2) return 0;
    unsigned profile = f(&r, 1);
    profile |= f(&r, 1) << 1;
    if (profile == 3 && f(&r, 1)) return 0;   /* reserved_zero */
    o->profile = (uint8_t)profile;
    o->ten = profile >= 2;
    o->unsupported = profile == 1 || profile == 3;
    if (f(&r, 1)) { o->show_existing = o->show_frame = 1; o->existing_idx = (uint8_t)f(&r, 3); return !r.bad; }
    const unsigned type = f(&r, 1), show = f(&r, 1), err = f(&r, 1);
    o->show_frame = (uint8_t)show;
    o->key = !type;
    unsigned color = !type;
    if (type) {
        if (!show) o->intra_only = (uint8_t)f(&r, 1);
        if (!err) f(&r, 2);
        if (!o->intra_only) return !r.bad;    /* an inter frame: size from its references */
        color = profile > 0;                  /* intra_only: profile 0 has no color_config (8-bit 4:2:0) */
    }
    if (f(&r, 24) != 0x498342) return 0;
    if (color) {
        if (profile >= 2 && f(&r, 1)) o->unsupported = 1;           /* 12-bit */
        if (f(&r, 3) == 7) o->unsupported = 1;                      /* RGB */
        else {
            o->full_range = (uint8_t)f(&r, 1);
            if (profile == 1 || profile == 3) f(&r, 3);             /* subsampling_x / _y / reserved */
        }
    }
    if (o->intra_only) f(&r, 8);                                    /* refresh_frame_flags */
    o->width = f(&r, 16) + 1;
    o->height = f(&r, 16) + 1;
    return !r.bad;
}

static int clamp63(int v) { return v < 0 ? 0 : v > 63 ? 63 : v; }

int n48_vp9_prepare(struct n48_vp9 *v, const uint8_t *data, size_t bytes, struct n48_vp9_info *info,
                    struct n48v_decode *req) {
    if (!v || !data || !bytes || !info || !req || bytes > N48V_MAX_BITSTREAM) return N48_VP9_BAD;
    memset(info, 0, sizeof *info);
    memset(req, 0, sizeof *req);
    v->pending = 0;
    v->next = v->cur;
    struct state *s = &v->next;
    struct rb r = {data, bytes * 8, 0, 0};
    if (f(&r, 2) != 2) return N48_VP9_BAD;
    unsigned profile = f(&r, 1);
    profile |= f(&r, 1) << 1;
    if (profile == 3) f(&r, 1);
    info->profile = (uint8_t)profile;
    if (f(&r, 1)) { /* show_existing_frame */
        const unsigned idx = f(&r, 3);
        if (r.bad || v->cur.map_slot[idx] < 0) return N48_VP9_BAD;
        info->show_existing = info->show_frame = 1;
        info->slot = (uint32_t)v->cur.map_slot[idx];
        info->fence = v->cur.map_fence[idx];
        info->width = v->cur.map_w[idx];
        info->height = v->cur.map_h[idx];
        return N48_VP9_SHOW;
    }
    /* 0.5.7: profile 2 (10-bit 4:2:0, kernel 0.0.998) beside profile 0. Profiles 1 and 3 (4:4:4 / 4:2:2) stay with software. */
    if (profile != 0 && profile != 2) return N48_VP9_BAD;
    const unsigned type = f(&r, 1), show = f(&r, 1), err = f(&r, 1); /* type 0 = key frame */
    unsigned intra_only = 0, reset = 0, refresh = 0xff, hp = 0, interp = 0, w = 0, h = 0;
    unsigned ref_idx[3] = {0, 0, 0}, sign[3] = {0, 0, 0};
    if (!type) {
        if (f(&r, 24) != 0x498342) return N48_VP9_BAD;
        if (profile == 2 && f(&r, 1)) return N48_VP9_BAD; /* color_config: ten_or_twelve_bit, 1 = 12-bit */
        if (f(&r, 3) == 7) return N48_VP9_BAD; /* RGB is not a profile 0 / 2 colour space */
        f(&r, 1);                              /* colour range (profile 2 has no subsampling bits: 4:2:0) */
        w = f(&r, 16) + 1; h = f(&r, 16) + 1;
        if (f(&r, 1)) f(&r, 32);               /* render size */
    } else {
        if (!show) intra_only = f(&r, 1);
        if (!err) reset = f(&r, 2);
        if (intra_only) {
            if (f(&r, 24) != 0x498342) return N48_VP9_BAD;
            if (profile == 2) { /* intra_only with profile > 0 carries color_config before refresh_frame_flags */
                if (f(&r, 1)) return N48_VP9_BAD; /* 12-bit */
                if (f(&r, 3) == 7) return N48_VP9_BAD;
                f(&r, 1);
            }
            refresh = f(&r, 8);
            w = f(&r, 16) + 1; h = f(&r, 16) + 1;
            if (f(&r, 1)) f(&r, 32);
        } else {
            refresh = f(&r, 8);
            for (unsigned i = 0; i < 3; ++i) { ref_idx[i] = f(&r, 3); sign[i] = f(&r, 1); }
            unsigned found = 0;
            for (unsigned i = 0; i < 3 && !found; ++i)
                if (f(&r, 1)) { found = 1; w = v->cur.map_w[ref_idx[i]]; h = v->cur.map_h[ref_idx[i]]; }
            if (!found) { w = f(&r, 16) + 1; h = f(&r, 16) + 1; }
            if (f(&r, 1)) f(&r, 32);
            hp = f(&r, 1);
            static const uint8_t literal[4] = {1, 0, 2, 3}; /* smooth, regular, sharp, bilinear */
            interp = f(&r, 1) ? 4u : literal[f(&r, 2)];
        }
    }
    unsigned refresh_ctx = 0, parallel = 1;
    if (!err) { refresh_ctx = f(&r, 1); parallel = f(&r, 1); }
    unsigned ctx_idx = f(&r, 2);
    const unsigned intra = !type || intra_only;
    if (intra || err) { /* setup_past_independence */
        memset(s->seg_mask, 0, sizeof s->seg_mask);
        memset(s->seg_data, 0, sizeof s->seg_data);
        s->seg_abs = 0;
        s->ref_deltas[0] = 1; s->ref_deltas[1] = 0; s->ref_deltas[2] = -1; s->ref_deltas[3] = -1;
        s->mode_deltas[0] = s->mode_deltas[1] = 0;
        ctx_idx = 0;
    }
    const unsigned level = f(&r, 6), sharp = f(&r, 3), delta_on = f(&r, 1);
    unsigned delta_update = 0;
    if (delta_on && (delta_update = f(&r, 1))) {
        for (unsigned i = 0; i < 4; ++i) if (f(&r, 1)) s->ref_deltas[i] = (int8_t)su(&r, 6);
        for (unsigned i = 0; i < 2; ++i) if (f(&r, 1)) s->mode_deltas[i] = (int8_t)su(&r, 6);
    }
    const unsigned base_q = f(&r, 8);
    const int y_dc = f(&r, 1) ? su(&r, 4) : 0, uv_dc = f(&r, 1) ? su(&r, 4) : 0, uv_ac = f(&r, 1) ? su(&r, 4) : 0;
    const unsigned seg_on = f(&r, 1);
    unsigned seg_map = 0, seg_temporal = 0, seg_update = 0;
    uint8_t tree[7], pred[3];
    memset(tree, 255, sizeof tree);
    memset(pred, 255, sizeof pred);
    if (seg_on) {
        if ((seg_map = f(&r, 1))) {
            for (unsigned i = 0; i < 7; ++i) if (f(&r, 1)) tree[i] = (uint8_t)f(&r, 8);
            if ((seg_temporal = f(&r, 1)))
                for (unsigned i = 0; i < 3; ++i) if (f(&r, 1)) pred[i] = (uint8_t)f(&r, 8);
        }
        if ((seg_update = f(&r, 1))) {
            static const uint8_t bits[4] = {8, 6, 2, 0};
            s->seg_abs = (uint8_t)f(&r, 1);
            for (unsigned i = 0; i < 8; ++i) {
                s->seg_mask[i] = 0;
                for (unsigned j = 0; j < 4; ++j) {
                    int value = 0;
                    if (f(&r, 1)) {
                        s->seg_mask[i] |= (uint8_t)(1u << j);
                        value = (int)f(&r, bits[j]);
                        if (j < 2 && f(&r, 1)) value = -value;
                    }
                    s->seg_data[i][j] = (int16_t)value;
                }
            }
        }
    }
    if (r.bad || !w || !h) return N48_VP9_BAD;
    const unsigned sb = (((w + 7) >> 3) + 7) >> 3;
    unsigned min_log2 = 0, max_log2 = 1, cols = 0, rows = 0;
    while ((64u << min_log2) < sb) ++min_log2;
    while ((sb >> max_log2) >= 4) ++max_log2;
    --max_log2;
    for (cols = min_log2; cols < max_log2 && f(&r, 1);) ++cols;
    if (f(&r, 1)) rows = 1 + f(&r, 1);
    const unsigned first = f(&r, 16);
    const size_t header = (r.pos + 7) / 8;
    if (r.bad || !first || header + first >= bytes) return N48_VP9_BAD;

    struct n48v_vp9 *p = (struct n48v_vp9 *)(void *)&req->pic;
    _Static_assert(sizeof(struct n48v_vp9) <= sizeof req->pic, "VP9 picture fits the request");
    /* The slot of this picture: any slot the reference map does not name (9 slots, 8 map entries). */
    unsigned used = 0, slot = 0;
    for (unsigned i = 0; i < 8; ++i) if (v->cur.map_slot[i] >= 0) used |= 1u << v->cur.map_slot[i];
    while (slot < N48V_VP9_SLOTS && (used & (1u << slot))) ++slot;
    if (slot >= N48V_VP9_SLOTS) return N48_VP9_BAD;
    for (unsigned i = 0; i < 3; ++i) {
        p->ref_slot[i] = N48V_VP9_NONE;
        if (intra) continue;
        const unsigned m = ref_idx[i];
        /* No reference scaling in the service: every reference has this frame's size. */
        if (v->cur.map_slot[m] < 0 || v->cur.map_w[m] != w || v->cur.map_h[m] != h) return N48_VP9_BAD;
        p->ref_slot[i] = (uint32_t)v->cur.map_slot[m];
        p->ref_fence[i] = v->cur.map_fence[m];
        p->sign_bias[i] = (uint8_t)sign[i];
    }
    /* libvpx vp9_decode_frame: cm->use_prev_frame_mvs */
    const unsigned prev_mvs = !err && v->cur.have_last && w == v->cur.last_w && h == v->cur.last_h &&
        !v->cur.last_intra && v->cur.last_show && !v->cur.last_key;
    p->flags = type << 1 | err << 2 | intra_only << 3 | hp << 4 | refresh_ctx << 5 | parallel << 6 | seg_on << 7 |
        seg_map << 8 | seg_temporal << 9 | seg_update << 10 | delta_on << 11 | delta_update << 12 | prev_mvs << 13;
    p->header_bytes = (uint32_t)header;
    p->compressed_bytes = first;
    p->slot = slot;
    p->frame_context_idx = (uint8_t)ctx_idx;
    p->reset_frame_context = (uint8_t)reset;
    p->interp_filter = (uint8_t)interp;
    p->filter_level = (uint8_t)level;
    p->sharpness = (uint8_t)sharp;
    p->base_qindex = (uint8_t)base_q;
    p->y_dc_delta_q = (int8_t)y_dc; p->uv_dc_delta_q = (int8_t)uv_dc; p->uv_ac_delta_q = (int8_t)uv_ac;
    p->log2_tile_cols = (uint8_t)cols; p->log2_tile_rows = (uint8_t)rows;
    /* Mesa build_vp9_msg: final loop-filter level per segment, reference and mode. */
    const int scale = 1 << (level >> 5);
    for (unsigned g = 0; g < 8; ++g) {
        int base = (int)level;
        if (seg_on && (s->seg_mask[g] & 2u)) {
            int data = s->seg_data[g][1];
            if (!s->seg_abs) data += base;
            base = clamp63(data);
        }
        if (!delta_on) {
            p->lf_level[g][0][0] = (uint8_t)base;
            for (unsigned ref = 1; ref < 4; ++ref) p->lf_level[g][ref][0] = p->lf_level[g][ref][1] = (uint8_t)base;
        } else {
            p->lf_level[g][0][0] = (uint8_t)clamp63(base + s->ref_deltas[0] * scale);
            for (unsigned ref = 1; ref < 4; ++ref)
                for (unsigned mode = 0; mode < 2; ++mode)
                    p->lf_level[g][ref][mode] = (uint8_t)clamp63(base + (s->ref_deltas[ref] + s->mode_deltas[mode]) * scale);
        }
    }
    if (seg_on) {
        for (unsigned g = 0; g < 8; ++g) {
            p->seg_feature_data[g] = ((uint32_t)s->seg_data[g][0] & 0xffffu) | ((uint32_t)s->seg_data[g][1] & 0xffu) << 16 |
                ((uint32_t)s->seg_data[g][2] & 0xfu) << 24 | ((uint32_t)s->seg_data[g][3] & 0xfu) << 28;
            p->seg_feature_mask[g] = s->seg_mask[g];
        }
        memcpy(p->seg_tree_probs, tree, sizeof tree);
        memcpy(p->seg_pred_probs, pred, sizeof pred);
        p->seg_abs_delta = s->seg_abs;
    }
    req->version = N48V_VERSION;
    req->fence = ++s->fence;
    req->bitstream_bytes = (uint32_t)bytes;

    for (unsigned i = 0; i < 8; ++i) if (refresh & (1u << i)) {
        s->map_slot[i] = (int8_t)slot; s->map_fence[i] = req->fence; s->map_w[i] = w; s->map_h[i] = h;
    }
    s->have_last = 1; s->last_w = w; s->last_h = h;
    s->last_show = (uint8_t)show; s->last_key = (uint8_t)!type; s->last_intra = (uint8_t)intra_only;
    info->width = w; info->height = h; info->slot = slot; info->fence = req->fence;
    info->header_bytes = (uint32_t)header; info->compressed_bytes = first;
    info->show_frame = (uint8_t)show; info->key = (uint8_t)!type; info->intra_only = (uint8_t)intra_only;
    info->error_res = (uint8_t)err; info->refresh = (uint8_t)refresh;
    v->pending = 1;
    return N48_VP9_DECODE;
}
