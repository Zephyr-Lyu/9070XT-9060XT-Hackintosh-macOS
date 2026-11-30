// Boot-only fixed-memory-policy candidate, inside the private 704 ticket and
// shared SMU lock. Reuses the real DCN401 active/idle/status policy controller.
// A PPSMC UCLK hard-min ACK alone is not a DAL active/idle policy receipt.
static bool g704FixedMemoryAttempted;
static n48dpmem::State g704FixedMemoryState;

struct Smu704FixedMemoryIo {
    const DeviceContext& dev;
    const volatile uint32_t* mapping;
    size_t mappingBytes;
    uint64_t generation,epoch,lastUs,deadline,serial;
    uint32_t previous[2][3]{}; // DAL, PPSMC
    uint32_t messages=0;
    static constexpr uint32_t Token=0x704f1u; // private boot token, not a display lease
    bool current() const {
        return g704Initializing && smu_704_current(dev) && g704PolicyAdmitted &&
            __atomic_load_n(&gSmuOwner,__ATOMIC_ACQUIRE)==current_thread() && gSmuDepth &&
            dev.smuOnline && dev.rmmio==mapping && dev.rmmioSize==mappingBytes &&
            __atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE)==generation &&
            smu_boot_dpm_current(dev,epoch) && !smu_query_probe_owned() &&
            !smu_dp_policy_owned() && !smu_early_dal_blocked() &&
            !__atomic_load_n(&gPpsmcEarlyPending,__ATOMIC_ACQUIRE) &&
            smu_traffic_serial()==serial;
    }
    bool guard() {
        if(!current())return false;
        const auto time=probe_now_us();
        if(time<lastUs || time>=deadline)return false;
        lastUs=time;return true;
    }
    static bool equal(const uint32_t*a,const uint32_t*b) {
        return a[0]==b[0] && a[1]==b[1] && a[2]==b[2];
    }
    void snapshot(unsigned slot,uint32_t*out) const {
        probe_mailbox_snapshot(dev,out,
            slot?n48dal::kPpsmcMsg:n48dal::kRegMsg,
            slot?n48dal::kPpsmcArg:n48dal::kRegArg,
            slot?n48dal::kPpsmcResp:n48dal::kRegResp);
    }
    static bool owns(void*context,uint32_t token) {
        return token==Token && static_cast<Smu704FixedMemoryIo*>(context)->current();
    }
    static uint64_t traffic(void*) { return smu_traffic_serial(); }
    static uint64_t now(void*) { return probe_now_us(); }
    static void sleep(void*,uint32_t us) { IOSleep((us+999u)/1000u); }
    static bool capabilities(void*context,uint64_t expectedEpoch) {
        auto&io=*static_cast<Smu704FixedMemoryIo*>(context);
        return expectedEpoch==io.epoch && io.current();
    }
    static n48dpmem::Reply message(void*context,uint32_t message,uint32_t parameter,uint64_t end) {
        return static_cast<Smu704FixedMemoryIo*>(context)->send(message,parameter,end);
    }
    n48dpmem::Reply send(uint32_t message,uint32_t parameter,uint64_t end) {
        using namespace n48dpmem;
        Reply result{};
        // Exact sequence/arguments only. No NumOfDisplays, TABLE5, discovery,
        // feature toggle, timeout retry or mailbox reset can use this sender.
        const auto&s=g704FixedMemoryState;
        if(!s.u.count || s.u.count>MaxLevels || !s.f.count || s.f.count>MaxLevels)return result;
        const auto packed=(s.f.mhz[s.f.count-1]<<16)|s.u.mhz[s.u.count-1];
        const bool allowed=(s.phase==Phase::Floor && message==Active && parameter==packed) ||
            (s.phase==Phase::IdleFloor && message==Idle && parameter==packed) ||
            ((s.phase==Phase::Floor || s.phase==Phase::IdleFloor) && message==Status && !parameter) ||
            (s.phase==Phase::Pstate && message==AllowPstate && !parameter);
        if(!allowed || end>deadline || !guard() || serial==UINT64_MAX)return result;
        uint32_t before[2][3]{};
        snapshot(0,before[0]);snapshot(1,before[1]);
        if(!equal(previous[0],before[0]) || !equal(previous[1],before[1]) ||
           before[0][2]!=1u || before[1][2]!=1u || !guard() || lastUs>=end)return result;
        smu_boot_dpm_before_dal(message,parameter);
        if(!guard() || lastUs>=end)return result;
        smu_note_traffic();++serial;++messages;result.sent=true;
        WREG32(dev,n48dal::kRegResp,0);
        WREG32(dev,n48dal::kRegArg,parameter);
        WREG32(dev,n48dal::kRegMsg,message);
        const auto sentAt=lastUs;
        uint32_t response=0;
        for(;;) {
            // Never keep polling after the boot ticket/mapping is revoked.
            if(!guard() || lastUs>=end)break;
            response=RREG32(dev,n48dal::kRegResp);
            if(!guard() || lastUs>=end)break;
            if(response) {
                uint32_t after[2][3]{};
                snapshot(0,after[0]);snapshot(1,after[1]);
                if(!guard() || lastUs>=end || response!=1u || after[0][0]!=message ||
                   after[0][2]!=response || !equal(previous[1],after[1]))break;
                for(unsigned n=0;n<3;++n)previous[0][n]=after[0][n];
                result.ok=true;result.value=after[0][1];break;
            }
            IOSleep(1);
        }
        SMU_LOG("BOOT-FIXED-MEMORY n=%u phase=%u msg=%x param=%x resp=%x ok=%u us=%llu",
            messages,(unsigned)s.phase,message,parameter,response,(unsigned)result.ok,
            (unsigned long long)(lastUs>=sentAt?lastUs-sentAt:0));
        return result;
    }
};

