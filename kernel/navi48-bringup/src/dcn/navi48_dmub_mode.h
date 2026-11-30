#pragma once
// roadmap-4k160 D4 (kext 0.0.780): which DMCUB firmware owns inbox1, and the ring each DP transport may adopt.
//   PreOs    the GOP/VBIOS-loaded firmware (dal_fw 0, uncached REGION4 inbox, VBIOS ring variables at +0x3114..).
//            Every pre-780 rule applies unchanged.
//   Replaced D2 handed the DAL image to the PSP (the PSP halted the pre-OS DMCUB) but D3 has not proven the DAL
//            firmware alive: NO DMUB user may run.
//   Dal      D3 started the DAL firmware (dal_fw, mailbox_rdy, hw_power_init_done) on the CW4-mapped inbox1 it
//            allocated, and QUERY_FEATURE_CAPS completed. Linux protocol: no VBIOS ring variables.
// Pure, host-testable. No I/O.
#include <stdint.h>
#include "dcn41_dmub.h"
namespace n48dmubmode {
enum Mode : uint32_t { PreOs = 0, Replaced = 1, Dal = 2 };
struct DalRing { uint64_t mc; uint32_t size; };
constexpr uint32_t DalRingSize = 8192u;      // DMUB_RB_SIZE (64 * 128), what D3 programs
constexpr uint32_t MinFreeBytes = 64u * 10u; // the pre-780 begin() margin
// The firmware-identity half of every ring rule (begin, readiness, return continuation).
inline bool firmware(uint32_t mode, const dcn41_dmub_state &st) {
  if (st.verdict != DCN41_DMUB_ALIVE_IDLE || (st.scratch0 & DCN41_DMUB_BOOT_FAMS_ENABLED)) return false;
  if (mode == PreOs) return !st.dal_fw && st.ring_map == DCN41_DMUB_MAP_REGION4;
  if (mode == Dal) return st.dal_fw && st.mailbox_rdy && (st.scratch0 & DCN41_DMUB_BOOT_HW_POWER_INIT_DONE) &&
                          st.ring_map == DCN41_DMUB_MAP_CW4;
  return false;
}
// DpTransport::begin and the selector-30 readiness check.
inline bool acceptBegin(uint32_t mode, const dcn41_dmub_state &st, const DalRing &dal) {
  // 832: the free-room margin is a pre-OS rule only; the DAL firmware's ring wraps (see n48dpringreturn::wraps).
  if (!firmware(mode, st) || st.ring_addr < st.fb_base_mc || st.inbox1_wptr >= st.inbox1_size || (st.inbox1_wptr & 63u) ||
      (mode != Dal && st.inbox1_size - st.inbox1_wptr <= MinFreeBytes)) return false;
  if (mode == PreOs)
    return st.ring_addr == (((uint64_t)st.region4_offset_high << 32) | st.region4_offset) &&
           st.inbox1_size >= 128 && st.inbox1_size <= 0x10000;
  // Dal: exactly the mailbox D3 allocated and programmed, nothing else.
  return dal.mc && dal.size == DalRingSize && st.ring_addr == dal.mc && st.inbox1_size == dal.size;
}
// Only the pre-OS firmware's send protocol keeps ring variables next to the ring.
inline bool vbiosRingVariables(uint32_t mode) { return mode == PreOs; }
}
