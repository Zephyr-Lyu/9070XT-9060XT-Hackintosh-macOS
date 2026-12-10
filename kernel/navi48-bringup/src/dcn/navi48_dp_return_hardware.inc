// Concrete manual-return transport. It is not a public selector or an
// automatic recovery path. Only an unfaulted completed forward transaction
// can supply this saved state; every failure retains the hardware owner.
namespace {
// roadmap-4k160 800: the return starts on a live desktop whose HDMI presentation is open (pins / metadata only); its
// Pause step closes and drains it and re-captures the snapshot, after which the strict validation applies again.
static bool dp160ReturnHdmiPins(uint32_t lease){
 return hdmiLeaseReady(lease)?hdmiBuffersValidate(lease):hdmiBuffersPinnedOpen(lease);
}
struct Dp160ReturnHardware {
 DpTransport transport;
 n48return60::Saved saved{};
 dcn41_dp_stream*trainingStream=nullptr;
 bool bound=false,started=false,failed=false;
 unsigned stage=DCN41_DP_MS_STAGE_COUNT;
 uint64_t end=0;
 static Dp160ReturnHardware&self(void*p){return *static_cast<Dp160ReturnHardware*>(p);}
 static uint64_t now(void*){return ::now_ns()/1000;}
 static bool aborted(void*p){return self(p).failed||gDp160ClockConnection.failed||__atomic_load_n(&gTrialClosing,__ATOMIC_ACQUIRE);}
 static bool retained(void*p,const n48return60::Saved&s){
  auto&r=self(p);auto&c=gDp160ClockConnection;
  return r.bound&&!aborted(p)&&s.bootEpoch==c.lease.epoch&&s.generation==c.lease.generation&&s.lease==c.lease.token&&
   gDcn.armed&&gDcn.dev&&c.fb&&c.fb->healthy()&&c.pausedOrLive()&&dpprod::scanDpHoldHealthy(s.generation)&&
   amdgpu::dal_hdmi_owned(s.lease)&&gHdmiLease.presentation_owner(s.lease)&&dp160ReturnHdmiPins(s.lease)&&
   amdgpu::dal_dp_memory_held_ready(s.lease)&&amdgpu::dal_dp_clock_held(s.lease)&&
   (!r.started||!r.transport.faulted);
 }
 static bool owner(void*p){
  auto&r=self(p);auto&c=gDp160ClockConnection;
  if(!retained(p,r.saved)||!hdmiLeaseReady(r.saved.lease)||!dpprod::n1c_dp_frame_return_owned(c.session,c.producer)||!c.cursor||(!dpprod::second()&&!c.cursor->lock))return false;
  if(dpprod::second())return true;   // stage 6: no engine cursor on the second display
  IOLockLock(c.cursor->lock);
  const bool ok=!c.cursor->active&&!c.cursor->failed&&c.cursor->hw.state==7&&c.cursor->hw.old_retired;
  IOLockUnlock(c.cursor->lock);return ok;
 }
 static bool modeProof(void*p,dcn41_dp_modeset_stage){return owner(p);}
 bool ensure(){
  if(started)return transport.guard();
  if(!owner(this)||now(this)>=end)return false;
  started=true;
  DpTransportProof proof{this,owner,modeProof};
  if(!transport.adoptReturn(gDpTransport,end,proof)){failed=true;return false;}
  return true;
 }
 static bool regGuard(void*p,dcn41_dp_modeset_stage st){
  auto&r=self(p);
  if(!r.ensure()||st>=DCN41_DP_MS_STAGE_COUNT||
     (r.stage==DCN41_DP_MS_STAGE_COUNT?st!=DCN41_DP_MS_BLANK:(unsigned(st)!=r.stage&&unsigned(st)!=r.stage+1))||
     (st>=DCN41_DP_MS_STOP&&!r.transport.stop.complete)||
     (st==DCN41_DP_MS_UNBLANK&&(!r.trainingStream||!r.trainingStream->enabled)))return false;
  r.stage=st;r.transport.executingMode=true;r.transport.executorStage=st;return r.transport.guard();
 }
 static bool regRead(void*p,uint32_t seg,uint32_t off,uint32_t*out){return DpTransport::modeRead(&self(p).transport,seg,off,out);}
 static bool regWrite(void*p,uint32_t seg,uint32_t off,uint32_t v){return DpTransport::modeWrite(&self(p).transport,seg,off,v);}
 static bool wait(void*p,uint32_t us){return DpTransport::delay(&self(p).transport,us);}
 static bool streamGuard(void*p){auto&r=self(p);return r.started&&r.transport.guard();}
 static bool streamRead(void*p,uint32_t off,uint32_t*out){return DpTransport::read(&self(p).transport,off,out);}
 static bool streamWrite(void*p,uint32_t off,uint32_t v){return DpTransport::write(&self(p).transport,off,v);}
 static bool auxRead(void*p,uint32_t addr,uint8_t*out,unsigned n){
  auto&r=self(p);return streamGuard(p)&&dcn41_aux1_transfer(&r.transport.link.aux_io,&r.transport.link.aux,true,false,addr,out,n)==DCN41_AUX_OK;
 }
 static bool auxWrite(void*p,uint32_t addr,const uint8_t*in,unsigned n){
  auto&r=self(p);uint8_t bytes[16];if(!in||!n||n>16||!streamGuard(p))return false;
  for(unsigned i=0;i<n;i++)bytes[i]=in[i];
  return dcn41_aux1_transfer(&r.transport.link.aux_io,&r.transport.link.aux,true,true,addr,bytes,n)==DCN41_AUX_OK;
 }
 static bool stop(void*p,uint64_t deadline){auto&r=self(p);return now(p)<deadline&&r.ensure()&&dcn41_dp_stop_run(&r.transport.stop);}
 static bool source(void*p,const dcn41_dp_profile60&profile,uint64_t deadline){
  auto&r=self(p);
  r.transport.stopDiagnosing=true;r.transport.stopAdapterReason=0;   // The first refusal of the guard / MMIO adapter from here on is kept for the report
  return now(p)<deadline&&streamGuard(p)&&
   n48dpclockcontract::same_profile(profile,r.saved.stream)&&dcn41_dp_source_prepare60(&r.transport.source,&profile);
 }
 static bool pattern(void*p,unsigned n){auto&r=self(p);return streamGuard(p)&&r.trainingStream&&dcn41_dp_stream_pattern(r.trainingStream,n);}
 static bool lanes(void*p,uint8_t v,uint8_t e){return streamGuard(p)&&dcn41_dp_phy_lanes(&self(p).transport.phy,v,e);}
 static bool train(void*p,dcn41_dp_stream&s,uint64_t deadline){
  auto&r=self(p);auto&t=r.transport;
  // roadmap-4k160 799: this machine's boot link is HBR2 (540000 kHz), which the old "HBR3 only" rule refused.
  // Linux picks the EQ pattern from the sink / encoder capabilities, not from the rate (decide_eq_training_pattern:
  // TPS4 when both support it; this sink trained with TPS4 on the way to 160), so the TPS1 / TPS4 sequence is the
  // same at HBR2. Only the PHY lane packets carry the symbol clock. The source was prepared at the same profile rate.
  if(now(p)>=deadline||!streamGuard(p)||!dcn41_dp_profile60_bw_code(r.saved.stream.link_khz)||
     !t.source.ready||!t.stop.consumed||!s.dsc_off||r.trainingStream)return false;
  t.phy.symbol_khz=r.saved.stream.link_khz;
  r.trainingStream=&s;t.link.source_ctx=p;t.link.pattern=pattern;t.link.lanes=lanes;
  t.link.wait=wait;t.link.healthy=streamGuard;
  const dcn41_dp_training_config cfg{true,t.crWaitUs,t.eqWaitUs};
  return dcn41_dp_link_train(&t.link,&cfg)==DCN41_DP_TRAIN_OK&&t.link.training.equalized&&streamGuard(p);
 }
 n48return60::Binding binding(){
  n48return60::Binding b{};b.ctx=this;b.now_us=now;b.aborted=aborted;b.retained=retained;
  b.stop_link=stop;b.source60=source;b.train60=train;
  b.registers={this,regRead,regWrite,wait,now,regGuard};
  b.stream={this,streamRead,streamWrite,auxRead,auxWrite,wait,streamGuard};return b;
 }
};
static Dp160ReturnHardware gDp160ReturnHardware;
static const Dp160ReturnHardware gDp160ReturnHardwarePristine{};   // roadmap-4k160 827: see gDpTransportPristine
static uint32_t gDp160ReturnHardwareOperation=0;
static n48return60::Report gDp160ReturnHardwareReport{};
// roadmap-4k160 799: the admission facts, from current observations only (reads and one N48DP_POLL). Bit i = fact i.
// The caller has checked c.fb, c.cursor and c.cursor->lock.
static uint32_t dp160ReturnFacts(const n48return60::Saved&saved,n48return60::Facts&f){
 auto&c=gDp160ClockConnection;f={};
 f.bootEpoch=c.lease.epoch;f.generation=c.lease.generation;f.lease=c.lease.token;
 f.healthyLivePair=dpprod::scanDpPairState(f.generation,f.lease)==3;
 f.transportUnpoisoned=gDpTransport.active&&gDpTransport.locked&&!gDpTransport.faulted&&!gDpTransport.transferredToReturn&&
  !gDpTransport.phy.poisoned&&!gDpTransport.link.aux.poisoned&&!gDpTransport.stream.faulted&&!gDpTransport.pipeline.faulted;
 // 831: ... and the whole return still fits in the inbox (n48dpringreturn::room_for_return); otherwise the return is NOT READY.
 f.ringContinuationKnown=f.transportUnpoisoned&&gDpTransport.ring.wptr==gDpTransport.ring.rptr&&
  n48dpringreturn::mode_room_for_return(gDpTransport.dmubModeBound,gDpTransport.ring.capacity,gDpTransport.ring.wptr);   // 832: always in DAL mode (the ring wraps)
 f.clockHeld=amdgpu::dal_dp_clock_held(f.lease);f.memoryPolicyHeld=amdgpu::dal_dp_memory_held_ready(f.lease);
 f.allPinsHeld=dp160ReturnHdmiPins(f.lease)&&c.fb->healthy();
 if(gScan.lock){IOLockLock(gScan.lock);
  f.originalTableRetained=gScan.dpOriginal.matches(f.generation,f.lease)&&gScan.dpOriginal.mc==saved.singleMc;
  IOLockUnlock(gScan.lock);}
 if(dpprod::second())f.originalTableRetained=saved.singleMc!=0u&&saved.singleMc==dpprod::surfaceA();   // stage 6: the single plane the return restores is surface A
 f.originalSourceImmutable=c.pausedOrLive();f.privateProducerPauseQualified=f.healthyLivePair;
 f.providerReturnQualified=c.fb->mode160Live();
 if(dpprod::second())f.cursorReturnQualified=true;   // stage 6: no engine cursor (and no lock) on the second display
 else{IOLockLock(c.cursor->lock);f.cursorReturnQualified=c.cursor->prepared&&!c.cursor->failed&&c.cursor->active&&c.cursor->hw.old_retired;IOLockUnlock(c.cursor->lock);}
 f.secondarySyncCaptured=n48dpclockcontract::same_profile(saved.stream,c.originalStream)&&saved.registers.valid;
 return (f.healthyLivePair?1u:0u)|(f.transportUnpoisoned?2u:0u)|(f.ringContinuationKnown?4u:0u)|(f.clockHeld?8u:0u)|
  (f.memoryPolicyHeld?16u:0u)|(f.allPinsHeld?32u:0u)|(f.originalTableRetained?64u:0u)|(f.originalSourceImmutable?128u:0u)|
  (f.privateProducerPauseQualified?256u:0u)|(f.providerReturnQualified?512u:0u)|(f.cursorReturnQualified?1024u:0u)|
  (f.secondarySyncCaptured?2048u:0u);
}
// roadmap-4k160 799: read-only readiness of a return, usable any number of times; it changes nothing and spends nothing.
// pre bits (low byte; 800 adds the retained-guard bits 8..15, see below): 0 return hardware unbound, 1 clock connection not failed, 2 prepared, 3 clock state Held, 4 saved link rate is
// HBR2 or HBR3, 5 provider + cursor present, 6 / 7 the two one-attempt latches are still fresh. facts: dp160ReturnFacts.
static __attribute__((used)) bool dp160ReturnReadiness(const n48return60::Saved&saved,uint32_t*preOut,uint32_t*factsOut){
 auto&r=gDp160ReturnHardware;auto&c=gDp160ClockConnection;
 const uint32_t pre=(!r.bound?1u:0u)|(!c.failed?2u:0u)|(c.prepared?4u:0u)|(c.report.state==n48shared::State::Held?8u:0u)|
  (dcn41_dp_profile60_bw_code(saved.stream.link_khz)?16u:0u)|((c.fb&&c.cursor&&(dpprod::second()||c.cursor->lock))?32u:0u)|
  (__atomic_load_n(&gDp160ReturnHardwareOperation,__ATOMIC_ACQUIRE)==0u?64u:0u)|
  (__atomic_load_n(&gDp160ReturnOperation,__ATOMIC_ACQUIRE)==0u?128u:0u);
 uint32_t facts=0,keep=0;n48return60::Facts f{};
 if(pre&32u){
  facts=dp160ReturnFacts(saved,f);
  // roadmap-4k160 800: what the engine's own "retained" guard needs before its first step (it is not part of the facts):
  // bit 8 scan hold healthy, 9 DAL HDMI owner, 10 presentation owner, 11 HDMI pins, 12 DAL memory held, 13 DAL clock held,
  // 14 provider healthy, 15 producer paused + drained. Reported in the upper byte of pre (all good = 0xffff).
  keep=(dpprod::scanDpHoldHealthy(saved.generation)?0x100u:0u)|(amdgpu::dal_hdmi_owned(saved.lease)?0x200u:0u)|
   (gHdmiLease.presentation_owner(saved.lease)?0x400u:0u)|(dp160ReturnHdmiPins(saved.lease)?0x800u:0u)|
   (amdgpu::dal_dp_memory_held_ready(saved.lease)?0x1000u:0u)|(amdgpu::dal_dp_clock_held(saved.lease)?0x2000u:0u)|
   (c.fb->healthy()?0x4000u:0u)|(c.pausedOrLive()?0x8000u:0u);
 }
 if(preOut)*preOut=pre|keep;if(factsOut)*factsOut=facts;
 N48LOG("DP return readiness: DMUB inbox write pointer %u of %u (mode %u, ring %s): a return %s",gDpTransport.ring.wptr,gDpTransport.ring.capacity,
  gDpTransport.dmubModeBound,n48dpringreturn::wraps(gDpTransport.dmubModeBound)?"wraps":"does not wrap",
  n48dpringreturn::mode_room_for_return(gDpTransport.dmubModeBound,gDpTransport.ring.capacity,gDpTransport.ring.wptr)?"fits":"DOES NOT FIT (restart to go back to 60 Hz)");
 N48LOG("DP return readiness: pre 0x%04x/0xffff facts 0x%03x/0xfff; link %u kHz, clock state %u, transport active %u locked %u faulted %u, DMUB busy %u, single mc %#llx bytes %llu",
  pre|keep,facts,saved.stream.link_khz,(unsigned)c.report.state,(unsigned)gDpTransport.active,(unsigned)gDpTransport.locked,
  (unsigned)gDpTransport.faulted,(unsigned)__atomic_load_n(&gDmBusy,__ATOMIC_ACQUIRE),
  (unsigned long long)saved.singleMc,(unsigned long long)saved.singleBytes);
 // 800: the two halves of fact 5 separately (HDMI: gate closed? strict snapshot / open pins; provider poll bits: 1 call,
 // 2 identity, 4 held, 8 ready, 16 closing, 32 active, 64 acquired, 128 released60; healthy = 0x4f).
 if(pre&32u)N48LOG("DP return readiness detail: HDMI gate ready %u presentation owner %u pins(open) %u validate(closed) %u; provider poll 0x%02x healthy %u",
  (unsigned)hdmiLeaseReady(saved.lease),(unsigned)gHdmiLease.presentation_owner(saved.lease),(unsigned)hdmiBuffersPinnedOpen(saved.lease),
  (unsigned)hdmiBuffersValidate(saved.lease),c.fb->pollBits(),(unsigned)c.fb->healthy());
 return pre==0xffu&&keep==0xff00u&&facts==0xfffu;
}
// roadmap-4k160 799: what the return engine and its hardware objects recorded (CPU state only, no IO except the AUX pad read).
static __attribute__((used)) void dp160ReturnLog(const n48return60::Report&x){
 auto&r=gDp160ReturnHardware;auto&t=r.transport;const auto&tr=t.link.training;
 const auto&st=gDp160Return.stream_state();const auto&rs=gDp160Return.restore_state();
 N48LOG("DP return: result %u phase %u attempted %u mutation %u resumed %u mainHz %u clockMayBeHeld %u; register stage %u error %u (restore stage %u step %u first %u); stream stage %u first %u dsc_off %u link_ready %u attributes %u enabled %u",
  (unsigned)x.result,(unsigned)x.phase,(unsigned)x.attempted,(unsigned)x.displayMutationPossible,(unsigned)x.desktopResumed,x.mainHz,
  (unsigned)x.clockMayBeHeld,x.registerStage,x.registerError,rs.stage,rs.step,rs.first_error,
  st.stage,st.first_error,(unsigned)st.dsc_off,(unsigned)st.link_ready,(unsigned)st.attributes_ready,(unsigned)st.enabled);
 N48LOG("DP return hw: bound %u started %u failed %u stage %u; transport active %u faulted %u; stop started %u complete %u stage %u first %u; source started %u ready %u stage %u first %u reason %u reg %#x value %#x; phy poisoned %u first %d khz %u; clock fault %u state %u",
  (unsigned)r.bound,(unsigned)r.started,(unsigned)r.failed,r.stage,(unsigned)t.active,(unsigned)t.faulted,
  (unsigned)t.stop.started,(unsigned)t.stop.complete,t.stop.stage,t.stop.first_error,
  (unsigned)t.source.started,(unsigned)t.source.ready,t.source.stage,t.source.first_error,t.source.diag.reason,t.source.diag.reg,t.source.diag.value,
  (unsigned)t.phy.poisoned,t.phy.first_error,t.phy.symbol_khz,
  (unsigned)gDp160ClockConnection.report.first,(unsigned)gDp160ClockConnection.report.state);
 // WHY the adapter refused (StopAdapterReason in navi48_dp_transport.inc: 1 state, 2 fault, 3 deadline, 5 latched, 10 lease, 11 buffers,
 // 12 scan hold, 15 provider, 17 stable register rule: address = segment-2 offset, expected / observed = its value, 20.. MMIO read / write).
 N48LOG("DP return adapter: first refusal reason %u address %#llx expected %#llx observed %#llx (diagnosing %u)",
  t.stopAdapterReason,(unsigned long long)t.stopDiagAddress,(unsigned long long)t.stopDiagExpected,(unsigned long long)t.stopDiagObserved,(unsigned)t.stopDiagnosing);
 N48LOG("DP return training: attempted %u faulted %u equalized %u stage %u iteration %u first %u; status %02x %02x %02x %02x %02x %02x; vs %u pe %u",
  (unsigned)tr.attempted,(unsigned)tr.faulted,(unsigned)tr.equalized,tr.stage,tr.iteration,(unsigned)tr.first_error,
  tr.status[0],tr.status[1],tr.status[2],tr.status[3],tr.status[4],tr.status[5],(unsigned)tr.voltage,(unsigned)tr.preemphasis);
 if(r.started)t.logAuxDiag("return");
 // 801: when each phase began (ms): Pause PairEnd CursorOff Blank DscOff LinkStop Registers Source Train TrainingExit
 // Attributes StreamEnable Unblank Measure Single Publish Release; then the end. A phase that never ran shows 0.
 N48LOG("DP return timing ms: %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u; end %u",
  x.phaseMs[1],x.phaseMs[2],x.phaseMs[3],x.phaseMs[4],x.phaseMs[5],x.phaseMs[6],x.phaseMs[7],x.phaseMs[8],x.phaseMs[9],
  x.phaseMs[10],x.phaseMs[11],x.phaseMs[12],x.phaseMs[13],x.phaseMs[14],x.phaseMs[15],x.phaseMs[16],x.phaseMs[17],x.endMs);
 const auto&d=gDp160DesktopReturn.report();
 N48LOG("DP return desktop handback: phase %u (0 admission 1 cursor 2 scan 3 HDMI 4 provider 5 producer 6 complete 7 fault) attempted %u resumed %u; provider poll 0x%02x released60 %u; HDMI open %u scan open %u provider open %u",
  (unsigned)d.phase,(unsigned)d.attempted,(unsigned)d.resumed,gDp160ClockConnection.fb?gDp160ClockConnection.fb->pollBits():0u,
  gDp160ClockConnection.fb?(unsigned)gDp160ClockConnection.fb->released60:0u,(unsigned)gDp160ClockConnection.desktopHdmiOpen,
  (unsigned)gDp160ClockConnection.desktopScanOpen,(unsigned)gDp160ClockConnection.desktopProviderOpen);
}
static __attribute__((used)) n48return60::Report dp160ReturnDesktop(const n48return60::Saved&saved){
 uint32_t expected=0;
 if(!__atomic_compare_exchange_n(&gDp160ReturnHardwareOperation,&expected,1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)){
  if(expected==2)return gDp160ReturnHardwareReport;
  n48return60::Report busy{};busy.result=n48return60::Result::Busy;return busy;
 }
 const auto finish=[](n48return60::Report result){gDp160ReturnHardwareReport=result;__atomic_store_n(&gDp160ReturnHardwareOperation,2u,__ATOMIC_RELEASE);return result;};
 auto&r=gDp160ReturnHardware;auto&c=gDp160ClockConnection;
 if(r.bound||c.failed||!c.prepared||c.report.state!=n48shared::State::Held||
    !dcn41_dp_profile60_bw_code(saved.stream.link_khz)||!c.fb||!c.cursor||(!dpprod::second()&&!c.cursor->lock))return finish({});
 const auto start=Dp160ReturnHardware::now(nullptr);if(start>UINT64_MAX-n48return60::BudgetUs)return finish({});
 r.saved=saved;r.bound=true;r.end=start+n48return60::BudgetUs;
 n48return60::Facts f{};const uint32_t facts=dp160ReturnFacts(saved,f);
 const auto result=finish(dp160Return60(saved,f,r.binding()));
 N48LOG("DP return facts at start: 0x%03x/0xfff",facts);dp160ReturnLog(result);
 return result;
}
}
