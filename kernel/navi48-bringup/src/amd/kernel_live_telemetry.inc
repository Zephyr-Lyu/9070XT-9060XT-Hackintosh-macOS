// Included within amdgpu after private704 setup and all SMU definitions.
// No background worker, no arbitrary MMIO API, no policy setter.
#include "smu_board_reference.h"
// kernel_smu_table_hdp.inc is included earlier in smu_v14_0.cpp (E7c).
static n48live::State gLiveMetricsState;
struct LiveMetricsIO;
static LiveMetricsIO *gLiveMetricsActive;
struct LiveMetricsIO {
    const DeviceContext &dev;
    const n48captureboot::ReadTicket &ticket;
    n48live::Binding binding;
    uint64_t offset{},deadline{};
    const volatile uint32_t *pinnedMmio=dev.rmmio;
    const uint64_t pinnedMmioBytes=dev.rmmioSize;
    uint32_t completedPpsmc[3]{},completedDal[3]{};
    // A deadline ends the request, not the lifetime-pinned mapping. This is
    // only for six final read-only mailbox dwords after polling has stopped.
    // Cancellation, a changed mapping or a foreign owner still permits no IO.
    bool retained_mailboxes() const {
        return ticket.current(&dev,reinterpret_cast<uintptr_t>(current_thread())) &&
            __atomic_load_n(&gSmuOwner,__ATOMIC_ACQUIRE)==current_thread() && gSmuDepth &&
            __atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE)==binding.generation &&
            dev.smuMetrics.activeGeneration==binding.generation && pinnedMmio &&
            dev.rmmio==pinnedMmio && dev.rmmioSize==pinnedMmioBytes &&
            uint64_t(n48dal::kPpsmcResp)*4+4<=pinnedMmioBytes;
    }
    bool owns(const n48live::Binding&b) {
        if(!n48live::same(binding,b) || !retained_mailboxes() || probe_now_us()>=deadline ||
           __atomic_load_n(&gSmuOwner,__ATOMIC_ACQUIRE)!=current_thread() || !gSmuDepth ||
           !dev.smuOnline || smu_dp_policy_owned() || smu_query_probe_owned() ||
           __atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE)!=b.generation ||
           dev.smuMetrics.activeGeneration!=b.generation ||
           !smu_boot_dpm_current(dev,b.capabilityEpoch) || !smu_boot_clock_policy_known(dev) ||
           !gDriverTableBootAddress.acknowledged || gDriverTableBootAddress.dev!=&dev ||
           !gDriverTableBootAddress.serial || gDriverTableBootAddress.serial>smu_traffic_serial() ||
           gDriverTableBootAddress.bar0!=dev.bar0 || gDriverTableBootAddress.offset!=offset ||
           dev.vramMcBase>UINT64_MAX-offset || gDriverTableBootAddress.mc!=dev.vramMcBase+offset ||
           !dev.vramMcBase || !dev.bar0 || !navi48_bar0_write_combined() || (offset&0xffffu) ||
           (gDriverTableBootAddress.mc&0xffffu) || offset>dev.bar0Size ||
           kSMUDriverTableSize>dev.bar0Size-offset || offset>dev.vramLimit ||
           kSMUDriverTableSize>dev.vramLimit-offset || offset>dev.vramSizeBytes ||
           kSMUDriverTableSize>dev.vramSizeBytes-offset)return false;
        return ticket.current(&dev,reinterpret_cast<uintptr_t>(current_thread())) &&
            __atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE)==b.generation;
    }
    uint64_t now(){return probe_now_us();}
    uint64_t serial(){return smu_traffic_serial();}
    bool idle(Navi48LiveTelemetry&r) {
        if(!owns(binding))return false;
        probe_mailbox_snapshot(dev,r.ppsmc_before,n48dal::kPpsmcMsg,n48dal::kPpsmcArg,n48dal::kPpsmcResp);
        probe_mailbox_snapshot(dev,r.dal_before,n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp);
        return r.ppsmc_before[2]==1 && r.dal_before[2]==1 && owns(binding);
    }
    bool prepare(uint8_t poison) {
        if(!owns(binding) || !smu_table_hdp_available(dev))return false;
        bar0_memset_vram(dev,offset,uint32_t(poison)*0x01010101u,n48board::RawBytes);
        if(!smu_table_publish_cpu_writes(dev,[&]{return owns(binding);}))return false;
        const volatile uint8_t *p=dev.bar0+offset;
        for(unsigned i=0;i<n48board::RawBytes;++i)if(p[i]!=poison)return false;
        return owns(binding);
    }
    bool transfer(uint64_t end,Navi48LiveTelemetry&r) {
        if(!owns(binding) || now()>=end || serial()!=r.serial_before)return false;
        uint32_t pp[3]{},dal[3]{};
        probe_mailbox_snapshot(dev,pp,n48dal::kPpsmcMsg,n48dal::kPpsmcArg,n48dal::kPpsmcResp);
        probe_mailbox_snapshot(dev,dal,n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp);
        for(unsigned i=0;i<3;++i)if(pp[i]!=r.ppsmc_before[i] || dal[i]!=r.dal_before[i])return false;
        if(!owns(binding) || now()>=end)return false;
        smu_boot_dpm_before_ppsmc(PPSMC::TransferTableSmu2Dram,kSMUTableMetrics);
        // The narrow preservation rule above must not have changed the epoch.
        if(!owns(binding))return false;
        smu_note_traffic();
        WREG32(dev,n48dal::kPpsmcResp,0);
        WREG32(dev,n48dal::kPpsmcArg,kSMUTableMetrics);
        WREG32(dev,n48dal::kPpsmcMsg,PPSMC::TransferTableSmu2Dram);
        uint64_t last=now();
        for(unsigned i=0;i<101;++i){
            const auto t=now();if(t<last || t>=end || !owns(binding))break;last=t;
            ++r.polls;r.response=RREG32(dev,n48dal::kPpsmcResp);
            if(r.response)break;
            IOSleep(1);
        }
        if(!retained_mailboxes())return false;
        probe_mailbox_snapshot(dev,r.ppsmc_after,n48dal::kPpsmcMsg,n48dal::kPpsmcArg,n48dal::kPpsmcResp);
        probe_mailbox_snapshot(dev,r.dal_after,n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp);
        r.response=r.ppsmc_after[2];
        r.observed_message=r.ppsmc_after[0];r.reply_value=r.ppsmc_after[1];
        if(!owns(binding) || now()<last || now()>=end || r.response!=1 ||
           r.ppsmc_after[0]!=PPSMC::TransferTableSmu2Dram || r.ppsmc_after[2]!=1)return false;
        for(unsigned i=0;i<3;++i){
            if(r.dal_before[i]!=r.dal_after[i])return false;
            completedPpsmc[i]=r.ppsmc_after[i];completedDal[i]=r.dal_after[i];
        }
        return true;
    }
    bool copy(uint8_t*out,uint32_t size) {
        if(size!=n48board::RawBytes || !owns(binding))return false;
        const volatile uint8_t*p=dev.bar0+offset;
        __asm__ __volatile__("mfence" ::: "memory");
        for(unsigned i=0;i<size;++i)out[i]=p[i];
        __asm__ __volatile__("mfence" ::: "memory");
        for(unsigned i=0;i<size;++i)if(out[i]!=p[i])return false;
        __asm__ __volatile__("mfence" ::: "memory");
        if(!owns(binding))return false;
        uint32_t pp[3]{},dal[3]{};
        probe_mailbox_snapshot(dev,pp,n48dal::kPpsmcMsg,n48dal::kPpsmcArg,n48dal::kPpsmcResp);
        probe_mailbox_snapshot(dev,dal,n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp);
        for(unsigned i=0;i<3;++i)if(pp[i]!=completedPpsmc[i] || dal[i]!=completedDal[i])return false;
        return owns(binding);
    }
    void quarantine() {
        __atomic_store_n(&gLiveMetricsFault,1u,__ATOMIC_RELEASE);
        smu_boot_dpm_invalidate(); // retain pinned mappings, never reset/retry
    }
};
static bool smu_live_metrics_table_owned() {
    if(__atomic_load_n(&gSmuOwner,__ATOMIC_ACQUIRE)!=current_thread() || !gSmuDepth)return false;
    return gLiveMetricsActive && gLiveMetricsActive->owns(gLiveMetricsActive->binding);
}
void smu_live_telemetry(const DeviceContext&dev,const n48captureboot::ReadTicket&ticket,
                      Navi48LiveTelemetry&out) {
    n48live::empty(out);
    if(!ticket.current(&dev,reinterpret_cast<uintptr_t>(current_thread()))) {out.reason=N48LiveOwner;return;}
    struct TrySequence {bool held=smu_lock_try_enter();~TrySequence(){if(held)smu_lock_exit();}} sequence;
    if(!sequence.held){out.status=N48LiveBusy;out.reason=N48LiveLock;return;}
    if(gLiveMetricsActive){out.status=N48LiveBusy;out.reason=N48LiveOwner;return;}
    if(gLiveMetricsState.stopped){out.status=N48LiveStopped;out.reason=gLiveMetricsState.stopReason;return;}
    if(!ticket.current(&dev,reinterpret_cast<uintptr_t>(current_thread())) || !dev.smuOnline || !dev.ip.isResolved(IPBlock::MP1,1) ||
       !smu_boot_clock_policy_known(dev) || smu_dp_policy_owned() || smu_query_probe_owned()){
        out.reason=N48LiveOwner;return;
    }
    const auto &gc=dev.ip.version[(int)IPBlock::GC];
    if(gc.major!=12 || gc.minor!=0 || gc.rev!=1 ||
       SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_66)!=n48dal::kPpsmcMsg ||
       SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_82)!=n48dal::kPpsmcArg ||
       SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_90)!=n48dal::kPpsmcResp ||
       !dev.rmmio || uint64_t(n48dal::kPpsmcResp)*4+4>dev.rmmioSize){out.reason=N48LiveProfile;return;}
    n48dpmem::BootTables tables{};
    if(!smu_boot_dpm_copy(dev,&tables)){out.reason=N48LiveProfile;return;}
    const n48board::Profile *profile=nullptr;
    if(const auto *p=smu_board_boot_series_record()){
        if(n48boardref::diagnostic_reference(*p))profile=&p->profile;
    }else if(const auto *single=smu_board_boot_record()){
        if(n48boardref::diagnostic_reference(*single))profile=&single->profile;
    }
    const auto generation=__atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE);
    if(!profile || profile->reserved || !(profile->featuresLo&2u) || generation!=profile->epoch ||
       dev.vramBase>UINT64_MAX-kSMUDriverTableVRAMOffset){out.reason=N48LiveProfile;return;}
    const auto begin=probe_now_us();if(begin>UINT64_MAX-n48live::BudgetUs){out.reason=N48LiveTime;return;}
    const n48live::Binding binding{generation,tables.epoch,profile->firmware,profile->driverIf,profile->scpm};
    LiveMetricsIO io{dev,ticket,binding,dev.vramBase+kSMUDriverTableVRAMOffset,begin+n48live::BudgetUs};
    // Private pointer is visible only to this thread under the shared lock.
    gLiveMetricsActive=&io;
    n48live::capture(io,gLiveMetricsState,binding,out);
    gLiveMetricsActive=nullptr;
}
