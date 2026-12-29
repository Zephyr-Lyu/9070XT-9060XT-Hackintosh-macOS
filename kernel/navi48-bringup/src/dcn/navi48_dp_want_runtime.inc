// roadmap-4k160 834 (A1b): the link follows the mode macOS selected (rules: ../Navi48DpWant.h). Included inside n48dcn, after
// navi48_dp160_trial.inc.
//
// One deferred kernel call (thread_call, re-armed by itself) asks RDNA4FB twice a second which rate is wanted and compares it
// with the transition engine's cached report. A difference it may act on starts exactly what the tools start:
// dp160Trial(7) = return to 60, dp160Trial(6) after a completed return = another round. Nothing else is new: the engines keep
// every admission, readiness check and "not ready, nothing changed" refusal they have; a refusal is repeated at most
// n48dpwant::MaxNotReady times, a failed transition ends this path for the boot.
// It is armed by the first successful op 6 of a boot (dpWantArm); before that there is nothing to reconcile, and after a
// successful op 6 the kext cannot be stopped any more (the display transaction's buffers stay), so the call is never torn down
// under a live owner. With RDNA4FB's two-mode list off (the default) the answer is "not active" and the call only idles.
#include "../Navi48DpCoord.h"
namespace {
static thread_call_t gDpWantCall=nullptr;
static uint32_t gDpWantArmed=0,gDpWantClosing=0,gDpWantLogged=0,gDpWantQueryMisses=0;
static uint32_t gDpWantS3Hold=0;   // (S3 resume) the system sleeps or resumes: no look at RDNA4FB, the link or the HDR registers
// S3 secondary DP only. The main tick waits for the completed live round, never
// for a requested rate, and cannot consume retries while that round runs.
static uint64_t gWakePairDeadlineNs=0;
static uint64_t gDpCoordSerial=0,gDpCoordHeldToken=0;
static IOService*gDpCoordHeldFb=nullptr;
static n48dpwant::Reconciler gDpWant;
static void dpWantScheduleMs(uint32_t delayMs){
 if(!delayMs||!__atomic_load_n(&gDpWantArmed,__ATOMIC_ACQUIRE)||
    __atomic_load_n(&gDpWantClosing,__ATOMIC_ACQUIRE)||
    __atomic_load_n(&gDpWantS3Hold,__ATOMIC_ACQUIRE)||!gDpWantCall)return;
 uint64_t deadline=0;clock_interval_to_deadline(delayMs,kMillisecondScale,&deadline);
 thread_call_enter_delayed(gDpWantCall,deadline);
}
// roadmap-4k160 851 (N3, "the rates come from the driver at boot"): until now the first transition of a boot (D2 = the DAL
// display firmware through the PSP, D3 = its start, op 6 = the 4K160 round) was started by the userland service com.navi48.dp160,
// after the HDMI165 service's verification, a user login and a settle time. With dpWantBootArm() the driver starts the SAME three
// calls itself, from this deferred call, as soon as (a) macOS has selected a high rate for the DisplayPort monitor (RDNA4FB's
// answer, the mode macOS restored at WindowServer's start), (b) that selection is at least n48dpwant::SettleNs old and (c) the
// engine's own read-only plan (dp120LinkTest op 1: what `preflight plan` prints) shows the untouched, ready boot state on
// kBootGoodTicks consecutive looks: exactly the rows the service required (valid_boot60 in auto160/src/worker.py).
// The first transition is ONE attempt per boot in the engine (no "not ready" answer exists for it), so nothing is started before
// the plan is good; a plan that never becomes good ends this path after kBootMaxTicks looks with nothing changed.
// Navi48,BootRates on the driver: "armed" | "idle: ..." | "waiting: ..." | "running: ..." | "live160: ..." | "failed: ..." |
// "unsupported: ...". The desktop service waits for the first three to pass before it measures the presentation.
static uint32_t gDpBootArmed=0,gDpBootDone=0,gDpBootGood=0,gDpBootTicks=0,gDpBootState=0;
constexpr uint32_t kBootGoodTicks=4u;      // 2 s of consecutive good plans (the tick is 500 ms while RDNA4FB answers)
// (login screen) the round starts after 2 good looks (1 s) and the HDR packet / 10-bit frames come back 300 ms after it went
// live instead of the 5 s suspension hold, so the login screen reaches 160 Hz + HDR + 10-bit while it is still up. Boot-arg
// navi48-loginfast=0 = the 0.1.140 timing (4 looks, 5 s hold).
constexpr uint32_t kBootGoodTicksFast=2u;
constexpr uint64_t kBootHdrBackNs=300000000ull;
static bool dpLoginFast(){
 static uint32_t cached=0;   // 0 unread, 1 on, 2 off
 if(!cached){uint32_t v=1;cached=(PE_parse_boot_argn("navi48-loginfast",&v,sizeof(v))&&v==0u)?2u:1u;
  N48LOG("boot rates: login timing %s (boot-arg navi48-loginfast%s)",cached==1u?"fast (2 looks, HDR back as soon as the rate is live)":"0.1.140 (4 looks, 5 s HDR hold)",cached==1u?" absent":"=0");}
 return cached==1u;
}
constexpr uint32_t kBootMaxTicks=360u;     // 3 minutes of looks, then this boot stays as it is
static void dpBootNote(uint32_t state,const char*text){
// DP51-BEGIN
 char variantText[384];
 snprintf(variantText,sizeof(variantText),"%s; variant=%s",text,dp51Variant());
 text=variantText;
// DP51-END
 if(state==gDpBootState&&state!=2u&&state!=3u&&state!=4u)return;   // idle / waiting: said once
 gDpBootState=state;
 if(gDcn.owner)gDcn.owner->setProperty("Navi48,BootRates",text);
 N48LOG("boot rates: %s",text);
}
static bool dpBootPlanGood(Navi48Dp120Report*p){
 *p=Navi48Dp120Report{};
 if(dp120LinkTest(1u,0,p)!=0u)return false;
 if(!dpClockOwnersOk(nullptr))return false;   // 861: an enabled pipe the clock plan does not own: never start (the plan stays "not ready")
 const uint32_t wantH=dp4kActive()?(dp4kBootHtotal()-1u):3999u;
 const uint32_t wantV=dp4kActive()?(dp4kBootVtotal()-1u):2221u;
 const bool linkOk=dp4kActive()?(p->profileKhz==540000u||p->profileKhz==810000u):(p->profileKhz==540000u);
 return p->rc==0u&&p->pre==0u&&p->ran==0u&&p->displayWritten==0u&&p->clockAttempted==0u&&p->touched==0u&&
  p->otg0H==wantH&&p->otg0V==wantV&&p->dig1==1u&&linkOk&&
  p->hdmiMode==4u&&p->otg2H==2079u&&p->otg2V==1135u;
}
static volatile uint32_t gDpBootRound=0;   // the boot's own round runs (d29: its frozen picture is not an HDR frame)
static void dpBootRun(uint32_t wantedMilliHz,uint32_t targetHz=160u){
 char text[160];
 snprintf(text,sizeof(text),"running: macOS wants %u mHz; firmware (D2), its start (D3), the %u Hz round (op 6)",wantedMilliHz,targetHz);
 dpBootNote(2u,text);
 const uint64_t t0=::now_ns();
 // 859: the native boot's DisplayPort layout already loaded and started the DAL firmware (for the second link): nothing to do then.
 const bool dalAlready=dmubMode()==n48dmubmode::Dal;
 Navi48DmubPspReport d2{};
 if(!dalAlready&&(!navi48_dmub_psp_load(1u,NAVI48_DMUB_PSP_LOAD_MAGIC,&d2)||d2.rc!=0u)){
  snprintf(text,sizeof(text),"failed: D2 rc %u stage %u (the link stays at 60 Hz; the round was not started)",d2.rc,d2.stage);dpBootNote(4u,text);return;}
 Navi48DmubBootReport d3{};
 if(!dalAlready&&(!navi48_dmub_boot(1u,NAVI48_DMUB_BOOT_MAGIC,&d3)||d3.rc!=0u)){
  snprintf(text,sizeof(text),"failed: D3 rc %u stage %u (the firmware was replaced but did not start; the round was not started)",d3.rc,d3.stage);dpBootNote(4u,text);return;}
 Navi48Dp160TrialReport out{};
 __atomic_store_n(&gDpBootRound,1u,__ATOMIC_RELEASE);
 const uint32_t bad=dp160TrialRate(6u,NAVI48_DP160_LIVE_MAGIC,targetHz,&out);
 __atomic_store_n(&gDpBootRound,0u,__ATOMIC_RELEASE);
 const bool live=!bad&&out.rc==0u&&out.result==static_cast<uint32_t>(n48dp160::Result::Live)&&out.phase==static_cast<uint32_t>(n48dp160::Phase::Live);
 const unsigned long long ms=(unsigned long long)((::now_ns()-t0)/1000000ull);
 if(live&&dpSecondPipe1())snprintf(text,sizeof(text),"live160: the round went live in %llu ms (%u frames measured; second display on DisplayPort)",ms,out.mainFrames);
 else if(live&&dpOneDisplay())snprintf(text,sizeof(text),"live160: the round went live in %llu ms (%u frames measured; one display)",ms,out.mainFrames);
 else if(live)snprintf(text,sizeof(text),"live160: the round went live in %llu ms (%u / %u frames measured)",ms,out.mainFrames,out.hdmiFrames);
 else snprintf(text,sizeof(text),"failed: op 6 rc %u result %u phase %u first %u after %llu ms",bad?99u:out.rc,out.result,out.phase,out.firstPhase,ms);
 dpBootNote(live?3u:4u,text);
 if(live&&dpLoginFast()){   // The link is stable now; the 5 s suspension hold only guarded a tool right after an operation
  const uint64_t back=::now_ns()+kBootHdrBackNs;
  if(__atomic_load_n(&gHdrHoldUntil,__ATOMIC_ACQUIRE)>back-kBootHdrBackNs)__atomic_store_n(&gHdrHoldUntil,back-kBootHdrBackNs,__ATOMIC_RELEASE);   // 0.1.190: the main packet in this same tick (HDR frames are on the screen again)
  if(dp2EngineTarget()&&__atomic_load_n(&gVrrP[1].holdUntilNs,__ATOMIC_SEQ_CST)>back)__atomic_store_n(&gVrrP[1].holdUntilNs,back,__ATOMIC_SEQ_CST);}   // the round moved the second display's link
 if(dp2EngineTarget())dp2HdrKick();   // d29: HDR frames of the login screen: black until the packet is on, and that soon
}
// One look per tick while the link is still in its boot state. Returns the tick delay it wants (0 = no opinion).
static void dpBootTick(const n48dpwant::Want&w,n48dpwant::Link link){
 if(!__atomic_load_n(&gDpBootArmed,__ATOMIC_ACQUIRE)||gDpBootDone)return;
 if(link!=n48dpwant::Link::Boot60){gDpBootDone=1;return;}        // something else already moved the link (the service, a tool)
 const bool high=w.milliHz==160000u||w.milliHz==120000u||w.milliHz==144000u;
 if(!high){gDpBootGood=0;dpBootNote(1u,"idle: macOS wants 60 Hz on the DisplayPort monitor; nothing to do");return;}
 const uint64_t now=::now_ns();
 if(now<w.changedAtNs||now-w.changedAtNs<n48dpwant::SettleNs){gDpBootGood=0;return;}
// DP51-BEGIN
 if(++gDpBootTicks>kBootMaxTicks){
  gDpBootDone=1;Navi48Dp120Report finalPlan{};
  (void)dpBootPlanGood(&finalPlan);
  dpBootNote(4u,finalPlan.pre==n48dplt::PreHdmiOwnTimingUnqualified ?
   "failed: HDMI-own-timing unqualified (live pipe-1 PSTATE precedent missing; nothing changed)" :
   "failed: the plan never showed the ready boot state (nothing was changed)");return;
 }
#if 0
// DP51-END
 if(++gDpBootTicks>kBootMaxTicks){gDpBootDone=1;dpBootNote(4u,"failed: the plan never showed the ready boot state (nothing was changed)");return;}
// DP51-BEGIN
#endif
// DP51-END
 // Boot60 has no live-rate round yet. Ask for the same ordinary
 // video shutdown as the live path, retaining all plan and power gates.
 struct BootYield {
  bool held;
  ~BootYield(){ if(held)vcnDisplayYield(false); }
 } guard{dp2EngineTarget() && n48vcnrt::powerReserved()};
 if(guard.held){
  static uint64_t retryNs=0;
  if(now<retryNs){guard.held=false;gDpBootGood=0;return;}
  vcnDisplayYield(true);
  for(unsigned i=0;i<300u && n48vcnrt::powerReserved();++i)IOSleep(10);
  if(n48vcnrt::powerReserved()){
   retryNs=::now_ns()+10000000000ull;
   gDpBootGood=0;
   dpBootNote(5u,"waiting: VCN still reserved after boot rate yield");
   return;
  }
  N48LOG("DP2 boot: video released for the initial high-rate plan");
 }
 Navi48Dp120Report p{};
 if(!dpBootPlanGood(&p)){
  gDpBootGood=0;
  char text[160];
  snprintf(text,sizeof(text),"waiting: the plan is not ready yet (rc %u pre %u; HDMI mode %u %ux%u; DisplayPort %ux%u)",p.rc,p.pre,p.hdmiMode,p.otg2H+1u,p.otg2V+1u,p.otg0H+1u,p.otg0V+1u);
// DP51-BEGIN
  if(p.pre==n48dplt::PreHdmiOwnTimingUnqualified){
   snprintf(text,sizeof(text),"waiting: %s (pre %u; nothing changed)",n48dp51::own_refusal(),p.pre);
  }
// DP51-END
  dpBootNote(5u,text);
  return;
 }
 if(++gDpBootGood<(dpLoginFast()?kBootGoodTicksFast:kBootGoodTicks)){dpBootNote(5u,"waiting: the plan is ready, settling");return;}
 gDpBootDone=1;
 dpBootRun(w.milliHz);                                              // a non-160 high rate: 160 first, then the rules below move on
}
static bool dpWantQuery(n48dpwant::Want*out){
 if(out&&dp2EngineTarget()){*out=n48e2r::want_of(dp2EngSelGet());return true;}   // option 4 (4b): the engine serves the second display
 if(!out||!gDcn.owner)return false;auto*pci=gDcn.owner->getProvider();if(!pci)return false;
 auto*it=pci->getChildIterator(gIOServicePlane);if(!it)return false;
 IOService*fb=nullptr;unsigned found=0;
 while(auto*o=it->getNextObject())if(auto*s=OSDynamicCast(IOService,o))if(s->metaCast("RDNA4FB")){
  ++found;if(!fb){fb=s;fb->retain();}}
 it->release();bool ok=false;
 if(found==1&&fb&&!fb->isInactive()&&fb->getProvider()==pci){
  const auto*sym=OSSymbol::withCString(N48_DP_WANT_FUNCTION);
  if(sym){n48dpwant::Want q{},r{};
   ok=fb->callPlatformFunction(sym,false,gDcn.owner,&q,&r,nullptr)==kIOReturnSuccess&&n48dpwant::valid(r)&&
    !fb->isInactive()&&fb->getProvider()==pci;
   if(ok)*out=r;sym->release();}
 }
 if(fb)fb->release();return ok;
}
static volatile uint32_t gDpWantRetrain=0;   // set by the hot-plug watcher (another thread), taken by the want tick
static volatile uint32_t gDpWantNoPolicy=0;           // 0.1.218: the last wake did not hold the DP policy again (1 not said yet, 2 said): no round to a high rate
static volatile uint32_t gDpWantNoSink=0;             // the want tick's own: "not started, no monitor" was logged for this episode
bool dpEngineSinkAbsent();                   // defined after the second link's watcher (navi48_dcn.cpp): a VALID read says "no sink"
bool dpWantNoSinkWaiting(){return __atomic_load_n(&gDpWantNoSink,__ATOMIC_ACQUIRE)!=0u;}
void dpWantRetrain(){__atomic_store_n(&gDpWantRetrain,1u,__ATOMIC_RELEASE);dpWantScheduleMs(20u);}
// 10 Dec 2026 (the main display's move to another connector, navi48_mainmove.inc): while a move's trace is open, the return and the round
// that follow it are written to the same NVRAM trace BEFORE each starts and after it ends, so a freeze inside one of them names it.
static void(*gDpWantTrace)(const char*)=nullptr;static volatile uint32_t gDpWantTraceOn=0;
void dpWantTraceSet(void(*fn)(const char*),bool on){gDpWantTrace=fn;__atomic_store_n(&gDpWantTraceOn,on?1u:0u,__ATOMIC_RELEASE);}
static n48dpwant::Link dpWantLink(){
 const uint32_t operation=__atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE);
 if(operation!=2u)return n48dpwant::link_of(operation,0,0,false);
 // Finished: the cached report is immutable until the next operation starts (and then `operation` reads 1 first).
 return n48dpwant::link_of(2u,gDp160Cached.op,gDp160Cached.rc,gDp160Cached.result==static_cast<uint32_t>(n48dp160::Result::Live),gDpLiveHz);
}
static n48dp4k::LinkState dp4kLinkState(){
 const uint32_t op=__atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE);
 if(op==0u)return n48dp4k::LinkState::Boot60;
 if(op==1u)return n48dp4k::LinkState::Busy;
 if(op!=2u)return n48dp4k::LinkState::Lost;
 const bool live=gDp160Cached.result==static_cast<uint32_t>(n48dp160::Result::Live);
 if(gDp160Cached.op==6u&&gDp160Cached.rc==0u&&live&&__atomic_load_n(&gDpLiveHz,__ATOMIC_ACQUIRE)>=100u)
  return n48dp4k::LinkState::LiveHigh;
 if(gDp160Cached.op==7u&&gDp160Cached.rc==0u)return n48dp4k::LinkState::Returned60;
 return n48dp4k::LinkState::Lost;
}
static const char*dpWantLinkName(n48dpwant::Link l){
 switch(l){case n48dpwant::Link::Boot60:return "boot 60";case n48dpwant::Link::Live160:return "live 160";
  case n48dpwant::Link::Live120:return "live 120";case n48dpwant::Link::Live144:return "live 144";
  case n48dpwant::Link::Returned60:return "returned 60";case n48dpwant::Link::Busy:return "busy";default:return "not actionable";}
}
static const char*dp4kLinkName(n48dp4k::LinkState st,uint32_t hz,char*buf,size_t cap){
 switch(st){case n48dp4k::LinkState::Boot60:return "boot 60";case n48dp4k::LinkState::Returned60:return "returned 60";
  case n48dp4k::LinkState::Busy:return "busy";
  case n48dp4k::LinkState::LiveHigh:if(buf&&cap){snprintf(buf,cap,"live %u",hz?hz:160u);return buf;}return "live high";
  default:return "not actionable";}
}
// HDR stage 2: RDNA4FB's answer (Navi48DpHdr.h) and the per-tick decision (navi48_dp_hdr.inc does the registers).
static bool dpHdrQuery(n48dphdr::State*out);
// The frame a rate round shows until the new rate is live and measured (about 2 s). The round scans ARGB8888 without the HDR packet: an HDR frame, or a 10-bit one
// that no 8-bit frame replaced, has wrong colours there (the login screen with HDR on). Black instead, as on the second display (sxEngineFreeze).
static void dpFreezeBlack(uint64_t mc,uint64_t bytes){
 n48dphdr::State h{};
 const bool hdr=dpHdrQuery(&h)&&h.wanted==1u,ten=__atomic_load_n(&gScanFmtLast,__ATOMIC_ACQUIRE)==10u;
 if(!hdr&&!ten)return;
 const uint64_t base=gDcn.dev->vramMcBase,t0=::now_ns();
 const bool in=mc>=base&&mc-base<=gDcn.dev->bar0Size&&bytes<=gDcn.dev->bar0Size-(mc-base);
 if(in){amdgpu::bar0_memset_vram(*gDcn.dev,mc-base,0xFF000000u,bytes);amdgpu::amdgpu_hdp_flush(*gDcn.dev);}
 N48LOG("DP capture: %s: %s (%llu us)",hdr?"an HDR frame, the packet is off during the round":"a 10-bit frame, the round scans 8-bit",in?"black instead":"NOT black (outside the CPU window)",(unsigned long long)((::now_ns()-t0)/1000ull));
}
static bool dpHdrQuery(n48dphdr::State*out){
 if(!out||!gDcn.owner)return false;auto*pci=gDcn.owner->getProvider();if(!pci)return false;
 auto*it=pci->getChildIterator(gIOServicePlane);if(!it)return false;
 IOService*fb=nullptr;unsigned found=0;
 while(auto*o=it->getNextObject())if(auto*s=OSDynamicCast(IOService,o))if(s->metaCast("RDNA4FB")){
  ++found;if(!fb){fb=s;fb->retain();}}
 it->release();bool ok=false;
 if(found==1&&fb&&!fb->isInactive()&&fb->getProvider()==pci){
  const auto*sym=OSSymbol::withCString(N48_DP_HDR_FUNCTION);
  if(sym){n48dphdr::State q{},r{};
   ok=fb->callPlatformFunction(sym,false,gDcn.owner,&q,&r,nullptr)==kIOReturnSuccess&&n48dphdr::valid(r)&&
    !fb->isInactive()&&fb->getProvider()==pci;
   if(ok)*out=r;sym->release();}
 }
 if(fb)fb->release();return ok;   // an RDNA4FB without the function (0.0.27 and older) answers "unsupported": HDR stays off
}
// Navi48,ScanFmt = what the desktop plane scans, for reading after a boot (ioreg). Written from the tick, only when it changed;
// the values are read without the scan lock (a report, nothing decides on it).
static void scanFmtPublishTick(){
 static uint64_t last=UINT64_MAX;
 const uint64_t key=gScanFmtSwitches*1000003ull+gScanFmtNotes*8191ull+gScanFmtLast*64ull+gScanFmtDead*32ull+gScanSlotFmt[0]+gScanSlotFmt[1]*2ull+gScanSlotFmt[2]*4ull;
 if(key==last||!gDcn.owner)return;
 last=key;
 char t[200];
 snprintf(t,sizeof(t),"last present %u bpc; slots %u/%u/%u; plane switches %llu; notes %llu; %s",gScanFmtLast==10u?10u:8u,
  unsigned(gScanSlotFmt[0]),unsigned(gScanSlotFmt[1]),unsigned(gScanSlotFmt[2]),(unsigned long long)gScanFmtSwitches,(unsigned long long)gScanFmtNotes,
  gScanFmtDead?"10-bit LATCHED OFF for this boot (the plane did not take it)":"10-bit path available");
 gDcn.owner->setProperty("Navi48,ScanFmt",t);
}
static uint64_t gHdrYieldRetryNs=0;static uint32_t gHdrYieldLogs=0;   // 0.1.143
static bool hdrYieldOn(){
 static uint32_t cached=0;   // 0 unread, 1 on, 2 off
 if(!cached){uint32_t v=1;cached=(PE_parse_boot_argn("navi48-hdryield",&v,sizeof(v))&&v==0u)?2u:1u;}
 return cached==1u;
}
// 0.1.144 (6 Dec: HDR turned ON in macOS while Edge played a video on the second monitor = a washed-out picture: the engine stayed
// powered through every 0.1.143 yield ("STILL POWERED after 3000 ms"), the packet never went on, macOS sent PQ to an SDR monitor).
// The HDR packet (VPG / DP_SEC / MSA MISC) and the vivid matrix (MPCC gamut remap) are plain stream-encoder / MPCC register writes:
// no DMUB command, no link change, no clock change. While the video engine holds the display they are written inside its hold
// (it excludes the link operations; the rate transitions run on this same thread). Boot-arg navi48-hdrpkt=0 = the 0.1.143 behaviour.
static uint32_t gHdrPktLogs=0;
static bool hdrPktUnderVideoOn(){
 static uint32_t cached=0;   // 0 unread, 1 on, 2 off
 if(!cached){uint32_t v=1;cached=(PE_parse_boot_argn("navi48-hdrpkt",&v,sizeof(v))&&v==0u)?2u:1u;}
 return cached==1u;
}
// The SDR notice before the HDR packet stops (Navi48DpHdr.h). Boot-arg navi48-hdrsdr=0 = the 0.1.154 behaviour (the packet just stops).
static bool hdrSdrNoticeOn(){
 static uint32_t cached=0;
 if(!cached){uint32_t v=1;cached=(PE_parse_boot_argn("navi48-hdrsdr",&v,sizeof(v))&&v==0u)?2u:1u;}
 return cached==1u;
}
static bool hdrInsideVideoHold(){
 return n48vcnrt::powerReserved()&&hdrPktUnderVideoOn()&&__atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE)!=1u;
}
// `transition`: this tick started (or may have started) a rate transition, or one is running.
// Returns 0 when HDR/vivid is completely settled (or disabled/dead), else the next bounded wake delay in ms.
static uint32_t dpHdrTick(bool transition){
 if(__atomic_load_n(&gHdrDead,__ATOMIC_ACQUIRE)||!gDcn.dev||!gDcn.armed)return 0u;
 if(amdgpu::native_s1b_state().gate!=n48native::kGateOn)return 0u;              // native boots only (the DP stream is ours there)
 if(amdgpu::n1c_ws_ever_opened()&&!amdgpu::n1c_ws_active())return 0u;           // freeze HDR/VSC SDP state once WindowServer starts closing
 n48dphdr::State s{};const bool have=dpHdrQuery(&s);
 const bool wanted=have&&s.wanted==1u;
 dcn41_dp_hdr_state hw{};
 if(dcn41_dp_hdr_read(&kHdrIo,&hw)!=0)return 0u;
 const bool hwOn=hw.gsp3_on;
 const auto link=dpWantLink();
 const bool linkOk=link==n48dpwant::Link::Boot60||link==n48dpwant::Link::Returned60||link==n48dpwant::Link::Live160||
                   link==n48dpwant::Link::Live120||link==n48dpwant::Link::Live144;
 // A FOREIGN main monitor (any other DisplayPort monitor, any card). Its stream is the firmware's, on the connector the register
 // accessors exchange with connector 1 (n48_portswap), so the packet registers are the same; "stable" = no rate change of its own engine
 // (navi48_main_rate.inc, which turns the packet off itself before a change) and no sleep hold. The VSC SDP names the depth the stream
 // really runs at (8 bpc after a rate the link carries only at 8, 0.1.116); a depth that is not understood = no VSC SDP.
 // Before: never on a foreign monitor (macOS could not select HDR there: RDNA4FB listed no HDR10 modes on its list until 0.0.60).
 const bool dp4k=dp4kActive();
 const auto dp4kL=dp4k?dp4kLinkState():n48dp4k::LinkState::Lost;
 const bool dp4kSafe60=dp4k&&dp4kL==n48dp4k::LinkState::Lost&&gDp160Cached.op==6u&&gDp160Cached.rc==3u&&
                       !gDp160Trial.mutationMarked&&gDp160Trial.framebuffer.releasedHealthy();
 const bool dp4kStable=dp4k&&(dp4kL==n48dp4k::LinkState::Boot60||dp4kL==n48dp4k::LinkState::Returned60||dp4kL==n48dp4k::LinkState::LiveHigh||dp4kSafe60);
 const bool foreign=dpMainForeign()&&!dp4k;
 uint32_t fBpc=0u;bool fOnePipe=false;
 const bool fStable=foreign&&mainHdrLook(&fBpc,&fOnePipe);
 const bool stable=!transition&&(dp4k?dp4kStable:(foreign?fStable:linkOk))&&__atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE)!=1u&&!__atomic_load_n(&gMt.busy,__ATOMIC_ACQUIRE)&&
                   hw.video_on;
 const uint32_t vscBpc=dp4k?dp4kLiveBpc():(foreign?fBpc:10u);
 const uint32_t vscWanted=((s.flags&n48dphdr::FlagVsc)&&(vscBpc==8u||vscBpc==10u||vscBpc==12u))?1u:0u;   // 0.0.995
 const bool same=hwOn&&memcmp(gHdrSdp,s.sdp,sizeof(gHdrSdp))==0&&gHdrVsc==vscWanted&&hw.vsc_on==(vscWanted!=0u)&&(!vscWanted||gHdrVscBpc==vscBpc);
 const uint64_t now=::now_ns(),holdUntil=__atomic_load_n(&gHdrHoldUntil,__ATOMIC_ACQUIRE);
 const auto act=n48dphdr::decide(wanted,hwOn,same,stable,now,holdUntil);
 // macOS turned HDR off on a stable link: first the SDR notice for 2 s (the monitor leaves its HDR picture mode), then the packet stops.
 // Anything that must stop the packet at once (a link operation, an unstable link) still does: dpHdrOffLocked / dpHdrSuspend.
 const bool sdrCase=act==n48dphdr::Act::Off&&!wanted&&stable&&hdrSdrNoticeOn();
 if(sdrCase&&gHdrSdrUntil&&now<gHdrSdrUntil){
  gHdrSeenChanges=s.changes;
  const uint64_t remMs=(gHdrSdrUntil-now)/1000000ull+25ull;
  return remMs<100ull?100u:(remMs>1000ull?1000u:static_cast<uint32_t>(remMs));
 }
 const bool sdrSend=sdrCase&&!gHdrSdrUntil;
 if(have&&!__atomic_exchange_n(&gHdrLogged,1u,__ATOMIC_ACQ_REL))
  dpHdrPublish(wanted?"RDNA4FB answers: macOS wants HDR":"RDNA4FB answers: SDR (no HDR wanted)");
 if(act==n48dphdr::Act::None){gHdrSeenChanges=s.changes;
  bool vividPending=false;
  // HDR vividness while the packet is on and the link is stable (lockless look first: the lock only when something changes)
  if(hwOn&&wanted&&stable&&!gVividDead&&(!foreign||fOnePipe)){   // A foreign mode on two pipes: no matrix (it would reach one half)
   const bool pair=gScan.dpPair.live;const uint32_t lv=vividLevel(),mask=pair?0x9u:0x1u;
   bool need=lv==kVividIdentity?gVividApplied!=0u:(gVividApplied!=lv||gVividMask!=mask);
   if(!need&&gVividApplied)for(uint32_t m=0;m<4u;++m)if(mask&(1u<<m)){const uint32_t v=dcn_rreg(&gDcn,vividModeReg(m));if(v==UINT32_MAX||(v&3u)!=gVividSet)need=true;}
   if(need&&dpOperationAcquire()){
    struct Unlock{~Unlock(){__atomic_store_n(&gDpLtBusy,0u,__ATOMIC_RELEASE);}}unlock;
    if(__atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE)!=1u)vividApplyLocked(gScan.dpPair.live);
    else vividPending=true;
   }else if(need&&hdrInsideVideoHold())vividApplyLocked(gScan.dpPair.live);   // 0.1.144
   else if(need)vividPending=true;
  }else if(!hwOn&&gVividApplied)vividBypass("the HDR packet is off");
  if(vividPending)return 500u;
  if(wanted&&!hwOn&&(!stable||now<holdUntil)){
   if(stable&&now<holdUntil){
    const uint64_t remMs=(holdUntil-now)/1000000ull+25ull;
    return remMs<100ull?100u:(remMs>1000ull?1000u:static_cast<uint32_t>(remMs));
   }
   return 500u;
  }
  return 0u;}
 // (6 Dec 20:16: HDR turned off in macOS, the monitor stayed in PQ = wrong SDR colours) a powered video engine keeps
 // gDpLtBusy through its whole bracket (vcn50_dcn.inc), so the packet change waited for as long as any video session kept it up.
 // Ask the engine to yield the display (the 0.1.70 rate-change path: it powers down through its ordinary path, sessions stay open,
 // it powers up at its next job), wait up to 3 s, change the packet, release. A yield that does not bring it down backs off 10 s.
 // Boot-arg navi48-hdryield=0 = the 0.1.142 behaviour (wait for the engine).
 // The packet itself (on, reload or off), shared by the video-hold path and the locked path below.
 uint32_t nextHdrMs=0u;
 auto apply=[&](){
  if(act==n48dphdr::Act::Off){
   if(sdrSend){
    uint8_t sdr[n48dphdr::SdpBytes];n48dphdr::build_sdr(sdr);
    vividBypass("macOS turned HDR off");
    int sdrRc=0;
    {AudioSecGuard ag;sdrRc=dcn41_dp_hdr_on(&kHdrIo,sdr,nullptr);}
    if(sdrRc==0){   // slot 3 = the SDR notice, the VSC SDP off, the colorimetry back in MISC0
     memcpy(gHdrSdp,sdr,sizeof(gHdrSdp));gHdrVsc=0u;gHdrSeenChanges=s.changes;gHdrSdrUntil=::now_ns()+n48dphdr::kSdrNoticeNs;++gHdrSdrNotices;
     char t[160];snprintf(t,sizeof(t),"leaving HDR: SDR notice (EOTF 0) for 2 s, then the packet stops; notice %u, on %u / off %u times",gHdrSdrNotices,gHdrOns,gHdrOffs);
     dpHdrPublish(t);nextHdrMs=1000u;return;}
   }   // the notice could not be sent: the packet just stops, as before
   dpHdrOffLocked(wanted?"the link is about to change":(gHdrSdrUntil?"macOS turned HDR off, after the SDR notice":"macOS turned HDR off"));
   nextHdrMs=wanted?500u:0u;return;}
  gHdrSdrUntil=0;   // on / reload: HDR again
  uint8_t vsc[n48dphdr::SdpBytes];n48dphdr::build_vsc(vsc,vscBpc);   // the qualified monitor: 10 bpc RGB at every rate (MISC0 0x40, DP_PIXEL_FORMAT depth 2); 0.1.154: a foreign one: its stream's depth
  int rc=0;
  {AudioSecGuard ag;rc=dcn41_dp_hdr_on(&kHdrIo,s.sdp,vscWanted?vsc:nullptr);if(rc)(void)dcn41_dp_hdr_off(&kHdrIo);}
  if(rc){dpHdrFail(act==n48dphdr::Act::Reload?"reloading the packet":"sending the packet",rc);return;}
  memcpy(gHdrSdp,s.sdp,sizeof(gHdrSdp));gHdrVsc=vscWanted;gHdrVscBpc=vscBpc;gHdrSeenChanges=s.changes;++gHdrOns;
  if(!gVividDead&&vividLevel()!=kVividIdentity)nextHdrMs=100u;
  char text[280],lbuf[24];
  const uint8_t*d=s.sdp+6;
  const char*linkStr=dp4k?(dp4kSafe60?"60 Hz (round ended)":dp4kLinkName(dp4kL,__atomic_load_n(&gDpLiveHz,__ATOMIC_ACQUIRE),lbuf,sizeof(lbuf))):
                     (foreign?"of a foreign monitor (its own mode)":dpWantLinkName(link));
  snprintf(text,sizeof(text),"ON: HDR static metadata SDP (PQ, max %u / min %u.%04u cd/m2, MaxCLL %u, MaxFALL %u)%s on the DisplayPort stream at link %s; on %u / off %u times",
   unsigned(d[18]|d[19]<<8),unsigned((d[20]|d[21]<<8)/10000),unsigned((d[20]|d[21]<<8)%10000),unsigned(d[22]|d[23]<<8),unsigned(d[24]|d[25]<<8),
   vscWanted?(vscBpc==8u?" + VSC SDP (RGB, BT.2020, 8 bpc)":vscBpc==12u?" + VSC SDP (RGB, BT.2020, 12 bpc)":" + VSC SDP (RGB, BT.2020, 10 bpc)"):
    (s.flags&n48dphdr::FlagVsc)?" (no VSC SDP: the stream's depth is not understood)":" (no VSC SDP: the sink does not list it)",
   linkStr,gHdrOns,gHdrOffs);
  dpHdrPublish(text);
 };
 if(hdrInsideVideoHold()){
  if(++gHdrPktLogs<=24u)N48LOG("HDR: the video engine holds the display: the HDR packet is turned %s inside its hold (packet registers only, no link change; %u this boot)",
   act==n48dphdr::Act::Off?"off":"on",gHdrPktLogs);
  apply();return nextHdrMs;
 }
 bool hdrYielded=false;
 if(n48vcnrt::powerReserved()&&hdrYieldOn()&&::now_ns()>=gHdrYieldRetryNs){
  vcnDisplayYield(true);hdrYielded=true;
  unsigned waited=0u;while(n48vcnrt::powerReserved()&&waited<3000u){IOSleep(10);waited+=10u;}
  const bool down=!n48vcnrt::powerReserved();
  if(!down)gHdrYieldRetryNs=::now_ns()+10000000000ull;
  if(++gHdrYieldLogs<=24u)N48LOG("HDR: video engine %s after %u ms (display yield requested to turn the HDR packet %s; %u this boot)",
   down?"down":"STILL POWERED",waited,act==n48dphdr::Act::Off?"off":"on",gHdrYieldLogs);
 }
 struct Yield{bool on;~Yield(){if(on)vcnDisplayYield(false);}}yieldRelease{hdrYielded};   // released after the lock below (reverse order)
 if(!dpOperationAcquire())return 1000u;   // a transition or a link test holds the display: next tick
 struct Unlock{~Unlock(){__atomic_store_n(&gDpLtBusy,0u,__ATOMIC_RELEASE);}}unlock;
 if(__atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE)==1u)return 500u;          // one started while we waited
 apply();
 return nextHdrMs;
}
// Variable refresh from RDNA4FB's answer (Navi48DpVrr.h); the hardware steps are navi48_vrr.inc's (vrrPermTick).
static bool dpVrrQuery(n48dpvrr::State*out){
 if(!out||!gDcn.owner)return false;auto*pci=gDcn.owner->getProvider();if(!pci)return false;
 auto*it=pci->getChildIterator(gIOServicePlane);if(!it)return false;
 IOService*fb=nullptr;unsigned found=0;
 while(auto*o=it->getNextObject())if(auto*s=OSDynamicCast(IOService,o))if(s->metaCast("RDNA4FB")){
  ++found;if(!fb){fb=s;fb->retain();}}
 it->release();bool ok=false;
 if(found==1&&fb&&!fb->isInactive()&&fb->getProvider()==pci){
  const auto*sym=OSSymbol::withCString(N48_DP_VRR_FUNCTION);
  if(sym){n48dpvrr::State q{},r{};
   ok=fb->callPlatformFunction(sym,false,gDcn.owner,&q,&r,nullptr)==kIOReturnSuccess&&n48dpvrr::valid(r)&&
    !fb->isInactive()&&fb->getProvider()==pci;
   if(ok)*out=r;sym->release();}
 }
 if(fb)fb->release();return ok;   // an RDNA4FB without the function (0.0.57 and older): no Variable mode, nothing turns on
}
// The decision moved to navi48_vrr_tick.inc (its own tick, every main monitor and the second DisplayPort display).
// (second sleep of a boot) the cursor engine, and the DMUB inbox pointers of the hardware beside the driver's copies. Log only.
static void dpCursorDmubTrace(const char*when){
 gDpCursor.trace(when);
 if(!gDcn.dev)return;
 const uint32_t hw=dcn_rreg(&gDcn,gDcn.seg[2]+DCN41_DMCUB_INBOX1_WPTR),hr=dcn_rreg(&gDcn,gDcn.seg[2]+DCN41_DMCUB_INBOX1_RPTR);
 const auto&f=gDpTransport.ring;const auto&b=gDp160ReturnHardware.transport.ring;
 N48LOG("DMUB trace [%s]: hardware inbox write %u read %u; forward transport copy write %u read %u of %u (submitted %u reported %u, active %u faulted %u); return transport copy write %u read %u of %u (submitted %u reported %u, active %u faulted %u); mode %u, command flag %u",
  when,hw,hr,f.wptr,f.rptr,f.capacity,f.submitted,f.reported,(unsigned)gDpTransport.active,(unsigned)gDpTransport.faulted,
  b.wptr,b.rptr,b.capacity,b.submitted,b.reported,(unsigned)gDp160ReturnHardware.transport.active,(unsigned)gDp160ReturnHardware.transport.faulted,
  dmubMode(),__atomic_load_n(&gDmBusy,__ATOMIC_ACQUIRE));
}
static void dpWantTick(thread_call_param_t,thread_call_param_t){
 if(__atomic_load_n(&gDpWantClosing,__ATOMIC_ACQUIRE)||__atomic_load_n(&gDpWantS3Hold,__ATOMIC_ACQUIRE))return;
 n48dpwant::Want w{};
 bool haveQuery=false,bootRatePending=false,ratePending=false,dp4kBootPend=false;
 if(dp4kActive()){
  uint32_t wantId=0,changes=0;uint64_t changedAtNs=0;
  if(dp4kWantQuery(&wantId,&changes,&changedAtNs)){
   haveQuery=true;gDpWantQueryMisses=0u;
   const auto*wantRow=dp4kFindId(wantId);
   const bool high=wantId>=2u&&wantRow!=nullptr;
   const auto l0=dp4kLinkState();
   const bool bootMay=__atomic_load_n(&gDpBootArmed,__ATOMIC_ACQUIRE)&&!gDpBootDone&&l0==n48dp4k::LinkState::Boot60&&high;
   if(bootMay)dpHdrSuspend("the first rate transition of this boot may start",true);
   const bool bootPend=__atomic_load_n(&gDpBootArmed,__ATOMIC_ACQUIRE)&&!gDpBootDone&&l0==n48dp4k::LinkState::Boot60;
   dp4kBootPend=bootMay;
   scanFmtBootHold(bootPend,bootPend?"the first rate transition of this boot may still start":"no boot rate transition is pending");
   if(__atomic_load_n(&gDpBootArmed,__ATOMIC_ACQUIRE)&&!gDpBootDone){
    if(l0!=n48dp4k::LinkState::Boot60){gDpBootDone=1;}
    else if(!high){gDpBootGood=0;dpBootNote(1u,"idle: macOS wants 60 Hz on the DisplayPort monitor; nothing to do");}
    else{
     const uint64_t now=::now_ns();
     if(now<changedAtNs||now-changedAtNs<n48mainrates::SettleNs){gDpBootGood=0;}
     else if(++gDpBootTicks>kBootMaxTicks){gDpBootDone=1;dpBootNote(4u,"failed: the plan never showed the ready boot state (nothing was changed)");}
     else{
      Navi48Dp120Report p{};
      if(!dpBootPlanGood(&p)){
       gDpBootGood=0;
       char text[160];
       snprintf(text,sizeof(text),"waiting: dp4k plan not ready yet (rc %u pre %u; DisplayPort %ux%u)",p.rc,p.pre,p.otg0H+1u,p.otg0V+1u);
       dpBootNote(5u,text);
      }else if(++gDpBootGood<(dpLoginFast()?kBootGoodTicksFast:kBootGoodTicks)){
       dpBootNote(5u,"waiting: the plan is ready, settling");
      }else{
       gDpBootDone=1;
       dpBootRun(wantRow->milliHz,wantRow->hz);
      }
     }
    }
   }
   if(gDpBootDone)scanFmtBootHold(false,"the boot rate transition is over");
   const auto link=dp4kLinkState();
   bootRatePending=__atomic_load_n(&gDpBootArmed,__ATOMIC_ACQUIRE)&&!gDpBootDone&&link==n48dp4k::LinkState::Boot60&&high;
   if(__atomic_exchange_n(&gDpWantRetrain,0u,__ATOMIC_ACQ_REL)){gDp4k->reconciler.retrain();N48LOG("DP4K want: cable back at high rate, retraining via 60 Hz");}
   auto act=gDp4k->reconciler.decide(wantId,changes,changedAtNs,link,dp4kLiveRateId(),::now_ns());
   if(act!=n48dp4k::Act::None&&dpEngineSinkAbsent()){
    if(!__atomic_exchange_n(&gDpWantNoSink,1u,__ATOMIC_ACQ_REL))N48LOG("DP4K want: mode %u not started, no monitor on connector",wantId);
    act=n48dp4k::Act::None;
   }else if(act!=n48dp4k::Act::None)__atomic_store_n(&gDpWantNoSink,0u,__ATOMIC_RELEASE);
   if(act!=n48dp4k::Act::None){
    const bool back=act==n48dp4k::Act::Return60;
    const bool wasRetrain=back&&gDp4k->reconciler.retraining();
    const uint32_t liveNow=__atomic_load_n(&gDpLiveHz,__ATOMIC_ACQUIRE);
    const uint32_t targetHz=(!back&&wantRow)?wantRow->hz:(liveNow?liveNow:160u);
    N48LOG("DP4K want: macOS selected mode %u (%u Hz, change %u): starting %s",wantId,wantRow?wantRow->hz:60u,changes,back?"return to 60 Hz (op 7)":"rate round (op 6)");
    dpHdrSuspend(back?"the return to 60 Hz":"a rate round");
    bool yielded=false;
    if(n48vcnrt::powerReserved()){
     vcnDisplayYield(true);yielded=true;
     unsigned waited=0u;while(n48vcnrt::powerReserved()&&waited<3000u){IOSleep(10);waited+=10u;}
    }
    if(wasRetrain&&!dp2EngineTarget()){char wnote[200];(void)coldSinkWake(wnote,sizeof wnote);}
    Navi48Dp160TrialReport out{};
    if(back)__atomic_fetch_add(&gDpHpdGrace,1u,__ATOMIC_ACQ_REL);
    const uint32_t bad=dp160TrialRate(back?7u:6u,back?NAVI48_DP160_RETURN_MAGIC:NAVI48_DP160_LIVE_MAGIC,targetHz,&out);
    if(back)__atomic_fetch_sub(&gDpHpdGrace,1u,__ATOMIC_ACQ_REL);
    if(yielded)vcnDisplayYield(false);
    const uint32_t rc=bad?1u:out.rc;
    gDp4k->reconciler.result(act,rc,::now_ns());
    char text[96];
    snprintf(text,sizeof(text),"wanted mode %u (%u Hz): %s rc %u; attempts %u%s",wantId,wantRow?wantRow->hz:60u,back?"return":"round",rc,
     gDp4k->reconciler.attempts(),gDp4k->reconciler.ended()?"; ended":gDp4k->reconciler.dropped()?"; dropped":"");
    if(gDcn.owner)gDcn.owner->setProperty("Navi48,DpWant",text);
   }
   ratePending=gDp4k->reconciler.pending(wantId,dp4kLinkState(),dp4kLiveRateId())||__atomic_load_n(&gDpWantRetrain,__ATOMIC_ACQUIRE)!=0u;
  }
 }else if(dpWantQuery(&w)){
  haveQuery=true;gDpWantQueryMisses=0u;
  if(w.active){
   {const auto l0=dpWantLink();const bool high=w.milliHz==160000u||w.milliHz==120000u||w.milliHz==144000u;
    const bool bootMay=__atomic_load_n(&gDpBootArmed,__ATOMIC_ACQUIRE)&&!gDpBootDone&&l0==n48dpwant::Link::Boot60&&high;
    if(bootMay)dpHdrSuspend("the first rate transition of this boot may start",true);       // Never a secondary stream under a transition
    const bool bootPend=__atomic_load_n(&gDpBootArmed,__ATOMIC_ACQUIRE)&&!gDpBootDone&&l0==n48dpwant::Link::Boot60;
    scanFmtBootHold(bootPend,bootPend?"the first rate transition of this boot may still start":"no boot rate transition is pending");}
   dpBootTick(w,dpWantLink());                                       // 851 (N3): the first transition of this boot
   if(gDpBootDone)scanFmtBootHold(false,"the boot rate transition is over");   // 0.1.138
   const auto link=dpWantLink();
   uint64_t wakeDeadline=__atomic_load_n(&gWakePairDeadlineNs,__ATOMIC_ACQUIRE);
   const bool high=w.milliHz==160000u||w.milliHz==120000u||w.milliHz==144000u;
   bootRatePending=__atomic_load_n(&gDpBootArmed,__ATOMIC_ACQUIRE)&&!gDpBootDone&&link==n48dpwant::Link::Boot60&&high;
   if(__atomic_exchange_n(&gDpWantRetrain,0u,__ATOMIC_ACQ_REL)){gDpWant.retrain();N48LOG("DP want: the monitor's cable is back at a high rate: the link is trained again (return to 60 Hz, then the wanted rate)");}
   auto act=gDpWant.decide(w,link,::now_ns());
   if(act!=n48dpwant::Act::None&&dpEngineSinkAbsent()){
    if(!__atomic_exchange_n(&gDpWantNoSink,1u,__ATOMIC_ACQ_REL))N48LOG("DP want: macOS selected %u mHz, link %s: NOT started, the engine's connector has no monitor (asked again when it has one)",w.milliHz,dpWantLinkName(link));
    act=n48dpwant::Act::None;
   }else if(act!=n48dpwant::Act::None)__atomic_store_n(&gDpWantNoSink,0u,__ATOMIC_RELEASE);
   // Every try changes the plane's format and the cursor before it finds "not ready": 30 of them were 30 blinks on 28 Dec 2026.
   if(act!=n48dpwant::Act::None&&act!=n48dpwant::Act::Return60&&__atomic_load_n(&gDpWantNoPolicy,__ATOMIC_ACQUIRE)){
    if(__atomic_exchange_n(&gDpWantNoPolicy,2u,__ATOMIC_ACQ_REL)==1u)N48LOG("DP want: macOS selected %u mHz, link %s: NOT started, this wake did not get the display clock policy back (60 Hz until the next wake or restart)",w.milliHz,dpWantLinkName(link));
    act=n48dpwant::Act::None;
   }
   if(!__atomic_exchange_n(&gDpWantLogged,1u,__ATOMIC_ACQ_REL))
    N48LOG("DP want: active (macOS selects the rate): wanted %u mHz, link %s",w.milliHz,dpWantLinkName(link));
   if(act!=n48dpwant::Act::None){
    const bool back=act==n48dpwant::Act::Return60;
    N48LOG("DP want: macOS selected %u mHz (change %u), link %s: starting %s",w.milliHz,w.changes,dpWantLinkName(link),
     back?"the return to 60 Hz (op 7)":act==n48dpwant::Act::Round120?"a 120 Hz round (op 6)":act==n48dpwant::Act::Round144?"a 144 Hz round (op 6)":"a 160 Hz round (op 6)");
    dpHdrSuspend(back?"the return to 60 Hz":"a rate round");                // 0.0.994
    bool yielded=false;
    if(n48vcnrt::powerReserved()){
     vcnDisplayYield(true);yielded=true;
     unsigned waited=0u;while(n48vcnrt::powerReserved()&&waited<3000u){IOSleep(10);waited+=10u;}
     N48LOG("DP want: video engine %s after %u ms (display yield requested for the %s)",n48vcnrt::powerReserved()?"STILL POWERED":"down",waited,
      back?"return to 60 Hz":"rate round");
    }
    Navi48Dp160TrialReport out{};
    const uint32_t graceHits=gDpHpdGraceHits,graceMisses=gDpHpdGraceMisses;
    if(back)__atomic_fetch_add(&gDpHpdGrace,1u,__ATOMIC_ACQ_REL);
    const bool traced=__atomic_load_n(&gDpWantTraceOn,__ATOMIC_ACQUIRE)!=0u&&gDpWantTrace;
    if(traced)gDpWantTrace(back?"6 the return to 60 Hz STARTS (op 7)":"8 the round to the wanted rate STARTS (op 6)");
    const uint32_t bad=dp160TrialRate(back?7u:6u,back?NAVI48_DP160_RETURN_MAGIC:NAVI48_DP160_LIVE_MAGIC,back?160u:n48dpwant::round_hz(act),&out);
    if(back){
     __atomic_fetch_sub(&gDpHpdGrace,1u,__ATOMIC_ACQ_REL);
     N48LOG("DP want: hot-plug grace in the return: %u low reading(s) waited out (longest so far %u us), %u stayed low for 10 ms",gDpHpdGraceHits-graceHits,gDpHpdGraceMaxUs,gDpHpdGraceMisses-graceMisses);
    }
    if(yielded)vcnDisplayYield(false);
    const uint32_t rc=bad?1u:out.rc;
    if(traced){char t[72];snprintf(t,sizeof(t),back?"7 the return to 60 Hz ended rc %u":"9 the round ended rc %u%s",rc,(!back&&rc==0u)?": the link is LIVE on the new connector, move COMPLETE":"");
     gDpWantTrace(t);if(!back&&rc!=2u&&rc!=4u)__atomic_store_n(&gDpWantTraceOn,0u,__ATOMIC_RELEASE);}
    gDpWant.result(act,rc,::now_ns());
    if(wakeDeadline && dp2EngineTarget() && n48s3arm::pair_complete(!back,rc,
       dpWantLink()==n48dpwant::Link::Live160,__atomic_load_n(&gDpLiveHz,__ATOMIC_ACQUIRE)) &&
       __atomic_compare_exchange_n(&gWakePairDeadlineNs,&wakeDeadline,0ull,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)){
     N48LOG("S3 secondary DP: 160 Hz confirmed, primary rate change released");
     if(gDcn.owner)gDcn.owner->setProperty("Navi48,S3RateOrder","secondary DP live at 160 Hz; primary released");
    }
    N48LOG("DP want: %s rc %u (0 done, 2 busy, 4 not ready: repeated; 3 failed: ended for this boot; other: request dropped); attempts %u, refusals in a row %u%s%s",
     back?"return":"round",rc,gDpWant.attempts(),gDpWant.refusals(),gDpWant.ended()?"; ENDED for this boot":"",gDpWant.dropped()?"; request DROPPED":"");
    char text[96];
    snprintf(text,sizeof(text),"wanted %u mHz: %s rc %u; attempts %u%s",w.milliHz,back?"return":"round",rc,gDpWant.attempts(),
     gDpWant.ended()?"; ended":gDpWant.dropped()?"; dropped":"");
    if(gDcn.owner)gDcn.owner->setProperty("Navi48,DpWant",text);
   }
   ratePending=(gDpWant.pending(w,dpWantLink())&&!__atomic_load_n(&gDpWantNoPolicy,__ATOMIC_ACQUIRE))||__atomic_load_n(&gDpWantRetrain,__ATOMIC_ACQUIRE)!=0u;
  }
 }
 const bool earlyQueryRetry=!haveQuery&&__atomic_load_n(&gDpBootArmed,__ATOMIC_ACQUIRE)&&!gDpBootDone&&(++gDpWantQueryMisses<=20u);
 uint32_t hdrDelayMs=0u;
 {const uint32_t op=__atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE);
  const bool bootPending=dp4kActive()?dp4kBootPend:(__atomic_load_n(&gDpBootArmed,__ATOMIC_ACQUIRE)&&!gDpBootDone&&(w.milliHz==160000u||w.milliHz==120000u||w.milliHz==144000u));
  if(!dpMainForeign()||dp4kActive())hdrDelayMs=dpHdrTick(op==1u||bootPending);   // A foreign monitor's look runs from the VRR tick
  scanFmtPublishTick();}
 const uint32_t nextMs=n48dpwant::tick_rearm_delay_ms(
  __atomic_load_n(&gDpWantClosing,__ATOMIC_ACQUIRE)!=0u,
  __atomic_load_n(&gDpWantS3Hold,__ATOMIC_ACQUIRE)!=0u,
  earlyQueryRetry,bootRatePending,ratePending,gDpWantNoSink!=0u,hdrDelayMs);
 dpWantScheduleMs(nextMs);
}
}
void dpWantKick(){dpWantScheduleMs(20u);}
int dpCoordPhase(IOService*fb,void*request,void*reply){
 const auto&q=*static_cast<const n48dpcoord::Message*>(request);
 auto&o=*static_cast<n48dpcoord::Message*>(reply);
 o=n48dpcoord::Message{};o.op=q.op;
 if(!n48dpcoord::valid_request(q)){o.status=n48dpcoord::StatusArgument;return kIOReturnSuccess;}
 if(q.op==n48dpcoord::OpWantWake){
  dpWantKick();
  o.status=n48dpcoord::StatusOk;
  return kIOReturnSuccess;
 }
 if(q.op==n48dpcoord::OpDpmsAcquire){
  if(dplt_closing()||!gDcn.dev||!gDcn.armed||__atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE)!=2u){
   o.status=n48dpcoord::StatusNotReady;
   return kIOReturnSuccess;
  }
  if(!dpOperationAcquire()){
   o.status=n48dpcoord::StatusBusy;
   return kIOReturnSuccess;
  }
  const bool liveHigh=!dplt_closing()&&__atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE)==2u&&
   gDp160Trial.live&&!gDp160Trial.abort()&&gDp160Cached.op==6u&&gDp160Cached.rc==0u&&
   gDp160Cached.result==static_cast<uint32_t>(n48dp160::Result::Live)&&
   gDp160Trial.framebuffer.fb==fb&&gDp160Trial.framebuffer.acquired&&!gDp160Trial.framebuffer.released60;
  if(!liveHigh){
   __atomic_store_n(&gDpLtBusy,0u,__ATOMIC_RELEASE);
   o.status=n48dpcoord::StatusNotReady;
   return kIOReturnSuccess;
  }
  uint64_t tok=++gDpCoordSerial;
  if(!tok)tok=++gDpCoordSerial;
  gDpCoordHeldToken=tok;
  gDpCoordHeldFb=fb;
  o.token=tok;
  o.status=n48dpcoord::StatusOk;
  return kIOReturnSuccess;
 }
 if(__atomic_load_n(&gDpLtBusy,__ATOMIC_ACQUIRE)!=1u||!gDpCoordHeldToken||q.token!=gDpCoordHeldToken||fb!=gDpCoordHeldFb){
  o.status=n48dpcoord::StatusNotReady;
  return kIOReturnSuccess;
 }
 gDpCoordHeldToken=0ull;
 gDpCoordHeldFb=nullptr;
 __atomic_store_n(&gDpLtBusy,0u,__ATOMIC_RELEASE);
 o.status=n48dpcoord::StatusOk;
 return kIOReturnSuccess;
}
// Idempotent; called after a successful op 6. Nothing is started here: the first tick comes one second later.
void dpWantArm(){
 if(__atomic_exchange_n(&gDpWantArmed,1u,__ATOMIC_ACQ_REL))return;
 gDpWantCall=thread_call_allocate_with_options(dpWantTick,nullptr,THREAD_CALL_PRIORITY_KERNEL,THREAD_CALL_OPTIONS_ONCE);
 if(!gDpWantCall){N48LOG("DP want: no deferred call (the mode selection will not move the link in this boot)");return;}
 uint64_t deadline=0;clock_interval_to_deadline(1000,kMillisecondScale,&deadline);
 thread_call_enter_delayed(gDpWantCall,deadline);
 N48LOG("DP want: armed (the link follows the mode macOS selects, when RDNA4FB publishes two modes)");
}
// roadmap-4k160 851 (N3): the driver's native boot arms the first transition itself (see the block at the top). `displays` is what the
// native boot activated: with ONE display the engine's HDMI steps cannot pass yet, so nothing is armed for the transition.
void dpWantBootArm(uint32_t displays){
 if(displays!=1u&&displays!=2u){
  if(gDcn.owner)gDcn.owner->setProperty("Navi48,BootRates","unsupported: unknown display count");
  N48LOG("boot rates: unsupported with %u display(s)",displays);
  return;
 }
 // 852 (H2): one display is armed too; dpSetOneDisplay (called by the native boot before this) made the second display's parts vacuous.
 if(gDcn.owner)gDcn.owner->setProperty("Navi48,BootRates","armed");
 __atomic_store_n(&gDpBootArmed,1u,__ATOMIC_RELEASE);
 N48LOG("boot rates: armed (the driver starts the first transition itself when macOS wants a high rate and the plan is ready)");
 dpWantArm();
 dp2HotplugStart();
}
// 0.1.31 (S3 resume). dpWantS3Hold: the reconciler and the HDR tick stand still (a running tick finishes by itself).
// dpS3Return60: before the video memory is saved, a live high-rate pair goes back to the firmware's 60 Hz layout through the ordinary
// return (op 7): after the sleep the cold light re-creates exactly that layout, so the engines' "returned 60" state stays true.
// 0 = returned or nothing to return; the note says which. A refusal or a failure does not stop the sleep.
void dpWantS3Hold(bool on){
 if(!on&&!gDpBootDone){gDpBootGood=0;gDpBootTicks=0;}
 __atomic_store_n(&gDpWantS3Hold,on?1u:0u,__ATOMIC_RELEASE);N48LOG("DP want: %s for the system sleep",on?"HELD":"released");
 if(!on)dpWantKick();
}
void dpWantS3Policy(bool held){__atomic_store_n(&gDpWantNoPolicy,held?0u:1u,__ATOMIC_RELEASE);}
uint32_t dpS3Return60(char*note,size_t cap){
 const uint64_t t0=::now_ns();
 const bool dp4k=dp4kActive();
 auto link=dpWantLink();
 for(unsigned i=0;i<30u&&(dp4k?dp4kLinkState()==n48dp4k::LinkState::Busy:link==n48dpwant::Link::Busy);++i){IOSleep(100);link=dpWantLink();}
 const auto stBefore=dp4k?dp4kLinkState():n48dp4k::LinkState::Lost;
 const uint32_t hzBefore=__atomic_load_n(&gDpLiveHz,__ATOMIC_ACQUIRE);
 char lb0[24],lb1[24];
 const char*nameBefore=dp4k?dp4kLinkName(stBefore,hzBefore,lb0,sizeof(lb0)):dpWantLinkName(link);
 const bool live=dp4k?(stBefore==n48dp4k::LinkState::LiveHigh):(link==n48dpwant::Link::Live160||link==n48dpwant::Link::Live120||link==n48dpwant::Link::Live144);
 // Always suspend Pipe 0 HDR/VRR and Pipe 1 HDR/VRR before sleep, even when already at 60 Hz (Boot60/Returned60).
 dpHdrSuspend("the system sleep");vrrSuspendPipe(1u,"the system sleep");
 if(!live){
  const bool safeRest=dp4k?(stBefore==n48dp4k::LinkState::Boot60||stBefore==n48dp4k::LinkState::Returned60):(link==n48dpwant::Link::Boot60||link==n48dpwant::Link::Returned60);
  if(note)snprintf(note,cap,"link \"%s\": nothing to return",nameBefore);N48LOG("s3resume: before the sleep: link \"%s\", no return needed",nameBefore);
  return safeRest?0u:900u;}
 {static char wnote[260];(void)coldSinkWake(wnote,sizeof wnote,dp2EngineTarget());}   // The monitor out of D3 first (macOS put the displays to sleep before the sleep notice)
 gDpHpdGraceHits=gDpHpdGraceMisses=gDpHpdGraceMaxUs=0;__atomic_fetch_add(&gDpHpdGrace,1u,__ATOMIC_ACQ_REL);   // 0.1.43
 uint32_t rc=2u;Navi48Dp160TrialReport out{};
 const uint32_t retRate=(dp4k&&hzBefore)?hzBefore:160u;
 for(unsigned i=0;i<20u&&rc==2u;++i){
  out=Navi48Dp160TrialReport{};
  const uint32_t bad=dp160TrialRate(7u,NAVI48_DP160_RETURN_MAGIC,retRate,&out);rc=bad?1000u+bad:out.rc;
  if(rc==2u)IOSleep(100);}
 __atomic_fetch_sub(&gDpHpdGrace,1u,__ATOMIC_ACQ_REL);
 N48LOG("s3resume: before the sleep: hot-plug grace in the return: %u low reading(s) waited out (longest %u us), %u stayed low for 10 ms",gDpHpdGraceHits,gDpHpdGraceMaxUs,gDpHpdGraceMisses);
 if(rc!=0u&&gDcn.dev){   // How long is the monitor's hot-plug line low after a return that failed? (1 ms samples, 3 s)
  uint32_t low=0,first=0,last=0,edges=0;bool was=false;
  for(uint32_t ms=0;ms<3000u;ms++){
   const bool isLow=!(dcn_rreg(&gDcn,gDcn.seg[2]+0x28f7)&0x100u);
   if(isLow){if(!low)first=ms;last=ms;low++;}
   if(isLow!=was){edges++;was=isLow;}
   IOSleep(1);
  }
  N48LOG("s3resume: before the sleep: after the failed return the main hot-plug pin was low in %u of 3000 samples (first %u ms, last %u ms, %u edges), now 0x%08x",low,first,last,edges,dcn_rreg(&gDcn,gDcn.seg[2]+0x28f7));
 }
 const auto after=dpWantLink();
 const char*nameAfter=dp4k?dp4kLinkName(dp4kLinkState(),__atomic_load_n(&gDpLiveHz,__ATOMIC_ACQUIRE),lb1,sizeof(lb1)):dpWantLinkName(after);
 if(note)snprintf(note,cap,"return to 60 Hz rc %u (result %u), link \"%s\" -> \"%s\", %llu ms",rc,out.result,nameBefore,nameAfter,(unsigned long long)((::now_ns()-t0)/1000000ull));
 N48LOG("s3resume: before the sleep: return to 60 Hz rc %u (result %u), link \"%s\" -> \"%s\", %llu ms",rc,out.result,nameBefore,nameAfter,(unsigned long long)((::now_ns()-t0)/1000000ull));
 return rc;
}
void s3CursorTrace(const char*when){dpCursorDmubTrace(when);dp2CursorTrace(when);}   // 0.1.82; 0.1.133 + the second display's cursor
// The kext's stop path: no new tick, and a running one is joined. (After a successful op 6 stop is refused anyway.)
static volatile uint32_t gWsCleanBusy=0u;   // navi48_ws_close_clean.inc: its repeat thread is running (it ends early once gDpWantClosing is set)
void dpWantClose(){
 __atomic_store_n(&gDpWantClosing,1u,__ATOMIC_RELEASE);
 if(gDpWantCall)(void)thread_call_cancel_wait(gDpWantCall);
 for(uint32_t i=0;i<4000u&&__atomic_load_n(&gWsCleanBusy,__ATOMIC_ACQUIRE);i++)IOSleep(1);
}
bool dpHdrPendingSdrWhilePq(uint32_t slot,bool flag10){
 if(!gDcn.dev||!gDcn.armed||__atomic_load_n(&gHdrDead,__ATOMIC_ACQUIRE)||gHdrSdrUntil!=0ull)return false;
 if(gHdrOns<=gHdrOffs)return false;
 const bool slot10=flag10||(slot<3u&&gScanSlotFmt[slot]==10u);
 if(slot10&&!__atomic_load_n(&gScanFmtDead,__ATOMIC_ACQUIRE))return false;
 dcn41_dp_hdr_state hw{};
 if(dcn41_dp_hdr_read(&kHdrIo,&hw)!=0||!hw.gsp3_on||n48dphdr::is_sdr_notice(gHdrSdp))return false;
 n48dphdr::State st{};
 if(!dpHdrQuery(&st)||st.wanted!=0u||st.changedAtNs==0ull)return false;
 const uint64_t now=::now_ns();
 return now>=st.changedAtNs&&(now-st.changedAtNs)<750000000ull;
}
void zeroConsoleIfGraphical(uint64_t vramStart){
 if(!gDcn.dev||!gDcn.dev->bar0||!gScan.haveConsole||!gScan.consoleBytes||gScan.consoleMc<vramStart)return;
 char vbuf[8]{};
 if(PE_parse_boot_argn("-v",vbuf,sizeof(vbuf)))return;
 const uint64_t off=gScan.consoleMc-vramStart;
 if(off<=gDcn.dev->bar0Size&&gScan.consoleBytes<=gDcn.dev->bar0Size-off)
  amdgpu::bar0_memset_vram(*gDcn.dev,off,0,gScan.consoleBytes);
}
