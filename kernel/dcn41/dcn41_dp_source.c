#include "dcn41_dp_source.h"
/* Sources: dcn10_link_encoder enable_dp_output/enc1_configure_encoder;
 * link_dp_phy enable_link_phy/set_fec_ready; link_dp_training configure coding
 * and link settings. Profile is fixed to the saved ASUS direct DP connection.
 * Every hardware callback is checked; any uncertain mutation is terminal. */
enum { FE=0x21b7, FECLK=0x21b8, FEEN=0x21b9, BECLK=0x21df, BE=0x21e0, BEEN=0x21e1,
       CONFIG=0x2245, VIDEO=0x2246, DPHY=0x2251, SCRAM=0x2258 };
bool dcn41_dp_source_register(uint32_t a,bool writing){
 /* 781: BE = connect_dig_be_to_fe. 784: FECLK/FEEN = enc401_stream_encoder_enable, BECLK = link encoder setup clock */
 if(writing)return a==BE||a==FECLK||a==FEEN||a==BECLK||a==CONFIG||a==DPHY||a==SCRAM;
 return a==FE||a==FECLK||a==FEEN||a==BECLK||a==BE||a==BEEN||a==VIDEO||a==CONFIG||a==DPHY||a==SCRAM;
}
int dcn41_dp_source_enable_packet_at(uint8_t skip_ssc,uint32_t symbol_khz,struct dcn41_dmub_cmd *out){
 if(!out||skip_ssc>1||!dcn41_dp_profile60_bw_code(symbol_khz))return DCN41_E_ARG;
 dcn41_dmub_build_transmitter_control(out,1,1,0,4,symbol_khz,2,0,0,0xf4,skip_ssc);
 return DCN41_OK;
}
int dcn41_dp_source_enable_packet(uint8_t skip_ssc,struct dcn41_dmub_cmd *out){
 return dcn41_dp_source_enable_packet_at(skip_ssc,810000,out);
}
static bool healthy(struct dcn41_dp_source*s){return !s->faulted&&!s->phy->poisoned&&!s->link->aux.poisoned&&s->guard(s->ctx)&&s->phy->guard(s->phy->ctx);}
/* roadmap-4k160 783: 10 ms -> 100 ms. Each guarded read costs tens of microseconds (live 781/782), and the PHY
 * enable (PLL lock at HBR3) runs inside the DMUB; waiting longer for its completion is the only effect. */
