/* vcn_contract_bridge_test.c: host unit test suite for Batch 3B2 VA bridge <-> kernel VCN contract:
 *  1. Stream config (reserved == 0, memcmp safe) vs wire request negotiation (N48V_CREATE_F_SYS_OUT, reject unknown bits).
 *  2. All 4 compatibility combinations: {old bridge, new bridge} x {old kernel, new kernel}.
 *  3. Mutually confirmed output contract (N48V_OPENED_OUT_{CPU,SYS,DIRECT}) & runtime b->view invalidation guard:
 *     - sysOpen mapping failure at CREATE (80 MiB refused with Code::Resources; 100 MiB falls back to OUT_CPU BO;
 *       malformed no-view + no-OUT_CPU reply rejected at CREATE-contract and destroyed immediately);
 *     - mid-stream b->view invalidation (reply omitting N48V_FLAG_SYSTEM_OUTPUT at bridge.c:399/484/579, inter-frame
 *       view loss blocked with 0 CPU-readback DECODEs, IDR/keyframe/IRAP clean session rebuild);
 *     - direct output unavailable (OUT_DIRECT-only vs OUT_SYS fallback), hiFrag, 8K HEVC, and AV1 constraints;
 *     - Y/UV plane checksums verified across CPU BO, system view, and direct surface output paths.
 *  4. Probe-to-first-frame resource change (80 MiB -> 64 MiB 2-stream race, TTL expiry reclamation, and SPS/PPS parameter change). */
#include "bridge.h"
#include "n48enc_bits.h"
#include "native_subset.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static _Atomic int g_checks = 0, g_fails = 0;
#define CHECK(c, ...) do { atomic_fetch_add(&g_checks, 1); if (!(c)) { atomic_fetch_add(&g_fails, 1); printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define KIB UINT64_C(1024)
#define MIB UINT64_C(1048576)
#define VIS_KEEP_KIB UINT64_C(30976)

/* ------------------------------------------------------------------ configurable Old / New VCN kernel simulator */
struct sim_sess {
    int live;
    uint32_t handle;
    struct n48v_create req;
    uint32_t pitch, chroma, out_bytes;
    uint32_t in_off;
    size_t view_bytes;
    uint8_t *view;
    uint64_t vis_kib, total_kib;
    int a4_vis;
    uint32_t out_mask;
    uint64_t last_fence;
    int slot_used[9];
    uint64_t slot_fence[9];
};

struct sim_kernel {
    pthread_mutex_t mu;
    int new_kernel;            /* 0 = old 00d8251 kernel (!reserved, no CAP_OUT_CONTRACT), 1 = new 0.1.179 kernel */
    int sys_open_fail;         /* 1 = sysOpen fails to map user view */
    int malformed_no_cpu_no_view; /* 1 = inject broken CREATE reply omitting both view and OUT_CPU */
    int hi_frag;               /* 1 = high pool chopped < 12,240 KiB (arena 4 cannot fit in high pool) */
    int surface_enabled;       /* 1 = advertise SURFACE + SURFACE_ANY + SURFACE_CACHE */
    int omit_sys_out_on_decode;/* 1 = DECODE reply omits N48V_FLAG_SYSTEM_OUTPUT (simulates runtime sysBroken) */
    int force_small_bo_off;    /* 1 = omit N48V_FLAG_SMALL_OUTPUT_BO so bridge allocates full-size BOs */
    int force_direct_only_mask;/* 1 = CREATE reply confirms ONLY N48V_OPENED_OUT_DIRECT (omits OUT_CPU and OUT_SYS) */
    unsigned destroy_delay_us; /* optional delay inside N48V_DESTROY to widen concurrency race window */
    _Atomic unsigned *destroy_entered; /* optional signal set when N48V_DESTROY enters its delay window */
    uint64_t vis_free_kib;     /* visible VRAM free KiB */
    uint32_t next_handle;
    unsigned creates, destroys, double_destroys, double_bofrees, active_sessions;
    unsigned decodes, cpu_readback_decodes, view_decodes, surface_decodes;
    uint32_t last_create_reserved, last_decode_reserved;
    struct sim_sess sess[16];
    uint8_t *bo[128];
    size_t bo_bytes[128];
    unsigned bo_live;
};

static uint32_t align32(uint32_t n, uint32_t a) { return (n + a - 1u) & ~(a - 1u); }
static uint64_t align64(uint64_t n, uint64_t a) { return (n + a - 1ull) & ~(a - 1ull); }

static void sim_init(struct sim_kernel *k, int new_kernel, uint64_t vis_free_kib) {
    memset(k, 0, sizeof *k);
    pthread_mutex_init(&k->mu, NULL);
    k->new_kernel = new_kernel;
    k->surface_enabled = 1;
    k->vis_free_kib = vis_free_kib;
}

static void sim_cleanup(struct sim_kernel *k) {
    for (int i = 0; i < 16; i++) { free(k->sess[i].view); k->sess[i].view = NULL; }
    for (int i = 0; i < 128; i++) { free(k->bo[i]); k->bo[i] = NULL; }
    pthread_mutex_destroy(&k->mu);
}

static int sim_open(void *o, uint32_t *c) { (void)o; *c = 1; return 0; }
static int sim_close(void *o, uint32_t c) { (void)o; (void)c; return 0; }
static int sim_wait(void *o, unsigned v) { (void)o; (void)v; return 0; }
static int sim_map(void *o, uint32_t c, uint32_t bo, uint8_t **p, size_t *n) {
    struct sim_kernel *k = o; (void)c;
    pthread_mutex_lock(&k->mu);
    if (!bo || bo >= 128 || !k->bo[bo]) { pthread_mutex_unlock(&k->mu); return -1; }
    *p = k->bo[bo]; *n = k->bo_bytes[bo];
    pthread_mutex_unlock(&k->mu);
    return 0;
}
static int sim_unmap(void *o, uint32_t c, uint32_t bo, uint8_t *p) { (void)o; (void)c; (void)bo; (void)p; return 0; }

static void sim_arena_kib(const struct n48v_create *c, uint64_t sz_kib[6], uint32_t *pitch_out, uint32_t *chroma_out, uint32_t *out_bytes) {
    const int ten = (c->codec == N48V_CODEC_HEVC || c->codec == N48V_CODEC_VP9 || c->codec == N48V_CODEC_AV1) && c->profile == 2;
    const uint32_t pitch = c->codec == N48V_CODEC_HEVC && ten ? 2u * align32(c->width, 128u) :
                           (ten ? 2u : 1u) * align32(c->codec == N48V_CODEC_H264 ? align32(c->width, 16u) : c->width, 256u);
    const uint32_t ah = align32(c->codec == N48V_CODEC_H264 ? align32(c->height, 16u) : c->height, 64u);
    const uint32_t chroma = pitch * ah;
    const uint32_t ob = align32((uint32_t)((uint64_t)chroma * 3u / 2u), 4096u);
    *pitch_out = pitch; *chroma_out = chroma; *out_bytes = ob;

    uint64_t ctx_bytes = 30736ull * KIB; /* 4K H.264 dpb=5 exact 30,736 KiB */
    if (c->codec == N48V_CODEC_H264) {
        const uint32_t cw = align32(c->width, 16u), ch = align32(c->height, 16u);
        const uint32_t hw = c->max_dpb * align32((cw / 16u) * align32(ch / 16u, 2u) * 192u, 256u);
        ctx_bytes = align64(131072ull + hw, 16384ull); /* SwContext = 128 KiB -> exact 30,736 KiB at 4K dpb=5 */
    } else if (c->codec == N48V_CODEC_AV1) {
        ctx_bytes = 35808ull * KIB;
    }
    sz_kib[0] = c->codec == N48V_CODEC_AV1 ? 32ull : 16ull;
    sz_kib[1] = 8192ull;
    sz_kib[2] = ctx_bytes / KIB;
    sz_kib[3] = 61200ull;
    sz_kib[4] = align64(ob, 16384ull) / KIB;
    sz_kib[5] = 16ull;
}

