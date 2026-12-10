// ahh_vm_context_hooks.inc — part of AppleHardwareHook.cpp: the VM context hooks: slots 40 / 41 (observe only), the context latch (hook_createVMContext), unmapVA (slot 37, the withdrawal point, with the switch 79 map / unmap rings and the marker window) and mapVA (slot 36, the arm point).
// ---------------------------------------------------------------------------
// VMM slots 40/41 in OBSERVE-ONLY mode. MILESTONE 3 step 4: the
// read-only boot notes/an internal review note.1 requires BEFORE increment
// (iii)'s single 8-byte root PDE write.
//
// *** THESE HOOKS WRITE NOTHING, ANYWHERE. *** Each calls Apple's function and
// records what it saw. No register, no page table and no Apple object is
// modified, and nothing here arms anything.
//
// Why the pair exists. The review's identity guards G1/G2 want the root
// page-table address read out of the context object that OWNS it, rather than
// inferred from a CONTEXT2 BASE write seen in ring memory - r80 measured the
// register going stale while the memory did not, which is exactly how a
// write lands in a page that has changed owner.
//
// *** ONE CORRECTION TO THE REVIEW, made from the binary rather than by
// spending a boot on it. *** an internal review note.2 says the slot-40 hook
// should "call Apple's, get ctx, read *(uint64_t*)(ctx+0x98+0x20) = the
// authoritative root address". It is the right field and the WRONG MOMENT: at
// slot-40 return that field is always zero, because AMDHWVMContext::init
// @0xbe11384 ends by zeroing the whole AMD_VMPT_CTL -
//
//     be113ea: 4c 89 63 28            movq %r12, 0x28(%rbx)   ; ctx->0x28 = the task
//     be11436: 31 c0                  xorl %eax, %eax
//     be11438: 48 89 83 98 00 00 00   movq %rax, 0x98(%rbx)
//     be1143f / be11446 / be1144d:    ... 0xa0, 0xa8, 0xb0 ...
//     be11454: 48 89 83 b8 00 00 00   movq %rax, 0xb8(%rbx)   ; <- 0x98 + 0x20
//
// - and the root block is allocated LAZILY on the first mapVA. mapVMPT
// @0xbe1189c tests the level entry's block address (`be1193f: cmpq $0x0,
// 0x20(%r12,%rax)`, entries 64 bytes apart) and only then allocates; allocVMBlock
// @0xbe1413c returns whether that same field became non-zero (`be141e3: cmpq
// $0x0, 0x20(%rbx)` then `setne`). A hook that read the field once at slot-40
// return would therefore record 0 for every context and settle nothing.
//
// So the instrument samples the field at THREE moments: at create (PREDICTED
// zero, and kept precisely so that prediction is tested rather than assumed),
// ON DEMAND from the `vmctx` verb while a client is alive - which is the
// measurement the review actually wants, and the only one comparable with
// vmroots' SDMA-derived root - and at release, before delegating to Apple.
//
// Rule 35 ("never dereference a CPU pointer Apple passes through the TTL unless
// we mapped it") governs the read. It is honoured by construction: ctx is read
// ONLY between slot 40 and slot 41 for that same ctx, only while our own record
// says the context is live, and only behind an identity check - ctx must still
// be a kernel address, its vtable must still be the pointer we saw at create,
// and ctx->0x28 must still be the task we recorded. AMDHWVMContext is 0x158
// bytes, so +0x98+0x20 = 0xb8 is well inside the object.

struct VmCtxObs {
    void    *ctx;
    void    *task;
    void    *vt;             // ctx's vtable at create — half of the identity check
    uint64_t rootAtCreate;   // PREDICTED 0, see above
    uint64_t rootAtRelease;
    uint32_t seq;            // creation order, so the log can be read as a sequence
    uint32_t state;          // 0 free, 1 live, 2 released
    uint32_t relSeq;         // WHICH release this was (gVmCtxReleases at slot 41)
    uint32_t createsAtRelease; // gVmCtxCreates at that instant — the ORDERING record
    // The teardown withdrawal and the root write, per context.
    void    *vtPatched;       // the vtable COPY we installed on this object, or null
    uint64_t rootWritten;     // the EXACT entry we wrote into root[511]; 0 = we wrote none
    uint64_t rootPageAtWrite; // the root page we wrote it into, cached at write time
    uint32_t wrote;           // 1 once the write landed for this context
    uint32_t withdrawn;       // 1 once the teardown hook withdrew it (idempotent)
    uint32_t unmapFires;      // how many times unmapVA (slot 37) fired for this context
    uint32_t mapFires;        // How many times mapVA (slot 36) fired for it
    int      pid;             // The process whose thread created it (createVMContext runs there)
    char     pname[20];
    // (review change 3) THE BLOCK-CLEAR WITNESS, recorded by the mapVA hook
    // at the instant this context's root page APPEARED (ctx+0x98+0x20 zero -> non-zero):
    // the page, and root[0] as it read then. rootwrite_guard_check's G5 requires root[0]
    // to have been ZERO then and to be a live arena PDE now; only the PTEPDE that follows
    // Apple's deferred clearWithDMA writes root[0], so that pair means the clear is behind
    // us. Recorded for EVERY transition, independent of whether an arm is attempted.
    uint32_t xSeen;           // a transition was observed for this record
    uint32_t xEnt0Read;       // and root[0] was read at it (0 = the MM window refused)
    uint64_t xRoot;           // the root page that appeared
    uint64_t xEnt0;           // root[0] at that instant
    // WHOSE TLB WAS INVALIDATED FOR THE ENTRY CURRENTLY STANDING, AND WHETHER IT
    // ACKNOWLEDGED. Every path that puts our entry into root[511] writes this pair (rootwrite_arm_context
    // and hook_unmapVA's re-arm); the withdrawal clears the ack because nothing of ours is standing. ZERO
    // IN EITHER FIELD MEANS NOT KNOWN, and every reader must treat not-known as NOT ACKNOWLEDGED - the
    // fail-closed direction, and the same rule gfx_keystone.h applies to a walk bit that never got set.
    // The pair exists because the two readers both need it and neither can reconstruct it: the keystone's
    // idempotent (ALREADY) path performs no invalidate of its own, and hook_unmapVA's withdraw/re-arm runs
    // in a different call with no RootArmExtra in hand.
    uint32_t tlbVmidAtWrite;  // the VMID passed to navi48_gmc_flush_tlb_vmid for the standing entry
    uint32_t tlbAckAtWrite;   // 1 iff that invalidate returned true (its engine-17 ACK bit was observed)
    // THE DEFERRED WITHDRAWAL. A withdrawal REQUESTED by an unmapVA that arrived while a
    // committed frame was in flight, and not yet performed. It is a REQUEST, not a state of the page: root[511]
    // still holds our entry while this is 1, which is the whole point. Cleared the moment the request is applied,
    // and also when the record is retired because Apple freed the page under a deferral. All four are written and
    // read ONLY from hook_unmapVA, on whatever thread the unmap arrived on, and they never gate a write on their
    // own: `rootwrite_withdraw_check` still authorises every clear, exactly as it did in 0.0.383.
    uint32_t ksDeferPending;  // 1 = a withdrawal is owed for this context
    uint32_t ksDeferFires;    // how many unmap fires were deferred since the request was recorded
    uint32_t ksDeferAtFire;   // the fire number (e->unmapFires) at which the FIRST deferral was recorded
    uint64_t ksDeferAtUs;     // the flight's start stamp at that instant, for the time-in-flight arithmetic
    // (KEYSTONE-A-PRIME) THE PER-CONTEXT "AN UNMAP THAT DID NOT DECIDE DEFER" MARKER. hook_unmapVA
    // increments it at ENTRY, before it reads the flight ring (C5 part 1, gKsRing) or decides anything. A call that
    // decides DEFER clears NOTHING, so
    // it RELEASES it at once (n48_ks_withdraw_hold == 0); every other call holds it and releases it on its one exit,
    // after its withdraw/re-arm/free/refusal branch. The COMMIT-time keystone REFUSES while it is NON-ZERO (no write, no
    // wait) and RE-READS it, with root[511], AFTER its four walks.: arm26's keystone ran while hook_unmapVA was
    // inside a withdrawal, so a write there would leave our PDE in Apple's table during Apple's own unmapVA. Accessed
    // only with __ATOMIC_SEQ_CST.
    // (E4) a COUNTER, not a flag — two overlapping unmaps of one context must both be visible, so the first to
    // finish leaves it non-zero while the second is still in its window. The decrement is saturating (never below zero).
    uint32_t ksWithdrawing;
};
// Widened for the TWO-CLIENT observe boot. One Metal client used
// SIX of these in r84/r85 and released none of them, so a second client could
// overflow a 16-entry table and lose exactly the context the boot exists to watch;
// a released entry is never reclaimed either (state stays 2 on purpose, so the
// history survives). 48 slots and a 32-line log cap cost ~2 KiB of static data and
// a few log lines. gVmCtxOverflow still reports the truth if even this is too small.
static constexpr unsigned kVmCtxSlots  = 48;
static constexpr unsigned kVmCtxLogCap = 32;
static VmCtxObs gVmCtx[kVmCtxSlots] {};
static uint32_t gVmCtxCreates   { 0 };
static uint32_t gVmCtxReleases  { 0 };
static uint32_t gVmCtxOverflow  { 0 };   // contexts seen past kVmCtxSlots
static uint32_t gVmCtxNonZeroAtCreate { 0 };   // the count that would FALSIFY the correction
static bool     gVmCtxHooked    { false };
static bool     gVmCtxGeomBad   { false };
static void    *gOrigCreateVMContext  { nullptr };
static void    *gOrigReleaseVMContext { nullptr };

// ---------------------------------------------------------------------------------------------------------------------
// THE CONTEXT LATCH (notes/M4-BOOT-RACE.md (d), notes/M4-CONTEXT-LATCH.md; the policy is ctx_latch.h, host-tested).
// ---------------------------------------------------------------------------------------------------------------------
// hook_createVMContext is the door every client passes before it can map or submit anything. With navi48-boot-chain bit 5
// the door is CLOSED from the moment the mode is configured (kext start, or `accel bootchain` before `fire`) and OPENS only
// at the chain's end, on one sample in which the SDMA drain, the render drain, the source hook and the ring neuter all
// report themselves live (latch_live_mask, below the source hook). A client that arrives while it is closed sleeps on
// gLatchLock until one BOOT-WIDE deadline (the first waiter anchors it, kLatchBoundNs later) and is then PARKED - never
// handed NULL, which panics in AMDAccelTask::free (see hook_createVMContext) - until an open admits it. kernel_task (pid 0)
// passes in every state: Apple's own start
// creates the kernel's context before accelerator-started (hp1/hp2 driverlog 1811 < 2043), i.e. before this chain exists.
//
// WHAT THE WAITING THREAD HOLDS (M4-CONTEXT-LATCH.md section 3, CONFIRMED by disassembly): it is inside
// IOAccelSharedUserClient2::start, which took the accelerator's main mutex (lck_mtx_lock(accel->0x88) at 0x145ad07d) and
// holds it across sharedStart -> createShared -> IOAccelShared2::init -> createUserGPUTask -> AMDAccelTask::init -> here.
// The chain never takes that mutex directly (the census in section 3). The deadline cannot BREAK a deadlock here - the only
// safe refusal at this door is parking - but its timeout line reports whether the chain moved while this thread waited
// (gChainProgress), so a deadlock is named, not guessed.
static constexpr uint64_t kLatchBoundNs = 30ull * 1000ull * 1000ull * 1000ull;   // 30 s: ~3x the chain's 10.3 s, 1/4 of watchdogd's 120 s
static n48_latch          gLatch {};           // zero-initialised = CLOSED and NOT enforced (0.0.360 behaviour)
static IOLock            *gLatchLock { nullptr };
static volatile uint32_t  gChainProgress { 0 };   // bumped by every boot-chain log line (CHAINLOG)
static constexpr unsigned kLatchPids = 12;
static struct {
    uint64_t passOff, admitted, bypassed, waited, refusedFailed, refusedTimeout, refusedIntr;
    uint64_t maxWaitUs, userSubsBeforeOpen, deadlockSuspected, openAtUs, logLines;
} gLatchStats {};
static struct { int pid; char name[20]; uint32_t waited, admitted, refused; uint64_t waitUs; } gLatchPid[kLatchPids] {};

static uint64_t latch_now_us() {
    uint64_t t = 0, ns = 0;
    clock_get_uptime(&t);
    absolutetime_to_nanoseconds(t, &ns);
    return ns / 1000ull;
}

