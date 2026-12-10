// VCN50-BEGIN
// Included in n48vcnrt after the old publisher. No allocations at boot.
static uint32_t g50Mode=0,g50Fault=0,g50Flight=0,g50Quiesced=0,g50Done=0,g50Attempted=0;
static uint32_t g50DisplayFreed=0;   // 10 Dec: a proven emergency close gave the display side back (tick50)
static uint64_t g50RequestUs=0;
static uintptr_t g50ServiceThread=0;
static thread_call_t g50Call=nullptr;
static bool g50First=false;
static n48vcn50::Evidence g50Evidence{};
static void tick50(thread_call_param_t,thread_call_param_t);
static void arm50(){
 if(!g50Call||__atomic_load_n(&closing,__ATOMIC_ACQUIRE)||__atomic_load_n(&g50Done,__ATOMIC_ACQUIRE))return;
 uint64_t end=0;clock_interval_to_deadline(10,kMillisecondScale,&end);thread_call_enter_delayed(g50Call,end);
}
static bool ready50(){if(!g50Call)g50Call=thread_call_allocate(tick50,nullptr);return g50Call!=nullptr;}
static void service50BackendBegin();
static void service50Park();
static void evidence50(uint32_t event,bool measure,bool lend=false){
 auto e=g50Evidence;e.requestUs=__atomic_load_n(&g50RequestUs,__ATOMIC_ACQUIRE);e.flags=__atomic_load_n(&observedFlags,__ATOMIC_ACQUIRE)&15u;if(lend)service50BackendBegin();e.event=event;e.reason=__atomic_load_n(&g50Fault,__ATOMIC_ACQUIRE);
 if(!n48dcn::vcn50Sample(e,measure)){e.reason=uint32_t(Code::Frames);n48vcn50::requestFault(e.reason);}
 if(service)n48vcn50::publish(*service,e);
 if(lend)service50Park();
}
// VCN60-BEGIN
static bool service60Tick();static void schedule60Drain();
static bool run60(IOService&,amdgpu::BringupContext&,const uint8_t*,size_t,Op,uint64_t*);
// VCN60-END
static void tick50(thread_call_param_t,thread_call_param_t){
// VCN60-BEGIN
 if(amdgpu::vcn60Active()&&service60Tick())return;
// VCN60-END
 if(!n48vcn50::window()||__atomic_load_n(&closing,__ATOMIC_ACQUIRE)||__atomic_load_n(&g50Done,__ATOMIC_ACQUIRE))return;
 if(!n48vcn50::requested()){arm50();return;}
 const bool own=enter();
 uint32_t cpu=1;
 const bool handed=!own&&__atomic_compare_exchange_n(&g50Quiesced,&cpu,3u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
 if(!own&&!handed){
  if(n48vcn50::expired(__atomic_load_n(&g50RequestUs,__ATOMIC_ACQUIRE),nowUs(),n48vcn50::DrainUs)){
   // A thread which has not surrendered PSP may never be interrupted here.
   // No unsafe down: retain all exclusions and report the missed drain budget.
// VCN60-BEGIN
   if(amdgpu::vcn60Active())amdgpu::vcn60Stop();
// VCN60-END
   __atomic_store_n(&g50Done,2u,__ATOMIC_RELEASE);evidence50(6,false);return;
  }
  arm50();return;
 }
 // Dedicated worker only. CPU->Down CAS prevents any later PSP acquisition.
 // Service memory work can finish, but cannot submit or inspect runtime state
 // until the completion handback below.
 if(own)state.quarantined=true;
 uint32_t zero=0;
 if(!__atomic_compare_exchange_n(&g50Attempted,&zero,1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)){
// VCN60-BEGIN
  if(amdgpu::vcn60Active())amdgpu::vcn60Stop();
// VCN60-END
  if(own)leave();__atomic_store_n(&g50Done,2u,__ATOMIC_RELEASE);return;
 }
 auto before=g50Evidence;before.requestUs=__atomic_load_n(&g50RequestUs,__ATOMIC_ACQUIRE);before.event=4;before.reason=__atomic_load_n(&g50Fault,__ATOMIC_ACQUIRE);
 (void)n48dcn::vcn50Sample(before,false);
 auto down=g50Evidence;down.requestUs=__atomic_load_n(&g50RequestUs,__ATOMIC_ACQUIRE);
 const auto c=context&&context->dev?amdgpu::vcn50Power(*context->dev,false,down):Code::Device;
 down.requestUs=__atomic_load_n(&g50RequestUs,__ATOMIC_ACQUIRE);
 const bool restored=c==Code::Ok&&amdgpu::vcn50Close();
// VCN60-BEGIN
 if(amdgpu::vcn60Active()){if(!restored)amdgpu::vcn60Stop();else if(!amdgpu::vcn60Drained())schedule60Drain();}
// VCN60-END
 if(restored&&own)state.powered=false;
 // Even a restored emergency keeps the QUARANTINE: health is sticky. Never another message to the video block, never a power-up.
 // 10 Dec (0.1.145, a cable move with a video playing): the DISPLAY side's exclusion ends with a PROVEN close, as in the ordinary
 // power-down (run50): the power-down was answered, vcn50Close() read the clocks back at their held values and closed the window.
 // Before, the display token / round exclusion stayed for the whole boot: every later display change (a relink of the second
 // display, a rate change of the 4K one) answered "busy" until the restart. An unproven close (event 6) keeps everything, as before.
 // In the VCN60 bracket the window's old readers drain first, as before its own release (release60()); 10 ms at most, as
 // vcn50Close() waits in the VCN50 bracket. (The first build asked for "not VCN60" and so never acted: card 10 Dec 05:51.)
 bool drained=true;
 if(restored&&amdgpu::vcn60Active()){drained=false;for(unsigned n=0;n<1000u&&!drained;++n){drained=amdgpu::vcn60Drained();if(!drained)IODelay(10);}}
 const bool freeDisplay=restored&&drained;
 __atomic_fetch_or(&observedFlags,4u|8u,__ATOMIC_ACQ_REL);
 if(restored)__atomic_fetch_and(&observedFlags,~2u,__ATOMIC_ACQ_REL);
 if(freeDisplay&&own)state.reserved=false;   // a parked service thread clears its own copy (service50Park)
 if(own)leave();
 before.flags=__atomic_load_n(&observedFlags,__ATOMIC_ACQUIRE)&15u;
 down.event=restored?5u:6u;down.reason=__atomic_load_n(&g50Fault,__ATOMIC_ACQUIRE);
 (void)n48dcn::vcn50Sample(down,false);   // captured before another rate owner can run
 if(freeDisplay){
  n48dcn::vcn50DisplayRelease();__atomic_store_n(&blocked,0u,__ATOMIC_RELEASE);
  __atomic_fetch_and(&observedFlags,~8u,__ATOMIC_ACQ_REL);__atomic_store_n(&g50DisplayFreed,1u,__ATOMIC_RELEASE);
 }
 down.flags=__atomic_load_n(&observedFlags,__ATOMIC_ACQUIRE)&15u;
 __atomic_store_n(&g50Done,restored?1u:2u,__ATOMIC_RELEASE);
 if(service)n48vcn50::publish(*service,before);
 if(service)n48vcn50::publish(*service,down);
 if(freeDisplay)AMDGPU_LOG("vcnrt","emergency close PROVEN (reason %u): the display side is free again (relinks and rate changes work); the video engine stays off until the restart",down.reason);
 else AMDGPU_LOG("vcnrt","emergency close NOT proven (reason %u, power-down code %u, clocks closed %u, readers drained %u): the display side stays excluded until the restart",down.reason,uint32_t(c),restored?1u:0u,drained?1u:0u);
}
static bool run50(IOService&s,amdgpu::BringupContext&ctx,const uint8_t*data,size_t bytes,Op op,uint64_t*out){
// VCN60-BEGIN
 if(n48vcn50::mode2()&&(n48dcn::vcn60Candidate()||amdgpu::vcn60Active()))return run60(s,ctx,data,bytes,op,out);
// VCN60-END
 if(!n48vcn50::mode2()||(!n48vcn50::window()&&!n48dcn::vcn50Candidate()))return false;
 Report r{};r.op=op;
 auto finish=[&](Code c){r.code=c;if(state.quarantined)evidence50(6,false,true);
  flags(state,r);if(out)pack(r,out);
  __atomic_store_n(&observedFlags,r.flags&15u,__ATOMIC_RELEASE);return true;};
 if(n48vcn50::requested()||state.quarantined)return finish(Code::Quarantined);
 if(op==Op::Status)return finish(Code::Ok);
 if(op!=Op::Up&&op!=Op::Down&&op!=Op::IdleDown)return finish(Code::Argument);
 const bool up=op==Op::Up;
 if(up&&state.powered)return finish(Code::AlreadyUp);
 if(!up&&!state.powered)return finish(Code::NotUp);
 if(up){
// REVIEW 935-BEGIN
  if(!ready50()||!timerReady())return finish(Code::Timer);   // REVIEW 935: the idle timer too (it was never created in mode 2)
#if 0
// REVIEW 935-END
  if(!ready50())return finish(Code::Timer);
// REVIEW 935-BEGIN
#endif
// REVIEW 935-END
  uint32_t token=0,gen=0;uint64_t cap=0;
  const auto c=n48dcn::vcn50DisplayAcquire(token,gen,cap);if(c!=Code::Ok)return finish(c);
  service=&s;context=&ctx;disc=data;discBytes=bytes;
  if(!amdgpu::vcn50Prepare(*ctx.dev,token,gen,cap)){n48dcn::vcn50DisplayRelease();return finish(Code::Owner);}
// REVIEW 934-BEGIN
  state.reserved=true;__atomic_store_n(&blocked,2u,__ATOMIC_RELEASE);   // 2 = kept-owner bracket
#if 0
// REVIEW 934-END
  state.reserved=true;__atomic_store_n(&blocked,1u,__ATOMIC_RELEASE);
// REVIEW 934-BEGIN
#endif
// REVIEW 934-END
  __atomic_store_n(&observedFlags,9u,__ATOMIC_RELEASE);
  __atomic_store_n(&g50Attempted,0u,__ATOMIC_RELEASE);
  g50Evidence={};g50Evidence.token=token;g50Evidence.generation=gen;g50Evidence.capabilityEpoch=cap;g50First=false;
  arm50();evidence50(0,true,true);
 }
 if(!up)__atomic_store_n(&g50Attempted,1u,__ATOMIC_RELEASE);
 const auto c=amdgpu::vcn50Power(*ctx.dev,up,g50Evidence);
 r.sent=g50Evidence.sent;r.response=g50Evidence.response;
 if(c!=Code::Ok){state.quarantined=true;n48vcn50::requestFault(uint32_t(c));arm50();return finish(c);}
 if(up){state.powered=true;__atomic_store_n(&observedFlags,11u,__ATOMIC_RELEASE);}
 evidence50(up?1u:3u,true,true);
 if(!amdgpu::vcn50ClockHeld(n48vcn50::token())){state.quarantined=true;return finish(Code::Divider);}
 if(!up){
  if(!amdgpu::vcn50Close()){state.quarantined=true;if(!n48vcn50::window())__atomic_store_n(&g50Done,2u,__ATOMIC_RELEASE);return finish(Code::Divider);}
  auto closed=g50Evidence;closed.event=7;closed.flags=1;closed.reason=0;
  (void)n48dcn::vcn50Sample(closed,false); // capture before another rate owner can run
  state.powered=false;state.reserved=false;n48dcn::vcn50DisplayRelease();__atomic_store_n(&blocked,0u,__ATOMIC_RELEASE);
  __atomic_store_n(&observedFlags,1u,__ATOMIC_RELEASE);n48vcn50::publish(s,closed);
 }
 state.lastUs=nowUs();if(state.powered)armTimer();return finish(Code::Ok);
}
// Backend gate: 0 outside backend, 1 CPU-only, 2 PSP, 3 emergency writer.
// The runtime busy holder remains the calling native session's thread.
static void service50BackendBegin(){
 if(!n48vcn50::window())return;
 __atomic_store_n(&g50ServiceThread,reinterpret_cast<uintptr_t>(current_thread()),__ATOMIC_RELEASE);
 uint32_t outside=0;__atomic_compare_exchange_n(&g50Quiesced,&outside,1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}
static void service50Park(){
 if(!n48vcn50::mode2())return;
 uint32_t cpu=1;
 if(!n48vcn50::requested()&&__atomic_compare_exchange_n(&g50Quiesced,&cpu,0u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return;
 if(!n48vcn50::requested())return;
 uint32_t outside=0;__atomic_compare_exchange_n(&g50Quiesced,&outside,1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
 // No PSP or mailbox here. The native session lock keeps caller BOs pinned.
 arm50();const auto start=nowUs();
 for(unsigned i=0;i<3100&&!__atomic_load_n(&g50Done,__ATOMIC_ACQUIRE);++i){
  if(n48vcn50::expired(start,nowUs(),3100000))break;IOSleep(1);
 }
 state.quarantined=true;
 if(__atomic_load_n(&g50Done,__ATOMIC_ACQUIRE)==1u){state.powered=false;if(__atomic_load_n(&g50DisplayFreed,__ATOMIC_ACQUIRE))state.reserved=false;}   // 10 Dec
}
// VCN50-END
// VCN60-BEGIN
#include "vcn60_runtime.inc"
// VCN60-END
