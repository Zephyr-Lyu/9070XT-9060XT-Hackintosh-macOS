//
//  n48_userq_sess_pure.h - roadmap-4k160 0.0.820 (C5 / K2): an application session on its OWN MES user queue. Pure (host-tested:
//  c5_userq_sess_test.cpp). The kernel half is native_userq_sess.inc.
//
//  K1 proved that this machine's MES accepts a user GFX queue and runs a job on it. K2 puts a real session there:
//    - WHO: boot-arg navi48-userq. 1 = only the K1 probe; 2 = application sessions whose executable is named "mtl"; 3 = every
//      application session. WindowServer and root tools always stay on the kernel ring. Absent / anything else = nothing changes.
//    - WHEN: at the session's first Submit. If the queue cannot be made the session simply stays on the kernel ring.
//    - THE JOB (what Mesa's amdgpu winsys writes into a user queue, written here by the kernel): for every IB an INDIRECT_BUFFER whose
//      size dword carries inherit_vmid (bit 22: the IB runs in the VMID the MES gave the queue) instead of a VMID field, then
//      PROTECTED_FENCE_SIGNAL. No CONTEXT_CONTROL (the firmware saves / restores state in the queue's shadow area). The user fence of
//      a Submit is NOT written for such a session: RADV never reads it (it waits through WaitSeq), and a GPU write to it would need
//      the page in the session's address space.
//    - THE SEQNO is the session's own: the queue's write pointer after the job (monotonic). PROTECTED_FENCE_SIGNAL writes exactly
//      that value to the kernel fence page named in the MQD, which the application cannot write: BoFree's and the close's "this
//      session's work is over" rest on it. Mesa only ever waits for seqnos its own connection got back from Submit.
//    - A STALL (the queue's fence does not move for kHangNs while work is pending) poisons that session and takes its queue out of
//      the MES (RESET reset_queue_only + REMOVE_QUEUE). The kernel ring, its hang clock and every other session are not involved.
//
#ifndef N48_USERQ_SESS_PURE_H
#define N48_USERQ_SESS_PURE_H
#include <stdint.h>
#include "n48_userq_pure.h"

