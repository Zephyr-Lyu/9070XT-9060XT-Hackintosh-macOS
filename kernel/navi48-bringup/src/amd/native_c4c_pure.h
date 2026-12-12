//
//  native_c4c_pure.h - roadmap-4k160 0.0.823 (C4c-1): a VRAM request that cannot be granted SPILLS into system memory. Pure
//  (host-tested: c4c_spill_test.cpp). The kernel half is n1c_bo_create (native_s1c.cpp).
//
//  Until 0.0.822 an application whose VRAM request met a limit got NoMemory: with two heavy applications holding the group's
//  share (818: 1/2 of the pools) a third one could not create its first buffer. Linux never refuses there: amdgpu_bo_create gives
//  a user BO that asked for VRAM the GTT domain as well (allowed_domains == VRAM -> |= GTT; not for kernel BOs, not for
//  DISCARDABLE ones), and TTM builds it in system memory when VRAM has no room. This is that rule, for NEW buffers only (nothing
//  that exists is moved: that would be eviction, C4c-2).
//    - WHO: sessions that are not WindowServer, with the multi-session switch on. WindowServer keeps its hard ceiling (804): its
//      runaway must stop at a limit, not continue into system memory.
//    - WHEN: the VRAM placement failed for any of: the group's share, the session's own share, the applications' visible-pool
//      cap, both pools full. Never for the WindowServer ceiling.
//    - NOT for a request that must be physically contiguous VRAM (VRAM_CONTIGUOUS) or that is DISCARDABLE (Linux's rule).
//    - The system-memory path is the existing GTT one with its own limits unchanged (per BO, per session, all sessions): a spill
//      that does not fit there is refused exactly as a GTT request would be. The BO is reported as placed in GTT (CPU mappable,
//      zeroed), which the ABI always allowed (BoCreate out[2] / out[3]) and Mesa honours (ac_darwin_drm.c placed_domain / bits).
//
#ifndef NATIVE_C4C_PURE_H
#define NATIVE_C4C_PURE_H
#include <stdint.h>
#include "../Navi48NativeABI.h"

namespace n48native {
namespace c4c {

enum Why : uint32_t {
    kWhyNone = 0u,        // the VRAM placement succeeded
    kWhyWsCeiling = 1u,   // WindowServer's own ceiling (never spills)
    kWhyGroup = 2u,       // non-WindowServer sessions together are at their share
    kWhyOwnShare = 3u,    // this session is at its own share
    kWhyAppVis = 4u,      // the applications' cap on the CPU-visible pool
    kWhyPools = 5u,       // no room in the visible pool nor in the hi pool
    kWhyWsReserve = 6u,   // 0.1.165: the pools have room, but only what is kept free for WindowServer (native_reserve_pure.h)
    kWhyAppKeep = 7u      // 0.1.167: the pools have room, but only the part kept for the applications that hold little (rule 4)
};
constexpr const char *why_name(uint32_t w) {
    return w == kWhyGroup ? "the applications' VRAM share is used up" : w == kWhyOwnShare ? "the session's own VRAM share is used up" :
           w == kWhyAppVis ? "the applications' visible-VRAM cap" : w == kWhyPools ? "both VRAM pools are full" :
           w == kWhyWsCeiling ? "WindowServer's VRAM ceiling" : w == kWhyWsReserve ? "the VRAM kept free for WindowServer" :
           w == kWhyAppKeep ? "the VRAM kept for the applications that hold little" : "none";
}
constexpr uint64_t kNoSpillFlags = (uint64_t)N48N_GEM_VRAM_CONTIGUOUS | (uint64_t)N48N_GEM_DISCARDABLE;
// May this session's VRAM requests spill at all? (Known before the placement is tried: it decides whether a refusal is logged as
// a refusal or the spill line is written instead.)
constexpr bool can_spill(bool multi, bool isWs, uint64_t gemFlags) { return multi && !isWs && (gemFlags & kNoSpillFlags) == 0ull; }
// The decision after the VRAM placement failed with `why`.
// WindowServer spills too, but ONLY when the pools themselves are full (kWhyPools), never at its own ceiling. A card whose
// BAR0 is 256 MiB (RX 9060 XT tester, 28 Nov 2026: no Resizable BAR) has a 224 MiB CPU-visible pool; WindowServer filled it with two
// monitors ("both VRAM pools are full ... 241 MiB held, 80 KiB asked") and every further CPU-visible buffer was refused: garbage on
// the second monitor. Linux does the same (allowed_domains |= GTT). On a 1 GiB BAR the visible pool (968 MiB) was never full.
constexpr bool ws_spill_ok(bool multi, bool isWs, uint32_t why, uint64_t gemFlags) {
    return multi && isWs && why == (uint32_t)kWhyPools && (gemFlags & kNoSpillFlags) == 0ull;
}
constexpr bool spill_ok(bool multi, bool isWs, uint32_t why, uint64_t gemFlags) {
    return ws_spill_ok(multi, isWs, why, gemFlags) ||
           (can_spill(multi, isWs, gemFlags) && (why == (uint32_t)kWhyGroup || why == (uint32_t)kWhyOwnShare || why == (uint32_t)kWhyAppVis || why == (uint32_t)kWhyPools || why == (uint32_t)kWhyWsReserve || why == (uint32_t)kWhyAppKeep));
}
static_assert(spill_ok(true, false, kWhyGroup, 0) && spill_ok(true, false, kWhyOwnShare, N48N_GEM_NO_CPU_ACCESS) && spill_ok(true, false, kWhyAppVis, 0) &&
              spill_ok(true, false, kWhyPools, N48N_GEM_VRAM_CLEARED), "an application's refused VRAM request spills");
static_assert(spill_ok(true, true, kWhyPools, 0) && !spill_ok(true, true, kWhyWsCeiling, 0) && !spill_ok(true, false, kWhyWsCeiling, 0) && !spill_ok(false, true, kWhyPools, 0) &&
              !spill_ok(true, true, kWhyPools, N48N_GEM_VRAM_CONTIGUOUS) && !spill_ok(true, true, kWhyGroup, 0) &&
              !spill_ok(false, false, kWhyGroup, 0) && !spill_ok(true, false, kWhyNone, 0), "WindowServer only when the pools are full (0.1.75), never at its ceiling, never with the switch off, never without a refusal");
static_assert(spill_ok(true, false, kWhyWsReserve, 0) && spill_ok(true, false, kWhyWsReserve, N48N_GEM_NO_CPU_ACCESS) && !spill_ok(true, false, kWhyWsReserve, N48N_GEM_VRAM_CONTIGUOUS) &&
              !spill_ok(true, false, kWhyWsReserve, N48N_GEM_DISCARDABLE) && !spill_ok(true, true, kWhyWsReserve, 0) && !spill_ok(false, false, kWhyWsReserve, 0),
              "0.1.165: an application's request that would take what is kept for WindowServer continues in system memory; one that cannot is refused; WindowServer never meets this limit");
static_assert(spill_ok(true, false, kWhyAppKeep, 0) && !spill_ok(true, false, kWhyAppKeep, N48N_GEM_VRAM_CONTIGUOUS) && !spill_ok(true, true, kWhyAppKeep, 0) && !spill_ok(false, false, kWhyAppKeep, 0),
              "0.1.167: a request that would take the part kept for small holders continues in system memory, like the reserve's");
static_assert(!spill_ok(true, false, kWhyGroup, N48N_GEM_VRAM_CONTIGUOUS) && !spill_ok(true, false, kWhyPools, N48N_GEM_DISCARDABLE), "contiguous / discardable requests keep their refusal");

}  // namespace c4c
}  // namespace n48native
#endif
