//
//  Navi48BringupVram.cpp — VRAM and GPU memory: the MM window (with its lock and priority), Apple hook helpers (pf540, sk82, tlb83, d84, cg84, cg), GART/doorbell/CSB reads, the gfx queue takeover, SDMA DCC
//  Part of the Navi48Bringup service; split out of Navi48Bringup.cpp. Shared state: Navi48BringupInternal.hpp.
//
#include "amd/vcn50.h"
#include "amd/psp_owner.h"
#include "amd/vcn_runtime.h"
#include "dcn/navi48_hdmiretime.h"
#include "Navi48GvaABI.h"
#include "Navi48Bringup.hpp"
#include "apple/Navi48Ttl.hpp"
#include "apple/AppleTtlHook.hpp"
#include "apple/AppleHardwareHook.hpp"
#include "apple/pairing_policy.h"
#include "regs.hpp"
#include "amd/amdgpu_discovery.h"
#include "amd/vcn_stage.h"
#include "amd/amdgpu_init.h"
#include "amd/n48_vmfault_pure.h"
#include "amd/amdgpu_regs.h"
#include "amd/n48_ports_pure.h"
#include "amd/n48_role_pure.h"
#include "amd/n48_mainhdmi_pure.h"
#include "amd/amdgpu_sdma.h"
#include "amd/card_profile.h"
#include "fw/fw_table.h"
#include "Navi48MetalNub.hpp"
#include "Navi48DisplayNub.hpp"
#include "Navi48DmubPsp.h"
#include "Navi48DmubBoot.h"
#include "Navi48Dp2ABI.h"
#include "amd/display_memory_observer.h"
#include <libkern/c++/OSData.h>
#include "amd/native_s1b.h"
#include "amd/native_s1c.h"
#include "Navi48NativeClient.hpp"
#include "Navi48UserClient.hpp"
#include "dcn/navi48_dcn.hpp"
#include "dcn/navi48_hdmic_why.h"
#include "dcn/navi48_hdmiedid.hpp"
#include "dcn/navi48_scanout_pure.h"
#include "amd/native_disp.h"
#include "amd/native_disp_pure.h"
#include "amd/n48_kc_profile_pure.h"
#include <libkern/version.h>
#include "amd/native_agdc_pure.h"
#include "amd/native_g1_pure.h"
#include "amd/native_g5_pure.h"
#include "amd/native_g2_pure.h"
#include "amd/native_g4_pure.h"
#include "dcn/navi48_fbname.hpp"
#include <IOKit/IOLib.h>
#include "amd/amdgpu_smu.h"
#include <IOKit/IOMessage.h>
#include <IOKit/pwr_mgt/RootDomain.h>
#include <kern/thread.h>
#include <sys/proc.h>
#include <sys/vnode.h>
#include <sys/fcntl.h>
#include <libkern/OSKextLib.h>
#include <IOKit/IODeviceTreeSupport.h>
#include "apple/gfx_clock88.h"
#include "apple/gfx_ks81.h"
#include "apple/gfx_sk82.h"
#include <IOKit/IOMemoryDescriptor.h>
#include <kern/clock.h>
#include "Navi48BringupInternal.hpp"
#include "Navi48BringupInternal.hpp"

// The MM_INDEX/MM_DATA window is three register accesses with no hardware
// atomicity: a second user between the index write and the data access redirects the
// data to (or from) whatever VRAM that user indexed. Linux holds mmio_idx_lock for
// exactly this. At run time our users are the read verbs (vmib, vmstate), the
// pagecopy observer and the residency copy that writes Apple's resource bytes into
// VRAM; the gfxmap poller and the IH handler never touch the window (RREG32/WREG32
// are BAR5-direct, Apple's register writes are blocked). navi48_vram_read_mm and
// navi48_vram_write_mm hold this mutex per <=64-dword batch. Thread context only.
IOLock *gVramMmLock { nullptr };

// MM-WINDOW PRIORITY FOR THE POLICY PASS, DEFAULT OFF.
// decide36b measured the single-IB policy's descriptor reads at 11.7 ms of its 19.25 ms/run, ~99% of it WAITING for
// gVramMmLock rather than reading (uncontended, the same reads cost ~0.1 ms) — most likely behind our OWN residency
// copier, which released and re-took this same lock every 64 dwords while pushing 492 MiB that boot
// (Navi48AccelPeer.cpp:1297-1312). gMmPrioOwner/gMmPrioNesting track which thread opened gfxsrc_policy's RAII scope
// (Navi48MmPrioScope, Navi48Ttl.hpp) so a NON-owner caller of navi48_vram_read_mm/write_mm can back off and let the
// owner through first — ONLY while gMmPrioOn is set (`accel gfxneuter 37 | M << 8`, the next free selector — 1..36
// were taken, re-checked against AppleHardwareHook.cpp's dispatch chain at HEAD — OFF at boot and OFF by default)
// AND a pass is active (gMmPrioNesting > 0). The owner's own IOLockLock wait is timed UNCONDITIONALLY (the
// instrument is always on; only the yielding is gated by the switch), so the `mmprio:` report line is an honest A/B
// whichever way the switch is thrown. Nesting/owner arithmetic and the yield/bound decisions are gfx_mmprio.h's
// pure, host-tested functions (tests/gfx_mmprio_test.cpp); nothing here writes a register, a page table or anything
// of Apple's, and the reader itself (gfxc_read, gfxc_page, gfxsrc_desc_read, n48_dp_read, gfxsrc_pgm_profile,
// xlat12) is untouched.
volatile uint32_t gMmPrioOn { 0u };        // the switch: `gfxneuter 37 | 1 << 8` on, `| 0xFF << 8` off
volatile uint32_t gMmPrioNesting { 0u };   // > 0 while gfxsrc_policy's RAII scope is open (possibly nested)
uintptr_t gMmPrioOwner { 0u };             // valid only while gMmPrioNesting > 0: the thread that opened it
n48_mmprio_stats gMmPrioStats {};          // owner-wait / yield counters, fed on every MM call, switch or no


// Opens/closes the MM-window priority scope. Called ONLY from Navi48MmPrioScope's ctor/dtor (gfxsrc_policy's
// whole body, AppleHardwareHook.cpp), so nesting/owner are exact across every return path. The owner is recorded
// only on the 0 -> 1 transition (the outermost scope), never overwritten by a re-entrant call.
void navi48_mm_prio_enter(void) {
	const uint32_t before = gMmPrioNesting;
	if (before == 0u) gMmPrioOwner = (uintptr_t)current_thread();
	gMmPrioNesting = n48_mmprio_enter_nesting(before);
}

void navi48_mm_prio_exit(void) {
	gMmPrioNesting = n48_mmprio_exit_nesting(gMmPrioNesting);   // T4: never underflows past 0
}

// `accel gfxneuter 37 | M << 8`: M 1 on, M 0xFF off, mode 0 reads without changing anything. Returns the
// switch's state AFTER this call (1 ON, 0 OFF).
uint32_t navi48_mm_prio_switch(uint32_t mode) {
	if (mode == 1u) gMmPrioOn = 1u;
	else if (mode == 0xFFu) gMmPrioOn = 0u;
	return gMmPrioOn;
}

// A plain copy of the live counters for AppleHardwareHook.cpp's always-on report line. No lock: every
// field is written only by navi48_vram_read_mm/write_mm's own caller at the moment it owns the fact it is updating,
// the same as every other read-only counter block in this kext (e.g. AppleHardwareHook.cpp's gMibPol).
void navi48_mm_prio_snapshot(n48_mmprio_stats *out) {
	if (out) *out = gMmPrioStats;
}

// build 0.0.514 A3 — WHO HOLDS gVramMmLock, AND FOR HOW LONG: READ-ONLY. Each MM call notes its hold
// (from its IOLockLock returning to just after its IOLockUnlock) under the calling thread's taker (gfx_mmhold.h: the innermost
// Navi48MmTakerScope open on it, else OTHER); the fast copy's verify readers name themselves. Printed by navi48_fc_report (the
// bare `gfxneuter 63`). Relaxed atomic counters, a CAS-claimed per-thread table: no lock, no log, nothing written but these.
n48_mmt_table gMmTk {};
n48_mmhold_stats gMmHold {};
uint32_t navi48_mm_taker_push(uint32_t tag) { return n48_mmt_push(&gMmTk, (uintptr_t)current_thread(), tag); }
void navi48_mm_taker_pop(uint32_t tok) { n48_mmt_pop(&gMmTk, (uintptr_t)current_thread(), tok); }
// build 0.0.515 D2: a DECIDE sub-tag (gfx_mmhold.h n48_mmt_push_sub: a no-op unless this thread's open tag is
// DECIDE or a DECIDE sub-tag). Called ONLY by Navi48MmSubScope (Navi48Ttl.hpp); the pop is navi48_mm_taker_pop.
uint32_t navi48_mm_taker_push_sub(uint32_t sub) { return n48_mmt_push_sub(&gMmTk, (uintptr_t)current_thread(), sub); }
// =============================================================================================================================
// (and T9; apple/gfx_perf540.h) SWITCH 96, perf540: the two accumulators that live here. OFF
// (the default, the boot value) navi48_vram_read_mm pays ONE load of the switch and n48_logf pays ONE load; nothing else runs.
// ON: navi48_vram_read_mm's WHOLE call (the mmprio spin, the lock wait, the reads) by the caller's MM tag, and n48_logf's
// vsnprintf / IOLog / ring time by thread class (a registered GFX-hook thread or any other). Relaxed atomics; no lock, no log.
volatile uint32_t gN48Pf540On { 0u };                    // the switch: written ONLY by `gfxneuter 96` (AppleHardwareHook.cpp)
alignas(64) n48_wc_gen gN48WcGen {};                       // Switch 98's generation (gfx_wc98.h); 0.0.542: its own
                                                           // cache lines (the 0.0.541 review: it shared one with gN48Pf540On)