namespace n48uqs {

// ---- the boot-arg ----
enum Mode : uint32_t { kModeOff = 0u, kModeProbe = 1u, kModeMtl = 2u, kModeAllApps = 3u };
constexpr uint32_t mode_of(bool present, uint32_t v) { return present && v >= 1u && v <= 3u ? v : (uint32_t)kModeOff; }
constexpr bool probe_on(uint32_t mode) { return mode >= (uint32_t)kModeProbe; }
constexpr bool sessions_on(uint32_t mode) { return mode >= (uint32_t)kModeMtl; }
// 905: the making of a queue is paced. 13 Nov 2026: without a pause between the TLB flushes, ADD_QUEUE and the session's first doorbell
// the core stayed busy for the rest of the boot (CP_CPF_STATUS 0x80000000 between frames: 105 W instead of 61..78 W at the desktop) in 6
// creations of 7; with ~10 ms at each of the four points (904's diagnostic windows) in 0 of 2. Linux has such gaps by construction:
// the queue ioctl returns to user space before the first submission.
constexpr uint32_t kSettleMs = 10u, kSettlePoints = 4u;
constexpr uint32_t kDiagQueues = 0u;      // 904's diagnostic windows and dumps: for the first N queues of a boot (0 = off)

// ---- a session's queue state ----
enum State : uint32_t {
    kNone = 0u,       // on the kernel ring (not decided yet, or not eligible)
    kActive = 1u,     // on its own queue
    kFallback = 2u,   // the queue could not be made: on the kernel ring for good
    kRemoved = 3u,    // the queue was reset and removed after a stall (acknowledged): its work no longer runs
    kStuck = 4u,      // the MES did not acknowledge the removal: the queue's memory is never reused, the slot is DEAD
    kParked = 5u      // The queue was taken out of the MES while it was IDLE, to give its place to another session; the
                      // session is healthy, its seqnos stay its own, and its next Submit makes the queue again
};
constexpr bool had_queue(uint32_t st) { return st == (uint32_t)kActive || st == (uint32_t)kRemoved || st == (uint32_t)kStuck || st == (uint32_t)kParked; }
// The session's seqnos are its queue's (WaitSeq, QueryInfo): while the queue is in the MES and while it is parked.
constexpr bool queue_space(uint32_t st) { return st == (uint32_t)kActive || st == (uint32_t)kParked; }
// Eligible at the first Submit: an allow-listed application (never WindowServer, never a root tool), nothing sent on the kernel ring yet.
constexpr bool eligible(uint32_t mode, bool ws, bool app, bool nameIsMtl, bool usedKernelRing, bool poisoned) {
    return !ws && app && !usedKernelRing && !poisoned && (mode == (uint32_t)kModeAllApps || (mode == (uint32_t)kModeMtl && nameIsMtl));
}

// ---- the reserved address range in the session's own address space ----
// Mesa's VA manager starts at 0x200000 (amdgpu_devices.c virtual_address_offset); the kernel admits user mappings from 0x10000. The
// megabyte below 0x200000 is therefore never asked for: the queue's ring, pointer pages and firmware areas live there.
constexpr uint64_t kVaLo = 0x100000ull, kVaHi = 0x200000ull;
constexpr uint64_t kVaRing = kVaLo, kVaRptr = kVaLo + 0x10000ull, kVaWptr = kVaLo + 0x11000ull, kVaShadow = kVaLo + 0x20000ull, kVaCsa = kVaLo + 0x40000ull;
static_assert(kVaCsa + 4096ull <= kVaHi && (kVaRing & 0xFFull) == 0ull && (kVaShadow % n48userq::kFwAlign) == 0ull && (kVaCsa % n48userq::kFwAlign) == 0ull, "layout");
static_assert(kVaShadow >= kVaWptr + 4096ull && kVaCsa >= kVaShadow + n48userq::kShadowBytes && kVaRptr >= kVaRing + (uint64_t)n48userq::kRingPages * 4096ull, "no overlap");
constexpr bool va_reserved(uint64_t va, uint64_t size) { return size != 0ull && va < kVaHi && va + size > kVaLo; }
// A user mapping into the range is refused for every session that could get a queue (so the range is free when the queue is made).
constexpr bool map_refused(uint32_t mode, bool ws, uint64_t va, uint64_t size) { return sessions_on(mode) && !ws && va_reserved(va, size); }

// ---- identity ----
// One 64-bit doorbell per slot in the GFX user-queue range (gfx_ring0 < index <= gfx_userqueue_end), as a DWORD index. Slot 0 is
// WindowServer's (never a queue): its index (gfx_ring0 + 5) is the K1 probe's.
// Slots 1..kLastQueueSlot (the extended slots 8.. included; native_g2_pure.h asserts kLastQueueSlot == kMaxSessions - 1).
constexpr uint32_t kLastQueueSlot = 63u;   // (was 23) gfx_ring0 0x8b + 5 + 63 = 0xcf, inside the user-queue range up to 0xff
constexpr uint32_t doorbell_dw(uint32_t gfxRing0, uint32_t gfxUqEnd, uint32_t slot) {
    return slot >= 1u && slot <= kLastQueueSlot && gfxRing0 + 5u + slot <= gfxUqEnd ? (gfxRing0 + 5u + slot) << 1 : 0u;
}
static_assert(doorbell_dw(0x8b, 0xff, 1) == 0x122u && doorbell_dw(0x8b, 0xff, 7) == 0x12eu && doorbell_dw(0x8b, 0xff, 0) == 0u, "per-slot doorbells (as before 944 for slots 1..7)");
static_assert(doorbell_dw(0x8b, 0xff, 8) == 0x130u && doorbell_dw(0x8b, 0xff, 23) == 0x14eu && doorbell_dw(0x8b, 0xff, 63) == 0x19eu && doorbell_dw(0x8b, 0xff, 64) == 0u && doorbell_dw(0x8b, 0x98, 14) == 0u, "extended slots' doorbells stay inside the user-queue range");
// ---- 0.0.945: the queue budget, and the "wide" experiment ---------------------------------------------------------------------------
// Card, 16 Nov 2026: with more than 7 application queues in the MES (it owns 7 GFX hardware queues and VMIDs 1..7) GPU page
// faults "VMID 0, page 0, write" appeared, one queue's second job never ran and the MES did not answer the RESET for it. Up to 7
// queues have run for days. So the number of queues in the MES is BUDGETED:
//   - a static-slot session over the budget stays on the kernel ring (it has a VMID of its own);
//   - an extended-slot session RESERVES its place at the open (refused without one) and makes the queue at its first Submit, so the
//     probe opens every Metal process does cost no ADD_QUEUE / REMOVE_QUEUE;
//   - a place whose queue the MES did not confirm as removed is never given back.
// WIDE (NVRAM navi48-uqwide, an experiment): every queue gets a doorbell in a page of its own, 8 KiB apart (what Linux does: one
// doorbell page per user queue; CP_UNMAPPED_DOORBELL.PROC_LSB = 0xd groups doorbells by 8 KiB), instead of neighbours in the kernel's
// doorbell page, and the budget is lifted to every slot: the test of whether the shared page is what breaks the 8th queue.
constexpr uint32_t kQueueBudget = 7u;
constexpr uint32_t kWideBudget = 23u;   // The wide experiment keeps its tested budget (it was every slot = 23 before the slots went to 64)
constexpr uint32_t queue_budget(bool wide) { return wide ? kWideBudget : kQueueBudget; }
// One compare-and-swap step of a reservation: the new count, or 0 when the budget is used up.
constexpr uint32_t budget_take(uint32_t used, uint32_t budget) { return used < budget ? used + 1u : 0u; }
constexpr uint32_t budget_give(uint32_t used) { return used != 0u ? used - 1u : 0u; }
// A place goes back at the close unless the MES may still hold the queue (removal not confirmed, or an ADD_QUEUE that timed out).
constexpr bool budget_returns(uint32_t st, bool blockStuck) { return st != (uint32_t)kStuck && !blockStuck; }
constexpr uint32_t kWideStepDw = 0x800u, kWideIndexDw = 8u;   // 8 KiB per queue; the 64-bit doorbell number 4 of its page (Mesa's AMDGPU_USERQ_DOORBELL_INDEX)
constexpr uint32_t doorbell_dw_wide(uint32_t slot) { return slot >= 1u && slot <= kLastQueueSlot ? kWideStepDw * (slot + 1u) + kWideIndexDw : 0u; }
constexpr uint32_t doorbell_dw_for(bool wide, uint32_t gfxRing0, uint32_t gfxUqEnd, uint32_t slot) { return wide ? doorbell_dw_wide(slot) : doorbell_dw(gfxRing0, gfxUqEnd, slot); }
static_assert(doorbell_dw_wide(1) == 0x1008u && doorbell_dw_wide(23) == 0xC008u && doorbell_dw_wide(0) == 0u && doorbell_dw_wide(64) == 0u, "wide doorbells");
static_assert((doorbell_dw_wide(1) * 4u) >> 13 == 2u && (doorbell_dw_wide(23) * 4u) >> 13 == 24u && doorbell_dw_wide(63) * 4u + 8u <= 0x200000u, "one 8 KiB group per queue, inside 2 MiB of doorbells");
static_assert(budget_take(6, 7) == 7u && budget_take(7, 7) == 0u && budget_give(1) == 0u && budget_give(0) == 0u && queue_budget(false) == 7u && queue_budget(true) == 23u, "budget");
static_assert(doorbell_dw(0x8b, 0xff, 1) != n48userq::doorbell_dw(0x8b, 0xff), "never the probe's doorbell");
constexpr uint32_t pasid_of(uint32_t sessionId) { return 0x100u + (sessionId % 0xFE00u); }   // 0x100..0xFEFF: never 0, never the probe's 0x7001 for small ids
// ---- the job ----
constexpr uint32_t kOpIndirectBuffer = 0x3Fu;
constexpr uint32_t kIbInheritVmid = 1u << 22;     // gfx12 INDIRECT_BUFFER word 4: ib_size [19:0], chain 20, pre_ena 21, inherit_vmid 22
constexpr uint32_t kIbSizeMask = 0xFFFFFu;
constexpr uint32_t kMaxIbs = 64u;                 // N48N_MAX_IBS
constexpr uint32_t job_dwords(uint32_t nIbs) { return 4u * nIbs + 2u; }
constexpr uint32_t kJobMaxDwords = 4u * kMaxIbs + 2u;
// Returns the dword count, or 0 (nothing usable): n out of range, a too small buffer, an IB longer than the size field, an unaligned IB.
constexpr uint32_t kIbPreEna = 1u << 21;         // pre_ena (NVRAM navi48-wsprio bit 1)
inline uint32_t job_build(uint32_t *o, uint32_t cap, const uint64_t *ibVa, const uint32_t *ibBytes, uint32_t n, bool preempt = false) {
    if (n < 1u || n > kMaxIbs || cap < job_dwords(n)) return 0u;
    uint32_t k = 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t dw = ibBytes[i] / 4u;
        if (dw == 0u || dw > kIbSizeMask || (ibBytes[i] & 3u) != 0u || (ibVa[i] & 3ull) != 0ull) return 0u;
        o[k++] = n48userq::p3(kOpIndirectBuffer, 2u);
        o[k++] = (uint32_t)(ibVa[i] & 0xFFFFFFFFu);
        o[k++] = (uint32_t)(ibVa[i] >> 32);
        o[k++] = dw | kIbInheritVmid | (preempt ? kIbPreEna : 0u);
    }
    o[k++] = n48userq::p3(n48userq::kOpProtectedFenceSignal, 0u);
    o[k++] = 0u;
    return k;
}