static bool within_deadline(struct dcn41_dp_source*s,uint64_t start){
 uint64_t n=s->phy->now_us(s->phy->ctx);s->diag.now_us=n;
 return n>=start&&n-start<100000&&healthy(s);
}
static bool why(struct dcn41_dp_source*s,unsigned reason){if(!s->diag.reason)s->diag.reason=reason;return false;}
static bool fault(struct dcn41_dp_source*s,unsigned why){
 if(!s->diag.reason)s->diag.reason=why;
 if(!s->faulted)s->first_error=why;
 s->faulted=true;
 if(!s->phy->poisoned)s->phy->first_error=DCN41_E_HW;
 s->phy->poisoned=true;return false;
}
static bool read(struct dcn41_dp_source*s,uint32_t a,uint32_t*v){
 s->diag.reg=a;s->diag.value=0xffffffffu;
 if(!(healthy(s)&&s->read(s->ctx,a,v)))return false;
 s->diag.value=*v;return *v!=0xffffffffu;
}
static bool write(struct dcn41_dp_source*s,uint32_t a,uint32_t v){return healthy(s)&&s->write(s->ctx,a,v);}
static bool route_stopped(struct dcn41_dp_source*s){
 uint32_t v;
 /* Fixed routed, clock-enabled DP SST precondition. These bit checks neither
  * measure clock frequency nor establish AUX pinmux/PHY/SSC ownership. */
 /* 783: the same checks, each with its own diag reason */
 if(!read(s,FE,&v)||(v&7))return why(s,20);
 if(!read(s,FECLK,&v)||(v&0x37u)!=0x10u)return why(s,21);
 if(!read(s,FEEN,&v)||!(v&1))return why(s,22);
 if(!read(s,BECLK,&v)||(v&0x37u)!=0x10u)return why(s,23);
 if(!read(s,BE,&v)||((v&0x70007f00u)!=0x10000200u&&(v&0x70007f00u)!=0x10000000u))return why(s,24);
 if(!read(s,BEEN,&v)||(v&1))return why(s,25);
 if(!read(s,VIDEO,&v)||(v&0x10001u))return why(s,26);
 if(!read(s,DPHY,&v)||(v&0x50u))return why(s,27); /* FEC enable AND active must be clear */
 return true;
}
static bool update_verified(struct dcn41_dp_source*s,uint32_t a,uint32_t mask,uint32_t bits){
 uint32_t v;if(!read(s,a,&v)||!write(s,a,(v&~mask)|bits)||!read(s,a,&v))return false;
 return (v&mask)==bits;
}
static bool aux_set(struct dcn41_dp_source*s,uint32_t a,uint8_t v){
 uint8_t out=v,back=0;s->diag.reg=0x80000000u|a;s->diag.value=v;
 if(!healthy(s)||dcn41_aux1_transfer(&s->link->aux_io,&s->link->aux,true,true,a,&out,1)!=DCN41_AUX_OK)return false;
 return healthy(s)&&dcn41_aux1_transfer(&s->link->aux_io,&s->link->aux,true,false,a,&back,1)==DCN41_AUX_OK&&back==v;
}
static bool enable(struct dcn41_dp_source*s,uint32_t symbol_khz){
 struct dcn41_dp_phy*p=s->phy;struct dcn41_dmub_ring*r=p->ring;
 struct dcn41_dmub_state current;struct dcn41_dmub_cmd packet;unsigned i;int rc;
 uint32_t old=r->wptr;uint64_t start=p->now_us(p->ctx);s->diag.start_us=start;
 if(dcn41_dp_source_enable_packet_at(p->skip_ssc,symbol_khz,&packet)!=DCN41_OK)return why(s,30);
 if(!dcn41_dmub_ring_room(r,64u))return why(s,31);   /* 832: wraps when ring->wrap_ok */
 if(!healthy(s)||dcn41_dmub_probe(r->dev,&current)!=DCN41_OK||
    current.verdict!=DCN41_DMUB_ALIVE_IDLE||current.ring_addr!=r->ring_addr||
    current.inbox1_size!=r->capacity||current.inbox1_wptr!=old||current.inbox1_rptr!=old)return why(s,32);
 if(!within_deadline(s,start))return why(s,33);
 p->mutation_attempted=true;
 s->diag.submit_rc=rc=dcn41_dmub_ring_submit(r,&packet);if(rc!=DCN41_OK)return why(s,34);
 for(i=0;i<1000;i++){
  if(!within_deadline(s,start))return why(s,35);
  s->diag.wait_rc=rc=dcn41_dmub_ring_wait_idle(r,1);s->diag.waits=i+1;if(rc==DCN41_OK)break;if(rc!=DCN41_E_TIMEOUT)return why(s,36);
 }
 if(i>=1000)return why(s,37);
 if(!within_deadline(s,start))return why(s,35);
 return p->consumed(p->ctx,old,r->wptr)||why(s,38);
}
/* fec: the 4K120 path (sink FEC_READY + DPHY FEC_READY_SHADOW). Without it (4K60 return) the sink's FEC_READY is written 0 and read back
 * and the source's FEC bits must already be clear (dcn41_dp_stop cleared them); nothing else differs but the rate. */
