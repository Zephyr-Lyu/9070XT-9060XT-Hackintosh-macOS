#pragma once
#include <stdint.h>

// Verb 109 `ufclear <0|2|both> [dry]` (0.0.665): clear the sticky OPTC underflow flag of ODM0 (the DP main) and/or ODM2 (the HDMI secondary) ONCE, so a
// later read-only watch can tell WHEN an underflow happens. Nothing else is written: no timing, no plane, no clock, no interrupt enable.
// The only register write is a read-modify-write of OPTC_UNDERFLOW_CLEAR (bit 12, a write-1 strobe) into ODMn_OPTC_INPUT_GLOBAL_CONTROL - what Linux
// optc1_clear_optc_underflow and the kext's own disp2 step 1 / mode-trial P1b do. Every write passes write_allowed() (this verb's guard: these two
// addresses, a value that differs from the value just read in bit 12 only) and THEN the DCN write allowlist (dcn_wreg), unchanged.
// Refused, before any write: an unreadable register, OPTC_INPUT_SOFT_RESET set (the RMW would write the reset back), the main OTG0 totals not the saved
// 4K60 (3999/2221), a disp2 call or a mode trial running. A strobe that reads back set is written back 0 once (a level would blind the detector), as P1b.
// 0.0.675: target `hubp0` (arg bit 2, ALONE - never combined with the ODM targets, the out layout holds two targets): the main HUBP0's sticky
// HUBP_UNDERFLOW_STATUS [30:28] (DCHUBP_CNTL, abs 0x3AB4) cleared ONCE by HUBP_UNDERFLOW_CLEAR (bit 31) - what Linux hubp1_clear_underflow writes. Linux
// leaves bit 31 set; here, as for the OPTC strobe, a bit 31 that reads back set is written back 0 once, so the status stays a live detector (the HDMI
// measure health rule reads it). Refused before any write: unreadable, HUBP_SOFT_RESET (bit 2) set, HUBP_TIMEOUT_STATUS_CLEAR (bit 26) or bit 31 already
// set (the RMW would strobe / keep them). Every target: refused while a DP 4K120 owner holds the main scanout.
// Host test: tests/native_ufclear_test.cpp (+ native_ufclear_plant.sh).
namespace n48uf {

constexpr uint32_t kSeg2 = 0x34C0u;
constexpr uint32_t kOptc0 = kSeg2 + 0x1ACAu;      // ODM0_OPTC_INPUT_GLOBAL_CONTROL, abs 0x4F8A
constexpr uint32_t kOptc2 = kSeg2 + 0x1AEAu;      // ODM2_OPTC_INPUT_GLOBAL_CONTROL, abs 0x4FAA
constexpr uint32_t kOtg0HTotal = kSeg2 + 0x1B2Au, kOtg0VTotal = kSeg2 + 0x1B2Fu;   // abs 0x4FEA / 0x4FEF
constexpr uint32_t kMainHTotal = 3999u, kMainVTotal = 2221u;                        // the installed 4K60 main (register values = totals - 1)
// dcn_4_1_0_sh_mask.h ODMn_OPTC_INPUT_GLOBAL_CONTROL
constexpr uint32_t kSoftReset = 0x00000001u, kIntEn = 0x00000100u, kStatus = 0x00000400u, kIntStatus = 0x00000800u, kClear = 0x00001000u, kCurrent = 0x00002000u;
constexpr uint32_t kUnreadable = 0xFFFFFFFFu;
// dcn_4_1_0_sh_mask.h HUBP0_DCHUBP_CNTL (regHUBP0_DCHUBP_CNTL 0x05f4, segment 2)
constexpr uint32_t kHubp0 = kSeg2 + 0x5F4u;       // abs 0x3AB4
constexpr uint32_t kHubpSoftReset = 0x00000004u, kHubpTimeoutClear = 0x04000000u, kHubpStatus = 0x70000000u, kHubpClear = 0x80000000u;

// arg: bits 0..1 the targets (1 = ODM0, 2 = ODM2, 3 = both), bit 8 = dry run (read and plan only, no write). Anything else is refused.
constexpr uint64_t kArgOdm0 = 1u, kArgOdm2 = 2u, kArgHubp0 = 4u, kArgDry = 0x100u;
constexpr bool arg_ok(uint64_t arg) {
    return (arg & ~(kArgOdm0 | kArgOdm2 | kArgHubp0 | kArgDry)) == 0u && (arg & (kArgOdm0 | kArgOdm2 | kArgHubp0)) != 0u &&
           (!(arg & kArgHubp0) || (arg & (kArgOdm0 | kArgOdm2)) == 0u);
}

enum Status : uint32_t { kOk = 0, kBadArg = 1, kNoDevice = 2, kBusy = 3, kTrialActive = 4, kMainMoved = 5, kUnreadableReg = 6, kSoftResetSet = 7,
                         kNotCleared = 8, kDryRun = 9, kDpOwned = 10, kHubpBitsSet = 11 };
constexpr const char *status_name(uint32_t s) {
    return s == kOk ? "OK: cleared and read back clear" : s == kBadArg ? "bad argument" : s == kNoDevice ? "no bound DCN device" : s == kBusy ? "a disp2 / ufclear call is running" :
           s == kTrialActive ? "a mode trial is running (its own underflow detector)" : s == kMainMoved ? "the main OTG0 is not the saved 4K60: nothing written" :
           s == kUnreadableReg ? "a register read 0xFFFFFFFF: nothing written" : s == kSoftResetSet ? "OPTC_INPUT_SOFT_RESET is set: nothing written" :
           s == kNotCleared ? "written, but OCCURRED_STATUS still reads set (an underflow is ongoing, or the write was refused)" : s == kDryRun ? "dry run: read and planned, nothing written" :
           s == kDpOwned ? "a DP 4K120 owner holds the main scanout: nothing written" :
           s == kHubpBitsSet ? "HUBP0 soft reset, timeout-clear or underflow-clear already set: nothing written" : "?";
}

// The value a clear writes: the register as read, with the strobe set. Bit 10 / 11 / 13 are status (read-only); writing them back is what an RMW does
// (Linux REG_UPDATE) and has no effect.
constexpr uint32_t clear_bit(uint32_t abs) { return abs == kHubp0 ? kHubpClear : kClear; }
constexpr uint32_t status_bits(uint32_t abs) { return abs == kHubp0 ? kHubpStatus : kStatus; }
constexpr uint32_t clear_value(uint32_t abs, uint32_t read) { return read | clear_bit(abs); }
// Refuse before any write: the RMW would write back a reset, or keep / fire another strobe.
constexpr bool before_ok(uint32_t abs, uint32_t read) {
    return read != kUnreadable && (abs == kHubp0 ? (read & (kHubpSoftReset | kHubpTimeoutClear | kHubpClear)) == 0u : (read & kSoftReset) == 0u);
}
// This verb's own write guard, applied before the allowlist: one of the two OPTC registers, and a value equal to the value just read except bit 12.
constexpr bool write_allowed(uint32_t abs, uint32_t value, uint32_t readBefore) {
    return (abs == kOptc0 || abs == kOptc2 || abs == kHubp0) && readBefore != kUnreadable &&
           (abs == kHubp0 ? (readBefore & (kHubpSoftReset | kHubpTimeoutClear)) == 0u : (readBefore & kSoftReset) == 0u) &&
           ((value ^ readBefore) & ~clear_bit(abs)) == 0u;
}

struct Target { uint32_t abs, before, written, after, strobeBack; bool wrote, rewrote; };
struct Result { uint32_t status, nTargets, mainH, mainV; Target t[2]; };

// Env: uint32_t rd(uint32_t abs); void wr(uint32_t abs, uint32_t v) (the allowlisted write); bool d2_try_busy(); void d2_release();
// bool trial_busy(); bool dp_busy(); bool device(). Every check happens before the first write; the targets are written ODM0 first, then ODM2.
template<class Env> Result run(Env &e, uint64_t arg) {
    Result r = {};
    if (!arg_ok(arg)) { r.status = kBadArg; return r; }
    if (!e.device()) { r.status = kNoDevice; return r; }
    if (!e.d2_try_busy()) { r.status = kBusy; return r; }
    const bool dry = (arg & kArgDry) != 0u;
    do {
        if (e.trial_busy()) { r.status = kTrialActive; break; }
        if (e.dp_busy()) { r.status = kDpOwned; break; }
        r.mainH = e.rd(kOtg0HTotal); r.mainV = e.rd(kOtg0VTotal);
        if (r.mainH == kUnreadable || r.mainV == kUnreadable) { r.status = kUnreadableReg; break; }
        if ((r.mainH & 0x7FFFu) != kMainHTotal || (r.mainV & 0x7FFFu) != kMainVTotal) { r.status = kMainMoved; break; }
        const uint32_t want[3] = { kOptc0, kOptc2, kHubp0 }; const uint64_t bit[3] = { kArgOdm0, kArgOdm2, kArgHubp0 };
        for (unsigned i = 0; i < 3u && r.nTargets < 2u; i++) if (arg & bit[i]) { r.t[r.nTargets].abs = want[i]; r.t[r.nTargets].before = e.rd(want[i]); r.nTargets++; }
        bool ok = true;
        for (unsigned i = 0; i < r.nTargets; i++) {
            if (r.t[i].before == kUnreadable) { r.status = kUnreadableReg; ok = false; break; }
            if (!before_ok(r.t[i].abs, r.t[i].before)) { r.status = r.t[i].abs == kHubp0 ? kHubpBitsSet : kSoftResetSet; ok = false; break; }
        }
        if (!ok) break;
        for (unsigned i = 0; i < r.nTargets; i++) r.t[i].written = clear_value(r.t[i].abs, r.t[i].before);
        if (dry) { r.status = kDryRun; break; }
        r.status = kOk;
        for (unsigned i = 0; i < r.nTargets; i++) {
            Target &t = r.t[i];
            if (!write_allowed(t.abs, t.written, t.before)) { r.status = kNotCleared; continue; }
            e.wr(t.abs, t.written); t.wrote = true;
            t.after = e.rd(t.abs);
            const uint32_t clr = clear_bit(t.abs);
            if (t.after != kUnreadable && (t.after & clr)) {               // the strobe reads back as a level: write it back 0 once
                t.strobeBack = t.after & ~clr;
                if (write_allowed(t.abs, t.strobeBack, t.after)) { e.wr(t.abs, t.strobeBack); t.rewrote = true; t.after = e.rd(t.abs); }
            }
            if (t.after == kUnreadable || (t.after & (status_bits(t.abs) | clr))) r.status = kNotCleared;
        }
    } while (false);
    e.d2_release();
    return r;
}

// 12 of the 13 accel scalars: out[0] status | targets << 8, [1] main H | main V << 32, then per target (2 + 5 i): abs, before, written, after,
// flags (bit0 wrote, bit1 rewrote)
constexpr unsigned kOutWords = 12u;
inline void fill(const Result &r, uint64_t *out, unsigned n) {
    if (!out || n < kOutWords) return;
    for (unsigned i = 0; i < kOutWords; i++) out[i] = 0u;
    out[0] = (uint64_t)r.status | ((uint64_t)r.nTargets << 8); out[1] = (uint64_t)r.mainH | ((uint64_t)r.mainV << 32);
    for (unsigned i = 0; i < r.nTargets && i < 2u; i++) {
        const Target &t = r.t[i]; uint64_t *o = out + 2 + 5 * i;
        o[0] = t.abs; o[1] = t.before; o[2] = t.written; o[3] = t.after; o[4] = (t.wrote ? 1u : 0u) | (t.rewrote ? 2u : 0u);
    }
}

} // namespace n48uf
