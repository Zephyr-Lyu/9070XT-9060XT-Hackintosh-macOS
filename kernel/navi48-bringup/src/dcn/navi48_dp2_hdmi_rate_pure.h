// roadmap-4k160 hp3 (live hot-plug, stage P3 / H2): a refresh-rate change of the second-display slot while it drives the HDMI connector. Pure. No I/O.
// The plan is RX4Darwin's ModeSet TMDS modeset (amdgpu's dc_commit for a stream whose timing changes, Target.dp = false) for PIPE 1 on UNIPHY_D / DIG3:
//   DPG blank -> AVMUTE, 3 frames -> stream encoder off -> OTG1 off -> TRANSMITTER disable -> SET_PIXEL_CLOCK (PLL3, crtc 1) -> OTG1 timing -> on ->
//   DIG BE in HDMI mode -> STREAM_SETUP -> HDMI_CONTROL (scrambler + quarter-rate clock channel from 340 MHz) -> SCDC TMDS_CONFIG over DDC3 (only a sink
//   with SCDC) -> BE <- FE, FE in HDMI mode, mapper, FIFO -> TRANSMITTER enable -> viewport -> unblank -> AVMUTE off,
// with the display model's image of pipe 1 for the new timing written while OTG1 is stopped (the same image the DisplayPort rate engine writes; the pipe
// timings of the table were run on this pipe at 60 / 120 / 144 / 165 Hz over DisplayPort). The four firmware commands are rebuilt by the engine with the
// builders the H1 bring-up proved on the card (dcn41_dmub_build_*: HPO instance 0, connector object 0x0C), in the order the plan names them (cmd_role).
#ifndef N48_DP2_HDMI_RATE_PURE_H
#define N48_DP2_HDMI_RATE_PURE_H
#include <stdint.h>
#include "navi48_dp2_rate_pure.h"
#include "navi48_dp2_hdmi_pure.h"
namespace n48dp2hr {
constexpr uint32_t kMaxTmdsKhz = ModeSet::kMaxTmdsKHz, kScrambleFromKhz = ModeSet::kScrambleFromKHz;
constexpr uint8_t kHdmiMode = 3u;                                     // atom digmode / DIG_FE / BE mode HDMI
enum class Cmd : uint32_t { XmitDisable = 0, PixelClock = 1, StreamSetup = 2, XmitEnable = 3, Count = 4 };
constexpr Cmd cmd_role(uint32_t arg) { return arg < (uint32_t)Cmd::Count ? (Cmd)arg : Cmd::Count; }

// The HDMI monitor's limit (EDID HF-VSDB / max TMDS), as the pixel clock the table may carry: <= 600 MHz; > 340 MHz only with SCDC; 0 = no HDMI 2.0 block =
// HDMI 1.x: 340 MHz is not promised either -> the DVI limit (165 MHz) stays, as in stage H1.
constexpr uint32_t sink_limit_khz(bool hasHf, uint32_t hfMaxTmdsKhz, bool scdc) {
    if (!hasHf) return n48dp2h::kMaxDviKhz;
    const uint32_t cap = hfMaxTmdsKhz ? (hfMaxTmdsKhz < kMaxTmdsKhz ? hfMaxTmdsKhz : kMaxTmdsKhz) : kScrambleFromKhz;
    return scdc ? cap : (cap < kScrambleFromKhz ? cap : kScrambleFromKhz);
}
// The DisplayPort-shaped limit the table builder takes (n48dp2r::link_max_khz(link, 4) = pixel kHz)
constexpr uint32_t link_khz_for(uint32_t pixKhz) { return (uint32_t)(((uint64_t)pixKhz * 24ull + 31ull) / 32ull); }

// The plan of a change mode `from` -> `mode` of the table, on the HDMI row. Why::Ok or the reason nothing is planned.
// 0.1.105: extra / nextra = the plane registers of a new size (n48dp2r::size_steps), placed by the builder under the OTG update lock as in the
// DisplayPort plan (919); nullptr / 0 = a change of rate on the same plane, bit for bit the plan before.
inline n48dp2r::Why build(const n48dp2r::Table &tb, uint32_t mode, uint32_t from, const n48dp2r::Image *boot60, bool scdc, uint32_t limitKhz, ModeSet::Plan &scratch, n48dp2r::Plan &out,
                          const ModeSet::Step *extra = nullptr, size_t nextra = 0u, const n48dp2h::Route &route = n48dp2h::kRouteD) {      // 0.1.110: route = the back end (UNIPHY_D as before, or UNIPHY_C)
    using namespace n48dp2r;
    out = {};
    if (!find(tb, mode) || !find(tb, from)) return Why::Mode;
    if (mode == from) return Why::Same;
    ModeSet::Target t{};
    if (!timing(tb, mode, t.to) || !timing(tb, from, t.from)) return Why::Mode;
    if (t.to.pixelClockKHz == 0u || t.to.pixelClockKHz > limitKhz || t.to.pixelClockKHz > kMaxTmdsKhz || (t.to.pixelClockKHz > kScrambleFromKhz && !scdc)) return Why::Clock;
    Image img{};
    if (mode == 1u) { if (!boot60 || !image_matches(*boot60, t.to)) return Why::Image; img = *boot60; }
    else { img = find(tb, mode)->image; if (!image_matches(img, t.to)) return Why::Image; }
    t.otg = t.opp = t.hubp = (uint8_t)kPipe; t.dig = t.link = route.dig; t.hpd = route.hpdSel; t.ddcLine = route.ddcLine;
    t.encoderObjId = route.encObjFull; t.connectorObjId = route.connObjFull; t.sinkScdc = scdc; t.dp = false;
    t.extra = extra; t.nextra = extra ? nextra : 0u;
    const char *why = nullptr;
    if (!ModeSet::build(t, scratch, &why) || scratch.ncmds != (size_t)Cmd::Count) return Why::Builder;
    auto append = [&](const ModeSet::Step &s, uint32_t zero) { if (out.count >= kMaxSteps) return false; out.steps[out.count++] = { s, zero }; return true; };
    bool inserted = false; uint32_t dmubSeen = 0u;
    for (size_t i = 0; i < scratch.count; ++i) {
        ModeSet::Step s = scratch.steps[i];
        if (s.op == ModeSet::Op::Aux || s.op == ModeSet::Op::Train || s.op == ModeSet::Op::Copy) return Why::Shape;      // no DisplayPort link, no copies
        if (s.op == ModeSet::Op::Dmub) { if (s.arg != dmubSeen++) return Why::Shape; if (!append(s, 0u)) return Why::Length; continue; }      // in order 0..3
        if (s.op == ModeSet::Op::Scdc || s.op == ModeSet::Op::WaitFrames || s.op == ModeSet::Op::Delay) { if (!append(s, 0u)) return Why::Length; continue; }
        const bool write = s.op == ModeSet::Op::Write || s.op == ModeSet::Op::Update;
        const uint32_t reg = address(s);
        if (write && reg == kVtg1 && (s.value & 0x80000000u)) {      // the whole model image while OTG1 is stopped, right before VTG1 is switched on again
            if (inserted) return Why::Shape;
            for (unsigned j = 0; j < kFields; ++j) {
                const Field f = field(j);
                if (!f.reg || !append({ ModeSet::Op::Update, 2, false, f.reg - kSeg2, f.mask, img.bits[j], 0, "model field" }, f.write_zero)) return Why::Length;
            }
            inserted = true;
        }
        if (write && owned(reg)) {      // the builder's own guesses never overwrite a field the image owns
            if (s.op == ModeSet::Op::Write) {
                if (reg != kVtg1) continue;
                s.op = ModeSet::Op::Update; s.mask = 0x80000000u;
            } else s.mask &= ~owned(reg);
            s.value &= s.mask;
            if (!s.mask) continue;
        }
        if (!append(s, 0u)) return Why::Length;
    }
    if (!inserted || dmubSeen != (uint32_t)Cmd::Count) return Why::Shape;
    out.mode = mode; out.from = from; out.pix_khz = t.to.pixelClockKHz; out.htotal = t.to.hTotal(); out.vtotal = t.to.vTotal();
    return Why::Ok;
}
// 0.1.105 / 0.1.118: the display clock a mode needs from the clock that RUNS (run_hdmi_rate reason 159; the HdmiC adoption's table). The display
// model wants DISPCLK >= the pixel clock x 1.005 (down-spread) x 1.01 (ramping margin) = x 1.015, and then names the next step of the clock's divider
// (VCO 4500 MHz in quarter steps). Measured with the model's own choice (tests/hp2/hdmic_sizes_test.cpp): 148.5 / 241.5 MHz -> 246575, 268.5 -> 272727,
// 533.25 -> 545454, 592.5 and 594 -> 620689 - each the first step above x 1.015, the step below it under. 0.1.105 typed x 1.045 (= 620689 / 594000,
// the step, not the need): the RX 9060 XT's 620689 kHz then refused 3840x2160@60 (594 MHz) by 41 kHz. A model run with the card's real clock does
// NOT judge that clock (it plans 594 MHz at 596 MHz), so this rule is the only judge.
constexpr uint32_t disp_need_khz(uint32_t pixKhz) { return (uint32_t)(((uint64_t)pixKhz * 1015ull + 999ull) / 1000ull); }
// Refused when the running clock is below the need. A need above 600 MHz also wants the clock to be READABLE (as 0.1.105); below it an unreadable
// clock changes nothing (every card this row runs on keeps at least the firmware's 600 MHz once its display clock is raised, and the RX 9070 XT always).
constexpr bool disp_carries(uint32_t pixKhz, bool readable, uint32_t dispKhz) { return disp_need_khz(pixKhz) > 600000u ? (readable && dispKhz >= disp_need_khz(pixKhz)) : (!readable || dispKhz >= disp_need_khz(pixKhz)); }
static_assert(disp_need_khz(594000u) == 602910u && disp_need_khz(592500u) == 601388u && disp_carries(594000u, true, 620689u) && !disp_carries(594000u, true, 600000u) && !disp_carries(594000u, false, 750000u) &&
              disp_carries(594000u, true, 750000u) && disp_carries(399670u, true, 600000u) && disp_carries(399670u, false, 0u) && !disp_carries(285500u, true, 272727u) && disp_carries(148500u, true, 272727u) &&
              disp_carries(591000u, true, 600000u), "0.1.118: the display clock rule");
}   // namespace n48dp2hr
#endif
