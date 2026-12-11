// 684: one opt-in PPSMC UCLK descriptor query during initial SMU setup.
// Included inside namespace amdgpu after the mailbox snapshot/time helpers.
// =1 is evidence only: no table cache, frequency requests, policy change,
// live GO authorization, retry, mailbox reset or automatic display restore.
// 686: =2 reads six tables within SMU setup under its existing mailbox lock.
// It is non-fatal and never reserves firmware ownership on error. Power
// notification admission belongs to the later DP transition, not this read.
// =1 below retains the installed descriptor-only behavior.

static uint64_t gBootDpmEpoch = 1;
static uint32_t gBootDpmReady;
static uint32_t gBootDpmPowerChanged;
static uint32_t gBootDpmS3Defer;
static n48dpmem::BootTables gBootDpmTables{};
static const DeviceContext *gBootDpmDevice;
static volatile uint32_t *gBootDpmMmio;
static size_t gBootDpmMmioSize;
static IONotifier *gBootDpmPowerNotifier;
static uint32_t gBootDpmPowerMessage;
// 688: the last capability notice seen, for the GO log (no lock, no IO).
static uint32_t gBootDpmNoticeFlags, gBootDpmNoticeFrom, gBootDpmNoticeTo, gBootDpmNoticeIgnored;
// 686: set when an early query timed out with PPSMC RESP still zero. The
// generic sender refuses to overwrite that pending message until firmware
// writes a response; it never retries or resets the mailbox itself.
static uint32_t gPpsmcEarlyPending;

bool smu_boot_dpm_enabled()
{
    uint32_t option = 0;
    return PE_parse_boot_argn("navi48-early-uclk", &option, sizeof(option)) && option == 2u;
}

