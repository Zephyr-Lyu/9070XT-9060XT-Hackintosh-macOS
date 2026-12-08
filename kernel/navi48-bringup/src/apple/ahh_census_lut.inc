// ahh_census_lut.inc — part of AppleHardwareHook.cpp: the MIB-0 census, the identity LUT, the switch 79 probe and the R3 hazard-hit instrument.
// Included in place by AppleHardwareHook.cpp (one translation unit: the statics and the order are those of the
// original single file). Not compiled on its own.

// =====================================================================================================================
// 0.0.421 (an internal design note binding B10) — MIB-0: THE READ-ONLY, ALWAYS-ON CENSUS.
//
// WHAT IT IS. Four counters, fed only from facts the decide path has ALREADY read, and ONE report line:
//   (1) the START class of every IB k >= 1 the WindowServer gather reads (HEAD / NOP-HEAD / MID / UNREAD), which is
//      's 50/27/29 boundary split turned from a scripted sample of 104 bodies into a whole-boot count;
//   (2) the FINAL segment's n48_f828_find answer, so "does the frame end in a fence candidate?" is measured with
//       switch 16 OFF as well (the answer is a tally by reason; `looked` says how many final segments were seen);
//   (3) gfxsrc_policy's wall time and run count, by nib;
//   (4) the frames the COMMIT gate answered yes for, by nib.
//
// WHAT IT IS NOT. It reads no register, takes no lock, writes no memory and reaches no verdict. Every counter is
// incremented UNCONDITIONALLY — no switch gates it — which is the property B10 asks for: the counts are meaningful
// on a boot that threw nothing at all. It changes no output byte: the only work it adds to a default boot is one
// class test per IB k >= 1, one n48_f828_find over a FINAL segment the policy translated anyway, and two uptime
// reads around a policy pass that already runs.
//
// The classifier and the format are gfx_mib.h's, host-tested by tests/gfx_mib_test.cpp (which measures the line at
// widest numerics and plants the NOP-head-read-as-HEAD break).
static n48_mib0 gMib0 {};
static void mib0_report_line(void) { HWLOG(N48_MIB0_FMT, N48_MIB0_ARGS(&gMib0)); }
// 0.0.430: the segment-stage refusal reasons, on their OWN line so the census line above stays under the
// logger's 512-byte body cap. Printed with it, on every read of the `gfxneuter` report, whatever switch was thrown.
static void mib0_seg_report_line(void) { HWLOG(N48_MIB0_SEG_FMT, N48_MIB0_SEG_ARGS(&gMib0)); }
// 0.0.430: the single-IB policy's phases. One read-only line, printed beside the census.
static void mib0_pol_report_line(void) { HWLOG(N48_MIB0_POL_FMT, N48_MIB0_POL_ARGS(&gMibPol)); }
// 0.0.434 (an internal design note Part 1) — THE SAME FIVE PHASES, ACCUMULATED SEPARATELY FOR
// nib >= 2 PASSES. gMibPol (above) has only ever fed from nib == 1 (`polSingle`); gfxsrc_policy now also times a
// multi-IB pass (`polMulti`) into this SECOND n48_mib_pol, printed on its OWN line so the single-IB figure this
// report already carries is never mixed with a population it was never about. Read-only, prints on every read of
// this report whatever switch was thrown - nib >= 2 passes were never timed before this build (two loads and no
// clock read), so a boot with none this session simply shows every field 0 with 0 runs. (`gMibPol2` itself is
// declared beside `gMibPol`, above gfxsrc_desc_read, so `gPolDescTarget` can point at either.)
static void mib0_pol2_report_line(void) { HWLOG(N48_MIB0_POL2_FMT, N48_MIB0_POL_ARGS(&gMibPol2)); }
// 0.0.446 (the operator's first stop: "no per-segment status counter in 0.0.445") — THE `mibseg:` COUNTER.
// gfxsrc_policy records every segment's FINAL status (after the copy guard), the translator's err_op and the owning IB
// into the three STATIC rows below (static, not stack: gfxsrc_policy is inlined into gfxsrc_decide_frame, whose frame
// is measured, and runs under gXdLock like every other static it uses), then notes the frame into gMibSeg once, after
// the segment loop, for nib >= 2 only. Nothing reads gMibSeg but the three report lines, printed ONLY on a read of the
// `gfxneuter` report (beside the MIB-0 lines) - no per-frame line. The buckets and formats are gfx_mibseg.h's.
static n48_mibseg gMibSeg {};
static uint32_t gMibSegSt[N48_XV_MAX_SEGS], gMibSegOp[N48_XV_MAX_SEGS];
static uint8_t gMibSegIb[N48_XV_MAX_SEGS];
// build 0.0.474 item 2 (10B-COVERAGE.md Q4 item 4 contract (2), LOG-ONLY) — the translator's err_in_dword,
// alongside gMibSegSt/gMibSegOp above, same array, same lifetime, same static-not-stack reasoning (this file's own
// comment above). Nothing reads it but the new per-frame line below.
static uint32_t gMibSegDw[N48_XV_MAX_SEGS];
// build 0.0.474 item 2 — the per-JUDGED-frame nib>=2 line's own scratch (never on the stack, same discipline
// as gMibSegSt/Op/Ib/Dw), and its boot cap (contract: 64 lines/boot).
static char gMibSegDetailStr[N48_MIBSEG_LAST_STR + 1u];
static uint32_t gMibSegDetailIdx[N48_MIBSEG_DETAIL_CAP], gMibSegDetailOp[N48_MIBSEG_DETAIL_CAP], gMibSegDetailDw[N48_MIBSEG_DETAIL_CAP];
static uint64_t gXdMibsegDetailLines = 0;
static constexpr uint64_t kXdMibsegDetailLines = 64ull;
// build 0.0.521 Part C: run10v spent the 64 lines by F123, so a later producer recurrence went unlogged.
// A frame the content scan judged THE PRODUCER (gfx_clock88.h n48_c88_ct_judge) is logged under a cap of its own
// (N48_C88_DETAIL_S), counted here, and only then under the general cap (n48_c88_detail_take). Log-only.
static uint64_t gXdMibsegDetailSLines = 0;
// build 0.0.474 item 2 — the boot-total this build's own gfxneuter report line reports: nib>=2 judged frames
// seen (whatever the cap above did) vs. detail lines actually logged.
static uint64_t gXdMibsegDetailFrames = 0;
static void mibseg_report_lines(void)
{
    // build 0.0.482 (item 3): the SAME n48_mib_units_mark helper the 0.0.481 per-frame `mibseg-detail:` line
    // uses, here for the 0.0.446 aggregate lines - "" (0.0.474 text, byte for byte) unless
    // gUnitsFormedBoot latched at least once this boot; placed between "mibseg" and its own colon on every line.
    const char *unitsBoot = n48_mib_units_mark(gUnitsFormedBoot);
    HWLOG(N48_MIBSEG_FMT_A0, unitsBoot, N48_MIBSEG_ARGS_A0(&gMibSeg));
    HWLOG(N48_MIBSEG_FMT_A1, unitsBoot, N48_MIBSEG_ARGS_A1(&gMibSeg));
    HWLOG(N48_MIBSEG_FMT_A2, unitsBoot, N48_MIBSEG_ARGS_A2(&gMibSeg));
    HWLOG(N48_MIBSEG_FMT_B1, unitsBoot, N48_MIBSEG_ARGS_B1(&gMibSeg));
    HWLOG(N48_MIBSEG_FMT_B2, unitsBoot, N48_MIBSEG_ARGS_B2(&gMibSeg));
    // build 0.0.447 (reviewer review of 0.0.446, item 6): the non-DESC, non-PAIR status histogram.
    HWLOG(N48_MIBSEG_FMT_C, N48_MIBSEG_ARGS_C(&gMibSeg));
    static char buf[N48_MIBSEG_LAST_STR + 1u];
    n48_mibseg_last_str(&gMibSeg, buf, (uint32_t)sizeof(buf));
    HWLOG(N48_MIBSEG_LAST_FMT, n48_mibseg_cap32(gMibSeg.lastFrame), gMibSeg.lastNib, gMibSeg.lastNseg,
          gMibSeg.lastShown, gMibSeg.lastShown ? buf : "(none yet)");
}
// build 0.0.474 (10B-COVERAGE.md Q4 item 4) — LOG-ONLY, one boot-total counter line for EACH of the contract's
// four per-frame/per-segment additions above (items 1-4), on every read of the `gfxneuter` report, whatever switch
// was thrown - the same discipline every report line in this file already follows.
static void nseg0_report_line(void)
{
    // item 1: WindowServer frames whose verdict is segment-policy with nseg literally 0, by cause.
    HWLOG("nseg0: WindowServer frames whose verdict is segment-policy with nseg 0, by cause - SAMPLED (the policy "
          "divisor skipped this frame) %llu, ZERO-SEG (the policy ran and genuinely found nothing) %llu, "
          "NOT-ELIGIBLE (the policy was never attempted: not a single-IB frame with MIB off, or some IB did not "
          "read/walk to its declared length) %llu.",
          (unsigned long long)gXdNseg0.sampled, (unsigned long long)gXdNseg0.zeroSeg, (unsigned long long)gXdNseg0.notEligible);
}
static void mibseg_detail_report_line(void)
{
    // item 2: nib>=2 judged frames seen vs. the capped per-frame mibseg-detail lines actually logged.
    HWLOG("mibseg-detail-count: nib>=2 judged frames seen %llu, per-frame mibseg-detail lines logged %llu (cap %llu); "
          "clock producer frames' lines %llu (their own cap %u).",
          (unsigned long long)gXdMibsegDetailFrames, (unsigned long long)gXdMibsegDetailLines,
          (unsigned long long)kXdMibsegDetailLines, (unsigned long long)gXdMibsegDetailSLines, N48_C88_DETAIL_S);
}
static void unkkeys_report_line(void)
{
    // item 3: frames with >= 1 unknown program key, the TRUE total of such keys (can exceed any capped line), and
    // the pgm-unknown-all: line cap itself.
    HWLOG("pgm-unknown-all-count: judged frames with >= 1 unknown program key %llu, total unknown-key mentions "
          "across them %llu (never only the first per frame), pgm-unknown-all: lines logged %llu (cap %llu).",
          (unsigned long long)gXdUnkKeys.frames, (unsigned long long)gXdUnkKeys.keysTotal,
          (unsigned long long)gXdUnkKeyLines, (unsigned long long)kXdUnkKeyLines);
}
// item 4 (prov_va per PROVENANCE-refused segment) ALREADY has a boot-total counter line: `gXdDp.provenance` is
// printed on the existing `dp:` report line (M4-DESC-KEXT-PORT, pre-dating this build task) beside `gXdDp.provLines`
// (how many of those refusals got a `desc-prov:` line, N48_RP_PROV_FMT, at line ~kXdProvLines cap 256/boot - not
// this build's own 64; see this build's own final report for that open doubt). No new counter line is added here:
// adding a second one would duplicate an existing, tested boot total for the same population.
// 0.0.433 (an internal design note) — THE MM-WINDOW PRIORITY COUNTERS, beside the policy phases
// line above: it explains where decide36b's 11.7 ms/run of `desc_ns` most likely went (waiting on gVramMmLock, not
// reading). Read-only, printed on every read of the `gfxneuter` report whatever switch (37) was thrown — the
// instrument is always on, only the yielding is gated. The live counters live in Navi48Bringup.cpp.
static void mmprio_pol_report_line(void) {
    n48_mmprio_stats s {};
    navi48_mm_prio_snapshot(&s);
    HWLOG(N48_MMPRIO_FMT, N48_MMPRIO_ARGS(&s));
}
// 0.0.434 (an internal design note Part 1) — PROGRAM-IDENTITY COST, on every read of this
// report whatever switch (38) was thrown: the instrument is always on, only the read PATH is gated.
static const char *gfxsrc_pgmid_mode_str(uint32_t mode)
{
    return mode == N48_PGMID_MODE_T ? "T (head-first)"
         : mode == N48_PGMID_MODE_TM ? "T+M (per-pass memo)"
         : mode == N48_PGMID_MODE_SHADOW ? "SHADOW (T compared, HEAD's answer used)"
         : mode == N48_PGMID_MODE_SHADOW_M ? "SHADOW-M (T+M compared, HEAD's answer used)"
         : "OFF (default)";
}
static void pgmid_report_line(void) { HWLOG(N48_PGMID_FMT, N48_PGMID_ARGS(gfxsrc_pgmid_mode_str(gXdPgmIdMode), &gPgmId)); }
// 0.0.435 (an internal design note Part 2) — THE COPY-OVERLAP REFUSAL, on every read of this
// report, whatever switch (39, the phantom-scope control) was thrown: the check itself is always on and reads no
// switch at all.
static void cguard_report_line(void) {
    n48_cg_stats s {};
    navi48_cg_snapshot(&s);
    HWLOG(N48_CG_FMT, N48_CG_ARGS(&s));
}

static volatile uint32_t gXdFence828 { 0u };   // `accel gfxneuter 16 | 1 << 8` on, `16 | 2 << 8` off, `16` reads
// build 0.0.508 (; gfx_fence828.h n48_f828_find_last): switch 71, THE LAST-CANDIDATE FENCE RULE, DEFAULT OFF.
// `71 | M << 8`: M 1 ON (= 327), M 2 OFF (= 583, the default and the boot value), bare `71` reads and changes nothing. Latched
// ONCE per pass (gXdBuild.fence71 at gfxsrc_policy's top); ON, BOTH fence searches of the pass (the final-segment census and
// the switch-16 site) call n48_f828_find_last instead of n48_f828_find. OFF is 0.0.507's two calls exactly. It writes no
// register, no page table and nothing of Apple's beyond what switch 16 already writes (the same four dwords, of the LAST
// candidate). Counters: [0] OK [1] OK over several candidates [2] TAIL-WORK [3] AMBIGUOUS [4] any other refusal - fence
// site then census site; counted only while latched ON.
static volatile uint32_t gFence71On { 0u };
static uint64_t gFence71S[2][5] {};
static inline void fence71_tally(uint32_t site, uint32_t why, uint32_t cands)
{
    uint64_t *c = gFence71S[site ? 1u : 0u];
    if (why == N48_F828_OK) { c[0]++; if (cands > 1u) c[1]++; }
    else if (why == N48_F828_TAIL_WORK) c[2]++;
    else if (why == N48_F828_AMBIGUOUS) c[3]++;
    else c[4]++;
}
static struct {
    uint64_t asked, enabled;               /* segments offered to the rule; segments whose fence was enabled */
    uint64_t byWhy[N48_F828_REASONS];      /* every refusal, by its own reason */
    uint64_t applyRefused;                 /* find() said OK and apply() then refused: a dword moved under us */
    uint64_t notArmed, notArmedLines;      /* segments the switch saw that were NOT on the armed commit path */
    uint64_t lines;                        /* per-segment log lines spent */
    /* 0.0.415 (Q4,) — THE COMMITTED FRAME'S OWN RECORD. It is written ONLY by the commit promotion
     * (n48_f828_commit_promote), which runs where the commit becomes irrevocable — the keystone's proof — and it is the
     * only place the latch is reset. A candidate the COMMIT gate refuses, or a frame the keystone then refuses, leaves
     * every field here AND the latch untouched, so a committed frame still in flight keeps its watch (Q4). */
    n48_f828_owned frame;
    uint32_t committed;                    /* 1 once the keystone has proved the committed frame will run */
    uint64_t root;                         /* the committing context's root[511] (informational) */
    /* 0.0.378: the read-back is a LATCH, not a sample. gfx_fence828.h owns it, pure and host-tested,
     * because the bug it replaces - a VERDICT computed from the LAST read of an EXISTENTIAL question - printed the
     * exact opposite of what arm8 measured. `last`/`polls` are kept inside it: the reversion is evidence too. */
    n48_f828_watch watch;
} gXdF828 {};
/* 0.0.415 (Q4) — THE CANDIDATE'S OWN RECORD, SEPARATE FROM THE COMMITTED ONE. The translate-time site fills THIS and
 * nothing else; it cannot reach `gXdF828.frame`, `gXdF828.committed` or `gXdF828.watch`. `gXdF828Pending` is 1 while a
 * fence sits in the candidate buffer awaiting the gate; `gXdF828GateOk`/`gXdF828GateSeq` carry the gate's answer and the
 * committing frame's identity to the keystone, which is where the promotion (and only there) happens. */
static n48_f828_owned gXdF828Cand {};
static uint32_t gXdF828Pending, gXdF828GateOk, gXdF828GateSeq;
static constexpr uint64_t kXdF828Lines = 96ull;   /* arm6 judged 737 frames; 96 lines covers an armed boot's policy passes */
static constexpr uint32_t kXdF828Polls = 8u;      /* how many LATER judged frames re-read the slot */

// C5 part 1 (an internal design note Q1) — "WAS THE LAST-PROMOTED COMMIT'S END OF PIPE OBSERVED, AND FOR THE
// CURRENT FLIGHT?" This used to be a named accessor (`ks_eop_seen`, `n48_f828_eop_seen(gXdF828.committed,
// &gXdF828.watch, gXdF828.frame.flight, ...)`) that hook_unmapVA, gfxsrc_ts_after_slot and ks_defer_line all called;
// all three now ask the flight ring instead (gKsRing, gfx_flightring.h), so the accessor had no caller left and was
// removed rather than kept dead. gXdF828's own legacy single-record tracking is UNCHANGED and still runs for its
// own "fence828:" report lines (the promotion below still stamps `gXdF828.frame.flight` from `gKsLastFlightSeq` -
// "the current flight" in the same sense `gKsFlight.seq` was - so a sticky latch that belongs to an earlier,
// superseded flight is still distinguishable there, even with nothing left that reads it for the withdrawal decision).

// C5 part 1 (an internal design note Q1) — WHAT THE DEFERRAL IS AND WHAT IT DID, on three lines. Printed by
// its own verb (`gfxneuter 22`) and by the `rootwrite` report, which is where the withdraw/re-arm counters already
// live. Read-only. The first two lines are 0.0.384's own counters, unchanged; the third is gfx_flightring.h's own
// N48_FR_REPORT_FMT, reused verbatim so the ring's report has exactly one format string in the tree (this call site
// and gfx_flightring_test.cpp's bound check both measure the SAME macro).
// THE NUMBERS THAT DECIDE WHETHER THIS CHANGE DID ANYTHING: `deferrals` > 0 means a withdrawal really did arrive
// while a committed frame was in flight (arm10's fires #5/#6/#7); `applied` > 0 means the deferred request was then
// taken in full; `latched-in-window` > 0 on ANY run is the mechanism itself, caught in the act.
static void ks_defer_line(const char *how)
{
    const uint64_t now = drain_now_us();
    // Informational only (never gates anything): the ring's own withdrawal verdict AS IF the switch were on, purely
    // to name the oldest live entry and its age for the report - the same two numbers hook_unmapVA's own decision
    // would use, computed here read-only under whatever the switch actually is (printed separately, below).
    uint32_t blkSeq = 0u; uint64_t blkAtUs = 0ull;
    const uint32_t kdv = n48_fr_defer_verdict(&gKsRing, 1u, now ? 1u : 0u, now, kKsFlightUs, &blkSeq, &blkAtUs);
    const uint64_t inFlight = (blkAtUs && now >= blkAtUs) ? now - blkAtUs : 0ull;
    // 0.0.444 (item 8): the NEWEST flight (gKsLastFlightSeq) is named beside the oldest still-live entry this
      // read-only readout finds - see the APPLYING line's comment (above hook_unmapVA) for why the oldest alone
      // broke's falsifier.
    HWLOG("kstone-defer: the in-flight withdrawal deferral (`gfxneuter 22 | M << 8`) is %s (%s). Bound %llu us. "
          "Newest flight: token seq %u. Oldest live ring entry (if any): token seq %u, stamped %llu us ago, "
          "ring-wide verdict now: %s. OFF is 0.0.383 line for line - the withdrawal block's condition is unchanged "
          "and every line of the deferral is unreachable.",
          gKsDeferOn ? "ON" : "OFF (default)", how, (unsigned long long)kKsFlightUs,
          gKsLastFlightSeq, blkSeq, (unsigned long long)inFlight, n48_ksd_name(kdv));
    HWLOG("kstone-defer: asks %llu, DEFERRED fires %llu over %llu distinct request(s), APPLIED %llu (end-of-pipe %llu, "
          "timeout %llu), fail-closed on a torn record/clock %llu, *** ROOT FREED UNDER A DEFERRAL %llu ***; "
          "withdrawal windows instrumented %llu, of which a fault LATCHED INSIDE THE WINDOW %llu (zero at the open, "
          "non-zero at the close - the one line that settles whether the NACK fell inside a window or beside one).",
          (unsigned long long)gKsD.asks, (unsigned long long)gKsD.deferrals, (unsigned long long)gKsD.requests,
          (unsigned long long)gKsD.applied, (unsigned long long)gKsD.appliedEop,
          (unsigned long long)gKsD.appliedTimeout, (unsigned long long)gKsD.torn,
          (unsigned long long)gKsD.freedUnderDefer, (unsigned long long)gKsD.windows,
          (unsigned long long)gKsD.latchedInWindow);
    {
        const n48_fr_counts frc = n48_fr_count(&gKsRing);
        HWLOG(N48_FR_REPORT_FMT, N48_FR_CAPACITY, frc.free, frc.pending, frc.committed, frc.notRun, frc.retired,
              (unsigned long long)gKsRing.pushed, (unsigned long long)gKsRing.pushRefusedFull,
              (unsigned long long)gKsRing.freedOnRefusal, (unsigned long long)gKsRing.polls,
              (unsigned long long)gKsRing.outOfOrder, blkSeq, (unsigned long long)inFlight);
    }
}

// =====================================================================================================================
// 0.0.402 ( "DESIGN FOR 0.0.401 (R2)",a items 1-5,b, and's BINDING FIXES H1-H7) — THE
// IDENTITY LUT, KEXT HALF. is an OPUS NO-GO on 0.0.401; every one of its fixes is realised here, and the paragraphs
// below say which:
//   H1 the ramp is generated INTO the 64-dword batch buffer inside the batch loop (gfx_lutfill.h's n48_lut_batch_page);
//       a whole 4 KiB page is never on the stack — 0.0.401's `uint32_t src[64]` kernel-stack smash.
//   H2 the learn runs ONLY on the COMMIT arm, ONLY for a plane-shaped frame of the bound WindowServer context, and ONLY
//       ONCE per arm scope (gLutAttempted) — never pre-arm, never another process's frame, never per segment.
//   H3 EVERY page of the extent is resolved UNDER gXdLock at learn time into the fixed gLutTable[48]; the thread writes
//       ONLY from that table and never walks a page table itself. Any page that fails to resolve, or resolves to host
//       memory, or the destination guard refuses, leaves gLutHave 0 and nothing is written; a table whose arm scope has
//       moved before the thread runs is refused (N48_LUT_STALE) with gLutReady left 0.
//   H4 only a page-aligned, 16384-element, 3-slice record is written (gfx_lutfill.h's n48_lut_instrument_ok).
//   H5 gLutHave and the attempted flag are PER ARM SCOPE (reset at the arm and at a fresh intent), and a failed
//       `kernel_thread_start` clears the kick so the next scope may retry.
//   H6 the three forbidden pipe offsets are NOT written anywhere in this file.
//   H7 the report line separates the switch state from the change word.
//
// WHY THIS EXISTS. CONFIRMED cause (A) from GPUPass's own IR: the exported colour is
// `(LUT0.r[s.r], LUT1.r[s.g], LUT2.r[s.b], s.a)`, so a ZERO slot-4 LUT makes the presented plane `(0,0,0,s.a)`
// whatever the fill painted — arm21 = arm22 bit for bit. The LUT `0x400240000` was never a write destination of any
// translated frame this boot: its producers are HEADLESS setup halves the policy refuses. R2 (this
// instrument) writes an IDENTITY ramp into that surface at arm time so GPUPass passes the fill's own colour through;
// it is a ONE-BOOT PROOF of (A) and of step 9 on the glass, NOT the daily-driver path — R1 (admit the HEADLESS
// producers to the commit) is, and the notes must say so. The pure arithmetic is gfx_lutfill.h and is host-tested.
//
// WHY A kernel_thread_start THREAD, AND NOT AN IOTimerEventSource OR A thread_call.b ruled it: this kext owns no
// IOTimerEventSource (its one mention records its deliberate rejection) and uses no thread_call; its ONLY out-of-lock
// deferral is `kernel_thread_start`, at four sites — `kiq_stamp_poller`, `gfxmap_poller`, `boot_chain_thread`,
// `boot_chain_takeover_thread`. This thread copies that pattern exactly: it is started from the note site (Apple's
// submit thread, under gXdLock), runs on its own kernel thread, takes NO lock gXdLock holders take, and falls off the
// end of the function to exit (the supported way to end it).
//
// THE LOCK ORDER, STATED WITH SYMBOLS ( CONFIRMED it; H3 keeps it). The established order in this file is
// gXdLock -> gVramMmLock (gfxsrc_ts_before's note at the BEFORE sample: gfxc_read takes gVramMmLock inside gXdLock).
// WHAT H3 MOVED IS *WHERE* THE PAGE WALK RUNS, NOT THE LOCK THE THREAD TAKES: the walk runs at LEARN time under the
// gXdLock the policy already holds, against the live page tables, and resolves every page into a fixed table. The
// deferred thread takes only the gVramMmLock that navi48_vram_read_mm / navi48_vram_write_mm take; it never takes
// gXdLock and never calls gfxc_page. So there is no edge gVramMmLock -> gXdLock anywhere and no inversion with the
// gXdLock -> gVramMmLock edge that already exists. THE WRITE NEVER RUNS UNDER gXdLock, and after H3 the thread performs
// NO page walk at all, so a page table can never move under it.
//
// WHERE THE LUT VA AND THE EXTENT COME FROM (a item 1, H2, H4). The VA is NOT hard-coded. It is read from a judged
// plane frame's SLOT-4 RECORD — the image heap's entry 4, at `in_img_va + 0x80`, which the translator's own draw stats
// name (`xlat12_draw_stats.in_img_va`, the image heap base;'s entry index -> heap + index*32 rule). H2 gates WHICH
// frame: only one the COMMIT arm judges, only one whose `wf->wsState == N48_WS_BOUND`, and only one whose own input list
// is the two-surface plane shape ('s slot 1 tiled + slot 4 linear). The record is read through the SAME page table
// the frame is read through (gfxc_read, the walker every IB already goes through) and decoded by gfx_lutfill.h; H4 then
// requires the instrument's one shape. The extent is the record's OWN extent — 3 x 16384 x 4 = 192 KiB for the real
// record ('s "4096 / 48 KiB" dropped WIDTH_LO). An absent or malformed record leaves `gLutHave` 0, the thread is
// never started, `gLutReady` stays 0, and the commit gate keeps refusing every plane candidate: FAIL-CLOSED.
//
// WHAT IT WRITES, AND WHERE (H1, H3). VRAM only, through navi48_vram_write_mm, page by page, from the offsets the learn
// already resolved and validated through the residency path's destination guard navi48_vram_apple_dest_check, with a
// read-back of every batch and a navi48_hdp_flush_now at the end. The ramp is generated into a 64-dword batch buffer
// inside the batch loop (H1) and never a page at a time. It writes VRAM WE OWN, or it writes nothing. It touches nothing
// of the display pipe, and it never touches `gfxneuter 15` or `19`.
//
// OFF, AND THIS IS THE PROPERTY THE BUILD IS PROVED ON: `gLutOn` is 0, so `gfxsrc_policy` never learns and never sets
// `gXdBuild.lutPlane`, the gate's `lut_switch` is 0 and its appended rung is unreachable, no thread is ever started,
// and not one line is logged. 0.0.400, dword for dword.
// =====================================================================================================================
static volatile uint32_t gLutOn     { 0u };   // `accel gfxneuter 32 | M << 8` (M 1 on, 0xFF off, `32` reads)
static volatile uint32_t gLutReady  { 0u };   // 1 only after the deferred write read back clean + HDP flush
static volatile uint32_t gLutReadyScope { 0u };// build 0.0.551 (SHOULD 3): the gLutScope the thread that set gLutReady verified
static volatile uint32_t gLutKicked { 0u };   // CAS: at most ONE attempt per arm scope
static volatile uint32_t gLutHave   { 0u };   // a slot-4 record decoded AND every page resolved (the table is valid)
static volatile uint32_t gLutAttempted { 0u };// H2: the record was read ONCE for this arm scope (success or refusal)
static volatile uint32_t gLutScope  { 0u };   // H5: bumped at every new arm scope / fresh intent; the table is scoped by it
static volatile uint32_t gLutTableN { 0u };   // H3: pages in the resolved table below (0 until a learn publishes one)
static volatile uint32_t gLutTableScope { 0u };// H3: the gLutScope the table was resolved under (staleness check)
static uint64_t     gLutTable[N48_LUT_TABLE_PAGES] {};   // H3: the VRAM offsets the learn resolved; the thread writes ONLY here
static volatile uint32_t gLutProdSeen { 0u }; // the first held-back HEADLESS producer's CB0 has been recorded
static uint64_t     gLutProdVa      { 0ull };// that producer's CB0 (the LUT VA names), for the cross-check
static uint64_t     gLutLearnedVa   { 0ull };// the LUT VA the record named
static uint64_t     gLutInImgVa     { 0ull };// read-only instrument: the image heap base the record was read from
static n48_lut_desc gLutDesc        {};       // the decoded extent (elements / slices / bytes)
static GfxcVm       gLutVm          {};       // the vm the record was read through (the plane frame's own)
static struct {
    uint64_t records, decodeRefused, kicks, kickRefused, attempts, refusedUntilReady, producers;
    uint64_t pagesWalked, pagesWritten, pagesReadBack, mismatched, destRefused, nonVram, shortWrite, shortRead;
    uint64_t hdp, stale;
    uint32_t lastWhy;      // the last decode/settle refusal reason (N48_LUT_*); also the last page-miss marker folded below
    uint32_t lastPage;     // the page a miss stopped on (instrument only)
} gLutD {};

// THE ONE REPORT LINE. Printed by `gfxneuter 32` (every read) and nowhere on a per-frame path:a item 5 asks for
// `lutfill:` with the VA, extent, pages, ready and the refused-until-ready count, and the brief bounds the BODY below
// 480 bytes. The format lives in gfx_lutfill.h so its worst case is measured by the host suite, not by arithmetic here.
static void lutfill_report_line(const char *how) {
    const uint32_t np = gLutHave ? n48_lut_page_count(gLutDesc.bytes) : 0u;
    HWLOG(N48_LUTFILL_FMT,
          gLutOn ? "ON" : "OFF (default)", how,
          (unsigned long long)gLutLearnedVa, gLutDesc.slices, gLutDesc.elements, (unsigned long long)gLutDesc.bytes, np,
          (uint32_t)gLutD.pagesWalked, (uint32_t)gLutD.pagesWritten, (uint32_t)gLutD.pagesReadBack,
          (uint32_t)gLutD.mismatched, (uint32_t)(gLutReady ? 1u : 0u), (unsigned long long)gLutD.refusedUntilReady,
          gLutD.destRefused ? "REFUSED by the destination guard" : (gLutD.nonVram ? "a page is not VRAM" : "passed"),
          gLutD.hdp ? "done" : "not run",
          // H3 (0.0.402): the tail now names WHY readiness never landed, not only when no record was seen. A stale table
          // (arm scope moved), a page that did not resolve, and a host-memory page all now surface here as their reason.
          gLutReady ? "ready" : (gLutD.lastWhy ? n48_lut_reason_name(gLutD.lastWhy) : "pending"));
}

// THE DEFERRED WORK (0.0.402,). One attempt, then it returns (falls off the end) and the thread exits. It
// writes ONLY from the fixed table the learn resolved under gXdLock: it performs NO page walk and takes no lock but the
// gVramMmLock that navi48_vram_read_mm / navi48_vram_write_mm take; gXdLock is never taken here. For each page it
// generates the identity ramp into the 64-dword batch buffer INSIDE the batch loop (H1) — a whole 4 KiB page is never
// materialised, which is the kernel-stack smash found — writes through navi48_vram_write_mm, reads every batch
// back, and only after the last page and an HDP flush sets gLutReady. ANY miss returns with gLutReady 0 - fail-closed.
// A table whose arm scope moved before this thread ran is refused (N48_LUT_STALE) with gLutReady left 0.
static void lutfill_thread(void * /*param*/, wait_result_t /*wr*/) {
    const n48_lut_desc d = gLutDesc;      // published under the kick CAS (full barrier) before kernel_thread_start
    const uint32_t scope = gLutTableScope;
    const uint32_t np = gLutTableN;
    gLutD.attempts++;
    if (d.bytes == 0ull || d.elements == 0u || d.slices == 0u) { gLutD.lastWhy = 0xFFFFFFFFu; return; }
    if (np == 0u || np > N48_LUT_TABLE_PAGES) { gLutD.lastWhy = N48_LUT_PAGE; return; }
    if (scope != gLutScope) { gLutD.stale++; gLutD.lastWhy = N48_LUT_STALE; return; }   /* H3: the arm scope moved */
    uint32_t src[N48_LUT_BATCH_DWORDS], back[N48_LUT_BATCH_DWORDS];
    uint32_t bad = 0u;
    for (uint32_t p = 0u; p < np; p++) {
        const uint32_t pbytes = n48_lut_page_bytes(p, d.bytes);
        const uint32_t pdw = pbytes / 4u;
        if (pdw == 0u) break;
        const uint64_t voff = gLutTable[p];   // H3: resolved AND destination-checked at learn time; 0 = refuse
        if (voff == 0ull) { gLutD.lastPage = p; return; }
        for (uint32_t off = 0u; off < pdw; off += N48_LUT_BATCH_DWORDS) {
            const uint32_t take = (pdw - off) < N48_LUT_BATCH_DWORDS ? (pdw - off) : N48_LUT_BATCH_DWORDS;
            // H1: the ramp is generated INTO the batch buffer HERE, one batch at a time — never a page at a time.
            if (!n48_lut_batch_page(&d, p, off, take, src)) { gLutD.lastPage = p; return; }
            if (!navi48_vram_write_mm(voff + (uint64_t)off * 4u, src, take)) {
                gLutD.shortWrite++; gLutD.lastPage = p; return;
            }
            if (!navi48_vram_read_mm(voff + (uint64_t)off * 4u, back, take)) {
                gLutD.shortRead++; gLutD.lastPage = p; return;
            }
            for (uint32_t j = 0u; j < take; j++) if (back[j] != src[j]) bad++;
        }
        gLutD.pagesWritten++; gLutD.pagesReadBack++;
    }
    if (bad) { gLutD.mismatched += bad; return; }                        /* FAIL-CLOSED: a mismatch leaves ready 0 */
    if (scope != gLutScope) { gLutD.stale++; gLutD.lastWhy = N48_LUT_STALE; return; }   /* H3: re-check before ready */
    if (!navi48_hdp_flush_now()) return;
    gLutD.hdp++;
    gLutReadyScope = scope;   // build 0.0.551 (SHOULD 3): the tag, stored BEFORE the flag (both volatile: program order kept)
    gLutReady = 1u;
}

// THE NOTE SITE'S OTHER HALF. Called from gfxsrc_decide_frame's held-back note site for a frame the policy
// did NOT translate. The LUT's producers are HEADLESS setup halves whose first colour target (CB0) IS the LUT surface
// (`0x400240000`-shaped). The first such frame after the arm records that VA - not as the extent's source (the slot-4
// record is), but as an independent CROSS-CHECK on it: if the record's base ever disagrees with the producer's CB0, the
// thread is never started and `lutReady` stays 0. Logs NOTHING, so there is no new per-frame line; OFF (gLutOn 0) this is
// one volatile load.
static void gfxsrc_lut_note_producer(uint32_t kind, const uint64_t *hVa, uint32_t hHeld) {
    if (!gLutOn || gLutProdSeen || !hVa || !hHeld) return;
    if (kind != N48_CM_KIND_HEADLESS) return;
    if (!hVa[0]) return;
    gLutProdVa = hVa[0];
    __atomic_thread_fence(__ATOMIC_RELEASE);
    gLutProdSeen = 1u;
    gLutD.producers++;
}

