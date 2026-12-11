// test-dplate.c: host unit test of n48_dplate.h (transient DP -ETIME skip window + recoverable soft-reset backoff).
#include <stdio.h>
#include <string.h>
#include "n48_dplate.h"

static int fails;
#define CHECK(name, cond, ...) do { int ok_ = (cond); printf("%s %s: ", ok_ ? "ok  " : "FAIL", name); printf(__VA_ARGS__); printf("\n"); if (!ok_) fails++; } while (0)
#define SEC 1000000000ull
#define MS  1000000ull

int main(void) {
    struct n48dl d;
    memset(&d, 0, sizeof d);

    // Within 15 s cap, skips return 1 and increment streak/total
    CHECK("skip 1 starts streak", n48dl_skip(&d, 10 * SEC) == 1 && d.streak == 1 && d.streaks == 1 && d.total == 1, "streak=%llu", (unsigned long long)d.streak);
    CHECK("skip before cap stays alive", n48dl_skip(&d, 25 * SEC - 1) == 1 && d.streak == 2 && d.longest == 2, "streak=%llu", (unsigned long long)d.streak);

    // At >= 15 s cap, skip returns 0 -> caller runs soft-reset with exponential backoff
    CHECK("skip at cap returns 0", n48dl_skip(&d, 25 * SEC) == 0 && d.streak == 3, "streak=%llu", (unsigned long long)d.streak);
    uint64_t b1 = n48dl_soft_reset(&d, 25 * SEC);
    CHECK("soft_reset 1: 250 ms backoff and streak reset", b1 == 250 * MS && d.resets == 1 && d.streak == 0 && d.backoff_ns == 250 * MS, "b1=%llu", (unsigned long long)b1);

    // Next streak hitting cap doubles backoff to 500 ms, then 1000 ms, then caps at 1000 ms
    CHECK("post-reset skip starts new streak", n48dl_skip(&d, 30 * SEC) == 1 && d.streak == 1 && d.streaks == 2, "streaks=%llu", (unsigned long long)d.streaks);
    CHECK("second cap hit returns 0", n48dl_skip(&d, 45 * SEC) == 0, "streak=%llu", (unsigned long long)d.streak);
    uint64_t b2 = n48dl_soft_reset(&d, 45 * SEC);
    uint64_t b3 = n48dl_soft_reset(&d, 60 * SEC);
    uint64_t b4 = n48dl_soft_reset(&d, 75 * SEC);
    CHECK("soft_reset exponential backoff caps at 1000 ms", b2 == 500 * MS && b3 == 1000 * MS && b4 == 1000 * MS && d.resets == 4, "b2=%llu b3=%llu b4=%llu", (unsigned long long)b2, (unsigned long long)b3, (unsigned long long)b4);

    // A successful present ends the streak and resets backoff to 0
    (void)n48dl_skip(&d, 80 * SEC);
    uint64_t ended = n48dl_presented(&d);
    CHECK("presented clears streak and backoff", ended == 1 && d.streak == 0 && d.backoff_ns == 0, "ended=%llu backoff=%llu", (unsigned long long)ended, (unsigned long long)d.backoff_ns);
    uint64_t b5 = n48dl_soft_reset(&d, 95 * SEC);
    CHECK("backoff restarts at 250 ms after recovery", b5 == 250 * MS, "b5=%llu", (unsigned long long)b5);

    printf("%s (%d failure%s)\n", fails ? "FAILED" : "ALL PASSED", fails, fails == 1 ? "" : "s");
    return fails != 0;
}
