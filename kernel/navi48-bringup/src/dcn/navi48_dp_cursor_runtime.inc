// Included after fb_owner and before linktest, inside n48dcn. CPU image buffers
// live in this persistent object, never on a kernel stack. Lock order here:
// cursor lock -> provider/native (released) -> gScan.lock. No path may call
// this module while holding gScan.lock. No automatic disable/restore on faults.
#include "dcn41_dp_cursor.h"
namespace {
struct DpCursorRuntime {
 IOLock *lock=nullptr;
 DpFramebufferOwner *provider=nullptr;
 amdgpu::N1cRef ref{};n48dp_msg token{};
 amdgpu::N1cDpCursorStorage storage{};
 dcn41_dp_cursor hw{};
 n48cursor::Snapshot snapshot{};
 uint32_t pixels[n48cursor::Pixels*2]{};
 uint32_t generation=0,lease=0,source=n48cursor::SourceNone;
 uint64_t loadedImageSequence=0;n48cursor::Clip loadedClip[2]{};
 bool prepared=false,active=false,failed=false;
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
  *out=dcn_rreg(&gDcn,(uint32_t)a);return *out!=UINT32_MAX&&!s.failed;
 }
 static bool write(void*v,uint32_t seg,uint32_t off,uint32_t value){
  auto&s=*static_cast<DpCursorRuntime*>(v);uint32_t before=0;
  const uint32_t mask=dcn41_dp_cursor_mask(seg,off,true),ro=dcn41_dp_cursor_status_mask(seg,off);
  if(!mask||!gScan.dpHold.touched||!read(v,seg,off,&before)||((before^value)&~(mask|ro))||(value&ro))return false;
  const uint32_t a=gDcn.seg[seg]+off;
  if(!dcn41_allow_write(&gDcn.allow,a,value,"dp120-cursor")||!guard(v))return false;
  s.hw.mutation_attempted=true;amdgpu::WREG32(*gDcn.dev,a,value);return guard(v);
 }
 static void delay(void*,uint32_t us){IODelay(us);}
 bool fault(){
  failed=true;active=false;hw.state=5;
  if(gScan.lock){IOLockLock(gScan.lock);scan_pair_fault_locked(n48dppair::Fault::Readback);IOLockUnlock(gScan.lock);}
  n48dp_msg q=token,out{};q.fault=N48DP_F_GPU_UNKNOWN;
  (void)amdgpu::n1c_dp_pause_control(ref,N48DP_FAULT,&q,&out,gDcn.owner);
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
  return provider->fb->callPlatformFunction(provider->cursorSymbol,false,gDcn.owner,&q,&snapshot,nullptr)==kIOReturnSuccess&&
   snapshot.version==n48cursor::Version&&snapshot.size==sizeof(snapshot)&&validSource()&&
   snapshot.source==source&&snapshot.storageDisjoint&&!snapshot.reserved&&provider->healthy();
 }
 bool prepare(DpFramebufferOwner&fb,const amdgpu::N1cRef&r,const n48dp_msg&t,uint32_t l,uint32_t gen){
  if(prepared||provider||!gen||!l||!gScan.lock)return false;
  if(!lock)lock=IOLockAlloc();   // 827: a round reuses the lock of the finished one
  if(!lock)return false;IOLockLock(lock);
  provider=&fb;ref=r;token=t;lease=l;generation=gen;
  bool ok=fb.cursorSnapshot(&snapshot)&&validSource();
  if(ok)source=snapshot.source;
  ok=ok&&amdgpu::n1c_dp_cursor_prepare(ref,token,&storage)==kIOReturnSuccess&&pull();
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
   generation=lease=0;source=n48cursor::SourceNone;loadedImageSequence=0;loadedClip[0]=loadedClip[1]=n48cursor::Clip{};
   prepared=false;
  }
  IOLockUnlock(lock);return ok;
 }
 // Called after the complete original configuration snapshot and after outer
 // mutation accounting, before main BLANK/STOP/ODM. Reads precede any write.
 bool disable(){
  if(!lock||!prepared||failed)return false;IOLockLock(lock);
  bool ok=provider->healthy()&&amdgpu::n1c_dp_pause_drained(ref,token);
  if(ok){IOLockLock(gScan.lock);ok=dcn41_dp_cursor_disable_old(&hw,::now_ns()/1000u);IOLockUnlock(gScan.lock);}
  for(unsigned i=0;ok&&hw.state!=3&&i<251;i++){
   IOSleep(1);IOLockLock(gScan.lock);(void)dcn41_dp_cursor_poll(&hw,::now_ns()/1000u);IOLockUnlock(gScan.lock);ok=hw.state!=5;
  }
  ok=ok&&hw.old_retired&&hw.state==3;if(!ok)fault();IOLockUnlock(lock);return ok;
 }
 bool retireForReturn(uint64_t endUs){
  if(!lock||!prepared||failed)return false;IOLockLock(lock);
  // Close the asynchronous ticker before waiting. Keep all four image pins.
  active=false;
  bool ok=provider&&provider->healthy()&&
   amdgpu::n1c_dp_frame_return_owned(ref,token)&&::now_ns()/1000u<endUs;
  for(unsigned n=0;ok&&hw.state==4&&n<251;n++){
   IOLockLock(gScan.lock);(void)dcn41_dp_cursor_poll(&hw,::now_ns()/1000u);IOLockUnlock(gScan.lock);
   ok=hw.state!=5&&::now_ns()/1000u<endUs;
   if(ok&&hw.state==4)IOSleep(1);
  }
  ok=ok&&hw.state==3;
  if(ok){IOLockLock(gScan.lock);ok=dcn41_dp_cursor_disable_private(&hw,::now_ns()/1000u);IOLockUnlock(gScan.lock);}
  for(unsigned n=0;ok&&hw.state==6&&n<251;n++){
   IOSleep(1);
   ok=::now_ns()/1000u<endUs&&provider->healthy()&&amdgpu::n1c_dp_frame_return_owned(ref,token);
   if(ok){IOLockLock(gScan.lock);(void)dcn41_dp_cursor_poll(&hw,::now_ns()/1000u);IOLockUnlock(gScan.lock);ok=hw.state!=5;}
  }
  ok=ok&&hw.state==7&&::now_ns()/1000u<endUs;
  if(!ok)fault();IOLockUnlock(lock);return ok;
 }
 bool step(){ // caller holds cursor lock, no native/scan lock
  if(failed||!provider->healthy()||!amdgpu::n1c_dp_pause_drained(ref,token))return fault();
  IOLockLock(gScan.lock);(void)dcn41_dp_cursor_poll(&hw,::now_ns()/1000u);IOLockUnlock(gScan.lock);
  if(hw.state==5)return fault();if(hw.state!=3)return true;
  if(!pull()||snapshot.ownership!=n48cursor::PrivateHardware)return fault();if(snapshot.frame.sequence==hw.sequence)return true;
  n48cursor::Clip clip[2]{};if(!n48cursor::split(snapshot.frame,clip))return fault();
  bool moveOnly=hw.active_set<2u&&loadedImageSequence==snapshot.frame.imageSequence;
  for(unsigned i=0;i<2;i++)moveOnly=moveOnly&&clip[i].sourceX==loadedClip[i].sourceX&&
   clip[i].sourceY==loadedClip[i].sourceY&&clip[i].width==loadedClip[i].width&&clip[i].height==loadedClip[i].height;
  const unsigned set=moveOnly?hw.active_set:(hw.active_set==0u?1u:0u);dcn41_dp_cursor_image image[2]{};
  for(unsigned i=0;i<2;i++){
   uint32_t*dst=pixels+i*n48cursor::Pixels;const auto&c=clip[i];
   if(!moveOnly){for(unsigned j=0;j<n48cursor::Pixels;j++)dst[j]=0;
    for(unsigned y=0;y<c.height;y++)for(unsigned x=0;x<c.width;x++)
     dst[y*n48cursor::Side+x]=snapshot.frame.pixels[(y+c.sourceY)*n48cursor::Side+x+c.sourceX];}
   image[i]={storage.range.mc+(uint64_t)(set*2u+i)*65536u,c.x,c.y,c.visible?c.width:1u,c.visible?c.height:1u,c.visible};
  }
  if(!moveOnly&&!amdgpu::n1c_dp_cursor_upload(ref,token,storage,set,pixels))return fault();
  IOLockLock(gScan.lock);
  const bool ok=scan_pair_geometry_locked()&&(moveOnly?
   dcn41_dp_cursor_move(&hw,image,snapshot.frame.sequence,::now_ns()/1000u):
   dcn41_dp_cursor_submit(&hw,set,image,snapshot.frame.sequence,::now_ns()/1000u));
  if(ok&&!moveOnly){loadedImageSequence=snapshot.frame.imageSequence;loadedClip[0]=clip[0];loadedClip[1]=clip[1];}
  IOLockUnlock(gScan.lock);return ok?true:fault();
 }
 bool activate(){
  if(!lock||!prepared||failed||!hw.old_retired)return false;IOLockLock(lock);
  bool ok=step();
  for(unsigned i=0;ok&&hw.state!=3&&i<251;i++){
   IOSleep(1);IOLockLock(gScan.lock);(void)dcn41_dp_cursor_poll(&hw,::now_ns()/1000u);IOLockUnlock(gScan.lock);ok=hw.state!=5;
  }
  ok=ok&&hw.state==3&&hw.sequence&&hw.active_set<2u;active=ok;
  if(!ok)fault();IOLockUnlock(lock);return ok;
 }
 bool tick(uint32_t gen){
  if(!lock)return true;
  IOLockLock(lock);bool ok=!failed;
  if(ok&&active)ok=gen==generation?step():fault();
  IOLockUnlock(lock);return ok;
 }
};
static DpCursorRuntime gDpCursor;
}
// Called outside gScan.lock; normal pending/no-change counts as healthy.
static bool dpCursorPoll(uint32_t generation){return gDpCursor.tick(generation);}