static n48_pf_ext gPfExt {};
static volatile uintptr_t gPfHookThr[4] {};               // GFX-hook threads while ON (a hook call's enter/exit)
uint32_t navi48_mm_taker_now(void) { return n48_mmt_lookup(&gMmTk, (uintptr_t)current_thread()); }
void navi48_pf540_ext_snapshot(n48_pf_ext *out) {
	if (!out) return;
	const uint64_t *a = reinterpret_cast<const uint64_t *>(&gPfExt);
	uint64_t *o = reinterpret_cast<uint64_t *>(out);
	for (uint32_t i = 0; i < sizeof(n48_pf_ext) / sizeof(uint64_t); i++) o[i] = __atomic_load_n(&a[i], __ATOMIC_RELAXED);
}
uint32_t navi48_pf540_hook_enter(void) {
	const uintptr_t me = (uintptr_t)current_thread();
	for (uint32_t i = 0; i < 4u; i++) {
		uintptr_t want = 0u;
		if (__atomic_compare_exchange_n(&gPfHookThr[i], &want, me, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return i + 1u;
	}
	return 0u;   // five hook calls at once: this one's lines count as another thread's
}
void navi48_pf540_hook_exit(uint32_t slot) {
	if (slot >= 1u && slot <= 4u) __atomic_store_n(&gPfHookThr[slot - 1u], (uintptr_t)0u, __ATOMIC_RELAXED);
}
static inline uint64_t pf540_ns(uint64_t t0, uint64_t t1) {
	uint64_t ns = 0ull;
	if (t1 >= t0) absolutetime_to_nanoseconds(t1 - t0, &ns);
	return ns;
}
// navi48_vram_read_mm, ON only: `t0` is the call's start (after the argument checks), the tag is the caller's innermost.
static __attribute__((noinline)) void pf540_mm_note(uint64_t t0, uint32_t dwords) {
	uint64_t t1 = 0ull;
	clock_get_uptime(&t1);
	uint32_t tag = n48_mmt_lookup(&gMmTk, (uintptr_t)current_thread());
	if (tag >= N48_PF_MM_TAGS) tag = N48_MMT_OTHER;
	__atomic_fetch_add(&gPfExt.mm_n[tag], 1ull, __ATOMIC_RELAXED);
	__atomic_fetch_add(&gPfExt.mm_ns[tag], pf540_ns(t0, t1), __ATOMIC_RELAXED);
	__atomic_fetch_add(&gPfExt.mm_dw[tag], (uint64_t)dwords, __ATOMIC_RELAXED);
}
// navi48_cg_seg_check, ON only.
static __attribute__((noinline)) void pf540_cg_note(uint64_t t0) {
	uint64_t t1 = 0ull;
	clock_get_uptime(&t1);
	__atomic_fetch_add(&gPfExt.cg_n, 1ull, __ATOMIC_RELAXED);
	__atomic_fetch_add(&gPfExt.cg_ns, pf540_ns(t0, t1), __ATOMIC_RELAXED);
}
// navi48_vram_read_mm's RAII: OFF one load of the switch and no clock; ON the call's start (after the argument checks) and, at its one
// `return true` (after the hold's own note, so the MM-hold pins' three-line tail is untouched), the note by the caller's MM tag.
struct Pf540MmCall {
	explicit Pf540MmCall(uint32_t dw) : t0_(0ull), dw_(dw) { if (__atomic_load_n(&gN48Pf540On, __ATOMIC_RELAXED)) clock_get_uptime(&t0_); }
	~Pf540MmCall() { if (t0_) pf540_mm_note(t0_, dw_); }
	Pf540MmCall(const Pf540MmCall &) = delete;
	Pf540MmCall &operator=(const Pf540MmCall &) = delete;
private:
	uint64_t t0_;
	uint32_t dw_;
};
// amd/n48log.cpp n48_logf, ON only: its four clock readings (entry, after vsnprintf, after IOLog, after the ring).
void navi48_pf540_log_note(uint64_t t0, uint64_t t1, uint64_t t2, uint64_t t3) {
	const uintptr_t me = (uintptr_t)current_thread();
	uint32_t k = 1u;
	for (uint32_t i = 0; i < 4u; i++) if (__atomic_load_n(&gPfHookThr[i], __ATOMIC_RELAXED) == me) { k = 0u; break; }
	__atomic_fetch_add(&gPfExt.lg_n[k], 1ull, __ATOMIC_RELAXED);
	__atomic_fetch_add(&gPfExt.lg_vsn[k], pf540_ns(t0, t1), __ATOMIC_RELAXED);
	__atomic_fetch_add(&gPfExt.lg_io[k], pf540_ns(t1, t2), __ATOMIC_RELAXED);
	__atomic_fetch_add(&gPfExt.lg_ring[k], pf540_ns(t2, t3), __ATOMIC_RELAXED);
}
// After IOLockUnlock: `h0` is the uptime at which the lock was acquired. noinline: the MM functions gain one local, not this body.
// build 0.0.515 D2: and the dwords the held call moved (0 from the fast copy's verify readers, which count their own).
__attribute__((noinline)) void mm_hold_note(uint64_t h0, uint32_t tag, uint32_t dwords) {
	uint64_t h1 = 0ull, ns = 0ull;
	clock_get_uptime(&h1);
	if (h1 >= h0) absolutetime_to_nanoseconds(h1 - h0, &ns);
	if (tag == N48_MMT_LOOKUP) tag = n48_mmt_lookup(&gMmTk, (uintptr_t)current_thread());
	n48_mmhold_note_dw(&gMmHold, tag, ns, dwords);
}

// THE COPY-OVERLAP REFUSAL'S STORAGE. All-zero at
// kext load is already each structure's own valid empty state (n48_cg_slot_init/ring_init/poison_init would write
// exactly these bytes), so no explicit init call is needed at boot. No lock: every field is either touched only
// under the __atomic ops gfx_copyguard.h's own functions use (the slot table, the ring, the poison table) or, like
// gMmPrioStats above, written only by the caller that owns the fact it is updating (gCgStats, gCgUntracked's own
// increments are the one place two residency copies on different threads could race a lost count on the same boot
// as gVramMmLock already serialises their MM access, not their OPEN/CLOSE bookkeeping - acceptable for a report-only
// counter, the same tradeoff this file already makes for gMmPrioStats).
static n48_cg_slot   gCgSlots[N48_CG_SLOTS] {};
static n48_cg_ring    gCgRing {};
n48_cg_poison  gCgPoison {};
static n48_cg_stats   gCgStats {};
static volatile uint32_t gCgUntracked { 0u };   // copies currently running with no free slot: every check refuses
// The ACTIVE per-segment page recorder and its ring mark, set by navi48_cg_seg_begin (called once per segment,
// AppleHardwareHook.cpp, immediately before xlat12_ib_translate_draw_ex) and read by navi48_cg_seg_check right
// after it. Single-threaded by construction: gfxsrc_policy's whole pass already runs under gXdLock's try-lock.
static n48_cg_pagerec gCgSegRec {};
static uint64_t gCgSegSince { 0ull };

// =============================================================================================================================
// (apple/gfx_cg84.h) SWITCH 84's STORAGE, LOCK AND GLUE. The pure
// halves are gfx_copyguard.h (granules, n48_cg_rec_hit, n48_cg_check_fx) and gfx_cg84.h (the keys, the plan, the update, the
// invalidations). Here: the mode (OFF at boot, written only by navi48_cg84_switch), the four keys' shadows and the scratch (5 x 32
// KiB, allocated on the FIRST transition to SHADOW or ON, on the verb thread, never freed), the LEAF lock gD84Lock (nothing of ours
// is taken while it is held; the backing's readBytes runs under it), and the reader-side counters. Before the first SHADOW/ON the
// copier and the event sites pay ONE load (gN48D84Live 0); navi48_cg_open pays the same one load.
// =============================================================================================================================
volatile uint32_t gN48D84Live { 0u };                  // 1 once the memory exists (sticky for the boot)
volatile uintptr_t gN48D84SrcThr { 0u };               // the thread whose ON copy writes from the scratch (ic_read / fc_copy_chunk)
static volatile uint32_t gCg84Mode { N48_CG84_OFF };   // switch 84; OFF at boot; written only by navi48_cg84_switch
static n48_d84_tab gD84T {};                           // under gD84Lock (the keys' vram/bytes/state/pend/pthr/inval: atomics)
static uint8_t *gD84Pool { nullptr };                  // (N48_D84_KEYS + 1) x N48_D84_MAX_BYTES
static IOLock *gD84Lock { nullptr };                   // LEAF
static n48_cg84_stats gCg84S {};                       // the reader's counters (gfxsrc_policy's pass: single-threaded under gXdLock)
uint32_t navi48_cg84_mode(void) { return gCg84Mode; }

// =============================================================================================================================
// (apple/gfx_sk82.h) SWITCH 82's STORAGE, LOCK AND GLUE. The pure
// half (the decision, the establishment, the counters' arithmetic, the event ring) is gfx_sk82.h. Here: the memory (allocated on
// the first transition to MEASURE or SKIP, from the verb thread, never in the copy path: X4), the leaf lock gSk82Lock (nothing of
// ours is taken while it is held; the backing's readBytes runs under it, as SKIP82.md item 7 specifies), and the calls the copier
// (Navi48AccelPeer.cpp) and the event sites (AppleHardwareHook.cpp) make. Before the first ON the counter array does not exist:
// navi48_cg_open/close then pay ONE load of a null pointer (gSk82Cnt) and the event sites one load of gN48Sk82Live (0).
// =============================================================================================================================
volatile uint32_t gN48Sk82Live { 0u };                  // 1 once the memory exists (sticky for the boot): the event sites' gate
volatile uint32_t gN48Sk82On { 0u };                    // 1 while MEASURE or SKIP (the copier's gate; re-checked under the lock)
static volatile uint32_t gSk82Mode { N48_SK82_OFF };    // switch 82; OFF at boot; written only by navi48_sk82_switch, under the lock
static uint32_t *gSk82Cnt { nullptr };                  // one u32 per 64 KiB of VRAM; published (release) after it was zeroed
static uint64_t gSk82Nb { 0ull };                       // its length in buckets (set before the publish)
static uint64_t gSk82Every { 0ull };                    // the everything counter
static uint8_t *gSk82Pool { nullptr };                  // N48_SK82_ENTRIES x 64 KiB images (1 MiB)
static uint8_t *gSk82Scratch { nullptr };               // the 64 KiB compare scratch (the source, read under the lock)
static IOLock *gSk82Lock { nullptr };                   // LEAF
static n48_sk82_tab gSk82T {};                          // under gSk82Lock
static n48_sk82_evring gSk82Ev {};                      // lock-free producers, drained under gSk82Lock
static volatile uint64_t gSk82LastUnknownUs { 0ull };   // uptime of the last unknown-write event (| 1: never 0 once set)
static volatile uint64_t gSk82FullForced { 0ull };      // copies whose fast-copy latch sk82 asked for FULL

static uint64_t sk82_now_us() {
	uint64_t t = 0ull, ns = 0ull;
	clock_get_uptime(&t);
	absolutetime_to_nanoseconds(t, &ns);
	return ns / 1000ull;
}
// gfx_sk82.h's BUSY: a committed frame still in the flight ring, or an unknown-write event in the last N48_SK82_QUIET_US.
static uint32_t sk82_busy(void *) {
	if (n48::hw_sk82_flight_live()) return 1u;
	const uint64_t last = __atomic_load_n(&gSk82LastUnknownUs, __ATOMIC_SEQ_CST);
	const uint64_t now = sk82_now_us();
	return (last && (now < last || now - last < N48_SK82_QUIET_US)) ? 2u : 0u;
}
static void sk82_world(n48_sk82_world *w) {
	w->cnt = __atomic_load_n(&gSk82Cnt, __ATOMIC_ACQUIRE); w->nb = gSk82Nb; w->every = &gSk82Every;
	w->slots = gCgSlots; w->nslots = N48_CG_SLOTS; w->untracked = const_cast<const uint32_t *>(&gCgUntracked);
	w->poison = &gCgPoison; w->ev = &gSk82Ev; w->busy = &sk82_busy; w->busyCtx = nullptr;
}

// An invalidation event (AppleHardwareHook.cpp, only while gN48Sk82Live). Any thread, no lock. The unknown-write kinds also
// stamp the quiet window FIRST, so a G0 that follows the event's drain sees it as recent.
void navi48_sk82_ev(uint32_t kind, uint64_t va, uint64_t size) {
	if (kind == N48_SK82_EV_COMMIT || kind == N48_SK82_EV_RUN || kind == N48_SK82_EV_SDMA)
		__atomic_store_n(&gSk82LastUnknownUs, sk82_now_us() | 1ull, __ATOMIC_SEQ_CST);
	(void)n48_sk82_ev_push(&gSk82Ev, kind, va, size);
}

// THE DECISION (SKIP82.md item 7), called once per residency copy by Navi48AccelPeer.cpp's sk82_try_skip, BEFORE rp_lin_prepare
// and before the copy's scope opens (G0). Under the lock: the whole source is read into the scratch buffer and compared, never
// sampled. 1 = SKIP (the copier returns true at once: no scope, no slot, no provenance, no gCopy change, no COPIED line).
uint32_t navi48_sk82_try(const n48_sk82_key *k, const n48_sk82_snap *sn, void *md, uint64_t copyNo, uint32_t eligible,
                         n48_sk82_out *o) {
	*o = n48_sk82_out {};
	if (!gSk82Lock || !gSk82Scratch) return 0u;
	n48_sk82_world w {};
	sk82_world(&w);
	IOMemoryDescriptor *d = static_cast<IOMemoryDescriptor *>(md);
	IOLockLock(gSk82Lock);
	const uint32_t mode = gSk82Mode;
	const uint8_t *src = nullptr;
	if (mode != N48_SK82_OFF && eligible && d && k->bytes && k->bytes <= N48_SK82_MAX_BYTES) {
		if (d->readBytes(k->boff, gSk82Scratch, k->bytes) == k->bytes) src = gSk82Scratch;
		else gSk82T.st.readFail++;
	}
	if (mode != N48_SK82_OFF) n48_sk82_try(&gSk82T, &w, mode, k, sn, src, (uintptr_t)current_thread(), copyNo, md, o);
	IOLockUnlock(gSk82Lock);
	return o->act == N48_SK82_A_SKIP ? 1u : 0u;
}
// The copier's result (before its scope closes), a foreign write inside the copy's scope, and the per-thread FULL flag.
void navi48_sk82_result(uint32_t ok, uint64_t wBytes) {
	if (!gSk82Lock) return;
	IOLockLock(gSk82Lock);
	n48_sk82_result(&gSk82T, (uintptr_t)current_thread(), ok, wBytes);
	IOLockUnlock(gSk82Lock);
}
void navi48_sk82_taint_mine(void) {
	if (!gSk82Lock) return;
	IOLockLock(gSk82Lock);
	n48_sk82_taint(&gSk82T, (uintptr_t)current_thread());
	IOLockUnlock(gSk82Lock);
}
uint32_t navi48_sk82_cand_mine(void) {
	if (!gSk82Lock) return 0u;
	IOLockLock(gSk82Lock);
	const uint32_t c = n48_sk82_cand(&gSk82T, (uintptr_t)current_thread());
	IOLockUnlock(gSk82Lock);
	if (c) __atomic_fetch_add(&gSk82FullForced, 1ull, __ATOMIC_RELAXED);
	return c;
}
// THE ESTABLISHMENT (item 6), from navi48_cg_close_scope AFTER navi48_cg_close: the scope is closed (its END pushed, its poison
// decided, its slot released). The source is re-read and must equal the image stored at G0.
void navi48_sk82_closed(uint64_t lo, uint64_t hi, const n48_sk82_snap *sn) {
	if (!gSk82Lock || !gSk82Scratch) return;
	n48_sk82_world w {};
	sk82_world(&w);
	const uintptr_t me = (uintptr_t)current_thread();
	IOLockLock(gSk82Lock);
	const int32_t s = n48_sk82_thr_find(&gSk82T, me);
	if (s < 0 || gSk82T.t[s].lo != lo || gSk82T.t[s].hi != hi || gSk82Mode == N48_SK82_OFF) { IOLockUnlock(gSk82Lock); return; }
	const n48_sk82_thr h = gSk82T.t[s];
	IOMemoryDescriptor *d = static_cast<IOMemoryDescriptor *>(h.md);
	const uint64_t bytes = h.hi - h.lo;
	const uint8_t *post = nullptr;
	if (h.ok == 1u && !h.taint && d && bytes && bytes <= N48_SK82_MAX_BYTES && d->readBytes(h.boff, gSk82Scratch, bytes) == bytes)
		post = gSk82Scratch;
	uint32_t cause = N48_SK82_CAUSES;
	(void)n48_sk82_establish(&gSk82T, &w, me, lo, hi, sn, post, &cause);
	IOLockUnlock(gSk82Lock);
}

// X4: the 1 MiB of images, the 64 KiB scratch and the counters (one u32 per 64 KiB of VRAM), on the FIRST transition to MEASURE or
// SKIP, from the verb thread. Any failure frees what was taken and the switch refuses (stays OFF). Published once, never freed.
static bool sk82_alloc() {
	if (__atomic_load_n(&gSk82Cnt, __ATOMIC_ACQUIRE)) return true;
	const uint64_t vram = gBringup.dev ? gBringup.dev->vramSizeBytes : 0ull;
	const uint64_t nb = vram >> N48_SK82_BSHIFT;
	if (!nb || nb > (1ull << 20)) return false;
	const size_t poolB = (size_t)N48_SK82_ENTRIES * N48_SK82_MAX_BYTES, cntB = (size_t)nb * sizeof(uint32_t);
	IOLock *l = IOLockAlloc();
	uint8_t *pool = static_cast<uint8_t *>(IOMalloc(poolB));
	uint8_t *scr = static_cast<uint8_t *>(IOMalloc(N48_SK82_MAX_BYTES));
	uint32_t *cnt = static_cast<uint32_t *>(IOMalloc(cntB));
	if (!l || !pool || !scr || !cnt) {
		if (l) IOLockFree(l);
		if (pool) IOFree(pool, poolB);
		if (scr) IOFree(scr, N48_SK82_MAX_BYTES);
		if (cnt) IOFree(cnt, cntB);
		return false;
	}
	memset(pool, 0, poolB); memset(scr, 0, N48_SK82_MAX_BYTES); memset(cnt, 0, cntB);
	for (uint32_t i = 0; i < N48_SK82_ENTRIES; i++) gSk82T.e[i].img = pool + (size_t)i * N48_SK82_MAX_BYTES;
	gSk82Pool = pool; gSk82Scratch = scr; gSk82Nb = nb; gSk82Lock = l;
	__atomic_store_n(&gSk82Cnt, cnt, __ATOMIC_RELEASE);
	__atomic_store_n(&gN48Sk82Live, 1u, __ATOMIC_RELEASE);
	return true;
}
static void sk82_report(const char *how) {
	n48_sk82_stats s {};
	uint32_t mode = gSk82Mode;
	if (gSk82Lock) { IOLockLock(gSk82Lock); s = gSk82T.st; mode = gSk82Mode; IOLockUnlock(gSk82Lock); }
	s.fullForced = __atomic_load_n(&gSk82FullForced, __ATOMIC_RELAXED);
	N48LOG(N48_SK82_REPORT1_FMT, n48_sk82_mode_name(mode), how, (unsigned long long)s.considered, (unsigned long long)s.eligible,
	       (unsigned long long)s.noEntry, (unsigned long long)s.equal, (unsigned long long)s.differ, (unsigned long long)s.skipped,
	       (unsigned long long)s.skippedBytes, (unsigned long long)s.wouldSkip, (unsigned long long)s.established,
	       (unsigned long long)s.candidate, (unsigned long long)s.fullForced, (unsigned long long)s.evicted,
	       (unsigned long long)s.notFull, __atomic_load_n(&gSk82Cnt, __ATOMIC_ACQUIRE) ? "allocated" : "not allocated");
	N48LOG(N48_SK82_REPORT2_FMT, N48_SK82_REPORT2_ARGS(&s));
}
// `gfxneuter 82 | M << 8` (AppleHardwareHook.cpp's selector, which computes the continuous-arm guard). Returns the mode after the
// call. Every change of mode resets the table (entries FREE, pendings gone, the event mark at the ring's head).
uint32_t navi48_sk82_switch(uint32_t m, uint32_t contRefused, uint32_t *st) {
	const uint32_t want = n48_sk82_mode_of_m(m);
	const char *how = " - read only";
	if (contRefused) { *st = 5u; how = " - REFUSED: a continuous arm stands"; }
	else if (want == N48_SK82_M_BAD) { *st = 11u; how = " - REFUSED (unknown M), unchanged"; }
	else if (want != N48_SK82_M_READ) {
		if (want != N48_SK82_OFF && !sk82_alloc()) {
			*st = 12u; how = " - REFUSED: no memory, stays OFF";
		} else if (gSk82Lock) {
			IOLockLock(gSk82Lock);
			if (gSk82Mode != want) {
				n48_sk82_reset(&gSk82T, &gSk82Ev);
				gSk82Mode = want;
				__atomic_store_n(&gN48Sk82On, want != N48_SK82_OFF ? 1u : 0u, __ATOMIC_RELEASE);
				// a quiet window after every change: SDMA / ring work submitted before it cannot be dated
				__atomic_store_n(&gSk82LastUnknownUs, sk82_now_us() | 1ull, __ATOMIC_SEQ_CST);
			}
			IOLockUnlock(gSk82Lock);
			how = " - CHANGED BY THIS VERB";
		} else {
			how = " - CHANGED BY THIS VERB";   // OFF, never allocated: nothing to reset
		}
	}
	sk82_report(how);
	return gSk82Mode;
}

// (apple/gfx_tlb83.h) `gfxneuter 83 | M << 8`. M 1 ON (339), M 2 OFF (595, the default and the
// boot value), bare 83 reads, any other M refused unchanged (st 11), a continuous arm refuses a change (st 5), ON without the leaf lock
// refuses (st 12, stays OFF). The ONLY writer of amdgpu::gTlb83On. It writes no register, no page table and nothing of Apple's.
uint32_t navi48_tlb83_switch(uint32_t m, uint32_t contRefused, uint32_t *st) {
	const uint32_t want = n48_tlb83_mode_of_m(m);
	const char *how = " - read only";
	if (contRefused) { *st = 5u; how = " - REFUSED: a continuous arm stands, unchanged"; }
	else if (want == N48_TLB83_M_BAD) { *st = 11u; how = " - REFUSED (unknown M), unchanged"; }
	else if (want != N48_TLB83_M_READ) {
		if (want == N48_TLB83_ON && !amdgpu::gTlb83Lock) { *st = 12u; how = " - ON REFUSED: no leaf lock, unchanged"; }
		else { __atomic_store_n(&amdgpu::gTlb83On, want, __ATOMIC_RELEASE); how = " - CHANGED BY THIS VERB"; }
	}
	const uint32_t now = __atomic_load_n(&amdgpu::gTlb83On, __ATOMIC_ACQUIRE);
	N48LOG(N48_TLB83_REPORT1_FMT, N48_TLB83_REPORT1_ARGS(&amdgpu::gTlb83S, n48_tlb83_mode_name(now), how));
	N48LOG(N48_TLB83_REPORT2_FMT, N48_TLB83_REPORT2_ARGS(&amdgpu::gTlb83S));
	N48LOG(N48_TLB83_REPORT3_FMT, N48_TLB83_REPORT3_ARGS(&amdgpu::gTlb83S, amdgpu::gTlb83Lock ? "present" : "MISSING"));
	return now;
}

// =============================================================================================================================
// (apple/gfx_cg84.h) SWITCH 84's WRITER GLUE. Every function below takes gD84Lock (a
// LEAF: only the backing's readBytes runs under it) and returns at once while the memory does not exist.
// =============================================================================================================================
static void d84_world(n48_d84_world *w) {
	w->slots = gCgSlots; w->nslots = N48_CG_SLOTS; w->untracked = const_cast<const uint32_t *>(&gCgUntracked);
	w->poison = &gCgPoison; w->step = nullptr; w->stepCtx = nullptr;
}
struct D84Src { IOMemoryDescriptor *md; uint64_t boff; };
static int d84_read_src(void *c, uint8_t *dst, uint64_t n) {
	const D84Src *x = static_cast<const D84Src *>(c);
	return (x->md && n <= N48_D84_MAX_BYTES && x->md->readBytes(x->boff, dst, n) == n) ? 1 : 0;
}
// G0 (CG84.md item 6): the copier (Navi48AccelPeer.cpp d84_plan) after the pre-flight and before the copy's scope. Returns 0 (the copy
// is 0.0.528's: OFF, not eligible, no key, busy, SHADOW, or any cause MF-4 does not act on) or, ON with a delta, (1 << 63) | ds << 32 | de.
// Under ON an ESTABLISHING copy also returns 0 but sets gN48D84SrcThr: its source is the scratch and its fast copy is declined.
// S1: CLAIM under gD84Lock, the 32 KiB readBytes with the lock DROPPED (into the scratch the claim made this thread's), DECIDE under
// the lock again (c0, THEN the slots: D1).
static volatile uint64_t gD84LastUnknownUs { 0ull };   // MF-1: uptime (us, | 1) of the last unknown write (commit, SDMA, un-NOPed IB)
uint64_t navi48_d84_plan(const n48_d84_elig *e, const n48_d84_id *id, const n48_sk82_snap *sn, void *md, uint64_t cgLo, uint64_t cgHi,
                         uint64_t dirtyLo, uint64_t dirtyHi) {
	if (!gD84Lock || !e || !id || !sn) return 0ull;
	n48_d84_world w {};
	d84_world(&w);
	n48_d84_in in {};
	in.elig = n48_d84_eligible(e); in.wsPid = n48::hw_d84_ws_pid(); in.nowUs = sk82_now_us();
	in.lastUnknownUs = __atomic_load_n(&gD84LastUnknownUs, __ATOMIC_SEQ_CST);
	in.progs = &navi48_d84_programs_in; in.progsCtx = nullptr;
	in.cgLo = cgLo; in.cgHi = cgHi; in.dirtyLo = dirtyLo; in.dirtyHi = dirtyHi;
	const uintptr_t me = (uintptr_t)current_thread();
	n48_d84_plan_out o {};
	IOLockLock(gD84Lock);
	in.mode = gCg84Mode;
	const int32_t ki = n48_d84_claim(&gD84T, &in, id, me, &o);                                  // (1) CLAIM
	IOLockUnlock(gD84Lock);
	if (ki < 0) return 0ull;
	D84Src src { static_cast<IOMemoryDescriptor *>(md), id->boff };
	const int rdOk = d84_read_src(&src, gD84T.scratch, id->bytes);                            // (2) READ, the lock dropped
	uint32_t act = 0u;
	IOLockLock(gD84Lock);
	if (!rdOk) {
		n48_d84_unclaim(&gD84T, ki, me);
		gD84T.st.full++; gD84T.st.readFail++; gD84T.st.cause[N48_D84_C_BIG]++;
	} else {
		act = n48_d84_decide(&gD84T, &w, &in, id, sn, ki, me, &o);                              // (3) DECIDE: c0, THEN the slots
	}
	if (act && o.kind == N48_D84_K_EST) __atomic_store_n(&gN48D84SrcThr, me, __ATOMIC_SEQ_CST);
	IOLockUnlock(gD84Lock);
	if (act && o.kind == N48_D84_K_DELTA) return (1ull << 63) | (o.ds << 32) | o.de;
	return 0ull;
}
void navi48_d84_result(uint32_t ok, uint64_t compared, uint64_t mismatched, uint64_t wBytes) {
	if (!gD84Lock) return;
	IOLockLock(gD84Lock);
	n48_d84_result(&gD84T, (uintptr_t)current_thread(), ok, compared, mismatched, wBytes);
	IOLockUnlock(gD84Lock);
}
void navi48_d84_census(uint32_t programs) {
	if (!gD84Lock) return;
	IOLockLock(gD84Lock);
	n48_d84_census(&gD84T, (uintptr_t)current_thread(), programs);
	IOLockUnlock(gD84Lock);
}
// MF-6: the probe's read-back batch (the probing thread still owns the pending record, so one probe at a time: a file-scope static).
static uint32_t gD84ProbeBuf[64];
// Returns the first differing offset, or ~0 when VRAM equals the shadow over the whole key (the lock dropped; the key is pending).
static __attribute__((noinline)) uint64_t d84_probe(const n48_d84_key *k) {
	for (uint64_t off = 0; off < k->id.bytes; off += 256u) {
		const uint32_t n = (uint32_t)((k->id.bytes - off >= 256u ? 256u : k->id.bytes - off) / 4u);
		if (!navi48_vram_read_mm(k->id.vram + off, gD84ProbeBuf, n)) return off;   // unreadable: treated as a mismatch
		const uint64_t d = n48_d84_probe_cmp(k->shadow, off, gD84ProbeBuf, n);
		if (d != ~0ull) return d;
	}
	return ~0ull;
}
// AFTER the copy's scope closed (navi48_cg_close_scope, after navi48_cg_close): the update, and the scratch's release. S1: the 32 KiB
// shadow copy runs with gD84Lock DROPPED (the key stays pending on this thread: nothing else reads or takes it meanwhile).
void navi48_d84_closed(uint64_t lo, uint64_t hi, bool wrote, bool failed, bool mismatch) {
	if (!gD84Lock) return;
	n48_d84_world w {};
	d84_world(&w);
	const uintptr_t me = (uintptr_t)current_thread();
	IOLockLock(gD84Lock);
	uint32_t go = 0u;
	// A scope of THIS thread that is not the pending copy's (never expected: the copy's writes are all inside its own scope) ends the
	// pending copy fail-safe: the key is invalidated and the scratch and the source redirect are released.
	if (gD84T.p.thr == me && (gD84T.p.lo != lo || gD84T.p.hi != hi)) n48_d84_abandon(&gD84T, me);
	else go = n48_d84_closed_begin(&gD84T, &w, me, lo, hi, wrote ? 1u : 0u, failed ? 1u : 0u, mismatch ? 1u : 0u);
	const uint32_t probeNow = go && gD84T.p.act && gD84T.p.kind == N48_D84_K_DELTA && n48_d84_probe_due(gD84T.st.deltaUpd);
	IOLockUnlock(gD84Lock);
	if (go) {
		n48_d84_shadow_copy(&gD84T);                                                             // the lock dropped
		uint64_t bad = ~0ull;
		const n48_d84_key *k = &gD84T.k[gD84T.p.key % N48_D84_KEYS];
		if (probeNow) bad = d84_probe(k);                                                        // MF-6
		IOLockLock(gD84Lock);
		if (probeNow) gD84T.st.probes++;
		const uint64_t probes = gD84T.st.probes, dup = gD84T.st.deltaUpd;
		(void)n48_d84_closed_end(&gD84T, me, bad != ~0ull ? 1u : 0u);
		if (bad != ~0ull) { gD84T.st.probeBad++; (void)n48_d84_bump_all(gD84T.k, N48_D84_KEYS); n48_d84_inval_all(&gD84T); }
		IOLockUnlock(gD84Lock);
		if (bad != ~0ull)
			N48LOG(N48_D84_PROBE_FMT, gD84T.p.key % N48_D84_KEYS, (unsigned long long)k->id.res, (unsigned long long)k->id.vram,
			       (unsigned long long)(k->id.vram + k->id.bytes), (unsigned long long)bad, (unsigned long long)probes,
			       (unsigned long long)dup);
	}
	IOLockLock(gD84Lock);
	if (!gD84T.p.thr && __atomic_load_n(&gN48D84SrcThr, __ATOMIC_SEQ_CST) == me)
		__atomic_store_n(&gN48D84SrcThr, (uintptr_t)0, __ATOMIC_SEQ_CST);
	IOLockUnlock(gD84Lock);
}
// The plan-time image (the scratch): owned by the pending copier from its G0 to its post-close; never freed.
const uint8_t *navi48_d84_scratch(void) { return gD84T.scratch; }
// ic_read's source for THIS thread's ON copy: resource bytes [resOff, resOff + take) of the scratch.
uint64_t navi48_d84_src(uint64_t resOff, uint8_t *dst, uint64_t take) {
	const uint8_t *s = gD84T.scratch;
	if (!s || resOff > N48_D84_MAX_BYTES || take > N48_D84_MAX_BYTES - resOff) return 0ull;
	memcpy(dst, s + resOff, (size_t)take);
	return take;
}
// S2: THE INVALIDATION PRODUCERS ARE LOCK-FREE - every non-FREE key's counter moves (n48_d84_bump_all); gD84Lock is never taken here.
static inline void d84_bump_all_counted(uint64_t *ctr) {
	const uint32_t moved = n48_d84_bump_all(gD84T.k, N48_D84_KEYS);
	if (ctr) __atomic_fetch_add(ctr, 1ull, __ATOMIC_RELAXED);
	if (moved) __atomic_fetch_add(&gD84T.st.bumps, (uint64_t)moved, __ATOMIC_RELAXED);
}
void navi48_d84_pageout(const void *res) { (void)res; d84_bump_all_counted(&gD84T.st.invalRes); }
void navi48_d84_unmap(uint64_t va, uint64_t size) { (void)va; (void)size; d84_bump_all_counted(&gD84T.st.invalUnmap); }
void navi48_d84_inval_all(void) { d84_bump_all_counted(&gD84T.st.invalAll); }
// A frame the COMMIT gate answered yes for (MF-2): its shader / UAV stores are not enumerated, so EVERY key moves (switch 82's
// unknown-write rule) and the 100 ms window starts (MF-1: the frame runs after the gate). Both modes (S2).
void navi48_d84_commit(void) {
	__atomic_store_n(&gD84LastUnknownUs, sk82_now_us() | 1ull, __ATOMIC_SEQ_CST);
	d84_bump_all_counted(&gD84T.st.commits);
}
// MF-1 / S3: an Apple SDMA ring submission or a client IB that runs un-NOPed. ON: every key moves and the 100 ms window starts. SHADOW:
// counted and the window stamped (the plan prices it as `quiet-window would`), no key moves.
void navi48_d84_unknown(void) {
	__atomic_store_n(&gD84LastUnknownUs, sk82_now_us() | 1ull, __ATOMIC_SEQ_CST);
	if (__atomic_load_n(&gCg84Mode, __ATOMIC_RELAXED) == N48_CG84_ON) d84_bump_all_counted(&gD84T.st.unknowns);
	else __atomic_fetch_add(&gD84T.st.unknowns, 1ull, __ATOMIC_RELAXED);
}

static bool d84_alloc() {
	if (__atomic_load_n(&gN48D84Live, __ATOMIC_ACQUIRE)) return true;
	const size_t poolB = (size_t)(N48_D84_KEYS + 1u) * N48_D84_MAX_BYTES;
	IOLock *l = IOLockAlloc();
	uint8_t *pool = static_cast<uint8_t *>(IOMalloc(poolB));
	if (!l || !pool) {
		if (l) IOLockFree(l);
		if (pool) IOFree(pool, poolB);
		return false;
	}
	memset(pool, 0, poolB);
	for (uint32_t i = 0; i < N48_D84_KEYS; i++) gD84T.k[i].shadow = pool + (size_t)i * N48_D84_MAX_BYTES;
	gD84T.scratch = pool + (size_t)N48_D84_KEYS * N48_D84_MAX_BYTES;
	gD84Pool = pool; gD84Lock = l;
	__atomic_store_n(&gN48D84Live, 1u, __ATOMIC_RELEASE);
	return true;
}
static n48_d84_stats gD84Rep {};   // the report's snapshot (verb thread only): a file-scope static, off the stack
static void cg84_report(const char *how) {
	n48_d84_stats &s = gD84Rep;
	s = n48_d84_stats {};
	const n48_cg84_stats c = gCg84S;
	uint32_t mode = gCg84Mode;
	uint32_t v = 0u, inv = 0u;
	if (gD84Lock) {
		IOLockLock(gD84Lock);
		s = gD84T.st; mode = gCg84Mode;
		for (uint32_t i = 0; i < N48_D84_KEYS; i++) { if (gD84T.k[i].state == N48_D84_S_VALID) v++; else if (gD84T.k[i].state) inv++; }
		IOLockUnlock(gD84Lock);
	}
	N48LOG(N48_CG84_FMT, mode, (unsigned long long)c.fine, (unsigned long long)c.admitted, (unsigned long long)c.refused,
	       (unsigned long long)c.fullNotes);
	N48LOG(N48_D84_FMT, N48_D84_ARGS(&s));
	// CG84.md item 8: under SHADOW the keys are "sampled trust" (the copies are 0.0.528's, their verify may be sampled)
	N48LOG(N48_D84_FMT3, (unsigned long long)s.unknowns, (unsigned long long)s.quiet, (unsigned long long)s.quietWould,
	       (unsigned long long)s.commits, (unsigned long long)s.foreign, (unsigned long long)s.deltaPrograms,
	       (unsigned long long)s.deltaUpd, (unsigned long long)s.probes, (unsigned long long)s.probeBad);
	N48LOG(N48_D84_FMT2, mode == N48_CG84_SHADOW ? "SHADOW(340) sampled-trust keys" : n48_cg84_mode_name(mode), how, (unsigned long long)s.considered, (unsigned long long)s.eligible,
	       (unsigned long long)s.wouldDelta, (unsigned long long)s.cause[N48_D84_C_BUSY], (unsigned long long)s.cause[N48_D84_C_STATE],
	       (unsigned long long)s.updated, (unsigned long long)s.rejected, (unsigned long long)s.invalAll, (unsigned long long)s.invalRes,
	       (unsigned long long)s.invalUnmap, (unsigned long long)s.invalCommit, (unsigned long long)s.bumps, v, inv, N48_D84_KEYS,
	       gD84Lock ? "allocated" : "not allocated");
}
// `gfxneuter 84 | M << 8` (AppleHardwareHook.cpp's selector computes the continuous-arm guard). M 1 SHADOW (340), M 2 OFF (596, the
// default and the boot value), M 3 ON (852); bare 84 reads; any other M is refused unchanged (st 11); a continuous arm refuses a
// change (st 5); a failed allocation refuses (st 12, stays OFF). The ONLY writer of gCg84Mode. Every change of mode resets the keys.
// It writes no register, no page table and nothing of Apple's.
uint32_t navi48_cg84_switch(uint32_t m, uint32_t contRefused, uint32_t *st) {
	const uint32_t want = n48_cg84_mode_of_m(m);
	const char *how = " - read only";
	if (contRefused) { *st = 5u; how = " - REFUSED: a continuous arm stands, unchanged"; }
	else if (want == N48_CG84_M_BAD) { *st = 11u; how = " - REFUSED (unknown M), unchanged"; }
	else if (want != N48_CG84_M_READ) {
		if (want != N48_CG84_OFF && !d84_alloc()) {
			*st = 12u; how = " - REFUSED: no memory, stays OFF";
		} else if (gD84Lock) {
			IOLockLock(gD84Lock);
			if (gCg84Mode != want) { n48_d84_reset(&gD84T); gCg84Mode = want; }
			IOLockUnlock(gD84Lock);
			how = " - CHANGED BY THIS VERB";
		} else {
			how = " - CHANGED BY THIS VERB";   // OFF, never allocated: nothing to reset
		}
	}
	cg84_report(how);
	return gCg84Mode;
}

// 0.0.435 review fix — `opened` counts EVERY open, tracked or untracked (an untracked copy still opens; only the
// slot claim fails), so it stays in step with `closed`, which already counted both.
// Every gCgStats counter is incremented with __atomic_fetch_add, RELAXED (this
// struct's fields are report-only counters, like gMmPrioStats; RELAXED is enough because nothing branches on the
// ORDER two increments become visible in, only their eventual value, and navi48_cg_snapshot below reads them back
// with __atomic_load_n rather than trusting a plain struct copy to see a consistent snapshot across threads).
// (CG84.md items 7-8) the switch-84 instrument range of THIS thread's pending residency copy, when [lo, hi) is
// the scope that copy planned (the would-be delta under SHADOW, the delta itself under ON); 0/0 otherwise. The pending record was
// written under gD84Lock by the same thread, before this open. noinline: navi48_cg_open's frame carries none of it.
static __attribute__((noinline)) void d84_open_range(uint64_t lo, uint64_t hi, uint64_t *dlo, uint64_t *dhi) {
	const n48_d84_pend *p = &gD84T.p;
	if (p->thr && p->thr == (uintptr_t)current_thread() && p->lo == lo && p->hi == hi) { *dlo = p->dlo; *dhi = p->dhi; }
}
// ... and the invalidation (item 7): every held key this open overlaps moves, AFTER the slot (or the untracked count) is published
//, except the key whose pending copier is this thread. Lock-free.
static __attribute__((noinline)) void d84_open_bump(uint64_t lo, uint64_t hi) {
	const uint32_t moved = n48_d84_bump(gD84T.k, N48_D84_KEYS, lo, hi, (uintptr_t)current_thread());
	if (moved) __atomic_fetch_add(&gD84T.st.bumps, (uint64_t)moved, __ATOMIC_RELAXED);
}
int32_t navi48_cg_open(uint64_t lo, uint64_t hi) {
	// (gfx_wc98.h) a copy scope opens = a remap may be in flight until its close (every residency copy and every
	// MM-window write, the keystone's root[511] writes included, is inside one). First, before the slot is published.
	n48_wc_enter(&gN48WcGen, N48_WC_B_CG_OPEN);
	// The owner every open publishes is THIS thread - current_thread(), the kext's own
	// identity for "who may treat this slot as already scoping their own write" (n48_cg_slot_contains, below).
	// + the switch-84 instrument range (0/0 unless this thread's residency copy planned this scope).
	uint64_t dlo = 0ull, dhi = 0ull;
	if (gN48D84Live) d84_open_range(lo, hi, &dlo, &dhi);
	const int32_t slot = n48_cg_slot_open_d(gCgSlots, N48_CG_SLOTS, lo, hi, (uintptr_t)current_thread(), dlo, dhi);
	__atomic_fetch_add(&gCgStats.opened, 1ull, __ATOMIC_RELAXED);
	// (SKIP82.md item 3; gfx_sk82.h DEVIATION D1) the write counters, AFTER the slot (or, untracked, the
	// untracked count) is published open and BEFORE this scope's first write - so a write in progress is always visible to switch
	// 82 as an open scope or a moved counter. ONE load while switch 82 was never ON (the array does not exist).
	uint32_t *const sk82 = __atomic_load_n(&gSk82Cnt, __ATOMIC_ACQUIRE);
	if (slot < 0) {
		__atomic_fetch_add(&gCgUntracked, 1u, __ATOMIC_SEQ_CST);
		if (sk82) { n48_sk82_bump(sk82, gSk82Nb, &gSk82Every, lo, hi); __atomic_fetch_add(&gSk82Every, 1ull, __ATOMIC_SEQ_CST); }
		__atomic_fetch_add(&gCgStats.untracked, 1ull, __ATOMIC_RELAXED);
		// UNTRACKED COPIES LEAVE A MATCH-ALL TRAIL. No slot could be claimed to name
		// this copy's own range, so a reader has nothing to compare against unless this open still publishes
		// SOMETHING: push a BEGIN over the widest possible range, [0, ~0ull), so any reader window whose own check
		// runs while this copy is open refuses no matter what it reads - the same fail-closed answer the slot-scan
		// UNTRACKED short-circuit already gives n48_cg_check, now also true of the RING path.
		n48_cg_ring_push_o(&gCgRing, N48_CG_EV_BEGIN, ~0u, 0ull, ~0ull, (uintptr_t)current_thread());   // + owner
		if (gN48D84Live) d84_open_bump(lo, hi);   // After the untracked count is published
		return -1;
	}
	if (sk82) n48_sk82_bump(sk82, gSk82Nb, &gSk82Every, lo, hi);
	if (gN48D84Live) d84_open_bump(lo, hi);   // (CG84.md item 7) after the slot is published, before any write
	// (CG84.md item 8) BEGIN carries the instrument range, written before the stamp.
	n48_cg_ring_push_od(&gCgRing, N48_CG_EV_BEGIN, (uint32_t)slot, lo, hi, (uintptr_t)current_thread(), dlo, dhi);
	return slot;
}

// 0.0.435 review fix — `wrote`: false only for the switch-39 phantom scope (navi48_cg_phantom_scope below), which
// writes nothing by construction. The poison decision itself is gfx_copyguard.h's n48_cg_close_poison (pure): a
// wrote=false close must neither mark nor clear a poison row, because "clear" would wrongly vouch for a range this
// scope never touched - a page a FAILED copy half-wrote earlier would be trusted again for free.
void navi48_cg_close(int32_t slot, uint64_t lo, uint64_t hi, bool wrote, bool failed, bool mismatch) {
	if (slot < 0) {
		// END BEFORE THE DECREMENT, mirroring the tracked path's END-before-seq-even
		// rule just below (n48_cg_check's own comment has the race that order closes: a reader whose load of
		// gCgUntracked lands after this decrement, but before the END push, would see neither the untracked count
		// NOR this copy's own event in the ring - the exact gap "an untracked copy leaves no BEGIN/END"
		// warned about, now reopened at CLOSE instead of OPEN). Push the matching END for the match-all BEGIN this
		// copy's OPEN pushed FIRST, then decrement.
		n48_cg_ring_push_o(&gCgRing, N48_CG_EV_END, ~0u, 0ull, ~0ull, (uintptr_t)current_thread());   // + owner
		// An untracked copy must poison its own range on failure/mismatch exactly as
		// a tracked one does — no slot was ever free to tell the poison table what happened over [lo, hi), so
		// without this call a failed or mismatched UNTRACKED copy would leave nothing behind for a later reader's
		// poison check to see, silently trusting VRAM it never verified.
		n48_cg_close_poison(&gCgPoison, lo, hi, wrote ? 1 : 0, failed ? 1 : 0, mismatch ? 1 : 0);
		if (wrote && (failed || mismatch)) __atomic_fetch_add(&gCgStats.poisoned, 1ull, __ATOMIC_RELAXED);
		__atomic_fetch_sub(&gCgUntracked, 1u, __ATOMIC_SEQ_CST);
		__atomic_fetch_add(&gCgStats.closed, 1ull, __ATOMIC_RELAXED);
		n48_wc_leave(&gN48WcGen, N48_WC_B_CG_END);   // The copy-guard END, after the untracked count falls
		return;
	}
	// END before the slot is published closed (below): a reader whose ring-position load lands after this push,
	// but before n48_cg_slot_close runs, must still see this copy in the ring even though the slot scan can no
	// longer find it odd (gfx_copyguard.h's n48_cg_check comment has the race this order closes).
	// (CG84.md item 8) END carries the slot's instrument range (written before the stamp).
	n48_cg_ring_push_od(&gCgRing, N48_CG_EV_END, (uint32_t)slot, lo, hi, (uintptr_t)current_thread(),
	                    __atomic_load_n(&gCgSlots[slot].dlo, __ATOMIC_SEQ_CST), __atomic_load_n(&gCgSlots[slot].dhi, __ATOMIC_SEQ_CST));
	n48_cg_close_poison(&gCgPoison, lo, hi, wrote ? 1 : 0, failed ? 1 : 0, mismatch ? 1 : 0);
	if (wrote && (failed || mismatch)) __atomic_fetch_add(&gCgStats.poisoned, 1ull, __ATOMIC_RELAXED);
	n48_cg_slot_close(gCgSlots, slot);
	__atomic_fetch_add(&gCgStats.closed, 1ull, __ATOMIC_RELAXED);
	n48_wc_leave(&gN48WcGen, N48_WC_B_CG_END);   // The copy-guard END, after the slot is published closed
}

void navi48_cg_seg_begin(void) {
	gCg84S.fullNotes += gCgSegRec.nfull;   // The previous pass's whole-page notes (instrument)
	n48_cg_pagerec_reset(&gCgSegRec);
	gCgSegSince = n48_cg_ring_mark(&gCgRing);
	gCgSegRec.cur_since = gCgSegSince;   // Every page's since is the pass mark until a switch-78 redo re-bases
	// (CG84.md item 3) switch 84 LATCHED for the pass - `fine` (the counted check tests granules) only under ON.
	const uint32_t m84 = gCg84Mode;
	gCgSegRec.m84 = m84;
	gCgSegRec.fine = n48_cg84_fine_of(m84);
}

n48_cg_pagerec *navi48_cg_active_recorder(void) { return &gCgSegRec; }

// (design "2. M") the per-pass program-identity
// memo's own validity reads (AppleHardwareHook.cpp's gfx_pgmid.h n48_pm_lookup/n48_pm_store callers): the ring's
// live position, and a poison-overlap answer for one page, both thin wraps of this file's own gCgRing/gCgPoison.
uint64_t navi48_cg_ring_mark_now(void) { return n48_cg_ring_mark(&gCgRing); }
int navi48_cg_poison_overlaps_page(uint64_t page) { return n48_cg_poison_overlaps(&gCgPoison, page, page + 4096ull); }

// 0.0.435 review fix — no per-refusal `inFlight++` here any more: it duplicated `refused[N48_CG_IN_FLIGHT]` and
// could never fall back to 0 once every scope closed. The report's "in flight" field is the LIVE count, computed
// fresh at snapshot time below (n48_cg_live_open), never accumulated.
// The SAME counted check, through n48_cg_check_ex (identical while per_page is 0), keeping what refused
// in gCgLastWhy for the per-refusal line (navi48_cg_last_why). Still the ONLY admit of a segment.
static n48_cg_why gCgLastWhy {};
// (CG84.md item 8) THE UNCOUNTED OTHER ANSWER, after the counted check. SHADOW: the fine check over the
// would-be deltas (`used` 1) - what ON would have decided; ON: the page check (`fine` 0) - what 0.0.528 would have decided over
// the same (delta) scopes. Neither changes `r`, a counter of gCgStats, gCgLastWhy or the recorder. noinline (the pass's frame).
static n48_cg_why gCg84Why {};
static __attribute__((noinline)) void cg84_instrument(uint32_t r, uint32_t untracked) {
	const uint32_t m = gCgSegRec.m84;
	if (m == N48_CG84_SHADOW) {
		const uint32_t rf = n48_cg_check_fx(&gCgSegRec, 1u, 1u, &gCgPoison, gCgSlots, N48_CG_SLOTS, &gCgRing, gCgSegSince, untracked,
		                                    &gCg84Why);
		n48_cg84_note(&gCg84S, r, rf);
	} else if (m == N48_CG84_ON) {
		const uint32_t rp = n48_cg_check_fx(&gCgSegRec, 0u, 0u, &gCgPoison, gCgSlots, N48_CG_SLOTS, &gCgRing, gCgSegSince, untracked,
		                                    &gCg84Why);
		n48_cg84_note(&gCg84S, rp, r);
	}
}
uint32_t navi48_cg_seg_check(void) {
	uint64_t pfC = 0ull;   // (switch 96, T4) this check's time; OFF one load, no clock
	if (__atomic_load_n(&gN48Pf540On, __ATOMIC_RELAXED)) clock_get_uptime(&pfC);
	const uint32_t untracked = __atomic_load_n(&gCgUntracked, __ATOMIC_SEQ_CST);
	const uint32_t r = n48_cg_check_ex(&gCgSegRec, &gCgPoison, gCgSlots, N48_CG_SLOTS, &gCgRing, gCgSegSince, untracked,
	                                   &gCgLastWhy);
	__atomic_fetch_add(&gCgStats.checked, 1ull, __ATOMIC_RELAXED);
	if (r != N48_CG_OK && r < N48_CG_REASONS) __atomic_fetch_add(&gCgStats.refused[r], 1ull, __ATOMIC_RELAXED);
	if (gCgSegRec.m84 == N48_CG84_SHADOW || gCgSegRec.m84 == N48_CG84_ON) cg84_instrument(r, untracked);
	if (pfC) pf540_cg_note(pfC);
	return r;
}
const n48_cg_why *navi48_cg_last_why(void) { return &gCgLastWhy; }
// (switch 78) THE REDO's ACCESSORS. The PEEK is the same check, UNCOUNTED, into the caller's `why`: it
// decides only whether a redo is worth trying, never admits (the counted navi48_cg_seg_check above stays the only admit).
uint32_t navi48_cg_seg_peek(n48_cg_why *why) {
	const uint32_t untracked = __atomic_load_n(&gCgUntracked, __ATOMIC_SEQ_CST);
	return n48_cg_check_ex(&gCgSegRec, &gCgPoison, gCgSlots, N48_CG_SLOTS, &gCgRing, gCgSegSince, untracked, why);
}
uint32_t navi48_cg_rec_count(void) { return gCgSegRec.n; }
uint64_t navi48_cg_pass_since(void) { return gCgSegSince; }
const n48_cg_ring *navi48_cg_ring_ptr(void) { return &gCgRing; }
// Does any recorded page overlap an open (or torn) slot right now? The IN_FLIGHT wait's poll.
// (CG84.md item 3) stays PAGE-level - over the recorded pages and, under a fine pass, the census pages too.
int navi48_cg_rec_inflight(void) {
	for (uint32_t i = 0; i < gCgSegRec.n && i < N48_CG_REC_PAGES; i++)
		if (n48_cg_slot_scan(gCgSlots, N48_CG_SLOTS, gCgSegRec.page[i], gCgSegRec.page[i] + 4096ull) != N48_CG_SLOT_NONE)
			return 1;
	if (gCgSegRec.fine)
		for (uint32_t j = 0; j < gCgSegRec.xn && j < N48_CG_XPAGES; j++)
			if (n48_cg_slot_scan(gCgSlots, N48_CG_SLOTS, gCgSegRec.xpg[j], gCgSegRec.xpg[j] + 4096ull) != N48_CG_SLOT_NONE)
				return 1;
	return 0;
}

// Every field read with __atomic_load_n, RELAXED (matching the RELAXED stores
// above): a plain `*out = gCgStats` struct copy is not what any of the increments above use to WRITE these fields
// any more, so reading it back the same informal way would no longer be the honest mirror of the real counters
// that every other snapshot in this file (e.g. navi48_mm_prio_snapshot) already is.
void navi48_cg_snapshot(n48_cg_stats *out) {
	if (!out) return;
	out->opened    = __atomic_load_n(&gCgStats.opened,    __ATOMIC_RELAXED);
	out->closed    = __atomic_load_n(&gCgStats.closed,    __ATOMIC_RELAXED);
	out->poisoned  = __atomic_load_n(&gCgStats.poisoned,  __ATOMIC_RELAXED);
	out->untracked = __atomic_load_n(&gCgStats.untracked, __ATOMIC_RELAXED);
	out->unscoped  = __atomic_load_n(&gCgStats.unscoped,  __ATOMIC_RELAXED);
	out->checked   = __atomic_load_n(&gCgStats.checked,   __ATOMIC_RELAXED);
	for (uint32_t i = 0; i < N48_CG_REASONS; i++)
		out->refused[i] = __atomic_load_n(&gCgStats.refused[i], __ATOMIC_RELAXED);
	out->inFlight = n48_cg_live_open(gCgSlots, N48_CG_SLOTS, __atomic_load_n(&gCgUntracked, __ATOMIC_SEQ_CST));
}

// `accel gfxneuter 39 | 1 << 8`: THE POSITIVE CONTROL. Opens one scope over the whole of measured VRAM,
// holds it 2 s writing nothing, then closes it. Blocking (an explicit verb call only, never a per-frame path):
// during the hold, every reader check whose recorded pages fall inside VRAM sees the slot odd and overlapping, so
// it refuses IN_FLIGHT; the moment this returns, the scope is closed and refusals go back to baseline. "Confirm
// free by census" - the whole point is that this needs no cooperating writer at all to prove the check is wired.
// 0.0.435 review fix — `wrote = false`: this scope writes nothing, so its close must never touch poison (see
// Navi48CopyScope's `wrote` parameter and n48_cg_close_poison above).
void navi48_cg_phantom_scope(void) {
	const uint64_t hi = gBringup.dev ? gBringup.dev->vramSizeBytes : 0ull;
	Navi48CopyScope scope(0ull, hi, /*wrote=*/false);
	uint64_t t0 = 0ull, now = 0ull, elapsedUs = 0ull;
	clock_get_uptime(&t0);
	while (elapsedUs < 2000000ull) {
		IODelay(1000);
		clock_get_uptime(&now);
		absolutetime_to_nanoseconds(now - t0, &elapsedUs);
		elapsedUs /= 1000ull;
	}
}

// The REAL GART aperture this driver programmed, for Navi48Ttl to report to
// Apple's accelerator.
//
// This exists because getNonLocalMemoryInfo used to invent an aperture — base =
// vramMcBase + vramSizeBytes, size = the accelerator's own 1 GiB limit — on the
// reasoning that "we do not manage a GART on Apple's behalf". We do manage one,
// and Apple believed the invented numbers: measured, it placed its
// SDMA ring at 0x83fb220000 and its command buffers at 0x83fb8001xx, both inside
// the invented range and both outside the GART we actually programmed
// (ALIGN(vram_end+1, 4 GiB), 256 MiB). Nothing maps those addresses, so the ring
// could never be fetched. Report what is really there instead.
// Mirror one of Apple's GART mappings into OUR page table, in GFX12 PTE format.
//
// Apple programs its own GART page table in GFX10 format and expects its own
// register writes to install it — writes this driver blocks, because those
// offsets are wrong on gfx12. So Apple's mappings never reach hardware. This
// writes the same virtual-to-physical mapping into the page table the GPU is
// actually walking.
//
// gartAddr is an absolute GART MC address (what Apple hands out); gmc_bind_at
// wants an offset within the aperture.
bool navi48_gart_bind_at(uint64_t gartAddr, uint64_t busAddr, uint64_t sizeBytes) {
	if (!gBringup.gfxhubReady || !gBringup.dev) return false;
	const uint64_t start = gBringup.gmc.gart_start;
	if (gartAddr < start) return false;
	return amdgpu::gmc_bind_at(*gBringup.dev, gBringup.gmc,
	                           gartAddr - start, busAddr, sizeBytes) == kIOReturnSuccess;
}

// Read one GART PTE back out of our own GFX12 page table.
//
// step 2: "in range" and "resident" are different questions. The packets
// Apple wrote all point inside the GART aperture, but that says nothing about
// whether the page is actually mapped in OUR table -- the sync only binds
// entries Apple marked valid, and it binds them scattered across a 65536-entry
// array. An IB page that is in range but not resident means the engine walks a
// translation that does not exist.
//
// The page table lives in VRAM at gmc.gart_pt_vram_offset, 8 bytes per entry,
// indexed by (gartAddr - gart_start) / 4096. Reads go through the same BAR0
// aperture the write path uses. This reads only; it maps nothing.
bool navi48_gart_read_pte(uint64_t gartAddr, uint64_t &pteOut) {
	if (!gBringup.gfxhubReady || !gBringup.dev) return false;
	const auto &gmc = gBringup.gmc;
	if (gmc.gart_pt_bus == 0 || gmc.gart_size == 0)  return false;
	const uint64_t start = gmc.gart_start;
	if (gartAddr < start || gartAddr >= start + gmc.gart_size) return false;

	const uint64_t idx = (gartAddr - start) / 4096ULL;
	const uint64_t off = gmc.gart_pt_vram_offset + idx * 8ULL;
	const auto &dev = *gBringup.dev;
	if (!dev.bar0 || off + 8 > dev.bar0Size) return false;

	const volatile uint32_t *p =
	    reinterpret_cast<const volatile uint32_t *>(dev.bar0 + off);
	const uint32_t lo = p[0], hi = p[1];
	pteOut = ((uint64_t)hi << 32) | lo;
	return true;
}

// Point SDMA1 QUEUE1 at a ring somebody else owns.
//
// enable_ring MUST be false until the ring has been dumped, decoded, and every
// embedded address proven RESIDENT. With RB_ENABLE=0 the engine
// fetches nothing, so this is inert with respect to silicon.
//
// doorbell_index is in QWORD units and ALREADY SHIFTED: sdma_v7_0.cpp:297 sets
// inst.doorbell_index = doorbell.index.sdma_engine[i] << 1, and that same value
// feeds both DOORBELL_OFFSET and the BAR2 write at doorbell_index * 8.'s
// free indices 0x10B..0x113 are in the UNSHIFTED sdma_engine[] space, so the
// caller must pass (0x10B << 1) = 0x216 -- clear of our SDMA1 QUEUE0 at 0x214
// and of SDMA2 at 0x228. Passing the unshifted value programs the wrong doorbell.
// Read a GART range that may SPAN PAGES.
//
// navi48_gart_read_page refuses cross-page reads on purpose: GART pages need not
// be physically contiguous, so each one needs its own PTE resolved. That is
// correct, but it made the IB walker abort — Apple's IB at 0x8400800f20 is 768
// dwords starting at page offset 0xf20, so it ends at 0x1b20, inside the NEXT
// page. The walker hit the refusal, took its `return 0` path, and never reached
// the IB after it.
//
// This loops page by page, so every page's PTE is resolved and residency-checked
// individually. Same guarantees as the single-page helper, just applied N times.
// The cap was 8192 bytes, below Apple's 2240-dword page-map IB (8960 bytes). The loop
// resolves and residency-checks every page on its own, so the length bound only has to cover the SDMA IB cap.
bool navi48_gart_read_range(uint64_t gartAddr, void *dst, uint32_t len) {
	if (!dst || len == 0 || len > 65536) return false;
	uint8_t *out = static_cast<uint8_t *>(dst);
	uint32_t done = 0;
	while (done < len) {
		const uint64_t a   = gartAddr + done;
		const uint32_t off = (uint32_t)(a & 0xFFF);
		uint32_t chunk     = 4096u - off;
		if (chunk > len - done) chunk = len - done;
		if (!navi48_gart_read_page(a, out + done, chunk)) {
			N48LOG("gart-read-range: page %#llx of range %#llx+%u failed",
			       (unsigned long long)(a & ~0xFFFULL),
			       (unsigned long long)gartAddr, len);
			return false;
		}
		done += chunk;
	}
	return true;
}

// ---- 0.0.178 "gfxmap" ----------------------------------------------------
//
// Our kernel GFX queue's doorbell DWORD index. cp_v12_0.cpp:2348 sets it from
// dev.doorbell.index.gfx_ring0, which the upstream Navi10 map puts at 0x8B
// (139); `navi48test info` prints the same number ("GFX ring doorbell 139"), so
// this is a read of the live value, not a constant.
//
// NOTE FOR ANYONE WORKING FROM OLDER NOTES: the bring-up logs say
// "map_gfx_kgq_mes: ... doorbell=0". Those runs were the LEGACY map
// (doorbell_init printed max_idx=512 = 0x200, the legacy max_assignment), where
// gfx_ring0 IS 0. With the default upstream map it is 139, and the r1
// transcript confirms 139 on the machine as it boots today.
bool navi48_kgq_doorbell_index(uint32_t &indexOut) {
	if (!gBringup.dev || !gBringup.cp.inited) return false;
	indexOut = gBringup.cp.doorbell_index;
	return true;
}

// The REAL BAR2 doorbell dword for a DWORD index.
//
// cp_kick_doorbell writes at BAR2 + doorbell_index * kCPDoorbellStride, and
// kCPDoorbellStride is 4 (amdgpu_cp.h:554 — "dword-indexed aperture"), so the
// byte offset is index * 4 and the CP samples the 64-bit pair that starts there.
// That is the word Apple's writeTail has to store into for the doorbell to
// reach the queue the MES mapped.
//
// The refusals are the point: never hand out a doorbell one of OUR engines is
// listening on (amdgpu_doorbell.cpp's map: MES ring0/ring1, the aggregated
// block, SDMA's qword-indexed range, IH), because two owners on one doorbell is
// silent corruption rather than an error.
bool navi48_doorbell_dword_ptr(uint32_t index, void **ptrOut, uint64_t *byteOffOut) {
	if (ptrOut) *ptrOut = nullptr;
	if (byteOffOut) *byteOffOut = 0;
	if (!gBringup.dev || !gBringup.dev->bar2) return false;
	const auto &dev = *gBringup.dev;
	const auto &ix  = dev.doorbell.index;
	const uint64_t off = (uint64_t)index * 4ull;
	if (off + 8 > dev.bar2Size) {
		N48LOG("doorbell-ptr: dword index %u (byte %#llx) is outside the %llu KiB "
		       "BAR2 aperture - REFUSING", index, (unsigned long long)off,
		       (unsigned long long)(dev.bar2Size >> 10));
		return false;
	}
	const bool reserved =
		index == ix.mes_ring0 || index == ix.mes_ring1 || index == ix.ih ||
		index == ix.kiq || index == ix.hiq || index == ix.diq ||
		(index >= ix.mec_ring[0] && index <= ix.mec_ring[7]) ||
		(ix.aligned && !ix.legacy_map && n48dbal::owns(index, ix.kiq, ix.mes_ring1)) ||   // not the graphics ring's: gfxmap hands that one out on purpose
		(index >= ix.mes_aggregated[0] && index <= ix.mes_aggregated[4] + 1) ||
		(index >= (ix.sdma_engine[0] << 1));
	if (reserved) {
		N48LOG("doorbell-ptr: dword index %u belongs to one of OUR engines "
		       "(kiq %#x hiq %#x diq %#x mec %#x..%#x mes %#x/%#x ih %#x "
		       "aggregated %#x.. sdma %#x..) - REFUSING to hand it to Apple",
		       index, ix.kiq, ix.hiq, ix.diq, ix.mec_ring[0], ix.mec_ring[7],
		       ix.mes_ring0, ix.mes_ring1, ix.ih, ix.mes_aggregated[0],
		       ix.sdma_engine[0] << 1);
		return false;
	}
	if (ptrOut) *ptrOut = (void *)(dev.bar2 + off);
	if (byteOffOut) *byteOffOut = off;
	return true;
}

bool navi48_hdp_flush_now(void) {
	if (!gBringup.dev) return false;
	amdgpu::sysmem_wmb();
	amdgpu::amdgpu_hdp_flush(*gBringup.dev);
	return true;
}

// Clear-state buffer for TTL slot 13 (queryCSBInfo). Apple's AMDHardware::initHWInfo
// stores what we return at hw+0x2c4 (address) / hw+0x2c0 (size), and
// AMDPM4HWChannel::performClearState (0xbe16734) submits it as an INDIRECT_BUFFER
// with dw3 = (size_dw & 0xfffff) | 0x80000000 (review. Until 0.0.181
// slot 13 returned 0/0, so Apple submitted a 0-dword IB at GPU address 0 and the CP
// stalled at ring dword 6. This publishes ONE GART page holding
// 16 one-dword NOPs (0xffff1000, the padding encoding Apple's own ring uses) and
// reports 64 bytes. It is a CP-executable no-op, not the RLC clear-state blob:
// gfx12's rlc clear_state is a register list, not PM4, and must never be handed
// to slot 13 as-is. Bound once per boot; the binding is kept for the kext lifetime.
static amdgpu::SysMem gCsbMem {};
static uint64_t       gCsbMc        = 0;
static bool           gCsbPublished = false;
bool navi48_csb_publish(uint64_t *mcOut, uint32_t *sizeOut) {
	if (mcOut) *mcOut = 0;
	if (sizeOut) *sizeOut = 0;
	if (!gBringup.dev || !gBringup.gfxhubReady) {
		N48LOG("csb: GART not ready - publishing nothing");
		return false;
	}
	if (!gCsbPublished) {
		// Bind through the GMC bump allocator, NOT gart_bind_sysmem. The latter
		// hands out GART offset 0 = MC 0x8400000000, which is Apple's write-back page;
		// r6 measured Apple submitting exactly that address and the CP stalling on it.
		// gmc_bind_existing takes the next bump offset, which navi48-gart-high=1 puts
		// in the high region clear of Apple's pages (the MQD at 0x840fc04000 lives there).
		kern_return_t kr = amdgpu::sysmem_alloc(gCsbMem, 4096, 4096);
		if (kr != KERN_SUCCESS || !gCsbMem.valid()) {
			N48LOG("csb: sysmem_alloc failed (%d) - publishing nothing", (int)kr);
			return false;
		}
		kr = amdgpu::gmc_bind_existing(*gBringup.dev, gBringup.gmc, gCsbMem.bus, 4096, &gCsbMc);
		if (kr != KERN_SUCCESS || gCsbMc == 0) {
			N48LOG("csb: gmc_bind_existing failed (%d) - publishing nothing", (int)kr);
			return false;
		}
		if ((gCsbMc & 0xfffffULL) == 0 && gCsbMc == gBringup.gmc.gart_start) {
			N48LOG("csb: bump handed out GART page 0 (%#llx) - that is Apple's write-back page, REFUSING",
			       (unsigned long long)gCsbMc);
			return false;
		}
		volatile uint32_t *d = static_cast<volatile uint32_t *>(gCsbMem.cpu);
		for (uint32_t i = 0; i < 1024; i++) d[i] = 0xffff1000u;   // 1-dword NOP padding, whole page
		amdgpu::sysmem_wmb();
		amdgpu::amdgpu_hdp_flush(*gBringup.dev);
		gCsbPublished = true;
		N48LOG("csb: published a 16-dword NOP IB at GART MC %#llx (cpu %p, page of 0xffff1000) - "
		       "expect Apple's clear-state INDIRECT_BUFFER dw1/dw2 = that address and dw3 = 0x80000010",
		       (unsigned long long)gCsbMc, gCsbMem.cpu);
	}
	if (mcOut) *mcOut = gCsbMc;
	if (sizeOut) *sizeOut = 64;
	return true;
}

// What the render drain's arm-time walk needs to identify performClearState's IB as OURS - the page's
// MC address, the size we reported, and our own mapping of it. Read-only; it never allocates, binds or publishes.
bool navi48_csb_peek(uint64_t *mcOut, uint32_t *sizeOut, const volatile uint32_t **cpuOut, uint32_t *pageDwordsOut) {
	if (mcOut) *mcOut = 0;
	if (sizeOut) *sizeOut = 0;
	if (cpuOut) *cpuOut = nullptr;
	if (pageDwordsOut) *pageDwordsOut = 0;
	if (!gCsbPublished || !gCsbMem.valid() || !gCsbMc) return false;
	if (mcOut) *mcOut = gCsbMc;
	if (sizeOut) *sizeOut = 64;
	if (cpuOut) *cpuOut = static_cast<const volatile uint32_t *>(gCsbMem.cpu);
	if (pageDwordsOut) *pageDwordsOut = 1024;   // the whole 4 KiB page was filled with 0xffff1000 at publish
	return true;
}

// RULE E1's clause 2, half one — PROVE THE PAGE IS OURS IN HARDWARE.
//
// navi48_csb_peek says what the kext BELIEVES it published. It reads the kext's own variables, so it would keep saying
// the same thing if the GPU's page table had been repointed at somebody else's page underneath us. This reads the GART
// PTE the GPU will actually walk for that MC address, straight back out of the page table in VRAM, and reports it
// beside the value gmc_bind_existing wrote: our own DMA bus address, page-aligned, plus PTEFlags::SYSMEM_RW. If the two
// are equal, the address the CP fetches the clear-state IB from is the page this kext filled with NOPs.
//
// READ-ONLY: it writes no register, no PTE and no VRAM byte. The page table lives in VRAM at gart_pt_vram_offset; the
// BAR0 aperture covers the first 256 MiB of a 16 GiB card, so anything past it goes through the MM_INDEX window, which
// is the same path gmc_pdb0_build already reads with.
bool navi48_csb_pte_read(uint64_t *pteOut, uint64_t *wantOut) {
	if (pteOut) *pteOut = 0;
	if (wantOut) *wantOut = 0;
	if (!gBringup.dev || !gCsbPublished || !gCsbMem.valid() || !gCsbMc) return false;
	const amdgpu::GMCContext &gmc = gBringup.gmc;
	if (!gmc.inited || gmc.gart_pt_bus == 0 || gmc.gart_start == 0) return false;
	if (gCsbMc < gmc.gart_start || gCsbMc >= gmc.gart_start + gmc.gart_size) return false;
	const uint64_t gartOffset = gCsbMc - gmc.gart_start;
	if ((gartOffset & (amdgpu::kAMDGPUGPUPageSize - 1)) != 0) return false;
	const uint64_t pteIdx = gartOffset / amdgpu::kAMDGPUGPUPageSize;
	const uint64_t pteAt  = gmc.gart_pt_vram_offset + pteIdx * 8ULL;
	if (gmc.gart_pt_size && pteIdx * 8ULL + 8ULL > gmc.gart_pt_size) return false;
	uint64_t pte = 0;
	if (gBringup.dev->bar0 && pteAt + 8 <= gBringup.dev->bar0Size) {
		pte = amdgpu::RBAR0_64(*gBringup.dev, pteAt);
	} else {
		const uint32_t lo = amdgpu::RVRAM32_via_mm(*gBringup.dev, pteAt);
		const uint32_t hi = amdgpu::RVRAM32_via_mm(*gBringup.dev, pteAt + 4);
		pte = ((uint64_t)hi << 32) | lo;
	}
	if (pte == ~0ULL) return false;   // an unreadable aperture reads all-ones; that must never pass as a match
	const uint64_t want = (gCsbMem.bus & ~((uint64_t)0xFFFULL)) | amdgpu::PTEFlags::SYSMEM_RW;
	if (pteOut) *pteOut = pte;
	if (wantOut) *wantOut = want;
	return true;
}

bool navi48_gfx_remove_queue(uint32_t doorbellIndex, int32_t &krOut) {
	krOut = kIOReturnNotReady;
	if (!gBringup.dev) return false;
	if (!gBringup.mes.pipe[0].inited || !gBringup.mes.pipe[0].enabled) {
		N48LOG("gfx-remove: the MES SCHED pipe is not running - REFUSING");
		return false;
	}
	const kern_return_t r = amdgpu::mes_remove_hw_queue(
		*gBringup.dev, gBringup.mes, amdgpu::kMESQueueType_GFX,
		/*pipe_id=*/0, /*queue_id=*/0, doorbellIndex);
	krOut = (int32_t)r;
	gBringup.kgqMapped   = false;
	gBringup.cp.kgq_mapped = false;
	N48LOG("gfx-remove: MES REMOVE_QUEUE(GFX pipe0 queue0 doorbell=%u) %s (%#x)",
	       doorbellIndex, r == kIOReturnSuccess ? "ACKED" : "NOT acked", r);
	return r == kIOReturnSuccess;
}

// The GFX takeover, end to end. Every step is refusable and every refusal names
// itself in `failStep` as well as in the log, because rule 14 says the result
// must survive a log flood.
bool navi48_gfx_takeover(Navi48GfxTakeover &t) {
	t.failStep = 1;
	if (!gBringup.dev || !gBringup.gfxhubReady) {
		N48LOG("gfx-takeover: no device, or the GFXHUB GART is not up - REFUSING");
		return false;
	}
	if (!gBringup.cp.inited || !gBringup.cp.mqd_cpu || gBringup.cp.mqd_bus == 0) {
		N48LOG("gfx-takeover: the CP has no MQD buffer - REFUSING");
		return false;
	}
	if (!gBringup.mes.pipe[0].inited || !gBringup.mes.pipe[0].enabled) {
		N48LOG("gfx-takeover: the MES SCHED pipe is not running; only the MES can "
		       "map a GFX12 kernel GFX queue - REFUSING");
		return false;
	}

	// (1) PRECONDITION: every page of Apple's ring, its wptr write-back and its
	//     rptr report must already be resident in the table the GPU walks.
	//    : an unmapped page handed to an engine is exactly what must never
	//     happen, and "in the GART aperture" is a different question from
	//     "mapped in our table".
	t.failStep = 2;
	auto resident = [&](uint64_t page, const char *what) -> bool {
		uint64_t pte = 0;
		t.pagesChecked++;
		if (!navi48_gart_read_pte(page, pte)) {
			N48LOG("gfx-takeover: %s page %#llx - PTE UNREADABLE (outside our GART, "
			       "or the table is not up) - REFUSING", what,
			       (unsigned long long)page);
			return false;
		}
		if (!(pte & 1ull) || !(pte & (1ull << 63))) {
			N48LOG("gfx-takeover: %s page %#llx PTE %#llx is NOT RESIDENT (needs "
			       "VALID|IS_PTE) - REFUSING", what, (unsigned long long)page,
			       (unsigned long long)pte);
			return false;
		}
		t.pagesResident++;
		return true;
	};
	for (uint64_t p = t.ringGpu & ~0xFFFull; p < t.ringGpu + t.ringBytes; p += 4096ull)
		if (!resident(p, "ring")) return false;
	if (!resident(t.wptrPollGpu & ~0xFFFull, "wptr write-back")) return false;
	if (!resident(t.rptrReportGpu & ~0xFFFull, "rptr report")) return false;
	N48LOG("gfx-takeover: PTE check PASSED - %u of %u page(s) resident "
	       "(ring %#llx +%#x, wptr wb %#llx, rptr report %#llx)",
	       t.pagesResident, t.pagesChecked, (unsigned long long)t.ringGpu,
	       t.ringBytes, (unsigned long long)t.wptrPollGpu,
	       (unsigned long long)t.rptrReportGpu);

	// The wptr write-back is what the CP treats as "how far the host has
	// written". A bogus value there means the CP starts fetching packets Apple
	// has not written yet, so read it before committing to anything.
	t.failStep = 3;
	uint64_t wv = 0;
	if (navi48_gart_read_range(t.wptrPollGpu, &wv, sizeof(wv))) {
		t.wptrPollValue = wv;
		const uint64_t dwords = t.ringBytes / 4u;
		if (wv >= dwords) {
			N48LOG("gfx-takeover: the wptr write-back at %#llx holds %#llx, which is "
			       "past the end of a %llu-dword ring - the CP would fetch garbage - "
			       "REFUSING", (unsigned long long)t.wptrPollGpu,
			       (unsigned long long)wv, (unsigned long long)dwords);
			return false;
		}
		N48LOG("gfx-takeover: wptr write-back at %#llx = %#llx (ring holds %llu dwords)",
		       (unsigned long long)t.wptrPollGpu, (unsigned long long)wv,
		       (unsigned long long)dwords);
	} else {
		N48LOG("gfx-takeover: could not read the wptr write-back at %#llx through "
		       "our GART - REFUSING", (unsigned long long)t.wptrPollGpu);
		return false;
	}

	// (2) HDP flush. Apple's own flush after it writes an MQD or a ring through
	//     the BAR is the blocked 0xe17<-1 / 0xe08<-0 pair, so nothing Apple put
	//     in memory has been flushed. Do it for them before the GPU reads it.
	(void)navi48_hdp_flush_now();

	// (3) REMOVE our KGQ. It owns GFX pipe0/queue0 and doorbell index
	//     cp.doorbell_index, which is exactly what we are about to give away.
	t.failStep = 4;
	if (gBringup.kgqMapped) {
		int32_t rkr = 0;
		if (!navi48_gfx_remove_queue(gBringup.cp.doorbell_index, rkr)) {
			t.removeKr = rkr;
			N48LOG("gfx-takeover: our KGQ is still mapped on pipe0/queue0 and MES "
			       "would not unmap it (%#x) - REFUSING to map a second queue there",
			       rkr);
			return false;
		}
		t.removeKr = rkr;
	} else {
		t.removeKr = kIOReturnSuccess;
		N48LOG("gfx-takeover: our KGQ was already unmapped - nothing to REMOVE");
	}

	// (4) Build the MQD for Apple's ring, in the buffer our KGQ just gave up.
	t.failStep = 5;
	amdgpu::CPExternalGfxQueue q {};
	q.ring_gpu        = t.ringGpu;
	q.ring_bytes      = t.ringBytes;
	q.rptr_report_gpu = t.rptrReportGpu;
	q.wptr_poll_gpu   = t.wptrPollGpu;
	q.doorbell_index  = t.doorbellIndex;
	if (amdgpu::cp_gfx_mqd_init_external(*gBringup.dev, gBringup.cp, q) != kIOReturnSuccess) {
		N48LOG("gfx-takeover: the MQD build refused - nothing is mapped on "
		       "pipe0/queue0 now, which is the SAFE state");
		return false;
	}
	t.mqdGpu      = gBringup.cp.mqd_bus;
	t.rbBufsz     = q.rb_bufsz;
	t.hqdCntl     = q.hqd_cntl;
	t.doorbellCtl = q.doorbell_control;

	// (5) MES ADD_QUEUE, map_legacy_kq, exactly as cp_map_gfx_kgq_mes does it.
	t.failStep = 6;
	amdgpu::MESAddQueueInput in;
	memset(&in, 0, sizeof(in));
	in.queue_type      = amdgpu::kMESQueueType_GFX;
	in.pipe_id         = 0;
	in.queue_id        = 0;
	in.doorbell_offset = t.doorbellIndex;
	in.mqd_addr        = gBringup.cp.mqd_bus;
	in.wptr_addr       = t.wptrPollGpu;
	in.flags           = amdgpu::kAddQueueFlag_map_legacy_kq;
	N48LOG("gfx-takeover: MES ADD_QUEUE type=GFX pipe=0 queue=0 doorbell=%u "
	       "mqd_mc=%#llx wptr_mc=%#llx flags=map_legacy_kq - this is APPLE'S ring "
	       "%#llx taking over pipe0/queue0", in.doorbell_offset,
	       (unsigned long long)in.mqd_addr, (unsigned long long)in.wptr_addr,
	       (unsigned long long)t.ringGpu);
	const kern_return_t akr = amdgpu::mes_add_hw_queue(*gBringup.dev, gBringup.mes, in);
	t.addKr = (int32_t)akr;
	if (akr != kIOReturnSuccess) {
		N48LOG("gfx-takeover: MES did not ack ADD_QUEUE (%#x) - pipe0/queue0 is now "
		       "UNMAPPED (our KGQ is gone too). Nothing fetches.", akr);
		return false;
	}

	// (6) HDP flush again, then read what the firmware wrote back into the MQD.
	(void)navi48_hdp_flush_now();
	amdgpu::sysmem_rmb();
	const volatile uint32_t *m =
		static_cast<const volatile uint32_t *>(gBringup.cp.mqd_cpu);
	t.mqdActive = m[amdgpu::GfxMqd::cp_gfx_hqd_active];
	t.mqdMapped = m[amdgpu::GfxMqd::cp_gfx_hqd_mapped];
	t.mqdRptr   = m[amdgpu::GfxMqd::cp_gfx_hqd_rptr];
	t.mqdWptr   = m[amdgpu::GfxMqd::cp_gfx_hqd_wptr];
	t.failStep  = 0;
	N48LOG("gfx-takeover: ACKED. MQD now: active=%u mapped=%u rptr=%u wptr=%u "
	       "- APPLE'S GFX RING IS ON pipe0/queue0, doorbell dword %u",
	       t.mqdActive, t.mqdMapped, t.mqdRptr, t.mqdWptr, t.doorbellIndex);
	return true;
}

// GC IP base (BASE_IDX 0) from IP discovery. 0 if unresolved.
uint32_t navi48_gc_base(void) {
	if (!gBringup.dev) return 0;
	return gBringup.dev->ip.get(amdgpu::IPBlock::GC);
}

// GC register base for an arbitrary segment (gc_12_0_0_offset.h's
// *_BASE_IDX), 0 if that segment is absent. The CP IB registers `vmib` reads
// (CP_IB1_BASE_LO 0x20cc and friends) are BASE_IDX 1, so navi48_gc_base()
// would land them on a completely different register.
uint32_t navi48_gc_base_seg(uint8_t seg) {
	if (!gBringup.dev) return 0;
	if (!gBringup.dev->ip.isResolved(amdgpu::IPBlock::GC, (int)seg)) return 0;
	return gBringup.dev->ip.getBase(amdgpu::IPBlock::GC, (int)seg);
}

// Absolute-dword MMIO access for callers that hold no DeviceContext.
// RREG32/WREG32 bounds-check internally against rmmioSize, so no guard here.
uint32_t navi48_reg_read32(uint32_t reg) {
	if (!gBringup.dev) return 0xFFFFFFFFu;
	return amdgpu::RREG32(*gBringup.dev, reg);
}

void navi48_reg_write32(uint32_t reg, uint32_t value) {
	if (!gBringup.dev) return;
	amdgpu::WREG32(*gBringup.dev, reg, value);
}

// build 0.0.528 item 4: the marker holder's gVramMmLock wait, from before IOLockLock to after it (noinline: the MM paths gain
// one local). Measurement only: n48::hw_mkh_lockwait feeds the kswin2 L histogram; nothing decides on it.
__attribute__((noinline)) void mm_lockwait_note(uint64_t l0) {
	uint64_t l1 = 0ull;
	clock_get_uptime(&l1);
	n48::hw_mkh_lockwait(navi48_mmprio_us(l0, l1));
}

// Read VRAM through MM_INDEX/MM_DATA at a 0-BASED offset.
//
// The BAR0 aperture covers only the first 256 MiB of VRAM; Apple's page-table
// arena lives at ~0x3d6c00000, nearly 16 GiB up, so RBAR0_* cannot see it at
// all. The MM window can, and it is the GPU's own view of the memory — which is
// the point, because the entries under inspection were written by SDMA, not by
// any CPU. Read-only, bounded by the measured VRAM size, 64 dwords per call.
bool navi48_vram_read_mm(uint64_t vramOffset, uint32_t *dst, uint32_t dwords) {
	if (!gBringup.dev || !dst || dwords == 0 || dwords > 64) return false;
	if ((vramOffset & 3) != 0) return false;
	const uint64_t bytes = (uint64_t)dwords * 4u;
	const uint64_t size = gBringup.dev->vramSizeBytes;
	if (vramOffset > size || bytes > size - vramOffset) return false;
	Pf540MmCall pfCall(dwords);   // (switch 96, T5) the whole call's time by taker, noted at its return
	// MM-WINDOW PRIORITY, BEFORE IOLockLock. See gVramMmLock's comment.
	if (gVramMmLock) {
		const uint32_t nesting = gMmPrioNesting;
		const uintptr_t caller = (uintptr_t)current_thread();
		const int isOwner = n48_mmprio_is_owner(nesting, gMmPrioOwner, caller);
		if (n48_mmprio_should_yield(gMmPrioOn, nesting, isOwner)) {
			// (items 1 and 5, gfx_ks81.h) does this caller HOLD a keystone withdrawal marker (hook_unmapVA)?
			// Its spin is accounted to that window; at switch 81 M4 it skips the spin and goes straight to IOLockLock.
			const uint32_t mkh = n48::hw_mkh_gate(caller);
			if (!n48_mkh_gate_skips(mkh)) {
				uint64_t y0 = 0ull, elapsedUs = 0ull;
				clock_get_uptime(&y0);
				while (n48_mmprio_keep_spinning(gMmPrioOn, gMmPrioNesting, elapsedUs)) {
					IODelay(50);
					uint64_t yn = 0ull;
					clock_get_uptime(&yn);
					elapsedUs = navi48_mmprio_us(y0, yn);
				}
				n48_mmprio_note_yield(&gMmPrioStats, elapsedUs, n48_mmprio_bound_hit(elapsedUs));
				if (mkh) n48::hw_mkh_spin(mkh, elapsedUs);
			}
		}
		// build 0.0.528 item 4 (measurement only, decision-inert): a keystone withdrawal marker holder's wait for gVramMmLock.
		const uint32_t mkw = n48::hw_mkh_holder(caller);
		uint64_t l0 = 0ull;
		if (mkw) clock_get_uptime(&l0);
		if (isOwner) {
			uint64_t o0 = 0ull, o1 = 0ull;
			clock_get_uptime(&o0);
			IOLockLock(gVramMmLock);
			clock_get_uptime(&o1);
			n48_mmprio_note_owner_wait(&gMmPrioStats, navi48_mmprio_us(o0, o1));
		} else {
			IOLockLock(gVramMmLock);
		}
		if (mkw) mm_lockwait_note(l0);
	}
	uint64_t h0 = 0ull; clock_get_uptime(&h0);   // 0.0.514 A3: the hold starts
	for (uint32_t i = 0; i < dwords; i++)
		dst[i] = amdgpu::RVRAM32_via_mm(*gBringup.dev, vramOffset + (uint64_t)i * 4);
	if (gVramMmLock) IOLockUnlock(gVramMmLock);
	if (gVramMmLock) mm_hold_note(h0, N48_MMT_LOOKUP, dwords);
	return true;
}

// WRITE up to 64 dwords of VRAM at a 0-based offset through the same
// window (amdgpu::WVRAM32_via_mm: MM_INDEX_HI, MM_INDEX, MM_DATA). The only caller is
// the residency copy in Navi48AccelPeer.cpp, which clears every destination with
// navi48_vram_apple_dest_check first and reads each batch back. Refuses rather than
// write unserialised when the window mutex is missing.
// =============================================================================================================================
// build 0.0.512 Part B2 (apple/gfx_clock88.h) — THE CLOCK88 WATCH: READ-ONLY. The policy pass (AppleHardwareHook.cpp, at the
// first S frame's log) adds up to N48_C88_WATCH surfaces; the residency copier (Navi48AccelPeer.cpp, after its COPIED line) and
// navi48_vram_write_mm (below, a write outside any residency copy's own scope) ask whether they touched one, and log at most
// N48_C88_WATCH_LINES lines per boot. Nothing here writes VRAM, a register, a page table or a byte of the caller's buffers: the
// hooks read their arguments and print. tests/gfx_clock88_test.cpp pins these bodies (no write primitive in them).
// =============================================================================================================================
n48_c88_watch gC88W {};
void c88_now(uint64_t *wallS, uint32_t *wallUs, uint64_t *upMs) {
	clock_sec_t cs = 0; clock_usec_t cu = 0;
	clock_get_calendar_microtime(&cs, &cu);
	uint64_t t = 0ull, ns = 0ull; clock_get_uptime(&t); absolutetime_to_nanoseconds(t, &ns);
	*wallS = (uint64_t)cs; *wallUs = (uint32_t)cu; *upMs = ns / 1000000ull;
}
uint32_t navi48_c88_watch_add(uint32_t ctx, uint64_t va, uint64_t len, uint64_t vram, uint32_t vramOk, uint32_t *idx) {
	return n48_c88_watch_add_ctx(&gC88W, ctx, va, len, vram, vramOk, idx);
}
// (: watches survived unmapVA, so #316 landing at S's old VA read as a HIT) hook_unmapVA, every
// recorded context. One load while no watch is set; a killed watch prints one DEAD line (capped). Nothing is written but gC88W.
void navi48_c88_unmap(uint32_t ctx, uint64_t va, uint64_t size) {
	if (!__atomic_load_n(&gC88W.n, __ATOMIC_ACQUIRE)) return;
	const uint32_t m = n48_c88_unmap(&gC88W, ctx, va, size);
	for (uint32_t i = 0; m && i < N48_C88_WATCH; i++) {
		if (!(m & (1u << i))) continue;
		const uint32_t ln = __atomic_add_fetch(&gC88W.deadLines, 1u, __ATOMIC_RELAXED);
		if (ln > N48_C88_WATCH_LINES) { __atomic_store_n(&gC88W.deadLines, N48_C88_WATCH_LINES, __ATOMIC_RELAXED); continue; }
		N48LOG(N48_C88_DEAD_FMT, i, (unsigned long long)gC88W.va[i], (unsigned long long)gC88W.len[i], ctx, (unsigned long long)va,
		       (unsigned long long)size, (unsigned long long)__atomic_load_n(&gC88W.kills, __ATOMIC_RELAXED), ln, N48_C88_WATCH_LINES);
	}
}
void navi48_c88_watch_state(uint32_t *n, uint64_t *va0, uint64_t *va1, uint32_t *lines, uint64_t *unlogged) {
	const uint32_t k = __atomic_load_n(&gC88W.n, __ATOMIC_ACQUIRE);
	if (n) *n = k;
	if (va0) *va0 = k > 0u ? gC88W.va[0] : 0ull;
	if (va1) *va1 = k > 1u ? gC88W.va[1] : 0ull;
	if (lines) *lines = __atomic_load_n(&gC88W.lines, __ATOMIC_RELAXED);
	if (unlogged) *unlogged = __atomic_load_n(&gC88W.unlogged, __ATOMIC_RELAXED);
}
// An MM-window write outside a residency copy's scope, onto a watched surface's VRAM run: one line per contiguous run of batches.
static __attribute__((noinline)) void c88_mm_note(uint64_t vramOffset, const uint32_t *src, uint32_t dwords) {
	const uint64_t bytes = (uint64_t)dwords * 4u;
	const int w = n48_c88_hit_vram(&gC88W, vramOffset, bytes);
	if (w < 0) return;
	const uint64_t runEnd = __atomic_exchange_n(&gC88W.mmRunEnd, vramOffset + bytes, __ATOMIC_RELAXED);
	if (runEnd == vramOffset) return;   // the next batch of a run already logged
	const uint32_t ln = n48_c88_take_line(&gC88W);
	if (!ln) return;
	uint64_t ws = 0ull, um = 0ull; uint32_t wu = 0u; c88_now(&ws, &wu, &um);
	char nm[32] = { 0 }; const int pid = proc_selfpid(); proc_name(pid, nm, (int)sizeof nm);
	N48LOG(N48_C88_MM_FMT, (uint32_t)w, (unsigned long long)gC88W.vram[w], (unsigned long long)gC88W.len[w],
	       (unsigned long long)gC88W.va[w], (unsigned long long)vramOffset, dwords, dwords ? src[0] : 0u,
	       (unsigned long long)ws, wu, (unsigned long long)um, pid, nm, ln, N48_C88_WATCH_LINES);
}

bool navi48_vram_write_mm(uint64_t vramOffset, const uint32_t *src, uint32_t dwords) {
	if (!gBringup.dev || !src || dwords == 0 || dwords > 64 || !gVramMmLock) return false;
	if ((vramOffset & 3) != 0) return false;
	const uint64_t bytes = (uint64_t)dwords * 4u;
	const uint64_t size = gBringup.dev->vramSizeBytes;
	if (vramOffset > size || bytes > size - vramOffset) return false;
	// UNSCOPED WRITES SCOPE THEMSELVES, replacing the 0.0.435 pre-write
	// N48_CG_EV_WRITE push and its `gMmPrioNesting > 0` gate. residency_copy_to_vram's own WA/WB writes are always
	// fully CONTAINED in the Navi48CopyScope its pre-flight loop already opened over the copy's bounding range -
	// n48_cg_slot_contains, CONTAINMENT not overlap (a write only half inside an open slot is not covered by it;
	// gfx_copyguard.h's own comment on this function has the reasoning). Every write that is NOT contained (
	// measured this at ~43,000 calls, all in the ringmap setup fill, before any pass is ever judged - so this costs
	// nothing while frames are being decided) opens its OWN scope over exactly [vramOffset, vramOffset+bytes)
	// before the write and closes it, wrote=true, after the write has landed - unconditionally, never gated on
	// whether a pass happens to be active, so it leaves the SAME BEGIN/END ring trail a real residency copy would.
	// Containment counts only a slot OWNED BY THIS CALLING THREAD - a slot another
	// thread opened (a concurrent residency copy, or the switch-39 phantom scope) must never let THIS write skip
	// self-scoping, or the write could end up covered by a scope this thread does not control and that can close
	// at any moment, independent of when the write itself lands.
	const bool cgContained = n48_cg_slot_contains(gCgSlots, N48_CG_SLOTS, vramOffset, vramOffset + bytes,
	                                              (uintptr_t)current_thread());
	int32_t cgSelfSlot = 0; bool cgSelfScoped = false;
	// build 0.0.512 Part B2: the clock88 watch, read-only (one load while no watch is set; a residency copy's own writes are
	// contained in its scope and reported by the copier instead)
	if (!cgContained && __atomic_load_n(&gC88W.n, __ATOMIC_RELAXED)) c88_mm_note(vramOffset, src, dwords);
	if (!cgContained) {
		__atomic_fetch_add(&gCgStats.unscoped, 1ull, __ATOMIC_RELAXED);
		cgSelfSlot = navi48_cg_open(vramOffset, vramOffset + bytes);
		cgSelfScoped = true;
	}
	// The same MM-window priority as navi48_vram_read_mm, before IOLockLock. gVramMmLock is non-null here
	// (checked in the guard above), so this always runs, unlike the read side's `if (gVramMmLock)` wrapper.
	{
		const uint32_t nesting = gMmPrioNesting;
		const uintptr_t caller = (uintptr_t)current_thread();
		const int isOwner = n48_mmprio_is_owner(nesting, gMmPrioOwner, caller);
		if (n48_mmprio_should_yield(gMmPrioOn, nesting, isOwner)) {
			// (items 1 and 5, gfx_ks81.h) does this caller HOLD a keystone withdrawal marker (hook_unmapVA)?
			// Its spin is accounted to that window; at switch 81 M4 it skips the spin and goes straight to IOLockLock.
			const uint32_t mkh = n48::hw_mkh_gate(caller);
			if (!n48_mkh_gate_skips(mkh)) {
				uint64_t y0 = 0ull, elapsedUs = 0ull;
				clock_get_uptime(&y0);
				while (n48_mmprio_keep_spinning(gMmPrioOn, gMmPrioNesting, elapsedUs)) {
					IODelay(50);
					uint64_t yn = 0ull;
					clock_get_uptime(&yn);
					elapsedUs = navi48_mmprio_us(y0, yn);
				}
				n48_mmprio_note_yield(&gMmPrioStats, elapsedUs, n48_mmprio_bound_hit(elapsedUs));
				if (mkh) n48::hw_mkh_spin(mkh, elapsedUs);
			}
		}
		// build 0.0.528 item 4 (measurement only, decision-inert): a keystone withdrawal marker holder's wait for gVramMmLock.
		const uint32_t mkw = n48::hw_mkh_holder(caller);
		uint64_t l0 = 0ull;
		if (mkw) clock_get_uptime(&l0);
		if (isOwner) {
			uint64_t o0 = 0ull, o1 = 0ull;
			clock_get_uptime(&o0);
			IOLockLock(gVramMmLock);
			clock_get_uptime(&o1);
			n48_mmprio_note_owner_wait(&gMmPrioStats, navi48_mmprio_us(o0, o1));
		} else {
			IOLockLock(gVramMmLock);
		}
		if (mkw) mm_lockwait_note(l0);
	}
	uint64_t h0 = 0ull; clock_get_uptime(&h0);   // 0.0.514 A3: the hold starts
	for (uint32_t i = 0; i < dwords; i++)
		amdgpu::WVRAM32_via_mm(*gBringup.dev, vramOffset + (uint64_t)i * 4, src[i]);
	// No failure path exists between IOLockLock above and here today - the loop above cannot return early - so `ok`
	// is always true. It is kept explicit, rather than folding `true` straight into the return below, so a future
	// failure path added to this loop has somewhere to set it false and this self-scope closes with failed=true
	// instead of silently vouching for a partial write (/item 1, "if that is possible").
	const bool ok = true;
	IOLockUnlock(gVramMmLock);
	mm_hold_note(h0, N48_MMT_LOOKUP, dwords);
	if (cgSelfScoped) navi48_cg_close(cgSelfSlot, vramOffset, vramOffset + bytes, /*wrote=*/true, /*failed=*/!ok, /*mismatch=*/false);
	return ok;
}

// May Apple's residency copy write VRAM [off, off + len) (0-based)? Only
// inside our device-only hi pool, and only while that pool has handed out NOTHING:
// the verbatim allocator cannot enumerate live ranges, so bytes_used() == 0 is the
// one exact proof of "no overlap with our allocations" it offers. By construction
// that also keeps the copy off the boot framebuffer [0, 8 MiB), the PSP / GART PT /
// PDB0 / fw_buf reservations below 0x2000000, the BAR0 pool [0x2000000, 0x10000000)
// our rings and self-tests use, and the 768 MiB tail (PSP TMR, IP discovery, Apple's
// page-table arena). Returns 0 = allowed, else 1 no context, 2 no hi pool, 3 outside
// the hi pool, 4 the hi pool has live allocations, 5 empty or misaligned, 6 overflow.
uint32_t navi48_vram_apple_dest_check(uint64_t off, uint64_t len) {
	if (!gBringup.dev || !gBringup.gmc.inited) return 1;
	const auto &g = gBringup.gmc;
	if (!g.vram_alloc_hi.is_inited() || g.vram_hi_size == 0) return 2;
	if (len == 0 || (off & 3) != 0) return 5;
	if (off + len < off) return 6;
	if (off < g.vram_hi_base || off + len > g.vram_hi_base + g.vram_hi_size) return 3;
	if (off < (8ull << 20) || off + len > gBringup.dev->vramSizeBytes) return 3;
	if (g.vram_alloc_hi.bytes_used() != 0) return 4;
	return 0;
}

// =====================================================================================================
// MILESTONE 4 ROUTE c' WALL 3: a GPU-side copy into RDNA4FB's scanout.
//
// The copy runs on OUR SDMA0 QUEUE0, the ring the ladder brought up and proved (stage 15's SDMACopyTest),
// never on queues 1-7 / SDMA1 1-2, which `sdmamap` and the drain hand to Apple's eight rings. Apple's
// queues keep their own IOLock inside writeTail; QUEUE0 has no other runtime user (its self-tests run at
// boot), so gScanoutLock serialises every submission of ours and nothing of Apple's is contended.
//
// Addressing, every term already proven on this card:
//   - destination = gmc.vram_start + scanout VRAM offset, the MC convention of every ladder allocation
//     (gpu_va - vram_start = BAR0 offset, gmc_vram_alloc_init); the scanout offset comes from RDNA4FB's own
//     Console,BaseAddress minus OUR BAR0 physical base - two different sources that must agree;
//   - the geometry, clip, overlap and per-row bounds are the pure scanout_copy.h, host-tested;
//   - every row's destination is re-checked with n48_scanout_row_dst_ok right before its packet is built.
// The positive control (mode 1) copies kext-written bars through a pre-flight copy between two scratch
// buffers FIRST (the scanout is not touched unless that lands and reads back), then into a 256x64
// rectangle, and reads every pixel back through BAR0. The surface copy refuses until that has passed.
// =====================================================================================================
#include "apple/scanout_copy.h"
#include "apple/gfx_flipmode.h"         // Flip mode, switch 74 (pure)
#include "apple/scanout_full.h"         // `accel scanout full`, the full-res scanout readback (pure)
#include "apple/display_pipe_guard.h"   // The pure 16x16 verify cell map / bound (S2)
#include "apple/sdma_gcr.h"             // The SDMA GCR_REQ cache rinse (G1-G3)
#include "apple/sdma_dcc.h"             // SDMA0_DCC_CNTL no-PTE compression (D1)

// =====================================================================================================
// (D1) action 82 `sdmadcc [0|1|2]`.
//
// SDMA0_DCC_CNTL (GC BASE_IDX 0, offset 0x0034) turns on no-PTE read DECOMPRESSION and write COMPRESSION for
// our SDMA0 QUEUE0 (VMID 0, FB aperture passed through —), which is why a uniform block reads back as a
// clear constant. `0` reads SDMA0 and SDMA1 raw and decodes every field per set; `1` CAPTURES SDMA0's current
// value on first use, writes `captured & ~0x00015554` (only the eight *_COMP_EN_n bits), reads back and
// reports MATCH/MISMATCH (idempotent); `2` writes the captured value back. Any other argument is REFUSED, and
// so is `2` before any capture. SDMA1 is READ ONLY and never written; SDMA0_DCC_CNTL is the ONLY register this
// verb writes. The argument rules, the mask and the field decode are the host-tested src/apple/sdma_dcc.h.
// =====================================================================================================
static uint32_t gSdmaDccRestore  { 0 };     // the captured SDMA0_DCC_CNTL value (RESTORE)
static bool     gSdmaDccCaptured { false }; // set once, by the first `sdmadcc 1` of the boot OR by E1's default write below

uint32_t navi48_sdmadcc_control(uint64_t arg, uint64_t *out, unsigned count) {
	uint64_t v[9] = { 0 };
	const uint32_t op = n48_sdma_dcc_op(arg, gSdmaDccCaptured ? 1 : 0);
	v[0] = op;
	if (op == kN48DccOpRefused) {
		v[7] = kN48DccStBadArg;
		N48LOG("sdmadcc: argument %llu REFUSED (0 reads, 1 set, 2 restore; 2 before any capture is refused)",
		       (unsigned long long)arg);
		goto done;
	}
	if (!gBringup.dev) { v[7] = kN48DccStNoContext; goto done; }
	{
		const uint32_t gc = navi48_gc_base();
		if (!gc) { v[7] = kN48DccStNoGc; goto done; }
		const uint32_t reg0 = gc + N48_SDMA_DCC_CNTL_OFF;
		const uint32_t reg1 = gc + N48_SDMA1_DCC_CNTL_OFF;
		// Both registers are READ on every mode (including before a write) so the report always shows the raw
		// pair. SDMA1 is never written.
		const uint32_t s0 = navi48_reg_read32(reg0);
		const uint32_t s1 = navi48_reg_read32(reg1);
		v[1] = s0; v[2] = s1;
		if (op == kN48DccOpRead) {
			v[7] = kN48DccStOk;
			N48LOG("sdmadcc: SDMA0_DCC_CNTL %#010x (GC[0]+%#x) SDMA1_DCC_CNTL %#010x (GC[0]+%#x); "
			       "force-bypass %u/%u; set0 rd ovr %u comp %u wr ovr %u comp %u; set1 %u %u %u %u; "
			       "set2 %u %u %u %u; set3 %u %u %u %u",
			       s0, (unsigned)N48_SDMA_DCC_CNTL_OFF, s1, (unsigned)N48_SDMA1_DCC_CNTL_OFF,
			       n48_sdma_dcc_force_bypass(s0), n48_sdma_dcc_force_bypass(s1),
			       n48_sdma_dcc_rd_override(s0, 0u), n48_sdma_dcc_rd_comp(s0, 0u),
			       n48_sdma_dcc_wr_override(s0, 0u), n48_sdma_dcc_wr_comp(s0, 0u),
			       n48_sdma_dcc_rd_override(s0, 1u), n48_sdma_dcc_rd_comp(s0, 1u),
			       n48_sdma_dcc_wr_override(s0, 1u), n48_sdma_dcc_wr_comp(s0, 1u),
			       n48_sdma_dcc_rd_override(s0, 2u), n48_sdma_dcc_rd_comp(s0, 2u),
			       n48_sdma_dcc_wr_override(s0, 2u), n48_sdma_dcc_wr_comp(s0, 2u),
			       n48_sdma_dcc_rd_override(s0, 3u), n48_sdma_dcc_rd_comp(s0, 3u),
			       n48_sdma_dcc_wr_override(s0, 3u), n48_sdma_dcc_wr_comp(s0, 3u));
			goto done;
		}
		if (op == kN48DccOpSet) {
			if (!gSdmaDccCaptured) { gSdmaDccRestore = s0; gSdmaDccCaptured = true; }
			const uint32_t target = n48_sdma_dcc_cleared(gSdmaDccRestore);
			v[3] = gSdmaDccRestore; v[4] = target;
			navi48_reg_write32(reg0, target);
			const uint32_t rb = navi48_reg_read32(reg0);
			v[5] = rb; v[6] = (rb == target) ? 1u : 0u;
			v[7] = (rb == target) ? kN48DccStOk : kN48DccStMismatch;
			N48LOG("sdmadcc: SET SDMA0_DCC_CNTL %#010x -> %#010x (mask %#x), read back %#010x %s",
			       gSdmaDccRestore, target, (unsigned)N48_DCC_NOPTE_COMP_EN_MASK, rb,
			       (rb == target) ? "MATCH" : "MISMATCH");
			goto done;
		}
		// op == kN48DccOpRestore (READ and SET were handled above).
		navi48_reg_write32(reg0, gSdmaDccRestore);
		const uint32_t rb = navi48_reg_read32(reg0);
		v[3] = gSdmaDccRestore; v[4] = gSdmaDccRestore; v[5] = rb;
		v[6] = (rb == gSdmaDccRestore) ? 1u : 0u;
		v[7] = (rb == gSdmaDccRestore) ? kN48DccStOk : kN48DccStMismatch;
		N48LOG("sdmadcc: RESTORE SDMA0_DCC_CNTL <- %#010x, read back %#010x %s",
		       gSdmaDccRestore, rb, (rb == gSdmaDccRestore) ? "MATCH" : "MISMATCH");
	}
done:
	v[8] = gSdmaDccCaptured ? 1u : 0u;
	if (out) for (unsigned i = 0; i < count && i < 9; i++) out[i] = v[i];
	return (uint32_t)v[7];
}

// =====================================================================================================
// E1 — THE SDMA0_DCC_CNTL CLEAR IS THE DEFAULT.
//
// THE SITE, cited: SDMA0's QUEUE0 ring is up when `sdma_init_full` returns in the ladder's SDMAInit stage
// (src/amd/amdgpu_init.cpp, the BringupStage::SDMAInit case). 0.0.657 (GitHub issue #1, fixed on the public repo in
// 1a04d8e): that case now calls this function IMMEDIATELY after `sdma_init_full` succeeds and BEFORE the ladder's own
// SDMA copy test and copy_sweep (through 0.0.656 those two ran first, on the boot default `0x0000aabe` with no-PTE
// compression ON, and their results disagreed from run to run). So from the first SDMA packet of the boot onward,
// `fire`, the copy test, the sweep, the boot chain, `scanout` and the pipe guard all run with no-PTE compression OFF.
//
// The write happens ONCE per boot. `Navi48Bringup::runStages` still calls this function at the first kext-layer
// point after the stage (`ctx.reached >= BringupStage::SDMAInit`); by then it has run, so that call logs that it
// already ran and writes nothing (gSdmaDccDefaultDone, set on the opt-out path and right after the write, NOT on the
// 'no DeviceContext' / 'GC base did not resolve' skips, so a skipped early call is retried by the later one).
//
// It captures the boot value into the SAME RESTORE pair the `sdmadcc` verb uses, writes
// `n48_sdma_dcc_cleared` of it, reads back, and logs ONE line. `navi48-sdmadcc=0` skips it; absent or nonzero
// runs it (n48_sdma_dcc_default_on). SDMA1 is never written and no other register is written at all.
// =====================================================================================================
bool gSdmaDccDefaultDone { false };   // the default clear (or its opt-out) has been decided this boot
void navi48_sdmadcc_default(void) {
	if (gSdmaDccDefaultDone) {
		N48LOG("sdmadcc: DEFAULT already handled earlier this boot (right after sdma_init_full, before the copy test) - no second write");
		return;
	}
	uint32_t ba = 0;
	const uint32_t present = PE_parse_boot_argn("navi48-sdmadcc", &ba, sizeof(ba)) ? 1u : 0u;
	if (!n48_sdma_dcc_default_on(present, ba)) {
		gSdmaDccDefaultDone = true;
		N48LOG("sdmadcc: DEFAULT SKIPPED - navi48-sdmadcc=0 (SDMA0_DCC_CNTL left as it booted)");
		return;
	}
	if (!gBringup.dev) { N48LOG("sdmadcc: DEFAULT SKIPPED - no DeviceContext"); return; }
	const uint32_t gc = navi48_gc_base();
	if (!gc) { N48LOG("sdmadcc: DEFAULT SKIPPED - GC BASE_IDX 0 did not resolve"); return; }
	const uint32_t reg0 = gc + N48_SDMA_DCC_CNTL_OFF;
	if (!gSdmaDccCaptured) { gSdmaDccRestore = navi48_reg_read32(reg0); gSdmaDccCaptured = true; }
	const uint32_t target = n48_sdma_dcc_cleared(gSdmaDccRestore);
	navi48_reg_write32(reg0, target);
	gSdmaDccDefaultDone = true;
	const uint32_t rb = navi48_reg_read32(reg0);
	N48LOG("sdmadcc: DEFAULT SDMA0_DCC_CNTL %#010x -> %#010x (mask %#x), read back %#010x %s",
	       gSdmaDccRestore, target, (unsigned)N48_DCC_NOPTE_COMP_EN_MASK, rb,
	       (rb == target) ? "MATCH" : "MISMATCH");
}
