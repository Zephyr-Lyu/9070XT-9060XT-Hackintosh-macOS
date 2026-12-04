// roadmap-4k160 864 (C3 S2b): the refresh rates of the SECOND DisplayPort display (pipe 1: OTG1 / ODM1 / OPP1 / HUBP1 / DPP1, encoder DIG2 / DP2).
// Pure: builds the step list of one rate change. No I/O.
//
// The sequence is the DisplayPort branch of the mode-set builder that already drives the HDMI rate changes on this card (vendor/rx4darwin/modeset.cpp,
// `Target::dp`): black from the pattern generator, video stream off (the LINK STAYS TRAINED), timing generator stopped, pixel-rate DTO at the new clock,
// timing generator started on the new raster, MSA + stream on, pipe size under the update lock, picture back. No firmware command, no AUX write.
// Exactly as the HDMI plan does (navi48_rx4_hdmi_plan.cpp), every timing / DLG field the display model owns is taken out of the builder's own steps and
// written as ONE validated image while the timing generator is stopped: the same 40 fields (navi48_hdmi_register_fields.h), on the pipe-1 twins of
// the pipe-2 registers. The images of 120 / 144 / 165 Hz are the generated plans the HDMI output of this very monitor already runs
// (navi48_hdmi_mode_plans.h: same detailed timings in the monitor's DisplayPort EDID, same 600 MHz DPP clock on pipe 1, DET 192 KiB = DET1 3);
// the image of 60 Hz is what the pipe carried when the link came up (captured before the first change: `boot60`).
#ifndef N48_DP2_RATE_PURE_H
#define N48_DP2_RATE_PURE_H
#include <stdint.h>
#include "../vendor/rx4darwin/modeset.hpp"
#include "navi48_hdmi_registers.h"
#include "n48dml.h"
#include "navi48_disp2.h"   // 873 (S3c step 3): n48d1_geom, n48d2_timing (the geometry of pipe 1 a base timing becomes)
namespace n48dp2r {
constexpr uint32_t kSeg1 = 0xc0u, kSeg2 = 0x34c0u;                 // the DMU segment bases of this card (the HDMI field table is absolute)
constexpr uint32_t kModeMin = 1u, kModeMax = 4u;      // the ids of the FIXED table (869: the engine takes its modes from a run-time Table)                    // 1 = 60 Hz (the link's bring-up timing), 2 / 3 / 4 = 120 / 144 / 165 Hz (n48modeplans ids)
constexpr uint32_t kPipe = 1u, kDig = 2u;
constexpr uint32_t kHubpStride = 0xdcu, kOtgStride = 0x80u;
constexpr uint32_t kVtg1 = 0x39f1u, kVtg2 = 0x39f2u;               // VTG<n>_CONTROL are consecutive (absolute)
constexpr unsigned kFields = n48hdmiregs::kCount;
constexpr unsigned kMaxSteps = 192u;

// 0.1.5 (global monitor modes): the PIPE is a parameter. Pipe 1 (the second display) is what every name without "_p" still means, bit for bit;
// pipe 0 = the main display when its monitor is not the qualified one (no fixed tables there). DCN 4.1 spacing (dcn41_regs.h): HUBP / HUBPREQ
// 0xdc (HUBP0_DCHUBP_CNTL 0x5f4, HUBP1 0x6d0, HUBP2 0x7ac), OTG 0x80 (OTG0_OTG_CONTROL 0x1b43, 0x1bc3, 0x1c43), VTG<n>_CONTROL consecutive (0x530 + n).
constexpr uint32_t kVtg0 = 0x39f0u;
constexpr uint32_t vtg(uint32_t pipe) { return kVtg0 + pipe; }
// The pipe-`pipe` twin of a pipe-2 register of the HDMI field table (absolute dwords); 0 = not a register of that table's three blocks (or pipe > 2).
constexpr uint32_t twin_p(uint32_t pipe, uint32_t reg2) {
    return pipe > 2u ? 0u :
           (reg2 >= 0x3c00u && reg2 < 0x3d00u) ? reg2 - (2u - pipe) * kHubpStride :      // HUBP2 / HUBPREQ2 -> HUBP<pipe> / HUBPREQ<pipe>
           (reg2 >= 0x50e0u && reg2 < 0x5160u) ? reg2 - (2u - pipe) * kOtgStride :       // OTG2 -> OTG<pipe>
           reg2 == kVtg2 ? vtg(pipe) : 0u;
}
// The pipe-1 twin (the second display: exactly the 0.1.3 function).
constexpr uint32_t twin(uint32_t reg2) { return twin_p(kPipe, reg2); }
struct Field { uint32_t reg, mask, shift, write_zero; };
constexpr Field field_p(uint32_t pipe, unsigned i) { return { twin_p(pipe, n48hdmiregs::kFields[i].reg), n48hdmiregs::kFields[i].mask, n48hdmiregs::kFields[i].shift, n48hdmiregs::kFields[i].write_zero }; }
constexpr Field field(unsigned i) { return field_p(kPipe, i); }
constexpr uint32_t owned_p(uint32_t pipe, uint32_t reg) { uint32_t m = 0; for (unsigned i = 0; i < kFields; ++i) if (field_p(pipe, i).reg == reg) m |= field_p(pipe, i).mask; return m; }
constexpr uint32_t owned(uint32_t reg) { return owned_p(kPipe, reg); }

// The raster of the boot mode: CEA VIC 16 as `disp2 timing` programs it (both sync pulses positive in the MSA the link came up with).
constexpr Edid::DetailedTiming kBootTiming = { 148500u, 1920, 280, 88, 44, 1080, 45, 4, 5, true, true, false };
inline bool plan_timing(const n48modeplans::Plan &p, Edid::DetailedTiming &t) {
    if (p.hactive != 1920u || p.vactive != 1080u) return false;
    t = { p.pix_khz, (uint16_t)p.hactive, (uint16_t)(p.htotal - p.hactive), (uint16_t)p.hfp, (uint16_t)p.hsync,
          (uint16_t)p.vactive, (uint16_t)(p.vtotal - p.vactive), (uint16_t)p.vfp, (uint16_t)p.vsync, p.hsync_pos, p.vsync_pos, false };
    return true;
}
constexpr uint32_t milli_hz(uint32_t khz, uint32_t htotal, uint32_t vtotal) { return (htotal && vtotal) ? (uint32_t)((uint64_t)khz * 1000000ull / ((uint64_t)htotal * vtotal)) : 0u; }
// What the link carries: 8b/10b, four lanes, 24 bits per pixel (RGB 8 bpc as the stream attributes of `up` set it). kHz of pixel clock.
constexpr uint32_t link_max_khz(uint32_t linkKhz, uint32_t lanes) { return (uint32_t)((uint64_t)linkKhz * lanes * 8ull / 24ull); }

// The 40 owned fields as they sit in the registers (value << shift), valid = all read
struct Image { uint32_t bits[kFields]; bool valid; };
inline bool image_ok(const Image &v) {
    if (!v.valid) return false;
    for (unsigned i = 0; i < kFields; ++i) if (v.bits[i] & ~field(i).mask) return false;
    return true;
}
// The image of a plan: every value must fit its field.
inline bool image_of_plan(const n48modeplans::Plan &p, Image &out) {
    out = {};
    for (unsigned i = 0; i < kFields; ++i) {
        const uint32_t v = n48hdmiregs::value(i, p);
        if (v > (field(i).mask >> field(i).shift)) return false;
        out.bits[i] = v << field(i).shift;
    }
    out.valid = true;
    return true;
}
// 869 (S3b): the image of a timing from the display model's answer for its stream (n48dml.h). One pipe, and no more pipe clock than pipe 1 really has.
constexpr uint32_t kPipe1DppKhz = 600000u;
inline bool image_from_model(const n48dml_stream_out &o, const Edid::DetailedTiming &t, Image &out, uint32_t dppMaxKhz = kPipe1DppKhz) {   // 0.1.5: the pipe's clock limit
    out = {};
    if (o.num_dpps != 1u || o.num_odms != 1u || o.dppclk_khz == 0u || o.dppclk_khz > dppMaxKhz) return false;
    const n48dml_pipe &q = o.pipe[0];
    n48modeplans::Plan p{};
    p.pix_khz = t.pixelClockKHz; p.hactive = t.hActive; p.hfp = t.hSyncOffset; p.hsync = t.hSyncWidth; p.htotal = t.hTotal();
    p.vactive = t.vActive; p.vfp = t.vSyncOffset; p.vsync = t.vSyncWidth; p.vtotal = t.vTotal(); p.hsync_pos = t.hSyncPositive; p.vsync_pos = t.vSyncPositive;
    p.vstartup_lines = o.vstartup_lines; p.vupdate_offset_pixels = o.vupdate_offset_pixels; p.vupdate_width_pixels = o.vupdate_width_pixels;
    p.vready_offset_pixels = o.vready_offset_pixels; p.pstate_keepout_start_lines = o.pstate_keepout_start_lines; p.det_kbytes = 192u; p.min_dppclk_khz = o.dppclk_khz;
    p.dlg = { q.refcyc_per_htotal, q.refcyc_h_blank_end, q.dlg_vblank_end, q.min_dst_y_next_start, q.dst_y_prefetch, q.vratio_prefetch, q.ref_freq_to_pix_freq, q.refcyc_per_line_delivery_l,
              q.refcyc_per_line_delivery_pre_l, q.dst_y_after_scaler, q.refcyc_x_after_scaler, q.vready_after_vcount0, q.min_ttu_vblank, q.qos_level_low_wm, q.qos_level_high_wm,
              q.refcyc_per_req_delivery_l, q.refcyc_per_req_delivery_pre_l, q.swath_height_l, q.chunk_size_l };
    return q.refcyc_per_htotal != 0u && o.vstartup_lines != 0u && image_of_plan(p, out);
}
// 875: a support-only run (real detile buffers; beside the 4K at 60 Hz and at its highest rate): the second stream still fits one pipe of pipe 1's clock
inline bool top_ok(const n48dml_stream_out &o, uint32_t dppMaxKhz = kPipe1DppKhz) { return o.num_dpps == 1u && o.num_odms == 1u && o.dppclk_khz != 0u && o.dppclk_khz <= dppMaxKhz; }
// The raster fields of an image must describe exactly the mode's timing (a 60 Hz capture taken from a pipe that was NOT at 60 Hz is refused here).
inline bool image_matches(const Image &v, const Edid::DetailedTiming &t) {
    auto f = [&](unsigned i) { return v.bits[i] >> field(i).shift; };
    return image_ok(v) && f(24) == t.hTotal() - 1u && f(25) == t.vTotal() - 1u && f(26) == t.vTotal() - 1u && f(27) == t.vTotal() - 1u &&
           f(28) == 0u && f(29) == t.hSyncWidth && f(30) == 0u && f(31) == t.vSyncWidth &&
           f(32) == t.hTotal() - t.hSyncOffset && f(33) == t.hTotal() - t.hSyncOffset - t.hActive &&
           f(34) == t.vTotal() - t.vSyncOffset && f(35) == t.vTotal() - t.vSyncOffset - t.vActive;
}

// ---- 869 (S3b): the modes of the second display are a RUN-TIME table, built once when the link comes up (navi48_dp2_modes_pure.h build_modes).
// Id 1 is always the boot mode; the others are the display's own timings in the order its EDID lists them.
constexpr uint32_t kMaxModes = 16u;
enum : uint32_t { kSrcBoot = 0, kSrcDetailed = 1, kSrcVideoCode = 2, kSrcFixed = 3, kSrcStandard = 4 };      // 4 (0.1.112): an established / standard timing (VESA DMT)
struct Mode {
    uint32_t id; Edid::DetailedTiming t;
    uint32_t source, vic;        // kSrc*; the CTA video code for kSrcVideoCode
    uint32_t proven;             // the id of the hardware-proven plan row with exactly this raster (navi48_hdmi_mode_plans.h), 0 = none: the image is the model's
    uint32_t agrees;             // for a proven row: 1 = the model's image equals the row within the two known rounding fields
    Image image;                 // not used for id 1 (its image is captured from the live pipe before the first change)
};
struct Table { uint32_t n; Mode m[kMaxModes]; };
inline const Mode *find(const Table &tb, uint32_t id) { for (uint32_t i = 0; i < tb.n && i < kMaxModes; ++i) if (tb.m[i].id == id) return &tb.m[i]; return nullptr; }
inline bool timing(const Table &tb, uint32_t mode, Edid::DetailedTiming &t) { const Mode *m = find(tb, mode); if (!m) return false; t = m->t; return true; }
inline bool same_raster(const Edid::DetailedTiming &a, const Edid::DetailedTiming &b) {      // the sync polarities aside
    return a.pixelClockKHz == b.pixelClockKHz && a.hActive == b.hActive && a.hBlank == b.hBlank && a.hSyncOffset == b.hSyncOffset && a.hSyncWidth == b.hSyncWidth &&
           a.vActive == b.vActive && a.vBlank == b.vBlank && a.vSyncOffset == b.vSyncOffset && a.vSyncWidth == b.vSyncWidth && a.interlaced == b.interlaced;
}
// the proven row with this raster AND these polarities (0 = none)
inline uint32_t proven_row(const Edid::DetailedTiming &t) {
    for (const n48modeplans::Plan &p : n48modeplans::kPlans) { Edid::DetailedTiming q{}; if (plan_timing(p, q) && same_raster(q, t) && q.hSyncPositive == t.hSyncPositive && q.vSyncPositive == t.vSyncPositive) return p.id; }
    return 0u;
}
// The pixel clock (Hz) behind a live raster with these totals: the mode that is scanning when its totals are these; else the only mode with these
// totals; 0 when none or when several modes share them (the caller then keeps its own figure).
inline uint64_t pix_hz_for_raster(const Table &tb, uint32_t current, uint32_t hTot, uint32_t vTot) {
    const Mode *cur = find(tb, current);
    if (cur && cur->t.hTotal() == hTot && cur->t.vTotal() == vTot) return (uint64_t)cur->t.pixelClockKHz * 1000ull;
    uint64_t hz = 0; unsigned hits = 0;
    for (uint32_t i = 0; i < tb.n && i < kMaxModes; ++i) if (tb.m[i].t.hTotal() == hTot && tb.m[i].t.vTotal() == vTot) { hz = (uint64_t)tb.m[i].t.pixelClockKHz * 1000ull; ++hits; }
    return hits == 1u ? hz : 0ull;
}
// The model's image against a proven row's: equal, except refcyc_x_after_scaler (field 10) within 1 and min_ttu_vblank (field 12) within 2.
inline bool images_agree(const Image &model, const Image &row) {
    for (unsigned i = 0; i < kFields; ++i) {
        const uint32_t a = model.bits[i] >> field(i).shift, b = row.bits[i] >> field(i).shift, d = a > b ? a - b : b - a;
        if (d > (i == 10u ? 1u : i == 12u ? 2u : 0u)) return false;
    }
    return model.valid && row.valid;
}
// The table of 864 .. 868 (boot mode + the three proven rows): what the engine falls back to, and what the pinned model digests use.
// 873: over a base timing. The proven rows are 1920x1080 rasters: a base of another size has the boot mode alone.
inline void fixed_table(Table &tb, const Edid::DetailedTiming &base) {
    tb = {};
    tb.m[tb.n++] = Mode{ 1u, base, kSrcBoot, 0u, 0u, 0u, {} };
    for (const n48modeplans::Plan &p : n48modeplans::kPlans) {
        Mode m{}; m.id = p.id; m.source = kSrcFixed; m.proven = p.id;
        if (tb.n < kMaxModes && plan_timing(p, m.t) && m.t.hActive == base.hActive && m.t.vActive == base.vActive && n48hdmiregs::plan_valid(p) && image_of_plan(p, m.image)) tb.m[tb.n++] = m;
    }
}
inline void fixed_table(Table &tb) { fixed_table(tb, kBootTiming); }

// ---- 873 (S3c step 3): THE BASE TIMING of the second display -----------------------------------------------------------------------------------------
// The pipe is brought up at ONE timing (mode id 1): until 872 always CEA 1920x1080@60. A base timing taken from the monitor's EDID becomes the geometry of
// pipe 1 (navi48_disp2.h n48d1_geom) together with the display model's image for it.
// 875 (S3c step 4): there is no width or clock limit typed here any more. What decides is (a) the plane layer's own bounds (n48d1_geom_make: up to 4096 x 2400 since 0.1.118), (b) the link,
// (c) pipe 1's pipe clock (kPipe1DppKhz, judged on the model's answer) and (d) the display model run with pipe 1's REAL detile buffer (kPipe1DetKb) - beside the 4K at its base
// rate (the image) and beside the 4K at its highest rate (support only): the caller's plan callback. Evidence that 192 KiB carries a wide plane: pipe 0 scans the 4K at 60 Hz
// from a 192 KiB buffer at every boot (DCHUBBUB_DET0_CTRL 0x303), with the very register values the plane list writes (tests: the pipe-0 census).
constexpr uint32_t kPipe1DetKb = 192u;
static_assert(kFields == N48D1_OVR_MAX, "the geometry carries the whole image");
inline bool same_timing(const Edid::DetailedTiming &a, const Edid::DetailedTiming &b) {
    return a.pixelClockKHz == b.pixelClockKHz && a.hActive == b.hActive && a.hBlank == b.hBlank && a.hSyncOffset == b.hSyncOffset && a.hSyncWidth == b.hSyncWidth && a.vActive == b.vActive && a.vBlank == b.vBlank &&
           a.vSyncOffset == b.vSyncOffset && a.vSyncWidth == b.vSyncWidth && a.hSyncPositive == b.hSyncPositive && a.vSyncPositive == b.vSyncPositive && a.interlaced == b.interlaced;
}
inline bool base_ok(const Edid::DetailedTiming &t, uint32_t linkKhz, uint32_t dppMaxKhz = kPipe1DppKhz, uint32_t lanes = 4u) {   // 0.1.5: pipe clock and lanes as parameters
    if (t.interlaced || t.pixelClockKHz == 0u || t.pixelClockKHz % 10u != 0u || t.pixelClockKHz > dppMaxKhz || t.pixelClockKHz > link_max_khz(linkKhz, lanes)) return false;
    if (t.hBlank <= (uint32_t)t.hSyncOffset + t.hSyncWidth || t.vBlank <= (uint32_t)t.vSyncOffset + t.vSyncWidth || t.hSyncWidth == 0u || t.vSyncWidth == 0u) return false;
    const uint32_t mhz = t.refreshMilliHz();
    return mhz >= 23000u && mhz <= 500000u;
}
// the same timing as the plane layer holds it (a decoded detailed timing descriptor: 10 kHz units, digital separate sync, no border)
inline void to_d2(const Edid::DetailedTiming &t, n48d2_timing &o) {
    o = {};
    o.pix_clk_10khz = t.pixelClockKHz / 10u;
    o.h_active = t.hActive; o.h_blank = t.hBlank; o.h_total = t.hTotal(); o.h_fp = t.hSyncOffset; o.h_sync = t.hSyncWidth; o.h_bp = (uint32_t)t.hBlank - t.hSyncOffset - t.hSyncWidth;
    o.v_active = t.vActive; o.v_blank = t.vBlank; o.v_total = t.vTotal(); o.v_fp = t.vSyncOffset; o.v_sync = t.vSyncWidth; o.v_bp = (uint32_t)t.vBlank - t.vSyncOffset - t.vSyncWidth;
    o.digital_separate = 1u; o.h_pos = t.hSyncPositive ? 1u : 0u; o.v_pos = t.vSyncPositive ? 1u : 0u;
}
inline void ovr_from_image(const Image &img, n48d1_ovr out[N48D1_OVR_MAX]) { for (unsigned i = 0; i < kFields; ++i) out[i] = n48d1_ovr{ field(i).reg, field(i).mask, img.bits[i] }; }
enum class BaseWhy : uint32_t { Default = 0, Ok = 1, Timing = 2, Model = 3, Geometry = 4 };
// The geometry of a base timing. Ok: g is the timing's geometry with the model's image: what the display's own EDID asks for, planned by the driver (874: the rule for every display,
// this monitor included - its preferred timing is the CEA 1920x1080@60 raster with a NEGATIVE vertical sync, and since 874 it gets exactly that). Default: the timing IS kBootTiming,
// or it has that raster and `typed` (the escape switch) keeps the typed geometry of 871 / 872 for it. Anything else: g is the 1080p60 geometry and the caller brings the pipe up at
// kBootTiming (*makeRc = n48d1_geom_make's answer for Geometry).
// plan(timing, image): the model's image for the timing as the second stream.
template <class PlanFn>
inline BaseWhy base_geometry(const Edid::DetailedTiming &t, uint32_t linkKhz, bool typed, PlanFn plan, n48d1_geom &g, uint32_t *makeRc) {
    g = n48d1_geom_1080p60;
    if (makeRc) *makeRc = 0u;
    if (same_timing(t, kBootTiming) || (same_raster(t, kBootTiming) && typed)) return BaseWhy::Default;
    if (!base_ok(t, linkKhz)) return BaseWhy::Timing;
    Image img{};
    if (!plan(t, img) || !image_matches(img, t)) return BaseWhy::Model;
    n48d1_ovr ovr[N48D1_OVR_MAX]; n48d2_timing d2;
    ovr_from_image(img, ovr); to_d2(t, d2);
    const uint32_t rc = n48d1_geom_make(&d2, ovr, N48D1_OVR_MAX, &g);      // straight into g (the kext calls this on a kernel stack)
    if (makeRc) *makeRc = rc;
    if (rc != N48D1_GM_OK) { g = n48d1_geom_1080p60; return BaseWhy::Geometry; }
    return BaseWhy::Ok;
}

struct Step { ModeSet::Step op; uint32_t write_zero; };
struct Plan { Step steps[kMaxSteps]; unsigned count; uint32_t mode, from, pix_khz, htotal, vtotal, vid_m, dto_phase; };
constexpr uint32_t address(const ModeSet::Step &s) { return s.seg == 2u ? kSeg2 + s.dword : s.seg == 1u ? kSeg1 + s.dword : 0xffffffffu; }

enum class Why : uint32_t { Ok = 0, Mode = 1, Same = 2, Clock = 3, Reference = 4, Image = 5, Builder = 6, Shape = 7, Length = 8 };
// mode / from: 1..4, different. dtoModulo: DP_DTO1_MODULO as it reads (the DP reference clock in Hz). linkKhz: the trained link rate.
// boot60: the 60 Hz image (needed whenever 60 Hz is the target).
// 919 (resolution change): extra: steps the builder places under the OTG update lock after its own (Target::extra): the plane registers of a new size
// the builder does not write itself (size_steps below). nullptr / 0 = a change of rate on the same plane, as before.
// 0.1.5: pipe (0 = the main display, 1 = the second display: the default, bit for bit the 0.1.3 plan) and the link's lanes (4 = as before).
inline Why build(const Table &tb, uint32_t mode, uint32_t from, uint32_t dtoModulo, uint32_t linkKhz, const Image *boot60, uint32_t dig, ModeSet::Plan &scratch, Plan &out,
                 const ModeSet::Step *extra = nullptr, size_t nextra = 0u, uint32_t pipe = kPipe, uint32_t lanes = 4u) {
    out = {};
    if (!find(tb, mode) || !find(tb, from) || dig > 2u || pipe > 1u || !lanes || lanes > 4u) return Why::Mode;      // dig: the encoder / connector number the accessors take (0..2)
    if (mode == from) return Why::Same;
    ModeSet::Target t{};
    if (!timing(tb, mode, t.to) || !timing(tb, from, t.from)) return Why::Mode;
    if (dtoModulo < 600000000u || dtoModulo > 800000000u) return Why::Reference;
    if ((uint64_t)t.to.pixelClockKHz * 1000ull >= dtoModulo || t.to.pixelClockKHz > link_max_khz(linkKhz, lanes)) return Why::Clock;
    Image img{};
    if (mode == 1u) { if (!boot60 || !image_matches(*boot60, t.to)) return Why::Image; img = *boot60; }
    else { img = find(tb, mode)->image; if (!image_matches(img, t.to)) return Why::Image; }
    t.otg = t.opp = t.hubp = (uint8_t)pipe; t.dig = t.link = (uint8_t)dig; t.dp = true;
    t.extra = extra; t.nextra = extra ? nextra : 0u;
    t.dpMaxKHz = link_max_khz(linkKhz, lanes);
    t.dto = { 0u, t.to.pixelClockKHz * 1000u, dtoModulo };
    t.vidM = ModeSet::dpVidM(t.to.pixelClockKHz, linkKhz);
    const char *why = nullptr;
    if (!ModeSet::build(t, scratch, &why) || scratch.ncmds != 0u) return Why::Builder;
    auto append = [&](const ModeSet::Step &s, uint32_t zero) { if (out.count >= kMaxSteps) return false; out.steps[out.count++] = { s, zero }; return true; };
    bool inserted = false;
    for (size_t i = 0; i < scratch.count; ++i) {
        ModeSet::Step s = scratch.steps[i];
        if (s.op == ModeSet::Op::Dmub || s.op == ModeSet::Op::Scdc || s.op == ModeSet::Op::Aux || s.op == ModeSet::Op::Train || s.op == ModeSet::Op::Copy ||
            s.op == ModeSet::Op::WaitFrames) return Why::Shape;                     // the DisplayPort branch has none of these
        const bool write = s.op == ModeSet::Op::Write || s.op == ModeSet::Op::Update;
        const uint32_t reg = (s.op == ModeSet::Op::Delay) ? 0u : address(s);
        // the whole image, while the timing generator is stopped: right before it is switched on again
        if (write && reg == vtg(pipe) && (s.value & 0x80000000u)) {
            if (inserted) return Why::Shape;
            for (unsigned j = 0; j < kFields; ++j) {
                const Field f = field_p(pipe, j);
                if (!f.reg || !append({ ModeSet::Op::Update, 2, false, f.reg - kSeg2, f.mask, img.bits[j], 0, "model field" }, f.write_zero)) return Why::Length;
            }
            inserted = true;
        }
        // the builder's own guesses never overwrite a field the image owns
        if (write && owned_p(pipe, reg)) {
            if (s.op == ModeSet::Op::Write) {
                if (reg != vtg(pipe)) continue;
                s.op = ModeSet::Op::Update; s.mask = 0x80000000u;
            } else s.mask &= ~owned_p(pipe, reg);
            s.value &= s.mask;
            if (!s.mask) continue;
        }
        if (!append(s, 0u)) return Why::Length;
    }
    if (!inserted) return Why::Shape;
    out.mode = mode; out.from = from; out.pix_khz = t.to.pixelClockKHz; out.htotal = t.to.hTotal(); out.vtotal = t.to.vTotal(); out.vid_m = t.vidM; out.dto_phase = t.dto.phase;
    return Why::Ok;
}
// ---- 0.1.113 (the UNLINKED slot back to its base raster) ------------------------------------------------------------------------------------------------------------------------------------
// The DisplayPort cable left while the slot scanned another mode; pipe 1 keeps running on the DP DTO. The same plan carries the pipe back to mode 1, but
// the encoder has no link: its steps (video stream off / on, steer FIFO, M/N, MSA, DIG FIFO) are left out. What remains is the pattern generator, the
// timing generator, the DTO, the image and the plane: registers of pipe 1 only.
// The encoder block of DIG<dig> in segment 2 (DIG front end .. DP stream encoder; modeset.cpp: kDigFeCntl 0x2093, stride 0x124).
constexpr uint32_t kDigBlock0 = 0x2093u, kDigBlockStride = 0x124u;
constexpr uint32_t kIdleLinkKhz = 540000u;      // a slot that never trained a link (idle start) has no link rate: the plan's M value needs one (its step is left out anyway)
constexpr bool enc_step(const ModeSet::Step &s, uint32_t dig) {
    return s.op != ModeSet::Op::Delay && s.seg == 2u && s.dword >= kDigBlock0 + dig * kDigBlockStride && s.dword < kDigBlock0 + (dig + 1u) * kDigBlockStride;
}
inline uint32_t idle_plan(Plan &p, uint32_t dig) {      // returns how many steps were taken out
    unsigned n = 0; uint32_t cut = 0u;
    for (unsigned i = 0; i < p.count; ++i) { if (enc_step(p.steps[i].op, dig)) { ++cut; continue; } p.steps[n++] = p.steps[i]; }
    p.count = n;
    return cut;
}
// ---- 919 (resolution change on the held plane) -------------------------------------------------------------------------------------------------------------------------------------------
// The builder already writes, for a new size, the pattern generator's size, the OTG raster, the primary viewport, RECOUT, MPC_SIZE and where the
// blank ends. What a plane of another size needs besides (the plane list's geometry rows, navi48_disp2.h n48d1_prog_val): the surface pitch, the
// secondary viewport and the scaler's copy of the OTG blank. The model's fields come with the image, as for every rate change. The buffers stay.
constexpr uint32_t kSizeSteps = 4u;
inline uint32_t size_steps(const n48d1_geom &g, ModeSet::Step out[kSizeSteps]) {
    out[0] = ModeSet::Step{ ModeSet::Op::Write, 2, false, N48D2_HUBPREQ1_DCSURF_SURFACE_PITCH - kSeg2, 0xffffffffu, g.surf.pitch_px, 0, "plane pitch (new size)" };
    out[1] = ModeSet::Step{ ModeSet::Op::Write, 2, false, N48D2_HUBP1_DCSURF_SEC_VIEWPORT_DIMENSION - kSeg2, 0xffffffffu, g.view_dim, 0, "secondary viewport (new size)" };
    out[2] = ModeSet::Step{ ModeSet::Op::Write, 2, false, N48D2_DSCL1_OTG_H_BLANK - kSeg2, 0xffffffffu, g.h_blank, 0, "scaler h blank (new size)" };
    out[3] = ModeSet::Step{ ModeSet::Op::Write, 2, false, N48D2_DSCL1_OTG_V_BLANK - kSeg2, 0xffffffffu, g.v_blank, 0, "scaler v blank (new size)" };
    return kSizeSteps;
}
// The plane geometry of table mode `mode` (its timing with its image: the model's, or the captured one for mode 1). false = no geometry the plane layer can build.
inline bool mode_geom(const Table &tb, uint32_t mode, const Image *boot60, n48d1_geom &g) {
    const Mode *m = find(tb, mode);
    if (!m) return false;
    Image img{};
    if (mode == 1u) { if (!boot60) return false; img = *boot60; } else img = m->image;
    if (!image_matches(img, m->t)) return false;
    n48d1_ovr ovr[N48D1_OVR_MAX]; n48d2_timing d2;
    ovr_from_image(img, ovr); to_d2(m->t, d2);
    return n48d1_geom_make(&d2, ovr, N48D1_OVR_MAX, &g) == N48D1_GM_OK;
}
inline bool size_differs(const Table &tb, uint32_t a, uint32_t b) {
    const Mode *x = find(tb, a), *y = find(tb, b);
    return x && y && (x->t.hActive != y->t.hActive || x->t.vActive != y->t.vActive);
}

// The measured rate of the timing generator: `frames` counted over `us` microseconds, in millihertz. One frame of quantisation over the 300 ms the
// engine measures is 2 % at 165 Hz; the rates of this table are at least 14 % apart, so 5 % separates them.
constexpr uint32_t measured_mhz(uint32_t frames, uint64_t us) { return us ? (uint32_t)((uint64_t)frames * 1000000000ull / us) : 0u; }
constexpr bool rate_ok(uint32_t expectMilliHz, uint32_t frames, uint64_t us) {
    const uint32_t m = measured_mhz(frames, us);
    return expectMilliHz && m && (m > expectMilliHz ? m - expectMilliHz : expectMilliHz - m) * 20ull <= expectMilliHz;
}
}   // namespace n48dp2r
#endif
