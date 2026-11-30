#include "dcn41_pair.h"
#include "dcn41_io.h"

int dcn41_pair03_flip(struct dcn41_dev *d,uint64_t mc,bool qualified,struct dcn41_pair_result *out)
{
    int rc; uint64_t a;
    if (!out) return DCN41_E_ARG;
    out->stage=0;out->mutation_possible=false;
    if (!dcn41_ready(d)) return DCN41_E_UNINIT;
    if (!qualified || d->hubp_power_gated[0] || d->hubp_power_gated[3]) return DCN41_E_STATE;
    if (!mc || (mc&255) || mc>=(1ull<<48) ||
        (d->scanout_hi && (mc<d->scanout_lo || mc>=d->scanout_hi)) ||
        (d->flip_exact_n && mc!=d->flip_exact[0] && (d->flip_exact_n<2 || mc!=d->flip_exact[1]))) return DCN41_E_ADDR;
    /* After this point an error is NOT a pre-write refusal; caller must latch/pin. */
    out->mutation_possible=true;out->stage=1;
    rc=dcn41_otg_lock(d,0);if(rc)return rc;
    out->stage=2;rc=dcn41_hubp_program_flip(d,0,mc,0,false,false);if(rc)return rc;
    out->stage=3;rc=dcn41_hubp_program_flip(d,3,mc,0,false,false);if(rc)return rc;
    /* Verify shadow writes before releasing the single group latch. */
    out->stage=4;rc=dcn41_hubp_read_primary_addr(d,0,&a);if(rc)return rc;if(a!=mc)return DCN41_E_READBACK;
    rc=dcn41_hubp_read_primary_addr(d,3,&a);if(rc)return rc;if(a!=mc)return DCN41_E_READBACK;
    out->stage=5;rc=dcn41_otg_unlock(d,0);if(rc)return rc;
    out->stage=6;return DCN41_OK; /* Submitted, NOT proof of latch/retirement. */
}

static int read_pair(struct dcn41_dev *d,struct dcn41_pair_sample *s)
{
    static const uint32_t pipes[2]={0,3};unsigned i;int rc;
    for(i=0;i<2;i++){
        rc=dcn41_hubp_is_flip_pending(d,pipes[i],&s->pending[i],&s->earliest[i]);if(rc)return rc;
        rc=dcn41_hubp_read_primary_addr(d,pipes[i],&s->current[i]);if(rc)return rc;
        if(!s->current[i] || !s->earliest[i] || s->current[i]>=(1ull<<48) || s->earliest[i]>=(1ull<<48))return DCN41_E_STATE;
    }
    return DCN41_OK;
}
int dcn41_pair03_sample(struct dcn41_dev *d,struct dcn41_pair_sample *out)
{
    unsigned attempt,i;int rc;uint32_t before,after;bool same;
    struct dcn41_pair_sample a={0},b={0};
    if(!out)return DCN41_E_ARG;
    *out=a;
    if(!dcn41_ready(d))return DCN41_E_UNINIT;
    if(d->hubp_power_gated[0] || d->hubp_power_gated[3])return DCN41_E_STATE;
    for(attempt=0;attempt<3;attempt++){
        rc=dcn41_otg_get_frame_count(d,0,&before);if(rc)return rc;
        rc=read_pair(d,&a);if(rc)return rc;
        rc=read_pair(d,&b);if(rc)return rc;
        rc=dcn41_otg_get_frame_count(d,0,&after);if(rc)return rc;
        same=before==after;
        for(i=0;i<2;i++)if(a.pending[i]!=b.pending[i] || a.current[i]!=b.current[i] || a.earliest[i]!=b.earliest[i])same=false;
        if(same){b.frame=after;b.valid=true;*out=b;return DCN41_OK;}
    }
    return DCN41_E_RACE;
}