static bool prepare(struct dcn41_dp_source*s,uint32_t symbol_khz,bool fec){
 uint32_t v;const uint8_t bw=dcn41_dp_profile60_bw_code(symbol_khz);
 if(!s||!s->phy||!s->link||!s->qualified||!s->stop||!s->stop->started||s->stop->stage!=6||!s->stop->complete||s->stop->faulted||s->stop->consumed||
    s->stop->phy!=s->phy||s->stop->link!=s->link||s->stop->ctx!=s->ctx||
    s->stop->read!=s->read||s->stop->write!=s->write||s->stop->guard!=s->guard||s->started||s->faulted||s->ready||
    !s->read||!s->write||!s->guard||!s->phy->route_qualified||!s->phy->ring||!s->phy->ring->dev||
    !s->phy->guard||!s->phy->consumed||!s->phy->now_us||s->phy->skip_ssc>1||
    !s->link->aux_io.read||!s->link->aux_io.write||!s->link->aux_io.guard||!s->link->aux_io.delay_us||
    s->link->training.attempted||!bw||!healthy(s))return s?why(s,1):false;
 s->started=true;s->stop->consumed=true;s->stage=1;
 /* roadmap-4k160 784: Linux link_set_dpms_on -> enable_stream -> setup_dio_stream_encoder, BEFORE enable_link:
  *   dcn10_link_encoder_connect_dig_be_to_fe(true): REG_UPDATE(DIG_BE_CNTL, DIG_FE_SOURCE_SELECT, BIT(fe)) (781)
  *   enc401_stream_encoder_enable(DP SST): REG_UPDATE(DIG_FE_CLK_CNTL, DIG_FE_MODE, 0);
  *     REG_UPDATE(DIG_FE_CLK_CNTL, DIG_FE_CLK_EN, 1); REG_UPDATE(DIG_FE_EN_CNTL, DIG_FE_ENABLE, 1)
  * The VBIOS transmitter DISABLE left DIG_FE_CLK_CNTL = 0 (live 783: boot 0xc10). If it also gated the BE clock,
  * restore dcn401_link_encoder_setup's DP SST clock part (DIG_BE_MODE 0, DIG_BE_CLK_EN 1); DIG_BE_ENABLE stays
  * with the VBIOS ENABLE. Then the unchanged route_stopped observation. */
 if(!update_verified(s,BE,0x7f00u,0x200u))return fault(s,7);
 if(!update_verified(s,FECLK,0x7u,0u)||!update_verified(s,FECLK,0x10u,0x10u))return fault(s,8);
 if(!update_verified(s,FEEN,1u,1u))return fault(s,9);
 if(!read(s,BECLK,&v))return fault(s,13);
 if((v&0x17u)!=0x10u&&(!update_verified(s,BECLK,0x7u,0u)||!update_verified(s,BECLK,0x10u,0x10u)))return fault(s,13);
 if(!route_stopped(s))return fault(s,14);
 /* Linux REG_SET from0 for DP_CONFIG; masked preservation is NOT upstream. */
 if(!write(s,CONFIG,3)||!read(s,CONFIG,&v)||v!=3)return fault(s,10);
 if(!update_verified(s,SCRAM,0x10,0x10))return fault(s,11);
 if(!route_stopped(s))return fault(s,12);
 s->stage=2;if(!enable(s,symbol_khz))return fault(s,2);
 s->stage=3;
 /* D0 and exit old training precede FEC ready; no D3/disable path. */
 if(!aux_set(s,0x600,1)||!aux_set(s,0x102,0))return fault(s,3);
 s->stage=4;
 if(fec?(!aux_set(s,0x120,1)||!update_verified(s,DPHY,0x20,0x20)):(!aux_set(s,0x120,0)||!read(s,DPHY,&v)||(v&0x70u)))return fault(s,4);
 s->stage=5;
 if(!aux_set(s,0x108,1)||!aux_set(s,0x107,0x10)||!aux_set(s,0x101,0x84)||!aux_set(s,0x100,bw))return fault(s,5);
 s->stage=6;s->ready=true;return true;
}
bool dcn41_dp_source_prepare(struct dcn41_dp_source*s){return prepare(s,810000,true);}
bool dcn41_dp_source_prepare60(struct dcn41_dp_source*s,const struct dcn41_dp_profile60*p){
 return p&&p->valid&&dcn41_dp_profile60_bw_code(p->link_khz)&&prepare(s,p->link_khz,false);
}
