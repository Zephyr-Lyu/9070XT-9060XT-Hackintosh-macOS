#include "dcn41_dp_training.h"
/* Protocol order checked against Linux v6.16 link_dp_training_8b_10b.c.
 * Deliberately narrower than Linux: direct sink/TPS4/common lanes only, no
 * fallback, no cleanup on error. Successful equalization is not video enable. */
static enum dcn41_dp_training_error fail(struct dcn41_dp_training_state *s,
                                        enum dcn41_dp_training_error error)
{
    if (!s->faulted) s->first_error=error;
    s->faulted=true;
    return error;
}
static bool lane_status(const uint8_t *p,unsigned bits)
{
    unsigned i;
    for(i=0;i<4;i++) if(((p[i/2] >> (4*(i%2))) & bits)!=bits)return false;
    return true;
}
static void adjustment(struct dcn41_dp_training_state *s)
{
    unsigned i;uint8_t v=0,p=0;
    for(i=0;i<4;i++) {
        uint8_t a=(s->status[4+i/2] >> (4*(i%2))) & 15;
        if((a&3)>v)v=a&3;
        if((a>>2)>p)p=a>>2;
    }
    if(p>3-v)p=3-v;
    s->voltage=v;s->preemphasis=p;
}
static uint8_t lane_byte(const struct dcn41_dp_training_state *s)
{
    return (uint8_t)(s->voltage | (s->preemphasis<<3) |
           (s->voltage==3 ? 4:0) | (s->preemphasis==3 ? 32:0));
}
enum dcn41_dp_training_error dcn41_dp_train_hbr3(
    const struct dcn41_dp_training_io *io,const struct dcn41_dp_training_config *c,
    struct dcn41_dp_training_state *s)
{
    unsigned phase,iteration,same=0,i;
    if(!s)return DCN41_DP_TRAIN_REFUSED;
    if(s->attempted || s->faulted || s->equalized)return DCN41_DP_TRAIN_BLOCKED;
    if(!io || !c || !c->qualified || !io->pattern || !io->lanes || !io->write ||
       !io->read || !io->wait || !io->healthy ||
       c->cr_wait_us<100 || c->cr_wait_us>64000 ||
       c->eq_wait_us<400 || c->eq_wait_us>64000 ||
       (c->eq_pattern!=0 && c->eq_pattern!=3 && c->eq_pattern!=4))return DCN41_DP_TRAIN_REFUSED;
    if(!io->healthy(io->ctx))return DCN41_DP_TRAIN_REFUSED;
    s->voltage=0;s->preemphasis=0;s->attempted=true;
    for(phase=0;phase<2;phase++) {
        s->stage=phase?20:10;s->iteration=0;
        if(!io->healthy(io->ctx))return fail(s,DCN41_DP_TRAIN_OWNER);
        if(!io->pattern(io->ctx,phase?(c->eq_pattern==3?3u:4u):1u))return fail(s,DCN41_DP_TRAIN_SOURCE);
        for(iteration=0;iteration<(phase?6u:100u);iteration++) {
            uint8_t packet[5];uint8_t old_voltage=s->voltage;
            s->iteration=iteration;s->stage=phase?21:11;
            if(!io->healthy(io->ctx))return fail(s,DCN41_DP_TRAIN_OWNER);
            if(!io->lanes(io->ctx,s->voltage,s->preemphasis))return fail(s,DCN41_DP_TRAIN_SOURCE);
            packet[0]=phase?(c->eq_pattern==3?0x23:7):0x21; /* TPS4 scrambling enabled; TPS1 / TPS3 scrambling disabled */
            for(i=1;i<5;i++)packet[i]=lane_byte(s);
            s->stage=phase?22:12;
            if(!io->healthy(io->ctx))return fail(s,DCN41_DP_TRAIN_OWNER);
            if(!io->write(io->ctx,iteration?0x103:0x102,packet+(iteration?1:0),iteration?4:5))
                return fail(s,DCN41_DP_TRAIN_AUX);
            s->stage=phase?23:13;
            if(!io->wait(io->ctx,phase?c->eq_wait_us:c->cr_wait_us))return fail(s,DCN41_DP_TRAIN_WAIT);
            if(!io->healthy(io->ctx))return fail(s,DCN41_DP_TRAIN_OWNER);
            s->stage=phase?24:14;
            if(!io->read(io->ctx,0x202,s->status,6))return fail(s,DCN41_DP_TRAIN_AUX);
            /* A disconnected/all-ones sample must never count as all lanes OK. */
            for(i=0;i<6 && s->status[i]==255;i++) {}
            if(i==6)return fail(s,DCN41_DP_TRAIN_AUX);
            if(phase) {
                if(!lane_status(s->status,1))return fail(s,DCN41_DP_TRAIN_CR_LOST);
                if(lane_status(s->status,7) && (s->status[2]&1)) {
                    s->stage=30;s->equalized=true;return DCN41_DP_TRAIN_OK;
                }
            } else {
                if(lane_status(s->status,1))break;
                if(s->voltage==3)return fail(s,DCN41_DP_TRAIN_CR);
            }
            adjustment(s);
            if(!phase) {
                same=s->voltage==old_voltage?same+1:0;
                if(same>=5)return fail(s,DCN41_DP_TRAIN_CR);
            }
        }
        if(iteration==(phase?6u:100u))return fail(s,phase?DCN41_DP_TRAIN_EQ:DCN41_DP_TRAIN_CR);
    }
    return fail(s,DCN41_DP_TRAIN_EQ);
}
