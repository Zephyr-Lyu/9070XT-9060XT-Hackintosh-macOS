// roadmap-4k160 hp1 (live hot-plug, stage P1): the second display's SLOT exists from boot although no second display is connected. Pure. No I/O.
// Until now a boot with one display never lit pipe 1, published no second framebuffer and started no hot-plug watcher: a monitor plugged in later was never seen
// (15 Nov 2026, measured: OTG1 off, macOS lists nothing). With the switch (NVRAM navi48-dp2idle=1) such a boot brings pipe 1 up WITHOUT a link (op UPIDLE: the base
// geometry, the pixel-rate DTO and OTG1 at the typed CEA 1920x1080@60 raster, exactly the state an unplug leaves behind), makes the plane, and publishes the display
// nub OFFLINE with a stand-in EDID. From there on everything is the machinery that already runs on the card for a display that was there at boot:
//   the watcher (866) sees a sink on any free DisplayPort connector -> RELINK (EDID over AUX) -> stage L2 adoption (917: the mode table from ITS EDID over its
//   timing of the plane's size, the snapshot) -> the generation moves with "online" -> macOS gets a display with its name and its rates.
// What is decided here: which boot gets the idle slot, the stand-in EDID, and what a relink / an adoption means for macOS while NO display has been published yet
// (never "online" with the stand-in EDID). With a display published the answers are the ones of 917, value for value.
// The same slot is the place for the other outputs later (one slot, lit on whichever connector has a sink - RX4Darwin's `Pipe2::use(hpd, tmds)` idea): TMDS on the
// HDMI connector and DP++ adapters are further rows of that choice, not further displays.
#ifndef N48_DP2_IDLE_PURE_H
#define N48_DP2_IDLE_PURE_H
#include <stdint.h>
#include "navi48_dp2_live_pure.h"
namespace n48dp2i {
constexpr uint32_t kSwitchOn = 1u;                              // NVRAM navi48-dp2idle
constexpr uint32_t kNone = 0xffffffffu;
// The boot that gets the idle slot: the switch, a layout that allows a second DisplayPort display (the qualified main display), and nothing that is the second
// display already (an HDMI display with its EDID, or a second DisplayPort sink).
constexpr bool wanted(uint32_t nvram, bool dp2Allowed, bool foreign, bool hdmi, bool dp2Sink) { return nvram == kSwitchOn && dp2Allowed && !foreign && !hdmi && !dp2Sink; }
// 0.1.114 (an HDMI display that is there AT BOOT): until now it was the boot HDMI stage's display (pipe 2 at its typed 1920x1080@60: one rate, no other
// sizes, and the main display held at 60 Hz). With the slot's HDMI row (hp2 / hp3: 165 Hz, the EDID's sizes) the same display is better served by the
// slot: the boot brings the slot up IDLE and the hot-plug watcher lights the HDMI connector on it, exactly as for a monitor plugged in after the start.
// hdmiEdid: the HDMI display with its EDID read at boot; searched: the boot looked for a second DisplayPort sink (not with navi48-hdmi2nd=1) and
// dp2Sink says what it found; hdmiRow: the slot's HDMI row is on (NVRAM navi48-dp2hdmi=1); routeD: this card's HDMI connector is the row's route
// (RX 9070 / 9070 XT, UNIPHY_D); oldStage: NVRAM navi48-hdmiboot=1 = the boot HDMI stage of before.
constexpr bool hdmi_on_slot(bool hdmiEdid, bool searched, bool dp2Sink, uint32_t idleNvram, bool dp2Allowed, bool foreign, bool hdmiRow, bool routeD, bool oldStage) {
    return hdmiEdid && searched && !oldStage && hdmiRow && routeD && wanted(idleNvram, dp2Allowed, foreign, false, dp2Sink);
}
// The HDMI row may light a slot only when macOS can be given the display: a slot that never had a display (pubValid false) waits until an aux
// framebuffer watches (at boot the watcher runs seconds before it; an unadopted display would stay lit and unknown to macOS: n48dp2i::Relinked::Hold).
constexpr bool first_light_ok(bool pubValid, bool watcher) { return pubValid || watcher; }
// The connector the idle slot is parked on (any allowed one: the relink names the real one later). kNone = no connector may carry a second link.
constexpr uint32_t first_connector(const bool allowed[3]) { return allowed[0] ? 0u : allowed[1] ? 1u : allowed[2] ? 2u : kNone; }
// What the aux framebuffer is told from its start: generation 1, OFFLINE (917's start is { 1, online }).
constexpr n48dp2l::State kStart = { 1u, 0u, 0u, 0u };

// A relink came up. pubValid: macOS knows a display on this slot (its base block is gEdidPub). want917: 917's own rule for that case (EDID read, it is not
// gEdidPub, an aux framebuffer watches). read: the display's EDID was read. watcher: an aux framebuffer watches and the table change is not switched off (live_swap_on).
//   Known = the display macOS knows is on the link (917: "back on the link"); Adopt = the watcher adopts it (917 stage L2); Hold = nothing is told: macOS has no
//   display on this slot and this one cannot be given to it (EDID not read, or nobody watches).
enum class Relinked : uint32_t { Known = 0, Adopt = 1, Hold = 2 };
constexpr Relinked relinked(bool pubValid, bool want917, bool read, bool watcher) {
    if (pubValid) return want917 ? Relinked::Adopt : Relinked::Known;
    return (read && watcher) ? Relinked::Adopt : Relinked::Hold;
}
// The adoption ended. pubValid: macOS knows a display on this slot NOW (after a successful first adoption: yes). true = the generation moved (the caller notifies).
// A refused FIRST adoption leaves the slot offline (the stand-in EDID never goes online); everything else is 917's n48dp2l::live.
constexpr bool settle(n48dp2l::State &s, bool pubValid, bool adopted) {
    if (!adopted && !pubValid) return false;
    return n48dp2l::live(s, adopted);
}

// One detailed timing descriptor (18 bytes, EDID 1.4 table 3.21) of a progressive timing with separate digital sync. wMm / hMm: the picture size.
inline void dtd_bytes(const Edid::DetailedTiming &t, uint32_t wMm, uint32_t hMm, uint8_t d[18]) {
    const uint32_t clk = t.pixelClockKHz / 10u;
    d[0] = (uint8_t)clk; d[1] = (uint8_t)(clk >> 8);
    d[2] = (uint8_t)t.hActive; d[3] = (uint8_t)t.hBlank; d[4] = (uint8_t)(((t.hActive >> 8) & 0xfu) << 4 | ((t.hBlank >> 8) & 0xfu));
    d[5] = (uint8_t)t.vActive; d[6] = (uint8_t)t.vBlank; d[7] = (uint8_t)(((t.vActive >> 8) & 0xfu) << 4 | ((t.vBlank >> 8) & 0xfu));
    d[8] = (uint8_t)t.hSyncOffset; d[9] = (uint8_t)t.hSyncWidth;
    d[10] = (uint8_t)((t.vSyncOffset & 0xfu) << 4 | (t.vSyncWidth & 0xfu));
    d[11] = (uint8_t)(((t.hSyncOffset >> 8) & 3u) << 6 | ((t.hSyncWidth >> 8) & 3u) << 4 | ((t.vSyncOffset >> 4) & 3u) << 2 | ((t.vSyncWidth >> 4) & 3u));
    d[12] = (uint8_t)wMm; d[13] = (uint8_t)hMm; d[14] = (uint8_t)(((wMm >> 8) & 0xfu) << 4 | ((hMm >> 8) & 0xfu));
    d[15] = 0u; d[16] = 0u;
    d[17] = (uint8_t)((t.interlaced ? 0x80u : 0u) | 0x18u | (t.vSyncPositive ? 4u : 0u) | (t.hSyncPositive ? 2u : 0u));
}
// The stand-in EDID of the idle slot: one base block (EDID 1.4, digital, no extension) whose preferred timing is the raster the pipe scans, named "N48 IDLE".
// It is what the nub's snapshot carries until the first display is adopted; macOS is never told "online" with it.
inline void idle_edid(const Edid::DetailedTiming &t, uint8_t out[128]) {
    static const uint8_t kHead[54] = {
        0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00,
        0x38, 0x36,                         // manufacturer "NAV"
        0x48, 0x00, 0x01, 0x00, 0x00, 0x00, // product 0x0048, serial 1
        0x01, 36,                           // week 1 of 2026
        0x01, 0x04,                         // EDID 1.4
        0xa5, 60, 34, 0x78, 0x02,           // digital 8 bpc DisplayPort, 60 x 34 cm, gamma 2.2, the preferred timing is the native one
        0xee, 0x91, 0xa3, 0x54, 0x4c, 0x99, 0x26, 0x0f, 0x50, 0x54,
        0x00, 0x00, 0x00,                   // no established timings
        0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01 };
    static const uint8_t kName[18] = { 0x00, 0x00, 0x00, 0xfc, 0x00, 'N', '4', '8', ' ', 'I', 'D', 'L', 'E', '\n', ' ', ' ', ' ', ' ' };
    for (unsigned i = 0; i < 54u; ++i) out[i] = kHead[i];
    dtd_bytes(t, 600u, 340u, out + 54);
    for (unsigned i = 0; i < 18u; ++i) out[72u + i] = kName[i];
    // the range limits around the one timing: +-5 Hz vertical, +-5 kHz horizontal, the pixel clock rounded up to 10 MHz
    const uint32_t vHz = t.refreshMilliHz() / 1000u, hKhz = t.hTotal() ? t.pixelClockKHz / t.hTotal() : 0u, clk10 = (t.pixelClockKHz + 9999u) / 10000u;
    const uint8_t range[18] = { 0x00, 0x00, 0x00, 0xfd, 0x00, (uint8_t)(vHz > 5u ? vHz - 5u : 1u), (uint8_t)(vHz + 5u), (uint8_t)(hKhz > 5u ? hKhz - 5u : 1u), (uint8_t)(hKhz + 5u), (uint8_t)clk10,
                                0x00, 0x0a, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20 };
    for (unsigned i = 0; i < 18u; ++i) out[90u + i] = range[i];
    static const uint8_t kDummy[18] = { 0x00, 0x00, 0x00, 0x10, 0x00, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    for (unsigned i = 0; i < 18u; ++i) out[108u + i] = kDummy[i];
    out[126] = 0u;
    uint8_t sum = 0; for (unsigned i = 0; i < 127u; ++i) sum = (uint8_t)(sum + out[i]);
    out[127] = (uint8_t)(0u - sum);
}
}   // namespace n48dp2i
#endif
