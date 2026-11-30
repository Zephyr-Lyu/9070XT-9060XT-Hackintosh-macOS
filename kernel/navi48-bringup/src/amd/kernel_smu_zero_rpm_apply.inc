// Private704 startup only. One exact OverDrive8 import; never a public setter.
static n48zero::Report gZeroRpmOverride;
static uint32_t gZeroRpmOverridePublished;
const n48zero::Report*smu_zero_rpm_override_record() {
    return __atomic_load_n(&gZeroRpmOverridePublished,__ATOMIC_ACQUIRE)?&gZeroRpmOverride:nullptr;
}
struct SmuZeroRpmApplyIO:SmuZeroRpmIO {
    bool staged{};
    uint32_t hdpRemapReg{UINT32_MAX}, hdpRemapValue{UINT32_MAX};
    uint8_t pending[n48zero::OdBytes]{};
    SmuZeroRpmApplyIO(DeviceContext&d,uint64_t e,uint64_t o,uint64_t end):SmuZeroRpmIO{{d,e,o,end}}{}
    bool available() {
        // NBIF/common hw_init established this remap before SMUInit. Never
        // create a remap, guess an address or silently omit the HDP flush.
        hdpRemapReg=hdpRemapValue=UINT32_MAX;
        if(!owns(epoch) || !dev.rmmio || dev.rmmioSize<0x7f008u ||
           !dev.ip.isVersion(IPBlock::NBIO,6,3,1) ||
           !dev.ip.isResolved(IPBlock::NBIO,2))return false;
        // Same BASE_IDX2 + offset as nbif_v6_3_1_remap_hdp_registers.
        // This board discovers base2=0xd20: register0xe4d, not0x8e4d.
        // Widen before adding so corrupt discovery cannot wrap into BAR5.
        const uint64_t reg=uint64_t(dev.ip.getBase(IPBlock::NBIO,2))+
            NBIORegs::BIF_BX0_REMAP_HDP_MEM_FLUSH_CNTL;
        if(reg>UINT32_MAX || reg*4u+4u>dev.rmmioSize)return false;
        hdpRemapReg=uint32_t(reg);
        hdpRemapValue=RREG32(dev,hdpRemapReg);
        return hdpRemapValue==0x7f000u;
    }
    bool stage(const uint8_t*src,uint32_t bytes) {
        if(staged || bytes!=n48zero::OdBytes || !src || !available() ||
           n48zero::qualification(gZeroRpmProbe)!=n48zero::Reason::None ||
           serial()!=gZeroRpmProbe.serialEnd || !n48zero::payloadFor(gZeroRpmProbe.samples[2].raw,src))return false;
        if(!prepare(0xa5,n48odprobe::RawBytes))return false;
        for(uint32_t i=0;i<bytes;++i)pending[i]=src[i];
        bar0_memcpy_to_vram(dev,offset,pending,bytes);
        __asm__ __volatile__("mfence" ::: "memory");
        const volatile uint8_t*raw=dev.bar0+offset;
        for(uint32_t i=0;i<bytes;++i)if(raw[i]!=pending[i])return false;
        if(!available())return false;
        // Established HDP flush window, with exact remap and bounds guards.
        WREG32(dev,0x7f000u/4u,0);
        __asm__ __volatile__("mfence" ::: "memory");
        (void)RREG32(dev,0x0de3u);
        if(!available())return false;
        staged=true;return true;
    }
    bool upload(uint64_t end,n48board::Reply&out) {
        out={};const bool permitted=staged;staged=false;
        if(!permitted || !available() || now()>=end || serial()!=gZeroRpmProbe.serialEnd ||
           !n48zero::payloadFor(gZeroRpmProbe.samples[2].raw,pending) ||
           RREG32(dev,n48dal::kPpsmcResp)!=1 || RREG32(dev,n48dal::kRegResp)!=1)return false;
        const volatile uint8_t*raw=dev.bar0+offset;
        for(uint32_t i=0;i<n48zero::OdBytes;++i)if(raw[i]!=pending[i])return false;
        for(uint32_t i=n48zero::OdBytes;i<n48odprobe::RawBytes;++i)if(raw[i]!=0xa5)return false;
        uint32_t dal[3]{};probe_mailbox_snapshot(dev,dal,n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp);
        if(!owns(epoch) || now()>=end || serial()==UINT64_MAX)return false;
        smu_boot_dpm_before_ppsmc(PPSMC::TransferTableDram2Smu,8);
        smu_note_traffic();out.sent=1;
        WREG32(dev,n48dal::kPpsmcResp,0);WREG32(dev,n48dal::kPpsmcArg,8);
        WREG32(dev,n48dal::kPpsmcMsg,PPSMC::TransferTableDram2Smu);
        for(unsigned n=0;n<101;++n) {
            if(!owns(epoch) || now()>=end)return false;
            out.response=RREG32(dev,n48dal::kPpsmcResp);
            if(out.response)break;
            IOSleep(1);
        }
        if(!owns(epoch) || now()>=end ||
           (out.response!=SMUResp::OK && out.response!=SMUResp::UnknownCmd) ||
           RREG32(dev,n48dal::kPpsmcMsg)!=PPSMC::TransferTableDram2Smu)return false;
        out.value=RREG32(dev,n48dal::kPpsmcArg);
        uint32_t after[3]{};probe_mailbox_snapshot(dev,after,n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp);
        for(unsigned i=0;i<3;++i)if(dal[i]!=after[i])return false;
        return owns(epoch);
    }
};
static bool smu_zero_rpm_apply_boot(DeviceContext&dev,uint64_t epoch) {
    const auto start=probe_now_us();
    if(start>UINT64_MAX-n48zero::BudgetUs || !smu_704_current(dev))return false;
    SmuZeroRpmApplyIO io(dev,epoch,gDriverTableBootAddress.offset,start+n48zero::BudgetUs);
    const bool ok=n48zero::apply(io,gZeroRpmOverride,gZeroRpmProbe);
    // CPU-cached admission facts only; no diagnostic MMIO or extra SMU query.
    SMU_LOG("zero_rpm: state=%u reason=%u HDP reg=0x%x value=0x%x upload=%u reads=%u",
        unsigned(gZeroRpmOverride.state),unsigned(gZeroRpmOverride.reason),
        io.hdpRemapReg,io.hdpRemapValue,gZeroRpmOverride.uploadAttempted,gZeroRpmOverride.count);
    __atomic_store_n(&gZeroRpmOverridePublished,1u,__ATOMIC_RELEASE);
    return ok;
}
