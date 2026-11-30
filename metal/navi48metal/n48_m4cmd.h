/* Metal 51: preparatory command/allocator state machine, with no GPU operations.
 * The caller serializes access and retains the allocator until holds_allocator is
 * cleared. This header alone does not implement or expose Metal command objects.
 */
#ifndef N48_M4CMD_H
#define N48_M4CMD_H
#include <stdint.h>
#include <string.h>

enum n48m4cmd_state {
    N48M4CMD_IDLE = 0, N48M4CMD_RECORDING, N48M4CMD_ENDED,
    N48M4CMD_SUBMITTED, N48M4CMD_COMPLETE, N48M4CMD_FAILED
};
enum n48m4cmd_error {
    N48M4CMD_OK = 0, N48M4CMD_BAD_STATE, N48M4CMD_ACTIVE_ENCODER,
    N48M4CMD_ALLOCATOR_BUSY, N48M4CMD_GENERATION, N48M4CMD_EXHAUSTED,
    N48M4CMD_ABORTED, N48M4CMD_GPU_FAILED, N48M4CMD_COMPLETION_UNKNOWN,
    N48M4CMD_UNSUPPORTED
};
enum n48m4cmd_completion {
    N48M4CMD_COMPLETE_OK = 0,
    N48M4CMD_COMPLETE_FAILED,  /* Metal 51: failure with GPU retirement confirmed. */
    N48M4CMD_COMPLETE_UNKNOWN /* Metal 51: no retirement proof; keep allocator pinned. */
};
typedef struct n48m4cmd n48m4cmd;
typedef struct {
    uint64_t generation, outstanding;
    n48m4cmd *recording; /* Metal 51: SDK permits one active recording per allocator. */
} n48m4allocator;
struct n48m4cmd {
    enum n48m4cmd_state state;
    enum n48m4cmd_error error;
    n48m4allocator *allocator;
    uint64_t allocator_generation;
    int holds_allocator, recording, encoder_active, submitted, uncertain;
};

/* Metal 51: initialization is for new objects only, never a reset of live state. */
static inline void n48m4allocator_init(n48m4allocator *a) {
    if (a) { a->generation = 1; a->outstanding = 0; a->recording = NULL; }
}
static inline void n48m4cmd_init(n48m4cmd *c) { if (c) memset(c, 0, sizeof(*c)); }
static inline enum n48m4cmd_error n48m4allocator_reset(n48m4allocator *a) {
    if (!a || !a->generation) return N48M4CMD_GENERATION;
    if (a->outstanding || a->recording) return N48M4CMD_ALLOCATOR_BUSY;
    if (a->generation == UINT64_MAX) return N48M4CMD_EXHAUSTED;
    a->generation++;
    return N48M4CMD_OK;
}
/* Metal 51: the first failure stays observable even if a later GPU callback can
 * finally prove retirement. Failed objects require replacement, not silent reuse. */
static inline enum n48m4cmd_error n48m4cmd_fail(n48m4cmd *c, enum n48m4cmd_error error) {
    if (!c) return N48M4CMD_BAD_STATE;
    if (error <= N48M4CMD_OK || error > N48M4CMD_UNSUPPORTED) error = N48M4CMD_BAD_STATE;
    if (c->error == N48M4CMD_OK) c->error = error;
    c->state = N48M4CMD_FAILED;
    return c->error;
}
static inline int n48m4cmd_owner_valid(const n48m4cmd *c) {
    return c && c->holds_allocator && c->allocator && c->allocator_generation &&
           c->allocator_generation == c->allocator->generation;
}
static inline int n48m4cmd_can_record(const n48m4cmd *c) {
    return n48m4cmd_owner_valid(c) && c->state == N48M4CMD_RECORDING &&
           c->error == N48M4CMD_OK && !c->submitted && c->recording && c->allocator->recording == c;
}
/* Metal 51: a reusable public wrapper may replace a submitted token with a new
 * token, while callbacks retain/capture the OLD token itself, never wrapper.current.
 * begin(a, old_token) still refuses reuse of in-flight recording/storage. */
