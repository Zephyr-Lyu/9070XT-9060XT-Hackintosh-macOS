//
//  n48_relax_pure.h - roadmap-4k160 0.0.815 (C3c-1): the kernel's waits for the GPU sleep instead of spinning.
//
//  Every bounded wait of native_s1c.cpp (WaitSeq, the own-work wait, the ring-space wait, the recovery's probe, ...) relaxed
//  with IODelay(1) for its first 5 ms and IOSleep(1) after that. IODelay is a busy spin. At live 160 Hz a frame's GPU work
//  usually ends within 5 ms, so every WaitSeq was spin from start to end: measured 16:45 (c3/ws-spindump.txt), WindowServer
//  used 9.9 s of CPU in 6 s and 7.5 s of it were two `navi48.completion` threads spinning inside n1c_wait (~125 % CPU).
//  Now: spin only for the first 50 us (an already-finished or nearly finished fence is still caught at once), then sleep in
//  200 us naps (a timed IOLockSleepDeadline nobody wakes yet - C3c-2 lets the end-of-pipe interrupt wake it), and IOSleep(1)
//  after 5 ms as before. The bounds of every wait are unchanged: only how the time in between is spent.
//  Pure: tests/c3_relax_test.cpp drives it.
//
#pragma once
#include <stdint.h>

namespace n48relax {

constexpr uint64_t kSpinNs     = 50000ull;     // spin (IODelay(1) steps) while the wait is younger than this
constexpr uint64_t kNapNs      = 200000ull;    // then one nap is this long
constexpr uint64_t kNapUntilNs = 5000000ull;   // and from here on IOSleep(1), exactly as before 0.0.815
static_assert(kSpinNs < kNapUntilNs && kNapNs < 1000000ull, "a nap is finer than IOSleep(1)");

enum Kind : uint32_t { kSpin = 0u, kNap = 1u, kSleep = 2u };
constexpr Kind kind(uint64_t elapsedNs) { return elapsedNs < kSpinNs ? kSpin : elapsedNs < kNapUntilNs ? kNap : kSleep; }

} // namespace n48relax
