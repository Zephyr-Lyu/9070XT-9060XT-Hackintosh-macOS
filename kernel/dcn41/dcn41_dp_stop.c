#include "dcn41_dp_stop.h"
/* Linux v6.16 enc1_stream_encoder_dp_blank, dp_disable_link_phy,
 * dcn10_link_encoder_disable_output/link_encoder_disable, disable_link_dp.
 * Fixed direct external SST receiver-power policy; see header. */
enum { FE=0x21b7, FECLK=0x21b8, FEEN=0x21b9, BECLK=0x21df, BE=0x21e0,
 BEEN=0x21e1, LINK=0x2242, PIXEL=0x2243, VIDEO=0x2246, STEER=0x2247, PANEL=0x2249,
 DPHY=0x2251, PATTERN=0x2252, SEC=0x2265 };
bool dcn41_dp_stop_register(uint32_t a,bool writing){
 if(writing)return a==LINK||a==VIDEO||a==STEER||a==PANEL||a==DPHY||a==PATTERN;
 return a==FE||a==FECLK||a==FEEN||a==BECLK||a==BE||a==BEEN||a==LINK||a==PIXEL||a==SEC||
        a==VIDEO||a==STEER||a==PANEL||a==DPHY||a==PATTERN;
}
int dcn41_dp_stop_packet(uint8_t skip,struct dcn41_dmub_cmd*out){
 if(!out||skip>1)return DCN41_E_ARG;
 /* Zero-init disable_output: no lanes/symbol clock, DP signal, board connector. */
 dcn41_dmub_build_transmitter_control(out,1,0,0,0,0,2,0,0x13,0xf4,skip);
 return DCN41_OK;
}
static bool fail(struct dcn41_dp_stop*s,unsigned reason,int rc){
 if(!s->diag.reason){s->diag.first_substep=s->diag.substep;s->diag.reason=reason;s->diag.rc=rc;}
 return false;
}
static bool healthy(struct dcn41_dp_stop*s){
 if(s->faulted||s->phy->poisoned||s->link->aux.poisoned){
  s->diag.guard_origin=DCN41_STOP_GUARD_STATE;return fail(s,DCN41_STOP_REASON_STATE,0);
 }
 if(!s->guard(s->ctx)){s->diag.guard_origin=DCN41_STOP_GUARD_STOP;return fail(s,DCN41_STOP_REASON_GUARD,0);}
 if(!s->phy->guard(s->phy->ctx)){s->diag.guard_origin=DCN41_STOP_GUARD_PHY;return fail(s,DCN41_STOP_REASON_GUARD,0);}
 return true;
}
static bool fault(struct dcn41_dp_stop*s){
 if(!s->faulted)s->first_error=s->stage;
 s->faulted=true;if(!s->phy->poisoned)s->phy->first_error=DCN41_E_HW;
 s->phy->poisoned=true;return false;
}
static bool rd(struct dcn41_dp_stop*s,uint32_t a,uint32_t*v){
 s->diag.reg=a;s->diag.read_valid=false;
 if(!healthy(s))return false;
 if(!s->read(s->ctx,a,v))return fail(s,DCN41_STOP_REASON_READ,0);
 s->diag.value=*v;s->diag.read_valid=true;
 return *v!=0xffffffffu||fail(s,DCN41_STOP_REASON_ALL_ONES,0);
}
static bool wr(struct dcn41_dp_stop*s,uint32_t a,uint32_t v){
 s->diag.reg=a;s->diag.read_valid=false;
 if(!healthy(s))return false;
 return s->write(s->ctx,a,v)||fail(s,DCN41_STOP_REASON_WRITE,0);
}
static bool expect(struct dcn41_dp_stop*s,uint32_t a,uint32_t mask,uint32_t bits){
 uint32_t v;s->diag.mask=mask;s->diag.expected=bits;
 if(!rd(s,a,&v))return false;
 return (v&mask)==bits||fail(s,DCN41_STOP_REASON_VERIFY,0);
}
static bool update(struct dcn41_dp_stop*s,uint32_t a,uint32_t mask,uint32_t bits){
 uint32_t v;s->diag.mask=mask;s->diag.expected=bits;
 return rd(s,a,&v)&&wr(s,a,(v&~mask)|bits)&&expect(s,a,mask,bits);
}
static bool poll(struct dcn41_dp_stop*s,uint32_t a,uint32_t mask,uint32_t bits,unsigned count){
 uint32_t v;unsigned i;s->diag.mask=mask;s->diag.expected=bits;s->diag.poll_limit=count;
 for(i=0;i<=count;i++){
  s->diag.poll_iteration=i;
  if(!rd(s,a,&v))return false;if((v&mask)==bits)return true;
  if(i<count){
   if(!healthy(s))return false;
   if(!s->wait_us(s->ctx,10))return fail(s,DCN41_STOP_REASON_WAIT_US,0);
  }
 }return fail(s,DCN41_STOP_REASON_POLL_LIMIT,0);
}
static bool aux_write(struct dcn41_dp_stop*s,uint32_t a,uint8_t v){
 int rc;if(!healthy(s))return false;
 rc=(int)dcn41_aux1_transfer(&s->link->aux_io,&s->link->aux,true,true,a,&v,1);
 return rc==DCN41_AUX_OK||fail(s,DCN41_STOP_REASON_AUX,rc);
}
/* roadmap-4k160 843: 10 ms -> 100 ms, as 783 did for the source enable and 785 for the lane packets. The transmitter DISABLE is
 * preceded by a 27-register DMUB probe whose every read runs the owner guard; live 842 (first switch on connector 0) spent 11.35 ms
 * there BEFORE the packet was submitted and stopped on this deadline with the stream already blanked (desktop frozen). The bound
 * protects against a hung firmware, not against a physical limit: the only effect is a longer wait before giving up. */
