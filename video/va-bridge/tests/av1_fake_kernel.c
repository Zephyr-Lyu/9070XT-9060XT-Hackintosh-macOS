#include "av1_fake_kernel.h"
#include "native_subset.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ fake kernel */

static int refuse(struct fake *k, const char *why) { snprintf(k->why, sizeof k->why, "%s", why); return 1; }

static int fake_open(void *o, uint32_t *c) { (void)o; *c = 7; return 0; }
static int fake_close(void *o, uint32_t c) { (void)o; (void)c; return 0; }
static int fake_map(void *o, uint32_t c, uint32_t bo, uint8_t **p, size_t *n) {
    struct fake *k = o; (void)c;
    if (bo >= 64 || !k->bo[bo]) return -1;
    *p = k->bo[bo]; *n = k->bo_bytes[bo];
    return 0;
}
static int fake_unmap(void *o, uint32_t c, uint32_t bo, uint8_t *p) { (void)o; (void)c; (void)bo; (void)p; return 0; }
static int fake_wait(void *o, unsigned ms) { (void)o; (void)ms; return 0; }

/* the kernel's checks of one AV1 DECODE (vcn_service_pure.h av1Valid / av1SideValid as KERNEL-STATUS.md describes them) */
static int check_decode(struct fake *k, const struct n48v_decode *d) {
    k->why[0] = 0;
    if (d->handle != k->session || !(d->reserved & N48V_IN_SYSTEM) || !(d->reserved & N48V_OUT_SYSTEM)) return refuse(k, "handle / IN_SYSTEM");
    if (d->fence <= k->last_fence) return refuse(k, "fence not increasing");
    if (d->bitstream_offset + (uint64_t)d->bitstream_bytes > N48V_AV1_SIDE_OFFSET || !d->bitstream_bytes) return refuse(k, "bitstream range");
    const struct n48v_av1 *p = (const struct n48v_av1 *)(const void *)&d->pic;
    for (size_t i = sizeof *p; i < sizeof d->pic; i++) if (((const uint8_t *)&d->pic)[i]) return refuse(k, "pic tail not zero");
    if (p->slot >= 9 || p->flags || p->pad[0] || memcmp(p->pad, (uint8_t[9]){0}, 9)) return refuse(k, "slot / flags / pad");
    for (int i = 0; i < 8; i++) {
        if (p->ref_slot[i] == N48V_AV1_NONE) { if (p->ref_fence[i]) return refuse(k, "NONE with a fence"); continue; }
        if (p->ref_slot[i] >= 9 || p->ref_slot[i] == p->slot) return refuse(k, "ref slot");
        if (!k->slot_used[p->ref_slot[i]] || k->slot_fence[p->ref_slot[i]] != p->ref_fence[i]) return refuse(k, "ref fence does not match the slot");
    }
    const uint8_t *side = k->view + k->in_off + N48V_AV1_SIDE_OFFSET;
    memcpy(&k->msg, side, sizeof k->msg);
    memcpy(k->segfg, side + N48V_AV1_FG_OFFSET, sizeof k->segfg);
    const rvcn_dec_message_av1_t *m = &k->msg;
    const int intra = m->frame_type == 0 || m->frame_type == 2;
    if (m->frame_type > 3 || m->primary_ref_frame > 7) return refuse(k, "frame_type / primary_ref_frame");
    if (intra && m->primary_ref_frame != 7) return refuse(k, "intra frame with a primary_ref_frame");
    for (int i = 0; i < 7; i++) {
        if (intra && p->frame_refs[i] != N48V_AV1_NONE) return refuse(k, "intra frame names a reference");
        if (!intra && (p->frame_refs[i] >= 8 || p->ref_slot[p->frame_refs[i]] == N48V_AV1_NONE)) return refuse(k, "inter frame reference not held");
    }
    if (m->chroma_format != 1) return refuse(k, "chroma_format");
    const unsigned count = (unsigned)m->tile_cols * m->tile_rows;
    if (!m->tile_cols || !m->tile_rows || m->tile_cols > 64 || m->tile_rows > 64 || count > 256) return refuse(k, "tile counts");
    if (m->context_update_tile_id >= count) return refuse(k, "context_update_tile_id");
    for (unsigned i = 0; i < 256; i++) {
        const rvcn_dec_av1_tile_info_t *t = &m->tile_info[i];
        if (i < count && (!t->size || t->offset + (uint64_t)t->size > d->bitstream_bytes)) return refuse(k, "tile outside the bitstream");
        if (i >= count && (t->size || t->offset)) return refuse(k, "tile_info past the count");
    }
    if (m->curr_pic_idx != p->slot) return refuse(k, "curr_pic_idx");
    if (((m->bit_depth_luma_minus8 != 0) != (k->profile == 2)) || (k->profile == 2 && (!m->p010_mode || !m->msb_mode))) return refuse(k, "bit depth");
    if (m->width != k->w || m->height != k->h) return refuse(k, "size");
    k->pic = *p;
    k->bitstream_bytes = d->bitstream_bytes;
    return 0;
}

