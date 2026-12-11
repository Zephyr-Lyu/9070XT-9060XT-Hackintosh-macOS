#include "dcn41_dp_stream.h"
#include "dcn41_dp_dyn_profile.h"
#include "dcn41_dp_stream_profile.h"
#include "dcn41_dp_target.h"
#include "dcn41_dp160_stream_target.h"
#include "dcn41_dp120_stream_target.h"
#include "dcn41_dp144_stream_target.h"
/* 835 (A3): target 1200 = the 4K120 + HDMI165 PAIR profile (its own MSA / VID values and the qualified 160 PPS). 120 stays the
 * legacy link-test target (stale PPS), 160 the 160 pair. */
/* 837 (A4): target 1440 = the 4K144 (143.85 Hz) + HDMI165 pair profile. */
#define T(name) (s->bound_target_hz==160u?DCN41_DP160_TARGET_##name:s->bound_target_hz==1200u?DCN41_DP120_TARGET_##name:s->bound_target_hz==1440u?DCN41_DP144_TARGET_##name:DCN41_DP_TARGET_##name)
bool dcn41_dp_stream_register(uint32_t offset,bool writing){
 if(offset==regDIG1_DIG_FE_CNTL)return !writing;
 switch(offset){
 case regDIG1_AFMT_CNTL:
 case regDIG1_DIG_FIFO_CTRL0:
 case regDP1_DP_DPHY_CNTL:
 case regDP1_DP_DPHY_INTERNAL_CTRL:
 case regDP1_DP_DPHY_PRBS_CNTL:
 case regDP1_DP_DPHY_SCRAM_CNTL:
 case regDP1_DP_DPHY_TRAINING_PATTERN_SEL:
 case regDP1_DP_GSP11_CNTL:
 case regDP1_DP_LINK_CNTL:
 case regDP1_DP_LINK_FRAMING_CNTL:
 case regDP1_DP_MSA_COLORIMETRY:
 case regDP1_DP_MSA_MISC:
 case regDP1_DP_MSA_TIMING_PARAM1:
 case regDP1_DP_MSA_TIMING_PARAM2:
 case regDP1_DP_MSA_TIMING_PARAM3:
 case regDP1_DP_MSA_TIMING_PARAM4:
 case regDP1_DP_MSA_VBID_MISC:
 case regDP1_DP_PIXEL_FORMAT:
 case regDP1_DP_SEC_CNTL:
 case regDP1_DP_SEC_CNTL2:
 case regDP1_DP_SEC_FRAMING4:
 case regDP1_DP_STEER_FIFO:
 case regDP1_DP_VID_M:
 case regDP1_DP_VID_N:
 case regDP1_DP_VID_STREAM_CNTL:
 case regDP1_DP_VID_TIMING:
 case regVPG1_VPG_GENERIC_PACKET_ACCESS_CTRL:
 case regVPG1_VPG_GENERIC_PACKET_DATA:
 case regVPG1_VPG_GENERIC_STATUS:
 case regVPG1_VPG_GSP_IMMEDIATE_UPDATE_CTRL:
 case regVPG1_VPG_MEM_PWR:   /* 792 */
  return true;
 default:return false;
 }
}
#define V(r,f,v) (((uint32_t)(v)<<r##__##f##__SHIFT)&r##__##f##_MASK)
#define M(r,f) r##__##f##_MASK
#define U(r,f,v) update(s,reg##r,M(r,f),V(r,f,v))
#define P(r,f,v,n) poll(s,reg##r,M(r,f),V(r,f,v),n)
static bool fail(struct dcn41_dp_stream*s,unsigned why){
 if(!s->faulted)s->first_error=why;
 s->faulted=true;return false;
}
static bool enter(struct dcn41_dp_stream*s){
 if(!s || s->faulted || !s->qualified || !s->io.read || !s->io.write ||
    !s->io.aux_read || !s->io.aux_write || !s->io.wait_us || !s->io.guard)return false;
 const unsigned hz=s->target_hz?s->target_hz:120u;
 if(s->custom_target){
  if(!s->custom_target->valid||hz<60u||hz>240u)return fail(s,14);
 }else{
  if(hz!=120u && hz!=160u && hz!=1200u && hz!=1440u)return fail(s,14);
 }
 if(s->bound_target_hz && s->bound_target_hz!=hz)return fail(s,14);
 s->bound_target_hz=hz;return true;
}
static bool rd(struct dcn41_dp_stream*s,uint32_t a,uint32_t*v){
 return (s->io.guard(s->io.ctx)&&s->io.read(s->io.ctx,a,v)&&*v!=0xffffffffu)||fail(s,1);
}
static bool wr(struct dcn41_dp_stream*s,uint32_t a,uint32_t v){
 if(!s->io.guard(s->io.ctx))return fail(s,2);
 s->mutation_attempted=true;
 return s->io.write(s->io.ctx,a,v)||fail(s,3);
}
static bool update(struct dcn41_dp_stream*s,uint32_t a,uint32_t m,uint32_t v){
 uint32_t old;return rd(s,a,&old)&&wr(s,a,(old&~m)|v);
}
static bool wait(struct dcn41_dp_stream*s,unsigned us){
 return (s->io.guard(s->io.ctx)&&s->io.wait_us(s->io.ctx,us))||fail(s,4);
}
static bool poll(struct dcn41_dp_stream*s,uint32_t a,uint32_t m,uint32_t want,unsigned tries){
 unsigned i;uint32_t v;
 for(i=0;i<=tries;i++){if(!rd(s,a,&v))return false;if((v&m)==want)return true;if(i<tries&&!wait(s,10))return false;}
 return fail(s,5);
}
static bool aw(struct dcn41_dp_stream*s,uint32_t a,uint8_t value){
 if(!s->io.guard(s->io.ctx))return fail(s,6);
 s->mutation_attempted=true;
 return s->io.aux_write(s->io.ctx,a,&value,1)||fail(s,7);
}
static bool ar(struct dcn41_dp_stream*s,uint32_t a,uint8_t*b,unsigned n){
 return (s->io.guard(s->io.ctx)&&s->io.aux_read(s->io.ctx,a,b,n))||fail(s,8);
}
bool dcn41_dp_stream_pattern(void*p,unsigned pattern){
 struct dcn41_dp_stream*s=p;
 if(!enter(s)||(pattern!=1&&pattern!=4)||s->link_ready)return false;
 s->stage=10;
 return wr(s,regDP1_DP_DPHY_TRAINING_PATTERN_SEL,pattern==1?0:3)&&
 U(DP1_DP_LINK_CNTL,DP_LINK_TRAINING_COMPLETE,0)&&U(DP1_DP_DPHY_CNTL,DPHY_BYPASS,0)&&U(DP1_DP_DPHY_PRBS_CNTL,DPHY_PRBS_EN,0);
}
/* SST 8b/10b training exit, identical for 4K120 and the 4K60 return. */
static bool exit_training(struct dcn41_dp_stream*s){
 uint8_t st[3];
 s->stage=20;
 /* SST8b10b sink training exit, then source video idle, external DP panel mode. */
 if(!aw(s,0x102,0)||!wr(s,regDP1_DP_DPHY_INTERNAL_CTRL,0))return false;
 if(!update(s,regDP1_DP_LINK_FRAMING_CNTL,
 M(DP1_DP_LINK_FRAMING_CNTL,DP_IDLE_BS_INTERVAL)|M(DP1_DP_LINK_FRAMING_CNTL,DP_VBID_DISABLE)|M(DP1_DP_LINK_FRAMING_CNTL,DP_VID_ENHANCED_FRAME_MODE),
 V(DP1_DP_LINK_FRAMING_CNTL,DP_IDLE_BS_INTERVAL,0x2000)|V(DP1_DP_LINK_FRAMING_CNTL,DP_VID_ENHANCED_FRAME_MODE,1))||
 !U(DP1_DP_DPHY_SCRAM_CNTL,DPHY_SCRAMBLER_BS_COUNT,0x1ff)||!U(DP1_DP_LINK_CNTL,DP_LINK_TRAINING_COMPLETE,1)||
 !U(DP1_DP_DPHY_CNTL,DPHY_BYPASS,0)||!U(DP1_DP_DPHY_PRBS_CNTL,DPHY_PRBS_EN,0)||!wait(s,5000)||!ar(s,0x202,st,3))return false;
 if((st[0]&0x77)!=0x77||(st[1]&0x77)!=0x77||!(st[2]&1)||st[0]==255||st[1]==255)return fail(s,9);
 return true;
}
bool dcn41_dp_stream_finish_training(struct dcn41_dp_stream*s,bool equalized){
 uint8_t st[1];
 if(!enter(s)||!equalized||s->link_ready||s->dsc_off)return false;
 if(!exit_training(s))return false;
 s->stage=21;
 if(!wait(s,7)||!U(DP1_DP_DPHY_CNTL,DPHY_FEC_EN,1)||!P(DP1_DP_DPHY_CNTL,DPHY_FEC_ACTIVE_STATUS,1,500)||!ar(s,0x280,st,1))return false;
 if(!(st[0]&1)||st[0]==255)return fail(s,10); /* FEC decode-enable detected */
 s->link_ready=true;return true;
}
bool dcn41_dp_stream_attributes(struct dcn41_dp_stream*s){
 uint32_t misc,route;
 if(!enter(s)||!s->link_ready||s->attributes_ready||s->dsc_off)return false;
 s->stage=30;
 if(!rd(s,regDIG1_DIG_FE_CNTL,&route))return false;
 if(route&M(DIG1_DIG_FE_CNTL,DIG_SOURCE_SELECT))return fail(s,11); /* OTG0 only */
 const struct dcn41_dp_stream_target*c=s->custom_target;
 const uint32_t msa_ht=c?c->msa_htotal:T(MSA_HTOTAL), msa_vt=c?c->msa_vtotal:T(MSA_VTOTAL);
 const uint32_t msa_hs=c?c->msa_hstart:T(MSA_HSTART), msa_vs=c?c->msa_vstart:T(MSA_VSTART);
 const uint32_t msa_hsw=c?c->msa_hsync:T(MSA_HSYNC), msa_hsp=c?c->msa_hsync_neg:T(MSA_HSYNC_NEG);
 const uint32_t msa_vsw=c?c->msa_vsync:T(MSA_VSYNC), msa_vsp=c?c->msa_vsync_neg:T(MSA_VSYNC_NEG);
 const uint32_t msa_hw=c?c->msa_hwidth:T(MSA_HWIDTH), msa_vh=c?c->msa_vheight:T(MSA_VHEIGHT);
 if(!update(s,regDP1_DP_PIXEL_FORMAT,
 M(DP1_DP_PIXEL_FORMAT,PIXEL_ENCODING_TYPE)|M(DP1_DP_PIXEL_FORMAT,UNCOMPRESSED_PIXEL_FORMAT)|M(DP1_DP_PIXEL_FORMAT,UNCOMPRESSED_COMPONENT_DEPTH)|M(DP1_DP_PIXEL_FORMAT,COMPRESSED_PIXEL_FORMAT),
 V(DP1_DP_PIXEL_FORMAT,PIXEL_ENCODING_TYPE,1)|V(DP1_DP_PIXEL_FORMAT,UNCOMPRESSED_COMPONENT_DEPTH,2))||
 !rd(s,regDP1_DP_MSA_MISC,&misc)||!wr(s,regDP1_DP_MSA_COLORIMETRY,V(DP1_DP_MSA_COLORIMETRY,DP_MSA_MISC0,0x40))||!wr(s,regDP1_DP_MSA_MISC,misc&~0xc0u)||
 !wr(s,regDP1_DP_MSA_TIMING_PARAM1,V(DP1_DP_MSA_TIMING_PARAM1,DP_MSA_HTOTAL,msa_ht)|V(DP1_DP_MSA_TIMING_PARAM1,DP_MSA_VTOTAL,msa_vt))||
 !wr(s,regDP1_DP_MSA_TIMING_PARAM2,V(DP1_DP_MSA_TIMING_PARAM2,DP_MSA_HSTART,msa_hs)|V(DP1_DP_MSA_TIMING_PARAM2,DP_MSA_VSTART,msa_vs))||
 /* enc1_stream_encoder_dp_set_stream_attribute: polarity bit set for a NEGATIVE sync (DisplayID 4K120 is -vsync). */
 !wr(s,regDP1_DP_MSA_TIMING_PARAM3,V(DP1_DP_MSA_TIMING_PARAM3,DP_MSA_HSYNCWIDTH,msa_hsw)|V(DP1_DP_MSA_TIMING_PARAM3,DP_MSA_HSYNCPOLARITY,msa_hsp)|
  V(DP1_DP_MSA_TIMING_PARAM3,DP_MSA_VSYNCWIDTH,msa_vsw)|V(DP1_DP_MSA_TIMING_PARAM3,DP_MSA_VSYNCPOLARITY,msa_vsp))||
 !wr(s,regDP1_DP_MSA_TIMING_PARAM4,V(DP1_DP_MSA_TIMING_PARAM4,DP_MSA_HWIDTH,msa_hw)|V(DP1_DP_MSA_TIMING_PARAM4,DP_MSA_VHEIGHT,msa_vh))||
 !U(DP1_DP_SEC_FRAMING4,DP_SST_SDP_SPLITTING,0))return false;
 s->attributes_ready=true;return true;
}
bool dcn41_dp_stream_pps_enable(struct dcn41_dp_stream*s){
 unsigned i,j;uint32_t word;
 if(!enter(s)||!s->attributes_ready||s->pps_ready||s->dsc_off)return false;
 s->stage=40;
 /* roadmap-4k160 792: Linux vpg31_poweron. The pre-OS state leaves the generic-packet memory forced into light sleep
  * (VPG_MEM_PWR 0x110: FORCE 1, PWR_STATE 1); packets written then are not kept, so the sink never gets a usable PPS.
  * Wake it before the PPS is loaded; the power state is polled (up to 5 ms) but a late report does not stop the stream. */
 {uint32_t pwr=0;unsigned n;
  if(!update(s,regVPG1_VPG_MEM_PWR,M(VPG1_VPG_MEM_PWR,VPG_GSP_MEM_LIGHT_SLEEP_DIS)|M(VPG1_VPG_MEM_PWR,VPG_GSP_LIGHT_SLEEP_FORCE),
      V(VPG1_VPG_MEM_PWR,VPG_GSP_MEM_LIGHT_SLEEP_DIS,1)))return false;
  for(n=0;n<500;n++){
   if(!rd(s,regVPG1_VPG_MEM_PWR,&pwr))return false;
   if(!(pwr&M(VPG1_VPG_MEM_PWR,VPG_GSP_MEM_PWR_STATE)))break;
   if(!wait(s,10))return false;
  }
 }
 if(!aw(s,0x160,1)||!U(DP1_DP_SEC_CNTL2,DP_SEC_GSP11_PPS,1)||!U(DIG1_AFMT_CNTL,AFMT_AUDIO_CLOCK_EN,1))return false;
 for(i=0;i<4;i++){
  if(!P(VPG1_VPG_GENERIC_STATUS,VPG_GENERIC_CONFLICT_OCCURED,0,50)||!U(VPG1_VPG_GENERIC_STATUS,VPG_GENERIC_CONFLICT_CLR,1)||
  !U(VPG1_VPG_GENERIC_PACKET_ACCESS_CTRL,VPG_GENERIC_DATA_INDEX,(11+i)*9)||!wr(s,regVPG1_VPG_GENERIC_PACKET_DATA,0x007f1000))return false;
  const unsigned char*pps=(s->custom_target&&s->custom_target->pps)?s->custom_target->pps:(s->custom_target?dcn41_dp160_stream_pps:s->bound_target_hz==160u?dcn41_dp160_stream_pps:s->bound_target_hz==1200u?dcn41_dp120_stream_pps:s->bound_target_hz==1440u?dcn41_dp144_stream_pps:dcn41_dp_stream_pps);
  for(j=0;j<32;j+=4){const unsigned char*b=pps+i*32+j;
   word=(uint32_t)b[0]|((uint32_t)b[1]<<8)|((uint32_t)b[2]<<16)|((uint32_t)b[3]<<24);
   if(!wr(s,regVPG1_VPG_GENERIC_PACKET_DATA,word))return false;
  }
  if(!update(s,regVPG1_VPG_GSP_IMMEDIATE_UPDATE_CTRL,1u<<(11+i),1u<<(11+i)))return false;
 }
 if(!U(DP1_DP_GSP11_CNTL,DP_SEC_GSP11_LINE_NUM,2)||
 !update(s,regDP1_DP_MSA_VBID_MISC,M(DP1_DP_MSA_VBID_MISC,DP_VBID6_LINE_REFERENCE)|M(DP1_DP_MSA_VBID_MISC,DP_VBID6_LINE_NUM),V(DP1_DP_MSA_VBID_MISC,DP_VBID6_LINE_NUM,3))||
 !U(DP1_DP_GSP11_CNTL,DP_SEC_GSP11_ENABLE,1)||!U(DP1_DP_SEC_CNTL,DP_SEC_STREAM_ENABLE,1))return false;
 s->pps_ready=true;return true;
}
/* Linux enc1_stream_encoder_dp_unblank order; the 4K120 values or the 4K60 profile's. */
static bool unblank_at(struct dcn41_dp_stream*s,uint32_t n,uint32_t m,uint32_t interval,uint32_t level){
 s->stage=50;
 if(!U(DP1_DP_VID_TIMING,DP_VID_M_N_GEN_EN,0)||!U(DP1_DP_VID_N,DP_VID_N,n)||!U(DP1_DP_VID_M,DP_VID_M,m)||
 !U(DP1_DP_VID_TIMING,DP_VID_N_INTERVAL,interval)||!U(DP1_DP_VID_TIMING,DP_VID_M_N_GEN_EN,1)||
 !U(DP1_DP_VID_STREAM_CNTL,DP_VID_STREAM_ENABLE,0)||!P(DP1_DP_VID_STREAM_CNTL,DP_VID_STREAM_STATUS,0,5000)||
 !U(DP1_DP_STEER_FIFO,DP_STEER_FIFO_RESET,1)||!wait(s,10)||!U(DP1_DP_STEER_FIFO,DP_STEER_FIFO_RESET,0)||!U(DP1_DP_STEER_FIFO,DP_STEER_FIFO_ENABLE,1)||
 !update(s,regDP1_DP_VID_STREAM_CNTL,M(DP1_DP_VID_STREAM_CNTL,DP_VID_STREAM_ENABLE)|M(DP1_DP_VID_STREAM_CNTL,DP_VID_STREAM_DIS_DEFER),
 V(DP1_DP_VID_STREAM_CNTL,DP_VID_STREAM_ENABLE,1)|V(DP1_DP_VID_STREAM_CNTL,DP_VID_STREAM_DIS_DEFER,2))||!wait(s,200)||
 /* roadmap-4k160 791: Linux setup_dio_stream_encoder -> set_input_mode(dio_se_pix_per_cycle) before enable_fifo. The same
  * pixels-per-cycle encoding as DP_VID_N_INTERVAL (2 -> 1, 4 -> 2, 8 -> 3, else 0): the OTG output mode is the DIG input mode. */
 !U(DIG1_DIG_FIFO_CTRL0,DIG_FIFO_OUTPUT_PIXEL_PER_CYCLE,interval)||
 !U(DIG1_DIG_FIFO_CTRL0,DIG_FIFO_READ_START_LEVEL,level)||!U(DIG1_DIG_FIFO_CTRL0,DIG_FIFO_RESET,1)||!P(DIG1_DIG_FIFO_CTRL0,DIG_FIFO_RESET_DONE,1,5000)||
 !U(DIG1_DIG_FIFO_CTRL0,DIG_FIFO_RESET,0)||!P(DIG1_DIG_FIFO_CTRL0,DIG_FIFO_RESET_DONE,0,5000)||!U(DIG1_DIG_FIFO_CTRL0,DIG_FIFO_ENABLE,1)||
 !wait(s,100)||!U(DP1_DP_VID_STREAM_CNTL,DP_VID_STREAM_ENABLE,1)||!P(DP1_DP_VID_STREAM_CNTL,DP_VID_STREAM_STATUS,1,5000))return false;
 s->enabled=true;return true; /* stream hardware active; NOT desktop/lifetime proof */
}
bool dcn41_dp_stream_unblank(struct dcn41_dp_stream*s){
 if(!enter(s)||!s->pps_ready||s->enabled||s->dsc_off)return false;
 if(s->custom_target)
  return unblank_at(s,s->custom_target->vid_n,s->custom_target->vid_m,s->custom_target->vid_n_interval,7);
 return unblank_at(s,T(VID_N),T(VID_M),1,7);
}
/* ---- manual 4K60 return (dormant, no caller). Every field the 4K120 stream / PPS code above wrote goes back to the profile's 4K60 value
 * (Linux v6.16 dcn30 enc3_dp_set_dsc_pps_info_packet(false), enc1_stream_encoder_stop_dp_info_packets, dp_set_dsc_on_rx(false), dcn401
 * dp_set_stream_attribute PIXEL_ENCODING_TYPE = DSC); each write is read back. VPG generic slots 11-14 keep the stale PPS bytes, inert with
 * GSP11 off. Linux disables DSC after the link; here it precedes dcn41_dp_stop because that stop refuses a compressed / secondary stream and
 * the sink still answers AUX in D0. */
