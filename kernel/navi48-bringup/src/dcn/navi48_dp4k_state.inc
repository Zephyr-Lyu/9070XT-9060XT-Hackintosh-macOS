// Generic 4K high-refresh DP 1.4 + FEC + DSC 1.2 + ODM 2:1 runtime state and accessors.
// Included inside namespace n48dcn right before navi48_dcn_scan.inc.
// Behind boot-arg / NVRAM `navi48-dp4k=1|2` (OFF by default; 0 = legacy paths unchanged).
namespace {
struct Dp4kState {
    uint32_t tier = 0;
    volatile uint32_t active = 0;
    uint32_t promoted = 0;
    uint32_t bootBpc = 8;
    volatile uint32_t liveRateId = 1;
    volatile uint32_t targetHz = 0;
    volatile uint32_t liveHz = 0;
    uint8_t edidBase[128]{};
    Edid::DetailedTiming boot60{};
    uint32_t bootNeedDispKhz = 0;
    uint32_t bootNeedDppKhz = 0;
    dcn41_dp_promote60_overlay promote60{};
    n48dp4k::ModeTable modes{};
    dcn41_dp_dyn_overlay overlays[n48dp4k::kMaxModes]{};
    dcn41_dp_stream_target targets[n48dp4k::kMaxModes]{};
    n48dp4k::Reconciler reconciler{};
    n48dplt::Waits waits{};
};
static Dp4kState *gDp4k = nullptr;
static uint32_t gDp4kPromoted = 0;

static uint32_t dp4kReadNvram(const char *key) {
    uint32_t out = 0;
    if (IORegistryEntry *opt = IORegistryEntry::fromPath("/options", gIODTPlane)) {
        if (OSObject *obj = opt->copyProperty(key)) {
            if (OSData *d = OSDynamicCast(OSData, obj)) {
                const uint8_t *p = (const uint8_t *)d->getBytesNoCopy();
                const unsigned n = d->getLength();
                if (n >= 1u && p && p[0] >= '0' && p[0] <= '9') out = (uint32_t)(p[0] - '0');
                else if (n == 4u && p) memcpy(&out, p, 4u);
            } else if (OSString *s = OSDynamicCast(OSString, obj)) {
                const char *c = s->getCStringNoCopy();
                if (c && c[0] >= '0' && c[0] <= '9') out = (uint32_t)(c[0] - '0');
            } else if (OSNumber *num = OSDynamicCast(OSNumber, obj)) {
                out = num->unsigned32BitValue();
            }
            obj->release();
        }
        opt->release();
    }
    return out;
}
}  // namespace

uint32_t dp4kLevel() {
    static int cached = -1;
    if (cached < 0) {
        uint32_t safe = 0, val = 0;
        const bool isSafe = PE_parse_boot_argn("-x", &safe, sizeof(safe));
        bool present = PE_parse_boot_argn("navi48-dp4k", &val, sizeof(val));
        if (!present && !isSafe) {
            const uint32_t nv = dp4kReadNvram("navi48-dp4k");
            if (nv != 0u) { val = nv; present = true; }
        }
        cached = (int)n48dp4k::level(present, val, isSafe);
        amdgpu::dal_dp4k_set_tier2(cached == 2);
    }
    return (uint32_t)cached;
}

bool dp4kActive() {
    return gDp4k && __atomic_load_n(&gDp4k->active, __ATOMIC_ACQUIRE) != 0u;
}

bool dp4kPromoted() {
    return __atomic_load_n(&gDp4kPromoted, __ATOMIC_ACQUIRE) != 0u;
}

