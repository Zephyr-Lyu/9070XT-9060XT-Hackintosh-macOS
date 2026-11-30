#pragma once
#include <stdint.h>
#include <errno.h>
#include "n48_scanabi.h"
#include "n48_dispflip.h"
// Mutex-owned, per-display grace period. A mode lease rejects all scanout calls
// briefly. Never release or reacquire buffers on that transient response.
// Unknown errors and a stuck lease retain the existing fail-closed behavior.
typedef struct { uint64_t since; int waiting; } n48mb_t;
static inline int n48mb_wait(n48mb_t *s, int permitted, int active, int rc, uint64_t now) {
    if (!permitted || !active || rc != -EBUSY) {
        s->waiting = 0; s->since = 0; return 0;
    }
    if (!s->waiting) { s->waiting = 1; s->since = now; }
    return now >= s->since && now - s->since < 5000000000ull;
}
// Preserve the original HDMI-instance-2 policy for existing callers.
static inline int n48mb_defer(n48mb_t *s, int inst, int active, int rc, uint64_t now) {
    return n48mb_wait(s, inst == 2, active, rc, now);
}
// Ordinary DP scanout shares the topology reservation with HDMI. Its STATUS
// and PRESENT calls must share this same deadline. The negotiated DP pause /
// private-frame protocols keep their own handling; ordinary_dp excludes both.
static inline int n48mb_display_defer(n48mb_t *s, n48df_t *sm, int inst,
                                      int ordinary_dp, int rc, uint64_t now) {
    const int permitted = inst == 2 || (inst == 0 && ordinary_dp);
    if (!n48mb_wait(s, permitted, sm->state == N48DF_ACTIVE, rc, now)) return 0;
    // A STATUS refusal skips copy planning, so changes to the source may not
    // reach our damage chain. Preserve slots/pins and request a full copy on
    // the next fresh plan. Already submitted GPU work is never retried here.
    if (inst == 0) sm->carry_full = 1;
    return 1;
}
static inline int n48mb_display_present_result(n48mb_t *s, n48df_t *sm, int inst,
                                               int ordinary_dp, int rc, uint64_t now) {
    if (n48mb_display_defer(s, sm, inst, ordinary_dp, rc, now)) {
        sm->drops++; return 0; // not presented; retain acquisition and registered slots
    }
    return n48df_present_result(sm, rc);
}

static inline int n48mb_present_result(n48mb_t *s, n48df_t *sm, int inst, int rc, uint64_t now) {
    if (n48mb_defer(s, inst, sm->state == N48DF_ACTIVE, rc, now)) {
        sm->drops++; return 0; // not presented; preserve acquisition for next FULL copy
    }
    return n48df_present_result(sm, rc);
}
