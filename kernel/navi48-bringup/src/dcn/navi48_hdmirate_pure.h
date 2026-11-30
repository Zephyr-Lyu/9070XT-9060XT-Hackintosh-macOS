// HDMI42 / 922 CHECKPOINT: host-only candidate table and DML field images.
// No runtime include, executor, firmware permission or hardware admission.
// A model image for the old timing is NOT a captured hardware restore image.
#ifndef N48_HDMIRATE_PURE_H
#define N48_HDMIRATE_PURE_H
#include "navi48_hdmiedid_pure.h"
#include "navi48_hdmi_register_fields.h"
#include "n48dml.h"
namespace n48hr {
constexpr unsigned kMaxModes = n48he::kMaxRows + 1u; // room for unlisted boot
struct Mode { N48DispMode4 row; Edid::DetailedTiming timing; uint32_t vic; bool listed; };
struct Table {
    Mode modes[kMaxModes];
    uint32_t count, edidBytes;
    uint8_t edid[256];
};
constexpr uint32_t refresh(const Edid::DetailedTiming &t) {
    return t.hTotal() && t.vTotal() ? (uint32_t)
        (((uint64_t)t.pixelClockKHz * 1000ull * 65536ull) /
         ((uint64_t)t.hTotal() * t.vTotal())) : 0u;
}
inline Mode mode(const Edid::DetailedTiming &t, uint32_t id, uint32_t pitch, uint32_t vic, bool listed) {
    Mode m{};
    m.row.id=id; m.row.w=t.hActive; m.row.h=t.vActive; m.row.pitchBytes=pitch;
    m.row.refresh1616=refresh(t); m.row.pixHz=(uint64_t)t.pixelClockKHz*1000ull;
    m.row.htotal=t.hTotal(); m.row.vtotal=t.vTotal();
    // Candidate rows are deliberately not SAFE; a future backend must admit
    // the whole transition before publishing them to IOGraphics.
    m.row.flags=N48_DM4_VALID | (id==1u ? N48_DM4_SAFE|N48_DM4_DEFAULT : 0u);
    m.timing=t; m.vic=vic; m.listed=listed; return m;
}
inline bool build_table(const N48DispSnap &s, Table &out) {
    out={};
    // This instance's fixed plane contract, not a monitor identity check.
    if (s.index!=N48_DISP_INDEX || s.otg!=2u || s.ddcLine!=3u ||
        !n48he::plane_size(s.w,s.h) || s.pitchBytes!=s.w*4u ||
        s.pixHz!=148500000ull || s.refresh1616!=refresh(n48he::kTyped) ||
        s.edidLen>sizeof s.edid) return false;
    n48he::Table inventory{};
    n48he::build(s.edid,s.edidLen,inventory);
    out.edidBytes=n48he::snapshot(s.edid,s.edidLen,out.edid);
    out.modes[0]=mode(n48he::kTyped,1u,s.pitchBytes,16u,inventory.bootListed);
    out.count=1u;
    // Invalid EDID / different preferred size retains only the running plane.
    if (!inventory.preferredFits) return true;
    for (uint32_t i=0; i<inventory.count; ++i) {
        const n48he::Row &r=inventory.rows[i];
        if (Edid::sameTiming(r.t,n48he::kTyped)) continue;
        if (out.count>=kMaxModes) { out={}; return false; }
        out.modes[out.count]=mode(r.t,out.count+1u,s.pitchBytes,r.vic,true);
        ++out.count;
    }
    return true;
}
inline const Mode *find(const Table &t, uint32_t id) {
    if (!id || t.count>kMaxModes || id>t.count) return nullptr;
    const Mode &m=t.modes[id-1u]; return m.row.id==id ? &m : nullptr;
}

// The eventual owner must capture these under dpOperationAcquire. This layer
// does not infer a main mode from a requested refresh or replace it with 60 Hz.
// It supports two streams only; H1 must extend the shared DML wrapper first.
struct Current { n48dml_stream main; n48dml_clocks clocks; uint32_t generation, streams; };
enum class Why { Candidate, BadTable, BadCurrent, DmlForward, DmlBack, FieldsForward, FieldsBack };
struct Image { uint32_t bits[n48hdmiregs::kCount]; };
struct Direction { n48dml_out model; Image hdmi; uint32_t mode; };
struct ImagePair { Direction forward, backModel; uint32_t generation; bool valid; };
inline bool current_valid(const Current &c) {
    return c.generation && c.streams==2u && c.main.dp==1u &&
        c.clocks.dispclk_khz && c.clocks.dppclk_khz[0] && c.clocks.dppclk_khz[1] &&
        c.clocks.det_kb[0] && c.clocks.det_kb[1] &&
        !(c.clocks.det_kb[0]%64u) && !(c.clocks.det_kb[1]%64u);
}
inline n48dml_stream hdmi_stream(const Edid::DetailedTiming &t) {
    return {t.hActive,t.vActive,t.hTotal(),t.vTotal(),t.hSyncOffset,t.vSyncOffset,
            t.hSyncWidth,t.pixelClockKHz,0u,0u,0u,8u,0u};
}
inline bool image(const n48dml_stream_out &o, const Edid::DetailedTiming &t,
                  uint32_t dppKhz, Image &out) {
    out={};
    if (o.num_dpps!=1u || o.num_odms!=1u || !o.dppclk_khz || o.dppclk_khz>dppKhz ||
        !o.vstartup_lines || !o.pipe[0].refcyc_per_htotal) return false;
    const n48dml_pipe &q=o.pipe[0];
    n48modeplans::Plan p{};
    p.pix_khz=t.pixelClockKHz; p.hactive=t.hActive; p.hfp=t.hSyncOffset;
    p.hsync=t.hSyncWidth; p.htotal=t.hTotal(); p.vactive=t.vActive;
    p.vfp=t.vSyncOffset; p.vsync=t.vSyncWidth; p.vtotal=t.vTotal();
    p.hsync_pos=t.hSyncPositive; p.vsync_pos=t.vSyncPositive;
    p.vstartup_lines=o.vstartup_lines; p.vupdate_offset_pixels=o.vupdate_offset_pixels;
    p.vupdate_width_pixels=o.vupdate_width_pixels; p.vready_offset_pixels=o.vready_offset_pixels;
    p.pstate_keepout_start_lines=o.pstate_keepout_start_lines;
    p.dlg={q.refcyc_per_htotal,q.refcyc_h_blank_end,q.dlg_vblank_end,q.min_dst_y_next_start,
        q.dst_y_prefetch,q.vratio_prefetch,q.ref_freq_to_pix_freq,q.refcyc_per_line_delivery_l,
        q.refcyc_per_line_delivery_pre_l,q.dst_y_after_scaler,q.refcyc_x_after_scaler,
        q.vready_after_vcount0,q.min_ttu_vblank,q.qos_level_low_wm,q.qos_level_high_wm,
        q.refcyc_per_req_delivery_l,q.refcyc_per_req_delivery_pre_l,q.swath_height_l,q.chunk_size_l};
    Image candidate{};
    for (unsigned i=0; i<n48hdmiregs::kCount; ++i) {
        const auto &f=n48hdmiregs::kFields[i]; const uint32_t v=n48hdmiregs::value(i,p);
        if (v>(f.mask>>f.shift)) return false;
        candidate.bits[i]=v<<f.shift;
    }
    out=candidate; return true;
}
// Model has the n48dml_run signature without the allocator argument. A host
// adapter runs the real model; failure injection uses the same boundary.
// Both results are discarded on ANY failure. This does not authorize a write.
template<class Model> Why prepare_images(const Table &t, uint32_t from, uint32_t to,
                                        const Current &c, Model &model, ImagePair &out) {
    out={};
    const Mode *old=find(t,from), *next=find(t,to);
    if (!old || !next) return Why::BadTable;
    if (!current_valid(c)) return Why::BadCurrent;
    n48dml_stream streams[2]={c.main,hdmi_stream(next->timing)};
    int rc=model(streams,2u,&c.clocks,&out.forward.model);
    if (rc!=N48DML_OK) { out={}; return Why::DmlForward; }
    if (!image(out.forward.model.stream[1],next->timing,c.clocks.dppclk_khz[1],out.forward.hdmi)) {
        out={}; return Why::FieldsForward;
    }
    streams[1]=hdmi_stream(old->timing);
    rc=model(streams,2u,&c.clocks,&out.backModel.model);
    if (rc!=N48DML_OK) { out={}; return Why::DmlBack; }
    if (!image(out.backModel.model.stream[1],old->timing,c.clocks.dppclk_khz[1],out.backModel.hdmi)) {
        out={}; return Why::FieldsBack;
    }
    out.forward.mode=to; out.backModel.mode=from; out.generation=c.generation; out.valid=true;
    // Required global clocks/watermarks and both main images are retained for
    // owner review. No floor request, main write, or claim of admission here.
    return Why::Candidate;
}
} // namespace n48hr
#endif
