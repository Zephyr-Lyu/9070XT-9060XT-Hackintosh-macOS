// VCN50-BEGIN
#include "vcn50.h"
// VCN50-END
// VCN45-BEGIN
// VCN48-BEGIN
#include "vcn_service.h"
// VCN48-END
#include "vcn_runtime45.h"
// VCN46-BEGIN
#include "vcn_runtime46.h"
#include <kern/clock.h>
// VCN46-END
#include "vcn_discovery.h"
#include "vcn_firmware.h"
#include "vcn_regs_5_0_0.h"
#include "amdgpu_init.h"
#include "amdgpu_psp.h"
#include "amdgpu_gfx.h"
#include "amdgpu_log.h"
#include <IOKit/IOService.h>
#include <IOKit/IOBufferMemoryDescriptor.h> // REVIEW 936
#include "amdgpu_sysmem.h" // REVIEW 936
extern "C" {extern const uint8_t fw_vcn_5_0_0[];extern const size_t fw_vcn_5_0_0_size;}
namespace n48vcnrt {
// All mutable fields below are accessed under the R1 busy admission. Allocator
// records survive partial allocation, failure, down and subsequent up brackets.
static amdgpu::VRAMAllocation areas[4]{};
static ResourceState pinned{};
static n48vcn::RingResources resource{};
static uint64_t historySequence=0,retainedAddress[4]={},knownTmr=0;
static uint32_t retainedMask=0,attemptedMask=0;
static const uint8_t zero[4096]={};
bool retained(){return pinned.attempted;}
static void addresses(Report&r) {
 for(unsigned i=0;i<4;++i){
  r.test.addresses[i]=areas[i].gpu_va;
  if(areas[i].size){r.test.retainedMask|=1u<<i;__atomic_store_n(&retainedAddress[i],areas[i].gpu_va,__ATOMIC_RELEASE);}
 }
 __atomic_store_n(&retainedMask,r.test.retainedMask,__ATOMIC_RELEASE);
}
Code resources(amdgpu::BringupContext&ctx,Report&r) {
 r.test.phase=1;
 struct Allocator {amdgpu::BringupContext&ctx;Code allocate(){return n48vcnrt::allocate(ctx,areas);}} allocator{ctx};
 const auto c=onceResources(pinned,reinterpret_cast<uintptr_t>(&ctx),allocator);
 addresses(r);return c;
}
namespace {
struct Backend {amdgpu::DeviceContext&dev;amdgpu::PSPContext&psp;Report&r;};
// VCN48-BEGIN
// VCN50-BEGIN
bool current(void*){return !n48vcn50::cancelled()&&enabled()&&powerReserved()&&amdgpu::vcnrtOwnerHeld()&&n48psp::held();}
#if 0
// VCN50-END
bool current(void*){return enabled()&&powerReserved()&&amdgpu::vcnrtOwnerHeld()&&n48psp::held();}
// VCN50-BEGIN
#endif
// VCN50-END
#if 0
// VCN48-END
bool current(void*){return enabled()&&reserved()&&amdgpu::vcnrtOwnerHeld()&&n48psp::held();}
// VCN48-BEGIN
#endif
// VCN48-END
bool mem(Backend&b,uint64_t mc,uint32_t bytes) {
 if(!current(&b)||mc<b.dev.vramMcBase||!n48psp::span(mc-b.dev.vramMcBase,bytes,b.dev.bar0Size))return false;
 // A CPU callback may address ONLY our pinned allocations, never a caller's MC.
 for(const auto&a:areas)if(mc>=a.gpu_va&&n48psp::span(mc-a.gpu_va,bytes,a.size))return true;
 return false;
}
bool copy(Backend&b,uint64_t mc,const void*src,uint32_t bytes) {
 if(!src||!bytes||!mem(b,mc,bytes))return false;
 amdgpu::bar0_memcpy_to_vram(b.dev,mc-b.dev.vramMcBase,src,bytes);return true;
}
bool read(void*p,uint32_t a,uint32_t*v){auto&b=*static_cast<Backend*>(p);
 if(!current(p)||uint64_t(a)*4+4>b.dev.rmmioSize)return false;*v=amdgpu::RREG32(b.dev,a);return true;}
bool write(void*p,uint32_t a,uint32_t v){auto&b=*static_cast<Backend*>(p);
 if(!current(p)||uint64_t(a)*4+4>b.dev.rmmioSize)return false;amdgpu::WREG32(b.dev,a,v);return true;}
bool flush(void*p){auto&b=*static_cast<Backend*>(p);if(!current(p))return false;
 OSSynchronizeIO();amdgpu::amdgpu_hdp_flush(b.dev);return true;}
bool shared(void*p,uint64_t mc,const uint8_t*src,uint32_t bytes){auto&b=*static_cast<Backend*>(p);
 return bytes<=4096&&copy(b,mc,zero,4096)&&copy(b,mc,src,bytes);}
bool mode(void*p,uint64_t mc,uint8_t value){auto&b=*static_cast<Backend*>(p);
 // HOLD_OFF is an OR in Linux; preserve any other firmware queue bits.
 if(!mem(b,mc+17,1))return false;
 if(value==2)value|=b.dev.bar0[mc-b.dev.vramMcBase+17];
 return copy(b,mc+17,&value,1);}
bool words(void*p,uint64_t mc,const uint32_t*w,uint32_t n){return n&&n<=1024&&copy(*static_cast<Backend*>(p),mc,w,n*4);}
bool fence(void*p,uint64_t mc,uint32_t*v){auto&b=*static_cast<Backend*>(p);
 if(!mem(b,mc,4)||!flush(p))return false;*v=amdgpu::RBAR0_32(b.dev,mc-b.dev.vramMcBase);return true;}
void delay(void*,unsigned us){IODelay(us);}
bool power(void*p,unsigned inst){return inst==0&&current(p);} // ACK was established by R1; no SMU call here
bool unusedRoutes(void*,unsigned,uint32_t,uint32_t,uint32_t,uint32_t){return false;}
bool unusedPublish(void*,uint32_t,uint32_t){return false;} // Linux use_doorbell=false set_wptr path
bool table(void*p,uint64_t mc,const uint32_t*w,uint32_t n){auto&b=*static_cast<Backend*>(p);
 if(!n||n>128||!words(p,mc,w,n)||!flush(p))return false;
 b.r.test.phase=4;
 const auto kr=amdgpu::psp_load_ip_fw(b.dev,b.psp,mc,n*4,49u);
 b.r.test.table=n48psp::evidence();b.r.test.table.kr=uint32_t(kr);
 return kr==kIOReturnSuccess;
}
}
Code prepare(amdgpu::BringupContext&ctx,const uint8_t*data,size_t bytes,Report&r,bool keepWorkspace) {
 using namespace amdgpu;using namespace n48vcn;
 r.test.phase=2;
 if(!current(nullptr)||!pinned.ready||pinned.context!=reinterpret_cast<uintptr_t>(&ctx)||!ctx.dev)return Code::Owner;
 auto&d=*ctx.dev;auto&p=ctx.psp;
 Discovery found{};Firmware fw{};
 if(discover(data,bytes,found)||loadEligibility(found))return Code::Discovery;
 // This runtime owner powers only instance 0; do not stage an unowned second IP.
 if(found.count!=1||found.instance[0].ip.instance!=0||found.instance[0].harvest!=Harvest::Active)return Code::Discovery;
 const auto&v=found.instance[0];
 if(validate(fw_vcn_5_0_0,fw_vcn_5_0_0_size,fw)!=FirmwareError::Ok||fw.version!=0x0910d021||
    fw.fileBytes!=440400||fw.payloadOffset!=256)return Code::Firmware;
 r.firmware=1;
 if(!d.bar0||!d.rmmio||!p.sosAlive||!p.ringCreated||!p.tmrSetUp||!d.ip.isResolved(IPBlock::MP0)||
    !ctx.gmc.mmhub.inited||!ctx.gmc.mmhub.gart_enabled)return Code::Device;
 if(!n48psp::span(p.fwBufVRAMOffset,p.fwBufSize,d.bar0Size)||
    !n48psp::span(p.cmdVRAMOffset,kPSPCmdBufSize,d.bar0Size)||
    !n48psp::span(p.fenceVRAMOffset,kPSPFenceBufSize,d.bar0Size)||p.ringSize!=4096||
    !n48psp::span(p.ringVRAMOffset,p.ringSize,d.bar0Size))return Code::Resources;
 for(const auto&a:areas)if(!a.gpu_va||a.gpu_va<d.vramMcBase||
    !n48psp::span(a.gpu_va-d.vramMcBase,a.size,d.bar0Size))return Code::Resources;
 resource={};
 for(unsigned i=0;i<v.ip.numBases&&i<16;++i)resource.bases[i]=v.ip.bases[i];
 resource.numBases=v.ip.numBases;resource.mmioBytes=d.rmmioSize;
 resource.workspace=areas[0].gpu_va;resource.ring=areas[1].gpu_va;resource.sram=areas[2].gpu_va;
 resource.ringBytes=4096;resource.cacheBytes=fw.cacheBytes;resource.instance=0;
 resource.gbAddrConfig=ctx.gfx.gb_addr_config_raw;resource.useDoorbell=false;resource.strictRuntime=true;
 resource.allocationsPinned=true;resource.mmhubQualified=true;
 uint32_t check[128];if(!dpgTable(resource,check))return Code::Discovery;
 // Stage exactly the validated payload used by boot stage 2, only if absent.
 uint64_t tmr=__atomic_load_n(&p.tmr_fw_addr_by_type[13],__ATOMIC_ACQUIRE);
 if(!tmr){
  uint64_t bump=p.fwBufBumpOffset;
  if(bump>UINT64_MAX-4095)return Code::Resources;
  bump=(bump+4095)&~uint64_t(4095);
  if(!n48psp::span(bump,fw.stagingBytes,p.fwBufSize))return Code::Resources;
  uint64_t mc=0;
  auto kr=psp_fw_buf_stage(d,p,fw_vcn_5_0_0+fw.payloadOffset,fw.payloadBytes,&mc);
  if(kr!=kIOReturnSuccess||!mc)return Code::Resources;
  r.test.phase=3;
  kr=psp_load_ip_fw(d,p,mc,fw.payloadBytes,13u);
  r.test.fw=n48psp::evidence();r.test.fw.kr=uint32_t(kr);
  if(kr!=kIOReturnSuccess)return Code::PspUncertain;
  tmr=__atomic_load_n(&p.tmr_fw_addr_by_type[13],__ATOMIC_ACQUIRE);
 }
 r.test.tmr=tmr;
 __atomic_store_n(&knownTmr,tmr,__ATOMIC_RELEASE);
 if(tmr<d.vramMcBase||(tmr&4095)||!n48psp::span(tmr-d.vramMcBase,fw.cacheBytes,d.vramSizeBytes)){
  n48psp::poison();return Code::PspUncertain;
 }
 r.firmware|=2;resource.tmr=tmr;resource.tmrQualified=true;
 // No earlier attempt can still reference these areas: a failed attempt
 // quarantines the state; a successful one required verified stop.
 // 10 Dec (0.1.145): a restart under KEPT decoder sessions (after a proven stop for a display change) leaves the workspace
 // (areas[0]: the firmware's stack, its 512 KiB context and fw_shared) as the stopped firmware left it. The firmware keeps every
 // session's state there: Linux never clears it between a power gate and the next start (the idle gate of vcn_v5_0_0.c with a
 // paused video), and its sessions go on. 0.1.144 cleared it and replayed the CREATE message: the first picture after that
 // (an inter picture for a session the firmware had just been told was new) never returned (card 10 Dec: stage 5, fence not
 // written after 1.1 s, UVD_STATUS 0x26, the stop afterwards not proven). The ring and the register table are cleared as before.
 Backend b{d,p,r};
 for(unsigned i=0;i<sizeof areas/sizeof areas[0];++i){
  const auto&a=areas[i];if(keepWorkspace&&i==0u)continue;
  for(uint64_t off=0;off<a.size;off+=sizeof zero)
   if(!copy(b,a.gpu_va+off,zero,sizeof zero))return Code::Resources;
 }
 if(!flush(&b))return Code::Resources;
 resource.workspaceZeroed=true;
 return Code::Ok;
}
Code test(amdgpu::BringupContext&ctx,bool ib,Report&r) {
 Backend b{*ctx.dev,ctx.psp,r};
 resource.ibArea=ib?areas[3].gpu_va:0;
 n48vcn::RingIO io{&b,power,current,current,unusedRoutes,read,write,shared,mode,words,unusedPublish,flush,delay,table,words,fence};
 r.test.phase=4;
 r.test.ring=n48vcn::startDpgAndTest(resource,io);
 const auto&x=r.test.ring;
 r.test.phase=5;
 if(n48psp::poisoned())return Code::PspUncertain;
 if(!x.stopped)return Code::StopFailed;
 if(x.error!=n48vcn::RingError::Ok)return ib&&x.ibTested?Code::IbFailed:Code::RingFailed;
 if(ib&&(!x.ibOk||x.ibJobs!=2||x.ibFence[0]!=1||x.ibFence[1]!=2))return Code::IbFailed;
 r.test.phase=6;return Code::Ok;
}
// VCN46-BEGIN
#include "vcn_runtime46_backend.inc"
// VCN46-END
void publish45(IOService&s,Report&r,uint64_t*out) {
 // Publish only atomic cached resource facts on concurrent busy refusals.
 // Status/down must continue to say retained=0xf after a successful stop.
 r.test.retainedMask=__atomic_load_n(&retainedMask,__ATOMIC_ACQUIRE);
 for(unsigned i=0;i<4;++i)r.test.addresses[i]=__atomic_load_n(&retainedAddress[i],__ATOMIC_ACQUIRE);
 r.test.tmr=__atomic_load_n(&knownTmr,__ATOMIC_ACQUIRE);
 r.test.attempted=__atomic_fetch_or(&attemptedMask,r.test.attempted,__ATOMIC_ACQ_REL)|r.test.attempted;
 r.test.pspPoisoned=n48psp::poisoned();
 if(out)pack45(r,out);
// VCN46-BEGIN
 cached46(r);if(out)pack46(r,out);
// VCN46-END
 // Individual bounded slot properties use IORegistry's own property lock.
 // No shared mutable text buffer; even concurrent busy refusals get a record.
 const uint64_t seq=__atomic_add_fetch(&historySequence,1ull,__ATOMIC_RELAXED);
 char line[HistoryLineBytes],key[48];
// VCN46-BEGIN
 const unsigned used=format45(r,seq,line,sizeof line);
 if(used<sizeof line)format46(r,line+used,sizeof line-used);
#if 0
// VCN46-END
 format45(r,seq,line,sizeof line);
// VCN46-BEGIN
#endif
// VCN46-END
 snprintf(key,sizeof key,"Navi48,VCNRuntimeHistory%02u",historySlot(seq));
 s.setProperty(key,line);s.setProperty("Navi48,VCNRuntime",line);
 AMDGPU_LOG("vcnrt","%s",line);
}
}
// VCN45-END
// VCN48-BEGIN
#include "vcn_service_backend.inc"
// VCN48-END
// VCN50-BEGIN
namespace n48vcn50 {
void publish(IOService&s,const Evidence&e){
 const auto seq=__atomic_add_fetch(&n48vcnrt::historySequence,1ull,__ATOMIC_RELAXED);
// VCN55-BEGIN
// VCN60-BEGIN
 char key[48],line[1280];
#if 0
// VCN60-END
 char key[48],line[960];
// VCN60-BEGIN
#endif
// VCN60-END
#if 0
// VCN55-END
 char key[48],line[640];
// VCN55-BEGIN
#endif
// VCN55-END
 snprintf(key,sizeof key,"Navi48,VCNRuntimeHistory%02u",n48vcnrt::historySlot(seq));
// VCN55-BEGIN
 snprintf(line,sizeof line,"VCN55 seq=%llu time_us=%llu request_us=%llu event=%u token=%u epoch=%u capability_epoch=%llu generation=%u flags=%x receipt=%llu->%llu serial=%llu->%llu sent=%u response=%x DID=%x kHz=%u ODM0_4f8a=%08x ODM2_4faa=%08x sticky=%x/%x layout=%s secondary_pipe=%u secondary_token=%u secondary_generation=%u secondary_session=%u OTG0_delta=%u OTG1_delta=%u OTG2_delta=%u window_us=%u emergency=%u",
  (unsigned long long)seq,(unsigned long long)e.timeUs,(unsigned long long)e.requestUs,e.event,e.token,e.epoch,(unsigned long long)e.capabilityEpoch,e.generation,e.flags,(unsigned long long)e.receiptBefore,(unsigned long long)e.receiptAfter,
  (unsigned long long)e.serialBefore,(unsigned long long)e.serialAfter,e.sent,e.response,e.did,e.khz,e.odm0,e.odm2,e.odm0&0x400u,e.odm2&0x400u,
  n48vcn55::name(static_cast<n48vcn55::Layout>(e.layout)),e.secondaryPipe,e.secondaryToken,e.secondaryGeneration,e.secondarySession,e.frames0,e.frames1,e.frames2,e.elapsedUs,e.reason);
#if 0
// VCN55-END
 snprintf(line,sizeof line,"VCN50 seq=%llu time_us=%llu request_us=%llu event=%u token=%u epoch=%u capability_epoch=%llu generation=%u flags=%x receipt=%llu->%llu serial=%llu->%llu sent=%u response=%x DID=%x kHz=%u ODM0_4f8a=%08x ODM2_4faa=%08x sticky=%x/%x OTG0_delta=%u OTG2_delta=%u window_us=%u emergency=%u",
  (unsigned long long)seq,(unsigned long long)e.timeUs,(unsigned long long)e.requestUs,e.event,e.token,e.epoch,(unsigned long long)e.capabilityEpoch,e.generation,e.flags,(unsigned long long)e.receiptBefore,(unsigned long long)e.receiptAfter,
  (unsigned long long)e.serialBefore,(unsigned long long)e.serialAfter,e.sent,e.response,e.did,e.khz,e.odm0,e.odm2,e.odm0&0x400u,e.odm2&0x400u,e.frames0,e.frames2,e.elapsedUs,e.reason);
// VCN55-BEGIN
#endif
// VCN55-END
// VCN56-BEGIN
 // Preserve the HDMI165 history record byte for byte. Unknown baselines are
 // reported as zero, never substituted with the old DID25 qualification.
// VCN57-BEGIN
 if(e.layout==n48vcn55::Pipe1Dp165){
  const auto used=strlen(line);
  if(used<sizeof line)snprintf(line+used,sizeof line-used,
   " entry_DID=%u held_DID=%u DCF_receipt=%llu landing=%s",
   e.entryDid57,e.heldDid57,(unsigned long long)e.clockReceipt57,
   e.landedDid57==24u?"landed 24":e.landedDid57==25u?"landed 25":"unproven");
 }else
// VCN57-END
 if(e.layout!=n48vcn55::Hdmi165){
  const auto used=strlen(line);
  if(used<sizeof line)snprintf(line+used,sizeof line-used," steady_DID=%x steady_kHz=%u power_cycle_proven=%u",
   e.steadyDid,e.steadyKHz,e.powerCycleProven);
 }
// VCN56-END
// VCN60-BEGIN
 if(e.layout==n48vcn55::Pipe1Dp165){
  const auto used=strlen(line);if(used<sizeof line)snprintf(line+used,sizeof line-used,
   " v60_pred=%u:%s raw=%08x last=%u:%08x strict=%u:%08x rechecks=%u outcome=%u",
   e.predicate60,n48vcn60::name(e.predicate60),e.raw60,e.lastPredicate60,e.lastRaw60,
   e.strictPredicate60,e.strictRaw60,e.rechecks60,e.outcome60);
 }
// VCN60-END
 {uint32_t m=0,rp=0,us=0;amdgpu::vcnrtSendLast(m,rp,us);const auto used=strlen(line);   // 0.1.102
  if(used<sizeof line)snprintf(line+used,sizeof line-used," smu_msg=%x smu_resp=%x smu_us=%u",m,rp,us);}
 s.setProperty(key,line);s.setProperty("Navi48,VCNRuntime",line);AMDGPU_LOG("vcnrt","%s",line);
 {char ps[260];n48dcn::vcnrtPstateReport(ps,sizeof ps);if(ps[0]){s.setProperty("Navi48,N44VcnPstate",ps);AMDGPU_LOG("vcnrt","p-state trial: %s",ps);}}   // 0.1.104
}
}
// VCN50-END
