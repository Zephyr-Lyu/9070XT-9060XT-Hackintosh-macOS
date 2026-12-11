#pragma once
#include <stdint.h>
// 0.0.673 DP 4K120 LINK TEST: the decisions of navi48_dp_linktest.inc, host-tested (tests/native_dp_linktest_test.cpp). No IO here.
// What the test is: ONE forward 4K60 -> 4K120 (DisplayID 4000x2287 @1097.75 MHz, HBR3 x4, FEC, DSC 8 slices, ODM 2:1 on pipes 0+3, live 600 MHz DISPCLK) per boot, through the
// n48dpco::Coordinator forward order, with the main scanout HELD (the last frame stays on both halves; no paired presentation) and HDMI 165
// kept. Success = OTG0 measured 120 and OTG2 165; then HDMI present admission reopens. There is NO 4K60 return in this build (not
// automatic, not manual): the clock floor and the 4K120 stay until a reboot. The user accepted that the ASUS desktop needs a reboot.
namespace n48dplt {

enum Op : uint32_t { OpStatus = 0, OpPlan = 1, OpGo = 2, OpClockOnly = 3 };
// Separate consent from full GO; a clock-only result never authorizes modeset.
constexpr uint64_t kClockOnlyMagic = 0x214b4c4354455645ull; // "EVETCLK!"
constexpr uint32_t kClockOnlyHeldState = 5u;
// faultStage has this additional meaning ONLY when faultPhase == Quiesce (28).
// Zero remains unknown for older drivers. Other phase/stage values are unchanged.
enum QuiesceStep : uint32_t {
    QuiesceUnknown = 0, QuiesceEntry, QuiescePauseRequest, QuiescePauseDrain,
    QuiesceLegacyMapping, QuiesceSurface, QuiesceSnapshot, QuiesceFramePool,
    QuiesceFramebufferBegin, QuiesceFramebufferMode, QuiesceFrameRange,
    QuiesceSnapshotRange, QuiesceCursorDeadline, QuiesceCursorPrepare,
    QuiesceCompletion, QuiesceHoldBegin, QuiesceHoldMark
};
// OpGo needs this exact second scalar ("EVET120!" in ASCII): the host tool sends it only after the user typed EVET.
constexpr uint64_t kGoMagic = 0x2130323154455645ull;

// Read-only preconditions (no lease, no AUX, no write) - OpPlan reports exactly these and OpGo requires them first.
enum Pre : uint32_t {
    PreOk = 0, PreNotArmed, PreAlreadyRan, PreClosing, PreNoDisplay, PreDmubOff, PreMainTiming, PreHdmiTiming, PreHdmiMode, PreDig1,
    PreProfile60, PreScanNotAcquired, PreBusy, PreUnqualified,
    PreCursorUnavailable, // appended: existing diagnostic values remain stable
// DP51-BEGIN
    PreClockOnlyUnavailable, // missing early-UCLK lifetime claim or failed early DAL
    PreHdmiOwnTimingUnqualified // DP54: missing live pipe-1 PSTATE precedent; no mutation permitted
#if 0
// DP51-END
    PreClockOnlyUnavailable // missing early-UCLK lifetime claim or failed early DAL
// DP51-BEGIN
#endif
// DP51-END
};
struct Live {
    bool armed, ran, closing, display, dmub;   // dmub: boot-arg navi48-dmubcmd latched and the DMUB state not poisoned
    uint32_t otg0H, otg0V, otg2H, otg2V;   // raw OTG_H_TOTAL / OTG_V_TOTAL (total - 1), masked by the caller
    uint32_t hdmiMode;                     // the HDMI trial gate's current mode (4 = 1080p165)
    bool dig1DpSst, profile60Valid, scanAcquired, busy;
    bool hardwareQualified; // explicit integration evidence; never inferred from opt-in
    bool cursorReady; // provider reports boot hardware cursor ready; owned image capture still required
    uint32_t expectedOtg0H = 0, expectedOtg0V = 0; // 0 = legacy reference 4K60 totals (kMainH / kMainV)
};
// HDMI 1080p165 = navi48_hdmi_mode_plans.h mode 4 (2080 x 1136): the timing the 4K120 SECONDARY_SYNC values were computed for
// (dp-high-refresh/dfs621/4k120odm2-disp621.json secondary_timing). The main is the installed 4K60 (4000 x 2222).
constexpr uint32_t kMainH = 3999, kMainV = 2221, kHdmiH = 2079, kHdmiV = 1135, kHdmiMode165 = 4;
inline Pre pre_check(const Live &l) {
    if (!l.armed) return PreNotArmed;
    if (!l.hardwareQualified) return PreUnqualified;
    if (l.ran) return PreAlreadyRan;
    if (l.closing) return PreClosing;
    if (!l.display) return PreNoDisplay;
    if (!l.cursorReady) return PreCursorUnavailable;
    if (!l.dmub) return PreDmubOff;
    const uint32_t wantH = l.expectedOtg0H ? l.expectedOtg0H : kMainH;
    const uint32_t wantV = l.expectedOtg0V ? l.expectedOtg0V : kMainV;
    if (l.otg0H != wantH || l.otg0V != wantV) return PreMainTiming;
// DP51-BEGIN
    if (l.otg2H == 2199u && l.otg2V == 1124u && l.hdmiMode == 1u) return PreHdmiOwnTimingUnqualified;
// DP51-END
    if (l.otg2H != kHdmiH || l.otg2V != kHdmiV) return PreHdmiTiming;
    if (l.hdmiMode != kHdmiMode165) return PreHdmiMode;
    if (!l.dig1DpSst) return PreDig1;
    if (!l.profile60Valid) return PreProfile60;
    if (!l.scanAcquired) return PreScanNotAcquired;
    if (l.busy) return PreBusy;
    return PreOk;
}

// The sink's receiver capabilities (DPCD 0x000..0x00F, or the extended 0x2200..0x220F when 0x00E bit 7 says they exist; the training
// interval always from 0x00E - Linux v6.16 dp_retrieve_lttpr_cap / get_training_aux_rd_interval). Source / training fixed by Codex's code:
// HBR3 (0x1e) x4, enhanced framing (0x101 = 0x84), TPS4, 0.5 % down-spread (0x107 = 0x10).
enum Sink : uint32_t { SinkOk = 0, SinkRev, SinkRate, SinkLanes, SinkEnhanced, SinkTps4, SinkDownspread, SinkInterval, SinkMissingExtended };
struct Waits { uint32_t cr_us, eq_us; };
inline Sink sink_check(const uint8_t base[16], const uint8_t ext[16], Waits &w) {
    w = Waits{0, 0};
    if ((base[0x0e] & 0x80) && !ext) return SinkMissingExtended;
    const uint8_t *c = (base[0x0e] & 0x80) && ext ? ext : base;
    if (c[0] < 0x14) return SinkRev;                    // This fixed TPS4/FEC path requires DP1.4.
    if (c[1] < 0x1e) return SinkRate;
    if ((c[2] & 0x1f) < 4) return SinkLanes;
    if (!(c[2] & 0x80)) return SinkEnhanced;
    if (!(c[3] & 0x80)) return SinkTps4;
    if (!(c[3] & 0x01)) return SinkDownspread;
    const uint32_t v = base[0x0e] & 0x7f;
    if (v > 4) return SinkInterval;
    // DP 1.4+: clock recovery waits 100 us; EQ the interval (0 = 400 us, n = n x 4 ms).
    w = Waits{100u, v == 0 ? 400u : v * 4000u};
    return SinkOk;
}

// Frame-counter rate over a measured window: within +-2 frames (Codex's verifyRates rule). counts are the 24-bit OTG frame counts.
inline bool rate_ok(uint32_t before, uint32_t after, uint64_t elapsed_us, uint32_t hz) {
    if (before == UINT32_MAX || after == UINT32_MAX || (hz != 60 && hz != 120 && hz != 165)) return false;
    if (elapsed_us < 150000 || elapsed_us > 400000) return false;
    const uint64_t frames = (after - before) & 0xffffffu, expect_x1e6 = elapsed_us * hz;
    return frames * 1000000ull + 2000000ull >= expect_x1e6 && frames * 1000000ull <= expect_x1e6 + 2000000ull;
}

// After a failed / refused OpGo: what the owner does with what it holds. Nothing here writes a display register.
//   untouched  (no AUX / MMIO / firmware attempt yet): cancel everything - lease, scan hold, transport - as if nothing happened.
//   touched    : keep the scan hold (main frozen), keep the clock floor and transport poison; reopen ONLY HDMI present admission so the
//                HDMI desktop keeps running (a closed lease longer than ~5 s makes Metal21 fail the HDMI scanout closed).
enum Cleanup : uint32_t { CleanupNone = 0, CleanupCancel, CleanupOpenHdmi };
inline Cleanup cleanup_after(bool leaseTaken, bool touched, bool live) {
    if (live) return CleanupOpenHdmi;        // success also reopens HDMI presents (done by producer_resume)
    if (!leaseTaken) return CleanupNone;
    return touched ? CleanupOpenHdmi : CleanupCancel;
}

}  // namespace n48dplt