// THE NOTE SITE'S HALF (0.0.402,/H4). Called from gfxsrc_policy, under gXdLock, for a frame the policy has
// already found to be COMMIT-armed, plane-shaped and WindowServer-BOUND (those clauses are applied at the call site). It
// reads image-table entry 4 (the slot GPUPass names,), decodes it, applies the instrument's ONE shape (H4), resolves
// EVERY page of the extent into the fixed gLutTable[] UNDER THIS LOCK (H3) — destination-checked exactly as the 0.0.401
// thread did — and only when EVERY page resolved publishes the table and starts the deferred thread. It reads the record
// AT MOST ONCE per arm scope (gLutAttempted, H2) and starts the thread at most once (gLutKicked). It logs NOTHING: the
// only `lutfill:` line is the verb's.
static void gfxsrc_lut_learn(const GfxcVm &vm, uint64_t imgVa) {
    if (!gLutOn || gLutHave || gLutAttempted || !imgVa || !vm.ok) return;
    gLutAttempted = 1u;   // H2: ONE read per arm scope, whether it succeeds or refuses - never per segment
    uint32_t rec[N48_LUT_RECORD_DWORDS] = { 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u };
    // build 0.0.553 (switch 111): li111_learn_off() is N48_LUT_SLOT4_OFF unless 111 ON selected the draw's own entry
    if (gfxc_read(vm, imgVa + li111_learn_off(), rec, N48_LUT_RECORD_DWORDS, nullptr) != N48_LUT_RECORD_DWORDS) {
        gLutD.records++; gLutD.decodeRefused++; gLutD.lastWhy = N48_LUT_ABSENT; return;
    }
    gLutD.records++;
    gfxc_census_note(vm, imgVa + li111_learn_off(), N48_LUT_RECORD_DWORDS * 4u);   // build 0.0.529 (CG84.md item 5)
    n48_lut_desc d {};
    uint32_t why = n48_lut_decode_record(rec, &d);
    if (why == N48_LUT_OK) why = n48_lut_instrument_ok(&d);   // H4: this instrument's ONE shape, or nothing
    if (why == N48_LUT_OK) why = li111_accept(rec, &d);       // build 0.0.553 (switch 111 ON): 1D_ARRAY and VA == in_va[1]
    gLutD.lastWhy = why;
    if (why != N48_LUT_OK) { gLutD.decodeRefused++; return; }
    // FAIL-CLOSED CROSS-CHECK (a item 1: "refuse if the record disagrees"): when a held-back HEADLESS producer's CB0
    // has already been recorded, the slot-4 record's own base MUST be that same surface. A disagreement means the record
    // is not the LUT's and NOTHING is written.
    if (gLutProdSeen && gLutProdVa != d.va) { gLutD.decodeRefused++; gLutD.lastWhy = N48_LUT_MISMATCH; return; }
    // H3: RESOLVE EVERY PAGE NOW, UNDER gXdLock, AGAINST THE LIVE PAGE TABLES, INTO A FIXED TABLE. The deferred thread
    // then writes ONLY from that table and never walks a page table itself. Build locally and publish ONLY when EVERY
    // page resolved, so a partial table can never be written from.
    const uint32_t np = n48_lut_page_count(d.bytes);
    if (np == 0u || np > N48_LUT_TABLE_PAGES) { gLutD.decodeRefused++; gLutD.lastWhy = N48_LUT_PAGE; return; }
    uint64_t tbl[N48_LUT_TABLE_PAGES] = {};
    for (uint32_t p = 0u; p < np; p++) {
        const uint32_t pbytes = n48_lut_page_bytes(p, d.bytes);
        const uint64_t va = d.va + (uint64_t)p * (uint64_t)N48_LUT_PAGE_BYTES;
        uint64_t page = 0ull; bool isSys = false;
        if (!gfxc_page(vm, va, page, isSys)) { gLutD.lastPage = p; gLutD.lastWhy = N48_LUT_PAGE; return; }
        gLutD.pagesWalked++;
        if (isSys) { gLutD.nonVram++; gLutD.lastPage = p; gLutD.lastWhy = N48_LUT_HOST; return; }  // VRAM, never host memory
        bool ok = false;
        const uint64_t voff = vmib_to_vram_off(page, vm.fbStart, vm.vramSize, ok);
        if (!ok) { gLutD.nonVram++; gLutD.lastPage = p; gLutD.lastWhy = N48_LUT_HOST; return; }
        if (navi48_vram_apple_dest_check(voff, pbytes)) { gLutD.destRefused++; gLutD.lastPage = p; return; }  // nothing written
        tbl[p] = voff;
    }
    for (uint32_t p = 0u; p < np; p++) gLutTable[p] = tbl[p];   // publish only when EVERY page resolved
    gLutTableN = np;
    gLutTableScope = gLutScope;
    gLutDesc = d; gLutLearnedVa = d.va; gLutInImgVa = imgVa; gLutVm = vm;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    gLutHave = 1u;
    if (__sync_bool_compare_and_swap(&gLutKicked, 0u, 1u)) {
        thread_t th = nullptr;
        const kern_return_t kr = kernel_thread_start(&lutfill_thread, nullptr, &th);
        if (kr != KERN_SUCCESS) { gLutD.kickRefused++; gLutKicked = 0u; return; }   // H5: a failed start clears the kick
        thread_deallocate(th);
        gLutD.kicks++;
    }
}

// =============================================================================================================================
// build 0.0.550 ( PLAN step 1; gfx_lut107.h) - SWITCH 107 "lutretry", THE LEARN SITE AND THE GATE'S INPUTS. Reached
// only while 107 is ON or SHADOW (the learn site calls gfxsrc_lut_learn directly when 107 is OFF, exactly as 0.0.549 did).
//   ON:     on a GPUPass plane frame (lr107_plane_now) under the per-scope cap, clear the ONE flag 0.0.549's learn is one-shot on
//           (gLutAttempted) and call gfxsrc_lut_learn UNCHANGED: the decode, the instrument's one shape, the producer cross-check,
//           the page resolve under gXdLock, the destination guard, and the one kick (gLutKicked's CAS) are all its own. A frame that
//           is not a GPUPass plane frame never learns (counted). A refused record is logged (capped) from a second read of the
//           same 8 dwords, made only when a line will print.
//   SHADOW: 0.0.549's one-shot unchanged, plus a read-only peek (decode + shape + cross-check, never a page walk, never a write).
// The LUT's WRITE path (lutfill_thread) is not touched: the same ramp, the same navi48_vram_write_mm, the same read-back of every
// batch, the same HDP flush, and still at most one thread per arm scope. Nothing here writes a register or anything of Apple's.
// =============================================================================================================================
static uint32_t gLrRec[N48_LUT_RECORD_DWORDS];   // one 32-byte record read for a line; under gXdLock
// build 0.0.553 (switch 111): `off` is the entry read - li111_learn_off() (entry 4 unless 111 ON selected the draw's own) for
// 107's lines, the draw's own entry for 111's SHADOW peek. Still one 32-byte read into gLrRec, never written back.
static __attribute__((noinline)) uint32_t lr107_read_rec(const GfxcVm &vm, uint64_t imgVa, uint64_t off, n48_lut_fields *fl)
{
    for (uint32_t i = 0u; i < N48_LUT_RECORD_DWORDS; i++) gLrRec[i] = 0u;
    const uint32_t got = gfxc_read(vm, imgVa + off, gLrRec, N48_LUT_RECORD_DWORDS, nullptr);
    n48_lut_fields_of(gLrRec, fl);
    return got == N48_LUT_RECORD_DWORDS ? 1u : 0u;
}
static __attribute__((noinline)) void lr107_peek(const GfxcVm &vm, uint64_t imgVa, uint64_t fr)
{
    gLr.peeks++; gLr.peeksT++;
    n48_lut_fields fl {};
    const uint32_t ok = lr107_read_rec(vm, imgVa, li111_learn_off(), &fl);
    n48_lut_desc d {};
    uint32_t why = ok ? n48_lut_decode_record(gLrRec, &d) : (uint32_t)N48_LUT_ABSENT;
    if (why == N48_LUT_OK) why = n48_lut_instrument_ok(&d);
    if (why == N48_LUT_OK) why = li111_accept(gLrRec, &d);   // build 0.0.553 (switch 111 ON): the learn's own extra clauses
    if (why == N48_LUT_OK && gLutProdSeen && gLutProdVa != d.va) why = N48_LUT_MISMATCH;
    if (why == N48_LUT_OK) { gLr.wouldLearned = 1u; gLr.wouldLearn++; } else gLr.wouldRefuse++;
    HWLOG(N48_LR_PEEK_FMT, (unsigned long long)fr, why == N48_LUT_OK ? "LEARN this record" : "REFUSE this record", li111_learn_idx(),
          xlat12_shader_id_name(gLrF.psId), (unsigned long long)gLrF.cb0, fl.fmt, fl.type, fl.elements, fl.height, fl.slices,
          (unsigned long long)fl.va, why == N48_LUT_OK ? "decoded, this instrument's shape (pages not walked in SHADOW)"
                                                        : n48_lut_reason_name(why),
          gLr.peeks, N48_LR_PEEKS_MAX);
}
static __attribute__((noinline)) void lr107_learn(const GfxcVm &vm, uint64_t imgVa)
{
    const uint32_t mode = lr107_mode();
    lr107_scope(gLutScope);
    const uint64_t fr = gXdC.judged + 1u;
    const uint32_t plane = lr107_plane_now();
    // build 0.0.551 (the 0.0.550 review's MUST-FIX 2): the plane-slot set's size - ON with an EMPTY set learns as OFF (LEGACY).
    const uint32_t setN = lr107_set_build(nullptr);
    // build 0.0.551 (SHOULD 4): THE SEGMENT being learned from ran ws_D_GPUPass (its in-force fragment program, THIS frame).
    const uint32_t segGp = (gLrF.psFrame == fr && gfxsrc_id_is_plane(gLrF.psId)) ? 1u : 0u;
    const uint32_t act = n48_lr_learn_act(mode, gLutAttempted, plane, gLr.tries, setN, segGp);
    if (act == N48_LR_ACT_LEGACY) {
        if (mode == N48_LR_ON) gLr.emptyLegacy++;   // 0.0.551: ON with an empty plane-slot set
        gfxsrc_lut_learn(vm, imgVa);              // OFF/SHADOW (and ON with an empty set): 0.0.549's one-shot, unchanged
    } else if (act == N48_LR_ACT_SKIP_NONPLANE) {
        gLr.nonPlane++;
    } else if (act == N48_LR_ACT_SKIP_SEG) {
        gLr.segSkip++;                            // 0.0.551: a plane frame, but not a GPUPass segment - never learned from
    } else if (act == N48_LR_ACT_CAPPED) {
        gLr.capped++;
    } else if (act == N48_LR_ACT_RETRY) {
        gLr.tries++; gLr.triesT++;
        const uint64_t dest0 = gLutD.destRefused;
        gLutAttempted = 0u;                       // THE RETRY: the one flag 0.0.549's learn is one-shot on
        gfxsrc_lut_learn(vm, imgVa);              // unchanged: every check, and the one kick, are its own
        if (gLutHave) {
            gLr.learned++;
            HWLOG(N48_LR_LEARN_FMT, (unsigned long long)fr, gLr.tries, li111_learn_idx(), xlat12_shader_id_name(gLrF.psId),
                  (unsigned long long)gLrF.cb0, (unsigned long long)gLutLearnedVa, gLutDesc.slices, gLutDesc.elements,
                  gLutKicked ? "was started (one thread per arm scope)" : "was NOT started (the kick failed)");
        } else {
            gLr.refused++;
            if (gLr.refLines < N48_LR_REF_LINES) {
                gLr.refLines++;
                n48_lut_fields fl {};
                (void)lr107_read_rec(vm, imgVa, li111_learn_off(), &fl);
                const char *why = gLutD.destRefused != dest0 ? "refused by the destination guard"
                                                              : n48_lut_reason_name(gLutD.lastWhy);
                HWLOG(N48_LR_REF_FMT, (unsigned long long)fr, gLr.tries, n48_lr_mode_name(mode), li111_learn_idx(),
                      xlat12_shader_id_name(gLrF.psId), (unsigned long long)gLrF.cb0, fl.fmt, fl.type, fl.elements, fl.height,
                      fl.slices, (unsigned long long)fl.va, why, (unsigned long long)gLr.refused, setN);
            }
        }
    }
    if (n48_lr_peek(mode, plane, gLr.peeks, gLr.wouldLearned)) lr107_peek(vm, imgVa, fr);
}
// =============================================================================================================================
// build 0.0.553 (; gfx_lutidx111.h) - SWITCH 111's LEARN-SITE HALF. Asked ONLY while 111 is ON or SHADOW, from the
// learn site, for a frame that already passed 0.0.549's clauses (COMMIT arm, BOUND, the two-surface plane shape, !gLutHave, a heap).
//   ON:     every clause held -> gLiSel names the draw's own entry (in_idx[1]) and its VA (in_va[1]); returns 1 (learn). A clause
//           failed -> counted, a capped line, gLiSel.use 0, returns 0: the site does NOT call the learn (never entry 4, and switch
//           32's one-shot is not spent).
//   SHADOW: gLiSel.use stays 0 (the learn reads entry 4 exactly as OFF) and returns 1; a read-only peek of the draw's own entry logs
//           what ON would learn (li111_peek: one record read, decode, shape, 111's clauses, the producer cross-check - never a page
//           walk, never a write, never the learn).
// It writes no register, no page table and nothing of Apple's.
// =============================================================================================================================
static __attribute__((noinline)) void li111_peek(const GfxcVm &vm, uint64_t imgVa, const n48_li_sel *sel, uint64_t fr)
{
    gLi.peeks++; gLi.peeksT++;
    n48_lut_fields fl {};
    const uint32_t ok = lr107_read_rec(vm, imgVa, sel->off, &fl);
    n48_lut_desc d {};
    uint32_t why = ok ? n48_lut_decode_record(gLrRec, &d) : (uint32_t)N48_LUT_ABSENT;
    if (why == N48_LUT_OK) why = n48_lut_instrument_ok(&d);
    if (why == N48_LUT_OK) why = n48_li_accept(gLrRec, &d, sel->va);
    if (why == N48_LUT_OK && gLutProdSeen && gLutProdVa != d.va) why = N48_LUT_MISMATCH;
    if (why == N48_LUT_OK) { gLi.wouldLearned = 1u; gLi.wouldLearn++; } else gLi.wouldRefuse++;
    HWLOG(N48_LI_PEEK_FMT, (unsigned long long)fr, why == N48_LUT_OK ? "LEARN this record" : "REFUSE this record", sel->idx,
          (unsigned long long)sel->va, fl.fmt, fl.type, fl.elements, fl.height, fl.slices, (unsigned long long)fl.va,
          why == N48_LUT_OK ? "decoded, this instrument's shape, the draw's own LUT (pages not walked in SHADOW)"
                            : n48_lut_reason_name(why),
          gLi.peeks, N48_LI_PEEKS_MAX);
}
static __attribute__((noinline)) uint32_t li111_pick(const GfxcVm &vm, const xlat12_draw_stats *ds)
{
    const uint32_t mode = li111_mode();
    if (gLi.scope != gLutScope) { gLi.scope = gLutScope; gLi.peeks = 0u; gLi.wouldLearned = 0u; gLi.skipLines = 0u; }
    const uint64_t fr = gXdC.judged + 1u;
    const uint32_t gpSeg = (gLrF.psFrame == fr && gfxsrc_id_is_plane(gLrF.psId)) ? 1u : 0u;
    const uint32_t gpAbi = (ds->in_abi != 0u && ds->in_abi == xlat12_table_abi_find(N48_LI_GP_NDW, N48_LI_GP_FNV)) ? 1u : 0u;
    n48_li_sel sel {};
    const uint32_t act = n48_li_pick(mode, gpSeg & gpAbi, ds->in_n, ds->in_over, ds->in_mode, ds->in_va, ds->in_idx, &sel);
    gLiSel.use = 0u;
    if (act == N48_LI_ACT_USE) {
        gLiSel = sel;
        gLi.onUse++; if (sel.idx == 4u) gLi.onIdx4++; else gLi.onOther++;
        gLi.lastIdx = sel.idx;
        return 1u;
    }
    if (act == N48_LI_ACT_SKIP) {
        gLi.skipped++; if (sel.why < N48_LI_WHYS) gLi.skipWhy[sel.why]++;
        if (gLi.skipLines < N48_LI_LINES) {
            gLi.skipLines++;
            HWLOG(N48_LI_SKIP_FMT, (unsigned long long)fr, n48_li_why_name(sel.why), ds->in_n, ds->in_over,
                  ds->in_n > N48_LI_Q ? ds->in_mode[N48_LI_Q] : 0xFFFFFFFFu,
                  (unsigned long long)(ds->in_n > N48_LI_Q ? ds->in_va[N48_LI_Q] : 0ull),
                  ds->in_n > N48_LI_Q ? ds->in_idx[N48_LI_Q] : 0xFFFFFFFFu, gLi.skipped);
        }
        return 0u;
    }
    // SHADOW (LEGACY): the learn reads entry 4 as OFF does; the peek reads the draw's own entry, read-only.
    if (mode == N48_LI_SHADOW) {
        if (sel.why != N48_LI_WHY_OK) gLi.wouldSkip++;
        else if (!gLi.wouldLearned && gLi.peeks < N48_LI_PEEKS_MAX) li111_peek(vm, ds->in_img_va, &sel, fr);
    }
    return 1u;
}
static void li111_report_line(const char *how)
{
    HWLOG(N48_LI_FMT, n48_li_mode_name(li111_mode()), gLutOn ? "ON" : "OFF - 111 does nothing", how,
          gLi.onUse, gLi.onIdx4, gLi.onOther, gLi.skipped, gLi.skipWhy[N48_LI_WHY_NOT_GP], gLi.skipWhy[N48_LI_WHY_LIST],
          gLi.skipWhy[N48_LI_WHY_MODE], gLi.skipWhy[N48_LI_WHY_VA], gLi.peeksT, gLi.wouldLearn, gLi.wouldRefuse, gLi.wouldSkip,
          gLi.lastIdx);
}
// THE GATE'S INPUTS (ON only; called from gfxsrc_commit_try right after it gathers switch 32's three flags). Refusal only.
static __attribute__((noinline)) void lr107_gate(uint32_t lutSwitch, uint32_t *lutPlane, uint32_t *lutReady)
{
    if (n48_lr_gate(lr107_mode(), lutSwitch, lr107_plane_now(), gLutHave, lutPlane, lutReady)) {
        gLr.fcFlagged++;
        gLr.fcFrame = gXdC.judged + 1u;
    }
    // build 0.0.551 (SHOULD 3): a ready flag set under an EARLIER arm scope never admits in this one (refusal only).
    if (n48_lr_ready_scope(lr107_mode(), gLutReadyScope, gLutScope, lutReady)) {
        gLr.readyStale++;
        gLr.fcFrame = gXdC.judged + 1u;
    }
}
// build 0.0.551 (MUST-FIX 1 and 2): the slot-blind counts and the plane-slot set's size, on the verb and at every STOP.
static __attribute__((noinline)) void lr107_counts_line(const char *how)
{
    HWLOG(N48_LR_FMT3, (unsigned long long)gLr.gpNoLut, (unsigned long long)gLr.gpOtherLut, (unsigned long long)gLr.segSkip,
          (unsigned long long)gLr.emptyLegacy, (unsigned long long)gLr.readyStale, lr107_set_build(nullptr), how);
}
static void lr107_report_line(const char *how)
{
    HWLOG(N48_LR_FMT, n48_lr_mode_name(lr107_mode()), gLutOn ? "ON" : "OFF - 107 does nothing", how);
    HWLOG(N48_LR_FMT2, (unsigned long long)gLr.triesT, (unsigned long long)gLr.learned, (unsigned long long)gLr.refused,
          (unsigned long long)gLr.nonPlane, (unsigned long long)gLr.capped, (unsigned long long)gLr.peeksT,
          (unsigned long long)gLr.wouldLearn, (unsigned long long)gLr.wouldRefuse, (unsigned long long)gLr.fcFlagged,
          (unsigned long long)gLr.fcRefused, (unsigned long long)gLr.black);
    lr107_counts_line("");
}
// The CONTINUOUS STOP (every mode, log-only): the totals as the arm left them.
static void lr107_arm_stop() { lr107_counts_line(" - CONTINUOUS STOP"); }

// 0.0.409 — THE PAIR PRE-RESOLVE, KEXT HALF. `accel gfxneuter 34 | M << 8`: M 1 turns it ON, M 0xFF turns
// it OFF, `34` alone reads the line and changes nothing. OFF BY DEFAULT AND OFF AT BOOT; 17..33 were taken, so 34 is the
// next free selector (checked against this chain). ON, gfxsrc_policy hands the translator XLAT12_EXTRA_PAIR_PRE at every
// segment; xlat12_ib.c then pre-scans the segment for its gfx10 SPI_SHADER_PGM_LO/HI_VS (0xb120/0xb124) and _PS
// (0xb020/0xb024) writes, resolves each pair through the SAME ex.pgm_profile callback the pair note uses, and synthesises
// SPI_SHADER_GS_OUT_CONFIG_PS plus the SPI_PS_INPUT_ENA/ADDR overrides from the program actually bound instead of the
// base (m2tri) profile — the root cause of the quarter-red. It writes no register, no page table and nothing of
// Apple's; the only observable change is the VALUES of registers the policy already writes, and the output dword count
// is unchanged. FAIL-CLOSED: an unresolved or refused pair keeps today's base values and is counted. It never touches
// the `gfxneuter 15` (forgiveness) or `19` (running budget) switches.
static volatile uint32_t gXdPairPre  { 0u };
static struct {
    uint64_t segsOn;                    // segments handed the translator bit
    uint64_t resolved, unresolved;      // stages the translator resolved / pre-scans that fell back to the base profile
} gXdPairPreS {};
// THE ONE REPORT LINE. Printed by `gfxneuter 34` (every read) and NOWHERE on a per-frame path — a per-frame line is
// explicitly forbidden. The brief bounds the body below 480 bytes; the host suite measures its widest case.
static void pairpre_report_line(const char *how)
{
    HWLOG("pairpre936: `gfxneuter 34 | M << 8` is %s%s; ON, the translator pre-resolves each segment's "
          "SPI_SHADER_PGM_LO/HI pair before it synthesises SPI_SHADER_GS_OUT_CONFIG_PS and SPI_PS_INPUT_ENA/ADDR; "
          "OFF, 0.0.408 byte for byte. Segments handed the bit %llu; stages resolved %llu, unresolved %llu.",
          gXdPairPre ? "ON" : "OFF (default)", how,
          (unsigned long long)gXdPairPreS.segsOn, (unsigned long long)gXdPairPreS.resolved,
          (unsigned long long)gXdPairPreS.unresolved);
}

// 0.0.426 (an internal design note binding B0) — THE MULTI-IB COMMIT SWITCH. `accel gfxneuter 36 | M << 8`: M 1 turns it
// ON, M 0xFF turns it OFF, `36` alone reads this line and changes nothing. OFF BY DEFAULT AND OFF AT BOOT; 1..35 were taken, so
// 36 is the next free selector (re-checked against this chain at HEAD).
//
// ON, a judged frame's IBs are read into ONE buffer at off_k = sum(len_j, j < k), each IB is segmented and translated on its
// OWN, a segment crossing an IB boundary is refused by the gate, the gate checks pages/write/read-back/compare on EVERY IB,
// the frame's identity spans every IB, the ring exemption spares all IBs or none, and the end-of-pipe fence is offered only in
// the FINAL segment of the LAST IB. OFF, every one of those paths is 0.0.425's, byte for byte (B0: the switch is read once
// per frame into a local, every branch tests it, and no array field is read while it is 0).
//
// THIS SWITCH WRITES NO REGISTER, NO PAGE TABLE AND NOTHING OF APPLE'S. It changes WHICH bytes the existing rewrite covers and
// which IB the existing fence token names; it never appends a packet and never widens a gate rung. It never touches the
// `gfxneuter 15` (forgiveness) or `19` (running budget) switches.
static volatile uint32_t gXdMib { 0u };
static struct { uint64_t frames; } gXdMibS {};
static void mib_report_line(const char *how)
{
    HWLOG(N48_MIB_REPORT_FMT, gXdMib ? "ON" : "OFF (default)", how, (unsigned long long)gXdMibS.frames);
}

// R4 ( (B), an internal design note Q2) — EACH IB's OWN [va, va + 4*len) range for R1's OWN-IB clause,
// not IB 0's VA stretched over the whole concatenated length (0.0.440's bug). A FREE-STANDING helper, not inlined
// into gfxsrc_policy's own body: gfx_desc_port_test.cpp's own C4 check greps that ONE function's body for the
// literal substring "ib_va" to prove nothing of the descriptor-port machinery leaks outside its `if (dp)` guard, and
// `gXdBuild.ib_va[]` (MIB-COMMIT B7, "every IB's VA") is a same-named but UNRELATED field - keeping this logic in
// its own function keeps that check meaningful instead of colliding with it by accident.
static uint32_t n48_md_build_ib_ranges(uint32_t mib, uint32_t nib, uint64_t ibVaSingle, uint32_t nSingle, n48_md_ib_range *out)
{
    if (mib) {
        uint32_t cnt = 0u;
        for (uint32_t bi = 0; bi < nib && bi < N48_XV_MAX_IBS; bi++) {
            out[cnt].va = gXdBuild.ib_va[bi];
            out[cnt].bytes = 4ull * (uint64_t)gXdBuild.ib_n[bi];
            cnt++;
        }
        return cnt;
    }
    out[0].va = ibVaSingle; out[0].bytes = 4ull * (uint64_t)nSingle;
    return 1u;
}

// STACK (reviewer, 0.0.442 build item 1): `n48_r5_frame` is 1,216 B (N48_CP_TGT_MAX*16 + N48_CP_MEMW_MAX*16, gfx_dep.h)
// and gfxsrc_policy's own `r5f` used to carry it as a plain local, entirely inside gfxsrc_decide_frame's inlined frame -
// the single largest slot `-Rpass-analysis=stack-frame-layout` names on Apple's submit thread (otool/-Rpass-analysis
// CONFIRMED, both before and after this build's D4-PRIME-FIXES edits: it was already 1,216 B in 0.0.441 too). File-scope
// static instead, exactly gfxsrc_pgm_profile's own gPgmProfileScratchTM precedent: gfxsrc_policy runs once per
// judged frame under gXdLock's try-lock (never reentrant, never concurrent), so a shared scratch is exactly as safe as
// the stack local it replaces, and it is reset to `{}` at the SAME point the local's own `{}` initializer ran.
static n48_r5_frame gR5fScratch {};

