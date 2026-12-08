// ahh_frame_gates.inc — part of AppleHardwareHook.cpp: heapgen, the live-age / LR107 / LI111 / AD112 gates and the stale-input gate (switch 103).
// Included in place by AppleHardwareHook.cpp (one translation unit: the statics and the order are those of the
// original single file). Not compiled on its own.

// =============================================================================================================================
// build 0.0.495 (: RUN D's hang) — SWITCH 62, THE SHADER-HEAP COPY / SUBSTITUTION RACE. `accel gfxneuter
// 62 | M << 8`: M 1 ON (= 318), M 2 OFF (= 574, the default and the boot value), bare `62` reads and prints the report line.
// gfx_heapgen.h holds the whole decision; this is its storage and its four kext sites:
//   (a) hg_frame_begin_pass - the top of gfxsrc_decide_frame's pass, BEFORE any program is read: latches the switch and records
//       the heap generation the verdict is judged at;
//   (b) gfxsrc_identify - every program VA the frame names;
//   (c) gfxsrc_commit_try - `live` requires hg_commit_judge == N48_HG_OK (the commit is not made: nothing is written, the frame
//       is neutered at the source exactly as a ring_full or dep refusal is); hg_commit_record keeps the committed frame's record;
//   (d) hook_gfxWriteTail - the ring exemption's heap_refuse (gfx_neuter.h N48_GFXN_EX_HEAPGEN: the IB is NOPed).
// The copier's side (Navi48AccelPeer.cpp) patches our bytes into the copy and calls hw_hg_copy_begin/hw_hg_copy_end.
// gHgLock is a leaf lock: taken under gXdLock on the submit path and alone on the copier's thread; nothing is called under it
// but gfx_heapgen.h's arithmetic and a log line. It is allocated the first time 62 is turned ON and never freed.
// =============================================================================================================================
static volatile uint32_t gHgOn { 0u };
static IOLock *gHgLock { nullptr };
static n48_hg_state gHg {};
static n48_hg_frame gHgFrame {};       // under gXdLock: THIS pass's latch, verdict-time generation and program VAs
static n48_hg_frame gHgCommit {};      // under gXdLock: the record of the frame the gate last answered COMMIT for
static uint32_t gHgCommitSeq { 0u };   // that frame's token seq (the ring exemption's `seq`)
static uint32_t gHgLogN { 0u };        // the refusal lines, capped (the counters are not)
// build 0.0.510 PART B: SWITCH 72, THE COPY WAITS FOR A COMMITTED FRAME'S WALK (gfx_heapgen.h
// n48_hg_pend has the argument). `72 | M << 8`: M 1 ON (= 328), M 2 OFF (= 584, the default and the boot value), bare `72` reads.
// Acts only with 62 ON (no generation, nothing to wait for). Latched per pass at the top of the pass (gHgPendLatch, under gXdLock)
// with 62's own latch; the copier reads only the flag. gHgPend lives under gHgLock (a leaf lock, unchanged); its `pending` is
// also read WITHOUT the lock as a hint that skips the lock when nothing is pending (72 OFF: always).
static volatile uint32_t gHgPendOn { 0u };
static uint32_t gHgPendLatch { 0u };
static n48_hg_pend gHgPend {};
static uint32_t gHgPendLogN { 0u };
// build 0.0.533 (; an internal design note): SWITCH 88, THE RANGE-PRECISE HEAP-GENERATION JUDGE. `88 | M << 8`:
// M 1 ON (= 344: in the start-up window only), M 2 OFF (= 600, the default and the boot value), bare `88` reads. Latched per pass
// into gHgFrame.r88 at the top of the pass (hg_frame_begin_pass, with 62's latch and the start-up window). gfx_heapgen.h holds the
// judge; the copy records live in gHg under gHgLock. It never touches gHgPend (switch 72's PRE/LIVE): 88 changes only the
// judge's ANSWER, and 72 acts on that answer exactly as it does on 0.0.532's.
static volatile uint32_t gHg88On { 0u };
static uint32_t gHg88LogN { 0u };      // the rescue lines, capped at 16 (the counters are not)
static uint32_t gHg88Rescue { 0u };    // under gXdLock: this judge spared a commit-bound frame (the line is printed after the unlock)
static uint64_t gHg88RLo { 0u }, gHg88RHi { 0u }, gHg88RNow { 0u };
static int32_t gHg88RPid { 0 };
static uint32_t gHg88RMoved { 0u };

static inline uint32_t hg_pend_hint() { return __atomic_load_n(&gHgPend.pending, __ATOMIC_ACQUIRE); }
// The copier's wait's kernel callbacks (ctx = gHgLock).
static uint64_t hg_wait_now(void *) { return latch_now_us(); }
static void hg_wait_lock(void *c) { IOLockLock(static_cast<IOLock *>(c)); }
static void hg_wait_unlock(void *c) { IOLockUnlock(static_cast<IOLock *>(c)); }
static void hg_wait_delay(void *, uint32_t us) { if (us >= 1000u) IOSleep(us / 1000u); else IODelay(us); }
static const n48_hg_wait_ops kHgWaitOps = { &hg_wait_now, &hg_wait_lock, &hg_wait_unlock, &hg_wait_delay };
// build 0.0.532 (switch 72 M3, an internal design note item 8): the same callbacks plus the LIVE flight's fence read, which
// n48_hg_copy_wait3 calls ONLY with gHgLock released: navi48_vram_read_mm takes gVramMmLock alone (the existing gXdLock ->
// gVramMmLock order is untouched: the copier holds no lock of ours here) and never gXdLock. One dword, the ring poll's own read.
static uint32_t hg_wait_read_fence(void *, uint64_t off, uint32_t *val) { return navi48_vram_read_mm(off, val, 1) ? 1u : 0u; }
static const n48_hg_wait_ops kHgWaitOps3 = { &hg_wait_now, &hg_wait_lock, &hg_wait_unlock, &hg_wait_delay, &hg_wait_read_fence };
// M3 in force (a hint read without the lock; every decision re-reads it under gHgLock). M1/M2: 0, and every M3 site is this one load.
static inline uint32_t hg_pend_m3() { return __atomic_load_n(&gHgPend.m3, __ATOMIC_RELAXED); }
static uint32_t gHgM3LogN { 0u };   // M3's event lines, capped at 16 (the counters are not)
static uint32_t hg_startup_now();   // build 0.0.532: the pre-plane window, defined beside gXdShot

// Clears (n48_hg_pend_clear): `thread` 0 = any flag (a disarm), else the committing thread's (or `seq`'s). Nothing pending (72 OFF:
// always): no lock is taken.
static __attribute__((noinline)) void hg_pend_clear(uint32_t why, uint32_t seq, uintptr_t thread)
{
    IOLock *l = __atomic_load_n(&gHgLock, __ATOMIC_ACQUIRE);
    if (!l || !hg_pend_hint()) return;
    IOLockLock(l);
    (void)n48_hg_pend_clear(&gHgPend, why, seq, thread);
    IOLockUnlock(l);
}
// Every exit of hook_gfxCommitIB after its verdict: the committing thread's flag (keystone withdrawal, token mismatch, NOT_WS, a
// refused shape, the teardown after Apple's original - the walk normally cleared it already).
static __attribute__((noinline)) void hg_pend_exit() { hg_pend_clear(N48_HG_PCLR_EXIT, 0u, reinterpret_cast<uintptr_t>(current_thread())); }
// A disarm (the one-shot's finish, `gfxneuter 5`, 72 OFF): any flag.
static __attribute__((noinline)) void hg_pend_disarm() { hg_pend_clear(N48_HG_PCLR_DISARM, 0u, 0u); }
// build 0.0.532 (switch 72 M3): the verb's mode, under gHgLock when it exists (before 62 is ever ON no copier can look). Only
// before an arm (the mid-arm guard). Leaving M3 leaves a LIVE flight inert (no copier waits for it): 0.0.531's behaviour.
static __attribute__((noinline)) void hg_pend_mode3(uint32_t on)
{
    IOLock *l = __atomic_load_n(&gHgLock, __ATOMIC_ACQUIRE);
    if (l) IOLockLock(l);
    __atomic_store_n(&gHgPend.m3, on ? 1u : 0u, __ATOMIC_RELAXED);
    if (l) IOLockUnlock(l);
}

static IOLock *hg_lock_get()
{
    IOLock *l = __atomic_load_n(&gHgLock, __ATOMIC_ACQUIRE);
    if (l) return l;
    IOLock *mine = IOLockAlloc();
    if (!mine) return nullptr;
    IOLock *want = nullptr;
    if (!__atomic_compare_exchange_n(&gHgLock, &want, mine, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) { IOLockFree(mine); return want; }
    return mine;
}

bool hw_hg_on() { return gHgOn && __atomic_load_n(&gHgLock, __ATOMIC_ACQUIRE); }

// build 0.0.532 (switch 72 M3, an internal design note item 8): hw_hg_copy_begin's wait under M3, with gHgLock (`l`) HELD on entry
// and on return. Waits while PRE is set by another thread and this copy is fully patched (`mayWait`), or while LIVE is set (any
// bumping copy), reading the LIVE flight's own fence with the lock released; at most N48_HG_WAIT_US. noinline: its frame stays out of
// hw_hg_copy_begin's.
static __attribute__((noinline)) uint32_t hg_copy_wait_m3(IOLock *l, uint32_t own, uint32_t mayWait, uint64_t vramLo, uint64_t vramHi,
                                                          uint64_t *waitedUs)
{
    return n48_hg_copy_wait3(&kHgWaitOps3, l, &gHg, &gHgPend, reinterpret_cast<uintptr_t>(current_thread()), own, mayWait, vramLo,
                             vramHi, waitedUs);
}

// build 0.0.533 (switch 88): the copy's record, IN THE BUMP's OWN gHgLock SECTION (called with gHgLock held, right after the
// bump): the resource table's in_place answer for every copy, and a record (token back in `id->tok`) for a copy that bumped. A null
// `id` (the untracked no-slot copy) records an UNKNOWN range: every frame judged under 88 while it is relevant is refused.
static __attribute__((noinline)) void hg88_copy_record(uint32_t bumped, uint64_t vramLo, uint64_t vramHi, n48_hg_copy_id *id)
{
    const uint64_t tok = n48_hg88_copy_note(&gHg, bumped, vramLo, vramHi, id);
    if (id) id->tok = tok;
}

uint32_t hw_hg_copy_begin(uint64_t vramLo, uint64_t vramHi, const n48_hg_patch *p, uint32_t np, uint32_t npoison, uint64_t *regSeqOut,
                          uint32_t mayWait, n48_hg_copy_id *id)
{
    IOLock *l = __atomic_load_n(&gHgLock, __ATOMIC_ACQUIRE);
    if (regSeqOut) *regSeqOut = 0ull;
    if (!l) return 0u;
    IOLockLock(l);
    // build 0.0.510 PART B (switch 72): a committed frame's walk has not answered - wait for it (bounded, gHgLock released
    // around every delay; the copier holds NO other lock of ours here: see hw_hg_copy_begin's caller, ic_begin), then go on
    // EXACTLY as before in this same gHgLock section. A timeout goes on too (the walk still refuses). Nothing pending: skipped.
    // build 0.0.511 (MEDIUM-1): ONLY a fully patched copy waits (`mayWait`, n48_hg_copy_may_wait). A waiting copy
    // lands right AFTER the walk, while the spared frame runs: a patched copy rewrites the bytes the frame fetches with the same
    // bytes, but an unpatched or poisoned one would write Apple's gfx10 bytes under it (RUN D's hang class). Such a copy bumps at
    // once, exactly as 0.0.509 (no switch 72) did, and the walk refuses (fail-closed); counted `unpatched`.
    uint32_t pw = N48_HG_PW_GO; uint64_t pwUs = 0ull;
    if (gHgPend.pending && !mayWait && (np || npoison || n48_hg_reg_overlaps(&gHg, vramLo, vramHi))) gHgPend.unpatched++;
    // build 0.0.532 (switch 72 M3): PRE as above (fully patched copies only) AND LIVE (a spared start-up fill until its own fence
    // lands: any bumping copy). M1/M2: this one load, then 0.0.511's wait exactly (the `else` binds the unchanged line below).
    if (gHgPend.m3) pw = hg_copy_wait_m3(l, (np || npoison) ? 1u : 0u, mayWait, vramLo, vramHi, &pwUs);
    else
    if (gHgPend.pending && mayWait)
        pw = n48_hg_copy_wait(&kHgWaitOps, l, &gHg, &gHgPend, reinterpret_cast<uintptr_t>(current_thread()), (np || npoison) ? 1u : 0u,
                              vramLo, vramHi, &pwUs);
    if (regSeqOut) *regSeqOut = gHg.reg_seq;   // build 0.0.496 F1: before this copy's own patches are registered
    const uint32_t overlaps = (np || npoison || n48_hg_reg_overlaps(&gHg, vramLo, vramHi)) ? 1u : 0u;
    const uint32_t bumped = n48_hg_copy_begin(&gHg, overlaps);
    hg88_copy_record(bumped, vramLo, vramHi, id);   // build 0.0.533 (switch 88): the record, in this same gHgLock section
    for (uint32_t i = 0; p && i < np; i++) n48_hg_reg_add(&gHg, p[i].vram, p[i].vram + p[i].nb);
    const uint64_t gen = gHg.gen; const uint32_t act = gHg.active;
    IOLockUnlock(l);
    if ((pw == N48_HG_PW_TIMEOUT || pw == N48_HG_PW_EXPIRED || pw == N48_HG_PW_TIMEOUT_LIVE) && gHgPendLogN < 16u) {
        gHgPendLogN++;
        // build 0.0.532 (M3): TIMEOUT_LIVE is the one timeout that is NOT fail-closed - the spared start-up fill's own fence did
        // not land within the bound, or (fix pass) PRE timed out AFTER its walk SPARED the frame (EXIT 3 not reached yet), so this copy
        // writes while that flight may still run: A FINDING. The other two read as before.
        HWLOG("heapwait72: the copy over VRAM [%#llx,%#llx) %s after %llu us waiting for %s (line %u of at most 16)",
              (unsigned long long)vramLo, (unsigned long long)vramHi,
              pw == N48_HG_PW_TIMEOUT_LIVE ? "TIMED OUT AFTER A SPARE (a finding)"
              : pw == N48_HG_PW_TIMEOUT ? "TIMED OUT" : "found the flag EXPIRED (a leak)",
              (unsigned long long)pwUs,
              pw == N48_HG_PW_TIMEOUT_LIVE ? "a spared start-up fill (its fence, or EXIT 3 after its walk) - it bumps now, while that flight may still run"
              : "a committed frame's walk - it bumps now, and that walk refuses (fail-closed, as without 72)", gHgPendLogN);
    }
    if (bumped)
        HWLOG("shaderheap62: copy over VRAM [%#llx,%#llx) OVERLAPS a substituted program (%u patch(es), %u unpatchable) - "
              "generation -> %llu (odd = in progress), %u overlapping copy/copies active; bumped BEFORE the copy's first write",
              (unsigned long long)vramLo, (unsigned long long)vramHi, np, npoison, (unsigned long long)gen, act);
    return bumped;
}

void hw_hg_copy_end(uint32_t clean, uint32_t vaOk, uint64_t vaLo, uint64_t vaHi, uint64_t vramLo, uint64_t vramHi,
                    const n48_hg_poison *add, uint32_t nadd, uint32_t npatched, uint32_t bytesPatched, uint32_t npatches,
                    uint64_t regSeq, uint64_t tok88)
{
    IOLock *l = __atomic_load_n(&gHgLock, __ATOMIC_ACQUIRE);
    if (!l) return;
    IOLockLock(l);
    if (npatched) { gHg.copies_patched++; gHg.programs_patched += npatched; gHg.bytes_patched += bytesPatched; }
    // build 0.0.496 F1: a clean copy that patched and poisoned nothing, alone in progress, prunes the ranges it replaced -
    // BEFORE n48_hg_copy_end, so `active` still counts this copy.
    const uint32_t pruned = n48_hg_reg_prune(&gHg, clean, npatches, nadd, regSeq, vramLo, vramHi);
    n48_hg_copy_end(&gHg, clean, vaOk, vaLo, vaHi, vramLo, vramHi, add, nadd);
    n48_hg88_close(&gHg, tok88);   // build 0.0.533 (switch 88): the record ends at this (second) bump's generation
    const uint64_t gen = gHg.gen; const uint32_t act = gHg.active;
    const uint64_t patched = gHg.copies_patched, poisoned = gHg.copies_poisoned;
    IOLockUnlock(l);
    if (npatched && clean && !nadd)
        HWLOG("shaderheap62: COPY PATCHED IN PLACE (#%llu) - %u program(s), %u byte(s) of our gfx1201 code were written INSIDE the "
              "copy over VRAM [%#llx,%#llx) (GPU VA %s%#llx): VRAM never held Apple's gfx10 bytes there; generation -> %llu, "
              "active %u", (unsigned long long)patched, npatched, bytesPatched, (unsigned long long)vramLo,
              (unsigned long long)vramHi, vaOk ? "" : "UNAVAILABLE ", (unsigned long long)vaLo, (unsigned long long)gen, act);
    else if (!clean || nadd)
        HWLOG("shaderheap62: COPY POISONED (#%llu) over VRAM [%#llx,%#llx) (GPU VA %s%#llx): %s, %u program range(s) could not be "
              "patched in the copy - every frame naming a poisoned range is refused until a later copy completes cleanly; "
              "generation -> %llu, active %u", (unsigned long long)poisoned, (unsigned long long)vramLo,
              (unsigned long long)vramHi, vaOk ? "" : "UNAVAILABLE (every frame refused) ", (unsigned long long)vaLo,
              clean ? "written and read back clean" : "NOT CLEAN (failed, a read-back mismatch, or a patch not overlaid in full)",
              nadd, (unsigned long long)gen, act);
    else
        HWLOG("shaderheap62: copy over VRAM [%#llx,%#llx) completed clean with nothing to patch (it overlapped the registry "
              "only) - generation -> %llu, active %u; %u registry range(s) it replaced pruned", (unsigned long long)vramLo,
              (unsigned long long)vramHi, (unsigned long long)gen, act, pruned);
}

void hw_hg_poison_sticky(const n48_hg_poison *e)
{
    IOLock *l = __atomic_load_n(&gHgLock, __ATOMIC_ACQUIRE);
    if (!l || !e) return;
    IOLockLock(l);
    n48_hg_poison_add_sticky(&gHg, e);
    const uint64_t gen = gHg.gen;
    IOLockUnlock(l);
    HWLOG("shaderheap62: DEAD RANGE POISONED FOR THE BOOT - a fast-copy chunk over VRAM [%#llx,%#llx) (GPU VA %s%#llx) did not "
          "see its fence land: a late SDMA write may still reach it, so no later clean copy clears this entry; generation %llu",
          (unsigned long long)e->vram_lo, (unsigned long long)e->vram_hi, e->va_ok ? "" : "UNAVAILABLE (every frame refused) ",
          (unsigned long long)e->va_lo, (unsigned long long)gen);
}

void hw_hg_note_substituted(uint64_t vram, uint32_t nb)
{
    IOLock *l = __atomic_load_n(&gHgLock, __ATOMIC_ACQUIRE);
    if (!l || !vram || !nb) return;   // kept only once 62 has been turned ON this boot
    IOLockLock(l);
    n48_hg_reg_add(&gHg, vram, vram + nb);
    IOLockUnlock(l);
}

// (a) THE TOP OF THE PASS. The switch is read HERE and only here for this frame; the generation is recorded here, BEFORE the
// frame's first program read, so any overlapping copy that starts afterwards moves it.
static __attribute__((noinline)) void hg_frame_begin_pass()
{
    const uint32_t on = hw_hg_on() ? 1u : 0u;
    gHgPendLatch = (on && gHgPendOn) ? 1u : 0u;   // build 0.0.510 (switch 72): read HERE and only here for this pass
    if (!on) { n48_hg_frame_begin(&gHgFrame, 0u, gXdC.judged + 1u, &gHg); return; }
    IOLockLock(gHgLock);
    n48_hg_frame_begin(&gHgFrame, 1u, gXdC.judged + 1u, &gHg);
    gHg.judged++;
    IOLockUnlock(gHgLock);
    // build 0.0.533 (switch 88): latched HERE, with 62's, for this pass: ON and the start-up window (a continuous arm before
    // CONTINUOUS START). After START the frame's r88 is 0 and every answer is 0.0.532's.
    n48_hg88_latch(&gHgFrame, gHg88On ? 1u : 0u, hg_startup_now());
}

// build 0.0.533 (switch 88): the judge's counts, called by hg_commit_judge under gHgLock (and gXdLock) right after the judge,
// only when 88 is latched for the pass. Arithmetic only; a commit-bound frame whose move 88 forgave (and that the judge answered
// OK) is noted for ONE rescue line, printed after the unlock by hg88_rescue_line. Nothing of switch 72's is read or written.
static __attribute__((noinline)) void hg88_judge_note(uint32_t wouldCommit)
{
    gHg.j88_judged++;
    const uint32_t moved = n48_hg88_moved(&gHg, &gHgFrame);
    if (moved == N48_HG_OK || !wouldCommit) return;
    uint32_t first = N48_HG88_RING;
    const uint32_t r = n48_hg88_eval(&gHg, &gHgFrame, &first);
    if (r != N48_HG88_SPARE) { if (r < N48_HG88_REASONS) gHg.j88_ref[r]++; return; }
    gHg.j88_spared[moved == N48_HG_IN_PROGRESS ? 0u : 1u]++;
    if (n48_hg_frame_poisoned(&gHg, &gHgFrame)) return;                    // the judge answers program-poisoned: no rescue
    const n48_hg88_rec *c = first < N48_HG88_RING ? &gHg.c88[first] : nullptr;
    gHg88RLo = c ? c->vram_lo : 0ull; gHg88RHi = c ? c->vram_hi : 0ull; gHg88RPid = c ? c->pid : 0;
    gHg88RNow = gHg.gen; gHg88RMoved = moved; gHg88Rescue = 1u;
}
static __attribute__((noinline)) void hg88_rescue_line()
{
    gHg88Rescue = 0u;
    if (gHg88LogN >= 16u) return;
    gHg88LogN++;
    HWLOG(N48_HG88_RESCUE_FMT, (unsigned long long)(gXdC.judged + 1u), n48_hg_reason_name(gHg88RMoved), (unsigned long long)gHg88RLo,
          (unsigned long long)gHg88RHi, gHg88RPid, gHgFrame.pid, gHgFrame.npg, (unsigned long long)gHgFrame.snap_gen,
          (unsigned long long)gHg88RNow, gHg88LogN);
}

// (c) THE COMMIT'S ANSWER for THIS frame (gXdC.judged + 1). `wouldCommit`: the frame was otherwise headed for COMMIT, so a
// refusal is counted and logged as a refused commit. OFF (latched): N48_HG_OK and nothing else.
static __attribute__((noinline)) uint32_t hg_commit_judge(uint32_t wouldCommit)
{
    if (!gHgFrame.on) return N48_HG_OK;
    IOLockLock(gHgLock);
    const uint32_t why = n48_hg_judge(&gHg, &gHgFrame, gXdC.judged + 1u);
    if (why != N48_HG_OK && wouldCommit && why < N48_HG_REASONS) gHg.refused[why]++;
    if (gHgFrame.r88) hg88_judge_note(wouldCommit);   // build 0.0.533 (switch 88): its counts (arithmetic, under gHgLock)
    // build 0.0.532 (switch 72 M3, item 3): the scope, latched HERE for the set just below - the pre-plane window (a continuous
    // arm before CONTINUOUS START). n48_hg_pend_set sets nothing under M3 outside it. M1/M2: this one load.
    if (gHgPend.m3) gHgPend.startup = hg_startup_now();
    // build 0.0.510 (switch 72, latched): an OK for a frame headed for COMMIT sets the flag IN THIS SECTION, so no overlapping
    // copy can bump between this judge and the flag (the copier checks and bumps in one gHgLock section).
    if (why == N48_HG_OK && wouldCommit && gHgPendLatch)
        n48_hg_pend_set(&gHgPend, reinterpret_cast<uintptr_t>(current_thread()), latch_now_us());
    const uint64_t gen = gHg.gen; const uint32_t act = gHg.active;
    IOLockUnlock(gHgLock);
    if (gHg88Rescue) hg88_rescue_line();   // build 0.0.533 (switch 88): the rescue line, after the unlock
    if (why != N48_HG_OK && wouldCommit && gHgLogN < 64u) {
        gHgLogN++;
        HWLOG("shaderheap62: COMMIT REFUSED for judged frame %llu - %s (generation at the verdict %llu%s, now %llu, active %u; "
              "%u program VA(s) recorded%s). Nothing is written; the frame is neutered at the source (line %u of at most 64)",
              (unsigned long long)(gXdC.judged + 1u), n48_hg_reason_name(why), (unsigned long long)gHgFrame.snap_gen,
              gHgFrame.snap_active ? " with a copy active" : "", (unsigned long long)gen, act, gHgFrame.npva,
              gHgFrame.pva_over ? " (list FULL)" : "", gHgLogN);
    }
    return why;
}

// (c) the gate answered COMMIT for `gateSeq`: keep THIS frame's record for its ring exemption.
static __attribute__((noinline)) void hg_commit_record(uint32_t gateSeq)
{
    // build 0.0.510 (switch 72, latched): the flag the judge set carries this frame's token seq, or is cleared when the gate
    // did not commit (gateSeq 0). 72 OFF for this pass: nothing.
    if (gHgPendLatch && gHgLock) {
        IOLockLock(gHgLock);
        n48_hg_pend_record(&gHgPend, gateSeq, reinterpret_cast<uintptr_t>(current_thread()));
        IOLockUnlock(gHgLock);
    }
    if (!gateSeq) return;
    gHgCommit = gHgFrame;
    gHgCommitSeq = gateSeq;
}

// (d) THE RING EXEMPTION'S ANSWER for the in-flight record's token `seq`: 1 = refuse (the IB is NOPed). A record that cannot be
// tied to its own verdict while 62 is ON (latched for it, or live now) refuses; with 62 OFF and never latched ON this is 0.
// Not counted here (the walk may ask several times, and an earlier clause may refuse first): the decisive refusals are
// gGn.exemptRefused[N48_GFXN_EX_HEAPGEN], and the existing `RING EXEMPTION for token seq N: heap-gen` line names them.
// build 0.0.510 (switch 72): the walk ANSWERS here, so it clears the committing frame's flag - AFTER its judge, in the same
// gHgLock section (n48_hg_walk_answer), or at once on the record-mismatch refusal. Nothing pending: the judge alone, as before.
static __attribute__((noinline)) uint32_t hg_exempt_refuse(uint32_t seq)
{
    if (gHgCommitSeq != seq || !seq) {
        hg_pend_clear(N48_HG_PCLR_WALK, seq, reinterpret_cast<uintptr_t>(current_thread()));
        return (gHgCommit.on || hw_hg_on()) ? 1u : 0u;
    }
    if (!gHgCommit.on) return 0u;
    IOLockLock(gHgLock);
    const uint32_t why = n48_hg_walk_answer(&gHg, &gHgCommit, &gHgPend, seq, reinterpret_cast<uintptr_t>(current_thread()));
    if (why == N48_HG_OK && gHgCommit.r88 && n48_hg88_rescued(&gHg, &gHgCommit)) gHg.j88_walk_spared++;   // build 0.0.533
    IOLockUnlock(gHgLock);
    return why != N48_HG_OK ? 1u : 0u;
}

// build 0.0.510: the switch-72 report (bare `72`, and after every change).
static void hg_pend_report_line(const char *why)
{
    IOLock *l = __atomic_load_n(&gHgLock, __ATOMIC_ACQUIRE);
    if (l) IOLockLock(l);
    const uint64_t now = latch_now_us();
    const uint64_t age = (gHgPend.pending && now >= gHgPend.set_us) ? now - gHgPend.set_us : 0ull;
    HWLOG(N48_HG_PEND_FMT, N48_HG_PEND_ARGS(gHgPendOn, why, &gHgPend, age));
    HWLOG(N48_HG_PEND_FMT2, N48_HG_PEND_ARGS2(&gHgPend));
    // build 0.0.532 (item 9): the M3 line, while M3 is in force or once it has ever held a flight LIVE (M1/M2 boots: two lines, as before).
    if (gHgPendOn == N48_HG72_M3 || gHgPend.live_sets || gHgPend.scope_skips) HWLOG(N48_HG_PEND_FMT3, N48_HG_PEND_ARGS3(&gHgPend));
    if (l) IOLockUnlock(l);
    if (gHgPendOn && !gHgOn) HWLOG("heapwait72: INERT - switch 62 is OFF (no heap generation, no copy ever waits)");
}

// build 0.0.533 (switch 88): its report (the verb, any M; and the bare `62` report once 88 has ever been ON this boot).
static void hg88_report_line(const char *why)
{
    IOLock *l = __atomic_load_n(&gHgLock, __ATOMIC_ACQUIRE);
    if (l) IOLockLock(l);
    HWLOG("heapgen88: switch 88 is %s%s; copy records pushed %llu (untracked %llu), evicted %llu (active %u), orphan ends %llu",
          gHg88On ? "ON (344, the start-up window only)" : "OFF (600, default)", why, (unsigned long long)gHg.c88_pushed,
          (unsigned long long)gHg.c88_untracked, (unsigned long long)gHg.c88_evicted, gHg.c88_lost_active,
          (unsigned long long)gHg.c88_orphan_ends);
    HWLOG(N48_HG88_FMT, N48_HG88_ARGS(gHg88On, &gHg));
    if (l) IOLockUnlock(l);
    if (gHg88On && !gHgOn) HWLOG("heapgen88: INERT - switch 62 is OFF (no heap generation to judge)");
}
static uint32_t gHg88Ever { 0u };      // 88 was ON at some point this boot (the bare `62` report then carries its lines)

static void hg_report_line(const char *why)
{
    IOLock *l = __atomic_load_n(&gHgLock, __ATOMIC_ACQUIRE);
    if (l) IOLockLock(l);
    gHg.ex_refused = gGn.exemptRefused[N48_GFXN_EX_HEAPGEN];   // the decisive ring-exemption refusals (the walk's own count)
    HWLOG(N48_HG_FMT, N48_HG_ARGS(gHgOn, why, &gHg));
    HWLOG(N48_HG_FMT2, N48_HG_ARGS2(&gHg));
    if (l) IOLockUnlock(l);
    if (gHg88Ever) hg88_report_line(" (with switch 62's report)");   // build 0.0.533: a boot that never turned 88 ON prints as 0.0.532
}

// One program: read its bytes through the client's page table and identify them. `stage` is the scan's PGM index (PS 0, VS 1, ...).
// The memo answers first: m4c1 spent 224 of 240 identifications re-reading the same 16 programs, and gfxcap1's capture
// shows each program VA holding the same bytes every time (24 distinct (VA, content) pairs over 24 VAs and 561 reads) while
// every IB checksum differs - so the VA is the key and the IB is not.
static void gfxsrc_identify_pgm(const GfxcVm &vm, uint64_t va, uint32_t stage, int32_t pid, n48_xv_program *p) {
    // 0.0.405 (K1 — ): THE FRAME'S IDENTIFIED-FILL FLAG, from THIS frame's own fragment program, computed HERE in
    // the gather — BEFORE the policy divisor, which cannot wait for the policy to name the in-force PS because deciding
    // whether to run that policy is what it does. Switch-gated: OFF, no read and no comparison. It is the same match the
    // 0.0.404 profile does later, from the same bytes (xlat12_shader_id_match + gfxsrc_id_is_fill by NAME); the program memo
    // cannot answer it (the memo stores a key, not the identity), so a hit is not a fill and only a fresh read is.
    // build 0.0.515 D1: ONLY when the divisor can skip a frame (gfx_fillset.h n48_fs_fill_read_wanted): the
    // flag's one reader is the divisor bypass, which cannot change a policy run at 1 in 1. D2: its MM holds are DECIDE's `fill`.
    if (n48_fs_fill_read_wanted(gFs.on, stage, gXdFrameFill, gXdPolicyEvery)) {
        Navi48MmSubScope mmSubF(N48_MMT_D_FILL);
        uint32_t Lf = 0;
        const uint32_t gotf = gfxsrc_read_program(vm, va, Lf);
        if (gotf) {
            const int fid = xlat12_shader_id_match(0u, gXdPgm, gotf);
            if (fid >= 0 && gfxsrc_id_is_fill(fid)) gXdFrameFill = 1u;
        }
    }
    Navi48MmSubScope mmSubP(N48_MMT_D_PGM);   // build 0.0.515 D2: the memo check and a re-identification (every return)
    const uint64_t epoch = navi48_shadercache_epoch();
    uint32_t needCheck = 0, checkDw = 0;
    if (n48_sd_memo_get(&gXdMemo, epoch, va, p, &needCheck, &checkDw)) {
        if (!needCheck) return;
        // 0.0.310: the row says these bytes are OURS. One dword decides whether it still holds - a single
        // page mapping, against the 512-dword read, cache lookup and image compares a full re-identification costs.
        uint32_t seen = 0;
        if (gfxc_read(vm, va, &seen, 1u, nullptr) == 1u && n48_sd_memo_ours_ok(&gXdMemo, va, seen)) return;
        // stale or unreadable: fall through and identify it properly
    }
    uint32_t L = 0;
    const uint32_t got = gfxsrc_read_program(vm, va, L);
    if (!got) { n48_sd_identify(p, 0, 0, 0, 0, 0, 0); n48_sd_sample_pgm(&gXd, pid, stage, va, 0, 0, nullptr, 0); return; }
    sc_match m {};
    const int st = sc_lookup(&gXdSc, reinterpret_cast<const uint8_t *>(gXdPgm), (size_t)got * 4u, &m);
    const uint32_t hit = (st == SC_OK && m.verified) ? 1u : 0u;
    uint32_t oursHit = 0; uint64_t oursKey = 0;
    // build 0.0.484: gfx_subst_caps.h's n48_xd_ours_find is the loop that stood here, byte for byte.
    if (!hit) oursHit = n48_xd_ours_find(gXdPgm, got, gXdSubst, gXdSubstRow, gXdSubstN, &oursKey) ? 1u : 0u;
    const uint64_t observed = L ? gcap_sc_key(gXdPgm, L) : 0ull;
    // 0.0.311: SC_F_RELOCATE counts as "we hold a translation" just as SC_F_SUBSTITUTE does. Without
    // this the rung above answers program-no-translation for a key whose image we ship, which is how
    // RectPosTexFast_VS blocked every SecurityAgent frame.
    n48_sd_identify(p, hit, (m.flags & (SC_F_SUBSTITUTE | SC_F_RELOCATE)) ? 1u : 0u, m.key, oursHit, oursKey, observed);
    n48_sd_memo_put(&gXdMemo, epoch, va, p, got ? gXdPgm[0] : 0u);
    if (p->key_class == N48_XV_PGM_KEY_UNKNOWN)
        n48_sd_sample_pgm(&gXd, pid, stage, va, observed, L, gXdPgm, got < 8u ? got : 8u);
}

// 0.0.311: identification, then THE ARENA. The relocation answer is taken OUTSIDE the memo on purpose and
// on every path: the memo is keyed on (epoch, VA) and remembers what the BYTES are, which is a different question from
// where our copy of that program currently lives. `accel gfxneuter 6` can place a program after frames have already
// been judged, and a memo row written before that upload would otherwise say "not relocated" for the rest of the epoch.
// The lookup is a linear scan of at most N48_RELOC_ROWS rows already in memory - no page mapping, nothing to cache.
// build 0.0.533 (switch 88, an internal design note "Frame side"): under gXdLock, BEFORE the program's VA is recorded and before
// the memo: the pid, and - the first time this pass names the VA - every 4 KiB page of [va, va + kXdPgmDwords * 4) mapped through
// the submitter's page table (gfxc_page: gXdLock -> gVramMmLock, the existing order; gHgLock is not taken) and converted to its
// VRAM offset. A page that is host memory or cannot be mapped (or converted), or a FULL list, makes the frame UNRESOLVED (refused
// under 88 whenever the generation moved). Only when 88 is latched for the pass.
static_assert(N48_HG88_PGM_BYTES == kXdPgmDwords * 4u, "switch 88's program window is the identification window");
static __attribute__((noinline)) void hg88_note_program(const GfxcVm &vm, uint64_t va, int32_t pid)
{
    n48_hg88_note_pid(&gHgFrame, pid);
    if (n48_hg88_va_known(&gHgFrame, va)) return;
    Navi48MmSubScope mmSub88(N48_MMT_D_PGM);
    const uint64_t lo = va & ~0xfffull, hi = (va + (uint64_t)N48_HG88_PGM_BYTES + 0xfffull) & ~0xfffull;
    for (uint64_t pg = lo; pg < hi; pg += 0x1000ull) {
        uint64_t base = 0; bool sys = false, ok = false;
        const uint64_t off = (gfxc_page(vm, pg, base, sys) && !sys) ? vmib_to_vram_off(base, vm.fbStart, vm.vramSize, ok) : 0ull;
        n48_hg88_note_page(&gHgFrame, off, ok ? 1u : 0u);
    }
}

static void gfxsrc_identify(const GfxcVm &vm, uint64_t va, uint32_t stage, int32_t pid, n48_xv_program *p) {
    if (gHgFrame.r88) hg88_note_program(vm, va, pid);   // build 0.0.533 (switch 88): the pages, before the VA and the memo
    if (gHgFrame.on) n48_hg_frame_note_pva(&gHgFrame, va);   // build 0.0.495 (b): the latched switch 62 only
    gfxsrc_identify_pgm(vm, va, stage, pid, p);
    uint32_t roff = 0, placed = 0;
    if (p->key_class != N48_XV_PGM_KEY_UNKNOWN && p->key) {
        gRelocS.lookups++;
        if (n48_reloc_find(&gReloc, p->key, gRingMap.vaBase, &roff)) { gRelocS.lookupHits++; placed = 1u; }
    }
    n48_sd_relocation(p, placed);
}

// ---------------------------------------------------------------------------
// — THE PER-STAGE RESOLVER, and the IB policy run over a real frame.
// ---------------------------------------------------------------------------
// Everything a client frame meets is now built; this is the caller that ties it together. For each of Apple's encoder
// segments the decide path runs xlat12's draw translator into a SCRATCH buffer and throws the output away - nothing is
// written to the client, nothing reaches the ring - purely so the verdict can say WHICH segment the policy refuses and
// on what. Until now `nseg` was left 0 and every frame that got past its programs answered `segment-policy` with detail
// 0, meaning only "nothing has been accepted"; it can now answer "segment 3 refused at register 0x28c8c".
// The translator asks us, per stage, which program an address holds: we read the bytes there through the SUBMITTER'S
// page table and match them against the identity table (whole length + FNV, never a head - measured nine groups of
// programs sharing their first four instructions, one across six). A match fills that stage's register words from its
// own row; no match refuses the segment, which is the honest answer and not a guess.
// build 0.0.484 (GLASS.md Q2 K5): gfx_subst_caps.h's N48_XD_ID_DWORDS, deliberately LEFT at 512 - raising it would cost
// every mode-OFF ask ~2.6x in MM traffic. The two glass identities (1271/1269 dwords) are beyond it, so they are
// identifiable only under switch 38 mode T/T+M (the decide recipes' `gfxneuter-550`); gfxsrc_idcap_boot_report names every
// identity row this window cannot reach, once per boot.
static constexpr uint32_t kXdIdDwords = N48_XD_ID_DWORDS;   // the identity window; raised the suite's to the same number
static uint32_t *gXdOut { nullptr };             // scratch for the discarded translation, kXdIbDwords
// 0.0.352 — X1. THE CANDIDATE and THE READ-BACK, both kXdIbDwords.
// `gXdNew` is the whole rewritten IB, assembled as the policy pass translates: it starts as a byte copy of Apple's own IB (so
// the two-dword segment heads and anything no segment covers are Apple's bytes verbatim, never zeros), and each segment's
// translation lands at that segment's own offset. The draw policy's layout is IN PLACE and *out_len == n on success, so the
// candidate is exactly as long as the original and the INDIRECT_BUFFER length Apple writes stays true.
// `gXdBack` is what came back out of the client's pages afterwards. It is compared against the candidate, dword for dword,
// and that count is the only thing that may produce `commit_ok`.
static uint32_t *gXdNew  { nullptr };
static uint32_t *gXdBack { nullptr };
// 0.0.352: the COMMIT mode, and why it is not the arm level. `gXdArm` is OFF or DECIDE until `accel gfxneuter 4 | 1 << 8`
// arms the one-shot (0.0.371); until 0.0.370 that verb was a refusal and the LIVE rewrite below was unreachable by
// construction. `gXdCommitMode` is a separate, weaker switch for the UNARMED REHEARSAL: at 1 the whole gate runs
// on real frames with the WRITE REPLACED BY NOTHING - pages walked for host-memory writability, the IB read back, and the
// read-back compared against the bytes we gathered - so the page walk, the read path and the comparator are measured on the
// live compositor's own IBs without a single byte of Apple's memory changing. It can never commit anything: n48_cm_gate's
// first rung is `arm == COMMIT`.
enum : uint32_t { kXdCommitOff = 0u, kXdCommitDry = 1u };
static volatile uint32_t gXdCommitMode { kXdCommitOff };
static constexpr uint32_t kXdCommitMax = 64u;    // dry runs per boot: each re-reads a whole IB on Apple's submit thread
static n48_cm_stats gXdCm {};
static n48_cm_token gXdCmToken {};               // the frame whose rewrite was verified; seq 0 until one has been
static uint32_t     gXdCmSeq { 0 };
// 0.0.359: the seq of the token n48_cm_gate answered N48_CM_OK for on a LIVE rewrite, and 0 after any other
// answer. gXdCmToken is set when the rewrite reads back (before the gate); this is the separate record that the GATE said
// COMMIT for that very token - the ring exemption requires both.
static uint32_t     gXdCmGateSeq { 0 };
// build 0.0.531 item 3 (the instrument bug): the LAST non-zero gate seq, kept apart from gXdCmGateSeq (which is
// cleared once per frame, so the COPIED line always printed 0). Written only where the gate sets gXdCmGateSeq; read only by logs.
static uint32_t     gXdCmGateSeqLast { 0 };
// 0.0.371 — THE ONE-SHOT. found that `accel gfxneuter 4` was a PHANTOM LEVER: it refused, and `gXdArm` had
// two assignments in the whole tree, DECIDE and OFF. The lever exists now, and it is a ONE-SHOT: `4 | 1 << 8` moves this to
// ARMED and `gXdArm` to COMMIT, the gate answering N48_CM_OK for ONE frame moves it to SPENT, and that frame's submission
// returning moves it to DONE and `gXdArm` back to DECIDE. A new frame is handed COMMIT only in ARMED (n48_cm_shot_level), so
// the second frame is stopped by SPENT rather than by the level variable - which matters, because the ring walk's exemption
// reads `gXdArm` AFTER the gate, inside Apple's own call, and a level written back at the gate would NOP the very IB we had
// just committed. gfx_commit.h carries the state machine and the reasoning; this is only its storage.
static n48_cm_shot  gXdShot {};
static uint64_t     gXdShotSpentUs { 0 };        // when the gate answered OK, for the disarm line's own arithmetic

// =============================================================================================================================
// build 0.0.532 (; an internal design note) — SWITCH 72 M3's KEXT STEPS (gfx_heapgen.h holds every decision).
// gHgLock stays a leaf: each helper below takes it alone or under gXdLock (the existing order), and calls nothing under it but
// gfx_heapgen.h's arithmetic. Every call site is guarded by one load (M1/M2 and M3 with nothing LIVE: nothing else runs).
// =============================================================================================================================
static_assert(N48_HG_LIVE_AGE_US == kKsFlightUs, "M3's LIVE age is the flight bound");
// item 3: the pre-plane window - a continuous arm that has not reached CONTINUOUS START (asked by hg_commit_judge under gXdLock).
static uint32_t hg_startup_now() { return (gXdShot.cont && gXdShot.cont_start_us == 0ull) ? 1u : 0u; }
// item 4: right after this frame's ring push, its owned fence slot and value go onto PRE (only the PRE this thread set for `seq`).
static __attribute__((noinline)) void hg_pend_fence(uint32_t seq, uint64_t vramOff, uint32_t want)
{
    IOLock *l = __atomic_load_n(&gHgLock, __ATOMIC_ACQUIRE);
    if (!l) return;
    IOLockLock(l);
    (void)n48_hg_pend_fence(&gHgPend, seq, reinterpret_cast<uintptr_t>(current_thread()), vramOff, want);
    IOLockUnlock(l);
}
// item 5: THE ONE PROMOTE/CLEAR DECISION at the commit hook's EXIT 3, keyed on the walk's answer `exWhy`; and the post-START
// heap-gen walk-NOP counter (item 3). The committing thread's PRE only (exits 1, 2 and 4 remain hg_pend_exit's).
static __attribute__((noinline)) void hg_pend_exit3(uint32_t seq, uint32_t exWhy)
{
    IOLock *l = __atomic_load_n(&gHgLock, __ATOMIC_ACQUIRE);
    if (!l) return;
    IOLockLock(l);
    if (exWhy == N48_GFXN_EX_HEAPGEN && gXdShot.cont && gXdShot.cont_start_us) gHgPend.walknop_post_start++;
    const uint32_t x3 = n48_hg_pend_exit3(&gHgPend, seq, exWhy == N48_GFXN_EX_SPARED ? 1u : 0u,
                                          reinterpret_cast<uintptr_t>(current_thread()), latch_now_us());
    const uint64_t off = gHgPend.fence_off; const uint32_t want = gHgPend.want;
    IOLockUnlock(l);
    if ((x3 == N48_HG_X3_PROMOTED || x3 == N48_HG_X3_FENCELESS) && gHgM3LogN < 16u) {
        gHgM3LogN++;
        if (x3 == N48_HG_X3_PROMOTED)
            HWLOG("heapwait72: M3 token seq %u SPARED in the start-up window - held LIVE: an overlapping heap copy now waits (at most "
                  "%u us) until this flight's own fence at vram+%#llx reads %#x (line %u of at most 16)", seq, N48_HG_WAIT_US,
                  (unsigned long long)off, want, gHgM3LogN);
        else
            HWLOG("heapwait72: M3 token seq %u SPARED with NO FENCE - cleared at once (fence-less: 0.0.511's behaviour, a copy may "
                  "land under the running frame) (line %u of at most 16)", seq, gHgM3LogN);
    }
}
// item 7: LIVE ends by a retirement the ring saw (RET_POLL at the judged-frame poll, RET_EXPIRY at switch 65's expiry poll), both
// under gXdLock. Nothing LIVE: no lock.
static __attribute__((noinline)) void hg_pend_retired(uint32_t seq, uint32_t why)
{
    IOLock *l = __atomic_load_n(&gHgLock, __ATOMIC_ACQUIRE);
    if (!l || !__atomic_load_n(&gHgPend.live, __ATOMIC_RELAXED)) return;
    IOLockLock(l);
    (void)n48_hg_pend_retired(&gHgPend, seq, why);
    IOLockUnlock(l);
}
// item 7: FLIGHT_EXPIRED - after n48_fr_expire (under gXdLock), the LIVE flight's own ring entry reads EXPIRED.
static __attribute__((noinline)) void hg_pend_flight_expired()
{
    IOLock *l = __atomic_load_n(&gHgLock, __ATOMIC_ACQUIRE);
    if (!l || !__atomic_load_n(&gHgPend.live, __ATOMIC_RELAXED)) return;
    IOLockLock(l);
    uint32_t idx = N48_FR_CAPACITY;
    const uint32_t s = gHgPend.live_seq;
    if (gHgPend.live && n48_fr_find(&gKsRing, s, &idx) && idx < N48_FR_CAPACITY && gKsRing.e[idx].state == N48_FR_EXPIRED)
        (void)n48_hg_pend_retired(&gHgPend, s, N48_HG_LCLR_FLIGHT_EXPIRED);
    IOLockUnlock(l);
}
// item 11 (a): EXIT 3 with a non-spared answer - a committed fill member with this seq is marked walk-NOPed (report only).
static __attribute__((noinline)) void fs_note_walk_nopped(uint32_t seq)
{
    if (n48_fs_note_nopped(&gFs, &gFsNop, seq)) fs_nop_line();
}

// C5 part 2 (an internal design note Q2, build 0.0.460) — SWITCH 41's OWN PARAMETERS, "frozen into the shot
// at the arm (`4 | 1 << 8`), like switch 20" (gXdShotBudget below). Both 0 is OFF (the default and the boot
// value): the arm verb reads these and, ONLY if `gXdContN` is non-zero, arms a CONTINUOUS shot instead of a
// one-shot. Neither is touched by anything but `gfxneuter 41`, so a boot that never throws it arms exactly as
// 0.0.451 did (gXdContN stays 0 and the arm's own `if (gXdContN)` branch is never taken).
static volatile uint32_t gXdContN { 0u };        // N, 1..N48_CM_CONT_N_MAX (1022,; 0x3FF clears); 0 = no continuous arm requested
// build 0.0.473 item 1 — T AS THE VERB DECODED IT (n48_cm_sw41_decode): the raw field, its unit (bit 28: 0 is
// 0.0.472's 10-ms units, 1 is 100-ms units) and the microseconds the arm freezes into the shot. All three are written
// together by `gfxneuter 41` alone, and all three are 0 when no continuous arm is requested. With bit 28 clear,
// gXdContTUs is gXdContT * 10000 - exactly 0.0.472's `gXdContT10ms * 10000ull`.
static volatile uint32_t gXdContT { 0u };        // T field, 1..500 (10-ms units) or 1..600 (100-ms units); 0 = none
static volatile uint32_t gXdContTUnit100 { 0u }; // 1: gXdContT is in 100-ms units (bit 28 was set)
static volatile uint64_t gXdContTUs { 0u };      // T in microseconds, 1..N48_CM_CONT_T_MAX_US (60 s); 0 = none
// build 0.0.543 item D (switch 102, gfx_commit.h n48_cm_sw102_decode): 1 when the standing request was set by switch 102 (N up to
// N48_CM_CONT_N_MAX_EXT, T up to N48_CM_CONT_T_MAX_US_EXT); the arm then uses n48_cm_shot_arm_cont_ext_us. Switch 41's SET and CLEAR
// and switch 102's CLEAR write 0, so with switch 102 never sent this is 0 and the arm is 0.0.542's.
static volatile uint32_t gXdContExt { 0u };
// C5 part 2 (Q2) — THE ARM-REFUSAL MARGIN: "the frame cap has room for N plus a margin". 64, matching this file's
// own kXdCommitMax (the dry-rehearsal cap) - headroom for judged-but-not-committing frames (fills, refusals,
// DECIDE-level frames) that occur alongside the N commits without the cap starving mid-run.
// build 0.0.517: there is no cap to starve any more (capRoom is 1 at the arm verb); kept for the 0x10 line's text.
static constexpr uint32_t kXdContCapMargin = 64u;

// C5 part 2 (Q2) — THE SNAPSHOTS TAKEN AT A CONTINUOUS ARM. "The frame top compares every counter against
// snapshots taken at the arm" (C5-CONTINUOUS.md Q2's own words): each of the six "rising counter" stops reads one
// of these against the SAME counter's live value, through n48_cm_shot_stop_if_rose (gfx_commit.h), which is what
// keeps the six comparisons to one reviewed function rather than six ad-hoc ones. All zero while no continuous
// arm has ever run this boot, which is inert exactly like every other C5 field.
static struct {
    uint64_t withdrawnWhileLive;    // gKsD.withdrawnWhileLive at the arm
    uint64_t freedUnderDefer;       // gKsD.freedUnderDefer at the arm
    uint64_t latchedInWindow;       // gKsD.latchedInWindow at the arm
    // F(smaller) (0.0.461 review) — THE RAW fault status word at the arm, not gVmFaultLatched's COUNT (which
    // re-increments every judged frame a pre-existing, never-cleared latch is re-read - see the stop site's own
    // comment). 0 means "clear at the arm"; a VM_FAULT stop fires only on the transition 0 -> non-zero.
    uint32_t vmFaultLo;
    uint64_t ringExpired;           // gKsRing.expired at the arm (report-only after F5; no longer a stop input)
    uint64_t fenceCorrupt;          // gKsFenceCorrupt at the arm
    uint64_t ringOutOfOrder;        // gKsRing.outOfOrder at the arm
    // F5 (0.0.461 review) — gXdContFenceLate4Polls at the arm (see that counter's own declaration).
    uint64_t fenceLate4Polls;
} gXdContArmSnap {};

// F5 (0.0.461 review) — FENCE-LATE, PER-COMMITTED-ENTRY, AT 4 POLLS OR 250 ms - never gKsRing.expired (which uses
// kKsFlightUs = 2 s and ALSO fires for NOT_RUN entries, mislabelling them "FENCE EXPIRED WITHOUT RETIRING").
// Tracked per RING SLOT (gXdContEntryPolls[i] keyed by that slot's OWN seq, so a slot reused for a LATER commit
// after reclamation starts its own count fresh - the seq mismatch is the reset signal, exactly as the ring's own
// per-entry `seq` field already lets a caller tell "the same flight" from "a different one now occupying this
// slot" apart). `flagged` is set once per entry that crosses the threshold, so gXdContFenceLate4Polls (the rising
// counter the stop sequence compares) is incremented exactly once per LATE entry, not once per judged frame it
// stays late.
static constexpr uint32_t kXdContFenceLatePolls = 4u;
static constexpr uint64_t kXdContFenceLateUs = 250000ull;
typedef struct { uint32_t seq; uint32_t polls; uint32_t flagged; } n48_cont_entry_poll;
static n48_cont_entry_poll gXdContEntryPolls[N48_FR_CAPACITY] {};
static uint64_t gXdContFenceLate4Polls { 0u };

// C5 part 2 (Q3) — THE CONTINUOUS ARM'S OWN LOGGING STATE. `commits` is spends charged THIS ARM (reset at the
// continuous arm, unlike gXdCm.commits which is a boot total); the first kXdContLogFullCommits print every line
// their own site already prints in full (the SPENT line, the flightring RETIRED line), and every commit past that
// is folded into the periodic summary line (per kXdContLogSummaryEvery commits, or once a second, whichever comes
// first) instead. `lastSummaryUs`/`lastSummaryCommit` mark where the last summary left off; `ringOccMax` is the
// live-entry high-water mark observed while this arm stands. Refusals, withdrawals and stops are NEVER folded in
// here - every one of those already prints its own line, uncapped, at its own site.
static constexpr uint32_t kXdContLogFullCommits = N48_CM_CONT_LOG_FULL_COMMITS;   // Q3: "the first K = 8 commits ... in full"
static constexpr uint32_t kXdContLogSummaryEvery = 32u;    // Q3: "one summary line ... per 32 commits or per second"
static constexpr uint64_t kXdContLogSummaryUs = 1000000ull;
static constexpr uint32_t kXdContXdumpCap = 96u;           // Q3: "cap xdump at 96"
static struct {
    uint32_t commits;
    uint32_t retiredLines;      // the flightring RETIRED lines actually printed this arm (capped at kXdContLogFullCommits)
    uint32_t xdumpLines;        // the "xdump:" lines actually printed this arm (capped at kXdContXdumpCap)
    uint64_t suppressed;        // lines this arm's own caps left out (RETIRED + xdump + anything summarised)
    uint32_t lastSummaryCommit;
    uint64_t lastSummaryUs;
    uint32_t ringOccMax;        // the flight ring's own live-entry high-water mark this arm
    // Q3's summary fields, all THIS ARM's own counts unless noted otherwise in the format string's own comment.
    uint64_t ksWritten, ksNoOp, ksRefused;   // hook_gfxCommitIB's own keystone verdict, by outcome
    uint64_t walkBitsOk;                     // kr.walkBits == kKsWalkNeed, whenever the keystone actually ran
    uint64_t fencePlaced, fenceOurs, fenceLate;   // pushed with a real fence / RETIRED / EXPIRED (non-NOT_RUN), this arm
    uint64_t fenceLateNotRun;   // F5: NOT_RUN expiries, labelled apart - never a "late fence" (there is no fence to be late)
    uint64_t eopSumUs, eopMaxUs, eopCount;   // end-of-pipe latency (now - the entry's own at_us), at RETIRED
    // build 0.0.473 item 2 — THE PER-ARM CAPS FOR A 60-s WINDOW (gfx_commit.h's n48_cm_cont_log_take /
    // n48_cm_cont_log_commit, host-driven over 600 commits by gfx_commit_test's cont_log_caps_checks).
    uint32_t fullCommits;       // commits whose routine lines printed in full (capped at N48_CM_CONT_LOG_FULL_COMMITS)
    uint32_t commitFull;        // THIS commit's answer, taken ONCE at the spend; the keystone/hook lines read it
    uint32_t pollLines;         // fence828 POLL lines printed this arm (N48_CM_CONT_LOG_POLL_LINES)
    uint32_t applyLines;        // kstone-defer APPLYING lines printed this arm (N48_CM_CONT_LOG_APPLY_LINES)
    uint32_t refusalLines;      // refusal/withdrawal lines printed this arm (N48_CM_CONT_LOG_REFUSAL_LINES)
    uint64_t refusalSuppressed; // refusal/withdrawal lines the cap left out (their counts stay on every read)
} gXdContLog {};
// build 0.0.473 item 2 — the kext's wrappers over the pure caps. `gXdShot.cont` is 0 for a one-shot, DECIDE, and
// a continuous shot already DONE (gfx_commit.h item 3), and then every one of these answers true: 0.0.472's lines.
static bool xd_cont_apply_line()
{
    return n48_cm_cont_log_take(gXdShot.cont, &gXdContLog.applyLines, N48_CM_CONT_LOG_APPLY_LINES,
                                &gXdContLog.suppressed) != 0u;
}
static bool xd_cont_refusal_line()
{
    return n48_cm_cont_log_take(gXdShot.cont, &gXdContLog.refusalLines, N48_CM_CONT_LOG_REFUSAL_LINES,
                                &gXdContLog.refusalSuppressed) != 0u;
}
static inline bool xd_cont_poll_line()
{
    return n48_cm_cont_log_take(gXdShot.cont, &gXdContLog.pollLines, N48_CM_CONT_LOG_POLL_LINES,
                                &gXdContLog.suppressed) != 0u;
}
// A routine line of the CURRENT commit (its answer was taken once, at the spend).
static inline bool xd_cont_commit_line()
{
    return n48_cm_cont_log_commit(gXdShot.cont, gXdContLog.commitFull, &gXdContLog.suppressed) != 0u;
}
// A line of the CURRENT commit that is a REFUSAL when `refusal` is true: printed in full with the commit's routine
// lines (the first K commits), and past them from the arm's shared refusal budget instead of being suppressed.
static inline bool xd_cont_line(bool refusal)
{
    if (n48_cm_cont_log_commit(gXdShot.cont, gXdContLog.commitFull, nullptr)) return true;
    if (refusal) return xd_cont_refusal_line();
    gXdContLog.suppressed++;
    return false;
}
// C5 part 2 (Q3) — the last commit's own timestamp, for the stop line's "last-commit-minus-start". Boot-wide (like
// gXdShotSpentUs itself), but only ever read while `gXdShot.cont` was true at the moment of the read.
static uint64_t gXdContLastCommitUs { 0u };

// ═══════════════════════════════════════════════════════════════════════════════════════════════════════════════════════
// build 0.0.498 ( RUN H, RUN H2) — SWITCH 65: END OF PIPE ASKED AT THE DEFERRAL'S EXPIRY.
// `gfxneuter 65 | M << 8`: M 1 ON (= 321), M 2 OFF (= 577, the default and the boot value), bare `65` reads and changes
// nothing. Joins the continuous mid-arm guard (n48_cm_cont_switch_refused). hook_unmapVA latches it ONCE per call (`ks65`).
// WHERE THE EXPIRY IS DETECTED: in hook_unmapVA, on the thread of whichever client's unmap arrives (Apple's unmapVA
// caller: in RUN H/H2 the unmap that came after WindowServer's ~5 s pause, fire #46), at the ring-wide verdict
// n48_fr_defer_verdict == NOW_TIMEOUT. hook_unmapVA holds NO lock of ours there: only its own withdrawal marker (an
// atomic counter, not a lock), and none of Apple's that the decide path waits on is known (SUSPECTED, as 0.0.497 recorded
// for this path). THE JUDGED FRAME never sees the expiry: n48_fr_expire runs after its own poll, so a judged frame always
// asks the fence first - the unmap was the only place the order was wrong, and it is the only place this changes.
// WHAT RUNS: gXdLock by IOLockTryLock only (the pattern gfxsrc_desc_unmap already uses on this same path; the decide path
// holds it across a whole frame, so we never wait: busy = nothing read and today's withdrawal). Under it, the pure
// n48_fr_expiry_poll reads each committed, fenced, past-bound entry's OWN owned slot ONCE with navi48_vram_read_mm - the
// same read the judged-frame ring poll performs (gVramMmLock inside gXdLock: the existing gXdLock -> gVramMmLock order) -
// and retires on the entry's exact epoch|ordinal only, through the unchanged n48_fr_poll_entry. The per-retirement
// bookkeeping is the judged-frame poll's own: the OUT-OF-ORDER question and count, the arm's fence-OURS and EOP latency,
// the capped RETIRED line. Reclamation is left to the next judged frame (so a tgtsample AFTER still finds its flight).
// NOTHING NEW IS WRITTEN: no register, no page table, nothing of Apple's - the read's MM index select is the existing read
// primitive's own, and the only stores are to our flight ring and our counters. The withdrawal that follows (if nothing
// live remains) is 0.0.253's unchanged block, now reached with verdict NOW_EOP instead of NOW_TIMEOUT.
static struct {
    uint64_t checks, busy, polled, unreadable, other, retired, cleared, withdrawn, deferred, ooo;
    uint32_t lines;
} gKsX {};
static constexpr uint32_t kKsXLogCap = 32u;
static n48_fr_xret gKsXRet[N48_FR_CAPACITY] {};   // file scope (16 x 40 B): written and read only under gXdLock
static uint32_t ks_x_read(void *, uint64_t off, uint32_t *val) { return navi48_vram_read_mm(off, val, 1) ? 1u : 0u; }
static void ksexp_report_line(const char *how)
{
    HWLOG(N48_FR_X_REPORT_FMT, gKsEopExpOn ? "ON" : "OFF (default)", how,
          (unsigned long long)gKsX.checks, (unsigned long long)gKsX.busy, (unsigned long long)gKsX.polled,
          (unsigned long long)gKsX.unreadable, (unsigned long long)gKsX.other, (unsigned long long)gKsX.retired,
          (unsigned long long)gKsX.cleared, (unsigned long long)gKsX.withdrawn, (unsigned long long)gKsX.deferred,
          (unsigned long long)gKsX.ooo);
}
// build 0.0.534 ( RUN AF, ranked item 2; gfx_ks90.h): SWITCH 90, THE EXPIRY CHECK DEFERS ON A BUSY gXdLock.
// `90 | M << 8`: M 1 ON (= 346), M 2 OFF (= 602, the default and the boot value), bare `90` reads. Joins the continuous mid-arm guard.
// Acts only inside ks_eop_at_expiry (so only with switch 65 ON), only when IOLockTryLock(gXdLock) FAILED and the verdict is still
// N48_KSD_NOW_TIMEOUT: while the oldest live flight is younger than 2 x kKsFlightUs the verdict becomes N48_KSD_DEFER, and
// hook_unmapVA's ordinary deferral follows (marker released at once, no clear, request recorded). Past the cap: today's withdrawal.
// Reads the switch once per busy check; writes only this verdict and its own counters.
static volatile uint32_t gKs90On { 0u };
static n48_ks90_stats gKs90 {};
static constexpr uint32_t kKs90LogCap = 32u;
static_assert(N48_KS90_CAP_MULT * kKsFlightUs == 4000000ull, "switch 90's hard cap is 2 x the 2 s flight bound");
static void ks90_report_line(const char *why)
{
    HWLOG(N48_KS90_REPORT_FMT, gKs90On ? "ON (346)" : "OFF (602, default)", why, (unsigned long long)gKs90.busy,
          (unsigned long long)gKs90.deferred, (unsigned long long)gKs90.capped, (unsigned long long)gKs90.torn);
}
// Called by ks_eop_at_expiry only when the lock was BUSY (nothing read). 1 = the verdict is now N48_KSD_DEFER.
static __attribute__((noinline)) uint32_t ks90_busy(const void *self, uint32_t ctxSeq, uint32_t fire, uint32_t *kdv, uint32_t nowOk,
                                                    uint64_t nowUs, uint32_t oldSeq, uint64_t blkAtUs)
{
    if (!gKs90On) return 0u;
    uint32_t what = N48_KS90_NONE;
    *kdv = n48_ks90_kdv(1u, 0u, *kdv, nowOk, nowUs, blkAtUs, kKsFlightUs, &what);
    n48_ks90_count(&gKs90, what);
    if (what != N48_KS90_DEFER) return 0u;
    if (gKs90.lines < kKs90LogCap) {
        gKs90.lines++;
        HWLOG(N48_KS90_LINE_FMT, self, ctxSeq, fire, oldSeq, (unsigned long long)(nowUs - blkAtUs),
              (unsigned long long)(N48_KS90_CAP_MULT * kKsFlightUs), (unsigned long long)gKs90.deferred);
    }
    return 1u;
}
static void p73_retired(uint32_t seq);   // build 0.0.519 (switch 73 Part B): defined beside p73_final
__attribute__((noinline)) static void ks_eop_at_expiry(const void *self, uint32_t ctxSeq, uint32_t fire, uint32_t *kdv,
                                                       uint32_t *anyLive, uint64_t *nowUs, uint32_t *nowOk,
                                                       uint32_t *blkSeq, uint64_t *blkAtUs)
{
    const uint32_t oldSeq = *blkSeq;
    const uint64_t oldAge = (*blkAtUs && *nowUs >= *blkAtUs) ? *nowUs - *blkAtUs : 0ull;
    n48_fr_xpoll o {};
    uint32_t n = 0u, locked = 0u;
    gKsX.checks++;
    if (gXdLock && IOLockTryLock(gXdLock)) {
        locked = 1u;
        n = n48_fr_expiry_poll(&gKsRing, 1u, *nowOk, *nowUs, kKsFlightUs, &ks_x_read, nullptr, gKsXRet, N48_FR_CAPACITY, &o);
        if (n) (void)n48_sp_sync(&gSpill, &gKsRing);   // build 0.0.522 (switch 76): a retirement here frees its spill slice
        // Publish the RETIRED states before anything reads the ring again (the ring's own writer discipline: a release
        // fence after every write that publishes a new `state`; IOLockUnlock below is a release as well).
        __atomic_thread_fence(__ATOMIC_RELEASE);
        const uint32_t shown = n < N48_FR_CAPACITY ? n : N48_FR_CAPACITY;
        for (uint32_t i = 0; i < shown; i++) {
            const n48_fr_xret &x = gKsXRet[i];
            p73_retired(x.seq);   // build 0.0.519 (switch 73 Part B): a P's plane may copy only now
            hg_pend_retired(x.seq, N48_HG_LCLR_RET_EXPIRY);   // build 0.0.532 (switch 72 M3, item 7): LIVE ends at its retirement
            if (x.ooo) {   // the judged-frame poll's own OUT-OF-ORDER count and (uncapped) line
                gKsRing.outOfOrder++;
                gKsX.ooo++;
                HWLOG("flightring: *** OUT-OF-ORDER *** token seq %u (ordinal %u) retired AT THE DEFERRAL'S EXPIRY (unmap "
                      "fire #%u) while an EARLIER-ordinal entry is still live. The continuous build (switch 41) stops on it.",
                      x.seq, x.ordinal, fire);
            }
            const uint64_t rn = drain_now_us();
            const uint64_t lat = (rn && rn >= x.at_us) ? rn - x.at_us : 0ull;
            if (gXdShot.cont) {   // the arm's fence-OURS and EOP latency, exactly as the judged-frame poll counts them
                gXdContLog.fenceOurs++;
                if (rn && rn >= x.at_us) {
                    gXdContLog.eopSumUs += lat; gXdContLog.eopCount++;
                    if (lat > gXdContLog.eopMaxUs) gXdContLog.eopMaxUs = lat;
                }
            }
            if (!gXdShot.cont || gXdContLog.retiredLines < kXdContLogFullCommits) {
                if (gXdShot.cont) gXdContLog.retiredLines++;
                HWLOG(N48_FR_X_RETIRED_FMT, x.seq, x.ordinal, fire, (unsigned long long)x.vram_off, x.val, x.want,
                      (unsigned long long)lat);
            } else {
                gXdContLog.suppressed++;
            }
        }
        IOLockUnlock(gXdLock);
    } else {
        gKsX.busy++;
    }
    gKsX.polled += o.polled; gKsX.unreadable += o.unreadable; gKsX.other += o.other; gKsX.retired += n;
    // SOMETHING RETIRED: re-ask exactly what hook_unmapVA asked, in its order (scan, then clock, then verdict), into its
    // own locals. Nothing retired: the locals are left as they were - today's TIMEOUT, today's withdrawal.
    if (n) {
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        *anyLive = n48_fr_any_live(&gKsRing);
        *nowUs = drain_now_us();
        *nowOk = *nowUs ? 1u : 0u;
        *kdv = n48_fr_defer_verdict(&gKsRing, gKsDeferOn ? 1u : 0u, *nowOk, *nowUs, kKsFlightUs, blkSeq, blkAtUs);
    }
    // build 0.0.534 (switch 90): BUSY (nothing read) and still TIMEOUT -> DEFER while the oldest live flight is under the cap.
    const uint32_t d90 = locked ? 0u : ks90_busy(self, ctxSeq, fire, kdv, *nowOk, *nowUs, oldSeq, *blkAtUs);
    const uint32_t xo = n48_fr_expiry_outcome(locked, *kdv);
    if (xo == N48_FR_X_CLEARED) gKsX.cleared++;
    else if (xo == N48_FR_X_DEFERRED) gKsX.deferred++;
    else if (!d90) gKsX.withdrawn++;   // BUSY or WITHDRAWN: the withdrawal below is today's (a switch-90 deferral is counted there)
    if (gKsX.lines < kKsXLogCap) {
        gKsX.lines++;
        HWLOG(N48_FR_X_LINE_FMT, self, ctxSeq, fire, oldSeq, (unsigned long long)oldAge, (unsigned long long)kKsFlightUs,
              o.polled, n, o.unchanged, o.other, o.unreadable, o.in_bound, *kdv,
              d90 ? "gXdLock BUSY, nothing read: DEFERRED (switch 90, under 2 x the bound)" : n48_fr_expiry_outcome_name(xo));
    }
}

// WindowServer's binding as ws_ident counts it, for the one-shot's cancel rule. Read, never interpreted here: what the four
// numbers MEAN to the arm is n48_cm_shot_ws_ok's business (gfx_commit.h), and it is host-tested there.
static n48_cm_ws_mark xd_ws_mark()
{
    n48_cm_ws_mark m {};
    m.binds = gWs.binds; m.rebinds = gWs.rebinds; m.unbinds = gWs.unbinds; m.gone = gWs.gone;
    return m;
}

// SPENT -> DONE: the one-shot's frame has been submitted and returned, so the arm level goes back to DECIDE. Called at every
// exit of hook_gfxCommitIB that can follow a spend, and once more at the top of the next judged frame, so that a path nobody
// thought of still cannot leave COMMIT standing. n48_cm_shot_finish answers 1 exactly once, so this logs exactly once.
// M3 (0.0.462 review) — forward-declared so xd_shot_finish (here) can print a summary AT THE STOP; defined below,
// beside gfxsrc_commit_try, where every counter it reads (gGn/gKsD/gXdLed/gKsRing/gXdContLog) is already in scope.
// build 0.0.473 item 3: the stop-time call passes `wasCont` (n48_cm_shot_finish has cleared `cont` by then).
static void xd_cont_print_summary(bool contArm);

static void xd_shot_finish(const char *where)
{
    // C5 part 2 (Q3) — read BEFORE n48_cm_shot_finish, so the continuous stop line below still sees the arm exactly
    // as the stop itself left it. build 0.0.473 item 3: n48_cm_shot_finish now CLEARS `cont` at SPENT -> DONE
    // (so no later frame's gate or rehearsal reads a stale continuous flag), which makes this read-first rule
    // load-bearing for two readings: `wasCont` and the budget the DISARMED line prints (n48_cm_shot_budget_of reads
    // `cont` to choose cont_n over the one-shot's `budget`). `stop_why`, `cont_n`, `cont_t_us` and `cont_start_us`
    // are NOT cleared by the finish, so the lines below read them after it unchanged.
    const bool wasCont = gXdShot.cont ? true : false;
    const uint32_t budgetAtFinish = n48_cm_shot_budget_of(&gXdShot);
    if (!n48_cm_shot_finish(&gXdShot)) return;
    gXdArm = N48_SD_ARM_DECIDE;
    hg_pend_disarm();   // build 0.0.510 (switch 72): the arm is over - no committed frame's flag outlives it
    // 0.0.404: the arm is over, so the fill-set reservation's window closes with it. The next arm re-opens
    // it with a fresh member set and count (n48_fs_open). A no-op when switch 33 is off.
    n48_fs_clear(&gFs);
    // C5 part 1 (hygiene, an internal design note Q3) — THE OLD LINE LIED ABOVE BUDGET 1. Through 0.0.442 it read
    // "Exactly one frame was ever handed COMMIT this boot", true only when gXdShot.budget was 1; at budget 2-4 this
    // disarm can follow the LAST of several spends, and the line still claimed "exactly one". It now reads the real
    // count this arm actually spent and the budget it was given, which is 1-and-1 at budget 1 (byte for byte the old
    // claim, reworded) and the true count above it.
    HWLOG("gfx-commit: ONE-SHOT DISARMED (%s) - the gate answered COMMIT for token seq %u %llu us ago and the arm level is "
          "back at DECIDE (%u). This arm handed COMMIT to %u frame(s), budget %u; every frame from here on is judged and "
          "neutered as before. `accel gfxneuter 4 | 1 << 8` would arm another, and needs the whole checklist again.",
          where, gXdShot.spent_seq,
          (unsigned long long)(gXdShotSpentUs ? drain_now_us() - gXdShotSpentUs : 0ull), gXdArm,
          gXdShot.spent, budgetAtFinish);
    fsl_arm_stop();   // build 0.0.548 (switch 106 LEARNED / SHADOW): the learned vs tabled STOP line; TABLED prints nothing
    // C5 part 2 (an internal design note Q2/Q3) — THE CONTINUOUS STOP LINE, naming stop_why, spent/N and
    // last-commit-minus-start, UNCAPPED (a stop is never suppressed by the periodic-summary caps above). Printed
    // once per continuous arm, here and nowhere else - this is the ONE place every continuous stop site converges
    // on (n48_cm_shot_stop moves ARMED -> SPENT; this function is what then moves SPENT -> DONE and is called,
    // idempotently, from every stop site below).
    if (wasCont) {
        // F6 (0.0.461 review) — THREE FIELD FIXES, each a real reporting bug, none a safety issue:
        //   (1) "since the first plane commit" is measured from the STOP TIME (read fresh, here), not
        //       gXdShotSpentUs (the LAST SPEND's time) - a stop that fires with no spend since the last one (T,
        //       a withdrawal, a hazard) would otherwise report a stale, too-small or even-earlier-than-start value.
        //   (2) "last commit was N us before this stop" now actually computes stopNow - gXdContLastCommitUs (the
        //       gap the words describe); 0.0.460 computed gXdContLastCommitUs - cont_start_us instead (time from
        //       T's origin to the last commit - a different number the line never claimed to print).
        //   (3) "spent %u of N" now reads gXdShot.spent (the shot's OWN true spend count - what N is actually
        //       measured against by n48_cm_shot_spend) rather than gXdContLog.commits (successfully PUSHED/
        //       tracked commits, which under-counts by exactly the RING-FULL-at-spend edge case: gfx_commit.h's
        //       own "a wasted spend still costs budget" - a spend that reached the client's memory and then lost
        //       its flight is still charged, so `spent` can exceed `commits`).
        // (0.0.462 review, "tests") — the three numbers are now gfx_commit.h's own pure n48_cm_stop_report,
        // sequence-driven and host-tested directly, rather than the inline arithmetic 0.0.461 carried here.
        const uint64_t stopNowUs = drain_now_us();
        uint64_t sinceStart = 0ull, lastBeforeStop = 0ull; uint32_t spentOut = 0u;
        n48_cm_stop_report(&gXdShot, stopNowUs, gXdContLastCommitUs, &sinceStart, &lastBeforeStop, &spentOut);
        HWLOG(N48_CM_CONT_STOP_FMT, n48_cm_stop_name(gXdShot.stop_why), gXdShot.stop_why, spentOut,
              gXdShot.cont_n, (unsigned long long)sinceStart, (unsigned long long)gXdShot.cont_t_us,
              (unsigned long long)lastBeforeStop);
        navi48_mmhold_snapshot("STOP");   // build 0.0.531 item 4 (log-only)
        pf_arm_stop();                    // build 0.0.540 (switch 96): this arm's deltas since the START snapshot (ON only)
        wc98_arm_stop();                  // build 0.0.541 (switch 98): this arm's walk-cache deltas (nothing while OFF)
        hm100_arm_stop();                 // build 0.0.543 item A (switch 100): this arm's host-map deltas (nothing while OFF)
        wo99_arm_stop();                  // build 0.0.541 item 6 (switch 99): the arm-scoped witness as the arm left it
        r5w_arm_stop();                   // build 0.0.547 (switch 104): the R5' ring, the window's counters, BLIND by clause
        rfb_arm_stop();                   // build 0.0.547 (switch 105): the RECTLIST fallback counters
        st103_arm_stop();                 // build 0.0.544 (switch 103): the stale table and counters as the arm left them (ON / SHADOW)
        lr107_arm_stop();                 // build 0.0.551 (switch 107, every mode): the slot-blind GPUPass counts and the set size
        // M3 (0.0.462 review) — A FINAL SUMMARY AT THE STOP, so an arm whose commits never reached the periodic
        // trigger (fewer than 32, and stopped inside 1 s of the last one - or the first one) still gets its
        // counters printed at least once. Uncapped, like the stop line itself.
        xd_cont_print_summary(wasCont);
        // The arm is over: the per-arm logging state resets so the NEXT continuous arm starts its own K=8/summary
        // cadence and caps fresh, rather than inheriting this arm's counts.
        gXdContLog = {};
    }
}

// C5 part 2 — ONE CALL SITE SHAPE FOR EVERY CONTINUOUS STOP: move ARMED -> SPENT (gfx_commit.h's own
// n48_cm_shot_stop / n48_cm_shot_stop_if_rose / n48_cm_shot_stop_if_t, whichever the call site used), then run
// xd_shot_finish immediately so DECIDE and the stop line land on the SAME judged frame the stop was detected on
// (xd_shot_finish is idempotent - a stop missed here is still caught by the very next judged frame's own catch-all
// call at the top of gfxsrc_decide_frame, just one frame later).
static inline void xd_cont_stop_if(uint32_t fired)
{
    if (fired) xd_shot_finish("a continuous stop condition");
}
// The build result for the frame being judged, filled by gfxsrc_policy and consumed by the gate. Static, like the frame it
// belongs to: this runs deep in Apple's submit path under gXdLock.
static struct {
    uint32_t ok, nseg, n, kind, hlIbSegments, hlOk, hlTotal;
    uint32_t lutPlane; uint32_t fill; uint32_t plane;
    // 0.0.438 (FINDING 4 INTERIM REFUSAL) — the LAST segment translated this frame's own draw count
    // (xlat12_draw_stats.draws), captured unconditionally after every segment's translate call. For the ONLY
    // caller that reads it (the input-free fill builder below, gated on gXdBuild.nseg == 1), this is exactly that
    // one segment's own draws - never a stale value from a previous frame (reset to 0 with `fill`/`plane` below).
    uint32_t segDraws;
    // build 0.0.481 ( and the merge note). `nsegPre` is the SEGMENT STAGE's own count
    // (n48_mib_nseg_of, taken BEFORE switch 55's unit stage replaces segs[]): every ONE-SEGMENT rule reads it
    // (n48_fs_identify_fill, n48_cp_build_input_free), never the unit count in `nseg`. `units` is 1 when THIS pass formed
    // switch-55 units (the segment table, `nseg` and every per-segment census line then index UNITS). With 55 OFF, or no
    // unit formed, nsegPre == nseg and units == 0. Both cleared wherever `nseg` is.
    uint32_t nsegPre, units;
    n48_cm_seg seg[N48_XV_MAX_SEGS];
    /* 0.0.426 (an internal design note binding B2) — THE CONCATENATED FRAME'S PER-IB LAYOUT, written by the gather and
     * read by the gate/rewrite/token/exemption. All zero unless switch 36 is on AND the frame carried more than one IB, so
     * a single-IB or OFF frame leaves them unread (B0's byte-identical property). `ib_off[k] = sum(ib_n[j], j < k)`. */
    uint32_t mib;                          /* 1: every field below describes THIS frame's concatenation */
    uint32_t ib_off[N48_XV_MAX_IBS];
    uint32_t ib_n[N48_XV_MAX_IBS];         /* declared len_k */
    uint32_t ib_got[N48_XV_MAX_IBS];       /* dwords gfxc_read returned for IB k */
    uint32_t ib_nseg[N48_XV_MAX_IBS];      /* segments the recogniser found in IB k */
    uint64_t ib_va[N48_XV_MAX_IBS];        /* IB k's VA */
    // R1 (an internal design note Q2, item C) — THE MEMORY-DESTINATION RUNG'S OWN VERDICT FOR THIS FRAME, written
    // at the tail of gfxsrc_policy (after the segment loop and the fence apply) and read by the gate/report. Cleared
    // at the TOP of the pass, exactly like every other gXdBuild field: a stale verdict must never describe a new
    // frame. `md_ok` is 1 only when n48_md_judge answered N48_MD_OK; `md_clause`/`md_detail` are its own answer,
    // read whatever switch 42 is (OFF leaves md_ok 0 and md_clause N48_MD_WALK - the zero-initialised, fail-closed
    // reading of "nobody judged this frame" - but nothing reads md_ok at all while the switch is off, so this is
    // inert).
    uint32_t md_ok;
    uint32_t md_clause;
    uint64_t md_detail;
    uint32_t csElided;   // build 0.0.487: dispatches switch 57 elided in THIS frame (cleared at both pass tops)
    uint32_t drawElided; // build 0.0.500: draws switch 66 elided in THIS frame (cleared at both pass tops)
    uint32_t deRows;     // build 0.0.500: switch 66's row classes, latched at gfxsrc_policy's pass top (0 = OFF)
    // build 0.0.505 (switch 69, CROSS-IB.md C1/C3): `xib` = the switch, latched at gfxsrc_policy's pass top (0 = OFF);
    // `leadMask` = n48_mib_segment's *lead_mask when (and only when) the stage answered a table - what the gate proves.
    // Both cleared at both pass tops.
    uint32_t xib, leadMask;
    uint32_t fence71;    // build 0.0.508: switch 71, latched at gfxsrc_policy's pass top (0 = OFF, 0.0.507's n48_f828_find)
} gXdBuild {};
// ═══════════════════════════════════════════════════════════════════════════════════════════════════════════════════
// build 0.0.515 (; gfx_cycle515.h) — READ-ONLY INSTRUMENTS, NO SWITCH. Nothing below is read by any
// verdict, gate, rewrite or ring path: every helper returns void, and the only writes are to gCy515 / gDe515 / gDe515Seg and
// log lines. Everything runs under gXdLock (gfxsrc_decide_frame / gfxsrc_policy), except cy515_withdraw_queue, which is one
// atomic store drained under the lock at the next judged frame's top.
//   PART A (A1 + A3, A2 NOT BUILT): per judged frame its write set (every IB, n48_cy_ws_scan), for a 1040-dword single-IB frame
//   the layer its D draw samples (the policy's own input list), and after the COMMIT gate answered: would a gate on complete
//   cycles have refused this P (rules A and B)? Counted; the first 8 dirty P's logged; `gfxneuter 73` (bare) reports.
//   PART B: each segment's latest elisions (switch 66), summed per row over a COMMITTED frame's status-0 segments; reported on
//   every `gfxneuter 66` verb; the first 8 committed frames with an elision logged.
static n48_cy gCy515 {};
static volatile uint32_t gCy515WdQ { 0u };          // a gate seq the hook withdrew after the gate (0 = none), drained under gXdLock
static n48_de515 gDe515 {};
static n48_de515_seg gDe515Seg[N48_XV_MAX_SEGS] {};
static uint32_t gDe515St[N48_XV_MAX_SEGS] {};        // scratch: the segments' final statuses, copied at the judge
static char gCy515Shape[48];                         // scratch: the committed frame's IB lengths, for the capped line
// The frame top (before the IB loop): drain a withdrawal of the PREVIOUS frame first (its write set is still held), then start
// this frame's record. `known` 0 = the write set cannot be known (no reader, or more IBs declared than read).
static __attribute__((noinline)) void cy515_begin(uint32_t known)
{
    const uint32_t wd = __atomic_exchange_n(&gCy515WdQ, 0u, __ATOMIC_ACQ_REL);
    if (wd) n48_cy_withdraw(&gCy515, wd);
    n48_cy_frame_begin(&gCy515, known);
    for (uint32_t k = 0; k < N48_XV_MAX_SEGS; k++) gDe515Seg[k].n = 0u;
}
// The reader is proven and every declared IB will be read: the write set is KNOWN unless an IB below says otherwise.
static __attribute__((noinline)) void cy515_known(void)
{
    gCy515.ws_unknown = 0u;
}
// One IB of the frame, as the gather read it: a short read or a walk that did not cover it leaves the write set UNKNOWN.
static __attribute__((noinline)) void cy515_ib(const uint32_t *body, uint32_t got, uint32_t len, uint32_t walk)
{
    if (got != len || walk != len) { gCy515.ws_unknown = 1u; return; }
    n48_cy_ws_scan(&gCy515, body, got);
}
// The policy's translate of a segment: its draw's input list (the last table-path draw's; a P has one draw, D).
static __attribute__((noinline)) void cy515_inputs(const uint64_t *va, const uint32_t *mode, uint32_t n, uint32_t over)
{
    n48_cy_note_inputs(&gCy515, va, mode, n, over);
}
// Switch 66's elisions of segment k's latest attempt (a retry overwrites; a segment refused later is excluded at the judge).
static __attribute__((noinline)) void de515_seg(uint32_t k, uint32_t n, const uint32_t *at, const uint32_t *va8, const uint8_t *row)
{
    if (k < N48_XV_MAX_SEGS) n48_de515_seg_set(&gDe515Seg[k], n, at, va8, row);
}
// After the COMMIT gate answered for THIS frame. Returns nothing: it can change no decision.
static __attribute__((noinline)) void cy515_judge(uint64_t frame, uint32_t committed, uint32_t isP, uint32_t armCommit,
                                                  uint32_t gateSeq, uint64_t plane, const n48_xv_frame *fr)
{
    const n48_cy_judge j = n48_cy_frame(&gCy515, frame, committed, isP, armCommit, committed ? gateSeq : 0u);
    if (j.log)
        HWLOG(N48_CY_LINE_FMT, (unsigned long long)frame, (unsigned long long)j.layer, (unsigned long long)plane,
              j.dirtyA ? "DIRTY" : "clean", (unsigned long long)j.byA, j.dirtyB ? "DIRTY" : "clean", (unsigned long long)j.byB,
              committed ? "COMMIT" : "refused");
    if (!committed) return;
    const uint32_t ns = gXdBuild.nseg < N48_XV_MAX_SEGS ? gXdBuild.nseg : N48_XV_MAX_SEGS;
    for (uint32_t k = 0; k < ns; k++) gDe515St[k] = gXdBuild.seg[k].status;
    n48_de515_one one[4] = {};
    uint32_t nOne = 0u;
    const uint32_t el = n48_de515_commit(&gDe515, gDe515Seg, gDe515St, ns, one, 4u, &nOne);
    if (!el || gDe515.lines >= 8u) return;
    gDe515.lines++;
    uint32_t used = 0u;
    gCy515Shape[0] = '\0';
    for (uint32_t k = 0; fr && k < fr->nib && k < N48_XV_MAX_IBS; k++) {
        const int w = snprintf(gCy515Shape + used, sizeof(gCy515Shape) - used, k ? "|%u" : "%u", fr->ib[k].len);
        if (w <= 0 || (size_t)w >= sizeof(gCy515Shape) - used) break;
        used += (uint32_t)w;
    }
    HWLOG(N48_DE515_LINE_FMT, (unsigned long long)frame, gCy515Shape, el,
          one[0].seg, one[0].at, nOne > 0u ? n48_cm_de_row_name(one[0].row) : "-", (unsigned long long)one[0].va,
          one[1].seg, one[1].at, nOne > 1u ? n48_cm_de_row_name(one[1].row) : "-", (unsigned long long)one[1].va,
          one[2].seg, one[2].at, nOne > 2u ? n48_cm_de_row_name(one[2].row) : "-", (unsigned long long)one[2].va,
          one[3].seg, one[3].at, nOne > 3u ? n48_cm_de_row_name(one[3].row) : "-", (unsigned long long)one[3].va);
}
// hook_gfxCommitIB: the gate answered COMMIT for token seq `seq` and the hook withdrew it (token mismatch / keystone refusal).
static void cy515_withdraw_queue(uint32_t seq)
{
    if (seq) __atomic_store_n(&gCy515WdQ, seq, __ATOMIC_RELEASE);
}
static void cy515_report_line(const char *how)
{
    HWLOG(N48_CY_FMT, how, (unsigned long long)gCy515.pSeen, (unsigned long long)gCy515.pUndet,
          (unsigned long long)gCy515.pFirstSight, (unsigned long long)gCy515.pCleanA, (unsigned long long)gCy515.pDirtyA,
          (unsigned long long)gCy515.pCleanB, (unsigned long long)gCy515.pDirtyB, (unsigned long long)gCy515.pDirtyBCommitted);
    HWLOG(N48_CY2_FMT, (unsigned long long)gCy515.frames, (unsigned long long)gCy515.refusedWriters,
          (unsigned long long)gCy515.unknownRefused, (unsigned long long)gCy515.withdrawn,
          (unsigned long long)gCy515.withdrawUnmatched, (unsigned long long)gCy515.evictDirty,
          (unsigned long long)gCy515.tableFull, gCy515.lines);
}
static void de515_report_line(void)
{
    HWLOG(N48_DE515_FMT, (unsigned long long)gDe515.byRow[1], (unsigned long long)gDe515.byRow[2],
          (unsigned long long)gDe515.byRow[3], (unsigned long long)gDe515.byRow[4], (unsigned long long)gDe515.byRow[5],
          (unsigned long long)gDe515.byRow[0], (unsigned long long)gDe515.frames, gDe515.lines);
}
// build 0.0.552 (switch 110): the committed frames' AN elisions (row 6), for switch 110's report only (read-only, log only).
static uint64_t de515_an_committed(void) { return gDe515.byRow[XLAT12_DE_ROW_AN]; }
// ═══════════════════════════════════════════════════════════════════════════════════════════════════════════════════
// build 0.0.516 ( option (a), MEDIUM-1; gfx_present73.h) — SWITCH 73: HOLD THE PRESENT WHEN ITS PLANE's
// LAST P DID NOT COMMIT. OFF (the default and the boot value) nothing below runs: every call site tests gP73On first, and the
// present side (DisplayPipeGuard.cpp dpg_perform) copies exactly as 0.0.515 did. ON:
//   the judge (gfxsrc_decide_frame, under gXdLock, right after the COMMIT gate answered): a P records its plane as PENDING (a
//   gate COMMIT) or REFUSED; a non-P frame naming a tracked plane as a colour target makes it UNKNOWN; a P whose CB0 does not
//   resolve to VRAM makes every plane UNKNOWN;
//   the hook (hook_gfxCommitIB): a WindowServer IB frame the judge never saw makes every plane UNKNOWN; the FINAL outcome turns
//   PENDING into COMMITTED (the ring walk SPARED the IB) or WITHDRAWN (token mismatch, flight-ring guard, keystone, or a walk
//   that did not spare it);
//   the present (dpg_perform, Apple's event context): copies only a COMMITTED plane (hw_p73_present);
//   the other scanout writer (Navi48AccelPeer.cpp's flush-hook COPY) is idle while the switch is ON (hw_p73_on).
// It never reads gCy515 ( MEDIUM-1: the write-set scan misses UAV / DMA writes). It writes no register, no page table and
// nothing of Apple's; it can only withhold a copy the shim would otherwise have made.
static n48_p73 gP73 {};
static volatile uint32_t gP73On { 0u };
// =============================================================================================================================
// build 0.0.550 ( PLAN step 1; gfx_lut107.h) - SWITCH 107 "lutretry": THE FRAME FACTS IT READS. Declared here,
// beside present73's slot table (one of the two plane-slot sources), before gfxsrc_pgm_profile (which stamps the GPUPass fact).
// gLr107Mode is written ONLY by `gfxneuter 107`. The two facts are FRAME-TAGGED (the judged-frame number they describe), so no
// reset site is needed and a stale fact can never describe a new frame: `gpFrame` = the frame whose profile saw a stage-0
// `ws_D_GPUPass` (every mode - one name compare per fragment program, the same compare switch 35 makes), `cb0Frame`/`cb0` = the
// frame's first colour target, stamped before the policy pass. Under gXdLock like the pass. Nothing here decides anything.
// =============================================================================================================================
static volatile uint32_t gLr107Mode { N48_LR_OFF };
static struct {
    uint64_t gpFrame, cb0Frame, cb0, psFrame;
    int32_t psId, pad;
} gLrF {};
static struct {
    uint32_t scope, tries, peeks, wouldLearned, refLines, blackLines, gpNoLines, gpOtherLines;   // 0.0.551: the last two were pads
    uint64_t triesT, learned, refused, nonPlane, capped, peeksT, wouldLearn, wouldRefuse, fcFlagged, fcRefused, black;
    uint64_t fcFrame;
    uint64_t gpNoLut, gpOtherLut, segSkip, emptyLegacy, readyStale;   // build 0.0.551 (the 0.0.550 review's MUST-FIX 1, 2; SHOULD 3, 4)
} gLr {};
// The per-scope fields start again whenever switch 32's arm scope moved (gLutScope is bumped at the arm and at a fresh 32 ON).
static inline void lr107_scope(uint32_t scope)
{
    if (gLr.scope == scope) return;
    gLr.scope = scope; gLr.tries = 0u; gLr.peeks = 0u; gLr.wouldLearned = 0u; gLr.refLines = 0u; gLr.blackLines = 0u;
    gLr.gpNoLines = 0u; gLr.gpOtherLines = 0u;   // build 0.0.551
}
static inline uint32_t lr107_mode() { return __atomic_load_n(&gLr107Mode, __ATOMIC_RELAXED); }
// gfxsrc_pgm_profile's stage-0 note (every mode): the in-force fragment identity of THIS frame.
static __attribute__((noinline)) void lr107_note_ps(int id)
{
    const uint64_t fr = gXdC.judged + 1u;
    gLrF.psId = id; gLrF.psFrame = fr;
    if (gfxsrc_id_is_plane(id)) gLrF.gpFrame = fr;
}
// =============================================================================================================================
// build 0.0.553 (; gfx_lutidx111.h) - SWITCH 111 "lutidx": THE ENTRY SWITCH 32's LEARN READS. gLi111Mode is written
// ONLY by `gfxneuter 111`. gLiSel is the selection for ONE learn call: set by li111_pick (ON, every clause held) right before the
// learn site calls the learn, and cleared right after it, under gXdLock like the pass. While gLiSel.use is 0 (111 OFF or SHADOW,
// and between learn calls) li111_learn_off() is N48_LUT_SLOT4_OFF and li111_accept() is N48_LUT_OK: the learn is 0.0.552's.
// =============================================================================================================================
static volatile uint32_t gLi111Mode { N48_LI_OFF };
static n48_li_sel gLiSel {};
static struct {
    uint32_t scope, peeks, wouldLearned, skipLines, lastIdx, pad;
    uint32_t onUse, onIdx4, onOther, skipped, skipWhy[N48_LI_WHYS], peeksT, wouldLearn, wouldRefuse, wouldSkip;   // per boot, reset by the verb
} gLi {};
static inline uint32_t li111_mode() { return __atomic_load_n(&gLi111Mode, __ATOMIC_RELAXED); }
static inline uint64_t li111_learn_off() { return n48_li_learn_off(&gLiSel); }
static inline uint32_t li111_learn_idx() { return n48_li_learn_idx(&gLiSel); }
static inline uint32_t li111_accept(const uint32_t *rec, const n48_lut_desc *d) { return n48_li_accept_sel(&gLiSel, rec, d); }
// THE PLANE-SLOT SET: present73's claimed slot VAs, the fill set's member VAs in force, and the learner's distinct CB0s.
// build 0.0.551: split out so the learn site, the verb and the lines can read its SIZE; `set` null counts only (the verb, which
// is not under gXdLock, never writes the static array).
static uint64_t gLrSet[N48_LR_SET_MAX];   // under gXdLock (the pass / decide), like every other static here
static __attribute__((noinline)) uint32_t lr107_set_build(uint64_t *set)
{
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < N48_P73_SLOTS && n < N48_LR_SET_MAX; i++)
        if (__atomic_load_n(&gP73.s[i].key, __ATOMIC_ACQUIRE)) { if (set) set[n] = gP73.s[i].va; n++; }
    for (uint32_t m = 0u; m < N48_FS_MEMBERS && m < gFs.members && n < N48_LR_SET_MAX; m++) { if (set) set[n] = gFs.member_va[m]; n++; }
    for (uint32_t i = 0u; i < gFsL.n && i < N48_FS_LEARN_NTH && n < N48_LR_SET_MAX; i++) { if (set) set[n] = gFsL.va[i]; n++; }
    return n;
}
static __attribute__((noinline)) uint32_t lr107_plane_now()
{
    const uint64_t fr = gXdC.judged + 1u;
    if (gLrF.gpFrame != fr || gLrF.cb0Frame != fr) return 0u;
    const uint32_t n = lr107_set_build(gLrSet);
    return n48_lr_plane_frame(1u, n48_lr_in_set(gLrF.cb0, gLrSet, n));
}
// build 0.0.538 (gfx_p94.h, gfx_p95.h): switches 94 and 95, OFF at boot (zero-initialised; each verb is its mode's only
// writer), and switch 94's log-only instruments (the per-second present outcome, the gate / retirement-observed stamps).
static n48_p94 gP94 {};
static n48_p95 gP95 {};
// The judged-frame poll's retirement site (under gXdLock): stamp the observation for the present's histogram. Log-only; OFF (73)
// one load and a return. (The expiry poll's site in ks_eop_at_expiry is left as 0.0.537 had it - its body is hash-pinned by
// gfx_fc89_test T34e - so a P it retired shows at the present as `retired, unstamped`.)
static __attribute__((noinline)) void p94_ret_note(uint32_t seq)
{
    if (!gP73On) return;
    n48_p94_note_ret(&gP94, &gP73, seq, latch_now_us());
}
// The judge's inputs for THIS frame, filled at the call site (file-scope: the submit path's frame must not grow).
static struct { uint64_t tgtVa, tgtVoff, fbStart, vramSize; uint32_t isP, commit, gateSeq, tgtN, tgtOk, tgtSys, tgtVoffOk, held;
                uint64_t keys[8]; } gP73J;
static __attribute__((noinline)) void p73_judge(const uint64_t *hVa, const uint64_t *hPage, const uint32_t *hRes,
                                                const uint32_t *hSys)
{
    const uint32_t nh = gP73J.held < 8u ? gP73J.held : 8u;
    if (gP73J.isP && gP73J.tgtN == 1u) {
        const uint64_t key = n48_p73_key(gP73J.tgtVa, gP73J.tgtVoff, gP73J.tgtOk, gP73J.tgtSys, gP73J.tgtVoffOk);
        const uint32_t i = n48_p73_gate_p(&gP73, key, gP73J.tgtVa, gP73J.commit, gP73J.gateSeq);
        if (i < N48_P73_SLOTS && gP73J.commit && gP73J.gateSeq)   // build 0.0.538 (log-only): the P's gate stamp
            n48_p94_note_gate(&gP94, i, gP73J.gateSeq, latch_now_us());
        if (i < N48_P73_SLOTS && !gP73.s[i].logged_p) {
            gP73.s[i].logged_p = 1u;
            HWLOG(N48_P73_PLINE_FMT, (unsigned long long)gP73J.tgtVa, (unsigned long long)key, i,
                  (unsigned long long)(gP73J.tgtVa & 0xfffull));
        }
        return;
    }
    // Not a P (or a P-shaped frame with other than one colour target): every held target that is a tracked plane is UNKNOWN,
    // and a frame with more targets than were held could have named any of them.
    for (uint32_t k = 0; k < nh; k++) {
        bool ok = false;
        const uint64_t voff = (hRes[k] && !hSys[k]) ? vmib_to_vram_off(hPage[k], gP73J.fbStart, gP73J.vramSize, ok) : 0ull;
        // build 0.0.517: the SAME key builder as the P's (page VRAM offset + the VA's offset in the
        // page); through 0.0.516 this omitted `va & 0xfff`, so a plane not at a page start could never be matched.
        gP73J.keys[k] = n48_p73_key(hVa[k], voff, hRes[k], hSys[k], ok ? 1u : 0u);
    }
    (void)n48_p73_gate_nonp(&gP73, gP73J.keys, nh);
    if (gP73J.tgtN > nh) n48_p73_invalidate_all(&gP73);
}
// hook_gfxCommitIB: the final outcome of the pending P of THIS submission (`committed` 1 only when the ring walk SPARED it).
static __attribute__((noinline)) void p73_final(uint32_t seq, uint32_t committed)
{
    (void)n48_p73_final(&gP73, seq, committed);
}
// build 0.0.519: the flight ring's two retirement sites (the judged-frame poll and switch 65's expiry poll, both
// under gXdLock): token seq `seq`'s flight RETIRED by its own fence. OFF (switch 73) this is one load and a return.
static __attribute__((noinline)) void p73_retired(uint32_t seq)
{
    if (!gP73On) return;
    (void)n48_p73_retired(&gP73, seq);
}
// hook_gfxCommitIB, right after the judge was asked for a WindowServer IB frame: a frame it never judged may have been a P.
static __attribute__((noinline)) void p73_after_decide(void)
{
    (void)n48_p73_after_decide(&gP73);
}
static void p73_report_line(const char *how)
{
    HWLOG(N48_P73_FMT, gP73On ? "ON (a present copies only a plane whose last P COMMITTED)" : "OFF (default)", how,
          (unsigned long long)gP73.copied, (unsigned long long)gP73.held[N48_P73_HOLD_REFUSED],
          (unsigned long long)gP73.held[N48_P73_HOLD_WITHDRAWN], (unsigned long long)gP73.held[N48_P73_HOLD_UNKNOWN],
          (unsigned long long)gP73.held[N48_P73_HOLD_NOMATCH], (unsigned long long)gP73.held[N48_P73_HOLD_OLDER],   // 0.0.521 E
          (unsigned long long)gP73.flushHeld, gP73.hold_lines, (unsigned long long)gP73.delivered, gP73.lastDelivered);
    HWLOG(N48_P73_FMT2, (unsigned long long)gP73.pRecorded, (unsigned long long)gP73.pCommitted,
          (unsigned long long)gP73.pRefused, (unsigned long long)gP73.pWithdrawn, (unsigned long long)gP73.pUnresolved,
          (unsigned long long)gP73.overflow, (unsigned long long)gP73.nonP, (unsigned long long)gP73.unjudged,
          (unsigned long long)gP73.finalUnmatched);
    HWLOG(N48_P73_FMT3, (unsigned long long)gP73.pSpared, (unsigned long long)gP73.pCommitted,   // build 0.0.519
          (unsigned long long)gP73.pRetiredFirst, (unsigned long long)gP73.retireNoSlot,
          (unsigned long long)gP73.promoteReverted);   // build 0.0.520
    for (uint32_t i = 0; i < N48_P73_SLOTS; i++) {
        const uint64_t key = __atomic_load_n(&gP73.s[i].key, __ATOMIC_ACQUIRE);
        if (!key) continue;
        HWLOG(N48_P73_SLOT_FMT, i, (unsigned long long)key, (unsigned long long)gP73.s[i].va,
              n48_p73_state_name(__atomic_load_n(&gP73.s[i].state, __ATOMIC_ACQUIRE)), gP73.s[i].seq);
    }
}
// ═══════════════════════════════════════════════════════════════════════════════════════════════════════════════════
// build 0.0.525 (an internal design note C1-C7, X1-X4; gfx_cycle80.h) — SWITCH 80: CYCLE COMPLETENESS. `80 | M << 8`: M 1 ON
// (= 336), M 2 OFF (= 592, the default and the boot value), M 3 SHADOW (= 848), bare `80` reads. The mode lives in gP73.c80on (the
// present reads it there: n48_p73_c80_hold, ONE load while OFF); the verb is its only writer. OFF, every hook below is one load of
// that mode and a return (or not reached), and switch 73 decides, copies and logs exactly as 0.0.524.
//   the judge (gfxsrc_decide_frame, under gXdLock): the frame top clears this frame's reads (c80_frame_begin); the policy pass
//   notes each draw's input list (c80_inputs, for C5's cross clause); after the gate and switch 73's own step, c80_judge drains
//   the queue and judges a P (C2/C5, the verdict into its p73 slot) or counts a committed writer (C3); the R5' note site
//   (c80_heldback) counts a held-back frame's writes or, BLIND / truncated / no record, an unknown for every layer;
//   the hook (hook_gfxCommitIB, NOT under gXdLock): a frame the judge never saw and a committed frame lost after the gate (the
//   token / keystone withdrawal, a ring walk that did not spare it - the walk-NOP switch 75 retires and 77 forgives is one of
//   those) are QUEUED (gC80Q, atomics) and drained at the next judged frame's top;
//   the present (hw_p73_present, only while 73 is ON): n48_p73_present holds an INCOMPLETE P under ON (C6), counts it under
//   SHADOW; every copy 73 lets through is recorded in a 64-entry ring (the bare verb dumps it) with one summary line per 2 s
//   past the first 8.
// It writes no register, no page table and nothing of Apple's; ON it can only withhold a copy the shim would otherwise make.
static n48_c80 gC80 {};                   // under gXdLock
static n48_c80_q gC80Q {};                // atomics: the hook's losses and unjudged frames, the verb's reset
static n48_c80_copies gC80Cp {};          // the present side only (one present at a time)
static volatile uint32_t gC80Judged { 0u };   // this GFX submission reached c80_judge (the hook's own thread)
static uint64_t gC80SumN { 0u };          // the copies at the last summary line (present side)
static inline uint32_t c80_mode() { return __atomic_load_n(&gP73.c80on, __ATOMIC_ACQUIRE); }
// hook_gfxCommitIB's top (GFX channel): nothing judged yet for this submission.
static inline void c80_call_begin() { __atomic_store_n(&gC80Judged, 0u, __ATOMIC_RELAXED); }
// hook_gfxCommitIB, where switch 73 asks p73_after_decide: a WindowServer frame the judge never saw - every layer an unknown.
static __attribute__((noinline)) void c80_after_decide(void)
{
    if (!__atomic_load_n(&gC80Judged, __ATOMIC_RELAXED)) n48_c80_q_unjudged(&gC80Q);
}
// hook_gfxCommitIB: the committed frame `seq` stopped after the gate (C4). Queued; drained under gXdLock.
static __attribute__((noinline)) void c80_writer_lost(uint32_t seq) { n48_c80_q_lost(&gC80Q, seq); }
// gfxsrc_policy (under gXdLock): one draw's input list, for C5's cross clause.
static __attribute__((noinline)) void c80_inputs(const uint64_t *va, const uint32_t *mode, uint32_t n, uint32_t over)
{
    n48_c80_note_reads(&gC80, va, mode, n, over);   // FIX PASS MF-1 (layer mask) + MF-3 (the plane-shaped pairs, counted)
}
// gfxsrc_decide_frame's top (under gXdLock): this frame's reads start empty.
static __attribute__((noinline)) void c80_frame_begin(void) { n48_c80_frame_begin(&gC80); }
// hw_p73_present, a copy 73 let through (80 ON or SHADOW): the ring entry and, past the first 8, one summary line per 2 s.
static __attribute__((noinline)) void c80_copy_note(uint64_t presentNo, uint64_t phys, uint32_t i)
{
    const uint32_t seq = i < N48_P73_SLOTS ? gP73.s[i].seq : 0u;
    const uint32_t v = (i < N48_P73_SLOTS && n48_p73_ld32(&gP73.s[i].c80seq) == seq) ? n48_p73_ld32(&gP73.s[i].c80verdict)
                                                                                      : N48_P73_C80V_NONE;
    const uint32_t b = navi48_fm_copy_buf();
    const uint8_t bc = b == 1u ? 'A' : b == 2u ? 'B' : b == 0u ? 'C' : '?';
    n48_c80_copy_note(&gC80Cp, presentNo, phys, seq, bc, v);
    if (n48_c80_copy_sum_due(&gC80Cp, latch_now_us())) {
        HWLOG(N48_C80_SUM_FMT, n48_c80_mode_name(c80_mode()), (unsigned long long)gC80Cp.n,
              (unsigned long long)(gC80Cp.n - gC80SumN), (unsigned long long)presentNo, (unsigned long long)phys, seq, (char)bc,
              n48_c80_verdict_name(v), (unsigned long long)gP73.held[N48_P73_HOLD_INCOMPLETE],
              (unsigned long long)gP73.c80WouldHold);
        gC80SumN = gC80Cp.n;
    }
}
// ═══════════════════════════════════════════════════════════════════════════════════════════════════════════════════
// build 0.0.531 ( lever 1; gfx_p86.h) — SWITCH 86: THE PRESENT-TIME RETIREMENT RE-CHECK. `86 | M << 8`: M 1 ON (= 342),
// M 2 OFF (= 598, the default and the boot value), bare `86` reads; joins the continuous mid-arm guard. OFF, hw_p73_present answers
// exactly as 0.0.530 (n48_p86_should_copy calls n48_p73_should_copy unchanged; only the UNKNOWN split's counters move). ON, for the
// ONE slot the present names, only when it is PENDING and its P was SPARED: gXdLock by IOLockTryLock ONLY (busy = held as today; the
// judge holds it across a whole frame and this path must never wait for it), the P's ring entry found by the P's own seq, its owned
// fence slot read ONCE with the expiry poll's reader (ks_x_read: navi48_vram_read_mm, gVramMmLock inside gXdLock - the existing
// gXdLock -> gVramMmLock order), judged by n48_fr_poll_entry's own test; OURS promotes through the existing n48_p73_retired. The
// present context (IOAccelDisplayPipe's gated event action -> dpg_perform) already blocks on IOLocks and reads VRAM through the MM
// window in the same call (navi48_scanout_copy_tiled: IOLockLock(gScanoutLock), navi48_vram_read_mm for the readback), so a
// try-lock and one MM read add no new kind of wait. The flight ring itself is NOT written (gfx_p86.h says why).
static n48_p86 gP86 {};
static volatile uint32_t gP86InLock { 0u };   // 1 while the re-check holds gXdLock (log-only: the judge's busy attribution)
static inline uint32_t p86_mode() { return __atomic_load_n(&gP86.on, __ATOMIC_ACQUIRE); }
static uint32_t p86_trylock(void *)
{
    if (!gXdLock || !IOLockTryLock(gXdLock)) return 0u;   // never a blocking lock here
    __atomic_store_n(&gP86InLock, 1u, __ATOMIC_RELAXED);
    return 1u;
}
static void p86_unlock(void *)
{
    __atomic_store_n(&gP86InLock, 0u, __ATOMIC_RELAXED);
    IOLockUnlock(gXdLock);
}
static const n48_p86_io kP86Io = { &p86_trylock, &p86_unlock, &ks_x_read, &gKsRing, nullptr };
// build 0.0.531 items 3 and 4 (log-only, unconditional): per-call wall time of the present (hw_p73_present), the GFX submission
// (hook_gfxCommitIB, entry to return), the judge (gfxsrc_decide_frame) and the page-in (Navi48AccelPeer.cpp hook_page_texture).
static n48_wt_hist gWtPresent {}, gWtCommitIB {}, gWtDecide {}, gWtPageIn {};
static n48_wt_hist gWtP95 {};   // build 0.0.539: hw_p95_present as a whole (73's answer, 94's step, the replay)
static inline uint64_t wt_ticks() { uint64_t t = 0ull; clock_get_uptime(&t); return t; }
static __attribute__((noinline)) void wt_note_since(n48_wt_hist *h, uint64_t t0)
{
    uint64_t t1 = 0ull, ns = 0ull;
    clock_get_uptime(&t1);
    if (t1 >= t0) absolutetime_to_nanoseconds(t1 - t0, &ns);
    n48_wt_note(h, ns / 1000ull);
}
void hw_wt_pagein(uint64_t t0) { wt_note_since(&gWtPageIn, t0); }
static void p86_report_line(const char *how)
{
    HWLOG(N48_P86_FMT, p86_mode() == N48_P86_ON ? "ON (a PENDING spared P's fence is re-read at the present)" : "OFF (default)", how,
          (unsigned long long)gP86.asked, (unsigned long long)gP86.r[N48_P86_R_BUSY], (unsigned long long)gP86.r[N48_P86_R_RACED],
          (unsigned long long)gP86.r[N48_P86_R_NOENTRY], (unsigned long long)gP86.r[N48_P86_R_NOTLIVE],
          (unsigned long long)gP86.r[N48_P86_R_NOTYET], (unsigned long long)gP86.r[N48_P86_R_PROMOTED],
          (unsigned long long)gP86.r[N48_P86_R_LOST], (unsigned long long)gP86.decideBusyByUs);
    HWLOG(N48_P86_FMT2, (unsigned long long)gP86.unkPendSpared, (unsigned long long)gP86.unkPendOther,
          (unsigned long long)gP86.unkState, (unsigned long long)gP73.held[N48_P73_HOLD_UNKNOWN], (unsigned long long)gP73.copied,
          __atomic_load_n(&gXdCmGateSeqLast, __ATOMIC_RELAXED));
    HWLOG(N48_WT_FMT, N48_WT_ARGS("present (hw_p73_present)", &gWtPresent));
    HWLOG(N48_WT_FMT, N48_WT_ARGS("GFX submission (hook_gfxCommitIB)", &gWtCommitIB));
    HWLOG(N48_WT_FMT, N48_WT_ARGS("judge (gfxsrc_decide_frame)", &gWtDecide));
    HWLOG(N48_WT_FMT, N48_WT_ARGS("page-in (hook_page_texture)", &gWtPageIn));
    HWLOG(N48_WT_FMT, N48_WT_ARGS("present with 95 (hw_p95_present, whole)", &gWtP95));   // build 0.0.539 S1
}
// ═══════════════════════════════════════════════════════════════════════════════════════════════════════════════════
// build 0.0.538 ( PLAN item 1; gfx_p94.h) — SWITCH 94: PRESENT-TIME PROMOTION WITHOUT gXdLock. `94 | M << 8`: M 1
// ON (= 350), M 2 OFF (= 606, the default and the boot value), bare `94` reads; joins the continuous mid-arm guard. OFF,
// hw_p73_present asks nothing new (one load of the mode). ON, BEFORE switch 86's question, for the ONE slot the present names and
// only when it is PENDING and its P was SPARED: the P's flight ring entry is snapshotted lock-free by the P's own seq (twice around
// its fence fields), its owned fence slot is read ONCE with the expiry poll's and switch 86's reader (ks_x_read:
// navi48_vram_read_mm of one dword, which takes gVramMmLock - a leaf, nothing is taken under it - after, with switch 37 ON, the
// mmprio spin of up to N48_MMPRIO_BOUND_US (4 ms) yielding to the MM window's owner,), judged by 86's own test
// (value == want = epoch|ordinal, seq equality), the entry re-validated after the read, and OURS promotes the present73 slot
// through the existing READY / CAS / RE-CHECK. gXdLock is never asked and no lock of ours is held here (dpg_perform asks before
// its copy), so the only order this adds is Apple's gated event -> gVramMmLock, which switch 86's read and the scanout copy's
// readback already take on this same path. The flight ring is never written.
// build 0.0.539: the fence page the step may read, as the flight ring's pushes compute it (gRingMap.base +
// N48_F828_FENCE_PAGE_OFF); 0 before the ring map exists (the step then refuses every entry).
static uint64_t p94_fence_page(void *) { return gRingMap.base ? gRingMap.base + (uint64_t)N48_F828_FENCE_PAGE_OFF : 0ull; }
static_assert((uint32_t)N48_P94_FENCE_PAGE_BYTES == (uint32_t)N48_F828_FENCE_PAGE_BYTES, "switch 94's page bound is the fence page");
static const n48_p94_io kP94Io = { &ks_x_read, &gKsRing, nullptr, &p94_fence_page };
static inline uint32_t p94_mode() { return __atomic_load_n(&gP94.on, __ATOMIC_ACQUIRE); }
static uint32_t gP94Lines { 0u };   // the capped PROMOTED line (present thread only)
// The last present's answer (present thread only): switch 95 remembers a held present by it.
static struct { uint32_t why, slot; } gP95Last { N48_P73_HOLDS, N48_P73_SLOTS };
static __attribute__((noinline)) uint32_t p94_step(uint64_t key, uint64_t presentNo)
{
    const uint32_t r = n48_p94_step(&gP73, &gP94, key, &kP94Io);
    if (r == N48_P94_R_PROMOTED) {
        const uint32_t i = n48_p73_find(&gP73, key);
        const uint32_t seq = i < N48_P73_SLOTS ? __atomic_load_n(&gP73.s[i].seq, __ATOMIC_ACQUIRE) : 0u;
        n48_p94_note_ret(&gP94, &gP73, seq, latch_now_us());
        if (gP94Lines < 8u) {
            gP94Lines++;
            HWLOG(N48_P94_LINE_FMT, (unsigned long long)presentNo, (unsigned long long)key, i, seq, gP94Lines);
        }
    }
    return r;
}
// The present's instruments (log-only, unswitched while 73 is ON): the outcome counts, the per-second line while armed, the
// present-minus-gate / present-minus-retirement histograms, and the answer switch 95 remembers a hold by.
static __attribute__((noinline)) void p94_present_note(uint32_t copy, uint32_t why, uint32_t i, uint32_t r94, uint32_t by86)
{
    n48_p94_sec *w = &gP94.sec;
    n48_p94_sec_count(w, N48_P94_OC_PRESENTS);
    n48_p94_sec_count(w, copy ? (uint32_t)N48_P94_OC_COPIED : n48_p94_oc_of(why));
    if (r94 == N48_P94_R_PROMOTED) n48_p94_sec_count(w, N48_P94_OC_P94);
    const uint64_t now = latch_now_us();
    if (by86) {   // 86 promoted at this present: the retirement was observed now
        n48_p94_sec_count(w, N48_P94_OC_P86);
        if (i < N48_P73_SLOTS) n48_p94_note_ret(&gP94, &gP73, __atomic_load_n(&gP73.s[i].seq, __ATOMIC_ACQUIRE), now);
    }
    n48_p94_hist_present(&gP94, &gP73, i, now);
    n48_p94_secline L;
    if (n48_p94_sec_tick(w, hw_cm_armed(), now, &L)) HWLOG(N48_P94_SEC_FMT, N48_P94_SEC_ARGS(L));
    gP95Last.why = copy ? (uint32_t)N48_P73_HOLDS : why; gP95Last.slot = i;
}
static void p94_report_line(const char *how)
{
    HWLOG(N48_P94_FMT, p94_mode() == N48_P94_ON ? N48_P94_ON_TXT : N48_P94_OFF_TXT, how, (unsigned long long)gP94.asked,
          (unsigned long long)gP94.r[N48_P94_R_PROMOTED], (unsigned long long)gP94.reads, (unsigned long long)gP94.atReplay);
    HWLOG(N48_P94_FMT1B, (unsigned long long)gP94.r[N48_P94_R_NOENTRY], (unsigned long long)gP94.r[N48_P94_R_NOTLIVE],
          (unsigned long long)gP94.r[N48_P94_R_TORN], (unsigned long long)gP94.r[N48_P94_R_UNREAD],
          (unsigned long long)gP94.r[N48_P94_R_NOTYET], (unsigned long long)gP94.r[N48_P94_R_RACED],
          (unsigned long long)gP94.r[N48_P94_R_LOST], (unsigned long long)gP94.r[N48_P94_R_OFFPAGE]);
    const uint64_t *T = gP94.sec.tot;
    HWLOG(N48_P94_FMT2, (unsigned long long)T[N48_P94_OC_PRESENTS], (unsigned long long)T[N48_P94_OC_COPIED],
          (unsigned long long)T[N48_P94_OC_UNKNOWN], (unsigned long long)T[N48_P94_OC_OLDER], (unsigned long long)T[N48_P94_OC_REFUSED],
          (unsigned long long)T[N48_P94_OC_WITHDRAWN], (unsigned long long)T[N48_P94_OC_NOMATCH],
          (unsigned long long)T[N48_P94_OC_INCOMPLETE]);
    HWLOG(N48_P94_FMT3, (unsigned long long)T[N48_P94_OC_P94], (unsigned long long)T[N48_P94_OC_P95],
          (unsigned long long)T[N48_P94_OC_P86], (unsigned long long)gP94.sec.windows, gP94.sec.lines,
          (unsigned long long)gP94.sec.suppressed, (unsigned long long)gP94.noGate, (unsigned long long)gP94.notRetired,
          (unsigned long long)gP94.retNoStamp);
    HWLOG(N48_WT_FMT, N48_WT_ARGS("present minus its P's gate (not a call)", &gP94.hGate));
    HWLOG(N48_WT_FMT, N48_WT_ARGS("present minus its P's retirement observed (not a call)", &gP94.hRet));
}
static void p95_report_line(const char *how)
{
    uint32_t inUse = 0u;
    for (uint32_t k = 0; k < N48_P95_ENTS; k++) inUse += gP95.e[k].used ? 1u : 0u;
    HWLOG(N48_P95_FMT, __atomic_load_n(&gP95.on, __ATOMIC_ACQUIRE) == N48_P95_ON ? N48_P95_ON_TXT : N48_P95_OFF_TXT, how,
          (unsigned long long)gP95.asked, (unsigned long long)gP95.remembered, (unsigned long long)gP95.replaced,
          (unsigned long long)gP95.evicted, (unsigned long long)gP95.notEligible, (unsigned long long)gP95.replayed,
          (unsigned long long)gP95.blockedFm);
    HWLOG(N48_P95_FMT2, (unsigned long long)gP95.supersededByCopy, (unsigned long long)gP95.dropStale,
          (unsigned long long)gP95.dropOlder, (unsigned long long)gP95.dropIncomplete, (unsigned long long)gP95.dropAged, inUse);
    // build 0.0.539: the post-copy re-check, and the whole present's wall time with 95 ON
    HWLOG(N48_P95_FMT3, (unsigned long long)gP95.rechecked, (unsigned long long)gP95.raced, (unsigned long long)gP95.recheckNoCopy,
          (unsigned long long)gP95.recheckStale);
    HWLOG(N48_WT_FMT, N48_WT_ARGS("present with 95 (hw_p95_present, whole)", &gWtP95));
}
// THE PRESENT SIDE (DisplayPipeGuard.cpp dpg_perform, only while hw_p73_on()): 1 copy, 0 hold. Lock-free; logs the first match
// of each slot (the two keys agree) and the first 8 holds.
uint32_t hw_p73_on() { return gP73On ? 1u : 0u; }
// build 0.0.518 (switch 74's unarmed A/B test): 1 while a commit arm stands (the level is COMMIT or the shot is ARMED).
uint32_t hw_cm_armed() { return (gXdArm == N48_SD_ARM_COMMIT || gXdShot.state == N48_CM_SHOT_ARMED) ? 1u : 0u; }
uint32_t hw_p73_present(uint64_t phys, uint64_t presentNo)
{
    const uint64_t wt0 = wt_ticks();   // build 0.0.531 item 3: this present's wall time (log-only)
    uint32_t why = N48_P73_HOLDS, i = N48_P73_SLOTS;
    // build 0.0.538 (switch 94, gfx_p94.h): ON, the lock-free promotion runs FIRST (no lock of ours, one owned-slot fence read
    // through kP94Io); 86's question below then finds the slot COMMITTED when it promoted. OFF: one load of the mode.
    const uint32_t r94 = (gP73On && p94_mode() == N48_P94_ON) ? p94_step(phys, presentNo) : (uint32_t)N48_P94_R_NONE;
    const uint64_t p86Promoted0 = gP86.r[N48_P86_R_PROMOTED];   // build 0.0.538 (log-only): did 86 promote at this present?
    // build 0.0.531 (switch 86, gfx_p86.h): 86 OFF this is n48_p73_should_copy, unchanged (plus the UNKNOWN split's counters);
    // 86 ON the present-time retirement re-check runs first (gXdLock by try-lock only, through kP86Io; one owned-slot fence read).
    const uint32_t copy = n48_p86_should_copy(gP73On ? 1u : 0u, p86_mode() == N48_P86_ON ? 1u : 0u, &gP73, &gP86, phys, &kP86Io,
                                              &why, &i);
    p94_present_note(copy, why, i, r94, gP86.r[N48_P86_R_PROMOTED] != p86Promoted0 ? 1u : 0u);   // build 0.0.538 (log-only)
    if (pf_on()) pf_present(wt0, copy);   // build 0.0.540 (switch 96, T10): the present gap; OFF one load, no clock
    if (i < N48_P73_SLOTS && !gP73.s[i].logged_pr) {
        gP73.s[i].logged_pr = 1u;
        HWLOG(N48_P73_PRLINE_FMT, (unsigned long long)presentNo, (unsigned long long)phys, i, (unsigned long long)gP73.s[i].va);
    }
    if (!copy && gP73.hold_lines < N48_P73_HOLD_LINES) {
        gP73.hold_lines++;
        const uint64_t heldAll = gP73.held[0] + gP73.held[1] + gP73.held[2] + gP73.held[3] + gP73.held[N48_P73_HOLD_OLDER] +
                                 gP73.held[N48_P73_HOLD_INCOMPLETE];   // build 0.0.525: 0 unless switch 80 is ON
        HWLOG(N48_P73_HOLD_FMT, (unsigned long long)presentNo, (unsigned long long)phys, n48_p73_hold_name(why), i,
              i < N48_P73_SLOTS ? n48_p73_state_name(__atomic_load_n(&gP73.s[i].state, __ATOMIC_ACQUIRE)) : "no slot",
              i < N48_P73_SLOTS ? gP73.s[i].seq : 0u, (unsigned long long)gP73.copied, (unsigned long long)heldAll);
    }
    if (copy && c80_mode() != N48_P73_C80_OFF) c80_copy_note(presentNo, phys, i);   // build 0.0.525 (switch 80): the ring
    // build 0.0.517 ( MEDIUM-1, read-only): the first 8 copies 73 let through, each with the P seq whose state it
    // used and the gate's latest seq, so a run can pair every present with its P (the present-after-submit order assumption).
    // build 0.0.531 item 3: the gate seq printed is the LAST one the gate set (gXdCmGateSeqLast), not gXdCmGateSeq (cleared per frame).
    if (n48_p73_copy_line_due(&gP73, gP73On ? 1u : 0u, copy, i))
        HWLOG(N48_P86_COPY_FMT, (unsigned long long)presentNo, (unsigned long long)phys, i, gP73.s[i].seq,
              __atomic_load_n(&gXdCmGateSeqLast, __ATOMIC_RELAXED), gP73.copy_lines);
    wt_note_since(&gWtPresent, wt0);
    return copy;
}
// build 0.0.521 Part E: dpg_perform made the copy 73 let through (clean or with a readback difference): the glass now shows
// that P, and later copies must be NEWER (n48_p73_delivered). Only while 73 is ON.
void hw_p73_delivered() { if (gP73On) n48_p73_delivered(&gP73); }
// The other scanout writer (Navi48AccelPeer.cpp flush-hook COPY) skipped a copy because the switch is ON.
void hw_p73_flush_held() { __atomic_fetch_add(&gP73.flushHeld, 1ull, __ATOMIC_RELAXED); }
// ═══════════════════════════════════════════════════════════════════════════════════════════════════════════════════
// build 0.0.538 ( PLAN item 2; gfx_p95.h) — SWITCH 95: REPLAY A HELD PRESENT. `95 | M << 8`: M 1 ON (= 351), M 2
// OFF (= 607, the default and the boot value), bare `95` reads; joins the continuous mid-arm guard. OFF (or 73 OFF) hw_p95_on
// answers 0 and dpg_perform asks switch 73's own question exactly as 0.0.537. ON: switch 73 answers THIS present first (the same
// hw_p73_present: 94, 86, Part E, 80 unchanged); a copy empties the table (every remembered present is older in present order);
// a hold is remembered (UNKNOWN on a PENDING slot), switch 94 (if ON) gets one lock-free step on the newest remembered plane
// still PENDING-spared, and n48_p95_pick may replay the PREVIOUS present (perform number - 1) if it was held and its P is now
// COMMITTED at the same seq and newer than the glass - refused while flip mode is blocked (navi48_fm_replay_blocked). The replay only swaps dpg_perform's copy source and
// geometry: the copy itself is the unchanged path after it (flip mode's n48_fm_present or the console copy), so no lock is added.
uint32_t hw_p95_on() { return (gP73On && __atomic_load_n(&gP95.on, __ATOMIC_ACQUIRE) == N48_P95_ON) ? 1u : 0u; }
// build 0.0.539 (; gfx_p95.h n48_p95_rid_*): the replay's identity - its slot, the picked seq, the slot's gate stamp
// (gP94.tm) - taken right after the pick; dpg_perform re-reads it after the copy returns (hw_p95_after_copy). Present thread only.
static n48_p95_rid gP95Rid {};
static __attribute__((noinline)) uint32_t p95_replay(uint64_t *phys, uint64_t *len, uint32_t *pw, uint32_t *ph, uint32_t *stride,
                                                     uint32_t *surfW, uint32_t *surfH, uint32_t *swz, uint64_t presentNo)
{
    const n48_p95_geom g = { *phys, *len, *pw, *ph, *stride, *surfW, *surfH, *swz };
    (void)n48_p95_remember(&gP95, &gP73, gP95Last.why, gP95Last.slot, &g, presentNo);
    if (p94_mode() == N48_P94_ON) {   // switch 94 at the replay: one lock-free step for the newest remembered PENDING-spared plane
        const uint64_t k = n48_p95_newest_pending(&gP95, &gP73);
        if (k && k != *phys) {
            gP94.atReplay++;
            if (p94_step(k, presentNo) == N48_P94_R_PROMOTED) n48_p94_sec_count(&gP94.sec, N48_P94_OC_P94);
        }
    }
    const uint32_t glass = gP73.deliveredOk ? gP73.lastDelivered : 0u;
    n48_p95_geom o {};
    uint32_t s = 0u;
    if (!n48_p95_pick(&gP95, &gP73, navi48_fm_replay_blocked(), presentNo, &o, &s)) return 0u;
    (void)n48_p95_rid_take(&gP95Rid, &gP73, gP94.tm, o.key, s, presentNo);   // build 0.0.539 M1: re-read after the copy
    *phys = o.key; *len = o.len; *pw = o.pw; *ph = o.ph; *stride = o.stride; *surfW = o.surfW; *surfH = o.surfH; *swz = o.swz;
    n48_p94_sec_count(&gP94.sec, N48_P94_OC_P95);
    if (gP95.lines < 8u) {
        gP95.lines++;
        HWLOG(N48_P95_LINE_FMT, (unsigned long long)presentNo, (unsigned long long)gP95.lastPresentNo, (unsigned long long)o.key, s,
              glass, gP95.lines);
    }
    return 1u;
}
// build 0.0.539: timed as a whole with the glass531 wrapper (wt_ticks / wt_note_since, as hw_p73_present):
// one exit, every answer noted in gWtP95.
uint32_t hw_p95_present(uint64_t *phys, uint64_t *len, uint32_t *pw, uint32_t *ph, uint32_t *stride, uint32_t *surfW,
                        uint32_t *surfH, uint32_t *swz, uint64_t presentNo)
{
    const uint64_t wt0 = wt_ticks();
    uint32_t r = 0u;
    if (!gP73On) r = 1u;                                     // 73 OFF: every present copies (the plain question's answer)
    else if (hw_p73_present(*phys, presentNo)) {             // 73 lets THIS present copy: every remembered present is older
        n48_p95_on_copy(&gP95);
        r = 1u;
    }
    else if (__atomic_load_n(&gP95.on, __ATOMIC_ACQUIRE) != N48_P95_ON) r = 0u;   // turned OFF between the two questions: hold
    else r = p95_replay(phys, len, pw, ph, stride, surfW, surfH, swz, presentNo);
    wt_note_since(&gWtP95, wt0);
    return r;
}
// RACED is an UPPER BOUND (gfx_p95.h n48_p95_rid_raced): a gate landing after the copy had finished is counted too.
// build 0.0.539: dpg_perform, right after its copy returned (beside hw_p73_delivered), for EVERY present:
// `made` 1 = the copy happened (clean or readback). Nothing pending (no replay at this present): one load. A replay of THIS present
// is re-checked (n48_p95_rid_raced: the slot's seq, state and gate stamp against the pick's) and a race counted and logged (capped
// at 8 lines); a replay whose copy was not made, or whose present never reached the copy (flip mode held it), is only counted.
// Decision-inert: the copy has happened; nothing here changes 73's table, Part E or the glass.
void hw_p95_after_copy(uint64_t presentNo, uint32_t made)
{
    if (!gP95Rid.used) return;
    const n48_p95_rid rid = gP95Rid;
    gP95Rid.used = 0u;
    if (rid.presentNo != presentNo) { gP95.recheckStale++; return; }
    if (!made) { gP95.recheckNoCopy++; return; }
    gP95.rechecked++;
    uint32_t seqNow = 0u, gseqNow = 0u, stNow = 0u;
    if (!n48_p95_rid_raced(&rid, &gP73, gP94.tm, &seqNow, &gseqNow, &stNow)) return;
    gP95.raced++;
    if (gP95.racedLines < 8u) {
        gP95.racedLines++;
        HWLOG(N48_P95_RACED_FMT, (unsigned long long)presentNo, (unsigned long long)rid.key, rid.seq, rid.slot, seqNow,
              n48_p73_state_name(stNow), rid.gseq, gseqNow, gP95.racedLines);
    }
}
// 0.0.369 — THE HEADLESS RECOGNISER'S SWITCH, OFF BY DEFAULT AND OFF AT BOOT. `accel gfxneuter 13 | 1 << 8` sets
// it, `13 | 2 << 8` clears it, `13` alone reads it. While it is 0 the kext behaves exactly as 0.0.368 did: xlat12_headless.c is
// linked in but never called, gXdBuild.kind is always N48_CM_KIND_ENCODER, and no frame's decision changes. On, and ONLY when
// xlat12_ib_segments found nothing, the setup halves are split into render passes; what the COMMIT gate then
// demands of them is gfx_commit.h's N48_CM_KIND_* paragraph, which is tighter than the encoder case, not looser.
static volatile uint32_t gXdHeadless { 0u };
static struct { uint64_t asked, found, refused, byWhy[XLAT12_HL_REASONS]; uint32_t lastWhy, lastAt, lastDetail; } gXdHl {};
// 0.0.318: THE ARENA GATE, off by construction. Nothing sets it today; a program that does not fit its
// allocation refuses instead, which is the honest answer while SQ instruction fetch from our own leaves is unproven.
// Turning it on is a separate change with its own review - deliberately NOT a boot-arg or a verb argument, so that it
// cannot be reached from the run recipe by accident.
static constexpr uint32_t gXdRelocUse = 0u;
static struct {
    const GfxcVm *vm;
    uint32_t io[2];
    uint64_t asked, matched, unmatched, readFail;
    uint64_t relocAsked, relocPlaced, relocNoId;   /* 0.0.311: vertex asks, of which placed, of which unidentifiable */
    uint64_t relocIdUsed, dropsParams;            /* 0.0.313: identities answered by the arena; stages exporting none */
    uint64_t profileFail;                         /* 0.0.317: row FOUND but xlat12_ib_profile_stage refused it */
    uint64_t relocSuppressed;                     /* 0.0.318: a placement EXISTS but the arena gate is off */
    uint64_t lastVa, lastRelocVa; int32_t lastId; uint32_t lastStage;
    uint64_t descFree, descBad;                   /*: matched programs that read no client descriptor / that do */
    uint32_t frameDesc;                           /*: this frame's first descriptor-reading program, 0 = none (reset per policy pass) */
    uint32_t descPortOn;                          /* M4-DESC-KEXT-PORT: the switch as this policy pass read it */
    uint64_t descPortProgs;                       /* M4-DESC-KEXT-PORT: resolves of an inline / table program the path converts */
} gXdRes {};
// — THE `descriptor` RUNG, MADE HONEST. Until now n48_xv_frame.desc_status was never assigned in the
// kext: the rung passed every frame without looking. Nothing on this path translates a client's image, sampler or buffer
// descriptor - xlat12_img_desc_g10_to_g12 / xlat12_samp_desc_g10_to_g12 are called only by the tri suite route - and gfx12
// cannot read a gfx10 T#. So a frame any of whose identified programs reads a descriptor out of the client's data
// now REFUSES at this rung. Which programs do is answered from their gfx1201 machine code (tools/gfx-shader-desc.py ->
// xlat12_shader_desc.h, keyed by the same (stage, ndw, fnv) the identity match uses); a program with no row is UNPROVEN and
// refuses too.
// ON BY DEFAULT BECAUSE IT IS PROVABLY REFUSE-ONLY: n48_xv_decide returns TRANSLATE only when desc_status == 0, and before this
// change desc_status was 0 on every frame; setting it can therefore move a verdict only FROM {TRANSLATE, target-in-vram, budget}
// TO `descriptor` (the rung sits before target-in-vram), never from any refusal to TRANSLATE. The resolver's own answer
// (return value, profile fields) is untouched, so every segment status is identical. The only observable change at DECIDE is
// the verdict's NAME on frames that sample (the action was NEUTER before and is NEUTER after). Set this to 0 to restore
// 0.0.355's vacuous rung exactly.
static constexpr uint32_t gXdDescRung = 1u;
// — `target-in-vram`, TWO SWITCHES, measured over the wsgc1 capture with the offline replay.
// gXdTvramFailClosed: N5 of notes/M4-TARGETVRAM.md, the half of it that survived measurement - a colour target whose page walk
// FAILS, and a frame whose scan named more than the 64 items examined, now set the flag instead of passing silently (the
// `if (ok && !isSys)` fail-open the memo named). ON BY DEFAULT BECAUSE IT IS PROVABLY REFUSE-ONLY: it only ever sets
// target_vram to 1, and n48_xv_decide can then move a verdict only from TRANSLATE or budget to target-in-vram. It changes no
// verdict in wsgc1 (every CB resolved, 0 scans past 64). The memo's THIRD clause - refuse a CB item with VA 0 - is NOT built:
// 63 of the capture's 74 CB items are Apple's zeroed bases of UNBOUND slots, so it would refuse every frame the day the rung is
// narrowed (replay: N1 admits 4 frames, N1 + that clause admits 0). A VA-0 item would need the slot's CB_TARGET_MASK nibble
// and CB_COLORn_INFO format to be judged, and n48_gcap_scan does not carry them.
// gXdTvramDrop: N1, the rung never fires on a VRAM target. OFF, and it must stay off until X9's world also counts what it does
// not count today - GFX work that reached the CP UNTRANSLATED (the render drain's native pass, passDisarmed, the ring neuter's
// overCap / read-back mismatches), the SDMA drain's failures, and channel restarts. With a complete X9 and the
// all-or-nothing bar, every other narrowing (N2 presented-only, N3 sampled-only) refuses a producer the compositor samples -
// F2 writes the 1920x1080 intermediate F6/F8/F11 sample, F5/F10 the LUT - which X9 then turns into a closed COMMIT for the
// whole boot, so N1 is the only narrowing compatible with "every frame translates".
static constexpr uint32_t gXdTvramFailClosed = 1u;
// 0.0.367 — N1 IS NOW A RUNTIME SWITCH, AND ITS DEFAULT IS UNCHANGED (0 = the rung still fires on a VRAM target,
// which is HEAD's behaviour on every path). `accel gfxneuter 12 | M << 8` sets it (M 1 on, M 2 off, `12` alone reads it).
// THE SAFETY REVIEW'S CONDITION, ENFORCED IN CODE, NOT IN A COMMENT: turning it ON is refused unless a freshly gathered X9
// world says EVERY observer is live - the five of v2 plus C13 (engine queues) and C16 (GPU VM faults), which is exactly the
// precondition the review attached to shipping N1 alongside the descriptor port. The decision itself is n48_dep_may_drop_tvram
// in gfx_dep.h, pure and host-tested with a planted defect that enables without the observers. Turning it OFF is never refused.
static volatile uint32_t gXdTvramDrop = 0u;

// 0.0.317: COUNTING IS NOT WITNESSING - the resolver's own instrument, applied to itself.
// `no identity 6` has been reported by three runs (m4c3, m4c7, m4c8) and the only address it ever named was the LAST
// ask, so "WHICH programs" has been an inference every time. This table records every DISTINCT (stage, VA) the
// resolver could not identify, with enough beside it to name the program rather than count it: the extent under both
// terminators, the shader-cache key over the bytes as they are NOW, what `sc_lookup` says about them (which answers
// "does the blob know this program at all" - the difference between a bounded list and a list that regenerates), a
// compare against every substituted image we hold (because after substitution the bytes are OURS and the gfx10 key can
// never find them again - shadercache.h, `sc_subst_image`), and the first eight instructions.
// Read-only and off the fast path: the work is done ONCE per distinct address, every repeat is a counter bump.
#define kXdMissRows 8u
static struct {
    uint64_t va, key10, scKey, oursKey;
    uint64_t hits;
    uint32_t stage, got, l10, l12, scSt, scVer, scMiss, scFlags, scStage, oursHit, used;
    char     name[32];
    uint32_t head[8];
} gXdMiss[kXdMissRows];
static uint32_t gXdMissN { 0 };
static uint64_t gXdMissOver { 0 };

// 0.0.322: the colour-target witness, deduplicated by (slot, VA). Read-only and off the fast path, like
// the no-identity witness it is modelled on: the work is one linear scan of at most eight rows per colour target.
#define kXdTgtRows 8u
// 0.0.350: `voff` is the target page expressed as a VRAM OFFSET - the same coordinate the display
// shim prints for the plane it presents (`pipeshim: ... VidMemory VRAM %#llx`) and the same one navi48_vram_read_mm
// takes. Without it the comparison "is the frame we NOP drawing into the buffer we present?" needs fbStart applied by
// hand, off the machine, from a constant nobody re-read - exactly the arithmetic-on-an-assumed-constant that has gone
// wrong on this project before. It is computed where the submitter's VM record is in scope and only stored here.
static struct { uint64_t va, page, voff; uint32_t slot, readable, isSys, voffOk, hits, used; } gXdTgt[kXdTgtRows];
static uint32_t gXdTgtN { 0 };
static uint64_t gXdTgtOver { 0 };

static void gfxsrc_note_target(uint32_t slot, uint64_t va, uint64_t page, bool readable, bool isSys,
                               uint64_t voff, bool voffOk) {
    for (uint32_t i = 0; i < gXdTgtN; i++)
        if (gXdTgt[i].slot == slot && gXdTgt[i].va == va) { gXdTgt[i].hits++; return; }
    if (gXdTgtN >= kXdTgtRows) { gXdTgtOver++; return; }
    auto &t = gXdTgt[gXdTgtN++];
    t.used = 1; t.slot = slot; t.va = va; t.page = page; t.readable = readable ? 1u : 0u;
    t.isSys = isSys ? 1u : 0u; t.voff = voff; t.voffOk = voffOk ? 1u : 0u; t.hits = 1;
}

// `p` holds `got` dwords already read from `va` through the submitter's page table. Nothing here writes or allocates.
static void gfxsrc_note_no_identity(uint32_t stage, uint64_t va, const uint32_t *p, uint32_t got) {
    for (uint32_t i = 0; i < gXdMissN; i++)
        if (gXdMiss[i].stage == stage && gXdMiss[i].va == va) { gXdMiss[i].hits++; return; }
    if (gXdMissN >= kXdMissRows) { gXdMissOver++; return; }
    auto &m = gXdMiss[gXdMissN++];
    m.used = 1; m.stage = stage; m.va = va; m.got = got; m.hits = 1;
    for (uint32_t i = 0; i < got; i++) if (p[i] == 0xBF810000u) { m.l10 = i + 1u; break; }   // gfx10 s_endpgm
    for (uint32_t i = 0; i < got; i++) if (p[i] == 0xBFB00000u) { m.l12 = i + 1u; break; }   // gfx11+/gfx1201 s_endpgm
    m.key10 = m.l10 ? gcap_sc_key(p, m.l10) : 0ull;
    if (gXdScOpen) {
        sc_match sm {};
        m.scSt = (uint32_t)sc_lookup(&gXdSc, reinterpret_cast<const uint8_t *>(p), (size_t)got * 4u, &sm);
        m.scKey = sm.key; m.scVer = sm.verified; m.scMiss = sm.miss_reason; m.scFlags = sm.flags; m.scStage = sm.stage;
        if (m.scSt == SC_OK) {
            uint32_t nl = 0;
            const char *nm = sc_entry_name(&gXdSc, &sm, &nl);
            if (nm) { uint32_t k = 0; for (; k + 1u < sizeof(m.name) && k < nl && nm[k]; k++) m.name[k] = nm[k]; m.name[k] = 0; }
        }
    }
    {                                                            // are these bytes one of OUR images?
        uint64_t k = 0;                                          // build 0.0.484: gfx_subst_caps.h's loop
        if (n48_xd_ours_find(p, got, gXdSubst, gXdSubstRow, gXdSubstN, &k)) { m.oursHit = 1; m.oursKey = k; }
    }
    for (uint32_t i = 0; i < 8u; i++) m.head[i] = i < got ? p[i] : 0u;
}

// =================================================================================================================
// 0.0.434 (an internal design note Part 1) — SWITCH 38: PROGRAM-IDENTITY COST.
// =================================================================================================================
// `accel gfxneuter 38 | M << 8`: M 1 = T (read the 4-dword head first, then only the largest same-head row's own
// `ndw` - gfx_pgmid.h's `n48_pgm_need`, provably sufficient, never a guess); M 2 = T+M, the per-pass memo, keyed by
// (stage,VA) and cleared once per gfxsrc_policy pass (0.0.436, an internal design note design "2. M"); M 3 =
// SHADOW (run BOTH T and HEAD's full read, but USE HEAD'S ANSWER - T's is only compared, never returned); M 4 =
// SHADOW-M (0.0.436: run T+M's own path as a side trial against a SEPARATE memo/scratch, use HEAD's answer, count
// disagreements); M 0xFF = OFF, the default and the boot value, `38` alone reads. OFF is 0.0.433's
// gfxsrc_pgm_profile byte for byte APART FROM the always-on counters below (`asks`, `pgm_us`, `mm_dwords`), which
// move on EVERY call whatever M is - OFF's one gfxc_read of kXdIdDwords is exactly what they measure then; only
// `head_only`/`witness_full`/`shadow_compares`/`disagreed`/the memo counters stay 0 unless mode T, T+M, SHADOW or
// SHADOW-M actually ran that path.
static volatile uint32_t gXdPgmIdMode { N48_PGMID_MODE_OFF };
// 0.0.436 — mode T+M's real per-pass memo, and SHADOW-M's entirely separate side-trial memo (never read by the
// real T+M path, and never fed by anything that reaches gXdPgm - see gfxsrc_pgm_profile_id_read's SHADOW-M branch
// below). Both are cleared once per gfxsrc_policy pass, before the segment loop.
static n48_pm gPgmMemo {};
static n48_pm gPgmMemoShadow {};
static n48_pgmid_stats gPgmId {};
// 0.0.438 — THE TWO 1,032-BYTE n48_cg_pagerec LOCALS ARE GONE FROM THE STACK. Mode T+M's own miss
// path (gfxsrc_pgm_profile, below) and SHADOW-M's own side trial (gfxsrc_pgm_profile_id_read's SHADOW-M branch)
// each used to declare a full-size local n48_cg_pagerec (page[N48_CG_REC_PAGES] = page[128], 1,032 B) on
// Apple's own submit thread, adding 2,152 B (`subq $0x868, %rsp`, 0.0.437 measured) to gfxsrc_pgm_profile's own
// frame - about 9.5 KB deep into our frames from Apple's own stack. Neither use ever needed more than a couple of
// pages (a <=512-dword/2048-byte read spans at most 2 4-KiB pages), so N48_CG_REC_PAGES's real 128-page capacity -
// sized for a WHOLE PASS's worth of descriptor+identity reads across every segment - was never the right size for
// a single read's own scratch. Moved to file-scope statics instead of a smaller stack type: gfxsrc_pgm_profile
// already runs on the SAME single-threaded, try-locked pass gCgSegRec (above) already trusts a plain static with
// (navi48_cg_seg_begin's own comment: "gfxsrc_policy's whole pass already runs under gXdLock's try-lock"), and
// gfxsrc_pgm_profile is exactly that pass's own pgm_profile callback - so the same guarantee covers these two.
// Each is reset immediately before its own read and consumed immediately after, in strictly sequential code, never
// re-entered mid-use - the identical discipline the local it replaces already followed, just off the stack.
static n48_cg_pagerec gPgmProfileScratchTM {};       // T+M miss path's own per-read recorder (gfxsrc_pgm_profile)
static n48_cg_pagerec gPgmProfileScratchShadowM {};  // SHADOW-M's own per-read recorder (gfxsrc_pgm_profile_id_read)
static inline uint64_t n48_pgmid_ns(uint64_t t0, uint64_t t1)
{
    uint64_t ns = 0ull;
    if (t1 >= t0) absolutetime_to_nanoseconds(t1 - t0, &ns);
    return ns;
}
// The identity table's rows, copied ONCE per boot through xlat12_ib.h's by-index accessor - xlat12_shader_ids.h
// stays private to xlat12_ib.c, exactly as its own header comment says. 96 rows of headroom over today's 60
// (XLAT12_SHADER_ID_COUNT).
// 0.0.437 CORRECTED: the sentence this comment used to end on here - "a table that grew past
// the cap would simply stop contributing past row 95, which n48_pgm_need's own N48_PGMID_CAP clamp already makes
// safe either way" - was WRONG. N48_PGMID_CAP only clamps how many dwords ONE read may ever ask for; it does
// nothing about rows past this cap being silently DROPPED from n48_pgm_need's own search. A row this cap cannot
// hold could share a (stage,head) with a row that IS held, and n48_pgm_need would then answer with the SHORTER,
// wrong `ndw` - reading too FEW bytes for a program only the missing row could have matched at full length. That is
// silently unsafe, not safe either way. See gPgmIdRowsOverflow below for the fix.
// build 0.0.484 (GLASS.md Q2: "kPgmIdRowCap 96 vs 93 + 2 = 95"): 96 -> 128. The overflow still fails closed, but
// since K4 it fails closed to a 1344-dword read (N48_PGMID_CAP) on EVERY mode-T ask instead of a 512-dword one, so the
// table growing one row past 96 (r18 plus one more program) would have cost ~2.6x per ask with no other change. The
// array is a file-scope static: 128 x sizeof(n48_pgmid_row) = 3 KiB of .bss, from 2.25 KiB.
static constexpr uint32_t kPgmIdRowCap = 128u;
static n48_pgmid_row gPgmIdRows[kPgmIdRowCap];
static uint32_t gPgmIdRowN { 0u };
// 0.0.437 — THE ROW-CAP GUARD, runtime form. xlat12_shader_ids.h's own row COUNT is not a
// compile-time constant this translation unit can see (it stays private to xlat12_ib.c; only the by-index
// accessor is exported), so a static_assert here is not possible - this is the brief's OTHER branch: a runtime
// refusal that FAILS CLOSED and counts. Set ONCE, true only if the by-index accessor still answers for row
// kPgmIdRowCap itself (i.e. the real table has grown past what this cap can hold). While set, every
// gfxsrc_pgm_profile_headfirst call is refused the head-first shortcut and reads the FULL N48_PGMID_CAP window
// instead - exactly what mode OFF already does - so an overflowing table costs time, never a wrong identity.
static bool gPgmIdRowsOverflow { false };
static void gfxsrc_pgmid_rows_build()
{
    if (gPgmIdRowN) return;                          // built once - the compiled-in table never changes at runtime
    uint32_t i = 0;
    for (; i < kPgmIdRowCap; i++) {
        uint32_t stage = 0u, ndw = 0u, head[4] = { 0u, 0u, 0u, 0u };
        if (!xlat12_shader_id_row(i, &stage, &ndw, head)) break;
        gPgmIdRows[i] = n48_pgmid_row{ stage, ndw, { head[0], head[1], head[2], head[3] } };
    }
    gPgmIdRowN = i;
    if (i == kPgmIdRowCap) {
        uint32_t stage = 0u, ndw = 0u, head[4] = { 0u, 0u, 0u, 0u };
        if (xlat12_shader_id_row(kPgmIdRowCap, &stage, &ndw, head)) {
            gPgmIdRowsOverflow = true;
            HWLOG("pgmid: THE IDENTITY TABLE HAS MORE ROWS THAN kPgmIdRowCap (%u) - mode T's head-first shortcut "
                  "is REFUSED this boot (fail-closed: every ask reads the full %u-dword head-first cap, enough for "
                  "every row) until the cap is raised to match", kPgmIdRowCap, N48_PGMID_CAP);
        }
    }
}
// A read-only peek at the no-identity witness (gXdMiss, above): has (stage, va) been recorded before? Never adds a
// row or moves a counter - it only lets mode T's read decide, BEFORE reading past the head, whether THIS ask is the
// one that must grow to the full window for gfxsrc_note_no_identity's sake.
static bool gfxsrc_pgmid_already_missed(uint32_t stage, uint64_t va)
{
    for (uint32_t i = 0; i < gXdMissN; i++)
        if (gXdMiss[i].stage == stage && gXdMiss[i].va == va) return true;
    return false;
}
// MODE T'S OWN READ into `buf` (gXdPgm for the real path, gXdPgmT for SHADOW's side trial): 4 dwords, then - only
// when some identity row of THIS stage shares that exact 4-dword head - the [4, L) dwords n48_pgm_need says are
// enough to reproduce xlat12_shader_id_match's answer for ANY n >= L (gfx_pgmid.h's header comment has the proof).
// `head_only` counts an ask that stopped at 4 dwords because NO row shared the head (L == 0): no row could ever
// have matched past that point either, so this is the honest refusal, not a truncation.
// `extendWitness` is true ONLY for the real production read: if the head-first answer is unidentified AND this
// (stage, va) has never been witnessed before, the read grows to the FULL kXdIdDwords window so
// gfxsrc_note_no_identity - called by the UNCHANGED code below, on its first sighting of this address - gets
// exactly the buffer 0.0.433 always gave it; every LATER ask of the same address stays head-first, because the
// witness has it by then. SHADOW's side trial passes false: identity can never change with more bytes past L (every
// candidate row's own `ndw` already fits inside it), so skipping the extension changes no comparison - only
// mm_dwords and witness_full, which must describe the REAL path alone.
// 0.0.435: every gfxc_read here is gfxc_read_rs against a per-segment recorder - the second of the two
// callbacks the copy-overlap design names (program identity). 0.0.436 DEFECT FIX (reviewer, post-0.0.436): `rec` is
// now a PARAMETER, not always the real active recorder - a caller that needs to know exactly which VRAM pages THIS
// read touched (mode T+M's own fill, below) hands it a LOCAL n48_cg_pagerec instead; every other caller keeps
// passing navi48_cg_active_recorder() (byte-identical to before this fix).
static uint32_t gfxsrc_pgm_profile_headfirst(uint32_t stage, uint64_t va, uint32_t *buf, bool extendWitness,
                                              n48_cg_pagerec *rec)
{
    const uint32_t gotHead = gfxc_read_rs(*gXdRes.vm, va, buf, N48_PGMID_HEAD_DWORDS, nullptr, rec);
    gPgmId.mm_dwords += gotHead;
    if (gotHead < N48_PGMID_HEAD_DWORDS) { gPgmId.head_only++; return gotHead; }   // too little for the head test itself
    const uint32_t head[4] = { buf[0], buf[1], buf[2], buf[3] };
    // 0.0.437: an overflowed row table (gPgmIdRowsOverflow, set at build time above) makes
    // n48_pgm_need's own answer untrustworthy - it can only search the rows this cap held - so every ask fails
    // closed to the full window instead, exactly mode OFF's own read length.
    const uint32_t L = gPgmIdRowsOverflow ? N48_PGMID_CAP : n48_pgm_need(stage, head, gPgmIdRows, gPgmIdRowN);
    uint32_t got = gotHead;
    if (L == 0u) {
        gPgmId.head_only++;                          // no identity row of this stage shares this head at all
    } else if (L > got) {
        const uint32_t want = L - got;
        const uint32_t extra = gfxc_read_rs(*gXdRes.vm, va + (uint64_t)got * 4ull, buf + got, want, nullptr, rec);
        gPgmId.mm_dwords += extra;
        got += extra;
    }
    // build 0.0.484 (GLASS.md Q2 K4): the witness extension grows to kXdIdDwords - the window this comment has always
    // named ("exactly the buffer 0.0.433 always gave it") - and no longer to N48_PGMID_CAP. The two were the same number
    // (512) through 0.0.483; K4 raised the cap to 1344 for glass, and growing every first sighting of an unknown program
    // to 1344 dwords would change what the witness records and cost 2.6x the MM traffic for nothing a 512-dword read
    // did not already give it. gfx_subst_caps.h static_asserts kXdIdDwords <= N48_PGMID_CAP (gXdPgmT's width).
    if (extendWitness && got < kXdIdDwords) {
        const int idPeek = xlat12_shader_id_match(stage, buf, got);
        if (idPeek < 0 && !gfxsrc_pgmid_already_missed(stage, va)) {
            // 0.0.437 — A FULL WITNESS TABLE = ALREADY WITNESSED. gfxsrc_note_no_identity's own
            // full-table guard (below: `if (gXdMissN >= kXdMissRows) { gXdMissOver++; return; }`, checked BEFORE it
            // ever dereferences `p`) means a new (stage,va) can never be STORED once the table is full - so growing
            // this read to the full 512-dword window for it buys nothing: the bytes would only be handed to a call
            // that counts an overflow and throws them away unread. Skip the extension and count it instead.
            if (gXdMissN >= kXdMissRows) {
                gPgmId.witness_skip_full++;
            } else {
                const uint32_t want = kXdIdDwords - got;
                const uint32_t extra = gfxc_read_rs(*gXdRes.vm, va + (uint64_t)got * 4ull, buf + got, want, nullptr, rec);
                gPgmId.mm_dwords += extra;
                got += extra;
                gPgmId.witness_full++;
            }
        }
    }
    return got;
}
// 0.0.436 (an internal design note Part 1, design "2. M") — THE MEMO'S OWN LOOKUP. Returns true
// only for a VALID hit: `m` has a row for (stage,va), the copy-guard ring mark has not moved since it was filled
// (navi48_cg_ring_mark_now - "any Part-2 guard event invalidates it", the design's own words, not merely an
// overlapping one), and none of its pages are currently poisoned (navi48_cg_poison_overlaps_page). On a valid hit
// with `noteRecorder`, the row's pages are noted into the active per-segment recorder exactly as gfx_copyguard.h's
// own header comment requires of a cache that answers without re-reading ("or those pages are invisible to this
// check") — SHADOW-M's inner trial (below) passes false: HEAD's own full kXdIdDwords read, at every one of its call
// sites, already notes a strict superset of any head-first read's pages from the same VA, so noting them a second
// time would be redundant, not unsafe either way. Every other return bumps exactly one of gPgmId's own miss
// counters so the report line says WHY a memoised ask still did the read.
// build 0.0.540 (switch 96 ON only; ): the real memo's misses, asked of two SHADOW memos that answer nothing.
// A cold miss asks the cross-frame shadow (filled beside every real fill, never cleared per pass): would its tag have been there, and
// would it still be valid (its fill mark still the ring's)? A ring-mark invalidation asks a RANGE-AWARE check: would the row still
// hold if only copy-guard events overlapping ITS pages counted (no wrap, no event since its fill over any of its pages)?
static __attribute__((noinline)) void pf_pm_cold(uint32_t stage, uint64_t va)
{
    uint32_t valid = 0u;
    const uint32_t tag = n48_pf_xf_ask(&gPfXfDm, stage, va, navi48_cg_ring_mark_now(), &valid);
    pf_count(N48_PF_C_XF_ASKED, 1u);
    if (tag) pf_count(N48_PF_C_XF_TAG, 1u);
    if (valid) pf_count(N48_PF_C_XF_VALID, 1u);
}
static __attribute__((noinline)) void pf_pm_range(const n48_pm_row *row)
{
    pf_count(N48_PF_C_RANGE_ASKED, 1u);
    const n48_cg_ring *g = navi48_cg_ring_ptr();
    const uint64_t now = n48_cg_ring_mark(g);
    if (n48_cg_ring_wrapped(row->fillMark, now)) return;
    for (uint32_t i = 0; i < row->npages && i < N48_PM_PAGES; i++)
        if (n48_cg_ring_scan_range(g, row->fillMark, now, row->pages[i], row->pages[i] + 4096ull) != N48_CG_RING_NONE) return;
    pf_count(N48_PF_C_RANGE_HIT, 1u);
}
// Which shadow: no row = a cold miss (the cross-frame shadow); a row whose fill mark is not the ring's = an invalidation (range-aware).
static __attribute__((noinline)) void pf_pm_shadow(const n48_pm_row *row, uint32_t stage, uint64_t va)
{
    if (!row) pf_pm_cold(stage, va);
    else if (navi48_cg_ring_mark_now() != row->fillMark) pf_pm_range(row);
}
static bool gfxsrc_pgmid_memo_try(n48_pm *m, uint32_t stage, uint64_t va, int *outId, bool noteRecorder)
{
    const n48_pm_row *row = n48_pm_lookup(m, stage, va);
    // build 0.0.540 (T8, switch 96 ON only): the two shadow asks, BEFORE the unchanged miss lines below (OFF: one load).
    if (m == &gPgmMemo && pf_on()) pf_pm_shadow(row, stage, va);
    if (!row) { gPgmId.pm_misses++; return false; }
    if (navi48_cg_ring_mark_now() != row->fillMark) { gPgmId.pm_inval++; return false; }
    for (uint32_t i = 0; i < row->npages; i++)
        if (navi48_cg_poison_overlaps_page(row->pages[i])) { gPgmId.pm_poison_miss++; return false; }
    if (noteRecorder) {
        n48_cg_pagerec *rec = navi48_cg_active_recorder();
        for (uint32_t i = 0; i < row->npages; i++) n48_cg_pagerec_note(rec, row->pages[i], 4096u);
    }
    *outId = (int)row->id;
    gPgmId.pm_hits++;
    return true;
}
// THE MEMO'S OWN FILL, called after a miss resolved `id` the normal way. `fillMark` is the ring mark the CALLER took
// BEFORE the read that resolved it (the design: the fill mark must predate the read, not follow it, or an event
// racing the read itself could be missed). 0.0.436 DEFECT FIX (reviewer, post-0.0.436): the row's pages come from
// `local` - the SAME per-call n48_cg_pagerec the caller handed gfxsrc_pgm_profile_headfirst/gfxc_read_rs as `rec`
// for the read that just resolved `id` - never derived from `va`. `local->page[]` holds VRAM OFFSETS
// (gfxc_read_core's own `voff`, the coordinate the copy guard's slots/ring/poison all use), exactly what a later
// lookup's ring-mark and poison checks need to compare against. A program resolved entirely from SYSTEM memory
// notes NO page here (gfxc_read_core never calls n48_cg_pagerec_note for a sysPages read - see its own comment):
// `local->n == 0` is then a valid, SAFE row, because our VRAM residency copier can never write system memory, so
// there is nothing the ring/poison/slot checks could ever need to see for it. Bumps gPgmId.pm_not_stored when
// `local` overflowed or touched more than N48_PM_PAGES pages, or when the table is already full.
// build 0.0.484 (GLASS.md Q2 K4): the rule is gfx_pgmid.h's n48_pm_store_rec (the host model runs the same one), at
// N48_PM_PAGES = 3, which gfx_pgmid.h's page proof shows is enough for any read up to N48_PGMID_CAP (1344) dwords - so a
// glass read that ends in a third page is memoised rather than refused. The 16-byte local `pages[2]` copy is gone: the
// recorder's own page array is handed over, read only at [0, n) after the n <= N48_PM_PAGES check.
static void gfxsrc_pgmid_memo_fill(n48_pm *m, uint32_t stage, uint64_t va, int id, uint64_t fillMark,
                                    const n48_cg_pagerec *local)
{
    if (!n48_pm_store_rec(m, stage, va, (int32_t)id, fillMark, local->page, local->n, local->overflow)) gPgmId.pm_not_stored++;
    if (m == &gPgmMemo && pf_on()) n48_pf_xf_fill(&gPfXfDm, stage, va, fillMark);   // build 0.0.540 (T8): the shadow's fill
}
// =============================================================================================================================
// build 0.0.540 (; gfx_perf540.h) — SWITCH 96, perf540: THE TOTALS, THE PER-SECOND LINE, THE ARM, THE REPORT.
// The snapshot scratch buffers are file-scope statics (never on Apple's stack): gPfCurWin is used only by the window's owner
// (gPfWinBusy, a try flag: a tick that finds it busy skips), gPfCurArm only at the START / STOP sites (the first commit of an
// arm under gXdLock; xd_shot_finish's one continuous stop).
static n48_pf_arm gPfArm {};
static n48_pf_win gPfWin {};
static n48_pf_tot gPfCurWin {}, gPfCurArm {}, gPfDelta {};
static volatile uint32_t gPfWinBusy { 0u };
static volatile uint32_t gPfInFlight { 0u };   // GFX hook calls between their enter and exit (T1: an overlap has no idle gap)
static volatile uint64_t gPfLastExit { 0ull };  // the last GFX hook call's exit (uptime ticks)
static uint64_t gPfLastPresent { 0ull };        // the last present's entry (uptime ticks; the present thread only)
static void pf_build(n48_pf_tot *o)
{
    const uint64_t *a = reinterpret_cast<const uint64_t *>(&gPf);
    uint64_t *w = reinterpret_cast<uint64_t *>(o);
    for (uint32_t i = 0; i < (uint32_t)N48_PF_TOT_WORDS; i++) w[i] = __atomic_load_n(&a[i], __ATOMIC_RELAXED);
    o->pm[0] = gPgmId.pm_hits; o->pm[1] = gPgmId.pm_misses; o->pm[2] = gPgmId.pm_inval; o->pm[3] = gPgmId.pm_poison_miss;
    navi48_pf540_ext_snapshot(&o->x);
}
// The per-second line while armed (hw_cm_armed), asked at every GFX hook exit and every present (ON only). `now` in uptime ticks.
static __attribute__((noinline)) void pf_tick(uint64_t now)
{
    uint64_t ns = 0ull;
    absolutetime_to_nanoseconds(now, &ns);
    if (__atomic_exchange_n(&gPfWinBusy, 1u, __ATOMIC_ACQUIRE)) return;
    if (n48_pf_win_want(&gPfWin, hw_cm_armed(), ns / 1000ull)) {
        pf_build(&gPfCurWin);
        // build 0.0.543 item B (stack): the two window vectors grew by switch 101's six counters, so they are file-scope statics now
        // (pf_tick's frame would have grown by 0x60); only the gPfWinBusy holder reaches here, and both are re-zeroed every tick.
        static n48_pf_secv v; v = n48_pf_secv {};
        n48_pf_secv_of(&gPfCurWin, &v);
        static n48_pf_secline L; L = n48_pf_secline {};
        if (n48_pf_win_close(&gPfWin, &v, ns / 1000ull, &L)) HWLOG(N48_PF_SEC_FMT, N48_PF_SEC_ARGS(L));
        // build 0.0.543 item B (switch 101): the same window's census, right after its sec line (census OFF: nothing).
        if (L.line && __atomic_load_n(&gWc.census, __ATOMIC_RELAXED)) HWLOG(N48_PF_WCU_SEC_FMT, N48_PF_WCU_SEC_ARGS(L));
    }
    __atomic_store_n(&gPfWinBusy, 0u, __ATOMIC_RELEASE);
}
// T1: a GFX hook call's entry (ON only). The idle gap is entry minus the previous exit, only when no other call is in flight.
static __attribute__((noinline)) uint32_t pf_hook_enter(uint64_t t0)
{
    __atomic_fetch_add(&gPfGen, 1u, __ATOMIC_RELAXED);
    const uint32_t others = __atomic_fetch_add(&gPfInFlight, 1u, __ATOMIC_RELAXED);
    const uint64_t last = __atomic_load_n(&gPfLastExit, __ATOMIC_RELAXED);
    if (others) {
        pf_count(N48_PF_C_OVERLAP, 1u);
    } else if (last && t0 >= last) {
        const uint64_t gap = pf_ns(last, t0);
        __atomic_fetch_add(&gPf.idle_b[n48_pf_idle_bucket(gap / 1000ull)], 1ull, __ATOMIC_RELAXED);
        pf_count(N48_PF_C_IDLE_NS, gap);
    }
    const int pid = proc_selfpid();
    const int64_t ws = hw_d84_ws_pid();
    pf_count(pid == 0 ? (uint32_t)N48_PF_C_CALLER_KERN : (ws >= 0 && (int64_t)pid == ws) ? (uint32_t)N48_PF_C_CALLER_WS
                                                                                         : (uint32_t)N48_PF_C_CALLER_OTHER, 1u);
    return 0x100u | navi48_pf540_hook_enter();   // nonzero: the exit below runs
}
static __attribute__((noinline)) void pf_hook_exit(uint64_t t0, uint32_t tok)
{
    const uint64_t t1 = pf_ticks();
    const uint64_t ns = pf_ns(t0, t1);
    pf_add(N48_PF_T_HOOK, ns);
    uint64_t cur = __atomic_load_n(&gPf.hook_max_ns, __ATOMIC_RELAXED);
    while (ns > cur && !__atomic_compare_exchange_n(&gPf.hook_max_ns, &cur, ns, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) { }
    __atomic_store_n(&gPfLastExit, t1, __ATOMIC_RELAXED);
    __atomic_fetch_sub(&gPfInFlight, 1u, __ATOMIC_RELAXED);
    navi48_pf540_hook_exit(tok & 0xffu);
    pf_tick(t1);
}
// T10: a present's entry (hw_p73_present's own wt0; ON only). The present thread only (dpg_perform), like gP94.sec.
static __attribute__((noinline)) void pf_present(uint64_t t0, uint32_t copy)
{
    if (gPfLastPresent && t0 >= gPfLastPresent)
        __atomic_fetch_add(&gPf.pgap_b[n48_pf_present_bucket(pf_ns(gPfLastPresent, t0) / 1000ull)], 1ull, __ATOMIC_RELAXED);
    gPfLastPresent = t0;
    pf_count(N48_PF_C_PRESENTS, 1u);
    if (copy) pf_count(N48_PF_C_COPIED, 1u);
    pf_tick(t0);
}
// T4: the frame's translate time (gfxsrc_policy's own phXlat, stored at its end while ON) by the frame's outcome at the gate.
static uint64_t gPfXlatNs { 0ull };   // under gXdLock (the policy and the decide frame that reads it)
static __attribute__((noinline)) void pf_xlat_outcome(uint32_t commitOk, uint32_t verdictTranslate)
{
    pf_add(commitOk ? (uint32_t)N48_PF_T_XLAT_OK : verdictTranslate ? (uint32_t)N48_PF_T_XLAT_GREF : (uint32_t)N48_PF_T_XLAT_VREF,
           gPfXlatNs);
    gPfXlatNs = 0ull;
}
// build 0.0.540 item 6(c)/(d) (gfx_late540.h; switch 96 ON only): the late-phase lines' caps (reset at each START), the counts
// by first failing clause, and the gate's note from gfxsrc_commit_try that the decide frame prints with the frame's signature.
// Under gXdLock (the commit and the decide frame that reads it).
static n48_lt_lines gLtGateLines {}, gLtSegLines {};
static uint64_t gLtClause[N48_LT_CLAUSES] {}, gLtSegFrames { 0ull };
static struct { uint32_t valid, clause, verdict, reason, detail; } gLtGate {};
// The CONTINUOUS START (gfxsrc_commit_try, after the START line): the snapshot the STOP subtracts. ON only.
static __attribute__((noinline)) void pf_arm_start()
{
    if (!pf_on()) return;
    n48_lt_lines_reset(&gLtGateLines);   // build 0.0.540 item 6: the late-phase lines start a new arm
    n48_lt_lines_reset(&gLtSegLines);
    __atomic_store_n(&gPf.hook_max_ns, 0ull, __ATOMIC_RELAXED);   // the STOP's max is this arm's
    pf_build(&gPfCurArm);
    n48_pf_arm_start(&gPfArm, &gPfCurArm, latch_now_us());
    pf_count(N48_PF_C_ARMS_STARTED, 1u);
}
// The CONTINUOUS STOP (xd_shot_finish, after the STOP line): this arm's deltas, 15 lines; nothing without a START snapshot but one
// line saying so. ON only - nothing is printed while OFF.
static void pf_arm_stop()
{
    if (!pf_on()) return;
    pf_build(&gPfCurArm);
    if (!n48_pf_arm_stop(&gPfArm, &gPfCurArm, &gPfDelta)) {
        pf_count(N48_PF_C_ARMS_NOSTART, 1u);
        HWLOG(N48_PF_NOSTART_FMT);
        return;
    }
    pf_count(N48_PF_C_ARMS_STOPPED, 1u);
    const n48_pf_tot *d = &gPfDelta;
    const uint64_t now = latch_now_us();
    HWLOG(N48_PF_STOP_FMT, (unsigned long long)(now >= gPfArm.start_us ? now - gPfArm.start_us : 0ull), gPfWin.lines,
          (unsigned long long)gPfWin.suppressed);
    HWLOG(N48_PF_L1_FMT, N48_PF_L1_ARGS(d));
    HWLOG(N48_PF_L2_FMT, N48_PF_L2_ARGS(d));
    HWLOG(N48_PF_L3_FMT, N48_PF_L3_ARGS(d));
    HWLOG(N48_PF_L4_FMT, N48_PF_L4_ARGS(d));
    HWLOG(N48_PF_L5_FMT, N48_PF_L5_ARGS(d));
    HWLOG(N48_PF_L6_FMT, N48_PF_L6_ARGS(d));
    uint64_t dec[3], oth[3];
    n48_pf_mm_fold(&d->x, 0u, dec);
    n48_pf_mm_fold(&d->x, 1u, oth);
    HWLOG(N48_PF_L7_FMT, N48_PF_L7_ARGS(d));
    HWLOG(N48_PF_L8_FMT, N48_PF_L8_ARGS(d, dec, oth));
    HWLOG(N48_PF_L9_FMT, N48_PF_L9_ARGS(d));
    HWLOG(N48_PF_L10_FMT, N48_PF_L10_ARGS(d));
    HWLOG(N48_PF_L11_FMT, N48_PF_L11_ARGS(d));
    HWLOG(N48_PF_L12_FMT, N48_PF_L12_ARGS(d));
    HWLOG(N48_PF_L13_FMT, N48_PF_L13_ARGS(d));
    HWLOG(N48_PF_L14_FMT, N48_PF_L14_ARGS(d));
    // The arm is over: its per-second window closes here too (a later arm opens its own, with a fresh line budget, even if no hook
    // call or present ticked the window while unarmed in between). A busy window owner closes it at its own next unarmed tick.
    if (!__atomic_exchange_n(&gPfWinBusy, 1u, __ATOMIC_ACQUIRE)) {
        gPfWin.open = 0u;
        __atomic_store_n(&gPfWinBusy, 0u, __ATOMIC_RELEASE);
    }
}
// The verb's status line (any M of `gfxneuter 96`).
static void pf_report_line(const char *how)
{
    HWLOG(N48_PF_STATUS_FMT, pf_on() ? N48_PF_ON_TXT : N48_PF_OFF_TXT, how,
          (unsigned long long)gPf.c[N48_PF_C_ARMS_STARTED], (unsigned long long)gPf.c[N48_PF_C_ARMS_STOPPED],
          (unsigned long long)gPf.c[N48_PF_C_ARMS_NOSTART], gPfWin.lines, (unsigned long long)gPfWin.suppressed);
    HWLOG(N48_LT_COUNT_FMT, (unsigned long long)gLtClause[N48_LT_NOT_ARMED], (unsigned long long)gLtClause[N48_LT_VERDICT],   // item 6
          (unsigned long long)gLtClause[N48_LT_NOT_BUILT], (unsigned long long)gLtClause[N48_LT_NO_BUFFERS],
          (unsigned long long)gLtClause[N48_LT_DEP], (unsigned long long)gLtClause[N48_LT_MEMDST],
          (unsigned long long)gLtClause[N48_LT_RING_FULL], (unsigned long long)gLtClause[N48_LT_CONT_NO_FENCE],
          (unsigned long long)gLtClause[N48_LT_CS_ELIDE], (unsigned long long)gLtClause[N48_LT_DRAW_ELIDE],
          (unsigned long long)gLtClause[N48_LT_HEAPGEN], (unsigned long long)gLtSegFrames,
          (unsigned long long)gLtGateLines.suppressed, (unsigned long long)gLtSegLines.suppressed);
}
// THE READ, gated by switch 38 (see the paragraph above). Fills gXdPgm and returns the dword count exactly as
// gfxsrc_pgm_profile's OLD single gfxc_read did, so the stage-1 relocation block and the UNCHANGED
// `int id = xlat12_shader_id_match(...)` line right after it see the same buffer/got contract whichever mode ran.
// (Mode T+M itself is handled one level up, in gfxsrc_pgm_profile, because a valid hit must skip the match too -
// this function is never called with N48_PGMID_MODE_TM.)
static uint32_t gfxsrc_pgm_profile_id_read(uint32_t stage, uint64_t va, uint32_t mode)
{
    gfxsrc_pgmid_rows_build();
    if (mode == N48_PGMID_MODE_SHADOW_M) {
        // HEAD'S OWN ANSWER, UNCHANGED, into gXdPgm - exactly mode 3's own real path, so every downstream byte is
        // byte for byte SHADOW's (and OFF's).
        const uint32_t gotHead = gfxc_read_rs(*gXdRes.vm, va, gXdPgm, kXdIdDwords, nullptr, navi48_cg_active_recorder());
        gPgmId.mm_dwords += gotHead;
        if (!gotHead) return 0u;
        if (gXdPgmT) {
            const int idHead = xlat12_shader_id_match(stage, gXdPgm, gotHead);
            // THE SIDE TRIAL: mode T+M's OWN path, against a SEPARATE memo (gPgmMemoShadow) and SEPARATE scratch
            // (gXdPgmT) - it can never feed gXdPgm or the real gPgmMemo, so "use HEAD's answer" is structural here
            // exactly as it is for mode 3.
            int idM = -1;
            const bool hit = gfxsrc_pgmid_memo_try(&gPgmMemoShadow, stage, va, &idM, /*noteRecorder=*/false);
            if (!hit) {
                const uint64_t markBefore = navi48_cg_ring_mark_now();
                // 0.0.436 DEFECT FIX: a LOCAL recorder for THIS read's own pages (never derived from `va`) - HEAD's
                // own full read, just above, already notes a strict superset into the real active recorder, so
                // this trial's pages are not re-noted there too (they would be redundant, never unsafe, but the
                // real recorder is not this function's job).
                // 0.0.438: the file-scope scratch replaces the old 1,032-byte local - see its own
                // comment above gPgmProfileScratchTM/gPgmProfileScratchShadowM.
                n48_cg_pagerec_reset(&gPgmProfileScratchShadowM);
                const uint32_t gotT = gfxsrc_pgm_profile_headfirst(stage, va, gXdPgmT, false, &gPgmProfileScratchShadowM);
                idM = gotT ? xlat12_shader_id_match(stage, gXdPgmT, gotT) : -1;
                gfxsrc_pgmid_memo_fill(&gPgmMemoShadow, stage, va, idM, markBefore, &gPgmProfileScratchShadowM);
            }
            gPgmId.shadow_compares++;
            if (idM != idHead) gPgmId.m_disagreed++;
        }
        return gotHead;
    }
    if (mode == N48_PGMID_MODE_SHADOW) {
        // HEAD'S OWN ANSWER, UNCHANGED, into gXdPgm - this is what the rest of gfxsrc_pgm_profile actually uses.
        const uint32_t gotHead = gfxc_read_rs(*gXdRes.vm, va, gXdPgm, kXdIdDwords, nullptr, navi48_cg_active_recorder());
        gPgmId.mm_dwords += gotHead;
        if (!gotHead) return 0u;
        // THE SIDE TRIAL, into the SEPARATE gXdPgmT scratch - it can never feed gXdPgm/got, so a disagreement can
        // never leak into the answer this ask returns; "use the old answer" (the design's own words) is structural.
        if (gXdPgmT) {
            const uint32_t gotT = gfxsrc_pgm_profile_headfirst(stage, va, gXdPgmT, false, navi48_cg_active_recorder());
            const int idHead = xlat12_shader_id_match(stage, gXdPgm, gotHead);
            const int idT    = xlat12_shader_id_match(stage, gXdPgmT, gotT);
            gPgmId.shadow_compares++;
            if (idT != idHead) gPgmId.disagreed++;
        }
        return gotHead;
    }
    if (mode == N48_PGMID_MODE_T) return gfxsrc_pgm_profile_headfirst(stage, va, gXdPgm, true, navi48_cg_active_recorder());
    // Any other value (OFF, or a mode this brief never lets the switch select) is 0.0.433's read, byte for byte,
    // now routed through gfxc_read_rs (0.0.435) so this ask's pages are recorded too.
    const uint32_t got = gfxc_read_rs(*gXdRes.vm, va, gXdPgm, kXdIdDwords, nullptr, navi48_cg_active_recorder());
    gPgmId.mm_dwords += got;
    return got;
}

// D4-PRIME-FIXES.md item 3(b)/item 4 — P'S TABLE ROW, GATED. `accel gfxneuter 43 | M<<8`: M 1 ON
// (= 299), M 0xFF OFF (= 65323, the default and boot value), bare `43` reads and changes nothing. A HARDWARE-OUTPUT
// change (P's draws become TRANSLATED, where today they are not), so it is its OWN switch, independent of D4'
// (switch 40) - throwing 40 never enables it and throwing this never enables 40. OFF, `gfxsrc_pgm_profile` (right
// below, its only reader) zeroes any `ps_table_abi1` that `xlat12_table_abi_is_gated` names back to 0 right after
// xlat12_ib_profile_stage resolves it, so P is UNTRANSLATED exactly as before src/xlat12/xlat12_ib.c's kDTableAbi
// grew this row - every other kDTableAbi row (GPUPass, UberCompositeFragment) is unaffected, gated by nothing.
// Declared HERE (ahead of gXpOn/gXpD4 and friends, which sit far below) because this is its one and only reader.
static volatile uint32_t gP43On { 0u };
static struct { uint64_t asks, gated, admitted; } gP43 {};
// build 0.0.470 (an internal design note section 3) — SWITCH 51, the two NEW table shapes (no sampler:
// T/AP/AR/AV/AW/AX; class 10: AZ). `accel gfxneuter 51 | M<<8`: M 1 ON (= 307), M 0xFF OFF (= 65331, the default and boot
// value; M 2 is accepted as OFF too, the 48-52 spelling), bare `51` reads and changes nothing. OFF, `gfxsrc_pgm_profile`
// zeroes any `ps_table_abi1` that `xlat12_table_abi_new_shape` names (a property of the row's own fields, not a list),
// right AFTER switch 43's own gate - and every such row is ALSO in the 43 list - so these draws are translated only with
// BOTH 43 and 51 ON: 43 alone never admits them, 51 alone admits nothing. Declared beside gP43On: same only reader.
static volatile uint32_t gT51On { 0u };
static struct { uint64_t asks, gated, admitted; } gT51 {};
// build 0.0.448 item 1 (MIB-A1-PATH.md Q1 B2/B3, WITHIN ONE TRANSLATION - no cross-segment carry): switch 44
// (`gfxneuter 44`), DEFAULT OFF. ON, gfxsrc_policy (below) sets XLAT12_EXTRA_UD_REEMIT on every segment that also
// gets XLAT12_EXTRA_TABLE_DESC (the descriptor port, `dp`) - see xlat12_ib.h's own comment on the flag for what it
// changes. Declared here beside gP43On for the same reason: this is its only reader's neighbourhood.
static volatile uint32_t gXdUdReemitOn { 0u };
// build 0.0.451 item 6: `reemitN` accumulates ds.ud_reemit_n (xlat12_draw_stats) across every successfully
// translated segment - printed on the SAME existing switch 44 report line below, no new verb.
static struct { uint64_t segsOn, reemitN; } gXdUdReemitS {};
// build 0.0.449 item 1 (F1, review of 0.0.448: the file-scope gUdCarry in src/xlat12 was a reentrancy
// race between this policy thread and any other caller of xlat12_ib_translate_draw_ex that could overlap it -
// SUSPECTED whether the render drain actually can, but the design does not depend on the answer). THE ONE
// STATIC CARRY THIS POLICY OWNS, under gXdLock like everything else gfxsrc_policy touches. xlat12_ib.c zeroes
// `*ex->ud_carry` itself at the top of every translate call (the SAME "once per translation" point DPair's own
// ud_seen/ud_pos are zeroed), so this storage never needs zeroing here - only declaring and handing over the
// pointer. hw_hook_render_xlat, the render drain and xlat12_ib_draw_selftest never set XLAT12_EXTRA_UD_REEMIT
// and never touch this: they build their OWN xlat12_draw_extra with flags 0 (grep confirms no other call site
// in this file sets the bit), so ex.ud_carry there stays whatever their own zero-initialised struct gives it -
// NULL - which xlat12_ib.c never dereferences without the flag.
static xlat12_ud_carry gPolicyUdCarry {};

static int gfxsrc_pgm_profile(void *ctx, uint32_t stage, uint64_t va, xlat12_draw_profile *out) {
    Pf540Scope pfs(N48_PF_T_CB_PGM, N48_MMT_J_PGMID);   // build 0.0.540 (switch 96, T4): one clock pair; OFF one load (+ the JUDGE sub-tag PGMID)
    (void)ctx;
    gXdRes.asked++; gXdRes.lastVa = va; gXdRes.lastStage = stage; gXdRes.lastId = -1;
    if (!gXdRes.vm || !gXdPgm) return 0;
    gPgmId.asks++;
    uint64_t pgT0 = 0ull, pgT1 = 0ull;
    clock_get_uptime(&pgT0);                          // ALWAYS timed - the instrument's own promise, switch or no
    // 0.0.436 (an internal design note Part 1, design "2. M") — MODE T+M: the per-pass memo,
    // tried BEFORE the head-first read. A VALID hit (gfxsrc_pgmid_memo_try) skips the read AND the match below
    // entirely - `id` comes from the memo directly - because everything from the match down is otherwise UNCHANGED
    // (the design's own words) and safe to skip on a hit: `xlat12_ib_profile_stage`/`xlat12_shader_id_desc_*` (both
    // called further down, unconditionally on `id`) take only the integer `id`, never a byte; `out->vs_pgm_va` is
    // compile-time 0 regardless of this switch (the static_assert just below), so the stage-1 relocation block's
    // ONLY write is already dead code whether this is a hit or not - it is still skipped below (`!memoHit`) purely
    // to keep its OWN counters (relocAsked/relocPlaced/relocSuppressed) from describing a stale program's bytes;
    // and `gfxsrc_note_no_identity` (called unconditionally when `id < 0`, unchanged) never dereferences its buffer
    // for an (stage,va) it has already witnessed - and a hit whose stored `id` is negative can only exist because
    // an EARLIER miss for this exact (stage,va) already witnessed it with real bytes - so that call is safe left
    // unguarded, exactly as the design says: "a hit with id < 0 uses a repeat-only witness that never reads gXdPgm".
    bool memoHit = false;
    int id = -1;
    uint64_t fillMarkBefore = 0ull;
    const uint32_t mode = gXdPgmIdMode;
    // 0.0.438: THE IDENTITY ROW TABLE MUST EXIST BEFORE ANY MODE'S FIRST READ. Every mode used to
    // reach it only through gfxsrc_pgm_profile_id_read, whose own first line calls gfxsrc_pgmid_rows_build() - but
    // mode T+M's miss path below calls gfxsrc_pgm_profile_headfirst DIRECTLY, never through that function, so a boot
    // that starts in T+M (or switches to it before any other mode ever ran) asked n48_pgm_need to search a table
    // that had never been built (gPgmIdRowN == 0), and n48_pgm_need's own search over zero rows can only answer
    // L == 0 - "no identity row shares this head" - for every ask, which fails closed (gPgmId.head_only++) but voids
    // T+M as the first mode of a boot. Build it here instead, at the one point every mode - memo hit, T+M miss, and
    // the id_read call below - passes before it reads anything; gfxsrc_pgmid_rows_build() is idempotent (its own
    // first line returns immediately once gPgmIdRowN is set), so calling it again from gfxsrc_pgm_profile_id_read is
    // unchanged, harmless, and kept as-is.
    gfxsrc_pgmid_rows_build();
    // 0.0.436 DEFECT FIX (reviewer, post-0.0.436): the resolving read's OWN pages, in VRAM offsets - never derived
    // from `va` (a VMID-2 GPU VA is not a VRAM offset; the copy guard's slots/ring/poison are all VRAM ranges). Only
    // mode T+M's own miss path below ever populates or reads this; every other mode leaves it untouched.
    // 0.0.438: gPgmProfileScratchTM (file scope) replaces the old 1,032-byte local - see its own
    // comment above its declaration.
    if (mode == N48_PGMID_MODE_TM) memoHit = gfxsrc_pgmid_memo_try(&gPgmMemo, stage, va, &id, /*noteRecorder=*/true);
    uint32_t got;
    if (memoHit) {
        got = 1u;   // sentinel: no read happened here. Only its nonzero-ness is tested below (readFail); the
                    // relocation block and the match are gated on `memoHit` directly, never on `got`.
    } else if (mode == N48_PGMID_MODE_TM) {
        fillMarkBefore = navi48_cg_ring_mark_now();          // BEFORE the read (the design)
        n48_cg_pagerec_reset(&gPgmProfileScratchTM);
        got = gfxsrc_pgm_profile_headfirst(stage, va, gXdPgm, true, &gPgmProfileScratchTM);
        // The segment check must still see these pages (gfx_copyguard.h's own contract) - note them into the REAL
        // active recorder too, exactly as this read would have if it had been given that recorder directly.
        n48_cg_pagerec *activeRec = navi48_cg_active_recorder();
        for (uint32_t i = 0; i < gPgmProfileScratchTM.n; i++)
            n48_cg_pagerec_note(activeRec, gPgmProfileScratchTM.page[i], 4096u);
    } else {
        got = gfxsrc_pgm_profile_id_read(stage, va, mode);
    }
    clock_get_uptime(&pgT1);
    gPgmId.pgm_us += n48_pgmid_ns(pgT0, pgT1) / 1000ull;
    if (!got) { gXdRes.readFail++; return 0; }
    // 0.0.311: WHERE DOES THIS VERTEX PROGRAM LIVE? Per program, at the moment the stream binds it, because
    // one segment binds several and only some are placed ( measured nine draws changing program inside one segment).
    // Keyed exactly as the identification is - the shader-cache key over Apple's bytes through the gfx10 s_endpgm - so
    // the ladder's `relocated` bit and this override can never disagree about which program has a copy.
    // d_pair_note cleared this field before the call, so leaving it alone means "not relocated", not "as before".
    // 0.0.318: AND IT IS NOW A GATE, NOT AN INCIDENT. Aiming SPI_SHADER_PGM_LO/HI_ES at our arena puts two
    // mechanisms on the critical path that have NEVER been shown to work: the mapVA root write (3/3 refused at G3, and
    // structurally so - it fires on the root-page handover while root[0] is written LATER by Apple's SDMA batch), and SQ
    // INSTRUCTION fetch from leaves we own. The second was believed proven by the CP PM4 and GE ring fetches; those are
    // DATA reads gated by READABLE, not EXECUTABLE, so they proved R and never X - and our leaves are MTYPE_GFX12_UC
    // while shader code is normally cached. A frame that binds an unmapped or unfetchable program FAULTS, and a faulted
    // frame is indistinguishable from a neutered one in a thumbnail, so it would not even announce itself.
    // RectPosTexFast_VS no longer needs any of it: 200 B into Apple's own 256 B (the kext printed that allocation in run
    // m4c9), so from 0.0.318 it is substituted IN PLACE and this branch finds nothing. The gate stays OFF by default so
    // that the day a program genuinely does not fit, using the arena is a decision with its own review rather than
    // something that happens because an entry carried a flag. A suppressed placement REFUSES the segment; it never
    // renders from a guess.
    // 0.0.434: under mode T/SHADOW's head-first read, `got` can be far short of kXdIdDwords (512) - as
    // little as 4 on a head-only refusal. This block's own scan for 0xBF810000 (gfx10 s_endpgm) over `got` dwords
    // could therefore miss a marker that a full read would have found, which would matter ONLY if `gXdRelocUse`
    // ever let `out->vs_pgm_va` be written from a truncated scan. It is 0 today (every write below is dead, by
    // construction: `gXdRelocUse` gates the ONLY assignment), and this ties the two facts together permanently.
    static_assert(gXdRelocUse == 0u,
        "the stage-1 relocation block's 0xBF810000 scan runs over a head-first `got`, which can be far shorter "
        "than kXdIdDwords; it must stay counter-only (out->vs_pgm_va never written) while this holds - re-derive "
        "n48_pgm_need's read length, or force a full read for stage 1, before ever setting gXdRelocUse.");
    // 0.0.436: a HIT skips this scan entirely (design "2. M": "a hit skips the relocation block") - gXdPgm holds a
    // PREVIOUS call's bytes on a hit, not this VA's, so scanning it would attribute a stale program's marker to
    // THIS ask's relocAsked/relocPlaced/relocSuppressed counters (the write it could reach, `out->vs_pgm_va`, is
    // dead either way - see the static_assert above - so this guard changes no OUTPUT, only keeps those counters
    // honest).
    if (!memoHit && stage == 1u) {
        uint32_t L = 0, roff = 0;
        for (uint32_t i = 0; i < got; i++) if (gXdPgm[i] == 0xBF810000u) { L = i + 1u; break; }
        gXdRes.relocAsked++;
        if (L && n48_reloc_find(&gReloc, gcap_sc_key(gXdPgm, L), gRingMap.vaBase, &roff)) {
            if (gXdRelocUse) {
                out->vs_pgm_va = n48_reloc_va(gRingMap.vaBase, roff);
                gXdRes.lastRelocVa = out->vs_pgm_va;
                gXdRes.relocPlaced++;
            } else {
                gXdRes.relocSuppressed++;
            }
        }
    }
    if (!memoHit) {
        id = xlat12_shader_id_match(stage, gXdPgm, got);
        if (mode == N48_PGMID_MODE_TM) gfxsrc_pgmid_memo_fill(&gPgmMemo, stage, va, id, fillMarkBefore, &gPgmProfileScratchTM);
    }
    if (id < 0 && stage == 1u && out->vs_pgm_va) {
        // 0.0.313: the bytes at Apple's address are APPLE'S - by design, for ever - so they cannot match a
        // table whose every row is one of ours. The program that will actually run is the one in the arena, and its
        // identity was recorded when it was uploaded. Use that, and count it, so a run says which route answered.
        uint32_t L2 = 0;
        for (uint32_t i = 0; i < got; i++) if (gXdPgm[i] == 0xBF810000u) { L2 = i + 1u; break; }
        const int rid = L2 ? n48_reloc_id(&gReloc, gcap_sc_key(gXdPgm, L2)) : -1;
        if (rid >= 0) { id = rid; gXdRes.relocIdUsed++; }
    }
    gXdRes.lastId = id;
    if (id < 0) {
        // A program with a copy in the arena but NO identity row is a DIFFERENT refusal from an unknown program, and it
        // is the one relocation is expected to hit first. Since it is also DELIBERATE: no row is shipped for the
        // relocated program, because the program still drops Apple's one parameter export, and a row would make the
        // verdict vouch for something that renders wrongly rather than refusing. Counted separately so a run log says
        // "placed but no row, as intended" and not an undifferentiated "unmatched".
        if (stage == 1u && out->vs_pgm_va) gXdRes.relocNoId++;
        gXdRes.unmatched++;
        gfxsrc_note_no_identity(stage, va, gXdPgm, got);          // 0.0.317: witness it, do not merely count it
        return 0;
    }
    // 0.0.317: a row that EXISTS but whose profile call refuses is not "no identity", and until now both
    // incremented `unmatched` - so every "no identity N" ever reported could have been either. Counted apart.
    if (xlat12_ib_profile_stage(id, out, gXdRes.io) != 0u) { gXdRes.unmatched++; gXdRes.profileFail++; return 0; }
    // D4-PRIME-FIXES.md item 3(b)/item 4 — P'S TABLE ROW IS GATED. xlat12_table_abi_is_gated names
    // the ONE kDTableAbi row this build does not serve unconditionally; OFF (switch 43 not ON), a match against it
    // is zeroed back to 0 so P falls through to whatever an unrecognised table program did before this row existed
    // (no table step for it, its T#/S# left as raw gfx10 bytes) - UNTRANSLATED, exactly as today. Every other row
    // (GPUPass, UberCompositeFragment) is untouched: this only ever fires for stage 0 (fragment) identities whose
    // ps_table_abi1 the call above just set, and xlat12_table_abi_is_gated(0) is 0, so a program with no table row
    // at all never reaches the counters below.
    if (out->ps_table_abi1 && xlat12_table_abi_is_gated(out->ps_table_abi1)) {
        gP43.asks++;
        if (!gP43On) { out->ps_table_abi1 = 0u; gP43.gated++; }
        else gP43.admitted++;
    }
    // build 0.0.470 (NO-SAMPLER-CLASS10.md section 3) — SWITCH 51, AFTER 43's block (it reads what 43 left): a row of
    // one of the two new table shapes (xlat12_table_abi_new_shape - no sampler, or a class-10 texture-index table) keeps
    // its ps_table_abi1 only with 51 ON. OFF (the default), it is zeroed exactly as 43 OFF zeroes a gated row, so the
    // program falls back to the no-row path it had before 0.0.470 (untranslated; the descriptor rung below refuses it).
    if (out->ps_table_abi1 && xlat12_table_abi_new_shape(out->ps_table_abi1)) {
        gT51.asks++;
        if (!gT51On) { out->ps_table_abi1 = 0u; gT51.gated++; }
        else gT51.admitted++;
    }
    // 0.0.404 (a item 2,b): THE IN-FORCE FRAGMENT IDENTITY, for the fill-set reservation. `out->ps_id` was just set
    // by xlat12_ib_profile_stage for a fragment program (0.0.398,); this copies the translator's OWN fill test — match
    // by NAME — so a regenerated identity table cannot invalidate it. Guarded by the switch: OFF, one volatile load per
    // fragment program and no comparison. FAIL-CLOSED: an unresolved program leaves ps_id NONE, and NONE is not the fill.
    if (gFs.on && stage == 0u && gfxsrc_id_is_fill((int)out->ps_id)) gXdBuild.fill = 1u;
    // 0.0.420 (STEP10-PLAN P1): THE PLANE-SHAPED IDENTITY for the second window, the same in-force `ps_id` xlat12_ib.c
    // just set. Guarded by the second window's OWN switch: OFF, one volatile load per fragment program and no comparison.
    // FAIL-CLOSED: an unresolved program leaves ps_id NONE, and NONE is not the plane.
    if (gFs.plane_on && stage == 0u && gfxsrc_id_is_plane((int)out->ps_id)) gXdBuild.plane = 1u;
    // build 0.0.550 (switch 107; every mode, log-only here): THIS frame's in-force fragment identity, frame-tagged.
    if (stage == 0u) lr107_note_ps((int)out->ps_id);
    // 0.0.313: THE MATCHED PAIR. `io[0]` is how many parameters THIS image exports, straight from its own
    // identity row; when it is none, every draw it is bound to must be refused unless the fragment stage consumes none
    // (XLAT12_IB_ERR_INTERP). It is derived from the row, never special-cased for one program: a compiled stage that
    // exports nothing is guarded on exactly the same footing as our hand-written one.
    if (stage == 1u) {
        out->vs_drops_params = (gXdRes.io[0] == 0u) ? 1u : 0u;
        if (out->vs_drops_params) gXdRes.dropsParams++;
    }
    //: the `descriptor` rung's evidence - recorded, and it changes NOTHING about this answer (the return value and the
    // profile are exactly what they were). gfxsrc_policy turns the first descriptor-reading program into desc_status.
    // 0.0.444 (D4-PRIME-FIXES.md item 3(b)/4 follow-up) — THE DESCRIPTOR RUNG'S EVIDENCE MUST USE THE
    // GATED `out->ps_table_abi1`, NOT THE UNGATED `xlat12_shader_id_desc_table(id, ...)`, for a FRAGMENT program.
    // (CONFIRMED): with switch 43 OFF (default) `ps_table_abi1` is zeroed just above (line ~18699), so no
    // table step runs for P this frame — but `xlat12_shader_id_desc_table(id, ...)` is a STATIC, id-keyed lookup
    // that answers TRUE regardless of the gate (P's kDTableAbi row exists in the table whether or not switch 43
    // admits it). Asking it here made a P-bearing frame count as "converted... by the policy" (descPortProgs++)
    // even though P's draws stay UNTRANSLATED (gfx10 descriptors on gfx12) — a NEW fail-open with the switch at
    // its default OFF, since the always-on descriptor rung (gfxsrc_policy's desc_status) no longer refused it.
    // The fix reads the SAME field the gate itself just wrote: `out->ps_table_abi1` is 0 exactly when 43 gated
    // this identity's row away (or when it never had one), and non-zero only when 43 is ON and admitted it — so
    // this rung's answer now tracks what ACTUALLY runs this frame, not what the static table merely contains.
    // Stage 1 (vertex) has no `ps_table_abi1` concept (no vertex table rows exist; the comment at line ~18696
    // states this gate "only ever fires for stage 0"), so it keeps asking the table function directly.
    if (xlat12_shader_id_desc_free(id)) {
        gXdRes.descFree++;
    } else if (gXdRes.descPortOn && (xlat12_shader_id_desc_inline(id, nullptr, nullptr) ||
                                     (stage == 0u ? out->ps_table_abi1 != 0u
                                                  : xlat12_shader_id_desc_table(id, nullptr, nullptr, nullptr,
                                                                                nullptr) != 0u))) {
        // M4-DESC-KEXT-PORT (switch on only): this program's records are converted in place (inline) or snapshotted, translated
        // and placed (table) by the policy at every draw that binds it - or its segment refuses IB_ERR_DESC and never reaches
        // this rung - so it is not an untranslated descriptor read. MIRRORED by tools/m4-xlat/replay.c profile().
        gXdRes.descPortProgs++;
    } else {
        gXdRes.descBad++;
        if (!gXdRes.frameDesc)
            gXdRes.frameDesc = 0x10000u | ((xlat12_shader_id_desc_class(id) & 0xFu) << 12) | ((uint32_t)id & 0xFFFu);
    }
    gXdRes.matched++;
    return 1;
}

// ---------------------------------------------------------------------------
// 0.0.351 — THE ATTRIBUTE RING FOR APPLE'S OWN FRAMES.
// ---------------------------------------------------------------------------
//, CONFIRMED from the objects: our translated NGG vertex stages end
//     s_load_b128    s[8:11], s[0:1], 0xa0
//     buffer_store_b128 v[0:3], v2, s[8:11], s0 idxen scope:SCOPE_DEV
// where s[0:1] is the ring-offsets pair the SPI loads out of SPI_SHADER_PGM_LO/HI_GS and +0xa0 is
// XLAT12_RING_PS_ATTR_OFF. `hw_hook_render_xlat` already derives BOTH addresses for our own suite path - the
// `useOwn` branch that logs `renderib: GE ring pages (0.0.255, KEXT-OWNED)` - and publishes them as
// gRenderExtra.ring_va / .gs_sgpr0_va. `gfxsrc_policy` built its xlat12_draw_extra with NEITHER, so every
// Apple frame was translated with ring_va 0, and a vertex stage whose ring base is 0 stores its attributes
// to VA 0.
//
// This routes THE SAME TWO VALUES FROM THE SAME SOURCE into the Apple-frame path. Nothing new is allocated
// and no address is invented: both come from the region `accel ringmap 1` carved and mapped THIS BOOT, at
// gRingMap.vaBase, and the second is that base + XLAT12_GE_RING_DESC_OFF exactly as the suite path forms it.
//
// The verification is the suite path's own, RE-RUN here rather than trusted from a flag: the four dwords of
// the descriptor record are read back out of OUR page through the MM window and compared against
// xlat12_attr_ring_descriptor() over OUR ring VA. So the VA that would go into a register is the VA of a page
// that demonstrably holds the attribute-ring descriptor for it - an identity check on the object, not a bool.
//
// LIVENESS IS OBSERVED AND NOT GATED ON, deliberately. The suite path REFUSES unless root[511] of the armed
// context already holds our PDE, because it is about to write registers that the geometry engine will use.
// This path is DECIDE: it translates into scratch, nothing is written to any IB and nothing executes (COMMIT
// is refused by construction in this build, and the root write is one of its own listed prerequisites). A
// gate here would only turn a legible measurement into an absence, which is's circular-guard mistake.
// The observation is logged either way so no reader can mistake "derived" for "live".
static struct {
    uint64_t ring_va, gs_sgpr0_va;      // what gfxsrc_policy hands the translator; 0 = nothing, and that is the bug
    uint64_t descAt;                    // the VRAM offset the descriptor record was read back from
    uint32_t got4[4], want4[4];
    uint64_t armedRoot, slot, wantPde;  // the liveness OBSERVATION; never a gate on this path
    uint32_t why, opened, live;
    uint64_t segsWithRing, segsWithout; // policy segments actually translated with / without a ring base
} gXdRing {};

static const char *gfxsrc_ring_why(uint32_t w)
{
    switch (w) {
        case 0: return "filled";
        case 1: return "`accel ringmap 1` has reserved nothing this boot (gRingMap.vaBase 0)";
        case 2: return "the region is reserved but NOT built and verified (built/mismatched/probes/probeBad/l1Off/descOk/descBad)";
        case 3: return "the MM window refused the descriptor record";
        case 4: return "the record in OUR OWN page is NOT xlat12_attr_ring_descriptor over OUR ring VA";
        case 5: return "the derived VAs fail the translator's own structural guards (xlat12_ib.c:1105-1109)";
        default: return "?";
    }
}

// Derive and verify the pair. Called at DECIDE arm time, so the read-backs happen on the caller's own thread
// and never inside Apple's submit path. Re-arming (`accel gfxneuter 3` again) re-derives, which is the
// recovery path when `ringmap` was run after the first arm.
static void gfxsrc_ring_open()
{
    gXdRing.ring_va = 0; gXdRing.gs_sgpr0_va = 0; gXdRing.why = 0; gXdRing.opened = 1;
    gXdRing.live = 0; gXdRing.armedRoot = 0; gXdRing.slot = 0; gXdRing.wantPde = 0; gXdRing.descAt = 0;
    for (uint32_t k = 0; k < 4u; k++) { gXdRing.got4[k] = 0; gXdRing.want4[k] = 0; }

    const uint64_t ringVa = gRingMap.vaBase;
    const uint64_t tva    = ringVa + (uint64_t)XLAT12_GE_RING_DESC_OFF;
    if (!ringVa || !gRingMap.base) gXdRing.why = 1;
    else if (!(gRingMap.built && gRingMap.mismatched == 0u && gRingMap.probes != 0u && gRingMap.probeBad == 0u &&
               gRingMap.l1Off != 0ull && gRingMap.descOk != 0u && gRingMap.descBad == 0u)) gXdRing.why = 2;
    if (!gXdRing.why) {
        gXdRing.descAt = gRingMap.base + (uint64_t)XLAT12_GE_RING_DESC_OFF + (uint64_t)XLAT12_RING_PS_ATTR_OFF;
        xlat12_attr_ring_descriptor(ringVa, XLAT12_GE_RING_TOTAL, gXdRing.want4);
        if (!navi48_vram_read_mm(gXdRing.descAt, gXdRing.got4, 4)) gXdRing.why = 3;
        else for (uint32_t k = 0; k < 4u; k++) if (gXdRing.got4[k] != gXdRing.want4[k]) { gXdRing.why = 4; break; }
    }
    if (!gXdRing.why &&
        ((ringVa & (XLAT12_GE_RING_ALIGN - 1u)) || ringVa > (1ull << 48) - (uint64_t)XLAT12_GE_RING_TOTAL ||
         (tva & 0xFFFull) || tva >= (1ull << 48)))
        gXdRing.why = 5;
    if (!gXdRing.why) { gXdRing.ring_va = ringVa; gXdRing.gs_sgpr0_va = tva; }

    // The liveness observation, read from the SAME place the suite path's guard reads it.
    VmCtxObs *armed = nullptr;
    for (unsigned i = 0; i < kVmCtxSlots; i++) {
        VmCtxObs &c = gVmCtx[i];
        if (c.state == 1 && c.wrote && !c.withdrawn && c.rootPageAtWrite) { armed = &c; break; }
    }
    gXdRing.armedRoot = armed ? armed->rootPageAtWrite : 0ull;
    gXdRing.wantPde   = gRingMap.l1Off ? rootwrite_root_pde(gRingMap.l1Off) : 0ull;
    uint64_t fbS = 0, vrS = 0;
    if (gXdRing.armedRoot && navi48_vram_aperture(fbS, vrS)) {
        bool offOk = false;
        const uint64_t ro = vmib_to_vram_off(gXdRing.armedRoot, fbS, vrS, offOk);
        uint32_t d[2] = { 0, 0 };
        if (offOk && navi48_vram_read_mm(ro + (uint64_t)kRingRootSlot * 8u, d, 2))
            gXdRing.slot = ((uint64_t)d[1] << 32) | d[0];
    }
    gXdRing.live = (gXdRing.wantPde && gXdRing.slot == gXdRing.wantPde) ? 1u : 0u;

    HWLOG("gfx-ring: Apple-frame attribute ring is %s - %s. ring_va %#llx, ring-offsets table VA %#llx "
          "(vram+%#llx); the record at +%#x reads %08x %08x %08x %08x, want %08x %08x %08x %08x "
          "(xlat12_attr_ring_descriptor over OUR ring VA) -> %s. SOURCE: the region `accel ringmap 1` carved "
          "this boot (base vram+%#llx, L1 block vram+%#llx) - the same two values hw_hook_render_xlat's "
          "own-mapping branch publishes as gRenderExtra.ring_va/.gs_sgpr0_va. Nothing is allocated here and "
          "no address is computed that the suite path does not compute the same way.",
          gXdRing.ring_va ? "FILLED" : "ZERO", gfxsrc_ring_why(gXdRing.why),
          (unsigned long long)gXdRing.ring_va, (unsigned long long)gXdRing.gs_sgpr0_va,
          (unsigned long long)gXdRing.descAt, XLAT12_RING_PS_ATTR_OFF,
          gXdRing.got4[0], gXdRing.got4[1], gXdRing.got4[2], gXdRing.got4[3],
          gXdRing.want4[0], gXdRing.want4[1], gXdRing.want4[2], gXdRing.want4[3],
          gXdRing.why == 0u ? "MATCH" : (gXdRing.why == 4u ? "MISMATCH" : "not compared"),
          (unsigned long long)gRingMap.base, (unsigned long long)gRingMap.l1Off);
    HWLOG("gfx-ring: liveness OBSERVATION (read-only, NOT a gate on this path - DECIDE translates into scratch, "
          "writes no IB and executes nothing; COMMIT is refused by construction and the root write is one of "
          "its own prerequisites): armed root %#llx (%s), root[%u] there %#018llx, our PDE would be %#018llx "
          "-> %s. A frame translated while this reads NOT LIVE carries a correct ring ADDRESS that the GPU "
          "could not yet resolve; that is a COMMIT prerequisite, not a defect in the address.",
          (unsigned long long)gXdRing.armedRoot,
          gXdRing.armedRoot ? "recorded at arm time" : "NO CONTEXT IS ARMED - the mapVA hook never armed one",
          kRingRootSlot, (unsigned long long)gXdRing.slot, (unsigned long long)gXdRing.wantPde,
          gXdRing.live ? "LIVE" : "not live");
}

// Run the policy over one frame's segments. `n` dwords of the IB are already in gXdIb.
//
// 0.0.352 — X1. THE OUTPUT IS NO LONGER THROWN AWAY. Every segment's translation is written at that segment's own
// offset in `gXdNew`, which starts as a byte copy of Apple's IB, so when the whole frame translates `gXdNew[0..n)` IS the
// rewritten IB — same length, the draw at the same dword index, the two-dword segment heads and any uncovered dword Apple's own
// bytes. NOTHING is written to the client here: this only assembles a candidate in our own memory. `gXdBuild` records what was
// assembled, in the shape n48_cm_gate reads, so the coverage rule is checked by the host-tested header and not by this file.
// When `gXdNew` is unavailable the translation goes to the old scratch and `gXdBuild.ok` stays 0 — the verdict is unchanged
// either way, which is what keeps the DECIDE measurement identical to 0.0.351's.
// ---------------------------------------------------------------------------
// M4-DESC-KEXT-PORT (notes/M4-DESC-KEXT-PORT.md) - THE TABLE / INLINE DESCRIPTOR PATH, BEHIND gXdDescPort (OFF BY DEFAULT).
// ---------------------------------------------------------------------------
// notes/M4-DESC-TABLE-IMPL.md built it offline: xlat12's XLAT12_EXTRA_TABLE_DESC snapshots the class-19 records a compositor
// program reads, translates them and places them in the segment's own pad; XLAT12_EXTRA_INLINE_DESC converts the setup passes'
// inline records in place. Both need two callbacks the kext never supplied, so on the kext path the table programs refused:
//   desc_read      gfxc_read over the FRAME'S OWN GfxcVm - the reader, root and guards this path already uses for the IB and the
//                  programs ('s RAM-range guard on host pages, the VRAM aperture bound, a stop at the first unresolvable
//                  page) - wrapped by gfx_desc_port.h n48_dp_read, which adds only refusals (a short read is a failed read).
//   desc_tiled_ok  the producer ledger, gfx_desc_port.h n48_dl: fed ONLY by a frame whose COMMIT gate answered N48_CM_OK, keyed
//                  by the VM context's creation sequence number, emptied for a context at its unmapVA, and cleared whole by any
//                  untranslated pass (gXdDpEpoch) or arm change. At DECIDE the gate never answers OK, so it stays EMPTY and
//                  every tiled T# refuses PROVENANCE: by design, since a neutered producer wrote nothing.
// With the switch on the policy also passes XLAT12_EXTRA_DESC_INV: the first placement of a segment starts with the gfx12 cache
// invalidate (gfx_v12_0.c's per-job ACQUIRE_MEM, xlat12_ib.h), so no line cached from an earlier IB at the same address serves
// old records. Whether that is sufficient is a hardware question. The replay's --kext-desc mirrors this block line for line.
struct GfxDescCtx { const GfxcVm *vm; uint64_t ctx; };
static n48_dl gXdLed {};   // under gXdLock
// build 0.0.448 item 3 (an internal design note Q4 step 2), switch 45, DEFAULT OFF —
// FRAME-LOCAL PROVENANCE. A SECOND, throwaway n48_dl instance: cleared UNCONDITIONALLY at the top of every
// gfxsrc_policy PASS (gfxsrc_policy's own per-pass-clear block, beside n48_pm_clear/navi48_cg_seg_begin), fed
// INCREMENTALLY inside the per-segment loop right after each segment's OWN successful translate (never waiting
// for the frame's commit gate, unlike gXdLed) through the SAME n48_dl_from_output CB0 walker gXdLed's feed uses
// (never a second one - it is called again here, on a different n48_dl*, with no pgmap: this ledger never uses
// the physical-page key, so `n48_dl_tiled_ok` - not `_pg` - is the right ask), and consulted by
// gfxsrc_desc_tiled_ok AFTER gXdLed and resprov, never before. CONFIRMED (gfx_commit.h's n48_cm_gate, the `for`
// loop over `c->seg`: `if (s->status) { ...; return N48_CM_SEG_REFUSED; }`) that under MIB (and unconditionally -
// this loop is not gated on the MIB switch) ANY refused segment refuses the gate for the WHOLE frame, so a
// frame-local vouch from an EARLIER segment of this SAME frame is never asked to stand for a frame that ends up
// only PARTLY committed: either every segment translates (this frame can commit, and the SAME facts the
// frame-local list vouched for become the REAL ledger's entries at the eventual n48_dl_feed) or one refuses (the
// whole frame refuses, gate REFUSED, and nothing this pass fed ever reaches gXdLed - the frame-local list is
// thrown away at the very next pass's clear, having influenced nothing outside its own frame). Because the feed
// happens PER SEGMENT, IN SUBMISSION ORDER, a segment's own translate can only ever see entries fed by EARLIER
// segments of the SAME pass - never its own output (fed only after it returns) and never a LATER segment's: the
// ordering the design asks for ("consumer before producer" must fail) falls out of the loop's own sequencing,
// with no index to compare. A translated segment's non-zero CB1-CB7 base clears the WHOLE frame-local list for
// free (n48_dl_from_output's own existing rule, reused verbatim - not reimplemented for this second instance).
static n48_dl gXdFrameLocal {};   // under gXdLock, exactly like gXdLed
static volatile uint32_t gXdFrameLocalOn { 0u };
static struct { uint64_t segsOn, vouched; } gXdFrameLocalS {};
// 0.0.444 (an internal review note (B) item 9a) — hook_gfxCommitIB's three un-feed sites QUEUE here (no lock: one writer
// thread, Apple's submit thread); gfxsrc_decide_frame DRAINS it under gXdLock at the next judged frame's top.
static n48_dl_unfeed_q gXdLedUnfeedQ {};
static struct {
    uint64_t reads, readFail, segsTable, tableDraws, inv, refusedDesc, provenance, noCtx, fedFrames, added, unmapLocked, unmapBusy;
    uint64_t provLines;      /*: PROVENANCE refusal lines logged (capped at kXdProvLines) */
} gXdDp {};
//: hp7 refused PROVENANCE 69 times in one run; 256 lines cover that with room for a busier boot and stay well inside the log.
static constexpr uint64_t kXdProvLines = 256ull;

// 0.0.381 — THE ONE DETECTOR THAT COULD CONFIRM THE RUNNING BUDGET'S HAZARD, AND IT COSTS NO HARDWARE WRITE.
//
// THE PROBLEM IT ADDRESSES. Nothing this project has can tell us whether a forgiven drop corrupted a consumer: the stale
// surface is MAPPED and only its CONTENTS are wrong, so there is no fault, the frame draws, the fence retires and no
// counter moves. `dpg_probe_watch` proves presence, `fence828` proves execution, `gpuRestart` is camouflaged by `wskill`.
//
// WHAT IT DOES. Two instruments that already exist are intersected, by PHYSICAL PAGE:
//   - the X9 witness table (gXdDep) holds the colour targets of the frames we DROPPED, keyed by physical page, and
//     gfx_dep.h says in terms that it exists so a later narrowing "can be MEASURED rather than argued";
//   - the descriptor port already refuses, on the COMMITTED frame, with `PROVENANCE REFUSED: surface VA ...` - a surface
//     the committing frame is READING whose producer we have no record of.
// If that surface's page is one the witness table holds, the committed frame is sampling a surface a dropped frame
// should have written, and the running budget forgave that drop. THAT IS A CONFIRMED STATEMENT OF THE HAZARD, caught in
// the act. AN EMPTY INTERSECTION PROVES NOTHING: we still cannot enumerate what a frame reads, the witness holds colour
// targets only (at most 16 distinct pages), and a dropped compute clear writes nothing the witness can see.
//
// WHY IT IS INERT. It runs only while gRbLatch.granted is 1 - i.e. only on a boot where the running budget actually
// forgave something - so on every default boot the whole block is one `if` that is false. It is a LOG LINE, never a
// gate: nothing it finds changes a verdict, a counter the rules read, or a decision. The only work it does is one
// gfxc_page walk, the same read-only three-level walk this frame has already performed for each of its colour targets,
// bounded by kXdProvLines and by kXdRbDetLines.
static struct { uint64_t asked, noPage, hits, lines; } gXdRbDet {};
static constexpr uint64_t kXdRbDetLines = 32ull;
// Defined just below the X9 witness it reads (gXdDep), which this file declares after gfxsrc_policy; this is the same
// shape gfxc_page itself uses further up.
static void xd_rb_detect(const GfxcVm &vm, uint64_t provVa, uint64_t frame, uint32_t seg);

// 0.0.430 — THE SINGLE-IB POLICY PHASES, accumulated read-only. Declared HERE, above gfxsrc_desc_read,
// because the descriptor reader folds its own time into `desc_ns`; the report and the note helper live in gfx_mib.h so a
// host test bounds the line. `gPolDescTarget` is non-null only while a policy pass this instrument times is between its
// entry and its exit, so the hot descriptor callback pays two uptime reads only inside the pass whose phases the
// instrument is about.
static n48_mib_pol gMibPol {};
// 0.0.434 (an internal design note Part 1): the SAME shape, fed by nib >= 2 passes instead of
// nib == 1 (gfxsrc_policy picks which one `gPolDescTarget` points at, per pass). Declared here, beside `gMibPol`,
// so both are in scope wherever either is; the report line lives beside gMibPol's own, further down this file.
static n48_mib_pol gMibPol2 {};
// 0.0.434: was a plain on/off flag through 0.0.433 (single-IB only); now a POINTER at whichever accumulator this
// pass feeds (nullptr = no pass being timed), so the SAME descriptor-read timing code serves both populations.
static n48_mib_pol *gPolDescTarget { nullptr };
static inline uint64_t n48_pol_ns(uint64_t t0, uint64_t t1)
{
    uint64_t ns = 0ull;
    if (t1 >= t0) absolutetime_to_nanoseconds(t1 - t0, &ns);
    return ns;
}

// gfxc_read, adapted to gfx_desc_port.h's reader type. NOTHING ELSE: the guards are gfxc_read's own.
// 0.0.435: routed through gfxc_read_rs so the copy-overlap reader check sees every VRAM page a
// descriptor read touches - one of the two callbacks the design names.
static uint32_t gfxsrc_desc_gfxc(const void *vm, uint64_t va, uint32_t *dst, uint32_t n) {
    return gfxc_read_rs(*static_cast<const GfxcVm *>(vm), va, dst, n, nullptr, navi48_cg_active_recorder());
}
static int gfxsrc_desc_read(void *ctx, uint64_t va, uint32_t ndw, uint32_t *out) {
    Pf540Scope pfs(N48_PF_T_CB_DESC, N48_MMT_J_DESC);   // build 0.0.540 (switch 96, T4): one clock pair; OFF one load (+ the JUDGE sub-tag DESC)
    const GfxDescCtx *c = static_cast<const GfxDescCtx *>(ctx);
    gXdDp.reads++;
    // 0.0.430: the descriptor read's share of the timed policy pass. READ-ONLY: two uptime reads
    // around the same n48_dp_read. With gPolDescTarget null (every untimed pass, every other caller) this is two loads.
    uint64_t dt0 = 0ull, dt1 = 0ull;
    if (gPolDescTarget) clock_get_uptime(&dt0);
    const int ok = (c && c->vm) ? n48_dp_read(&gfxsrc_desc_gfxc, c->vm, va, ndw, out) : 0;
    if (gPolDescTarget) { clock_get_uptime(&dt1); gPolDescTarget->desc_ns += n48_pol_ns(dt0, dt1); }
    if (!ok) gXdDp.readFail++;
    return ok;
}
//: the residency-provenance table (ws_resprov.h), under gXdLock like the ledger, and the walk that re-proves an entry
// at every answer: the VA, through the ASKING frame's own VM, must land on exactly the VRAM our verified copy wrote.
static n48_rp gXdRp {};
static struct { uint64_t notes, off, busy, notBound, recorded; } gXdRpC {};
// build 0.0.552 ( PLAN (3); gfx_bb552.h): SWITCH 109's mode, read at both record sites below (under gXdLock), and
// its FULL-refusal line cap per arm scope. gRp109Mode is written ONLY by `gfxneuter 109`, which is refused while any arm stands.
static volatile uint32_t gRp109Mode { N48_BB_OFF };
static uint64_t gRp109LineArm { 0ull };
static uint32_t gRp109Lines { 0u };
static inline uint32_t rp109_mode() { return __atomic_load_n(&gRp109Mode, __ATOMIC_RELAXED); }
// One line per FULL refusal, every mode (log only), capped per arm scope. Under gXdLock (both record sites hold it). Noinline:
// the record sites' frames do not carry the census.
static __attribute__((noinline)) void rp109_full_line(const n48_rp_copy *c)
{
    if (!c) return;
    if (gRp109LineArm != gXdShot.armed_at_us) { gRp109LineArm = gXdShot.armed_at_us; gRp109Lines = 0u; }
    if (gRp109Lines >= N48_RP109_FULL_LINES) return;
    gRp109Lines++;
    const uint32_t ep = gXdDpEpoch, mode = rp109_mode();
    uint32_t es = 0u, as = 0u, oc = 0u;
    n48_rp_census(&gXdRp, ep, gXdArm, c->ctx, &es, &as, &oc);
    HWLOG(N48_RP109_FULL_FMT, (unsigned long long)c->va, (unsigned long long)c->bytes, c->mode, (unsigned long long)c->ctx,
          gXdRp.n, mode == N48_BB_ON ? N48_RP_CAP_ON : N48_RP_CAP_OFF, ep, gXdArm, es, as, oc, n48_bb_mode_name(mode),
          (unsigned long long)gXdRp.refused[N48_RP_REC_FULL], gRp109Lines, N48_RP109_FULL_LINES);
}
//: the pending queue for copies that find gXdLock busy (ws_resprov.h n48_rp_pq).: and the CLEAR LOG that scopes the
// race check per context and VA range - hp7 refused 391 of 424 queued copies against a single table-wide counter that
// `unmaps 1061, rebinds 829` moved constantly. Every unmap publishes its own (context, va, size); every WindowServer drop
// publishes a whole-table event. A queued copy is refused only if an event since it was copied could cover ITS VA.
static n48_rp_pq gXdRpQ {};
static n48_rp_clog gXdRpClr {};
//: the per-copy log cap. hp7 held it at 64 lines, which covered copies #459-#522 and hid #594 - F3's own copy - so its
// shape verdict had to be INFERRED from the code ( marked it SUSPECTED). 1024 covers the whole early window in order.
static constexpr uint32_t kXdRpLines = 1024u;
static uint32_t gXdRpQLines { 0u };
static int gfxsrc_rp_walk(const void *vm, uint64_t va, uint64_t *vram) {
    const GfxcVm *v = static_cast<const GfxcVm *>(vm);
    uint64_t page = 0; bool sys = false, ok = false;
    if (!v || !gfxc_page(*v, va & ~0xfffull, page, sys) || sys) return 0;
    const uint64_t off = vmib_to_vram_off(page, v->fbStart, v->vramSize, ok);
    if (!ok) return 0;
    *vram = off;
    return 1;
}
// build 0.0.486 (switch 59): the ask, with or without the T#. `t10` nullptr is the ask every build before this one made
// (the four-argument overload below - xlat12_draw_extra.desc_tiled_ok - passes nullptr and reaches exactly the calls it always
// did, in the same order). With `t10` (only through gfxsrc_desc_tiled_okt, wired only while switch 59 is on), the residency
// step is n48_rp_ok_t: a backing-sourced entry answers only a T# that matches it, and *clamp says OUR placed copy must be
// clamped to mip 0. The ledger and the frame-local list answer before / after it exactly as before, and never yield a clamp.
// =============================================================================================================================
// build 0.0.544 ( ranked item (1); gfx_stale103.h) — SWITCH 103, THE STALE-INPUT GATE. `103 | M << 8`: M 1 ON (= 359),
// M 2 OFF (= 615, the default and the boot value), M 3 SHADOW (= 871); M 4 / M 5 the committed-draw boxes, M 6 the re-opened log window
// (gfx_stale103.h). OFF: every provenance yes is returned exactly as before (one load, no walk, no table, no counter). ON / SHADOW: each
// yes from the ledger, resprov or the frame-local list is judged against a per-PHYSICAL-page table of the arm's judged frames' colour
// targets (committed = EXEC, refused = NOT_EXEC); ON turns a STALE yes into a no (st103_yes, the ONLY caller of the decision), SHADOW
// counts and logs it. It writes gSt103* and the log; no register, no page table, nothing of Apple's.
static volatile uint32_t gSt103Mode { N48_ST_M_OFF };   // the verb is its only writer; OFF at boot
static n48_st_tab gSt103Tab {};                          // under gXdLock (fed at the gate, read by the asks); static, not stack
static n48_st_ctr gSt103C {};                            // under gXdLock
static n48_gcap_cbt gSt103Cbt {};                        // the frame's per-draw CB targets for the feed (352 B, static); under gXdLock
static struct { uint64_t frame, ps, va; uint32_t at_i; } gSt103Note {};   // the T# the observer saw last (for the line); under gXdLock
// build 0.0.545 ( MUST-FIX 1-3): the SIMULATED-ON table (what ON would have recorded; fed and asked only in SHADOW),
// its counters, this frame's colour-target set (filled before the policy pass asks) and the per-frame accounting. All static, all
// under gXdLock, all arm-scoped with the real table (st103_arm_scope).
static n48_st_tab gSt103Sim {};
static n48_st_ctr gSt103SimC {};
static n48_st_fset gSt103Fs {};
static n48_st_fr_ctr gSt103Fc {};
static uint32_t gSt103CbtShort { 0u };   // this frame: a per-draw walk that stopped before its IB's end (st103_frame_top clears it)
// build 0.0.546: this frame: an IB the IB loop skipped (its `continue`) or never read (declared past the cap);
// st103_frame_top clears it, st103_frame_targets reads it (the set is then incomplete). Under gXdLock.
static uint32_t gSt103IbSkip { 0u };
// build 0.0.545: the page the ORIGINAL ask walked (switch 18's key walk, the same gfxc_page over the same
// c->vm), so the gate reuses it instead of walking again. The wrappers clear `ok` before calling the original; the original sets it
// only where it walked. Under gXdLock (every ask runs under it).
static struct { uint64_t va, page; uint32_t sys, ok; } gXdAskPg {};
static void st103_cb0(uint32_t *seen, uint64_t *va);    // the draw's own CB0 as xlat12 keeps it (gP87Ts); defined beside it, below
static inline uint32_t st103_mode() { return __atomic_load_n(&gSt103Mode, __ATOMIC_RELAXED); }
// 1 when the frame-local list (switch 45) holds (ctx, va, mode): an EARLIER segment of THIS frame wrote the surface. Read-only.
static uint32_t st103_fl_has(uint64_t ctx, uint64_t va, uint32_t mode) {
    for (uint32_t k = 0; k < gXdFrameLocal.n && k < N48_DL_MAX; k++)
        if (gXdFrameLocal.e[k].ctx == ctx && gXdFrameLocal.e[k].va == va && gXdFrameLocal.e[k].mode == mode) return 1u;
    return 0u;
}
// Called ONLY after a source answered yes (ON or SHADOW). 1 = the yes stands; 0 = ON and STALE (n48_st_keep).
// build 0.0.545: no walk when no table of this arm can answer (not armed); the original's walk reused when it made one; the
// key holds isSys; the frame's complete colour-target set and the P policy (n48_st_classify); in SHADOW the same ask is also
// classified against the SIMULATED-ON table, whose answer only feeds the frame's simStale flag and the counters.
static __attribute__((noinline)) uint32_t st103_after_yes(const GfxDescCtx *c, uint64_t va, uint32_t tmode, uint64_t knownPage,
                                                          uint32_t proof, uint32_t mode) {
    if (!c || !c->vm) return 1u;
    const uint64_t arm = gXdShot.armed_at_us;
    const uint32_t sim = mode == N48_ST_M_SHADOW ? 1u : 0u;
    if (!arm || (gSt103Tab.arm != arm && !(sim && gSt103Sim.arm == arm))) { gSt103C.unarmed++; return 1u; }   // no row can answer
    n48_st_q q {};
    q.arm = arm; q.frame = gXdC.judged + 1u; q.va = va; q.proof = proof;
    uint64_t page = knownPage; bool sys = false;
    if (!page && gXdAskPg.ok && gXdAskPg.va == va) { page = gXdAskPg.page; sys = gXdAskPg.sys != 0u; gSt103C.pgReused++; }
    else if (!page && !gfxc_page(*c->vm, va & ~0xfffull, page, sys)) page = 0ull;
    q.page = page; q.sys = sys ? 1u : 0u;
    n48_st_fset &fs = gSt103Fs;
    if (fs.frame == q.frame) { q.is_p = fs.is_p; q.fcb_ok = fs.ok; q.fcb = fs.key; q.fcb_n = fs.n; }
    const n48_st_row *row = nullptr, *srow = nullptr;
    uint32_t v = n48_st_classify(&gSt103Tab, &q, &row);
    uint32_t vs = sim ? n48_st_classify(&gSt103Sim, &q, &srow) : v;
    uint64_t cbVa = 0ull; uint32_t seen = 0u;
    if (v == N48_ST_V_STALE || vs == N48_ST_V_STALE) {   // only now: the draw's own CB0 page and the same-frame list (the two exemptions)
        st103_cb0(&seen, &cbVa);
        q.cb_known = cbVa ? 1u : 0u;
        if (q.cb_known) {
            uint64_t cp = 0ull; bool cs = false;
            if (cbVa == va) { cp = page; cs = sys; }
            else if (!gfxc_page(*c->vm, cbVa & ~0xfffull, cp, cs)) cp = 0ull;
            q.cb_page = cp; q.cb_sys = cs ? 1u : 0u;
        }
        q.same_frame = gXdFrameLocalOn ? st103_fl_has(c->ctx, va, tmode) : 0u;
        v = n48_st_classify(&gSt103Tab, &q, &row);
        vs = sim ? n48_st_classify(&gSt103Sim, &q, &srow) : v;
    }
    n48_st_count(&gSt103C, mode, v, proof, q.cb_known);
    if (sim) n48_st_count(&gSt103SimC, mode, vs, proof, q.cb_known);
    if (fs.frame == q.frame) {
        if (v == N48_ST_V_STALE) fs.stale = 1u;
        if (vs == N48_ST_V_STALE) fs.simStale = 1u;   // ON: the real answer (vs == v); SHADOW: the simulated one
        if (q.is_p && page) {   // a LAYER: a page a P frame reads (for the recovery statistics)
            n48_st_role(&gSt103Tab, arm, n48_st_key(page, q.sys), N48_ST_ROLE_LAYER);
            if (sim) n48_st_role(&gSt103Sim, arm, n48_st_key(page, q.sys), N48_ST_ROLE_LAYER);
        }
    }
    const uint32_t simOnly = (v != N48_ST_V_STALE && vs == N48_ST_V_STALE && srow) ? 1u : 0u;
    const n48_st_row *lr = simOnly ? srow : row;
    const uint32_t lv = simOnly ? vs : v;
    if (lr && n48_st_line_take(&gSt103C, lv)) {
        const uint32_t mine = (gSt103Note.frame == q.frame && gSt103Note.va == va) ? 1u : 0u;
        const uint32_t ix = mine ? n48_p87_id(gSt103Note.ps) : N48_P87_IDS;
        HWLOG(N48_ST_LINE_FMT, lv == N48_ST_V_STALE ? (simOnly ? "SIMULATED-ON would-refuse"
                                                              : (mode == N48_ST_M_ON ? "ON REFUSED" : "SHADOW would-refuse"))
                                                   : n48_st_verdict_name(lv),
              (unsigned long long)q.frame, mine ? (gSt103Note.at_i & 0xFFFFFFu) : 0u,
              (unsigned long long)(mine ? gSt103Note.ps : 0ull), ix < N48_P87_IDS ? kN48P87Ids[ix].name : "-",
              (unsigned long long)va, (unsigned long long)page, n48_st_proof_name(proof), (unsigned long long)lr->seq,
              (unsigned long long)lr->exec_seq, (unsigned long long)lr->va, (unsigned long long)cbVa,
              q.cb_known ? "" : " unknown", (unsigned long long)q.cb_page,
              lv == N48_ST_V_STALE ? gSt103C.lines : gSt103C.exLines, lv == N48_ST_V_STALE ? N48_ST_LINES : N48_ST_EX_LINES);
    }
    return n48_st_keep(mode, v);
}
static void gfxsrc_defer_ask_failed(uint64_t va);   // build 0.0.511 (switch 70): defined beside gUnitDefer, below
static int gfxsrc_desc_tiled_ok(void *ctx, uint64_t va, uint32_t mode, uint32_t elemBytes, const uint32_t *t10, uint32_t *clamp) {
    Pf540Scope pfs(N48_PF_T_CB_TILED, N48_MMT_J_ASK);   // build 0.0.540 (switch 96, T4): one clock pair; OFF one load (+ ASK); _ok and _okt both land here
    Wc98AskScope wcs;   // build 0.0.541 (switch 98): this ask's walk-cache scope (the key walk and resprov's proof loop); OFF one load
    const GfxDescCtx *c = static_cast<const GfxDescCtx *>(ctx);
    if (clamp) *clamp = 0u;
    if (!c) { gfxsrc_defer_ask_failed(va); return 0; }
    // 0.0.380 — THE PHYSICAL-PAGE KEY AT THE ASK (`gfxneuter 18 | 1 << 8`). CONFIRMED that Apple's own
    // allocator re-maps a VA mid-run, so (ctx, VA, mode) can answer yes for an allocation our producer never wrote. The page
    // comes from THE ASKING FRAME'S OWN VM - c->vm, the same root the reader and gfxsrc_rp_walk already use - and nothing new
    // is plumbed. With the switch OFF this whole block is skipped: no walk is paid and the answer is exactly the old one.
    uint64_t askPage = 0;
    if (gXdDlPgKey && c->vm) {
        bool askSys = false;
        if (!gfxc_page(*c->vm, va & ~0xfffull, askPage, askSys)) askPage = 0;   // unresolvable = no key = no proof
        gXdAskPg.va = va; gXdAskPg.page = askPage; gXdAskPg.sys = askSys ? 1u : 0u; gXdAskPg.ok = 1u;   // build 0.0.545: reused by 103
    }
    if (n48_dl_tiled_ok_pg(&gXdLed, c->ctx, va, mode, askPage, gXdDlPgKey)) return 1;
    // build 0.0.450 item 3, switch 47 (DEFAULT OFF): the DECIDE -> COMMIT carry (ws_resprov.h n48_rp_ok_carry).
    // OFF, this is exactly the n48_rp_ok call 0.0.449 made - byte-identical, same arguments, same order. ON, an entry
    // recorded while the arm level was DECIDE may also answer at COMMIT, but ONLY if the epoch is unchanged and the
    // entry was not superseded (n48_rp_ok_carry's own table lookup already enforces "not superseded" - a dropped
    // entry is simply not found, same as n48_rp_ok).
    if (gXdResProv) {
        // build 0.0.451 item 2 (S4): `elemBytes` (this T#'s own, from its gfx10 format) is now REQUIRED by
        // both n48_rp_ok and n48_rp_ok_carry, unconditionally - not gated by switch 46/47, exactly like the S3
        // page-out fix: the pitch-only shape check can admit two different real bpps at the same (mode, VA), so
        // this check is always active whenever resprov (switch 11) is on at all.
        if (t10) {
            uint32_t cl = 0u;
            if (n48_rp_ok_t(&gXdRp, c->ctx, va, mode, elemBytes, gXdArm, gXdDpEpoch, &gfxsrc_rp_walk, c->vm,
                            gXdRpOkCarryOn ? 1u : 0u, N48_SD_ARM_DECIDE, N48_SD_ARM_COMMIT, t10, &cl)) {
                if (clamp) *clamp = cl;
                return 1;
            }
        } else if (gXdRpOkCarryOn) {
            if (n48_rp_ok_carry(&gXdRp, c->ctx, va, mode, elemBytes, gXdArm, gXdDpEpoch, &gfxsrc_rp_walk, c->vm, 1u,
                                N48_SD_ARM_DECIDE, N48_SD_ARM_COMMIT)) return 1;
        } else if (n48_rp_ok(&gXdRp, c->ctx, va, mode, elemBytes, gXdArm, gXdDpEpoch, &gfxsrc_rp_walk, c->vm)) return 1;
    }
    // build 0.0.448 item 3 (switch 45): AFTER the ledger and resprov, never before - a surface a REAL
    // committed frame or a proven residency copy already vouches for is answered by those, unchanged; this is
    // consulted only when both have already said no. OFF (the default and the boot value), gXdFrameLocal is
    // never fed (the per-segment feed above is gated on the same switch) and stays permanently empty, so this
    // is one volatile load and an `l->asked++` that never proves anything - byte-identical to before this
    // build task in every other respect.
    if (gXdFrameLocalOn && n48_dl_tiled_ok(&gXdFrameLocal, c->ctx, va, mode)) return 1;
    gfxsrc_defer_ask_failed(va);   // build 0.0.511 (switch 70): every source said no - the attempt's failed ask
    return 0;
}
// build 0.0.488 (an internal design note Q2 option (A) and Q4), switch 60, DEFAULT OFF AND OFF AT BOOT — THE DCC T#
// STRIP. ON, the descriptor path (10) also passes XLAT12_EXTRA_DCC_STRIP: a table T# with DCC metadata, of the design's
// accept shape, is translated by meaning (xlat12_ib.h) instead of refused 0x106, and is then admitted ONLY through
// ex->desc_dcc_ok = gfxsrc_desc_dcc_ok below: the producer ledger or (switch 45) the frame-local list, through
// gfx_desc_port.h n48_dl_dcc_ok - NEVER the residency-provenance table (a copy of Apple's bytes would be Apple's gfx10 DCC
// encoding). It writes no register, no page table and nothing of Apple's; the only change is which records the table step
// translates, and every one it admits names a surface our own translated colour target wrote.
static volatile uint32_t gDccStripOn { 0u };
static struct { uint64_t segsOn, stripped, unproven, refused, asks, provenLed, provenFl; } gDccStripS {};
static int gfxsrc_desc_dcc_ok(void *ctx, uint64_t va, uint32_t mode, uint32_t elemBytes) {
    Pf540Scope pfs(N48_PF_T_CB_DCC, N48_MMT_J_ASK);   // build 0.0.540 (switch 96, T4): one clock pair; OFF one load (+ the JUDGE sub-tag ASK)
    (void)elemBytes;   // the ledger and the frame-local list key on (ctx, VA, mode); elemBytes is resprov's, never asked here
    const GfxDescCtx *c = static_cast<const GfxDescCtx *>(ctx);
    if (!c) { gfxsrc_defer_ask_failed(va); return 0; }
    gDccStripS.asks++;
    // The SAME physical-page key gfxsrc_desc_tiled_ok computes (switch 18), from the asking frame's own VM; with the switch
    // OFF no walk is paid.
    uint64_t dccPage = 0;
    if (c->vm && gXdDlPgKey) {
        bool dccSys = false;
        if (!gfxc_page(*c->vm, va & ~0xfffull, dccPage, dccSys)) dccPage = 0;   // unresolvable = no key = no proof
        gXdAskPg.va = va; gXdAskPg.page = dccPage; gXdAskPg.sys = dccSys ? 1u : 0u; gXdAskPg.ok = 1u;   // build 0.0.545: reused by 103
    }
    const uint32_t via = n48_dl_dcc_ok(&gXdLed, &gXdFrameLocal, gXdFrameLocalOn, c->ctx, va, mode, dccPage, gXdDlPgKey);
    if (via == N48_DL_DCC_LEDGER) gDccStripS.provenLed++;
    else if (via == N48_DL_DCC_FRAMELOCAL) gDccStripS.provenFl++;
    else gfxsrc_defer_ask_failed(va);   // build 0.0.511 (switch 70): the attempt's failed ask
    return via != N48_DL_DCC_NONE ? 1 : 0;
}
static int gfxsrc_desc_tiled_ok(void *ctx, uint64_t va, uint32_t mode, uint32_t elemBytes) {
    return gfxsrc_desc_tiled_ok(ctx, va, mode, elemBytes, nullptr, nullptr);
}
// build 0.0.486 (switch 59): xlat12_draw_extra.desc_tiled_okt. `t10` is the raw gfx10 record the translator is placing
// (read-only); a yes with *clamp 1 makes the translator clamp MAX_MIP / LAST_LEVEL in ITS OWN translated copy, before the
// switch-48 shadow compare (xlat12_ib.c). Counted here (under gXdLock, like every ask).
static int gfxsrc_desc_tiled_okt(void *ctx, uint64_t va, uint32_t mode, uint32_t elemBytes, const uint32_t *t10, uint32_t *clamp) {
    uint32_t cl = 0u;
    const int ok = gfxsrc_desc_tiled_ok(ctx, va, mode, elemBytes, t10, &cl);
    if (clamp) *clamp = ok ? cl : 0u;
    if (ok && cl) gXdLinS.clamps++;
    return ok;
}
// build 0.0.544 (switch 103): THE GATE'S ONLY ENTRY. While 103 is ON or SHADOW the translation is handed these three wrappers IN
// PLACE OF the three provenance callbacks above (st103_wire, identity-checked); OFF it is handed the originals, pointer for pointer, so
// OFF is 0.0.543's translation exactly. Each wrapper calls the original first and returns ITS answer, except that a yes the gate judges
// STALE under ON becomes a no (with the same failed-ask note every no gives). A no is never turned into a yes: the gate is asked only
// after a yes. The proof's source for the line: the ledger when it holds (ctx, VA, mode) (a const scan, no counter moves), else the
// frame-local list, else resprov (tiled) - the outcome is the same for ledger and resprov (both older than any refused writer on the page).
static uint32_t st103_proof_of(const GfxDescCtx *c, uint64_t va, uint32_t mode, uint32_t dcc) {
    for (uint32_t k = 0; k < gXdLed.n && k < N48_DL_MAX; k++)
        if (gXdLed.e[k].ctx == c->ctx && gXdLed.e[k].va == va && gXdLed.e[k].mode == mode) return N48_ST_P_LEDGER;
    if (gXdFrameLocalOn && st103_fl_has(c->ctx, va, mode)) return N48_ST_P_FRAMELOCAL;
    return dcc ? N48_ST_P_FRAMELOCAL : N48_ST_P_RESPROV;
}
static int st103_gate(void *ctx, uint64_t va, uint32_t mode, uint32_t dcc) {
    const uint32_t m = st103_mode();
    const GfxDescCtx *c = static_cast<const GfxDescCtx *>(ctx);
    if (!n48_st_active(m) || !c) return 1;
    if (st103_after_yes(c, va, mode, 0ull, st103_proof_of(c, va, mode, dcc), m)) return 1;
    gfxsrc_defer_ask_failed(va);   // ON, STALE: the yes became a no - the note every no gives
    return 0;
}
static int st103_tiled_ok(void *ctx, uint64_t va, uint32_t mode, uint32_t elemBytes) {
    gXdAskPg.ok = 0u;   // build 0.0.545: only THIS ask's walk may be reused
    return gfxsrc_desc_tiled_ok(ctx, va, mode, elemBytes) ? st103_gate(ctx, va, mode, 0u) : 0;
}
static int st103_tiled_okt(void *ctx, uint64_t va, uint32_t mode, uint32_t elemBytes, const uint32_t *t10, uint32_t *clamp) {
    uint32_t cl = 0u;
    gXdAskPg.ok = 0u;   // build 0.0.545: only THIS ask's walk may be reused
    const int ok = gfxsrc_desc_tiled_okt(ctx, va, mode, elemBytes, t10, &cl) ? st103_gate(ctx, va, mode, 0u) : 0;
    if (clamp) *clamp = ok ? cl : 0u;
    return ok;
}
static int st103_dcc_ok(void *ctx, uint64_t va, uint32_t mode, uint32_t elemBytes) {
    gXdAskPg.ok = 0u;   // build 0.0.545: only THIS ask's walk may be reused
    return gfxsrc_desc_dcc_ok(ctx, va, mode, elemBytes) ? st103_gate(ctx, va, mode, 1u) : 0;
}
// Swaps in the wrappers - only for callbacks that ARE the three originals (identity-checked), so nothing else is ever wrapped.
static void st103_wire(xlat12_draw_extra *e) {
    typedef int (*TiledFn)(void *, uint64_t, uint32_t, uint32_t);
    typedef int (*TiledTFn)(void *, uint64_t, uint32_t, uint32_t, const uint32_t *, uint32_t *);
    if (e->desc_tiled_ok == static_cast<TiledFn>(&gfxsrc_desc_tiled_ok)) e->desc_tiled_ok = &st103_tiled_ok;
    if (e->desc_tiled_okt == static_cast<TiledTFn>(&gfxsrc_desc_tiled_okt)) e->desc_tiled_okt = &st103_tiled_okt;
    if (e->desc_dcc_ok == static_cast<TiledFn>(&gfxsrc_desc_dcc_ok)) e->desc_dcc_ok = &st103_dcc_ok;
}
// =============================================================================================================================
// build 0.0.554 (; an internal design note; gfx_admit112.h) - SWITCH 112 "admit112", ADMIT STALE. gAd112Mode is
// written ONLY by `gfxneuter 112`. ON: a tiled, NOT-DCC, table-path texture read of an allow-listed program that EVERY proof ask refused
// is admitted when its base page resolves through the asking frame's own VM and this arm's EVER ledger (gEver) holds (context, VA, mode,
// page): the surface was demonstrably WRITTEN earlier this arm (a committed frame's colour target, or a recorded residency copy).
// SHADOW: the same question, counted, answer 0 (OFF's output). INERT unless 10, 11, 18, 21 and 45 are ON; not wired while 103 is ON.
// gEver is fed ONLY by ad112_note_ledger (right after the committed-frame ledger feed) and ad112_note_copy (both resprov RECORD sites,
// only for a copy that RECORDED); dropped by ad112_unmap (unmap by range, both drain paths), the WindowServer drop / rebind and the arm
// scope; wiped whole when an unmap event was lost (gAdLost). It is NOT touched by the descriptor epoch, switch 58's un-feed or 109's
// eviction. Everything here runs under gXdLock (the decide path and both record sites hold it). It writes no register, no page table,
// nothing of Apple's and no byte of any translated stream.
// =============================================================================================================================
static volatile uint32_t gAd112Mode { N48_AD_OFF };
static n48_ever gEver {};                 // ~30 KB in __DATA, never on a stack; under gXdLock
static n48_ad_ctr gAdC {};
static n48_ad_q gAdQ {};                  // the ask's query (72 bytes), under gXdLock; fully re-initialised by every ask
static n48_ad_frame gAdF {};
static n48_ad_win gAdW {};
static volatile uint32_t gAdLost { 0u };  // unmap events no queue could hold (bumped without gXdLock); the next locked scope wipes gEver
static uint32_t gAdLostSeen { 0u };
static volatile uint32_t gAdEverReset { 0u };   // the verb asks for a fresh ledger; applied under gXdLock
static uint32_t gAdFrameAdm { 0u };       // this frame: admissions returned to the translator
static inline uint32_t ad112_mode() { return __atomic_load_n(&gAd112Mode, __ATOMIC_RELAXED); }
static inline uint32_t ad112_preconds() {
    return n48_ad_preconds(gXdDescPort != 0u, gXdResProv != 0u, gXdDlPgKey != 0u, gXdDlDrain != 0u, gXdFrameLocalOn != 0u);
}
static inline uint32_t ad112_feeding() { return n48_ad_feeding(ad112_mode(), ad112_preconds()); }
// build 0.0.555 (0.0.554 review MUST-FIX 2): the locked precondition check. Switches 10 / 11 / 18 / 21 / 45 are not mid-arm guarded, so a
// precondition can lapse mid-arm; the lapse is found HERE (frame top, the ask, both feeds; all under gXdLock) and WIPES gEver (counted), so
// nothing recorded before it can vouch after the preconditions return. 1 = they hold. Returns the same value as n48_ad_precond_gate.
static inline uint32_t ad112_pre_locked() { return n48_ad_precond_gate(&gEver, ad112_preconds()); }
// Feeding under the lock: the gate first (it wipes on a lapse whatever the mode), then the mode.
static inline uint32_t ad112_feeding_locked() { return ad112_pre_locked() && ad112_mode() != N48_AD_OFF ? 1u : 0u; }
static inline uint32_t ad112_c32(uint64_t v) { return v > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)v; }
// The arm scope (and the two asynchronous requests), under gXdLock: a fresh arm empties the ledger and re-opens the line budgets; a lost
// unmap event wipes it; the verb's reset is applied here. `armed_at_us` 0 (no arm) leaves the scope where it was: nothing feeds under 0.
static void ad112_scope() {
    if (__atomic_exchange_n(&gAdEverReset, 0u, __ATOMIC_ACQ_REL)) { n48_ad_reset(&gEver); gAdLostSeen = __atomic_load_n(&gAdLost, __ATOMIC_RELAXED); }
    const uint32_t lost = __atomic_load_n(&gAdLost, __ATOMIC_RELAXED);
    if (lost != gAdLostSeen) { gAdLostSeen = lost; (void)n48_ad_wipe_lost(&gEver); }
    const uint64_t arm = gXdShot.armed_at_us;
    if (arm && gEver.arm != arm) {
        (void)n48_ad_scope(&gEver, arm);
        gAdC.linesAdmit = 0u; gAdC.linesRefuse = 0u; gAdC.linesSec = 0u;
        gAdW = n48_ad_win {};
    }
}
// FEED 1 (committed-frame ledger feed, under gXdLock, right after n48_dl_feed): every ledger entry THIS frame's feed wrote (its own token)
// whose base page resolves again through this frame's VM to a VRAM page (never a system page) and agrees with the entry's own.
static __attribute__((noinline)) void ad112_note_ledger(const GfxcVm &vm, uint64_t ctx, uint32_t tok) {
    if (!ad112_feeding_locked() || !ctx || !tok || !vm.ok) return;
    ad112_scope();
    const uint64_t arm = gXdShot.armed_at_us;
    for (uint32_t q = 0; q < gXdLed.n && q < N48_DL_MAX; q++) {
        const n48_dl_ent &e = gXdLed.e[q];
        if (e.ctx != ctx || e.tok != tok) continue;
        uint64_t off = 0ull;
        uint64_t page = 0ull; bool sys = false;
        if (gfxc_page(vm, e.va & ~0xfffull, page, sys) && !sys && page && page == e.page) {
            bool ok = false;
            const uint64_t o = vmib_to_vram_off(page, vm.fbStart, vm.vramSize, ok);
            if (ok) off = o;
        }
        (void)n48_ad_feed_ledger(&gEver, arm, ctx, e.va, e.mode, off, e.size, tok);
    }
}
// FEED 2 (both resprov RECORD sites, under gXdLock): only a copy n48_rp_record_x RECORDED (`why`) reaches the ledger.
static void ad112_note_copy(const n48_rp_copy *c, uint32_t why) {
    if (!ad112_feeding_locked()) return;
    ad112_scope();
    (void)n48_ad_feed_copy(&gEver, gXdShot.armed_at_us, c, why);
}
// DROP: an unmapVA by range (the locked branch, and both drain paths). Under gXdLock.
static void ad112_unmap(uint64_t ctx, uint64_t va, uint64_t size) {
    if (gEver.n) (void)n48_ad_unmap_rng(&gEver, ctx, va, size);
}
// THE PROOF-MISS REASON (SHADOW only): const scans of the two sources that could have proven the record, no counter moved.
static __attribute__((noinline)) uint32_t ad112_miss_why(const GfxDescCtx *c, uint64_t va, uint32_t mode, uint32_t elemBytes,
                                                         const uint32_t *rec, uint64_t rawPage) {
    n48_ad_missf f {};
    for (uint32_t k = 0; k < gXdLed.n && k < N48_DL_MAX; k++) {
        const n48_dl_ent &e = gXdLed.e[k];
        if (e.ctx != c->ctx || e.va != va || e.mode != mode) continue;
        f.ledgerHas = 1u;
        f.ledgerMoved = (!rawPage || !e.page || e.page != rawPage) ? 1u : 0u;
        break;
    }
    if (!f.ledgerHas) {
        for (uint32_t k = 0; k < gXdRp.n && k < N48_RP_MAX; k++) {
            const n48_rp_ent &e = gXdRp.e[k];
            if (e.ctx != c->ctx || e.va != va || e.mode != mode) continue;
            f.rpHas = 1u;
            if (e.lin && (!rec || !(e.known ? n48_rp_known_t_match(&e, rec) : n48_rp_lin_t_match(&e, rec)))) f.rpShape = 1u;
            if (e.elemBytes != elemBytes) f.rpShape = 1u;
            if (e.arm != gXdArm || e.epoch != gXdDpEpoch) f.rpEpoch = 1u;
            if (!f.rpShape && !f.rpEpoch) {
                uint64_t v = ~0ull;
                if (!c->vm || gfxsrc_rp_walk(c->vm, va, &v) != 1 || v != e.vram) f.rpWalk = 1u;
            }
            break;
        }
    }
    return n48_ad_miss_why(&f);
}
// THE ASK. Out of line; called only through ad112_stale_ok. Returns 1 only in ON with the ever-written guard held.
static __attribute__((noinline)) int ad112_ask(const GfxDescCtx *c, uint64_t psId, uint32_t atI, const uint32_t *rec, uint64_t va,
                                               uint32_t mode, uint32_t elemBytes, uint32_t *clamp, uint32_t m) {
    if (!ad112_pre_locked()) return 0;   // build 0.0.555: a precondition lapsed since the frame top: gEver is wiped, this ask refuses (OFF's answer)
    ad112_scope();
    n48_ad_q &q = gAdQ; q = n48_ad_q {};   // build 0.0.555: file-scope (under gXdLock, like every 112 state), so the Apple-stack frame stays within +0x40 of 0.0.554's
    q.ps_id = psId; q.ctx = c->ctx; q.va = va; q.mode = mode; q.elemBytes = elemBytes; q.rec = rec;
    q.walk = &gfxsrc_rp_walk; q.vm = c->vm;   // build 0.0.555: the asking frame's own walk: a copy / lin entry's WHOLE extent is walked
    // The base page: the asking frame's OWN VM, reusing THIS ask's walk (gXdAskPg, set by the ask that just refused this record and
    // consumed here so a later record can never read it), else one walk. A system page or one outside VRAM is no key.
    uint64_t raw = 0ull; bool sys = false, have = false;
    if (c->vm) {
        if (gXdAskPg.ok && gXdAskPg.va == va) { raw = gXdAskPg.page; sys = gXdAskPg.sys != 0u; have = raw != 0ull; }
        else have = gfxc_page(*c->vm, va & ~0xfffull, raw, sys);
    }
    gXdAskPg.ok = 0u;
    if (have && !sys) {
        bool ok = false;
        const uint64_t off = vmib_to_vram_off(raw, c->vm->fbStart, c->vm->vramSize, ok);
        if (ok) { q.page = off; q.pageOk = 1u; }
    }
    // The proof-miss reason (SHADOW only, on-list programs only), then the ONE decision function the host tests drive (gfx_admit112.h).
    const uint32_t why = (m == N48_AD_SHADOW && n48_ad_id_index(psId) < N48_AD_IDS) ? ad112_miss_why(c, va, mode, elemBytes, rec, raw) : 0u;
    const n48_ad_state S { &gEver, &gAdC, &gAdF, &gAdW, &gAdFrameAdm };
    n48_ad_r r {};
    uint32_t logKind = 0u, logNo = 0u;
    const uint32_t yes = n48_ad_ask(&S, m, gXdShot.armed_at_us, &q, why, clamp, &r, &logKind, &logNo);
    if (logKind) {
        const uint32_t adm = logKind == 1u ? 1u : 0u;
        HWLOG(N48_AD_EV_FMT, m == N48_AD_ON ? "ON" : "SHADOW", (unsigned long long)(gXdC.judged + 1u), n48_ad_id_name(r.idIx), atI,
              (unsigned long long)va, (unsigned long long)q.page, mode, elemBytes, (unsigned long long)c->ctx, n48_ad_verdict_name(r.verdict),
              adm ? " via " : "", adm ? n48_ad_src_name(r.src) : "", logNo, adm ? N48_AD_LINES_ADMIT : N48_AD_LINES_REFUSE);
    }
    return (int)yes;   // 1 only in ON with the ever-written guard held; SHADOW and every refusal answer 0
}
// xlat12_draw_extra.desc_stale_ok: identity of the callback is checked by the wiring site; the mode is read again here (a verb cannot
// run mid-arm, but a torn read is harmless: OFF answers 0).
static int ad112_stale_ok(void *ctx, uint64_t psId, uint32_t atI, const uint32_t *rec, uint64_t va, uint32_t mode, uint32_t elemBytes,
                          uint32_t *clamp) {
    if (clamp) *clamp = 0u;
    const GfxDescCtx *c = static_cast<const GfxDescCtx *>(ctx);
    const uint32_t m = ad112_mode();
    if (!c || (m != N48_AD_ON && m != N48_AD_SHADOW)) return 0;
    return ad112_ask(c, psId, atI, rec, va, mode, elemBytes, clamp, m);
}
// A translation's DCC records the asks refused (never offered to the callback), counted under the segment's last table draw's program.
static __attribute__((noinline)) void ad112_note_ds(const xlat12_draw_stats *ds) {
    if (!ds->stale_dcc) return;
    uint32_t ix = N48_AD_IDS;
    for (uint32_t k = 0; k < N48_AD_IDS; k++)
        if (ds->in_abi && ds->in_abi == xlat12_table_abi_find(kN48AdIds[k].ndw, kN48AdIds[k].fnv)) { ix = k; break; }
    n48_ad_count_dcc(&gAdC, ix, ds->stale_dcc);
}
// The frame's top (under gXdLock, BEFORE the drains: it is called ahead of the frame's own unmap work) and end (after the ledger feed and this frame's commit answer).
static void ad112_frame_top() {
    if (!ad112_feeding_locked()) return;
    ad112_scope();
    n48_ad_frame_begin(&gAdF);
    gAdFrameAdm = 0u;
    gXdAskPg.ok = 0u;
}
static __attribute__((noinline)) void ad112_frame_end(uint32_t commitOk) {
    if (!ad112_feeding_locked()) return;
    const uint32_t withAdm = (commitOk && gAdFrameAdm) ? 1u : 0u;
    n48_ad_frame_end(&gAdC, &gAdF, withAdm);
    n48_ad_win snap {};
    if (n48_ad_win_step(&gAdW, latch_now_us(), commitOk ? 1u : 0u, withAdm, &snap) && gAdC.linesSec < N48_AD_LINES_SEC) {
        gAdC.linesSec++; gAdC.lines++;
        HWLOG(N48_AD_SEC_FMT, ad112_mode() == N48_AD_ON ? "ON" : "SHADOW", snap.adm[0], snap.adm[1], snap.adm[2], snap.adm[3], snap.adm[4],
              snap.adm[5], snap.adm[6], snap.frames, snap.framesAdm, gAdC.linesSec, N48_AD_LINES_SEC);
    }
}
static void ad112_report_lines(const char *how) {
    const uint32_t m = ad112_mode(), pre = ad112_preconds(), on103 = st103_mode() == N48_ST_M_ON ? 1u : 0u;
    HWLOG(N48_AD_FMT, n48_ad_mode_name(m), how, gXdDescPort ? "ON" : "OFF", gXdResProv ? "ON" : "OFF", gXdDlPgKey ? "ON" : "OFF",
          gXdDlDrain ? "ON" : "OFF", gXdFrameLocalOn ? "ON" : "OFF", on103 ? "ON" : "not ON",
          n48_ad_wire(m, pre, on103) ? "WIRED" : (m == N48_AD_OFF ? "OFF" : (!pre ? "INERT (10, 11, 18, 21, 45 must all be ON)" : "not wired (103 ON)")));
    HWLOG(N48_AD_EVER_FMT, gEver.n, N48_AD_EVER_MAX, (unsigned long long)gEver.arm, ad112_c32(gEver.fedLedger), ad112_c32(gEver.fedCopy),
          ad112_c32(gEver.fedLin), ad112_c32(gEver.refreshed), ad112_c32(gEver.evicted), ad112_c32(gEver.noPage), ad112_c32(gEver.noArm),
          ad112_c32(gEver.unrecorded), ad112_c32(gEver.dropUnmap), ad112_c32(gEver.dropRebind), ad112_c32(gEver.dropWs),
          ad112_c32(gEver.dropScope), ad112_c32(gEver.wipeLost), ad112_c32(gEver.wipePre), ad112_c32(gEver.dropPre),
          ad112_c32(gAdC.extMoved), ad112_c32(gAdC.extUnresolved), ad112_c32(gAdC.extNoWalk));
    for (uint32_t h = 0; h < 2u; h++) {
        const uint32_t a = h * 3u;
        const uint32_t x = a + 2u;
        HWLOG(N48_AD_ID3_FMT, h ? "-B" : "-A",
              n48_ad_id_name(a), ad112_c32(gAdC.v[a][0]), ad112_c32(gAdC.v[a][1]), ad112_c32(gAdC.v[a][2]), ad112_c32(gAdC.v[a][3]), ad112_c32(gAdC.v[a][4]), ad112_c32(gAdC.v[a][5]),
              n48_ad_id_name(a + 1u), ad112_c32(gAdC.v[a + 1u][0]), ad112_c32(gAdC.v[a + 1u][1]), ad112_c32(gAdC.v[a + 1u][2]), ad112_c32(gAdC.v[a + 1u][3]), ad112_c32(gAdC.v[a + 1u][4]), ad112_c32(gAdC.v[a + 1u][5]),
              n48_ad_id_name(x), ad112_c32(gAdC.v[x][0]), ad112_c32(gAdC.v[x][1]), ad112_c32(gAdC.v[x][2]), ad112_c32(gAdC.v[x][3]), ad112_c32(gAdC.v[x][4]), ad112_c32(gAdC.v[x][5]));
    }
    uint64_t offList = 0ull;
    for (uint32_t k = 0; k < N48_AD_VERDICTS; k++) offList += gAdC.v[N48_AD_IDS][k];
    HWLOG(N48_AD_MISS_FMT, ad112_c32(gAdC.asks), ad112_c32(offList), ad112_c32(gAdC.admitted), ad112_c32(gAdC.miss[0]), ad112_c32(gAdC.miss[1]),
          ad112_c32(gAdC.miss[2]), ad112_c32(gAdC.miss[3]), ad112_c32(gAdC.miss[4]), ad112_c32(gAdC.miss[5]), ad112_c32(gAdC.frames),
          ad112_c32(gAdC.framesAllWould), ad112_c32(gAdC.framesOnAdmit), ad112_c32(gAdC.lines));
}
// The ledger's context key: the record's own creation sequence number, and only for a record that is LIVE and whose unmapVA we
// hook (vtPatched) - an entry for a context whose unmaps we cannot see could outlive its surface. 0 = no key: never fed, never proven.
static uint64_t gfxsrc_desc_ctx(uint32_t seq) {
    if (!seq) return 0u;
    for (unsigned i = 0; i < kVmCtxSlots; i++)
        if (gVmCtx[i].seq == seq) return (gVmCtx[i].state == 1 && gVmCtx[i].vtPatched) ? (uint64_t)seq : 0u;
    return 0u;
}
//: record every queued copy, oldest first. UNDER gXdLock (the only consumer). A copy drained after the table's generation moved
// is refused as raced (it may have missed the clear that should have removed it); WHO is the binding it captured at copy time.
static const char *gfxsrc_rp_race_name(uint32_t w) {
    switch (w) {
        case N48_RP_RACE_WRAP: return "the clear log wrapped past this copy (more than N48_RP_CLR events since it)";
        case N48_RP_RACE_TORN: return "a clear-log slot was being rewritten while it was read";
        case N48_RP_RACE_WS:   return "WindowServer's binding was dropped or the whole table was cleared";
        case N48_RP_RACE_VA:   return "an unmapVA of this context covering this VA range";
        default:               return "none";
    }
}
// build 0.0.452 item 1 (F1, review of 0.0.451): a busy-lock unmap's (ctx, va, size) - gfxsrc_desc_unmap's
// deferred branch below could not reach gXdRp at all (unlike gXdLed, which the clear ring / drain already covers).
// A small BOUNDED queue, drained under the lock (folded into gfxsrc_rp_drain_locked - called at every point that
// already matters: before any ask at the top of gfxsrc_decide_frame, and inside gfxsrc_desc_unmap's own locked
// branch).
//
// build 0.0.453 item 6 (reviewer findings on 0.0.452): 0.0.452's plain array/count here was NOT race-free
// against gfxsrc_rp_drain_locked (the busy branch pushes without gXdLock while the lock holder may be draining the
// SAME array/count right now - see gfx_rpunmapq.h's own banner), and its single-context overflow fallback let a
// SECOND overflowing context silently erase the first's fail-closed wipe. Both are gfx_rpunmapq.h's job now: a
// dedicated lock (never gXdLock) makes push/take race-free, and overflow is a sticky boolean covering every
// context, not one remembered ctx - see n48_rpuq_push/n48_rpuq_take.
static n48_rpuq gXdRpUnmapQ { };
static struct { uint64_t drained, dirtyDrained, boundedWipes, wholeWipes; } gXdRpUnmapS {};
static void gfxsrc_rp_unmap_drain_locked() {
    n48_rpuq_entry ent;
    while (n48_rpuq_pop(&gXdRpUnmapQ, &ent)) {
        n48_rp_unmap_rng(&gXdRp, ent.ctx, ent.va, ent.size);
        ad112_unmap(ent.ctx, ent.va, ent.size);   // build 0.0.554 (switch 112): the EVER ledger drops the same range
        gXdRpUnmapS.drained++;
    }
    // build 0.0.455 item 5 (decide45, notes/logs/runs/decide45/): item 6b's ORIGINAL fallback wiped the WHOLE
    // ledger (ctx 0) on ANY overflow - decide45 hit this 1,379 times in one boot at the old CAP of 8, refusing
    // PROVENANCE for every Family A segment even though almost none of the wiped entries were ever touched by the
    // overflowing unmap. Now: an overflow first tries the BOUNDED path - one `n48_rp_unmap_rng` per distinct
    // context that overflowed, each scoped to that context's OWN bounding range (gfx_rpunmapq.h's `dirty[]`) -
    // and falls back to the ORIGINAL whole-ledger wipe only when `n48_rpuq_take_dirty` says MORE contexts
    // overflowed than it could track (`wholeWipe`), or (defensively) when it tracked none at all despite the
    // overflow flag being set. `gTblReuseOn`-style scoreboard: `gXdRpUnmapS.dirtyDrained` keeps its 0.0.453 name
    // (total number of NON-per-entry drops this line ever caused, of either kind) so nothing else that reads it
    // needs to change; `boundedWipes`/`wholeWipes` split it by kind for the new report line.
    if (n48_rpuq_take_overflow(&gXdRpUnmapQ)) {
        n48_rpuq_dirty dirty[N48_RPUQ_DIRTY_CTX_MAX]; uint32_t dirtyN = 0u; int wholeWipe = 0;
        n48_rpuq_take_dirty(&gXdRpUnmapQ, dirty, &dirtyN, &wholeWipe);
        if (wholeWipe || !dirtyN) {
            n48_rp_unmap(&gXdRp, 0u);
            ad112_unmap(0ull, 0ull, 0ull);   // build 0.0.554 (switch 112): every context, whole scope: the EVER ledger empties
            gXdRpUnmapS.dirtyDrained++; gXdRpUnmapS.wholeWipes++;
        } else {
            for (uint32_t i = 0; i < dirtyN; i++) {
                n48_rp_unmap_rng(&gXdRp, dirty[i].ctx, dirty[i].vaMin, dirty[i].vaEnd - dirty[i].vaMin);
                ad112_unmap(dirty[i].ctx, dirty[i].vaMin, dirty[i].vaEnd - dirty[i].vaMin);   // build 0.0.554 (switch 112)
            }
            gXdRpUnmapS.dirtyDrained++; gXdRpUnmapS.boundedWipes += dirtyN;
        }
    }
}
// build 0.0.544 (switch 103): a RECORDED residency copy is a WRITER of its destination's base page (the verified CPU copy resprov
// proves), newer than every frame judged so far: it is marked EXEC at the last judged frame, so a resprov proof is judged against the
// refused writers AFTER the copy only. Under gXdLock (both record sites hold it). OFF, or outside the table's arm: nothing.
static void st103_copy_note(const n48_rp_copy *c) {
    if (!c || !n48_st_active(st103_mode()) || !gXdShot.armed_at_us || gSt103Tab.arm != gXdShot.armed_at_us) return;
    n48_st_mark(&gSt103Tab, c->va, c->vram & ~0xfffull, 0u, gXdC.judged, 1u, N48_ST_COV_FULL);   // a VRAM destination
    if (gSt103Sim.arm == gXdShot.armed_at_us) n48_st_mark(&gSt103Sim, c->va, c->vram & ~0xfffull, 0u, gXdC.judged, 1u, N48_ST_COV_FULL);
}
static void gfxsrc_rp_drain_locked() {
    gfxsrc_rp_unmap_drain_locked();   // build 0.0.452 item 1: BEFORE any queued-copy drain, same discipline
    n48_rp_pend it[N48_RP_PEND];
    const uint32_t n = n48_rp_pq_take(&gXdRpQ, it, N48_RP_PEND);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t rw = N48_RP_RACE_NONE;
        if (!n48_rp_pend_fresh(&it[i], &gXdRpClr, &rw)) {
            gXdRpQ.raced++;
            if (gXdRpQLines < kXdRpLines) {
                gXdRpQLines++;
                HWLOG("resprov: queued copy #%llu VA %#llx (%#llx byte(s), context seq %u) REFUSED at the drain (raced %u): %s "
                      "- not recorded", (unsigned long long)it[i].copyNo, (unsigned long long)it[i].c.va,
                      (unsigned long long)it[i].c.bytes, it[i].wsSeq, rw, gfxsrc_rp_race_name(rw));
            }
            continue;
        }
        n48_rp_pend_who(&it[i], it[i].bound ? gfxsrc_desc_ctx(it[i].wsSeq) : 0u);
        const uint32_t why = n48_rp_record_x(&gXdRp, &it[i].c, n48_rp109_on_arg(rp109_mode()), gXdDpEpoch);   // 0.0.552 (switch 109)
        if (why == N48_RP_REC_FULL) rp109_full_line(&it[i].c);   // build 0.0.552: every mode, log only
        if (why == N48_RP_REC_OK) gXdRpC.recorded++;
        if (why == N48_RP_REC_OK) st103_copy_note(&it[i].c);   // build 0.0.544 (switch 103): the copy wrote this page
        ad112_note_copy(&it[i].c, why);   // build 0.0.554 (switch 112): only a copy that RECORDED (why 0) feeds the EVER ledger
        if (why == N48_RP_REC_OK || gXdRpQLines < kXdRpLines) {
            if (gXdRpQLines < kXdRpLines) gXdRpQLines++;
            HWLOG("resprov: queued copy #%llu drained: %s (reason %u), context %llu, VA %#llx -> VRAM %#llx",
                  (unsigned long long)it[i].copyNo, why == N48_RP_REC_OK ? "RECORDED" : "not recorded", why,
                  (unsigned long long)it[i].c.ctx, (unsigned long long)it[i].c.va, (unsigned long long)it[i].c.vram);
        }
    }
}

// hook_unmapVA's half: drop the context's entries under the lock if it is free, otherwise move the epoch so the next frame clears
// the whole ledger. Never waits on Apple's submit path.: queued residency copies are drained FIRST (they precede this unmap),
// and the table's generation moves either way.
//: the unmap's OWN range is published first, whichever branch runs, so a queued copy of a different VA is not refused for it.
// 0.0.382 — THE DRAIN, at the one place it may run: UNDER gXdLock. Every clear-ring event the ledger has not
// absorbed is applied PER ENTRY with the same rule the locked unmap branch uses; anything the ring cannot answer for (a wrap,
// a torn slot, a whole-table WindowServer event) WIPES, which is exactly what the epoch bump it replaces did. Read-only
// outside the ledger: no register, no packet, no verdict. Callers: gfxsrc_desc_unmap's locked branch, and the top of
// gfxsrc_decide_frame before the sync - so nothing can ask the ledger across an unabsorbed unmap.
static void xd_led_drain_locked() {
    uint64_t mark = gXdLedClr;
    const uint32_t why = n48_dl_drain(&gXdLed, &gXdRpClr, gXdLedClr, &mark, gXdDlExact);
    gXdLedClr = mark;
    gXdDrn.drains++;
    if (why != N48_DL_DRAIN_OK) gXdDrn.wiped++;
}

static void gfxsrc_desc_unmap(uint32_t ctxSeq, uint64_t va, uint64_t size) {
    n48_rp_clr_push(&gXdRpClr, N48_RP_CLR_UNMAP, ctxSeq, va, size);   // reached only while gXdDescPort is on
    const uint32_t drainOn = gXdDlDrain ? 1u : 0u;
    if (gXdLock && IOLockTryLock(gXdLock)) {
        // 0.0.380: the unmap's OWN range reaches the ledger, not just its context. `gXdDlExact` 0 (the default)
        // ignores `va`/`size` and drops every entry of the context, exactly as this line has always done.
        // 0.0.382: with the drain on, THIS unmap is applied by the drain too - its event is already in the ring
        // (pushed above, unconditionally), and draining from the mark also absorbs anything the busy branch left behind. The
        // two paths must not both apply it, so it is one or the other and never both.
        if (drainOn) xd_led_drain_locked();
        else n48_dl_unmap_rng(&gXdLed, ctxSeq, va, size, gXdDlExact);
        ad112_unmap(ctxSeq, va, size);   // build 0.0.554 (switch 112): the EVER ledger drops this unmap's own range, whichever ledger path ran
        if (gXdResProv) {
            gfxsrc_rp_drain_locked();
            // build 0.0.451 item 9 (reviewer-confirmed via decide43): RANGE-SCOPED, not context-wide - this
            // hook's own va/size parameters (gfxsrc_desc_unmap's arguments) are exactly what n48_dl_unmap_rng
            // above already uses for the OTHER ledger; the SAME range now reaches this one too, so an unmap of a
            // copy's own SOURCE buffer (a different VA) no longer drops that copy's unrelated, still-live entry.
            n48_rp_unmap_rng(&gXdRp, ctxSeq, va, size);      //: only entries this unmap's OWN range overlaps go
        }
        gXdDp.unmapLocked++;
        IOLockUnlock(gXdLock);
    } else if (drainOn) {
        // ★ 0.0.382: THE DRAIN **REPLACES** THIS BRANCH'S `gXdDpEpoch` BUMP - IT DOES NOT SIT BESIDE IT. The bump
        // wipes EVERY CONTEXT at the next frame's n48_dl_sync, which runs at the top of gfxsrc_decide_frame before any ask, so
        // leaving it here would make the whole change worthless (arm9: the entry fed at f1 under `ep 2` is already at `ep 4`
        // by f22, and the first ask is f23). NOTHING is bumped here. The event is in the clear ring, and the next frame under
        // gXdLock applies it per entry - or fails closed and wipes, which is what the bump did anyway.
        gXdDp.unmapBusy++;
        gXdDrn.deferred++;
        // build 0.0.452 item 1 (F1): resprov's own bounded queue, drained under the lock before the next ask
        // (gfxsrc_rp_unmap_drain_locked, folded into gfxsrc_rp_drain_locked - see its own banner). Not gated on
        // gXdResProv being on RIGHT NOW: if it is turned on later while this unmap is still queued, the entry it
        // would have dropped is still correctly gone once drained (fail-closed either way).
        // build 0.0.453 item 6: n48_rpuq_push takes ITS OWN dedicated lock (never gXdLock, which is why this
        // branch is here at all) - race-free against a concurrent gfxsrc_rp_unmap_drain_locked, and a full queue
        // now sets a sticky overflow flag (gfx_rpunmapq.h) instead of a single remembered context.
        (void)n48_rpuq_push(&gXdRpUnmapQ, ctxSeq, va, size);
    } else {
        __atomic_fetch_add(&gXdDpEpoch, 1u, __ATOMIC_RELAXED);
        __atomic_fetch_add(&gAdLost, 1u, __ATOMIC_RELAXED);   // build 0.0.554 (switch 112): no queue holds this unmap: gEver is wiped whole at its next locked scope
        gXdDp.unmapBusy++;
    }
}

// 0.0.380: what the two ledger-correctness switches ARE and what they DID, on one line. Printed by their own verbs
// and by the descriptor path's `gfxneuter 10` read, so a step list that ends with a bare `gfxneuter-10` carries it.'s
// limitation stands and is why these are cumulative: the per-frame line (N48_DL_LINE_FMT) is 459 of its 491-byte cap and cannot
// carry another field. Read-only.
static void gfxsrc_desc_switch_line() {
    HWLOG("descport: ledger correctness: exact-range unmap %s (`gfxneuter 17 | M << 8`), physical-page key %s "
          "(`gfxneuter 18 | M << 8`); exact drops that KEPT an entry %llu, that fell back to the wholesale rule %llu; "
          "keyed asks refused: no page %llu (of which OUR 8-TARGET CAP %llu), PAGE MOVED %llu",
          gXdDlExact ? "ON" : "OFF (default)", gXdDlPgKey ? "ON" : "OFF (default)",
          (unsigned long long)gXdLed.unmapKept, (unsigned long long)gXdLed.unmapNoRange,
          (unsigned long long)gXdLed.keyNoPage, (unsigned long long)gXdLed.keyCapped,
          (unsigned long long)gXdLed.keyMoved);
    // 0.0.382: the drain's own score, and the ONE number that says whether it did the job - `epoch now`. If the
    // drain is ON and the epoch still climbs with `deferred` non-zero, the bump was not replaced and the change is worthless.
    HWLOG("descport: drain854: deferred drain %s (`gfxneuter 21 | M << 8`); busy unmaps DEFERRED instead of bumping the epoch "
          "%llu, drains %llu (wiped %llu: wrap %llu, torn %llu, WindowServer-wide %llu), events applied PER ENTRY %llu, mark "
          "%llu of ring %u; epoch now %u, busy branch fired %llu. Entries recorded with no page because OUR CAP was full %llu.",
          gXdDlDrain ? "ON" : "OFF (default)", (unsigned long long)gXdDrn.deferred,
          (unsigned long long)gXdLed.drains, (unsigned long long)gXdLed.drainWiped, (unsigned long long)gXdLed.drainWrap,
          (unsigned long long)gXdLed.drainTorn, (unsigned long long)gXdLed.drainWs, (unsigned long long)gXdLed.drainEv,
          (unsigned long long)gXdLedClr, N48_RP_CLR, gXdDpEpoch, (unsigned long long)gXdDp.unmapBusy,
          (unsigned long long)gXdLed.pgCapped);
    // 0.0.383 — THE ENTRY EXTENT. arm10 held the entry across 26 real unmaps and lost it to the 27th, `va 0x4010a0000 size
    // 0x10000`, which begins 0xb7000 ABOVE a 1920x1080 BGRA surface and overlaps nothing:'s one-sided rule drops on ANY
    // higher-address unmap because the entry has no size. It has one now, derived at the feed from the TRANSLATED OUTPUT's own
    // CB_COLOR0_ATTRIB2 / INFO / VIEW through scanout_copy.h's ADDR3_64KB_2D equation (n48_dl_extent). THESE FOUR NUMBERS ARE
    // THE MEASUREMENT: `kept by extent` is the 27th-unmap case actually happening, and `dropped for NO extent` is the share of
    // the run still living under's rule. If the first is 0 and the second is not, the derivation refused and the change
    // bought nothing - which is a result, not a failure. Read-only.
    HWLOG("descport: dlextent: entries recorded WITH a derived extent %llu, with NONE %llu; exact drops KEPT BY THE EXTENT "
          "(the unmap began at or after the entry's END) %llu, DROPPED FOR WANT OF AN EXTENT %llu. A no-extent entry keeps "
          "'s answer exactly. Derivation is refused for any swizzle but gfx12 ADDR3_64KB_2D, any format but 8_8_8_8, "
          "an array slice, a 3D target or a missing ATTRIB2 - and a mipped target's higher levels are outside it (gfx12 "
          "drops gfx10.3's MAX_MIP), which is the one gap this cannot see.",
          (unsigned long long)gXdLed.entExtent, (unsigned long long)gXdLed.entNoExtent,
          (unsigned long long)gXdLed.unmapKeptExtent, (unsigned long long)gXdLed.unmapNoExtent);
}

//: WindowServer's binding was dropped (ws_note_gone): every residency entry goes. Never waits: a busy lock moves the epoch,
// which makes every entry stale at its next answer.: drained first, and the generation moves either way.
static void gfxsrc_rp_ws_gone() {
    //: a WindowServer drop covers EVERY context and VA - published as such, and it still refuses every queued copy.
    n48_rp_clr_push(&gXdRpClr, N48_RP_CLR_WS, 0u, 0u, 0u);
    if (gXdLock && IOLockTryLock(gXdLock)) {
        gfxsrc_rp_drain_locked();
        n48_rp_rebind(&gXdRp, 0u);
        (void)n48_ad_ws_gone(&gEver);   // build 0.0.554 (switch 112): no WindowServer, no ever-written surfaces
        IOLockUnlock(gXdLock);
    } else {
        __atomic_fetch_add(&gXdDpEpoch, 1u, __ATOMIC_RELAXED);
        __atomic_fetch_add(&gAdLost, 1u, __ATOMIC_RELAXED);   // build 0.0.554 (switch 112): the drop could not be applied: wiped whole at the next locked scope
    }
}

//, Navi48AccelPeer's half (declared in AppleHardwareHook.hpp). 1 = both switches are on: the residency copy may re-tile a
// proven-shape 4KB_D_X resource and should hand its facts to hw_resprov_note_copy.
bool hw_resprov_on() { return gXdDescPort && gXdResProv; }
// build 0.0.527 (an internal design note; gfx_sk82.h): switch 82's reads (AppleHardwareHook.hpp). Read-only, no lock: a torn
// or stale answer can only make a snapshot differ (no skip) or answer BUSY.
uint32_t hw_sk82_arm_level() { return gXdArm; }
uint32_t hw_sk82_neuter() { return gGfxNeuter; }
uint32_t hw_sk82_flight_live() { return n48_fr_any_live(&gKsRing); }
// build 0.0.529 (fix pass MF-5): only the bound WindowServer's tables take a switch-84 key. Read-only, no lock (a stale answer can
// only refuse a key or name a pid that the key's own snapshot of the binding then rejects).
int64_t hw_d84_ws_pid() {
    return __atomic_load_n(&gWs.state, __ATOMIC_RELAXED) == N48_WS_BOUND ? (int64_t)__atomic_load_n(&gWs.pid, __ATOMIC_RELAXED) : -1;
}
uint64_t hw_sk82_ws_binding() {
    const uint32_t st = __atomic_load_n(&gWs.state, __ATOMIC_RELAXED);
    return ((uint64_t)__atomic_load_n(&gWs.gen, __ATOMIC_RELAXED) << 32) | (st == N48_WS_BOUND ? gWs.seq : 0u);
}
// build 0.0.450 item 1, switch 46: 1 = hw_resprov_on() AND the kinds switch is on. OFF (default), Navi48AccelPeer.cpp's
// residency copy is byte-identical to 0.0.449 (N48_RP_KIND_4KB_D_X_32 only, through n48_rp_shape_check/n48_rp_retile unchanged).
bool hw_resprov_kinds_on() { return hw_resprov_on() && gXdResProvKinds; }
// build 0.0.486, switch 59: 1 = hw_resprov_on() AND switch 59. OFF (default), Navi48AccelPeer.cpp never plans, reads for,
// or writes a backing-sourced copy; its only new work is the step-0 lines, which it gates on hw_resprov_on() alone.
bool hw_resprov_lin_on() { return hw_resprov_on() && gXdResProvLin; }
void hw_resprov_lin_note(uint32_t ev) {
    if (ev < N48_RP_LINEV_N) __atomic_fetch_add(&gXdLinS.ev[ev], 1ull, __ATOMIC_RELAXED);   // copies run on several threads
}

// One finished residency copy (c: copied, retiled, bytes, compared, mismatched, vaOk, va, contiguous, vram, mode filled by the
// caller from the copy it just did; everything about WHO is filled here). `pid` is the copying process (proc_selfpid()). Returns
// ws_resprov.h's N48_RP_REC_* reason, or N48_RP_REC_REASONS + 1 (off), + 2 (a lock was busy: not recorded).
uint32_t hw_resprov_note_copy(n48_rp_copy *c, int32_t pid, uint64_t *ctxOut, uint64_t copyNo) {
    if (ctxOut) *ctxOut = 0u;
    if (!c) return N48_RP_REC_NOT_COPIED;
    if (!hw_resprov_on() || !gXdLock) { gXdRpC.off++; return N48_RP_REC_REASONS + 1u; }
    gXdRpC.notes++;
    //: the clear log's mark, BEFORE WHO is read, so a clear that lands between here and a queued record is seen at
    // the drain.: the mark is a position in the log, so the drain can ask WHICH clears landed and whether any covers this VA.
    const uint64_t clr0 = n48_rp_clr_mark(&gXdRpClr);
    // WHO: the binding ws_ident.h holds now (copied under its own lock, never nested with gXdLock).: a BLOCKING take - hp6 lost
    // copies here. Safe: gWsLock is already taken blocking on Apple's submit path (ws_classify) and Apple's client threads
    // (ws_note_gone); every holder runs our own pure update / struct copy and never takes an Apple lock or gXdLock inside it.
    if (!gWsLock) { gXdRpC.busy++; return N48_RP_REC_REASONS + 2u; }
    IOLockLock(gWsLock);
    const n48_ws w = gWs;
    IOLockUnlock(gWsLock);
    const bool bound = w.state == N48_WS_BOUND;
    if (!bound) gXdRpC.notBound++;
    if (!IOLockTryLock(gXdLock)) {
        //: never wait on gXdLock (the decide path holds it across a whole frame). Queue the copy with what it knew at copy time.
        gXdRpC.busy++;
        n48_rp_pend it {};
        it.clr = clr0; it.copyNo = copyNo; it.c = *c; it.pid = pid; it.bound = bound ? 1u : 0u; it.wsSeq = w.seq; it.wsPid = w.pid;
        it.c.arm = gXdArm;
        it.c.epoch = __atomic_load_n(&gXdDpEpoch, __ATOMIC_RELAXED);
        if (n48_rp_pq_push(&gXdRpQ, &it)) return N48_RP_REC_REASONS + 3u;
        HWLOG("resprov: copy #%llu DROPPED - the ledger's lock was busy and the pending queue (%u) was full; not recorded",
              (unsigned long long)copyNo, N48_RP_PEND);
        return N48_RP_REC_REASONS + 2u;
    }
    gfxsrc_rp_drain_locked();                     //: queued copies precede this one
    const uint64_t wsKey = bound ? gfxsrc_desc_ctx(w.seq) : 0u;   // live + unmap-hooked, else 0
    c->ownerWs = (bound && pid > 0 && w.pid == pid) ? 1u : 0u;
    c->ctx = c->ownerWs ? wsKey : 0u;
    c->arm = gXdArm;
    c->epoch = gXdDpEpoch;
    n48_rp_rebind(&gXdRp, wsKey);                 // entries of any context but the bound WindowServer's go
    if (ad112_feeding() || gEver.n) (void)n48_ad_rebind(&gEver, wsKey);   // build 0.0.554 (switch 112): the same sweep
    const uint32_t why = n48_rp_record_x(&gXdRp, c, n48_rp109_on_arg(rp109_mode()), gXdDpEpoch);   // 0.0.552 (switch 109)
    if (why == N48_RP_REC_FULL) rp109_full_line(c);   // build 0.0.552: every mode, log only
    if (why == N48_RP_REC_OK) gXdRpC.recorded++;
    ad112_note_copy(c, why);   // build 0.0.554 (switch 112): only a copy that RECORDED (why 0) feeds the EVER ledger
    if (why == N48_RP_REC_OK) st103_copy_note(c);   // build 0.0.544 (switch 103): the copy wrote this page
    IOLockUnlock(gXdLock);
    if (ctxOut) *ctxOut = c->ctx;
    return why;
}

// ---------------------------------------------------------------------------
// 0.0.377 — THE ONE-DWORD UN-NOP OF APPLE'S OWN END-OF-PIPE FENCE.
// ---------------------------------------------------------------------------
// The rule, the refusals and the falsifiers are gfx_fence828.h, which is pure and host-tested with twelve planted
// defects (tests/gfx_fence828_test.cpp) - three of them, 0.0.378's M10-M12, over the READ-BACK LATCH. What lives HERE is only the three things that cannot be pure: the switch,
// the two dwords written into the CANDIDATE buffer (never into Apple's gathered bytes), and the read-back.
//
// THE SWITCH IS OFF BY DEFAULT AND OFF AT BOOT. With it off this whole section is one `if` that is false, on every
// frame of every run, armed or not. It is deliberately NOT a boot-arg: a change that edits Apple's instruction
// stream must be reachable only by a step the operator typed on the run this is being measured on.
//
// THE GATING IS THE COMMIT ONE-SHOT'S OWN. `arm` here is the level n48_cm_shot_level handed THIS frame, which is
// COMMIT only while the one-shot is ARMED and WindowServer's binding has not moved - the same value gfxsrc_commit_try
// uses for its `live` branch. An unarmed boot never reaches the body.
//
// IT IS THE CANDIDATE THAT IS EDITED, NOT THE CLIENT'S IB. The dwords go into gXdNew, which reaches client memory only
// through gfxsrc_commit_try's `live` branch. The WRITE precedes the gate, so a frame the gate refuses still had
// our bytes written into its IB; it is safe only because the frame is then NEUTERED at the source, so the CP never runs
// the rewritten stream. (0.0.415, Q6b: the pre-0.0.415 wording claimed nothing was ever written, which is false.)
static_assert(N48_F828_NOP1 == XLAT12_IB_NOP, "the one-dword NOP must be the translator's own");
// 0.0.413 (an internal design note,): the owned slot page is the LAST 4 KiB of the relocation arena. The
// pure header cannot include xlat12_ib.h, so the two definitions are tied here, and the non-overlap with the arena too.
static_assert((uint32_t)N48_F828_FENCE_PAGE_OFF == (uint32_t)XLAT12_FENCE_PAGE_OFF,
              "the fence828 owned page must be the relocation arena's last 4 KiB");
static_assert((uint32_t)N48_F828_FENCE_PAGE_OFF >=
              (uint32_t)(XLAT12_RELOC_ARENA_OFF + XLAT12_RELOC_ARENA_BYTES),
              "the fence page must not overlap the relocation arena");
static volatile uint32_t gRaOn { 0u };
static struct { uint64_t asks, applied; } gRa { 0, 0 };
// build 0.0.453 item 2 (Fix D, inv-f84/REPORT.txt): a SEPARATE switch from gRaOn/switch 27 above - see the
// gfxsrc_policy block below for why it cannot be a third field folded into switch 27 itself.
static volatile uint32_t gRaPerDrawOn { 0u };
static struct { uint64_t asks, applied; } gRaPd { 0, 0 };
// build 0.0.453 item 5 (Fix, inv-f84/REPORT.txt): switch 49.
static volatile uint32_t gDescInvAppleHeadOn { 0u };
static struct { uint64_t segsOn, headNotExec; } gDescInvAppleHeadS { 0, 0 };   // headNotExec: build 0.0.480 (P5)
// build 0.0.454 items 1-2 (inv-f84/REPORT.txt "FIX T" and seg 1): switch 48, DEFAULT OFF. ON, gfxsrc_policy
// adds XLAT12_EXTRA_TABLE_REUSE to every segment that gets the descriptor port's TABLE_DESC (see xlat12_ib.h's own
// comment on the flag: the table step's 16-byte placement and shadow reuse). `reused`/`appended` accumulate the
// translated segments' ds.table_reused / ds.table_appended for the report line.
static volatile uint32_t gTblReuseOn { 0u };
static struct { uint64_t segsOn, reused, appended; } gTblReuseS { 0, 0, 0 };
// build 0.0.455 item 1 ('s known-slot rule): switch 52, DEFAULT OFF. ON (and only while switch 44,
// gXdUdReemitOn, is also ON - the carry it needs), gfxsrc_policy adds XLAT12_EXTRA_VS_KNOWN to every segment that
// also gets XLAT12_EXTRA_UD_REEMIT (see xlat12_ib.h's own comment on the flag: a VERTEX pointer slot written
// earlier in the same translation is known, not unconditionally inherited, when the carry still holds exactly
// that write). `segsOn` accumulates the translated segments' own count; `known` accumulates ds.vs_known_n.
static volatile uint32_t gVsKnownOn { 0u };
static struct { uint64_t segsOn, known; } gVsKnownS { 0, 0 };
// build 0.0.499 (src/xlat12/xlat12_scissor.h): NO SWITCH - a correctness and memory-safety fix to the
// translator's register mapping (gfx12's scissor bottom-right is INCLUSIVE; through 0.0.498 a translated draw could write one
// column/row past its colour target). Per-boot counters only: `adjusted` sums every policy segment's ds.scissor_adjusted
// (scissor BR writes emitted -1), `refused` counts segments the policy refused XLAT12_ERR_SCISSOR (a BR component of 0),
// `segs` the policy segments these were read from. Reported on every `gfxneuter report` read (scissor499_report_line).
static struct { uint64_t segs, adjusted, refusedSegs, refusedWrites; } gScissorS { 0, 0, 0, 0 };
// build 0.0.456 item 1 ('s fallback: "a small rung refusing COMMIT when !gXdBuild.mib"): switch 53,
// DEFAULT OFF. ON, the COMMIT gate's own appended rung (gfx_commit.h, N48_CM_MIB_REQUIRED) refuses any frame that
// is not a genuine two-head MIB frame (`gXdBuild.mib` 0, or `nib` < 2), so the one armed shot this switch guards
// can only ever land on a multi-IB frame. Writes no register, no page table and nothing of Apple's - the rung
// reads `c.mib`/`c.nib`, already gathered for every other purpose, plus this one flag. OFF (the default and boot
// value), `c.mib_req_switch` is 0 and the rung is unreachable, so the gate is 0.0.455's, dword for dword.
static volatile uint32_t gMibReqOn { 0u };
static struct { uint64_t asks; } gMibReqS { 0 };
// build 0.0.457 item 2 (: MIB-A1's two-head frames were refused at `target-in-vram` by the 64-item cap of
// the colour-target scan, not by any target): switch 54, DEFAULT OFF. ON, gfxsrc_decide_frame's scan examines every item
// of each IB up to the 512 the item array holds and every draw's colour target (gfx_capture_scan.h, n48_gcap_tv_ib /
// n48_gcap_cbt_ib / n48_gcap_tv_resolve), and anything it still cannot examine refuses exactly as the 64-item cap did
//. Writes no register, no page table and nothing of Apple's: it reads IB bodies already read, walks page tables
// through gfxc_page, and can only SET target_vram - except for the one frame shape whose sole refusal was the cap.
// OFF (the default and boot value) n48_gcap_tv_ib is 0.0.456's call and clause, dword for dword.
static volatile uint32_t gTvScanOn { 0u };
// build 0.0.472 item 6 (F4) — `vramSeen`: per-draw targets seen resolving into VRAM, counted WHETHER OR NOT N1
// (gXdTvramDrop) is on (n48_gcap_tv_resolve's own `vram_seen` out-param). `why[5]` (N48_TV_WHY_VRAM) only increments
// when N1 is OFF - it is the REFUSAL count, unchanged. `vramSeen` is the SEEN count, always live.
// `vramSeen` is uint32_t, matching n48_gcap_tv_resolve's own `vram_seen` out-param type (gfx_capture_scan.h) -
// declared separately from the `uint64_t` fields above so the base type is not silently applied to it too.
static struct { uint64_t frames, refused, why[7]; uint32_t vramSeen; } gTvS {};
static n48_gcap_cbt gTvCbt {};   // file scope (> 128 B): this runs deep in Apple's submit path, under gXdLock
// build 0.0.485 (an internal design note "The ledger wall (L1, L2)") — switch 58, DEFAULT OFF AND OFF AT BOOT.
// `58 | M << 8`: M 1 ON (= 314), M 2 OFF (= 570), bare `58` reads. Acts only while the descriptor path (10) is on. ON:
//   L1 - every judged frame also runs the per-draw colour-target pass (gfx_capture_scan.h n48_gcap_cbt_ib, into gLedCbt,
//        WHATEVER SWITCH 54 SAYS), and a frame the COMMIT gate answered yes for has each of those targets' base pages resolved
//        through its OWN vm (r5_resolve_cb: gfxc_page, the IB-end rows' walker) and appended to the page map its ledger feed
//        reads (gfx_desc_port.h n48_dl_pgx_extend, into gLedPgx) - so a surface written MID-IB carries its own page and can
//        prove a later read with the physical-page key (18) on. A page that does not resolve is fed as page 0 (unprovable);
//   L2 - gXdLed.replace: a committed re-feed of a (ctx, VA) in a different mode/page/size REPLACES the entry with the new
//        producer's values and token instead of dropping it (gfx_desc_port.h n48_dl_set).
// It writes no register, no page table and nothing of Apple's: it reads IB bodies already read, walks page tables through
// gfxc_page, and changes only what the ledger records. Throwing it moves the ledger's epoch, so no entry crosses the change.
// Joins the continuous mid-arm guard (n48_cm_cont_switch_refused) like 43-56. Both statics are > 128 B (off the stack).
static volatile uint32_t gLedMidOn { 0u };
// build 0.0.487 (an internal design note Q6/Q7, contract C3) — SWITCH 57, THE COMPUTE-N ELIDE. `57 | M << 8`: M 1 ON
// (= 313), M 2 OFF (= 569, the default and the boot value), bare `57` reads. ON, gfxsrc_policy hands every segment
// XLAT12_EXTRA_CS_ELIDE and gfxsrc_cs_is_n (THIS frame's own gathered programs: compute stage, BufferClear_CS's key, bytes
// ours), so xlat12 replaces a PROVEN compute clear N (P2-P5, xlat12_ib.h) by a same-length NOP; gXdBuild.csElided carries
// the frame's count to the commit path, where COMPUTE-ELIDE-R1 (gfx_commit.h) lets such a frame commit only with switch 42
// on ENFORCE and R1 clean. It writes no register, no page table and nothing of Apple's beyond the candidate the policy
// already builds. Joins the continuous mid-arm guard (n48_cm_cont_switch_refused) like 43-56 and 58.
static volatile uint32_t gCsElideOn { 0u };
static struct { uint64_t segsOn, seen, elided, refP2, refP3, refP4, refP5, frames, gated; } gCsElideS {};
// build 0.0.535 ( fix 1; xlat12_ib.h XLAT12_EXTRA_NCLEAR) — SWITCH 91, THE ZERO FILL IN PLACE OF N. `91 | M << 8`:
// M 1 ON (= 347), M 2 OFF (= 603, the default and the boot value), bare `91` reads. ON, and only with 57 ON and for a frame whose own
// binding is WindowServer's (gfxsrc_policy's `wsBound`), every segment carries XLAT12_EXTRA_NCLEAR: where 57 elides a proven N, xlat12
// writes CP DMA_DATA zero fills over exactly [CB_COLOR0_BASE, CB_COLOR0_DCC_BASE) of N's own colour target in N's own dwords, or
// keeps 57's NOP when it cannot prove the extent or the room. The kext then checks every translated segment that filled
// (nclear_seg_ok: the packets are exactly the recorded fills, and every 4 KiB page of each fill resolves to VRAM in THIS frame's
// VM) and refuses the segment otherwise. The frame still carries 57's elision count, so COMPUTE-ELIDE-R1 applies unchanged. It
// writes no register, no page table and nothing of Apple's beyond the candidate the policy already builds. Joins the continuous
// mid-arm guard like 42-90.
static volatile uint32_t gNclearOn { 0u };
static struct { uint64_t segsOn, filled, bytes, pkts, refExtent, refRoom, refRun, refBarrier, refMax, refused, pages, pagesBad;
                uint32_t lines; } gNclearS {};
// build 0.0.536 (; xlat12_ib.h XLAT12_EXTRA_RECT2D, gfx_rv92.h, gfx_commit.h N48_CM_RECT92_FMT) — SWITCH 92, RECTLIST
// CLEARS THAT CLEAR. `92 | M << 8`: M 1 ON (= 348), M 2 OFF (= 604, the default and the boot value), bare `92` reads. ON: every segment
// of a frame whose own binding is WindowServer's (gfxsrc_policy's `wsBound`, as 91) carries XLAT12_EXTRA_RECT2D, and the kext checks
// each translated one with xlat12_ib_rect2d_check (a failure refuses the segment VERIFY / XLAT12_R2D_BACKSTOP); the residency copy
// (Navi48AccelPeer.cpp shadercache_hit / ic_hit, through hw_rv92_on) writes the blob's v3 alternative of RectPosTexFast_VS. Both
// halves are needed. Joins the continuous mid-arm guard like 42-91. It writes no register, no page table and nothing
// of Apple's beyond the candidate the policy already builds and the image the residency copy already writes.
static volatile uint32_t gRect92On { 0u };
static struct { uint64_t segsOn, rect, written, restored, noroom, fallback, refused; } gRect92S {};
static uint64_t gRect92SubNew { 0ull }, gRect92SubNoAlt { 0ull };   // atomics: the copy threads count, the verb reads
bool hw_rv92_on() { return __atomic_load_n(&gRect92On, __ATOMIC_ACQUIRE) != 0u; }
void hw_rv92_note(uint32_t why)
{
    if (why == N48_RV92_NEW) __atomic_fetch_add(&gRect92SubNew, 1ull, __ATOMIC_RELAXED);
    else if (why == N48_RV92_NOALT) __atomic_fetch_add(&gRect92SubNoAlt, 1ull, __ATOMIC_RELAXED);
}
// The segment's accounting (every segment that carried the flag, refused or not) and, for a TRANSLATED one, the kext's own check of
// the whole candidate: RECT_2D only for RECTLIST draws, TRISTRIP (the profile's value) otherwise.
static __attribute__((noinline)) void rect92_seg(uint32_t *st, xlat12_draw_stats *ds, const uint32_t *out, uint32_t olen)
{
    gRect92S.rect += ds->r2d_rect; gRect92S.written += ds->r2d_written; gRect92S.restored += ds->r2d_restored;
    gRect92S.noroom += ds->r2d_noroom; gRect92S.fallback += ds->r2d_fallback;
    if (!*st && xlat12_ib_rect2d_check(out, olen, xlat12_ib_m2tri_profile()->gs_out_prim_type) != 0u) {
        *st = XLAT12_IB_ERR_VERIFY; ds->err_op = XLAT12_R2D_BACKSTOP; ds->err_reg = 0x30998u; gRect92S.refused++;
    }
}
// build 0.0.547 item 3 ( fix (3); gfx_rectfb105.h, xlat12_ib.h xlat12_ib_rectlist_draws) — SWITCH 105, A RECTLIST
// FALLBACK NEVER COMMITS AS A TRIANGLE. `gRectFbMode` is the switch's M (OFF at boot; written ONLY by `gfxneuter 105`, mid-arm
// guarded). Every flagged (92) segment whose flagged pass fell back is counted and its reason line printed (<= 8 per arm) in every
// mode; ON a TRANSLATED fallback carrying a draw with RECTLIST in force is refused here (VERIFY / XLAT12_RFB_REFUSED), after rect92's
// own backstop and before the copy guard, exactly as rect92_seg refuses. `gRectFbSeg[k]` marks this pass's kept RECTLIST fallbacks
// (zeroed at the top of every policy pass) so a COMMITTED frame carrying one is counted (rectfb_commit). It writes no register, no
// page table and nothing of Apple's.
static volatile uint32_t gRectFbMode { N48_RFB_M_OFF };
static n48_rfb_st gRectFbS {};
static uint8_t gRectFbSeg[N48_XV_MAX_SEGS];
static uint64_t gRectFbArm { ~0ull };
static uint32_t gRectFbArmLines { 0u };
static __attribute__((noinline)) void rectfb_seg(uint32_t k, uint32_t from, uint32_t *st, xlat12_draw_stats *ds, const uint32_t *out,
                                                 uint32_t olen)
{
    if (k < N48_XV_MAX_SEGS) gRectFbSeg[k] = 0u;
    if (!ds->r2d_fallback) return;
    const uint32_t fst = *st;
    uint32_t last = 0u;
    const uint32_t nrect = fst ? 0u : xlat12_ib_rectlist_draws(out, olen, &last);
    const uint32_t act = n48_rfb_seg(&gRectFbS, __atomic_load_n(&gRectFbMode, __ATOMIC_RELAXED), 1u, fst, nrect, last, ds->r2d_on_op);
    if (act == N48_RFB_A_REFUSE) { *st = XLAT12_IB_ERR_VERIFY; ds->err_op = XLAT12_RFB_REFUSED; ds->err_reg = 0x30908u; }
    else if ((act == N48_RFB_A_KEEP || act == N48_RFB_A_WOULD) && k < N48_XV_MAX_SEGS) gRectFbSeg[k] = 1u;
    if (gRectFbArm != gXdShot.armed_at_us) { gRectFbArm = gXdShot.armed_at_us; gRectFbArmLines = 0u; }
    // build 0.0.548 item C: the 8 reason lines are spent only on fallbacks that CARRY a RECTLIST draw (nrect > 0: the ones ON
    // refuses); a refused or RECTLIST-free fallback is still counted above, it just prints no line.
    if (nrect != 0u && gRectFbArmLines < N48_RFB_LINES_MAX) {
        gRectFbArmLines++;
        gRectFbS.lines++;
        HWLOG(N48_RFB_SEG_FMT, N48_RFB_SEG_ARGS(gXdC.judged + 1u, k, from, ds, fst, nrect, last, act));
    }
}
// A frame the COMMIT gate answered yes for: its kept RECTLIST fallbacks (OFF / SHADOW: each one a half-cleared rectangle).
static __attribute__((noinline)) void rectfb_commit()
{
    uint64_t c = 0ull;
    for (uint32_t k = 0; k < N48_XV_MAX_SEGS; k++) c += gRectFbSeg[k];
    if (c) { gRectFbS.committed_frames++; gRectFbS.committed_segs += c; }
}
static __attribute__((noinline)) void rfb_report(const char *how)
{
    HWLOG(N48_RFB_FMT, N48_RFB_ARGS(__atomic_load_n(&gRectFbMode, __ATOMIC_RELAXED), how, &gRectFbS));
    HWLOG(N48_RFB_FMT2, N48_RFB_ARGS2(&gRectFbS));
}
static void rfb_arm_stop() { rfb_report(" - CONTINUOUS STOP (counters since the verb)"); }
// build 0.0.537 (; xlat12_ib.h XLAT12_EXTRA_PWS, gfx_commit.h N48_CM_PWS93_FMT) — SWITCH 93, APPLE'S CB/DB BARRIER GETS
// ITS WAIT BACK ON GFX12. `93 | M << 8`: M 1 ON (= 349), M 2 OFF (= 605, the default and the boot value), bare `93` reads. ON: every
// segment of a frame whose own binding is WindowServer's (gfxsrc_policy's `wsBound`, as 91 and 92) and whose translation starts at a
// packet the CP runs (n48_mib_head_executes, or a segment that starts at its own head) carries XLAT12_EXTRA_PWS, and the kext checks
// each translated one with xlat12_ib_pws_check (a failure refuses the segment VERIFY / XLAT12_PWS_BACKSTOP). A segment behind Apple's
// NOP-disguised head is never flagged: its first ACQUIRE_MEM sits in the NOP's body, so a converted pair there would be half skipped
// by the CP (an acquire with no release). Joins the continuous mid-arm guard like 42-92. It writes no register, no page table and
// nothing of Apple's beyond the candidate the policy already builds.
static volatile uint32_t gPws93On { 0u };
static struct { uint64_t segsOn, headNotRun, seen, conv, noroom, tail, fallback, other, refused, commFrames, commWith, commConv, fence,
                slot, segLinesOver; } gPws93S {};   // build 0.0.539: slot (the slot reuse), segLinesOver (per-segment lines past the cap)
// build 0.0.540 item 5 (xlat12_ib.h XLAT12_EXTRA_TBLCACHE; the host Mac benchmark bench540) — SWITCH 97, THE VERIFIER'S TABLE CACHE.
// `97 | M << 8`: M 1 ON (= 353), M 2 OFF (= 609, the default and the boot value), bare `97` reads. ON: every segment gfxsrc_policy
// translates carries XLAT12_EXTRA_TBLCACHE, so xlat12's output verifier answers "is this gfx12 register in the table?" from a sorted
// cache built once instead of walking all 668 rows per register (the same answers; ~95% of the translator's host CPU time). Read ONCE
// per pass. Joins the continuous mid-arm guard like 42-96 (A/B between arms of one boot). It writes no register, no page table and
// nothing of Apple's; the translation's output is the same function ON or OFF.
static volatile uint32_t gTc97On { 0u };
static struct { uint64_t segsOn; } gTc97S {};
// fix round item 1 (review MUST-FIX, evidence): THE COMMITTED TALLY. Each segment's conversions as they stand in the FINAL candidate
// (set where the segment's final status is, gfxsrc_policy's `gXdBuild.seg[k].status = st;` - 0 unless it carried the flag and
// translated), zeroed at the top of every policy pass; summed into the committed tally only when the COMMIT gate answered yes for
// THIS frame (pws93_commit, right after gfxsrc_commit_try). The cumulative counters above include refused and uncommitted segments.
static uint16_t gPws93SegConv[N48_XV_MAX_SEGS];
// build 0.0.539 item 2 and FIX ROUND item 1 (; gfx_commit.h N48_PWS93_SEG_FMT): the per-segment conversion line of a
// SELECTED committed frame (n48_pws93_seg_pick: >= 2 IBs and >= 6 rows with a conversion; the first 16 such, then every 3rd, <= 48 per
// arm - gXdShot.armed_at_us), each row as k@head:conv with the head's dword in Apple's IB (gXdBuild.seg[k].head, set this pass for
// every row the loop reached; a row with a conversion was reached). `nib` is the frame's IB count. The text is file-scope (under
// gXdLock, like the tally).
static uint64_t gPws93SegArm = ~0ull;
static n48_pws93_sel gPws93Sel {};
static char gPws93SegTxt[N48_PWS93_SEG_TEXT];
static uint32_t gPws93SegHead[N48_XV_MAX_SEGS];
static __attribute__((noinline)) void pws93_commit(uint32_t nib)
{
    uint64_t c = 0ull;
    for (uint32_t k = 0; k < N48_XV_MAX_SEGS; k++) c += gPws93SegConv[k];   // every row: zeroed each pass, so a unit table is covered
    gPws93S.commFrames++; gPws93S.commConv += c;
    if (c) gPws93S.commWith++;
    if (gPws93SegArm != gXdShot.armed_at_us) {
        gPws93SegArm = gXdShot.armed_at_us; gPws93S.segLinesOver += gPws93Sel.notPrinted;
        gPws93Sel.admitted = 0u; gPws93Sel.lines = 0u; gPws93Sel.notPrinted = 0u;
    }
    uint32_t rows = 0u;
    for (uint32_t k = 0; k < N48_XV_MAX_SEGS; k++) {
        rows += gPws93SegConv[k] ? 1u : 0u;
        gPws93SegHead[k] = gPws93SegConv[k] ? gXdBuild.seg[k].head : 0u;
    }
    if (!n48_pws93_seg_pick(&gPws93Sel, nib, rows)) return;
    uint32_t omitted = 0u;
    (void)n48_pws93_segtext(gPws93SegTxt, (uint32_t)sizeof gPws93SegTxt, gPws93SegConv, gPws93SegHead, N48_XV_MAX_SEGS, &omitted);
    HWLOG(N48_PWS93_SEG_FMT, (unsigned long long)(gXdC.judged + 1u), gPws93Sel.lines, nib, gXdBuild.units ? "unit" : "segment",
          (unsigned long long)c, rows, gPws93SegTxt, omitted);
}
// The segment's accounting (every segment that carried the flag, refused or not) and, for a TRANSLATED one, the kext's own pairing
// check of the whole candidate.
static __attribute__((noinline)) void pws93_seg(uint32_t *st, xlat12_draw_stats *ds, const uint32_t *out, uint32_t olen)
{
    gPws93S.seen += ds->pws_seen; gPws93S.conv += ds->pws_conv; gPws93S.noroom += ds->pws_noroom; gPws93S.tail += ds->pws_tail;
    gPws93S.fallback += ds->pws_fallback; gPws93S.other += ds->pws_other; gPws93S.fence += ds->pws_fence;
    gPws93S.slot += ds->pws_slot;   // build 0.0.539: conversions that took Apple's disabled top-of-pipe wait slot
    if (!*st && xlat12_ib_pws_check(out, olen) != 0u) {
        *st = XLAT12_IB_ERR_VERIFY; ds->err_op = XLAT12_PWS_BACKSTOP; ds->err_reg = 0u; gPws93S.refused++;
    }
}
// Every byte of every recorded fill resolves, in THIS frame's own VM (`vm`: the page tables R1 walks), to VRAM - probed at the page
// table's own granularity (fix round (e), gfx_commit.h n48_nc_pages_walk): ONE probe per 64 KiB page where the L1 entry is itself the
// leaf, one per 4 KiB page under a sub-table. The probe is gfxc_page's own walk (root, L1 indexed by (va >> 16) & 0xfff, then the
// sub-table indexed by (va >> 12) & 0xf when bit 63 is clear) that also says which of the two it found; gfxc_page itself is unchanged.
// A fill past the XLAT12_NCLEAR_MAX recorded ones cannot be walked and refuses. 1 = every probe resolved to VRAM.
static uint32_t nclear_probe(void *ctx, uint64_t va, uint32_t *big)
{
    const GfxcVm &vm = *static_cast<const GfxcVm *>(ctx);
    *big = 0u;
    if (!vm.ok || va < vm.startVa) return 0u;
    uint32_t dw[2] = { 0, 0 };
    bool ok = false;
    const uint32_t rootIdx = (uint32_t)((va - vm.startVa) >> 28);
    if (rootIdx >= 512 || !navi48_vram_read_mm(vm.rootOff + (uint64_t)rootIdx * 8u, dw, 2)) return 0u;
    const uint64_t rootEnt = ((uint64_t)dw[1] << 32) | dw[0];
    if (!(rootEnt & 1ull)) return 0u;
    const uint64_t l1Base = vmib_to_vram_off(rootEnt & 0x0000FFFFFFFFF000ull, vm.fbStart, vm.vramSize, ok);
    if (!ok || !navi48_vram_read_mm(l1Base + ((va >> 16) & 0xfffull) * 8u, dw, 2)) return 0u;
    const uint64_t l1Ent = ((uint64_t)dw[1] << 32) | dw[0];
    if (!(l1Ent & 1ull)) return 0u;
    uint64_t leaf = l1Ent;
    if (!((l1Ent >> 63) & 1ull)) {
        const uint64_t subBase = vmib_to_vram_off(l1Ent & 0x0000FFFFFFFFFF80ull, vm.fbStart, vm.vramSize, ok);
        if (!ok || !navi48_vram_read_mm(subBase + ((va >> 12) & 0xfull) * 8u, dw, 2)) return 0u;
        leaf = ((uint64_t)dw[1] << 32) | dw[0];
    } else {
        *big = 1u;                                   // the L1 entry is the leaf: one 64 KiB mapping (gfxc_page's pageBase arithmetic)
    }
    if (!(leaf & 1ull)) return 0u;
    return ((leaf >> 1) & 1ull) ? 0u : 1u;          // system memory is refused: the target must be VRAM
}
static __attribute__((noinline)) uint32_t nclear_pages_ok(const GfxcVm &vm, const xlat12_draw_stats *ds)
{
    if (ds->nc_filled > XLAT12_NCLEAR_MAX) return 0u;
    for (uint32_t q = 0; q < ds->nc_filled; q++) {
        const uint64_t va = (uint64_t)ds->nc_va8[q] << 8;
        if (!n48_nc_pages_walk(&nclear_probe, const_cast<GfxcVm *>(&vm), va, ds->nc_len[q], &gNclearS.pages)) { gNclearS.pagesBad++; return 0u; }
    }
    return 1u;
}
// The segment's accounting and, for a TRANSLATED segment that filled, the kext's check (xlat12_ib_nclear_check over the candidate,
// then nclear_pages_ok); a failure refuses the segment XLAT12_IB_ERR_VERIFY / XLAT12_NCLEAR_BACKSTOP. The first
// N48_CM_NCLEAR_LINES fills of the boot are named.
static __attribute__((noinline)) void nclear_seg(const GfxcVm &vm, uint32_t k, uint32_t *st, xlat12_draw_stats *ds,
                                                 const uint32_t *out, uint32_t olen)
{
    gNclearS.filled += ds->nc_filled; gNclearS.bytes += ds->nc_bytes; gNclearS.pkts += ds->nc_pkts;
    gNclearS.refExtent += ds->nc_ref_extent; gNclearS.refRoom += ds->nc_ref_room; gNclearS.refRun += ds->nc_ref_run;
    gNclearS.refBarrier += ds->nc_ref_barrier; gNclearS.refMax += ds->nc_ref_max;   // fix round (a), (b)
    if (!ds->nc_filled) return;
    const uint32_t was = *st;
    if (!*st && (xlat12_ib_nclear_check(out, olen, ds) != 0u || !nclear_pages_ok(vm, ds))) {
        *st = XLAT12_IB_ERR_VERIFY; ds->err_op = XLAT12_NCLEAR_BACKSTOP; ds->err_reg = 0u; gNclearS.refused++;
    }
    for (uint32_t q = 0; q < ds->nc_filled && q < XLAT12_NCLEAR_MAX && gNclearS.lines < N48_CM_NCLEAR_LINES; q++) {
        gNclearS.lines++;
        const uint64_t va = (uint64_t)ds->nc_va8[q] << 8;
        HWLOG(N48_CM_NCLEAR_ONE_FMT, (unsigned long long)(gXdC.judged + 1u), k, (unsigned long long)va,
              (unsigned long long)(va + ds->nc_len[q]), ds->nc_len[q], (ds->nc_len[q] + XLAT12_NCLEAR_MAX_BYTES - 1u) / XLAT12_NCLEAR_MAX_BYTES,
              was ? "segment refused by the translator" : *st ? "REFUSED by the kext's check (packets or pages)" : "segment translated");
    }
}
// build 0.0.500 (an internal design note Q4; ) — SWITCH 66, THE DRAW ELIDE. `66 | M << 8`: M 1 (= 322)
// the U/Y rows (the clock composite), M 3 (= 834) the U/Y rows and the AO row (the login panel material), M 2 (= 578) OFF (the
// default and the boot value), bare `66` reads. The value is xlat12's row-class mask (n48_cm_de_rows_of). Latched ONCE per pass
// (gXdBuild.deRows at gfxsrc_policy's top); acts only inside the descriptor path's block and only while switch 60 (the DCC strip)
// is on (the U/Y rows require a stripped DCC record), where gfxsrc_policy hands every segment XLAT12_EXTRA_DRAW_ELIDE and the
// rows, so xlat12 replaces a table draw refused PROVENANCE on its last texture by a same-length NOP only for a policy row
// (xlat12_ib.h). gXdBuild.drawElided carries the frame's count to the commit path, where DRAW-ELIDE-R1 (gfx_commit.h) lets such a
// frame commit only with switch 42 on ENFORCE and R1 clean. It writes no register, no page table and nothing of Apple's beyond
// the candidate the policy already builds. Joins the continuous mid-arm guard (n48_cm_cont_switch_refused) like 42-65.
static volatile uint32_t gDrawElideOn { 0u };
// build 0.0.552 ( PLAN (2); gfx_bb552.h, xlat12_ib.h XLAT12_DE_CLASS_AN): SWITCH 110, THE AN ROW. Latched WITH 66's rows
// (n48_an110_rows: only while 66's rows are non-zero), so it rides 66's flag, 66's backstops and 66's DRAW-ELIDE-R1 rung unchanged.
// gAn110Mode is written ONLY by `gfxneuter 110`, which is refused while any arm stands. The counters are per boot, reset by the verb.
static volatile uint32_t gAn110Mode { N48_BB_OFF };
static struct { uint64_t segs, seen, elided, would, refWs, refCap; } gAn110S {};
static inline uint32_t an110_mode() { return __atomic_load_n(&gAn110Mode, __ATOMIC_RELAXED); }
// One translated segment's AN counts (read-only; gfxsrc_policy's flagged block). Noinline: the policy's frame does not carry it.
static __attribute__((noinline)) void an110_seg(const xlat12_draw_stats *ds, uint32_t rows)
{
    if (!ds || !(rows & (XLAT12_DE_CLASS_AN | XLAT12_DE_CLASS_AN_SHADOW))) return;
    gAn110S.segs++;
    gAn110S.seen += ds->de_an_seen; gAn110S.would += ds->de_an_would;
    gAn110S.refWs += ds->de_an_ref_ws; gAn110S.refCap += ds->de_an_ref_cap;
    for (uint32_t q = 0; q < ds->draw_elided && q < XLAT12_DRAW_ELIDE_MAX; q++) if (ds->de_row[q] == XLAT12_DE_ROW_AN) gAn110S.elided++;
}
static struct { uint64_t segsOn, seen, elided, notLast, notRow, noDcc, writeset, cap, backstop, frames, gated;
                uint32_t cNdw[4], cFnv[4]; uint64_t cN[4]; uint32_t lines; } gDrawElideS {};
// The not-row census (the usable-OS view: which programs the general predicate WOULD have elided): four (ndw, fnv) slots,
// counted; a fifth program is not recorded (the report says so only by the counts not summing to not-row).
static void drawelide_census(uint32_t ndw, uint32_t fnv)
{
    for (uint32_t q = 0; q < 4u; q++) {
        if (gDrawElideS.cN[q] && gDrawElideS.cNdw[q] == ndw && gDrawElideS.cFnv[q] == fnv) { gDrawElideS.cN[q]++; return; }
        if (!gDrawElideS.cN[q]) { gDrawElideS.cNdw[q] = ndw; gDrawElideS.cFnv[q] = fnv; gDrawElideS.cN[q] = 1u; return; }
    }
}
// P4's facts: the VA and scan stage of every program THIS frame's gather identified, parallel to f.pgm[0..f.npgm) (written
// beside each gfxsrc_identify in gfxsrc_decide_frame's item loop), and the frame whose pgm[] they describe. File scope
// (1 KiB), under gXdLock like the frame itself; entries at or past f.npgm are never read.
static struct GfxsrcCsN { const n48_xv_frame *f; uint64_t va[N48_XV_MAX_PGMS]; uint32_t stage[N48_XV_MAX_PGMS]; } gXdCsN {};
// xlat12's `ex->cs_is_n` (P4): gfx_commit.h's n48_cm_cs_is_n over the facts above. No read, no lock of its own.
static int gfxsrc_cs_is_n(void *ctx, uint64_t va)
{
    Pf540Scope pfs(N48_PF_T_CB_CSN);   // build 0.0.540 (switch 96, T4): one clock pair; OFF one load
    const GfxsrcCsN *c = static_cast<const GfxsrcCsN *>(ctx);
    if (!c || !c->f) return 0;
    return n48_cm_cs_is_n(c->f->pgm, c->va, c->stage, c->f->npgm, va) ? 1 : 0;
}
static n48_gcap_cbt gLedCbt {};  // the per-draw pass's frame state (file scope: 352 B), under gXdLock
static n48_dl_pgx gLedPgx {};    // the extended page map the feed reads (file scope: 648 B), under gXdLock
static struct { uint64_t frame; uint32_t why; } gTvFrame {};   // the judged frame 54 last ran for, and its N48_TV_WHY_* bits
// build 0.0.457 item 3: THE HONEST REHEARSAL's accounting (n48_cm_rehearse, gfxsrc_commit_try's dry
// branch). Counts every rehearsal and its answer; the WOULD line is capped (kXdRhLines, plus kXdRhMibLines two-head frames
// and kXdRhWouldLines WOULD-COMMIT answers past that cap, so a two-head frame judged late still gets a line).
static struct { uint64_t asks, by[N48_CM_RH_REASONS]; uint32_t lines, mibLines, wouldLines; } gXdRh {};
static constexpr uint32_t kXdRhLines = 16u, kXdRhMibLines = 16u, kXdRhWouldLines = 8u;
// build 0.0.480 (an internal design note Q11 C1-C5): switch 55, DEFAULT OFF. ON, gfxsrc_policy merges each
// CONTINUATION segment into the unit it continues (gfx_mib.h n48_mib_units, same IB only) and translates every unit of two
// or more constituents with XLAT12_EXTRA_UNIT (xlat12_ib.h: compaction, deferred records placed in the unit's own leftover
// or the frame pool, the inline invalidate, un-redirect, every HS pair, the constituent table). A single segment is handed
// over exactly as with 55 OFF. It writes no register, no page table and nothing of Apple's beyond the candidate the
// policy already builds: pool records go into NOP runs of units this same frame already translated, inside NOP bodies.
// All state is file-scope static (> 128 B each), under gXdLock like everything else gfxsrc_policy touches.
static volatile uint32_t gUnitsOn { 0u };
static struct { uint64_t passes, units, cons, ok, refused, placed, ownDw, poolDw, unredir, invInline, hs, feeds, undone,
                poolLost, poolRuns, suppressed; uint32_t lines; } gUnitS {};
// build 0.0.482 (item 3): set once, latched, when ANY pass this boot formed units (gfxsrc_units_form returned a
// nonzero unitMap) - never cleared, so the 0.0.446 aggregate `mibseg:` report lines can say "this boot's segment
// counts include at least one pass counted as units" even though the aggregate itself (gMibSeg) never distinguishes
// which pass a bucket came from. Under gXdLock like gUnitsOn, written only where unitMap itself is computed.
static volatile uint32_t gUnitsFormedBoot { 0u };
static constexpr uint32_t kUnitLines = 64u;   // unit480: per-unit lines per boot (N48_UNIT_FMT, under 491 bytes)
static xlat12_ib_segment gUnitSegs[N48_XV_MAX_SEGS];   // the segment stage's own answer, before units replace it
static uint32_t gUnitCFirst[N48_XV_MAX_SEGS], gUnitCCount[N48_XV_MAX_SEGS];
static xlat12_unit gUnitState;
static xlat12_pool gUnitPool;
// build 0.0.522 (notes/APPLE-DRIVER-VERDICT.md FIRST BUILD; gfx_spill.h): switch 76, THE KEXT SPILL TIER, DEFAULT OFF.
// `76 | M << 8`: M 1 ON (= 332), M 2 OFF (= 588, the default and the boot value), bare `76` reads and changes nothing, any other M
// is refused unchanged (st 11). Joins the continuous mid-arm guard (n48_cm_cont_switch_refused) like 42-75. ON at the COMMIT arm
// (`gfxneuter 4 | 1 << 8`), the arm reserves ONE row of N48_SP_SLICES x N48_SP_SLICE_DW dwords in the root[511] relocation arena
// (gfx_reloc.h's own n48_reloc_place, key N48_SP_KEY) and every judged frame of the arm takes one free slice as a SECOND pool
// (gUnitState.spill) that the translator tries LAST (xlat12_ib.c d_unit_finish / d_unit_pack). The records land in the host shadow
// gSpillShadow; gfxsrc_commit_try MM-writes the used dwords and reads them back BEFORE the IB write (a mismatch refuses the frame);
// the gate stamp tags the slice with the flight's seq, and only RETIRED / NOPED / a keystone refusal / a walk-refused NOT_RUN of
// the frame's own seq frees it (EXPIRED quarantines until disarm; a fence-less frame's slice is leaked and counted). It writes no
// register beyond the MM window's own index select, no page table and nothing of Apple's: only our own arena slice.
// All state is file-scope static (> 128 B), under gXdLock like the pool, except the hook's requests (gfx_spill.h n48_sp_request).
static volatile uint32_t gSpillOn { 0u };
static xlat12_pool gUnitSpill;
static uint32_t gSpillShadow[N48_SP_SLICE_DW];
static uint32_t gSpillBack[64];
static struct { uint64_t passes, offered, flushes, flushDw, writeFail, mismatch, badUsed, outside, refused, released, notLive,
                reserveFail, reserveOk, disarms, rowLost, frameMismatch; uint32_t lines; } gSpillS {};
static uint64_t gSpillFrame { 0ull };   // the judged frame (gXdC.judged + 1) whose pass took the BUILDING slice
// build 0.0.501 (an internal design note Q3 C3): switch 67, PACK, DEFAULT OFF. `67 | M << 8`: M 1 ON
// (= 323), M 2 OFF (= 579, the default and the boot value), bare `67` reads and changes nothing. Latched ONCE per pass into
// gUnitState.pack (the unit state's IN field) before the segment loop, so every unit AND switch 56's retry (the same
// gUnitState) see one answer. ON, a unit's deferred descriptor records go one PACKET3(NOP) per free run (xlat12_ib.c
// d_unit_pack); OFF, d_unit_finish's loop is unchanged. INERT without 55 (the translator reads it only under
// XLAT12_EXTRA_UNIT). It writes no register, no page table and nothing of Apple's: the records land where they did, in our
// own candidate's NOP runs. Counters over units/retried singles that translated with pack ON (gfxsrc_unit_after).
static volatile uint32_t gUnitPackOn { 0u };
static struct { uint64_t runs, recs, saved, exhausted; } gUnitPackS {};
// build 0.0.506 ( (1); gfx_unitdefer.h): switch 70, THE DEFERRED ROOM RETRY, DEFAULT OFF, REQUIRES 55. `70 | M << 8`:
// M 1 ON (= 326), M 2 OFF (= 582, the default and the boot value), bare `70` reads and changes nothing. Latched ONCE per pass
// (gUnitDefer.on, n48_mib_defer_begin at gfxsrc_policy's top). ON, a unit (or a switch-56 single retried through the unit path)
// that refuses IB_ERR_DESC / XLAT12_TDESC_NO_ROOM - and only that - is recorded with a snapshot of switch 45's frame-local list
// and the user-data carry as they stood BEFORE its first attempt, its bytes are put back (Apple's), nothing downstream sees that
// attempt, and after the frame's last unit it is translated ONCE more against its snapshot with the pool as it then is; that
// answer is its final status for the copy guard, the feeds, the fence, R1 and the gate. At most N48_MIB_DEFER_MAX per pass (past
// it the refusal stands). INERT without 55 (no unit table). It writes no register, no page table and nothing of Apple's.
// gUnitDefer is static, not stack (five list snapshots, ~17 KiB), under gXdLock like everything else gfxsrc_policy touches.
static volatile uint32_t gUnitDeferOn { 0u };
static n48_mib_defer gUnitDefer;
static struct { uint64_t passes, deferred, retried, ok, refused, stillRoom, capped, undone; } gUnitDeferS {};
// build 0.0.511 ( (IB0), (1); gfx_unitdefer.h THE ORDERING HOLE): switch 70 also defers a PROVENANCE-refused
// unit whose failed ask names a VA an EARLIER deferred unit of the frame writes, and hands each retry the earlier retries' new
// frame-local entries. No new switch: with 70 OFF (gUnitDefer.on 0) nothing below records or defers. The counts (bare `70`'s second
// line), and the per-deferral / per-retry lines, 16 per boot together.
static struct { uint64_t provDeferred, provCapped, provOk, provRefused, augmented, wallOver, askOver, addsOver; } gUnitDefer511 {};
static struct { uint64_t conflicts, droppedC2, killOver; } gUnitDefer512 {};   // build 0.0.512 (C1/C2): per-boot sums
static uint32_t gUnitDeferLines { 0u };
static uint32_t gUnitDeferAug { 0u };   // the current retry's entries from earlier retries (for its line)
// The ask callbacks' note (gfxsrc_desc_tiled_ok / gfxsrc_desc_dcc_ok answered 0): kept only while 70 is latched ON, in pass 0.
static void gfxsrc_defer_ask_failed(uint64_t va) { n48_mib_defer_ask_note(&gUnitDefer, va); }
// build 0.0.505 (an internal design note Q4): switch 69, THE CROSS-IB RULES, DEFAULT OFF, REQUIRES 36.
// `69 | M << 8`: M 1 the IB-0 disguise (= 325), M 2 the lead (= 581), M 3 both (= 837), M 0xFF OFF (= 65349, the default and
// the boot value), bare `69` reads and changes nothing. Latched ONCE per pass (gXdBuild.xib) at gfxsrc_policy's top and handed
// to gfx_mib.h's n48_mib_segment, which is 0.0.504's stage byte for byte at 0. INERT without 36 (the rules live only in the
// MIB segment stage). It writes no register, no page table and nothing of Apple's: it changes which rows the segment table
// holds (a lead starts AT its head, so the whole lead is translated) and the gate proves every lead (gfx_commit.h 0x0005xxxx).
// gXib is the `xib69:` census (gfx_mib.h n48_mib_xib), fed on EVERY MIB segment-stage run whatever M is; gXibSegs and
// gXibNseg are the predicate's scratch table (static, not stack: gfxsrc_policy is inlined into gfxsrc_decide_frame).
static volatile uint32_t gXibOn { 0u };
static n48_mib_xib gXib {};
static xlat12_ib_segment gXibSegs[N48_XV_MAX_SEGS];
static uint32_t gXibNseg[N48_XV_MAX_IBS];
static uint64_t gUnitFeedCtx;   // the dctxKey the per-constituent provenance feed records under (this pass's)
// build 0.0.481 ( verdict (D)): switch 56, DEFAULT OFF, REQUIRES 55. ON (with 55 ON), a SINGLE segment of
// this pass's unit table whose translation refused for ROOM (0xF8 / 0xFC) is translated once more through the unit path
// (gfx_mib.h n48_mib_retry_wanted / n48_mib_retry_single: compaction, deferred records, the frame pool, a sentinel proof
// that the retry rewrote every dword). With 55 OFF it is INERT (no unit table is ever formed) and `retry481:` says so.
// Counters: retries asked, inputs holding the sentinel (not retried), retries translated / refused by the translator /
// refused because a sentinel survived, retried singles refused LATER (the copy guard; their pool records undone), the
// pool dwords that undo restored, and the placements of the translated ones.
static volatile uint32_t gRetryOn { 0u };
static struct { uint64_t asked, sentinelIn, ok, refused, sentinelLeft, laterRefused, undone, placed, ownDw, poolDw; } gRetryS {};
// C2's per-constituent callback (design Q4): the translator hands over ONE finished constituent's output when it reaches
// the next constituent's head, and this feeds switch 45's frame-local list through the SAME n48_dl_from_output the
// per-segment feed uses - so a later constituent's ask can be vouched for by an earlier one, exactly as between
// separately translated segments, and never by itself or by anything after it.
static void gfxsrc_unit_cons_feed(void *ctx, const uint32_t *out, uint32_t n)
{
    const uint64_t key = ctx ? *(const uint64_t *)ctx : 0ull;
    gXdFrameLocalS.vouched += n48_dl_from_output(&gXdFrameLocal, key, out, n, nullptr);
    gUnitS.feeds++;
}

// =====================================================================================================================
// 0.0.390 — PER-CONSUMER POSITIVE PROVENANCE. `accel gfxneuter 28 | M << 8` — M 1 ON, M 2 OFF, `28` alone
// reads it. OFF BY DEFAULT AND OFF AT BOOT; 17..27 are taken, so 28 is the next free selector (: "28 free,
// CONFIRMED", and this file's own chain confirms it again).
//
// WHAT IT CHANGES, IN ONE SENTENCE: while it is ON, the COMMIT gate's dependency rung asks whether every input THIS
// consumer reads is proven and every neutered frame since the arm has a known write-set, INSTEAD of asking whether any
// submission anywhere dropped a write. Every rule lives in gfx_dep.h (pure, host-tested with planted defects); this file
// only gathers.
//
// WHAT IT DOES **NOT** DO. It writes no register, no page, no IB and no packet. It does not change one translated dword
// — the translator's new fields are an EXPORT and no output depends on them. It does not clear the VM-fault latch, does
// not touch the budget ceiling, and does not raise any rung's threshold: both new conditions refuse at a count of ONE.
//
// OFF, AND THIS IS THE PROPERTY THE BUILD IS PROVED ON: the arm-scoped witness is never fed, the neutered-frame ring is
// never noted, the consumer is never enumerated, `n48_dep_fill` leaves `consumer_enumerated` 0 and `n48_dep_check` runs
// 0.0.389's `source_neuters` rung. The hot path gains two predicated blocks, each behind one volatile load.
static volatile uint32_t gXpOn { 0u };
// The TRANSLATOR HALF of the consumer, captured in gfxsrc_policy from the segment's own xlat12_draw_stats and completed
// at the gate with the page walk. Declared here because gfxsrc_policy is below and writes it.
static n48_cp_consumer gXpIn {};
static uint64_t gXpInFrame { 0 };      // the judged frame gXpIn belongs to: a stale list must never be read as this one's
// 0.0.421 (MIB-COMMIT H4) — THE FRAME'S ACCUMULATED READ-SET. gXpIn is one SEGMENT's list (the builder
// rewrites it at every segment); this is the UNION the gate must judge, built by n48_cp_merge_consumer from every
// segment the policy translated. It is re-zeroed at the TOP of gfxsrc_policy (only while `gXpOn`), so it can never
// carry a previous frame's inputs, and the gate reads it under the SAME gXpInFrame freshness guard gXpIn used. On a
// one-segment frame the union is field-for-field gXpIn, so 0.0.420's decision is unchanged (gfx_dep_test.cpp proves
// it and plants the last-segment-only break). OFF, it is never written and never read.
static n48_cp_consumer gXpAcc {};
// D4' (an internal design note, an internal design note Q5) — `accel gfxneuter 40 | M<<8` (M 1 ON = 296, M 0xFF
// OFF = 65320, bare `40` reads). OFF BY DEFAULT AND OFF AT BOOT. ON is refused unless `gXpOn` (28) and `gR5On` (30)
// are ALREADY on - see the verb site. Exactly the gXpIn/gXpInFrame/gXpAcc arrangement above, widened to the D4'
// consumer: `gXpInD4` is ONE segment's read-set, `gXpAccD4` the frame's deduped union (gfx_cp_build.h's
// n48_cp_merge_dedup), `gXpInFrameD4` the freshness stamp. File-scope statics, never stack locals - D4-PRIME item I
// (the stack-frame budget) is why: n48_cp_consumer_d4 is far larger than n48_cp_consumer (16/64 vs 4/16 entries).
static volatile uint32_t gD4On { 0u };
static n48_cp_consumer_d4 gXpInD4 {};
static uint64_t gXpInFrameD4 { 0 };
static n48_cp_consumer_d4 gXpAccD4 {};
// D8 (D4-PRIME-FIXES.md item 8,  (B)) — READ ONCE PER PASS. `gD4On` is a `volatile` the verb thread can
// change at any instant; through 0.0.440 gfxsrc_cprov_eval read it directly at ITS OWN point in the frame, which
// could differ from what gfxsrc_policy read when it decided whether to build gXpAccD4 for this SAME frame - a race
// that could route on a MIX of two different instants' switch state. `gXpD4Frame` is latched ONCE, at the top of
// gfxsrc_policy (`d4 = gXpOn && gD4On`), and cprov_eval reads the LATCHED value keyed to THIS frame's own judged
// ordinal - the same freshness discipline `gXpInFrameD4` already uses.
static struct { uint64_t judged; uint32_t d4; uint32_t fold; } gXpD4Frame {};
// build 0.0.494 — SWITCH 61, THE D4' IMAGE-UNION FOLD AND THE OVERFLOW ATTRIBUTION. `accel gfxneuter
// 61 | M << 8`: M 1 ON (= 317), M 2 OFF (= 573, the default and the boot value), bare `61` reads. ON is refused unless 28,
// 30 and 40 are all ON (see the verb site). The pass reads it ONLY through `gXpD4Frame.fold`, latched once at
// gfxsrc_policy's top beside `.d4` (and ANDed with it, so 40 OFF makes 61 inert); nothing reads the live switch in the
// merge or the judge. `gXpD4FoldN` is THIS frame's folded-entry count, zeroed with gXpAccD4 at the same frame boundary
// and read by cprov_eval only under gXpAccD4's own freshness stamp (gXpInFrameD4).
static volatile uint32_t gD4FoldOn { 0u };
static uint32_t gXpD4FoldN { 0u };
// The D4' fallback's own tallies, read by the `d4:` report line (D4-PRIME item J). `declRow`/`declOverflow` split
// `over` by cause: a draw's program had no admitted row (or its proof bits did not admit it) vs. a list that did not
// fit this or xlat12's own storage. `evalUs` is the dep-rung timer: time spent inside n48_cp_eval_hz_d4 itself.
static struct {
    uint64_t asks, enumerated;
    uint64_t clause[N48_CP_REASONS];
    uint64_t declRow, declOverflow;
    uint64_t declDispatch;   // D7 (D4-PRIME-FIXES.md item 7): rows declined for the DISPATCH cause (rs_decl_why)
    uint64_t declConverted;  // D4-PRIME-FIXES.md item 3(c): rows declined for the CONVERTED cause (rs_decl_why)
    uint64_t evalUs;
    uint64_t frameLines;                  /* the capped `d4f:` per-frame line (D4-PRIME item J: first 16 frames per boot) */
    uint64_t foldDup, foldCompleted;      /* build 0.0.494: image entries folded in judged frames; judged unions
                                           * that are complete ONLY because of the fold (n + folded > 16, not over) */
    n48_cp_d4_state st;   // D5 (D4-PRIME-FIXES.md item 5): lastEnum/lastClause/lastUnproven, reset EVERY frame by
                          // n48_cp_d4_frame_begin (gfxsrc_cprov_eval's own top) - isolated from the counters above,
                          // which stay boot-cumulative and must never be touched by that per-frame reset.
} gXpD4 {};

// R1 (an internal design note Q2) — THE MEMORY-DESTINATION RUNG. `accel gfxneuter 42 | M<<8`: M 1
// ENFORCE (= 298), M 3 SHADOW (= 810, count only, never refuses), M 0xFF OFF (= 65322, the default and boot value),
// bare `42` reads. Switch 40 (D4') is 0.0.439's; 41 is RESERVED for C5 (an internal design note) - not taken
// here. Re-censused against this chain at HEAD: 1..40 taken, 41/42 free.
//
// THE ARM-VERB REFUSAL (owed since 0.0.440) IS BUILT IN 0.0.490, in the reviewer's corrected form rather
// than R1-MEMDST.md Q2's first suggestion: a ONE-SHOT arm is refused while 42 is ENFORCE and 13 is ON, and ENFORCE is
// refused while a one-shot arm stands with 13 ON (gfx_commit.h n48_cm_arm_enforce_hl_refused, called by `gfxneuter 4` and
// `gfxneuter 42`); 42 also joins the continuous mid-arm guard.
static volatile uint32_t gMdMode { 0u };   // 0 OFF, 1 ENFORCE, 2 SHADOW (the internal encoding; the verb's M is 1/3/0xFF)
enum { N48_MD_MODE_OFF = 0u, N48_MD_MODE_ENFORCE = 1u, N48_MD_MODE_SHADOW = 2u };
// R1-MEMDST.md item D — NOT-WRITABLE. PTEFlags::WRITEABLE (src/navi48-bringup/src/amd/amdgpu_ip.h:306, `1ULL << 6`,
// sourced from upstream drivers/gpu/drm/amd/amdgpu/amdgpu_vm.h) and a PTE this project's own notes measured back
// off real hardware (notes/APPLE-DRIVER-VERDICT.md ~L3711: `0x808000071ff2c077` decodes to exactly
// VALID|SYSTEM|SNOOPED|EXECUTABLE|READABLE|WRITEABLE) both point at bit 6 - but both are OUR OWN written PTEs, and
// this rung would be the FIRST place anything reads the bit off a leaf WE did not write (Apple's own). That gap is
// real enough that this stays 0: NOT-WRITABLE is COUNTED (gMemDst.notWritable below) but NEVER REFUSES, even under
// ENFORCE, until a real leaf confirms it. Never guess a bit.
static const uint32_t kMdNotWritableConfirmed = 0u;
// The boot-level report's own tallies, read by the `memdst42:` line (item E). `clause[]` is n48_md_judge's own
// tally (every frame the rung actually judged, ENFORCE or SHADOW); `pagesWalked` counts gfxc_page calls this rung
// made; `fencesExempted` counts ORIGIN passes granted by the fence828 identity rather than a byte match;
// `shadowBad` counts SHADOW frames that would have refused under ENFORCE (never gates); `evalUs` is the per-pass
// timer (item E's 0.5 ms falsifier).
static struct {
    uint64_t asks, judged;
    uint64_t clause[N48_MD_REASONS];
    uint64_t pagesWalked, fencesExempted, shadowBad;
    uint64_t evalUs;
    uint32_t lastClause; uint64_t lastDetail;
    uint64_t notWritable;   // R6: real, counted-only (kMdNotWritableConfirmed is 0, so never refuses)
} gMemDst {};
// R9 ( (B); renamed at reviewer item 8, 0.0.442, review of 0.0.441 - "plane" was every single-IB
// ENCODER-shaped frame, never specifically a plane commit) — PER-CLASS COUNTERS for the `memdst42c:` line.
// producer = the HEADLESS 1456-dword shape; composite = a multi-IB (nib >= 2) frame; single-IB = every OTHER
// single-IB GPUPass/ENCODER-shaped frame (planes, fills, anything else the ENCODER recogniser shapes as one IB);
// other = anything else.
enum { N48_MD_CLASS_PRODUCER = 0, N48_MD_CLASS_COMPOSITE, N48_MD_CLASS_SINGLE_IB, N48_MD_CLASS_OTHER, N48_MD_CLASS_N };
static struct {
    uint64_t scanned, packets, waits, writes, clean, refuse;
} gMemDstClass[N48_MD_CLASS_N] {};
// 0.0.406 — THE INPUT-FREE FILL'S OWN THREE FACTS, recorded per segment and consumed AFTER the segment
// loop because the identity (`gXdBuild.fill`, `gXdBuild.nseg`) is only final then. `gXdFillPtrVa` is the in-force PS_2/3
// colour pointer VA, recorded ONLY when the retarget wrote it (`ds.fill_color_retargeted`), so it is our arena VA;
// without a named VA the builder declines and the fill stays on 0.0.389's path. Reset on every frame in gfxsrc_policy.
static uint64_t gXdFillPtrVa { 0ull };
static uint32_t gXdFillHasTable { 0u };
static uint32_t gXdFillNImg { 0u };
