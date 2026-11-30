/* Metal 51: pipeline facade metadata derived from actual legacy dispatch limits.
 * No guessed compiler storage sizes or shader properties are synthesized here. */
#ifndef N48_M4PSO_H
#define N48_M4PSO_H
#include <stdint.h>
#include <stddef.h>
static inline uint64_t n48m4pso_max_threads(uint64_t legacy_limit, uint64_t device_limit) {
    return legacy_limit < device_limit ? legacy_limit : device_limit;
}
/* Metal 51: Workgroups translation has a fixed local size; ThreadsDynamic has
 * no required size. Failure leaves the output untouched, never half populated. */
static inline int n48m4pso_required_threads(int mode, const uint32_t nominal[3], uint64_t out[3]) {
    if (!out || (mode != 0 && mode != 1)) return 0;
    if (mode == 0 && (!nominal || !nominal[0] || !nominal[1] || !nominal[2])) return 0;
    for (unsigned i = 0; i < 3; i++) out[i] = mode ? 0 : nominal[i];
    return 1;
}
#endif
