// VCN50-BEGIN
// Immutable retained metadata while the display operation excludes all rounds.
// Only receipt/transition are updated by the writer; IRQ reads use atomics.
static uint32_t gV50Readers=0,gV50Closing=0;
bool vcn50Closing(){return __atomic_load_n(&gV50Closing,__ATOMIC_ACQUIRE)!=0;}
static uint32_t gV50Epoch=0,gV50Token=0,gV50Generation=0,gV50Transition=0;
static uint64_t gV50Capability=0,gV50Receipt=0,gV50Before=0;
static DeviceContext*gV50Device=nullptr;
void vcn50RecordFault(){uint32_t none=0;__atomic_compare_exchange_n(&gDpClockHealthFault,&none,uint32_t(n48dpclock::Readback),false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);}
uint32_t vcn50Epoch(){return __atomic_load_n(&gV50Epoch,__ATOMIC_SEQ_CST);}
uint32_t vcn50Token(){return __atomic_load_n(&gV50Token,__ATOMIC_ACQUIRE);}
// VCN60-BEGIN
static bool vcn60Check(bool,n48vcn60::Failure&);
static bool vcn60Prepare(DeviceContext&,uint32_t,uint32_t,uint64_t);
static bool vcn60Serial(n48vcn60::Failure&);
static bool vcn60ReadIdentity();static bool vcn60Clocks(bool);
static bool vcn60WindowHeld(uint32_t);static bool vcn60ArmSend();
static void vcn60Sent(const n48vcn50::Evidence&);
static bool vcn60Snapshot(n48shared::Snapshot&,bool);

