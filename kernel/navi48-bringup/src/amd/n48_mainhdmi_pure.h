// 0.1.115 (HDMI as the main display, step 1): the firmware lit an HDMI monitor on pipe 0 and no DisplayPort monitor is there.
//
// A tester's RX 9060 XT (Sapphire, connectors DP on PHY A, HDMI on PHY B, HDMI on PHY C; 4 Dec 2026, rc6u) with only an HDMI monitor:
// the firmware lit it through DIG1 / DIG2 on OTG0, the connector discovery found it ("back ends enabled 0/0/1 -> monitor on connector 2"),
// but the native boot waited for "EDID,AUX2" - RDNA4FB publishes an HDMI connector's EDID as "EDID,DDC<line>" - and stopped at its
// "framebuffer" step: no native boot, WindowServer without acceleration.
//
// The rule here answers ONE question from facts read at boot: is the transmitter the firmware lit an HDMI connector, and which DDC line
// carries its EDID? Only then the main display's EDID is looked for under "EDID,DDC<line>"; the display is always a FOREIGN one (its
// firmware mode stays, no rate engine, no rate list: those address a DisplayPort link). Everything unclear answers kNone = as before.
// ddc_line: transmitters 0..2 (the connector exchange of n48_portswap_pure.h). 0.1.130 ddc_line_fourth: the HDMI connector on the
// fourth transmitter (PHY D, the reference RX 9070 XT), which is not in the exchange.
#ifndef N48_MAINHDMI_PURE_H
#define N48_MAINHDMI_PURE_H
#include <stdint.h>
#include "n48_ports_pure.h"
#include "n48_portswap_pure.h"
#include "n48_role_pure.h"
namespace n48mainhdmi {
constexpr uint32_t kNone = 0xffffffffu;
constexpr uint32_t kMaxLine = 3u;      // "EDID,DDC0" .. "EDID,DDC3"
// litMask: bit i = DIGi's back end was enabled when this driver started (i = 0..2), read before anything was changed.
// transmitter: the one the connector discovery named (the exchanged one, or the home transmitter).
inline uint32_t ddc_line(const n48ports::Table &t, uint32_t transmitter, uint32_t litMask, uint32_t hpdY) {
    if (!t.ok || hpdY == 0xffffffffu || !n48port::valid_port(transmitter)) return kNone;
    if (litMask != (1u << transmitter)) return kNone;                     // none, two, or another back end lit: not this case
    const n48ports::Port *found = nullptr;
    for (unsigned i = 0; i < t.count; ++i) {
        if (t.port[i].link != (int)transmitter) continue;
        if (found) return kNone;                                         // two connectors on one transmitter: unclear
        found = &t.port[i];
    }
    if (!found || found->kind != n48ports::Kind::HDMI) return kNone;      // a DisplayPort connector (the case of before), or nothing known
    if (found->ddc > kMaxLine || !n48ports::plugged(*found, hpdY)) return kNone;
    return found->ddc;
}
// 0.1.130: the HDMI connector on the FOURTH transmitter (PHY D: the reference RX 9070 XT), booted with that monitor alone. There is no
// connector exchange for PHY D and the firmware may take any back end for it, so the rule is the boot state as a whole: exactly ONE back
// end lit (any of DIG0..3, litMask bit i = DIGi), NO other connector plugged, and the one HDMI connector on PHY D plugged. Then that monitor
// is the only display there is, and so the one the firmware lit. Everything else answers kNone (ddc_line's rule, or as before 0.1.130).
constexpr uint32_t kFourth = 3u;
inline uint32_t ddc_line_fourth(const n48ports::Table &t, uint32_t litMask, uint32_t hpdY) {
    if (!t.ok || hpdY == 0xffffffffu) return kNone;
    if (litMask == 0u || litMask > 0xfu || (litMask & (litMask - 1u)) != 0u) return kNone;   // none, two, or a bit no back end has
    const n48ports::Port *found = nullptr;
    for (unsigned i = 0; i < t.count; ++i) {
        const n48ports::Port &q = t.port[i];
        const bool mine = q.kind == n48ports::Kind::HDMI && q.link == (int)kFourth;
        if (!mine) { if (n48ports::plugged(q, hpdY)) return kNone; continue; }            // another monitor is there: not this case
        if (found) return kNone;                                                           // two connectors on PHY D: unclear
        found = &q;
    }
    if (!found || found->ddc > kMaxLine || !n48ports::plugged(*found, hpdY)) return kNone;
    return found->ddc;
}
constexpr const char *edid_key(uint32_t line) {
    return line == 0u ? "EDID,DDC0" : line == 1u ? "EDID,DDC1" : line == 2u ? "EDID,DDC2" : line == 3u ? "EDID,DDC3" : nullptr;
}
// An HDMI main display is never the qualified one, whatever its EDID's preferred timing is: the qualified raster's engines drive a DisplayPort link.
constexpr n48role::Main kind(n48role::Main m, bool hdmiMain) { return (hdmiMain && m == n48role::Main::Typed) ? n48role::Main::Foreign : m; }
// The main monitor's own rate list (Navi48MainRates.h) changes a DisplayPort link: never with an HDMI main display.
constexpr bool main_rates(bool foreign, bool switchOn, bool hdmiMain) { return foreign && switchOn && !hdmiMain; }
}   // namespace n48mainhdmi
#endif
