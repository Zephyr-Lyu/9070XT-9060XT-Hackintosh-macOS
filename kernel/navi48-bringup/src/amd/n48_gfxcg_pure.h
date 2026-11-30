// roadmap-4k160 887: GFX clock gating (pure: no kernel, no IO; host test tests/gfxcg_test.cpp).
//
// Measured 12 Nov 2026 (c4/fan/log2-zero-on-detail-1747.csv): at an idle desktop this driver's card draws 61..63 W, the GFX core runs at
// 486 MHz / 0.63 V and reports "activity 100 %"; Linux on the same machine and monitors draws 29..41 W with the core at 0..14 MHz
// (linux-yakalama/ham*/amdgpu_pm_info). The driver never enabled the core's clock gating: RLC_CGCG_CGLS_CTRL still has its reset
// value 0x0001003c (CGCG_EN / CGLS_EN off), so the firmware never sees an idle core and none of its deep-sleep features act.
//
// This is Linux's gfx_v12_0_update_gfx_clock_gating(enable) for GC 12.0.1 with soc24.c's cg_flags (CGCG, CGLS, MGCG, 3D CGCG, 3D CGLS,
// repeater FGCG, SRAM FGCG, perf clock), register by register in Linux's order, inside the RLC safe mode (reference text:
// c4/power/linux-gfx12-clock-gating.txt). Opt-in: NVRAM navi48-gfxcg=1. The kernel glue runs it once at boot, after the ladder proved
// the command processor and before anything else uses it, with a ring test before and after; a failed readback or ring test puts every
// register back to the value it had.
#pragma once
#include <stdint.h>
namespace n48gfxcg {
enum Reg : uint32_t {          // gc_12_0_0_offset.h (offset, BASE_IDX)
    SafeMode,                  // regRLC_SAFE_MODE          0x0980, 1
    MgcgOverride,              // regRLC_CGTT_MGCG_OVERRIDE 0x4c48, 1
    CgcgCtrl,                  // regRLC_CGCG_CGLS_CTRL     0x4c49, 1
    CgcgCtrl3D,                // regRLC_CGCG_CGLS_CTRL_3D  0x4cc5, 1
    WptrPoll,                  // regCP_RB_WPTR_POLL_CNTL   0x0f62, 0
    CpIntCntl,                 // regCP_INT_CNTL            0x1de9, 0
    CpIntCntlRing0,            // regCP_INT_CNTL_RING0      0x1e0a, 0
    Sdma0Cgcg,                 // regSDMA0_RLC_CGCG_CTRL    0x0055, 0
    Sdma1Cgcg,                 // regSDMA1_RLC_CGCG_CTRL    0x0655, 0
    RlcCntl,                   // regRLC_CNTL               0x4c00, 1
    RegCount
};
constexpr uint32_t kOffset[RegCount] = { 0x0980u, 0x4c48u, 0x4c49u, 0x4cc5u, 0x0f62u, 0x1de9u, 0x1e0au, 0x0055u, 0x0655u, 0x4c00u };
constexpr int kBaseIdx[RegCount] = { 1, 1, 1, 1, 0, 0, 0, 0, 0, 1 };
inline const char *reg_name(uint32_t r) {
    static const char *n[RegCount] = { "RLC_SAFE_MODE", "RLC_CGTT_MGCG_OVERRIDE", "RLC_CGCG_CGLS_CTRL", "RLC_CGCG_CGLS_CTRL_3D", "CP_RB_WPTR_POLL_CNTL",
                                       "CP_INT_CNTL", "CP_INT_CNTL_RING0", "SDMA0_RLC_CGCG_CTRL", "SDMA1_RLC_CGCG_CTRL", "RLC_CNTL" };
    return r < RegCount ? n[r] : "?";
}
// gc_12_0_0_sh_mask.h
constexpr uint32_t kSafeCmd = 0x1u, kSafeMessageShift = 1u;
constexpr uint32_t kOvRlcRepeaterFgcg = 0x1u, kOvRlcCgttSclk = 0x2u, kOvGfxipMgcg = 0x4u, kOvGfxipCgcg = 0x8u, kOvGfxipCgls = 0x10u,
                   kOvGrbmCgttSclk = 0x20u, kOvGfxipMgls = 0x40u, kOvGfxip3dCg = 0x80u, kOvGfxipFgcg = 0x100u, kOvGfxipRepeaterFgcg = 0x200u,
                   kOvPerfmonClock = 0x400u;
constexpr uint32_t kCgcgEn = 0x1u, kCglsEn = 0x2u, kCglsDelayMask = 0xFCu, kCglsDelayShift = 2u, kCgcgIdleMask = 0x07FFFF00u, kCgcgIdleShift = 8u;
constexpr uint32_t kIntCmpBusy = 0x00040000u, kIntCntxBusy = 0x00080000u, kIntCntxEmpty = 0x00100000u, kIntGfxIdle = 0x00200000u;
constexpr uint32_t kIdleInts = kIntCmpBusy | kIntCntxBusy | kIntCntxEmpty | kIntGfxIdle;
constexpr uint32_t kSdmaCgcgIntEnable = 0x2u;
constexpr uint32_t kRlcEnable = 0x1u;                       // RLC_CNTL.RLC_ENABLE_F32 (Linux's is_rlc_enabled)
constexpr uint32_t kSafePolls = 10000u, kSafePollUs = 10u;  // 100 ms, Linux's usec_timeout

// The values Linux writes ("enable cgcg FSM(0x0000363F)", "IDLE_POLL_COUNT(0x00900100)")
constexpr uint32_t cgcg_ctrl_on(uint32_t v) {
    v = (v & ~kCgcgIdleMask) | (0x36u << kCgcgIdleShift) | kCgcgEn;
    return (v & ~kCglsDelayMask) | (0xFu << kCglsDelayShift) | kCglsEn;
}
constexpr uint32_t wptr_poll_on(uint32_t) { return 0x00900100u; }
constexpr uint32_t kOvCoarse = kOvGfxipCgcg | kOvGfxipCgls | kOvGfxip3dCg;
constexpr uint32_t kOvMedium = kOvGrbmCgttSclk | kOvRlcCgttSclk | kOvGfxipMgcg;
constexpr uint32_t kOvRepeater = kOvGfxipRepeaterFgcg | kOvRlcRepeaterFgcg;
constexpr uint32_t kOvAll = kOvCoarse | kOvMedium | kOvRepeater | kOvGfxipFgcg | kOvPerfmonClock;      // MGLS is not in soc24's flags: untouched

enum class Result : uint32_t { Off, NoRlc, RingBefore, EnterTimeout, Readback, RingAfter, Applied };
inline const char *result_name(Result r) {
    switch (r) {
    case Result::Off: return "off"; case Result::NoRlc: return "rlc-not-enabled"; case Result::RingBefore: return "ring-test-before-failed";
    case Result::EnterTimeout: return "safe-mode-timeout"; case Result::Readback: return "readback-mismatch";
    case Result::RingAfter: return "ring-test-after-failed"; case Result::Applied: return "applied";
    }
    return "?";
}
struct Report {
    Result result = Result::Off;
    bool rolledBack = false, entered = false, sdma1 = false;
    uint32_t safePolls = 0, writes = 0;
    uint32_t before[RegCount]{}, after[RegCount]{};
};
// IO: uint32_t read(Reg); void write(Reg, uint32_t); void delay_us(uint32_t);
template<class IO> bool safe_enter(IO &io, Report &r) {
    io.write(SafeMode, kSafeCmd | (1u << kSafeMessageShift)); ++r.writes;
    for (r.safePolls = 0; r.safePolls < kSafePolls; ++r.safePolls) {
        if (!(io.read(SafeMode) & kSafeCmd)) { r.entered = true; return true; }
        io.delay_us(kSafePollUs);
    }
    return false;
}
template<class IO> void safe_exit(IO &io, Report &r) { io.write(SafeMode, kSafeCmd); ++r.writes; }
template<class IO> void rmw(IO &io, Report &r, Reg reg, uint32_t value) {      // Linux's "if (def != data) WREG32"
    if (io.read(reg) != value) { io.write(reg, value); ++r.writes; }
}
template<class IO> void snapshot(IO &io, uint32_t *v, bool sdma1) {
    for (uint32_t k = MgcgOverride; k < RegCount; ++k) v[k] = (k == Sdma1Cgcg && !sdma1) ? 0u : io.read(static_cast<Reg>(k));
}
inline bool verify(const uint32_t *v) {
    return !(v[MgcgOverride] & kOvAll) && (v[CgcgCtrl] & (kCgcgEn | kCglsEn)) == (kCgcgEn | kCglsEn) &&
           (v[CgcgCtrl3D] & (kCgcgEn | kCglsEn)) == (kCgcgEn | kCglsEn);
}
// gfx_v12_0_update_gfx_clock_gating(true) between the safe-mode enter and exit, in Linux's order.
template<class IO> void program_on(IO &io, Report &r) {
    // coarse grain
    rmw(io, r, MgcgOverride, io.read(MgcgOverride) & ~kOvCoarse);
    rmw(io, r, CgcgCtrl, cgcg_ctrl_on(io.read(CgcgCtrl)));
    rmw(io, r, CgcgCtrl3D, cgcg_ctrl_on(io.read(CgcgCtrl3D)));
    rmw(io, r, WptrPoll, wptr_poll_on(io.read(WptrPoll)));
    io.write(CpIntCntl, io.read(CpIntCntl) | kIdleInts); ++r.writes;
    io.write(Sdma0Cgcg, io.read(Sdma0Cgcg) | kSdmaCgcgIntEnable); ++r.writes;
    if (r.sdma1) { io.write(Sdma1Cgcg, io.read(Sdma1Cgcg) | kSdmaCgcgIntEnable); ++r.writes; }
    // medium grain, repeater FGCG, SRAM FGCG, perf clock
    rmw(io, r, MgcgOverride, io.read(MgcgOverride) & ~kOvMedium);
    rmw(io, r, MgcgOverride, io.read(MgcgOverride) & ~kOvRepeater);
    rmw(io, r, MgcgOverride, io.read(MgcgOverride) & ~kOvGfxipFgcg);
    rmw(io, r, MgcgOverride, io.read(MgcgOverride) & ~kOvPerfmonClock);
    // the idle interrupts of ME 0 / pipe 0 (gfx_v12_0_enable_gui_idle_interrupt)
    io.write(CpIntCntlRing0, io.read(CpIntCntlRing0) | kIdleInts); ++r.writes;
}
// Every register back to its value before, in the reverse order of the first writes (the override bits last: gating off before its controls).
template<class IO> void restore(IO &io, Report &r) {
    static const Reg order[] = { CpIntCntlRing0, Sdma1Cgcg, Sdma0Cgcg, CpIntCntl, WptrPoll, CgcgCtrl3D, CgcgCtrl, MgcgOverride };
    for (Reg reg : order) {
        if (reg == Sdma1Cgcg && !r.sdma1) continue;
        io.write(reg, r.before[reg]); ++r.writes;
    }
}
// The whole step. ring_test() is the command processor's own proof (cp_ring_test_scratch); it must pass BEFORE anything is written
// (otherwise a failure afterwards would prove nothing) and again with the gating on.
// IO adds: bool ring_test();
template<class IO> bool enable(IO &io, Report &r, bool sdma1) {
    r = Report{}; r.sdma1 = sdma1;
    if (!(io.read(RlcCntl) & kRlcEnable)) { r.result = Result::NoRlc; return false; }
    if (!io.ring_test()) { r.result = Result::RingBefore; return false; }
    snapshot(io, r.before, sdma1);
    if (!safe_enter(io, r)) {
        // The RLC did not acknowledge: nothing was programmed. Leave the request the way Linux's exit would.
        safe_exit(io, r); r.result = Result::EnterTimeout; return false;
    }
    program_on(io, r);
    safe_exit(io, r);
    snapshot(io, r.after, sdma1);
    Result bad = Result::Applied;
    if (!verify(r.after)) bad = Result::Readback;
    else if (!io.ring_test()) bad = Result::RingAfter;
    if (bad == Result::Applied) { r.result = Result::Applied; return true; }
    // Back to the values before, inside the safe mode when the RLC still answers; outside it otherwise (gating off is always allowed).
    Report scratch{};
    const bool in = safe_enter(io, scratch);
    restore(io, r);
    if (in) safe_exit(io, scratch);
    r.writes += scratch.writes; r.rolledBack = true; r.result = bad;
    snapshot(io, r.after, sdma1);
    return false;
}
} // namespace n48gfxcg
