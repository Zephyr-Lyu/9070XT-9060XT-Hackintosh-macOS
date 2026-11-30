// VCN45-BEGIN
#include "psp_owner.h"
// VCN45-END
#include "vcn_stage.h"
#include "vcn_discovery.h"
#include "vcn_firmware.h"
#include "vcn_ring.h"
#include "amdgpu_init.h"
#include "amdgpu_smu.h"
#include "amdgpu_psp.h"
#include "amdgpu_log.h"
#include "amdgpu_regs.h"
#include "amdgpu_gfx.h"
#include "nbif_v6_3_1.h"
#include <IOKit/IOService.h>
extern "C" {
extern const uint8_t fw_vcn_5_0_0[];
extern const size_t fw_vcn_5_0_0_size;
}
namespace n48vcn {
#define VLOG(fmt,...) AMDGPU_LOG("vcn",fmt,##__VA_ARGS__)
static uint32_t attempted=0; // one attempt per loaded kext lifetime, never reset/retried
static void stop(IOService &service,unsigned stage,const char *why) {
    char s[192]; snprintf(s,sizeof(s),"VCN_STAGE=%u STOP reason=%s",stage,why);
    VLOG("%s",s); service.setProperty("Navi48,VCNStatus",s);
}
static void stopLater(IOService &service,unsigned stage,const char *why) {
    for (unsigned i=2;i<=stage;++i) stop(service,i,why);
}
static bool span(uint64_t off,uint64_t bytes,uint64_t end) {
    return off<=end && bytes<=end-off;
}
// Uses the existing append allocator and LOAD_IP_FW transport unchanged.
// NO setup-TMR, RLC autoload, SMU message, VCPU start, or reload of another IP.
static bool load(IOService &service,amdgpu::DeviceContext &dev,amdgpu::PSPContext &psp,
                 const Discovery &d,const Firmware &f) {
    if (!psp.sosAlive || !psp.ringCreated || !psp.tmrSetUp || !dev.bar0 ||
        !dev.ip.isResolved(amdgpu::IPBlock::MP0)) {
        stop(service,2,"existing-psp-not-ready");return false;
    }
    unsigned count=0;
    for (unsigned i=0;i<d.count;++i) if (d.instance[i].harvest==Harvest::Active) ++count;
    // Check every allocation and transport span BEFORE the first hardware write.
    uint64_t bump=psp.fwBufBumpOffset;
    if (bump>UINT64_MAX-4095) {stop(service,2,"staging-overflow");return false;}
    bump=(bump+4095)&~uint64_t(4095);
    if (!span(bump,uint64_t(count)*f.stagingBytes,psp.fwBufSize) ||
        !span(psp.fwBufVRAMOffset,psp.fwBufSize,dev.bar0Size) ||
        !span(psp.cmdVRAMOffset,amdgpu::kPSPCmdBufSize,dev.bar0Size) ||
        !span(psp.fenceVRAMOffset,amdgpu::kPSPFenceBufSize,dev.bar0Size) ||
        psp.ringSize!=4096 || !span(psp.ringVRAMOffset,psp.ringSize,dev.bar0Size)) {
        stop(service,2,"staging-or-transport-range");return false;
    }
    for (unsigned i=0;i<d.count;++i) {
        const auto &v=d.instance[i];
        if (v.harvest==Harvest::Harvested) continue;
        const uint32_t type=firmwareType(v.ip.instance);
        if (psp.tmr_fw_addr_by_type[type]) {stop(service,2,"already-loaded");return false;}
    }
    for (unsigned inst=0;inst<2;++inst) for (unsigned i=0;i<d.count;++i) {
        const auto &v=d.instance[i];
        if (v.ip.instance!=inst || v.harvest!=Harvest::Active) continue;
        const uint32_t type=firmwareType(inst);
        uint64_t mc=0;
        auto kr=amdgpu::psp_fw_buf_stage(dev,psp,fw_vcn_5_0_0+f.payloadOffset,f.payloadBytes,&mc);
        if (kr!=kIOReturnSuccess || !mc) {stop(service,2,"append-staging-failed");return false;}
        const uint32_t fenceBefore=psp.fenceCounter;
        VLOG("VCN_STAGE=2 LOAD instance=%u type=%u payload=%u mc=%#llx",inst,type,
             f.payloadBytes,(unsigned long long)mc);
        kr=amdgpu::psp_load_ip_fw(dev,psp,mc,f.payloadBytes,type);
        const bool completed=psp.fenceCounter!=fenceBefore &&
            amdgpu::RBAR2_32(dev,psp.fenceVRAMOffset)==psp.fenceCounter;
        // Snapshot ALL 96 raw response bytes, including on timeout. Only a
        // successful submit establishes completion; zeroed/stale bytes do not.
        for (unsigned j=0;j<24;j+=4) {
            const uint64_t p=psp.cmdVRAMOffset+amdgpu::kPSPGfxRespOffset+j*4;
            VLOG("VCN_STAGE=2 RESPONSE instance=%u dw=%u raw=%08x %08x %08x %08x kr=%#x completed=%u",
                inst,j,amdgpu::RBAR2_32(dev,p),amdgpu::RBAR2_32(dev,p+4),
                amdgpu::RBAR2_32(dev,p+8),amdgpu::RBAR2_32(dev,p+12),kr,completed);
        }
        uint64_t tmr=psp.tmr_fw_addr_by_type[type];
        VLOG("VCN_STAGE=2 RESULT instance=%u kr=%#x fence=%u->%u tmr=%#llx",
            inst,kr,fenceBefore,psp.fenceCounter,(unsigned long long)tmr);
        if (kr!=kIOReturnSuccess) {stop(service,2,"psp-load-failed-no-retry-staging-retained");return false;}
        if (tmr<dev.vramMcBase || (tmr&4095) ||
            !span(tmr-dev.vramMcBase,f.cacheBytes,dev.vramSizeBytes)) {
            stop(service,2,"psp-accepted-but-tmr-address-invalid");return false;
        }
    }
    VLOG("VCN_STAGE=2 FW_LOADED (PSP acceptance only; TMR reservation bounds still unqualified)");
    service.setProperty("Navi48,VCNStatus","VCN_STAGE=2 FW_LOADED");
    return true;
}
// 913 (reviewer): stage 3 = what Linux runs on this card: the DPG start through a register table PSP applies (LOAD_IP_FW type 49),
// the END / read-pointer ring test, the DPG stop (vcn_ring.cpp startDpgAndTest; vcn_v5_0_0.c start_dpg_mode / stop_dpg_mode). 912's
// static start with our own TMR address never booted the VCPU (boot E): Linux never takes that path here (soc24.c pg_flags
// VCN | VCN_DPG) and, with PSP-loaded firmware, leaves the firmware window and the stack address to PSP.
// It runs ONCE, INSIDE the SMU boot sequence, between the PowerUpVcn and the PowerDownVcn of that sequence (smu_boot_vcn_hook), so
// the block is off again before any display work: 912 left it powered and the 160 Hz round's DCF precondition refused.
// Resources: a pinned zeroed VRAM workspace (128 KiB stack + 512 KiB context + 4 KiB fw_shared), a 4 KiB ring and a 4 KiB table
// page from the boot VRAM allocator (never freed); doorbell 0x312 (Navi10 map: VCN0_1 = qword 0x188) routed by S2A entry 4;
// no interrupt registration (the test polls), no video workload profile. Every wait is bounded; one attempt per boot.
namespace {
struct Stage3 { amdgpu::DeviceContext *dev; uint64_t mmio; amdgpu::PSPContext *psp; };
bool s3Read(void *p,uint32_t dw,uint32_t *v) {
    auto &s=*static_cast<Stage3 *>(p);
    if (uint64_t(dw)*4+4>s.mmio) return false;
    *v=amdgpu::RREG32(*s.dev,dw); return true;
}
bool s3Write(void *p,uint32_t dw,uint32_t v) {
    auto &s=*static_cast<Stage3 *>(p);
    if (uint64_t(dw)*4+4>s.mmio) return false;
    amdgpu::WREG32(*s.dev,dw,v); return true;
}
bool s3Vram(Stage3 &s,uint64_t mc,const void *src,uint32_t n) {
    auto &d=*s.dev;
    if (mc<d.vramMcBase) return false;
    const uint64_t off=mc-d.vramMcBase;
    if (!n || off>d.bar0Size || n>d.bar0Size-off) return false;
    amdgpu::bar0_memcpy_to_vram(d,off,src,n); return true;
}
bool s3SharedInit(void *p,uint64_t mc,const uint8_t *b,uint32_t n) { return n<=4096 && s3Vram(*static_cast<Stage3 *>(p),mc,b,n); }
bool s3SharedMode(void *p,uint64_t mc,uint8_t mode) { return s3Vram(*static_cast<Stage3 *>(p),mc+17,&mode,1); }   // sq.queue_mode
bool s3RingWrite(void *p,uint64_t mc,const uint32_t *w,uint32_t count) { return s3Vram(*static_cast<Stage3 *>(p),mc,w,count*4u); }
bool s3Flush(void *p) { OSSynchronizeIO(); amdgpu::amdgpu_hdp_flush(*static_cast<Stage3 *>(p)->dev); return true; }
void s3Delay(void *,unsigned us) { IODelay(us); }
bool s3Power(void *,unsigned inst) { return inst==0 && amdgpu::smu_boot_vcn_on_acked()==1u; }
bool s3True(void *) { return true; }
bool s3Routes(void *p,unsigned inst,uint32_t rangeDword,uint32_t,uint32_t,uint32_t) {
    return inst==0 && amdgpu::nbif_v6_3_1_vcn_doorbell_range(*static_cast<Stage3 *>(p)->dev,true,rangeDword)==kIOReturnSuccess;
}
bool s3Publish(void *p,uint32_t dword,uint32_t wptr) {
    auto &d=*static_cast<Stage3 *>(p)->dev;
    if (!d.bar2 || uint64_t(dword)*4+4>d.bar2Size) return false;
    amdgpu::WDOORBELL32(d,uint64_t(dword)*4,wptr); return true;
}
// 914: the IB test's stores / fence load, through BAR0 like every other buffer of this stage
bool s3MemWrite(void *p,uint64_t mc,const uint32_t *w,uint32_t count) { return count && count<=1024 && s3Vram(*static_cast<Stage3 *>(p),mc,w,count*4u); }
bool s3MemRead32(void *p,uint64_t mc,uint32_t *v) {
    auto &d=*static_cast<Stage3 *>(p)->dev;
    if (mc<d.vramMcBase) return false;
    const uint64_t off=mc-d.vramMcBase;
    if (off>d.bar0Size || d.bar0Size-off<4) return false;
    amdgpu::amdgpu_hdp_flush(d); *v=amdgpu::RBAR0_32(d,off); return true;
}
bool s3Sram(void *p,uint64_t mc,const uint32_t *pairs,uint32_t dwords) {
    auto &s=*static_cast<Stage3 *>(p);
    if (!dwords || dwords>128 || !s3Vram(s,mc,pairs,dwords*4u)) return false;
    s3Flush(p);
    const uint32_t fenceBefore=s.psp->fenceCounter;
    const auto kr=amdgpu::psp_load_ip_fw(*s.dev,*s.psp,mc,dwords*4u,49u /* GFX_FW_TYPE_VCN0_RAM */);
    VLOG("VCN_STAGE=3 SRAM table %u dwords at %#llx -> PSP type 49: kr=%#x fence %u->%u",dwords,(unsigned long long)mc,kr,
         fenceBefore,s.psp->fenceCounter);
    return kr==kIOReturnSuccess;
}
const char *s3Error(RingError e) {
    switch (e) { case RingError::Ok:return "ok"; case RingError::Prerequisite:return "prerequisite"; case RingError::Address:return "address";
        case RingError::Owner:return "owner"; case RingError::IO:return "io"; case RingError::PowerTimeout:return "power-timeout";
        case RingError::BootTimeout:return "vcpu-boot-timeout"; case RingError::RingTimeout:return "ring-timeout";
        case RingError::Sram:return "psp-refused-the-register-table"; case RingError::IbTimeout:return "ib-fence-timeout"; }
    return "?";
}
// 914: stage 4 = stage 3 + Linux's kernel IB test after the ring test (amdgpu_vcn_dec_sw_ring_test_ib: a decoder session create
// message and a destroy message, each one IB in VMID 0 with a fence the firmware must write), same place, same power bracket.
void stage3(IOService &service,amdgpu::DeviceContext &dev,amdgpu::PSPContext &psp,amdgpu::BringupContext &ctx,
            const Discovery &d,const Firmware &f,bool ibTest) {
    char s[256];
    const Instance *v=nullptr;
    for (unsigned i=0;i<d.count;++i) if (d.instance[i].ip.instance==0 && d.instance[i].harvest==Harvest::Active) v=&d.instance[i];
    if (!v) {stop(service,3,"no-active-instance-0");return;}
    if (amdgpu::smu_boot_vcn_on_acked()!=1u) {
        snprintf(s,sizeof s,"boot-PowerUpVcn-not-acknowledged-response-%#x",amdgpu::smu_boot_vcn_on_response());stop(service,3,s);return;
    }
    const uint64_t tmr=psp.tmr_fw_addr_by_type[firmwareType(0)];
    const unsigned stage=ibTest?4u:3u;
    amdgpu::VRAMAllocation work{},ring{},table{},ibArea{};
    if (!ctx.gmc.vram_alloc.alloc(0xa1000,0x10000,&work) || !ctx.gmc.vram_alloc.alloc(0x1000,0x4000,&ring) ||
        !ctx.gmc.vram_alloc.alloc(0x1000,0x1000,&table) || (ibTest && !ctx.gmc.vram_alloc.alloc(0x4000,0x1000,&ibArea))) {
        stop(service,stage,"vram-allocation-failed");return;
    }
    Stage3 b{&dev,uint64_t(dev.rmmioSize),&psp};
    static uint8_t zero[4096];
    for (uint64_t o=0;o<0xa1000;o+=sizeof zero) if (!s3Vram(b,work.gpu_va+o,zero,sizeof zero)) {stop(service,3,"workspace-not-cpu-visible");return;}
    if (!s3Vram(b,ring.gpu_va,zero,sizeof zero) || !s3Vram(b,table.gpu_va,zero,sizeof zero)) {stop(service,stage,"ring-or-table-not-cpu-visible");return;}
    if (ibTest) for (uint64_t o=0;o<0x4000;o+=sizeof zero) if (!s3Vram(b,ibArea.gpu_va+o,zero,sizeof zero)) {stop(service,stage,"ib-area-not-cpu-visible");return;}
    s3Flush(&b);
    // The tiling word is for decode, not for the ring test. Inside the SMU boot sequence the GFX stage has not read it yet:
    // read it the same way without touching the context; 0 if GC does not answer yet.
    uint32_t gb=ctx.gfx.gb_addr_config_raw;
    if (!gb) { amdgpu::GFXConfig probe=ctx.gfx; if (amdgpu::gfx_get_gb_addr_config(dev,probe)==kIOReturnSuccess) gb=probe.gb_addr_config_raw; }
    RingResources r{};
    for (unsigned i=0;i<v->ip.numBases && i<16;++i) r.bases[i]=v->ip.bases[i];
    r.numBases=v->ip.numBases<16?v->ip.numBases:16;
    r.mmioBytes=dev.rmmioSize; r.tmr=tmr; r.workspace=work.gpu_va; r.ring=ring.gpu_va; r.sram=table.gpu_va;
    r.cacheBytes=f.cacheBytes; r.ringBytes=0x1000; r.doorbellBaseQword=0x188u; r.instance=0;
    r.gbAddrConfig=gb;
    r.staticPG=false; r.allocationsPinned=true; r.tmrQualified=tmr!=0; r.mmhubQualified=true; r.workspaceZeroed=true;
    r.useDoorbell=true;
    r.ibArea=ibTest?ibArea.gpu_va:0;
    RingIO io{&b,s3Power,s3True,s3True,s3Routes,s3Read,s3Write,s3SharedInit,s3SharedMode,s3RingWrite,s3Publish,s3Flush,s3Delay,s3Sram,
              s3MemWrite,s3MemRead32};
    VLOG("VCN_STAGE=%u BEGIN ib-area=%#llx",stage,(unsigned long long)r.ibArea);
    VLOG("VCN_STAGE=3 BEGIN (DPG, PSP register table) tmr=%#llx workspace=%#llx ring=%#llx table=%#llx gb_addr_config=%#x bases=%#x,%#x doorbell dword %#x",
         (unsigned long long)tmr,(unsigned long long)work.gpu_va,(unsigned long long)ring.gpu_va,(unsigned long long)table.gpu_va,
         r.gbAddrConfig,r.bases[0],r.numBases>1?r.bases[1]:0u,r.doorbellBaseQword*2u+2u);
    const RingResult x=startDpgAndTest(r,io);
    VLOG("VCN_STAGE=3 DETAIL table %u dwords applied %u; start done %u; power status after start %#x, after test %#x, after stop %#x; "
         "UVD_STATUS after test %#x; stop: rptr %#x wptr %#x quiet %u; last reg %#x val %#x",
         x.tableDwords,x.sramApplied?1u:0u,x.bootReady?1u:0u,x.powerAfterStart,x.powerAfterTest,x.powerAfterStop,x.statusAfterTest,
         x.stopRptr,x.stopWptr,x.stopped?1u:0u,x.lastRegister,x.lastValue);
    if (ibTest) {
        VLOG("VCN_STAGE=4 IB test: ran %u, jobs published %u, fence after create %#x (%u us), after destroy %#x (%u us), ok %u",
             x.ibTested?1u:0u,x.ibJobs,x.ibFence[0],x.ibWaitedUs[0],x.ibFence[1],x.ibWaitedUs[1],x.ibOk?1u:0u);
        snprintf(s,sizeof s,"VCN_STAGE=4 %s %s ring rptr %#x->%#x after %u us; ib jobs %u fence %#x (%u us) / %#x (%u us); wptr %#x; "
                 "power %#x/%#x/%#x; stopped %u",x.error==RingError::Ok && x.ibOk?"IB_OK":"STOP",s3Error(x.error),x.rptrBefore,x.rptrAfter,
                 x.waitedUs,x.ibJobs,x.ibFence[0],x.ibWaitedUs[0],x.ibFence[1],x.ibWaitedUs[1],x.wptr,x.powerAfterStart,x.powerAfterTest,
                 x.powerAfterStop,x.stopped?1u:0u);
    } else
    snprintf(s,sizeof s,"VCN_STAGE=3 %s %s rptr %#x->%#x wptr %#x after %u us; table %u applied %u; power %#x/%#x/%#x status %#x; stopped %u",
             x.error==RingError::Ok?"RING_OK":"STOP",s3Error(x.error),x.rptrBefore,x.rptrAfter,x.wptr,x.waitedUs,
             x.tableDwords,x.sramApplied?1u:0u,x.powerAfterStart,x.powerAfterTest,x.powerAfterStop,x.statusAfterTest,x.stopped?1u:0u);
    VLOG("%s",s); service.setProperty("Navi48,VCNStatus",s);
}
}
void runStages(IOService &service,unsigned stage,const uint8_t *data,size_t bytes,
               amdgpu::DeviceContext *dev,amdgpu::PSPContext *psp,bool displayEstablished,amdgpu::BringupContext *ctx) {
// VCN45-BEGIN
    n48psp::Guard pspOwner;
    if (!pspOwner.held) return ;
// VCN45-END
    if (!stage) return;
    if (stage>4) {stop(service,0,"invalid-navi48-vcn-range-expected-0-through-4");return;}
    uint32_t expected=0;
    if (!__atomic_compare_exchange_n(&attempted,&expected,1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) {
        stop(service,stage,"already-attempted");return;
    }
    VLOG("VCN_STAGE=1 BEGIN requested=%u cached-discovery-only",stage);
    Discovery d={};
    const char *error=discover(data,bytes,d);
    if (error) {stop(service,1,error);stopLater(service,stage,"phase-0-discovery-failed");return;}
    service.setProperty("Navi48,VCNInstanceCount",uint64_t(d.count),32);
    for (unsigned i=0;i<d.count;++i) {
        const auto &v=d.instance[i]; const auto &ip=v.ip;
        const char *name=firmwareName(ip.major,ip.minor,ip.revision);
        char s[512],key[48];
        int n=snprintf(s,sizeof(s),"hwid=%u count=%u instance=%u ip=%u.%u.%u raw_revision=%#x capabilities=%#x harvest=%s harvest_table=%s firmware=%s bases(dword)=",
            ip.hwId,d.count,ip.instance,ip.major,ip.minor,ip.revision&0x3f,ip.revision,ip.revision&0xc0,
            v.harvest==Harvest::Unknown?"unknown":v.harvest==Harvest::Harvested?"harvested":"active",
            d.harvestTable?"verified":"absent(offset-0,linux-harvests-nothing)",
            name?name:"unsupported-by-this-port");
        for (unsigned b=0;b<ip.numBases && n>0 && unsigned(n)<sizeof(s);++b)
            n+=snprintf(s+n,sizeof(s)-unsigned(n),"%s%u:%#x",b?",":"",b,ip.bases[b]);
        snprintf(key,sizeof(key),"Navi48,VCNInstance%u",ip.instance);
        service.setProperty(key,s);VLOG("VCN_STAGE=1 DISCOVERY %s",s);
    }
    Firmware f={}; const auto rc=validate(fw_vcn_5_0_0,fw_vcn_5_0_0_size,f);
    if (rc!=FirmwareError::Ok) {
        stop(service,1,firmwareError(rc));stopLater(service,stage,"firmware-unavailable-or-invalid");return;
    }
    VLOG("VCN_STAGE=1 HEADER file=%u header=%u version=%u.%u ip=%u.%u ucode=%#x payload=%u offset=%u crc=%#x staging=%u cache=%u",
        f.fileBytes,f.headerBytes,f.headerMajor,f.headerMinor,f.ipMajor,f.ipMinor,f.version,
        f.payloadBytes,f.payloadOffset,f.crc,f.stagingBytes,f.cacheBytes);
    service.setProperty("Navi48,VCNFirmwareHeader","v1.0 ip5.0; validated sizes, offsets and CRC; authentication belongs to PSP");
    error=loadEligibility(d);
    if (error) {stop(service,1,error);stopLater(service,stage,error);return;}
    VLOG("VCN_STAGE=1 PASS");service.setProperty("Navi48,VCNStatus","VCN_STAGE=1 PASS");
    if (stage==1) return;
    // Reviewer (909): the task's build could never get here (harvest was unknown). Now that the harvest table is read, the PSP LOAD
    // must stay closed in THIS build: no exclusive late-PSP owner is established yet (VCN1_REPORT.md) and stage 1 has not run on the
    // card. A later build flips this constant after that review; the boot argument alone cannot.
    // 911 (reviewer): open. Stage 2 runs only at kext start (before registerService, after nativeBoot), so no user client or
    // round can use PSP meanwhile; it stages [256,440400) with the existing allocator, LOADs type 13 (/58) once per active instance and
    // never retries. Linux loads VCN after RLC_G / autoload too (amdgpu_ucode.h enum order), with the block power-gated (the SMU powers it
    // only at first use), so no SMU message is needed for the LOAD itself.
    static constexpr bool kStage2Qualified=true;
    if (!kStage2Qualified) {stopLater(service,stage,"stage-2-closed-in-this-build-late-psp-exclusion-not-qualified");return;}
    if (f.version!=0x0910d021 || f.fileBytes!=440400 || f.payloadOffset!=256) {
        stopLater(service,stage,"not-the-pinned-vcn-5-0-0-image");return;
    }
    if (!displayEstablished || !dev || !psp) {stopLater(service,stage,"bringup-or-display-owner-not-established");return;}
    if (!load(service,*dev,*psp,d,f)) {if(stage>=3)stop(service,stage,"phase-1-failed");return;}
    if (stage>=3) {
        if (!ctx) {stop(service,stage,"no-bringup-context");return;}
        stage3(service,*dev,*psp,*ctx,d,f,stage==4);
    }
}
}
