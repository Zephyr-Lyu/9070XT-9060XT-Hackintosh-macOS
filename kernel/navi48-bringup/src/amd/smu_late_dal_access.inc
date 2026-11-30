// 700: included after the unchanged early collectors, inside amdgpu.
// These helpers confer no clock/policy receipt. The reservation is the SAME
// sticky query stop used by the earlier runtime probes; it is never cleared.
static const DeviceContext *gLateDalReservationDevice;
static uint64_t gLateDalReservationEpoch;

bool smu_early_dal_copy(n48earlydal::Report *out)
{
    if (!out || __atomic_load_n(&gSmuOwner, __ATOMIC_ACQUIRE) != current_thread() ||
        !__atomic_load_n(&gEarlyDalAttempted, __ATOMIC_ACQUIRE) ||
        smu_early_dal_blocked() || !gEarlyDalState.claimed ||
        !gEarlyDalState.report.valid || gEarlyDalState.blocked) return false;
    *out = gEarlyDalState.report; // Startup state remains immutable.
    return true;
}

bool smu_late_dal_reserve(const DeviceContext &dev, uint64_t epoch)
{
    if (__atomic_load_n(&gSmuOwner, __ATOMIC_ACQUIRE) != current_thread() ||
        !dal_late_dal_sending() || smu_dp_policy_owned() || smu_query_probe_owned() ||
        !smu_boot_dpm_current(dev, epoch)) return false;
    gLateDalReservationDevice = &dev;
    gLateDalReservationEpoch = epoch;
    __atomic_store_n(&gQueryProbeOwned, 1u, __ATOMIC_RELEASE);
    return true;
}

bool smu_late_dal_current(const DeviceContext &dev, uint64_t epoch)
{
    // Public current() deliberately refuses ANY query reservation. This
    // narrowly private check requires our previously admitted exact tuple,
    // the same mutex thread and DAL owner. It cannot authorize a DP caller.
    if (__atomic_load_n(&gSmuOwner, __ATOMIC_ACQUIRE) != current_thread() ||
        !dal_late_dal_sending() || smu_dp_policy_owned() ||
        !__atomic_load_n(&gQueryProbeOwned, __ATOMIC_ACQUIRE) ||
        gLateDalReservationDevice != &dev || gLateDalReservationEpoch != epoch ||
        !epoch || epoch == UINT64_MAX ||
        !__atomic_load_n(&gBootDpmReady, __ATOMIC_ACQUIRE) ||
        __atomic_load_n(&gBootDpmEpoch, __ATOMIC_ACQUIRE) != epoch ||
        __atomic_load_n(&gBootDpmPowerChanged, __ATOMIC_ACQUIRE)) return false;
    return gBootDpmTables.epoch == epoch && gBootDpmDevice == &dev &&
        dev.smuOnline && gBootDpmMmio == dev.rmmio &&
        gBootDpmMmioSize == dev.rmmioSize &&
        __atomic_load_n(&gBootDpmEpoch, __ATOMIC_ACQUIRE) == epoch;
}

bool smu_late_dal_write(const DeviceContext &dev, uint64_t epoch,
                        uint32_t index, uint32_t word, uint32_t reg,
                        uint32_t value, uint64_t deadline)
{
    if (!n48latedal::word_allowed(index, word, reg, value) ||
        !smu_late_dal_current(dev, epoch) || probe_now_us() >= deadline ||
        !dev.rmmio || uint64_t(reg) * 4ull + 4ull > dev.rmmioSize) return false;
    WREG32(dev, reg, value);
    return true;
}

void smu_late_dal_stop()
{
    // A failed CPU-only owner release is also uncertain. This only closes
    // firmware admission; it cannot send or reopen anything, even if a stale
    // owner is observed. The caller still releases its SMU mutex normally.
    __atomic_store_n(&gQueryProbeOwned, 1u, __ATOMIC_RELEASE);
}