#define PV(w,r,f) ((p->value[DCN41_DP_P60_##w]&M(r,f))>>r##__##f##__SHIFT)
static bool setv(struct dcn41_dp_stream*s,uint32_t a,uint32_t m,uint32_t v){
 uint32_t back;return update(s,a,m,v)&&rd(s,a,&back)&&((back&m)==(v&m)||fail(s,12));
}
#define S(r,f,v) setv(s,reg##r,M(r,f),V(r,f,v))
static bool aux_put(struct dcn41_dp_stream*s,uint32_t a,uint8_t v){
 uint8_t back=0xff;return aw(s,a,v)&&ar(s,a,&back,1)&&(back==v||fail(s,13));
}
static bool profile_ok(const struct dcn41_dp_profile60*p){return p&&p->valid&&dcn41_dp_profile60_bw_code(p->link_khz);}
bool dcn41_dp_stream_dsc_off60(struct dcn41_dp_stream*s,const struct dcn41_dp_profile60*p){
 uint32_t video;
 if(!enter(s)||!profile_ok(p)||s->dsc_off||s->link_ready||s->attributes_ready||s->pps_ready||s->enabled||s->mutation_attempted)return false;
 s->stage=60;
 if(!rd(s,regDP1_DP_VID_STREAM_CNTL,&video))return false;
 if((video&M(DP1_DP_VID_STREAM_CNTL,DP_VID_STREAM_ENABLE))&&
    (!update(s,regDP1_DP_VID_STREAM_CNTL,M(DP1_DP_VID_STREAM_CNTL,DP_VID_STREAM_DIS_DEFER),V(DP1_DP_VID_STREAM_CNTL,DP_VID_STREAM_DIS_DEFER,2))||
     !U(DP1_DP_VID_STREAM_CNTL,DP_VID_STREAM_ENABLE,0)))return false;
 if(!poll(s,regDP1_DP_VID_STREAM_CNTL,M(DP1_DP_VID_STREAM_CNTL,DP_VID_STREAM_ENABLE)|M(DP1_DP_VID_STREAM_CNTL,DP_VID_STREAM_STATUS),0,5000))return false;
 s->stage=61;
 if(!S(DP1_DP_GSP11_CNTL,DP_SEC_GSP11_ENABLE,0)||!S(DP1_DP_SEC_CNTL2,DP_SEC_GSP11_PPS,0)||!S(DP1_DP_SEC_CNTL,DP_SEC_STREAM_ENABLE,0)||
    !setv(s,regDP1_DP_PIXEL_FORMAT,M(DP1_DP_PIXEL_FORMAT,PIXEL_ENCODING_TYPE)|M(DP1_DP_PIXEL_FORMAT,COMPRESSED_PIXEL_FORMAT),0))return false;
 s->stage=62;
 if(!aux_put(s,0x160,0))return false;                                   /* sink DSC_ENABLE off */
 s->dsc_off=true;return true;
}
bool dcn41_dp_stream_finish_training60(struct dcn41_dp_stream*s,bool equalized){
 uint32_t dphy;
 if(!enter(s)||!equalized||!s->dsc_off||s->link_ready)return false;
 if(!exit_training(s))return false;
 s->stage=63;                                                            /* no FEC: dcn41_dp_stop cleared it, nothing sets it */
 if(!rd(s,regDP1_DP_DPHY_CNTL,&dphy))return false;
 if(dphy&(M(DP1_DP_DPHY_CNTL,DPHY_FEC_EN)|M(DP1_DP_DPHY_CNTL,DPHY_FEC_READY_SHADOW)|M(DP1_DP_DPHY_CNTL,DPHY_FEC_ACTIVE_STATUS)))return fail(s,14);
 s->link_ready=true;return true;
}
bool dcn41_dp_stream_attributes60(struct dcn41_dp_stream*s,const struct dcn41_dp_profile60*p){
 uint32_t route,back;uint8_t dsc=0xff;
 if(!enter(s)||!profile_ok(p)||!s->dsc_off||!s->link_ready||s->attributes_ready)return false;
 s->stage=64;
 if(!rd(s,regDIG1_DIG_FE_CNTL,&route))return false;
 if(route&M(DIG1_DIG_FE_CNTL,DIG_SOURCE_SELECT))return fail(s,11);    /* OTG0 only */
 const uint32_t pixel=M(DP1_DP_PIXEL_FORMAT,PIXEL_ENCODING_TYPE)|M(DP1_DP_PIXEL_FORMAT,UNCOMPRESSED_PIXEL_FORMAT)|
                      M(DP1_DP_PIXEL_FORMAT,UNCOMPRESSED_COMPONENT_DEPTH)|M(DP1_DP_PIXEL_FORMAT,COMPRESSED_PIXEL_FORMAT);
 static const struct { unsigned word; uint32_t reg; } whole[] = {
  {DCN41_DP_P60_MSA_COLORIMETRY,regDP1_DP_MSA_COLORIMETRY},{DCN41_DP_P60_MSA_MISC,regDP1_DP_MSA_MISC},
  {DCN41_DP_P60_MSA_TIMING_PARAM1,regDP1_DP_MSA_TIMING_PARAM1},{DCN41_DP_P60_MSA_TIMING_PARAM2,regDP1_DP_MSA_TIMING_PARAM2},
  {DCN41_DP_P60_MSA_TIMING_PARAM3,regDP1_DP_MSA_TIMING_PARAM3},{DCN41_DP_P60_MSA_TIMING_PARAM4,regDP1_DP_MSA_TIMING_PARAM4}};
 if(!setv(s,regDP1_DP_PIXEL_FORMAT,pixel,p->value[DCN41_DP_P60_PIXEL_FORMAT]))return false;
 for(unsigned i=0;i<sizeof whole/sizeof whole[0];i++){                /* the forward wrote these whole */
  if(!wr(s,whole[i].reg,p->value[whole[i].word])||!rd(s,whole[i].reg,&back))return false;
  if(back!=p->value[whole[i].word])return fail(s,12);
 }
 if(!S(DP1_DP_SEC_FRAMING4,DP_SST_SDP_SPLITTING,PV(SEC_FRAMING4,DP1_DP_SEC_FRAMING4,DP_SST_SDP_SPLITTING))||
    !S(DP1_DP_GSP11_CNTL,DP_SEC_GSP11_LINE_NUM,PV(GSP11_CNTL,DP1_DP_GSP11_CNTL,DP_SEC_GSP11_LINE_NUM))||
    !setv(s,regDP1_DP_MSA_VBID_MISC,M(DP1_DP_MSA_VBID_MISC,DP_VBID6_LINE_REFERENCE)|M(DP1_DP_MSA_VBID_MISC,DP_VBID6_LINE_NUM),p->value[DCN41_DP_P60_MSA_VBID_MISC])||
    !S(DIG1_AFMT_CNTL,AFMT_AUDIO_CLOCK_EN,PV(AFMT_CNTL,DIG1_AFMT_CNTL,AFMT_AUDIO_CLOCK_EN)))return false;
 s->stage=65;
 if(!ar(s,0x160,&dsc,1))return false;
 if(dsc&1)return fail(s,13);                                             /* the sink must still have DSC off */
 s->attributes_ready=true;return true;
}
bool dcn41_dp_stream_unblank60(struct dcn41_dp_stream*s,const struct dcn41_dp_profile60*p){
 if(!enter(s)||!profile_ok(p)||!s->dsc_off||!s->attributes_ready||s->pps_ready||s->enabled)return false;
 return unblank_at(s,PV(VID_N,DP1_DP_VID_N,DP_VID_N),PV(VID_M,DP1_DP_VID_M,DP_VID_M),PV(VID_TIMING,DP1_DP_VID_TIMING,DP_VID_N_INTERVAL),
                   PV(FIFO_CTRL0,DIG1_DIG_FIFO_CTRL0,DIG_FIFO_READ_START_LEVEL));
}
