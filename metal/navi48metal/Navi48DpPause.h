/* Private, append-only native selector. Byte-identical kernel/Metal copy.
 * No hardware operations. Kernel owns request/resume; producer owns ACK only.
 * Callers serialize these helpers with the session or producer mutex. */
#ifndef NAVI48_DP_PAUSE_H
#define NAVI48_DP_PAUSE_H
#include <stdint.h>
#include <string.h>
#define N48DP_SELECTOR 27u
#define N48DP_CAP_PROTOCOL 1ull
#define N48DP_SLOTS 3u
enum { N48DP_CAPS, N48DP_ATTACH, N48DP_POLL, N48DP_ACK, N48DP_FAULT, N48DP_RELEASE };
enum { N48DP_IDLE, N48DP_REQUESTED, N48DP_ACKED, N48DP_RESUMED, N48DP_FAILED };
enum { N48DP_F_NONE, N48DP_F_STALE, N48DP_F_TIMEOUT, N48DP_F_GPU_UNKNOWN,
       N48DP_F_CPU_MAPPING, N48DP_F_RELEASE, N48DP_F_CLOSED, N48DP_F_PROTOCOL };
typedef struct {
    uint64_t epoch, session, generation, request, deadline_ns;
    uint32_t phase, fault;
    uint64_t flags, reserved;
} n48dp_msg; /* 64 bytes; never changes the existing scan status/query ABI. */
typedef struct { n48dp_msg m; uint32_t attached, retained; } n48dp_gate;
static inline int n48dp_identity(const n48dp_msg *a, const n48dp_msg *b) {
    return a->epoch == b->epoch && a->session == b->session && a->generation == b->generation;
}
static inline int n48dp_token(const n48dp_msg *a, const n48dp_msg *b) {
    return n48dp_identity(a,b) && a->request == b->request;
}
static inline void n48dp_gate_fault(n48dp_gate *g, uint32_t why) {
    if (!g->attached) return;
    if (!g->m.fault) g->m.fault = why ? why : N48DP_F_PROTOCOL;
    g->m.phase = N48DP_FAILED; g->retained = 1;
}
static inline int n48dp_gate_attach(n48dp_gate *g, uint64_t epoch, uint64_t session, uint64_t gen) {
    if (g->attached || !epoch || !session || !gen) return 0;
    memset(g,0,sizeof *g); g->attached=1; g->m.epoch=epoch; g->m.session=session;
    g->m.generation=gen; g->m.flags=N48DP_CAP_PROTOCOL; return 1;
}
static inline int n48dp_gate_request(n48dp_gate *g, const n48dp_msg *owner,
                                     uint64_t now, uint64_t deadline, int cpu_unproven) {
    if (!g->attached || !n48dp_token(&g->m,owner) || g->m.fault ||
        (g->m.phase != N48DP_IDLE && g->m.phase != N48DP_RESUMED) || deadline <= now ||
        g->m.request == UINT64_MAX) return 0;
    if (cpu_unproven) { n48dp_gate_fault(g,N48DP_F_CPU_MAPPING); return 0; }
    ++g->m.request; g->m.deadline_ns=deadline; g->m.phase=N48DP_REQUESTED; return 1;
}
static inline void n48dp_gate_check(n48dp_gate *g, uint64_t now, uint64_t generation) {
    if (!g->attached) return;
    if (generation != g->m.generation) n48dp_gate_fault(g,N48DP_F_STALE);
    if (g->m.phase == N48DP_REQUESTED && now >= g->m.deadline_ns) n48dp_gate_fault(g,N48DP_F_TIMEOUT);
}
static inline int n48dp_gate_ack(n48dp_gate *g, const n48dp_msg *m) {
    if (!g->attached || g->m.phase != N48DP_REQUESTED || m->phase != N48DP_ACKED ||
        m->fault || m->reserved || m->flags != N48DP_CAP_PROTOCOL || !n48dp_token(&g->m,m)) return 0;
    g->m.phase=N48DP_ACKED; return 1;
}
/* Only the coordinator calls this AFTER paired scan ownership + admission handoff.
 * No external control verb can request or resume a transition. */