static int sim_call_locked(struct sim_kernel *k, uint32_t sel, const uint64_t *si,
                           const void *in, size_t inb, uint64_t *so, uint32_t *no, void *out, size_t *outb) {
    if (sel == N48N_SEL_HELLO) {
        so[0] = N48N_ABI_VERSION; so[1] = so[2] = so[3] = 0; *no = 4;
        return 0;
    }
    if (sel == N48N_SEL_BOCREATE) {
        const struct n48n_gem_create_in *g = in;
        for (uint32_t h = 1; h < 128; h++) if (!k->bo[h]) {
            k->bo[h] = calloc(1, (size_t)g->bo_size);
            k->bo_bytes[h] = (size_t)g->bo_size;
            k->bo_live++;
            so[0] = h; so[1] = g->bo_size; so[2] = N48N_GEM_DOMAIN_VRAM; so[3] = 0; *no = 4;
            return 0;
        }
        return -1;
    }
    if (sel == N48N_SEL_BOFREE) {
        const uint32_t h = (uint32_t)si[0];
        if (h && h < 128 && k->bo[h]) { free(k->bo[h]); k->bo[h] = NULL; k->bo_bytes[h] = 0; k->bo_live--; return 0; }
        k->double_bofrees++;
        return -1;
    }
    struct n48v_reply *r = out;
    if (!r || !outb || *outb != sizeof *r) return -1;
    memset(r, 0, sizeof *r);
    r->version = N48V_VERSION;
    const uint32_t base_flags = 1u | 2u | N48V_FLAG_HEVC | N48V_FLAG_AV1 | N48V_FLAG_ENCODER |
                                (k->new_kernel ? N48V_CAP_OUT_CONTRACT : 0u);
    r->flags = base_flags;
    if (sel == N48V_STATUS) return 0;

    if (sel == N48V_CREATE) {
        const struct n48v_create *cr = in;
        k->creates++;
        if (inb != sizeof *cr) { r->reason = 2; return (int)0xe00002c2; }
        k->last_create_reserved = cr->reserved;
        const int is_enc = cr->codec == N48V_CODEC_H264_ENC || cr->codec == N48V_CODEC_HEVC_ENC;
        if (is_enc) {
            if (cr->version != 1 || (cr->reserved & ~(uint32_t)(k->new_kernel ? N48V_CREATE_KNOWN_FLAGS : 0u)) ||
                cr->max_dpb != 1 || cr->width < 128 || cr->width > 4096 || cr->height < 128 || cr->height > 2304 ||
                ((cr->width | cr->height) & 1u)) {
                r->reason = 2; return (int)0xe00002c2;
            }
            if (k->sys_open_fail || k->vis_free_kib < 176ull + VIS_KEEP_KIB) {
                r->reason = N48V_REASON_RESOURCES; return (int)0xe00002be;
            }
            int slot = -1;
            for (int i = 0; i < 8; i++) if (!k->sess[i].live) { slot = i; break; }
            if (slot < 0) { r->reason = N48V_REASON_RESOURCES; return (int)0xe00002be; }
            struct sim_sess *s = &k->sess[slot];
            memset(s, 0, sizeof *s);
            s->live = 1; s->handle = ++k->next_handle; s->req = *cr;
            k->active_sessions++;
            s->pitch = align32(align32(cr->width, 16u), 256u);
            s->chroma = s->pitch * align32(cr->height, 16u);
            s->out_bytes = N48V_ENC_MAX_OUTPUT;
            s->vis_kib = 176ull; k->vis_free_kib -= 176ull;
            s->view_bytes = N48V_IN_OFFSET + N48V_MAX_BITSTREAM;
            s->view = calloc(1, s->view_bytes);
            s->out_mask = k->new_kernel ? (N48V_OPENED_CONTRACT | N48V_OPENED_OUT_SYS) : 0u;
            r->handle = s->handle; r->width = cr->width; r->height = cr->height;
            r->pitch = s->pitch; r->chroma_offset = s->chroma; r->output_bytes = s->out_bytes;
            r->flags = base_flags | N48V_FLAG_SYSTEM_INPUT | s->out_mask;
            const uint64_t va = (uint64_t)(uintptr_t)s->view;
            r->reserved[0] = (uint32_t)va; r->reserved[1] = (uint32_t)(va >> 32);
            return 0;
        }
        if (!k->new_kernel) {
            if (!n48_create_valid(cr)) { r->reason = 2; return (int)0xe00002c2; }
        } else {
            if (!n48_create_req_valid(cr)) { r->reason = 2; return (int)0xe00002c2; }
        }
        uint32_t pitch = 0, chroma = 0, ob = 0;
        uint64_t sz[6];
        sim_arena_kib(cr, sz, &pitch, &chroma, &ob);
        const int is_huge = cr->width > 4096u || cr->height > 2304u || ob > (32u << 20);
        const int sys_ready = !k->sys_open_fail;
        if ((cr->codec == N48V_CODEC_AV1 || is_huge) && !sys_ready) {
            r->reason = N48V_REASON_RESOURCES;
            return (int)0xe00002be;
        }
        const int req_vis4 = !is_huge && !(k->new_kernel && (cr->reserved & N48V_CREATE_F_SYS_OUT) && sys_ready);
        const uint64_t must_vis = sz[0] + sz[1] + sz[2] + (req_vis4 ? sz[4] : 0ull) + sz[5];
        if (k->vis_free_kib < must_vis || k->vis_free_kib - must_vis < VIS_KEEP_KIB) {
            r->reason = N48V_REASON_RESOURCES;
            return (int)0xe00002be;
        }
        int a4_vis = 0;
        uint64_t vis_take = must_vis;
        if (req_vis4) {
            a4_vis = 1;
        } else if (!is_huge && (k->vis_free_kib - must_vis >= sz[4] + VIS_KEEP_KIB)) {
            a4_vis = 1;
            vis_take += sz[4];
        } else {
            if (k->hi_frag) {
                r->reason = N48V_REASON_RESOURCES;
                return (int)0xe00002be;
            }
            a4_vis = 0;
        }
        int slot = -1;
        for (int i = 0; i < 8; i++) if (!k->sess[i].live) { slot = i; break; }
        if (slot < 0) { r->reason = N48V_REASON_RESOURCES; return (int)0xe00002be; }

        struct sim_sess *s = &k->sess[slot];
        memset(s, 0, sizeof *s);
        s->live = 1;
        s->handle = ++k->next_handle;
        k->active_sessions++;
        s->req = *cr;
        s->pitch = pitch; s->chroma = chroma; s->out_bytes = ob;
        s->vis_kib = vis_take;
        s->a4_vis = a4_vis;
        k->vis_free_kib -= vis_take;

        const int big = ob > N48V_IN_OFFSET;
        s->in_off = big ? N48V_IN_OFFSET_BIG : N48V_IN_OFFSET;
        if (sys_ready && !k->malformed_no_cpu_no_view) {
            s->view_bytes = (size_t)s->in_off + N48V_MAX_BITSTREAM;
            s->view = calloc(1, s->view_bytes);
        }
        if (k->new_kernel) {
            if (k->malformed_no_cpu_no_view) {
                s->out_mask = N48V_OPENED_CONTRACT | N48V_OPENED_OUT_SYS; /* lies: claims SYS while view==NULL and OUT_CPU==0 */
            } else if (k->force_direct_only_mask) {
                s->out_mask = N48V_OPENED_CONTRACT | (sys_ready ? N48V_OPENED_OUT_DIRECT : 0u);
            } else if (is_huge) {
                s->out_mask = N48V_OPENED_CONTRACT | (sys_ready ? N48V_OPENED_OUT_DIRECT : 0u);
            } else {
                s->out_mask = N48V_OPENED_CONTRACT |
                              (a4_vis ? N48V_OPENED_OUT_CPU : 0u) |
                              ((sys_ready && ob <= (32u << 20)) ? N48V_OPENED_OUT_SYS : 0u) |
                              ((sys_ready && k->surface_enabled) ? N48V_OPENED_OUT_DIRECT : 0u);
            }
        }
        r->handle = s->handle;
        r->width = cr->width; r->height = cr->height;
        r->pitch = pitch; r->chroma_offset = chroma; r->output_bytes = ob;
        r->flags = base_flags | s->out_mask;
        if (s->view) {
            r->flags |= N48V_FLAG_SYSTEM_INPUT |
                        (k->force_small_bo_off ? 0u : N48V_FLAG_SMALL_OUTPUT_BO) |
                        (big ? N48V_FLAG_BIG_VIEW : 0u) |
                        (is_huge ? N48V_FLAG_HUGE : 0u) |
                        (k->surface_enabled ? (N48V_FLAG_SURFACE | N48V_FLAG_SURFACE_ANY | N48V_FLAG_SURFACE_CACHE) : 0u);
            const uint64_t va = (uint64_t)(uintptr_t)s->view;
            r->reserved[0] = (uint32_t)va;
            r->reserved[1] = (uint32_t)(va >> 32);
        }
        return 0;
    }

    if (sel == N48V_DESTROY) {
        const unsigned delay = k->destroy_delay_us;
        _Atomic unsigned *sig = k->destroy_entered;
        if (sig) atomic_fetch_add(sig, 1);
        if (delay) {
            pthread_mutex_unlock(&k->mu);
            usleep(delay);
            pthread_mutex_lock(&k->mu);
        }
        k->destroys++;
        const uint32_t h = (uint32_t)si[0];
        for (int i = 0; i < 8; i++) if (k->sess[i].live && k->sess[i].handle == h) {
            k->vis_free_kib += k->sess[i].vis_kib;
            free(k->sess[i].view);
            memset(&k->sess[i], 0, sizeof k->sess[i]);
            k->active_sessions--;
            r->handle = h;
            return 0;
        }
        k->double_destroys++;
        r->reason = 2;
        return -1;
    }

    if (sel == N48V_DECODE) {
        const struct n48v_decode *d = in;
        k->decodes++;
        k->last_decode_reserved = d->reserved;
        struct sim_sess *s = NULL;
        for (int i = 0; i < 8; i++) if (k->sess[i].live && k->sess[i].handle == d->handle) { s = &k->sess[i]; break; }
        if (!s || d->fence <= s->last_fence) { r->reason = 2; return -1; }
        if (s->req.codec == N48V_CODEC_AV1) {
            if (!(d->reserved & N48V_IN_SYSTEM) || !(d->reserved & N48V_OUT_SYSTEM) || !s->view) { r->reason = 2; return -1; }
            const struct n48v_av1 *p = (const struct n48v_av1 *)(const void *)&d->pic;
            if (p->slot >= N48V_AV1_SLOTS || p->flags) { r->reason = 2; return -1; }
            for (int i = 0; i < 8; i++) {
                if (p->ref_slot[i] == N48V_AV1_NONE) { if (p->ref_fence[i]) { r->reason = 2; return -1; } continue; }
                if (p->ref_slot[i] >= N48V_AV1_SLOTS || p->ref_slot[i] == p->slot) { r->reason = 2; return -1; }
                if (!s->slot_used[p->ref_slot[i]] || s->slot_fence[p->ref_slot[i]] != p->ref_fence[i]) { r->reason = 2; return -1; }
            }
            rvcn_dec_message_av1_t msg;
            memcpy(&msg, s->view + s->in_off + N48V_AV1_SIDE_OFFSET, sizeof msg);
            const int intra = msg.frame_type == 0 || msg.frame_type == 2;
            for (int i = 0; i < 7; i++) {
                if (intra && p->frame_refs[i] != N48V_AV1_NONE) { r->reason = 2; return -1; }
                if (!intra && (p->frame_refs[i] >= 8u || p->ref_slot[p->frame_refs[i]] == N48V_AV1_NONE)) { r->reason = 2; return -1; }
            }
            for (int i = 0; i < 8; i++) {
                if ((uint32_t)msg.ref_frame_map[i] != p->ref_slot[i]) { r->reason = 2; return -1; }
            }
            s->slot_used[p->slot] = 1;
            s->slot_fence[p->slot] = d->fence;
        }
        const int ten = (s->req.codec == N48V_CODEC_HEVC || s->req.codec == N48V_CODEC_VP9 || s->req.codec == N48V_CODEC_AV1) && s->req.profile == 2;
        const uint32_t row = s->req.width * (ten ? 2u : 1u);
        const uint8_t y_byte = (uint8_t)(0x20u + (d->fence & 0x3fu));
        const uint8_t uv_byte = (uint8_t)(0x90u + (d->fence & 0x3fu));

        const int ask_sys = (d->reserved & N48V_OUT_SYSTEM) != 0;
        const int ask_surf = ask_sys && k->surface_enabled && (d->reserved & N48V_OUT_SURFACE) != 0;
        if (ask_surf && s->view && !k->omit_sys_out_on_decode) {
            uint8_t *luma = (uint8_t *)(uintptr_t)d->output_offset;
            for (uint32_t y = 0; y < s->req.height; y++) memset(luma + (size_t)y * d->output_pitch, y_byte, row);
            for (uint32_t y = 0; y < s->req.height / 2u; y++) memset(luma + d->output_chroma_offset + (size_t)y * d->output_pitch, uv_byte, row);
            k->surface_decodes++;
            r->flags = base_flags | N48V_FLAG_SYSTEM_OUTPUT | N48V_FLAG_SURFACE;
        } else if (ask_sys && s->view && !k->omit_sys_out_on_decode && s->out_bytes <= (32u << 20)) {
            for (uint32_t y = 0; y < s->req.height; y++) memset(s->view + (size_t)y * s->pitch, y_byte, row);
            for (uint32_t y = 0; y < s->req.height / 2u; y++) memset(s->view + s->chroma + (size_t)y * s->pitch, uv_byte, row);
            k->view_decodes++;
            r->flags = base_flags | N48V_FLAG_SYSTEM_OUTPUT;
        } else if (ask_sys && k->omit_sys_out_on_decode) {
            /* Simulate broken window: reply succeeds WITHOUT N48V_FLAG_SYSTEM_OUTPUT and WITHOUT writing output BO! */
            r->flags = base_flags;
        } else {
            k->cpu_readback_decodes++;
            if (!s->a4_vis || !d->output_bo || d->output_bo >= 128 || k->bo_bytes[d->output_bo] < s->out_bytes) {
                r->reason = 2; /* Code::Argument: arena 4 is in high VRAM! */
                return (int)0xe00002c2;
            }
            uint8_t *bo = k->bo[d->output_bo];
            for (uint32_t y = 0; y < s->req.height; y++) memset(bo + (size_t)y * s->pitch, y_byte, row);
            for (uint32_t y = 0; y < s->req.height / 2u; y++) memset(bo + s->chroma + (size_t)y * s->pitch, uv_byte, row);
            r->flags = base_flags;
        }
        s->last_fence = d->fence;
        r->handle = s->handle;
        r->fence = d->fence;
        return 0;
    }
    return -1;
}

static int sim_call(void *o, uint32_t conn, uint32_t sel, const uint64_t *si, uint32_t ni,
                    const void *in, size_t inb, uint64_t *so, uint32_t *no, void *out, size_t *outb) {
    struct sim_kernel *k = o; (void)conn; (void)ni;
    pthread_mutex_lock(&k->mu);
    const int rc = sim_call_locked(k, sel, si, in, inb, so, no, out, outb);
    pthread_mutex_unlock(&k->mu);
    return rc;
}

static struct n48_io sim_io(struct sim_kernel *k) {
    return (struct n48_io){
        .opaque = k, .open = sim_open, .close = sim_close, .call = sim_call,
        .map = sim_map, .unmap = sim_unmap, .wait_ms = sim_wait, .wait_us = sim_wait
    };
}

struct sim_stats {
    uint64_t vis_free_kib;
    unsigned creates, destroys, double_destroys, double_bofrees, active_sessions, bo_live;
};
static struct sim_stats sim_snapshot(struct sim_kernel *k) {
    pthread_mutex_lock(&k->mu);
    struct sim_stats s = {
        k->vis_free_kib, k->creates, k->destroys, k->double_destroys,
        k->double_bofrees, k->active_sessions, k->bo_live
    };
    pthread_mutex_unlock(&k->mu);
    return s;
}
static void sim_set_vis_free(struct sim_kernel *k, uint64_t kib) {
    pthread_mutex_lock(&k->mu);
    k->vis_free_kib = kib;
    pthread_mutex_unlock(&k->mu);
}
static void sim_set_destroy_hook(struct sim_kernel *k, unsigned delay_us, _Atomic unsigned *sig) {
    pthread_mutex_lock(&k->mu);
    k->destroy_delay_us = delay_us;
    k->destroy_entered = sig;
    pthread_mutex_unlock(&k->mu);
}

/* ------------------------------------------------------------------ stream & checksum helpers */
static void fnv_planes(const struct n48_nv12_view *v, uint64_t out_h[2]) {
    out_h[0] = UINT64_C(14695981039346656037);
    out_h[1] = UINT64_C(14695981039346656037);
    for (int plane = 0; plane < 2; plane++) {
        const uint8_t *q = v->base + (plane ? v->uv_offset : v->y_offset);
        const size_t pitch = plane ? v->uv_pitch : v->y_pitch;
        const uint32_t rows = plane ? v->height / 2u : v->height;
        for (uint32_t y = 0; y < rows; y++) {
            const uint8_t *r = q + (size_t)y * pitch;
            for (uint32_t x = 0; x < v->width; x++) {
                out_h[plane] ^= r[x];
                out_h[plane] *= UINT64_C(1099511628211);
            }
        }
    }
}

static uint8_t *alloc_nv12(uint32_t w_bytes, uint32_t h, size_t pitch, size_t hdr_off, struct n48_nv12_view *v, size_t *alloc_out) {
    const size_t h16 = (h + 15u) & ~(size_t)15u;
    const size_t uv_off = hdr_off + pitch * h16;
    const size_t total = ((uv_off + pitch * (h16 / 2u)) + 4095u) & ~(size_t)4095u;
    uint8_t *mem = NULL;
    if (posix_memalign((void **)&mem, 4096, total) != 0) return NULL;
    memset(mem, 0xaa, total);
    *v = (struct n48_nv12_view){ mem, total, hdr_off, uv_off, pitch, pitch, w_bytes, h };
    if (alloc_out) *alloc_out = total;
    return mem;
}

static void inject_h264_params(struct n48_bridge *b, uint32_t w, uint32_t h, unsigned profile, unsigned level, unsigned max_dpb) {
    struct n48_sps_in sps;
    struct n48_pps_in pps;
    memset(&sps, 0, sizeof sps);
    memset(&pps, 0, sizeof pps);
    const uint32_t wm = (w + 15u) / 16u, hm = (h + 15u) / 16u;
    sps.id = 0; sps.profile = profile; sps.level = level;
    sps.width_mbs = wm; sps.height_mbs = hm;
    sps.crop_right = (wm * 16u - w) / 2u;
    sps.crop_bottom = (hm * 16u - h) / 2u;
    sps.log2_frame_minus4 = 0; sps.poc_type = 2; sps.refs = max_dpb - 1u;
    pps.id = 0; pps.sps_id = 0; pps.flags = 0;
    CHECK(n48_h264_inject(n48_bridge_parser(b), &sps, &pps) == 1, "inject H.264 SPS/PPS");
}

struct bitw { uint8_t *p; unsigned pos; };
static void bw_put(struct bitw *w, unsigned val, unsigned n) {
    for (int i = (int)n - 1; i >= 0; i--) {
        if ((val >> i) & 1u) w->p[w->pos >> 3] |= (uint8_t)(0x80u >> (w->pos & 7u));
        w->pos++;
    }
}
static void bw_ue(struct bitw *w, unsigned v) {
    unsigned x = v + 1u, bits = 0;
    while ((1u << (bits + 1u)) <= x) bits++;
    for (unsigned i = 0; i < bits; i++) bw_put(w, 0, 1);
    bw_put(w, x, bits + 1u);
}

static size_t build_h264_idr(uint8_t out[64]) {
    memset(out, 0, 64);
    out[3] = 1; out[4] = 0x65; /* NAL ref_idc=3, type=5 (IDR) */
    struct bitw w = { out + 5, 0 };
    bw_ue(&w, 0); /* first_mb_in_slice = 0 */
    bw_ue(&w, 2); /* slice_type = I (2) */
    bw_ue(&w, 0); /* pic_parameter_set_id = 0 */
    bw_put(&w, 0, 4); /* frame_num = 0 */
    bw_ue(&w, 0); /* idr_pic_id = 0 */
    bw_put(&w, 0, 2); /* no_output_of_prior_pics=0, long_term_reference=0 */
    bw_ue(&w, 0); /* slice_qp_delta = 0 */
    bw_put(&w, 1, 1); /* rbsp_stop_one_bit */
    const size_t hb = (w.pos + 7u) / 8u;
    memset(out + 5 + hb, 0x77, 8);
    return 5 + hb + 8;
}

static size_t build_h264_p(uint8_t out[64], unsigned frame_num) {
    memset(out, 0, 64);
    out[3] = 1; out[4] = 0x41; /* NAL ref_idc=2, type=1 (non-IDR P) */
    struct bitw w = { out + 5, 0 };
    bw_ue(&w, 0); /* first_mb_in_slice = 0 */
    bw_ue(&w, 0); /* slice_type = P (0) */
    bw_ue(&w, 0); /* pic_parameter_set_id = 0 */
    bw_put(&w, frame_num & 15u, 4); /* frame_num */
    bw_put(&w, 0, 1); /* num_ref_idx_active_override_flag = 0 */
    bw_put(&w, 0, 1); /* ref_pic_list_modification_flag_l0 = 0 */
    bw_put(&w, 0, 1); /* adaptive_ref_pic_marking_mode_flag = 0 */
    bw_ue(&w, 0); /* slice_qp_delta = 0 */
    bw_put(&w, 1, 1);
    const size_t hb = (w.pos + 7u) / 8u;
    memset(out + 5 + hb, 0x55, 8);
    return 5 + hb + 8;
}

