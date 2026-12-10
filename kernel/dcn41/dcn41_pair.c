#include "dcn41_pair.h"
#include "dcn41_io.h"

/* Option 4, stage 3: any ODM pair. `otg` = the timing generator whose group update lock covers both HUBPs, `pa` = the left half's
 * pipe, `pb` = the right half's. The 4K as the main display is {0, 0, 3} (dcn41_pair03_*); as the second display {1, 1, 3}. */
static bool pair_ok(uint32_t otg,uint32_t pa,uint32_t pb)
{
    return otg<DCN41_NUM_PIPES && pa<DCN41_NUM_PIPES && pb<DCN41_NUM_PIPES && pa!=pb;
}
int dcn41_pair_flip(struct dcn41_dev *d,uint32_t otg,uint32_t pa,uint32_t pb,uint64_t mc,bool qualified,struct dcn41_pair_result *out)
{
    int rc; uint64_t a;
    if (!out) return DCN41_E_ARG;
    out->stage=0;out->mutation_possible=false;
    if (!pair_ok(otg,pa,pb)) return DCN41_E_ARG;
    if (!dcn41_ready(d)) return DCN41_E_UNINIT;
    if (!qualified || d->hubp_power_gated[pa] || d->hubp_power_gated[pb]) return DCN41_E_STATE;
    if (!mc || (mc&255) || mc>=(1ull<<48) ||
        (d->scanout_hi && (mc<d->scanout_lo || mc>=d->scanout_hi)) ||
        (d->flip_exact_n && mc!=d->flip_exact[0] && (d->flip_exact_n<2 || mc!=d->flip_exact[1]))) return DCN41_E_ADDR;
    /* After this point an error is NOT a pre-write refusal; caller must latch/pin. */
    out->mutation_possible=true;out->stage=1;
    rc=dcn41_otg_lock(d,otg);if(rc)return rc;
    out->stage=2;rc=dcn41_hubp_program_flip(d,pa,mc,0,false,false);if(rc)return rc;
    out->stage=3;rc=dcn41_hubp_program_flip(d,pb,mc,0,false,false);if(rc)return rc;
    /* Verify shadow writes before releasing the single group latch. */
    out->stage=4;rc=dcn41_hubp_read_primary_addr(d,pa,&a);if(rc)return rc;if(a!=mc)return DCN41_E_READBACK;
    rc=dcn41_hubp_read_primary_addr(d,pb,&a);if(rc)return rc;if(a!=mc)return DCN41_E_READBACK;
    out->stage=5;rc=dcn41_otg_unlock(d,otg);if(rc)return rc;
    out->stage=6;return DCN41_OK; /* Submitted, NOT proof of latch/retirement. */
}
int dcn41_pair03_flip(struct dcn41_dev *d,uint64_t mc,bool qualified,struct dcn41_pair_result *out)
{
    return dcn41_pair_flip(d,0,0,3,mc,qualified,out);
}

static int read_pair(struct dcn41_dev *d,uint32_t pa,uint32_t pb,struct dcn41_pair_sample *s)
{
    const uint32_t pipes[2]={pa,pb};unsigned i;int rc;
    for(i=0;i<2;i++){
        rc=dcn41_hubp_is_flip_pending(d,pipes[i],&s->pending[i],&s->earliest[i]);if(rc)return rc;
        rc=dcn41_hubp_read_primary_addr(d,pipes[i],&s->current[i]);if(rc)return rc;
        if(!s->current[i] || !s->earliest[i] || s->current[i]>=(1ull<<48) || s->earliest[i]>=(1ull<<48))return DCN41_E_STATE;
    }
    return DCN41_OK;
}
int dcn41_pair_sample(struct dcn41_dev *d,uint32_t otg,uint32_t pa,uint32_t pb,struct dcn41_pair_sample *out)
{
    unsigned attempt,i;int rc;uint32_t before,after;bool same;
    struct dcn41_pair_sample a={0},b={0};
    if(!out)return DCN41_E_ARG;
    *out=a;
    if(!pair_ok(otg,pa,pb))return DCN41_E_ARG;
    if(!dcn41_ready(d))return DCN41_E_UNINIT;
    if(d->hubp_power_gated[pa] || d->hubp_power_gated[pb])return DCN41_E_STATE;
    for(attempt=0;attempt<3;attempt++){
        rc=dcn41_otg_get_frame_count(d,otg,&before);if(rc)return rc;
        rc=read_pair(d,pa,pb,&a);if(rc)return rc;
        rc=read_pair(d,pa,pb,&b);if(rc)return rc;
        rc=dcn41_otg_get_frame_count(d,otg,&after);if(rc)return rc;
        same=before==after;
        for(i=0;i<2;i++)if(a.pending[i]!=b.pending[i] || a.current[i]!=b.current[i] || a.earliest[i]!=b.earliest[i])same=false;
        if(same){b.frame=after;b.valid=true;*out=b;return DCN41_OK;}
    }
    return DCN41_E_RACE;
}
int dcn41_pair03_sample(struct dcn41_dev *d,struct dcn41_pair_sample *out)
{
    return dcn41_pair_sample(d,0,0,3,out);
}
