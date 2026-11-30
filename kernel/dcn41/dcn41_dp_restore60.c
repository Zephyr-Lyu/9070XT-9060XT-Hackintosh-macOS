#include "dcn41_dp_restore60.h"
#include "dcn41_dp_secondary.h"   /* 852 (H2) */
#ifndef DCN41_DP_MODESET_PROFILE_HEADER
#define DCN41_DP_MODESET_PROFILE_HEADER "dcn41_dp_modeset_profile.h"
#endif
#include DCN41_DP_MODESET_PROFILE_HEADER
#ifndef DCN41_DP_MODESET_ID
#define DCN41_DP_MODESET_ID 120u
#endif
static bool snapshot_profile(const struct dcn41_dp_modeset_snapshot*s){
 return s&&(s->profile_id==DCN41_DP_MODESET_ID ||
            (DCN41_DP_MODESET_ID==120u && s->profile_id==0u));
}
/* See dcn41_dp_restore60.h. Same checked-IO discipline as dcn41_dp_modeset.c: guard around every access, all-ones reads fail, a refused write
 * may still have landed (mutation_attempted), the first error latches. */
static bool fail(struct dcn41_dp_restore60 *r,unsigned error) {
 if(!r->faulted)r->first_error=error;
 r->faulted=true;return false;
}
static bool guard(struct dcn41_dp_restore60 *r) {
 if(r->faulted)return false;
 return r->io.guard(r->io.ctx,(enum dcn41_dp_modeset_stage)r->stage)||fail(r,DCN41_DP_R60_E_GUARD);
}
static bool clock_read(struct dcn41_dp_restore60 *r,uint64_t *t) {
 if(!guard(r))return false;
 *t=r->io.now_us(r->io.ctx);
 if(*t<r->last_us)return fail(r,DCN41_DP_R60_E_CLOCK);
 r->last_us=*t;return guard(r);
}
static bool rd(struct dcn41_dp_restore60 *r,unsigned segment,uint32_t offset,uint32_t *value) {
 if(!guard(r))return false;
 if(!r->io.read(r->io.ctx,segment,offset,value)||*value==UINT32_MAX)return fail(r,DCN41_DP_R60_E_READ);
 return guard(r);
}
static bool wr(struct dcn41_dp_restore60 *r,unsigned segment,uint32_t offset,uint32_t value) {
 if(!guard(r))return false;
 r->mutation_attempted=true;
 if(!r->io.write(r->io.ctx,segment,offset,value))return fail(r,DCN41_DP_R60_E_WRITE);
 return guard(r);
}
static bool poll(struct dcn41_dp_restore60 *r,const struct dcn41_dp_ms_step *p) {
 uint64_t start,now;unsigned tries=0;uint32_t value;
 if(!clock_read(r,&start))return false;
 for(;;) {
  if(!rd(r,p->segment,p->offset,&value)||!clock_read(r,&now))return false;
  if(now-start>p->timeout_us)return fail(r,DCN41_DP_R60_E_TIMEOUT);
  if((value&p->mask)==p->value)return true;
  if(now-start>=p->timeout_us||tries++>=p->timeout_us)return fail(r,DCN41_DP_R60_E_TIMEOUT);
  if(!guard(r))return false;
  if(!r->io.wait_us(r->io.ctx,1))return fail(r,DCN41_DP_R60_E_WAIT);
  if(!guard(r))return false;
 }
}
bool dcn41_dp_restore60_saved(const struct dcn41_dp_modeset_snapshot *s,uint32_t segment,uint32_t offset,uint32_t *value,uint32_t *mask) {
 if(!snapshot_profile(s)||!s->valid||s->count!=DCN41_DP_MS_SNAPSHOT_COUNT||!value||!mask)return false;
 for(unsigned i=0;i<DCN41_DP_MS_SNAPSHOT_COUNT;++i) {
  const struct dcn41_dp_ms_check *p=&dcn41_dp_ms_snapshot_regs[i];
  if(p->segment==segment&&p->offset==offset) { *value=s->value[i];*mask=p->mask;return true; }
 }
 return false;
}
/* Write `want` into the bits `bits` of one word (the rest kept) and verify them by readback. */
static bool put(struct dcn41_dp_restore60 *r,const struct dcn41_dp_ms_step *p,uint32_t bits,uint32_t want) {
 uint32_t old,observed;
 if(!rd(r,p->segment,p->offset,&old)||!wr(r,p->segment,p->offset,(old&~(bits|p->clear_mask))|(want&bits))||!rd(r,p->segment,p->offset,&observed))return false;
 return (observed&bits)==(want&bits)||fail(r,DCN41_DP_R60_E_VERIFY);
}
/* The forward steps of `stage` verbatim (BLANK / STOP): constant values, polls kept; surface-address kinds never occur in these stages. */
static bool forward_steps(struct dcn41_dp_restore60 *r,unsigned stage) {
 for(unsigned i=0;i<DCN41_DP_MS_STEPS_COUNT;++i) {
  const struct dcn41_dp_ms_step *p=&dcn41_dp_ms_steps[i];
  if(p->stage!=stage)continue;
  if(dcn41_dp_skip_row(p->segment,p->offset))continue;   /* 852 (H2) */
  r->step=i;
  if(p->kind==1) { if(!poll(r,p))return false;continue; }
  if(p->kind!=0)return fail(r,DCN41_DP_R60_E_ORDER);
  if(!put(r,p,p->mask,p->value))return false;
 }
 return true;
}
/* Every written word of `stage` back to its snapshot bits; reverse order unless `forward`; polls only when `polls`. */
static bool replay(struct dcn41_dp_restore60 *r,unsigned stage,bool forward,bool polls) {
 uint32_t v,m;
 for(unsigned i=0;i<DCN41_DP_MS_STEPS_COUNT;++i) {   /* refuse before any IO when a written word is not covered */
  const struct dcn41_dp_ms_step *p=&dcn41_dp_ms_steps[i];
  if(p->stage!=stage||p->kind==1||dcn41_dp_skip_row(p->segment,p->offset))continue;   /* 852 (H2): rows of the pipe that does not exist */
  if(!dcn41_dp_restore60_saved(r->snap,p->segment,p->offset,&v,&m)||(p->mask&~m))return fail(r,DCN41_DP_R60_E_SNAPSHOT);
 }
 for(unsigned k=0;k<DCN41_DP_MS_STEPS_COUNT;++k) {
  const unsigned i=forward?k:DCN41_DP_MS_STEPS_COUNT-1u-k;
  const struct dcn41_dp_ms_step *p=&dcn41_dp_ms_steps[i];
  if(p->stage!=stage||p->kind==1||dcn41_dp_skip_row(p->segment,p->offset))continue;
  r->step=i;
  if(!dcn41_dp_restore60_saved(r->snap,p->segment,p->offset,&v,&m)||!put(r,p,p->mask,v))return false;
 }
 if(polls)for(unsigned i=0;i<DCN41_DP_MS_STEPS_COUNT;++i) {
  const struct dcn41_dp_ms_step *p=&dcn41_dp_ms_steps[i];
  if(p->stage!=stage||p->kind!=1||dcn41_dp_skip_row(p->segment,p->offset))continue;
  r->step=i;if(!poll(r,p))return false;
 }
 return true;
}
#if DCN41_DP_MODESET_ID==160u
#define DP_SECONDARY_STATE struct dcn41_dp_restore60
#define DP_SECONDARY_VERIFY DCN41_DP_R60_E_VERIFY
#include "dcn41_dp160_secondary_lock.inc"
#undef DP_SECONDARY_STATE
#undef DP_SECONDARY_VERIFY
#endif
bool dcn41_dp_restore60_run(struct dcn41_dp_restore60 *r,enum dcn41_dp_modeset_stage stage) {
 if(!r||r->faulted||!r->io.read||!r->io.write||!r->io.wait_us||!r->io.now_us||!r->io.guard)return false;
 if(!snapshot_profile(r->snap)||!r->snap->valid||r->snap->count!=DCN41_DP_MS_SNAPSHOT_COUNT)return fail(r,DCN41_DP_R60_E_SNAPSHOT);
 if((unsigned)stage>=DCN41_DP_MS_STAGE_COUNT||r->next_stage!=(unsigned)stage)return fail(r,DCN41_DP_R60_E_ORDER);
 r->stage=(unsigned)stage;
 if(!guard(r))return false;
#if DCN41_DP_MODESET_ID==160u
 uint32_t secondary_selector=0;
 if(stage==DCN41_DP_MS_SECONDARY_SYNC&&!dcn41_dp_no_secondary&&!secondary_lock(r,&secondary_selector))return false;   /* 852 (H2) */
#endif
 bool ok;
 switch(stage) {
 case DCN41_DP_MS_BLANK: case DCN41_DP_MS_STOP: ok=forward_steps(r,(unsigned)stage);break;
 case DCN41_DP_MS_START_TG: ok=replay(r,(unsigned)stage,true,true);break;
 case DCN41_DP_MS_UNBLANK: ok=replay(r,(unsigned)stage,true,false);break;   /* DET-current polls belong to the 4K120 sizes */
 default: ok=replay(r,(unsigned)stage,false,false);break;
 }
 if(!ok||!guard(r))return false;
#if DCN41_DP_MODESET_ID==160u
 if(stage==DCN41_DP_MS_SECONDARY_SYNC&&!dcn41_dp_no_secondary&&!secondary_unlock(r,secondary_selector))return false;   /* 852 (H2) */
 if(stage==DCN41_DP_MS_UNBLANK){
  // Forward polls use7/5/7, so the return must check the saved allocation,
  // including actual SIZE_CURRENT, rather than replay those target polls.
  // roadmap-4k160 801 (live 800: this stage timed out, error 7, with DET3 = 0x703 still after 5 s): only DET0 (DP) and
  // DET2 (HDMI) belong to pipes that run at 60 Hz, and both latched (0x303). Pipe 3 is the second 160 Hz pipe; it is off
  // again at 60 Hz, so its restored request (SIZE 3) cannot latch: the boot state itself is SIZE 3 / CURRENT 0 (the
  // forward preflight requires exactly that for DET1 and DET3). Its SIZE word was already restored and verified by replay.
  const uint32_t offsets[2]={0x4bb,0x4bd};
  for(unsigned i=0;i<2;++i){
   if(dcn41_dp_skip_row(2,offsets[i]))continue;   /* 852 (H2): DET2 belongs to the second display's pipe */
   uint32_t saved=0,mask=0;
   if(!dcn41_dp_restore60_saved(r->snap,2,offsets[i],&saved,&mask)||(mask&31u)!=31u)
    return fail(r,DCN41_DP_R60_E_SNAPSHOT);
   const struct dcn41_dp_ms_step p={10,1,2,offsets[i],0x1f00,(saved&31u)<<8,0,100000};
   if(!poll(r,&p))return false;
  }
 }
#endif
 ++r->next_stage;return true;
}
