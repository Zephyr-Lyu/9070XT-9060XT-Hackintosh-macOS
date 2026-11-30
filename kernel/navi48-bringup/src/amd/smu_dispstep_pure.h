//
//  smu_dispstep_pure.h - DESIGN, host only: the ONE-DFS-step DISPCLK hard-min (600 -> 620.69 MHz, DID 30 -> 29) that the CTA 4K120 ODM 2:1 plan needs
//  (dp-high-refresh/dfs621-comparison.json: refused at 600 MHz, programmed at 620689 kHz, HDMI 165 unchanged by the DISPCLK step alone).
//  NOT wired into the kext: no kext source includes this header (tests/native_dispstep_test.cpp pins that), and smu_dal_pure.h's allow_check / kCapLevel4Mhz
//  are untouched, so today's 600 MHz cap still refuses every 620 MHz request on every path.
//
//  What a later wiring would use:
//    - request_mhz_for(): the MHz to ask for so that the SMU's round-up to the DFS grid lands on the target DID exactly (620, never a kHz ceil of 621).
//    - step_need(): whether a plan needs no step, this one step, or more than the design allows.
//    - allow_check_step(): an allowlist that is allow_check() for every message EXCEPT the one armed request (DISPCLK, exactly 620 MHz, level 4,
//      the DPM max covering 620.69); disarmed it IS allow_check().
//    - step_raise() / step_release(): DISPCLK only (DPPCLK is never sent), over the hold's HoldIo / HoldCtl / owner word, so a step and the row-120 hold or
//      a DAL step can never run together. The readback must show DID 29 exactly (an overshoot to DID 28 = 642.86 MHz unwinds), DPPCLK at its start DID;
//      the release must read DISPCLK back at its start DID.
//
//  Everything here is arithmetic and decisions; nothing touches a register.
//
#pragma once
#include <stdint.h>
#include "smu_dal_pure.h"

