// roadmap-4k160 UNI (18 Nov): the GENERIC fan upload's kernel IO (pure logic: n48_fan_pure.h / n48_fan_apply.h). Private 704 startup only,
// the same window, owner and VRAM transfer area as the exact-board Zero RPM switch (kernel_smu_zero_rpm_apply.inc); its stage/upload
// differ only in WHAT they accept: the one payload n48fan::build made from this boot's own capture.
#include "n48_fan_apply.h"
static n48zero::Report gFanGeneric;
static uint32_t gFanGenericPublished;
static n48fan::Request gFanRequest;
static n48fan::Limits gFanLimits;
static uint32_t gFanReason;   // n48fan::Reason of the request (format / validation), 0 = ok
static uint8_t gFanPayload[n48fan::OdBytes];
const n48zero::Report *smu_fan_generic_record() {
    return __atomic_load_n(&gFanGenericPublished, __ATOMIC_ACQUIRE) ? &gFanGeneric : nullptr;
}
struct SmuFanGenericIO : SmuZeroRpmApplyIO {
    SmuFanGenericIO(DeviceContext &d, uint64_t e, uint64_t o, uint64_t end) : SmuZeroRpmApplyIO(d, e, o, end) {}
    bool same(const uint8_t *a) const { for (uint32_t i = 0; i < n48fan::OdBytes; ++i) if (a[i] != gFanPayload[i]) return false; return true; }
    bool stage(const uint8_t *src, uint32_t bytes) {
        if (staged || bytes != n48fan::OdBytes || !src || !same(src) || !available() ||
            n48fan::qualifyGeneric(gZeroRpmProbe) != n48zero::Reason::None || serial() != gZeroRpmProbe.serialEnd) return false;
        if (!prepare(0xa5, n48odprobe::RawBytes)) return false;
        for (uint32_t i = 0; i < bytes; ++i) pending[i] = src[i];
        bar0_memcpy_to_vram(dev, offset, pending, bytes);
        __asm__ __volatile__("mfence" ::: "memory");
        const volatile uint8_t *raw = dev.bar0 + offset;
        for (uint32_t i = 0; i < bytes; ++i) if (raw[i] != pending[i]) return false;
        if (!available()) return false;
        WREG32(dev, 0x7f000u / 4u, 0);          // the HDP flush, exactly as the exact-board path
        __asm__ __volatile__("mfence" ::: "memory");
        (void)RREG32(dev, 0x0de3u);
        if (!available()) return false;
        staged = true; return true;
    }
    bool upload(uint64_t end, n48board::Reply &out) {
        out = {}; const bool permitted = staged; staged = false;
        if (!permitted || !same(pending) || !available() || now() >= end || serial() != gZeroRpmProbe.serialEnd ||
            RREG32(dev, n48dal::kPpsmcResp) != 1 || RREG32(dev, n48dal::kRegResp) != 1) return false;
        const volatile uint8_t *raw = dev.bar0 + offset;
        for (uint32_t i = 0; i < n48fan::OdBytes; ++i) if (raw[i] != pending[i]) return false;
        for (uint32_t i = n48fan::OdBytes; i < n48odprobe::RawBytes; ++i) if (raw[i] != 0xa5) return false;
        uint32_t dal[3]{}; probe_mailbox_snapshot(dev, dal, n48dal::kRegMsg, n48dal::kRegArg, n48dal::kRegResp);
        if (!owns(epoch) || now() >= end || serial() == UINT64_MAX) return false;
        smu_boot_dpm_before_ppsmc(PPSMC::TransferTableDram2Smu, 8);
        smu_note_traffic(); out.sent = 1;
        WREG32(dev, n48dal::kPpsmcResp, 0); WREG32(dev, n48dal::kPpsmcArg, 8);
        WREG32(dev, n48dal::kPpsmcMsg, PPSMC::TransferTableDram2Smu);
        for (unsigned n = 0; n < 101; ++n) {
            if (!owns(epoch) || now() >= end) return false;
            out.response = RREG32(dev, n48dal::kPpsmcResp);
            if (out.response) break;
            IOSleep(1);
        }
        if (!owns(epoch) || now() >= end || (out.response != SMUResp::OK && out.response != SMUResp::UnknownCmd) ||
            RREG32(dev, n48dal::kPpsmcMsg) != PPSMC::TransferTableDram2Smu) return false;
        out.value = RREG32(dev, n48dal::kPpsmcArg);
        uint32_t after[3]{}; probe_mailbox_snapshot(dev, after, n48dal::kRegMsg, n48dal::kRegArg, n48dal::kRegResp);
        for (unsigned i = 0; i < 3; ++i) if (dal[i] != after[i]) return false;
        return owns(epoch);
    }
};
// The request of this boot, from NVRAM (read once, before the capture). Returns true when there is one.
static bool smu_fan_generic_request() {
    gFanRequest = n48fan::Request{}; gFanReason = 0;
    char z[8] = {}; const size_t zl = navi48_nvram_text("navi48-fan-zero", z, sizeof z - 1);
    if (zl) {
        if ((z[0] == '0' || z[0] == '1') && (zl == 1 || z[1] == '\0')) gFanRequest.zero = z[0] - '0';
        else gFanReason = uint32_t(n48fan::Reason::Format);
    }
    char c[64] = {}; const size_t cl = navi48_nvram_text("navi48-fan-curve", c, sizeof c - 1);
    if (cl) {
        n48fan::Request parsed = gFanRequest;
        const auto why = n48fan::parseCurve(c, cl, parsed);
        if (why == n48fan::Reason::None) gFanRequest = parsed; else gFanReason = uint32_t(why);
    }
    return gFanRequest.any();
}
// After a qualified capture: validate against the board's own limits, build, upload, read back twice. false = a fault (quarantine).
static bool smu_fan_generic_apply(DeviceContext &dev, uint64_t epoch) {
    gFanLimits = n48fan::locateLimits(gZeroRpmProbe.samples[0].raw, gZeroRpmProbe.samples[0].changedEnd);
    const auto why = n48fan::validate(gFanRequest, gFanLimits, gZeroRpmProbe.samples[2].raw);
    if (why != n48fan::Reason::None || n48fan::qualifyGeneric(gZeroRpmProbe) != n48zero::Reason::None) {
        if (why != n48fan::Reason::None) gFanReason = uint32_t(why);
        gFanGeneric.state = n48zero::State::Skipped;
        __atomic_store_n(&gFanGenericPublished, 1u, __ATOMIC_RELEASE);
        SMU_LOG("fan generic: not applied (%s; limits %s at %u, %u candidate(s))", n48fan::reasonName(why),
                gFanLimits.valid ? "found" : "NOT found", gFanLimits.offset, gFanLimits.candidates);
        return true;   // nothing was sent: the firmware's own fan policy stays
    }
    (void)n48fan::build(gFanRequest, gZeroRpmProbe.samples[2].raw, gFanPayload);
    const auto start = probe_now_us();
    if (start > UINT64_MAX - n48zero::BudgetUs || !smu_704_current(dev)) return false;
    SmuFanGenericIO io(dev, epoch, gDriverTableBootAddress.offset, start + n48zero::BudgetUs);
    const bool ok = n48fan::apply(io, gFanGeneric, gZeroRpmProbe, gFanPayload);
    SMU_LOG("fan generic: state=%u reason=%u upload=%u reads=%u zero=%d curve=%d limits@%u temp %u..%u pwm %u..%u",
            unsigned(gFanGeneric.state), unsigned(gFanGeneric.reason), gFanGeneric.uploadAttempted, gFanGeneric.count,
            gFanRequest.zero, int(gFanRequest.curve), gFanLimits.offset, gFanLimits.tempMin, gFanLimits.tempMax, gFanLimits.pwmMin, gFanLimits.pwmMax);
    __atomic_store_n(&gFanGenericPublished, 1u, __ATOMIC_RELEASE);
    return ok;
}
void smu_fan_generic_describe(char *out, size_t cap) {
    if (!out || !cap) return;
    const auto *r = smu_fan_generic_record();
    char req[96];
    if (!gFanRequest.any()) snprintf(req, sizeof req, "no generic request");
    else if (gFanRequest.curve)
        snprintf(req, sizeof req, "zero %d, curve %u:%u %u:%u %u:%u %u:%u %u:%u", gFanRequest.zero, gFanRequest.temp[0], gFanRequest.pwm[0],
                 gFanRequest.temp[1], gFanRequest.pwm[1], gFanRequest.temp[2], gFanRequest.pwm[2], gFanRequest.temp[3], gFanRequest.pwm[3],
                 gFanRequest.temp[4], gFanRequest.pwm[4]);
    else snprintf(req, sizeof req, "zero %d, automatic curve", gFanRequest.zero);
    snprintf(out, cap, "%s; %s; board limits %s (temp %u..%u C, fan %u..%u %%)", req,
             !r ? "not attempted" : n48fan::confirmed(*r) ? "IN FORCE" : r->state == n48zero::State::Skipped ? "skipped" : "FAILED",
             gFanLimits.valid ? "found" : "not found",
             gFanLimits.tempMin, gFanLimits.tempMax, gFanLimits.pwmMin, gFanLimits.pwmMax);
    if (gFanReason) {
        const size_t used = strlen(out);
        if (used + 3 < cap) snprintf(out + used, cap - used, " (%s)", n48fan::reasonName(n48fan::Reason(gFanReason)));
    }
}
