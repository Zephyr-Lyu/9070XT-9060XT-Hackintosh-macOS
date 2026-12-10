// Included after navi48_dp_transport.inc. Concrete prepared-owner commit path,
// intentionally not attached to a selector, boot flag or main set_mode hook.
// The outer owner must first close/drain admission, hold/pin scanout, request
// producer pause and drain every other CPU/GPU/cursor writer. Current CAPS=0.
namespace {
struct DpCommitProof {
 DpTransportProof transport{};
 DpFramebufferOwner *framebuffer=nullptr; // real held sibling, not a cursor-owned boolean
 uint32_t modesetQualifications=0;
 bool clockMemoryPolicy=false,allWritersAndCursorOwned=false,manual60Qualified=false;
};
struct DpHardwareCommit {
 enum Phase { Idle,Prepared,Clock,Blank,LinkStop,Registers,Source,Stream,Unblank,Verify,Pair,Live,Failed };
 Phase phase=Idle,first=Idle;
 uint32_t token=0,generation=0;
 bool attempted=false;
 uint64_t deadline=0;
 amdgpu::N1cRef session{};n48dp_msg producer{};
 DpCommitProof evidence{};
 dcn41_dp_modeset_snapshot snapshot{}; // persistent; never placed on a kernel stack
 n48dpclock::Report clockReport{};
 bool paused() {
  n48dp_msg now{};
  return dpprod::n1c_dp_pause_control(session,N48DP_POLL,&producer,&now,nullptr)==kIOReturnSuccess&&
   n48dp_token(&producer,&now)&&!now.fault&&now.phase==N48DP_ACKED&&
   now.generation==generation&&now.session==session.id&&
   dpprod::n1c_dp_pause_drained(session,producer);
 }
 bool owned() {
  return phase!=Idle&&phase!=Failed&&::now_ns()/1000ull<deadline&&
   amdgpu::dal_hdmi_owned(token)&&dpprod::scanDpHoldHealthy(generation)&&paused()&&
   evidence.framebuffer&&evidence.framebuffer->healthy()&&
   evidence.transport.stillOwned&&evidence.transport.stillOwned(evidence.transport.owner);
 }
 static bool owner(void*p){return static_cast<DpHardwareCommit*>(p)->owned();}
 static bool stage(void*p,dcn41_dp_modeset_stage op){
  auto&s=*static_cast<DpHardwareCommit*>(p);
  return s.owned()&&s.evidence.transport.modeStage&&
   s.evidence.transport.modeStage(s.evidence.transport.owner,op)&&
   (s.phase==Prepared||amdgpu::dal_dp_clock_held(s.token));
 }
 bool fail() {
  if(phase!=Failed)first=phase;
  phase=Failed;dpprod::scanDpHoldFault(generation);
  n48dp_msg fault=producer,out{};fault.fault=N48DP_F_PROTOCOL;
  (void)dpprod::n1c_dp_pause_control(session,N48DP_FAULT,&fault,&out,nullptr);
  (void)gDpTransport.fail();
  // Retain lease, floor, snapshot, producer and both old/new buffers. No
  // implicit release, restore, mode publication, firmware retry or cleanup.
  return false;
 }
 bool counters(uint32_t&main,uint32_t&secondary){
  if(!owned())return false;
  const uint32_t a=gDcn.seg[2]+0x1b4du,b=gDcn.seg[2]+0x1c4du;
  if(b>=gDcn.dev->rmmioSize/4)return false;
  main=dpvRead(a);secondary=dpSecondaryFrames(dpvRead(b));   // 852 (H2)
  return main!=UINT32_MAX&&secondary!=UINT32_MAX&&owned();
 }
 bool verifyRates(){
  uint32_t a0,b0,a1,b1;if(!counters(a0,b0))return false;
  const uint64_t begin=::now_ns()/1000ull;
  unsigned polls=0;
  while(::now_ns()/1000ull-begin<200000){if(!owned()||polls++>=250)return false;IOSleep(1);}
  const uint64_t elapsed=::now_ns()/1000ull-begin;
  if(elapsed<200000||elapsed>300000||!counters(a1,b1))return false;
  const uint64_t da=(a1-a0)&0xffffffu,db=(b1-b0)&0xffffffu;
  // Counter measurement with +-2-frame sampling allowance, distinguishing
  // 4K60 from120. This does not establish pixels, PPS reception or no tearing.
  const uint64_t ea=elapsed*120,eb=elapsed*165;
  return da*1000000+2000000>=ea&&da*1000000<=ea+2000000&&
         db*1000000+2000000>=eb&&db*1000000<=eb+2000000;
 }
 bool runPrepared(const amdgpu::N1cRef&ref,const n48dp_msg&ack,uint32_t lease,
                  uint32_t gen,uint64_t mc,uint64_t bytes,const DpCommitProof&p){
  if(phase!=Idle||p.modesetQualifications!=DCN41_DP_MS_Q_ALL||
     !p.framebuffer||!p.framebuffer->contains(mc,bytes)||
     !p.clockMemoryPolicy||!p.allWritersAndCursorOwned||!p.manual60Qualified||
     !p.transport.stillOwned||!p.transport.modeStage||!lease||!gen||
     ack.phase!=N48DP_ACKED||ack.fault||ack.generation!=gen||ack.session!=ref.id||
     !hdmiLeaseReady(lease)||!dpprod::scanDpHoldHealthy(gen)||!hdmiBuffersValidate(lease))return false;
  session=ref;producer=ack;token=lease;generation=gen;evidence=p;
  deadline=::now_ns()/1000ull+2000000;phase=Prepared;
  if(!owned())return fail();
  DpTransportProof transport=p.transport;transport.owner=this;transport.stillOwned=owner;transport.modeStage=stage;
  if(!gDpTransport.begin(lease,gen,deadline,transport))return fail();
  gDpTransport.modes.qualifications=p.modesetQualifications;
  gDpTransport.modes.surface_mc=mc;gDpTransport.modes.allocation_bytes=bytes;
  if(!gDpTransport.preflight()||!gDpTransport.capture(&snapshot)||!snapshot.valid)return fail();
  if(!gDpTransport.qualifyReceiver())return fail();
  // Establish retention before the very first possible mailbox write. The
  // narrow clock sender itself verifies current600/DPM/owner before sending.
  phase=Clock;
  if(!dpprod::scanDpHoldMarkMutation(gen)||!hdmiLeaseMutating(lease))return fail();
  const auto rc=amdgpu::dal_dp_clock_raise(*gDcn.dev,lease,p.clockMemoryPolicy,&clockReport);
  attempted=clockReport.attempted;
  if(rc!=n48dpclock::Ok||!amdgpu::dal_dp_clock_held(lease))return fail();
  phase=Blank;if(!gDpTransport.runMode(DCN41_DP_MS_BLANK))return fail();
  phase=LinkStop;if(!gDpTransport.stopMain())return fail();
  phase=Registers;
  for(unsigned s=DCN41_DP_MS_STOP;s<=DCN41_DP_MS_START_TG;++s)
   if(!gDpTransport.runMode((dcn41_dp_modeset_stage)s))return fail();
  phase=Source;if(!gDpTransport.prepareSource())return fail();
  phase=Stream;if(!gDpTransport.startStream())return fail();
  phase=Unblank;if(!gDpTransport.runMode(DCN41_DP_MS_UNBLANK))return fail();
  phase=Verify;if(!verifyRates())return fail();
  phase=Pair;
  if(!owned()||!gDpTransport.pairReady()||!dpprod::scanDpPairPrepare(gen,lease,mc,true))return fail();
  bool live=false;
  for(unsigned n=0;n<100&&owned();++n){
   if(dpprod::scanDpPairActivate(gen,lease)){live=true;break;}
   if(dpprod::scanDpPairState(gen,lease)!=2)return fail();
   IOSleep(1);
  }
  if(!live)return fail();
  // The gate now admits presentation only; retained DAL/scan ownership blocks
  // legacy writes. Main producer resumes only after both physical halves agree.
  n48dp_msg resumed{};
  if(dpprod::n1c_dp_pause_resume(session,&producer,&resumed)!=kIOReturnSuccess||
     !n48dp_token(&producer,&resumed)||resumed.phase!=N48DP_RESUMED||resumed.fault)return fail();
  producer=resumed;phase=Live;
  return dpprod::scanDpPairHealthy(gen,lease)&&amdgpu::dal_dp_clock_held(lease)?true:fail();
 }
 // No manual restore implementation is inferred from snapshot[]. PHY60/sink
 // state, cursor/provider ownership and verified two-display handoff are open.
};
}
