// host test: the scanout-flag rule Metal 227 applies in HDR mode, on the real n48_dispflip.h machine: a working surface that carries the id of
// a former scanout surface is not presented; finals always are; a composite after a final on the same surface is; the table never refuses.
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "n48_dispflip.h"
static int fails; 
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n", __LINE__, #x); fails++; } } while (0)
static int hdr_account(n48df_t *m, uint32_t mask, uint32_t sid) {   // the lines of n48s_disp_account for HDR mode
    if ((mask & N48DF_W_DRAW_FINAL) && sid && !n48df_is_scan(m, sid) && m->nscan >= N48DF_MAX_SURF) { memmove(&m->scan_id[0], &m->scan_id[1], sizeof m->scan_id[0] * (N48DF_MAX_SURF - 1)); m->nscan = N48DF_MAX_SURF - 1; }
    return n48df_account_sid(m, mask, sid, 0); }
int main(void) { n48df_t m; memset(&m, 0, sizeof m);
    const uint32_t FINAL = N48DF_W_DRAW_FINAL, COMP = N48DF_W_DRAW_COMP;
    // SDR before: the kernel table knows id 4 (known = 1): composite presents (today's behaviour, unchanged)
    CHECK(n48df_account_sid(&m, COMP, 4, 1) == 1);
    // HDR comes on: flags start empty. The working surface now has id 4: its composite is NOT presented although the table still lists 4
    m.nscan = 0;
    CHECK(hdr_account(&m, COMP, 4) == 0);
    CHECK(hdr_account(&m, FINAL, 12) == 1);          // the encoded picture
    CHECK(hdr_account(&m, COMP, 12) == 1);           // the composite on top of it (cursor / overlay) completes that picture
    CHECK(hdr_account(&m, COMP, 4) == 0);            // still the working surface
    CHECK(hdr_account(&m, FINAL, 7) == 1); CHECK(hdr_account(&m, COMP, 7) == 1);
    // surface churn: ten more final targets; the table keeps accepting, the newest ids are flagged
    for (uint32_t id = 100; id < 110; id++) { CHECK(hdr_account(&m, FINAL, id) == 1); CHECK(hdr_account(&m, COMP, id) == 1); }
    CHECK(m.nscan == N48DF_MAX_SURF); CHECK(m.scan_full_refused == 0);
    CHECK(hdr_account(&m, COMP, 12) == 0);           // 12 left the table long ago: until its next final pass (which presents) its composite waits
    CHECK(hdr_account(&m, FINAL, 12) == 1); CHECK(hdr_account(&m, COMP, 12) == 1);
    puts(fails ? "FAIL" : "PASS: HDR-mode presentation rule"); return fails; }
