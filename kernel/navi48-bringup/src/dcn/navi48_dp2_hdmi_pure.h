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
constexpr uint8_t kPhy = 3u, kHpdSel = 4u, kConnObj = 0x0Cu, kDig = 3u, kPll = 0x17u, kEncObj = 0x20u, kCrtc = 1u, kDviMode = 2u, kLanes = 4u;
constexpr uint8_t kActDisable = 0u, kActEnable = 1u, kActStreamSetup = 0x0Fu;
constexpr uint32_t kMaxDviKhz = 165000u;            // single-link TMDS without HDMI 2.0 scrambling, DVI signalling (stage H1)
// 966: the adoption's timing rules (n48dp2r::base_ok / build_modes_base) take a DisplayPort link rate; the HDMI row has none (965's card trial: "lists no timing
// of the plane's size", gLinkKhz 0). This is the link rate whose four-lane 24-bpp capacity (n48dp2r::link_max_khz) is exactly the DVI limit above.
constexpr uint32_t kAdoptLinkKhz = 123750u;
constexpr uint32_t kHighTicks = 3u, kLowTicks = 2u, kBackoffTicks = 10u;

constexpr bool hpd_high(uint32_t hpdY) { return hpdY != 0xffffffffu && ((hpdY >> (8u * kHpdByte)) & 1u) != 0u; }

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
inline void connect_steps(Step s[kConnectSteps]) {
    const Step t[kConnectSteps] = {
        { N48D2_SYMCLKD_CLOCK_ENABLE, N48D2_SYMCLK_FE_MASK, N48D2_SYMCLKD_FE_VALUE, "dccg401_enable_symclk_se" },
        { N48D2_DIG3_FE_CNTL, N48D2_DIG_SOURCE_SELECT_MASK, N48D2_OTG1_INST, "enc1_dig_connect_to_otg (OTG1)" },
        { N48D2_OTG1_CONTROL, N48D2_OTG_OUT_MUX_MASK, 0u, "optc401_set_out_mux" },
        { N48D2_DIG3_FE_CNTL, N48D2_DIG_STEREOSYNC_SEL_MASK, N48D2_OTG1_INST << 4, "enc1_setup_stereo_sync" },
        { N48D2_DIG3_FE_CNTL, N48D2_DIG_STEREOSYNC_GATE_MASK, N48D2_DIG_STEREOSYNC_GATE_MASK, "enc1_setup_stereo_sync" },
        { N48D2_DIG3_CLOCK_PATTERN, N48D2_DIG_CLOCK_PATTERN_MASK, 0x1Fu, "enc401_stream_encoder_dvi_set_stream_attribute" },
        { N48D2_DIG3_HDMI_CONTROL, N48D2_TMDS_PIXEL_ENCODING_MASK, 0u, "enc401_stream_encoder_set_stream_attribute_helper" },
        { N48D2_DIG3_HDMI_CONTROL, N48D2_TMDS_COLOR_FORMAT_MASK, 0u, "enc401_stream_encoder_set_stream_attribute_helper" },
        { N48D2_DIG3_BE_CNTL, N48D2_BE_FE3_BIT, N48D2_BE_FE3_BIT, "dcn10_link_encoder_connect_dig_be_to_fe" },
        { N48D2_DIG3_FE_CLK_CNTL, N48D2_DIG_FE_MODE_MASK, N48D2_DVI_MODE, "enc401_stream_encoder_enable" },
        { N48D2_DIG3_FE_CLK_CNTL, N48D2_DIG_FE_CLK_EN_MASK, N48D2_DIG_FE_CLK_EN_MASK, "enc401_stream_encoder_enable" },
        { N48D2_DIG3_FE_EN_CNTL, N48D2_DIG_FE_ENABLE_MASK, 1u, "enc401_stream_encoder_enable" },
        { N48D2_DIG3_STREAM_MAPPER, N48D2_MAPPER_LINK_MASK, N48D2_LINK_UNIPHY_D, "enc401_stream_encoder_map_to_link" },
        { N48D2_DIG3_FIFO_CTRL0, N48D2_FIFO_PIX_PER_CYCLE_MASK, 0u, "enc401_set_dig_input_mode" },
        { N48D2_DIG3_FIFO_CTRL0, N48D2_FIFO_READ_START_MASK, 7u << 2, "enc35_enable_fifo" },
        { N48D2_DIG3_FE_CLK_CNTL, N48D2_DIG_FE_CLK_EN_MASK, N48D2_DIG_FE_CLK_EN_MASK, "enc35_enable_fifo" },
        { N48D2_DIG3_FE_EN_CNTL, N48D2_DIG_FE_ENABLE_MASK, 1u, "enc35_enable_fifo" },
        { N48D2_DIG3_FIFO_CTRL0, N48D2_FIFO_RESET_MASK, N48D2_FIFO_RESET_MASK, "enc35_reset_fifo (wait done 1 follows)" },
        { N48D2_DIG3_FIFO_CTRL0, N48D2_FIFO_RESET_MASK, 0u, "enc35_reset_fifo (wait done 0 follows)" },
        { N48D2_DIG3_FIFO_CTRL0, N48D2_FIFO_ENABLE_MASK, 1u, "enc35_enable_fifo" },
    };
    for (uint32_t i = 0; i < kConnectSteps; ++i) s[i] = t[i];
}
constexpr uint32_t kResetSetStep = 17u, kResetClearStep = 18u;      // after these the engine waits for FIFO_RESET_DONE = 1, then = 0
// The DIG3 part of `disp2 off` (n48d2_build_off2): every write is an update to the off value, so it is safe from any partial state and may be repeated.
constexpr uint32_t kOffSteps = 9u;
inline void off_steps(Step s[kOffSteps]) {
    const Step t[kOffSteps] = {
        { N48D2_DIG3_FIFO_CTRL0, N48D2_FIFO_ENABLE_MASK, 0u, "enc35_disable_fifo" },
        { N48D2_DIG3_FE_EN_CNTL, N48D2_DIG_FE_ENABLE_MASK, 0u, "enc35_disable_fifo" },
        { N48D2_DIG3_FE_CLK_CNTL, N48D2_DIG_FE_CLK_EN_MASK, 0u, "enc35_disable_fifo" },
        { N48D2_DIG3_FIFO_CTRL0, N48D2_FIFO_PIX_PER_CYCLE_MASK, 0u, "enc401_set_dig_input_mode" },
        { N48D2_DIG3_FE_EN_CNTL, N48D2_DIG_FE_ENABLE_MASK, 0u, "enc401_stream_encoder_enable" },
        { N48D2_DIG3_FE_CLK_CNTL, N48D2_DIG_FE_CLK_EN_MASK, 0u, "enc401_stream_encoder_enable" },
        { N48D2_DIG3_BE_CNTL, N48D2_BE_FE3_BIT, 0u, "dcn10_link_encoder_connect_dig_be_to_fe" },
        { N48D2_SYMCLKD_CLOCK_ENABLE, N48D2_SYMCLK_FE_MASK, 0u, "dccg401_disable_symclk_se" },
        { N48D2_DIG3_STREAM_MAPPER, N48D2_MAPPER_LINK_MASK, 0u, "enc401_stream_encoder_map_to_link" },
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
