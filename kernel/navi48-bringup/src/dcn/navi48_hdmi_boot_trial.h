#pragma once
#include <stdint.h>

// Pre-publication qualification only. Not connected to a user client or kext.
// A real Backend must implement each operation with bounded waits and verify
// secondary-only ownership, unchanged primary, identical sink generation,
// no HELD/published framebuffer, and idle firmware BEFORE every write.
// Backend must retain its lease/snapshot until this object reaches a terminal
// state. Destruction is NOT rollback; an independently scheduled kernel timer
// must call poll() even if a userspace client disappears.
// All trial methods must be serialized by the same owner lock. The independent
// watchdog only sets an atomic abort flag; it must not wait for that lock.
// Each backend operation MUST enforce its own bounded timeout; these checks
// cannot interrupt a hung apply() or prove hardware recovery.
// snapshot60() is read-only and must include sink and GPU state, not raster alone.
namespace n48hdmiboot {
enum class State { Idle, Observing, Restored60, Refused, Failed };
enum class Op {
    Blank, Stop, Sink165, Clock165, Timing165, Encoder165, Start165,
    Sink60, Clock60, Timing60, Encoder60, Start60
};
template<class Backend> class Trial {
    Backend &b;
    State s=State::Idle;
    uint64_t start_ms=0, last_ms=0;
    bool qualified=false, watchdog_armed=false;
    void disarm() { if(watchdog_armed){b.disarmWatchdog();watchdog_armed=false;} }
    bool step(Op op) { return b.guard() && b.apply(op) && b.guard(); }
    State fail() { s=State::Failed;disarm();return s; }
    State rollback() {
        // Stop is a verified idle handshake, not merely a posted MMIO write.
        // Do not re-enable any signal after an ambiguous teardown or restoration.
        const auto restore_start=b.now_ms();
        const Op sequence[]={Op::Blank,Op::Stop,Op::Sink60,Op::Clock60,
                             Op::Timing60,Op::Encoder60,Op::Start60};
        for(auto op:sequence) {
            const auto now=b.now_ms();
            if(now<restore_start || now-restore_start>=restore_ms || !step(op))return fail();
        }
        const auto end=b.now_ms();
        if(end<restore_start || end-restore_start>=restore_ms || !b.guard() || !b.verify60())return fail();
        // Readback may itself consume time or discover lost ownership. Never
        // publish recovery based on an expired or no-longer-owned snapshot.
        const auto verified=b.now_ms();
        if(verified<end || verified-restore_start>=restore_ms || !b.guard())return fail();
        s=State::Restored60;disarm();return s;
    }
public:
    static constexpr uint64_t observation_ms=10000, restore_ms=5000;
    explicit Trial(Backend &backend):b(backend){}
    Trial(const Trial &)=delete;
    Trial &operator=(const Trial &)=delete;
    State state() const { return s; }
    // Means qualification succeeded AND baseline was verified afterwards.
    bool passed() const { return qualified && s==State::Restored60; }
    State begin() {
        if(s!=State::Idle)return s;
        // readiness must include a mode/clock/buffer-specific validated deadline
        // plan and an armed independent watchdog. A captured raster is insufficient.
        if(!b.ready() || !b.guard() || !b.snapshot60()) {
            s=State::Refused;return s;
        }
        start_ms=last_ms=b.now_ms();
        // Must be acknowledged before the first hardware mutation. A flag set
        // by the initiating client is not an independent watchdog.
        if(!b.armWatchdog(observation_ms) || !b.watchdogAlive()) {
            b.disarmWatchdog();s=State::Refused;return s;
        }
        watchdog_armed=true;
        const Op sequence[]={Op::Blank,Op::Stop,Op::Sink165,Op::Clock165,
                             Op::Timing165,Op::Encoder165,Op::Start165};
        // Any operation may mutate before reporting failure, including Blank.
        for(auto op:sequence) {
            const auto now=b.now_ms();
            if(now<last_ms || now-start_ms>=observation_ms || !b.watchdogAlive() || b.abortRequested())return rollback();
            last_ms=now;
            if(!step(op))return rollback();
        }
        s=State::Observing;return poll();
    }
    State poll() {
        if(s!=State::Observing)return s;
        const auto now=b.now_ms();
        if(now<last_ms || !b.watchdogAlive() || b.abortRequested() || !b.guard() || !b.health165())return rollback();
        last_ms=now;
        if(now-start_ms>=observation_ms) {
            qualified=b.verify165();
            return rollback();
        }
        return s;
    }
    State cancel() {
        if(s==State::Observing)return rollback();
        return s;
    }
};
}
