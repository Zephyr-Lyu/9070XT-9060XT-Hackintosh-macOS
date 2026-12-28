// Actual160->60 trial binding. Included after legacy link-test/return adapters.
// Persistent storage survives any partial handoff; no reset or automatic retry.
#include "navi48_dp_abort_runtime.inc"
#include "navi48_dp160_rounds.h"   // roadmap-4k160 824 (D1b-1): the round-status bits (pure)
namespace {
bool dp160_armed(){uint32_t value=0;return (PE_parse_boot_argn("navi48-dp160-trial",&value,sizeof(value))&&value==1)||dp4kActive();}
bool dp160_diag_armed(){uint32_t value=0;return PE_parse_boot_argn("navi48-smu-transport-diag",&value,sizeof(value))&&value==1;}
static uint64_t gWakeSampleUs;
struct Dp160Trial : DpLinkTest {
 uint64_t wakeSampleUs=0;
 bool wakeThermal(uint64_t issued,n48thermal::State &receipt) {
  if(!issued || !gDcn.dev || !dp2EngineTarget() || !lease ||
     !amdgpu::dal_dp_wake_thermal_copy(*gDcn.dev,lease,issued,&receipt))return false;
  return n48s3arm::wake_permit(s3SecondReady(),gDpPairHz,issued,receipt.lastUs,now_us(),
      receipt.validUntil,receipt.qualified&&!receipt.stopped,receipt.samples,receipt.bootSeeded);
 }
 n48thermal::State thermal{};n48fixed::State policy{};
 n48return60::Saved saved{};n48return60::Report returned{};
 uint64_t originalBytes=0;bool clockOnly=false;
 DpPreparationAbort cancellation{*this};
 Dp160Trial(){targetHz=160;}
 bool admitted(){return dp160_armed()&&gDp160ForwardOwner==static_cast<DpLinkTest*>(this)&&
  !abort()&&gDcn.dev&&amdgpu::smu_boot_dpm_enabled()&&!amdgpu::smu_early_dal_blocked()&&source_precheck();}
 // Option 4, stage 6: beside a foreign main display the boot's clock hold already owns the HDMI / DAL gate, the memory policy and the DCF
 // pin for the whole boot (the second display's 4K60 runs on its floors). A second owner is impossible (first hardware trial, 9 Dec 2026:
 // MemoryQuery refused after 14 ms). The first transaction runs under THAT owner: its reservation is in exactly the state this
 // transaction's own reservation would be in after MemoryQuery / Memory / Policy (reserved, presentation open, nothing mutated).
 // No message here; the two thermal samples that follow renew the permit under the same owner (as a round does).
 bool foreignOwner=false;
 bool adopt_foreign(uint32_t t,uint64_t end){
  if(now_us()>=end||dplt_closing()||!source_precheck())return false;
  (void)dpForeignHold(nullptr,&memory,&policy);
  gen=scanGeneration();lease=t;leaseTaken=true;foreignOwner=true;
  const bool gate=gHdmiLease.owns(t)&&!gHdmiLease.presentation_only();
  const bool dal=amdgpu::dal_hdmi_owned(t);
  const bool mem=dal&&amdgpu::dal_dp_memory_held_ready(t);
  const bool pol=mem&&amdgpu::dal_dp_fixed_policy_held(*gDcn.dev,t);
  N48LOG("DP160 foreign owner adopted: token %u generation %u; gate %u DAL %u memory held %u DCF policy held %u",t,gen,(unsigned)gate,(unsigned)dal,(unsigned)mem,(unsigned)pol);
  if(mem&&!pol)amdgpu::dal_dp_fixed_policy_explain(*gDcn.dev,t);
  return gate&&dal&&mem&&pol&&now_us()<end&&!dplt_closing()&&gen==scanGeneration();
 }
 bool query(uint64_t end){
  uint32_t t=0;foreignOwner=false;
  if((dpprod::second()||dp4kActive())&&dpMainForeign()&&dpForeignHold(&t,nullptr,nullptr))return adopt_foreign(t,end);
  bool attempted=false;return memory_query(end,&attempted);
 }
 bool inherit_memory(uint64_t end){
  if(foreignOwner){clockPolicy=n48dpclock::Ready;return amdgpu::dal_dp_memory_held_ready(lease)&&now_us()<end;}
  bool attempted=false;return memory_acquire(end,&attempted);
 }
 bool sample(bool second,uint64_t end){
  const bool ready=amdgpu::dal_dp_thermal_observe(*gDcn.dev,lease,&thermal,end);
  if(thermal.stopped)return false;
  return second?ready&&thermal.qualified&&thermal.samples==2:
   !ready&&thermal.samples==1&&thermal.reason==n48thermal::Reason::Baseline;
 }
 bool separate_samples(uint64_t end){
  if(!thermal.lastUs||thermal.lastUs>UINT64_MAX-n48thermal::MinSeparationUs)return false;
  const auto target=thermal.lastUs+n48thermal::MinSeparationUs;
  if(target>=end)return false;
  uint64_t last=now_us();
  for(unsigned n=0;n<2100;++n){
   const auto now=now_us();if(now<last||now>=end||abort())return false;last=now;
   if(now>=target)return true;IOSleep(1);
  }
  return false;
 }
 bool pin_dcf(uint64_t end){
  if(foreignOwner)return amdgpu::dal_dp_fixed_policy_held(*gDcn.dev,lease)&&now_us()<end;   // stage 6: pinned by the boot's hold
  return amdgpu::dal_dp_fixed_policy_acquire(*gDcn.dev,lease,&policy,end);
 }
 bool preflight(uint64_t end){return dpAbortProviderCapable()&&DpLinkTest::preflight(end);}
 bool mark_mutation(){return cancellation.captureBaseline()&&DpLinkTest::mark_mutation();}
 bool finish_thermal_only(){
  if(mutationMarked||pauseRequested||holdTaken||begun||!leaseTaken)return false;
  return hdmiLeaseKeepOpen(lease);
 }
 bool capture(uint64_t end){
  // surface() recorded the retained original allocation, before capture swaps
  // mc/bytes to the private snapshot. Save the exact original capacity now.
  originalBytes=bytes;return DpLinkTest::capture(end);
 }
 bool cursor_off(uint64_t end){return now_us()<end&&!abort()&&(dpprod::second()||gDpCursor.disable())&&now_us()<end;}
 bool raise720(uint64_t end){
  // roadmap-4k160 E15: quiesce() keeps its REQUESTED copy; the clock bridge must see the producer's
  // CURRENT acknowledged message (same N48DP_POLL check as Dp160ClockConnection::paused and dp_commit).
  // Read only; producerToken itself is left unchanged.
  n48dp_msg acked{};
  const IOReturn prc=dpprod::n1c_dp_pause_control(producerRef,N48DP_POLL,&producerToken,&acked,nullptr);
  if(prc!=kIOReturnSuccess||!n48dp_token(&producerToken,&acked)||acked.phase!=N48DP_ACKED||acked.fault||
     acked.generation!=gen||acked.session!=producerRef.id||!dpprod::n1c_dp_pause_drained(producerRef,producerToken)){
   N48LOG("DP160 clock raise refused: producer poll rc 0x%x token %u phase %u fault %u generation %llu/%u session %u/%u",
    (unsigned)prc,(unsigned)n48dp_token(&producerToken,&acked),(unsigned)acked.phase,(unsigned)acked.fault,
    (unsigned long long)acked.generation,gen,
    (unsigned)acked.session,(unsigned)producerRef.id);
   return false;
  }
  if(!clockOnly&&!n48abort::SharedClockRollbackQualified){
   N48LOG("DP160 clock advance refused: partial-clock rollback unqualified; cancelling preparation");
   return false;
  }
  const bool ok=dp160ConnectClocks(producerRef,acked,lease,gen,framebuffer,gDpCursor,
    mc,bytes,snapshot,queryProfile,end);
  if(ok)clockPhase=true;
  return ok&&now_us()<end&&!abort()&&clock_held();
 }
 bool cancel_clocks(uint64_t end){
  if(!clockOnly||!clockPhase||now_us()>=end||abort()||
     !gDp160ClockConnection.cancelPreparation(end))return false;
  // The receipt keeps mutation history. Resume only through the complete
  // provider/native/scan cancellation chain, never by clearing clockPhase.
  return now_us()<end&&cancellation.run();
 }
 bool register_stage(unsigned n,uint64_t end){return n<9&&stage(static_cast<n48dpco::Stage>(n),end);}
 void fill_saved(){
  saved.bootEpoch=gDp160ClockConnection.lease.epoch;saved.generation=gen;saved.lease=lease;
  saved.singleMc=privateFrame.sourceMC;saved.singleBytes=originalBytes;saved.pitchBytes=15360;
  saved.registers=snapshot;saved.stream=queryProfile;
 }
 // roadmap-4k160 799 (op 7): the return engine started and failed part-way. Same terminal retention as the tail of
 // retain_failure, WITHOUT the preparation cancellation (that undo belongs to a forward that never reached Live).
 void retain_after_return(){
  if(leaseTaken)(void)gHdmiLease.close_present(lease);
  dpprod::scanDpHoldFault(gen);framebuffer.quarantine();
  if(begun)(void)gDpTransport.fail();
  if(pauseRequested){n48dp_msg request=producerToken,out{};request.fault=N48DP_F_GPU_UNKNOWN;
   (void)dpprod::n1c_dp_pause_control(producerRef,N48DP_FAULT,&request,&out,nullptr);}
 }
 bool return_desktop(uint64_t end){
  if(now_us()>=end||abort()||!live||!originalBytes)return false;
  fill_saved();
  returned=dp160ReturnDesktop(saved);
  return returned.result==n48return60::Result::Complete&&returned.desktopResumed&&
   now_us()<end&&!abort();
 }
 // ---- roadmap-4k160 827 (D1b-2): ANOTHER 60 -> 160 round in the same boot (n48dp160::Coordinator::run_round) ----
 bool roundAdmitted=false;     // set by op 6's round entry once the read-only facts and dry steps passed; consumed by round_ready
 bool roundGateClosed=false;   // preflight_round closed the HDMI presentation gate (reopened if the round stops before the mark)
 bool round_ready(){const bool ok=roundAdmitted&&!abort();roundAdmitted=false;return ok;}
 bool admitted_round(){return roundMode&&admitted();}
 // Forget the finished transaction's bookkeeping. Kept: the lease (owner), the scan generation, the memory / DCF policy state,
 // the thermal record and the framebuffer owner object. Called by dp160RoundResetApply after every other layer was re-armed.
 void rearm_round_state(){
  producerRef={};producerToken={};privateFrame={};framePool={};movingActive=false;copyReport={};
  snapshotPrepared=snapshotActive=false;pauseRequested=mutationMarked=false;
  quiesceStep=quiesceRc=quiescePolls=0;quiesceStart=0;
  holdTaken=begun=clockPhase=live=haveExt=measured=false;mc=bytes=0;
  bzero(&snapshot,sizeof(snapshot));bzero(&clock,sizeof(clock));waits=n48dplt::Waits{};
  bzero(base,sizeof(base));bzero(ext,sizeof(ext));bzero(dsc,sizeof(dsc));bzero(fec,sizeof(fec));
  sink=dscCheck=0xffffffffu;mainBefore=mainAfter=hdmiBefore=hdmiAfter=0;windowUs=measuredAtNs=0;
  pairStep=pairIter=pairLastState=0;pairRc=0;pairT0=0;pairLogged=false;
  bzero(&saved,sizeof(saved));returned=n48return60::Report{};originalBytes=0;clockOnly=false;
  roundMode=true;roundGateClosed=false;
 }
 // Adopt: the owner, every pin, the memory floor and the fixed DCF policy were never released; only the DISP / DPP raise was
 // (the shared clock controller is Fresh again). CPU checks first, then the thermal permit is renewed.
 // roadmap-4k160 830 (live 829 stopped a round at Clock, shared clock fault Send): the DAL sender refuses the 720 MHz hard-min
 // messages unless the thermal permit is CURRENT (two metrics samples, valid 5 s; smu_dp_thermal_current). 827..829 skipped the
 // sampling in a round. After the long pause since round 1 the first sample is a new baseline (n48thermal::observe), the second
 // one qualifies: exactly the first round's ThermalFirst / ThermalWait / ThermalSecond, under the same retained owner.
 bool adopt_round(uint64_t end){
  const bool owner=leaseTaken&&lease&&gHdmiLease.presentation_owner(lease)&&amdgpu::dal_hdmi_owned(lease);
  const bool pins=owner&&hdmiBuffersPinnedOpen(lease);
  const bool floors=owner&&gDcn.dev&&amdgpu::dal_dp_memory_held_ready(lease)&&amdgpu::dal_dp_fixed_policy_held(*gDcn.dev,lease)&&
   clockPolicy==n48dpclock::Ready;
  const bool clockFree=owner&&!amdgpu::dal_dp_clock_held(lease);
  const bool scan=gen&&gen==scanGeneration()&&dpprod::scanDpReturnedHealthy(gen,lease);
  const bool fresh=!mutationMarked&&!pauseRequested&&!holdTaken&&!begun&&!live&&framebuffer.releasedHealthy();
  N48LOG("DP160 round adopt: owner %u pins %u policy %u clock-free %u scan %u fresh %u; lease %u generation %u",
   (unsigned)owner,(unsigned)pins,(unsigned)floors,(unsigned)clockFree,(unsigned)scan,(unsigned)fresh,lease,gen);
  if(!(now_us()<end&&!abort()&&owner&&pins&&floors&&clockFree&&scan&&fresh))return false;
  // No extra SMU table export while WindowServer is reacquiring its planes.
  // Revalidate ownership, lifetime and expiry after the round reset as well.
  if(wakeSampleUs){
   const uint64_t issued=wakeSampleUs;wakeSampleUs=0;
   const bool valid=wakeThermal(issued,thermal);
   N48LOG("DP160 S3: wake samples revalidated %u",unsigned(valid));
   return valid && now_us()<end && !abort();
  }
  bool first=false,apart=false,second=false;
  for(unsigned tries=0;tries<4u&&now_us()<end&&!abort();++tries){
   if(tries){amdgpu::smu_s3_dp_thermal_reset();thermal={};IOSleep(300);}
   first=sample(false,end);
   apart=first&&separate_samples(end);
   second=apart&&sample(true,end);
   if(second||!thermal.stopped||thermal.reason!=n48thermal::Reason::Power)break;
  }
  N48LOG("DP160 round adopt: thermal permit renewed %u (baseline %u separated %u qualified %u; samples %u reason %u stopped %u; edge %u hotspot %u memory %u C; %u W; valid until %llu us, now %llu)",
   (unsigned)second,(unsigned)first,(unsigned)apart,(unsigned)second,thermal.samples,(unsigned)thermal.reason,(unsigned)thermal.stopped,
   (unsigned)thermal.last.edgeC,(unsigned)thermal.last.hotspotC,(unsigned)thermal.last.memoryC,(unsigned)thermal.last.socketW,(unsigned long long)thermal.validUntil,(unsigned long long)now_us());
  return second&&now_us()<end&&!abort()&&amdgpu::dal_dp_memory_held_ready(lease)&&amdgpu::dal_dp_fixed_policy_held(*gDcn.dev,lease);
 }
 // Preflight of a round: the first round's checks, except that the lease is already the presentation-only owner, so the gate is
 // closed with close_present (as the return's Pause step does) and the HDMI buffer snapshot is taken again.
 bool preflight_round(uint64_t end){
  if(!dpAbortProviderCapable()){N48LOG("DP160 round preflight refused: the framebuffer does not accept another round (RDNA4FB 0.0.6 needed)");return false;}
  if(!leaseTaken||!clock_admission()||!amdgpu::dal_dp_memory_held_ready(lease)||clockPolicy!=n48dpclock::Ready||gen!=scanGeneration()||
     !source_precheck()){N48LOG("DP160 round preflight refused: owner / policy / generation / source pre-check");return false;}
  if(!route_ready())return false;
  if(!dplt_cursor_ready()){N48LOG("DP160 round preflight refused: cursor image ingress unavailable; producer not paused");return false;}
  const IOReturn ownerRc=dpprod::n1c_dp_pause_owner(gen,&producerRef,&producerToken);
  if(ownerRc!=kIOReturnSuccess){N48LOG("DP160 round preflight refused: producer-owner rc 0x%x generation %u",(unsigned)ownerRc,gen);return false;}
  if(!gHdmiLease.close_present(lease)){N48LOG("DP160 round preflight refused: HDMI presentation close lease %u",lease);return false;}
  roundGateClosed=true;
  const uint64_t drain=now_us()+200000ull;
  while(!hdmiLeaseReady(lease)&&now_us()<drain&&now_us()<end&&!dplt_closing())IOSleep(1);
  if(!hdmiLeaseReady(lease)){N48LOG("DP160 round preflight refused: HDMI drain lease %u",lease);return false;}
  const auto captureEnd=now_us()+100000ull;
  if(now_us()>=end||!hdmiBuffersRecapture(lease,captureEnd<end?captureEnd:end)){N48LOG("DP160 round preflight refused: HDMI buffer recapture lease %u",lease);return false;}
  if(gen!=scanGeneration()){N48LOG("DP160 round preflight refused: producer generation changed");return false;}
  if(!dplt_cursor_ready()){N48LOG("DP160 round preflight refused: cursor readiness changed; producer not paused");return false;}
  N48LOG("DP160 round preflight ready: generation %u lease %u; producer request %llu so far",gen,lease,(unsigned long long)producerToken.request);
  return now_us()<end&&!dplt_closing();
 }
 // Mark of a round. The lease already carries its mutation history and the scan table is still retained by the returned hold, so
 // there is no reservation step and, in this build, NO preparation cancellation: a failure after this point is terminal.
 bool mark_round(){
  if(!clock_admission()||!amdgpu::dal_dp_memory_held_ready(lease)||gen!=scanGeneration()||dplt_closing())return false;
  mutationMarked=true;
  return hdmiLeaseMutating(lease);
 }
 bool round_reopen_hdmi(){
  bool reopened=false;
  dpltHdmiTouch();   // 828: before the gate opens (see dp160DesktopHdmi)
  for(unsigned n=0;n<3000&&!reopened;++n){reopened=gHdmiLease.reopen_present(lease);if(!reopened)IOSleep(1);}
  if(reopened)dpltHdmiTouch();
  return reopened;
 }
 void retain_round_failure(){
  if(!mutationMarked&&!pauseRequested&&!holdTaken&&!begun){
   // Before the mark only the presentation gate was closed. Open it again; the 60 Hz desktop was never touched.
   const bool reopened=!roundGateClosed||round_reopen_hdmi();
   N48LOG("DP160 round stopped before the mark: nothing was changed; HDMI presentation gate closed %u reopened %u",(unsigned)roundGateClosed,(unsigned)reopened);
   return;
  }
  if(pauseRequested&&!holdTaken&&!snapshotPrepared&&!begun&&!framebuffer.healthy()&&framebuffer.releasedHealthy()){
   // The producer was asked to pause but nothing else happened (no scan hold, no private buffer, the framebuffer writers were not
   // taken again). If it acknowledged, resume it and reopen the gate: the single-pipe 60 Hz desktop continues. One attempt.
   n48dp_msg resumed{};
   const IOReturn rc=dpprod::n1c_dp_pause_resume(producerRef,&producerToken,&resumed);
   const bool reopened=rc==kIOReturnSuccess&&round_reopen_hdmi();
   N48LOG("DP160 round stopped at the producer pause: resume rc 0x%x phase %u fault %u; HDMI presentation reopened %u",(unsigned)rc,(unsigned)resumed.phase,
    (unsigned)resumed.fault,(unsigned)reopened);
   if(reopened)return;
  }
  // Unknown partial state: the same terminal retention as the first round without its cancellation chain.
  N48LOG("DP160 round failed after the mark: ownership retained, no restore (restart to recover)");
  if(leaseTaken)(void)gHdmiLease.close_present(lease);
  dpprod::scanDpHoldFault(gen);framebuffer.quarantine();
  if(begun)(void)gDpTransport.fail();
  if(pauseRequested){n48dp_msg request=producerToken,out{};request.fault=N48DP_F_GPU_UNKNOWN;
   (void)dpprod::n1c_dp_pause_control(producerRef,N48DP_FAULT,&request,&out,nullptr);}
 }
 void retain_failure(const n48dp160::Report&){
  if(roundMode){retain_round_failure();return;}   // 827
  // Before mutation, undo only a software presentation barrier. Keep the
  // mailbox reservation and attempt spent, including an unsent policy refusal.
  if(!mutationMarked&&!pauseRequested&&!holdTaken&&!begun){
   if(leaseTaken)(void)hdmiLeaseKeepOpen(lease);return;
  }
  // roadmap-4k160 777: a full-160 failure after a completed, held clock raise
  // but BEFORE any modeset write gets the same bounded clock inverse as op 5
  // (live-qualified by 776). Every Codex guard stays: Held report, unchanged
  // preparation-only transport/modeset state, measured original 60/165.
  if(!clockOnly&&clockPhase&&!live&&!gDpTransport.modes.mutation_attempted&&!gDpTransport.stop.started&&
     !gDpTransport.source.started&&!gDpTransport.pipeline.started&&!cancellation.retained){
   const uint64_t e=now_us()+n48dp160::ReturnUs;
   const bool undone=gDp160ClockConnection.cancelPreparation(e);
   N48LOG("DP160 early undo before modeset write: clock inverse %u",undone);
   if(undone&&cancellation.run())return;
  }
  if(cancellation.run()||cancellation.retained)return;
  // No firmware, AUX or display restoration after an unknown partial state.
  if(leaseTaken)(void)gHdmiLease.close_present(lease);
  dpprod::scanDpHoldFault(gen);framebuffer.quarantine();
  if(begun)(void)gDpTransport.fail();
  if(pauseRequested){n48dp_msg request=producerToken,out{};request.fault=N48DP_F_GPU_UNKNOWN;
   (void)dpprod::n1c_dp_pause_control(producerRef,N48DP_FAULT,&request,&out,nullptr);}
 }
};
static Dp160Trial gDp160Trial;
static n48dp160::Coordinator<Dp160Trial> gDp160Coordinator{gDp160Trial};
static uint32_t gDp160Operation; //0 fresh,1 busy,2 immutable cached completion
static Navi48Dp160TrialReport gDp160Cached{};
static void dp160_fill_from(Navi48Dp160TrialReport&r,const n48dp160::Report&s,const Dp160Trial&t){
 r.version=1;r.size=sizeof(r);r.result=static_cast<uint32_t>(s.result);r.phase=static_cast<uint32_t>(s.phase);
 r.firstPhase=static_cast<uint32_t>(s.first);r.registerStage=s.stage;r.displayPossible=s.displayPossible;
 r.returnedDesktop=s.returnedDesktop||t.cancellation.report.desktopResumed;r.thermalReason=static_cast<uint32_t>(t.thermal.reason);r.thermalSamples=t.thermal.samples;
 r.fixedPolicyPhase=static_cast<uint32_t>(t.policy.phase);r.fixedPolicyFault=static_cast<uint32_t>(t.policy.first);
 r.dcfDeepSleepAck=t.policy.deepSleepAck;r.fixedPolicyMessages=t.policy.messages;r.memoryFault=static_cast<uint32_t>(t.memory.first);
 const auto&m=t.thermal.memory;const auto&v=t.thermal.last;
 r.uclkMHz=m.uclkMHz;r.fclkMHz=m.fclkMHz;r.socMHz=m.socMHz;r.dcfMHz=m.dcfMHz;
 r.edgeC=v.edgeC;r.hotspotC=v.hotspotC;r.memoryC=v.memoryC;r.fanRPM=v.fanRPM;r.socketW=v.socketW;
 r.mainFrames=(t.mainAfter-t.mainBefore)&0xffffffu;r.hdmiFrames=(t.hdmiAfter-t.hdmiBefore)&0xffffffu;r.windowUs=static_cast<uint32_t>(t.windowUs);
 r.clockState=static_cast<uint32_t>(gDp160ClockConnection.report.state);
 r.clockFault=static_cast<uint32_t>(gDp160ClockConnection.report.first);
 r.returnResult=static_cast<uint32_t>(t.returned.result);r.returnPhase=static_cast<uint32_t>(t.returned.phase);
 r.transportFault=gDpTransport.faulted;r.modeError=gDpTransport.modes.first_error;
 r.modeStage=gDpTransport.modes.stage;r.modeStep=gDpTransport.modes.step;
 r.quiesceStep=t.quiesceStep;r.quiesceRc=t.quiesceRc;r.lease=t.lease;r.generation=t.gen;
 r.thermalLastUs=t.thermal.lastUs;r.thermalUntilUs=t.thermal.validUntil;r.policySerial=t.policy.acknowledgedSerial;
}
static void dp160_fill(Navi48Dp160TrialReport&r){dp160_fill_from(r,gDp160Coordinator.status(),gDp160Trial);}
// (S3 resume) what the 160 Hz round needs that the cold light does not put back (0.1.51: 30 refusals in a row, "not ready,
// nothing changed": boot-proof rule seg2+0x16d8 0x103d1010 (was 0x103d1110), frontend row DOMAIN16_PG_STATUS gated (DSC0 power
// domain off), 45 of the round's 401 saved 60 Hz words different). s3RoundCapture() reads the power-domain configs and the boot-proof
// registers in the WORKING returned-60 state before the sleep; s3RoundPrep() after the resume writes those back (domains first, each
// waited for), then every one of the round's own saved words that differs (dcn41_dp160_modeset_snapshot_word list, masked).
namespace {
const uint16_t kS3Pg[10]={0x80u,0x82u,0x84u,0x86u,0x89u,0x8bu,0x8du,0x8fu,0x92u,0x98u};      // DOMAIN0..3, 16..19, 22, 25 PG_CONFIG (status = +1)
const uint16_t kS3Proof[8]={0x16ceu,0x16d7u,0x16d8u,0x16d9u,0x21b7u,0x21e0u,0x28d4u,0x291du};  // n48dpboot::stable without the hot-plug sense words
uint32_t gS3PgCfg[10],gS3PgSt[10],gS3Proof[8];bool gS3RoundHave=false;
}
// The boot round's policy sequence again on the new SMU epoch (navi48_dp160_prehold.inc does the same before the desktop):
// qualify the memory hold, acquire it, two thermal samples MinSeparationUs apart, pin the DCF policy. The lease of round 1 stays the
// owner token. Every step goes through the existing owned senders; a refusal leaves the round refused as before (60 Hz).
static uint32_t gS3DmFlagWas;   // The flag the return transport kept before the sleep (given back at the end of the resume)
// 0.1.218: the rest floors of a DP main display as a step of their own, BEFORE any display is lit (and long before the applications run).
// Between the two messages DPPCLK sits at PMFW's cold 125 MHz (0.1.63), too slow for a lit 4K. Until 0.1.217 both displays were lit by
// then and the applications had just been let in: on 28 Dec 2026 PMFW did not answer the DPPCLK floor (2 s), the policy was not held and
// the 4K stayed black. The wake before, same driver, 21 minutes earlier, was fine. WHY PMFW stops is not known; before the light it has
// neither a scanning pipe nor work of the applications beside the request. Linux has this order too (dc_commit_state: prepare_bandwidth
// raises the clocks before a stream is enabled), and the other two layouts (dp4kS3PreLightClocks, the second-port 4K)
// had their floors before their 4K was lit already. 0 = both held, 1 = nothing was sent (no DP owner, the mailbox was busy: the policy
// step decides, as before), 2 = failed: the caller sends nothing more (the policy step would send the floors again).
uint32_t s3RestFloorsFirstImpl(char*note,size_t cap){
 if(note&&cap)note[0]=0;
 uint32_t foreignToken=0u;(void)dpForeignHold(&foreignToken,nullptr,nullptr);
 const uint32_t token=gDp160Trial.lease?gDp160Trial.lease:foreignToken;
 if(!gDcn.dev||!gDcn.armed||!token||amdgpu::smu_early_dal_blocked()){if(note)snprintf(note,cap,"rest floors not before the light: no lease (%u), no device or no DAL mailbox",token);return 1u;}
 // An owner from before the sleep keeps the deferred display notice from being sent (as it did when this came after the light).
 if(amdgpu::dal_dp_memory_owner_raw())(void)amdgpu::smu_s3_finish_display_notice(*gDcn.dev);
 amdgpu::smu_s3_dp_policy_reset();amdgpu::smu_s3_dp_thermal_reset();
 char fn[420];const uint32_t frc=amdgpu::dal_dp_s3_rest_floors(*gDcn.dev,fn,sizeof(fn));
 N48LOG("s3resume: rest floors before the light: %s",fn);
 if(note)snprintf(note,cap,"rest floors before the light: rc %u",frc);
 return frc==0u?0u:frc<=2u?1u:2u;   // 1, 2: refused before the first message
}
uint32_t s3PolicyReacquireImpl(char*note,size_t cap,bool restFloorsDone=false){
 __atomic_store_n(&gWakeSampleUs,0ull,__ATOMIC_RELEASE);
 if(note&&cap)note[0]=0;
 auto&t=gDp160Trial;
 uint32_t foreignToken=0u;
 const bool haveForeign=dpForeignHold(&foreignToken,nullptr,nullptr);
 const uint32_t token=t.lease?t.lease:foreignToken;
 if(!gDcn.dev||!gDcn.armed){if(note)snprintf(note,cap,"no lease (%u) or no device",token);return 1u;}
 if(!token){
  if(dp4kActive()){
   if(!restFloorsDone){
    amdgpu::smu_s3_dp_policy_reset();amdgpu::smu_s3_dp_thermal_reset();
    char fn[420];const uint32_t frc=amdgpu::dal_dp_s3_rest_floors(*gDcn.dev,fn,sizeof(fn));
    N48LOG("s3resume: round policy (dp4k Boot60): rest floors (rc %u): %s",frc,fn);
    if(frc!=0u){if(note)snprintf(note,cap,"dp4k Boot60 rest floors failed (rc %u)",frc);return 2u;}
   }
   char cn[600];const bool rb=amdgpu::dal_dp_shared_clock_s3_rebase(*gDcn.dev,0u,cn,sizeof(cn),gDcn.seg[1]);
   N48LOG("s3resume: round policy (dp4k Boot60): shared clock %s: %s",rb?"rebased":"NOT rebased",cn);
   if(note)snprintf(note,cap,"dp4k Boot60: no lease yet, shared clock %s",rb?"rebased":"NOT rebased");
   return rb?0u:2u;
  }
  if(note)snprintf(note,cap,"no lease (%u) or no device",token);return 1u;
 }
 amdgpu::smu_s3_dp_policy_reset();amdgpu::smu_s3_dp_thermal_reset();
 if(!restFloorsDone && dp2EngineTarget() && dpMainForeign() &&
    !amdgpu::smu_s3_finish_display_notice(*gDcn.dev)){
  if(note)snprintf(note,cap,"deferred S3 DAL notification failed; no retry");
  return 2u;
 }
 // The rest floors of DISPCLK / DPPCLK to the new PMFW start (no DP owner exists here), then the shared clock controller is
 // rebased on what PMFW gave for them (600000 or 620689) and the DENTIST fields agree again.
 if(!restFloorsDone){
  char fn[420];const uint32_t frc=amdgpu::dal_dp_s3_rest_floors(*gDcn.dev,fn,sizeof(fn));
  N48LOG("s3resume: round policy: rest floors: %s",fn);
  char cn[600];const bool rb=amdgpu::dal_dp_shared_clock_s3_rebase(*gDcn.dev,token,cn,sizeof(cn),gDcn.seg[1]);
  N48LOG("s3resume: round policy: shared clock %s after the floors (floors rc %u): %s",rb?"rebased":"NOT rebased",frc,cn);
 }
 const uint64_t t0=::now_ns()/1000ull,end=t0+20000000ull;
 n48dpmem::State mem{};n48thermal::State th{};n48fixed::State pol{};
 const bool q=amdgpu::dal_dp_memory_qualify(*gDcn.dev,token,&mem,end)&&amdgpu::dal_dp_memory_ready(token);
 const bool a=q&&amdgpu::dal_dp_memory_acquire(*gDcn.dev,token,&mem,end)&&amdgpu::dal_dp_memory_held_ready(token);
 bool t1=false,t2=false;unsigned tries=0;
 // Log WHY a sample was refused (reason + the values it judged), and try again for up to ~8 s: right after the wake the
 // clocks / fan / metrics table may still be settling. Every try starts a fresh baseline (two samples MinSeparationUs apart).
 // Up to 18 tries (still bounded by the 20 s deadline): after a SECOND sleep in one boot the card stayed at 127-133 W for 8 s
 // (first sleep: 114 W at try 5), the policy was not held and every 160 Hz round after it was refused (desktop stuck, 30 Nov 10:47).
 for(;a&&!t2&&tries<18u&&::now_ns()/1000ull<end;++tries){
  if(tries){amdgpu::smu_s3_dp_thermal_reset();th={};IOSleep(1000);}
  (void)amdgpu::dal_dp_thermal_observe(*gDcn.dev,token,&th,end);
  t1=th.samples==1u&&!th.stopped;
  if(t1){
   const uint64_t target=th.lastUs+n48thermal::MinSeparationUs;
   for(unsigned n=0;n<4000u&&::now_ns()/1000ull<target;n++)IOSleep(1);
   t2=amdgpu::dal_dp_thermal_observe(*gDcn.dev,token,&th,end)&&th.qualified&&th.samples==2u;
  }
  const auto&v=th.last;const auto&c=th.memory;
  N48LOG("s3resume: round policy: thermal try %u: samples %u qualified %u stopped %u reason %u (1 profile 2 policy 3 transport 4 layout 5 time 6 features 7 temperature 8 power 9 fan 10 throttling 11 owner 12 baseline 13 expired 15 memory); edge %u hot %u mem %u C fan %u rpm pwm %u %u W; soc %u uclk %u fclk %u dcf %u MHz channels %u (uclk min %u)",
   tries,th.samples,(unsigned)th.qualified,(unsigned)th.stopped,(unsigned)th.reason,v.edgeC,v.hotspotC,v.memoryC,v.fanRPM,v.pwm,v.socketW,
   c.socMHz,c.uclkMHz,c.fclkMHz,c.dcfMHz,c.channels,n48thermalmodel::UclkMinMHz);
 }
 const bool p=t2&&amdgpu::dal_dp_fixed_policy_acquire(*gDcn.dev,token,&pol,end)&&amdgpu::dal_dp_fixed_policy_held(*gDcn.dev,token);
 if(!p)amdgpu::dal_dp_fixed_policy_explain(*gDcn.dev,token);
 bool extOk=true;
 const bool wantExt=p&&(amdgpu::dal_dp_shared_clock_external_floor()||haveForeign);
 if(wantExt){
  char efn[420];efn[0]=0;
  const uint32_t efrc=amdgpu::dal_dp_s3_external_floors(*gDcn.dev,token,end,efn,sizeof(efn));
  extOk=(efrc==0u);
  N48LOG("s3resume: round policy: external 720 MHz floors %s (rc %u): %s",extOk?"HELD":"FAILED",efrc,efn);
 }
 const bool ok=p&&extOk;
 if(ok&&haveForeign)dpForeignHoldRefresh(mem,pol);
 // The DCF policy just pinned DCFCLK (750 MHz) and any external 720 MHz floors are now live: rebase the shared clock controller
 // (both Restored and Fresh states) and update the VCN57 DCF record.
 if(ok){char cn[600];const bool rb=amdgpu::dal_dp_shared_clock_s3_rebase(*gDcn.dev,token,cn,sizeof(cn),gDcn.seg[1]);
  N48LOG("s3resume: round policy: shared clock %s after the DCF policy: %s",rb?"rebased":"NOT rebased",cn);}
 // Keep the new, already qualified pair only on the S3 secondary DP path. No
 // lifetime extension: the SMU owner still enforces its original expiry.
 // Publish only the timestamp from the completed wake policy. The caller
 // must reacquire both locks and verify the actual sample before using it.
 if(ok && dp2EngineTarget() && t.lease==token && th.samples==2 && th.qualified &&
    !th.stopped && !th.bootSeeded && th.owner.token==token && th.lastUs){
  __atomic_store_n(&gWakeSampleUs,th.lastUs,__ATOMIC_RELEASE);
  N48LOG("DP160 S3: wake sample queued for lease %u at %llu us",token,(unsigned long long)th.lastUs);
 }else amdgpu::smu_s3_dp_thermal_reset();
 if(note)snprintf(note,cap,"%s: token %u; memory qualify %u acquire %u (phase %u first %u), thermal samples %u qualified %u reason %u after %u tries, DCF pinned %u (phase %u)%s; %llu ms",
  ok?"policy HELD again":"policy NOT held",token,(unsigned)q,(unsigned)a,(unsigned)mem.phase,(unsigned)mem.first,th.samples,(unsigned)th.qualified,(unsigned)th.reason,tries,(unsigned)p,(unsigned)pol.phase,
  wantExt?(extOk?", ext 720 MHz ok":", ext 720 MHz FAILED"):"",
  (unsigned long long)((::now_ns()/1000ull-t0)/1000ull));
 N48LOG("s3resume: round policy: %s",note?note:"");
 return ok?0u:2u;
}
void s3RoundCaptureImpl(){
 gS3RoundHave=false;
 if(!gDcn.dev||!gDcn.armed)return;
 if(gDpView.on && (!dp2EngineTarget() || !dpViewValid()))return;
 for(unsigned i=0;i<10u;i++){gS3PgCfg[i]=dcn_rreg(&gDcn,gDcn.seg[2]+kS3Pg[i]);gS3PgSt[i]=dcn_rreg(&gDcn,gDcn.seg[2]+kS3Pg[i]+1u);}
 for(unsigned i=0;i<8u;i++)gS3Proof[i]=dpvRead(gDcn.seg[2]+kS3Proof[i]);
 if(gDpView.on){
  for(unsigned i=0;i<10;i++)if(gS3PgCfg[i]==UINT32_MAX||gS3PgSt[i]==UINT32_MAX)return;
  for(unsigned i=0;i<8;i++)if(gS3Proof[i]==UINT32_MAX)return;
 }
 gS3RoundHave=true;
 N48LOG("s3resume: round: captured before the sleep: PG_CONFIG/STATUS d0 %x/%x d16 %x/%x d17 %x/%x; 16d8 %x 16ce %x",
  gS3PgCfg[0],gS3PgSt[0],gS3PgCfg[4],gS3PgSt[4],gS3PgCfg[5],gS3PgSt[5],gS3Proof[2],gS3Proof[0]);
}
uint32_t s3RoundPrepImpl(char*note,size_t cap){
 if(note&&cap)note[0]=0;
 if(gDpView.on&&!dp2EngineTarget()){if(note)snprintf(note,cap,"invalid second display view");return 1u;}
 if(!gS3RoundHave||!gDcn.dev||!gDcn.armed){if(note)snprintf(note,cap,"no capture before the sleep");return 1u;}
 const char*savedTag=gDcn.tag;gDcn.tag="s3round";
 uint32_t pgW=0,pgOk=0,prW=0,snW=0,snSame=0,snBad=0;
 for(unsigned i=0;i<10u;i++){
  const uint32_t a=gDcn.seg[2]+kS3Pg[i],cur=dcn_rreg(&gDcn,a);
  if(cur==0xffffffffu||cur==gS3PgCfg[i])continue;
  dcn_wreg(&gDcn,a,gS3PgCfg[i]);pgW++;
  uint32_t t=0,st=0;for(;t<1000u;t++){st=dcn_rreg(&gDcn,a+1u);if((st&0xc0000000u)==(gS3PgSt[i]&0xc0000000u))break;IODelay(10);}
  if(t<1000u)pgOk++;
  N48LOG("s3resume: round: DOMAIN PG_CONFIG seg2+0x%x %08x -> %08x, status %08x (before the sleep %08x)%s",kS3Pg[i],cur,gS3PgCfg[i],st,gS3PgSt[i],t<1000u?"":" NOT reached in 10 ms");
 }
 // Power domains above use physical numbering. Guard and snapshot words below
 // use the same pipe, connector and value translation as the live DSC transport.
 if(gDpView.on && pgOk!=pgW){gDcn.tag=savedTag;if(note)snprintf(note,cap,"power domains not ready");return 2u;}
 for(unsigned i=0;i<8u;i++){
  const uint32_t a=gDcn.seg[2]+kS3Proof[i],cur=dpvRead(a);
  if(cur==0xffffffffu||cur==gS3Proof[i])continue;
  if(!dpvWrite(a,gS3Proof[i])){snBad++;continue;}prW++;
  N48LOG("s3resume: round: boot-proof seg2+0x%x %08x -> %08x (reads %08x)",kS3Proof[i],cur,gS3Proof[i],dpvRead(a));
 }
 const auto&t=gDp160Trial;const unsigned words=dcn41_dp160_modeset_snapshot_count();
 bool dp4kBootPrep=false;
 if(t.snapshot.valid&&t.snapshot.count==words){
  for(unsigned i=0;i<words;i++){
   uint32_t seg=0,o=0,mask=0;
   if(!dcn41_dp160_modeset_snapshot_word(i,&seg,&o,&mask)||seg>=DCN41_NUM_SEGS){snBad++;continue;}
   const uint32_t a=gDcn.seg[seg]+o;
   if((uint64_t)a>=gDcn.dev->rmmioSize/4u){snBad++;continue;}
   const uint32_t cur=dpvRead(a);
   if(cur==0xffffffffu){snBad++;continue;}
   if((cur&mask)==t.snapshot.value[i]){snSame++;continue;}
   const uint32_t want=(cur&~mask)|t.snapshot.value[i];
   if(!dpvWrite(a,want)){snBad++;continue;}snW++;
   if(snW<=48u)N48LOG("s3resume: round: saved word %u seg%u+0x%x %08x -> %08x (mask %08x, reads %08x)",i,seg,o,cur,want,mask,dpvRead(a));
  }
 }else{
  if(!gDpView.on || t.snapshot.valid)snBad=0xffffu;
  dp4kBootPrep=dp4kActive();
 }
 gDcn.tag=savedTag;
 if(dp4kBootPrep){
  roleSwapRoundPrep();
  const uint32_t g=coldLightGoldenRetake();
  N48LOG("s3resume: round: dp4k Boot60 wake preflight applied (golden 0x%x)",g);
 }
 {char cn[200];(void)s3DcnRestoreCursor0(cn,sizeof(cn));}
 {uint32_t ft=0u;(void)dpForeignHold(&ft,nullptr,nullptr);
  const uint32_t tok=t.lease?t.lease:ft;
  char cn[400];cn[0]=0;
  const bool rb=(tok||dp4kActive())&&amdgpu::dal_dp_shared_clock_s3_rebase(*gDcn.dev,tok,cn,sizeof(cn),gDcn.seg[1]);
  N48LOG("s3resume: round: shared clock %s: %s",rb?"rebased":"NOT rebased",cn);}   // 0.1.60   // 0.1.59: RDNA4FB's round Begin checks the legacy cursor registers
 // Before the sleep the completed return transport kept the firmware-command flag (its "completed return idle" state, which the
 // next round's re-arm needs and then releases). The resume took the flag over for its own firmware load; give it back now, when the
 // resume's own DMUB work (cold light, second display) is over. Only if it is free and the transport still holds its lock record.
 uint32_t flagBack=0;
 {auto&rt=gDp160ReturnHardware.transport;
  if(gS3DmFlagWas&&rt.locked&&!rt.faulted){uint32_t z=0u;
   if(__atomic_compare_exchange_n(&gDmBusy,&z,1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))flagBack=1;else flagBack=2;}
  gS3DmFlagWas=0;
  N48LOG("s3resume: round: firmware-command flag back to the return transport %u (1 given, 2 busy, 0 not held before); return idle missing 0x%06x; bound %u started %u failed %u",
   flagBack,rt.completedReturnMissing(),(unsigned)gDp160ReturnHardware.bound,(unsigned)gDp160ReturnHardware.started,(unsigned)gDp160ReturnHardware.failed);}
 if(note)snprintf(note,cap,"power domains %u written (%u reached), boot-proof registers %u written, round words %u written / %u equal / %u unreadable",pgW,pgOk,prW,snW,snSame,snBad);
 N48LOG("s3resume: round: %s",note?note:"");
 if(gDpView.on && (snBad || flagBack==2 || !dp2EngineTarget()))return 3u;
 return 0u;
}
}
#include "navi48_dp160_prehold.inc"   // roadmap-4k160: op 3 pre-desktop hold
#include "navi48_dp160_preheld.inc"   // roadmap-4k160: op 4 desktop trial adopting the hold
#include "navi48_foreign_clock.inc"    // roadmap-4k160 880: the clock floor beside a foreign main display
#include "navi48_thermal_monitor.inc"  // roadmap-4k160 885: the temperature / fan reading on request
// roadmap-4k160 E13: read-only DP transport readiness (selector 30). Never touches gDpTransport
// state, AUX, DMUB commands or any register write; the DCN device helper gets a write callback
// that only counts attempts. Refused while any DP trial/link test owns the shared slot.
namespace {
struct ReadyIo { uint32_t writes=0; };
static uint32_t readyRead(void*,uint32_t a){
 if(!gDcn.dev||!gDcn.armed||uint64_t(a)>=gDcn.dev->rmmioSize/4)return 0xffffffffu;return dcn_rreg(&gDcn,a);}
static void readyWrite(void*c,uint32_t,uint32_t){++static_cast<ReadyIo*>(c)->writes;}
static void readyDelay(void*,uint32_t us){IODelay(us<1000u?us:1000u);}
}
uint32_t dp160TransportReadiness(Navi48DpReadinessReport*out){
 if(!out)return 1;*out={};out->version=1;out->size=sizeof(*out);
 if(!dpOperationAcquire()){out->rc=1;return 0;}
 struct Unlock{~Unlock(){__atomic_store_n(&gDpLtBusy,0u,__ATOMIC_RELEASE);}}unlock;
 auto refuse=[&](uint32_t stage){out->rc=3;out->stage=stage;
  N48LOG("DP transport readiness: rc 3 stage %u fb %u rom %u facts %u edid %u rule set %u idx %u off 0x%x mask 0x%x want 0x%x got 0x%x dev-init %d probe %d verdict %u dal-fw %u scratch0 0x%x map %u inbox %u/%u writes %u",
   stage,out->fbCount,out->romIdentity,out->factsOk,out->edidOk,out->ruleSet,out->ruleIndex,out->ruleOffset,out->ruleMask,out->ruleExpected,
   out->ruleObserved,(int)out->devInit,(int)out->probe,out->verdict,out->dalFw,out->scratch0,out->ringMap,out->inboxWptr,out->inboxSize,out->writesAttempted);
  return 0u;};
 if(gDpTransport.active||gDpTransport.locked){out->rc=1;return 0;}
 if(!gDcn.dev||!gDcn.armed||!gDcn.owner||!gDcn.owner->getProvider()){out->rc=2;return 0;}
 // 1) board + sink identity (same rules as DpTransport::qualifyLocal)
 IOService*fb=nullptr;
 if(auto*it=gDcn.owner->getProvider()->getChildIterator(gIOServicePlane)){
  while(auto*o=it->getNextObject())if(auto*sv=OSDynamicCast(IOService,o))if(sv->metaCast("RDNA4FB")){++out->fbCount;if(!fb)fb=sv;}
  it->release();}
 if(out->fbCount!=1||!fb)return refuse(1);
 if(auto*rom=OSDynamicCast(OSData,fb->getProperty("AtomBIOS,DiagnosticImage"))){
  out->romIdentity=1;out->factsOk=n48dpboot::board((const uint8_t*)rom->getBytesNoCopy(),rom->getLength());
 }else out->factsOk=DpTransport::factsOf(fb,nullptr);
 if(!out->factsOk)return refuse(2);
 auto*edid=OSDynamicCast(OSData,fb->getProperty(dpvEdidKey()));
 out->edidOk=edid&&n48dpboot::sinkIdentity((const uint8_t*)edid->getBytesNoCopy(),edid->getLength());
 if(!out->edidOk)return refuse(3);
 // 2) boot-proof register rules (initial, then stable), read only
 for(unsigned set=0;set<2;++set){
  const n48dpboot::Rule*rules=set?n48dpboot::stable:n48dpboot::initial;
  const unsigned count=set?unsigned(sizeof(n48dpboot::stable)/sizeof(n48dpboot::stable[0])):unsigned(sizeof(n48dpboot::initial)/sizeof(n48dpboot::initial[0]));
  for(unsigned i=0;i<count;++i){const auto&r=rules[i];const uint64_t a=uint64_t(gDcn.seg[2])+r.off;
   if(a>=gDcn.dev->rmmioSize/4){out->ruleSet=set;out->ruleIndex=i;out->ruleOffset=r.off;return refuse(4);}
   const uint32_t v=dpvRead(uint32_t(a));
   if(!n48dpboot::rule(r,v)){out->ruleSet=set;out->ruleIndex=i;out->ruleOffset=r.off;out->ruleMask=r.mask;out->ruleExpected=r.value;out->ruleObserved=v;return refuse(5);}
  }
 }
 // 3) DCN helper + DMUB probe exactly as begin() requires (read-only callbacks)
 ReadyIo io{};static dcn41_dev dev;static dcn41_dmub_state st;dev={};st={};
 out->devInit=uint32_t(dcn41_dev_init(&dev,&io,readyRead,readyWrite,readyDelay,gDcn.seg,(uint32_t)(gDcn.dev->rmmioSize/4),0));
 if(out->devInit!=DCN41_OK)return refuse(6);
 out->probe=uint32_t(dcn41_dmub_probe(&dev,&st));out->writesAttempted=io.writes;
 out->verdict=st.verdict;out->dalFw=st.dal_fw;out->scratch0=st.scratch0;out->ringMap=st.ring_map;
 out->inboxWptr=st.inbox1_wptr;out->inboxSize=st.inbox1_size;out->ringAddr=st.ring_addr;out->fbBase=st.fb_base_mc;
 if(out->probe!=DCN41_OK||io.writes)return refuse(7);
 {n48dmubmode::DalRing dal{};dmubDalRing(&dal.mc,&dal.size);   // D4: mode-aware, identical to begin()
  if(!n48dmubmode::acceptBegin(dmubMode(),st,dal))return refuse(8);}
 out->rc=0;out->stage=9;
 N48LOG("DP transport readiness: rc 0 (identity %s, %u+%u rules, DMUB alive/idle inbox %u/%u, no writes)",
  out->romIdentity?"rom":"facts",unsigned(sizeof(n48dpboot::initial)/sizeof(n48dpboot::initial[0])),
  unsigned(sizeof(n48dpboot::stable)/sizeof(n48dpboot::stable[0])),out->inboxWptr,out->inboxSize);
 return 0;
}
// roadmap-4k160 D4: see navi48_dcn.hpp / navi48_dmub_mode.h.
static uint32_t gDmubMode=0;static uint64_t gDmubDalMc=0;static uint32_t gDmubDalSize=0;
uint32_t dmubMode(){return __atomic_load_n(&gDmubMode,__ATOMIC_ACQUIRE);}
void dmubDalRing(uint64_t*mc,uint32_t*size){
 const bool dal=__atomic_load_n(&gDmubMode,__ATOMIC_ACQUIRE)==n48dmubmode::Dal;
 if(mc)*mc=dal?gDmubDalMc:0;if(size)*size=dal?gDmubDalSize:0;
}
bool dmubExclusiveBegin(){
// VCN45-BEGIN
 if(!n48psp::allowOuter(n48psp::Outer::Display))return false;
// VCN45-END
 if(__atomic_load_n(&gDpLtBusy,__ATOMIC_ACQUIRE))return false;
 if(__atomic_exchange_n(&gDmBusy,1u,__ATOMIC_ACQ_REL))return false;
 if(__atomic_load_n(&gDpLtBusy,__ATOMIC_ACQUIRE)){__atomic_store_n(&gDmBusy,0u,__ATOMIC_RELEASE);return false;}
 return true;
}
void dmubExclusiveEnd(){__atomic_store_n(&gDmBusy,0u,__ATOMIC_RELEASE);}
// (S3 resume) while the 4K is live at a high rate its idle transport keeps the firmware-command flag for the whole boot, so the
// DAL firmware load after the sleep was refused (0.1.31: rc 6 at stage 1). The firmware the flag guarded is gone with the sleep: the resume
// takes the flag over and the firmware mode goes back to "none". The engines' own records of that link are a later step.
uint32_t dmubS3Takeover(){
 const uint32_t was=__atomic_exchange_n(&gDmBusy,0u,__ATOMIC_ACQ_REL);if(was)gS3DmFlagWas=was;
 const uint32_t lt=__atomic_load_n(&gDpLtBusy,__ATOMIC_ACQUIRE),mode=__atomic_load_n(&gDmubMode,__ATOMIC_ACQUIRE);
 gDmubDalMc=0;gDmubDalSize=0;__atomic_store_n(&gDmubMode,0u,__ATOMIC_RELEASE);
 N48LOG("s3resume: firmware-command flag taken over (was %u: %s); link-test flag %u; firmware mode %u -> 0",was,was?"kept by the idle transport of the live link":"free",lt,mode);
 return was;
}
void dmubSetMode(uint32_t mode,uint64_t ringMc,uint32_t ringSize){
 gDmubDalMc=mode==n48dmubmode::Dal?ringMc:0;gDmubDalSize=mode==n48dmubmode::Dal?ringSize:0;
 __atomic_store_n(&gDmubMode,mode,__ATOMIC_RELEASE);
 N48LOG("DMUB mode -> %u ring %#llx size %u",mode,(unsigned long long)gDmubDalMc,gDmubDalSize);
}
// roadmap-4k160 824 / 826: the round facts (read only: no register, AUX, firmware or SMU write, no gate, no transaction state).
// Fills the report (op 8's layout) and returns the fact mask. The caller holds gDpLtBusy. 826: the saved words are compared with
// the 160 Hz snapshot table (825 used the 60 Hz one, so that bit could never be measured).
static uint32_t dp160RoundFacts(Navi48Dp160TrialReport*out){
 auto&t=gDp160Trial;auto&c=gDp160ClockConnection;const auto&rr=gDp160ReturnHardwareReport;
 const bool done=__atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE)==2u;
 if(done)*out=gDp160Cached;
 out->version=1;out->size=sizeof(*out);out->op=8;out->rc=0;
 uint32_t m=0;const auto bit=[&](unsigned n,bool v){if(v)m|=1u<<n;};
 bit(n48rounds::kLastReturnComplete,done&&gDp160Cached.op==7u&&gDp160Cached.rc==0u&&
     gDp160Cached.result==static_cast<uint32_t>(n48dp160::Result::Complete)&&gDp160Cached.returnedDesktop==1u);
 bit(n48rounds::kReturnEngineComplete,__atomic_load_n(&gDp160ReturnHardwareOperation,__ATOMIC_ACQUIRE)==2u&&
     rr.result==n48return60::Result::Complete&&rr.phase==n48return60::Phase::Complete&&rr.mainHz==60u&&rr.desktopResumed&&
     rr.pinsRetained&&rr.memoryPolicyRetained&&!rr.clockMayBeHeld);
 bit(n48rounds::kClockRestored,!c.failed&&c.report.state==n48shared::State::Restored&&!amdgpu::dal_dp_clock_held(t.lease));
 bit(n48rounds::kLeaseOwner,t.lease&&gHdmiLease.presentation_owner(t.lease)&&amdgpu::dal_hdmi_owned(t.lease));
 const uint32_t pinBits=t.lease?hdmiBuffersPinnedOpenBits(t.lease):0u;   // 828: every field of the view (log only)
 bit(n48rounds::kPinsOpen,t.lease&&hdmiBuffersPinnedOpen(t.lease));
 bit(n48rounds::kPolicyHeld,t.lease&&gDcn.dev&&amdgpu::dal_dp_memory_held_ready(t.lease)&&amdgpu::dal_dp_fixed_policy_held(*gDcn.dev,t.lease));
 bit(n48rounds::kScanGeneration,t.gen&&t.gen==scanGeneration());
 bit(n48rounds::kScanTableKept,dpprod::scanDpRoundKept());
 bit(n48rounds::kFramebufferHealthy,t.framebuffer.healthy());
 {n48dp_msg now{};const IOReturn prc=dpprod::n1c_dp_pause_control(t.producerRef,N48DP_POLL,&t.producerToken,&now,nullptr);
  bit(n48rounds::kProducerResumed,prc==kIOReturnSuccess&&now.phase==N48DP_RESUMED&&!now.fault);
  out->thermalReason=(uint32_t)now.phase;out->thermalSamples=(uint32_t)now.request;}   // reused fields: the producer's phase and request count
 dcn41_dp_profile60 profile{};auto live=dplt_live(&profile);live.armed=true;live.ran=false;
 const auto pre=n48dplt::pre_check(live);bit(n48rounds::kSourcePrecheck,pre==n48dplt::PreOk);out->modeError=(uint32_t)pre;
 uint32_t off=0,val=0,want=0;
 const int rule=gDcn.dev&&gDcn.armed?n48dpboot::first_failing_rule([](uint32_t o){return dplt_rd2(o);},off,val):0;
 const auto pad=gDcn.dev&&gDcn.armed?n48dpboot::aux_pad_step(dplt_rd2(n48dpboot::kDdc2Mask),dplt_rd2(n48dpboot::kAuxCtrl5),want):n48dpboot::PadBad;
 bit(n48rounds::kBootProofRules,gDcn.dev&&gDcn.armed&&rule<0&&pad!=n48dpboot::PadBad);out->modeStage=rule<0?0u:(uint32_t)rule+1u;
 bit(n48rounds::kInfoPadNeedsWrite,pad==n48dpboot::PadClear);
 dcn41_dp_ms_precheck pc{};
 const auto readSeg=[](void*,unsigned seg,uint32_t o,uint32_t*v){
  if(seg<1||seg>3||!gDcn.dev)return false;
  const uint64_t a=(uint64_t)gDcn.seg[seg]+o;if(a>=gDcn.dev->rmmioSize/4)return false;
  *v=dpvRead((uint32_t)a);return *v!=0xffffffffu;};
 const int row=gDcn.dev&&gDcn.armed?dcn41_dp160_modeset_precheck(nullptr,readSeg,&pc):0;
 bit(n48rounds::kFrontendPrecheck,gDcn.dev&&gDcn.armed&&row<0);out->registerStage=row<0?0u:(uint32_t)row+1u;
 // the saved 60 Hz words of round 1 against the registers now
 uint32_t differ=0,firstDiffer=0,dSeg=0,dOff=0,dNow=0,dSaved=0;const unsigned words=dcn41_dp160_modeset_snapshot_count();
 const bool snapOk=t.snapshot.valid&&t.snapshot.count==words&&gDcn.dev&&gDcn.armed;
 for(unsigned i=0;snapOk&&i<words;++i){
  uint32_t seg=0,o=0,mask=0,v=0;
  if(!dcn41_dp160_modeset_snapshot_word(i,&seg,&o,&mask)||!readSeg(nullptr,seg,o,&v)){++differ;if(differ==1)firstDiffer=i;continue;}
  if((v&mask)!=t.snapshot.value[i]){if(!differ){firstDiffer=i;dSeg=seg;dOff=o;dNow=v&mask;dSaved=t.snapshot.value[i];}++differ;}
 }
 bit(n48rounds::kRegistersAsSaved,snapOk&&!differ);out->modeStep=n48rounds::pack_differ(differ,firstDiffer);
 bit(n48rounds::kCursorReady,live.cursorReady);
 bit(n48rounds::kTransportsClean,!gDpTransport.faulted&&!gDp160ReturnHardware.transport.faulted&&!gDp160ReturnHardware.failed);
 bit(n48rounds::kDriverHealthy,!amdgpu::n1c_hung()&&!dplt_closing());
 bit(n48rounds::kDmubDal,dmubMode()==n48dmubmode::Dal);
 bit(n48rounds::kInfoScanHoldHealthy,t.gen&&dpprod::scanDpHoldHealthy(t.gen));
 bit(n48rounds::kInfoArmed,dp160_armed());
 out->quiesceStep=m;out->quiesceRc=n48rounds::kWanted;out->lease=t.lease;out->generation=t.gen;
 out->returnResult=(uint32_t)rr.result;out->returnPhase=(uint32_t)rr.phase;out->clockState=(uint32_t)c.report.state;
 N48LOG("DP160 round status (read only): facts 0x%06x wanted 0x%06x missing 0x%06x -> %s; last op %u rc %u; lease %u generation %u/%u; producer phase %u request %u",
  m,n48rounds::kWanted,n48rounds::missing(m),n48rounds::ready(m)?"everything a second round would adopt is in place":"NOT ready for a second round",
  done?gDp160Cached.op:0u,done?gDp160Cached.rc:0u,t.lease,t.gen,scanGeneration(),out->thermalReason,out->thermalSamples);
 N48LOG("DP160 round status HDMI pins: 0x%03x of 0x7ff (1 token 2 owner+device 4 read 8 acquired 16 not-restoring 32 not-failed 64 no-want-restore 128 pinned 256 held 512 geometry 1024 slots)",pinBits);
 N48LOG("DP160 round status detail: source pre-check %u; boot-proof rule %d (seg2+0x%x = 0x%08x) pad step %u; frontend row %d (reason %u seg%u+0x%x mask 0x%08x expected 0x%08x observed 0x%08x); saved words %u valid %u differing %u first %u (seg%u+0x%x now 0x%08x saved 0x%08x)",
  (unsigned)pre,rule,off,val,(unsigned)pad,row,pc.reason,pc.segment,pc.offset,pc.mask,pc.expected,pc.observed,words,(unsigned)t.snapshot.valid,differ,firstDiffer,dSeg,dOff,dNow,dSaved);
 return m;
}
// roadmap-4k160 826 / 827: the READ-ONLY steps of a round's admission and preflight (1 facts, 2 source, 3 frontend, 4 receiver,
// 5 producer). Returns the step that stopped, or kDryHdmiGate when all five passed. No gate, no transaction state is changed; the
// receiver step performs its five AUX reads. Used by the dry round (op 9) and by op 6's round entry.
static uint32_t dp160RoundDrySteps(uint32_t facts,Navi48Dp160TrialReport*out,uint32_t*failingOut,uint32_t*foreignOut){
 auto&t=gDp160Trial;uint32_t failing=0,foreign=0;*failingOut=*foreignOut=0;
 if(!n48rounds::dry_facts_ok(facts)||!t.framebuffer.releasedHealthy())return n48rounds::kDryFacts;
 {dcn41_dp_profile60 profile{};auto live=dplt_live(&profile);live.armed=true;live.ran=false;
  const auto pre=n48dplt::pre_check(live);
  const bool otherBusy=__atomic_load_n(&gMt.busy,__ATOMIC_ACQUIRE)!=0u||gTrialGate.phase()==n48rates::Gate::Busy||gTrialGate.phase()==n48rates::Gate::Failed;
  const bool ours=gDp160ReturnHardware.transport.locked&&!gDp160ReturnHardware.transport.faulted;
  out->modeError=(uint32_t)pre;
  if(!n48rounds::dry_source_ok((uint32_t)pre,otherBusy,__atomic_load_n(&gDmBusy,__ATOMIC_ACQUIRE)!=0u,ours))return n48rounds::kDrySource;}
 {dcn41_dp_ms_precheck rows[8]{};
  const auto readSeg=[](void*,unsigned seg,uint32_t o,uint32_t*v){
   if(seg<1||seg>3||!gDcn.dev)return false;
   const uint64_t a=(uint64_t)gDcn.seg[seg]+o;if(a>=gDcn.dev->rmmioSize/4)return false;
   *v=dpvRead((uint32_t)a);return *v!=0xffffffffu;};
  if(!gDcn.dev||!gDcn.armed)return n48rounds::kDryFrontend;
  failing=dcn41_dp160_modeset_precheck_all(nullptr,readSeg,rows,8);
  for(unsigned i=0;i<failing&&i<8;++i){
   const bool ok=n48rounds::tolerated_row(rows[i].segment,rows[i].offset,rows[i].mask,rows[i].expected);
   if(!ok)++foreign;
   N48LOG("DP160 dry round: frontend row %u seg%u+0x%x mask 0x%08x expected 0x%08x observed 0x%08x reason %u: %s",rows[i].index,rows[i].segment,rows[i].offset,
    rows[i].mask,rows[i].expected,rows[i].observed,rows[i].reason,ok?"tolerated (pipe 3 was used by this transaction)":"NOT tolerated");
  }
  if(failing>8)foreign+=failing-8;
  // 829: pipe 3's flip control must be idle (the executor checks it only after the mark; see n48rounds::pipe3_flip_idle)
  {uint32_t fc3=0xffffffffu;const bool rd=readSeg(nullptr,2,n48rounds::kPipe3FlipControl,&fc3);
   if(!rd||!n48rounds::pipe3_flip_idle(fc3)){++foreign;
    N48LOG("DP160 dry round: HUBPREQ3_DCSURF_FLIP_CONTROL 0x%08x (read %u): update lock or pending flip left on pipe 3: NOT tolerated",fc3,(unsigned)rd);}}
  *failingOut=failing;*foreignOut=foreign;
  if(foreign)return n48rounds::kDryFrontend;}
 if(!t.receiver_ready())return n48rounds::kDryReceiver;
 {amdgpu::N1cRef ref{};n48dp_msg owner{};
  const IOReturn orc=dpprod::n1c_dp_pause_owner(t.gen,&ref,&owner);
  if(orc!=kIOReturnSuccess){N48LOG("DP160 dry round: producer owner rc 0x%x generation %u",(unsigned)orc,t.gen);return n48rounds::kDryProducer;}}
 return n48rounds::kDryHdmiGate;
}
// roadmap-4k160 827 (D1b-2): re-arm every one-shot layer of the finished 60 -> 160 -> 60 transaction for ANOTHER round.
// dp160RoundResetCheck: reads CPU state only and changes nothing (0 = every layer is in its completed-return state).
// dp160RoundResetApply: runs only after the check and after the coordinator re-armed. No register, AUX, firmware or SMU access:
//   the shared clock controller goes Restored -> Fresh (the rest clocks become the next raise's base), the native session forgets
//   its finished transaction and keeps its buffers as spares, the return transport gives the DMUB exclusive lock back, and the
//   forward transport, the return objects, the clock connection, the cursor runtime and the trial's bookkeeping start over.
//   A non-zero result ends the rounds of this boot; the 60 Hz desktop is not affected by any of these steps.
static uint32_t dp160RoundResetCheck(){
 auto&t=gDp160Trial;auto&c=gDp160ClockConnection;auto&r=gDp160ReturnHardware;
 if(!r.bound||!r.started||r.failed||!r.transport.completedReturnIdle())return 1;
 if(!gDpTransport.handedOverIdle())return 2;
 if(!c.restoredForRound()||c.fb!=&t.framebuffer||c.cursor!=&gDpCursor)return 3;
 if(!dpprod::second()&&!gDpCursor.retiredForRound())return 4;
 if(__atomic_load_n(&gDp160ReturnHardwareOperation,__ATOMIC_ACQUIRE)!=2u||__atomic_load_n(&gDp160ReturnOperation,__ATOMIC_ACQUIRE)!=2u)return 5;
 if(gDp160ReturnReport.result!=n48return60::Result::Complete||!gDp160DesktopReturn.report().resumed)return 6;
 if(!t.framebuffer.releasedHealthy()||!gDcn.dev||!t.live||!t.leaseTaken||t.clockOnly)return 7;
 if(!dpprod::second()&&!navi48_dp_snapshot_copy_rearmable())return 8;   // 829: the one transition copy completed and was published
 // 831 / 832: the forward command sequence must fit in the DMUB inbox; in DAL mode the ring wraps, so only a sane pointer is needed
 if(!n48dpringreturn::mode_room_for_forward(r.transport.dmubModeBound,r.transport.ring.capacity,r.transport.ring.wptr))return 9;
 return 0;
}
static uint32_t dp160RoundResetApply(){
 auto&t=gDp160Trial;auto&c=gDp160ClockConnection;auto&r=gDp160ReturnHardware;
 const uint32_t ringW=r.transport.ring.wptr,ringCap=r.transport.ring.capacity;
 n48shared::Report clock{};
 if(!amdgpu::dal_dp_shared_clock_rearm(*gDcn.dev,t.lease,&clock)||clock.state!=n48shared::State::Fresh)return 20;
 const IOReturn nrc=dpprod::n1c_dp_round_rearm(t.producerRef);
 if(nrc!=kIOReturnSuccess){N48LOG("DP160 round re-arm: native session rc 0x%x",(unsigned)nrc);return 21;}
 if(!dpprod::second()&&!navi48_dp_snapshot_copy_rearm())return 26;   // 829: the transition copy operator (live 828: Capture stopped with "Spent")
 if(!r.transport.releaseCompletedReturn())return 22;
 gDpTransport.dropReferences();gDpTransport=gDpTransportPristine;
 r=gDp160ReturnHardwarePristine;
 __atomic_store_n(&gDp160ReturnHardwareOperation,0u,__ATOMIC_RELEASE);gDp160ReturnHardwareReport=n48return60::Report{};
 if(!gDp160Return.rearm_round())return 23;
 __atomic_store_n(&gDp160ReturnOperation,0u,__ATOMIC_RELEASE);gDp160ReturnReport=n48return60::Report{};
 gDp160DesktopReturn=n48desktop::Return{};
 if(!c.rearmRound())return 24;
 if(!dpprod::second()&&!gDpCursor.rearmRound())return 25;
 t.rearm_round_state();
 N48LOG("DP160 round re-arm: every layer starts over (shared clock base DISP %u DPP %u kHz; DMUB lock released, inbox write pointer %u of %u; 3 frame buffers and the cursor storage kept)",
  amdgpu::dal_dp_shared_clock_base_khz(0),amdgpu::dal_dp_shared_clock_base_khz(1),ringW,ringCap);
 return 0;
}
// roadmap-4k160 835 (A3): `hz` = the pair rate of an op 6 ROUND: 160 or 120. 120 is accepted only for a round (op 6 after a
// completed return): the first transition of a boot is always the 160 pair (it creates the snapshot both pair profiles
// share). Every other operation, and every tool call (dp160Trial below), runs with 160.
uint32_t dp160TrialRate(uint32_t op,uint64_t magic,uint32_t hz,Navi48Dp160TrialReport*out){
 const bool hzOk=dp4kActive()?(op==6u?dpPairValid(hz):(hz==160u||(op==7u&&dpPairValid(hz)))):(dpPairValid(hz)&&(hz==160u||op==6u));
 if(!out||op>9||!hzOk)return 1;
// DP51-BEGIN
 if(op==6u||op==7u)N48LOG("DP51 round op %u rate %u variant=%s",op,hz,dp51Variant());
// DP51-END
 *out={};out->version=1;out->size=sizeof(*out);out->op=op;
 if(op)dpprod::latch(dp2EngineTarget());   // option 4 (4c): from the first operation for the second display, its producer for the boot
 // HDR packet off first (0.0.996: the format hold comes after the quick refusals below).
 if((op>=1u&&op<=7u)||op==9u){char why[40];snprintf(why,sizeof(why),"DP160 operation %u",op);dpHdrSuspend(why);}
 // 879: the display on pipe 0 is not the qualified one: nothing of these engines applies to it (status only).
// VCN43-BEGIN
// VCN48-BEGIN
 if(n48vcnrt::powerReserved()){out->rc=2;N48LOG("DP160 refused: VCN powered (or completion uncertain)");return 0;}
#if 0
// VCN48-END
 if(op&&n48vcnrt::reserved()){out->rc=2;N48LOG("DP160 refused: VCN powered by vcnrt (or completion uncertain)");return 0;}
// VCN48-BEGIN
#endif
// VCN48-END
// VCN43-END
 if(op&&dpMainForeign()&&!dp2EngineTarget()&&!dp4kActive()){out->rc=1;N48LOG("DP160 operation %u refused: the main display is not the qualified one",op);return 0;}
 // D4: between D2 and a proven D3 no DMUB user may start (nothing written, nothing latched).
 if(op&&dmubMode()==n48dmubmode::Replaced){out->rc=1;N48LOG("DP160 operation %u refused: DMUB replaced, DAL not ready",op);return 0;}
 // 856 (C3 M-B1): the high-rate profiles take pipe 1's detile buffer (DET1 -> 0): never under a running plane of the second DisplayPort link.
 // 859 (M-D): ... unless the engines were told at boot that pipe 1 IS the second display (dpSetSecondPipe1): then its rows are vacuous and DET1 is kept.
 if(op>=1u&&op<=6u&&dp2PlaneActive()&&!dpSecondPipe1()){out->rc=2;N48LOG("DP160 operation %u refused: the second DisplayPort link's plane is active (n48dp2 planeoff first)",op);return 0;}
 // 861: an enabled DPP pipe the clock plan does not own would make the clock stage refuse AFTER the pause: refuse here, before anything is touched.
 if(op>=1u&&op<=6u){uint32_t en=0;if(!dpClockOwnersOk(&en)){out->rc=2;
   N48LOG("DP160 operation %u refused before anything is paused: DPP pipes enabled 0x%x, the clock plan owns 0x%x",op,en,dpClockPlanOwners());return 0;}}
 // (HDR stage 3) past the quick refusals: the DP plane(s) at format 8 for the engine's pre-checks and profiles until this returns
 // (Presents stay accepted, scanned as 8); then the last Present's format again.
 struct FmtHold{bool on=false;~FmtHold(){if(on)scanFmtHoldEnd("rate operation ended");}}fmtHold;
 // Stage 5: not for the second display's engine: that hold is the MAIN plane's (the 1080p there), and the 4K's plane must already be 8 bit (n48eprod::surface).
 if(((op>=1u&&op<=7u)||op==9u)&&!dpprod::second())scanFmtPreHold("rate operation");   // An 8-bit frame under the hold when one comes
 if(((op>=1u&&op<=7u)||op==9u)&&!dpprod::second()){fmtHold.on=true;scanFmtHoldBegin("rate operation");}
 // The GOP CM_BYPASS on the 4K pipes for the whole operation (cursorCmRoundBegin, navi48_dp2_cursor.inc)
 struct CmHold{bool on=false;~CmHold(){if(on)cursorCmRoundEnd();}}cmHold;
 if((op>=1u&&op<=7u)||op==9u){cmHold.on=true;cursorCmRoundBegin();}
 if(op==0){
  const auto state=__atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE);
  if(state==2){*out=gDp160Cached;out->op=0;}else if(state==1)out->rc=2;
  return 0; // CPU-only: no route/profile/firmware/cursor probe
 }
 if(op==8){
  // roadmap-4k160 824 (D1b-1): ROUND STATUS, read only (dp160RoundFacts). rc 0 = computed (facts in quiesceStep, wanted mask in
  // quiesceRc), rc 2 = an operation is running. Not a permission: no round path exists in this kext.
  if(!dpOperationAcquire()){out->rc=2;return 0;}
  struct Unlock{~Unlock(){__atomic_store_n(&gDpLtBusy,0u,__ATOMIC_RELEASE);}}unlock;
  (void)dp160RoundFacts(out);
  return 0;
 }
 if(op==9){
  // roadmap-4k160 826 (D1b-2): DRY ROUND. Walks what a second round's admission and preflight need after a completed return and
  // stops BEFORE the mutation mark. No transaction object is reset, no display register is written. The only state it changes is
  // the HDMI presentation gate, closed and reopened once (what every round's preflight does first), plus the receiver's AUX reads.
  if(magic!=NAVI48_DP160_ROUNDDRY_MAGIC||!dp160_armed()||dp160_diag_armed()){out->rc=1;return 0;}
  if(!dpOperationAcquire()){out->rc=2;return 0;}
  struct Unlock{~Unlock(){__atomic_store_n(&gDpLtBusy,0u,__ATOMIC_RELEASE);}}unlock;
  const uint32_t facts=dp160RoundFacts(out);out->op=9;
  auto&t=gDp160Trial;
  uint32_t step=n48rounds::kDryFacts,failing=0,foreign=0,gateUs=0;
  bool closed=false,drained=false,captured=false,reopened=false;
  do{
   step=dp160RoundDrySteps(facts,out,&failing,&foreign);
   if(step!=n48rounds::kDryHdmiGate)break;
   {const uint64_t t0=::now_ns()/1000ull;
    closed=gHdmiLease.close_present(t.lease);
    if(closed){
     for(unsigned n=0;n<200&&!drained;++n){if(hdmiLeaseReady(t.lease))drained=true;else IOSleep(1);}
     if(drained)captured=hdmiBuffersRecapture(t.lease,::now_ns()/1000ull+100000ull);
     // Whatever happened above, the gate is opened again: it only reopens once drained, so keep asking (bounded).
     dpltHdmiTouch();   // 828: before the gate opens (see dp160DesktopHdmi)
     for(unsigned n=0;n<3000&&!reopened;++n){reopened=gHdmiLease.reopen_present(t.lease);if(!reopened)IOSleep(1);}
     if(reopened)dpltHdmiTouch();
    }
    gateUs=(uint32_t)(::now_ns()/1000ull-t0);
    if(!closed||!drained||!captured||!reopened)break;}
   step=n48rounds::kDryComplete;
  }while(false);
  out->rc=step==n48rounds::kDryComplete?0u:3u;out->modeStage=step;out->registerStage=foreign;out->modeStep=failing;out->windowUs=gateUs;
  N48LOG("DP160 dry round: %s at step %u of 7 (1 facts, 2 source, 3 frontend, 4 receiver, 5 producer, 6 HDMI gate, 7 complete); facts 0x%06x dry-wanted 0x%06x framebuffer released+healthy %u; source pre-check %u; frontend rows failing %u (not tolerated %u); HDMI gate closed %u drained %u recaptured %u REOPENED %u in %u us",
   out->rc?"STOPPED":"every dry step passed",step,facts,n48rounds::kDryWanted,(unsigned)t.framebuffer.releasedHealthy(),out->modeError,failing,foreign,
   (unsigned)closed,(unsigned)drained,(unsigned)captured,(unsigned)reopened,gateUs);
  if(closed&&!reopened)N48LOG("DP160 dry round: THE HDMI PRESENTATION GATE DID NOT REOPEN (HDMI stays frozen until a restart)");
  return 0;
 }
 if(op==3){
  // Writer-admission exempt (selector 26); must run before the native desktop.
  if(magic!=NAVI48_DP160_PREHOLD_MAGIC){out->rc=1;return 0;}
  if(!dpOperationAcquire()){out->rc=2;return 0;}
  struct Unlock{~Unlock(){__atomic_store_n(&gDpLtBusy,0u,__ATOMIC_RELEASE);}}unlock;
  out->rc=dp160PreholdRun(out);return 0;
 }
 if(op==4){
  if(!n48abort::SharedClockRollbackQualified){out->rc=1;return 0;}
  // Desktop trial adopting the op 3 hold. Same irreversible per-boot claim as op 1/2.
  if(magic!=NAVI48_DP160_PREHELD_MAGIC||!dp160_armed()||dp160_diag_armed()||
     !__atomic_load_n(&gPreholdRan,__ATOMIC_ACQUIRE)){out->rc=1;return 0;}
  if(!dpOperationAcquire()){out->rc=2;return 0;}
  struct Unlock{~Unlock(){__atomic_store_n(&gDpLtBusy,0u,__ATOMIC_RELEASE);}}unlock;
  if(__atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE)||
     __atomic_load_n(&gDpLtRan,__ATOMIC_ACQUIRE)||__atomic_load_n(&gDpLtOperationSeen,__ATOMIC_ACQUIRE)){
   out->rc=1;return 0;
  }
  __atomic_store_n(&gDp160Operation,1u,__ATOMIC_RELEASE);
  __atomic_store_n(&gDpLtOperationSeen,1u,__ATOMIC_SEQ_CST);
  __atomic_store_n(&gDpLtRan,1u,__ATOMIC_RELEASE);
  const uint32_t rc=dp160PreheldRun();
  gDp160Cached.op=op;gDp160Cached.rc=rc;*out=gDp160Cached;
  __atomic_store_n(&gDp160Operation,2u,__ATOMIC_RELEASE);
  N48LOG("DP160 preheld operation rc %u phase %u first %u refusal %u mode %u/%u; measured %u/%u frames in %u us; desktop returned %u",
   out->rc,out->phase,out->firstPhase,out->firstPhase==26u?out->modeStep:0u,out->modeError,out->modeStage,
   out->mainFrames,out->hdmiFrames,out->windowUs,out->returnedDesktop);
  return 0;
 }
 if(op==7){
  // roadmap-4k160 799: from the live 160 Hz desktop (op 6, result Live) back to the saved 60 Hz boot mode, no restart.
  // rc 0 returned (result Complete, phase Complete) | 1 refused: no live 160 from op 6 on this boot | 2 busy |
  //    3 the return started and failed (ownership retained, no retry) | 4 not ready: nothing changed, may be repeated |
  //    5 the engine refused in its own admission: nothing changed, but the one attempt of this boot is spent.
  // In the op 7 report quiesceStep / quiesceRc carry the readiness masks (pre, facts; see dp160ReturnReadiness).
  if(magic!=NAVI48_DP160_RETURN_MAGIC||!dp160_armed()||dp160_diag_armed()){out->rc=1;return 0;}
  if(!dpOperationAcquire()){out->rc=2;return 0;}
  struct Unlock{~Unlock(){__atomic_store_n(&gDpLtBusy,0u,__ATOMIC_RELEASE);}}unlock;
  auto&t=gDp160Trial;
  const bool done=__atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE)==2u;
  if(done&&gDp160Cached.op==7u){*out=gDp160Cached;return 0;}   // the one return already ran: its immutable report
  if(!done||gDp160Cached.op!=6u||gDp160Cached.result!=static_cast<uint32_t>(n48dp160::Result::Live)||
     !t.live||!t.originalBytes||t.abort()){
   out->rc=1;N48LOG("DP160 return refused: no live 160 Hz desktop from op 6 on this boot");return 0;
  }
  t.fill_saved();
  uint32_t pre=0,facts=0;
  if(!dp160ReturnReadiness(t.saved,&pre,&facts)){
   *out=gDp160Cached;out->op=7;out->rc=4;out->quiesceStep=pre;out->quiesceRc=facts;
   N48LOG("DP160 return not ready (pre 0x%04x facts 0x%03x): nothing changed, the desktop stays at 160 Hz",pre,facts);
   return 0;
  }
  const uint64_t now=t.now_us();
  const bool ok=now<=UINT64_MAX-n48dp160::ReturnUs&&t.return_desktop(now+n48dp160::ReturnUs);
  const auto x=t.returned;
  dp160_fill(gDp160Cached);gDp160Cached.op=7;gDp160Cached.quiesceStep=pre;gDp160Cached.quiesceRc=facts;
  if(ok){
   gDpLiveHz=0u;dp4kOnLive(0u);   // 835: back at the saved 60 Hz mode
   gDp160Cached.rc=0;gDp160Cached.result=static_cast<uint32_t>(n48dp160::Result::Complete);
   gDp160Cached.phase=static_cast<uint32_t>(n48dp160::Phase::Complete);gDp160Cached.returnedDesktop=1;
   gDp160Cached.mainFrames=gDp160ClockConnection.measuredMain;gDp160Cached.hdmiFrames=gDp160ClockConnection.measuredHdmi;
   gDp160Cached.windowUs=static_cast<uint32_t>(gDp160ClockConnection.measurementUs);
  }else if(!x.attempted){
   gDp160Cached.rc=5;   // still live at 160: the coordinator's Live result stays
  }else{
   gDp160Cached.rc=3;gDp160Cached.result=static_cast<uint32_t>(n48dp160::Result::Failed);
   gDp160Cached.phase=gDp160Cached.firstPhase=static_cast<uint32_t>(n48dp160::Phase::Return60);
   t.retain_after_return();
  }
  *out=gDp160Cached;
  N48LOG("DP160 return operation rc %u: return result %u phase %u attempted %u resumed %u; measured %u/%u frames in %u us",
   out->rc,(unsigned)x.result,(unsigned)x.phase,(unsigned)x.attempted,(unsigned)x.desktopResumed,
   out->mainFrames,out->hdmiFrames,out->windowUs);
  return 0;
 }
 if(op==6&&__atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE)==2u&&gDp160Cached.op==7u&&gDp160Cached.rc==0u){
  // roadmap-4k160 827 (D1b-2): op 6 AFTER a completed return (op 7 rc 0) = ANOTHER 60 -> 160 round in the same boot.
  // rc 0 live at 160 again (result Live) | 1 refused (not armed / wrong magic) | 2 busy |
  //    4 not ready: the read-only facts, dry steps or the layer check refused; NOTHING changed, may be repeated
  //      (modeStage = dry step 1..6, registerStage = rows not tolerated, modeStep = layer check 1..7) |
  //    3 the round started and failed (phase / firstPhase as in the first round; modeStep 19..25 = the re-arm refused). A round
  //      that stops before its mark leaves the 60 Hz desktop running; after the mark the ownership is retained (restart).
  //      Either way the rounds of this boot have ended.
  if(magic!=NAVI48_DP160_LIVE_MAGIC||!dp160_armed()||dp160_diag_armed()||__atomic_load_n(&gPreholdRan,__ATOMIC_ACQUIRE)){out->rc=1;return 0;}
  if(!dpOperationAcquire()){out->rc=2;return 0;}
  struct Unlock{~Unlock(){__atomic_store_n(&gDpLtBusy,0u,__ATOMIC_RELEASE);}}unlock;
  auto&t=gDp160Trial;
  gDpPairHz=hz;dp4kSetTargetHz(hz);   // 835: the pair profile of THIS round (under gDpLtBusy; nothing else writes it)
  uint32_t failing=0,foreign=0;
  const uint32_t facts=dp160RoundFacts(out);out->op=6;
  const uint32_t dry=dp160RoundDrySteps(facts,out,&failing,&foreign);
  const bool provider=dpAbortProviderCapable();
  const uint32_t layers=dp160RoundResetCheck();
  // The clock raise's first-snapshot rules BEFORE the mark (a refusal after the mark freezes the desktop until a restart).
  char clockNote[600];clockNote[0]=0;
  const uint32_t clockPre=(dry==n48rounds::kDryHdmiGate&&provider&&!layers&&gDcn.dev)?
   amdgpu::dal_dp_shared_clock_round_precheck(*gDcn.dev,t.lease,clockNote,sizeof(clockNote)):0u;
  if(clockPre){out->rc=4;out->modeStep=40u+clockPre;N48LOG("DP160 round not ready (nothing changed): clock pre-check %s",clockNote);return 0;}
  if(dry!=n48rounds::kDryHdmiGate||!provider||layers){
   out->rc=4;out->modeStage=dry;out->registerStage=foreign;out->modeStep=layers;
   N48LOG("DP160 round not ready (nothing changed): facts 0x%06x dry step %u of 6 (rows failing %u, not tolerated %u); framebuffer accepts another round %u; layer check %u (0 = ok; 9 = no room left in the DMUB inbox: %u of %u bytes used); return idle missing 0x%06x",
    facts,dry,failing,foreign,(unsigned)provider,layers,gDp160ReturnHardware.transport.ring.wptr,gDp160ReturnHardware.transport.ring.capacity,
    gDp160ReturnHardware.transport.completedReturnMissing());
   return 0;
  }
  // Pre-check thermal/power BEFORE rearm_after_return(): right after S3 wake, app/WindowServer redraws can
  // briefly push socket power > 150 W (reason 8). Returning rc 4 here mutates nothing and lets the reconciler
  // retry cleanly once power settles, instead of entering run_round() and permanently ending rounds with rc 3.
  const uint64_t issued=__atomic_load_n(&gWakeSampleUs,__ATOMIC_ACQUIRE);
  t.wakeSampleUs=0;
  // Contention while the wake receipt is still fresh is retryable. Do not
  // issue a competing metrics export or consume the receipt on a busy lock.
  const uint64_t wakeNow=t.now_us();
  if(issued && dp2EngineTarget() && hz==160u && wakeNow>=issued &&
     wakeNow-issued<=n48thermal::PermitUs-2000000ull){
   if(!t.wakeThermal(issued,t.thermal)){
    out->rc=4;N48LOG("DP160 S3: wake sample not ready, retry before rearm");return 0;
   }
   uint64_t expected=issued;
   if(!__atomic_compare_exchange_n(&gWakeSampleUs,&expected,0ull,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)){
    out->rc=4;return 0;
   }
   t.wakeSampleUs=issued;
   N48LOG("DP160 S3: using fresh wake permit, %llu us remaining",(unsigned long long)(t.thermal.validUntil-t.now_us()));
  }else if(gDcn.dev){
   __atomic_store_n(&gWakeSampleUs,0ull,__ATOMIC_RELEASE);
   amdgpu::smu_s3_dp_thermal_reset();
   n48thermal::State preTh{};
   const uint64_t preEnd=t.now_us()+1000000ull;
   (void)amdgpu::dal_dp_thermal_observe(*gDcn.dev,t.lease,&preTh,preEnd);
   amdgpu::smu_s3_dp_thermal_reset();
   if(preTh.stopped){
    out->rc=4;out->modeStep=60u+static_cast<uint32_t>(preTh.reason);
    N48LOG("DP160 round not ready (nothing changed): thermal pre-check reason %u (%u W, edge %u hot %u mem %u C)",
     (unsigned)preTh.reason,(unsigned)preTh.last.socketW,(unsigned)preTh.last.edgeC,(unsigned)preTh.last.hotspotC,(unsigned)preTh.last.memoryC);
    return 0;
   }
  }
  __atomic_store_n(&gDp160Operation,1u,__ATOMIC_RELEASE);
  uint32_t rearm=0;bool ok=false;
  t.roundAdmitted=true;
  if(!gDp160Coordinator.rearm_after_return())rearm=19;else rearm=dp160RoundResetApply();
  t.roundAdmitted=false;
  if(!rearm){
   gDp160ForwardOwner=static_cast<DpLinkTest*>(&t);
   ok=gDp160Coordinator.run_round();
   gDp160ForwardOwner=nullptr;
   if(ok)t.log_sink_status("live round");
   if(ok)dpWantArm();   // 834 (A1b)
   if(ok){gDpLiveHz=gDpPairHz;dp4kOnLive(gDpLiveHz);}   // 835
  }
  t.wakeSampleUs=0;
  dp160_fill(gDp160Cached);gDp160Cached.op=6;gDp160Cached.rc=ok?0u:3u;
  if(rearm){gDp160Cached.result=static_cast<uint32_t>(n48dp160::Result::Failed);gDp160Cached.modeStep=rearm;}
  *out=gDp160Cached;
  __atomic_store_n(&gDp160Operation,2u,__ATOMIC_RELEASE);
  N48LOG("DP160 round %u (pair %u Hz) operation rc %u phase %u first %u re-arm %u mode %u/%u quiesce %u/0x%x; measured %u/%u frames in %u us",
   gDp160Coordinator.rounds(),gDpPairHz,out->rc,out->phase,out->firstPhase,rearm,out->modeError,out->modeStage,out->quiesceStep,out->quiesceRc,
   out->mainFrames,out->hdmiFrames,out->windowUs);
  return 0;
 }
 if(__atomic_load_n(&gPreholdRan,__ATOMIC_ACQUIRE)){out->rc=1;return 0;}   // memory/DAL state belongs to the hold
 if(!dp4kActive()&&hz!=160u){out->rc=1;N48LOG("DP160 operation %u refused: the first transition of a boot is the 160 Hz pair (a %u Hz round needs a completed return first)",op,hz);return 0;}   // 835
 const bool diagnostic=op==2,clockOnly=op==5,stayLive=op==6;
 if(!dp160_armed()||
    (diagnostic?(magic!=NAVI48_DP160_THERMAL_MAGIC||!dp160_diag_armed()):
                (magic!=(clockOnly?NAVI48_DP160_CLOCK_MAGIC:stayLive?NAVI48_DP160_LIVE_MAGIC:NAVI48_DP160_TRIAL_MAGIC)||dp160_diag_armed()))){out->rc=1;return 0;}
 if(!dpOperationAcquire()){out->rc=2;return 0;}
 struct Unlock{~Unlock(){__atomic_store_n(&gDpLtBusy,0u,__ATOMIC_RELEASE);}}unlock;
 if(__atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE)||
    __atomic_load_n(&gDpLtRan,__ATOMIC_ACQUIRE)||__atomic_load_n(&gDpLtOperationSeen,__ATOMIC_ACQUIRE)){
  out->rc=1;return 0;
 }
 __atomic_store_n(&gDp160Operation,1u,__ATOMIC_RELEASE);
 __atomic_store_n(&gDpLtOperationSeen,1u,__ATOMIC_SEQ_CST);
 __atomic_store_n(&gDpLtRan,1u,__ATOMIC_RELEASE);
 gDpPairHz=dp4kActive()?hz:160u;dp4kSetTargetHz(gDpPairHz);   // 835: the first transition is always the 160 pair (or macOS's chosen rate under dp4k)
 gDp160ForwardOwner=static_cast<DpLinkTest*>(&gDp160Trial);
 gDp160Trial.clockOnly=clockOnly;
 const bool ok=clockOnly?gDp160Coordinator.run<true>():stayLive?gDp160Coordinator.run<false,true>():gDp160Coordinator.run(diagnostic);
 gDp160ForwardOwner=nullptr;
 // roadmap-4k160 790: live 789 ended Live with a black panel. Record the sink's status once (DPCD reads only).
 if(stayLive&&ok)gDp160Trial.log_sink_status("live");
 if(stayLive&&ok)dpWantArm();   // 834 (A1b): from now on the mode macOS selects moves the link
 if(stayLive&&ok){gDpLiveHz=gDpPairHz;dp4kOnLive(gDpLiveHz);}   // 835
 dp160_fill(gDp160Cached);gDp160Cached.op=op;gDp160Cached.rc=ok?0:3;
 *out=gDp160Cached;
 __atomic_store_n(&gDp160Operation,2u,__ATOMIC_RELEASE);
 N48LOG("DP160 bounded operation %u rc %u phase %u first %u thermal %u fixed %u mode %u/%u; measured %u/%u frames in %u us; desktop returned %u",
  op,out->rc,out->phase,out->firstPhase,out->thermalReason,out->fixedPolicyFault,out->modeError,out->modeStage,
  out->mainFrames,out->hdmiFrames,out->windowUs,out->returnedDesktop);
 return 0;
}
// The tools' entry (selector 26): always the 160 pair.
uint32_t dp160Trial(uint32_t op,uint64_t magic,Navi48Dp160TrialReport*out){return dp160TrialRate(op,magic,160u,out);}