void smu_boot_dpm_invalidate()
{
    // Notification paths never take the mailbox or display locks. Saturating
    // generation cannot wrap back to an old published snapshot's epoch.
    auto epoch = __atomic_load_n(&gBootDpmEpoch, __ATOMIC_ACQUIRE);
    while (epoch != UINT64_MAX &&
           !__atomic_compare_exchange_n(&gBootDpmEpoch, &epoch, epoch + 1u, false,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {}
    n48dm::observe_invalidate(__atomic_load_n(&gBootDpmEpoch,__ATOMIC_ACQUIRE));
}

void smu_boot_dpm_set_s3_defer(bool defer)
{
    __atomic_store_n(&gBootDpmS3Defer, defer ? 1u : 0u, __ATOMIC_RELEASE);
}

void smu_boot_dpm_s3_sleep_invalidate(uint32_t message)
{
    __atomic_store_n(&gBootDpmPowerMessage, message, __ATOMIC_RELEASE);
    __atomic_store_n(&gBootDpmPowerChanged, 1u, __ATOMIC_RELEASE);
    smu_boot_dpm_invalidate();
}

bool smu_boot_dpm_current(const DeviceContext &dev, uint64_t epoch)
{
    // The table/device tuple is written once, before this release/acquire
    // publication. It is never overwritten, even after invalidation. No lock,
    // firmware call, boot-arg lookup or MMIO read occurs on this health path.
    if (!epoch || epoch == UINT64_MAX ||
        !__atomic_load_n(&gBootDpmReady, __ATOMIC_ACQUIRE) ||
        __atomic_load_n(&gBootDpmEpoch, __ATOMIC_ACQUIRE) != epoch ||
        __atomic_load_n(&gBootDpmPowerChanged, __ATOMIC_ACQUIRE) ||
        smu_query_probe_owned()) return false;
    return gBootDpmTables.epoch == epoch && gBootDpmDevice == &dev &&
        dev.smuOnline && gBootDpmMmio == dev.rmmio &&
        gBootDpmMmioSize == dev.rmmioSize &&
        __atomic_load_n(&gBootDpmEpoch, __ATOMIC_ACQUIRE) == epoch;
}

// REVIEW 934-BEGIN
bool smu_boot_dpm_current_held(const DeviceContext &dev, uint64_t epoch)
{
    // smu_boot_dpm_current with ONE difference: smu_query_probe_owned() = powerReserved() || vcnrtOtherSmuOwner(); here a
    // reservation of the kept-owner bracket (blocked == 2) does not count. No lock, firmware call or MMIO read (health path).
    if (!epoch || epoch == UINT64_MAX ||
        !__atomic_load_n(&gBootDpmReady, __ATOMIC_ACQUIRE) ||
        __atomic_load_n(&gBootDpmEpoch, __ATOMIC_ACQUIRE) != epoch ||
        __atomic_load_n(&gBootDpmPowerChanged, __ATOMIC_ACQUIRE) ||
        vcnrtOtherSmuOwner() ||
        (n48vcnrt::powerReserved() && !n48vcnrt::keptOwnerReservation())) return false;
    return gBootDpmTables.epoch == epoch && gBootDpmDevice == &dev &&
        dev.smuOnline && gBootDpmMmio == dev.rmmio &&
        gBootDpmMmioSize == dev.rmmioSize &&
        __atomic_load_n(&gBootDpmEpoch, __ATOMIC_ACQUIRE) == epoch;
}

// REVIEW 934-END
bool smu_boot_dpm_copy(const DeviceContext &dev, n48dpmem::BootTables *out)
{
    if (!out) return false;
    *out = n48dpmem::BootTables{};
    if (!__atomic_load_n(&gBootDpmReady, __ATOMIC_ACQUIRE)) return false;
    const auto epoch = gBootDpmTables.epoch;
    if (!smu_boot_dpm_current(dev, epoch)) return false;
    *out = gBootDpmTables;
    if (!smu_boot_dpm_current(dev, epoch)) {
        *out = n48dpmem::BootTables{};
        return false;
    }
    return true;
}

static IOReturn smu_boot_dpm_power_notice(void *, void *, UInt32 message,
                                         IOService *, void *argument, vm_size_t size)
{
    // Priority registration also sends an asynchronous initial capability
    // snapshot. It has flags=0/from=0; it is not a sleep/wake transition.
    // Ignore only that well-formed known snapshot, never clear an old epoch.
    if (message == kIOMessageSystemCapabilityChange && argument &&
        size >= sizeof(IOPMSystemCapabilityChangeParameters)) {
        auto *notice = static_cast<IOPMSystemCapabilityChangeParameters *>(argument);
        constexpr uint32_t known = kIOPMSystemCapabilityCPU | kIOPMSystemCapabilityGraphics |
                                   kIOPMSystemCapabilityAudio | kIOPMSystemCapabilityNetwork;
        const bool ignorable = n48dpmem::capability_notice_ignorable(notice->changeFlags,
            notice->fromCapabilities, notice->toCapabilities,
            kIOPMSystemCapabilityCPU, kIOPMSystemCapabilityGraphics, known);
        __atomic_store_n(&gBootDpmNoticeFlags, notice->changeFlags, __ATOMIC_RELAXED);
        __atomic_store_n(&gBootDpmNoticeFrom, notice->fromCapabilities, __ATOMIC_RELAXED);
        __atomic_store_n(&gBootDpmNoticeTo, notice->toCapabilities, __ATOMIC_RELAXED);
        if (ignorable) __atomic_add_fetch(&gBootDpmNoticeIgnored, 1u, __ATOMIC_RELAXED);
        notice->maxWaitForReply = 0;
        if (ignorable) return kIOReturnSuccess;
    }
    if (n48dpmem::sleep_notice_deferred_to_s3(
            __atomic_load_n(&gBootDpmS3Defer, __ATOMIC_ACQUIRE) != 0u,
            message, kIOMessageCanSystemSleep, kIOMessageSystemWillSleep)) {
        if (argument && size >= sizeof(IOPowerStateChangeNotification))
            static_cast<IOPowerStateChangeNotification *>(argument)->returnValue = 0;
        return kIOReturnSuccess;
    }
    switch (message) {
    case kIOMessageCanSystemSleep:
    case kIOMessageSystemWillSleep:
    case kIOMessageSystemWillNotSleep:
    case kIOMessageSystemWillPowerOn:
    case kIOMessageSystemHasPoweredOn:
    case kIOMessageSystemWillPowerOff:
    case kIOMessageSystemWillRestart:
    case kIOMessageSystemPagingOff:
    case kIOMessageSystemCapabilityChange:
        __atomic_store_n(&gBootDpmPowerMessage, message, __ATOMIC_RELEASE);
        __atomic_store_n(&gBootDpmPowerChanged, 1u, __ATOMIC_RELEASE);
        smu_boot_dpm_invalidate();
        break;
    default:
        return kIOReturnSuccess;
    }
    // Synchronous completion, no hardware work, wait, retry or power veto.
    if (message == kIOMessageSystemCapabilityChange) {
        if (argument && size >= sizeof(IOPMSystemCapabilityChangeParameters))
            static_cast<IOPMSystemCapabilityChangeParameters *>(argument)->maxWaitForReply = 0;
    } else if (argument && size >= sizeof(IOPowerStateChangeNotification)) {
        static_cast<IOPowerStateChangeNotification *>(argument)->returnValue = 0;
    }
    return kIOReturnSuccess;
}

void smu_boot_dpm_power_report(uint32_t *changed, uint32_t *message, uint32_t *flags,
                               uint32_t *from, uint32_t *to, uint32_t *ignored)
{
    *changed = __atomic_load_n(&gBootDpmPowerChanged, __ATOMIC_ACQUIRE);
    *message = __atomic_load_n(&gBootDpmPowerMessage, __ATOMIC_ACQUIRE);
    *flags = __atomic_load_n(&gBootDpmNoticeFlags, __ATOMIC_RELAXED);
    *from = __atomic_load_n(&gBootDpmNoticeFrom, __ATOMIC_RELAXED);
    *to = __atomic_load_n(&gBootDpmNoticeTo, __ATOMIC_RELAXED);
    *ignored = __atomic_load_n(&gBootDpmNoticeIgnored, __ATOMIC_RELAXED);
}

bool smu_boot_dpm_prepare_transition(const DeviceContext &dev)
{
    // Called under the existing SmuSeq immediately before DP qualification,
    // never from the boot table reader. It does not read/write a mailbox.
    if (__atomic_load_n(&gSmuOwner, __ATOMIC_ACQUIRE) != current_thread()) return false;
    if (!__atomic_load_n(&gBootDpmReady, __ATOMIC_ACQUIRE)) return false;
    if (__atomic_load_n(&gBootDpmPowerChanged, __ATOMIC_ACQUIRE)) {
        SMU_LOG("EARLY-DPM transition refused power-notifier=power-invalidated message=0x%x",
                __atomic_load_n(&gBootDpmPowerMessage, __ATOMIC_ACQUIRE));
        return false;
    }
    if (!smu_boot_dpm_current(dev, gBootDpmTables.epoch)) return false;
    if (!IOService::getPMRootDomain()) {
        SMU_LOG("EARLY-DPM transition refused power-notifier=root-unavailable");
        return false;
    }
    if (!gBootDpmPowerNotifier)
        gBootDpmPowerNotifier = registerPrioritySleepWakeInterest(smu_boot_dpm_power_notice, nullptr, nullptr);
    if (!gBootDpmPowerNotifier) {
        SMU_LOG("EARLY-DPM transition refused power-notifier=registration-null");
        return false;
    }
    if (__atomic_load_n(&gBootDpmPowerChanged, __ATOMIC_ACQUIRE)) {
        SMU_LOG("EARLY-DPM transition refused power-notifier=power-invalidated message=0x%x",
                __atomic_load_n(&gBootDpmPowerMessage, __ATOMIC_ACQUIRE));
        return false;
    }
    return smu_boot_dpm_current(dev, gBootDpmTables.epoch);
}

static bool smu_boot_dpm_clock(uint32_t clock)
{
    return clock == 2u || clock == 3u || clock == 9u || clock == 6u || clock == 7u || clock == 1u;
}

static void smu_boot_dpm_before_ppsmc(uint32_t message, uint32_t param)
{
    // Only known non-capability-changing traffic preserves the snapshot.
    // Features, PPTable replacement/upload, power-source/calibration and all
    // unknown requests invalidate BEFORE their first write, even if rejected.
    const auto clock = param >> 16, value = param & 65535u;
    const bool query = message == PPSMC::TestMessage ||
        ((message == PPSMC::GetSmuVersion || message == PPSMC::GetDriverIfVersion ||
          message == PPSMC::GetRunningSmuFeaturesLow || message == PPSMC::GetRunningSmuFeaturesHigh) && !param) ||
        (message == 0x1fu && smu_boot_dpm_clock(clock) && (value < 16u || value == 255u));
    const bool gfxClamp = (message == PPSMC::SetSoftMinByFreq || message == PPSMC::SetSoftMaxByFreq) && clock == 0u;
    // REVIEW 958: the boot's one FCLK soft minimum (a floor inside the table's range, like the UCLK floor below)
    const bool fclkFloor = message == PPSMC::SetSoftMinByFreq && clock == 3u && value >= 300u && value <= 2400u;
    // 687: the DP owner's UCLK/DISPCLK floors, like DAL SetHardMinByFreq below.
    const bool dpFloor = message == 0x1bu && (clock == 2u || clock == 6u) && value && value != 65535u;
    // Only this exact runtime TABLE5 transaction owns the already-acknowledged
    // driver slot. Generic TABLE5/other-table calls still invalidate before IO.
    const bool ownedMetrics=message==PPSMC::TransferTableSmu2Dram && param==5u &&
        (smu_live_metrics_table_owned() || smu_dp_thermal_table_owned());
    if (!query && !gfxClamp && !fclkFloor && !dpFloor && !ownedMetrics) smu_boot_dpm_invalidate();
}

void smu_boot_dpm_before_dal(uint32_t message, uint32_t param)
{
    if(message==0x0eu)n48dm::observe_notification(param);
    // These are the existing owned display clocks/floors and read-only DAL
    // requests, not PPTable/feature mutation. Admission remains in smu_dal;
    // this list cannot authorize a message or a clock/power request itself.
    const auto clock = param >> 16, value = param & 65535u;
    const bool query = ((message == 2u || message == 3u || message == 4u || message == 0x15u) && !param) ||
        (message == 0xbu && smu_boot_dpm_clock(clock) && (value < 16u || value == 255u)) ||
        (message == 0xcu && (clock == 6u || clock == 7u) && !value);
    const bool hardMin = message == 9u && (clock == 2u || clock == 6u || clock == 7u) && value && value != 65535u;
    const bool memoryFloor = (message == 0x18u || message == 0x19u) && clock && clock != 65535u && value && value != 65535u;
    const bool noSwitch = message == 0x1au && !param;
    const bool ownedChannels=message==0x1cu&&!param&&smu_dp_thermal_table_owned();
    const bool ownedDcf=((message==9u&&clock==9u&&value==720u)||(message==0xdu&&param==720u))&&dal_dp_fixed_policy_sending();
    if (!query && !hardMin && !memoryFloor && !noSwitch && !ownedChannels && !ownedDcf) smu_boot_dpm_invalidate();
}

// 690: UCLK hard min at the table maximum, set once during SMU setup while
// only the boot scanout runs. PMFW switches UCLK only when every display's
// vblank covers the 404 us p-state watermark; HDMI 1080p165 (299 us) never
// does, so the same request later never completes (689 GO: 0x1b RESP 0).
// One attempt, no retry; an unanswered request latches the mailbox.
static uint32_t gBootUclkFloorMhz;
static n48dpmem::BootFloor gBootUclkReceipt;
uint32_t smu_boot_uclk_floor_mhz()
{
    return __atomic_load_n(&gBootUclkFloorMhz, __ATOMIC_ACQUIRE);
}
bool smu_boot_uclk_receipt(const DeviceContext&dev,n48dpmem::BootFloor*out){
    if(!out||!smu_boot_uclk_floor_mhz())return false;
    const auto receipt=gBootUclkReceipt;
    if(!receipt.epoch||!receipt.serial||!receipt.completedUs||receipt.mhz!=1258u||
       receipt.generation!=__atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE)||
       !smu_boot_dpm_current(dev,receipt.epoch))return false;
    *out=receipt;return smu_boot_dpm_current(dev,receipt.epoch);
}

static void smu_boot_uclk_floor(const DeviceContext &dev, uint32_t msg, uint32_t arg,
                                uint32_t resp, uint32_t mhz, uint64_t expectedEpoch,
                                uint64_t expectedGeneration)
{
    // The caller's completed capability snapshot is the identity of this
    // request. Never relabel an old request with the epoch current at its ACK.
    if (!smu_704_legacy_guard(dev) || !smu_boot_dpm_current(dev,expectedEpoch) ||
        !expectedGeneration || expectedGeneration==UINT64_MAX ||
        __atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE)!=expectedGeneration) return;
    const uint32_t param = (2u << 16) | mhz;
    if (!mhz || mhz >= 65535u || RREG32(dev, resp) != SMUResp::OK ||
        __atomic_load_n(&gPpsmcEarlyPending, __ATOMIC_ACQUIRE)) {
        SMU_LOG("BOOT-UCLK-FLOOR unsent mhz=%u resp=0x%x pending=%u; GO will request it",
                mhz, RREG32(dev, resp), __atomic_load_n(&gPpsmcEarlyPending, __ATOMIC_ACQUIRE));
        return;
    }
    smu_boot_dpm_before_ppsmc(0x1bu, param);
    if (!smu_704_legacy_guard(dev) || !smu_boot_dpm_current(dev,expectedEpoch) ||
        __atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE)!=expectedGeneration) return;
    smu_note_traffic();
    const uint64_t start = probe_now_us();
    WREG32(dev, resp, 0u);
    WREG32(dev, arg, param);
    WREG32(dev, msg, 0x1bu);
    uint32_t r = 0;
    for (;;) {
        r = RREG32(dev, resp);
        if (r || probe_now_us() - start >= 1000000ull) break;
        IOSleep(1);
    }
    const uint64_t us = probe_now_us() - start;
    bool published=false;
    if (!r) __atomic_store_n(&gPpsmcEarlyPending, 1u, __ATOMIC_RELEASE);
    else if (r == SMUResp::OK && us < 1000000ull && smu_704_legacy_guard(dev) &&
             smu_boot_dpm_current(dev,expectedEpoch) &&
             __atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE)==expectedGeneration) {
        gBootUclkReceipt={expectedEpoch,expectedGeneration,smu_traffic_serial(),probe_now_us(),mhz};
        __atomic_store_n(&gBootUclkFloorMhz, mhz, __ATOMIC_RELEASE);
        n48dm::observe_floor({reinterpret_cast<uintptr_t>(&dev),gBootUclkReceipt.generation},gBootUclkReceipt.epoch,gBootUclkReceipt.serial);
        published=true;
    }
    SMU_LOG("BOOT-UCLK-FLOOR msg=0x1b param=0x%x resp=0x%x us=%llu held=%u; %s",
            param, r, us, (unsigned)published,
            !r ? "unanswered: mailbox latched, no retry" : published ? "UCLK floor at table maximum" :
            r == SMUResp::OK ? "ACK unusable: deadline, capability epoch or lifecycle changed" : "rejected");
}

