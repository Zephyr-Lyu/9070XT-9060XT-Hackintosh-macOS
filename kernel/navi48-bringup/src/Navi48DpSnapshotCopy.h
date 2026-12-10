// Kernel-only frozen-frame copy. No user selector, allocation or modeset.
#pragma once
#include <stdint.h>
struct Navi48DpSnapshotCopyReport {
 uint64_t sourceMc,destMc,bytes,nonce;
 uint32_t fence,status,attempted,completed;
};
static_assert(sizeof(Navi48DpSnapshotCopyReport)==48,"snapshot copy receipt");
// Caller owns and retains both allocations, has drained native GFX writes,
// and proves the source is linear 3840x2160, pitch3840, ARGB8888, no DCC.
// Any attempted result permanently retains both allocations until reboot.
bool navi48_dp_snapshot_copy(uint64_t sourceMc,uint64_t destMc,uint64_t bytes,
                            uint64_t nonce,uint64_t deadlineNs,Navi48DpSnapshotCopyReport *report);
// Exact successful receipt from this helper; caller-supplied completed is not proof.
bool navi48_dp_snapshot_copy_verified(const Navi48DpSnapshotCopyReport &report);
// roadmap-4k160 829: another 60 -> 160 round. rearmable = the one transition copy completed and was published (read only);
// rearm forgets that receipt so that the next round's transition copy can run (n48dpsnapcopy::rearm_completed). No queue access.
bool navi48_dp_snapshot_copy_rearmable();
bool navi48_dp_snapshot_copy_rearm();

// Reusable final-frame operator, separate from the one-shot transition copy.
// One in-flight owner; each exact nonce has one helper-owned successful receipt.
// Any uncertain attempt poisons the operator permanently. No caller handles/VA.
bool navi48_dp_frame_copy(uint64_t sourceMc,uint64_t destMc,uint64_t bytes,
                         uint64_t nonce,uint64_t deadlineNs,Navi48DpSnapshotCopyReport *report);
bool navi48_dp_frame_copy_verified(const Navi48DpSnapshotCopyReport &report);
// Option 4, stage 6: one 3840x2160 frame of the SECOND display into its surface A before a rate round takes the plane back (the frame
// the display keeps showing while the engine runs). The frame operator's lock, fence and nonce sequence; it needs no transition copy
// (the second display's producer has none). A failed attempt poisons the operator like any other: later rounds then show a black A.
bool navi48_dp2_freeze_copy(uint64_t sourceMc,uint64_t destMc,uint64_t deadlineNs,Navi48DpSnapshotCopyReport *report);

// roadmap-4k160 E12b: diagnostic SDMA copy self-test. Two PRIVATE low-pool VRAM buffers of the
// exact 4K snapshot size; the source is filled with a CPU pattern, the SAME n48dpsnapcopy packet
// (GCR + 8 x 4 MiB COPY_LINEAR + FENCE) copies it, the destination is compared via BAR0.
// No scanout, producer, cursor, DCN, SMU or DAL access. Once per boot. An attempted copy that does
// not verify retains both buffers until reboot (no reuse of possibly DMA-targeted memory).
#define NAVI48_DP_COPY_SELFTEST_MAGIC 0x4e34385344544353ull   /* "N48SDTCS" */
struct Navi48DpCopySelfTestReport {
 uint32_t version,size,op,rc;          // rc 0 verified, 1 refused (args), 2 no context, 3 alloc, 4 copy failed, 5 mismatch, 6 cached/busy
 uint32_t stage,mismatches,checked,retained;
 uint64_t srcMc,dstMc,copyNs,fillNs;
 uint32_t wbRptrBefore,wptrBefore,wbRptrAfter,wptrAfter;
 uint32_t fenceSeen,ringMask,reserved0,reserved1;
 Navi48DpSnapshotCopyReport copy;
};
static_assert(sizeof(Navi48DpCopySelfTestReport)==144,"copy self-test ABI");
bool navi48_dp_copy_selftest(uint32_t op,uint64_t magic,Navi48DpCopySelfTestReport *out);
