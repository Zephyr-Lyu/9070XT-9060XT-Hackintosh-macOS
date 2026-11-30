/* Metal 51: preflight for the existing N48ComputeEncoder dispatch arithmetic.
 * No GPU operations: validates every narrowing, product, division and region count
 * before the adapter forwards to the legacy Workgroups / ThreadsDynamic paths.
 */
#ifndef N48_M4DISPATCH_H
#define N48_M4DISPATCH_H
#include <stdint.h>
#include <stddef.h>

enum n48m4dispatch_error {
    N48M4DISPATCH_OK = 0, N48M4DISPATCH_INVALID, N48M4DISPATCH_MODE,
    N48M4DISPATCH_LOCAL, N48M4DISPATCH_NOMINAL, N48M4DISPATCH_GRID,
    N48M4DISPATCH_PARTIAL, N48M4DISPATCH_OVERFLOW, N48M4DISPATCH_GROUPS,
    N48M4DISPATCH_MEMORY_INDEX, N48M4DISPATCH_MEMORY_LENGTH
};
#define N48M4DISPATCH_DISPATCH_STAGE (UINT64_C(1) << 27)
#define N48M4DISPATCH_BLIT_STAGE (UINT64_C(1) << 28)
#define N48M4DISPATCH_STAGES (N48M4DISPATCH_DISPATCH_STAGE | N48M4DISPATCH_BLIT_STAGE)

/* Metal 51: MTL4ComputeCommandEncoder.stages reflects work actually encoded.
 * Metadata, barriers and zero-sized commands do not add a stage. Unknown masks
 * are refused unchanged; these inputs are internal adapter constants. */
static inline uint64_t n48m4dispatch_stages_add(uint64_t current, uint64_t stage) {
    return ((current | stage) & ~N48M4DISPATCH_STAGES) ? current : current | stage;
}
static inline int n48m4dispatch_has_work(const uint64_t grid[3]) {
    return grid && grid[0] && grid[1] && grid[2];
}
/* Metal 51: legacy threadgroup-memory binding is a no-op. Only the empty binding
 * is exact; a nonzero allocation must fail instead of pretending to provide memory. */
static inline enum n48m4dispatch_error n48m4dispatch_threadgroup_memory(uint64_t length, uint64_t index) {
    if (index >= 31) return N48M4DISPATCH_MEMORY_INDEX;
    return length ? N48M4DISPATCH_MEMORY_LENGTH : N48M4DISPATCH_OK;
}
static inline enum n48m4dispatch_error n48m4dispatch_check(
    const uint64_t grid[3], const uint64_t local[3], const uint32_t nominal[3],
    const uint32_t max_local[3], const uint32_t max_groups[3],
    uint32_t max_invocations, int mode, int exact) {
    if (!grid || !local || !nominal || !max_local || !max_groups) return N48M4DISPATCH_INVALID;
    if (mode != 0 && mode != 1) return N48M4DISPATCH_MODE;
    /* Metal 51: divide against the invocation limit before multiplying. This
     * also rejects zero limits and products that would overflow the legacy code. */
    uint64_t product = 1;
    for (unsigned d = 0; d < 3; d++) {
        if (!local[d] || local[d] > max_local[d] || local[d] > max_invocations / product)
            return N48M4DISPATCH_LOCAL;
        product *= local[d];
    }
    if (mode == 0) for (unsigned d = 0; d < 3; d++)
        if (local[d] != nominal[d]) return N48M4DISPATCH_NOMINAL;
    for (unsigned d = 0; d < 3; d++) if (grid[d] > UINT32_MAX) return N48M4DISPATCH_GRID;
    /* Metal 51: like the legacy encoder, an empty grid does no work after local
     * and pipeline-state validation. No partial-group or workgroup limits apply. */
    if (!n48m4dispatch_has_work(grid)) return N48M4DISPATCH_OK;
    if (mode == 0) {
        for (unsigned d = 0; d < 3; d++) {
            if (exact && grid[d] % local[d]) return N48M4DISPATCH_PARTIAL;
            uint64_t groups = exact ? grid[d] / local[d] : grid[d];
            if (groups > max_groups[d]) return N48M4DISPATCH_GROUPS;
        }
        return N48M4DISPATCH_OK;
    }
    for (unsigned d = 0; d < 3; d++) {
        if (!exact && grid[d] > UINT32_MAX / local[d]) return N48M4DISPATCH_OVERFLOW;
        uint64_t threads = exact ? grid[d] : grid[d] * local[d];
        /* Metal 51: the legacy ceil calculation adds in uint32_t, even though
         * its mathematical result might fit. Refuse the intermediate overflow. */
        if (threads > UINT32_MAX - (local[d] - 1)) return N48M4DISPATCH_OVERFLOW;
        uint64_t full = threads / local[d], tail = threads % local[d];
        /* Metal 51: ThreadsDynamic dispatches the full region and each boundary
         * as separate calls. A tail dispatch has count 1; total ceil need not fit
         * max_groups when every individual vkCmdDispatch does. */
        if (full > max_groups[d] || (tail && !max_groups[d])) return N48M4DISPATCH_GROUPS;
    }
    return N48M4DISPATCH_OK;
}
static inline const char *n48m4dispatch_reason(enum n48m4dispatch_error error) {
    switch (error) {
        case N48M4DISPATCH_OK: return "valid dispatch";
        case N48M4DISPATCH_INVALID: return "missing dispatch or limit vectors";
        case N48M4DISPATCH_MODE: return "unsupported compute translation mode";
        case N48M4DISPATCH_LOCAL: return "threadsPerThreadgroup is zero or exceeds local axis/invocation limits";
        case N48M4DISPATCH_NOMINAL: return "threadsPerThreadgroup differs from the fixed translated local size";
        case N48M4DISPATCH_GRID: return "dispatch grid cannot be represented by the legacy uint32_t path";
        case N48M4DISPATCH_PARTIAL: return "partial threadgroups require a ThreadsDynamic translation";
        case N48M4DISPATCH_OVERFLOW: return "dispatch thread count or ceil intermediate exceeds uint32_t";
        case N48M4DISPATCH_GROUPS: return "a dispatch region exceeds the GPU workgroup-count limit";
        case N48M4DISPATCH_MEMORY_INDEX: return "threadgroup memory index is outside 0 through 30";
        case N48M4DISPATCH_MEMORY_LENGTH: return "nonzero dynamic threadgroup memory has no legacy implementation";
        default: return "unknown dispatch preflight error";
    }
}
#endif