/* vcn_service_pure.h vp9Valid (REVIEW 939) */
static int check_vp9(struct fake *k, const struct n48v_decode *d) {
    k->why[0] = 0;
    if (d->handle != k->session || !d->fence || d->fence <= k->last_fence) return refuse(k, "handle / fence");
    if ((d->reserved & ~(uint32_t)(N48V_OUT_SYSTEM | N48V_IN_SYSTEM | N48V_OUT_SURFACE)) || !d->bitstream_bo || !d->output_bo ||
        d->bitstream_bo == d->output_bo || !d->bitstream_bytes || d->bitstream_bytes > N48V_MAX_BITSTREAM) return refuse(k, "reserved / BOs / bitstream");
    const uint8_t *raw = (const uint8_t *)&d->pic;
    for (size_t i = sizeof(struct n48v_vp9); i < sizeof d->pic; i++) if (raw[i]) return refuse(k, "pic tail not zero");
    const struct n48v_vp9 *p = (const struct n48v_vp9 *)(const void *)raw;
    if ((p->flags & ~0x3ffeu) || !p->header_bytes || !p->compressed_bytes ||
        (uint64_t)p->header_bytes + p->compressed_bytes >= d->bitstream_bytes || p->slot >= N48V_VP9_SLOTS || p->reserved || p->pad ||
        p->frame_context_idx > 3 || p->reset_frame_context > 3 || p->interp_filter > 4 || p->filter_level > 63 || p->sharpness > 7 ||
        p->log2_tile_cols > 6 || p->log2_tile_rows > 2 || p->seg_abs_delta > 1) return refuse(k, "picture fields");
    for (int i = 0; i < 6; i++) if (p->pad2[i]) return refuse(k, "pad2");
    for (int i = 0; i < 3; i++) if (p->sign_bias[i] > 1) return refuse(k, "sign bias");
    for (int i = 0; i < 8; i++) if (p->seg_feature_mask[i] > 15) return refuse(k, "segment mask");
    for (int g = 0; g < 8; g++) for (int r = 0; r < 4; r++) for (int m = 0; m < 2; m++) if (p->lf_level[g][r][m] > 63) return refuse(k, "lf level");
    const int intra = !(p->flags & 2u) || (p->flags & 8u);
    for (int i = 0; i < 3; i++) {
        if (intra) { if (p->ref_slot[i] != N48V_VP9_NONE || p->ref_fence[i]) return refuse(k, "intra frame names a reference"); continue; }
        if (p->ref_slot[i] >= N48V_VP9_SLOTS || p->ref_slot[i] == p->slot) return refuse(k, "ref slot");
        if (!k->slot_used[p->ref_slot[i]] || k->slot_fence[p->ref_slot[i]] != p->ref_fence[i]) return refuse(k, "ref fence does not match the slot");
    }
    k->last_slot = p->slot;
    k->bitstream_bytes = d->bitstream_bytes;
    k->vp9_decodes++;
    return 0;
}

