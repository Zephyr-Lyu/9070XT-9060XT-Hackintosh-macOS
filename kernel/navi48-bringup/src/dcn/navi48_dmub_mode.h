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
// 0.1.122: nearEnd = the caller is about to CARRY the pre-OS ring over its end (reserve() below), so the free-room margin is not asked.
inline bool acceptBegin(uint32_t mode, const dcn41_dmub_state &st, const DalRing &dal, bool nearEnd = false) {
  // 832: the free-room margin is a pre-OS rule only; the DAL firmware's ring wraps (see n48dpringreturn::wraps).
  if (!firmware(mode, st) || st.ring_addr < st.fb_base_mc || st.inbox1_wptr >= st.inbox1_size || (st.inbox1_wptr & 63u) ||
      (mode != Dal && !nearEnd && st.inbox1_size - st.inbox1_wptr <= MinFreeBytes)) return false;
  if (mode == PreOs)
    return st.ring_addr == (((uint64_t)st.region4_offset_high << 32) | st.region4_offset) &&
           st.inbox1_size >= 128 && st.inbox1_size <= 0x10000;
  // Dal: exactly the mailbox D3 allocated and programmed, nothing else.
  return dal.mc && dal.size == DalRingSize && st.ring_addr == dal.mc && st.inbox1_size == dal.size;
}
// 0.1.122 (RX 9060 XT report of 5 Dec 2026: the 25th HDMI resolution change of a boot left the display without a signal). The pre-OS
// ring is written forward only (8192 bytes = 128 commands a boot, the GOP used 19, an HDMI change costs 4), and the engine learned that the
// ring was at its end at its first firmware command, AFTER it had taken the stream down; the way back needs commands too. So a transaction
// now reserves its commands (plan + way back) BEFORE its first write:
//   Fits    there is room for them and the margin.
//   Carry   there is not: the write pointer is carried to 0 first, with harmless QUERY_FEATURE_CAPS commands up to the end of the ring.
//           dmub_rb (the header the firmware is built from) wraps both pointers at capacity; the DAL firmware proved it on the RX 9070 XT
//           (832). If the pre-OS firmware does not follow, nothing of the display was changed and the transaction is refused.
//   Refuse  the pointers are not sane, or the transaction is larger than the ring.
enum class Reserve : uint32_t { Fits = 0, Carry = 1, Refuse = 2 };
constexpr uint32_t kCarryMaxCmds = 40u;      // a carry starts at most this far from the end (bytes + margin of the largest transaction)
constexpr Reserve reserve(uint32_t mode, uint32_t capacity, uint32_t wptr, uint32_t bytes) {
  return (!capacity || (capacity & 63u) || wptr >= capacity || (wptr & 63u) || bytes + MinFreeBytes + 64u > capacity) ? Reserve::Refuse :
         mode == Dal ? Reserve::Fits : mode != PreOs ? Reserve::Refuse :
         capacity - wptr > bytes + MinFreeBytes ? Reserve::Fits :
         (capacity - wptr) / 64u <= kCarryMaxCmds ? Reserve::Carry : Reserve::Refuse;
}
constexpr uint32_t carry_cmds(uint32_t capacity, uint32_t wptr) { return (capacity - wptr) / 64u; }
static_assert(reserve(PreOs, 8192, 1408, 512) == Reserve::Fits && reserve(PreOs, 8192, 7040, 512) == Reserve::Carry && reserve(PreOs, 8192, 7552, 512) == Reserve::Carry &&
              reserve(PreOs, 8192, 7039 - 63, 512) == Reserve::Fits && reserve(PreOs, 8192, 8128, 512) == Reserve::Carry && reserve(PreOs, 8192, 8192, 512) == Reserve::Refuse &&
              reserve(PreOs, 8192, 65, 512) == Reserve::Refuse && reserve(Dal, 8192, 8128, 512) == Reserve::Fits && reserve(Replaced, 8192, 0, 512) == Reserve::Refuse &&
              reserve(PreOs, 8192, 0, 8192) == Reserve::Refuse && carry_cmds(8192, 7552) == 10 && carry_cmds(8192, 8128) == 1, "ring reserve");
// Only the pre-OS firmware's send protocol keeps ring variables next to the ring.
inline bool vbiosRingVariables(uint32_t mode) { return mode == PreOs; }
}
