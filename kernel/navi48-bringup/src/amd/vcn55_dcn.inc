// VCN55-BEGIN
// Included after the retained display globals, in n48dcn. No mailbox, writes,
// provider callbacks or new boot work. The old HDMI-named gate is the MAIN
// DP160/DAL transaction's owner in all layouts (see scanDpPairActivate).
// Pipe 1 has an additional, real mutation lease; one-display has none.
static n48vcn55::Layout gV55Layout=n48vcn55::Unknown;
static uint32_t gV55MutationToken=0,gV55ScanGeneration=0,gV55ScanSession=0,gV55Dto1=0;
static uint64_t gV55BufA=0,gV55BufB=0,gV55PresentationEpoch=0,gV55PresentationRequest=0;
static uint64_t gV55SlotMc[3]={},gV55SlotBytes[3]={};
static bool gV55SlotUsed[3]={};
// v5: why vcn55Pipe1Parked() is false (0 = parked): 1 not one-display, 2 no pipe-1 DP layout, 4 link live, 8 dp2 not up,
// 0x10 rate not mode 4, 0x20 HDMI row, 0x40 scan acquired, 0x80 restoring / wantRestore, 0x100 pipe-1 watchdog alive,
// 0x200 rate change / resize / live sequence running.
static uint32_t gV55CaptureStep=0;   // v5: which check of vcn55Capture refused last (0 = none)
uint32_t vcn55ParkedBits(){
 const auto&x=gSX[1];uint32_t b=0;
 if(!dpOneDisplay())b|=1u;if(!dpSecondPipe1())b|=2u;
 if(__atomic_load_n(&dp2e::gLinkLive,__ATOMIC_ACQUIRE))b|=4u;if(!__atomic_load_n(&dp2e::gUp,__ATOMIC_ACQUIRE))b|=8u;
 if(__atomic_load_n(&dp2e::gRateMode,__ATOMIC_ACQUIRE)==0u)b|=0x10u;   /* 0.0.998: any verified mode (was: mode 4 only) */if(__atomic_load_n(&dp2e::gHdmiLive,__ATOMIC_ACQUIRE))b|=0x20u;
 if(__atomic_load_n(&x.acquired,__ATOMIC_ACQUIRE))b|=0x40u;
 if(__atomic_load_n(&x.restoring,__ATOMIC_ACQUIRE)||__atomic_load_n(&x.wantRestore,__ATOMIC_ACQUIRE))b|=0x80u;
 if(__atomic_load_n(&x.watchdogAlive,__ATOMIC_ACQUIRE))b|=0x100u;
 if(__atomic_load_n(&gDp2RateBusy,__ATOMIC_ACQUIRE)||__atomic_load_n(&gDp2Resizing,__ATOMIC_ACQUIRE)||
    (__atomic_load_n(&dp2e::gLiveSeq,__ATOMIC_ACQUIRE)&1u))b|=0x200u;
 return b;
}
// v5: the second display's state is one the bracket can be captured in (or there is no pipe-1 slot): live and presented by
// macOS, or parked. Between the two (link gone, macOS not yet done with the scan) a capture would be refused: the service
// call that follows a display change waits for this (vcn_service_runtime.inc yieldWait), at most 8 s after the release.
bool vcn55Pipe1Settled(){
 if(!dpSecondPipe1())return true;
 const uint32_t b=vcn55ParkedBits();
 if(!b)return true;
 // v6: no op, no HDMI row, dp2 up at mode 4; then presented by macOS (live or link down: the live checks) or parked.
 if(b&(0x200u|0x80u|0x20u|0x10u|0x8u|0x2u|0x1u))return false;
 if(b&0x40u)return true;
 return !(b&0x100u)&&!(b&4u);
}
bool vcn55Pipe1Retained(){return __atomic_load_n(&gV55SecondaryToken,__ATOMIC_ACQUIRE)!=0;}
uint32_t vcn55Layout(){return uint32_t(gV55Layout);}
// VCN55 PARKED (yield v4, 18 Nov 2026): the second DP display was unplugged (DP2 unlink) or never plugged (idle slot), and pipe 1
// keeps scanning mode 4 (2080x1136, the same DTO / DPPCLK / DET 0x303) with no link: the clock state of Pipe1Dp165 exactly, minus
// its presentation (macOS released gSX[1]). The bracket then runs the Pipe1Dp165 proofs for the clocks and registers and replaces
// the presentation-metadata checks with this predicate. Any op in progress, a live link, an acquired / restoring secondary scan or
// a still running pipe-1 watchdog = not parked (refused as before).
static bool gV55Parked=false;
// 0.0.998: what pipe 1 scans, recorded by vcn55Capture and held through the bracket instead of the 165 Hz constants: the DP DTO
// phase (= the mode's pixel clock in Hz, as the dp2 engine programs it), OTG1's VSTARTUP and the refresh rate for the frame count.
static uint32_t gV55P1Phase=389880000u,gV55P1Vstartup=55u,gV55P1Hz=165u;
uint32_t vcn55Pipe1Hz(){return gV55P1Hz;}
// v6 (972 card test): after an unplug macOS keeps the scan of the offline display (gSX[1] acquired, its watchdog alive) for
// 10 s and more, so "parked" is not reached in time. LINK DOWN = the dp2 engine owns pipe 1 at mode 4 with no link and no HDMI
// row, no op running, while macOS still presents on it: the Pipe1Dp165 LIVE checks (presentation metadata, buffers, slots,
// plane registers, mutation lease) apply in full; only the live-link requirement is replaced by this predicate.
static bool gV55LinkDown=false;
static bool vcn55Pipe1LinkDown(){
 return dpOneDisplay()&&dpSecondPipe1()&&!__atomic_load_n(&dp2e::gLinkLive,__ATOMIC_ACQUIRE)&&
  __atomic_load_n(&dp2e::gUp,__ATOMIC_ACQUIRE)&&__atomic_load_n(&dp2e::gRateMode,__ATOMIC_ACQUIRE)!=0u&&
  !__atomic_load_n(&dp2e::gHdmiLive,__ATOMIC_ACQUIRE)&&
  !__atomic_load_n(&gDp2RateBusy,__ATOMIC_ACQUIRE)&&!__atomic_load_n(&gDp2Resizing,__ATOMIC_ACQUIRE)&&
  !(__atomic_load_n(&dp2e::gLiveSeq,__ATOMIC_ACQUIRE)&1u);
}
static bool vcn55Pipe1Parked(){
 const auto&x=gSX[1];
 // v4.1 (hot-plug review): the dp2 engine owns pipe 1 at mode 4 (gUp, gRateMode 4) and no HDMI row drives the slot (an HDMI up
 // leaves gLinkLive 0 and may leave the DP DTO words at their mode-4 values while a monitor is lit over PLL3).
 return dpOneDisplay()&&dpSecondPipe1()&&!__atomic_load_n(&dp2e::gLinkLive,__ATOMIC_ACQUIRE)&&
  __atomic_load_n(&dp2e::gUp,__ATOMIC_ACQUIRE)&&__atomic_load_n(&dp2e::gRateMode,__ATOMIC_ACQUIRE)!=0u&&
  !__atomic_load_n(&dp2e::gHdmiLive,__ATOMIC_ACQUIRE)&&
  !__atomic_load_n(&x.acquired,__ATOMIC_ACQUIRE)&&!__atomic_load_n(&x.restoring,__ATOMIC_ACQUIRE)&&
  !__atomic_load_n(&x.wantRestore,__ATOMIC_ACQUIRE)&&!__atomic_load_n(&x.watchdogAlive,__ATOMIC_ACQUIRE)&&
  !__atomic_load_n(&gDp2RateBusy,__ATOMIC_ACQUIRE)&&!__atomic_load_n(&gDp2Resizing,__ATOMIC_ACQUIRE)&&
  !(__atomic_load_n(&dp2e::gLiveSeq,__ATOMIC_ACQUIRE)&1u);
}
static bool vcn55Raster(unsigned pipe,uint32_t&h,uint32_t&v){
 const uint32_t base=gDcn.seg[2]+pipe*0x80u;
 const auto c=dcn_rreg(&gDcn,base+0x1b43u);
 const auto ht=dcn_rreg(&gDcn,base+0x1b2au),vt=dcn_rreg(&gDcn,base+0x1b2fu);
 if(c==UINT32_MAX||ht==UINT32_MAX||vt==UINT32_MAX)return false;
 h=(c&1u)?(ht&0x7fffu)+1u:0u;v=(c&1u)?(vt&0x7fffu)+1u:0u;return true;
}
static n48vcn55::Layout vcn55CurrentLayout(){
 uint32_t h1=0,v1=0,h2=0,v2=0;
 if(!gDcn.dev||!gDcn.armed||!vcn55Raster(1,h1,v1)||!vcn55Raster(2,h2,v2))return n48vcn55::Unknown;
 // 0.0.998: the pixel clock of the mode the dp2 engine is scanning with these totals (0 = no verified mode / unknown raster)
 const uint32_t mode1=__atomic_load_n(&dp2e::gRateMode,__ATOMIC_ACQUIRE);
 const uint64_t pix1=(h1&&v1&&mode1)?n48dp2r::pix_hz_for_raster(dp2e::gModes,mode1,h1,v1):0ull;
 return n48vcn55::layout(dpOneDisplay(),dpSecondPipe1(),h1,v1,h2,v2,pix1);
}
static bool vcn55MainOwner(uint32_t token){
 const auto&c=gDp160ClockConnection;auto&t=gDp160Trial;
 // The operation exclusion is held BEFORE any of this state is read. These
 // same facts are checked on every send, including emergency down.
 return token&&gDpLtBusy&&!modeTrialBusy()&&!gMtHoldAlive&&!gMtWdAlive&&!n48mt::ld(gMt.launching)&&
  gTrialGate.phase()!=1u&&!gDp160ForwardOwner&&gDp160Operation==2u&&
  gDp160Cached.op==6u&&!gDp160Cached.rc&&gDp160Cached.result==uint32_t(n48dp160::Result::Live)&&
  t.live&&t.movingActive&&t.leaseTaken&&!t.abort()&&vcnPairLive()&&   // 0.1.129 (was gDpLiveHz==160)
  gDp160ReturnOperation!=1u&&gDp160ReturnHardwareOperation!=1u&&
  c.prepared&&!c.failed&&!c.returning&&!c.desktopScanOpen&&!c.desktopHdmiOpen&&!c.desktopProviderOpen&&
  c.report.state==n48shared::State::Held&&c.report.first==n48shared::Fault::None&&
  c.lease.token==token&&t.lease==token&&c.lease.generation&&c.lease.generation==t.gen&&c.lease.epoch&&
  gScan.gen==c.lease.generation&&gScan.dpHold.generation==c.lease.generation&&gScan.dpLeaseToken==token&&
  !__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&gScan.dpHold.held&&gScan.dpPair.live&&gScan.dpPrivateTable&&
  gHdmiLease.presentation_owner(token)&&amdgpu::dal_hdmi_owned(token);
}
static bool vcn55PresentationIdentity(){
 const auto&c=gDp160ClockConnection;auto&t=gDp160Trial;
 return c.session.id&&c.session.id==amdgpu::vcn55ScanOwner()&&c.session.id==t.producerRef.id&&
  c.session.slot==t.producerRef.slot&&c.producer.session==c.session.id&&
  c.producer.generation==c.lease.generation&&c.producer.epoch&&c.producer.request&&
  n48dp_token(&c.producer,&t.producerToken)&&!c.producer.fault&&
  c.fb==&t.framebuffer&&t.framebuffer.acquired&&!t.framebuffer.released60&&
  amdgpu::vcn55PresentationOwner(c.session,c.producer);
}
static bool vcn55Pipe1Metadata(){
 const auto&x=gSX[1];const auto&p=gD2Pl[0];
 if(!vcn55Pipe1Retained()||!gV55Pipe1Mutators.ready(gV55MutationToken)||
    gV55MutationToken!=__atomic_load_n(&gV55SecondaryToken,__ATOMIC_ACQUIRE)||
    !vcn55PresentationIdentity()||amdgpu::vcn55ScanOwner()!=gV55ScanSession||
    !x.acquired||x.revoked||x.restoring||x.gen!=gV55ScanGeneration||x.descInst!=1u||
    x.bufA!=gV55BufA||x.bufB!=gV55BufB||x.width!=1920u||x.height!=1080u||x.pitchPx!=1920u||
    p.stage!=N48D2_PL_HELD||p.mc[0]!=gV55BufA||p.mc[1]!=gV55BufB||!amdgpu::n1c_d2_pinned(1))return false;
 for(unsigned i=0;i<3;++i)if(bool(x.tbl.s[i].used)!=gV55SlotUsed[i]||
    x.tbl.s[i].mc!=gV55SlotMc[i]||x.tbl.s[i].bytes!=gV55SlotBytes[i])return false;
 return true;
}
static bool vcn55VariantOwned(uint32_t t){
 if(!n48vcn50::mode2()||!n48vcn55::qualified(gV55Layout)||!vcn55MainOwner(t))return false;
 if(gV55Layout!=n48vcn55::Hdmi165&&(gDp160ClockConnection.producer.epoch!=gV55PresentationEpoch||
    gDp160ClockConnection.producer.request!=gV55PresentationRequest))return false;
 switch(gV55Layout){
 case n48vcn55::Hdmi165:
  // Keep BOTH original HDMI checks, with no alternate authority for HDMI.
  return !dpOneDisplay()&&!dpSecondPipe1()&&gHdmiLease.presentation_owner(t)&&amdgpu::dal_hdmi_owned(t);
 case n48vcn55::Pipe1Dp165:
  if(gV55Parked)return vcn55Pipe1Parked()&&!dp2e::gBusy&&vcn55Pipe1Retained()&&gV55Pipe1Mutators.ready(gV55MutationToken)&&
   gV55MutationToken==__atomic_load_n(&gV55SecondaryToken,__ATOMIC_ACQUIRE)&&vcn55PresentationIdentity();   // v4
  return dpOneDisplay()&&dpSecondPipe1()&&vcn55Pipe1Metadata()&&!dp2e::gBusy&&
   !gDp2RateBusy&&!gDp2Resizing&&!(dp2e::gLiveSeq&1u)&&dp2e::gUp&&(dp2e::gLinkLive||(gV55LinkDown&&vcn55Pipe1LinkDown()))&&dp2e::gRateMode!=0u;   // v6; 0.0.998: any verified mode
 case n48vcn55::OneDisplay:
  return dpOneDisplay()&&!dpSecondPipe1()&&!gV55MutationToken&&!vcn55Pipe1Retained()&&
   !dp2e::gUp&&!gSX[1].acquired&&!gSX[2].acquired&&vcn55PresentationIdentity();
 default:return false;
 }
}
bool vcn55RegistersHeld(uint32_t reference){
// VCN60-BEGIN
 if(amdgpu::vcn60Active()&&n48vcn50::window()&&gV55Layout==n48vcn55::Pipe1Dp165){n48vcn60::Failure f{};const bool ok=vcn60RegistersHeld(reference,f);
  if(!ok)amdgpu::vcn60Defer(f.id,f.raw);return ok;}
// VCN60-END
 if(vcn55CurrentLayout()!=gV55Layout)return false;
 if(gV55Layout==n48vcn55::Hdmi165)return true; // original HDMI clock/scan rules remain in force
 if(!n48vcn55::qualified(gV55Layout))return false;
 // Retained physical DET allocations: 7+7 on the main, 3 on DP1 or none.
 const auto b=gDcn.seg[2];
 // 0.1.129: the main's OTG totals and VSTARTUP of the LIVE pair rate (dcn41_dp160/144/120_modeset_profile.h: 0xf5f/0x8b5/0x45,
 // 0xf9f/0x8ab/0x3b, 0xf9f/0x8ee/0x7e). The DET words below are the same in all three profiles. Used before AND inside the window.
 const uint32_t live=__atomic_load_n(&gDpLiveHz,__ATOMIC_ACQUIRE);
 const uint32_t eh=live==160u?3935u:(live==144u||live==120u)?3999u:0u,ev=live==160u?2229u:live==144u?2219u:live==120u?2286u:0u,
                es=live==160u?69u:live==144u?59u:live==120u?126u:0u;
 if(!eh||(live!=160u&&!(vcnRatesMask()&2u)))return false;
 if((dcn_rreg(&gDcn,b+0x1b2au)&0x7fffu)!=eh||
    (dcn_rreg(&gDcn,b+0x1b2fu)&0x7fffu)!=ev||
    (dcn_rreg(&gDcn,b+0x1b85u)&0x3ffu)!=es)return false;
 if((dcn_rreg(&gDcn,b+0x4bbu)&0x1f1fu)!=0x707u||
    (dcn_rreg(&gDcn,b+0x4beu)&0x1f1fu)!=0x707u||
    (dcn_rreg(&gDcn,b+0x4bdu)&0x1f00u)!=0u)return false;
 if(gV55Layout==n48vcn55::OneDisplay)return (dcn_rreg(&gDcn,b+0x4bcu)&0x1f00u)==0u;
 if(gV55Parked){   // v4: the clocks of pipe 1 exactly as live; no plane / presentation (nothing is shown on it)
  const auto a=gDcn.seg[1];
  return vcn55Pipe1Parked()&&n48vcn55::pipe1Dto(gV55Dto1,reference)&&dcn_rreg(&gDcn,a+0x9au)==gV55Dto1&&
   (dcn_rreg(&gDcn,b+0x4bcu)&0x1f1fu)==0x303u&&dcn_rreg(&gDcn,a+0x85u)==gV55P1Phase&&dcn_rreg(&gDcn,a+0x86u)==720000000u&&
   (dcn_rreg(&gDcn,b+0x1c05u)&0x3ffu)==gV55P1Vstartup;
 }
 const auto*d=sx_desc(1);if(!d)return false;
 // Live presents may move the addresses, but never the retained plane format,
 // viewport, pitch, VMID or scan mode. This read path takes no leaf lock.
 if(dcn_rreg(&gDcn,d->regViewDim)!=0x04380780u||dcn_rreg(&gDcn,d->regViewStart)!=0u||
    (dcn_rreg(&gDcn,d->regPitch)&0xffffu)!=1919u||
    (dcn_rreg(&gDcn,d->regSurfConfig)&0x7fu)!=8u||(dcn_rreg(&gDcn,d->regTiling)&0x1fu)!=0u||
    (dcn_rreg(&gDcn,d->regVmid)&0xfu)!=0u||(dcn_rreg(&gDcn,d->regSurfControl)&3u)!=0u||
    (dcn_rreg(&gDcn,d->regFlipControl)&2u)!=0u)return false;
 const auto a=gDcn.seg[1];
 return vcn55Pipe1Metadata()&&n48vcn55::pipe1Dto(gV55Dto1,reference)&&
  dcn_rreg(&gDcn,a+0x9au)==gV55Dto1&&
  (dcn_rreg(&gDcn,b+0x4bcu)&0x1f1fu)==0x303u&&
  dcn_rreg(&gDcn,a+0x85u)==gV55P1Phase&&dcn_rreg(&gDcn,a+0x86u)==720000000u&&
  (dcn_rreg(&gDcn,b+0x1c05u)&0x3ffu)==gV55P1Vstartup;
}
static void vcn55Drop(){
 __atomic_store_n(&gV55SecondaryToken,0u,__ATOMIC_RELEASE);
 if(gV55MutationToken)(void)gV55Pipe1Mutators.cancel_before_mutation(gV55MutationToken);
 gV55MutationToken=0;gV55Layout=n48vcn55::Unknown;gV55Parked=false;gV55LinkDown=false;   // v4 / v6
}
static bool vcn55Capture(uint32_t token){
 __atomic_store_n(&gV55CaptureStep,0u,__ATOMIC_RELEASE);   // v5
 gV55Layout=vcn55CurrentLayout();
 if(!n48vcn55::qualified(gV55Layout)||!vcn55MainOwner(token)){__atomic_store_n(&gV55CaptureStep,1u,__ATOMIC_RELEASE);return false;}
 if(gV55Layout==n48vcn55::Hdmi165)return true;
 if(!vcn55PresentationIdentity()){__atomic_store_n(&gV55CaptureStep,2u,__ATOMIC_RELEASE);return false;}
 gV55PresentationEpoch=gDp160ClockConnection.producer.epoch;gV55PresentationRequest=gDp160ClockConnection.producer.request;
 if(gV55Layout==n48vcn55::Pipe1Dp165){
  gV55Parked=false;gV55LinkDown=false;
  if(!gSXLock[1]||dp2e::gBusy||gDp2RateBusy||gDp2Resizing||(dp2e::gLiveSeq&1u)){__atomic_store_n(&gV55CaptureStep,3u,__ATOMIC_RELEASE);return false;}
  const bool parked=vcn55Pipe1Parked();   // v4
  const bool linkDown=!parked&&vcn55Pipe1LinkDown();   // v6
  if(!parked&&!linkDown&&(!dp2e::gUp||!dp2e::gLinkLive||dp2e::gRateMode==0u)){__atomic_store_n(&gV55CaptureStep,4u,__ATOMIC_RELEASE);return false;}
  gV55MutationToken=gV55Pipe1Mutators.begin();if(!gV55MutationToken){__atomic_store_n(&gV55CaptureStep,5u,__ATOMIC_RELEASE);return false;}
  // Nonblocking admission: an in-progress register/return/restore refuses.
  // The operation can be tried later; no sleep or borrowed scan lock.
  if(!gV55Pipe1Mutators.ready(gV55MutationToken)){__atomic_store_n(&gV55CaptureStep,6u,__ATOMIC_RELEASE);return false;}
  IOLockLock(gSXLock[1]);const auto&x=gSX[1];
  bool settled;
  if(parked){   // v4: no presentation to record; the scan stays released for the whole bracket (the lease gates its mutators)
   settled=!x.acquired&&!x.restoring&&!x.wantRestore&&!x.watchdogAlive;
   gV55ScanGeneration=0;gV55ScanSession=0;gV55BufA=0;gV55BufB=0;
   for(unsigned i=0;i<3;++i){gV55SlotMc[i]=0;gV55SlotBytes[i]=0;gV55SlotUsed[i]=false;}
  }else{
  settled=x.acquired&&!x.revoked&&!x.restoring&&!x.wantRestore&&!x.restoreFailed&&x.gen;
  gV55ScanGeneration=x.gen;gV55ScanSession=amdgpu::vcn55ScanOwner();gV55BufA=x.bufA;gV55BufB=x.bufB;
  for(unsigned i=0;i<3;++i){gV55SlotMc[i]=x.tbl.s[i].mc;gV55SlotBytes[i]=x.tbl.s[i].bytes;gV55SlotUsed[i]=x.tbl.s[i].used;}
  }
  gV55Dto1=dcn_rreg(&gDcn,gDcn.seg[1]+0x9au);
  // 0.0.998: pipe 1's own clock facts, and that they are the dp2 engine's mode (step 8): the DTO phase must be that mode's pixel
  // clock, at most the proven one; the proven raster keeps its exact proven values.
  bool modeOk=false;
  {uint32_t h=0,v=0;const bool r=vcn55Raster(1,h,v);
   const uint64_t pix=r&&h&&v?n48dp2r::pix_hz_for_raster(dp2e::gModes,dp2e::gRateMode,h,v):0ull;
   const uint32_t phase=dcn_rreg(&gDcn,gDcn.seg[1]+0x85u),vs=dcn_rreg(&gDcn,gDcn.seg[2]+0x1c05u);
   modeOk=pix&&pix<=n48vcn55::kPipe1ProvenHz&&phase==uint32_t(pix)&&vs!=UINT32_MAX&&
    (!(h==2080u&&v==1136u)||(phase==389880000u&&(vs&0x3ffu)==55u));
   if(modeOk){gV55P1Phase=phase;gV55P1Vstartup=vs&0x3ffu;gV55P1Hz=uint32_t((pix+uint64_t(h)*v/2u)/(uint64_t(h)*v));}}
  IOLockUnlock(gSXLock[1]);if(!settled){__atomic_store_n(&gV55CaptureStep,7u,__ATOMIC_RELEASE);return false;}
  if(!modeOk){__atomic_store_n(&gV55CaptureStep,8u,__ATOMIC_RELEASE);return false;}   // 0.0.998: pipe 1 does not scan a mode the dp2 engine vouches for
  gV55Parked=parked;gV55LinkDown=linkDown;   // v6
  __atomic_store_n(&gV55SecondaryToken,gV55MutationToken,__ATOMIC_RELEASE);
  if(linkDown)N48LOG("vcn55: second display unplugged, macOS still presents on pipe 1: the bracket takes the link-down Pipe1Dp165 variant (live checks, no link)");
  if(parked)N48LOG("vcn55: pipe 1 parked (second display offline, its mode kept): the bracket takes the parked Pipe1Dp165 variant");
  {static uint32_t said=0;if(said!=gV55P1Phase){said=gV55P1Phase;N48LOG("vcn55: pipe 1 scans %u Hz pixel clock, %u Hz refresh (VSTARTUP %u): held through the bracket",gV55P1Phase,gV55P1Hz,gV55P1Vstartup);}}
 }
 const uint32_t raw=dcn_rreg(&gDcn,n48dal::kRegDfs1);
 const bool owned=vcn55VariantOwned(token),did=raw==24u||raw==25u,held=owned&&did&&vcn55RegistersHeld(n48dal::did_khz(4500000u,raw));
 if(!held)__atomic_store_n(&gV55CaptureStep,!owned?100u:!did?101u:102u,__ATOMIC_RELEASE);   // v5
 return held;
}
// VCN55-END
