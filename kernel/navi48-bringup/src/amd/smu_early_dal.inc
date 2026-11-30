// 698: included inside namespace amdgpu after smu_early_uclk.inc.
// Six DAL queries, explicitly opt-in and diagnostic only. No caller may use
// this report as a current firmware/clock receipt or a modeset permission.
static uint32_t gEarlyDalAttempted;
static uint32_t gEarlyDalBlocked;
static n48earlydal::State gEarlyDalState{};

bool smu_early_dal_blocked()
{
    return __atomic_load_n(&gEarlyDalBlocked, __ATOMIC_ACQUIRE) != 0u;
}

struct EarlyDalIo {
    const DeviceContext &dev;
    const SmuSeq &sequence;
    uint64_t epoch;
    bool ready;

    uint64_t now() { return probe_now_us(); }
    uint64_t serial() { return smu_traffic_serial(); }
    uint32_t read(uint32_t reg) { return RREG32(dev, reg); }
    bool write(uint32_t reg, uint32_t value) {
        // The pure collector supplies only RESP/ARG/MSG. Recheck the held
        // setup context before EACH word so a partial send is not retried.
        if (!smu_704_legacy_guard(dev) || !ready || !sequence.held ||
            __atomic_load_n(&gSmuOwner, __ATOMIC_ACQUIRE) != current_thread() ||
            !smu_boot_dpm_current(dev, epoch) || smu_dp_policy_owned() ||
            smu_query_probe_owned()) return false;
        if (reg != n48dal::kRegResp && reg != n48dal::kRegArg &&
            reg != n48dal::kRegMsg) return false;
        WREG32(dev, reg, value);
        return true;
    }
    void sleep(uint32_t us) {
        if (us >= 1000u) IOSleep(us / 1000u);
        else if (us) IODelay(us);
    }
    void noteTraffic() { smu_note_traffic(); }
    void trace(const n48earlydal::Entry &e) {
        SMU_LOG("EARLY-DAL query n=%u msg=0x%x param=0x%x sent=%u writes=%u resp=0x%x value=0x%x fault=%u start_us=%llu end_us=%llu duration_us=%llu serial=%llu->%llu DAL before=%x/%x/%x after=%x/%x/%x PPSMC before=%x/%x/%x after=%x/%x/%x",
            e.index, e.message, e.parameter, (unsigned)e.sent, e.writes, e.response, e.value,
            (unsigned)e.fault, e.startUs, e.endUs,
            e.endUs >= e.startUs ? e.endUs - e.startUs : 0ull,
            e.serialBefore, e.serialAfter,
            e.before.dal[0], e.before.dal[1], e.before.dal[2],
            e.after.dal[0], e.after.dal[1], e.after.dal[2],
            e.before.ppsmc[0], e.before.ppsmc[1], e.before.ppsmc[2],
            e.after.ppsmc[0], e.after.ppsmc[1], e.after.ppsmc[2]);
    }
};

