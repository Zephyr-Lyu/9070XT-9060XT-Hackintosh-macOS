//
//  n48_userq_pure.h - roadmap-4k160 0.0.819 (C5 / K1): the proof experiment for MES user queues. Pure (host-tested: c5_userq_test.cpp).
//
//  Today every session's work goes through ONE kernel GFX queue (pipe 0 / queue 0, a "legacy" queue mapped with ADD_QUEUE
//  map_legacy_kq). The card has eight GFX queues on that pipe and we already hand the MES seven of them (gfx_hqd_mask 0xFE) and the
//  VMIDs 1..7 (vmid_mask_gfxhub 0xFE) at boot, unused. Linux (6.16+, amdgpu_userq / mes_userqueue.c) gives each process its own queue
//  there: the MES picks the hardware queue and the VMID, time-slices and prioritises them, and resets one queue alone.
//
//  K1 answers ONE question before anything is built on it: does the MES of this machine (0x93 = 147, exactly Linux's minimum, with
//  ME 3090 / PFP 3190 / MEC 3450, also exactly the minimums) accept a user GFX queue from this driver and run a job on it?
//
//  The experiment (root only, sessstat page kStatProbe, behind the boot-arg navi48-userq=1; without it nothing in the driver changes):
//    1. a private address space: a page-table root of its own with the ring, the read / write pointer pages, the firmware's shadow area
//       and work area mapped at fixed addresses; the MQD, the process / gang context pages and the fence page are kernel memory;
//    2. MES ADD_QUEUE as mes_userq_map + mes_v12_0_add_hw_queue build it (no map_legacy_kq, no pipe / queue: the MES chooses);
//    3. a job of two NOPs and PROTECTED_FENCE_SIGNAL (the packet every user-queue job ends with: it writes the ring's monotonic read
//       pointer to the kernel fence address named in the MQD and raises the end-of-pipe interrupt), the write pointer, the doorbell;
//    4. the fence page is polled for one second;
//    5. MES REMOVE_QUEUE (by doorbell + gang context, as mes_userq_unmap).
//  No session, no WindowServer path, no display register is touched.
//
#ifndef N48_USERQ_PURE_H
#define N48_USERQ_PURE_H
#include <stdint.h>