static size_t build_vp9_frame(uint8_t out[128], uint32_t w, uint32_t h, int key) {
    memset(out, 0, 128);
    struct bitw bw = { out, 0 };
    bw_put(&bw, 2, 2);             /* frame_marker = 2 */
    bw_put(&bw, 0, 2);             /* profile 0 */
    bw_put(&bw, 0, 1);             /* show_existing_frame = 0 */
    bw_put(&bw, key ? 0 : 1, 1);   /* frame_type: 0 = key, 1 = inter */
    bw_put(&bw, 1, 1);             /* show_frame = 1 */
    bw_put(&bw, 0, 1);             /* error_resilient_mode = 0 */
    if (key) {
        bw_put(&bw, 0x498342, 24); /* sync code */
        bw_put(&bw, 2, 3);         /* color_space BT.709 */
        bw_put(&bw, 0, 1);         /* color_range */
        bw_put(&bw, w - 1u, 16);
        bw_put(&bw, h - 1u, 16);
        bw_put(&bw, 0, 1);         /* render_and_frame_size_different = 0 */
    } else {
        bw_put(&bw, 0, 2);         /* reset_frame_context = 0 (show==1 -> no intra_only bit!) */
        bw_put(&bw, 0x01, 8);      /* refresh_frame_flags = slot 0 */
        for (int i = 0; i < 3; i++) { bw_put(&bw, 0, 3); bw_put(&bw, 0, 1); } /* refs point to slot 0 */
        bw_put(&bw, 1, 1);         /* found_ref = 1 on first ref (loop stops after 1st '1' bit!) */
        bw_put(&bw, 0, 1);         /* render_and_frame_size_different = 0 */
        bw_put(&bw, 0, 1);         /* allow_high_precision_mv = 0 */
        bw_put(&bw, 0, 1);         /* is_filter_switchable = 0 */
        bw_put(&bw, 0, 2);         /* raw_interp_filter = 0 */
    }
    bw_put(&bw, 1, 1);             /* refresh_frame_context */
    bw_put(&bw, 0, 1);             /* frame_parallel_decoding_mode */
    bw_put(&bw, 0, 2);             /* frame_context_idx */
    bw_put(&bw, 10, 6);            /* loop_filter_level */
    bw_put(&bw, 0, 3);             /* sharpness */
    bw_put(&bw, 0, 1);             /* mode_ref_delta_enabled = 0 */
    bw_put(&bw, 60, 8);            /* base_q_idx */
    bw_put(&bw, 0, 3);             /* no q deltas */
    bw_put(&bw, 0, 1);             /* segmentation_enabled = 0 */
    /* tile cols/rows: for 3840 wide (60 superblocks -> min_log2=0, max_log2=3): 1 zero bit = 0 tile_cols_log2, 1 zero bit = 0 tile_rows_log2 */
    bw_put(&bw, 0, 1);
    bw_put(&bw, 0, 1);
    bw_put(&bw, 8, 16);            /* header_size_in_bytes = 8 */
    const size_t hdr = (bw.pos + 7u) / 8u;
    memset(out + hdr, 0x5a, 24);
    return hdr + 24;
}

static void fill_hevc_in(struct n48_hevc_in *in, uint32_t w, uint32_t h, uint8_t profile, uint8_t max_dpb, uint8_t nal_type, int32_t poc) {
    memset(in, 0, sizeof *in);
    in->width = w; in->height = h;
    in->poc = poc; in->max_poc_lsb = 256u; in->nal_type = nal_type;
    in->pic.coded_width = align32(w, 8u);
    in->pic.coded_height = align32(h, 8u);
    in->pic.chroma_format = 1;
    in->pic.bit_depth_luma_minus8 = profile == 2 ? 2 : 0;
    in->pic.bit_depth_chroma_minus8 = profile == 2 ? 2 : 0;
    in->pic.log2_max_pic_order_cnt_lsb_minus4 = 4;
    in->pic.sps_max_dec_pic_buffering_minus1 = (uint8_t)(max_dpb - 2u);
    in->pic.highest_tid = 0xff;
}

/* ------------------------------------------------------------------ 1. Validators & 4-combination compatibility */
static void test_validators_and_4_compat(void) {
    const struct n48v_create base = { N48V_VERSION, N48V_CODEC_H264, 3840, 2160, 100, 51, 5, 0 };
    struct n48v_create sys_req = base; sys_req.reserved = N48V_CREATE_F_SYS_OUT;
    struct n48v_create bad_req = base; bad_req.reserved = 2u;

    /* Stream config validator keeps reserved == 0; wire request validator accepts known flags, rejects unknown bits. */
    CHECK(n48_create_valid(&base) == 1, "stream config valid reserved=0");
    CHECK(n48_create_valid(&sys_req) == 0, "stream config rejects reserved=1");
    CHECK(n48_create_valid(&bad_req) == 0, "stream config rejects reserved=2");
    CHECK(n48_create_req_valid(&base) == 1, "req valid reserved=0");
    CHECK(n48_create_req_valid(&sys_req) == 1, "req valid reserved=N48V_CREATE_F_SYS_OUT");
    CHECK(n48_create_req_valid(&bad_req) == 0, "req rejects unknown bit 2");
    bad_req.reserved = 3u;
    CHECK(n48_create_req_valid(&bad_req) == 0, "req rejects unknown bit in 3");

    uint8_t idr[64], p1[64];
    const size_t idr_n = build_h264_idr(idr), p1_n = build_h264_p(p1, 1);
    struct n48_nv12_view dst;
    uint8_t *mem = alloc_nv12(3840, 2160, 3840, 32, &dst, NULL);
    CHECK(mem != NULL, "alloc_nv12");

    /* Combo 1 & 3: {Old Bridge, New Bridge} x {Old Kernel} at 100 MiB */
    {
        /* Old bridge sends reserved=0 unconditionally; Old kernel rejects reserved!=0. */
        struct sim_kernel k;
        sim_init(&k, 0 /* old kernel */, 102400);
        struct n48_io io = sim_io(&k);
        /* Direct wire check for Old Bridge -> Old Kernel */
        struct n48v_reply r; size_t rn = sizeof r;
        CHECK(sim_call(&k, 1, N48V_CREATE, NULL, 0, &base, sizeof base, NULL, NULL, &r, &rn) == 0 && r.handle == 1,
              "Combo 1: old bridge (reserved=0) -> old kernel accepted");
        CHECK(sim_call(&k, 1, N48V_CREATE, NULL, 0, &sys_req, sizeof sys_req, NULL, NULL, &r, &rn) != 0,
              "Old kernel rejects reserved=1 if sent without cap negotiation");
        const uint64_t h1 = 1;
        CHECK(sim_call(&k, 1, N48V_DESTROY, &h1, 1, NULL, 0, NULL, NULL, &r, &rn) == 0, "destroy combo 1");

        /* Combo 3: New Bridge -> Old Kernel (STATUS has no N48V_CAP_OUT_CONTRACT -> wire req keeps reserved=0) */
        struct n48_bridge *b = n48_bridge_new(&io);
        inject_h264_params(b, 3840, 2160, 100, 51, 5);
        struct n48_completion c0, c1;
        CHECK(n48_bridge_decode(b, idr, idr_n, &dst, 10, &c0) == N48_OK, "Combo 3 frame 1 IDR");
        CHECK(k.last_create_reserved == 0u, "Combo 3: new bridge sent reserved=0 to old kernel");
        CHECK(n48_bridge_decode(b, p1, p1_n, &dst, 11, &c1) == N48_OK, "Combo 3 frame 2 P (memcmp(&b->config, &p->config) == 0)");
        CHECK(n48_bridge_free(b) == N48_OK && k.bo_live == 0, "Combo 3 cleanup");
        sim_cleanup(&k);
    }

    /* Combo 2: Old Bridge -> New Kernel (100 MiB accepted with OUT_CPU; 80 MiB refused at CREATE with Code::Resources) */
    {
        struct sim_kernel k;
        sim_init(&k, 1 /* new kernel */, 102400);
        struct n48v_reply r; size_t rn = sizeof r;
        CHECK(sim_call(&k, 1, N48V_STATUS, NULL, 0, NULL, 0, NULL, NULL, &r, &rn) == 0 && (r.flags & N48V_CAP_OUT_CONTRACT),
              "Combo 2: new kernel advertises N48V_CAP_OUT_CONTRACT");
        CHECK(sim_call(&k, 1, N48V_CREATE, NULL, 0, &base, sizeof base, NULL, NULL, &r, &rn) == 0,
              "Combo 2: old bridge (reserved=0) accepted by new kernel at 100 MiB");
        CHECK((r.flags & (N48V_OPENED_CONTRACT | N48V_OPENED_OUT_CPU)) == (N48V_OPENED_CONTRACT | N48V_OPENED_OUT_CPU),
              "Combo 2: OUT_CPU confirmed at 100 MiB");
        const uint64_t h1 = r.handle;
        CHECK(sim_call(&k, 1, N48V_DESTROY, &h1, 1, NULL, 0, NULL, NULL, &r, &rn) == 0, "Combo 2 destroy");

        k.vis_free_kib = 81920; /* 80 MiB: cannot keep arena 4 in BAR0 while preserving 30,976 KiB vis_keep */
        CHECK(sim_call(&k, 1, N48V_CREATE, NULL, 0, &base, sizeof base, NULL, NULL, &r, &rn) == (int)0xe00002be &&
              r.reason == N48V_REASON_RESOURCES,
              "Combo 2: old bridge (reserved=0) at 80 MiB cleanly refused at CREATE with Code::Resources");
        sim_cleanup(&k);
    }

    /* Combo 4: New Bridge -> New Kernel at 80 MiB (arena 4 in HIGH VRAM, OUT_CPU omitted, memcmp intact across frames!) */
    {
        struct sim_kernel k;
        sim_init(&k, 1 /* new kernel */, 81920 /* 80 MiB */);
        struct n48_io io = sim_io(&k);
        struct n48_bridge *b = n48_bridge_new(&io);
        inject_h264_params(b, 3840, 2160, 100, 51, 5);
        struct n48_completion c0, c1;
        CHECK(n48_bridge_decode(b, idr, idr_n, &dst, 20, &c0) == N48_OK, "Combo 4: 80 MiB IDR succeeds via negotiated contract");
        CHECK(k.last_create_reserved == N48V_CREATE_F_SYS_OUT, "Combo 4: wire req had N48V_CREATE_F_SYS_OUT");
        CHECK(n48_bridge_out_mask(b) == (N48V_OPENED_OUT_SYS | N48V_OPENED_OUT_DIRECT),
              "Combo 4: OUT_CPU omitted when arena 4 is in high VRAM (mask=0x%x)", n48_bridge_out_mask(b));
        CHECK(k.surface_decodes == 1 && k.cpu_readback_decodes == 0, "Combo 4: frame 1 used direct surface");
        uint64_t h_surf[2];
        fnv_planes(&dst, h_surf);

        /* Frame 2 into an unaligned-pitch buffer (pitch 3856: not multiple of 128) -> direct surface unavailable, uses view copy! */
        struct n48_nv12_view dst_view;
        uint8_t *mem_view = alloc_nv12(3840, 2160, 3856, 0, &dst_view, NULL);
        CHECK(n48_bridge_decode(b, p1, p1_n, &dst_view, 21, &c1) == N48_OK,
              "Combo 4: frame 2 P succeeds (s->cfg.reserved==0 memcmp intact; falls back to OUT_SYS view copy)");
        CHECK(k.view_decodes == 1 && k.cpu_readback_decodes == 0, "Combo 4: frame 2 used OUT_SYS view, 0 CPU readback");

        /* Compare Y/UV checksums of frame 1 (direct surface) vs another session with surface disabled (view copy) & 100 MiB BO copy! */
        struct sim_kernel k_view;
        sim_init(&k_view, 1, 81920);
        k_view.surface_enabled = 0;
        struct n48_io io_v = sim_io(&k_view);
        struct n48_bridge *bv = n48_bridge_new(&io_v);
        inject_h264_params(bv, 3840, 2160, 100, 51, 5);
        memset(dst.base, 0x11, dst.bytes);
        CHECK(n48_bridge_decode(bv, idr, idr_n, &dst, 30, &c0) == N48_OK && k_view.view_decodes == 1, "view-only 80 MiB decode");
        uint64_t h_view[2];
        fnv_planes(&dst, h_view);

        struct sim_kernel k_cpu;
        sim_init(&k_cpu, 1, 102400);
        k_cpu.sys_open_fail = 1; /* forces OUT_CPU BO path at 100 MiB */
        struct n48_io io_c = sim_io(&k_cpu);
        struct n48_bridge *bc = n48_bridge_new(&io_c);
        inject_h264_params(bc, 3840, 2160, 100, 51, 5);
        memset(dst.base, 0x22, dst.bytes);
        CHECK(n48_bridge_decode(bc, idr, idr_n, &dst, 40, &c0) == N48_OK && k_cpu.cpu_readback_decodes == 1, "CPU-BO 100 MiB decode");
        CHECK(n48_bridge_out_mask(bc) == N48V_OPENED_OUT_CPU, "sysOpen failure at 100 MiB -> OUT_CPU only");
        uint64_t h_cpu[2];
        fnv_planes(&dst, h_cpu);

        CHECK(h_surf[0] == h_view[0] && h_surf[1] == h_view[1] && h_surf[0] == h_cpu[0] && h_surf[1] == h_cpu[1],
              "Y/UV plane FNV-1a checksums identical across direct surface, system view, and CPU BO paths");

        free(mem_view);
        CHECK(n48_bridge_free(b) == N48_OK && k.bo_live == 0, "free b");
        CHECK(n48_bridge_free(bv) == N48_OK && k_view.bo_live == 0, "free bv");
        CHECK(n48_bridge_free(bc) == N48_OK && k_cpu.bo_live == 0, "free bc");
        sim_cleanup(&k); sim_cleanup(&k_view); sim_cleanup(&k_cpu);
    }
    free(mem);
}

