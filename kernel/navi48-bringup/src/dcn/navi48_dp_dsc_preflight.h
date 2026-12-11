#pragma once
#include <stdint.h>
#include <stddef.h>
#include "../../../dcn41/dcn41_dp_target.h"

// Host-tested DP120 prerequisite parsing; NOT connected to set_mode and performs no IO.
// DPCD field definitions: Linux v6.16 include/drm/display/drm_dp.h.
// PPS layout: Linux v6.16 drm_dsc_pps_payload_pack. Only DSC1.2 RGB 8 or 10 bpc (Linux drives this sink
// at 10 bpc, card-data/linux-dpdsc-4k1*0-20261022), eight480px slices are supported here.
// Target: DisplayID 4K120 (1097750 kHz, 4000 x 2287) in ODM 2:1, dp-high-refresh/dp120_target.py (dcn41_dp_target.h).
// Passing is NOT link/hardware qualification.
namespace n48dp120 {
enum class Check : uint8_t {
    Ok, MissingData, DscUnsupported, Version, FecUnsupported, Format,
    SliceCount, SliceWidth, Throughput, LineBuffer, Prediction, BppIncrement,
    PpsReserved, Geometry, Chunk, RateControl, SecondaryChanged,
    ResourceCollision, ClockChanged, EvidenceMissing
};
struct Caps {
    uint8_t major, minor, line_depth, bpp_step_x16, color_depth_mask;   // color_depth_mask: DPCD 0x6A (bit1 8 bpc, bit2 10 bpc, bit3 12 bpc)
    uint16_t max_slice_width, throughput_mpix;
    uint32_t rc_buffer_bytes;
    bool block_prediction;
};
inline Check parse_caps_for_rate(const uint8_t *dsc, size_t size, const uint8_t *fec,
                                 size_t fec_size, Caps &out, uint32_t pixel_khz) {
    out = Caps{};
    // HBR3 x4 with FEC (25.2933 Gbps effective payload) at 16 bpp DSC -> max 1,580,831 kHz.
    if (pixel_khz < 500000u || (uint64_t)pixel_khz * 16ull > 25293306ull) return Check::Geometry;
    if (!dsc || size != 16 || !fec || fec_size != 1) return Check::MissingData;
    if (!(dsc[0] & 1)) return Check::DscUnsupported;
    const unsigned major = dsc[1] & 15, minor = dsc[1] >> 4;
    if (major != 1 || minor < 2) return Check::Version;
    if (!(*fec & 1)) return Check::FecUnsupported;
    if (!(dsc[9] & 1) || !(dsc[10] & 6)) return Check::Format;
    if (!(dsc[4] & 0x20)) return Check::SliceCount;
    const unsigned width = unsigned(dsc[12]) * 320;
    if (width < 480) return Check::SliceWidth;
    const unsigned max_bpp_x16 = unsigned(dsc[7]) | ((unsigned(dsc[8]) & 3u) << 8);
    if (max_bpp_x16 != 0u && max_bpp_x16 < 256u) return Check::BppIncrement;
    const unsigned code = dsc[11] & 15;
    const unsigned throughput = code == 0 ? 0 : code == 15 ? 170 : code == 1 ? 340 : 300 + code * 50;
    if (throughput * 1000u * 8u < pixel_khz) return Check::Throughput;
    const unsigned depth_code = dsc[5] & 15;
    if (depth_code > 8) return Check::LineBuffer;
    const unsigned increment = dsc[15] & 7;
    if (increment > 4) return Check::BppIncrement;
    if (dsc[2] > 3) return Check::RateControl;
    out = {uint8_t(major), uint8_t(minor), uint8_t(depth_code == 8 ? 8 : depth_code + 9),
           uint8_t(1u << increment), uint8_t(dsc[10] & 6), uint16_t(width), uint16_t(throughput),
           (uint32_t(dsc[3]) + 1u) * (1024u << (2u * dsc[2])), bool(dsc[6] & 1)};
    return Check::Ok;
}
inline Check parse_caps_for(const uint8_t *dsc, size_t size, const uint8_t *fec,
                        size_t fec_size, Caps &out,uint32_t pixel_khz) {
    out = Caps{};
    // 837 (A4): 1277400 kHz = the 4K144 (143.85 Hz) pair.
    if(pixel_khz!=DCN41_DP_TARGET_PIXEL_KHZ&&pixel_khz!=1404370u&&pixel_khz!=1277400u)return Check::Geometry;
    if (!dsc || size != 16 || !fec || fec_size != 1) return Check::MissingData;
    if (!(dsc[0] & 1)) return Check::DscUnsupported;
    const unsigned major = dsc[1] & 15, minor = dsc[1] >> 4;
    if (major != 1 || minor < 2) return Check::Version;
    if (!(*fec & 1)) return Check::FecUnsupported;
    if (!(dsc[9] & 1) || !(dsc[10] & 6)) return Check::Format;
    if (!(dsc[4] & 0x20)) return Check::SliceCount;
    const unsigned width = unsigned(dsc[12]) * 320;
    if (width < 480) return Check::SliceWidth;
    const unsigned code = dsc[11] & 15;
    const unsigned throughput = code == 0 ? 0 : code == 15 ? 170 : code == 1 ? 340 : 300 + code * 50;
    // Eight slices at the target pixel rate (1097.75 Mpixel/s) require 137.2 Mpixel/s per slice.
    if (throughput * 1000u * 8u < pixel_khz) return Check::Throughput;
    const unsigned depth_code = dsc[5] & 15;
    if (depth_code > 8) return Check::LineBuffer;
    const unsigned increment = dsc[15] & 7;
    if (increment > 4) return Check::BppIncrement;
    if (dsc[2] > 3) return Check::RateControl;
    out = {uint8_t(major), uint8_t(minor), uint8_t(depth_code == 8 ? 8 : depth_code + 9),
           uint8_t(1u << increment), uint8_t(dsc[10] & 6), uint16_t(width), uint16_t(throughput),
           (uint32_t(dsc[3]) + 1u) * (1024u << (2u * dsc[2])), bool(dsc[6] & 1)};
    return Check::Ok;
}
inline Check parse_caps(const uint8_t*dsc,size_t n,const uint8_t*fec,size_t fn,Caps&out){
    return parse_caps_for(dsc,n,fec,fn,out,DCN41_DP_TARGET_PIXEL_KHZ);
}
inline unsigned be16(const uint8_t *p) { return unsigned(p[0]) * 256 + p[1]; }
struct PpsInfo { uint16_t bpp_x16, slice_height, chunk_bytes; };
inline Check inspect_pps(const uint8_t *p, size_t n, const Caps &c, PpsInfo &out) {
    out = PpsInfo{};
    if (!p || n != 128) return Check::MissingData;
    if (p[0] != 0x12 || c.major != 1 || c.minor < 2) return Check::Version;
    if (p[2] || p[20] || p[26] || (p[4] & 0xc0) || (p[16] & 0xfc) ||
        (p[21] & 0xc0) || (p[24] & 0xf0) || (p[27] & 0xe0) ||
        (p[36] & 0xe0) || (p[37] & 0xe0) || (p[40] & 0xf0) ||
        (p[41] & 0xe0) || (p[42] & 0xe0)) return Check::PpsReserved;
    // Native422/420 and all extension fields are unsupported for this RGB profile.
    for (unsigned i = 88; i < 128; ++i) if (p[i]) return Check::PpsReserved;
    const unsigned bpc = p[3] >> 4;
    if ((bpc != 8 && bpc != 10) || !(c.color_depth_mask & (bpc == 8 ? 2 : 4)) || !(p[4] & 0x10) || (p[4] & 0x0c)) return Check::Format;
    unsigned depth = (p[3] & 15) ? (p[3] & 15) : 16;
    if (depth < 8 || depth > c.line_depth) return Check::LineBuffer;
    if ((p[4] & 0x20) && !c.block_prediction) return Check::Prediction;
    const unsigned bpp = ((unsigned(p[4]) & 3u) << 8) | unsigned(p[5]);
    if (bpp != 256 || !c.bpp_step_x16 || bpp % c.bpp_step_x16) return Check::BppIncrement;
    const unsigned sh = be16(p + 10), sw = be16(p + 12);
    if (be16(p + 6) != 2160 || be16(p + 8) != 3840 || sw != 480 ||
        !sh || sh > 2160 || 2160 % sh || sw > c.max_slice_width) return Check::Geometry;
    const unsigned chunk = (sw * bpp + 127) / 128;
    if (be16(p + 14) != chunk) return Check::Chunk;
    const unsigned rc = be16(p + 38);
    if (!rc || rc > c.rc_buffer_bytes * 8u || be16(p + 32) >= rc || be16(p + 34) >= rc ||
        p[36] > p[37] || !be16(p + 18) || !(((p[16] & 3) << 8) | p[17])) return Check::RateControl;
    unsigned previous = 0;
    for (unsigned i = 44; i < 58; ++i) {
        if (!p[i] || p[i] <= previous || unsigned(p[i]) * 64 >= rc) return Check::RateControl;
        previous = p[i];
    }
    for (unsigned i = 58; i < 88; i += 2) {
        const unsigned range = be16(p + i);
        if ((range >> 11) > ((range >> 6) & 31)) return Check::RateControl;
    }
    out = {uint16_t(bpp), uint16_t(sh), uint16_t(chunk)};
    return Check::Ok;
}
// The DisplayID target timing. PPS alone contains no refresh rate and cannot identify120Hz.
struct Timing { uint32_t clock, ht, vt; };
struct Resources { uint8_t main_hubp, split_hubp, secondary_hubp, secondary_otg; };
struct Qualification {
    bool same_boot_sink_and_link, exact_pps_rc_qualified, physical_det_qualified;
    bool both_deadlines_qualified, memory_policy_qualified, transition_sequence_qualified;
};
inline Check admit(const Timing &main, const Timing &secondary, const Resources &r,
                   unsigned dispclk, unsigned dpprefclk, const Qualification &q) {
    if (main.clock != DCN41_DP_TARGET_PIXEL_KHZ || main.ht != DCN41_DP_TARGET_MSA_HTOTAL || main.vt != DCN41_DP_TARGET_MSA_VTOTAL) return Check::Geometry;
    if (secondary.clock != 389880 || secondary.ht != 2080 || secondary.vt != 1136)
        return Check::SecondaryChanged;
    if (r.secondary_hubp != 2 || r.secondary_otg != 2 || r.main_hubp != 0 ||
        r.split_hubp > 3 || r.split_hubp == r.main_hubp || r.split_hubp == r.secondary_hubp)
        return Check::ResourceCollision;
    // ODM 2:1 at 1097.75 MHz is programmed at the live DISPCLK / DPPREF 600 MHz (dfs600rb: DML need 562.5 MHz); no DFS step.
    if (dispclk != 600000 || dpprefclk != 600000) return Check::ClockChanged;
    if (!q.same_boot_sink_and_link || !q.exact_pps_rc_qualified || !q.physical_det_qualified ||
        !q.both_deadlines_qualified || !q.memory_policy_qualified || !q.transition_sequence_qualified)
        return Check::EvidenceMissing;
    return Check::Ok;
}
} // namespace n48dp120
