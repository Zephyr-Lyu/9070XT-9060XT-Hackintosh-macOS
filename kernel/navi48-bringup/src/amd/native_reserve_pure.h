//
//  native_reserve_pure.h - 0.1.165: card memory that applications cannot take from WindowServer. Pure (no kernel headers;
//  host-tested by tests/wsreserve_test.cpp). The kernel half is native_s1c_reserve.inc (part of native_s1c.cpp).
//
//  Until 0.1.164 the sessions that are not WindowServer could together fill both VRAM pools (navi48-appvram defaults to 100 %),
//  and their page tables, which are cut from the CPU-visible pool in 16 KiB blocks and never go back to it (a closing session's
//  blocks are reused by later sessions only), had a cap per session (64 MiB) but none for all of them: 63 sessions could hold
//  the whole visible pool as page tables for the rest of the boot. WindowServer's next buffer or page table was then refused.
//
//  The rules below are checked against what the allocators themselves report as free and against per-session counts the
//  driver already keeps (Session::vramBytes, Session::nblk). No new running total is kept, so nothing can be left counted
//  after a free, a close or a recovery: when memory comes back to a pool, the next check sees it.
//    1. VRAM (both pools together): a buffer of a non-WindowServer session is placed in VRAM only if afterwards at least
//       need_free() stays free: what WindowServer has not yet taken of its floor, and never less than the headroom.
//       A request that fails here continues in system memory like any other refused VRAM request (native_c4c_pure.h); one that
//       cannot (VRAM_CONTIGUOUS, DISCARDABLE) gets NoMemory, which RADV reports as out of device memory.
//    2. The CPU-visible pool: a visible buffer, or a new page-table block, of a non-WindowServer session is cut from the pool
//       only if vis_keep() stays free in it afterwards (WindowServer's own page tables come from there; 1/32 of the pool).
//    3. Page tables: all non-WindowServer sessions together hold at most pt_group_cap() of page-table blocks, reused ones
//       included. That is also the bound on what a boot can lose to the reserve that never returns.
//    4. (0.1.167) Between applications: the LAST app_keep() of what applications may take in VRAM is left to the sessions that
//       hold little. A session that already holds more than app_keep() is placed in VRAM only while that much stays free
//       beyond rule 1; a session that holds less may take up to app_keep() in all, whatever is free. So one application that
//       fills the card no longer leaves a newly started one (or a video session) without any VRAM. A request refused here
//       continues in system memory like the others. It is a courtesy between applications, not a wall: a program that opens
//       many sessions gets the small-holder's part once per session.
//  WindowServer's session is never refused by these rules; its own ceiling (navi48-wsvram) is unchanged. With the sessions
//  switch off (one session) nothing here applies.
//
#ifndef NATIVE_RESERVE_PURE_H
#define NATIVE_RESERVE_PURE_H
#include <stdint.h>