// build 0.0.449 item 5 (STACK: the chain measurement) — CONFIRMED (otool -tV, build-armg, before 0.0.447's
// build-snap447-armg / after this build): 0.0.448/0.0.449's additions (the frame-local provenance feed, switch
// 44's carry wiring) grew this function past clang's inlining cost threshold, so it stopped being folded into
// gfxsrc_decide_frame - a SEPARATE 0x388-byte frame appeared on the submit chain where there was none before
// (0.0.447's own build has no `gfxsrc_policy` symbol at all: nm shows only its LOCAL STATICS, proof it was fully
// inlined). `always_inline` restores the PRE-0.0.448 structural property (one frame, not two) with no logic
// change - it is a compiler hint only. */
// build 0.0.481: the attribute below sits DIRECTLY on gfxsrc_policy again. 0.0.480 inserted its three helpers between
// this comment's attribute and the policy, so the attribute attached to gfxsrc_units_form (a noinline function) and
// gfxsrc_policy came out of line again - a separate 0x3b8-byte frame on the submit chain (nm: its own symbol; measured
// on this build before the move). Moved back, below the helpers; host-pinned in tests/gfx_mib_units_checks.h.
// build 0.0.480 — switch 55's three steps of gfxsrc_policy, NOINLINE so that the policy (itself inlined into
// gfxsrc_decide_frame) carries none of their locals on its own frame. Each runs only while switch 55 is ON.
// (1) THE UNITS (C1): read once per pass; only a complete ENCODER segmentation (`*ns == *total`) is merged, and
// n48_mib_units never lets a unit cross an IB (the gate's COVER-per-IB rung re-proves it). gUnitSegs keeps the segment
// stage's own answer (the constituents); segs[] then holds the units and flows through the SAME per-segment loop. A
// failed merge puts segs[] back exactly as the segment stage left it. Returns 1 when segs[] holds units.
// build 0.0.505 (CROSS-IB C4) — THE `xib69:` CENSUS, one call per MIB segment-stage run, WHATEVER switch 69 is.
// NOINLINE so the policy carries none of its locals. `ns`/`leadMask` are the real stage's answer (switch 69's latched M,
// gXdBuild.xib); when that answer is 0 and M is not 3, C1's predicate (n48_mib_segment with both rules) runs once more
// into the static scratch gXibSegs/gXibNseg - read-only: nothing the policy, the units or the gate read is touched.
// Otherwise the real answer IS the predicate's (gfx_mib.h n48_mib_xib's comment).
static __attribute__((noinline)) void gfxsrc_xib_census(uint32_t nib, uint32_t ns, uint32_t leadMask)
{
    const uint32_t xib = gXdBuild.xib;
    const uint32_t cls0 = n48_mib_start_class(&gXdIb[gXdBuild.ib_off[0]], gXdBuild.ib_n[0]);
    uint32_t wNs = ns, wLead = leadMask, wNseg0 = gXdBuild.ib_nseg[0];
    if (ns == 0u && xib != N48_MIB_XIB_MASK) {
        uint32_t wTot = 0u;
        for (uint32_t k = 0; k < N48_XV_MAX_IBS; k++) gXibNseg[k] = 0u;
        wNs = n48_mib_segment(gXdIb, nib, gXdBuild.ib_off, gXdBuild.ib_n, gXibSegs, N48_XV_MAX_SEGS, gXibNseg, &wTot,
                              nullptr, N48_MIB_XIB_MASK, &wLead);
        wNseg0 = gXibNseg[0];
    }
    n48_mib_xib_note(&gXib, cls0, wNs, wLead, wNseg0, ns, leadMask, gXdBuild.ib_nseg[0], xib);
}
// build 0.0.505 (CROSS-IB C4): the lead segments' (or units that start with one) FINAL statuses (gMibSegSt, after the
// copy guard), once per pass after the segment loop, only when this pass formed a lead. NOINLINE, like the census.
static __attribute__((noinline)) void gfxsrc_xib_leads(uint32_t nib, uint32_t ns)
{
    for (uint32_t j = 0; j < ns && j < N48_XV_MAX_SEGS; j++)   // `j`: the policy's own segment loop is source-pinned by its text
        if (n48_mib_is_lead(gXdBuild.leadMask, gXdBuild.ib_off, nib, gXdBuild.seg[j].head)) {
            if (gMibSegSt[j]) gXib.lead_refused++; else gXib.lead_ok++;
        }
}
static __attribute__((noinline)) uint32_t gfxsrc_units_form(n48_xv_frame *f, uint32_t n, xlat12_ib_segment *segs,
                                                            uint32_t *pns, uint32_t *ptotal, uint64_t dctxKey)
{
    uint32_t unitMap = 0u;
    const uint32_t ns = *pns, total = *ptotal;
    gUnitS.passes++;
    gUnitPool.nrun = 0u; gUnitPool.lost = 0u; gUnitPool.jn = 0u;   // the pool never crosses a frame
    gUnitFeedCtx = dctxKey;
    if (ns && ns == total && ns <= N48_XV_MAX_SEGS && gXdBuild.kind == N48_CM_KIND_ENCODER) {
        for (uint32_t i = 0; i < ns; i++) gUnitSegs[i] = segs[i];
        const uint32_t oneOff[1] = { 0u }, oneN[1] = { n };
        const uint32_t nibU = gXdBuild.mib ? (f->nib < N48_XV_MAX_IBS ? f->nib : N48_XV_MAX_IBS) : 1u;
        const uint32_t nu = n48_mib_units(gXdIb, nibU, gXdBuild.mib ? gXdBuild.ib_off : oneOff, gXdBuild.mib ? gXdBuild.ib_n : oneN,
                                          gUnitSegs, ns, XLAT12_UNIT_CONS_MAX, segs, gUnitCFirst, gUnitCCount, N48_XV_MAX_SEGS,
                                          gXdBuild.mib ? gXdBuild.leadMask : 0u);   // build 0.0.505 (C2)
        if (nu) {
            if (gXdBuild.mib)
                for (uint32_t kb = 0; kb < nibU; kb++) {
                    uint32_t c = 0u;
                    for (uint32_t j = 0; j < nu; j++) if (segs[j].start >= gXdBuild.ib_off[kb] && segs[j].start < gXdBuild.ib_off[kb] + gXdBuild.ib_n[kb]) c++;
                    gXdBuild.ib_nseg[kb] = c;
                }
            *pns = nu; *ptotal = nu; unitMap = 1u;
            gUnitsFormedBoot = 1u;   // build 0.0.482 (item 3): latched for the aggregate mibseg: lines' own marker
            for (uint32_t j = 0; j < nu; j++) if (gUnitCCount[j] >= 2u) { gUnitS.units++; gUnitS.cons += gUnitCCount[j]; }
        } else {
            for (uint32_t i = 0; i < ns; i++) segs[i] = gUnitSegs[i];
        }
    }
    return unitMap;
}
// (2) C2: a unit of two or more constituents gets XLAT12_EXTRA_UNIT and the caller-owned state - each constituent head's
// input dword relative to `from`, the frame pool (only with the descriptor path and a candidate buffer to place into)
// and the per-constituent provenance feed (only while switch 45 feeds). A single segment gets nothing: its translation
// is exactly 55 OFF's. Returns 1 for a unit.
// build 0.0.481: the body is gfx_mib.h's n48_mib_unit_setup (the host test runs the same code), which
// EMPTIES THE POOL JOURNAL FIRST, for every segment of the pass and before any return - the translator's own reset
// (d_unit_reset) runs only after its early returns, so a unit refused before it would otherwise have undone the previous
// unit's placements in gfxsrc_unit_after. A single segment (`ncons` 0 here) gets nothing else.
static __attribute__((noinline)) uint32_t gfxsrc_unit_setup(xlat12_draw_extra *ex, uint32_t k, uint32_t from, uint32_t dp, bool build)
{
    const uint32_t cc = (k < N48_XV_MAX_SEGS) ? gUnitCCount[k] : 0u;
    return n48_mib_unit_setup(ex, &gUnitState, &gUnitPool, (dp && build) ? 1 : 0, n48_mib_unit_flag(cc) ? cc : 0u,
                              (k < N48_XV_MAX_SEGS) ? &gUnitSegs[gUnitCFirst[k]] : gUnitSegs, from,
                              (dp && gXdFrameLocalOn) ? &gfxsrc_unit_cons_feed : nullptr, &gUnitFeedCtx);
}
// build 0.0.481 (switch 56): the translator call n48_mib_retry_single makes - the SAME call gfxsrc_policy makes.
static uint32_t gfxsrc_xlat_m2tri(const xlat12_draw_extra *ex, const uint32_t *in, uint32_t n, uint32_t *out, uint32_t *olen,
                                  xlat12_draw_stats *ds)
{
    return xlat12_ib_translate_draw_ex(xlat12_ib_m2tri_profile(), ex, in, n, out, olen, ds);
}
// build 0.0.481 (switch 56,  (D)) — THE RETRY of one single segment the caller found refused for ROOM
// (n48_mib_retry_wanted). NOINLINE, like the three 0.0.480 steps, so the policy carries none of its locals. The segment is
// a ONE-constituent unit (its own row of the unit table), with the frame pool only where a unit gets it (the descriptor
// path and a candidate buffer). gfx_mib.h's n48_mib_retry_single fills the output with the sentinel, translates, and
// refuses (undoing its pool placements) if any sentinel survives in the segment or in a pool dword it placed. Returns the
// segment's status; `why` says what happened. The caller's restore and gfxsrc_unit_after handle a refusal exactly as a
// unit's, including one that comes later (the copy guard).
static __attribute__((noinline)) uint32_t gfxsrc_unit_retry(xlat12_draw_extra *ex, uint32_t k, uint32_t from, uint32_t n,
                                                             uint32_t *out, uint32_t *olen, xlat12_draw_stats *ds, uint32_t st0,
                                                             uint32_t dp, bool build, uint32_t *why)
{
    Pf540Scope pfs(N48_PF_T_UNIT_RETRY);   // build 0.0.540 (switch 96, T4): one clock pair; OFF one load
    gRetryS.asked++;
    n48_mib_defer_ask_clear(&gUnitDefer);   // build 0.0.511 (switch 70): the retry's failed asks replace the first attempt's
    const uint32_t st = n48_mib_retry_single(&gfxsrc_xlat_m2tri, ex, &gUnitState, &gUnitPool, (dp && build) ? 1 : 0,
                                             &gUnitSegs[k < N48_XV_MAX_SEGS ? gUnitCFirst[k] : 0u], from, &gXdIb[from], n,
                                             out, olen, ds, st0, why);
    switch (*why) {
    case N48_MIB_RETRY_SENTINEL_IN:   gRetryS.sentinelIn++; break;
    case N48_MIB_RETRY_OK:            gRetryS.ok++; gRetryS.placed += gUnitState.placed; gRetryS.ownDw += gUnitState.own_dw;
                                      gRetryS.poolDw += gUnitState.pool_dw; break;
    case N48_MIB_RETRY_REFUSED:       gRetryS.refused++; break;
    case N48_MIB_RETRY_SENTINEL_LEFT: gRetryS.sentinelLeft++; break;
    default: break;
    }
    return st;
}
// build 0.0.506 (switch 70, gfx_unitdefer.h) — THE DEFERRED ROOM RETRY's four steps, NOINLINE like the unit steps so
// the policy carries none of their locals. (a) before a pass-0 first attempt: the frame-local list and the carry as they stand;
// (b) after the translate (and switch 56's retry): a unit refused for room is recorded with that snapshot, its pool records are
// taken back, the live list is rolled back to the snapshot (the refused attempt's feeds vouch for nothing) - 1 = deferred;
// (c) before the pass-1 retry: the snapshot back into the list and the carry; (d) after it: the final status counted.
static __attribute__((noinline)) void gfxsrc_defer_pre(void)
{
    n48_mib_defer_pre(&gUnitDefer, &gXdFrameLocal, &gPolicyUdCarry);
}
// build 0.0.511: the pass top - the previous pass's bounds that were hit are counted, then n48_mib_defer_begin (0.0.506's latch).
static __attribute__((noinline)) void gfxsrc_defer_begin(void)
{
    gUnitDefer511.wallOver += gUnitDefer.wall_over; gUnitDefer511.askOver += gUnitDefer.ask_over;
    gUnitDefer511.addsOver += gUnitDefer.adds_over; gUnitDefer511.provCapped += gUnitDefer.prov_capped;
    gUnitDefer512.conflicts += gUnitDefer.conflicts; gUnitDefer512.droppedC2 += gUnitDefer.dropped_c2;   // build 0.0.512
    gUnitDefer512.killOver += gUnitDefer.kill_over;
    n48_mib_defer_begin(&gUnitDefer, gUnitDeferOn);
}
static __attribute__((noinline)) uint32_t gfxsrc_defer_take(uint32_t k, uint32_t from, uint32_t to, bool build, uint32_t unitMap,
                                                            uint32_t isUnit, uint32_t st, uint32_t op, uint64_t provVa)
{
    // build 0.0.511: THE CONSUMER first (the harness's order): a PROVENANCE refusal whose failed ask names a VA an
    // earlier deferred unit of this pass writes. Else 0.0.506's room deferral, now recording the unit's write set before its
    // rollback. Either way the SAME mechanics follow: Apple's bytes back, the pool records undone, nothing downstream sees it.
    const uint32_t nIn = gXdBuild.n;
    const uint32_t capped0 = gUnitDefer.capped;
    uint32_t prov = 0u;
    // build 0.0.512 (C3, the 0.0.511 review's LOW-1): keyed on the REFUSING VA (ds.prov_va), not on any failed ask
    if (n48_mib_defer_take_prov_va(&gUnitDefer, gUnitDefer.pass, k, unitMap, st, op, provVa, N48_MIB_DEFER_MAX, &gXdFrameLocal,
                                   gXdIb, nIn, from, to)) {
        prov = 1u;
    } else if (!n48_mib_defer_take_w(&gUnitDefer, gUnitDefer.pass, k, unitMap, isUnit, st, op, N48_MIB_DEFER_MAX, &gXdFrameLocal,
                                     gXdIb, nIn, from, to)) {
        gUnitDeferS.capped += gUnitDefer.capped - capped0;
        return 0u;
    }
    if (build) memcpy(&gXdNew[from], &gXdIb[from], (size_t)(to - from) * 4u);   // Apple's bytes, exactly as a refusal leaves them
    gUnitDeferS.undone += n48_mib_unit_undo2(isUnit, st, &gUnitPool, &gUnitState);   // 0.0.522: + the spill tier; NO_ROOM: 0 dw
    gUnitDeferS.deferred++;
    if (prov) gUnitDefer511.provDeferred++;
    if (gUnitDefer.n == 1u) gUnitDeferS.passes++;
    if (gUnitDeferLines < 16u) {
        gUnitDeferLines++;
        const uint32_t di = gUnitDefer.n - 1u;
        if (prov) HWLOG(N48_DEFER70_PROV_FMT, (unsigned long long)(gXdC.judged + 1u), k, (unsigned long long)gUnitDefer.wva[di],
                        gUnitDefer.wk[di], gUnitDeferLines);
        else HWLOG(N48_DEFER70_ROOM_FMT, (unsigned long long)(gXdC.judged + 1u), k, gUnitDeferLines);
    }
    return 1u;
}
// (c): 1 = unit k is deferred and its snapshot is now in the list and the carry; 0 = not deferred (pass 1 skips it).
static __attribute__((noinline)) uint32_t gfxsrc_defer_load(uint32_t k)
{
    const uint32_t di = n48_mib_defer_index(&gUnitDefer, k);
    if (di == N48_MIB_DEFER_NONE) return 0u;
    // build 0.0.511: the snapshot AUGMENTED with the earlier retries' new entries (only VAs it lacks, never replacing one)
    gUnitDeferAug = n48_mib_defer_load_aug(&gUnitDefer, di, &gXdFrameLocal, &gPolicyUdCarry);
    gUnitDefer511.augmented += gUnitDeferAug;
    gUnitDeferS.retried++;
    return 1u;
}
// (d), build 0.0.511: called after EVERY segment's final status while 70 is latched ON (either pass). A translated retry hands
// its new entries to the retries after it (n48_mib_defer_retry_adds: pass 1 only); pass 1 counts and logs the final status.
static __attribute__((noinline)) void gfxsrc_defer_done(uint32_t k, uint32_t from, uint32_t to, uint32_t st, uint32_t op)
{
    // build 0.0.512 (C1): the kill set (pass 0 after a deferral; every retry) and the latest-wins hand-on (a translated retry)
    n48_mib_defer_done(&gUnitDefer, gUnitDefer.pass, k, &gXdFrameLocal, st, gXdIb, gXdBuild.n, from, to);
    if (!gUnitDefer.pass) return;
    const uint32_t di = n48_mib_defer_index(&gUnitDefer, k);
    const uint32_t prov = (di != N48_MIB_DEFER_NONE && gUnitDefer.why[di] == N48_MIB_DEFER_WHY_PROV) ? 1u : 0u;
    if (gUnitDeferLines < 16u) {
        gUnitDeferLines++;
        HWLOG(N48_DEFER70_RETRY_FMT, (unsigned long long)(gXdC.judged + 1u), k, prov ? "provenance" : "room", gUnitDeferAug,
              st ? "REFUSED" : "OK", st ? op : 0u, gUnitDeferLines);
    }
    if (!st) { gUnitDeferS.ok++; if (prov) gUnitDefer511.provOk++; return; }
    gUnitDeferS.refused++;
    if (prov) gUnitDefer511.provRefused++;
    if (st == (uint32_t)XLAT12_IB_ERR_DESC && op == (uint32_t)XLAT12_TDESC_NO_ROOM) gUnitDeferS.stillRoom++;
}
// (3) after the segment's FINAL status (translate, copy guard, fence): a refused unit takes back every record it placed
// in an EARLIER unit's NOP run (the pool journal - the policy's restore covers only its own bytes); a translated segment
// offers its own free runs to every later unit of this frame; a unit gets its unit480 line (capped per boot).
static __attribute__((noinline)) void gfxsrc_unit_after(uint32_t k, uint32_t segIb, uint32_t isUnit, uint32_t st, uint32_t op,
                                                        uint32_t *out, uint32_t olen, const xlat12_draw_extra *ex, bool build,
                                                        uint32_t dp)
{
    const uint64_t ibVa = ex->ib_va;   // the segment's own client VA: set (and only read here) with the descriptor path
    // build 0.0.481: n48_mib_unit_undo (gfx_mib.h) - a unit OR a switch-56 retried single (isUnit 2) whose FINAL
    // status is a refusal takes back its pool records; the journal holds only this segment's (F3, gfxsrc_unit_setup).
    const uint32_t undone = n48_mib_unit_undo2(isUnit, st, &gUnitPool, &gUnitState);   // build 0.0.522: + the spill tier
    if (isUnit == 2u) { gRetryS.undone += undone; if (st == N48_SEG_COPY_OVERLAP) gRetryS.laterRefused++; }
    else gUnitS.undone += undone;
    if (!st && build && dp) gUnitS.poolRuns += xlat12_pool_add_free(&gUnitPool, out, olen, ibVa);
    if (!isUnit) return;
    if (gUnitState.pack) {   // build 0.0.501 (switch 67): this unit's / retried single's translation ran PACK
        if (!st) { gUnitPackS.runs += gUnitState.pk_runs; gUnitPackS.recs += gUnitState.pk_recs; gUnitPackS.saved += gUnitState.pk_saved; }
        else if (st == XLAT12_IB_ERR_DESC && op == XLAT12_TDESC_NO_ROOM) gUnitPackS.exhausted++;
    }
    if (isUnit == 1u) {
        if (st) gUnitS.refused++;
        else { gUnitS.ok++; gUnitS.placed += gUnitState.placed; gUnitS.ownDw += gUnitState.own_dw; gUnitS.poolDw += gUnitState.pool_dw;
               gUnitS.unredir += gUnitState.unredir; gUnitS.invInline += gUnitState.inv_inline; gUnitS.hs += gUnitState.hs_patched; }
    }
    gUnitS.poolLost = gUnitPool.lost;
    if (gUnitS.lines < kUnitLines) {
        gUnitS.lines++;
        HWLOG(N48_UNIT_FMT, N48_UNIT_ARGS(gXdC.judged + 1u, k, segIb, gUnitCCount[k], st, op, &gUnitState,
                                          st ? 0u : gUnitState.last_head_out, st ? 0u : olen,
                                          n48_mib_unit_why(isUnit, st)));
    } else gUnitS.suppressed++;
}

// build 0.0.522 (switch 76, gfx_spill.h) — THE PASS TOP. Latched ONCE per pass, before any unit or retry (like `pack`): the
// hook's requests and the flight ring's verdicts are applied, a slice left BUILDING by an unstamped frame is freed, a ringmap
// rebuild or base move empties the table, a disarm (the arm level is no longer COMMIT) ends the quarantine, and - only when 76 is
// ON, the arm is COMMIT with the descriptor path and a candidate buffer, and the arena still holds the row where the arm reserved
// it - one FREE slice becomes this frame's spill pool. Otherwise gUnitState.spill is NULL and the translator's loops are 0.0.521's.
static __attribute__((noinline)) void gfxsrc_spill_begin(uint32_t arm, uint32_t dp)
{
    (void)arm;
    // fix pass SHOULD: the ARM's own state, not the per-frame level (a frame judged at DECIDE inside a standing arm does not disarm)
    if (gSpill.armed && (gXdArm != N48_SD_ARM_COMMIT || gXdShot.state != N48_CM_SHOT_ARMED)) { n48_sp_disarm(&gSpill); gSpillS.disarms++; }
    uint32_t rowOk = 0u;
    if (gSpill.armed && gRingMap.built && gRingMap.vaBase == gSpill.vaBase && gRingMap.base == gSpill.carve) {
        uint32_t off = 0u;
        rowOk = (n48_reloc_find(&gReloc, N48_SP_KEY, gRingMap.vaBase, &off) &&
                 n48_reloc_va(gRingMap.vaBase, off) == gSpill.rowVa) ? 1u : 0u;
        if (!rowOk) gSpillS.rowLost++;
    }
    const uint32_t on = (gSpillOn && arm == N48_SD_ARM_COMMIT && dp && gXdNew && gXdOut) ? 1u : 0u;
    const uint32_t s = n48_sp_begin(&gSpill, &gKsRing, on, gRingMap.built ? 1u : 0u, gRingMap.vaBase, gRingMap.base, rowOk);
    gSpillS.passes++;
    gSpillFrame = gXdC.judged + 1u;
    if (s != N48_SP_NONE) {
        n48_sp_pool_init(&gSpill, s, &gUnitSpill, gSpillShadow);
        gUnitState.spill = &gUnitSpill;
        gSpillS.offered++;
    } else {
        gUnitSpill.nrun = 0u; gUnitSpill.jn = 0u; gUnitSpill.lost = 0u;
        gUnitState.spill = nullptr;
    }
}

// =============================================================================================================================
// build 0.0.523 (an internal design note rev 2 items 9-11; gfx_copyguard.h n48_cg_redo_*, gfx_cgredo.h) —
// SWITCH 78, THE COPY-GUARD REDO. `78 | M << 8`: M 1 ON (= 334), M 2 OFF (= 590, the default and the boot value), bare `78` reads.
// Latched ONCE per pass (gfxsrc_cg_redo_begin, beside navi48_cg_seg_begin). ON, a segment whose translate succeeded but whose
// UNCOUNTED peek at the copy guard answers EVENT (or IN_FLIGHT with 37 OFF, a copy another thread owns, after a bounded wait)
// is undone exactly as gfxsrc_defer_take undoes (Apple's bytes, the unit's pool AND spill records, the frame-local list and the
// carry, both program memos), its OWN new pages are dropped from the recorder and re-based to a fresh ring mark (per page), and
// it is translated ONCE more with the same call. The ONLY admit is the unchanged, counted navi48_cg_seg_check at its original
// site. OFF: the peek is never asked, per_page stays 0 and every check is 0.0.522's. It writes no register, no page table and
// nothing of Apple's. All state is file-scope static, under gXdLock (the pass).
// =============================================================================================================================
static volatile uint32_t gCgRedoOn { 0u };
static n48_cg_redo_stats gCgRedoS {};
static n48_cg_redo_pre gCgRedoPre {};    // the frame-local list + carry before THIS segment's first translate (~3 KiB)
static n48_cg_why gCgRedoWhy {};         // the peek's answer
static struct {
    uint64_t frame, waitUs, segMark, redoMark;
    uint32_t on, redos, segMask, nk0, k, planK, planWhy, pad;
    uint32_t b108, segMask108;   // build 0.0.550 (switch 108): latched with `on`; the segments redone after a 108 wait
} gCgRedoF {};
// build 0.0.550 ( PLAN step 1; gfx_cgw108.h) - SWITCH 108 "cgwait". gCgw108Mode is written ONLY by `gfxneuter 108`.
// ON, 78's redo is live for the pass and an IN_FLIGHT refusal under switch 37 is waited on with the pass's MM-window priority
// RELEASED for the wait (Navi48MmPrioRelease), inside 78's own per-frame budget; see gfx_cgw108.h. OFF: 78 is 0.0.549's.
static volatile uint32_t gCgw108Mode { N48_CGW_OFF };
static n48_cgw_stats gCgw {};
// The per-pass latch (every pass, whatever 78 says: the refusal line reads frame/nk0/segMark).
static __attribute__((noinline)) void gfxsrc_cg_redo_begin(void)
{
    gCgRedoF.b108 = __atomic_load_n(&gCgw108Mode, __ATOMIC_RELAXED) == N48_CGW_ON ? 1u : 0u;   // build 0.0.550
    gCgRedoF.segMask108 = 0u;
    gCgRedoF.frame = gXdC.judged + 1u; gCgRedoF.on = n48_cgw_redo_on(gCgRedoOn ? 1u : 0u, gCgRedoF.b108 ? N48_CGW_ON : N48_CGW_OFF);
    gCgRedoF.redos = 0u; gCgRedoF.segMask = 0u;
    gCgRedoF.waitUs = 0ull; gCgRedoF.planK = ~0u; gCgRedoF.planWhy = 0u; gCgRedoPre.valid = 0u;
}
// Before each segment's FIRST translate: the recorder's count (nk0) and the ring mark (the refusal line's `seg` since), and -
// 78 ON only - the frame-local list and the carry as they stand (the redo's rollback point).
static __attribute__((noinline)) void gfxsrc_cg_redo_pre(uint32_t k)
{
    gCgRedoF.k = k; gCgRedoF.nk0 = navi48_cg_rec_count(); gCgRedoF.segMark = navi48_cg_ring_mark_now();
    if (gCgRedoF.on) n48_cg_redo_snap(&gCgRedoPre, k, &gXdFrameLocal, &gPolicyUdCarry);
    else gCgRedoPre.valid = 0u;
}
struct CgRedoCtx {
    xlat12_draw_extra *ex; uint32_t *out; uint32_t *olen; xlat12_draw_stats *ds;
    uint32_t k, from, to, isUnit, unitMap, dp; bool build; uint32_t undone;
};
// (2) THE UNDO, exactly gfxsrc_defer_take's: Apple's bytes, n48_mib_unit_undo2 (pool + 0.0.522's spill tier), the frame-local
// additions and the carry (gfx_cgredo.h), then both per-pass program memos.
static void cg_redo_undo_cb(void *ud)
{
    CgRedoCtx *c = static_cast<CgRedoCtx *>(ud);
    c->undone = n48_cg_redo_undo(gXdNew, gXdIb, c->from, c->to, c->build ? 1 : 0, c->isUnit, &gUnitPool, &gUnitState,
                                 &gCgRedoPre, &gXdFrameLocal, &gPolicyUdCarry);
    n48_pm_clear(&gPgmMemo);
    n48_pm_clear(&gPgmMemoShadow);
}
// (4) THE RE-TRANSLATE: the same call gfxsrc_policy makes, the unit set up again, `ds` re-zeroed; no switch-56 retry and no
// switch-70 deferral (the redo's answer is final).
static uint32_t cg_redo_xlat_cb(void *ud)
{
    CgRedoCtx *c = static_cast<CgRedoCtx *>(ud);
    if (c->unitMap) (void)gfxsrc_unit_setup(c->ex, c->k, c->from, c->dp, c->build);
    *c->ds = xlat12_draw_stats {};
    *c->olen = 0u;
    n48_mib_defer_ask_clear(&gUnitDefer);
    return xlat12_ib_translate_draw_ex(xlat12_ib_m2tri_profile(), c->ex, &gXdIb[c->from], c->to - c->from, c->out, c->olen,
                                       c->ds);
}
static int cg_redo_busy_cb(void *) { return navi48_cg_rec_inflight(); }
static void cg_redo_delay_cb(void *, uint32_t us) { IODelay(us); }
// build 0.0.551 (the 0.0.550 review's SHOULD 5): the wait's wall clock, mach_absolute_time based, in microseconds.
static uint64_t cg_redo_now_cb(void *)
{
    uint64_t ns = 0ull;
    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return ns / 1000ull;
}
// THE REDO SITE's helper: after gfxsrc_defer_take's `continue` and before the first `st == 0` accumulation, only for a segment
// whose translate succeeded (st 0). Returns the segment's status (0 when nothing was redone, or the redo's translate answer).
static __attribute__((noinline)) uint32_t gfxsrc_cg_redo(xlat12_draw_extra *ex, uint32_t k, uint32_t from, uint32_t to,
                                                         uint32_t *out, uint32_t *olen, xlat12_draw_stats *ds, uint32_t isUnit,
                                                         uint32_t unitMap, uint32_t dp, bool build)
{
    Pf540Scope pfs(N48_PF_T_CG_REDO);   // build 0.0.540 (switch 96, T4): one clock pair; OFF one load
    const uint32_t peek = navi48_cg_seg_peek(&gCgRedoWhy);   // UNCOUNTED: never an admit
    if (peek != N48_CG_EVENT && peek != N48_CG_IN_FLIGHT) return 0u;
    gCgRedoS.asked++;
    if (peek == N48_CG_EVENT) gCgRedoS.event++; else gCgRedoS.inflight++;
    // fix pass SHOULD 1: a futile redo - the refusing page belongs to an EARLIER segment (index < nk0), whose window the redo
    // does not re-base - is not eligible.
    if (!gCgRedoWhy.has || gCgRedoWhy.idx < gCgRedoF.nk0) { gCgRedoS.ineligible++; return 0u; }
    n48_cg_redo_in in {};
    in.on = gCgRedoF.on; in.reason = peek; in.pass = gUnitDefer.pass; in.is_unit = isUnit;
    in.seg_redone = (k < 32u && ((gCgRedoF.segMask >> k) & 1u)) ? 1u : 0u; in.frame_redos = gCgRedoF.redos;
    const uint32_t mm37 = navi48_mm_prio_switch(0u) ? 1u : 0u;
    const uint32_t mode108 = gCgRedoF.b108 ? (uint32_t)N48_CGW_ON : (uint32_t)N48_CGW_OFF;
    in.mm37 = n48_cgw_mm37(mm37, mode108);   // build 0.0.550 (switch 108): ON, the wait releases the priority instead
    in.self_owned = (peek == N48_CG_IN_FLIGHT && gCgRedoWhy.owner == (uintptr_t)current_thread()) ? 1u : 0u;
    uint32_t why = N48_CG_RDW_GO;
    const uint32_t plan = n48_cg_redo_plan(&in, &why);
    gCgRedoF.planK = k; gCgRedoF.planWhy = why;
    if (plan == N48_CG_RD_NO) {
        if (why == N48_CG_RDW_MM37) gCgRedoS.inflight37NoWait++;
        else if (why == N48_CG_RDW_SELF) gCgRedoS.selfOwned++;
        else if (why == N48_CG_RDW_FRAME_CAP) gCgRedoS.capped++;
        else gCgRedoS.ineligible++;
        return 0u;
    }
    if (k >= 32u || !n48_cg_redo_undo_ok(&gCgRedoPre, k)) { gCgRedoS.ineligible++; return 0u; }
    const uint32_t rel108 = n48_cgw_release(mode108, mm37, plan);   // build 0.0.550 (switch 108)
    if (plan == N48_CG_RD_WAIT) {
        const uint64_t left = n48_cgw_left(gCgRedoF.waitUs);   // this frame's remainder of N48_CG_REDO_WAIT_US (2000 us)
        uint64_t waited = 0ull;
        gCgRedoS.waits++;
        int clear = 0;
        if (rel108) {
            // build 0.0.550 (switch 108): FOR THE WAIT ONLY, the pass gives up its MM-window priority so the copier it waits on
            // does not yield to it (the reason a wait under 37 was futile); re-entered at this block's end, before the re-translate.
            Navi48MmPrioRelease rel;
            gCgw.released++;
            clear = n48_cgw_wait(&cg_redo_busy_cb, &cg_redo_delay_cb, &cg_redo_now_cb, nullptr, left, N48_CG_REDO_POLL_US,
                                 N48_CGW_WALL_CAP_US, &waited);   // 0.0.551: the step count AND a 2000 us wall-clock cap
        } else {
            clear = n48_cgw_wait(&cg_redo_busy_cb, &cg_redo_delay_cb, &cg_redo_now_cb, nullptr, left, N48_CG_REDO_POLL_US,
                                 N48_CGW_WALL_CAP_US, &waited);   // 0.0.551: the step count AND a 2000 us wall-clock cap
        }
        gCgRedoF.waitUs += waited;
        gCgRedoS.waitUs[waited == 0ull ? 0 : waited <= 500ull ? 1 : waited <= 1000ull ? 2 : 3]++;
        if (waited > gCgRedoS.waitUsMax) gCgRedoS.waitUsMax = waited;
        if (rel108) {
            gCgw.waitUs += waited;
            if (waited > gCgw.waitUsMax) gCgw.waitUsMax = waited;
            if (clear) gCgw.clear++; else gCgw.timeouts++;
        }
        if (!clear) { gCgRedoS.waitTimeout++; return 0u; }
    }
    CgRedoCtx c { ex, out, olen, ds, k, from, to, isUnit, unitMap, dp, build, 0u };
    gCgRedoF.segMask |= 1u << k;
    if (rel108) { gCgRedoF.segMask108 |= 1u << k; gCgw.redone++; }   // build 0.0.550 (switch 108)
    gCgRedoF.redos++;
    gCgRedoS.redone++;
    uint64_t mark = 0ull;
    const uint32_t st = n48_cg_redo_seq(navi48_cg_active_recorder(), navi48_cg_ring_ptr(), gCgRedoF.nk0, &cg_redo_undo_cb,
                                        &cg_redo_xlat_cb, &c, &mark);
    gCgRedoF.redoMark = mark;
    if (st) { gCgRedoS.thenRefused++; gCgRedoS.thenOther++; }   // the translator refused the redo: final
    return st;
}
// AFTER the original, counted check (every segment that reached it): the redo's outcome, and (a) THE PER-REFUSAL LINE -
// unconditional instrumentation, whatever 78 says: the first 32 refusals per boot, then every 64th, plus the first 4 of
// each arm. Decision-inert.
static uint64_t gCgRefusals = 0ull, gCgRefArm = ~0ull;
static uint32_t gCgRefArmLines = 0u;
static __attribute__((noinline)) void gfxsrc_cg_checked(uint32_t k, uint32_t ns, uint32_t r)
{
    const uint32_t redone = (gCgRedoF.frame == gXdC.judged + 1u && k < 32u && ((gCgRedoF.segMask >> k) & 1u)) ? 1u : 0u;
    if (redone && ((gCgRedoF.segMask108 >> k) & 1u)) { if (r == N48_CG_OK) gCgw.thenOk++; else gCgw.thenRefused++; }   // 0.0.550
    if (redone) {
        if (r == N48_CG_OK) gCgRedoS.thenOk++;
        else { gCgRedoS.thenRefused++;
               if (r == N48_CG_EVENT) gCgRedoS.thenEvent++; else if (r == N48_CG_IN_FLIGHT) gCgRedoS.thenInflight++;
               else gCgRedoS.thenOther++; }
    }
    if (r == N48_CG_OK) return;
    gCgRefusals++;
    bool line = gCgRefusals <= 32ull || (gCgRefusals % 64ull) == 0ull;
    if (gCgRefArm != gXdShot.armed_at_us) { gCgRefArm = gXdShot.armed_at_us; gCgRefArmLines = 0u; }
    if (gCgRefArmLines < 4u) { gCgRefArmLines++; line = true; }
    if (!line) return;
    const n48_cg_why *w = navi48_cg_last_why();
    const char *redo = redone ? "AFTER-REDO" : !gCgRedoF.on ? "off"
                     : gCgRedoF.planK == k ? n48_cg_redo_why_name(gCgRedoF.planWhy) : "not-asked";
    HWLOG(N48_CG_REF_FMT, (unsigned long long)(gXdC.judged + 1u), k, ns, n48_cg_reason_name(r),
          (unsigned long long)w->page, w->idx, w->nrec, !w->has ? "no-page" : (w->idx >= gCgRedoF.nk0 ? "new-in-seg" : "earlier-seg"),
          (unsigned long long)w->ev, w->kind, w->slot, (unsigned long long)w->lo, (unsigned long long)w->hi,
          (w->owner && w->owner == (uintptr_t)current_thread()) ? 1u : 0u,
          (unsigned long long)navi48_cg_pass_since(), (unsigned long long)gCgRedoF.segMark, (unsigned long long)w->since,
          (unsigned long long)w->now, redo, (unsigned long long)gCgRefusals);
}
// (b) THE D4' SEGMENT-REFUSED ATTRIBUTION (decision-inert): which cause set gXpAccD4.over this frame. cause 1 copy guard (with
// its reason and segment), 2 the translator, 3 another kext status.
static struct { uint64_t frame; uint32_t cg, xl, other, cgFirst, cgFirstSeg; } gXpD4Over {};
static __attribute__((noinline)) void gfxsrc_d4_over_note(uint32_t cause, uint32_t reason, uint32_t k)
{
    if (gXpD4Over.frame != gXdC.judged + 1u) {
        gXpD4Over.frame = gXdC.judged + 1u; gXpD4Over.cg = gXpD4Over.xl = gXpD4Over.other = 0u;
        gXpD4Over.cgFirst = 0u; gXpD4Over.cgFirstSeg = 0u;
    }
    if (cause == 1u) { if (!gXpD4Over.cg) { gXpD4Over.cgFirst = reason; gXpD4Over.cgFirstSeg = k; } gXpD4Over.cg++; }
    else if (cause == 2u) gXpD4Over.xl++;
    else gXpD4Over.other++;
}