static inline int n48dp_gate_resume(n48dp_gate *g, const n48dp_msg *m) {
    if (!g->attached || g->m.phase != N48DP_ACKED || g->m.fault || !n48dp_token(&g->m,m)) return 0;
    g->m.phase=N48DP_RESUMED; return 1;
}
enum { N48DP_DONE_NEVER_SUBMITTED, N48DP_DONE_FENCE_SUCCESS, N48DP_DONE_UNKNOWN };
typedef struct { uint64_t ticket; uint32_t attempted; } n48dp_writer;
typedef struct {
    n48dp_msg m;
    n48dp_writer writer[N48DP_SLOTS];
    uint64_t next_ticket;
    uint32_t enabled, paused, ack_sent, retained;
} n48dp_producer;
static inline void n48dp_producer_fault(n48dp_producer *p, uint32_t why) {
    if (!p->enabled) return;
    if (!p->m.fault) p->m.fault=why ? why : N48DP_F_PROTOCOL;
    p->m.phase=N48DP_FAILED; p->paused=1; p->retained=1;
}
static inline int n48dp_producer_attach(n48dp_producer *p, const n48dp_msg *m) {
    if (p->enabled || m->flags != N48DP_CAP_PROTOCOL || m->reserved || m->fault ||
        !m->epoch || !m->session || !m->generation || m->request || m->phase != N48DP_IDLE) return 0;
    memset(p,0,sizeof *p); p->enabled=1; p->m=*m; return 1;
}
/* 1 means verified resume: caller invalidates its damage chain before planning. */
static inline int n48dp_producer_observe(n48dp_producer *p, const n48dp_msg *m, uint64_t now) {
    if (!p->enabled || p->m.fault) return 0;
    if (!n48dp_identity(&p->m,m) || m->reserved || m->flags != N48DP_CAP_PROTOCOL ||
        m->request < p->m.request || m->request > p->m.request + 1) {
        n48dp_producer_fault(p,N48DP_F_STALE); return 0;
    }
    if (m->phase == N48DP_FAILED || m->fault) { n48dp_producer_fault(p,m->fault); return 0; }
    if (m->phase == N48DP_REQUESTED) {
        if (!m->request || (m->request == p->m.request && !p->paused)) {
            n48dp_producer_fault(p,N48DP_F_PROTOCOL); return 0;
        }
        if (m->request != p->m.request) p->ack_sent=0;
        p->m=*m; p->paused=1;
        if (now >= m->deadline_ns) n48dp_producer_fault(p,N48DP_F_TIMEOUT);
    } else if (m->phase == N48DP_ACKED) {
        if (!p->paused || !p->ack_sent || !n48dp_token(&p->m,m)) n48dp_producer_fault(p,N48DP_F_PROTOCOL);
    } else if (m->phase == N48DP_RESUMED) {
        if (!p->paused && n48dp_token(&p->m,m) && p->m.phase == N48DP_RESUMED) return 0;
        if (!p->paused || !p->ack_sent || !n48dp_token(&p->m,m)) { n48dp_producer_fault(p,N48DP_F_PROTOCOL); return 0; }
        p->m=*m; p->paused=0; return 1;
    } else if (m->phase != N48DP_IDLE || p->paused || m->request) n48dp_producer_fault(p,N48DP_F_PROTOCOL);
    return 0;
}
static inline uint64_t n48dp_writer_plan(n48dp_producer *p, unsigned slot) {
    if (!p->enabled || p->paused || p->m.fault || slot >= N48DP_SLOTS || p->writer[slot].ticket) return 0;
    if (p->next_ticket == UINT64_MAX) { n48dp_producer_fault(p,N48DP_F_PROTOCOL); return 0; }
    p->writer[slot].ticket=++p->next_ticket; p->writer[slot].attempted=0; return p->next_ticket;
}
static inline int n48dp_writer_attempt(n48dp_producer *p, unsigned slot, uint64_t ticket) {
    if (!p->enabled || p->m.fault || p->retained || slot >= N48DP_SLOTS || !ticket || p->writer[slot].ticket != ticket || p->writer[slot].attempted) {
        n48dp_producer_fault(p,N48DP_F_PROTOCOL); return 0;
    }
    p->writer[slot].attempted=1; return 1; /* permitted while draining: encoded before pause */
}
/* Error callbacks can run before the final fence/completion. Retain synchronously
 * before delivering them; do not consume the ticket or pretend the GPU finished. */
static inline int n48dp_writer_uncertain(n48dp_producer *p, unsigned slot, uint64_t ticket) {
    if (!p->enabled || slot >= N48DP_SLOTS || !ticket || p->writer[slot].ticket != ticket || !p->writer[slot].attempted) {
        n48dp_producer_fault(p,N48DP_F_PROTOCOL); return 0;
    }
    n48dp_producer_fault(p,N48DP_F_GPU_UNKNOWN); return 1;
}
/* Called only at the final serialized completion, not merely when a fence callback
 * enqueues it. An attempted submit + any non-success result stays pinned forever. */
static inline int n48dp_writer_complete(n48dp_producer *p, unsigned slot, uint64_t ticket, unsigned proof) {
    if (!p->enabled || slot >= N48DP_SLOTS || !ticket || p->writer[slot].ticket != ticket) {
        n48dp_producer_fault(p,N48DP_F_PROTOCOL); return 0;
    }
    if ((p->writer[slot].attempted && proof != N48DP_DONE_FENCE_SUCCESS) ||
        (!p->writer[slot].attempted && proof != N48DP_DONE_NEVER_SUBMITTED)) { n48dp_producer_fault(p,N48DP_F_GPU_UNKNOWN); return 0; }
    p->writer[slot].ticket=0; p->writer[slot].attempted=0; return 1;
}
static inline int n48dp_producer_ack(n48dp_producer *p, uint64_t now, n48dp_msg *out) {
    if (!p->enabled || !p->paused || p->ack_sent || p->m.fault || p->m.phase != N48DP_REQUESTED) return 0;
    if (now >= p->m.deadline_ns) { n48dp_producer_fault(p,N48DP_F_TIMEOUT); return 0; }
    for (unsigned i=0; i<N48DP_SLOTS; ++i) if (p->writer[i].ticket) return 0;
    *out=p->m; out->phase=N48DP_ACKED; return 1; /* set ack_sent ONLY after successful native ACK */
}
#endif