/* ------------------------------------------------------------------ 2. Runtime b->view invalidation, sysOpen fail, hiFrag, 8K & AV1 */
static void test_output_contract_and_view_invalidation(void) {
    uint8_t idr[64], p1[64];
    const size_t idr_n = build_h264_idr(idr), p1_n = build_h264_p(p1, 1);
    struct n48_nv12_view dst;
    /* Use pitch 3856 (non-surface pitch) so surface_target==0 and output goes through view / line 399 check! */
    uint8_t *mem = alloc_nv12(3840, 2160, 3856, 0, &dst, NULL);

    /* A. sysOpen failure at 80 MiB -> CREATE refused with N48_RESOURCES, 0 DECODEs, 0 leaked BOs */
    {
        struct sim_kernel k;
        sim_init(&k, 1, 81920);
        k.sys_open_fail = 1;
        struct n48_io io = sim_io(&k);
        struct n48_bridge *b = n48_bridge_new(&io);
        inject_h264_params(b, 3840, 2160, 100, 51, 5);
        struct n48_completion comp;
        CHECK(n48_bridge_decode(b, idr, idr_n, &dst, 1, &comp) == N48_RESOURCES, "sysOpen fail @ 80 MiB -> N48_RESOURCES");
        CHECK(k.decodes == 0 && k.bo_live == 0, "0 DECODEs and 0 BOs leaked");
        n48_bridge_free(b);
        sim_cleanup(&k);
    }

    /* B. Malformed CREATE reply (view == NULL AND OUT_CPU == 0) -> rejected at CREATE-contract and destroyed immediately */
    {
        struct sim_kernel k;
        sim_init(&k, 1, 81920);
        k.malformed_no_cpu_no_view = 1;
        struct n48_io io = sim_io(&k);
        struct n48_bridge *b = n48_bridge_new(&io);
        inject_h264_params(b, 3840, 2160, 100, 51, 5);
        struct n48_completion comp;
        CHECK(n48_bridge_decode(b, idr, idr_n, &dst, 1, &comp) == N48_ERROR, "CREATE-contract rejects view==NULL without OUT_CPU");
        CHECK(k.creates == 1 && k.destroys == 1 && k.decodes == 0 && k.bo_live == 0, "unusable session destroyed immediately");
        n48_bridge_free(b);
        sim_cleanup(&k);
    }

    /* C. Runtime line 399 guard: full-size BOs (!small_bos), arena 4 in HIGH VRAM (OUT_CPU==0), DECODE reply omits SYSTEM_OUTPUT.
     *    Old bridge cleared b->view = NULL and copied unwritten BO / fell back to CPU readback; candidate fails deterministically! */
    {
        struct sim_kernel k;
        sim_init(&k, 1, 81920);
        k.force_small_bo_off = 1;
        struct n48_io io = sim_io(&k);
        struct n48_bridge *b = n48_bridge_new(&io);
        inject_h264_params(b, 3840, 2160, 100, 51, 5);
        struct n48_completion comp;
        CHECK(n48_bridge_decode(b, idr, idr_n, &dst, 1, &comp) == N48_OK, "frame 1 ok");
        CHECK((n48_bridge_out_mask(b) & N48V_OPENED_OUT_CPU) == 0u, "OUT_CPU is 0");
        k.omit_sys_out_on_decode = 1; /* simulate runtime sysBroken on frame 2 */
        memset(dst.base, 0xee, 4096);
        CHECK(n48_bridge_decode(b, p1, p1_n, &dst, 2, &comp) == N48_ERROR, "line 399 refuses missing SYSTEM_OUTPUT when OUT_CPU==0");
        CHECK(dst.base[0] == 0xee && k.cpu_readback_decodes == 0, "dst untouched and 0 CPU readback decodes");
        CHECK(n48_bridge_decode(b, p1, p1_n, &dst, 3, &comp) == N48_DEAD && k.cpu_readback_decodes == 0, "poisoned bridge stays dead");
        n48_bridge_free(b);
        sim_cleanup(&k);
    }

    /* D. Pre-submit mid-stream b->view invalidation:
     *    - before inter P-frame -> deterministic N48_ERROR with 0 kernel DECODEs submitted;
     *    - before IDR keyframe -> clean session rebuild (DESTROY + CREATE) and successful decode! */
    {
        struct sim_kernel k;
        sim_init(&k, 1, 81920);
        k.force_small_bo_off = 1;
        struct n48_io io = sim_io(&k);
        struct n48_bridge *b = n48_bridge_new(&io);
        inject_h264_params(b, 3840, 2160, 100, 51, 5);
        struct n48_completion comp;
        CHECK(n48_bridge_decode(b, idr, idr_n, &dst, 1, &comp) == N48_OK && k.decodes == 1, "frame 1 ok");
        n48_bridge_invalidate_view(b);
        CHECK(n48_bridge_decode(b, p1, p1_n, &dst, 2, &comp) == N48_ERROR, "inter frame after view invalidation refused");
        CHECK(k.decodes == 1 && k.cpu_readback_decodes == 0, "ZERO N48V_DECODE submitted after view loss on inter frame");
        n48_bridge_free(b);
        sim_cleanup(&k);

        /* IDR rebuild path */
        sim_init(&k, 1, 81920);
        io = sim_io(&k);
        b = n48_bridge_new(&io);
        inject_h264_params(b, 3840, 2160, 100, 51, 5);
        CHECK(n48_bridge_decode(b, idr, idr_n, &dst, 1, &comp) == N48_OK && k.creates == 1, "initial IDR");
        n48_bridge_invalidate_view(b);
        CHECK(n48_bridge_decode(b, idr, idr_n, &dst, 2, &comp) == N48_OK, "second IDR rebuilds session after view loss");
        CHECK(k.destroys == 1 && k.creates == 2 && k.cpu_readback_decodes == 0, "clean DESTROY + CREATE rebuild");
        n48_bridge_free(b);
        sim_cleanup(&k);
    }

    /* E. hiFrag, 8K HEVC (OUT_DIRECT only), and AV1 constraints */
    {
        struct sim_kernel k;
        sim_init(&k, 1, 76800);
        k.hi_frag = 1;
        struct n48_io io = sim_io(&k);
        struct n48_bridge *b = n48_bridge_new(&io);
        inject_h264_params(b, 3840, 2160, 100, 51, 5);
        struct n48_completion comp;
        CHECK(n48_bridge_decode(b, idr, idr_n, &dst, 1, &comp) == N48_RESOURCES && k.bo_live == 0,
              "hiFrag @ 75 MiB fails cleanly with N48_RESOURCES");
        n48_bridge_free(b);
        sim_cleanup(&k);

        /* 8K HEVC Main10 (7680x4320): OUT_DIRECT only (OUT_CPU == 0, OUT_SYS == 0), uses stage_view + surface decode */
        sim_init(&k, 1, 81920);
        io = sim_io(&k);
        b = n48_bridge_new(&io);
        struct n48_hevc_in hin;
        fill_hevc_in(&hin, 7680, 4320, 2, 7, 19 /* IDR_W_RADL */, 0);
        const uint8_t hevc_au[16] = { 0, 0, 0, 1, (uint8_t)(19u << 1), 1, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        struct n48_nv12_view dst8k;
        uint8_t *mem8k = alloc_nv12(7680 * 2, 4320, 15392 /* non-256 CoreVideo pitch */, 32, &dst8k, NULL);
        struct n48_hevc_result hres;
        CHECK(n48_bridge_decode_hevc(b, &hin, hevc_au, sizeof hevc_au, NULL, &dst8k, &hres) == N48_OK, "8K HEVC Main10 decode");
        CHECK(n48_bridge_out_mask(b) == N48V_OPENED_OUT_DIRECT && k.surface_decodes == 1 && k.cpu_readback_decodes == 0,
              "8K HEVC confirmed OUT_DIRECT only");
        CHECK(dst8k.base[dst8k.y_offset] == 0x21 && dst8k.base[dst8k.uv_offset] == 0x91, "8K HEVC Y/UV pixels copied from stage");
        free(mem8k);
        n48_bridge_free(b);
        sim_cleanup(&k);

        /* AV1 without writable view -> N48_UNSUPPORTED, 0 BOs leaked */
        sim_init(&k, 1, 81920);
        k.sys_open_fail = 1;
        io = sim_io(&k);
        b = n48_bridge_new(&io);
        CHECK(n48_bridge_start_av1(b, 3840, 2160, 0) == N48_UNSUPPORTED && k.bo_live == 0, "AV1 refused cleanly when view unavailable");
        n48_bridge_free(b);
        sim_cleanup(&k);

        /* Direct output unavailable on an OUT_DIRECT-only session (OUT_CPU==0, OUT_SYS==0) with unaligned pitch 3856 */
        sim_init(&k, 1, 81920);
        k.force_direct_only_mask = 1;
        io = sim_io(&k);
        b = n48_bridge_new(&io);
        inject_h264_params(b, 3840, 2160, 100, 51, 5);
        CHECK(n48_bridge_decode(b, idr, idr_n, &dst /* pitch 3856 -> surface_target==0 */, 1, &comp) == N48_UNSUPPORTED &&
              k.decodes == 0 && k.cpu_readback_decodes == 0,
              "OUT_DIRECT-only session refuses non-surface dst before submission (0 DECODEs)");
        n48_bridge_free(b);
        sim_cleanup(&k);

        /* VP9 runtime guard at bridge.c:484 + pre-submit view loss & keyframe rebuild */
        uint8_t vp9_k[128], vp9_p[128];
        const size_t vp9_kn = build_vp9_frame(vp9_k, 3840, 2160, 1), vp9_pn = build_vp9_frame(vp9_p, 3840, 2160, 0);
        sim_init(&k, 1, 81920);
        k.force_small_bo_off = 1;
        io = sim_io(&k);
        b = n48_bridge_new(&io);
        struct n48_vp9_result vres;
        CHECK(n48_bridge_decode_vp9(b, vp9_k, vp9_kn, &dst, &vres) == N48_OK, "VP9 frame 1 key ok");
        k.omit_sys_out_on_decode = 1;
        CHECK(n48_bridge_decode_vp9(b, vp9_p, vp9_pn, &dst, &vres) == N48_ERROR && k.cpu_readback_decodes == 0,
              "VP9 line 484 refuses missing SYSTEM_OUTPUT when OUT_CPU==0");
        n48_bridge_free(b);
        sim_cleanup(&k);

        sim_init(&k, 1, 81920);
        io = sim_io(&k);
        b = n48_bridge_new(&io);
        CHECK(n48_bridge_decode_vp9(b, vp9_k, vp9_kn, &dst, &vres) == N48_OK, "VP9 key 1");
        n48_bridge_invalidate_view(b);
        CHECK(n48_bridge_decode_vp9(b, vp9_p, vp9_pn, &dst, &vres) == N48_ERROR && k.decodes == 1,
              "VP9 inter frame after view loss blocked before DECODE");
        n48_bridge_free(b);
        sim_cleanup(&k);

        /* HEVC runtime guard at bridge.c:579 + IRAP rebuild */
        sim_init(&k, 1, 81920);
        k.force_small_bo_off = 1;
        io = sim_io(&k);
        b = n48_bridge_new(&io);
        fill_hevc_in(&hin, 3840, 2160, 1, 6, 19 /* IDR */, 0);
        CHECK(n48_bridge_decode_hevc(b, &hin, hevc_au, sizeof hevc_au, NULL, &dst, &hres) == N48_OK, "HEVC IDR 1 ok");
        k.omit_sys_out_on_decode = 1;
        fill_hevc_in(&hin, 3840, 2160, 1, 6, 1 /* TRAIL_R */, 2);
        hin.n_before = 1; hin.before[0] = 0;
        const uint8_t hevc_trail[16] = { 0, 0, 0, 1, (uint8_t)(1u << 1), 1, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        CHECK(n48_bridge_decode_hevc(b, &hin, hevc_trail, sizeof hevc_trail, NULL, &dst, &hres) == N48_ERROR && k.cpu_readback_decodes == 0,
              "HEVC line 579 refuses missing SYSTEM_OUTPUT when OUT_CPU==0");
        n48_bridge_free(b);
        sim_cleanup(&k);

        sim_init(&k, 1, 81920);
        io = sim_io(&k);
        b = n48_bridge_new(&io);
        fill_hevc_in(&hin, 3840, 2160, 1, 6, 19 /* IDR */, 0);
        CHECK(n48_bridge_decode_hevc(b, &hin, hevc_au, sizeof hevc_au, NULL, &dst, &hres) == N48_OK, "HEVC IDR ok");
        n48_bridge_invalidate_view(b);
        CHECK(n48_bridge_decode_hevc(b, &hin, hevc_au, sizeof hevc_au, NULL, &dst, &hres) == N48_OK && k.creates == 2 && k.destroys == 1,
              "HEVC IRAP rebuilds session cleanly after view loss");
        n48_bridge_free(b);
        sim_cleanup(&k);

        /* H.264 encode (1080p): n48e_create keeps reserved==0, requires writable view at CREATE (176 KiB minVis) */
        struct n48e_stream es;
        memset(&es, 0, sizeof es);
        es.codec = N48V_CODEC_H264_ENC; es.width = 1920; es.height = 1080; es.profile = 100; es.level = 41;
        n48e_stream_defaults(&es);
        struct n48v_create enc_cr;
        n48e_create(&es, &enc_cr);
        CHECK(enc_cr.reserved == 0u && enc_cr.max_dpb == 1u, "n48e_create keeps reserved==0");
        sim_init(&k, 1, 31152 /* 30,976 + 176 KiB exact minimum visible for 1080p H.264 encode! */);
        struct n48v_reply enc_rep; size_t enc_rn = sizeof enc_rep;
        CHECK(sim_call(&k, 1, N48V_CREATE, NULL, 0, &enc_cr, sizeof enc_cr, NULL, NULL, &enc_rep, &enc_rn) == 0 &&
              (enc_rep.flags & (N48V_FLAG_ENCODER | N48V_OPENED_CONTRACT | N48V_OPENED_OUT_SYS)) ==
              (N48V_FLAG_ENCODER | N48V_OPENED_CONTRACT | N48V_OPENED_OUT_SYS) &&
              !(enc_rep.flags & N48V_OPENED_OUT_CPU),
              "1080p H.264 encode CREATE confirms OUT_SYS without OUT_CPU at 31,152 KiB");
        const uint64_t eh = enc_rep.handle;
        CHECK(sim_call(&k, 1, N48V_DESTROY, &eh, 1, NULL, 0, NULL, NULL, &enc_rep, &enc_rn) == 0, "destroy encoder");
        k.sys_open_fail = 1;
        CHECK(sim_call(&k, 1, N48V_CREATE, NULL, 0, &enc_cr, sizeof enc_cr, NULL, NULL, &enc_rep, &enc_rn) == (int)0xe00002be,
              "1080p H.264 encode refused with Code::Resources when sysOpen fails");
        sim_cleanup(&k);
    }
    free(mem);
}

/* ------------------------------------------------------------------ 3. Probe -> Frame-1 Race, TTL Expiry & SPS/PPS Change */
/* Kept for external harnesses (e.g. lease.c) that include this file directly; TSan tests use atomic_clock_read. */
__attribute__((unused)) static uint64_t test_clock_read(void *p) { return *(uint64_t *)p; }
static uint64_t atomic_clock_read(void *opaque) {
    return atomic_load((_Atomic uint64_t *)opaque);
}

static void test_probe_to_frame1_races_and_param_change(void) {
    const struct n48v_create probe_cfg = { N48V_VERSION, N48V_CODEC_H264, 3840, 2160, 100, 51, 5, 0 };
    uint8_t idr[64], p1[64];
    const size_t idr_n = build_h264_idr(idr), p1_n = build_h264_p(p1, 1);
    struct n48_nv12_view dst;
    uint8_t *mem = alloc_nv12(3840, 2160, 3840, 32, &dst, NULL);

    /* Case A0 (Old counterexample with ttl_ns == 0 immediate-destroy probe):
     * 80 MiB -> stream1 probe ok (destroyed -> 80 MiB) -> another client takes 16 MiB (64 MiB left) -> stream1 frame 1 FAILS with N48_RESOURCES! */
    {
        struct sim_kernel k;
        sim_init(&k, 1, 81920 /* 80 MiB */);
        struct n48_io io = sim_io(&k);
        struct n48_bridge *b1 = n48_bridge_new(&io);
        _Atomic uint64_t now = 1000000ull;
        n48_bridge_set_probe_clock(b1, atomic_clock_read, &now, 0 /* 0 TTL = old immediate destroy */);
        CHECK(n48_bridge_probe(b1, &probe_cfg) == N48_OK && !n48_bridge_has_probe_lease(b1), "old-mode probe ok and released");
        CHECK(sim_snapshot(&k).vis_free_kib == 81920, "80 MiB returned after destroy");
        sim_set_vis_free(&k, 81920 - 16384); /* stream 2 / other app takes 16 MiB -> 64 MiB left */
        inject_h264_params(b1, 3840, 2160, 100, 51, 5);
        struct n48_completion comp;
        CHECK(n48_bridge_decode(b1, idr, idr_n, &dst, 1, &comp) == N48_RESOURCES && sim_snapshot(&k).bo_live == 0,
              "old destroy-recreate window hits 64 MiB -> deterministic N48_RESOURCES propagation");
        n48_bridge_free(b1);
        sim_cleanup(&k);
    }

    /* Case A1 (Candidate bounded-TTL probe lease across 2 concurrent streams at 80 MiB):
     * 80 MiB -> stream1 probes (holds 38,960 KiB lease, 42,960 KiB left) ->
     *   - stream2 probes 4K H.264 -> cleanly refused at probe (N48_RESOURCES) so VideoToolbox routes stream2 to SW decode!
     *   - another client takes remaining 11,984 KiB down to vis_keep (30,976 KiB, < 64 MiB!) ->
     *   - stream1 frame 1 arrives within TTL -> REUSES leased session (0 extra CREATEs) and decodes in HW! */
    {
        struct sim_kernel k;
        sim_init(&k, 1, 81920 /* 80 MiB */);
        struct n48_io io = sim_io(&k);
        _Atomic uint64_t now = 1000000ull;
        struct n48_bridge *b1 = n48_bridge_new(&io);
        struct n48_bridge *b2 = n48_bridge_new(&io);
        n48_bridge_set_probe_clock(b1, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);
        n48_bridge_set_probe_clock(b2, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);

        CHECK(n48_bridge_probe(b1, &probe_cfg) == N48_OK && n48_bridge_has_probe_lease(b1) == 1, "stream1 probe holds lease");
        CHECK(sim_snapshot(&k).vis_free_kib == 42960, "stream1 reservation held (42,960 KiB visible left)");
        CHECK(n48_bridge_probe(b2, &probe_cfg) == N48_RESOURCES, "stream2 concurrent probe cleanly gets N48_RESOURCES");

        /* Another client takes 16 MiB from total (or all headroom down to vis_keep = 30,976 KiB) before stream1 frame 1 */
        sim_set_vis_free(&k, 30976);
        atomic_fetch_add(&now, 50000000ull); /* +50 ms (< 2 s TTL) */
        inject_h264_params(b1, 3840, 2160, 100, 51, 5);
        struct n48_completion comp;
        CHECK(n48_bridge_decode(b1, idr, idr_n, &dst, 1, &comp) == N48_OK, "stream1 frame 1 reuses probe lease and succeeds!");
        struct sim_stats st = sim_snapshot(&k);
        CHECK(n48_bridge_has_probe_lease(b1) == 0 && st.creates == 2 /* b1 + refused b2 */ && st.destroys == 0,
              "lease promoted to active session with zero extra CREATE/DESTROY");
        CHECK(n48_bridge_decode(b1, p1, p1_n, &dst, 2, &comp) == N48_OK, "stream1 frame 2 succeeds");

        n48_bridge_free(b2);
        n48_bridge_free(b1);
        st = sim_snapshot(&k);
        CHECK(st.vis_free_kib == 30976 + 38960 && st.bo_live == 0, "VRAM & BOs restored on free");
        sim_cleanup(&k);
    }

    /* Case A2 (Abandoned probe TTL expiry):
     * stream1 probes at T=0 and never sends frame 1; at T=2.5s (> 2s TTL) stream2 probes -> reaps stream1's expired lease and succeeds! */
    {
        struct sim_kernel k;
        sim_init(&k, 1, 81920);
        struct n48_io io = sim_io(&k);
        _Atomic uint64_t now = 1000000ull;
        struct n48_bridge *b1 = n48_bridge_new(&io);
        struct n48_bridge *b2 = n48_bridge_new(&io);
        n48_bridge_set_probe_clock(b1, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);
        n48_bridge_set_probe_clock(b2, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);

        CHECK(n48_bridge_probe(b1, &probe_cfg) == N48_OK && n48_bridge_has_probe_lease(b1) == 1, "b1 probe");
        atomic_fetch_add(&now, N48_PROBE_LEASE_TTL_NS + 500000000ull); /* +2.5 s: b1 lease expired */
        CHECK(n48_bridge_probe(b2, &probe_cfg) == N48_OK && n48_bridge_has_probe_lease(b2) == 1,
              "b2 reaps b1 expired probe lease and acquires 80 MiB slot");
        CHECK(n48_bridge_has_probe_lease(b1) == 0 && sim_snapshot(&k).destroys == 1, "b1 expired lease cleanly destroyed");

        /* b1 later wakes up and tries frame 1 while b2 holds the memory -> b1 gets deterministic N48_RESOURCES */
        inject_h264_params(b1, 3840, 2160, 100, 51, 5);
        struct n48_completion comp;
        CHECK(n48_bridge_decode(b1, idr, idr_n, &dst, 1, &comp) == N48_RESOURCES, "expired b1 gets N48_RESOURCES at frame 1");

        n48_bridge_free(b1);
        n48_bridge_free(b2);
        sim_cleanup(&k);
    }

    /* Case B (Stream parameter change between probe and real SPS/PPS for BOTH H.264 and HEVC!):
     * Probe uses {profile=100, level=51, max_dpb=5}, real H.264 SPS/PPS is {profile=66 (Baseline), level=42, max_dpb=3}.
     * Must cleanly release probe lease, recreate session with real SPS/PPS (keeping b->config.reserved == 0), and decode multi-frame! */
    {
        struct sim_kernel k;
        sim_init(&k, 1, 81920);
        struct n48_io io = sim_io(&k);
        struct n48_bridge *b = n48_bridge_new(&io);
        CHECK(n48_bridge_probe(b, &probe_cfg) == N48_OK && n48_bridge_has_probe_lease(b) == 1, "probe default High L5.1 dpb=5");
        inject_h264_params(b, 3840, 2160, 66 /* Baseline */, 42, 3 /* max_dpb=3 */);
        struct n48_completion c0, c1;
        CHECK(n48_bridge_decode(b, idr, idr_n, &dst, 1, &c0) == N48_OK, "H.264 real SPS/PPS differs from probe -> rebuilt & decoded!");
        CHECK(k.creates == 2 && k.destroys == 1 && !n48_bridge_has_probe_lease(b), "probe destroyed once, real session created");
        CHECK(n48_bridge_decode(b, p1, p1_n, &dst, 2, &c1) == N48_OK, "frame 2 P succeeds on rebuilt session");
        n48_bridge_free(b);
        CHECK(k.destroys == 2 && k.bo_live == 0, "clean free");
        sim_cleanup(&k);

        /* HEVC parameter change: probe dpb=6 (n48avd.c default), real SPS dpb=9 */
        sim_init(&k, 1, 81920);
        io = sim_io(&k);
        b = n48_bridge_new(&io);
        const struct n48v_create hevc_probe = { N48V_VERSION, N48V_CODEC_HEVC, 3840, 2160, 1, 0, 6, 0 };
        CHECK(n48_bridge_probe(b, &hevc_probe) == N48_OK && n48_bridge_has_probe_lease(b) == 1, "HEVC probe dpb=6");
        struct n48_hevc_in hin;
        fill_hevc_in(&hin, 3840, 2160, 1, 9 /* real dpb=9 != 6 */, 19 /* IDR */, 0);
        const uint8_t hevc_au[16] = { 0, 0, 0, 1, (uint8_t)(19u << 1), 1, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        struct n48_hevc_result hres;
        CHECK(n48_bridge_decode_hevc(b, &hin, hevc_au, sizeof hevc_au, NULL, &dst, &hres) == N48_OK,
              "HEVC real SPS dpb=9 differs from probe dpb=6 -> rebuilt & decoded!");
        CHECK(k.creates == 2 && k.destroys == 1, "HEVC probe replaced cleanly");
        n48_bridge_free(b);
        sim_cleanup(&k);

        /* Parameter change to larger DPB (H.264 dpb=12 -> larger context) when tight VRAM only had room for dpb=5 -> N48_RESOURCES */
        sim_init(&k, 1, 72000 /* enough for dpb=5 (69,936 KiB), NOT enough for dpb=12 (>90,000 KiB)! */);
        io = sim_io(&k);
        b = n48_bridge_new(&io);
        CHECK(n48_bridge_probe(b, &probe_cfg) == N48_OK, "probe dpb=5 fits 72,000 KiB");
        inject_h264_params(b, 3840, 2160, 100, 51, 12 /* real stream needs dpb=12! */);
        CHECK(n48_bridge_decode(b, idr, idr_n, &dst, 1, &c0) == N48_RESOURCES && k.destroys == 1 && k.bo_live == 0,
              "probe released and larger real SPS dpb=12 cleanly fails with N48_RESOURCES and 0 leaks");
        n48_bridge_free(b);
        sim_cleanup(&k);
    }

    free(mem);
}

/* ------------------------------------------------------------------ 4. 8-bit NV12 ('420v'/'420f') & 10-bit P010 ('x420'/'xf20') neutral clear */
static void test_neutral_surface_clear(void) {
    /* 32x16 pixels: 8-bit width = 32 bytes (pitch 48), 10-bit P010 width = 64 bytes (pitch 80).
     * Fill entire allocation with 0xA5 sentinel and verify active samples + untouched row padding and inter-plane gap. */
    struct {
        uint32_t fmt;
        uint32_t width_bytes, pitch, height;
        int is_p010;
        uint16_t expect_y, expect_uv;
        const char *name;
    } cases[4] = {
        { N48_PIXFMT_420V, 32, 48, 16, 0, 16u,     128u,    "420v (8-bit video range)" },
        { N48_PIXFMT_420F, 32, 48, 16, 0, 0u,      128u,    "420f (8-bit full range)"  },
        { N48_PIXFMT_X420, 64, 80, 16, 1, 0x1000u, 0x8000u, "x420 (10-bit P010 video)" },
        { N48_PIXFMT_XF20, 64, 80, 16, 1, 0x0000u, 0x8000u, "xf20 (10-bit P010 full)"  },
    };
    for (int ci = 0; ci < 4; ci++) {
        const size_t y_off = 32, gap = 64;
        const size_t uv_off = y_off + (size_t)cases[ci].pitch * cases[ci].height + gap;
        const size_t total = uv_off + (size_t)cases[ci].pitch * (cases[ci].height / 2u) + 32;
        uint8_t *buf = malloc(total);
        memset(buf, 0xA5, total);
        struct n48_nv12_view v = { buf, total, y_off, uv_off, cases[ci].pitch, cases[ci].pitch, cases[ci].width_bytes, cases[ci].height };
        n48_nv12_clear_neutral(&v, cases[ci].fmt);

        int y_ok = 1, uv_ok = 1, pad_ok = 1;
        for (size_t i = 0; i < y_off; i++) if (buf[i] != 0xA5) pad_ok = 0;
        for (uint32_t y = 0; y < cases[ci].height; y++) {
            const uint8_t *row = buf + y_off + (size_t)y * cases[ci].pitch;
            if (cases[ci].is_p010) {
                for (uint32_t x = 0; x < cases[ci].width_bytes; x += 2u) {
                    const uint16_t s = (uint16_t)row[x] | ((uint16_t)row[x + 1u] << 8);
                    if (s != cases[ci].expect_y) y_ok = 0;
                }
            } else {
                for (uint32_t x = 0; x < cases[ci].width_bytes; x++)
                    if (row[x] != (uint8_t)cases[ci].expect_y) y_ok = 0;
            }
            for (uint32_t x = cases[ci].width_bytes; x < cases[ci].pitch; x++) if (row[x] != 0xA5) pad_ok = 0;
        }
        for (size_t i = y_off + (size_t)cases[ci].pitch * cases[ci].height; i < uv_off; i++) if (buf[i] != 0xA5) pad_ok = 0;
        for (uint32_t y = 0; y < cases[ci].height / 2u; y++) {
            const uint8_t *row = buf + uv_off + (size_t)y * cases[ci].pitch;
            if (cases[ci].is_p010) {
                for (uint32_t x = 0; x < cases[ci].width_bytes; x += 2u) {
                    const uint16_t s = (uint16_t)row[x] | ((uint16_t)row[x + 1u] << 8);
                    if (s != cases[ci].expect_uv) uv_ok = 0;
                }
            } else {
                for (uint32_t x = 0; x < cases[ci].width_bytes; x++)
                    if (row[x] != (uint8_t)cases[ci].expect_uv) uv_ok = 0;
            }
            for (uint32_t x = cases[ci].width_bytes; x < cases[ci].pitch; x++) if (row[x] != 0xA5) pad_ok = 0;
        }
        for (size_t i = uv_off + (size_t)cases[ci].pitch * (cases[ci].height / 2u); i < total; i++) if (buf[i] != 0xA5) pad_ok = 0;

        CHECK(y_ok && uv_ok && pad_ok, "neutral clear %s: y_ok=%d uv_ok=%d pad_ok=%d", cases[ci].name, y_ok, uv_ok, pad_ok);
        free(buf);
    }
}

/* ------------------------------------------------------------------ 5. AV1 probe-lease reconciliation & keyframe view-loss parity */
/* Real libaom-av1 64x64 8-bit OBUs: TU 0 = KEY_FRAME, TU 1 = INTER_FRAME, TU 2 = KEY_FRAME, TU 3 = INTER_FRAME. */
static const uint8_t kAv1Tu0[25] = {
    0x12, 0x00, 0x0a, 0x0a, 0x00, 0x00, 0x00, 0x02, 0xaf, 0xff, 0x9b, 0x5f, 0x00, 0x08, 0x32, 0x09,
    0x10, 0x00, 0xc5, 0x00, 0x00, 0x02, 0x00, 0x09, 0x88,
};
static const uint8_t kAv1Tu1[19] = {
    0x12, 0x00, 0x32, 0x0f, 0x30, 0x03, 0x80, 0x80, 0x00, 0x00, 0x06, 0xde, 0x00, 0x00, 0x02, 0x20,
    0x00, 0x9c, 0x50,
};
static const uint8_t kAv1Tu2[25] = {
    0x12, 0x00, 0x0a, 0x0a, 0x00, 0x00, 0x00, 0x02, 0xaf, 0xff, 0x9b, 0x5f, 0x00, 0x08, 0x32, 0x09,
    0x10, 0x00, 0xcb, 0x00, 0x00, 0x02, 0x00, 0x09, 0x38,
};
static const uint8_t kAv1Tu3[19] = {
    0x12, 0x00, 0x32, 0x0f, 0x30, 0x03, 0x80, 0x80, 0x00, 0x00, 0x06, 0xde, 0x00, 0x00, 0x02, 0x20,
    0x00, 0x9c, 0x50,
};

static int decode_av1_tu(struct n48_bridge *b, const uint8_t *tu, size_t len,
                         const struct n48_nv12_view *dst, struct n48_av1_result *res) {
    size_t pos = 0;
    struct n48_av1_info info;
    const int kind = n48_bridge_av1_next(b, tu, len, &pos, &info);
    if (kind != N48_AV1_DECODE) return -100 - kind;
    return n48_bridge_decode_av1(b, dst, res);
}

static void test_av1_probe_and_view_loss(void) {
    const struct n48v_create av1_cfg = { N48V_VERSION, N48V_CODEC_AV1, 64, 64, 0, 0, N48V_AV1_SLOTS, 0 };
    const struct n48v_create h264_cfg = { N48V_VERSION, N48V_CODEC_H264, 1920, 1080, 100, 41, 4, 0 };
    struct n48_nv12_view dst;
    uint8_t *mem = alloc_nv12(64, 64, 128, 0, &dst, NULL);

    /* A. Matching AV1 probe lease promoted by n48_bridge_start_av1 (unlinked from probe list -> immune to reaping!) */
    {
        struct sim_kernel k;
        sim_init(&k, 1, 81920);
        struct n48_io io = sim_io(&k);
        _Atomic uint64_t now = 1000000ull;
        struct n48_bridge *b1 = n48_bridge_new(&io);
        struct n48_bridge *b2 = n48_bridge_new(&io);
        n48_bridge_set_probe_clock(b1, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);
        n48_bridge_set_probe_clock(b2, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);

        CHECK(n48_bridge_probe(b1, &av1_cfg) == N48_OK && n48_bridge_has_probe_lease(b1) == 1, "AV1 probe lease acquired");
        CHECK(n48_bridge_start_av1(b1, 64, 64, 0) == N48_OK, "n48_bridge_start_av1 promotes matching probe lease");
        struct sim_stats st = sim_snapshot(&k);
        CHECK(n48_bridge_has_probe_lease(b1) == 0 && st.creates == 1 && st.destroys == 0,
              "AV1 probe lease promoted in place (0 extra CREATE/DESTROY, probed==0)");

        /* Advance clock past TTL and have b2 hit Code::Resources: active AV1 session b1 must NOT be reaped! */
        atomic_fetch_add(&now, N48_PROBE_LEASE_TTL_NS + 500000000ull);
        CHECK(n48_bridge_probe(b2, &av1_cfg) == N48_RESOURCES && sim_snapshot(&k).destroys == 0,
              "active AV1 session promoted from probe is NEVER reaped after TTL");

        /* Mid-stream b->view invalidation parity for AV1:
         * TU 0 (KEY) -> OK; invalidate_view -> TU 1 (INTER) fails N48_ERROR with 0 DECODEs and WITHOUT poisoning b1->dead;
         * TU 2 (KEY) -> rebuilds session cleanly (clears stale ref_slot/ref_fence/ref_frame_map) and decodes OK;
         * TU 3 (INTER) -> decodes OK on the rebuilt session! */
        struct n48_av1_result r0, r1, r2, r3;
        CHECK(decode_av1_tu(b1, kAv1Tu0, sizeof kAv1Tu0, &dst, &r0) == N48_OK && r0.key == 1 && k.decodes == 1,
              "AV1 TU0 KEY decode ok");
        n48_bridge_invalidate_view(b1);
        CHECK(decode_av1_tu(b1, kAv1Tu1, sizeof kAv1Tu1, &dst, &r1) == N48_ERROR,
              "AV1 TU1 INTER after view loss returns N48_ERROR");
        CHECK(k.decodes == 1 && k.cpu_readback_decodes == 0,
              "AV1 INTER view loss submits 0 illegal DECODEs");
        CHECK(decode_av1_tu(b1, kAv1Tu2, sizeof kAv1Tu2, &dst, &r2) == N48_OK && r2.key == 1,
              "AV1 TU2 KEY rebuilds session after view loss without dead poison");
        CHECK(k.destroys == 1 && k.decodes == 2 && k.cpu_readback_decodes == 0,
              "AV1 KEY view-loss rebuild destroyed old session and passed av1Valid ref/fence checks");
        CHECK(decode_av1_tu(b1, kAv1Tu3, sizeof kAv1Tu3, &dst, &r3) == N48_OK && r3.key == 0 && k.decodes == 3,
              "AV1 TU3 INTER decodes cleanly on rebuilt session");

        CHECK(n48_bridge_free(b2) == N48_OK && n48_bridge_free(b1) == N48_OK && k.bo_live == 0 && k.double_destroys == 0,
              "AV1 cleanup ok");
        sim_cleanup(&k);
    }

    /* B. Mismatched / expired probe lease replaced cleanly by n48_bridge_start_av1 and n48_bridge_av1_next */
    {
        struct sim_kernel k;
        sim_init(&k, 1, 81920);
        struct n48_io io = sim_io(&k);
        _Atomic uint64_t now = 1000000ull;
        struct n48_bridge *b = n48_bridge_new(&io);
        n48_bridge_set_probe_clock(b, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);

        /* Probe with H.264, then start AV1 -> old probe destroyed, new AV1 session created */
        CHECK(n48_bridge_probe(b, &h264_cfg) == N48_OK && n48_bridge_has_probe_lease(b) == 1, "H.264 probe");
        CHECK(n48_bridge_start_av1(b, 64, 64, 0) == N48_OK && sim_snapshot(&k).destroys == 1 && sim_snapshot(&k).creates == 2 && !n48_bridge_has_probe_lease(b),
              "n48_bridge_start_av1 replaces mismatched probe lease");
        CHECK(n48_bridge_free(b) == N48_OK && sim_snapshot(&k).bo_live == 0, "free mismatched start_av1");

        /* Expired AV1 probe lease before n48_bridge_start_av1 -> dropped & recreated */
        b = n48_bridge_new(&io);
        n48_bridge_set_probe_clock(b, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);
        CHECK(n48_bridge_probe(b, &av1_cfg) == N48_OK, "AV1 probe before expiry");
        atomic_fetch_add(&now, N48_PROBE_LEASE_TTL_NS + 1000ull);
        CHECK(n48_bridge_start_av1(b, 64, 64, 0) == N48_OK && !n48_bridge_has_probe_lease(b),
              "n48_bridge_start_av1 replaces expired AV1 probe lease");
        CHECK(n48_bridge_free(b) == N48_OK && sim_snapshot(&k).bo_live == 0, "free expired start_av1");

        /* Mismatched probe lease before direct n48_bridge_av1_next + decode_av1 (no start_av1) */
        b = n48_bridge_new(&io);
        n48_bridge_set_probe_clock(b, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);
        CHECK(n48_bridge_probe(b, &h264_cfg) == N48_OK, "H.264 probe before av1_next");
        struct n48_av1_result r0;
        CHECK(decode_av1_tu(b, kAv1Tu0, sizeof kAv1Tu0, &dst, &r0) == N48_OK && !n48_bridge_has_probe_lease(b),
              "n48_bridge_av1_next + decode_av1 replaces mismatched probe lease");
        CHECK(n48_bridge_free(b) == N48_OK && sim_snapshot(&k).bo_live == 0 && sim_snapshot(&k).double_destroys == 0, "free av1_next probe test");
        sim_cleanup(&k);
    }

    free(mem);
}

/* ------------------------------------------------------------------ 6. Multi-threaded reaper race stress (ASan/UBSan + TSan) */

struct race_free_ctx {
    struct n48_bridge *b1;
    struct n48_bridge *b2;
    const struct n48v_create *cfg;
    _Atomic int *go;
    _Atomic unsigned *wait_destroy;
    int free_rc;
    int probe2_rc;
};
static void *race_free_owner_fn(void *arg) {
    struct race_free_ctx *c = arg;
    while (!atomic_load(c->go)) sched_yield();
    if (c->wait_destroy) {
        while (!atomic_load(c->wait_destroy)) sched_yield();
    }
    c->free_rc = n48_bridge_free(c->b1);
    return NULL;
}
static void *race_free_reaper_fn(void *arg) {
    struct race_free_ctx *c = arg;
    while (!atomic_load(c->go)) sched_yield();
    c->probe2_rc = n48_bridge_probe(c->b2, c->cfg);
    return NULL;
}

struct race_decode_ctx {
    struct n48_bridge *b1;
    struct n48_bridge *b2;
    const uint8_t *idr;
    size_t idr_n;
    struct n48_nv12_view dst1, dst2;
    _Atomic int *go;
    _Atomic unsigned *wait_destroy;
    int rc1, rc2;
};
static void *race_decode_b1_fn(void *arg) {
    struct race_decode_ctx *c = arg;
    while (!atomic_load(c->go)) sched_yield();
    if (c->wait_destroy) {
        while (!atomic_load(c->wait_destroy)) sched_yield();
    }
    struct n48_completion comp;
    c->rc1 = n48_bridge_decode(c->b1, c->idr, c->idr_n, &c->dst1, 1, &comp);
    return NULL;
}
static void *race_decode_b2_fn(void *arg) {
    struct race_decode_ctx *c = arg;
    while (!atomic_load(c->go)) sched_yield();
    struct n48_completion comp;
    c->rc2 = n48_bridge_decode(c->b2, c->idr, c->idr_n, &c->dst2, 2, &comp);
    return NULL;
}

static void test_reaper_concurrency_stress(void) {
    const struct n48v_create probe_cfg = { N48V_VERSION, N48V_CODEC_H264, 3840, 2160, 100, 51, 5, 0 };
    uint8_t idr[64];
    const size_t idr_n = build_h264_idr(idr);

    /* A. 64 rounds racing reap_expired_probes(b2) against concurrent n48_bridge_free(b1):
     *    - Rounds 0..31: Thread 1 waits until Thread 2 is INSIDE reap_expired_probes -> drop_session(b1) -> N48V_DESTROY
     *      (deterministically hammering the exact UAF / double-DESTROY window);
     *    - Rounds 32..63: simultaneous unthrottled contention on g_probe_mu vs lease_mu. */
    {
        unsigned bad_free = 0, bad_probe2 = 0, exact_window_hits = 0;
        struct sim_kernel k;
        sim_init(&k, 1, 81920);
        k.destroy_delay_us = 150;
        struct n48_io io = sim_io(&k);
        _Atomic uint64_t now = 1000000ull;

        for (unsigned round = 0; round < 64; round++) {
            struct n48_bridge *b1 = n48_bridge_new(&io);
            struct n48_bridge *b2 = n48_bridge_new(&io);
            n48_bridge_set_probe_clock(b1, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);
            n48_bridge_set_probe_clock(b2, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);
            CHECK(n48_bridge_connect(b2) == N48_OK, "round %u connect b2", round);
            CHECK(n48_bridge_probe(b1, &probe_cfg) == N48_OK, "round %u b1 probe", round);

            _Atomic int go = 0;
            _Atomic unsigned destroy_sig = 0;
            const int deterministic = round < 32;
            sim_set_destroy_hook(&k, 150, deterministic ? &destroy_sig : NULL);
            struct race_free_ctx ctx = { b1, b2, &probe_cfg, &go, deterministic ? &destroy_sig : NULL, -99, -99 };
            pthread_t t1, t2;
            pthread_create(&t1, NULL, race_free_owner_fn, &ctx);
            pthread_create(&t2, NULL, race_free_reaper_fn, &ctx);
            atomic_fetch_add(&now, N48_PROBE_LEASE_TTL_NS + 1000000ull);
            atomic_store(&go, 1);
            pthread_join(t1, NULL);
            pthread_join(t2, NULL);
            sim_set_destroy_hook(&k, 150, NULL);

            if (deterministic && atomic_load(&destroy_sig) > 0) exact_window_hits++;
            if (ctx.free_rc != N48_OK) bad_free++;
            if (ctx.probe2_rc != N48_OK && ctx.probe2_rc != N48_RESOURCES) bad_probe2++;
            CHECK(n48_bridge_free(b2) == N48_OK, "round %u free b2", round);
        }
        CHECK(bad_free == 0 && bad_probe2 == 0 && exact_window_hits == 32,
              "reaper-vs-free 64 rounds: bad_free=%u bad_probe2=%u exact_window_hits=%u", bad_free, bad_probe2, exact_window_hits);
        struct sim_stats st_a = sim_snapshot(&k);
        CHECK(st_a.double_destroys == 0 && st_a.double_bofrees == 0 && st_a.active_sessions == 0 && st_a.bo_live == 0,
              "reaper-vs-free invariants: double_destroys=%u double_bofrees=%u active=%u bo_live=%u",
              st_a.double_destroys, st_a.double_bofrees, st_a.active_sessions, st_a.bo_live);
        sim_cleanup(&k);
    }

    /* B. 64 rounds racing reap_expired_probes(b2) + background timer against concurrent n48_bridge_decode(b1): ZERO spurious N48_BUSY!
     *    - Rounds 0..31: Thread 1 enters n48_bridge_decode(b1) right inside reaper N48V_DESTROY window;
     *    - Rounds 32..63: simultaneous unthrottled contention. */
    {
        struct n48_nv12_view dst1, dst2;
        uint8_t *m1 = alloc_nv12(3840, 2160, 3840, 0, &dst1, NULL);
        uint8_t *m2 = alloc_nv12(3840, 2160, 3840, 0, &dst2, NULL);
        unsigned spurious_busy = 0, bad_rc = 0, b1_res = 0, b1_ok = 0, b2_ok = 0, exact_window_hits = 0;
        struct sim_kernel k;
        sim_init(&k, 1, 81920);
        k.destroy_delay_us = 150;
        struct n48_io io = sim_io(&k);
        _Atomic uint64_t now = 1000000ull;

        for (unsigned round = 0; round < 64; round++) {
            struct n48_bridge *b1 = n48_bridge_new(&io);
            struct n48_bridge *b2 = n48_bridge_new(&io);
            n48_bridge_set_probe_clock(b1, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);
            n48_bridge_set_probe_clock(b2, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);
            inject_h264_params(b1, 3840, 2160, 100, 51, 5);
            inject_h264_params(b2, 3840, 2160, 100, 51, 5);
            CHECK(n48_bridge_connect(b2) == N48_OK, "decode-race round %u connect b2", round);
            CHECK(n48_bridge_probe(b1, &probe_cfg) == N48_OK, "decode-race round %u b1 probe", round);

            _Atomic int go = 0;
            _Atomic unsigned destroy_sig = 0;
            const int deterministic = round < 32;
            sim_set_destroy_hook(&k, 150, deterministic ? &destroy_sig : NULL);
            struct race_decode_ctx ctx = { b1, b2, idr, idr_n, dst1, dst2, &go, deterministic ? &destroy_sig : NULL, -99, -99 };
            pthread_t t1, t2;
            pthread_create(&t1, NULL, race_decode_b1_fn, &ctx);
            pthread_create(&t2, NULL, race_decode_b2_fn, &ctx);
            atomic_fetch_add(&now, N48_PROBE_LEASE_TTL_NS + 1000000ull);
            atomic_store(&go, 1);
            pthread_join(t1, NULL);
            pthread_join(t2, NULL);
            sim_set_destroy_hook(&k, 150, NULL);

            if (deterministic && atomic_load(&destroy_sig) > 0) exact_window_hits++;
            if (ctx.rc1 == N48_BUSY || ctx.rc2 == N48_BUSY) spurious_busy++;
            if ((ctx.rc1 != N48_OK && ctx.rc1 != N48_RESOURCES) || (ctx.rc2 != N48_OK && ctx.rc2 != N48_RESOURCES)) bad_rc++;
            if (ctx.rc1 == N48_RESOURCES) b1_res++;
            if (ctx.rc1 == N48_OK) b1_ok++;
            if (ctx.rc2 == N48_OK) b2_ok++;

            CHECK(n48_bridge_free(b1) == N48_OK && n48_bridge_free(b2) == N48_OK, "decode-race round %u free", round);
        }
        CHECK(spurious_busy == 0 && bad_rc == 0 && exact_window_hits == 32 && (b1_res + b1_ok == 64) && b2_ok > 0,
              "reaper-vs-decode 64 rounds: spurious_busy=%u bad_rc=%u hits=%u b1_res=%u b1_ok=%u b2_ok=%u",
              spurious_busy, bad_rc, exact_window_hits, b1_res, b1_ok, b2_ok);
        struct sim_stats st_b = sim_snapshot(&k);
        CHECK(st_b.double_destroys == 0 && st_b.double_bofrees == 0 && st_b.active_sessions == 0 && st_b.bo_live == 0,
              "reaper-vs-decode invariants: double_destroys=%u double_bofrees=%u active=%u bo_live=%u",
              st_b.double_destroys, st_b.double_bofrees, st_b.active_sessions, st_b.bo_live);
        sim_cleanup(&k);
        free(m1);
        free(m2);
    }
}

/* ------------------------------------------------------------------ 7. Section 3.4 Active Expiration, Hard Cap & Edge Cases */
struct timer_only_free_ctx {
    struct n48_bridge *b;
    _Atomic unsigned *wait_destroy;
    int free_rc;
};
static void *timer_only_free_fn(void *arg) {
    struct timer_only_free_ctx *c = arg;
    if (c->wait_destroy) {
        while (!atomic_load(c->wait_destroy)) sched_yield();
    }
    c->free_rc = n48_bridge_free(c->b);
    return NULL;
}

struct timer_only_decode_ctx {
    struct n48_bridge *b;
    const uint8_t *idr;
    size_t idr_n;
    struct n48_nv12_view dst;
    _Atomic unsigned *wait_destroy;
    int rc;
};
static void *timer_only_decode_fn(void *arg) {
    struct timer_only_decode_ctx *c = arg;
    if (c->wait_destroy) {
        while (!atomic_load(c->wait_destroy)) sched_yield();
    }
    struct n48_completion comp;
    c->rc = n48_bridge_decode(c->b, c->idr, c->idr_n, &c->dst, 77, &comp);
    return NULL;
}

static void test_active_probe_lease_expiration(void) {
    const struct n48v_create probe_cfg = { N48V_VERSION, N48V_CODEC_H264, 3840, 2160, 100, 51, 5, 0 };
    const struct n48v_create probe_cfg_dpb4 = { N48V_VERSION, N48V_CODEC_H264, 3840, 2160, 100, 51, 4, 0 };
    const struct n48v_create av1_cfg = { N48V_VERSION, N48V_CODEC_AV1, 64, 64, 0, 0, N48V_AV1_SLOTS, 0 };
    uint8_t idr[64], p1[64];
    const size_t idr_n = build_h264_idr(idr), p1_n = build_h264_p(p1, 1);
    struct n48_nv12_view dst;
    uint8_t *mem = alloc_nv12(3840, 2160, 3840, 32, &dst, NULL);

    /* 7A. Wall-clock active expiration (250 ms TTL + 150 ms tolerance, ZERO calls on b1!).
     *     Verify underlying kernel counts hit 0 FIRST before calling any API on b1, then let independent b2 allocate! */
    {
        struct sim_kernel k;
        sim_init(&k, 1, 81920);
        struct n48_io io = sim_io(&k);
        struct n48_bridge *b1 = n48_bridge_new(&io);
        struct n48_bridge *b2 = n48_bridge_new(&io);
        n48_bridge_set_probe_clock(b1, NULL /* default monotonic wall clock */, NULL, UINT64_C(250000000) /* 250 ms */);
        CHECK(n48_bridge_probe(b1, &probe_cfg) == N48_OK, "7A: wall 250ms probe ok");
        struct sim_stats st = sim_snapshot(&k);
        CHECK(st.active_sessions == 1 && st.bo_live == 2 && st.vis_free_kib == 42960,
              "7A: after probe active=%u bo=%u freeKiB=%llu", st.active_sessions, st.bo_live, (unsigned long long)st.vis_free_kib);

        /* Still parked at 100 ms (< 250 ms TTL) */
        usleep(100000);
        st = sim_snapshot(&k);
        CHECK(st.active_sessions == 1 && st.bo_live == 2 && st.vis_free_kib == 42960,
              "7A: still parked at 100ms (no premature reap)");

        /* Wait remaining 300 ms (total 400 ms = 250 ms TTL + 150 ms tolerance) with ZERO calls on b1! */
        usleep(300000);
        st = sim_snapshot(&k);
        CHECK(st.active_sessions == 0 && st.bo_live == 0 && st.vis_free_kib == 81920 &&
              st.destroys == 1 && st.double_destroys == 0 && st.double_bofrees == 0,
              "7A: wall 250ms auto-expired with ZERO calls on b1 (active=%u bo=%u freeKiB=%llu destroys=%u)",
              st.active_sessions, st.bo_live, (unsigned long long)st.vis_free_kib, st.destroys);

        /* Independent client b2 allocates freed 81,920 KiB on first CREATE (destroys stays 1) */
        inject_h264_params(b2, 3840, 2160, 100, 51, 5);
        struct n48_completion comp;
        CHECK(n48_bridge_decode(b2, idr, idr_n, &dst, 1, &comp) == N48_OK, "7A: independent b2 decodes on freed 81920 KiB");
        st = sim_snapshot(&k);
        CHECK(st.creates == 2 && st.destroys == 1 && st.active_sessions == 1,
              "7A: b2 acquired without needing on-demand reap (creates=%u destroys=%u)", st.creates, st.destroys);
        CHECK(n48_bridge_lease_state(b1) == N48_LEASE_NONE && n48_bridge_has_probe_lease(b1) == 0,
              "7A: b1 state is N48_LEASE_NONE");
        CHECK(n48_bridge_lease_state(b2) == N48_LEASE_ACTIVE_PLAYBACK, "7A: b2 state is ACTIVE_PLAYBACK");

        CHECK(n48_bridge_free(b1) == N48_OK && n48_bridge_free(b2) == N48_OK, "7A: free");
        st = sim_snapshot(&k);
        CHECK(st.active_sessions == 0 && st.bo_live == 0 && st.vis_free_kib == 81920 &&
              st.double_destroys == 0 && st.double_bofrees == 0, "7A: clean exact-once teardown");
        sim_cleanup(&k);
    }

    /* 7B. Default 2 s wall-clock TTL auto-expiration (no set_probe_clock at all — matches lease.c wall path!).
     *     Wait 2.3 s (2.0 s TTL + 300 ms > 100 ms declared tolerance) with ZERO calls on b1, check kernel counts FIRST! */
    {
        struct sim_kernel k;
        sim_init(&k, 1, 81920);
        struct n48_io io = sim_io(&k);
        struct n48_bridge *b1 = n48_bridge_new(&io);
        struct n48_bridge *b2 = n48_bridge_new(&io);
        CHECK(n48_bridge_probe(b1, &probe_cfg) == N48_OK, "7B: default 2s wall probe ok");
        struct sim_stats st = sim_snapshot(&k);
        CHECK(st.active_sessions == 1 && st.bo_live == 2 && st.vis_free_kib == 42960, "7B: reserved 38960 KiB");

        usleep(2300000); /* 2.3 s: 0 calls on b1 */
        st = sim_snapshot(&k);
        CHECK(st.active_sessions == 0 && st.bo_live == 0 && st.vis_free_kib == 81920 && st.destroys == 1,
              "7B: default 2s wall TTL auto-expired BEFORE any API call on b1 (active=%u bo=%u freeKiB=%llu)",
              st.active_sessions, st.bo_live, (unsigned long long)st.vis_free_kib);

        /* Independent client b2 probes and takes the freed 81,920 KiB */
        CHECK(n48_bridge_probe(b2, &probe_cfg) == N48_OK, "7B: independent b2 probes freed 81920 KiB");
        st = sim_snapshot(&k);
        CHECK(st.creates == 2 && st.destroys == 1 && st.active_sessions == 1 && st.bo_live == 2,
              "7B: b2 acquired cleanly");
        CHECK(n48_bridge_lease_state(b1) == N48_LEASE_NONE && n48_bridge_has_probe_lease(b1) == 0, "7B: b1 cleared");
        CHECK(n48_bridge_free(b1) == N48_OK && n48_bridge_free(b2) == N48_OK, "7B: free");
        st = sim_snapshot(&k);
        CHECK(st.active_sessions == 0 && st.bo_live == 0 && st.vis_free_kib == 81920 &&
              st.double_destroys == 0 && st.double_bofrees == 0, "7B: exact-once close");
        sim_cleanup(&k);
    }

    /* 7C. Virtual-clock background auto-expiration (ZERO calls on b1, brief <= 20 ms reaper settle) + explicit poll API */
    {
        struct sim_kernel k;
        sim_init(&k, 1, 81920);
        struct n48_io io = sim_io(&k);
        _Atomic uint64_t now = 1000000ull;
        struct n48_bridge *b1 = n48_bridge_new(&io);
        struct n48_bridge *b2 = n48_bridge_new(&io);
        n48_bridge_set_probe_clock(b1, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);
        n48_bridge_set_probe_clock(b2, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);

        CHECK(n48_bridge_probe(b1, &probe_cfg) == N48_OK, "7C: virtual probe ok");
        atomic_fetch_add(&now, UINT64_C(60000000000)); /* +60 s */
        usleep(20000); /* <= 20 ms settle with ZERO calls on b1 */
        struct sim_stats st = sim_snapshot(&k);
        CHECK(st.active_sessions == 0 && st.bo_live == 0 && st.vis_free_kib == 81920 && st.destroys == 1,
              "7C: virtual clock auto-expired with ZERO calls on b1 (active=%u bo=%u freeKiB=%llu)",
              st.active_sessions, st.bo_live, (unsigned long long)st.vis_free_kib);

        /* Independent client b2 acquires, then verify n48_bridge_poll_expired_leases() works synchronously */
        CHECK(n48_bridge_probe(b2, &probe_cfg) == N48_OK, "7C: b2 acquires freed 81920 KiB");
        atomic_fetch_add(&now, N48_PROBE_LEASE_TTL_NS + 1000ull);
        (void)n48_bridge_poll_expired_leases();
        st = sim_snapshot(&k);
        CHECK(st.active_sessions == 0 && st.bo_live == 0 && st.vis_free_kib == 81920 && st.destroys == 2,
              "7C: poll_expired_leases releases b2 synchronously");
        CHECK(n48_bridge_free(b1) == N48_OK && n48_bridge_free(b2) == N48_OK, "7C: free");
        sim_cleanup(&k);
    }

    /* 7D. Hard maximum residency cap & repeat-probe non-extension policy */
    {
        /* 7D-1: Virtual clock repeat probes at 0.4*TTL, 0.8*TTL, 0.975*TTL MUST NOT extend deadline past origin + 2 s */
        struct sim_kernel k;
        sim_init(&k, 1, 81920);
        struct n48_io io = sim_io(&k);
        _Atomic uint64_t now = 1000000ull;
        struct n48_bridge *b = n48_bridge_new(&io);
        n48_bridge_set_probe_clock(b, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);
        CHECK(n48_bridge_probe(b, &probe_cfg) == N48_OK, "7D-1: initial probe");

        atomic_store(&now, 1000000ull + UINT64_C(800000000));
        CHECK(n48_bridge_probe(b, &probe_cfg) == N48_OK, "7D-1: repeat probe at +0.8s");
        atomic_store(&now, 1000000ull + UINT64_C(1600000000));
        CHECK(n48_bridge_probe(b, &probe_cfg) == N48_OK, "7D-1: repeat probe at +1.6s");
        atomic_store(&now, 1000000ull + UINT64_C(1950000000));
        CHECK(n48_bridge_probe(b, &probe_cfg) == N48_OK, "7D-1: repeat probe at +1.95s");
        struct sim_stats st = sim_snapshot(&k);
        CHECK(st.creates == 1 && st.destroys == 0 && st.active_sessions == 1,
              "7D-1: repeat probes reused parked session without recreate");

        /* Advance to origin + 2.0 s + 1 us (only 50 ms after last repeat probe!) -> MUST expire! */
        atomic_store(&now, 1000000ull + N48_PROBE_LEASE_MAX_NS + 1000ull);
        usleep(20000);
        st = sim_snapshot(&k);
        CHECK(st.active_sessions == 0 && st.bo_live == 0 && st.vis_free_kib == 81920 && st.destroys == 1,
              "7D-1: repeat probes NEVER extended deadline past origin + 2s (active=%u bo=%u freeKiB=%llu)",
              st.active_sessions, st.bo_live, (unsigned long long)st.vis_free_kib);
        CHECK(n48_bridge_free(b) == N48_OK, "7D-1: free");
        sim_cleanup(&k);

        /* 7D-2: Wall-clock repeat probes (300 ms TTL, repeat at 100 ms and 200 ms, expire by 420 ms!) */
        sim_init(&k, 1, 81920);
        io = sim_io(&k);
        b = n48_bridge_new(&io);
        n48_bridge_set_probe_clock(b, NULL, NULL, UINT64_C(300000000) /* 300 ms */);
        CHECK(n48_bridge_probe(b, &probe_cfg) == N48_OK, "7D-2: wall initial probe");
        usleep(100000);
        CHECK(n48_bridge_probe(b, &probe_cfg) == N48_OK, "7D-2: wall repeat at 100ms");
        usleep(100000);
        CHECK(n48_bridge_probe(b, &probe_cfg) == N48_OK, "7D-2: wall repeat at 200ms");
        usleep(220000); /* 420 ms from origin = 300 ms TTL + 120 ms tolerance; would still be alive if extended at 200 ms! */
        st = sim_snapshot(&k);
        CHECK(st.active_sessions == 0 && st.bo_live == 0 && st.vis_free_kib == 81920 && st.destroys == 1,
              "7D-2: wall repeat probes did not extend 300ms cap (active=%u destroys=%u)", st.active_sessions, st.destroys);
        CHECK(n48_bridge_free(b) == N48_OK, "7D-2: free");
        sim_cleanup(&k);

        /* 7D-3: Configured TTL > N48_PROBE_LEASE_MAX_NS (e.g. 10 s) is hard-clamped to 2 s */
        sim_init(&k, 1, 81920);
        io = sim_io(&k);
        atomic_store(&now, 1000000ull);
        b = n48_bridge_new(&io);
        n48_bridge_set_probe_clock(b, atomic_clock_read, &now, UINT64_C(10000000000) /* 10 s */);
        CHECK(n48_bridge_probe(b, &probe_cfg) == N48_OK, "7D-3: 10s-requested probe");
        atomic_fetch_add(&now, N48_PROBE_LEASE_MAX_NS + 1000ull); /* +2s + 1us (< 10s!) */
        usleep(20000);
        st = sim_snapshot(&k);
        CHECK(st.active_sessions == 0 && st.bo_live == 0 && st.vis_free_kib == 81920 && st.destroys == 1,
              "7D-3: 10s TTL clamped to hard 2s max cap");
        CHECK(n48_bridge_free(b) == N48_OK, "7D-3: free");
        sim_cleanup(&k);

        /* 7D-4: Parameter change on repeat n48_bridge_probe replaces parked session exact-once */
        sim_init(&k, 1, 81920);
        io = sim_io(&k);
        atomic_store(&now, 1000000ull);
        b = n48_bridge_new(&io);
        n48_bridge_set_probe_clock(b, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);
        CHECK(n48_bridge_probe(b, &probe_cfg) == N48_OK, "7D-4: probe dpb=5");
        atomic_fetch_add(&now, UINT64_C(1000000000));
        CHECK(n48_bridge_probe(b, &probe_cfg_dpb4) == N48_OK, "7D-4: probe dpb=4 replaces dpb=5");
        st = sim_snapshot(&k);
        CHECK(st.creates == 2 && st.destroys == 1 && st.active_sessions == 1, "7D-4: old probe destroyed once");
        atomic_fetch_add(&now, N48_PROBE_LEASE_TTL_NS + 1000ull);
        usleep(20000);
        st = sim_snapshot(&k);
        CHECK(st.active_sessions == 0 && st.bo_live == 0 && st.vis_free_kib == 81920 && st.destroys == 2,
              "7D-4: replacement probe auto-expired cleanly");
        CHECK(n48_bridge_free(b) == N48_OK, "7D-4: free");
        sim_cleanup(&k);
    }

    /* 7E. First-frame right BEFORE deadline (reuses lease & becomes immune) vs right AFTER deadline (recreates or N48_RESOURCES) */
    {
        /* Right BEFORE deadline (now == deadline - 1 ns) */
        struct sim_kernel k;
        sim_init(&k, 1, 81920);
        struct n48_io io = sim_io(&k);
        _Atomic uint64_t now = 1000000ull;
        struct n48_bridge *b = n48_bridge_new(&io);
        n48_bridge_set_probe_clock(b, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);
        CHECK(n48_bridge_probe(b, &probe_cfg) == N48_OK, "7E-1: probe");
        atomic_store(&now, 1000000ull + N48_PROBE_LEASE_TTL_NS - 1ull); /* 1 ns before deadline */
        usleep(10000);
        struct sim_stats st = sim_snapshot(&k);
        CHECK(st.active_sessions == 1 && st.destroys == 0, "7E-1: 1ns before deadline still parked");

        inject_h264_params(b, 3840, 2160, 100, 51, 5);
        struct n48_completion comp;
        CHECK(n48_bridge_decode(b, idr, idr_n, &dst, 1, &comp) == N48_OK, "7E-1: frame 1 right before deadline reuses lease");
        st = sim_snapshot(&k);
        CHECK(st.creates == 1 && st.destroys == 0 && n48_bridge_lease_state(b) == N48_LEASE_ACTIVE_PLAYBACK,
              "7E-1: promoted in place (0 extra CREATE/DESTROY)");

        /* Advance +60 s past deadline: promoted playback session must NEVER be reaped! */
        atomic_fetch_add(&now, UINT64_C(60000000000));
        usleep(20000);
        st = sim_snapshot(&k);
        CHECK(st.active_sessions == 1 && st.destroys == 0 && n48_bridge_lease_state(b) == N48_LEASE_ACTIVE_PLAYBACK,
              "7E-1: promoted playback session never reaped");
        CHECK(n48_bridge_decode(b, p1, p1_n, &dst, 2, &comp) == N48_OK, "7E-1: frame 2 continues cleanly");
        CHECK(n48_bridge_free(b) == N48_OK, "7E-1: free");
        sim_cleanup(&k);

        /* Right AFTER deadline (now == deadline): VRAM still free -> recreates cleanly! */
        sim_init(&k, 1, 81920);
        io = sim_io(&k);
        atomic_store(&now, 1000000ull);
        b = n48_bridge_new(&io);
        n48_bridge_set_probe_clock(b, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);
        CHECK(n48_bridge_probe(b, &probe_cfg) == N48_OK, "7E-2: probe");
        atomic_store(&now, 1000000ull + N48_PROBE_LEASE_TTL_NS); /* exact deadline */
        usleep(20000);
        st = sim_snapshot(&k);
        CHECK(st.active_sessions == 0 && st.destroys == 1 && st.vis_free_kib == 81920, "7E-2: reaped at exact deadline");
        inject_h264_params(b, 3840, 2160, 100, 51, 5);
        CHECK(n48_bridge_decode(b, idr, idr_n, &dst, 1, &comp) == N48_OK, "7E-2: frame 1 after expiry recreates cleanly");
        st = sim_snapshot(&k);
        CHECK(st.creates == 2 && st.destroys == 1 && n48_bridge_lease_state(b) == N48_LEASE_ACTIVE_PLAYBACK,
              "7E-2: recreated cleanly");
        CHECK(n48_bridge_free(b) == N48_OK, "7E-2: free");
        sim_cleanup(&k);

        /* Right AFTER deadline when another client takes VRAM -> deterministic N48_RESOURCES */
        sim_init(&k, 1, 81920);
        io = sim_io(&k);
        atomic_store(&now, 1000000ull);
        b = n48_bridge_new(&io);
        struct n48_bridge *b2 = n48_bridge_new(&io);
        n48_bridge_set_probe_clock(b, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);
        CHECK(n48_bridge_probe(b, &probe_cfg) == N48_OK, "7E-3: b probe");
        atomic_store(&now, 1000000ull + N48_PROBE_LEASE_TTL_NS);
        usleep(20000);
        CHECK(n48_bridge_probe(b2, &probe_cfg) == N48_OK, "7E-3: b2 takes freed VRAM");
        inject_h264_params(b, 3840, 2160, 100, 51, 5);
        CHECK(n48_bridge_decode(b, idr, idr_n, &dst, 1, &comp) == N48_RESOURCES, "7E-3: late b frame 1 gets N48_RESOURCES");
        CHECK(n48_bridge_free(b) == N48_OK && n48_bridge_free(b2) == N48_OK, "7E-3: free");
        st = sim_snapshot(&k);
        CHECK(st.active_sessions == 0 && st.bo_live == 0 && st.double_destroys == 0 && st.double_bofrees == 0, "7E-3: clean");
        sim_cleanup(&k);
    }

    /* 7F. AV1 probe auto-expiration (wall-clock, ZERO calls on b1) + promoted AV1 immunity */
    {
        struct sim_kernel k;
        sim_init(&k, 1, 81920);
        struct n48_io io = sim_io(&k);
        struct n48_nv12_view dst64;
        uint8_t *mem64 = alloc_nv12(64, 64, 128, 0, &dst64, NULL);
        struct n48_bridge *b1 = n48_bridge_new(&io);
        struct n48_bridge *b2 = n48_bridge_new(&io);
        n48_bridge_set_probe_clock(b1, NULL, NULL, UINT64_C(200000000) /* 200 ms wall */);
        CHECK(n48_bridge_probe(b1, &av1_cfg) == N48_OK, "7F: AV1 probe");
        struct sim_stats st = sim_snapshot(&k);
        CHECK(st.active_sessions == 1 && st.bo_live == 2, "7F: AV1 probe holds session + 2 BOs");

        usleep(350000); /* 200 ms TTL + 150 ms tolerance, ZERO calls on b1 */
        st = sim_snapshot(&k);
        CHECK(st.active_sessions == 0 && st.bo_live == 0 && st.vis_free_kib == 81920 && st.destroys == 1,
              "7F: AV1 probe auto-expired with ZERO calls on b1 (active=%u bo=%u freeKiB=%llu)",
              st.active_sessions, st.bo_live, (unsigned long long)st.vis_free_kib);

        /* Independent AV1 client probes, promotes via start_av1, and survives past TTL */
        n48_bridge_set_probe_clock(b2, NULL, NULL, UINT64_C(200000000));
        CHECK(n48_bridge_probe(b2, &av1_cfg) == N48_OK, "7F: b2 AV1 probe on freed VRAM");
        CHECK(n48_bridge_start_av1(b2, 64, 64, 0) == N48_OK && n48_bridge_lease_state(b2) == N48_LEASE_ACTIVE_PLAYBACK,
              "7F: b2 promoted to AV1 playback");
        usleep(350000);
        st = sim_snapshot(&k);
        CHECK(st.active_sessions == 1 && st.destroys == 1, "7F: promoted AV1 session survives past wall TTL");
        struct n48_av1_result r0;
        CHECK(decode_av1_tu(b2, kAv1Tu0, sizeof kAv1Tu0, &dst64, &r0) == N48_OK && r0.key == 1,
              "7F: promoted AV1 decodes cleanly after TTL");
        CHECK(n48_bridge_free(b1) == N48_OK && n48_bridge_free(b2) == N48_OK, "7F: free");
        st = sim_snapshot(&k);
        CHECK(st.active_sessions == 0 && st.bo_live == 0 && st.vis_free_kib == 81920 && st.double_destroys == 0, "7F: clean");
        free(mem64);
        sim_cleanup(&k);
    }

    /* 7G. Consecutive failed CREATEs (Resources + malformed CREATE contract) leave zero leaks & recover cleanly */
    {
        struct sim_kernel k;
        sim_init(&k, 1, 40000 /* too tight for 4K H.264 */);
        struct n48_io io = sim_io(&k);
        struct n48_bridge *b = n48_bridge_new(&io);
        n48_bridge_set_probe_clock(b, NULL, NULL, UINT64_C(200000000));
        for (int i = 0; i < 3; i++) {
            CHECK(n48_bridge_probe(b, &probe_cfg) == N48_RESOURCES, "7G: consecutive tight-VRAM probe %d -> N48_RESOURCES", i);
            struct sim_stats st = sim_snapshot(&k);
            CHECK(st.active_sessions == 0 && st.bo_live == 0 && n48_bridge_lease_state(b) == N48_LEASE_NONE,
                  "7G: tight probe %d leaked nothing", i);
        }

        /* Restore VRAM, inject 2 consecutive malformed CREATE replies -> destroyed immediately, 0 leaks */
        sim_set_vis_free(&k, 81920);
        k.malformed_no_cpu_no_view = 1;
        for (int i = 0; i < 2; i++) {
            CHECK(n48_bridge_probe(b, &probe_cfg) == N48_ERROR, "7G: malformed CREATE %d -> N48_ERROR", i);
            struct sim_stats st = sim_snapshot(&k);
            CHECK(st.active_sessions == 0 && st.bo_live == 0 && st.vis_free_kib == 81920 &&
                  st.double_destroys == 0 && n48_bridge_lease_state(b) == N48_LEASE_NONE,
                  "7G: malformed CREATE %d cleaned up immediately", i);
        }

        /* Clear fault -> bridge recovers cleanly, parks lease, and auto-expires on wall timer! */
        k.malformed_no_cpu_no_view = 0;
        CHECK(n48_bridge_probe(b, &probe_cfg) == N48_OK && n48_bridge_lease_state(b) == N48_LEASE_PARKED,
              "7G: probe recovers after consecutive CREATE failures");
        usleep(350000);
        struct sim_stats st = sim_snapshot(&k);
        CHECK(st.active_sessions == 0 && st.bo_live == 0 && st.vis_free_kib == 81920 &&
              st.double_destroys == 0 && st.double_bofrees == 0, "7G: recovered lease auto-expired cleanly");
        CHECK(n48_bridge_free(b) == N48_OK, "7G: free");
        sim_cleanup(&k);
    }

    /* 7H. Concurrent n48_bridge_free & n48_bridge_decode racing ONLY the background active timer reaper (no b2!) */
    {
        struct sim_kernel k;
        sim_init(&k, 1, 81920);
        struct n48_io io = sim_io(&k);
        _Atomic uint64_t now = 1000000ull;
        unsigned bad_free = 0, exact_free_hits = 0;

        for (unsigned round = 0; round < 32; round++) {
            struct n48_bridge *b = n48_bridge_new(&io);
            n48_bridge_set_probe_clock(b, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);
            CHECK(n48_bridge_probe(b, &probe_cfg) == N48_OK, "7H-free round %u probe", round);
            _Atomic unsigned destroy_sig = 0;
            sim_set_destroy_hook(&k, 200, &destroy_sig);
            struct timer_only_free_ctx ctx = { b, &destroy_sig, -99 };
            pthread_t t;
            pthread_create(&t, NULL, timer_only_free_fn, &ctx);
            atomic_fetch_add(&now, N48_PROBE_LEASE_TTL_NS + 1000ull);
            pthread_join(t, NULL);
            sim_set_destroy_hook(&k, 0, NULL);
            if (atomic_load(&destroy_sig) > 0) exact_free_hits++;
            if (ctx.free_rc != N48_OK) bad_free++;
        }
        struct sim_stats st = sim_snapshot(&k);
        CHECK(bad_free == 0 && exact_free_hits == 32 && st.double_destroys == 0 && st.double_bofrees == 0 &&
              st.active_sessions == 0 && st.bo_live == 0 && st.vis_free_kib == 81920,
              "7H-free: 32 deterministic timer-vs-free races ok (bad=%u hits=%u dd=%u db=%u active=%u bo=%u)",
              bad_free, exact_free_hits, st.double_destroys, st.double_bofrees, st.active_sessions, st.bo_live);

        unsigned bad_dec = 0, exact_dec_hits = 0;
        for (unsigned round = 0; round < 32; round++) {
            struct n48_bridge *b = n48_bridge_new(&io);
            n48_bridge_set_probe_clock(b, atomic_clock_read, &now, N48_PROBE_LEASE_TTL_NS);
            inject_h264_params(b, 3840, 2160, 100, 51, 5);
            CHECK(n48_bridge_probe(b, &probe_cfg) == N48_OK, "7H-decode round %u probe", round);
            _Atomic unsigned destroy_sig = 0;
            sim_set_destroy_hook(&k, 200, &destroy_sig);
            struct timer_only_decode_ctx ctx = { b, idr, idr_n, dst, &destroy_sig, -99 };
            pthread_t t;
            pthread_create(&t, NULL, timer_only_decode_fn, &ctx);
            atomic_fetch_add(&now, N48_PROBE_LEASE_TTL_NS + 1000ull);
            pthread_join(t, NULL);
            sim_set_destroy_hook(&k, 0, NULL);
            if (atomic_load(&destroy_sig) > 0) exact_dec_hits++;
            if (ctx.rc != N48_OK) bad_dec++;
            CHECK(n48_bridge_free(b) == N48_OK, "7H-decode round %u free", round);
        }
        st = sim_snapshot(&k);
        CHECK(bad_dec == 0 && exact_dec_hits == 32 && st.double_destroys == 0 && st.double_bofrees == 0 &&
              st.active_sessions == 0 && st.bo_live == 0 && st.vis_free_kib == 81920,
              "7H-decode: 32 deterministic timer-vs-decode races ok (bad=%u hits=%u dd=%u db=%u active=%u bo=%u)",
              bad_dec, exact_dec_hits, st.double_destroys, st.double_bofrees, st.active_sessions, st.bo_live);
        sim_cleanup(&k);
    }

    free(mem);
}

int main(void) {
    test_validators_and_4_compat();
    test_output_contract_and_view_invalidation();
    test_probe_to_frame1_races_and_param_change();
    test_neutral_surface_clear();
    test_av1_probe_and_view_loss();
    test_reaper_concurrency_stress();
    test_active_probe_lease_expiration();
    const int checks = atomic_load(&g_checks), fails = atomic_load(&g_fails);
    printf("vcn_contract_bridge_test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
