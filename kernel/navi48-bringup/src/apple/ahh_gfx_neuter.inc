// ahh_gfx_neuter.inc — part of AppleHardwareHook.cpp: hw_hook_gfx_neuter (action 62, the GFX neuter entry point) and the code after it.
// Included in place by AppleHardwareHook.cpp (one translation unit: the statics and the order are those of the
// original single file). Not compiled on its own.

// action 62 `gfxneuter [1|2|3|4|5]`: 1 arms the neuter (REFUSED unless the render drain holds Apple's GFX ring this boot),
// 2 disarms it, 0 reads. step 3 adds, on the SAME verb so that no new user-client action is needed:
//   9 | M << 8   0.0.358: the SDMA drain's TLB-invalidate ACK wait - M 1 KEPT (default), M 2 neutered, 9 reads.
//   3            arm the translate-or-neuter DECISION (refused unless the source hook is installed, i.e. after `gfxneuter 1`).
//                Every frame is still neutered; only the verdict and the counters are new.
//   3 | N << 8   the same, with a cap of N judged frames this boot instead of the default 1024.
//   4 | M << 8   0.0.371: ARM COMMIT, as a ONE-SHOT. M 1 arms, M 2 disarms, `4` alone reads it back and says
//                what an arm would refuse on. REFUSED unless the whole pre-arm checklist holds, each missing item on
//                its own log line. Armed, the NEXT frame that clears every rung of n48_cm_gate commits, and the arm
//                disarms itself the instant it does: the blast radius is exactly one frame.
//   5            disarm the decision (the neuter itself stays as it was).
//  10 | M << 8   M4-DESC-KEXT-PORT: the table/inline descriptor path. M 1 on, M 2 off, `10` reads. OFF by default.
//  11 | M << 8   : the residency-provenance ledger. M 1 on, M 2 off, `11` reads. OFF by default.
//  12 | M << 8   0.0.367: N1, dropping the `target-in-vram` rung. M 1 on, M 2 off, `12` reads. OFF by default,
//                and ENABLING IS REFUSED unless every X9 observer is live (C13 engine queues and C16 GPU VM faults included).
//  13 | M << 8   0.0.369: the headless setup-half recogniser. M 1 on, M 2 off, `13` reads. OFF by default.
//  14 | M << 8   0.0.370: THE F3 WRITER-READER. M 1 on (and allocates its lock and buffer), M 2 off, `14` reads.
//                OFF by default and OFF at boot, because it costs up to 128 ms per frame on Apple's submit thread.
//  15 | M << 8   0.0.372: X9-F, THE PRE-BASELINE DROPPED-WRITE FORGIVENESS. M 1 on, M 2 off, `15` reads it and
//                prints the rule's verdict, the census and every clause's input. OFF by default and OFF at boot. It is the
//                ONE switch in this kext that WEAKENS a safety check, so: the rule lives in gfx_forgive.h as data, it
//                grants at most once per boot, any later refusal WITHDRAWS the grant for the rest of the boot, and
//                turning the switch off withdraws too. On hp9's recipe it forgives NOTHING and names why.
//  16 | M << 8   0.0.377: THE ONE-DWORD UN-NOP OF APPLE'S OWN END-OF-PIPE FENCE. M 1 on, M 2 off,
//                `16` reads it and prints the census and the verdict. OFF by default and OFF at boot. It is the ONE
//                switch here that changes a dword of APPLE'S OWN INSTRUCTION STREAM, and it acts only on the frame the
//                COMMIT one-shot hands `arm == COMMIT`: a 9-dword NOP header wrapped around a complete RELEASE_MEM
//                becomes a one-dword NOP, so the CP runs Apple's own packet instead of stepping over it, and that
//                packet's DATA_LO carries a value only we write. Length unchanged, nothing appended, INT_SEL 0.
//                The rule and its ten refusals are gfx_fence828.h (pure, host-tested, nine planted defects).
//  17 | M << 8   0.0.380: THE EXACT-RANGE UNMAP of the producer ledger. M 1 on, M 2 off, `17` reads. OFF by
//                default: the unmapVA's own va/size are not read by the ledger and every entry of the context is dropped, as
//                since 0.0.360. On, an entry is dropped only when the unmap covers it, by ws_resprov.h's own predicate.
//  18 | M << 8   0.0.380: THE PHYSICAL-PAGE KEY of the producer ledger. M 1 on, M 2 off, `18` reads. OFF by
//                default: the key is (context, VA, mode) and no page is resolved at the ask. On, the base page the producing
//                frame resolved must still be the base page the asking frame resolves ('s mid-run re-map). It can only
//                refuse. The two are one unit and are meant to be thrown together.
//  19 | N << 8   0.0.381: EXIT C, THE RUNNING DROPPED-WRITE BUDGET. N is a VALUE, not a mode (the `3 | N << 8`
//                idiom): N frames' worth of outstanding dropped writes may be forgiven. `19` alone reads it and the whole
//                request; `19 | 255 << 8` turns it OFF. N = 0 IS THE BOOT VALUE, THE DEFAULT AND OFF, and the off path is
//                0.0.380's arithmetic line for line. THIS IS THE WEAKEST SWITCH IN THIS KEXT - weaker than `15`. It
//                forgives POST-BASELINE drops INCLUDING THE COMMITTING COMPOSITOR'S OWN, from contexts alive right now,
//                with no clause 5 (the recycled-page case) and no clause 9 (the shared-IOSurface repair). What stands in
//                their place is a BOUND, N <= 64 refused by the rule itself, plus a grant made ONCE and withdrawn for
//                good on any later refusal. IT IS NOT ONE FORGIVEN FRAME PER BOOT - the latch freezes N, not the amount,
//                so while the grant stands every judged frame at or under N clears the rung, and what limits how many
//                COMMIT is `20`'s frame budget. The price, the lost protection and why N = 16: gfx_forgive.h's.
//                IT REQUIRES `20 | 2 << 8` IN THE SAME RUN: - the frames it buys are 14 and 28 after the one the
//                COMMIT one-shot already spends, and nothing can re-arm by hand inside 0.25 s.
//  20 | N << 8   0.0.381: THE COMMIT ARM'S FRAME BUDGET. N frames may be committed per arm instead of 1.
//                `20` alone reads it. N = 1 IS THE DEFAULT AND THE BOOT VALUE and at 1 this is 0.0.380's one-shot on
//                every path; the ceiling is 4 and the verb refuses above it. It widens NO rung: n48_cm_gate,
//                n48_xv_decide, n48_dep_check and the ring exemption are untouched. Frozen into the arm AT the arm.
//  21 | M << 8   0.0.382: THE DEFERRED DRAIN of the producer ledger. M 1 on, M 2 off, `21` reads. OFF by default.
//  22 | M << 8   0.0.384: THE KEYSTONE WITHDRAWAL'S IN-FLIGHT DEFERRAL. M 1 on, M 2 off, `22` reads. OFF by default.
//  23 | M << 8   0.0.385: THE PRE-ARM CARVE FILL. M 1 on, M 2 off, `23` reads. OFF by default and OFF at boot.
//                On, `ringmap 1` pattern-fills the GE ring carve [ring_va, +XLAT12_GE_RING_TOTAL) with
//                0x5A5A0000 | page index - VRAM WE OWN, written through the same MM window ringmap already uses, with
//                nothing of Apple's and no register touched. It is the memory half of the class-A instrument; the
//                register half (the dump on the first latched fault) and the src-0 IRQ budget are unconditional and
//                read-only. Throw it BEFORE `ringmap 1`.
//  26 | M << 8   0.0.387 — THE IDLE-TIME RING WRITE, AND IT IS AN ACTION, NOT A MODE. M 1
//                PROGRAMS THE SIX GE/ATTRIBUTE RING REGISTERS NOW, BY MMIO, if the pipeline is provably idle
//                (CP_RB0_RPTR == CP_RB0_WPTR and GRBM_STATUS GUI_ACTIVE and CP_BUSY both clear) and REFUSES LOUDLY
//                otherwise, writing nothing at all; M 2 locks the boot out; `26` alone reads the line. ONCE PER
//                BOOT. The values and the offsets are d_rings' own (src/xlat12/xlat12_ib.c), which is untouched.
//                GRBM_GFX_INDEX is read, forced to 0xE0000000 for the write and restored to what was read. It is
//                the ONLY switch here that writes a graphics register, and its seven dwords are the whole of it.
//                Place it IMMEDIATELY AFTER `wskill` in the recipe ('s post-kill, pre-restart window).
// out[0] armed, [1] frames neutered, [2] IB packets NOPed, [3] read-back mismatches, [4] headers no longer an IB at write time,
// [5] VMID-2 IBs beyond the per-frame cap (NOT neutered), [6] frames whose walk stopped, [7] CP_RB0_RPTR, [8] CP_RB0_WPTR,
// [9] render drain state, [10] GFX frames walked, [11] last IB VA, [12] last IB len | raced frames << 32.
uint32_t hw_hook_gfx_neuter(uint64_t arg, uint64_t *out, unsigned count) {
    uint32_t st = 0;
    // C5 part 2 (an internal design note Q2) — a DEDICATED flag for switch 3's continuous-arm refusal,
    // rather than reusing `st` (which every branch in this long chain sets independently, and st == 6 is ALREADY
    // used by switch 37's "unknown M" refusal - sharing it would make switch 37's own report line misprint the
    // switch-3-specific sentence below whenever it fired). Declared here, read only by switch 3's own final report
    // line, far below.
    bool st3ContRefused = false;
    if (arg == 1) {
        // The same plan the boot chain runs at [10]: once the chain has armed both, this is a logged no-op.
        if (gfx_protect_arm("verb `gfxneuter 1`") & N48_GP_REFUSE) st = 1;
    } else if (arg == 2) {
        gGfxNeuter = 0;
    } else if ((arg & 0xffull) == 3ull) {
        // step 3: arm the translate-or-neuter DECISION. Every frame is still neutered (n48_sd_action at DECIDE), so this
        // cannot regress the engine-liveness recipe of; it only measures. Refused unless the source hook is installed,
        // because the decision has no frames to judge otherwise.
        // C5 part 2 (an internal design note Q2) — "`gfxneuter 3` (which writes DECIDE) refuses while a
        // continuous arm stands". Through 0.0.451 this verb wrote `gXdArm = N48_SD_ARM_DECIDE` unconditionally on
        // success, bypassing n48_cm_shot_cancel/n48_cm_shot_stop entirely and silently dropping a standing COMMIT
        // arm to DECIDE - exactly the STEP10-PLAN Q5 risk the design names ("gfxneuter 3 ... would silently drop a
        // standing arm"), now closed for a CONTINUOUS arm specifically (a one-shot's own arm is short-lived enough
        // that this was never observed to matter, and 0.0.451's behaviour for it is unchanged here).
        if (gGs.installState != 1u) { st = 2; }
        else if (gXdShot.cont && gXdShot.state == N48_CM_SHOT_ARMED) { st = 5; st3ContRefused = true; }
        else {
            const uint32_t cap = (uint32_t)(arg >> 8);
            if (cap) gXdFrameCap = cap;
            if (!gXdLock) gXdLock = IOLockAlloc();
            if (!gXdIb)   gXdIb   = static_cast<uint32_t *>(IOMalloc(kXdIbDwords * sizeof(uint32_t)));
            if (!gXdPgm)  gXdPgm  = static_cast<uint32_t *>(IOMalloc(kXdPgmDwords * sizeof(uint32_t)));
            // 0.0.434: SHADOW mode's second scratch (N48_PGMID_CAP wide). build 0.0.484: 1344 dwords,
            // EQUAL to kXdPgmDwords now (gfx_subst_caps.h static_asserts N48_PGMID_CAP <= kXdPgmDwords).
            // Allocated here so mode 3 can never be selected before it exists; modes OFF/1 never touch it.
            if (!gXdPgmT) gXdPgmT = static_cast<uint32_t *>(IOMalloc(N48_PGMID_CAP * sizeof(uint32_t)));
            if (!gXdOut)  gXdOut  = static_cast<uint32_t *>(IOMalloc(kXdIbDwords * sizeof(uint32_t)));   // scratch
            // 0.0.352: X1's two buffers - the candidate rewritten IB and the read-back. Allocated with the
            // rest so that a commit can never be attempted with nowhere to put the rewrite; n48_cm_gate refuses on
            // `buffers_ok` if either is missing, and the DECIDE measurement carries on regardless.
            if (!gXdNew)  gXdNew  = static_cast<uint32_t *>(IOMalloc(kXdIbDwords * sizeof(uint32_t)));
            if (!gXdBack) gXdBack = static_cast<uint32_t *>(IOMalloc(kXdIbDwords * sizeof(uint32_t)));
            // 0.0.370: THE F3 READER IS NO LONGER ARMED HERE. 0.0.363-0.0.369 allocated its lock and buffer on
            // this verb, and f3_reader.h read "allocated" as "armed", so `gfxneuter 3` silently bought a 128 ms-per-frame
            // instrument on Apple's own submit thread. The reader is now `accel gfxneuter 14 | 1 << 8`, off by
            // default, and it allocates its own buffers there. Nothing on this verb touches gF3Lock or gF3Ib any more.
            if (gXdLock && gXdIb && gXdPgm && gXdOut && gfxsrc_xlat_open()) {
                n48_sd_memo_clear(&gXdMemo, navi48_shadercache_epoch());
                // 0.0.351: open the attribute ring for the frames this arm is about to judge. Done
                // HERE, on the caller's thread, because it reads VRAM through the MM window; gfxsrc_policy then
                // only copies two already-verified words. Re-arming re-derives, so `ringmap` after a first arm is
                // recoverable with a second `accel gfxneuter 3` rather than a reboot.
                gfxsrc_ring_open();
                gXdArm = N48_SD_ARM_DECIDE;
            }
            else st = 3;
        }
    } else if ((arg & 0xffull) == 4ull) {
        // 0.0.371 — THE COMMIT ARM, AND IT IS A ONE-SHOT. `4 | 1 << 8` arms, `4 | 2 << 8` disarms, bare `4`
        // reads. From 0.0.352 to 0.0.370 this verb was a REFUSAL and nothing more, and caught that the record had
        // promoted it to a lever anyway: `gXdArm` had exactly two assignments in the tree, DECIDE and OFF, so N48_CM_OK
        // was unreachable for every frame however clean the world. This is that lever.
        //
        // WHAT ARMING DOES, EXACTLY: it makes `arm == COMMIT` true for ONE frame. It does not touch a single rung of
        // n48_cm_gate, of n48_xv_decide, of n48_dep_check, of the ring exemption or of the F3 switch. A frame still has
        // to clear every one of them, and the per-frame gate and X9's dep_ok remain the authority over whether any given
        // frame commits - a boot may be armed and commit nothing, which is the correct direction.
        //
        // WHAT ARMING REFUSES ON:'s pre-arm checklist, as data, in gfx_commit.h. Every missing item is named, on its
        // OWN line - n48log caps a line at 512 bytes and a refusal that lost half its list to truncation would be
        // worse than no refusal. The DROPPED-WRITE COUNTS are deliberately NOT a condition: proved `source-neuter`
        // cannot be 0 in judge-only mode by construction, so a rung on it would make the arm un-settable.
        const uint32_t m = (uint32_t)(arg >> 8);
        n48_cm_arm_req req {};
        n48_dep_world aw {};
        {
            n48_dep_src as {};
            gfxsrc_dep_gather(as, 0u, true);
            n48_dep_mono amono {};
            n48_dep_fill(&as, &amono, &aw);      // a throwaway monotonicity memory: only `observers` is consulted, as N1 does
            req.e1_pass = as.pre_e1;             // RULE E1's arm-time verdict, latched by render_drain_arm and never recomputed
        }
        req.decide_armed      = (gXdArm == N48_SD_ARM_DECIDE) ? 1u : 0u;
        req.buffers_ok        = (gXdNew && gXdBack) ? 1u : 0u;
        req.sampled           = aw.sampled;
        req.observers         = aw.observers;
        req.observers_required = N48_DEP_OBS_REQUIRED;
        req.early_bit         = N48_DEP_OBS_EARLY;
        req.n1_on             = gXdTvramDrop ? 1u : 0u;
        req.latch_enforced    = gLatch.enforced ? 1u : 0u;
        req.descport_on       = gXdDescPort ? 1u : 0u;
        req.resprov_on        = gXdResProv ? 1u : 0u;
        req.headless_on       = gXdHeadless ? 1u : 0u;
        const uint32_t missing = n48_cm_arm_missing(&req);
        // C5 part 2 (an internal design note Q2, build 0.0.460) — THE CONTINUOUS ARM'S OWN REFUSALS, asked
        // ONLY when switch 41 has a request pending (`gXdContN != 0`); named separately from `missing` (the
        // ORIGINAL pre-arm checklist, byte for byte unchanged) so neither can mask the other, and both are checked
        // before anything is armed. Bits, each named on its own line below if set:
        //   0x1  switch 22 (the in-flight deferral) is not ON
        //   0x2  switch 16 (the fence un-NOP) is not ON - "Require a fence in continuous mode" (an internal review note)
        //   0x4  switch 15 (X9-F pre-baseline forgiveness) is ON - must be OFF
        //   0x8  switch 19 (Exit C running budget) is ON (non-zero) - must be OFF
        //   0x10 the judged-frame cap does not have room for N more commits plus the margin below
        //   0x20 F2(a): switch 35 (the second window/plane reservation) is not ON - T can only ever start from
        //        gXdBuild.plane, which the policy sets ONLY while gFs.plane_on (switch 35) is on
        // MARGIN: kXdContCapMargin (64) — matching kXdCommitMax's own round constant elsewhere in this file. It
        // exists because gXdFrameCap counts EVERY judged frame, not only commits (fills, refusals, and DECIDE-level
        // frames all count too), so N commits can need well over N judged frames; 64 is headroom against that,
        // exactly as arbitrary and exactly as documented as every other round constant in this file (kXdCommitMax,
        // N48_CM_SHOT_BUDGET_MAX's "4 is one of slack").
        // C3 (0.0.461 review) — THE SIX CHECKS ARE NOW ONE PURE FUNCTION (gfx_commit.h's n48_cm_cont_arm_missing),
        // driven by a host test with real booleans; this call site only computes the ONE boolean that function
        // does not (frame-cap room, which needs gXdFrameCap/gXdC.judged - kext globals the pure header stays free
        // of) and hands every input across.
        //   0x40 M5 (0.0.462 review): a VM fault is ALREADY LATCHED - read ONCE here (never twice: this SAME
        //        reading is reused for the arm-time snapshot below, so the refusal check and the snapshot can
        //        never disagree about what was true at this instant). A read failure (`vfArmOk` 0) is treated as
        //        "cannot prove clear", the FAIL-CLOSED direction for a refusal (unlike the snapshot's own
        //        comment, which treats a read failure as "clear" for the DIFFERENT reason that misreading there
        //        can only make a later stop fire, never suppress one - here it must refuse when unproven).
        uint32_t vfArmLo = 0u; const uint32_t vfArmOk = vm_fault_read(&vfArmLo, nullptr, nullptr, nullptr);
        const uint32_t noFaultLatched = (vfArmOk && vfArmLo == 0u) ? 1u : 0u;
        uint32_t contMissing = 0u;
        if (gXdContN) {
            // build 0.0.517: the judge has no frame cap any more, so there is always room for N commits (bit 0x10
            // can no longer be set by the kext; the pure function keeps it for its layout and its host test).
            const uint32_t capRoom = 1u;
            contMissing = n48_cm_cont_arm_missing(gKsDeferOn ? 1u : 0u, gXdFence828 ? 1u : 0u, gXdForgive ? 1u : 0u,
                                                  gXdRunBudget ? 1u : 0u, capRoom, gFs.plane_on ? 1u : 0u,
                                                  noFaultLatched);
        }
        // build 0.0.490 item 1 (; gfx_commit.h n48_cm_arm_enforce_hl_refused) - THE ARM-VERB REFUSAL FOR R1
        // ENFORCE: a ONE-SHOT arm (no switch-41 request pending) is refused while switch 42 is ENFORCE and switch 13 is ON,
        // because a clean R1 verdict discharges R4 and makes the headless producers eligible (not reviewed). A continuous
        // arm is not refused by it (its fence rung keeps those multi-segment frames out). With 42 not ENFORCE this is 0 and
        // the verb is 0.0.489's.
        const uint32_t ehRefused = n48_cm_arm_enforce_hl_refused(gXdContN ? 1u : 0u,
                                                                 gMdMode == N48_MD_MODE_ENFORCE ? 1u : 0u,
                                                                 gXdHeadless ? 1u : 0u);
        uint32_t did = 0u;
        if (m == 2u) {
            did = n48_cm_shot_disarm(&gXdShot);
            if (gXdArm == N48_SD_ARM_COMMIT) gXdArm = N48_SD_ARM_DECIDE;
            n48_fs_clear(&gFs);   // 0.0.404: the disarm closes the fill-set reservation's window too
            navi48_fm_disarm();   // build 0.0.518 (switch 74): the disarm puts the display back on A (flip mode OFF)
        } else if (m == 1u) {
            if (!missing && !contMissing && !ehRefused) {
                const n48_cm_ws_mark wsAt = xd_ws_mark();
                if (gXdContN) {
                    // C5 part 2 — THE CONTINUOUS ARM. `gXdContN`/`gXdContTUs` were validated by `gfxneuter 41`
                    // itself (the verb's own two guards, matching 's pattern); n48_cm_shot_arm_cont_us
                    // re-checks them regardless, exactly as n48_cm_shot_arm never trusts a caller's own budget.
                    // build 0.0.473 item 1: T is frozen in MICROSECONDS, in whichever unit switch 41 was given
                    // (bit 28); with bit 28 clear gXdContTUs is 0.0.472's `T10ms * 10000`, so this is its arm exactly.
                    // build 0.0.543 item D: a switch-102 request arms through its own ceilings; otherwise 0.0.542's call.
                    if (gXdContExt) n48_cm_shot_arm_cont_ext_us(&gXdShot, &wsAt, latch_now_us(), gXdContN, gXdContTUs);
                    else n48_cm_shot_arm_cont_us(&gXdShot, &wsAt, latch_now_us(), gXdContN, gXdContTUs);
                    // "The frame top compares every counter against snapshots taken at the arm" (Q2's own words):
                    // every rising-counter stop's baseline is set HERE, at the SAME instant the arm itself is set.
                    gXdContArmSnap.withdrawnWhileLive = gKsD.withdrawnWhileLive;
                    gXdContArmSnap.freedUnderDefer    = gKsD.freedUnderDefer;
                    gXdContArmSnap.latchedInWindow    = gKsD.latchedInWindow;
                    // SMALLER (0.0.461 review) — THE RAW STATUS, not gVmFaultLatched's count (see the stop
                    // site's own comment for why the count re-fires on an already-latched fault).
                    // M5 (0.0.462 review) — REUSES THE SAME READING THE ARM-REFUSAL CHECK ABOVE ALREADY TOOK
                    // (`vfArmLo`/`vfArmOk`), rather than reading the register a second time: with the M5 refusal
                    // in place, reaching this line already PROVES `noFaultLatched` was 1, i.e. `vfArmOk &&
                    // vfArmLo == 0u` - so this snapshot is always 0 on every arm that actually gets set. Kept as
                    // an explicit field (rather than assuming 0) so the snapshot's own meaning stays self-evident
                    // and does not silently depend on the refusal never being bypassed.
                    gXdContArmSnap.vmFaultLo = (vfArmOk && vfArmLo == 0u) ? 0u : vfArmLo;
                    gXdContArmSnap.ringExpired         = (uint64_t)gKsRing.expired;
                    gXdContArmSnap.fenceCorrupt         = gKsFenceCorrupt;
                    gXdContArmSnap.ringOutOfOrder       = (uint64_t)gKsRing.outOfOrder;
                    // F5 (0.0.461 review) — THE PER-ENTRY FENCE-LATE COUNTER'S OWN SNAPSHOT, and the per-slot
                    // poll-tracking array itself: a NEW continuous arm must never inherit a PRIOR arm's per-slot
                    // poll counts (a slot's seq-mismatch reset already handles slot reuse WITHIN one arm, but a
                    // fresh arm can reuse a seq space unpredictably relative to the old one).
                    gXdContArmSnap.fenceLate4Polls = gXdContFenceLate4Polls;
                    for (uint32_t ei = 0; ei < N48_FR_CAPACITY; ei++) gXdContEntryPolls[ei] = n48_cont_entry_poll {};
                    gXdContLog = {};
                    gXdContLastCommitUs = 0u;
                } else {
                    // 0.0.381: the budget is read HERE and frozen into the shot. gXdShotBudget is 1 at
                    // boot and 1 by default, and at 1 n48_cm_shot_spend moves ARMED -> SPENT on the first accepted
                    // spend, which is the one-shot 0.0.380 shipped. `accel gfxneuter 20 | N << 8` is the only thing
                    // that changes it. UNCHANGED from 0.0.451: this branch runs whenever switch 41 was never
                    // thrown (`gXdContN == 0`), byte for byte.
                    n48_cm_shot_arm(&gXdShot, &wsAt, latch_now_us(), gXdShotBudget);
                }
                gXdArm = N48_SD_ARM_COMMIT;
                (void)gfxsrc_spill_arm();   // build 0.0.522 (switch 76): the spill row, reserved at the arm (76 OFF: nothing)
                // 0.0.404: the arm OPENS the fill-set reservation with a fresh member set and count when
                // switch 33 is on. With it off this is one branch that changes nothing the gate reads, and the whole
                // reservation is absent from the boot. `gfxneuter 33 | M << 8` must be thrown BEFORE this arm.
                // 0.0.420 (P1): the SAME scope is opened for the SECOND window when switch 35 is on, so its plane
                // commit/expiry counters and its 60-frame bound are also per arm. With BOTH switches off nothing opens.
                if (gFs.on || gFs.plane_on) n48_fs_open(&gFs);
                n48_fs85_open(&gFs85);   // build 0.0.530: switch 85's per-scope fields start fresh with the same arm
                n48_fs_nop_open(&gFsNop);   // build 0.0.532 item 11 (a): the walk-NOPed marks start fresh with the window
                if (gFs.on || gFs.plane_on) n48_fs_seat_geo(&gFs, fs_geo_now());   // build 0.0.544 4b: members by console size
                // build 0.0.548: the learner starts fresh with the scope; LEARNED seats both members UNLEARNED
                // (they are learned from this arm's own frames). TABLED: not reached.
                if (gFs.on && gFsL.mode != N48_FS_MODE_TABLED) { n48_fs_learn_open(&gFsL); n48_fs_learn_seat(&gFs, &gFsL); }
                // 0.0.402 (b,): a NEW arm scope starts the LUT learn and the thread afresh. H5: gLutHave
                // is PER ARM SCOPE — cleared here — so 0.0.401's sticky `gLutHave` no longer makes the once-per-scope
                // resets dead. gLutScope is bumped so the fixed table is scoped to this arm and a thread that survives an
                // arm boundary refuses it as stale. gLutReady is NOT cleared: a LUT already written and read back stands.
                gLutScope++;
                gLutHave = 0u; gLutAttempted = 0u; gLutKicked = 0u; gLutTableN = 0u;
                did = 1u;
            } else st = 4;
        }
        // C5 part 2 — ONE LINE PER MISSING CONTINUOUS ITEM, same shape as the pre-arm checklist's own loop below,
        // printed on a REFUSED continuous arm attempt and on a bare read while switch 41 has a request pending.
        if (gXdContN && m != 2u && contMissing) {
            if (contMissing & 0x1u) HWLOG("gfx-commit:   CONTINUOUS ARM %s: switch 22 (in-flight deferral) is not ON",
                                          m == 1u ? "REFUSED" : "WOULD REFUSE");
            if (contMissing & 0x2u) HWLOG("gfx-commit:   CONTINUOUS ARM %s: switch 16 (the fence un-NOP) is not ON - "
                                          "a fence is REQUIRED in continuous mode", m == 1u ? "REFUSED" : "WOULD REFUSE");
            if (contMissing & 0x4u) HWLOG("gfx-commit:   CONTINUOUS ARM %s: switch 15 (X9-F pre-baseline forgiveness) "
                                          "is ON - must be OFF", m == 1u ? "REFUSED" : "WOULD REFUSE");
            if (contMissing & 0x8u) HWLOG("gfx-commit:   CONTINUOUS ARM %s: switch 19 (Exit C running budget) is ON "
                                          "(non-zero) - must be OFF", m == 1u ? "REFUSED" : "WOULD REFUSE");
            if (contMissing & 0x10u) HWLOG("gfx-commit:   CONTINUOUS ARM %s: the judged-frame cap %u has no room for "
                                          "N (%u) more commit(s) plus the %u-frame margin (judged so far %llu)",
                                          m == 1u ? "REFUSED" : "WOULD REFUSE", gXdFrameCap, gXdContN,
                                          kXdContCapMargin, (unsigned long long)gXdC.judged);
            if (contMissing & 0x20u) HWLOG("gfx-commit:   CONTINUOUS ARM %s: switch 35 (the second window/plane "
                                          "reservation) is not ON - T can only start from a plane-shaped commit, "
                                          "which the policy names only while 35 is on (F2)",
                                          m == 1u ? "REFUSED" : "WOULD REFUSE");
            if (contMissing & 0x40u) HWLOG("gfx-commit:   CONTINUOUS ARM %s: a VM fault is ALREADY LATCHED "
                                          "(GCVM_L2_PROTECTION_FAULT_STATUS_LO32 %#010x, read %s) - run `accel "
                                          "faultclear` first, or this arm's own fault-detection window starts "
                                          "blind for its whole duration (M5)",
                                          m == 1u ? "REFUSED" : "WOULD REFUSE", vfArmLo, vfArmOk ? "ok" : "FAILED");
        }
        // build 0.0.490 item 1: ONE LINE naming the refusal, on a refused arm and on a bare read (where it says what an
        // arm would refuse on right now). Never printed with 42 not ENFORCE, 13 OFF, or a continuous request pending.
        if (m != 2u && ehRefused)
            HWLOG("gfx-commit:   ARM %s: switch 42 is ENFORCE and switch 13 (headless) is ON - a ONE-SHOT arm would make the "
                  "headless producers eligible (R1 clean discharges R4; not reviewed). A continuous arm is allowed (0.0.490).",
                  m == 1u ? "REFUSED" : "WOULD REFUSE");
        // THE VERDICT IS THE FIRST LINE, always, armed or refused or read - lost an X9 verdict to the 512-byte cap and
        // this is the line an armed run is scored on.
        HWLOG("gfx-commit: ARM LEVEL IS %u (%s); one-shot %s%s. %s Buffers: candidate %s, read-back %s. Committed frames "
              "this boot %llu, gate attempts %llu. BUDGET: this arm %u (spent %u, %u left), next arm %u (, "
              "`gfxneuter 20 | N << 8`; 1 is the default and is 0.0.380's one-shot).",
              gXdArm, gXdArm == N48_SD_ARM_COMMIT ? "COMMIT" : (gXdArm == N48_SD_ARM_DECIDE ? "DECIDE" : "OFF"),
              n48_cm_shot_name(gXdShot.state),
              (m == 1u || m == 2u) ? (did ? " - CHANGED BY THIS VERB" : " - UNCHANGED") : " (read only, unchanged)",
              m == 1u && (missing || contMissing || ehRefused)
                  ? (missing ? "ARM REFUSED: the pre-arm checklist has missing item(s), each named on its own line below."
                             : (contMissing ? "CONTINUOUS ARM REFUSED: item(s) missing, each named on its own line below."
                                            : "ARM REFUSED: 42 ENFORCE with 13 ON (one-shot), named on the line above."))
                  : (m == 1u ? (gXdContN
                        ? "CONTINUOUS ARM: frames that clear EVERY rung of n48_cm_gate commit until N is spent or a "
                          "stop fires (see the CONTINUOUS lines below)."
                        : "ARMED: the next frame(s) that clear EVERY rung of n48_cm_gate commit, up to the budget, "
                          "and the arm disarms itself the instant the budget is spent.")
                             : (m == 2u ? "DISARMED." : "Read only.")),
              gXdNew ? "allocated" : "NONE", gXdBack ? "allocated" : "NONE",
              (unsigned long long)gXdCm.commits, (unsigned long long)gXdCm.attempts,
              gXdShot.budget, gXdShot.spent, n48_cm_shot_left(&gXdShot), gXdShotBudget);
        // C5 part 2 — SWITCH 41's OWN REQUEST, on every read of this verb (the same "print the request whether or
        // not anything is armed" convention every other switch here follows).
        HWLOG("gfx-commit:   continuous request (switch 41): N %u, T %u x %s ms (%llu us) - %s. Live shot: "
              "cont %u, cont_n %u, cont_t_us %llu, cont_start_us %llu, stop_why %u (%s).",
              gXdContN, gXdContT, gXdContTUnit100 ? "100" : "10", (unsigned long long)gXdContTUs,
              gXdContN ? "a continuous arm is requested" : "none - `gfxneuter 4` arms a one-shot",
              gXdShot.cont, gXdShot.cont_n, (unsigned long long)gXdShot.cont_t_us,
              (unsigned long long)gXdShot.cont_start_us, gXdShot.stop_why, n48_cm_stop_name(gXdShot.stop_why));
        // M5 (0.0.462 review) — THE VM-FAULT STATUS CAPTURED AT THIS INSTANT, ON THE ARM LINE (not just buried in
        // a refusal reason that only prints when it fires): an operator reading a SUCCESSFUL arm's own report can
        // see whether the fault-detection window started clean, without hunting for a refusal line that a clean
        // arm never printed.
        HWLOG("gfx-commit:   VM-fault status at this instant (M5): GCVM_L2_PROTECTION_FAULT_STATUS_LO32 %#010x "
              "(%s) - %s.", vfArmLo, vfArmOk ? "read" : "READ FAILED",
              !vfArmOk ? "UNPROVEN: a continuous arm would be REFUSED (fail closed)"
                       : vfArmLo ? "A FAULT IS LATCHED: a continuous arm would be REFUSED - run `accel faultclear`"
                                 : "clear");
        // ONE LINE PER MISSING ITEM. The list is printed on a REFUSED arm and on a bare read (where it says what an arm
        // would refuse on right now), and not on a successful arm, where there is nothing to name.
        if (m != 2u && missing)
            for (uint32_t b = 1u; b <= N48_CM_ARM_ALL; b <<= 1)
                if (missing & b)
                    HWLOG("gfx-commit:   ARM %s: %s", m == 1u ? "REFUSED" : "WOULD REFUSE", n48_cm_arm_item_name(b));
        if (m != 2u && !missing && m != 1u && !ehRefused)   // build 0.0.490: not while the one-shot would be refused
            HWLOG("gfx-commit:   the pre-arm checklist is CLEAN: `accel gfxneuter 4 | 1 << 8` would arm the one-shot.");
        // The observers and E1, on their own line either way, because they are the two the operator cannot read anywhere
        // else at this instant andC.5 asks for them to be re-read AT the arm rather than taken from minutes earlier.
        HWLOG("gfx-commit:   at this instant: X9 observers %#x of %#x (missing %#x), sampled %u, RULE E1 %s; N1 %s, latch "
              "%s, descriptor port %s, resprov %s, headless %s, DECISION %s. The dropped-write COUNTS are NOT a condition "
              "of arming (: `source-neuter` cannot be 0 in judge-only mode); they gate each FRAME, at "
              "n48_cm_gate's DEPENDENCY-STALE rung and at the caller's own pre-write check.",
              aw.observers, N48_DEP_OBS_REQUIRED, N48_DEP_OBS_REQUIRED & ~aw.observers, aw.sampled,
              req.e1_pass ? "PASS" : "NOT PASS", req.n1_on ? "ON" : "OFF", req.latch_enforced ? "ENFORCED" : "not enforced",
              req.descport_on ? "ON" : "OFF", req.resprov_on ? "ON" : "OFF", req.headless_on ? "ON" : "OFF",
              req.decide_armed ? "armed at DECIDE" : "NOT armed at DECIDE");
    } else if ((arg & 0xffull) == 8ull) {
        // 0.0.352 — X1's UNARMED REHEARSAL: `8 | M << 8`, M 0 off / 1 dry. It is NOT an arm level and cannot
        // become one: n48_cm_gate's first rung is `arm == COMMIT`, which only `gXdArm` sets, and only `4 | 1 << 8` sets that.
        // At M = 1 every frame whose segments all translated has its pages walked for host-memory writability, its IB read
        // back and the read-back compared against the bytes we gathered - with the write REPLACED BY NOTHING. Not free: it
        // re-reads a whole IB on Apple's own submit thread, so it is capped at 64 frames per boot.
        const uint32_t m = (uint32_t)(arg >> 8);
        gXdCommitMode = (m == kXdCommitDry) ? kXdCommitDry : kXdCommitOff;
        HWLOG("gfx-commit: rehearsal mode is now %u (0 off, 1 dry: walk, read back, compare - NO WRITE). The COMMIT arm level "
              "is untouched and is still %u (2 = COMMIT); this verb cannot set it.", gXdCommitMode, gXdArm);
    } else if ((arg & 0xffull) == 9ull) {
        // 0.0.358: THE SDMA DRAIN'S TLB-INVALIDATE ACK WAIT, `9 | M << 8`: M 1 keeps it (the default, upstream's
        // sdma_v7_0 wait), M 2 neuters it as 0.0.269-0.0.357 did, `9` alone reads it. Takes effect at the next drained IB. A kept
        // wait whose ACK never comes parks the SDMA ring in the poll (retry 0xfff) - M 2 is the way back without a rebuild.
        const uint32_t m = (uint32_t)(arg >> 8);
        if (m == 1u) gDxAckReal = 1u; else if (m == 2u) gDxAckReal = 0u;
        HWLOG("drain: TLB-invalidate ACK waits are now %s%s; kept %llu (already kept %llu), neutered %llu",
              gDxAckReal == 1u ? "KEPT (ref/mask as Apple wrote them, renumbered to gfx12 GCVM_INVALIDATE_ENGn_ACK)"
                               : "NEUTERED (ref 0, mask 0: the 0.0.357 behaviour; X9 v2 refuses on every one)",
              m ? "" : " (read only, unchanged)", (unsigned long long)gDx.pollsKept, (unsigned long long)gDx.pollsAlreadyKept,
              (unsigned long long)gDx.pollsNeutered);
    } else if ((arg & 0xffull) == 10ull) {
        // M4-DESC-KEXT-PORT (notes/M4-DESC-KEXT-PORT.md): THE DESCRIPTOR-PATH SWITCH, `10 | M << 8`: M 1 on, M 2 off, `10` alone
        // reads it. OFF by default. On, the Apple-frame policy passes XLAT12_EXTRA_INLINE_DESC | _TABLE_DESC | _DESC_INV with
        // gfxc_read-backed snapshots and the producer ledger. Any change moves the ledger's epoch, so it starts empty.
        const uint32_t m = (uint32_t)(arg >> 8);
        if (m == 1u || m == 2u) {
            gXdDescPort = (m == 1u) ? 1u : 0u;
            __atomic_fetch_add(&gXdDpEpoch, 1u, __ATOMIC_RELAXED);
        }
        HWLOG("descport: the table/inline descriptor path is %s%s; reads %llu (refused %llu), segments with table draws %llu, table "
              "draws %llu, cache invalidates placed %llu, segments refused IB_ERR_DESC %llu (PROVENANCE %llu), frames without a "
              "context key %llu; LEDGER %u entr(y/ies), fed by %llu committed frame(s) (+%llu), refused feeds %llu (gate) %llu "
              "(no context), cleared %llu, unmaps %llu (under the lock %llu, busy %llu), asked %llu, proven %llu, overflow %llu",
              gXdDescPort ? "ON" : "OFF (default)", (m == 1u || m == 2u) ? "" : " (read only, unchanged)",
              (unsigned long long)gXdDp.reads, (unsigned long long)gXdDp.readFail, (unsigned long long)gXdDp.segsTable,
              (unsigned long long)gXdDp.tableDraws, (unsigned long long)gXdDp.inv, (unsigned long long)gXdDp.refusedDesc,
              (unsigned long long)gXdDp.provenance, (unsigned long long)gXdDp.noCtx, gXdLed.n,
              (unsigned long long)gXdDp.fedFrames, (unsigned long long)gXdDp.added, (unsigned long long)gXdLed.refusedGate,
              (unsigned long long)gXdLed.refusedCtx, (unsigned long long)gXdLed.clears, (unsigned long long)gXdLed.unmaps,
              (unsigned long long)gXdDp.unmapLocked, (unsigned long long)gXdDp.unmapBusy, (unsigned long long)gXdLed.asked,
              (unsigned long long)gXdLed.proven, (unsigned long long)gXdLed.overflow);
        // 0.0.379 — AND WHAT IS ACTUALLY IN IT. item 7: the summary above prints `asked`/`proven` but never
        // the CONTENTS, so a run that proved nothing cannot be told from a run holding the WRONG surfaces. One line per entry,
        // bounded by N48_DL_MAX, plus the classification of why it is empty when it is. Read-only, and off the judged-frame
        // path entirely - this is the operator's own read verb.
        HWLOG("descport: LEDGER CONTENTS - %u of %u slot(s), recorded under arm %u epoch %u (synced %u); EMPTY-WHY %s "
              "(feeds %llu, fed ok %llu, added %llu, clears %llu, unmap-dropped %llu)",
              gXdLed.n, N48_DL_MAX, gXdLed.arm, gXdLed.epoch, gXdLed.synced, n48_dl_why_name(n48_dl_empty_why(&gXdLed)),
              (unsigned long long)gXdLed.feeds, (unsigned long long)gXdLed.fedOk, (unsigned long long)gXdLed.added,
              (unsigned long long)gXdLed.clears, (unsigned long long)gXdLed.unmapDropped);
        for (uint32_t k = 0; k < gXdLed.n && k < N48_DL_MAX; k++)
            HWLOG("descport:   led[%u] ctx %llu va %#llx gfx12 SW_MODE %u base page %#llx (0 = none: never a key)%s", k,
                  (unsigned long long)gXdLed.e[k].ctx, (unsigned long long)gXdLed.e[k].va, gXdLed.e[k].mode,
                  (unsigned long long)gXdLed.e[k].page,
                  // 0.0.394: name the new state on the entry's own line, and ONLY while it is set - with the
                  // switch off no entry carries the flag, so this line is byte for byte 0.0.393's.
                  (gXdLed.e[k].flags & N48_DL_F_WITHDRAWN)
                      ? " WITHDRAWN-BY-UNMAP (kept across a covering unmap; the key decides at the ask)" : "");
        // 0.0.446 ( fix (5)): the un-feed path's own counters, on their OWN line so the two lines above
        // stay byte for byte 0.0.445's. Read-only, operator verb only.
        HWLOG(N48_DL_UNFEED_REPORT_FMT,
              (unsigned long long)gXdLed.unfeedAsks, (unsigned long long)gXdLed.unfeedRemoved, gXdLedUnfeedQ.n,
              gXdLedUnfeedQ.overflow, (unsigned long long)gXdLed.unfeedOverflowClears);
        gfxsrc_desc_switch_line();
    } else if ((arg & 0xffull) == 11ull) {
        // : THE RESIDENCY-PROVENANCE SWITCH, `11 | M << 8`: M 1 on, M 2 off, `11` alone reads it. OFF by default, and
        // it acts only while the descriptor path (`10 | 1 << 8`) is on too. Any change moves the ledger's epoch, so it starts empty.
        const uint32_t m = (uint32_t)(arg >> 8);
        if (m == 1u || m == 2u) {
            gXdResProv = (m == 1u) ? 1u : 0u;
            __atomic_fetch_add(&gXdDpEpoch, 1u, __ATOMIC_RELAXED);
        }
        // build 0.0.453 item 7 (inv-f84/REPORT.txt): this was ONE HWLOG call whose format string alone is 641
        // bytes (measured), already past n48_logf's 512-byte line buffer (src/amd/n48log.cpp: `char line[512]`)
        // before ANY value was substituted - so the tail (elemMismatch and both swizzle/type warning counters) was
        // silently cut on every read of this report. Split into four lines, each under 512 bytes even at the
        // worst-case magnitude for every field (every %llu at UINT64_MAX): 266 / 318 / 259 / 373 bytes measured.
        // Same `resprov:` prefix on every line, same discipline the project's own tgtsample split (0.0.390) uses.
        HWLOG("resprov: residency provenance is %s%s%s; copies handed in %llu (switch off %llu, lock busy %llu, "
              "WindowServer not bound %llu), RECORDED %llu.",
              gXdResProv ? "ON" : "OFF (default)", (m == 1u || m == 2u) ? "" : " (read only, unchanged)",
              (gXdResProv && !gXdDescPort) ? " - INERT: the descriptor path is off" : "",
              (unsigned long long)gXdRpC.notes, (unsigned long long)gXdRpC.off, (unsigned long long)gXdRpC.busy,
              (unsigned long long)gXdRpC.notBound, (unsigned long long)gXdRpC.recorded);
        HWLOG("resprov: refused: not copied %llu, unverified %llu, not WindowServer's %llu, no context %llu, no VA "
              "%llu, split VRAM %llu, mode %llu, not re-tiled %llu, full %llu.",
              (unsigned long long)gXdRp.refused[N48_RP_REC_NOT_COPIED], (unsigned long long)gXdRp.refused[N48_RP_REC_UNVERIFIED],
              (unsigned long long)gXdRp.refused[N48_RP_REC_NOT_WS], (unsigned long long)gXdRp.refused[N48_RP_REC_NO_CTX],
              (unsigned long long)gXdRp.refused[N48_RP_REC_NO_VA], (unsigned long long)gXdRp.refused[N48_RP_REC_SPLIT],
              (unsigned long long)gXdRp.refused[N48_RP_REC_MODE], (unsigned long long)gXdRp.refused[N48_RP_REC_NOT_RETILED],
              (unsigned long long)gXdRp.refused[N48_RP_REC_FULL]);
        HWLOG("resprov: table %u entr(y/ies), asked %llu, proven %llu, stale %llu, walk refused %llu, unmaps %llu, "
              "sweeps %llu (dropped %llu), dropped %llu.",   // 0.0.523 (item 12(c)): `rebinds` counted SWEEPS (every note_copy)
              gXdRp.n, (unsigned long long)gXdRp.asked,
              (unsigned long long)gXdRp.proven, (unsigned long long)gXdRp.stale, (unsigned long long)gXdRp.walkRefused,
              (unsigned long long)gXdRp.unmaps, (unsigned long long)gXdRp.sweeps, (unsigned long long)gXdRp.sweepDropped,
              (unsigned long long)gXdRp.dropped);
        HWLOG("resprov: pending queue: queued %llu, drained %llu, raced %llu, DROPPED (queue full) %llu, "
              "clear log %llu event(s); swizzle records disagreed (warning, not a refusal): swizzle "
              "%llu, type %llu; elem mismatch %llu.",
              (unsigned long long)gXdRpQ.queued, (unsigned long long)gXdRpQ.drained, (unsigned long long)gXdRpQ.raced,
              (unsigned long long)gXdRpQ.dropped, (unsigned long long)n48_rp_clr_mark(&gXdRpClr),
              (unsigned long long)navi48_resprov_warn_swz(), (unsigned long long)navi48_resprov_warn_type(),
              (unsigned long long)gXdRp.elemMismatch);
        // build 0.0.455 item 5 (decide45): the busy-lock unmap queue's own scoreboard, on EVERY read of this
        // report - so "the ledger was never blindly wiped" (or the opposite) is a recorded fact, never an
        // absence. A SEPARATE line (measured under 512 B), same discipline as the 0.0.453 item 7 split above.
        HWLOG("resprov: busy-lock unmap queue (item 5, CAP %u, dirty ctx cap %u): pushed %llu, drained %llu, "
              "overflowed %llu, lock spins %llu; on overflow: BOUNDED (per-context range) wipes %llu, "
              "WHOLE-LEDGER wipes %llu.",
              N48_RPUQ_CAP, N48_RPUQ_DIRTY_CTX_MAX, (unsigned long long)gXdRpUnmapQ.s.pushed,
              (unsigned long long)gXdRpUnmapQ.s.drained, (unsigned long long)gXdRpUnmapQ.s.overflowed,
              (unsigned long long)gXdRpUnmapQ.s.lockSpins, (unsigned long long)gXdRpUnmapS.boundedWipes,
              (unsigned long long)gXdRpUnmapS.wholeWipes);
    } else if ((arg & 0xffull) == 17ull) {
        // 0.0.380: THE EXACT-RANGE UNMAP, `17 | M << 8`: M 1 on, M 2 off, `17` alone reads it. OFF by default, and
        // it acts only while the descriptor path (`10 | 1 << 8`) is on. Any change moves the ledger's epoch, so no entry
        // recorded under one drop rule is ever answered under the other.
        const uint32_t m = (uint32_t)(arg >> 8);
        if (m == 1u || m == 2u) {
            gXdDlExact = (m == 1u) ? 1u : 0u;
            __atomic_fetch_add(&gXdDpEpoch, 1u, __ATOMIC_RELAXED);
        }
        gfxsrc_desc_switch_line();
        HWLOG("descport: exact-range unmap is %s%s%s; unmaps %llu (under the lock %llu, busy %llu), entries dropped %llu, "
              "KEPT %llu, wholesale fallbacks %llu. OFF = the unmapVA's va/size are not read by the ledger at all.",
              gXdDlExact ? "ON" : "OFF (default)", (m == 1u || m == 2u) ? "" : " (read only, unchanged)",
              (gXdDlExact && !gXdDescPort) ? " - INERT: the descriptor path is off" : "",
              (unsigned long long)gXdLed.unmaps, (unsigned long long)gXdDp.unmapLocked, (unsigned long long)gXdDp.unmapBusy,
              (unsigned long long)gXdLed.unmapDropped, (unsigned long long)gXdLed.unmapKept,
              (unsigned long long)gXdLed.unmapNoRange);
    } else if ((arg & 0xffull) == 18ull) {
        // 0.0.380: THE PHYSICAL-PAGE KEY, `18 | M << 8`: M 1 on, M 2 off, `18` alone reads it. OFF by default, and
        // it acts only while the descriptor path (`10 | 1 << 8`) is on. Any change moves the ledger's epoch. It can only ever
        // REFUSE an answer the ledger would otherwise have given.
        const uint32_t m = (uint32_t)(arg >> 8);
        if (m == 1u || m == 2u) {
            gXdDlPgKey = (m == 1u) ? 1u : 0u;
            __atomic_fetch_add(&gXdDpEpoch, 1u, __ATOMIC_RELAXED);
        }
        gfxsrc_desc_switch_line();
        HWLOG("descport: physical-page key is %s%s%s; asked %llu, proven %llu, refused for no page %llu (OUR 8-TARGET CAP %llu "
              "of them - `keyNoPage >> keyMoved` with this high is US, not Apple), refused because the PAGE MOVED %llu. "
              "OFF = no page is resolved at the ask and the key is (context, VA, mode) as before.",
              gXdDlPgKey ? "ON" : "OFF (default)", (m == 1u || m == 2u) ? "" : " (read only, unchanged)",
              (gXdDlPgKey && !gXdDescPort) ? " - INERT: the descriptor path is off" : "",
              (unsigned long long)gXdLed.asked, (unsigned long long)gXdLed.proven,
              (unsigned long long)gXdLed.keyNoPage, (unsigned long long)gXdLed.keyCapped,
              (unsigned long long)gXdLed.keyMoved);
    } else if ((arg & 0xffull) == 21ull) {
        // 0.0.382: THE DEFERRED DRAIN, `21 | M << 8`: M 1 on, M 2 off, `21` alone reads it. OFF by default, and it
        // acts only while the descriptor path (`10 | 1 << 8`) is on. Any change moves the ledger's epoch AND re-seats the
        // clear-ring mark, so no entry recorded under one drop regime is ever answered under the other and no event pushed
        // before the switch is ever replayed into the ledger after it.
        //
        // WHAT IT REPLACES, and this is the whole point: gfxsrc_desc_unmap's LOCK-BUSY branch no longer bumps gXdDpEpoch. With
        // the bump in place the change would be worthless - the epoch wipes EVERY context at the top of the next judged frame,
        // before the target walk and before any ask, and arm9's own dpled841 column shows exactly that happening between the
        // one feed (f1, `ep 2`) and the first ask (f23, `ep 4`). It is one or the other, never both.
        const uint32_t m = (uint32_t)(arg >> 8);
        if (m == 1u || m == 2u) {
            gXdDlDrain = (m == 1u) ? 1u : 0u;
            __atomic_fetch_add(&gXdDpEpoch, 1u, __ATOMIC_RELAXED);
            if (gXdLock && IOLockTryLock(gXdLock)) {
                gXdLedClr = n48_rp_clr_mark(&gXdRpClr);   // re-seated: the drain starts from NOW, never from a stale mark
                IOLockUnlock(gXdLock);
            }
        }
        gfxsrc_desc_switch_line();
        HWLOG("descport: the deferred drain is %s%s%s. ON, an unmapVA that finds the ledger's lock busy bumps NOTHING - its "
              "event is already in the clear ring and the next frame under the lock applies it PER ENTRY. OFF (the default) "
              "is 0.0.381's line for line: the busy branch moves the epoch and the next frame's sync wipes every context.",
              gXdDlDrain ? "ON" : "OFF (default)", (m == 1u || m == 2u) ? "" : " (read only, unchanged)",
              (gXdDlDrain && !gXdDescPort) ? " - INERT: the descriptor path is off" : "");
    } else if ((arg & 0xffull) == 22ull) {
        // 0.0.384 — THE KEYSTONE WITHDRAWAL'S IN-FLIGHT DEFERRAL. `22 | M << 8`: M 1 on, M 2 off, `22`
        // alone reads it. OFF BY DEFAULT AND OFF AT BOOT; 17/18/19/20/21 were taken, so 22 is the next free selector.
        //
        // THIS IS A HARDWARE-PATH SWITCH AND IT CHANGES WHEN OUR OWN PAGE-TABLE WRITE HAPPENS, NOT WHETHER. ON, an
        // unmapVA that arrives while a committed frame is in flight leaves root[511] STANDING and records the
        // withdrawal; the next unmap after the window closes performs it in full. The window closes at the EARLIEST
        // of the committed frame's observed end of pipe (gfx_fence828.h's sticky `ever` latch) and a 2 s bound.
        // OFF, every line of this is unreachable: n48_ksd_eval's first clause answers N48_KSD_NOW_OFF and the
        // withdrawal block runs on exactly 0.0.383's condition.
        const uint32_t m = (uint32_t)(arg >> 8);
        // C5 part 2 (an internal design note Q2) — "switches 22 and 16 REFUSE being turned OFF while a
        // continuous arm stands": a continuous arm's OWN arm-time checklist required this switch ON, and its
        // withdrawal-inside-a-flight stop depends on it staying on for as long as the arm does — turning it off
        // mid-arm would silently widen the safety envelope the arm was granted against. Turning it ON, or reading,
        // is always allowed; only OFF (`m == 2`) is refused, and only while `gXdShot.cont && ARMED`.
        const bool contStanding = gXdShot.cont && gXdShot.state == N48_CM_SHOT_ARMED;
        if (m == 2u && contStanding) { st = 5; }
        else if (m == 1u || m == 2u) gKsDeferOn = (m == 1u) ? 1u : 0u;
        ks_defer_line(m == 2u && contStanding ? "REFUSED - a continuous arm stands"
                                              : (m == 1u || m == 2u) ? "changed by this verb" : "read only, unchanged");
    } else if ((arg & 0xffull) == 23ull) {
        // 0.0.385 — THE PRE-ARM CARVE FILL. `23 | M << 8`: M 1 on, M 2 off, `23` alone reads it.
        // OFF BY DEFAULT AND OFF AT BOOT; 17/18/19/20/21/22 were taken, so 23 is the next free selector.
        //
        // THIS SWITCH WRITES VRAM WE OWN, AND ONLY AT `ringmap 1`. On, ringmap's build path pattern-fills the GE ring
        // carve [ring_va, +XLAT12_GE_RING_TOTAL) with 0x5A5A0000 | page index through the same navi48_vram_write_mm
        // path it already uses for the L1 block and the descriptor page - the region ringmap's own eight guards have
        // just proved is ours and reachable by no allocator of Apple's or ours. Off, not one byte of that block runs
        // and ringmap is 0.0.384's line for line.
        //
        // THE ORDER MATTERS: throw this BEFORE `ringmap 1`, and `ringmap 1` before `gfxneuter 3`. The boot chain's
        // step [8] runs `ringmap 1` with the switch still off (nothing can set it before the chain), so the operator
        // re-runs `ringmap 1` by verb after throwing it - the build is idempotent by construction.
        const uint32_t m = (uint32_t)(arg >> 8);
        if (m == 1u || m == 2u) gCaFillOn = (m == 1u) ? 1u : 0u;
        ca_fill_line((m == 1u || m == 2u) ? "`gfxneuter 23` changed it" : "`gfxneuter 23` read it only, unchanged");
    } else if ((arg & 0xffull) == 24ull) {
        // 0.0.386 — THE COMMIT-GATE TARGET BEFORE/AFTER SAMPLE. `24 | M << 8`: M 1 on, M 2 off, `24` alone reads it.
        // OFF BY DEFAULT AND OFF AT BOOT; 17/18/19/20/21/22/23 were taken, so 24 is the next free selector.
        //
        // THIS SWITCH ADDS READS AND NOTHING ELSE. On, a frame on the armed COMMIT+TRANSLATE path has its own colour
        // target sampled through its own page table immediately before the IB rewrite, and the same sample is taken
        // again at the first end of flight - reusing the keystone deferral's own definition of that (gfx_keystone.h:
        // the fence828 end-of-pipe latch, or the 2 s bound). Off, the BEFORE rule's FIRST clause answers
        // N48_TS_BF_OFF, the AFTER site is one volatile load, and not one dword is read.
        //
        // THE ORDER: throw this BEFORE `gfxneuter 4 | 1 << 8` arms the one-shot. A frame judged in between is judged
        // with the instrument off and the pair is simply not taken for it.
        const uint32_t m = (uint32_t)(arg >> 8);
        if (m == 1u || m == 2u) gTsOn = (m == 1u) ? 1u : 0u;
        ts_report_line((m == 1u || m == 2u) ? "`gfxneuter 24` changed it" : "`gfxneuter 24` read it only, unchanged");
    } else if ((arg & 0xffull) == 25ull) {
        // 0.0.386 — THE HOST-PAGE RAM BOUND'S A/B. `25 | M << 8`: M 1 FORCES THE LEGACY CONSTANT
        // 0x800000000, M 2 returns to the value derived from the EFI memory map (the DEFAULT), `25` alone reads it.
        // 17/18/19/20/21/22/23/24 were taken, so 25 is the next free selector.
        //
        // THE DEFAULT IS THE DERIVED VALUE, not the constant, and that is deliberate: the constant is the defect
        // arm12 reproduced, and a fix that has to be switched on is a fix nobody runs. The switch exists so that one
        // boot can be measured both ways - throw it, re-read the `gfxc-ramtop:` line, and every subsequent host-page
        // read uses 0.0.385's bound. It is the ONLY writer of gRamTopUse after start().
        //
        // NARROWING IS THE ONLY DIRECTION THIS SWITCH MOVES THE GUARD: gRamTopDerived is already floored at the legacy
        // constant, so M 1 can only ever make the guard refuse MORE. It can never widen anything.
        const uint32_t m = (uint32_t)(arg >> 8);
        if (m == 1u || m == 2u) {
            gRamTopForced = (m == 1u) ? 1u : 0u;
            gRamTopUse    = gRamTopForced ? N48_RT_LEGACY_TOP : gRamTopDerived;
        }
        gfxc_ramtop_line((m == 1u || m == 2u) ? "`gfxneuter 25` changed it" : "`gfxneuter 25` read it only, unchanged");
        // No gfxc_reject_line() here: the common report below this chain prints it on EVERY read of this verb.
    } else if ((arg & 0xffull) == 26ull) {
        // 0.0.387 ( ->) — THE IDLE-TIME RING WRITE. `26 | M << 8`: **M 1 PERFORMS IT NOW** if the
        // pipeline is provably idle and refuses loudly otherwise, M 2 LOCKS THE BOOT OUT so no later call can write,
        // `26` alone reads this line and writes nothing. 17..25 were taken, so 26 is the next free selector.
        //
        // 0.0.388 — **M 3 (`gfxneuter 794`) IS THE SAME ACTION UNDER A NARROWER IDLE RULE.**
        // arm14 asked four times with M 1 and was REFUSED four times by M 1's own GUI_ACTIVE clause, at
        // `GRBM_STATUS 0xa800382c (GUI_ACTIVE 1 CP_BUSY 1 GE_BUSY 0 SPI_BUSY 0), CP_RB0_RPTR 0x80 WPTR 0x80` - i.e.
        // with's own criterion MET and the two units the hypothesis is about IDLE. GUI_ACTIVE has never been
        // observed clear after CP init in any run on disk. M 3 therefore requires `RPTR == WPTR` + `GE_BUSY 0` +
        // `SPI_BUSY 0` and DOES NOT CONSULT GUI_ACTIVE or CP_BUSY - while still decoding and printing all four bits.
        // **M 1's rule is untouched**, M 2 still locks both out, and the ONE WRITE PER BOOT is shared between them.
        // The three per-ask lines name the rule in force; a bare `26` reports asks/refusals/writes PER RULE.
        //
        // THIS IS THE ONE SWITCH IN THIS KEXT THAT WRITES A GRAPHICS REGISTER. It writes exactly seven dwords:
        // GRBM_GFX_INDEX forced to broadcast, the six GE/attribute ring base and size registers with the values
        // d_rings already emits into every translated frame, and GRBM_GFX_INDEX restored to the value it just read.
        // It writes them ONCE per boot. It does NOT clear the fault status, does not run `faultclear`, does not
        // touch root[511], the flight ring, the keystone deferral or the class-A dump's state, does not write VRAM, a
        // page table or an IB, and does not modify d_rings, whose extra block has one spare dword.
        //
        // IT IS NOT A MODE, SO THERE IS NOTHING TO LEAVE ON. Unlike 23/24/25 there is no flag any other code path
        // reads: `gRi` is written and read ONLY by ri_program_rings and ri_report_line, and the hot path has not
        // gained so much as a volatile load - the whole feature is unreachable except through this branch.
        //
        // THE ORDER: the arm block and `armgate` come first, then `wskill`, and THIS VERB GOES
        // IMMEDIATELY AFTER `wskill`, in the window where the old WindowServer is dead and the new one has not yet
        // submitted. Listing it twice is harmless and is the cheap way to catch the window: a refusal latches
        // nothing and costs two log lines, and the second call refuses with ALREADY once the first has written.
        const uint32_t m = (uint32_t)(arg >> 8);
        if (m == 2u) gRi.locked = 1u;
        if (m == 1u || m == 3u) (void)ri_program_rings(m);
        ri_report_line(m == 1u ? "`gfxneuter 282` asked under the FULL rule"
                     : m == 3u ? "`gfxneuter 794` asked under the GE/SPI rule"
                     : m == 2u ? "`gfxneuter 26 | 2 << 8` LOCKED this boot out"
                               : "`gfxneuter 26` read it only, nothing was written");
    } else if ((arg & 0xffull) == 27ull) {
        // 0.0.389 (notes 880 H6 (e), 881) — GAP 1 ON THE ARMED PATH. `27 | M << 8`: M 1 ON (= 283), M 2 OFF,
        // `27` alone reads this line and changes nothing. 17..26 were taken, so 27 is the next free selector.
        //
        // THIS SWITCH WRITES NO REGISTER AND NO MEMORY. It sets one flag that `gfxsrc_policy` reads when it builds
        // the translated frame's `xlat12_draw_extra`; everything it then changes is IN THE IB, inside the pad the
        // segment already carries. gfx_rasterarm.h has the measurement it rests on and what it does NOT set.
        //
        // THE ORDER: throw this BEFORE `gfxneuter 4 | 1 << 8` arms the one-shot. A frame judged in between is
        // translated with the switch off, and the `gfx-xlat:` frame line prints the flags that were in force for
        // THAT frame, so a mixed run can never be misread.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t f = gRaOn;
        const int changed = n48_ra_set(m, &f);
        if (changed) gRaOn = f;
        ra_report_line(changed ? "`gfxneuter 27` changed it" : "`gfxneuter 27` read it only, unchanged");
    } else if ((arg & 0xffull) == 28ull) {
        // 0.0.390 — PER-CONSUMER POSITIVE PROVENANCE. `28 | M << 8`: M 1 ON (= 284), M 2 OFF, `28` alone
        // reads this line and changes nothing. 17..27 were taken, so 28 is the next free selector ( says the
        // same, and this chain is where it can be checked).
        //
        // THIS SWITCH WRITES NO REGISTER, NO PAGE, NO IB AND NO PACKET, and it changes not one translated dword. What
        // it changes is WHICH QUESTION the COMMIT gate's dependency rung asks - gfx_dep.h's n48_cp_eval instead of the
        // boot-global source-neuter count - plus three things that only exist to make that question answerable: a
        // second, ARM-SCOPED witness beside the lifetime one (64 rows, because the 16-row one overflowed 99 times on
        // arm13 and `witness_over` is itself a refusing rung), a ring of the neutered frames since the arm, and a
        // SECOND before/after sample slot so the SECOND committed frame of a two-frame chain is measured at all.
        //
        // THE ORDER: throw this BEFORE `gfxneuter 4 | 1 << 8` arms the one-shot, and before `wskill`. A frame judged
        // in between is judged with the rule off, and the `cprov:` line says how many asks the rule actually saw.
        const uint32_t m = (uint32_t)(arg >> 8);
        if (m == 1u || m == 2u) gXpOn = (m == 1u) ? 1u : 0u;
        // D8 (D4-PRIME-FIXES.md item 8,  (B)) — 28 OFF FORCES 40 OFF. D4' (switch 40) can only ever be
        // ARMED while 28 (and 30) are already on (the switch-40 verb's own guard, below); turning 28 off out from
        // under an armed D4' must not leave it silently ON with its own precondition gone. WRITES NO REGISTER.
        if (m == 2u) gD4On = 0u;
        xp_report_line((m == 1u || m == 2u) ? "`gfxneuter 28` changed it" : "`gfxneuter 28` read it only, unchanged");
    } else if ((arg & 0xffull) == 29ull) {
        // 0.0.394 — KEEP ACROSS A COVERING UNMAP. `29 | M << 8`: M 1 ON, M 2 OFF, `29` alone reads it.
        // OFF BY DEFAULT AND OFF AT BOOT; 17..28 were taken, so 29 is the next free selector.
        //
        // WHY. arm19b's ledger held our fill's one entry from f1 to f23, and WindowServer's OWN covering unmap of the whole
        // surface range (: fire #68, `va 0x400800000 size 0x870000`) withdrew it 8 s after the commit; the same VA
        // was mapped again at fire #162 and nothing re-fed the ledger. The three consumer asks (f67/85/93) all came after
        // that, so R1 was never askable. `n48_dl_unmap_keeps` answers DROP whenever an unmap covers the base VA. ON, such an
        // entry is KEPT and marked withdrawn-by-unmap, its recorded physical page untouched; the key-on ask (`gfxneuter 18`)
        // then decides - proven only if the page mapped at the ask IS the recorded page, refused as `keyMoved` otherwise. A
        // re-map with a different page can never be proven; a re-map of the SAME page is the fill's own pixels.
        //
        // THIS SWITCH WRITES NO REGISTER AND NO PAGE. It changes one ledger decision; OFF, every path it touches is 0.0.393's
        // line for line. ON WITHOUT 18 IS FAIL-OPEN and the report below says so: with no page resolved at the ask there is
        // nothing to compare, so a kept entry answers yes for whatever now lives at the VA. 17 and 18 are ON in the run
        // designs, and 29 is only meaningful with 17 on - with 17 off the whole context still drops wholesale.
        //
        // THE ORDER: throw this BEFORE `gfxneuter 10` and before the arm, as 17/18/21 are thrown. Throwing it moves the
        // ledger's epoch, so no entry recorded under the old rule is ever answered under this one.
        const uint32_t m = (uint32_t)(arg >> 8);
        if (m == 1u || m == 2u) {
            gXdDlKeep = (m == 1u) ? 1u : 0u;
            gXdLed.keep = gXdDlKeep;   // the ledger reads it on BOTH the locked drop and the deferred drain
            __atomic_fetch_add(&gXdDpEpoch, 1u, __ATOMIC_RELAXED);
        }
        gfxsrc_desc_switch_line();
        HWLOG("descport: keep-across-unmap (, `gfxneuter 29 | M << 8`) is %s%s%s; entries KEPT across a covering unmap "
              "%llu, asks PROVEN after a re-map %llu, refused because the page MOVED after a re-map %llu.",
              gXdDlKeep ? "ON" : "OFF (default)", (m == 1u || m == 2u) ? "" : " (read only, unchanged)",
              (gXdDlKeep && !gXdDescPort) ? " - INERT: the descriptor path is off"
                          : (gXdDlKeep && !gXdDlExact) ? " - INERT: the exact-range unmap (17) is off"
                          : (gXdDlKeep && !gXdDlPgKey) ? " - FAIL-OPEN: the physical-page key (18) is off" : "",
              (unsigned long long)gXdLed.keptAcross, (unsigned long long)gXdLed.provenRemap,
              (unsigned long long)gXdLed.movedRemap);
    } else if ((arg & 0xffull) == 30ull) {
        // 0.0.395 (an internal design note v2 "Switch and identity") — R5′. `30 | M << 8`: M 1 ON, M 2 OFF, `30`
        // alone reads it. OFF BY DEFAULT AND OFF AT BOOT; 17..29 were taken, so 30 is the next free selector (
        // said "30 free"; this chain is where it is checked).
        //
        // THIS SWITCH WRITES NO REGISTER, NO PAGE, NO IB AND NO PACKET. It changes not one translated dword. What it
        // changes is WHICH R5 ANSWER the COMMIT gate's dependency rung reads: 0.0.394's `neuter_unknown_writeset`
        // (`n48_cp_unknown`, VA-keyed, program-complete) or R5′'s BLIND bucket (`n48_r5_unknown`, physical-keyed,
        // walk-complete, dispatch-bounded) under the APPENDED reason `neuter-unreadable-writeset`. The instruments -
        // the three buckets, the hazard page set, and arm21 lines 1-4 - are fed by `gfxneuter 28` whether 30 is on or
        // off, which is the memo's deliberate asymmetry: with 30 OFF the instruments move and the DECISION does not.
        // With 28 OFF nothing runs at all.
        //
        // THE ORDER: throw 28 first, then 30, BEFORE `gfxneuter 4 | 1 << 8` arms the one-shot and before `wskill`. A
        // frame judged with 30 off was judged by 0.0.394's rule, and the `cprov:` lines say which answer was read.
        const uint32_t m = (uint32_t)(arg >> 8);
        if (m == 1u || m == 2u) gR5On = (m == 1u) ? 1u : 0u;
        // D8 (D4-PRIME-FIXES.md item 8,  (B)) — 30 OFF FORCES 40 OFF. Same reasoning as 28's own site
        // above: D4' may only ever be armed with 30 already on, so turning 30 off must not leave it on regardless.
        if (m == 2u) gD4On = 0u;
        // 0.0.396 ( binding fix 5): the four R5′ lines belong to 28's switch; with it off there is nothing to print.
        if (gXpOn) r5_report_lines14();
        cprov_gate_line();
    } else if ((arg & 0xffull) == 31ull) {
        // 0.0.398 ( DESIGN items 1-3;) — THE FILL-COLOUR RETARGET. `31 | M << 8`: M 1..4 places
        // a 16-byte float4 colour preset in the relocation arena and turns the retarget ON; M 0xFF turns it OFF;
        // `31` alone reads this line and changes nothing. OFF BY DEFAULT AND OFF AT BOOT; 17..30 were taken, so 31 is
        // the next free selector (checked against this chain).
        //
        // WHAT IT CHANGES. `ws_B_ColorFill` does not clear with a constant: its SPI_SHADER_USER_DATA_PS_2/_3 pair is
        // the plain 64-bit VA of the 16-byte float4 it LOADS as its colour ( measured 0x4000c0110 in
        // arm21's frame 1). With this on, the translator rewrites that pair to OUR float4 (XLAT12_EXTRA_FILL_COLOR),
        // so the flat value the presented surface gets comes from pixels we chose rather than from black (0,0,0,1).
        //
        // THIS SWITCH WRITES NO REGISTER, NO PAGE TABLE, NO IB AND NOTHING OF APPLE'S. The only memory it writes is
        // our own 16 bytes inside the ring region's arena tail, whose VA is already mapped R/W/X through our L1 block
        // (gfx_reloc.h,). THE TRANSLATOR is what rewrites the client's IB, and only under the flag.
        //
        // THE ORDER: throw it BEFORE `gfxneuter 4 | 1 << 8` arms the one-shot, so the frame the gate commits is the
        // one that is retargeted. A later bare `31` reports the boot's totals. A placement that cannot be made leaves
        // the switch OFF and says so (fail-closed, item 2): no stale pointer ever reaches the fill.
        const uint32_t m = (uint32_t)(arg >> 8);
        int changed = 0;
        if (m == 0u) {
            /* read only */
        } else if (m == 0xFFu) {
            gXdFillColorOn = 0u; changed = 1;
        } else if (m >= 1u && m <= 4u) {
            gXdFillColorPreset = m - 1u;
            // 0.0.400: THE SWITCH MAY TURN ON ONLY THROUGH THE GATE - `ringmap` built and the arena's
            // placements at the ring region's current VA base. The root[511] clause is GONE: the keystone writes
            // root[511] AFTER translation, for the frame it commits, so requiring it here would refuse on every fresh
            // boot AND refuse the committing fill itself. Otherwise the switch stays OFF and the clause is counted by
            // name.
            const uint32_t gate = gfxsrc_fillcolor_gate(gfxsrc_fillcolor_bound_ctx());
            if (n48_sp_busy(&gSpill)) {   // build 0.0.522 (fix pass M3b): the spill tier holds the arena
                gXdFillColorOn = 0u; st = 5;
                HWLOG("fill-colour: `gfxneuter 31` ON REFUSED - the spill tier (switch 76) holds the arena (armed %u); nothing placed", gSpill.armed);
            } else if (gate != N48_FILL_GATE_OK) {
                gXdFillColorS.gateRefused[gate]++;
                gXdFillColorOn = 0u; st = 5;
            } else {
                const uint64_t va = gfxsrc_fillcolor_place();
                if (va) { gXdFillColorVa = va; gXdFillColorOn = 1u; changed = 1; }
                else { gXdFillColorOn = 0u; st = 5; }   /* placement refused: fail-closed, the switch stays OFF */
            }
        } else {
            st = 5;   /* an unknown M is refused and changes nothing */
        }
        {
            const uint32_t *w = gXdFillColorPresets[gXdFillColorPreset & 3u];
            // 0.0.399: TWO LINES, because one cannot carry the literal text and every counter under the
            // logger's 491-byte body cap. The first is the switch and its placement; the second is the counts, the two
            // surviving gate clauses and the root reading (G2). The widths at the widest numerics are asserted by the
            // host test.
            HWLOG("fillcolor: `gfxneuter 31 | M << 8` is %s%s; M1..M4 place a 16-byte float4 colour preset in the "
                  "relocation arena and retarget ws_B_ColorFill's PS_2/_3 pair to it; M 0xFF off; `31` reads. VA "
                  "%#llx, arena +%#x, preset %u, colour (%u %u %u %u), last %s.",
                  gXdFillColorOn ? "ON" : "OFF (default)",
                  (m == 0u) ? " (read only)" : (changed ? " - CHANGED BY THIS VERB" : " - REFUSED"),
                  (unsigned long long)gXdFillColorVa, gReloc.cursor,
                  gXdFillColorPreset + 1u, w[0] ? 1u : 0u, w[1] ? 1u : 0u, w[2] ? 1u : 0u, w[3] ? 1u : 0u,
                  n48_reloc_reason(gXdFillColorS.lastStatus));
            HWLOG("fillcolor counts: retargeted %llu, old %#llx new %#llx; refused %u, place refusals %u, segments "
                  "lost %u; gate refused ring %llu va-moved %llu; root live %llu.",
                  (unsigned long long)gXdFillColorS.retargeted,
                  (unsigned long long)gXdFillColorS.lastOld, (unsigned long long)gXdFillColorS.lastNew,
                  (uint32_t)gXdFillColorS.refusals, (uint32_t)gXdFillColorS.refused, (uint32_t)gXdFillColorS.segsLost,
                  (unsigned long long)gXdFillColorS.gateRefused[N48_FILL_GATE_NO_RING],
                  (unsigned long long)gXdFillColorS.gateRefused[N48_FILL_GATE_VA_MOVED],
                  (unsigned long long)gXdFillColorS.rootLive);
        }
    } else if ((arg & 0xffull) == 32ull) {
        // 0.0.402 ( "DESIGN FOR 0.0.401 (R2)",a items 1-5,b,-H7) — THE IDENTITY LUT.
        // `32 | M << 8`: M 1 turns the intent ON, M 0xFF turns it OFF, `32` alone reads this line and changes nothing.
        // OFF BY DEFAULT AND OFF AT BOOT; 17..31 were taken, so 32 is the next free selector (checked against this chain).
        //
        // WHAT IT CHANGES. ON, a COMMIT-ARMED, plane-shaped frame of the BOUND WindowServer context (H2) has its SLOT-4
        // RECORD read and decoded ONCE per arm scope (gfx_lutfill.h, H4), its whole extent resolved into a fixed table
        // under gXdLock (H3), and the kext starts ONE deferred kernel_thread_start thread that writes the identity ramp
        // `v_i = i/(N-1)` into the LUT surface from that table through navi48_vram_write_mm, with a read-back of every
        // batch and an HDP flush. The ramp is generated into a 64-dword batch buffer inside the batch loop (H1). Until
        // that write has read back clean, the COMMIT gate's appended `LUT-NOT-READY` rung refuses every PLANE-SHAPED
        // candidate (an ENCODER frame that samples the learned LUT VA); the fill is unaffected. The rung, the fields it
        // reads and its appended reason index are gfx_commit.h's, host-tested by tests/gfx_commit_test.cpp.
        //
        // THIS SWITCH WRITES NO REGISTER, NO PAGE TABLE AND NOTHING OF APPLE'S. The only memory it writes is the LUT
        // surface's own VRAM, page by page, from offsets the learn resolved and destination-checked: any miss leaves
        // `gLutReady` 0 and the rung keeps refusing. It writes nothing of the display pipe, and it never touches the
        // `gfxneuter 15` (forgiveness) or `gfxneuter 19` (running budget) switches.
        //
        // THE ORDER: throw it ON before `gfxneuter 4 | 1 << 8` arms the one-shot, so the plane frames this arm judges
        // are gated. A new arm starts ONE fresh attempt: the per-scope learn state (gLutHave, gLutAttempted, gLutTableN)
        // and the kick are cleared at the arm AND at a fresh ON (H5).
        const uint32_t m = (uint32_t)(arg >> 8);
        int changed = 0;
        if (m == 0u) {
            /* read only */
        } else if (m == 0xFFu) {
            gLutOn = 0u; changed = 1;
        } else if (m == 1u) {
            gLutOn = 1u; changed = 1;
            // 0.0.402: a fresh intent is a fresh arm scope: bump the scope and clear the per-scope learn state
            // (the record attempt, the table, the kick), so the thread starts AT MOST ONCE per scope and never from a
            // previous scope's table. This is the second and last place gLutScope is bumped (the other is the arm).
            gLutScope++;
            gLutHave = 0u; gLutAttempted = 0u; gLutKicked = 0u; gLutTableN = 0u;
        } else {
            st = 5;   /* an unknown M is refused and changes nothing */
        }
        lutfill_report_line(m == 0u ? "`gfxneuter 32` read it only, unchanged"
                                    : (changed ? "`gfxneuter 32` CHANGED it" : "`gfxneuter 32` REFUSED it, unchanged"));
    } else if ((arg & 0xffull) == 33ull) {
        // 0.0.404/0.0.405 (a items 1-7,b,) — THE FIRST-SHOT FILL-SET RESERVATION. `33 | M << 8`:
        // M 1 turns it ON with the instrument fill set {0x400800000, 0x404800000}, M 0xFF turns it OFF, `33` alone reads
        // this line and changes nothing. OFF BY DEFAULT AND OFF AT BOOT; 17..32 were taken, so 33 is the next free selector
        // (checked against this chain).
        //
        // WHAT IT CHANGES. ON, while a COMMIT arm is open, the first shots are RESERVED for the two fills the presenter
        // samples across the two boot shapes: a TRANSLATE-eligible frame may commit only if n48_fs_identify_fill says
        // it is a reservable fill — ONE segment, the in-force PS identity ws_B_ColorFill, and a CB0 that is a set member not
        // yet committed (0.0.405,: the sticky per-frame identity ALONE admitted a multi-segment frame carrying one
        // ColorFill draw) — until both members have committed or 200 judged frames have passed (expiry, counted). A non-fill
        // TRANSLATE-eligible frame is refused with the appended commit reason RESERVED-FOR-FILL; once both fills are
        // committed (or the window expires) the remaining shots follow today's rule (the plane frame). The reserved fills
        // bypass the policy divisor, because a sampled-away fill could never commit and the reservation would expire with no
        // shot spent — and only an IDENTIFIED member fill bypasses (0.0.405,).
        //
        // THIS SWITCH WRITES NO REGISTER, NO PAGE TABLE, NO IB AND NOTHING OF APPLE'S. The only state it changes is the
        // reservation's own counters (gfx_fillset.h) and the gate's appended rung (gfx_commit.h). It never touches the
        // `gfxneuter 15` (forgiveness) or `19` (running budget) switches.
        //
        // THE ORDER: throw it ON before `gfxneuter 4 | 1 << 8` arms the one-shot, so the reservation opens WITH the arm.
        // A new arm re-opens it with a fresh count and both members uncommitted; the disarm closes it. The switch is
        // deliberately NOT a second opener: throwing it after an arm does not re-open a window the arm's scope owns.
        const uint32_t m = (uint32_t)(arg >> 8);
        int changed = 0;
        if (m == 0u) {
            /* read only */
        } else if (m == 0xFFu) {
            gFs.on = 0u; n48_fs_clear(&gFs); changed = 1;
        } else if (m == 1u) {
            gFs.on = 1u; changed = 1;
        } else {
            st = 5;   /* an unknown M is refused and changes nothing */
        }
        fillset_report_line(m == 0u ? "`gfxneuter 33` read it only, unchanged"
                                    : (changed ? "`gfxneuter 33` CHANGED it" : "`gfxneuter 33` REFUSED it, unchanged"));
    } else if ((arg & 0xffull) == 34ull) {
        // 0.0.409 — THE PAIR PRE-RESOLVE. `34 | M << 8`: M 1 turns it ON, M 0xFF turns it OFF, `34` alone reads
        // this line and changes nothing. OFF BY DEFAULT AND OFF AT BOOT; 17..33 were taken, so 34 is the next free selector
        // (checked against this chain).
        //
        // WHAT IT CHANGES. ON, gfxsrc_policy hands the translator XLAT12_EXTRA_PAIR_PRE at every segment. xlat12_ib.c then
        // pre-scans the segment for its gfx10 SPI_SHADER_PGM_LO/HI_VS (0xb120/0xb124) and _PS (0xb020/0xb024) writes,
        // resolves each pair through the SAME ex.pgm_profile callback the pair note uses, and synthesises
        // SPI_SHADER_GS_OUT_CONFIG_PS plus the SPI_PS_INPUT_ENA/ADDR overrides from the program actually bound instead of
        // the base (m2tri) profile - the root cause of the quarter-red. It writes no register, no page table and
        // nothing of Apple's; the ONLY observable change is the VALUES of registers the policy already writes, and the
        // output dword count is unchanged. FAIL-CLOSED: an unresolved or refused pair keeps today's base values and is
        // counted in the report's `unresolved`.
        //
        // It never touches the `gfxneuter 15` (forgiveness) or `19` (running budget) switches.
        const uint32_t m = (uint32_t)(arg >> 8);
        int changed = 0;
        if (m == 0u) {
            /* read only */
        } else if (m == 0xFFu) {
            gXdPairPre = 0u; changed = 1;
        } else if (m == 1u) {
            gXdPairPre = 1u; changed = 1;
        } else {
            st = 5;   /* an unknown M is refused and changes nothing */
        }
        pairpre_report_line(m == 0u ? "`gfxneuter 34` read it only, unchanged"
                                    : (changed ? "`gfxneuter 34` CHANGED it" : "`gfxneuter 34` REFUSED it, unchanged"));
    } else if ((arg & 0xffull) == 35ull) {
        // 0.0.420 (an internal design note P1) — THE SECOND WINDOW: HOLD A SHOT FOR THE PLANE. `35 | M << 8`:
        // M 1 turns it ON, M 0xFF turns it OFF, `35` alone reads this line and changes nothing. OFF BY DEFAULT AND OFF AT
        // BOOT; 17..34 were taken, so 35 is the next free selector (checked against this chain).
        //
        // WHAT IT CHANGES. ON, and ONLY once the fill-set window has closed ('s retirement, both members committed,
        // or expiry), the FIRST TRANSLATE-eligible frame that is PLANE-SHAPED (in-force PS identity `ws_D_GPUPass`) may
        // commit, and every eligible frame that is NOT plane-shaped is refused with the appended commit reason
        // RESERVED-FOR-PLANE until one plane frame commits or 60 judged frames pass. It is the residue left: arm29
        // and arm31 spent the shots on a "second pair" of non-plane frames and no plane frame ever
        // committed. Refuse-only: a boot with no eligible plane frame loses 60 frames and then follows today's rule.
        //
        // THIS SWITCH WRITES NO REGISTER, NO PAGE TABLE, NO IB AND NOTHING OF APPLE'S. The only state it changes is the
        // second window's own counters (gfx_fillset.h) and the gate's appended rung (gfx_commit.h). It is ORTHOGONAL to
        // switch 33: with 33 off the fill window is closed from the arm, so the second window opens at once and reserves
        // the first shot for the plane. It never touches the `gfxneuter 15` (forgiveness) or `19` (running budget)
        // switches, and a plane frame refused by an earlier rung is never counted under this one.
        //
        // THE ORDER: throw it ON before `gfxneuter 4 | 1 << 8` arms the one-shot, so the second window opens WITH the arm.
        // A new arm starts a fresh 60-frame count and a fresh commit/expiry; the disarm closes it.
        const uint32_t m = (uint32_t)(arg >> 8);
        int changed = 0;
        // F2(a) (0.0.461 review) — REFUSED OFF WHILE A CONTINUOUS ARM STANDS, the same rule as switches 22/16:
        // a continuous arm's OWN arm-time checklist now requires 35 ON (F2's own arm refusal, below), and T's
        // origin (gXdBuild.plane) depends on `gFs.plane_on` staying on for the arm's whole duration - turning it
        // off mid-arm would silently make T never start again for the rest of the arm.
        const bool contStanding35 = gXdShot.cont && gXdShot.state == N48_CM_SHOT_ARMED;
        if (m == 0xFFu && contStanding35) {
            st = 5;
        } else if (m == 0u) {
            /* read only */
        } else if (m == 0xFFu) {
            gFs.plane_on = 0u; changed = 1;
        } else if (m == 1u) {
            gFs.plane_on = 1u; changed = 1;
        } else {
            st = 5;   /* an unknown M is refused and changes nothing */
        }
        fillset_report_line(m == 0u ? "`gfxneuter 35` read it only, unchanged"
                                    : (m == 0xFFu && contStanding35) ? "`gfxneuter 35` OFF REFUSED - a continuous arm stands"
                                    : (changed ? "`gfxneuter 35` CHANGED it" : "`gfxneuter 35` REFUSED it, unchanged"));
    } else if ((arg & 0xffull) == 36ull) {
        // 0.0.426 (an internal design note binding B0) — THE MULTI-IB COMMIT. `36 | M << 8`: M 1 turns it ON, M 0xFF turns
        // it OFF, `36` alone reads this line and changes nothing. OFF BY DEFAULT AND OFF AT BOOT; 1..35 were taken, so 36 is
        // the next free selector (re-checked against this chain at HEAD).
        //
        // WHAT IT CHANGES. ON, a judged frame's IBs are read into ONE buffer at off_k = sum(len_j, j < k) and each IB is
        // segmented and translated on its own (B1/B2); a segment crossing an IB boundary is refused (B5); the gate proves
        // pages/write/read-back/compare on EVERY IB (B5/B6); the frame's identity spans every IB (B7); the ring exemption
        // spares all IBs or none (B8); and the end-of-pipe fence is offered only in the FINAL segment of the LAST IB (B3).
        // OFF, every one of those paths is 0.0.425's, byte for byte.
        //
        // THIS SWITCH WRITES NO REGISTER, NO PAGE TABLE AND NOTHING OF APPLE'S. It changes which bytes the existing rewrite
        // covers and which IB the existing fence token names; it never appends a packet and never widens a gate rung. It
        // never touches the `gfxneuter 15` (forgiveness) or `19` (running budget) switches.
        const uint32_t m = (uint32_t)(arg >> 8);
        int changed = 0;
        if (m == 0u) {
            /* read only */
        } else if (m == 0xFFu) {
            gXdMib = 0u; changed = 1;
        } else if (m == 1u) {
            gXdMib = 1u; changed = 1;
        } else {
            st = 5;   /* an unknown M is refused and changes nothing */
        }
        mib_report_line(m == 0u ? "`gfxneuter 36` read it only, unchanged"
                                : (changed ? "`gfxneuter 36` CHANGED it" : "`gfxneuter 36` REFUSED it, unchanged"));
    } else if ((arg & 0xffull) == 37ull) {
        // 0.0.433 (an internal design note) — MM-WINDOW PRIORITY FOR THE POLICY PASS. `37 | M << 8`:
        // M 1 turns it ON, M 0xFF turns it OFF, `37` alone reads this line and changes nothing. OFF BY DEFAULT AND OFF
        // AT BOOT; 1..36 were taken (re-checked against this chain at HEAD), so 37 is the next free selector.
        //
        // WHAT IT CHANGES. ON, while gfxsrc_policy's RAII scope (Navi48MmPrioScope, opened as that function's FIRST
        // statement) is open, a caller of navi48_vram_read_mm/navi48_vram_write_mm that is NOT the thread running that
        // scope spins with IODelay before IOLockLock, bounded at 4 ms (bound hits counted), so the policy pass's own
        // MM-window use is not queued behind our own residency copier's lock/unlock churn (Navi48AccelPeer.cpp:1297-
        // 1312, decide36b's suspected contender for the 11.7 ms/run measured in ). OFF, every caller goes
        // straight to IOLockLock, 0.0.432 byte for byte.
        //
        // THIS SWITCH WRITES NO REGISTER, NO PAGE TABLE AND NOTHING OF APPLE'S; it only changes which thread gets the
        // MM window's mutex first. The reader itself (gfxc_read, gfxc_page, gfxsrc_desc_read, n48_dp_read,
        // gfxsrc_pgm_profile, xlat12) is byte-identical either way (tests/gfx_mmprio_test.cpp T6 hashes all six bodies
        // against 0.0.431's). The owner's own lock wait is timed UNCONDITIONALLY, switch or no switch: the `mmprio:`
        // line beside the MIB-0 policy phases prints on every read of this report either way.
        const uint32_t m = (uint32_t)(arg >> 8);
        int changed = 0;
        uint32_t nowOn;
        // SMALLER (0.0.461 review) — ANY CHANGE REFUSED WHILE A CONTINUOUS ARM STANDS: switch 37 is not part of
        // the arm's own checklist, but its whole point is retiming who wins the MM-window mutex during the
        // policy pass - changing that mid-arm is exactly the kind of instrument change a continuous run's own
        // measurements must not see happen under them, the same reasoning 22/16/35/15/19 already codify.
        const bool contStanding37 = gXdShot.cont && gXdShot.state == N48_CM_SHOT_ARMED;
        if (m == 0u) {
            nowOn = navi48_mm_prio_switch(0u);   /* read only */
        } else if (contStanding37) {
            nowOn = navi48_mm_prio_switch(0u);
            st = 6;
        } else if (m == 0xFFu || m == 1u) {
            nowOn = navi48_mm_prio_switch(m);
            changed = 1;
        } else {
            nowOn = navi48_mm_prio_switch(0u);   /* an unknown M is refused and changes nothing */
            st = 6;
        }
        HWLOG(N48_MMPRIO_SWITCH_FMT, nowOn ? "ON" : "OFF (default)",
              m == 0u ? " (read only, unchanged)"
                      : contStanding37 ? " *** REFUSED: a continuous arm stands ***"
                      : (changed ? " - CHANGED BY THIS VERB" : " - REFUSED (unknown M), unchanged"));
    } else if ((arg & 0xffull) == 38ull) {
        // 0.0.436 (an internal design note Part 1, design "2. M") — PROGRAM-IDENTITY COST.
        // `38 | M << 8`: M 1 = T (head-first read); M 2 = T+M (head-first read, memoised per pass, keyed by
        // (stage,VA) - NOW BUILT); M 3 = SHADOW (run T and HEAD's full read side by side, use HEAD's answer, count
        // disagreements); M 4 = SHADOW-M (run T+M's own path and HEAD's full read side by side, use HEAD's answer,
        // count disagreements separately); M 0xFF = OFF, the default and the boot value; bare `38` reads and
        // changes nothing. 1..37 were taken (re-checked against this chain at HEAD, same census switch 37's own
        // comment used), so 38 is the next free selector. WRITES NO REGISTER, NO PAGE TABLE AND NOTHING OF APPLE'S:
        // the identity read this switch retimes was already read-only, and OFF is 0.0.433's gfxsrc_pgm_profile byte
        // for byte apart from the always-on counters (`pgmid:`, printed on every read of this report whatever M is).
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t mode = gXdPgmIdMode;
        const char *why = " (read only, unchanged)";
        // SMALLER (0.0.461 review) — ANY CHANGE REFUSED WHILE A CONTINUOUS ARM STANDS, the same reasoning as
        // switch 37's: this retimes/reshapes the program-identity read mid-arm, which a continuous run's own
        // measurements must not see change under them.
        const bool contStanding38 = gXdShot.cont && gXdShot.state == N48_CM_SHOT_ARMED;
        if (m == 0u) {
            // read only
        } else if (contStanding38) {
            st = 7;
            why = " *** REFUSED: a continuous arm stands ***";
        } else if (m == N48_PGMID_MODE_T || m == N48_PGMID_MODE_TM || m == N48_PGMID_MODE_SHADOW ||
                   m == N48_PGMID_MODE_SHADOW_M || m == N48_PGMID_MODE_OFF) {
            mode = m; gXdPgmIdMode = m;
            why = " - CHANGED BY THIS VERB";
        } else {
            st = 7;
            why = " - REFUSED (unknown M), unchanged";
        }
        const char *modeStr = gfxsrc_pgmid_mode_str(mode);
        HWLOG("pgmid-sw: program-identity read for gfxsrc_pgm_profile is %s%s. T reads the 4-dword head then only "
              "the largest same-head identity row's own length; T+M adds a per-pass memo keyed by (stage,VA); "
              "SHADOW runs T (SHADOW-M runs T+M) alongside HEAD's full read and uses HEAD's answer, counting "
              "disagreements; OFF is 0.0.433's single kXdIdDwords read, byte for byte.",
              modeStr, why);
    } else if ((arg & 0xffull) == 39ull) {
        // 0.0.435 (an internal design note Part 2) — THE COPY-GUARD POSITIVE CONTROL. `39 | 1 << 8`
        // opens ONE phantom scope over the whole of measured VRAM, holds it 2 s writing nothing, then closes it
        // (navi48_cg_phantom_scope, Navi48Bringup.cpp) - "confirm free by census": every reader check whose recorded
        // pages fall inside VRAM must refuse IN_FLIGHT for the whole 2 s and return to baseline the instant it closes,
        // with NO cooperating writer needed at all. Bare `39` and any other M is refused and changes nothing; 1..38
        // were taken (re-checked against this chain at HEAD), so 39 is the next free selector. BLOCKS for 2 s - this
        // is a verb call, never a per-frame path, and it writes no register, no page table and nothing of Apple's.
        const uint32_t m = (uint32_t)(arg >> 8);
        if (m == 1u) {
            navi48_cg_phantom_scope();
            HWLOG("cguard-sw: phantom scope over the whole of VRAM held for 2 s and released. Every `cguard:` line "
                  "read during that window should show IN_FLIGHT refusals rising; the line below is read AFTER the "
                  "close, so it is already back at baseline.");
        } else {
            st = 8;
            HWLOG("cguard-sw: phantom-scope control REFUSED (m=%u, only 1 is accepted) - nothing opened, nothing changed.", m);
        }
    } else if ((arg & 0xffull) == 40ull) {
        // D4' (an internal design note, an internal design note Q5) — THE PER-DRAW READ-SET. `40 | M << 8`: M 1
        // ON (= 296), M 0xFF OFF (= 65320), bare `40` reads and changes nothing. OFF BY DEFAULT AND OFF AT BOOT;
        // 1..39 were taken (re-checked against this chain at HEAD: the D4-PRIME.md census of 1, 2, 5, 6 and masked
        // 3, 4, 7..39 matches this file exactly), so 40 is the next free selector.
        //
        // ON IS REFUSED UNLESS `gXpOn` (28) AND `gR5On` (30) ARE ALREADY ON: D4' only WIDENS the consumer switch 28
        // already gates and is judged by the SAME physical R3 switch 30 already selects (n48_cp_eval_hz_d4 asks the
        // SAME hazard set n48_cp_eval_hz does) - turning it on over 0.0.394's VA-keyed rule, or with no consumer
        // machinery running at all, would build a D4' union nothing ever reads.
        //
        // WHAT IT CHANGES. ON, gfxsrc_policy accumulates a SECOND, SEPARATE consumer per frame (gXpAccD4) for every
        // segment whose table-ABI step did NOT enumerate it (ColorFill, Tex_PS's inline image, the STRICT-OK-NONE
        // rows, Family A's G/I/V/L - src/xlat12/xlat12_readset.h's own rows), built from xlat12_draw_stats' rs_*
        // fields (accumulated over EVERY draw of the segment - the fix for 0.0.438's Finding-4 interim refusal for
        // these shapes) and merged, DEDUPED BY PAGE, with caps 16/64 (gfx_cp_build.h's n48_cp_merge_dedup). At the
        // gate, gfxsrc_cprov_eval tries this UNION ONLY when the table-ABI consumer never enumerated the frame at
        // all - a frame the table path DOES enumerate is judged exactly as 0.0.438 judged it. OFF, gD4On is 0:
        // XLAT12_EXTRA_READSET is never set (the translator's output and every existing counter are byte-identical),
        // gXpInFrameD4 is never stamped, and gfxsrc_cprov_eval's D4' branch is unreachable - the SAME two-way choice
        // 0.0.438 had.
        //
        // THIS SWITCH WRITES NO REGISTER, NO PAGE TABLE AND NOTHING OF APPLE'S.
        //
        // THE ORDER: throw 28 and 30 first, then this, BEFORE `gfxneuter 4 | 1 << 8` arms the one-shot and before
        // `wskill`. A frame judged in between is judged with the rule off, and the `d4:` line says how many asks the
        // rule actually saw.
        const uint32_t m = (uint32_t)(arg >> 8);
        int changed = 0;
        const char *why = " (read only, unchanged)";
        if (m == 0u) {
            /* read only */
        } else if (m == 1u) {
            if (!gXpOn || !gR5On) { st = 9; why = " - REFUSED: switch 28 and switch 30 must be ON first, unchanged"; }
            else { gD4On = 1u; changed = 1; why = " - CHANGED BY THIS VERB"; }
        } else if (m == 0xFFu) {
            gD4On = 0u; changed = 1; why = " - CHANGED BY THIS VERB";
        } else {
            st = 9; why = " - REFUSED (unknown M), unchanged";   /* an unknown M is refused and changes nothing */
        }
        (void)changed;
        d4_report_line(why);
    } else if ((arg & 0xffull) == 41ull) {
        // C5 part 2 (an internal design note Q2, build 0.0.460) — THE CONTINUOUS ARM'S PARAMETERS.
        // `41 | N << 8 | T10ms << 18`: N in bits [8:17] (1..1022, the frame budget; raised it from 600, 0x3FF clears), T in bits [18:27] (1..500,
        // 10-ms units, the deadline from the first plane commit). Bare `41` (both fields 0) reads. `N == 0x3FF`
        // (1023, past every legal N and the field's own maximum) is the explicit OFF sentinel — the same shape
        // switch 19's `N = 255` sentinel uses, scaled to this field's 10 bits — and clears the request regardless
        // of T. SETTING REQUIRES BOTH FIELDS TOGETHER: a lone N or a lone T (the other left 0) is refused, because
        // a continuous arm needs both to mean anything and a partial write must never silently arm with the OTHER
        // field's stale (or zero) value. THIS VERB DOES NOT ARM ANYTHING ITSELF — it only sets `gXdContN`/
        // `gXdContT`/`gXdContTUnit100`/`gXdContTUs`, "frozen into the shot at the arm (`4 | 1 << 8`), like switch 20" (the design's own
        // words): `gfxneuter 4`'s own arm-refusal checklist (switches 22/16/15/19, the frame-cap margin) runs
        // there, not here, and this switch changes nothing about how any frame is judged until that arm runs.
        // build 0.0.473 item 1 — BIT 28 SELECTS T's UNIT: clear, T is 10-ms units (1..500) exactly as 0.0.472;
        // set, T is 100-ms units (1..600 = 0.1..60.0 s, for 10b: a window the user can watch). The whole argument is
        // decoded by gfx_commit.h's pure n48_cm_sw41_decode (the host test drives the same function); both units are
        // checked against the ONE cap N48_CM_CONT_T_MAX_US (60 s), and an out-of-range N or T is still a REFUSAL with
        // nothing changed. What is stored is T's field, its unit and its microseconds, all three together.
        const n48_cm_sw41 d41 = n48_cm_sw41_decode(arg);
        uint32_t refused = 0u, changed = 0u;
        if (d41.action == N48_CM_SW41_CLEAR) {
            gXdContN = 0u; gXdContT = 0u; gXdContTUnit100 = 0u; gXdContTUs = 0ull; changed = 1u;
            gXdContExt = 0u;   // build 0.0.543 item D: switch 41 owns the request again
        } else if (d41.action == N48_CM_SW41_REFUSED) {
            refused = 1u; st = 5;
        } else if (d41.action == N48_CM_SW41_SET) {
            gXdContN = d41.n; gXdContT = d41.t; gXdContTUnit100 = d41.unit_100ms; gXdContTUs = d41.t_us; changed = 1u;
            gXdContExt = 0u;   // build 0.0.543 item D: switch 41 owns the request again
        }
        const uint64_t tUs41 = gXdContTUs;
        HWLOG(N48_CM_SW41_FMT, gXdContN, gXdContT, gXdContTUnit100 ? "100" : "10",
              (unsigned long long)(tUs41 / 1000000ull), (unsigned long long)((tUs41 / 1000ull) % 1000ull),
              (unsigned long long)tUs41,
              refused ? " *** REFUSED: N or T is out of range (0, or past its ceiling), UNCHANGED ***"
                      : (changed ? " - CHANGED BY THIS VERB" : " (read only, unchanged)"),
              gXdContN ? "" : " - a continuous arm is NOT requested",
              N48_CM_CONT_N_MAX, N48_CM_CONT_T_MAX, (unsigned long long)(N48_CM_CONT_T_MAX_US / 100000ull),
              N48_CM_CONT_T_UNIT_BIT);
    } else if ((arg & 0xffull) == 42ull) {
        // R1 (an internal design note Q2) — THE MEMORY-DESTINATION RUNG. `42 | M << 8`: M 1 ENFORCE
        // (= 298), M 3 SHADOW (= 810, count only, never refuses), M 0xFF OFF (= 65322, the default and boot value),
        // bare `42` reads and changes nothing. 40 is D4-PRIME.md's (0.0.439); 41 is RESERVED for C5 - not taken.
        // 1..40 were taken (re-checked against this chain at HEAD), so 41/42 are free and this build takes 42 only.
        //
        // WHAT IT CHANGES. ENFORCE/SHADOW, gfxsrc_policy scans the FINAL CANDIDATE (gXdNew) at its tail for every
        // live memory-destination packet (WRITE_DATA, RELEASE_MEM, WAIT_REG_MEM on memory) and judges it: KIND
        // (COPY_DATA/EVENT_WRITE_EOP/a long EVENT_WRITE refuse outright), ORIGIN (byte-identical to Apple's input,
        // or our own fence828 re-point), OWN-REGION and OWN-IB (by VA alone, root[511] never walked), WAIT's own
        // self-satisfied rule, UNRESOLVED (a real gfxc_page walk), NOT-WRITABLE (COUNTED ONLY - see gfx_memdst.h's
        // own comment on kMdNotWritableConfirmed, item D), COUNT (against the translator's own r4 sums). ENFORCE
        // folds the answer into `live` and into the gate's own redundant N48_CM_MEMDST rung, and discharges R4's
        // wait/write refusal on a clean verdict; SHADOW counts what ENFORCE would have refused and touches nothing
        // that gates. OFF, gMdMode is 0: the scan never runs and gXdBuild.md_ok/gate/R4 are all exactly 0.0.439's.
        //
        // THE ARM-VERB REFUSAL: BUILT IN 0.0.490 (see the switch declaration's own comment and the two guards below).
        //
        // THIS SWITCH WRITES NO REGISTER, NO PAGE TABLE AND NOTHING OF APPLE'S.
        const uint32_t m = (uint32_t)(arg >> 8);
        const char *why = " (read only, unchanged)";
        // build 0.0.490 item 2 - REFUSED WHILE A CONTINUOUS ARM STANDS: the same pure n48_cm_cont_switch_refused as
        // 43-60 (gfx_commit.h); a bare `42` read is never refused.
        const bool contRefused42 = n48_cm_cont_switch_refused(42u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        // build 0.0.490 item 1 - and ENFORCE is refused while a ONE-SHOT arm stands with 13 ON: the arm verb's own
        // refusal (n48_cm_arm_enforce_hl_refused) must not be walked around by arming under SHADOW and sending 298 after.
        const bool ehRefused42 = m == 1u && !gXdShot.cont && gXdShot.state == N48_CM_SHOT_ARMED &&
                                 n48_cm_arm_enforce_hl_refused(0u, 1u, gXdHeadless ? 1u : 0u) != 0u;
        if (contRefused42) { st = 5; why = " *** REFUSED: a continuous arm stands ***"; }
        else if (ehRefused42) { st = 5; why = " *** REFUSED: a one-shot arm stands with 13 ON (0.0.490) ***"; }
        else if (m == 1u) { gMdMode = N48_MD_MODE_ENFORCE; why = " - CHANGED BY THIS VERB"; }
        else if (m == 3u) { gMdMode = N48_MD_MODE_SHADOW; why = " - CHANGED BY THIS VERB"; }
        else if (m == 0xFFu) { gMdMode = N48_MD_MODE_OFF; why = " - CHANGED BY THIS VERB"; }
        else if (m != 0u) { st = 10; why = " - REFUSED (unknown M), unchanged"; }
        // R9: both lines below are kept under the logger's 512-byte cap
        // (src/navi48-bringup/src/apple/gfx_ringidle.h:296 - a line past that truncates SILENTLY) against a
        // DOCUMENTED, BOUNDED "worst case" (every counter formatted at 10 digits, ~1e10) rather than uint64_t's own
        // 20-digit range: with 18-24 raw %llu fields on a line, 20-digit-each already exceeds 512 B on arithmetic
        // alone (24*20 = 480, before one byte of label or the "AppleHardwareHook: " prefix), so a literal
        // uint64_max worst case cannot be satisfied by a report with this many fields - tests/gfx_memdst_test.cpp's
        // R9 check measures against this SAME 10-digit bound and says so. These are per-BOOT counters advancing at
        // most once per judged frame (sub-7ms/frame even at MIB-COMMIT's own measured worst pace,); 1e10
        // frames is centuries of continuous uptime, never reachable in practice.
        HWLOG("memdst42: R1(gfxneuter42)=%s%s asks %llu judged %llu walked %llu fenced %llu notW %llu shBad %llu "
              "us %llu last %s d%#llx tally: clean %llu walk %llu over %llu KIND %llu ORIGIN %llu OWNR %llu "
              "OWNIB %llu WAITU %llu UNRES %llu NOTW %llu CNT %llu SEGR %llu.",
              gMdMode == N48_MD_MODE_ENFORCE ? "ENFORCE" : (gMdMode == N48_MD_MODE_SHADOW ? "SHADOW" : "OFF"),
              why, (unsigned long long)gMemDst.asks, (unsigned long long)gMemDst.judged,
              (unsigned long long)gMemDst.pagesWalked, (unsigned long long)gMemDst.fencesExempted,
              (unsigned long long)gMemDst.notWritable,
              (unsigned long long)gMemDst.shadowBad, (unsigned long long)gMemDst.evalUs,
              n48_md_reason_name(gMemDst.lastClause), (unsigned long long)gMemDst.lastDetail,
              (unsigned long long)gMemDst.clause[N48_MD_OK], (unsigned long long)gMemDst.clause[N48_MD_WALK],
              (unsigned long long)gMemDst.clause[N48_MD_OVER], (unsigned long long)gMemDst.clause[N48_MD_KIND],
              (unsigned long long)gMemDst.clause[N48_MD_ORIGIN], (unsigned long long)gMemDst.clause[N48_MD_OWN_REGION],
              (unsigned long long)gMemDst.clause[N48_MD_OWN_IB], (unsigned long long)gMemDst.clause[N48_MD_WAIT_UNSATISFIED],
              (unsigned long long)gMemDst.clause[N48_MD_UNRESOLVED], (unsigned long long)gMemDst.clause[N48_MD_NOT_WRITABLE],
              (unsigned long long)gMemDst.clause[N48_MD_COUNT],
              (unsigned long long)gMemDst.clause[N48_MD_SEG_REFUSED]);   // build 0.0.492
        // R9: PER-CLASS COUNTERS, a SEPARATE line (`memdst42c:`) so `memdst42:` above has its own full budget.
        // Printed only on this verb, exactly like the line above. Order: scanned/pkts/waits/writes/clean/refuse.
        HWLOG("memdst42c: class(scanned/pkts/waits/writes/clean/refuse) prod %llu/%llu/%llu/%llu/%llu/%llu "
              "comp %llu/%llu/%llu/%llu/%llu/%llu single-IB %llu/%llu/%llu/%llu/%llu/%llu "
              "other %llu/%llu/%llu/%llu/%llu/%llu.",
              (unsigned long long)gMemDstClass[N48_MD_CLASS_PRODUCER].scanned, (unsigned long long)gMemDstClass[N48_MD_CLASS_PRODUCER].packets,
              (unsigned long long)gMemDstClass[N48_MD_CLASS_PRODUCER].waits, (unsigned long long)gMemDstClass[N48_MD_CLASS_PRODUCER].writes,
              (unsigned long long)gMemDstClass[N48_MD_CLASS_PRODUCER].clean, (unsigned long long)gMemDstClass[N48_MD_CLASS_PRODUCER].refuse,
              (unsigned long long)gMemDstClass[N48_MD_CLASS_COMPOSITE].scanned, (unsigned long long)gMemDstClass[N48_MD_CLASS_COMPOSITE].packets,
              (unsigned long long)gMemDstClass[N48_MD_CLASS_COMPOSITE].waits, (unsigned long long)gMemDstClass[N48_MD_CLASS_COMPOSITE].writes,
              (unsigned long long)gMemDstClass[N48_MD_CLASS_COMPOSITE].clean, (unsigned long long)gMemDstClass[N48_MD_CLASS_COMPOSITE].refuse,
              (unsigned long long)gMemDstClass[N48_MD_CLASS_SINGLE_IB].scanned, (unsigned long long)gMemDstClass[N48_MD_CLASS_SINGLE_IB].packets,
              (unsigned long long)gMemDstClass[N48_MD_CLASS_SINGLE_IB].waits, (unsigned long long)gMemDstClass[N48_MD_CLASS_SINGLE_IB].writes,
              (unsigned long long)gMemDstClass[N48_MD_CLASS_SINGLE_IB].clean, (unsigned long long)gMemDstClass[N48_MD_CLASS_SINGLE_IB].refuse,
              (unsigned long long)gMemDstClass[N48_MD_CLASS_OTHER].scanned, (unsigned long long)gMemDstClass[N48_MD_CLASS_OTHER].packets,
              (unsigned long long)gMemDstClass[N48_MD_CLASS_OTHER].waits, (unsigned long long)gMemDstClass[N48_MD_CLASS_OTHER].writes,
              (unsigned long long)gMemDstClass[N48_MD_CLASS_OTHER].clean, (unsigned long long)gMemDstClass[N48_MD_CLASS_OTHER].refuse);
    } else if ((arg & 0xffull) == 43ull) {
        // D4-PRIME-FIXES.md item 3(b)/item 4; GENERALISED build 0.0.445 from P
        // ALONE to a small, named list of GATED TABLE ROWS. `43 | M << 8`: M 1 ON (= 299), M 0xFF OFF (= 65323, the
        // default and boot value), bare `43` reads and changes nothing. Re-censused against this chain at HEAD:
        // 1..40 and 42 taken, 41 RESERVED for C5 (not taken), so this build takes 43 only - the next free selector
        // after 42.
        //
        // WHAT IT CHANGES. ON, `gfxsrc_pgm_profile` (src/navi48-bringup/src/apple/AppleHardwareHook.cpp) stops
        // clearing a resolved fragment program's `ps_table_abi1` when it names one of xlat12_ib.c's GATED
        // kDTableAbi rows (xlat12_table_abi_is_gated: today ws_P_TimgXh_Ialp, ws_U_TvcmXh_Isrc,
        // ws_Y_TkfhBvcmXh_Isrc) - so a draw whose in-force fragment program is one of these now runs the SAME
        // class-19 table step (XLAT12_EXTRA_TABLE_DESC, the descriptor port) GPUPass and UberCompositeFragment
        // already get: its T#/S# are gathered, translated and placed, and its user data redirected. OFF, the clear
        // stays in place and every gated program is UNTRANSLATED exactly as it was before its own kDTableAbi row
        // existed - P's OWN behaviour is byte-identical to before this build (its index, 3, was already first in
        // the gated list).
        //
        // A HARDWARE-OUTPUT CHANGE (these draws become translated where today they are not), so it is its OWN
        // switch: INDEPENDENT of D4' (switch 40) in both directions - throwing 40 never turns this on, and throwing
        // this never turns D4' on. It writes no register, no page table and nothing of Apple's; it only changes
        // what a translated IB CONTAINS for these draws, exactly as the descriptor port already does for the other
        // two (always-on) table-ABI programs.
        const uint32_t m = (uint32_t)(arg >> 8);
        const char *why = " (read only, unchanged)";
        // build 0.0.463 item 2 — REFUSED WHILE A CONTINUOUS ARM STANDS: n48_cm_cont_switch_refused (gfx_commit.h)
        // is the ONE pure function switches 43, 44, 45, 46, 47, 48, 49, 50, 52 and 53 all call, the same
        // cont/ARMED predicate switches 22/16/19/35/37/38 already codify inline, factored out for this build task's
        // own ten-switch list. A bare read (M 0) is never refused.
        const bool contRefused43 = n48_cm_cont_switch_refused(43u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        if (contRefused43) { st = 5; why = " *** REFUSED: a continuous arm stands ***"; }
        else if (m == 1u) { gP43On = 1u; why = " - CHANGED BY THIS VERB"; }
        else if (m == 0xFFu) { gP43On = 0u; why = " - CHANGED BY THIS VERB"; }
        else if (m != 0u) { st = 11; why = " - REFUSED (unknown M), unchanged"; }
        HWLOG("p43: P's table row (`gfxneuter 43`) is %s%s. asks %llu gated %llu admitted %llu.",
              gP43On ? "ON" : "OFF (default)", why,
              (unsigned long long)gP43.asks, (unsigned long long)gP43.gated, (unsigned long long)gP43.admitted);
    } else if ((arg & 0xffull) == 44ull) {
        // build 0.0.448 item 1 (an internal design note Q1, "B2/B3 WITHIN ONE TRANSLATION, no
        // cross-segment carry"). `44 | M << 8`: M 1 ON, M 0xFF OFF (the default and the boot value), bare `44`
        // reads and changes nothing. Re-censused against this chain at HEAD: 1..40, 42 and 43 taken, 41 RESERVED
        // for C5 (not taken), so this build takes 44 - the next free selector after 43.
        //
        // WHAT IT CHANGES. ON, gfxsrc_policy sets XLAT12_EXTRA_UD_REEMIT on every segment that also gets
        // XLAT12_EXTRA_TABLE_DESC: at a table-bound draw whose table pointer, texture index or sampler slot was
        // written by an EARLIER region of the SAME translation (today's XLAT12_TDESC_SLOT_SHARED refusal),
        // xlat12_ib.c re-emits a SET_SH_REG carrying Apple's OWN recorded value for that slot, inside the
        // CURRENT region, before the redirect - so the draw translates instead of refusing. It does NOT cross a
        // segment or an IB: DPair (and the carry it now also holds) is zeroed once per translation, exactly as
        // it always was. OFF, the flag is never set and xlat12_ib.c's re-emission step is never reached: the
        // translator's output is 0.0.447's, byte for byte.
        //
        // THIS SWITCH WRITES NO REGISTER, NO PAGE TABLE AND NOTHING OF APPLE'S. It ADMITS draws that refuse
        // today (a hardware-output change for those draws only), so it is its OWN switch: INDEPENDENT of D4'
        // (switch 40) and of switch 43 in every direction.
        const uint32_t m = (uint32_t)(arg >> 8);
        const char *why = " (read only, unchanged)";
        // build 0.0.463 item 2 — see switch 43's own comment: the same pure n48_cm_cont_switch_refused.
        const bool contRefused44 = n48_cm_cont_switch_refused(44u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        if (contRefused44) { st = 5; why = " *** REFUSED: a continuous arm stands ***"; }
        else if (m == 1u) { gXdUdReemitOn = 1u; why = " - CHANGED BY THIS VERB"; }
        else if (m == 0xFFu) { gXdUdReemitOn = 0u; why = " - CHANGED BY THIS VERB"; }
        else if (m != 0u) { st = 11; why = " - REFUSED (unknown M), unchanged"; }
        HWLOG("p44: SLOT_SHARED re-emission, caller-owned carry (0.0.449 F1) (`gfxneuter 44`) is %s%s. segs-on %llu, "
              "dwords re-emitted %llu.",
              gXdUdReemitOn ? "ON" : "OFF (default)", why, (unsigned long long)gXdUdReemitS.segsOn,
              (unsigned long long)gXdUdReemitS.reemitN);
    } else if ((arg & 0xffull) == 45ull) {
        // build 0.0.448 item 3 (an internal design note Q4 step 2). `45 | M << 8`: M 1 ON, M 0xFF
        // OFF (the default and the boot value), bare `45` reads and changes nothing. Re-censused against this
        // chain at HEAD: 1..40 and 42..44 taken, 41 RESERVED for C5 (not taken), so this build takes 45 - the
        // next free selector after 44.
        //
        // WHAT IT CHANGES. ON, gfxsrc_policy feeds a SECOND, per-pass-only n48_dl instance (gXdFrameLocal) right
        // after each segment's OWN successful translate, from that segment's OUTPUT alone (never waiting for the
        // frame's commit gate, unlike gXdLed's feed) - and gfxsrc_desc_tiled_ok now asks it, AFTER gXdLed and
        // resprov, so a tiled T# a LATER segment of THIS SAME frame samples can be vouched for by an EARLIER
        // segment's own committed-this-translation CB0 write, at the same VA and the same gfx12 mode. It never
        // crosses a frame or a pass: gfxsrc_policy clears it, unconditionally, before every pass's segment loop.
        // OFF, gXdFrameLocal is never fed and the ask is a single always-false volatile check - the translator's
        // output is 0.0.447's, byte for byte.
        //
        // THIS SWITCH WRITES NO REGISTER, NO PAGE TABLE AND NOTHING OF APPLE'S. It ADMITS a tiled table draw that
        // refuses PROVENANCE today (a hardware-output change for that draw only), so it is its OWN switch,
        // INDEPENDENT of switch 43, switch 44 and D4' in every direction.
        const uint32_t m = (uint32_t)(arg >> 8);
        const char *why = " (read only, unchanged)";
        // build 0.0.463 item 2 — see switch 43's own comment: the same pure n48_cm_cont_switch_refused.
        const bool contRefused45 = n48_cm_cont_switch_refused(45u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        if (contRefused45) { st = 5; why = " *** REFUSED: a continuous arm stands ***"; }
        else if (m == 1u) { gXdFrameLocalOn = 1u; why = " - CHANGED BY THIS VERB"; }
        else if (m == 0xFFu) { gXdFrameLocalOn = 0u; why = " - CHANGED BY THIS VERB"; }
        else if (m != 0u) { st = 11; why = " - REFUSED (unknown M), unchanged"; }
        HWLOG("p45: frame-local provenance (`gfxneuter 45`) is %s%s. segs-on %llu vouched %llu asked %llu proven %llu.",
              gXdFrameLocalOn ? "ON" : "OFF (default)", why, (unsigned long long)gXdFrameLocalS.segsOn,
              (unsigned long long)gXdFrameLocalS.vouched, (unsigned long long)gXdFrameLocal.asked,
              (unsigned long long)gXdFrameLocal.proven);
    } else if ((arg & 0xffull) == 46ull) {
        // build 0.0.450 item 1 (T450, an internal design note Q3). `46 | M << 8`: M 1 ON, M 0xFF OFF
        // (the default and the boot value), bare `46` reads and changes nothing. Re-censused against this chain at
        // HEAD (0.0.449 + T450's pure-header commit, which touched no switch): 1..40 and 42..45 taken, 41 RESERVED
        // for C5 (not taken), so this build takes 46 and 47 - the next two free selectors after 45.
        //
        // WHAT IT CHANGES. ON (and only while switch 11, gXdResProv, is also on - hw_resprov_kinds_on()),
        // Navi48AccelPeer.cpp's residency copy also admits the three OTHER golden-tested kinds (4KB_D_X@8bpp,
        // 4KB_D_X@64bpp, 256B_D@8bpp - ws_resprov.h N48_RP_KIND_*) through n48_rp_shape_check_kind and
        // n48_rp_retile_kind, each recorded with ITS OWN gfx12 mode (N48_RP_G12_256B_2D for 256B_D, same as today's
        // N48_RP_G12_4KB_2D for the three 4KB_D_X kinds) so n48_rp_ok's mode match stays exact. OFF (the default),
        // the residency copy admits ONLY N48_RP_KIND_4KB_D_X_32 through n48_rp_shape_check/n48_rp_retile, exactly
        // as 0.0.449 - hw_resprov_kinds_on() is a pure `&&` of two switches, so this line alone gates every new
        // line Navi48AccelPeer.cpp added for this item.
        //
        // THIS SWITCH WRITES VRAM ONLY INSIDE THE COPY'S OWN VERIFIED DESTINATION RANGE - see Navi48AccelPeer.cpp's
        // residency_copy_to_vram: every new-kind write lands through the SAME per-chunk MM-window write loop the
        // 32bpp path already uses, bounded by the SAME `bytes` the pre-flight loop validated against the
        // destination's own VRAM guard (navi48_vram_apple_dest_check) before this switch is ever consulted - the
        // switch only decides WHICH BYTES are written (gfx10 order or one more re-tile's gfx12 order), never HOW
        // MANY or WHERE. No register and no page table are touched.
        const uint32_t m = (uint32_t)(arg >> 8);
        const char *why = " (read only, unchanged)";
        // build 0.0.463 item 2 — see switch 43's own comment: the same pure n48_cm_cont_switch_refused.
        const bool contRefused46 = n48_cm_cont_switch_refused(46u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        if (contRefused46) { st = 5; why = " *** REFUSED: a continuous arm stands ***"; }
        else if (m == 1u) { gXdResProvKinds = 1u; why = " - CHANGED BY THIS VERB"; }
        else if (m == 0xFFu) { gXdResProvKinds = 0u; why = " - CHANGED BY THIS VERB"; }
        else if (m != 0u) { st = 11; why = " - REFUSED (unknown M), unchanged"; }
        HWLOG("p46: resprov kinds (4KB_D_X@8/64bpp, 256B_D@8bpp) (`gfxneuter 46`) is %s%s%s.",
              gXdResProvKinds ? "ON" : "OFF (default)", why,
              (gXdResProvKinds && !hw_resprov_on()) ? " - INERT: switch 11 (resprov) and/or 10 (descriptor path) is off" : "");
    } else if ((arg & 0xffull) == 47ull) {
        // build 0.0.450 item 3 (T450 hole 4, MIB-A1-PROVENANCE.md Q3). `47 | M << 8`: M 1 ON, M 0xFF OFF (the
        // default and the boot value), bare `47` reads and changes nothing. Taken alongside 46 above (both free
        // after the same census).
        //
        // WHAT IT CHANGES. ON (and only while switch 11 is also on), gfxsrc_desc_tiled_ok consults n48_rp_ok_carry
        // (ws_resprov.h) instead of n48_rp_ok: an entry recorded while the arm level was DECIDE may also answer at
        // COMMIT, but ONLY under the SAME epoch and only if nothing has superseded it since (an ordinary table
        // lookup already enforces "not superseded" for n48_rp_ok_carry exactly as it does for n48_rp_ok - a dropped
        // entry is simply not found by either). OFF (the default), gfxsrc_desc_tiled_ok calls n48_rp_ok, unchanged -
        // the exact call 0.0.449 made, same arguments, same order.
        //
        // THIS SWITCH WRITES NO REGISTER, NO PAGE TABLE AND NOTHING OF APPLE'S. It can only ever ADMIT a tiled
        // descriptor ask that refuses PROVENANCE today (a hardware-output change for that ask only), so it is its
        // OWN switch, INDEPENDENT of switch 46 and of D4' in every direction.
        const uint32_t m = (uint32_t)(arg >> 8);
        const char *why = " (read only, unchanged)";
        // build 0.0.463 item 2 — see switch 43's own comment: the same pure n48_cm_cont_switch_refused.
        const bool contRefused47 = n48_cm_cont_switch_refused(47u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        if (contRefused47) { st = 5; why = " *** REFUSED: a continuous arm stands ***"; }
        else if (m == 1u) { gXdRpOkCarryOn = 1u; why = " - CHANGED BY THIS VERB"; }
        else if (m == 0xFFu) { gXdRpOkCarryOn = 0u; why = " - CHANGED BY THIS VERB"; }
        else if (m != 0u) { st = 11; why = " - REFUSED (unknown M), unchanged"; }
        HWLOG("p47: resprov DECIDE->COMMIT carry (`gfxneuter 47`) is %s%s%s.",
              gXdRpOkCarryOn ? "ON" : "OFF (default)", why,
              (gXdRpOkCarryOn && !hw_resprov_on()) ? " - INERT: switch 11 (resprov) and/or 10 (descriptor path) is off" : "");
    } else if ((arg & 0xffull) == 50ull) {
        // build 0.0.453 item 2 (Fix D, inv-f84/REPORT.txt). `50 | M << 8`: M 1 ON, M 2 OFF (the default and
        // the boot value), bare `50` reads and changes nothing. 1-40, 42-49 taken (48/49 this same build task), so
        // 50 is the next free selector. See gfxsrc_policy and rd_report_line for what it changes and why it is a
        // SEPARATE switch from 27, not a mode of it.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t fpd = gRaPerDrawOn;
        // build 0.0.463 item 2 — see switch 43's own comment: the same pure n48_cm_cont_switch_refused.
        const bool contRefused50 = n48_cm_cont_switch_refused(50u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed = 0;
        if (contRefused50) st = 5;
        else { changed = n48_ra_set(m, &fpd); if (changed) gRaPerDrawOn = fpd; }
        rd_report_line(contRefused50 ? "`gfxneuter 50` REFUSED - a continuous arm stands"
                                      : changed ? "`gfxneuter 50` changed it" : "`gfxneuter 50` read it only, unchanged");
    } else if ((arg & 0xffull) == 48ull) {
        // build 0.0.454 items 1-2 (inv-f84/REPORT.txt FIX T, seg 1). `48 | M << 8`: M 1 ON, M 2 OFF (the
        // default and the boot value), bare `48` reads and changes nothing. Re-censused at f88c8c3: no `== 48ull`
        // selector and no `gfxneuter 48` anywhere in src/ or tools/ (44-47, 49, 50 taken; 41 reserved for C5), so 48
        // is free and is the selector the brief reserved. See gfxsrc_policy and
        // tblreuse_report_line for what it changes. It writes no register and nothing of Apple's.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t ftr = gTblReuseOn;
        // build 0.0.463 item 2 — see switch 43's own comment: the same pure n48_cm_cont_switch_refused.
        const bool contRefused48 = n48_cm_cont_switch_refused(48u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed = 0;
        if (contRefused48) st = 5;
        else { changed = n48_ra_set(m, &ftr); if (changed) gTblReuseOn = ftr; }
        tblreuse_report_line(contRefused48 ? "`gfxneuter 48` REFUSED - a continuous arm stands"
                                            : changed ? "`gfxneuter 48` changed it" : "`gfxneuter 48` read it only, unchanged");
    } else if ((arg & 0xffull) == 49ull) {
        // build 0.0.453 item 5 (Fix, inv-f84/REPORT.txt). `49 | M << 8`: M 1 ON, M 2 OFF (the default and
        // the boot value), bare `49` reads and changes nothing. 48 taken this same build task, so 49 is the next
        // free selector. See gfxsrc_policy and descinvhead_report_line for what it changes.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t fdh = gDescInvAppleHeadOn;
        // build 0.0.463 item 2 — see switch 43's own comment: the same pure n48_cm_cont_switch_refused.
        const bool contRefused49 = n48_cm_cont_switch_refused(49u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed = 0;
        if (contRefused49) st = 5;
        else { changed = n48_ra_set(m, &fdh); if (changed) gDescInvAppleHeadOn = fdh; }
        descinvhead_report_line(contRefused49 ? "`gfxneuter 49` REFUSED - a continuous arm stands"
                                               : changed ? "`gfxneuter 49` changed it" : "`gfxneuter 49` read it only, unchanged");
    } else if ((arg & 0xffull) == 51ull) {
        // build 0.0.470 (an internal design note section 3). `51 | M << 8`: M 1 ON (= 307), M 0xFF OFF
        // (= 65331, the default and the boot value; M 2 is also OFF, the spelling switches 48-52 use), bare `51` reads and
        // changes nothing, any other M is refused unchanged. Re-censused at this build's base (7f075b2): no `== 51ull`
        // selector and no `gfxneuter 51` anywhere in src/ or tools/ (44-50 and 52 taken, 41 reserved for C5); the design
        // reserved 51 for this build. See gfxsrc_pgm_profile and t51_report_line for what it changes. It writes no
        // register, no page table and nothing of Apple's: it only lets xlat12_ib.c's table step run for the two new row
        // shapes (a hardware-output change for those draws only), and only while switch 43 is ON as well.
        const uint32_t m = (uint32_t)(arg >> 8);
        const char *why = "`gfxneuter 51` read it only, unchanged";
        // build 0.0.471 item 2 — see switch 43's own comment: the same pure n48_cm_cont_switch_refused.
        const bool contRefused51 = n48_cm_cont_switch_refused(51u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        if (contRefused51) { st = 5; why = "`gfxneuter 51` REFUSED - a continuous arm stands"; }
        else if (m == 1u) { gT51On = 1u; why = "`gfxneuter 51` changed it"; }
        else if (m == 0xFFu || m == 2u) { gT51On = 0u; why = "`gfxneuter 51` changed it"; }
        else if (m != 0u) { st = 11; why = "`gfxneuter 51` REFUSED (unknown M), unchanged"; }
        t51_report_line(why);
    } else if ((arg & 0xffull) == 52ull) {
        // build 0.0.455 item 1 ('s known-slot rule). `52 | M << 8`: M 1 ON, M 2 OFF (the default
        // and the boot value), bare `52` reads and changes nothing. Re-censused at this build's HEAD: no
        // `== 52ull` selector and no `gfxneuter 52` anywhere in src/ or tools/ (44-50 taken, 41 reserved for C5,
        // 51 reserved by NO-SAMPLER-CLASS10.md for the no-sampler/class-10 build), so 52 is the next free
        // selector. See gfxsrc_policy and vsknown_report_line for what it changes. It writes no register, no page
        // table and nothing of Apple's; requires switch 44 (XLAT12_EXTRA_VS_KNOWN's own ERR_ARG guard) - inert
        // without it.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t fvk = gVsKnownOn;
        // build 0.0.463 item 2 — see switch 43's own comment: the same pure n48_cm_cont_switch_refused.
        const bool contRefused52 = n48_cm_cont_switch_refused(52u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed = 0;
        if (contRefused52) st = 5;
        else { changed = n48_ra_set(m, &fvk); if (changed) gVsKnownOn = fvk; }
        vsknown_report_line(contRefused52 ? "`gfxneuter 52` REFUSED - a continuous arm stands"
                                           : changed ? "`gfxneuter 52` changed it" : "`gfxneuter 52` read it only, unchanged");
    } else if ((arg & 0xffull) == 53ull) {
        // build 0.0.456 item 1 ('s fallback: "a small rung refusing COMMIT when !gXdBuild.mib"). `53 |
        // M << 8`: M 1 ON, M 2 OFF (the default and the boot value), bare `53` reads and changes nothing.
        // Re-censused at this build's HEAD: no `== 53ull` selector and no `gfxneuter 53` anywhere in src/ or tools/
        // (44-50 and 52 taken; 41 reserved for C5, 51 reserved by NO-SAMPLER-CLASS10.md), so 53 is the next free
        // selector. See gfx_commit.h's N48_CM_MIB_REQUIRED and mibreq_report_line for what it changes. It writes no
        // register, no page table and nothing of Apple's: ON, the COMMIT gate refuses a frame that is not a
        // genuine two-head MIB frame; OFF, the rung is unreachable and the gate is 0.0.455's, dword for dword.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t fmr = gMibReqOn;
        // build 0.0.463 item 2 — see switch 43's own comment: the same pure n48_cm_cont_switch_refused.
        const bool contRefused53 = n48_cm_cont_switch_refused(53u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed = 0;
        if (contRefused53) st = 5;
        else { changed = n48_ra_set(m, &fmr); if (changed) gMibReqOn = fmr; }
        mibreq_report_line(contRefused53 ? "`gfxneuter 53` REFUSED - a continuous arm stands"
                                          : changed ? "`gfxneuter 53` changed it" : "`gfxneuter 53` read it only, unchanged");
    } else if ((arg & 0xffull) == 54ull) {
        // build 0.0.457 item 2. `54 | M << 8`: M 1 ON, M 2 OFF (the default and the boot value), bare
        // `54` reads and changes nothing. Re-censused at this build's HEAD (7b76f13): no `== 54ull` selector and no
        // `gfxneuter 54` anywhere in src/ or tools/ (44-50, 52, 53 taken; 41 reserved for C5, 51 reserved for 0.0.470's
        // no-sampler shape), so 54 is the next free selector. See gfx_capture_scan.h's n48_gcap_tv_ib banner and
        // tvscan_report_line for what it changes. It writes no register, no page table and nothing of Apple's.
        // build 0.0.472 item 2 — 54 JOINS THE MID-ARM GUARD: same pure n48_cm_cont_switch_refused as 43-53, with
        // its own selector.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t ftv = gTvScanOn;
        const bool contRefused54 = n48_cm_cont_switch_refused(54u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed54 = 0;
        if (contRefused54) st = 5;
        else { changed54 = n48_ra_set(m, &ftv); if (changed54) gTvScanOn = ftv; }
        tvscan_report_line(contRefused54 ? "`gfxneuter 54` REFUSED - a continuous arm stands"
                                          : changed54 ? "`gfxneuter 54` changed it" : "`gfxneuter 54` read it only, unchanged");
    } else if ((arg & 0xffull) == 55ull) {
        // build 0.0.480 (an internal design note Q11 C5). `55 | M << 8`: M 1 ON (= 311), M 2 OFF (= 567,
        // the default and the boot value), bare `55` reads and changes nothing. Re-censused at this build's base (c278d17)
        // and main (52ca774): no `== 55ull` selector and no `gfxneuter 55` anywhere in src/ or tools/ (43-54 taken), so
        // 55 is the next free selector. Joins the continuous mid-arm guard (n48_cm_cont_switch_refused) like 43-54. See
        // gfxsrc_policy and units_report_line for what it changes; it writes no register, no page table and nothing of
        // Apple's outside the candidate the policy already builds.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t fun = gUnitsOn;
        const bool contRefused55 = n48_cm_cont_switch_refused(55u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed55 = 0;
        if (contRefused55) st = 5;
        else { changed55 = n48_ra_set(m, &fun); if (changed55) gUnitsOn = fun; }
        units_report_line(contRefused55 ? "`gfxneuter 55` REFUSED - a continuous arm stands"
                                        : changed55 ? "`gfxneuter 55` changed it" : "`gfxneuter 55` read it only, unchanged");
        retry_report_line("`gfxneuter 55`: 56's state as of this verb");   // build 0.0.481
    } else if ((arg & 0xffull) == 56ull) {
        // build 0.0.481 ( verdict (D)). `56 | M << 8`: M 1 ON (= 312), M 2 OFF (= 568, the default and the
        // boot value), bare `56` reads and changes nothing. Censused at this build's base (c7f20af = 0.0.480 on 0.0.474): no
        // `== 56ull` selector and no `gfxneuter 56` anywhere in src/ or tools/ (43-55 taken), so 56 is the next free
        // selector. REQUIRES 55: with 55 OFF no unit table is formed and nothing is retried (the line says INERT). Joins the
        // continuous mid-arm guard (n48_cm_cont_switch_refused) like 43-55. It writes no register, no page table and
        // nothing of Apple's outside the candidate the policy already builds (the retry's records go where a unit's go).
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t fon = gRetryOn;
        const bool contRefused56 = n48_cm_cont_switch_refused(56u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed56 = 0;
        if (contRefused56) st = 5;
        else { changed56 = n48_ra_set(m, &fon); if (changed56) gRetryOn = fon; }
        retry_report_line(contRefused56 ? "`gfxneuter 56` REFUSED - a continuous arm stands"
                                        : changed56 ? "`gfxneuter 56` changed it" : "`gfxneuter 56` read it only, unchanged");
    } else if ((arg & 0xffull) == 57ull) {
        // build 0.0.487 (an internal design note Q7, contract C3). `57 | M << 8`: M 1 ON (= 313), M 2 OFF (= 569, the
        // default and the boot value), bare `57` reads and changes nothing. Re-censused at this build's base (34019fb) and
        // main (70e5b11): no `== 57ull` selector and no `gfxneuter 57` anywhere in src/ or tools/ (43-56 and 58 taken, 57
        // reserved by COMPUTE-N.md). Joins the continuous mid-arm guard (n48_cm_cont_switch_refused) like 43-56 and 58. See
        // gCsElideOn for what it changes; it writes no register, no page table and nothing of Apple's.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t fce = gCsElideOn;
        const bool contRefused57 = n48_cm_cont_switch_refused(57u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed57 = 0;
        if (contRefused57) st = 5;
        else { changed57 = n48_ra_set(m, &fce); if (changed57) gCsElideOn = fce; }
        cselide_report_line(contRefused57 ? "`gfxneuter 57` REFUSED - a continuous arm stands"
                                          : changed57 ? "`gfxneuter 57` changed it" : "`gfxneuter 57` read it only, unchanged");
    } else if ((arg & 0xffull) == 58ull) {
        // build 0.0.485 (an internal design note "The ledger wall (L1, L2)"). `58 | M << 8`: M 1 ON (= 314),
        // M 2 OFF (= 570, the default and the boot value), bare `58` reads and changes nothing. Censused at this build's base
        // (57d2c20): no `== 58ull` selector and no `gfxneuter 58` anywhere in src/ or tools/ (43-56 taken, 57 reserved by
        // an internal design note), so 58 is the next free selector. Joins the continuous mid-arm guard
        // (n48_cm_cont_switch_refused) like 43-56. A change moves the ledger's epoch (as 17/18/21/29 do), so the ledger starts
        // empty under the new rule. It writes no register, no page table and nothing of Apple's. See gLedMidOn.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t flm = gLedMidOn;
        const bool contRefused58 = n48_cm_cont_switch_refused(58u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed58 = 0;
        if (contRefused58) st = 5;
        else {
            changed58 = n48_ra_set(m, &flm);
            if (changed58) { gLedMidOn = flm; __atomic_fetch_add(&gXdDpEpoch, 1u, __ATOMIC_RELAXED); }
        }
        ledmid_report_line(contRefused58 ? "`gfxneuter 58` REFUSED - a continuous arm stands"
                                         : changed58 ? "`gfxneuter 58` changed it" : "`gfxneuter 58` read it only, unchanged");
    } else if ((arg & 0xffull) == 60ull) {
        // build 0.0.488 (an internal design note Q2 option (A), Q4). `60 | M << 8`: M 1 ON (= 316), M 2 OFF (= 572, the
        // default and the boot value), bare `60` reads and changes nothing. Censused at this build's base (34019fb), main
        // (70e5b11) and the two other build worktrees (wt436 34019fb, wtc5 fe2f769): no `== 60ull` selector and no
        // `gfxneuter 60` anywhere in src/ (43-56 and 58 taken, 57 reserved by an internal design note, 59 claimed by
        // 0.0.486), so 60 is the design's own number. Joins the continuous mid-arm guard (n48_cm_cont_switch_refused) like
        // 43-58. No epoch move: it changes which records the table step translates, not what the ledger holds. It writes no
        // register, no page table and nothing of Apple's. See gDccStripOn.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t fdc = gDccStripOn;
        const bool contRefused60 = n48_cm_cont_switch_refused(60u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed60 = 0;
        if (contRefused60) st = 5;
        else { changed60 = n48_ra_set(m, &fdc); if (changed60) gDccStripOn = fdc; }
        dccstrip_report_line(contRefused60 ? "`gfxneuter 60` REFUSED - a continuous arm stands"
                                           : changed60 ? "`gfxneuter 60` changed it" : "`gfxneuter 60` read it only, unchanged");
    } else if ((arg & 0xffull) == 61ull) {
        // build 0.0.494. `61 | M << 8`: M 1 ON (= 317), M 2 OFF (= 573, the default and the boot value),
        // bare `61` reads and changes nothing. Censused at this build's base (717b413): no `61ull` selector and no
        // `gfxneuter 61` anywhere in src/ or tools/ (42-60 taken). ON folds exact-duplicate image entries (same va AND mode,
        // proven ANDed) in the D4' union (gfx_cp_build.h's n48_cp_merge_dedup_img) and makes a genuine table-segment
        // overflow refuse with a count (n48_cp_d4_judge's `overAttr`), so it reads consumer-inputs-unproven instead of
        // tripping the CPROV identity ("unaccounted"). TURNING IT ON IS REFUSED unless 28, 30 and 40 are ON (the fold is
        // inside 40's union, judged under 28's rung and 30's R3); OFF is always allowed. Joins the continuous mid-arm guard
        // (n48_cm_cont_switch_refused) like 42-60. The pass reads it only through gXpD4Frame.fold. It writes no register,
        // no page table and nothing of Apple's.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t ffo = gD4FoldOn;
        const bool contRefused61 = n48_cm_cont_switch_refused(61u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        const bool preRefused61 = m == 1u && !(gXpOn && gR5On && gD4On);
        int changed61 = 0;
        if (contRefused61) st = 5;
        else if (preRefused61) st = 9;   // the same status 40 answers for its own "28 and 30 first" refusal
        else { changed61 = n48_ra_set(m, &ffo); if (changed61) gD4FoldOn = ffo; }
        if (!contRefused61 && !preRefused61 && !changed61 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        d4_report_line(contRefused61 ? " - `gfxneuter 61` REFUSED: a continuous arm stands, unchanged"
                       : preRefused61 ? " - `gfxneuter 61` ON REFUSED: switches 28, 30 and 40 must be ON first, unchanged"
                       : changed61 ? " - `gfxneuter 61` CHANGED BY THIS VERB"
                       : m != 0u ? " - `gfxneuter 61` REFUSED (unknown M), unchanged" : " - `gfxneuter 61` read only, unchanged");
    } else if ((arg & 0xffull) == 62ull) {
        // build 0.0.495 (: RUN D's hang). `62 | M << 8`: M 1 ON (= 318), M 2 OFF (= 574, the default and the
        // boot value), bare `62` reads and changes nothing. Censused at this build's base (a5b90fa): no `62ull` selector and no
        // `gfxneuter 62` anywhere in src/ or tools/ (42-61 taken; gfx_commit_test.cpp listed 62 as unclaimed). ON: the residency
        // copy patches our gfx1201 programs into the bytes it writes (Navi48AccelPeer.cpp), the heap generation is recorded at the
        // verdict, and the commit and the ring exemption refuse a frame a later overlapping copy could have changed (gfx_heapgen.h).
        // Turning it ON first allocates its leaf lock (refused, st 9, if that fails); OFF is always allowed. Joins the continuous
        // mid-arm guard (n48_cm_cont_switch_refused) like 42-61. The pass reads it only through gHgFrame.on (latched at the top of
        // gfxsrc_decide_frame); the copier reads it once per copy. It writes no register, no page table and nothing of Apple's;
        // the only VRAM write it changes is the residency copy's own (our bytes, at the substituted program's own offsets).
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t fhg = gHgOn;
        const bool contRefused62 = n48_cm_cont_switch_refused(62u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        const bool lockRefused62 = !contRefused62 && m == 1u && !hg_lock_get();
        int changed62 = 0;
        if (contRefused62) st = 5;
        else if (lockRefused62) st = 9;
        else { changed62 = n48_ra_set(m, &fhg); if (changed62) gHgOn = fhg; }
        if (!contRefused62 && !lockRefused62 && !changed62 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        hg_report_line(contRefused62 ? " - `gfxneuter 62` REFUSED: a continuous arm stands, unchanged"
                       : lockRefused62 ? " - `gfxneuter 62` ON REFUSED: its lock could not be allocated, unchanged"
                       : changed62 ? " - `gfxneuter 62` CHANGED BY THIS VERB"
                       : m != 0u ? " - `gfxneuter 62` REFUSED (unknown M), unchanged" : " - `gfxneuter 62` read only, unchanged");
    } else if ((arg & 0xffull) == 63ull) {
        // build 0.0.496 (an internal design note,). `63 | M << 8`: M 1 ON with a sampled MM verify (= 319), M 2 OFF (=
        // 575, the default and the boot value), M 3 ON with every dword verified through the MM window (= 831); bare `63` reads and
        // changes nothing. Censused at this build's base (5064f01): no `63ull` selector and no `gfxneuter 63` anywhere in src/ or
        // tools/ (42-62 taken; gfx_commit_test.cpp listed 63 as unclaimed). ON: each chunk of a residency copy is produced into a
        // GART-mapped staging buffer (the same bytes, 0.0.495's overlay included) and copied by OUR SDMA0 QUEUE0 into the same
        // pre-checked VRAM range (Navi48Bringup.cpp navi48_fc_chunk, fastcopy.h). The first ON binds the staging buffer (its GART
        // PTEs, once) and runs the positive control; st 12 = the switch is set but the path cannot copy (every chunk keeps the MM
        // window). Joins the continuous mid-arm guard (n48_cm_cont_switch_refused) like 42-62: changed only before an arm.
        const uint32_t m = (uint32_t)(arg >> 8);
        const bool contRefused63 = n48_cm_cont_switch_refused(63u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        uint32_t set63 = 0u;
        if (contRefused63) st = 5;
        else if (m == 1u || m == 2u || m == 3u) { set63 = navi48_fc_set(m); if (set63) st = set63; }
        else if (m != 0u) st = 11;   // an unknown M: refused, unchanged
        navi48_fc_report(contRefused63 ? " - `gfxneuter 63` REFUSED: a continuous arm stands, unchanged"
                         : (m == 1u || m == 2u || m == 3u) ? (set63 == 9u ? " - `gfxneuter 63` ON REFUSED: its lock could not be allocated, unchanged"
                                                              : set63 ? " - `gfxneuter 63` SET BY THIS VERB, but the SDMA path cannot copy (see the lines above)"
                                                              : " - `gfxneuter 63` CHANGED BY THIS VERB")
                         : m != 0u ? " - `gfxneuter 63` REFUSED (unknown M), unchanged" : " - `gfxneuter 63` read only, unchanged");
    } else if ((arg & 0xffull) == 64ull) {
        // build 0.0.497 (: RUN F's keystone withdrawal and the liveness death after it). `64 | M << 8`: M 1 ON
        // (= 320), M 2 OFF (= 576, the default and the boot value), bare `64` reads and changes nothing. Censused at this
        // build's base (72cee29) in src/ and tools/ of main and the three worktrees (wt436, wtc5, wtp): no `64ull` selector and
        // no `gfxneuter 64` anywhere (42-63 taken; gfx_commit_test.cpp listed 64 as unclaimed). ON: the keystone waits (bounded,
        // ~2 ms) for a held withdrawal marker before its unchanged checks, and a reserved fill member the keystone withdraws is
        // RETIRED, never committed (switch 64's comment above commit_keystone_arm). Joins the continuous mid-arm guard
        // (n48_cm_cont_switch_refused) like 42-63: changed only before an arm. Read once per pass (`ks64` in hook_gfxCommitIB).
        // It writes no register, no page table and nothing of Apple's.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t fkw = gKsWaitOn;
        const bool contRefused64 = n48_cm_cont_switch_refused(64u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed64 = 0;
        if (contRefused64) st = 5;
        else { changed64 = n48_ra_set(m, &fkw); if (changed64) gKsWaitOn = fkw; }
        if (!contRefused64 && !changed64 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        kswait_report_line(contRefused64 ? " - `gfxneuter 64` REFUSED: a continuous arm stands, unchanged"
                           : changed64 ? " - `gfxneuter 64` CHANGED BY THIS VERB"
                           : m != 0u ? " - `gfxneuter 64` REFUSED (unknown M), unchanged" : " - `gfxneuter 64` read only, unchanged");
        kswin_report_line();   // build 0.0.526 item 1: the marker window's histograms (every `gfxneuter 64` call, bare included)
    } else if ((arg & 0xffull) == 65ull) {
        // build 0.0.498 (: WindowServer's ~5 s pause lets the bounded deferral expire over a commit
        // the GPU has already finished). `65 | M << 8`: M 1 ON (= 321), M 2 OFF (= 577, the default and the boot value), bare
        // `65` reads and changes nothing. Censused at this build's base (6911ccb) in src/ and tools/: no `65ull` selector and
        // no `gfxneuter 65` anywhere (42-64 taken; gfx_commit_test.cpp listed 65 as unclaimed). ON: at the deferral's
        // expiry hook_unmapVA reads the committed flights' owned fence slots first and retires the ones that reached end of
        // pipe (switch 65's comment above ks_eop_at_expiry). Joins the continuous mid-arm guard (n48_cm_cont_switch_refused)
        // like 42-64: changed only before an arm. Read once per unmap call (`ks65` in hook_unmapVA).
        // It writes no register, no page table and nothing of Apple's.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t fkx = gKsEopExpOn;
        const bool contRefused65 = n48_cm_cont_switch_refused(65u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed65 = 0;
        if (contRefused65) st = 5;
        else { changed65 = n48_ra_set(m, &fkx); if (changed65) gKsEopExpOn = fkx; }
        if (!contRefused65 && !changed65 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        ksexp_report_line(contRefused65 ? " - `gfxneuter 65` REFUSED: a continuous arm stands, unchanged"
                          : changed65 ? " - `gfxneuter 65` CHANGED BY THIS VERB"
                          : m != 0u ? " - `gfxneuter 65` REFUSED (unknown M), unchanged" : " - `gfxneuter 65` read only, unchanged");
    } else if ((arg & 0xffull) == 66ull) {
        // build 0.0.500 (an internal design note Q4, the reviewer's switch number). `66 | M << 8`: M 1 ON for the U/Y rows
        // (= 322), M 3 ON for the U/Y rows and the AO row (= 834), build 0.0.512: M 7 ON for U/Y, AO AND the glass rows BD / BA
        // (= 1858, xlat12_ib.h XLAT12_DE_CLASS_GLASS), M 2 OFF (= 578, the default and the boot value), bare `66`
        // reads and changes nothing. Censused at this build's base (f935e52) in src/ and tools/: no `66ull` selector and no
        // `gfxneuter 66` anywhere (42-65 taken; gfx_commit_test.cpp listed 66 as unclaimed; 61 is 0.0.494's image fold). Joins
        // the continuous mid-arm guard (n48_cm_cont_switch_refused) like 42-65: changed only before an arm. Read once per pass
        // (gXdBuild.deRows). It writes no register, no page table and nothing of Apple's.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t fde = gDrawElideOn;
        const bool contRefused66 = n48_cm_cont_switch_refused(66u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        uint32_t changed66 = 0u;
        if (contRefused66) st = 5;
        else { changed66 = n48_cm_de_set(m, &fde); if (changed66) gDrawElideOn = fde; }
        if (!contRefused66 && !changed66 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        drawelide_report_line(contRefused66 ? " - `gfxneuter 66` REFUSED: a continuous arm stands, unchanged"
                              : changed66 ? " - `gfxneuter 66` CHANGED BY THIS VERB"
                              : m != 0u ? " - `gfxneuter 66` REFUSED (unknown M), unchanged" : " - `gfxneuter 66` read only, unchanged");
    } else if ((arg & 0xffull) == 67ull) {
        // build 0.0.501 (an internal design note Q3, the reviewer's switch number). `67 | M << 8`: M 1 ON (= 323), M 2 OFF
        // (= 579, the default and the boot value), bare `67` reads and changes nothing. Censused at this build's base (2a23275) in
        // src/ and tools/: no `67ull` selector and no `gfxneuter 67` anywhere (42-66 taken; gfx_commit_test.cpp listed 67 as
        // unclaimed). Joins the continuous mid-arm guard (n48_cm_cont_switch_refused) like 42-66: changed only before an arm.
        // Read once per pass (gUnitState.pack). It writes no register, no page table and nothing of Apple's.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t fpk = gUnitPackOn;
        const bool contRefused67 = n48_cm_cont_switch_refused(67u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed67 = 0;
        if (contRefused67) st = 5;
        else { changed67 = n48_ra_set(m, &fpk); if (changed67) gUnitPackOn = fpk; }
        if (!contRefused67 && !changed67 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        unitpack_report_line(contRefused67 ? " - `gfxneuter 67` REFUSED: a continuous arm stands, unchanged"
                             : changed67 ? " - `gfxneuter 67` CHANGED BY THIS VERB"
                             : m != 0u ? " - `gfxneuter 67` REFUSED (unknown M), unchanged" : " - `gfxneuter 67` read only, unchanged");
    } else if ((arg & 0xffull) == 68ull) {
        // build 0.0.503 (an internal design note; the reviewer's switch in place of the design's boot-arg). `68 | M
        // << 8`: M 1 ON (= 324), M 2 OFF (= 580, the default and the boot value), bare `68` reads and changes nothing. Censused at
        // this build's base (ee71d84) in src/ and tools/: no `68ull` selector and no `gfxneuter 68` anywhere (42-67 taken;
        // gfx_commit_test.cpp listed 68 as unclaimed). ON: the slot-239 newUserClient hook (Navi48AccelPeer.cpp, installed at the
        // accelerator's start) refuses every caller that is not "WindowServer" with uid 88, BEFORE Apple (hybrid_policy.h).
        // Changed only while NO arm stands: the continuous mid-arm guard (n48_cm_cont_switch_refused) like 42-67, AND a one-shot
        // arm (n48_hy_switch_refused on gXdShot.state). It writes no register, no page table and nothing of Apple's.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t fhy = navi48_hybrid_get();
        const bool contRefused68 = n48_cm_cont_switch_refused(68u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u ||
                                   n48_hy_switch_refused(m == 0u ? 1u : 0u, gXdShot.state == N48_CM_SHOT_ARMED ? 1u : 0u) != 0u;
        int changed68 = 0;
        if (contRefused68) st = 5;
        else { changed68 = n48_ra_set(m, &fhy); if (changed68) navi48_hybrid_set(fhy); }
        if (!contRefused68 && !changed68 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        navi48_hybrid_report(contRefused68 ? " - `gfxneuter 68` REFUSED: an arm stands, unchanged"
                             : changed68 ? " - `gfxneuter 68` CHANGED BY THIS VERB"
                             : m != 0u ? " - `gfxneuter 68` REFUSED (unknown M), unchanged" : " - `gfxneuter 68` read only, unchanged");
    } else if ((arg & 0xffull) == 69ull) {
        // build 0.0.505 (an internal design note Q4; the design's "69 if free", re-derived). `69 | M << 8`: M 1 the IB-0
        // disguise (= 325), M 2 the lead (= 581), M 3 both (= 837), M 0xFF OFF (= 65349, the default and the boot value), bare
        // `69` reads and changes nothing, any other M is refused unchanged. Censused at this build's base (0299a0f9) in src/ and
        // tools/: no `69ull` selector and no `gfxneuter 69` anywhere (3-68 taken; gfx_commit_test.cpp listed 69 as unclaimed).
        // REQUIRES 36: the rules live only in the MIB segment stage, and the line says INERT otherwise. Joins the continuous
        // mid-arm guard (n48_cm_cont_switch_refused) like 42-68: changed only before an arm. Read once per pass (gXdBuild.xib).
        // It writes no register, no page table and nothing of Apple's.
        const uint32_t m = (uint32_t)(arg >> 8);
        const bool contRefused69 = n48_cm_cont_switch_refused(69u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        uint32_t changed69 = 0u;
        if (contRefused69) st = 5;
        else if (m >= 1u && m <= 3u) { gXibOn = m; changed69 = 1u; }
        else if (m == 0xFFu) { gXibOn = 0u; changed69 = 1u; }
        else if (m != 0u) st = 11;   // an unknown M: refused, unchanged
        xib_report_line(contRefused69 ? " - `gfxneuter 69` REFUSED: a continuous arm stands, unchanged"
                        : changed69 ? " - `gfxneuter 69` CHANGED BY THIS VERB"
                        : m != 0u ? " - `gfxneuter 69` REFUSED (unknown M), unchanged" : " - `gfxneuter 69` read only, unchanged");
    } else if ((arg & 0xffull) == 70ull) {
        // build 0.0.506 ( (1), gfx_unitdefer.h). `70 | M << 8`: M 1 ON (= 326), M 2 OFF (= 582, the default and the
        // boot value), bare `70` reads and changes nothing, any other M is refused unchanged. Censused at this build's base
        // (173dfce2) in src/ and tools/: no `70ull` selector and no `gfxneuter 70` anywhere (3-69 taken; gfx_commit_test.cpp listed
        // 70 as unclaimed). REQUIRES 55 (no unit table, nothing to defer; the line says INERT). Joins the continuous mid-arm guard
        // (n48_cm_cont_switch_refused) like 42-69: changed only before an arm. Read once per pass (gUnitDefer.on). It writes no
        // register, no page table and nothing of Apple's.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t fdf = gUnitDeferOn;
        const bool contRefused70 = n48_cm_cont_switch_refused(70u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed70 = 0;
        if (contRefused70) st = 5;
        else { changed70 = n48_ra_set(m, &fdf); if (changed70) gUnitDeferOn = fdf; }
        if (!contRefused70 && !changed70 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        defer_report_line(contRefused70 ? " - `gfxneuter 70` REFUSED: a continuous arm stands, unchanged"
                          : changed70 ? " - `gfxneuter 70` CHANGED BY THIS VERB"
                          : m != 0u ? " - `gfxneuter 70` REFUSED (unknown M), unchanged" : " - `gfxneuter 70` read only, unchanged");
    } else if ((arg & 0xffull) == 71ull) {
        // build 0.0.508 (gfx_fence828.h n48_f828_find_last). `71 | M << 8`: M 1 ON (= 327), M 2 OFF (= 583, the
        // default and the boot value), bare `71` reads and changes nothing, any other M is refused unchanged. Censused at this
        // build's base (18604b04) in src/ and tools/: no `71ull` selector and no `gfxneuter 71` anywhere (3-70 taken;
        // gfx_commit_test.cpp listed 71 as unclaimed). Joins the continuous mid-arm guard (n48_cm_cont_switch_refused) like
        // 42-70: changed only before an arm. Read once per pass (gXdBuild.fence71). Acts only where switch 16 (the fence) and
        // the census already search; it writes no register, no page table and nothing of Apple's of its own.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t f71 = gFence71On;
        const bool contRefused71 = n48_cm_cont_switch_refused(71u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed71 = 0;
        if (contRefused71) st = 5;
        else { changed71 = n48_ra_set(m, &f71); if (changed71) gFence71On = f71; }
        if (!contRefused71 && !changed71 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        fence71_report_line(contRefused71 ? " - `gfxneuter 71` REFUSED: a continuous arm stands, unchanged"
                            : changed71 ? " - `gfxneuter 71` CHANGED BY THIS VERB"
                            : m != 0u ? " - `gfxneuter 71` REFUSED (unknown M), unchanged" : " - `gfxneuter 71` read only, unchanged");
    } else if ((arg & 0xffull) == 72ull) {
        // build 0.0.510 PART B ( (b),; gfx_heapgen.h n48_hg_pend). `72 | M << 8`: M 1 ON (= 328), M 2 OFF (=
        // 584, the default and the boot value), bare `72` reads and changes nothing, any other M is refused unchanged. Censused at
        // this build's base (749c7053) in src/ and tools/: no `72ull` selector and no `gfxneuter 72` anywhere (3-71 taken;
        // gfx_commit_test.cpp listed 72 as unclaimed). Joins the continuous mid-arm guard (n48_cm_cont_switch_refused) like 42-71:
        // changed only before an arm. Latched once per pass (gHgPendLatch, with 62's latch). ON: a shader-heap copy that would bump
        // the heap generation waits (at most 100 ms) while a committed frame's ring walk has not answered, then proceeds exactly as
        // before. It writes no register, no page table and nothing of Apple's. OFF clears any flag (a disarm).
        // build 0.0.532 (; an internal design note item 1): M 3 (= 840) - START-UP SCOPED, HELD TO RETIREMENT.
        // Only in the pre-plane window (a continuous arm before CONTINUOUS START) the judge's flag is set; the walk no longer ends it;
        // the commit hook's EXIT 3 promotes a SPARED fill with a fence to LIVE, and a bumping copy waits (at most 100 ms, reading the
        // flight's own fence itself) until that fence lands. After START it sets nothing (72 OFF's behaviour). n48_ra_set knows only
        // M 1/M 2, so 72 has its own setter (n48_hg72_set). Censused at this build's base (51c8dcf4) in src/ and tools/: no
        // `gfxneuter 840` and no `72 | 3` anywhere. M 2 (= 584) stays OFF, the default. M 1 (= 328) is kept byte-identical and must
        // NEVER BE SENT: its wait ends at the walk, so a waiting copy lands under the spared running frame (the F4-BAD gap,).
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t fpw = gHgPendOn;
        const bool contRefused72 = n48_cm_cont_switch_refused(72u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed72 = 0;
        if (contRefused72) st = 5;
        else { changed72 = n48_hg72_set(m, &fpw); if (changed72) { gHgPendOn = fpw; if (!fpw) hg_pend_disarm(); } }
        if (changed72) hg_pend_mode3(fpw == N48_HG72_M3 ? 1u : 0u);   // build 0.0.532: M3's own semantics on (840) or off (328/584)
        if (!contRefused72 && !changed72 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        hg_pend_report_line(contRefused72 ? " - `gfxneuter 72` REFUSED: a continuous arm stands, unchanged"
                            : changed72 ? " - `gfxneuter 72` CHANGED BY THIS VERB"
                            : m != 0u ? " - `gfxneuter 72` REFUSED (unknown M), unchanged" : " - `gfxneuter 72` read only, unchanged");
    } else if ((arg & 0xffull) == 73ull) {
        // build 0.0.515 (; gfx_cycle515.h). Censused at this build's base (d5589e34) in src/ and tools/: no `73ull`
        // selector and no `gfxneuter 73` anywhere (gfx_commit_test.cpp listed 73 as unclaimed). The brief's switch 73 (gate a P on
        // a complete cycle, A2) was NOT BUILT: refusing a P leaves its plane unwritten while the display shim still presents that
        // plane (DisplayPipeGuard.cpp dpg_perform), i.e. OLDER content, pre-arm VRAM until each plane was written by a gated P.
        // build 0.0.516 ( option (a),; gfx_present73.h) makes 73 a REAL SWITCH, the other way round: not
        // refusing P, but HOLDING THE PRESENT when the plane's last P did not commit. `73 | M << 8`: M 1 ON (= 329), M 2 OFF (= 585,
        // the default and the boot value), bare `73` reads and changes nothing (cyc515's two lines, then present73's), any other M
        // is refused unchanged (st 11). Joins the continuous mid-arm guard (n48_cm_cont_switch_refused) like 42-72: changed only
        // before an arm. Turning it ON clears the plane table (every plane starts NO-MATCH, i.e. held, until its first committed
        // P). It writes no register, no page table and nothing of Apple's: it can only withhold the shim's copy.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t f73 = gP73On;
        const bool contRefused73 = n48_cm_cont_switch_refused(73u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed73 = 0;
        if (contRefused73) st = 5;
        else {
            changed73 = n48_ra_set(m, &f73);
            if (changed73) { if (f73 && !gP73On) n48_p73_reset(&gP73); gP73On = f73; }
        }
        if (!contRefused73 && !changed73 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        cy515_report_line(" - `gfxneuter 73` (the read-only instrument)");
        p73_report_line(contRefused73 ? " - `gfxneuter 73` REFUSED: a continuous arm stands, unchanged"
                        : changed73 ? " - `gfxneuter 73` CHANGED BY THIS VERB"
                        : m != 0u ? " - `gfxneuter 73` REFUSED (unknown M), unchanged" : " - `gfxneuter 73` read only, unchanged");
    } else if ((arg & 0xffull) == 74ull) {
        // build 0.0.518 ( build F1; gfx_flipmode.h; the state, the engage and the report live in Navi48Bringup.cpp
        // navi48_fm_control). Censused at this build's base (4fb1614a) in src/ and tools/: no `74ull` selector and no `gfxneuter 74`
        // anywhere (3-73 taken; gfx_commit_test.cpp listed 74 as unclaimed; the DCN accel ACTIONS 74-77 are a different number
        // space, the verb selector, not a gfxneuter switch). FLIP MODE: `74 | M << 8`: M 1 ON (= 330: engage - B allocated once,
        // HUBP0 checked to be scanning A, the device's flips restricted to {A, B} - then every tiled present is detiled into the
        // back buffer and flipped at VUPDATE), M 2 OFF (= 586, the default and the boot value: restore to A), M 3 FORCE RESTORE (=
        // 842, allowed at any time, like every other way back), bare `74` reads (three lines). ON and OFF join the continuous
        // mid-arm guard (n48_cm_cont_switch_refused) like 42-73: changed only before an arm.
        const uint32_t m = (uint32_t)(arg >> 8);
        const bool contRefused74 = m != 3u && n48_cm_cont_switch_refused(74u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        st = navi48_fm_control(m, contRefused74 ? 1u : 0u);
    } else if ((arg & 0xffull) == 75ull) {
        // build 0.0.519 (; gfx_walknop75.h). Censused at this build's base (ee16f486) in src/ and tools/: no `75ull`
        // selector and no `gfxneuter 75` anywhere (3-74 taken; gfx_commit_test.cpp listed 75 as unclaimed). `75 | M << 8`: M 1 ON
        // (= 331), M 2 OFF (= 587, the default and the boot value), bare `75` reads and changes nothing, any other M is refused
        // unchanged (st 11). Joins the continuous mid-arm guard (n48_cm_cont_switch_refused) like 42-74: changed only before an
        // arm. ON, a committed flight whose IB(s) the ring walk NOPed in full before the doorbell (the walk's own proof) is
        // retired at once as NOPED instead of lingering NOT_RUN for the 2 s bound. It writes no register, no page table and
        // nothing of Apple's: it changes only when OUR flight ring stops counting a frame that can never run.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t f75 = gWn75On;
        const bool contRefused75 = n48_cm_cont_switch_refused(75u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed75 = 0;
        if (contRefused75) st = 5;
        else { changed75 = n48_ra_set(m, &f75); if (changed75) gWn75On = f75; }
        if (!contRefused75 && !changed75 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        HWLOG(N48_WN75_FMT, gWn75On ? "ON (a walk-NOPed flight retires at once)" : "OFF (default)",
              contRefused75 ? " - `gfxneuter 75` REFUSED: a continuous arm stands, unchanged"
              : changed75 ? " - `gfxneuter 75` CHANGED BY THIS VERB"
              : m != 0u ? " - `gfxneuter 75` REFUSED (unknown M), unchanged" : " - `gfxneuter 75` read only, unchanged",
              (unsigned long long)gWn75.retired, (unsigned long long)gWn75.kept, (unsigned long long)gWn75.proofs,
              (unsigned long long)gWn75.proofFails, (unsigned long long)gWn75.notRetiredInRing,
              (unsigned long long)gKsRing.noped);
        HWLOG(N48_WN75_PF_FMT, (unsigned long long)gWn75.proofFailWhy[N48_WN75_PF_PASS],   // build 0.0.520
              (unsigned long long)gWn75.proofFailWhy[N48_WN75_PF_CP0_UNREADABLE],
              (unsigned long long)gWn75.proofFailWhy[N48_WN75_PF_CP0_PAST],
              (unsigned long long)gWn75.proofFailWhy[N48_WN75_PF_CP1_UNREADABLE],
              (unsigned long long)gWn75.proofFailWhy[N48_WN75_PF_CP1_PAST]);
    } else if ((arg & 0xffull) == 76ull) {
        // build 0.0.522 ( FIRST BUILD; gfx_spill.h). Censused at this build's base (0f746f3c) in src/ and tools/: no
        // `76ull` selector and no `gfxneuter 76` anywhere (3-75 taken; gfx_commit_test.cpp listed 76 as unclaimed; the DCN accel
        // ACTION 76 `dcnflip` is the verb selector, a different number space). `76 | M << 8`: M 1 ON (= 332), M 2 OFF (= 588, the
        // default and the boot value), bare `76` reads and changes nothing, any other M is refused unchanged (st 11). Joins the
        // continuous mid-arm guard (n48_cm_cont_switch_refused) like 42-75: changed only before an arm (the row is reserved AT the
        // arm, so it must be ON before `gfxneuter 4 | 1 << 8`). REQUIRES 55 (only a unit places deferred records) and the
        // descriptor path. It writes no register beyond the MM window's own, no page table and nothing of Apple's.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t f76 = gSpillOn;
        const bool contRefused76 = n48_cm_cont_switch_refused(76u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed76 = 0;
        if (contRefused76) st = 5;
        else { changed76 = n48_ra_set(m, &f76); if (changed76) gSpillOn = f76; }
        if (!contRefused76 && !changed76 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        spill_report_line(contRefused76 ? " - `gfxneuter 76` REFUSED: a continuous arm stands, unchanged"
                          : changed76 ? " - `gfxneuter 76` CHANGED BY THIS VERB"
                          : m != 0u ? " - `gfxneuter 76` REFUSED (unknown M), unchanged" : " - `gfxneuter 76` read only, unchanged");
    } else if ((arg & 0xffull) == 77ull) {
        // build 0.0.523 (an internal design note rev 2; gfx_rnforgive.h). Censused at this build's base (8103cabc)
        // in src/, tests/ and tools/: `(arg & 0xffull) == Nll` selectors 3-76 taken, no `77ull`/`78ull` selector and no `gfxneuter
        // 77`/`78` anywhere; gfx_commit_test.cpp listed 77 and 78 as unclaimed. `77 | M << 8`: M 1 ON (= 333), M 2 OFF (= 589, the
        // default and the boot value), bare `77` reads and changes nothing, any other M is refused unchanged (st 11). Joins the
        // continuous mid-arm guard like 42-76. INERT (and it says so) unless 75 (the proof), 28 (the consumer path) and 30 (R5′)
        // are ON too. It writes no register, no page table and nothing of Apple's: it moves one X9 count, under six guards.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t f77 = gRnOn;
        const bool contRefused77 = n48_cm_cont_switch_refused(77u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed77 = 0;
        if (contRefused77) st = 5;
        else { changed77 = n48_ra_set(m, &f77); if (changed77) gRnOn = f77; }
        if (!contRefused77 && !changed77 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        HWLOG(N48_RN_REPORT_FMT,
              !gRnOn ? "OFF (default)" : (gWn75On && gXpOn && gR5On) ? "ON" : "ON but INERT (75, 28 or 30 is OFF)",
              (unsigned long long)gRn.saved, (unsigned long long)gRn.saveMiss, (unsigned long long)gRn.queued,
              (unsigned long long)gRn.qOverflow, (unsigned long long)gRn.drained, (unsigned long long)gRn.granted,
              (unsigned long long)gRn.grantedIbs, (unsigned long long)gRn.blind, (unsigned long long)gRn.noRecord,
              (unsigned long long)gRn.wrongScope, (unsigned long long)gRn.nibBad, (unsigned long long)gGn.ibs);
        HWLOG(N48_RN_REPORT2_FMT,
              contRefused77 ? " - `gfxneuter 77` REFUSED: a continuous arm stands, unchanged"
              : changed77 ? " - `gfxneuter 77` CHANGED BY THIS VERB"
              : m != 0u ? " - `gfxneuter 77` REFUSED (unknown M), unchanged" : " - `gfxneuter 77` read only, unchanged",
              (unsigned long long)gRn.bounded, (unsigned long long)gRn.lostDrains, (unsigned long long)gRn.retiredIbs,
              n48_rn_verdict(gRn.forgiven, gRn.grantedIbs, gRn.retiredIbs));
    } else if ((arg & 0xffull) == 78ull) {
        // build 0.0.523 (an internal design note rev 2 items 9-11; gfx_copyguard.h, gfx_cgredo.h). Censused with
        // 77 above. `78 | M << 8`: M 1 ON (= 334), M 2 OFF (= 590, the default and the boot value), bare `78` reads and changes
        // nothing, any other M is refused unchanged (st 11). Joins the continuous mid-arm guard like 42-77 (latched per pass).
        // It writes no register, no page table and nothing of Apple's: a refused segment is translated once more, and the
        // unchanged counted copy-guard check is still its only admit.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t f78 = gCgRedoOn;
        const bool contRefused78 = n48_cm_cont_switch_refused(78u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed78 = 0;
        if (contRefused78) st = 5;
        else { changed78 = n48_ra_set(m, &f78); if (changed78) gCgRedoOn = f78; }
        if (!contRefused78 && !changed78 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        HWLOG(N48_CG_REDO_FMT, gCgRedoOn ? "ON" : "OFF (default)",
              (unsigned long long)gCgRedoS.asked, (unsigned long long)gCgRedoS.event, (unsigned long long)gCgRedoS.inflight,
              (unsigned long long)gCgRedoS.redone, (unsigned long long)gCgRedoS.thenOk, (unsigned long long)gCgRedoS.thenRefused,
              (unsigned long long)gCgRedoS.thenEvent, (unsigned long long)gCgRedoS.thenInflight,
              (unsigned long long)gCgRedoS.thenOther, (unsigned long long)gCgRedoS.inflight37NoWait,
              (unsigned long long)gCgRedoS.selfOwned, (unsigned long long)gCgRedoS.ineligible, (unsigned long long)gCgRedoS.capped);
        HWLOG(N48_CG_REDO2_FMT,
              contRefused78 ? " - `gfxneuter 78` REFUSED: a continuous arm stands, unchanged"
              : changed78 ? " - `gfxneuter 78` CHANGED BY THIS VERB"
              : m != 0u ? " - `gfxneuter 78` REFUSED (unknown M), unchanged" : " - `gfxneuter 78` read only, unchanged",
              (unsigned long long)gCgRedoS.waits, (unsigned long long)gCgRedoS.waitTimeout, (unsigned long long)gCgRedoS.waitUsMax,
              (unsigned long long)gCgRedoS.waitUs[0], (unsigned long long)gCgRedoS.waitUs[1],
              (unsigned long long)gCgRedoS.waitUs[2], (unsigned long long)gCgRedoS.waitUs[3]);
    } else if ((arg & 0xffull) == 79ull) {
        // build 0.0.524 (an internal design note item 1, ; gfx_t0src.h). Censused at this build's base (d9622558) in
        // src/, tests/ and tools/: `(arg & 0xffull) == Nll` selectors 3-78 taken, no `79ull` selector, no `gfxneuter 79` and no
        // SWITCH-GUARD:79 anywhere; gfx_commit_test.cpp listed 79 as unclaimed (`action == 79` in Navi48Bringup.cpp is the verb
        // number space). `79 | M << 8`: M 1 ON (= 335), M 2 OFF (= 591, the default and the boot value), bare `79` reads and
        // changes nothing, any other M is refused unchanged (st 11). Joins the continuous mid-arm guard like 42-78. READ-ONLY: it
        // turns on the map/unmap rings (hook_mapVA / hook_unmapVA) and the B1 frames' texture-0 probe; it writes no register, no
        // page table and nothing of Apple's, and no verdict, rung, gate, ledger or copy-guard state reads it.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t f79 = gT0On;
        const bool contRefused79 = n48_cm_cont_switch_refused(79u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed79 = 0;
        if (contRefused79) st = 5;
        else { changed79 = n48_ra_set(m, &f79); if (changed79) gT0On = f79; }
        if (!contRefused79 && !changed79 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        t0src_report_line(contRefused79 ? " - `gfxneuter 79` REFUSED: a continuous arm stands, unchanged"
                          : changed79 ? " - `gfxneuter 79` CHANGED BY THIS VERB"
                          : m != 0u ? " - `gfxneuter 79` REFUSED (unknown M), unchanged" : " - `gfxneuter 79` read only, unchanged");
    } else if ((arg & 0xffull) == 80ull) {
        // build 0.0.525 (an internal design note, X1-X2; gfx_cycle80.h). Censused at this build's base (c4cbc423) in src/,
        // tests/ and tools/: `(arg & 0xffull) == Nll` selectors 3-79 taken, no `80ull` selector, no `gfxneuter 80` and no
        // SWITCH-GUARD:80 anywhere; gfx_commit_test.cpp listed 80 as unclaimed (`action == 80` in Navi48Bringup.cpp is the verb
        // number space). `80 | M << 8`: M 1 ON (= 336), M 2 OFF (= 592, the default and the boot value), M 3 SHADOW (= 848: every
        // count and line as ON, the present's hold NOT applied - it counts "would hold"), bare `80` reads (and dumps the copy
        // ring), any other M is refused unchanged (st 11). Joins the continuous mid-arm guard like 42-79. Leaving OFF (to ON or
        // SHADOW) clears the layer table (queued for the next judged frame, under gXdLock) and every p73 slot's verdict BEFORE the
        // mode is published, so no present can read a verdict from an earlier window. It writes no register, no page table and
        // nothing of Apple's: ON it can only withhold a copy; INERT without 73, fail-closed without 28.
        const uint32_t m = (uint32_t)(arg >> 8);
        const bool contRefused80 = n48_cm_cont_switch_refused(80u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        const uint32_t want80 = n48_c80_mode_of_m(m);
        int changed80 = 0;
        if (contRefused80) st = 5;
        else if (want80 != 0xFFu) {
            if (want80 != N48_P73_C80_OFF && c80_mode() == N48_P73_C80_OFF) {
                for (uint32_t i = 0; i < N48_P73_SLOTS; i++) {
                    n48_p73_st32(&gP73.s[i].c80verdict, N48_P73_C80V_NONE); n48_p73_st32(&gP73.s[i].c80seq, 0u);
                    n48_p73_st32(&gP73.s[i].c80layer, 0u);
                }
                n48_c80_q_reset(&gC80Q);
            }
            n48_p73_st32(&gP73.c80on, want80);
            changed80 = 1;
        }
        if (!contRefused80 && !changed80 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        c80_report_line(contRefused80 ? " - `gfxneuter 80` REFUSED: a continuous arm stands, unchanged"
                        : changed80 ? " - `gfxneuter 80` CHANGED BY THIS VERB"
                        : m != 0u ? " - `gfxneuter 80` REFUSED (unknown M), unchanged" : " - `gfxneuter 80` read only, unchanged");
    } else if ((arg & 0xffull) == 81ull) {
        // build 0.0.526. Censused at this build's base (3a0291c4) in src/, tests/ and tools/:
        // `(arg & 0xffull) == Nll` selectors 3-80 taken, no `81ull` selector, no `gfxneuter 81` and no SWITCH-GUARD:81 anywhere;
        // gfx_commit_test.cpp listed 81 as unclaimed (`action == 81` in Navi48Bringup.cpp and `in == 81` in navi48test.c are the
        // verb number space). `81 | M << 8`: M 1 (= 337) keeps flip mode through a KEYSTONE withdrawal (73 ON); M 2 OFF (= 593,
        // the default and the boot value); M 3 (= 849) M 1 + the switch-64 bound 5000 us; M 4 (= 1105) M 1 + a marker-holding
        // thread skips switch 37's MM yield; bare `81` reads; any other M is refused unchanged (st 11). Joins the continuous
        // mid-arm guard like 42-80. It writes no register, no page table and nothing of Apple's.
        const uint32_t m = (uint32_t)(arg >> 8);
        const bool contRefused81 = n48_cm_cont_switch_refused(81u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        const uint32_t want81 = n48_ks81_mode_of_m(m);
        int changed81 = 0;
        if (contRefused81) st = 5;
        else if (want81 != N48_KS81_M_READ && want81 != N48_KS81_M_BAD) {
            __atomic_store_n(&gKs81Mode, want81, __ATOMIC_RELEASE);
            changed81 = 1;
        }
        if (!contRefused81 && !changed81 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        ks81_report_line(contRefused81 ? " - `gfxneuter 81` REFUSED: a continuous arm stands, unchanged"
                         : changed81 ? " - `gfxneuter 81` CHANGED BY THIS VERB"
                         : m != 0u ? " - `gfxneuter 81` REFUSED (unknown M), unchanged" : " - `gfxneuter 81` read only, unchanged");
    } else if ((arg & 0xffull) == 82ull) {
        // build 0.0.527 (an internal design note, ; gfx_sk82.h). Censused at this build's base (8c22b79e) in src/,
        // tests/ and tools/: no `(arg & 0xffull) == 82ull` selector, no `gfxneuter 82`, no SWITCH-GUARD:82 anywhere; gfx_commit_test.cpp
        // listed 82 as unclaimed (`action == 82` in Navi48Bringup.cpp and `in == 82` in navi48test.c are the verb number space).
        // `82 | M << 8`: M 1 (= 338) MEASURE: compare and count, never skip, never force a full verify; M 2 (= 594) OFF, the default
        // and the boot value; M 3 (= 850) SKIP a byte-identical re-copy. Bare `82` reads; any other M is refused unchanged (st 11).
        // The first MEASURE or SKIP allocates the memory HERE, on the verb thread (X4); a failed allocation refuses (st 12), OFF.
        // Joins the continuous mid-arm guard like 42-81. It writes no register, no page table and nothing of Apple's.
        const uint32_t m = (uint32_t)(arg >> 8);
        const bool contRefused82 = n48_cm_cont_switch_refused(82u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        (void)navi48_sk82_switch(m, contRefused82 ? 1u : 0u, &st);
    } else if ((arg & 0xffull) == 83ull) {
        // build 0.0.528 (; gfx_tlb83.h). Censused at this build's base (111e1cdb) in src/, tests/ and tools/:
        // no `(arg & 0xffull) == 83ull` selector, no `gfxneuter 83`, no SWITCH-GUARD:83 anywhere; gfx_commit_test.cpp listed 83 as
        // unclaimed (`action == 83` in Navi48Bringup.cpp is the verb number space). `83 | M << 8`: M 1 (= 339) ON: gmc_flush_gpu_tlb
        // spins for the ack (IODelay(1), <= 2000 us) before its unchanged sleep loop, under a leaf lock; M 2 (= 595) OFF, the default
        // and the boot value (poll_reg as 0.0.527); bare `83` reads; any other M is refused unchanged (st 11). Joins the continuous
        // mid-arm guard like 42-82. It writes no register, no page table and nothing of Apple's; it changes only how the ack is
        // waited for (the mask, the expected value, the 100 ms timeout and the return are unchanged).
        const uint32_t m = (uint32_t)(arg >> 8);
        const bool contRefused83 = n48_cm_cont_switch_refused(83u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        (void)navi48_tlb83_switch(m, contRefused83 ? 1u : 0u, &st);
    } else if ((arg & 0xffull) == 84ull) {
        // build 0.0.529 (an internal design note item 1; gfx_cg84.h). Censused at this build's base (f824012f) in src/, tests/ and
        // tools/: no `(arg & 0xffull) == 84ull` selector, no `gfxneuter 84`, no SWITCH-GUARD:84 anywhere; gfx_commit_test.cpp listed 84
        // as unclaimed (842 = 74 | 3 << 8 is switch 74's force verb, no clash). `84 | M << 8`: M 1 (= 340) SHADOW: the counted check
        // stays the page check and every copy 0.0.528's, keys are kept, the would-be deltas ride the slots and events, and an
        // uncounted granule check is counted beside; M 2 (= 596) OFF, the default and the boot value; M 3 (= 852) ON: the counted
        // check tests 16-byte granules and an eligible copy with a valid key writes only its delta. Bare `84` reads; any other M is
        // refused unchanged (st 11). The first SHADOW or ON allocates the memory HERE, on the verb thread; a failed allocation refuses
        // (st 12), OFF. Joins the continuous mid-arm guard like 42-83. It writes no register, no page table and nothing of Apple's.
        const uint32_t m = (uint32_t)(arg >> 8);
        const bool contRefused84 = n48_cm_cont_switch_refused(84u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        (void)navi48_cg84_switch(m, contRefused84 ? 1u : 0u, &st);
    } else if ((arg & 0xffull) == 85ull) {
        // build 0.0.530 (an internal design note, gfx_fs85.h): SOURCE FILLS. Censused at this build's base (ab336a80) in
        // src/, tests/ and tools/: no `(arg & 0xffull) == 85ull` selector, no `gfxneuter 85`, no SWITCH-GUARD:85 anywhere;
        // gfx_commit_test.cpp listed 85 as unclaimed (N48_C88_PS_ID's `85ull << 32` is an ndw, not a selector). `85 | M << 8`,
        // switch 37's shape: M 1 (= 341) ON, M 0xFF (= 65365) OFF, the default and the boot value; bare `85` reads; any other
        // M is refused unchanged (st 6). INERT unless 33 AND 35 are both ON (n48_fs85_active). Joins the continuous mid-arm
        // guard like 42-84: the windows' rules must not change under a standing continuous arm. It writes no register, no
        // page table and nothing of Apple's; it changes only which frames the fill-set's two POLICY rungs refuse.
        const uint32_t m = (uint32_t)(arg >> 8);
        int changed = 0;
        const bool contRefused85 = n48_cm_cont_switch_refused(85u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        if (m == 0u) {
            /* read only */
        } else if (contRefused85) {
            st = 6;
        } else if (m == 0xFFu) {
            gFs85.on = 0u; changed = 1;
        } else if (m == 1u) {
            gFs85.on = 1u; changed = 1;
        } else {
            st = 6;   /* an unknown M is refused and changes nothing */
        }
        HWLOG(N48_FS85_FMT, n48_fs85_state(&gFs, &gFs85),
              m == 0u ? "`gfxneuter 85` read it only, unchanged"
                      : contRefused85 ? "`gfxneuter 85` REFUSED - a continuous arm stands"
                      : (changed ? "`gfxneuter 85` CHANGED it" : "`gfxneuter 85` REFUSED it (unknown M), unchanged"),
              (unsigned long long)gFs85.twin_va, gFs85.twin_seq, gFs85.rnl,
              gFs85.rnl ? n48_cm_reason_name(gFs85.rnl_gate) : "none",
              gFs85.s3_n, (unsigned long long)gFs85.s3_va, gFs85.s3_seq,
              gFs85.ref_left, gFs85.ref_noretire, gFs85.ref_cap);
    } else if ((arg & 0xffull) == 86ull) {
        // build 0.0.531 ( lever 1; gfx_p86.h): THE PRESENT-TIME RETIREMENT RE-CHECK. Censused at this build's base
        // (96820b81) in src/, tests/ and tools/: no `(arg & 0xffull) == 86ull` selector, no `gfxneuter 86`, no SWITCH-GUARD:86
        // anywhere; gfx_commit_test.cpp listed 86 and 87 as unclaimed. `86 | M << 8`: M 1 (= 342) ON, M 2 (= 598) OFF, the default and
        // the boot value; bare `86` reads; any other M is refused unchanged (st 6). Joins the continuous mid-arm guard like 42-85.
        // Only meaningful while switch 73 is ON (the present asks nothing otherwise). It writes no register, no page table and
        // nothing of Apple's; ON it can only turn a held present of a spared, fence-retired P into a copy switch 73 would have made
        // at the next submission. Every report (any M) prints the re-check counters, the UNKNOWN split and the four wall-time lines.
        const uint32_t m = (uint32_t)((arg >> 8) & 0xffull);
        int changed = 0;
        const bool contRefused86 = n48_cm_cont_switch_refused(86u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        if (m == 0u) {
            /* read only */
        } else if (contRefused86) {
            st = 6;
        } else if (m == 1u) {
            __atomic_store_n(&gP86.on, (uint32_t)N48_P86_ON, __ATOMIC_RELEASE); changed = 1;
        } else if (m == 2u) {
            __atomic_store_n(&gP86.on, (uint32_t)N48_P86_OFF, __ATOMIC_RELEASE); changed = 1;
        } else {
            st = 6;   /* an unknown M is refused and changes nothing */
        }
        p86_report_line(m == 0u ? " - `gfxneuter 86` read it only, unchanged"
                        : contRefused86 ? " - `gfxneuter 86` REFUSED - a continuous arm stands"
                        : (changed ? " - `gfxneuter 86` CHANGED it" : " - `gfxneuter 86` REFUSED it (unknown M), unchanged"));
    } else if ((arg & 0xffull) == 87ull) {
        // build 0.0.531 item 4b ( lever 1; gfx_p87.h): THE TEXT-ELEMENT INSTRUMENT, READ-ONLY. Censused with 86 above.
        // `87 | M << 8` (M = bits 8..15): M 1 (= 343) ON, M 2 (= 599) OFF, the default and the boot value; bare `87` reads; M 3 GEOM
        // (the next dump's header fields in bits 16..63), M 4 DUMP (a VRAM range in bits 16..63, refused while a commit arm stands);
        // any other M is refused unchanged (st 6). ON/OFF join the continuous mid-arm guard; GEOM and DUMP are refused mid-arm by
        // their own rules (DUMP by n48_p87_dump_plan). Nothing here writes a register, a page table, VRAM or anything of Apple's.
        const uint32_t m = (uint32_t)((arg >> 8) & 0xffull);
        int changed = 0;
        const bool contRefused87 = n48_cm_cont_switch_refused(87u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        if (m == N48_P87_M_READ) {
            /* read only */
        } else if (contRefused87) {
            st = 6;
        } else if (m == N48_P87_M_ON) {
            if (__atomic_load_n(&gP87.on, __ATOMIC_ACQUIRE) != N48_P87_ON) n48_p87_arm_reset(&gP87);
            __atomic_store_n(&gP87.on, (uint32_t)N48_P87_ON, __ATOMIC_RELEASE); changed = 1;
        } else if (m == N48_P87_M_OFF) {
            __atomic_store_n(&gP87.on, (uint32_t)N48_P87_OFF, __ATOMIC_RELEASE); changed = 1;
        } else if (m == N48_P87_M_GEOM) {
            n48_p87_geom_set(&gP87, arg);
            HWLOG(N48_P87_GEOM_FMT, gP87.gw, gP87.gh, gP87.gbpp, gP87.gsw, gP87.gtag);
        } else if (m == N48_P87_M_DUMP) {
            if (p87_dump(arg) != N48_P87_D_OK) st = 6;
        } else {
            st = 6;   /* an unknown M is refused and changes nothing */
        }
        p87_report_line(m == N48_P87_M_READ ? " - `gfxneuter 87` read it only, unchanged"
                        : contRefused87 ? " - `gfxneuter 87` REFUSED - a continuous arm stands"
                        : changed ? " - `gfxneuter 87` CHANGED it"
                        : (m == N48_P87_M_GEOM || m == N48_P87_M_DUMP) ? " - `gfxneuter 87` readback (see the imgdump531 lines)"
                        : " - `gfxneuter 87` REFUSED it (unknown M), unchanged");
    } else if ((arg & 0xffull) == 88ull) {
        // build 0.0.533 (; an internal design note): SWITCH 88, THE RANGE-PRECISE HEAP-GENERATION JUDGE. Censused at
        // this build's base (b126ecd3) in src/, tests/ and tools/: no `(arg & 0xffull) == 88ull` selector, no `gfxneuter 88`, no
        // SWITCH-GUARD:88, no `gfxneuter 344`/`gfxneuter 600` (gfx_commit_test.cpp listed 88 as unclaimed; gfx_clock88.h's 88 is an
        // identity, not a switch). `88 | M << 8`: M 1 ON (= 344), M 2 OFF (= 600, the default and the boot value), bare `88` reads and
        // changes nothing, any other M is refused unchanged (st 11). Joins the continuous mid-arm guard like 42-87: changed only before
        // an arm. ON acts only in the start-up window (a continuous arm before CONTINUOUS START, latched per pass) and only while 62 is
        // ON: the heap-generation judge then refuses a moved generation only for a copy that could have touched the frame's programs.
        // It writes no register, no page table and nothing of Apple's, and never touches switch 72's PRE/LIVE state.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t f88 = gHg88On;
        const bool contRefused88 = n48_cm_cont_switch_refused(88u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed88 = 0;
        if (contRefused88) st = 5;
        else { changed88 = n48_ra_set(m, &f88); if (changed88) { gHg88On = f88; if (f88) gHg88Ever = 1u; } }
        if (!contRefused88 && !changed88 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        hg88_report_line(contRefused88 ? " - `gfxneuter 88` REFUSED: a continuous arm stands, unchanged"
                         : changed88 ? " - `gfxneuter 88` CHANGED BY THIS VERB"
                         : m != 0u ? " - `gfxneuter 88` REFUSED (unknown M), unchanged" : " - `gfxneuter 88` read only, unchanged");
    } else if ((arg & 0xffull) == 89ull) {
        // build 0.0.534 ( ranked item 1; fastcopy89.h): SWITCH 89, THE FULL VERIFY OF A FAST-COPY CHUNK BY AN
        // SDMA READ-BACK. Censused at this build's base (ef162dc5) in src/, tests/ and tools/: no `(arg & 0xffull) == 89ull` selector,
        // no `gfxneuter 89`, no SWITCH-GUARD:89, no `gfxneuter 345`/`gfxneuter 601` (gfx_commit_test.cpp listed 89 as unclaimed).
        // `89 | M << 8`: M 1 ON (= 345), M 2 OFF (= 601, the default and the boot value), M 3 SHADOW (= 857: the read-back AND today's
        // full MM verify, compared; the MM verify decides everything; 857 censused free at ef162dc5 by git grep), bare `89` reads and
        // changes nothing, any other M is refused unchanged (st 11). Joins the continuous mid-arm guard like 42-88: changed only before an arm. The first
        // ON binds the read-back buffer (its GART PTEs, once, on this verb thread) and runs its positive control; st 12 = set but not
        // usable (every FULL chunk keeps the MM verify). ON: a fast-copy chunk latched FULL is verified by an SDMA read-back of its
        // VRAM range into that buffer + a sampled MM cross-check (Navi48Bringup.cpp fc89_chunk). No register write of its own.
        const uint32_t m = (uint32_t)(arg >> 8);
        const bool contRefused89 = n48_cm_cont_switch_refused(89u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        uint32_t set89 = 0u;
        if (contRefused89) st = 5;
        else if (m == 1u || m == 2u || m == 3u) { set89 = navi48_fc89_set(m); if (set89) st = set89; }   // fastcopy89.h ON / OFF / SHADOW
        else if (m != 0u) st = 11;   // an unknown M: refused, unchanged
        navi48_fc89_report(contRefused89 ? " - `gfxneuter 89` REFUSED: a continuous arm stands, unchanged"
                           : (m == 1u || m == 2u || m == 3u)
                               ? (set89 == 9u ? " - `gfxneuter 89` ON REFUSED: its lock could not be allocated, unchanged"
                                  : set89 ? " - `gfxneuter 89` SET, but the read-back cannot run (see above)"
                                  : " - `gfxneuter 89` CHANGED BY THIS VERB")
                           : m != 0u ? " - `gfxneuter 89` REFUSED (unknown M), unchanged" : " - `gfxneuter 89` read only, unchanged");
    } else if ((arg & 0xffull) == 90ull) {
        // build 0.0.534 ( ranked item 2; gfx_ks90.h): SWITCH 90, THE EXPIRY CHECK DEFERS ON A BUSY gXdLock.
        // Censused at this build's base (ef162dc5) in src/, tests/ and tools/: no `(arg & 0xffull) == 90ull` selector, no `gfxneuter
        // 90`, no SWITCH-GUARD:90, no `gfxneuter 346`/`gfxneuter 602` (gfx_commit_test.cpp listed 90 as unclaimed). `90 | M << 8`: M 1
        // ON (= 346), M 2 OFF (= 602, the default and the boot value), bare `90` reads and changes nothing, any other M is refused
        // unchanged (st 11). Joins the continuous mid-arm guard like 42-89. Acts only with switch 65 ON (ks90_busy's comment above
        // ks_eop_at_expiry). It writes no register, no page table and nothing of Apple's.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t f90 = gKs90On;
        const bool contRefused90 = n48_cm_cont_switch_refused(90u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed90 = 0;
        if (contRefused90) st = 5;
        else { changed90 = n48_ra_set(m, &f90); if (changed90) gKs90On = f90; }
        if (!contRefused90 && !changed90 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        ks90_report_line(contRefused90 ? " - `gfxneuter 90` REFUSED: a continuous arm stands, unchanged"
                         : changed90 ? " - `gfxneuter 90` CHANGED BY THIS VERB"
                         : m != 0u ? " - `gfxneuter 90` REFUSED (unknown M), unchanged" : " - `gfxneuter 90` read only, unchanged");
    } else if ((arg & 0xffull) == 91ull) {
        // build 0.0.535 ( fix 1; xlat12_ib.h XLAT12_EXTRA_NCLEAR): SWITCH 91, THE ZERO FILL IN PLACE OF N. Censused
        // at this build's base (48740edf) in src/, tests/ and tools/: no `(arg & 0xffull) == 91ull` selector, no `gfxneuter 91`, no
        // SWITCH-GUARD:91, no `gfxneuter 347`/`gfxneuter 603` (gfx_commit_test.cpp listed 91 as unclaimed). `91 | M << 8`: M 1 ON
        // (= 347), M 2 OFF (= 603, the default and the boot value), bare `91` reads and changes nothing, any other M is refused
        // unchanged (st 11). Joins the continuous mid-arm guard like 42-90. Acts only with 57 ON (see gNclearOn). It writes no
        // register, no page table and nothing of Apple's.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t f91 = gNclearOn;
        const bool contRefused91 = n48_cm_cont_switch_refused(91u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed91 = 0;
        if (contRefused91) st = 5;
        else { changed91 = n48_ra_set(m, &f91); if (changed91) gNclearOn = f91; }
        if (!contRefused91 && !changed91 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        nclear_report_line(contRefused91 ? "`gfxneuter 91` REFUSED - a continuous arm stands, unchanged"
                           : changed91 ? "`gfxneuter 91` CHANGED BY THIS VERB"
                           : m != 0u ? "`gfxneuter 91` REFUSED (unknown M), unchanged" : "`gfxneuter 91` read only, unchanged");
    } else if ((arg & 0xffull) == 93ull) {
        // build 0.0.537 (; xlat12_ib.h XLAT12_EXTRA_PWS): SWITCH 93, APPLE'S CB/DB BARRIER GETS ITS WAIT BACK ON GFX12.
        // Censused at this build's base (12e011c7) in src/ and tools/: no `(arg & 0xffull) == 93ull` selector, no `gfxneuter 93`, no
        // SWITCH-GUARD:93, no `gfxneuter 349`/`gfxneuter 605`, no XLAT12_EXTRA_PWS (gfx_commit_test.cpp listed 93 as unclaimed).
        // `93 | M << 8`: M 1 ON (= 349), M 2 OFF (= 605, the default and the boot value), bare `93` reads and changes nothing, any
        // other M is refused unchanged (st 11). Joins the continuous mid-arm guard like 42-92. It writes no register, no page table
        // and nothing of Apple's.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t f93 = gPws93On;
        const bool contRefused93 = n48_cm_cont_switch_refused(93u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed93 = 0;
        if (contRefused93) st = 5;
        else { changed93 = n48_ra_set(m, &f93); if (changed93) __atomic_store_n(&gPws93On, f93, __ATOMIC_RELEASE); }
        if (!contRefused93 && !changed93 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        pws93_report_line(contRefused93 ? "`gfxneuter 93` REFUSED - a continuous arm stands, unchanged"
                          : changed93 ? "`gfxneuter 93` CHANGED BY THIS VERB"
                          : m != 0u ? "`gfxneuter 93` REFUSED (unknown M), unchanged" : "`gfxneuter 93` read only, unchanged");
    } else if ((arg & 0xffull) == 94ull) {
        // build 0.0.538 ( PLAN item 1; gfx_p94.h): SWITCH 94, PRESENT-TIME PROMOTION WITHOUT gXdLock. Censused at
        // this build's base (6af255a0) in src/ and tools/ by git grep: no `(arg & 0xffull) == 94ull` selector, no `gfxneuter 94`, no
        // SWITCH-GUARD:94, no `case 94u`, no `gfxneuter 350`/`gfxneuter 606` (gfx_commit_test.cpp listed 94 as unclaimed). `94 | M <<
        // 8`: M 1 ON (= 350), M 2 OFF (= 606, the default and the boot value), bare `94` reads and changes nothing, any other M is
        // refused unchanged (st 11). Joins the continuous mid-arm guard like 42-93. Only meaningful while switch 73 is ON. It writes
        // no register, no page table, nothing of Apple's and never the flight ring. Every report (any M) prints the step counters,
        // the per-second totals and the two present-time histograms.
        const uint32_t m = (uint32_t)(arg >> 8);
        const bool contRefused94 = n48_cm_cont_switch_refused(94u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed94 = 0;
        if (m == 0u) {
            /* read only */
        } else if (contRefused94) {
            st = 5;
        } else if (m == 1u) {
            __atomic_store_n(&gP94.on, (uint32_t)N48_P94_ON, __ATOMIC_RELEASE); changed94 = 1;
        } else if (m == 2u) {
            __atomic_store_n(&gP94.on, (uint32_t)N48_P94_OFF, __ATOMIC_RELEASE); changed94 = 1;
        } else {
            st = 11;   /* an unknown M is refused and changes nothing */
        }
        p94_report_line(m == 0u ? " - `gfxneuter 94` read only, unchanged"
                        : contRefused94 ? " - `gfxneuter 94` REFUSED - a continuous arm stands, unchanged"
                        : changed94 ? " - `gfxneuter 94` CHANGED BY THIS VERB" : " - `gfxneuter 94` REFUSED (unknown M), unchanged");
    } else if ((arg & 0xffull) == 95ull) {
        // build 0.0.538 ( PLAN item 2; gfx_p95.h): SWITCH 95, REPLAY A HELD PRESENT. Censused with 94 above: no
        // `(arg & 0xffull) == 95ull` selector, no `gfxneuter 95`, no SWITCH-GUARD:95, no `case 95u`, no `gfxneuter 351`/`gfxneuter
        // 607`. `95 | M << 8`: M 1 ON (= 351; turning it ON forgets every remembered present), M 2 OFF (= 607, the default and the
        // boot value), bare `95` reads and changes nothing, any other M is refused unchanged (st 11). Joins the continuous mid-arm
        // guard like 42-94. Only meaningful while switch 73 is ON. It writes no register, no page table and nothing of Apple's; ON
        // it can only copy a remembered plane whose P switch 73 already holds COMMITTED, through the unchanged copy path.
        const uint32_t m = (uint32_t)(arg >> 8);
        const bool contRefused95 = n48_cm_cont_switch_refused(95u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed95 = 0;
        if (m == 0u) {
            /* read only */
        } else if (contRefused95) {
            st = 5;
        } else if (m == 1u) {
            if (__atomic_load_n(&gP95.on, __ATOMIC_ACQUIRE) != N48_P95_ON) n48_p95_reset_table(&gP95);
            __atomic_store_n(&gP95.on, (uint32_t)N48_P95_ON, __ATOMIC_RELEASE); changed95 = 1;
        } else if (m == 2u) {
            __atomic_store_n(&gP95.on, (uint32_t)N48_P95_OFF, __ATOMIC_RELEASE); changed95 = 1;
        } else {
            st = 11;   /* an unknown M is refused and changes nothing */
        }
        p95_report_line(m == 0u ? " - `gfxneuter 95` read only, unchanged"
                        : contRefused95 ? " - `gfxneuter 95` REFUSED - a continuous arm stands, unchanged"
                        : changed95 ? " - `gfxneuter 95` CHANGED BY THIS VERB" : " - `gfxneuter 95` REFUSED (unknown M), unchanged");
    } else if ((arg & 0xffull) == 97ull) {
        // build 0.0.540 item 5 (xlat12_ib.h XLAT12_EXTRA_TBLCACHE): SWITCH 97, THE VERIFIER'S TABLE CACHE. Censused at this build's
        // base (71f805d8) in src/, tests/ and tools/ by git grep: no `(arg & 0xffull) == 97ull` selector, no `gfxneuter 97`, no
        // SWITCH-GUARD:97, no `case 97u`, no `gfxneuter 353`/`gfxneuter 609`, no XLAT12_EXTRA_TBLCACHE (gfx_commit_test.cpp listed
        // 97 as unclaimed; 96 is perf540, this build). `97 | M << 8`: M 1 ON (= 353), M 2 OFF (= 609, the default and the boot
        // value), bare `97` reads and changes nothing, any other M is refused unchanged (st 11). Joins the continuous mid-arm guard
        // like 42-96. It writes no register, no page table and nothing of Apple's.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t f97 = gTc97On;
        const bool contRefused97 = n48_cm_cont_switch_refused(97u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed97 = 0;
        if (contRefused97) st = 5;
        else { changed97 = n48_ra_set(m, &f97); if (changed97) __atomic_store_n(&gTc97On, f97, __ATOMIC_RELEASE); }
        if (!contRefused97 && !changed97 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        tc97_report_line(contRefused97 ? " - `gfxneuter 97` REFUSED - a continuous arm stands, unchanged"
                         : changed97 ? " - `gfxneuter 97` CHANGED BY THIS VERB"
                         : m != 0u ? " - `gfxneuter 97` REFUSED (unknown M), unchanged" : " - `gfxneuter 97` read only, unchanged");
    } else if ((arg & 0xffull) == 100ull) {
        // build 0.0.543 item A ( ranked change A; gfx_hm100.h): SWITCH 100, THE PER-CALL HOST-PAGE MAP CACHE. Censused at
        // this build's base (1b947c2c) in src/, tests/ and tools/ by git grep: no `(arg & 0xffull) == 100ull` selector, no `case 100u`,
        // no SWITCH-GUARD:100, no `gfxneuter 100`/`356`/`612`/`868`, no hostmap100/hm100 (gfx_commit_test.cpp listed 100 as unclaimed;
        // 0.0.542 claimed no switch). `100 | M << 8`: M 1 ON (= 356), M 2 OFF (= 612, the default and the boot value), M 3 SHADOW
        // (= 868), bare `100` reads and changes nothing, any other M is refused unchanged (st 11). Joins the continuous mid-arm guard.
        // Setting any M resets the counters. It writes no register, no page table and nothing of Apple's. This verb is gHm100Mode's
        // only writer; a call's scope latches the mode at its open.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t f100 = __atomic_load_n(&gHm100Mode, __ATOMIC_RELAXED);
        const bool contRefused100 = n48_cm_cont_switch_refused(100u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed100 = 0;
        if (m == 0u) {
            /* read only */
        } else if (contRefused100) {
            st = 5;
        } else if ((changed100 = n48_hm_set(m, &f100)) != 0) {
            __atomic_store_n(&gHm100Mode, f100, __ATOMIC_RELEASE);
            n48_hm_reset(&gHm);
            gHmArmSnapValid = 0u;
        } else {
            st = 11;   /* an unknown M is refused and changes nothing */
        }
        hm100_report_line(m == 0u ? " - `gfxneuter 100` read only, unchanged"
                          : contRefused100 ? " - `gfxneuter 100` REFUSED - a continuous arm stands, unchanged"
                          : changed100 ? " - `gfxneuter 100` CHANGED BY THIS VERB (counters reset)" : " - `gfxneuter 100` REFUSED (unknown M), unchanged");
    } else if ((arg & 0xffull) == 101ull) {
        // build 0.0.543 item B ( B, "98 v2 step 1"; gfx_wc98.h n48_wc_attr): SWITCH 101, THE WALK-CACHE INSTABILITY
        // CENSUS. Censused at this build's base (1b947c2c) as 100 was: no `(arg & 0xffull) == 101ull`, no `case 101u`, no
        // SWITCH-GUARD:101, no `gfxneuter 101`/`357`/`613`. `101 | M << 8`: M 1 ON (= 357), M 2 OFF (= 613, the default and the boot
        // value), bare `101` reads, any other M is refused unchanged (st 11). Joins the continuous mid-arm guard. Setting any M
        // resets the census counters. NO BEHAVIOUR CHANGE: it attributes the unstable walks switch 98 already counts (98 must be ON or
        // SHADOW for any walk to be scoped at all); the cache's answers and stores are untouched. This verb is gWc.census's only writer.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t f101 = __atomic_load_n(&gWc.census, __ATOMIC_RELAXED);
        const bool contRefused101 = n48_cm_cont_switch_refused(101u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed101 = 0;
        if (m == 0u) {
            /* read only */
        } else if (contRefused101) {
            st = 5;
        } else if ((changed101 = n48_wc_cen_set(m, &f101)) != 0) {
            __atomic_store_n(&gWc.census, f101, __ATOMIC_RELEASE);
            gWc.cen = n48_wc_cen {};
            gWcCenSnap = n48_wc_cen {};
        } else {
            st = 11;   /* an unknown M is refused and changes nothing */
        }
        HWLOG(N48_WC_CEN_FMT, N48_WC_CEN_ARGS(__atomic_load_n(&gWc.census, __ATOMIC_RELAXED),
                                               m == 0u ? " - `gfxneuter 101` read only, unchanged"
                                               : contRefused101 ? " - `gfxneuter 101` REFUSED - a continuous arm stands, unchanged"
                                               : changed101 ? " - `gfxneuter 101` CHANGED BY THIS VERB (counters reset)"
                                               : " - `gfxneuter 101` REFUSED (unknown M), unchanged", &gWc.cen));
        HWLOG(N48_WC_CEN_FMT2, N48_WC_CEN_ARGS2(&gWc.cen, &gN48WcGen));
    } else if ((arg & 0xffull) == 102ull) {
        // build 0.0.543 item D (a policy decision: "about 4,000 frames / 120 seconds"; gfx_commit.h
        // n48_cm_sw102_decode): SWITCH 102, THE LONGER CONTINUOUS N/T. Censused at this build's base (1b947c2c) in src/, tests/ and
        // tools/ by git grep: no `(arg & 0xffull) == 102ull` selector, no `case 102u`, no SWITCH-GUARD:102, no `gfxneuter 102`
        // (gfx_commit_test.cpp listed 100 and 101 as unclaimed; 0.0.542 claimed no switch). `102 | N << 8 | T << 20`: N 1..4000,
        // T 1..1200 x 100 ms; N 0xFFF clears; both 0 reads. It sets the SAME request switch 41 sets (read only at the next arm,
        // `gfxneuter 4 | 1 << 8`) plus gXdContExt, and changes nothing about how any frame is judged until that arm. Joins the
        // continuous mid-arm guard (a read stays allowed). It writes no register, no page table and nothing of Apple's.
        const n48_cm_sw41 d102 = n48_cm_sw102_decode(arg);
        const bool isRead102 = d102.action == N48_CM_SW41_READ;
        const bool contRefused102 = n48_cm_cont_switch_refused(102u, isRead102 ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        uint32_t refused = 0u, changed = 0u;
        if (isRead102) {
            /* read only */
        } else if (contRefused102) {
            refused = 2u; st = 5;
        } else if (d102.action == N48_CM_SW41_CLEAR) {
            gXdContN = 0u; gXdContT = 0u; gXdContTUnit100 = 0u; gXdContTUs = 0ull; gXdContExt = 0u; changed = 1u;
        } else if (d102.action == N48_CM_SW41_SET) {
            gXdContN = d102.n; gXdContT = d102.t; gXdContTUnit100 = 1u; gXdContTUs = d102.t_us; gXdContExt = 1u; changed = 1u;
        } else {
            refused = 1u; st = 5;
        }
        const uint64_t tUs102 = gXdContTUs;
        HWLOG(N48_CM_SW102_FMT, gXdContN, gXdContT, gXdContTUnit100 ? "100" : "10",
              (unsigned long long)(tUs102 / 1000000ull), (unsigned long long)((tUs102 / 1000ull) % 1000ull),
              (unsigned long long)tUs102, gXdContN ? (gXdContExt ? 102u : 41u) : 0u,
              refused == 2u ? " *** REFUSED: a continuous arm stands, UNCHANGED ***"
              : refused ? " *** REFUSED: N or T is out of range (0, past its ceiling, or a bit above 30 set), UNCHANGED ***"
              : (changed ? " - CHANGED BY THIS VERB" : " (read only, unchanged)"),
              gXdContN ? "" : " - a continuous arm is NOT requested",
              N48_CM_CONT_N_MAX_EXT, N48_CM_SW102_T_MAX, (unsigned long long)(N48_CM_CONT_T_MAX_US_EXT / 1000000ull),
              N48_CM_CONT_N_MAX, (unsigned long long)(N48_CM_CONT_T_MAX_US / 1000000ull));
    } else if ((arg & 0xffull) == 103ull) {
        // build 0.0.544 ( ranked item (1); gfx_stale103.h): SWITCH 103, THE STALE-INPUT GATE AND THE INTERACTION
        // INSTRUMENTS. Censused at this build's base (93845f86) in src/, tests/ and tools/ by git grep: no `(arg & 0xffull) ==
        // 103ull` selector, no `case 103u`, no SWITCH-GUARD:103, no `gfxneuter 103`/`359`/`615`/`871`, no stale103/st103
        // (gfx_commit_test.cpp listed 103 and 104 as unclaimed). `103 | M << 8`: M 1 ON (= 359), M 2 OFF (= 615, the default and
        // the boot value), M 3 SHADOW (= 871), bare `103` reads; M 4 / M 5 box A / B (`| x0 << 12 | y0 << 24 | x1 << 36 | y1 << 48`),
        // M 6 the re-opened window (`| S << 12`, S 0..1200 seconds after START, 0 cancels); anything else is refused unchanged
        // (st 11). Joins the continuous mid-arm guard (a read stays allowed). Setting M 1-3 resets the counters and the table. It
        // writes no register, no page table and nothing of Apple's. This verb is gSt103Mode's, the boxes' and the window's only writer.
        const n48_st_arg d103 = n48_st_decode(arg);
        const uint32_t m = d103.m;
        const bool contRefused103 = n48_cm_cont_switch_refused(103u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        const char *how103 = " - `gfxneuter 103` read only, unchanged";
        if (m == 0u && d103.ok) {
            /* read only */
        } else if (contRefused103) {
            st = 5; how103 = " - `gfxneuter 103` REFUSED - a continuous arm stands, unchanged";
        } else if (!d103.ok) {
            st = 11; how103 = " - `gfxneuter 103` REFUSED (unknown M or a bad payload), unchanged";
        } else if (n48_ad_verb_refuses_103(m == N48_ST_M_ON ? 1u : 0u, ad112_mode())) {
            // build 0.0.554 (switch 112): 103 ON is the inverse policy of admit-stale; the two refuse each other
            st = 9; how103 = " - `gfxneuter 103` REFUSED - switch 112 is ON (112 ON and 103 ON refuse each other), unchanged";
        } else if (m == N48_ST_M_ON || m == N48_ST_M_OFF || m == N48_ST_M_SHADOW) {
            __atomic_store_n(&gSt103Mode, m, __ATOMIC_RELEASE);
            gSt103C = n48_st_ctr {};
            gSt103Tab.arm = 0ull;   // the next armed frame re-scopes (empties) the table
            gSt103Sim.arm = 0ull;   // build 0.0.545: and the simulated-ON table with it
            how103 = " - `gfxneuter 103` CHANGED BY THIS VERB (counters and table reset)";
        } else if (m == N48_ST_M_BOX_A || m == N48_ST_M_BOX_B) {
            n48_st_box &bx = m == N48_ST_M_BOX_A ? gSt103BoxA : gSt103BoxB;
            bx.x0 = d103.x0; bx.y0 = d103.y0; bx.x1 = d103.x1; bx.y1 = d103.y1;
            how103 = m == N48_ST_M_BOX_A ? " - `gfxneuter 103` box A SET BY THIS VERB" : " - `gfxneuter 103` box B SET BY THIS VERB";
        } else {
            gSt103Win.secs = d103.secs;
            how103 = d103.secs ? " - `gfxneuter 103` re-open window SET BY THIS VERB" : " - `gfxneuter 103` re-open window CLEARED";
        }
        st103_report(how103);
    } else if ((arg & 0xffull) == 98ull) {
        // build 0.0.541 ( item 2; gfx_wc98.h): SWITCH 98, THE PROVENANCE-ASK WALK CACHE. Censused at this
        // build's base (2c91d368) in src/ and tools/ by git grep: no `(arg & 0xffull) == 98ull` selector, no `gfxneuter 98`, no
        // SWITCH-GUARD:98, no `case 98u`, no `gfxneuter 354`/`gfxneuter 610`/`gfxneuter 866`, no walkcache98/wc98
        // (gfx_commit_test.cpp listed 98 as unclaimed). `98 | M << 8`: M 1 ON (= 354), M 2 OFF (= 610, the default and the boot
        // value), M 3 SHADOW (= 866), bare `98` reads and changes nothing, any other M is refused unchanged (st 11). Joins the
        // continuous mid-arm guard like 42-97. Setting any M resets the counters. It writes no register, no page table and nothing
        // of Apple's. This verb is gWc98Mode's only writer.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t f98 = __atomic_load_n(&gWc98Mode, __ATOMIC_RELAXED);
        const bool contRefused98 = n48_cm_cont_switch_refused(98u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed98 = 0;
        if (m == 0u) {
            /* read only */
        } else if (contRefused98) {
            st = 5;
        } else if ((changed98 = n48_wc_set(m, &f98)) != 0) {
            __atomic_store_n(&gWc98Mode, f98, __ATOMIC_RELEASE);
            n48_wc_reset(&gWc);
            gWcArmSnapValid = 0u;
        } else {
            st = 11;   /* an unknown M is refused and changes nothing */
        }
        wc98_report_line(m == 0u ? " - `gfxneuter 98` read only, unchanged"
                         : contRefused98 ? " - `gfxneuter 98` REFUSED - a continuous arm stands, unchanged"
                         : changed98 ? " - `gfxneuter 98` CHANGED BY THIS VERB (counters reset)" : " - `gfxneuter 98` REFUSED (unknown M), unchanged");
    } else if ((arg & 0xffull) == 99ull) {
        // build 0.0.541 item 6 (; gfx_wo99.h, gfx_dep.h n48_dep_wo_relaxable): SWITCH 99, THE WITNESS-OVERFLOW
        // RELAXATION. Censused at this build's base (2c91d368) in src/ and tools/ by git grep: no `(arg & 0xffull) == 99ull`
        // selector, no `gfxneuter 99`, no SWITCH-GUARD:99, no `case 99u`, no `gfxneuter 355`/`gfxneuter 611`/`gfxneuter 867`, no wo99
        // (gfx_commit_test.cpp listed 99 as unclaimed; 98 is this build's walk cache). `99 | M << 8`: M 1 ON (= 355), M 2 OFF
        // (= 611, the default and the boot value), M 3 SHADOW (= 867), bare `99` reads and changes nothing, any other M is refused
        // unchanged (st 11). Joins the continuous mid-arm guard like 42-98. Setting any M resets the counters. It writes no
        // register, no page table and nothing of Apple's. This verb is gWo99Mode's only writer.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t f99 = __atomic_load_n(&gWo99Mode, __ATOMIC_RELAXED);
        const bool contRefused99 = n48_cm_cont_switch_refused(99u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed99 = 0;
        if (m == 0u) {
            /* read only */
        } else if (contRefused99) {
            st = 5;
        } else if ((changed99 = n48_wo_set(m, &f99)) != 0) {
            __atomic_store_n(&gWo99Mode, f99, __ATOMIC_RELEASE);
            gWoS = n48_wo_st {};
            gWoArmSnapValid = 0u;
        } else {
            st = 11;   /* an unknown M is refused and changes nothing */
        }
        HWLOG(N48_WO_FMT, N48_WO_ARGS(__atomic_load_n(&gWo99Mode, __ATOMIC_RELAXED),
                                      m == 0u ? " - `gfxneuter 99` read only, unchanged"
                                      : contRefused99 ? " - `gfxneuter 99` REFUSED - a continuous arm stands, unchanged"
                                      : changed99 ? " - `gfxneuter 99` CHANGED BY THIS VERB (counters reset)"
                                      : " - `gfxneuter 99` REFUSED (unknown M), unchanged", &gWoS));
    } else if ((arg & 0xffull) == 96ull) {
        // build 0.0.540 (-T11; gfx_perf540.h): SWITCH 96, perf540 - THE INSTRUMENT BUILD. Censused at this build's
        // base (71f805d8) in src/, tests/ and tools/ by git grep: no `(arg & 0xffull) == 96ull` selector, no `gfxneuter 96`, no
        // SWITCH-GUARD:96, no `case 96u`, no `gfxneuter 352`/`gfxneuter 608`, no `perf540` (gfx_commit_test.cpp listed 96 as
        // unclaimed). `96 | M << 8`: M 1 ON (= 352), M 2 OFF (= 608, the default and the boot value), bare `96` reads and changes
        // nothing, any other M is refused unchanged (st 11). Joins the continuous mid-arm guard like 42-95, so it is constant for an
        // arm (the START snapshot and the STOP deltas describe one setting). LOG-ONLY: it writes no register, no page table and
        // nothing of Apple's, and no rule reads what it counts. This verb is gN48Pf540On's only writer.
        const uint32_t m = (uint32_t)(arg >> 8);
        const bool contRefused96 = n48_cm_cont_switch_refused(96u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed96 = 0;
        if (m == 0u) {
            /* read only */
        } else if (contRefused96) {
            st = 5;
        } else if (m == 1u) {
            __atomic_store_n(&gN48Pf540On, (uint32_t)N48_PF_ON, __ATOMIC_RELEASE); changed96 = 1;
        } else if (m == 2u) {
            __atomic_store_n(&gN48Pf540On, (uint32_t)N48_PF_OFF, __ATOMIC_RELEASE); changed96 = 1;
        } else {
            st = 11;   /* an unknown M is refused and changes nothing */
        }
        pf_report_line(m == 0u ? " - `gfxneuter 96` read only, unchanged"
                       : contRefused96 ? " - `gfxneuter 96` REFUSED - a continuous arm stands, unchanged"
                       : changed96 ? " - `gfxneuter 96` CHANGED BY THIS VERB" : " - `gfxneuter 96` REFUSED (unknown M), unchanged");
    } else if ((arg & 0xffull) == 104ull) {
        // build 0.0.547 items 1-2 ( fix (1); gfx_r5win104.h): SWITCH 104, THE R5' BLIND WINDOW. Censused at this build's
        // base (42e66725) in src/, tests/ and tools/ by git grep: no `(arg & 0xffull) == 104ull` selector (the highest was 103), no
        // `case 104u`, no SWITCH-GUARD:104, no `gfxneuter 104`/`360`/`616`/`872`, no r5win (gfx_commit_test.cpp listed 104 as unclaimed).
        // `104 | M << 8 | K << 12`: M 1 ON (= 360), M 2 OFF (= 616, the default and the boot value), M 3 SHADOW (= 872); K 1..1024 judged
        // frames (0: 32). Bare `104` reads; anything else is refused unchanged (st 11). Joins the continuous mid-arm guard. Setting M
        // resets the counters. It writes no register, no page table and nothing of Apple's. This verb is gR5wMode's and gR5wK's only writer.
        const n48_r5w_arg a104 = n48_r5w_decode(arg);
        const bool contRefused104 = n48_cm_cont_switch_refused(104u, a104.m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        const char *how104 = " - `gfxneuter 104` read only, unchanged";
        if (!a104.ok) { st = 11; how104 = " - `gfxneuter 104` REFUSED (unknown M, K out of 1..1024, or a stray bit), unchanged"; }
        else if (a104.m == 0u) { /* read only */ }
        else if (contRefused104) { st = 5; how104 = " - `gfxneuter 104` REFUSED - a continuous arm stands, unchanged"; }
        else {
            __atomic_store_n(&gR5wK, a104.k, __ATOMIC_RELEASE);
            __atomic_store_n(&gR5wMode, a104.m, __ATOMIC_RELEASE);
            gR5wS = n48_r5w_st {};
            how104 = " - `gfxneuter 104` CHANGED BY THIS VERB (counters reset)";
        }
        r5w_report(how104);
    } else if ((arg & 0xffull) == 106ull) {
        // build 0.0.548 (; gfx_fillset.h n48_fs_learn): SWITCH 106, "fslearn", HOW SWITCH 33's FILL SET PICKS ITS MEMBERS.
        // Censused at this build's base (01131813) in src/, tests/ and tools/ by git grep: no `(arg & 0xffull) == 106ull` selector, no
        // `case 106u`, no SWITCH-GUARD:106, no `gfxneuter 106`/`362`/`618`/`874` (gfx_commit_test.cpp listed 106 as unclaimed). A switch of
        // its own, not a new M of 33, because the run kit already sends 33 ON (289) and refuses a switch set twice. `106 | M << 8`:
        // M 1 LEARNED (= 362: the members are learned per arm from the arm's own frames), M 2 OFF = TABLED (= 618, the default and the
        // boot value: 33's console-size table, 0.0.547's rule), M 3 SHADOW (= 874: learned beside the table, nothing the step or the gate
        // reads changes), bare `106` reads; any other M is refused unchanged (st 11). With 33 OFF it does nothing (the learner runs only
        // for a frame 33 steps). MID-ARM GUARDED: joins the continuous guard, and a change is also refused while an arm scope stands
        // (gFs.opened: a one-shot arm's window). It writes no register, no page table and nothing of Apple's. This verb is gFsL.mode's
        // only writer.
        const uint32_t m = (uint32_t)(arg >> 8);
        const uint32_t want = m == 1u ? (uint32_t)N48_FS_MODE_LEARNED : m == 2u ? (uint32_t)N48_FS_MODE_TABLED
                            : m == 3u ? (uint32_t)N48_FS_MODE_SHADOW : (uint32_t)N48_FS_MODES;
        const bool contRefused106 = n48_cm_cont_switch_refused(106u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        const bool scopeRefused106 = m != 0u && gFs.opened != 0u;
        int changed106 = 0;
        if (m == 0u) {
            /* read only */
        } else if (contRefused106 || scopeRefused106) {
            st = 5;
        } else if (want < N48_FS_MODES) {
            gFsL.mode = want; changed106 = 1;
        } else {
            st = 11;   /* an unknown M is refused and changes nothing */
        }
        HWLOG(N48_FSL_MODE_FMT, n48_fs_mode_name(gFsL.mode), gFs.on ? "ON" : "OFF - 106 does nothing",
              m == 0u ? "`gfxneuter 106` read only, unchanged"
              : (contRefused106 || scopeRefused106) ? "`gfxneuter 106` REFUSED - an arm stands, unchanged"
              : changed106 ? "`gfxneuter 106` CHANGED BY THIS VERB" : "`gfxneuter 106` REFUSED (unknown M), unchanged");
    } else if ((arg & 0xffull) == 107ull) {
        // build 0.0.550 ( PLAN step 1; gfx_lut107.h): SWITCH 107, "lutretry". Censused at this build's base (b22035dc)
        // in src/, tests/ and tools/ of the worktree and main by git grep: no `(arg & 0xffull) == 107ull` selector, no `case 107u`, no
        // SWITCH-GUARD:107, no `gfxneuter 107`/`363`/`619`/`875` (gfx_commit_test.cpp listed 107 as unclaimed). `107 | M << 8`: M 1 ON
        // (= 363), M 2 OFF (= 619, the default and the boot value), M 3 SHADOW (= 875), bare `107` reads; any other M is refused
        // unchanged (st 11). MID-ARM GUARDED: joins the continuous guard, and a change is also refused while any arm stands
        // (hw_cm_armed). Setting M resets the counters. Inert while switch 32 is OFF (the learn site and the gate's LUT rung are 32's).
        // It writes no register, no page table and nothing of Apple's. This verb is gLr107Mode's only writer.
        const uint32_t m = (uint32_t)(arg >> 8);
        const uint32_t want = n48_lr_mode_of_m(m);
        const bool contRefused107 = n48_cm_cont_switch_refused(107u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        const bool armRefused107 = m != 0u && hw_cm_armed() != 0u;
        const char *how107 = " - `gfxneuter 107` read only, unchanged";
        if (m == 0u) {
            /* read only */
        } else if (contRefused107 || armRefused107) {
            st = 5; how107 = " - `gfxneuter 107` REFUSED - an arm stands, unchanged";
        } else if (want < N48_LR_MODES) {
            __atomic_store_n(&gLr107Mode, want, __ATOMIC_RELEASE);
            gLr = {};
            how107 = " - `gfxneuter 107` CHANGED BY THIS VERB (counters reset)";
        } else {
            st = 11; how107 = " - `gfxneuter 107` REFUSED (unknown M), unchanged";
        }
        lr107_report_line(how107);
    } else if ((arg & 0xffull) == 108ull) {
        // build 0.0.550 ( PLAN step 1; gfx_cgw108.h): SWITCH 108, "cgwait". Censused with 107 (no `== 108ull`, no
        // `case 108u`, no SWITCH-GUARD:108, no `gfxneuter 108`/`364`/`620`; gfx_commit_test.cpp listed 108 as unclaimed). `108 | M << 8`:
        // M 1 ON (= 364), M 2 OFF (= 620, the default and the boot value), bare `108` reads; any other M (SHADOW included: 78 already
        // counts what ON would take on) is refused unchanged (st 11). MID-ARM GUARDED like 107. Setting M resets the counters. It writes
        // no register, no page table and nothing of Apple's. This verb is gCgw108Mode's only writer.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t f108 = __atomic_load_n(&gCgw108Mode, __ATOMIC_RELAXED);
        const bool contRefused108 = n48_cm_cont_switch_refused(108u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        const bool armRefused108 = m != 0u && hw_cm_armed() != 0u;
        const char *how108 = " - `gfxneuter 108` read only, unchanged";
        if (m == 0u) {
            /* read only */
        } else if (contRefused108 || armRefused108) {
            st = 5; how108 = " - `gfxneuter 108` REFUSED - an arm stands, unchanged";
        } else if (n48_cgw_set(m, &f108)) {
            __atomic_store_n(&gCgw108Mode, f108, __ATOMIC_RELEASE);
            gCgw = n48_cgw_stats {};
            how108 = " - `gfxneuter 108` CHANGED BY THIS VERB (counters reset)";
        } else {
            st = 11; how108 = " - `gfxneuter 108` REFUSED (unknown M), unchanged";
        }
        HWLOG(N48_CGW_FMT, __atomic_load_n(&gCgw108Mode, __ATOMIC_RELAXED) == N48_CGW_ON ? "ON" : "OFF (default)",
              gCgRedoOn ? "ON" : "OFF", navi48_mm_prio_switch(0u) ? "ON" : "OFF", how108);
        HWLOG(N48_CGW_FMT2, (unsigned long long)gCgw.released, (unsigned long long)gCgw.clear, (unsigned long long)gCgw.timeouts,
              (unsigned long long)gCgw.waitUsMax, (unsigned long long)gCgw.waitUs, (uint32_t)N48_CG_REDO_WAIT_US,
              (unsigned long long)gCgw.redone, (unsigned long long)gCgw.thenOk, (unsigned long long)gCgw.thenRefused);
    } else if ((arg & 0xffull) == 109ull) {
        // build 0.0.552 ( PLAN (3); gfx_bb552.h, ws_resprov.h n48_rp_record_x): SWITCH 109, "rp109", THE RESPROV TABLE'S
        // CAPACITY. Censused at this build's base (72095986) in src/, tests/ and tools/ of the worktree and main by git grep: no `(arg &
        // 0xffull) == 109ull` selector, no `case 109u`, no SWITCH-GUARD:109, no `gfxneuter 109`/`365`/`621`/`877` (gfx_commit_test.cpp
        // listed 109 as unclaimed). `109 | M << 8`: M 1 ON (= 365), M 2 OFF (= 621, the default and the boot value), M 3 SHADOW (= 877),
        // bare `109` reads; any other M is refused unchanged (st 11). MID-ARM GUARDED: joins the continuous guard, and a change is also
        // refused while any arm stands (hw_cm_armed). Setting M resets the FULL-line cap. It writes no register, no page table and
        // nothing of Apple's; it never changes what a record must prove. This verb is gRp109Mode's only writer.
        const uint32_t m = (uint32_t)(arg >> 8);
        const uint32_t want = n48_bb_mode_of_m(m);
        const bool contRefused109 = n48_cm_cont_switch_refused(109u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        const bool armRefused109 = m != 0u && hw_cm_armed() != 0u;
        const char *how109 = " - `gfxneuter 109` read only, unchanged";
        if (m == 0u) {
            /* read only */
        } else if (contRefused109 || armRefused109) {
            st = 5; how109 = " - `gfxneuter 109` REFUSED - an arm stands, unchanged";
        } else if (want < N48_BB_MODES) {
            __atomic_store_n(&gRp109Mode, want, __ATOMIC_RELEASE);
            gRp109Lines = 0u;
            how109 = " - `gfxneuter 109` CHANGED BY THIS VERB";
        } else {
            st = 11; how109 = " - `gfxneuter 109` REFUSED (unknown M), unchanged";
        }
        const uint32_t mode109 = rp109_mode();
        HWLOG(N48_RP109_FMT, n48_bb_mode_name(mode109), how109, gXdRp.n, mode109 == N48_BB_ON ? N48_RP_CAP_ON : N48_RP_CAP_OFF,
              N48_RP_MAX, (unsigned long long)gXdRp.recorded, (unsigned long long)gXdRp.refused[N48_RP_REC_FULL], gRp109Lines,
              (unsigned long long)gXdRp.evicted, (unsigned long long)gXdRp.fullOnWould);
    } else if ((arg & 0xffull) == 110ull) {
        // build 0.0.552 ( PLAN (2); gfx_bb552.h, xlat12_ib.h XLAT12_DE_CLASS_AN): SWITCH 110, "an110", THE AN ROW.
        // Censused with 109 (no `== 110ull`, no `case 110u`, no SWITCH-GUARD:110, no `gfxneuter 110`/`366`/`622`/`878`;
        // gfx_commit_test.cpp listed 110 as unclaimed). `110 | M << 8`: M 1 ON (= 366), M 2 OFF (= 622, the default and the boot value),
        // M 3 SHADOW (= 878), bare `110` reads; any other M is refused unchanged (st 11). MID-ARM GUARDED like 109. Setting M resets
        // the counters. INERT while 66 or 60 is OFF (it rides 66's flag). It writes no register, no page table and nothing of Apple's.
        // This verb is gAn110Mode's only writer.
        const uint32_t m = (uint32_t)(arg >> 8);
        const uint32_t want = n48_bb_mode_of_m(m);
        const bool contRefused110 = n48_cm_cont_switch_refused(110u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        const bool armRefused110 = m != 0u && hw_cm_armed() != 0u;
        const char *how110 = " - `gfxneuter 110` read only, unchanged";
        if (m == 0u) {
            /* read only */
        } else if (contRefused110 || armRefused110) {
            st = 5; how110 = " - `gfxneuter 110` REFUSED - an arm stands, unchanged";
        } else if (n48_ad_verb_refuses_110(want == N48_BB_ON ? 1u : 0u, ad112_mode())) {
            // build 0.0.555 (switch 112; ADMIT-STALE-112.md section 2): 110 ON elides AN before the table step; the two refuse each other
            st = 9; how110 = " - `gfxneuter 110` REFUSED - switch 112 is ON (112 ON and 110 ON refuse each other), unchanged";
        } else if (want < N48_BB_MODES) {
            __atomic_store_n(&gAn110Mode, want, __ATOMIC_RELEASE);
            gAn110S = {};
            how110 = " - `gfxneuter 110` CHANGED BY THIS VERB (counters reset)";
        } else {
            st = 11; how110 = " - `gfxneuter 110` REFUSED (unknown M), unchanged";
        }
        HWLOG(N48_AN110_FMT, n48_bb_mode_name(an110_mode()),
              ((gDrawElideOn & 0x7u) && gDccStripOn) ? "" : " - INERT: switch 66 or 60 is OFF", how110,
              (unsigned long long)gAn110S.segs, (unsigned long long)gAn110S.seen, (unsigned long long)gAn110S.elided,
              (unsigned long long)gAn110S.would, (unsigned long long)gAn110S.refWs, (unsigned long long)gAn110S.refCap,
              (unsigned long long)de515_an_committed());
    } else if ((arg & 0xffull) == 112ull) {
        // build 0.0.554 (; gfx_admit112.h, an internal design note): SWITCH 112, "admit112", ADMIT STALE. Censused at
        // this build's base (bb4360a2) in src/, tests/ and tools/ of the worktree and main by grep: no `(arg & 0xffull) == 112ull` selector, no
        // `case 112u`, no SWITCH-GUARD:112, no `gfxneuter 112`/`368`/`624`/`880` (gfx_commit_test.cpp listed 112 as unclaimed). `112 | M << 8`:
        // M 1 ON (= 368), M 2 OFF (= 624, the default and the boot value), M 3 SHADOW (= 880), bare `112` reads; any other M is refused
        // unchanged (st 11). MID-ARM GUARDED: joins the continuous guard, and a change is also refused while any arm stands (hw_cm_armed).
        // 112 ON is refused while 103 is ON (st 9), and 103 ON while 112 is ON; 0.0.555: the same with 110 (ON each way, st 9). INERT unless 10, 11, 18, 21 and 45 are all ON. Setting M
        // resets the counters and the EVER ledger. It writes no register, no page table and nothing of Apple's. This verb is gAd112Mode's
        // only writer. It prints FIVE lines (the state, the EVER ledger, the identity x verdict matrix in two halves, the proof-miss reasons and frames).
        const uint32_t m = (uint32_t)(arg >> 8);
        const uint32_t want = n48_ad_mode_of_m(m);
        const bool contRefused112 = n48_cm_cont_switch_refused(112u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        const bool armRefused112 = m != 0u && hw_cm_armed() != 0u;
        const char *how112 = " - `gfxneuter 112` read only, unchanged";
        if (m == 0u) {
            /* read only */
        } else if (contRefused112 || armRefused112) {
            st = 5; how112 = " - `gfxneuter 112` REFUSED - an arm stands, unchanged";
        } else if (want >= N48_AD_MODES) {
            st = 11; how112 = " - `gfxneuter 112` REFUSED (unknown M), unchanged";
        } else if (n48_ad_verb_refuses_112(want, st103_mode() == N48_ST_M_ON ? 1u : 0u)) {
            st = 9; how112 = " - `gfxneuter 112` REFUSED - switch 103 is ON (112 ON and 103 ON refuse each other), unchanged";
        } else if (n48_ad_verb_refuses_112_for_110(want, an110_mode() == N48_BB_ON ? 1u : 0u)) {
            // build 0.0.555: 110 ON is the AN row's elision, ahead of the table step 112 admits at; the two refuse each other
            st = 9; how112 = " - `gfxneuter 112` REFUSED - switch 110 is ON (112 ON and 110 ON refuse each other), unchanged";
        } else {
            __atomic_store_n(&gAd112Mode, want, __ATOMIC_RELEASE);
            gAdC = n48_ad_ctr {};
            gAdF = n48_ad_frame {};
            gAdW = n48_ad_win {};
            __atomic_store_n(&gAdEverReset, 1u, __ATOMIC_RELEASE);
            how112 = " - `gfxneuter 112` CHANGED BY THIS VERB (counters and the EVER ledger reset)";
        }
        ad112_report_lines(how112);
    } else if ((arg & 0xffull) == 111ull) {
        // build 0.0.553 (; gfx_lutidx111.h): SWITCH 111, "lutidx", THE ENTRY SWITCH 32's LEARN READS. Censused at this
        // build's base (bdab0403) in src/, tests/ and tools/ of the worktree and main by git grep: no `(arg & 0xffull) == 111ull`
        // selector, no `case 111u`, no SWITCH-GUARD:111, no `gfxneuter 111`/`367`/`623`/`879` (gfx_nclear/perf540/pws93/rect92 tests
        // listed 111 as unclaimed). `111 | M << 8`: M 1 ON (= 367), M 2 OFF (= 623, the default and the boot value), M 3 SHADOW
        // (= 879), bare `111` reads; any other M is refused unchanged (st 11). MID-ARM GUARDED: joins the continuous guard, and a
        // change is also refused while any arm stands (hw_cm_armed). Setting M resets the counters. Inert while switch 32 is OFF.
        // It writes no register, no page table and nothing of Apple's. This verb is gLi111Mode's only writer. ONE line.
        const uint32_t m = (uint32_t)(arg >> 8);
        const uint32_t want = n48_li_mode_of_m(m);
        const bool contRefused111 = n48_cm_cont_switch_refused(111u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        const bool armRefused111 = m != 0u && hw_cm_armed() != 0u;
        const char *how111 = " - `gfxneuter 111` read only, unchanged";
        if (m == 0u) {
            /* read only */
        } else if (contRefused111 || armRefused111) {
            st = 5; how111 = " - `gfxneuter 111` REFUSED - an arm stands, unchanged";
        } else if (want < N48_LI_MODES) {
            __atomic_store_n(&gLi111Mode, want, __ATOMIC_RELEASE);
            gLi = {};
            how111 = " - `gfxneuter 111` CHANGED BY THIS VERB (counters reset)";
        } else {
            st = 11; how111 = " - `gfxneuter 111` REFUSED (unknown M), unchanged";
        }
        li111_report_line(how111);
    } else if ((arg & 0xffull) == 105ull) {
        // build 0.0.547 item 3 ( fix (3); gfx_rectfb105.h): SWITCH 105, A RECTLIST FALLBACK NEVER COMMITS. Censused at
        // this build's base (42e66725) in src/, tests/ and tools/ by git grep: no `(arg & 0xffull) == 105ull` selector, no `case 105u`,
        // no SWITCH-GUARD:105, no `gfxneuter 105`/`361`/`617`/`873`, no rectfb (gfx_commit_test.cpp listed 105 as unclaimed). `105 | M << 8`:
        // M 1 ON (= 361), M 2 OFF (= 617, the default and the boot value), M 3 SHADOW (= 873), bare `105` reads, any other M is refused
        // unchanged (st 11). Joins the continuous mid-arm guard. Setting M resets the counters. Needs 92 ON to see anything. It writes no
        // register, no page table and nothing of Apple's. This verb is gRectFbMode's only writer.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t f105 = __atomic_load_n(&gRectFbMode, __ATOMIC_RELAXED);
        const bool contRefused105 = n48_cm_cont_switch_refused(105u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed105 = 0;
        if (m == 0u) {
            /* read only */
        } else if (contRefused105) {
            st = 5;
        } else if ((changed105 = n48_rfb_set(m, &f105)) != 0) {
            __atomic_store_n(&gRectFbMode, f105, __ATOMIC_RELEASE);
            gRectFbS = n48_rfb_st {};
        } else {
            st = 11;   /* an unknown M is refused and changes nothing */
        }
        rfb_report(m == 0u ? " - `gfxneuter 105` read only, unchanged"
                   : contRefused105 ? " - `gfxneuter 105` REFUSED - a continuous arm stands, unchanged"
                   : changed105 ? " - `gfxneuter 105` CHANGED BY THIS VERB (counters reset)" : " - `gfxneuter 105` REFUSED (unknown M), unchanged");
    } else if ((arg & 0xffull) == 92ull) {
        // build 0.0.536 (; xlat12_ib.h XLAT12_EXTRA_RECT2D, gfx_rv92.h): SWITCH 92, RECTLIST CLEARS THAT CLEAR. Censused
        // at this build's base (00ff5906) in src/, tests/ and tools/: no `(arg & 0xffull) == 92ull` selector, no `gfxneuter 92`, no
        // SWITCH-GUARD:92, no `gfxneuter 348`/`gfxneuter 604` (gfx_commit_test.cpp listed 92 as unclaimed). `92 | M << 8`: M 1 ON
        // (= 348), M 2 OFF (= 604, the default and the boot value), bare `92` reads and changes nothing, any other M is refused
        // unchanged (st 11). Joins the continuous mid-arm guard like 42-91. It writes no register, no page table and nothing of Apple's.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t f92 = gRect92On;
        const bool contRefused92 = n48_cm_cont_switch_refused(92u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed92 = 0;
        if (contRefused92) st = 5;
        else { changed92 = n48_ra_set(m, &f92); if (changed92) __atomic_store_n(&gRect92On, f92, __ATOMIC_RELEASE); }
        if (!contRefused92 && !changed92 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        rect92_report_line(contRefused92 ? "`gfxneuter 92` REFUSED - a continuous arm stands, unchanged"
                           : changed92 ? "`gfxneuter 92` CHANGED BY THIS VERB"
                           : m != 0u ? "`gfxneuter 92` REFUSED (unknown M), unchanged" : "`gfxneuter 92` read only, unchanged");
    } else if ((arg & 0xffull) == 59ull) {
        // build 0.0.486 (an internal design note Q6). `59 | M << 8`: M 1 ON (= 315), M 2 OFF (= 571, the default and
        // the boot value), bare `59` reads and changes nothing. Censused at this build's base (fe2f769) and against the two
        // concurrent candidates (0.0.484 at 822443d, 0.0.485 at c01c7a4): no `== 59ull` selector and no `gfxneuter 59` in src/
        // or tools/ of any of them (55, 56 taken; 57 claimed by COMPUTE-N's design; 58 taken by 0.0.485), so 59 is free.
        // REQUIRES 11 (and 10): hw_resprov_lin_on() is a pure `&&`, and the line says INERT otherwise. Joins the continuous
        // mid-arm guard (n48_cm_cont_switch_refused) like 43-56. It writes no register, no page table and nothing of Apple's:
        // the copy it changes lands in the residency copy's own VRAM destination, walked by the VRAM guard over the longer
        // gfx12 length before any write, and the T# it clamps is OUR translated copy.
        const uint32_t m = (uint32_t)(arg >> 8);
        uint32_t flin = gXdResProvLin;
        const bool contRefused59 = n48_cm_cont_switch_refused(59u, m == 0u ? 1u : 0u, gXdShot.cont, gXdShot.state) != 0u;
        int changed59 = 0;
        if (contRefused59) st = 5;
        else { changed59 = n48_ra_set(m, &flin); if (changed59) gXdResProvLin = flin; }
        if (!contRefused59 && !changed59 && m != 0u) st = 11;   // an unknown M: refused, unchanged
        HWLOG(N48_RP_LIN_REPORT_FMT, gXdResProvLin ? "ON" : "OFF (default)",
              contRefused59 ? N48_RP_LIN_REFUSED_TXT : changed59 ? " - CHANGED BY THIS VERB"
              : m != 0u ? " - REFUSED (unknown M), unchanged" : " (read only, unchanged)",
              (gXdResProvLin && !hw_resprov_on()) ? N48_RP_LIN_INERT_TXT : "",
              (unsigned long long)gXdLinS.ev[N48_RP_LINEV_PLANNED], (unsigned long long)gXdLinS.ev[N48_RP_LINEV_WRITTEN],
              (unsigned long long)gXdLinS.ev[N48_RP_LINEV_FAILED], (unsigned long long)gXdLinS.ev[N48_RP_LINEV_STEP0],
              (unsigned long long)gXdRp.linProven, (unsigned long long)gXdRp.linNoT, (unsigned long long)gXdRp.linTRefused,
              (unsigned long long)gXdRp.linLedDropped, (unsigned long long)gXdRp.linLedNoExtent, (unsigned long long)gXdLinS.clamps);
        HWLOG(N48_RP_LIN_REPORT2_FMT, (unsigned long long)gXdLinS.ev[N48_RP_LINEV_CHUNK],   // build 0.0.492
              (unsigned long long)gXdLinS.ev[N48_RP_LINEV_OLDBLK]);
        HWLOG(N48_RP_LIN_REPORT3_FMT, (unsigned)N48_RP_KNOWN_N, (unsigned long long)gXdLinS.ev[N48_RP_LINEV_KNOWN],   // 0.0.493
              (unsigned long long)gXdLinS.ev[N48_RP_LINEV_KNOWNKEY], (unsigned long long)gXdLinS.ev[N48_RP_LINEV_KNOWNFAIL],
              (unsigned long long)gXdRp.knownProven, (unsigned long long)gXdRp.knownTRefused);
    } else if ((arg & 0xffull) == 19ull) {
        // 0.0.381 — EXIT C: THE RUNNING BUDGET. `19 | N << 8` sets N, bare `19` reads it and the rule's
        // whole request. N = 0 IS OFF, IS THE BOOT VALUE AND IS THE DEFAULT, and the OFF path is 0.0.380's arithmetic
        // line for line. The value-in-the-high-byte idiom is `3 | N << 8`'s (the judged-frame cap), not a mode flag.
        //
        // THIS IS THE WEAKEST SWITCH IN THIS KEXT. It forgives POST-BASELINE dropped writes, including the committing
        // compositor's OWN, from contexts that are alive right now, with no clause 5 and no clause 9 - gfx_forgive.h's
        // block is where the price, the lost protection and the choice of N = 16 are written. The refusal below is
        // the FIRST of two guards on N; the rule refuses above N48_RB_MAX as well, so a typo cannot delete the rung.
        // THE HIGH BYTE IS A VALUE, SO "0" IS INDISTINGUISHABLE FROM A BARE READ. Turning it OFF therefore has its own
        // sentinel, and the sentinel is chosen so that it can never be mistaken for a budget: N = 255. puts the
        // point at which a budget stops being a bound at 254, so 255 is outside every legal value by construction, and
        // the ceiling (64) already refuses everything between 65 and 254. GOING BACK IS ALWAYS ALLOWED; coming back is
        // not - n48_rb_step withdraws a standing grant on the DISABLED verdict and `withdrawn` is never cleared.
        const uint32_t nWant = (uint32_t)(arg >> 8);
        uint32_t refused = 0u, changed = 0u;
        // SMALLER (0.0.461 review) — TURNING IT ON (a non-zero, non-OFF-sentinel N) IS REFUSED WHILE A CONTINUOUS
        // ARM STANDS, the same rule as switch 15's: the arm's own checklist required this OFF (contMissing 0x8),
        // and setting a budget mid-arm would silently widen the safety envelope. OFF (the sentinel) is always
        // allowed, matching "going back is always allowed" everywhere else in this file.
        const bool contStanding19 = gXdShot.cont && gXdShot.state == N48_CM_SHOT_ARMED;
        if (nWant == 0xFFu)        { gXdRunBudget = 0u; changed = 1u; }
        else if (nWant > N48_RB_MAX) { refused = 1u; st = 5; }
        else if (nWant != 0u && contStanding19) { refused = 1u; st = 5; }
        else if (nWant != 0u)      { gXdRunBudget = nWant; changed = 1u; }
        {
            n48_dep_src rs {};
            gfxsrc_dep_gather(rs, 0u, true);
            n48_dep_mono rmono {};
            n48_dep_world rw {};
            n48_dep_fill(&rs, &rmono, &rw);
            HWLOG("runbudget853: EXIT C (the RUNNING dropped-write budget, ) N = %u%s%s. VERDICT %u (%s); it "
                  "would forgive %llu of the %llu source-neutered submission(s) outstanding, leaving %llu. Latch: granted "
                  "%u, WITHDRAWN %u (first refusal %u = %s), FROZEN BOUND %llu (the latch freezes N, NOT the amount - see "
                  "gfx_forgive.h, and note that this is NOT one forgiven frame per boot); grants %llu, refusals %llu, "
                  "withdrawals %llu, calls %llu; gathers actually forgiven %llu, largest amount ever forgiven %llu. "
                  "The socket was last filled by %s.",
                  gXdRunBudget, gXdRunBudget == 0u ? " (OFF - the default and the boot value)" : " - ARMED VALUE",
                  (refused && contStanding19) ? " *** ON REFUSED: a continuous arm stands ***"
                  : refused ? " *** REFUSED: N IS ABOVE THE CEILING, UNCHANGED (255 is the OFF sentinel) ***"
                          : (changed ? " - CHANGED BY THIS VERB" : " (read only, unchanged)"),
                  gRbClause, n48_rb_clause_name(gRbClause),
                  (unsigned long long)(gRbClause == N48_RB_PASS ? gRbLatch.amount : 0ull),
                  (unsigned long long)(rs.v[N48_DEPC_SRC_NEUTERED] + rs.v[N48_DEPC_SRC_NEUTERED_OTHER]),
                  (unsigned long long)rw.source_neuters, gRbLatch.granted, gRbLatch.withdrawn, gRbLatch.first_clause,
                  n48_rb_clause_name(gRbLatch.first_clause), (unsigned long long)gRbLatch.amount,
                  (unsigned long long)gRbLatch.grants, (unsigned long long)gRbLatch.refusals,
                  (unsigned long long)gRbLatch.withdrawals, (unsigned long long)gRbLatch.calls,
                  (unsigned long long)gRbForgiven, (unsigned long long)gRbForgivenMax,
                  gXdFgSource == 1u ? "X9-F" : (gXdFgSource == 2u ? "*** THE RUNNING BUDGET ***" : "NEITHER"));
            // THE PRICE, ON ITS OWN LINE, WHETHER OR NOT ANYTHING IS ARMED. This is .1's unmeasured number:
            // `own ctx` is the census row of the context bound now (CONTEXT granularity, which is what the rule is stated
            // in); `own proc` is gGs.neuteredSubs, WindowServer at PROCESS granularity, which is dpled841's `ns`.
            HWLOG("runbudget853:   THE PRICE: of the %llu outstanding drop(s), %llu are the COMMITTING CONTEXT'S OWN "
                  "(census row for create #%u) and %llu are WindowServer's at process granularity; %llu are neither. "
                  "A budget that EXCLUDED the committing side could forgive at most that last number -  "
                  "measured 2 of 13 at arm9's f15 - and the gate would refuse exactly as it does today. FORGIVING THE "
                  "COMPOSITOR'S OWN DROPPED FRAMES IS THE WHOLE OF EXIT C. Measured %s.",
                  (unsigned long long)gRbIn.now_total, (unsigned long long)gRbIn.own_ctx, gRbIn.ws_seq,
                  (unsigned long long)gRbIn.own_proc,
                  (unsigned long long)(gRbIn.now_total > gRbIn.own_proc ? gRbIn.now_total - gRbIn.own_proc : 0ull),
                  gRbIn.own_known ? "YES" : "*** NO - the rule REFUSES without it ***");
            HWLOG("runbudget853:   the request, as the rule was asked it: N %llu (ceiling %u), outstanding %llu, "
                  "baseline total %llu (so %llu POST-BASELINE, which is what clause 5 would have refused), other classes "
                  "%llu (must be 0); baseline %s for create #%u; bound %u seq %u; binding now %llu/%llu/%llu/%llu vs at "
                  "the baseline %llu/%llu/%llu/%llu. NO CLAUSE 5 AND NO CLAUSE 9: the recycled-page case is ACCEPTED, not "
                  "discharged, and the bound is what stands in their place.",
                  (unsigned long long)gRbIn.budget, N48_RB_MAX, (unsigned long long)gRbIn.now_total,
                  (unsigned long long)gRbIn.base_total,
                  (unsigned long long)(gRbIn.now_total > gRbIn.base_total ? gRbIn.now_total - gRbIn.base_total : 0ull),
                  (unsigned long long)gRbIn.other_classes, gRbIn.base_valid ? "LATCHED" : "NOT LATCHED",
                  gRbIn.base_ctx_seq, gRbIn.ws_bound, gRbIn.ws_seq,
                  (unsigned long long)gRbIn.binds, (unsigned long long)gRbIn.rebinds,
                  (unsigned long long)gRbIn.unbinds, (unsigned long long)gRbIn.gone,
                  (unsigned long long)gRbIn.base_binds, (unsigned long long)gRbIn.base_rebinds,
                  (unsigned long long)gRbIn.base_unbinds, (unsigned long long)gRbIn.base_gone);
            HWLOG("runbudget853:   the detector: a committed frame's descriptor PROVENANCE ask whose "
                  "surface resolves to a physical page the X9 witness table holds is the hazard CAUGHT IN THE ACT. "
                  "Hits this boot %llu, asks walked %llu, walks that failed %llu. AN EMPTY INTERSECTION PROVES NOTHING - "
                  "we still cannot enumerate what a frame reads. It runs only while this latch has granted.",
                  (unsigned long long)gXdRbDet.hits, (unsigned long long)gXdRbDet.asked,
                  (unsigned long long)gXdRbDet.noPage);
        }
    } else if ((arg & 0xffull) == 20ull) {
        // 0.0.381 — THE COMMIT ONE-SHOT'S FRAME BUDGET. `20 | N << 8` sets N, bare `20` reads it.
        // N = 1 IS THE DEFAULT AND THE BOOT VALUE, and at 1 this is the one-shot 0.0.380 shipped, on every path.
        //
        // WHY IT EXISTS: COMMIT disarms the instant a frame commits. arm9 spent it on `f1` at `sn 0`,
        // and the frames Exit C is for are `f15` and `f29` - 14 and 28 frames later, ~0.25 s and ~0.5 s at 60 Hz. No
        // operator step list can re-arm by hand inside that window, so Exit C alone opens a gate nothing walks through.
        // IT WIDENS NOTHING ELSE: every rung of n48_cm_gate, n48_xv_decide, n48_dep_check and the ring exemption is
        // untouched, and the budget is frozen into the shot AT the arm, so it cannot be raised under a standing arm.
        const uint32_t nWant = (uint32_t)(arg >> 8);
        uint32_t refused = 0u;
        if (nWant != 0u) {
            if (nWant > N48_CM_SHOT_BUDGET_MAX) { refused = 1u; st = 5; }
            else gXdShotBudget = nWant;
        }
        HWLOG("shotbudget853: THE COMMIT ARM'S FRAME BUDGET is %u%s%s (ceiling %u; 1 is the default and the boot value, "
              "and at 1 this is 0.0.380's one-shot). It takes effect at the NEXT `gfxneuter 4 | 1 << 8` and is frozen "
              "into the arm there. The arm right now: %s, budget %u, spent %u, %u left, last spend for token seq %u, "
              "the seq that exhausted it %u. Committed frames this boot %llu, gate attempts %llu.",
              gXdShotBudget, refused ? " *** REFUSED: N IS ABOVE THE CEILING, UNCHANGED ***"
                                     : (nWant ? " - CHANGED BY THIS VERB" : " (read only, unchanged)"),
              gXdShotBudget > 1u ? " - ABOVE THE ONE-SHOT" : "", N48_CM_SHOT_BUDGET_MAX,
              n48_cm_shot_name(gXdShot.state), gXdShot.budget, gXdShot.spent, n48_cm_shot_left(&gXdShot),
              gXdShot.last_seq, gXdShot.spent_seq,
              (unsigned long long)gXdCm.commits, (unsigned long long)gXdCm.attempts);
    } else if ((arg & 0xffull) == 13ull) {
        // 0.0.369 — THE HEADLESS RECOGNISER'S SWITCH: `13 | M << 8`, M 1 on, M 2 off, `13` alone reads it. OFF by
        // default and OFF at boot; with it off xlat12_headless.c is linked in and never called, every frame's kind is ENCODER
        // and nothing about the running system differs from 0.0.368. On, and ONLY where xlat12_ib_segments found nothing, the
        // compositor's setup halves are split into render passes. It cannot arm anything: the COMMIT gate's
        // first rung is still `arm == COMMIT`, which only `gXdArm` sets.
        const uint32_t m = (uint32_t)(arg >> 8);
        if (m == 1u || m == 2u) gXdHeadless = (m == 1u) ? 1u : 0u;
        HWLOG("headless: the setup-half recogniser is %s%s; asked %llu, ACCEPTED %llu, refused %llu; last refusal %s at dword "
              "%#x (detail %#x); refusals by reason: arg %llu, not-ctxctl %llu, has-encoder-head %llu, walk %llu, "
              "foreign-packet %llu, draw-count %llu, tail-after-draw %llu, incomplete-state %llu, no-trailer %llu, "
              "too-many-passes %llu. A frame it accepts still has to prove %s to n48_cm_gate.",
              gXdHeadless ? "ON" : "OFF (default)", (m == 1u || m == 2u) ? "" : " (read only, unchanged)",
              (unsigned long long)gXdHl.asked, (unsigned long long)gXdHl.found, (unsigned long long)gXdHl.refused,
              xlat12_hl_reason_name(gXdHl.lastWhy), gXdHl.lastAt, gXdHl.lastDetail,
              (unsigned long long)gXdHl.byWhy[XLAT12_HL_ARG], (unsigned long long)gXdHl.byWhy[XLAT12_HL_NOT_CTXCTL],
              (unsigned long long)gXdHl.byWhy[XLAT12_HL_HAS_HEAD], (unsigned long long)gXdHl.byWhy[XLAT12_HL_WALK],
              (unsigned long long)gXdHl.byWhy[XLAT12_HL_FOREIGN], (unsigned long long)gXdHl.byWhy[XLAT12_HL_DRAWS],
              (unsigned long long)gXdHl.byWhy[XLAT12_HL_TAIL], (unsigned long long)gXdHl.byWhy[XLAT12_HL_STATE],
              (unsigned long long)gXdHl.byWhy[XLAT12_HL_TRAILER], (unsigned long long)gXdHl.byWhy[XLAT12_HL_TOO_MANY],
              "start == head on every segment, xlat12_ib_segments 0 on the same buffer, and passes-found == segments-held");
    } else if ((arg & 0xffull) == 14ull) {
        // 0.0.370 — THE F3 WRITER-READER'S SWITCH: `14 | M << 8`, M 1 on, M 2 off, `14` alone reads it. OFF by
        // default and OFF at boot. Until 0.0.369 the reader had NO off switch: `gfxneuter 3` allocated its buffer and the gate
        // read "allocated" as "armed", so every run that armed the DECISION also paid the reader - up to 128 ms per frame on
        // Apple's own submit thread (hp5; hp9 still paid it). An ARMED run must not carry a measurement instrument, so
        // this is the switch and OFF is the default.
        //
        // IT IS READ-ONLY ON, EXACTLY AS IT WAS. Turning it on adds three read paths and nothing else: the NOT-WindowServer
        // frame reader, the reference refresh, and the SDMA watch over the drain's ORIGINAL dwords. It writes nothing to
        // Apple, arms nothing, and cannot change any frame's verdict or action - `gXdArm` is untouched by this verb.
        //
        // The buffers are allocated HERE, on the caller's thread, and never freed: the reader's lock and buffer must not
        // appear or vanish under a frame that is mid-read. Turning it back off leaves them allocated and unused, which costs
        // one lock and kXdIbDwords of wired memory and buys a switch that cannot fail the second time it is thrown.
        const uint32_t m = (uint32_t)(arg >> 8);
        if (m == 1u) {
            if (!gF3Lock) gF3Lock = IOLockAlloc();
            if (gF3Lock && !gF3Ib) gF3Ib = static_cast<uint32_t *>(IOMalloc(kXdIbDwords * sizeof(uint32_t)));
            gF3Read = 1u;
        } else if (m == 2u) gF3Read = 0u;
        HWLOG("f3-writer: the writer-reader is %s%s%s; READ-ONLY either way, and it arms nothing. Buffers: lock %s, IB %s. "
              "Frames read so far %u, frames NOT read because it was off %u; reader time %llu us total, %llu us max per frame "
              "( measured 128 ms on one frame - do NOT leave this on for an ARMED run).",
              gF3Read ? "ON" : "OFF (default)", (m == 1u || m == 2u) ? "" : " (read only, unchanged)",
              (gF3Read && !(gF3Lock && gF3Ib)) ? " - INERT: its buffers could not be allocated" : "",
              gF3Lock ? "allocated" : "none", gF3Ib ? "allocated" : "none", gF3.frames, gF3.notArmed,
              (unsigned long long)gF3.usTotal, (unsigned long long)gF3.usMax);
    } else if ((arg & 0xffull) == 12ull) {
        // 0.0.367 — N1, THE `target-in-vram` RUNG, AS A RUNTIME SWITCH: `12 | M << 8`, M 1 on, M 2 off, `12`
        // alone reads it. OFF by default and the default is untouched by this change. Enabling is REFUSED unless a freshly
        // gathered X9 world has every observer live, C13 and C16 included (n48_dep_may_drop_tvram); the refusal names the
        // missing bits. Disabling always succeeds - going back to HEAD's behaviour can never need a precondition.
        const uint32_t m = (uint32_t)(arg >> 8);
        n48_dep_world nw {};
        n48_dep_src ns {};
        gfxsrc_dep_gather(ns, 0u, true);
        n48_dep_mono nmono {};
        n48_dep_fill(&ns, &nmono, &nw);          // a throwaway monotonicity memory: only `observers` is consulted
        const uint32_t may = n48_dep_may_drop_tvram(&nw);
        const uint32_t missing = N48_DEP_OBS_REQUIRED & ~nw.observers;
        if (m == 2u) gXdTvramDrop = 0u;
        else if (m == 1u && may) gXdTvramDrop = 1u;
        // Two lines on purpose: n48log caps a line at 512 bytes (amd/n48log.cpp:28) and lost an X9 verdict to exactly
        // that truncation. The verdict is on the FIRST line, where it cannot be cut off.
        HWLOG("tvram-drop: N1 (`target-in-vram` dropped from the ladder) is %s%s; observers %#x of %#x required, missing %#x "
              "(%s%s%s%s%s%s%s); X9 would %sallow the switch. N5 (fail-closed on an unresolved or unexamined target) stays %u.",
              gXdTvramDrop ? "ON" : "OFF (default)",
              (m == 1u && !may) ? " - ENABLE REFUSED: X9 has an observer that is not live"
                                : (m == 1u || m == 2u ? "" : " (read only, unchanged)"),
              nw.observers, N48_DEP_OBS_REQUIRED, missing,
              (missing & N48_DEP_OBS_SRC) ? "source-hook " : "", (missing & N48_DEP_OBS_RING) ? "ring-walk " : "",
              (missing & N48_DEP_OBS_SDMA) ? "sdma-drain " : "", (missing & N48_DEP_OBS_STALL) ? "stall-detector " : "",
              (missing & N48_DEP_OBS_EARLY) ? "early-window " : "", (missing & N48_DEP_OBS_QUEUE) ? "engine-queues(C13) " : "",
              (missing & N48_DEP_OBS_FAULT) ? "vm-fault(C16) " : "", may ? "" : "NOT ", gXdTvramFailClosed);
        HWLOG("tvram-drop: C13 compute-queue %llu = queue starts %llu (%llu covered by an observer + %llu NOT covered) + MES "
              "requests %llu + TTL submits %llu + KIQ compute maps %llu + KIQ undecoded %llu; KIQ HIQ maps %llu are COUNTED, "
              "NOT refused. C16 vm-fault %llu latched in %llu read(s) of GCVM_L2_PROTECTION_FAULT_STATUS_LO32 (never cleared "
              "here; `accel faultclear` is the only thing that clears it, and the latch below does not walk back).",
              (unsigned long long)nw.compute_queues, (unsigned long long)ns.v[N48_DEPC_Q_STARTS],
              (unsigned long long)ns.v[N48_DEPC_Q_KNOWN_TYPE], (unsigned long long)ns.v[N48_DEPC_Q_UNKNOWN_TYPE],
              (unsigned long long)ns.v[N48_DEPC_Q_MES_REQUESTS], (unsigned long long)ns.v[N48_DEPC_Q_TTL_SUBMITS],
              (unsigned long long)ns.v[N48_DEPC_Q_KIQ_COMPUTE], (unsigned long long)ns.v[N48_DEPC_Q_KIQ_UNKNOWN],
              (unsigned long long)gGfxHiqMaps, (unsigned long long)nw.vm_faults, (unsigned long long)gVmFaultReads);
    } else if (arg == 5ull) {
        // SMALLER (0.0.461 review) — REFUSED WHILE A CONTINUOUS ARM STANDS, the same class of hazard switch 3's
        // fix closed: this writes `gXdArm = N48_SD_ARM_OFF` UNCONDITIONALLY, bypassing n48_cm_shot_cancel/_stop
        // entirely and leaving `gXdShot` standing (cont/ARMED) while `gXdArm` itself reads OFF - exactly the
        // "silently drop a standing arm" shape STEP10-PLAN Q5 already named for `gfxneuter 3`.
        if (gXdShot.cont && gXdShot.state == N48_CM_SHOT_ARMED) {
            st = 5;
            HWLOG("gfx-neuter: `gfxneuter 5` REFUSED - a continuous arm stands; it would drop gXdArm to OFF "
                  "without going through the shot's own stop/cancel path.");
        } else {
            gXdArm = N48_SD_ARM_OFF;
            hg_pend_disarm();   // build 0.0.510 (switch 72): disarmed - no flag outlives the arm
        }
    } else if (arg == 6ull) {
        //: place and upload every substitutable VERTEX program into the relocation arena. Writes only our own
        // VRAM, inside the region ringmap carved; nothing else changes and no frame is affected by it.
        // build 0.0.522 (fix pass M3b): REFUSED while the spill tier holds the arena (armed, or any slice not FREE): a
        // placement here could reset the arena (a new epoch) and write over a slice a frame may still read.
        if (n48_sp_busy(&gSpill)) {
            st = 5u;
            HWLOG("gfx-reloc: `gfxneuter 6` REFUSED - the spill tier (switch 76) holds the arena (armed %u); nothing placed", gSpill.armed);
        } else
        st = gfxsrc_reloc_upload_all() ? 5u : 0u;
    } else if ((arg & 0xffull) == 16ull) {
        // 0.0.377 — THE FENCE SWITCH. `16 | 1 << 8` on, `16 | 2 << 8` off, bare `16` reads.
        // DEFAULT OFF, OFF AT BOOT, and deliberately NOT a boot-arg: this is the only switch in this verb that
        // changes a dword of APPLE'S OWN INSTRUCTION STREAM, so it must be reachable only by a step the operator
        // typed on the run being measured. It cannot arm anything by itself - the rule's own gate is
        // `arm == N48_SD_ARM_COMMIT`, which only `gfxneuter 4 | 1 << 8` sets, and the COMMIT gate can still refuse
        // the frame afterwards - the rewrite IS in the client's IB by then (the write precedes the gate), but the
        // frame is NEUTERED at the source, so the CP never runs it.
        //
        // WHAT IT DOES WHEN IT FIRES: one dword of the committed segment - a 9-dword NOP header that Apple itself
        // wrapped around a complete end-of-pipe RELEASE_MEM - becomes a ONE-DWORD NOP, so the CP executes Apple's
        // own packet instead of stepping over it; and the packet's two ADDRESS words are re-pointed at a slot in OUR
        // fence page (the last 4 KiB of the relocation arena, root[511]), where its DATA_LO carries epoch|ordinal.
        // Four dwords change, length unchanged, nothing appended, nothing synthesized, INT_SEL 0 so no EOP interrupt.
        const uint32_t m = (uint32_t)(arg >> 8);
        // C5 part 2 (an internal design note Q2) — REFUSED OFF WHILE A CONTINUOUS ARM STANDS, the same rule
        // and the same reason as switch 22's: a continuous arm's own fence-required rung (N48_CM_CONT_NO_FENCE)
        // depends on this switch staying ON for the arm's whole duration, and this is the ONE switch that changes
        // Apple's own instruction stream, so turning it off under a standing continuous arm is refused rather than
        // silently starving every later candidate of a fence it was told this arm requires.
        const bool contStanding16 = gXdShot.cont && gXdShot.state == N48_CM_SHOT_ARMED;
        if (m == 2u && contStanding16) st = 5;
        else if (m == 1u || m == 2u) gXdFence828 = (m == 1u) ? 1u : 0u;
        HWLOG("fence828: the one-dword un-NOP is %s%s; offered %llu segment(s), ENABLED %llu, not on the armed path "
              "%llu, apply refused after a re-read %llu. Refusals: no-trailing-NOP %llu, ambiguous %llu, walk %llu, "
              "event %llu, INT_SEL %llu, DATA_SEL %llu, DST_SEL %llu, LIVE-PAGE %llu, not-dead-page %llu, arg %llu.",
              gXdFence828 ? "ON" : "OFF (default)",
              (m == 2u && contStanding16) ? " *** OFF REFUSED: a continuous arm stands ***"
                                          : (m == 1u || m == 2u) ? "" : " (read only, unchanged)",
              (unsigned long long)gXdF828.asked, (unsigned long long)gXdF828.enabled,
              (unsigned long long)gXdF828.notArmed, (unsigned long long)gXdF828.applyRefused,
              (unsigned long long)gXdF828.byWhy[N48_F828_NO_NOP], (unsigned long long)gXdF828.byWhy[N48_F828_AMBIGUOUS],
              (unsigned long long)gXdF828.byWhy[N48_F828_WALK], (unsigned long long)gXdF828.byWhy[N48_F828_EVENT],
              (unsigned long long)gXdF828.byWhy[N48_F828_INT_SEL], (unsigned long long)gXdF828.byWhy[N48_F828_DATA_SEL],
              (unsigned long long)gXdF828.byWhy[N48_F828_DST_SEL],
              (unsigned long long)gXdF828.byWhy[N48_F828_LIVE_PAGE_REFUSED],
              (unsigned long long)gXdF828.byWhy[N48_F828_NOT_DEAD], (unsigned long long)gXdF828.byWhy[N48_F828_ARG]);
        // 0.0.413 (B4): the OWNED-SLOT refusals, each a named counted reason, on their OWN line so the counts line above
        // stays well under n48log's 512-byte cap. 0.0.415 (Q1/Q3): pre-unreadable and multi-segment join them.
        HWLOG("fence828: owned-slot refusals - no-ring %llu, no-root %llu, slot-VA-outside-page %llu, addr-word-unproven "
              "%llu, slot-already-target %llu, epoch-unstampable %llu, region-moved %llu, pre-unreadable %llu, "
              "multi-segment %llu; last epoch %#x, ordinal %u, slot %u of %u.",
              (unsigned long long)gXdF828.byWhy[N48_F828_NO_RING],
              (unsigned long long)gXdF828.byWhy[N48_F828_NO_ROOT],
              (unsigned long long)gXdF828.byWhy[N48_F828_SLOT_VA],
              (unsigned long long)gXdF828.byWhy[N48_F828_ADDR_UNPROVEN],
              (unsigned long long)gXdF828.byWhy[N48_F828_SLOT_PRE],
              (unsigned long long)gXdF828.byWhy[N48_F828_EPOCH],
              (unsigned long long)gXdF828.byWhy[N48_F828_REGION_MOVED],
              (unsigned long long)gXdF828.byWhy[N48_F828_PRE_UNREADABLE],
              (unsigned long long)gXdF828.byWhy[N48_F828_MULTI_SEGMENT],
              gFenceEpoch, gXdF828.frame.ordinal, gXdF828.frame.slot, N48_F828_SLOTS);
        // The answer the whole change exists for, printed on EVERY read so that "no value came back" is a recorded
        // fact and never an absence. The run tooling reads THIS line out of the driver log after the run.
        //
        // 0.0.378 — IT IS A LATCH NOW, AND IT IS TWO LINES. Until 0.0.377 this branched on gXdF828.post,
        // the LAST read alone, and so `arm8` - which read OUR value back on polls 1..6 of 8 and 0 on polls 7 and 8 -
        // printed "the slot is UNCHANGED", the exact opposite of its own POLL lines. The question this instrument
        // exists to answer is existential ("did the slot EVER hold a value only we write?"), so it is answered by
        // n48_f828_state over a latch, not by the most recent sample. The last read and the poll count are still
        // printed, on the SECOND line: the reversion is real evidence about the page and is not thrown away.
        // TWO LINES because lost an X9 verdict to n48log's 512-byte cap: the verdict never shares a line with
        // the counts. Both keep the `fence828:` prefix so a grep for either still finds both.
        {
            const n48_f828_watch &w = gXdF828.watch;
            const uint32_t verdict = n48_f828_state(gXdF828.enabled, gXdF828.committed, &w);
            HWLOG("fence828: VERDICT - %s.%s", n48_f828_state_name(verdict),
                  verdict == N48_F828_ST_MATCHED || verdict == N48_F828_ST_MATCHED_REVERTED
                      ? " EVER equalled ours: YES." : " EVER equalled ours: no.");
            HWLOG("fence828: VERDICT detail - owned slot %u VA %#llx (vram+%#llx), ours %#x, before the commit %#x, "
                  "Apple's own DATA_LO %#x; first match at poll %u of %u, %u match(es); reverted at poll %u; last read "
                  "%s%#x after %u poll(s) of %u, %u readable.",
                  gXdF828.frame.slot, (unsigned long long)gXdF828.frame.slot_va,
                  (unsigned long long)gXdF828.frame.vram_off,
                  gXdF828.frame.want, gXdF828.frame.pre, gXdF828.frame.old_data,
                  w.first_poll, kXdF828Polls, w.matches, w.revert_poll,
                  w.last_ok ? "" : "(unreadable) ", w.last, w.polls, kXdF828Polls, w.reads_ok);
        }
    } else if ((arg & 0xffull) == 15ull) {
        // 0.0.372 (notes/M4-PREARM-FORGIVENESS.md) — X9-F's SWITCH. `15 | 1 << 8` on, `15 | 2 << 8` off,
        // bare `15` reads. DEFAULT OFF, and this is the only switch here that makes a SAFETY CHECK weaker, so the
        // read-out prints the whole request the rule was asked and every clause's own input - an operator must be able
        // to see what a grant would rest on without reading the source.
        //
        // TURNING IT OFF IS ALWAYS ALLOWED AND IS PERMANENT for a standing grant: n48_fg_step withdraws on any non-PASS
        // verdict, and `withdrawn` is never cleared. So `15 | 2 << 8` followed by `15 | 1 << 8` does NOT re-grant.
        const uint32_t m = (uint32_t)(arg >> 8);
        // SMALLER (0.0.461 review) — REFUSED ON WHILE A CONTINUOUS ARM STANDS, the same rule as 22/16/35: the
        // arm's own checklist required this OFF (contMissing 0x4), and turning it on mid-arm would silently
        // widen the safety envelope the arm was granted against. OFF is always allowed (and permanent - see
        // above), matching every other "going back is always allowed" switch here.
        const bool contStanding15 = gXdShot.cont && gXdShot.state == N48_CM_SHOT_ARMED;
        if (m == 1u && contStanding15) { st = 5; }
        else if (m == 1u) gXdForgive = 1u;
        else if (m == 2u) gXdForgive = 0u;
        // Re-evaluate against the live world so the read-out is this instant's, not the last frame's. The gather is the
        // ONE place that calls the rule, so this goes through it rather than round the side of it.
        {
            n48_dep_src fs {};
            gfxsrc_dep_gather(fs, 0u, true);
            n48_dep_mono fmono {};
            n48_dep_world fw {};
            n48_dep_fill(&fs, &fmono, &fw);
            HWLOG("gfx-forgive: X9-F (the PRE-BASELINE dropped-write forgiveness, ) is %s%s. VERDICT %u (%s); "
                  "it would forgive %llu of the %llu source-neutered submission(s) counted so far, leaving %llu. Latch: "
                  "granted %u, WITHDRAWN %u (first refusal %u = %s), amount %llu; grants %llu, refusals %llu, "
                  "withdrawals %llu, calls %llu.",
                  gXdForgive ? "ON" : "OFF (default)",
                  (m == 1u && contStanding15) ? " *** ON REFUSED: a continuous arm stands ***"
                      : (m == 1u || m == 2u) ? " - CHANGED BY THIS VERB" : " (read only, unchanged)",
                  fs.fg_clause, n48_fg_clause_name(fs.fg_clause), (unsigned long long)fs.fg_forgive,
                  (unsigned long long)(fs.v[N48_DEPC_SRC_NEUTERED] + fs.v[N48_DEPC_SRC_NEUTERED_OTHER]),
                  (unsigned long long)fw.source_neuters, gFgLatch.granted, gFgLatch.withdrawn, gFgLatch.first_clause,
                  n48_fg_clause_name(gFgLatch.first_clause), (unsigned long long)gFgLatch.amount,
                  (unsigned long long)gFgLatch.grants, (unsigned long long)gFgLatch.refusals,
                  (unsigned long long)gFgLatch.withdrawals, (unsigned long long)gFgLatch.calls);
            HWLOG("gfx-forgive:   the request, as the rule was asked it: baseline %s for create #%u at up %llu.%06llu s, "
                  "total %llu (of which the COMMITTING context's own %llu); now %llu; other classes %llu (must be 0); "
                  "binding now %llu/%llu/%llu/%llu vs at the baseline %llu/%llu/%llu/%llu; bound %u seq %u; census "
                  "complete %u, context table complete %u, rows %u of %u, over %u, attributed %llu, unattributed %llu.",
                  gFgIn.base_valid ? "LATCHED" : "NOT LATCHED", gFgIn.base_ctx_seq, gFgBase.atUs / 1000000ull,
                  gFgBase.atUs % 1000000ull, (unsigned long long)gFgIn.base_total, (unsigned long long)gFgIn.base_own,
                  (unsigned long long)gFgIn.now_total, (unsigned long long)gFgIn.other_classes,
                  (unsigned long long)gFgIn.binds, (unsigned long long)gFgIn.rebinds,
                  (unsigned long long)gFgIn.unbinds, (unsigned long long)gFgIn.gone,
                  (unsigned long long)gFgIn.base_binds, (unsigned long long)gFgIn.base_rebinds,
                  (unsigned long long)gFgIn.base_unbinds, (unsigned long long)gFgIn.base_gone,
                  gFgIn.ws_bound, gFgIn.ws_seq, gFgIn.census_complete, gFgIn.ctx_table_complete, gFgIn.rows,
                  N48_FG_ROWS, gFgIn.census_over, (unsigned long long)gFgIn.attributed,
                  (unsigned long long)gFgIn.unattributed);
            for (uint32_t i = 0; i < gFgIn.rows && i < N48_FG_ROWS && gFgLines < kFgLines; i++) {
                gFgLines++;
                const n48_fg_row &r = gFgIn.row[i];
                HWLOG("gfx-forgive:   owner %u of %u: create #%u, %llu pre-baseline drop(s), %s (evidence %#x: %s%s), "
                      "createsAtRelease %u vs the committing context's create #%u -> %s", i + 1u, gFgIn.rows, r.seq,
                      (unsigned long long)r.drops, r.dead ? "DEAD" : "*** STILL ALIVE ***", r.dead_evidence,
                      (r.dead_evidence & N48_FG_DEAD_RELEASED) ? "released " : "",
                      (r.dead_evidence & N48_FG_DEAD_ROOT_FREED) ? "root-freed" : "",
                      r.creates_at_release, gFgIn.base_ctx_seq,
                      (r.dead && r.creates_at_release && r.creates_at_release < gFgIn.base_ctx_seq)
                          ? "forgivable" : "REFUSED");
            }
            // The live census, which is what a LATER bind would freeze. Printed apart from the frozen one so the two are
            // never confused: the frozen census is the only thing the rule judges.
            HWLOG("gfx-forgive:   the LIVE census (what a first bind would freeze): %llu drop(s) counted, source-neuter "
                  "total at the last of them %llu, attributed %llu, unattributed %llu, the committing context's own "
                  "%llu, rows %u of %u, over %u, unrecorded %u",
                  (unsigned long long)gFgLive.total, (unsigned long long)gFgLive.srcTotal,
                  (unsigned long long)gFgLive.attributed, (unsigned long long)gFgLive.unattributed,
                  (unsigned long long)gFgLive.own, gFgLive.rows, N48_FG_ROWS, gFgLive.over, gFgLive.incomplete);
        }
    } else if ((arg & 0xffull) == 7ull) {
        // 0.0.322: SET THE POLICY SAMPLING DIVISOR, `7 | M << 8`, M >= 1; `7` alone reads it back.
        //
        // made the policy pass run on one eligible frame in 8 because in `m4c3` it ran on every one and put
        // WindowServer's longest sync at 2.02x. That was the right call and it is still the right default. But it
        // means `m4c13`'s headline - every frame that ran the policy got past it - rests on THREE frames, and three
        // is enough to say the policy accepted every frame it was ASKED about and not enough to say it accepts
        // SecurityAgent's frames. Raising the rate is a MEASUREMENT, and it needs to be settable so that choosing
        // the rate does not cost a build each time.
        //
        // **IT IS NOT FREE, and the cost is not the one m4c3 measured.** In `m4c3` the policy refused almost
        // immediately - every frame stopped at `program-no-translation` - so "translate every segment" was mostly
        // "refuse every segment". Now the segments actually translate, so each pass does strictly more work than
        // the 2.02x was measured over. **M = 1 is therefore NOT a known-survivable setting**; M = 2 doubles the
        // policy work against `m4c13` and is the smallest step that doubles the evidence. Whoever raises it should
        // watch the same liveness numbers does and stay inside the window.
        const uint32_t every = (uint32_t)(arg >> 8);
        if (every) gXdPolicyEvery = every;
        HWLOG("gfx-xlat: policy sampling divisor is now 1 in %u%s. Raising it costs submit-thread time on Apple's own "
              "thread ( measured 2.02x on the longest sync with NO sampling, and over segments that refused "
              "early); it buys judged frames, which is the only thing that makes 'the policy accepts these frames' "
              "a measurement rather than a sample of three.",
              gXdPolicyEvery, every ? "" : " (read only, unchanged)");
    }
    const uint32_t rp = navi48_reg_read32(kRegCpRb0Rptr), wp = navi48_reg_read32(kRegCpRb0Wptr);
    // 0.0.359: "caught up" is RPTR == WPTR MODULO THE RING (gfx_dep.h n48_ring_caught_up; hp1 printed CP BEHIND
    // for 0xe380 / 0x8e380, a caught-up CP on a wrapped ring). Without a trusted ring size the verdict is withheld, not guessed.
    const uint32_t ringDw = gStall.ring;
    const char *cpState = ringDw ? (n48_ring_caught_up(rp, wp, ringDw) ? "CP caught up" : "CP BEHIND")
                                 : (rp == wp ? "CP caught up" : "ring size unknown - RPTR != WPTR may be a WRAP, not a lag");
    HWLOG("gfx-neuter: control %llu -> %s%s; frames %llu, IBs NOPed %llu, read-back mismatches %llu, not-an-IB %llu, over cap %llu, "
          "walk-stopped frames %llu, raced %llu; render drain state %u, GFX frames walked %llu; CP_RB0_RPTR %#x WPTR %#x (ring %#x "
          "dw, WPTR mod ring %#x: %s); ring exemptions SPARED %llu, refused under a record %llu",
          (unsigned long long)arg, gGfxNeuter ? "ARMED" : "off",
          st ? " (arming REFUSED: the render drain does not hold Apple's GFX ring this boot)" : "", (unsigned long long)gGn.frames,
          (unsigned long long)gGn.ibs, (unsigned long long)gGn.mismatches, (unsigned long long)gGn.notIb,
          (unsigned long long)gGn.overCap, (unsigned long long)gGn.walkStopFrames, (unsigned long long)gGn.raced, gRenderDrainState,
          (unsigned long long)gRd.framesWalked, rp, wp, ringDw, ringDw ? (wp & (ringDw - 1u)) : wp, cpState,
          (unsigned long long)gGn.exempted, (unsigned long long)(gGn.exemptRefused[N48_GFXN_EX_NOT_ARMED] +
          gGn.exemptRefused[N48_GFXN_EX_GATE] + gGn.exemptRefused[N48_GFXN_EX_USED] + gGn.exemptRefused[N48_GFXN_EX_NIB] +
          gGn.exemptRefused[N48_GFXN_EX_THREAD] + gGn.exemptRefused[N48_GFXN_EX_WALK] + gGn.exemptRefused[N48_GFXN_EX_FRAME] +
          gGn.exemptRefused[N48_GFXN_EX_POSITION] + gGn.exemptRefused[N48_GFXN_EX_IDENTITY] +
          gGn.exemptRefused[N48_GFXN_EX_BASE] + gGn.exemptRefused[N48_GFXN_EX_HEAPGEN]));   // build 0.0.495
    vm_fault_status_line("gfxneuter report");   // M4-WS-VMID-VALID: read-only, every report
    // 0.0.386: the host-page range guard's bound and its two reject counters, on EVERY read of this report,
    // because arm12's counters incremented before the 12-line cap and the boot total was therefore unobservable.
    gfxc_ramtop_line("gfxneuter report");
    gfxc_reject_line();
    // 0.0.389 (notes 881): Gap 1's switch and its asks/applied on EVERY read of this report, so a run never has to
    // infer from the recipe whether the armed path carried the raster delta.
    ra_report_line("gfxneuter report");
    // build 0.0.453 item 2 (Fix D): the per-draw raster switch and its scoreboard on EVERY read, same discipline.
    rd_report_line("gfxneuter report");
    // build 0.0.453 item 5 (Fix): the head-ACQUIRE_MEM switch on EVERY read, same discipline.
    descinvhead_report_line("gfxneuter report");
    // build 0.0.454: switch 48 on EVERY read, same discipline.
    tblreuse_report_line("gfxneuter report");
    // build 0.0.470: switch 51 on EVERY read, same discipline.
    t51_report_line("gfxneuter report");
    // build 0.0.455 item 1: switch 52 on EVERY read, same discipline.
    vsknown_report_line("gfxneuter report");
    // build 0.0.456 item 1: switch 53 on EVERY read, same discipline.
    mibreq_report_line("gfxneuter report");
    scissor499_report_line("gfxneuter report");   // build 0.0.499: no switch, on EVERY read
    tvscan_report_line("gfxneuter report");
    units_report_line("gfxneuter report");   // build 0.0.480: switch 55 on EVERY read, same discipline
    retry_report_line("gfxneuter report");   // build 0.0.481: switch 56 on EVERY read, same discipline
    would_report_line();
    // 0.0.390: the rule's switch and its whole scoreboard on EVERY read of this report, for the same
    // reason - so a run never has to infer from the recipe whether the replaced rung was in force.
    xp_report_line("gfxneuter report");
    // 0.0.421 (MIB-COMMIT B10): the MIB-0 census, on EVERY read of this report, whatever switch was thrown.
    mib0_report_line();
    // 0.0.430 ((a)/(c)): the census's two new read-only lines - the segment-stage refusal reasons, and where
    // the single-IB policy pass's time goes. Both print on every read, whatever switch was thrown.
    mib0_seg_report_line();
    xib_report_line("");   // build 0.0.505: switch 69's census (C4), on every read, whatever switch was thrown
    mib0_pol_report_line();
    // 0.0.434 (an internal design note Part 1): the same phases, accumulated separately for
    // nib >= 2 passes, on its own line beside the single-IB one above.
    mib0_pol2_report_line();
    // 0.0.446: the per-segment status counter for nib >= 2 frames (gfx_mibseg.h), report-read only.
    mibseg_report_lines();
    // build 0.0.474 (10B-COVERAGE.md Q4 item 4) — the three NEW boot-total counter lines (contract items 1-3;
    // item 4 already has one, see unkkeys_report_line's own comment), on every read, whatever switch was thrown.
    nseg0_report_line();
    mibseg_detail_report_line();
    unkkeys_report_line();
    // 0.0.433 (an internal design note): the MM-window priority counters, beside the policy phases line,
    // whatever switch (37) was thrown.
    mmprio_pol_report_line();
    // 0.0.434: program-identity cost, on every read, whatever switch (38) was thrown.
    pgmid_report_line();
    // 0.0.435: the copy-overlap refusal's live counters, on every read, whatever switch (39) was thrown.
    cguard_report_line();
    for (unsigned i = 0; i < kGfxnPids; i++)
        if (gGnPid[i].frames)
            HWLOG("gfx-neuter:   pid %d (%s): %llu frame(s), %llu IB(s) NOPed", gGnPid[i].pid, gGnPid[i].name,
                  (unsigned long long)gGnPid[i].frames, (unsigned long long)gGnPid[i].ibs);
    HWLOG("gfx-src: install state %u (1 installed, 2 refused); commit calls %llu = neutered %llu (%llu IBs) [WindowServer's, judged] + "
          "neutered NOT WindowServer's by owner %llu (%llu IBs) + translated %llu + "
          "refused %llu/%llu/%llu/%llu/%llu (not IB-list, [unused since 0.0.362], count, template, no template) + disarmed/other channel %llu; "
          "writeTail entries %llu, PUBLISHED BEFORE THE HOOK %llu", gGs.installState, (unsigned long long)gGs.calls,
          (unsigned long long)gGs.neuteredSubs, (unsigned long long)gGs.neuteredIbs, (unsigned long long)gGs.neuteredOtherSubs,
          (unsigned long long)gGs.neuteredOtherIbs, (unsigned long long)gGs.translated,
          (unsigned long long)gGs.refused[1], (unsigned long long)gGs.refused[2], (unsigned long long)gGs.refused[3],
          (unsigned long long)gGs.refused[4], (unsigned long long)gGs.refused[5], (unsigned long long)gGs.passDisarmed,
          (unsigned long long)gPub.entries, (unsigned long long)gPub.publishedEarly);
    gfxsrc_other_vmid_report();   // 0.0.359
    ws_ident_report();            // 0.0.362: WindowServer's identity, by owner
    // step 3 — the decision's own report: the three buckets per pid, the verdict histogram, the (pid, verdict, key) tally
    // and a sample of every distinct program no table holds. This is what a hardware run is read from.
    HWLOG("gfx-xlat: arm %u (0 off, 1 DECIDE, 2 COMMIT)%s; cache open %u (status %d), %u substitutable image(s); frames judged "
          "%llu = translated %llu + neutered %llu + shape-refused %llu; judged past the %u-frame mark %llu (no cap), lock busy %llu, "
          "reader other-context %llu (retired 0.0.362) / none %llu, program-table overflow %llu, scan overflow %llu, frames with no program %llu",
          gXdArm, st == 2 ? " (arming REFUSED: the source hook is not installed)"
                : st == 3 ? " (arming REFUSED: allocation or shader-cache open failed)"
                : st == 4 ? " (COMMIT REFUSED: see the line above)"
                : st3ContRefused ? " (DECIDE REFUSED: a continuous arm stands - see the CONTINUOUS lines above)" : "",
          gXdScOpen, gXdScStatus, gXdSubstN, (unsigned long long)gXd.frames, (unsigned long long)gXd.translated,
          (unsigned long long)gXd.neutered, (unsigned long long)gXd.refused, gXdFrameCap,
          (unsigned long long)gXdC.pastMark, (unsigned long long)gXdC.busy, (unsigned long long)gXdC.readerOther,
          (unsigned long long)gXdC.readerNone, (unsigned long long)gXdC.pgmOverflow, (unsigned long long)gXdC.scanOverflow,
          (unsigned long long)gXdC.noPgm);
    // 0.0.387 — THE PROGRAM TABLE'S OWN LINE. For four runs the frames that named more programs than
    // the table holds were tallied as `program-unknown key 0` and read as a shader wall: 285 of arm9's 517 and 282 of
    // arm13's 531 refusals. They are not a shader finding at all - NOT ONE of their programs was examined. The reason
    // now has its own name (`program-table-overflow`), its own frame counter and this line, so the two can never be
    // added together again. `program-table overflow` on the line above is the GATHER-EVENT count (per IB, and a frame
    // with several IBs raises it more than once); `frames refused` here is the frame count.
    HWLOG("gfx-xlat: program table - %u entries per frame (N48_XV_MAX_PGMS, raised from 16 in 0.0.387: the measured "
          "maximum over arm9's and arm13's captured IB bodies is 33 distinct programs in one frame, and 19 under the "
          "gather's own items[64] examination cap). FRAMES REFUSED AS `program-table-overflow` THIS BOOT: %llu. "
          "Gather events that hit a full table: %llu (per IB, so a multi-IB frame raises it more than once).",
          N48_XV_MAX_PGMS, (unsigned long long)gXdC.pgmTableOverflowFrames, (unsigned long long)gXdC.pgmOverflow);
    HWLOG("gfx-xlat:   a frame counted on the line above had NONE of its programs examined, so it is NOT evidence "
          "about any shader and must never be added to `program-unknown` - which is what four runs of logs were "
          "doing (notes 855). The item buffer feeding this table is still 64 items per IB and `scan overflow` above "
          "counts what it dropped; a frame that overflowed THAT still refuses later at `target-in-vram`.");
    // 0.0.351: the ring state, printed on EVERY read of this verb, so "the fields were filled" is a
    // recorded fact and "they were zero" is a recorded fact - never an absence either way. `segments with a ring
    // base 0 / without 0` means the policy pass never ran at all, which is its own finding and not a ring defect.
    HWLOG("gfx-ring: state at this read - %s, ring_va %#llx, gs_sgpr0_va %#llx (%s%s); liveness %s; policy "
          "segments translated WITH a ring base %llu, WITHOUT one %llu. A vertex stage translated with ring_va 0 "
          "stores its attributes to VA 0, so the second figure is the one that must be zero.",
          !gXdRing.opened ? "NEVER OPENED - `accel gfxneuter 3` has not armed this boot"
                          : (gXdRing.ring_va ? "FILLED" : "ZERO"),
          (unsigned long long)gXdRing.ring_va, (unsigned long long)gXdRing.gs_sgpr0_va,
          gXdRing.opened ? "reason: " : "", gXdRing.opened ? gfxsrc_ring_why(gXdRing.why) : "not opened",
          gXdRing.live ? "LIVE in the armed context's root" : "not live (a COMMIT prerequisite, not an address defect)",
          (unsigned long long)gXdRing.segsWithRing, (unsigned long long)gXdRing.segsWithout);
    // 0.0.352 — X1: the commit path's own report, printed on EVERY read so that "no frame was rewritten" is
    // a recorded fact and never an absence. `commits` is the only figure that means a client IB reached the CP as OUR stream;
    // while `accel gfxneuter 4` is refused it can only be 0, and a non-zero value with arm != 2 would be a defect.
    HWLOG("gfx-commit: one-shot %s; at arm time WindowServer's binding was binds %llu rebinds %llu unbinds %llu gone %llu, "
          "now %llu/%llu/%llu/%llu; spent for token seq %u.", n48_cm_shot_name(gXdShot.state),
          (unsigned long long)gXdShot.ws.binds, (unsigned long long)gXdShot.ws.rebinds,
          (unsigned long long)gXdShot.ws.unbinds, (unsigned long long)gXdShot.ws.gone,
          (unsigned long long)gWs.binds, (unsigned long long)gWs.rebinds, (unsigned long long)gWs.unbinds,
          (unsigned long long)gWs.gone, gXdShot.spent_seq);
    HWLOG("gfx-commit: arm %u (2 = COMMIT, set by `gfxneuter 4 | 1 << 8` as a ONE-SHOT, ), rehearsal mode %u, buffers %s/%s; candidates "
          "assembled %llu, not assembled %llu; gate reached %llu time(s) -> COMMITTED %llu; writes %llu (%llu dw), dwords "
          "that did not read back %llu. Rehearsal: %llu run(s) of %u, probe clean %llu, probe refused %llu. Last: %s "
          "(detail %#x, first bad dword %u) over VA %#llx len %u, %u segment(s).",
          gXdArm, gXdCommitMode, gXdNew ? "candidate" : "NO CANDIDATE", gXdBack ? "read-back" : "NO READ-BACK",
          (unsigned long long)gXdCm.built, (unsigned long long)gXdCm.buildRefused, (unsigned long long)gXdCm.attempts,
          (unsigned long long)gXdCm.commits, (unsigned long long)gXdCm.writes, (unsigned long long)gXdCm.writeDwords,
          (unsigned long long)gXdCm.mismatchDwords, (unsigned long long)gXdCm.dryRuns, kXdCommitMax,
          (unsigned long long)gXdCm.dryClean, (unsigned long long)gXdCm.dryDirty, n48_cm_reason_name(gXdCm.lastReason),
          gXdCm.lastDetail, gXdCm.lastFirstBad, (unsigned long long)gXdCm.lastVa, gXdCm.lastN, gXdCm.lastNseg);
    for (uint32_t r = 0; r < N48_CM_REASONS; r++)
        if (gXdCm.byReason[r])
            HWLOG("gfx-commit:   %-20s %llu frame(s)", n48_cm_reason_name(r), (unsigned long long)gXdCm.byReason[r]);
    // 0.0.353 — X9: the dependency, printed on EVERY read, because "no surface was left stale" must be a recorded
    // fact and never an absence. The world is what the gate judges; the witness below it is the instrument, and its rows are
    // the surfaces a later, reviewed narrowing of target-in-vram would have to account for.
    {
        n48_dep_world dw {};
        n48_dep_src ds {};
        gfxsrc_dep_gather(ds, 0u, true);
        {   // the verb is outside the hook: whatever is unattributed right now is at most one submission in flight
            const uint64_t attributed = ds.v[N48_DEPC_SRC_NEUTERED] + ds.v[N48_DEPC_SRC_NEUTERED_OTHER] +
                                        ds.v[N48_DEPC_SRC_TRANSLATED] + ds.v[N48_DEPC_SRC_PASS_DISARMED] +
                                        ds.v[N48_DEPC_SRC_REFUSED1] + ds.v[N48_DEPC_SRC_REFUSED2] + ds.v[N48_DEPC_SRC_REFUSED3] +
                                        ds.v[N48_DEPC_SRC_REFUSED4] + ds.v[N48_DEPC_SRC_REFUSED5];
            ds.inflight = (ds.v[N48_DEPC_SRC_CALLS] == attributed + 1u) ? 1u : 0u;
        }
        n48_dep_fill(&ds, &gXdMonoVerb, &dw);
        uint64_t dd = 0u;
        const uint32_t dr = n48_dep_check(&dw, &dd);
        HWLOG("gfx-dep: X9 - the world is %s (detail %#llx), so a frame may%s commit. Dropped writes: source neuter %llu "
              "submission(s), ring neuter %llu IB(s), walk-stopped/raced frames %llu; targets that did not resolve %llu; record "
              "incomplete by %llu (witness overflow %llu + targets past the eighth %llu). A COUNT of one refuses: one dropped "
              "submission is one surface a later frame may sample.",
              n48_dep_reason_name(dr), (unsigned long long)dd, dr == N48_DEP_OK ? "" : " NOT",
              (unsigned long long)dw.source_neuters, (unsigned long long)dw.ring_neuters,
              (unsigned long long)dw.neuter_other, (unsigned long long)dw.targets_unknown,
              (unsigned long long)dw.witness_over, (unsigned long long)gXdDep.over, (unsigned long long)gXdDepTrunc);
        // 0.0.372: X9-F, on its OWN line - the X9 verdict line above is already near n48log's 512-byte cap
        // ( lost one to exactly that), and this is the line that says whether the count above was weakened at all.
        HWLOG("gfx-dep: X9-F (pre-baseline forgiveness, ) is %s; verdict %u (%s), FORGIVEN %llu of the %llu "
              "source-neutered submission(s) counted, so the class above reads %llu. Latch: granted %u, withdrawn %u, "
              "amount %llu. `accel gfxneuter 15` prints the whole request.",
              gXdForgive ? "ON" : "OFF (the default; nothing is forgiven and the count above is 0.0.371's)",
              ds.fg_clause, n48_fg_clause_name(ds.fg_clause), (unsigned long long)dw.forgiven,
              (unsigned long long)(ds.v[N48_DEPC_SRC_NEUTERED] + ds.v[N48_DEPC_SRC_NEUTERED_OTHER]),
              (unsigned long long)dw.source_neuters, gFgLatch.granted, gFgLatch.withdrawn,
              (unsigned long long)gFgLatch.amount);
        // build 0.0.523 (switch 77): the ring-neuter forgiveness on its OWN line, X9-F's reason (the verdict line above is
        // near the 512-byte cap): the class above after the subtraction, the raw count, what was forgiven, the verdict.
        HWLOG(N48_RN_X9_FMT, gRnOn ? "ON" : "OFF (the default; nothing is forgiven)", (unsigned long long)dw.ring_neuters,
              (unsigned long long)ds.v[N48_DEPC_GN_IBS], (unsigned long long)dw.rn_forgiven, ds.rn_clause,
              dw.consumer_enumerated, dw.r5_mode);
        // 0.0.358: X9 v2 - every class, every observer, every identity, printed on every read.
        HWLOG("gfx-dep: v2 observers %#x of %#x required (SRC %u RING %u SDMA %u STALL %u EARLY %u; EARLY from the arm-time walk "
              "of [0..%llu): %u packet(s), %u IB(s), %s%s); identities failing %#llx (1 source, 2 ring IBs, 4 ring NOP, 8 ring "
              "frames, 0x10 drain, 0x20 snapshot, 0x40 stall, 0x80 ring exemptions > source translations); counters that went down: %llu "
              "fill(s)",
              dw.observers, N48_DEP_OBS_REQUIRED, !!(dw.observers & N48_DEP_OBS_SRC), !!(dw.observers & N48_DEP_OBS_RING),
              !!(dw.observers & N48_DEP_OBS_SDMA), !!(dw.observers & N48_DEP_OBS_STALL), !!(dw.observers & N48_DEP_OBS_EARLY),
              (unsigned long long)gRd.preWptr, gRd.prePackets, gRd.preIbs, gRd.preWrapped ? "WRAPPED" : "not wrapped",
              gRd.preStopped ? ", walk STOPPED" : "", (unsigned long long)dw.unaccounted, (unsigned long long)dw.nonmonotone);
        // 0.0.368: RULE E1's verdict on its OWN line, again at every X9 read, so a log read long after arming
        // still says WHY EARLY is or is not live. Short by construction: (b) - the 512-byte line cap truncated.
        HWLOG("gfx-dep: RULE E1 at arm time: %s, clause %u %s -> EARLY is %s",
              gRd.preE1 ? "PASS" : "REFUSED", gRd.preE1Clause, n48_e1_clause_name(gRd.preE1Clause),
              (dw.observers & N48_DEP_OBS_EARLY) ? "LIVE" : "NOT live");
        HWLOG("gfx-dep: v2 classes - GFX ESCAPED %llu (source passed %llu/%llu/%llu/%llu/%llu, ring NOP mismatch %llu not-IB %llu "
              "over %llu, walk stops %llu, unusable %llu, published early %llu); GFX NATIVE %llu (disarmed %llu, IBs walked unarmed "
              "%llu); SDMA UNTRANSLATED %llu; SDMA ACK WAITS REMOVED %llu (kept %llu, mode %s); RING RESETS %llu (GFX %llu, SDMA "
              "%llu); ENGINE STALLS %llu (parked %llu, unreadable %llu, of %llu samples). Source NEUTERED other-VMID %llu "
              "submission(s) / %llu IB(s); ring IBs of another VMID found %llu, NOPed within `IBs NOPed`. RING EXEMPTIONS "
              "(0.0.359, COMMIT only) %llu spared of %llu source translation(s).",
              (unsigned long long)dw.gfx_escaped, (unsigned long long)ds.v[N48_DEPC_SRC_REFUSED1],
              (unsigned long long)ds.v[N48_DEPC_SRC_REFUSED2], (unsigned long long)ds.v[N48_DEPC_SRC_REFUSED3],
              (unsigned long long)ds.v[N48_DEPC_SRC_REFUSED4], (unsigned long long)ds.v[N48_DEPC_SRC_REFUSED5],
              (unsigned long long)ds.v[N48_DEPC_GN_MISMATCH], (unsigned long long)ds.v[N48_DEPC_GN_NOT_IB],
              (unsigned long long)ds.v[N48_DEPC_GN_OVER], (unsigned long long)ds.v[N48_DEPC_RING_WALK_STOPS],
              (unsigned long long)ds.v[N48_DEPC_RING_UNUSABLE], (unsigned long long)ds.v[N48_DEPC_RING_PUBLISHED_EARLY],
              (unsigned long long)dw.gfx_native, (unsigned long long)ds.v[N48_DEPC_SRC_PASS_DISARMED],
              (unsigned long long)ds.v[N48_DEPC_RING_IBS_NATIVE], (unsigned long long)dw.sdma_untranslated,
              (unsigned long long)dw.sdma_waits_removed, (unsigned long long)ds.v[N48_DEPC_DX_POLLS_KEPT],
              gDxAckReal == 1u ? "REAL" : "neutered", (unsigned long long)dw.ring_resets,
              (unsigned long long)ds.v[N48_DEPC_RING_BACKWARDS], (unsigned long long)ds.v[N48_DEPC_DX_BACKWARDS],
              (unsigned long long)dw.engine_stalls, (unsigned long long)ds.v[N48_DEPC_STALLS],
              (unsigned long long)ds.v[N48_DEPC_STALL_UNREADABLE], (unsigned long long)ds.v[N48_DEPC_STALL_SAMPLES],
              (unsigned long long)gGs.neuteredOtherSubs, (unsigned long long)gGs.neuteredOtherIbs,
              (unsigned long long)gRd.otherVmidIbs, (unsigned long long)ds.v[N48_DEPC_GN_EXEMPT],
              (unsigned long long)ds.v[N48_DEPC_SRC_TRANSLATED]);
        HWLOG("gfx-dep:   witness (INSTRUMENT, not an input) - %u row(s) of %u, %llu note(s), %llu repeat(s), %llu "
              "unresolved. Keyed by PHYSICAL page, so one IOSurface under two VAs is one row.",
              gXdDep.used, N48_DEP_ROWS, (unsigned long long)gXdDep.notes, (unsigned long long)gXdDep.dups,
              (unsigned long long)gXdDep.unresolved);
        for (uint32_t i = 0; i < gXdDep.used && i < N48_DEP_ROWS; i++)
            HWLOG("gfx-dep:     VA %#llx -> page %#llx (%s, %s), %llu refused frame(s), first refused at %s, pid %d",
                  (unsigned long long)gXdDep.row[i].va, (unsigned long long)gXdDep.row[i].page,
                  gXdDep.row[i].resolved ? "resolved" : "NOT RESOLVED",
                  gXdDep.row[i].is_sys ? "host memory" : "device VRAM", (unsigned long long)gXdDep.row[i].hits,
                  n48_xv_reason_name(gXdDep.row[i].verdict), gXdDep.row[i].pid);
    }
    HWLOG("gfx-xlat: policy pass - ran %llu, eligible %llu (1 in %u), skipped because an earlier reason decided the frame "
          "%llu, skipped by sampling %llu. It runs only where it could change the verdict.",
          (unsigned long long)gXdC.policyRuns, (unsigned long long)gXdC.policyEligible, gXdPolicyEvery,
          (unsigned long long)gXdC.policySkippedEarly, (unsigned long long)gXdC.policySkippedSample);
    HWLOG("gfx-xlat: program memo - %u row(s) of %u, epoch %llu (residency copies), hits %llu, misses %llu (= programs actually "
          "read), stores %llu, refused as 'bytes are ours' %llu, over the table %llu, drops %llu, stale rows %llu",
          gXdMemo.used, N48_SD_MEMO_ROWS, (unsigned long long)gXdMemo.epoch, (unsigned long long)gXdMemo.hits,
          (unsigned long long)gXdMemo.misses, (unsigned long long)gXdMemo.stores, (unsigned long long)gXdMemo.not_stored,
          (unsigned long long)gXdMemo.evictions, (unsigned long long)gXdMemo.drops, (unsigned long long)gXdMemo.stale);
    for (uint32_t i = 0; i < gXd.used; i++) {
        const n48_sd_pid_row &r = gXd.row[i];
        HWLOG("gfx-xlat:   pid %d (%s): %llu frame(s), %llu IB(s) - TRANSLATED %llu, neutered %llu, refused %llu",
              r.pid, r.name, (unsigned long long)r.frames, (unsigned long long)r.ibs,
              (unsigned long long)r.out[N48_SD_TRANSLATED], (unsigned long long)r.out[N48_SD_NEUTERED],
              (unsigned long long)r.out[N48_SD_REFUSED]);
        for (uint32_t v = 0; v < N48_XV_REASONS; v++)
            if (r.by_reason[v])
                HWLOG("gfx-xlat:     %-24s %llu frame(s)", n48_xv_reason_name(v), (unsigned long long)r.by_reason[v]);
    }
    for (uint32_t i = 0; i < gXd.keys.used; i++) {
        const n48_xv_row &k = gXd.keys.row[i];
        HWLOG("gfx-xlat:   tally pid %d verdict %s key %#018llx: %llu frame(s)", k.pid, n48_xv_reason_name(k.verdict),
              (unsigned long long)k.key, (unsigned long long)k.frames);
    }
    if (gXd.keys.overflow) HWLOG("gfx-xlat:   tally OVERFLOW %llu (more than %u distinct (pid, verdict, key) rows)",
                                 (unsigned long long)gXd.keys.overflow, N48_XV_TALLY_ROWS);
    if (gXdRes.asked)
        HWLOG("gfx-xlat: identity resolver - asked %llu, matched %llu, no identity %llu, unreadable %llu; last stage %u "
              "VA %#llx -> %s. A segment whose program has no identity is REFUSED, never guessed.",
              (unsigned long long)gXdRes.asked, (unsigned long long)gXdRes.matched, (unsigned long long)gXdRes.unmatched,
              (unsigned long long)gXdRes.readFail, gXdRes.lastStage, (unsigned long long)gXdRes.lastVa,
              gXdRes.lastId >= 0 ? xlat12_shader_id_name(gXdRes.lastId) : "no identity");
    if (gXdRes.asked)
        HWLOG("gfx-xlat:   descriptor rung %s: of the matched programs %llu read NO client descriptor and %llu DO (image "
              "or non-ring buffer, or unproven) - nothing on this path translates one, so a frame binding one refuses at "
              "`descriptor` (detail 0x1CIII: class C, identity III)", gXdDescRung ? "ON" : "OFF",
              (unsigned long long)gXdRes.descFree, (unsigned long long)gXdRes.descBad);
    // 0.0.317: the witnesses. `unmatched` above is the SUM of "no row" and "row refused by its profile
    // call"; the split is printed here, and each distinct address the resolver could not identify is named with what
    // the blob still says about it. `sc SC_OK ... name <n>` means the bytes are APPLE'S and the blob knows the
    // program - it is a row we do not ship. `ours 1` means the bytes are one of OUR substituted images with no row.
    // `sc miss 3 (NOKEY)` with `ours 0` is the one answer that would mean the list REGENERATES: a program nothing in
    // our record has ever named.
    if (gXdRes.unmatched)
        HWLOG("gfx-xlat:   of %llu unmatched ask(s): %llu had NO identity row, %llu had a row whose profile call "
              "refused it; %u distinct address(es) recorded below, %llu beyond the table",
              (unsigned long long)gXdRes.unmatched, (unsigned long long)(gXdRes.unmatched - gXdRes.profileFail),
              (unsigned long long)gXdRes.profileFail, gXdMissN, (unsigned long long)gXdMissOver);
    // 0.0.318: say the arena gate's state on every read, so "we did not relocate" is a recorded fact and
    // not an absence. `suppressed` non-zero means the blob still ships something that does not fit its allocation.
    HWLOG("gfx-xlat:   arena gate %s - vertex asks %llu, placements found %llu, placements USED %llu, SUPPRESSED %llu. "
          "In-place substitution keeps the mapVA root write and SQ fetch from OUR leaves off the critical path; a "
          "suppressed placement refuses the segment rather than aiming a draw at a program that may be unmapped or "
          "unfetchable (READABLE was proven, EXECUTABLE never was).",
          gXdRelocUse ? "ON" : "OFF (0.0.318 default)", (unsigned long long)gXdRes.relocAsked,
          (unsigned long long)(gXdRes.relocPlaced + gXdRes.relocSuppressed), (unsigned long long)gXdRes.relocPlaced,
          (unsigned long long)gXdRes.relocSuppressed);
    // 0.0.322: every distinct colour target these frames named, and where its first page lives.
    // `sys 1` is host memory, which WindowServer's CPU compositor can read; `sys 0` is VRAM, which it cannot, and is
    // the whole of the `target-in-vram` rung. The VA is here so a later run can ask whether that same address is
    // SAMPLED by another frame - the difference between "pixels nobody reads" and "an intermediate we would be
    // refusing while translating its consumer".
    for (uint32_t i = 0; i < gXdTgtN; i++) {
        const auto &t = gXdTgt[i];
        HWLOG("gfx-xlat:   COLOUR TARGET slot %u VA %#llx x%u - page %#llx, readable %u, sys %u (%s)",
              t.slot, (unsigned long long)t.va, t.hits, (unsigned long long)t.page, t.readable, t.isSys,
              !t.readable ? "UNREADABLE through the submitter's page table"
                          : (t.isSys ? "host memory - the CPU compositor can read it"
                                     : "VRAM - the CPU compositor CANNOT read it: this is the target-in-vram rung"));
        // 0.0.350: the SAME address in the display shim's coordinate. `pipeshim: ... plane 0 ...
        // VidMemory VRAM %#llx` prints a VRAM offset; so does this line. If they are equal, the frame this build
        // NOPed was drawing into the very buffer the shim presents, and the empty surface of is OUR doing.
        HWLOG("gfx-xlat:   TARGET-VS-PLANE slot %u VA %#llx -> VRAM OFFSET %#llx (%s) - compare with the pipeshim "
              "plane 0 'VidMemory VRAM' of the same run", t.slot, (unsigned long long)t.va,
              (unsigned long long)t.voff, t.voffOk ? "converted" : (t.isSys ? "host memory, no VRAM offset"
                                                                           : "NOT CONVERTIBLE - do not compare"));
    }
    if (gXdTgtOver) HWLOG("gfx-xlat:   colour targets beyond the table: %llu", (unsigned long long)gXdTgtOver);
    for (uint32_t i = 0; i < gXdMissN; i++) {
        const auto &m = gXdMiss[i];
        HWLOG("gfx-xlat:   NO-IDENTITY #%u stage %u VA %#llx x%llu - read %u dw, gfx10 L %u, gfx12 L %u, key10 %#018llx; "
              "sc st %d ver %u miss %u flags %#x stage %u key %#018llx name '%s'; ours %u key %#018llx; "
              "head %08x %08x %08x %08x %08x %08x %08x %08x",
              i, m.stage, (unsigned long long)m.va, (unsigned long long)m.hits, m.got, m.l10, m.l12,
              (unsigned long long)m.key10, (int)m.scSt, m.scVer, m.scMiss, m.scFlags, m.scStage,
              (unsigned long long)m.scKey, m.name, m.oursHit, (unsigned long long)m.oursKey,
              m.head[0], m.head[1], m.head[2], m.head[3], m.head[4], m.head[5], m.head[6], m.head[7]);
    }
    if (gReloc.used || gRelocS.uploads || gRelocS.lookups)
        HWLOG("gfx-reloc: arena %u row(s), %u of %u bytes, carve %#llx epoch %llu; uploads %llu (%llu B), reused %llu, "
              "write failures %llu, read-back mismatches %llu, resets %llu; lookups %llu of which found a placement %llu; "
              "arena identities: %llu known, %llu unknown; resolver answered %llu ask(s) from the arena, %llu stage(s) "
              "export no parameters and are under the interpolation guard. "
              "draw resolver: %llu vertex ask(s), %llu with a placement, %llu of those with NO identity row - "
              "which is EXPECTED and DELIBERATE: no row is shipped for the relocated program while it still drops "
              "Apple's one parameter export, so a NON-ZERO figure here is the designed state, not "
              "a defect, and a ZERO with placements > 0 would mean a row matched APPLE's bytes and the table is wrong",
              gReloc.used, gReloc.cursor, XLAT12_RELOC_ARENA_BYTES, (unsigned long long)gReloc.carve,
              (unsigned long long)gReloc.epoch, (unsigned long long)gRelocS.uploads, (unsigned long long)gRelocS.bytes,
              (unsigned long long)gRelocS.reused, (unsigned long long)gRelocS.writeFail,
              (unsigned long long)gRelocS.mismatched, (unsigned long long)gReloc.resets,
              (unsigned long long)gRelocS.lookups, (unsigned long long)gRelocS.lookupHits,
              (unsigned long long)gRelocS.idsKnown, (unsigned long long)gRelocS.idsUnknown,
              (unsigned long long)gXdRes.relocIdUsed, (unsigned long long)gXdRes.dropsParams,
              (unsigned long long)gXdRes.relocAsked, (unsigned long long)gXdRes.relocPlaced,
              (unsigned long long)gXdRes.relocNoId);
    for (uint32_t i = 0; i < gXd.nsample; i++) {
        const n48_sd_sample &s = gXd.sample[i];
        HWLOG("gfx-xlat:   UNKNOWN program pid %d stage %u VA %#llx key %#018llx L %u head %08x %08x %08x %08x %08x %08x %08x %08x",
              s.pid, s.stage, (unsigned long long)s.va, (unsigned long long)s.key, s.extent, s.head[0], s.head[1], s.head[2],
              s.head[3], s.head[4], s.head[5], s.head[6], s.head[7]);
    }
    if (gXd.sample_overflow) HWLOG("gfx-xlat:   unknown-program samples beyond the ring or repeated: %llu",
                                   (unsigned long long)gXd.sample_overflow);
    const uint64_t refusedAll = gGs.refused[1] + gGs.refused[2] + gGs.refused[3] + gGs.refused[4] + gGs.refused[5];
    // 0.0.279: [0] armed | source install state << 8, [3] ring read-back mismatches | not-an-IB << 20 | over cap << 40,
    // [4] source-neutered submissions, [5] source-neutered IBs, [6] source refusals | walk-stopped frames << 32,
    // [9] drain state | published-before-hook << 32, [12] last len | raced << 32 (others as 0.0.278).
    // 0.0.359: [7] CP_RB0_RPTR | the stall detector's trusted ring size in dwords << 32 (0 = unknown), so the CLI
    // can say "caught up" modulo the ring instead of printing CP BEHIND for a wrapped ring; it decodes the two fields by name.
    const uint64_t v[13] = { (uint64_t)gGfxNeuter | ((uint64_t)gGs.installState << 8), gGn.frames, gGn.ibs,
                             gGn.mismatches | (gGn.notIb << 20) | (gGn.overCap << 40), gGs.neuteredSubs + gGs.neuteredOtherSubs,
                             gGs.neuteredIbs + gGs.neuteredOtherIbs,
                             refusedAll | (gGn.walkStopFrames << 32), (uint64_t)rp | ((uint64_t)gStall.ring << 32), wp,
                             (uint64_t)gRenderDrainState | (gPub.publishedEarly << 32),
                             gRd.framesWalked, gGn.lastVa, (uint64_t)gGn.lastLen | (gGn.raced << 32) };
    if (out) for (unsigned i = 0; i < count && i < 13; i++) out[i] = v[i];
    return st;
}

// 0.0.286: the display-pipe safety core's GFX-ring guard, defence in depth behind the per-instance pipe and display
// hooks (DisplayPipeGuard.cpp). While armed, every type-3 WRITE_DATA (op 0x37) this writeTail walk meets is classified by
// n48_dpg_classify; a register write (DST_SEL 0) into a DCN 4.1 window is rewritten IN THE RING into a same-length NOP before
// Apple's doorbell store, read back, counted and sampled. Rule 93 applies: the CP may already have been told about these dwords,
// so the CP_RB0_WPTR at rewrite time is logged beside the packet's ring position. Other WRITE_DATAs are only counted.
static struct {
    volatile uint32_t armed;
    uint64_t writeData, regOk, other, shortBody, display, nopped, mismatches, logged;
    uint32_t lastReg, lastVal;
} gDpgWd {};

static void dpg_writedata_check(void *cpu, const volatile uint32_t *g, uint64_t from, uint64_t i, uint64_t n, uint32_t size,
                                uint32_t h, uint32_t cnt) {
    gDpgWd.writeData++;
    uint32_t body[2] = { 0, 0 };
    uint32_t avail = 0;
    for (uint32_t k = 0; k < 2u && k <= cnt && i + 1u + k < n; k++, avail++) body[k] = g[(from + i + 1u + k) % size];
    uint32_t reg = 0;
    const int cls = n48_dpg_classify(h, body, avail, &reg);
    if (cls == N48_DPG_WD_REG_OK) { gDpgWd.regOk++; return; }
    if (cls == N48_DPG_WD_OTHER) { gDpgWd.other++; return; }
    if (cls != N48_DPG_WD_REG_DISPLAY) { gDpgWd.shortBody++; return; }
    gDpgWd.display++;
    const uint32_t nop = n48_dpg_nop_for(h);
    const uint64_t pos = (from + i) % size;
    const uint32_t val = (i + 4u < n && cnt >= 3u) ? g[(from + i + 4u) % size] : 0u;
    if (nop) {
        volatile uint32_t *w = reinterpret_cast<volatile uint32_t *>(cpu);
        w[pos] = nop;
        if (w[pos] == nop) gDpgWd.nopped++; else gDpgWd.mismatches++;
    }
    gDpgWd.lastReg = reg; gDpgWd.lastVal = val;
    if (gDpgWd.logged < 16u) {
        gDpgWd.logged++;
        char pn[20] = { 0 };
        proc_selfname(pn, (int)sizeof(pn));
        HWLOG("dpg-writedata: DISPLAY-REGISTER WRITE_DATA #%llu at ring dword %#llx (header %#010x, %u body dwords) reg %#x value %#x "
              "from pid %d (%s) -> %s; CP_RB0_WPTR %#x RPTR %#x at rewrite", (unsigned long long)gDpgWd.display,
              (unsigned long long)pos, h, cnt + 1u, reg, val, proc_selfpid(), pn,
              nop ? "NOPed in the ring (same length)" : "NOT a WRITE_DATA header?", navi48_reg_read32(kRegCpRb0Wptr),
              navi48_reg_read32(kRegCpRb0Rptr));
    }
}

bool hw_hook_gfx_ring_hooked(void) { return gGfxRingHooked != nullptr && gRenderDrainLock != nullptr; }

// mode 1 arms (refused, status 1, unless the GFX writeTail hook is installed), 0 reads. out[0] armed, [1] WRITE_DATAs walked,
// [2] register writes outside DCN, [3] non-register, [4] short, [5] DCN-register writes, [6] NOPed, [7] read-back mismatches,
// [8] last reg, [9] last value, [10] GFX frames walked, [11] render drain state.
uint32_t hw_hook_dpg_writedata(uint32_t mode, uint64_t *out, unsigned count) {
    uint32_t st = 0;
    if (mode == 1) {
        if (hw_hook_gfx_ring_hooked()) gDpgWd.armed = 1; else st = 1;
    }
    const uint64_t v[12] = { gDpgWd.armed, gDpgWd.writeData, gDpgWd.regOk, gDpgWd.other, gDpgWd.shortBody, gDpgWd.display,
                             gDpgWd.nopped, gDpgWd.mismatches, gDpgWd.lastReg, gDpgWd.lastVal, gRd.framesWalked, gRenderDrainState };
    if (mode == 1)
        HWLOG("dpg-writedata: arm -> %s (%s); windows [0x12,0x60) [0x100,0x860) [0x34c0,0x7000) [0x9000,0xa000)",
              st ? "REFUSED" : "ARMED", st ? "the GFX writeTail hook is not installed this boot" : N48_DPG_TOKEN);
    if (out) for (unsigned i = 0; i < count && i < 12; i++) out[i] = v[i];
    return st;
}

// 0.0.358: the WRITE_DATA instrument, called by n48_gfxn_walk on every type-3 packet in walk order - the same
// call, at the same point, the walk loop made inline until 0.0.357.
struct GfxWalkCtx { void *cpu; const volatile uint32_t *g; uint64_t from, n; uint32_t size; };
static void gfx_walk_pkt(void *ctx, uint64_t i, uint32_t h, uint32_t cnt) {
    if (((h >> 8) & 0xFFu) != N48_PM4_OP_WRITE_DATA || !gDpgWd.armed) return;
    const GfxWalkCtx *c = static_cast<const GfxWalkCtx *>(ctx);
    dpg_writedata_check(c->cpu, c->g, c->from, i, c->n, c->size, h, cnt);
}

static uint64_t hook_gfxWriteTail(void *self) {
    typedef uint64_t (*Fn)(void *);
    if (self != gGfxRingHooked || !gRenderDrainLock || !gOrigRingWriteTail)
        return gOrigRingWriteTail ? reinterpret_cast<Fn>(gOrigRingWriteTail)(self) : 0;
    IOLockLock(gRenderDrainLock);
    gRd.calls++;
    const char *r = reinterpret_cast<const char *>(self);
    const uint64_t wptr = *reinterpret_cast<const volatile uint64_t *>(r + 0x58);
    // 0.0.279: the publish instrument, at entry. The ring's tail write-back (+0xc8, bytes, what writeTail stores)
    // and the second write-back (+0xb0, dwords, what AMDRTRing::syncTailWriteback @0xbe1bcb2 stores when +0xa4 bit 0 is set).
    {
        gPub.entries++;
        const uint32_t sizeNow = *reinterpret_cast<const uint32_t *>(r + kRingSizeOff);
        const void *wbC8 = *reinterpret_cast<void *const *>(r + kRingTailWbOff);
        const void *wbB0 = *reinterpret_cast<void *const *>(r + 0xb0);
        const uint64_t vC8 = reinterpret_cast<uintptr_t>(wbC8) >= kKernelHalfBase ? *reinterpret_cast<const volatile uint64_t *>(wbC8) : ~0ull;
        const uint64_t vB0 = reinterpret_cast<uintptr_t>(wbB0) >= kKernelHalfBase ? *reinterpret_cast<const volatile uint64_t *>(wbB0) : ~0ull;
        const uint32_t cpw = navi48_reg_read32(kRegCpRb0Wptr), cpr = navi48_reg_read32(kRegCpRb0Rptr);
        // 0.0.358: the stall detector's sample, from the same two reads.
        if (gStall.armed) {
            const uint64_t before = gStall.stalls;
            n48_stall_note(&gStall, cpr, cpw, drain_now_us(), kStallUs);
            if (gStall.stalls != before && gStall.stalls <= 8u)
            {
                HWLOG("gfx-stall: CP PARKED - CP_RB0_RPTR %#x has not moved for more than %llu ms while WPTR is %#x (stall %llu; "
                      "X9 v2 refuses from here on)", cpr, (unsigned long long)(kStallUs / 1000u), cpw,
                      (unsigned long long)gStall.stalls);
                if (gVmFaultLines < 8u) { gVmFaultLines++; vm_fault_status_line("CP PARKED"); }   // M4-WS-VMID-VALID, read-only
            }
        }
        // Ahead of what the hook has walked, and not beyond Apple's own ring wptr (a lagging register reads BEHIND, not ahead).
        // 0.0.359: compared in the UNWRAPPED space CP_RB0_WPTR reads in (gfx_dep.h n48_cp_told_past). 0.0.358
        // compared that register with positions reduced modulo the ring, so after the first wrap this could never fire.
        const bool early = sizeNow != 0u && n48_cp_told_past(cpw, gGfxDone, wptr);
        if (early) gPub.publishedEarly++;
        if ((early && gPub.loggedEarly < 16u) || gPub.loggedCalls < 6u) {
            if (early) gPub.loggedEarly++; else gPub.loggedCalls++;
            char pn[20] = { 0 };
            proc_selfname(pn, (int)sizeof(pn));
            HWLOG("gfx-pub: writeTail ENTRY #%llu on the thread of pid %d (%s): ring wptr %llu, walked-to %llu, CP_RB0_WPTR %#x RPTR %#x, "
                  "tail write-back +0xc8 %#llx (writeTail stores wptr << shift, shift +0xa0 = %u), write-back +0xb0 %#llx "
                  "(syncTailWriteback's, when +0xa4 bit 0), ring flags +0xa4 %#x%s",
                  (unsigned long long)gPub.entries, proc_selfpid(), pn, (unsigned long long)wptr, (unsigned long long)gGfxDone, cpw, cpr,
                  (unsigned long long)vC8, (unsigned)*reinterpret_cast<const uint8_t *>(r + 0xa0), (unsigned long long)vB0,
                  *reinterpret_cast<const uint32_t *>(r + 0xa4),
                  early ? " - PUBLISHED BEFORE THE HOOK: the CP was told about dwords this hook has not walked" : "");
        }
    }
    const uint32_t size = *reinterpret_cast<const uint32_t *>(r + kRingSizeOff);
    void *cpu = *reinterpret_cast<void *const *>(r + kRingCpuBufOff);
    // 0.0.271: live2 lost the whole render drain here. This condition carried the SDMA drain's
    // `size <= kDxMaxDwords` (65536), but Apple's GFX ring is 0x80000 bytes = 131072 dwords ([36] startEngineQueue(queue=9
    // inst=0) size=0x80000), so every frame was skipped with no line and no counter - rule 72's own failure. The walk
    // reads the ring in place and copies nothing, so it needs no such bound; every skip is now counted and sampled.
    const bool usable = wptr > gGfxDone && size != 0u && size <= (1u << 24) && cpu &&
                        reinterpret_cast<uintptr_t>(cpu) >= kKernelHalfBase;
    if (!usable) {
        // build 0.0.527 (SKIP82.md item 4, X2): new ring work this hook does not walk runs un-NOPed: every switch-82 entry.
        if (gN48Sk82Live && wptr != gGfxDone) navi48_sk82_ev(N48_SK82_EV_RUN, 0u, 0u);
        if (gN48D84Live && wptr != gGfxDone) navi48_d84_unknown();   // 0.0.529 fix pass MF-1/S3: un-walked client work
        // 0.0.358 (M4-X9-COMPLETE.md C11): wptr BELOW the walked mark is Apple resetting the ring, not "no new work".
        // Until 0.0.357 nothing resynced, so every frame until wptr passed the old mark went unwalked AND un-NOPed. It is now
        // counted (X9 v2 refuses on it) and, ONLY while the neuter is armed - where the walk's one action on an IB is a NOP -
        // resynced, so the walk resumes at the next frame. The frame at hand (whose start is unknown) is not walked. Disarmed,
        // the old behaviour stands, so the suite route can never see a frame it would not have seen before.
        if (wptr < gGfxDone) {
            gRd.backwards++;
            if (gRd.backwards <= 4u)
                HWLOG("render-drain: GFX ring+0x58 went BACKWARDS %llu -> %llu (Apple reset the ring) - %s (backwards %llu)",
                      (unsigned long long)gGfxDone, (unsigned long long)wptr,
                      gGfxNeuter == 1u ? "RESYNCED: the walk resumes at the next frame; this one is not walked"
                                       : "not armed: not resynced (0.0.357 behaviour)", (unsigned long long)gRd.backwards);
            if (gGfxNeuter == 1u) { gGfxDone = wptr; gRd.resyncs++; }
        } else if (wptr == gGfxDone) gRd.noNewWork++; else gRd.unusable++;
        if (wptr > gGfxDone && gRd.unusable <= 4)
            HWLOG("render-drain: GFX writeTail SKIPPED - ring size %u dwords, cpu %p, wptr %llu, done %llu (unusable %llu)",
                  size, cpu, (unsigned long long)wptr, (unsigned long long)gGfxDone, (unsigned long long)gRd.unusable);
    }
    if (usable) {
        uint64_t n = wptr - gGfxDone;
        if (n > size) n = size;
        const uint64_t from = wptr - n;
        const volatile uint32_t *g = reinterpret_cast<const volatile uint32_t *>(cpu);
        // 0.0.358: the walk is gfx_neuter.h's n48_gfxn_walk (host-tested against a frozen copy of this loop as it
        // was). It records INDIRECT_BUFFERs of ANY VMID; the VMID-2 list, count and first IB are exactly the old walk's.
        GfxWalkCtx wc { cpu, g, from, n, size };
        static n48_gfxn_walk_t w;       // under gRenderDrainLock; static because it is ~300 bytes on Apple's submit path
        n48_gfxn_walk(g, from, n, size, &w, &gfx_walk_pkt, &wc);
        const uint64_t ibVa = w.ib2_va; const uint32_t ibLen = w.ib2_len, found = w.ibs_vmid2, pk = w.packets;
        const uint64_t stopAt = w.stop_at; const uint32_t stopHdr = w.stop_hdr;
        if (stopAt != n) gRd.walkStops++;
        const bool armedNow = gGfxNeuter == 1u;
        // 0.0.359: the ring NOP's position list and the committed frame's exemption, decided ONCE, here, before
        // anything is counted. With no record in flight - always, unless COMMIT is armed and hook_gfxCommitIB's TRANSLATE
        // branch is inside Apple's original on this very thread - n48_gfxn_nop_list returns 0.0.358's list unchanged and
        // `sparedN` is 0, so every line below runs exactly as it did (tests/gfx_neuter_test.cpp, the frozen-list property).
        uint32_t ibPos[2u * N48_GFXN_MAX_IBS] = { 0 }, nIbPos = 0, spared = 0xFFFFFFFFu, exWhy = N48_GFXN_EX_NONE, sparedN = 0u;
        if (w.ibs && armedNow) {
            n48_gfxn_exempt_t ex = gCmx;
            ex.same_thread = (gCmx.inflight == 1u && gCmxThread && gCmxThread == current_thread()) ? 1u : 0u;
            // M4-WS-VMID-VALID, condition (10): read ONLY under a record in flight at COMMIT (0.0.371).
            ex.base_valid = (ex.inflight == 1u && gXdArm == N48_SD_ARM_COMMIT) ? wsv_base_valid_now(ex.vmid) : 0u;
            // build 0.0.495 (d), switch 62: asked at the walk, under the same record-in-flight-at-COMMIT condition; the
            // clause is gfx_neuter.h's LAST, so only a frame that would otherwise be SPARED is refused (heap-gen, IB NOPed).
            // build 0.0.511 (LOW-1 of the 0.0.510 review): and only on the COMMITTING thread - a walk on another
            // thread must not answer for (and clear switch 72's flag of) a frame it is not walking. No answer changes:
            // n48_gfxn_exempt_why returns N48_GFXN_EX_THREAD for same_thread != 1 before it ever reads heap_refuse.
            ex.heap_refuse = (ex.same_thread && ex.inflight == 1u && gXdArm == N48_SD_ARM_COMMIT) ? hg_exempt_refuse(ex.seq) : 0u;
            nIbPos = n48_gfxn_nop_list(g, size, n, &w, gXdArm, &ex, ibPos, &spared, &exWhy);
            if (exWhy != N48_GFXN_EX_NONE) {
                gCmxLastWhy = exWhy;
                if (exWhy == N48_GFXN_EX_SPARED) {
                    gCmx.used = 1u; gCmxSparedAt = spared;
                    // 0.0.427 ( condition (1)) — A SPARED MIB FRAME COUNTS EVERY IB IT SPARES. SPARED is
                    // frame-level (B8), and `gRd.ibsArmed` books every IB the walk found, so the exemption bucket and
                    // the skip below must use the frame's whole nib. Through 0.0.426 this was 1, so a spared 2-IB frame
                    // was handed to gfx_neuter_frame as `found 1` against an EMPTY position list and booked `over 1`
                    // into gGn.overCap -> gfx_escaped. OFF (mib 0) and nib 1 this is exactly 0.0.426's 1.
                    sparedN = n48_gfxn_spared_n(exWhy, ex.mib, w.ibs);
                    gGn.exempted += sparedN;
                }
                else gGn.exemptRefused[exWhy < N48_GFXN_EX_REASONS ? exWhy : 0u]++;
            }
        }
        // build 0.0.527 (SKIP82.md item 4, X2): a client IB the walk lets run (SPARED, or the neuter disarmed) writes what switch
        // 82 does not enumerate (shader stores included): every entry, BEFORE Apple's original below rings the doorbell.
        if (gN48Sk82Live && w.ibs && (!armedNow || sparedN)) navi48_sk82_ev(N48_SK82_EV_RUN, 0u, 0u);
        if (gN48D84Live && w.ibs && (!armedNow || sparedN)) navi48_d84_unknown();   // 0.0.529 fix pass MF-1/S3: an IB let run
        gRd.ibsFound += w.ibs;
        gRd.otherVmidIbs += w.ibs_other;
        if (armedNow) gRd.ibsArmed += w.ibs; else gRd.ibsNative += w.ibs;
        if (armedNow && w.ibs > sparedN) gRd.framesNeutered++;
        gRd.framesWalked++;
        gRd.vmid2Ibs += found;
        gRd.packets += pk;
        if (gGfxCensus) gfx_census_frame(g, from, n, size);   // 0.0.276: read-only, before any translation
        if (gRd.framesWalked <= 12)
            HWLOG("render-drain: GFX frame #%llu [%llu..%llu) %llu dw: %u type-3 packet(s), %u VMID-2 INDIRECT_BUFFER(s)%s, %u of "
                  "another VMID; walk %s (stop +%llu header %#010x) (line %llu of at most 12)", (unsigned long long)gRd.framesWalked,
                  (unsigned long long)from, (unsigned long long)wptr, (unsigned long long)n, pk, found,
                  found ? "" : " - nothing to translate", w.ibs_other, stopAt == n ? "reached the end" : "STOPPED",
                  (unsigned long long)stopAt, stopHdr, (unsigned long long)gRd.framesWalked);
        gGfxDone = wptr;
        // 0.0.278: armed, the neuter takes every frame that names a VMID-2 IB and the suite is not attempted.
        // 0.0.358: ... and every IB of ANY other VMID. The VMID-2 positions come first, exactly the old list, and
        // the other VMIDs' after them in a list of their own, so no position the old walk NOPed can be displaced.
        // 0.0.359: the list is n48_gfxn_nop_list's (above). A SPARED frame has no IB left to NOP, so it is not
        // sent to the NOP at all (X9: its IB is the ring NOP identity's exemption bucket, not a NOPed one).
        if (w.ibs > sparedN && armedNow)
            gfx_neuter_frame(cpu, from, wptr, size, ibPos, nIbPos, w.ibs - sparedN, stopAt != n, ibVa, ibLen, w.ibs_other,
                             w.npos_other ? w.vmid_other[0] : 0u);
        // build 0.0.519 (; gfx_walknop75.h): SWITCH 75's PROOF, taken HERE - after the NOP pass above and BEFORE
        // Apple's writeTail below rings the doorbell - only while ON and only for a record in flight that this walk REFUSED.
        // OFF this is one load and nothing else.
        if (gWn75On && w.ibs > sparedN && armedNow && gCmx.inflight == 1u && exWhy != N48_GFXN_EX_NONE &&
            exWhy != N48_GFXN_EX_SPARED) {
            // build 0.0.520 (MEDIUM-1 of the 0.0.519 review): a full fence (every NOP store globally visible),
            // then a FRESH read of CP_RB0_WPTR. The proof needs the pre-NOP read (gGnPass.cp0) AND this one readable and not
            // past the frame's start (gfx_walknop75.h n48_wn75_proof_strict); else it fails and 75 keeps today's NOT_RUN.
            __asm__ __volatile__("mfence" ::: "memory");
            const uint32_t wnCp1 = navi48_reg_read32(kRegCpRb0Wptr);
            uint32_t wnFail = N48_WN75_PFS;
            const uint32_t wnOk = n48_wn75_proof_strict(g, size, &gCmx, exWhy, ibPos, nIbPos, &gGnPass, from, wnCp1, &wnFail);
            n48_wn75_note(&gCmxWn, gCmx.seq, wnOk);
            if (wnOk) gWn75.proofs++;
            else { gWn75.proofFails++; gWn75.proofFailWhy[wnFail < N48_WN75_PFS ? wnFail : (uint32_t)N48_WN75_PF_PASS]++; }
        }
        // 0.0.362: the suite route (reachable only with the neuter DISARMED) translates a VMID-2 IB in place and
        // arms the context CONTEXT2 names - two VMID-2 identities. It now also requires VMID 2 to be WindowServer's BY OWNER
        // right now (bound, VMID 2 recorded for the binding, CONTEXT2 naming its root). Refuse-only; counted.
        const bool suiteWanted = found && gGfxNeuter != 1u && gRenderDrainState == 1 && gRd.attempts < kRenderDrainMaxAttempts;
        const bool suiteOwner = suiteWanted && ws_vmid_is_ws_now(2u);
        if (suiteWanted && !suiteOwner) {
            gRd.suiteNotWs++;
            if (gRd.suiteNotWs <= 4u)
                HWLOG("render-drain: suite translation REFUSED - VMID 2 is not WindowServer's by owner right now (0.0.362); the "
                      "frame goes as Apple wrote it (refused %llu)", (unsigned long long)gRd.suiteNotWs);
        }
        if (suiteWanted && suiteOwner) {
            gRd.attempts++;
            gRd.lastIbVa = ibVa; gRd.lastIbLen = ibLen;
            char nm[24] = { 0 };
            proc_selfname(nm, (int)sizeof(nm));
            // 0.0.271: the RACE witness. The CP must not have fetched this frame yet: read its read and write
            // pointers (our own MMIO read, not Apple's register object) before the work and again after it. A read pointer
            // already past `from` would mean the CP learns of frames before this doorbell (e.g. a polled write-back).
            const uint32_t rptr0 = navi48_reg_read32(kRegCpRb0Rptr), wptr0 = navi48_reg_read32(kRegCpRb0Wptr);
            HWLOG("render-drain: RACE witness BEFORE: CP_RB0_RPTR %#x CP_RB0_WPTR %#x (frame starts at ring dword %#llx)",
                  rptr0, wptr0, (unsigned long long)(from % size));
            HWLOG("render-drain: ATTEMPT %llu/%u - GFX ring frame [%llu..%llu) names %u VMID-2 INDIRECT_BUFFER(s), first VA "
                  "%#llx len %u, on the thread of pid %d (%s); keystone, then the suite translation, BEFORE Apple's doorbell",
                  (unsigned long long)gRd.attempts, kRenderDrainMaxAttempts, (unsigned long long)from,
                  (unsigned long long)wptr, found, (unsigned long long)ibVa, ibLen, proc_selfpid(), nm);
            (void)render_drain_keystone();
            uint64_t o[13] = { 0 };
            gSuiteCountAuto = true;
            const uint32_t st = hw_hook_render_xlat(kRenderDrainArg, o, 13);
            gSuiteCountAuto = false;
            gRd.lastXlatStatus = st;
            if (st == 1) { gRd.written++; gRenderDrainState = 2; } else gRd.refused++;
            HWLOG("render-drain: RACE witness AFTER: CP_RB0_RPTR %#x CP_RB0_WPTR %#x", navi48_reg_read32(kRegCpRb0Rptr),
                  navi48_reg_read32(kRegCpRb0Wptr));
            HWLOG("render-drain: renderxlat %#llx -> status %u (%s); out[1] %#llx out[11] %#llx", (unsigned long long)kRenderDrainArg,
                  st, st == 1 ? "WRITTEN - the CP will fetch the translated stream" : "NOT written - the frame goes as Apple wrote it",
                  (unsigned long long)o[1], (unsigned long long)o[11]);
        }
    }
    const uint64_t rv = reinterpret_cast<Fn>(gOrigRingWriteTail)(self);
    if (gPub.loggedCalls <= 6u && gPub.entries <= 6u) {   // 0.0.279: the exit side for the first calls, the control for the entry lines
        const void *wbC8 = *reinterpret_cast<void *const *>(r + kRingTailWbOff);
        const uint64_t vC8 = reinterpret_cast<uintptr_t>(wbC8) >= kKernelHalfBase ? *reinterpret_cast<const volatile uint64_t *>(wbC8) : ~0ull;
        HWLOG("gfx-pub: writeTail EXIT #%llu: tail write-back +0xc8 now %#llx, CP_RB0_WPTR %#x (the store writeTail made)",
              (unsigned long long)gPub.entries, (unsigned long long)vC8, navi48_reg_read32(kRegCpRb0Wptr));
    }
    IOLockUnlock(gRenderDrainLock);
    return rv;
}

static void render_drain_report() {
    HWLOG("render-drain: STATE %u (0 off, 1 armed, 2 wrote, 3 refused to arm); GFX writeTail calls %llu = %llu frames walked + "
          "%llu with no new work + %llu unusable; %llu type-3 packets, %llu VMID-2 IB(s), %llu walk stop(s); attempts %llu, "
          "written %llu, refused %llu (last renderxlat status %u, last keystone verdict %u, last IB VA %#llx len %u); keystone "
          "tried %llu ok %llu already %llu no-context %llu", gRenderDrainState, (unsigned long long)gRd.calls,
          (unsigned long long)gRd.framesWalked, (unsigned long long)gRd.noNewWork, (unsigned long long)gRd.unusable,
          (unsigned long long)gRd.packets, (unsigned long long)gRd.vmid2Ibs, (unsigned long long)gRd.walkStops,
          (unsigned long long)gRd.attempts, (unsigned long long)gRd.written, (unsigned long long)gRd.refused,
          gRd.lastXlatStatus, gRd.lastKeystoneGuard, (unsigned long long)gRd.lastIbVa, gRd.lastIbLen,
          (unsigned long long)gRd.keystoneTried, (unsigned long long)gRd.keystoneOk, (unsigned long long)gRd.keystoneAlready,
          (unsigned long long)gRd.keystoneNoCtx);
}

// 0.0.359: WHAT THE ARM-TIME RING HOLDS. hp1: `ARM-TIME WALK ... [0..128): walked, 2 type-3 packet(s), 1
// INDIRECT_BUFFER(s) of any VMID` and nothing more, so the one IB that keeps X9 v2's EARLY observer dead could not be named.
// These two print it, READ-ONLY, once per boot: every type-3 packet header the walk passes (first 8), and for each IB its VA,
// length, VMID and control word, its first dwords read through the RIGHT root - for VMID 0 only our own clear-state page
// (navi48_csb_peek: performClearState submits exactly the MC address TTL slot 13 handed it), for VMID 1-15 the
// hardware's own context root (gfxc_vm_open_vmid) - and its colour targets (n48_gcap_scan). It also evaluates, and ONLY
// PRINTS, the rule  proposes for review (E1): an arm-time IB that is our own CSB page - VMID 0, VA == the page we
// published, no longer than the 64 bytes we reported, every dword Apple's 1-dword NOP - executes nothing and writes no
// surface. EARLY's definition is NOT changed by this: X9 v2 still refuses every frame on a boot whose ring held an IB.
// 0.0.368: RULE E1's input, built by the two callbacks below during the SAME arm-time walk that prints the
// packets, then judged once by n48_e1_eval. It is file-static and used only inside render_drain_arm, which runs once per
// boot on one thread. `gE1.gathered` is set only at the end of that build, so a walk that never happened, or one that the
// kext abandoned half way, leaves a zero input - and a zero input refuses (N48_E1_NOT_GATHERED).
static n48_e1_in gE1 {};
static uint32_t gPrePktLogged { 0 };
static void pre_walk_pkt(void *ctx, uint64_t i, uint32_t h, uint32_t cnt) {
    (void)ctx;
    // E1's packet allowlist, recorded BEFORE the log cap: the log stops at 8 packets, the allowlist must see them all, and
    // `pkt_recorded != packets` is exactly how it refuses when it could not. (n48_gfxn_walk counts `packets` itself.)
    if (gE1.pkt_recorded < N48_E1_MAX_PKTS) {
        gE1.pkt_op[gE1.pkt_recorded] = (h >> 8) & 0xFFu;
        gE1.pkt_pos[gE1.pkt_recorded] = (uint32_t)i;
        gE1.pkt_recorded++;
    }
    if (gPrePktLogged >= 8u) return;
    gPrePktLogged++;
    HWLOG("render-drain:   ARM-TIME packet at ring dword %#llx: header %#010x (type 3, opcode %#04x, count %u)%s",
          (unsigned long long)i, h, (h >> 8) & 0xFFu, cnt,
          ((h >> 8) & 0xFFu) == 0x3Fu ? " INDIRECT_BUFFER" : ((h >> 8) & 0xFFu) == 0x49u ? " RELEASE_MEM" : "");
}
static void pre_walk_ib(const void *cpuRing, uint32_t size, uint32_t pos, uint32_t idx, uint32_t total) {
    const volatile uint32_t *g = reinterpret_cast<const volatile uint32_t *>(cpuRing);
    if (!g || !size) return;
    const uint32_t hdr = g[pos % size], lo = g[(pos + 1u) % size], hi = g[(pos + 2u) % size], ctl = g[(pos + 3u) % size];
    const uint64_t va = ((uint64_t)hi << 32) | (lo & ~3u);
    const uint32_t len = ctl & 0xFFFFFu, vmid = (ctl >> 24) & 0xFu;
    static uint32_t buf[256];
    const uint32_t want = len < 256u ? len : 256u;
    uint32_t got = 0;
    const char *via = "NOT READ";
    uint64_t csbMc = 0, startVa = 0; uint32_t csbBytes = 0, csbPageDw = 0;
    const volatile uint32_t *csb = nullptr;
    const bool haveCsb = navi48_csb_peek(&csbMc, &csbBytes, &csb, &csbPageDw);
    const bool isCsb = haveCsb && csb && va == csbMc;
    if (vmid == 0u) {
        if (isCsb) {
            const uint32_t w2 = want < csbPageDw ? want : csbPageDw;
            for (uint32_t k = 0; k < w2; k++) buf[k] = csb[k];
            got = w2;
            via = "our own clear-state page (VMID 0, GART; the kext's CPU mapping of the page it published)";
        } else via = "NOT READ - a VMID-0 IB outside our clear-state page (no VMID-0 walker; our GART is not Apple's layout)";
    } else {
        GfxcVm vm {};
        uint32_t cntl = 0, cntl2 = 0;
        const uint32_t op = gfxc_vm_open_vmid(vm, vmid, cntl, cntl2);
        if (op == kVmidOpenOk) {
            got = gfxc_read(vm, va, buf, want, nullptr);
            startVa = vm.startVa;
            via = "the hardware's own root for that VMID (GCVM_CONTEXTn_PAGE_TABLE_BASE)";
        } else via = gfxc_vmid_open_name(op);
    }
    uint32_t nops = 0;
    for (uint32_t k = 0; k < got; k++) if (buf[k] == N48_TMPL_NOP) nops++;
    static n48_gcap_item items[16];
    uint32_t total2 = 0, cbs = 0;
    if (got) (void)n48_gcap_scan(buf, got, startVa, items, 16u, &total2);
    for (uint32_t k = 0; k < total2 && k < 16u; k++) if (items[k].kind == N48_GCAP_CB && items[k].va) cbs++;
    // 0.0.368: RULE E1's IB half, recorded VERBATIM for the first IB the walk found. Nothing is judged here -
    // n48_e1_eval does that, once, below - so the recording cannot accidentally become the decision. The print's own
    // "<= 64 bytes, got == len, nops == len" test is GONE from the decision: it is the "<=" the safety review refused, and
    // it held on hp2. What is printed now is the clause name n48_e1_eval returned.
    if (idx == 0u) {
        gE1.ib_recorded = 1u;
        gE1.ib_pos = pos;
        gE1.ib_ctl = ctl;
        gE1.ib_dw1 = lo;
        gE1.ib_va  = va;
        gE1.ib_read = got;
        gE1.ib_nops = nops;
    }
    HWLOG("render-drain: ARM-TIME IB %u of %u at ring dword %#x: header %#010x, VA %#llx, len %u dw, VMID %u (control %#010x); "
          "read %u of %u dw through %s: %08x %08x %08x %08x %08x %08x %08x %08x; %u of %u read dword(s) are Apple's 1-dword NOP "
          "%#010x; colour targets %u (scan items %u). Our clear-state page: %s%#llx, %u bytes reported. RULE E1 "
          "judges this on its own line below.",
          idx + 1u, total, pos, hdr, (unsigned long long)va, len, vmid, ctl, got, len, via,
          got > 0 ? buf[0] : 0u, got > 1 ? buf[1] : 0u, got > 2 ? buf[2] : 0u, got > 3 ? buf[3] : 0u, got > 4 ? buf[4] : 0u,
          got > 5 ? buf[5] : 0u, got > 6 ? buf[6] : 0u, got > 7 ? buf[7] : 0u, nops, got, N48_TMPL_NOP, cbs, total2,
          haveCsb ? "MC " : "NOT PUBLISHED ", (unsigned long long)csbMc, csbBytes);
}

static uint32_t render_drain_arm() {
    if (gRenderDrainState != 0) return gRenderDrainState;
    gRenderDrainState = 3;
    void *eng = gGfxEngine;
    if (!eng || reinterpret_cast<uintptr_t>(eng) < kKernelHalfBase) { HWLOG("render-drain: no PM4 engine recorded - REFUSING"); return 3; }
    void *ring = *reinterpret_cast<void **>(reinterpret_cast<char *>(eng) + kEngineRing0Off);
    if (!ring || reinterpret_cast<uintptr_t>(ring) < kKernelHalfBase) { HWLOG("render-drain: engine+0x50 is not a ring - REFUSING"); return 3; }
    const char *r = reinterpret_cast<const char *>(ring);
    const uint64_t va = *reinterpret_cast<const volatile uint64_t *>(r + kRingGpuVaOff);
    if (!gAppleGfx.valid || va == 0 || va != gAppleGfx.ringGpu) {
        HWLOG("render-drain: ring+0x48 %#llx is not the slot-36 GFX ring %#llx - REFUSING", (unsigned long long)va,
              (unsigned long long)gAppleGfx.ringGpu);
        return 3;
    }
    void **vt = *reinterpret_cast<void ***>(ring);
    if (!vt || reinterpret_cast<uintptr_t>(vt) < kKernelHalfBase) { HWLOG("render-drain: ring vtable unusable - REFUSING"); return 3; }
    const uintptr_t en = reinterpret_cast<uintptr_t>(vt[kRingEnableSlot]);
    const uintptr_t gt = reinterpret_cast<uintptr_t>(vt[kRingGateSlot]);
    if (vt[kRingWriteTailSlot] != gOrigRingWriteTail || (en & 0xFFFu) != kGfxRingEnablePageOff ||
        (long)(gt - en) != kGfxRingGateMinusEnable) {
        HWLOG("render-drain: GFX ring vtable geometry MISMATCH (writeTail %p vs %p, enable %#lx page %#lx, gate-enable %#lx) - "
              "REFUSING", vt[kRingWriteTailSlot], gOrigRingWriteTail, (unsigned long)en, (unsigned long)(en & 0xFFFu),
              (long)(gt - en));
        return 3;
    }
    if (!gRenderDrainLock) gRenderDrainLock = IOLockAlloc();
    if (!gRenderDrainLock) { HWLOG("render-drain: IOLockAlloc failed - REFUSING"); return 3; }
    const size_t bytes = (kRingVtableSlots + kVtHeaderWords) * sizeof(void *);
    void **copy = static_cast<void **>(IOMalloc(bytes));
    if (!copy) { HWLOG("render-drain: IOMalloc of the vtable copy failed - REFUSING"); return 3; }
    memcpy(copy, vt - kVtHeaderWords, bytes);
    copy[kVtHeaderWords + kRingWriteTailSlot] = reinterpret_cast<void *>(&hook_gfxWriteTail);
    gGfxRingVtRender = copy;
    gGfxDone = *reinterpret_cast<const volatile uint64_t *>(r + 0x58);
    // 0.0.358: X9 v2's EARLY observer. What the ring already holds at arming ran before any observer existed, so
    // it is walked once, read-only: EARLY is live only if [0, wptr) did not wrap and holds NO INDIRECT_BUFFER of any VMID.
    // (The memo's first definition - "no client VM context existed" - would refuse every run: WindowServer, SecurityAgent
    // and loginwindow create theirs before the boot chain arms this, wsgc1 driver log lines 2375-2384 vs 2787.)
    {
        const uint32_t sz = *reinterpret_cast<const uint32_t *>(r + kRingSizeOff);
        void *cp = *reinterpret_cast<void *const *>(r + kRingCpuBufOff);
        gRd.preWptr = gGfxDone;
        gRd.preWrapped = (sz == 0u || gGfxDone > sz) ? 1u : 0u;
        static n48_gfxn_walk_t pw;
        pw = n48_gfxn_walk_t {};
        if (!gRd.preWrapped && cp && reinterpret_cast<uintptr_t>(cp) >= kKernelHalfBase) {
            // 0.0.359: the walk now names every type-3 packet it passes (first 8), read-only.
            n48_gfxn_walk(reinterpret_cast<const volatile uint32_t *>(cp), 0u, gGfxDone, sz, &pw, &pre_walk_pkt, cp);
            gRd.preWalked = 1u;
            gRd.preStopped = pw.stop_at != gGfxDone ? 1u : 0u;
            gRd.preIbs = pw.ibs; gRd.prePackets = pw.packets;
        }
        HWLOG("render-drain: ARM-TIME WALK of what the ring already held, [0..%llu): %s, %u type-3 packet(s), %u INDIRECT_BUFFER(s) "
              "of any VMID, walk %s -> X9 v2's EARLY observer is %s", (unsigned long long)gGfxDone,
              gRd.preWrapped ? "WRAPPED (not all it ever held)" : gRd.preWalked ? "walked" : "NOT walked (no ring buffer)",
              gRd.prePackets, gRd.preIbs, gRd.preStopped ? "STOPPED" : "reached the end",
              (gRd.preWalked && !gRd.preWrapped && !gRd.preStopped && !gRd.preIbs) ? "LIVE"
                  : (gRd.preWalked && !gRd.preWrapped && !gRd.preStopped && gRd.preIbs == 1u)
                      ? "NOT live unless RULE E1 passes - the E1 line below decides"
                      : "NOT live - X9 v2 refuses every frame");
        if (gRd.preWalked) {
            for (uint32_t k = 0; k < pw.npos2 && k < 4u; k++) pre_walk_ib(cp, sz, pw.pos2[k], k, pw.ibs);
            for (uint32_t k = 0; k < pw.npos_other && k < 4u; k++) pre_walk_ib(cp, sz, pw.pos_other[k], pw.npos2 + k, pw.ibs);
        }
        // 0.0.368: RULE E1, EVALUATED AND APPLIED. Everything above is what the ring held; this is the one
        // question X9 v2 needs answered - "is that history a history nothing ran unobserved in?" - and the ONLY answer that
        // widens EARLY is "the ring held exactly one INDIRECT_BUFFER, and it was our own clear-state NOP page, on a ring of
        // the same generation Apple mapped, with nothing else in it". Every input is read HERE, at arm time, and latched.
        {
            gE1.walked = gRd.preWalked; gE1.wrapped = gRd.preWrapped; gE1.stopped = gRd.preStopped;
            gE1.ibs = gRd.preIbs; gE1.packets = gRd.prePackets;
            uint64_t mc = 0; uint32_t csbBytes = 0, pageDw = 0; const volatile uint32_t *cpu = nullptr;
            gE1.csb_published = navi48_csb_peek(&mc, &csbBytes, &cpu, &pageDw) ? 1u : 0u;
            gE1.csb_mc = mc; gE1.csb_bytes = csbBytes;
            uint64_t pte = 0, want = 0;
            gE1.pte_read_ok = navi48_csb_pte_read(&pte, &want) ? 1u : 0u;
            gE1.pte = pte; gE1.pte_want = want;
            gE1.bind_refusals = amdgpu::gmc_bind_at_overlap_refusals();
            gE1.gfx_queue_maps = gGfxQueueMaps; gE1.gfx_queue_unmaps = gGfxQueueUnmaps;
            gE1.engine_resets = gNavi48Ttl.callCount(39);
            gE1.hw_reset_keys = navi48_peer_reset_replay_keys();
            gE1.gathered = 1u;                     // LAST: a half-built input is never judged
            const uint32_t verdict = n48_e1_eval(&gE1);
            gRd.preE1Clause = verdict;
            gRd.preE1 = (verdict == N48_E1_PASS) ? 1u : 0u;
            // Its OWN short line. (b): the 512-byte cap cut's verdict off the end of the line above, so this
            // one carries nothing but the decision and the numbers that decided it.
            HWLOG("render-drain: RULE E1 -> %s (clause %u %s). ibs %u pkts %u/%u; ctl %#010x va %#llx vs csb "
                  "%#llx/%uB; %u of %u NOP; PTE %s %#llx want %#llx; bind-refusals %llu; qmap %u qunmap %u; resets %llu/%llu",
                  gRd.preE1 ? "PASS - EARLY MAY GO LIVE" : "REFUSED - EARLY STAYS NOT LIVE", verdict,
                  n48_e1_clause_name(verdict), gE1.ibs, gE1.pkt_recorded, gE1.packets, gE1.ib_ctl,
                  (unsigned long long)gE1.ib_va, (unsigned long long)gE1.csb_mc, gE1.csb_bytes, gE1.ib_nops, gE1.ib_read,
                  gE1.pte_read_ok ? "read" : "UNREAD", (unsigned long long)gE1.pte, (unsigned long long)gE1.pte_want,
                  (unsigned long long)gE1.bind_refusals, gE1.gfx_queue_maps, gE1.gfx_queue_unmaps,
                  (unsigned long long)gE1.engine_resets, (unsigned long long)gE1.hw_reset_keys);
        }
    }
    gStall = n48_stall {};
    gStall.armed = 1u;
    // 0.0.359: the ring the CP wraps RPTR at, read ONCE here (a register read, nothing written) and trusted only
    // when CP_RB0_CNTL's RB_BUFSZ and Apple's ring object name the same size (gfx_dep.h n48_cp_ring_dwords). 0 keeps the raw
    // compare, which can only report MORE parked samples.
    {
        const uint32_t cntl = navi48_reg_read32(kRegCpRb0Cntl);
        const uint32_t appleDw = *reinterpret_cast<const uint32_t *>(r + kRingSizeOff);
        gStall.ring = n48_cp_ring_dwords(cntl, appleDw);
        HWLOG("render-drain: CP ring for the pointer compare: CP_RB0_CNTL %#010x (RB_BUFSZ %u -> %#x dw), Apple's ring+0x30 %#x dw "
              "-> %s", cntl, cntl & 0x3Fu, (cntl & 0x3Fu) <= 30u ? (2u << (cntl & 0x3Fu)) : 0u, appleDw,
              gStall.ring ? "AGREE: RPTR and WPTR are compared modulo this ring" : "DISAGREE or unreadable: the raw compare is kept");
    }
    gGfxRingHooked = ring;
    gRenderDrainState = 1;
    __asm__ __volatile__("mfence" ::: "memory");
    __asm__ __volatile__("sfence" ::: "memory");
    *reinterpret_cast<void ***>(ring) = copy + kVtHeaderWords;
    const bool back = (*reinterpret_cast<void ***>(ring) == copy + kVtHeaderWords);
    HWLOG("render-drain: ARMED on Apple's GFX ring %p (VA %#llx, wptr %llu at arming) - writeTail -> the render drain via a "
          "table copy (only writeTail replaced), read-back %s. Up to %u VMID-2 frames examined; argument %#llx.", ring,
          (unsigned long long)va, (unsigned long long)gGfxDone, back ? "ok" : "MISMATCH", kRenderDrainMaxAttempts,
          (unsigned long long)kRenderDrainArg);
    return 1;
}

} // namespace n48
