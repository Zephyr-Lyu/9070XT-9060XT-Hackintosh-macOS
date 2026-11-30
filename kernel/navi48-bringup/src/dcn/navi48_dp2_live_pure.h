// roadmap-4k160 917 (live swap, stage L2): ANOTHER display on the second DisplayPort link while macOS runs - what macOS is told, and when. Pure. No I/O.
// Stage L1 (876) guarantees a picture and leaves macOS with the display it read at boot (its name, its mode list) until a restart. Stage L2 makes the display macOS
// has follow the display on the link, through the aux framebuffer's connect-change interrupt (Navi48DisplayOps.h ABI 5, aux >= 0.0.13):
//   * a display that is NOT the one macOS knows, and that lists a timing of the plane's size: the mode table is rebuilt from ITS EDID over ITS timing of that size
//     (id 1), the pipe is taken to that timing, the nub's snapshot gets its EDID and refresh, the generation moves -> macOS reads name and rates again;
//   * no display on the link for kOfflineTicks watcher ticks: the generation moves with "offline" -> macOS takes the display out of the desktop (windows go to the
//     other display); the next display on the link brings it back;
//   * the plane never changes (size, pitch, buffers): a display that lists no timing of the plane's size keeps stage L1's behaviour (a restart gives it its own modes).
// Off switch: NVRAM navi48-dp2liveoff (bit 0: never report "offline"; bit 1: no table change, stage L1 as before). Without an aux framebuffer that watches (ABI 5)
// nothing of this file runs.
#ifndef N48_DP2_LIVE_PURE_H
#define N48_DP2_LIVE_PURE_H
#include <stdint.h>
#include "navi48_dp2_modes_pure.h"
namespace n48dp2l {
constexpr uint32_t kOfflineTicks = 6u;                          // watcher ticks (500 ms) without a link before macOS is told the display is gone
constexpr uint32_t kWakeTicks = 30u;                            // ... when macOS had the display powered down during that absence: a display waking from standby gets 15 s
constexpr uint32_t kOffNoOffline = 1u, kOffNoSwap = 2u;         // NVRAM navi48-dp2liveoff
// gen: what conn_state reports (starts at 1); online: what macOS was told last; absent: powered ticks without a link; slept: macOS had the display powered down
// at some point of this absence
struct State { uint32_t gen, online, absent, slept; };
constexpr State kStart = { 1u, 1u, 0u, 0u };
// One watcher tick. powerOn: macOS has the display powered. Many displays drop their hot-plug line in standby: nothing is told while the display is powered down
// (that would undo the display sleep that caused it), and a display that is waking gets kWakeTicks to answer before it counts as gone.
// true = the generation moved (the caller notifies).
constexpr bool tick(State &s, bool linkLive, bool powerOn, bool offlineAllowed) {
    if (linkLive) { s.absent = 0u; s.slept = 0u; return false; }      // "online again" is told by live(), once the display on the link is settled
    if (!powerOn) { s.absent = 0u; s.slept = 1u; return false; }
    if (s.absent < 100000u) ++s.absent;
    if (!offlineAllowed || !s.online || s.absent < (s.slept ? kWakeTicks : kOfflineTicks)) return false;
    s.online = 0u; ++s.gen;
    return true;
}
// The link is live and the display on it is settled. changed: it is not the display macOS knew (its table was adopted). true = the generation moved.
constexpr bool live(State &s, bool changed) {
    s.absent = 0u; s.slept = 0u;
    if (s.online && !changed) return false;
    s.online = 1u; ++s.gen;
    return true;
}

// The EDID as the nub's snapshot carries it (Navi48DisplayNub.cpp, publish): at most two blocks. Two blocks when the display has an extension whose checksum holds
// (an EDID that announces more than one says 1: only one is carried); else the base block alone (extension count 0). The base block's checksum follows the count.
// Returns the snapshot's edidLen: 256, 128, or 0 (no usable base block).
inline uint32_t snap_edid(const uint8_t *in, uint32_t len, uint8_t out[256]) {
    if (!in || !out || len < 128u || !n48disp_edid_header_ok(in) || !n48disp_edid_sum_ok(in)) return 0u;
    for (unsigned i = 0; i < 256u; ++i) out[i] = (i < len && i < 256u) ? in[i] : 0u;
    const bool two = len >= 256u && in[126] >= 1u && n48disp_edid_sum_ok(in + 128);
    const uint8_t count = two ? 1u : 0u;
    out[127] = (uint8_t)(out[127] + out[126] - count); out[126] = count;
    if (!two) for (unsigned i = 128u; i < 256u; ++i) out[i] = 0u;
    return two ? 256u : 128u;
}

// The test stand-in's NAME (stage L2 with op FAKEON): the monitor-name descriptor of the base block reads "N48 TEST", so the change shows in System Settings.
// false = the block has no name descriptor (nothing changed).
inline bool fake_name(uint8_t b[128]) {
    static const char kName[13] = { 'N', '4', '8', ' ', 'T', 'E', 'S', 'T', '\n', ' ', ' ', ' ', ' ' };
    for (unsigned d = 54u; d <= 108u; d += 18u) {
        if (b[d] != 0u || b[d + 1u] != 0u || b[d + 2u] != 0u || b[d + 3u] != 0xfcu) continue;
        for (unsigned i = 0; i < 13u; ++i) b[d + 5u + i] = (uint8_t)kName[i];
        uint8_t sum = 0; for (unsigned i = 0; i < 127u; ++i) sum = (uint8_t)(sum + b[i]);
        b[127] = (uint8_t)(0u - sum);
        return true;
    }
    return false;
}

// The base timing of ANOTHER display on the running plane: its own timing with the plane's active size, planned by the model. The order of preference: the preferred
// timing (the first detailed timing of the base block) when it has the size; then the listed timing nearest to 60 Hz (EDID order among equals: base block, CTA detailed
// timings, CTA video codes). plan(timing, image): the model's image for the timing as the second stream. false = it lists none the pipe can scan.
constexpr uint32_t kMaxCands = 48u;
template <class PlanFn>
inline bool pick_plane_base(const uint8_t *edid, uint32_t len, uint32_t w, uint32_t h, uint32_t linkKhz, PlanFn plan, Edid::DetailedTiming &t, n48dp2r::Image &img) {
    struct Cand { Edid::DetailedTiming t; uint32_t score; bool used; };
    Cand c[kMaxCands]; uint32_t n = 0u;
    auto consider = [&](const Edid::DetailedTiming &x, bool preferred) {
        if (n >= kMaxCands || x.hActive != w || x.vActive != h || !n48dp2r::base_ok(x, linkKhz)) return;
        for (uint32_t i = 0; i < n; ++i) if (n48dp2r::same_raster(c[i].t, x)) return;
        const uint32_t mhz = x.refreshMilliHz();
        c[n++] = Cand{ x, preferred ? 0u : 1u + (mhz > 60000u ? mhz - 60000u : 60000u - mhz), false };
    };
    Edid::BaseInfo base{};
    if (!edid || len < Edid::BlockSize || !Edid::parseBaseBlock(edid, len, base)) return false;
    for (size_t i = 0; i < base.dtdCount && i < 4u; ++i) consider(base.dtds[i], i == 0u && base.hasPreferred);
    Edid::CtaCaps cta{};
    if (len >= 2u * Edid::BlockSize && base.extensionCount >= 1u && Edid::blockChecksumOk(edid + Edid::BlockSize) && Edid::parseCtaBlock(edid + Edid::BlockSize, cta)) {
        for (size_t i = 0; i < cta.dtdCount && i < Edid::MaxCtaDtds; ++i) consider(cta.dtds[i], false);
        for (size_t i = 0; i < cta.vicCount && i < 32u; ++i) { Edid::DetailedTiming x{}; if (Edid::vicTiming(cta.vics[i], x)) consider(x, false); }
    }
    for (uint32_t round = 0; round < n; ++round) {
        uint32_t best = n;
        for (uint32_t i = 0; i < n; ++i) if (!c[i].used && (best == n || c[i].score < c[best].score)) best = i;
        if (best == n) break;
        c[best].used = true;
        n48dp2r::Image m{};
        if (plan(c[best].t, m) && n48dp2r::image_matches(m, c[best].t)) { t = c[best].t; img = m; return true; }
    }
    return false;
}

// The change of display as the rate engine's builder takes it: a two-row table. Id 1 = the new display's base timing (its image is handed to n48dp2r::build as the
// "60 Hz image"), id 2 = the timing the pipe scans now with the image it runs. build(tx, 1, 2, ...) is the change, build(tx, 2, 1, ...) the way back.
inline void swap_table(const Edid::DetailedTiming &base, const Edid::DetailedTiming &running, const n48dp2r::Image &runningImage, n48dp2r::Table &tx) {
    tx = {};
    tx.m[tx.n++] = n48dp2r::Mode{ 1u, base, n48dp2r::kSrcBoot, 0u, 0u, 0u, {} };
    n48dp2r::Mode m{}; m.id = 2u; m.t = running; m.source = n48dp2r::kSrcFixed; m.image = runningImage;
    tx.m[tx.n++] = m;
}
// What the adoption does with the pipe. Keep: the pipe already scans the new base raster (nothing is programmed). Move: the two-row change.
enum class Pipe : uint32_t { Keep = 0, Move = 1 };
inline Pipe pipe_action(const Edid::DetailedTiming &base, const Edid::DetailedTiming &running) { return n48dp2r::same_raster(base, running) ? Pipe::Keep : Pipe::Move; }
// The refresh of mode 1 as the snapshot carries it (16.16 Hz), from the new base timing: Navi48DisplayOps.h's rule for every other row
inline uint32_t snap_refresh1616(const Edid::DetailedTiming &base) { return n48disp_refresh1616((uint64_t)base.pixelClockKHz * 1000ull, base.hTotal(), base.vTotal()); }
}   // namespace n48dp2l
#endif
