#include "dcn41_dp_modeset.h"
#include "dcn41_dp_secondary.h"   /* 852 (H2) */
#include "dcn41_dp_dyn_profile.h"
#ifndef DCN41_DP_MODESET_PROFILE_HEADER
#define DCN41_DP_MODESET_PROFILE_HEADER "dcn41_dp_modeset_profile.h"
#endif
#include DCN41_DP_MODESET_PROFILE_HEADER
#ifndef DCN41_DP_MODESET_ID
#define DCN41_DP_MODESET_ID 120u
#endif
_Static_assert(DCN41_DP_MS_SNAPSHOT_COUNT<=DCN41_DP_MS_SNAPSHOT_MAX,"snapshot capacity");
static bool fail(struct dcn41_dp_modeset *s,unsigned error) {
 if(!s->faulted)s->first_error=error;
 s->faulted=true;s->earned_qualifications=0;s->frontend_verified=false;s->pair_config_verified=false;
 s->qualifications&=DCN41_DP_MS_Q_EXTERNAL;return false;
}
static bool guard(struct dcn41_dp_modeset *s) {
 if(s->faulted)return false;
 return s->io.guard(s->io.ctx,(enum dcn41_dp_modeset_stage)s->stage)||fail(s,DCN41_DP_MS_E_GUARD);
}
static bool clock_read(struct dcn41_dp_modeset *s,uint64_t *t) {
 if(!guard(s))return false;
 *t=s->io.now_us(s->io.ctx);
 if(*t<s->last_us)return fail(s,DCN41_DP_MS_E_CLOCK);
 s->last_us=*t;return guard(s);
}
static bool rd(struct dcn41_dp_modeset *s,unsigned segment,uint32_t offset,uint32_t *value) {
 if(!guard(s))return false;
 if(!s->io.read(s->io.ctx,segment,offset,value)||*value==UINT32_MAX)return fail(s,DCN41_DP_MS_E_READ);
 return guard(s);
}
static bool wr(struct dcn41_dp_modeset *s,unsigned segment,uint32_t offset,uint32_t value) {
 if(!guard(s))return false;
 s->mutation_attempted=true; /* refusal may follow a physically accepted write */
 if(!s->io.write(s->io.ctx,segment,offset,value))return fail(s,DCN41_DP_MS_E_WRITE);
 return guard(s);
}
static bool poll(struct dcn41_dp_modeset *s,const struct dcn41_dp_ms_step *p) {
 uint64_t start,now;unsigned tries=0;uint32_t value;
 if(!clock_read(s,&start))return false;
 do {
  if(!rd(s,p->segment,p->offset,&value)||!clock_read(s,&now))return false;
  /* roadmap-4k160 782: a value observed inside the read is accepted before the clock is judged. Every guarded
   * read here costs tens of microseconds (live 781: the 10 us OTG2 lock wait timed out on its first, correct read). */
  if((value&p->mask)==p->value)return true;
  if(now-start>p->timeout_us)return fail(s,DCN41_DP_MS_E_TIMEOUT);
  if(now-start>=p->timeout_us||tries++>=p->timeout_us)return fail(s,DCN41_DP_MS_E_TIMEOUT);
  /* One-us source poll interval; the counter independently bounds a frozen clock. */
  if(!guard(s))return false;
  if(!s->io.wait_us(s->io.ctx,1))return fail(s,DCN41_DP_MS_E_WAIT);
  if(!guard(s))return false;
 } while(true);
}
unsigned dcn41_dp_modeset_snapshot_count(void) { return DCN41_DP_MS_SNAPSHOT_COUNT; }
uint32_t dcn41_dp_modeset_snapshot_mask(uint32_t segment,uint32_t offset) {
 for(unsigned i=0;i<DCN41_DP_MS_SNAPSHOT_COUNT;++i) {
  const struct dcn41_dp_ms_check *p=&dcn41_dp_ms_snapshot_regs[i];
  if(p->segment==segment&&p->offset==offset)return p->mask;
 }
 return 0;
}
bool dcn41_dp_modeset_snapshot_word(unsigned index,uint32_t *segment,uint32_t *offset,uint32_t *mask) {
 if(index>=DCN41_DP_MS_SNAPSHOT_COUNT||!segment||!offset||!mask)return false;
 const struct dcn41_dp_ms_check *p=&dcn41_dp_ms_snapshot_regs[index];
 *segment=p->segment;*offset=p->offset;*mask=p->mask;return true;
}
bool dcn41_dp_modeset_capture(struct dcn41_dp_modeset *s,struct dcn41_dp_modeset_snapshot *out) {
 uint32_t value;
 if(!s||!out)return false;
 out->valid=false;out->count=0;out->profile_id=DCN41_DP_MODESET_ID;
 if(s->faulted||s->mutation_attempted||s->next_stage||!(s->qualifications&DCN41_DP_MS_Q_OWNER)||!s->io.read||!s->io.guard)return false;
 s->stage=DCN41_DP_MS_BLANK;
 for(unsigned i=0;i<DCN41_DP_MS_SNAPSHOT_COUNT;++i) {
  const struct dcn41_dp_ms_check *p=&dcn41_dp_ms_snapshot_regs[i];s->step=i;
  if(!rd(s,p->segment,p->offset,&value))return false;
  out->value[i]=value&p->mask;++out->count;
 }
 if(!guard(s))return false;
 out->valid=true;return true;
}
static uint32_t expected_check_value(const struct dcn41_dp_modeset *s,
                                     const struct dcn41_dp_ms_check *words,
                                     const struct dcn41_dp_ms_check *p) {
 if(words==dcn41_dp_ms_checks&&p->segment==2u&&p->mask==0x00007fffu) {
  if(p->offset==0x1b2au) {
   if(s&&s->overlay&&s->overlay->boot_htotal_m1)return s->overlay->boot_htotal_m1;
   if(dcn41_dp_boot_htotal_m1)return dcn41_dp_boot_htotal_m1;
  } else if(p->offset==0x1b2fu) {
   if(s&&s->overlay&&s->overlay->boot_vtotal_m1)return s->overlay->boot_vtotal_m1;
   if(dcn41_dp_boot_vtotal_m1)return dcn41_dp_boot_vtotal_m1;
  }
 }
 return p->value;
}
static bool check_words(struct dcn41_dp_modeset *s,const struct dcn41_dp_ms_check *words,unsigned count) {
 uint32_t observed;
 for(unsigned i=0;i<count;++i) {
  const struct dcn41_dp_ms_check *p=&words[i];s->step=i;
  if(dcn41_dp_skip_row(p->segment,p->offset))continue;   /* 852 (H2): no second display, see dcn41_dp_secondary.h */
  const uint32_t exp=expected_check_value(s,words,p);
  /* Keep the precise register even when its read fails. */
  s->check_index=i;s->check_segment=p->segment;s->check_offset=p->offset;
  s->check_mask=p->mask;s->check_expected=exp;s->check_observed=UINT32_MAX;
  if(!rd(s,p->segment,p->offset,&observed)) {s->reason=p->reason;return false;}
  s->check_observed=observed;
  if((observed&p->mask)!=exp) {
   /* 827: see round_reuse. Preflight table only, exactly two rows. */
   if(s->round_reuse&&words==dcn41_dp_ms_checks&&
      ((p->segment==3u&&p->offset==0x4du&&p->mask==0x7u&&p->value==0x5u)||
       (p->segment==2u&&p->offset==0x4beu&&p->mask==0x1f00u&&p->value==0u))) {++s->round_tolerated;continue;}
   s->reason=p->reason;return fail(s,DCN41_DP_MS_E_VERIFY);
  }
 }
 return guard(s);
}
/* 0.0.996 (HDR stage 3): the read-only pre-checks accept a 10-bit desktop plane (SURFACE_PIXEL_FORMAT 10 where the profile reads 8, every
 * other bit equal) on the HUBP surface-config and DPP CNVC pixel-format rows: the same plane for a pre-check. The run itself starts after the
 * kext's format hold has put the plane(s) back to 8, and its own checks (check_words) stay exact. */