// ---- the queue's ring and seqno ----
constexpr uint32_t kRingSlack = 16u;
// `fence` = the monotonic read pointer the firmware wrote at the last finished job; everything from there to `wc` may still be unread.
constexpr bool ring_room(uint64_t wc, uint64_t fence, uint32_t need, uint32_t ringDw) {
    return wc >= fence && wc - fence <= (uint64_t)ringDw && (uint64_t)ringDw - (wc - fence) >= (uint64_t)need + kRingSlack;
}
constexpr uint32_t ring_idx(uint64_t wc, uint32_t ringDw) { return (uint32_t)(wc & (uint64_t)(ringDw - 1u)); }
// The seqno of a job = the write counter after it. Retired = the fence page, never above what was emitted (a corrupt page must not
// retire work that was never queued).
constexpr uint64_t retired(uint64_t fence, uint64_t emitted) { return fence > emitted ? emitted : fence; }
constexpr bool idle(uint64_t retiredNow, uint64_t emitted) { return retiredNow >= emitted; }
constexpr bool stalled(uint64_t retiredNow, uint64_t emitted, uint64_t nowNs, uint64_t progressNs, uint64_t hangNs) {
    return retiredNow < emitted && nowNs >= progressNs && nowNs - progressNs >= hangNs;
}
// WaitSeq's target: 0 -> idle at once; LAST (all ones) -> this session's last seqno; a seqno never handed out -> refused.
constexpr uint64_t kSeqLast = ~0ull;
constexpr bool wait_target_ok(uint64_t target, uint64_t emitted) { return target == kSeqLast || target <= emitted; }
constexpr uint64_t wait_target(uint64_t target, uint64_t emitted) { return target == kSeqLast ? emitted : target; }