// Every boot-chain line carries mach uptime in microseconds, stamped where it is written (the eleventh way to be wrong:
// dating an event by when an instrument noticed it).
#define CHAINLOG(fmt, ...) do { gChainProgress++; const uint64_t _cl_t = latch_now_us(); \
    HWLOG("boot-chain: [up %llu.%06llu s] " fmt, _cl_t / 1000000ull, _cl_t % 1000000ull, ##__VA_ARGS__); } while (0)

static void latch_note_pid(int pid, const char *nm, uint32_t d, bool waited, uint64_t waitUs) {
    for (unsigned i = 0; i < kLatchPids; i++) {
        if (gLatchPid[i].pid != pid && gLatchPid[i].name[0]) continue;
        if (!gLatchPid[i].name[0]) {
            gLatchPid[i].pid = pid;
            strlcpy(gLatchPid[i].name, nm[0] ? nm : "?", sizeof(gLatchPid[i].name));
        }
        if (waited) { gLatchPid[i].waited++; gLatchPid[i].waitUs += waitUs; }
        if (n48_latch_calls_apple(d)) gLatchPid[i].admitted++; else gLatchPid[i].refused++;
        return;
    }
}

// The gate for one createVMContext call, on the caller's own thread. It RETURNS ONLY TO CALL APPLE: PASS_OFF, ADMIT or
// BYPASS. A client the latch does not admit WAITS to the boot-wide deadline and is then PARKED - it keeps sleeping in 10 s
// slices and decides again - because a NULL context panics the kernel (AMDAccelTask::free 0xbdf576c dereferences
// this->0x10, which IOAccelTask::init writes only after a context exists; ctx_latch.h, M4-CONTEXT-LATCH.md section 3). A
// parked client is admitted if a slow chain opens the latch later; a FAILED latch parks it until the boot ends.
static void latch_gate(void *task) {
    if (!gLatch.enforced) { gLatchStats.passOff++; return; }   // set once before `fire`; never cleared after
    const int pid = proc_selfpid();
    const uint32_t who = pid == 0 ? N48_LC_KERNEL : N48_LC_CLIENT;   // IDENTITY: the calling proc, never the time
    char nm[32] = { 0 };
    proc_selfname(nm, (int)sizeof(nm));
    const uint64_t t0 = latch_now_us();
    const uint32_t prog0 = gChainProgress;
    uint32_t d = N48_LD_REFUSE_FAILED, st = N48_LATCH_FAILED, parkSlices = 0;
    bool waited = false, parked = false;
    if (who == N48_LC_KERNEL && !gLatchLock) { d = N48_LD_BYPASS; st = gLatch.state; }
    else if (!gLatchLock) {
        // Configure could not allocate the lock (latch FAILED at configure): nothing can wake anyone, so the client parks on
        // plain sleeps. It never calls Apple.
        for (;;) {
            if (!parked) {
                parked = true;
                HWLOG("ctx-latch: pid %d (%s) PARKED (no latch lock: FAILED at configure) - it will never call Apple this boot",
                      pid, nm);
            }
            IOSleep(10000);
        }
    } else {
        int wr = THREAD_AWAKENED;
        IOLockLock(gLatchLock);
        for (;;) {
            uint64_t now = 0;
            clock_get_uptime(&now);
            d = n48_latch_decide(&gLatch, who, now, wr == THREAD_INTERRUPTED ? 1u : 0u);
            const uint32_t act = n48_latch_action(d);
            if (act == N48_LA_CALL_APPLE) break;
            if (act == N48_LA_SLEEP_TO_DEADLINE) {
                if (!waited) {
                    waited = true;
                    gLatchStats.waited++;
                    uint64_t dns = 0;
                    absolutetime_to_nanoseconds(gLatch.deadline, &dns);
                    HWLOG("ctx-latch: [up %llu.%06llu s] pid %d (%s) WAITS in createVMContext (task %p) - the latch is CLOSED; "
                          "boot-wide deadline at up %llu.%06llu s. It holds no context, so it has submitted nothing and Apple "
                          "holds no stamp of it.", t0 / 1000000ull, t0 % 1000000ull, pid, nm, task,
                          dns / 1000000000ull, (dns / 1000ull) % 1000000ull);
                }
                // THREAD_UNINT, as Apple's own waiting_for_fEnabled sleeps on this accelerator (Navi48AccelPeer.cpp): a
                // signal must not change what the latch decides.
                wr = IOLockSleepDeadline(gLatchLock, &gLatch, gLatch.deadline, THREAD_UNINT);
                continue;
            }
            // N48_LA_PARK. Counted and explained once, then a line a minute.
            if (!parked) {
                parked = true;
                const uint64_t tp = latch_now_us();
                const uint32_t moved = gChainProgress - prog0;
                switch (d) {
                case N48_LD_REFUSE_FAILED:  gLatchStats.refusedFailed++; break;
                case N48_LD_REFUSE_TIMEOUT: gLatchStats.refusedTimeout++; break;
                default:                    gLatchStats.refusedIntr++; break;
                }
                if (d == N48_LD_REFUSE_TIMEOUT && waited && !moved) gLatchStats.deadlockSuspected++;
                HWLOG("ctx-latch: [up %llu.%06llu s] pid %d (%s) %s after %llu us; latch %s (%s). PARKED, NOT refused with NULL: "
                      "a NULL context panics in AMDAccelTask::free (0xbdf576c). It never calls Apple while the latch is not "
                      "OPEN. The boot chain logged %u line(s) while it waited%s", tp / 1000000ull, tp % 1000000ull, pid, nm,
                      n48_latch_decision_name(d), (unsigned long long)(tp - t0), n48_latch_state_name(gLatch.state),
                      n48_latch_fail_name(gLatch.fail_why), moved,
                      d != N48_LD_REFUSE_TIMEOUT ? "." : moved ? " - the chain is SLOW, not stuck: it may still open the latch."
                      : " - *** DEADLOCK SUSPECTED ***: no chain progress while this thread holds the accelerator mutex "
                        "(accel->0x88, taken in IOAccelSharedUserClient2::start). Parking cannot break it; a clean refusal "
                        "door upstream of the task (createUserGPUTask / newUserClient) is the fix.");
            } else if (++parkSlices % 6u == 0u) {
                HWLOG("ctx-latch: pid %d (%s) still PARKED (%u s; latch %s)", pid, nm, parkSlices * 10u,
                      n48_latch_state_name(gLatch.state));
            }
            uint64_t now2 = 0, slice = 0;
            clock_get_uptime(&now2);
            nanoseconds_to_absolutetime(10ull * 1000ull * 1000ull * 1000ull, &slice);
            wr = IOLockSleepDeadline(gLatchLock, &gLatch, now2 + slice, THREAD_UNINT);
        }
        st = gLatch.state;
        IOLockUnlock(gLatchLock);
    }
    const uint64_t t1 = latch_now_us(), waitUs = t1 - t0;
    if (d == N48_LD_ADMIT) gLatchStats.admitted++;
    else if (d == N48_LD_BYPASS) gLatchStats.bypassed++;
    if (waited && waitUs > gLatchStats.maxWaitUs) gLatchStats.maxWaitUs = waitUs;
    latch_note_pid(pid, nm, d, waited || parked, (waited || parked) ? waitUs : 0);
    if (gLatchStats.logLines < 256u) {   // cap 256 lines: bypasses are once per boot, clients once per context
        gLatchStats.logLines++;
        HWLOG("ctx-latch: [up %llu.%06llu s] createVMContext from pid %d (%s), task %p: %s%s; waited %llu us; latch %s "
              "(live at open %#x). Calling Apple's createVMContext.", t1 / 1000000ull, t1 % 1000000ull, pid, nm, task,
              n48_latch_decision_name(d), parked ? " AFTER BEING PARKED" : waited ? " AFTER WAITING" : "",
              (unsigned long long)((waited || parked) ? waitUs : 0), n48_latch_state_name(st), gLatch.live_at_open);
    }
}

// The table is written from Apple's own threads with no lock, exactly as the
// counters above it are (gVmInvals++ has been doing this since 0.0.52). For a
// read-only instrument with a handful of contexts a double-claimed slot would
// cost one duplicated log line and nothing else; a lock here would be the only
// lock in this file and would be new risk on Apple's thread for no measurement.
static VmCtxObs *vmctx_claim(void) {
    for (unsigned i = 0; i < kVmCtxSlots; i++)
        if (gVmCtx[i].state == 0) return &gVmCtx[i];
    gVmCtxOverflow++;
    return nullptr;
}

// R86 measured Apple REUSING a freed AMDHWVMContext allocation at
// the SAME address: create #5 and create #6 were both ctx 0xffffff86a99e8580, with
// different AMDAccelTasks and a release between them. A released entry keeps its slot
// on purpose (the history is the evidence), so a match on the pointer ALONE found the
// stale released record first and attributed the live client's release to it — which
// cost r86 its R2 measurement and suppressed the recycle check.
//
// This is not merely an instrument bug. Review guard G1 identifies a context by its
// pointer too, and.4 puts a mis-bound G1 in its worst row: a write at an address
// from a context Apple has already torn down, silent corruption of another process's
// GPU memory. Prefer a LIVE record; fall back to a released one only when no live
// record matches, so a genuine double-release is still recognised rather than lost.
static VmCtxObs *vmctx_find(void *ctx) {
    VmCtxObs *released = nullptr;
    for (unsigned i = 0; i < kVmCtxSlots; i++) {
        if (gVmCtx[i].state == 0 || gVmCtx[i].ctx != ctx) continue;
        if (gVmCtx[i].state == 1) return &gVmCtx[i];      // live wins, always
        if (!released) released = &gVmCtx[i];
    }
    return released;
}

// How many times a NEW context arrived at the address of one we already
// have a record for. r86 measured this happening; counting it turns "Apple reuses
// context pointers" from an anecdote into a rate, and any guard keyed on a pointer
// has to survive it.
static uint32_t gVmCtxPtrReuse { 0 };

// Read the root page-table address out of a LIVE context, behind the identity
// check rule 35 demands. Returns false (and leaves rootOut 0) when the record is
// not live, the pointer is not a kernel address, or the object no longer looks
// like the one we saw at create — which is what a recycled AMDHWVMContext would
// look like. READ-ONLY: it dereferences and returns, and writes nothing.
static bool vmctx_read_root(const VmCtxObs &e, uint64_t &rootOut, const char **whyOut) {
    rootOut = 0;
    const char *why = nullptr;
    if (e.state != 1 || !e.ctx)
        why = "not live";
    else if (reinterpret_cast<uintptr_t>(e.ctx) < kKernelHalfBase)
        why = "ctx is not a kernel address";
    // The vtable may legitimately be OUR COPY now. patch_vmctx installs a
    // patched duplicate on every context we record, so that AMDHWVMContext slot 37
    // (unmapVA, 0.0.252) reaches our hook. Accept either the vtable seen at create or
    // the copy installed on THIS record - anything else is still a recycled object,
    // which is the case this check exists to catch.
    else if (*reinterpret_cast<void **>(e.ctx) != e.vt &&
             (!e.vtPatched || *reinterpret_cast<void **>(e.ctx) != e.vtPatched))
        why = "ctx vtable CHANGED - the object was recycled";
    else if (*reinterpret_cast<void **>(reinterpret_cast<uintptr_t>(e.ctx) + kVmCtxTaskOff) != e.task)
        why = "ctx->0x28 task CHANGED - the object was recycled";
    if (whyOut) *whyOut = why ? why : "identity check passed";
    if (why) return false;
    rootOut = *reinterpret_cast<uint64_t *>(reinterpret_cast<uintptr_t>(e.ctx)
                                            + kVmCtxVmptCtlOff + kVmptBlockAddrOff);
    return true;
}

// ---------------------------------------------------------------------------
// AMDHWVMContext slot 37 (unmapVA): THE WITHDRAWAL POINT, and in this
// build an OBSERVER THAT WRITES NOTHING.
//
// The whole of increment (iii) turns on this hook existing. Our root PDE lives in
// slot 511 of a page APPLE owns, allocates lazily and recycles; measured that
// the page is back in Apple's arena before releaseVMContext (VMM slot 41) runs, and
// is the next client's leaf page within ~4 s. So the entry must be withdrawn
// EARLIER than slot 41, and the entry to the unmapVA that frees the root is the
// last instant at which ctx+0xb8 still names the page AND the page is still ours.
//
// Three properties make this safe, all established from the binary (see the
// constants block above for the bytes):
//   1. at unmapVA ENTRY nothing has been freed - the arena return is downstream,
//      at freeVmBlock 0xbe11874, reached from unmapVMPT be1251c;
//   2. freeVMPT/unmapVMPT walk Apple's own CTL tree and never read a PDE, so Apple
//      can never follow our slot-511 entry into our L1 block;
//   3. the hook is installed PER OBJECT, on a private copy of the vtable, only for
//      contexts we recorded at slot 40. Apple's shared class vtable is never
//      written, and a context we did not record runs entirely unmodified code.
//
// THIS BUILD MEASURES ONLY.'s falsifier - "the field is already 0 at entry,
// or unmapVA never fires for a client ctx" - has never been evaluated, because the
// hook point that would have evaluated it never fired. Until it is, nothing is
// armed and nothing is withdrawn: `rootwrite 1` refuses outright (see the verb),
// so no code path in 0.0.252 can write into Apple's page table at all.
//
// THREAD CONTEXT, recorded as SUSPECTED rather than assumed. navi48_vram_read_mm
// takes a blocking IOLock and is documented "Thread context only", so a slot-37
// call arriving at interrupt context would be a problem. Evidence that it does
// not: unmapVA itself calls beginVMPTUpdate (be1257d) and endDMAUpdates (be125f4),
// which submit SDMA work, and r88's slot-38 hook called these same helpers from
// Apple's own thread without incident. Not proven; if a panic ever lands here,
// this paragraph is the first suspect.

// Defined further down beside the vmib walker. Declared here because the pageOffPD
// hook needs it and must be defined ahead of hook_createVMContext.
static uint64_t vmib_to_vram_off(uint64_t addr, uint64_t fbStart, uint64_t vramSize,
                                 bool &okOut);

// THE ARM, as one function with two callers.
//
// Declared here and defined far below beside `rootwrite`, the same idiom
// vmib_to_vram_off above uses, because the mapVA hook needs it thousands of lines
// before the verb does. It is deliberately NOT duplicated into the hook: this is the
// sequence that writes eight bytes into a live Apple page table, and two copies of it
// drifting apart is the defect removed from the ring-region size and the one
//'s reporting bug was a milder form of.
//
// Evaluates G1-G6 unchanged against `target` at `targetRoot`, and performs the
// two-call high-dword-first write when `perform` and every guard passes. Returns the
// guard number that refused, or kRootWriteOk (0) when the write was made.
struct VmCtxObs;
struct RootArmExtra;   // The owner-selected verb mode's extra inputs, defined with the arm
// `fromHook` carries the identity evidence the verb does not have - the
// mapVA zero -> non-zero transition proves Apple's lazy allocator handed this page to
// this context inside that very call. Only that path may re-adopt a stale entry. This
// declaration MUST match the definition's arity: an earlier version of this change left
// it at three arguments while the definition took four, and the hook's call site below
// resolved against this line and failed to compile.
static uint32_t rootwrite_arm_context(VmCtxObs *target, uint64_t targetRoot, bool perform,
                                      bool fromHook, const RootArmExtra *extra = nullptr);
static bool rootwrite_read_rlc_power(uint32_t &gpm, uint32_t &pg);   // 0.0.356, read-only

static uint32_t gVmCtxPatched     { 0 };   // contexts whose vtable we replaced with our copy
static uint32_t gVmCtxPatchFail   { 0 };   // contexts whose vtable geometry REFUSED the patch
static uint32_t gUnmapFires       { 0 };   // slot-37 calls seen for contexts we recorded
static uint32_t gUnmapLogged      { 0 };
static uint32_t gUnmapRootFreed   { 0 };   // calls where the root went non-zero -> 0 (P2)
static uint32_t gUnmapRootSurvived{ 0 };   // calls the root SURVIVED (P3: re-arm traffic)
static uint32_t gUnmapRootZeroAtEntry { 0 };  // THE FALSIFIER: already 0 when we were called
static uint32_t gUnmapSlotReadFail{ 0 };   // MM-window refusals reading root[511]
static uint32_t gWithdrawals      { 0 };   // root entries withdrawn at teardown
static uint32_t gWithdrawRefusals { 0 };   // G7 refusals: the slot no longer held our value
static uint32_t gWithdrawLogged   { 0 };
// The re-arm half. r89 measured the root SURVIVING 10 of 11 unmaps,
// so these are the counters of the common path, not of an exceptional one.
static uint32_t gRearms           { 0 };   // entries put back after a surviving unmap
static uint32_t gRearmRefusals    { 0 };   // the page survived but the slot was not reclaimable
static uint32_t gRearmSkippedFreed{ 0 };   // Apple freed the root: nothing to put back (intended)
static uint32_t gRearmLogged      { 0 };
static uint32_t gSlotTlbNoAck     { 0 };   // Withdraw/re-arm invalidates that got NO ACK
static void    *gOrigUnmapVA      { nullptr };
// The ARM POINT. r91 proved the arm cannot be placed from a
// step list: the root does not exist until Apple's lazy allocation runs inside mapVA,
// and the register naming it is programmed later still by SDMA our takeover releases.
// So we arm from AMDHWVMContext::mapVA (vtable slot 36, byte 0x120 -> 0xbe120f0), on
// the instant ctx->0x98+0x20 first becomes non-zero, under the SAME G1-G6.
static uint32_t gMapFires         { 0 };   // slot-36 calls seen for contexts we recorded
static uint32_t gMapLogged        { 0 };
static uint32_t gArmAttempts      { 0 };   // roots that appeared under our hook
static uint32_t gArmed            { 0 };   // arms all six guards permitted
static uint32_t gArmRefused       { 0 };   // arms a guard refused
static uint32_t gArmLastGuard     { 0 };   // the guard number that refused most recently
static uint32_t gArmSkippedCap    { 0 };   // arms declined because the global cap was reached
// Re-adoption of a stale entry, counted apart from a clean arm so a run
// that adopted can never be mistaken for one that armed into a zeroed slot.
static uint32_t gAdopted          { 0 };
static uint32_t gAdoptRefused     { 0 };
static void    *gOrigMapVA        { nullptr };
// G1 is idempotent PER CONTEXT, so without a global bound the arm would fire once for
// every context whose root appears (six or seven per boot in r89/r91). Each write is
// guarded and self-withdrawing, so this is a bound on blast radius, not a guard.
static constexpr unsigned kArmMaxContexts = 8;
// unmapVA is a HOT path, and HWLOG is not cheap: an IOLog per line plus an
// IOSimpleLock taken with interrupts disabled, into a buffer that STOPS
// (rule 27) rather than wrapping. So routine fires are capped - but the teardown
// line below is deliberately NOT, because it is bounded to once per context by
// construction and it is the whole measurement.
//
// Raised 12 -> 64. The site review could not say whether mapVA fires in
// the ~2.0 s window because r98 logged EXACTLY 12 `mapva:` lines - the cap was reached, so
// twelve was a lower bound presented where a total was needed. The ring is now 2 MiB
// , not 512 KiB, so the reason the cap was this tight is gone. The counters are
// ALSO surfaced in an out-param now, because a raised cap is still a cap and only the
// counter is a total.
// (run `arm10`) raised 64 -> 384. PURE LOG CAP - it gates nothing but HWLOG emission
// (gUnmapLogged / gWithdrawLogged / gRearmLogged / gMapLogged); no counter, no ledger action and no
// control-flow decision reads it. `arm9` EXHAUSTED it at judged frame 18, so the ~5-7 ctx-5 unmaps
// between f18 and the f23 ask were UNOBSERVED and any one of them covering 0x400800000 would have
// defeated the entry with no line to show for it. 384 covers ~f250 at arm9's 1.5 unmapVA/judged-frame
// and costs ~143 KB of streamed log (447 B/line); the ring is 2 MiB and logstream drains it every 250 ms.
static constexpr unsigned kUnmapLogCap = 384;

// The root page's census, read through the MM window. 512 entries = 1024 dwords, and
// navi48_vram_read_mm caps at 64 dwords (rule 81), so this is 16 calls - cheap enough
// ONCE, but ruinous on a hot path, so its caller runs it once per boot and no more.
static void root_page_census(uint64_t rootOff, uint32_t &validOut, uint32_t &nonzeroOut,
                             bool &okOut) {
    validOut = 0; nonzeroOut = 0; okOut = true;
    for (uint32_t i = 0; i < 1024u && okOut; i += 64u) {
        uint32_t w[64] = { 0 };
        if (!navi48_vram_read_mm(rootOff + (uint64_t)i * 4u, w, 64)) { okOut = false; break; }
        for (uint32_t k = 0; k < 64u; k += 2) {
            const uint64_t ent = ((uint64_t)w[k + 1] << 32) | w[k];
            if (ent) nonzeroOut++;
            if (ent & 1ull) validOut++;
        }
    }
}

// M4-DESC-KEXT-PORT (notes/M4-DESC-KEXT-PORT.md): THE DESCRIPTOR-PATH SWITCH, OFF BY DEFAULT, and the epoch that invalidates the
// producer ledger. Defined here, ahead of their first reader (hook_unmapVA); the ledger and the rest of the path sit with the
// decide path (gfxsrc_policy). `accel gfxneuter 10 | M << 8` sets the switch (M 1 on, M 2 off, `10` alone reads it). While it is
// 0 nothing below reads, writes or calls anything the default path did not.
static volatile uint32_t gXdDescPort { 0u };
static volatile uint32_t gXdDpEpoch  { 0u };
// THE TWO LEDGER-CORRECTNESS SWITCHES, BOTH OFF BY DEFAULT, so a run can A/B them against today's
// behaviour. They are ONE unit (gfx_desc_port.h): an exact drop without the key keeps the WRONG entry when Apple re-maps a VA
//, and the key without the exact drop has nothing left to answer about (arm9: the ledger is EMPTY, 255 of 256 judged
// frames, because the unmap drops wholesale -). Throwing either moves the epoch, so the ledger starts empty under the new
// rule and no entry recorded under the old one is ever answered under the new one.
//   `accel gfxneuter 17 | M << 8`  M 1 on, M 2 off, `17` alone reads: n48_dl_unmap_rng's `exact` - the unmapVA's OWN range
//                                  against the entry's known extent, by ws_resprov.h's predicate. While 0, `va`/`size` are not
//                                  read by the ledger at all and every entry of the context is dropped, as before.
//   `accel gfxneuter 18 | M << 8`  M 1 on, M 2 off, `18` alone reads: the base-physical-page key. While 0 no page is resolved
//                                  at the ask (no walk is paid) and the answer is the old (ctx, VA, mode) one.
static volatile uint32_t gXdDlExact { 0u };
static volatile uint32_t gXdDlPgKey { 0u };
// KEEP ACROSS A COVERING UNMAP, `accel gfxneuter 29 | M << 8` (M 1 on, M 2 off, `29` alone
// reads). OFF BY DEFAULT AND OFF AT BOOT. It is the third ledger-correctness switch and it is meaningful only with 17 on
// (the exact drop gives it a range to keep by) and 18 on (the physical-page key is what decides a kept entry at the ask).
// The ledger reads the flag from `n48_dl.keep` (set from this verb in the branch below), so the locked drop AND the deferred
// drain honour it without a new argument at either call site. While it is 0 nothing in the ledger reads it and the drop and
// the classification are 0.0.393's line for line.
static volatile uint32_t gXdDlKeep { 0u };
// THE DEFERRED DRAIN, `accel gfxneuter 21 | M << 8` (M 1 on, M 2 off, `21` alone reads). OFF BY DEFAULT.
//'s two switches are provably useless without it: arm9's own dpled841 column shows the one entry fed at f1 under `ep 2`,
// f15 still `ep 2`, f22 already `ep 4`, and the FIRST ask at f23 - and n48_dl_sync runs at the TOP of gfxsrc_decide_frame,
// before the target walk and before any ask. The epoch therefore clears that entry BEFORE the exact-range rule is ever
// consulted. The epoch moves because gfxsrc_desc_unmap's LOCK-BUSY branch bumps it (arm9: 136 moves against `busy 146`).
// ON, that branch bumps NOTHING: the unmap's own event is already in the clear ring (n48_rp_clr_push is the first,
// unconditional statement of gfxsrc_desc_unmap, before IOLockTryLock and on both branches), and the next frame that holds
// gXdLock drains it per entry. THE DRAIN REPLACES THE BUMP; beside it, it would be worthless.
static volatile uint32_t gXdDlDrain { 0u };
// The clear-ring position the ledger has already absorbed. Read and written ONLY under gXdLock, and re-seated to `now` whenever
// the drain switch is thrown (with the epoch move that verb already makes, so no entry crosses a rule change).
static uint64_t gXdLedClr { 0ull };
static struct { uint64_t drains, wiped, ev, deferred; } gXdDrn {};
static void gfxsrc_desc_unmap(uint32_t ctxSeq, uint64_t va, uint64_t size);
// : THE RESIDENCY-PROVENANCE SWITCH, OFF BY DEFAULT (`accel gfxneuter 11 | M << 8`: M 1 on, M 2 off, `11` alone
// reads). It acts only while gXdDescPort is also on. On, a verified residency copy of the BOUND WindowServer's ADDR_SW_4KB_D_X
// resource is re-tiled to ADDR3_4KB_2D on the way into VRAM and ledgered (ws_resprov.h). While it is 0 nothing reads, writes or
// calls anything the default path did not.
static volatile uint32_t gXdResProv { 0u };
// build 0.0.450 item 1, switch 46, DEFAULT OFF (`accel gfxneuter 46 | M << 8`: M 1 on, M 2 off, `46` alone reads).
// Acts only while gXdResProv is also on (exactly like every other resprov behaviour). While 0, Navi48AccelPeer.cpp's
// residency copy admits only N48_RP_KIND_4KB_D_X_32 through n48_rp_shape_check/n48_rp_retile, unchanged from 0.0.449.
static volatile uint32_t gXdResProvKinds { 0u };
// build 0.0.450 item 3, switch 47, DEFAULT OFF (`accel gfxneuter 47 | M << 8`: M 1 on, M 2 off, `47` alone
// reads). ON, gfxsrc_desc_tiled_ok consults n48_rp_ok_carry (ws_resprov.h; same epoch, not superseded) instead of
// n48_rp_ok, so a residency-provenance entry recorded while DECIDE was the arm level may also answer at COMMIT.
static volatile uint32_t gXdRpOkCarryOn { 0u };
// build 0.0.486, switch 59, DEFAULT OFF (`accel gfxneuter 59 | M << 8`: M 1 on, M 2 off, `59` alone reads).
// an internal design note: ON (and only while gXdResProv is also on - hw_resprov_lin_on()), Navi48AccelPeer.cpp's
// residency copy writes mip 0 of a texture whose SYSTEM-MEMORY backing is LINEAR as gfx12 ADDR3_4KB_2D (ws_resprov.h
// section 6), the descriptor path's ask sees the T# for such an entry (gfxsrc_desc_tiled_okt: the entry must match the T#,
// and OUR placed T# is clamped to mip 0), and a committed colour target overlapping such an entry drops it. OFF, the copy,
// the ledger, every ask and every verdict are exactly today's (the step-0 lines, gated on switch 11 alone, are the only
// difference this build makes).
static volatile uint32_t gXdResProvLin { 0u };
static struct { uint64_t ev[N48_RP_LINEV_N]; uint64_t clamps; } gXdLinS {};
static void gfxsrc_rp_ws_gone();   // with the ledger, below: WindowServer's binding was dropped
// WindowServer's binding is dropped the moment its bound context's root is freed (unmapVA) or the context
// is released - defined with the identity (ws_ident.h), below the GFX source hook's other state.
static void ws_note_gone(uint32_t seq, void *ctx, const char *where);
static void ws_vmib_line(uint64_t va);   // `vmib` also resolves the VA through WindowServer's OWN root (by owner)

// ═══════════════════════════════════════════════════════════════════════════════════════════════════════════════════
// THE KEYSTONE WITHDRAWAL'S IN-FLIGHT DEFERRAL. OFF BY DEFAULT; the rule is gfx_keystone.h's
// n48_ksd_eval, which is pure and host-tested with planted defects. Everything here is storage, plumbing and logging.
//
// `accel gfxneuter 22 | M << 8` — M 1 on, M 2 off, `22` alone reads it. 17/18/19/20/21 are taken, so
// 22 is the next free selector. WHILE IT IS 0 THIS FILE BEHAVES EXACTLY AS 0.0.383 DID: n48_ksd_eval's FIRST clause
// after the null check is `if (!d->on) return N48_KSD_NOW_OFF`, N48_KSD_NOW_OFF is not a deferral, and the withdrawal
// block below runs on precisely the condition it ran on before. An unarmed boot never reaches any of it at all —
// every line is inside `if (e->wrote && !e->withdrawn)` or its return-side partner, and `e->wrote` is 0 until some
// path has actually written root[511] for that context.
static volatile uint32_t gKsDeferOn { 0u };

// THE BOUND ON A DEFERRAL. SUSPECTED and justified from the only measured numbers we have: arm8 and arm9 both saw
// `fence828` match at POLL 1, ~0.3 s after the commit — the one measured commit-to-observed-retirement latency —
// and arm10's `channel 51 GFX is hung!` came at +8 s. 2 s is ~6x the former and ~1/4 of the latter. It is a compile-
// time constant on purpose: a deferral length that the run recipe could change by accident is a safety property that
// the run recipe could change by accident.
static constexpr uint64_t kKsFlightUs = 2000000ull;

// C5 part 1 — THE FLIGHT RING, REPLACING THE SINGLE KSTONE
// FLIGHT RECORD (0.0.384-0.0.431's `gKsFlight`/`gKsFlightSaved`). Written ONLY by gfxsrc_commit_try, which PUSHES a
// PENDING entry at the exact instant the COMMIT gate answers N48_CM_OK for a live rewrite (the same instant that
// already stamps gXdShotSpentUs) — BEFORE the keystone runs, preserving KEYSTONE-A-PRIME's "stamp before the marker
// read" order. hook_gfxCommitIB then moves the entry PENDING -> COMMITTED (the keystone proved it) or frees it back
// to FREE (the keystone refused it, item 2: a refusal frees ONLY its own entry — no other entry in the ring is ever
// touched by a refusal, which is what replaces 0.0.431's stash/restore of one shared record). A committed entry that
// the ring-walk exemption then NOPs (its IB never ran) is downgraded COMMITTED -> NOT_RUN. Every judged frame polls
// every COMMITTED entry against its OWN owned-slot fence (gfx_fence828.h's owned slot, by VRAM offset) and retires
// it (-> RETIRED) the instant it reads OURS; hook_unmapVA's deferral defers while ANY entry is still PENDING/
// COMMITTED/NOT_RUN and within its own bound, and may withdraw once every one of them has retired or expired.
static n48_fr_ring gKsRing {};
// (switch 76, gfx_spill.h) the spill tier's slice table, beside the flight ring its lifecycle follows (declared
// here so the ring's retirement paths - the judged-frame poll and ks_eop_at_expiry - can hand it their verdicts; the rest of the
// switch lives beside gUnitPool).
static n48_sp_table gSpill {};

// THE MOST RECENT FLIGHT'S OWN IDENTITY, for the readers that only ever needed "which flight is current" rather than
// the whole ring — gfx_fence828.h's committed record (`gXdF828.frame.flight`, set at promotion so a LATER flight's
// refused fence can never be answered by an earlier one's sticky latch) and the `kstone-defer` report lines, which
// named the single flight by its token seq. Never cleared (there is always "a most recent flight" once any commit has
// ever been marked COMMITTED this boot, exactly as `gKsFlight.seq` was never cleared either).
// (fix (1)) written ONLY at the COMMIT mark (hook_gfxCommitIB, n48_fr_commit_mark - the keystone
// proved the frame will run), no longer at the push. Through 0.0.445 it was written at the push (PENDING, before the
// keystone), so a keystone-refused frame's seq was named "the newest flight" and's falsifier could fire falsely.
static uint32_t gKsLastFlightSeq { 0u };

// C5 part 2 — "A FENCE READ CHANGED BUT NOT OURS" (corrupted), for the flight
// ring's own per-entry poll (never the legacy single-record poll, which already has its own `ever`/`revert_poll`
// latch). Counted at the ring poll loop below when a poll reads a NON-ZERO value that does not match the entry's
// own `want` on an entry that has not yet retired - the ring's per-entry state does not keep a sticky "ever
// matched" the way the legacy watch does, so this counts CHANGED-BUT-NOT-OURS only; a value that matched once and
// later reverted (the legacy watch's REVERTED) is not separately distinguished here. Read-only; gates nothing.
static uint64_t gKsFenceCorrupt { 0u };

// The counters this change is measured by. All read-only reporting; none of them gates anything.
static struct {
    uint64_t asks;            // withdrawal requests evaluated by the rule (the switch on or off)
    uint64_t deferrals;       // fires that left root[511] standing
    uint64_t requests;        // DISTINCT deferred withdrawals recorded (a request, not a fire)
    uint64_t applied;         // recorded requests later applied because the window ended
    uint64_t appliedEop, appliedTimeout;
    uint64_t torn;            // fail-closed withdrawals: the record or the clock was not usable
    uint64_t freedUnderDefer; // *** THE HAZARD *** Apple freed the root inside a call we deferred
    uint64_t windows;         // withdrawal windows instrumented (a clear happened and we read the fault status)
    uint64_t latchedInWindow; // windows in which the fault status went from ZERO to non-zero
    uint32_t lines;           // log budget for the per-fire deferral lines
    // C5 part 2 — A WITHDRAWAL THAT HAPPENED WHILE THE FLIGHT
    // RING STILL SHOWED A LIVE ENTRY: `kdArmed && !deferNow` (the withdrawal write below actually ran) with
    // `n48_fr_any_live(&gKsRing)` true at the SAME scan the verdict was computed from, and the verdict itself one
    // of NOW_TIMEOUT/NOW_TORN/NOW_OFF - i.e. we withdrew NOT because the ring was clean (NOW_EOP/NOW_NOT_IN_FLIGHT)
    // but despite it still showing a flight. Read by the continuous build's judged-frame-top comparison
    // (n48_cm_shot_stop_if_rose) against a snapshot taken at the continuous arm; never gates anything itself.
    uint64_t withdrawnWhileLive;
} gKsD {};
static constexpr uint32_t kKsDeferLogCap = 64u;

// Defined far below, with the drain and with the ONE fault-status reader this kext has. Declared here because
// hook_unmapVA sits ~13400 and ~14900 lines above them respectively and this is the only way to reach them.
static uint64_t drain_now_us();
static uint32_t vm_fault_read(uint32_t *lo, uint32_t *hi, uint32_t *alo, uint32_t *ahi);
// C5 part 1 — hook_unmapVA's OWN "was the committed frame's end of pipe
// observed" question is now the flight ring's (gKsRing, gfx_flightring.h): a RETIRED entry's own fence, not a
// single sticky latch. The old accessor this comment used to declare (`ks_eop_seen`, gXdF828.committed && ever)
// had no caller left once hook_unmapVA, gfxsrc_ts_after_slot and ks_defer_line all moved to the ring, and was
// removed rather than kept dead; gXdF828's own legacy single-record poll (declared with the GFX source hook,
// ~16500 lines below) still runs unchanged for its own "fence828:" report lines.
static void ks_defer_line(const char *how);   // the three-line read-out (below, beside the flight ring)
// build 0.0.473 item 2 — THE CONTINUOUS ARM'S PER-ARM LINE CAPS, REACHED FROM hook_unmapVA. Defined beside
// gXdContLog (~16900 lines below: the shot and the log state live there); declared here because hook_unmapVA's
// APPLYING line (~one per flight) and its withdrawal / re-arm REFUSED lines (one per unmap while the refusal holds)
// are the unmap path's lines that can repeat once per commit or faster under a 60-s continuous arm. Each answers
// true (print) whenever no continuous arm is live - one-shot and DECIDE boots print exactly as 0.0.472.
static bool xd_cont_apply_line();
static bool xd_cont_refusal_line();
// SWITCH 65 (end of pipe asked at the deferral's expiry). The switch and the check are defined
// beside gXdContLog (~17100 lines below: gXdLock, gXdShot and the arm's logging state live there); declared here because
// hook_unmapVA is where the expiry is decided.
static volatile uint32_t gKsEopExpOn { 0u };   // switch 65; OFF at boot
static void ks_eop_at_expiry(const void *self, uint32_t ctxSeq, uint32_t fire, uint32_t *kdv, uint32_t *anyLive,
                             uint64_t *nowUs, uint32_t *nowOk, uint32_t *blkSeq, uint64_t *blkAtUs);

// (E4) THE WITHDRAWAL MARKER IS A COUNTER, AND THIS IS ITS DECREMENT.
// hook_unmapVA holds no lock from its clear of root[511], through Apple's unmapVA, to its re-arm, so two overlapping
// unmaps of one context are possible. As a flag, the second call's set was undone by the FIRST call's clear
// and the keystone was let into the second call's window. The counter's increment is one atomic fetch_add at the set
// site; the decrement is this saturating compare-exchange loop, which never goes below zero (n48_ks_withdraw_leave).
// The predicate the keystone refuses on is n48_ks_withdrawing: NON-ZERO, so two overlapping withdrawals both count.
static void ks_withdraw_leave_atomic(uint32_t *p)
{
    uint32_t cur = __atomic_load_n(p, __ATOMIC_SEQ_CST);
    while (cur != 0u &&
           !__atomic_compare_exchange_n(p, &cur, n48_ks_withdraw_leave(cur),
                                        false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
        /* `cur` holds the live value on failure; the next iteration leaves one fewer again. */
    }
}

// =====================================================================================================================
// SWITCH 79 (`t0src`, default OFF): THE MAP AND UNMAP RINGS.
// hook_mapVA records one entry AFTER Apple's mapVA returned (C3); hook_unmapVA records one at its ENTRY. Only for contexts we
// recorded (both hooks' scope checks run first, unchanged). READ-ONLY: the two note functions read their arguments, the uptime, the
// judged-frame count and - through kernel-pointer checks on the object, its vtable, its metaclass and the name -
// getMetaClass()->getClassName(), the object's +0xc (Apple reads it at 0xbe12176 `testl $0x10004, 0xc(%r13)`) and, only for
// AMDRadeonX6000_AMDAccelVidMemory, its +0x40. They call nothing else of Apple's, write only gT0Map / gT0Unmap / gT0Cls, and
// change no argument, return value, verdict, rung, gate, ledger or copy-guard state. With 79 OFF each hook adds one load and a branch.
// =====================================================================================================================
static volatile uint32_t gT0On { N48_T0_BOOT_ON };
static n48_t0_mapring gT0Map {};
static n48_t0_unmapring gT0Unmap {};
static n48_t0_cls gT0Cls {};
static uint64_t t0src_judged_now(void);   // defined beside gXdC, below
static uint64_t t0src_up_ms(void) {
    uint64_t t = 0ull, ns = 0ull;
    clock_get_uptime(&t);
    absolutetime_to_nanoseconds(t, &ns);
    return ns / 1000000ull;
}
static __attribute__((noinline)) void t0src_map_note(uint32_t ctxSeq, int pid, uint64_t va, void *mem, uint64_t off, uint64_t size,
                                                     uint64_t flags, uint64_t rc) {
    uint32_t cls = N48_T0_CLS_NONE, m0c = 0u;
    uint64_t mlen = 0ull;
    const uintptr_t mp = reinterpret_cast<uintptr_t>(mem);
    if (mp >= kKernelHalfBase && reinterpret_cast<uintptr_t>(*reinterpret_cast<void *const *>(mem)) >= kKernelHalfBase) {
        const OSMetaClass *mc = static_cast<const OSObject *>(mem)->getMetaClass();
        const char *name = (mc && reinterpret_cast<uintptr_t>(mc) >= kKernelHalfBase) ? mc->getClassName() : nullptr;
        if (name && reinterpret_cast<uintptr_t>(name) >= kKernelHalfBase) {
            cls = n48_t0_intern(&gT0Cls, name);
            m0c = *reinterpret_cast<const volatile uint32_t *>(static_cast<const char *>(mem) + 0xc);
            if (n48_t0_is_vidmem(name)) mlen = *reinterpret_cast<const volatile uint64_t *>(static_cast<const char *>(mem) + 0x40);
        }
    }
    (void)n48_t0_map_note(&gT0Map, t0src_up_ms(), t0src_judged_now(), ctxSeq, pid, va, off, size, (uint64_t)mp, mlen, m0c,
                          (uint32_t)flags, rc, cls);
}
static __attribute__((noinline)) void t0src_unmap_note(uint32_t ctxSeq, uint64_t va, uint64_t size) {
    (void)n48_t0_unmap_note(&gT0Unmap, t0src_up_ms(), ctxSeq, va, size);
}

// =====================================================================================================================
// ITEM 1: THE MARKER WINDOW, TIMED (LOG-ONLY, UNCONDITIONAL), AND SWITCH 81.
// hook_unmapVA claims a slot of gMkh right after its marker fetch_add (kswin_enter: the slot's `holder` field is the thread's
// MARKER-HOLDER FLAG), times its parts into the slot (kswin_mark / kswin_part), clears the flag right before each release of the
// marker (kswin_unhold) and, right after that release, reads and frees the slot and records the window (kswin_end). The MM
// window's switch-37 yield (Navi48Bringup.cpp, the read and write paths) asks hw_mkh_gate whether its caller holds a marker: it
// accounts the spin to the holder's slot, and at switch 81 M4 (item 5) the holder skips the yield. Clock: drain_now_us, the one
// switch 64's wait uses. Nothing here writes a register, a page table, VRAM or anything of Apple's, and no decision reads the
// histograms. Stack: the table and the stats are statics; hook_unmapVA keeps one 32-bit token.
// =====================================================================================================================
static volatile uint32_t gKs81Mode { N48_KS81_OFF };   // switch 81; OFF at boot
static n48_mkh_table gMkh {};
static n48_kw_stats gKw {};
static struct { uint64_t kept, keptOn, noted; } gKs81 {};
static __attribute__((noinline)) uint32_t kswin_enter()
{
    return n48_mkh_enter(&gMkh, reinterpret_cast<uintptr_t>(current_thread()), drain_now_us());
}
static __attribute__((noinline)) void kswin_mark(uint32_t tok)
{
    if (n48_mkh_live(tok)) n48_mkh_mark(&gMkh, tok, drain_now_us());
}
static __attribute__((noinline)) void kswin_part(uint32_t tok, uint32_t part, uint32_t ran)
{
    if (n48_mkh_live(tok)) n48_mkh_part(&gMkh, tok, part, ran, drain_now_us());
}
static __attribute__((noinline)) void kswin_unhold(uint32_t tok) { n48_mkh_unhold(&gMkh, tok); }
// AFTER the release: the window ends HERE (the clock is read after ks_withdraw_leave_atomic returned). Always answers 0, so the
// DEFER path's `kwTok = kswin_end(...)` leaves nothing for the later marks to touch.
static __attribute__((noinline)) uint32_t kswin_end(uint32_t tok, uint32_t ctxSeq, uint32_t fire, uint32_t kdv)
{
    const uint64_t t1 = drain_now_us();
    n48_mkh_snap sn {};
    n48_mkh_end(&gMkh, tok, &sn);
    const uint64_t total = (sn.valid && t1 >= sn.t0) ? t1 - sn.t0 : 0ull;
    uint32_t evNo = 0u;
    if (n48_kw_record(&gKw, &sn, total, &evNo))
        HWLOG(N48_KW_EVENT_FMT, (unsigned long long)total, evNo, ctxSeq, fire, kdv, (unsigned long long)sn.dur[N48_KW_P_DESC],
              (unsigned long long)sn.dur[N48_KW_P_ENTRY], (unsigned long long)sn.dur[N48_KW_P_WD],
              (unsigned long long)sn.dur[N48_KW_P_ORIG], (unsigned long long)sn.dur[N48_KW_P_REARM], sn.mask, sn.yn,
              (unsigned long long)sn.yus, sn.skips, n48_ks81_mode_name(__atomic_load_n(&gKs81Mode, __ATOMIC_RELAXED)));
    return 0u;
}
// The MM window's two questions (Navi48Bringup.cpp, inside switch 37's yield branch only).
uint32_t hw_mkh_gate(uintptr_t caller)
{
    return n48_mkh_gate(&gMkh, caller, n48_ks81_skip_yield(__atomic_load_n(&gKs81Mode, __ATOMIC_RELAXED)));
}
void hw_mkh_spin(uint32_t g, uint64_t us) { n48_mkh_spin(&gMkh, g, us); }
// build 0.0.528 item 4 (measurement only, decision-inert): the marker holder's gVramMmLock wait.
static n48_kwl_stats gKwL {};
uint32_t hw_mkh_holder(uintptr_t caller) { return n48_mkh_holder(&gMkh, caller); }
void hw_mkh_lockwait(uint64_t us) { n48_kwl_note(&gKwL, us); }
// The bare-64 line (item 1): the bound in use is switch 81's (item 3).
static __attribute__((noinline)) void kswin_report_line()
{
    const uint32_t m81 = __atomic_load_n(&gKs81Mode, __ATOMIC_RELAXED);
    HWLOG(N48_KW_REPORT_FMT, N48_KW_REPORT_ARGS(&gKw, n48_ks81_mode_name(m81), n48_ks81_wait_bound_us(m81)));
    // build 0.0.528 items 2 and 4: the second line (the first is full): the holder's gVramMmLock wait and switch 83's counters.
    const n48_tlb83_stats &t = amdgpu::gTlb83S;
    HWLOG(N48_KW2_FMT, n48_kw_c5(gKwL.n), n48_kw_c7(gKwL.sum), n48_kw_c5(gKwL.b[0]), n48_kw_c5(gKwL.b[1]), n48_kw_c5(gKwL.b[2]),
          n48_kw_c5(gKwL.b[3]), n48_kw_c5(gKwL.b[4]), n48_kw_c5(gKwL.b[5]), n48_kw_c5(gKwL.b[6]), n48_kw_c5(gKwL.b[7]),
          n48_kw_c6(gKwL.mx), __atomic_load_n(&amdgpu::gTlb83On, __ATOMIC_RELAXED) == N48_TLB83_ON ? "ON" : "OFF",
          n48_tlb83_c5(t.calls[N48_TLB83_ON]), n48_tlb83_c5(t.rd[0]), n48_tlb83_c5(t.rd[1]), n48_tlb83_c5(t.rd[2]),
          n48_tlb83_c5(t.rd[3]), n48_tlb83_c5(t.rd[4]), n48_tlb83_c5(t.rd[5]), n48_tlb83_c7(t.spinUs), n48_tlb83_c5(t.fell),
          n48_tlb83_c5(t.timeouts[N48_TLB83_ON]), n48_tlb83_c7(t.waitMax[N48_TLB83_ON]), n48_tlb83_c5(t.calls[N48_TLB83_OFF]),
          n48_tlb83_c5(t.timeouts[N48_TLB83_OFF]), n48_tlb83_c7(t.waitMax[N48_TLB83_OFF]));
}
static uint64_t hook_unmapVA(void *self, uint64_t va, uint64_t size) {
    typedef uint64_t (*Fn)(void *, uint64_t, uint64_t);
    // (switch 98, gfx_wc98.h) FIRST, for ANY context: a remap is in flight from here to EVERY return (RAII).
    const Wc98Remap<N48_WC_B_UNMAP_IN, N48_WC_B_UNMAP_OUT> wcRemap;

    // (gfx_sk82.h) every unmapVA, of ANY context, before the scope check - a
    // switch-82 entry whose VA overlaps [va, va + size) is no longer trusted (size 0 = all). ONE load while 82 was never ON.
    if (gN48Sk82Live) navi48_sk82_ev(N48_SK82_EV_UNMAP, va, size);
    if (gN48D84Live) navi48_d84_unmap(va, size);   // (CG84.md item 7) a switch-84 key whose VA overlaps (size 0 = all)
    VmCtxObs *e = vmctx_find(self);
    // SCOPED, and this is the first thing that happens: a context we never recorded
    // at slot 40 is none of our business. unmapVA is a HOT path - every client unmap
    // arrives here - so an unrecorded context must cost one table scan and nothing
    // else: no deref, no MM window, no log, no delay.
    if (!e || e->state != 1)
        return reinterpret_cast<Fn>(gOrigUnmapVA)(self, va, size);

    // (KEYSTONE-A-PRIME) THE "AN UNMAP THAT DID NOT DECIDE DEFER" MARKER, SET FIRST.: this
    // call holds no lock from its clear of root[511], through Apple's unmapVA, to its re-arm, so the COMMIT-time
    // keystone on another thread could run inside that window and write our PDE during Apple's unmap. The marker closes
    // that window to the keystone: it is set HERE, before the flight ring is read (below) or anything is decided. A
    // call that decides N48_KSD_DEFER clears nothing, so it releases the marker at once and no longer over-refuses a
    // frame nothing threatens; every other call holds it to the ONE exit below the scope check (the final
    // `return rc`), after the withdraw/re-arm/free/refusal branches have all converged. 0.0.411 held it for every
    // call; the release below (n48_ks_withdraw_hold / `held`) is the whole of option A′.
    // (E4) IT IS A COUNTER, NOT A FLAG. Two overlapping unmaps of one context are possible on this lock-free
    // span, and as a flag the first call to finish cleared the second call's marker early. The increment is an atomic
    // fetch_add and each release is ks_withdraw_leave_atomic, which never goes below zero.
    // FULL BARRIER: __ATOMIC_SEQ_CST, the same family the file already uses (__atomic_thread_fence with ACQUIRE/RELEASE
    // around the ring's per-entry state, __atomic_fetch_add RELAXED on the descriptor epoch); see the matching loads in
    // commit_keystone_arm. A context we never recorded returns above and has no record to mark - the keystone only
    // consults the BOUND context's record, so that exit is neither marked nor cleared.
    __atomic_fetch_add(&e->ksWithdrawing, 1u, __ATOMIC_SEQ_CST);
    if (gT0On) t0src_unmap_note(e->seq, va, size);   // build 0.0.524 item 3 (switch 79): at ENTRY (after the marker is SET FIRST), read-only
    navi48_c88_unmap(e->seq, va, size);   // A clock88w watch on this range dies (log only; one load unset)
    // (items 1 and 5) the marker-holder flag SET and the window's clock started, AFTER the fetch_add and
    // before this call's first MM-window access (the deferral's expiry poll, the entry read). Log-only; 0 = the table was full.
    uint32_t kwTok = kswin_enter();

    // ═══════════════════════════════════════════════════════════════════════════════════════════════════════════════
    // MAY THIS WITHDRAWAL BE TAKEN NOW, OR IS A COMMITTED FRAME STILL IN FLIGHT?
    // MOVED HERE, directly after the marker's increment, so a call that decides DEFER can release
    // the marker before it pays the entry sample and the root[511] read below. It reads only `e->wrote`/`withdrawn` and
    // the flight ring (C5 part 1, gKsRing), so it needs nothing computed below it.
    //
    // THE SAFETY ENVELOPE, and it is stated in full in gfx_keystone.h above n48_ksd_eval:
    //   WITHDRAW WHILE A COMMITTED FRAME IS IN FLIGHT => the walker finds root[511] absent, NACKs the NGG position
    //      ring write, and the engine hangs. CONFIRMED twice, bit-identical: arm3 and arm10, GCVM_L2_PROTECTION_
    //      FAULT_STATUS_LO32 0x0024295d (VMID 2, walker error 6 NACK, PERMISSION_FAULTS 0x5 = VALID|WRITE in the
    //      FAILURE set, MAPPING_ERROR, CID 0x14 = PA, WRITE, VA 0x23f0580000 = GE_POS_RING_BASE).
    //   NEVER WITHDRAW => a VALID PDE of ours is left in a page Apple has FREED, and that page is the next client's
    //      leaf page within ~4 s. That is the hazard 0.0.253 wrote this block for and it is not negotiable.
    //   BOUNDED DEFERRAL keeps both. While the frame is in flight nothing is cleared and nothing is invalidated;
    //      the request is RECORDED and the next unmap after the window ends performs the full withdrawal as today.
    //   IF THE TIMEOUT FIRES WITH THE FRAME STILL RUNNING we are back in exactly 0.0.383's position - the same three
    //      operations in the same order on the same entry, just later. SUSPECTED: same hazard, no worse.
    //   THE ONE HAZARD THIS ADDS: if the very call we deferred is the one in which Apple frees the root page, that
    //      page returns to the arena WITH our PDE still in it. We learn it only at the return (ctx+0x98+0x20 reads 0)
    //      and nothing can be written to the page by then. It is counted, logged UNCONDITIONALLY at the return below,
    //      and the record is retired; the residual is the un-cleaned PDE. Bounded by one window per committed frame.
    // FAIL CLOSED: no switch, nothing armed, no flight, a torn flight record, an unusable clock or a zero timeout all
    // answer WITHDRAW NOW. A deferral is a decision to leave a VALID PDE standing and is granted only on evidence.
    // THE HOT-PATH COST, bounded deliberately: unmapVA is every client unmap, so nothing below the `kdArmed` test
    // runs for a context in which we have never written root[511] - which is EVERY context on an unarmed boot. On an
    // armed one the extra work is one uptime read and a scan of the (at most 16-entry) flight ring, against the
    // MM-window reads and the TLB invalidate this path already pays. n48_fr_defer_verdict reads no entry when
    // `kdArmed` is 0, and answers OFF immediately when the switch is 0, so leaving the clock unread decides nothing.
    //
    // C5 part 1 — ITEM 4: "DEFERS while ANY entry is live and
    // within its bound; may WITHDRAW only when EVERY entry has retired by its own fence, or on the [per-entry]
    // timeout." n48_fr_defer_verdict asks that of the WHOLE ring and answers one of n48_ksd_eval's own N48_KSD_*
    // verdicts, so every existing reader of `kdv` below (n48_ksd_defer, n48_ksd_name) is unchanged. At exactly one
    // live entry it reduces field for field to n48_ksd_eval's own single-flight answer — the budget-1 identity
    // gfx_flightring_test.cpp proves by driving both on the same fixture.
    const uint32_t kdArmed = (e->wrote && !e->withdrawn) ? 1u : 0u;
    uint32_t kdNowOk = 0u, kdEop = 0u, kdBlockingSeq = 0u;
    uint64_t kdNowUs = 0ull, kdBlockingAtUs = 0ull;
    uint32_t kdv = N48_KSD_NOW_NOTHING;
    // C5 part 2 — CAPTURED for the continuous build's own "withdrawal inside a
    // flight" stop below; read-only, exactly like every other use of this presence scan on this path (see the
    // comment on n48_fr_any_live's call just below: it is never depended on for the WITHDRAW/DEFER decision
    // itself, only here as a REPORTING signal, same footing as gKsD's other counters).
    uint32_t kdAnyLiveAtScan = 0u;
    // SWITCH 65, LATCHED ONCE FOR THIS CALL (this deferral decision): the expiry check below reads
    // this one value, never the switch's global again.
    const uint32_t ks65 = gKsEopExpOn ? 1u : 0u;
    if (kdArmed) {
        // ONE acquire fence before the ring is read AT ALL - gfx_flightring.h's own comment on n48_fr_entry explains
        // why this single fence, ahead of every scan below, covers every entry's `state` and `at_us` that this call
        // goes on to read (rather than needing one per entry): everything sequenced after it in program order on
        // THIS thread observes at least what the writer thread's own release fence (at the push, and at every later
        // transition) had published by the time this thread's most recent synchronising read happened.
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        // (an internal review note (B) item 2, Q1 route 1) THE RING SCAN RUNS BEFORE THE CLOCK IS READ, not
        // after. 0.0.443 read `drain_now_us()` here FIRST and scanned the ring inside n48_fr_defer_verdict SECOND,
        // so a push landing in between (a commit's gate stamp, on the OTHER thread) could hand the verdict a
        // `now_us` OLDER than that brand-new entry's own `at_us` - a future stamp purely from the reading order.
        // n48_fr_any_live is the cheap presence half of "the scan", run first; the clock is then read
        // UNCONDITIONALLY afterward (never skipped - n48_fr_any_live's own answer can go stale the instant it
        // returns, on a ring with no lock across threads, so nothing here may depend on believing it) and handed to
        // n48_fr_defer_verdict's own, authoritative second scan. This narrows, but on a lock-free ring can never
        // fully close, the window a push can land in between the two reads - which is exactly why the SECOND half
        // of this fix matters more: n48_fr_defer_verdict now treats ANY future stamp as age 0 (still-live, not
        // ring-wide TORN), so a residual race here can only ever make this call DEFER a little more readily, never
        // withdraw earlier than a race-free read would have.
        kdAnyLiveAtScan = n48_fr_any_live(&gKsRing);
        kdNowUs = drain_now_us();
        kdNowOk = kdNowUs ? 1u : 0u;
        kdv = n48_fr_defer_verdict(&gKsRing, gKsDeferOn ? 1u : 0u, kdNowOk, kdNowUs, kKsFlightUs,
                                   &kdBlockingSeq, &kdBlockingAtUs);
        // AT THE DEFERRAL'S EXPIRY, ASK THE FENCE FIRST. With switch 65 ON and the
        // verdict NOW_TIMEOUT, ks_eop_at_expiry reads the owned fence slot of every committed entry past its bound (a pure
        // MM-window read) and retires the ones that read OURS through the ring's own n48_fr_poll_entry, under gXdLock
        // (try-locked; busy = nothing read); if any retired it re-runs the scan, the clock and the verdict above into these
        // same locals, so EVERYTHING below - deferNow, the marker's release, APPLYING, withdrawnWhileLive, the withdrawal
        // itself - is decided from the verdict after the poll. Nothing retired: the locals are untouched (today's TIMEOUT).
        if (ks65 && kdv == N48_KSD_NOW_TIMEOUT)
            ks_eop_at_expiry(self, e->seq, e->unmapFires + 1u, &kdv, &kdAnyLiveAtScan, &kdNowUs, &kdNowOk,
                             &kdBlockingSeq, &kdBlockingAtUs);
        kdEop = (kdv == N48_KSD_NOW_EOP) ? 1u : 0u;
    }
    const uint32_t deferNow = n48_ksd_defer(kdv);
    if (kdArmed) gKsD.asks++;
    if (kdv == N48_KSD_NOW_TORN) gKsD.torn++;
    // (KEYSTONE-A-PRIME) THE EARLY RELEASE. `n48_ks_withdraw_hold(kdv)` is 0 for the ONE verdict
    // that leaves root[511] standing (N48_KSD_DEFER) and 1 for every other; a deferring call therefore drops the marker
    // HERE, before the entry read and the MM window, instead of holding it to the exit. Every other call is unchanged:
    // `held` is 1 and the single release at the exit below covers it exactly as 0.0.411's did.
    const uint32_t held = n48_ks_withdraw_hold(kdv);
    if (!held) kswin_unhold(kwTok);   // The flag cleared RIGHT BEFORE the release
    if (!held) ks_withdraw_leave_atomic(&e->ksWithdrawing);
    if (!held) kwTok = kswin_end(kwTok, e->seq, e->unmapFires + 1u, kdv);   // ... and the window ends RIGHT AFTER it (answers 0)

    e->unmapFires++;
    gUnmapFires++;
    // M4-DESC-KEXT-PORT (switch on only): a surface this context's translated frames wrote may be gone or re-used - the
    // ledger entries keyed by this context are no longer proof of anything.
    kswin_mark(kwTok);   // build 0.0.526 item 1 (D)
    if (gXdDescPort) gfxsrc_desc_unmap(e->seq, va, size);   //: the unmap's own range, not just its context
    kswin_part(kwTok, N48_KW_P_DESC, gXdDescPort ? 1u : 0u);

    // --- ENTRY SAMPLE. Both of these are plain derefs inside the object Apple
    // allocated, behind the identity check rule 35 demands.
    kswin_mark(kwTok);   // build 0.0.526 item 1 (E): the root, its entry count and root[511] through the MM window
    uint64_t rootAtEntry = 0;
    const char *why = "ok";
    const bool rootOk = vmctx_read_root(*e, rootAtEntry, &why);
    uint32_t entryCount = 0;
    if (rootOk)
        entryCount = *reinterpret_cast<volatile uint32_t *>(
            reinterpret_cast<uintptr_t>(self) + kVmCtxVmptCtlOff + kVmptEntryCountOff);
    // THE FALSIFIER, counted: if the field is already 0 when we are called, this hook
    // point is still too late and's caller enumeration is incomplete.
    if (rootOk && rootAtEntry == 0) gUnmapRootZeroAtEntry++;

    // root[511] through the MM window. This is the one expensive read on the path -
    // a blocking IOLock plus three MMIO accesses per dword - and it is EXACTLY what
    // the withdrawal itself will cost, so paying it here measures the real design
    // rather than a cheaper stand-in for it.
    uint64_t fbStart = 0, vramSize = 0;
    const bool haveAperture = navi48_vram_aperture(fbStart, vramSize);
    uint64_t rootOff = 0, slot511 = 0;
    bool offOk = false, slotRead = false;
    if (rootOk && rootAtEntry && haveAperture) {
        rootOff = vmib_to_vram_off(rootAtEntry, fbStart, vramSize, offOk);
        if (offOk) {
            uint32_t d[2] = { 0, 0 };
            if (navi48_vram_read_mm(rootOff + (uint64_t)kRingRootSlot * 8u, d, 2)) {
                slot511 = ((uint64_t)d[1] << 32) | d[0];
                slotRead = true;
            } else {
                gUnmapSlotReadFail++;
            }
        }
    }
    kswin_part(kwTok, N48_KW_P_ENTRY, 1u);

    const bool logThis = (gUnmapLogged < kUnmapLogCap);
    if (logThis) {
        gUnmapLogged++;
        uint32_t nValid = 0, nNonzero = 0;
        bool censusOk = false;
        // 16 MM-window batches. ONCE per boot, on the first fire we log - never per
        // call, which on this path would be ruinous.
        if (offOk && gUnmapLogged == 1)
            root_page_census(rootOff, nValid, nNonzero, censusOk);
        HWLOG("unmapva: ENTRY for ctx %p (create #%u, fire #%u of this context) va %#llx "
              "size %#llx - ctx+0x98+0x20 = %#018llx (%s); ctx+0x98+0x30 root-entry count "
              "= %u; root[511] @ vram+%#llx = %#018llx (%s); first-fire census %s: %u "
              "VALID, %u non-zero of 512. We have written %s for this context. %s",
              self, e->seq, e->unmapFires, (unsigned long long)va,
              (unsigned long long)size, (unsigned long long)rootAtEntry,
              rootOk ? "identity check passed" : why, entryCount,
              (unsigned long long)(rootOff + (uint64_t)kRingRootSlot * 8u),
              (unsigned long long)slot511,
              slotRead ? "read" : "NOT READ - no root, or the MM window refused",
              censusOk ? "read" : "not run", nValid, nNonzero,
              e->wrote ? "an entry" : "NOTHING",
              // This line used to end "THIS HOOK WRITES NOTHING - 0.0.252 is
              // observation only" unconditionally, true only until 0.0.253 added the withdrawal
              // and re-arm below. An eighth string that lied; it now says what this call will do.
              // A NINTH string, for the same reason as the eighth. With the in-flight
              // deferral on, "this call WITHDRAWS it below" is FALSE on a deferred fire - and a line that says a
              // write happened when none did is the exact instrument failure the project's rules list.
              // The verdict is computed ABOVE this log for no other reason than to keep this sentence true.
              !(e->wrote && !e->withdrawn)
                  ? "Nothing of ours is armed in this context, so this call writes nothing."
                  : deferNow
                      ? "OUR ENTRY IS ARMED AND THIS CALL WRITES NOTHING: a committed frame is IN FLIGHT, so the "
                        "withdrawal is DEFERRED and root[511] is left standing (see the `kstone-defer:` line)."
                      : "OUR ENTRY IS ARMED: this call WITHDRAWS it below (8-byte clear, G7-checked) and "
                        "re-arms it at the return if the root survives.");
    }

    // The APPLICATION of a recorded request: the window has ended and something of ours is still standing. It is
    // logged with the fire number and the time spent in flight, because those two numbers are what a reviewer needs
    // to tell a deferral that was applied from one that was simply never taken.
    if (kdArmed && !deferNow && e->ksDeferPending) {
        gKsD.applied++;
        if (kdv == N48_KSD_NOW_EOP) gKsD.appliedEop++;
        else if (kdv == N48_KSD_NOW_TIMEOUT) gKsD.appliedTimeout++;
        // NOTE WHAT "APPLYING" IS AND IS NOT. There is no new write here. The withdrawal that runs below is 0.0.253's,
        // byte for byte, on the same guard (rootwrite_withdraw_check) - the only thing the deferral ever did was make
        // an EARLIER call skip it. So "applied" means "the first call after the window took the withdrawal it always
        // would have taken", and a reviewer reading this line is reading a LOG, not a second code path.
        // (an internal review note (B) item 8) "THE FLIGHT" IS NAMED BY THE NEWEST PUSH (`gKsLastFlightSeq`),
        // not the oldest. 0.0.443 named this line's flight by `kdBlockingSeq` (the ring's OLDEST still-live entry),
        // which breaks's own falsifier ("must read the LAST committed seq") the instant a second commit is in
        // flight. The oldest blocking entry is kept as a SECOND field (still useful: it is the one actually still
        // running when the window closed).
        // build 0.0.473 item 2: about one per flight, so capped per continuous arm (N48_CM_CONT_LOG_APPLY_LINES);
        // gKsD.applied / appliedEop / appliedTimeout above still count every one, on every read.
        if (xd_cont_apply_line())
        HWLOG("kstone-defer: APPLYING the deferred withdrawal for ctx %p (create #%u, fire #%u) - %s. It was recorded "
              "at fire #%u against commit stamp %llu and %u fire(s) were deferred behind it; the NEWEST flight is "
              "token seq %u; the ring's oldest still-live entry (if any) is token seq %u (%s), %llu of %llu us bound "
              "when the window closed. The withdrawal below is 0.0.253's, unchanged - nothing new is written.",
              self, e->seq, e->unmapFires, n48_ksd_name(kdv), e->ksDeferAtFire,
              (unsigned long long)e->ksDeferAtUs, e->ksDeferFires, gKsLastFlightSeq, kdBlockingSeq,
              e->ksDeferAtUs == kdBlockingAtUs ? "the same frame" : "A DIFFERENT COMMIT - the flight record moved",
              (unsigned long long)(kdBlockingAtUs && kdNowUs >= kdBlockingAtUs ? kdNowUs - kdBlockingAtUs : 0ull),
              (unsigned long long)kKsFlightUs);
        e->ksDeferPending = 0; e->ksDeferFires = 0; e->ksDeferAtFire = 0; e->ksDeferAtUs = 0;
    }
    if (deferNow) {
        gKsD.deferrals++;
        e->ksDeferFires++;
        if (!e->ksDeferPending) {
            gKsD.requests++;
            e->ksDeferPending = 1; e->ksDeferAtFire = e->unmapFires; e->ksDeferAtUs = kdBlockingAtUs;
        }
        if (gKsD.lines < kKsDeferLogCap) {
            gKsD.lines++;
            // The NEWEST flight (gKsLastFlightSeq) is named beside the oldest still-blocking
            // entry (kdBlockingSeq) - see the APPLYING line's comment above for why the oldest alone is wrong.
            HWLOG("kstone-defer: DEFERRED for ctx %p (create #%u, fire #%u) va %#llx size %#llx - %s. root[511] @ "
                  "vram+%#llx is LEFT STANDING at %#018llx: NO clear, NO hdp flush, NO TLB invalidate. Newest flight "
                  "token seq %u, oldest blocking seq %u committed %llu us ago, bound %llu us, end-of-pipe observed "
                  "%u. Apple's original unmapVA still runs immediately below. Deferred fires for this request: %u.",
                  self, e->seq, e->unmapFires, (unsigned long long)va, (unsigned long long)size, n48_ksd_name(kdv),
                  (unsigned long long)(rootOff + (uint64_t)kRingRootSlot * 8u), (unsigned long long)slot511,
                  gKsLastFlightSeq, kdBlockingSeq, (unsigned long long)(kdNowUs - kdBlockingAtUs),
                  (unsigned long long)kKsFlightUs, kdEop, e->ksDeferFires);
        }
    }
    // THE IN-WINDOW FAULT-STATUS READ. GCVM_L2_PROTECTION_FAULT_STATUS_LO32 is FIRST-FAULT
    // LATCHED, so a single sample inside the window cannot tell a fault that latched THERE from one latched minutes
    // earlier. Two samples can: `open` is taken immediately after the clear + flush + invalidate, `close` just before
    // the re-arm writes the entry back. A transition from ZERO at `open` to non-zero at `close` is the one log line
    // that settles whether PA's write fell INSIDE a withdrawal window or beside one - no second run required.
    // READ-ONLY: vm_fault_read is the ONE reader this kext has, it writes nothing and clears nothing.
    uint32_t fwOpenLo = 0u, fwOpenOk = 0u, fwOpened = 0u;
    // --- THE WITHDRAWAL, PREDICATE-FREE BY DESIGN.
    //
    // We do not try to guess whether THIS call will free the root. That is decided
    // inside unmapVMPT's recursion at be12481/be12485, after we have already run, and
    // r89 measured the root surviving 10 of 11 unmaps - so a guess would be wrong far
    // more often than right. Instead we take our entry down on ANY unmap of an armed
    // context and put it back at the return if the page survived. That is safe by
    // construction: rootwrite_withdraw_check can only ever authorise zeroing the exact
    // eight bytes we wrote, in the page we wrote them into, while the context still
    // names that page. It can never touch an Apple entry or another client's page.
    //
    // `&& !deferNow` is the ONLY change to this condition, and with the switch off n48_ksd_eval cannot
    // return N48_KSD_DEFER, so `deferNow` is 0 on every path and this reads exactly as 0.0.383's did.
    // C5 part 2 — "A WITHDRAWAL INSIDE A FLIGHT". This IS the withdrawal (the
    // block below runs); `deferNow` is false (nothing deferred it) yet the ring's own presence scan, taken at the
    // top of this call, still saw a live entry - so this withdrawal did not happen because the ring was clean
    // (NOW_EOP / NOW_NOT_IN_FLIGHT), it happened DESPITE a flight still showing, on one of the three verdicts that
    // fall back to 0.0.383's unconditional withdraw (NOW_TIMEOUT the bound expired, NOW_TORN the ring could not be
    // trusted, NOW_OFF the switch is off). Counted here, read-only, for the continuous build's judged-frame-top
    // comparison (n48_cm_shot_stop_if_rose); it gates nothing on this path.
    if (kdArmed && !deferNow && kdAnyLiveAtScan &&
        (kdv == N48_KSD_NOW_TIMEOUT || kdv == N48_KSD_NOW_TORN || kdv == N48_KSD_NOW_OFF))
        gKsD.withdrawnWhileLive++;
    kswin_mark(kwTok);   // build 0.0.526 item 1 (W): recorded only when the clear ran (fwOpened)
    if (e->wrote && !e->withdrawn && !deferNow) {
        RootWithdrawInputs wi;
        memset(&wi, 0, sizeof(wi));
        wi.wrote           = e->wrote;
        wi.withdrawn       = e->withdrawn;
        wi.slotRead        = slotRead ? 1u : 0u;
        wi.rootNow         = rootAtEntry;
        wi.rootPageAtWrite = e->rootPageAtWrite;
        wi.slot511         = slot511;
        wi.rootWritten     = e->rootWritten;
        const uint32_t wv = rootwrite_withdraw_check(&wi);
        if (wv == kRootWithdrawOk && offOk) {
            // LOW dword first, so VALID drops before the address does - the exact
            // reverse of the arming order, for the same torn-entry reason.
            const uint32_t zero = 0;
            const uint64_t at = rootOff + (uint64_t)kRingRootSlot * 8u;
            n48_wc_bump(&gN48WcGen, N48_WC_B_KS_WITHDRAW);   // (switch 98) the keystone's root[511] clear
            const bool wLo = navi48_vram_write_mm(at, &zero, 1);
            const bool wHi = navi48_vram_write_mm(at + 4, &zero, 1);
            uint32_t b[2] = { 0xffffffffu, 0xffffffffu };
            const bool rb = navi48_vram_read_mm(at, b, 2);
            const uint64_t after = ((uint64_t)b[1] << 32) | b[0];
            const bool hdp = navi48_hdp_flush_now();
            // THE INVALIDATE IS FOR THE VMID THIS ENTRY WAS ARMED ON. Until the 2
            // was written into the call, exactly as the arm path's was before threaded it; retired the
            // keystone's VMID-2 narrowing, so an entry armed on a non-2 VMID would have been taken down behind a
            // flush of VMID 2's TLB - the wrong TLB, silently. PROVABLY INERT FOR EVERY OTHER ENTRY: every arm
            // goes through rootwrite_arm_context, which records the VMID it actually invalidated, and that is
            // kRootArmDefaultTlbVmid (2) for all four callers that do not supply one. The zero fallback covers the
            // only other case - an entry recorded but not yet invalidated - with the literal this line has always
            // passed. Same call, same flush type, same position in the sequence.
            const uint32_t wvm = e->tlbVmidAtWrite ? e->tlbVmidAtWrite : 2u;
            const bool tlb = navi48_gmc_flush_tlb_vmid(wvm, 0);
            e->withdrawn = 1;
            // Nothing of ours is standing now, so there is no acknowledged mapping left to claim. The VMID is kept
            // so the re-arm below knows whose TLB to invalidate when it puts the entry back.
            e->tlbAckAtWrite = 0;
            gWithdrawals++;
            if (!tlb) gSlotTlbNoAck++;
            // THE WINDOW IS NOW OPEN: root[511] is zero, the HDP is flushed and the armed
            // VMID's TLB has been told. This is the FIRST of the two fault-status samples; the second is taken at
            // the top of the re-arm below, just before the entry goes back. READ-ONLY, nothing cleared.
            fwOpenOk = vm_fault_read(&fwOpenLo, nullptr, nullptr, nullptr);
            fwOpened = 1u;
            gKsD.windows++;
            if (gWithdrawLogged < kUnmapLogCap) {
                gWithdrawLogged++;
                uint32_t gpm = 0, pg = 0;   // Gfx power at THIS write too (read-only)
                (void)rootwrite_read_rlc_power(gpm, pg);
                HWLOG("unmapva: WITHDRAWN for ctx %p (create #%u, fire #%u) - root[511] @ "
                      "vram+%#llx cleared LOW dword first (lo %s, hi %s), reads back %#018llx "
                      "(%s); hdp %s, GFXHUB vmid-%u TLB invalidate %s; RLC_GPM_STAT %#010x RLC_PG_CNTL "
                      "%#010x. Our entry is DOWN before "
                      "Apple's arena return, so if this call frees the page it goes back clean.",
                      self, e->seq, e->unmapFires, (unsigned long long)at,
                      wLo ? "ok" : "FAILED", wHi ? "ok" : "FAILED",
                      (unsigned long long)after,
                      (rb && after == 0) ? "ZERO as intended"
                                         : "NOT ZERO - the clear did not take",
                      hdp ? "ok" : "FAILED", wvm, tlb ? "ok" : "FAILED", gpm, pg);
            }
        } else {
            gWithdrawRefusals++;
            if (xd_cont_refusal_line())   // 0.0.473 item 2: per-arm capped under a continuous arm; counted above
            HWLOG("unmapva: WITHDRAWAL REFUSED for ctx %p (create #%u, fire #%u) - verdict %u "
                  "(1 not armed, 2 slot unread, 3 page moved, 4 G7 the slot is not ours), "
                  "offset resolved %s. root now %#018llx, page we wrote %#018llx, slot511 "
                  "%#018llx, we wrote %#018llx. NOTHING was written - a refusal always leaves "
                  "the page untouched, which is the safe side of this guard.",
                  self, e->seq, e->unmapFires, wv, offOk ? "yes" : "NO",
                  (unsigned long long)rootAtEntry, (unsigned long long)e->rootPageAtWrite,
                  (unsigned long long)slot511, (unsigned long long)e->rootWritten);
        }
    }

    kswin_part(kwTok, N48_KW_P_WD, fwOpened);

    // --- DELEGATE.
    kswin_mark(kwTok);   // build 0.0.526 item 1 (O)
    const uint64_t rc = reinterpret_cast<Fn>(gOrigUnmapVA)(self, va, size);
    kswin_part(kwTok, N48_KW_P_ORIG, 1u);

    // --- RETURN SAMPLE, and this is the measurement. unmapVA does not delete the
    // context (releaseVMContext does, later), so the object is still alive and the
    // identity check still applies. be1252a is what zeroes this field, downstream of
    // the arena return at freeVmBlock 0xbe11874 - so a field that WAS non-zero and
    // now reads 0 is Apple telling us, after the fact, that THIS call freed the root
    // page. That needs no predicate at entry, which is the point.
    uint64_t rootAtReturn = 0;
    const char *why2 = "ok";
    const bool rootOk2 = vmctx_read_root(*e, rootAtReturn, &why2);
    const bool freedByThisCall = rootOk && rootAtEntry && rootOk2 && rootAtReturn == 0;
    if (freedByThisCall) gUnmapRootFreed++;
    if (freedByThisCall) ws_note_gone(e->seq, e->ctx, "unmapVA freed its root");   // A no-op unless it is WindowServer's
    else if (rootOk2 && rootAtReturn) gUnmapRootSurvived++;

    // --- RE-ARM. r89 measured this as the COMMON case, not a rare
    // correction: the root survived 10 of 11 unmaps. rootAtReturn == 0 is Apple's OWN
    // signal that it freed the page inside this call (be1252a zeroes the field
    // downstream of the arena return at be11874), and in that case we do NOTHING -
    // our entry died with the page, which is precisely the outcome this design wants.
    // We leave the record marked DOWN there, so a later unmap refuses cleanly on
    // "page moved" rather than writing at an address Apple has already reallocated.
    const uint32_t kwRe = (e->wrote && e->withdrawn) ? 1u : 0u;   // build 0.0.526 item 1 (R): the branch below runs
    kswin_mark(kwTok);
    if (e->wrote && e->withdrawn) {
        // THE SECOND FAULT-STATUS SAMPLE, CLOSING THE WINDOW THIS CALL OPENED. The register
        // is first-fault LATCHED and nothing here clears it, so ONE sample can never say WHEN a fault latched. The
        // PAIR can: ZERO at the open and non-zero at the close means the fault latched INSIDE the window in which
        // root[511] was absent and the TLB had been told so. That is arm3's and arm10's condition, and this line is
        // the single piece of evidence that decides whether the NACK fell inside a window or beside one.
        if (fwOpened) {
            uint32_t fwLo = 0u, fwHi = 0u, fwALo = 0u, fwAHi = 0u;
            const uint32_t fwOk = vm_fault_read(&fwLo, &fwHi, &fwALo, &fwAHi);
            const bool latched = (fwOpenOk && fwOpenLo == 0u && fwOk && fwLo != 0u);
            if (latched) gKsD.latchedInWindow++;
            // A transition can happen AT MOST ONCE per `accel faultclear` (the latch is never cleared here), so the
            // discovery line is deliberately outside the cap - a cap that could hide it would hide the measurement.
            if (latched || gKsD.lines < kKsDeferLogCap) {
                if (!latched) gKsD.lines++;
                const uint64_t fva = (((uint64_t)(fwAHi & 0xFu) << 32) | fwALo) << 12;
                HWLOG("kstone-window: ctx %p (create #%u, fire #%u) - GCVM_L2_PROTECTION_FAULT_STATUS_LO32 at the "
                      "OPEN of this withdrawal window (after the clear + hdp + vmid-%u invalidate) %#010x (%s), at "
                      "the CLOSE (before the re-arm) %#010x (%s). %s VMID %u, walker error %u, permission %#x, "
                      "mapping %u, CID %#x, %s; FAULT ADDR -> VA %#llx. Windows %llu, latched-in-window %llu.",
                      self, e->seq, e->unmapFires, e->tlbVmidAtWrite ? e->tlbVmidAtWrite : 2u,
                      fwOpenLo, fwOpenOk ? "read" : "NOT READ", fwLo, fwOk ? "read" : "NOT READ",
                      latched ? "*** A FAULT LATCHED INSIDE THIS WINDOW - the mapping was ABSENT when it faulted ***"
                              : (fwOk && fwLo != 0u) ? "(already latched before this window opened - proves nothing "
                                                       "about this window)"
                                                     : "(no fault latched)",
                      (fwLo >> 20) & 0xFu, (fwLo >> 1) & 7u, (fwLo >> 4) & 0xFu, (fwLo >> 8) & 1u,
                      (fwLo >> 9) & 0x1FFu, ((fwLo >> 18) & 1u) ? "write" : "read", (unsigned long long)fva,
                      (unsigned long long)gKsD.windows, (unsigned long long)gKsD.latchedInWindow);
            }
        }
        uint64_t rootOff2 = 0, slotNow = 0;
        bool offOk2 = false, slotRead2 = false;
        if (rootOk2 && rootAtReturn && haveAperture) {
            rootOff2 = vmib_to_vram_off(rootAtReturn, fbStart, vramSize, offOk2);
            if (offOk2) {
                uint32_t d2[2] = { 0, 0 };
                if (navi48_vram_read_mm(rootOff2 + (uint64_t)kRingRootSlot * 8u, d2, 2)) {
                    slotNow = ((uint64_t)d2[1] << 32) | d2[0];
                    slotRead2 = true;
                }
            }
        }
        RootRearmInputs ri;
        memset(&ri, 0, sizeof(ri));
        ri.withdrawn       = e->withdrawn;
        ri.slotRead        = slotRead2 ? 1u : 0u;
        ri.rootAtEntry     = rootAtEntry;
        ri.rootAtReturn    = rootAtReturn;
        ri.rootPageAtWrite = e->rootPageAtWrite;
        ri.slot511         = slotNow;
        const uint32_t rv = rootwrite_rearm_check(&ri);
        if (rv == kRootRearmOk && offOk2) {
            // HIGH dword first, then LOW - the low dword carries VALID, so the entry is
            // never briefly live with a garbage upper half (review.3).
            const uint64_t want = e->rootWritten;
            const uint32_t hiDw = (uint32_t)(want >> 32);
            const uint32_t loDw = (uint32_t)(want & 0xffffffffull);
            const uint64_t at   = rootOff2 + (uint64_t)kRingRootSlot * 8u;
            n48_wc_bump(&gN48WcGen, N48_WC_B_KS_ARM);   // (switch 98) the keystone's root[511] re-arm
            const bool wHi = navi48_vram_write_mm(at + 4, &hiDw, 1);
            const bool wLo = navi48_vram_write_mm(at,     &loDw, 1);
            uint32_t b2[2] = { 0, 0 };
            const bool rb = navi48_vram_read_mm(at, b2, 2);
            const uint64_t back = rb ? (((uint64_t)b2[1] << 32) | b2[0]) : 0;
            const bool hdp = navi48_hdp_flush_now();
            // The same threading as the withdrawal above, and the one that MATTERS most -
            // this call puts the entry BACK, so whatever it leaves recorded is what the keystone's idempotent
            // (ALREADY) path will later be asked to trust. An entry re-armed behind VMID 2's TLB while bound on
            // VMID 3 used to look, to every reader we had, exactly like a correctly re-armed one.
            const uint32_t rvm = e->tlbVmidAtWrite ? e->tlbVmidAtWrite : 2u;
            const bool tlb = navi48_gmc_flush_tlb_vmid(rvm, 0);
            e->withdrawn = 0;
            e->tlbVmidAtWrite = rvm;
            e->tlbAckAtWrite  = tlb ? 1u : 0u;
            gRearms++;
            if (!tlb) gSlotTlbNoAck++;
            if (gRearmLogged < kUnmapLogCap) {
                gRearmLogged++;
                uint32_t gpm = 0, pg = 0;   // Gfx power at THIS write too (read-only)
                (void)rootwrite_read_rlc_power(gpm, pg);
                HWLOG("unmapva: RE-ARMED for ctx %p (create #%u, fire #%u) - the root SURVIVED "
                      "this unmap, so root[511] @ vram+%#llx <- %#018llx (high dword %s, then "
                      "low %s), reads back %#018llx -> %s; hdp %s, vmid-%u tlb %s; RLC_GPM_STAT %#010x "
                      "RLC_PG_CNTL %#010x. Withdrawals %u, re-arms %u.",
                      self, e->seq, e->unmapFires, (unsigned long long)at,
                      (unsigned long long)want, wHi ? "ok" : "FAILED", wLo ? "ok" : "FAILED",
                      (unsigned long long)back,
                      (rb && back == want) ? "MATCHES what we wrote"
                                           : "MISMATCH - treat this boot as void",
                      hdp ? "ok" : "FAILED", rvm, tlb ? "ok" : "FAILED", gpm, pg, gWithdrawals, gRearms);
            }
        } else if (rv == kRootRearmRootFreed) {
            gRearmSkippedFreed++;
            if (gRearmLogged < kUnmapLogCap) {
                gRearmLogged++;
                HWLOG("unmapva: RE-ARM SKIPPED for ctx %p (create #%u) - Apple FREED the root "
                      "inside this call (ctx+0x98+0x20 reads 0), so our entry went with the "
                      "page and there is nothing to put back. THIS IS THE INTENDED TEARDOWN "
                      "OUTCOME: the page returns to Apple's arena clean. Withdrawals %u, "
                      "re-arms %u, skipped-because-freed %u.",
                      self, e->seq, gWithdrawals, gRearms, gRearmSkippedFreed);
            }
        } else {
            gRearmRefusals++;
            if (xd_cont_refusal_line())   // 0.0.473 item 2: per-arm capped under a continuous arm; counted above
            HWLOG("unmapva: RE-ARM REFUSED for ctx %p (create #%u, fire #%u) - verdict %u "
                  "(1 not withdrawn, 3 root moved, 4 slot taken, 5 slot unread), offset "
                  "resolved %s. root at entry %#018llx, at return %#018llx, page we wrote "
                  "%#018llx, slot511 now %#018llx. NOTHING was written; our mapping stays "
                  "DOWN, which is the safe side.",
                  self, e->seq, e->unmapFires, rv, offOk2 ? "yes" : "NO",
                  (unsigned long long)rootAtEntry, (unsigned long long)rootAtReturn,
                  (unsigned long long)e->rootPageAtWrite, (unsigned long long)slotNow);
        }
    }
    kswin_part(kwTok, N48_KW_P_REARM, kwRe);

    // ═══════════════════════════════════════════════════════════════════════════════════════════════════════════════
    // THE ONE HAZARD THE DEFERRAL ADDS, AND IT IS REPORTED, NEVER SWALLOWED.
    // We deferred this call's withdrawal and Apple freed the root page INSIDE it. The page has already gone back to
    // Apple's arena with our VALID PDE standing at index 511 and there is nothing left to write to - the withdrawal
    // that would have cleaned it is the one we did not take. UNCONDITIONAL, outside every cap, for the same reason
    // the teardown line below is: a cap that could hide this would hide the one thing a reviewer must see.
    // The record is RETIRED here (`withdrawn = 1` with nothing standing of ours in any page we still own), so no
    // later fire can write into an address Apple has reallocated - which is exactly what 0.0.253's freed branch does.
    if (freedByThisCall && e->ksDeferPending) {
        gKsD.freedUnderDefer++;
        // Named by the NEWEST flight (gKsLastFlightSeq), with the oldest still-blocking entry
        // (kdBlockingSeq) as a second field - see the APPLYING line's comment above.
        HWLOG("kstone-defer: *** DEFERRED WITHDRAWAL LOST TO A FREE *** ctx %p (create #%u, fire #%u) - the root page "
              "%#018llx was FREED inside a call whose withdrawal we deferred (recorded at fire #%u, %u fire(s) "
              "deferred). Newest flight token seq %u, oldest blocking seq %u. Our entry %#018llx is STILL IN THAT "
              "PAGE and the page is back in Apple's arena; nothing can clear it now. THIS IS THE HAZARD THE BOUNDED "
              "DEFERRAL TRADES FOR NOT HANGING THE ENGINE - bounded to one window per committed frame, counter: "
              "%llu. The record is retired; no later fire will write at this address. Deferrals %llu over %llu "
              "request(s), applied %llu.",
              self, e->seq, e->unmapFires, (unsigned long long)rootAtEntry, e->ksDeferAtFire, e->ksDeferFires,
              gKsLastFlightSeq, kdBlockingSeq, (unsigned long long)e->rootWritten,
              (unsigned long long)gKsD.freedUnderDefer, (unsigned long long)gKsD.deferrals,
              (unsigned long long)gKsD.requests, (unsigned long long)gKsD.applied);
        e->withdrawn = 1;
        e->tlbAckAtWrite = 0;
        e->ksDeferPending = 0; e->ksDeferFires = 0; e->ksDeferAtFire = 0; e->ksDeferAtUs = 0;
    }

    // The teardown call is the ONE this increment turns on, and it is rare - at most
    // once per context - so it is logged UNCONDITIONALLY, outside the cap that bounds
    // the routine traffic. A cap that could hide this line would hide the entire
    // reason the boot was spent.
    if (freedByThisCall) {
        HWLOG("unmapva: *** ROOT FREED BY THIS CALL *** ctx %p (create #%u, fire #%u) - "
              "ctx+0x98+0x20 was %#018llx at entry (root-entry count %u, root[511] "
              "%#018llx) and reads %#018llx at return. Apple returned the page to its "
              "arena inside this call (unmapVMPT be1251c freeVmBlock, then be1252a zeroes "
              "the field), so THIS call's ENTRY was the last instant the page was ours. "
              "Fires %u, freed %u, survived %u, zero-at-entry %u, slot-read failures %u. "
              "NOTHING was written.",
              self, e->seq, e->unmapFires, (unsigned long long)rootAtEntry, entryCount,
              (unsigned long long)slot511, (unsigned long long)rootAtReturn,
              gUnmapFires, gUnmapRootFreed, gUnmapRootSurvived, gUnmapRootZeroAtEntry,
              gUnmapSlotReadFail);
    } else if (logThis) {
        HWLOG("unmapva: return for ctx %p (create #%u, fire #%u) - ctx+0x98+0x20 = "
              "%#018llx (%s). The root SURVIVED this unmap, so a withdrawal taken at this "
              "call's entry would have to be RE-ARMED here. Fires %u, freed %u, survived "
              "%u, zero-at-entry %u.",
              self, e->seq, e->unmapFires, (unsigned long long)rootAtReturn,
              rootOk2 ? "identity check passed" : why2,
              gUnmapFires, gUnmapRootFreed, gUnmapRootSurvived, gUnmapRootZeroAtEntry);
    }

    // (KEYSTONE-A-PRIME) THE MARKER IS RELEASED AT THE ONE EXIT OF THIS HOOK, BUT ONLY WHEN THIS
    // CALL HELD IT. There is exactly ONE exit below the scope check above, this return; the withdrawal branch
    // (cleared/refused), the delegate to Apple, the re-arm branch (re-armed / skipped-because-freed / refused) and the
    // deferred-withdrawal-lost-to-a-free branch ALL converge here. A call that decided DEFER released the marker at its
    // decision (above) and `held` is 0, so it is NOT released a second time. Every other call has `held` 1 and releases
    // it HERE, AFTER those branches, so the keystone is refused for the whole clear -> Apple's unmapVA -> re-arm span
    // and is released only once something of ours is standing again (or nothing ever will be). 0.0.411 released it here
    // for every call; the `held` guard is the other half of option A′. __ATOMIC_SEQ_CST matches the set.
    // (E4) the decrement is SATURATING — it counts this call out and never goes below zero, so an overlapping
    // unmap that is still inside its window keeps the marker non-zero and the keystone still refused for it.
    if (held) kswin_unhold(kwTok);   // The flag cleared RIGHT BEFORE the release
    if (held) ks_withdraw_leave_atomic(&e->ksWithdrawing);
    if (held) (void)kswin_end(kwTok, e->seq, e->unmapFires, kdv);   // ... and the window ends RIGHT AFTER it

    return rc;
}

// ---------------------------------------------------------------------------
// AMDHWVMContext slot 36 (mapVA): THE ARM POINT.
//
// r91 proved the arm cannot be placed from a step list. Three requirements
// cannot all hold there: the render translate must precede sdmamap (rule 65), our
// entry must be live before the draw executes (which is after sdmamap), and the root
// page does not EXIST until after sdmamap, because Apple's mapVA and the CONTEXT2
// write that names it both ride the SDMA packets our own takeover releases. r91
// measured the last of those directly - CONTEXT2 read 0 through step 20 and
// 0x3d6c00000 only by step 28 - and also killed the cheap repair: at those moments no
// live context had a root either, so there was nothing to arm by ANY predicate.
//
// So the arm moves onto Apple's own timeline. mapVA is what lazily allocates the root
//, so the instant ctx->0x98+0x20 goes from zero to non-zero is the first moment
// there is anything to arm at all - and it happens inside a call we already own, on a
// vtable we already copy per object.
//
// G1-G6 run UNCHANGED at that instant. The one check that cannot run here is the
// verb's "the object's root agrees with the CONTEXT2 register", because CONTEXT2 is
// routinely still zero at this point. That property is not abandoned: the render
// path's liveness guard reads CONTEXT2 and requires root[511] to hold our
// PDE before it will drive the rings from our mapping - so agreement is proven by
// OBSERVATION later, rather than assumed now.
static uint64_t hook_mapVA(void *self, uint64_t va, void *mem, uint64_t a, uint64_t b,
                           uint64_t flags) {
    typedef uint64_t (*Fn)(void *, uint64_t, void *, uint64_t, uint64_t, uint64_t);
    // (switch 98, gfx_wc98.h) FIRST, for ANY context: a remap is in flight from here to EVERY return (RAII).
    const Wc98Remap<N48_WC_B_MAP_IN, N48_WC_B_MAP_OUT> wcRemap;

    VmCtxObs *e = vmctx_find(self);
    // SCOPED and cheap first, exactly as the unmapVA hook is: a context we never
    // recorded at slot 40 is none of our business, and mapVA is not a cold path.
    if (!e || e->state != 1)
        return reinterpret_cast<Fn>(gOrigMapVA)(self, va, mem, a, b, flags);

    e->mapFires++;
    gMapFires++;

    // Sample the root BEFORE, so the transition can be recognised afterwards.
    uint64_t rootBefore = 0;
    const char *why1 = "ok";
    (void)vmctx_read_root(*e, rootBefore, &why1);

    const uint64_t rc = reinterpret_cast<Fn>(gOrigMapVA)(self, va, mem, a, b, flags);
    if (gT0On) t0src_map_note(e->seq, e->pid, va, mem, a, b, flags, rc);   // build 0.0.524 item 3 (switch 79): AFTER Apple's mapVA

    uint64_t rootAfter = 0;
    const char *why2 = "ok";
    const bool idOk = vmctx_read_root(*e, rootAfter, &why2);

    // (review change 3) THE BLOCK-CLEAR WITNESS. On the root's zero ->
    // non-zero transition, record the page and what root[0] reads at this instant - BEFORE
    // any arm is attempted, and whatever the arm decides. READ-ONLY: one 8-byte MM-window
    // read, once per root allocation. Apple's clearWithDMA of this page was queued inside
    // the call that just returned and runs later on the SDMA drain, so root[0] is
    // expected to read ZERO here (wsgc1, WindowServer create #7: "root[0] = 0").
    if (idOk && rootBefore == 0 && rootAfter != 0) {
        uint64_t fbS = 0, vrS = 0;
        bool offOk = false;
        uint32_t d0[2] = { 0, 0 };
        const bool ap = navi48_vram_aperture(fbS, vrS);
        const uint64_t ro = ap ? vmib_to_vram_off(rootAfter, fbS, vrS, offOk) : 0ull;
        const bool rd = ap && offOk && navi48_vram_read_mm(ro, d0, 2);
        e->xSeen = 1;
        e->xRoot = rootAfter;
        e->xEnt0 = rd ? (((uint64_t)d0[1] << 32) | d0[0]) : 0ull;
        e->xEnt0Read = rd ? 1u : 0u;
        HWLOG("mapva: TRANSITION WITNESS ctx %p (create #%u, pid %d %s) - root APPEARED %#018llx; "
              "root[0] at this instant %s %#018llx. G5 later requires this to be ZERO and root[0] to be "
              "a live arena PDE at the write: zero-then/live-now means Apple's deferred block-clear of "
              "this page has executed. READ-ONLY.",
              self, e->seq, e->pid, e->pname, (unsigned long long)rootAfter,
              rd ? "reads" : "COULD NOT BE READ (no witness - G5 will refuse)", (unsigned long long)e->xEnt0);
    }

    RootArmTriggerInputs ti;
    memset(&ti, 0, sizeof(ti));
    ti.ctxLive      = (e->state == 1) ? 1u : 0u;
    ti.identityOk   = idOk ? 1u : 0u;
    ti.alreadyWrote = e->wrote;
    ti.rootBefore   = rootBefore;
    ti.rootAfter    = rootAfter;
    const uint32_t tv = rootwrite_arm_trigger(&ti);

    if (gMapLogged < kUnmapLogCap) {
        gMapLogged++;
        HWLOG("mapva: ctx %p (create #%u, fire #%u) va %#llx - ctx+0x98+0x20 %#018llx -> "
              "%#018llx (%s); trigger %u (0 ARM NOW, 1 not ours, 2 already armed, 3 no "
              "transition). We have written %s for this context.",
              self, e->seq, e->mapFires, (unsigned long long)va,
              (unsigned long long)rootBefore, (unsigned long long)rootAfter,
              idOk ? "identity check passed" : why2, tv,
              e->wrote ? "an entry" : "NOTHING");
    }

    // A GLOBAL CAP, because G1's idempotence is PER CONTEXT.
    //
    // mapVA fires for every context we record, and r89/r91 saw six or seven created per
    // boot, so without this the arm would fire once per context and our entry would land
    // in several root tables. Each such write is still fully guarded and still withdraws
    // itself through that context's own unmapVA, so this is not a safety hole - but
    // "bounded by however many contexts Apple happens to create" is bounded by luck.
    // We cannot know at mapVA time which context VMID 2 will end up using, so we do not
    // try to pick one; we bound the total and report it.
    if (tv == kRootArmOk && gArmed >= kArmMaxContexts) {
        // COUNTED, not just logged: the driver log stops accepting lines at capacity
        // (rule 27), and a bound that silently declined to arm would otherwise be
        // indistinguishable from a bound that was never reached.
        gArmSkippedCap++;
        HWLOG("mapva: ARM SKIPPED for ctx %p (create #%u) - %u context(s) already armed, at the "
              "cap of %u; skipped %u so far. Nothing was written. The cap exists because G1's "
              "idempotence is per context, not global.",
              self, e->seq, gArmed, kArmMaxContexts, gArmSkippedCap);
    } else if (tv == kRootArmOk) {
        gArmAttempts++;
        // THE ARM: the same G1-G6, against this context, at the instant its root
        // appeared - and the same two-call high-dword-first write, because it is
        // literally the same function the verb calls.
        const uint32_t g = rootwrite_arm_context(e, rootAfter, /*perform=*/true,
                                                 /*fromHook=*/true);
        if (g == kRootWriteOk) gArmed++;
        else { gArmRefused++; gArmLastGuard = g; }
        HWLOG("mapva: *** ARM ATTEMPT *** ctx %p (create #%u) - the root APPEARED inside "
              "this call (%#018llx), which showed is the only moment a step list "
              "cannot reach. Guard verdict %u (%s). Arms so far: %u attempted, %u armed, "
              "%u refused (last refusing guard G%u).",
              self, e->seq, (unsigned long long)rootAfter, g,
              g == kRootWriteOk ? "every guard passed - WRITTEN"
                                : "REFUSED - nothing was written",
              gArmAttempts, gArmed, gArmRefused, gArmLastGuard);
    }

    return rc;
}

// Install our patched AMDHWVMContext vtable on ONE object. Same mechanism, same
// guards and same failure posture as patch_vmm above: verify the geometry against
// two independent anchors first, and on any mismatch patch NOTHING and carry on.
// A refusal here costs the withdrawal, so the root write refuses too (G1 keys on
// our record, and hw_hook_root_write additionally requires the hook to be live).
static bool patch_vmctx(VmCtxObs *e) {
    if (!e || !e->ctx) return false;
    void ***slot = reinterpret_cast<void ***>(e->ctx);
    void  **vt   = *slot;
    if (reinterpret_cast<uintptr_t>(vt) < kKernelHalfBase) {
        gVmCtxPatchFail++;
        HWLOG("vmctx-patch: ctx %p vtable %p is not a kernel pointer - REFUSING",
              e->ctx, vt);
        return false;
    }

    const uintptr_t hk = reinterpret_cast<uintptr_t>(vt[kUnmapVASlot]);
    const uintptr_t an = reinterpret_cast<uintptr_t>(vt[kVmCtxAnchorSlot]);
    const uintptr_t mp = reinterpret_cast<uintptr_t>(vt[kMapVASlot]);
    // Slot 36 is checked on exactly the same terms as 37 and 38 - its own page
    // offset AND its distance to its neighbour. Three mutually-anchored slots, so a
    // vtable that is not this class fails on all three rather than being half-patched.
    if (hk < kKernelHalfBase || an < kKernelHalfBase || mp < kKernelHalfBase ||
        (hk & 0xFFF) != kUnmapVAPageOff || (an & 0xFFF) != kVmCtxAnchorPageOff ||
        (mp & 0xFFF) != kMapVAPageOff ||
        (long)(an - hk) != kVmCtxDeltaAnchorToHook ||
        (long)(hk - mp) != kVmCtxDeltaUnmapToMap) {
        gVmCtxPatchFail++;
        HWLOG("vmctx-patch: ctx %p AMDHWVMContext vtable geometry MISMATCH - mapVA %p "
              "(page offset %#lx, expected %#lx), unmapVA "
              "%p (page offset %#lx, expected %#lx), anchor pageOffPD %p (page offset "
              "%#lx, expected %#lx), deltas %#lx/%#lx expected %#lx/%#lx - REFUSING. The "
              "context keeps Apple's own vtable and nothing of ours runs on it.",
              e->ctx, (void *)mp, (unsigned long)(mp & 0xFFF),
              (unsigned long)kMapVAPageOff,
              (void *)hk, (unsigned long)(hk & 0xFFF),
              (unsigned long)kUnmapVAPageOff, (void *)an,
              (unsigned long)(an & 0xFFF), (unsigned long)kVmCtxAnchorPageOff,
              (long)(an - hk), (long)(hk - mp),
              kVmCtxDeltaAnchorToHook, kVmCtxDeltaUnmapToMap);
        return false;
    }
    if (gOrigMapVA && gOrigMapVA != reinterpret_cast<void *>(mp)) {
        gVmCtxPatchFail++;
        HWLOG("vmctx-patch: ctx %p resolves mapVA to %p but a previous context resolved "
              "it to %p - two different classes, REFUSING", e->ctx, (void *)mp, gOrigMapVA);
        return false;
    }
    // Every AMDHWVMContext shares one class vtable, so the original target must be
    // the same every time. A second, different value would mean we are looking at a
    // different class and the naming is wrong.
    if (gOrigUnmapVA && gOrigUnmapVA != reinterpret_cast<void *>(hk)) {
        gVmCtxPatchFail++;
        HWLOG("vmctx-patch: ctx %p resolves unmapVA to %p but a previous context "
              "resolved it to %p - two different classes, REFUSING",
              e->ctx, (void *)hk, gOrigUnmapVA);
        return false;
    }

    const size_t bytes = (kVmCtxVtableSlots + kVtHeaderWords) * sizeof(void *);
    void **copy = static_cast<void **>(IOMalloc(bytes));
    if (!copy) {
        gVmCtxPatchFail++;
        HWLOG("vmctx-patch: IOMalloc of the AMDHWVMContext vtable copy failed - REFUSING");
        return false;
    }
    // Copy the two header words too (offset-to-top and typeinfo), so RTTI and
    // OSMetaClass see exactly what they saw before.
    memcpy(copy, vt - kVtHeaderWords, bytes);
    gOrigUnmapVA = reinterpret_cast<void *>(hk);
    gOrigMapVA   = reinterpret_cast<void *>(mp);
    copy[kVtHeaderWords + kUnmapVASlot] = reinterpret_cast<void *>(&hook_unmapVA);
    // Slot 36 too, so the ARM happens on Apple's own timeline instead
    // of racing it from a step list.
    copy[kVtHeaderWords + kMapVASlot]   = reinterpret_cast<void *>(&hook_mapVA);

    __asm__ __volatile__("sfence" ::: "memory");
    *slot = copy + kVtHeaderWords;
    e->vtPatched = copy + kVtHeaderWords;
    gVmCtxPatched++;
    HWLOG("vmctx-patch: ctx %p (create #%u) - AMDHWVMContext vtable copied (%u slots) "
          "and slot %u (byte %#x, unmapVA %p) replaced with ours, anchored on slot %u "
          "(pageOffPD %p). PER OBJECT: Apple's shared class vtable is untouched and "
          "every context we did not record runs unmodified. This is what gives "
          "increment (iii) its withdrawal window.",
          e->ctx, e->seq, kVmCtxVtableSlots, kUnmapVASlot, kUnmapVASlot * 8u,
          (void *)hk, kVmCtxAnchorSlot, (void *)an);
    return true;
}

// VMM slot 40. THE CONTEXT LATCH first (latch_gate: while the latch is not open a client waits, then is PARKED), then
// Apple's, then RECORDS. Writes nothing. The latch NEVER returns NULL: M4-BOOT-RACE.md assumed "NULL is a path Apple already
// has", and it is not - AMDAccelTask::init does return false on it (0xbdf5563), but createUserGPUTask then releases a task
// whose IOAccelTask::init never ran, and AMDAccelTask::free reads this->0x10 unconditionally (0xbdf576c `48 8b 47 10`,
// 0xbdf5770 `48 8b b8 58 1a 00 00`): a NULL-pointer read, a kernel panic (M4-CONTEXT-LATCH.md section 3).
static void *hook_createVMContext(void *self, void *task) {
    typedef void *(*Fn)(void *, void *);
    latch_gate(task);   // returns only to call Apple: waits, then PARKS, while the latch is not open - never NULL
    void *ctx = reinterpret_cast<Fn>(gOrigCreateVMContext)(self, task);
    gVmCtxCreates++;
    if (!ctx) {
        HWLOG("vmctx: createVMContext #%u (task %p) returned NULL - nothing recorded",
              gVmCtxCreates, task);
        return ctx;
    }
    uint64_t rootAtCreate = 0;
    if (reinterpret_cast<uintptr_t>(ctx) >= kKernelHalfBase)
        rootAtCreate = *reinterpret_cast<uint64_t *>(reinterpret_cast<uintptr_t>(ctx)
                                                     + kVmCtxVmptCtlOff + kVmptBlockAddrOff);
    if (rootAtCreate) gVmCtxNonZeroAtCreate++;
    // The pointer-reuse alarm. Before claiming a slot, see whether we
    // already hold a record at this address; r86 caught Apple handing out the same
    // AMDHWVMContext address to a second client after freeing the first.
    bool ptrReuse = false;
    for (unsigned i = 0; i < kVmCtxSlots; i++)
        if (gVmCtx[i].state != 0 && gVmCtx[i].ctx == ctx) { ptrReuse = true; break; }
    if (ptrReuse) {
        gVmCtxPtrReuse++;
        HWLOG("vmctx: POINTER REUSE - createVMContext #%u returned ctx %p, an address this boot "
              "ALREADY holds a record for. Apple reallocated a freed AMDHWVMContext in place, with "
              "a different AMDAccelTask. Any identity keyed on the pointer ALONE - review guard G1 "
              "included - has to survive this; ours now prefers the LIVE record.",
              gVmCtxCreates, ctx);
    }
    VmCtxObs *e = vmctx_claim();
    if (e) {
        e->ctx = ctx;
        e->vt  = *reinterpret_cast<void **>(ctx);
        e->task = *reinterpret_cast<void **>(reinterpret_cast<uintptr_t>(ctx) + kVmCtxTaskOff);
        e->rootAtCreate = rootAtCreate;
        e->rootAtRelease = 0;
        e->seq = gVmCtxCreates;
        e->state = 1;
        e->relSeq = 0;
        e->createsAtRelease = 0;
        e->vtPatched = nullptr;
        e->rootWritten = 0;
        e->rootPageAtWrite = 0;
        e->wrote = 0;
        e->withdrawn = 0;
        e->unmapFires = 0;
        e->pid = proc_selfpid();
        proc_selfname(e->pname, (int)sizeof(e->pname));
        e->xSeen = 0; e->xEnt0Read = 0; e->xRoot = 0; e->xEnt0 = 0;   // 0.0.356
        e->tlbVmidAtWrite = 0; e->tlbAckAtWrite = 0;                  // Nothing armed, nothing known
        // Install our patched AMDHWVMContext vtable on THIS object, so that
        // Apple's own teardown call (slot 37, unmapVA) reaches our hook at the last
        // instant the root page is still ours. Per object, never the
        // shared class vtable. A refusal here is logged and costs only the withdrawal:
        // the root write then refuses too, because it requires this hook to be live.
        (void)patch_vmctx(e);
    }
    if (gVmCtxCreates <= kVmCtxLogCap)
        HWLOG("vmctx: createVMContext #%u -> ctx %p (vtable %p), task arg %p, ctx->0x28 task %p; "
              "ROOT AT CREATE (ctx+0x98+0x20) = %#018llx %s. %s",
              gVmCtxCreates, ctx, e ? e->vt : nullptr, task, e ? e->task : nullptr,
              (unsigned long long)rootAtCreate,
              rootAtCreate ? "- NON-ZERO, which FALSIFIES the lazy-allocation reading of "
                             "AMDHWVMContext::init @0xbe11384"
                           : "- ZERO, as AMDHWVMContext::init @0xbe11384 leaves it "
                             "(be11454: movq %rax, 0xb8(%rbx)); the root block is allocated "
                             "lazily at the first mapVA",
              e ? "recorded" : "TABLE FULL - not recorded");
    // 0.0.268 INSTRUMENT: which process asked for this context. createVMContext
    // runs in the client's own thread while its device is set up, so the current proc is the
    // client; logged for every create (bounded by the same cap) and never used for a decision.
    if (gVmCtxCreates <= kVmCtxLogCap) {
        char nm[32] = { 0 };
        proc_selfname(nm, (int)sizeof(nm));
        HWLOG("vmctx: createVMContext #%u -> ctx %p in the context of pid %d (%s)",
              gVmCtxCreates, ctx, proc_selfpid(), nm);
    }
    return ctx;
}

// VMM slot 41. Reads the root ONE LAST TIME before delegating, then calls
// Apple's - which is where the root page is returned to the arena allocator
// (releaseVMContext @0xbe14aaa tail-jumps into ctx->release()). Writes nothing:
// the review's teardown step T1 belongs to increment (iii) and is NOT here.
static uint64_t hook_releaseVMContext(void *self, void *ctx) {
    // (switch 98) a context (and its root) goes away. 0.0.542 (the 0.0.541 review's SHOULD-FIX): a
    // BRACKET, not a single bump - the root page returns to the arena INSIDE Apple's releaseVMContext (below), so switch 98 must see
    // a remap in flight from here to EVERY return (RAII), as hook_unmapVA / hook_mapVA do.
    const Wc98Remap<N48_WC_B_CTX_RELEASE, N48_WC_B_CTX_RELEASE> wcRemap;
    gVmCtxReleases++;
    if (gN48Sk82Live) navi48_sk82_ev(N48_SK82_EV_CTX, 0u, 0u);   // (SKIP82.md item 4) every switch-82 entry
    if (gN48D84Live) navi48_d84_inval_all();   // (CG84.md item 7) a context release - every switch-84 key

    VmCtxObs *e = vmctx_find(ctx);
    uint64_t rootAtRelease = 0;
    const char *why = "no record of this context";
    if (e) {
        (void)vmctx_read_root(*e, rootAtRelease, &why);
        e->rootAtRelease = rootAtRelease;
        // The review's open question - can our entry DANGLE across a teardown?
        // It can only if the context is released while our entry is still armed (wrote, not
        // withdrawn) and its root is still allocated. OBSERVE and report it; READ-ONLY, the
        // withdrawal is still unmapVA's alone. UNCONDITIONAL (not capped): once per context.
        if (e->wrote) {
            uint64_t slot = 0; bool rd = false;
            uint64_t fbS = 0, vrS = 0; bool offOk = false;
            if (rootAtRelease && navi48_vram_aperture(fbS, vrS)) {
                const uint64_t ro = vmib_to_vram_off(rootAtRelease, fbS, vrS, offOk);
                uint32_t d[2] = { 0, 0 };
                if (offOk && navi48_vram_read_mm(ro + (uint64_t)kRingRootSlot * 8u, d, 2)) {
                    slot = ((uint64_t)d[1] << 32) | d[0]; rd = true;
                }
            }
            HWLOG("vmctx: RELEASE OF AN ARMED CONTEXT - create #%u (pid %d %s): our entry %s; root at release "
                  "%#llx; root[511] there %s %#018llx; page we wrote %#llx -> %s",
                  e->seq, e->pid, e->pname, e->withdrawn ? "WITHDRAWN" : "STILL ARMED",
                  (unsigned long long)rootAtRelease, rd ? "reads" : "not read", (unsigned long long)slot,
                  (unsigned long long)e->rootPageAtWrite,
                  (!e->withdrawn && rootAtRelease && rd && slot == e->rootWritten)
                      ? "*** DANGLING RISK - our PDE is live in a root being released ***"
                      : (rootAtRelease == 0 ? "no root at release: it was freed earlier, under unmapVA's withdrawal"
                                            : "not ours in the slot - nothing of ours left there"));
        }
        e->state = 2;
        ws_note_gone(e->seq, e->ctx, "releaseVMContext");   // A no-op unless it is WindowServer's binding
        // The ORDERING record the two-client boot needs, kept in the table
        // rather than only in the log: how many createVMContext calls had happened
        // when slot 41 finally fired for THIS context. If a client's context is
        // released only once the NEXT client has started allocating, that shows up
        // here as createsAtRelease > the creates that existed while it was in use,
        // and it survives any log cap or log wrap.
        e->relSeq = gVmCtxReleases;
        e->createsAtRelease = gVmCtxCreates;
    }
    if (gVmCtxReleases <= kVmCtxLogCap)
        HWLOG("vmctx: releaseVMContext #%u for ctx %p (create #%u) - ROOT AT RELEASE = %#018llx "
              "(%s), root at create was %#018llx. createVMContext calls so far: %u (the ordering "
              "record - a release that only arrives after a LATER client's creates says what the "
              "trigger is). Delegating to Apple now, which is where the root page goes back to the "
              "arena allocator; THIS HOOK WRITES NOTHING.",
              gVmCtxReleases, ctx, e ? e->seq : 0u, (unsigned long long)rootAtRelease, why,
              (unsigned long long)(e ? e->rootAtCreate : 0ull), gVmCtxCreates);
    typedef uint64_t (*Fn)(void *, void *);
    return reinterpret_cast<Fn>(gOrigReleaseVMContext)(self, ctx);
}

static bool patch_vmm(void *vmm) {
    if (!vmm) return false;
    void ***slot = reinterpret_cast<void ***>(vmm);
    void  **vt   = *slot;
    if (!vt) return false;
    if (gVmmVt && vt == gVmmVt + kVtHeaderWords) return true;   // already ours

    const uintptr_t a = reinterpret_cast<uintptr_t>(vt[kInvalidateSlot]);
    const uintptr_t b = reinterpret_cast<uintptr_t>(vt[kVmmAnchor]);
    if (a < kKernelHalfBase || b < kKernelHalfBase) {
        HWLOG("VM manager vtable slots are not kernel addresses (%p / %p) — REFUSING",
              (void *)a, (void *)b);
        return false;
    }
    if ((long)(a - b) != kVmmDeltaInvToAnchor || (a & 0xFFF) != kInvalidatePageOff) {
        HWLOG("VM manager vtable geometry mismatch: delta=%#lx expected %#lx, page offset %#lx "
              "expected %#lx — REFUSING", (long)(a - b), (long)kVmmDeltaInvToAnchor,
              (unsigned long)(a & 0xFFF), (unsigned long)kInvalidatePageOff);
        return false;
    }
    const size_t bytes = (kVmmVtableSlots + kVtHeaderWords) * sizeof(void *);
    void **copy = static_cast<void **>(IOMalloc(bytes));
    if (!copy) { HWLOG("IOMalloc failed for the VM manager vtable copy"); return false; }
    memcpy(copy, vt - kVtHeaderWords, bytes);
    copy[kVtHeaderWords + kInvalidateSlot] = reinterpret_cast<void *>(&hook_programAndInvalidateVM);

    // The OBSERVE-ONLY lifecycle pair, slots 40 and 41, guarded exactly
    // as the invalidate slot above is: both must be kernel addresses, each must
    // carry its own page offset, and the distance between them must be the one
    // measured in the shipping binary (0xbe14aaa - 0xbe14a22 = 0x88). A vtable
    // slot always points at a function ENTRY, so a mid-function resolution means
    // the naming is wrong, not the address.
    //
    // If this geometry check refuses, we patch NEITHER 40 nor 41 and carry on with
    // the invalidate hook alone. That ordering is deliberate: hook_programAndInvalidateVM
    // is what keeps Apple's gfx10 ACK poll from hard-hanging this machine,
    // and a new observe instrument must never be able to cost us it.
    const uintptr_t c = reinterpret_cast<uintptr_t>(vt[kCreateVMContextSlot]);
    const uintptr_t d = reinterpret_cast<uintptr_t>(vt[kReleaseVMContextSlot]);
    if (c < kKernelHalfBase || d < kKernelHalfBase ||
        (c & 0xFFF) != kCreateVMContextPageOff || (d & 0xFFF) != kReleaseVMContextPageOff ||
        (long)(d - c) != kVmmDeltaRelToCreate) {
        gVmCtxGeomBad = true;
        HWLOG("vmctx: VM manager slots 40/41 geometry mismatch - createVMContext %p (page offset "
              "%#lx, expected %#lx), releaseVMContext %p (page offset %#lx, expected %#lx), delta "
              "%#lx expected %#lx - REFUSING the observe hooks. The invalidate hook is UNAFFECTED "
              "and is still installed below.",
              (void *)c, (unsigned long)(c & 0xFFF), (unsigned long)kCreateVMContextPageOff,
              (void *)d, (unsigned long)(d & 0xFFF), (unsigned long)kReleaseVMContextPageOff,
              (long)(d - c), (long)kVmmDeltaRelToCreate);
    } else {
        gOrigCreateVMContext  = reinterpret_cast<void *>(c);
        gOrigReleaseVMContext = reinterpret_cast<void *>(d);
        copy[kVtHeaderWords + kCreateVMContextSlot]  = reinterpret_cast<void *>(&hook_createVMContext);
        copy[kVtHeaderWords + kReleaseVMContextSlot] = reinterpret_cast<void *>(&hook_releaseVMContext);
        gVmCtxHooked = true;
    }

    gVmmVt = copy;
    __asm__ __volatile__("sfence" ::: "memory");
    *slot = copy + kVtHeaderWords;
    HWLOG("VM manager %p hooked: programAndInvalidateVM %p -> ours; observe pair %s "
          "(createVMContext %p, releaseVMContext %p) - OBSERVE ONLY, these write nothing",
          vmm, (void *)a, gVmCtxHooked ? "INSTALLED" : "REFUSED",
          gOrigCreateVMContext, gOrigReleaseVMContext);
    return true;
}

// Replacement for Hardware slot 93. Calls Apple's accessor, then patches the
// object it returns the first time we see one. The VM manager does not exist
// when we install these hooks, so this is how we reach it.
static void *hook_getVmm(void *self) {
    typedef void *(*GetVmmFn)(void *);
    void *vmm = reinterpret_cast<GetVmmFn>(gOrigGetVmm)(self);
    if (vmm) patch_vmm(vmm);
    return vmm;
}