static void smu_early_dpm_tables(const DeviceContext &dev, uint32_t pmfw,
                                uint32_t driverIf, bool featuresReady,
                                uint32_t featuresLo, uint32_t featuresHi,
                                const SmuSeq &setupSequence)
{
    // One attempt in this driver load. This is not firmware ownership and
    // neither a timeout nor a bad table sets the legacy blocked latch.
    if (!OSCompareAndSwap(0u, 1u, &gEarlyUclkAttempted)) return;
    auto refuse = [&](const char *why) {
        SMU_LOG("EARLY-DPM unsent reason=%s pmfw=%x if=%x features=%x_%x valid=0; boot-continues no-retry", why, pmfw, driverIf, featuresHi, featuresLo);
    };
    if (!setupSequence.held || __atomic_load_n(&gSmuOwner, __ATOMIC_ACQUIRE) != current_thread()) {
        refuse("setup-lock"); return;
    }
    const auto &gc = dev.ip.version[(int)IPBlock::GC];
    if (!dev.smuOnline || !dev.ip.isResolved(IPBlock::MP1, 1) ||
        gc.major != 12u || gc.minor != 0u || gc.rev != 1u ||
        pmfw != 0x00685000u || driverIf != 0x33u) { refuse("device-or-identity"); return; }
    if (!featuresReady || (featuresLo & n48dpmem::BootRequiredFeatures) != n48dpmem::BootRequiredFeatures) {
        refuse("feature-enable-or-readback"); return;
    }
    uint32_t rawSurvey = 0, fbPing = 0;
    PE_parse_boot_argn("navi48-smu", &rawSurvey, sizeof(rawSurvey));
    PE_parse_boot_argn("rdna4-smuping", &fbPing, sizeof(fbPing));
    if (rawSurvey || fbPing) { refuse("raw-survey-enabled"); return; }
    const auto epoch = __atomic_load_n(&gBootDpmEpoch, __ATOMIC_ACQUIRE);
    if (!epoch || epoch == UINT64_MAX) { refuse("epoch"); return; }
    const auto generation=__atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE);
    if (!generation || generation==UINT64_MAX) { refuse("lifecycle-generation"); return; }
    auto lifecycle_current=[&]{
        return smu_704_legacy_guard(dev) &&
               __atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE)==generation;
    };

    const uint32_t msg = SOC15_REG_OFFSET_BIDX(dev, IPBlock::MP1, 1, MP1Regs::C2PMSG_66);
    const uint32_t arg = SOC15_REG_OFFSET_BIDX(dev, IPBlock::MP1, 1, MP1Regs::C2PMSG_82);
    const uint32_t resp = SOC15_REG_OFFSET_BIDX(dev, IPBlock::MP1, 1, MP1Regs::C2PMSG_90);
    if (msg != n48dal::kPpsmcMsg || arg != n48dal::kPpsmcArg || resp != n48dal::kPpsmcResp) {
        refuse("mapping"); return;
    }
    const uint32_t regs[] = {msg, arg, resp};
    for (const auto reg : regs) {
        if (!dev.rmmio || uint64_t(reg) * 4ull + 4ull > dev.rmmioSize) { refuse("bounds"); return; }
    }
    uint32_t previous[3]{};
    probe_mailbox_snapshot(dev, previous, msg, arg, resp);
    const uint64_t serial = smu_traffic_serial();
    constexpr uint32_t maxMessages = n48dpmreader::MaxQueries;
    if (previous[0] != PPSMC::GetRunningSmuFeaturesHigh || previous[1] != featuresHi ||
        previous[2] != SMUResp::OK || !serial || serial > UINT64_MAX - maxMessages) {
        refuse("mailbox-not-idle-or-changed"); return;
    }
    // PPCLK_DCFCLK is 9 (5 is VCLK_0). Order is the requested six-clock
    // experiment; placement/protocol follows Linux, not its full clock list.
    SMU_LOG("EARLY-DPM prepare channel=PPSMC clocks=2,3,9,6,7,1 budget_us=1000000 max_messages=%u epoch=%llu serial=%llu", maxMessages, epoch, serial);
    const uint64_t start = probe_now_us();
    if (start > UINT64_MAX - 1000000ull) { refuse("deadline"); return; }
    const uint64_t deadline = start + 1000000ull;
    uint32_t sent = 0, lastResponse = 0;
    const char *failure = "none";
    auto fail = [&](const char *why) { failure = why; return false; };
    auto query = [&](uint32_t parameter, uint32_t &value) {
        if (!lifecycle_current()) return fail("startup-cancelled");
        if (__atomic_load_n(&gBootDpmEpoch,__ATOMIC_ACQUIRE)!=epoch) return fail("epoch-before-write");
        const auto clock = parameter >> 16, index = parameter & 65535u;
        if (!smu_boot_dpm_clock(clock) || !(index < 16u || index == 255u) || sent >= maxMessages)
            return fail("request-bound");
        if (smu_traffic_serial() != serial + sent) return fail("serial");
        if (probe_now_us() >= deadline) return fail("deadline-before-write");
        uint32_t before[3]{};
        probe_mailbox_snapshot(dev, before, msg, arg, resp);
        for (unsigned i = 0; i < 3; ++i)
            if (before[i] != previous[i]) return fail("prewrite-changed");
        const auto queryStart = probe_now_us();
        if (queryStart >= deadline) return fail("deadline-before-write");
        if (!lifecycle_current()) return fail("startup-cancelled");
        if (__atomic_load_n(&gBootDpmEpoch,__ATOMIC_ACQUIRE)!=epoch) return fail("epoch-before-write");
        smu_note_traffic();
        ++sent;
        WREG32(dev, resp, 0u);
        WREG32(dev, arg, parameter);
        WREG32(dev, msg, 0x1fu);
        lastResponse = 0;
        for (;;) {
            lastResponse = RREG32(dev, resp);
            if (lastResponse || probe_now_us() >= deadline) break;
            IOSleep(1);
        }
        const auto end = probe_now_us();
        uint32_t after[3]{};
        probe_mailbox_snapshot(dev, after, msg, arg, resp);
        const bool lifecycleCurrent=lifecycle_current();
        const bool epochCurrent=__atomic_load_n(&gBootDpmEpoch,__ATOMIC_ACQUIRE)==epoch;
        const bool ok = lifecycleCurrent && epochCurrent && end >= queryStart && end < deadline && lastResponse == SMUResp::OK &&
            after[0] == 0x1fu && after[2] == lastResponse && smu_traffic_serial() == serial + sent;
        SMU_LOG("EARLY-DPM query n=%u clock=%u index=%u msg=0x1f param=0x%x resp=0x%x value=0x%x complete=%u duration_us=%llu elapsed_us=%llu serial=%llu",
                sent, clock, index, parameter, lastResponse, after[1], (unsigned)ok,
                end - queryStart, end - start, smu_traffic_serial());
        if (!ok && !lastResponse) __atomic_store_n(&gPpsmcEarlyPending, 1u, __ATOMIC_RELEASE);
        if (!ok) return fail(!lastResponse ? "timeout" : !lifecycleCurrent ? "startup-cancelled" :
                             !epochCurrent ? "epoch-after-reply" : "response-or-provenance");
        for (unsigned i = 0; i < 3; ++i) previous[i] = after[i];
        value = after[1];
        return true;
    };
    n48dpmem::BootTables tables{};
    tables.epoch = epoch; tables.firmware = pmfw; tables.driverIf = driverIf;
    tables.featuresLo = featuresLo; tables.featuresHi = featuresHi;
    const auto read=n48dpmreader::read(query,tables);
    bool complete=read.complete;
    if(!complete && read.failure!=n48dpmreader::Failure::Query)
        fail(n48dpmreader::reason(read.failure));
    tables.serial = smu_traffic_serial(); tables.capturedUs = probe_now_us();
    if (complete && (!lifecycle_current() || tables.capturedUs < start || tables.capturedUs >= deadline ||
                     __atomic_load_n(&gBootDpmEpoch, __ATOMIC_ACQUIRE) != epoch ||
                     !n48dpmem::boot_tables_complete(tables))) complete = fail("final-capability-check");
    if (complete) {
        gBootDpmTables = tables;
        gBootDpmDevice = &dev; gBootDpmMmio = dev.rmmio; gBootDpmMmioSize = dev.rmmioSize;
        __atomic_store_n(&gBootDpmReady, 1u, __ATOMIC_RELEASE);
        n48dm::observe_tables({reinterpret_cast<uintptr_t>(&dev),__atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE)},tables.epoch,tables.serial);
    } else {
        // Only the table validity changes. Do not retain firmware ownership,
        // set a transport stop latch, retry, reset or change boot's return code.
        __atomic_store_n(&gBootDpmReady, 0u, __ATOMIC_RELEASE);
    }
    SMU_LOG("EARLY-DPM result complete=%u valid=%u fit=%u messages=%u resp=0x%x epoch=%llu elapsed_us=%llu serial=%llu->%llu counts=%u/%u/%u/%u/%u/%u maxima=%u/%u/%u/%u/%u/%u failure=%s; boot-continues capabilities-only no-owner no-retry no-restore",
            (unsigned)complete, (unsigned)complete, (unsigned)(complete && n48dpmem::valid_boot_tables(tables)), sent, lastResponse,
            epoch, probe_now_us() - start, serial, smu_traffic_serial(),
            tables.u.count, tables.f.count, tables.dcf.count, tables.disp.count, tables.dpp.count, tables.soc.count,
            tables.u.count ? tables.u.mhz[tables.u.count - 1] : 0u,
            tables.f.count ? tables.f.mhz[tables.f.count - 1] : 0u,
            tables.dcf.count ? tables.dcf.mhz[tables.dcf.count - 1] : 0u,
            tables.disp.count ? tables.disp.mhz[tables.disp.count - 1] : 0u,
            tables.dpp.count ? tables.dpp.mhz[tables.dpp.count - 1] : 0u,
            tables.soc.count ? tables.soc.mhz[tables.soc.count - 1] : 0u, failure);
    if (complete && n48dpmem::valid_boot_tables(tables))
        smu_boot_uclk_floor(dev, msg, arg, resp, tables.u.mhz[tables.u.count - 1],tables.epoch,generation);
}

