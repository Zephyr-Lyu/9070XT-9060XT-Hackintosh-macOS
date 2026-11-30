//
//  native_reclaim_pure.h - roadmap-4k160 0.0.814 (C2d): a DEAD session slot comes back once its GPU work is provably over.
//
//  Since 0.0.627 a slot whose close could not prove its VMID idle is DEAD for the boot: nothing is freed, the VMID is never
//  handed out again (native_g2_pure.h slot_after_close). One of the reasons is temporary by nature: the session's own work
//  had not retired within the 2 s of the close's wait while the GPU was still making progress (work of other sessions was
//  queued ahead on the one in-order ring). That work retires a moment later - and the slot, its memory and its page tables
//  stayed lost: with 7 application slots, seven such closes end application Metal until the next boot.
//  0.0.814: the close records WHY the slot is DEAD. Only "own work unproven, GPU not HUNG, an application session without
//  DP / scanout pins" is reclaimable. At the next open the kernel looks again: once the ring's retired seqno has passed the
//  session's last seqno (or the seqno count restarted, which happens only with an idle ring), the deferred close is run:
//  park the context, release the BOs, clear the fence PTEs, return the page-table blocks, slot FREE.
//  Never reclaimed: HUNG, a scanout restore that did not verify, a park that failed, WindowServer's session.
//  Pure: no kernel header. tests/c2d_reclaim_test.cpp drives these very functions.
//
#pragma once
#include <stdint.h>

namespace n48reclaim {

// Decided once, at close, when the close leaks.
constexpr bool reclaimable_at_close(bool ownWorkUnproven, bool scanUnverified, bool hung, bool ws, bool dpAttached, bool anyPinned) {
    return ownWorkUnproven && !scanUnverified && !hung && !ws && !dpAttached && !anyPinned;
}
// Asked at every open, under the client lock. seqRestarted: the seqno count restarted since the close (ring idle then).
constexpr bool reclaim_ok(bool dead, bool reclaimable, bool hung, bool recovering, bool seqRestarted, uint64_t retired, uint64_t ownLast) {
    return dead && reclaimable && !hung && !recovering && (seqRestarted || retired >= ownLast);
}

} // namespace n48reclaim
