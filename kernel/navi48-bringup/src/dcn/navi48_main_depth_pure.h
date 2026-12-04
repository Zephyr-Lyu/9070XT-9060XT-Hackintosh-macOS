// 0.1.116 (main display rates: what the link REALLY carries). Pure rules, host test tests/g3/main_depth_test.cpp.
//
// Report of 4 Dec 2026 (rc6t, kernel 0.1.109; XFX RX 9070 XT + LG 2560 x 1440, 144 Hz): the firmware trained HBR2 x 4 lanes and lit the monitor
// at 120 Hz with 10 bits per component (30 bits per pixel). The rate list offered 143.973 Hz (604250 kHz) because n48dp2r::link_max_khz counts
// 24 bits per pixel (540000 x 4 x 8 / 24 = 720000 kHz) - right for the second display, whose stream this driver sets to 8 bpc itself, wrong for a
// stream the firmware left at 10 bpc: 540000 x 4 x 8 / 30 = 576000 kHz. The change ran (OTG0 counted 143.3 Hz, "rc 0"), the link could not carry
// it, the monitor stayed black. The firmware itself had picked 120 Hz for the same reason.
//
// The rule: a rate is listed when its pixel clock fits the link at SOME depth this driver sets:
//   * at the depth the firmware's stream has               -> the stream's depth is left as it is (every monitor before 0.1.116);
//   * else, firmware depth above 8 bpc, at 8 bpc (24 bpp)  -> the change sets the stream to 8 bpc (DP_PIXEL_FORMAT depth code, MSA MISC0 depth)
//                                                             and the way back sets the firmware's depth again;
//   * else                                                 -> not listed.
// A stream this file does not understand (compressed, not RGB, unreadable) keeps the rule of before: 24 bpp, nothing about depth is written.
#ifndef NAVI48_MAIN_DEPTH_PURE_H
#define NAVI48_MAIN_DEPTH_PURE_H
#include <stdint.h>
#include "navi48_dp2_pure.h"
#include "navi48_dp2_rate_pure.h"
namespace n48maindepth {
// DPn_DP_PIXEL_FORMAT as dp2e::stage_attributes writes it (mask 0x00010731): encoding type [0], pixel format [5:4] (0 = RGB),
// component depth [10:8] (0 = 6, 1 = 8, 2 = 10, 3 = 12, 4 = 16 bpc), compressed [16]. DPn_DP_MSA_COLORIMETRY [31:24] = MISC0, depth in its bits 7:5.
constexpr uint32_t kFmtKnown = 0x00010731u, kFmtDepthMask = 0x00000700u, kFmtDepthShift = 8u, kFmtOther = kFmtKnown & ~kFmtDepthMask;
constexpr uint32_t kMiscDepthMask = 0xe0000000u, kMiscDepthShift = 29u;
constexpr uint32_t kUnknown = 0u;      // the stream's depth is not understood: the 24 bpp rule of before, no depth step
constexpr uint32_t bpc_of_code(uint32_t code) { return code == 0u ? 6u : code == 1u ? 8u : code == 2u ? 10u : code == 3u ? 12u : code == 4u ? 16u : 0u; }
constexpr uint32_t code_of_bpc(uint32_t bpc) { return bpc == 6u ? 0u : bpc == 8u ? 1u : bpc == 10u ? 2u : bpc == 12u ? 3u : bpc == 16u ? 4u : 7u; }
// The firmware's stream: bits per component, kUnknown unless it is plain RGB, not compressed, and MISC0 names the same depth.
constexpr uint32_t stream_bpc(uint32_t pixelFormat, uint32_t msaColorimetry) {
    if (pixelFormat == 0xffffffffu || msaColorimetry == 0xffffffffu || (pixelFormat & kFmtOther) != 0u) return kUnknown;
    const uint32_t code = (pixelFormat & kFmtDepthMask) >> kFmtDepthShift;
    if (bpc_of_code(code) == 0u || ((msaColorimetry & kMiscDepthMask) >> kMiscDepthShift) != code) return kUnknown;
    return bpc_of_code(code);
}
// kHz of pixel clock the link carries at a depth: 8b/10b, RGB (3 components)
constexpr uint32_t link_max_khz(uint32_t linkKhz, uint32_t lanes, uint32_t bpc) { return bpc ? (uint32_t)((uint64_t)linkKhz * lanes * 8ull / (3ull * bpc)) : 0u; }
constexpr uint32_t kNotListed = 0xffffffffu;
// The depth a row runs at: the firmware's when it fits; 8 bpc when only that fits and lowering is allowed; kNotListed otherwise.
// fwBpc == kUnknown: kUnknown when the row fits the 24 bpp rule of before (listed, depth untouched), else kNotListed.
constexpr uint32_t row_bpc(uint32_t pixKhz, uint32_t linkKhz, uint32_t lanes, uint32_t fwBpc, bool lower) {
    if (fwBpc == kUnknown) return pixKhz <= n48dp2r::link_max_khz(linkKhz, lanes) ? kUnknown : kNotListed;
    if (pixKhz <= link_max_khz(linkKhz, lanes, fwBpc)) return fwBpc;
    if (lower && fwBpc > 8u && pixKhz <= link_max_khz(linkKhz, lanes, 8u)) return 8u;
    return kNotListed;
}
// The three writes that give the stream a depth, placed while the stream is off: right before the plan's first MSA write (the builder writes
// the MSA after "dp video stream off" / "dp stream idle" and before "dp video stream on"). dig = the connector number the plan was built for.
// false = the plan has no such place or no room (the caller refuses the change before anything is written).
inline bool depth_steps(n48dp2r::Plan &p, uint32_t dig, uint32_t bpc) {
    const uint32_t code = code_of_bpc(bpc);
    if (code > 4u || dig > 2u) return false;
    const n48dp2::Regs R = n48dp2::regs(dig);
    unsigned at = p.count, off = p.count, on = p.count;
    for (unsigned i = 0; i < p.count; ++i) {
        const ModeSet::Step &s = p.steps[i].op;
        if (s.op == ModeSet::Op::Delay || s.seg != 2u) continue;
        if (s.dword == R.kPixelFormat || s.dword == R.kMsaColorimetry || s.dword == R.kPixelFormatDb) return false;      // the builder never writes them: a plan that does is not the one this rule knows
        if (s.dword == R.kVidStream && s.op == ModeSet::Op::Update && (s.mask & 1u) && !(s.value & 1u) && off == p.count) off = i;
        if (s.dword == R.kMsa1 && s.op == ModeSet::Op::Write && at == p.count) at = i;
        if (s.dword == R.kVidStream && s.op == ModeSet::Op::Update && (s.mask & 1u) && (s.value & 1u) && on == p.count) on = i;
    }
    if (at == p.count || off == p.count || on == p.count || !(off < at && at < on) || p.count + 3u > n48dp2r::kMaxSteps) return false;
    for (unsigned i = p.count; i > at; --i) p.steps[i + 2u] = p.steps[i - 1u];
    p.steps[at]      = { ModeSet::Step{ ModeSet::Op::Update, 2, false, R.kPixelFormat,    kFmtDepthMask,  code << kFmtDepthShift,  0, "dp component depth" }, 0u };
    p.steps[at + 1u] = { ModeSet::Step{ ModeSet::Op::Update, 2, false, R.kMsaColorimetry, kMiscDepthMask, code << kMiscDepthShift, 0, "msa misc0 depth" }, 0u };
    p.steps[at + 2u] = { ModeSet::Step{ ModeSet::Op::Update, 2, false, R.kPixelFormatDb,  1u,             1u,                      0, "dp pixel format update" }, 0u };
    p.count += 3u;
    return true;
}
}   // namespace n48maindepth
#endif