namespace n48native {
namespace reserve {

constexpr uint64_t kMiB = 1ull << 20;
constexpr uint64_t clamp(uint64_t v, uint64_t lo, uint64_t hi) { return v < lo ? lo : v > hi ? hi : v; }

// ---- the floor: VRAM that stays WindowServer's ---------------------------------------------------------------------------------
// Default: an eighth of the card's VRAM, at least 512 MiB and at most 2 GiB (16 GiB card: 2 GiB; 8 GiB card: 1 GiB), never more
// than a quarter of the card. boot-arg navi48-wsreserve=<MiB>: 0 switches all three rules off (0.1.164's behaviour); 128..8192
// sets the floor (still at most half the card); anything else is the default.
constexpr uint32_t kFloorMinMiB = 128u, kFloorMaxMiB = 8192u;
constexpr uint64_t floor_default(uint64_t vramTotal) {
    return clamp(vramTotal / 8ull, 512ull * kMiB, 2048ull * kMiB) > vramTotal / 4ull ? vramTotal / 4ull : clamp(vramTotal / 8ull, 512ull * kMiB, 2048ull * kMiB);
}
constexpr uint64_t floor_bytes(bool present, uint32_t mib, uint64_t vramTotal) {
    return (present && mib == 0u) ? 0ull :
           (present && mib >= kFloorMinMiB && mib <= kFloorMaxMiB) ? ((uint64_t)mib * kMiB > vramTotal / 2ull ? vramTotal / 2ull : (uint64_t)mib * kMiB) : floor_default(vramTotal);
}
// What stays free whatever WindowServer already holds: a quarter of the floor (16 GiB card: 512 MiB). WindowServer grows in
// steps (a new display, a larger window); this is the room it always finds.
constexpr uint64_t headroom(uint64_t floor) { return floor / 4ull; }
constexpr uint64_t need_free(uint64_t floor, uint64_t wsHeld) {
    return floor == 0ull ? 0ull : (floor > wsHeld && floor - wsHeld > headroom(floor)) ? floor - wsHeld : headroom(floor);
}
// Rule 1. poolFree = free bytes of the visible pool + the hi pool, read from the allocators.
constexpr bool vram_ok(bool multi, bool isWs, uint64_t poolFree, uint64_t add, uint64_t floor, uint64_t wsHeld) {
    return !multi || isWs || floor == 0ull || (poolFree >= add && poolFree - add >= need_free(floor, wsHeld));
}

// ---- the CPU-visible pool -------------------------------------------------------------------------------------------------------
// The LAST part of the visible pool: 1/32 of it, 8..32 MiB (a 224 MiB pool behind a 256 MiB BAR: 8 MiB; a 968 MiB pool: 30 MiB;
// a 16 GiB pool: 32 MiB). 32 MiB are 2048 page-table blocks, room for WindowServer to map tens of GiB more.
// 0.1.166: this was an eighth of the pool (968 MiB pool: 121 MiB) in 0.1.165. On the test Mac the visible pool runs at 80-120 MiB
// free in ordinary use (two displays, a browser, Photoshop, a 4K video): the frame pool and WindowServer hold most of it. So the
// rule fired without anyone attacking: a video session was refused (card, 11 Dec 2026 12:00: "asked 47856 KiB" with 12 GiB of
// VRAM free) and decoded in software, and applications' small visible buffers went to system memory. The keep is not
// WindowServer's share of the pool (it has taken that already); it is the remainder an application may not take.
constexpr uint64_t vis_keep(uint64_t visTotal, uint64_t floor) { return floor == 0ull ? 0ull : clamp(visTotal / 32ull, 8ull * kMiB, 32ull * kMiB); }
// Rule 2.
constexpr bool vis_ok(bool multi, bool isWs, uint64_t visFree, uint64_t add, uint64_t keep) {
    return !multi || isWs || keep == 0ull || (visFree >= add && visFree - add >= keep);
}

// ---- page tables -----------------------------------------------------------------------------------------------------------------
// A quarter of the visible pool, 48..256 MiB (224 MiB pool: 56 MiB; 968 MiB pool: 242 MiB; larger: 256 MiB). One session's own
// cap (64 MiB, native_s1c_pure.h kPtCap) is unchanged; 256 MiB of page tables map about 128 GiB of buffers.
constexpr uint64_t pt_group_cap(uint64_t visTotal, uint64_t floor) { return floor == 0ull ? ~0ull : clamp(visTotal / 4ull, 48ull * kMiB, 256ull * kMiB); }
// Rule 3. othersPt = page-table bytes held by every non-WindowServer session (the sum of their block counts).
constexpr bool pt_group_ok(bool multi, bool isWs, uint64_t othersPt, uint64_t add, uint64_t cap) {
    return !multi || isWs || (othersPt <= cap && cap - othersPt >= add);
}

// ---- rule 4: the part kept for the applications that hold little (0.1.167) -----------------------------------------------------
// Default: 1/64 of the card's VRAM, 64..256 MiB (of the VRAM the driver manages: 241 MiB on a 16 GB card's 15480 MiB). boot-arg navi48-appkeep=<MiB>:
// 0 switches the rule off; 16..4096 sets it (at most a quarter of the card); anything else is the default. With
// navi48-wsreserve=0 (no floor) the rule is off too: that switch promises 0.1.164's behaviour.
// Why so little: a request that cannot be placed in VRAM continues in system memory, so an application that finds the card
// full still runs. What cannot continue there is a video session's arenas (about 50 MiB for 4K) and the few buffers that must
// be contiguous VRAM; the keep is sized for those, not for a second application's whole working set. The price: the largest
// application is told, and gets, that much less VRAM (16 GiB card: 13291 MiB instead of 13545 MiB).
constexpr uint32_t kAppKeepMinMiB = 16u, kAppKeepMaxMiB = 4096u;
constexpr uint64_t app_keep_default(uint64_t vramTotal) { return clamp(vramTotal / 64ull, 64ull * kMiB, 256ull * kMiB); }
constexpr uint64_t app_keep_bytes(bool present, uint32_t mib, uint64_t vramTotal, uint64_t floor) {
    return (floor == 0ull || (present && mib == 0u)) ? 0ull :
           (present && mib >= kAppKeepMinMiB && mib <= kAppKeepMaxMiB) ? ((uint64_t)mib * kMiB > vramTotal / 4ull ? vramTotal / 4ull : (uint64_t)mib * kMiB) : app_keep_default(vramTotal);
}
// Rule 4. poolFree and need as in rule 1 (the caller has passed rule 1: poolFree - add >= need). sessHeld = the session's VRAM.
constexpr bool share_ok(bool multi, bool isWs, uint64_t poolFree, uint64_t add, uint64_t need, uint64_t sessHeld, uint64_t keep) {
    return !multi || isWs || keep == 0ull ||
           (sessHeld <= keep && add <= keep - sessHeld) ||                                         // a small holder, within its part
           (poolFree >= add && poolFree - add >= need && poolFree - add - need >= keep);           // anyone, while the part stays free
}
// What a session is told is free for it (after rule 1's `need` was taken off): everything above the kept part, or what is left
// of its own small-holder's part, whichever is more; and the most one application can hold.
constexpr uint64_t report_free_share(uint64_t appFree, uint64_t sessHeld, uint64_t keep) {
    return keep == 0ull ? appFree :
           ((appFree > keep ? appFree - keep : 0ull) > ((sessHeld < keep ? keep - sessHeld : 0ull) < appFree ? (sessHeld < keep ? keep - sessHeld : 0ull) : appFree))
               ? (appFree > keep ? appFree - keep : 0ull) : ((sessHeld < keep ? keep - sessHeld : 0ull) < appFree ? (sessHeld < keep ? keep - sessHeld : 0ull) : appFree);
}
constexpr uint64_t report_cap_share(uint64_t cap, uint64_t keep) { return (keep != 0ull && cap > 2ull * keep) ? cap - keep : cap; }

// ---- what QueryInfo tells an application (native_g4_pure.h budget_report; the Metal bundle shows `cap` as recommendedMaxWorkingSetSize) -----
constexpr uint64_t report_free(uint64_t poolFree, uint64_t need) { return poolFree > need ? poolFree - need : 0ull; }
constexpr uint64_t report_cap(uint64_t cap, uint64_t vramTotal, uint64_t floor) {
    return (floor != 0ull && vramTotal > floor && cap > vramTotal - floor) ? vramTotal - floor : cap;
}

static_assert(floor_default(16ull << 30) == (2ull << 30) && floor_default(8ull << 30) == (1ull << 30) && floor_default(12ull << 30) == 1536ull * kMiB &&
              floor_default(2ull << 30) == 512ull * kMiB && floor_default(1ull << 30) == 256ull * kMiB, "the default floor: 1/8 of the card, 512 MiB .. 2 GiB, at most 1/4 of the card");
static_assert(floor_bytes(false, 0u, 16ull << 30) == (2ull << 30) && floor_bytes(true, 0u, 16ull << 30) == 0ull && floor_bytes(true, 4096u, 16ull << 30) == (4ull << 30) &&
              floor_bytes(true, 127u, 16ull << 30) == (2ull << 30) && floor_bytes(true, 8193u, 16ull << 30) == (2ull << 30) && floor_bytes(true, 8192u, 8ull << 30) == (4ull << 30),
              "navi48-wsreserve: 0 = off, 128..8192 MiB (at most half the card), anything else the default");
static_assert(need_free(2ull << 30, 0ull) == (2ull << 30) && need_free(2ull << 30, 1ull << 30) == (1ull << 30) && need_free(2ull << 30, 1800ull * kMiB) == 512ull * kMiB &&
              need_free(2ull << 30, 8ull << 30) == 512ull * kMiB && need_free(0ull, 0ull) == 0ull, "what WindowServer has not taken of its floor, never less than the headroom");
static_assert(vis_keep(224ull * kMiB, 1ull) == 8ull * kMiB && vis_keep(968ull * kMiB, 1ull) == 968ull * kMiB / 32ull && vis_keep(16ull << 30, 1ull) == 32ull * kMiB && vis_keep(64ull * kMiB, 1ull) == 8ull * kMiB && vis_keep(16ull << 30, 0ull) == 0ull, "the visible pool's keep");
static_assert(vis_ok(true, false, 80ull * kMiB, 46ull * kMiB, vis_keep(968ull * kMiB, 1ull)) && !vis_ok(true, false, 80ull * kMiB, 46ull * kMiB, 121ull * kMiB) && !vis_ok(true, false, 40ull * kMiB, 16ull * kMiB, vis_keep(968ull * kMiB, 1ull)),
              "0.1.166: a video session's visible part fits a pool that is 80 MiB free (0.1.165 refused it); the last 30 MiB stay");
static_assert(pt_group_cap(224ull * kMiB, 1ull) == 56ull * kMiB && pt_group_cap(968ull * kMiB, 1ull) == 242ull * kMiB && pt_group_cap(16ull << 30, 1ull) == 256ull * kMiB && pt_group_cap(16ull << 30, 0ull) == ~0ull, "the page-table cap of all applications");
static_assert(app_keep_default(16304ull * kMiB) == 16304ull * kMiB / 64ull && app_keep_default(16ull << 30) == 256ull * kMiB && app_keep_default(8ull << 30) == 128ull * kMiB &&
              app_keep_default(2ull << 30) == 64ull * kMiB && app_keep_default(64ull << 30) == 256ull * kMiB, "the kept part: 1/64 of the card, 64..256 MiB");
static_assert(app_keep_bytes(false, 0u, 16ull << 30, 2ull << 30) == 256ull * kMiB && app_keep_bytes(true, 0u, 16ull << 30, 2ull << 30) == 0ull && app_keep_bytes(false, 0u, 16ull << 30, 0ull) == 0ull &&
              app_keep_bytes(true, 1024u, 16ull << 30, 2ull << 30) == (1ull << 30) && app_keep_bytes(true, 15u, 16ull << 30, 2ull << 30) == 256ull * kMiB && app_keep_bytes(true, 4097u, 16ull << 30, 2ull << 30) == 256ull * kMiB &&
              app_keep_bytes(true, 4096u, 8ull << 30, 1ull << 30) == (2ull << 30), "navi48-appkeep: 0 = off, 16..4096 MiB (at most a quarter of the card), anything else the default; off with the floor");
static_assert(share_ok(true, false, 4096ull * kMiB, 100ull * kMiB, 512ull * kMiB, 9000ull * kMiB, 256ull * kMiB) &&      // a large holder, plenty free
              !share_ok(true, false, 800ull * kMiB, 100ull * kMiB, 512ull * kMiB, 9000ull * kMiB, 256ull * kMiB) &&      // a large holder would cut into the kept part
              share_ok(true, false, 800ull * kMiB, 100ull * kMiB, 512ull * kMiB, 0ull, 256ull * kMiB) &&                 // a newcomer takes from it
              share_ok(true, false, 800ull * kMiB, 56ull * kMiB, 512ull * kMiB, 200ull * kMiB, 256ull * kMiB) &&         // up to the part in all
              !share_ok(true, false, 800ull * kMiB, 57ull * kMiB, 512ull * kMiB, 200ull * kMiB, 256ull * kMiB) &&        // and not past it
              share_ok(true, true, 0ull, 1ull << 30, 512ull * kMiB, 9000ull * kMiB, 256ull * kMiB) && share_ok(false, false, 0ull, 1ull << 30, 0ull, 9000ull * kMiB, 256ull * kMiB) &&
              share_ok(true, false, 800ull * kMiB, 100ull * kMiB, 512ull * kMiB, 9000ull * kMiB, 0ull), "rule 4: the last part of the applications' VRAM is for the sessions that hold little; never WindowServer, never with one session, never when off");
static_assert(report_free_share(1000ull * kMiB, 9000ull * kMiB, 256ull * kMiB) == 744ull * kMiB && report_free_share(100ull * kMiB, 9000ull * kMiB, 256ull * kMiB) == 0ull &&
              report_free_share(100ull * kMiB, 0ull, 256ull * kMiB) == 100ull * kMiB && report_free_share(1000ull * kMiB, 200ull * kMiB, 256ull * kMiB) == 744ull * kMiB &&
              report_free_share(300ull * kMiB, 100ull * kMiB, 256ull * kMiB) == 156ull * kMiB && report_free_share(1000ull * kMiB, 0ull, 0ull) == 1000ull * kMiB, "what a session is told is free under rule 4");
static_assert(report_cap_share(13545ull * kMiB, 254ull * kMiB) == 13291ull * kMiB && report_cap_share(13545ull * kMiB, 0ull) == 13545ull * kMiB && report_cap_share(400ull * kMiB, 256ull * kMiB) == 400ull * kMiB, "the most one application can hold under rule 4");

}  // namespace reserve
}  // namespace n48native
#endif
