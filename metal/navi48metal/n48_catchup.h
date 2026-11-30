/* roadmap-4k160 Metal 54: the display CATCH-UP (pure: no Objective-C, no Vulkan; host test tests/test-m54catchup.c).
 *
 * A WindowServer command buffer that wrote a display surface takes a scanout slot when it is finished; when no slot is free the frame
 * is DROPPED (n48_dispflip.h: "the next frame catches up"). That holds only while frames keep coming. When the dropped frame is the last
 * one WindowServer draws (a window stops moving, a scroll ends), nothing ever shows it: the screen keeps an OLDER frame until something
 * else redraws. On the 4K display the present path is the slow one (a scaled copy, a 33 MB staging copy and the kernel's own 33 MB copy
 * per frame), so more than half of the frames are dropped there (12 Nov: 950 + 714 presentable frames per 10 s, 684 presented).
 *
 * The catch-up remembers the NEWEST dropped presentable frame of each display (its surface, how it was written, its place in the frame
 * order) and, as soon as a slot is free again, sends one more command buffer that only presents that surface. Rules:
 *   - a later frame that does get a slot makes the remembered one unnecessary (taken);
 *   - the remembered frame keeps the sequence number it was dropped with, so the existing stale / superseded rules order it against
 *     every frame that was submitted after it: it can never be shown after a newer one;
 *   - a catch-up that is still in flight when a newer frame THAT WRITES THE SAME SURFACE is dropped is cancelled (it would show a state
 *     of that surface the newer command buffer is completing, e.g. the first of two passes); the newer one follows. A newer dropped
 *     frame on ANOTHER surface cancels nothing: under sustained load every catch-up would otherwise be cancelled by the next drop and
 *     the display would show nothing at all;
 *   - it is retried a bounded number of times and forgotten when it is too old.
 * The caller serializes access.
 */
#ifndef N48_CATCHUP_H
#define N48_CATCHUP_H
#include <stdint.h>
#include <string.h>
#define N48CU_INST 3                       /* 0 = the DisplayPort display, 1 / 2 = the other display machines */
#define N48CU_MAX_TRIES 100u               /* attempts that found no slot again */
#define N48CU_RETRY_NS 3000000ull          /* between two attempts */
#define N48CU_STALE_NS 2000000000ull       /* a dropped frame older than this is no longer shown */
typedef struct { int valid; uint64_t seq, t; uint32_t mask, tries, sid; } n48cu_pend;   /* sid = the surface the frame wrote (0 = unknown) */
typedef struct {
    n48cu_pend pend[N48CU_INST];
    int inflight[N48CU_INST], cancel[N48CU_INST]; uint32_t inflight_sid[N48CU_INST];
    uint64_t noted, replaced, taken, started, presented, cancelled, noslot, gaveup, expired;
} n48cu;
static inline int n48cu_inst_ok(int inst) { return inst >= 0 && inst < N48CU_INST; }
/* A presentable frame of `inst` got no slot. Returns 1 = remembered (the caller keeps its surface and schedules an attempt). */
static inline int n48cu_note(n48cu *c, int inst, uint64_t seq, uint64_t now, uint32_t mask, uint32_t sid) {
    if (!c || !n48cu_inst_ok(inst) || !seq) return 0;
    n48cu_pend *p = &c->pend[inst];
    if (p->valid && p->seq >= seq) return 0;                 /* something at least as new is already remembered */
    if (p->valid) c->replaced++;
    *p = (n48cu_pend){ 1, seq, now, mask, 0, sid };
    c->noted++;
    if (c->inflight[inst] && sid && c->inflight_sid[inst] == sid) c->cancel[inst] = 1;   /* the catch-up on its way snapshots the surface this newer frame is completing */
    return 1;
}
/* A catch-up attempt (sequence `seq`, already tried `tries` times) found no slot again. Returns 1 = remembered again. */
static inline int n48cu_renote(n48cu *c, int inst, uint64_t seq, uint64_t t0, uint32_t mask, uint32_t tries, uint32_t sid) {
    if (!c || !n48cu_inst_ok(inst) || !seq) return 0;
    c->noslot++;
    n48cu_pend *p = &c->pend[inst];
    if (p->valid && p->seq >= seq) return 0;                 /* a newer dropped frame took its place meanwhile */
    if (tries + 1u > N48CU_MAX_TRIES) { c->gaveup++; return 0; }
    *p = (n48cu_pend){ 1, seq, t0, mask, tries + 1u, sid };
    return 1;
}
/* A frame of `inst` that is not a catch-up took a slot: it is newer than anything remembered. */
static inline void n48cu_taken(n48cu *c, int inst) {
    if (!c || !n48cu_inst_ok(inst)) return;
    if (c->pend[inst].valid) { c->pend[inst].valid = 0; c->taken++; }
}
/* Time for an attempt? 1 = start one now (*out = what to present; the display is marked in flight). */
static inline int n48cu_take(n48cu *c, int inst, uint64_t now, n48cu_pend *out) {
    if (!c || !n48cu_inst_ok(inst) || c->inflight[inst] || !c->pend[inst].valid) return 0;
    n48cu_pend *p = &c->pend[inst];
    if (now >= p->t && now - p->t > N48CU_STALE_NS) { p->valid = 0; c->expired++; return 0; }
    if (out) *out = *p;
    p->valid = 0; c->inflight[inst] = 1; c->inflight_sid[inst] = p->sid; c->cancel[inst] = 0; c->started++;
    return 1;
}
/* The attempt's command buffer finished planning: got = it carries a slot (stays in flight until n48cu_done); 0 = it carries none. */
static inline void n48cu_planned(n48cu *c, int inst, int got) {
    if (!c || !n48cu_inst_ok(inst) || got) return;
    c->inflight[inst] = 0; c->cancel[inst] = 0;
}
/* The attempt's slot copy ended. Returns 1 = it was cancelled: complete it as a stale frame (the slot is released, nothing is shown). */
static inline int n48cu_done(n48cu *c, int inst) {
    if (!c || !n48cu_inst_ok(inst) || !c->inflight[inst]) return 0;
    const int cancelled = c->cancel[inst];
    c->inflight[inst] = 0; c->cancel[inst] = 0;
    if (cancelled) c->cancelled++; else c->presented++;
    return cancelled;
}
#endif
