// Internal transport; executable entry is the ticket-bound boot adapter.
static uint32_t gClockCaptureAttempted, gClockCapturePublished;
static n48capture::Report gClockCaptureReport;
// CPU-only check of the completed legacy setup. Definition follows that
// setup's private state; never call the public cache getter while our own
// capture reservation is held (it correctly refuses runtime consumers).
static bool smu_capture_legacy_ready(const DeviceContext &,uint32_t,bool);

struct ClockCaptureIO {
    const DeviceContext &dev;
    const bool lockHeld;
    const volatile uint32_t *const mmio;
    const size_t mmioBytes;
    bool surveysDisabled, legacyReady;
    uint32_t legacyDal;
    ClockCaptureIO(const DeviceContext &d,bool held)
        :dev(d),lockHeld(held),mmio(d.rmmio),mmioBytes(d.rmmioSize),
         surveysDisabled(false),legacyReady(false),legacyDal(0) {
        uint32_t raw=0, fb=0, old=0, dal=0, compat=0;
        PE_parse_boot_argn("navi48-smu",&raw,sizeof(raw));
        PE_parse_boot_argn("rdna4-smuping",&fb,sizeof(fb));
        PE_parse_boot_argn("navi48-early-uclk",&old,sizeof(old));
        PE_parse_boot_argn("navi48-early-dal",&dal,sizeof(dal));
        PE_parse_boot_argn("navi48-smu-704-compat",&compat,sizeof(compat));
        surveysDisabled=!raw && !fb && !old && !dal;
        legacyDal=dal;
        legacyReady=!raw && !fb && old==2 && dal<=1 && compat==1 && lockHeld &&
            __atomic_load_n(&gSmuOwner,__ATOMIC_ACQUIRE)==current_thread() &&
            smu_capture_legacy_ready(dev,dal,true);
    }
    bool admitted() const {
        if (!lockHeld || __atomic_load_n(&gSmuOwner,__ATOMIC_ACQUIRE)!=current_thread() ||
            !(surveysDisabled || (legacyReady && smu_capture_legacy_ready(dev,legacyDal,false))) ||
            !dev.smuOnline || !mmio || dev.rmmio!=mmio || dev.rmmioSize!=mmioBytes ||
            smu_dp_policy_owned() || __atomic_load_n(&gQueryProbeOwned,__ATOMIC_ACQUIRE) ||
            __atomic_load_n(&gEarlyUclkBlocked,__ATOMIC_ACQUIRE) ||
            __atomic_load_n(&gPpsmcEarlyPending,__ATOMIC_ACQUIRE) ||
            __atomic_load_n(&g704Blocked,__ATOMIC_ACQUIRE) ||
            smu_early_dal_blocked() || g704Initializing ||
            __atomic_load_n(&gBootDpmPowerChanged,__ATOMIC_ACQUIRE) ||
            !dev.ip.isResolved(IPBlock::MP1,1)) return false;
        const auto &gc=dev.ip.version[(int)IPBlock::GC];
        if (gc.major!=12 || gc.minor!=0 || gc.rev!=1) return false;
        if (SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_66)!=n48dal::kPpsmcMsg ||
            SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_82)!=n48dal::kPpsmcArg ||
            SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_90)!=n48dal::kPpsmcResp) return false;
        for (uint32_t i=0;i<6;++i) if (uint64_t(reg(i))*4u+4u>mmioBytes) return false;
        return true;
    }
    static uint32_t reg(uint32_t i) {
        const uint32_t regs[6]={n48dal::kPpsmcMsg,n48dal::kPpsmcArg,n48dal::kPpsmcResp,
            n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp};
        return regs[i];
    }
    uint64_t now() const { return probe_now_us(); }
    uint64_t epoch() const { return __atomic_load_n(&gBootDpmEpoch,__ATOMIC_ACQUIRE); }
    uint64_t serial() const { return smu_traffic_serial(); }
    bool claim_once() { return OSCompareAndSwap(0,1,&gClockCaptureAttempted); }
    bool reserve_serial(uint64_t expected) {
        return __atomic_compare_exchange_n(&gPpsmcGeneration,&expected,expected+1,false,
            __ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST);
    }
    n48capture::Mailbox snapshot() const {
        n48capture::Mailbox result{};
        for (uint32_t i=0;i<6;++i) result.v[i]=RREG32(dev,reg(i));
        return result;
    }
    void block() { __atomic_store_n(&gClockCaptureBlocked,1u,__ATOMIC_RELEASE); }
    void write(uint32_t slot,uint32_t value) { WREG32(dev,reg(slot),value); }
    void pause() { IOSleep(1); }
    void finish(bool uncertain) {
        // No wait for a late ACK, reset, resend, or release of another owner.
        if (!uncertain) __atomic_store_n(&gClockCaptureBlocked,0u,__ATOMIC_RELEASE);
    }
    void publish() { __atomic_store_n(&gClockCapturePublished,1u,__ATOMIC_RELEASE); }
};

// Historical immutable record. This does not claim current clocks, current
// epoch validity, thermal readiness, or any authority to change the display.
static __attribute__((used)) bool smu_clock_capture_candidate_copy(n48capture::Report *out) {
    if (!out) return false;
    *out=n48capture::Report{};
    if (!__atomic_load_n(&gClockCapturePublished,__ATOMIC_ACQUIRE)) return false;
    *out=gClockCaptureReport;
    return true;
}
