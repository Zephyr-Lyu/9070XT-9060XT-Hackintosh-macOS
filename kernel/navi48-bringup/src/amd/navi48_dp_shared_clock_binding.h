#pragma once
#include "navi48_dp_shared_clock.hpp"

namespace amdgpu {
struct DeviceContext;
// Internal kernel binding only. All callbacks/ctx must outlive the retained
// transaction, including faults and the explicit return. No user ABI accepts
// these pointers, masks, epoch or physical segment base.
struct DpSharedClockBinding {
    void *ctx = nullptr;
    n48shared::Lease lease{};
    n48shared::Plan plan{};
    uint32_t dcnSegment1 = 0;
    bool (*quiescedOwned)(void *, const n48shared::Lease &) = nullptr;
    bool (*measured60_165)(void *, const n48shared::Lease &, uint64_t) = nullptr;
    void (*retainFault)(void *, n48shared::Fault) = nullptr;
    bool (*preparation60_165)(void *, const n48shared::Lease &, uint64_t) = nullptr;
};
// Dormant candidate entry points. Existing thermal/send allowlists remain
// closed; these are NOT usable mode setters and have no caller/selector.
bool dal_dp_shared_clock_prepare(DeviceContext &, const DpSharedClockBinding &,
    n48shared::Report *, uint64_t deadlineUs);
bool dal_dp_shared_clock_rearm(DeviceContext &, uint32_t token, n48shared::Report *out);
bool dal_dp_shared_clock_s3_rebase(DeviceContext &, uint32_t token, char *note, size_t cap, uint32_t dcnSegment1 = 0);
void dal_dp_shared_clock_last_text(char *t, size_t cap);
uint32_t dal_dp_s3_rest_floors(DeviceContext &, char *note, size_t cap);
uint32_t dal_dp_s3_external_floors(DeviceContext &, uint32_t token, uint64_t deadlineUs, char *note, size_t cap);
bool dal_dp_shared_clock_boot_rebase_external(DeviceContext &, uint32_t dcnSegment1, char *note, size_t cap);   // stage 6: a foreign owner's raised floors are the rest clocks
bool dal_dp_shared_clock_external_floor();
bool dal_dp_shared_clock_rest_ok(uint32_t khz);   // a rest clock of this boot (600000 / 620689, or the external floors)
bool dal_dp_shared_clock_boot_rebase(DeviceContext &, uint32_t dcnSegment1, char *note, size_t cap);   // role swap: the first raise starts from PMFW's rest values
uint32_t dal_dp_shared_clock_round_precheck(DeviceContext &, uint32_t token, char *note, size_t cap);
uint32_t dal_dp_shared_clock_base_khz(unsigned which);   // 827: 0 DISP, 1 DPP (log only)   // roadmap-4k160 827: Restored -> Fresh for another round
bool dal_dp_shared_clock_return60(DeviceContext &, uint32_t token,
    n48shared::Report *, uint64_t deadlineUs);
bool dal_dp_shared_clock_cancel_prepare(DeviceContext &, uint32_t token,
    n48shared::Report *, uint64_t deadlineUs);
// roadmap-4k160 880: one 720 MHz DISPCLK (6) / DPPCLK (7) hard minimum beside a FOREIGN main display (amd/n48_foreign_clock_pure.h)
bool dal_foreign_clock_floor(DeviceContext &, uint32_t token, uint64_t epoch, uint32_t clock, uint64_t deadlineUs, uint32_t *raw, uint32_t *messages, bool *attempted);
}