// =============================================================================================================================
// build 0.0.512 Part B (gfx_clock88.h,  plan step 2) — THE CLOCK's SOURCE, INSTRUMENTATION ONLY. The translator's
// read-only T# observer (xlat12_draw_extra tex_note, set on every descriptor-path segment) keeps S's (identity 88) records for the
// frame; gfxsrc_policy's caller prints them once per frame (first N48_C88_LINES per boot) and sets the watch (Navi48Bringup.cpp)
// on S's first input surface. B3: the shape counters, per judged frame. Nothing here is read by any rule, writes a register, a page
// table, VRAM or a translated dword: the observer returns void and the translator never looks at what it did (tests/gfx_f84_test.cpp
// G512 OBSERVER: the same status and bytes with it set).
// =============================================================================================================================
static n48_c88_frame gC88F {};          // under gXdLock (the policy pass), like `ds`
static n48_c88_shapes gC88Sh {};        // B3, under gXdLock (gfxsrc_decide_frame)
static uint32_t gC88Lines { 0u }, gC88From { 0u }, gC88N { 0u }, gC88Seg { 0u };
static uint64_t gC88Last { 0ull };
// build 0.0.521 Part B (gfx_clock88.h): THE PRODUCER BY CONTENT. gfxsrc_decide_frame begins the scan per judged
// frame and walks every IB it read in full (in frame order, after that IB's own program items were identified, so the memo holds
// their keys); after the last IB the answer is counted and logged - before the policy pass, so the policy's mibseg-detail line
// (Part C) and gfxsrc_c88_frame_end (the B1/B2 gate) see it. Read-only: Apple's bytes in gXdIb and the program memo's stored keys
// (n48_sd_memo_peek_key: no read of any program, no memo statistic).
static n48_c88_ct gC88Ct {};            // under gXdLock (gfxsrc_decide_frame), like gC88Sh
static uint32_t gC88CLines { 0u };      // clock88c lines this boot
static n48_c88_tgt gC88Tgt {};          // the per-CB0-target log budgets (clock88c, Part C, B1), under gXdLock
static __attribute__((noinline)) void gfxsrc_c88_ct_begin(void) { n48_c88_ct_begin(&gC88Ct, gXdC.judged + 1u); }
static uint64_t gfxsrc_c88_key(void *ctx, uint64_t va) {
    (void)ctx;
    return n48_sd_memo_peek_key(&gXdMemo, navi48_shadercache_epoch(), va, nullptr);
}
static __attribute__((noinline)) void gfxsrc_c88_ct_ib(const uint32_t *in, uint32_t n, uint32_t k) {
    n48_c88_ct_walk(&gC88Ct, in, n, k, &gfxsrc_c88_key, nullptr);
}
static uint32_t gfxsrc_c88_producer(void) { return (gC88Ct.frame == gXdC.judged + 1u && gC88Ct.producer) ? 1u : 0u; }
// A producer frame whose first S target still has budget of `kind` (gfx_clock88.h PER-TARGET BUDGETS): 1, and counted.
static uint32_t gfxsrc_c88_producer_take(uint32_t kind, uint32_t per) {
    return gfxsrc_c88_producer() ? n48_c88_tgt_take(&gC88Tgt, gC88Ct.sCb0, kind, per) : 0u;
}
static __attribute__((noinline)) void gfxsrc_c88_ct_end(const n48_xv_frame *f) {
    if (gC88Ct.frame != gXdC.judged + 1u || !gC88Ct.producer) return;
    const uint32_t armed = gXdShot.state == N48_CM_SHOT_ARMED ? 1u : 0u;
    n48_c88_prod_note(&gC88Sh, 1u, gC88Ct.frame, armed);
    if (gC88CLines >= N48_C88_CLINES) return;
    if (!n48_c88_tgt_take(&gC88Tgt, gC88Ct.sCb0, N48_C88_TGT_K_CT, N48_C88_TGT_CT)) return;   // this target's lines are spent
    gC88CLines++;
    uint64_t t = 0ull, ns = 0ull; clock_get_uptime(&t); absolutetime_to_nanoseconds(t, &ns);
    HWLOG(N48_C88_CT_FMT, (unsigned long long)gC88Ct.frame, gC88Ct.sDraws, gC88Ct.sIb, gC88Ct.sAt, (unsigned long long)gC88Ct.sCb0,
          (unsigned long long)gC88Ct.sPs, f->nib > 0u ? f->ib[0].len : 0u, f->nib > 1u ? f->ib[1].len : 0u,
          f->nib > 2u ? f->ib[2].len : 0u, f->nib, gC88Ct.asks, gC88Ct.unkeyed, gC88Ct.ibs, gC88Ct.stops, armed,
          (unsigned long long)(ns / 1000000ull), gC88CLines, N48_C88_CLINES);
}
static void gfxsrc_tex_note(void *ctx, uint64_t id, uint32_t at_i, const uint32_t rec[8], uint64_t va) {
    Pf540Scope pfs(N48_PF_T_CB_TEX);   // build 0.0.540 (switch 96, T4): one clock pair; OFF one load
    (void)ctx;
    if (id != N48_C88_PS_ID || gC88Lines >= N48_C88_LINES) return;   // one compare for every other program
    if (!n48_c88_note(&gC88F, gXpD4Frame.judged, id, at_i, rec, va, gC88Seg) || gC88F.n != 1u) return;
    // the first S record of this frame: its CB0 (Apple's own stream before the draw) and the time
    const uint32_t at = at_i & 0xFFFFFFu;
    gC88F.cb0 = (gXdIb && gC88From + gC88N <= kXdIbDwords) ? n48_c88_cb0(&gXdIb[gC88From], gC88N, at) : 0ull;
    clock_sec_t cs = 0; clock_usec_t cu = 0; clock_get_calendar_microtime(&cs, &cu);
    uint64_t t = 0ull, ns = 0ull; clock_get_uptime(&t); absolutetime_to_nanoseconds(t, &ns);
    gC88F.wall_s = (uint64_t)cs; gC88F.wall_us = (uint32_t)cu; gC88F.up_ms = ns / 1000000ull;
}
// =============================================================================================================================
// build 0.0.531 item 4b ( lever 1; gfx_p87.h) — SWITCH 87: THE TEXT-ELEMENT T# LOG, READ-ONLY. `87 | M << 8`: M 1 ON
// (= 343), M 2 OFF (= 599, the default and the boot value), bare `87` reads; M 3 GEOM / M 4 DUMP are the post-STOP readback (the
// verb). OFF, gfxsrc_tex_note_ix is one load and a return. ON, the translator's T# observer with Apple's heap index stashes the
// records of the eight named programs for THIS judged frame (under gXdLock, like the pass), and p87_frame_end prints them after the
// gate answered - only for a frame it answered COMMIT - capped per arm. It writes only gP87 and the log.
static n48_p87 gP87 {};              // under gXdLock (the policy pass and the gate), except `on` (the verb) and the readback fields
// build 0.0.535 item 4: the draw's own CB0 and scissors as xlat12 keeps them (xlat12_tex_state), handed to the
// translation only while 87 is ON (ex.tex_state) and read here at each T# the observer is told about. Under gXdLock.
static xlat12_tex_state gP87Ts {};
// build 0.0.544 (switch 103; gfx_stale103.h): the pieces that read gP87Ts and the frame's state. All under gXdLock except the verb.
static n48_st_box gSt103BoxA = N48_ST_BOX_A_DEFAULT;   // the verb (M 4) is its only writer
static n48_st_box gSt103BoxB = N48_ST_BOX_B_DEFAULT;   // the verb (M 5) is its only writer
static n48_st_boxlog gSt103Box {};                     // the committed-draw box stash (instrument 1)
static n48_st_win gSt103Win {};                        // the re-opened window (instrument 2): secs from the verb (M 6)
static uint32_t gSt103SigLines { 0u };                 // instrument 3's lines this arm
static void st103_cb0(uint32_t *seen, uint64_t *va) {
    const uint32_t s = gP87Ts.seen;
    const uint32_t known = ((s & 1u) && ((s & 2u) || !gP87Ts.cb0_ext)) ? 1u : 0u;   // the rule tex531 prints " inh" by
    if (seen) *seen = s;
    if (va) *va = known ? (((uint64_t)(gP87Ts.cb0_ext & 0xFFu) << 40) | ((uint64_t)gP87Ts.cb0 << 8)) : 0ull;
}
// From the T# observer (ON / SHADOW): the record the NEXT ask is about (for its line) and, when the draw's window meets a box, the
// committed-draw stash. Read-only of everything but gSt103Note / gSt103Box.
static __attribute__((noinline)) void st103_note(uint64_t id, uint32_t at_i, uint32_t heap, const uint32_t rec[8]) {
    const uint64_t fr = gXdC.judged + 1u;
    gSt103Note.frame = fr; gSt103Note.ps = id; gSt103Note.at_i = at_i;
    gSt103Note.va = rec ? (((uint64_t)(rec[1] & 0xFFu) << 40) | ((uint64_t)rec[0] << 8)) : 0ull;
    (void)n48_st_box_note(&gSt103Box, &gSt103BoxA, &gSt103BoxB, fr, id, at_i, heap, rec, gP87Ts.seen, gP87Ts.cb0, gP87Ts.cb0_ext,
                          gP87Ts.win_tl, gP87Ts.win_br, gC88Seg, gC88From);
}
// The arm changed (a different armed_at_us): the table, the counters and every per-arm line cap start again.
static void st103_arm_scope(uint64_t arm) {
    if (gSt103Tab.arm == arm) return;
    n48_st_reset(&gSt103Tab, arm);
    n48_st_reset(&gSt103Sim, arm);   // build 0.0.545: the simulated-ON table is scoped with the real one
    gSt103C = n48_st_ctr {};
    gSt103SimC = n48_st_ctr {};
    gSt103Fc = n48_st_fr_ctr {};
    gSt103Box.lines = 0u; gSt103Box.n = 0u;
    gSt103SigLines = 0u;
    n48_st_win_arm(&gSt103Win);
}
// build 0.0.545: THIS FRAME'S COLOUR-TARGET SET, filled after the IB loop and BEFORE the policy pass asks
// (the frame-level CB exemption reads it). Every colour target the frame named - the witness's IB-end rows (hVa/hPage/hSys, walked
// already) and every per-draw CB target (gSt103Cbt, walked here through the frame's own VM unless an IB-end row already holds it) -
// as a key (page + isSys). Complete only when nothing is missing (n48_st_fset_close); the feed marks the same set afterwards, so
// the walk that the 0.0.544 feed paid moves here and is not paid twice.
static __attribute__((noinline)) void st103_frame_targets(const GfxcVm &vm, uint64_t frame, uint32_t isP, uint32_t readerOk,
                                                          const uint64_t *hVa, const uint64_t *hPage, const uint32_t *hSys,
                                                          uint32_t hHeld) {
    n48_st_fset &fs = gSt103Fs;
    n48_st_fset_begin(&fs, frame, isP);
    for (uint32_t q = 0; q < hHeld; q++) n48_st_fset_add(&fs, hVa[q], n48_st_key(hPage[q], hSys[q]));
    const uint32_t n = gSt103Cbt.n < N48_GCAP_CBT_MAX ? gSt103Cbt.n : N48_GCAP_CBT_MAX;
    for (uint32_t i = 0; i < n; i++) {
        const uint64_t va = gSt103Cbt.va[i];
        if (!va) continue;
        uint32_t held = 0u;
        for (uint32_t q = 0; q < hHeld; q++) if (hVa[q] == va) { held = 1u; break; }
        if (held) continue;
        uint64_t page = 0ull; bool sys = false;
        if (!gfxc_page(vm, va & ~0xfffull, page, sys)) page = 0ull;
        n48_st_fset_add(&fs, va, n48_st_key(page, sys ? 1u : 0u));
    }
    n48_st_fset_blind(&fs, readerOk, gSt103IbSkip);   // build 0.0.546: no reader, or an IB skipped -> incomplete (no exemption)
    n48_st_fset_close(&fs, gSt103Cbt.unseen, gSt103Cbt.n, N48_GCAP_CBT_MAX, gSt103CbtShort);
}
// THE FEED: one armed judged frame, after its gate answered. This frame's colour-target set (st103_frame_targets) is marked EXEC
// (the frame committed) or NOT_EXEC in the real table and, in SHADOW, in the SIMULATED-ON table as ON would have recorded it
// (n48_st_sim_exec: committed AND no simulated STALE this frame). `truncated` counts only real overflow: targets past the IB-end
// rows that the per-draw pass did NOT cover (its set incomplete), and per-draw targets past its own cap.
static __attribute__((noinline)) void st103_feed(uint64_t frame, uint32_t exec, uint32_t hHeld, uint32_t tgtN) {
    const uint64_t arm = gXdShot.armed_at_us;
    if (!arm) return;
    st103_arm_scope(arm);
    n48_st_fset &fs = gSt103Fs;
    const uint32_t sim = st103_mode() == N48_ST_M_SHADOW ? 1u : 0u;
    gSt103Tab.frames++;
    if (sim) gSt103Sim.frames++;
    if (fs.frame != frame) return;   // the set was not filled for this frame (not a readable frame): nothing named, nothing marked
    const uint64_t now = latch_now_us();
    gSt103Tab.now = now; gSt103Tab.role_now = fs.is_p ? N48_ST_ROLE_PLANE : 0u;
    gSt103Sim.now = now; gSt103Sim.role_now = gSt103Tab.role_now;
    const uint32_t simExec = n48_st_sim_exec(exec, fs.simStale);
    for (uint32_t i = 0; i < fs.n; i++) {
        n48_st_mark_key(&gSt103Tab, fs.va[i], fs.key[i], frame, exec, N48_ST_COV_UNKNOWN);
        if (sim) n48_st_mark_key(&gSt103Sim, fs.va[i], fs.key[i], frame, simExec, N48_ST_COV_UNKNOWN);
    }
    gSt103Tab.role_now = 0u; gSt103Sim.role_now = 0u;
    gSt103Tab.unresolved += fs.unres;
    if (sim) gSt103Sim.unresolved += fs.unres;
    const uint64_t tr = n48_st_trunc(&fs, tgtN, hHeld, gSt103Cbt.n, N48_GCAP_CBT_MAX);
    gSt103Tab.trunc += tr;
    if (sim) gSt103Sim.trunc += tr;
    n48_st_fr_count(&gSt103Fc, &fs, exec, gSt103Cbt.unseen);
}
// Instrument 2: once per arm, S seconds after the CONTINUOUS START, the per-frame logs that ran out get a second window. Nothing
// but line caps changes: tex531 (early and late), the PROVENANCE lines, late540's two, dpled841 (its block compares the epoch), the
// box and signature lines.
static __attribute__((noinline)) void st103_frame_top(uint64_t frame, uint32_t armed) {
    if (armed && gXdShot.armed_at_us) st103_arm_scope(gXdShot.armed_at_us);   // before this frame's first ask
    n48_st_fset_begin(&gSt103Fs, 0ull, 0u);   // build 0.0.545: no set proven for this frame until st103_frame_targets fills it
    gSt103CbtShort = 0u;
    gSt103IbSkip = 0u;   // build 0.0.546
    const uint64_t start = gXdShot.cont_start_us, now = latch_now_us();
    if (gXdShot.state != N48_CM_SHOT_ARMED || !n48_st_win_due(&gSt103Win, start, now)) return;
    HWLOG(N48_ST_WIN_FMT, gSt103Win.secs, (unsigned long long)frame, (unsigned long long)(now - start), gP87.lines, gP87.lateLines,
          (unsigned long long)gXdDp.provLines, gLtGateLines.early + gLtGateLines.late, gLtSegLines.early + gLtSegLines.late,
          gSt103Win.epoch);
    gP87.lines = 0u; gP87.lateLines = 0u;
    gXdDp.provLines = 0ull;
    n48_lt_lines_reset(&gLtGateLines);
    n48_lt_lines_reset(&gLtSegLines);
    gSt103Box.lines = 0u;
    gSt103SigLines = 0u;
    gSt103C.lines = 0u; gSt103C.exLines = 0u;   // build 0.0.545: the STALE / exemption lines re-open too
}
// Instruments 1 and 3, after the gate answered: the box records of a COMMITTED frame (drawn or NOPed read from the candidate IB at
// the record's own dword), and its IB-length signature. Log only.
static __attribute__((noinline)) void st103_frame_end(uint64_t frame, uint32_t committed, const n48_xv_frame *f) {
    const uint32_t out = n48_st_box_frame_end(&gSt103Box, frame, committed);
    for (uint32_t k = 0; k < out; k++) {
        const n48_st_brec &e = gSt103Box.r[k];
        const n48_p87_tsharp t = n48_p87_decode(e.rec);
        const uint64_t ix = (uint64_t)e.from + e.at;
        const uint32_t dc = (gXdNew && ix < kXdIbDwords) ? n48_st_draw_class(gXdNew[ix]) : N48_ST_D_UNKNOWN;
        const uint32_t id = n48_p87_id(e.ps);
        const uint32_t cbKnown = ((e.seen & 1u) && ((e.seen & 2u) || !e.cb0_ext)) ? 1u : 0u;
        HWLOG(N48_ST_BOX_FMT, n48_st_box_name(e.boxes), (unsigned long long)frame, n48_st_draw_name(dc), e.seg, e.at,
              id < N48_P87_IDS ? kN48P87Ids[id].name : "pgm", (unsigned long long)e.ps, e.tex, e.heap, (unsigned long long)t.base,
              t.w, t.h, t.fmt, t.sw, t.comp, (unsigned long long)(((uint64_t)(e.cb0_ext & 0xFFu) << 40) | ((uint64_t)e.cb0 << 8)),
              cbKnown ? "" : " inh", n48_p87_sc_x(e.tl), n48_p87_sc_y(e.tl), n48_p87_sc_x(e.br), n48_p87_sc_y(e.br),
              e.rec[0], e.rec[1], e.rec[2], e.rec[3], e.rec[4], e.rec[5], e.rec[6], e.rec[7]);
    }
    if (!committed || !f || gSt103SigLines >= N48_ST_SIG_LINES) return;
    n48_lt_sig sg {};
    sg.nib = f->nib <= N48_LT_MAX_IBS ? f->nib : N48_LT_MAX_IBS;
    for (uint32_t k = 0; k < sg.nib; k++) sg.len[k] = f->ib[k].len;
    char sig[64];
    (void)n48_lt_sig_str(&sg, sig, sizeof sig);
    gSt103SigLines++;
    HWLOG(N48_ST_SIG_FMT, (unsigned long long)frame, sig, f->nib, gSt103SigLines, N48_ST_SIG_LINES);
}
// build 0.0.545: the STOP report's new lines (also printed by the verb). Log only.
static __attribute__((noinline)) void st103_report2() {
    const n48_st_fr_ctr &c = gSt103Fc;
    if (!gSt103Tab.arm) HWLOG(N48_ST_PREV_FMT);   // build 0.0.546: label, never reset from the verb
    HWLOG(N48_ST_SIM_FMT, gSt103Sim.used, N48_ST_ROWS, (unsigned long long)gSt103Sim.markExec, (unsigned long long)gSt103Sim.markRef,
          (unsigned long long)gSt103Sim.unresolved, (unsigned long long)gSt103Sim.evictExec, (unsigned long long)gSt103Sim.lost,
          (unsigned long long)gSt103Sim.frames, (unsigned long long)gSt103SimC.v[N48_ST_V_STALE],
          (unsigned long long)gSt103SimC.v[N48_ST_V_EXEMPT_FCB], (unsigned long long)gSt103SimC.v[N48_ST_V_P_ONCE]);
    HWLOG(N48_ST_WOULD_FMT, (unsigned long long)c.wouldP, (unsigned long long)c.wouldOther, (unsigned long long)c.wouldCommP,
          (unsigned long long)c.wouldCommOther, (unsigned long long)c.pActual, (unsigned long long)c.pSim);
    const uint64_t now = latch_now_us();
    for (uint32_t t = 0; t < 2u; t++) {
        const n48_st_tab &tb = t ? gSt103Sim : gSt103Tab;
        uint64_t on = 0ull, omx = 0ull, oo = 0ull;
        n48_st_open(&tb, now, &on, &omx, &oo);
        HWLOG(N48_ST_REC_FMT, t ? "SIMULATED-ON" : "real", (unsigned long long)tb.recN, (unsigned long long)tb.recMaxUs,
              (unsigned long long)tb.recOver1s, (unsigned long long)on, (unsigned long long)omx, (unsigned long long)oo);
    }
    HWLOG(N48_ST_FS_FMT, (unsigned long long)c.fsOk, (unsigned long long)c.fsNo, (unsigned long long)c.fsUnseen,
          (unsigned long long)c.fsCbOver, (unsigned long long)c.fsShort, (unsigned long long)c.fsUnres, (unsigned long long)c.fsOver,
          (unsigned long long)c.cbtUnseen, (unsigned long long)gSt103C.v[N48_ST_V_EXEMPT_FCB],
          (unsigned long long)gSt103C.v[N48_ST_V_P_ONCE], (unsigned long long)gSt103C.unarmed, (unsigned long long)gSt103C.pgReused);
    HWLOG(N48_ST_FS2_FMT, (unsigned long long)c.fsNoRead, (unsigned long long)c.fsIbSkip, (unsigned long long)gSt103Tab.evictRole,
          (unsigned long long)gSt103Sim.evictRole);
    if (n48_st_void(&gSt103Tab, &gSt103Sim))   // build 0.0.546: LOST or a plane/layer row evicted, either table
        HWLOG(N48_ST_VOID_FMT, (unsigned long long)gSt103Sim.lost, (unsigned long long)gSt103Tab.lost,
              (unsigned long long)gSt103Sim.evictRole, (unsigned long long)gSt103Tab.evictRole);
}
static void st103_report(const char *how) {
    const uint32_t m = st103_mode();
    HWLOG(N48_ST_REPORT_FMT, n48_st_mode_name(m), how, (unsigned long long)gSt103Tab.arm, gSt103Tab.used, N48_ST_ROWS,
          (unsigned long long)gSt103Tab.markExec, (unsigned long long)gSt103Tab.markRef, (unsigned long long)gSt103Tab.unresolved,
          (unsigned long long)gSt103Tab.trunc, (unsigned long long)gSt103Tab.evictExec, (unsigned long long)gSt103Tab.lost,
          (unsigned long long)gSt103Tab.outOfOrder, (unsigned long long)gSt103Tab.resets, (unsigned long long)gSt103Tab.frames);
    HWLOG(N48_ST_REPORT2_FMT, (unsigned long long)gSt103C.asks, (unsigned long long)gSt103C.v[N48_ST_V_NOPAGE],
          (unsigned long long)gSt103C.v[N48_ST_V_NOROW], (unsigned long long)gSt103C.v[N48_ST_V_FRESH],
          (unsigned long long)gSt103C.v[N48_ST_V_OLDER], (unsigned long long)gSt103C.v[N48_ST_V_EXEMPT_SELF],
          (unsigned long long)gSt103C.v[N48_ST_V_EXEMPT_SAME], (unsigned long long)gSt103C.v[N48_ST_V_STALE],
          (unsigned long long)gSt103C.byProof[N48_ST_P_LEDGER], (unsigned long long)gSt103C.byProof[N48_ST_P_RESPROV],
          (unsigned long long)gSt103C.byProof[N48_ST_P_FRAMELOCAL], (unsigned long long)gSt103C.refused,
          (unsigned long long)gSt103C.shadowed, (unsigned long long)gSt103C.cbUnknown, gSt103C.lines, N48_ST_LINES);
    HWLOG(N48_ST_REPORT3_FMT, gSt103BoxA.x0, gSt103BoxA.y0, gSt103BoxA.x1, gSt103BoxA.y1, gSt103BoxB.x0, gSt103BoxB.y0, gSt103BoxB.x1,
          gSt103BoxB.y1, gSt103Win.secs, (unsigned long long)gSt103Win.fires, (unsigned long long)gSt103Box.seen,
          (unsigned long long)gSt103Box.kept, (unsigned long long)gSt103Box.noWin, (unsigned long long)gSt103Box.over,
          (unsigned long long)gSt103Box.printed, (unsigned long long)gSt103Box.suppressed, (unsigned long long)gSt103Box.uncommitted,
          gSt103Box.lines, N48_ST_BOX_LINES, gSt103SigLines, N48_ST_SIG_LINES);
    st103_report2();   // build 0.0.545: the simulated-ON table, the recovery times, the frame target sets, LOST
}
// The CONTINUOUS STOP: this arm's table and counters as the arm left them (ON / SHADOW only).
static __attribute__((noinline)) void st103_arm_stop() {
    if (n48_st_active(st103_mode())) st103_report(" - CONTINUOUS STOP: this arm's table and counters");
}
static void gfxsrc_tex_note_ix(void *ctx, uint64_t id, uint32_t at_i, uint32_t heap, const uint32_t rec[8]) {
    Pf540Scope pfs(N48_PF_T_CB_TEX);   // build 0.0.540 (switch 96, T4): one clock pair; OFF one load
    (void)ctx;
    if (n48_st_active(st103_mode())) st103_note(id, at_i, heap, rec);   // build 0.0.544 (switch 103): OFF one load
    if (__atomic_load_n(&gP87.on, __ATOMIC_ACQUIRE) != N48_P87_ON) return;   // OFF: one load
    if (n48_p87_note(&gP87, gXpD4Frame.judged, id, at_i, heap, rec))
        n48_p87_note_state(&gP87, gP87Ts.seen, gP87Ts.cb0, gP87Ts.cb0_ext, gP87Ts.win_tl, gP87Ts.win_br);
}
static __attribute__((noinline)) void p87_frame_end(uint64_t frame, uint32_t committed, uint64_t cb0) {
    const uint32_t out = n48_p87_frame_end(&gP87, frame, committed);
    for (uint32_t k = 0; k < out; k++) {
        const n48_p87_rec &e = gP87.r[k];
        const n48_p87_tsharp t = n48_p87_decode(e.rec);
        const uint32_t cbKnown = (e.st_seen & 1u) && ((e.st_seen & 2u) || !e.st_cb0_ext), winKnown = (e.st_seen & 0xCu) == 0xCu;
        HWLOG(N48_P87_FMT, (unsigned long long)frame, (unsigned long long)n48_p87_cb0_va(&e), cbKnown ? "" : " inh",
              n48_p87_sc_x(e.st_win_tl), n48_p87_sc_y(e.st_win_tl), n48_p87_sc_x(e.st_win_br), n48_p87_sc_y(e.st_win_br),
              winKnown ? "" : " inh", (unsigned long long)cb0, kN48P87Ids[e.id].name, kN48P87Ids[e.id].ident, e.at,
              e.tex, e.heap, (unsigned long long)t.base, t.w, t.h, t.fmt, t.sw, t.comp, t.wcomp, t.meta, e.rec[0], e.rec[1],
              e.rec[2], e.rec[3], e.rec[4], e.rec[5], e.rec[6], e.rec[7]);
    }
}
static void p87_report_line(const char *how) {
    HWLOG(N48_P87_REPORT_FMT, __atomic_load_n(&gP87.on, __ATOMIC_ACQUIRE) == N48_P87_ON ? "ON (T# lines of committed frames)"
                                                                                       : "OFF (default)", how,
          (unsigned long long)gP87.seen, (unsigned long long)gP87.kept, (unsigned long long)gP87.dupes,
          (unsigned long long)gP87.overFrame, (unsigned long long)gP87.frames, (unsigned long long)gP87.printed,
          (unsigned long long)gP87.suppressed, gP87.lines, N48_P87_LINES, (unsigned long long)gP87.uncommitted, gP87.dumps,
          gP87.dumpRefused);
    HWLOG(N48_P87_REPORT2_FMT, (unsigned long long)gP87.byId[0], (unsigned long long)gP87.byId[1], (unsigned long long)gP87.byId[2],
          (unsigned long long)gP87.byId[3], (unsigned long long)gP87.byId[4], (unsigned long long)gP87.byId[5],
          (unsigned long long)gP87.byId[6], (unsigned long long)gP87.byId[7]);
    HWLOG(N48_P87_REPORT3_FMT, (unsigned long long)N48_P87_LATE_FROM, gP87.lateLines, N48_P87_LATE_LINES,   // build 0.0.540 6(b)
          (unsigned long long)gP87.latePrinted);
}
// THE READBACK (DUMP): [off, off + len) of VRAM through the MM window, printed as hex lines (N48_P87_DUMP_LINE bytes each) between a
// HDR and an END line. Verb thread only; refused while a commit arm stands. File-scope buffer (the verb's frame stays small).
static uint32_t gP87Buf[N48_P87_DUMP_LINE / 4u];
static char gP87Hex[2u * N48_P87_DUMP_LINE + 1u];
static __attribute__((noinline)) uint32_t p87_dump(uint64_t arg) {
    uint64_t off = 0ull, fbStart = 0ull, vramSize = 0ull; uint32_t len = 0u;
    if (!navi48_vram_aperture(fbStart, vramSize)) vramSize = 0ull;
    const uint32_t d = n48_p87_dump_plan(arg, hw_cm_armed() || gXdShot.cont ? 1u : 0u, vramSize, &off, &len);
    HWLOG(N48_P87_REF_FMT, (unsigned long long)off, len, n48_p87_dump_name(d));
    if (d != N48_P87_D_OK) { gP87.dumpRefused++; return d; }
    const uint32_t no = ++gP87.dumps;
    const uint32_t lines = (len + N48_P87_DUMP_LINE - 1u) / N48_P87_DUMP_LINE;
    HWLOG(N48_P87_HDR_FMT, no, gP87.gtag, (unsigned long long)off, len, gP87.gw, gP87.gh, gP87.gbpp, gP87.gsw, lines);
    uint32_t fnv = 2166136261u, fails = 0u;
    static const char hx[] = "0123456789abcdef";
    for (uint32_t at = 0u; at < len; at += N48_P87_DUMP_LINE) {
        const uint32_t n = (len - at < N48_P87_DUMP_LINE) ? len - at : N48_P87_DUMP_LINE;   // len is a multiple of 256: n is 128
        const uint8_t *b = reinterpret_cast<const uint8_t *>(gP87Buf);
        if (!navi48_vram_read_mm(off + at, gP87Buf, n / 4u)) {
            fails++;
            for (uint32_t k = 0; k < n / 4u; k++) gP87Buf[k] = 0u;
        }
        for (uint32_t k = 0; k < n; k++) { gP87Hex[2u * k] = hx[b[k] >> 4]; gP87Hex[2u * k + 1u] = hx[b[k] & 15u]; }
        gP87Hex[2u * n] = '\0';
        fnv = n48_p87_fnv(fnv, b, n);
        HWLOG(N48_P87_HEX_FMT, no, at, gP87Hex);
    }
    HWLOG(N48_P87_END_FMT, no, len, fails, fnv);
    return N48_P87_D_OK;
}
// =============================================================================================================================
// build 0.0.524 item 4 (an internal design note) — SWITCH 79's PER-FRAME PROBE of S's texture 0, READ-ONLY. Called
// at the end of gfxsrc_c88_frame_end, so only on a B1 frame (the content gate and its per-target budget), and under its own cap of
// N48_T0_LINES line pairs. (a) the first and last page through THIS frame's own page tables, with the sys bit (a system page is
// never a VRAM key); (b) 16 MM-window reads of 64 dwords at P (C1: timed, only under 79, only on these capped frames); (c) the
// producer ledger (gXdLed), (d) the R5' hazard set (t0src_hz: n48_hz_probe / n48_hz_count on a const set, no counter moves),
// (e) the residency-provenance table (gXdRp) - all by the page; (f) the newest map and unmap covering the VA and one other context
// that mapped the same memory object. Under gXdLock like the pass. It writes only its own statics (gT0Lines, gT0S, gT0Buf) and the
// log: no register, no page table, no VRAM, nothing of Apple's and nothing any rule reads.
// =============================================================================================================================
static void t0src_hz(uint64_t page, uint32_t *filt, uint64_t *hits, uint32_t *exact, uint64_t *namer, uint64_t *va);   // beside gR5Ring
static uint32_t gT0Lines { 0u };
static struct { uint64_t reads, readFail, us, usMax, torn; } gT0S {};
static uint32_t gT0Buf[64];   // one MM read (256 B): a file-scope static, under gXdLock like the pass
static __attribute__((noinline)) void gfxsrc_t0src_probe(const GfxcVm &vm) {
    if (!gT0On) return;                                   // C1: only under 79 ...
    const uint32_t ln = n48_t0_take_line(&gT0Lines);      // ... and only on the capped frames
    if (!ln) return;
    const uint64_t va = gC88F.va[0];
    const uint32_t *r0 = gC88F.rec[0];
    const uint64_t vaN = (va + n48_t0_tex_bytes(r0, xlat12_format_elem_bytes((r0[1] >> 20) & 0x1FFu)) - 1ull) & ~0xfffull;
    // (a)
    uint64_t pg0 = 0ull, pgN = 0ull, off0 = 0ull, offN = 0ull;
    bool sys0 = false, sysN = false, ok0 = false, okN = false;
    const bool w0 = gfxc_page(vm, va & ~0xfffull, pg0, sys0), wN = gfxc_page(vm, vaN, pgN, sysN);
    if (w0 && !sys0) off0 = vmib_to_vram_off(pg0, vm.fbStart, vm.vramSize, ok0);
    if (wN && !sysN) offN = vmib_to_vram_off(pgN, vm.fbStart, vm.vramSize, okN);
    const uint32_t c0 = n48_t0_pg_class(w0 ? 1u : 0u, sys0 ? 1u : 0u, ok0 ? 1u : 0u);
    const uint32_t cN = n48_t0_pg_class(wN ? 1u : 0u, sysN ? 1u : 0u, okN ? 1u : 0u);
    const uint32_t use0 = n48_t0_pg_usable(c0);
    uint64_t barPhys = 0ull, barSize = 0ull;
    const uint32_t bar = (use0 && navi48_bar0_aperture(barPhys, barSize) && off0 < barSize) ? 1u : 0u;
    // (b)
    uint32_t zero = N48_T0_ZERO_UNREAD, d0 = 0u, d1 = 0u, d2 = 0u, d3 = 0u;
    if (use0) {
        uint64_t t0 = 0ull, t1 = 0ull, ns = 0ull;
        uint32_t z = 0u, i = 0u;
        clock_get_uptime(&t0);
        for (; i < 16u; i++) {
            gT0S.reads++;
            if (!navi48_vram_read_mm(off0 + (uint64_t)i * 64u * 4u, gT0Buf, 64u)) { gT0S.readFail++; break; }
            if (!i) { d0 = gT0Buf[0]; d1 = gT0Buf[1]; d2 = gT0Buf[2]; d3 = gT0Buf[3]; }
            z += n48_t0_zeros(gT0Buf, 64u);
        }
        clock_get_uptime(&t1);
        absolutetime_to_nanoseconds(t1 - t0, &ns);
        gT0S.us += ns / 1000ull;
        if (ns / 1000ull > gT0S.usMax) gT0S.usMax = ns / 1000ull;
        if (i == 16u) zero = z;
    }
    // (c) (d) keyed by the walked page (the ledger's and the hazard set's own key); (e) by its VRAM offset
    uint32_t ledTok = 0u, hzF = 0u, hzEx = 0u;
    uint64_t ledVa = 0ull, ledCtx = 0ull, hzHits = 0ull, hzNamer = 0ull, hzVa = 0ull, rpVa = 0ull;
    const uint32_t led = use0 ? n48_t0_led_probe(&gXdLed, pg0, &ledTok, &ledVa, &ledCtx) : 0u;
    if (use0) t0src_hz(pg0, &hzF, &hzHits, &hzEx, &hzNamer, &hzVa);
    const uint32_t rp = use0 ? n48_t0_rp_probe(&gXdRp, off0, &rpVa) : 0u;
    HWLOG(N48_T0_FMT, (unsigned long long)gC88F.frame, (unsigned long long)va, n48_t0_pg_prefix(c0),
          (unsigned long long)(use0 ? off0 : pg0), n48_t0_pg_prefix(cN), (unsigned long long)(n48_t0_pg_usable(cN) ? offN : pgN), bar,
          zero, d0, d1, d2, d3, led, ledTok, (unsigned long long)ledVa, hzF, (unsigned long long)hzHits, hzEx, (unsigned long long)hzNamer,
          (unsigned long long)hzVa, rp, (unsigned long long)rpVa, ln);
    // (f)
    static n48_t0_map mp, mo;
    static n48_t0_unmap um;
    uint32_t torn = 0u;
    mp = n48_t0_map {}; mo = n48_t0_map {}; um = n48_t0_unmap {};
    (void)n48_t0_map_newest(&gT0Map, va, &mp, &torn);
    (void)n48_t0_unmap_newest(&gT0Unmap, va, &um, &torn);
    (void)n48_t0_map_other(&gT0Map, mp.mem, mp.ctxSeq, &mo, &torn);
    gT0S.torn += torn;
    HWLOG(N48_T0_MAP_FMT, (unsigned long long)gC88F.frame, (unsigned long long)mp.seq, mp.ctxSeq, mp.pid,
          (unsigned long long)mp.up_ms, (void *)(uintptr_t)mp.mem, mp.seq ? n48_t0_cls_name(&gT0Cls, mp.cls) : "-",
          (unsigned long long)mp.memLen, (unsigned long long)mp.off, (unsigned long long)mp.size, mp.flags, mp.rc8, mp.mem0c,
          (unsigned long long)um.up_ms, (unsigned long long)um.size, mo.ctxSeq, mo.pid, (unsigned long long)mo.va, torn, ln);
}
// After the policy pass: this frame's S lines (B1) and the watch on S's first input (B2). noinline: gfxsrc_decide_frame's frame
// does not carry its locals.
static __attribute__((noinline)) void gfxsrc_c88_frame_end(const GfxcVm &vm, const n48_xv_frame *f, uint32_t ctxSeq) {
    if (gC88F.frame != gXpD4Frame.judged || !gC88F.n || gC88F.printed) return;
    gC88F.printed = 1u;
    // build 0.0.513: the line cap and the watch slots are spent only on the producer's shape 8736|14352
    // (n48_c88_take_frame); an S draw in any other frame (the early pre-arm ones) prints nothing and arms nothing.
    // build 0.0.521 Part B: the gate is the CONTENT scan's answer for this frame, not its IB shape.
    if (!n48_c88_take_frame(&gC88Lines, (gC88Ct.frame == gC88F.frame && gC88Lines < N48_C88_LINES) ?
                                            gfxsrc_c88_producer_take(N48_C88_TGT_K_B1, N48_C88_TGT_B1) : 0u)) return;
    gC88Last = gC88F.frame;
    int widx = -1;
    {   // B2: the watch on texture 0's surface (the first two distinct surfaces per boot)
        const uint32_t *r0 = gC88F.rec[0];
        const uint32_t eb = xlat12_format_elem_bytes((r0[1] >> 20) & 0x1FFu);
        const uint64_t ext = n48_c88_extent(r0, eb);
        uint64_t vram = 0ull;
        const int vok = gfxsrc_rp_walk(&vm, gC88F.va[0], &vram);
        uint32_t idx = N48_C88_WATCH;   // build 0.0.524 item 6: a full table leaves idx unset, so it must print -1, not 0
        const uint32_t added = navi48_c88_watch_add(ctxSeq, gC88F.va[0], ext, vram, vok ? 1u : 0u, &idx);   // 0.0.546: its context
        if (added || idx < N48_C88_WATCH) {
            uint32_t n = 0u; navi48_c88_watch_state(&n, nullptr, nullptr, nullptr, nullptr);
            if (idx < n) widx = (int)idx;
        }
        if (added)
            HWLOG(N48_C88_ADD_FMT, idx, 0u, (unsigned long long)gC88F.va[0], (unsigned long long)ext,
                  (uint32_t)((((r0[1] >> 30) & 3u) | ((r0[2] & 0x3FFFu) << 2)) + 1u), (uint32_t)(((r0[2] >> 14) & 0xFFFFu) + 1u), eb,
                  (unsigned long long)vram, vok ? " (its first page, through this frame's own page tables)" : " - VRAM UNRESOLVED (MM-window writes not watched)");
    }
    for (uint32_t i = 0; i < gC88F.n && i < N48_C88_TEX; i++) {
        const uint32_t *r = gC88F.rec[i];
        HWLOG(N48_C88_FMT, (unsigned long long)gC88F.frame, f->nib > 0u ? f->ib[0].len : 0u, f->nib > 1u ? f->ib[1].len : 0u,
              f->nib > 2u ? f->ib[2].len : 0u, f->nib, (unsigned long long)gC88F.wall_s, gC88F.wall_us, (unsigned long long)gC88F.up_ms,
              gC88F.seg, gC88F.at[i], (unsigned long long)gC88F.cb0, gC88F.tex[i], (unsigned long long)gC88F.va[i],
              r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], i == 0u ? widx : -1, gC88Lines, N48_C88_LINES);
    }
    gfxsrc_t0src_probe(vm);   // build 0.0.524 item 4 (switch 79): after the walk and the B1 lines, B1 frames only
}
static void c88_report_line() {
    uint32_t wn = 0u, wl = 0u; uint64_t v0 = 0ull, v1 = 0ull, un = 0ull;
    navi48_c88_watch_state(&wn, &v0, &v1, &wl, &un);
    HWLOG(N48_C88_REPORT_FMT, (unsigned long long)gC88Sh.p14352, (unsigned long long)gC88Sh.p14352Armed,
          (unsigned long long)gC88Sh.b14544, (unsigned long long)gC88Sh.b14544Armed, gC88Lines, N48_C88_LINES,
          (unsigned long long)gC88Last, wn, (unsigned long long)v0, (unsigned long long)v1, wl, N48_C88_WATCH_LINES, (unsigned long long)un);
    HWLOG(N48_C88_CREPORT_FMT, (unsigned long long)N48_C88_S_KEY, (unsigned long long)gC88Sh.prod, (unsigned long long)gC88Sh.prodArmed,
          (unsigned long long)gC88Sh.prodLast, gC88CLines, N48_C88_CLINES, (unsigned long long)gXdMibsegDetailSLines, N48_C88_DETAIL_S,
          gC88Tgt.n, N48_C88_TGT_MAX, gC88Tgt.over);
}
// build 0.0.524 item 5 (switch 79): the ring totals and C1's MM-read time, on the drawelide66 report and switch 79's own line.
static void t0src_report_line(const char *how) {
    const uint64_t mh = __atomic_load_n(&gT0Map.head, __ATOMIC_RELAXED), uh = __atomic_load_n(&gT0Unmap.head, __ATOMIC_RELAXED);
    HWLOG(N48_T0_REPORT_FMT, gT0On ? "ON" : "OFF (default)", how, (unsigned long long)mh,
          (unsigned long long)n48_t0_wraps(mh, N48_T0_MAP_N), (unsigned long long)uh, (unsigned long long)n48_t0_wraps(uh, N48_T0_UNMAP_N),
          (unsigned long long)gT0S.torn, gT0Lines, N48_T0_LINES, (unsigned long long)gT0S.reads, (unsigned long long)gT0S.readFail,
          (unsigned long long)gT0S.us, (unsigned long long)gT0S.usMax, (unsigned long long)navi48_peer_res2_count());
}
__attribute__((always_inline))
static void gfxsrc_policy(const GfxcVm &vm, n48_xv_frame *f, uint32_t n, uint64_t ibVa, uint32_t dp, uint64_t dctxKey,
                          uint32_t arm, uint64_t boundCtx, uint32_t wsBound) {
    // 0.0.433 (an internal design note) — THE MM-WINDOW PRIORITY SCOPE, FIRST STATEMENT. RAII so nesting/owner
    // (gfx_mmprio.h, Navi48Bringup.cpp) are exact across every return path this function has, including the single
    // early `if (!gXdOut) return;` below, without a manual exit call at every one.
    Navi48MmPrioScope mmPrioScope;
    Navi48MmTakerScope mmTaker(N48_MMT_JUDGE);    // build 0.0.514 A3: the judge's gVramMmLock holds (read-only instrument)
    // D8/item 5 (D4-PRIME-FIXES.md item 8,  (B); reviewer item 5, 0.0.442, review of 0.0.441) —
    // READ ONCE PER PASS, AND READ THE LATCH EVERYWHERE IN THE PASS, NOT JUST AT gfxsrc_cprov_eval. Through
    // 0.0.441 this latch was computed AFTER gXpAccD4's own zero (so that one site still read the live `gD4On`
    // directly), and the pass's other three D4' sites (the READSET flag, the copy-guard-refusal fallback, and the
    // independent merge block) each re-read the live switch too - up to five reads of a `volatile` the verb thread
    // can change between any two of them, when ONE value should describe what this whole pass decided. Moved to
    // the very FIRST statement (before anything it gates), so every gD4On-dependent site below reads
    // `gXpD4Frame.d4` and none reads the live switch again until the NEXT pass's own top.
    gXpD4Frame.judged = gXdC.judged + 1u; gXpD4Frame.d4 = (gXpOn && gD4On) ? 1u : 0u;
    gXpD4Frame.fold = (gXpD4Frame.d4 && gD4FoldOn) ? 1u : 0u;   // build 0.0.494: switch 61, latched here and only here
    // R1 (an internal design note Q2, item C): this frame's own r4_waits/r4_memwrites sum, over every segment.
    uint32_t frameR4Waits = 0u, frameR4Memwrites = 0u;
    static xlat12_ib_segment segs[N48_XV_MAX_SEGS];
    static GfxDescCtx dctx;   // M4-DESC-KEXT-PORT: read only when dp; under gXdLock like the rest of this function
    // 0.0.430 — THE SINGLE-IB PHASE TIMERS. Read-only: a handful of uptime reads around work this pass
    // already does, accumulated in gMibPol and printed on the MIB-0 policy line. They run ONLY for a single-IB frame
    // (`f->nib == 1`), which is the population's 15.4 ms/run figure is about.
    // 0.0.434 (an internal design note Part 1) — AND NOW ALSO FOR nib >= 2, into the SEPARATE
    // gMibPol2 (a multi-IB pass was, through 0.0.433, two loads and no clock read at every one of these sites; it
    // still is for nib == 0, a shape-refused frame). `polSingle`/`polMulti` are mutually exclusive per frame (nib is
    // exactly one value), so every site below shares ONE pair of clock reads and ONE set of local phase totals;
    // `polTarget` says which accumulator (or neither) they belong to. `gPolDescTarget` lets gfxsrc_desc_read fold
    // the descriptor reads into the SAME accumulator's `desc_ns`.
    const uint32_t polSingle = (f->nib == 1u) ? 1u : 0u;
    const uint32_t polMulti  = (f->nib >= 2u) ? 1u : 0u;
    n48_mib_pol * const polTarget = polSingle ? &gMibPol : (polMulti ? &gMibPol2 : nullptr);
    // build 0.0.506 (stack): the seven clock/phase accumulators are file-scope statics now, re-zeroed here at every pass top
    // exactly as the locals were initialised (under gXdLock, like `segs`/`dctx`/`ds`): switch 70's second pass is a back edge
    // around the whole segment loop, and with these seven u64 on the stack gfxsrc_decide_frame (which inlines this function)
    // grew by 0x40; with them static it does not grow. Same values, same reads, same writes.
    static uint64_t polT0, polT1, phSetup, phXlat, phCons, phFence, phLog;
    polT0 = 0ull; polT1 = 0ull; phSetup = 0ull; phXlat = 0ull; phCons = 0ull; phFence = 0ull; phLog = 0ull;
    // 0.0.426 (MIB-COMMIT B1/B2): `n` arrives as IB 0's dwords (the call site is unchanged). With the frame CONCATENATED it
    // is the WHOLE buffer's length - sum of every IB's declared length, which the gather put in gXdBuild.ib_n - so the
    // memcpy below copies the concatenation and the per-IB segment loop can slice it. OFF, gXdBuild.mib is 0 and `n` is
    // exactly what the caller passed, byte for byte 0.0.425's.
    if (gXdBuild.mib) {
        uint32_t tot = 0u;
        for (uint32_t k = 0; k < f->nib && k < N48_XV_MAX_IBS; k++) tot += gXdBuild.ib_n[k];
        n = tot;
    }
    uint32_t total = 0;
    gXdBuild.ok = 0; gXdBuild.nseg = 0; gXdBuild.n = n;
    for (uint32_t z = 0; z < N48_XV_MAX_SEGS; z++) gRectFbSeg[z] = 0u;   // build 0.0.547 (switch 105): this pass's own
    for (uint32_t z = 0; z < N48_XV_MAX_SEGS; z++) gPws93SegConv[z] = 0u;   // build 0.0.537 fix round item 1: this pass's own
    gXdBuild.nsegPre = 0u; gXdBuild.units = 0u;   // build 0.0.481: cleared with nseg (F2, the census label)
    // 0.0.369: the kind this frame's segments have, and the three things the COMMIT gate makes a HEADLESS frame
    // prove. Cleared here on every frame, exactly like `seg[]` below: a stale acceptance must never describe a new frame.
    gXdBuild.kind = N48_CM_KIND_UNSET; gXdBuild.hlIbSegments = 0; gXdBuild.hlOk = 0; gXdBuild.hlTotal = 0;
    gXdBuild.lutPlane = 0u;   // 0.0.401: a stale plane verdict must never describe a new frame
    gXdBuild.fill = 0u;       // 0.0.404: nor may a stale fill identity make a plane frame a reservable fill
    gXdBuild.plane = 0u;      // 0.0.420 (P1): nor may a stale plane identity make a filler frame a reservable plane
    gXdBuild.segDraws = 0u;   // 0.0.438: nor may a stale draw count vouch for a new frame
    gXdBuild.md_ok = 0u; gXdBuild.md_clause = 0u; gXdBuild.md_detail = 0ull;   // R1 (D4-PRIME.md item C): cleared at the pass top
    gXdBuild.csElided = 0u;   // build 0.0.487: a previous frame's elision never describes this one
    gXdBuild.drawElided = 0u; // build 0.0.500: nor switch 66's
    gXdBuild.deRows = gDrawElideOn & 0x7u;   // build 0.0.500 (switch 66): read ONCE per pass, like 57 below; 0.0.512: 0x7 (M 7, glass)
    gXdBuild.deRows = n48_an110_rows(an110_mode(), gXdBuild.deRows);   // build 0.0.552 (switch 110): AN's bit, only beside 66's rows
    gUnitState.pack = gUnitPackOn ? 1u : 0u;  // build 0.0.501 (switch 67): read ONCE per pass, before any unit or retry
    gfxsrc_spill_begin(arm, dp);              // build 0.0.522 (switch 76): read ONCE per pass, before any unit or retry
    gXdBuild.xib = gXibOn & N48_MIB_XIB_MASK; gXdBuild.leadMask = 0u;   // build 0.0.505 (switch 69): read ONCE per pass
    gfxsrc_defer_begin();   // build 0.0.506 (switch 70): read ONCE per pass; no deferral carried over (0.0.511: noinline)
    gXdBuild.fence71 = gFence71On ? 1u : 0u;   // build 0.0.508 (switch 71): read ONCE per pass, before either fence search
    // build 0.0.487 (switch 57): read ONCE per pass - every segment of this frame is translated under one answer - and
    // P4 answers from THIS frame's own gathered programs.
    const uint32_t csOn = gCsElideOn ? 1u : 0u;
    // build 0.0.535 (switch 91): read ONCE per pass too; only on 57's elision and only for WindowServer's own frame.
    const uint32_t ncOn = (gNclearOn && csOn && wsBound) ? 1u : 0u;
    // build 0.0.536 (switch 92): read ONCE per pass; only for WindowServer's own frame.
    const uint32_t r2On = (gRect92On && wsBound) ? 1u : 0u;
    // build 0.0.537 (switch 93): read ONCE per pass; only for WindowServer's own frame.
    const uint32_t pwOn = (gPws93On && wsBound) ? 1u : 0u;
    const uint32_t tcOn = gTc97On ? 1u : 0u;   // build 0.0.540 item 5 (switch 97): read ONCE per pass; every segment
    gXdCsN.f = f;
    // 0.0.406: the input-free fill's per-frame facts. Cleared here so a frame that is not a fill can never be
    // judged by a previous frame's pointer.
    gXdFillPtrVa = 0ull; gXdFillHasTable = 0u; gXdFillNImg = 0u;
    for (uint32_t i = 0; i < N48_XV_MAX_SEGS; i++) gXdBuild.seg[i] = n48_cm_seg {};
    // 0.0.421 (MIB-COMMIT H4): THE FRAME'S ACCUMULATED READ-SET STARTS EMPTY. Every segment this policy
    // translates is merged into gXpAcc below; the gate then judges the UNION. Guarded by `gXpOn` so an OFF build
    // touches nothing (the gate never reads it when OFF), and re-zeroed here — at the frame boundary — so no input
    // can survive into the next frame.
    if (gXpOn) gXpAcc = n48_cp_consumer {};
    // D4' (D4-PRIME.md item 3/H4): the frame's D4' union starts empty too, guarded the same way and re-zeroed at the
    // same frame boundary, so no input can survive into the next frame. Reads the LATCH (item 5), not the live switch.
    if (gXpD4Frame.d4) gXpAccD4 = n48_cp_consumer_d4 {};
    if (gXpD4Frame.d4) gXpD4FoldN = 0u;   // build 0.0.494: this frame's fold count, zeroed with the union
    if (!gXdOut) return;                                  // no scratch: leave nseg 0, the honest "nothing accepted"
    const bool build = gXdNew && n && n <= kXdIbDwords;
    if (build) memcpy(gXdNew, gXdIb, (size_t)n * 4u);     // Apple's bytes under everything we do not translate
    gXdRes.vm = &vm; gXdRes.io[0] = 0; gXdRes.io[1] = 0;
    gXdRes.frameDesc = 0;                                 //: this frame's descriptor evidence starts empty
    gXdRes.descPortOn = dp ? 1u : 0u;                     // M4-DESC-KEXT-PORT: 0 unless the switch is on
    dctx.vm = &vm; dctx.ctx = dctxKey;
    if (polTarget) { clock_get_uptime(&polT0); gPolDescTarget = polTarget; }   //(c): setup begins here
    uint32_t ns = 0;
    // 0.0.426 (MIB-COMMIT B2) — THE MULTI-IB SEGMENT STAGE. When the frame was concatenated (gXdBuild.mib, set by the gather
    // under switch 36), EACH IB is segmented on its OWN slice `&gXdIb[ib_off[k]]` and its offsets are shifted to global, so
    // no segment can ever span an IB boundary (the gate re-proves the same property, B5/H2). The headless fallback is NOT
    // run for nib > 1 (B2: ENCODER only): it recognises one encoder stream, not a concatenation of them. OFF (`mib` 0) this
    // is 0.0.425's single call, `ns` and `total` exactly as before.
    gXdBuild.kind = N48_CM_KIND_ENCODER;
    if (gXdBuild.mib) {
        // 0.0.427 ( condition (3)): THE STAGE IS gfx_mib.h's PURE n48_mib_segment NOW (it was inline through
        // 0.0.426). It segments each IB on its own slice and shifts offsets to global, returns 0 if ANY IB produced no
        // segments or the table truncated, and fills gXdBuild.ib_nseg[]. The kext and the host test run the same code.
        uint32_t tot = 0u;
        // 0.0.430: the same pure stage now also reports WHY it refused, on the MIB-0 segment line. The
        // diag is read-only: it changes no segment, no bound and no refusal - n48_mib_segment's own answer is untouched.
        n48_mib_seg_diag mibseg {};
        // build 0.0.505 (switch 69, CROSS-IB C1): the latched rules (0 = 0.0.504's stage) and the leads they formed.
        // The gate gets `leadMask` only with a non-zero answer; the census reads the stage's answer either way.
        uint32_t leadMask = 0u;
        ns = n48_mib_segment(gXdIb, f->nib < N48_XV_MAX_IBS ? f->nib : N48_XV_MAX_IBS,
                             gXdBuild.ib_off, gXdBuild.ib_n, segs, N48_XV_MAX_SEGS,
                             gXdBuild.ib_nseg, &tot, &mibseg, gXdBuild.xib, &leadMask);
        n48_mib0_note_seg(&gMib0, &mibseg);
        total = ns ? tot : 0u;
        gXdBuild.leadMask = ns ? leadMask : 0u;
        gfxsrc_xib_census(f->nib < N48_XV_MAX_IBS ? f->nib : N48_XV_MAX_IBS, ns, leadMask);   // C4: read-only, every run
    } else {
        ns = xlat12_ib_segments(gXdIb, n, segs, N48_XV_MAX_SEGS, &total);
    }
    // 0.0.369 — THE HEADLESS FALLBACK, and it is a FALLBACK, never an alternative. It runs only while the switch
    // is on AND only when xlat12_ib_segments found NOTHING (`ns == 0`), so no stream is ever judged by both recognisers, and
    // the gate re-checks that same condition from `hlIbSegments` rather than trusting this branch. The kind recorded here is
    // what the gate reads; ENCODER is recorded positively too, so "nobody chose" stays distinguishable from "encoder".
    if (!ns && gXdHeadless && !gXdBuild.mib) {
        xlat12_hl_report hl {};
        uint32_t hlTotal = 0;
        gXdHl.asked++;
        const uint32_t np = xlat12_ib_headless_passes(gXdIb, n, segs, N48_XV_MAX_SEGS, &hlTotal, &hl);
        gXdHl.lastWhy = hl.why; gXdHl.lastAt = hl.at; gXdHl.lastDetail = hl.detail;
        if (hl.why < XLAT12_HL_REASONS) gXdHl.byWhy[hl.why]++;
        if (np && hl.why == XLAT12_HL_OK) {
            gXdHl.found++;
            ns = np; total = hlTotal;
            gXdBuild.kind = N48_CM_KIND_HEADLESS;
            gXdBuild.hlIbSegments = 0u;          // the branch condition itself: xlat12_ib_segments returned 0 on THIS buffer
            gXdBuild.hlOk = 1u;                  // set only inside `hl.why == XLAT12_HL_OK`
            gXdBuild.hlTotal = hlTotal;
        } else {
            gXdHl.refused++;
            for (uint32_t i = 0; i < N48_XV_MAX_SEGS; i++) segs[i] = xlat12_ib_segment {};   // a refusal leaves no rows behind
        }
    }
    // build 0.0.480 (C1, switch 55) — THE UNITS. Read ONCE per pass. Only an ENCODER segmentation that is complete
    // (`ns == total`) is merged; n48_mib_units never lets a unit cross an IB (the gate's COVER-per-IB rung re-proves it).
    // gUnitSegs keeps the segment stage's own answer (the constituents); segs[] then holds the units and flows through
    // the SAME per-segment loop below. A failed merge puts segs[] back exactly as the segment stage left it. OFF: one
    // volatile load, and segs[]/ns/total are untouched.
    const uint32_t unitsOn = gUnitsOn;
    // build 0.0.481: the SEGMENT STAGE's own count, BEFORE the unit stage can replace segs[] - the
    // count every one-segment rule reads (gXdBuild.nsegPre's own comment). Switch 56 is read ONCE per pass, like 55.
    const uint32_t nsegPre = n48_mib_nseg_of(ns, total, N48_XV_MAX_SEGS);
    const uint32_t retryOn = gRetryOn;
    const uint32_t unitMap = unitsOn ? gfxsrc_units_form(f, n, segs, &ns, &total, dctxKey) : 0u;
    f->nseg = ns;
    gXdBuild.nseg = (ns == total && ns <= N48_XV_MAX_SEGS) ? ns : 0u;   // more segments than rows: nothing is buildable
    gXdBuild.nsegPre = nsegPre; gXdBuild.units = unitMap;   // build 0.0.481: with no unit formed nsegPre == nseg
    // R0 (; an internal design note Q2, item C) — `ok` MOVED HERE, from its 0.0.440 position after the
    // segment loop (and after the R1 block below). 0.0.440 reset `ok` to 0 at the pass top (above) and set it only
    // AFTER the R1 block tested it, so `if (gMdMode && build && gXdBuild.ok)` could never see anything but a
    // leftover 0 - the R1 scan was UNREACHABLE for every frame, in every mode, found by the decide40 operator before
    // touching the PC. `ok`'s own formula is unchanged (`build && gXdBuild.nseg`); moving it here - right after
    // `nseg` is itself finalised, and well before the R1 block - makes it available to that block on THIS pass, not
    // a stale one. Nothing between here and the old site reads `gXdBuild.ok`, so this changes WHEN it is computed,
    // never WHAT it holds by the time gfxsrc_commit_try/the gate read it later - OFF (gMdMode 0) is unaffected either
    // way, since the R1 block's own `gMdMode &&` short-circuits before `ok` is ever read there.
    gXdBuild.ok = build && gXdBuild.nseg ? 1u : 0u;
    uint32_t segIb = 0u;   // B2: which IB owns segment k (only read when gXdBuild.mib)
    // 0.0.436 (an internal design note Part 1, design "2. M") — THE PER-PASS MEMO CLEAR. Once
    // per gfxsrc_policy pass, before the segment loop, unconditionally (cheap either way: just `n->0`) so a memo
    // row can never survive into a pass it was not filled by, whatever mode 38 is set to at the time. Both the
    // real T+M memo and SHADOW-M's separate side-trial memo are cleared here, on the same discipline.
    n48_pm_clear(&gPgmMemo);
    n48_pm_clear(&gPgmMemoShadow);
    // 0.0.437 — ONE GUARD WINDOW PER FRAME. Reset the page recorder and mark the ring position
    // ONCE per pass, HERE, before the segment loop - not before every segment's own translate, as 0.0.435 had it.
    // The recorder then accumulates every page read since the PASS began (across every segment), and each
    // segment's navi48_cg_seg_check (still called after every segment's own translate, unchanged below) scans every
    // guard event since the pass began: a copy that rewrites a page segment 0 read, landing before segment k's
    // check, now refuses the frame at k instead of being invisible to it (the hole a per-segment reset left open).
    navi48_cg_seg_begin();
    gfxsrc_cg_redo_begin();   // build 0.0.523 (switch 78): latched ONCE per pass, with the guard window
    // build 0.0.448 item 3 (switch 45): ONE MORE PER-PASS CLEAR, same discipline as the two above - cheap
    // either way (just `n->0`), unconditional, so a frame-local entry can never survive into a pass it was not
    // fed by. gfxsrc_policy is called once per judged frame, so "cleared at pass start" and "never crossing a
    // frame" are the SAME statement here.
    n48_dl_clear(&gXdFrameLocal);
    if (polTarget) { clock_get_uptime(&polT1); phSetup = n48_pol_ns(polT0, polT1); }
    // build 0.0.506 (switch 70, gfx_unitdefer.h,  (1)) — THE SEGMENT LOOP RUNS IN TWO PASSES. Pass 0 is every
    // segment, exactly as before (the body below is NOT re-indented, so its source pins still name it). Pass 1 runs only when
    // pass 0 deferred a unit (only possible with 70 latched ON), visits ONLY the deferred units, in segment (= GPU) order, loads
    // each one's snapshot and runs the SAME body once more: its answer is the unit's final status and everything below reads it.
    // The pass counter is gUnitDefer.pass (static, not stack: gfxsrc_policy is inlined into gfxsrc_decide_frame).
    for (gUnitDefer.pass = 0u; gUnitDefer.pass < 2u; gUnitDefer.pass++) {
    if (gUnitDefer.pass) { if (!gUnitDefer.n) break; segIb = 0u; }   // B2's owner walk starts again at IB 0 (it only moves forward)
    for (uint32_t k = 0; k < ns && k < N48_XV_MAX_SEGS; k++) {
        const uint32_t from = segs[k].start, to = segs[k].end;
        if (gUnitDefer.pass && !gfxsrc_defer_load(k)) continue;   // build 0.0.506: pass 1 = the deferred units, each on its snapshot
        // B2: segments are appended in IB order, so the owner advances monotonically. `from` is global; `off_k` is that IB's
        // offset in the concatenated buffer.
        if (gXdBuild.mib)
            while (segIb + 1u < f->nib && from >= gXdBuild.ib_off[segIb] + gXdBuild.ib_n[segIb]) segIb++;
        gXdBuild.seg[k].head = segs[k].head;
        gXdBuild.seg[k].start = from;
        gXdBuild.seg[k].end = to;
        gXdBuild.seg[k].status = XLAT12_ERR_ARG;          // until the translator says otherwise
        gXdBuild.seg[k].out_len = 0;
        // 0.0.446: the `mibseg:` row, seeded exactly as f->seg_status[k] is on the bounds refusal below.
        gMibSegSt[k] = XLAT12_ERR_ARG; gMibSegOp[k] = 0u; gMibSegIb[k] = (uint8_t)(segIb < 255u ? segIb : 255u);
        if (to <= from || to > n || (to - from) > kXdIbDwords) { f->seg_status[k] = XLAT12_ERR_ARG; continue; }
        xlat12_draw_extra ex {};
        ex.pgm_ctx = &gXdRes;
        ex.pgm_profile = &gfxsrc_pgm_profile;
        // 0.0.351: THE TWO FIELDS THIS WHOLE SECTION EXISTS FOR. Derived and verified once, at arm
        // time, by gfxsrc_ring_open() - no VRAM read happens here, on Apple's own submit thread. Zero means the
        // ring was not open, and a translated NGG vertex stage would store its attributes to VA 0; the two cases
        // are counted apart so a run never has to infer which one it got.
        ex.ring_va = gXdRing.ring_va;
        ex.gs_sgpr0_va = gXdRing.gs_sgpr0_va;
        if (ex.ring_va) gXdRing.segsWithRing++; else gXdRing.segsWithout++;
        // 0.0.389 (notes 880 H6 (e), 881) — GAP 1, behind `accel gfxneuter 27 | 1 << 8`, OFF BY DEFAULT.
        // gfx_rasterarm.h carries the whole rationale. OFF, both helpers return 0 and the two lines below are
        // `ex.flags |= 0` and `ex.rsrc3_gs = 0` - which is exactly what 0.0.388 built here. The counters are
        // bumped on EVERY segment so a run can tell "the switch was off" from "no segment reached this line".
        {
            const uint32_t raOn = gRaOn;
            gRa.asks++;
            ex.flags   |= n48_ra_flags(raOn, XLAT12_EXTRA_RASTER);
            ex.rsrc3_gs = n48_ra_rsrc3(raOn, XLAT12_RSRC3_GS_CU_EN);
            if (raOn) gRa.applied++;
        }
        // build 0.0.453 item 2 (Fix D, inv-f84/REPORT.txt), `accel gfxneuter 50 | M << 8`, OFF BY DEFAULT.
        // XLAT12_EXTRA_RASTER_PER_DRAW is a flag that ALREADY EXISTS in xlat12_ib.h; nothing before this build
        // task set it. It is valid only together with XLAT12_EXTRA_RASTER (its own header comment) - a segment with
        // TWO render passes (F84 seg 3: raster_follow 4, one VIEW2/FDCC_CONTROL pair per pass) refuses DRAW_SHAPE
        // under switch 27's per-TRANSLATION rule (`raster_follow != 2`, xlat12_ib.c ~2640) even though each pass on
        // its own is a complete VIEW+ATTRIB follow-on. This is a SEPARATE switch from switch 27 (gRaOn), deliberately
        // NOT a change to the two lines above: gfx_rasterarm_test.cpp asserts, as an invariant of switch 27 itself,
        // "ON: flags are exactly XLAT12_EXTRA_RASTER" / "ON: the per-draw raster flag is NOT set", and checks the
        // exact text of the two lines above appears unchanged - folding this in there would fail that host test and
        // silently change what "switch 27 ON" has always meant (including on already-analysed hardware runs). ON,
        // this segment's `ex` gains BOTH flags and the SAME rsrc3_gs switch 27 uses (assigned AFTER switch 27's own
        // assignment above, so switch 27 OFF + this ON is not clobbered back to 0). Corpus proof (inv-f84/corpus.sh,
        // 113 decide44 frames, 879 segments, independently reproduced against this exact translator, this build):
        // 192 segments refused -> OK, 0 OK -> refused, byte-identical output on the 127 already-OK segments.
        {
            const uint32_t rdOn = gRaPerDrawOn;
            gRaPd.asks++;
            if (rdOn) {
                ex.flags |= XLAT12_EXTRA_RASTER | XLAT12_EXTRA_RASTER_PER_DRAW;
                ex.rsrc3_gs = XLAT12_RSRC3_GS_CU_EN;
                gRaPd.applied++;
            }
        }
        // 0.0.398 ( DESIGN item 1): THE FILL-COLOUR RETARGET. OFF (the default and the boot value) this is
        // one volatile load per segment and NOTHING else. ON, the VA is re-read from the arena (n48_reloc_find, <= 16
        // rows, no MMIO) rather than trusted from the verb call, so a carve/epoch change that emptied the arena leaves
        // the flag off and counts the segment instead of pointing the fill at bytes that are no longer ours.
        // 0.0.399 F1 COMMENT CORRECTED (0.0.400,): THE ROOT CLAUSE IS GONE, because translation runs BEFORE the
        // keystone writes root[511], so a root clause here would refuse the very committing fill frame it exists to
        // serve. 0.0.400: THE GATE IS RE-ASKED HERE, per segment, against THIS frame's own binding (`boundCtx`,
        // from `wf`), on the ARENA and RING clauses only; root[511] liveness is the COMMIT PATH's answer. A frame the
        // commit gate does NOT hand the keystone never reaches client memory, so its retarget is inert.
        // `n48_reloc_find` is the VA-base clause's own enforcement (a moved VA base finds nothing); a refusal is counted
        // under its own clause and leaves the fill translating as OFF.
        if (gXdFillColorOn) {
            const uint32_t fgate = gfxsrc_fillcolor_gate(boundCtx);
            if (fgate != N48_FILL_GATE_OK) {
                gXdFillColorS.gateRefused[fgate]++;
            } else {
                uint32_t foff = 0;
                if (n48_reloc_find(&gReloc, kN48FillColorKey, gRingMap.vaBase, &foff)) {
                    ex.flags |= XLAT12_EXTRA_FILL_COLOR;
                    ex.fill_color_va = n48_reloc_va(gRingMap.vaBase, foff);
                    gXdFillColorS.segsOn++;
                } else {
                    gXdFillColorS.segsLost++;
                }
            }
        }
        // 0.0.409: THE PAIR PRE-RESOLVE. OFF (the default and the boot value) this is one volatile load per
        // segment and NOTHING else, so the translator's output is 0.0.408's, byte for byte. ON, the translator is handed
        // the bit and the counters it returns are accumulated for the verb's ONE report line. No line is logged here:
        // there is no new per-frame line.
        if (gXdPairPre) { ex.flags |= XLAT12_EXTRA_PAIR_PRE; gXdPairPreS.segsOn++; }
        // D4' (D4-PRIME.md item 3): OFF (the default and the boot value) this is one volatile load per segment and
        // NOTHING else, so the translator's output is byte-identical whatever gD4On does. ON, every draw's read-set
        // is accumulated into ds.rs_* - see xlat12_ib.c's d_readset_accum.
        if (gXpD4Frame.d4) ex.flags |= XLAT12_EXTRA_READSET;
        // build 0.0.487 (switch 57, COMPUTE-N.md C3): OFF (the default and the boot value) this is one test of a local
        // and NOTHING else - the flag is never set and gfxsrc_cs_is_n is never called, so the translator's output is 0.0.485's.
        if (csOn) { ex.flags |= XLAT12_EXTRA_CS_ELIDE; ex.cs_ctx = &gXdCsN; ex.cs_is_n = &gfxsrc_cs_is_n; gCsElideS.segsOn++; }
        if (ncOn) { ex.flags |= XLAT12_EXTRA_NCLEAR; gNclearS.segsOn++; }   // build 0.0.535 (switch 91): OFF, one test
        if (r2On) { ex.flags |= XLAT12_EXTRA_RECT2D; gRect92S.segsOn++; }   // build 0.0.536 (switch 92): OFF, one test
        // build 0.0.537 (switch 93): OFF, one test. ON, only where the translation's first packet is one the CP runs.
        if (pwOn) {
            if (n48_mib_start_runs(gXdIb, &segs[k], n)) { ex.flags |= XLAT12_EXTRA_PWS; gPws93S.segsOn++; }
            else gPws93S.headNotRun++;
        }
        if (tcOn) { ex.flags |= XLAT12_EXTRA_TBLCACHE; gTc97S.segsOn++; }   // build 0.0.540 item 5 (switch 97): OFF, one test

        if (dp) {
            // M4-DESC-KEXT-PORT (switch on only): the descriptor path. `ib_va` is the client VA of this segment's first dword:
            // the translation is in place, so a record placed at out[k] is read by the shader at ibVa + 4 (from + k).
            ex.flags |= XLAT12_EXTRA_INLINE_DESC | XLAT12_EXTRA_TABLE_DESC | XLAT12_EXTRA_DESC_INV;
            // build 0.0.453 item 5 (Fix, inv-f84/REPORT.txt, CONFIRMED), `accel gfxneuter 49 | M << 8`, OFF
            // BY DEFAULT. See XLAT12_EXTRA_DESC_INV_APPLE_HEAD's own comment (xlat12_ib.h) for the evidence: every
            // one of F84's checked segments opens with an ACQUIRE_MEM whose GCR_CNTL is a strict superset of our
            // own invalidate. OFF (the default), this is one volatile load per segment and NOTHING else - the
            // translator re-checks dword 0 itself every time regardless (xlat12_ib_head_acquire_mem_covers), so a
            // segment that does NOT open this way is unaffected either way; ON, a translation whose OWN segment
            // dword 0 covers our invalidate skips it (8 fewer dwords spent), which is what closed F84 seg 1 (AI's
            // class-11 placement) as far as the invalidate itself could - the 32-byte alignment lead is SUSPECTED,
            // not adopted (no ISA/ISA-adjacent confirmation found in ref/), so seg 1 can still refuse NO_ROOM by
            // the alignment margin alone even with this switch ON.
            if (gDescInvAppleHeadOn) { ex.flags |= XLAT12_EXTRA_DESC_INV_APPLE_HEAD; gDescInvAppleHeadS.segsOn++; }
            // build 0.0.480 (P5, design Q5, UNGATED - a fix in the refusal direction, reached only with 49 ON): the
            // head's ACQUIRE_MEM is credited only when the head EXECUTES (n48_mib_head_executes: the real EVENT_WRITE
            // head, not Apple's NOP disguise, whose body holds that ACQUIRE_MEM and never runs it). A head that does not
            // execute has the flag taken back and keeps our own invalidate, exactly as with 49 OFF.
            if ((ex.flags & XLAT12_EXTRA_DESC_INV_APPLE_HEAD) && !n48_mib_head_executes(gXdIb, segs[k].head, n)) {
                ex.flags &= ~(uint32_t)XLAT12_EXTRA_DESC_INV_APPLE_HEAD;
                gDescInvAppleHeadS.headNotExec++;
            }
            // build 0.0.454 items 1-2, `accel gfxneuter 48 | M << 8`, OFF BY DEFAULT. OFF this is one volatile
            // load per segment and NOTHING else: the translator's output is 0.0.453's, byte for byte. ON, the table
            // step places its records 16-byte aligned (gfx12 scalar loads need only 4: Mesa ac_nir_lower_mem_access_
            // bit_sizes.c / aco_select_nir_intrinsics.cpp, cited on the flag) and a later table draw of the SAME
            // segment may keep an earlier shadow instead of re-placing (F84 segs 7 and 8); every appended T# goes
            // through the same provenance ask and the draw's exports carry Apple's values, as a fresh placement's.
            if (gTblReuseOn) { ex.flags |= XLAT12_EXTRA_TABLE_REUSE; gTblReuseS.segsOn++; }
            // build 0.0.448 item 1 (switch 44), build 0.0.449 item 1 (F1: the carry is now
            // caller-owned): OFF (the default and the boot value) this is one volatile load per segment and
            // NOTHING else - xlat12_ib.c's re-emission step is never reached and the translator's output is
            // byte-identical. ON, requires TABLE_DESC exactly as this `if (dp)` block already does, so setting
            // it (and handing over `&gPolicyUdCarry`) only here matches the library's own ERR_ARG guard - a flag
            // set without a carry, or a carry handed over without the flag, are both refused by xlat12_ib.c.
            if (gXdUdReemitOn) { ex.flags |= XLAT12_EXTRA_UD_REEMIT; ex.ud_carry = &gPolicyUdCarry; gXdUdReemitS.segsOn++; }
            // build 0.0.455 item 1, `accel gfxneuter 52 | M << 8`, OFF BY DEFAULT. build 0.0.456 item 2
            //: through 0.0.455 this `if` read `gVsKnownOn` ALONE, so 52 ON with 44 OFF set
            // XLAT12_EXTRA_VS_KNOWN without XLAT12_EXTRA_UD_REEMIT - a combination xlat12_ib.c's own guard (the
            // `ex->flags & XLAT12_EXTRA_VS_KNOWN) && !(ex->flags & XLAT12_EXTRA_UD_REEMIT)` check) refuses with
            // ERR_ARG for EVERY descriptor segment, fail-closed but not INERT. The comment already claimed the two
            // switches were tied; the CODE did not tie them. Fixed by gating on `gXdUdReemitOn` HERE, the same
            // volatile this file already reads for switch 44 above, so 52 ON with 44 OFF is now what the comment
            // always said it was: one volatile load per segment and NOTHING else - the translator's output is
            // 0.0.454's, byte for byte, and the library's ERR_ARG guard is never reached with a lone VS_KNOWN.
            if (gVsKnownOn && gXdUdReemitOn) { ex.flags |= XLAT12_EXTRA_VS_KNOWN; gVsKnownS.segsOn++; }
            // 0.0.426 (MIB-COMMIT B2): the segment's client VA must be ITS OWN IB's VA, not IB 0's - naming IB 1's bytes
            // with IB 0's base would point a descriptor record at the wrong client page. OFF (gXdBuild.mib 0) the else
            // branch is 0.0.425's expression, character for character.
            if (gXdBuild.mib) ex.ib_va = n48_mib_seg_va(gXdBuild.ib_va[segIb], from, gXdBuild.ib_off[segIb]);
            else ex.ib_va = ibVa + 4ull * from;
            ex.desc_ctx = &dctx;
            ex.desc_read = &gfxsrc_desc_read;
            ex.desc_tiled_ok = &gfxsrc_desc_tiled_ok;
            // build 0.0.488 (switch 60): the stripped DCC T#'s only proof (ledger / frame-local, never resprov), and the
            // flag itself - here, inside the descriptor path's own block, where TABLE_DESC is always set (xlat12 refuses the
            // flag without it). OFF, the callback is handed over and never read: the translator asks it only for a record it
            // stripped, and it strips nothing without the flag.
            ex.desc_dcc_ok = &gfxsrc_desc_dcc_ok;
            if (gDccStripOn) { ex.flags |= XLAT12_EXTRA_DCC_STRIP; gDccStripS.segsOn++; }
            // build 0.0.500 (switch 66, latched): the draw elide and its row classes, only beside the strip (the U/Y rows
            // require a stripped DCC record) and inside this block (xlat12 refuses the flag without TABLE_DESC). OFF (latched 0):
            // nothing is set and the translator's output is 0.0.499's, byte for byte.
            if (gXdBuild.deRows && gDccStripOn) { ex.flags |= XLAT12_EXTRA_DRAW_ELIDE; ex.draw_elide_rows = gXdBuild.deRows; gDrawElideS.segsOn++; }
            // build 0.0.486 (switch 59): the T#-aware ask, ONLY while switch 59 and switch 11 are on. Off, the member stays
            // null (ex is zeroed per segment) and the translator calls desc_tiled_ok exactly as before.
            if (gXdResProvLin && gXdResProv) ex.desc_tiled_okt = &gfxsrc_desc_tiled_okt;
            ex.tex_note = &gfxsrc_tex_note;   // build 0.0.512 Part B: the read-only T# observer (the translation is unchanged)
            ex.tex_note_ix = &gfxsrc_tex_note_ix;   // build 0.0.531 item 4b: the same observer with Apple's heap index (switch 87)
            // build 0.0.535 item 4: the draw's own CB0 and scissor for that observer, only while 87 is ON (read-only).
            // build 0.0.544 (switch 103): and while 103 is ON / SHADOW (its self-read exemption and its boxes read the same state).
            if (__atomic_load_n(&gP87.on, __ATOMIC_ACQUIRE) == N48_P87_ON || n48_st_active(st103_mode())) ex.tex_state = &gP87Ts;
            if (n48_st_active(st103_mode())) st103_wire(&ex);   // build 0.0.544 (switch 103): the gate's wrappers; OFF the originals
            // build 0.0.554: the stale-admit callback - only with 112 ON / SHADOW, its five preconditions ON
            // and 103 not ON. OFF (the default) ex.desc_stale_ok stays null (ex is zeroed per segment) and the translation is 0.0.553's.
            if (n48_ad_wire(ad112_mode(), ad112_preconds(), st103_mode() == N48_ST_M_ON ? 1u : 0u)) ex.desc_stale_ok = &ad112_stale_ok;
        }
        // D4' (D4-PRIME.md item I, the stack-frame budget): STATIC, NOT STACK. xlat12_draw_stats grew by its rs_*
        // fields (D4-PRIME item 3: XLAT12_RS_IN_MAX 16 + XLAT12_RS_PTR_MAX 64 entries, ~768 bytes), and this is a
        // per-segment local inside gfxsrc_policy - which gfxsrc_decide_frame's own stack-frame measurement showed
        // inlined into it (otool -tV, item I). Made static exactly as gfxsrc_commit_try's `c` and gfxsrc_cprov_eval's
        // `cc` already are ("static, not stack" - their own comments), under the SAME gXdLock try-lock guarantee
        // (single-threaded per policy pass) those rely on. Re-zeroed every segment, exactly as the stack local was.
        // build 0.0.480 (C2): a unit of two or more constituents gets XLAT12_EXTRA_UNIT and the caller-owned state:
        // each constituent head's input dword (relative to `from`), the frame pool (only with the descriptor path and a
        // candidate buffer to place into) and the per-constituent provenance feed (only while switch 45 feeds). A single
        // segment gets nothing: its translation is exactly 55 OFF's.
        // build 0.0.481: gfxsrc_unit_setup now empties the pool journal for EVERY segment of a switch-55
        // pass, before anything can return (n48_mib_unit_setup). `isUnit` 1 = a unit; 2 = a single switch 56 retried below.
        uint32_t isUnit = unitMap ? gfxsrc_unit_setup(&ex, k, from, dp, build) : 0u;
        if (gUnitDefer.on && unitMap && !gUnitDefer.pass) gfxsrc_defer_pre();   // build 0.0.506: the list/carry BEFORE the first attempt
        static xlat12_draw_stats ds;
        ds = xlat12_draw_stats {};
        uint32_t olen = 0;
        // The candidate is assembled IN PLACE at the segment's own offset. `in` and `out` are different buffers (gXdIb is
        // Apple's bytes as gathered, gXdNew the candidate), so the translator never reads what it has just written.
        uint32_t *out = build ? &gXdNew[from] : gXdOut;
        // 0.0.437: navi48_cg_seg_begin() is no longer called here, per segment - it runs ONCE
        // per pass, before this loop (see the comment there). gfxc_read_rs still notes every VRAM page this
        // segment's translate reads into the SAME recorder every earlier segment in this pass has been adding to.
        if (polTarget) clock_get_uptime(&polT0);
        gC88From = from; gC88N = to - from; gC88Seg = k;   // build 0.0.512 Part B: the observer's input (its CB0 scan)
        gfxsrc_cg_redo_pre(k);   // build 0.0.523 (switch 78): nk0, the segment's mark, and (78 ON) the list/carry snapshot
        n48_mib_defer_ask_clear(&gUnitDefer);   // build 0.0.511 (switch 70): this attempt's failed asks only
        uint32_t st = xlat12_ib_translate_draw_ex(xlat12_ib_m2tri_profile(), &ex, &gXdIb[from], to - from,
                                                        out, &olen, &ds);
        if (ds.stale_dcc) ad112_note_ds(&ds);   // build 0.0.554 (switch 112): DCC records the asks refused, never offered to the callback
        // build 0.0.481 (switch 56,  (D)) — A SINGLE SEGMENT REFUSED FOR ROOM IS RETRIED THROUGH THE UNIT PATH,
        // right here: before the copy guard, the fence, the frame-local feed and every counter below read `st`/`ds`, so
        // all of them see the retry's answer and never the first attempt's. Only a one-constituent segment of this pass's
        // switch-55 unit table (ENCODER, never HEADLESS), only after 0xF8/0xFC; see n48_mib_retry_wanted. OFF (56 OFF, or
        // 55 OFF - then 56 is INERT and says so in `retry481:`), this is one test of a local.
        if (retryOn && n48_mib_retry_wanted(unitsOn, retryOn, unitMap, gXdBuild.kind == N48_CM_KIND_ENCODER ? 1u : 0u,
                                            k < N48_XV_MAX_SEGS ? gUnitCCount[k] : 0u, st, ds.err_op)) {
            uint32_t rwhy = N48_MIB_RETRY_NOT;
            st = gfxsrc_unit_retry(&ex, k, from, to - from, out, &olen, &ds, st, dp, build, &rwhy);
            if (rwhy == N48_MIB_RETRY_OK || rwhy == N48_MIB_RETRY_REFUSED || rwhy == N48_MIB_RETRY_SENTINEL_LEFT) isUnit = 2u;
        }
        if (polTarget) { clock_get_uptime(&polT1); phXlat += n48_pol_ns(polT0, polT1); }   //(c): includes desc reads
        // build 0.0.506 (switch 70): a unit refused for ROOM is deferred HERE, before the copy guard, every counter, the
        // feeds, the fence and the read-set unions read `st`/`ds` - none of them ever sees this first attempt. Its bytes go back
        // to Apple's (a refusal's restore); pass 1 translates it once more. Never in pass 1 (n48_mib_defer_wanted).
        if (gUnitDefer.on && gfxsrc_defer_take(k, from, to, build, unitMap, isUnit, st, ds.err_op, ds.prov_va)) continue;
        // build 0.0.523 (switch 78) — THE COPY-GUARD REDO, HERE: after the deferral's `continue` and before the first
        // `st == 0` accumulation, so every counter, feed, fence and union below reads the redo's answer and never the first
        // attempt's. Only a translated segment (st 0); the peek is UNCOUNTED and admits nothing - the counted
        // navi48_cg_seg_check below is still the only admit. OFF (latched 0): one test of a static.
        if (!st && gCgRedoF.on) st = gfxsrc_cg_redo(&ex, k, from, to, out, &olen, &ds, isUnit, unitMap, dp, build);
        // build 0.0.451 item 6: accumulate this segment's own re-emission count (only when it actually
        // translated - a refused segment's `ds` is not this frame's SLOT_SHARED re-emission, whatever it holds).
        if (st == 0u) gXdUdReemitS.reemitN += ds.ud_reemit_n;
        // build 0.0.499: the scissor rule's per-boot counters, EVERY segment (a refusal is the point). `ds` is
        // the final attempt's (a switch 56 retry re-zeroes it and translates again).
        gScissorS.segs++;
        gScissorS.adjusted += ds.scissor_adjusted;
        gScissorS.refusedWrites += ds.scissor_refused;
        if (st == (uint32_t)XLAT12_ERR_SCISSOR) gScissorS.refusedSegs++;
        // build 0.0.454: switch 48's scoreboard, same rule (translated segments only).
        if (st == 0u) { gTblReuseS.reused += ds.table_reused; gTblReuseS.appended += ds.table_appended; }
        // build 0.0.455 item 1: switch 52's scoreboard, same rule (translated segments only).
        if (st == 0u) gVsKnownS.known += ds.vs_known_n;
        // build 0.0.488: switch 60's scoreboard - EVERY segment that carried the flag, refused or not (a refusal is the
        // point: an unproven stripped T# refuses the segment PROVENANCE, a DCC T# outside the shape refuses it 0x106).
        if (ex.flags & XLAT12_EXTRA_DCC_STRIP) {
            gDccStripS.stripped += ds.dcc_stripped; gDccStripS.unproven += ds.dcc_unproven; gDccStripS.refused += ds.dcc_refused;
        }
        // build 0.0.487 (switch 57): the frame's elision count, WHATEVER `st` says - a count taken from a refused segment
        // can only make the gate's COMPUTE-ELIDE-R1 ask MORE of this frame, never less. `ds` is the final attempt's (a switch
        // 56 retry re-zeroes it and translates again under the same flags).
        if (ex.flags & XLAT12_EXTRA_CS_ELIDE) {
            gXdBuild.csElided += ds.cs_elided;
            gCsElideS.seen += ds.cs_seen; gCsElideS.elided += ds.cs_elided;
            gCsElideS.refP2 += ds.cs_ref_p2; gCsElideS.refP3 += ds.cs_ref_p3;
            gCsElideS.refP4 += ds.cs_ref_p4; gCsElideS.refP5 += ds.cs_ref_p5;
        }
        // build 0.0.535 (switch 91): the fills' counters, and THE KEXT's CHECK of a translated segment that filled - the output
        // carries exactly the recorded fills and each fill's pages resolve to VRAM in THIS frame's VM - else the segment is refused
        // here (the restore below puts Apple's bytes back), before the copy guard, the frame-local feed and the fence read it.
        if (ex.flags & XLAT12_EXTRA_NCLEAR) nclear_seg(vm, k, &st, &ds, out, olen);
        // build 0.0.536 (switch 92): the RECT_2D counters and THE KEXT's CHECK of a translated segment's candidate, here - before
        // the copy guard, the frame-local feed and the fence read it (the restore below puts Apple's bytes back on a refusal).
        if (ex.flags & XLAT12_EXTRA_RECT2D) rect92_seg(&st, &ds, out, olen);
        if (ex.flags & XLAT12_EXTRA_RECT2D) rectfb_seg(k, from, &st, &ds, out, olen);   // build 0.0.547 (switch 105): after 92's backstop
        // build 0.0.537 (switch 93): the barrier counters and THE KEXT's PAIRING CHECK of a translated segment's candidate, here -
        // before the copy guard, the frame-local feed and the fence read it (the restore below puts Apple's bytes back on a refusal).
        if (ex.flags & XLAT12_EXTRA_PWS) pws93_seg(&st, &ds, out, olen);
        // build 0.0.500 (switch 66): the frame's elision count WHATEVER `st` says (a count from a refused segment can only
        // make DRAW-ELIDE-R1 ask more of this frame), the per-boot counters, the first 16 elisions by name, and THE KEXT'S OWN
        // BACKSTOP: a translated segment that carried the flag must hold exactly `draws - draw_elided` draw packets
        // (xlat12_ib_count_draws over the candidate it wrote), else it is refused here, before the copy guard, the frame-local
        // feed and the fence read it (the restore below puts Apple's bytes back; a unit's pool records are undone with it).
        if (ex.flags & XLAT12_EXTRA_DRAW_ELIDE) {
            gXdBuild.drawElided += ds.draw_elided;
            gDrawElideS.seen += ds.de_seen; gDrawElideS.elided += ds.draw_elided;
            gDrawElideS.notLast += ds.de_not_last; gDrawElideS.notRow += ds.de_not_row; gDrawElideS.noDcc += ds.de_no_dcc;
            gDrawElideS.writeset += ds.de_writeset; gDrawElideS.cap += ds.de_cap;
            if (ds.de_not_row && ds.de_nr_ndw) drawelide_census((uint32_t)ds.de_nr_ndw, ds.de_nr_fnv);
            de515_seg(k, ds.draw_elided, ds.de_at, ds.de_va8, ds.de_row);   // build 0.0.515 Part B (read-only)
            an110_seg(&ds, ex.draw_elide_rows);   // build 0.0.552 (switch 110): read-only counts
            for (uint32_t q = 0; q < ds.draw_elided && q < XLAT12_DRAW_ELIDE_MAX; q++) {
                if (gDrawElideS.lines >= 16u) break;
                gDrawElideS.lines++;
                HWLOG(N48_CM_DRAWELIDE_ONE_FMT, (unsigned long long)(gXdC.judged + 1u), k, ds.de_at[q], n48_cm_de_row_name(ds.de_row[q]),
                      (unsigned long long)ds.de_va8[q] << 8, (uint32_t)ds.de_mode[q], st ? "segment refused later" : "segment translated");
            }
            if (!st && n48_cm_de_backstop(xlat12_ib_count_draws(out, olen), ds.draws, ds.draw_elided)) {
                st = XLAT12_IB_ERR_VERIFY; ds.err_op = XLAT12_DE_BACKSTOP; ds.err_reg = 0u; gDrawElideS.backstop++;
            }
        }
        // 0.0.435 — THE READER-SIDE CHECK, RIGHT AFTER THE TRANSLATE CALL, in gfx_copyguard.h's
        // binding order. Only asked when the translate itself did not already refuse (a segment Apple's own stream
        // or xlat12 already refused needs no second reason); ALWAYS ON, reads no switch (gMmPrioOn included -'s
        // own words: "It never reads gMmPrioOn"). A refusal here is a kext-only status distinct from every xlat12
        // one (gfx_copyguard.h static_asserts it), its detail is the copy-guard reason, the existing restore below
        // (`if (st && build) memcpy(...)`) puts Apple's bytes back unchanged, and gXpAcc.over is set exactly as the
        // NOT_ENUM path below already does for an incomplete read-set.
        bool cgRefused = false; uint32_t cgDetail = 0u;
        if (!st) {
            const uint32_t cgReason = navi48_cg_seg_check();
            gfxsrc_cg_checked(k, ns, cgReason);   // build 0.0.523: the redo's outcome + the capped per-refusal line
            if (cgReason != N48_CG_OK) {
                st = N48_SEG_COPY_OVERLAP;
                cgDetail = cgReason;
                cgRefused = true;
                if (gXpOn) gXpAcc.over = 1u;   // mirrors the NOT_ENUM path below: written only while the switch is on
                // D4' (D4-PRIME.md item H, Q3): a guard-refused segment sets `over` here too, without merging -
                // this site runs BEFORE the rs_* capture below, so gXpInD4 is never built from a refused translate.
                if (gXpD4Frame.d4) { gXpAccD4.over = 1u; gfxsrc_d4_over_note(1u, cgReason, k); }   // 0.0.523: + attribution
            }
        }
        // 0.0.398: the retarget's own counters, accumulated for the verb's report line. NOTHING is
        // logged here - there is no new per-frame line - and with the switch off this is one volatile load.
        if (gXdFillColorOn) {
            gXdFillColorS.retargeted += ds.fill_color_retargeted;
            gXdFillColorS.refusals  += ds.fill_color_refused;
            if (ds.fill_color_retargeted) { gXdFillColorS.lastOld = ds.fill_color_old; gXdFillColorS.lastNew = ds.fill_color_new; }
        }
        // 0.0.409: the pair pre-resolve's own counters, accumulated for the verb's report line. NOTHING is
        // logged here - there is no new per-frame line - and with the switch off this is one volatile load.
        if (gXdPairPre) { gXdPairPreS.resolved += ds.pair_pre_resolved; gXdPairPreS.unresolved += ds.pair_pre_unresolved; }
        // R1 (an internal design note Q2, item C) — THE FRAME-WIDE R4 SUMS n48_md_judge's COUNT clause reads.
        // Summed UNCONDITIONALLY, the same D4-PRIME.md binding (independent of ds.in_abi): r4_waits/r4_memwrites are
        // never reset per draw or per segment inside xlat12_ib.c, so this is a straight per-segment accumulation,
        // never re-derived. One volatile add per segment when the switch is off; nothing else.
        if (gMdMode) { frameR4Waits += ds.r4_waits; frameR4Memwrites += ds.r4_memwrites; }
        // 0.0.406: record THIS segment's facts for the input-free-fill decision made AFTER the loop. The
        // identity is not final yet - gXdBuild.nseg is set once every segment is translated - so nothing is decided here.
        // The pointer VA is recorded ONLY when the retarget wrote the pair, which is the only way the kext can NAME
        // the page the fill reads (our arena). One volatile load per segment when switch 33 is off; nothing else.
        if (gFs.on) {
            gXdFillHasTable = (ds.in_tbl_va != 0ull) ? 1u : 0u;
            gXdFillNImg = ds.in_n;
            if (ds.fill_color_retargeted) gXdFillPtrVa = ds.fill_color_new;
        }
        // 0.0.402 (a item 1,b,) — LEARN THE LUT FROM THIS FRAME'S SLOT-4 RECORD, and mark the
        // frame as a plane candidate when its own translator input list samples the learned VA. BOTH run only while
        // switch 32 is on: OFF, this is one volatile load and not one dword. H2 GATES THE LEARN — it runs only on a frame
        // the COMMIT arm judges (`arm`), only when this frame's WindowServer binding is BOUND (`wsBound`), and only when
        // the frame's own translator input list is the two-surface plane shape ('s slot 1 tiled + slot 4 linear,
        // n48_lut_plane_shape). gfxsrc_lut_learn then takes the record ONCE per arm scope. NO line is logged here — the
        // only `lutfill:` line is the verb's. `ds.in_va[]` is the translator's own consumer list (xlat12_draw_stats), so
        // a frame that does not sample the LUT can never be marked; an absent record leaves gLutHave 0 and the gate refuses.
        // 0.0.435: `!cgRefused` - a segment THIS check refused must never learn the LUT from bytes the
        // restore below is about to discard. Every other case (gLutOn/ds.in_abi/arm/wsBound/...) is unchanged.
        if (ds.in_abi && !cgRefused) cy515_inputs(ds.in_va, ds.in_mode, ds.in_n, ds.in_over);   // build 0.0.515 (read-only)
        if (c80_mode() && ds.in_abi && !cgRefused) c80_inputs(ds.in_va, ds.in_mode, ds.in_n, ds.in_over);   // build 0.0.525 (switch 80)
        if (gLutOn && ds.in_abi && !cgRefused) {
            if (arm == N48_SD_ARM_COMMIT && wsBound && n48_lut_plane_shape(ds.in_mode, ds.in_n) &&
                !gLutHave && ds.in_img_va) {
                // build 0.0.553 (switch 111): OFF never asks (entry 4, as 0.0.552); ON learns only from the draw's own entry
                if (li111_mode() == N48_LI_OFF || li111_pick(vm, &ds)) {
                if (lr107_mode() == N48_LR_OFF) gfxsrc_lut_learn(vm, ds.in_img_va);   // 107 OFF: 0.0.549's one-shot, byte for byte
                else lr107_learn(vm, ds.in_img_va);   // build 0.0.550 (switch 107): ON retries on plane frames / SHADOW peeks
                }
                gLiSel.use = 0u;   // build 0.0.553: the selection lives for this one learn call only
            }
            if (gLutHave)
                for (uint32_t q = 0; q < ds.in_n; q++)
                    if (ds.in_va[q] == gLutLearnedVa) { gXdBuild.lutPlane = 1u; break; }
        }
        f->seg_status[k] = st;
        f->seg_detail[k] = cgRefused ? cgDetail : (st ? (ds.err_reg ? ds.err_reg : ds.err_op) : 0u);
        // 0.0.446: the FINAL status and the translator's OWN err_op (not seg_detail, which prefers
        // err_reg and so would hide the TDESC code of an inline-record refusal behind its slot's register).
        gMibSegSt[k] = st; gMibSegOp[k] = ds.err_op;
        // build 0.0.474 item 2 (contract (2), LOG-ONLY) — and the dword err_op was found at, for the new
        // per-frame mibseg-detail line below (gfx_mibseg.h's n48_mibseg_refused_list). Read-only, same lifetime.
        gMibSegDw[k] = ds.err_in_dword;
        gXdBuild.seg[k].status = st;
        gXdBuild.seg[k].out_len = st ? 0u : olen;
        // build 0.0.537 fix round item 1: this segment's conversions in the FINAL candidate (0 when refused or not flagged)
        if (k < N48_XV_MAX_SEGS) gPws93SegConv[k] = (!st && (ex.flags & XLAT12_EXTRA_PWS)) ? ds.pws_conv : 0u;
        // build 0.0.448 item 3 (switch 45, MIB-A1-PROVENANCE.md Q4 step 2) — FEED THE FRAME-LOCAL LIST, right
        // after THIS segment's own status/out_len are final, from THIS segment's own successful OUTPUT only
        // (`st == 0`), through the SAME n48_dl_from_output the real ledger's feed uses. No pgmap (this list never
        // uses the physical-page key); `dctxKey` is the SAME ctx gfxsrc_desc_tiled_ok's own ask already uses
        // (dctx.ctx, set from this exact parameter a few lines above). Segment k's OWN translate call, a few
        // lines above THIS one, already ran with whatever the frame-local list held from segments 0..k-1 only -
        // this segment's own output is added AFTER it asked, so it can never vouch for itself or for anything
        // still to come.
        if (dp && gXdFrameLocalOn && st == 0u) {
            gXdFrameLocalS.segsOn++;
            // build 0.0.480 (C2): a unit's earlier constituents were fed at each head (gfxsrc_unit_cons_feed); here
            // only its LAST constituent's slice is fed, so every constituent is fed exactly once, in order.
            const uint32_t flFrom = isUnit ? gUnitState.last_head_out : 0u;
            const uint32_t addedFl = n48_dl_from_output(&gXdFrameLocal, dctxKey, out + flFrom, olen - flFrom, nullptr);
            gXdFrameLocalS.vouched += addedFl;
        }
        // fix: the armed path never read ring_ptr_stages before. adds the TAIL pad beside it, because that is
        // the only pad an end-of-pipe packet could ever use and it is NOT `pad_dwords`: measured host-side over arm6's
        // own 641 OK segments, `tail_pad_dwords` is 0 on 618 of them INCLUDING the committed frame, while `pad_dwords`
        // is >= 64. This prints BOTH so the next armed run confirms or refutes that on the live stream. LOG ONLY -
        // nothing reads these fields, nothing is appended, and no dword of the candidate changes.
        if (polTarget) clock_get_uptime(&polT0);
        // C5 part 2 (an internal design note Q3, build 0.0.460) — CAPPED AT 96 UNDER A CONTINUOUS ARM ONLY.
        // Uncapped at HEAD (arm35 printed 203 of these in one boot, per the design's own measurement) and still
        // uncapped for a one-shot (`gXdShot.cont` 0): this line runs once per SEGMENT translated, not per commit,
        // so a one-shot's own small budget never approaches a cap worth adding. `!gXdShot.cont ||` is the OFF
        // identity — a boot that never throws switch 41 prints exactly as many of these as 0.0.451 did.
        if (!gXdShot.cont || gXdContLog.xdumpLines < kXdContXdumpCap) {
            if (gXdShot.cont) gXdContLog.xdumpLines++;
            HWLOG("xdump: seg %u ringptr819 %#x tailpad826 %u dw of pad-sum %u dw (an end-of-pipe packet could use only "
                  "the tail; 0 = there is NO room after the last draw and the segment ends in Apple's own packets)",
                  k, ds.ring_ptr_stages, ds.tail_pad_dwords, ds.pad_dwords);
        } else {
            gXdContLog.suppressed++;
        }
        if (polTarget) { clock_get_uptime(&polT1); phLog += n48_pol_ns(polT0, polT1); }   //(c): the per-segment line
        // 0.0.421 (MIB-COMMIT B10) — THE FINAL SEGMENT'S FENCE ANSWER, CENSUSED WITH SWITCH 16 OFF.
        // n48_f828_find is pure (gfx_fence828.h: it reads out[0..olen) and fills only its own record), so this asks the
        // question the fence switch asks without touching the answer, the candidate or any decision. `(k + 1u) == ns`
        // is the frame's LAST segment; the switch-16 site below is a separate, unchanged call on the armed path.
        if (build && !st && olen == (to - from) && (k + 1u) == ns) {
            n48_f828 mibfr {};
            const uint32_t fsC = isUnit ? gUnitState.last_head_out : 0u;   // build 0.0.480 (C3): the final constituent
            // build 0.0.508 (switch 71): ON, the last-candidate rule; OFF, 0.0.507's call exactly.
            const uint32_t whyC = gXdBuild.fence71 ? n48_f828_find_last(out + fsC, olen - fsC, &mibfr)
                                                   : n48_f828_find(out + fsC, olen - fsC, &mibfr);
            if (gXdBuild.fence71) fence71_tally(1u, whyC, mibfr.candidates);
            n48_mib0_note_f828(&gMib0, whyC);
        }
        // 0.0.413 (an internal design note,) — THE OWNED SLOT. 0.0.377 changed two dwords of Apple's buried
        // NOP+RELEASE_MEM so the packet wrote OUR value into APPLE'S per-submission slot. measured that slot
        // TRANSIENT (something zeroes it within a frame interval), so end-of-pipe was missed for every commit after the
        // first and the keystone deferral always ended by its 2 s timeout. This keeps the one-dword un-NOP but RE-POINTS
        // the packet's two ADDRESS words at a slot in the LAST 4 KiB of OUR relocation arena (root[511], never recycled)
        // and writes `epoch|ordinal` there. FOUR dwords change; nothing is appended; INT_SEL 0 so no EOP interrupt.
        //
        // FALSIFIERS:
        //   the slot reads epoch|ordinal afterwards -> OUR committed frame reached END OF PIPE. Attribution solved.
        //   the slot still reads what it read BEFORE the commit -> the frame did not retire, or the packet never ran.
        //   the slot reads a value from ANOTHER epoch/ordinal -> not a match: a value from an earlier boot can never
        //       prove this one (VRAM survives a warm reboot,; the page is also zeroed at ringmap build).
        // `!gXdF828Pending` holds this to ONE fence per frame: the flag is cleared by gfxsrc_commit_try on every frame
        // that reaches the gate, so it is 0 at this frame's first segment and 1 at every later one.
        //
        // 0.0.415 (Q4,) — THIS SITE WRITES ONLY THE CANDIDATE RECORD `gXdF828Cand`. It must never touch
        // `gXdF828.frame`, `gXdF828.committed` or `gXdF828.watch`: the 0.0.413 code cleared `committed` and overwrote the
        // committed frame's want/vramOff/ordinal/epoch/slot/pre HERE, which ended the watch of an earlier committed frame
        // still in flight (the legacy gXdF828 answer is `committed && ever`, and the poll is gated on `committed`). The committed
        // record is written only by the commit promotion, where the keystone proves the frame will run.
        // 0.0.415 (Q1): a frame with MORE THAN ONE segment is refused by name (MULTI-SEGMENT). The packet lives in ONE
        // segment and fires at that segment's end; with a later segment still to run that would be end of pipe early.
        // The translator's own segment count `ns` is in scope, so the site can know and does not guess.
        // 0.0.426 (MIB-COMMIT B3): the fence may be offered only where `n48_f828_offered` says so. OFF that is every segment
        // (0.0.425's rule, with `multiSeg` refusing a multi-segment frame later); ON it is the frame's FINAL segment only,
        // because the packet fires at the END of the segment it sits in and the final segment is the frame's end. An earlier
        // segment is not a place for the fence and is counted MULTI-SEGMENT, never offered.
        const uint32_t fenceOffered = n48_f828_offered(k, ns, gXdBuild.mib);
        if (polTarget) clock_get_uptime(&polT0);   //(c): the owned-slot fence's find/apply
        if (gXdFence828 && arm == N48_SD_ARM_COMMIT && !st && build && olen == (to - from) && !gXdF828Pending && fenceOffered) {
            n48_f828 fr {};
            gXdF828.asked++;
            // ON, the offered segment is the frame's final one by construction, so there is no later segment to fire before.
            const uint32_t multiSeg = gXdBuild.mib ? 0u : ((ns > 1u) ? 1u : 0u);
            // build 0.0.480 (C3): a unit's fence is searched and applied over its FINAL constituent only, [the last
            // head's output dword, olen) - exactly the question a separately translated final segment answered (a whole
            // unit can hold an earlier constituent's NOP9+RELEASE_MEM too, which would read AMBIGUOUS). `fs` 0 otherwise.
            const uint32_t fs = isUnit ? gUnitState.last_head_out : 0u;
            // build 0.0.508 (switch 71): ON, the last-candidate rule (the record then describes the LAST candidate, and
            // n48_f828_apply below re-proves and rewrites that one); OFF, 0.0.507's call exactly.
            const uint32_t why = gXdBuild.fence71 ? n48_f828_find_last(out + fs, olen - fs, &fr)
                                                  : n48_f828_find(out + fs, olen - fs, &fr);
            if (gXdBuild.fence71) fence71_tally(0u, why, fr.candidates);
            if (why < N48_F828_REASONS) gXdF828.byWhy[why]++;
            uint32_t wrote = 0u, pre = 0u, preOk = 0u, gate = N48_F828_OK;
            const uint64_t fencePageVa = gRingMap.vaBase + (uint64_t)N48_F828_FENCE_PAGE_OFF;
            const uint32_t ordinal = gXdF828.frame.ordinal + 1u;   /* the ordinal THIS commit would carry */
            const uint32_t want = n48_f828_value(gFenceEpoch, ordinal);
            const uint32_t candSlot = n48_f828_slot(ordinal);
            const uint64_t slotVa = n48_f828_slot_va(fencePageVa, ordinal);
            const uint64_t vramOff = gRingMap.base + (uint64_t)N48_F828_FENCE_PAGE_OFF +
                                     (uint64_t)candSlot * (uint64_t)N48_F828_SLOT_BYTES;
            if (why == N48_F828_OK) {
                // (1) THE OWNED-SLOT GATE, BEFORE the packet is touched: ring map built and vaBase nonzero (NO-RING);
                // root[511] armed for THIS frame's bound context (NO-ROOT, B4); epoch stampable (EPOCH); a single-segment
                // frame (MULTI-SEGMENT, Q1); the slot VA inside our page (SLOT-VA); a pre-read that SUCCEEDED
                // (PRE-UNREADABLE, Q3); and the slot must NOT already hold the exact target (SLOT-PRE) - the PRE read is
                // the positive control (memo). The address words are re-proven by apply() itself.
                // CONDUCTOR RULING (0.0.413, supersedes binding B4's second clause): the NO-ROOT clause is NOT asked here.
                // This gate runs at translate time, BEFORE the COMMIT gate, and root[511] is (re-)armed by the keystone
                // inside that gate, before the doorbell - so at this instant it is unarmed on the first commit and
                // WITHDRAWN after every deferral, and asking would refuse nearly every fence ('s trap again). The
                // guarantee is structural: a committed frame runs only after the keystone arms root[511] for its context
                // (a keystone refusal neuters the frame at source), and the frame's own ring bases already live at
                // gRingMap.vaBase under the same entry, so the fence adds no new dependency. gfxsrc_fence_root_armed is
                // kept but not asked; the pure gate's NO-ROOT reason stays host-tested for a caller that can ask it in time.
                const uint32_t rootArmed = 1u;
                (void)gfxsrc_fence_root_armed;
                const uint32_t regionMoved = (gReloc.vaBase && gReloc.vaBase != gRingMap.vaBase) ? 1u : 0u;
                if (gRingMap.built && gRingMap.vaBase)
                    preOk = navi48_vram_read_mm(vramOff, &pre, 1) ? 1u : 0u;
                gate = regionMoved ? N48_F828_REGION_MOVED
                     : n48_f828_owned_gate(gRingMap.built ? 1u : 0u, gRingMap.vaBase, rootArmed,
                                           gFenceEpoch, fencePageVa, slotVa, pre, preOk, want, multiSeg);
                if (gate == N48_F828_OK) {
                    const uint32_t aw = n48_f828_apply(out + fs, olen - fs, &fr, slotVa, fencePageVa, want);
                    if (aw == N48_F828_OK) {
                        wrote = 1u;
                        gXdF828.enabled++;
                        // THE ONLY WRITE THIS SITE MAKES (0.0.415, Q4): the candidate's own record, and NO other state.
                        n48_f828_owned_place(&gXdF828Cand, want, gFenceEpoch, ordinal, slotVa, vramOff, fr.va,
                                             pre, preOk, fr.old_data, gRingMap.vaBase, gRingMap.base);
                        gXdF828Pending = 1u; gXdF828GateOk = 0u;
                        // NB: `gXdF828.frame`, `gXdF828.committed` and `gXdF828.watch` are NOT touched here. The watch
                        // reset and the committed record belong to the commit promotion (the keystone's proof).
                    } else {
                        gate = aw; gXdF828.applyRefused++;
                    }
                }
                if (gate != N48_F828_OK && gate < N48_F828_REASONS) gXdF828.byWhy[gate]++;
            }
            if (gXdF828.lines < kXdF828Lines) {
                gXdF828.lines++;
                HWLOG("fence828: seg %u %s - %s at dword %u of %u, Apple VA %#llx, owned slot %u/%u VA %#llx "
                      "(vram+%#llx), epoch %#x ordinal %u, ours %#x; slot read %s%#x BEFORE. Four dwords, nothing "
                      "appended, INT_SEL 0.",
                      k, wrote ? "FENCE ENABLED" : "not enabled",
                      n48_f828_reason_name(wrote ? N48_F828_OK : (gate != N48_F828_OK ? gate : why)),
                      fr.nop_at, olen, (unsigned long long)fr.va,
                      candSlot, N48_F828_SLOTS, (unsigned long long)slotVa, (unsigned long long)vramOff,
                      gFenceEpoch, ordinal, want, preOk ? "" : "NOT READABLE,", pre);
            }
        } else if (gXdFence828 && arm == N48_SD_ARM_COMMIT && !st && !fenceOffered) {
            // 0.0.426 (B3): a multi-IB frame's NON-final segment. The fence belongs in the final segment of the last IB, so
            // this one is refused by name (MULTI-SEGMENT) rather than offered - the same reason Q1 gave a multi-segment
            // frame. It is not "not armed": the arm IS COMMIT and the frame IS on the commit path.
            gXdF828.byWhy[N48_F828_MULTI_SEGMENT]++;
            gXdF828.notArmed++;
        } else if (gXdFence828 && !st) {
            // The switch is on but this segment is not on the armed commit path. Counted always, logged a handful of
            // times: the switch is thrown BEFORE `gfxneuter 4 | 1 << 8`, so every frame judged in between lands here
            // and would otherwise spend the whole line budget before the armed frame arrives.
            gXdF828.notArmed++;
            if (gXdF828.notArmedLines < 4ull) {
                gXdF828.notArmedLines++;
                HWLOG("fence828: seg %u NOT OFFERED - %s (arm %u, 2 = COMMIT). Nothing of Apple's stream is changed "
                      "on a frame that is not the one-shot's.", k,
                      arm == N48_SD_ARM_COMMIT ? "no candidate buffer, or the translation did not fill the segment"
                                               : "NOT ARMED AT COMMIT", arm);
            }
        }
        if (polTarget) { clock_get_uptime(&polT1); phFence += n48_pol_ns(polT0, polT1); }   //(c): end of the fence block
        // 0.0.438 (FINDING 4 INTERIM REFUSAL) — this segment's own draw count, unconditionally (not
        // gated on gXpOn/in_abi: the input-free fill builder below needs it whether or not the table-path consumer
        // ran). D4-PRIME's Finding 4: a segment's translate exports only its LAST draw's inputs, so a segment with
        // MORE THAN ONE DRAW cannot be vouched for on those inputs alone - see the `over` line just below and the
        // input-free builder's own gate, further down.
        gXdBuild.segDraws = ds.draws;
        // 0.0.390 ( part 5 (i)) — CAPTURE THE CONSUMER'S INPUT LIST. The translator writes it on every
        // table-path draw, refused or not; this copies it out while `ds` is in hand, because the gate never sees `ds`.
        // OFF (the default) this is one volatile load per segment and nothing else. The `in_abi` test is what makes a
        // frame that never ran the table step leave the list EMPTY rather than stale - and an empty list is
        // `enumerated 0`, which refuses.
        if (gXpOn && ds.in_abi) {
            gXpInFrame = gXdC.judged + 1u;
            // 0.0.393: THE THREE LOOPS LIVE IN gfx_cp_build.h NOW - ONE copy, called from here
            // and by the host suite, so the list the kext builds and the list the rule's test evaluates cannot drift.
            if (polTarget) clock_get_uptime(&polT0);
            n48_cp_build_consumer(&gXpIn, &ds);
            // 0.0.421 (MIB-COMMIT H4): AND MERGE THIS SEGMENT INTO THE FRAME'S UNION. Through 0.0.420 the
            // gate read the LAST segment's list alone, so an input an EARLY segment binds was invisible to R1-R4. The
            // merge is pure (gfx_cp_build.h), keeps single-segment frames field-for-field identical, and can only add
            // inputs, never remove one. `gXpAcc` was zeroed at the top of this frame.
            n48_cp_merge_consumer(&gXpAcc, &gXpIn);
            if (polTarget) { clock_get_uptime(&polT1); phCons += n48_pol_ns(polT0, polT1); }   //(c): the read-set union
            // 0.0.391 ( conditions 2 and 4) / CORRECTED 0.0.393: `over` keeps ONLY the "the list did
            // not fit / the program's ABI is unknown" causes, for both stages; a declared slot the stream never wrote is
            // carried separately as `ptr_inherit` and refuses under its own name. called that inheritance a second
            // null-run clause, but it was measured on the FILL (fixture_arm16_ws.h frame 1), and decoded the real
            // PLANE frame: it writes PS user-data slots 0 through 13 itself, so ptr_inherit is 0 on the real path and this
            // clause does NOT fire there.
        } else if (gXpOn) {
            // 0.0.421 (MIB-COMMIT H4): A SEGMENT WHOSE READS WERE NOT ENUMERATED BY THE TABLE PATH. `ds.in_abi` 0
            // means the table step never ran (no kDTableAbi program bound, or none at all), so whatever this
            // segment reads through THAT path is not in any list gXpAcc holds - the table-ABI union is INCOMPLETE.
            // D4-PRIME-FIXES.md item 1 (D4-1): this branch is UNCHANGED (the table branch still updates gXpAcc
            // exactly as before this item); the D4' union below is now built INDEPENDENTLY of it.
            gXpAcc.over = 1u;
        }
        // D4-PRIME-FIXES.md item 1 (D4-1),  — MIXED FRAMES, ONE UNION BUILT PER DRAW: NO LONGER an
        // `else if` sibling of the table-ABI branch above. Every segment gD4On covers merges into gXpAccD4, WITH OR
        // WITHOUT `in_abi` - xlat12_ib.c's own item-1 fix now carries a table-bound draw's export into `ds.rs_*`
        // too (d_readset_from_table), so a segment that ALSO ran the table step contributes to BOTH unions, not
        // just one. A copy-guard-refused segment sets `over` on the D4' union, exactly as the fallback branch above
        // already sets it on the table-ABI one for a segment that branch does not reach.
        // 0.0.444 (an internal review note (B) item K(ii), D1 hole) — A SEGMENT THE TRANSLATOR ITSELF REFUSED
        // (`st != 0`) MUST ALSO SET `over`, NOT MERGE. Through 0.0.443 this condition was `!cgRefused` alone:
        // `cgRefused` is set ONLY inside the `if (!st) { ... }` block above (the copy-guard reader-side check runs
        // only when the TRANSLATE itself did not already refuse), so a translator refusal left `cgRefused` false
        // and this branch took the MERGE path - feeding `ds` (xlat12_draw_stats) into the D4' union as if it were
        // this segment's valid evidence, when `ds` holds only whatever partial state the translator had written
        // before refusing (XLAT12_ERR_*, not a copy-guard reason). A segment nothing translated is a segment the
        // union has NO evidence for, exactly the same "unenumerated draw is UNKNOWN" principle this file's own
        // comments state for the table-ABI branch above - so it must set `over`, not be read as if it were proof.
        if (gXpD4Frame.d4) {
            if (!cgRefused && !st) {
                gXpInFrameD4 = gXdC.judged + 1u;
                if (polTarget) clock_get_uptime(&polT0);
                // D4-PRIME item 4: the arena-range decline is by VA, before any walk - gRingMap.vaBase/.bytes handed in
                // as plain data, so this never needs or walks root[511] (never live before the first commit).
                // D8 (D4-PRIME-FIXES.md item 8,  (B)) — THE ARENA WINDOW. 0.0.440 passed `gRingMap.bytes` -
                // the ring map's OWN allocated size, which can be smaller than the 256 MiB VA window R1-MEMDST.md's own
                // OWN-REGION rung reserves ([vm.startVa + 511*2^28, +256 MiB)) - so a pointer landing INSIDE that
                // reserved window but PAST `bytes` was never declined (a fail-open gap this fixes). `1ull << 28` is the
                // SAME 256 MiB constant AppleHardwareHook.cpp's own R1 site uses for `ownRegionBase`'s own length;
                // `gRingMap.vaBase` gates it exactly as before (0 arenaLen, this check inert, when there is no ring map yet).
                n48_cp_build_consumer_d4(&gXpInD4, &ds, gRingMap.vaBase, gRingMap.vaBase ? (1ull << 28) : 0ull);
                if (ds.rs_declined) gXpD4.declRow++;
                if (ds.rs_over) gXpD4.declOverflow++;
                // D7/D4-PRIME-FIXES.md item 3(c): the real decline CAUSE, printed on `d4:`.
                if (ds.rs_decl_why & XLAT12_RS_WHY_DISPATCH) gXpD4.declDispatch++;
                if (ds.rs_decl_why & XLAT12_RS_WHY_CONVERTED) gXpD4.declConverted++;
                // build 0.0.494: the LATCHED switch 61 (0 = the pre-0.0.494 merge, byte for byte).
                gXpD4FoldN += n48_cp_merge_dedup_img(&gXpAccD4, &gXpInD4, gXpD4Frame.fold);
                if (polTarget) { clock_get_uptime(&polT1); phCons += n48_pol_ns(polT0, polT1); }   //(c): the read-set union
            } else {
                // D4-PRIME-FIXES.md item 1 (D4-1) — A COPY-GUARD-REFUSED SEGMENT SETS `over` ON BOTH UNIONS. The
                // table-ABI union's own `else if (gXpOn)` branch above is UNCONDITIONAL on cgRefused (unchanged by
                // this item); this is the D4' union's own equivalent.
                // 0.0.444 (item K(ii)) — AND SO DOES A TRANSLATOR REFUSAL (`st != 0`), now that the condition above
                // tests `!st` too: this `else` is reached by EITHER cause, never merges, and the segment is simply
                // not evidence for this frame's D4' union.
                gXpAccD4.over = 1u;
                if (!cgRefused) gfxsrc_d4_over_note(st >= (uint32_t)N48_SEG_COPY_OVERLAP ? 3u : 2u, 0u, k);   // 0.0.523: attribution
            }
        }
        if (dp) {                                          // M4-DESC-KEXT-PORT: counters only
            if (ds.table_draws) gXdDp.segsTable++;
            gXdDp.tableDraws += ds.table_draws; gXdDp.inv += ds.table_inv;
            if (st == XLAT12_IB_ERR_DESC) {
                gXdDp.refusedDesc++;
                if (ds.err_op == XLAT12_TDESC_PROVENANCE) {
                    gXdDp.provenance++;
                    //: NAME THE SURFACE. hp7 counted 69 PROVENANCE refusals and logged no address, so whether F3's own
                    // texture at 0x400006000 was one of them could only be SUSPECTED. The VA and the translated gfx12 SW_MODE
                    // come out of the translator (xlat12_draw_stats.prov_va / prov_mode, written only on this refusal); the
                    // program is the fragment stage in force at that draw (ds.ps_pgm_lo/hi), and its shader-cache key is a
                    // READ-ONLY peek at the identity memo (it never identifies anything or moves a counter).
                    if (gXdDp.provLines < kXdProvLines) {
                        gXdDp.provLines++;
                        // SPI_SHADER_PGM_LO/HI_PS hold the VA >> 8 (xlat12_ib.c d_pair_va: hi[7:0] << 40 | lo << 8).
                        const uint64_t psVa = ((uint64_t)(ds.ps_pgm_hi & 0xFFu) << 40) | ((uint64_t)ds.ps_pgm_lo << 8);
                        uint32_t kc = 0;
                        const uint64_t pk = n48_sd_memo_peek_key(&gXdMemo, navi48_shadercache_epoch(), psVa, &kc);
                        HWLOG(N48_RP_PROV_FMT, N48_RP_PROV_ARGS(ds.prov_va, ds.prov_mode, ds.prov_path, psVa, pk,
                                                                gXdRes.lastId, dctxKey, gXdC.judged + 1u, k));
                    }
                    // 0.0.381: THE DETECTOR. Inert unless the running budget has actually granted this
                    // boot; see kXdRbDetLines' block above for why it is a log line and never a gate.
                    if (gRbLatch.granted) xd_rb_detect(vm, ds.prov_va, gXdC.judged + 1u, k);
                }
            }
        }
        if (st && build) memcpy(&gXdNew[from], &gXdIb[from], (size_t)(to - from) * 4u);   // a refused segment leaves no half-rewrite
        // build 0.0.480 (C2): a refused unit also takes back every record it placed in an EARLIER unit's NOP run
        // (the pool journal) - the restore above only covers its own bytes. A translated one offers its own free runs
        // to every later unit of this frame. Both only while switch 55 is ON (OFF: one test of a local).
        if (unitsOn) gfxsrc_unit_after(k, segIb, isUnit, st, ds.err_op, out, olen, &ex, build, dp);
        if (gUnitDefer.on) gfxsrc_defer_done(k, from, to, st, ds.err_op);   // build 0.0.506/0.0.511/0.0.512: the FINAL status (kills, retry adds; pass 1 counts)
    }
    }   // build 0.0.506: the two passes (gUnitDefer.pass)
    // build 0.0.505 (switch 69, CROSS-IB C4): the leads' final statuses, only when this pass formed one (OFF: one test).
    if (gXdBuild.leadMask) gfxsrc_xib_leads(f->nib < N48_XV_MAX_IBS ? f->nib : N48_XV_MAX_IBS, ns);
    // 0.0.446 — THE `mibseg:` NOTE, once per nib >= 2 pass, after every segment's status is final.
    // Read-only: n48_mibseg_note_frame writes gMibSeg's counters and nothing else. A nib >= 2 frame the segment stage
    // gave no segment (ns 0) is counted apart.
    if (f->nib >= 2u) {
        const uint32_t nsClamped = ns < N48_XV_MAX_SEGS ? ns : N48_XV_MAX_SEGS;
        n48_mibseg_note_frame(&gMibSeg, gXdC.judged + 1u, f->nib, nsClamped, gMibSegSt, gMibSegOp, gMibSegIb);
        // build 0.0.474 item 2 (10B-COVERAGE.md Q4 item 4 contract (2), LOG-ONLY) — ONE line for EVERY judged
        // nib>=2 frame (cap kXdMibsegDetailLines/boot - a SEPARATE counter from gMibSeg's own aggregate above, so
        // this cap never changes what that aggregate counts), not only the boot's last REFUSED one
        // (mibseg_report_lines' `mibseg-last:`). Pure read of the SAME per-segment arrays n48_mibseg_note_frame
        // was just handed (gfx_mibseg.h's n48_mibseg_frame_str / n48_mibseg_refused_list, host-tested
        // tests/gfx_mib_test.cpp) - no new state, no new decision.
        gXdMibsegDetailFrames++;
        // build 0.0.521 Part C: a content-producer frame is logged under its own cap first (n48_c88_detail_take counts it)
        if (n48_c88_detail_take(&gXdMibsegDetailLines, kXdMibsegDetailLines, &gXdMibsegDetailSLines,
                                gfxsrc_c88_producer_take(N48_C88_TGT_K_DETAIL, N48_C88_TGT_DETAIL))) {
            n48_mibseg_frame_str(gMibSegSt, gMibSegOp, gMibSegIb, nsClamped, gMibSegDetailStr, (uint32_t)sizeof(gMibSegDetailStr));
            uint32_t refTotal = 0u;
            const uint32_t refShown = n48_mibseg_refused_list(gMibSegSt, gMibSegOp, gMibSegDw, nsClamped,
                                                               gMibSegDetailIdx, gMibSegDetailOp, gMibSegDetailDw,
                                                               N48_MIBSEG_DETAIL_CAP, &refTotal);
            for (uint32_t z = refShown; z < N48_MIBSEG_DETAIL_CAP; z++)
                { gMibSegDetailIdx[z] = 0u; gMibSegDetailOp[z] = 0u; gMibSegDetailDw[z] = 0u; }   // zero-pad, never stale
            // build 0.0.481: " units" after nseg when this pass's table held switch-55 units.
            HWLOG(N48_MIBSEG_DETAIL_FMT, (unsigned long long)(gXdC.judged + 1u), f->nib, nsClamped, n48_mib_units_mark(unitMap),
                  gMibSegDetailStr,
                  refShown, refTotal,
                  gMibSegDetailIdx[0], gMibSegDetailOp[0], gMibSegDetailDw[0], gMibSegDetailIdx[1], gMibSegDetailOp[1], gMibSegDetailDw[1],
                  gMibSegDetailIdx[2], gMibSegDetailOp[2], gMibSegDetailDw[2], gMibSegDetailIdx[3], gMibSegDetailOp[3], gMibSegDetailDw[3],
                  gMibSegDetailIdx[4], gMibSegDetailOp[4], gMibSegDetailDw[4], gMibSegDetailIdx[5], gMibSegDetailOp[5], gMibSegDetailDw[5],
                  gMibSegDetailIdx[6], gMibSegDetailOp[6], gMibSegDetailDw[6], gMibSegDetailIdx[7], gMibSegDetailOp[7], gMibSegDetailDw[7]);
        }
    }
    // 0.0.406 — THE INPUT-FREE FILL CONSUMER, decided ONCE, after every segment is translated so this
    // frame's own identity and segment count are final. Fail-closed by construction: the builder refuses unless the frame
    // is ONE segment, its in-force PS is the ColorFill, it saw no descriptor table, it read no image, the retarget
    // named its PS_2/3 pointer (our arena), AND root[511] is already written. A frame that fails any of those leaves
    // gXpInFrame alone and stays on 0.0.389's path. `gXpOn` keeps the consumer machinery ("28") the only feeder of
    // gXp.last*; the build itself needs switch 33, because `gXdBuild.fill` is set only then. OFF, this whole block is two
    // volatile loads and no branch taken.
    // 0.0.407 — THE SIXTH CONDITION, AND WHY IT IS NOT's MISTAKE. root[511] is written by the
    // KEYSTONE, INSIDE the first commit and AFTER translation; the fill's arena page cannot RESOLVE until then. So on f1
    // the input-free consumer is NOT built (the builder gets `root_written` 0), f1 falls to 0.0.389's rung - whose
    // `source_neuters` is 0 before it - and COMMITS as arm22 did; the keystone then writes root[511], and the twin fill
    // is built and found R3-clean. That is the difference from: there the root clause refused at the VERB and at
    // POLICY time regardless of commit; here the root reading only decides whether the R3 page can resolve, and the frame
    // that cannot resolve yet is exactly the frame whose commit writes the root. The gate above (`gfxsrc_fillcolor_gate`)
    // still keeps only the arena/ring clauses; this is a property of the consumer's page, not of the retarget.
    if (gXpOn && gFs.on && gXdBuild.fill) {
        n48_cp_consumer fi {};
        // 0.0.438 (FINDING 4 INTERIM REFUSAL): the frame's one segment's own draw count - see
        // n48_cp_build_input_free's own comment for why a multi-draw segment must never take this path.
        // build 0.0.481: the same one-segment rule, the same count - the segment stage's (nsegPre).
        if (n48_cp_build_input_free(&fi, gXdBuild.nsegPre, gXdBuild.fill, gXdFillHasTable, gXdFillNImg, gXdFillPtrVa,
                                    gfxsrc_fillcolor_root_written(boundCtx), gXdBuild.segDraws)) {
            // 0.0.421 (MIB-COMMIT H4): THE GATE NOW READS THE ACCUMULATOR, so the input-free consumer lands in it. This
            // builder requires nseg == 1, so it can only replace a one-segment frame's union with the one consumer the
            // rule for that shape is defined over; gXpIn is kept in step for a reader of the segment record.
            gXpIn = fi;
            gXpAcc = fi;
            gXpInFrame = gXdC.judged + 1u;
        }
    }
    // R1 (an internal design note Q2, item C) — THE MEMORY-DESTINATION RUNG, over the FINAL CANDIDATE, after the
    // segment loop (every per-segment fence apply has already run) and after the last navi48_cg_seg_check above.
    // OFF (gMdMode 0, the default and boot value) this whole block is one volatile load and nothing else runs -
    // byte-identical to 0.0.439. Nothing here ever walks root[511]: OWN-REGION is a VA-only bound.
    if (gMdMode && build && gXdBuild.ok) {
        if (polTarget) clock_get_uptime(&polT0);
        gMemDst.asks++;
        static n48_md_scan_result mdRes;
        const uint64_t ownRegionBase = vm.startVa + (511ull << 28);
        const uint64_t fenceVa = gXdF828Pending ? gXdF828Cand.slot_va : 0ull;
        const uint32_t fenceWant = gXdF828Pending ? gXdF828Cand.want : 0u;
        // R4 — EACH IB's OWN [va, va + 4*len) range (n48_md_build_ib_ranges, above gfxsrc_policy),
        // not IB 0's VA stretched over the whole concatenated length (0.0.440's bug).
        static n48_md_ib_range mdIbs[N48_XV_MAX_IBS];
        const uint32_t mdNIbs = n48_md_build_ib_ranges(gXdBuild.mib, f->nib, ibVa, n, mdIbs);
        // R2 — THE INTER-DRAW REGION BOUNDARIES ORIGIN matches within: each segment's own start
        // offset, in the SAME `out`/`in` coordinate space xlat12_ib_translate_draw_ex already writes into (segs[k]
        // is this pass's own segmentation, still in scope - the fence apply and every per-segment translate above
        // have already run, so this is the FINAL segmentation for the candidate being scanned).
        static uint32_t mdSegStart[N48_XV_MAX_SEGS];
        uint32_t mdNSeg = 0u;
        for (uint32_t si = 0; si < ns && si < N48_XV_MAX_SEGS; si++) mdSegStart[mdNSeg++] = segs[si].start;
        n48_md_scan(gXdNew, n, gXdIb, n, ownRegionBase, 0x10000000ull, mdIbs, mdNIbs, mdSegStart, mdNSeg,
                    fenceVa, fenceWant, &mdRes);
        // R9 — PER-CLASS CLASSIFICATION for the `memdst42c:` line: producer (the HEADLESS
        // 1456-dword shape R1-MEMDST.md Q1's producers all share), composite (a multi-IB frame, nib >= 2), single-IB
        // (every OTHER single-IB GPUPass/ENCODER-shaped frame), other (anything else this rung is ever asked to judge).
        uint32_t mdClass = N48_MD_CLASS_OTHER;
        if (gXdBuild.kind == N48_CM_KIND_HEADLESS && n == 1456u) mdClass = N48_MD_CLASS_PRODUCER;
        else if (gXdBuild.mib && f->nib >= 2u) mdClass = N48_MD_CLASS_COMPOSITE;
        else if (!gXdBuild.mib && gXdBuild.kind == N48_CM_KIND_ENCODER) mdClass = N48_MD_CLASS_SINGLE_IB;
        // R5 — NO PAGE WALK FOR A ROW A PURE CLAUSE HAS ALREADY REFUSED. `gfxc_page` is the ONE
        // thing n48_md_scan cannot do itself (item D: extended to also return the leaf, read ONLY to compute
        // `writable` - n48_md_judge never consults it unless kMdNotWritableConfirmed is 1, and it is 0 in this
        // build). A row already refused by ORIGIN/OWN-REGION/OWN-IB - or exempted outright by R1's fence identity -
        // needs no resolve: the verdict on it is already final, and root[511] (an OWN-REGION row's own destination)
        // is still never walked. R1 also exempts the fence row from this walk directly.
        for (uint32_t qi = 0; qi < mdRes.n; qi++) {
            if (mdRes.d[qi].fenceExempt) { gMemDst.fencesExempted++; continue; }
            if (!mdRes.d[qi].originOk || mdRes.d[qi].ownRegion || mdRes.d[qi].ownIb) continue;
            uint64_t page = 0ull, leaf = 0ull; bool sys = false;
            gMemDst.pagesWalked++;
            if (gfxc_page(vm, mdRes.d[qi].va & ~0xfffull, page, sys, &leaf)) {
                mdRes.d[qi].resolved = 1u;
                mdRes.d[qi].writable = ((leaf >> 6) & 1ull) ? 1u : 0u;
                // R6 — THE REAL NOT-WRITABLE COUNTER (the comment named it; through 0.0.440 it did
                // not exist). Still counted-only: kMdNotWritableConfirmed is 0, so n48_md_judge never refuses on it.
                if (!mdRes.d[qi].writable) gMemDst.notWritable++;
            }
        }
        uint64_t mdDetail = 0ull;
        // build 0.0.492: WAS ANY SEGMENT REFUSED? This pass's own final per-segment answers (f->seg_status[k],
        // set after the translate, the unit retry and the copy guard; gXdBuild.seg[k].out_len / start / end), for every segment
        // of the candidate. A refused segment carries Apple's restored bytes, which the scan counts in full while the
        // translator's r4 sums stopped at the refusal: such a frame is judged N48_MD_SEG_REFUSED FIRST (n48_md_judge_frame),
        // md_ok stays 0 (fail-closed) and it is not a shadow-bad frame (n48_md_shadow_bad).
        uint32_t mdAnySegRefused = 0u, mdFirstRefused = 0u;
        for (uint32_t si = 0; si < ns && si < N48_XV_MAX_SEGS; si++)
            if (n48_md_seg_refused(f->seg_status[si], gXdBuild.seg[si].out_len, gXdBuild.seg[si].end - gXdBuild.seg[si].start)) {
                if (!mdAnySegRefused) mdFirstRefused = si;
                mdAnySegRefused = 1u;
            }
        const uint32_t mdClause = n48_md_judge_frame(&mdRes, mdAnySegRefused, mdFirstRefused, frameR4Waits, frameR4Memwrites,
                                                     kMdNotWritableConfirmed, &mdDetail);
        gXdBuild.md_clause = mdClause; gXdBuild.md_detail = mdDetail;
        gXdBuild.md_ok = (mdClause == N48_MD_OK) ? 1u : 0u;
        gMemDst.judged++; gMemDst.lastClause = mdClause; gMemDst.lastDetail = mdDetail;
        if (mdClause < N48_MD_REASONS) gMemDst.clause[mdClause]++;
        if (gMdMode == N48_MD_MODE_SHADOW && n48_md_shadow_bad(mdClause)) gMemDst.shadowBad++;
        // R9: the per-class tally, read only by the `memdst42c:` line.
        gMemDstClass[mdClass].scanned++;
        gMemDstClass[mdClass].packets += mdRes.n;
        gMemDstClass[mdClass].waits += mdRes.nWaits;
        gMemDstClass[mdClass].writes += mdRes.nWrites;
        if (mdClause == N48_MD_OK) gMemDstClass[mdClass].clean++; else gMemDstClass[mdClass].refuse++;
        if (polTarget) { clock_get_uptime(&polT1); gMemDst.evalUs += n48_pol_ns(polT0, polT1) / 1000ull; }
    }
    gXdRes.vm = nullptr;
    gXdRes.descPortOn = 0u;                               // M4-DESC-KEXT-PORT: no resolve outside a policy pass sees the switch
    //: THE DESCRIPTOR RUNG. desc_status = 0x10000 | class << 12 | identity index of the first program, in any segment of
    // this frame, that reads a client descriptor (gXdDescRung's comment says why this is on and why it is refuse-only).
    if (gXdDescRung) f->desc_status = gXdRes.frameDesc;
    // The coverage rule itself lives in gfx_commit.h and is exercised by tests/gfx_commit_test.cpp; here we only record
    // whether a candidate exists at all. `ok` still says nothing about whether it may be committed.
    // R0: `ok` itself is now SET earlier (right after `nseg`, above the R1 block) - this site only
    // reads the value already finalised for this pass, to keep the built/buildRefused tally where it always was.
    if (gXdBuild.ok) gXdCm.built++; else gXdCm.buildRefused++;
    // 0.0.430 — FOLD THIS PASS'S PHASES IN, and stop timing the descriptor reader. Read-only: the
    // seven numbers describe work already done and feed one report line.
    // 0.0.434: `polTarget` picked gMibPol (nib == 1) or gMibPol2 (nib >= 2) at entry; a nib == 0 frame
    // (`polTarget` null) adds nothing and clears nothing, exactly as every multi-IB pass did through 0.0.433.
    if (polTarget) {
        gPolDescTarget = nullptr;
        polTarget->setup_ns += phSetup; polTarget->xlat_ns += phXlat; polTarget->cons_ns += phCons;
        polTarget->fence_ns += phFence; polTarget->log_ns += phLog;   polTarget->runs++;
        if (pf_on()) gPfXlatNs = phXlat;   // build 0.0.540 (switch 96, T4): this frame's translate time, split at its gate answer
    }
}

