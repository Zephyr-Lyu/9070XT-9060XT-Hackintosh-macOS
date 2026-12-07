#pragma once
#include <stdint.h>
#include <stddef.h>
// Variable refresh (DisplayPort Adaptive-Sync) on the main DisplayPort monitor (kernel 0.1.148 / RDNA4FB 0.0.58). RDNA4FB owns the
// answer (macOS selected one of its Variable modes, and the range from the monitor's EDID); the bring-up kext owns the hardware
// (OTG0 V total range + DPCD 0x107 MSA ignore, navi48_vrr.inc) and turns it on from its VRR tick only while the link is live at
// the mode's rate and nothing moves the link. Private kernel call, read only, like N48_DP_HDR_FUNCTION. The same file is copied into
// RDNA4FB's source. A kext without the function answers "unsupported": variable refresh stays off.
// 0.1.149 / RDNA4FB 0.0.59 (version 2): any main monitor, not only the qualified one: modeMilliHz = the selected fixed mode's exact rate
// (a foreign monitor's rows are not whole hertz) and rateId = its row id in the foreign-monitor list (0 = the qualified monitor's modes).
// The kernel takes version 1 (RDNA4FB 0.0.58) as before: modeMilliHz = modeHz * 1000, rateId 0.
#define N48_DP_VRR_FUNCTION "Navi48MainVrrV1"
namespace n48dpvrr {
struct State {
 uint32_t version = 2, size = sizeof(State);
 uint32_t wanted = 0;      // 1 = macOS selected a Variable mode
 uint32_t minHz = 0;       // the EDID's lowest vertical rate (the range's bottom)
 uint32_t modeHz = 0;      // the selected mode's fixed rate, rounded (the range's top)
 uint32_t changes = 0;     // a new number = a new selection
 uint64_t changedAtNs = 0;
 uint32_t modeMilliHz = 0; // version 2: the exact rate
 uint32_t rateId = 0;      // version 2: the foreign-monitor row id (n48mainrates), 0 = the qualified monitor
};
static_assert(sizeof(State) == 40, "private VRR ABI");
constexpr uint32_t kV1Size = 32u;
inline bool valid(const State &s) {
 const bool v1 = s.version == 1 && s.size == kV1Size, v2 = s.version == 2 && s.size == sizeof(State);
 if (!(v1 || v2) || s.wanted > 1) return false;
 if (!s.wanted) return true;
 const uint32_t mhz = v2 ? s.modeMilliHz : s.modeHz * 1000u;
 return s.minHz >= 24u && s.minHz <= 200u && mhz >= 24000u && mhz <= 500000u && s.minHz * 1000u < mhz && (v2 || s.rateId == 0u);
}
inline uint32_t milli(const State &s) { return s.version >= 2 ? s.modeMilliHz : s.modeHz * 1000u; }
}
