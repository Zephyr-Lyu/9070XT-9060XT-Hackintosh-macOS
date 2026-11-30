// roadmap-4k160 871 (S3c step 1): the display nub's view of instance 1's geometry. Pure, no I/O.
// The per-index table of Navi48DisplayOps.h stays what an ABI <= 3 aux kext knows (1920x1080@60 for index 2). The kext's own source of truth for instance 1 is
// the geometry its pipe was brought up with (dcn/navi48_disp2.h n48d1_geom); these helpers put THAT into the row the nub publishes from. For the 1080p60 geometry
// the row is the table's own, value for value (tests/d1_geom_test.cpp), so the snapshot, its fixed-table verdict and the aperture check are unchanged.
#ifndef N48_NATIVE_FB_GEOM_H
#define N48_NATIVE_FB_GEOM_H
#include <stdint.h>
#include "../Navi48DisplayOps.h"
#include "../dcn/navi48_disp2.h"
namespace n48fbg {
// instance 1's row with the geometry in it (the index, instance, OTG, DDC line and format stay the table's)
inline void row_apply(N48DispGeom *row, const n48d1_geom &g) {
    row->w = g.surf.w; row->h = g.surf.h; row->pitchBytes = g.surf.pitch_bytes; row->aperLen = g.frame_bytes;
    row->pixHz = (uint64_t)g.t.pix_clk_10khz * 10000ull;
    const uint64_t raster = (uint64_t)g.t.h_total * g.t.v_total;
    row->refresh1616 = raster ? (uint32_t)((row->pixHz << 16) / raster) : 0u;
}
inline bool row_is_table(const N48DispGeom &row) {
    N48DispGeom t;
    return n48disp_geom_for_index(row.index, &t) != 0 && t.inst == row.inst && t.otg == row.otg && t.ddcLine == row.ddcLine && t.w == row.w && t.h == row.h && t.pitchBytes == row.pitchBytes &&
           t.fmt == row.fmt && t.refresh1616 == row.refresh1616 && t.pixHz == row.pixHz && t.aperLen == row.aperLen;
}
// the snapshot's mode fields from a row (after n48fb::snap_build_idx filled the rest from the table)
inline void snap_apply(N48DispSnap *s, const N48DispGeom &row) {
    s->w = row.w; s->h = row.h; s->pitchBytes = row.pitchBytes; s->refresh1616 = row.refresh1616; s->pixHz = row.pixHz; s->aperLen = row.aperLen;
}
// the table's row keeps the table's verdict (what every aux kext accepts); any other geometry is judged by bounds, which only an ABI-4 aux kext accepts
inline uint32_t snap_verdict(const N48DispSnap *s, const N48DispGeom &row) { return row_is_table(row) ? n48disp_snap_valid(s) : n48disp_snap_valid4(s); }
}   // namespace n48fbg
#endif
