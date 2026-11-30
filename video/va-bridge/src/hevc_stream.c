/* SPDX-License-Identifier: MIT
 * HEVC decoded picture buffer and reference picture set (ITU-T H.265 8.3.2) for the kernel's picture request.
 */
#include "hevc_stream.h"
#include <stdlib.h>
#include <string.h>

#define SLOTS 17u
struct entry { uint8_t valid, long_term; int32_t poc; };
struct n48_hevc {
    struct entry e[SLOTS], next[SLOTS];
    uint64_t fence;
    int pending;
};

struct n48_hevc *n48_hevc_new(void) { return calloc(1, sizeof(struct n48_hevc)); }
void n48_hevc_free(struct n48_hevc *h) { free(h); }
void n48_hevc_commit(struct n48_hevc *h) { if (h && h->pending) { memcpy(h->e, h->next, sizeof h->e); h->pending = 0; } }
void n48_hevc_cancel(struct n48_hevc *h) { if (h) h->pending = 0; }
void n48_hevc_reset(struct n48_hevc *h) { if (h) { memset(h->e, 0, sizeof h->e); h->pending = 0; } }

static int find(const struct entry *e, unsigned slots, int32_t poc, int full, uint32_t max_lsb) {
    for (unsigned i = 0; i < slots; ++i)
        if (e[i].valid && (full ? e[i].poc == poc : (uint32_t)(e[i].poc & (int32_t)(max_lsb - 1)) == (uint32_t)poc)) return (int)i;
    return -1;
}

int n48_hevc_prepare(struct n48_hevc *h, const struct n48_hevc_in *in, struct n48v_create *config,
                     struct n48v_decode *req, unsigned *missing) {
    if (!h || !in || !config || !req || !missing) return 0;
    h->pending = 0;
    *missing = 0;
    memset(req, 0, sizeof *req);
    memset(config, 0, sizeof *config);
    if (in->nal_type > 21 || (in->nal_type > 9 && in->nal_type < 16) || in->n_before > 16 || in->n_after > 16 ||
        in->n_foll > 16 || in->n_lt_curr > 16 || in->n_lt_foll > 16 || !in->max_poc_lsb ||
        (in->max_poc_lsb & (in->max_poc_lsb - 1)) || in->pic.sps_max_dec_pic_buffering_minus1 > 15) return 0;
    const unsigned slots = (unsigned)in->pic.sps_max_dec_pic_buffering_minus1 + 2u; /* its references + this picture */
    /* Profile 1 = Main (8 bit), 2 = Main10 (kernel 0.0.942+). */
    if (in->pic.bit_depth_luma_minus8 != in->pic.bit_depth_chroma_minus8 ||
        (in->pic.bit_depth_luma_minus8 != 0 && in->pic.bit_depth_luma_minus8 != 2)) return 0;
    *config = (struct n48v_create){N48V_VERSION, N48V_CODEC_HEVC, in->width, in->height,
                                   in->pic.bit_depth_luma_minus8 ? 2u : 1u, 0, slots, 0};
    struct entry *e = h->e;
    struct entry cleared[SLOTS];
    /* IDR and BLA pictures start a new coded video sequence: nothing before them is a reference. */
    if (in->nal_type >= 16 && in->nal_type <= 20) { memset(cleared, 0, sizeof cleared); e = cleared; }
    struct n48v_hevc *p = (struct n48v_hevc *)(void *)&req->pic;
    _Static_assert(sizeof(struct n48v_hevc) <= sizeof req->pic, "HEVC picture fits the request");
    *p = in->pic;
    memset(p->refs, 0, sizeof p->refs);
    memset(p->st_before, N48V_HEVC_NONE, sizeof p->st_before);
    memset(p->st_after, N48V_HEVC_NONE, sizeof p->st_after);
    memset(p->lt_curr, N48V_HEVC_NONE, sizeof p->lt_curr);
    uint8_t keep[SLOTS] = {0}, place[SLOTS];
    unsigned count = 0;
    /* Order of the list as AMD's driver builds it: short-term before, after, following, long-term current, following. */
    const struct { const int32_t *poc; const uint8_t *msb; unsigned n; uint8_t *set; int lt; } group[5] = {
        {in->before, NULL, in->n_before, p->st_before, 0}, {in->after, NULL, in->n_after, p->st_after, 0},
        {in->foll, NULL, in->n_foll, NULL, 0}, {in->lt_curr, in->lt_curr_msb, in->n_lt_curr, p->lt_curr, 1},
        {in->lt_foll, in->lt_foll_msb, in->n_lt_foll, NULL, 1}};
    for (unsigned g = 0; g < 5; ++g) {
        unsigned in_set = 0;
        for (unsigned i = 0; i < group[g].n; ++i) {
            const int slot = find(e, slots, group[g].poc[i], !group[g].lt || group[g].msb[i], in->max_poc_lsb);
            if (slot < 0) { if (group[g].set) ++*missing; continue; }
            if (!keep[slot]) {
                if (count >= 16) return 0;
                keep[slot] = 1; place[slot] = (uint8_t)count;
                p->refs[count].poc = e[slot].poc; p->refs[count].slot = (uint8_t)slot;
                p->refs[count].long_term = (uint8_t)group[g].lt;
                ++count;
            }
            if (group[g].set && in_set < 8) group[g].set[in_set++] = place[slot];
        }
    }
    unsigned slot = 0;
    while (slot < slots && keep[slot]) ++slot;
    if (slot >= slots) return 0; /* more references than the stream's own buffering allows */
    p->slot = slot;
    p->poc = in->poc;
    p->ref_count = count;
    req->version = N48V_VERSION;
    req->fence = h->fence + 1;
    memset(h->next, 0, sizeof h->next);
    for (unsigned i = 0; i < slots; ++i) if (keep[i]) { h->next[i] = e[i]; h->next[i].long_term = p->refs[place[i]].long_term; }
    h->next[slot] = (struct entry){1, 0, in->poc};
    h->fence++;
    h->pending = 1;
    return 1;
}