// ---------------------------------------------------------------------------
// 0.0.353 — X9: THE DEPENDENCY BETWEEN FRAMES.
// ---------------------------------------------------------------------------
// The rule and the reason it is a COUNT rather than a set live in gfx_dep.h, and the safety property is host-tested by
// tests/gfx_dep_test.cpp. What lives HERE is only the sampling: the witness of which surfaces a refused frame named, and the
// world record assembled from counters this file has always kept. Neither writes anything and neither touches the hardware.
static n48_dep_witness gXdDep {};
static uint64_t gXdDepTrunc { 0 };   // colour targets a refused frame named that the per-frame array could not carry

// 0.0.390 ( part 5 (iii)) — THE ARM-SCOPED WITNESS AND THE PER-NEUTERED-FRAME RING, both fed at the SAME site
// the lifetime witness is fed (the `action != N48_SD_ACT_TRANSLATE` block in gfxsrc_decide_frame) and both inert unless
// `gfxneuter 28` is on. THE LIFETIME WITNESS ABOVE IS NOT TOUCHED: it keeps every row and every count it would have had,
// so nothing this adds can erase an instrument reading, and a run can print both side by side.
// WHY A SECOND ONE AT ALL: arm13's 16-row lifetime witness OVERFLOWED 99 TIMES and arm18's 28, and `witness_over` is a
// REFUSING rung one below the one the rule replaces ('s "third refusing rung nobody had listed"). What is stale
// is what was dropped SINCE THE ARM; a surface refused before the arm has been rewritten by Apple many times over.
static n48_dep_witness gXdDepArm {};
static uint64_t gXdDepArmTrunc { 0 };
// build 0.0.541 item 6 (; gfx_wo99.h, gfx_dep.h n48_dep_wo_relaxable) — SWITCH 99, THE WITNESS-OVERFLOW
// RELAXATION. `gWo99Mode` holds the switch's M (OFF at boot; written ONLY by `gfxneuter 99`); the gather hands it to the fill as
// the world's wo_mode, and ONLY ON lets n48_dep_check skip the witness-overflow rung (n48_dep_wo_relaxable). Everything else here
// is an instrument under gXdLock (the gate, the note site, the CONTINUOUS START / STOP): it decides nothing.
static volatile uint32_t gWo99Mode { N48_WO_M_OFF };
static n48_wo_st gWoS {}, gWoArmSnap {};
static uint32_t gWoArmSnapValid { 0u }, gWoArmLines { 0u };
static n48_wo_win gWoWin {};
static n48_wo_first gWoFirst {};
static uint32_t gWoFirstSeq { 0u };   // the arm-scope seq gWoFirst belongs to (0 = none)
// The gate's two answers over the world it judged (the decision is n48_dep_check's, already taken), the per-frame line (the
// first N48_WO_PER_ARM_LINES per arm), and the per-second line while armed (99 not OFF, or perf540 ON).
static __attribute__((noinline)) void wo99_gate(const n48_dep_world &w, uint32_t reason)
{
    uint64_t d = 0ull;
    const uint32_t today = n48_dep_check_m(&w, &d, 0u), relaxed = n48_dep_check_m(&w, &d, 1u);
    const uint32_t ev = n48_wo_gate(&gWoS, &w, today, relaxed);
    if (ev != N48_WO_E_NONE && gWoArmLines < N48_WO_PER_ARM_LINES) {
        gWoArmLines++;
        gWoS.lines++;
        HWLOG(N48_WO_FRAME_FMT, N48_WO_FRAME_ARGS(gXdC.judged + 1u, ev, &w, gXdDepArm.over, gXdDepArmTrunc, relaxed));
    }
    if (__atomic_load_n(&gWo99Mode, __ATOMIC_RELAXED) == N48_WO_M_OFF && !__atomic_load_n(&gN48Pf540On, __ATOMIC_RELAXED)) return;
    static n48_wo_secline L;
    if (n48_wo_sec_tick(&gWoWin, hw_cm_armed(), latch_now_us(), reason, &L)) {
        static char hist[N48_WO_HIST_MAX];
        n48_wo_hist(L.cnt, hist);
        HWLOG(N48_WO_SEC_FMT, N48_WO_SEC_ARGS(L, &gXdDepArm, gXdDepArmTrunc, hist));
    }
}
// The note that FIRST overflows the arm-scoped witness in this scope (the note site, gXpOn only): recorded and logged once.
static __attribute__((noinline)) void wo99_first(uint64_t frame, uint64_t va, uint64_t page, uint32_t resolved, uint32_t verdict,
                                                 int32_t pid)
{
    gWoFirstSeq = gXdDepArm.arm_seq;
    gWoFirst.valid = 1u; gWoFirst.frame = frame; gWoFirst.va = va; gWoFirst.page = page; gWoFirst.resolved = resolved;
    gWoFirst.used = gXdDepArm.used; gWoFirst.cap = n48_dep_rows_cap(&gXdDepArm); gWoFirst.verdict = verdict; gWoFirst.pid = pid;
    gWoFirst.over_at = gXdDepArm.over;
    HWLOG(N48_WO_FIRST_FMT, N48_WO_FIRST_ARGS(&gWoFirst, gXdDepArm.over));
}
// build 0.0.550 ( PLAN steps 1-2): after the gate answered (gfxsrc_decide_frame). LOG-ONLY, every mode: (a) a
// committed frame into wo99's per-second window, P-shaped or composite, so a composite freeze shows while P copies commit; (b) switch
// 107's fail-closed refusal count (the gate's own last reason); (c) the BLACK-RISK instrument - a GPUPass plane frame COMMITTED
// while no LUT is learned - counted always and printed capped per arm scope. Decides nothing.
// build 0.0.551 (MUST-FIX 1): count one slot-blind GPUPass commit, and print the first N48_LR_GP_LINES of each kind per scope.
static __attribute__((noinline)) void lr107_gp_note(uint32_t gpc, uint64_t fr)
{
    lr107_scope(gLutScope);
    if (gpc == N48_LR_GP_NOLUT) {
        gLr.gpNoLut++;
        if (gLr.gpNoLines >= N48_LR_GP_LINES) return;
        gLr.gpNoLines++;
        HWLOG(N48_LR_GPNO_FMT, (unsigned long long)fr, gLutReady ? 1u : 0u, (unsigned long long)gLrF.cb0,
              gLrF.cb0Frame != fr ? "(not stamped this frame) - not tested against" : lr107_plane_now() ? "IS IN" : "is NOT in",
              lr107_set_build(nullptr), gLutOn ? "ON" : "OFF", n48_lr_mode_name(lr107_mode()), (unsigned long long)gLr.gpNoLut);
    } else {
        gLr.gpOtherLut++;
        if (gLr.gpOtherLines >= N48_LR_GP_LINES) return;
        gLr.gpOtherLines++;
        HWLOG(N48_LR_GPOTHER_FMT, (unsigned long long)fr, (unsigned long long)gLutLearnedVa, gLutReady ? 1u : 0u,
              (unsigned long long)gLrF.cb0, gLutOn ? "ON" : "OFF", n48_lr_mode_name(lr107_mode()), (unsigned long long)gLr.gpOtherLut);
    }
}
static __attribute__((noinline)) void n550_frame_end(uint32_t commitOk, uint32_t pShape)
{
    const uint64_t fr = gXdC.judged + 1u;
    if (commitOk) n48_wo_sec_commit(&gWoWin, pShape);
    if (!commitOk && gLr.fcFrame == fr && gXdCm.lastReason == N48_CM_LUT_NOT_READY) gLr.fcRefused++;
    // build 0.0.551 (the 0.0.550 review's MUST-FIX 1): THE SLOT-BLIND COUNTS, every mode. A committed frame with a GPUPass
    // draw (gLrF.gpFrame == THIS frame), WHATEVER the plane-slot set says: no LUT at all, or a LUT none of its inputs sampled.
    const uint32_t gpc = n48_lr_gp_class(commitOk, gLrF.gpFrame == fr ? 1u : 0u, gLutHave ? 1u : 0u, gXdBuild.lutPlane ? 1u : 0u);
    if (gpc != N48_LR_GP_NONE) lr107_gp_note(gpc, fr);
    if (!commitOk || gLutHave) return;
    if (!n48_lr_black_risk(commitOk, lr107_plane_now(), gLutHave)) return;
    gLr.black++;
    lr107_scope(gLutScope);
    if (gLr.blackLines >= N48_LR_BLACK_LINES) return;
    gLr.blackLines++;
    HWLOG(N48_LR_BLACK_FMT, (unsigned long long)fr, gLutReady ? 1u : 0u, (unsigned long long)gLrF.cb0, gLutOn ? "ON" : "OFF",
          n48_lr_mode_name(lr107_mode()), (unsigned long long)gLr.black);
}
// The CONTINUOUS START: this arm's snapshot, its per-frame line budget, a fresh per-second window.
static __attribute__((noinline)) void wo99_arm_start()
{
    gWoArmSnap = gWoS;
    gWoArmSnapValid = 1u;
    gWoArmLines = 0u;
    gWoWin.open = 0u;
}
// The CONTINUOUS STOP: the arm-scoped witness as it stands (before the next scope re-bases it) - always - and, 99 not OFF, this
// arm's counters.
static __attribute__((noinline)) void wo99_arm_stop()
{
    n48_wo_first f = gWoFirst;
    if (gWoFirstSeq != gXdDepArm.arm_seq || !gWoFirstSeq) f.valid = 0u;
    HWLOG(N48_WO_STOP_FMT, N48_WO_STOP_ARGS(&gXdDepArm, gXdDepArmTrunc, &f));
    const uint32_t m = __atomic_load_n(&gWo99Mode, __ATOMIC_RELAXED);
    if (m != N48_WO_M_OFF) {
        n48_wo_st d = gWoS;
        if (gWoArmSnapValid) {
            d.gates -= gWoArmSnap.gates; d.over_gates -= gWoArmSnap.over_gates; d.relaxable -= gWoArmSnap.relaxable;
            d.skipped -= gWoArmSnap.skipped; d.skipped_ok -= gWoArmSnap.skipped_ok; d.would_pass -= gWoArmSnap.would_pass;
            d.lines -= gWoArmSnap.lines;
        }
        HWLOG(N48_WO_FMT, N48_WO_ARGS(m, gWoArmSnapValid ? " - CONTINUOUS STOP: this arm's deltas" : " - CONTINUOUS STOP: totals", &d));
    }
    gWoArmSnapValid = 0u;
    gWoWin.open = 0u;
}
static n48_cp_ring gXpRing {};
// 0.0.395 (R5-REDESIGN.md v2 "R5′", "Capacity — (a)", "DISPATCH") — THE NEW RULE'S OWN SWITCH, RING AND HAZARD SET.
// `gR5On` is `accel gfxneuter 30 | M << 8` (M 1 ON, M 2 OFF, `30` alone reads) and is what makes n48_dep_check read the
// BLIND bucket instead of the old R5 count. The ring and hazard set are fed from the SAME note site, from the SAME frame,
// and only while `gXpOn` (28) is on; 30 OFF leaves every existing report line and the decision byte identical to 0.0.394.
static volatile uint32_t gR5On { 0u };
static n48_r5_ring gR5Ring {};
// build 0.0.547 items 1-2 ( fix (1); gfx_r5win104.h) — SWITCH 104, THE R5′ BLIND WINDOW. `gR5wMode` / `gR5wK` are the
// switch's M and K (OFF and 32 at boot; written ONLY by `gfxneuter 104`, mid-arm guarded). The gather hands n48_r5w_blind(...) to the
// fill as the world's r5_blind: OFF / SHADOW the ring's count exactly as 0.0.546, ON the count only within K judged frames of the last
// BLIND note. It reads gR5Ring's `blind` and `last_blind` and nothing else (no ledger, keystone, flight ring or fault latch).
static volatile uint32_t gR5wMode { N48_R5W_M_OFF };
static volatile uint32_t gR5wK { N48_R5W_K_DEFAULT };
static n48_r5w_st gR5wS {};
static n48_dep_world gR5wAlt {};   // the other rule's world (r5w_gate): a static, never on the gate's stack
// The gate's OTHER answer (the decision is n48_dep_check's, already taken over `w`): ON the latch's, SHADOW the window's. Counted only.
static __attribute__((noinline)) void r5w_gate(const n48_dep_world &w, uint32_t reason)
{
    const uint32_t m = __atomic_load_n(&gR5wMode, __ATOMIC_RELAXED);
    if (m == N48_R5W_M_OFF || w.consumer_enumerated != 1u || w.r5_mode != 1u) return;
    const uint64_t cur = gXdC.judged + 1u, latched = n48_r5_unknown(&gR5Ring);
    if (!latched) return;
    const uint64_t win = n48_r5w_blind(&gR5Ring, N48_R5W_M_ON, gR5wK, cur);
    uint64_t d = 0ull;
    const uint32_t other = n48_r5w_check_alt(&w, m == N48_R5W_M_ON ? latched : win, &gR5wAlt, &d);
    (void)n48_r5w_gate(&gR5wS, m, latched, win, reason, other, cur);
}
// THE FIRST-BLIND LINE (every mode, <= N48_R5W_FIRST_MAX per R5′ scope): the held-back frame just noted, when its record is BLIND.
static __attribute__((noinline)) void r5w_first_blind(const n48_r5_frame *x, const n48_xv_frame *f, uint32_t declared, int32_t pid,
                                                      const char *pname, uint32_t shapeOk, uint32_t shortRead)
{
    if (n48_r5_bucket(x) != N48_R5_BLIND || gR5Ring.first_lines >= N48_R5W_FIRST_MAX) return;
    gR5Ring.first_lines++;
    gR5wS.first_lines++;
    static n48_r5w_first o;
    o = n48_r5w_first {};
    // build 0.0.548 item D: `f` null = a record switch 77's drain noted (gfxsrc_rn_drain): no frame of its own, so the IB
    // triples print 0 and `nib` is the record's IB count (`declared`); the caller names it by pid -1 and "rn77-drain".
    o.frame = gXdC.judged + 1u; o.pid = pid; o.pname = pname; o.declared = declared; o.nib = f ? f->nib : declared;
    o.reader_ok = f ? f->reader_ok : 0u;
    o.shape_ok = shapeOk; o.short_read = shortRead;
    for (uint32_t k = 0; f && k < 4u && k < f->nib && k < N48_XV_MAX_IBS; k++) { o.len[k] = f->ib[k].len; o.got[k] = f->ib[k].got; o.walk[k] = f->ib[k].walk; }
    n48_r5w_first_fill(&o, x);
    HWLOG(N48_R5W_FIRST_FMT, N48_R5W_FIRST_ARGS(gR5Ring.first_lines, &o, gR5Ring.blind));
}
// The verb's report and the CONTINUOUS STOP's: the switch, the ring and the counters, then BLIND by clause.
static __attribute__((noinline)) void r5w_report(const char *how)
{
    HWLOG(N48_R5W_FMT, N48_R5W_ARGS(__atomic_load_n(&gR5wMode, __ATOMIC_RELAXED), gR5wK, how, &gR5Ring, &gR5wS));
    HWLOG(N48_R5W_CLAUSE_FMT, N48_R5W_CLAUSE_ARGS(&gR5Ring));
    HWLOG(N48_R5W_SPLIT_FMT, N48_R5W_SPLIT_ARGS(&gR5Ring));   // build 0.0.548 item A: latched (never cleared) vs windowed
}
static void r5w_arm_stop() { r5w_report(" - CONTINUOUS STOP (counters since the verb)"); }
// build 0.0.524 item 4(d) (switch 79's probe, declared above it): the hazard set asked READ-ONLY - n48_t0_hz_probe takes it
// const and asks n48_hz_probe / n48_hz_count, never n48_hz_hit, so `queries` / `hits` do not move.
static void t0src_hz(uint64_t page, uint32_t *filt, uint64_t *hits, uint32_t *exact, uint64_t *namer, uint64_t *va) {
    *filt = n48_t0_hz_probe(&gR5Ring.hz, page, hits, exact, namer, va);
}
// =============================================================================================================================
// build 0.0.550 ( PLAN step 2; gfx_r3hit.h) - THE R3 HAZARD-HIT INSTRUMENT. LOG-ONLY, EVERY MODE, NO SWITCH. The
// namer identity table beside gR5Ring.hz's exact rows (filled after every n48_r5_note_counted), and the per-frame hit lines for a
// frame whose R3 clause answered R3-neutered-write-destination. n48_hz_probe and n48_hz_count only: the set's own queries/hits
// counters and every decision are untouched. Under gXdLock like the note site and gfxsrc_cprov_eval.
// =============================================================================================================================
static n48_r3_id gR3Id[N48_HZ_ROWS];
static n48_r3h_cap gR3Cap {};
static struct { uint32_t used, seq; } gR3Pre {};
static __attribute__((noinline)) void r3_id_pre(void) { gR3Pre.used = gR5Ring.hz.used; gR3Pre.seq = gR5Ring.hz.arm_seq; }
static __attribute__((noinline)) void r3_id_post(int32_t pid, uint64_t key, uint64_t cb0, uint32_t len0, uint32_t nib, uint32_t verdict)
{
    n48_r3_id id {};
    id.frame = gXdC.judged + 1u; id.key = key; id.cb0 = cb0; id.pid = pid; id.len0 = len0; id.nib = nib; id.verdict = verdict;
    n48_r3_id_note(gR3Id, gR3Pre.used, gR3Pre.seq, gR5Ring.hz.used, gR5Ring.hz.arm_seq, &id);
}
static __attribute__((noinline)) void r3_hit_note(const uint64_t *ptr, const uint64_t *pg, uint32_t n)
{
    if (!ptr || !pg) return;
    const uint64_t fr = gXdC.judged + 1u;
    for (uint32_t i = 0u; i < n; i++) {
        if (!pg[i] || !n48_hz_probe(&gR5Ring.hz, pg[i])) continue;
        uint32_t exact = 0u;
        const uint64_t hits = n48_hz_count(&gR5Ring.hz, pg[i], &exact);
        const uint32_t row = n48_r3_row_of(&gR5Ring.hz, pg[i]);
        gR3Cap.hits++;
        if (exact) gR3Cap.exact++; else gR3Cap.filter_only++;
        if (!n48_r3h_take(&gR3Cap, gR5Ring.hz.arm_seq, fr)) continue;
        const n48_hz_row *r = row < N48_HZ_ROWS ? &gR5Ring.hz.row[row] : nullptr;
        const n48_r3_id *id = (row < N48_HZ_ROWS && gR3Id[row].valid) ? &gR3Id[row] : nullptr;
        HWLOG(N48_R3H_FMT, (unsigned long long)fr, i, n, (unsigned long long)ptr[i], (unsigned long long)pg[i],
              exact ? "EXACT row" : "FILTER-ONLY (both filter bits set, no exact row)", (unsigned long long)hits,
              (unsigned long long)(r ? r->va : 0ull), (unsigned long long)(r ? r->namer : 0ull),
              id ? "identity" : "no identity", id ? id->pid : -1, (unsigned long long)(id ? id->key : 0ull),
              (unsigned long long)(id ? id->cb0 : 0ull), id ? id->len0 : 0u, id ? id->nib : 0u, id ? id->verdict : 0u,
              (unsigned long long)gR3Cap.hits, (unsigned long long)gR3Cap.exact, (unsigned long long)gR3Cap.filter_only,
              (unsigned long long)gR3Cap.suppressed);
    }
}
// build 0.0.523 (an internal design note rev 2 items 2-6, gfx_rnforgive.h) — SWITCH 77, THE RING-NEUTER
// FORGIVENESS. `77 | M << 8`: M 1 ON (= 333), M 2 OFF (= 589, the default and the boot value), bare `77` reads. OFF nothing is
// saved, queued, noted or granted, and gfx_dep.h's fill is 0.0.522's. ON: a COMMITTED frame's R5′ record is saved at decide
// (gfxsrc_rn_save); a flight switch 75 PROVED NOPed and retired is queued at the retire site (hook_gfxCommitIB, no grant there);
// the next judged frame's drain (gfxsrc_rn_drain, under gXdLock, right after gXpScopeSeq is assigned) notes it into R5′ and
// grants only a READABLE record; the fill subtracts only with the consumer path (28) and R5′ (30) live. INERT without 75, 28
// or 30, and says so. All state is file-scope static (the store is ~4.9 KiB), under gXdLock except the queue's one writer.
static volatile uint32_t gRnOn { 0u };
static n48_rn_q gRnQ {};
static n48_rn_store gRnStore {};
static n48_rn_stats gRn {};
static uint32_t gRnGrantLines = 0u;   // the per-grant line: the first 16 per boot
// The LAST enumerated consumer's resolved inputs, kept only so arm21 line 4 can print, per input, the page and VA the
// rule asked about and the EXACT table's count for it. Written in gfxsrc_cprov_eval; read by r5_report_line. Nothing
// reads it for a decision.
static struct {
    uint32_t n;
    uint64_t page[N48_CP_IN_MAX], va[N48_CP_IN_MAX];
    uint32_t proven[N48_CP_IN_MAX];
} gR5Tail {};
static struct {
    uint64_t asks;                        /* gate evaluations of the rule */
    uint64_t enumerated;                  /* ... over a POSITIVELY enumerated consumer */
    uint64_t clause[N48_CP_REASONS];      /* every verdict, by its own clause */
    uint64_t noted;                       /* neutered frames offered to the ring */
    uint64_t lines;                       /* per-frame log lines spent */
    uint64_t lastUnproven, lastStale, lastUnknown, lastR5;
    uint32_t lastClause, lastEnum, lastScopeSeq;
    uint32_t lastRowsFree;   /* build 0.0.541 item 6: THIS frame's evaluator read no witness row (hz / fill_hz / d4) */
} gXp {};
// The arm scope's own sequence. It moves when the ledger's arm level or epoch moves, which is the same pair n48_dl_sync
// scopes the producer ledger by - so the witness, the ring and the ledger are scoped to ONE arm, never to two.
static uint32_t gXpScopeSeq { 0 };