// VCN60-END
static bool vcn50Identity(){
// VCN60-BEGIN
 if(vcn60Active())return vcn60ReadIdentity();
// VCN60-END
 const auto t=vcn50Token();
 return t&&gV50Device&&gV50Device==gDpMemoryDev&&gDpMemory.token==t&&gDpMemory.ppsmc&&smu_boot_uclk_floor_mhz()==1258u&&
  gDpMemory.phase==n48dpmem::Phase::Held&&gDpMemory.first==n48dpmem::Fault::None&&
  gV50Capability==gDpMemory.capabilityEpoch&&dp_memory_capabilities_current()&&
  __atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE)==t&&dal_hdmi_owned(t)&&
  gSharedClock.dev==gV50Device&&gSharedClock.binding.lease.token==t&&
  gSharedClock.binding.lease.generation==gV50Generation&&
  gSharedClock.binding.lease.epoch==gV50Capability&&dp_shared_clock_applies(t)&&
  gSharedClock.control.report().first==n48shared::Fault::None&&
  n48dcn::vcn50DisplayOwned(t)&&native_gate_ok()&&dal_gated_level()==1&&!gDal.latch.stopped;
}
bool vcn50OwnerHeld(){return n48vcn50::window()&&vcn50Identity();}
static bool vcn50Serial(){
// VCN60-BEGIN
 if(vcn60Active()){n48vcn60::Failure f{};const bool ok=vcn60Serial(f);if(!ok)vcn60Defer(f.id,f.raw);return ok;}
// VCN60-END
 // A writer may have announced one send, or have acknowledged it. Both reads
 // must belong to the same transition; never overlook a second serial step.
 for(unsigned n=0;n<3;++n){
  const auto a=__atomic_load_n(&gV50Transition,__ATOMIC_SEQ_CST);
  const auto before=__atomic_load_n(&gV50Before,__ATOMIC_ACQUIRE);
  const auto receipt=__atomic_load_n(&gV50Receipt,__ATOMIC_ACQUIRE);
  const auto serial=smu_traffic_serial();
  const auto b=__atomic_load_n(&gV50Transition,__ATOMIC_SEQ_CST);
  if(a!=b)continue;
  return (a&1u)?before!=UINT64_MAX&&(serial==before||serial==before+1):serial==receipt;
 }
 return false;
}
static bool vcn50ReadGuard(void*){return vcn50Identity()&&vcn50Serial();}
static bool vcn50Read(void*,uint32_t a,uint32_t*out){
 if(!out||!vcn50ReadGuard(nullptr)||!gV50Device->rmmio||uint64_t(a)>=gV50Device->rmmioSize/4)return false;
 *out=RREG32(*gV50Device,a);return *out!=UINT32_MAX&&vcn50ReadGuard(nullptr);
}
// VCN55-BEGIN
static bool vcn55Plan(const n48shared::Snapshot&s){
 const auto l=static_cast<n48vcn55::Layout>(n48dcn::vcn55Layout());const auto&p=gSharedClock.binding.plan;
 if(l==n48vcn55::Hdmi165)return true;
 return (l==n48vcn55::Pipe1Dp165||l==n48vcn55::OneDisplay)&&p.ownerMask==n48vcn55::owners(l)&&
  p.mainMask==9u&&p.noSecondary&&p.hdmiMask==0u&&!p.requiredKHz[1]&&!p.requiredKHz[2]&&
  s.enabledMask==n48vcn55::enabled(l)&&n48dcn::vcn55RegistersHeld(s.clock.dppKhz);
}
// VCN55-END
// VCN57-BEGIN
static uint32_t gV57EntryDid=0,gV57LandedDid=0;
static bool vcn57Dp(){
 const auto l=n48dcn::vcn55Layout();
 return n48vcn50::mode2()&&(l==n48vcn55::Pipe1Dp165||l==n48vcn55::OneDisplay);
}
void vcn57Evidence(n48vcn50::Evidence&e){
 if(e.layout!=n48vcn55::Pipe1Dp165&&e.layout!=n48vcn55::OneDisplay)return;
 e.entryDid57=__atomic_load_n(&gV57EntryDid,__ATOMIC_ACQUIRE);
 e.landedDid57=__atomic_load_n(&gV57LandedDid,__ATOMIC_ACQUIRE);
 e.heldDid57=n48vcn57::did(gSharedClock.control.held_dcf57());
 e.clockReceipt57=gSharedClock.control.dcf_receipt57();
 e.steadyDid=e.heldDid57;e.steadyKHz=gSharedClock.control.held_dcf57();
}
static bool vcn57Snapshot(n48shared::Snapshot&s,bool window){
// VCN60-BEGIN
 if(vcn60Active())return vcn60Snapshot(s,window);
// VCN60-END
 if(!vcn57Dp()||!vcn50ReadGuard(nullptr))return false;
 n48shared::Registers io{nullptr,gSharedClock.binding.dcnSegment1,gV50Device->rmmioSize/4,vcn50ReadGuard,vcn50Read,nullptr};
 if(!(window?io.poweredSnapshot57(s):io.snapshot(s)))return false;
 const auto steady=n48vcn57::did(s.dcfKHz);
 return (window||n48vcn57::steady(steady,gSharedClock.binding.plan.dcf750))&&
  gSharedClock.control.accepts_retained_snapshot(s,steady?steady:24u,window)&&vcn55Plan(s)&&vcn50ReadGuard(nullptr);
}
static bool vcn57Clocks(bool window){
 n48shared::Snapshot s{};
 return vcn57Snapshot(s,window)&&(window||s.dcfKHz==gSharedClock.control.held_dcf57());
}
static bool vcn57Begin(){
 n48shared::Snapshot s{};
 if(!vcn57Snapshot(s,false)||!gSharedClock.control.begin_vcn57(s,gSharedClock.binding.lease))return false;
 __atomic_store_n(&gV57EntryDid,n48vcn57::did(s.dcfKHz),__ATOMIC_RELEASE);
 __atomic_store_n(&gV57LandedDid,0u,__ATOMIC_RELEASE);return true;
}
static bool vcn57Recapture(const DeviceContext&dev,const n48vcn50::Evidence&r){
 // Same writer/SMU transaction as the single authenticated down. A receipt
 // without a stable physical clock is insufficient. Two successive complete
 // snapshots must agree, with at most the fixed policy's 20 readback polls.
 if(!vcn50Owned(dev)||!r.sent||r.response!=1u||r.serialBefore==UINT64_MAX||
    r.serialAfter!=r.serialBefore+1||r.receiptAfter!=r.serialAfter||
    gDpMemory.receipt!=r.serialAfter)return false;
 uint32_t previous=0;
 for(unsigned n=0;n<n48fixed::ReadbackPolls;++n){
  n48shared::Snapshot s{};
  if(!vcn50Owned(dev)||!vcn50ReadGuard(nullptr)||smu_traffic_serial()!=r.serialAfter)return false;
  if(vcn57Snapshot(s,false)){
   if(previous==s.dcfKHz){
    if(!gSharedClock.control.recapture_vcn57(s,gSharedClock.binding.lease,r.serialBefore,r.serialAfter))return false;
    __atomic_store_n(&gV57LandedDid,n48vcn57::did(s.dcfKHz),__ATOMIC_RELEASE);return true;
   }
   previous=s.dcfKHz;
  }else previous=0;
  if(n+1<n48fixed::ReadbackPolls)IOSleep(1);
 }
 return false;
}
// VCN57-END
// VCN56-BEGIN
static bool vcn56Clocks(bool window){
 if(!vcn50ReadGuard(nullptr))return false;
 const auto l=static_cast<n48vcn55::Layout>(n48dcn::vcn55Layout());
 const auto steady=n48vcn56::steadyDid(l);
 n48shared::Registers io{nullptr,gSharedClock.binding.dcnSegment1,gV50Device->rmmioSize/4,vcn50ReadGuard,vcn50Read,nullptr};
 n48shared::Snapshot s{};
 return io.retainedSnapshot(s,steady,window)&&gSharedClock.control.accepts_retained_snapshot(s,steady,window)&&
  vcn55Plan(s)&&RREG32(*gV50Device,0x16e6fu)==25u&&
  n48vcn56::did(RREG32(*gV50Device,0x16e72u),steady,window)&&vcn50ReadGuard(nullptr);
}
// VCN56-END
static bool vcn50Clocks(bool window){
// VCN57-BEGIN
// VCN60-BEGIN
 if(vcn60Active())return vcn60Clocks(window);
// VCN60-END
 if(vcn57Dp())return vcn57Clocks(window);
// VCN57-END
// VCN56-BEGIN
 if(n48dcn::vcn55Layout()!=n48vcn55::Hdmi165)return vcn56Clocks(window);
// VCN56-END
 if(!vcn50ReadGuard(nullptr))return false;
 n48shared::Registers io{nullptr,gSharedClock.binding.dcnSegment1,gV50Device->rmmioSize/4,vcn50ReadGuard,vcn50Read,nullptr};
 n48shared::Snapshot s{};
 return io.snapshot(s,window)&&gSharedClock.control.accepts_held_snapshot(s,window)&&
// VCN55-BEGIN
  vcn55Plan(s)&&
// VCN55-END
  RREG32(*gV50Device,0x16e6fu)==25u&&(window||RREG32(*gV50Device,0x16e72u)==25u)&&vcn50ReadGuard(nullptr);
}
bool vcn50ClockHeld(uint32_t t){
// VCN60-BEGIN
 if(!n48vcn50::window())return dal_dp_clock_held(t);
// VCN60-END
 __atomic_add_fetch(&gV50Readers,1u,__ATOMIC_SEQ_CST);
 struct Drop{~Drop(){__atomic_sub_fetch(&gV50Readers,1u,__ATOMIC_SEQ_CST);}}drop;
 if(!n48vcn50::window())return dal_dp_clock_held(t);
// VCN60-BEGIN
 if(vcn60Active())return vcn60WindowHeld(t);
// VCN60-END
 if(t!=vcn50Token()||!vcn50Clocks(true))return dp_clock_health_fault(n48dpclock::Readback);
 if(__atomic_load_n(&gDpClockHealthFault,__ATOMIC_ACQUIRE)){
  n48vcn50::requestFault(uint32_t(n48dpclock::Readback));return false;
 }
 return true;
}
bool vcn50Prepare(DeviceContext&dev,uint32_t t,uint32_t gen,uint64_t cap){
// VCN60-BEGIN
 if(vcn60Active())return vcn60Prepare(dev,t,gen,cap);
// VCN60-END
 if(!n48vcn50::mode2()||n48vcn50::window()||vcn50Epoch()>UINT32_MAX-2u||!t||!gen||!cap||
    !dal_dp_clock_held(t)||!dal_dp_fixed_policy_held(dev,t)||!n48dcn::vcn50DisplayOwned(t))return false;
 DpClockRead op;if(!op.held)return false;
 if(__atomic_load_n(&gDpClockHealthFault,__ATOMIC_ACQUIRE)||smu_traffic_serial()!=gDpMemory.receipt)return false;
 gV50Device=&dev;gV50Generation=gen;gV50Capability=cap;
 __atomic_store_n(&gV50Receipt,gDpMemory.receipt,__ATOMIC_RELEASE);
 __atomic_store_n(&gV50Token,t,__ATOMIC_RELEASE);
// VCN57-BEGIN
 if(vcn57Dp()&&!vcn57Begin()){__atomic_store_n(&gV50Token,0u,__ATOMIC_RELEASE);return false;}
// VCN57-END
 if(!vcn50Clocks(false)){__atomic_store_n(&gV50Token,0u,__ATOMIC_RELEASE);return false;}
// VCN56-BEGIN
 if(!n48vcn56::powerCycleProven(static_cast<n48vcn55::Layout>(n48dcn::vcn55Layout()))){
  __atomic_store_n(&gV50Token,0u,__ATOMIC_RELEASE);return false;
 }
// VCN56-END
 __atomic_add_fetch(&gV50Epoch,1u,__ATOMIC_SEQ_CST);return true;
}
bool vcn50Owned(const DeviceContext&dev){
 return n48vcn50::window()&&gV50Device==&dev&&vcn50Identity()&&
  __atomic_load_n(&gDpClockOperation,__ATOMIC_ACQUIRE)==kDpClockWriter&&
  __atomic_load_n(&gDpClockSendingToken,__ATOMIC_ACQUIRE)==vcn50Token();
}
n48vcnrt::Code vcn50Power(const DeviceContext&dev,bool up,n48vcn50::Evidence&r){
 using n48vcnrt::Code;r={};
 r.token=vcn50Token();r.epoch=vcn50Epoch();r.generation=gV50Generation;r.capabilityEpoch=gV50Capability;
 r.receiptBefore=r.receiptAfter=__atomic_load_n(&gV50Receipt,__ATOMIC_ACQUIRE);
 r.serialBefore=r.serialAfter=smu_traffic_serial();
 if(up&&(__atomic_load_n(&gDpClockHealthFault,__ATOMIC_ACQUIRE)||n48vcn50::requested()))return Code::Quarantined;
 if(!n48psp::allowOuter(n48psp::Outer::Smu)||!n48vcn50::window())return Code::Owner;
 // No blocking mailbox acquisition: the nested SmuSeq is already owned.
 DpClockOperation op(vcn50Token());if(!op.held)return Code::Busy;
 SmuTrySeq trySeq;if(!trySeq.held)return Code::Busy;
 SmuSeq sequence;if(!sequence.held)return Code::Owner;
 r.token=vcn50Token();r.epoch=vcn50Epoch();r.generation=gV50Generation;r.capabilityEpoch=gV50Capability;
 struct E {
  const DeviceContext&dev;n48vcn50::Evidence&r;
  bool owns(){return vcn50Owned(dev);}
  uint64_t serial(){return smu_traffic_serial();}
  uint64_t receipt(){return gDpMemory.receipt;}
  void before(uint64_t s,uint64_t p){r.serialBefore=s;r.receiptBefore=p;}
  void after(uint64_t s){r.serialAfter=s;r.receiptAfter=gDpMemory.receipt;}
  void receipt(uint64_t s){gDpMemory.receipt=s;__atomic_store_n(&gV50Receipt,s,__ATOMIC_RELEASE);r.receiptAfter=s;}
// VCN60-BEGIN
  bool fault(){if(vcn60Active()&&!r.sent&&smu_traffic_serial()==r.serialBefore){
    vcn60Defer(n48vcn60::SendInterlock,uint32_t(r.serialBefore));return false;}
   dp_clock_health_fault(n48dpclock::Ownership);return false;}
#if 0
// VCN60-END
  bool fault(){dp_clock_health_fault(n48dpclock::Ownership);return false;}
// VCN60-BEGIN
#endif
// VCN60-END
  bool send(bool up){
// VCN60-BEGIN
   if(vcn60Active()&&up&&!vcn60ArmSend())return false;
// VCN60-END
   __atomic_store_n(&gV50Before,serial(),__ATOMIC_RELEASE);
   __atomic_add_fetch(&gV50Transition,1u,__ATOMIC_SEQ_CST);
   return vcn50Transport(dev,up,r.response,r.sent)==Code::Ok;
  }
 }e{dev,r};
 // Announcement is retained until AFTER the receipt is committed. The outer
 // bracket stays odd throughout power-on, decode, autonomous DCF moves/down.
// VCN60-BEGIN
 if(vcn60Active()&&up&&(vcn60Pending()||vcn60Aborting()))return Code::WindowBeforePower;
// VCN60-END
 const bool ok=n48vcn50::transaction(e,up);
// VCN57-BEGIN
// VCN60-BEGIN
 if(vcn60Active())vcn60Sent(r);
// VCN60-END
 const bool landed=!(ok&&!up&&vcn57Dp())||vcn57Recapture(dev,r);
// VCN57-END
 if(__atomic_load_n(&gV50Transition,__ATOMIC_SEQ_CST)&1u)__atomic_add_fetch(&gV50Transition,1u,__ATOMIC_SEQ_CST);
// VCN57-BEGIN
 if(!landed){dp_clock_health_fault(n48dpclock::Readback);return Code::Divider;}
// VCN57-END
// VCN60-BEGIN
 if(vcn60Active()&&!ok&&vcn60NoSend())return Code::WindowBeforePower;
// VCN60-END
 return ok?Code::Ok:Code::Transport;
}
bool vcn50Close(){
// VCN57-BEGIN
// VCN60-BEGIN
 if(vcn60Active())return vcn60Close();
// VCN60-END
 if(vcn57Dp()&&(!__atomic_load_n(&gV57LandedDid,__ATOMIC_ACQUIRE)||
    gSharedClock.control.dcf_receipt57()!=gDpMemory.receipt))return dp_clock_health_fault(n48dpclock::Readback);
// VCN57-END
 if(!n48vcn50::window()||!vcn50Clocks(false))return dp_clock_health_fault(n48dpclock::Readback);
 __atomic_store_n(&gV50Closing,1u,__ATOMIC_RELEASE);
 __atomic_add_fetch(&gV50Epoch,1u,__ATOMIC_SEQ_CST);
 for(unsigned n=0;n<1000;++n){if(!__atomic_load_n(&gV50Readers,__ATOMIC_SEQ_CST)){__atomic_store_n(&gV50Closing,0u,__ATOMIC_RELEASE);return true;}IODelay(10);}
 return dp_clock_health_fault(n48dpclock::Readback);
}
// VCN50-END
// VCN60-BEGIN
#include "vcn60_dal.inc"
// VCN60-END