static int fake_call(void *o, uint32_t c, uint32_t sel, const uint64_t *si, uint32_t ni, const void *in, size_t inb,
                     uint64_t *so, uint32_t *no, void *out, size_t *outb) {
    struct fake *k = o; (void)c; (void)ni;
    struct n48v_reply *r = out;
    if (sel == N48N_SEL_HELLO) { so[0] = N48N_ABI_VERSION; so[1] = so[2] = so[3] = 0; *no = 4; return 0; }
    if (sel == N48N_SEL_BOCREATE) {
        const struct n48n_gem_create_in *g = in;
        for (uint32_t h = 1; h < 64; h++) if (!k->bo[h]) {
            k->bo[h] = calloc(1, (size_t)g->bo_size); k->bo_bytes[h] = (size_t)g->bo_size; k->bo_live++;
            so[0] = h; so[1] = g->bo_size; so[2] = N48N_GEM_DOMAIN_VRAM; so[3] = 0; *no = 4;
            return 0;
        }
        return -1;
    }
    if (sel == N48N_SEL_BOFREE) { const uint32_t h = (uint32_t)si[0]; if (h < 64 && k->bo[h]) { free(k->bo[h]); k->bo[h] = NULL; k->bo_live--; } return 0; }
    if (!r || !outb || *outb != sizeof *r) return -1;
    memset(r, 0, sizeof *r);
    r->version = N48V_VERSION;
    r->flags = k->status_flags;
    if (sel == N48V_STATUS) return 0;
    if (sel == N48V_CREATE) {
        const struct n48v_create *cr = in;
        k->creates++;
        if (inb != sizeof *cr || (cr->codec != N48V_CODEC_AV1 && cr->codec != N48V_CODEC_VP9) || cr->max_dpb != 9) { r->reason = 3; return -1; }
        if (cr->codec == N48V_CODEC_VP9 && (cr->version != 1 || cr->reserved || cr->width < 16 || cr->width > 4096 || cr->height < 16 ||
            cr->height > 2304 || ((cr->width | cr->height) & 1) || (cr->profile != 0 && cr->profile != 2) || cr->level)) { r->reason = 3; return -1; }
        if (k->create_refuse) { r->reason = 12; return (int)0xe00002be; /* kIOReturnNoResources */ }
        if (k->handles >= 63) { r->reason = 12; return -1; }
        const uint32_t sample = cr->profile == 2 ? 2 : 1;
        k->session = ++k->handles; k->w = cr->width; k->h = cr->height; k->profile = cr->profile; k->codec = cr->codec;
        if (k->w != k->max_w || k->h != k->max_h) k->sizes_seen++;
        k->max_w = k->w; k->max_h = k->h;
        k->pitch = ((cr->width + 255u) & ~255u) * sample;
        k->chroma = (k->pitch * ((cr->height + 63u) & ~63u) + 4095u) & ~4095u;
        k->out_bytes = (k->chroma + k->pitch * ((cr->height + 63u) & ~63u) / 2 + 4095u) & ~4095u;
        const int big = k->out_bytes > (16u << 20);
        k->in_off = big ? N48V_IN_OFFSET_BIG : N48V_IN_OFFSET;
        k->view_bytes = k->in_off + N48V_MAX_BITSTREAM;
        k->view = calloc(1, k->view_bytes);
        k->views[k->session] = k->view;
        memset(k->slot_used, 0, sizeof k->slot_used);
        k->last_fence = 0;
        r->handle = k->session; r->width = cr->width; r->height = cr->height;
        r->pitch = k->pitch; r->chroma_offset = k->chroma; r->output_bytes = k->out_bytes;
        r->flags = k->status_flags | 32u | N48V_FLAG_SMALL_OUTPUT_BO | (big ? N48V_FLAG_BIG_VIEW : 0u) |
            (k->surface ? (uint32_t)(N48V_FLAG_SURFACE | N48V_FLAG_SURFACE_ANY | N48V_FLAG_SURFACE_CACHE) : 0u);
        if (k->no_view) r->flags &= ~(uint32_t)N48V_FLAG_SYSTEM_INPUT;
        r->reserved[0] = (uint32_t)(uintptr_t)k->view; r->reserved[1] = (uint32_t)((uint64_t)(uintptr_t)k->view >> 32);
        return 0;
    }
    if (sel == N48V_DESTROY) {
        k->destroys++;
        if (!si[0] || si[0] > k->handles || !k->views[si[0]]) { r->reason = 3; return -1; }
        free(k->views[si[0]]); k->views[si[0]] = NULL;
        if (si[0] == k->session) { k->view = NULL; k->session = 0; }
        r->handle = (uint32_t)si[0];
        return 0;
    }
    if (sel == N48V_DECODE) {
        const struct n48v_decode *d = in;
        k->decodes++;
        if (inb != sizeof *d || (k->codec == N48V_CODEC_VP9 ? check_vp9(k, d) : check_decode(k, d))) { if (!k->why[0]) refuse(k, "size"); r->reason = 3; return -1; }
        if (k->codec != N48V_CODEC_VP9) k->last_slot = k->pic.slot;
        if (k->fail_decode_at && k->decodes == (unsigned)k->fail_decode_at) { refuse(k, "injected failure"); r->reason = 5; return -1; }
        /* the picture: luma bytes = fence, chroma bytes = slot; into the caller's surface when asked (same process here) */
        const uint32_t row = k->w * (k->profile == 2 ? 2u : 1u);
        const int surf = k->surface && (d->reserved & N48V_OUT_SURFACE);
        if (surf) {
            if ((d->output_offset & 15) || (d->output_pitch & 15) || d->output_pitch < row || (d->output_chroma_offset & 15) ||
                d->output_chroma_offset < (uint64_t)d->output_pitch * ((k->h + 15u) & ~15u)) { refuse(k, "surface layout"); r->reason = 3; return -1; }
            uint8_t *luma = (uint8_t *)(uintptr_t)d->output_offset;
            for (uint32_t y = 0; y < k->h; y++) memset(luma + (size_t)y * d->output_pitch, (int)(d->fence & 0xff), row);
            for (uint32_t y = 0; y < k->h / 2; y++) memset(luma + d->output_chroma_offset + (size_t)y * d->output_pitch, (int)k->last_slot, row);
            k->surfaced++;
        } else {
            memset(k->view, (int)(d->fence & 0xff), (size_t)k->pitch * k->h);
            memset(k->view + k->chroma, (int)k->last_slot, (size_t)k->pitch * k->h / 2);
        }
        k->slot_used[k->last_slot] = 1;
        k->slot_fence[k->last_slot] = d->fence;
        k->last_fence = d->fence;
        r->handle = d->handle; r->fence = d->fence;
        r->flags = k->status_flags | (surf ? (uint32_t)N48V_FLAG_SURFACE : 32u);
        return 0;
    }
    return -1;
}
struct n48_io fake_io(struct fake *k) {
    return (struct n48_io){.opaque = k, .open = fake_open, .close = fake_close, .call = fake_call, .map = fake_map,
        .unmap = fake_unmap, .wait_ms = fake_wait};
}

struct fake *fake_new(void) {
    struct fake *k = calloc(1, sizeof *k);
    k->status_flags = 1u | 2u | N48V_FLAG_SYSTEM_INPUT | N48V_FLAG_AV1;
    return k;
}
void fake_free(struct fake *k) { for (int i = 0; i < 64; i++) { free(k->views[i]); free(k->bo[i]); } free(k); }

