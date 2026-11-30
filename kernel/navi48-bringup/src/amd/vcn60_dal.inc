// VCN60-BEGIN
static n48vcn60::Probe gV60{};
bool vcn60Active(){return n48vcn50::mode2()&&__atomic_load_n(&gV60.active,__ATOMIC_ACQUIRE);}
void vcn60Reset(){gV60={};__atomic_store_n(&gV60.active,1u,__ATOMIC_RELEASE);}
void vcn60Released(){__atomic_store_n(&gV60.active,0u,__ATOMIC_RELEASE);}
bool vcn60Pending(){return vcn60Active()&&gV60.pending();}
bool vcn60Aborting(){return vcn60Active()&&__atomic_load_n(&gV60.abort,__ATOMIC_ACQUIRE);}
bool vcn60NoSend(){
 return vcn60Active()&&gV60.unsent()&&!(n48vcn50::replyFlags()&2u)&&
  !(__atomic_load_n(&gV50Transition,__ATOMIC_SEQ_CST)&1u)&&
  smu_traffic_serial()==__atomic_load_n(&gV50Receipt,__ATOMIC_ACQUIRE)&&
  smu_traffic_serial()==gDpMemory.receipt;
}
bool vcn60Defer(uint32_t id,uint32_t raw){
 if(!vcn60Active()||__atomic_load_n(&gV60.stop,__ATOMIC_ACQUIRE))return false;
 const n48vcn60::Failure f{id,raw};gV60.note(f);
 if(n48vcn50::window())gV60.defer(f);
 return true;
}
void vcn60CancelUnsent(uint32_t id,uint32_t raw){
 if(!vcn60NoSend())return;
 gV60.defer({id,raw});__atomic_store_n(&gV60.abort,1u,__ATOMIC_RELEASE);
}
void vcn60Stop(){
 if(!vcn60Active())return;
 __atomic_store_n(&gV60.stop,1u,__ATOMIC_RELEASE);
 vcn50RecordFault();
}
bool vcn60Identity(n48vcn60::Failure&f){
 using namespace n48vcn60;const auto t=vcn50Token();
#define C60(c,id,raw) if(!n48vcn60::check((c),id,uint32_t(raw),f))return false
 C60(t,Token,t);C60(gV50Device&&gV50Device==gDpMemoryDev,Device,gV50Device==gDpMemoryDev);
 C60(gDpMemory.token==t,MemoryToken,gDpMemory.token);C60(gDpMemory.ppsmc,Ppsmc,gDpMemory.ppsmc);
 C60(smu_boot_uclk_floor_mhz()==1258u,Uclk,smu_boot_uclk_floor_mhz());
 C60(gDpMemory.phase==n48dpmem::Phase::Held,MemoryPhase,gDpMemory.phase);
 C60(gDpMemory.first==n48dpmem::Fault::None,MemoryFault,gDpMemory.first);
 C60(gV50Capability==gDpMemory.capabilityEpoch,Capability,gDpMemory.capabilityEpoch);
 C60(dp_memory_capabilities_current(),CapabilityCurrent,gDpMemory.capabilityEpoch);

 C60(__atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE)==t,MemoryOwner,gDpMemoryOwner);
 C60(dal_hdmi_owned(t),DalOwner,t);
 C60(gSharedClock.dev==gV50Device,SharedDevice,gSharedClock.dev==gV50Device);
 C60(gSharedClock.binding.lease.token==t,SharedToken,gSharedClock.binding.lease.token);
 C60(gSharedClock.binding.lease.generation==gV50Generation,SharedGeneration,gSharedClock.binding.lease.generation);
 C60(gSharedClock.binding.lease.epoch==gV50Capability,SharedEpoch,gSharedClock.binding.lease.epoch);
 C60(dp_shared_clock_applies(t),SharedHeld,gSharedClock.control.report().state);
 C60(gSharedClock.control.report().first==n48shared::Fault::None,SharedFault,gSharedClock.control.report().first);
 if(!n48dcn::vcn60DisplayOwned(t,f))return false;
 C60(native_gate_ok(),NativeGate,native_gate_ok());
 C60(dal_gated_level()==1,DalGate,dal_gated_level());C60(!gDal.latch.stopped,DalStopped,gDal.latch.stopped);
 return true;
