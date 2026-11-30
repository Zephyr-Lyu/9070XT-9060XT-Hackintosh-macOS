//
//  n48_vmfault_pure.h - roadmap-4k160 0.0.817 (C3d): GPU page faults read from the interrupt ring and charged to their session.
//
//  With interrupts on (816 + apps3) the IH ring carries the UTCL2 / VMC fault entries. 0.0.816 only logged them raw (first 128
//  lines: "irq: src0 fault client ..."), and the sessions report had nothing but the latched GCVM_L2 status word (read only, never
//  cleared: a CHANGE was all it could tell, without the VMID's owner). Now every fault entry is decoded as Linux gmc_v12_0
//  process_interrupt does - the faulting VMID, the page address (src_data[0] << 12 | (src_data[1] & 0xf) << 44), write / retry -
//  and charged to the session that holds that VMID (VMIDs 8..15 = slots 0..7): a per-session count in the sessions report
//  (slot page o[12], unused until now) and a bounded log line naming the slot, the session, WindowServer or application.
//  Faults of other VMIDs (0 = the kernel's own engines) are counted as such. Nothing is reset or poisoned for a fault (yet).
//  Pure: tests/c3d_vmfault_test.cpp drives it.
//
#pragma once
#include <stdint.h>

namespace n48vmf {

constexpr uint8_t kClientGfx = 0x0A, kClientVmc = 0x12, kClientUtcl2 = 0x1B;   // SOC21_IH_CLIENTID_GFX / _VMC, SOC15 UTCL2
// gmc_v12_0_sw_init: amdgpu_irq_add_id(SOC21_IH_CLIENTID_VMC, VMC_1_0__SRCID__VM_FAULT = 0) and (SOC21_IH_CLIENTID_GFX, UTCL2_1_0__SRCID__FAULT = 0)
constexpr bool is_fault(uint8_t client, uint8_t src) { return src == 0u && (client == kClientGfx || client == kClientVmc || client == kClientUtcl2); }
constexpr uint64_t page_addr(uint32_t d0, uint32_t d1) { return ((uint64_t)d0 << 12) | ((uint64_t)(d1 & 0xFu) << 44); }
constexpr bool is_write(uint32_t d1) { return (d1 & 0x20u) != 0u; }
constexpr bool is_retry(uint32_t d1) { return (d1 & 0x80u) != 0u; }
constexpr uint32_t kFirstSessionVmid = 8u;
// The session slot of a VMID, or -1 (the kernel's VMID 0, MES' 1..7, anything beyond the slots).
constexpr int slot_of_vmid(uint32_t vmid, uint32_t maxSessions) {
    return (vmid >= kFirstSessionVmid && vmid < kFirstSessionVmid + maxSessions) ? (int)(vmid - kFirstSessionVmid) : -1;
}
// Log the first 64 fault lines of a boot, then every 1024th.
constexpr bool log_now(uint64_t nth) { return nth <= 64u || (nth & 1023u) == 0u; }

} // namespace n48vmf