// 0.0.381 — THE DETECTOR, declared above gfxsrc_policy and defined here beside the witness it reads.
// The committing frame is asking for a surface whose producer we have no record of. Resolve it through THE SAME vm the
// frame is being judged under, and ask whether that physical page is one a DROPPED frame's colour target resolved to.
// A hit is the hazard the running budget bought, CONFIRMED, by two instruments that both already existed. It reads; it
// writes nothing, moves no counter any rule consults, and refuses nothing.
static void xd_rb_detect(const GfxcVm &vm, uint64_t provVa, uint64_t frame, uint32_t seg)
{
    if (!provVa) return;
    gXdRbDet.asked++;
    uint64_t page = 0ull;
    bool isSys = false;
    if (!gfxc_page(vm, provVa & ~0xfffull, page, isSys)) { gXdRbDet.noPage++; return; }
    for (uint32_t i = 0; i < gXdDep.used && i < N48_DEP_ROWS; i++) {
        const n48_dep_row &r = gXdDep.row[i];
        if (!r.resolved || r.page != page) continue;      // an unresolved witness row has no page and can match nothing
        gXdRbDet.hits++;
        if (gXdRbDet.lines >= kXdRbDetLines) return;
        gXdRbDet.lines++;
        HWLOG("exitc853: *** HAZARD CONFIRMED *** judged frame %llu segment %u is READING surface VA %#llx, which "
              "resolves to physical page %#llx (%s) - and the X9 witness holds that SAME page as the colour target of "
              "%llu DROPPED frame(s), first named by pid %d at VA %#llx with verdict %u. The running budget forgave "
              "those drops (latch amount %llu), so this frame is sampling bytes nobody wrote. Detector: asked %llu, "
              "no page %llu, hits %llu.",
              (unsigned long long)frame, seg, (unsigned long long)provVa, (unsigned long long)page,
              isSys ? "host memory" : "VRAM", (unsigned long long)r.hits, r.pid, (unsigned long long)r.va, r.verdict,
              (unsigned long long)gRbLatch.amount, (unsigned long long)gXdRbDet.asked,
              (unsigned long long)gXdRbDet.noPage, (unsigned long long)gXdRbDet.hits);
        return;                                            // one line per ask: the first matching row is the finding
    }
}

