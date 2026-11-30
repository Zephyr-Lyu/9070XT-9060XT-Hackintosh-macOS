// Private boot scope only. Reuse the proven address/ownership guard, not the
// runtime user-client path. The probe itself only reads tables1/8.
static n48odprobe::Report gZeroRpmProbe;
static uint32_t gZeroRpmProbePublished;
const n48odprobe::Report*smu_zero_rpm_probe_record() {
    return __atomic_load_n(&gZeroRpmProbePublished,__ATOMIC_ACQUIRE)?&gZeroRpmProbe:nullptr;
}
struct SmuZeroRpmIO:SmuBoardBootIO {
    bool prepare(uint32_t byte,uint32_t bytes) {
        if(bytes!=n48odprobe::RawBytes || !owns(epoch) || !dev.bar0 ||
           !navi48_bar0_write_combined() || (byte!=0xa5 && byte!=0x5a) ||
           offset>dev.bar0Size || bytes>dev.bar0Size-offset ||
           offset>dev.vramLimit || bytes>dev.vramLimit-offset ||
           RREG32(dev,n48dal::kPpsmcResp)!=1 || RREG32(dev,n48dal::kRegResp)!=1)return false;
        bar0_memset_vram(dev,offset,byte*0x01010101u,bytes);
        __asm__ __volatile__("mfence" ::: "memory");
        const volatile uint8_t*raw=dev.bar0+offset;
        for(uint32_t i=0;i<bytes;++i)if(raw[i]!=byte)return false;
        return owns(epoch);
    }
    bool transfer(uint32_t table,uint64_t end,n48board::Reply&out) {
        out={};uint32_t dal[3]{};
        if((table!=1 && table!=8) || !owns(epoch) || now()>=end ||
           RREG32(dev,n48dal::kPpsmcResp)!=1 || RREG32(dev,n48dal::kRegResp)!=1 ||
           serial()==UINT64_MAX)return false;
        probe_mailbox_snapshot(dev,dal,n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp);
        if(!owns(epoch) || now()>=end)return false;
        smu_boot_dpm_before_ppsmc(PPSMC::TransferTableSmu2Dram,table);
        smu_note_traffic();out.sent=1;
        WREG32(dev,n48dal::kPpsmcResp,0);WREG32(dev,n48dal::kPpsmcArg,table);
        WREG32(dev,n48dal::kPpsmcMsg,PPSMC::TransferTableSmu2Dram);
        for(unsigned n=0;n<101;++n) {
            if(!owns(epoch) || now()>=end)return false;
            out.response=RREG32(dev,n48dal::kPpsmcResp);
            if(out.response)break;
            IOSleep(1);
        }
        if(!owns(epoch) || now()>=end ||
           (out.response!=SMUResp::OK && out.response!=SMUResp::UnknownCmd) ||
           RREG32(dev,n48dal::kPpsmcMsg)!=PPSMC::TransferTableSmu2Dram)return false;
        out.value=RREG32(dev,n48dal::kPpsmcArg);
        uint32_t after[3]{};probe_mailbox_snapshot(dev,after,n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp);
        for(unsigned i=0;i<3;++i)if(dal[i]!=after[i])return false;
        return owns(epoch);
    }
    bool copy(uint8_t*dst,uint32_t bytes) {
        if(bytes!=n48odprobe::RawBytes || !owns(epoch))return false;
        const volatile uint8_t*src=dev.bar0+offset;
        __asm__ __volatile__("mfence" ::: "memory");
        for(uint32_t i=0;i<bytes;++i)dst[i]=src[i];
        __asm__ __volatile__("mfence" ::: "memory");
        for(uint32_t i=0;i<bytes;++i)if(dst[i]!=src[i])return false;
        __asm__ __volatile__("mfence" ::: "memory");
        return owns(epoch);
    }
};
#include "kernel_smu_zero_rpm_apply.inc"
#include "kernel_smu_fan_generic.inc"   // UNI: fan settings for any board
// roadmap-4k160 886 (see amdgpu_smu.h)
static uint32_t gZeroRpmKept;
bool smu_zero_rpm_kept(){return __atomic_load_n(&gZeroRpmKept,__ATOMIC_ACQUIRE)!=0u;}
bool smu_zero_rpm_policy(bool*zeroOn,uint64_t*epoch){
    if(!zeroOn||!epoch)return false;
    *zeroOn=false;*epoch=0;
    const auto*probe=smu_zero_rpm_probe_record();
    // UNI: a generic setting in force answers first (any board; the exact-board record below is then Skipped or absent).
    if(const auto*g=smu_fan_generic_record(); g && probe && n48fan::confirmed(*g) && n48fan::qualifyGeneric(*probe)==n48zero::Reason::None){
        *zeroOn=g->payload[n48fan::OdZero]==1;*epoch=probe->profile.epoch;
        return true;
    }
    if(!probe||n48zero::qualification(*probe)!=n48zero::Reason::None)return false;
    const auto*od=smu_zero_rpm_override_record();
    if(smu_zero_rpm_kept()){
        // Kept: nothing was uploaded, so no override record exists; the second table read of this boot says what the firmware does.
        if(od)return false;
        *zeroOn=n48zero::kept_on(probe->samples[2].raw);*epoch=probe->profile.epoch;
        return true;
    }
    if(!od||!n48zero::confirmedOff(*od))return false;
    *epoch=od->profile.epoch;
    return true;
}
static bool smu_zero_rpm_capture_then_features(DeviceContext&dev,const SmuScpmPolicy&scpm,
        uint32_t fw,uint32_t abi,uint32_t&lo,uint32_t&hi) {
    uint32_t option=0,disable=0;
    (void)PE_parse_boot_argn("navi48-zero-rpm-probe",&option,sizeof(option));
    (void)PE_parse_boot_argn("navi48-zero-rpm-off",&disable,sizeof(disable));
    // roadmap-4k160 886: NVRAM navi48-zero-rpm=1 keeps the firmware's Zero RPM: the same table reads, no override upload.
    bool keep=false;
    if(disable==1 && ::navi48_nvram_u32("navi48-zero-rpm")==1u){keep=true;option=1;disable=0;}
    __atomic_store_n(&gZeroRpmKept,keep?1u:0u,__ATOMIC_RELEASE);
    const bool generic=smu_fan_generic_request();   // UNI: NVRAM navi48-fan-zero / navi48-fan-curve
    if(option!=1 && disable!=1 && !generic)return true;
    if(!smu_704_current(dev) || gZeroRpmProbe.state!=n48odprobe::State::Absent){SMU_LOG("fan tables: refused before the read: setup current %u, probe state %u (0 = not yet read)",smu_704_current(dev)?1u:0u,unsigned(gZeroRpmProbe.state));return false;}
    const auto epoch=__atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE);
    const auto start=probe_now_us();if(start>UINT64_MAX-n48odprobe::BudgetUs)return false;
    SmuZeroRpmIO io{{dev,epoch,gDriverTableBootAddress.offset,start+n48odprobe::BudgetUs}};
    const bool ok=n48odprobe::capture(io,gZeroRpmProbe,{fw,abi,scpm.rawStatus,lo,hi,0,epoch});
    __atomic_store_n(&gZeroRpmProbePublished,1u,__ATOMIC_RELEASE);
    if(!ok){(void)smu_704_quarantine();return false;}
    if(disable==1 && !generic) {
        // 0.0.969's switch, unchanged: the exact-board upload first.
        if(!smu_zero_rpm_apply_boot(dev,epoch)){(void)smu_704_quarantine();return false;}
        // UNI: another board's tables (the exact path only skipped, it sent nothing): the same request through the generic path.
        if(gZeroRpmOverride.state==n48zero::State::Skipped && gZeroRpmOverride.reason==n48zero::Reason::Layout) {
            gFanRequest.zero=0;
            if(!smu_fan_generic_apply(dev,epoch)){(void)smu_704_quarantine();return false;}
        }
    } else if(generic) {
        if(disable==1 && gFanRequest.zero<0)gFanRequest.zero=0;   // the old switch still means "fans always turn"
        if(!smu_fan_generic_apply(dev,epoch)){(void)smu_704_quarantine();return false;}
    }
    if(!gZeroRpmProbe.attempted)return true;
    // Keep legacy preconditions real after these optional table reads.
    lo=hi=0;
    if(smu_704_send(dev,PPSMC::GetRunningSmuFeaturesLow,0,&lo)!=kIOReturnSuccess ||
       smu_704_send(dev,PPSMC::GetRunningSmuFeaturesHigh,0,&hi)!=kIOReturnSuccess)return false;
    const auto required=n48dpmem::BootRequiredFeatures | ((disable==1 || keep || generic) ? 1u<<29 : 0u);   // 886: the automatic fan is required either way (UNI: also with a generic setting)
    return smu_704_current(dev) && (lo&required)==required;
}
