#include "dcn41_dp_profile_dispatch.h"
// Included inside n48dcn after the HDMI adapters. Dormant: no selector, boot
// hook or set_mode entry calls this. One persistent owner retains all state.
#include "dcn41_dp_stop.h"
#include "dcn41_dp_source.h"
#include "dcn41_dp_pipeline.h"
#include "dcn41_dp_modeset.h"
#include "navi48_dp_bootproof.h"
#include "navi48_dp_ring_return.h"
#include "navi48_dmub_mode.h"
namespace {
// (S3 resume) hot-plug grace for the return to 60 Hz that runs before a system sleep. The monitor pulls its hot-plug line low
// for a moment a few ms after the 160 Hz link stops (0.1.31 / 0.1.41 / 0.1.42: stable rule 0x28f7 bit 8 = the main connector's
// hot-plug pin read 0 in one guard call, the return ended there). While the grace is on, a low reading of the two hot-plug rules is
// read again for up to 10 ms before it counts as a refusal; a real unplug stays low and is still refused.
volatile uint32_t gDpHpdGrace=0;
uint32_t gDpHpdGraceHits=0,gDpHpdGraceMisses=0,gDpHpdGraceMaxUs=0;
struct DpTransportProof {
 void *owner=nullptr;
 // Actual provider/native pause + allocation ownership; board, routing, AUX,
 // SSC and receiver policy are independently checked below, not supplied here.
 bool (*stillOwned)(void *)=nullptr;
 // Inter-stage proof includes the current producer/pins/group-latch state.
 bool (*modeStage)(void *,dcn41_dp_modeset_stage)=nullptr;
};
struct DpTransport {
 uint32_t dmubModeBound=0;   // roadmap-4k160 D4: n48dmubmode::Mode this transport adopted
 DpTransportProof proof{};
 uint32_t token=0,generation=0;
 uint64_t start=0,deadline=0,fbBase=0,ringVram=0;
 bool active=false,locked=false,touched=false,faulted=false;
 bool nonAuxWriteAttempted=false;
 bool transferredToReturn=false;
 uint32_t targetHz=120,boundTargetHz=0; // immutable after begin; separate generated160 executor
 IOService *bootFb=nullptr;OSData *bootRom=nullptr,*bootEdid=nullptr;
 // roadmap-4k160 E13: board identity from RDNA4FB's parsed ROM facts when no image is published.
 OSString *bootFacts=nullptr;bool romIdentity=false;
 static bool factsOf(IOService*fb,OSString**keep){
  if(!fb)return false;
  auto*image=OSDynamicCast(OSString,fb->getProperty("AtomBIOS,ImageName"));
  auto*rev=OSDynamicCast(OSNumber,fb->getProperty("AtomBIOS,FirmwareRevision"));
  auto*cap=OSDynamicCast(OSNumber,fb->getProperty("AtomBIOS,FirmwareCapability"));
  auto*cnt=OSDynamicCast(OSNumber,fb->getProperty("AtomBIOS,ConnectorCount"));
  auto*conn=OSDynamicCast(OSString,fb->getProperty("AtomBIOS,Connectors"));
  auto*src=OSDynamicCast(OSString,fb->getProperty("AtomBIOS,AcquisitionSource"));
  if(!image||!rev||!cap||!cnt||!conn||!src)return false;
  if(dp4kActive()){
   if(amdgpu::card_profile_for_device(0x7550)!=&amdgpu::card())return false;
   if(!image->getLength()||!rev->unsigned64BitValue()||!cnt->unsigned64BitValue()||!conn->getLength()||
      !n48dpboot::cstrEqual(src->getCStringNoCopy(),src->getLength(),n48dpboot::kFactSource))return false;
  }else{
   if(!n48dpboot::boardFacts(image->getCStringNoCopy(),image->getLength(),rev->unsigned64BitValue(),cap->unsigned64BitValue(),
      cnt->unsigned64BitValue(),conn->getCStringNoCopy(),conn->getLength(),src->getCStringNoCopy(),src->getLength()))return false;
  }
  if(keep){conn->retain();*keep=conn;}
  return true;
 }
 bool identityStable() const {
  if(romIdentity)return bootRom&&bootFb->getProperty("AtomBIOS,DiagnosticImage")==bootRom;
  return bootFacts&&!bootFb->getProperty("AtomBIOS,DiagnosticImage")&&
   bootFb->getProperty("AtomBIOS,Connectors")==bootFacts&&factsOf(bootFb,nullptr);
 }
 bool localQualified=false,receiverQualified=false;
 uint32_t bootProofFailure=0; // 1 provider/image,2 route/pinmux,3 receiver/AUX
 uint32_t crWaitUs=0,eqWaitUs=0;
 dcn41_dev device{};dcn41_dmub_state observed{};dcn41_dmub_ring ring{};
 dcn41_dp_phy phy{};dcn41_dp_link link{};dcn41_dp_stop stop{};
 dcn41_dp_source source{};dcn41_dp_stream stream{};dcn41_dp_pipeline pipeline{};
 dcn41_dp_modeset modes{};
 bool executingMode=false,capturing=false;dcn41_dp_modeset_stage executorStage=DCN41_DP_MS_STAGE_COUNT;
 // 702: CPU-only first write-refusal evidence; no diagnostic MMIO reads.
 bool modePriorValid=false,modeWriteFailureLogged=false,lastWriteAbsIssued=false;
 unsigned lastWriteAbsReason=0;
 uint32_t modePriorSegment=0,modePriorOffset=0,modePriorValue=0;
 // 703: latch only the first adapter refusal during stopMain. No diagnostic
 // reads, time queries or logging inside the guarded transport/polling path.
 bool stopDiagnosing=false,stopDiagLogged=false;
 unsigned stopAdapterReason=0;
 uint64_t stopDiagAddress=0,stopDiagExpected=0,stopDiagObserved=0;
 enum StopAdapterReason : unsigned {
  StopState=1,StopFault,StopDeadline,StopDevice,StopLatched,StopClosing,
  StopTrialBusy,StopHoldAlive,StopWatchdogAlive,StopLease,StopBuffers,
  StopScanHold,StopOwnerMissing,StopOwnerLost,StopProvider,StopRuleAddress,StopRule,
  StopReadRange=20,StopReadAllOnes,StopWriteAllow,StopMutation,
  StopRingReadAddress=30,StopRingWriteAddress,StopRingWritePointer,
  StopMemoryOffset=40,StopMemoryRead,StopReceiver,StopMemoryWindow,StopMemoryWrite,
  StopConsumedNext=50,StopConsumedCapacity,StopConsumedUntouched,
  StopConsumedRptr,StopConsumedWptr,StopConsumedWrite,StopConsumedRead,StopConsumedMismatch,
  StopPreflight=60,StopNextStage,StopDelaySize,StopDelayBudget,
  StopReadContract,StopWriteContract,StopMarkScan,StopMarkLease
 };
 // (measurement, no behaviour change) where a guard's time goes and when the first real refusal came. Kernel 0.1.21 ran
 // this path ~35 % slower than 0.1.20 with machine-identical code (stop checks 2.6 ms against 1.9 ms; 0.1.10: 0.9 ms) and the
 // 160 Hz round then lost the main monitor's hot-plug pin in 4 of 5 boots. Sums only (now_ns at six points of a guard, ~2 % of
 // its time); logged at three existing log sites, never inside the polling path.
 struct GuardProf{uint64_t n=0,ns[6]={};uint64_t firstRejectNs=0,firstAddress=0,firstObserved=0;unsigned firstReason=0;} prof;
 void logGuardProf(const char*where){
  const uint64_t n=prof.n?prof.n:1,nowUs=::now_ns()/1000ull;
  N48LOG("DP guard profile (%s): %llu guards; ns per guard: state+lease %llu, buffers %llu, scan hold %llu, owner %llu, local %llu (of it the %u rule reads %llu); %llu us since the transport began; first refusal: reason %u address %#llx observed %#llx at %llu us",
   where,(unsigned long long)prof.n,(unsigned long long)(prof.ns[0]/n),(unsigned long long)(prof.ns[1]/n),(unsigned long long)(prof.ns[2]/n),
   (unsigned long long)(prof.ns[3]/n),(unsigned long long)(prof.ns[4]/n),(unsigned)(sizeof(n48dpboot::stable)/sizeof(n48dpboot::stable[0])),(unsigned long long)(prof.ns[5]/n),
   (unsigned long long)(nowUs>=start?nowUs-start:0),prof.firstReason,(unsigned long long)prof.firstAddress,(unsigned long long)prof.firstObserved,
   (unsigned long long)(prof.firstRejectNs/1000ull>=start?prof.firstRejectNs/1000ull-start:0));
 }
 bool stopReject(unsigned reason,uint64_t address=0,uint64_t expected=0,uint64_t observedValue=0){
  if(!prof.firstReason&&reason>=StopLease&&reason<=StopRule){prof.firstReason=reason;prof.firstRejectNs=::now_ns();prof.firstAddress=address;prof.firstObserved=observedValue;}
  if(stopDiagnosing&&!stopAdapterReason){
   stopAdapterReason=reason;stopDiagAddress=address;
   stopDiagExpected=expected;stopDiagObserved=observedValue;
  }
  return false;
 }
 bool stopFailure(unsigned reason,uint64_t address=0,uint64_t expected=0,uint64_t observedValue=0){
  stopReject(reason,address,expected,observedValue);return fail();
 }
 static uint64_t clock(void *) {return ::now_ns()/1000ull;}
 bool guard() {
  const uint64_t t0=::now_ns(),n=t0/1000ull;
  if(!active||!locked||transferredToReturn||boundTargetHz!=targetHz)return stopReject(StopState);
  if(faulted||phy.poisoned||link.aux.poisoned||stream.faulted||
     pipeline.faulted||modes.faulted||gHdmiDmState.poisoned)return stopReject(StopFault);
  if(n<start||n>=deadline)return stopReject(StopDeadline,start,deadline,n);
  if(!gDcn.dev||!gDcn.armed)return stopReject(StopDevice);
  // Option 4: with the engine view on, the firmware commands the engine builds (PHY / hot-plug of "connector 1") must name the 4K's
  // connector too (dcn41_dmub_set_port): otherwise a transmitter command would reach the firmware's display. Every step passes here.
  if(gDpView.on&&(dcn41_dmub_port()!=gDpView.port||amdgpu::gPortSwap.on))return stopReject(StopState);
  if(!dm_latched_on())return stopReject(StopLatched);
  if(__atomic_load_n(&gTrialClosing,__ATOMIC_ACQUIRE))return stopReject(StopClosing);
  if(__atomic_load_n(&gMt.busy,__ATOMIC_ACQUIRE))return stopReject(StopTrialBusy);
  if(__atomic_load_n(&gMtHoldAlive,__ATOMIC_ACQUIRE))return stopReject(StopHoldAlive);
  if(__atomic_load_n(&gMtWdAlive,__ATOMIC_ACQUIRE))return stopReject(StopWatchdogAlive);
  if(!hdmiLeaseReady(token))return stopReject(StopLease);
  const uint64_t t1=::now_ns();
  if(!hdmiBuffersValidate(token))return stopReject(StopBuffers);
  const uint64_t t2=::now_ns();
  if(!dpprod::scanDpHoldHealthy(generation))return stopReject(StopScanHold);
  const uint64_t t3=::now_ns();
  if(!proof.stillOwned)return stopReject(StopOwnerMissing);
  if(!proof.stillOwned(proof.owner))return stopReject(StopOwnerLost);
  const uint64_t t4=::now_ns();
  const bool ok=!localQualified||localStable();
  const uint64_t t5=::now_ns();
  prof.n++;prof.ns[0]+=t1-t0;prof.ns[1]+=t2-t1;prof.ns[2]+=t3-t2;prof.ns[3]+=t4-t3;prof.ns[4]+=t5-t4;
  return ok;
 }
 bool rawRule(const n48dpboot::Rule&r){
  uint32_t a;if(!absolute(2,r.off,a))return stopReject(StopRuleAddress,r.off);
  uint32_t value=dpvRead(a);   // stage 5: the rule is the engine's (connector 1): through the view, as route_ready reads it
  if(n48dpboot::rule(r,value))return true;
  if((r.off==0x28f7u||r.off==0x1762u)&&__atomic_load_n(&gDpHpdGrace,__ATOMIC_ACQUIRE)){
   const uint64_t t0=::now_ns();
   for(unsigned i=0;i<100u;i++){
    IODelay(100);value=dpvRead(a);
    if(n48dpboot::rule(r,value)){
     const uint32_t us=(uint32_t)((::now_ns()-t0)/1000ull);
     gDpHpdGraceHits++;if(us>gDpHpdGraceMaxUs)gDpHpdGraceMaxUs=us;
     return true;
    }
   }
   gDpHpdGraceMisses++;
  }
  return stopReject(StopRule,r.off,r.value,value);
 }
 bool localStable(){
  if(!bootFb||!bootEdid||!gDcn.owner||bootFb->getProvider()!=gDcn.owner->getProvider()||
     !identityStable()||bootFb->getProperty(dpvEdidKey())!=bootEdid)return stopReject(StopProvider);
  const uint64_t tr=::now_ns();
  for(const auto&r:n48dpboot::stable)if(!rawRule(r))return false;
  prof.ns[5]+=::now_ns()-tr;
  return true;
 }
 bool qualifyLocal(){
  bootProofFailure=1;
  if(!gDcn.owner||!gDcn.owner->getProvider())return false;
  auto*pci=gDcn.owner->getProvider();auto*it=pci->getChildIterator(gIOServicePlane);if(!it)return false;
  unsigned count=0;
  while(auto*o=it->getNextObject())if(auto*s=OSDynamicCast(IOService,o)){
   if(s->metaCast("RDNA4FB")){++count;if(!bootFb){bootFb=s;bootFb->retain();}}
  }
  it->release();if(count!=1||!bootFb)return false;
  // Properties are immutable startup exports of the actual same-PCI provider.
  // No ROM mapping/config write and no EDID probe is performed by this step.
  auto*rom=bootFb->copyProperty("AtomBIOS,DiagnosticImage");
  auto*edid=bootFb->copyProperty(dpvEdidKey());
  bootRom=OSDynamicCast(OSData,rom);bootEdid=OSDynamicCast(OSData,edid);
  if(rom&&!bootRom)rom->release();if(edid&&!bootEdid)edid->release();
  if(bootRom){
   if(dp4kActive()){if(amdgpu::card_profile_for_device(0x7550)!=&amdgpu::card())return false;}
   else if(!n48dpboot::board((const uint8_t*)bootRom->getBytesNoCopy(),bootRom->getLength()))return false;
   romIdentity=true;
  }else{
   // E13: no published image -> the exact parsed facts of the same ROM (see n48dpboot::boardFacts).
   romIdentity=false;if(!factsOf(bootFb,&bootFacts))return false;
  }
  if(!bootEdid||(dp4kActive()?!dp4kEdidMatch((const uint8_t*)bootEdid->getBytesNoCopy(),bootEdid->getLength())
                              :!n48dpboot::sinkIdentity((const uint8_t*)bootEdid->getBytesNoCopy(),bootEdid->getLength())))return false;
  bootProofFailure=2;
  if(!localStable())return false;
  for(const auto&r:n48dpboot::initial)if(!rawRule(r))return false;
  localQualified=true;bootProofFailure=0;return guard();
 }
 bool fail() {
  faulted=true;
  if(touched){phy.poisoned=true;gHdmiDmState.poisoned=true;dpprod::scanDpHoldFault(generation);}
  return false;
 }
 bool mutation() {
  if(!guard())return fail();
  if(!touched){
   // Mark retention before the first attempted MMIO or ring-memory write.
   touched=true;
   if(!dpprod::scanDpHoldMarkMutation(generation))return stopFailure(StopMarkScan);
   if(!hdmiLeaseMutating(token))return stopFailure(StopMarkLease);
  }
  return true;
 }
 static bool healthy(void *v){return static_cast<DpTransport*>(v)->guard();}
 static bool delay(void *v,uint32_t us){
  auto&s=*static_cast<DpTransport*>(v);
  if(!s.guard())return s.fail();
  if(us>64000)return s.stopFailure(StopDelaySize,0,64000,us);
  const uint64_t n=clock(v);if(us>=s.deadline-n)return s.stopFailure(StopDelayBudget,n,s.deadline,us);
  dcn_udelay(nullptr,us);return s.guard()||s.fail();
 }
 static void delayVoid(void*v,uint32_t us){(void)delay(v,us);}
 static bool auxReg(uint32_t a,bool writing){
  return a==0x16cf||a==0x16d0||a==0x16d1||a==0x16d4||
   (!writing&&(a==0x16ce||a==0x16d2));
 }
 static bool displayReg(uint32_t a,bool writing){
  return dcn41_dp_stop_register(a,writing)||dcn41_dp_source_register(a,writing)||
   dcn41_dp_stream_register(a,writing)||auxReg(a,writing);
 }
 bool absolute(uint32_t seg,uint32_t off,uint32_t &a){
  if(seg<1||seg>3||off>0xffffu||!gDcn.dev)return false;
  uint64_t sum=(uint64_t)gDcn.seg[seg]+off;
  if(sum>=gDcn.dev->rmmioSize/4)return false;a=(uint32_t)sum;return true;
 }
 bool readAbs(uint32_t a,uint32_t&v){
  if(!guard())return fail();
  if(a>=gDcn.dev->rmmioSize/4)return stopFailure(StopReadRange,a);
  // `a` is in the engine's frame; the view (off = identity) names the register and the word the hardware really has.
  if(gDpView.on&&amdgpu::gPortSwap.on)return stopFailure(StopReadRange,a);   // two connector exchanges must never stack
  const uint32_t h=n48view::hw_addr(gDpView,a);
  if(h>=gDcn.dev->rmmioSize/4)return stopFailure(StopReadRange,h);
  v=n48view::engine_word(gDpView,a,dcn_rreg(&gDcn,h));
  if(v==0xffffffffu)return stopFailure(StopReadAllOnes,a,0,v);
  return guard()?true:fail();
 }
 bool writeAbs(uint32_t a,uint32_t v){
  lastWriteAbsReason=0;lastWriteAbsIssued=false;
  if(!guard()){lastWriteAbsReason=1;return fail();}
  if(!dcn41_allow_write(&gDcn.allow,a,v,"dp120-private")){lastWriteAbsReason=2;return stopFailure(StopWriteAllow,a,v);}
  if(!mutation()){lastWriteAbsReason=3;return stopFailure(StopMutation,a,v);}
  if(a<gDcn.seg[2]||!auxReg(a-gDcn.seg[2],true))nonAuxWriteAttempted=true;
  if(gDpView.on&&amdgpu::gPortSwap.on)return stopFailure(StopWriteAllow,a,v);   // two connector exchanges must never stack
  // The allow list and the engine's contract are in the engine's frame (`a`); the hardware gets the view's register and word.
  lastWriteAbsIssued=true;amdgpu::WREG32(*gDcn.dev,n48view::hw_addr(gDpView,a),n48view::hw_word(gDpView,a,v));
  if(!guard()){lastWriteAbsReason=4;return fail();}
  return true;
 }
 static bool read(void*v,uint32_t off,uint32_t*out){
  auto&s=*static_cast<DpTransport*>(v);uint32_t a;
  return out&&displayReg(off,false)&&s.absolute(2,off,a)?s.readAbs(a,*out):s.stopFailure(StopReadContract,off);
 }
 static bool write(void*v,uint32_t off,uint32_t value){
  auto&s=*static_cast<DpTransport*>(v);uint32_t a;
  if(!s.localQualified||(!s.receiverQualified&&!auxReg(off,true)))return s.stopFailure(StopWriteContract,off,value);
  return displayReg(off,true)&&s.absolute(2,off,a)?s.writeAbs(a,value):s.stopFailure(StopWriteContract,off,value);
 }
 static bool probeReg(uint32_t off){
  switch(off){
  case DCN41_DMCUB_CNTL:case DCN41_DMCUB_CNTL2:case DCN41_DMCUB_SEC_CNTL:
  case DCN41_DMCUB_SCRATCH0:case DCN41_DMCUB_SCRATCH7:case DCN41_DMCUB_SCRATCH14:case DCN41_DMCUB_SCRATCH15:
  case DCN41_DMCUB_GPINT_DATAIN1:case DCN41_DMCUB_UNDEFINED_ADDRESS_FAULT_ADDR:
  case DCN41_DMCUB_INBOX1_BASE_ADDRESS:case DCN41_DMCUB_INBOX1_SIZE:case DCN41_DMCUB_INBOX1_WPTR:case DCN41_DMCUB_INBOX1_RPTR:
  case DCN41_DMCUB_OUTBOX1_BASE_ADDRESS:case DCN41_DMCUB_OUTBOX1_SIZE:case DCN41_DMCUB_OUTBOX1_WPTR:case DCN41_DMCUB_OUTBOX1_RPTR:
  case DCN41_DMCUB_REGION3_CW4_OFFSET:case DCN41_DMCUB_REGION3_CW4_OFFSET_HIGH:case DCN41_DMCUB_REGION3_CW4_BASE_ADDRESS:case DCN41_DMCUB_REGION3_CW4_TOP_ADDRESS:
  case DCN41_DMCUB_REGION4_OFFSET:case DCN41_DMCUB_REGION4_OFFSET_HIGH:case DCN41_DMCUB_REGION4_TOP_ADDRESS:
  case DCN41_DCN_VM_FB_LOCATION_BASE:case DCN41_DCN_VM_FB_LOCATION_TOP:case DCN41_DCN_VM_FB_OFFSET:return true;
  default:return false;}
 }
 static uint32_t ringReadReg(void*v,uint32_t a){
  auto&s=*static_cast<DpTransport*>(v);uint32_t val=0xffffffffu;
  if(a<gDcn.seg[2]||!probeReg(a-gDcn.seg[2]))s.stopFailure(StopRingReadAddress,a);
  else if(!s.readAbs(a,val))s.fail();
  return s.faulted?0xffffffffu:val;
 }
 static void ringWriteReg(void*v,uint32_t a,uint32_t val){
  auto&s=*static_cast<DpTransport*>(v);
  if(a!=gDcn.seg[2]+DCN41_DMCUB_INBOX1_WPTR)s.stopFailure(StopRingWriteAddress,a);
  // 832: exactly the next pointer of the bound firmware's protocol (wraps to 0 at capacity in DAL mode only)
  else if(val!=n48dpringreturn::next_wptr(s.dmubModeBound,s.ring.capacity,s.ring.wptr))
   s.stopFailure(StopRingWritePointer,a,n48dpringreturn::next_wptr(s.dmubModeBound,s.ring.capacity,s.ring.wptr),val);
  else if(!s.writeAbs(a,val))s.fail();
 }
 bool memoryOffset(uint64_t gpu,uint64_t &off){
  if(gpu<ring.ring_addr||(gpu-ring.ring_addr)%4||gpu-ring.ring_addr>ring.capacity-4||gpu<fbBase)return false;
  off=gpu-fbBase;
  return off<=gDcn.dev->vramSizeBytes&&gDcn.dev->vramSizeBytes-off>=4;
 }
 static uint32_t memoryRead(void*v,uint64_t gpu){
  auto&s=*static_cast<DpTransport*>(v);uint32_t val=0xffffffffu;uint64_t off;
  if(!s.guard())s.fail();
  else if(!s.memoryOffset(gpu,off))s.stopFailure(StopMemoryOffset,gpu);
  else if(!navi48_vram_read_mm(off,&val,1))s.stopFailure(StopMemoryRead,gpu);
  else if(!s.guard())s.fail();
  return s.faulted?0xffffffffu:val;
 }
 static void memoryWrite(void*v,uint64_t gpu,uint32_t value){
  auto&s=*static_cast<DpTransport*>(v);uint64_t off;
  if(!s.receiverQualified)s.stopFailure(StopReceiver,gpu);
  else if(!s.guard())s.fail();
  else if(gpu<s.ring.ring_addr+s.ring.wptr||gpu-s.ring.ring_addr-s.ring.wptr>=64)s.stopFailure(StopMemoryWindow,gpu);
  else if(!s.memoryOffset(gpu,off))s.stopFailure(StopMemoryOffset,gpu);
  else if(!s.mutation())s.stopFailure(StopMutation,gpu);
  else if(!navi48_vram_write_mm(off,&value,1))s.stopFailure(StopMemoryWrite,gpu,value);
  else if(!s.guard())s.fail();
 }
 static bool consumed(void*v,uint32_t old,uint32_t next){
  auto&s=*static_cast<DpTransport*>(v);
  uint32_t vals[3]={N48DM_VAR_CMDSIZE_VALUE,old,next},back[3]={};
  if(next!=n48dpringreturn::next_wptr(s.dmubModeBound,s.ring.capacity,old))   // 832: old + 64, or 0 at the wrap (DAL mode)
   return s.stopFailure(StopConsumedNext,0,n48dpringreturn::next_wptr(s.dmubModeBound,s.ring.capacity,old),next);
  if(next>=s.ring.capacity)return s.stopFailure(StopConsumedCapacity,0,s.ring.capacity,next);
  if(!s.guard())return s.fail();
  if(!s.touched)return s.stopFailure(StopConsumedUntouched);
  const uint32_t rptr=ringReadReg(v,gDcn.seg[2]+DCN41_DMCUB_INBOX1_RPTR);
  if(rptr!=next)return s.stopFailure(StopConsumedRptr,DCN41_DMCUB_INBOX1_RPTR,next,rptr);
  const uint32_t wptr=ringReadReg(v,gDcn.seg[2]+DCN41_DMCUB_INBOX1_WPTR);
  if(wptr!=next)return s.stopFailure(StopConsumedWptr,DCN41_DMCUB_INBOX1_WPTR,next,wptr);
  // D4: the DAL firmware (Linux protocol) keeps no VBIOS ring variables next to its inbox.
  if(!n48dmubmode::vbiosRingVariables(s.dmubModeBound))return s.guard()||s.fail();
  if(!navi48_vram_write_mm(s.ringVram+N48DM_VAR_LASTSIZE,vals,3))return s.stopFailure(StopConsumedWrite,s.ringVram+N48DM_VAR_LASTSIZE);
  if(!s.guard())return s.fail();
  if(!navi48_vram_read_mm(s.ringVram+N48DM_VAR_LASTSIZE,back,3))return s.stopFailure(StopConsumedRead,s.ringVram+N48DM_VAR_LASTSIZE);
  for(unsigned i=0;i<3;++i)if(vals[i]!=back[i])return s.stopFailure(StopConsumedMismatch,s.ringVram+N48DM_VAR_LASTSIZE+4*i,vals[i],back[i]);
  return s.guard()||s.fail();
 }
 static bool modeRead(void*v,uint32_t seg,uint32_t off,uint32_t*out){
  auto&s=*static_cast<DpTransport*>(v);uint32_t a;
  bool allowed=(s.targetHz==160?dcn41_dp160_modeset_register_mask:dcn41_dp_modeset_register_mask)(s.executorStage,seg,off,false)!=0;
  if(s.capturing)for(unsigned i=0;i<(s.targetHz==160?dcn41_dp160_modeset_snapshot_count():dcn41_dp_modeset_snapshot_count());++i){
   uint32_t b,r,m;if((s.targetHz==160?dcn41_dp160_modeset_snapshot_word:dcn41_dp_modeset_snapshot_word)(i,&b,&r,&m)&&b==seg&&r==off&&m)allowed=true;
  }
  if(!out||!s.executingMode||!allowed||!s.absolute(seg,off,a))return s.fail();
  if(!s.readAbs(a,*out))return false;
  s.modePriorSegment=seg;s.modePriorOffset=off;s.modePriorValue=*out;s.modePriorValid=true;
  return true;
 }
 static uint32_t modeReadOnlyMask(dcn41_dp_modeset_stage stage,uint32_t seg,uint32_t off){
  if(stage==DCN41_DP_MS_SECONDARY_SYNC&&seg==2u&&off==0x1c89u)return 0x100u;
  // DCN4.1 live status: NO_OUTSTANDING_REQ[1], IN_BLANK[3], and
  // XRQ_NO_OUTSTANDING_REQ[19:16]. These can change between the executor's
  // RMW read and this callback's existing read (703 observed 0xf0002 ->
  // 0xe0000). Use the same status set as N48D2_DPX_HUBP_CNTL_MASK, while
  // preserving the fresh values and adding no write permission. The separate
  // pre-blank NO_OUTSTANDING_REQ poll remains mandatory and unchanged.
  // Reset, routing, TTU and W1C fields keep their original protection.
  // roadmap-4k160 862: HUBP_UNDERFLOW_STATUS [30:28] joins the status set. It is a latched STATUS (cleared through bit 31), not
  // configuration; 861 (12 Nov 07:19, two-DisplayPort layout): pipe 3's bit 28 rose between the executor's read (0xf0002) and this
  // callback's read (0x100f0002), the return's first write was refused and the desktop stayed paused. An underflow that has
  // already happened is no reason to abandon a mode change half-way; it is logged (dpUnderflowNote) instead.
  return (stage==DCN41_DP_MS_BLANK||stage==DCN41_DP_MS_UNBLANK)&&
   seg==2u&&(off==0x5f4u||off==0x888u)?0x700f000au:0u;
 }
 bool modeWriteRefused(unsigned branch,uint32_t seg,uint32_t off,uint32_t requested,
                       uint32_t mask,uint32_t ro,uint32_t before,bool beforeValid){
  if(!modeWriteFailureLogged){
   modeWriteFailureLogged=true;
   const bool priorValid=modePriorValid&&modePriorSegment==seg&&modePriorOffset==off;
   N48LOG("DP modeset write refused: branch=%u stage=%u step=%u seg=%u off=%#x prior_valid=%u prior=%#x current_valid=%u current=%#x requested=%#x write_mask=%#x readonly_mask=%#x outside_diff=%#x abs_reason=%u write_issued=%u; first refusal, no extra register read",
    branch,(unsigned)executorStage,modes.step,seg,off,(unsigned)priorValid,
    priorValid?modePriorValue:0xffffffffu,(unsigned)beforeValid,before,requested,mask,ro,
    beforeValid?((before^requested)&~(mask|ro)):0xffffffffu,lastWriteAbsReason,(unsigned)lastWriteAbsIssued);
  }
  return fail();
 }
 static bool modeWrite(void*v,uint32_t seg,uint32_t off,uint32_t val){
  auto&s=*static_cast<DpTransport*>(v);uint32_t a=0,before=0xffffffffu;
  s.lastWriteAbsReason=0;s.lastWriteAbsIssued=false;
  const uint32_t mask=(s.targetHz==160?dcn41_dp160_modeset_register_mask:dcn41_dp_modeset_register_mask)(s.executorStage,seg,off,true);
  const uint32_t ro=modeReadOnlyMask(s.executorStage,seg,off);
  if(!s.receiverQualified)return s.modeWriteRefused(1,seg,off,val,mask,ro,before,false);
  if(!s.executingMode)return s.modeWriteRefused(2,seg,off,val,mask,ro,before,false);
  if(!mask)return s.modeWriteRefused(3,seg,off,val,mask,ro,before,false);
  if(!s.absolute(seg,off,a))return s.modeWriteRefused(4,seg,off,val,mask,ro,before,false);
  if(!s.readAbs(a,before))return s.modeWriteRefused(5,seg,off,val,mask,ro,before,false);
  if((before^val)&~(mask|ro))return s.modeWriteRefused(6,seg,off,val,mask,ro,before,true);
  // Preserve the fresh read-only status; all writable and W1C bits still
  // come from the executor's unchanged, exact per-stage mask/value recipe.
  const uint32_t value=(val&~ro)|(before&ro);
  if(!s.writeAbs(a,value))return s.modeWriteRefused(7,seg,off,val,mask,ro,before,true);
  return true;
 }
 static bool modeGuard(void*v,dcn41_dp_modeset_stage stage){
  auto&s=*static_cast<DpTransport*>(v);
  return s.executingMode&&stage==s.executorStage&&s.guard()&&s.proof.modeStage&&s.proof.modeStage(s.proof.owner,stage)&&
   (stage<DCN41_DP_MS_STOP||s.stop.complete)&&
   (stage!=DCN41_DP_MS_UNBLANK||s.pipeline.complete);
 }
 // ---- roadmap-4k160 827 (D1b-2): another round in the same boot ----
 bool roundReuse=false;
 void dropReferences(){
  if(bootRom){bootRom->release();bootRom=nullptr;}if(bootEdid){bootEdid->release();bootEdid=nullptr;}
  if(bootFacts){bootFacts->release();bootFacts=nullptr;}romIdentity=false;
  if(bootFb){bootFb->release();bootFb=nullptr;}
 }
 // The RETURN transport of a completed return: it adopted the forward's DMUB exclusive lock (gDmBusy) and never gave it back.
 // An idle, unfaulted, fully consumed ring is required; then the lock and the object references are released. No IO.
 bool completedReturnIdle()const{
  return active&&locked&&!faulted&&touched&&!transferredToReturn&&!capturing&&localQualified&&receiverQualified&&
   !phy.poisoned&&!link.aux.poisoned&&!link.aux.engine_held&&!stream.faulted&&!pipeline.faulted&&!modes.faulted&&
   stop.complete&&stop.consumed&&source.ready&&!source.faulted&&ring.dev==&device&&ring.wptr==ring.rptr&&
   ring.submitted==ring.reported&&__atomic_load_n(&gDmBusy,__ATOMIC_ACQUIRE)!=0u;
 }
 // Which part of completedReturnIdle() is missing (bit set = missing; log only).
 uint32_t completedReturnMissing()const{
  uint32_t m=0;unsigned b=0;auto need=[&](bool v){if(!v)m|=1u<<b;++b;};
  need(active);need(locked);need(!faulted);need(touched);need(!transferredToReturn);need(!capturing);need(localQualified);need(receiverQualified);
  need(!phy.poisoned);need(!link.aux.poisoned);need(!link.aux.engine_held);need(!stream.faulted);need(!pipeline.faulted);need(!modes.faulted);
  need(stop.complete);need(stop.consumed);need(source.ready);need(!source.faulted);need(ring.dev==&device);need(ring.wptr==ring.rptr);
  need(ring.submitted==ring.reported);need(__atomic_load_n(&gDmBusy,__ATOMIC_ACQUIRE)!=0u);
  return m;
 }
 bool releaseCompletedReturn(){
  if(!completedReturnIdle())return false;
  __atomic_store_n(&gDmBusy,0u,__ATOMIC_RELEASE);locked=false;active=false;dropReferences();return true;
 }
 // The FORWARD transport after its return transport adopted it: nothing is owned any more except the references.
 bool handedOverIdle()const{
  return active&&locked&&transferredToReturn&&!faulted&&touched&&!capturing&&!phy.poisoned&&!link.aux.poisoned&&
   !stream.faulted&&!pipeline.faulted&&!modes.faulted&&modes.next_stage==DCN41_DP_MS_STAGE_COUNT;
 }
 bool cancelUnwritten(){
  if(touched||stop.started||source.started||pipeline.started||modes.mutation_attempted)return false;
  if(locked){__atomic_store_n(&gDmBusy,0u,__ATOMIC_RELEASE);locked=false;}
  if(bootRom){bootRom->release();bootRom=nullptr;}if(bootEdid){bootEdid->release();bootEdid=nullptr;}
  if(bootFacts){bootFacts->release();bootFacts=nullptr;}romIdentity=false;
  if(bootFb){bootFb->release();bootFb=nullptr;}localQualified=false;
  active=false;return true; // coordinator separately cancels native/scan/clock lease
 }
 bool preparationOnly(uint32_t lease,uint32_t gen)const{
  if((token&&token!=lease)||(generation&&generation!=gen)||nonAuxWriteAttempted||
     transferredToReturn||stop.started||source.started||pipeline.started||modes.mutation_attempted||
     phy.poisoned||link.aux.poisoned||gHdmiDmState.poisoned)return false;
  // Completed read-only AUX transactions wrote controller registers, but
  // never the sink or display. An incomplete/failed transfer stays retained.
  return !touched||(!faulted&&link.aux.mutation_attempted&&link.aux.stage==7&&link.aux.first_error==DCN41_AUX_OK);
 }
 bool cancelVerifiedPreparation(uint32_t lease,uint32_t gen){
  if(!preparationOnly(lease,gen))return false;
  if(locked){__atomic_store_n(&gDmBusy,0u,__ATOMIC_RELEASE);locked=false;}
  active=false; // Keep object refs, history, allocations and all fault latches.
  return true;
 }
 bool begin(uint32_t lease,uint32_t gen,uint64_t end,const DpTransportProof&p){
  // roadmap-4k160 E13: every refusal names its condition (log only).
  if((targetHz!=120&&targetHz!=160)||active||locked||touched||faulted||!p.stillOwned||!p.modeStage||
     !lease||!gen||!gDcn.dev||!gDcn.armed||gHdmiDmState.poisoned||!dm_latched_on()){
   N48LOG("DP transport begin refused: state hz %u active %u locked %u touched %u faulted %u owned-fn %u stage-fn %u lease %u gen %u dev %u armed %u dm-poisoned %u dm-latched %u",
    targetHz,active,locked,touched,faulted,p.stillOwned!=nullptr,p.modeStage!=nullptr,lease,gen,gDcn.dev!=nullptr,gDcn.armed,
    gHdmiDmState.poisoned,dm_latched_on());return false;}
  const uint64_t n=clock(this);if(end<=n||end-n>(targetHz==160?n48dp160::ForwardUs:2000000ull)){
   N48LOG("DP transport begin refused: window now %llu end %llu",(unsigned long long)n,(unsigned long long)end);return false;}
  if(__atomic_exchange_n(&gDmBusy,1u,__ATOMIC_ACQ_REL)){N48LOG("DP transport begin refused: DMUB verb busy");return false;}
  locked=true;active=true;boundTargetHz=targetHz;token=lease;generation=gen;start=n;deadline=end;proof=p;
  {const bool wasDiag=stopDiagnosing;stopDiagnosing=true;stopAdapterReason=0;
   const bool g=guard();const bool q=g&&qualifyLocal();stopDiagnosing=wasDiag;
   if(!q){N48LOG("DP transport begin refused: local guard %u proof-failure %u reason %u address 0x%llx expected 0x%llx observed 0x%llx rom-identity %u",
     g,bootProofFailure,stopAdapterReason,(unsigned long long)stopDiagAddress,(unsigned long long)stopDiagExpected,
     (unsigned long long)stopDiagObserved,romIdentity);cancelUnwritten();return false;}}
  dmubModeBound=dmubMode();n48dmubmode::DalRing dal{};dmubDalRing(&dal.mc,&dal.size);   // D4
  if(!guard()||dcn41_dev_init(&device,this,ringReadReg,ringWriteReg,delayVoid,gDcn.seg,(uint32_t)(gDcn.dev->rmmioSize/4),0)!=DCN41_OK||
     dcn41_dmub_probe(&device,&observed)!=DCN41_OK||!guard()||!n48dmubmode::acceptBegin(dmubModeBound,observed,dal)){
   N48LOG("DP transport begin refused: dmub mode %u verdict %u dal-fw %u scratch0 0x%x map %u ring 0x%llx fb 0x%llx inbox %u/%u",
    dmubModeBound,(unsigned)observed.verdict,(unsigned)observed.dal_fw,observed.scratch0,(unsigned)observed.ring_map,(unsigned long long)observed.ring_addr,
    (unsigned long long)observed.fb_base_mc,observed.inbox1_wptr,observed.inbox1_size);cancelUnwritten();return false;}
  fbBase=observed.fb_base_mc;ringVram=observed.ring_addr-fbBase;
  const uint64_t needed=observed.inbox1_size>N48DM_VAR_LASTSIZE+12?observed.inbox1_size:N48DM_VAR_LASTSIZE+12;
  // The REGION4 room for the VBIOS ring variables is a pre-OS protocol requirement only (D4).
  if((n48dmubmode::vbiosRingVariables(dmubModeBound)&&needed-1>(observed.region4_top&DCN41_DMCUB_REGION4_TOP_ADDRESS__DMCUB_REGION4_TOP_ADDRESS_MASK))||
     ringVram>gDcn.dev->vramSizeBytes||needed>gDcn.dev->vramSizeBytes-ringVram||
     dcn41_dmub_ring_attach(&ring,&device,&observed,memoryRead,memoryWrite,this)!=DCN41_OK){
   N48LOG("DP transport begin refused: ring attach vram 0x%llx needed %llu top 0x%x",(unsigned long long)ringVram,(unsigned long long)needed,
    observed.region4_top);cancelUnwritten();return false;}
  ring.wrap_ok=n48dpringreturn::wraps(dmubModeBound);   // 832: the DAL firmware's ring wraps
  phy.ring=&ring;phy.ctx=this;phy.guard=healthy;phy.consumed=consumed;phy.now_us=clock;phy.route_qualified=false;phy.skip_ssc=0;phy.symbol_khz=0;
  link.aux_io={this,read,write,healthy,delayVoid};
  stop.phy=&phy;stop.link=&link;stop.ctx=this;stop.read=read;stop.write=write;stop.wait_us=delay;stop.guard=healthy;
  source.phy=&phy;source.link=&link;source.stop=&stop;source.ctx=this;source.read=read;source.write=write;source.guard=healthy;
  stream.io={this,read,write,nullptr,nullptr,delay,healthy};stream.target_hz=targetHz==160?dpPairStreamTarget():targetHz;   // 835 / 837: 1200 = the 120 pair target, 1440 = the 144 one
  stream.custom_target=nullptr;
  pipeline.link=&link;pipeline.phy=&phy;pipeline.stream=&stream;pipeline.ctx=this;pipeline.guard=healthy;pipeline.wait_us=delay;
  modes.io={this,modeRead,modeWrite,delay,clock,modeGuard};
  modes.overlay=nullptr;
  if(dp4kActive()&&targetHz==160){
   stream.custom_target=dp4kTargetFor(gDpPairHz);
   modes.overlay=dp4kOverlayFor(gDpPairHz);
   if(!stream.custom_target||!modes.overlay){cancelUnwritten();return false;}
  }
  return guard();
 }
 bool qualifyReceiver(){
  if(!guard()||!localQualified||receiverQualified||stop.started||source.started||modes.mutation_attempted)return fail();
  bootProofFailure=3;
  uint8_t b[16]{},e[16]{},mst=0,power=0,lttpr[4]{};
  auto rd=[&](uint32_t a,uint8_t*p,unsigned n){return dcn41_aux1_transfer(&link.aux_io,&link.aux,true,false,a,p,n)==DCN41_AUX_OK&&guard();};
  // Native reads still write the AUX controller: failures retain the owner.
  // No firmware packet/source disable/sink-power write precedes this proof.
  if(dp4kActive()){
   uint8_t dsc[16]{},fec[1]{};
   if(!rd(0,b,16))return fail();
   const bool haveExt=(b[0x0e]&0x80u)!=0u;
   if(haveExt&&!rd(0x2200,e,16))return fail();
   if(!rd(0x060,dsc,16)||!rd(0x090,fec,1)||!rd(0x111,&mst,1)||!rd(0x600,&power,1)||!rd(0xf0000,lttpr,4))return fail();
   n48dplt::Waits w{};
   if(n48dp4k::qualify_sink(b,haveExt?e:nullptr,dsc,fec,mst,power,lttpr,dpPairPixelKhz(),w)!=n48dp4k::RxCheck::Ok)return fail();
   receiverQualified=true;crWaitUs=w.cr_us;eqWaitUs=w.eq_us;
  }else{
   if(!rd(0,b,16)||!rd(0x2200,e,16)||!rd(0x111,&mst,1)||!rd(0x600,&power,1)||
      !rd(0xf0000,lttpr,4)||!n48dpboot::receiver(b,e,mst,power,lttpr))return fail();
   receiverQualified=true;crWaitUs=n48dpboot::crUs;eqWaitUs=n48dpboot::eqUs;
  }
  phy.route_qualified=true;stop.qualified=true;source.qualified=true;bootProofFailure=0;
  return guard()||fail();
 }
 bool adoptReturn(DpTransport&old,uint64_t end,const DpTransportProof&p){
  if(old.targetHz!=old.boundTargetHz || (old.targetHz!=120&&old.targetHz!=160))return false;
  const auto now=clock(this);
  if(active||locked||touched||faulted||&old==this||!p.stillOwned||!p.modeStage||
     !old.active||!old.locked||old.transferredToReturn||old.faulted||!old.touched||
     !old.localQualified||!old.receiverQualified||!old.pipeline.complete||old.pipeline.faulted||
     old.executingMode||old.capturing||!old.stop.complete||!old.stop.consumed||!old.source.ready||
     old.source.faulted||old.ring.dev!=&old.device||old.ring.mcookie!=&old||
     old.ring.mread!=memoryRead||old.ring.mwrite!=memoryWrite||old.phy.ring!=&old.ring||
     old.pipeline.link!=&old.link||old.pipeline.phy!=&old.phy||old.pipeline.stream!=&old.stream||
     old.source.link!=&old.link||old.source.phy!=&old.phy||old.source.stop!=&old.stop||
     old.phy.poisoned||old.link.aux.poisoned||old.stream.faulted||!old.stream.enabled||
     old.modes.faulted||old.modes.next_stage!=DCN41_DP_MS_STAGE_COUNT||
     !__atomic_load_n(&gDmBusy,__ATOMIC_ACQUIRE)||now>=end||end-now>5000000)return false;   // 801: n48return60::BudgetUs (was 3 s)
  targetHz=boundTargetHz=old.targetHz;
  // Freeze the old callbacks before inspecting the retained ring. Failure
  // pins both objects; the forward deadline/faults/history are never reset.
  old.transferredToReturn=true;active=locked=true;token=old.token;generation=old.generation;
  start=now;deadline=end;proof=p;touched=true;fbBase=old.fbBase;ringVram=old.ringVram;dmubModeBound=old.dmubModeBound;
  bootFb=old.bootFb;bootRom=old.bootRom;bootEdid=old.bootEdid;bootFacts=old.bootFacts;romIdentity=old.romIdentity;
  if(!bootFb||!bootEdid||(romIdentity?!bootRom:!bootFacts))return fail();
  bootFb->retain();if(bootRom)bootRom->retain();bootEdid->retain();if(bootFacts)bootFacts->retain();
  localQualified=receiverQualified=true;crWaitUs=old.crWaitUs;eqWaitUs=old.eqWaitUs;
  if(!guard()||dcn41_dev_init(&device,this,ringReadReg,ringWriteReg,delayVoid,gDcn.seg,
      (uint32_t)(gDcn.dev->rmmioSize/4),0)!=DCN41_OK||
     dcn41_dmub_probe(&device,&observed)!=DCN41_OK||!guard()||
     dmubMode()!=old.dmubModeBound||!n48dpringreturn::continuation(old.observed,observed,old.ring,old.dmubModeBound)||
     dcn41_dmub_ring_attach(&ring,&device,&observed,memoryRead,memoryWrite,this)!=DCN41_OK)return fail();
  ring.wrap_ok=n48dpringreturn::wraps(dmubModeBound);   // 832
  phy.ring=&ring;phy.ctx=this;phy.guard=healthy;phy.consumed=consumed;phy.now_us=clock;
  phy.route_qualified=true;phy.skip_ssc=old.phy.skip_ssc;
  link.aux_io={this,read,write,healthy,delayVoid};
  stop.phy=&phy;stop.link=&link;stop.ctx=this;stop.read=read;stop.write=write;stop.wait_us=delay;stop.guard=healthy;stop.qualified=true;
  source.phy=&phy;source.link=&link;source.stop=&stop;source.ctx=this;source.read=read;source.write=write;source.guard=healthy;source.qualified=true;
  return guard();
 }
 void logStopFailure(){
  if(stopDiagLogged)return;
  stopDiagLogged=true;
  const auto&d=stop.diag;
  // n48_logf has a 512-byte buffer. Four bounded lines form one failure
  // record, emitted only after the stop call has returned and been retained.
  N48LOG("DP stop diag: stage=%u first_stage=%u substep=%u reason=%u guard=%u rc=%d probe_rc=%d submit_called=%u submit_rc=%d wait_rc=%d waits=%u",
   stop.stage,stop.first_error,d.first_substep,d.reason,d.guard_origin,d.rc,d.probe_rc,
   (unsigned)d.submit_called,d.submit_rc,d.wait_rc,d.wait_iterations);
  N48LOG("DP stop diag values: reg=%#x valid=%u value=%#x mask=%#x expected=%#x poll=%u/%u time_valid=%u start_us=%llu now_us=%llu",
   d.reg,(unsigned)d.read_valid,d.value,d.mask,d.expected,d.poll_iteration,d.poll_limit,
   (unsigned)d.time_valid,(unsigned long long)d.start_us,(unsigned long long)d.now_us);
  N48LOG("DP stop diag ring: old=%u wptr=%u rptr=%u capacity=%u probe_valid=%u verdict=%u addr=%#llx size=%u wptr=%u rptr=%u",
   d.ring_old_wptr,d.ring_wptr,d.ring_rptr,d.ring_capacity,(unsigned)d.probe_valid,d.probe_verdict,
   (unsigned long long)d.probe_ring_addr,d.probe_size,d.probe_wptr,d.probe_rptr);
  N48LOG("DP stop diag adapter: reason=%u address=%#llx expected=%#llx observed=%#llx; existing reads only, no retry or restore",
   stopAdapterReason,(unsigned long long)stopDiagAddress,(unsigned long long)stopDiagExpected,(unsigned long long)stopDiagObserved);
  logAuxDiag("stop");
 }
 bool stopMain(){
  stopDiagnosing=true;
  bool ok=guard();
  if(ok&&!modes.preflight_done)ok=stopReject(StopPreflight);
  if(ok&&modes.next_stage!=DCN41_DP_MS_STOP)ok=stopReject(StopNextStage,0,DCN41_DP_MS_STOP,modes.next_stage);
  if(ok)ok=dcn41_dp_stop_run(&stop);
  stopDiagnosing=false;
  // 843: the transmitter-disable timing on every run (the 10 ms bound failed once at 11.35 ms without any earlier figure to compare with)
  N48LOG("DP stop timing: checks before the submit %llu us, disable command done after %llu us (bound %u us), ok %u",
   (unsigned long long)stop.diag.prep_us,(unsigned long long)(stop.diag.time_valid&&stop.diag.now_us>=stop.diag.start_us?stop.diag.now_us-stop.diag.start_us:0),
   (unsigned)DCN41_DP_STOP_DEADLINE_US,(unsigned)ok);
  logGuardProf("after the stop");
  if(ok)return true;
  fail();logStopFailure();return false;
 }
 bool prepareSource(){
  // roadmap-4k160 783: the same evidence discipline as stopMain (existing reads only, logged after the fact).
  stopDiagnosing=true;stopAdapterReason=0;
  const bool ok=guard()&&modes.preflight_done&&modes.next_stage==DCN41_DP_MS_UNBLANK&&dcn41_dp_source_prepare(&source);
  stopDiagnosing=false;
  if(ok)return true;
  N48LOG("DP source diag: stage=%u first=%u reason=%u reg=%#x value=%#x start_us=%llu now_us=%llu submit_rc=%d wait_rc=%d waits=%u ring w/r=%u/%u",
   source.stage,source.first_error,source.diag.reason,source.diag.reg,source.diag.value,
   (unsigned long long)source.diag.start_us,(unsigned long long)source.diag.now_us,source.diag.submit_rc,source.diag.wait_rc,source.diag.waits,
   ring.wptr,ring.rptr);
  N48LOG("DP source diag adapter: reason=%u address=%#llx expected=%#llx observed=%#llx; preflight %u next_stage %u",
   stopAdapterReason,(unsigned long long)stopDiagAddress,(unsigned long long)stopDiagExpected,(unsigned long long)stopDiagObserved,
   (unsigned)modes.preflight_done,(unsigned)modes.next_stage);
  logAuxDiag("source");
  return fail();
 }
 bool capture(dcn41_dp_modeset_snapshot*out){
  if(!out||!guard()||executingMode||touched)return fail();
  executorStage=DCN41_DP_MS_BLANK;executingMode=true;capturing=true;
  bool ok=(targetHz==160?dcn41_dp160_modeset_capture:dcn41_dp_modeset_capture)(&modes,out);capturing=false;executingMode=false;
  return ok&&guard()?true:fail();
 }
 bool preflight(){
  if(!guard()||executingMode||touched)return fail();
  modes.round_reuse=roundReuse;   // 827: only the owner of a round sets this (two "pipe 3 never used" rows)
  executorStage=DCN41_DP_MS_BLANK;executingMode=true;
  bool ok=(targetHz==160?dcn41_dp160_modeset_preflight:dcn41_dp_modeset_preflight)(&modes);executingMode=false;
  return ok&&guard()?true:fail();
 }
 bool runMode(dcn41_dp_modeset_stage stage){
  if(!guard()||executingMode||stage>=DCN41_DP_MS_STAGE_COUNT)return fail();
  // 835 (A3): the 120 pair profile has the same rows, masks and snapshot family as 160; only this forward executor carries its values.
  executorStage=stage;executingMode=true;bool ok=(targetHz==160?(dp4kActive()?dcn41_dp160_modeset_run:gDpPairHz==120u?dcn41_dp120p_modeset_run:gDpPairHz==144u?dcn41_dp144p_modeset_run:dcn41_dp160_modeset_run):dcn41_dp_modeset_run)(&modes,stage);executingMode=false;
  return ok&&guard()?true:fail();
 }
 bool pairReady(){
  if(!guard()||executingMode||modes.next_stage!=DCN41_DP_MS_STAGE_COUNT)return fail();
  executorStage=DCN41_DP_MS_UNBLANK;executingMode=true;
  const bool ok=(targetHz==160?dcn41_dp160_modeset_pair_ready:dcn41_dp_modeset_pair_ready)(&modes);executingMode=false;
  return ok&&guard()?true:fail();
 }
 // roadmap-4k160 786: AUX engine history plus the pad mode, read only (raw MMIO, no transport contract).
 void logAuxDiag(const char*where){
  const auto&x=link.aux;
  uint32_t ctl=0xffffffffu,mask=0xffffffffu;
  if(gDcn.dev){ctl=dpvRead(gDcn.seg[2]+n48dpboot::kAuxCtrl5);mask=dpvRead(gDcn.seg[2]+n48dpboot::kDdc2Mask);}
  N48LOG("DP aux diag (%s): poisoned=%u first=%u fail_stage=%u fail_status=0x%08x fail_reply=%u held=%u; last %s 0x%05x len %u attempts %u class %u stage %u status 0x%08x reply %u",
   where,(unsigned)x.poisoned,(unsigned)x.first_error,x.fail_stage,x.fail_status,(unsigned)x.fail_reply,(unsigned)x.engine_held,
   x.last_write?"write":"read",x.last_address,x.last_size,x.last_attempts,(unsigned)x.last_class,x.stage,x.status,(unsigned)x.reply);
  N48LOG("DP aux diag (%s): transfers %u retried %u retries %u defer %u timeout %u invalid %u partial %u; AUX_CTRL_5 0x%08x DDC2_MASK 0x%08x",
   where,x.transfers,x.retried,x.retries,x.defers,x.timeouts,x.invalids,x.partials,ctl,mask);
 }
 bool startStream(){
  // Actual executor result, not a caller's enabled/packet boolean.
  if(!guard()||!source.ready||!stop.consumed||modes.faulted||modes.next_stage!=DCN41_DP_MS_UNBLANK||
     !modes.mutation_attempted||!modes.preflight_done)return fail();
  stream.qualified=true;
  dcn41_dp_training_config cfg{receiverQualified,crWaitUs,eqWaitUs};
  // roadmap-4k160 785: log the existing pipeline/training/PHY/stream state on failure (no extra IO).
  stopDiagnosing=true;stopAdapterReason=0;
  const bool ok=dcn41_dp_pipeline_start(&pipeline,&cfg)&&guard();
  stopDiagnosing=false;
  logGuardProf(ok?"stream started":"stream failed");
  if(ok)return true;
  const auto&t=link.training;
  N48LOG("DP stream diag: pipeline stage=%u first=%u faulted=%u; training attempted=%u stage=%u iter=%u first=%u eq=%u status=%02x %02x %02x %02x %02x %02x vs=%u pe=%u cr_us=%u eq_us=%u",
   pipeline.stage,pipeline.first_error,(unsigned)pipeline.faulted,(unsigned)t.attempted,t.stage,t.iteration,(unsigned)t.first_error,(unsigned)t.equalized,
   t.status[0],t.status[1],t.status[2],t.status[3],t.status[4],t.status[5],t.voltage,t.preemphasis,crWaitUs,eqWaitUs);
  N48LOG("DP stream diag: phy lane=%u completed=%u poisoned=%u first=%d; stream stage=%u first=%u link=%u attr=%u pps=%u enabled=%u; ring w/r=%u/%u; aux poisoned=%u",
   phy.lane,phy.completed,(unsigned)phy.poisoned,phy.first_error,stream.stage,stream.first_error,(unsigned)stream.link_ready,
   (unsigned)stream.attributes_ready,(unsigned)stream.pps_ready,(unsigned)stream.enabled,ring.wptr,ring.rptr,(unsigned)link.aux.poisoned);
  N48LOG("DP stream diag adapter: reason=%u address=%#llx expected=%#llx observed=%#llx",
   stopAdapterReason,(unsigned long long)stopDiagAddress,(unsigned long long)stopDiagExpected,(unsigned long long)stopDiagObserved);
  logAuxDiag("stream");
  return fail();
 }
};
DpTransport gDpTransport; // Never reset/released after a mutation, including success.
// roadmap-4k160 827 (D1b-2): the ONE exception to the line above. After a completed, verified return the forward object is replaced
// by a pristine one for the next round (dp160RoundReset, navi48_dp160_trial.inc). The pristine copy lives in static storage: the
// object is far too large for a kernel stack temporary.
static const DpTransport gDpTransportPristine{};
}
