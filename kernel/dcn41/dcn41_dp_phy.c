#include "dcn41_dp_phy.h"
int dcn41_dp_phy_packet_at(uint8_t voltage,uint8_t preemphasis,uint8_t skip_ssc,uint32_t symbol_khz,
                          struct dcn41_dmub_cmd *out)
{
 if(!out||voltage>3||preemphasis>3||voltage+preemphasis>3||skip_ssc>1||
    (symbol_khz!=540000u&&symbol_khz!=810000u))return DCN41_E_ARG;
 /* dcn10's zero-initialized bp_transmitter_control leaves signal/HPO at0.
  * DCE110+ helper always emits digfe_sel0 (routing is programmed separately).
  * dplaneset contains VS/PE only, not sink MAX_* flags. HBR3 link clock810MHz. */
 dcn41_dmub_build_transmitter_control(out,1,11,(uint8_t)(voltage|(preemphasis<<3)),4,
                                     symbol_khz,2,0,0x13,0xf6,skip_ssc);
 return DCN41_OK;
}
int dcn41_dp_phy_packet(uint8_t voltage,uint8_t preemphasis,uint8_t skip_ssc,
                       struct dcn41_dmub_cmd *out)
{
 return dcn41_dp_phy_packet_at(voltage,preemphasis,skip_ssc,810000u,out);
}
static bool poison(struct dcn41_dp_phy *p,int error){
 if(!p->poisoned)p->first_error=error;
 p->poisoned=true;return false;
}
/* roadmap-4k160 785: 10 ms -> 100 ms for the four VS/PE packets. Each packet is preceded by a 27-register DMUB
 * probe whose every read runs the owner guard (tens of microseconds each, live 781-784); the only effect is a
 * longer wait for the DMUB to consume the packets. */
static bool active(struct dcn41_dp_phy *p,uint64_t start){
 uint64_t now=p->now_us(p->ctx);
 return now>=start&&now-start<100000&&p->guard(p->ctx);
}
bool dcn41_dp_phy_lanes(void *opaque,uint8_t voltage,uint8_t preemphasis)
{
 struct dcn41_dp_phy *p=opaque;struct dcn41_dmub_cmd packet;uint64_t start;
 unsigned i;int rc;
 if(!p||p->poisoned||!p->route_qualified||!p->ring||!p->ring->dev||
    !p->guard||!p->consumed||!p->now_us||
    dcn41_dp_phy_packet_at(voltage,preemphasis,p->skip_ssc,p->symbol_khz?p->symbol_khz:810000u,&packet)!=DCN41_OK)return false;
 if(!p->guard(p->ctx))return false;
 /* No wrap with the pre-OS firmware (GOP ring-variable convention). 832: the DAL firmware's ring wraps (dmub_rb protocol);
  * its owner sets ring->wrap_ok, and then only a sane, idle pointer is required (dcn41_dmub_ring_room). */
 if(!dcn41_dmub_ring_room(p->ring,256u))return false;
 start=p->now_us(p->ctx);p->mutation_attempted=false;p->completed=0;
 for(p->lane=0;p->lane<4;p->lane++){
  struct dcn41_dmub_state current;
  uint32_t old=p->ring->wptr;
  if(!active(p,start))return p->mutation_attempted?poison(p,DCN41_E_STATE):false;
  rc=dcn41_dmub_probe(p->ring->dev,&current);
  if(rc!=DCN41_OK || current.verdict!=DCN41_DMUB_ALIVE_IDLE ||
     current.ring_addr!=p->ring->ring_addr || current.inbox1_size!=p->ring->capacity ||
     current.inbox1_wptr!=old || current.inbox1_rptr!=old)
   return p->mutation_attempted?poison(p,DCN41_E_STATE):false;
  if(!active(p,start))return p->mutation_attempted?poison(p,DCN41_E_STATE):false;
  p->mutation_attempted=true;
  rc=dcn41_dmub_ring_submit(p->ring,&packet);
  if(rc!=DCN41_OK)return poison(p,rc);
  for(i=0;i<1000;i++){
   if(!active(p,start))return poison(p,DCN41_E_TIMEOUT);
   rc=dcn41_dmub_ring_wait_idle(p->ring,1);
   if(rc==DCN41_OK)break;
   if(rc!=DCN41_E_TIMEOUT)return poison(p,rc);
  }
  if(i==1000)return poison(p,DCN41_E_TIMEOUT);
  if(!active(p,start)||!p->consumed(p->ctx,old,p->ring->wptr))return poison(p,DCN41_E_STATE);
  p->completed++;
 }
 return true;
}
