// n48_computehazard.h: write-hazard tracking between the dispatches of one compute encoder, as plain C (no Vulkan, no Foundation;
// host test: test-computehazard.c). Navi48ComputeBlit.m does the Vulkan calls.
//
// Until now every dispatch was followed by n48_full_barrier (ALL_COMMANDS -> ALL_COMMANDS, MEMORY_READ|WRITE), so two independent
// dispatches never overlapped on the GPU. The tracker keeps the resources the dispatches since the last barrier wrote and read
// (resource keys: (uintptr_t)VkBuffer, the IOSurface / host buffer under a texture, else (uintptr_t)VkImage) and asks for a barrier
// only for a real hazard of the next dispatch:
//   RAW / WAW: the dispatch reads or writes a resource an earlier dispatch wrote;
//   WAR:       the dispatch writes a resource an earlier dispatch read;
//   overflow:  a table would exceed N48CH_MAX entries (or the dispatch has more accesses than the tracker can list).
// The barrier it asks for is compute -> compute (plus DRAW_INDIRECT / INDIRECT_COMMAND_READ when the dispatch reads its grid from a
// buffer). Anything the encoder does not track (heaps / bindless, argument-buffer resources, ray-tracing tables, misaligned buffer
// bindings that are copied, stage-in GPU copies, the frame dump, the /private/tmp/n48m-fullcbarrier switch) takes the old path: a full
// barrier before (when the tracker is dirty) and after the dispatch, and the tracker starts empty again. -endEncoding and the explicit
// memoryBarrier calls end with n48_full_barrier when anything ran since the last one, exactly as before for every later encoder.
#ifndef N48_COMPUTEHAZARD_H
#define N48_COMPUTEHAZARD_H
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define N48CH_MAX     32u    // entries of each table (written, read)
#define N48CH_ACC_MAX 192u   // accesses one dispatch may list (31 buffers + 128 textures + the indirect buffer, with room)

// Vulkan values the barrier is made of (n48_computehazard.h stays Vulkan-free; Navi48ComputeBlit.m checks them with _Static_assert).
#define N48CH_STAGE_DRAW_INDIRECT        0x00000002u   // VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT
#define N48CH_STAGE_COMPUTE_SHADER       0x00000800u   // VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT
#define N48CH_ACCESS_INDIRECT_COMMAND_READ 0x00000001u // VK_ACCESS_INDIRECT_COMMAND_READ_BIT
#define N48CH_ACCESS_SHADER_READ         0x00000020u   // VK_ACCESS_SHADER_READ_BIT
#define N48CH_ACCESS_SHADER_WRITE        0x00000040u   // VK_ACCESS_SHADER_WRITE_BIT

typedef struct {
    uint64_t written[N48CH_MAX];         uint32_t nWritten;
    uint64_t read[N48CH_MAX];            uint32_t nRead;
    uint64_t indirectWritten[N48CH_MAX]; uint32_t nIndirectWritten;
    bool dirty;              // work was dispatched since the last full barrier
    bool saturated;          // the last dispatch could not be listed: the next one always gets a barrier
    bool indirectSaturated;  // writes since the last indirect/full barrier exceeded N48CH_MAX: the next indirect dispatch gets a barrier
    uint64_t dispatches, computeBarriers, fullBarriers, skipped;   // statistics
} N48ComputeHazardTracker;

// The accesses of ONE dispatch (deduplicated; a resource that is read and written counts as written).
typedef struct {
    uint64_t h[N48CH_ACC_MAX]; uint8_t w[N48CH_ACC_MAX]; uint32_t n;
    bool over;        // more accesses than N48CH_ACC_MAX: treated as a hazard and as an unlistable dispatch
    bool indirect;    // the dispatch reads its threadgroup counts from a buffer (vkCmdDispatchIndirect)
} n48ch_access;

typedef struct { uint32_t srcStage, dstStage, srcAccess, dstAccess; } n48ch_masks;

static inline void n48ch_init(N48ComputeHazardTracker *t) { memset(t, 0, sizeof *t); }
// A full barrier was recorded: nothing is outstanding.
static inline void n48ch_reset(N48ComputeHazardTracker *t) {
    t->nWritten = 0; t->nRead = 0; t->nIndirectWritten = 0;
    t->dirty = false; t->saturated = false; t->indirectSaturated = false;
}