namespace n48dispstep {
using namespace n48dal;

constexpr uint32_t kLiveDid = 30u;            // the live DISPCLK / DPPCLK: 4 x 4.5 GHz / 30 = 600000 kHz (clock-state-macos-v1.json)
constexpr uint32_t kStepDid = 29u;            // one DFS step up: 620689 kHz
constexpr uint32_t kStepReqMhz = 620u;        // request_mhz_for(4500000, 29); 621 would round up to DID 28
constexpr uint32_t kVcoKhz = 4500000u;        // the VCO the design was computed for; any other VCO refuses (kSrVco)
static_assert(did_khz(kVcoKhz, kLiveDid) == 600000u && did_khz(kVcoKhz, kStepDid) == 620689u, "the DFS grid around the live clock");

// ---- the SMU's rounding, modelled (E4: 530 MHz -> DID 0x21 = 545.45): the smallest grid clock >= the request. Integer DIDs 0x08..0x3F only (the
// fine-step range this design lives in). 0 = no grid clock at or above the request.
constexpr uint32_t grid_up_did(uint32_t vcoKhz, uint32_t mhz) {
    uint32_t best = 0u;
    for (uint32_t d = 0x3Fu; d >= 0x08u; d--) {   // descending DID = ascending clock: the first one at or above the request wins
        if (did_khz(vcoKhz, d) >= mhz * 1000u) { best = d; break; }
    }
    return best;
}
// The MHz to ask for to land EXACTLY on `did`: the floor of its clock, provided the round-up of that floor is `did` again (else 0: unreachable).
constexpr uint32_t request_mhz_for(uint32_t vcoKhz, uint32_t did) {
    const uint32_t m = did_khz(vcoKhz, did) / 1000u;
    return (m != 0u && grid_up_did(vcoKhz, m) == did) ? m : 0u;
}
static_assert(request_mhz_for(kVcoKhz, kStepDid) == kStepReqMhz, "620 MHz lands on DID 29");
static_assert(grid_up_did(kVcoKhz, kStepReqMhz + 1u) == kStepDid - 1u, "621 MHz overshoots to DID 28");
static_assert(grid_up_did(kVcoKhz, kHoldMhz) == 0x21u, "the model reproduces E4 (530 -> 0x21)");

// ---- does a plan need the step? needDispKhz / needDppKhz: the plan's DISPCLK and largest per-plane DPPCLK (DML min_clocks); liveDispKhz: the readback.
enum Need : uint32_t { kNeedNone = 0, kNeedStep = 1, kNeedTooHigh = 2, kNeedDpp = 3, kNeedNoLive = 4 };
constexpr uint32_t step_need(uint32_t needDispKhz, uint32_t needDppKhz, uint32_t liveDispKhz) {
    return liveDispKhz != did_khz(kVcoKhz, kLiveDid) ? kNeedNoLive                 // the design starts only from the proven live 600 MHz
         : needDppKhz > did_khz(kVcoKhz, kLiveDid) ? kNeedDpp                        // DPPCLK is never raised by this path
         : needDispKhz <= liveDispKhz ? kNeedNone
         : needDispKhz <= did_khz(kVcoKhz, kStepDid) ? kNeedStep
         : kNeedTooHigh;                                                            // 642.86 and above: not this design (Linux's single pipe is 1285.7)
}

// ---- the allowlist. Disarmed (or any other message / clock / MHz) it is EXACTLY allow_check(). Armed, the one request DISPCLK 620 MHz is judged here:
// level 4 only, DISPCLK's DPM max (E1b, MHz) must cover the step's 620.69 (>= 621), and the request must be kStepReqMhz exactly (no 601..619, no 621).
constexpr uint32_t kRefStepMax = 32u;          // armed, but the DPM max does not cover 620.69 MHz
constexpr uint32_t allow_check_step(uint32_t level, uint32_t msg, uint32_t param, uint32_t max6, uint32_t max7, bool armed) {
    return (armed && msg == kMsgSetHardMinByFreq && param == param_hardmin(kClkDispclk, kStepReqMhz))
         ? (level != kMaxLevel ? kRefLevel : max6 == 0u ? kRefNoMax : max6 * 1000u < did_khz(kVcoKhz, kStepDid) ? kRefStepMax : kAllow)
         : allow_check(level, msg, param, max6, max7);
}

// ---- the readback rules
enum StepRead : uint32_t { kSrOk = 0, kSrBad = 1, kSrVco = 2, kSrNotYet = 3, kSrOvershoot = 4, kSrDppMoved = 5, kSrBelowStart = 6 };
// The start the step may raise from: decoded, DENTIST agreeing, CHG_DONE, the design's VCO, both clocks at DID 30.
constexpr uint32_t start_check(const Decoded &d) {
    return !(d.ok && d.dentAgree && d.chgDone) ? kSrBad : d.vcoKhz != kVcoKhz ? kSrVco : (d.dispDid != kLiveDid || d.dppDid != kLiveDid) ? kSrBelowStart : kSrOk;
}
// After the raise: DISPCLK at DID 29 exactly, DPPCLK untouched.
constexpr uint32_t raised_check(const Decoded &base, const Decoded &d) {
    return !(d.ok && d.dentAgree && d.chgDone) ? kSrBad : d.vcoKhz != base.vcoKhz ? kSrVco : d.dppDid != base.dppDid ? kSrDppMoved
         : d.dispDid < kStepDid ? kSrOvershoot : d.dispDid > base.dispDid ? kSrBelowStart : d.dispDid != kStepDid ? kSrNotYet : kSrOk;
}
// After the release / unwind: DISPCLK back at its start DID, DPPCLK untouched.
constexpr uint32_t released_check(const Decoded &base, const Decoded &d) {
    return !(d.ok && d.dentAgree && d.chgDone) ? kSrBad : d.dppDid != base.dppDid ? kSrDppMoved
         : d.dispDid > base.dispDid ? kSrBelowStart : d.dispDid != base.dispDid ? kSrNotYet : kSrOk;
}

// ---- raise / release over the hold's interface and owner word (smu_dal_pure.h HoldIo / HoldCtl / hold_next).
enum StepRc : uint32_t { kStOk = 0, kStPre = 1, kStClaim = 2, kStStart = 3, kStMsg = 4, kStPoll = 5, kStMailbox = 6, kStClocks = 7, kStNoIo = 8, kStOvershoot = 9, kStDpp = 10 };
enum StepRelRc : uint32_t { kSlOk = 0, kSlNotHeld = 1, kSlBadRestore = 2, kSlMsg = 3, kSlMailbox = 4, kSlNotBack = 5 };
constexpr uint32_t kStepSettleMs = kHoldSettleMs, kStepVerifyMs = kHoldReleaseVerifyMs, kStepPollMs = 5u;
constexpr uint32_t kHpStepAllow = 64u;    // rep.pre = 64 + the allow_check_step refusal (hold_pre_check passed, the armed allowlist did not)
struct StepRep { uint32_t state, rc, relRc, pre, read, nMsg, flags, khzRaised, khzReleased; };

// Back to the start (shared by the unwind and the release): DISPCLK to the 272 floor, then the readback must reach released_check() == kSrOk.
inline bool step_back(const HoldIo &io, const HoldCtl &c, StepRep &rep, bool *mailboxLost) {
    bool acked = false;
    const uint32_t hr = io.hard_min(io.ctx, kClkDispclk, kRestoreMhz, &acked);
    rep.nMsg++;
    if (hr == kHmMailbox) { *mailboxLost = true; rep.flags |= kHfMailboxLost; return false; }
    Decoded z{};
    for (uint32_t k = 0; k <= kStepVerifyMs / kStepPollMs; k++) {
        if (io.decode(io.ctx, &z) && (rep.read = released_check(c.base, z)) == kSrOk) { rep.khzReleased = z.dispKhz; return true; }
        io.sleep_ms(io.ctx, kStepPollMs);
    }
    rep.khzReleased = z.dispKhz;
    return false;
}
inline void step_stuck(const HoldIo &io, HoldCtl &c, StepRep &rep, uint32_t ev) {
    (void)hold_cas_state(c, ev);
    rep.flags |= kHfStuck;
    if (io.latch_stop != nullptr) io.latch_stop(io.ctx);
    hold_lg(io, kHlStuck, 3u, rep.read, 0u);   // the owner word stays 2: nothing else may send this boot
}

inline uint32_t step_raise(const HoldIo &io, HoldCtl &c, StepRep &rep, uint32_t level, bool e1bOk, bool stopped, uint32_t max6) {
    rep = StepRep{};
    if (io.hard_min == nullptr || io.decode == nullptr || io.sleep_ms == nullptr || io.now_us == nullptr || c.owner == nullptr) { rep.rc = kStNoIo; rep.state = hold_state_now(c); return kStNoIo; }
    rep.pre = hold_pre_check(level, e1bOk, stopped, hold_state_now(c), hold_owner_now(c));
    if (rep.pre == kHpOk) { const uint32_t a = allow_check_step(level, kMsgSetHardMinByFreq, param_hardmin(kClkDispclk, kStepReqMhz), max6, 0u, true); if (a != kAllow) rep.pre = kHpStepAllow + a; }
    if (rep.pre != kHpOk) { rep.rc = kStPre; rep.state = hold_state_now(c); hold_lg(io, kHlRefused, rep.pre, 0u, 0u); return kStPre; }
    if (!hold_cas_owner(c, kOwnerIdle, kOwnerHold)) { rep.rc = kStClaim; rep.state = hold_state_now(c); return kStClaim; }
    if (!hold_cas_state(c, kEvRaise)) { (void)hold_cas_owner(c, kOwnerHold, kOwnerIdle); rep.rc = kStClaim; rep.state = hold_state_now(c); return kStClaim; }
    Decoded a{};
    if (!io.decode(io.ctx, &a) || (rep.read = start_check(a)) != kSrOk) {          // nothing sent: no floor exists
        (void)hold_cas_state(c, kEvNothingSent); (void)hold_cas_owner(c, kOwnerHold, kOwnerIdle);
        rep.rc = kStStart; rep.state = hold_state_now(c); return kStStart;
    }
    c.base = a; c.ackedMask = 0u; c.needKhz[0] = did_khz(kVcoKhz, kStepDid); c.needKhz[1] = 0u;
    hold_lg(io, kHlRaiseBegin, c.needKhz[0], 0u, 0u);
    bool acked = false, mailboxLost = false;
    const uint32_t hr = io.hard_min(io.ctx, kClkDispclk, kStepReqMhz, &acked);      // the ONE raise message: DISPCLK only
    rep.nMsg++;
    if (acked) c.ackedMask = 1u << kClkDispclk;
    hold_lg(io, kHlHardMin, kClkDispclk, hr, acked ? 1u : 0u);
    uint32_t rc = hr == kHmOk ? kStOk : hr == kHmMailbox ? kStMailbox : hr == kHmPollTimeout ? kStPoll : kStMsg;
    mailboxLost = hr == kHmMailbox;
    if (rc == kStOk) {
        rc = kStClocks;
        for (uint32_t k = 0; k <= kStepSettleMs / kStepPollMs; k++) {
            if (io.decode(io.ctx, &a)) {
                rep.read = raised_check(c.base, a);
                if (rep.read == kSrOk) { rc = kStOk; break; }
                if (rep.read == kSrOvershoot) { rc = kStOvershoot; break; }   // above the step: never hold it
                if (rep.read == kSrDppMoved) { rc = kStDpp; break; }
            }
            io.sleep_ms(io.ctx, kStepPollMs);
        }
    }
    rep.khzRaised = a.dispKhz;
    if (rc == kStOk) {
        (void)hold_cas_state(c, kEvHeld);
        rep.flags |= kHfRaised; rep.rc = kStOk; rep.state = hold_state_now(c);
        hold_lg(io, kHlRaised, a.dispKhz, a.dppKhz, 0u);
        return kStOk;
    }
    rep.rc = rc;
    if (!acked && !mailboxLost) { (void)hold_cas_state(c, kEvNothingSent); (void)hold_cas_owner(c, kOwnerHold, kOwnerIdle); }
    else if (!mailboxLost && step_back(io, c, rep, &mailboxLost)) { (void)hold_cas_state(c, kEvUnwound); (void)hold_cas_owner(c, kOwnerHold, kOwnerIdle); rep.flags |= kHfUnwound; }
    else step_stuck(io, c, rep, kEvRaiseStuck);
    rep.state = hold_state_now(c);
    return rc;
}

// The only release: HELD -> RELEASING (one winner). restoreBad (the caller's 4K60 restore did not verify) never releases: STUCK, latched, no message.
inline uint32_t step_release(const HoldIo &io, HoldCtl &c, StepRep &rep, bool restoreBad) {
    if (hold_state_now(c) != kHsHeld) { rep.relRc = kSlNotHeld; return kSlNotHeld; }
    if (restoreBad) {
        if (!hold_cas_state(c, kEvStuck)) { rep.relRc = kSlNotHeld; return kSlNotHeld; }
        rep.relRc = kSlBadRestore; rep.flags |= kHfStuck; rep.state = hold_state_now(c);
        if (io.latch_stop != nullptr) io.latch_stop(io.ctx);
        return kSlBadRestore;
    }
    if (!hold_cas_state(c, kEvRelease)) { rep.relRc = kSlNotHeld; return kSlNotHeld; }
    hold_lg(io, kHlReleaseBegin, 0u, 0u, 0u);
    bool mailboxLost = false;
    if (step_back(io, c, rep, &mailboxLost)) {
        (void)hold_cas_state(c, kEvReleased); (void)hold_cas_owner(c, kOwnerHold, kOwnerIdle);
        rep.flags |= kHfReleased; rep.relRc = kSlOk; rep.state = hold_state_now(c);
        hold_lg(io, kHlReleased, rep.khzReleased, 0u, 0u);
        return kSlOk;
    }
    rep.relRc = mailboxLost ? kSlMailbox : kSlNotBack;
    step_stuck(io, c, rep, kEvStuck);
    rep.state = hold_state_now(c);
    return rep.relRc;
}

} // namespace n48dispstep