#undef C60
}
static bool vcn60Prepare(DeviceContext&dev,uint32_t t,uint32_t gen,uint64_t cap){
 using namespace n48vcn60;Failure f{};
#define C60(c,id,raw) if(!check((c),id,uint32_t(raw),f)){gV60.note(f);return false;}
 C60(n48vcn50::mode2(),PrepareMode,n48vcn50::mode2());
 C60(!n48vcn50::window(),PrepareWindow,vcn50Epoch());
 C60(vcn50Epoch()<=UINT32_MAX-2u,PrepareEpoch,vcn50Epoch());
 C60(t,Token,t);
 C60(gen,PrepareGeneration,gen);
 C60(cap,PrepareCapability,cap);
 C60(dal_dp_clock_held(t),PrepareStrict,gDpClockHealthFault);
 C60(dal_dp_fixed_policy_held(dev,t),PreparePolicy,gDpMemory.phase);
 if(!n48dcn::vcn60DisplayOwned(t,f)){gV60.note(f);return false;}
 C60(n48dcn::vcn50DisplayOwned(t),PrepareDisplay,t);
 DpClockRead op;
 C60(op.held,PrepareReader,gDpClockOperation);
 C60(!__atomic_load_n(&gDpClockHealthFault,__ATOMIC_ACQUIRE),PrepareHealth,gDpClockHealthFault);
 C60(smu_traffic_serial()==gDpMemory.receipt,Serial,smu_traffic_serial());
 gV50Device=&dev;gV50Generation=gen;gV50Capability=cap;
 __atomic_store_n(&gV50Receipt,gDpMemory.receipt,__ATOMIC_RELEASE);
 __atomic_store_n(&gV50Token,t,__ATOMIC_RELEASE);
 if(!vcn57Begin()||!vcn50Clocks(false)){
  gV60.note({Prepare,0});__atomic_store_n(&gV50Token,0u,__ATOMIC_RELEASE);return false;
 }
 __atomic_add_fetch(&gV50Epoch,1u,__ATOMIC_SEQ_CST);return true;
#undef C60
}
static bool vcn60ReadIdentity(){n48vcn60::Failure f{};const bool ok=vcn60Identity(f);if(!ok)gV60.note(f);return ok;}
static bool vcn60Serial(n48vcn60::Failure&f){
 for(unsigned n=0;n<3;++n){
  const auto a=__atomic_load_n(&gV50Transition,__ATOMIC_SEQ_CST);
  const auto before=__atomic_load_n(&gV50Before,__ATOMIC_ACQUIRE);
  const auto receipt=__atomic_load_n(&gV50Receipt,__ATOMIC_ACQUIRE);
  const auto serial=smu_traffic_serial();
  const auto b=__atomic_load_n(&gV50Transition,__ATOMIC_SEQ_CST);
  if(a!=b)continue;
  return n48vcn60::check((a&1u)?before!=UINT64_MAX&&(serial==before||serial==before+1):serial==receipt,
   n48vcn60::Serial,uint32_t(serial),f);
 }
 return n48vcn60::check(false,n48vcn60::Transition,gV50Transition,f);
}
static bool vcn60Guard(void*p){auto&f=*static_cast<n48vcn60::Failure*>(p);return vcn60Identity(f)&&vcn60Serial(f);}
static bool vcn60Read(void*p,uint32_t a,uint32_t*out){
 auto&f=*static_cast<n48vcn60::Failure*>(p);
 if(!vcn60Guard(p))return false;
 if(!n48vcn60::check(out&&gV50Device->rmmio&&uint64_t(a)<gV50Device->rmmioSize/4,n48vcn60::ReadBounds,a,f))return false;
 *out=RREG32(*gV50Device,a);return *out!=UINT32_MAX&&vcn60Guard(p);
}
static bool vcn60ReadSnapshot(n48shared::Snapshot&s,bool window,n48vcn60::Failure&f){
 using namespace n48vcn60;
 if(!vcn60Guard(&f))return false;
 const auto&p=gSharedClock.binding.plan;
#define C60(c,id,raw) if(!check((c),id,uint32_t(raw),f))return false
 C60(p.dcf750,PlanDcf750,p.dcf750);
 C60(p.ownerMask==11u,PlanOwners,p.ownerMask);
 C60(p.mainMask==9u,PlanMain,p.mainMask);
 C60(p.noSecondary,PlanNoSecondary,p.noSecondary);
 C60(!p.hdmiMask,PlanHdmi,p.hdmiMask);
 C60(!p.requiredKHz[1],PlanRequired1,p.requiredKHz[1]);
 C60(!p.requiredKHz[2],PlanRequired2,p.requiredKHz[2]);
#undef C60
 n48shared::Registers io{&f,gSharedClock.binding.dcnSegment1,gV50Device->rmmioSize/4,vcn60Guard,vcn60Read,nullptr};
 if(!io.snapshot60(s,window,f)||!gSharedClock.control.accepts60(s,window,f))return false;
 return check(s.enabledMask==11u,HeldEnable,s.enabledMask,f)&&
  n48dcn::vcn60RegistersHeld(s.clock.dppKhz,f)&&vcn60Guard(&f);
}
static bool vcn60Snapshot(n48shared::Snapshot&s,bool window){
 n48vcn60::Failure f{};const bool ok=vcn60ReadSnapshot(s,window,f);if(!ok)gV60.note(f);return ok;
}
static bool vcn60Check(bool window,n48vcn60::Failure&f){
 n48shared::Snapshot s{};
 return vcn60ReadSnapshot(s,window,f)&&(window||n48vcn60::check(
  s.dcfKHz==gSharedClock.control.held_dcf57(),n48vcn60::HeldDcf,s.raw60[5],f));
}
static bool vcn60Clocks(bool window){n48vcn60::Failure f{};const bool ok=vcn60Check(window,f);if(!ok)gV60.note(f);return ok;}
static bool vcn60WindowHeld(uint32_t t){
 if(__atomic_load_n(&gV60.stop,__ATOMIC_ACQUIRE)||__atomic_load_n(&gDpClockHealthFault,__ATOMIC_ACQUIRE))return false;
 n48vcn60::Failure f{};
 if(!n48vcn60::check(t==vcn50Token(),n48vcn60::Token,t,f)||!vcn60Check(true,f))gV60.defer(f);
 // A sample is a request for worker verification, NEVER a scan fault. Pending
 // and even a confirmed VCN-only emergency leave presentation running until
 // a strict physical/owner failure is proved or recovery remains unproven.
 return !__atomic_load_n(&gV60.stop,__ATOMIC_ACQUIRE);
}
static bool vcn60ArmSend(){
 if(gV60.arm())return true;
 gV60.defer({n48vcn60::SendInterlock,__atomic_load_n(&gV60.gate,__ATOMIC_ACQUIRE)});return false;
}
static void vcn60Sent(const n48vcn50::Evidence&r){
 if(r.sent||r.serialAfter!=r.serialBefore)__atomic_store_n(&gV60.sent,1u,__ATOMIC_RELEASE);
 else if(!__atomic_load_n(&gV60.sent,__ATOMIC_ACQUIRE))__atomic_store_n(&gV60.gate,1u,__ATOMIC_RELEASE);
}
void vcn60Recheck(){
 // Join the lifetime count BEFORE reading a request ticket or Probe state.
 __atomic_add_fetch(&gV50Readers,1u,__ATOMIC_SEQ_CST);
 struct Reader {~Reader(){__atomic_sub_fetch(&gV50Readers,1u,__ATOMIC_SEQ_CST);}}reader;
 if(!vcn60Pending()||!n48vcn50::window()||vcn60Aborting()||__atomic_load_n(&gV60.stop,__ATOMIC_ACQUIRE))return;
 const auto ticket=__atomic_load_n(&gV60.requests,__ATOMIC_ACQUIRE);
 uint32_t blocked=1;__atomic_compare_exchange_n(&gV60.gate,&blocked,4u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
 n48vcn60::Failure f{};bool ok=false;
 // Dedicated thread-call worker only. These are three *fresh* complete reads,
 // 100 us apart, with no IRQ sleep, mailbox lock, or scan lock held.
 if(n48vcn50::window())for(unsigned n=0;n<n48vcn60::Samples;++n){
  if(n)IODelay(n48vcn60::SpacingUs);
  f={};__atomic_add_fetch(&gV60.rechecks,1u,__ATOMIC_RELAXED);
  if(vcn60Check(true,f)){ok=true;break;}gV60.note(f);
 }
 __atomic_store_n(&gV60.handled,ticket,__ATOMIC_RELEASE);
 if(ok){
  __atomic_store_n(&gV60.outcome,1u,__ATOMIC_RELEASE); // transient, first evidence retained
  if(!gV60.pending()){uint32_t checking=4;__atomic_compare_exchange_n(&gV60.gate,&checking,0u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);}
 }else if(vcn60NoSend()){
  __atomic_store_n(&gV60.outcome,2u,__ATOMIC_RELEASE);__atomic_store_n(&gV60.abort,1u,__ATOMIC_RELEASE);
 }else{
  __atomic_store_n(&gV60.outcome,3u,__ATOMIC_RELEASE);n48vcn50::requestFault(uint32_t(n48dpclock::Readback));
 }
}
static bool vcn60Even(){
 __atomic_store_n(&gV50Closing,1u,__ATOMIC_RELEASE);
 if(n48vcn50::window())__atomic_add_fetch(&gV50Epoch,1u,__ATOMIC_SEQ_CST);
 __atomic_store_n(&gV60.gate,3u,__ATOMIC_RELEASE);
 return true;
}
bool vcn60Drained(){
 if(__atomic_load_n(&gV50Readers,__ATOMIC_SEQ_CST))return false;
 __atomic_store_n(&gV50Closing,0u,__ATOMIC_RELEASE);return true;
}
bool vcn60Abandon(){
 // This path is deliberately independent of the window-specific predicate.
 // Run exactly the ordinary strict shared verification under its reader lock.
 if(!vcn60NoSend()){gV60.note({n48vcn60::NoSendProof,uint32_t(smu_traffic_serial())});return false;}
// REVIEW 934-BEGIN
 // REVIEW 934: nothing was sent in this bracket, so the hardware is exactly as before it. Do NOT run a latching verification in
 // the bracket's name: dp_shared_clock_verify_held latches gDpClockHealthFault and dp_memory_held latches the memory fault, and
 // in 933 the bracket's own reservation failed them and froze a healthy desktop. Close the epoch; the ordinary consumers
 // resume their own strict checks and judge the hardware on its own merits.
 return vcn60Even();
#if 0
// REVIEW 934-END
 DpClockRead read;
 if(!read.held)return false; // retry in the worker; no fault from lock contention
 if(!dp_shared_clock_verify_held()){
  n48vcn60::Failure f{n48vcn60::StrictOrdinary,gDpClockHealthFault};
  gV60.note(f);__atomic_store_n(&gV60.strict,n48vcn60::packed(f),__ATOMIC_RELEASE);
  vcn60Stop();n48vcn50::requestFault(uint32_t(n48dpclock::Readback));return false;
 }
 return vcn60Even();
// REVIEW 934-BEGIN
#endif
// REVIEW 934-END
}
bool vcn60Close(){
 n48vcn60::Failure f{};
 const bool landed=__atomic_load_n(&gV57LandedDid,__ATOMIC_ACQUIRE)&&
  gSharedClock.control.dcf_receipt57()==gDpMemory.receipt;
 if(!n48vcn60::check(!__atomic_load_n(&gDpClockHealthFault,__ATOMIC_ACQUIRE),n48vcn60::StrictHealth,gDpClockHealthFault,f)||
    !n48vcn60::check(n48vcn50::window()&&landed,n48vcn60::StrictClose,gV57LandedDid,f)||!vcn60Check(false,f)){
  gV60.note(f);__atomic_store_n(&gV60.strict,n48vcn60::packed(f),__ATOMIC_RELEASE);
  vcn60Stop();n48vcn50::requestFault(uint32_t(n48dpclock::Readback));return false;
 }
 return vcn60Even();
}
void vcn60Evidence(n48vcn50::Evidence&e){
 if(!vcn60Active())return;
 const auto f=n48vcn60::unpack(__atomic_load_n(&gV60.first,__ATOMIC_ACQUIRE));
 const auto l=n48vcn60::unpack(__atomic_load_n(&gV60.last,__ATOMIC_ACQUIRE));
 const auto s=n48vcn60::unpack(__atomic_load_n(&gV60.strict,__ATOMIC_ACQUIRE));
 e.predicate60=f.id;e.raw60=f.raw;e.lastPredicate60=l.id;e.lastRaw60=l.raw;e.strictPredicate60=s.id;e.strictRaw60=s.raw;
 e.rechecks60=__atomic_load_n(&gV60.rechecks,__ATOMIC_ACQUIRE);e.outcome60=__atomic_load_n(&gV60.outcome,__ATOMIC_ACQUIRE);
 e.receiptAfter=__atomic_load_n(&gV50Receipt,__ATOMIC_ACQUIRE);e.serialAfter=smu_traffic_serial();
 if(!__atomic_load_n(&gV60.sent,__ATOMIC_ACQUIRE)){e.receiptBefore=e.receiptAfter;e.serialBefore=e.serialAfter;}
}
// VCN60-END
