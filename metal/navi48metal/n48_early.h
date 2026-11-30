// n48_early.h (Metal 125): the pure rules of the DP private-copy path's EARLY slot plan and of the bounded PLAN WAIT. No Vulkan, no ObjC, no locking.
// The bundle (Navi48Device.m, n48s_plan) calls these under its scanout mutex; tests/test-m125-early.c checks them on the host, with a model
// checker that walks every reachable state of (kernel front / pending flip, slots in flight).
//
// WHY (card, 16 Nov 2026, WindowServer's cblog under a window-drag load, n1/cbl_parse.py): WindowServer makes one frame per refresh (160 a second),
// most of them as TWO command buffers for the same display surface (final-GPUPass, then a composite pass 0.25 ms later). Of 3232 frames in 20 s only
// 52 % were shown complete, 24 % were shown without their second pass and 23 % not at all. Half of the refused slot plans happened with NO slot in
// flight: the kernel's paired status marks every slot not REUSABLE while a flip is pending (n48dppair::reusable), i.e. from the moment a PRESENT
// returns until the next vertical blank, and the bundle asked for REUSABLE at plan time.
//
// But on the private-copy path the bundle's three slots are STAGING buffers: the display never scans them. The kernel's PRESENT(slot) copies staging
// slot i into ITS buffer i and flips to it, and it already waits (bounded) until its buffer i is free: no flip pending, i not the front. So a staging
// slot may be planned while a flip is pending, PROVIDED the kernel's buffer i is certain to become free without any further present:
//     i is not in flight in the bundle, and i is not the slot that WILL BE FRONT:  L = the pending slot when a flip is pending, else the front.
// Invariant (model-checked): no slot in flight ever equals L. A present of slot j makes L = j, and j was in flight, so every other slot in flight
// still differs from L; a latch does not change L; a plan picks i != L. Hence at every PRESENT(i), once the pending flip has latched, front != i.
// A slot that could equal the front at its present with nothing pending would wait 400 ms in the kernel and then FAIL the display output closed
// (dp_late_pure.h: "the fence done but the slot not free = fatal"): that is the one thing this rule must never allow.
//
// Levels (switch file, see n48pe_parse):
//   0  off: the kernel's flags stand, exactly as before Metal 125.
//   1  while a flip is pending, the slot that is neither front nor pending may be planned (the PRESENT of such a slot already happens today: a slot
//      planned before another frame's flip; kernel line "dp frame PRESENT waits for slot 0 (flags 0 front 1 pending 2)").
//   2  as 1, and the FRONT slot too while a flip is pending (it stops being the front when that flip latches).
// PLAN WAIT (level 2 only): when no slot can be planned and at least one is in flight, the plan waits up to W ms for the present queue to release
// one, instead of dropping the frame. It runs on the Metal queue's own submit thread (not WindowServer's thread). A guard switches the waiting off
// for a second after N48PW_TRIP waits in a row that ended without a slot, so a broken wake-up path costs a bounded amount of time, never a stall.
#ifndef N48_EARLY_H
#define N48_EARLY_H
#include <stdint.h>
#include "n48_dispflip.h"

#define N48PE_FILE_TRIAL "/private/tmp/n48m-early"       // gone at every boot: a boot always starts on the old rule unless the KEEP file exists
#define N48PE_FILE_KEEP  "/private/var/tmp/n48m-early"   // survives boots (made only after the card trial)
#define N48PE_WAIT_MAX_MS 4
#define N48PE_SLOT_PENDING (1u << 0)   // == N48N_SCANSLOT_PENDING
#define N48PE_SLOT_INUSE   (1u << 1)   // == N48N_SCANSLOT_INUSE

typedef struct { int level, wait_ms; } n48pe_mode_t;

// File content -> mode. "L" or "L W": L = one digit 0..2, W = wait in ms 0..4 (decimal, at most 2 digits); white space around and between.
// Anything else (empty, text, a level above 2, a wait above 4, extra characters) is OFF {0, 0}. A wait needs level 2.
static inline n48pe_mode_t n48pe_parse(const char *buf, int n) {
    n48pe_mode_t off = { 0, 0 }, m = { 0, 0 }; int i = 0;
    #define N48PE_WS(c) ((c) == ' ' || (c) == '\t' || (c) == '\n' || (c) == '\r')
    while (i < n && N48PE_WS(buf[i])) i++;
    if (i >= n || buf[i] < '0' || buf[i] > '2') return off;
    m.level = buf[i++] - '0';
    if (i < n && !N48PE_WS(buf[i]) && buf[i] != 0) return off;
    while (i < n && N48PE_WS(buf[i])) i++;
    if (i < n && buf[i] >= '0' && buf[i] <= '9') {
        int v = 0, nd = 0;
        while (i < n && buf[i] >= '0' && buf[i] <= '9' && nd < 2) { v = v * 10 + (buf[i] - '0'); i++; nd++; }
        if (v > N48PE_WAIT_MAX_MS) return off;
        m.wait_ms = v;
    }
    while (i < n && (N48PE_WS(buf[i]) || buf[i] == 0)) i++;
    #undef N48PE_WS
    if (i != n) return off;
    if (m.level < 2) m.wait_ms = 0;
    return m;
}

