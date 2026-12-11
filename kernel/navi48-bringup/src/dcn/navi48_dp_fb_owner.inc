// Kernel-only RDNA4FB handoff. Included in n48dcn before DP commit/link test.
// Existing console mappings are allowed ONLY because all private main BOs are
// checked disjoint from the provider's full immutable aperture. Full-BAR aliases
// from legacy experiments are rejected separately. No function writes hardware.
namespace {
struct DpFramebufferOwner {
 IOService *fb=nullptr;
 const OSSymbol *symbol=nullptr;
 const OSSymbol *cursorSymbol=nullptr;
 const OSSymbol *cursorMetaSymbol=nullptr;
 const OSSymbol *modeSymbol=nullptr;
 const OSSymbol *mode2Symbol=nullptr;
 n48fbw::Message request{};
 bool acquired=false;
 bool released60=false;
 // Option 4 (4c): with the second display as the target (dpprod::second()) there is no RDNA4FB handoff: the plane is instance 1's
 // surface A, which the aux framebuffer keeps owning, and its rate reaches macOS through the kernel's mode rows (op4 mode_state, 4b).
 // The owner is then VIRTUAL: it records the ranges it was given, answers ready / published / released for itself, and calls nothing.
 amdgpu::N1cDpRange virtRanges[3]{};uint32_t virtCount=0;
 bool virt()const{return dpprod::second();}
 bool virtBegin(const amdgpu::N1cDpRange*ranges,uint32_t count){
  if(!ranges||!count||count>3)return false;
  for(unsigned i=0;i<count;++i){if(!ranges[i].mc||!ranges[i].bytes)return false;virtRanges[i]=ranges[i];}
  virtCount=count;acquired=true;released60=false;return true;
 }
 bool healthy(){
  if(virt())return acquired&&!released60;
  if(!acquired||!fb||!symbol)return false;
  n48fbw::Message q=request,out{};q.op=n48fbw::Poll;
  return fb->callPlatformFunction(symbol,false,gDcn.owner,&q,&out,nullptr)==kIOReturnSuccess&&
   n48fbw::identity(request,out)&&out.held&&out.ready&&!out.closing&&!out.active;
 }
 bool begin(const amdgpu::N1cRef&ref,const n48dp_msg&token,uint32_t lease,uint64_t endUs){
  if(token.generation>UINT32_MAX)return false;
  amdgpu::N1cDpRange ranges[3]{};uint32_t count=0;
  if(dpprod::n1c_dp_protected_ranges(ref,token,ranges,&count)!=kIOReturnSuccess)return false;
  return beginRanges(ranges,count,(uint32_t)token.generation,lease,endUs);
 }
 // Snapshot path protects only the private destination; old user slots remain
 // pinned while their producer drains, but are no longer scanned after handoff.
 bool beginRanges(const amdgpu::N1cDpRange*ranges,uint32_t count,uint32_t generation,uint32_t lease,uint64_t endUs){
  if(virt())return !acquired&&lease&&virtBegin(ranges,count);
  if(fb||symbol||acquired||!gDcn.owner||!gDcn.dev||!lease)return false;
  auto*ctx=gDcn.owner->bringupContext();
  if(!ctx||ctx->dev!=gDcn.dev)return false;
  if(!ranges||!count||count>3||!generation)return false;
  request.version=n48fbw::Version;request.size=sizeof(request);request.op=n48fbw::Begin;
  request.lease=lease;request.generation=generation;request.count=count;
  for(unsigned i=0;i<count;++i){
   if(ranges[i].mc<ctx->gmc.vram_start)return false;
   const uint64_t off=ranges[i].mc-ctx->gmc.vram_start;
   if(off>gDcn.dev->bar0Size||ranges[i].bytes>gDcn.dev->bar0Size-off||
      off>UINT64_MAX-gDcn.dev->bar0Phys)return false;
   request.ranges[i]={gDcn.dev->bar0Phys+off,ranges[i].bytes};
   if(!n48fbw::valid(request.ranges[i]))return false;
  }
  // Select exactly one framebuffer under THIS PCI device; no global first match.
  auto*pci=gDcn.owner->getProvider();if(!pci)return false;
  OSIterator*it=pci->getChildIterator(gIOServicePlane);if(!it)return false;
  unsigned found=0;
  while(auto*o=it->getNextObject()){
   auto*s=OSDynamicCast(IOService,o);
   if(s&&s->metaCast("RDNA4FB")){++found;if(!fb){fb=s;fb->retain();}}
  }
  it->release();
  if(found!=1){if(fb){fb->release();fb=nullptr;}return false;}
  symbol=OSSymbol::withCString(N48_FB_WRITERS_FUNCTION);
  if(!symbol){fb->release();fb=nullptr;return false;}
  n48fbw::Message out{};
  for(unsigned n=0;n<100&&::now_ns()/1000ull<endUs;++n){
   const IOReturn rc=fb->callPlatformFunction(symbol,false,gDcn.owner,&request,&out,nullptr);
   if(rc==kIOReturnSuccess){
    // Even a malformed successful reply retains the object; never reopen it.
    acquired=true;return healthy();
   }
   if(rc!=kIOReturnNotReady||out.closing)break;
   IOSleep(1); // a cursor callback already admitted must finish before Begin
  }
  symbol->release();symbol=nullptr;fb->release();fb=nullptr;return false;
 }
 // roadmap-4k160 827 (D1b-2): ANOTHER round. The provider (RDNA4FB 0.0.6) accepts a second Begin from the same sibling after
 // ReleaseWriters (Released60) for the same lease and generation; the three private ranges may come in another order. An older
 // provider answers NotPermitted (its identity check), which is a refusal before anything was changed.
 bool beginRound(const amdgpu::N1cDpRange*ranges,uint32_t count,uint32_t generation,uint32_t lease,uint64_t endUs){
  if(virt())return acquired&&released60&&lease&&virtBegin(ranges,count);
  if(!fb||!symbol||!acquired||!released60||!gDcn.owner||!gDcn.dev||!lease||!releasedHealthy())return false;
  if(lease!=request.lease||generation!=request.generation||!ranges||!count||count>3)return false;
  auto*ctx=gDcn.owner->bringupContext();
  if(!ctx||ctx->dev!=gDcn.dev)return false;
  n48fbw::Message q{};
  q.version=n48fbw::Version;q.size=sizeof(q);q.op=n48fbw::Begin;q.lease=lease;q.generation=generation;q.count=count;
  for(unsigned i=0;i<count;++i){
   if(ranges[i].mc<ctx->gmc.vram_start)return false;
   const uint64_t off=ranges[i].mc-ctx->gmc.vram_start;
   if(off>gDcn.dev->bar0Size||ranges[i].bytes>gDcn.dev->bar0Size-off||off>UINT64_MAX-gDcn.dev->bar0Phys)return false;
   q.ranges[i]={gDcn.dev->bar0Phys+off,ranges[i].bytes};
   if(!n48fbw::valid(q.ranges[i]))return false;
  }
  n48fbw::Message out{};
  for(unsigned n=0;n<100&&::now_ns()/1000ull<endUs;++n){
   const IOReturn rc=fb->callPlatformFunction(symbol,false,gDcn.owner,&q,&out,nullptr);
   if(rc==kIOReturnSuccess){request=q;released60=false;return healthy();}
   if(rc!=kIOReturnNotReady||out.closing)break;
   IOSleep(1); // a cursor callback already admitted must finish before Begin
  }
  return false;
 }
 // Pull a coherent CPU copy only. A successful snapshot does NOT authorize
 // cursor register writes or prove that an image has reached either pipe.
 bool cursorSnapshot(n48cursor::Snapshot*out){
  if(virt())return false;   // the engine's cursor is not the second display's yet (4d)
  if(!out||!healthy())return false;
  if(!cursorSymbol)cursorSymbol=OSSymbol::withCString(N48_DP_CURSOR_FUNCTION);
  if(!cursorSymbol)return false;
  n48cursor::Request q;q.owner=request;
  const auto rc=fb->callPlatformFunction(cursorSymbol,false,gDcn.owner,&q,out,nullptr);
  return rc==kIOReturnSuccess&&out->version==n48cursor::Version&&out->size==sizeof(*out)&&
   out->frame.valid&&out->frame.sequence&&out->frame.imageSequence&&
   out->frame.imageSequence<=out->frame.sequence&&out->frame.width&&out->frame.height&&
   out->frame.width<=n48cursor::Side&&out->frame.height<=n48cursor::Side&&healthy();
 }
 bool contains(uint64_t mc,uint64_t bytes){
  if(virt()){
   if(!healthy()||!bytes)return false;
   for(unsigned i=0;i<virtCount;++i){const auto&r=virtRanges[i];if(mc>=r.mc&&mc-r.mc<=r.bytes&&bytes<=r.bytes-(mc-r.mc))return true;}
   return false;
  }
  if(!healthy()||!bytes||!gDcn.owner||!gDcn.dev)return false;
  auto*ctx=gDcn.owner->bringupContext();if(!ctx||mc<ctx->gmc.vram_start)return false;
  const uint64_t off=mc-ctx->gmc.vram_start;
  if(off>UINT64_MAX-gDcn.dev->bar0Phys)return false;
  const uint64_t phys=gDcn.dev->bar0Phys+off;
  for(unsigned i=0;i<request.count;++i){
   const auto&r=request.ranges[i];if(phys>=r.base&&phys-r.base<=r.bytes&&bytes<=r.bytes-(phys-r.base))return true;
  }
  return false;
 }
 bool modeReady(){
  if(virt())return healthy();
  if(!healthy())return false;
  if(!modeSymbol)modeSymbol=OSSymbol::withCString(N48_DP_MODE_FUNCTION);
  if(!modeSymbol)return false;
  n48dpmode::Request q{n48dpmode::Version,sizeof(q),n48dpmode::Check,0,request,0,0,0,0};
  n48dpmode::Reply reply{};
  return fb->callPlatformFunction(modeSymbol,false,gDcn.owner,&q,&reply,nullptr)==kIOReturnSuccess&&
   reply.version==n48dpmode::Version&&reply.size==sizeof(reply)&&reply.state==0u&&
   reply.milliHz==60000u&&healthy();
 }
 bool publish120(uint64_t measuredAtNs,uint64_t windowUs,uint32_t mainDelta,uint32_t hdmiDelta){
  if(virt())return healthy();
  if(!healthy())return false;
  if(!modeSymbol)modeSymbol=OSSymbol::withCString(N48_DP_MODE_FUNCTION);
  if(!modeSymbol)return false;
  n48dpmode::Request q{n48dpmode::Version,sizeof(q),n48dpmode::Publish,0,request,windowUs,measuredAtNs,mainDelta,hdmiDelta};
  n48dpmode::Reply reply{};
  return fb->callPlatformFunction(modeSymbol,false,gDcn.owner,&q,&reply,nullptr)==kIOReturnSuccess&&
   reply.version==n48dpmode::Version&&reply.size==sizeof(reply)&&reply.state==2u&&
   reply.milliHz==120000u&&healthy();
 }
 bool mode2Request(uint32_t op,n48dpmode2::Reply&reply,uint64_t stamp=0,uint64_t us=0,uint32_t main=0,uint32_t hdmi=0,uint32_t checkMilliHz=60000){
  if(virt())return false;   // never reached for the virtual owner: every caller below answers for itself first
  if(released60||!healthy())return false;
  if(!mode2Symbol)mode2Symbol=OSSymbol::withCString(N48_DP_MODE2_FUNCTION);
  if(!mode2Symbol)return false;
  n48dpmode2::Request q{};q.op=op;q.owner=request;
  // 835: the forward publish carries the pair rate (160000 or 120000).
  // 836: 835 put that remark at the END of this line's first statement and so commented out the four assignments after it: the
  // publish went out without its measurement, RDNA4FB refused it, and the first transition of the boot failed after the mode change
  // (live 835, 09:44: op 6 rc 3 at Publish, DP frozen). The measurement is back; tests/fb_owner_test.py pins every field.
  q.milliHz=op==n48dpmode2::Publish160?gDpPairHz*1000u:op==n48dpmode2::Check?checkMilliHz:60000;
  q.measuredAtNs=stamp;q.windowUs=us;q.mainDelta=main;q.hdmiDelta=hdmi;
  return fb->callPlatformFunction(mode2Symbol,false,gDcn.owner,&q,&reply,nullptr)==kIOReturnSuccess&&
   reply.version==n48dpmode2::Version&&reply.size==sizeof(reply)&&
   reply.milliHz==q.milliHz&&(op==n48dpmode2::ReleaseWriters||healthy());
 }
 bool mode160Ready(){if(virt())return healthy();n48dpmode2::Reply r{};return mode2Request(n48dpmode2::Check,r)&&r.state==n48dpmode2::Initial60;}
 // 835: "live at the high rate": the provider's published rate is the pair rate that went live (160000 or 120000; dp4k: gDpLiveHz * 1000).
 bool mode160Live(){if(virt())return healthy();n48dpmode2::Reply r{};return mode2Request(n48dpmode2::Check,r,0,0,0,0,(gDpLiveHz?gDpLiveHz*1000u:160000u))&&r.state==n48dpmode2::Live160;}
 bool cancelInitial60(bool retired,uint64_t stamp,uint64_t us,uint32_t main,uint32_t hdmi,uint64_t end){
  if(virt())return acquired;
  n48dpmode2::Reply r{};
  if(!mode2Request(retired?n48dpmode2::AbortRetired60:n48dpmode2::AbortUntouched60,r,stamp,us,main,hdmi))return false;
  return retired?(r.state==n48dpmode2::Returned60&&restoreOriginalCursor(end)):
   r.state==n48dpmode2::CursorRestored;
 }
 // roadmap-4k160 787: read-only Poll evidence for the pair_live diagnostic.
 // bit0 call ok, 1 identity, 2 held, 3 ready, 4 closing, 5 active, 6 acquired, 7 released60
 uint32_t pollBits(){
  if(virt())return (acquired?64u:0u)|(released60?128u:0u)|(acquired?(1u|2u|8u|(released60?0u:4u)):0u);
  uint32_t b=(acquired?64u:0u)|(released60?128u:0u);
  if(!acquired||!fb||!symbol)return b;
  n48fbw::Message q=request,out{};q.op=n48fbw::Poll;
  if(fb->callPlatformFunction(symbol,false,gDcn.owner,&q,&out,nullptr)!=kIOReturnSuccess)return b;
  return b|1u|(n48fbw::identity(request,out)?2u:0u)|(out.held?4u:0u)|(out.ready?8u:0u)|(out.closing?16u:0u)|(out.active?32u:0u);
 }
 uint32_t lastMode2Ok=0,lastMode2State=0xffffffffu,lastMode2Hz=0;
 bool releasedHealthy(){
  if(virt())return acquired&&released60;
  if(!released60||!fb||!symbol||!gDcn.owner)return false;
  n48fbw::Message q=request,out{};q.op=n48fbw::Poll;
  return fb->callPlatformFunction(symbol,false,gDcn.owner,&q,&out,nullptr)==kIOReturnSuccess&&
   n48fbw::identity(request,out)&&!out.held&&out.ready&&!out.closing;
 }
 bool publish160(uint64_t stamp,uint64_t us,uint32_t main,uint32_t hdmi){
  if(virt()){const bool ok=healthy();lastMode2Ok=ok;lastMode2State=ok?(uint32_t)n48dpmode2::Live160:0xffffffffu;lastMode2Hz=ok?gDpPairHz*1000u:0u;return ok;}
  n48dpmode2::Reply r{};r.state=0xffffffffu;r.milliHz=0;
  const bool ok=mode2Request(n48dpmode2::Publish160,r,stamp,us,main,hdmi);
  lastMode2Ok=ok;lastMode2State=r.state;lastMode2Hz=r.milliHz;
  return ok&&r.state==n48dpmode2::Live160;
 }
 bool publish60(uint64_t stamp,uint64_t us,uint32_t main,uint32_t hdmi){
  if(virt())return healthy();
  n48dpmode2::Reply r{};return mode2Request(n48dpmode2::Publish60,r,stamp,us,main,hdmi)&&r.state==n48dpmode2::Returned60;
 }
 bool restoreOriginalCursor(uint64_t endUs){
  if(virt())return ::now_ns()/1000<endUs;
  n48dpmode2::Reply r{};
  if(::now_ns()/1000>=endUs||!mode2Request(n48dpmode2::FreezeCursor,r)||r.state!=n48dpmode2::CursorFrozen||
     !mode2Request(n48dpmode2::RestoreCursor,r)||r.state!=n48dpmode2::CursorFrozen)return false;
  for(unsigned n=0;n<251&&::now_ns()/1000<endUs;n++){
   if(!mode2Request(n48dpmode2::PollCursor,r))return false;
   if(r.state==n48dpmode2::CursorRestored)return true;
   if(r.state!=n48dpmode2::CursorFrozen)return false;
   IOSleep(1); // no native, scan or provider lock held
  }
  return false;
 }
 bool releaseAfter60(){
  if(virt()){if(!healthy())return false;released60=true;return true;}
  n48dpmode2::Reply r{};if(!mode2Request(n48dpmode2::ReleaseWriters,r)||r.state!=n48dpmode2::Released60)return false;
  n48fbw::Message q=request,out{};q.op=n48fbw::Poll;
  if(fb->callPlatformFunction(symbol,false,gDcn.owner,&q,&out,nullptr)!=kIOReturnSuccess||
     !n48fbw::identity(request,out)||out.held||!out.ready||out.closing)return false;
  released60=true;return true;
 }
 void quarantine(){
  if(virt())return;
  if(!acquired||!fb||!gDcn.owner)return;
  if(!mode2Symbol)mode2Symbol=OSSymbol::withCString(N48_DP_MODE2_FUNCTION);
  if(!mode2Symbol)return;
  n48dpmode2::Request q{};q.op=n48dpmode2::Quarantine;q.owner=request;
  n48dpmode2::Reply r{};
  (void)fb->callPlatformFunction(mode2Symbol,false,gDcn.owner,&q,&r,nullptr);
 }
 // Deliberately no destructor/release/resume: owner is persistent until reboot.
 // Retaining objects is not a guarantee against forced PCI removal/power loss.
};
}
