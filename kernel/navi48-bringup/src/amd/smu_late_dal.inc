// 700: runtime comparison using the UNCHANGED early six-query collector.
// Included last in smu_dal.cpp. gLateDalState is separate from early evidence,
// gDal.e1bOk, the memory controller and every clock permission/receipt.
static uint32_t gLateDalPhase; // 0 unused, 1 in progress, 2 immutable cached result
static uint32_t gLateDalSending;
static n48earlydal::State gLateDalState{};
static Navi48LateDalProbe gLateDalReport{};

bool dal_late_dal_sending()
{
    return __atomic_load_n(&gLateDalSending, __ATOMIC_ACQUIRE) != 0u &&
        __atomic_load_n(&gDalOwner, __ATOMIC_SEQ_CST) == kOwnerDal;
}

struct LateDalIo {
    const DeviceContext &dev;
    uint64_t epoch;
    Navi48LateDalProbe &report;
    bool reserved = false;
    uint32_t index = 0, word = 0;

    uint64_t now() { return now_us(); }
    uint64_t serial() { return smu_traffic_serial(); }
    bool current() {
        return dal_late_dal_sending() && !n48dcn::modeTrialBusy() &&
            !n48dcn::dp120Attempted() &&
            (reserved ? smu_late_dal_current(dev, epoch) : smu_boot_dpm_current(dev, epoch));
    }
    uint32_t read(uint32_t reg) {
        if (!n48latedal::mailbox_register(reg) || !current() || !dev.rmmio ||
            uint64_t(reg) * 4ull + 4ull > dev.rmmioSize) return UINT32_MAX;
        return RREG32(dev, reg);
    }
    bool write(uint32_t reg, uint32_t value) {
        if (!reserved || !current() ||
            gLateDalState.report.startUs > UINT64_MAX - n48earlydal::kBudgetUs) return false;
        const auto deadline = gLateDalState.report.startUs + n48earlydal::kBudgetUs;
        if (!smu_late_dal_write(dev, epoch, index, word, reg, value, deadline)) return false;
        ++word;
        return true;
    }
    void sleep(uint32_t us) {
        if (us >= 1000u) IOSleep(us / 1000u);
        else if (us) IODelay(us);
    }
    void noteTraffic() {
        if (!current()) return; // collector detects unchanged traffic serial
        if (!reserved) {
            if (!smu_late_dal_reserve(dev, epoch)) return;
            reserved = true;
            // Reservation precedes the first RESP clear, including a partial
            // or subsequently refused write. No cleanup may release it.
            report.attempted = 1u;
        }
        smu_note_traffic();
    }
    void trace(const n48earlydal::Entry &e) {
        if (e.index && e.index <= n48earlydal::kMaxMessages) {
            auto &m = report.messages[e.index - 1u];
            m.index=e.index; m.message=e.message; m.param=e.parameter;
            m.response=e.response; m.value=e.value; m.writes=e.writes;
            m.sent=e.sent?1u:0u; m.fault=(uint32_t)e.fault;
            m.start_us=e.startUs; m.end_us=e.endUs;
            m.serial_before=e.serialBefore; m.serial_after=e.serialAfter;
            for (unsigned i=0;i<3;++i) {
                m.dal_before[i]=e.before.dal[i]; m.dal_after[i]=e.after.dal[i];
                m.ppsmc_before[i]=e.before.ppsmc[i]; m.ppsmc_after[i]=e.after.ppsmc[i];
            }
        }
        ++index; word=0;
        DAL_LOG("LATE-DAL query n=%u msg=0x%x param=0x%x sent=%u writes=%u resp=0x%x value=0x%x fault=%u start_us=%llu end_us=%llu duration_us=%llu serial=%llu->%llu DAL before=%x/%x/%x after=%x/%x/%x PPSMC before=%x/%x/%x after=%x/%x/%x",
            e.index,e.message,e.parameter,(unsigned)e.sent,e.writes,e.response,e.value,
            (unsigned)e.fault,e.startUs,e.endUs,e.endUs>=e.startUs?e.endUs-e.startUs:0ull,
            e.serialBefore,e.serialAfter,
            e.before.dal[0],e.before.dal[1],e.before.dal[2],e.after.dal[0],e.after.dal[1],e.after.dal[2],
            e.before.ppsmc[0],e.before.ppsmc[1],e.before.ppsmc[2],e.after.ppsmc[0],e.after.ppsmc[1],e.after.ppsmc[2]);
    }
};

