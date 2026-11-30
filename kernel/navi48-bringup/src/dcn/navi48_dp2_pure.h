// roadmap-4k160 844 (C3, M-A): the pure half of the second DisplayPort link (Navi48Dp2ABI.h). No I/O.
// Sequence sources: Linux dccg401_set_dp_dto / dccg401_enable_symclk_se, dcn401_enable_stream, dcn10_link_encoder (connect_dig_be_to_fe,
// enable_dp_output), enc401_stream_encoder_enable / dp_unblank, link_dp_training_8b_10b; register image of a firmware-lit DP SST encoder
// measured on this card (c0/obs/A-134557: 26 registers differ between the lit and an idle instance).
#ifndef N48_DP2_PURE_H
#define N48_DP2_PURE_H
#include <stdint.h>
#include "../Navi48Dp2ABI.h"
namespace n48dp2 {
constexpr uint32_t kConnector = 2u;                  // the REAL connector of the second link (PHY C, DIG2, AUX2, HPD2, DDC pad 3)
constexpr uint32_t kEncDelta = 0x124u * (kConnector - 1u), kAuxDelta = 0x1cu * (kConnector - 1u);   // from the instance-1 offsets every engine uses
constexpr uint32_t kOtg = 1u;                        // pipe 1 (the `disp2` monitor-A instance: OTG1 / ODM1 / OPP1 / DPG1)
// ---- segment 2 offsets (instance-1 names + kEncDelta) ----
constexpr uint32_t E(uint32_t off1) { return off1 + kEncDelta; }
constexpr uint32_t kFeCntl = E(0x21b7), kFeClk = E(0x21b8), kFeEn = E(0x21b9), kFifo0 = E(0x21bf), kBeClk = E(0x21df), kBeCntl = E(0x21e0), kBeEn = E(0x21e1);
constexpr uint32_t kLinkCntl = E(0x2242), kPixelFormat = E(0x2243), kMsaColorimetry = E(0x2244), kConfig = E(0x2245), kVidStream = E(0x2246),
                   kSteerFifo = E(0x2247), kMsaMisc = E(0x2248), kDphyInternal = E(0x2249), kVidTiming = E(0x224a), kVidN = E(0x224b), kVidM = E(0x224c),
                   kFraming = E(0x224d), kDphyCntl = E(0x2251), kPatternSel = E(0x2252), kPrbs = E(0x2257), kScram = E(0x2258),
                   kPixelFormatDb = E(0x2261), kMsa1 = E(0x2286), kMsa2 = E(0x2287), kMsa3 = E(0x2288), kMsa4 = E(0x2289), kSteerFifoCntl = E(0x228c);
constexpr uint32_t kMapper = 0x1f0du + kConnector;   // DIG2_STREAM_MAPPER_CONTROL
constexpr uint32_t kHpdStatus = 0x175au + 8u * kConnector, kAuxControl = 0x16b2u + 0x1cu * kConnector;
constexpr uint32_t kDdcMask = 0x28d0u + 4u * kConnector, kAuxCtrl5 = 0x291du, kPadI2cBit = 1u << (12u + kConnector), kPadAuxMode = 0x10000u;
constexpr uint32_t kOtgControl = 0x1b43u + 0x80u * kOtg, kOtgFrame = 0x1b4du + 0x80u * kOtg;
// ---- 866: the connector is a RUN-TIME value (the second display's cable may be moved to another DisplayPort connector while the system runs).
// Everything above that depends on the connector exists once more as a field of Regs, computed for a connector number by regs(); the constants
// above stay as regs(kConnector) (the host test pins both). The engine addresses the card through the register accessors that exchange connector 1
// with the main display's connector (amd/n48_portswap_pure.h), so the number it must use is the VIRTUAL one (virt_of); the firmware commands and
// the log carry the REAL one.
struct Regs {
    uint32_t conn;       // the (virtual) connector these are for: also the VALUE of every field that names an instance (mapper, FE select, hot-plug select, SYMCLK source)
    uint32_t kAuxDelta;
    uint32_t kFeCntl, kFeClk, kFeEn, kFifo0, kBeClk, kBeCntl, kBeEn;
    uint32_t kLinkCntl, kPixelFormat, kMsaColorimetry, kConfig, kVidStream, kSteerFifo, kMsaMisc, kDphyInternal, kVidTiming, kVidN, kVidM,
             kFraming, kDphyCntl, kPatternSel, kPrbs, kScram, kPixelFormatDb, kMsa1, kMsa2, kMsa3, kMsa4, kSteerFifoCntl;
    uint32_t kMapper, kHpdStatus, kAuxControl, kDdcMask, kPadI2cBit, kSymclk;
};
constexpr Regs regs(uint32_t c) {
    const uint32_t e = 0x124u * c - 0x124u;      // from the instance-1 offsets (wraps for connector 0: every sum below is an offset well above 0x124)
    return Regs{ c, 0x1cu * c - 0x1cu,
        0x21b7u + e, 0x21b8u + e, 0x21b9u + e, 0x21bfu + e, 0x21dfu + e, 0x21e0u + e, 0x21e1u + e,
        0x2242u + e, 0x2243u + e, 0x2244u + e, 0x2245u + e, 0x2246u + e, 0x2247u + e, 0x2248u + e, 0x2249u + e, 0x224au + e, 0x224bu + e, 0x224cu + e,
        0x224du + e, 0x2251u + e, 0x2252u + e, 0x2257u + e, 0x2258u + e, 0x2261u + e, 0x2286u + e, 0x2287u + e, 0x2288u + e, 0x2289u + e, 0x228cu + e,
        0x1f0du + c, 0x175au + 8u * c, 0x16b2u + 0x1cu * c, 0x28d0u + 4u * c, 1u << (12u + c), 0xa0u + c };
}
constexpr uint32_t kAuxHpdSelMask = 0x00700000u, kAuxEngineBits = 0x101u;                  // 867: DP_AUXn_AUX_CONTROL: AUX_HPD_SEL (22:20); AUX_EN | AUX_LS_READ_EN as both lit links read
constexpr uint32_t kDpConnectors = 3u;                                                   // connectors 0..2 are DisplayPort (3 is HDMI)
constexpr uint32_t main_real(bool exchangeOn, uint32_t exchangePort) { return exchangeOn ? exchangePort : 1u; }
constexpr uint32_t virt_of(uint32_t real, bool exchangeOn, uint32_t exchangePort) { return !exchangeOn ? real : real == exchangePort ? 1u : real == 1u ? exchangePort : real; }
constexpr bool conn_ok(uint32_t real, bool exchangeOn, uint32_t exchangePort) { return real < kDpConnectors && real != main_real(exchangeOn, exchangePort); }
// ---- DCCG offsets: segment 1, except DCCG_GATE_DISABLE_CNTL3, which lives in SEGMENT 2 (0.0.854: 853 wrote it at segment 1 + 0x5a, an unnamed
// address that kept nothing; the mode-switch profiles and the capture list both have it at segment 2 + 0x5a = 0x351a) ----
constexpr uint32_t kGate3Seg2 = 0x5au, kDtbclkP = 0x68u, kGate5 = 0x69u, kRateDiv = 0x6fu, kDto0Modulo = 0x82u,
                   kRateCntl = 0x80u + 4u * kOtg, kDtoPhase = 0x81u + 4u * kOtg, kDtoModulo = 0x82u + 4u * kOtg, kSymclk = 0xa0u + kConnector;
constexpr uint32_t kGate3Bits = 0x400u | 0x800u | 0x400000u | 0x800000u;      // SYMCLK32 ROOT_SE1 / SE1 / ROOT_LE1 / LE1 gate disables (Linux sets all four)
constexpr uint32_t kGate5Bit = 0x2u;                                          // DTBCLK_P1_GATE_DISABLE
constexpr uint32_t kDtbclkP1SrcMask = 0x18u, kDtbclkP1En = 0x20u, kDpDto1IntMask = 0x3c0u;
constexpr uint32_t kRateDtoEnable = 0x10u, kRateDtoStatus = 0x80u, kRateSrcSel = 0x1000u;
constexpr uint32_t kSymclkRootEnable = 1u;       // SYMCLKC_CLOCK_ENABLE bit 0 (the lit links read 0x111 / 0x311; the idle link C reads 0x210)

// ---- the mode: CEA VIC 16, the one `disp2 timing` programs on OTG1 ----
constexpr uint32_t kPixelKhz = 148500u, kHTotal = 2200u, kVTotal = 1125u, kHActive = 1920u, kVActive = 1080u,
                   kHSync = 44u, kHBack = 148u, kVSync = 5u, kVBack = 36u;     // both sync pulses positive
constexpr uint32_t kMsa1Value = (kHTotal << 16) | kVTotal;
constexpr uint32_t kMsa2Value = ((kHSync + kHBack) << 16) | (kVSync + kVBack);  // HSTART / VSTART
constexpr uint32_t kMsa3Value = (kHSync << 16) | kVSync;                        // polarity bits 31 / 15 clear = positive
constexpr uint32_t kMsa4Value = (kHActive << 16) | kVActive;
constexpr uint32_t kPixelFormat8 = 0x100u;           // RGB, 8 bits per component (the firmware's 4K stream reads 0x200 = 10 bpc)
constexpr uint32_t kMisc0Rgb8 = 0x20u << 24;         // MSA MISC0: RGB, 8 bpc, asynchronous clock (the 4K stream: 0x40 = 10 bpc)
constexpr uint32_t vid_m(uint32_t pixel_khz, uint32_t link_khz) { return link_khz ? (uint32_t)((0x8000ull * pixel_khz) / link_khz) : 0u; }

// ---- sink capabilities (DPCD 0x000..0x00f, or the extended block at 0x2200 when 0x00e bit 7 is set) ----
struct Caps { uint32_t rev, rate, lanes, cr_us, eq_us; bool enhanced, tps3, tps4, downspread, extended; };
constexpr Caps decode(const uint8_t *d) {
    Caps c{};
    c.rev = d[0]; c.rate = d[1]; c.lanes = d[2] & 0x1fu; c.enhanced = (d[2] & 0x80u) != 0; c.tps3 = (d[2] & 0x40u) != 0;
    c.downspread = (d[3] & 1u) != 0; c.tps4 = (d[3] & 0x80u) != 0; c.extended = (d[0x0e] & 0x80u) != 0;
    const uint32_t n = d[0x0e] & 0x7fu;
    c.eq_us = n ? 4000u * n : 400u;
    c.cr_us = (c.rev >= 0x14u || !n) ? 100u : 4000u * n;        // DP 1.4: clock recovery always 100 us
    return c;
}
struct Plan { bool ok; uint32_t link_khz, bw, eq_pattern, lane_count_set, downspread_ctrl; };
// HBR2 x 4 lanes only for now (the firmware command builders know 540000 and 810000; 1080p60 needs 3.6 Gbit/s, HBR2 x 4 carries 17.3).
constexpr Plan plan(const Caps &c) {
    Plan p{};
    if (c.rev < 0x11u || c.rev == 0xffu || c.rate < 0x14u || c.rate == 0xffu || c.lanes != 4u) return p;
    if (!c.tps4 && !c.tps3) return p;                             // HBR2 needs TPS3 at least
    if (c.cr_us < 100u || c.cr_us > 64000u || c.eq_us < 400u || c.eq_us > 64000u) return p;
    p.ok = true; p.link_khz = 540000u; p.bw = 0x14u; p.eq_pattern = c.tps4 ? 4u : 3u;
    p.lane_count_set = 4u | (c.enhanced ? 0x80u : 0u); p.downspread_ctrl = c.downspread ? 0x10u : 0u;
    return p;
}
constexpr uint32_t pattern_sel(unsigned tps) { return tps == 1u ? 0u : tps == 3u ? 2u : tps == 4u ? 3u : 0xffffffffu; }   // DPHY_TRAINING_PATTERN_SEL

// The second link needs the 4K monitor's connector exchange NOT to involve this connector (then instance 2 addresses are the real ones).
constexpr bool layout_ok(bool exchangeOn, uint32_t exchangePort) { return exchangeOn ? exchangePort != kConnector : true; }

// regs[] of the report, read (raw view = driver view for these) at the end of every op: absolute = seg + offset
struct RR { uint8_t seg; uint32_t off; };
constexpr RR kReportRegs[24] = {
    {2, kHpdStatus}, {2, kAuxControl}, {2, kDdcMask}, {2, kAuxCtrl5}, {1, kRateCntl}, {1, kDtoPhase}, {1, kDtoModulo}, {1, kDtbclkP},
    {1, kSymclk}, {2, kMapper}, {2, kFeCntl}, {2, kFeClk}, {2, kFeEn}, {2, kBeCntl}, {2, kBeClk}, {2, kBeEn},
    {2, kLinkCntl}, {2, kVidStream}, {2, kVidM}, {2, kFifo0}, {2, kOtgControl}, {2, kOtgFrame}, {2, kPatternSel}, {2, kSteerFifo} };
}   // namespace n48dp2
#endif