static inline void n48ch_acc_begin(n48ch_access *a, bool indirect) { a->n = 0; a->over = false; a->indirect = indirect; }
static inline void n48ch_acc_add(n48ch_access *a, uint64_t h, bool write) {
    if (!h) return;                                          // an unbound slot (the dummy resources are never written)
    for (uint32_t i = 0; i < a->n; i++) if (a->h[i] == h) { if (write) a->w[i] = 1; return; }
    if (a->n >= N48CH_ACC_MAX) { a->over = true; return; }
    a->h[a->n] = h; a->w[a->n] = write ? 1 : 0; a->n++;
}
static inline uint32_t n48ch_acc_writes(const n48ch_access *a) { uint32_t k = 0; for (uint32_t i = 0; i < a->n; i++) k += a->w[i]; return k; }

static inline bool n48ch_in(const uint64_t *v, uint32_t n, uint64_t h) { for (uint32_t i = 0; i < n; i++) if (v[i] == h) return true; return false; }

// Does this dispatch need a barrier against the work since the last one?
static inline bool n48ch_hazard(const N48ComputeHazardTracker *t, const n48ch_access *a) {
    if (!t->dirty) return false;                             // nothing outstanding (start of the encoder, or right after a full barrier)
    if (t->saturated || a->over) return true;
    if (a->indirect && t->indirectSaturated) return true;
    const uint32_t nw = n48ch_acc_writes(a), nr = a->n - nw;
    if (t->nWritten + nw > N48CH_MAX || t->nRead + nr > N48CH_MAX) return true;   // the tables cannot hold this dispatch too
    for (uint32_t i = 0; i < a->n; i++) {
        if (n48ch_in(t->written, t->nWritten, a->h[i])) return true;                // RAW (read) / WAW (write)
        if (a->indirect && n48ch_in(t->indirectWritten, t->nIndirectWritten, a->h[i])) return true;   // earlier write not yet synced to DRAW_INDIRECT
        if (a->w[i] && n48ch_in(t->read, t->nRead, a->h[i])) return true;           // WAR
    }
    return false;
}
// The barrier n48ch_hazard asked for (compute -> compute, and the indirect-argument read when the grid comes from a buffer).
static inline n48ch_masks n48ch_barrier_masks(bool indirect) {
    n48ch_masks m;
    m.srcStage = N48CH_STAGE_COMPUTE_SHADER;
    m.dstStage = N48CH_STAGE_COMPUTE_SHADER | (indirect ? N48CH_STAGE_DRAW_INDIRECT : 0u);
    m.srcAccess = N48CH_ACCESS_SHADER_WRITE | N48CH_ACCESS_SHADER_READ;
    m.dstAccess = N48CH_ACCESS_SHADER_READ | N48CH_ACCESS_SHADER_WRITE | (indirect ? N48CH_ACCESS_INDIRECT_COMMAND_READ : 0u);
    return m;
}
// The compute barrier was recorded: earlier dispatches are finished and their writes visible to compute (and to DRAW_INDIRECT when indirect).
static inline void n48ch_after_compute_barrier(N48ComputeHazardTracker *t, bool indirect) {
    t->nWritten = 0; t->nRead = 0; t->saturated = false;
    if (indirect) { t->nIndirectWritten = 0; t->indirectSaturated = false; }
    t->computeBarriers++;
}
// The dispatch was recorded (after any barrier): its accesses are outstanding now.
static inline void n48ch_record(N48ComputeHazardTracker *t, const n48ch_access *a) {
    t->dirty = true; t->dispatches++;
    if (a->over) { t->saturated = true; t->indirectSaturated = true; return; }
    for (uint32_t i = 0; i < a->n; i++) {
        uint64_t *v = a->w[i] ? t->written : t->read;
        uint32_t *n = a->w[i] ? &t->nWritten : &t->nRead;
        if (!n48ch_in(v, *n, a->h[i])) {
            if (*n >= N48CH_MAX) t->saturated = true;
            else v[(*n)++] = a->h[i];
        }
        if (a->w[i] && !n48ch_in(t->indirectWritten, t->nIndirectWritten, a->h[i])) {
            if (t->nIndirectWritten >= N48CH_MAX) t->indirectSaturated = true;
            else t->indirectWritten[t->nIndirectWritten++] = a->h[i];
        }
    }
}
// What a tracked dispatch does before vkCmdDispatch: 1 = record the compute barrier (masks from n48ch_barrier_masks), 0 = nothing.
// Records the dispatch in the tracker either way.
static inline int n48ch_pre_dispatch(N48ComputeHazardTracker *t, const n48ch_access *a) {
    const int b = n48ch_hazard(t, a) ? 1 : 0;
    if (b) n48ch_after_compute_barrier(t, a->indirect);
    else if (t->dirty) t->skipped++;
    n48ch_record(t, a);
    return b;
}
// -endEncoding / memoryBarrier* / an untracked operation: YES = record n48_full_barrier now (then n48ch_reset).
static inline bool n48ch_flush_needed(const N48ComputeHazardTracker *t) { return t->dirty; }
#endif
