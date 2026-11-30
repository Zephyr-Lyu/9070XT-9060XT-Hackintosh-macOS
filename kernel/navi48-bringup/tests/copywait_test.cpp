// 0.0.947 host test: the wait policy of the per-frame SDMA copy (amd/n48_copywait_pure.h), driven as the kernel drives it.
#include "n48_copywait_pure.h"
#include <cstdio>
#include <cstdint>
using namespace n48copywait;
static int fails;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
// One copy that really takes `real` ns, waited for with the policy; a sleep may overshoot by `late` ns. Returns when the waiter saw
// the end; *spun = the time spent polling by spinning (50 us steps), *slept = the time asleep.
static uint64_t run_copy(uint64_t real, uint64_t est, uint64_t late, uint64_t deadline, uint64_t *spun, uint64_t *slept) {
    uint64_t t = 0; *spun = 0; *slept = 0;
    for (unsigned poll = 0; poll < 40001u; poll++) {
        if (t >= real) return t;                       // the fence read sees it
        const uint64_t nap = sleep_ns(t, est, deadline > t ? deadline - t : 0);
        if (nap) { t += nap + late; *slept += nap + late; } else { t += 50000; *spun += 50000; }
    }
    return UINT64_MAX;
}
int main() {
    const uint64_t dl = 100000000ull;
    uint64_t spun, slept;
    // no estimate: exactly the old behaviour (all spin)
    CHECK(run_copy(3200000, 0, 0, dl, &spun, &slept) == 3200000 && slept == 0 && spun == 3200000);
    // a right estimate: one sleep, a short spin, and the end is seen no later than one poll step after it
    for (uint64_t real = 400000; real <= 12000000; real += 37000) {
        const uint64_t seen = run_copy(real, real, 0, dl, &spun, &slept);
        CHECK(seen >= real && seen <= real + kTailNapNs && spun == 0);   // 0.0.950: the tail is napped, nothing is spun; the end is seen at most one nap late
        if (real >= tail_ns(real) + kMinSleepNs + 1) CHECK(slept > 0);
        // a timer that fires late by up to the tail never delays the end by more than that lateness
        const uint64_t l = tail_ns(real) - 1000;
        const uint64_t seen2 = run_copy(real, real, l, dl, &spun, &slept);
        CHECK(seen2 >= real && seen2 <= real + kTailNapNs + l);   // 0.0.950: at most one (late) nap past the end
    }
    // an estimate that is too LOW (the copy is slower today): never an open-ended spin: after kLateNs it naps
    CHECK(run_copy(9000000, 3000000, 0, dl, &spun, &slept) < 9000000 + kLateNapNs + 50000 && spun <= tail_ns(3000000) + kLateNs + 100000);
    // an estimate that is too HIGH: the sleep overshoots the end by at most estimate - real - tail (the estimate comes down at once after it)
    CHECK(run_copy(2500000, 3200000, 0, dl, &spun, &slept) <= 3200000 - tail_ns(3200000) + 50000);
    CHECK(estimate_next(3200000, 2500000) == 2500000);
    // close to the deadline nothing sleeps
    for (uint64_t left = 0; left <= kGuardNs; left += 100000) CHECK(sleep_ns(0, 3000000, left) == 0);
    CHECK(sleep_ns(0, 3000000, kGuardNs + 2625000) == 2625000 && sleep_ns(0, 3000000, kGuardNs + 2624999) == 0);
    // the estimate: converges on a steady time from above and below, ignores unusable samples, never exceeds the limit
    uint64_t e = 0;
    for (int i = 0; i < 200; i++) e = estimate_next(e, 3100000 + (i % 7) * 20000);
    CHECK(e >= 3100000 && e <= 3220000);
    e = estimate_next(e, 0); e = estimate_next(e, kMaxEstimateNs + 1); CHECK(e >= 3100000 && e <= 3220000);
    for (int i = 0; i < 400; i++) e = estimate_next(e, 6000000);
    CHECK(e > 5990000 && e <= 6000000);
    CHECK(sleep_ns(0, kMaxEstimateNs + 1, dl) == 0);
    // CPU per frame: with a steady 3.2 ms copy the spin drops from 3.2 ms to at most the tail + one step
    run_copy(3200000, 3200000, 0, dl, &spun, &slept);
    std::printf("3.2 ms copy: slept %llu us, spun %llu us (before 947: spun 3200 us)\n", (unsigned long long)(slept / 1000), (unsigned long long)(spun / 1000));
    CHECK(spun == 0);
    // 0.0.950: the card's copy (about 700 us): before, ~225 us of every copy were spun; now none, and the end is seen within one nap.
    { const uint64_t seen = run_copy(703000, 703000, 0, dl, &spun, &slept);
      std::printf("703 us copy: seen at %llu us, slept %llu us, spun %llu us\n", (unsigned long long)(seen / 1000), (unsigned long long)(slept / 1000), (unsigned long long)(spun / 1000));
      CHECK(spun == 0 && seen >= 703000 && seen <= 703000 + kTailNapNs); }
    // a timer that fires 40 us late at every nap: still within two naps of the end
    { const uint64_t seen = run_copy(703000, 703000, 40000, dl, &spun, &slept); CHECK(spun == 0 && seen <= 703000 + 2 * kTailNapNs + 40000); }
    std::printf("%s\n", fails ? "FAILED" : "ALL PASSED");
    return fails ? 1 : 0;
}
