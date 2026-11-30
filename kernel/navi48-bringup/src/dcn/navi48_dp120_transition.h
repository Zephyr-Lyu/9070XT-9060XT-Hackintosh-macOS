#pragma once
#include <stdint.h>
#include "../Navi48DisplayOps.h"
#include "../amd/smu_dispstep_pure.h"

// DESIGN, host only: the main display's (index 0, ASUS on DP) 4K60 <-> CTA 4K120 ODM 2:1 transaction, with the one-DFS-step DISPCLK hard-min
// (600 -> 620.69 MHz, amd/smu_dispstep_pure.h) the ODM 2:1 plan needs (dp-high-refresh/dfs621-comparison.json, card-data/dp120-odm2-plan.json).
// NOT wired: no kext source includes this header (tests/native_dp120_transition_test.cpp pins that), no Backend touching hardware exists, and
// navi48_hdmi_modeset.h (the monitor B's engine) is unchanged.
//
// The rules this engine exists to enforce (user policy 2026-10-22: NO automatic mode rollback):
//  * RAISE before the first display write of a 4K120 attempt: n48dispstep::step_raise must return kStOk (DISPCLK read back at DID 29, DPPCLK unmoved)
//    and the hold must read HELD. A refusal that SENT NOTHING (gate, lease, preflight, level, owner, start) is a plain REFUSED.
//  * Any error after that - a raise that sent a message and failed, a failed write, verify or publish, the watchdog, an abort, bad health later -
//    writes NOTHING more to the display: the fault is recorded (Fault), the engine latches FAULTED, every new transition is refused for this boot,
//    the lease is kept and a clock step that is up STAYS up (it is what the 4K120 state on the glass may need).
//  * There is no automatic 4K60. The ONLY path back is manual_restore60() (also used by an ordinary request for 4K60 from a healthy 4K120): it writes
//    the 4K60 state saved before the 4K120 attempt, verifies and publishes it, and only THEN releases the clock step. A manual restore that does not
//    verify never releases (step_release(restoreBad) -> STUCK, latched) and the engine reports FAILED.
//  * shutdown() writes nothing either: it closes the engine and leaves the display and the clock as they are.
// The Backend owns every register / AUX / firmware access and must guarantee what navi48_hdmi_modeset.h states for its own Backend, for BOTH pipes the
// main display uses (0 + 3) and for the HDMI pipe's global sync, which changes beside 4K120 (VREADY 110 / VUPDATE width 88, dfs621-comparison.json).
namespace n48dp120tx {

struct Prereq {
    bool odm2_plan_reproduced;    // dp120-odm2-plan.json: every DSC / OPTC register reproduced bit for bit from both Linux captures
    bool pipe3_idle;              // card-data/pipe3-macos-4k60-165-20261022 (one boot; the backend re-reads it in preflight)
    bool dispclk_step_designed;   // amd/smu_dispstep_pure.h + its host tests and plants
    bool dp_sequence_qualified;   // DET for pipe 3, DSC / ODM / OPTC order, link training, FEC, PPS SDP, measured on this board
    bool secondary_sync_qualified;// HDMI 165 global sync recomputed and programmed together with the main pipes
    bool uclk_policy_qualified;   // as navi48_hdmi_modeset.h
};
enum class Gate : uint32_t { Ok, PlanUnproven, Pipe3Unknown, StepUndesigned, DpSequenceUnqualified, SecondarySyncUnqualified, UclkUnqualified };
constexpr Gate gate(const Prereq &p) {
    return !p.odm2_plan_reproduced ? Gate::PlanUnproven : !p.pipe3_idle ? Gate::Pipe3Unknown : !p.dispclk_step_designed ? Gate::StepUndesigned
         : !p.dp_sequence_qualified ? Gate::DpSequenceUnqualified : !p.secondary_sync_qualified ? Gate::SecondarySyncUnqualified
         : !p.uclk_policy_qualified ? Gate::UclkUnqualified : Gate::Ok;
}
constexpr Prereq kToday = { true, true, true, false, false, false };   // every request is refused today
constexpr bool advertised(const Prereq &p) { return gate(p) == Gate::Ok; }

// The operations of one direction, in Linux v6.16's order (dcn401 enable_stream_timing: OTG timing, then ODM combine; link_set_dpms_on: DSC BEFORE
// the link is trained, then enable_link (FEC ready, training, FEC enable), enable_stream, then the sink's DSC enable + the PPS SDP, then unblank).
// apply(op, target) programs that piece; the register / DPCD / SDP lists per op are card-data/dp120-odm2-sequence.json (dp120_odm2_sequence.py).
enum class Op : uint8_t { Blank, Stop, Det, Timing, Odm, Dsc, Link, Stream, Pps, SecondarySync, Dlg, Start };
constexpr Op kSequence[] = { Op::Blank, Op::Stop, Op::Det, Op::Timing, Op::Odm, Op::Dsc, Op::Link, Op::Stream, Op::Pps, Op::SecondarySync, Op::Dlg, Op::Start };
enum class Io : uint8_t { Ok, Fail, Timeout };
enum class Target : uint8_t { Mode120, Baseline60 };
constexpr uint32_t kMode60 = N48_DISP_MODE_LIVE, kMode120 = 2u;   // ids of the main display's list: 1 = the live 4K60, 2 = CTA 4K120
enum class State : uint8_t { Steady, Busy, Faulted, Failed };   // Faulted: recorded, blocked, nothing auto-written; Failed: a manual restore failed
constexpr uint64_t kTransitionMs = 4000, kRestoreMs = 4000;

// Why the last request ended as it did (for the mode_state log; the ABI rc stays N48_SMR_*).
enum class Why : uint32_t { None = 0, Gate, Lease, Preflight, Snapshot, Watchdog, RaiseRefused, RaiseFailed, NotHeld, Program, Verify, Publish,
                            Abort, Health, RestoreFailed, ReleaseFailed, ClockStuck, Blocked, Closed };
// The recorded fault (the first one of the boot; later ones only count).
struct Fault { Why why; uint32_t op_index; bool display_written; uint32_t hold_state; uint32_t count; };

// The clock side: the hold's real interface and control block (smu_dal.cpp's in the kext; a simulated PMFW in the host test).
struct Clock { const n48dal::HoldIo *io; n48dal::HoldCtl *ctl; };
struct ClockGate { uint32_t level, max6; bool e1bOk, stopped; };

template<class B> class Engine {
    B &b;
    const Prereq pre;
    Clock clk;
    State s = State::Steady;
    uint32_t cur = kMode60;            // the mode last VERIFIED and published; 0 = unknown (a 4K120 attempt faulted after a write)
    bool haveBaseline = false, leaseHeld = false, watchdogArmed = false, closing = false;
    Why why = Why::None;
    Fault fault{};
    n48dispstep::StepRep rep{};

    bool expired(uint64_t start, uint64_t limit) { const uint64_t t = b.now_ms(); return t < start || t - start >= limit; }
    void disarm() { if (watchdogArmed) { b.watchdog_disarm(); watchdogArmed = false; } }
    void unlease() { if (leaseHeld) { b.lease_release(); leaseHeld = false; } }
    bool held() const { return n48dal::hold_state_now(*clk.ctl) == n48dal::kHsHeld; }
    // nothing was sent anywhere: an ordinary refusal, not a fault
    int refuse(Why w, uint32_t *now) { why = w; disarm(); unlease(); s = State::Steady; if (now) *now = cur; return (int)N48_SMR_REFUSED; }
    // record, block, write nothing more. The lease and the clock step stay as they are.
    int record(Why w, uint32_t opIndex, bool written, uint32_t *now) {
        if (fault.count == 0) fault = Fault{ w, opIndex, written, n48dal::hold_state_now(*clk.ctl), 0u };
        fault.count++;
        why = w; s = State::Faulted; disarm();
        if (written) cur = 0;
        if (now) *now = cur;
        return (int)N48_SMR_FAILED;
    }
    int failed(Why w, uint32_t *now, bool keep60) { why = w; s = State::Failed; cur = keep60 ? kMode60 : 0; disarm(); if (now) *now = cur; return (int)N48_SMR_FAILED; }
    // Writes `t` op by op; returns the index of the op that failed (or the check that stopped it), kOps when all were written.
    unsigned program(Target t, uint64_t start, uint64_t limit, bool watched) {
        unsigned i = 0;
        for (Op op : kSequence) {
            if (expired(start, limit) || (watched && (!b.watchdog_alive() || b.abort_requested())) || !b.guard()) return i;
            if (b.apply(op, t) != Io::Ok) return i;
            i++;
        }
        return i;
    }
    bool enter(bool snapshot60, uint32_t *now, int *rc) {
        s = State::Busy;
        if (!leaseHeld) { leaseHeld = true; if (!b.lease_acquire()) { *rc = refuse(Why::Lease, now); return false; } }
        if (!b.preflight() || !b.guard()) { *rc = refuse(Why::Preflight, now); return false; }
        if (snapshot60 && !haveBaseline) { if (!b.snapshot()) { *rc = refuse(Why::Snapshot, now); return false; } haveBaseline = true; }
        watchdogArmed = true;
        if (!b.watchdog_arm(kTransitionMs) || !b.watchdog_alive()) { *rc = refuse(Why::Watchdog, now); return false; }
        return true;
    }
public:
    static constexpr unsigned kOps = sizeof(kSequence) / sizeof(kSequence[0]);
    Engine(B &backend, const Prereq &p, Clock c) : b(backend), pre(p), clk(c) {}
    Engine(const Engine &) = delete;
    Engine &operator=(const Engine &) = delete;
    State state() const { return s; }
    Why last_why() const { return why; }
    const Fault &recorded_fault() const { return fault; }
    const n48dispstep::StepRep &last_step() const { return rep; }
    bool lease_held() const { return leaseHeld; }

    int request(uint32_t id, uint32_t *now) {
        if (now) *now = cur;
        if (s == State::Busy) return (int)N48_SMR_BUSY;
        if (closing) { why = Why::Closed; return (int)N48_SMR_REFUSED; }
        if (s == State::Faulted || s == State::Failed) { why = Why::Blocked; return (int)N48_SMR_FAILED; }   // blocked: only manual_restore60()
        if (id == cur) return (int)N48_SMR_OK;
        if (id != kMode60 && id != kMode120) return (int)N48_SMR_REFUSED;
        if (id == kMode60) return manual_restore60(now);                          // the user's own choice of 4K60: the manual path
        if (gate(pre) != Gate::Ok) { why = Why::Gate; return (int)N48_SMR_REFUSED; }
        int rc = 0;
        if (!enter(true, now, &rc)) return rc;
        // 4K60 -> 4K120. The clock step goes up BEFORE the first display write.
        ClockGate g{};
        if (!b.clock_gate(&g)) return refuse(Why::RaiseRefused, now);
        const uint32_t sr = n48dispstep::step_raise(*clk.io, *clk.ctl, rep, g.level, g.e1bOk, g.stopped, g.max6);
        if (sr == n48dispstep::kStPre || sr == n48dispstep::kStClaim || sr == n48dispstep::kStStart || sr == n48dispstep::kStNoIo)
            return refuse(Why::RaiseRefused, now);                                // nothing was sent
        if (sr != n48dispstep::kStOk)                                             // a hard-min went out and the raise failed (unwound or STUCK)
            return record(n48dal::hold_state_now(*clk.ctl) == n48dal::kHsStuck ? Why::ClockStuck : Why::RaiseFailed, 0u, false, now);
        if (!held()) return record(Why::NotHeld, 0u, false, now);
        const uint64_t start = b.now_ms();
        const unsigned done = program(Target::Mode120, start, kTransitionMs, true);
        if (done != kOps) return record(b.abort_requested() || !b.watchdog_alive() ? Why::Abort : Why::Program, done, true, now);
        if (expired(start, kTransitionMs) || !b.watchdog_alive() || b.abort_requested() || !b.guard() || !b.verify(kMode120)) return record(Why::Verify, kOps, true, now);
        if (expired(start, kTransitionMs) || !b.watchdog_alive() || b.abort_requested() || !b.guard() || !b.publish(kMode120)) return record(Why::Publish, kOps, true, now);
        if (!held()) return record(Why::NotHeld, kOps, true, now);                // the floor must still be up while 4K120 scans
        cur = kMode120; why = Why::None;
        disarm(); unlease(); s = State::Steady;
        if (now) *now = cur;
        return (int)N48_SMR_OK;
    }

    // The ONLY way back to 4K60: from a healthy 4K120 (request(kMode60)) or after a fault, never called by the engine on its own.
    // Writes the 4K60 state saved before the 4K120 attempt, verifies and publishes it, THEN releases the clock step. A fault stays recorded and new
    // 4K120 transitions stay blocked after a successful manual restore from a fault (cleared only by a new boot).
    int manual_restore60(uint32_t *now) {
        if (now) *now = cur;
        if (s == State::Busy) return (int)N48_SMR_BUSY;
        if (s == State::Failed) return (int)N48_SMR_FAILED;
        const bool fromFault = s == State::Faulted;
        if (cur == kMode60 && (!fromFault || !fault.display_written)) return (int)N48_SMR_OK;   // 4K60 is on the glass and nothing was written over it
        if (!haveBaseline) return (int)N48_SMR_REFUSED;
        int rc = 0;
        const State back = s;
        if (!enter(false, now, &rc)) { s = back; return rc; }                     // a refused manual restore leaves the fault as it was
        const uint64_t start = b.now_ms();
        const bool ok = program(Target::Baseline60, start, kRestoreMs, false) == kOps && !expired(start, kRestoreMs) && b.guard() && b.verify(kMode60)
                     && !expired(start, kRestoreMs) && b.guard() && b.publish(kMode60);
        if (!ok) {
            if (held()) (void)n48dispstep::step_release(*clk.io, *clk.ctl, rep, true);   // never releases: STUCK + latched, clock stays up
            return failed(Why::RestoreFailed, now, false);
        }
        cur = kMode60; haveBaseline = false;
        if (held() && n48dispstep::step_release(*clk.io, *clk.ctl, rep, false) != n48dispstep::kSlOk) return failed(Why::ReleaseFailed, now, true);
        disarm(); unlease();
        s = fromFault ? State::Faulted : State::Steady;                          // the block stays after a fault
        why = fromFault ? fault.why : Why::None;
        if (now) *now = cur;
        return fromFault ? (int)N48_SMR_RESTORED : (int)N48_SMR_OK;
    }

    int mode_state(uint32_t *now, uint32_t *flags) const {
        if (!now || !flags) return -1;
        *now = cur;
        *flags = (s == State::Busy ? N48_MST_BUSY : 0u) | (s == State::Faulted || s == State::Failed ? N48_MST_FAILED : 0u);
        return 0;
    }
    // The watchdog's poll: a steady 4K120 that is unhealthy (or lost its clock floor) is RECORDED and blocked - nothing is written.
    int poll() {
        if (s != State::Steady || cur != kMode120) return (int)N48_SMR_OK;
        if (b.health() && b.guard() && held()) return (int)N48_SMR_OK;
        const uint32_t keep = cur;
        const int rc = record(Why::Health, kOps, false, nullptr);
        cur = keep;                                                               // still the mode on the glass as far as we know; flagged FAILED
        return rc;
    }
    // Closes the engine; writes nothing, releases nothing.
    int shutdown(uint32_t *now) { closing = true; if (now) *now = cur; return s == State::Busy ? (int)N48_SMR_BUSY : (int)N48_SMR_OK; }
};

} // namespace n48dp120tx