IOReturn dal_late_dal_probe(const DeviceContext &dev, uint32_t op, Navi48LateDalProbe *out)
{
    static_assert(sizeof(Navi48LateDalMessage)==112,"late DAL row ABI");
    static_assert(sizeof(Navi48LateDalProbe)==800,"late DAL report ABI");
    static_assert(offsetof(Navi48LateDalProbe,messages)==128,"late DAL rows ABI");
    if (!out || op>1u) return kIOReturnBadArgument;
    *out=Navi48LateDalProbe{}; out->version=1u; out->size=sizeof(*out);
    auto phase=__atomic_load_n(&gLateDalPhase,__ATOMIC_ACQUIRE);
    if (phase==2u) { *out=gLateDalReport; return kIOReturnSuccess; }
    if (phase==1u) return kIOReturnBusy;
    if (op==0u) return kIOReturnSuccess; // No lock allocation, boot args or IO.
    uint32_t unused=0u;
    if (!__atomic_compare_exchange_n(&gLateDalPhase,&unused,1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))
        return kIOReturnBusy;

    gLateDalReport=*out;
    auto &r=gLateDalReport;
    bool ownerClaimed=false;
    SmuSeq sequence; // Released on EVERY return, even retained query ownership.
    r.serial_before=r.serial_after=smu_traffic_serial();
    auto finish=[&](uint32_t why) {
        r.reason=why;
        if (ownerClaimed && !smu_query_probe_owned() && !owner_cas(kOwnerDal,kOwnerIdle)) {
            r.cleanup_fault=1u;
            smu_late_dal_stop(); // Never report a failed release as success.
            if (!r.reason) r.reason=kN48LateCleanup;
        }
        __atomic_store_n(&gLateDalSending,0u,__ATOMIC_RELEASE);
        r.retained=smu_query_probe_owned()?1u:0u;
        r.serial_after=smu_traffic_serial();
        r.status=r.reason?(r.attempted||r.cleanup_fault?3u:1u):2u;
        DAL_LOG("LATE-DAL result status=%u reason=%u attempted=%u retained=%u issued=%u completed=%u fault=%u cleanup=%u firmware=%x if=%x header=%x descriptor=%x min_mhz=%u max_mhz=%u start_us=%llu end_us=%llu epoch=%llu serial=%llu->%llu; diagnostic-only presentation-unchanged no-clock no-retry no-restore",
            r.status,r.reason,r.attempted,r.retained,r.issued,r.completed,r.collector_fault,r.cleanup_fault,
            r.firmware,r.interface_version,r.header,r.descriptor,r.min_mhz,r.max_mhz,
            r.start_us,r.end_us,r.boot_epoch,r.serial_before,r.serial_after);
        __atomic_store_n(&gLateDalPhase,2u,__ATOMIC_RELEASE);
        *out=r;
        return kIOReturnSuccess;
    };
    if (!sequence.held) return finish(kN48LateNoLock);
    if (dal_gated_level()!=1u) return finish(kN48LateGate);
    if (!smu_boot_dpm_enabled() || !smu_early_uclk_attempted()) return finish(kN48LateLifetime);
    const auto &gc=dev.ip.version[(int)IPBlock::GC];
    if (!dev.smuOnline || !dev.ip.isResolved(IPBlock::MP1,1) ||
        gc.major!=12u || gc.minor!=0u || gc.rev!=1u) return finish(kN48LateDevice);
    if (smu_dp_policy_owned() || smu_query_probe_owned() || !owner_cas(kOwnerIdle,kOwnerDal))
        return finish(kN48LateOwner);
    ownerClaimed=true;
    // Same sequentially consistent handshake as the existing query probes.
    if (n48dcn::modeTrialBusy()) return finish(kN48LateModeBusy);
    if (n48dcn::dp120Attempted() || gDal.e1bOk || gDal.latch.stopped ||
        gHold.state!=kHsIdle || gDpClock.attempted || gDpClock.state!=n48dpclock::Idle ||
        gDpMemory.attempted || gDpMemory.phase!=n48dpmem::Phase::Empty)
        return finish(kN48LateFreshBoot);
    n48earlydal::Report early{};
    if (!smu_early_dal_copy(&early) || !early.valid || early.blocked ||
        early.fault!=n48earlydal::Fault::None || early.completed!=6u || early.issued!=6u ||
        early.firmware!=0x685000u || early.driverIf!=0x33u || early.header!=1u ||
        early.descriptor!=0x80000002u || !early.minMhz || early.maxMhz<early.minMhz)
        return finish(kN48LateEarlyProof);
    r.early_firmware=early.firmware; r.early_interface=early.driverIf;
    r.early_header=early.header; r.early_descriptor=early.descriptor;
    r.early_min_mhz=early.minMhz; r.early_max_mhz=early.maxMhz;
    n48dpmem::BootTables tables{};
    // Information-only reads retain the existing published tuple checks.
    // They do not register or require the transition power notifier: the
    // snapshots cannot establish unobserved external power/firmware history.
    if (!smu_boot_dpm_copy(dev,&tables) || !n48dpmem::valid_boot_tables(tables) ||
        tables.firmware!=early.firmware || tables.driverIf!=early.driverIf || !tables.u.count ||
        smu_boot_uclk_floor_mhz()!=tables.u.mhz[tables.u.count-1u]) return finish(kN48LateBootTables);
    r.boot_epoch=tables.epoch;
    if (SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_66)!=n48dal::kPpsmcMsg ||
        SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_82)!=n48dal::kPpsmcArg ||
        SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_90)!=n48dal::kPpsmcResp)
        return finish(kN48LateDevice);
    const uint32_t regs[]={kRegMsg,kRegArg,kRegResp,kPpsmcMsg,kPpsmcArg,kPpsmcResp};
    for (auto reg:regs)
        if (!dev.rmmio || uint64_t(reg)*4ull+4ull>dev.rmmioSize) return finish(kN48LateDevice);

    __atomic_store_n(&gLateDalSending,1u,__ATOMIC_RELEASE);
    LateDalIo io{dev,tables.epoch,r};
    const auto &capture=n48earlydal::run(io,gLateDalState,true,io.current(),early.firmware,early.driverIf);
    r.issued=capture.issued; r.completed=capture.completed;
    r.collector_fault=(uint32_t)capture.fault;
    r.firmware=capture.firmware; r.interface_version=capture.driverIf; r.header=capture.header;
    r.descriptor=capture.descriptor; r.min_mhz=capture.minMhz; r.max_mhz=capture.maxMhz;
    r.start_us=capture.startUs; r.end_us=capture.endUs;
    if (!capture.valid) return finish(capture.fault==n48earlydal::Fault::Mailbox?kN48LateMailbox:kN48LateTransport);
    if (!io.current()) {
        r.collector_fault=(uint32_t)n48earlydal::Fault::Changed;
        return finish(kN48LateTransport);
    }
    if (capture.minMhz!=early.minMhz || capture.maxMhz!=early.maxMhz) {
        r.collector_fault=(uint32_t)n48earlydal::Fault::Frequency;
        return finish(kN48LateTransport);
    }
    return finish(kN48LateNone);
}
