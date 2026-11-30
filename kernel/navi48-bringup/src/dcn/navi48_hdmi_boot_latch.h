#pragma once
#include <stdint.h>
// Login-window HDMI rate trial: the main DP HUBP0 (DCHUBP_CNTL, abs 0x3AB4)
// sticky-underflow boot latch. Same policy the 726 user-space health165 helper
// applies (latch_policy.h main_boot_latch), now evaluated in the kernel before
// the trial's baseline measurement. Pure: no MMIO.
//   bit1 NO_OUTSTANDING_REQ and bits19:16 XRQ_NO_OUTSTANDING_REQ are live
//   request status, not faults (dcn_4_1_0_sh_mask.h HUBP0_DCHUBP_CNTL).
//   bit28 is the one sticky HUBP_UNDERFLOW_STATUS value seen on every boot
//   since 725 (driver logs: 0x100f0002 before the first clear).
// Every other bit (soft reset, blank, timeout, other underflow bits, a
// pending clear strobe, control fields) must be exactly zero.
namespace n48hdmilatch {
constexpr uint32_t kRequestStatus = 0x000f0002u;
constexpr uint32_t kKnownUnderflow = 0x10000000u;
enum class Verdict : uint32_t { Clean = 0, KnownLatch = 1, Refused = 2 };
constexpr Verdict classify(uint32_t hubp0) {
    return hubp0 == 0xffffffffu ? Verdict::Refused
         : (hubp0 & ~kRequestStatus) == 0u ? Verdict::Clean
         : (hubp0 & ~kRequestStatus) == kKnownUnderflow ? Verdict::KnownLatch
         : Verdict::Refused;
}
}
