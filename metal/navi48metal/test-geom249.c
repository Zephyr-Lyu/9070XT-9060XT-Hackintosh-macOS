/* Metal 249: a size change whose kernel table had not moved at the revoke is PENDING: the next unknown surface re-reads the table after 20 ms, not 500 ms. */
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include "n48_m6x.h"
int main(void) {
    int bad = 0;
#define CK(x) do { if (!(x)) { bad++; printf("FAIL %s\n", #x); } } while (0)
    const uint64_t ms = 1000000ull, t0 = 5000ull * ms;
    /* the old rule is the new one with nothing pending */
    for (uint64_t d = 0; d <= 700; d += 10) CK(n48x_geom_refresh_due_p(2u, t0 + d * ms, t0, 0ull) == n48x_geom_refresh_due(2u, t0 + d * ms, t0));
    CK(!n48x_geom_refresh_due_p(0u, t0 + 900 * ms, t0, t0 + 3000 * ms)); CK(n48x_geom_refresh_due_p(2u, t0, 0ull, 0ull));
    /* the tester's case: revoke read at t0 (table not moved), the first new-size surface 400 ms later */
    uint64_t pend = n48x_geom_pend_next(0ull, 1, 0, t0);
    CK(pend == t0 + N48X_GEOM_PEND_WINDOW_NS); CK(n48x_geom_pending(t0 + 400 * ms, pend));
    CK(!n48x_geom_refresh_due(2u, t0 + 400 * ms, t0));              /* 248: judged without a re-read */
    CK(n48x_geom_refresh_due_p(2u, t0 + 400 * ms, t0, pend));       /* 249: re-read */
    CK(!n48x_geom_refresh_due_p(2u, t0 + 19 * ms, t0, pend)); CK(n48x_geom_refresh_due_p(2u, t0 + 20 * ms, t0, pend));
    /* a read that still finds the old table keeps the window; one that finds the new table ends it */
    CK(n48x_geom_pend_next(pend, 0, 0, t0 + 100 * ms) == pend); CK(n48x_geom_pend_next(pend, 0, 1, t0 + 100 * ms) == 0ull); CK(n48x_geom_pend_next(pend, 1, 1, t0 + 100 * ms) == 0ull);
    /* the window ends by itself: back to the half second */
    CK(!n48x_geom_pending(pend, pend)); CK(!n48x_geom_refresh_due_p(2u, pend + 100 * ms, pend, pend)); CK(n48x_geom_refresh_due_p(2u, pend + 500 * ms, pend, pend));
    /* the geometry the tester's display went to */
    CK(n48x_desc_set(N48X_INST_MONA, 3840u, 2160u, 15360u) == 1); CK(!n48x_surface_geom_ok(N48X_INST_MONA, 3840u, 2400u, 15360u));
    CK(n48x_classify_mask_s(1, 2560u, 1440u, 10240u, 2u, 3840u, 2400u, 15360u) == 0u);      /* the stale table: no display has this size */
    CK(n48x_desc_set(N48X_INST_MONA, 3840u, 2400u, 15360u) == 1); CK(n48x_classify_mask_s(1, 2560u, 1440u, 10240u, 2u, 3840u, 2400u, 15360u) == 2u);
    CK(n48x_desc_set(N48X_INST_MONA, 1920u, 1080u, 7680u) == 1);
    printf("geom249: %d failed\n", bad);
    return bad ? 1 : 0;
}
