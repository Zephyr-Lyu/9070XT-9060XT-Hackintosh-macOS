#pragma once
#include <stdint.h>
#include "../Navi48DisplayOps.h"
#include "navi48_hdmi_mode_plans.h"

// The monitor B's published mode transaction (display index 1, OTG2/HUBP2/DIG3/PHY-D) behind the ABI-3 set_mode / mode_state hooks.
// HDMI-BACKEND-DESIGN.md is the contract; this is its control flow only. NOT wired: Navi48DisplayNub.cpp keeps set_mode/mode_state NULL and
// flags 0, and no Backend touching hardware exists. The Backend is injected (like n48hdmiboot::Trial) and owns every register, DDC and firmware access.
//
// What a real Backend MUST guarantee (the host tests cannot):
//  * every operation is bounded by its own timeout and is secondary-only: no main OTG0/HUBP0, DCHUBBUB (DET, COMPBUF, watermarks), DCCG global,
//    shared clock or SMU DPM write; firmware operations go through the existing allowlists and report Io::Timeout when the mailbox did not answer;
//  * lease_acquire stops presents for index 1, drains its flips, keeps every scanout allocation and excludes concurrent mode/DDC/DMUB users;
//    it never acquires or releases the main display's scanout;
//  * snapshot/verify/guard/health only read; verify MEASURES the secondary frame interval (not a firmware reply) and checks underflow, VM faults
//    and an unchanged main fingerprint;
//  * the watchdog is an independent kernel timer: it only raises abort_requested and schedules poll(); it never waits for the owner lock.
// All entry points are serialized by one owner lock. A request that arrives while one is running gets N48_SMR_BUSY, it does not wait.
namespace n48modeset {

// What has to be TRUE before any request may touch the display. Each flag names its evidence; nothing is inferred from another flag.
struct Prereq {
    bool dchub_refclk_50;        // card-data/dchub-refclk-evidence-v2.json: GLOBAL_TIMER REFDIV 2 + DCCG 100 MHz setup (configuration evidence)
    bool dml_plan_current;       // navi48_hdmi_mode_plans.h generated from the current DML plan (gen_mode_plans.py hashes)
    bool dcfclk_floor_live;      // live DCFCLK >= 237880 kHz measured on this boot
    bool uclk_policy_qualified;  // UCLK pinned, or its switching proven invisible with DET 192/192 KiB, for the dual-display state
    bool sequences_qualified;    // board-qualified sink/clock/PHY/encoder/timing sequences for 60 Hz AND every offered mode
    bool masks_validated;        // DLG/TTU/global-sync packing checked against dcn_4_1_0_sh_mask.h (dml-host/check_mode_masks.py -> card-data/mode-mask-validation.json)
};
enum class Gate : uint32_t { Ok, RefclkUnproven, PlanStale, DcfclkUnmeasured, UclkUnqualified, SequencesUnqualified, MasksUnvalidated };
constexpr Gate gate(const Prereq &p) {
    return !p.dchub_refclk_50 ? Gate::RefclkUnproven : !p.dml_plan_current ? Gate::PlanStale : !p.dcfclk_floor_live ? Gate::DcfclkUnmeasured
         : !p.uclk_policy_qualified ? Gate::UclkUnqualified : !p.sequences_qualified ? Gate::SequencesUnqualified
         : !p.masks_validated ? Gate::MasksUnvalidated : Gate::Ok;
}
// What this tree can claim today (STATUS.md): the refclk, the plan and the field packing, nothing else. Every request is refused until the rest is
// evidenced. The packing check fits fields and matches Linux's timing-derived 165 Hz fields. REFCYC_PER_REQ_DELIVERY at 8x Linux's is the request
// geometry (a 256-byte request is 64x1 px linear, 8x8 px in Linux's 64KB_2D: 30 vs 240 requests a line); DML reproduces Linux's 1050 when tiled.
// dcfclk_floor_live: card-data/clock-state-macos-v1.json, DCFCLK 720 MHz in all 560 reads (one boot, 4K60 + 1080p60): the backend's preflight must still
// re-read CLK0_CLK3_DFS_CNTL before every request, because the SMU owns this clock and nothing pins it. uclk_policy_qualified stays false: OTG0 and
// OTG2 both carry a sticky underflow of unknown origin under the 60 Hz desktop.
constexpr Prereq kToday = { true, true, true, false, false, true };
constexpr bool modeset_advertised(const Prereq &p) { return gate(p) == Gate::Ok; }     // the only legitimate source of N48_DISP_FLAG_MODESET

// The secondary-only operations, in the order of the upstream DCN401 HDMI enable path (blank, stop the OTG, sink SCDC, PHY/PLL + pixel clock,
// DIG stream setup, OTG timing + global sync, HUBP DLG/TTU, start). There is deliberately no operation for any shared or main register.
enum class Op : uint8_t { Blank, Stop, Sink, ClockPhy, Encoder, Timing, Dlg, Start };
constexpr Op kSequence[] = { Op::Blank, Op::Stop, Op::Sink, Op::ClockPhy, Op::Encoder, Op::Timing, Op::Dlg, Op::Start };
// Operations that go through firmware (DMUB / VBIOS command tables). After one of them timed out, NONE is sent again: no replay into a mailbox
// that did not answer. A restore that would need one is impossible, so the transaction latches FAILED.
constexpr bool uses_firmware(Op op) { return op == Op::ClockPhy || op == Op::Encoder; }
enum class Io : uint8_t { Ok, Fail, Timeout };
// Where an operation takes its values from: a generated plan, the 60 Hz state saved when the display first left mode 1, or the state saved at
// the start of this request. Restores never use DML's 60 Hz numbers: the live 60 Hz registers are what is known to work.
enum class Source : uint8_t { Plan, Baseline, PreRequest };
struct Target { Source src; const n48modeplans::Plan *plan; };

enum class State : uint8_t { Steady, Busy, Failed };
constexpr uint64_t kTransitionMs = 3000, kRestoreMs = 3000;
constexpr uint32_t kBaselineMode = N48_DISP_MODE_LIVE;

template<class B> class Modeset {
    B &b;
    const Prereq pre;
    State s = State::Steady;
    uint32_t cur = kBaselineMode;       // the mode last VERIFIED scanning; 0 once failed
    bool haveBaseline = false;          // slot Baseline holds the saved 60 Hz state (taken when the display left mode 1, kept until it is back)
    bool closing = false;              // owner-serialized shutdown latch; never reopened
    bool fwDead = false;                // a firmware operation timed out: no firmware operation is ever sent again
    bool leaseHeld = false;
    bool watchdogArmed = false;
    uint32_t mstFlags = 0;

    void disarm() { if (watchdogArmed) { b.watchdog_disarm(); watchdogArmed = false; } }
    void release() { if (leaseHeld) { b.lease_release(); leaseHeld = false; } }
    int refuse(uint32_t *now) { disarm(); release(); s = State::Steady; if (now) *now = cur; return (int)N48_SMR_REFUSED; }
    // Latched failure: the secondary state is unknown. The lease (and every scanout allocation behind it) is KEPT, nothing is retried.
    int fail(uint32_t *now) { s = State::Failed; cur = 0; mstFlags |= N48_MST_FAILED; disarm(); if (now) *now = 0; return (int)N48_SMR_FAILED; }
    bool expired(uint64_t start, uint64_t limit) { const uint64_t t = b.now_ms(); return t < start || t - start >= limit; }
    // one guarded operation; Io::Timeout of a firmware operation poisons every later firmware operation. Ownership lost DURING an operation is
    // caught by the guard before the next one (and before verify/publish): nothing is written without it.
    bool step(Op op, const Target &t) {
        if (uses_firmware(op) && fwDead) return false;
        if (!b.guard()) return false;
        const Io r = b.apply(op, t);
        if (r == Io::Timeout && uses_firmware(op)) fwDead = true;
        return r == Io::Ok;
    }
    // Put back `src` (a saved state) and verify it as `mode`. Bounded by its own deadline; any failure latches.
    int restore(Source src, uint32_t mode, uint32_t *now) {
        const uint64_t start = b.now_ms();
        const Target t = { src, nullptr };
        for (Op op : kSequence) {
            if (expired(start, kRestoreMs) || !step(op, t)) return fail(now);
        }
        if (expired(start, kRestoreMs) || !b.guard() || !b.verify(mode, nullptr)) return fail(now);
        // verify itself takes frames and may discover lost ownership: never report a restore from an expired or no-longer-owned check
        if (expired(start, kRestoreMs) || !b.guard() || !b.publish(mode)) return fail(now);
        cur = mode;
        if (mode == kBaselineMode) haveBaseline = false;
        disarm(); release(); s = State::Steady;
        if (now) *now = cur;
        return (int)N48_SMR_RESTORED;
    }
    // The steps every mutating path shares: lease, read-only preflight, snapshot(s), independent watchdog acknowledged before the first write.
    bool enter(uint32_t *now, int *rc) {
        s = State::Busy;
        leaseHeld = true;                                 // acquire may have stopped presents before failing: release() undoes it
        if (!b.lease_acquire()) { *rc = refuse(now); return false; }
        if (!b.preflight() || !b.guard()) { *rc = refuse(now); return false; }
        if (cur == kBaselineMode && !haveBaseline) {
            if (!b.snapshot(Source::Baseline)) { *rc = refuse(now); return false; }
            haveBaseline = true;
        }
        if (!b.snapshot(Source::PreRequest)) { *rc = refuse(now); return false; }
        watchdogArmed = true;                             // a failed arm is disarmed too: the timer may exist half-set
        if (!b.watchdog_arm(kTransitionMs) || !b.watchdog_alive()) { *rc = refuse(now); return false; }
        return true;
    }
public:
    Modeset(B &backend, const Prereq &p) : b(backend), pre(p) {}
    Modeset(const Modeset &) = delete;
    Modeset &operator=(const Modeset &) = delete;
    State state() const { return s; }
    bool lease_held() const { return leaseHeld; }

    // ABI-3 set_mode. *now is always written with the verified mode after the call (0 = unknown).
    int request(uint32_t id, uint32_t *now) {
        if (closing) { if (now) *now = cur; return s == State::Failed ? (int)N48_SMR_FAILED : (int)N48_SMR_REFUSED; }
        if (s == State::Failed) { if (now) *now = 0; return (int)N48_SMR_FAILED; }
        if (s == State::Busy) { if (now) *now = cur; return (int)N48_SMR_BUSY; }
        if (now) *now = cur;
        if (id == cur) return (int)N48_SMR_OK;
        const n48modeplans::Plan *plan = id == kBaselineMode ? nullptr : n48modeplans::find(id);
        if (id != kBaselineMode && !plan) return (int)N48_SMR_REFUSED;
        if (id == kBaselineMode && !haveBaseline) return (int)N48_SMR_REFUSED;     // nothing saved to go back to (cannot happen after a commit)
        if (gate(pre) != Gate::Ok) return (int)N48_SMR_REFUSED;
        int rc = 0;
        if (!enter(now, &rc)) return rc;
        const uint32_t from = cur;
        const Target t = plan ? Target{ Source::Plan, plan } : Target{ Source::Baseline, nullptr };
        const uint64_t start = b.now_ms();
        // Any operation may have mutated before reporting failure (a timed-out write can have landed), including Blank: always restore.
        for (Op op : kSequence) {
            if (expired(start, kTransitionMs) || !b.watchdog_alive() || b.abort_requested() || !step(op, t)) return restore(Source::PreRequest, from, now);
        }
        if (expired(start, kTransitionMs) || !b.watchdog_alive() || b.abort_requested() || !b.guard() || !b.verify(id, plan)) return restore(Source::PreRequest, from, now);
        if (expired(start, kTransitionMs) || !b.watchdog_alive() || b.abort_requested() || !b.guard() || !b.publish(id)) return restore(Source::PreRequest, from, now);
        cur = id;                                          // the only place a requested mode becomes current: after verify AND publish
        if (id == kBaselineMode) haveBaseline = false;
        mstFlags &= ~N48_MST_RECOVERED;
        disarm(); release(); s = State::Steady;
        if (now) *now = cur;
        return (int)N48_SMR_OK;
    }

    // ABI-3 mode_state.
    int mode_state(uint32_t *now, uint32_t *flags) const {
        if (!now || !flags) return -1;
        *now = cur;
        *flags = mstFlags | (s == State::Busy ? N48_MST_BUSY : 0u);
        return 0;
    }

    // Owner-serialized recovery to the original saved baseline, even when
    // high-refresh health is still good. No concurrent request may execute.
    int recover_baseline(uint32_t *now) {
        if (now) *now = cur;
        if (s == State::Failed) return (int)N48_SMR_FAILED;
        if (s == State::Busy) return (int)N48_SMR_BUSY;
        if (cur == kBaselineMode) {
            // A cached mode id is not evidence that 60 Hz is still scanning.
            // Read-only check under ownership; no snapshot/programming required.
            s = State::Busy; leaseHeld = true;
            const uint64_t start = b.now_ms();
            if (!b.lease_acquire() || !b.guard() || !b.verify(kBaselineMode, nullptr) ||
                expired(start, kRestoreMs) || !b.guard()) return fail(now);
            release(); s = State::Steady;
            return (int)N48_SMR_OK;
        }
        if (!haveBaseline) return fail(now);
        int rc = 0;
        if (!enter(now, &rc)) return fail(now);
        rc = restore(Source::Baseline, kBaselineMode, now);
        if (rc == (int)N48_SMR_RESTORED) mstFlags |= N48_MST_RECOVERED;
        return rc;
    }

    // The lifecycle owner first stops/joins the request worker, then calls
    // this outside its engine locks. BUSY/FAILED is NOT permission to unmap.
    // This is the transaction engine API; no IOService stop hook is wired yet.
    int shutdown(uint32_t *now) {
        closing = true;
        return recover_baseline(now);
    }

    // Scheduled by the independent watchdog under the SAME owner serialization
    // as request/shutdown. A steady unhealthy mode returns to the saved60Hz.
    int poll() {
        if (s != State::Steady || cur == kBaselineMode) return (int)N48_SMR_OK;
        if (b.health() && b.guard()) return (int)N48_SMR_OK;
        return recover_baseline(nullptr);
    }

};

} // namespace n48modeset
