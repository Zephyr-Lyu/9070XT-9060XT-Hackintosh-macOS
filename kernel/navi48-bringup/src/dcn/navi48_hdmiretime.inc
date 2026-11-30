// DP51-BEGIN
static bool dp51HdmiRateAllowed() {
 const auto link=dpWantLink();
 return n48dp51::hdmi_rate_change(link==n48dpwant::Link::Boot60||link==n48dpwant::Link::Returned60,
  dcn_rreg(&gDcn,gDcn.seg[2]+0x1b2au),dcn_rreg(&gDcn,gDcn.seg[2]+0x1b2fu),dcn_rreg(&gDcn,gDcn.seg[2]+0x1b43u));
}
// DP51-END
// HDMI47-BEGIN
// Included at the end of namespace n48dcn (navi48_dcn.cpp). The engine is n48hrt (navi48_hdmiretime_pure.h, host-tested); this file binds it
// to the live registers through the DCN write allowlist, under the shared display admission (dpOperationAcquire: no main / DP2 round, no
// VCN bracket, single flight), refusing during a mode trial, an HDMI lease or a VCN reservation. Nothing runs with the switch off.
static uint32_t gHrtOn = 0, gHrtBusy = 0;
static n48hrt::State gHrtState{};
void hdmiRetimeLatch(bool on) { __atomic_store_n(&gHrtOn, on ? 1u : 0u, __ATOMIC_RELEASE); }
bool hdmiRetimeOn() { return __atomic_load_n(&gHrtOn, __ATOMIC_ACQUIRE) != 0u; }
static uint32_t hrt_rd(void *, uint32_t a) { return dcn_rreg(&gDcn, a); }
// REVIEW 928: the rate table from the sink's EDID (any monitor), built once after the boot EDID read; published with release / acquire.
static n48hrt::RateTable gHrtTable{};
static uint32_t gHrtTableState = 0;   // 0 none, 1 building, 2 ready
static n48hrt::Timing hrt_timing(const Edid::DetailedTiming &t) {
    return n48hrt::Timing{t.pixelClockKHz, t.hActive, t.hTotal(), t.hSyncOffset, t.hSyncWidth, t.vActive, uint32_t(t.vActive) + t.vBlank,
                          t.vSyncOffset, t.vSyncWidth, t.hSyncPositive, t.vSyncPositive, t.interlaced};
}
static const n48hrt::RateTable *hrt_table() {
    if (__atomic_load_n(&gHrtTableState, __ATOMIC_ACQUIRE) == 2u) return &gHrtTable;
    if (!__atomic_load_n(&gHdmiEdidReady, __ATOMIC_ACQUIRE)) return nullptr;
    uint32_t none = 0u;
    if (!__atomic_compare_exchange_n(&gHrtTableState, &none, 1u, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return nullptr;   // another thread builds
    n48hrt::Timing rows[n48he::kMaxRows];
    const uint32_t n = gHdmiEdidTable.count < n48he::kMaxRows ? gHdmiEdidTable.count : n48he::kMaxRows;
    for (uint32_t i = 0; i < n; ++i) rows[i] = hrt_timing(gHdmiEdidTable.rows[i].t);
    gHrtTable = n48hrt::build_rates(hrt_timing(n48he::kTyped), rows, n);
    for (uint32_t k = 0; k < gHrtTable.count; ++k) N48LOG("HDMI rate table: mode %u htotal %u -> %u mHz", k + 1u, gHrtTable.htotal[k], gHrtTable.mhz[k]);
    __atomic_store_n(&gHrtTableState, 2u, __ATOMIC_RELEASE);
    return &gHrtTable;
}
bool hdmiRetimeRate(uint32_t mode, uint32_t *htotal, uint32_t *mhz) {
    const n48hrt::RateTable *t = hdmiRetimeOn() ? hrt_table() : nullptr;
    if (!t || !htotal || !mhz || mode < 1u || mode > t->count) return false;
    *htotal = t->htotal[mode - 1u]; *mhz = t->mhz[mode - 1u]; return true;
}
static bool hrt_wr(void *, uint32_t a, uint32_t v) {
    if (!gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) return false;
    if (!dcn41_allow_write(&gDcn.allow, a, v, "hdmi47")) return false;
    amdgpu::WREG32(*gDcn.dev, a, v);
    return true;
}
static uint64_t hrt_now(void *) { return ::now_ns() / 1000ull; }
static void hrt_sleep(void *, uint32_t ms) { IOSleep(ms); }
static void hrt_spin(void *, uint32_t us) { IODelay(us); }
uint32_t hdmiRetime(uint32_t op, n48hrt::Report &rep) {
    rep = n48hrt::Report{};
    if (!hdmiRetimeOn()) return rep.rc = n48hrt::Off;
    const n48hrt::RateTable *table = hrt_table();   // REVIEW 928: op 0 status needs no table; op 1 = mode 2, op N = mode N
    if (op && (!table || (op == 1u ? 2u : op) > table->count)) return rep.rc = n48hrt::Arg;
    if (!gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) return rep.rc = n48hrt::NotLit;
    if (__atomic_exchange_n(&gHrtBusy, 1u, __ATOMIC_ACQ_REL)) return rep.rc = n48hrt::Busy;
    struct Leave { ~Leave() { __atomic_store_n(&gHrtBusy, 0u, __ATOMIC_RELEASE); } } leave;
    const n48hrt::Hw hw{nullptr, hrt_rd, hrt_wr, hrt_now, hrt_sleep, hrt_spin};
    if (op == 0u) {                                            // read-only: the raster in force and its measured rate
        rep.step = 1;
        const uint32_t h = hrt_rd(nullptr, n48hrt::kOtg2.hTotal), f = hrt_rd(nullptr, n48hrt::kOtg2.refcyc), c = hrt_rd(nullptr, n48hrt::kOtg2.otgCtl);
        rep.from = {h & n48hrt::kHMask, f & n48hrt::kRefMask}; rep.uf0 = hrt_rd(nullptr, n48hrt::kOtg2.underflow);
        if (h == n48hrt::kUnreadable || f == n48hrt::kUnreadable || c == n48hrt::kUnreadable) return rep.rc = n48hrt::Unreadable;
        if (!(c & n48hrt::kOtgMasterEn)) return rep.rc = n48hrt::NotLit;
        rep.m0 = n48hrt::measure(hw, n48hrt::kOtg2, 300u);
        return rep.rc = gHrtState.latched ? n48hrt::Latched : n48hrt::Ok;
    }
    if (modeTrialBusy() || gHdmiLease.blocked() || n48vcnrt::reserved()) return rep.rc = n48hrt::Busy;
    if (!dpOperationAcquire()) return rep.rc = n48hrt::Busy;
    struct Round { ~Round() { __atomic_store_n(&gDpLtBusy, 0u, __ATOMIC_RELEASE); } } round;
// DP51-BEGIN
    if(!dp51HdmiRateAllowed()) {
        N48LOG("HDMI47 trial refused: main-display-not-verified-60Hz; variant=%s",dp51Variant());
        return rep.rc=n48hrt::MainNot60;
    }
// DP51-END
    const uint32_t rc = n48hrt::trial(hw, n48hrt::kOtg2, gHrtState, *table, op == 1u ? 2u : op, 3000u, rep);   // op 1 = mode 2 (as before), op N = mode N
    N48LOG("HDMI47 trial rc=%u(%s) step=%u H %u->%u->%u refcyc %u->%u->%u rate %u->%u->%u mHz (frames %u/%u/%u us %u/%u/%u) lock_us=%u pend_us=%u uf %x/%x/%x latched=%u",
           rc, n48hrt::rc_name(rc), rep.step, rep.from.hTotal, rep.to.hTotal, rep.back.hTotal, rep.from.refcyc, rep.to.refcyc, rep.back.refcyc,
           rep.m0.mhz, rep.m1.mhz, rep.m2.mhz, rep.m0.frames, rep.m1.frames, rep.m2.frames, rep.m0.us, rep.m1.us, rep.m2.us,
           rep.lockUs, rep.pendUs, rep.uf0, rep.uf1, rep.uf2, gHrtState.latched ? 1u : 0u);
    return rc;
}
uint32_t hdmiRetimeMode() {
    if (!hdmiRetimeOn() || gHrtState.latched) return 0u;
    const uint32_t h = hrt_rd(nullptr, n48hrt::kOtg2.hTotal);
    const n48hrt::RateTable *t = hrt_table();
    return h == n48hrt::kUnreadable || !t ? 0u : n48hrt::mode_of_h(*t, h & n48hrt::kHMask);
}
uint32_t hdmiRetimeFlags() {
    return (gHrtState.latched ? N48_MST_FAILED : 0u) | (__atomic_load_n(&gHrtBusy, __ATOMIC_ACQUIRE) ? N48_MST_BUSY : 0u);
}
int hdmiRetimeSet(uint32_t mode, uint32_t *now) {
    if (!now) return (int)n48hrt::kSmrRefused;
    *now = hdmiRetimeMode();
    if (!hdmiRetimeOn()) return (int)n48hrt::kSmrRefused;
    if (gHrtState.latched) { *now = 0u; return (int)n48hrt::kSmrFailed; }
    if (!gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) return (int)n48hrt::kSmrRefused;
    if (__atomic_exchange_n(&gHrtBusy, 1u, __ATOMIC_ACQ_REL)) return (int)n48hrt::kSmrBusy;
    struct Leave { ~Leave() { __atomic_store_n(&gHrtBusy, 0u, __ATOMIC_RELEASE); } } leave;
    // the shared display admission; a running 4K / DP2 transition gets up to 2 s to finish (DP2's path waits 6 s the same way)
    bool admitted = false;
    for (uint32_t waited = 0; !admitted && waited <= 2000u; waited += 50u) {
        if (!modeTrialBusy() && !gHdmiLease.blocked() && !n48vcnrt::reserved() && dpOperationAcquire()) admitted = true;
        else IOSleep(50);
    }
    if (!admitted) { N48LOG("HDMI47 set_mode %u: BUSY (a display round, lease or VCN bracket kept the admission for 2 s)", mode); return (int)n48hrt::kSmrBusy; }
    struct Round { ~Round() { __atomic_store_n(&gDpLtBusy, 0u, __ATOMIC_RELEASE); } } round;
    const n48hrt::Hw hw{nullptr, hrt_rd, hrt_wr, hrt_now, hrt_sleep, hrt_spin};
    n48hrt::Report rep{};
    const n48hrt::RateTable *table = hrt_table();
    if (!table) return (int)n48hrt::kSmrRefused;
// DP51-BEGIN
    *now=hdmiRetimeMode(); // refreshed after admission; the pre-wait value may be stale
    if(!dp51HdmiRateAllowed()) {
        N48LOG("HDMI47 set_mode %u refused: main-display-not-verified-60Hz; variant=%s",mode,dp51Variant());
        return (int)n48hrt::kSmrRefused;
    }
// DP51-END
    const uint32_t smr = n48hrt::set_mode(hw, n48hrt::kOtg2, gHrtState, *table, mode, *now, rep);
    N48LOG("HDMI47 set_mode %u -> answer %u now %u (rc %u %s, step %u) H %u->%u refcyc %u->%u measured %u mHz (%u frames / %u us) back %u mHz uf %x/%x/%x lock_us=%u pend_us=%u latched=%u",
           mode, smr, *now, rep.rc, n48hrt::rc_name(rep.rc), rep.step, rep.from.hTotal, rep.to.hTotal, rep.from.refcyc, rep.to.refcyc,
           rep.m1.mhz, rep.m1.frames, rep.m1.us, rep.m2.mhz, rep.uf0, rep.uf1, rep.uf2, rep.lockUs, rep.pendUs, gHrtState.latched ? 1u : 0u);
    return (int)smr;
}
// HDMI47-END