// roadmap-4k160 E7c: opt-in (navi48-dal-wmtable=1) Linux watermark-range upload before
// NumOfDisplays. The 112-byte table goes into the LAST page of the fixed, boot-cleared
// 64 KiB SMU driver-table slot (+0xF000; TABLE5 and the board exports use the first 4 KiB),
// is read back, published through the HDP flush, then exactly 0x5/0x6/0x8(2) are sent with
// the single-message discipline. Returns true when not armed (caller continues as E6),
// true after a complete upload, false otherwise (early DAL then blocked; no retry).
constexpr uint64_t kEarlyDalWmSlot = 0xF000u;
static_assert(kEarlyDalWmSlot + n48earlydal::kWatermarkTableBytes <= kSMUDriverTableSize, "WM table inside the SMU slot");
static_assert(kEarlyDalWmSlot >= 0x1000u, "WM table clear of the TABLE5 page");
static bool smu_early_dal_watermarks(const DeviceContext &dev, EarlyDalIo &io)
{
    uint32_t option = 0;
    if (!PE_parse_boot_argn("navi48-dal-wmtable", &option, sizeof(option)) || option != 1u) return true;
    auto block = [&](const char *why) {
        SMU_LOG("EARLY-DAL wmtable unsent-or-failed reason=%s; NumOfDisplays not sent, no retry", why);
        __atomic_store_n(&gEarlyDalBlocked, 1u, __ATOMIC_RELEASE);
        return false;
    };
    if (!io.ready || smu_early_dal_blocked()) return block("early-dal-not-ready");
    if (!dev.bar0 || !navi48_bar0_write_combined() || dev.vramBase > UINT64_MAX - kSMUDriverTableVRAMOffset - kEarlyDalWmSlot)
        return block("bar0");
    const uint64_t off = dev.vramBase + kSMUDriverTableVRAMOffset + kEarlyDalWmSlot;
    const uint64_t page = 0x1000u;
    if (off + page > dev.bar0Size || off + page > dev.vramLimit || off + page > dev.vramSizeBytes ||
        !dev.vramMcBase || dev.vramMcBase > UINT64_MAX - off) return block("bounds");
    const uint64_t mc = dev.vramMcBase + off;
    const uint32_t hi = uint32_t(mc >> 32), lo = uint32_t(mc & 0xffffffffu);
    if (!n48earlydal::allowedSingle(n48earlydal::kSetDalDramAddrHighMsg, hi) ||
        !n48earlydal::allowedSingle(n48earlydal::kSetDalDramAddrLowMsg, lo)) return block("mc-address");
    uint8_t table[n48earlydal::kWatermarkTableBytes];
    n48earlydal::watermarkTable(table);
    bar0_memset_vram(dev, off, 0u, page);
    bar0_memcpy_to_vram(dev, off, table, sizeof(table));
    const volatile uint8_t *raw = dev.bar0 + off;
    for (unsigned i = 0; i < page; ++i)
        if (raw[i] != (i < sizeof(table) ? table[i] : 0u)) return block("readback");
    if (!smu_table_publish_cpu_writes(dev, [&] { return io.ready && io.sequence.held &&
            __atomic_load_n(&gSmuOwner, __ATOMIC_ACQUIRE) == current_thread(); }))
        return block("hdp-publish");
    const uint32_t msgs[3] = {n48earlydal::kSetDalDramAddrHighMsg, n48earlydal::kSetDalDramAddrLowMsg,
                              n48earlydal::kTransferTableDram2SmuMsg};
    const uint32_t params[3] = {hi, lo, n48earlydal::kTableWatermarks};
    for (unsigned k = 0; k < 3; ++k) {
        const auto s = n48earlydal::sendSingle(io, io.ready, msgs[k], params[k], 10u + k);
        const auto &e = s.entry;
        SMU_LOG("EARLY-DAL wmtable step=%u msg=0x%x param=0x%x ok=%u fault=%u sent=%u writes=%u resp=0x%x value=0x%x duration_us=%llu serial=%llu->%llu DAL before=%x/%x/%x after=%x/%x/%x PPSMC before=%x/%x/%x after=%x/%x/%x mc=%#llx",
                k, msgs[k], params[k], (unsigned)s.ok, (unsigned)s.fault, (unsigned)e.sent, e.writes, e.response, e.value,
                e.endUs >= e.startUs ? e.endUs - e.startUs : 0ull, e.serialBefore, e.serialAfter,
                e.before.dal[0], e.before.dal[1], e.before.dal[2], e.after.dal[0], e.after.dal[1], e.after.dal[2],
                e.before.ppsmc[0], e.before.ppsmc[1], e.before.ppsmc[2], e.after.ppsmc[0], e.after.ppsmc[1], e.after.ppsmc[2],
                (unsigned long long)mc);
        if (!s.ok) { __atomic_store_n(&gEarlyDalBlocked, 1u, __ATOMIC_RELEASE); return false; }
    }
    return true;
}

