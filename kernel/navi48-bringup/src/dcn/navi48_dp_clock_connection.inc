// Internal160 clock bridge. No selector, startup call or mode programming.
// Actual provider/producer/cursor objects supply ownership; no user boolean
// can impersonate those receipts. Lives persistently beside the DP transport.
#include "navi48_dp_clock_contract.h"
#include "navi48_dp_return60.h"
#include "navi48_dp_desktop_return.h"
void dpltHdmiTouch();   // navi48_dcn.cpp: refresh the HDMI scanout idle stamp
namespace {
struct Dp160ClockConnection {
 DpFramebufferOwner *fb=nullptr;DpCursorRuntime *cursor=nullptr;
 amdgpu::N1cRef session{};n48dp_msg producer{};
 n48shared::Lease lease{};n48shared::Report report{};
 uint64_t deadline=0;bool prepared=false,failed=false,returning=false,timingSaved=false;
 bool held=false; // roadmap-4k160: floors raised before the desktop; never sent/returned here
 uint32_t timing[16]{};
 uint64_t measuredAtNs=0,measurementUs=0;uint32_t measuredMain=0,measuredHdmi=0;
 bool desktopScanOpen=false,desktopHdmiOpen=false,desktopProviderOpen=false;
 dcn41_dp_modeset_snapshot original{};
 dcn41_dp_profile60 originalStream{};
 static constexpr uint32_t offsets[8]={0x1b2a,0x1b2b,0x1b2c,0x1b2d,0x1b2f,0x1b38,0x1b39,0x1b3a};
 static constexpr uint32_t masks[8]={0x7fff,0x7fff7fff,0x7fff7fff,1,0x7fff,0x7fff7fff,0x7fff7fff,0x101};
 uint32_t ownedWhy=0;   // the first failed check of the last owned() (log only)
 bool paused(){
  n48dp_msg out{};
  return dpprod::n1c_dp_pause_control(session,N48DP_POLL,&producer,&out,nullptr)==kIOReturnSuccess&&
   n48dp_token(&producer,&out)&&out.phase==N48DP_ACKED&&!out.fault&&
   out.generation==lease.generation&&out.session==session.id&&
   dpprod::n1c_dp_pause_drained(session,producer);
 }
 // The return's "the original producer is still paused": the main display's producer stays ACKED for the whole 160 Hz life (private
 // frames present); the second display's producer is LIVE on the pair then (Active) and ACKED again from the return's take-back on.
 bool pausedOrLive(){return paused()||dpprod::frameLive2(producer);}
 bool owned(){
  // Stage 6 (second hardware trial, 10 Dec 2026: "owned 0" at the raise): the second display's pointer is its own hardware cursor
  // (navi48_dp2_cursor.inc); the engine's cursor runtime is never prepared there, so it has no lock and no state to check.
  const bool second=dpprod::second();
  ownedWhy=0;
  if(!prepared||failed||!gDcn.armed||!gDcn.dev||!gDcn.owner||!fb||!cursor)ownedWhy=1;
  else if(::now_ns()/1000ull>=deadline)ownedWhy=2;
  else if(!hdmiLeaseReady(lease.token))ownedWhy=3;
  else if(!amdgpu::dal_hdmi_owned(lease.token))ownedWhy=4;
  else if(!dpprod::scanDpHoldHealthy(lease.generation))ownedWhy=5;
  else if(!hdmiBuffersValidate(lease.token))ownedWhy=6;
  else if(!fb->healthy())ownedWhy=7;
  else if(!paused())ownedWhy=8;
  else if(!second&&!cursor->lock)ownedWhy=9;
  else if(returning&&!dpprod::n1c_dp_frame_return_owned(session,producer))ownedWhy=10;
  if(ownedWhy)return false;
  if(second)return true;
  // No caller holds gScan.lock here. Same cursor->native/scan ordering as the
  // existing cursor runtime. A prepared cursor which is still active refuses.
  IOLockLock(cursor->lock);
  const bool ok=cursor->provider==fb&&cursor->generation==lease.generation&&
   cursor->lease==lease.token&&cursor->prepared&&!cursor->active&&!cursor->failed&&
   cursor->hw.old_retired&&cursor->hw.state==(returning?7u:3u);
  IOLockUnlock(cursor->lock);return ok;
 }
 static bool guard(void*p,const n48shared::Lease&l){
  auto&s=*static_cast<Dp160ClockConnection*>(p);
  return l.token==s.lease.token&&l.generation==s.lease.generation&&l.epoch==s.lease.epoch&&s.owned();
 }
 static void fault(void*p,n48shared::Fault){
  auto&s=*static_cast<Dp160ClockConnection*>(p);s.failed=true;
  if(s.fb)s.fb->quarantine();
  if(s.lease.token)(void)gHdmiLease.close_present(s.lease.token);
  dpprod::scanDpHoldFault(s.lease.generation);
  n48dp_msg q=s.producer,out{};q.fault=N48DP_F_GPU_UNKNOWN;
  (void)dpprod::n1c_dp_pause_control(s.session,N48DP_FAULT,&q,&out,nullptr);
 }
 bool read(uint32_t off,uint32_t&value){
  if(!owned())return false;
  const uint64_t a=uint64_t(gDcn.seg[2])+off;
  if(a>UINT32_MAX||a>=gDcn.dev->rmmioSize/4)return false;
  value=dpvRead(uint32_t(a));return value!=UINT32_MAX&&owned();   // stage 5: the engine's timings and frame counter (through the view)
 }
 bool timings(bool capture){
  if(!capture&&!timingSaved)return false;
  for(unsigned p=0;p<2;++p)for(unsigned n=0;n<8;++n){
   uint32_t v=0;if(!read(offsets[n]+p*0x100u,v))return false;
   if(capture)timing[p*8+n]=v&masks[n];
   else if((v&masks[n])!=timing[p*8+n])return false;
  }
  if(capture)timingSaved=true;
  return true;
 }
 bool measure60(uint64_t end){
  if(!owned()||!timings(false))return false;
  uint32_t a0=0,b0=0,a1=0,b1=0;
  if(!read(0x1b4d,a0)||!read(0x1c4d,b0))return false;
  b0=dpSecondaryFrames(b0);   // 852 (H2)
  const auto start=::now_ns()/1000ull;
  if(start>=end||end-start<=1000000)return false;
  unsigned polls=0;uint64_t last=start,now=start;
  do{
   if(!owned()||polls++>=1101)return false;
   IOSleep(1);now=::now_ns()/1000ull;
   if(now<last||now>=end)return false;last=now;
  }while(now-start<1000000);
  if(!read(0x1b4d,a1)||!read(0x1c4d,b1)||!timings(false))return false;
  b1=dpSecondaryFrames(b1);   // 852 (H2)
  const auto elapsed=::now_ns()/1000ull-start;
  if(elapsed<1000000||elapsed>1100000)return false;
  const uint64_t da=(a1-a0)&0xffffffu,db=(b1-b0)&0xffffffu;
  // One-second window distinguishes165 from160; original timing words are
  // checked as well. This does not prove correct pixels or producer handback.
  const bool ok=da*1000000+2000000>=elapsed*60&&da*1000000<=elapsed*60+2000000&&
   db*1000000+2000000>=elapsed*165&&db*1000000<=elapsed*165+2000000&&owned();
  if(ok){measuredAtNs=::now_ns();measurementUs=elapsed;measuredMain=(uint32_t)da;measuredHdmi=(uint32_t)db;}
  return ok;
 }
 static bool measured(void*p,const n48shared::Lease&l,uint64_t end){
  auto&s=*static_cast<Dp160ClockConnection*>(p);
  return s.returning&&guard(p,l)&&s.measure60(end);
 }
 static bool preparation(void*p,const n48shared::Lease&l,uint64_t end){
  auto&s=*static_cast<Dp160ClockConnection*>(p);
  return !s.returning&&!s.held&&guard(p,l)&&
   !gDpTransport.stop.started&&!gDpTransport.source.started&&!gDpTransport.pipeline.started&&
   n48dpclockcontract::preparation_only(gDpTransport.modes,s.original)&&
   s.measure60(end)&&guard(p,l);
 }
 // roadmap-4k160 827 (D1b-2): a completed return (clock Restored, never the held-floor mode) leaves this object spent. Forget it
 // for the next round; raise() binds everything again. No message, no register access.
 bool restoredForRound()const{
  return prepared&&returning&&!failed&&!held&&report.state==n48shared::State::Restored&&report.first==n48shared::Fault::None&&
   desktopScanOpen&&desktopHdmiOpen&&desktopProviderOpen;
 }
 bool rearmRound(){
  if(!restoredForRound())return false;
  fb=nullptr;cursor=nullptr;session={};producer={};lease={};report={};deadline=0;
  prepared=returning=timingSaved=false;desktopScanOpen=desktopHdmiOpen=desktopProviderOpen=false;
  bzero(timing,sizeof(timing));measuredAtNs=measurementUs=0;measuredMain=measuredHdmi=0;
  bzero(&original,sizeof(original));bzero(&originalStream,sizeof(originalStream));
  return true;
 }
 bool cancelledFor(const amdgpu::N1cRef&ref,const n48dp_msg&token,uint32_t owner,uint32_t generation)const{
  return prepared&&!failed&&!returning&&!held&&report.state==n48shared::State::Cancelled&&
   report.cancelComplete&&lease.token==owner&&lease.generation==generation&&
   ref.id==session.id&&n48dp_token(&producer,&token);
 }
 bool cancelPreparation(uint64_t end){
  if(failed||returning||held||!prepared||report.state!=n48shared::State::Held||!gDcn.dev)return false;
  deadline=end;
  const bool ok=amdgpu::dal_dp_shared_clock_cancel_prepare(*gDcn.dev,lease.token,&report,end);
  N48LOG("DP160 clock cancel: ok %u state %u first %u cancel-first %u complete %u rest DISP %u DPP %u kHz floor/dto %u/%u reply 0x%x",
   ok,(unsigned)report.state,(unsigned)report.first,(unsigned)report.cancelFirst,report.cancelComplete,
   report.restDispKHz,report.restDppKHz,report.cancelFloorAttempts,report.cancelDtoAttempts,report.lastRawReply);
  if(ok)gDpTransport.modes.qualifications&=~(uint32_t)DCN41_DP_MS_Q_CLOCKS;
  else if(!failed)fault(this,n48shared::Fault::Return60);
  return ok;
 }
 bool raise(const amdgpu::N1cRef&ref,const n48dp_msg&ack,uint32_t token,uint32_t generation,
            DpFramebufferOwner&provider,DpCursorRuntime&cur,uint64_t mc,uint64_t bytes,
            const dcn41_dp_modeset_snapshot&saved,const dcn41_dp_profile60&savedStream,uint64_t end){
  // roadmap-4k160 E14: the same admission, one named check at a time (log only; no behaviour change).
  auto refuse=[&](const char*why,uint64_t a,uint64_t b){N48LOG("DP160 clock raise refused: %s (0x%llx 0x%llx) serial %llu",why,
   (unsigned long long)a,(unsigned long long)b,(unsigned long long)amdgpu::smu_traffic_serial());return false;};
  if(prepared||failed)return refuse("state prepared/failed",prepared,failed);
  if(!gDcn.dev||!token||!generation||!end)return refuse("device/token/generation/deadline",token,generation);
  if(!mc||(mc&65535u)||bytes<3840ull*2160*4)return refuse("surface mc/bytes",mc,bytes);
  if(ack.phase!=N48DP_ACKED||ack.fault)return refuse("producer ack phase/fault",ack.phase,ack.fault);
  if(ack.session!=ref.id||ack.generation!=generation)return refuse("producer ack session/generation",ack.session,ack.generation);
  if(!provider.contains(mc,bytes))return refuse("provider range",mc,bytes);
  if(!provider.mode160Ready())return refuse("provider mode160Ready",0,0);
  if(!gDpTransport.localQualified||!gDpTransport.receiverQualified)return refuse("transport local/receiver qualified",gDpTransport.localQualified,gDpTransport.receiverQualified);
  if(gDpTransport.token!=token||gDpTransport.generation!=generation)return refuse("transport token/generation",gDpTransport.token,gDpTransport.generation);
  if(gDpTransport.targetHz!=160||saved.profile_id!=160)return refuse("target/profile 160",gDpTransport.targetHz,saved.profile_id);
  if(!amdgpu::dal_dp_fixed_policy_held(*gDcn.dev,token)){amdgpu::dal_dp_fixed_policy_explain(*gDcn.dev,token);
   return refuse("fixed DCF policy held",token,0);}
  if(!n48dpclockcontract::before_raise(gDpTransport.modes,saved))return refuse("before_raise contract",gDpTransport.modes.qualifications,gDpTransport.modes.next_stage);
  if(!n48dpclockcontract::same_profile(savedStream,savedStream))return refuse("same_profile",0,0);
  n48dpmem::BootTables tables{};
  if(!amdgpu::smu_boot_dpm_copy(*gDcn.dev,&tables)||!tables.epoch)return refuse("boot dpm tables",tables.epoch,0);
  fb=&provider;cursor=&cur;session=ref;producer=ack;lease={token,generation,tables.epoch};
  deadline=end;original=saved;originalStream=savedStream;prepared=true;
  {const bool o=owned();const bool t1=o&&timings(true);const bool t2=t1&&timings(false);const bool m=t2&&measure60(end);
   if(!m){N48LOG("DP160 clock raise refused: owned %u (check %u) timings-main %u timings-hdmi %u measure60 %u",o,ownedWhy,t1,t2,m);
    fault(this,n48shared::Fault::Admission);return false;}}
  amdgpu::DpSharedClockBinding b{};b.ctx=this;b.lease=lease;
  // This bridge is ONLY for the already-proven0/3 primary+2 HDMI routing.
  // No logical DML index or segment address is accepted from a user client.
  b.plan={15,9,4,{705882,0,392470,705882}};b.dcnSegment1=gDcn.seg[1];
  if(dp4kActive()){
   b.plan.floorMhz=dp4kFloorFor(gDpPairHz);
   const uint32_t needDpp=dp4kMinDppFor(gDpPairHz);
   const uint32_t mainDpp=needDpp>705882u?needDpp:705882u;
   b.plan.requiredKHz[0]=mainDpp;b.plan.requiredKHz[3]=mainDpp;
  }
  if(dpOneDisplay()){b.plan.ownerMask=9;b.plan.hdmiMask=0;b.plan.requiredKHz[2]=0;b.plan.noSecondary=true;}   // 852 (H2): pipes 0 + 3 only
  // 861 (C3 M-D): with the second display on pipe 1 that pipe is an OWNER without a requirement of its own: the controller keeps the clock it has
  // (planDtos: an active pipe with requiredKHz 0 keeps base x phase / modulo; its DTO is re-planned for the raised reference and restored on return).
  b.plan.ownerMask=dpClockPlanOwners();
  dpvClockPlan(b.plan);   // stage 5: the plan above is the engine's; the controller works on the hardware's pipes
  b.plan.dcf750=amdgpu::dal_dp_dcf750_armed();
  b.plan.roundedDisplay=true;
  b.quiescedOwned=guard;b.measured60_165=measured;b.retainFault=fault;b.preparation60_165=preparation;
  const bool ok=amdgpu::dal_dp_shared_clock_prepare(*gDcn.dev,b,&report,end);
  N48LOG("DP160 clock raise: shared prepare ok %u state %u first %u serial %llu",ok,(unsigned)report.state,(unsigned)report.first,
   (unsigned long long)amdgpu::smu_traffic_serial());
  N48LOG("DP160 actual clocks: DISP %u DPP %u kHz, cancelled %u inverse writes %u/%u",
   report.raisedDispKHz,report.raisedDppKHz,report.cancelComplete,report.cancelFloorAttempts,report.cancelDtoAttempts);
  if(!ok){char lt[400];amdgpu::dal_dp_shared_clock_last_text(lt,sizeof(lt));N48LOG("DP160 clock raise refused at: %s; floor attempts %u reply %u",lt,report.floorAttempts,report.lastRawReply);}
  if(!ok&&!failed&&!(report.state==n48shared::State::Cancelled&&report.cancelComplete))fault(this,n48shared::Fault::Admission);
  if(!ok)return false;
  // The target bit is earned only after both measured domain clocks and DTOs.
  // GROUP_LATCH remains absent until the mode executor verifies the pair.
  if(!owned()||!n48dpclockcontract::before_raise(gDpTransport.modes,original)){
   fault(this,n48shared::Fault::Owner);return false;
  }
  gDpTransport.modes.qualifications|=DCN41_DP_MS_Q_CLOCKS;
  return true;
 }
 // roadmap-4k160 op 4: the same owner/transport admission as raise(), but the
 // 720 floors and DTOs were already earned before the desktop by the prehold
 // sequencer (same plan, same gSharedClock controller). NO SMU/DAL message:
 // only the retained Held report, a register readback (dal_dp_clock_held ->
 // accepts_held_snapshot) and the physical 60/165 measurement.
 bool adoptHeld(const amdgpu::N1cRef&ref,const n48dp_msg&ack,uint32_t token,uint32_t generation,
            DpFramebufferOwner&provider,DpCursorRuntime&cur,uint64_t mc,uint64_t bytes,
            const dcn41_dp_modeset_snapshot&saved,const dcn41_dp_profile60&savedStream,
            const n48shared::Report&heldReport,uint64_t receiptEpoch,uint64_t end){
  if(prepared||failed||!gDcn.dev||!token||!generation||!end||!mc||(mc&65535u)||bytes<3840ull*2160*4||
     heldReport.state!=n48shared::State::Held||heldReport.first!=n48shared::Fault::None||
     ack.phase!=N48DP_ACKED||ack.fault||ack.session!=ref.id||ack.generation!=generation||
     !provider.contains(mc,bytes)||!provider.mode160Ready()||!gDpTransport.localQualified||
     !gDpTransport.receiverQualified||gDpTransport.token!=token||gDpTransport.generation!=generation||
     gDpTransport.targetHz!=160||saved.profile_id!=160||
     !amdgpu::dal_dp_fixed_policy_held(*gDcn.dev,token)||!amdgpu::dal_dp_clock_held(token)||
     !n48dpclockcontract::before_raise(gDpTransport.modes,saved)||
     !n48dpclockcontract::same_profile(savedStream,savedStream))return false;
  n48dpmem::BootTables tables{};
  if(!amdgpu::smu_boot_dpm_copy(*gDcn.dev,&tables)||!tables.epoch||tables.epoch!=receiptEpoch)return false;
  fb=&provider;cursor=&cur;session=ref;producer=ack;lease={token,generation,tables.epoch};
  deadline=end;original=saved;originalStream=savedStream;report=heldReport;held=true;prepared=true;
  if(!owned()||!timings(true)||!timings(false)||!measure60(end)||!amdgpu::dal_dp_clock_held(token)||
     !owned()||!n48dpclockcontract::before_raise(gDpTransport.modes,original)){
   fault(this,n48shared::Fault::Admission);return false;
  }
  gDpTransport.modes.qualifications|=DCN41_DP_MS_Q_CLOCKS;
  return true;
 }
 bool afterVerifiedMode60(const dcn41_dp_restore60&restore,const dcn41_dp_stream&stream,
                          const dcn41_dp_profile60&profile,uint32_t token,uint32_t generation,
                          uint64_t end){
  // Caller restores display/DSC/link and re-closes/drains presentation first.
  // Fresh physical timing/counter checks are mandatory; no expired guard reuse.
  if(failed||!prepared||report.state!=n48shared::State::Held||
     token!=lease.token||generation!=lease.generation||
     !n48dpclockcontract::restored60(restore,stream,profile,original)||
     !n48dpclockcontract::same_profile(profile,originalStream))return false;
  deadline=end;returning=true;
  if(held){
   // Floors stay 720 for the boot: no DAL return. True only means a fresh
   // 60/165 measurement and the unchanged Held readback; dp160Return60 then
   // reports clockMayBeHeld=true and the desktop return runs heldFloor.
   const bool ok=measure60(end)&&amdgpu::dal_dp_clock_held(lease.token)&&owned();
   if(!ok&&!failed)fault(this,n48shared::Fault::Return60);
   return ok;
  }
  const bool ok=amdgpu::dal_dp_shared_clock_return60(*gDcn.dev,lease.token,&report,end);
  if(!ok&&!failed)fault(this,n48shared::Fault::Return60);
  return ok; // Still no lease/pin release or provider/producer resume.
 }
};
// Persistent storage is required by retained kernel callbacks. No invocation
// is made by declaring it, and no live mode selector exposes it.
static Dp160ClockConnection gDp160ClockConnection __attribute__((used));
static __attribute__((used)) bool dp160ConnectClocks(const amdgpu::N1cRef&ref,const n48dp_msg&ack,
 uint32_t lease,uint32_t generation,DpFramebufferOwner&fb,DpCursorRuntime&cursor,
 uint64_t mc,uint64_t bytes,const dcn41_dp_modeset_snapshot&saved,
 const dcn41_dp_profile60&savedStream,uint64_t deadline){
 return gDp160ClockConnection.raise(ref,ack,lease,generation,fb,cursor,mc,bytes,saved,savedStream,deadline);
}
static __attribute__((used)) bool dp160AdoptHeldClocks(const amdgpu::N1cRef&ref,const n48dp_msg&ack,
 uint32_t lease,uint32_t generation,DpFramebufferOwner&fb,DpCursorRuntime&cursor,
 uint64_t mc,uint64_t bytes,const dcn41_dp_modeset_snapshot&saved,
 const dcn41_dp_profile60&savedStream,const n48shared::Report&heldReport,uint64_t receiptEpoch,uint64_t deadline){
 return gDp160ClockConnection.adoptHeld(ref,ack,lease,generation,fb,cursor,mc,bytes,saved,savedStream,
  heldReport,receiptEpoch,deadline);
}
static __attribute__((used)) bool dp160ReturnClocksAfterMode60(const dcn41_dp_restore60&restore,
 const dcn41_dp_stream&stream,const dcn41_dp_profile60&profile,uint32_t token,
 uint32_t generation,uint64_t deadline){
 return gDp160ClockConnection.afterVerifiedMode60(restore,stream,profile,token,generation,deadline);
}
static bool dp160ReturnClockCallback(void*,const dcn41_dp_restore60&restore,
 const dcn41_dp_stream&stream,const dcn41_dp_profile60&profile,uint64_t deadline){
 const auto&lease=gDp160ClockConnection.lease;
 return dp160ReturnClocksAfterMode60(restore,stream,profile,lease.token,lease.generation,deadline);
}
static bool dp160PausePrivateForReturn(void*,uint64_t endUs){
 if(endUs>UINT64_MAX/1000u)return false;
 auto&s=gDp160ClockConnection;
 // roadmap-4k160 802 (live 801 froze at Pause, 0 ms in): n1c_dp_frame_return_begin accepts a deadline at most 3 s away and
 // wants the SAME deadline on every call. 801 raised the return's display budget to 5 s and passed that whole deadline
 // here, so the very first call was refused, after HDMI presentation had already been closed. The pause keeps its own
 // fixed sub-deadline (<= 2.9 s, within the caller's), computed BEFORE anything is closed.
 uint64_t last=::now_ns()/1000u;
 if(last>=endUs)return false;
 const uint64_t pauseEnd=endUs-last>2900000u?last+2900000u:endUs;
 if(!gHdmiLease.close_present(s.lease.token))return false;
 for(unsigned n=0;n<3001&&last<pauseEnd;n++){
  {const auto t=::now_ns()/1000u;if(t<last||t>=pauseEnd)return false;last=t;}   // never call past the fixed sub-deadline
  const auto rc=dpprod::n1c_dp_frame_return_begin(s.session,s.producer,pauseEnd*1000u);
  const auto now=::now_ns()/1000u;if(now<last||now>=pauseEnd)return false;
  if(rc==kIOReturnSuccess&&hdmiLeaseReady(s.lease.token)){
   // roadmap-4k160 800: HDMI flipped freely while the 160 Hz desktop was live; its preflight snapshot is stale. The gate is
   // closed and drained now: take the fresh settled snapshot every later return check validates against (<= 100 ms).
   const uint64_t limit=now+100000u<pauseEnd?now+100000u:pauseEnd;
   return hdmiBuffersRecapture(s.lease.token,limit);
  }
  if(rc!=kIOReturnSuccess&&rc!=kIOReturnBusy)return false;
  last=now;IOSleep(1);
 }
 return false;
}
static bool dp160PairEndedForReturn(void*,uint64_t endUs){
 const auto&s=gDp160ClockConnection;
 return ::now_ns()/1000u<endUs&&dpprod::n1c_dp_frame_return_owned(s.session,s.producer);
}
static bool dp160CursorOffForReturn(void*,uint64_t endUs){
 if(dpprod::second())return ::now_ns()/1000u<endUs;   // stage 6: no engine cursor on the second display (its own hardware cursor follows the plane)
 auto*s=gDp160ClockConnection.cursor;return s&&s->retireForReturn(endUs);
}
static bool dp160ResumeSingleForReturn(void*,const n48return60::Saved&saved,uint64_t endUs){
 const auto&s=gDp160ClockConnection;
 return ::now_ns()/1000u<endUs&&dpprod::n1c_dp_frame_return_owned(s.session,s.producer)&&
  dpprod::scanDpPrivateResumeSingle(saved.generation,saved.lease,saved.singleMc,saved.pitchBytes)&&
  ::now_ns()/1000u<endUs;
}
static bool dp160MeasureForReturn(void*,uint64_t endUs){
 auto&s=gDp160ClockConnection;s.returning=true;s.deadline=endUs;return s.measure60(endUs);
}
static bool dp160PublishForReturn(void*,uint64_t endUs){
 auto&s=gDp160ClockConnection;
 return ::now_ns()/1000<endUs&&s.fb&&s.fb->publish60(s.measuredAtNs,s.measurementUs,s.measuredMain,s.measuredHdmi);
}
static uint64_t dp160DesktopNow(void*){return ::now_ns()/1000;}
static bool dp160DesktopOwned(void*){
 auto&s=gDp160ClockConnection;
 if(s.failed||!s.fb||!s.cursor||!gDcn.armed||!s.prepared||!s.returning||
    s.report.state!=(s.held?n48shared::State::Held:n48shared::State::Restored)||
    (s.held&&!amdgpu::dal_dp_clock_held(s.lease.token))||!amdgpu::dal_dp_memory_held_ready(s.lease.token)||
    !amdgpu::dal_hdmi_owned(s.lease.token)||
    // roadmap-4k160 800: after the handback reopened HDMI it flips again; only pin / metadata facts can hold then.
    !(s.desktopHdmiOpen?hdmiBuffersPinnedOpen(s.lease.token):hdmiBuffersValidate(s.lease.token))||
    !(s.desktopHdmiOpen?gHdmiLease.presentation_owner(s.lease.token):hdmiLeaseReady(s.lease.token)))return false;
 if(!(s.desktopProviderOpen?s.fb->released60:s.fb->healthy()))return false;
 return s.desktopScanOpen?dpprod::n1c_dp_frame_return_ready(s.session,s.producer):
  dpprod::n1c_dp_frame_return_owned(s.session,s.producer);
}
static bool dp160DesktopCursor(void*,uint64_t end){auto&s=gDp160ClockConnection;return s.fb&&s.fb->restoreOriginalCursor(end);}
static bool dp160DesktopScan(void*){auto&s=gDp160ClockConnection;s.desktopScanOpen=dpprod::scanDpReturnAdmission(s.lease.generation,s.lease.token);return s.desktopScanOpen;}
// roadmap-4k160 828 (live 827, d1b3-061130): while the return holds the HDMI presentation gate closed (about 4 s) no HDMI scanout call
// is admitted, so the HDMI idle stamp goes stale. The watchdog skips its check while the gate is closed, but right after the reopen
// it saw "5 s idle" before WindowServer's next keep-alive (about 1 per second on an idle HDMI desktop) and, because the DP owner
// retains HDMI, marked the plane want-restore + restore-failed for the rest of the boot (HDMI presents refused, the pinned-open fact
// false, so no second round). The forward path refreshes the stamp after its reopen; the return did not. Refresh it BEFORE the gate
// opens (the watchdog can never observe a stale stamp through an open gate) and again after.
static bool dp160DesktopHdmi(void*){
 auto&s=gDp160ClockConnection;dpltHdmiTouch();
 s.desktopHdmiOpen=gHdmiLease.reopen_present(s.lease.token);
 if(s.desktopHdmiOpen)dpltHdmiTouch();
 return s.desktopHdmiOpen;
}
static bool dp160DesktopProvider(void*){auto&s=gDp160ClockConnection;s.desktopProviderOpen=s.fb&&s.fb->releaseAfter60();return s.desktopProviderOpen;}
static bool dp160DesktopProducer(void*){auto&s=gDp160ClockConnection;return dpprod::n1c_dp_frame_return_resume(s.session,s.producer)==kIOReturnSuccess;}
static void dp160DesktopFault(void*){Dp160ClockConnection::fault(&gDp160ClockConnection,n48shared::Fault::Return60);}
static n48desktop::Return gDp160DesktopReturn;
// Persistent state records the first attempted return; no stack object can
// discard a partial display restore and make a subsequent call look fresh.
static n48return60::Return gDp160Return;
static volatile uint32_t gDp160ReturnOperation=0; // 0 fresh,1 executing,2 immutable result
static n48return60::Report gDp160ReturnReport{};
static __attribute__((used)) n48return60::Report dp160Return60(
 const n48return60::Saved&saved,const n48return60::Facts&facts,n48return60::Binding binding){
 uint32_t expected=0;
 if(!__atomic_compare_exchange_n(&gDp160ReturnOperation,&expected,1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)){
  if(expected==2u)return gDp160ReturnReport;
  n48return60::Report busy{};busy.result=n48return60::Result::Busy;return busy;
 }
 const auto finish=[](n48return60::Report r){
  gDp160ReturnReport=r;__atomic_store_n(&gDp160ReturnOperation,2u,__ATOMIC_RELEASE);return r;
 };
 const auto&lease=gDp160ClockConnection.lease;
 if(gDp160ClockConnection.failed||gDp160ClockConnection.report.state!=n48shared::State::Held||
    saved.bootEpoch!=lease.epoch||saved.generation!=lease.generation||saved.lease!=lease.token||
    !saved.registers.valid||saved.registers.count!=gDp160ClockConnection.original.count||
    saved.registers.profile_id!=gDp160ClockConnection.original.profile_id||
    !n48dpclockcontract::same_profile(saved.stream,gDp160ClockConnection.originalStream))
  return finish(n48return60::Report{});
 for(unsigned i=0;i<saved.registers.count;++i)
  if(saved.registers.value[i]!=gDp160ClockConnection.original.value[i])return finish(n48return60::Report{});
 // The concrete register/stream executors feed their completed state directly
 // to the retained clock connection. The outer backend cannot substitute a
 // boolean "clock released" callback for actual720->600 verification.
 binding.release_clock=dp160ReturnClockCallback;
 binding.pause_private=dp160PausePrivateForReturn;
 binding.end_pair=dp160PairEndedForReturn;
 binding.disable_cursor=dp160CursorOffForReturn;
 binding.resume_single=dp160ResumeSingleForReturn;
 binding.measure60_165=dp160MeasureForReturn;
 binding.publish60=dp160PublishForReturn;
 if(!gDp160Return.bind(saved,binding))return finish(n48return60::Report{});
 (void)gDp160Return.run(facts);
 auto report=gDp160Return.status();
 if(report.result==n48return60::Result::Failed&&!gDp160ClockConnection.failed)
  Dp160ClockConnection::fault(&gDp160ClockConnection,n48shared::Fault::Return60);
 const bool heldFloor=gDp160ClockConnection.held;
 // Held mode: Release only verified the kept floors, so state the truth.
 if(heldFloor&&report.result==n48return60::Result::Complete)report.clockMayBeHeld=true;
 if(report.result==n48return60::Result::Complete){
  const auto now=dp160DesktopNow(nullptr);
  const n48desktop::Io io{nullptr,dp160DesktopNow,dp160DesktopOwned,dp160DesktopCursor,
   dp160DesktopScan,dp160DesktopHdmi,dp160DesktopProvider,dp160DesktopProducer,dp160DesktopFault};
  if(now>UINT64_MAX-1000000||!gDp160DesktopReturn.run(io,report,gDp160ClockConnection.report,now+1000000,heldFloor)){
   report.result=n48return60::Result::Failed;dp160DesktopFault(nullptr);
  }else report.desktopResumed=true;
 }
 return finish(report); // All old/private BOs stay pinned even after resuming.
}
} // namespace
