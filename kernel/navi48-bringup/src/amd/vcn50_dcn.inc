// VCN50-BEGIN
// gDpLtBusy is retained through the entire bracket. The idle DMUB transport
// keeps its flag and all ring pointers; VCN never borrows or moves its ring.
static uint32_t gV50DisplayToken=0;
// (boot-arg navi48-vcnrates bit 1, default on) the bracket also runs at the 120 and 144 Hz PAIR rates (835 / 837). Those are
// the same pair engine as 160 (targetHz 160, the same trial, lease, hold, ODM 2:1 + DSC stream), only the forward register table, the
// stream target and the pixel clock differ, and both clocks are LOWER than the proven 1404.37 MHz (1097.75 / 1277.4 MHz): they ask less
// of DCFCLK during the VCN window, the same argument as 0.0.998 for pipe 1. Every other check of the bracket (the capture's DTO, ODM and
// plane words, the frame checks of execute(), the second display rules) is unchanged and refuses on its own if a word differs.
static inline bool vcnPairLive(){
 const uint32_t hz=__atomic_load_n(&gDpLiveHz,__ATOMIC_ACQUIRE);
 if(dp4kActive())return hz>=100u&&hz==gDpPairHz&&dp4kFindHz(hz)!=nullptr;
 return hz==160u||((vcnRatesMask()&2u)&&(hz==120u||hz==144u)&&hz==gDpPairHz);
}
// The live raster of each pair rate: totals (vbl_raster: register + 1) and pixel clock from the forward tables
// (dcn41_dp160 / dp144_modeset_profile.h OTG totals 3936x2230 / 4000x2220, the DisplayID 4K120 4000x2287) and dpPairPixelKhz().
static inline bool vcnPairRaster(uint32_t ht,uint32_t vt,uint64_t hz){
 if(dp4kActive())return dp4kVcnRaster(ht,vt,hz);
 const uint32_t live=__atomic_load_n(&gDpLiveHz,__ATOMIC_ACQUIRE);
 if(live==160u)return ht==3936u&&vt==2230u&&hz==1404370000ull;
 if(live==144u)return ht==4000u&&vt==2220u&&hz==1277400000ull;
 if(live==120u)return ht==4000u&&vt==2287u&&hz==1097750000ull;
 return false;
}
static inline bool vcnPairMilliHz(uint64_t mhz){
 const uint32_t live=__atomic_load_n(&gDpLiveHz,__ATOMIC_ACQUIRE);
 return mhz>=uint64_t(live)*1000ull-1000ull&&mhz<=uint64_t(live)*1000ull+1000ull;
}
static uint32_t gV50RefuseStep=0;   // v5: which check of vcn50DisplayAcquire refused last (1..10 in source order, 0 = none)
static dcn41_dmub_ring*gV50Ring=nullptr;
static uint32_t gV50Wptr=0,gV50Rptr=0;
// VCN55-BEGIN
#include "vcn55_dcn.inc"
// VCN55-END
// VCN60-BEGIN
#include "vcn60_dcn.inc"
// VCN60-END
bool vcn50Candidate(){return n48vcn50::mode2()&&vcnPairLive();}   // was gDpLiveHz==160
bool vcn50DisplayOwned(uint32_t t){
 return t&&__atomic_load_n(&gV50DisplayToken,__ATOMIC_ACQUIRE)==t&&
  __atomic_load_n(&gDpLtBusy,__ATOMIC_ACQUIRE)&&__atomic_load_n(&gDmBusy,__ATOMIC_ACQUIRE)&&
  gV50Ring&&gV50Ring->wptr==gV50Wptr&&gV50Ring->rptr==gV50Rptr&&
// VCN55-BEGIN
  gV50Ring->submitted==gV50Ring->reported&&vcn55VariantOwned(t);
#if 0
// VCN55-END
  gV50Ring->submitted==gV50Ring->reported&&gHdmiLease.presentation_owner(t)&&amdgpu::dal_hdmi_owned(t);
// VCN55-BEGIN
#endif
// VCN55-END
}
n48vcnrt::Code vcn50DisplayAcquire(uint32_t&t,uint32_t&gen,uint64_t&cap){
 using n48vcnrt::Code;
 if(!n48vcn50::mode2()||!gDcn.dev||!gDcn.armed||!vcn50Candidate())return Code::HighRate;
 if(!n48psp::allowOuter(n48psp::Outer::Display)||!dpOperationAcquire())return Code::Round;
// VCN55-BEGIN
 auto refuse=[&](uint32_t step){__atomic_store_n(&gV50RefuseStep,step,__ATOMIC_RELEASE);vcn55Drop();__atomic_store_n(&gDpLtBusy,0u,__ATOMIC_RELEASE);return Code::Held;};   // v5: step
#if 0
// VCN55-END
 auto refuse=[&](){__atomic_store_n(&gDpLtBusy,0u,__ATOMIC_RELEASE);return Code::Held;};
// VCN55-BEGIN
#endif
// VCN55-END
// VCN55-BEGIN
 if(!n48vcn55::qualified(vcn55CurrentLayout()))return refuse(1u);
// VCN55-END
 auto&c=gDp160ClockConnection;auto&trial=gDp160Trial;
 if(modeTrialBusy()||__atomic_load_n(&gMtHoldAlive,__ATOMIC_ACQUIRE)||
    __atomic_load_n(&gMtWdAlive,__ATOMIC_ACQUIRE)||n48mt::ld(gMt.launching)||
    gTrialGate.phase()==1u||gDp160ForwardOwner||
    __atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE)!=2u||gDp160Cached.op!=6u||gDp160Cached.rc||
    gDp160Cached.result!=uint32_t(n48dp160::Result::Live)||!trial.live||!trial.movingActive||!trial.leaseTaken||trial.abort()||
    __atomic_load_n(&gDp160ReturnOperation,__ATOMIC_ACQUIRE)==1u||
    __atomic_load_n(&gDp160ReturnHardwareOperation,__ATOMIC_ACQUIRE)==1u||
    !c.prepared||c.failed||c.returning||c.desktopScanOpen||c.desktopHdmiOpen||c.desktopProviderOpen||
    c.report.state!=n48shared::State::Held||c.report.first!=n48shared::Fault::None||!c.lease.token||!c.lease.generation||!c.lease.epoch||
    c.lease.token!=trial.lease||c.lease.generation!=trial.gen||
    !gHdmiLease.presentation_owner(c.lease.token)||!amdgpu::dal_hdmi_owned(c.lease.token)||
    !__atomic_load_n(&gDmBusy,__ATOMIC_ACQUIRE))return refuse(2u);
 auto*ring=dp2e::ring_owner();if(!ring||ring!=&gDpTransport.ring)return refuse(3u);
 if(!scanDpPrivateHealthy(c.lease.generation,c.lease.token))return refuse(4u);
 IOLock*l=gScan.lock;if(!l)return refuse(5u);IOLockLock(l);
 const bool settled=!gScan.dpOriginal.returning&&!gScan.restoring&&!gScan.wantRestore&&!gScan.restoreFailed&&
  !__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&gScan.dpPair.live&&gScan.dpPrivateTable&&
  gScan.gen==c.lease.generation&&gScan.dpHold.generation==c.lease.generation&&
  gScan.dpLeaseToken==c.lease.token&&gScan.dpHold.held&&gScan.dpHold.touched&&!gScan.dpHold.faulted;
 IOLockUnlock(l);if(!settled)return refuse(6u);
 uint32_t otg=0,ht=0,vt=0;uint64_t hz=0;
 if(!vbl_raster(&otg,&ht,&vt,&hz)||otg||!ht||!vt)return refuse(7u);