static void smu_early_uclk_probe(const DeviceContext &dev, uint32_t pmfw,
                                 uint32_t driverIf, bool featuresReady,
                                 uint32_t featuresLo, uint32_t featuresHi,
                                 const SmuSeq &setupSequence)
{
    uint32_t optIn = 0;
    if (!PE_parse_boot_argn("navi48-early-uclk", &optIn, sizeof(optIn)))
        return;
    if (optIn == 2u) { smu_early_dpm_tables(dev, pmfw, driverIf, featuresReady, featuresLo, featuresHi, setupSequence); return; }
    if (optIn != 1u) return;
    // Claim even a refused attempt. Never run again on setup re-entry.
    if (!OSCompareAndSwap(0u, 1u, &gEarlyUclkAttempted)) return;
    SmuSeq sequence;
    const uint64_t begin = probe_now_us();
    auto refuse = [&](const char *reason) {
        SMU_LOG("EARLY-UCLK unsent reason=%s uptime_us=%llu pmfw=%x if=%x features=%x_%x; no retry",
                reason, begin, pmfw, driverIf, featuresHi, featuresLo);
    };
    if (!sequence.held) { refuse("lock"); return; }
    const auto &gc = dev.ip.version[(int)IPBlock::GC];
    if (!dev.smuOnline || !dev.ip.isResolved(IPBlock::MP1, 1) ||
        gc.major != 12u || gc.minor != 0u || gc.rev != 1u ||
        pmfw != 0x00685000u || driverIf != 0x33u) {
        refuse("device-or-identity"); return;
    }
    if (!featuresReady || !(featuresLo & (1u << 3))) {
        refuse("feature-enable-or-readback"); return;
    }
    // Raw boot surveys bypass the shared senders. Exclude those configurations
    // rather than claiming this reservation controls another driver's writes.
    uint32_t rawSurvey = 0, fbPing = 0;
    PE_parse_boot_argn("navi48-smu", &rawSurvey, sizeof(rawSurvey));
    PE_parse_boot_argn("rdna4-smuping", &fbPing, sizeof(fbPing));
    if (rawSurvey || fbPing) { refuse("raw-survey-enabled"); return; }
    if (smu_dp_policy_owned() || smu_query_probe_owned()) { refuse("owner"); return; }

    const uint32_t msg = SOC15_REG_OFFSET_BIDX(dev, IPBlock::MP1, 1, MP1Regs::C2PMSG_66);
    const uint32_t arg = SOC15_REG_OFFSET_BIDX(dev, IPBlock::MP1, 1, MP1Regs::C2PMSG_82);
    const uint32_t resp = SOC15_REG_OFFSET_BIDX(dev, IPBlock::MP1, 1, MP1Regs::C2PMSG_90);
    if (msg != n48dal::kPpsmcMsg || arg != n48dal::kPpsmcArg || resp != n48dal::kPpsmcResp) {
        refuse("mapping"); return;
    }
    const uint32_t regs[] = { msg, arg, resp, n48dal::kRegMsg, n48dal::kRegArg, n48dal::kRegResp };
    for (auto reg : regs) {
        if (!dev.rmmio || uint64_t(reg) * 4ull + 4ull > dev.rmmioSize) {
            refuse("bounds"); return;
        }
    }
    uint32_t before[3]{}, dalBefore[3]{}, after[3]{}, dalAfter[3]{};
    probe_mailbox_snapshot(dev, before, msg, arg, resp);
    probe_mailbox_snapshot(dev, dalBefore, n48dal::kRegMsg, n48dal::kRegArg, n48dal::kRegResp);
    const uint64_t serial = smu_traffic_serial();
    // The immediately preceding normal boot request was feature-high readback.
    // Require its recorded reply and idle responses in both mailbox snapshots.
    if (before[0] != PPSMC::GetRunningSmuFeaturesHigh || before[1] != featuresHi ||
        before[2] != SMUResp::OK || dalBefore[2] != SMUResp::OK || serial == UINT64_MAX) {
        SMU_LOG("EARLY-UCLK preflight PPSMC=%x/%x/%x DAL=%x/%x/%x serial=%llu",
                before[0], before[1], before[2], dalBefore[0], dalBefore[1], dalBefore[2], serial);
        refuse("mailbox-not-idle-or-changed"); return;
    }
    constexpr uint32_t message = 0x1fu;       // PPSMC GetDpmFreqByIndex
    constexpr uint32_t parameter = 0x000200ffu; // PPCLK_UCLK, descriptor
    SMU_LOG("EARLY-UCLK prepare channel=PPSMC msg=%x param=%x uptime_us=%llu serial=%llu pmfw=%x if=%x features=%x_%x",
            message, parameter, probe_now_us(), serial, pmfw, driverIf, featuresHi, featuresLo);
    const uint64_t start = probe_now_us();
    if (start > UINT64_MAX - 1000000ull) { refuse("deadline"); return; }
    const uint64_t deadline = start + 1000000ull;
    if (smu_dp_policy_owned() || smu_query_probe_owned() || smu_traffic_serial() != serial ||
        RREG32(dev, resp) != SMUResp::OK || RREG32(dev, n48dal::kRegResp) != SMUResp::OK) {
        refuse("prewrite-changed"); return;
    }
    if (probe_now_us() >= deadline) { refuse("deadline-before-write"); return; }
    if (!smu_704_legacy_guard(dev)) { refuse("startup-cancelled"); return; }
    // No gDalOwner claim: that unrelated lease is needed by HDMI scanout.
    // All managed PPSMC/DAL senders see this exclusion before the first write.
    __atomic_store_n(&gEarlyUclkBlocked, 1u, __ATOMIC_RELEASE);
    smu_note_traffic();
    WREG32(dev, resp, 0u);
    WREG32(dev, arg, parameter);
    WREG32(dev, msg, message);
    uint32_t response = 0;
    for (;;) {
        response = RREG32(dev, resp);
        if (response || probe_now_us() >= deadline) break;
        IOSleep(1);
    }
    const uint64_t end = probe_now_us();
    probe_mailbox_snapshot(dev, after, msg, arg, resp);
    probe_mailbox_snapshot(dev, dalAfter, n48dal::kRegMsg, n48dal::kRegArg, n48dal::kRegResp);
    const uint32_t descriptor = after[1];
    const uint32_t levels = descriptor & 0x7fffffffu;
    bool unchanged = true;
    for (unsigned i = 0; i < 3; ++i) unchanged &= dalBefore[i] == dalAfter[i];
    const bool complete = end >= start && end < deadline && response == SMUResp::OK &&
        after[0] == message && after[2] == response && unchanged &&
        smu_traffic_serial() == serial + 1ull && levels > 0u && levels <= 16u;
    // An ACK with uncertain provenance/descriptor is not sufficient to resume
    // this boot's SMU traffic. Do not clear the runtime or DP reservation here.
    if (complete) __atomic_store_n(&gEarlyUclkBlocked, 0u, __ATOMIC_RELEASE);
    SMU_LOG("EARLY-UCLK result sent=1 complete=%u response=%x descriptor=%x count=%u fine=%u elapsed_us=%llu serial=%llu->%llu blocked=%u PPSMC=%x/%x/%x->%x/%x/%x DAL=%x/%x/%x->%x/%x/%x; diagnostic-only no-cache no-retry",
            (unsigned)complete, response, descriptor, levels, descriptor >> 31,
            end - start, serial, smu_traffic_serial(), (unsigned)!complete,
            before[0], before[1], before[2], after[0], after[1], after[2],
            dalBefore[0], dalBefore[1], dalBefore[2], dalAfter[0], dalAfter[1], dalAfter[2]);
}
