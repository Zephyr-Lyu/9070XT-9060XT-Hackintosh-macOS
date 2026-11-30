#pragma once
#include "dcn41_dp_modeset.h"
#include "dcn41_dp_profile_dispatch.h"
#include "dcn41_dp_stream.h"

// CPU-only predicates for the real clock connection. Neither a caller's Q_ALL
// nor a mode label authorizes a clock write. The surrounding connection still
// checks retained native/framebuffer/cursor owners and physical60/165 counters.
namespace n48dpclockcontract {
inline bool same_profile(const dcn41_dp_profile60&a,const dcn41_dp_profile60&b){
    auto left=a,right=b;
    if(!a.valid||!b.valid||!dcn41_dp_profile60_check(&left)||!dcn41_dp_profile60_check(&right)||
       a.link_khz!=left.link_khz||b.link_khz!=right.link_khz||left.link_khz!=right.link_khz)return false;
    for(unsigned i=0;i<DCN41_DP_P60_COUNT;++i)if(a.value[i]!=b.value[i])return false;
    return true;
}
inline bool before_raise(const dcn41_dp_modeset &m,
                         const dcn41_dp_modeset_snapshot &saved) {
    constexpr uint32_t before = DCN41_DP_MS_Q_OWNER | DCN41_DP_MS_Q_BUFFERS |
                                DCN41_DP_MS_Q_PREFLIGHT;
    return !m.faulted && !m.first_error && !m.mutation_attempted && !m.next_stage &&
        m.preflight_done && !m.frontend_verified && !m.pair_config_verified &&
        m.qualifications == before && m.earned_qualifications == DCN41_DP_MS_Q_PREFLIGHT &&
        dcn41_dp_snapshot_valid(&saved);
}
inline bool preparation_only(const dcn41_dp_modeset&m,const dcn41_dp_modeset_snapshot&saved){
    constexpr uint32_t base=DCN41_DP_MS_Q_OWNER|DCN41_DP_MS_Q_BUFFERS|DCN41_DP_MS_Q_PREFLIGHT;
    return !m.faulted&&!m.first_error&&!m.mutation_attempted&&!m.next_stage&&
        m.preflight_done&&!m.frontend_verified&&!m.pair_config_verified&&
        (m.qualifications==base||m.qualifications==(base|DCN41_DP_MS_Q_CLOCKS))&&
        m.earned_qualifications==DCN41_DP_MS_Q_PREFLIGHT&&dcn41_dp_snapshot_valid(&saved);
}
inline bool restored60(const dcn41_dp_restore60 &r, const dcn41_dp_stream &s,
                       const dcn41_dp_profile60 &profile,
                       const dcn41_dp_modeset_snapshot &original) {
    auto checked=profile;
    if (r.faulted || r.first_error || !r.mutation_attempted ||
        r.next_stage != DCN41_DP_MS_STAGE_COUNT || r.stage != DCN41_DP_MS_UNBLANK ||
        !r.snap || !r.snap->valid || !original.valid ||
        !dcn41_dp_snapshot_valid(r.snap) || r.snap->profile_id != original.profile_id || r.snap->count != original.count ||
        !s.qualified || s.faulted || s.first_error || !s.mutation_attempted ||
        !s.dsc_off || !s.link_ready || !s.attributes_ready || s.pps_ready || !s.enabled ||
        !dcn41_dp_profile60_check(&checked)) return false;
    for (unsigned i = 0; i < original.count; ++i)
        if (r.snap->value[i] != original.value[i]) return false;
    return true;
}
} // namespace n48dpclockcontract
