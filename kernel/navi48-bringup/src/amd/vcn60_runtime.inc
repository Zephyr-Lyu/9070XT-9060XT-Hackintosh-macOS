// VCN60-BEGIN
// DP165 only. Runtime state is still owned by the existing busy admission.
// The worker can re-read clocks while the caller samples/sleeps, but cannot
// mutate State or release leases until it owns busy. No pre-power handoff.
static uint32_t g60ReleaseEvent=0;
static Code g60ReleaseCode=Code::Ok;
static bool release60(){
 if(!g60ReleaseEvent||!amdgpu::vcn60Drained())return false;
 auto e=g50Evidence;e.event=g60ReleaseEvent;e.reason=uint32_t(g60ReleaseCode);e.flags=1;
 (void)n48dcn::vcn50Sample(e,false);
 state.powered=state.reserved=state.quarantined=false;
 n48dcn::vcn50DisplayRelease();__atomic_store_n(&blocked,0u,__ATOMIC_RELEASE);
 __atomic_store_n(&observedFlags,1u,__ATOMIC_RELEASE);
 __atomic_store_n(&g50Fault,0u,__ATOMIC_RELEASE);__atomic_store_n(&g50RequestUs,0ull,__ATOMIC_RELEASE);
 __atomic_store_n(&g60ReleaseEvent,0u,__ATOMIC_RELEASE);g50Evidence=e;if(service)n48vcn50::publish(*service,e);amdgpu::vcn60Released();return true;
}
static bool abandon60(Code code,uint32_t event){
 if(!amdgpu::vcn60Abandon())return false;
 g60ReleaseCode=code;__atomic_store_n(&g60ReleaseEvent,event,__ATOMIC_RELEASE);
 if(!release60())arm50(); // even epoch; old readers drain before metadata release
 return true;
}
static void schedule60Drain(){
 if(!g50Call||__atomic_load_n(&closing,__ATOMIC_ACQUIRE))return;
 uint64_t end=0;clock_interval_to_deadline(10,kMillisecondScale,&end);thread_call_enter_delayed(g50Call,end);
}
static bool service60Tick(){
 if(__atomic_load_n(&g60ReleaseEvent,__ATOMIC_ACQUIRE)){
  if(enter()){(void)release60();leave();}if(__atomic_load_n(&g60ReleaseEvent,__ATOMIC_ACQUIRE))arm50();return true;
 }
 if(!n48vcn50::window()){
  if(amdgpu::vcn50Closing()&&!amdgpu::vcn60Drained())schedule60Drain();
  return true;
 }
 amdgpu::vcn60Recheck();
 if(amdgpu::vcn60NoSend()){
  if(amdgpu::vcn60Aborting()&&enter()){
   if(!abandon60(Code::WindowBeforePower,8)&&n48vcn50::requested()){
    state.quarantined=true;__atomic_store_n(&g50Done,2u,__ATOMIC_RELEASE);evidence50(6,false);
   }
   leave();
  }
  arm50();return true;
 }
 return false; // unchanged single-down emergency machine, after a possible send
}
static bool settle60(){
 // First sample failure cannot race the first send: the DAL interlock is
 // already closed. Give the dedicated worker a bounded scheduling allowance.
 for(unsigned n=0;n<100&&amdgpu::vcn60Pending()&&!amdgpu::vcn60Aborting();++n)IOSleep(1);
 if(amdgpu::vcn60Pending()&&!amdgpu::vcn60Aborting()){
  amdgpu::vcn60CancelUnsent(n48vcn60::WorkerDeadline,100);return false;
 }
 return !amdgpu::vcn60Aborting();
}
static bool run60(IOService&s,amdgpu::BringupContext&ctx,const uint8_t*data,size_t bytes,Op op,uint64_t*out){
 Report r{};r.op=op;
 auto finish=[&](Code c){
  r.code=c;auto e=g50Evidence;amdgpu::vcn60Evidence(e);
  if(c==Code::WindowBeforePower||op==Op::Dry){r.discovery=e.predicate60;r.firmware=e.raw60;}
  flags(state,r);if(out)pack(r,out);__atomic_store_n(&observedFlags,r.flags&15u,__ATOMIC_RELEASE);return true;
 };
 if(n48vcn50::requested()||state.quarantined)return finish(Code::Quarantined);
 if(op==Op::Status)return finish(Code::Ok);
 const bool dry=op==Op::Dry,up=op==Op::Up;
 if(!dry&&!up&&op!=Op::Down&&op!=Op::IdleDown)return finish(Code::Argument);
 if((up||dry)&&state.powered)return finish(Code::AlreadyUp);
 // An earlier unsent refusal may still await ordinary verification/readers.
 // Never reset its Probe or drop active dispatch while that epoch is owned.
 if((up||dry)&&(state.reserved||n48vcn50::window()||amdgpu::vcn50Closing()))return finish(Code::Busy);
 if(g60ReleaseEvent)return finish(Code::Busy);
 if(!up&&!dry&&!state.powered)return finish(Code::NotUp);
 if(up||dry){
// REVIEW 935-BEGIN
  if(!ready50()||!timerReady())return finish(Code::Timer);   // REVIEW 935: the idle timer too (it was never created in mode 2)
#if 0
// REVIEW 935-END
  if(!ready50())return finish(Code::Timer);
// REVIEW 935-BEGIN
#endif
// REVIEW 935-END
  amdgpu::vcn60Reset();g50Evidence={};
  __atomic_store_n(&g50Done,0u,__ATOMIC_RELEASE);__atomic_store_n(&g50Attempted,0u,__ATOMIC_RELEASE);
  __atomic_store_n(&g50Quiesced,0u,__ATOMIC_RELEASE);__atomic_store_n(&g50RequestUs,0ull,__ATOMIC_RELEASE);
  uint32_t token=0,gen=0;uint64_t cap=0;
  const auto c=n48dcn::vcn50DisplayAcquire(token,gen,cap);
  if(c!=Code::Ok){
   amdgpu::vcn60Defer(n48vcn60::AdmissionRefused,uint32_t(c));amdgpu::vcn60Evidence(g50Evidence);
   g50Evidence.layout=n48vcn55::Pipe1Dp165;g50Evidence.event=10;g50Evidence.reason=uint32_t(c);
   n48vcn50::publish(s,g50Evidence);amdgpu::vcn60Released();return finish(c);
  }
  service=&s;context=&ctx;disc=data;discBytes=bytes;
  if(!ctx.dev||!amdgpu::vcn50Prepare(*ctx.dev,token,gen,cap)){
   amdgpu::vcn60Defer(n48vcn60::Prepare,token);evidence50(10,false);
   n48dcn::vcn50DisplayRelease();amdgpu::vcn60Evidence(g50Evidence);amdgpu::vcn60Released();return finish(Code::Owner);
  }
// REVIEW 934-BEGIN
  state.reserved=true;__atomic_store_n(&blocked,2u,__ATOMIC_RELEASE);__atomic_store_n(&observedFlags,9u,__ATOMIC_RELEASE);
#if 0
// REVIEW 934-END
  state.reserved=true;__atomic_store_n(&blocked,1u,__ATOMIC_RELEASE);__atomic_store_n(&observedFlags,9u,__ATOMIC_RELEASE);
// REVIEW 934-BEGIN
#endif
// REVIEW 934-END
  g50Evidence.token=token;g50Evidence.generation=gen;g50Evidence.capabilityEpoch=cap;g50First=false;
  const auto begin=nowUs();arm50();evidence50(0,true); // no pre-power service lending
  if(dry){
   while(nowUs()>=begin&&nowUs()-begin<n48vcn60::DryUs&&!amdgpu::vcn60Aborting()){
    n48dcn::vcn60Health();IOSleep(10);
   }
   if(!amdgpu::vcn60Aborting())evidence50(9,true); // both physical frame counters
  }
  const bool settled=settle60();auto e=g50Evidence;amdgpu::vcn60Evidence(e);
  if(dry||!settled){
   const auto code=(!settled||e.predicate60)?Code::WindowBeforePower:Code::Ok;
   if(abandon60(code,dry?9u:8u))return finish(code);
   if(n48vcn50::requested()){state.quarantined=true;evidence50(6,false);return finish(Code::Divider);}
   // A busy ordinary reader lock is not a clock fault. Leave release to the
   // worker with the first-send interlock shut, and report a plain refusal.
   amdgpu::vcn60CancelUnsent(n48vcn60::WorkerDeadline,0);arm50();return finish(Code::WindowBeforePower);
  }
 }
 if(!up)__atomic_store_n(&g50Attempted,1u,__ATOMIC_RELEASE);
 const auto c=amdgpu::vcn50Power(*ctx.dev,up,g50Evidence);r.sent=g50Evidence.sent;r.response=g50Evidence.response;
 if(c!=Code::Ok){
  if(amdgpu::vcn60NoSend()){
   amdgpu::vcn60Defer(n48vcn60::SendInterlock,uint32_t(c));
   if(abandon60(Code::WindowBeforePower,8))return finish(Code::WindowBeforePower);
   if(!n48vcn50::requested()){
    amdgpu::vcn60CancelUnsent(n48vcn60::SendInterlock,uint32_t(c));arm50();return finish(Code::WindowBeforePower);
   }
  }
  state.quarantined=true;n48vcn50::requestFault(uint32_t(c));arm50();return finish(c);
 }
 if(up){state.powered=true;__atomic_store_n(&observedFlags,11u,__ATOMIC_RELEASE);}
 evidence50(up?1u:3u,true,true);
 if(n48vcn50::requested()||state.quarantined)return finish(Code::Quarantined);
 (void)amdgpu::vcn50ClockHeld(n48vcn50::token());
 if(!up){
  if(!amdgpu::vcn50Close()){state.quarantined=true;arm50();return finish(Code::Divider);}
  g60ReleaseCode=Code::Ok;__atomic_store_n(&g60ReleaseEvent,7u,__ATOMIC_RELEASE);if(!release60())arm50();
 }
 state.lastUs=nowUs();if(state.powered)armTimer();return finish(Code::Ok);
}
// VCN60-END
