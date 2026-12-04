/* Metal 250: a never-written multisample colour attachment starts from zeros in its first pass; everything else as before. */
#include <stdio.h>
#include "n48_fresh.h"
static int failed;
#define CK(c) do { if (!(c)) { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
int main(void) {
    /* as before: single-sample colour of our own memory, both uses */
    CK(n48fr_why(0, 0, 1, 0, 1u, 0, 0, 0) == N48FR_OK);
    CK(n48fr_why(0, 0, 1, 0, 1u, 0, 1, 0) == N48FR_OK);
    CK(n48fr_why(0, 0, 1, 0, 0u, 0, 0, 0) == N48FR_OK);              /* sample count 0 = 1 */
    /* 250: multisample, first pass */
    CK(n48fr_why(0, 0, 1, 0, 4u, 0, 1, 0) == N48FR_OK);
    CK(n48fr_why(0, 0, 1, 0, 2u, 0, 1, 0) == N48FR_OK);
    CK(n48fr_why(0, 0, 1, 0, 8u, 0, 1, 0) == N48FR_OK);
    CK(n48fr_why(0, 0, 1, 0, 4u, 0, 1, 1) == N48FR_MSAA);            /* its own switch */
    CK(n48fr_why(0, 0, 1, 0, 4u, 0, 0, 0) == N48FR_MSAA);            /* no clear command on a multisample image */
    CK(n48fr_why(0, 0, 1, 0, 1u, 0, 1, 1) == N48FR_OK);              /* the switch does not touch single-sample */
    /* refusals keep their order and their meaning */
    CK(n48fr_why(1, 0, 1, 0, 4u, 0, 1, 0) == N48FR_OFF);
    CK(n48fr_why(0, 1, 1, 0, 4u, 0, 1, 0) == N48FR_HEAP);
    CK(n48fr_why(0, 0, 0, 0, 4u, 0, 1, 0) == N48FR_FOREIGN);
    CK(n48fr_why(0, 0, 1, 1, 4u, 0, 1, 0) == N48FR_DS);
    CK(n48fr_why(0, 0, 1, 0, 1u, 1, 1, 0) == N48FR_COMPRESSED);
    CK(n48fr_why(0, 1, 0, 1, 1u, 1, 0, 0) == N48FR_HEAP);
    /* the log names only our own memory that keeps old contents */
    CK(n48fr_log_worthy(N48FR_MSAA) && n48fr_log_worthy(N48FR_HEAP) && n48fr_log_worthy(N48FR_COMPRESSED));
    CK(!n48fr_log_worthy(N48FR_OK) && !n48fr_log_worthy(N48FR_FOREIGN) && !n48fr_log_worthy(N48FR_DS) && !n48fr_log_worthy(N48FR_OFF));
    CK(n48fr_name(N48FR_MSAA)[0] == 'm' && n48fr_name(99)[0] == '?' && n48fr_name(-1)[0] == '?');
    printf("fresh250: %d failed\n", failed);
    return failed ? 1 : 0;
}
