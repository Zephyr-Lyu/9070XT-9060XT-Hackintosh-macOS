//
//  n48_boost_pure.h - 0.0.988: the busy boost (pure: no kernel, no IO; host test tests/boost_test.cpp).
//
//  Measured 23 Nov 2026 (Geekbench 7 GPU, Metal 216/217, the same card and build): a boot WITH the idle fix (NVRAM navi48-idlex = 680:
//  the idle poke of 900 and the kick of 902 send the scheduler a QUERY_SCHEDULER_STATUS as soon as the core shows the stuck fetcher
//  pattern, so the firmware sees an idle core between jobs, gates its clocks and lets the GFX clock follow the load) scores ~140 000;
//  a boot WITHOUT it (the guard had cleared the experiment) scores ~157 000 .. 161 000. The workloads that lose are the bursty ones,
//  a few milliseconds of GPU work between tens of milliseconds of the application's own CPU work: Horizon Detection 84k vs 153-183k,
//  Photo Filter 139k vs 203k, Video Filter 106k vs 141-167k, Path Tracer 106k vs 133-136k. Their average activity is low, so the
//  firmware keeps the clock low and every burst starts on a gated, slow core. Without the idle fix the desktop draws 130 W at rest.
//
//  The boost keeps both: while APPLICATION queues (never WindowServer's) have kept the GPU busy for at least kBusyNs inside one
//  kWindowNs window (12 %), the idle poke and the kick are skipped for kHoldNs. The core then reports busy, exactly as in a boot without the
//  idle fix, and the firmware runs it at full clock. Light work (a user interface, video playback: under 10 % GPU time) never
//  reaches the threshold and the idle fix acts as before. Nothing is sent to the SMU and no register is written: the only effect is
//  that a poke which would have been sent is not sent.
//
#pragma once
#include <stdint.h>

namespace n48boost {

constexpr uint64_t kWindowNs    = 100000000ull;   // 100 ms: the window in which application GPU time is summed
constexpr uint64_t kBusyNs      = 12000000ull;    // 12 ms of it (12 %) arms the boost. A period is counted until the application's wait sees it
                                                  // finished, tens of microseconds late for tiny jobs: a 160 Hz user interface reads up to ~8 %
constexpr uint64_t kHoldNs      = 250000000ull;   // the pokes are skipped for 250 ms from the last arming
constexpr uint64_t kSampleCapNs = 50000000ull;    // one busy period counts for at most 50 ms (a hung or forgotten queue cannot hold the boost)

struct State { uint64_t winStartNs, busyNs, untilNs; };

// One finished busy period of an application queue: it became busy at startNs and was seen idle again at nowNs.
// Returns true when this period armed (or re-armed) the boost.
constexpr bool note(State &s, uint64_t startNs, uint64_t nowNs) {
    if (startNs == 0ull || nowNs <= startNs) return false;
    uint64_t d = nowNs - startNs;
    if (d > kSampleCapNs) d = kSampleCapNs;
    if (nowNs < s.winStartNs || nowNs - s.winStartNs >= kWindowNs) { s.winStartNs = nowNs - d; s.busyNs = 0ull; }   // a new window, opened where this period began
    s.busyNs += d;
    if (s.busyNs < kBusyNs) return false;
    s.untilNs = nowNs + kHoldNs;
    return true;
}
constexpr bool active(uint64_t untilNs, uint64_t nowNs) { return nowNs < untilNs; }

// NVRAM navi48-boost: 1 = this boot only (the driver deletes the variable when it reads it), 2 = every boot until the variable is removed.
constexpr bool nvram_once(uint32_t v) { return v == 1u; }
constexpr bool nvram_always(uint32_t v) { return v == 2u; }

namespace selftest {
constexpr uint64_t ms(uint64_t v) { return v * 1000000ull; }
// a user interface: 0.5 ms of GPU every 16 ms for a second -> never armed
constexpr bool ui_never() { State s {}; for (uint64_t t = ms(1000); t < ms(2000); t += ms(16)) if (note(s, t, t + 500000ull)) return false; return s.untilNs == 0ull; }
// a 160 Hz user interface whose jobs read as 0.5 ms each (8 %) -> never armed
constexpr bool ui160_never() { State s {}; for (uint64_t t = ms(1000); t < ms(2000); t += 6250000ull) if (note(s, t, t + 500000ull)) return false; return s.untilNs == 0ull; }
// a burst workload: 15 ms of GPU every 60 ms -> armed by the first burst, still held 200 ms after the last one, released 300 ms after it
constexpr bool burst_holds() {
    State s {}; uint64_t last = 0;
    for (uint64_t t = ms(1000); t < ms(2000); t += ms(60)) { if (!note(s, t, t + ms(15))) return false; last = t + ms(15); }
    return active(s.untilNs, last + ms(200)) && !active(s.untilNs, last + ms(300));
}
// many tiny jobs: 40 us each, 12 000 a second (48 % busy) -> armed inside the first 40 ms
constexpr bool tiny_jobs() { State s {}; for (uint64_t t = ms(1000); t < ms(1040); t += 83000ull) if (note(s, t, t + 40000ull)) return true; return false; }
// one endless period counts 50 ms at most, and a start of 0 or a clock that ran backwards is ignored
constexpr bool capped() { State s {}; const bool a = note(s, ms(1000), ms(9000)); return a && s.busyNs == kSampleCapNs && !note(s, 0, ms(9100)) && !note(s, ms(9200), ms(9100)); }
static_assert(ui_never(), "a user interface must not arm the boost");
static_assert(ui160_never(), "a 160 Hz user interface must not arm the boost");
static_assert(burst_holds(), "a burst workload arms the boost and it ends 250 ms after the last burst");
static_assert(tiny_jobs(), "a stream of tiny jobs arms the boost");
static_assert(capped(), "one period is capped; bad stamps are ignored");
static_assert(nvram_once(1) && !nvram_once(2) && nvram_always(2) && !nvram_always(0) && !nvram_once(0), "the NVRAM values");
}

} // namespace n48boost