// The world as the live counters have it, sampled fresh on every frame that reaches the commit path.
// 0.0.358 — X9 v2. Until 0.0.357 this function WAS the mapping from counters to the world, written by hand, and
// every blind spot of / notes/M4-X9-COMPLETE.md was a counter it did not copy. It now only GATHERS raw counters and install
// states (gfxsrc_dep_gather, below gPub) and hands them to gfx_dep.h's n48_dep_fill, which is pure and host-tested with a
// planted defect per class. `inflight` is 1 inside hook_gfxCommitIB (the call being judged has been counted and not yet
// attributed) and the verb's own count otherwise; `mono` is the caller's monotonicity memory.
static n48_dep_mono gXdMono {};   // the gate's, under gXdLock
static n48_dep_mono gXdMonoVerb {};   // the verb's (a print; never gates)
static void gfxsrc_dep_gather(n48_dep_src &s, uint32_t inflight, bool mayWait);
static void gfxsrc_dep_world(n48_dep_world &w, uint32_t inflight, n48_dep_mono *mono, n48_dep_src &s) {
    gfxsrc_dep_gather(s, inflight, false);
    n48_dep_fill(&s, mono, &w);
}

// 0.0.352 — X1: how many 4 KiB pages [va, va + 4n) crosses, and how many of them resolve through the submitter's
// page table AS HOST MEMORY. Read-only; the walk itself writes nothing. An unresolvable page counts towards `pages` and NOT
// towards `sys`, so the gate's `sys_pages == pages` refuses it - the asymmetry `target_vram` has, inverted on purpose.
static void gfxsrc_ib_pages(const GfxcVm &vm, uint64_t va, uint32_t n, uint32_t &pages, uint32_t &sys) {
    pages = 0; sys = 0;
    if (!n) return;
    const uint64_t first = va & ~0xfffull, last = (va + (uint64_t)n * 4u - 1u) & ~0xfffull;
    for (uint64_t p = first; p <= last; p += 0x1000ull) {
        pages++;
        uint64_t base = 0; bool isSys = false;
        if (gfxc_page(vm, p, base, isSys) && isSys) sys++;
    }
}