namespace {
static inline const n48dp4k::ModeCandidate *dp4kFindHz(uint32_t hz) {
    if (!dp4kActive() || hz < 100u) return nullptr;
    for (uint32_t i = 1u; i < gDp4k->modes.count && i < n48dp4k::kMaxModes; ++i) {
        if (gDp4k->modes.rows[i].hz == hz) return &gDp4k->modes.rows[i];
    }
    return nullptr;
}
static inline const n48dp4k::ModeCandidate *dp4kFindId(uint32_t id) {
    if (!dp4kActive() || !id) return nullptr;
    for (uint32_t i = 0u; i < gDp4k->modes.count && i < n48dp4k::kMaxModes; ++i) {
        if (gDp4k->modes.rows[i].id == id) return &gDp4k->modes.rows[i];
    }
    return nullptr;
}
static inline uint32_t dp4kIndexForHz(uint32_t hz) {
    if (!dp4kActive() || hz < 100u) return 0u;
    for (uint32_t i = 1u; i < gDp4k->modes.count && i < n48dp4k::kMaxModes; ++i) {
        if (gDp4k->modes.rows[i].hz == hz) return i;
    }
    return 0u;
}
static inline const dcn41_dp_dyn_overlay *dp4kOverlayFor(uint32_t hz) {
    const uint32_t idx = dp4kIndexForHz(hz);
    return (idx && gDp4k->overlays[idx].valid) ? &gDp4k->overlays[idx] : nullptr;
}
static inline const dcn41_dp_stream_target *dp4kTargetFor(uint32_t hz) {
    const uint32_t idx = dp4kIndexForHz(hz);
    return (idx && gDp4k->targets[idx].valid) ? &gDp4k->targets[idx] : nullptr;
}
static inline uint32_t dp4kFloorFor(uint32_t hz) {
    const auto *r = dp4kFindHz(hz);
    return r && r->floorMhz ? r->floorMhz : 720u;
}
static inline uint32_t dp4kMinDppFor(uint32_t hz) {
    const auto *r = dp4kFindHz(hz);
    return r ? r->minDppKhz : 0u;
}
static inline uint32_t dp4kBootHtotal() { return dp4kActive() ? gDp4k->boot60.hTotal() : 4000u; }
static inline uint32_t dp4kBootVtotal() { return dp4kActive() ? gDp4k->boot60.vTotal() : 2222u; }
static inline uint32_t dp4kBootPixKhz() { return dp4kActive() ? gDp4k->boot60.pixelClockKHz : 533250u; }
static inline bool dp4kEdidMatch(const uint8_t *ed, uint32_t len) {
    return dp4kActive() && ed && len >= 128u && memcmp(ed, gDp4k->edidBase, 128u) == 0;
}
static inline uint32_t dp4kLiveBpc() {
    if (!dp4kActive()) return 10u;
    return __atomic_load_n(&gDp4k->liveHz, __ATOMIC_ACQUIRE) ? 10u : gDp4k->bootBpc;
}
static inline uint32_t dp4kLiveRateId() {
    return dp4kActive() ? __atomic_load_n(&gDp4k->liveRateId, __ATOMIC_ACQUIRE) : 0u;
}
static inline void dp4kSetTargetHz(uint32_t hz) {
    if (dp4kActive()) __atomic_store_n(&gDp4k->targetHz, hz, __ATOMIC_RELEASE);
}
static inline bool dp4kMatchLiveRaster(uint32_t hTot, uint32_t vTot, uint32_t ctl,
                                       uint32_t div, uint32_t phase, uint32_t modulo,
                                       uint64_t &pixelHz) {
    if (!dp4kActive()) return false;
    const uint32_t lhz = __atomic_load_n(&gDp4k->liveHz, __ATOMIC_ACQUIRE);
    const uint32_t hz = lhz ? lhz : __atomic_load_n(&gDp4k->targetHz, __ATOMIC_ACQUIRE);
    const dcn41_dp_dyn_overlay *ov = dp4kOverlayFor(hz);
    if (!ov || !ov->valid) return false;
    if (hTot != (uint32_t)ov->htotal_m1 + 1u || vTot != (uint32_t)ov->vtotal_m1 + 1u) return false;
    if (ctl == UINT32_MAX || div == UINT32_MAX || (ctl & 0x1010u) != 0x1010u) return false;
    if (((div >> 1) & 0xfu) != (uint32_t)ov->dp_dto_int || phase != ov->dp_dto_phase || modulo != ov->dp_dto_modulo) return false;
    pixelHz = (uint64_t)((div >> 1) & 0xfu) * (uint64_t)modulo + (uint64_t)phase;
    return true;
}
static inline bool dp4kVcnRaster(uint32_t ht, uint32_t vt, uint64_t pixHz) {
    if (!dp4kActive()) return false;
    const uint32_t lhz = __atomic_load_n(&gDp4k->liveHz, __ATOMIC_ACQUIRE);
    const dcn41_dp_dyn_overlay *ov = dp4kOverlayFor(lhz);
    return ov && ov->valid && ht == (uint32_t)ov->htotal_m1 + 1u && vt == (uint32_t)ov->vtotal_m1 + 1u &&
           pixHz == (uint64_t)ov->pixel_khz * 1000ull;
}
static inline bool dp4kVcnOverlayTiming(const dcn41_dp_dyn_overlay *ov, uint32_t &htM1, uint32_t &vtM1, uint32_t &vstartup) {
    if (!ov || !ov->valid) return false;
    for (uint8_t i = 0u; i < ov->count; ++i) {
        const auto &e = ov->entries[i];
        if (e.segment == 2u && e.offset == 0x1b85u) {
            htM1 = ov->htotal_m1;
            vtM1 = ov->vtotal_m1;
            vstartup = e.value & 0x3ffu;
            return vstartup != 0u;
        }
    }
    return false;
}
static inline bool dp4kVcnExpectedTiming(uint32_t hz, uint32_t &htM1, uint32_t &vtM1, uint32_t &vstartup) {
    return dp4kActive() && dp4kVcnOverlayTiming(dp4kOverlayFor(hz), htM1, vtM1, vstartup);
}

// Defined in navi48_dp4k_init.inc (after navi48_main_rate.inc).
static bool dp4kWantQuery(uint32_t *wantId, uint32_t *changes, uint64_t *changedAtNs);
static void dp4kOnLive(uint32_t hz);
}  // namespace
