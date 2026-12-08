#pragma once
#include <stdint.h>
#include <stddef.h>
// HDR stage 2 (kernel 0.0.994 / RDNA4FB 0.0.28): whether macOS wants HDR on the main DisplayPort monitor, and the HDR Static
// Metadata SDP to send for it. RDNA4FB owns the answer (macOS selected an HDR10 twin mode; the packet is built from the monitor's
// own EDID); the bring-up kext owns the link and sends / stops the packet (dcn41_dp_hdr.c) from its DP-want tick, never during a
// rate transition. Private kernel call, read only, like N48_DP_WANT_FUNCTION. The same file is copied into RDNA4FB's source.
// Pure; host-tested (hdr/tests/dphdr_abi_test.cpp).
#define N48_DP_HDR_FUNCTION "Navi48MainHdrV1"
namespace n48dphdr {
constexpr size_t SdpBytes = 36;
struct State {
 uint32_t version = 1, size = sizeof(State);
 uint32_t wanted = 0;      // 1 = macOS selected an HDR10 mode and the HDR signal switch is on
 uint32_t changes = 0;     // a new number = a new request (or new metadata)
 uint8_t  sdp[SdpBytes] = {};   // header 00 87 1D 4C + payload (01 1A + the 26 CTA-861.3 bytes), valid when wanted
 uint32_t flags = 0;      // 0.0.29 / 0.0.995: bit 0 = also send the VSC SDP with BT.2020 RGB colorimetry (the sink sets DPCD 0x2210 bit 3)
 uint64_t changedAtNs = 0;
};
constexpr uint32_t FlagVsc = 1u;
constexpr uint32_t Flag10Bit = 2u;   // 0.0.30 / 0.0.996: advertise ARGB2101010 for the DP desktop (the 10-bit scanout path)
static_assert(sizeof(State) == 64, "private HDR ABI");
inline bool sdp_ok(const uint8_t *s) {
 // DP SDP header (Linux fill_hdr_info_packet, SIGNAL_TYPE_DISPLAY_PORT), InfoFrame version 1 / length 26, EOTF 2 (SMPTE ST 2084),
 // static metadata descriptor 0, and nothing after the 28 bytes.
 if (s[0] != 0x00 || s[1] != 0x87 || s[2] != 0x1D || s[3] != 0x4C || s[4] != 0x01 || s[5] != 0x1A || s[6] != 0x02 || s[7] != 0x00) return false;
 for (size_t i = 32; i < SdpBytes; ++i) if (s[i]) return false;
 return true;
}
inline bool valid(const State &s) {
 return s.version == 1 && s.size == sizeof(State) && !(s.flags & ~(FlagVsc | Flag10Bit)) && s.wanted <= 1 && (!s.wanted || sdp_ok(s.sdp));
}
// ---- the packet, from the monitor's EDID ----------------------------------------------------------------------------------
struct Meta {
 uint16_t primary[3][2];   // CTA-861.3 order (SMPTE ST 2086 as in HEVC SEI): green, blue, red; units 0.00002
 uint16_t white[2];
 uint16_t maxLum;          // cd/m2
 uint16_t minLum;          // 0.0001 cd/m2
 uint16_t maxCll, maxFall; // cd/m2
};
// EDID 1.3/1.4 chromaticity (bytes 25..34, 10-bit binary fractions) -> 0.00002 units.
inline uint16_t chroma(uint32_t v10) { return static_cast<uint16_t>((v10 * 50000u + 512u) / 1024u); }
// `maxNits` / `avgNits` from the CTA HDR static metadata block (rdna4hdr::max_nits), `minCv` its coded minimum (0 = not given).
inline bool meta_from_edid(const uint8_t *e, uint32_t maxNits, uint32_t avgNits, uint8_t minCv, Meta *m) {
 if (!e || !m || e[0] != 0x00 || e[1] != 0xff || e[7] != 0x00) return false;
 const uint8_t lo1 = e[25], lo2 = e[26];
 const uint32_t rx = (uint32_t(e[27]) << 2) | ((lo1 >> 6) & 3u), ry = (uint32_t(e[28]) << 2) | ((lo1 >> 4) & 3u);
 const uint32_t gx = (uint32_t(e[29]) << 2) | ((lo1 >> 2) & 3u), gy = (uint32_t(e[30]) << 2) | (lo1 & 3u);
 const uint32_t bx = (uint32_t(e[31]) << 2) | ((lo2 >> 6) & 3u), by = (uint32_t(e[32]) << 2) | ((lo2 >> 4) & 3u);
 const uint32_t wx = (uint32_t(e[33]) << 2) | ((lo2 >> 2) & 3u), wy = (uint32_t(e[34]) << 2) | (lo2 & 3u);
 if (!rx || !ry || !gx || !gy || !bx || !by || !wx || !wy) return false;
 *m = Meta{};
 m->primary[0][0] = chroma(gx); m->primary[0][1] = chroma(gy);
 m->primary[1][0] = chroma(bx); m->primary[1][1] = chroma(by);
 m->primary[2][0] = chroma(rx); m->primary[2][1] = chroma(ry);
 m->white[0] = chroma(wx); m->white[1] = chroma(wy);
 const uint32_t mx = maxNits ? (maxNits > 10000u ? 10000u : maxNits) : 400u;   // a block without a value: DisplayHDR 400
 m->maxLum = static_cast<uint16_t>(mx);
 // CTA-861.3: min = max * (cv / 255)^2 / 100 cd/m2  ->  0.0001 units = max * cv^2 * 100 / 65025
 m->minLum = static_cast<uint16_t>((uint64_t(mx) * minCv * minCv * 100u) / 65025u);
 // macOS tone-maps to the display itself: content light levels at the display's own levels keep the monitor from mapping again.
 m->maxCll = static_cast<uint16_t>(mx);
 m->maxFall = static_cast<uint16_t>(avgNits && avgNits <= mx ? avgNits : mx);
 return true;
}
inline void put16(uint8_t *p, uint16_t v) { p[0] = uint8_t(v & 0xffu); p[1] = uint8_t(v >> 8); }
inline void build(const Meta &m, uint8_t out[SdpBytes]) {
 for (size_t i = 0; i < SdpBytes; ++i) out[i] = 0;
 out[0] = 0x00; out[1] = 0x87; out[2] = 0x1D; out[3] = 0x4C;   // SDP id 0, type 0x87, payload length - 1, SDP version 0x13 << 2
 out[4] = 0x01; out[5] = 0x1A;                                  // InfoFrame version 1, length 26
 uint8_t *d = out + 6;                                          // the 26 data bytes
 d[0] = 0x02;                                                   // EOTF: SMPTE ST 2084
 d[1] = 0x00;                                                   // static metadata descriptor 0
 for (int i = 0; i < 3; ++i) { put16(d + 2 + i * 4, m.primary[i][0]); put16(d + 4 + i * 4, m.primary[i][1]); }
 put16(d + 14, m.white[0]); put16(d + 16, m.white[1]);
 put16(d + 18, m.maxLum); put16(d + 20, m.minLum); put16(d + 22, m.maxCll); put16(d + 24, m.maxFall);
}
// 0.0.995: the DP 1.4 VSC SDP, revision 5 (pixel encoding / colorimetry format), as Linux mod_build_vsc_infopacket builds it for
// COLOR_SPACE_2020_RGB_FULLRANGE: header 00 07 05 13, DB16 = RGB (0) << 4 | ITU-R BT.2020 RGB (6), DB17 = VESA full range (bit 7 = 0) |
// component depth code (1 = 8 bpc, 2 = 10 bpc), DB18 = content type 0 (not defined).
inline void build_vsc(uint8_t out[SdpBytes], uint32_t bpc) {
 for (size_t i = 0; i < SdpBytes; ++i) out[i] = 0;
 out[0] = 0x00; out[1] = 0x07; out[2] = 0x05; out[3] = 0x13;
 out[4 + 16] = 0x06;
 out[4 + 17] = bpc == 8u ? 0x01 : bpc == 12u ? 0x03 : bpc == 16u ? 0x04 : 0x02;
 out[4 + 18] = 0x00;
}
// 0.1.155: LEAVING HDR. CTA-861-G 6.9.1: a source that ends HDR sends the Dynamic Range and Mastering InfoFrame with EOTF = traditional
// gamma, SDR luminance range (0) for 2 seconds and only then stops sending it; a monitor that never sees it may stay in its HDR picture
// mode (PQ contrast on an SDR signal) after the packet simply stops. Same header, EOTF 0, descriptor 0, the metadata zero.
constexpr uint64_t kSdrNoticeNs = 2000000000ull;
inline void build_sdr(uint8_t out[SdpBytes]) {
 for (size_t i = 0; i < SdpBytes; ++i) out[i] = 0;
 out[0] = 0x00; out[1] = 0x87; out[2] = 0x1D; out[3] = 0x4C;
 out[4] = 0x01; out[5] = 0x1A;
}
inline bool is_sdr_notice(const uint8_t *s) { return s && s[0] == 0x00 && s[1] == 0x87 && s[2] == 0x1D && s[3] == 0x4C && s[4] == 0x01 && s[5] == 0x1A && s[6] == 0x00; }
// ---- the kext's decision, per tick -----------------------------------------------------------------------------------------
// stable = no rate transition running or about to run this tick, and the link is in a state the engines leave alone.
// holdUntilNs: packets stay off until then after anything turned them off for a transition (a tool's operation may follow).
enum class Act : uint32_t { None = 0, On = 1, Off = 2, Reload = 3 };
inline Act decide(bool wanted, bool hwOn, bool sameSdp, bool stable, uint64_t now, uint64_t holdUntilNs) {
 if (!stable) return hwOn ? Act::Off : Act::None;
 if (!wanted) return hwOn ? Act::Off : Act::None;
 if (now < holdUntilNs) return Act::None;
 if (!hwOn) return Act::On;
 return sameSdp ? Act::None : Act::Reload;
}
}