namespace n48userq {

constexpr uint64_t kStatProbe = 0x55515052ull;   // 'UQPR': the sessstat page that runs the experiment (root, accel 103)
constexpr uint64_t kPageBytes = 4096ull;

// ---- the kernel block (one physically contiguous allocation, bound into GART once per boot; page indices) ----
constexpr uint32_t kPgMqd = 0u, kPgProcCtx = 1u, kPgGangCtx = 2u, kPgFence = 3u, kPgWptr = 4u, kPgRptr = 5u;
constexpr uint32_t kPgRing = 6u, kRingPages = 16u;                      // 64 KiB = 16384 dwords (Mesa's AMDGPU_USERQ_RING_SIZE)
constexpr uint32_t kShadowBytes = 73728u, kCsaBytes = 484u, kFwAlign = 256u;   // gfx_v12_0.c MQD_SHADOW_BASE_SIZE / MQD_FWWORKAREA_SIZE / *_ALIGNMENT
constexpr uint32_t kShadowPages = kShadowBytes / 4096u;                 // 18
constexpr uint32_t kPgShadow = kPgRing + kRingPages;                    // 22
constexpr uint32_t kPgCsa = kPgShadow + kShadowPages;                   // 40
constexpr uint32_t kBlockPages = 44u;                                   // 41 used; 176 KiB
constexpr uint32_t kRingDwords = kRingPages * 1024u;
static_assert(kShadowBytes % 4096u == 0u && kPgCsa + 1u <= kBlockPages && kCsaBytes <= 4096u, "the block holds every object");
static_assert((kRingDwords & (kRingDwords - 1u)) == 0u, "the ring is a power of two");

// ---- the probe's address space (GPU virtual addresses; one 2 MiB leaf table covers them all: root + 3 table pages) ----
constexpr uint64_t kVaBase = 0x100000000ull;                            // 4 GiB
constexpr uint64_t kVaRing = kVaBase, kVaRptr = kVaBase + 0x10000ull, kVaWptr = kVaBase + 0x11000ull;
constexpr uint64_t kVaShadow = kVaBase + 0x20000ull, kVaCsa = kVaBase + 0x40000ull;
constexpr uint32_t kTablePages = 4u;                                    // root (PDB2), PDB1, PDB0, PTB
static_assert(kVaCsa + kPageBytes <= kVaBase + (2ull << 20), "every mapping sits under one leaf table");
static_assert((kVaRing & 0xFFull) == 0ull && (kVaShadow % kFwAlign) == 0ull && (kVaCsa % kFwAlign) == 0ull, "ring 256-byte aligned (hqd_base = va >> 8); firmware areas 256 aligned");

// ---- ADD_QUEUE values (mes_userqueue.c mes_userq_map) ----
constexpr uint64_t kProcessQuantum = 100000ull, kGangQuantum = 10000ull;   // 10 ms / 1 ms
constexpr uint32_t kPriorityNormal = 1u;                                   // AMD_PRIORITY_LEVEL_NORMAL
constexpr uint32_t kPasid = 0x7001u;                                       // the experiment's process id (no session uses PASIDs yet)
// The doorbell: a 64-bit doorbell in the GFX user-queue range of the upstream map (gfx_ring0 < index <= gfx_userqueue_end), as a DWORD index.
constexpr uint32_t doorbell_dw(uint32_t gfxRing0, uint32_t gfxUqEnd) { return gfxRing0 + 5u <= gfxUqEnd ? (gfxRing0 + 5u) << 1 : 0u; }
static_assert(doorbell_dw(0x8b, 0xff) == 0x120u && doorbell_dw(0xfe, 0xff) == 0u, "0x90 on this machine's map; refused when the range is too small");

// ---- the job ----
constexpr uint32_t p3(uint32_t op, uint32_t countMinus1) { return (3u << 30) | ((countMinus1 & 0x3FFFu) << 16) | ((op & 0xFFu) << 8); }
constexpr uint32_t kOpNop = 0x10u, kOpProtectedFenceSignal = 0xD0u;        // sid.h PKT3_NOP, PKT3_PROTECTED_FENCE_SIGNAL
constexpr uint32_t kJobDwords = 4u;
// Two one-dword NOPs (count 0x3FFF = a header-only NOP) and PROTECTED_FENCE_SIGNAL (header + one zero dword, as Mesa's amdgpu_cs.cpp writes it).
inline uint32_t job_build(uint32_t *dw) {
    dw[0] = p3(kOpNop, 0x3FFFu); dw[1] = p3(kOpNop, 0x3FFFu);
    dw[2] = p3(kOpProtectedFenceSignal, 0u); dw[3] = 0u;
    return kJobDwords;
}
// The fence value the firmware writes is the ring's monotonic read pointer after the packet = the write pointer of the job.
constexpr bool fence_done(uint64_t fence, uint64_t wptr) { return wptr != 0ull && fence >= wptr; }

// ---- the verdict ----
enum Result : uint32_t {
    kNotRun = 0u, kPass = 1u,
    kOffLatch = 2u,        // boot-arg navi48-userq is not 1
    kBusy = 3u,            // a probe is running, the budget of this boot is spent, or an earlier probe left its queue in the MES
    kNotReady = 4u,        // MES / CP not up, GPU HUNG, an MES timeout earlier this boot, no doorbell range, context geometry
    kNoMemory = 5u,
    kMapFailed = 6u,
    kAddRefused = 7u,      // ADD_QUEUE not acknowledged (the queue was never created)
    kNoFence = 8u,         // the queue was added but the job's fence did not arrive in time (the queue was then removed)
    kRemoveFailed = 9u,    // the job ran but REMOVE_QUEUE was not acknowledged (the queue stays in the MES: no further probe this boot)
    kNoFenceAndStuck = 10u // no fence AND the removal failed
};
constexpr uint32_t verdict(bool added, bool fence, bool removed) {
    return !added ? (uint32_t)kAddRefused : fence ? (removed ? (uint32_t)kPass : (uint32_t)kRemoveFailed) : (removed ? (uint32_t)kNoFence : (uint32_t)kNoFenceAndStuck);
}
// A queue the MES may still hold (added, removal not acknowledged) poisons the experiment for the boot: its memory is never reused.
constexpr bool leaves_queue(bool added, bool removed) { return added && !removed; }
constexpr uint32_t kMaxProbesPerBoot = 8u;
constexpr bool may_run(bool latchOn, bool running, uint32_t done, bool stuck) { return latchOn && !running && done < kMaxProbesPerBoot && !stuck; }
constexpr uint64_t kFenceWaitNs = 1000000000ull;

// ---- v12_gfx_mqd dword indices (Linux include/v12_structs.h, read 2026-11-10): the fields the user-queue MQD fills ----
namespace mqd {
constexpr uint32_t shadow_base_lo = 0u, shadow_base_hi = 1u, fw_work_area_base_lo = 4u, fw_work_area_base_hi = 5u;
constexpr uint32_t cp_mqd_base_addr = 128u, cp_gfx_hqd_active = 130u, cp_gfx_hqd_vmid = 131u, cp_gfx_hqd_queue_priority = 134u, cp_gfx_hqd_quantum = 135u;
constexpr uint32_t cp_gfx_hqd_base = 136u, cp_gfx_hqd_rptr = 138u, cp_gfx_hqd_rptr_addr = 139u, cp_rb_wptr_poll_addr_lo = 141u, cp_rb_doorbell_control = 143u;
constexpr uint32_t cp_gfx_hqd_cntl = 145u, cp_gfx_hqd_wptr = 149u, cp_gfx_mqd_control = 162u, fence_address_lo = 510u, fence_address_hi = 511u, kDwords = 512u;
}
constexpr uint32_t kHqdCntlRbNonPriv = 1u << 15;   // CP_GFX_HQD_CNTL.RB_NON_PRIV: set for a queue that is not a kernel queue

}  // namespace n48userq
#endif