static bool deadline(struct dcn41_dp_stop*s,uint64_t start){
 uint64_t n=s->phy->now_us(s->phy->ctx);s->diag.now_us=n;s->diag.time_valid=true;
 if(n<start||n-start>=DCN41_DP_STOP_DEADLINE_US)return fail(s,DCN41_STOP_REASON_DEADLINE,0);
 return healthy(s);
}
static void ring_evidence(struct dcn41_dp_stop*s){
 struct dcn41_dmub_ring*r=s->phy->ring;
 s->diag.ring_wptr=r->wptr;s->diag.ring_rptr=r->rptr;s->diag.ring_capacity=r->capacity;
}
static bool disable_phy(struct dcn41_dp_stop*s){
 struct dcn41_dp_phy*p=s->phy;struct dcn41_dmub_ring*r=p->ring;
 struct dcn41_dmub_state state;struct dcn41_dmub_cmd cmd;unsigned i;int rc;
 uint32_t old=r->wptr;uint64_t start=p->now_us(p->ctx);
 s->diag.ring_old_wptr=old;ring_evidence(s);
 s->diag.start_us=start;s->diag.now_us=start;s->diag.time_valid=true;
 s->diag.substep=DCN41_STOP_STEP_PACKET;rc=dcn41_dp_stop_packet(p->skip_ssc,&cmd);
 if(rc!=DCN41_OK)return fail(s,DCN41_STOP_REASON_PACKET,rc);
 s->diag.substep=DCN41_STOP_STEP_RING_CAPACITY;
 if(!dcn41_dmub_ring_room(r,64u))return fail(s,DCN41_STOP_REASON_RING_CAPACITY,0);   /* 832: wraps when ring->wrap_ok */
 s->diag.substep=DCN41_STOP_STEP_DISABLE_GUARD;if(!healthy(s))return false;
 s->diag.substep=DCN41_STOP_STEP_PROBE;rc=dcn41_dmub_probe(r->dev,&state);s->diag.probe_rc=rc;
 if(rc!=DCN41_OK)return fail(s,DCN41_STOP_REASON_PROBE,rc);
 s->diag.probe_valid=true;s->diag.probe_ring_addr=state.ring_addr;s->diag.probe_size=state.inbox1_size;
 s->diag.probe_rptr=state.inbox1_rptr;s->diag.probe_wptr=state.inbox1_wptr;s->diag.probe_verdict=state.verdict;
 if(state.verdict!=DCN41_DMUB_ALIVE_IDLE)return fail(s,DCN41_STOP_REASON_PROBE,rc);
 s->diag.substep=DCN41_STOP_STEP_IDENTITY;
 if(state.ring_addr!=r->ring_addr||state.inbox1_size!=r->capacity||state.inbox1_rptr!=old||state.inbox1_wptr!=old)
  return fail(s,DCN41_STOP_REASON_IDENTITY,0);
 s->diag.substep=DCN41_STOP_STEP_DEADLINE;if(!deadline(s,start))return false;
 s->diag.prep_us=s->diag.now_us-start;   /* 843: how long the checks before the submit took (logged on success too) */
 s->diag.substep=DCN41_STOP_STEP_SUBMIT;p->mutation_attempted=true;s->diag.submit_called=true;
 rc=dcn41_dmub_ring_submit(r,&cmd);s->diag.submit_rc=rc;ring_evidence(s);
 if(rc!=DCN41_OK)return fail(s,DCN41_STOP_REASON_SUBMIT,rc);
 for(i=0;i<1000;i++){
  s->diag.substep=DCN41_STOP_STEP_WAIT_DEADLINE;if(!deadline(s,start))return false;
  s->diag.substep=DCN41_STOP_STEP_WAIT;rc=dcn41_dmub_ring_wait_idle(r,1);
  s->diag.wait_rc=rc;s->diag.wait_iterations=i+1;ring_evidence(s);
  if(rc==DCN41_OK)break;if(rc!=DCN41_E_TIMEOUT)return fail(s,DCN41_STOP_REASON_WAIT_ERROR,rc);
 }
 if(i>=1000)return fail(s,DCN41_STOP_REASON_WAIT_LIMIT,rc);
 s->diag.substep=DCN41_STOP_STEP_CONSUME_DEADLINE;if(!deadline(s,start))return false;
 s->diag.substep=DCN41_STOP_STEP_CONSUME;
 return p->consumed(p->ctx,old,r->wptr)||fail(s,DCN41_STOP_REASON_CONSUME,0);
}
bool dcn41_dp_stop_run(struct dcn41_dp_stop*s){
 uint32_t v,oldfec;
 /* Rejected re-entry preserves the original failure evidence as well as IO. */
 if(!s||s->started||s->faulted||s->complete)return false;
 s->diag.substep=DCN41_STOP_STEP_PREFLIGHT;
 if(!s->qualified||!s->phy||!s->link||
    !s->read||!s->write||!s->wait_us||!s->guard||!s->phy->route_qualified||!s->phy->ring||!s->phy->ring->dev||
    !s->phy->guard||!s->phy->consumed||!s->phy->now_us||s->phy->skip_ssc>1||
    !s->link->aux_io.read||!s->link->aux_io.write||!s->link->aux_io.guard||!s->link->aux_io.delay_us||
    s->link->training.attempted)return fail(s,DCN41_STOP_REASON_PREFLIGHT,0);
 if(!healthy(s))return false;
 if(!expect(s,FE,7,0)||!expect(s,FECLK,0x37,0x10)||!expect(s,FEEN,1,1)||
    !expect(s,BECLK,0x37,0x10)||!expect(s,BE,0x70007f00,0x10000200)||
    !expect(s,BEEN,1,1)||!expect(s,PIXEL,1,0)||!expect(s,SEC,1,0)||
    !rd(s,DPHY,&oldfec)||!rd(s,VIDEO,&v))return false;
 s->started=true;s->stage=1;s->diag.substep=DCN41_STOP_STEP_BLANK_UPDATE;
 /* The status poll MUST precede steer reset (Linux's documented stuck-status hazard). */
 if((v&1)&&(!update(s,VIDEO,0x300,0x200)||!update(s,VIDEO,1,0)))return fault(s);
 s->diag.substep=DCN41_STOP_STEP_BLANK_POLL;if(!poll(s,VIDEO,0x10001,0,10200))return fault(s);
 s->diag.substep=DCN41_STOP_STEP_STEER_RESET;if(!update(s,STEER,2,2))return fault(s);
 s->stage=2;s->diag.substep=DCN41_STOP_STEP_RECEIVER_D3;
 /* D3 is ACKed, not read back: powered-down receivers need not answer reads. */
 if(!aux_write(s,0x600,2))return fault(s);
 s->stage=3;if(!disable_phy(s))return fault(s);
 s->diag.substep=DCN41_STOP_STEP_BACKEND_POLL;if(!poll(s,BEEN,1,0,1000))return fault(s);
 s->stage=4;s->diag.substep=DCN41_STOP_STEP_LINK_CLEANUP;
 if(!wr(s,PATTERN,0)||!expect(s,PATTERN,0xffffffffu,0)||!update(s,LINK,0x10,0)||!wr(s,PANEL,0)||!expect(s,PANEL,0xffffffffu,0))return fault(s);
 s->stage=5;s->diag.substep=DCN41_STOP_STEP_FEC_DISABLE;
 if((oldfec&0x50)&&!update(s,DPHY,0x10,0))return fault(s);
 s->diag.substep=DCN41_STOP_STEP_FEC_POLL;if(!poll(s,DPHY,0x50,0,1000))return fault(s);
 s->diag.substep=DCN41_STOP_STEP_FEC_RECEIVER;
 if((oldfec&0x70)&&(!aux_write(s,0x120,0)||!update(s,DPHY,0x20,0)))return fault(s);
 s->diag.substep=DCN41_STOP_STEP_FEC_FINAL;if(!expect(s,DPHY,0x70,0))return fault(s);
 s->stage=6;s->complete=true;return true;
}
