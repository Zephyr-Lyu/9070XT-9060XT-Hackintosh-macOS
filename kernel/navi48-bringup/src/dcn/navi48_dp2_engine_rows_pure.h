// Option 4, stage 4b: the 4K's high rates (120 / 144 / 160 Hz, the DSC pair engine) as rows of the SECOND DisplayPort display's mode list.
//
// The aux framebuffer takes its rows from the bring-up kext (N48DispOps4 mode_at / set_mode / mode_state): three more rows, after the
// table's own, need no change of the aux kext. They are offered only while the engine can serve the second display (`Gate`: the switch
// navi48-4k2=1, the engine view on and the plane the qualified 3840x2160). Selecting one does NOT program anything: like RDNA4FB for the
// main display, the selection is RECORDED (a n48dpwant::Want) and the kext's want tick runs the same engine (dp160TrialRate) it runs for
// the main display; mode_state tells the framebuffer what the link really does. Pure; host test tests/pipeswap/engine_rows_test.cpp.
#pragma once
#include <stdint.h>
#include "../Navi48DisplayOps.h"
#include "../Navi48DpWant.h"
#include "navi48_dp2_modes_pure.h"   // the drawing sizes (n48dp2m::draw_size, mode_id: rate id | step << 8)

namespace n48e2r {

// Rate ids of the second display's table are 1..16 (navi48_dp2_modes_pure.h) or a fixed plan's id; these never meet them.
constexpr uint32_t kId120 = 0xE0u, kId144 = 0xE1u, kId160 = 0xE2u;
struct Row { uint32_t id, hz, pixKhz, htotal, vtotal; };
// The rasters the engine's three pair profiles scan (dcn41_dp{120,144,160}_modeset_profile.h; amd/vcn50_dcn.inc live_raster).
constexpr Row kRows[3] = { { kId120, 120u, 1097750u, 4000u, 2287u }, { kId144, 144u, 1277400u, 4000u, 2220u }, { kId160, 160u, 1404370u, 3936u, 2230u } };
constexpr uint32_t kW = 3840u, kH = 2160u;

constexpr bool is_engine(uint32_t id) { return id == kId120 || id == kId144 || id == kId160; }
constexpr uint32_t hz_of(uint32_t id) { return id == kId120 ? 120u : id == kId144 ? 144u : id == kId160 ? 160u : 0u; }
constexpr uint32_t id_of(uint32_t hz) { return hz == 120u ? kId120 : hz == 144u ? kId144 : hz == 160u ? kId160 : 0u; }

// When the rows exist. `planeW / planeH` = the second display's plane (the snapshot); `tableHasId` = the table already uses one of our ids.
// `sizes` = the second display lists its larger drawing sizes (the HiDPI steps, navi48-dp2hidpi=1).
// `maxHz` = the highest refresh rate the monitor itself declares (max_hz below): a row above it is not listed.
struct Gate { bool route, view, tableHasId; uint32_t planeW, planeH; bool sizes = false; uint32_t maxHz = 160u; };
constexpr bool offered(const Gate &g) { return g.route && g.view && !g.tableHasId && g.planeW == kW && g.planeH == kH; }

// 10 Dec 2026 (the owner: "not by monitor model, for everybody"): which of the three rates a monitor gets is read from ITS EDID, not from
// the one monitor the engine was built on. The top rate = the range limits descriptor's maximum vertical rate (block 0, tag 0xFD, with the
// +255 offset flag of EDID 1.4); a monitor without that descriptor gets 120 Hz when its CTA block lists 3840x2160 120 Hz (video code 118),
// else no high rate. The rows are in rising order, so the listed ones are the first rates(g).
inline uint32_t max_hz(const uint8_t *e, uint32_t len) {
    if (!e || len < 128u) return 0u;
    for (uint32_t i = 0u; i < 4u; ++i) {
        const uint8_t *p = e + 54u + 18u * i;
        if (p[0] || p[1] || p[2] || p[3] != 0xFDu) continue;
        const uint32_t vmax = p[6] + ((p[4] & 0x02u) ? 255u : 0u);
        if (vmax >= 24u) return vmax;
    }
    if (len >= 256u && e[128] == 0x02u && e[130] >= 4u && e[130] <= 127u)
        for (uint32_t i = 132u; i < 128u + e[130];) {
            const uint32_t tag = e[i] >> 5, n = e[i] & 31u;
            if (i + 1u + n > 128u + e[130]) break;
            if (tag == 2u) for (uint32_t k = 1u; k <= n; ++k) if (e[i + k] == 118u) return 120u;
            i += 1u + n;
        }
    return 0u;
}
constexpr uint32_t rates(const Gate &g) { return g.maxHz >= 160u ? 3u : g.maxHz >= 144u ? 2u : g.maxHz >= 120u ? 1u : 0u; }

// 10 Dec 2026 (the owner: the scaled sizes had 60 Hz only): the three rows AGAIN at every larger drawing size the table's own rows have
// (n48dp2m steps 1..3 of the 3840x2160 plane: 5120x2880, 6016x3384, 6720x3780), id = rate id | step << 8. A drawing size changes nothing of
// the plane, the link or the timing (macOS draws that many pixels, the Metal bundle brings them down to the plane), so the engine round is
// the same round; only the step is recorded. kRowsMax = the three rows at the plane's size and at each step.
// With a monitor whose top rate is lower there are rates(g) rows per size instead of three.
constexpr uint32_t kRowsMax = 3u * (1u + n48dp2m::kDrawSteps);
constexpr bool step_listed(const Gate &g, uint32_t step) { return step == 0u || (g.sizes && step <= n48dp2m::kDrawSteps && n48dp2m::draw_size(kW, kH, step).w != 0u); }
// Row k as the aux framebuffer reads it: 0..2 at the plane's size, then three per listed step. Never Safe / Default: macOS starts at the table's own 60 Hz row.
inline bool row(const Gate &g, uint32_t k, N48DispMode4 *out) {
    const uint32_t per = rates(g);
    if (!out || !offered(g) || per == 0u) return false;
    uint32_t step = 0u;
    if (k >= per) {
        uint32_t o = k - per; bool found = false;
        for (uint32_t s = 1u; s <= n48dp2m::kDrawSteps && !found; ++s) {
            if (!step_listed(g, s)) continue;
            if (o < per) { step = s; k = o; found = true; } else o -= per;
        }
        if (!found) return false;
    }
    const Row &r = kRows[k];
    *out = N48DispMode4{};
    out->id = r.id; out->w = kW; out->h = kH; out->pitchBytes = kW * 4u; out->flags = N48_DM4_VALID; out->htotal = r.htotal; out->vtotal = r.vtotal;
    out->pixHz = (uint64_t)r.pixKhz * 1000ull; out->refresh1616 = n48disp_refresh1616(out->pixHz, out->htotal, out->vtotal);
    if (step != 0u) { const n48dp2m::DrawSize d = n48dp2m::draw_size(kW, kH, step); out->id = n48dp2m::mode_id(r.id, step); out->w = d.w; out->h = d.h; out->pitchBytes = d.w * 4u; }
    return true;
}
// Is `mode` (rate id | step << 8) one of the listed engine rows?
inline bool offered_mode(const Gate &g, uint32_t mode) {
    const uint32_t hz = hz_of(n48dp2m::rate_of(mode));
    return offered(g) && hz != 0u && hz <= g.maxHz && step_listed(g, n48dp2m::size_of(mode));
}
// The link already scans this rate and macOS wants it: a selection of the same rate at another drawing size records the step only.
constexpr bool live_at(n48dpwant::Link link, uint32_t hz) {
    return (link == n48dpwant::Link::Live160 && hz == 160u) || (link == n48dpwant::Link::Live144 && hz == 144u) || (link == n48dpwant::Link::Live120 && hz == 120u);
}
// The step mode_state names over an engine row: a larger drawing size, or none (a smaller size is never an engine row).
constexpr uint32_t engine_step(uint32_t step) { return step <= n48dp2m::kDrawSteps ? step : 0u; }

// The recorded selection (what the want tick reads instead of RDNA4FB's while the engine serves the second display).
// `select` answers what set_mode answers. `id` is a rate id (the drawing-size step already taken off):
//   an engine row               -> recorded as 120 / 144 / 160;
//   the table's 4K 60 Hz row    -> recorded as 60 (the engine returns to 60 if it is high; nothing else is touched);
//   any other table row         -> NOT ours (false): the caller refuses it while the engine is high or busy (every rate goes through 60).
struct Selection { uint32_t milliHz = 60000u, changes = 0u; uint64_t atNs = 0ull; };
inline bool select(Selection &s, uint32_t id, uint32_t base60Id, uint64_t now) {
    const uint32_t hz = is_engine(id) ? hz_of(id) : (id == base60Id && base60Id != 0u ? 60u : 0u);
    if (hz == 0u) return false;
    s.milliHz = hz * 1000u; s.changes++; s.atNs = now;
    return true;
}
inline n48dpwant::Want want_of(const Selection &s) {
    n48dpwant::Want w{};
    w.active = 1u; w.milliHz = s.milliHz; w.changes = s.changes; w.changedAtNs = s.atNs;
    return w;
}

// What mode_state answers: the mode the link scans and the N48_MST_* flags.
//   live at a high rate     -> that rate's row;
//   busy                    -> the selection's row (or the 60 row), BUSY;
//   at 60 (boot / returned) -> the table's mode (tableNow); RECOVERED when macOS wanted a high rate and the engine gave it up
//   lost                    -> 0, FAILED.
struct State { uint32_t now, flags; };
inline State state(n48dpwant::Link link, const Selection &s, uint32_t tableNow, bool gaveUp) {
    using n48dpwant::Link;
    switch (link) {
    case Link::Live160: return { kId160, 0u };
    case Link::Live144: return { kId144, 0u };
    case Link::Live120: return { kId120, 0u };
    case Link::Busy: { const uint32_t id = id_of(s.milliHz / 1000u); return { id ? id : tableNow, N48_MST_BUSY }; }
    case Link::Boot60: case Link::Returned60: return { tableNow, (gaveUp && s.milliHz != 60000u) ? (uint32_t)N48_MST_RECOVERED : 0u };
    default: return { 0u, N48_MST_FAILED };
    }
}
// Is a table row (not ours) allowed now? Only while the link is at 60 and macOS wants 60.
inline bool table_change_ok(n48dpwant::Link link, const Selection &s) {
    return (link == n48dpwant::Link::Boot60 || link == n48dpwant::Link::Returned60) && s.milliHz == 60000u;
}

// Stage 5: does the 4K engine own the second link right now? While it serves that display and the link is anything but its plain 60 Hz
// (busy, live at a high rate on pipes 1 + 3, or stopped in a state nobody can name), the second link's own operations (navi48_dp2.inc:
// unlink / relink / rate / mode / plane / HDMI row, and the hot-plug watcher that runs them) must not touch it: they answer "busy".
constexpr bool link_owned(bool target, n48dpwant::Link link) {
    return target && link != n48dpwant::Link::Boot60 && link != n48dpwant::Link::Returned60;
}

// ---- Hot-plug while the engine scans a high rate (10 Dec 2026, the owner moved the 4K's cable at 160 Hz: black) ----
// The second link's own watcher stands back while the engine owns the link, so nobody trained the link again when the cable came back (a
// monitor that is switched off and on drops its hot-plug line the same way). One 500 ms tick of the watcher:
//   * live at a high rate and the engine's connector reads "no sink" on kReplugLowTicks ticks in a row -> the cable is OUT (nothing is done:
//     no link can be trained without a monitor; the pipes keep scanning);
//   * out, and the SAME connector reads "sink" on kReplugHighTicks ticks in a row -> Retrain, once: the reconciler's return to 60 Hz trains
//     the link, its round brings the wanted rate back (n48dpwant::Reconciler::retrain).
// A cable that comes back on ANOTHER connector is not served at a high rate (the live move of an engine's link froze the machine, 878).
constexpr uint32_t kReplugLowTicks = 2u, kReplugHighTicks = 4u;
enum class Replug : uint32_t { None = 0, Out = 1, Retrain = 2 };
struct ReplugState { uint32_t low = 0u, high = 0u; bool out = false; };
// Is the 4K engine currently scanning a high-refresh rate (eligible for same-connector HPD retrain)?
// Generic dp4k mode checks LinkState::LiveHigh (raw value 1) so 120/144/160/165/170/240 Hz are all covered;
// legacy mode keeps Live160 / Live144 / Live120 unchanged.
constexpr bool high_rate_live(bool dp4k, uint32_t dp4kLinkStateRaw, n48dpwant::Link legacyLink) {
    return dp4k ? (dp4kLinkStateRaw == 1u)
                : (legacyLink == n48dpwant::Link::Live160 ||
                   legacyLink == n48dpwant::Link::Live144 ||
                   legacyLink == n48dpwant::Link::Live120);
}
// Watcher thread routing: on a single-display boot (secondUp == false), only HPD observation and main-display
// high-rate replug retrain run; all second-display DP2 / HDMI / live-swap / main-move logic stays gated on secondUp.
enum class WatchMode : uint32_t { Off = 0, Paused = 1, MainOnly = 2, Full = 3 };
constexpr WatchMode watch_mode(bool devReady, bool paused, bool secondUp) {
    return !devReady ? WatchMode::Off : paused ? WatchMode::Paused : secondUp ? WatchMode::Full : WatchMode::MainOnly;
}
constexpr Replug replug_tick(ReplugState &s, bool live, bool sense) {
    if (!live) { s.low = 0u; s.high = 0u; return Replug::None; }      // busy / returning: `out` is kept (the return it asked for is running)
    if (!s.out) {
        s.low = sense ? 0u : s.low + 1u;
        if (s.low < kReplugLowTicks) return Replug::None;
        s.out = true; s.low = 0u; s.high = 0u;
        return Replug::Out;
    }
    s.high = sense ? s.high + 1u : 0u;
    if (s.high < kReplugHighTicks) return Replug::None;
    s = ReplugState{};
    return Replug::Retrain;
}

// ---- Stage 5: when the native boot turns the engine's view on (the 4K as the SECOND display, the engine on pipes 1 + 3) ----
// The layout the engine is taken to: the firmware lit a foreign DisplayPort monitor on connector 1 (pipe 0, no connector exchange), and the
// second DisplayPort display (pipe 1, a real sink, not the idle slot, not an HDMI monitor) is the qualified 4K on another connector. To the
// engine this is its qualified "4K + a second DisplayPort display on pipe 1" layout, seen through the view (its pipe 1 = the hardware's pipe 0).
// Anything else leaves the view off: the boot is then exactly the boot before stage 5.
enum class Boot : uint32_t { On = 0, NoSwitch, MainNotForeign, MainHdmi, MainExchange, Irregular, NoSecond, SecondIdle, SecondHdmi, ThirdDisplay,
                             SecondNotQualified, SecondTiming, SecondConnector, RatesOff };
// The timing the second link must run at boot: the 4K's EDID preferred mode, which is the raster the engine's 60 Hz profile was captured on.
constexpr uint32_t kBootKhz = 533250u;
struct BootFacts {
    bool route;              // on unless NVRAM / boot-arg navi48-4k2=0 (switch_on)
    bool foreign;            // the display the firmware lit is not the qualified one (n48role::Boot::NativeForeign)
    bool mainHdmi;           // ... and it is an HDMI monitor
    bool portSwap;           // the main display is not on connector 1 (the connector exchange is on)
    bool irregular;          // a board whose AUX lines differ from its transmitters
    bool second;             // a second DisplayPort display was brought up on pipe 1
    bool secondIdle;         // ... as the idle slot (no sink)
    bool secondHdmi;         // the second display is an HDMI monitor (PHY C or the boot HDMI stage)
    bool third;              // a third display is lit or was tried
    bool secondQualified;    // the second sink's EDID is the qualified 4K (n48role::classify == Typed)
    bool rates;              // the driver's boot rates are on (NVRAM navi48-bootrates)
    uint32_t secondConnector;
    uint32_t secondW, secondH, secondKhz;   // the timing the second link came up at (dp2BaseInfo)
};
// 10 Dec 2026 (the owner: "for everybody, not only for me"): the layout's switches were tester switches that somebody had to set to 1 by hand
// (navi48-foreign2, navi48-foreign-clk, navi48-foreign-pref, navi48-4k2, navi48-dp2hidpi). They are ON now when nothing is set: the driver
// reads the monitors and decides (boot() below, the EDID's top rate above). A switch that IS set says what it says: 0 = off (the way back).
constexpr bool switch_on(bool present, uint32_t value) { return !present || value == 1u; }
constexpr Boot boot(const BootFacts &f) {
    return !f.route ? Boot::NoSwitch : !f.foreign ? Boot::MainNotForeign : f.mainHdmi ? Boot::MainHdmi : f.portSwap ? Boot::MainExchange :
           f.irregular ? Boot::Irregular : f.secondHdmi ? Boot::SecondHdmi : f.third ? Boot::ThirdDisplay : !f.second ? Boot::NoSecond :
           f.secondIdle ? Boot::SecondIdle : !f.secondQualified ? Boot::SecondNotQualified :
           (f.secondW != kW || f.secondH != kH || f.secondKhz != kBootKhz) ? Boot::SecondTiming :
           (f.secondConnector > 2u || f.secondConnector == 1u) ? Boot::SecondConnector : !f.rates ? Boot::RatesOff : Boot::On;
}
constexpr const char *boot_name(Boot b) {
    return b == Boot::On ? "on" : b == Boot::NoSwitch ? "off (NVRAM navi48-4k2=0)" : b == Boot::MainNotForeign ? "off: the main display is the qualified one (its own engine)" :
           b == Boot::MainHdmi ? "off: the main display is an HDMI monitor" : b == Boot::MainExchange ? "off: the main display is not on connector 1" :
           b == Boot::Irregular ? "off: this board's AUX lines differ from its transmitters" : b == Boot::SecondHdmi ? "off: the second display is an HDMI monitor" :
           b == Boot::ThirdDisplay ? "off: three displays" : b == Boot::NoSecond ? "off: no second DisplayPort display" :
           b == Boot::SecondIdle ? "off: the second display's slot is idle" : b == Boot::SecondNotQualified ? "off: the second display is not the qualified 4K" :
           b == Boot::SecondTiming ? "off: the 4K did not come up at 3840x2160 60 Hz, 533250 kHz (the clock floor was not held, or NVRAM navi48-foreign-clk=0 / navi48-foreign-pref=0)" :
           b == Boot::SecondConnector ? "off: the second display's connector cannot be exchanged with connector 1" : "off: the boot rates are off (NVRAM navi48-bootrates)";
}

}  // namespace n48e2r