// ---------------------------------------------------------------------------
// 0.0.352 — X1: THE COMMIT EXECUTION PATH.
// ---------------------------------------------------------------------------
// The whole of it: rewrite the client's IB IN PLACE with the candidate the policy pass assembled, read it back through the same
// page table, compare it dword for dword, and let n48_cm_gate - and nothing else in this file - turn that into `commit_ok`.
//
// WHAT "INSTALLS THE REWRITTEN IB" MEANS HERE, because it is not obvious and it is the reason the TRANSLATE branch of
// hook_gfxCommitIB was wrong before this. Apple's commitIndirectCommandBuffer writes ONE INDIRECT_BUFFER packet per entry,
// naming the entry's own VA. It does not copy the IB. So the way to make the CP execute OUR stream is to make the bytes AT THAT
// VA ours, and then let Apple's original run untouched - which is exactly what the old TRANSLATE branch did, except that the
// bytes there were still Apple's. It passed the UNREWRITTEN IB, and that is why arming COMMIT was refused. With the rewrite
// verified first, `return orig(self, info)` becomes correct; without it, that same line is the `live2` engine hang.
//
// THE ORDER IS DELIBERATE AND IS ITSELF A SAFETY PROPERTY: the write happens only AFTER the ladder has already answered
// TRANSLATE. A frame we are going to neuter is never mutated - the rewrite is irreversible (Apple's original bytes at that VA
// are gone), so it must not be spent on a frame that will not run.
//
// UNARMED REHEARSAL. The LIVE branch below runs only when the one-shot is ARMED (0.0.371); it was unreachable up to
// and including 0.0.370, when `accel gfxneuter 4` was a refusal.
// At `gXdCommitMode == 1` the SAME code runs with the write replaced by nothing: the pages are walked for
// host-memory writability, the IB is read back, and the read-back is compared against the bytes we gathered. Nothing of
// Apple's changes. What it measures is the page walk, the read path and the comparator, on the live compositor's own IBs.
//
// Returns `commit_ok` for n48_sd_action. It is 1 only when n48_cm_gate returned N48_CM_OK, and the gate's first rung is
// `arm == COMMIT`, so it is 0 on every frame of an unarmed boot and on every frame but one of an armed one.

//  "Job 2" — READ-ONLY. established: `gHardware + kHardwareChannelsOff` is a 32-slot channel-pointer
// array (kMaxChannels), the channel id lives at `chan + kChannelIdOff`, and `chan + 0x80` (submitted) / `chan + 0x84`
// (completed) are ALREADY read volatile at :14062-14063 (and again at :8128-8129 / :8469-8470) - this reuses that exact
// access, no new path. also established that "chan 51" (the id `gfx-capture` prints) comes solely from Apple's
// submit-info block (`fh.chanId = n48_rd32(info, 0x1c)`, :16454) and links to NOTHING in this array; in arm6's whole log
// this array only ever reported ids 0..24. So this walk answers two things on the next armed run: (1) does a slot with
// id 51 exist here at all, and (2) does any slot's +0x80/+0x84 pair change across our one live write. No write, no
// register change, no packet change, nothing appended to any IB.
static void gfxsrc_chan32_dump(const char *when) {
    char *hw = reinterpret_cast<char *>(gHardware);
    if (!hw) { HWLOG("chan32-%s: gHardware is null - REFUSING", when); return; }
    void **channels = reinterpret_cast<void **>(hw + kHardwareChannelsOff);
    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (!chan || reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        char *c = reinterpret_cast<char *>(chan);
        const uint32_t cid  = *reinterpret_cast<uint32_t *>(c + kChannelIdOff);
        const uint32_t sub  = *reinterpret_cast<volatile uint32_t *>(c + 0x80);
        const uint32_t comp = *reinterpret_cast<volatile uint32_t *>(c + 0x84);
        HWLOG("chan32-%s: slot %u id %u +0x80 %#x +0x84 %#x", when, id, cid, sub, comp);
    }
}
// Latches the dump to fire at most ONCE per armed boot (one before/after pair), bracketing the FIRST live write this
// arm cycle reaches — not per-segment (gfxsrc_policy's ringptr819 line runs once per segment, 85 times in arm6's log)
// and not per-frame (the live branch below can in principle run again on a refused frame before the one-shot spends
// or cancels). With this latch the worst case for an armed run is exactly 2 dump points x up to 32 slots = 64 lines.
static bool gXdChanDump32Done = false;
// 0.0.379 — WHAT X9 ANSWERED FOR THE COMMIT GATE ON THIS FRAME, and nothing else. item 5 found that every
// `DEPENDENCY-STALE (detail 0)` the offline replay has printed to date was its own stub refusing at N48_DEP_NOT_OBSERVED before
// reading a single count; on hardware the same two outcomes are indistinguishable unless the REASON, the DETAIL and the
// OBSERVER SET are all printed. They are recorded here, at the one instant gfxsrc_commit_try reads the world, because a reading
// taken anywhere else would be a different world. `frame` is the judged-frame number the reading belongs to: a frame that never
// reached gfxsrc_commit_try leaves it behind and the readout says GATE-NOT-RUN rather than repeating a stale answer.
// AN INSTRUMENT: nothing reads these fields but the log line.
static struct {
    uint64_t frame, detail, srcNeuters, forgiven, rawSubs;
    uint32_t reason, observers, sampled;
} gXdGateDep {};

// ═══════════════════════════════════════════════════════════════════════════════════════════════════════════════════
// 0.0.386 — DID OUR COMMITTED FRAME WRITE ITS OWN COLOUR TARGET? THE BEFORE/AFTER SAMPLE.
// `accel gfxneuter 24 | M << 8` — M 1 on, M 2 off, `24` alone reads it. OFF BY DEFAULT AND OFF AT BOOT;
// 17/18/19/20/21/22/23 are taken, so 24 is the next free selector. The rules are gfx_tgtsample.h's, pure and
// host-tested with fifteen planted defects; everything here is storage, plumbing and logging.
//
// WHY IT IS HERE AND NOWHERE ELSE. arm10 read this target back with `accel vmpage` and arm11 proved the image is
// APPLE'S OWN, byte-identical on a boot that committed nothing. A BEFORE-read from the verb path is
// structurally impossible: VMID 2 has no page-table root until WindowServer binds, which is after `wskill`. The one
// place a before/after pair exists is the COMMIT gate, where the frame's own `vm` and its target VA are both in hand.
//
// *** THE BEFORE READ RUNS ON APPLE'S SUBMIT THREAD, INSIDE gfxsrc_commit_try, UNDER gXdLock — the lock the gate
// already holds for the whole frame (gfxsrc_decide_frame takes it with IOLockTryLock and does not drop it until it
// returns). For a VRAM target it ALSO takes gVramMmLock inside navi48_vram_read_mm, once per 64-dword batch. ***
// THE COST IS BOUNDED BY CONSTRUCTION AND THE BOUND IS 3 x 4 x 256 = 3072 dwords = 12 KiB per sample: three
// gfxc_read calls of 1024 dwords, i.e. 48 MM-window batches for a VRAM target (three times root_page_census's
// once-per-boot 16), or three IOMemoryDescriptor maps for a host target. At most kTsBeforeCap BEFORE reads and
// exactly ONE AFTER read for the whole boot. Nothing here runs at all unless the switch was thrown AND the frame is
// on the armed COMMIT+TRANSLATE path: on an unarmed boot, and on an armed boot with `gfxneuter 24` never thrown,
// this is zero reads and zero lines.
//
// READ-ONLY, AND THE READ IS THE ONE THIS PATH ALREADY USES. gfxc_read is the same walker every IB of every frame
// goes through, with the same RAM-range guard, the same MM window and the same stop-at-the-first-unresolvable-page
// rule. NOTHING here writes a register, a page, an IB or a packet; no rung, verdict, route, budget or action reads
// any field below. The only consumer of every value is a log line.
static volatile uint32_t gTsOn { 0u };
// The BEFORE read budget for the boot. A frame the gate then REFUSES does not publish, and `live` can recur until the
// one-shot is spent, so the retries are bounded here rather than left to the shape of the run.
static constexpr uint32_t kTsBeforeCap = 4u;
// 0.0.390 ( part 5 (v), "the proving instrument"): ONE SLOT PER COMMITTED FRAME. The fields are 0.0.389's
// exactly; what changed is that there are now N48_TS_SLOTS of them and a slot carries the token seq it belongs to.
struct N48TsSlot {
    uint32_t taken;        /* a BEFORE read completed for SOME live frame (published or not) */
    uint32_t published;    /* ... and the COMMIT gate then answered N48_CM_OK for THAT SAME frame */
    uint32_t afterDone;    /* the AFTER sample has been taken for THIS slot */
    uint64_t pendFrame;    /* the judged-frame number the un-published BEFORE belongs to (the identity check) */
    uint64_t va, root;     /* the target VA sampled, and the committing frame's page-table root */
    uint32_t seq;          /* the COMMIT token seq the published BEFORE belongs to */
    uint32_t got[N48_TS_BLOCKS], sys[N48_TS_BLOCKS];        /* per block: dwords read, and host pages crossed */
    uint32_t agot[N48_TS_BLOCKS];
    uint32_t sampled, changed;                              /* the diff, once the AFTER is in */
    uint32_t verdict;
};
static N48TsSlot gTs[N48_TS_SLOTS] {};
static struct {
    uint32_t reads;        /* BEFORE reads spent against kTsBeforeCap, for the BOOT (not per slot) */
    uint32_t lastBefore;   /* the last n48_ts_before_eval reason */
    uint32_t lastAfter;    /* the last n48_ts_after_eval reason */
} gTsG {};
// HOW MANY SLOTS ARE OFFERED. **1 UNLESS `gfxneuter 28` IS ON**, and at one slot every rule below reduces to 0.0.389's:
// the BEFORE's `published` clause is slot 0's own flag, the slot picker can only answer slot 0, and the AFTER loop runs
// once. The second slot exists because measured the defect: both one-shots latch at the FIRST N48_CM_OK, so on the
// two-frame chain the rule is for, THE SECOND COMMITTED FRAME - the one the run is about - got no pair at all.
// 0.0.410: the fill-set switch ALSO offers the second slot. With 33 ON the first commit is the fill
// whose surface is already proven, so the sample must start at the SECOND commit - see
// n48_ts_skip_commit and the call site - and give its two slots to fill B and the plane. OFF, this is `gXpOn` alone,
// exactly 0.0.409's.
static inline uint32_t gfxsrc_ts_slots() { return (gXpOn || gFs.on) ? N48_TS_SLOTS : 1u; }
static uint32_t gTsBefore[N48_TS_SLOTS][N48_TS_TOTAL_DW];   /* 12 KiB .bss per slot, kept whole so the DIFF is per dword */
static uint32_t gTsAfterBuf[N48_TS_BLOCK_DW];               /*  4 KiB .bss - one block of the AFTER at a time */

// The BEFORE read. Returns the n48_ts_before_eval reason; reads NOTHING unless it returns N48_TS_BF_TAKE.
// `live` is gfxsrc_commit_try's own `live`, passed in rather than recomputed: a second copy of that expression is a
// second place for it to drift.
static uint32_t gfxsrc_ts_before(const GfxcVm &vm, uint64_t tgtVa, uint32_t live, uint64_t frame)
{
    const uint32_t ns = gfxsrc_ts_slots();
    uint32_t pub[N48_TS_SLOTS] = { 0u, 0u };
    for (uint32_t k = 0; k < ns; k++) pub[k] = gTs[k].published;
    n48_ts_before_in d;
    memset(&d, 0, sizeof(d));
    d.on = gTsOn ? 1u : 0u;
    d.live = live ? 1u : 0u;
    d.published = n48_ts_all_published(pub, ns);   /* 0.0.390: at ns == 1 this IS slot 0's own flag */
    d.reads = gTsG.reads;
    d.cap = kTsBeforeCap;
    d.tgt_va = tgtVa;
    const uint32_t r = n48_ts_before_eval(&d);
    gTsG.lastBefore = r;
    if (!n48_ts_before_take(r)) return r;
    // The slot this BEFORE claims: a slot already holding an UNPUBLISHED read for THIS SAME judged frame (a retry),
    // else the first slot that has published nothing. A published slot is never reused - that is what keeps the first
    // committed frame's pair from being overwritten by the second.
    uint32_t s = N48_TS_SLOT_NONE;
    for (uint32_t k = 0; k < ns && s == N48_TS_SLOT_NONE; k++)
        if (gTs[k].taken && !gTs[k].published && gTs[k].pendFrame == frame) s = k;
    for (uint32_t k = 0; k < ns && s == N48_TS_SLOT_NONE; k++) if (!gTs[k].published) s = k;
    // Unreachable while the rule above answered TAKE (it answers DONE when every offered slot has published), and it
    // REFUSES rather than aliasing onto slot 0 if it ever is reached. The reported reason follows what actually happened.
    if (s == N48_TS_SLOT_NONE) { gTsG.lastBefore = N48_TS_BF_DONE; return N48_TS_BF_DONE; }
    gTsG.reads++;
    gTs[s].taken = 1u;
    gTs[s].pendFrame = frame;
    gTs[s].va = tgtVa;
    for (uint32_t b = 0; b < N48_TS_BLOCKS; b++) {
        const uint64_t off = n48_ts_block_off(b);
        gTs[s].got[b] = 0u; gTs[s].sys[b] = 0u;
        if (off == N48_TS_OFF_BAD) continue;              /* cannot happen for b < N48_TS_BLOCKS; refuse rather than alias */
        uint32_t sys = 0u;
        gTs[s].got[b] = gfxc_read(vm, tgtVa + off, &gTsBefore[s][b * N48_TS_BLOCK_DW], N48_TS_BLOCK_DW, &sys);
        gTs[s].sys[b] = sys;
    }
    return r;
}

// The AFTER read and the diff. Called from gfxsrc_decide_frame on a LATER judged frame, with that frame's own vm.
// The take-rule is gfx_tgtsample.h's and it asks the SAME two questions of the SAME state the keystone withdrawal
// deferral asks (gfx_keystone.h n48_ksd_eval, generalised per entry by gfx_flightring.h's n48_fr_defer_verdict): is
// THIS slot's own committed flight still live, and has it ended by its own fence or its own bound?
// C5 part 1 (an internal design note Q1) — MOVED TO THE RING. `gTs[s].seq` is the token seq of the frame that
// published this slot's BEFORE (set from gXdCmToken.seq at the same commit_try call that later pushes the ring
// entry), so THIS slot's own flight is the ring entry with that same seq - never "whichever flight is most recent",
// which is what the single gKsFlight answered and which was already only correct because at most one flight was
// ever tracked. Not found (or found FREE - a keystone refusal, the frame never ran) answers exactly what "no flight
// record" used to: d.flight stays 0 and the AFTER is never taken for a frame that was never committed. Runs on the
// SAME thread as every writer of the ring (Apple's submit thread, under gXdLock), so no fence is needed here.
static void gfxsrc_ts_after_slot(const GfxcVm &vm, uint32_t s)
{
    n48_ts_after_in d;
    memset(&d, 0, sizeof(d));
    d.on = gTsOn ? 1u : 0u;
    d.before_ok = gTs[s].published;
    d.done = gTs[s].afterDone;
    d.same_root = (vm.ok && gTs[s].root && vm.root == gTs[s].root) ? 1u : 0u;
    uint32_t frIdx = 0u;
    if (n48_fr_find(&gKsRing, gTs[s].seq, &frIdx)) {
        d.flight   = 1u;
        d.start_us = gKsRing.e[frIdx].at_us;
        d.eop      = (gKsRing.e[frIdx].state == N48_FR_RETIRED) ? 1u : 0u;
    }
    d.now_us = drain_now_us();
    d.now_ok = d.now_us ? 1u : 0u;
    d.timeout_us = kKsFlightUs;
    const uint32_t r = n48_ts_after_eval(&d);
    gTsG.lastAfter = r;
    if (!n48_ts_after_take(r)) return;
    gTs[s].afterDone = 1u;

    uint32_t sampledAll = 0u, changedAll = 0u;
    for (uint32_t b = 0; b < N48_TS_BLOCKS; b++) {
        const uint64_t off = n48_ts_block_off(b);
        gTs[s].agot[b] = 0u;
        if (off == N48_TS_OFF_BAD) continue;
        uint32_t sys = 0u;
        gTs[s].agot[b] = gfxc_read(vm, gTs[s].va + off, gTsAfterBuf, N48_TS_BLOCK_DW, &sys);
        for (uint32_t row = 0; row < N48_TS_ROWS; row++) {
            const uint32_t at = row * N48_TS_ROW_DW;
            const uint32_t bGot = (gTs[s].got[b] > at) ? (gTs[s].got[b] - at) : 0u;
            const uint32_t aGot = (gTs[s].agot[b] > at) ? (gTs[s].agot[b] - at) : 0u;
            const uint32_t bRow = bGot > N48_TS_ROW_DW ? N48_TS_ROW_DW : bGot;
            const uint32_t aRow = aGot > N48_TS_ROW_DW ? N48_TS_ROW_DW : aGot;
            const uint32_t cmp = n48_ts_cmp_n(bRow, aRow);
            const uint32_t chg = n48_ts_changed(&gTsBefore[s][b * N48_TS_BLOCK_DW + at], &gTsAfterBuf[at], cmp);
            sampledAll += cmp;
            changedAll += chg;
            n48_ts_row bd, ad;
            n48_ts_digest(&gTsBefore[s][b * N48_TS_BLOCK_DW + at], bRow, &bd);
            n48_ts_digest(&gTsAfterBuf[at], aRow, &ad);
            HWLOG("tgtsample: slot %u blk %u (+%#llx) row %u  BEFORE got %u nz %u distinct %u%s first %08x %08x %08x %08x | "
                  "AFTER got %u nz %u distinct %u%s first %08x %08x %08x %08x | CHANGED %u of %u dword(s) compared",
                  s, b, (unsigned long long)off, row, bd.got, bd.nonzero, bd.distinct, bd.capped ? "+" : "",
                  bd.first[0], bd.first[1], bd.first[2], bd.first[3],
                  ad.got, ad.nonzero, ad.distinct, ad.capped ? "+" : "",
                  ad.first[0], ad.first[1], ad.first[2], ad.first[3], chg, cmp);
        }
    }
    gTs[s].sampled = sampledAll;
    gTs[s].changed = changedAll;
    gTs[s].verdict = n48_ts_verdict(sampledAll, changedAll);
    // TWO LINES, and this MEASURED A PRE-EXISTING OVERRUN: the 0.0.389 one-line form carries both n48_ts_after_name
    // (131 bytes at worst) and n48_ts_verdict_name (449) and measured 755 bytes, so its verdict text was being CUT at
    // 511 with no marker on every boot that took an AFTER. The counts now go on their own line and the two long
    // strings on a second, both keeping the `tgtsample:` prefix. Worst case measured at 320 / 502 bytes.
    HWLOG("tgtsample: slot %u TARGET %s %u of %u sampled dwords at VA %#llx (token seq %u, root %#llx).",
          s, gTs[s].verdict == N48_TS_V_CHANGED ? "CHANGED" : (gTs[s].verdict == N48_TS_V_UNCHANGED ? "UNCHANGED -" : "NO SAMPLE -"),
          gTs[s].changed, gTs[s].sampled, (unsigned long long)gTs[s].va, gTs[s].seq, (unsigned long long)gTs[s].root);
    HWLOG("tgtsample: slot %u %s", s, n48_ts_after_name(r));
    HWLOG("tgtsample: slot %u %s", s, n48_ts_verdict_name(gTs[s].verdict));
}

// Every slot that has a published BEFORE and no AFTER yet. At one slot this is 0.0.389's single call.
static void gfxsrc_ts_after(const GfxcVm &vm)
{
    const uint32_t ns = gfxsrc_ts_slots();
    for (uint32_t s = 0; s < ns; s++)
        if (gTs[s].published && !gTs[s].afterDone) gfxsrc_ts_after_slot(vm, s);
}
