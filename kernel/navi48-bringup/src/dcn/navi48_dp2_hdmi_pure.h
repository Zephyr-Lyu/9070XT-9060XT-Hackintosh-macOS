// roadmap-4k160 hp2 (live hot-plug, stage P3 / H1): an HDMI monitor becomes the SECOND ROW of the one second-display slot (pipe 1). Pure. No I/O.
// The slot's pipe (OTG1 / ODM1 / OPP1 / HUBP1, its plane, its nub, the 160 Hz round's pipe-1 variant) stays as it is; only the back end changes from a DisplayPort
// link (DP DTO 1, DIG<connector>) to TMDS on the card's HDMI connector (UNIPHY_D / DIG3 / DDC line 3 / hot-plug byte 3 of DC_GPIO_HPD_Y, VBIOS hpd4, connector
// object 0x0C). RX4Darwin's Pipe2::use(hpd, tmds) idea: one slot, lit on whichever connector has a sink.
//   up:   EDID over DDC3 (refused without a valid base block) -> VBIOS SET_PIXEL_CLOCK crtc 1 on PLL3 / UNIPHY_D (DVI) -> OTG1's DP DTO and PIPE_DTO_SRC_SEL off
//         (Linux dccg401_set_dp_dto for a TMDS signal: the OTG then runs on the PHY PLL) -> TRANSMITTER enable PHY D (DVI) -> DIG3 stream setup (DVI) -> the
//         `disp2 connect` register list of instance 2 with OTG1 as DIG3's source -> verify (OTG1 counts, DIG3 front end and FIFO on);
//   down: the reverse (the DIG3 part of `disp2 off`, TRANSMITTER disable, the DP DTO back, PLL3 released).
// Stage H1 scope: DVI signalling at the slot's running raster (no AVI / audio; an HDMI monitor accepts DVI up to 165 MHz), one mode for macOS. Other pixel clocks
// (120 / 144 Hz), HDMI 2.0 scrambling (165 Hz) and AVI are stages H2 / H3. Off switch: NVRAM navi48-dp2hdmi (absent / 0 = nothing of this runs).
#ifndef N48_DP2_HDMI_PURE_H
#define N48_DP2_HDMI_PURE_H
#include <stdint.h>
#include "navi48_disp2.h"
namespace n48dp2h {
constexpr uint32_t kSwitchOn = 1u;                  // NVRAM navi48-dp2hdmi
constexpr uint32_t kHpdByte = 3u;                   // DC_GPIO_HPD_Y byte of the HDMI connector
constexpr uint8_t kPhy = 3u, kHpdSel = 4u, kConnObj = 0x0Cu, kDig = 3u, kPll = 0x17u, kEncObj = 0x20u, kCrtc = 1u, kDviMode = 2u, kHdmiMode = 3u, kLanes = 4u;
constexpr uint8_t init_dig_mode(bool audioWanted, bool edidHdmiAudio) { return (audioWanted && edidHdmiAudio) ? kHdmiMode : kDviMode; }
constexpr uint8_t kActDisable = 0u, kActEnable = 1u, kActStreamSetup = 0x0Fu;
constexpr uint32_t kMaxDviKhz = 165000u;            // single-link TMDS without HDMI 2.0 scrambling, DVI signalling (stage H1)
// 966: the adoption's timing rules (n48dp2r::base_ok / build_modes_base) take a DisplayPort link rate; the HDMI row has none (965's card trial: "lists no timing
// of the plane's size", gLinkKhz 0). This is the link rate whose four-lane 24-bpp capacity (n48dp2r::link_max_khz) is exactly the DVI limit above.
constexpr uint32_t kAdoptLinkKhz = 123750u;
constexpr uint32_t kHighTicks = 3u, kLowTicks = 2u, kBackoffTicks = 10u;

// (HDMI rates on the RX 9060 XT, step 1) the back end as a ROUTE instead of constants. The engine was written for the RX 9070 XT's HDMI
// connector (UNIPHY_D); the RX 9060 XT's is UNIPHY_C (AtomBIOS route HDMI-A / 0x330c / 0x2120 / ddc 2 / hpd 3, amd/n48_ports_pure.h). The rule
// the card's route table gives: phy = link, hpd select = hot-plug pin, HPD_Y byte = pin - 1, PLL = 0x14 + link (ATOM COMBOPHY_PLL0 + link, the
// same rule as Garnet's pll_id_for_index and RX4Darwin's ModeSet), DIG = link, connector / encoder object = the low bytes. kRouteD holds exactly
// the constants above: with it every command and register step is bit for bit what it was (tests/hp2/hdmi_route_test.cpp).
struct Route {
    uint8_t phy, hpdSel, hpdByte, dig, pll, connObj, encObj, crtc, ddcLine;
    uint16_t encObjFull, connObjFull;      // the AtomBIOS object ids (ModeSet::Target)
    uint32_t symclkEnable, symclkFeValue, feCntl, clockPattern, hdmiControl, beCntl, beFeBit, feClkCntl, feEnCntl, streamMapper, linkValue, fifoCtrl0, beEnCntl;
    const char *name;
    // (issue #15) the DIG / link instance the REGISTER writes use, when it differs from the firmware's `dig` / `phy`: route B on the Sapphire RX 9060 XT
    // writes the driver-side instance 0 (DIG0 / link 0 / SYMCLKA), which the port exchange turns into the hardware's instance 1, while the firmware
    // commands name the hardware's PHY B / DIGB / PLL1. 0xff = the same as `dig` (routes C and D, bit for bit as before).
    uint8_t regDig = 0xffu;
};
constexpr uint8_t reg_dig(const Route &r) { return r.regDig == 0xffu ? r.dig : r.regDig; }
constexpr Route kRouteD = { kPhy, kHpdSel, (uint8_t)kHpdByte, kDig, kPll, kConnObj, kEncObj, kCrtc, 3u, 0x2220u, 0x340cu,
    N48D2_SYMCLKD_CLOCK_ENABLE, N48D2_SYMCLKD_FE_VALUE, N48D2_DIG3_FE_CNTL, N48D2_DIG3_CLOCK_PATTERN, N48D2_DIG3_HDMI_CONTROL, N48D2_DIG3_BE_CNTL, N48D2_BE_FE3_BIT,
    N48D2_DIG3_FE_CLK_CNTL, N48D2_DIG3_FE_EN_CNTL, N48D2_DIG3_STREAM_MAPPER, N48D2_LINK_UNIPHY_D, N48D2_DIG3_FIFO_CTRL0, N48D2_DIG3_BE_EN_CNTL, "UNIPHY_D / DIG3 / DDC3" };
constexpr Route kRouteC = { 2u, 3u, 2u, 2u, 0x16u, 0x0Cu, 0x20u, kCrtc, 2u, 0x2120u, 0x330cu,
    N48D2_SYMCLKC_CLOCK_ENABLE, N48D2_SYMCLKC_FE_VALUE, N48D2_DIG2_FE_CNTL, N48D2_DIG2_CLOCK_PATTERN, N48D2_DIG2_HDMI_CONTROL, N48D2_DIG2_BE_CNTL, N48D2_BE_FE2_BIT,
    N48D2_DIG2_FE_CLK_CNTL, N48D2_DIG2_FE_EN_CNTL, N48D2_DIG2_STREAM_MAPPER, N48D2_LINK_UNIPHY_C, N48D2_DIG2_FIFO_CTRL0, N48D2_DIG2_BE_EN_CNTL, "UNIPHY_C / DIG2 / DDC2" };
// (issue #15) route B: the HDMI connector on PHY B of the Sapphire RX 9060 XT (AtomBIOS connector 1: conn 0x320c, enc 0x221e, ddc 1, hpd 2), driven by
// instance 1 through the port exchange (1 <-> 0 on port 0). Firmware fields = the hardware's (phy 1, DIGB, PLL 0x15, encoder object byte 0x1E, as the
// proven templates 16 / 18 / 20 of navi48_dmubcmd.h); register fields = the driver-side instance 0 (navi48_disp2.h n48d1b_build_connect).
// hpdByte 0: the engine reads DC_GPIO_HPD_Y through the exchange, which swaps bytes 1 <-> 0 (n48port::value): the hardware's pin 2 (byte 1) is the
// driver-side byte 0; hpdSel 2 goes to the firmware untranslated (the hardware's pin, as template 18).
constexpr Route kRouteB = { 1u, 2u, 0u, 1u, 0x15u, 0x0Cu, 0x1Eu, kCrtc, 1u, 0x221eu, 0x320cu,
    N48D2_SYMCLKA_CLOCK_ENABLE, (N48D2_LINK_UNIPHY_A << 8) | N48D2_SYMCLK_FE_EN_MASK, N48D2_DIG0_FE_CNTL, N48D2_DIG0_CLOCK_PATTERN, N48D2_DIG0_HDMI_CONTROL,
    N48D2_DIG0_BE_CNTL, N48D2_BE_FE0_BIT, N48D2_DIG0_FE_CLK_CNTL, N48D2_DIG0_FE_EN_CNTL, N48D2_DIG0_STREAM_MAPPER, N48D2_LINK_UNIPHY_A, N48D2_DIG0_FIFO_CTRL0,
    N48D2_DIG0_BE_EN_CNTL, "UNIPHY_B / DIG0 (exchanged) / DDC1", 0u };
constexpr bool route_b_ok(const Route &r) {
    return r.phy == 1u && r.dig == 1u && r.pll == 0x15u && r.hpdSel == 2u && r.hpdByte == 0u && r.ddcLine == 1u && r.crtc == 1u && reg_dig(r) == 0u &&
           r.linkValue == 0u && r.beFeBit == (0x100u << reg_dig(r)) && r.symclkFeValue == N48D2_SYMCLK_FE_EN_MASK &&
           (r.encObjFull & 0xffu) == r.encObj && (r.connObjFull & 0xffu) == r.connObj;
}
static_assert(route_b_ok(kRouteB), "HDMI route B");
constexpr bool route_ok(const Route &r) {
    return r.phy < 4u && r.dig == r.phy && r.hpdSel == r.hpdByte + 1u && r.pll == 0x14u + r.phy && r.crtc == 1u && (r.ddcLine == 2u || r.ddcLine == 3u) &&
           (r.encObjFull & 0xffu) == r.encObj && (r.connObjFull & 0xffu) == r.connObj && r.linkValue == r.phy && r.beFeBit == (0x100u << r.dig) &&
           r.symclkFeValue == (((uint32_t)r.phy << 8) | N48D2_SYMCLK_FE_EN_MASK);
}
static_assert(route_ok(kRouteD) && route_ok(kRouteC) && kRouteD.pll == kPll && kRouteD.dig == kDig && kRouteD.hpdSel == kHpdSel && kRouteC.pll == 0x16u && kRouteC.hpdByte == 2u, "HDMI routes");

constexpr bool hpd_high(uint32_t hpdY, const Route &r = kRouteD) { return hpdY != 0xffffffffu && ((hpdY >> (8u * r.hpdByte)) & 1u) != 0u; }

// The watcher's HDMI line. allowed: the switch; slotFree: the slot exists and carries no DisplayPort link; live: HDMI is the slot's back end now.
enum class Act : uint32_t { None = 0, Up = 1, Down = 2 };
struct State { uint32_t high, low, backoff; };
constexpr Act tick(State &s, bool allowed, bool slotFree, bool live, bool sense) {
    if (live) {
        s.high = 0u; s.backoff = 0u;
        s.low = sense ? 0u : s.low + 1u;
        if (s.low >= kLowTicks) { s.low = 0u; return Act::Down; }
        return Act::None;
    }
    s.low = 0u;
    s.high = (allowed && slotFree && sense) ? (s.high < 1000u ? s.high + 1u : s.high) : 0u;
    if (s.backoff) { --s.backoff; return Act::None; }
    return s.high >= kHighTicks ? Act::Up : Act::None;
}
// What the watcher does with the engine's answer to an Up: busy = ask again; failed = back off (the line must show "sink" again for kHighTicks).
constexpr void up_result(State &s, bool done, bool busy) {
    if (done || busy) { if (done) s.high = 0u; return; }
    s.high = 0u; s.backoff = kBackoffTicks;
}
// The slot's raster can be carried in stage H1: the base mode, at most single-link DVI.
constexpr bool raster_ok(uint32_t rateMode, uint32_t pixKhz) { return rateMode == 1u && pixKhz != 0u && pixKhz <= kMaxDviKhz; }

// One register step of the back end (absolute dword addresses, the same as the `disp2` lists use).
struct Step { uint32_t abs, mask, val; const char *what; };
// `disp2 connect` of instance 2 (n48d2_build_connect2, Linux's TMDS-DVI order) with OTG1 as DIG3's source. The two FIFO reset waits are done by the engine (kWait*).
constexpr uint32_t kConnectSteps = 20u;
inline void connect_steps(Step s[kConnectSteps], const Route &r = kRouteD, uint8_t digMode = kDviMode) {
    const uint32_t feMode = (digMode == kHdmiMode) ? (uint32_t)kHdmiMode : (uint32_t)N48D2_DVI_MODE;
    const Step t[kConnectSteps] = {
        { r.symclkEnable, N48D2_SYMCLK_FE_MASK, r.symclkFeValue, "dccg401_enable_symclk_se" },
        { r.feCntl, N48D2_DIG_SOURCE_SELECT_MASK, N48D2_OTG1_INST, "enc1_dig_connect_to_otg (OTG1)" },
        { N48D2_OTG1_CONTROL, N48D2_OTG_OUT_MUX_MASK, 0u, "optc401_set_out_mux" },
        { r.feCntl, N48D2_DIG_STEREOSYNC_SEL_MASK, N48D2_OTG1_INST << 4, "enc1_setup_stereo_sync" },
        { r.feCntl, N48D2_DIG_STEREOSYNC_GATE_MASK, N48D2_DIG_STEREOSYNC_GATE_MASK, "enc1_setup_stereo_sync" },
        { r.clockPattern, N48D2_DIG_CLOCK_PATTERN_MASK, 0x1Fu, "enc401_stream_encoder_dvi_set_stream_attribute" },
        { r.hdmiControl, N48D2_TMDS_PIXEL_ENCODING_MASK, 0u, "enc401_stream_encoder_set_stream_attribute_helper" },
        { r.hdmiControl, N48D2_TMDS_COLOR_FORMAT_MASK, 0u, "enc401_stream_encoder_set_stream_attribute_helper" },
        { r.beCntl, r.beFeBit, r.beFeBit, "dcn10_link_encoder_connect_dig_be_to_fe" },
        { r.feClkCntl, N48D2_DIG_FE_MODE_MASK, feMode, "enc401_stream_encoder_enable" },
        { r.feClkCntl, N48D2_DIG_FE_CLK_EN_MASK, N48D2_DIG_FE_CLK_EN_MASK, "enc401_stream_encoder_enable" },
        { r.feEnCntl, N48D2_DIG_FE_ENABLE_MASK, 1u, "enc401_stream_encoder_enable" },
        { r.streamMapper, N48D2_MAPPER_LINK_MASK, r.linkValue, "enc401_stream_encoder_map_to_link" },
        { r.fifoCtrl0, N48D2_FIFO_PIX_PER_CYCLE_MASK, 0u, "enc401_set_dig_input_mode" },
        { r.fifoCtrl0, N48D2_FIFO_READ_START_MASK, 7u << 2, "enc35_enable_fifo" },
        { r.feClkCntl, N48D2_DIG_FE_CLK_EN_MASK, N48D2_DIG_FE_CLK_EN_MASK, "enc35_enable_fifo" },
        { r.feEnCntl, N48D2_DIG_FE_ENABLE_MASK, 1u, "enc35_enable_fifo" },
        { r.fifoCtrl0, N48D2_FIFO_RESET_MASK, N48D2_FIFO_RESET_MASK, "enc35_reset_fifo (wait done 1 follows)" },
        { r.fifoCtrl0, N48D2_FIFO_RESET_MASK, 0u, "enc35_reset_fifo (wait done 0 follows)" },
        { r.fifoCtrl0, N48D2_FIFO_ENABLE_MASK, 1u, "enc35_enable_fifo" },
    };
    for (uint32_t i = 0; i < kConnectSteps; ++i) s[i] = t[i];
}
constexpr uint32_t kResetSetStep = 17u, kResetClearStep = 18u;      // after these the engine waits for FIFO_RESET_DONE = 1, then = 0
// The DIG3 part of `disp2 off` (n48d2_build_off2): every write is an update to the off value, so it is safe from any partial state and may be repeated.
constexpr uint32_t kOffSteps = 9u;
inline void off_steps(Step s[kOffSteps], const Route &r = kRouteD) {
    const Step t[kOffSteps] = {
        { r.fifoCtrl0, N48D2_FIFO_ENABLE_MASK, 0u, "enc35_disable_fifo" },
        { r.feEnCntl, N48D2_DIG_FE_ENABLE_MASK, 0u, "enc35_disable_fifo" },
        { r.feClkCntl, N48D2_DIG_FE_CLK_EN_MASK, 0u, "enc35_disable_fifo" },
        { r.fifoCtrl0, N48D2_FIFO_PIX_PER_CYCLE_MASK, 0u, "enc401_set_dig_input_mode" },
        { r.feEnCntl, N48D2_DIG_FE_ENABLE_MASK, 0u, "enc401_stream_encoder_enable" },
        { r.feClkCntl, N48D2_DIG_FE_CLK_EN_MASK, 0u, "enc401_stream_encoder_enable" },
        { r.beCntl, r.beFeBit, 0u, "dcn10_link_encoder_connect_dig_be_to_fe" },
        { r.symclkEnable, N48D2_SYMCLK_FE_MASK, 0u, "dccg401_disable_symclk_se" },
        { r.streamMapper, N48D2_MAPPER_LINK_MASK, 0u, "enc401_stream_encoder_map_to_link" },
    };
    for (uint32_t i = 0; i < kOffSteps; ++i) s[i] = t[i];
}
// Nobody else drives the HDMI connector: DIG3's back end and front end are off (the boot HDMI stage on pipe 2 is not in this boot).
constexpr bool hdmi_free(uint32_t beEn, uint32_t feEn) { return beEn != 0xffffffffu && feEn != 0xffffffffu && (beEn & N48D2_BE_ENABLE_MASK) == 0u && (feEn & N48D2_DIG_FE_ENABLE_MASK) == 0u; }
// hp4 (968): the first picture of a display that went online. WindowServer draws the new display once at its reconfigure, BEFORE the kernel's surface table
// knows that display's surfaces, so the Metal bundle drops that frame; a static desktop is then not drawn again until something on it changes (967's card trial:
// adoption 15:35:00, the menu bar clock at 15:36:00 gave the first mapped frame, ~60 s of colour bars). If the slot's scanout is still not acquired kKickTicks
// watcher ticks after the display went online, the generation moves once more (still online, nothing else changes): macOS reconfigures and draws it again.
constexpr uint32_t kKickTicks = 6u;      // 3 s: the table has learnt the display's surfaces from WindowServer's first transactions by then
struct Kick { uint32_t ticks; };
constexpr void kick_arm(Kick &k) { k.ticks = kKickTicks; }
// One watcher tick. acquired: the slot's scanout is bound (a frame of the display reached it). online: macOS has the display. true = move the generation now.
constexpr bool kick_tick(Kick &k, bool acquired, bool online) {
    if (!k.ticks) return false;
    if (acquired || !online) { k.ticks = 0u; return false; }
    return --k.ticks == 0u;
}
// hp5: the watcher's request for a VCN bracket's display lock. busyVcn: an op of the last tick answered "busy" (reason 2) while a VCN bracket held the
// lock. The request is held kHoldTicks (3 s) after the last such refusal, so the op that asks again gets the lock before a new bracket can take it; one
// request lasts at most kYieldTicks (10 s), then kYieldTicks of pause (a bracket that never yields cannot keep the video off for good).
constexpr uint32_t kHoldTicks = 6u, kYieldTicks = 20u;
struct Yield { uint32_t ticks, run, pause; };
constexpr bool yield_tick(Yield &y, bool busyVcn) {
    if (y.pause) { --y.pause; return false; }
    if (busyVcn) y.ticks = kHoldTicks;
    if (!y.ticks) { y.run = 0u; return false; }
    --y.ticks;
    if (++y.run >= kYieldTicks) { y.run = 0u; y.ticks = 0u; y.pause = kYieldTicks; return false; }
    return true;
}
}   // namespace n48dp2h
#endif