static inline int n48m4cmd_can_rebegin(const n48m4cmd *c) {
    if (!c || c->error != N48M4CMD_OK || c->recording || c->encoder_active || c->uncertain) return 0;
    if (c->state == N48M4CMD_SUBMITTED) return c->submitted && n48m4cmd_owner_valid(c);
    return c->state == N48M4CMD_COMPLETE && !c->submitted && !c->holds_allocator && !c->allocator;
}
static inline enum n48m4cmd_error n48m4cmd_begin(n48m4allocator *a, n48m4cmd *c) {
    if (!c) return N48M4CMD_BAD_STATE;
    if (c->holds_allocator || c->recording || c->submitted || c->encoder_active || c->error != N48M4CMD_OK ||
        (c->state != N48M4CMD_IDLE && c->state != N48M4CMD_COMPLETE))
        return n48m4cmd_fail(c, N48M4CMD_BAD_STATE);
    if (!a || !a->generation) return n48m4cmd_fail(c, N48M4CMD_GENERATION);
    if (a->recording) return n48m4cmd_fail(c, N48M4CMD_ALLOCATOR_BUSY);
    if (a->outstanding == UINT64_MAX) return n48m4cmd_fail(c, N48M4CMD_EXHAUSTED);
    a->outstanding++;
    c->allocator = a; c->allocator_generation = a->generation;
    a->recording = c; c->recording = 1;
    c->holds_allocator = 1; c->state = N48M4CMD_RECORDING;
    c->encoder_active = 0; c->submitted = 0; c->uncertain = 0;
    return N48M4CMD_OK;
}
static inline enum n48m4cmd_error n48m4cmd_encoder_begin(n48m4cmd *c) {
    if (!n48m4cmd_owner_valid(c)) return n48m4cmd_fail(c, N48M4CMD_GENERATION);
    if (c->encoder_active) return n48m4cmd_fail(c, N48M4CMD_ACTIVE_ENCODER);
    if (!n48m4cmd_can_record(c))
        return n48m4cmd_fail(c, N48M4CMD_BAD_STATE);
    c->encoder_active = 1;
    return N48M4CMD_OK;
}
static inline enum n48m4cmd_error n48m4cmd_encoder_end(n48m4cmd *c) {
    if (!n48m4cmd_owner_valid(c)) return n48m4cmd_fail(c, N48M4CMD_GENERATION);
    if (!c->encoder_active || c->submitted || !c->recording || c->allocator->recording != c ||
        (c->state != N48M4CMD_RECORDING && c->state != N48M4CMD_FAILED))
        return n48m4cmd_fail(c, N48M4CMD_BAD_STATE);
    /* Metal 51: allow an errored encoder to close for cleanup; never erase error. */
    c->encoder_active = 0;
    return c->error;
}
/* Metal 51: each encoder retains its recording token and owns this close flag.
 * An old encoder must not become usable again when another encoder starts. */
typedef struct { int ended; } n48m4encoder;
static inline void n48m4encoder_init(n48m4encoder *e) { if (e) e->ended = 0; }
static inline int n48m4encoder_usable(const n48m4cmd *c, const n48m4encoder *e) {
    return e && !e->ended && n48m4cmd_can_record(c) && c->encoder_active;
}
static inline enum n48m4cmd_error n48m4encoder_close(n48m4cmd *c, n48m4encoder *e) {
    if (!e || e->ended) return n48m4cmd_fail(c, N48M4CMD_BAD_STATE);
    e->ended = 1;
    return n48m4cmd_encoder_end(c);
}
static inline enum n48m4cmd_error n48m4cmd_end(n48m4cmd *c) {
    if (!n48m4cmd_owner_valid(c)) return n48m4cmd_fail(c, N48M4CMD_GENERATION);
    if (c->encoder_active) return n48m4cmd_fail(c, N48M4CMD_ACTIVE_ENCODER);
    if (!c->recording || c->allocator->recording != c || c->submitted ||
        (c->state != N48M4CMD_RECORDING && c->state != N48M4CMD_FAILED))
        return n48m4cmd_fail(c, N48M4CMD_BAD_STATE);
    /* Metal 51: ending a failed recording frees the allocator's encoding slot,
     * while its outstanding storage remains pinned until explicit abort/retirement. */
    c->allocator->recording = NULL; c->recording = 0;
    c->state = c->error == N48M4CMD_OK ? N48M4CMD_ENDED : N48M4CMD_FAILED;
    return c->error;
}
static inline enum n48m4cmd_error n48m4cmd_commit(n48m4cmd *c) {
    if (!n48m4cmd_owner_valid(c)) return n48m4cmd_fail(c, N48M4CMD_GENERATION);
    if (c->state != N48M4CMD_ENDED || c->error != N48M4CMD_OK || c->recording || c->encoder_active || c->submitted)
        return n48m4cmd_fail(c, N48M4CMD_BAD_STATE);
    c->submitted = 1; c->state = N48M4CMD_SUBMITTED;
    return N48M4CMD_OK;
}
/* Metal 51: only this helper decrements outstanding, once. A generation mismatch
 * or corrupt count cannot release storage from an unrelated allocator generation. */