// ---- 0.0.822 (C5 / K3): who holds the pipe? --------------------------------------------------------------------------------------
// K3 (c5/SONUC-K3.md): one GFX pipe runs ONE queue at a time and an endless shader cannot be preempted, so a hung job on a user
// queue stops the kernel ring and every other user queue too.
//   0.0.820 (2026-11-10 19:06) reset the hung queue correctly (RESET reset_queue_only + REMOVE_QUEUE, acknowledged in ~300 us, the
//   pipe ran on at once), but in the same instant the kernel ring's hang clock blamed WindowServer and latched HUNG.
//   0.0.821 (2026-11-11 02:10) asked the MES which queue was hung (RESET hang_detect_only): this firmware (0x93) did NOT answer with
//   the pipe hung, the timeout made the MES count as unresponsive, and the reset that works was never sent. That query is gone:
//   NOTHING is asked of the MES here. Only the two commands that were seen working are used.
// Before anyone is blamed for a pipe that does not move:
//   1. among the user queues with unfinished work the one that has gone LONGEST without progress is stalled (poison + reset + remove):
//      a hung job's queue has not progressed since it became busy, a queue waiting behind it progressed until the pipe stopped
//      (02:10: this rule picked the right queue);
//   2. then every clock is restarted (the kernel ring's and the other queues') and nobody else is blamed for kGraceNs;
//   3. with no user queue pending the pipe is the kernel ring's own business (its rule is unchanged).
// The same look is taken when a queue session's own clock runs out (kStallNs) and when the kernel ring's does (2 s): whoever comes
// first resets the holder, the other finds the reset "recent" and stands down. One queue per look.
constexpr uint64_t kStallNs = 1500000000ull, kGraceNs = 1000000000ull;   // 1.5 s: below the kernel ring's 2 s, above the ~0.7 s jobs seen in real applications
// A queue that made no progress at all for kHardStallNs although the pipe was looked at is stalled by itself: its waits must end even
// when its work blocks nobody else.
constexpr uint64_t kHardStallNs = 5000000000ull;
constexpr bool hard_stalled(uint64_t nowNs, uint64_t progressNs) { return nowNs >= progressNs && nowNs - progressNs >= kHardStallNs; }
// The stall check of one queue: since its last real progress AND since the last look at the pipe on its behalf.
constexpr uint64_t check_from(uint64_t progressNs, uint64_t checkNs) { return progressNs > checkNs ? progressNs : checkNs; }
// The decision of one look at the pipe.
enum Unblock : uint32_t {
    kUbNothing = 0u,   // no user queue has unfinished work (or the experiment is off): the pipe is the kernel ring's own business
    kUbRecent = 1u,    // a user queue was reset less than kGraceNs ago: give the pipe that time, blame nobody
    kUbOldest = 3u     // the user queue that has gone longest without progress is stalled
};
constexpr uint32_t unblock_decide(bool anyPending, bool recent) {
    return !anyPending ? (uint32_t)kUbNothing : recent ? (uint32_t)kUbRecent : (uint32_t)kUbOldest;
}
// The kernel ring's stall handler blames nobody (and its clock was restarted) when a user queue was reset just now or a moment ago.
constexpr bool kernel_stands_down(uint32_t ub) { return ub == (uint32_t)kUbRecent || ub == (uint32_t)kUbOldest; }
// The longest-waiting pending queue: the smallest progress stamp.
inline int oldest_index(const uint64_t *progressNs, uint32_t n) {
    int best = -1;
    for (uint32_t i = 0; i < n; i++) if (best < 0 || progressNs[i] < progressNs[best]) best = (int)i;
    return best;
}