// VCN55-BEGIN
 if(!vcnPairRaster(ht,vt,hz))return refuse(8u);   // was 3936 x 2230 at 1404.37 MHz only
// VCN55-END
 const auto mhz=hz*1000ull/(uint64_t(ht)*vt);if(!vcnPairMilliHz(mhz))return refuse(9u);   // was 159..161 Hz
// VCN55-BEGIN
 if(!vcn55Capture(c.lease.token))return refuse(10u);
// VCN55-END
 __atomic_store_n(&gV50RefuseStep,0u,__ATOMIC_RELEASE);   // v5
 t=c.lease.token;gen=c.lease.generation;cap=c.lease.epoch;
 gV50Ring=ring;gV50Wptr=ring->wptr;gV50Rptr=ring->rptr;
 __atomic_store_n(&gV50DisplayToken,t,__ATOMIC_RELEASE);return Code::Ok;
}
// v5: one word for the log of a refused re-power after a display change: step of the acquire (bits 24..31), step of
// vcn55Capture (16..23), the parked-predicate bits that are false / set (0..15, vcn55ParkedBits).
uint32_t vcn50RefuseInfo(){
 return (__atomic_load_n(&gV50RefuseStep,__ATOMIC_ACQUIRE)<<24)|((__atomic_load_n(&gV55CaptureStep,__ATOMIC_ACQUIRE)&0xffu)<<16)|
  (vcn55ParkedBits()&0xffffu);
}
// VCNYIELD: the VCN power bracket holds the display owner right now
bool vcnHoldsDisplay(){return __atomic_load_n(&gV50DisplayToken,__ATOMIC_ACQUIRE)!=0u;}
void vcn50DisplayRelease(){
 if(!__atomic_exchange_n(&gV50DisplayToken,0u,__ATOMIC_ACQ_REL))return;
// VCN55-BEGIN
 vcn55Drop();
// VCN55-END
 gV50Ring=nullptr;__atomic_store_n(&gDpLtBusy,0u,__ATOMIC_RELEASE);
}
bool vcn50Sample(n48vcn50::Evidence&e,bool measure){
 if(!gDcn.armed||!gDcn.dev||!gDcn.dev->rmmio||gDcn.dev->rmmioSize/4<=0x16e72u)return false;
// VCN60-BEGIN
 amdgpu::vcn60Evidence(e);
// VCN60-END
 e.timeUs=::now_ns()/1000ull;
// VCN55-BEGIN
 e.layout=uint32_t(gV55Layout);e.secondaryPipe=n48vcn55::pipe(gV55Layout);
 e.secondaryToken=__atomic_load_n(&gV55SecondaryToken,__ATOMIC_ACQUIRE);
 e.secondaryGeneration=e.secondaryToken?gV55ScanGeneration:0;e.secondarySession=e.secondaryToken?gV55ScanSession:0;
 e.frames1=0;e.frames2=0;
// VCN55-END
// VCN56-BEGIN
 e.steadyDid=n48vcn56::steadyDid(gV55Layout);e.steadyKHz=n48vcn56::steadyKHz(gV55Layout);
 e.powerCycleProven=n48vcn56::powerCycleProven(gV55Layout);
// VCN57-BEGIN
 amdgpu::vcn57Evidence(e);
// VCN57-END
// VCN56-END
 e.token=n48vcn50::token();e.epoch=n48vcn50::epoch();
 e.did=dcn_rreg(&gDcn,0x16e72u);e.khz=n48dal::dfs_did_ok(e.did)?n48dal::did_khz(4500000u,e.did):0;
 e.odm0=dcn_rreg(&gDcn,0x4f8au);e.odm2=dcn_rreg(&gDcn,0x4faau);
 if(e.odm0==UINT32_MAX||e.odm2==UINT32_MAX)return false;
 if(!measure)return true;
// VCN55-BEGIN
 const auto a=gDcn.seg[2]+DCN41_OTG_OTG_STATUS_FRAME_COUNT(0);
 const bool secondary=e.secondaryPipe!=UINT32_MAX;
 const auto b=secondary?gDcn.seg[2]+DCN41_OTG_OTG_STATUS_FRAME_COUNT(e.secondaryPipe):0u;
 const auto x=dcn_rreg(&gDcn,a),y=secondary?dcn_rreg(&gDcn,b):0u;const auto start=::now_ns()/1000ull;
 IOSleep(250);
 const auto xx=dcn_rreg(&gDcn,a),yy=secondary?dcn_rreg(&gDcn,b):0u;
 e.elapsedUs=uint32_t(::now_ns()/1000ull-start);e.frames0=(xx-x)&0xffffffu;
 const auto delta=(yy-y)&0xffffffu;
 if(e.secondaryPipe==1u)e.frames1=delta;else if(e.secondaryPipe==2u)e.frames2=delta;
 return n48vcn55::qualified(gV55Layout)&&x!=UINT32_MAX&&xx!=UINT32_MAX&&y!=UINT32_MAX&&yy!=UINT32_MAX&&
  n48vcn55::frames(e.frames0,e.elapsedUs,__atomic_load_n(&gDpLiveHz,__ATOMIC_ACQUIRE))&&   // The live pair rate (was 160)
 (!secondary||n48vcn55::frames(delta,e.elapsedUs,e.secondaryPipe==1u?vcn55Pipe1Hz():165u));   // Pipe 1 at its own rate
#if 0
// VCN55-END
 const auto a=gDcn.seg[2]+DCN41_OTG_OTG_STATUS_FRAME_COUNT(0);
 const auto b=gDcn.seg[2]+DCN41_OTG_OTG_STATUS_FRAME_COUNT(2);
 const auto x=dcn_rreg(&gDcn,a),y=dcn_rreg(&gDcn,b);const auto start=::now_ns()/1000ull;
 IOSleep(250);
 const auto xx=dcn_rreg(&gDcn,a),yy=dcn_rreg(&gDcn,b);
 e.elapsedUs=uint32_t(::now_ns()/1000ull-start);e.frames0=(xx-x)&0xffffffu;e.frames2=(yy-y)&0xffffffu;
 return x!=UINT32_MAX&&y!=UINT32_MAX&&xx!=UINT32_MAX&&yy!=UINT32_MAX&&e.elapsedUs>=250000&&
  e.elapsedUs<=1000000&&
  uint64_t(e.frames0)*1000000+2000000>=uint64_t(e.elapsedUs)*160&&
  uint64_t(e.frames0)*1000000<=uint64_t(e.elapsedUs)*160+2000000&&
  uint64_t(e.frames2)*1000000+2000000>=uint64_t(e.elapsedUs)*60&&
  uint64_t(e.frames2)*1000000<=uint64_t(e.elapsedUs)*60+2000000;
// VCN55-BEGIN
#endif
// VCN55-END
}
// VCN50-END