// roadmap-4k160 E6: opt-in (navi48-dal-numdisplays=1) single NumOfDisplays(1), only
// after a completely valid early-DAL run and only when exactly OTG0 is enabled
// (read-only OTG_CONTROL check). Any failure blocks later DAL writes exactly like
// an early-DAL failure (the boot then quarantines this SMU path); no retry.
static void smu_early_dal_numdisplays(const DeviceContext &dev, EarlyDalIo &io,
                                     const n48earlydal::Report &r)
{
    uint32_t option = 0;
    if (!PE_parse_boot_argn("navi48-dal-numdisplays", &option, sizeof(option)) || option != 1u) return;
    if (!r.valid || r.blocked || smu_early_dal_blocked()) {
        SMU_LOG("EARLY-DAL numdisplays unsent reason=early-dal-not-valid; no retry");
        return;
    }
    uint32_t mask = 0, ctl[4] = {};
    for (unsigned i = 0; i < 4; ++i) {
        const uint64_t a = uint64_t(n48earlydal::kDcnSeg2) + n48earlydal::kOtgControl[i];
        if (!dev.rmmio || a * 4ull + 4ull > dev.rmmioSize) {
            SMU_LOG("EARLY-DAL numdisplays unsent reason=otg-bounds; no retry");
            return;
        }
        ctl[i] = RREG32(dev, uint32_t(a));
        if (ctl[i] != 0xffffffffu && (ctl[i] & 1u)) mask |= 1u << i;
    }
    if (mask != 1u) {
        SMU_LOG("EARLY-DAL numdisplays unsent reason=otg-mask-%#x (want OTG0 only) ctl=%x/%x/%x/%x; no retry",
                mask, ctl[0], ctl[1], ctl[2], ctl[3]);
        return;
    }
    if (!smu_early_dal_watermarks(dev, io)) return;   // E7c (opt-in); refusal or failure sends no NumOfDisplays
    const auto n = n48earlydal::notifyDisplays(io, io.ready, 1u);
    const auto &e = n.entry;
    SMU_LOG("EARLY-DAL numdisplays n=%u ok=%u fault=%u sent=%u writes=%u resp=0x%x value=0x%x duration_us=%llu serial=%llu->%llu DAL before=%x/%x/%x after=%x/%x/%x PPSMC before=%x/%x/%x after=%x/%x/%x otg-mask=%#x",
            n.count, (unsigned)n.ok, (unsigned)n.fault, (unsigned)e.sent, e.writes, e.response, e.value,
            e.endUs >= e.startUs ? e.endUs - e.startUs : 0ull, e.serialBefore, e.serialAfter,
            e.before.dal[0], e.before.dal[1], e.before.dal[2], e.after.dal[0], e.after.dal[1], e.after.dal[2],
            e.before.ppsmc[0], e.before.ppsmc[1], e.before.ppsmc[2], e.after.ppsmc[0], e.after.ppsmc[1], e.after.ppsmc[2], mask);
    if (!n.ok) { __atomic_store_n(&gEarlyDalBlocked, 1u, __ATOMIC_RELEASE); return; }
    // roadmap-4k160 E7a: opt-in (boot-arg navi48-dal-dmubwait=0 present with value 0) ONE
    // SetAlwaysWaitDmcubResp(0), only after a successful NumOfDisplays(1). Same discipline.
    uint32_t wait = 1;
    if (PE_parse_boot_argn("navi48-dal-dmubwait", &wait, sizeof(wait)) && wait == 0u) {
    const auto w = n48earlydal::sendSingle(io, io.ready, n48earlydal::kSetAlwaysWaitDmcubRespMsg, 0u, 8u);
    const auto &f = w.entry;
    SMU_LOG("EARLY-DAL dmubwait param=0 ok=%u fault=%u sent=%u writes=%u resp=0x%x value=0x%x duration_us=%llu serial=%llu->%llu DAL before=%x/%x/%x after=%x/%x/%x PPSMC before=%x/%x/%x after=%x/%x/%x",
            (unsigned)w.ok, (unsigned)w.fault, (unsigned)f.sent, f.writes, f.response, f.value,
            f.endUs >= f.startUs ? f.endUs - f.startUs : 0ull, f.serialBefore, f.serialAfter,
            f.before.dal[0], f.before.dal[1], f.before.dal[2], f.after.dal[0], f.after.dal[1], f.after.dal[2],
            f.before.ppsmc[0], f.before.ppsmc[1], f.before.ppsmc[2], f.after.ppsmc[0], f.after.ppsmc[1], f.after.ppsmc[2]);
    if (!w.ok) { __atomic_store_n(&gEarlyDalBlocked, 1u, __ATOMIC_RELEASE); return; }
    }
    // roadmap-4k160 E7b: opt-in (boot-arg navi48-dal-uclkpstate=0, value exactly 0) ONE
    // SetUclkPstateAllow(0), only after a successful NumOfDisplays(1). Same discipline.
    uint32_t allow = 1;
    if (!PE_parse_boot_argn("navi48-dal-uclkpstate", &allow, sizeof(allow)) || allow != 0u) return;
    const auto u = n48earlydal::sendSingle(io, io.ready, n48earlydal::kSetUclkPstateAllowMsg, 0u, 9u);
    const auto &g = u.entry;
    SMU_LOG("EARLY-DAL uclkpstate param=0 ok=%u fault=%u sent=%u writes=%u resp=0x%x value=0x%x duration_us=%llu serial=%llu->%llu DAL before=%x/%x/%x after=%x/%x/%x PPSMC before=%x/%x/%x after=%x/%x/%x",
            (unsigned)u.ok, (unsigned)u.fault, (unsigned)g.sent, g.writes, g.response, g.value,
            g.endUs >= g.startUs ? g.endUs - g.startUs : 0ull, g.serialBefore, g.serialAfter,
            g.before.dal[0], g.before.dal[1], g.before.dal[2], g.after.dal[0], g.after.dal[1], g.after.dal[2],
            g.before.ppsmc[0], g.before.ppsmc[1], g.before.ppsmc[2], g.after.ppsmc[0], g.after.ppsmc[1], g.after.ppsmc[2]);
    if (!u.ok) __atomic_store_n(&gEarlyDalBlocked, 1u, __ATOMIC_RELEASE);
}

