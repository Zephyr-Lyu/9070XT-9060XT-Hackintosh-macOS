// Production preparation-cancellation adapter. It cannot restore an unknown
// clock/mode state, nor reset a fault. A completed clock inverse is separately
// authenticated by the persistent clock owner. Its only hardware writes are the
// existing provider cursor restore after proven complete old-cursor retirement.
namespace {
static bool dpAbortProviderCapable(){
 if(dpprod::second())return true;   // stage 5: the second display's owner is virtual (no RDNA4FB handoff to cancel)
 if(!gDcn.owner)return false;auto*pci=gDcn.owner->getProvider();if(!pci)return false;
 auto*it=pci->getChildIterator(gIOServicePlane);if(!it)return false;
 IOService*fb=nullptr;unsigned found=0;
 while(auto*o=it->getNextObject())if(auto*s=OSDynamicCast(IOService,o))if(s->metaCast("RDNA4FB")){
  ++found;if(!fb){fb=s;fb->retain();}}
 it->release();bool ok=false;
 if(found==1&&fb&&!fb->isInactive()&&fb->getProvider()==pci){
  const auto*sym=OSSymbol::withCString(N48_DP_ABORT_PROBE_FUNCTION);
  if(sym){n48dpmode2::AbortProbe q{},r{};
   ok=fb->callPlatformFunction(sym,false,gDcn.owner,&q,&r,nullptr)==kIOReturnSuccess&&
    r.version==1&&r.size==sizeof(r)&&r.supported==1&&!r.reserved&&
    !fb->isInactive()&&fb->getProvider()==pci;sym->release();}
 }
 if(fb)fb->release();return ok;
}
struct DpPreparationAbort {
 DpLinkTest&t;
 n48shared::Registers::Raw clock{};
 uint32_t timing[16]{};
 bool baseline=false,nativeBegun=false,scanOpen=false,hdmiOpen=false,cursorDone=false,retained=false,ran=false;
 uint64_t stamp=0,window=0;uint32_t mainFrames=0,hdmiFrames=0;
 n48abort::Report report{};
 explicit DpPreparationAbort(DpLinkTest&owner):t(owner){}
 uint64_t now(){return ::now_ns()/1000u;}
 bool basic(){return !t.abort()&&gDcn.armed&&gDcn.dev&&t.gen==scanGeneration()&&
  t.leaseTaken&&amdgpu::dal_hdmi_owned(t.lease);}
 static bool guardRead(void*p){return static_cast<DpPreparationAbort*>(p)->basic();}
 static bool readAbsolute(void*p,uint32_t a,uint32_t*v){
  auto&s=*static_cast<DpPreparationAbort*>(p);
  if(!v||!s.basic()||uint64_t(a)>=gDcn.dev->rmmioSize/4)return false;
  *v=dcn_rreg(&gDcn,a);return *v!=UINT32_MAX&&s.basic();
 }
 n48shared::Registers registers(){return {this,gDcn.seg[1],gDcn.dev->rmmioSize/4,guardRead,readAbsolute,nullptr};}
 static bool same(const n48shared::Registers::Raw&a,const n48shared::Registers::Raw&b){
  if(a.ctrl!=b.ctrl||a.db!=b.db)return false;
  for(unsigned i=0;i<7;i++)if(a.clock[i]!=b.clock[i])return false;
  for(unsigned i=0;i<4;i++)if(a.dto[i]!=b.dto[i])return false;return true;
 }
 bool clocks(bool capture){
  if(!basic())return false;n48shared::Registers::Raw a{},b{};
  auto io=registers();if(!io.sample(a)||!io.sample(b)||!same(a,b))return false;
  const auto c=n48dal::decode_clocks(a.clock[0],a.clock[1],a.clock[2],a.clock[3]);
  // The baseline is captured only at the boot 600MHz floors. After a completed,
  // authenticated inverse (roadmap-4k160 776) PMFW may leave 620689 kHz (DID 29).
  if(!c.ok||!c.dentAgree||!c.chgDone)return false;
  // The boot rest clocks are the shared controller's base: 600000 at boot, or what PMFW gave for the 600 floors in a role swap boot
  // (n48shared::Controller::boot_rebase, 600000 or 620689 - the values a resume also accepts).
  const uint32_t bd=amdgpu::dal_dp_shared_clock_base_khz(0),bp=amdgpu::dal_dp_shared_clock_base_khz(1);
  if(!amdgpu::dal_dp_shared_clock_rest_ok(bd)||!amdgpu::dal_dp_shared_clock_rest_ok(bp))return false;   // stage 6: or the external floors
  if(capture){if(c.dispKhz!=bd||c.dppKhz!=bp)return false;clock=a;return true;}
  if(!baseline)return false;
  if(!clockCancelled())return c.dispKhz==bd&&c.dppKhz==bp&&same(clock,a);
  return amdgpu::dal_dp_shared_clock_rest_ok(c.dispKhz)&&amdgpu::dal_dp_shared_clock_rest_ok(c.dppKhz)&&
   n48shared::Registers::sameAfterRoundedInverse(clock,a);
 }
 bool rd(uint32_t off,uint32_t&v){
  if(!basic())return false;const uint64_t a=uint64_t(gDcn.seg[2])+off;
  if(a>UINT32_MAX||uint64_t(a)>=gDcn.dev->rmmioSize/4)return false;
  v=dpvRead(uint32_t(a));return v!=UINT32_MAX&&basic();   // stage 5: display registers of the engine (the clock registers stay readAbsolute)
 }
 bool timings(bool capture){
  if(!capture&&!baseline)return false;
  for(unsigned p=0;p<2;p++)for(unsigned i=0;i<8;i++){
   uint32_t v=0;if(!rd(Dp160ClockConnection::offsets[i]+p*0x100u,v))return false;
   v&=Dp160ClockConnection::masks[i];
   if(capture)timing[p*8+i]=v;else if(timing[p*8+i]!=v)return false;
  }
  return true;
 }
 bool captureBaseline(){
  if(baseline||!basic()||!hdmiLeaseReady(t.lease)||!clocks(true)||!timings(true))return false;
  baseline=true;return clocks(false)&&timings(false);
 }
 // 0 untouched,1 old cursor completely retired,2 uncertain/private cursor.
 unsigned cursorState(){
  auto&c=gDpCursor;if(!c.lock)return c.provider||c.prepared||c.active||c.failed?2u:0u;
  IOLockLock(c.lock);unsigned state=2;
  if(!c.failed&&!c.active&&c.provider==&t.framebuffer&&c.generation==t.gen&&c.lease==t.lease){
   if(!c.hw.mutation_attempted&&!c.hw.old_retired&&!c.hw.sequence)state=0;
   else if(c.hw.old_retired&&c.hw.state==3&&!c.hw.sequence&&c.source==n48cursor::LegacyHardware)state=1;
  }
  IOLockUnlock(c.lock);return state;
 }
 bool clockCancelled(){
  return gDp160ClockConnection.cancelledFor(t.producerRef,t.producerToken,t.lease,t.gen);
 }
 n48abort::Facts facts(){
  return {baseline&&t.mutationMarked&&t.pauseRequested&&basic()&&
    gDpTransport.preparationOnly(t.lease,t.gen),t.abort(),
    (t.clockPhase||gDp160ClockConnection.prepared||gDp160ClockConnection.report.mutationPossible)&&!clockCancelled(),
    gDpTransport.modes.mutation_attempted||gDpTransport.stop.started||gDpTransport.source.started||gDpTransport.pipeline.started,
    bool(t.copyReport.attempted),bool(t.copyReport.completed&&t.copyReport.fence),
    cursorState()==2,t.snapshotActive||t.movingActive||t.live};
 }
 bool owned(){
  if(!basic()||!n48abort::eligible(facts())||
     !(hdmiOpen?gHdmiLease.presentation_owner(t.lease):hdmiLeaseReady(t.lease))||
     (!hdmiOpen&&!hdmiBuffersValidate(t.lease)))return false;
  if(t.framebuffer.acquired){
   if(!(t.framebuffer.released60?t.framebuffer.releasedHealthy():t.framebuffer.healthy()))return false;
  }else if(!dpAbortProviderCapable())return false;
  return (nativeBegun?dpprod::n1c_dp_abort_owned(t.producerRef,t.producerToken,t.lease):
   dpprod::n1c_dp_pause_drained(t.producerRef,t.producerToken))&&
   dpprod::scanDpAbortObserve(t.gen,t.lease,t.privateFrame.sourceMC);
 }
 bool native_begin(uint64_t end){
  nativeBegun=dpprod::n1c_dp_abort_begin(t.producerRef,t.producerToken,t.lease,end);return nativeBegun;
 }
 bool measure(uint64_t end){
  if(!owned()||!clocks(false)||!timings(false))return false;
  uint32_t a=0,b=0,c=0,d=0;if(!rd(0x1b4d,a)||!rd(0x1c4d,b))return false;b=dpSecondaryFrames(b);   // 852 (H2)
  const auto start=now();if(start>=end||end-start<=1000000)return false;
  uint64_t last=start,current=start;unsigned polls=0;
  do{if(polls++>=1101||!owned())return false;IOSleep(1);current=now();
   if(current<last||current>=end)return false;last=current;
  }while(current-start<1000000);
  if(!rd(0x1b4d,c)||!rd(0x1c4d,d)||!clocks(false)||!timings(false)||!owned())return false;
  d=dpSecondaryFrames(d);   // 852 (H2)
  window=now()-start;mainFrames=(c-a)&0xffffffu;hdmiFrames=(d-b)&0xffffffu;
  if(!n48dpmode2::rate(mainFrames,window,60)||!n48dpmode2::rate(hdmiFrames,window,165))return false;
  stamp=::now_ns();return true;
 }
 bool cursor(uint64_t end){
  const auto state=cursorState();if(state==2)return false;
  if(t.framebuffer.acquired){
   if(!t.framebuffer.cancelInitial60(state==1,stamp,window,mainFrames,hdmiFrames,end))return false;
  }else if(state!=0||!dpAbortProviderCapable())return false;
  // Runtime stays retained and inactive; no new private image can be started.
  if(gDpCursor.lock){IOLockLock(gDpCursor.lock);gDpCursor.prepared=false;IOLockUnlock(gDpCursor.lock);}
  cursorDone=true;return true;
 }
 bool transport(){return gDpTransport.cancelVerifiedPreparation(t.lease,t.gen);}
 bool scan(){scanOpen=dpprod::scanDpAbortAdmission(t.gen,t.lease,t.privateFrame.sourceMC);return scanOpen;}
 bool hdmi(){
  if(!scanOpen||!hdmiBuffersValidate(t.lease))return false;
  hdmiOpen=gHdmiLease.open_present(t.lease);if(hdmiOpen)dpltHdmiTouch();return hdmiOpen;
 }
 bool provider(){return cursorDone&&(!t.framebuffer.acquired||t.framebuffer.releaseAfter60());}
 bool producer(uint64_t end){
  return now()<end&&scanOpen&&hdmiOpen&&cursorDone&&
   (!t.framebuffer.acquired||t.framebuffer.releasedHealthy())&&
   dpprod::n1c_dp_abort_resume(t.producerRef,t.producerToken,t.lease);
 }
 void retain(){
  retained=true;if(t.leaseTaken)(void)gHdmiLease.close_present(t.lease);
  dpprod::scanDpHoldFault(t.gen);t.framebuffer.quarantine();
  if(t.begun)(void)gDpTransport.fail();
  n48dp_msg q=t.producerToken,out{};q.fault=N48DP_F_GPU_UNKNOWN;
  (void)dpprod::n1c_dp_pause_control(t.producerRef,N48DP_FAULT,&q,&out,nullptr);
 }
 bool run(){
  if(ran)return false;ran=true;n48abort::Recovery<DpPreparationAbort> recovery(*this);
  const bool ok=recovery.run();report=recovery.report();
  N48LOG("DP160 preparation cancellation: phase %u first %u attempted %u resumed %u; original trial failure retained",
   (unsigned)report.phase,(unsigned)report.first,report.attempted,report.desktopResumed);
  return ok;
 }
};
}
