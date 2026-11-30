#pragma once
#include "dcn41_dp160_modeset.h"
static inline unsigned dcn41_dp_snapshot_count_for(uint32_t profile){
 return profile==160u?dcn41_dp160_modeset_snapshot_count():
        (!profile||profile==120u)?dcn41_dp_modeset_snapshot_count():0u;
}
static inline bool dcn41_dp_snapshot_valid(const struct dcn41_dp_modeset_snapshot*s){
 return s&&s->valid&&s->count&&s->count==dcn41_dp_snapshot_count_for(s->profile_id);
}
static inline bool dcn41_dp_profile_saved(const struct dcn41_dp_modeset_snapshot*s,uint32_t seg,uint32_t off,uint32_t*v,uint32_t*m){
 return dcn41_dp_snapshot_valid(s)&&(s->profile_id==160u?
  dcn41_dp160_restore60_saved(s,seg,off,v,m):dcn41_dp_restore60_saved(s,seg,off,v,m));
}
static inline bool dcn41_dp_profile_restore(struct dcn41_dp_restore60*r,enum dcn41_dp_modeset_stage stage){
 return r&&dcn41_dp_snapshot_valid(r->snap)&&(r->snap->profile_id==160u?
  dcn41_dp160_restore60_run(r,stage):dcn41_dp_restore60_run(r,stage));
}
