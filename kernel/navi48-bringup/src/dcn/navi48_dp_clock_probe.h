#pragma once
#include "navi48_dp120_coordinator.h"

// Isolated pre-pause clock experiment. This deliberately has no display-side
// interface: no preflight, AUX, producer pause, capture, modeset or release.
// The external adapter serializes run() and retains a traffic-touched owner
// with ordinary presentation admitted. Success still means 4K60 + HDMI165.
namespace n48dpclockprobe {
constexpr uint64_t kPrepareUs = 2000000u;
constexpr uint64_t kClockUs = 4000000u;
constexpr uint64_t kMeasureUs = 500000u;

struct State {
    bool spent = false, busy = false, success = false;
    bool memoryAttempted = false, clockAttempted = false;
    int rc = n48dpco::kRefused;
    n48dpco::Phase phase = n48dpco::Phase::Idle;
    n48dpco::Phase faultPhase = n48dpco::Phase::Idle;
};

inline int stop(State &s) {
    if (s.faultPhase == n48dpco::Phase::Idle) s.faultPhase = s.phase;
    s.success = false;
    s.rc = s.memoryAttempted || s.clockAttempted ? n48dpco::kFailed : n48dpco::kRefused;
    return s.rc;
}

// A failed software admission cleanup must never be reported as a successful
// probe. Preserve the first operational fault if one was already recorded.
inline void fail_cleanup(State &s) {
    if (s.faultPhase == n48dpco::Phase::Idle) {
        s.phase = n48dpco::Phase::Preflight;
        s.faultPhase = s.phase;
    }
    s.spent = true;
    s.success = false;
    s.rc = n48dpco::kFailed;
}

template<class P> int run(P &p, State &s) {
    if (s.busy) return n48dpco::kBusy;
    // Never overwrite the first receipt or retry even an unsent refusal.
    if (s.spent) return n48dpco::kRefused;
    s.spent = s.busy = true;
    struct Finish { State &s; ~Finish() { s.busy = false; } } finish{s};
    s.phase = n48dpco::Phase::Preflight;

    uint64_t last = p.now_us();
    if (last > UINT64_MAX - kPrepareUs) return stop(s);
    uint64_t end = last + kPrepareUs;
    // All coordinator-observed clock readings are monotonic. Recheck time
    // after abort() too, so a callback cannot quietly extend the deadline.
    auto alive = [&](uint64_t deadline) {
        uint64_t now = p.now_us();
        if (now < last || now >= deadline) return false;
        last = now;
        if (p.abort()) return false;
        now = p.now_us();
        if (now < last || now >= deadline) return false;
        last = now;
        return true;
    };
    if (!alive(end) || !p.qualified() || !alive(end)) return stop(s);

    s.phase = n48dpco::Phase::MemoryQuery;
    bool attempted = false;
    if (!alive(end)) return stop(s);
    const bool queried = p.memory_query(end, &attempted);
    s.memoryAttempted = attempted;
    if (!queried || !alive(end)) return stop(s);

    s.phase = n48dpco::Phase::Memory;
    attempted = false;
    if (!alive(end)) return stop(s);
    const bool memory = p.memory_acquire(end, &attempted);
    s.memoryAttempted = s.memoryAttempted || attempted;
    if (!memory || !alive(end)) return stop(s);

    s.phase = n48dpco::Phase::Clock;
    // Only a still-live preparation can acquire the separate clock budget.
    if (!alive(end) || last > UINT64_MAX - kClockUs) return stop(s);
    end = last + kClockUs;
    attempted = false;
    if (!alive(end)) return stop(s);
    const bool raised = p.clock_raise(end, &attempted);
    // A backend claiming success is conservatively an attempted raise even
    // if its attempted flag is malformed; it can never release ownership.
    s.clockAttempted = attempted || raised;
    if (!raised || !alive(end) || !p.clock_held() || !alive(end)) return stop(s);

    // Observe both existing rates without opening any display transition path.
    if (last > UINT64_MAX - kMeasureUs) return stop(s);
    end = last + kMeasureUs;
    s.phase = n48dpco::Phase::Measure;
    if (!alive(end) || !p.measure(n48dpco::kMainHz60, n48dpco::kHdmiHz, end) || !alive(end))
        return stop(s);
    s.phase = n48dpco::Phase::Clock;
    if (!p.clock_held() || !alive(end)) return stop(s);

    s.success = true;
    s.rc = n48dpco::kOk;
    return s.rc;
}
} // namespace n48dpclockprobe
