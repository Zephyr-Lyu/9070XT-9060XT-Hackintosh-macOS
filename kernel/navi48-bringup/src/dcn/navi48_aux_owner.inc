// Request-only adapter; round entries share the operation flag with this service.
// The forward transport's deadline is expired in Live160: do NOT extend it or
// reuse its LT guard. Borrow its proven idle ownership under gDpLtBusy, as DP2
// borrows the ring, with a fresh bounded I2C phase and AUX-only register access.
#include "navi48_aux_owner_live.h"
namespace {
// Only readiness/register refusals admitted under the operation lease reach
// this diagnostic. Argument errors and the pre-lease Busy/backoff do not sample
// another operation's mutable state. Last failure survives subsequent success.
struct AuxRefusal {
 n48auxlive::Seen seen{};
 uint32_t last=0;
 uint64_t *count=nullptr;
 void note(uint32_t mask,bool local=false) {
  if(!mask)return;
  const char*key=local?"Navi48,AuxLocalRefusal":"Navi48,AuxOwnerRefusal";
  const char*counter=local?"Navi48,AuxLocalRefusalCount":"Navi48,AuxOwnerRefusalCount";
  // Registry-owned, fixed eight-byte little-endian counter. Never resize or
  // replace it; aligned atomic stores make repeat refusals allocation/log free.
  // gDcn.owner outlives all these service calls (same lifetime as the adapter).
  if(!count&&gDcn.owner){
   const uint64_t zero=0;auto*data=OSData::withBytes(&zero,sizeof(zero));
   if(data){
    if(gDcn.owner->setProperty(counter,data))count=static_cast<uint64_t*>(const_cast<void*>(data->getBytesNoCopy()));
    data->release();
   }
  }
  if(count)__atomic_store_n(count,__atomic_load_n(count,__ATOMIC_RELAXED)+1u,__ATOMIC_RELEASE);
  if(last!=mask&&gDcn.owner&&gDcn.owner->setProperty(key,mask,32))last=mask;
  if(seen.first(mask))N48LOG("AUX owner: refused, mask 0x%04x (%s)",mask,local?"local60":"live160");
 }
};
AuxRefusal gAuxOwnerRefusal{},gAuxLocalRefusal{};
uint64_t gAuxOwnerSerial=0,gAuxOwnerNextUs=0;
bool gAuxOwnerLogged=false;
struct AuxOwnerPhase {
 IOService *fb;const n48auxowner::Request&q;const OSSymbol*check;const n48auxowner::Lease&lease;
 dcn41_aux1_state aux{};bool cancelled=false;uint32_t refused=0;
 bool provider(bool cleanup) {
  n48auxowner::Reply r{};auto probe=q;probe.reserved=cleanup?1u:0u;
  return fb->callPlatformFunction(check,false,gDcn.owner,&probe,&r,nullptr)==kIOReturnSuccess&&
   n48auxowner::replyValid(r)&&r.status==n48auxowner::Ok;
 }
 uint32_t guardMask() {
  using namespace n48auxlive;
  uint32_t mask=aux.poisoned?Fault:0u;
  if(dplt_closing()||!gDcn.dev||!gDcn.armed)return mask|Device;
  // Virtual HPD1 maps to the actual main connector, including AUX0.
  const uint32_t h=dcn_rreg(&gDcn,gDcn.seg[2]+0x1762);
  const uint32_t v=dcn_rreg(&gDcn,gDcn.seg[2]+0x2122);
  if(h==UINT32_MAX||!(h&2))mask|=Hpd;
  if(v==UINT32_MAX||!(v&1))mask|=Stream;
  return mask;
 }
 bool owned(bool cleanup=false) {
  auto&t=gDp160Trial;auto&f=gDpTransport;
  const auto gate=__atomic_load_n(&gDpLtBusy,__ATOMIC_ACQUIRE);
  const uint32_t hw=guardMask();
  // Evaluate all independent terms, not just the first false conjunct. CHECK
  // supplies current Live160 writer-gate, power epoch/on and demand admission.
  const n48auxlive::LiveState state{
   !(hw&n48auxlive::Device),
   (gate==2u||gate==3u)&&!gDp160ForwardOwner&&__atomic_load_n(&gDp160Operation,__ATOMIC_ACQUIRE)==2u,
   gDpLiveHz==160&&t.live&&!t.abort()&&gDp160Cached.op==6u&&
    gDp160Cached.result==static_cast<uint32_t>(n48dp160::Result::Live),
   t.leaseTaken&&t.lease&&t.gen&&t.framebuffer.fb==fb&&t.framebuffer.acquired&&!t.framebuffer.released60&&
    q.lease==t.lease&&q.generation==t.gen&&t.framebuffer.request.lease==t.lease&&t.framebuffer.request.generation==t.gen,
   f.active&&f.locked&&f.bootFb==fb&&f.token==t.lease&&f.generation==t.gen&&
    f.targetHz==160&&f.boundTargetHz==160&&!f.capturing&&!f.executingMode&&f.localQualified&&f.receiverQualified&&
    f.pipeline.complete&&f.modes.next_stage==DCN41_DP_MS_STAGE_COUNT,
   !f.transferredToReturn&&!gDp160ReturnHardware.bound&&!gDp160ReturnHardware.started&&
    !__atomic_load_n(&gDp160ReturnHardwareOperation,__ATOMIC_ACQUIRE)&&!__atomic_load_n(&gDp160ReturnOperation,__ATOMIC_ACQUIRE),
   !f.faulted&&!f.phy.poisoned&&!f.link.aux.poisoned&&!aux.poisoned&&
    !f.stream.faulted&&!f.pipeline.faulted&&!f.modes.faulted&&!gHdmiDmState.poisoned,
   !f.link.aux.engine_held&&!aux.engine_held,
   !(hw&n48auxlive::Hpd),f.stream.enabled&&!(hw&n48auxlive::Stream),
   q.aux==(amdgpu::gPortSwap.on?amdgpu::gPortSwap.port:1u),
   provider(cleanup),
   !__atomic_load_n(&gMt.busy,__ATOMIC_ACQUIRE)&&!__atomic_load_n(&gMtHoldAlive,__ATOMIC_ACQUIRE)&&
    !__atomic_load_n(&gMtWdAlive,__ATOMIC_ACQUIRE)
  };
  const uint32_t mask=n48auxlive::refusal(state);refused|=mask;return !mask;
 }
 static bool guard(void*p) {
  auto&s=*static_cast<AuxOwnerPhase*>(p);const uint32_t mask=s.guardMask();
  s.refused|=mask;return !mask;
 }
 static bool read(void*p,uint32_t off,uint32_t*v) {
  auto&s=*static_cast<AuxOwnerPhase*>(p);
  if(!v||!DpTransport::auxReg(off,false)){s.refused|=n48auxlive::Register;return false;}
  if(!guard(p))return false;
  *v=dcn_rreg(&gDcn,gDcn.seg[2]+off);
  if(*v==UINT32_MAX){s.refused|=n48auxlive::Register;return false;}return true;
 }
 static bool write(void*p,uint32_t off,uint32_t v) {
  auto&s=*static_cast<AuxOwnerPhase*>(p);
  if(!DpTransport::auxReg(off,true)){s.refused|=n48auxlive::Register;return false;}
  if(!guard(p))return false;
  const uint32_t a=gDcn.seg[2]+off;
  if(!dcn41_allow_write(&gDcn.allow,a,v,"aux-owner")){s.refused|=n48auxlive::Register;return false;}
  amdgpu::WREG32(*gDcn.dev,a,v);return true;
 }
 static void delay(void*,unsigned us){IODelay(us);}
 static uint64_t now(void*){return ::now_ns()/1000;}
 static int transfer(void*p,uint8_t action,uint32_t address,const uint8_t*data,uint8_t len,
                     uint8_t*reply,uint8_t cap,uint8_t*actual) {
  auto&s=*static_cast<AuxOwnerPhase*>(p);*actual=0;
  // A competing round waits after changing our 2 marker to 3.
  // Finish the current primitive, then STOP before yielding; never abort the
  // hardware acquire/release sequence halfway through because of contention.
  if((len||(action&0x40))&&s.lease.revoked())return -2;
  if(!s.owned(!len&&!(action&0x40))||!guard(p)){s.cancelled=true;return -1;}
  uint8_t wire[20];size_t bytes=0;unsigned n=0;
  if(!EdidAux::encodeRequest(action,address,data,len,wire,bytes))return -1;
  dcn41_aux1_io io{p,read,write,guard,delay};
  const int rc=dcn41_aux1_raw(&io,&s.aux,wire,static_cast<unsigned>(bytes),reply,cap,&n);
  *actual=static_cast<uint8_t>(n);return rc;
 }
};
}
namespace {
n48auxowner::LocalToken gAuxLocalToken{};
IOService *gAuxLocalFb=nullptr;
bool gAuxLocalLogged=false,gAuxLocalPoisoned=false;
IOReturn auxLocalPhase(IOService*fb,const n48auxowner::Request&q,n48auxowner::Reply&o) {
 using namespace n48auxowner;
 if(!localEnvelope(q)){o.status=Argument;return kIOReturnSuccess;}
 if(q.reserved==LocalAcquire){
  const auto now=::now_ns()/1000;
  if(!q.serial&&now<__atomic_load_n(&gAuxOwnerNextUs,__ATOMIC_ACQUIRE)){o.status=Busy;return kIOReturnSuccess;}
  Lease lease(gDpLtBusy);
  if(!lease){o.status=Busy;return kIOReturnSuccess;}
  const uint32_t round=gDp160Coordinator.rounds();
  const bool device=!dplt_closing()&&gDcn.dev&&gDcn.armed;
  const bool continued=continuation(q,gAuxOwnerSerial,round,now,__atomic_load_n(&gAuxOwnerNextUs,__ATOMIC_ACQUIRE));
  const OSSymbol*check=OSSymbol::withCString(N48_AUX_OWNER_CHECK_FUNCTION);
  Reply state{};
  const bool provider=check&&fb->callPlatformFunction(check,false,gDcn.owner,
   const_cast<Request*>(&q),&state,nullptr)==kIOReturnSuccess&&replyValid(state)&&state.status==Ok;
  if(check)check->release();
  const uint32_t mask=n48auxlive::localRefusal(device,continued,provider);
  if(mask){gAuxLocalRefusal.note(mask,true);o.status=NotReady;lease.finish(::now_ns()/1000,gAuxOwnerNextUs);return kIOReturnSuccess;}
  if(++gAuxOwnerSerial==0)++gAuxOwnerSerial;
  gAuxLocalToken={gAuxOwnerSerial,q.epoch,q.aux,round};gAuxLocalFb=fb;gAuxLocalPoisoned=false;
  o.serial=gAuxOwnerSerial;o.round=round;o.status=Ok;
  lease.retain(); // explicit matching release only; no deadline can prove STOP
  return kIOReturnSuccess;
 }
 const uint32_t gate=__atomic_load_n(&gDpLtBusy,__ATOMIC_ACQUIRE);
 if((gate!=2&&gate!=3)||fb!=gAuxLocalFb||!gAuxLocalToken.matches(q)||gAuxLocalPoisoned){
  o.status=NotReady;return kIOReturnSuccess;
 }
 o.serial=q.serial;o.round=q.round;
 if(q.reserved==LocalPoison){
  gAuxLocalPoisoned=true;o.status=NotReady;
  gAuxLocalRefusal.note(n48auxlive::Terminal,true);
  N48LOG("AUX owner: local STOP/release uncertain; DP operation gate retained until reboot");
 }else if(q.reserved==LocalRelease){
  gAuxLocalToken.serial=0;gAuxLocalFb=nullptr;
  o.status=finishLease(gDpLtBusy,::now_ns()/1000,gAuxOwnerNextUs)?NotReady:Ok;
  if(!gAuxLocalLogged){gAuxLocalLogged=true;N48LOG("AUX owner: v1 local phase released (STOP closed)");}
 }else o.status=(q.reserved==LocalCleanup||gate==2)?Ok:NotReady;
 return kIOReturnSuccess;
}
}
IOReturn auxOwnerPhase(IOService*fb,void*request,void*reply) {
 const auto&q=*static_cast<const n48auxowner::Request*>(request);
 auto&o=*static_cast<n48auxowner::Reply*>(reply);o={};
 if(q.reserved>=n48auxowner::LocalAcquire)return auxLocalPhase(fb,q,o);
 if(!n48auxowner::validatePhase(q)){o.status=n48auxowner::Argument;return kIOReturnSuccess;}
 // Fast refusal BEFORE touching the operation gate: tight userspace retries
 // during the quiet gap cannot keep colliding with a round's admission.
 if(!q.serial&&::now_ns()/1000<__atomic_load_n(&gAuxOwnerNextUs,__ATOMIC_ACQUIRE)){
  o.status=n48auxowner::Busy;return kIOReturnSuccess;
 }
 n48auxowner::Lease lease(gDpLtBusy);
 if(!lease){o.status=n48auxowner::Busy;return kIOReturnSuccess;}
 const uint64_t now=::now_ns()/1000;
 const uint32_t round=gDp160Coordinator.rounds();
 if(!n48auxowner::continuation(q,gAuxOwnerSerial,round,now,__atomic_load_n(&gAuxOwnerNextUs,__ATOMIC_ACQUIRE))){
  gAuxOwnerRefusal.note(n48auxlive::Continuation);
  o.status=n48auxowner::Busy;lease.finish(::now_ns()/1000,gAuxOwnerNextUs);return kIOReturnSuccess;
 }
 const OSSymbol*check=OSSymbol::withCString(N48_AUX_OWNER_CHECK_FUNCTION);
 if(!check){gAuxOwnerRefusal.note(n48auxlive::Provider);lease.finish(::now_ns()/1000,gAuxOwnerNextUs);return kIOReturnNoMemory;}
 AuxOwnerPhase phase{fb,q,check,lease};
 if(!phase.owned()){
  gAuxOwnerRefusal.note(phase.refused);
  check->release();o.status=n48auxowner::NotReady;lease.finish(::now_ns()/1000,gAuxOwnerNextUs);return kIOReturnSuccess;
 }
 if(!q.serial&&++gAuxOwnerSerial==0)++gAuxOwnerSerial;
 n48auxowner::Environment env{&phase,AuxOwnerPhase::transfer,AuxOwnerPhase::delay,AuxOwnerPhase::now};
 const bool closed=n48auxowner::executePhase(env,q,o);
 o.round=round;o.serial=gAuxOwnerSerial;
 if(phase.cancelled)o.status=n48auxowner::NotReady;
 check->release();
 if(!closed||phase.aux.engine_held||phase.aux.poisoned){
  lease.retain();o.status=n48auxowner::NotReady;
  phase.refused|=n48auxlive::Terminal|(phase.aux.engine_held?n48auxlive::Engine:0u)|(phase.aux.poisoned?n48auxlive::Fault:0u);
  N48LOG("AUX owner: STOP/release uncertain; DP operation gate retained until reboot");
 }else if(!gAuxOwnerLogged&&o.status==n48auxowner::Ok){
  gAuxOwnerLogged=true;N48LOG("AUX owner: v1 live160 phase completed on physical AUX%u (STOP closed)",q.aux);
 }
 gAuxOwnerRefusal.note(phase.refused);
 if(lease.finish(::now_ns()/1000,gAuxOwnerNextUs))o.status=n48auxowner::NotReady;
 return kIOReturnSuccess;
}