static inline enum n48m4cmd_error n48m4cmd_release(n48m4cmd *c) {
    if (!n48m4cmd_owner_valid(c)) return n48m4cmd_fail(c, N48M4CMD_GENERATION);
    if (!c->allocator->outstanding) return n48m4cmd_fail(c, N48M4CMD_BAD_STATE);
    if (c->recording) {
        if (c->allocator->recording != c) return n48m4cmd_fail(c, N48M4CMD_GENERATION);
        c->allocator->recording = NULL; c->recording = 0;
    }
    c->allocator->outstanding--;
    c->holds_allocator = 0; c->allocator = NULL;
    c->encoder_active = 0; c->submitted = 0; c->uncertain = 0;
    return N48M4CMD_OK;
}
static inline enum n48m4cmd_error n48m4cmd_abort(n48m4cmd *c) {
    if (!n48m4cmd_owner_valid(c)) return n48m4cmd_fail(c, N48M4CMD_GENERATION);
    if (c->submitted || c->uncertain) return n48m4cmd_fail(c, N48M4CMD_BAD_STATE);
    n48m4cmd_fail(c, N48M4CMD_ABORTED);
    (void)n48m4cmd_release(c);
    return c->error;
}
static inline enum n48m4cmd_error n48m4cmd_complete(n48m4cmd *c, enum n48m4cmd_completion completion) {
    if (!n48m4cmd_owner_valid(c)) return n48m4cmd_fail(c, N48M4CMD_GENERATION);
    if (!c->submitted) return n48m4cmd_fail(c, N48M4CMD_BAD_STATE);
    if (completion != N48M4CMD_COMPLETE_OK && completion != N48M4CMD_COMPLETE_FAILED &&
        completion != N48M4CMD_COMPLETE_UNKNOWN) return n48m4cmd_fail(c, N48M4CMD_BAD_STATE);
    if (completion == N48M4CMD_COMPLETE_UNKNOWN) {
        c->uncertain = 1;
        return n48m4cmd_fail(c, N48M4CMD_COMPLETION_UNKNOWN);
    }
    if (completion == N48M4CMD_COMPLETE_FAILED) n48m4cmd_fail(c, N48M4CMD_GPU_FAILED);
    if (n48m4cmd_release(c) != N48M4CMD_OK) return c->error;
    c->state = c->error == N48M4CMD_OK ? N48M4CMD_COMPLETE : N48M4CMD_FAILED;
    return c->error;
}
static inline const char *n48m4cmd_reason(enum n48m4cmd_error error) {
    switch (error) {
        case N48M4CMD_OK: return "valid command state";
        case N48M4CMD_BAD_STATE: return "invalid command-buffer transition";
        case N48M4CMD_ACTIVE_ENCODER: return "command buffer already has an active encoder";
        case N48M4CMD_ALLOCATOR_BUSY: return "allocator has incomplete recordings";
        case N48M4CMD_GENERATION: return "command allocator identity or generation mismatch";
        case N48M4CMD_EXHAUSTED: return "command allocator generation or outstanding counter exhausted";
        case N48M4CMD_ABORTED: return "unsubmitted recording aborted";
        case N48M4CMD_GPU_FAILED: return "submitted recording failed; GPU retirement confirmed";
        case N48M4CMD_COMPLETION_UNKNOWN: return "GPU retirement unknown; allocator remains quarantined";
        case N48M4CMD_UNSUPPORTED: return "unsupported command operation";
        default: return "unknown command error";
    }
}
#endif
