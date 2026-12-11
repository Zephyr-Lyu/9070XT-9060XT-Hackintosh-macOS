// roadmap-4k160 Metal 42 (phase C2b): a DP 160 frame the kernel SKIPPED (kext >= 0.0.810 answers PRESENT with Timeout when
// the frame's GPU work is still behind another application's job after 400 ms, or when that work retired only through an
// automatic recovery's probe) is dropped here: the output stays up and the next frame is tried. Before Metal 42 any failed
// PRESENT failed the DP output closed. A streak of skips longer than N48DL_CAP_NS (nothing presented for 15 s) is treated
// as today's failure. The kext never answers Timeout before 0.0.810, so with an older kext nothing changes.
// Pure C, the caller holds the producer mutex. test-dplate.c drives it.
#pragma once
#include <stdint.h>

#define N48DL_CAP_NS 15000000000ull
#define N48DL_BACKOFF_MIN_NS 250000000ull
#define N48DL_BACKOFF_MAX_NS 1000000000ull

struct n48dl { uint64_t streak, streak_start_ns, total, streaks, longest, resets, backoff_ns; };

// A skip at `now`. 1 = drop the frame and keep the output; 0 = the streak has lasted the cap: caller should soft-reset and back off.
static inline int n48dl_skip(struct n48dl *d, uint64_t now) {
    if (!d->streak) { d->streak_start_ns = now; d->streaks++; }
    d->streak++; d->total++;
    if (d->streak > d->longest) d->longest = d->streak;
    return now - d->streak_start_ns < N48DL_CAP_NS;
}
// Soft-reset after a cap-length skip streak: clears the streak window and returns an exponential backoff
// duration (250 ms -> 500 ms -> 1000 ms cap) instead of permanently faulting the DP output.
static inline uint64_t n48dl_soft_reset(struct n48dl *d, uint64_t now) {
    d->resets++;
    d->streak = 0;
    d->streak_start_ns = now;
    if (!d->backoff_ns) d->backoff_ns = N48DL_BACKOFF_MIN_NS;
    else if (d->backoff_ns < N48DL_BACKOFF_MAX_NS) {
        d->backoff_ns *= 2ull;
        if (d->backoff_ns > N48DL_BACKOFF_MAX_NS) d->backoff_ns = N48DL_BACKOFF_MAX_NS;
    }
    return d->backoff_ns;
}
// A frame was presented: the streak and backoff (if any) end. Returns the streak length (0 = there was none).
static inline uint64_t n48dl_presented(struct n48dl *d) { const uint64_t n = d->streak; d->streak = 0; d->backoff_ns = 0; return n; }
// Log the first 8 skips of the process and every 1024th.
static inline int n48dl_log_now(const struct n48dl *d) { return d->total <= 8 || (d->total & 1023u) == 0; }