// ---- the close ----
// May the session's memory go back? kNone / kFallback: the kernel ring's rule (ownIdle). kActive: only when its work is over AND the
// removal was acknowledged. kRemoved: yes (the queue no longer runs). kStuck: never.
constexpr bool close_frees(uint32_t st, bool ownIdle, bool removeAcked) {
    return st == (uint32_t)kActive ? (ownIdle && removeAcked) : (st == (uint32_t)kRemoved || st == (uint32_t)kParked) ? true : st == (uint32_t)kStuck ? false : ownIdle;   // 949: a parked queue is out of the MES and was idle when it left
}
// The DEAD-slot reclaim of 0.0.814 watches the kernel ring: it never applies to a slot whose session had a queue.
constexpr bool reclaim_allowed(uint32_t st) { return !had_queue(st); }
// 0.1.176: batched GFXHUB TLB invalidation bitmask for a session's address space and extended-slot close flush.
// MES assigns user queues dynamically across VMIDs 1..7 (vmid_mask_gfxhub = 0xFE). Flushing 0xFE (plus 1 << ownVmid for static slots)
// in one PER_VMID_INVALIDATE_REQ transaction avoids 7 serial ENG17 sleep polls under 99.9% GFX load, and running it on close after
// REMOVE_QUEUE ensures extended slots (where sess_park is a no-op) leave no stale translations in VMIDs 1..7 when rootPa returns to gPtFree.
constexpr uint32_t kMesVmidMask = 0xFEu;
constexpr uint32_t sess_tlb_mask(uint32_t st, bool staticSlot, uint32_t ownVmid) {
    return (had_queue(st) ? kMesVmidMask : 0u) | (staticSlot && ownVmid < 16u ? (1u << ownVmid) : 0u);
}
constexpr bool close_needs_mes_tlb_flush(bool uqHad, bool leak) { return uqHad && !leak; }
static_assert(sess_tlb_mask(kNone, true, 8u) == 0x100u && sess_tlb_mask(kActive, false, 0xFFu) == 0xFEu &&
              sess_tlb_mask(kRemoved, false, 0u) == 0xFEu && sess_tlb_mask(kParked, true, 9u) == 0x2FEu &&
              sess_tlb_mask(kNone, false, 0xFFu) == 0u, "session TLB invalidation masks");
