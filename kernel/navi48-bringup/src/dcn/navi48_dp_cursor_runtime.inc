// Included after fb_owner and before linktest, inside n48dcn. CPU image buffers
// live in this persistent object, never on a kernel stack. Lock order here:
// cursor lock -> provider/native (released) -> gScan.lock. No path may call
// this module while holding gScan.lock. No automatic disable/restore on faults.
#include "dcn41_dp_cursor.h"
namespace {
// (Photoshop froze the 4K, 6 Dec 20:08) a WindowServer call held the display path 263 ms, the cursor's next look came after
// its 250 ms latch deadline and dcn41_dp_cursor_poll called that a hardware fault (error 9) -> DP producer paused -> frozen 4K picture.
// The deadline measures the hardware, not our scheduling: when the look itself is late (>100 ms since the previous one) the window
// restarts and the registers decide. Boot-arg navi48-curgrace=0 = the 0.1.141 behaviour.
static uint32_t gCursorLateGrace=0;
static bool cursorLateGraceOn(){
 static uint32_t cached=0;   // 0 unread, 1 on, 2 off
 if(!cached){uint32_t v=1;cached=(PE_parse_boot_argn("navi48-curgrace",&v,sizeof(v))&&v==0u)?2u:1u;}
 return cached==1u;
}
struct DpCursorRuntime {
 IOLock *lock=nullptr;
 DpFramebufferOwner *provider=nullptr;
 amdgpu::N1cRef ref{};n48dp_msg token{};
 amdgpu::N1cDpCursorStorage storage{};
 dcn41_dp_cursor hw{};
 n48cursor::Snapshot snapshot{};
 uint32_t pixels[n48cursor::Pixels*2]{};
 uint32_t generation=0,lease=0,source=n48cursor::SourceNone;
 uint64_t loadedImageSequence=0;uint32_t loadedWidth=0,loadedHeight=0;
 bool prepared=false,active=false,failed=false,metaSupported=true;
 // Test square (selector 36). While testUntilNs is ahead the pulled frame is replaced by a 64x64 square across the x1920 seam;
 // afterwards the real frames get seqBias added so the hardware sequence keeps rising (dcn41_dp_cursor_submit/move need seq > last).
 uint64_t testUntilNs=0,testSeq=0,seqBias=0;uint32_t testRuns=0;
 uint64_t cmCheckNs=0;   // 0.1.135
 uint64_t lastMoveNs=0,vrrUnstallSeq=0;uint32_t vrrUnstallFrame=0;
 // (second sleep of a boot) what the engine did, for the log only
 uint64_t ticks=0,steps=0,moves=0,submits=0,pullFails=0,metaPulls=0,fullPulls=0;uint32_t faults=0,faultWhy=0,faultState=0,faultError=0;
 static bool guard(void*v){
  auto&s=*static_cast<DpCursorRuntime*>(v);
  const bool owner=hdmiLeaseReady(s.lease)||((gScan.dpPair.live||gScan.dpOriginal.returning)&&gHdmiLease.presentation_owner(s.lease));
  return !s.failed&&s.provider&&gDcn.armed&&gDcn.dev&&gScan.acquired&&gScan.dpHold.held&&
   !gScan.dpHold.faulted&&gScan.gen==s.generation&&gScan.dpHold.generation==s.generation&&
   gScan.dpLeaseToken==s.lease&&!gScan.restoring&&!gScan.wantRestore&&!gScan.restoreFailed&&
   !__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&owner&&amdgpu::dal_hdmi_owned(s.lease);
 }
 static bool read(void*v,uint32_t seg,uint32_t off,uint32_t*out){
  auto&s=*static_cast<DpCursorRuntime*>(v);
  if(!out||!guard(v)||!dcn41_dp_cursor_mask(seg,off,false)||seg>=DCN41_NUM_SEGS)return false;
  const uint64_t a=(uint64_t)gDcn.seg[seg]+off;if(a>=gDcn.dev->rmmioSize/4)return false;
  // The engine's frame -> the hardware's (option 4: HUBP0 / CM_CUR0 / OTG0 are the 4K's HUBP1 / CM_CUR1 / OTG1 with the view on; identity off).
  if(gDpView.on&&amdgpu::gPortSwap.on)return false;
  const uint32_t h=n48view::hw_addr(gDpView,(uint32_t)a);if(h>=gDcn.dev->rmmioSize/4)return false;
  *out=n48view::engine_word(gDpView,(uint32_t)a,dcn_rreg(&gDcn,h));return *out!=UINT32_MAX&&!s.failed;
 }
 static bool write(void*v,uint32_t seg,uint32_t off,uint32_t value){
  auto&s=*static_cast<DpCursorRuntime*>(v);uint32_t before=0;
  const uint32_t mask=dcn41_dp_cursor_mask(seg,off,true),ro=dcn41_dp_cursor_status_mask(seg,off);
  if(!mask||!gScan.dpHold.touched||!read(v,seg,off,&before)||((before^value)&~(mask|ro))||(value&ro))return false;
  const uint32_t e=gDcn.seg[seg]+off,a=n48view::hw_addr(gDpView,e),hv=n48view::hw_word(gDpView,e,value);   // read() refused a stacked exchange
  if(!dcn41_allow_write(&gDcn.allow,a,hv,"dp120-cursor")||!guard(v))return false;
  s.hw.mutation_attempted=true;amdgpu::WREG32(*gDcn.dev,a,hv);return guard(v);
 }
 static void delay(void*,uint32_t us){IODelay(us);}
 // why: 1 provider / producer 2 hardware state 3 pull or ownership 4 split 5 upload 6 move or submit 7 generation 8 disable 9 retire 10 activate
 bool fault(uint32_t why=0){
  if(!faults){faultWhy=why;faultState=hw.state;faultError=hw.first_error;}
  ++faults;
  N48LOG("DP cursor: FAULT why %u (1 provider 2 hw state 3 pull/ownership 4 split 5 upload 6 move/submit 7 generation 8 disable 9 retire 10 activate); hw state %u first error %u active set %u sequence %llu; snapshot source %u ownership %u",
   why,hw.state,hw.first_error,hw.active_set,(unsigned long long)hw.sequence,snapshot.source,snapshot.ownership);
  failed=true;active=false;hw.state=5;
  if(gScan.lock){IOLockLock(gScan.lock);scan_pair_fault_locked(n48dppair::Fault::Readback);IOLockUnlock(gScan.lock);}
  n48dp_msg q=token,out{};q.fault=N48DP_F_GPU_UNKNOWN;
  (void)dpprod::n1c_dp_pause_control(ref,N48DP_FAULT,&q,&out,gDcn.owner);
  return false;
 }
 bool validSource()const{
  if(snapshot.source==n48cursor::LegacyHardware)
   return snapshot.hardwareReady==1u&&snapshot.hardwareMode==2u&&snapshot.oldMc&&
    snapshot.oldWidth&&snapshot.oldHeight&&snapshot.ownership==n48cursor::PrivateHardware;
  return snapshot.source==n48cursor::SoftwareIngress&&!snapshot.hardwareReady&&!snapshot.oldMc&&
   !snapshot.oldWidth&&!snapshot.oldHeight&&snapshot.hardwareMode==2u&&snapshot.ownership<=n48cursor::PrivateHardware;
 }
 bool pull(){
  if(!provider||!provider->healthy()||!provider->fb||!provider->cursorSymbol||!gDcn.owner||!gDcn.dev)return false;
  auto*ctx=gDcn.owner->bringupContext();if(!ctx||storage.range.mc<ctx->gmc.vram_start)return false;
  const uint64_t off=storage.range.mc-ctx->gmc.vram_start;
  if(off>gDcn.dev->bar0Size||storage.range.bytes>gDcn.dev->bar0Size-off||off>UINT64_MAX-gDcn.dev->bar0Phys)return false;
  n48cursor::Request q;q.owner=provider->request;q.storage={gDcn.dev->bar0Phys+off,storage.range.bytes};
  if(provider->fb->callPlatformFunction(provider->cursorSymbol,false,gDcn.owner,&q,&snapshot,nullptr)!=kIOReturnSuccess)return false;
  ++fullPulls;
  return snapshot.version==n48cursor::Version&&snapshot.size==sizeof(snapshot)&&validSource()&&
   snapshot.source==source&&snapshot.storageDisjoint&&!snapshot.reserved&&provider->healthy();
 }
 bool pullMeta(bool&pulledFull){
  pulledFull=false;
  if(!metaSupported){pulledFull=true;return pull();}
  if(!provider||!provider->healthy()||!provider->fb||!gDcn.owner||!gDcn.dev)return false;
  if(!provider->cursorMetaSymbol)provider->cursorMetaSymbol=OSSymbol::withCString(N48_DP_CURSOR_META_FUNCTION);
  if(!provider->cursorMetaSymbol){pulledFull=true;return pull();}
  auto*ctx=gDcn.owner->bringupContext();if(!ctx||storage.range.mc<ctx->gmc.vram_start)return false;
  const uint64_t off=storage.range.mc-ctx->gmc.vram_start;
  if(off>gDcn.dev->bar0Size||storage.range.bytes>gDcn.dev->bar0Size-off||off>UINT64_MAX-gDcn.dev->bar0Phys)return false;
  n48cursor::Request q;q.owner=provider->request;q.storage={gDcn.dev->bar0Phys+off,storage.range.bytes};
  n48cursor::MetaSnapshot m{};
  const IOReturn rc=provider->fb->callPlatformFunction(provider->cursorMetaSymbol,false,gDcn.owner,&q,&m,nullptr);
  if(rc==kIOReturnUnsupported){metaSupported=false;pulledFull=true;return pull();}
  if(rc!=kIOReturnSuccess||m.version!=n48cursor::Version||m.size!=sizeof(m)||
     m.source!=source||!m.storageDisjoint||m.reserved)return false;
  n48cursor::apply_meta(snapshot,m);
  ++metaPulls;
  return validSource()&&provider->healthy();
 }
 bool prepare(DpFramebufferOwner&fb,const amdgpu::N1cRef&r,const n48dp_msg&t,uint32_t l,uint32_t gen){
  if(prepared||provider||!gen||!l||!gScan.lock)return false;
  if(!lock)lock=IOLockAlloc();   // 827: a round reuses the lock of the finished one
  if(!lock)return false;IOLockLock(lock);
  provider=&fb;ref=r;token=t;lease=l;generation=gen;
  bool ok=fb.cursorSnapshot(&snapshot)&&validSource();
  if(ok)source=snapshot.source;
  ok=ok&&dpprod::n1c_dp_cursor_prepare(ref,token,&storage)==kIOReturnSuccess&&pull();
  uint64_t mc[4]{};for(unsigned i=0;i<4;i++)mc[i]=storage.range.mc+(uint64_t)i*65536u;
  if(ok){
   dcn41_dp_cursor_io io{this,read,write,guard,delay};
   // The final admitted legacy cursor callback may have a shadow update
   // awaiting VUPDATE. Only wait on that explicit pending bit, no retry writes.
   for(unsigned n=0;n<101;n++){
    IOLockLock(gScan.lock);uint32_t cm=0;
    ok=read(this,2,0xcf1u,&cm);
    const bool pending=ok&&(cm&0x10000u);
    if(ok&&!pending)ok=source==n48cursor::SoftwareIngress?
     dcn41_dp_cursor_capture_disabled(&hw,&io,mc):
     dcn41_dp_cursor_capture(&hw,&io,mc,snapshot.oldMc,snapshot.hardwareMode,snapshot.oldWidth,snapshot.oldHeight);
    IOLockUnlock(gScan.lock);
    if(!pending)break;
    ok=false;if(n<100)IOSleep(1);
   }
  }
  prepared=ok;IOLockUnlock(lock);return ok;
 }
 // roadmap-4k160 827 (D1b-2): the finished round retired both private engines (state 7) and the provider restored its own cursor.
 // Forget that round; the lock stays (the scanout ticker may be reading `active` under it). No hardware access.
 bool retiredForRound(){
  if(!lock)return false;IOLockLock(lock);
  const bool ok=prepared&&provider&&!active&&!failed&&hw.state==7&&hw.old_retired;
  IOLockUnlock(lock);return ok;
 }
 bool rearmRound(){
  if(!lock)return false;IOLockLock(lock);
  const bool ok=prepared&&provider&&!active&&!failed&&hw.state==7&&hw.old_retired;
  if(ok){
   provider=nullptr;ref={};token={};storage={};bzero(&hw,sizeof(hw));bzero(&snapshot,sizeof(snapshot));
   generation=lease=0;source=n48cursor::SourceNone;loadedImageSequence=0;loadedWidth=loadedHeight=0;
   lastMoveNs=0;vrrUnstallSeq=0;vrrUnstallFrame=0;
   prepared=false;
  }
  IOLockUnlock(lock);return ok;
 }
 // Called after the complete original configuration snapshot and after outer
 // mutation accounting, before main BLANK/STOP/ODM. Reads precede any write.
 bool disable(){
  if(!lock||!prepared||failed)return false;IOLockLock(lock);
  bool ok=provider->healthy()&&dpprod::n1c_dp_pause_drained(ref,token);
  if(ok){IOLockLock(gScan.lock);ok=dcn41_dp_cursor_disable_old(&hw,::now_ns()/1000u);IOLockUnlock(gScan.lock);}
  for(unsigned i=0;ok&&hw.state!=3&&i<251;i++){
   IOSleep(1);IOLockLock(gScan.lock);(void)dcn41_dp_cursor_poll(&hw,::now_ns()/1000u);IOLockUnlock(gScan.lock);ok=hw.state!=5;
  }
  ok=ok&&hw.old_retired&&hw.state==3;if(!ok)fault(8);IOLockUnlock(lock);return ok;
 }
 bool retireForReturn(uint64_t endUs){
  if(!lock||!prepared||failed)return false;IOLockLock(lock);
  // Close the asynchronous ticker before waiting. Keep all four image pins.
  active=false;
  bool ok=provider&&provider->healthy()&&
   dpprod::n1c_dp_frame_return_owned(ref,token)&&::now_ns()/1000u<endUs;
  for(unsigned n=0;ok&&hw.state==4&&n<251;n++){
   IOLockLock(gScan.lock);(void)dcn41_dp_cursor_poll(&hw,::now_ns()/1000u);IOLockUnlock(gScan.lock);
   ok=hw.state!=5&&::now_ns()/1000u<endUs;
   if(ok&&hw.state==4)IOSleep(1);
  }
  ok=ok&&hw.state==3;
  if(ok){IOLockLock(gScan.lock);ok=dcn41_dp_cursor_disable_private(&hw,::now_ns()/1000u);IOLockUnlock(gScan.lock);}
  for(unsigned n=0;ok&&hw.state==6&&n<251;n++){
   IOSleep(1);
   ok=::now_ns()/1000u<endUs&&provider->healthy()&&dpprod::n1c_dp_frame_return_owned(ref,token);
   if(ok){IOLockLock(gScan.lock);(void)dcn41_dp_cursor_poll(&hw,::now_ns()/1000u);IOLockUnlock(gScan.lock);ok=hw.state!=5;}
  }
  ok=ok&&hw.state==7&&::now_ns()/1000u<endUs;
  if(!ok)fault(9);IOLockUnlock(lock);return ok;
 }
 bool step(){ // caller holds cursor lock, no native/scan lock
  ++steps;
  {const uint64_t n=::now_ns();if(n-cmCheckNs>500000000ull){cmCheckNs=n;cursorCmFixMain();}}   // Twice a second, the 4K's CM_BYPASS
  if(failed||!provider->healthy()||!dpprod::n1c_dp_pause_drained(ref,token))return fault(1);
  IOLockLock(gScan.lock);
  {const uint64_t us=::now_ns()/1000u;   // See cursorLateGrace
   if((hw.state==2u||hw.state==4u||hw.state==6u)&&us>=hw.deadline_us&&hw.last_us&&us>hw.last_us&&us-hw.last_us>100000u&&cursorLateGraceOn()){
    const uint64_t gap=us-hw.last_us;hw.deadline_us=us+250000u;
    if(++gCursorLateGrace<=16u)N48LOG("DP cursor: late look (%llu ms since the last one, state %u): the 250 ms latch window restarts instead of a fault (%u this boot)",
     (unsigned long long)(gap/1000u),hw.state,gCursorLateGrace);}
   (void)dcn41_dp_cursor_poll(&hw,us);
   const uint32_t vrrPipe=gDpView.on?1u:0u;
   if(hw.state==4u&&!hw.position_only&&__atomic_load_n(&gVrrP[vrrPipe].on,__ATOMIC_ACQUIRE)){
    uint32_t curFrame=0;
    if(read(this,2u,0x1b4du,&curFrame)&&
       n48cursorpoll::should_vrr_unstall(hw.state,hw.position_only,true,hw.frame,curFrame,hw.sequence,vrrUnstallSeq,vrrUnstallFrame)){
     vrrUnstallSeq=hw.sequence;vrrUnstallFrame=curFrame&n48cursorpoll::kFrameMask;
     vrr_frame(vrrPipe);}}}
  IOLockUnlock(gScan.lock);
  if(hw.state==5)return fault(2);if(hw.state!=3)return true;
  bool pulledFull=false;
  if(!pullMeta(pulledFull)||snapshot.ownership!=n48cursor::PrivateHardware){++pullFails;return fault(3);}
  bool testActive=false;
  if(testUntilNs){
   auto&f=snapshot.frame;
   if(::now_ns()<testUntilNs){
    testActive=true;
    if(!testSeq)testSeq=hw.sequence+1u;
    for(unsigned j=0;j<n48cursor::Pixels;j++)f.pixels[j]=0;
    for(unsigned y=0;y<64u;y++)for(unsigned x=0;x<64u;x++)f.pixels[y*n48cursor::Side+x]=(x<4u||x>=60u||y<4u||y>=60u)?0xffffffffu:0xffff0000u;
    f.width=64;f.height=64;f.x=1888;f.y=1048;f.visible=1;f.valid=1;f.sequence=testSeq;f.imageSequence=testSeq;
   }else{testUntilNs=0;testSeq=0;seqBias=hw.sequence;loadedImageSequence=0;loadedWidth=loadedHeight=0;}
  }
  if(!testUntilNs&&seqBias){snapshot.frame.sequence+=seqBias;if(snapshot.frame.imageSequence)snapshot.frame.imageSequence+=seqBias;}
  if(snapshot.frame.sequence==hw.sequence)return true;
  const auto*fp=&snapshot.frame;
  if(!fp->valid||!fp->sequence||!fp->imageSequence||fp->imageSequence>fp->sequence||
     !fp->width||!fp->height||fp->width>n48cursor::Side||fp->height>n48cursor::Side||fp->visible>1u)return fault(4);
  bool moveOnly=n48cursorpoll::can_move_only(hw.active_set,loadedImageSequence,loadedWidth,loadedHeight,
   fp->imageSequence,fp->width,fp->height);
  // Fetch the 64 KiB pixel bitmap only when the cursor shape actually changed (or first upload).
  if(!moveOnly&&!pulledFull&&!testActive){
   if(!pull()||snapshot.ownership!=n48cursor::PrivateHardware){++pullFails;return fault(3);}
   if(!testUntilNs&&seqBias){snapshot.frame.sequence+=seqBias;if(snapshot.frame.imageSequence)snapshot.frame.imageSequence+=seqBias;}
   fp=&snapshot.frame;
   if(!fp->valid||!fp->sequence||!fp->imageSequence||fp->imageSequence>fp->sequence||
      !fp->width||!fp->height||fp->width>n48cursor::Side||fp->height>n48cursor::Side||fp->visible>1u)return fault(4);
  }
  const auto&f=*fp;
  n48cursorpoll::PipePlace pl[2]{};
  if(!n48cursorpoll::place_odm2(f.x,f.y,f.width,f.height,f.visible!=0u,pl))return fault(4);
  const unsigned set=moveOnly?hw.active_set:(hw.active_set==0u?1u:0u);dcn41_dp_cursor_image image[2]{};
  if(!moveOnly){
   for(unsigned j=0;j<n48cursor::Pixels;j++)pixels[j]=0;
   for(unsigned y=0;y<f.height;y++)for(unsigned x=0;x<f.width;x++)
    pixels[y*n48cursor::Side+x]=f.pixels[y*n48cursor::Side+x];
   memcpy(pixels+n48cursor::Pixels,pixels,n48cursor::Pixels*sizeof(uint32_t));
  }
  for(unsigned i=0;i<2;i++)
   image[i]={storage.range.mc+(uint64_t)(set*2u+i)*65536u,pl[i].x,pl[i].y,f.width,f.height,pl[i].visible,pl[i].hotX,pl[i].hotY};
  if(!moveOnly&&!dpprod::n1c_dp_cursor_upload(ref,token,storage,set,pixels))return fault(5);
  if(moveOnly)++moves;else ++submits;
  IOLockLock(gScan.lock);
  hw.pixel_khz=dpPairPixelKhz();
  const uint64_t nowNs=::now_ns();
  const bool ok=scan_pair_geometry_locked()&&(moveOnly?
   dcn41_dp_cursor_move(&hw,image,f.sequence,nowNs/1000u):
   dcn41_dp_cursor_submit(&hw,set,image,f.sequence,nowNs/1000u));
  if(ok&&!moveOnly){loadedImageSequence=f.imageSequence;loadedWidth=f.width;loadedHeight=f.height;}
  if(ok){lastMoveNs=nowNs;vrr_frame(gDpView.on?1u:0u);}   // A cursor change on a still desktop ends the stretched blank too
  IOLockUnlock(gScan.lock);return ok?true:fault(6);
 }
 bool activate(){
  if(!lock||!prepared||failed||!hw.old_retired)return false;IOLockLock(lock);
  bool ok=step();
  for(unsigned i=0;ok&&hw.state!=3&&i<251;i++){
   IOSleep(1);IOLockLock(gScan.lock);(void)dcn41_dp_cursor_poll(&hw,::now_ns()/1000u);IOLockUnlock(gScan.lock);ok=hw.state!=5;
  }
  ok=ok&&hw.state==3&&hw.sequence&&hw.active_set<2u;active=ok;
  if(!ok)fault(10);IOLockUnlock(lock);return ok;
 }
 bool testStart(uint64_t ms){   // 0.1.134
  if(!lock)return false;IOLockLock(lock);const bool ok=active&&!failed&&!testUntilNs;
  if(ok){testUntilNs=::now_ns()+ms*1000000ull;testSeq=0;++testRuns;}
  IOLockUnlock(lock);return ok;
 }
 bool tick(uint32_t gen,uint32_t*sleepMsOut=nullptr){
  if(!lock){if(sleepMsOut)*sleepMsOut=n48cursorpoll::kIdleMs;return true;}
  IOLockLock(lock);bool ok=!failed;++ticks;
  if(ok&&active)ok=gen==generation?step():fault(7);
  if(sleepMsOut)*sleepMsOut=n48cursorpoll::sleep_ms(true,active&&hw.state==4u,::now_ns(),lastMoveNs);
  IOLockUnlock(lock);return ok;
 }
 // Log only. The registers read are the cursor engine's own (HUBP0 / HUBP3 CURSOR0 0x679.. / 0x90d.., CM0 / CM3 cursor, OTG0 lock and
 // frame count), single reads inside the display ranges the S3 snapshot already reads; no write, no state change.
 void trace(const char*when){
  if(!lock){N48LOG("DP cursor trace [%s]: no engine yet (no round prepared a cursor in this boot)",when);return;}
  IOLockLock(lock);
  uint32_t r[2][10]{},c[2][4]{},o[4]{};bool have=false;
  if(gDcn.dev&&gScan.lock){
   static const uint32_t b[2]={0x679u,0x90du},m[2]={0xcf1u,0x1132u};
   IOLockLock(gScan.lock);
   for(unsigned i=0;i<2;i++){
    for(unsigned j=0;j<10;j++)r[i][j]=dcn_rreg(&gDcn,gDcn.seg[2]+b[i]+j);
    c[i][0]=dcn_rreg(&gDcn,gDcn.seg[2]+m[i]);c[i][1]=dcn_rreg(&gDcn,gDcn.seg[2]+m[i]+3u);
    c[i][2]=dcn_rreg(&gDcn,gDcn.seg[2]+m[i]+4u);c[i][3]=dcn_rreg(&gDcn,gDcn.seg[2]+m[i]+5u);
   }
   o[0]=dcn_rreg(&gDcn,gDcn.seg[2]+0x1b89u);o[1]=dcn_rreg(&gDcn,gDcn.seg[2]+0x1b9eu);o[2]=dcn_rreg(&gDcn,gDcn.seg[2]+0x1b4du);o[3]=dcn_rreg(&gDcn,gDcn.seg[2]+0x1b90u);
   IOLockUnlock(gScan.lock);have=true;
  }
  N48LOG("DP cursor trace [%s]: engine prepared %u active %u failed %u; hw state %u (3 idle 4 image pending 5 fault 7 retired) first error %u active set %u pending %u sequence %llu old retired %u captured-disabled %u cm %#x; ticks %llu steps %llu moves %llu submits %llu metaPulls %llu fullPulls %llu pull fails %llu; faults %u (first why %u hw state %u error %u)",
   when,(unsigned)prepared,(unsigned)active,(unsigned)failed,hw.state,hw.first_error,hw.active_set,hw.pending_set,(unsigned long long)hw.sequence,
   (unsigned)hw.old_retired,(unsigned)hw.captured_disabled,hw.cm_control,(unsigned long long)ticks,(unsigned long long)steps,(unsigned long long)moves,
   (unsigned long long)submits,(unsigned long long)metaPulls,(unsigned long long)fullPulls,(unsigned long long)pullFails,faults,faultWhy,faultState,faultError);
  N48LOG("DP cursor trace [%s]: snapshot source %u (1 legacy hardware 2 software) ownership %u (2 private hardware) hw-ready %u mode %u old %ux%u at %#llx; frame sequence %llu image %llu size %ux%u at %d,%d visible %u valid %u; loaded image %llu; storage %#llx; submitted L %#llx %u,%u %ux%u vis %u / R %#llx %u,%u %ux%u vis %u",
   when,snapshot.source,snapshot.ownership,snapshot.hardwareReady,snapshot.hardwareMode,snapshot.oldWidth,snapshot.oldHeight,(unsigned long long)snapshot.oldMc,
   (unsigned long long)snapshot.frame.sequence,(unsigned long long)snapshot.frame.imageSequence,snapshot.frame.width,snapshot.frame.height,(int)snapshot.frame.x,(int)snapshot.frame.y,
   snapshot.frame.visible,snapshot.frame.valid,(unsigned long long)loadedImageSequence,(unsigned long long)storage.range.mc,
   (unsigned long long)hw.submitted[0].mc,hw.submitted[0].x,hw.submitted[0].y,hw.submitted[0].width,hw.submitted[0].height,(unsigned)hw.submitted[0].visible,
   (unsigned long long)hw.submitted[1].mc,hw.submitted[1].x,hw.submitted[1].y,hw.submitted[1].width,hw.submitted[1].height,(unsigned)hw.submitted[1].visible);
  if(have)for(unsigned i=0;i<2;i++)
   N48LOG("DP cursor trace [%s]: pipe %u registers: control %08x address %08x:%08x size %08x position %08x hot %08x +6 %08x dst %08x +8 %08x +9 %08x; CM control %08x fp %08x %08x matrix %08x; OTG0 lock %08x +1b9e %08x frame %08x sel %08x",
    when,i?3u:0u,r[i][0],r[i][2],r[i][1],r[i][3],r[i][4],r[i][5],r[i][6],r[i][7],r[i][8],r[i][9],c[i][0],c[i][1],c[i][2],c[i][3],o[0],o[1],o[2],o[3]);
  IOLockUnlock(lock);
 }
};
static DpCursorRuntime gDpCursor;
}
// Called outside gScan.lock; normal pending/no-change counts as healthy.
static bool dpCursorPoll(uint32_t generation,uint32_t*sleepMsOut){return gDpCursor.tick(generation,sleepMsOut);}