static bool fmt_row(const struct dcn41_dp_ms_check *p) {
 return p->segment==2u&&(p->offset==0x5e5u||p->offset==0x6c1u||p->offset==0x79du||p->offset==0x879u||
                         p->offset==0xccfu||p->offset==0xe3au||p->offset==0xfa5u||p->offset==0x1110u);
}
static uint32_t precheck_expected(const struct dcn41_dp_ms_check *p) {
 if(p->segment==2u&&p->mask==0x00007fffu) {
  if(p->offset==0x1b2au&&dcn41_dp_boot_htotal_m1)return dcn41_dp_boot_htotal_m1;
  if(p->offset==0x1b2fu&&dcn41_dp_boot_vtotal_m1)return dcn41_dp_boot_vtotal_m1;
 }
 return p->value;
}
static bool precheck_match(const struct dcn41_dp_ms_check *p,uint32_t v) {
 const uint32_t exp=precheck_expected(p);
 if((v&p->mask)==exp)return true;
 return fmt_row(p)&&(p->mask&0x7fu)==0x7fu&&(exp&0x7fu)==8u&&(v&0x7fu)==10u&&((v&p->mask&~0x7fu)==(exp&~0x7fu));
}
static bool precheck_dynamic(const struct dcn41_dp_ms_check *p) {
 return p->segment==2u&&(p->offset==0x1b89u||p->offset==0x613u||p->offset==0x8a7u);
}
int dcn41_dp_modeset_precheck(void *ctx,bool (*read)(void *,unsigned,uint32_t,uint32_t *),
                              struct dcn41_dp_ms_precheck *out) {
 if(!read||!out)return 0;
 for(unsigned i=0;i<DCN41_DP_MS_CHECKS_COUNT;++i) {
  const struct dcn41_dp_ms_check *p=&dcn41_dp_ms_checks[i];
  if(precheck_dynamic(p)||dcn41_dp_skip_row(p->segment,p->offset))continue;   /* 852 (H2) */
  uint32_t v=UINT32_MAX;
  const bool ok=read(ctx,p->segment,p->offset,&v);
  if(!ok||!precheck_match(p,v)) {
   out->index=i;out->segment=p->segment;out->reason=p->reason;out->offset=p->offset;
   out->mask=p->mask;out->expected=precheck_expected(p);out->observed=ok?v:UINT32_MAX;
   return (int)i;
  }
 }
 return -1;
}
/* roadmap-4k160 826: the same rows as dcn41_dp_modeset_precheck, but EVERY failing one (up to max) instead of the first. Reads only. */
unsigned dcn41_dp_modeset_precheck_all(void *ctx,bool (*read)(void *,unsigned,uint32_t,uint32_t *),
                                       struct dcn41_dp_ms_precheck *out,unsigned max) {
 unsigned failing=0;
 if(!read||(max&&!out))return 0;
 for(unsigned i=0;i<DCN41_DP_MS_CHECKS_COUNT;++i) {
  const struct dcn41_dp_ms_check *p=&dcn41_dp_ms_checks[i];
  if(precheck_dynamic(p)||dcn41_dp_skip_row(p->segment,p->offset))continue;   /* 852 (H2) */
  uint32_t v=UINT32_MAX;
  const bool ok=read(ctx,p->segment,p->offset,&v);
  if(!ok||!precheck_match(p,v)) {
   if(failing<max){out[failing].index=i;out[failing].segment=p->segment;out[failing].reason=p->reason;out[failing].offset=p->offset;
    out[failing].mask=p->mask;out[failing].expected=precheck_expected(p);out[failing].observed=ok?v:UINT32_MAX;}
   ++failing;
  }
 }
 return failing;
}
bool dcn41_dp_modeset_preflight(struct dcn41_dp_modeset *s) {
 if(!s||s->faulted||s->mutation_attempted||s->next_stage||
  !(s->qualifications&DCN41_DP_MS_Q_OWNER)||!s->io.read||!s->io.guard)return false;
 s->stage=DCN41_DP_MS_BLANK;
 s->qualifications&=DCN41_DP_MS_Q_EXTERNAL;s->earned_qualifications=0;
 s->preflight_done=false;s->frontend_verified=false;s->pair_config_verified=false;s->round_tolerated=0;
 if(!check_words(s,dcn41_dp_ms_checks,DCN41_DP_MS_CHECKS_COUNT))return false;
 /* Exact captured source native unity and actual bypass/current color modes;
  * target sampling uses Linux SCALING_444_BYPASS, not ambiguous mode1 filters.
  * Target writes are read back and pair_ready rechecks their final state. */
 s->earned_qualifications=DCN41_DP_MS_Q_PREFLIGHT;
 s->qualifications|=s->earned_qualifications;
 s->reason=DCN41_DP_MS_R_NONE;s->preflight_done=true;return true;
}
bool dcn41_dp_modeset_pair_ready(struct dcn41_dp_modeset *s) {
 if(!s||s->faulted||s->next_stage!=DCN41_DP_MS_STAGE_COUNT||!s->preflight_done||
  !s->frontend_verified||!s->io.read||!s->io.guard||
  (s->qualifications&DCN41_DP_MS_Q_PROGRAM)!=DCN41_DP_MS_Q_PROGRAM||
  (s->earned_qualifications&DCN41_DP_MS_Q_PREFLIGHT)!=DCN41_DP_MS_Q_PREFLIGHT)return false;
 s->stage=DCN41_DP_MS_UNBLANK;s->pair_config_verified=false;
 s->qualifications&=~(uint32_t)DCN41_DP_MS_Q_GROUP_LATCH;s->earned_qualifications&=~(uint32_t)DCN41_DP_MS_Q_GROUP_LATCH;
 if(!check_words(s,dcn41_dp_ms_pair_checks,DCN41_DP_MS_PAIR_CHECKS_COUNT))return false;
 s->reason=DCN41_DP_MS_R_NONE;s->pair_config_verified=true;
 s->earned_qualifications|=DCN41_DP_MS_Q_GROUP_LATCH;s->qualifications|=DCN41_DP_MS_Q_GROUP_LATCH;return true;
}
unsigned dcn41_dp_modeset_step_count(enum dcn41_dp_modeset_stage stage) {
 unsigned n=0;for(unsigned i=0;i<DCN41_DP_MS_STEPS_COUNT;++i)if(dcn41_dp_ms_steps[i].stage==(unsigned)stage)++n;
 return n;
}
uint32_t dcn41_dp_modeset_register_mask(enum dcn41_dp_modeset_stage stage,uint32_t segment,uint32_t offset,bool writing) {
 uint32_t mask=0;
#if DCN41_DP_MODESET_ID==160u
 if(stage==DCN41_DP_MS_SECONDARY_SYNC&&segment==2u){
  if(offset==0x1c89u)return writing?1u:0x101u;
  if(offset==0x1c90u)return 0x0e000000u;
 }
#endif
 if((unsigned)stage>=DCN41_DP_MS_STAGE_COUNT)return 0;
 for(unsigned i=0;i<DCN41_DP_MS_STEPS_COUNT;++i) {
  const struct dcn41_dp_ms_step *p=&dcn41_dp_ms_steps[i];
  if(p->stage==(unsigned)stage&&p->segment==segment&&p->offset==offset&&(!writing||p->kind!=1))mask|=p->mask|(writing?p->clear_mask:0);
 }
 if(!writing&&stage==DCN41_DP_MS_BLANK)for(unsigned i=0;i<DCN41_DP_MS_CHECKS_COUNT;++i) {
  const struct dcn41_dp_ms_check *p=&dcn41_dp_ms_checks[i];
  if(p->segment==segment&&p->offset==offset)mask|=p->mask;
 }
 if(!writing&&stage==DCN41_DP_MS_UNBLANK)for(unsigned i=0;i<DCN41_DP_MS_PAIR_CHECKS_COUNT;++i) {
  const struct dcn41_dp_ms_check *p=&dcn41_dp_ms_pair_checks[i];
  if(p->segment==segment&&p->offset==offset)mask|=p->mask;
 }
 return mask;
}
#if DCN41_DP_MODESET_ID==160u
#define DP_SECONDARY_STATE struct dcn41_dp_modeset
#define DP_SECONDARY_VERIFY DCN41_DP_MS_E_VERIFY
#include "dcn41_dp160_secondary_lock.inc"
#undef DP_SECONDARY_STATE
#undef DP_SECONDARY_VERIFY
#endif
bool dcn41_dp_modeset_run(struct dcn41_dp_modeset *s,enum dcn41_dp_modeset_stage stage) {
 uint32_t old,value,observed;
 if(!s||s->faulted||(s->qualifications&DCN41_DP_MS_Q_EXTERNAL)!=DCN41_DP_MS_Q_EXTERNAL||
  !s->io.read||!s->io.write||!s->io.wait_us||!s->io.now_us||!s->io.guard)return false;
 if(s->overlay&&!dcn41_dp_dyn_valid(s->overlay))return false;
 /* Exact full-pitch native surface; arithmetic cannot overflow this48-bit range. */
 if(!s->surface_mc||(s->surface_mc&255u)||s->surface_mc>=(1ull<<48)||
  s->allocation_bytes<3840ull*2160ull*4ull||s->allocation_bytes>(1ull<<48)-s->surface_mc)return false;
 if((unsigned)stage>=DCN41_DP_MS_STAGE_COUNT||s->next_stage!=(unsigned)stage)return fail(s,DCN41_DP_MS_E_ORDER);
 s->stage=(unsigned)stage;
 if(!guard(s))return false;
 if(stage==DCN41_DP_MS_BLANK&&!dcn41_dp_modeset_preflight(s))return false;
 if(!s->preflight_done||(s->earned_qualifications&DCN41_DP_MS_Q_PREFLIGHT)!=DCN41_DP_MS_Q_PREFLIGHT||
  (s->qualifications&DCN41_DP_MS_Q_PROGRAM)!=DCN41_DP_MS_Q_PROGRAM)return fail(s,DCN41_DP_MS_E_GUARD);
 if(stage==DCN41_DP_MS_UNBLANK&&!s->frontend_verified)return fail(s,DCN41_DP_MS_E_GUARD);
#if DCN41_DP_MODESET_ID==160u
 uint32_t secondary_selector=0;
 if(stage==DCN41_DP_MS_SECONDARY_SYNC&&!dcn41_dp_no_secondary&&!secondary_lock(s,&secondary_selector))return false;   /* 852 (H2) */
#endif
 for(unsigned i=0;i<DCN41_DP_MS_STEPS_COUNT;++i) {
  const struct dcn41_dp_ms_step *p=&dcn41_dp_ms_steps[i];
  if(p->stage!=(unsigned)stage)continue;
  if(dcn41_dp_skip_row(p->segment,p->offset))continue;   /* 852 (H2): rows of the pipe that does not exist */
  s->step=i;
  if(p->kind==1) { if(!poll(s,p))return false;continue; }
  value=p->value;
  if(p->kind==0&&s->overlay) {
   uint32_t ov_val=0;
   if(dcn41_dp_dyn_lookup(s->overlay,p->stage,p->segment,p->offset,p->mask,&ov_val))value=ov_val;
  }
  if(p->kind==2)value=(uint32_t)(s->surface_mc>>32);
  else if(p->kind==3)value=(uint32_t)s->surface_mc;
  if(!rd(s,p->segment,p->offset,&old)||!wr(s,p->segment,p->offset,(old&~(p->mask|p->clear_mask))|(value&p->mask))||
   !rd(s,p->segment,p->offset,&observed))return false;
  if((observed&p->mask)!=(value&p->mask))return fail(s,DCN41_DP_MS_E_VERIFY);
 }
#if DCN41_DP_MODESET_ID==160u
 if(stage==DCN41_DP_MS_SECONDARY_SYNC&&!dcn41_dp_no_secondary&&!secondary_unlock(s,secondary_selector))return false;   /* 852 (H2) */
#endif
 if(!guard(s))return false;
 if(stage==DCN41_DP_MS_FRONTEND)s->frontend_verified=true;
 ++s->next_stage;return true;
}
