// 0.1.110 (the main display's own rates, wider EDID reading): the timings a monitor lists OUTSIDE the base block and the first CTA block.
// Pure. No I/O.
// WHY: n48dp2m::build_modes_core / scanned_base read the base block's detailed timings and the FIRST extension when it is a CTA block. Monitors
// put their high rates elsewhere too:
//   * a DisplayID extension block (tag 0x70), at any index: Type I detailed timings (data block 0x03, 10 kHz steps, DisplayID 1.x) and Type VII
//     (data block 0x22, 1 kHz steps, DisplayID 2.x). A pixel clock above 655.35 MHz does not fit an 18-byte EDID detailed timing at all, so
//     2560x1440 at 240 Hz or 3840x2160 at 144 Hz can ONLY be listed this way;
//   * a second / third CTA block (index >= 2): more detailed timings and video codes.
// The qualified second-DisplayPort path keeps its reading bit for bit (it does not call this); the main display's rate list does.
#ifndef N48_EDID_WIDE_PURE_H
#define N48_EDID_WIDE_PURE_H
#include <stdint.h>
#include <stddef.h>
#include "../vendor/rx4darwin/edid.hpp"
namespace n48edidw {
constexpr uint32_t kMaxBlocks = 8u;                 // what RDNA4FB caches (EdidAux::MaxBlocks)
constexpr uint8_t kTagCta = 0x02u, kTagDisplayId = 0x70u;
constexpr uint8_t kDidType1 = 0x03u, kDidType7 = 0x22u;
// where a timing came from (scanned_base's *src continues its 1..4)
enum : uint32_t { kFromCtaDtd = 5u, kFromCtaVic = 6u, kFromDisplayId = 7u };

// One 20-byte DisplayID detailed timing (Type I: pixel clock in 10 kHz steps; Type VII: in 1 kHz steps). Every field is stored minus one.
//   0..2 pixel clock, 3 flags (bit 4 = interlaced), 4..5 h active, 6..7 h blank, 8..9 h front porch (bit 15 = sync positive), 10..11 h sync width,
//   12..13 v active, 14..15 v blank, 16..17 v front porch (bit 15 = sync positive), 18..19 v sync width
inline bool did_timing(const uint8_t *d, bool type7, Edid::DetailedTiming &out) {
    const uint32_t clk = ((uint32_t)d[0] | ((uint32_t)d[1] << 8) | ((uint32_t)d[2] << 16)) + 1u;
    const uint64_t khz = type7 ? (uint64_t)clk : (uint64_t)clk * 10ull;
    auto f = [&](unsigned i) { return (uint32_t)d[i] | ((uint32_t)d[i + 1u] << 8); };
    const uint32_t ha = f(4) + 1u, hb = f(6) + 1u, hfp = (f(8) & 0x7fffu) + 1u, hsw = f(10) + 1u;
    const uint32_t va = f(12) + 1u, vb = f(14) + 1u, vfp = (f(16) & 0x7fffu) + 1u, vsw = f(18) + 1u;
    if (khz == 0u || khz > 0xffffffffull || ha > 0xffffu || hb > 0xffffu || va > 0xffffu || vb > 0xffffu || hfp > 0xffffu || hsw > 0xffffu || vfp > 0xffffu || vsw > 0xffffu) return false;
    if (hfp + hsw >= hb || vfp + vsw >= vb) return false;      // no back porch: not a timing a pipe can scan
    out = Edid::DetailedTiming{};
    out.pixelClockKHz = (uint32_t)khz;
    out.hActive = (uint16_t)ha; out.hBlank = (uint16_t)hb; out.hSyncOffset = (uint16_t)hfp; out.hSyncWidth = (uint16_t)hsw;
    out.vActive = (uint16_t)va; out.vBlank = (uint16_t)vb; out.vSyncOffset = (uint16_t)vfp; out.vSyncWidth = (uint16_t)vsw;
    out.hSyncPositive = (d[9] & 0x80u) != 0u; out.vSyncPositive = (d[17] & 0x80u) != 0u; out.interlaced = (d[3] & 0x10u) != 0u;
    return true;
}
// The DisplayID section inside one 128-byte EDID extension block: [0] 0x70, [1] version, [2] bytes of data blocks (<= 121), [3] product type,
// [4] extension count, [5 ..] data blocks (tag, revision, length, payload), then the section checksum (sum of [1 .. 5 + size] = 0), [127] the
// EDID block checksum (the caller checks that one).
inline bool did_section_ok(const uint8_t *b) {
    if (b[0] != kTagDisplayId || b[2] > 121u) return false;
    uint8_t s = 0; for (unsigned i = 1u; i <= 5u + b[2]; ++i) s = (uint8_t)(s + b[i]);
    return s == 0u;
}
template <class Fn>
inline void did_block(const uint8_t *b, Fn fn) {
    if (!did_section_ok(b)) return;
    const unsigned end = 5u + b[2];
    for (unsigned p = 5u; p + 3u <= end; ) {
        const uint8_t tag = b[p]; const unsigned n = b[p + 2u];
        if (p + 3u + n > end) return;
        if (tag == 0u && n == 0u) return;      // padding
        if (tag == kDidType1 || tag == kDidType7)
            for (unsigned o = 0u; o + 20u <= n; o += 20u) { Edid::DetailedTiming t{}; if (did_timing(b + p + 3u + o, tag == kDidType7, t)) fn(t, (uint32_t)kFromDisplayId, 0u); }
        p += 3u + n;
    }
}
// fn(timing, from, vic) for every timing the wider reading adds, in the order the EDID lists them: per extension block, DisplayID timings; for a
// CTA block that is NOT the first extension, its detailed timings then its video codes. Blocks with a wrong checksum are skipped.
template <class Fn>
inline void for_each_more(const uint8_t *edid, uint32_t len, Fn fn) {
    if (!edid || len < 2u * Edid::BlockSize) return;
    uint32_t blocks = len / (uint32_t)Edid::BlockSize;
    if (blocks > (uint32_t)edid[126] + 1u) blocks = (uint32_t)edid[126] + 1u;
    if (blocks > kMaxBlocks) blocks = kMaxBlocks;
    for (uint32_t i = 1u; i < blocks; ++i) {
        const uint8_t *b = edid + (size_t)i * Edid::BlockSize;
        if (!Edid::blockChecksumOk(b)) continue;
        if (b[0] == kTagDisplayId) did_block(b, fn);
        else if (b[0] == kTagCta && i >= 2u) {
            Edid::CtaCaps cta{};
            if (!Edid::parseCtaBlock(b, cta)) continue;
            for (size_t k = 0; k < cta.dtdCount && k < Edid::MaxCtaDtds; ++k) fn(cta.dtds[k], (uint32_t)kFromCtaDtd, 0u);
            for (size_t k = 0; k < cta.vicCount && k < 32u; ++k) { Edid::DetailedTiming t{}; if (Edid::vicTiming(cta.vics[k], t)) fn(t, (uint32_t)kFromCtaVic, (uint32_t)cta.vics[k]); }
        }
    }
}
}
#endif