static void smu_early_dal_probe(const DeviceContext &dev, uint32_t pmfw,
                              uint32_t driverIf, bool featuresReady,
                              uint32_t featuresLo, const SmuSeq &setupSequence)
{
    uint32_t option = 0;
    if (!PE_parse_boot_argn("navi48-early-dal", &option, sizeof(option)) || option != 1u)
        return;
    // The existing =2 claim protects this driver's state/mappings from normal
    // service termination. Never add an unprotected independent lifetime.
    if (!smu_boot_dpm_enabled() || !smu_early_uclk_attempted()) {
        SMU_LOG("EARLY-DAL unsent reason=requires-early-uclk2-claim; boot-continues no retry");
        return;
    }
    if (!OSCompareAndSwap(0u, 1u, &gEarlyDalAttempted)) return;

    const char *reason = "none";
    auto require = [&](bool ok, const char *why) {
        if (!ok) reason = why;
        return ok;
    };
    n48dpmem::BootTables tables{};
    const auto &gc = dev.ip.version[(int)IPBlock::GC];
    uint32_t rawSurvey = 0, fbPing = 0;
    PE_parse_boot_argn("navi48-smu", &rawSurvey, sizeof(rawSurvey));
    PE_parse_boot_argn("rdna4-smuping", &fbPing, sizeof(fbPing));
    bool ready = require(setupSequence.held &&
                         __atomic_load_n(&gSmuOwner, __ATOMIC_ACQUIRE) == current_thread(), "setup-lock") &&
        require(dev.smuOnline && dev.ip.isResolved(IPBlock::MP1, 1) &&
                gc.major == 12u && gc.minor == 0u && gc.rev == 1u &&
                pmfw == 0x00685000u && driverIf == 0x33u, "device-or-identity") &&
        require(featuresReady && (featuresLo & n48dpmem::BootRequiredFeatures) == n48dpmem::BootRequiredFeatures,
                "feature-enable-or-readback") &&
        require(!rawSurvey && !fbPing, "raw-survey-enabled") &&
        require(!smu_dp_policy_owned() && !smu_query_probe_owned(), "owner") &&
        require(smu_boot_dpm_copy(dev, &tables) && n48dpmem::valid_boot_tables(tables) &&
                tables.firmware == pmfw && tables.driverIf == driverIf && tables.u.count &&
                smu_boot_uclk_floor_mhz() == tables.u.mhz[tables.u.count - 1], "boot-tables-or-floor");

    const uint32_t msg = SOC15_REG_OFFSET_BIDX(dev, IPBlock::MP1, 1, MP1Regs::C2PMSG_66);
    const uint32_t arg = SOC15_REG_OFFSET_BIDX(dev, IPBlock::MP1, 1, MP1Regs::C2PMSG_82);
    const uint32_t resp = SOC15_REG_OFFSET_BIDX(dev, IPBlock::MP1, 1, MP1Regs::C2PMSG_90);
    ready = ready && require(msg == n48dal::kPpsmcMsg && arg == n48dal::kPpsmcArg &&
                             resp == n48dal::kPpsmcResp, "mapping");
    const uint32_t regs[] = {n48dal::kRegMsg, n48dal::kRegArg, n48dal::kRegResp, msg, arg, resp};
    if (ready) for (auto reg : regs)
        if (!require(dev.rmmio && uint64_t(reg) * 4ull + 4ull <= dev.rmmioSize, "bounds")) {
            ready = false; break;
        }

    SMU_LOG("EARLY-DAL prepare stage=post-uclk-floor-before-idle ready=%u reason=%s budget_us=2000000 max_messages=6 pmfw=%x if=%x epoch=%llu serial=%llu; diagnostic-only no-owner no-mode",
            (unsigned)ready, reason, pmfw, driverIf, tables.epoch, smu_traffic_serial());
    EarlyDalIo io{dev, setupSequence, tables.epoch, ready};
    const auto &r = n48earlydal::run(io, gEarlyDalState, true, ready, pmfw, driverIf);
    // No capability invalidation, retained SMU lock, DAL owner, PPSMC stop,
    // retry or restore. Only later DAL writes are refused after any failure.
    if (r.blocked) __atomic_store_n(&gEarlyDalBlocked, 1u, __ATOMIC_RELEASE);
    smu_early_dal_numdisplays(dev, io, r);
    SMU_LOG("EARLY-DAL result valid=%u blocked=%u issued=%u completed=%u fault=%u reason=%s firmware=%x if=%x header=%x descriptor=%x min_mhz=%u max_mhz=%u start_us=%llu end_us=%llu; boot-continues diagnostic-only no-clock no-owner no-retry no-restore",
            (unsigned)r.valid, (unsigned)r.blocked, r.issued, r.completed, (unsigned)r.fault, n48earlydal::name(r.fault),
            r.firmware, r.driverIf, r.header, r.descriptor, r.minMhz, r.maxMhz, r.startUs, r.endUs);
}
