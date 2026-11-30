// roadmap-4k160 Faz 1.1b / Option A: pre-desktop DP160 hold, kernel IO adapter.
// Included inside n48dcn after navi48_dp160_trial.inc. Entry: dp160Trial op 3
// (selector 26, writer-admission exempt) with NAVI48_DP160_PREHOLD_MAGIC and
// boot-arg navi48-dp160-prehold=1. Once per boot, before the native desktop.
// Every SMU message goes through the EXISTING owned senders; nothing new is
// sent here directly. The DP mode itself is not changed.
namespace {
static uint64_t ph_now_us(){return ::now_ns()/1000ull;}
bool dp160_prehold_armed(){uint32_t v=0;return PE_parse_boot_argn("navi48-dp160-prehold",&v,sizeof(v))&&v==1;}
static bool ph_desktop_not_started(){return !amdgpu::n1c_ws_ever_opened()&&!n48disp_restart_window_ever_opened();}

struct PreholdIO {
 uint32_t token=0,gen=0;uint64_t epoch=0;
 n48dpmem::State memory{};n48thermal::State thermal{};n48fixed::State policy{};n48shared::Report shared{};
 bool closed=false,mutated=false,handedOff=false;
 uint64_t now(){return ph_now_us();}
 bool abort(){return dplt_closing()||!gDcn.armed||!gDcn.dev;}
 bool desktopNotStarted(){return ph_desktop_not_started();}
 uint64_t serial(){return amdgpu::smu_traffic_serial();}
 bool dcf750(){return amdgpu::dal_dp_dcf750_armed();}
 bool admitted(n48prehold::Identity&id){
  n48dpmem::BootTables t{};
  if(!gDcn.dev||!amdgpu::smu_boot_dpm_copy(*gDcn.dev,&t)||!t.epoch)return false;
  if(amdgpu::smu_704_boot_blocked()||amdgpu::smu_query_probe_owned()||amdgpu::smu_dp_policy_owned())return false;
  if(modeTrialBusy()||gHdmiLease.blocked())return false;
  id={t.epoch,__atomic_load_n(&gDcn.dev->smuMetrics.generation,__ATOMIC_ACQUIRE),t.firmware,t.driverIf};
  epoch=t.epoch;return true;
 }
 static uint32_t delta(uint64_t a,uint64_t b){return b>=a&&b-a<64?uint32_t(b-a):64u;}
 bool memoryQuery(uint64_t end,uint32_t&m){
  gen=scanGeneration();token=hdmiLeaseReserve();if(!token)return false;
  const auto s0=serial();const bool ok=amdgpu::dal_dp_memory_qualify(*gDcn.dev,token,&memory,end);m=delta(s0,serial());
  return ok&&amdgpu::dal_dp_memory_ready(token)&&gen==scanGeneration();
 }
 bool memoryAcquire(uint64_t end,uint32_t&m){
  const auto s0=serial();const bool ok=amdgpu::dal_dp_memory_acquire(*gDcn.dev,token,&memory,end);m=delta(s0,serial());
  return ok&&amdgpu::dal_dp_memory_held_ready(token);
 }
 bool thermalSample(bool second,uint64_t end,n48prehold::Thermal&o,uint32_t&m){
  const auto s0=serial();const bool ready=amdgpu::dal_dp_thermal_observe(*gDcn.dev,token,&thermal,end);m=delta(s0,serial());
  o={};o.qualified=thermal.qualified;o.samples=thermal.samples;
  // n48thermal::inspect() requires RequiredFeatures (incl. 23/28/29) for any accepted sample.
  o.featuresLo=thermal.qualified?n48thermal::RequiredFeatures:0u;
  o.edgeC=thermal.last.edgeC;o.hotspotC=thermal.last.hotspotC;o.memoryC=thermal.last.memoryC;
  o.socketW=thermal.last.socketW;o.fanRPM=thermal.last.fanRPM;o.firstUs=thermal.firstUs;o.lastUs=thermal.lastUs;
  if(thermal.stopped)return false;
  return second?ready&&thermal.qualified&&thermal.samples==2:
   !ready&&thermal.samples==1&&thermal.reason==n48thermal::Reason::Baseline;
 }
 bool separate(uint64_t end){
  if(!thermal.lastUs||thermal.lastUs>UINT64_MAX-n48thermal::MinSeparationUs)return false;
  const auto target=thermal.lastUs+n48thermal::MinSeparationUs;if(target>=end)return false;
  uint64_t last=now();
  for(unsigned n=0;n<2100;++n){const auto t=now();if(t<last||t>=end||abort())return false;last=t;if(t>=target)return true;IOSleep(1);}
  return false;
 }
 bool pinDcf(uint64_t end,uint32_t&m){
  const auto s0=serial();const bool ok=amdgpu::dal_dp_fixed_policy_acquire(*gDcn.dev,token,&policy,end);m=delta(s0,serial());
  return ok&&amdgpu::dal_dp_fixed_policy_held(*gDcn.dev,token);
 }
 // --- 720 bridge: closed + drained presentation, marked mutation, verified handoff
 static bool owned(void*p,const n48shared::Lease&l){
  auto&s=*static_cast<PreholdIO*>(p);
  return l.token==s.token&&s.closed&&!s.handedOff&&hdmiLeaseReady(s.token)&&amdgpu::dal_hdmi_owned(s.token)&&
   ph_desktop_not_started()&&!dplt_closing()&&gDcn.armed&&s.gen==scanGeneration();
 }
 static bool noReturn(void*,const n48shared::Lease&,uint64_t){return false;} // prehold never returns clocks
 static void fault(void*p,n48shared::Fault){static_cast<PreholdIO*>(p)->mutated=true;}
 bool frames60(uint64_t end){
  // Both pipes keep presenting at 60 Hz across the DTO change (HDMI is still 60 here).
  if(!gDcn.dev)return false;
  const uint32_t a=gDcn.seg[2]+0x1b4du,b=gDcn.seg[2]+0x1c4du;
  const auto a0=dcn_rreg(&gDcn,a),b0=dcn_rreg(&gDcn,b);const auto start=now();
  if(start>=end||end-start<=1100000)return false;
  uint64_t t=start;unsigned polls=0;
  do{if(abort()||polls++>=1101)return false;IOSleep(1);t=now();}while(t-start<1000000);
  const auto a1=dcn_rreg(&gDcn,a),b1=dcn_rreg(&gDcn,b);const auto us=now()-start;
  return n48dp160::rate(a0,a1,us,60)&&n48dp160::rate(b0,b1,us,60);
 }
 bool raiseShared(uint64_t end,uint32_t&m){
  const auto s0=serial();
  if(!gHdmiLease.close_reserved(token))return false;closed=true;
  for(unsigned n=0;n<201&&!hdmiLeaseReady(token);++n){if(now()>=end||abort())return false;IOSleep(1);}
  if(!hdmiLeaseReady(token)||!hdmiBuffersCapture(token,now()+100000)||!gHdmiLease.mark_mutating(token))return false;
  mutated=true;
  amdgpu::DpSharedClockBinding bind{};bind.ctx=this;bind.lease={token,gen,epoch};
  bind.plan={15,9,4,{705882,0,392470,705882}};bind.dcnSegment1=gDcn.seg[1];   // same plan as Dp160ClockConnection::raise
  bind.plan.dcf750=amdgpu::dal_dp_dcf750_armed();
  bind.quiescedOwned=owned;bind.measured60_165=noReturn;bind.retainFault=fault;
  const bool ok=amdgpu::dal_dp_shared_clock_prepare(*gDcn.dev,bind,&shared,end);m=delta(s0,serial());
  if(!ok||shared.state!=n48shared::State::Held)return false;
  const bool verified=frames60(end)&&hdmiBuffersValidate(token);
  handedOff=gHdmiLease.handoff_verified(token,verified);
  if(handedOff){mutated=false;hdmiBuffersForget(token);}
  return handedOff;
 }
 static bool regOwned(void*){return gDcn.dev&&gDcn.armed;}
 static bool regRead(void*,uint32_t a,uint32_t*w){if(!gDcn.dev||uint64_t(a)>=gDcn.dev->rmmioSize/4)return false;*w=dcn_rreg(&gDcn,a);return *w!=UINT32_MAX;}
 bool readClocks(n48prehold::Clocks&o){
  if(!gDcn.dev)return false;
  const n48shared::Registers r{this,gDcn.seg[1],gDcn.dev->rmmioSize/4,regOwned,regRead,nullptr};
  n48shared::Snapshot s{};if(!r.snapshot(s)||!s.clock.ok)return false;
  o={};o.dispKHz=s.clock.dispKhz;o.dppKHz=s.clock.dppKhz;o.dcfKHz=s.dcfKHz;o.dprefKHz=s.dprefKHz;o.dtbKHz=s.dtbKHz;
  for(unsigned n=0;n<4;++n)o.dto[n]=s.dto[n];o.enabledMask=s.enabledMask;return true;
 }
 uint32_t retainOpen(){
  if(!token||!handedOff||!gHdmiLease.owns(token)||gHdmiLease.blocked()||!amdgpu::dal_hdmi_owned(token))return 0;
  return hdmiPreholdPublish(token)?token:0;
 }
 void retain(const n48prehold::Receipt&r){
  // Never retry or restore firmware state. Keep HDMI165 adoptable when possible.
  if(!token)return;
  if(!memory.attempted&&!closed){(void)hdmiLeaseCancel(token);token=0;return;} // nothing sent: normal boot path
  if(mutated){N48LOG("prehold: failed after DCN mutation (phase %u); HDMI/DP160 barrier retained",(unsigned)r.first);return;}
  if(!handedOff&&!gHdmiLease.keep_open_before_mutation(token)){hdmiBuffersForget(token);N48LOG("prehold: failed (phase %u); owner could not reopen",(unsigned)r.first);return;}
  (void)hdmiPreholdPublish(token);   // receipt stays Failed: DP160 refuses, HDMI may adopt
  N48LOG("prehold: failed (phase %u); owner %u published for HDMI adoption only",(unsigned)r.first,token);
 }
};
static PreholdIO gPreholdIO;
static n48prehold::Sequencer<PreholdIO> gPreholdSeq{gPreholdIO};
static uint32_t gPreholdRan;
}
// CPU-only accessor for the later desktop adoption (op 4, not yet wired).
const n48prehold::Receipt &dp160PreholdReceipt(){return gPreholdSeq.receipt();}
static uint32_t dp160PreholdRun(Navi48Dp160TrialReport*out){
 if(!dp160_prehold_armed())return 1;
 if(__atomic_exchange_n(&gPreholdRan,1u,__ATOMIC_ACQ_REL))return 1;          // once per boot, even on refusal
 if(__atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE)||__atomic_load_n(&gDpLtRan,__ATOMIC_ACQUIRE))return 1;
 pstateWatch("op3-start",0);   // roadmap-4k160 E5 (read-only)
 const bool ok=gPreholdSeq.run();
 pstateWatch("op3-end",0);const auto&r=gPreholdSeq.receipt();
 out->result=static_cast<uint32_t>(r.result);out->phase=static_cast<uint32_t>(r.phase);out->firstPhase=static_cast<uint32_t>(r.first);
 out->thermalSamples=r.thermal.samples;out->edgeC=r.thermal.edgeC;out->hotspotC=r.thermal.hotspotC;out->memoryC=r.thermal.memoryC;
 out->fanRPM=r.thermal.fanRPM;out->socketW=r.thermal.socketW;out->lease=r.token;out->generation=gPreholdIO.gen;
 out->fixedPolicyPhase=static_cast<uint32_t>(gPreholdIO.policy.phase);out->fixedPolicyFault=static_cast<uint32_t>(gPreholdIO.policy.first);
 out->clockState=static_cast<uint32_t>(gPreholdIO.shared.state);out->clockFault=static_cast<uint32_t>(gPreholdIO.shared.first);
 out->memoryFault=static_cast<uint32_t>(gPreholdIO.memory.first);
 out->fixedPolicyMessages=gPreholdIO.policy.messages;out->dcfDeepSleepAck=gPreholdIO.policy.deepSleepAck;
 out->dcfMHz=gPreholdIO.policy.dcfKHz/1000u;   // op 3: DCF readback after the 720 floor (E2)
 N48LOG("DP160 prehold: result %u phase %u first %u messages %u token %u clocks disp/dpp/dcf %u/%u/%u kHz dto0 %#x dto2 %#x serial %llu->%llu",
  out->result,out->phase,out->firstPhase,r.messages,r.token,r.clocks.dispKHz,r.clocks.dppKHz,r.clocks.dcfKHz,r.clocks.dto[0],r.clocks.dto[2],
  (unsigned long long)r.serialStart,(unsigned long long)r.serialEnd);
 N48LOG("DP160 prehold: fixed DCF phase %u fault %u messages %u deep %u dcf before/reply/after %u/%u/%u kHz readbacks %u allow750 %u",
  (unsigned)gPreholdIO.policy.phase,(unsigned)gPreholdIO.policy.first,gPreholdIO.policy.messages,gPreholdIO.policy.deepSleepAck,
  gPreholdIO.policy.dcfBeforeKHz,gPreholdIO.policy.hardMinReply,gPreholdIO.policy.dcfKHz,gPreholdIO.policy.readbacks,r.dcf750);
 return ok?0:3;
}