static_assert(close_needs_mes_tlb_flush(true, false) && !close_needs_mes_tlb_flush(true, true) &&
              !close_needs_mes_tlb_flush(false, false), "userq close flushes MES VMIDs 1..7 before freeing rootPa unless leaked");

// ---- the session report: sess_flags bits ----
constexpr uint64_t kFlagUserq = 0x1000ull, kFlagUserqGone = 0x2000ull, kFlagUserqParked = 0x4000ull;
constexpr uint64_t stat_flags(uint32_t st) { return st == (uint32_t)kActive ? kFlagUserq : (st == (uint32_t)kRemoved || st == (uint32_t)kStuck) ? kFlagUserqGone : st == (uint32_t)kParked ? kFlagUserqParked : 0ull; }

// ---- 0.0.949: PARKING. The MES never holds more than queue_budget() application queues (0.0.944 and the wide experiment of
// 17 Nov 2026: with more queues than it has hardware queues the MES takes one off the hardware and that queue never runs
// again). ADD_QUEUE and REMOVE_QUEUE themselves are reliable (every open and close uses them), so the DRIVER does the sharing:
//   - a session takes a place of the budget when it makes its queue (its first Submit), not when it opens: a session that never
//     draws (a decoder service's connection, an idle Metal device) costs nothing;
//   - when no place is free, the queue of ANOTHER session that is idle (everything it queued has retired) is removed from the MES
//     and that session is PARKED; its place goes to the caller. The least recently used idle queue is taken; one that drew less
//     than kParkMinIdleNs ago is spared unless the caller has already waited kParkPatienceNs (no ping-pong between two busy
//     applications when a truly idle one exists);
//   - a parked session's next Submit makes its queue again (the same memory and doorbell), parking someone else if it must;
//   - the session's seqnos go on: seqno = base + the queue's write counter, base = everything queued in its earlier queues.
// With more than queue_budget() applications drawing at the same instant they take turns (slow); nothing stalls.
constexpr uint64_t kParkMinIdleNs = 100000000ull;     // 100 ms
constexpr uint64_t kParkPatienceNs = 100000000ull;    // after this the least recently used idle queue is taken whatever its age
constexpr uint64_t kParkGiveUpNs = 2000000000ull;     // nobody idle for 2 s: the Submit fails (Aborted)
constexpr uint32_t kParkPollMs = 2u;
// May `other`'s queue be parked now? active = its queue is in the MES; idle = retired >= emitted.
constexpr bool park_candidate(bool isSelf, bool open, bool active, bool poisoned, bool idle, uint64_t nowNs, uint64_t lastSubmitNs, uint64_t waitedNs) {
    return !isSelf && open && active && !poisoned && idle &&
           (waitedNs >= kParkPatienceNs || (nowNs >= lastSubmitNs && nowNs - lastSubmitNs >= kParkMinIdleNs));
}
// Of two candidates the one that drew longer ago.
constexpr bool park_better(uint64_t lastSubmitA, uint64_t lastSubmitB) { return lastSubmitA < lastSubmitB; }
// Seqnos across queues of one session.
constexpr uint64_t seq_of(uint64_t base, uint64_t writeCounter) { return base + writeCounter; }
constexpr uint64_t retired_seq(uint64_t base, uint64_t fence, uint64_t emittedSeq) { return base + fence > emittedSeq ? emittedSeq : base + fence; }
constexpr uint64_t base_after_park(uint64_t base, uint64_t writeCounter) { return base + writeCounter; }
static_assert(queue_space(kActive) && queue_space(kParked) && !queue_space(kNone) && !queue_space(kFallback) && !queue_space(kRemoved) && !queue_space(kStuck), "queue seqno space");
static_assert(close_frees(kParked, false, false) && had_queue(kParked) && !reclaim_allowed(kParked), "a parked session is a queue session whose queue is gone");
static_assert(retired_seq(1000, 40, 1040) == 1040ull && retired_seq(1000, 30, 1040) == 1030ull && retired_seq(1040, 40, 1040) == 1040ull && retired_seq(1040, 0, 1040) == 1040ull,
              "retired never above emitted; right after a park (new base, old fence page) and after the page is cleared it equals emitted");

}  // namespace n48uqs
#endif
