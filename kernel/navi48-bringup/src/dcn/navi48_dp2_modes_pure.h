// roadmap-4k160 865 (C3 S2c) / 869 (S3b): the mode list of the second DisplayPort display, as the aux framebuffer (aux >= 0.0.10) asks it through the ABI-4
// table (Navi48DisplayOps.h N48DispOps4::mode_at), and the answer codes of set_mode. Pure. No I/O.
// A rate is offered only when ALL of these hold: the engine has a plan for it (navi48_dp2_rate_pure.h: ids 2..4 = 120 / 144 / 165 Hz), the display's
// own EDID carries exactly that detailed timing (pixel clock, active size, totals), and the trained link carries its pixel clock.
// Id 1 is always the snapshot's mode (what the plane scans when the framebuffer starts); the ids are the engine's mode numbers.
#ifndef N48_DP2_MODES_PURE_H
#define N48_DP2_MODES_PURE_H
#include <stdint.h>
#include "../Navi48DisplayOps.h"
#include "../Navi48Dp2ABI.h"
#include "navi48_dp2_rate_pure.h"
#include "navi48_edid_wide_pure.h"
#include "navi48_edid_dmt_pure.h"
namespace n48dp2m {
// 869 (S3b): build the second display's mode table from ITS EDID. No timing is compiled in any more: every progressive timing of the display with
// the plane's active size that the trained link carries becomes a mode, when the display model has a plan for it.
//   * id 1 = the boot mode (what the plane scans when the framebuffer starts); a timing with the same raster is that mode, not a new one;
//   * then the detailed timings (base block, CTA extension) in the order the EDID lists them, then the CTA video codes;
//   * a raster that is a hardware-proven row (navi48_hdmi_mode_plans.h) keeps the ROW's image (what the card has run since 864); the model's
//     answer for it is only compared (Mode::agrees). Any other raster gets the model's image, or is left out when the model has none.
// plan(timing, image): the model's image for the timing as the second stream; false = none.
// 873: over a base timing (id 1). `w` x `h` = the plane's active size (the base timing's own).
// 919 (resolution change): the bytes of one frame of a w-wide plane (the plane layer's pitch: the width rounded up to 64 pixels, 4 bytes each)
constexpr uint64_t frame_bytes(uint32_t w, uint32_t h) { return (uint64_t)((w + 63u) & ~63u) * 4ull * h; }
constexpr uint32_t pitch_bytes(uint32_t w) { return ((w + 63u) & ~63u) * 4u; }
// 919: a size the plane layer can build (n48d1_geom_make: 640..4096 x 480..2400 since 0.1.118, width a multiple of 8) whose frame fits the buffers of the held plane
constexpr uint32_t kMaxPlaneH = 2400u;      // 0.1.118 (N48D1_MAX_H): 3840 x 2400; the Metal bundle takes such a plane from 248 on (n48x_geom_plausible)
constexpr bool size_ok(uint32_t w, uint32_t h, uint64_t capBytes) { return w >= 640u && w <= 4096u && h >= 480u && h <= kMaxPlaneH && (w & 7u) == 0u && frame_bytes(w, h) <= capBytes; }
template <class PlanFn>
inline void build_modes_core(const uint8_t *edid, uint32_t len, const Edid::DetailedTiming &boot, uint32_t w, uint32_t h, uint32_t linkKhz, PlanFn plan, n48dp2r::Table &tb, uint64_t capBytes = 0u, bool wide = false) {
    tb = {};
    tb.m[tb.n++] = n48dp2r::Mode{ 1u, boot, n48dp2r::kSrcBoot, 0u, 0u, 0u, {} };
    bool other = false;      // 919: the second pass takes the timings of OTHER sizes (capBytes != 0): the rows of the plane's own size keep their ids
    auto consider = [&](const Edid::DetailedTiming &t, uint32_t source, uint32_t vic) {
        if (tb.n >= n48dp2r::kMaxModes || t.interlaced || t.pixelClockKHz == 0u) return;
        if (!other && (t.hActive != w || t.vActive != h)) return;
        if (other && ((t.hActive == w && t.vActive == h) || !size_ok(t.hActive, t.vActive, capBytes))) return;
        if (t.pixelClockKHz > n48dp2r::link_max_khz(linkKhz, 4u)) return;
        const uint32_t mhz = t.refreshMilliHz();
        if (mhz < 23000u || mhz > 500000u || t.hBlank <= t.hSyncOffset + t.hSyncWidth || t.vBlank <= t.vSyncOffset + t.vSyncWidth) return;
        for (uint32_t i = 0; i < tb.n; ++i) if (n48dp2r::same_raster(tb.m[i].t, t)) return;
        n48dp2r::Mode m{}; m.id = tb.n + 1u; m.t = t; m.source = source; m.vic = vic; m.proven = n48dp2r::proven_row(t);
        n48dp2r::Image model{}; const bool have = plan(t, model) && n48dp2r::image_matches(model, t);
        if (m.proven) {
            const n48modeplans::Plan *row = n48modeplans::find(m.proven);
            if (!row || !n48hdmiregs::plan_valid(*row) || !n48dp2r::image_of_plan(*row, m.image)) return;
            m.agrees = (have && n48dp2r::images_agree(model, m.image)) ? 1u : 0u;
        } else {
            if (!have) return;
            m.image = model;
        }
        tb.m[tb.n++] = m;
    };
    Edid::BaseInfo base{};
    if (!edid || len < Edid::BlockSize || !Edid::parseBaseBlock(edid, len, base)) return;
    Edid::CtaCaps cta{};
    const bool haveCta = !(len < 2u * Edid::BlockSize || base.extensionCount < 1u || !Edid::blockChecksumOk(edid + Edid::BlockSize) || !Edid::parseCtaBlock(edid + Edid::BlockSize, cta));
    for (int pass = 0; pass < (capBytes ? 2 : 1); ++pass) {
        other = pass == 1;
        for (size_t i = 0; i < base.dtdCount && i < 4u; ++i) consider(base.dtds[i], n48dp2r::kSrcDetailed, 0u);
        if (haveCta) {
            for (size_t i = 0; i < cta.dtdCount && i < Edid::MaxCtaDtds; ++i) consider(cta.dtds[i], n48dp2r::kSrcDetailed, 0u);
            for (size_t i = 0; i < cta.vicCount && i < 32u; ++i) { Edid::DetailedTiming t{}; if (Edid::vicTiming(cta.vics[i], t)) consider(t, n48dp2r::kSrcVideoCode, cta.vics[i]); }
        }
        // 0.1.110 (wide = the main display's rate list only): DisplayID timings and the CTA blocks after the first (navi48_edid_wide_pure.h)
        if (wide) n48edidw::for_each_more(edid, len, [&](const Edid::DetailedTiming &t, uint32_t from, uint32_t vic) { consider(t, from == n48edidw::kFromCtaVic ? n48dp2r::kSrcVideoCode : n48dp2r::kSrcDetailed, vic); });
        // 0.1.112: a table of other sizes also takes the base block's established / standard timings (VESA DMT, one per size, nearest 60 Hz; navi48_edid_dmt_pure.h)
        if (capBytes) n48edidd::for_each_dmt(base, [&](const Edid::DetailedTiming &t) { consider(t, n48dp2r::kSrcStandard, 0u); });
    }
}
template <class PlanFn>
inline void build_modes(const uint8_t *edid, uint32_t len, uint32_t w, uint32_t h, uint32_t linkKhz, PlanFn plan, n48dp2r::Table &tb) { build_modes_core(edid, len, n48dp2r::kBootTiming, w, h, linkKhz, plan, tb); }
template <class PlanFn>
inline void build_modes_base(const uint8_t *edid, uint32_t len, const Edid::DetailedTiming &base, uint32_t linkKhz, PlanFn plan, n48dp2r::Table &tb, uint64_t capBytes = 0u, bool wide = false) { build_modes_core(edid, len, base, base.hActive, base.vActive, linkKhz, plan, tb, capBytes, wide); }
// 0.1.108 (the main display's own rates on any card, default on): the timing a pipe REALLY scans, when that is not the EDID's preferred one.
// 4 Dec 2026, an XFX RX 9070 XT with an LG 2560 x 1440 144 Hz monitor: the firmware lit 120 Hz (vblank period 8.3335 ms), macOS listed one mode.
// The candidates are the EDID's own timings (base block, CTA detailed timings, CTA video codes) of the scanned active size and totals whose pixel
// clock gives a standard DisplayPort symbol clock with the stream's M / N (pixel clock x N / M within 1 % of RBR 162, HBR 270, HBR2 540 or HBR3
// 810 MHz). Two rates on the same totals can BOTH pass (a 60 Hz and a 120 Hz timing: 270 and 540 MHz), so the frame rate measured on the pipe
// decides: the candidate nearest to it, and no further than 8 % + 4 Hz (one frame of a 300 ms window). measuredMilliHz 0 = not measured: the first.
constexpr uint32_t std_link_khz(uint64_t linkKhz) {
    return (linkKhz * 100ull >= 162000ull * 99ull && linkKhz * 100ull <= 162000ull * 101ull) ? 162000u : (linkKhz * 100ull >= 270000ull * 99ull && linkKhz * 100ull <= 270000ull * 101ull) ? 270000u :
           (linkKhz * 100ull >= 540000ull * 99ull && linkKhz * 100ull <= 540000ull * 101ull) ? 540000u : (linkKhz * 100ull >= 810000ull * 99ull && linkKhz * 100ull <= 810000ull * 101ull) ? 810000u : 0u;
}
inline bool scans(const Edid::DetailedTiming &t, uint32_t aw, uint32_t ah, uint32_t ht, uint32_t vt, uint32_t m, uint32_t n) {
    return !t.interlaced && t.pixelClockKHz != 0u && m != 0u && n != 0u && t.hActive == aw && t.vActive == ah && t.hTotal() == ht && t.vTotal() == vt && std_link_khz((uint64_t)t.pixelClockKHz * n / m) != 0u;
}
// *src: 1 = the preferred timing, 2 = another detailed timing of the base block, 3 = a CTA detailed timing, 4 = a CTA video code;
// wide (0.1.110): also 5 = a detailed timing / 6 = a video code of a later CTA block, 7 = a DisplayID timing (n48edidw)
inline bool scanned_base(const uint8_t *edid, uint32_t len, uint32_t aw, uint32_t ah, uint32_t ht, uint32_t vt, uint32_t m, uint32_t n, uint32_t measuredMilliHz, Edid::DetailedTiming &out, uint32_t *src, bool wide = false) {
    if (src) *src = 0u;
    Edid::BaseInfo base{};
    if (!edid || len < Edid::BlockSize || !Edid::parseBaseBlock(edid, len, base)) return false;
    bool have = false; uint64_t best = ~0ull;
    auto take = [&](const Edid::DetailedTiming &t, uint32_t from) {
        if (!scans(t, aw, ah, ht, vt, m, n)) return;
        const uint64_t hz = t.refreshMilliHz(), d = measuredMilliHz == 0u ? 0u : hz > measuredMilliHz ? hz - measuredMilliHz : measuredMilliHz - hz;
        if (measuredMilliHz != 0u && d > (uint64_t)measuredMilliHz * 8u / 100u + 4000u) return;
        if (have && d >= best) return;      // the first of equals
        have = true; best = d; out = t; if (src) *src = from;
    };
    for (size_t i = 0; i < base.dtdCount && i < 4u; ++i) take(base.dtds[i], (i == 0u && base.hasPreferred) ? 1u : 2u);
    Edid::CtaCaps cta{};
    if (!(len < 2u * Edid::BlockSize || base.extensionCount < 1u || !Edid::blockChecksumOk(edid + Edid::BlockSize) || !Edid::parseCtaBlock(edid + Edid::BlockSize, cta))) {
        for (size_t i = 0; i < cta.dtdCount && i < Edid::MaxCtaDtds; ++i) take(cta.dtds[i], 3u);
        for (size_t i = 0; i < cta.vicCount && i < 32u; ++i) { Edid::DetailedTiming t{}; if (Edid::vicTiming(cta.vics[i], t)) take(t, 4u); }
    }
    if (wide) n48edidw::for_each_more(edid, len, [&](const Edid::DetailedTiming &t, uint32_t from, uint32_t) { take(t, from); });
    return have;
}
// 0.1.110: one pipe processes at most DPPCLK pixels a second: a scanned timing above that is spread over two pipes by the firmware
constexpr bool one_pipe_base(uint32_t pixKhz, uint32_t dppKhz) { return pixKhz != 0u && dppKhz != 0u && pixKhz <= dppKhz; }
static_assert(one_pipe_base(604250u, 620689u) && !one_pipe_base(995520u, 750000u) && one_pipe_base(241500u, 272727u) && !one_pipe_base(1u, 0u), "one pipe");
// 873 .. 875 (S3c steps 3 / 4): the CANDIDATE base timing of a display. forcedVic = the switch: a CTA video code (taken when the display's EDID lists it), or kBaseTyped = the
// escape (no candidate: the typed CEA 1920x1080@60 bring-up of 871 / 872 for ANY display); 0 / anything not available = the preferred detailed timing of the base block.
// *src: 0 = none (the caller keeps CEA 1920x1080@60), 1 = the preferred timing, 2 = the forced video code, 3 = the escape (returns false).
constexpr uint32_t kBaseTyped = 254u;
inline bool pick_base(const uint8_t *edid, uint32_t len, uint32_t forcedVic, Edid::DetailedTiming &t, uint32_t *src) {
    if (src) *src = 0u;
    if (forcedVic == kBaseTyped) { if (src) *src = 3u; return false; }      // 875: the escape = no candidate at all: the typed CEA 1920x1080@60 bring-up, whatever the display
    Edid::BaseInfo base{};
    if (!edid || len < Edid::BlockSize || !Edid::parseBaseBlock(edid, len, base)) return false;
    if (forcedVic != 0u && forcedVic < kBaseTyped && len >= 2u * Edid::BlockSize && base.extensionCount >= 1u && Edid::blockChecksumOk(edid + Edid::BlockSize)) {
        Edid::CtaCaps cta{};
        if (Edid::parseCtaBlock(edid + Edid::BlockSize, cta))
            for (size_t i = 0; i < cta.vicCount && i < 32u; ++i)
                if (cta.vics[i] == forcedVic && Edid::vicTiming((uint8_t)forcedVic, t)) { if (src) *src = 2u; return true; }
    }
    if (base.hasPreferred && base.dtdCount >= 1u) { t = base.dtds[0]; if (src) *src = 1u; return true; }
    return false;
}
// ---- roadmap-4k160 876 (live swap, stage L1): ANOTHER display on the pipe that is running ----------------------------------------------------------------------------
// A relink finds a display whose EDID is not the one read at boot. macOS keeps the display it has (its EDID and mode list are the boot display's until a restart: stage L2);
// what THIS stage guarantees is a picture: the table stays, each row is marked "this display lists it" (sink_mask), a mode macOS asks for that the display does not list is
// refused, and when the mode the pipe scans is not listed the pipe goes to the base mode (id 1). When the boot display comes back the mode it had is restored.
constexpr uint32_t kMaskAll = 0xFFFFu;
// bit i = row i of the table is a timing `edid` lists (the same raster, sync polarities aside) and the link carries
inline uint32_t sink_mask(const uint8_t *edid, uint32_t len, const n48dp2r::Table &tb, uint32_t linkKhz) {
    uint32_t m = 0u;
    auto mark = [&](const Edid::DetailedTiming &t) {
        if (t.interlaced || t.pixelClockKHz == 0u) return;
        for (uint32_t i = 0; i < tb.n && i < n48dp2r::kMaxModes; ++i) if (n48dp2r::same_raster(tb.m[i].t, t) && t.pixelClockKHz <= n48dp2r::link_max_khz(linkKhz, 4u)) m |= 1u << i;
    };
    Edid::BaseInfo base{};
    if (!edid || len < Edid::BlockSize || !Edid::parseBaseBlock(edid, len, base)) return 0u;
    for (size_t i = 0; i < base.dtdCount && i < 4u; ++i) mark(base.dtds[i]);
    Edid::CtaCaps cta{};
    if (len < 2u * Edid::BlockSize || base.extensionCount < 1u || !Edid::blockChecksumOk(edid + Edid::BlockSize) || !Edid::parseCtaBlock(edid + Edid::BlockSize, cta)) return m;
    for (size_t i = 0; i < cta.dtdCount && i < Edid::MaxCtaDtds; ++i) mark(cta.dtds[i]);
    for (size_t i = 0; i < cta.vicCount && i < 32u; ++i) { Edid::DetailedTiming t{}; if (Edid::vicTiming(cta.vics[i], t)) mark(t); }
    return m;
}
inline bool offered_by_sink(const n48dp2r::Table &tb, uint32_t mask, uint32_t id) {
    for (uint32_t i = 0; i < tb.n && i < n48dp2r::kMaxModes; ++i) if (tb.m[i].id == id) return ((mask >> i) & 1u) != 0u;
    return false;
}
// The decision after a relink. sameAsBoot: the display's EDID base block is the one read at boot. cur: the mode the pipe scans. before: the mode an earlier swap left (0 = none).
// want: the mode to change to once the link is live (0 = stay). state: 0 the boot display; 1 another display that lists the running mode; 2 another display, the pipe goes to
// (or is at) the base mode, which it lists; 3 another display that lists not even the base timing (nothing more can be done before a restart; the base mode is still tried).
struct Swap { uint32_t want, before, state; };
inline Swap swap_plan(const n48dp2r::Table &tb, bool sameAsBoot, uint32_t mask, uint32_t cur, uint32_t before) {
    if (sameAsBoot) return Swap{ (before != 0u && before != cur && n48dp2r::find(tb, before)) ? before : 0u, 0u, 0u };
    if (offered_by_sink(tb, mask, cur)) return Swap{ 0u, before, 1u };
    return Swap{ cur != 1u ? 1u : 0u, before != 0u ? before : (cur != 1u ? cur : 0u), (mask & 1u) ? 2u : 3u };
}
// The test stand-in for "another display" (op FAKEON): the display's own base block with another serial number and NO extension - a display that lists the base block's
// detailed timings only. Returns the length (128) or 0.
inline uint32_t fake_sink(const uint8_t *in, uint32_t len, uint8_t out[256]) {
    if (!in || !out || len < Edid::BlockSize) return 0u;
    for (unsigned i = 0; i < 256u; ++i) out[i] = i < Edid::BlockSize ? in[i] : 0u;
    out[12] ^= 0x5au; out[13] ^= 0xa5u; out[126] = 0u;
    uint8_t sum = 0; for (unsigned i = 0; i < 127u; ++i) sum = (uint8_t)(sum + out[i]);
    out[127] = (uint8_t)(0u - sum);
    return Edid::BlockSize;
}
// Row `ordinal` of the list the aux framebuffer asks for (Navi48DisplayOps.h N48DispOps4::mode_at): the table's modes in table order. Row 0 is id 1
// and carries the snapshot's own numbers.
// 919: a row of the plane's own size, or (resolution change) of another size whose frame fits the buffers the snapshot describes
// 0.1.105: bufBytes = the plane's buffers when they are larger than the snapshot's frame (the HDMI row's 4K buffers behind a 1080p plane); 0 = the aperture
inline bool row_fits(const n48dp2r::Mode &m, const N48DispSnap &s, uint64_t bufBytes = 0u) {
    if (m.t.hActive == s.w && m.t.vActive == s.h) return true;
    return m.id != N48_DISP_MODE_LIVE && frame_bytes(m.t.hActive, m.t.vActive) <= (bufBytes > s.aperLen ? bufBytes : s.aperLen);
}
inline bool same_size(const n48dp2r::Mode &m, const N48DispSnap &s) { return m.t.hActive == s.w && m.t.vActive == s.h; }
inline bool row(const n48dp2r::Table &tb, const N48DispSnap &s, uint32_t ordinal, N48DispMode4 *out, uint64_t bufBytes = 0u) {
    if (!out || ordinal >= tb.n || ordinal >= n48dp2r::kMaxModes) return false;
    const n48dp2r::Mode &m = tb.m[ordinal];
    if ((ordinal == 0u) != (m.id == N48_DISP_MODE_LIVE) || !row_fits(m, s, bufBytes) || (ordinal == 0u && !same_size(m, s))) return false;
    *out = N48DispMode4{};
    out->id = m.id; out->w = s.w; out->h = s.h; out->pitchBytes = s.pitchBytes; out->flags = N48_DM4_VALID; out->htotal = m.t.hTotal(); out->vtotal = m.t.vTotal();
    if (!same_size(m, s)) { out->w = m.t.hActive; out->h = m.t.vActive; out->pitchBytes = pitch_bytes(m.t.hActive); }
    if (m.id == N48_DISP_MODE_LIVE) { out->refresh1616 = s.refresh1616; out->pixHz = s.pixHz; out->flags |= N48_DM4_SAFE | N48_DM4_DEFAULT; }
    else { out->pixHz = (uint64_t)m.t.pixelClockKHz * 1000ull; out->refresh1616 = n48disp_refresh1616(out->pixHz, out->htotal, out->vtotal); }
    return true;
}
inline bool offered(const n48dp2r::Table &tb, const N48DispSnap &s, uint32_t id, uint64_t bufBytes = 0u) { const n48dp2r::Mode *m = n48dp2r::find(tb, id); return m && row_fits(*m, s, bufBytes); }
// What set_mode answers from the engine's report (Navi48Dp2Report after dp2RateSet). *now = the mode the display is verified to scan (0 = unknown).
inline int smr(uint32_t rc, uint32_t rateNow, uint32_t rateFrom, uint32_t mutated, uint32_t restored, uint32_t wanted, uint32_t *now) {
    if (now) *now = rateNow;
    if (rc == N48DP2_OK && rateNow == wanted) return N48_SMR_OK;
    if (rc == N48DP2_BUSY && rateNow == rateFrom && rateNow != 0u) return N48_SMR_BUSY;
    if (!mutated && rateNow == rateFrom && rateNow != 0u) return N48_SMR_REFUSED;
    if (mutated && restored && rateNow == rateFrom && rateNow != 0u) return N48_SMR_RESTORED;
    if (now) *now = 0u;
    return N48_SMR_FAILED;
}
inline uint32_t mst(uint32_t rateNow, bool busy) { return (busy ? N48_MST_BUSY : 0u) | (rateNow == 0u ? N48_MST_FAILED : 0u); }

// ---- roadmap-4k160 884: DRAWING SIZES of the second display (the HiDPI steps macOS offers on a dense panel) ---------------------------------------------------------------------
// 12 Nov 2026: the 4K as second display had its own 3840x2160 and "looks like 1920x1080", nothing in between (the user: "scale ayarlari gelmedi"). The main display's framebuffer
// (RDNA4FB) lists drawing sizes larger than the panel; macOS draws that many pixels and the Metal bundle brings them down to the plane. The same for the second display: the list the
// aux kext asks (ABI 4, mode_at) carries, after the table's own rows, the same rows again at up to three larger sizes. Nothing of the plane, the link or the timing changes with a
// drawing size: the mode id is  rate id | step << 8  (rate ids are the table's, below 256), a change of the step alone programs nothing.
// The steps are the ones RDNA4FB publishes for 3840 x 2160 (5120x2880, 6016x3384, 6720x3780 = x 4/3, x 47/30, x 7/4), taken for any plane on which both sides come out whole and even.
// The rules of the consumers: the aux kext 0.0.11 (same aspect, strictly larger, at most twice as wide, 4 bytes per pixel, at most 128 MiB) and the Metal bundle 50 (the same).
constexpr uint32_t kDrawSteps = 3u, kDrawShift = 8u, kDrawMinPlaneW = 2560u;
constexpr uint64_t kDrawCapBytes = 128ull << 20;
struct DrawSize { uint32_t w, h; };
constexpr DrawSize draw_size(uint32_t w, uint32_t h, uint32_t k) {
    const uint64_t num = k == 1u ? 4u : k == 2u ? 47u : k == 3u ? 7u : 0u, den = k == 1u ? 3u : k == 2u ? 30u : 4u;
    if (num == 0u || w < kDrawMinPlaneW || h == 0u) return DrawSize{ 0u, 0u };
    const uint64_t dw = (uint64_t)w * num, dh = (uint64_t)h * num;
    if (dw % den != 0u || dh % den != 0u) return DrawSize{ 0u, 0u };
    const uint64_t x = dw / den, y = dh / den;
    if ((x & 1u) != 0u || (y & 1u) != 0u || x > 7680u || y > 4320u || x > 2ull * w || x * y * 4ull > kDrawCapBytes) return DrawSize{ 0u, 0u };
    return DrawSize{ (uint32_t)x, (uint32_t)y };
}
constexpr uint32_t rate_of(uint32_t id) { return id & 0xffu; }
constexpr uint32_t size_of(uint32_t id) { return id >> kDrawShift; }
constexpr uint32_t mode_id(uint32_t rate, uint32_t step) { return rate == 0u ? 0u : (rate | (step << kDrawShift)); }
constexpr bool step_ok(uint32_t w, uint32_t h, uint32_t step) { return step == 0u || (step <= kDrawSteps && draw_size(w, h, step).w != 0u); }
// ---- 0.1.112: SMALLER drawing sizes of the second display (the DisplayPort row and the HDMI row), as RDNA4FB 0.0.47 lists them on the main display --------------------------------
// 4 Dec 2026 (owner: "HDMI'de de göstersin, tüm monitörlerde"): a 1920 x 1080 second display listed its own size only. Steps kDownFirst .. kDownFirst + kDownSteps - 1 are the usual
// smaller sizes of the plane's EXACT aspect (1920x1080 -> 1600x900, 1280x720); macOS draws that many pixels and the Metal bundle (247: n48x_inst_scaled_ok -> n48x_down_ok) brings
// them UP to the plane. Nothing of the plane, the link or the timing changes; the aux kext takes such a row as an ordinary one (it fits the aperture). A size the table already
// has as a REAL mode (the HDMI row's 1280x720 from the EDID) is not listed again as a drawing. Rule = the Metal bundle's n48x_down_ok.
constexpr uint32_t kDownFirst = 4u, kDownSteps = 4u, kStepEnd = kDownFirst + kDownSteps;
struct DownStd { uint16_t w, h; };
constexpr DownStd kDownStd[] = {
    {3200, 1800}, {2560, 1440}, {2048, 1152}, {1920, 1080}, {1600, 900}, {1280, 720}, {1024, 576},     // 16:9
    {2560, 1600}, {1920, 1200}, {1680, 1050}, {1440, 900}, {1280, 800}, {1024, 640},                   // 16:10
    {2580, 1080}, {1720, 720}, {1920, 810}, {1280, 540},                                               // 43:18, 64:27
    {1600, 1200}, {1280, 960}, {1024, 768}, {1280, 1024},                                              // 4:3, 5:4
};
constexpr bool down_ok(uint32_t pw, uint32_t ph, uint32_t w, uint32_t h) {
    return pw != 0u && ph != 0u && pw < 3840u && w >= 1024u && h >= 600u && w < pw && h < ph && (uint64_t)w * 3u >= pw && (uint64_t)w * ph == (uint64_t)h * pw && (w & 3u) == 0u && (h & 1u) == 0u;
}
static_assert(down_ok(1920, 1080, 1600, 900) && down_ok(1920, 1080, 1280, 720) && !down_ok(1920, 1080, 1024, 576) && !down_ok(3840, 2160, 1920, 1080), "the Metal bundle's rule");
inline DrawSize down_near(uint32_t w, uint32_t h, uint32_t num, uint32_t den) {
    const uint32_t target = (uint32_t)(((uint64_t)w * num + den / 2u) / den) & ~7u;
    for (uint32_t d = 0; d <= w / 16u; d += 8u)
        for (int sgn = 0; sgn < 2; ++sgn) {
            if (sgn && (!d || target <= d)) continue;
            const uint32_t dw = sgn ? target - d : target + d; const uint64_t n = (uint64_t)dw * h;
            if (n % w == 0u && down_ok(w, h, dw, (uint32_t)(n / w))) return DrawSize{ dw, (uint32_t)(n / w) };
        }
    return DrawSize{ 0u, 0u };
}
// the i-th (0 = the largest) smaller size of a pw x ph plane; {0,0} = none
inline DrawSize down_size(uint32_t pw, uint32_t ph, uint32_t i) {
    DrawSize s[kDownSteps] = {}; uint32_t n = 0u;
    auto put = [&](DrawSize d) {      // descending by width, no duplicates, the kDownSteps largest
        if (d.w == 0u) return;
        uint32_t at = 0u; while (at < n && s[at].w > d.w) ++at;
        if (at < n && s[at].w == d.w) return;
        if (at >= kDownSteps) return;
        for (uint32_t k = (n < kDownSteps ? n : kDownSteps - 1u); k > at; --k) s[k] = s[k - 1u];
        s[at] = d; if (n < kDownSteps) ++n;
    };
    for (const DownStd &k : kDownStd) if (down_ok(pw, ph, k.w, k.h)) put(DrawSize{ k.w, k.h });
    if (n == 0u) { put(down_near(pw, ph, 3u, 4u)); put(down_near(pw, ph, 1u, 2u)); }      // an aspect the table does not know
    return i < n ? s[i] : DrawSize{ 0u, 0u };
}
inline bool has_size(const n48dp2r::Table &tb, uint32_t w, uint32_t h) {
    for (uint32_t i = 0; i < tb.n && i < n48dp2r::kMaxModes; ++i) if (tb.m[i].t.hActive == w && tb.m[i].t.vActive == h) return true;
    return false;
}
// the drawing size of a step: 1..kDrawSteps = the larger HiDPI steps (884, `up`), kDownFirst.. = the smaller sizes (`down`); {0,0} = not listed
inline DrawSize step_size(const n48dp2r::Table &tb, uint32_t w, uint32_t h, uint32_t step, bool up, bool down) {
    if (step >= 1u && step <= kDrawSteps) return up ? draw_size(w, h, step) : DrawSize{ 0u, 0u };
    if (step >= kDownFirst && step < kStepEnd && down) { const DrawSize d = down_size(w, h, step - kDownFirst); if (d.w != 0u && !has_size(tb, d.w, d.h)) return d; }
    return DrawSize{ 0u, 0u };
}
// The list with drawing sizes: ordinals 0 .. n-1 are the table's rows exactly as row() gives them; then, for every step the plane has, the rows again at that size.
inline bool row_x(const n48dp2r::Table &tb, const N48DispSnap &s, bool sizes, uint32_t ordinal, N48DispMode4 *out, uint64_t bufBytes = 0u, bool down = false) {
    if (ordinal < tb.n) return row(tb, s, ordinal, out, bufBytes);
    if ((!sizes && !down) || tb.n == 0u || !out) return false;
    uint32_t o = ordinal - tb.n, nb = 0u, bi[n48dp2r::kMaxModes];      // 919: the drawing sizes repeat the rows of the plane's OWN size only (bi = their ordinals)
    for (uint32_t i = 0; i < tb.n && i < n48dp2r::kMaxModes; ++i) if (same_size(tb.m[i], s)) bi[nb++] = i;
    for (uint32_t k = 1u; k < kStepEnd; ++k) {      // 0.1.112: then the smaller sizes
        const DrawSize d = step_size(tb, s.w, s.h, k, sizes, down);
        if (d.w == 0u) continue;
        if (o < nb) {
            if (!row(tb, s, bi[o], out) || out->id >= (1u << kDrawShift)) return false;
            out->id = mode_id(out->id, k); out->w = d.w; out->h = d.h; out->pitchBytes = d.w * 4u; out->flags = N48_DM4_VALID;      // never Safe / Default: macOS starts in a plane-size mode
            return true;
        }
        o -= nb;
    }
    return false;
}
inline bool offered_x(const n48dp2r::Table &tb, const N48DispSnap &s, bool sizes, uint32_t id, uint64_t bufBytes = 0u, bool down = false) {
    const uint32_t step = size_of(id);
    if (step != 0u && step_size(tb, s.w, s.h, step, sizes, down).w == 0u) return false;
    if (step != 0u) { const n48dp2r::Mode *m = n48dp2r::find(tb, rate_of(id)); if (!m || !same_size(*m, s)) return false; }      // 919: a drawing size only over a row of the plane's size
    return offered(tb, s, rate_of(id), bufBytes);
}
}   // namespace n48dp2m
#endif
