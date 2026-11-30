// CPU provenance only. Called with the shared SMU mutex held, from the
// ticket-bound private-start reader, after Smu704BootScope has ended.
// The legacy UCLK floor and DAL command sequence are not changed or repeated.
static bool smu_capture_legacy_ready(const DeviceContext &dev,uint32_t dal,bool initial) {
    if (__atomic_load_n(&gSmuOwner,__ATOMIC_ACQUIRE)!=current_thread() || !gSmuDepth ||
        g704Attempted!=1 || g704Initializing || g704Ticket || g704Device || g704Thread ||
        __atomic_load_n(&g704Blocked,__ATOMIC_ACQUIRE) ||
        __atomic_load_n(&gQueryProbeOwned,__ATOMIC_ACQUIRE) ||
        __atomic_load_n(&gEarlyUclkBlocked,__ATOMIC_ACQUIRE) ||
        __atomic_load_n(&gPpsmcEarlyPending,__ATOMIC_ACQUIRE) ||
        __atomic_load_n(&gBootDpmPowerChanged,__ATOMIC_ACQUIRE) ||
        !__atomic_load_n(&gBootDpmReady,__ATOMIC_ACQUIRE) || !smu_early_uclk_attempted() ||
        smu_early_dal_blocked() || smu_dp_policy_owned() || !dev.smuOnline ||
        gBootDpmDevice!=&dev || gBootDpmMmio!=dev.rmmio || gBootDpmMmioSize!=dev.rmmioSize)
        return false;
    const auto &t=gBootDpmTables;
    const uint64_t epoch=__atomic_load_n(&gBootDpmEpoch,__ATOMIC_ACQUIRE);
    if (t.epoch!=epoch || epoch==UINT64_MAX || !n48dpmem::valid_boot_tables(t) ||
        smu_boot_uclk_floor_mhz()!=t.u.mhz[t.u.count-1]) return false;
    const auto &r=gEarlyDalState.report;
    if (dal==1) {
        if (gEarlyDalAttempted!=1 || !gEarlyDalState.claimed || gEarlyDalState.blocked ||
            !r.attempted || !r.valid || r.blocked || r.fault!=n48earlydal::Fault::None ||
            r.issued!=6 || r.completed!=6 || r.firmware!=t.firmware || r.driverIf!=t.driverIf ||
            r.header!=1 || r.descriptor!=0x80000002u || !r.minMhz ||
            r.minMhz>r.maxMhz || r.maxMhz>=65535u) return false;
    } else if (dal!=0 || gEarlyDalAttempted || gEarlyDalState.claimed || gEarlyDalState.blocked) {
        return false;
    }
    // Only the already-ACKed floor (one command) and optional six DAL queries
    // may follow the saved tables before this reader starts. During capture,
    // Reader::guard owns continuity of its additional query serials.
    const uint64_t following=1u+(dal ? 6u : 0u);
    if (initial && (t.serial>UINT64_MAX-following || smu_traffic_serial()!=t.serial+following))
        return false;
    return __atomic_load_n(&gBootDpmEpoch,__ATOMIC_ACQUIRE)==epoch;
}
