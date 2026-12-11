// Host unit tests for VCN soft-recovery and wired-surface retirement rules (amd/vcn_service_pure.h).
#include <cstdio>
#include <cstdint>
#include "vcn_service_pure.h"

using namespace n48vcn48;

static int checks = 0, failed = 0;
static void expect(bool ok, const char *what) {
    ++checks;
    if (!ok) {
        ++failed;
        std::printf("FAIL: %s\n", what);
    }
}

int main() {
    // 1. Soft recovery is allowed only on a proven ring stop within the per-boot cap.
    expect(can_soft_recover(true, false, false, false, 0u), "proven stop allows first recovery");
    expect(can_soft_recover(true, false, false, false, kMaxSoftRecoveries - 1u), "allows recovery up to cap - 1");
    expect(!can_soft_recover(true, false, false, false, kMaxSoftRecoveries), "refuses recovery at cap");
    expect(!can_soft_recover(false, false, false, false, 0u), "unproven stop quarantines");
    expect(!can_soft_recover(true, true, false, false, 0u), "already uncertain stays quarantined");
    expect(!can_soft_recover(true, false, true, false, 0u), "vcn50 fault refuses soft recovery");
    expect(!can_soft_recover(true, false, false, true, 0u), "poisoned PSP refuses soft recovery");

    // 2. Surface recovery after a failed decode requires a proven stop, intact slot window, and no vcn50 fault.
    expect(surf_recoverable_after_stop(true, false, false), "proven stop with intact window clears unsafe");
    expect(!surf_recoverable_after_stop(false, false, false), "unproven stop keeps pages wired");
    expect(!surf_recoverable_after_stop(true, true, false), "broken slot window keeps pages wired");
    expect(!surf_recoverable_after_stop(true, false, true), "vcn50 fault keeps pages wired");

    // 3. Cached surface GART retirement retries up to 6 times while powered, then defers to power-down.
    expect(surf_retire_step(0u, true) == SurfRetireStep::Skip, "tries=0 skips");
    expect(surf_retire_step(0u, false) == SurfRetireStep::Skip, "tries=0 powered-down skips");
    for (uint32_t t = 1u; t <= kSurfRetireMaxActiveTries; ++t) {
        expect(surf_retire_step(t, true) == SurfRetireStep::UnmapNow, "active tries attempt unmap while powered");
        expect(surf_needs_wake(t), "active tries request wake");
    }
    for (uint32_t t = 1u; t < kSurfRetireMaxActiveTries; ++t) {
        expect(surf_retire_on_fail(t, true) == SurfRetireFail::Retry, "tries 1..5 retry on flush miss");
    }
    expect(surf_retire_on_fail(kSurfRetireMaxActiveTries, true) == SurfRetireFail::DeferPowerDown,
           "try 6 while powered defers to power-down instead of condemning");
    expect(surf_retire_step(kSurfRetireDeferPowerDown, true) == SurfRetireStep::Skip,
           "deferred entry skips MMHUB flush while VCN stays powered");
    expect(!surf_needs_wake(kSurfRetireDeferPowerDown), "deferred entry stops spinning timer wakes");
    expect(surf_retire_step(kSurfRetireDeferPowerDown, false) == SurfRetireStep::UnmapNow,
           "deferred entry unmaps immediately once VCN powers down");
    expect(surf_retire_on_fail(kSurfRetireDeferPowerDown, false) == SurfRetireFail::Condemn,
           "unmap failure while powered down falls back to safe condemnation");
    expect(surf_retire_on_fail(1u, false) == SurfRetireFail::Condemn,
           "unmap failure on try 1 while powered down falls back to safe condemnation");

    std::printf("vcn_recover_test: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
