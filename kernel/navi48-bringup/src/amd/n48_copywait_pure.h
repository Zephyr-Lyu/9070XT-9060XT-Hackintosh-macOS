//
//  n48_copywait_pure.h - roadmap-4k160 0.0.947: how the kernel waits for the per-frame SDMA copy of the 160 Hz display. Pure
//  (host-tested: tests/copywait_test.cpp).
//
//  Every frame presented to the DisplayPort display is copied by SDMA from its staging buffer into the private scan-out buffer
//  (3840 x 2160 x 4 = 33 MiB, 8 COPY_LINEAR chunks + a fence; dcn/navi48_dp_snapshot_copy.h). Until 0.0.946 the presenting thread
//  SPUN for the whole copy (IODelay(50) between fence reads): measured 17 Nov 2026 as roughly a third of a core of system time in
//  WindowServer while a video played. The copy time is the same for every frame (one size, one engine), so the thread can SLEEP for
//  most of it and poll only at the end:
//    - the estimate is the recent copies' duration, taken down at once by a faster copy and up only slowly (a slow outlier must not
//      make the next wake late);
//    - sleep in ONE piece until `tail` before the estimated end, then poll by spinning exactly as before;
//    - a copy that runs well past its estimate is polled with short sleeps instead of an open-ended spin;
//    - never sleep into the guard before the copy's deadline; no estimate (the first copy of a boot) = the old spin.
//
#ifndef N48_COPYWAIT_PURE_H
#define N48_COPYWAIT_PURE_H
#include <stdint.h>

namespace n48copywait {

constexpr uint64_t kTailNs = 200000ull;        // wake at least this long before the estimated end
constexpr uint64_t kMinSleepNs = 100000ull;    // a shorter sleep is not worth the switch
constexpr uint64_t kLateNs = 300000ull;        // past the estimate by this much: short sleeps
constexpr uint64_t kLateNapNs = 100000ull;
// 0.0.950 (card, 16 Nov 2026: 57344 copies, 703 us each, 477 us of each slept and the remaining ~225 us SPUN: with up to 160 copies
// a second that is 3 - 4 % of a core, seen as 140 on-CPU samples in 5 s on WindowServer's navi48.dp-private-present queue): inside
// the tail and just past the estimate the thread now takes short naps instead of spinning. A frame is ready at most one nap later.
constexpr uint64_t kTailNapNs = 60000ull;
constexpr uint64_t kMaxEstimateNs = 20000000ull;   // an estimate beyond 20 ms is not believed
constexpr uint64_t kGuardNs = 2000000ull;      // never sleep into the last 2 ms before the deadline

// The margin before the estimated end: the fixed tail, or an eighth of the estimate when that is more (a timer may fire late by a
// fraction of the interval it was armed for).
constexpr uint64_t tail_ns(uint64_t estimateNs) { return (estimateNs >> 3) > kTailNs ? (estimateNs >> 3) : kTailNs; }

// How long to sleep NOW (0 = poll by spinning, the behaviour before 0.0.947). elapsedNs = since the doorbell; untilDeadlineNs = what
// is left of the copy's deadline.
constexpr uint64_t sleep_ns(uint64_t elapsedNs, uint64_t estimateNs, uint64_t untilDeadlineNs) {
    uint64_t s = 0;
    if (estimateNs != 0ull && estimateNs <= kMaxEstimateNs) {
        const uint64_t tail = tail_ns(estimateNs);
        if (estimateNs > tail && elapsedNs < estimateNs - tail) {
            const uint64_t left = estimateNs - tail - elapsedNs;
            s = left >= kMinSleepNs ? left : kTailNapNs;
        } else if (elapsedNs >= estimateNs && elapsedNs - estimateNs >= kLateNs) s = kLateNapNs;
        else s = kTailNapNs;   // 0.0.950: the tail and the first kLateNs past the estimate
    }
    if (s != 0ull && (untilDeadlineNs <= kGuardNs || s > untilDeadlineNs - kGuardNs)) s = 0ull;
    return s;
}

// The estimate after a completed copy that took sampleNs: down at once, up by an eighth of the difference; a first sample is taken
// as it is; a sample of 0 or beyond the limit leaves the estimate alone.
constexpr uint64_t estimate_next(uint64_t estimateNs, uint64_t sampleNs) {
    if (sampleNs == 0ull || sampleNs > kMaxEstimateNs) return estimateNs;
    if (estimateNs == 0ull || sampleNs < estimateNs) return sampleNs;
    return estimateNs + ((sampleNs - estimateNs) >> 3);
}

static_assert(sleep_ns(0, 0, 100000000ull) == 0ull, "no estimate: spin");
static_assert(sleep_ns(0, 3200000ull, 100000000ull) == 3200000ull - 400000ull, "one sleep to the tail (an eighth of 3.2 ms)");
static_assert(sleep_ns(2750000ull, 3200000ull, 100000000ull) == kTailNapNs && sleep_ns(3300000ull, 3200000ull, 100000000ull) == kTailNapNs, "inside the tail and just past the estimate: short naps (0.0.950; a spin before)");
static_assert(sleep_ns(3500000ull, 3200000ull, 100000000ull) == kLateNapNs, "well past the estimate: short sleeps");
static_assert(sleep_ns(0, 3200000ull, 2500000ull) == 0ull && sleep_ns(0, 3200000ull, 1000000ull) == 0ull, "never into the guard before the deadline");
static_assert(sleep_ns(0, 250000ull, 100000000ull) == kTailNapNs, "a copy shorter than tail + minimum: short naps (0.0.950; spun before)");
static_assert(estimate_next(0, 3000000ull) == 3000000ull && estimate_next(3000000ull, 2800000ull) == 2800000ull && estimate_next(2800000ull, 3600000ull) == 2900000ull, "estimate");
static_assert(estimate_next(3000000ull, 0) == 3000000ull && estimate_next(3000000ull, 30000000ull) == 3000000ull, "unusable samples");

}  // namespace n48copywait
#endif
