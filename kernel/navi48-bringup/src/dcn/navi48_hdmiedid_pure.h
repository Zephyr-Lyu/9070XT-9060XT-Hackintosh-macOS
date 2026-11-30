// 921 / HDMI40: sink inventory, not a license to program the clock owner.
// Same shape as dp2_modes_pure: EDID -> bounded rows -> nub row. No I/O.
#ifndef N48_HDMIEDID_PURE_H
#define N48_HDMIEDID_PURE_H
#include "../vendor/rx4darwin/edid.hpp"
#include "../Navi48DisplayOps.h"
namespace n48he {
constexpr uint32_t kMaxRows = 16u, kMaxBytes = 256u;
constexpr Edid::DetailedTiming kTyped = {148500,1920,280,88,44,1080,45,4,5,true,true,false};
enum class Extension : uint32_t { None, Valid, ReadFailed, Checksum, Structure, OtherTag };
enum class Source : uint32_t { BaseDtd, CtaDtd, Vic };
struct Row { Edid::DetailedTiming t; Source source; uint32_t vic; };
struct Table {
    Row rows[kMaxRows];
    uint32_t count, rejected, duplicates, overflow, validBytes, maxTmdsKHz;
    uint32_t preferredW, preferredH;
    bool preferredFits, bootListed;
    Extension extension;
};
constexpr bool enabled(uint32_t value) { return value == 1u; }
// Instance 2 has fixed viewport, pitch, CRC and allocation lists. Instance 1's
// 919 geometry is NOT a capability of this path. No new allocation / resize.
constexpr bool plane_size(uint32_t w, uint32_t h) { return w == 1920u && h == 1080u; }

// The shared parser tolerates malformed trailing data blocks. For this new
// path reject the extension as a whole before asking it to decode anything.
inline bool cta_structure(const uint8_t *e) {
    if (!e || e[0] != 2u || e[1] < 3u) return false;
    if (e[2] == 0u) return true;
    if (e[2] < 4u || e[2] > 127u) return false;
    unsigned p = 4u;
    while (p < e[2]) {
        const unsigned next = p + 1u + (e[p] & 31u);
        if (next > e[2]) return false;
        p = next;
    }
    return p == e[2];
}
inline uint32_t valid_bytes(const uint8_t *raw, uint32_t len, Extension &why) {
    why = Extension::None;
    if (!Edid::baseBlockValid(raw, len) || raw[18] != 1u) return 0u;
    if (!raw[126]) return 128u;
    if (len < 256u) { why = Extension::ReadFailed; return 128u; }
    if (!Edid::blockChecksumOk(raw + 128u)) { why = Extension::Checksum; return 128u; }
    if (raw[128] != 2u) { why = Extension::OtherTag; return 256u; }
    if (!cta_structure(raw + 128u)) { why = Extension::Structure; return 128u; }
    why = Extension::Valid; return 256u;
}
// Raw capture is never altered. Only the snapshot's advertised extension count
// is clamped to the validated blocks it actually carries; checksum follows.
inline uint32_t snapshot(const uint8_t *raw, uint32_t len, uint8_t out[256]) {
    if (!out) return 0u;
    Extension why{}; const uint32_t n = valid_bytes(raw, len, why);
    for (unsigned i = 0; i < 256u; ++i) out[i] = i < n ? raw[i] : 0u;
    if (n) {
        const uint8_t count = n == 256u ? 1u : 0u;
        out[127] = (uint8_t)(out[127] + out[126] - count); out[126] = count;
    }
    return n;
}
inline bool within_range(const Edid::DetailedTiming &t, const Edid::RangeLimits &r) {
    if (!r.present) return true;
    // Range fields have integer Hz / kHz precision. Compare at that precision
    // (e.g. a listed 59.94 Hz timing belongs within a 60 Hz lower limit).
    const uint32_t v = (t.refreshMilliHz() + 500u) / 1000u;
    const uint32_t h = (t.pixelClockKHz + t.hTotal()/2u) / t.hTotal();
    return (!r.minVHz || v >= r.minVHz) && (!r.maxVHz || v <= r.maxVHz) &&
           (!r.minHKHz || h >= r.minHKHz) && (!r.maxHKHz || h <= r.maxHKHz) &&
           (!r.maxPixelClockKHz || t.pixelClockKHz <= r.maxPixelClockKHz);
}
inline bool allowed(const Edid::DetailedTiming &t, uint32_t maxTmds, const Edid::RangeLimits &r) {
    return plane_size(t.hActive,t.vActive) && !t.interlaced &&
           t.pixelClockKHz >= 25000u && t.pixelClockKHz <= 340000u && t.pixelClockKHz <= maxTmds &&
           t.hSyncWidth && t.vSyncWidth && t.hBlank > (uint32_t)t.hSyncOffset + t.hSyncWidth &&
           t.vBlank > (uint32_t)t.vSyncOffset + t.vSyncWidth && within_range(t,r);
}
inline bool listed_dtd(const uint8_t *d, Edid::DetailedTiming &t) {
    // The shared decoder defaults analog/composite sync polarities to positive.
    // Do not turn those, borders or stereo into an invented RGB raster.
    return (d[17]&0x18u)==0x18u && !(d[17]&0x61u) && !d[15] && !d[16] && Edid::parseDetailedTiming(d,t);
}
inline void build(const uint8_t *raw, uint32_t len, Table &tb) {
    tb = {};
    tb.validBytes = valid_bytes(raw,len,tb.extension);
    Edid::BaseInfo base{};
    if (!tb.validBytes || !Edid::parseBaseBlock(raw,128u,base) || !base.digital) return;
    if (base.hasPreferred && base.dtdCount) {
        tb.preferredW = base.dtds[0].hActive; tb.preferredH = base.dtds[0].vActive;
        tb.preferredFits = plane_size(tb.preferredW,tb.preferredH);
    }
    Edid::CtaCaps cta{};
    const bool haveCta = tb.extension == Extension::Valid && Edid::parseCtaBlock(raw+128u,cta);
    // The path cap applies when the sink supplies no maximum. Only explicitly
    // listed timings are candidates; absence of a cap never creates a timing.
    tb.maxTmdsKHz = 340000u;
    if (haveCta && (cta.maxTmdsKHz || cta.hfMaxTmdsKHz)) {
        tb.maxTmdsKHz = 340000u;
        if (cta.maxTmdsKHz && cta.maxTmdsKHz < tb.maxTmdsKHz) tb.maxTmdsKHz = cta.maxTmdsKHz;
        if (cta.hfMaxTmdsKHz && cta.hfMaxTmdsKHz < tb.maxTmdsKHz) tb.maxTmdsKHz = cta.hfMaxTmdsKHz;
    }
    auto add = [&](const Edid::DetailedTiming &t, Source source, uint32_t vic) {
        if (!allowed(t,tb.maxTmdsKHz,base.range)) { ++tb.rejected; return; }
        for (uint32_t i=0; i<tb.count; ++i) if (Edid::sameTiming(t,tb.rows[i].t)) { ++tb.duplicates; return; }
        if (tb.count == kMaxRows) { ++tb.overflow; return; }
        tb.rows[tb.count++] = Row{t,source,vic ? vic : Edid::vicOf(t)};
        if (Edid::sameTiming(t,kTyped)) tb.bootListed = true;
    };
    for (unsigned i=54u; i<=108u; i+=18u) {
        if (!(raw[i] || raw[i+1u])) continue;
        Edid::DetailedTiming t{};
        if (listed_dtd(raw+i,t)) add(t,Source::BaseDtd,0u); else ++tb.rejected;
    }
    if (!haveCta) return;
    if (raw[130]>=4u) for (unsigned i=raw[130]; i+18u<=127u; i+=18u) {
        const uint8_t *d=raw+128u+i;
        if (!(d[0] || d[1])) break;
        Edid::DetailedTiming t{};
        if (listed_dtd(d,t)) add(t,Source::CtaDtd,0u); else ++tb.rejected;
    }
    // Walk all VDBs in this one validated block, not just the shared decoder's
    // first 32 SVD slots (an applicable 1080p row may occur after those).
    for (unsigned pos=4u; pos<raw[130]; pos+=1u+(raw[128u+pos]&31u)) {
        const uint8_t header=raw[128u+pos];
        if ((header>>5)!=2u) continue;
        for (unsigned i=0; i<(header&31u); ++i) {
            uint8_t vic=raw[129u+pos+i];
            if (!vic || vic==128u || vic>=254u) continue;
            if (vic>=129u && vic<=192u) vic&=127u;
            Edid::DetailedTiming t{};
            if (Edid::vicTiming(vic,t)) add(t,Source::Vic,vic); else ++tb.rejected;
        }
    }
    // Established/standard timings deliberately omitted: no CVT/GTF synthesis,
    // and no inference of RGB modes from the Y420-only video data block.
}
// An inventory row is not executable merely because EDID and bandwidth allow
// it. 921 has no general HDMI firmware/rollback backend. This explicit gate is
// shared by the nub and tests; never offer a selector that cannot perform it.
constexpr bool live_backend_available() { return false; }
inline bool boot_row(const N48DispSnap &s, uint32_t ordinal, N48DispMode4 *out) {
    if (!out || ordinal || !plane_size(s.w,s.h) || s.pixHz != 148500000ull) return false;
    *out = {};
    out->id=1u; out->w=s.w; out->h=s.h; out->pitchBytes=s.pitchBytes;
    out->refresh1616=s.refresh1616; out->pixHz=s.pixHz;
    out->htotal=2200u; out->vtotal=1125u;
    out->flags=N48_DM4_VALID|N48_DM4_SAFE|N48_DM4_DEFAULT;
    return true;
}
inline int request(uint32_t mode, uint32_t *now) {
    if (!now) return N48_SMR_REFUSED;
    *now=1u; return mode == 1u ? N48_SMR_OK : N48_SMR_REFUSED;
}
} // namespace n48he
#endif