static kern_return_t smu_704_setup_fixed_memory(const DeviceContext&dev,uint32_t option) {
    using namespace n48dpmem;
    // Default preserves the existing boot's firmware/register trace.
    if(!option)return kIOReturnSuccess;
    if(option!=1u || g704FixedMemoryAttempted || !g704Initializing ||
       !g704PolicyAdmitted || !smu_704_current(dev) || !dev.smuOnline ||
       !smu_boot_dpm_enabled() || smu_query_probe_owned() || smu_dp_policy_owned())
        return kIOReturnNotPermitted;
    g704FixedMemoryAttempted=true;
    BootTables tables{};BootFloor floor{};
    const auto generation=__atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE);
    const auto start=probe_now_us();
    if(!smu_boot_dpm_copy(dev,&tables) || !valid_boot_tables(tables) ||
       !smu_boot_uclk_receipt(dev,&floor) || floor.epoch!=tables.epoch ||
       floor.generation!=generation || floor.mhz!=tables.u.mhz[tables.u.count-1] ||
       floor.mhz!=1258u || floor.serial<=tables.serial || floor.serial>smu_traffic_serial() ||
       floor.completedUs<tables.capturedUs || floor.completedUs>start ||
       !generation || generation==UINT64_MAX || start>UINT64_MAX-1000000u ||
       !dev.ip.isVersion(IPBlock::GC,12,0,1) || !dev.rmmio ||
       uint64_t(n48dal::kPpsmcResp)*4u+4u>dev.rmmioSize)
        return smu_704_quarantine();
    const auto end=start+1000000u;
    Smu704FixedMemoryIo adapter{dev,dev.rmmio,dev.rmmioSize,generation,tables.epoch,
        start,end,smu_traffic_serial()};
    if(!adapter.guard())return smu_704_quarantine();
    adapter.snapshot(0,adapter.previous[0]);adapter.snapshot(1,adapter.previous[1]);
    if(adapter.previous[0][2]!=1u || adapter.previous[1][2]!=1u || !adapter.guard())
        return smu_704_quarantine();
    // The source is this boot's capability/floor receipts and exact startup
    // ticket. No cached record is retagged; no DPM query follows a failed send.
    auto&s=g704FixedMemoryState;
    s.token=Smu704FixedMemoryIo::Token;s.firmware=tables.firmware;s.driverIf=tables.driverIf;
    s.u=tables.u;s.f=tables.f;s.disp=tables.disp;s.dpp=tables.dpp;
    s.idleDpm=true;s.capabilityEpoch=tables.epoch;s.phase=Phase::Qualified;
    s.receipt=adapter.serial;s.policyBudgetUs=end-adapter.lastUs;s.qualifiedUntil=end;
    Io io{&adapter,Smu704FixedMemoryIo::owns,Smu704FixedMemoryIo::traffic,
        Smu704FixedMemoryIo::message,Smu704FixedMemoryIo::now,Smu704FixedMemoryIo::sleep,
        Smu704FixedMemoryIo::capabilities};
    const bool ok=acquire(io,s,s.token,0x0c0001u,end) && adapter.guard();
    SMU_LOG("BOOT-FIXED-MEMORY result ok=%u phase=%u fault=%u messages=%u uclk=%u fclk=%u; policy-ack-only no-thermal-or-160-permission",
        (unsigned)ok,(unsigned)s.phase,(unsigned)s.first,adapter.messages,
        tables.u.mhz[tables.u.count-1],tables.f.mhz[tables.f.count-1]);
    // Partial policy is never rolled back or replayed. Quarantine survives a
    // later ACK. The caller stops startup if this explicit experiment fails.
    return ok?kIOReturnSuccess:smu_704_quarantine();
}