// The kernel names slots by ITS ids; sid[i] is the kernel id of the bundle's slot i. Returns the local index, -1 for "no slot" (no_slot), -2 when the
// kernel named a slot that is none of ours (the rule then changes nothing).
static inline int n48pe_local(const uint32_t sid[N48DF_MAX_SLOTS], int nslots, uint32_t kernel_slot, uint32_t no_slot) {
    if (kernel_slot == no_slot) return -1;
    for (int i = 0; i < nslots && i < N48DF_MAX_SLOTS; i++) if (sid[i] == kernel_slot) return i;
    return -2;
}

// in[] = the kernel's status flags per local slot; out[] = the flags the slot plan may use (N48DF_SLOT_REUSABLE = may be planned, provided the bundle
// does not have it in flight: n48df_pick_avoid checks that). front / pending: local indexes from n48pe_local.
// Nothing changes unless a flip is pending and everything is consistent; then the pending slot is never plannable, the third slot is plannable when
// the kernel does not report it PENDING or INUSE, and the front is plannable at level 2.
static inline void n48pe_flags(int level, int nslots, int front, int pending, const uint32_t in[N48DF_MAX_SLOTS], uint32_t out[N48DF_MAX_SLOTS]) {
    for (int i = 0; i < N48DF_MAX_SLOTS; i++) out[i] = in[i];
    if (level < 1 || nslots != N48DF_MAX_SLOTS) return;
    if (pending < 0 || pending >= nslots || front < -1 || front >= nslots || front == pending) return;   // no flip pending (the kernel's flags are right), or an inconsistent answer
    for (int i = 0; i < nslots; i++) {
        if (i == pending) out[i] = in[i] & ~N48DF_SLOT_REUSABLE;
        else if (i == front) { if (level >= 2) out[i] = in[i] | N48DF_SLOT_REUSABLE; }
        else if (!(in[i] & (N48PE_SLOT_PENDING | N48PE_SLOT_INUSE))) out[i] = in[i] | N48DF_SLOT_REUSABLE;
    }
}

// Would n48df_pick_avoid find a slot with these flags? (No side effect: the real pick counts a drop when it fails.)
static inline int n48pe_any(const n48df_t *s, const uint32_t fl[N48DF_MAX_SLOTS], int avoid) {
    if (s->state != N48DF_ACTIVE) return 0;
    for (int i = 0; i < s->nslots; i++) if (!s->inflight[i] && !s->pin[i] && i != avoid && (fl[i] & N48DF_SLOT_REUSABLE)) return 1;
    return 0;
}

// ---- the bounded plan wait ----
#define N48PW_TRIP 8                       // waits in a row that ended without a slot
#define N48PW_OFF_NS 1000000000ull         // ... switch the waiting off for this long
typedef struct {
    uint32_t useless; uint64_t off_until;
    uint64_t waits, got, timeouts, trips, wait_ns, max_ns;      // counters
    uint64_t early_picks, early_front;                          // plans that took a slot the kernel's own flags refused; of those, the front slot (level 2)
} n48pw_t;
// How long this plan may wait (ns); 0 = do not wait. inflight = slots of this display in flight (only their release can help).
static inline uint64_t n48pw_budget(const n48pw_t *w, n48pe_mode_t m, int inflight, uint64_t now) {
    if (m.level < 2 || m.wait_ms < 1 || inflight < 1 || now < w->off_until) return 0;
    return (uint64_t)(m.wait_ms > N48PE_WAIT_MAX_MS ? N48PE_WAIT_MAX_MS : m.wait_ms) * 1000000ull;
}
// One wait ended: got = a slot can be planned now; waited = how long it took.
static inline void n48pw_result(n48pw_t *w, int got, uint64_t waited, uint64_t now) {
    w->waits++; w->wait_ns += waited; if (waited > w->max_ns) w->max_ns = waited;
    if (got) { w->got++; w->useless = 0; return; }
    w->timeouts++;
    if (++w->useless >= N48PW_TRIP) { w->useless = 0; w->trips++; w->off_until = now + N48PW_OFF_NS; }
}
#endif
