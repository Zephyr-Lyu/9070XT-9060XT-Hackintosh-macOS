// ahh_armed_path.inc — part of AppleHardwareHook.cpp: gap 1 on the armed path, the immediate-action verbs and the arm3 ordering fix.
// Included in place by AppleHardwareHook.cpp (one translation unit: the statics and the order are those of the
// original single file). Not compiled on its own.

// =====================================================================================================================
// 0.0.389 (notes 880 H6 (e), 881) — GAP 1 ON THE ARMED PATH. `accel gfxneuter 27 | M << 8` (283 = ON).
// The whole rationale, the measurement it rests on and what it deliberately does NOT do are in
// gfx_rasterarm.h. OFF BY DEFAULT AND OFF AT BOOT: with the switch never thrown, `gfxsrc_policy` builds the same
// `xlat12_draw_extra` it built at 0.0.388 and every translated dword is unchanged. The two globals are declared
// beside gXdFence828, above gfxsrc_policy, because that is where they are read.
// The verb's read-out. Printed by `gfxneuter 27` and by every read of the gfxneuter report, so a run that never
// threw it still says so - and so that "asks" and "applied" can never be inferred from a recipe instead of read.
static void ra_report_line(const char *how)
{
    HWLOG("rasterarm: Gap 1 on the ARMED path (`gfxneuter 27 | M << 8`, 283 = ON) is %s (%s). ON, the committed "
          "frame's extra gains XLAT12_EXTRA_RASTER (%u dw + 2 follow-on) and SPI_SHADER_PGM_RSRC3_GS %#x (3 dw) - "
          "the clean r62-r66 controls' own two words, and NOTHING else; the preamble delta is "
          "NOT set. Segments asked %llu, APPLIED %llu. Flags in force now: %#x, rsrc3_gs %#x.",
          gRaOn ? "ON" : "OFF (default)", how, XLAT12_RASTER_DWORDS, XLAT12_RSRC3_GS_CU_EN,
          (unsigned long long)gRa.asks, (unsigned long long)gRa.applied,
          n48_ra_flags(gRaOn, XLAT12_EXTRA_RASTER), n48_ra_rsrc3(gRaOn, XLAT12_RSRC3_GS_CU_EN));
}

// build 0.0.453 item 2 (Fix D, inv-f84/REPORT.txt) — switch 50, a SEPARATE switch from switch 27 above (see
// the gfxsrc_policy site for why). Printed by `gfxneuter 50` and by every read of the gfxneuter report, same
// discipline as ra_report_line.
static void rd_report_line(const char *how)
{
    HWLOG("rasterpd453: the per-DRAW raster/CB rule (`gfxneuter 50 | M << 8`, inv-f84/REPORT.txt Fix D) is %s (%s). "
          "ON, XLAT12_EXTRA_RASTER_PER_DRAW joins XLAT12_EXTRA_RASTER in the committed frame's extra - a segment may "
          "carry more than one render pass (one VIEW2/FDCC_CONTROL follow-on pair per pass) instead of refusing "
          "DRAW_SHAPE past the first. Segments asked %llu, APPLIED %llu.",
          gRaPerDrawOn ? "ON" : "OFF (default)", how, (unsigned long long)gRaPd.asks, (unsigned long long)gRaPd.applied);
}

// build 0.0.453 item 5 (Fix, inv-f84/REPORT.txt) - switch 49.
static void descinvhead_report_line(const char *how)
{
    HWLOG("descinvhead453: skipping our own cache invalidate when Apple's segment-head ACQUIRE_MEM already covers "
          "it (`gfxneuter 49 | M << 8`, inv-f84/REPORT.txt) is %s (%s). The translator re-checks dword 0 of "
          "EVERY segment itself (xlat12_ib_head_acquire_mem_covers) - this switch only lets it act on what it "
          "finds. Segments this switch was ON for: %llu.",
          gDescInvAppleHeadOn ? "ON" : "OFF (default)", how, (unsigned long long)gDescInvAppleHeadS.segsOn);
}

// build 0.0.454 items 1-2 - switch 48.
static void tblreuse_report_line(const char *how)
{
    HWLOG("tblreuse454: the table step's 16-byte placement and shadow reuse (`gfxneuter 48 | M << 8`, inv-f84/REPORT.txt "
          "FIX T) is %s (%s). Segments this switch was ON for: %llu; in translated segments, table draws that kept an "
          "earlier shadow %llu, records appended to one %llu.",
          gTblReuseOn ? "ON" : "OFF (default)", how, (unsigned long long)gTblReuseS.segsOn,
          (unsigned long long)gTblReuseS.reused, (unsigned long long)gTblReuseS.appended);
}

// build 0.0.470 (an internal design note section 3) - switch 51.
static void t51_report_line(const char *how)
{
    HWLOG("t51-470: the no-sampler and class-10 table rows (`gfxneuter 51 | M << 8`, NO-SAMPLER-CLASS10.md) are %s (%s). "
          "Needs switch 43 too (every such row is also 43-gated). asks %llu gated %llu admitted %llu.",
          gT51On ? "ON" : "OFF (default)", how, (unsigned long long)gT51.asks, (unsigned long long)gT51.gated,
          (unsigned long long)gT51.admitted);
}

// build 0.0.455 item 1 ('s known-slot rule) - switch 52.
static void vsknown_report_line(const char *how)
{
    HWLOG("vsknown455: the known-slot rule (`gfxneuter 52 | M << 8`, ) is %s (%s). Requires switch 44 "
          "(the carry) - inert without it. Segments this switch was ON for: %llu; VERTEX pointer slots admitted "
          "by carry instead of declined as inherited: %llu.",
          gVsKnownOn ? "ON" : "OFF (default)", how, (unsigned long long)gVsKnownS.segsOn,
          (unsigned long long)gVsKnownS.known);
}

// build 0.0.499 - no switch: the gfx12 inclusive scissor rule's per-boot counters.
static void scissor499_report_line(const char *how)
{
    HWLOG("scissor499: gfx12 scissor BOTTOM-RIGHT is INCLUSIVE (xlat12_scissor.h, ); the translator emits every "
          "PA_SC_{SCREEN,WINDOW,GENERIC,VPORT_n}_SCISSOR_BR with BR_X/BR_Y -1 and REFUSES a BR component of 0 (ERR_SCISSOR). "
          "No switch (%s). Policy segments %llu; scissor BR writes adjusted %llu; empty-scissor refusals: segments %llu, "
          "writes %llu.",
          how, (unsigned long long)gScissorS.segs, (unsigned long long)gScissorS.adjusted,
          (unsigned long long)gScissorS.refusedSegs, (unsigned long long)gScissorS.refusedWrites);
}

// build 0.0.456 item 1 - switch 53.
static void mibreq_report_line(const char *how)
{
    HWLOG("mibreq456: the COMMIT gate's MIB-REQUIRED rung (`gfxneuter 53 | M << 8`,) is %s (%s). ON, a "
          "frame that is not a genuine two-head MIB frame (mib 0, or nib < 2) is refused before anything about "
          "the rewrite is known. Frames judged with this switch ON: %llu; refused MIB-REQUIRED: %llu.",
          gMibReqOn ? "ON" : "OFF (default)", how, (unsigned long long)gMibReqS.asks,
          (unsigned long long)gXdCm.byReason[N48_CM_MIB_REQUIRED]);
}

// build 0.0.457 item 2 - switch 54.
// build 0.0.472 item 6 (F4) - `VRAM targets seen` is COUNTED, not the refusal: with N1 ON it can be > 0 while
// `VRAM` (the refusal count, why[5]) stays 0, because N1 excuses every one of them; that is the point of the split.
static void tvscan_report_line(const char *how)
{
    // build 0.0.473 item 4 — the format is gfx_commit.h's N48_TVSCAN457_FMT (bounded by the host test at 20-digit
    // counters); every number is the one 0.0.472 printed, in the same order.
    HWLOG(N48_TVSCAN457_FMT,
          gTvScanOn ? "ON" : "OFF (default)", how, (unsigned long long)gTvS.frames, (unsigned long long)gTvS.refused,
          (unsigned long long)gTvS.why[0], (unsigned long long)gTvS.why[1], (unsigned long long)gTvS.why[2],
          (unsigned long long)gTvS.why[3], (unsigned long long)gTvS.why[4], (unsigned long long)gTvS.why[5],
          gXdTvramDrop ? "ON" : "OFF", (unsigned long long)gTvS.why[6], (unsigned long long)gTvS.vramSeen);
}

// build 0.0.480 - switch 55 (continuation units), and P5's count (switch 49 withheld from a head that does not
// execute). The format is gfx_mib.h's N48_UNITS480_FMT, bounded by the host test at 20-digit counters.
static void units_report_line(const char *how)
{
    HWLOG(N48_UNITS480_FMT, gUnitsOn ? "ON" : "OFF (default)", how, (unsigned long long)gUnitS.passes,
          (unsigned long long)gUnitS.units, (unsigned long long)gUnitS.cons, (unsigned long long)gUnitS.ok,
          (unsigned long long)gUnitS.refused, (unsigned long long)gUnitS.suppressed,
          (unsigned long long)gDescInvAppleHeadS.headNotExec, (unsigned long long)gUnitS.poolLost);
    HWLOG(N48_UNITS480B_FMT, (unsigned long long)gUnitS.placed, (unsigned long long)gUnitS.ownDw,
          (unsigned long long)gUnitS.poolDw, (unsigned long long)gUnitS.unredir, (unsigned long long)gUnitS.invInline,
          (unsigned long long)gUnitS.hs, (unsigned long long)gUnitS.feeds, (unsigned long long)gUnitS.undone,
          (unsigned long long)gUnitS.poolRuns);
}
// build 0.0.481 - switch 56 (the single-segment room retry). gfx_mib.h's N48_RETRY481_FMT, bounded by the host test.
static void retry_report_line(const char *how)
{
    HWLOG(N48_RETRY481_FMT, n48_mib_retry_state(gUnitsOn, gRetryOn), how, (unsigned long long)gRetryS.asked,
          (unsigned long long)gRetryS.sentinelIn, (unsigned long long)gRetryS.ok, (unsigned long long)gRetryS.refused,
          (unsigned long long)gRetryS.sentinelLeft, (unsigned long long)gRetryS.laterRefused,
          (unsigned long long)gRetryS.undone, (unsigned long long)gRetryS.placed, (unsigned long long)gRetryS.ownDw,
          (unsigned long long)gRetryS.poolDw);
}

// build 0.0.485 - switch 58 (per-draw target pages + re-shape REPLACE). gfx_desc_port.h's N48_DL_MID_REPORT_FMT,
// bounded by tests/gfx_desc_port_test.cpp. The note says when the switch cannot act (10 off) and when its page half changes
// no answer (18 off: without the key a page is never read at the ask, so only the REPLACE half acts).
static void ledmid_report_line(const char *how)
{
    HWLOG(N48_DL_MID_REPORT_FMT, gLedMidOn ? "ON" : "OFF (default)", how,
          (gLedMidOn && !gXdDescPort) ? " - INERT: the descriptor path (10) is off"
          : (gLedMidOn && !gXdDlPgKey) ? " - pages INERT: the page key (18) is off" : "",
          (unsigned long long)gXdLed.midRows, (unsigned long long)gXdLed.midPgRes, (unsigned long long)gXdLed.midPgUnres,
          (unsigned long long)gXdLed.midOver, (unsigned long long)gXdLed.midFed, (unsigned long long)gXdLed.midFedKeyed,
          (unsigned long long)gXdLed.reFeedDropped, (unsigned long long)gXdLed.reFeedReplaced);
}

// build 0.0.488 - switch 60 (the DCC T# strip). gfx_desc_port.h's N48_DL_DCC60_REPORT_FMT, bounded by
// tests/gfx_desc_port_test.cpp under the 491-byte body cap.
static void dccstrip_report_line(const char *how)
{
    HWLOG(N48_DL_DCC60_REPORT_FMT, gDccStripOn ? "ON" : "OFF (default)", how,
          (gDccStripOn && !gXdDescPort) ? " - INERT: the descriptor path (10) is off" : "",
          (unsigned long long)gDccStripS.segsOn, (unsigned long long)gDccStripS.stripped,
          (unsigned long long)gDccStripS.provenLed, (unsigned long long)gDccStripS.provenFl,
          (unsigned long long)gDccStripS.unproven, (unsigned long long)gDccStripS.refused,
          (unsigned long long)gDccStripS.asks);
}

// build 0.0.540 item 5 - switch 97 (the verifier's table cache). gfx_perf540.h's N48_TC97_FMT, bounded by tests/gfx_perf540_test.cpp.
static void tc97_report_line(const char *how)
{
    int lin = 0, cac = 0;
    const uint32_t st = xlat12_ib_tblcache_answer(0x28c70u, &lin, &cac);   // builds the cache once if nothing has yet (verb thread)
    HWLOG(N48_TC97_FMT, gTc97On ? N48_TC97_ON_TXT : N48_TC97_OFF_TXT, how, (unsigned long long)gTc97S.segsOn, st,
          st == 2u ? "built" : st == 3u ? "NOT BUILT (the table outgrew XLAT12_TC_CAP: every ask walks)" : "not built yet", lin, cac);
}
// build 0.0.541 - switch 98 (the provenance-ask walk cache). gfx_wc98.h's formats, bounded by tests/gfx_wc98_test.cpp. The verb
// prints the counters since the switch was last set; the CONTINUOUS STOP prints this arm's deltas (nothing while OFF).
static void wc98_report_line(const char *how)
{
    HWLOG(N48_WC_FMT, N48_WC_ARGS(__atomic_load_n(&gWc98Mode, __ATOMIC_RELAXED), how, &gWc.st));
    HWLOG(N48_WC_GEN_FMT, N48_WC_GEN_ARGS(&gN48WcGen));
}
// The CONTINUOUS START (beside pf_arm_start, under gXdLock): the snapshot the STOP subtracts. OFF: nothing.
static __attribute__((noinline)) void wc98_arm_start()
{
    if (__atomic_load_n(&gWc98Mode, __ATOMIC_RELAXED) == N48_WC_OFF) { gWcArmSnapValid = 0u; return; }
    gWcArmSnap = gWc.st;
    gWcCenSnap = gWc.cen;   // build 0.0.543 item B (switch 101): the census's START snapshot, with 98's
    gWcArmSnapValid = 1u;
}
// The CONTINUOUS STOP (beside pf_arm_stop): this arm's deltas and the generation's bumps. OFF: nothing.
static __attribute__((noinline)) void wc98_arm_stop()
{
    const uint32_t m = __atomic_load_n(&gWc98Mode, __ATOMIC_RELAXED);
    if (m == N48_WC_OFF) return;
    n48_wc_st d {};
    const n48_wc_st z {};
    n48_wc_sub(&d, &gWc.st, gWcArmSnapValid ? &gWcArmSnap : &z);
    HWLOG(N48_WC_FMT, N48_WC_ARGS(m, gWcArmSnapValid ? " - CONTINUOUS STOP: this arm's deltas" : " - CONTINUOUS STOP: no START snapshot, totals", &d));
    HWLOG(N48_WC_GEN_FMT, N48_WC_GEN_ARGS(&gN48WcGen));
    // build 0.0.543 item B (switch 101): the census's deltas, right after 98's STOP lines; nothing while the census is OFF.
    if (__atomic_load_n(&gWc.census, __ATOMIC_RELAXED)) {
        n48_wc_cen dc {};
        const n48_wc_cen zc {};
        n48_wc_cen_sub(&dc, &gWc.cen, gWcArmSnapValid ? &gWcCenSnap : &zc);
        HWLOG(N48_WC_CEN_FMT, N48_WC_CEN_ARGS(1u, gWcArmSnapValid ? " - CONTINUOUS STOP: this arm's deltas" : " - CONTINUOUS STOP: totals", &dc));
        HWLOG(N48_WC_CEN_FMT2, N48_WC_CEN_ARGS2(&dc, &gN48WcGen));
    }
    gWcArmSnapValid = 0u;
}
// build 0.0.543 item A - switch 100 (the per-call host-page map cache). gfx_hm100.h's format, bounded by tests/gfx_hm100_test.cpp.
static void hm100_report_line(const char *how)
{
    HWLOG(N48_HM_FMT, N48_HM_ARGS(__atomic_load_n(&gHm100Mode, __ATOMIC_RELAXED), how, &gHm.st));
    HWLOG(N48_HM_FMT2, N48_HM_ARGS2(&gHm.st));
}
// The CONTINUOUS START (beside wc98_arm_start, under gXdLock): the snapshot the STOP subtracts. OFF: nothing.
static __attribute__((noinline)) void hm100_arm_start()
{
    if (__atomic_load_n(&gHm100Mode, __ATOMIC_RELAXED) == N48_HM_OFF) { gHmArmSnapValid = 0u; return; }
    gHmArmSnap = gHm.st;
    gHmArmSnapValid = 1u;
}
// The CONTINUOUS STOP (beside wc98_arm_stop): this arm's deltas. OFF: nothing.
static __attribute__((noinline)) void hm100_arm_stop()
{
    const uint32_t m = __atomic_load_n(&gHm100Mode, __ATOMIC_RELAXED);
    if (m == N48_HM_OFF) return;
    n48_hm_st d {};
    const n48_hm_st z {};
    n48_hm_sub(&d, &gHm.st, gHmArmSnapValid ? &gHmArmSnap : &z);
    HWLOG(N48_HM_FMT, N48_HM_ARGS(m, gHmArmSnapValid ? " - CONTINUOUS STOP: this arm's deltas" : " - CONTINUOUS STOP: no START snapshot, totals", &d));
    HWLOG(N48_HM_FMT2, N48_HM_ARGS2(&d));
    gHmArmSnapValid = 0u;
}
// build 0.0.537 - switch 93 (Apple's barrier waits). gfx_commit.h's N48_CM_PWS93_FMT, bounded by tests/gfx_pws93_test.cpp.
static void pws93_report_line(const char *how)
{
    HWLOG(N48_CM_PWS93_FMT, gPws93On ? "ON (349)" : "OFF (605, default)", how,
          (unsigned long long)gPws93S.segsOn, (unsigned long long)gPws93S.headNotRun, (unsigned long long)gPws93S.seen,
          (unsigned long long)gPws93S.conv, (unsigned long long)gPws93S.noroom, (unsigned long long)gPws93S.tail,
          (unsigned long long)gPws93S.fence, (unsigned long long)gPws93S.fallback, (unsigned long long)gPws93S.other, (unsigned long long)gPws93S.refused,
          (unsigned long long)gPws93S.commFrames, (unsigned long long)gPws93S.commWith, (unsigned long long)gPws93S.commConv);
    HWLOG(N48_PWS93_SEG_REPORT_FMT, (unsigned long long)gPws93S.slot, gPws93Sel.lines, gPws93Sel.admitted,   // build 0.0.539
          (unsigned long long)(gPws93S.segLinesOver + gPws93Sel.notPrinted));
}

// build 0.0.536 - switch 92 (RECTLIST clears). gfx_commit.h's N48_CM_RECT92_FMT, bounded by tests/gfx_rect92_test.cpp.
static void rect92_report_line(const char *how)
{
    HWLOG(N48_CM_RECT92_FMT, gRect92On ? "ON (348)" : "OFF (604, default)", how,
          gRect92On ? " - the v3 image reaches only programs paged in while ON" : "",
          (unsigned long long)gRect92S.segsOn, (unsigned long long)gRect92S.rect, (unsigned long long)gRect92S.written,
          (unsigned long long)gRect92S.restored, (unsigned long long)gRect92S.noroom, (unsigned long long)gRect92S.fallback,
          (unsigned long long)gRect92S.refused, (unsigned long long)__atomic_load_n(&gRect92SubNew, __ATOMIC_RELAXED),
          (unsigned long long)__atomic_load_n(&gRect92SubNoAlt, __ATOMIC_RELAXED));
}

// build 0.0.535 - switch 91 (N's zero fill). gfx_commit.h's N48_CM_NCLEAR_FMT, bounded by tests/gfx_nclear_test.cpp.
static void nclear_report_line(const char *how)
{
    HWLOG(N48_CM_NCLEAR_FMT, gNclearOn ? "ON (347)" : "OFF (603, default)", how,
          (gNclearOn && !gCsElideOn) ? " - 57 is OFF: nothing is filled" : "",
          (unsigned long long)gNclearS.segsOn, (unsigned long long)gNclearS.filled, (unsigned long long)gNclearS.bytes,
          (unsigned long long)gNclearS.pkts, (unsigned long long)gNclearS.refExtent, (unsigned long long)gNclearS.refRoom,
          (unsigned long long)gNclearS.refRun, (unsigned long long)gNclearS.refBarrier, (unsigned long long)gNclearS.refMax,
          (unsigned long long)gNclearS.refused, (unsigned long long)gNclearS.pages,
          (unsigned long long)gNclearS.pagesBad);
}

// build 0.0.487 - switch 57 (the compute-N elide). gfx_commit.h's N48_CM_CSELIDE_FMT, bounded by
// tests/gfx_commit_test.cpp. The note says when an elided frame cannot commit at all (42 not ENFORCE: COMPUTE-ELIDE-R1).
static void cselide_report_line(const char *how)
{
    HWLOG(N48_CM_CSELIDE_FMT, gCsElideOn ? "ON" : "OFF (default)", how,
          (gCsElideOn && gMdMode != N48_MD_MODE_ENFORCE) ? " - 42 is not ENFORCE: an elided frame is refused at the gate" : "",
          (unsigned long long)gCsElideS.segsOn, (unsigned long long)gCsElideS.seen, (unsigned long long)gCsElideS.elided,
          (unsigned long long)gCsElideS.refP2, (unsigned long long)gCsElideS.refP3, (unsigned long long)gCsElideS.refP4,
          (unsigned long long)gCsElideS.refP5, (unsigned long long)gCsElideS.frames, (unsigned long long)gCsElideS.gated);
}

// build 0.0.500 - switch 66 (the draw elide). gfx_commit.h's N48_CM_DRAWELIDE_FMT, bounded by tests/gfx_commit_test.cpp.
// The note says when the switch cannot act (10 or 60 off) and when an elided frame cannot commit (42 not ENFORCE).
static void drawelide_report_line(const char *how)
{
    const uint32_t r = gDrawElideOn & 0x7u;   // build 0.0.512: M 7's glass class
    HWLOG(N48_CM_DRAWELIDE_FMT, n48_cm_de_mask_name(r), how,
          (r && (!gXdDescPort || !gDccStripOn)) ? " - INERT: needs 10 and 60 ON"
          : (r && gMdMode != N48_MD_MODE_ENFORCE) ? " - 42 not ENFORCE: elided frames refused" : "",
          (unsigned long long)gDrawElideS.segsOn, (unsigned long long)gDrawElideS.seen, (unsigned long long)gDrawElideS.elided,
          (unsigned long long)gDrawElideS.notLast, (unsigned long long)gDrawElideS.notRow, (unsigned long long)gDrawElideS.noDcc,
          (unsigned long long)gDrawElideS.writeset, (unsigned long long)gDrawElideS.cap, (unsigned long long)gDrawElideS.backstop,
          (unsigned long long)gDrawElideS.frames, (unsigned long long)gDrawElideS.gated);
    HWLOG(N48_CM_DRAWELIDE_CENSUS_FMT,
          gDrawElideS.cNdw[0], gDrawElideS.cFnv[0], (unsigned long long)gDrawElideS.cN[0],
          gDrawElideS.cNdw[1], gDrawElideS.cFnv[1], (unsigned long long)gDrawElideS.cN[1],
          gDrawElideS.cNdw[2], gDrawElideS.cFnv[2], (unsigned long long)gDrawElideS.cN[2],
          gDrawElideS.cNdw[3], gDrawElideS.cFnv[3], (unsigned long long)gDrawElideS.cN[3]);
    c88_report_line();   // build 0.0.512 Part B3: the shape counters and the clock88 totals
    t0src_report_line("");   // build 0.0.524 (switch 79): the map/unmap ring totals and the probe's MM-read time
    de515_report_line();   // build 0.0.515 Part B: the elisions of COMMITTED frames, per row (read-only)
}

// build 0.0.501 - switch 67 (PACK). gfx_commit.h's N48_CM_UNITPACK_FMT, bounded by tests/gfx_mib_units_checks.h. The note says
// when the switch cannot act (55 off).
static void unitpack_report_line(const char *how)
{
    HWLOG(N48_CM_UNITPACK_FMT, gUnitPackOn ? "ON" : "OFF (default)", how,
          (gUnitPackOn && !gUnitsOn) ? " - INERT: needs 55 ON" : "",
          (unsigned long long)gUnitPackS.runs, (unsigned long long)gUnitPackS.recs, (unsigned long long)gUnitPackS.saved,
          (unsigned long long)gUnitPackS.exhausted);
}

// build 0.0.506 - switch 70 (the deferred room retry). gfx_unitdefer.h's N48_DEFER70_FMT, bounded by
// tests/gfx_mib_units_checks.h. The note says when the switch cannot act (55 off). Printed by `gfxneuter 70` only.
static void defer_report_line(const char *how)
{
    HWLOG(N48_DEFER70_FMT, gUnitDeferOn ? "ON" : "OFF (default)", how, (gUnitDeferOn && !gUnitsOn) ? " - INERT: needs 55 ON" : "",
          (unsigned long long)gUnitDeferS.passes, (unsigned long long)gUnitDeferS.deferred, (unsigned long long)gUnitDeferS.retried,
          (unsigned long long)gUnitDeferS.ok, (unsigned long long)gUnitDeferS.refused, (unsigned long long)gUnitDeferS.stillRoom,
          (unsigned long long)gUnitDeferS.capped, (unsigned long long)gUnitDeferS.undone);
    // build 0.0.511: the ordering hole's counts (the current pass's bounds included)
    HWLOG(N48_DEFER70B_FMT, (unsigned long long)gUnitDefer511.provDeferred,
          (unsigned long long)(gUnitDefer511.provCapped + gUnitDefer.prov_capped), (unsigned long long)gUnitDefer511.provOk,
          (unsigned long long)gUnitDefer511.provRefused, (unsigned long long)gUnitDefer511.augmented,
          (unsigned long long)(gUnitDefer511.wallOver + gUnitDefer.wall_over), (unsigned long long)(gUnitDefer511.askOver + gUnitDefer.ask_over),
          (unsigned long long)(gUnitDefer511.addsOver + gUnitDefer.adds_over));
    // build 0.0.512 (C1/C2): the kill set's and the deferral drop's counts (the current pass's included)
    HWLOG(N48_DEFER70C_FMT, (unsigned long long)(gUnitDefer512.conflicts + gUnitDefer.conflicts),
          (unsigned long long)(gUnitDefer512.droppedC2 + gUnitDefer.dropped_c2), (unsigned long long)(gUnitDefer512.killOver + gUnitDefer.kill_over));
}

// build 0.0.508 - switch 71 (the last-candidate fence rule). gfx_fence828.h's N48_FENCE71_FMT, bounded by
// tests/gfx_fence828_test.cpp section 16. Printed by `gfxneuter 71` only.
static void fence71_report_line(const char *how)
{
    HWLOG(N48_FENCE71_FMT, gFence71On ? "ON (last-candidate)" : "OFF (default)", how,
          (unsigned long long)gFence71S[0][0], (unsigned long long)gFence71S[0][1], (unsigned long long)gFence71S[0][2],
          (unsigned long long)gFence71S[0][3], (unsigned long long)gFence71S[0][4],
          (unsigned long long)gFence71S[1][0], (unsigned long long)gFence71S[1][1], (unsigned long long)gFence71S[1][2],
          (unsigned long long)gFence71S[1][3], (unsigned long long)gFence71S[1][4]);
}

// build 0.0.505 - switch 69 (the cross-IB rules). gfx_mib.h's N48_XIB_FMT, bounded by tests/gfx_mib_test.cpp. The note says
// when the switch cannot act (36 off). Printed by the verb and on EVERY read of the `gfxneuter` report, whatever switch was thrown.
static void xib_report_line(const char *how)
{
    const uint32_t m = gXibOn & N48_MIB_XIB_MASK;
    HWLOG(N48_XIB_FMT, n48_mib_xib_state(m), (m && !gXdMib) ? " - INERT: needs 36 ON" : how, N48_XIB_ARGS(&gXib));
}

// build 0.0.457 item 3 - the honest rehearsal's counters.
static void would_report_line(void)
{
    // build 0.0.473 item 4 — the format is gfx_commit.h's N48_CM_WOULD457_FMT (bounded by the host test at
    // 20-digit counters); every 0.0.472 number is kept, and CONTINUOUS-NO-FENCE (counted since 0.0.472, never printed)
    // is added last.
    HWLOG(N48_CM_WOULD457_FMT,
          (unsigned long long)gXdRh.asks, (unsigned long long)gXdRh.by[N48_CM_RH_WOULD],
          (unsigned long long)gXdRh.by[N48_CM_RH_VERDICT], (unsigned long long)gXdRh.by[N48_CM_RH_NOT_BUILT],
          (unsigned long long)gXdRh.by[N48_CM_RH_NO_BUFFERS], (unsigned long long)gXdRh.by[N48_CM_RH_DEP],
          (unsigned long long)gXdRh.by[N48_CM_RH_MEMDST], (unsigned long long)gXdRh.by[N48_CM_RH_RING],
          (unsigned long long)gXdRh.by[N48_CM_RH_GATE], (unsigned long long)gXdRh.by[N48_CM_RH_WINDOW],
          (unsigned long long)gXdRh.by[N48_CM_RH_CONT_NO_FENCE],
          (unsigned long long)gXdRh.by[N48_CM_RH_CS_ELIDE],    // build 0.0.487
          (unsigned long long)gXdRh.by[N48_CM_RH_HEAPGEN],     // build 0.0.495
          (unsigned long long)gXdRh.by[N48_CM_RH_DRAW_ELIDE]); // build 0.0.500
}

// 0.0.395: arm21 lines 5 (the gate line, extended only with 30 ON) and 1-4 (new). Defined below; declared here so the
// read-out can print them.
static void cprov_gate_line(void);
static void r5_report_lines14(void);

// 0.0.390 — THE RULE'S READ-OUT. Printed by `gfxneuter 28` and by every read of the gfxneuter report, so a
// run that never threw the switch still says so and "asked" can never be inferred from a recipe instead of read.
static void xp_report_line(const char *how)
{
    // FOUR LINES, NOT ONE, and the split is measured rather than guessed: n48_logf formats into `char line[512]` and
    // vsnprintf TRUNCATES SILENTLY past it. At worst-case arguments the one-line form measured 1002 bytes, which would
    // have lost its whole tail with no marker - exactly the liar already paid for. Every line keeps the `cprov:`
    // prefix so one grep still finds them all.
    HWLOG("cprov: per-consumer positive provenance (`gfxneuter 28 | M << 8`, notes 889) is %s (%s). ON, the COMMIT "
          "gate's dependency rung asks R1-R5 of THIS consumer's own inputs INSTEAD of the boot-global source-neuter "
          "count; every other rung is unchanged and each new condition still refuses at ONE.",
          gXpOn ? "ON" : "OFF (default)", how);
    cprov_gate_line();
    HWLOG("cprov: neutered frames noted %llu; ring rows %u of %u, over %llu, unknown %llu, rebases %llu; scope %#x.",
          (unsigned long long)gXp.noted, gXpRing.n, N48_CP_RING, (unsigned long long)gXpRing.over,
          (unsigned long long)gXpRing.unknown, (unsigned long long)gXpRing.rebases, gXpScopeSeq);
    HWLOG("cprov: arm-scoped witness rows %u of %u (LIFETIME witness %u of %u, untouched), over %llu, unresolved %llu, "
          "truncated %llu, rebases %llu.",
          gXdDepArm.used, n48_dep_rows_cap(&gXdDepArm), gXdDep.used, n48_dep_rows_cap(&gXdDep),
          (unsigned long long)gXdDepArm.over, (unsigned long long)gXdDepArm.unresolved,
          (unsigned long long)gXdDepArmTrunc, (unsigned long long)gXdDepArm.rebases);
    HWLOG("cprov: THE CLAUSE THIS RULE CANNOT ASK, written down rather than hidden: R5 wants every neutered frame's "
          "programs `identified AND store-free`, and NO row of xlat12_shader_ids.h carries whether a program STORES - "
          "notes 889's own `could NOT establish` list says the same. What is asked is IDENTIFIED, which is WEAKER. "
          "Read every `clean` this rule produces with that beside it. Clause tally:%s",
          gXpOn ? "" : " (none - the switch is off)");
    for (uint32_t k = 0; k < (uint32_t)N48_CP_REASONS; k++)
        if (gXp.clause[k])
            HWLOG("cprov:   clause %u %-32s %llu frame(s)", k, n48_cp_reason_name(k), (unsigned long long)gXp.clause[k]);
    // 0.0.395 (R5-REDESIGN.md v2 "arm21 signature"): arm21 lines 1-4, on every read of the report WHILE 28 IS ON.
    // 0.0.396 ( binding fix 5): gated on gXpOn. Through 0.0.395 they extended EVERY plain `gfxneuter` report
    // (28 off included); with 28 off nothing fills them, so the report is 0.0.394's again.
    if (gXpOn) r5_report_lines14();
}

// 0.0.395 (R5-REDESIGN.md v2 "arm21 signature and falsifiers") — THE GATE LINE (arm21 line 5) AND THE FOUR NEW LINES.
// Line 5 is the EXISTING `gate asks / ENUMERATED / last clause` line. The `, R5' blind %llu` suffix is added ONLY when
// the new switch (30) is ON, so with 30 OFF the line is byte for byte 0.0.394's - the build's hard identity rule.
static void cprov_gate_line(void)
{
    if (gR5On)
        HWLOG("cprov: gate asks %llu, of which ENUMERATED %llu; last clause %s (unproven %llu, stale-overwrites %llu, "
              "R5 unknown write-sets %llu, R5' blind %llu).",
              (unsigned long long)gXp.asks, (unsigned long long)gXp.enumerated, n48_cp_reason_name(gXp.lastClause),
              (unsigned long long)gXp.lastUnproven, (unsigned long long)gXp.lastStale,
              (unsigned long long)gXp.lastUnknown, (unsigned long long)gXp.lastR5);
    else
        HWLOG("cprov: gate asks %llu, of which ENUMERATED %llu; last clause %s (unproven %llu, stale-overwrites %llu, "
              "R5 unknown write-sets %llu).",
              (unsigned long long)gXp.asks, (unsigned long long)gXp.enumerated, n48_cp_reason_name(gXp.lastClause),
              (unsigned long long)gXp.lastUnproven, (unsigned long long)gXp.lastStale,
              (unsigned long long)gXp.lastUnknown);
}

// Arm21 lines 1-4. Every one is under the 480-byte body cap at its widest numerics: measured offline at 325, 265, 147
// and 173 bytes (line 4's EXACT form), with every %llu as 20 digits, %u as 10 and %#llx as 18 - all far under 480. Line
// 2 grew from 221 to 265 in 0.0.403 when `destinations over-cap` was added; the cap was re-measured.
// 0.0.396: printed by `gfxneuter 30`, by `gfxneuter 28`, and by a report read ONLY while 28 is ON.
static void r5_report_lines14(void)
{
    // Line 1: the three buckets and BOTH R5 answers. 0.0.396: `dest` and `rebases` are printed here, so no
    // field of the R5′ ring is written and never read; `noted` is the line's `held-back` count.
    HWLOG("cprov: held-back %llu; readable %llu, bounded %llu, BLIND %llu (dispatch %llu of %llu); destinations %llu, "
          "rebases %llu; both answers: R5 old-U %llu, R5' blind %llu.",
          (unsigned long long)gR5Ring.noted, (unsigned long long)gR5Ring.readable, (unsigned long long)gR5Ring.bounded,
          (unsigned long long)gR5Ring.blind, (unsigned long long)gR5Ring.dispatch_blind,
          (unsigned long long)gR5Ring.blind, (unsigned long long)gR5Ring.dest, (unsigned long long)gR5Ring.rebases,
          (unsigned long long)gXp.lastUnknown, (unsigned long long)gR5Ring.blind);
    // Line 2: the hazard page set and its imprecision. `raced` = gGn.raced, the memo's carve-out. 0.0.403:
    // `destinations over-cap` is the R5′ record's OWN overflow - frames our cap truncated (`memw_ok 0`) - so the arm23
    // f77 reading is legible on the next boot without a capture replay.
    HWLOG("cprov: hazard pages %u exact of %u (filter bits %u of %u, queries %llu, hits %llu); unresolved destinations "
          "%llu; destinations over-cap %llu; raced %llu.",
          gR5Ring.hz.used, N48_HZ_ROWS, n48_hz_bits(&gR5Ring.hz), N48_HZ_FILTER_BITS,
          (unsigned long long)gR5Ring.hz.queries, (unsigned long long)gR5Ring.hz.hits,
          (unsigned long long)gR5Ring.unresolved_dest, (unsigned long long)gR5Ring.over_cap,
          (unsigned long long)gR5Ring.raced);
    // Line 3: the scan's own three instruments.
    HWLOG("cprov: scan cap %u; per-IB items max %llu; frames TRUNCATED %llu; walks stopped short %llu.",
          gR5Ring.cap ? gR5Ring.cap : 512u, (unsigned long long)gR5Ring.max_per_ib_items,
          (unsigned long long)gR5Ring.truncated, (unsigned long long)gR5Ring.stopped_short);
    // Line 4: the stale-overwrite question, per consumer input. The count is the EXACT table's `hits` and the row it came
    // from, never the filter; a page the filter holds but the table lost prints FILTER-ONLY and no number.
    for (uint32_t q = 0; q < gR5Tail.n && q < N48_CP_IN_MAX; q++) {
        uint32_t row = 0u, haveRow = 0u;
        uint64_t hits = 0ull;
        for (uint32_t k = 0; k < gR5Ring.hz.used && k < N48_HZ_ROWS; k++)
            if (gR5Ring.hz.row[k].page == (gR5Tail.page[q] & ~0xFFFull)) { row = k; hits = gR5Ring.hz.row[k].hits; haveRow = 1u; break; }
        const uint32_t filt = n48_hz_probe(&gR5Ring.hz, gR5Tail.page[q]);
        if (haveRow)
            HWLOG("cprov: stale-overwrite: input[%u] page %#llx VA %#llx proven %u \u2014 %llu frame(s), count EXACT from "
                  "row %u.", q, (unsigned long long)gR5Tail.page[q], (unsigned long long)gR5Tail.va[q], gR5Tail.proven[q],
                  (unsigned long long)hits, row);
        else if (filt)
            HWLOG("cprov: stale-overwrite: input[%u] page %#llx VA %#llx proven %u \u2014 FILTER-ONLY.", q,
                  (unsigned long long)gR5Tail.page[q], (unsigned long long)gR5Tail.va[q], gR5Tail.proven[q]);
        else
            HWLOG("cprov: stale-overwrite: input[%u] page %#llx VA %#llx proven %u \u2014 0 frame(s), not named.", q,
                  (unsigned long long)gR5Tail.page[q], (unsigned long long)gR5Tail.va[q], gR5Tail.proven[q]);
    }
}

// The verb's read-out. Printed by `gfxneuter 24` and by the AFTER taker, so a run that never retired still says so.
static void ts_report_line(const char *how)
{
    // 0.0.391 — FOUR LINES, NOT ONE. split this function's OTHER two long lines and then
    // claimed "worst case now 496 of 512"; REFUTED that: this first line still carried n48_ts_before_name AND
    // n48_ts_after_name on top of its fixed text - 535 bytes at its shortest plausible arguments, 632 at worst - and
    // every instance of it in arm18's stream is exactly 511 bytes, cut mid-word ("AFTER: taken at END OF P"). The
    // formats now live in gfx_tgtsample.h and the host test measures each at its LONGEST possible arguments.
    HWLOG(N48_TS_RPT_A_FMT, gTsOn ? "ON" : "OFF (default)", how, N48_TS_BLOCKS, N48_TS_ROWS, N48_TS_ROW_DW,
          N48_TS_TOTAL_DW, N48_TS_DISTINCT_CAP);
    HWLOG(N48_TS_RPT_B_FMT, gTsG.reads, kTsBeforeCap, gTs[0].taken, gTs[0].published, gTs[0].afterDone);
    HWLOG(N48_TS_RPT_C_FMT, n48_ts_before_name(gTsG.lastBefore));
    HWLOG(N48_TS_RPT_D_FMT, n48_ts_after_name(gTsG.lastAfter));
    // 0.0.390: one verdict line PER SLOT, so a two-frame chain has two readable pairs instead of one.
    const uint32_t ns = gfxsrc_ts_slots();
    HWLOG(N48_TS_RPT_SLOTS_FMT, ns, N48_TS_SLOTS);
    for (uint32_t s = 0; s < ns; s++) {
        // Split for the same measured reason as the AFTER taker's: the verdict NAME is 449 bytes at worst and the
        // 0.0.389 one-line form measured 575, so it was being cut. Counts first, the name on its own line.
        if (gTs[s].afterDone) {
            HWLOG(N48_TS_RPT_V_FMT, s,
                  gTs[s].verdict == N48_TS_V_CHANGED ? "CHANGED" : (gTs[s].verdict == N48_TS_V_UNCHANGED ? "UNCHANGED -" : "NO SAMPLE -"),
                  gTs[s].changed, gTs[s].sampled, gTs[s].seq);
            HWLOG(N48_TS_RPT_NAME_FMT, s, n48_ts_verdict_name(gTs[s].verdict));
        } else {
            HWLOG(N48_TS_RPT_NONE_FMT, s);
            HWLOG(N48_TS_RPT_NAME_FMT, s, n48_ts_after_name(gTsG.lastAfter));
        }
    }
}

// build 0.0.522 (switch 76, gfx_spill.h) — THE SPILL FLUSH, after the frame's FINAL statuses (the policy pass is over) and
// BEFORE the IB write. Only THIS judged frame's BUILDING slice (gSpillFrame): its used dwords (n48_sp_used: the run's cursor,
// proven consistent) - none used gives the slice straight back; a frame that will not be written (not COMMIT / TRANSLATE / built)
// leaves it BUILDING for the next pass top to free (never stamped). Otherwise the used dwords are MM-written to the slice's VRAM
// (inside the row, inside the arena: checked) and READ BACK through the same window into a different buffer; any write failure
// or mismatch refuses the whole frame (gXdBuild.ok = 0: `live` is false, nothing is written, nothing stamped). NOINLINE: its
// locals stay off gfxsrc_commit_try's frame.
static uint32_t spill_mm_wr(void *, uint64_t vram, uint32_t *buf, uint32_t ndw) { return navi48_vram_write_mm(vram, buf, ndw) ? 1u : 0u; }
static uint32_t spill_mm_rd(void *, uint64_t vram, uint32_t *buf, uint32_t ndw) { return navi48_vram_read_mm(vram, buf, ndw) ? 1u : 0u; }
static __attribute__((noinline)) void gfxsrc_spill_flush(uint32_t arm, uint32_t verdict)
{
    const uint32_t s = gSpill.cur;
    if (s >= N48_SP_SLICES || gSpill.st[s] != N48_SP_BUILDING) return;
    if (gSpillFrame != gXdC.judged + 1u) { gSpillS.frameMismatch++; gXdBuild.ok = 0u; return; }
    const uint32_t used = n48_sp_used(&gSpill, s, &gUnitSpill, gSpillShadow);
    if (used == N48_SP_NONE) { gSpillS.badUsed++; gXdBuild.ok = 0u; return; }
    if (used == 0u) { if (n48_sp_release_unused(&gSpill)) gSpillS.released++; return; }
    if (!(arm == N48_SD_ARM_COMMIT && verdict == N48_XV_TRANSLATE && gXdBuild.ok)) { gSpillS.notLive++; return; }
    const uint64_t va = n48_sp_slice_va(&gSpill, s), vram = n48_sp_slice_vram(&gSpill, s);
    const uint64_t arenaLo = gRingMap.base + (uint64_t)XLAT12_RELOC_ARENA_OFF;
    if (!n48_sp_in_slice(&gSpill, s, va, used) || va - gRingMap.vaBase != vram - gRingMap.base ||
        vram < arenaLo || vram + 4ull * used > arenaLo + (uint64_t)XLAT12_RELOC_ARENA_BYTES) {
        gSpillS.outside++; gXdBuild.ok = 0u; return;
    }
    {   // fix pass SHOULD: the arena still holds the row where the arm reserved it, immediately before the write
        uint32_t offNow = 0u;
        if (!n48_reloc_find(&gReloc, N48_SP_KEY, gRingMap.vaBase, &offNow) || n48_reloc_va(gRingMap.vaBase, offNow) != gSpill.rowVa) {
            gSpillS.rowLost++; gXdBuild.ok = 0u; return;
        }
    }
    const uint32_t fw = n48_sp_flush(&gSpill, s, gSpillShadow, used, &spill_mm_wr, &spill_mm_rd, nullptr, gSpillBack);
    if (fw != 0u) {
        if (fw == 1u) gSpillS.writeFail++; else if (fw == 2u) gSpillS.mismatch++; else gSpillS.outside++;
        gSpillS.refused++; gXdBuild.ok = 0u; return;
    }
    // fix pass M2: every arena writer flushes HDP after its MM writes; a flush that cannot run refuses the frame
    if (!navi48_hdp_flush_now()) { gSpillS.writeFail++; gSpillS.refused++; gXdBuild.ok = 0u; return; }
    gSpillS.flushes++; gSpillS.flushDw += used;
    gSpill.frames++; gSpill.dwSum += used; if (used > gSpill.dwMax) gSpill.dwMax = used;
    if (gSpillS.lines < 16u && xd_cont_line(false)) {
        gSpillS.lines++;
        HWLOG("spill76: frame %llu slice %u VA %#llx (vram+%#llx): %u record dw MM-written and read back CLEAN, before the IB write",
              (unsigned long long)(gXdC.judged + 1u), s, (unsigned long long)va, (unsigned long long)vram, used);
    }
}
// build 0.0.522 (switch 76) — THE ROW, RESERVED AT THE COMMIT ARM (the `gfxneuter 4 | 1 << 8` verb's success branch, on the
// user-client thread like every other arena placement): ONE fixed row of N48_SP_ROW_BYTES from the root[511] relocation arena
// through gfx_reloc.h's own allocator (key N48_SP_KEY: the same key always gets the same offset within a carve), then the table is
// armed on it under gXdLock. Nothing is written to VRAM here (every used dword is written and read back before its frame's IB
// write). 76 OFF, or no ring region: nothing is reserved and the tier offers nothing for this arm. Returns 1 when armed.
static __attribute__((noinline)) uint32_t gfxsrc_spill_arm(void)
{
    if (!gSpillOn) return 0u;
    uint32_t off = 0u, fresh = 0u, armed = 0u;
    const uint32_t st = gRingMap.built && gRingMap.vaBase
        ? n48_reloc_place(&gReloc, gRingMap.vaBase, 1u, gRingMap.base, (gReloc.used ? gReloc.epoch : navi48_shadercache_epoch()), N48_SP_KEY,
                          N48_SP_ROW_BYTES, 0u, &off, &fresh)
        : (uint32_t)N48_RELOC_E_NOT_BUILT;
    if (st == N48_RELOC_OK) {
        const uint64_t rowVa = n48_reloc_va(gRingMap.vaBase, off);
        const uint64_t rowVram = gRingMap.base + (uint64_t)XLAT12_RELOC_ARENA_OFF + (uint64_t)off;
        if (gXdLock) IOLockLock(gXdLock);
        armed = n48_sp_arm(&gSpill, rowVa, rowVram, gRingMap.vaBase, gRingMap.base);
        if (gXdLock) IOLockUnlock(gXdLock);
    }
    if (armed) gSpillS.reserveOk++; else gSpillS.reserveFail++;
    HWLOG("spill76: ARM - %s: row of %u slices x %u dw (%u B) at arena +%#x -> VA %#llx (vram+%#llx); arena %u of %u B used, %u row(s)",
          armed ? "RESERVED" : n48_reloc_reason(st), N48_SP_SLICES, N48_SP_SLICE_DW, N48_SP_ROW_BYTES, off,
          (unsigned long long)(armed ? gSpill.rowVa : 0ull), (unsigned long long)(armed ? gSpill.rowVram : 0ull),
          gReloc.cursor, XLAT12_RELOC_ARENA_BYTES, gReloc.used);
    return armed;
}
static void spill_report_line(const char *how)
{
    uint32_t c[N48_SP_STATES];
    n48_sp_count(&gSpill, c);
    HWLOG(N48_SP_FMT, gSpillOn ? "ON" : "OFF (default)", how, (unsigned long long)gSpill.rowVa, (unsigned long long)gSpill.rowVram,
          gSpill.armed ? "armed" : "not armed", c[N48_SP_FREE], c[N48_SP_BUILDING], c[N48_SP_INFLIGHT], c[N48_SP_QUARANTINE],
          c[N48_SP_LEAKED], (unsigned long long)gSpill.arms, (unsigned long long)gSpill.takes, (unsigned long long)gSpill.noFree,
          (unsigned long long)gSpill.frames, (unsigned long long)gSpill.dwSum, gSpill.dwMax, (unsigned long long)gSpill.tagged,
          (unsigned long long)gSpill.leaked, (unsigned long long)gSpill.unstamped, (unsigned long long)gSpill.freedRetired,
          (unsigned long long)gSpill.freedNoped, (unsigned long long)gSpill.freedKs,
          (unsigned long long)gSpill.quarantined, (unsigned long long)gSpill.unquarantined, (unsigned long long)gSpill.empties);
    HWLOG("spill76: passes %llu offered %llu flushes %llu (%llu dw) released-unused %llu not-live %llu; REFUSED %llu (write/read "
          "fail %llu, mismatch %llu, bad cursor %llu, outside the row %llu, frame mismatch %llu); reserve ok %llu failed %llu; "
          "disarms %llu row lost %llu",
          (unsigned long long)gSpillS.passes, (unsigned long long)gSpillS.offered, (unsigned long long)gSpillS.flushes,
          (unsigned long long)gSpillS.flushDw, (unsigned long long)gSpillS.released, (unsigned long long)gSpillS.notLive,
          (unsigned long long)(gSpillS.refused + gSpillS.badUsed + gSpillS.outside + gSpillS.frameMismatch),
          (unsigned long long)gSpillS.writeFail, (unsigned long long)gSpillS.mismatch, (unsigned long long)gSpillS.badUsed,
          (unsigned long long)gSpillS.outside, (unsigned long long)gSpillS.frameMismatch, (unsigned long long)gSpillS.reserveOk,
          (unsigned long long)gSpillS.reserveFail, (unsigned long long)gSpillS.disarms, (unsigned long long)gSpillS.rowLost);
}
// =====================================================================================================================
// 0.0.387 ( ->, run arm14) — THE IDLE-TIME RING WRITE. `accel gfxneuter 26 | 1 << 8`.
// =====================================================================================================================
// WHY IT IS AN IMMEDIATE ACTION VERB AND NOT AN ARMED ONE-SHOT. The brief offered both. An armed one-shot ("at the
// first proven-idle observation after this, program them") needs a SITE that runs inside the window's recipe
// opens - after `wskill` and before WindowServer is back. Every per-frame site this kext owns is driven by an Apple
// SUBMISSION: gfxsrc_decide_frame, gfxsrc_commit_try, hook_gfxWriteTail, the render drain. A submission arriving is
// exactly the condition that makes the pipeline NOT idle, so an armed one-shot would either never be evaluated in
// that window or be evaluated at the one moment it must refuse. The verb, by contrast, IS the observation: the idle
// witnesses are read and the registers written on the same thread, microseconds apart, with nothing in between - and
// it costs the armed path NOTHING, not even a volatile load, because there is no call site on it at all. That also
// discharges's reviewer item (2) for free: this instrument cannot perturb the frame it is measuring, because it
// does not run while a frame exists.
//
// ONE WRITE PER BOOT. says "once from the kext by MMIO while the CP is provably idle", and that is enforced
// by `gRi.done`, set only on a successful write. A REFUSAL LATCHES NOTHING, so the operator may list the verb twice
// back to back and a first refusal costs only two log lines. `26 | 2 << 8` LOCKS the boot out entirely.
//
// WHAT COULD INTERLEAVE, HONESTLY. GRBM_GFX_INDEX is a single global select. We force it to broadcast and restore
// what we read. Nothing in this tree writes it (gfx_v12_0.cpp's probe READS it at both segments and that is the only
// mention), so the only other writer that can exist is Apple's own driver doing a per-SE read sequence
// (select SE -> read -> restore). If one of those interleaves with our window it reads the wrong SE's copy, and our
// restore puts back a selection its own sequence had already replaced. The window is as short as the code allows -
// ONE write, six writes, six reads, one read, one write back, with no lock taken, nothing allocated and nothing
// logged inside it - and it is only ever entered at a moment we have just proven the pipeline empty, which is the
// moment Apple is least likely to be walking shader engines. It is not zero risk and this comment is the disclosure.
//
// 0.0.388 — THE SECOND RULE. arm14 refused all four asks on the GUI_ACTIVE clause while
//'s own criterion (RPTR == WPTR) was met and GE_BUSY/SPI_BUSY - the two units H2 is about - were CLEAR.
// `26 | 3 << 8` selects gfx_ringidle.h's GE/SPI rule instead: same seven dwords, same force/restore, same
// read-back, same ONE WRITE PER BOOT (`gRi.done` is shared, so the two rules cannot spend two writes), same
// all-ones refusal - only the idle predicate differs. `26 | 1 << 8` keeps arm14's rule exactly. Counters are
// PER RULE so a boot that throws both is readable.
static struct {
    n48_ri_counts perRule[N48_RI_RULE_SLOTS];
    uint32_t done, locked, lastWhy;
    uint32_t idxBefore, idxInWindow, idxRestored;
    uint32_t grbm, rptr0, wptr0, rptr1, wptr1;
    uint32_t want[N48_RI_REGS], got[N48_RI_REGS], bad, firstBad;
    uint64_t ringVa;
} gRi {};
static_assert(N48_RI_RULE_SLOTS == 2u, "the report line prints exactly two rule columns");

// The ring offsets this instrument writes MUST be the ones d_rings adds; gfx_ringidle.h keeps its own copies so it
// stays dependency-free, and these two lines are what stop the copies drifting. The host test asserts the same pair
// against xlat12_ib.h directly.
static_assert(N48_RI_POS_OFF  == (uint32_t)XLAT12_GE_RING_POS_OFF,  "gfx_ringidle.h's POS offset must be xlat12_ib.h's");
static_assert(N48_RI_PRIM_OFF == (uint32_t)XLAT12_GE_RING_PRIM_OFF, "gfx_ringidle.h's PRIM offset must be xlat12_ib.h's");
// GC BASE_IDX 1's MMIO dword base, the half of the byte<->dword mapping that is a property of THIS card rather than
// of the vendor header. kRegGrbmGfxCntl is regGRBM_GFX_CNTL (0x0900, BASE_IDX 1) already resolved in this file.
static_assert(kRegGrbmGfxCntl == N48_RI_GC1_BASE + 0x0900u, "GC base[1] must be 0xA000 for the uconfig byte mapping");
static_assert(kRegCpRb0Rptr   == 0x1260u + 0x0f60u,         "GC base[0] must be 0x1260 (regCP_RB0_RPTR 0x0f60)");

static void ri_report_line(const char *how) {
    const n48_ri_counts &f = gRi.perRule[n48_ri_rule_slot(N48_RI_RULE_FULL)];
    const n48_ri_counts &g = gRi.perRule[n48_ri_rule_slot(N48_RI_RULE_GESPI)];
    HWLOG(N48_RI_FMT_REPORT, N48_RI_REGS, how,
          n48_ri_rule_short(N48_RI_RULE_FULL),  f.asks, f.refusals, f.writes,
          n48_ri_rule_short(N48_RI_RULE_GESPI), g.asks, g.refusals, g.writes,
          n48_ri_reason_name(gRi.lastWhy), gRi.locked, (unsigned long long)gRi.ringVa);
}

// Returns 1 if the six registers were written, 0 otherwise. READS AND WRITES REGISTERS AND NOTHING ELSE: no page, no
// IB, no VRAM, no page-table entry, no fault status, no root[511], no flight ring, no class-A dump state.
static uint32_t ri_program_rings(uint32_t rule) {
    n48_ri_obs o {};
    o.ask    = 1u;      // reaching this function IS the ask; an unknown `rule` refuses below as BAD_RULE, not silently
    o.rule   = rule;
    o.locked = gRi.locked;
    o.done   = gRi.done;
    const uint32_t gc0 = navi48_gc_base(), gc1 = navi48_gc_base_seg(1);
    o.haveGc0 = gc0 ? 1u : 0u;
    o.haveGc1 = gc1 ? 1u : 0u;
    o.ringVa  = gXdRing.ring_va;         // the SAME value gfxsrc_policy hands the translator, never a second derivation
    // The three witnesses, read ONCE, before anything is written, and never re-read for the decision.
    o.gfxIndex = gc1 ? navi48_reg_read32(gc1 + N48_RI_GFX_INDEX_OFF)   : 0xFFFFFFFFu;
    o.grbm     = gc0 ? navi48_reg_read32(gc0 + N48_RI_GRBM_STATUS_OFF) : 0xFFFFFFFFu;
    o.rptr     = navi48_reg_read32(kRegCpRb0Rptr);
    o.wptr     = navi48_reg_read32(kRegCpRb0Wptr);

    gRi.ringVa = o.ringVa; gRi.idxBefore = o.gfxIndex; gRi.grbm = o.grbm;
    gRi.rptr0  = o.rptr;   gRi.wptr0 = o.wptr;
    uint32_t why = n48_ri_eval(&o);

    uint32_t n = 0;
    const struct n48_ri_reg *t = n48_ri_reg_table(&n);
    // TWO TABLE GUARDS, both unreachable by construction and both checked anyway, because the alternative to a
    // refusal here is an MMIO write to a register nobody named. (1) `gc1` is the only base this function writes
    // through, so every row must be BASE_IDX 1. (2) the read-back log names all six rows by fixed index, so the
    // table must have exactly N48_RI_REGS of them. The host test asserts both facts directly.
    uint32_t tableBad = (n != N48_RI_REGS) ? 1u : 0u;
    for (uint32_t i = 0; i < n && i < N48_RI_REGS; i++) if (t[i].seg != 1u) tableBad = 1u;
    if (tableBad) {
        why = N48_RI_TABLE_BAD;     // fail-closed: a bad table refuses whatever the ladder said
        HWLOG("ringidle: the register table is not the one this code was written for (%u row(s), want %u, or a row "
              "that is not GC BASE_IDX 1). NOTHING WILL BE WRITTEN.", n, N48_RI_REGS);
    }
    gRi.lastWhy = why;
    // ONE count per ask, in the asked rule's own column, and exactly one of writes/refusals moves.
    n48_ri_count(gRi.perRule, rule, why);
    const n48_ri_counts &rc = gRi.perRule[n48_ri_rule_slot(rule)];

    HWLOG(N48_RI_FMT_ATTEMPT, rc.asks, n48_ri_verb(rule), gc0, gc1, (unsigned long long)o.ringVa, o.gfxIndex, o.grbm,
          (o.grbm & N48_RI_GUI_ACTIVE) ? 1u : 0u, (o.grbm & N48_RI_CP_BUSY_BIT) ? 1u : 0u,
          (o.grbm & N48_RI_GE_BUSY_BIT) ? 1u : 0u, (o.grbm & N48_RI_SPI_BUSY_BIT) ? 1u : 0u,
          o.rptr, o.wptr, n48_ri_rule_name(rule), n48_ri_reason_name(why));

    if (why != N48_RI_OK) {
        HWLOG(N48_RI_FMT_REFUSED, n48_ri_rule_name(rule), n48_ri_reason_name(why), rc.asks, rc.refusals, rc.writes,
              n48_ri_verb(rule));
        return 0u;
    }

    n48_ri_values(o.ringVa, gRi.want, N48_RI_REGS);
    // ---- THE FORCED WINDOW OPENS. Nothing between these two comments allocates, locks, logs or sleeps. ----
    navi48_reg_write32(gc1 + N48_RI_GFX_INDEX_OFF, N48_RI_BROADCAST_ALL);
    for (uint32_t i = 0; i < n; i++) navi48_reg_write32(gc1 + t[i].off, gRi.want[i]);
    for (uint32_t i = 0; i < n; i++) gRi.got[i] = navi48_reg_read32(gc1 + t[i].off);
    gRi.idxInWindow = navi48_reg_read32(gc1 + N48_RI_GFX_INDEX_OFF);
    navi48_reg_write32(gc1 + N48_RI_GFX_INDEX_OFF, o.gfxIndex);
    // ---- THE FORCED WINDOW IS CLOSED: the index is back to the value read above. ----
    gRi.idxRestored = navi48_reg_read32(gc1 + N48_RI_GFX_INDEX_OFF);
    gRi.rptr1 = navi48_reg_read32(kRegCpRb0Rptr);
    gRi.wptr1 = navi48_reg_read32(kRegCpRb0Wptr);
    gRi.bad   = n48_ri_verify(gRi.want, gRi.got, n, &gRi.firstBad);
    gRi.done = 1u;      // SHARED BY BOTH RULES: whichever rule wrote, no second write can happen this boot

    HWLOG(N48_RI_FMT_WROTE, n, n48_ri_rule_name(rule), gRi.idxBefore, N48_RI_BROADCAST_ALL, gRi.idxInWindow, gRi.idxRestored,
          t[0].shortName, gRi.want[0], gRi.got[0], t[1].shortName, gRi.want[1], gRi.got[1],
          t[2].shortName, gRi.want[2], gRi.got[2], t[3].shortName, gRi.want[3], gRi.got[3],
          t[4].shortName, gRi.want[4], gRi.got[4], t[5].shortName, gRi.want[5], gRi.got[5],
          gRi.bad, gRi.firstBad, gRi.rptr0, gRi.rptr1, gRi.wptr0, gRi.wptr1);
    return 1u;
}

// D2 (D4-PRIME-FIXES.md item 2) — the resolver gfx_cp_build.h's n48_cp_d4_judge calls through, so that
// pure function never needs to know GfxcVm's own layout. Mirrors gfxc_page exactly; `page`'s isSys is not read by
// n48_cp_d4_judge (the inline code it replaces never used it either - captured and discarded, both places).
static int n48_cp_d4_resolve_adapter(void *ctx, uint64_t va, uint64_t *page)
{
    const GfxcVm *vm = static_cast<const GfxcVm *>(ctx);
    uint64_t pageBase = 0ull; bool isSys = false;
    if (!vm || !gfxc_page(*vm, va, pageBase, isSys)) return 0;
    if (page) *page = pageBase;
    return 1;
}

// 0.0.390 — THE RULE'S ONE EVALUATION PER JUDGED FRAME, run immediately before the dependency world is
// gathered so the gather carries this frame's own answer and never a previous frame's. It completes the consumer the
// policy captured: R2's and R3's page resolutions, through THE SAME vm the frame is being judged under and THE SAME
// walker (gfxc_page) the colour-target rows already went through. READ-ONLY - it walks page tables and writes nothing.
// OFF, or on a frame the policy never enumerated, it sets `enumerated` 0 and the world falls through to 0.0.389's rung.
static void gfxsrc_cprov_eval(const GfxcVm &vm)
{
    // D5 (D4-PRIME-FIXES.md item 5,  (B)) — THE STALE ENUMERATED FLAG, FIXED. Called FIRST, before even
    // `gXp`'s own reset below, so no path through this function (including the `!gXpOn` early return two lines down)
    // can leave a previous frame's D4' answer in place for gfx_dep.h's N48_DEP_ID_CPROV identity to read.
    n48_cp_d4_frame_begin(&gXpD4.st);
    gXp.lastEnum = 0u; gXp.lastClause = 0u; gXp.lastUnproven = 0ull; gXp.lastStale = 0ull;
    gXp.lastRowsFree = 0u;   // build 0.0.541 item 6: set below only by an evaluator that reads no witness row
    gXp.lastUnknown = n48_cp_unknown(&gXpRing);
    // 0.0.395: the R5′ answer is ALWAYS taken (an instrument, and the value the new switch reads); the old U above is
    // what 0.0.394's decision reads while 30 is OFF.
    gXp.lastR5 = n48_r5_unknown(&gR5Ring);
    gXp.lastScopeSeq = gXpScopeSeq;
    if (!gXpOn) return;
    gXp.asks++;
    // A list from ANOTHER judged frame is not this frame's list. gXpInFrame is stamped by the policy capture.
    static n48_cp_consumer cc;
    cc = n48_cp_consumer {};
    // 0.0.421 (MIB-COMMIT H4): THE UNION, NOT THE LAST SEGMENT. gXpAcc holds every segment's inputs the policy merged
    // (gfx_cp_build.h's n48_cp_merge_consumer); on a one-segment frame it is field-for-field gXpIn, so the verdict is
    // 0.0.420's. The freshness guard is unchanged: a frame the policy never enumerated leaves gXpInFrame stale and cc
    // zero, which refuses at N48_CP_NOT_ENUM.
    if (gXpInFrame == gXdC.judged + 1u) cc = gXpAcc;
    gR5Tail.n = 0u;
    if (cc.enumerated == 1u && vm.ok) {
        for (uint32_t q = 0; q < cc.n && q < N48_CP_IN_MAX; q++) {
            uint64_t page = 0ull; bool sys = false;
            cc.resolved[q] = gfxc_page(vm, cc.va[q] & ~0xfffull, page, sys) ? 1u : 0u;
            // arm21 line 4 reads these; they are the SAME answers the rule was handed.
            gR5Tail.page[q] = cc.resolved[q] ? page : 0ull; gR5Tail.va[q] = cc.va[q];
            gR5Tail.proven[q] = cc.proven[q]; gR5Tail.n = q + 1u;
        }
        for (uint32_t q = 0; q < cc.nptr && q < N48_CP_PTR_MAX; q++) {
            uint64_t page = 0ull; bool sys = false;
            cc.ptr_resolved[q] = gfxc_page(vm, cc.ptr[q] & ~0xfffull, page, sys) ? 1u : 0u;
            // 0.0.395: the physical page the new R3 asks the hazard set about. Kept whether or not R3 is reached.
            cc.ptr_page[q] = cc.ptr_resolved[q] ? page : 0ull;
        }
    } else if (cc.enumerated == 1u) {
        cc.over = 1u;       /* no usable page table: nothing below could be resolved, so the list is not provable */
    }
    // R1 (an internal design note Q2, item C) — THE R4 DISCHARGE. ENFORCE has independently proven, over the SAME
    // final candidate, that every live wait/write destination is safe (n48_md_judge answered CLEAN, which includes
    // its own COUNT clause that the scan's counts equal these same r4 sums) - so R4's own wait/write refusal is
    // redundant for THIS frame and is discharged. SHADOW and OFF never touch R4 (gMdMode != ENFORCE leaves this
    // dead); cc.waits/memwrites are otherwise exactly gfx_cp_build.h's own read of the translator's r4 sums.
    if (cc.enumerated == 1u && gMdMode == N48_MD_MODE_ENFORCE && gXdBuild.md_ok) { cc.waits = 0u; cc.memwrites = 0u; }
    uint64_t unproven = 0ull, stale = 0ull;
    // 0.0.395 (R5-REDESIGN.md v2 "Switch and identity"): ONLY 30 DECIDES WHICH RULE IS ASKED. 30 OFF -> 0.0.394's
    // VA-keyed n48_cp_eval, byte for byte. 30 ON -> the physical-keyed n48_cp_eval_hz. The clause TALLY follows the same
    // switch, which is what keeps it 0.0.394's while the new switch is off.
    // 0.0.406: an INPUT-FREE consumer (switch 33, built in gfxsrc_policy) is judged by R3's hazard
    // question and nothing else - n48_cp_eval_fill_hz - WHATEVER switch 30 does, because that is the whole of's rule
    // for the fill. With switch 33 off no consumer ever carries `input_free`, so this branch is never taken and the line
    // below is exactly the two-way choice above.
    // D4-PRIME-FIXES.md item 1 (D4-1),  — D4' IS NO LONGER A FALLBACK FOR AN UN-ENUMERATED TABLE-ABI
    // CONSUMER ONLY: with `d4` latched ON for this pass, it JUDGES THE FRAME - the union gfxsrc_policy merges every
    // segment into now (with or without `in_abi`), through D2's `n48_cp_d4_judge` (gfx_cp_build.h). `cc`/`gXpAcc`
    // are still built and resolved above (bookkeeping unchanged - other readers, e.g. `gR5Tail`, still see them),
    // they are simply not what decides the clause when `d4` is on. With `d4` OFF this is exactly 0.0.438's two-way
    // choice, byte for byte (the OFF-identity pin).
    // D8 (D4-PRIME-FIXES.md item 8,  (B)): the LATCHED per-pass reading (gXpD4Frame, gfxsrc_policy's own
    // top), not a fresh `gD4On` read here - gfxsrc_policy's OWN decision for this frame is what this branch must
    // agree with, not whatever the switch happens to read at THIS later instant.
    uint32_t clause;
    bool usedD4 = false;
    uint32_t rowsFree = 0u;   // build 0.0.541 item 6: 1 for the three evaluators that never read gXdDepArm's rows
    const uint64_t *r3p = cc.ptr, *r3pg = cc.ptr_page;   // build 0.0.550 (log-only): the pointer list R3 asked
    uint32_t r3n = cc.nptr < N48_CP_PTR_MAX ? cc.nptr : N48_CP_PTR_MAX, r3hz = 1u;
    if (cc.input_free) {
        clause = n48_cp_eval_fill_hz(&cc, &gR5Ring, &unproven, &stale);
        rowsFree = 1u;   // takes no witness at all
    } else if (gXpD4Frame.d4 && gXpD4Frame.judged == gXdC.judged + 1u) {
        static n48_cp_consumer_d4 ccD4;
        // D4-PRIME-FIXES.md item 1 (D4-1) — a frame the policy never built ANY D4' union for this pass (every
        // segment cg-refused with none reaching the merge, or none at all) reads a FRESH, zeroed union: enumerated
        // 0, which n48_cp_d4_judge's own NOT_ENUM/LIST_OVER routing (below) treats exactly like a declined one.
        ccD4 = (gXpInFrameD4 == gXdC.judged + 1u) ? gXpAccD4 : n48_cp_consumer_d4 {};
        // D2 — `hasTableSeg` is the table-ABI branch's OWN freshness stamp (gXpInFrame), read here as PLAIN DATA:
        // at least one segment this frame took the table-ABI path, whatever the D4' union itself answers.
        const uint32_t hasTableSeg = (gXpInFrame == gXdC.judged + 1u) ? 1u : 0u;
        // D8 — THE TIMER STARTS BEFORE THE WALKS: n48_cp_d4_judge now does the walks itself (0.0.440 timed only the
        // eval call, so the walk cost never landed inside `evalUs`), so a caller timing ONE call to it times both.
        uint64_t dT0 = 0ull, dT1 = 0ull;
        clock_get_uptime(&dT0);
        uint32_t enumForRung = 0u;
        clause = n48_cp_d4_judge(&ccD4, hasTableSeg, vm.ok ? 1u : 0u, (void *)&vm, &n48_cp_d4_resolve_adapter,
                                 &gXpRing, &gXdDepArm, &gR5Ring,
                                 (gMdMode == N48_MD_MODE_ENFORCE) ? 1u : 0u, gXdBuild.md_ok,
                                 &unproven, &stale, &enumForRung, gXpD4Frame.fold);
        clock_get_uptime(&dT1);
        gXpD4.evalUs += n48_pol_ns(dT0, dT1) / 1000ull;   // D4-PRIME item J: the dep-rung timer
        gXpD4.asks++;
        gXpD4.st.lastEnum = enumForRung;
        gXpD4.st.lastClause = clause;
        gXpD4.st.lastUnproven = unproven;
        if (clause < N48_CP_REASONS) gXpD4.clause[clause]++;
        if (gXpD4.st.lastEnum) gXpD4.enumerated++;
        // build 0.0.494: switch 61's two tallies, from THIS frame's own fold count (fresh under gXpInFrameD4 only).
        {
            const uint32_t foldN = (gXpD4Frame.fold && gXpInFrameD4 == gXdC.judged + 1u) ? gXpD4FoldN : 0u;
            gXpD4.foldDup += foldN;
            if (foldN && ccD4.enumerated == 1u && !ccD4.over && ccD4.n + foldN > N48_CP_D4_IN_MAX) gXpD4.foldCompleted++;
        }
        usedD4 = true;
        rowsFree = 1u;   // n48_cp_d4_judge -> n48_cp_eval_hz_d4: `wt` is only null-checked
        r3p = ccD4.ptr; r3pg = ccD4.ptr_page; r3n = ccD4.nptr < N48_CP_D4_PTR_MAX ? ccD4.nptr : N48_CP_D4_PTR_MAX;   // 0.0.550
        // D4-PRIME item J: the capped per-frame `d4f:` line, at most the first 16 frames per boot.
        if (gXpD4.frameLines < 16ull) {
            gXpD4.frameLines++;
            // build 0.0.523 (item 12(b)): + the segment-refused attribution (decision-inert; gfx_copyguard.h N48_CG_D4F_FMT)
            const bool ovf = gXpD4Over.frame == gXdC.judged + 1u;
            HWLOG(N48_CG_D4F_FMT,
                  (unsigned long long)(gXdC.judged + 1u), ccD4.n, ccD4.nptr, ccD4.over, ccD4.waits, ccD4.memwrites,
                  n48_cp_reason_name(clause), (unsigned long long)unproven,
                  (ovf && gXpD4Over.cg) ? n48_cg_reason_name(gXpD4Over.cgFirst) : "-", ovf ? gXpD4Over.cg : 0u,
                  ovf ? gXpD4Over.cgFirstSeg : 0u, ovf ? gXpD4Over.xl : 0u, ovf ? gXpD4Over.other : 0u);
        }
    } else {
        const uint32_t hz = gR5On ? 1u : 0u;   // build 0.0.541 item 6: ONE reading picks the rule and says whether it reads rows
        clause = hz ? n48_cp_eval_hz(&cc, &gXpRing, &gXdDepArm, &gR5Ring, &unproven, &stale)
                    : n48_cp_eval(&cc, &gXpRing, &gXdDepArm, &unproven, &stale);
        rowsFree = hz;   // n48_cp_eval_hz only null-checks `wt`; n48_cp_eval reads the rows (n48_cp_in_witness)
        r3hz = hz;       // build 0.0.550: the VA-keyed rule's R3 is not the hazard set's; no hit line for it
    }
    if (clause == N48_CP_R3_MEMDST && r3hz) r3_hit_note(r3p, r3pg, r3n);   // build 0.0.550: log-only, every mode
    gXp.lastRowsFree = rowsFree;
    gXp.lastEnum = usedD4 ? gXpD4.st.lastEnum : ((cc.enumerated == 1u) ? 1u : 0u);
    gXp.lastClause = clause;
    gXp.lastUnproven = unproven;
    gXp.lastStale = stale;
    if (clause < N48_CP_REASONS) gXp.clause[clause]++;
    if (gXp.lastEnum) gXp.enumerated++;
}

// M3 (0.0.462 review) — THE CONTINUOUS SUMMARY, ONE DEFINITION, TWO CALL SITES (the per-commit periodic trigger
// inside gfxsrc_commit_try, below, and xd_shot_finish's own "at the stop" print). Reads `gXdContLog`/`gGn`/`gKsD`/
// `gXdLed`/`gKsRing` exactly as 0.0.461's single inline copy did; printing nothing and touching nothing when
// `gXdShot.cont` is 0 (inert for a one-shot, and a no-op if called with no continuous arm ever having run).
static void xd_cont_print_summary(bool contArm)
{
    if (!contArm) return;
    const uint64_t exemptRefusedTotal =
        gGn.exemptRefused[N48_GFXN_EX_NOT_ARMED] + gGn.exemptRefused[N48_GFXN_EX_GATE] +
        gGn.exemptRefused[N48_GFXN_EX_USED] + gGn.exemptRefused[N48_GFXN_EX_NIB] +
        gGn.exemptRefused[N48_GFXN_EX_THREAD] + gGn.exemptRefused[N48_GFXN_EX_WALK] +
        gGn.exemptRefused[N48_GFXN_EX_FRAME] + gGn.exemptRefused[N48_GFXN_EX_POSITION] +
        gGn.exemptRefused[N48_GFXN_EX_IDENTITY] + gGn.exemptRefused[N48_GFXN_EX_BASE] +
        gGn.exemptRefused[N48_GFXN_EX_HEAPGEN];   // build 0.0.495
    const uint64_t eopMean = gXdContLog.eopCount ? (gXdContLog.eopSumUs / gXdContLog.eopCount) : 0ull;
    HWLOG(N48_CM_CONT_SUMMARY_FMT, gXdContLog.commits, (unsigned long long)gXdContLog.ksWritten,
          (unsigned long long)gXdContLog.ksNoOp, (unsigned long long)gXdContLog.ksRefused,
          (unsigned long long)gXdContLog.walkBitsOk, (unsigned long long)gXdContLog.fencePlaced,
          (unsigned long long)gXdContLog.fenceOurs, (unsigned long long)gXdContLog.fenceLate);
    HWLOG(N48_CM_CONT_SUMMARY2_FMT, (unsigned long long)gXdContLog.eopMaxUs, (unsigned long long)eopMean,
          (unsigned long long)gGn.exempted, (unsigned long long)exemptRefusedTotal,
          (unsigned long long)gKsRing.outOfOrder, gXdContLog.ringOccMax,
          (unsigned long long)gKsD.deferrals, (unsigned long long)gXdLed.unfeedRemoved,
          (unsigned long long)(gXdContLog.suppressed + gXdContLog.refusalSuppressed),
          (unsigned long long)gXdContLog.refusalSuppressed);
}

// build 0.0.540 item 6(c) (switch 96 ON only): a frame that is NOT live, noted with the FIRST failing clause of the `live` line
// below (gfx_late540.h n48_lt_live_first, in that line's order) beside the gate's own answer. Logging only: every argument is a value.
static __attribute__((noinline)) void lt_gate_note(uint32_t clause, uint32_t verdict, uint32_t reason, uint32_t detail)
{
    if (clause < N48_LT_CLAUSES) gLtClause[clause]++;
    gLtGate.valid = clause != N48_LT_NOT_ARMED ? 1u : 0u;   // a DECIDE-level frame is counted, never printed
    gLtGate.clause = clause; gLtGate.verdict = verdict; gLtGate.reason = reason; gLtGate.detail = detail;
}
// build 0.0.540 item 6(c)/(d) (switch 96 ON only), from gfxsrc_decide_frame after the gate answered: the noted gate line and, for a
// segment-policy verdict, the first refused segment - each with the frame's IB-length signature, capped (gfx_late540.h n48_lt_cap_take).
static __attribute__((noinline)) void lt_frame_lines(const n48_xv_frame *f, uint64_t frame, uint32_t verdict)
{
    n48_lt_sig sg {};
    sg.nib = f->nib <= N48_LT_MAX_IBS ? f->nib : N48_LT_MAX_IBS;
    for (uint32_t k = 0; k < sg.nib; k++) sg.len[k] = f->ib[k].len;
    char sig[64];
    (void)n48_lt_sig_str(&sg, sig, sizeof sig);
    if (gLtGate.valid) {
        gLtGate.valid = 0u;
        if (n48_lt_cap_take(&gLtGateLines, frame))
            HWLOG(N48_LT_GATE_FMT, (unsigned long long)frame, sig, n48_lt_clause_name(gLtGate.clause), gLtGate.verdict,
                  n48_cm_reason_name(gLtGate.reason), gLtGate.detail, gLtGateLines.early, gLtGateLines.late);
    }
    if (verdict != N48_XV_SEG_POLICY) return;
    gLtSegFrames++;
    uint32_t s = 0u;
    while (s < f->nseg && s < N48_XV_MAX_SEGS && !f->seg_status[s]) s++;
    if (s >= f->nseg || s >= N48_XV_MAX_SEGS || !n48_lt_cap_take(&gLtSegLines, frame)) return;
    const n48_cm_seg &g = gXdBuild.seg[s];
    const uint32_t hd = (s < gXdBuild.nseg && g.head < gXdBuild.n && g.head < kXdIbDwords && gXdIb) ? gXdIb[g.head] : 0u;
    HWLOG(N48_LT_SEG_FMT, (unsigned long long)frame, sig, s, f->nseg, f->seg_status[s], f->seg_detail[s], g.head, hd, g.start, g.end,
          gLtSegLines.early, gLtSegLines.late);
}
// build 0.0.548: 0.0.547's build inlined gfxsrc_commit_try into its one caller (gfxsrc_decide_frame, frame 0x9f8, no separate
// commit_try frame); the learner's two calls tipped the inliner over its threshold (decide 0x6b8 + an out-of-line commit_try 0x6c8,
// +0x388 on the deepest path). This declaration pins 0.0.547's shape: one frame on Apple's submit path, as before.
__attribute__((always_inline)) static inline uint32_t gfxsrc_commit_try(const GfxcVm &vm, const uint8_t *info, uint64_t va, uint32_t n,
                                                                        uint32_t nib, uint32_t arm, uint32_t verdict, uint32_t stamp,
                                                                        uint64_t tgtVa);
static uint32_t gfxsrc_commit_try(const GfxcVm &vm, const uint8_t *info, uint64_t va, uint32_t n, uint32_t nib,
                                  uint32_t arm, uint32_t verdict, uint32_t stamp, uint64_t tgtVa) {
    Navi48MmTakerScope mmTaker(N48_MMT_COMMIT);   // build 0.0.514 A3: the commit's gVramMmLock holds (read-only instrument)
    // static, not stack: an n48_cm_frame is ~700 bytes and this runs deep in Apple's submit path, under gXdLock - the same
    // reason gfxsrc_decide_frame keeps its n48_xv_frame and its probe static.
    static n48_cm_frame c;
    c = n48_cm_frame {};
    c.arm = arm;
    c.verdict = verdict;
    c.buffers_ok = (gXdNew && gXdBack) ? 1u : 0u;
    c.nib = nib;
    c.n = n;
    c.cap = kXdIbDwords;
    // 0.0.426 (MIB-COMMIT B5/B6/B7): THE PER-IB FRAME. `gXdBuild.mib` is THIS frame's value (the gather set it; every path
    // that skips the policy cleared it). OFF it is 0 and nothing below this block is read, so the gate/rewrite/token are
    // 0.0.425's. ON `c.n` is the concatenation's total length (sum of the declared IB lengths), which is what LEN requires.
    const uint32_t mib = gXdBuild.mib ? 1u : 0u;
    uint32_t nTotal = n;
    c.mib = mib;
    if (mib) {
        uint32_t total = 0u;
        for (uint32_t k = 0; k < nib && k < N48_XV_MAX_IBS; k++) {
            c.ib_n[k] = gXdBuild.ib_n[k];
            c.ib_nseg[k] = gXdBuild.ib_nseg[k];
            total += c.ib_n[k];
        }
        c.n = total; nTotal = total;
    }
    // build 0.0.456 item 1 - the gate's MIB-REQUIRED rung reads `c.mib`/`c.nib` above,
    // already gathered; this is the one flag it additionally needs. OFF (the default) it is 0 and the rung is
    // unreachable. `asks` counts every frame the gate saw with the switch ON, for the report line's parity with
    // 48/49/52's own scoreboards.
    c.mib_req_switch = gMibReqOn ? 1u : 0u;
    if (c.mib_req_switch) gMibReqS.asks++;
    c.nseg = gXdBuild.nseg;
    for (uint32_t k = 0; k < N48_XV_MAX_SEGS && k < gXdBuild.nseg; k++) c.seg[k] = gXdBuild.seg[k];
    c.lead_mask = gXdBuild.leadMask;   // build 0.0.505 (switch 69, CROSS-IB C3): the stage's own leads; 0 OFF
    // 0.0.369: WHICH recogniser found those segments, and - for HEADLESS only - the three observations
    // gfxsrc_policy made while it did. Carried, never re-derived here: a gate that recomputed its own evidence would be
    // judging itself. gXdBuild clears all four on every frame, so a frame the policy never ran for arrives as UNSET and
    // refuses at N48_CM_SEG_KIND.
    c.seg_kind = gXdBuild.kind;
    c.hl_ib_segments = gXdBuild.hlIbSegments;
    c.hl_ok = gXdBuild.hlOk;
    c.hl_total = gXdBuild.hlTotal;
    // 0.0.401 (a item 3,b) — THE IDENTITY LUT'S THREE FLAGS. Read at THIS instant, from the same globals
    // the policy wrote, and passed to the gate as data. With switch 32 OFF `lut_switch` is 0 and the gate's appended rung
    // is unreachable; `lut_plane` is only ever set by the policy while the switch is on. Nothing here decides anything.
    c.lut_switch = gLutOn ? 1u : 0u;
    c.lut_plane  = gXdBuild.lutPlane;
    c.lut_ready  = gLutReady ? 1u : 0u;
    // build 0.0.550 (switch 107 ON only): a GPUPass plane frame with no LUT learned reaches the rung as LUT-NOT-READY.
    if (lr107_mode() == N48_LR_ON) lr107_gate(c.lut_switch, &c.lut_plane, &c.lut_ready);
    // 0.0.353 — X9, AND IT IS SAMPLED BEFORE THE WRITE ON PURPOSE. n48_cm_gate runs AFTER gfxc_write_sys, so a
    // rung in the gate alone would judge a rewrite that had already destroyed Apple's bytes at that VA. The dependency is the
    // one condition that is true of the whole boot rather than of this frame, so it can be - and must be - answered first.
    // It is written into `c` as well, so the refusal ends up in the data and in the rehearsal's probe, not only in a branch.
    static n48_dep_world dw;
    static n48_dep_src ds;   // under gXdLock, like everything else in this function
    gfxsrc_cprov_eval(vm);   // 0.0.390: THIS frame's own answer, before the gather that carries it
    gfxsrc_dep_world(dw, 1u, &gXdMono, ds);
    c.dep_ok = n48_dep_ok(&dw);
    // R1 (an internal design note Q2) — the gate's OWN redundant second check (n48_cm_gate's md_switch/md_ok),
    // mirroring dep_ok exactly. gXdBuild.md_ok is THIS frame's own n48_md_judge answer, written by gfxsrc_policy;
    // md_switch is 1 only under ENFORCE, so SHADOW/OFF leave the rung unreachable.
    c.md_switch = (gMdMode == N48_MD_MODE_ENFORCE) ? 1u : 0u;
    c.md_ok = gXdBuild.md_ok;
    // 0.0.379 — THE READOUT'S DEP HALF, taken from the SAME `dw` the line above judged and never re-gathered.
    // n48_dep_check is pure and is what n48_dep_ok just called; calling it again cannot change `dep_ok`, which is still the
    // one value n48_dep_ok produces (gfx_dep.h's rule). Read-only: no rung, route, verdict or packet reads any of this.
    gXdGateDep.frame      = gXdC.judged + 1u;
    gXdGateDep.detail     = 0u;
    gXdGateDep.reason     = n48_dep_check(&dw, &gXdGateDep.detail);
    wo99_gate(dw, gXdGateDep.reason);   // build 0.0.541 item 6 (switch 99): both answers counted, the per-second line; decides nothing
    r5w_gate(dw, gXdGateDep.reason);    // build 0.0.547 (switch 104): the other rule's answer counted; decides nothing
    gXdGateDep.observers  = dw.observers;
    gXdGateDep.sampled    = dw.sampled;
    gXdGateDep.srcNeuters = dw.source_neuters;
    gXdGateDep.forgiven   = dw.forgiven;
    gXdGateDep.rawSubs    = gGs.neuteredSubs;   // the RAW class count, before the fill folded in other-VMID subs or a forgiveness

    // 0.0.404 (a item 2,b) — THE FIRST-SHOT FILL-SET RESERVATION (gfx_fillset.h). ONE step per JUDGED frame,
    // under gXdLock, from THIS frame's own facts: `verdict` says whether it is TRANSLATE-eligible, `gXdBuild.fill` is the
    // in-force fragment identity the policy's resolver recorded (`ws_B_ColorFill`), `gXdBuild.nseg` is how many segments the
    // frame has, and `tgtVa` is this frame's first colour target — its CB0. 0.0.405 makes the identity STRICT via
    // n48_fs_identify_fill: one segment, the ColorFill PS, and an uncommitted member CB0. The step updates the reservation's
    // own counters; it decides nothing else. OFF (the default)
    // the whole block is one volatile load and not one branch: `fsStep` stays PASS, `fs_switch` is 0 and the gate's
    // appended rung is unreachable, so a boot that never threw `gfxneuter 33` is 0.0.403's, dword for dword.
    // FAIL-CLOSED: an UNIDENTIFIED frame (`gXdBuild.fill` 0) is not a fill and is refused while the window is open.
    // "WHILE ON AND THE ARM IS AT COMMIT": the step runs only for a frame this arm may hand COMMIT
    // (`arm`, the level n48_cm_shot_level returned for THIS frame). A frame judged at DECIDE does not count and cannot be
    // refused under the reservation — the gate's own arm rung refuses it first.
    // 0.0.411 — THE STEP MOVED ABOVE THE REWRITE. It reads only PRE-write facts (verdict, arm,
    // gXdBuild.nseg/fill, tgtVa) and mutates only gFs, so running it before gfxc_write_sys instead of after changes
    // nothing the rewrite or the gate sees (both read the SAME c.fs_* this computes). What it buys: the frame's own
    // `fsStep` is now available BEFORE the `tgtsample` BEFORE read, so a frame the reservation will REFUSE (or a frame
    // the LUT rung will refuse) no longer spends a BEFORE slot -'s starvation of the plane's slot.
    const uint32_t fsActive = (gFs.on && arm == N48_SD_ARM_COMMIT) ? 1u : 0u;
    const uint32_t fsEligible = (verdict == N48_XV_TRANSLATE) ? 1u : 0u;
    // 0.0.405 (K2 —): NOT the sticky per-frame identity alone. gXdBuild.fill is set by ANY ColorFill fragment program
    // in the frame, so a multi-segment frame carrying one ColorFill draw could be taken as a fill. n48_fs_identify_fill
    // requires nseg == 1 AND the ColorFill PS AND the CB0 an uncommitted member; everything else is not a fill and, while the
    // window is open, is refused at the gate's appended rung. OFF it reads 0 and the switch-off path is unchanged.
    // build 0.0.481: the SEGMENT STAGE's count (gXdBuild.nsegPre), never switch 55's unit count - a
    // single-IB frame of several segments can become ONE unit, and `fill` is sticky over the frame (K2's own failure).
    // build 0.0.530 (an internal design note item 8) — THE FRAME'S FILL-SET ORDER IS n48_fs85_frame's: identify, the
    // FILL step, THEN the plane step. With switch 85 not in force (`fs85On` 0: 85, 33 or 35 OFF) it calls the three 0.0.529
    // functions verbatim (n48_fs_identify_fill, n48_fs_step, n48_fs_plane_step); in force, their S1/S3 versions. S3's `left`
    // is read HERE, before the rewrite and before n48_cm_shot_spend, under gXdLock (item 4); 0 when 85 is not in force.
    const uint32_t fpActive = (gFs.plane_on && arm == N48_SD_ARM_COMMIT) ? 1u : 0u;
    const uint32_t fs85On = n48_fs85_active(&gFs, &gFs85);
    const uint32_t fs85Left = fs85On ? n48_cm_shot_left(&gXdShot) : 0u;
    // build 0.0.548: THE LEARNER, BEFORE this frame is stepped (so the frame that supplies a member is judged
    // against it). TABLED (the default): not reached, and the step below is 0.0.547's.
    if (fsActive && gFsL.mode != N48_FS_MODE_TABLED) fsl_frame(tgtVa, fsEligible, gXdBuild.nsegPre, gXdBuild.fill, gXdBuild.plane);
    n48_fs85_frame_out fs85F {};
    n48_fs85_frame(&gFs, &gFs85, fs85On, fsActive, fpActive, fsEligible, gXdBuild.nsegPre, gXdBuild.fill, gXdBuild.plane, tgtVa,
                   fs85Left, &fs85F);
    const uint32_t fsStep = fs85F.fs_step;   // fs85F.is_fill is the strict identity n48_fs_identify_fill (K2) answered
    if (fsStep == N48_FS_REFUSE) n48_fs_learn_note_refuse(&gFsL, gFsLJ.pShape, nib);   // 0.0.548: log only; TABLED counts nothing
    c.fs_switch  = fsActive;
    c.fs_open    = fsActive ? (n48_fs_win_open(&gFs) ? 1u : 0u) : 0u;
    c.fs_reserve = (fsStep == N48_FS_RESERVE) ? 1u : 0u;
    // 0.0.420 (STEP10-PLAN P1) — THE SECOND WINDOW'S STEP, computed here beside the fill step for the same reason
    // gives: it reads only PRE-write facts (arm, verdict, the in-force PS identity gXdBuild.plane) and mutates only gFs,
    // so the frame's own `fpStep` is available BEFORE the `tgtsample` BEFORE read. The two windows are mutually exclusive
    // (the second opens only once the fill window closes), so at most one of fsStep/fpStep is a RESERVE or REFUSE for a
    // frame. OFF (switch 35 never thrown) fpActive is 0, `n48_fs_plane_step` is not called and every c.fp_* field stays 0.
    // build 0.0.530: computed above by n48_fs85_frame, AFTER the fill step (the order this comment describes).
    const uint32_t fpStep = fs85F.fp_step;
    c.fp_switch  = fpActive;
    c.fp_open    = fpActive ? (n48_fs_plane_win_open(&gFs) ? 1u : 0u) : 0u;
    c.fp_reserve = (fpStep == N48_FS_RESERVE) ? 1u : 0u;

    // R1 (an internal design note Q2, item C) — `live &= (!md_switch || md_ok)`. Only ENFORCE (gMdMode 1) gates;
    // SHADOW (2) and OFF (0) never touch `live` - gMdMode != N48_MD_MODE_ENFORCE is true for both, so the extra
    // clause is a tautology and `live` is exactly 0.0.439's for every mode but ENFORCE.
    // C5 part 1 (an internal design note Q1, gfx_flightring.h) — `live &= !n48_fr_full(&gKsRing)`. Unconditional
    // (no switch): a commit whose OWN flight the ring has no room to track must refuse, exactly as a commit whose
    // rewrite did not read back clean does. At budget <= 4 with a 16-entry ring, and every entry freed by a keystone
    // refusal before the next candidate is ever built, this is never observed to fire in this build's own usage.
    c.ring_full = n48_fr_full(&gKsRing) ? 1u : 0u;
    // C5 part 2 (an internal design note Q2, "Require a fence in continuous mode") — `live &= (!cont_on ||
    // cont_fence_ok)`, the SAME redundant-second-check shape ring_full/md_ok already have. `cont_on` is THIS
    // shot's own continuous flag (gXdShot.cont), read here rather than passed in, for the same reason `arm` itself
    // is a snapshot of `gXdArm` taken under the same lock earlier in the frame - both are read once, under
    // gXdLock, and never re-sampled mid-function. `cont_fence_ok` is `gXdF828Pending`, sampled HERE, BEFORE the
    // gate's own gXdF828Pending block (further down) clears it on every frame that reaches this point - this is
    // the one and only read of it for this purpose, exactly as the fence828 candidate block below reads it once
    // for its own purpose. OFF (`cont_on` 0, every one-shot and the default): the clause is a tautology and
    // `live` is exactly 0.0.451's, dword for dword.
    c.cont_on = gXdShot.cont ? 1u : 0u;
    c.cont_fence_ok = gXdF828Pending ? 1u : 0u;
    // build 0.0.487 (COMPUTE-N.md Q4, contract C3) — COMPUTE-ELIDE-R1: `live &= (!cs_elided || (ENFORCE && md_ok))`,
    // the gate's appended rung asked FIRST, before the write, exactly as md_ok's own clause is. `cs_elided` is this frame's
    // own count (gXdBuild.csElided, the policy's sum); 0 (switch 57 OFF, or no N in the frame) makes the clause a tautology,
    // so `live` is 0.0.485's. Counted for the cselide57 line: frames carrying an elision, and those the rule refuses.
    c.cs_elided = gXdBuild.csElided;
    if (c.cs_elided) {
        gCsElideS.frames++;
        if (!(gMdMode == N48_MD_MODE_ENFORCE && gXdBuild.md_ok)) gCsElideS.gated++;
    }
    // build 0.0.495 (c): switch 62 (latched for this pass) - `live &= hg_commit_judge == N48_HG_OK`, asked BEFORE the
    // write like ring_full: a shader-heap copy overlapping a substituted program started, completed or is in progress since this
    // frame's verdict, or one of its programs is poisoned. OFF (latched) the call answers N48_HG_OK and this is 0.0.494's `live`.
    // The rehearsal's probe copies `c.heap_refuse` (probe = c), and n48_cm_live carries the same tenth clause.
    const uint32_t hgWhy = hg_commit_judge((arm == N48_SD_ARM_COMMIT && verdict == N48_XV_TRANSLATE) ? 1u : 0u);
    c.heap_refuse = (hgWhy != N48_HG_OK) ? 1u : 0u;
    // build 0.0.500 (DRAW-ELIDE.md Q4) — DRAW-ELIDE-R1: `live &= (!draw_elided || (ENFORCE && md_ok))`, COMPUTE-ELIDE-R1's
    // rule for a frame with an elided draw, asked before the write. `draw_elided` is this frame's own count (gXdBuild.drawElided,
    // the policy's sum); 0 (switch 66 OFF) makes the clause a tautology, so `live` is 0.0.499's. The rehearsal's probe copies it.
    // The clause sits beside COMPUTE-ELIDE-R1's in the line (a conjunction: its place changes nothing, R1 of gfx_commit_test
    // proves n48_cm_live - where it is the eleventh - equal to this line over every input), so the heap clause stays last.
    c.draw_elided = gXdBuild.drawElided;
    if (c.draw_elided) {
        gDrawElideS.frames++;
        if (!(gMdMode == N48_MD_MODE_ENFORCE && gXdBuild.md_ok)) gDrawElideS.gated++;
    }
    gfxsrc_spill_flush(arm, verdict);   // build 0.0.522 (switch 76): the records BEFORE the write; a bad read-back clears ok
    const bool live = (arm == N48_SD_ARM_COMMIT) && (verdict == N48_XV_TRANSLATE) && gXdBuild.ok && c.buffers_ok && c.dep_ok &&
                      (gMdMode != N48_MD_MODE_ENFORCE || gXdBuild.md_ok) && !c.ring_full &&
                      (!c.cont_on || c.cont_fence_ok) &&
                      (!c.cs_elided || (gMdMode == N48_MD_MODE_ENFORCE && gXdBuild.md_ok)) &&
                      (!c.draw_elided || (gMdMode == N48_MD_MODE_ENFORCE && gXdBuild.md_ok)) &&
                      !c.heap_refuse;
    // 0.0.420 — THE REGION-MOVED CHECK IS ANSWERED HERE, ABOVE THE tgtsample BEFORE. It needs only
    // `gRingMap` and the candidate placed at translate time (`gXdF828Cand.arm_carve`/`arm_va_base`), both known before
    // the write, so it can be decided before the BEFORE read. 0.0.419 computed it in the gXdF828Pending block BELOW,
    // after the BEFORE had been read AND published: a frame about to be neutered still spent a slot's budget is
    // bounded at (arm26/ measured the starvation). `f828RegionWillNeuter` is the exact condition the frame-level
    // refusal is keyed on; when it is 1 the frame will not run, so no BEFORE is taken and the reason below is forced to
    // FENCE-REGION-MOVED before the publish block reads it. OFF (no fence switch) `gXdF828Pending` is 0 and this is 0.
    const uint32_t f828RegionMoved =
        (gXdF828Pending && (gRingMap.base != gXdF828Cand.arm_carve ||
                            gRingMap.vaBase != gXdF828Cand.arm_va_base)) ? 1u : 0u;
    const uint32_t f828RegionWillNeuter = (live && f828RegionMoved) ? 1u : 0u;
    const bool dry  = !live && (gXdCommitMode == kXdCommitDry) && gXdBuild.ok && c.buffers_ok &&
                      gXdCm.dryRuns < kXdCommitMax && nTotal && nTotal <= kXdIbDwords;
    uint32_t firstBad = 0;

    if (live) {
        //  Job 2: bracket the one live write this arm cycle can reach with the read-only 32-slot census.
        // `dumpChan32` is decided once, before the write, so the before/after pair is consistent even though the
        // latch itself is only set after the "after" dump below.
        const bool dumpChan32 = !gXdChanDump32Done;
        if (dumpChan32) gfxsrc_chan32_dump("before");
        // 0.0.386 — THE BEFORE SAMPLE OF THIS FRAME'S OWN COLOUR TARGET, and this is the last instant at which it can
        // be taken: the next statement destroys Apple's bytes at the IB VA irreversibly, and from then on the frame is
        // one the CP may run. THE BRIEF ASKED FOR `live && reason == N48_CM_OK` HERE AND THAT POINT DOES NOT EXIST -
        // `reason` is n48_cm_gate's answer and the gate runs BELOW the write (deliberately:). So the read is
        // taken on `live` alone, and the record is PUBLISHED further down only when the gate then answers N48_CM_OK
        // for THIS SAME judged frame. A frame the gate refuses wrote nothing, so its BEFORE is not a BEFORE of
        // anything and must never be compared against a later AFTER. gfx_tgtsample.h's `published` clause is what
        // keeps a later live frame from overwriting a published one.
        // READ-ONLY. Bounded at kTsBeforeCap x 12 KiB for the boot; the cost note is at gTs's declaration.
        // WITH THE SWITCH OFF THIS IS ONE VOLATILE LOAD AND NOTHING ELSE. The `gTsOn` test is duplicated here and in
        // n48_ts_before_eval's first clause on purpose: the rule must refuse on its own (that is what the host test
        // checks), and the call site must not even enter the function on the default path.
        // LOCK ORDER. gfxc_read takes gVramMmLock for a VRAM page, inside gXdLock, which this function already holds.
        // CONFIRMED that this order is not new on this path: gfxsrc_identify calls gfxc_read over a program VA from
        // gfxsrc_decide_frame's item loop under the same gXdLock, and a program VA resolves to VRAM.
        // 0.0.410: with the fill-set switch ON the FIRST commit (prior commits 0) is not sampled - its
        // surface is the already-proven fill A - so the two slots go to fill B and the plane. `gXdCm.commits` is the
        // gate's own count of commits answered OK so far, read BEFORE this frame's is added (below). OFF, the predicate
        // is 0 and this is 0.0.409's line exactly.
        // 0.0.411 — AND NO BEFORE FOR A FRAME A LATER RUNG WILL REFUSE. The budget (`kTsBeforeCap 4`)
        // was spent by live frames the gate then refused (arm26: f6, f8 reservation, f13 LUT-not-ready, f16 keystone),
        // starving the plane's slot. Both refusals are computable BEFORE the rewrite: `fsStep` is the fill-set step
        // computed above (REFUSE = the gate's RESERVED-FOR-FILL rung will fire), and the LUT rung is exactly
        // n48_cm_gate's `lut_switch && lut_plane && !lut_ready`. Skipping these frames spends no read and no slot.
        // SWITCH 33 OFF IS IDENTICAL: `fsWillRefuse` is already 0 (fsStep is PASS) and `lutWillRefuse` is gated on
        // `gFs.on` too, so a boot that never threw `gfxneuter 33` reads both flags 0 and this line is 0.0.410's exactly.
        const uint32_t fsWillRefuse  = (fsStep == N48_FS_REFUSE) ? 1u : 0u;
        const uint32_t lutWillRefuse = (gFs.on && c.lut_switch && c.lut_plane && !c.lut_ready) ? 1u : 0u;
        // 0.0.420 (P1) — AND NO BEFORE FOR A FRAME THE SECOND WINDOW WILL REFUSE EITHER. The second window exists to hold
        // the shot for the plane, and the arm29 "second pair" would otherwise spend the slot the plane needs: a non-plane
        // frame refused by `RESERVED-FOR-PLANE` is exactly's shape. Both it and the region-moved neuter ride the
        // SAME pure predicate, one call each. `f828RegionWillNeuter` is answered above; OFF both are 0 and the condition
        // is 0.0.419's exactly.
        const uint32_t fpWillRefuse  = (fpStep == N48_FS_REFUSE) ? 1u : 0u;
        if (gTsOn && !n48_ts_skip_commit(gFs.on, (uint32_t)gXdCm.commits) &&
            !n48_ts_skip_refused(fsWillRefuse, lutWillRefuse) &&
            !n48_ts_skip_refused(fpWillRefuse, f828RegionWillNeuter))
            (void)gfxsrc_ts_before(vm, tgtVa, 1u, gXdC.judged + 1u);
        if (mib) {
            // 0.0.427 ( condition (2)) — WRITE ALL IBs, THEN READ BACK AND COMPARE ALL OF THEM.
            //
            // Through 0.0.426 this was ONE loop of write->read->compare per IB. That proves each IB round-trips in
            // isolation, but NOT that the client memory the CP will fetch equals the candidate: if two IBs' ranges
            // overlap, IB k+1's write lands on bytes IB k was already compared against, and the interleaved order had
            // already passed IB k. Writing EVERY IB first makes the final memory state the thing compared; an overlap
            // then shows up as a genuine read-back MISMATCH on the earlier IB, so the gate refuses the whole frame -
            // fail closed, with no new rung and no new reason. (The alternative - refusing overlapping ranges up front -
            // was rejected: it needs a new gate reason and rejects frames that are harmless, while this ordering is
            // strictly stronger and needs nothing new.)
            //
            // Each IB is written over its own client range from its own slice of the candidate, and each is read back
            // into its own slice of the read-back buffer, so the two passes are independent except through the client's
            // own memory. A short write or read on ANY IB is that IB's evidence and the gate refuses the whole frame;
            // `firstBad` is a GLOBAL dword index for the log (off_k + the IB-local index).
            //
            // PASS 1 - WRITE EVERY IB BEFORE ANY READ.
            for (uint32_t k = 0; k < nib && k < N48_XV_MAX_IBS; k++) {
                const uint32_t offk = gXdBuild.ib_off[k];
                const uint32_t nk = gXdBuild.ib_n[k];
                const uint64_t vak = gXdBuild.ib_va[k];
                c.wrote_ib[k] = gfxc_write_sys(vm, vak, &gXdNew[offk], nk, &c.pages_ib[k], &c.sys_pages_ib[k]);
                gXdCm.writes++; gXdCm.writeDwords += c.wrote_ib[k];
            }
            // PASS 2 - READ BACK AND COMPARE EVERY IB, AFTER EVERY WRITE IS IN.
            for (uint32_t k = 0; k < nib && k < N48_XV_MAX_IBS; k++) {
                const uint32_t offk = gXdBuild.ib_off[k];
                const uint32_t nk = gXdBuild.ib_n[k];
                const uint64_t vak = gXdBuild.ib_va[k];
                uint32_t bsys = 0u;
                c.got_ib[k] = gfxc_read(vm, vak, &gXdBack[offk], nk, &bsys);
                c.back_sys_pages_ib[k] = bsys;
                uint32_t fb = 0u;
                c.mismatch_ib[k] = n48_cm_compare(&gXdNew[offk], &gXdBack[offk], c.got_ib[k] < nk ? c.got_ib[k] : nk, &fb);
                if (c.got_ib[k] < nk) c.mismatch_ib[k] += nk - c.got_ib[k];
                gXdCm.mismatchDwords += c.mismatch_ib[k];
                if (!firstBad && c.mismatch_ib[k]) firstBad = offk + fb;
            }
            // index 0 is today's scalars (B5), so the refusal/rehearsal lines that print them stay meaningful.
            c.pages = c.pages_ib[0]; c.sys_pages = c.sys_pages_ib[0];
            c.wrote = c.wrote_ib[0]; c.got = c.got_ib[0];
            c.back_sys_pages = c.back_sys_pages_ib[0]; c.mismatch = c.mismatch_ib[0];
        } else {
        // 1. WRITE. gfxc_write_sys stops at the first page that does not resolve or is not host memory, so a short write is
        //    how an unresolvable page reaches the gate. It is never skipped over.
        c.wrote = gfxc_write_sys(vm, va, gXdNew, n, &c.pages, &c.sys_pages);
        gXdCm.writes++; gXdCm.writeDwords += c.wrote;
        // 2. READ BACK, through the same page table, into a DIFFERENT buffer. Reading into the candidate would compare it
        //    with itself and pass on any hardware at all - the blind-method failure this project has already paid for.
        uint32_t backSys = 0;
        c.got = gfxc_read(vm, va, gXdBack, n, &backSys);
        c.back_sys_pages = backSys;
        // 3. COMPARE. The count, not a bool.
        c.mismatch = n48_cm_compare(gXdNew, gXdBack, c.got < n ? c.got : n, &firstBad);
        if (c.got < n) c.mismatch += n - c.got;          // dwords that never came back are mismatches, not absences
        gXdCm.mismatchDwords += c.mismatch;
        }
        // 4. IDENTITY. The token records WHICH frame was rewritten; hook_gfxCommitIB re-establishes it before it takes the
        //    TRANSLATE branch, so "we rewrote some frame" can never be read as "we rewrote this one". 0.0.426 (B7): with
        //    `mib` the token carries EVERY IB's VA and length and the match compares every entry below nib.
        n48_cm_token tok {};
        tok.info = info; tok.va = va; tok.stamp = stamp; tok.n = n; tok.nib = nib; tok.seq = gXdCmSeq = n48_cm_seq_next(gXdCmSeq);   // 0.0.517: 0xFFFFFFFF -> 1, never 0
        tok.mib = mib;
        if (mib) for (uint32_t k = 0; k < nib && k < N48_XV_MAX_IBS; k++) { tok.ib_va[k] = gXdBuild.ib_va[k]; tok.ib_n[k] = gXdBuild.ib_n[k]; }
        c.token_ok = n48_cm_token_match(&tok, &tok);
        if (c.token_ok) gXdCmToken = tok;
        if (dumpChan32) { gfxsrc_chan32_dump("after"); gXdChanDump32Done = true; }
    } else if (dry) {
        // THE REHEARSAL. No write. The pages are walked exactly as the write would walk them, the IB is read back, and the
        // read-back is compared against the bytes we gathered at the top of the frame: a clean result proves the page walk
        // resolved every page as host memory and the read path round-trips the client's IB byte for byte.
        gXdCm.dryRuns++;
        if (mib) {
            // 0.0.426 (MIB-COMMIT B6): the rehearsal walks and reads back EVERY IB's own range, exactly as the write would.
            for (uint32_t k = 0; k < nib && k < N48_XV_MAX_IBS; k++) {
                const uint32_t offk = gXdBuild.ib_off[k];
                const uint32_t nk = gXdBuild.ib_n[k];
                const uint64_t vak = gXdBuild.ib_va[k];
                gfxsrc_ib_pages(vm, vak, nk, c.pages_ib[k], c.sys_pages_ib[k]);
                uint32_t bsys = 0u;
                c.got_ib[k] = gfxc_read(vm, vak, &gXdBack[offk], nk, &bsys);
                c.back_sys_pages_ib[k] = bsys;
                uint32_t fb = 0u;
                c.mismatch_ib[k] = n48_cm_compare(&gXdIb[offk], &gXdBack[offk], c.got_ib[k] < nk ? c.got_ib[k] : nk, &fb);
                if (c.got_ib[k] < nk) c.mismatch_ib[k] += nk - c.got_ib[k];
                if (!firstBad && c.mismatch_ib[k]) firstBad = offk + fb;
            }
            c.pages = c.pages_ib[0]; c.sys_pages = c.sys_pages_ib[0];
            c.wrote = c.wrote_ib[0]; c.got = c.got_ib[0];
            c.back_sys_pages = c.back_sys_pages_ib[0]; c.mismatch = c.mismatch_ib[0];
        } else {
        gfxsrc_ib_pages(vm, va, n, c.pages, c.sys_pages);
        uint32_t backSys = 0;
        c.got = gfxc_read(vm, va, gXdBack, n, &backSys);
        c.back_sys_pages = backSys;
        c.mismatch = n48_cm_compare(gXdIb, gXdBack, c.got < n ? c.got : n, &firstBad);
        if (c.got < n) c.mismatch += n - c.got;
        }
    }

    // 0.0.411: THE FILL-SET STEP IS COMPUTED ABOVE, BEFORE THE REWRITE — its comment and the three
    // `c.fs_*` fields live with the pre-write gather. Nothing is recomputed here, so the gate judges exactly the values
    // the step produced before the write, and the tgtsample BEFORE read could consult them.
    uint32_t detail = 0;
    // 0.0.418 (E3): NOT `const` any more. The fence828 REGION-MOVED branch below must force this frame-level answer to
    // a refusal so the frame is NEUTERED at source, exactly as every other gate refusal is (see the branch's comment).
    uint32_t reason = n48_cm_gate(&c, &detail);
    // build 0.0.540 item 6(c) (switch 96 ON only): the REAL reason a not-live frame did not commit (logging only; values in).
    if (!live && pf_on()) lt_gate_note(n48_lt_live_first(arm == N48_SD_ARM_COMMIT, verdict == N48_XV_TRANSLATE, gXdBuild.ok, c.buffers_ok,
                                                         c.dep_ok, gMdMode == N48_MD_MODE_ENFORCE, gXdBuild.md_ok, c.ring_full,
                                                         c.cont_on, c.cont_fence_ok, c.cs_elided, c.draw_elided, c.heap_refuse),
                                       verdict, reason, detail);
    // 0.0.420 — THE REGION-MOVED REFUSAL IS FORCED HERE, BEFORE THE BEFORE IS PUBLISHED. Through
    // 0.0.419 the check ran inside the gXdF828Pending block BELOW, after the publish, so a frame about to be neutered
    // still published a BEFORE and (with kTsBeforeCap spent) starved a later frame. It is forced only when the gate
    // would otherwise answer OK — an earlier rung's answer is never masked — and the branch below still counts it,
    // logs it and clears the gate seq. The frame-level refusal is unchanged: exactly as 0.0.418's E3 neuters.
    const uint32_t f828Neutered = (reason == N48_CM_OK && f828RegionWillNeuter) ? 1u : 0u;
    if (f828Neutered) reason = N48_CM_FENCE_REGION_MOVED;
    // 0.0.406 — A RESERVED FILL THAT DID NOT GO LIVE IS RETIRED, and the window is re-evaluated.: the
    // twin fill's consumer never enumerates, so its dependency never clears and it NEVER commits; without this, its member
    // is never given up, the window never closes, and RESERVED-FOR-FILL goes on refusing the plane frame that arm21/arm22
    // actually committed. 0.0.408: THE RETIREMENT IS KEYED ON THE DEPENDENCY READOUT, NOT ON THE GATE'S
    // ANSWER. 0.0.407 handed `n48_fs_retire` the gate's `reason` and let it test `reason == N48_CM_DEP_STALE` - but a
    // reserved fill that did not go live never entered the write branch, so its `pages` is 0 and the gate refuses it at
    // PAGE-NOT-HOST, ABOVE the dependency rung: for exactly this frame the gate's answer can never be DEPENDENCY-STALE, and
    // no member was ever retired. The value wanted is the dependency world's own reading - the same `n48_dep_check`
    // whose OK is `c.dep_ok` - so we hand `n48_fs_retire` `!c.dep_ok` and record the readout `gXdGateDep.reason` for the
    // `fillset:` line. A CLEAN dependency does not retire (the member is left for a retry). Only a frame n48_fs_step
    // actually RESERVEd can retire; a reserved fill that IS live commits at the gate and is untouched by this. OFF,
    // `c.fs_reserve` is 0 and this is one test.
    // build 0.0.530 (SRCFILL85.md item 3, S2): through n48_fs85_retire - with 85 not in force that is n48_fs_retire above,
    // verbatim; in force, ANY non-live RESERVE retires (dep_failed = 1) and the GATE's `reason` is recorded beside the readout.
    if (c.fs_reserve && !live) (void)n48_fs85_retire(&gFs, &gFs85, tgtVa, live ? 1u : 0u, !c.dep_ok, (uint32_t)gXdGateDep.reason, reason);
    // 0.0.359: the gate's COMMIT answer, tied to the token it was given. Only a LIVE rewrite whose own token was
    // just recorded can set it; every other answer - a refusal, a rehearsal, a DECIDE frame - clears it.
    gXdCmGateSeq = (live && reason == N48_CM_OK && c.token_ok && gXdCmToken.seq) ? gXdCmToken.seq : 0u;
    hg_commit_record(gXdCmGateSeq);   // build 0.0.495 (c): this frame's switch-62 record, for its ring exemption
    if (gXdCmGateSeq) __atomic_store_n(&gXdCmGateSeqLast, gXdCmGateSeq, __ATOMIC_RELAXED);   // build 0.0.531 item 3 (log-only)
    // 0.0.386 — PUBLISH THE BEFORE SAMPLE, and only now. THE IDENTITY CHECKS, all four: the gate answered OK for a
    // LIVE rewrite; a BEFORE was actually taken; it has not been published already (so a second committed frame at
    // budget > 1 cannot overwrite the FIRST one measured - and the line says which seq it belongs to); and the
    // judged-frame number the BEFORE recorded is THIS frame's. The root is taken from the same `vm` the sample was
    // read through, so the AFTER can refuse a VA read in any other context. Nothing here decides anything.
    // 0.0.390: the slot to publish is the one holding an UNPUBLISHED BEFORE for THIS judged frame. At one
    // slot that is slot 0 and the condition is 0.0.389's four checks verbatim.
    if (live && reason == N48_CM_OK) {
        const uint32_t ns = gfxsrc_ts_slots();
        for (uint32_t s = 0; s < ns; s++) {
            if (!(gTs[s].taken && !gTs[s].published && gTs[s].pendFrame == gXdC.judged + 1u)) continue;
            gTs[s].published = 1u;
            gTs[s].root = vm.root;
            gTs[s].seq  = gXdCmToken.seq;
            HWLOG("tgtsample: slot %u BEFORE PUBLISHED for token seq %u - target VA %#llx read through root %#llx "
                  "immediately before the rewrite; blocks got %u/%u/%u of %u dword(s) (host pages crossed %u/%u/%u: "
                  "0 means the target is VRAM, read through the MM window). The AFTER is taken at the first end of "
                  "flight - end-of-pipe observed, or the deferral's own %llu us bound.",
                  s, gTs[s].seq, (unsigned long long)gTs[s].va, (unsigned long long)gTs[s].root,
                  gTs[s].got[0], gTs[s].got[1], gTs[s].got[2], N48_TS_BLOCK_DW,
                  gTs[s].sys[0], gTs[s].sys[1], gTs[s].sys[2], (unsigned long long)kKsFlightUs);
            break;
        }
    }
    // 0.0.377 / 0.0.413 (B5) / 0.0.415 (Q4): THE GATE ANSWERS HERE; THE COMMIT IS PROMOTED AT THE KEYSTONE.
    // A frame the gate refuses wrote nothing the hardware will run (the rewrite IS in client memory — see the corrected
    // line below — but the frame is NEUTERED at the source), so its candidate must be discarded and the committed frame's
    // record and latch must be left EXACTLY as they were. A frame the gate answers OK is only RECORDED here as
    // `gXdF828GateOk`; the keystone runs next, in hook_gfxCommitIB, and can still withdraw it. `gXdF828.frame`,
    // `gXdF828.committed` and `gXdF828.watch` are written only where the keystone proves the frame will run, so an earlier
    // committed frame still in flight keeps its watch across this frame's candidate (Q4). `vm.root` is kept so a later
    // frame from a DIFFERENT context can never be used to poll this frame's VA.
    if (gXdF828Pending) {
        gXdF828Pending = 0u;
        gXdF828GateOk = 0u;   // this frame's candidate; set below only if the gate says OK
        // 0.0.420: THE REGION-MOVED CASE IS ALREADY DECIDED — the computation, the reason override
        // and the BEFORE skip all happened ABOVE. This branch only counts and logs it (and clears the gate seq), exactly
        // as 0.0.418's did. `f828Neutered` is the SAME condition as 0.0.419's `live && reason == N48_CM_OK && moved`,
        // so the log, the refusal and the counters are unchanged; only the timing of the BEFORE read moved up.
        if (f828Neutered) {
            // The ring region must still be the one the fence was placed against: a rebuild/move between placement and
            // the gate would make the slot VA name different bytes, so the candidate is refused (REGION-MOVED).
            const uint32_t rmWhy = n48_f828_region_moved_reason(f828RegionMoved);
            // 0.0.418 (E3, an internal design note): NEUTER THE FRAME — do not merely drop the candidate.
            // The rewrite (un-NOP + re-point) is ALREADY in the client's IB, so through 0.0.417 this branch left
            // the frame's verdict at COMMIT and the frame ran: its executed, un-promoted packet wrote `want` into
            // the slot the NEXT candidate recomputes (no promotion advanced the committed ordinal), which then read
            // it back as `pre` and was refused SLOT-PRE — and so was every candidate after it, for the rest of the
            // boot. Forcing this frame-level answer to a refusal is exactly how every other gate refusal neuters:
            // n48_sd_action gets commitOk 0 and the CP never runs the stream.
            gXdF828.byWhy[rmWhy]++;
            gXdCmGateSeq = 0u;   // the COMMIT answer recorded above is withdrawn with the refusal
            if (xd_cont_refusal_line())   // build 0.0.473 item 2: a refusal line, per-arm capped
            HWLOG("fence828: REGION-MOVED - the ring region moved between the fence and the gate (carve %#llx -> "
                  "%#llx, VA base %#llx -> %#llx), so the owned slot VA names different bytes. THE FRAME IS "
                  "NEUTERED (reason %s): an executed, un-promoted fence would pin every later candidate at "
                  "SLOT-PRE. The committed record and its latch are untouched.",
                  (unsigned long long)gXdF828Cand.arm_carve, (unsigned long long)gRingMap.base,
                  (unsigned long long)gXdF828Cand.arm_va_base, (unsigned long long)gRingMap.vaBase,
                  n48_cm_reason_name(reason));
        } else if (live && reason == N48_CM_OK) {
            gXdF828GateOk = 1u;
            gXdF828GateSeq = gXdCmToken.seq;
            // build 0.0.473 item 2 — a ROUTINE line of the commit about to be spent below (its `commitFull` is
            // taken at that spend, so this asks the same question one step early: is it within the first K?).
            if (n48_cm_cont_log_commit(gXdShot.cont, gXdContLog.fullCommits < N48_CM_CONT_LOG_FULL_COMMITS ? 1u : 0u,
                                       &gXdContLog.suppressed))
            HWLOG("fence828: GATE OK - the un-NOPed RELEASE_MEM is in the client's IB at VA %#llx (token seq %u). "
                  "It would write %#x to OUR owned slot %u VA %#llx (vram+%#llx) at end of pipe; that slot read %#x "
                  "before the commit and Apple's own DATA_LO there was %#x. NOT YET COMMITTED: the keystone runs "
                  "next and can still withdraw the frame, so the committed record and its latch are written only "
                  "where the keystone permits.",
                  (unsigned long long)va, gXdCmToken.seq, gXdF828Cand.want, gXdF828Cand.slot,
                  (unsigned long long)gXdF828Cand.slot_va, (unsigned long long)gXdF828Cand.vram_off,
                  gXdF828Cand.pre, gXdF828Cand.old_data);
        } else if (xd_cont_refusal_line()) {   // build 0.0.473 item 2: a refusal line, per-arm capped
            HWLOG("fence828: NOT COMMITTED - the gate answered %s for this frame. The rewrite (fence and all) WAS "
                  "written into the client's IB before the gate ran (the write precedes the gate, notes 741), but this "
                  "frame is NEUTERED at the source, so the CP never runs it and no value of ours will appear in the "
                  "slot. Nothing to poll; the committed record and its latch are untouched.",
                  n48_cm_reason_name(reason));
        }
    }
    // 0.0.371 — THE ONE-SHOT IS SPENT HERE, and the arm LEVEL is deliberately left alone. This is the instant
    // the gate answered N48_CM_OK for a live rewrite: from now on n48_cm_shot_level hands no other frame COMMIT, so the
    // blast radius is closed against a second frame before this one has even been submitted. The level goes back to DECIDE
    // in xd_shot_finish, after Apple's original returns - because the ring walk's exemption reads `gXdArm` inside that
    // call, and writing DECIDE here would NOP the IB we have just written and read back (gfx_neuter.h condition (1)).
    // n48_cm_shot_spend answers 1 exactly once; the write and the read-back for this frame are already complete above.
    // C5 part 1 (hardening, an internal design note Q2) — `spent` IS CAPTURED HERE AND TIES THE RETURN BELOW.
    // Through 0.0.442 the return was `reason == N48_CM_OK ? 1u : 0u`, independent of whether this call's OWN spend
    // actually succeeded - so a call that reached `reason == N48_CM_OK` while the shot was NOT actually charged (the
    // one-shot already exhausted, cancelled, or off between the arm being read and this line) would still report
    // `commitOk = 1` to every downstream reader (the ledger feed, the MIB commit count, the dep witness's `action`),
    // none of which would be true: no shot was spent, and nothing about this rewrite's fate downstream changed. `spent`
    // is FALSE by default (this frame is not live and OK, or the spend itself refused) and TRUE only on n48_cm_shot_spend's
    // own 1, so the ordering is the SAME dependency this file already put in the `if` below - just also carried to the
    // return, which the `if` alone never did.
    // M1 (0.0.462 review) — cont_start MUST run BEFORE n48_cm_shot_spend judges the pre-plane ceiling. Through
    // 0.0.461, a plane-shaped frame that happened to BE the 4th pre-plane spend was judged by n48_cm_shot_spend
    // (called first, below) against the OLD ceiling (min(4,N)) and moved ARMED -> SPENT with stop_why N; only
    // AFTER that did n48_cm_shot_cont_start run, setting cont_start_us and printing the START line for an arm
    // that had ALREADY ended - "the arm continues" was the one outcome that order could never produce. Gated on
    // the SAME condition n48_cm_shot_spend below is gated on (`live && reason == N48_CM_OK`), so this never runs
    // for a frame that will not reach spend; `gXdShotSpentUs` is read ONCE, here, and reused below (the old
    // second `drain_now_us()` call inside `if (spent)` is removed) so both readings agree on the same instant.
    // 0.0.446's own "never 0" pattern (n48_fr_push's comment): 0 on a live/started shot reads as "not started".
    uint32_t contStartedThisFrame = 0u;
    if (gXdShot.cont && live && reason == N48_CM_OK) {
        gXdShotSpentUs = drain_now_us();
        if (gXdShotSpentUs == 0ull) gXdShotSpentUs = 1ull;
        contStartedThisFrame = n48_cm_shot_cont_start(&gXdShot, gXdShotSpentUs, gXdBuild.plane);
    }
    const bool spent = live && reason == N48_CM_OK && n48_cm_shot_spend(&gXdShot, gXdCmToken.seq);
    // 0.0.444 (an internal review note (B) item 5(i)) — set false only by a ring-push failure inside the block below;
    // ties the function's own return (and the RING-FULL accounting) to whether this commit's flight was actually
    // tracked, not merely to whether the shot's budget was charged.
    bool ringPushed = true;
    if (spent) {
        // M1 (0.0.462 review) — gXdShotSpentUs is ALREADY set above (before the spend was even judged), so THIS
        // frame's own timestamp and the one cont_start (if it fired) used are the exact same reading.
        // 0.0.404 (a item 2, item 6) — 0.0.410: A RESERVED FILL IS RECORDED HERE, at the one instant
        // the gate answered OK AND the shot was actually spent, but NOT YET COUNTED COMMITTED. The keystone runs after
        // this, in hook_gfxCommitIB, and can still withdraw the frame; a member whose commit it withdraws must stay
        // UNCOMMITTED. The keystone's TRANSLATED branch calls n48_fs_commit from `gFsPend`, so the per-member token seq
        // the `fillset:` report prints is still the real committing frame's. A step that returned RESERVE but whose frame
        // a later rung refused never reaches this line, leaves its member uncommitted, and the reservation stays open for
        // it. OFF, `c.fs_reserve` is 0 and this is one test.
        if (c.fs_reserve) { gFsPend.active = 1u; gFsPend.cb0 = tgtVa; }
        // 0.0.420 (P1): the same RECORD-don't-COMMIT rule for the second window's plane reservation. The keystone's
        // TRANSLATED branch calls n48_fs_plane_commit; a withdrawal leaves the window open. OFF, `c.fp_reserve` is 0.
        // build 0.0.530 (SRCFILL85.md item 4, S3): an admitted SOURCE fill is NOT the plane commit that closes the window;
        // it is recorded apart (gFs85.s3_pend) and committed at the keystone's TRANSLATED point. 85 not in force: s3 is 0.
        if (c.fp_reserve && !fs85F.s3) { gFsPlanePend = 1u; }
        if (c.fp_reserve && fs85F.s3) { gFs85.s3_pend = 1u; gFs85.s3_pend_cb0 = tgtVa; }
        // C5 part 1 (an internal design note Q1, gfx_flightring.h) — THE START OF "IN FLIGHT", published for
        // hook_unmapVA's deferral: a PENDING entry is PUSHED at this exact instant, replacing 0.0.384-0.0.431's
        // single-record stamp (`gKsFlight.at_us`/`.seq`/`.active`). This is the SAME instant KEYSTONE-A-PRIME's
        // ordering depends on ("stamp before the marker read"): the entry becomes visible to hook_unmapVA's ring
        // scan BEFORE `commit_keystone_arm` runs, below. AT BUDGET > 1 a SECOND push here adds a SECOND entry rather
        // than overwriting the first, so an earlier committed frame's OWN entry is never touched by a later commit's
        // stamp - this is what replaces 0.0.431's stash/restore: there is no longer a single record for a
        // later stamp to clobber.
        // 0.0.444 (an internal review note (B) item 1) — THE FENCE FIELDS, VIA THE PURE HANDOFF. `gXdF828Pending` was
        // ALREADY CLEARED above, in the gate block (this frame's own candidate is judged there, before this push
        // ever runs) — reading it here always answers 0, which is the review's HEADLINE defect. The durable proof
        // this frame owns a fence candidate that the gate answered OK for is `gXdF828GateOk && gXdF828GateSeq ==
        // seq` (gfx_fence828.h's n48_f828_ring_handoff), written in that SAME gate block and untouched since.
        {
            uint32_t frOrdinal = 0u; uint64_t frVramOff = 0ull; uint32_t frWant = 0u;
            (void)n48_f828_ring_handoff(gXdF828GateOk, gXdF828GateSeq, gXdCmToken.seq, gXdF828Cand.ordinal,
                                        gXdF828Cand.vram_off, gXdF828Cand.want, &frOrdinal, &frVramOff, &frWant);
            const uint64_t frAtUs = gXdShotSpentUs ? gXdShotSpentUs : 1ull;   /* never 0: 0 on a live entry is TORN */
            uint32_t frIdx = 0u;
            const uint32_t frPushed = n48_fr_push(&gKsRing, gXdCmToken.seq, frAtUs, frOrdinal, frVramOff, frWant, &frIdx);
            // build 0.0.522 (switch 76): THE STAMP TAGS THIS FRAME's SPILL SLICE with its flight's seq (fence-less: LEAKED).
            // Only a tracked push: a refused push neuters the frame, and its BUILDING slice is freed at the next pass top.
            if (frPushed && gSpillFrame == gXdC.judged + 1u) (void)n48_sp_tag(&gSpill, gXdCmToken.seq, frWant ? 1u : 0u);
            // C5 part 2 (Q3) — "fence placed", this arm: a real owned-slot fence (frWant != 0) was handed to the
            // ring at THIS push. Counted only when the push itself succeeded (below); a refused push tracks
            // nothing, fence included.
            if (gXdShot.cont && frPushed && frWant) gXdContLog.fencePlaced++;
            // build 0.0.532 (switch 72 M3, item 4): the fence stamp - this flight's owned slot and value onto PRE (the seq the
            // gate recorded). M1/M2: this one load.
            if (frPushed && hg_pend_m3()) hg_pend_fence(gXdCmToken.seq, frVramOff, frWant);
            // 0.0.423 (KEYSTONE-A-PRIME) — THE SAME OPTIONAL HARDENING 0.0.431 added, kept for the same
            // reason: n48_fr_push's own store of the new entry's `state` is a plain write inside the pure function
            // (gfx_flightring.h), ordered before this fence by nothing but program order on this one thread. This
            // SEQ_CST fence is the RELEASE half of the ring's cross-thread contract (gfx_flightring.h's own comment
            // on n48_fr_entry), making the publish visible to hook_unmapVA's matching ACQUIRE fence independently of
            // any lock, and - as in 0.0.431 - it is defense in depth: `ks_revalidate`'s own lock already orders the
            // stamp before the keystone's marker read on this same call chain.
            __atomic_thread_fence(__ATOMIC_SEQ_CST);
            (void)frIdx;
            // 0.0.446 ( fix (1)): gKsLastFlightSeq is NO LONGER set here, at the push (PENDING) - the
            // keystone has not run yet and may still refuse this frame, and a refused seq must never be named "the
            // newest flight". It is set at the COMMIT mark in hook_gfxCommitIB (n48_fr_commit_mark).
            if (!frPushed) {
                // 0.0.444 (an internal review note (B) item 5(i)) — FAIL CLOSED. `live` already required
                // `!n48_fr_full(&gKsRing)` (c.ring_full, above), so the gate itself should have refused this frame
                // at N48_CM_RING_FULL had the ring been full at that same instant. Reaching here means the ring
                // filled in the narrow window between the gate's read and this write - nothing in this
                // single-threaded call path can do that today, but it is now HANDLED rather than assumed
                // unreachable: THE FRAME IS NEUTERED. Every field a downstream reader could mistake for "this frame
                // committed" is cleared, `reason` is forced to RING-FULL (counted below, in place of OK - never
                // counted as a commit), the shot's SPENT line is never printed (guarded below by `ringPushed`), and
                // the return at the tail is forced to 0 - the SAME neutering path a keystone-refused or
                // token-mismatched frame takes. The budget charge itself is NOT refunded (n48_cm_shot_spend already
                // ran): a wasted spend still costs budget, exactly as gfx_commit.h's own 2a documents for a frame
                // neutered at the hook.
                ringPushed = false;
                const uint32_t failedSeq = gXdCmToken.seq;
                reason = N48_CM_RING_FULL;
                gXdCmGateSeq = 0u;
                gXdCmToken = n48_cm_token {};
                if (gXdF828GateOk) gXdF828GateOk = 0u;
                gFsPend.active = 0u;
                gFsPlanePend = 0u;
                gFs85.s3_pend = 0u;   // build 0.0.530: nor is an S3 source fill
                HWLOG("flightring: *** PUSH REFUSED AT THE SPEND *** token seq %u - the ring was full at the write "
                      "despite the gate's own ring_full rung answering clear. THE FRAME IS NEUTERED (counted "
                      "RING-FULL): nothing of this frame is tracked, recorded or reported as spent.", failedSeq);
            }
        }
        // 0.0.391 ( condition 6 /) — THE REWORD. Through 0.0.390 this line ended "NO OTHER FRAME can be
        // handed COMMIT from this moment", which is TRUE at budget 1 and A LIE at any budget above it: n48_cm_shot_spend
        // leaves the state ARMED while `spent < budget`, so the next frame that clears every rung commits too. asked
        // for the reword and 0.0.390 did not do it. The line now READS THE BUDGET rather than asserting a consequence of
        // one value of it, and it says which of the two worlds this boot is in, in words, from the same numbers.
        // 0.0.444 (item 5(i)): NEVER printed when the ring push itself failed - this frame was not handed COMMIT,
        // whatever the (unrefunded) budget ledger says.
        if (ringPushed) { const uint32_t bud = n48_cm_shot_budget_of(&gXdShot), left = n48_cm_shot_left(&gXdShot);
          // C5 part 2 (an internal design note Q2/Q3, build 0.0.460) — THE FIRST PLANE COMMIT STARTS T, and
          // this arm's own commit/log bookkeeping runs here, at the SAME instant a real spend was actually charged
          // and tracked (ringPushed). `gXdBuild.plane` is the SAME in-force-PS-identity flag n48_fs_plane_step
          // already reads for the second window - "switch 35's window" the design names.
          if (gXdShot.cont) {
              gXdContLog.commits++;
              // build 0.0.473 item 2 — THIS COMMIT'S ROUTINE LINES ARE PRINTED IN FULL OR NOT AT ALL, decided
              // ONCE here (the first N48_CM_CONT_LOG_FULL_COMMITS commits of the arm) and read by every routine line
              // of the same commit: the SPENT line below, and the keystone's and hook_gfxCommitIB's lines after it.
              gXdContLog.commitFull = n48_cm_cont_log_take(1u, &gXdContLog.fullCommits, N48_CM_CONT_LOG_FULL_COMMITS,
                                                           nullptr);
              gXdContLastCommitUs = gXdShotSpentUs;
              // M1 (0.0.462 review) — cont_start ALREADY RAN, above, before the spend was judged; this only
              // prints the line, gated on THIS frame's own flag (never re-calling n48_cm_shot_cont_start, which
              // would be a harmless no-op by now but would also be the exact shape the review's own bug had:
              // start-then-print split across two separate calls that could disagree).
              if (contStartedThisFrame) {
                  HWLOG(N48_CM_CONT_START_FMT, gXdCmToken.seq, (unsigned long long)gXdShot.cont_start_us,
                        (unsigned long long)gXdShot.cont_t_us, gXdShot.cont_n, gXdShot.spent - 1u);
                  navi48_mmhold_snapshot("START");   // build 0.0.531 item 4 (log-only)
                  pf_arm_start();                    // build 0.0.540 (switch 96): the START snapshot (ON only)
                  wc98_arm_start();                  // build 0.0.541 (switch 98): its counters' START snapshot (nothing while OFF)
                  hm100_arm_start();                 // build 0.0.543 item A (switch 100): its counters' START snapshot (nothing while OFF)
                  wo99_arm_start();                  // build 0.0.541 item 6 (switch 99): its counters' START snapshot
                  n48_p87_arm_reset(&gP87);          // build 0.0.531 item 4b: switch 87's T# lines start a new arm
              }
          }
          // C5 part 2 (Q3) — THE FIRST K = 8 COMMITS OF A CONTINUOUS ARM IN FULL; THEN THE PERIODIC SUMMARY. A
          // one-shot (`gXdShot.cont` 0) always prints in full - 0.0.451's own line, untouched.
          // build 0.0.473 item 2: the same K, now through this commit's own `commitFull` (xd_cont_commit_line
          // counts the suppressed line itself), so the SPENT line and every other routine line of this commit agree.
          const bool contFull = xd_cont_commit_line();
          if (contFull) {
              HWLOG(N48_CM_SPENT_FMT, n48_cm_reason_name(reason), gXdCmToken.seq, (unsigned long long)va, c.n, c.nib, c.nseg,
                    n48_cm_kind_name(c.seg_kind), bud, gXdShot.spent, left,
                    left ? N48_CM_SPENT_MORE : N48_CM_SPENT_DONE);
          }
          // C5 part 2 (Q3) — THE PERIODIC SUMMARY: every kXdContLogSummaryEvery commits OR kXdContLogSummaryUs,
          // WHICHEVER COMES FIRST, and never for a one-shot.
          // M3 (0.0.462 review) — NO LONGER GATED ON `!contFull`. Through 0.0.461 the summary was skipped
          // entirely for the first kXdContLogFullCommits (8) commits, so a run whose commits never leave that
          // window before it stops - Q5's own "expect about 4-10 commits in 5 s" for 10a - could reach the
          // 1-second time trigger while still "full" and print NOTHING until the (now also added, M3) stop-time
          // summary. The K=8 full-line cap and the periodic summary are now independent: a commit can be BOTH
          // logged in full (its own SPENT line) AND cause a summary to print, if the time trigger lands on it.
          if (gXdShot.cont &&
              (gXdContLog.commits - gXdContLog.lastSummaryCommit >= kXdContLogSummaryEvery ||
               (gXdShotSpentUs && n48_cm_cont_summary_baseline(gXdContLog.lastSummaryUs, gXdShot.cont_start_us) &&
                gXdShotSpentUs >= n48_cm_cont_summary_baseline(gXdContLog.lastSummaryUs, gXdShot.cont_start_us) &&
                gXdShotSpentUs - n48_cm_cont_summary_baseline(gXdContLog.lastSummaryUs, gXdShot.cont_start_us) >=
                    kXdContLogSummaryUs))) {
              xd_cont_print_summary(gXdShot.cont != 0u);
              gXdContLog.lastSummaryCommit = gXdContLog.commits;
              gXdContLog.lastSummaryUs = gXdShotSpentUs;
          }
        }
    }
    gXdCm.attempts++;
    if (reason < N48_CM_REASONS) gXdCm.byReason[reason]++;
    if (reason == N48_CM_OK) gXdCm.commits++;
    // 0.0.401: the refused-until-ready count for the `lutfill:` report line. Read-only accounting; the
    // gate already decided. Zero on every boot that does not throw switch 32.
    if (reason == N48_CM_LUT_NOT_READY) gLutD.refusedUntilReady++;
    gXdCm.lastReason = reason; gXdCm.lastDetail = detail; gXdCm.lastFirstBad = firstBad;
    gXdCm.lastVa = va; gXdCm.lastN = n; gXdCm.lastNseg = c.nseg;

    if (dry) {
        // THE REWRITE PROBE: what the gate would answer if this frame were judged ARMED and the write had been made.
        // ONE field is FORCED and it is named here, because a probe that hides what it assumed is not a measurement: `arm`
        // (the rehearsal is what an UNARMED boot runs). build 0.0.457 item 3: the verdict is NO LONGER
        // forced to TRANSLATE - through 0.0.456 it was, so this probe skipped the verdict rung and decide46's "rewrite probe
        // answers" lines could not show whether a frame would commit (every one of its two-head frames was target-in-vram).
        // `probe.verdict` is now `c.verdict`, the frame's REAL verdict, and `wrote`/`wrote_ib[k]` are the writes the
        // translated lengths say the armed path would make (n48_cm_rehearse_wrote; 0.0.456 set `wrote = c.n` and left every
        // `wrote_ib[k]` 0, so a two-head frame could only answer write-short). This is NOT a commit and cannot become one -
        // it is a copy, it is never returned, and gXdCmToken is not touched by this branch.
        static n48_cm_frame probe;
        probe = c;
        probe.arm = N48_SD_ARM_COMMIT;
        n48_cm_rehearse_wrote(&probe);
        const n48_cm_token ptok { info, va, stamp, n, nib, n48_cm_seq_next(gXdCmSeq) };
        probe.token_ok = n48_cm_token_match(&ptok, &ptok);
        uint32_t pd = 0;
        const uint32_t pr = n48_cm_gate(&probe, &pd);
        if (pr == N48_CM_OK) gXdCm.dryClean++; else gXdCm.dryDirty++;
        uint64_t dd = 0u;
        const uint32_t dr = n48_dep_check(&dw, &dd);
        if (gXdCm.dryRuns <= 12u)
            // 0.0.370: the format is N48_CM_REHEARSAL_FMT in gfx_commit.h, where gfx_commit_test bounds its
            // worst case under n48log's 512-byte cap. Adding `seg_kind` took it to the cap; is what that costs.
            HWLOG(N48_CM_REHEARSAL_FMT,
                  (unsigned long long)va, n, c.nseg, n48_cm_kind_name(c.seg_kind), c.pages, c.sys_pages, c.got, c.back_sys_pages,
                  c.mismatch, firstBad, n48_cm_reason_name(pr), pd, n48_dep_reason_name(dr), (unsigned long long)dd, c.dep_ok, arm);
        // build 0.0.457 item 3 — THE HONEST ANSWER, ON ITS OWN LINE. n48_cm_rehearse asks the armed path's
        // pre-write predicate (n48_cm_live: the `live` expression above, clause for clause - the armed line is left exactly
        // as 0.0.456 wrote it and gfx_commit_test pins both) and its OWN gate over this probe, and names the first rung that
        // refuses, or WOULD-COMMIT. The fill/plane windows (switches 33/35) step only at COMMIT and
        // are not modelled, so while either is on nothing is called WOULD-COMMIT. READ-ONLY: counters and one capped line.
        const uint32_t rhWin = (gFs.on || gFs.plane_on) ? 1u : 0u;
        const uint32_t rhMd = (gMdMode == N48_MD_MODE_ENFORCE) ? 1u : 0u;
        uint32_t rhGate = 0u, rhDetail = 0u;
        const uint32_t rh = n48_cm_rehearse(&probe, gXdBuild.ok ? 1u : 0u, rhMd, gXdBuild.md_ok ? 1u : 0u, rhWin,
                                            &rhGate, &rhDetail);
        gXdRh.asks++;
        if (rh < N48_CM_RH_REASONS) gXdRh.by[rh]++;
        bool rhLine = false;
        if (gXdRh.lines < kXdRhLines) { gXdRh.lines++; rhLine = true; }
        else if (c.mib && gXdRh.mibLines < kXdRhMibLines) { gXdRh.mibLines++; rhLine = true; }
        else if (rh == N48_CM_RH_WOULD && gXdRh.wouldLines < kXdRhWouldLines) { gXdRh.wouldLines++; rhLine = true; }
        if (rhLine) {
            const uint32_t tvFresh = (gTvFrame.frame == gXdC.judged + 1u) ? 1u : 0u;
            HWLOG(N48_CM_WOULD_FMT, (unsigned long long)gXdRh.asks, (unsigned long long)(gXdC.judged + 1u), c.nib, c.nseg,
                  n48_cm_kind_name(c.seg_kind), n48_xv_reason_name(probe.verdict),
                  rh == N48_CM_RH_WOULD ? "WOULD-COMMIT" : "REFUSED at ",
                  rh == N48_CM_RH_WOULD ? "" : rh == N48_CM_RH_VERDICT ? n48_xv_reason_name(probe.verdict)
                                        : rh == N48_CM_RH_GATE ? n48_cm_reason_name(rhGate) : n48_cm_rh_name(rh),
                  rhDetail, gXdBuild.ok ? 1u : 0u, c.dep_ok, n48_dep_reason_name(dr), rhMd, gXdBuild.md_ok ? 1u : 0u,
                  c.ring_full, n48_cm_reason_name(rhGate), c.mib_req_switch, gXdShotBudget, tvFresh,
                  tvFresh ? gTvFrame.why : 0u, rhWin);
            // build 0.0.523 (item 12(b)): the dep label's segment-refused attribution, only when the label is
            // consumer-inputs-unproven and a segment of THIS frame set the D4' union's `over` (decision-inert).
            if (dr == N48_DEP_CONSUMER_UNPROVEN && gXpD4Over.frame == gXdC.judged + 1u &&
                (gXpD4Over.cg || gXpD4Over.xl || gXpD4Over.other))
                HWLOG(N48_CG_WOULD_SEG_FMT, (unsigned long long)gXdRh.asks, (unsigned long long)(gXdC.judged + 1u),
                      gXpD4Over.cg ? n48_cg_reason_name(gXpD4Over.cgFirst) : "-", gXpD4Over.cg, gXpD4Over.cgFirstSeg,
                      gXpD4Over.xl, gXpD4Over.other);
        }
    } else if (live && reason != N48_CM_OK && xd_cont_refusal_line()) {   // 0.0.473 item 2: per-arm capped
        HWLOG("gfx-commit: REWRITE REFUSED at %s (detail %#x) - VA %#llx len %u, %u segment(s), pages %u host %u, wrote %u, "
              "read back %u, mismatched %u (first at %u). THE FRAME IS NEUTERED; an IB that did not read back clean never "
              "reaches the CP.", n48_cm_reason_name(reason), detail, (unsigned long long)va, n, c.nseg, c.pages,
              c.sys_pages, c.wrote, c.got, c.mismatch, firstBad);
    }
    // C5 part 1 (hardening, an internal design note Q2) — TIED TO THE SPEND. `reason == N48_CM_OK` alone used to
    // be reported as a commit; now it is one only when this call's OWN n48_cm_shot_spend also answered 1.
    // 0.0.444 (item 5(i)) — AND TO THE RING PUSH. A charged spend whose own flight could not be tracked is not a
    // commit either: the caller (gfxsrc_decide_frame's `commitOk`) must see 0, so the ledger feed refuses
    // (n48_dl_feed's own commit_ok gate) and the frame's action falls to NEUTER, exactly as a keystone refusal does.
    return (spent && ringPushed) ? 1u : 0u;
}

// The `d4:` line (D4-PRIME item J), printed by `gfxneuter 40` and (build 0.0.494) by `gfxneuter 61`. 0.0.494 appends
// switch 61's state and its two tallies (image entries folded in judged frames; judged unions complete only because of
// the fold). `why` is the calling verb's own outcome text.
static void d4_report_line(const char *why)
{
    HWLOG("d4: D4' (`gfxneuter 40`) is %s%s. asks %llu, enumerated %llu, declined(row) %llu, "
          "declined(overflow) %llu, decl(dispatch) %llu, decl(conv) %llu, eval-us %llu, clause tally: clean %llu not-enum %llu list-over %llu "
          "R1-tiled %llu R2-page %llu R3-page %llu R3-witness %llu R3-memdst %llu R4-wait %llu R4-memdst %llu "
          "R3-inherited %llu, img-fold(61) %s%s, duplicates folded %llu, unions completed %llu.",
          gD4On ? "ON" : "OFF (default)", why,
          (unsigned long long)gXpD4.asks, (unsigned long long)gXpD4.enumerated,
          (unsigned long long)gXpD4.declRow, (unsigned long long)gXpD4.declOverflow,
          (unsigned long long)gXpD4.declDispatch, (unsigned long long)gXpD4.declConverted,
          (unsigned long long)gXpD4.evalUs,
          (unsigned long long)gXpD4.clause[N48_CP_OK], (unsigned long long)gXpD4.clause[N48_CP_NOT_ENUM],
          (unsigned long long)gXpD4.clause[N48_CP_LIST_OVER], (unsigned long long)gXpD4.clause[N48_CP_R1_TILED],
          (unsigned long long)gXpD4.clause[N48_CP_R2_PAGE], (unsigned long long)gXpD4.clause[N48_CP_R3_PTR_PAGE],
          (unsigned long long)gXpD4.clause[N48_CP_R3_WITNESS], (unsigned long long)gXpD4.clause[N48_CP_R3_MEMDST],
          (unsigned long long)gXpD4.clause[N48_CP_R4_WAIT], (unsigned long long)gXpD4.clause[N48_CP_R4_MEMDST],
          (unsigned long long)gXpD4.clause[N48_CP_R3_PTR_INHERITED],
          gD4FoldOn ? "ON" : "OFF", (gD4FoldOn && !gD4On) ? " (INERT: 40 is off)" : "",
          (unsigned long long)gXpD4.foldDup, (unsigned long long)gXpD4.foldCompleted);
}


// 0.0.395 (R5-REDESIGN.md v2 R5′): THE CALLBACK THE SHARED R5′ RESOLVER CALLS. gfx_dep.h's n48_r5_build_ib consumes a body
// the caller ALREADY read and n48_r5_resolve resolves its recorded destination VAs through this one - gfxc_page, the SAME
// walker every colour-target row already goes through - so the kext never re-reads an IB for R5′ ( binding fix 3). The
// host suite runs the SAME two functions with a fixture map, so a break in either is a test the suite catches.
struct R5Ctx {
    const GfxcVm *vm;
};

// Resolve one VA to a physical page through the frame's own vm. A failure returns 0, which the resolver turns into
// `tgts_resolved`/`memw_resolved` 0 - i.e. BLIND, never "not named".
static uint32_t r5_resolve_cb(void *ud, uint64_t va, uint64_t *page)
{
    Navi48MmSubScope mmSub(N48_MMT_D_TGT);   // build 0.0.515 D2: R5 / the ledger's target walk (DECIDE's `targets` only)
    R5Ctx *cx = static_cast<R5Ctx *>(ud);
    if (!cx || !cx->vm || !page) return 0u;
    uint64_t p = 0ull; bool sys = false;
    const bool ok = gfxc_page(*cx->vm, va & ~0xfffull, p, sys);
    if (ok) *page = p;
    return ok ? 1u : 0u;
}

// build 0.0.457 item 2: switch 54's resolver for n48_gcap_tv_resolve - gfxc_page over the frame's own vm, the walker
// the item loop's colour-target rows already use. A failure answers 0, which the rule turns into a refusal (N5).
static uint32_t tv_page_cb(void *ud, uint64_t va, uint32_t *isSys)
{
    Navi48MmSubScope mmSub(N48_MMT_D_TGT);   // build 0.0.515 D2: switch 54's per-draw target walk (DECIDE's `targets`)
    R5Ctx *cx = static_cast<R5Ctx *>(ud);
    if (isSys) *isSys = 0u;
    if (!cx || !cx->vm) return 0u;
    uint64_t p = 0ull; bool sys = false;
    const bool ok = gfxc_page(*cx->vm, va & ~0xfffull, p, sys);
    if (isSys) *isSys = sys ? 1u : 0u;
    return ok ? 1u : 0u;
}

// build 0.0.523 (switch 77, gfx_rnforgive.h) — SAVE: a frame the COMMIT gate answered yes for (commitOk, which implies
// TRANSLATE: n48_cm_gate refuses N48_CM_NOT_ARMED / N48_CM_NOT_TRANSLATE first, and `action` is checked here as well), with its
// gate seq, the consumer path (28) and R5′ (30) on and an arm scope: its R5′ record - built IB by IB in the read loop exactly
// as for every frame - is resolved EXACTLY as the held-back note site resolves it (n48_r5_resolve through r5_resolve_cb, the
// short-read rule), with `out_of_scope` forced 0 (a committed WindowServer frame is never BOUNDED), and saved under its gate
// seq and the current scope. Nothing is noted and nothing is granted here. NOINLINE: gfxsrc_decide_frame carries no local.
static __attribute__((noinline)) void gfxsrc_rn_save(const GfxcVm &vm, uint32_t nib, uint32_t shortRead, uint32_t action,
                                                     uint32_t commitOk)
{
    if (!gRnOn || !commitOk) return;
    if (action != N48_SD_ACT_TRANSLATE || !gXdCmGateSeq || !gXpOn || !gR5On || !gXpScopeSeq) { gRn.saveMiss++; return; }
    n48_r5_frame &r5f = gR5fScratch;
    r5f.out_of_scope = 0u;
    R5Ctx r5c { &vm };
    n48_r5_resolve(&r5f, r5_resolve_cb, &r5c);
    if (shortRead) r5f.ib_ok = 0u;
    (void)n48_rn_save(&gRnStore, &gRn, gXdCmGateSeq, gXpScopeSeq, nib, &r5f);
}
// build 0.0.523 (switch 77) — DRAIN: under gXdLock, at the top of a judged frame, AFTER n48_dl_unfeed_drain and the
// gXpScopeSeq assignment, BEFORE the read loop, the policy and the gather. The ONLY writer of gRn.forgiven. Per grant, one line
// (the first 16 per boot).
// 0.0.523 fix pass MUST-FIX 1: each found record's own un-feed, under gXdLock, BEFORE its note and grant (n48_dl_unfeed_tok
// is idempotent: the retire site's queued un-feed of the same token then removes nothing).
static void rn_unfeed_cb(void *, uint32_t seq) { if (gXdDescPort) (void)n48_dl_unfeed_tok(&gXdLed, seq); }
static __attribute__((noinline)) void gfxsrc_rn_drain(void)
{
    (void)n48_rn_drain(&gRnQ, &gRnStore, &gR5Ring, gXpScopeSeq, gXdC.judged + 1u, &gRn, &rn_unfeed_cb, nullptr);
    // build 0.0.548 item D: a drained record noted BLIND gets switch 104's first-BLIND line too (same budget, every mode).
    for (uint32_t i = 0; i < gRn.b_n && i < N48_RN_GRANT_LOG; i++)
        if (gRn.b_slot[i] < N48_RN_STORE) r5w_first_blind(&gRnStore.r[gRn.b_slot[i]].f, nullptr, gRn.b_nib[i], -1, "rn77-drain", 0u, 0u);
    for (uint32_t i = 0; i < gRn.g_n && i < N48_RN_GRANT_LOG; i++) {
        if (gRnGrantLines >= 16u) break;
        gRnGrantLines++;
        HWLOG(N48_RN_GRANT_FMT, gRn.g_seq[i], gRn.g_nib[i], gRn.g_pages[i], gXpScopeSeq, (unsigned long long)gGn.ibs,
              (unsigned long long)gRn.forgiven);
    }
}

// build 0.0.523 (RING-NEUTER-FORGIVE.md item 12(d)) — THE MID-ARM RESPROV LINE, under gXdLock after the pending queue's
// drain: every 512th judged frame, at most 16 per arm (the arm's identity: gXdShot.armed_at_us). Decision-inert.
static uint64_t gRpMidArm = ~0ull;
static uint32_t gRpMidLines = 0u;
static __attribute__((noinline)) void gfxsrc_rp_mid_line(void)
{
    const uint64_t fr = gXdC.judged + 1u;
    if (fr % 512ull) return;
    if (gRpMidArm != gXdShot.armed_at_us) { gRpMidArm = gXdShot.armed_at_us; gRpMidLines = 0u; }
    if (gRpMidLines >= 16u) return;
    gRpMidLines++;
    HWLOG(N48_RP_MID_FMT, (unsigned long long)fr, gXdRp.n, (unsigned long long)gXdRp.asked, (unsigned long long)gXdRp.proven,
          (unsigned long long)gXdRp.stale, (unsigned long long)gXdRp.walkRefused, (unsigned long long)gXdRp.recorded,
          (unsigned long long)gXdRp.refused[N48_RP_REC_UNVERIFIED], (unsigned long long)gXdRp.sweeps,
          (unsigned long long)gXdRp.sweepDropped, (unsigned long long)gXdRpQ.queued, (unsigned long long)gXdRpQ.drained,
          (unsigned long long)gXdRpQ.raced, (unsigned long long)gXdRpQ.dropped);
}

// ═══════════════════════════════════════════════════════════════════════════════════════════════════════════════════
// build 0.0.525 (switch 80, gfx_cycle80.h) — THE JUDGE'S HALF, under gXdLock (gfxsrc_decide_frame). Reached only while switch
// 80 is ON or SHADOW (every call site tests c80_mode() first). The inputs are filled at the call site into gC80J (file scope: the
// submit path's frame must not grow).
static struct { uint64_t ctx, frame, tgtVa, tgtVoff, fbStart, vramSize; uint32_t isShape, commit, gateSeq, tgtN, tgtOk, tgtSys,
                tgtVoffOk, held; } gC80J;
static char gC80Buf[480];                 // the bare verb's copy dump (verb context)
// The ledger's size for a layer's VA (n48_dl_ent.size, the entry of the same ctx whose range holds it); 0 = absent.
static uint64_t c80_led_extent(uint64_t ctx, uint64_t va)
{
    for (uint32_t q = 0; q < gXdLed.n && q < N48_DL_MAX; q++) {
        const n48_dl_ent &e = gXdLed.e[q];
        if (e.ctx == ctx && e.size && va >= e.va && va - e.va < e.size) return e.size;
    }
    return 0ull;
}
// After the COMMIT gate and switch 73's step: the queue first (C4, unjudged, the verb's reset), then THIS frame - a P's judgement
// (C2 + C5, into its p73 slot) or a committed writer (C3).
static __attribute__((noinline)) void c80_judge(const uint64_t *hVa, const uint64_t *hPage, const uint32_t *hRes,
                                                const GfxcVm *vm)
{
    __atomic_store_n(&gC80Judged, 1u, __ATOMIC_RELAXED);
    (void)n48_c80_drain(&gC80, &gC80Q, &gP73);
    n48_c80_scope(&gC80, gXpScopeSeq);
    const uint32_t nh = gC80J.held < 8u ? gC80J.held : 8u;
    const uint64_t p0 = (nh && hRes[0]) ? hPage[0] : 0ull;
    if (!n48_c80_is_p(&gC80, gC80J.isShape, gC80J.tgtN, gC80J.ctx, p0, nh ? hVa[0] : 0ull)) {
        (void)n48_c80_writer(&gC80, gC80J.ctx, hVa, hPage, hRes, nh, gCy515.ws, gCy515.nws < N48_CY_WS_MAX ? gCy515.nws : N48_CY_WS_MAX,
                             gC80J.commit, gC80J.commit ? gC80J.gateSeq : 0u);   // FIX PASS (SHOULD): credit from the union
        return;
    }
    n48_c80_pin in {};
    in.ctx = gC80J.ctx; in.frame = gC80J.frame; in.plane = gC80J.tgtVa; in.dslot = N48_C80_NOSLOT;
    in.seq = gC80J.commit ? gC80J.gateSeq : 0u;
    in.in_ok = n48_c80_p_input(&gC80, &in.in_va);   // C2 BY CONTENT; FIX PASS MF-3: exactly ONE plane-shaped pair this frame
    if (in.in_ok && in.in_va && vm) {
        uint64_t pg = 0ull; bool sys = false;
        const bool ok = gfxc_page_sub(N48_MMT_D_TGT, *vm, in.in_va & ~0xfffull, pg, sys);
        in.page_ok = (ok && !sys && pg) ? 1u : 0u;
        in.in_page = in.page_ok ? pg : 0ull;
        in.extent = c80_led_extent(in.ctx, in.in_va);
    }
    uint32_t slot = N48_P73_SLOTS;
    if (gP73On) {
        const uint64_t key = n48_p73_key(gC80J.tgtVa, gC80J.tgtVoff, gC80J.tgtOk, gC80J.tgtSys, gC80J.tgtVoffOk);
        slot = n48_p73_find(&gP73, key);
    }
    n48_c80_pout o {};
    const uint64_t ev0 = gC80.evicted;
    (void)n48_c80_p(&gC80, &in, gP73On ? &gP73 : nullptr, slot, &o);
    if (gC80.evicted != ev0 && !gC80.evictLogged) {   // FIX PASS (SHOULD): the eviction, logged once
        gC80.evictLogged = 1u;
        HWLOG(N48_C80_EVICT_FMT, (unsigned long long)gC80.pJudged, (unsigned long long)gC80.evicted, o.layer,
              (unsigned long long)o.layerVa, (unsigned long long)o.page);
    }
    if (n48_c80_line_due(&gC80, o.verdict, o.changed, latch_now_us()))
        HWLOG(N48_C80_LINE_FMT, n48_c80_mode_name(c80_mode()), (unsigned long long)in.frame, in.seq,
              (unsigned long long)in.plane, o.layer, (unsigned long long)o.layerVa, (unsigned long long)o.page,
              n48_c80_verdict_name(o.verdict), o.w, o.c, o.h, (unsigned long long)o.hFirst, o.u, n48_c80_state_name(o.state));
}
// The R5' note site (a held-back frame, after n48_r5_resolve): `r` null = no R5' record (switch 28 OFF).
// cyc515's write set for THIS frame (gCy515, filled by cy515_ib in the same read loop) is handed in too: C3's 0.0.525 finding.
static __attribute__((noinline)) void c80_heldback(const n48_r5_frame *r, uint32_t trunc, uint64_t ctx)
{
    (void)n48_c80_held(&gC80, r, trunc, gCy515.ws, gCy515.nws < N48_CY_WS_MAX ? gCy515.nws : N48_CY_WS_MAX,
                       (gCy515.ws_unknown || gCy515.ws_over) ? 1u : 0u, ctx, gXdC.judged + 1u);
}
static void c80_report_line(const char *how)
{
    const uint32_t m = c80_mode();
    HWLOG(N48_C80_FMT, n48_c80_mode_name(m), how,
          (m != N48_P73_C80_OFF && !gP73On) ? "; INERT: switch 73 is OFF (no present is held)" : "",
          (m != N48_P73_C80_OFF && !gXpOn) ? "; 28 is OFF: every held-back frame gives every layer an unknown" : "",
          (unsigned long long)gC80.pJudged, (unsigned long long)gC80.pComplete, (unsigned long long)gC80.pIncomplete,
          (unsigned long long)gC80.pUndet, (unsigned long long)gC80.pUndetInput, (unsigned long long)gC80.pUndetFull);
    HWLOG(N48_C80_FMT2, (unsigned long long)gC80.pFirstSight, (unsigned long long)gC80.stateChanges,
          (unsigned long long)gP73.held[N48_P73_HOLD_INCOMPLETE], (unsigned long long)gP73.c80WouldHold, gC80.lines,
          (unsigned long long)gC80.linesSuppressed, (unsigned long long)gC80.wrCommitted, (unsigned long long)gC80.unjudged,
          (unsigned long long)gC80.extentAssumed, (unsigned long long)gC80.resets, (unsigned long long)gC80Cp.n,
          (unsigned long long)gC80.crossDirty, (unsigned long long)gC80.crossUnknown);
    HWLOG(N48_C80_FMT3, (unsigned long long)gC80.heldReadable, (unsigned long long)gC80.wrHeld,
          (unsigned long long)gC80.heldWsOnly, (unsigned long long)gC80.heldBounded, (unsigned long long)gC80.heldBlind,
          (unsigned long long)gC80.heldTrunc, (unsigned long long)gC80.heldWsUnknown, (unsigned long long)gC80.heldNoRecord,
          (unsigned long long)gC80.lost, (unsigned long long)gC80.lostUnknown, (unsigned long long)gC80.demoted,
          (unsigned long long)gC80.demotedLate, (unsigned long long)gC80.evicted);
    for (uint32_t i = 0; i < N48_C80_LAYERS; i++) {
        const n48_c80_layer &e = gC80.L[i];
        if (!e.used) continue;
        HWLOG(N48_C80_LAYER_FMT, i, (unsigned long long)e.ctx, (unsigned long long)e.va, (unsigned long long)e.page,
              (unsigned long long)e.extent, n48_c80_state_name(e.state), e.w, e.c, e.h, e.u, (unsigned long long)e.heldArm,
              (unsigned long long)e.heldLastP, (unsigned long long)e.pSeen, (unsigned long long)e.pComplete,
              (unsigned long long)e.pIncomplete);
    }
    // the copy ring, oldest first, 8 entries per line
    const uint64_t n = gC80Cp.n, first = n > N48_C80_COPIES ? n - N48_C80_COPIES : 0ull;
    for (uint64_t a = first; a < n; a += 8u) {
        uint32_t used = 0u;
        gC80Buf[0] = '\0';
        const uint64_t b = (a + 8u < n) ? a + 8u : n;
        for (uint64_t k = a; k < b; k++) {
            const n48_c80_copy &e = gC80Cp.r[k % N48_C80_COPIES];
            const int w = snprintf(gC80Buf + used, sizeof(gC80Buf) - used, N48_C80_COPY_ENT, (unsigned long long)e.present,
                                   (unsigned long long)e.key, e.seq, (char)e.buf, n48_c80_verdict_char(e.verdict));
            if (w <= 0 || (size_t)w >= sizeof(gC80Buf) - used) break;
            used += (uint32_t)w;
        }
        HWLOG(N48_C80_COPY_FMT, (unsigned long long)a, (unsigned long long)(b - 1u), gC80Buf);
    }
}

// Gather one frame and decide. Returns the ACTION (n48_sd_action); the verdict and its key are counted here.
static uint32_t gfxsrc_decide_frame(const uint8_t *info, uint32_t shapeOk, uint32_t n, const WsFrame *wf) {
    if (gXdArm == N48_SD_ARM_OFF || !gXdIb || !gXdPgm || !gXdLock || !gXdScOpen)
        return n48_sd_action(N48_SD_ARM_OFF, shapeOk, N48_XV_ARMED_OFF, 0);
    if (!IOLockTryLock(gXdLock)) {
        gXdC.busy++;
        if (__atomic_load_n(&gP86InLock, __ATOMIC_RELAXED)) gP86.decideBusyByUs++;   // build 0.0.531 (log-only): switch 86 held it
        return n48_sd_action(N48_SD_ARM_OFF, shapeOk, N48_XV_ARMED_OFF, 0);
    }
    Navi48MmTakerScope mmTaker(N48_MMT_DECIDE);   // build 0.0.514 A3: the frame's IB reads and scans (policy/commit nest inside)
    // 0.0.371 — THE ARM LEVEL THIS FRAME IS JUDGED AT, decided UNDER gXdLock and nowhere else. `gXdArm` is the
    // level the operator set; `arm` is what this frame may use, and n48_cm_shot_level hands out COMMIT only while the
    // one-shot is ARMED and WindowServer's binding has not been replaced or lost since. Because every frame that can reach
    // the commit path takes this lock, and the spend happens under the same lock, no two frames can both be handed COMMIT.
    // The catch-all finish is here too: if some path out of the hook never reached xd_shot_finish, the NEXT judged frame
    // puts the level back before it is read. Both are no-ops in every build state but an armed one.
    xd_shot_finish("at the next judged frame");
    // build 0.0.495 (a): switch 62 latched and the heap generation recorded for THIS frame, before any program is read.
    hg_frame_begin_pass();
    // =====================================================================================================================
    // C5 part 2 (an internal design note Q2, build 0.0.460; F3, 0.0.461 REVIEW) — THE JUDGED-FRAME-TOP
    // CONTINUOUS STOP SEQUENCE, MOVED BEFORE n48_cm_shot_level. Through 0.0.460 this ran AFTER `arm` was already
    // computed, so a stop detected on THIS frame still let it be judged at COMMIT: the rewrite was written, the
    // gate ran and logged GATE OK/BEFORE PUBLISHED, and gXdCm.commits++ - all AFTER the STOP line - with only
    // n48_cm_shot_spend's own refusal (SPENT is no longer ARMED) saving it from actually being counted spent. Now
    // it runs FIRST, so a stop this frame makes `arm` (computed below) already read DECIDE for THIS SAME frame.
    // Runs only while a CONTINUOUS arm stands (`gXdShot.cont && state == ARMED`) - a one-shot never reaches any of
    // this, which is the OFF identity for every boot that never throws switch 41. Order: T (or, mutually exclusive
    // with T by construction - F2(b) - the pre-plane bound) first, then the six snapshot-diff stops, priority
    // exactly as gfx_commit_test.cpp's decide_frame_top_reachability models it (withdrawal, the two keystone-defer
    // hazards, fence-late, fence-corrupt, out-of-order) - only ONE can win per judged frame (n48_cm_shot_stop is a
    // no-op once the state has left ARMED), so the order only matters when two conditions rise on the exact same
    // frame. Every comparison goes through gfx_commit.h's own n48_cm_shot_stop_if_t/_if_preplane/_if_rose, never a
    // hand-written `if (a > b)` here - see those functions' own comments for why.
    // =====================================================================================================================
    if (gXdShot.cont && gXdShot.state == N48_CM_SHOT_ARMED) {
        const uint64_t contNowUs = drain_now_us();
        xd_cont_stop_if(n48_cm_shot_stop_if_t(&gXdShot, contNowUs));
        // F2(b) (0.0.461 review) — THE HARD PRE-PLANE BOUND, independent of switch 35. Mutually exclusive with T
        // by construction (n48_cm_shot_stop_if_preplane only fires while cont_start_us is still 0).
        if (gXdShot.state == N48_CM_SHOT_ARMED)
            xd_cont_stop_if(n48_cm_shot_stop_if_preplane(&gXdShot, contNowUs));
        if (gXdShot.state == N48_CM_SHOT_ARMED) {
            // "plus one vm_fault_read per judged frame while armed" (Q2): read-only, and this IS what advances
            // gVmFaultLatched (vm_fault_read's own comment: it counts every read that saw a non-zero status).
            // SMALLER (0.0.461 review) — A FAULT ALREADY LATCHED BEFORE THE ARM MUST NOT STOP THE FIRST FRAME.
            // gVmFaultLatched is a COUNT OF READS THAT SAW NON-ZERO, not a level flag: the hardware register is
            // "first-fault latched" and stays set until `accel faultclear`, so if a fault predates the arm, EVERY
            // judged frame's own vm_fault_read call re-reads that SAME old status and increments the counter
            // again - a spurious "rise" on the very first frame even though nothing NEW happened. Comparing the
            // COUNT (as 0.0.460 did) cannot fix this; comparing the RAW STATUS can: `gXdContArmSnap.vmFaultLo` is
            // the raw low status word AT THE ARM, and the stop fires only on the TRANSITION clear-at-arm ->
            // latched-now, never merely "still latched" or "was already latched".
            uint32_t vfLo = 0u;
            const uint32_t vfOk = vm_fault_read(&vfLo, nullptr, nullptr, nullptr);
            if (vfOk && gXdContArmSnap.vmFaultLo == 0u && vfLo != 0u && gXdShot.state == N48_CM_SHOT_ARMED)
                xd_cont_stop_if(n48_cm_shot_stop(&gXdShot, N48_CM_STOP_VM_FAULT));
            if (gXdShot.state == N48_CM_SHOT_ARMED)
                xd_cont_stop_if(n48_cm_shot_stop_if_rose(&gXdShot, gXdContArmSnap.withdrawnWhileLive,
                                                         gKsD.withdrawnWhileLive, N48_CM_STOP_WITHDRAWAL));
        }
        // "freedUnderDefer OR latchedInWindow rising" (Q2): two counters, one stop reason. Ask freedUnderDefer
        // first and act on it immediately (xd_cont_stop_if); latchedInWindow is then asked ONLY if the shot is
        // still ARMED (freedUnderDefer did not fire) - never both, since a fired stop already moved the state and
        // a second n48_cm_shot_stop_if_rose call on it is defined to be an inert no-op.
        if (gXdShot.state == N48_CM_SHOT_ARMED)
            xd_cont_stop_if(n48_cm_shot_stop_if_rose(&gXdShot, gXdContArmSnap.freedUnderDefer, gKsD.freedUnderDefer,
                                                     N48_CM_STOP_DEFER_HAZARD));
        if (gXdShot.state == N48_CM_SHOT_ARMED)
            xd_cont_stop_if(n48_cm_shot_stop_if_rose(&gXdShot, gXdContArmSnap.latchedInWindow, gKsD.latchedInWindow,
                                                     N48_CM_STOP_DEFER_HAZARD));
        // F5 (0.0.461 review) — FENCE-LATE is now a dedicated per-entry counter (gXdContFenceLate4Polls, tracked
        // in the ring poll loop at 4 polls or 250 ms per COMMITTED entry), never gKsRing.expired (kKsFlightUs = 2
        // s, and it also fires for NOT_RUN expiries, which are labelled separately below and never stop the arm).
        if (gXdShot.state == N48_CM_SHOT_ARMED)
            xd_cont_stop_if(n48_cm_shot_stop_if_rose(&gXdShot, gXdContArmSnap.fenceLate4Polls, gXdContFenceLate4Polls,
                                                     N48_CM_STOP_FENCE_LATE));
        if (gXdShot.state == N48_CM_SHOT_ARMED)
            xd_cont_stop_if(n48_cm_shot_stop_if_rose(&gXdShot, gXdContArmSnap.fenceCorrupt,
                                                     gKsFenceCorrupt, N48_CM_STOP_FENCE_CORRUPT));
        if (gXdShot.state == N48_CM_SHOT_ARMED)
            xd_cont_stop_if(n48_cm_shot_stop_if_rose(&gXdShot, gXdContArmSnap.ringOutOfOrder,
                                                     (uint64_t)gKsRing.outOfOrder, N48_CM_STOP_OUT_OF_ORDER));
        // build 0.0.473 item 2 — THE SUMMARY ON THE CLOCK, NOT ONLY ON A COMMIT. Through 0.0.472 the periodic
        // summary was asked only at a commit, so a 60-s window with a quiet stretch printed nothing for as long as
        // nothing committed. Asked here too, on every judged frame while the arm still stands (the stops above have
        // run), with the SAME period and baseline as the per-commit trigger and its count trigger off (0): at most
        // one summary per kXdContLogSummaryUs whichever site asks, because both move the same lastSummaryUs.
        if (gXdShot.state == N48_CM_SHOT_ARMED &&
            n48_cm_cont_summary_due(gXdContLog.commits, gXdContLog.lastSummaryCommit, 0u, contNowUs,
                                    gXdContLog.lastSummaryUs, gXdShot.cont_start_us, kXdContLogSummaryUs)) {
            xd_cont_print_summary(true);
            gXdContLog.lastSummaryCommit = gXdContLog.commits;
            gXdContLog.lastSummaryUs = contNowUs;
        }
    }
    const n48_cm_ws_mark wsNow = xd_ws_mark();
    const uint32_t arm = n48_cm_shot_level(&gXdShot, gXdArm, &wsNow);
    if (gXdArm == N48_SD_ARM_COMMIT && arm != N48_SD_ARM_COMMIT) {
        // SMALLER (0.0.461 review) — A CONTINUOUS ARM'S OWN CANCEL IS A STOP (reason CANCELLED), not the one-shot's
        // ARMED -> CANCELLED terminal state: n48_cm_shot_cancel would leave `cont`/`cont_n`/etc. standing on a
        // shot that is no longer usable by anything (n48_cm_shot_level already reads CANCELLED as "not ARMED" for
        // every later frame, same as SPENT), and the design's own rule is "never SPENT -> OFF", not "never
        // CANCELLED" - so a continuous arm takes the SAME stop path everything else here does.
        if (gXdShot.cont) {
            if (gXdShot.state == N48_CM_SHOT_ARMED) xd_cont_stop_if(n48_cm_shot_stop(&gXdShot, N48_CM_STOP_CANCELLED));
        } else if (n48_cm_shot_cancel(&gXdShot)) {
            gXdArm = N48_SD_ARM_DECIDE;
            // 0.0.404: the cancellation ends the arm's reservation window too, so the policy-divisor bypass
            // cannot outlive the arm it was opened for. A no-op when switch 33 is off.
            n48_fs_clear(&gFs);
            HWLOG("gfx-commit: ONE-SHOT CANCELLED - WindowServer's binding moved under the arm and the level is back at "
                  "DECIDE. At arm time binds %llu rebinds %llu unbinds %llu gone %llu; now binds %llu rebinds %llu "
                  "unbinds %llu gone %llu. One NEW binding is allowed (the arm is set before `wskill`, when nothing is "
                  "bound yet); a REPLACED or LOST one is not, because the arm was granted against a world this is no "
                  "longer.",
                  (unsigned long long)gXdShot.ws.binds, (unsigned long long)gXdShot.ws.rebinds,
                  (unsigned long long)gXdShot.ws.unbinds, (unsigned long long)gXdShot.ws.gone,
                  (unsigned long long)wsNow.binds, (unsigned long long)wsNow.rebinds,
                  (unsigned long long)wsNow.unbinds, (unsigned long long)wsNow.gone);
        }
    }
    // M4-DESC-KEXT-PORT: the switch, read ONCE per frame, and the ledger brought up to date with the arm level and the epoch
    // BEFORE anything can ask it. Nothing here runs with the switch off.
    const uint32_t dp = gXdDescPort ? 1u : 0u;
    // build 0.0.485 — switch 58, read ONCE per frame and only meaningful with the descriptor path on. Its per-draw pass
    // state starts empty for every judged frame; OFF, `ledMid` is 0 and nothing below reads or writes gLedCbt/gLedPgx.
    const uint32_t ledMid = (dp && gLedMidOn) ? 1u : 0u;
    // build 0.0.544 (switch 103, ON / SHADOW, descriptor path on): read ONCE per frame. It needs the per-draw colour targets
    // too, so the same read-only pass fills gLedCbt (the ledger still reads it only under ledMid). OFF: 0, and nothing below runs.
    const uint32_t st103On = (dp && n48_st_active(st103_mode())) ? 1u : 0u;
    if (ledMid) n48_gcap_cbt_reset(&gLedCbt);
    if (st103On) n48_gcap_cbt_reset(&gSt103Cbt);   // build 0.0.544: switch 103's OWN per-draw target state (58's is untouched)
    if (st103On) st103_frame_top(gXdC.judged + 1u, arm == N48_SD_ARM_COMMIT ? 1u : 0u);
    ad112_frame_top();   // build 0.0.554 (switch 112): the arm scope, the frame's accounting; one test while 112 is OFF or inert
    uint32_t ctxSeq = 0u;
    bool ranPolicy = false;
    // build 0.0.474 item 1 (10B-COVERAGE.md Q4 item 4 contract (1), LOG-ONLY) — WHY nseg IS 0, this frame.
    // `xvSampledSkip` is set ONLY in the policy divisor's own skip branch below; `xvNsegCause`/`xvNsegClass` are
    // finalised once, right after the policy attempt (whether it ran or not), from f3_reader.h's pure classifier -
    // meaningful only when this frame's own verdict lands on segment-policy with nseg literally 0 (the WSF print
    // site's own gate, further below). Plain locals, same discipline as `ranPolicy` immediately above: this
    // function runs once per frame, so each call starts fresh.
    uint32_t xvSampledSkip = 0u;
    uint32_t xvNsegCause = N48_WSF_NSEG_NOT_ELIGIBLE;
    uint32_t xvNsegClass = N48_MIB_START_UNREAD;
    // 0.0.379: the sync is UNCHANGED - the same single read of gXdDpEpoch, handed to the same call. What is new is
    // that the epoch VALUE and `n` either side of it are kept, so the readout below can say whether this frame's sync threw
    // entries away. Read-only.
    uint32_t dpEp = 0u, ledBefore = 0u, ledAfter = 0u;
    // 0.0.382: with the deferred drain on, every unmap that found gXdLock busy is still waiting in the clear ring.
    // It is absorbed HERE, under gXdLock and BEFORE the sync and before anything in this frame can ask the ledger - the same
    // position in the frame the epoch bump used to act from, with the scope narrowed from "every context" to the unmap's own.
    if (dp && gXdDlDrain) xd_led_drain_locked();
    // 0.0.444 (an internal review note (B) item 9a) — THE UN-FEED QUEUE DRAINS HERE: under gXdLock, before the sync and
    // before anything in this frame can ask the ledger - the same position xd_led_drain_locked just took, and for
    // the same reason (hook_gfxCommitIB's three un-feed sites hold no lock and must never touch `gXdLed.e[]`
    // directly). Unconditional on `dp` exactly as the queue pushes themselves are gated on `gXdDescPort`.
    // 0.0.446 ( fix (5)): and when the queue LOST a token since the last drain (overflow), the drain clears
    // the whole ledger after applying the rest and counts it (gfx_desc_port.h n48_dl_unfeed_drain) - fail closed.
    if (dp) (void)n48_dl_unfeed_drain(&gXdLed, &gXdLedUnfeedQ);
    if (dp) { dpEp = gXdDpEpoch; ledBefore = gXdLed.n; n48_dl_sync(&gXdLed, arm, dpEp); ledAfter = gXdLed.n; }
    // 0.0.390 ( part 5 (iii)) — THE ARM SCOPE, derived from THE SAME PAIR n48_dl_sync scopes the producer
    // ledger by (the arm level for THIS frame and the descriptor epoch). A value that can never be 0 for a real arm, so
    // 0 stays "no scope" and n48_dep_arm_scope / n48_cp_arm_scope do nothing until the descriptor path is on.
    // One volatile load's worth of work, and only under the switch.
    if (gXpOn) gXpScopeSeq = dp ? ((arm + 1u) | (dpEp << 8)) : 0u;
    if (gRnOn) gfxsrc_rn_drain();   // build 0.0.523 (switch 77): after the un-feed drain and the scope, before anything asks
    if (dp && gXdResProv) gfxsrc_rp_drain_locked();   //: queued residency copies are in the table before anything asks
    if (dp && gXdResProv) gfxsrc_rp_mid_line();       // build 0.0.523 (item 12(d)): every 512th frame, <= 16 per arm
    int32_t pid = -1;
    char pname[20] = { 0 };
    uint32_t verdict = N48_XV_SHAPE, detail = 0;
    uint64_t key = 0;
    // build 0.0.517 — THE JUDGE NEVER STOPS. Through 0.0.516 a frame arriving once the judged count had
    // reached the cap was counted, NEUTERED unjudged and (a continuous arm only) stopped the arm with the frame-cap
    // stop reason; fc5 lost the judge at frame 4096, ~kill+76 s. The cap guarded no table (nothing here is indexed by the frame number), only the
    // judge's cost, so the verb's value is now a MARK: a frame past it is counted and judged exactly like frame 1.
    // A continuous arm keeps every other stop (N, T, withdrawal, defer hazard, VM fault, fence late/corrupt, order).
    if (n48_sd_past_mark(gXdC.judged, gXdFrameCap)) gXdC.pastMark++;
    static n48_xv_frame f;          // static, not stack: this runs deep in Apple's submit path, under gXdLock
    // 0.0.395 (R5-REDESIGN.md v2, "The cap"): 64 -> 512. The colour/depth items are pushed AFTER the packet loop, so a
    // frame past the old cap silently lost ALL its targets (141 of arm20's 265 IBs exceed 64 items; 135 lose every
    // target). 512 is the max with the filler fixed (261 measured). The EXISTING call below still passes 64, so its
    // output is unchanged; only the R5′ build uses the full array.
    static n48_gcap_item items[512];
    static uint64_t pgmVa[N48_XV_MAX_PGMS];
    uint32_t nva = 0;
    f = n48_xv_frame {};
    f.armed = 1;
    f.shape_ok = shapeOk;
    f.budget_left = 1;              // the verdict is "what this frame IS"; whether we may act on it is n48_sd_action's business
    // 0.0.405 (K1 — ): the identified-fill flag is cleared ONCE per frame, BEFORE the gather that sets it and
    // therefore before the policy divisor reads it. Through 0.0.404 the only writer was the policy, which the divisor
    // itself may sample away, so the flag it read could not name the frame. OFF, this is a store of 0 no reader changes.
    gXdFrameFill = 0u;
    GfxcVm vm {};
    uint64_t ib0Va = 0;             // 0.0.352: IB 0's VA, kept for the commit path's in-place rewrite
    // 0.0.352: THE PER-FRAME COLOUR TARGET. gXdTgt is global and deduplicated by (slot, VA), so until now no
    // frame could be attributed to a target: a run could say "these six addresses were seen" and never "frame 7 drew into
    // this one". That is the one instrument change the review of the target-in-vram rung asked for before anyone
    // narrows it, and it is read-only logging - the first target this frame names, its VRAM offset, and how many it named.
    uint64_t tgtVa = 0, tgtVoff = 0;
    uint32_t tgtN = 0, tgtSys = 0, tgtOk = 0, tgtVoffOk = 0;
    // 0.0.353 — X9: EVERY colour target this frame names, not just the first, because if we refuse the frame each
    // one of them is a surface left holding bytes nobody wrote. Held here and handed to the witness only once the ACTION is
    // known, so a frame we go on to translate never poisons its own successors.
    enum { kXdTgtHold = 8u };
    uint64_t hVa[kXdTgtHold] {}, hPage[kXdTgtHold] {};
    uint32_t hRes[kXdTgtHold] {}, hSys[kXdTgtHold] {}, hHeld = 0;
    uint32_t pShape = 0u;   // build 0.0.545: THE P recogniser's answer for this frame (n48_p73_is_p_shape), set after the IB loop
    // 0.0.391 ( condition 3 / gap A) — DID THIS FRAME'S OWN gcap SCAN OVERFLOW ITS 64-ITEM CAP? `gXdC.
    // scanOverflow` is a BOOT total and per IB, so it cannot answer that question for one frame, and's R5 asks for
    // "scan <= 64 items" of each NEUTERED frame. A frame whose items were truncated at the cap had colour targets and
    // programs the gather never examined, so its write-set is NOT known and it must be UNKNOWN - not `complete`.
    uint32_t scanOverFrame = 0u;
    // 0.0.396 ( binding fix 3): THE R5′ RECORD, BUILT FROM THE BODIES THIS LOOP ALREADY READS. `r5f` accumulates
    // one IB at a time, inside the loop below, from the gXdIb that gfxc_read just filled - so the kext never re-reads an IB
    // for R5′ (the 0.0.395 form re-read every IB page by page, doubling gGfxcRejRange/gGfxcRejMap and spending the
    // `gfxc-hostreject:` line cap). The whole accumulation runs only under `gfxneuter 28`; resolution runs only for a
    // held-back frame, at the note site below, so a translated frame costs no gfxc_page calls at all.
    n48_r5_frame &r5f = gR5fScratch; r5f = n48_r5_frame {};   /* STACK item 1: file-scope static, reset every pass */
    uint32_t r5ScanOver = 0u, r5ShortRead = 0u;
    uint64_t r5MaxItems = 0ull;
    cy515_begin(0u);   // build 0.0.515 (read-only): this frame's write set starts UNKNOWN until a reader is proven below
    if (c80_mode()) c80_frame_begin();   // build 0.0.525 (switch 80): this frame's reads start empty
    gfxsrc_c88_ct_begin();   // build 0.0.521 Part B (read-only): the content scan for S's draws starts empty for this frame
    if (shapeOk) {
        const uint32_t why = gfxsrc_reader_ws(info, n, wf, vm, pid, pname, sizeof(pname), &ctxSeq);   // 0.0.362: by owner
        f.reader_ok = (why == kReaderWsOwner) && vm.ok ? 1u : 0u;
        f.nib = n <= N48_XV_MAX_IBS ? n : N48_XV_MAX_IBS;
        if (f.reader_ok && n <= f.nib) cy515_known();   // build 0.0.515: every declared IB will be read below
        // 0.0.396: a submission declaring MORE IBs than `f.nib` read is a TRUNCATED record - BLIND, not
        // READABLE. `n` is the declared count; `f.nib` is what this loop will read.
        if (gXpOn) {
            r5f.ib_ok = (f.reader_ok && f.nib >= 1u) ? 1u : 0u;
            r5f.walk_ok = r5f.ib_ok; r5f.targets_ok = r5f.ib_ok; r5f.memw_ok = r5f.ib_ok;
            r5f.ib_over = (n > f.nib) ? 1u : 0u;
        }
        // 0.0.426 (MIB-COMMIT B0/B1): the switch, read ONCE here into the frame's local, and the concatenation cursor. With
        // `mib` 0 `mibOff` stays 0 and `dst` is `gXdIb` for every IB - the OFF path is 0.0.425's read for read.
        const uint32_t mib = (gXdMib && f.nib > 1u) ? 1u : 0u;
        gXdBuild.mib = mib;   // the policy/gate/rewrite read THIS frame's value, never a previous frame's
        if (mib) gXdMibS.frames++;   // the report's read-only census
        uint32_t mibOff = 0u;
        // build 0.0.457 item 2: switch 54, read ONCE per frame. OFF, `tvOn` is 0, n48_gcap_tv_ib below is
        // 0.0.456's call and clause exactly and neither gTvCbt nor `tvWhy` is touched.
        const uint32_t tvOn = gTvScanOn ? 1u : 0u;
        uint32_t tvWhy = 0u;
        if (tvOn) n48_gcap_cbt_reset(&gTvCbt);
        if (st103On && n > f.nib) gSt103IbSkip = 1u;   // build 0.0.546: declared IBs this loop never reads (switch 103's set only)
        for (uint32_t k = 0; k < f.nib && f.reader_ok; k++) {
            const uint32_t off = N48_SCB_ENTRY0 + N48_SCB_ENTRY_SIZE * k;
            const uint32_t len = n48_rd32(info, off) & 0xFFFFFu;
            const uint64_t va = (uint64_t)n48_rd32(info, off + N48_SCB_ENTRY_VA) |
                                ((uint64_t)n48_rd32(info, off + N48_SCB_ENTRY_VA + 4u) << 32);
            // B1: IB k lands at off_k = sum(len_j, j < k), want = min(len_k, kXdIbDwords - off_k). A read that the buffer
            // cannot hold comes back short and the verdict answers IB_SHORT with this IB's index (B1's `detail k`). OFF,
            // `mibOff` is 0 and `want` is exactly 0.0.425's min(len, kXdIbDwords).
            uint32_t *const dst = mib ? &gXdIb[mibOff < kXdIbDwords ? mibOff : kXdIbDwords] : gXdIb;
            const uint32_t want = mib ? n48_mib_want(len, mibOff, kXdIbDwords)
                                      : (len < kXdIbDwords ? len : kXdIbDwords);
            if (k == 0u) ib0Va = va;
            if (mib) {
                gXdBuild.mib = 1u; gXdBuild.ib_off[k] = mibOff; gXdBuild.ib_n[k] = len; gXdBuild.ib_va[k] = va;
                mibOff += len;   /* off_{k+1}; a short read does not move the declared boundary (B1) */
            }
            uint32_t sysPages = 0;
            const uint32_t got = gfxc_read_sub(N48_MMT_D_IB, vm, va, dst, want, &sysPages);   // 0.0.515 D2: DECIDE's ib-walk
            if (mib) gXdBuild.ib_got[k] = got;
            f.ib[k].len = len;
            f.ib[k].got = got;
            if (k + 1u == f.nib) {   // build 0.0.512 Part B3: the shape classes, every judged frame (print only)
                uint32_t l3[N48_XV_MAX_IBS] = {}; for (uint32_t q = 0; q <= k && q < N48_XV_MAX_IBS; q++) l3[q] = f.ib[q].len;
                n48_c88_shape_note(&gC88Sh, f.nib, l3, gXdShot.state == N48_CM_SHOT_ARMED ? 1u : 0u);
            }
            f.ib[k].walk = got ? xlat12_ib_walk(dst, got) : 0u;
            // Every page of the IB must be system memory: the rewrite a commit would do writes host pages, and gfxc_read
            // reports how many of the pages it crossed were system. A short read leaves this 0 and IB_SHORT answers first.
            const uint32_t pages = got ? (uint32_t)((((va & 0xfffull) + (uint64_t)got * 4u + 0xfffull) / 0x1000ull)) : 0u;
            f.ib[k].vram_pages = (pages && sysPages < pages) ? (pages - sysPages) : 0u;
            // 0.0.421 (MIB-COMMIT B10): THE START CLASS OF EVERY IB k >= 1. Read-only and unconditional -
            // it is fed from the body gfxc_read just filled, uses no switch, and moves no counter any rule reads.
            if (k >= 1u) n48_mib0_note_ib(&gMib0, n48_mib_start_class(dst, got));
            // 0.0.354 — THE HEAD OF A LIVE IB, READ WHERE THE SEGMENTER READS IT.
            // gfx-census's hex dumper resolves every VA through the CONTEXT2 root; a WindowServer IB is not in that
            // address space, so all 37 of its compositor dumps are zeros or shader words and it printed
            // `read 2048 of 2048 dword(s)` over both. This does not repeat that: it dumps gXdIb - the SAME buffer
            // xlat12_ib_segments is handed below - through the SAME root gfxsrc_reader_ws chose (0.0.362: WindowServer's own, by
            // owner; before, gfxsrc_reader's CONTEXT2-first probe) by requiring a TYPE3
            // header at the IB's own VA, and it names that root on every line so a reader can check it rather than
            // trust it. It REFUSES to print a head it did not read: no zero-fill, no partial buffer. Read-only -
            // no register write, no page write, and nothing here is an input to any verdict.
            if (k == 0u && gXdC.logged < kXdLogFrames) {
                HWLOG("gfx-ibhead: frame %llu pid %d (%s) IB0 VA %#llx len %u got %u walk %u - ROOT WALKED %#llx (%s), "
                      "start VA %#llx, host pages %u of %u",
                      (unsigned long long)(gXdC.judged + 1u), pid, pname[0] ? pname : "unknown",
                      (unsigned long long)va, len, got, f.ib[k].walk, (unsigned long long)vm.root,
                      why == kReaderWsOwner ? "WindowServer's OWN root, by owner (0.0.362): its VMID's hardware base"
                                            : "root provenance UNKNOWN - distrust this dump",
                      (unsigned long long)vm.startVa, sysPages, pages);
                // 0.0.355: ONE HASH OVER EVERY DWORD THIS READ RETURNED, not only the 32 printed below. It is
                // gcap_fnv32, the exact function gcap_submission stores in each IB record of the capture ring (ih.fnv), over
                // gXdIb - a different buffer filled by a different call - so a frame gfxcapture wrote to disk can be checked
                // against the decide path's own read of it along its WHOLE length. Read-only: a loop over a buffer we own.
                if (got)
                    HWLOG("gfx-ibhead:   whole-IB fnv32 %08x over %u dword(s) read of %u - gfxcapture's IB record for this "
                          "submission must carry the same fnv over the same count, or one of the two reads is wrong",
                          gcap_fnv32(gXdIb, got), got, len);
                if (got < 32u) {
                    HWLOG("gfx-ibhead:   THE READ RETURNED %u DWORD(S) OF %u - NOTHING IS DUMPED. A head printed from a "
                          "short read is the instrument lying, which is how the 37 census dumps came to be believed.",
                          got, want);
                } else {
                    uint32_t nz = 0;
                    for (uint32_t q = 0; q < 32u; q++) if (gXdIb[q]) nz++;
                    for (uint32_t q = 0; q < 32u; q += 8u)
                        HWLOG("gfx-ibhead:   dw[%03x] %08x %08x %08x %08x %08x %08x %08x %08x", q, gXdIb[q], gXdIb[q + 1u],
                              gXdIb[q + 2u], gXdIb[q + 3u], gXdIb[q + 4u], gXdIb[q + 5u], gXdIb[q + 6u], gXdIb[q + 7u]);
                    if (!nz)
                        HWLOG("gfx-ibhead:   ALL 32 DWORDS ARE ZERO - that is the signature of a walk that resolved the "
                              "WRONG address space, not of an IB. Read nothing into it.");
                    const bool m0 = gXdIb[0] == XLAT12_SEG_HEAD0, m1 = gXdIb[1] == XLAT12_SEG_HEAD1;
                    const bool m2 = gXdIb[2] == XLAT12_SEG_ACQUIRE, m10 = gXdIb[10] == XLAT12_SEG_HEAD0;
                    const bool m11 = gXdIb[11] == XLAT12_SEG_EVENT_E;
                    HWLOG("gfx-ibhead:   seg_start_at(in,0,%u): dw0 %08x want %08x %s; dw1 %08x want %08x %s; dw2 %08x "
                          "want %08x %s; dw10 %08x want %08x %s; dw11 %08x want %08x %s",
                          got, gXdIb[0], XLAT12_SEG_HEAD0, m0 ? "ok" : "NO", gXdIb[1], XLAT12_SEG_HEAD1, m1 ? "ok" : "NO",
                          gXdIb[2], XLAT12_SEG_ACQUIRE, m2 ? "ok" : "NO", gXdIb[10], XLAT12_SEG_HEAD0, m10 ? "ok" : "NO",
                          gXdIb[11], XLAT12_SEG_EVENT_E, m11 ? "ok" : "NO");
                    uint32_t fa = 0, fr = 0, wk = 0;
                    const uint32_t heads = xlat12_ib_seg_probe(gXdIb, got, &fa, &fr, &wk);
                    HWLOG("gfx-ibhead:   seg_start_at(in,0,%u) -> %s. Probe over %u dword(s): %u packet-aligned head(s), "
                          "first at %d, first RAW match at %d, walk covered %u. %s",
                          got, (m0 && m1 && m2 && m10 && m11) ? "MATCH" : "NO MATCH", got, heads,
                          fa == XLAT12_SEG_NONE ? -1 : (int)fa, fr == XLAT12_SEG_NONE ? -1 : (int)fr, wk,
                          heads == 0u ? "NO SEGMENT HEAD ANYWHERE IN THIS IB: the early exit is NOT why nseg is 0."
                          : (fa == 0u ? "The head IS at dword 0; the early exit does not fire on this IB."
                                      : "A HEAD EXISTS BUT NOT AT DWORD 0 - the early exit at xlat12_ib.c:1204 is why nseg is 0."));
                }
            }
            // 0.0.396 ( binding fix 3): THE ONE READ IS THE ONE ABOVE. Feed the R5′ record from exactly the body
            // gfxc_read just filled - no second gfxc_read, no page-by-page re-walk. A read that is not the declared length
            // (or a frame whose reader was never ok) is a partial record: POSITIVELY mark it, never scan it as if whole.
            if (gXpOn) {
                if (got != 0u && got == len) {
                    uint32_t so512 = 0u; uint64_t mi = 0ull;
                    n48_r5_build_ib(&r5f, dst, got, items, 512u, vm.startVa, N48_GCAP_F_FILLER, &so512, &mi);
                    if (so512) r5ScanOver = 1u;
                    if (mi > r5MaxItems) r5MaxItems = mi;
                } else {
                    r5f.ib_ok = 0u; r5f.walk_ok = 0u;
                    if (got != len) r5ShortRead = 1u;
                }
            }
            cy515_ib(dst, got, len, f.ib[k].walk);   // build 0.0.515 (read-only): this IB's colour/depth targets
            if (st103On && (got != len || f.ib[k].walk != len)) gSt103IbSkip = 1u;   // build 0.0.546: the continue below skips it
            if (got != len || f.ib[k].walk != len) continue;   // the verdict will stop here; do not scan a frame we cannot trust
            // build 0.0.485 (switch 58, L1): every active slot's colour target at every draw of this IB, the context state
            // carried across the frame's IBs - the same pass switch 54 runs, into its OWN state, so it runs whether 54 is on or
            // off. Read-only over the body gfxc_read just filled; a pass that stops early only leaves targets unnamed (page 0).
            if (ledMid) (void)n48_gcap_cbt_ib(dst, got, &gLedCbt);
            if (st103On && n48_gcap_cbt_ib(dst, got, &gSt103Cbt) != got) gSt103CbtShort = 1u;   // build 0.0.544/0.0.545: 103's own state; a short walk = an incomplete set
            uint32_t total = 0, tvRef = 0u;
            // build 0.0.457 item 2: THE SCAN STEP (gfx_capture_scan.h n48_gcap_tv_ib). OFF it is 0.0.456's exactly:
            // n48_gcap_scan with a 64-item cap, `tvRef` set past it, min(total, 64) items examined below. ON every item up to
            // 512 is examined below and the per-draw colour-target pass runs into gTvCbt; anything unexamined sets `tvRef`.
            // `scanOverFrame` keeps its 64-item reading in both (R5's rule is not loosened by this switch).
            const uint32_t stored = n48_gcap_tv_ib(tvOn, dst, got, vm.startVa, items, &total, &tvRef, &tvWhy, &gTvCbt);
            if (total > 64u) {
                gXdC.scanOverflow += total - 64u;
                scanOverFrame = 1u;                           // 0.0.391: and per FRAME, for R5
            }
            if (tvRef) { if (gXdTvramFailClosed) f.target_vram = 1; }   //: an item never examined - refuse
            const uint32_t tvItemBefore = f.target_vram;
            const uint64_t pfI = pf_t0();   // build 0.0.540 (switch 96, T3): the identify loop; OFF one load
            for (uint32_t i = 0; i < stored; i++) {
                const n48_gcap_item &it = items[i];
                if ((it.kind & 0xf0u) == N48_GCAP_PGM) {
                    // n48_gcap_scan already gives one item per distinct VA WITHIN an IB; across the IBs of one frame the same
                    // program can appear again, so the VAs identified so far are kept and compared.
                    bool seen = false;
                    for (uint32_t q = 0; q < nva; q++) if (pgmVa[q] == it.va) { seen = true; break; }
                    if (seen) continue;
                    // 0.0.387: the sentinel npgm = MAX + 1 is what n48_xv_decide's first program rung reads, and that
                    // rung now answers `program-table-overflow` rather than `program-unknown`. gXdC.pgmOverflow stays
                    // exactly what it has always counted - the number of times the gather hit a full table, which is
                    // per IB and not per frame - so the four runs' arithmetic remains comparable.
                    if (f.npgm >= N48_XV_MAX_PGMS) { f.npgm = N48_XV_MAX_PGMS + 1u; gXdC.pgmOverflow++; break; }
                    if (nva < N48_XV_MAX_PGMS) pgmVa[nva++] = it.va;
                    gfxsrc_identify(vm, it.va, it.index, pid, &f.pgm[f.npgm]);
                    gXdCsN.va[f.npgm] = it.va; gXdCsN.stage[f.npgm] = it.index;   // build 0.0.487: P4's facts
                    f.npgm++;
                } else if (it.kind == N48_GCAP_CB && it.va) {
                    uint64_t page = 0; bool isSys = false;
                    const bool ok = gfxc_page_sub(N48_MMT_D_TGT, vm, it.va & ~0xfffull, page, isSys);   // 0.0.515 D2: targets
                    if (ok && !isSys && !gXdTvramDrop) f.target_vram = 1;
                    if (!ok && gXdTvramFailClosed) f.target_vram = 1;   //: a target we cannot resolve refuses
                    // 0.0.322: WITNESS THE COLOUR TARGET, do not merely flag it. `target-in-vram` is now
                    // the second-to-last rung and `m4c13` reached it, and all the log could say was a 1. Which surface
                    // it is decides whether the rung is a real wall or a guard aimed at the wrong frame: a target
                    // nothing reads is pixels thrown away, but a VRAM target SAMPLED BY A LATER PASS is an
                    // intermediate, and refusing its producer while translating its consumer would render from
                    // whatever was in that surface before. Recording the VA is what lets a later run tell the two
                    // apart, by looking for the same address as a texture.
                    // 0.0.350: and express that page as a VRAM offset, here, where vm.fbStart / vm.vramSize are in
                    // scope. vmib_to_vram_off is the same converter gfxc_page itself uses for the page-table levels.
                    uint64_t tvoff = 0; bool tvok = false;
                    if (ok && !isSys) tvoff = vmib_to_vram_off(page, vm.fbStart, vm.vramSize, tvok);
                    gfxsrc_note_target(it.index, it.va, page, ok, isSys, tvoff, tvok);
                    if (!tgtN) { tgtVa = it.va; tgtVoff = tvoff; tgtOk = ok ? 1u : 0u;
                                 tgtSys = isSys ? 1u : 0u; tgtVoffOk = tvok ? 1u : 0u; }
                    if (hHeld < kXdTgtHold) {
                        hVa[hHeld] = it.va; hPage[hHeld] = ok ? page : 0u;
                        hRes[hHeld] = ok ? 1u : 0u; hSys[hHeld] = isSys ? 1u : 0u;
                        hHeld++;
                    }
                    tgtN++;
                }
            }
            pf_note(N48_PF_T_IDENT, pfI);
            if (tvOn && !tvItemBefore && f.target_vram) tvWhy |= N48_TV_WHY_ITEM;
            if (!f.npgm) gXdC.noPgm++;
            gfxsrc_c88_ct_ib(dst, got, k);   // build 0.0.521 Part B (read-only): S's draws with CB0 bound, after this IB's items
        }
        gfxsrc_c88_ct_end(&f);   // build 0.0.521 Part B (print only): judge the content scan (memo keys), count, log clock88c
        // build 0.0.457 item 2: THE FRAME'S PER-DRAW COLOUR TARGETS, judged by the item loop's own
        // per-target rule (a VRAM target refuses unless N1 is on; one that does not resolve refuses) through the SAME walker,
        // gfxc_page over this frame's vm. Can only SET target_vram. OFF: not reached.
        if (tvOn && f.reader_ok) {
            R5Ctx tvc { &vm };
            // build 0.0.472 item 6 (F4) — &gTvS.vramSeen accumulates directly (n48_gcap_tv_resolve's own
            // `(*vram_seen)++`), counted whether or not N1 lets the target through; the refusal decision this `if`
            // gates on is UNCHANGED (still gXdTvramDrop only).
            if (n48_gcap_tv_resolve(&gTvCbt, tv_page_cb, &tvc, gXdTvramDrop ? 1u : 0u, gXdTvramFailClosed, &tvWhy,
                                    &gTvS.vramSeen))
                f.target_vram = 1;
            gTvS.frames++;
            if (f.target_vram) gTvS.refused++;
            for (uint32_t b = 0; b < 7u; b++) if (tvWhy & (1u << b)) gTvS.why[b]++;
            gTvFrame.frame = gXdC.judged + 1u; gTvFrame.why = tvWhy;
        }
        // 0.0.310: the policy pass put the longest sync at 2.02x in m4c3, because it translated every
        // segment of every frame on Apple's submit thread. It now runs only where it could change the answer, and then
        // one frame in gXdPolicyEvery. "Could change the answer" is decided by the SINGLE SOURCE OF TRUTH, not by a copy
        // of its order: the frame is probed through n48_xv_decide with one accepted segment - a sentinel, never reported
        // - and if the probe still returns a reason from BEFORE the segment stage, that reason is the real verdict and
        // the policy cannot change it. Today every SecurityAgent frame stops at program-no-translation, so this costs
        // nothing until relocation lands, which is the point.
        f.nseg = 0;
        gXdBuild.ok = 0; gXdBuild.nseg = 0;
        // R8 — THE SECOND RESET SITE. This branch skips gfxsrc_policy entirely (the probe
        // already knows the verdict), so gXdBuild.md_ok/md_clause/md_detail - R1's own per-frame answer, otherwise
        // cleared only at gfxsrc_policy's OWN pass top - must be cleared here too, or a frame that never ran the R1
        // scan this pass could carry a PREVIOUS frame's clean verdict into the gate/R4 discharge (gXdBuild is one
        // static record, reused every frame). Same reasoning as `ok`/`kind` immediately below.
        gXdBuild.md_ok = 0u; gXdBuild.md_clause = 0u; gXdBuild.md_detail = 0ull;
        gXdBuild.csElided = 0u;   // build 0.0.487: and switch 57's count, for the same reason
        gXdBuild.drawElided = 0u; // build 0.0.500: and switch 66's, for the same reason
        gXdBuild.leadMask = 0u;   // build 0.0.505: and switch 69's leads, for the same reason
        // 0.0.369: and the kind, for the same reason. A frame the policy does not run for must reach the gate
        // as UNSET, not as the previous frame's kind.
        gXdBuild.kind = N48_CM_KIND_UNSET; gXdBuild.hlIbSegments = 0; gXdBuild.hlOk = 0; gXdBuild.hlTotal = 0;
        gXdBuild.nsegPre = 0u; gXdBuild.units = 0u;   // build 0.0.481: cleared with nseg here too (F2, the census label)
    gXdBuild.lutPlane = 0u;   // 0.0.401: a stale plane verdict must never describe a new frame
    gXdBuild.fill = 0u;       // 0.0.404: nor may a stale fill identity make a plane frame a reservable fill
    gXdBuild.plane = 0u;      // 0.0.420 (P1): nor may a stale plane identity make a filler frame a reservable plane
    gXdBuild.segDraws = 0u;   // 0.0.438: nor may a stale draw count vouch for a new frame
        // 0.0.352: AND ONLY OVER A SINGLE-IB FRAME. gXdIb is reused for each IB of the loop above, so after it
        // the buffer holds the LAST IB read, not IB 0 - a frame with two IBs would have had its SECOND IB's dwords translated
        // and reported as `f.ib[0]`'s segments. Every frame in every capture to date is one IB (`1 IB(s)` on all 13 of run
        // `sub1`'s WindowServer frames), so this has never fired and no measurement changes; it is written down because the
        // commit path is built on top of it and a rewrite aimed at the wrong IB is the exact shape that must never happen.
        // The gate refuses nib != 1 independently (gfx_commit.h), so this is the second of two.
        // 0.0.426 (MIB-COMMIT B1/B2): UNDER the MIB switch the policy runs over the CONCATENATED buffer when EVERY IB read
        // and walked to its declared length; the total it is handed is sum(got_k) == sum(len_k). OFF (gXdBuild.mib 0) this
        // is exactly 0.0.425's `nib == 1u` single-IB condition and its `f.ib[0].got` argument.
        // 0.0.426 (MIB-COMMIT B1/B2): the policy is handed IB 0's got as before; with `gXdBuild.mib` it RECOMPUTES the total
        // from the per-IB declared lengths at its own top (the concatenation's length), so the call site and its identity
        // pin are unchanged and the MIB arithmetic lives in one place.
        // build 0.0.545: the P recogniser, ONCE (every reader below uses pShape); then switch 103's frame colour-target set,
        // filled HERE, after the IB loop and BEFORE the policy pass's asks (the frame-level CB exemption reads it).
        pShape = n48_p73_is_p_shape(shapeOk, f.nib, f.ib[0].len);
        gLrF.cb0 = tgtN ? tgtVa : 0ull; gLrF.cb0Frame = gXdC.judged + 1u;   // build 0.0.550 (switch 107): THIS frame's CB0
        if (st103On && arm == N48_SD_ARM_COMMIT) st103_frame_targets(vm, gXdC.judged + 1u, pShape, f.reader_ok, hVa, hPage, hSys, hHeld);
        bool policyFrame = (f.reader_ok && f.nib == 1u && f.ib[0].got == f.ib[0].len && f.ib[0].walk == f.ib[0].len);
        if (gXdBuild.mib) {
            policyFrame = (f.reader_ok && f.nib >= 1u && f.nib <= N48_XV_MAX_IBS);
            for (uint32_t k = 0; k < f.nib; k++)
                if (f.ib[k].got != f.ib[k].len || f.ib[k].walk != f.ib[k].len) policyFrame = false;
        }
        if (policyFrame) {
            static n48_xv_frame probe;
            probe = f;
            probe.nseg = 1; probe.seg_status[0] = 0;
            uint64_t pk = 0; uint32_t pd = 0;
            const uint32_t pv = n48_xv_decide(&probe, &pk, &pd);
            const bool reaches = (pv == N48_XV_TRANSLATE || pv == N48_XV_DESC || pv == N48_XV_TARGET_VRAM ||
                                  pv == N48_XV_BUDGET);
            if (!reaches) gXdC.policySkippedEarly++;
            // 0.0.404/0.0.405 (a item 2,): A MEMBER FILL BYPASSES THE POLICY DIVISOR. A fill the divisor
            // sampled away could never reach the COMMIT gate, so the reservation would expire with no shot spent and the
            // design would be inert on a boot whose twin fill lands off the stride. 0.0.404 bypassed for EVERY eligible frame
            // while the window was open, not only for reserved fills; the predicate is now n48_fs_bypass_divisor,
            // which names the identified-fill flag AND the member CB0, so a NON-fill frame under an open window is sampled
            // at today's rate. The bypass is bounded by the same window (n48_fs_win_open lives inside the predicate), and
            // `policyEligible` is not advanced on a bypassed frame, so the stride itself is unchanged. The multi-segment
            // case the pre-divisor flag cannot see is refused by n48_fs_identify_fill at the gate, never committed here.
            // OFF (`gFs.on` 0) the predicate reads 0, the clause is true, and the divisor is 0.0.403's SAME condition — the
            // added call is a no-op there, not a rewritten expression (this is what asked be stated honestly).
            else if (!(arm == N48_SD_ARM_COMMIT && n48_fs_bypass_divisor(&gFs, gXdFrameFill, tgtVa)) &&
                     (gXdC.policyEligible++ % (gXdPolicyEvery ? gXdPolicyEvery : 1u)) != 0u) {
                gXdC.policySkippedSample++;
                xvSampledSkip = 1u;   // build 0.0.474 item 1: the divisor, not the policy, is why nseg stays 0
            }
            else {
                gXdC.policyRuns++;
                ranPolicy = true;
                const uint64_t dkey = dp ? gfxsrc_desc_ctx(ctxSeq) : 0u;
                if (dp && !dkey) gXdDp.noCtx++;
                // 0.0.377: `arm` - the level n48_cm_shot_level handed THIS frame - is passed so the fence
                // rule can gate on the same value gfxsrc_commit_try's `live` branch uses. Nothing else about the
                // call changes, and with `gXdFence828` off the parameter is read and never acted on.
                // 0.0.399: `boundCtx` is THIS frame's own WindowServer binding, from the same snapshot
                // ws_classify took under gWsLock; the fill gate asks whose root we wrote rather than reading gWs here.
                const uint64_t boundCtx = (wf && wf->asked && wf->wsState == N48_WS_BOUND) ? wf->wsCtx : 0ull;
                // 0.0.402: the LUT learn's WindowServer clause, read here from the SAME snapshot ws_classify
                // took under gWsLock, exactly as boundCtx is. 1 only when THIS frame's own binding is BOUND.
                const uint32_t wsBound = (wf && wf->asked && wf->wsState == N48_WS_BOUND) ? 1u : 0u;
                // 0.0.421 (MIB-COMMIT B10): the policy pass's wall time, by nib. Two uptime reads around
                // a call that already runs; read-only, and it moves no counter any rule reads.
                uint64_t mibT0 = 0ull, mibT1 = 0ull;
                clock_get_uptime(&mibT0);
                gfxsrc_policy(vm, &f, f.ib[0].got, ib0Va, dp, dkey, arm, boundCtx, wsBound);
                gfxsrc_c88_frame_end(vm, &f, ctxSeq);   // build 0.0.512 Part B: S's lines and the watch (print only)
                clock_get_uptime(&mibT1);
                { uint64_t mibNs = 0ull; absolutetime_to_nanoseconds(mibT1 - mibT0, &mibNs);
                  n48_mib0_note_policy(&gMib0, f.nib, mibNs);
                  if (pf_on()) pf_add(N48_PF_T_POLICY, mibNs); }   // build 0.0.540 (switch 96, T3): the same clock pair
                // build 0.0.474 item 1: the policy genuinely ran; when it STILL found nothing, name the class
                // of IB0's own start (n48_mib_start_class, gfx_mib.h) - the SAME classifier n48_mib0_note_ib already
                // feeds for every IB k >= 1. Read-only, over the SAME gXdIb body this pass just translated from:
                // gfxsrc_policy writes gXdNew (the rewritten copy), never gXdIb (the original read).
                if (!f.nseg) xvNsegClass = n48_mib_start_class(gXdIb, f.ib[0].got);
            }
        }
        // 0.0.426 (MIB-COMMIT B0): a frame the policy did not run for is NOT a MIB frame. The gather recorded the
        // concatenation (so the policy could see it); this clears it on every path that never reached the policy, so the
        // gate answers MULTI_IB for such a frame (nib > 1, mib 0) as it did in 0.0.425 rather than reading a stale layout.
        if (!ranPolicy) gXdBuild.mib = 0u;
        // build 0.0.474 item 1: ONE call, pure (f3_reader.h, host-tested tests/f3_reader_test.cpp) - the SAME
        // classification a test can drive directly, fed the two booleans the if/else-if/else chain above already
        // computed (mutually exclusive by construction). Only meaningful when this frame's own verdict (below)
        // lands on segment-policy with nseg literally 0; harmless as a value otherwise.
        xvNsegCause = n48_wsf_nseg_cause(xvSampledSkip, ranPolicy ? 1u : 0u);
        // 0.0.421 (MIB-COMMIT B10): the judged frame by its IB count - the denominator the policy-us and commit-by-nib
        // figures are read against. Unconditional, every switch off.
        n48_mib0_note_frame(&gMib0, f.nib);
        verdict = n48_xv_decide(&f, &key, &detail);
        // 0.0.387: the frame-level count of the reason found hiding inside `program-unknown key 0`.
        if (verdict == N48_XV_PGM_TABLE_OVERFLOW) gXdC.pgmTableOverflowFrames++;
        // build 0.0.474 item 3 (10B-COVERAGE.md Q4 item 4 contract (3), LOG-ONLY) — EVERY unknown program key
        // the gather already put in f.pgm[] for this frame, not only n48_xv_decide's own first one (gfx_xlat_verdict.h's
        // n48_xv_unknown_keys, host-tested tests/gfx_xlat_verdict_test.cpp). Pure read of the SAME array the
        // verdict above already read; no new gather, no new decision. Cap kXdUnkKeyLines/boot, 8 keys/line.
        {
            uint64_t unkKeys[N48_XV_UNKNOWN_CAP] = {0};
            uint32_t unkTotal = 0u;
            const uint32_t unkShown = n48_xv_unknown_keys(&f, unkKeys, N48_XV_UNKNOWN_CAP, &unkTotal);
            if (unkShown) {
                gXdUnkKeys.frames++;
                gXdUnkKeys.keysTotal += unkTotal;
                if (gXdUnkKeyLines < kXdUnkKeyLines) {
                    gXdUnkKeyLines++;
                    HWLOG(N48_XV_UNKNOWN_FMT, (unsigned long long)(gXdC.judged + 1u), unkTotal, unkShown,
                          (unsigned long long)unkKeys[0], (unsigned long long)unkKeys[1], (unsigned long long)unkKeys[2],
                          (unsigned long long)unkKeys[3], (unsigned long long)unkKeys[4], (unsigned long long)unkKeys[5],
                          (unsigned long long)unkKeys[6], (unsigned long long)unkKeys[7]);
                }
            }
        }
        // 0.0.377 — THE LATE READ-BACK, AND WHY IT IS HERE AND NOT BESIDE THE WRITE.
        //
        //'s lesson, paid for: our commit is a CPU memcpy with NO doorbell, so a bracket around the write cannot
        // contain a GPU retirement - that is exactly why the 32-slot census found the before and after blocks
        // byte-identical. The un-NOPed RELEASE_MEM does not execute until Apple's own submit has written the
        // INDIRECT_BUFFER, rung the doorbell, and the CP has reached the end of our stream.
        //
        // THIS POINT IS A DIFFERENT SUBMISSION ENTIRELY. gXdF828.committed is set where the keystone proves the frame will
        // run, which runs BELOW this line on the committing frame's own hook call, so it can never be true on the
        // committing frame itself: the first time this fires is the NEXT frame WindowServer submits. In arm6 that was
        // 0.30 s later, and the compositor went on for 192 presents - a whole frame interval after the doorbell, and eight
        // of them before the poll gives up.
        // 0.0.413 (B5): it reads ONE dword BY VRAM OFFSET through the MM window - NOT through the frame's page table -
        // so it needs neither the committing frame's `vm.root` nor this frame's reader. The slot lives in OUR carve and
        // cannot move or be recycled under us. The value is epoch|ordinal, so a value left by a previous boot or by
        // another commit never matches. The latch is fed FIRST (0.0.378,) so this poll's own caption reads in the
        // light of every poll before it: a non-match after a match is a REVERSION, never an "it never ran".
        // 0.0.415 (Q4): every field read here is the COMMITTED record's (`gXdF828.frame`), which the candidate site never
        // writes. A candidate placed this frame cannot move the poll target out from under an earlier committed frame.
        const uint64_t pfR = pf_t0();   // build 0.0.540 (switch 96, T3): the ring-poll block; OFF one load
        if (gXdF828.committed && gXdF828.watch.polls < kXdF828Polls) {
            uint32_t val = 0u;
            const uint32_t got = vram_read_sub(N48_MMT_D_FENCE, gXdF828.frame.vram_off, &val, 1) ? 1u : 0u;   // 0.0.515 D2
            n48_f828_watch_poll(&gXdF828.watch, got, val, gXdF828.frame.want);
            // build 0.0.473 item 2 — up to 8 per committed frame and one per judged frame, so a 60-s continuous
            // arm caps it per arm (N48_CM_CONT_LOG_POLL_LINES); the latch it feeds (above) is untouched by the cap.
            if (xd_cont_poll_line())
            HWLOG("fence828: POLL %u/%u at judged frame %llu - owned slot %u VA %#llx (vram+%#llx) reads %s%#x (before "
                  "the commit it read %#x; ours is %#x) -> %s",
                  gXdF828.watch.polls, kXdF828Polls, (unsigned long long)(gXdC.judged + 1u),
                  gXdF828.frame.slot, (unsigned long long)gXdF828.frame.slot_va,
                  (unsigned long long)gXdF828.frame.vram_off,
                  got ? "" : "NOT READABLE, ", val, gXdF828.frame.pre, gXdF828.frame.want,
                  !got ? "UNREADABLE - this poll proves nothing"
                : n48_f828_value_matches(val, gXdF828.frame.epoch, gXdF828.frame.ordinal)
                       ? "OURS: THE COMMITTED FRAME REACHED END OF PIPE"
                : gXdF828.watch.ever  ? "REVERTED - it read OURS on an earlier poll and does not now; the slot "
                                        "moved on. THE EARLIER MATCH STANDS"
                : val == gXdF828.frame.pre ? "unchanged - the frame did not reach end of pipe, or the packet never ran"
                                      : "CHANGED BUT NOT OURS - the slot is shared, or our write did not take");
        }
        // C5 part 1 (item 3, an internal design note Q1) — EVERY LIVE RING ENTRY, POLLED ON EVERY JUDGED FRAME,
        // AGAINST ITS OWN OWNED-SLOT FENCE. The block above is the LEGACY single-record poll (gXdF828), kept running
        // unchanged for its own "fence828:" report lines; this is the SEPARATE, ring-wide mechanism the withdrawal
        // decision actually depends on now. At budget 1 there is at most one COMMITTED entry and it is the SAME
        // commit the block above polls, so the two are redundant (not conflicting: each keeps its own counters) - the
        // budget-1 identity is about the WITHDRAWAL DECISION, not about how many times one dword gets read.
        // Only COMMITTED entries with a real fence (`want != 0`) are polled; n48_fr_poll_entry itself refuses to
        // retire anything else (NOT_RUN, PENDING, already-RETIRED, or fence-less), so this loop does not need to
        // pre-filter beyond "COMMITTED" - it is here mainly to avoid the VRAM read for an entry that cannot retire.
        // 0.0.446 ( fix (2)) — IN ORDINAL ORDER, NOT SLOT ORDER. n48_fr_next_poll hands back the COMMITTED,
        // fenced entries oldest-ordinal first (and applies the same COMMITTED/`want != 0` filter this loop used to).
        // After reclamation a newer commit can sit in a LOWER slot than an older one; in slot order a pass where both
        // fences read OURS retired the newer first and raised a false OUT-OF-ORDER from position alone. The set of
        // entries read and retired per pass is unchanged - only the order within the pass.
        uint64_t frPollCursor = 0ull;
        for (uint32_t fi = n48_fr_next_poll(&gKsRing, &frPollCursor); fi < N48_FR_CAPACITY;
             fi = n48_fr_next_poll(&gKsRing, &frPollCursor)) {
            uint32_t frVal = 0u;
            const uint32_t frGot = vram_read_sub(N48_MMT_D_FENCE, gKsRing.e[fi].vram_off, &frVal, 1) ? 1u : 0u;   // 0.0.515 D2
            const uint32_t frOrdinal = gKsRing.e[fi].ordinal;
            const uint32_t frSeq = gKsRing.e[fi].seq;
            const uint64_t frAtUsForPoll = gKsRing.e[fi].at_us;
            // F5 (0.0.461 review) — PER-ENTRY POLL COUNTING, this arm only. Keyed by THIS SLOT's own seq: a slot
            // that changed seq since the last time we looked (a reclaimed slot reused for a later push) starts a
            // fresh count, exactly the same "seq is the reset signal" rule the ring's own cross-thread reader
            // uses (gfx_flightring.h's n48_fr_find). Counted BEFORE the poll call, so a retiring poll's OWN count
            // still includes this attempt.
            if (gXdShot.cont) {
                n48_cont_entry_poll *cep = &gXdContEntryPolls[fi];
                if (cep->seq != frSeq) { cep->seq = frSeq; cep->polls = 0u; cep->flagged = 0u; }
                cep->polls++;
            }
            const bool frRetiredNow = n48_fr_poll_entry(&gKsRing, fi, frGot, frVal);
            // F5 — LATE: this entry is STILL COMMITTED (did not retire on this same poll) and has crossed EITHER
            // threshold. Flagged (and counted) exactly once per entry, so the rising counter the judged-frame top
            // compares moves once per late entry, never once per frame it stays late.
            if (gXdShot.cont && !frRetiredNow && gKsRing.e[fi].state == N48_FR_COMMITTED) {
                n48_cont_entry_poll *cep = &gXdContEntryPolls[fi];
                if (!cep->flagged) {
                    // F5b (0.0.462 review) — THE COMPARISON ITSELF IS NOW gfx_commit.h's PURE n48_cm_cont_fence_late
                    // (cont_fence_late_checks host-tests it directly, including the "polls alone" case the
                    // review's own planted break, "byPolls = false", slipped past when this was an inline `||`).
                    const uint64_t nowForLate = drain_now_us();
                    const uint64_t sinceUs = (nowForLate && nowForLate >= frAtUsForPoll) ? nowForLate - frAtUsForPoll : 0ull;
                    if (n48_cm_cont_fence_late(cep->polls, kXdContFenceLatePolls, sinceUs, kXdContFenceLateUs)) {
                        cep->flagged = 1u; gXdContFenceLate4Polls++;
                    }
                }
            }
            if (frRetiredNow) {
                p73_retired(frSeq);   // build 0.0.519 (switch 73 Part B): a P's plane may copy only now
                hg_pend_retired(frSeq, N48_HG_LCLR_RET_POLL);   // build 0.0.532 (switch 72 M3, item 7): LIVE ends at its retirement
                p94_ret_note(frSeq);   // build 0.0.538 (log-only): the retirement-observed stamp for the present's histogram
                // Item 5: OUT-OF-ORDER, RECORDED ONLY in this build (never a stop condition here - build 0.0.460's
                // continuous mode makes it one, at the judged-frame top, via a snapshot of `gKsRing.outOfOrder`
                // taken at the arm compared against this same counter - see gfxsrc_decide_frame's own top). Asked
                // the instant THIS entry retires, against every other still-live entry's ordinal. Uncapped: a stop
                // condition's own evidence line is never suppressed by the continuous build's logging caps below.
                if (n48_fr_out_of_order(&gKsRing, frOrdinal)) {
                    gKsRing.outOfOrder++;
                    HWLOG("flightring: *** OUT-OF-ORDER *** token seq %u (ordinal %u) retired at judged frame %llu "
                          "while an EARLIER-ordinal entry is still live. RECORDED ONLY here - in-order retirement "
                          "is a checked prediction; the continuous build (switch 41) stops on it.",
                          frSeq, frOrdinal, (unsigned long long)(gXdC.judged + 1u));
                }
                // C5 part 2 (Q3, build 0.0.460) — CAP THE RETIRED LINE UNDER A CONTINUOUS ARM. Uncapped at HEAD
                // (one per commit, and a one-shot never commits enough to matter); a continuous arm can retire up
                // to N (up to 1022) times, so this is printed in full for the first kXdContLogFullCommits retirements of
                // the arm and suppressed (counted) afterward. A one-shot (`gXdShot.cont` 0) is untouched - the
                // condition below is `!gXdShot.cont || ...`.
                // C5 part 2 (Q3) — "fence OURS" and the EOP LATENCY, this arm: n48_fr_poll_entry does not touch
                // `at_us` on retirement (gfx_flightring.h: only `state` and the newest-flight bookkeeping move), so
                // it is still this entry's OWN gate-stamp instant here. `frRetireNow` is read once, only under a
                // continuous arm, immediately after the retirement this same iteration just proved.
                if (gXdShot.cont) {
                    gXdContLog.fenceOurs++;
                    const uint64_t frRetireNow = drain_now_us();
                    if (frRetireNow && frRetireNow >= gKsRing.e[fi].at_us) {
                        const uint64_t lat = frRetireNow - gKsRing.e[fi].at_us;
                        gXdContLog.eopSumUs += lat; gXdContLog.eopCount++;
                        if (lat > gXdContLog.eopMaxUs) gXdContLog.eopMaxUs = lat;
                    }
                }
                if (!gXdShot.cont || gXdContLog.retiredLines < kXdContLogFullCommits) {
                    if (gXdShot.cont) gXdContLog.retiredLines++;
                    HWLOG("flightring: RETIRED token seq %u (ordinal %u) at judged frame %llu - owned slot vram+%#llx "
                          "read %#x, ours is %#x: OURS, end of pipe observed for this entry's own flight.",
                          frSeq, frOrdinal, (unsigned long long)(gXdC.judged + 1u),
                          (unsigned long long)gKsRing.e[fi].vram_off, frVal, gKsRing.e[fi].want);
                } else {
                    gXdContLog.suppressed++;
                }
            } else if (frGot && frVal && frVal != gKsRing.e[fi].want) {
                // C5 part 2 (Q2) — "A FENCE READ CHANGED BUT NOT OURS" (corrupted): this entry is COMMITTED and
                // fenced (n48_fr_next_poll's own filter), the poll did not retire it, yet the slot read a REAL,
                // NON-ZERO value that is not what we are waiting for. Read-only; the continuous build's
                // judged-frame-top comparison is what turns a RISE in this counter into a stop.
                gKsFenceCorrupt++;
            }
        }
        // 0.0.386 — THE AFTER SAMPLE, AND IT IS DELIBERATELY BELOW THE fence828 POLL. That poll is what can set the
        // sticky `ever` latch, and the ring's own RETIRED state reads it now; taking the AFTER above this line would miss the end of
        // flight by one whole judged frame. It is OUTSIDE the poll's own `if`, because the poll needs the fence
        // switch and the timeout end of the window does not.
        // WHEN THE SWITCH IS OFF THIS IS ONE VOLATILE LOAD PER JUDGED FRAME AND NOTHING ELSE; nothing is published
        // on a boot that never committed, so slot 0's `published` is 0 and the second load ends it there too.
        // 0.0.390: the same test, asked of every slot OFFERED. At one slot - the default - it is
        // `gTs[0].published && !gTs[0].afterDone`, i.e. 0.0.389's condition verbatim.
        if (gTsOn) {
            uint32_t tsPend = 0u;
            const uint32_t nsl = gfxsrc_ts_slots();
            for (uint32_t s2 = 0; s2 < nsl; s2++) if (gTs[s2].published && !gTs[s2].afterDone) tsPend = 1u;
            if (tsPend && vm.ok && f.reader_ok) gfxsrc_ts_after(vm);
        }
        // 0.0.444 (an internal review note (B) item 6) — EXPIRE, THEN RECLAIM, ONCE PER JUDGED FRAME. A live entry past
        // its OWN withdrawal bound (the same `kKsFlightUs` n48_fr_defer_verdict judges it against) is EXPIRED
        // rather than left live forever; every RETIRED or EXPIRED slot is then returned to FREE. Without this a
        // long-running arm (the continuous build, switch 41, NEXT) fills the ring's 16 slots and every later push
        // refuses at RING-FULL for good - this build's own one-shot usage (budget <= 4, every PENDING entry freed
        // by its own keystone refusal well before the next candidate) never reaches the ceiling either way, so
        // this is a no-op in practice today and a safety net proven by its own host test (40 sequential commits).
        // `newestSeq`/`newestRetired` on the ring itself (gfx_flightring.h item 7) are what let n48_fr_defer_verdict
        // still answer NOW_EOP for "the newest flight retired" after reclamation has freed its slot.
        // 0.0.446 ( fix (3)) — MOVED BELOW THE AFTER, AND IT HOLDS WHAT A PENDING AFTER STILL NEEDS.
        // 0.0.444 ran this block ABOVE the gTsOn block, so a RETIRED entry was reclaimed (FREE) before
        // gfxsrc_ts_after_slot looked it up by seq - n48_fr_find refuses FREE, the AFTER read "no flight" and was
        // never taken (: "the tgtsample AFTER is DEAD"). Running it AFTER the AFTER fixes the frame on which
        // the entry retires; the hold fixes the frames after it: a slot whose AFTER could not be taken yet (this
        // frame was another context's - n48_ts_after_eval's NO_CONTEXT - or the reader was not ok) keeps its entry,
        // RETIRED or EXPIRED, until its AFTER is in. At most N48_TS_SLOTS (2) entries held; nothing held is live,
        // so no defer/withdraw decision can move. With gTsOn off nothing is held - 0.0.444's reclaim exactly.
        {
            uint32_t frHold[N48_TS_SLOTS] = { 0u };
            uint32_t frNHold = 0u;
            if (gTsOn) {
                const uint32_t nslH = gfxsrc_ts_slots();
                for (uint32_t s3 = 0; s3 < nslH && s3 < N48_TS_SLOTS; s3++)
                    if (gTs[s3].published && !gTs[s3].afterDone && gTs[s3].seq) frHold[frNHold++] = gTs[s3].seq;
            }
            const uint64_t frMaintNow = drain_now_us();
            // F5 (0.0.461 review) — LABEL NOT_RUN EXPIRIES SEPARATELY, BEFORE THEY BECOME INDISTINGUISHABLE.
            // n48_fr_expire's own return is a bare count (gfx_flightring.h: "never gates anything; for the report
            // line only") that does not say which PRIOR state each expired entry held, and once it runs every one
            // of them just reads EXPIRED. This re-asks the SAME predicate the pure function uses internally
            // (PENDING/COMMITTED/NOT_RUN, a real `at_us`, and `now - at_us >= kKsFlightUs`) as a READ-ONLY scan
            // immediately before calling it, purely to split the about-to-expire set by its CURRENT (pre-call)
            // state for this log/count - it decides nothing and mutates nothing itself.
            uint32_t frExpiringNotRun = 0u, frExpiringOther = 0u;
            if (gXdShot.cont && frMaintNow) {
                for (uint32_t ii = 0; ii < N48_FR_CAPACITY; ii++) {
                    const n48_fr_entry &e = gKsRing.e[ii];
                    if (e.state != N48_FR_PENDING && e.state != N48_FR_COMMITTED && e.state != N48_FR_NOT_RUN) continue;
                    if (e.at_us == 0ull || frMaintNow < e.at_us) continue;
                    if (frMaintNow - e.at_us < kKsFlightUs) continue;
                    if (e.state == N48_FR_NOT_RUN) frExpiringNotRun++; else frExpiringOther++;
                }
                if (frExpiringNotRun && xd_cont_refusal_line())   // 0.0.473 item 2: an exemption refusal's tail, capped
                    HWLOG("flightring: %u NOT_RUN entry(ies) expiring at the %llu us bound - never counted as FENCE "
                          "LATE (F5): a NOT_RUN entry's slot is never written by anything and can never retire by "
                          "fence; this is the timeout catching up with an exemption refusal, not a late fence.",
                          frExpiringNotRun, (unsigned long long)kKsFlightUs);
            }
            uint32_t frNewlyExpired = 0u;
            if (frMaintNow) frNewlyExpired = n48_fr_expire(&gKsRing, 1u, frMaintNow, kKsFlightUs);
            if (frNewlyExpired) hg_pend_flight_expired();   // build 0.0.532 (switch 72 M3, item 7): FLIGHT_EXPIRED of the LIVE seq
            // C5 part 2 (Q3/Q2) — "fence late" (this arm, REPORT ONLY - F5 moved the STOP trigger to
            // gXdContFenceLate4Polls above) and the ring occupancy high-water mark (this arm), read-only
            // bookkeeping taken BEFORE reclamation frees any slot this call is about to expire or has already
            // retired - occupancy counts every entry still occupying a slot (FREE excluded), exactly
            // n48_fr_count's own shape, without needing that function's full per-state breakdown here.
            if (gXdShot.cont) {
                gXdContLog.fenceLate += frExpiringOther;
                gXdContLog.fenceLateNotRun += frExpiringNotRun;
                (void)frNewlyExpired;
                uint32_t occ = 0u;
                for (uint32_t ii = 0; ii < N48_FR_CAPACITY; ii++) if (gKsRing.e[ii].state != N48_FR_FREE) occ++;
                if (occ > gXdContLog.ringOccMax) gXdContLog.ringOccMax = occ;
            }
            (void)n48_sp_sync(&gSpill, &gKsRing);   // build 0.0.522 (switch 76): RETIRED/NOPED free, EXPIRED quarantines - before reclaim
            (void)n48_fr_reclaim_hold(&gKsRing, frHold, frNHold);
        }
        pf_note(N48_PF_T_RINGPOLL, pfR);
    }
    // 0.0.352 — X1. `commit_ok` is no longer the literal 0 it has been since 0.0.302: it is what the COMMIT gate
    // answers over a rewrite that was written and read back. In this build the gate's first rung (`arm == COMMIT`) always
    // refuses, because nothing sets COMMIT; the call is here so that arming it is a one-line decision and not a new code path.
    const uint32_t stampNow = n48_rd32(info, N48_SCB_STAMP);
    // F3 (0.0.461 review) — RE-CHECK THE RISING COUNTERS IMMEDIATELY BEFORE gfxsrc_commit_try. The ring poll loop
    // above (OUT-OF-ORDER, fence-late at 4 polls/250 ms, fence-corrupt) runs BEFORE this call, in the SAME judged
    // frame, AFTER the judged-frame-top stop sequence already ran (at the top of this function) - so evidence it
    // raises could otherwise let ONE MORE frame commit after the STOP line, since `arm` (computed at the top) is
    // a local that cannot retroactively become DECIDE for a stop detected mid-frame. `contStoppedNow` is the
    // second gate: it keeps THIS frame from reaching gfxsrc_commit_try even though `arm` is now stale.
    bool contStoppedNow = false;
    if (gXdShot.cont && gXdShot.state == N48_CM_SHOT_ARMED) {
        if (!contStoppedNow) contStoppedNow = n48_cm_shot_stop_if_rose(&gXdShot, gXdContArmSnap.ringOutOfOrder,
            (uint64_t)gKsRing.outOfOrder, N48_CM_STOP_OUT_OF_ORDER) != 0u;
        if (!contStoppedNow) contStoppedNow = n48_cm_shot_stop_if_rose(&gXdShot, gXdContArmSnap.fenceLate4Polls,
            gXdContFenceLate4Polls, N48_CM_STOP_FENCE_LATE) != 0u;
        if (!contStoppedNow) contStoppedNow = n48_cm_shot_stop_if_rose(&gXdShot, gXdContArmSnap.fenceCorrupt,
            gKsFenceCorrupt, N48_CM_STOP_FENCE_CORRUPT) != 0u;
        if (contStoppedNow) xd_shot_finish("a continuous stop, re-checked immediately before commit_try");
    }
    // 0.0.386: `tgtVa` is the LAST argument and it is THIS frame's first colour target - the same value the
    // `FRAME TARGET` line below prints, taken from the same scan, never re-derived. It is read by one instrument
    // (gfxsrc_ts_before) and by nothing else; the gate does not see it.
    const uint64_t pfC = pf_t0();   // build 0.0.540 (switch 96, T3): commit_try; OFF one load
    gFsLJ.pShape = pShape; gFsLJ.pid = pid;   // build 0.0.548: THIS frame's P shape and submitter, for the learner
    const uint32_t commitOk =(shapeOk && vm.ok && f.reader_ok && !contStoppedNow)
                            ? gfxsrc_commit_try(vm, info, ib0Va, f.ib[0].got, f.nib, arm, verdict, stampNow, tgtVa) : 0u;
    pf_note(N48_PF_T_COMMIT, pfC);
    if (ranPolicy && pf_on()) pf_xlat_outcome(commitOk, verdict == N48_XV_TRANSLATE ? 1u : 0u);   // T4: by the gate's answer
    if (pf_on()) lt_frame_lines(&f, gXdC.judged + 1u, verdict);   // build 0.0.540 item 6(c)/(d): logging only
    // build 0.0.527 (SKIP82.md item 4, X2): a frame the COMMIT gate answered yes for may run: its colour/depth targets and its
    // shader stores are not enumerated, so every switch-82 entry goes (the unknown-write rule). Before Apple's original writes it.
    if (commitOk && gN48Sk82Live) navi48_sk82_ev(N48_SK82_EV_COMMIT, 0u, 0u);
    // build 0.0.529 (CG84.md item 7): a committed frame's CB target bases (the held ones) and DB target bases invalidate every
    // switch-84 key whose VA range holds one; more targets than were held invalidate every key. Before Apple's original writes it.
    if (commitOk && gN48D84Live) navi48_d84_commit();   // fix pass MF-2: stores not enumerated - EVERY key (lock-free, S2)
    // 0.0.421 (MIB-COMMIT B10): frames the COMMIT gate answered yes for, by nib - the "commits by nib" of binding B10.
    if (commitOk) n48_mib0_note_commit(&gMib0, f.nib);
    n550_frame_end(commitOk ? 1u : 0u, pShape);   // build 0.0.550: wo99's per-second commit split; 107's instruments (log-only)
    // build 0.0.537 fix round item 1 (switch 93): the committed tally - this frame's conversions, only when it committed.
    if (commitOk && gPws93On) pws93_commit(f.nib);   // build 0.0.539 fix round item 1: the IB count selects the logged frames
    if (commitOk && gRect92On) rectfb_commit();   // build 0.0.547 (switch 105): committed frames carrying a RECTLIST fallback
    const uint32_t action = n48_sd_action(arm, shapeOk, verdict, commitOk);
    // build 0.0.515 (read-only, returns nothing): Part A's would-gate step and Part B's committed-frame elisions. `tgtVa` is
    // this frame's first colour target (a P's plane).
    cy515_judge(gXdC.judged + 1u, commitOk ? 1u : 0u, pShape,
                arm == N48_SD_ARM_COMMIT ? 1u : 0u, gXdCmGateSeq, tgtVa, &f);
    // build 0.0.531 item 4b (switch 87, read-only): THIS frame's stashed T# records, printed only when the gate answered COMMIT.
    if (__atomic_load_n(&gP87.on, __ATOMIC_ACQUIRE) == N48_P87_ON) p87_frame_end(gXdC.judged + 1u, commitOk ? 1u : 0u, tgtVa);
    if (st103On) st103_frame_end(gXdC.judged + 1u, commitOk ? 1u : 0u, &f);   // build 0.0.544 (switch 103): boxes + signature, log only
    // build 0.0.516 (switch 73, gfx_present73.h): the gate's answer for THIS frame's plane, BEFORE Apple's original runs. A P
    // (one 1040-dword IB, one colour target) keyed by CB0's VRAM offset as the FRAME TARGET line converts it. OFF: not reached.
    if (gP73On) {
        gP73J.isP = pShape; gP73J.commit = commitOk ? 1u : 0u;
        gP73J.gateSeq = gXdCmGateSeq; gP73J.tgtVa = tgtVa; gP73J.tgtVoff = tgtVoff; gP73J.tgtN = tgtN; gP73J.tgtOk = tgtOk;
        gP73J.tgtSys = tgtSys; gP73J.tgtVoffOk = tgtVoffOk; gP73J.held = hHeld; gP73J.fbStart = vm.fbStart;
        gP73J.vramSize = vm.vramSize;
        p73_judge(hVa, hPage, hRes, hSys);
    }
    // build 0.0.525 (switch 80, gfx_cycle80.h C2-C5): AFTER switch 73's step (a P's slot is claimed there), the cycle's own
    // step: the queue, then a P's judgement (its verdict into that slot) or a committed writer. OFF: not reached.
    if (c80_mode()) {
        gC80J.isShape = pShape; gC80J.commit = commitOk ? 1u : 0u;
        gC80J.gateSeq = gXdCmGateSeq; gC80J.tgtVa = tgtVa; gC80J.tgtVoff = tgtVoff; gC80J.tgtN = tgtN; gC80J.tgtOk = tgtOk;
        gC80J.tgtSys = tgtSys; gC80J.tgtVoffOk = tgtVoffOk; gC80J.held = hHeld; gC80J.frame = gXdC.judged + 1u;
        gC80J.ctx = gfxsrc_desc_ctx(ctxSeq);
        c80_judge(hVa, hPage, hRes, vm.ok ? &vm : nullptr);
    }
    n48_sd_note(&gXd, pid, pname[0] ? pname : "unknown", shapeOk, verdict, key, action, n);
    // M4-DESC-KEXT-PORT (switch on only): THE LEDGER IS FED HERE AND NOWHERE ELSE - after the COMMIT gate answered for THIS frame.
    // n48_dl_feed refuses unless commit_ok is 1 AND the gate's reason is N48_CM_OK AND the verdict is TRANSLATE AND the context
    // has a key: a frame that is neutered wrote nothing, so its colour target proves nothing.
    uint32_t dlFed = 0u, dlAdded = 0u, dlGate = (uint32_t)N48_CM_REASONS;   //: the readout's feed half; N48_CM_REASONS prints "?"
    const uint64_t pfL = pf_t0();   // build 0.0.540 (switch 96, T3): the ledger feed; OFF one load
    if (dp && ranPolicy) {
        n48_dl_frame lf {};
        lf.committed = commitOk;
        lf.gate = (shapeOk && vm.ok && f.reader_ok) ? gXdCm.lastReason : (uint32_t)N48_CM_REASONS;
        lf.verdict = verdict;
        lf.nseg = gXdBuild.nseg;
        // 0.0.426 (MIB-COMMIT B9): the ledger's length is the frame's, so it is sum(got_k) over every IB of a concatenated
        // frame and IB 0's own length otherwise. OFF, gXdBuild.mib is 0 and this is 0.0.425's `f.ib[0].got` exactly.
        lf.n = f.ib[0].got;
        if (gXdBuild.mib) {
            uint32_t lsum = 0u;
            for (uint32_t k = 0; k < f.nib; k++) lsum += f.ib[k].got;
            lf.n = lsum;
        }
        lf.ctx = gfxsrc_desc_ctx(ctxSeq);
        lf.seg = gXdBuild.seg;
        lf.out = gXdNew;
        // 0.0.380: THE PHYSICAL-PAGE KEY AT THE FEED. This frame already walked every colour target it named
        // (gfxc_page over its own vm, into hVa/hPage above, for the X9 witness); those rows are handed to the ledger so each
        // entry carries the base page its VA resolved to IN THE FRAME THAT WROTE IT. No second walk, no new plumbing, and
        // nothing is read from them unless `gfxneuter 18` is on. A target that did not resolve holds page 0 there = no key.
        // 0.0.382: and WHETHER OUR OWN CAP TRUNCATED THEM. kXdTgtHold is 8 and hVa[] takes CB0-CB7 across every IB
        // of the frame, so a frame naming more than eight colour targets hands the ledger no page for the ninth onward and the
        // key then refuses with `keyNoPage`. `full` stamps those entries so a run reads "our cap", not "Apple". No decision.
        lf.pg.va = hVa; lf.pg.page = hPage; lf.pg.n = hHeld; lf.pg.full = (tgtN > hHeld) ? 1u : 0u;
        // build 0.0.485 (switch 58, L1): a frame the COMMIT gate answered yes for hands the ledger EVERY per-draw colour
        // target's base page too, resolved through ITS OWN vm by the walker the rows above use (r5_resolve_cb: gfxc_page,
        // `ok ? page : 0`). The rows above come first and keep their answers; an unresolved target stays page 0. A frame that
        // did not commit resolves nothing (its feed refuses anyway). OFF: not reached, and `lf.pg` is exactly the rows above.
        if (ledMid && commitOk) {
            R5Ctx lmc { &vm };
            const uint32_t lmHeld = gLedCbt.n < N48_GCAP_CBT_MAX ? gLedCbt.n : N48_GCAP_CBT_MAX;
            (void)n48_dl_pgx_extend(&gXdLed, &gLedPgx, &lf.pg, gLedCbt.va, lmHeld, gLedCbt.n, &r5_resolve_cb, &lmc);
        }
        // build 0.0.485 (switch 58, L2): the re-shape REPLACE, mirrored into the ledger under gXdLock right before its
        // only feed. OFF this stores the 0 it already holds, and n48_dl_set drops a re-shaped re-feed as it always has.
        gXdLed.replace = ledMid;
        // 0.0.390 ( "Ledger additions: producer token seq + arm epoch per entry"). RECORDED ONLY - no rung
        // reads either, and the feed's own gate is unchanged. gXdCmGateSeq is the token seq the gate answered OK for on
        // THIS frame and is cleared on every other answer, so an entry can never carry another frame's producer.
        lf.tok = gXdCmGateSeq;
        lf.arm_ep = dpEp;
        const uint32_t added = n48_dl_feed(&gXdLed, &lf);
        gfxsrc_rn_save(vm, n, r5ShortRead, action, commitOk);   // build 0.0.523 (switch 77): a committed frame's R5′ record
        if (added) ad112_note_ledger(vm, lf.ctx, lf.tok);   // build 0.0.554 (switch 112): the EVER ledger learns what this committed frame wrote
        if (added) { gXdDp.fedFrames++; gXdDp.added += added; }
        // build 0.0.486 (switch 59): every committed colour target the ledger now holds for this context (this frame's,
        // and any earlier committed frame's still standing - a superset, the fail-closed direction) drops a backing-sourced
        // residency entry it overlaps (ws_resprov.h n48_rp_lin_drop_target). gXdRp is under gXdLock like the ledger. Off, not read.
        if (added && gXdResProvLin && lf.ctx)
            for (uint32_t q = 0; q < gXdLed.n && q < N48_DL_MAX; q++)
                if (gXdLed.e[q].ctx == lf.ctx) (void)n48_rp_lin_drop_target(&gXdRp, lf.ctx, gXdLed.e[q].va, gXdLed.e[q].size);
        dlFed = 1u; dlAdded = added; dlGate = lf.gate;   //: recorded AFTER the feed; none of the three is read by it
    }
    pf_note(N48_PF_T_LEDGER, pfL);
    ad112_frame_end(commitOk ? 1u : 0u);   // build 0.0.554 (switch 112): this frame's accounting and the per-second line
    // build 0.0.544 (switch 103): THE STALE TABLE'S ONLY FEED - every judged frame of an armed (COMMIT-level) arm, after its gate
    // answered: its colour targets marked EXEC (committed) or NOT_EXEC. Writes only gSt103Tab. OFF: not reached.
    if (st103On && arm == N48_SD_ARM_COMMIT) st103_feed(gXdC.judged + 1u, commitOk ? 1u : 0u, hHeld, tgtN);
    // 0.0.353 — X9: a frame we are NOT going to execute leaves every surface it named holding whatever was
    // there before. Record them now the action is known. The witness is an INSTRUMENT: what it holds is never an input to
    // n48_dep_check, because the surfaces it can see (colour targets, and at most eight of them) are a SUBSET of what a
    // refused frame would have written. What it contributes to the check is only what it FAILED to record - an unresolvable
    // target, a row that did not fit, a target past the eighth - each of which refuses. See gfx_dep.h.
    if (action != N48_SD_ACT_TRANSLATE) {
        for (uint32_t q = 0; q < hHeld; q++) n48_dep_note(&gXdDep, hVa[q], hPage[q], hRes[q], hSys[q], verdict, pid);
        if (tgtN > hHeld) gXdDepTrunc += tgtN - hHeld;
        // 0.0.401 (a item 1,b) — THE LUT'S PRODUCER. The LUT's producers are HEADLESS setup halves that
        // this very block neuters; the first one after the arm names the LUT surface in its CB0 (hVa[0]), and it is kept
        // as the SLOT-4 RECORD's cross-check, never as the extent. ONE volatile load while switch 32 is off, and NO line:
        // this is a held-back note site, so a new per-frame line here is exactly what the brief forbids.
        if (gLutOn) gfxsrc_lut_note_producer(gXdBuild.kind, hVa, hHeld);
        // 0.0.390 ( part 5 (iii)) — THE ARM-SCOPED WITNESS AND THE PER-NEUTERED-FRAME RING, fed at the SAME
        // site and from the SAME rows, and INERT unless `gfxneuter 28` is on. The lifetime witness above is untouched.
        // WHAT `complete` REQUIRES, and every clause is a POSITIVE reading, never the absence of a refusal:
        //   - exactly ONE IB (gXdIb holds the LAST IB the read loop filled, so a multi-IB frame's dwords are not all in
        //     hand here; that frame is UNKNOWN by construction rather than by a partial scan),
        //   - that IB read and walked to exactly its declared length (got == len == walk),
        //   - the PM4 walk covering exactly those dwords, with no nested IB and no DISPATCH,
        //   - its memory-destination list fitting the record,
        //   - our own 8-target cap NOT having truncated its colour targets,
        //   - and every program it names IDENTIFIED (key_class XLAT or NO_XLAT; UNKNOWN is unknown).
        // **THE ONE CLAUSE OF's R5 THIS CANNOT ASK IS "store-free".** Whether a program STORES is a property of its
        // ISA, and no row of xlat12_shader_ids.h carries it -'s own "could NOT establish" list says the same of the
        // neutered frames' programs. IDENTIFIED is the available proxy and it is WEAKER; the report line says so, and a
        // reviewer should read every `clean` this rule produces with that written down beside it.
        if (gXpOn) {
            const uint64_t fctx = gfxsrc_desc_ctx(ctxSeq);
            gXdDepArm.rows = N48_DEP_ROWS_MAX;
            n48_dep_arm_scope(&gXdDepArm, gXpScopeSeq);
            if (n48_cp_arm_scope(&gXpRing, gXpScopeSeq)) gXdDepArmTrunc = 0ull;
            for (uint32_t q = 0; q < hHeld; q++) {
                const uint64_t woOver0 = gXdDepArm.over;   // build 0.0.541 item 6: which note FIRST overflows this scope
                n48_dep_note_ctx(&gXdDepArm, fctx, hVa[q], hPage[q], hRes[q], hSys[q], verdict, pid);
                if (gXdDepArm.over > woOver0 && gWoFirstSeq != gXdDepArm.arm_seq)
                    wo99_first(gXdC.judged + 1u, hVa[q], hPage[q], hRes[q], verdict, pid);
            }
            if (tgtN > hHeld) gXdDepArmTrunc += tgtN - hHeld;
            n48_cp_frame cf {};
            cf.ctx = fctx;
            // 0.0.393: WAS THIS SUBMISSION POSITIVELY READ AS OUTSIDE THE CONSUMER'S ADDRESS
            // SPACE? A submission the kext never read (`shapeOk 0`, `f.nib 0`, verdict `shape`) still has a classified
            // `wf` when it is a not-WindowServer frame of the proven shape: `wf->vm.root` is its OWN page-table base and
            // `wf->wsRoot`/`wf->wsPid` are WindowServer's binding. arm13's f11/f12 read root 0x3d6c15000 against
            // WindowServer's 0x3d6c00000. A TRUE shape failure (route PASS) never reached ws_classify, so all four
            // readings are 0/-1 and the frame stays U - the fail-closed direction. This is the reading condition 1
            // asks R5 to be scoped by; it is computed HERE, at the one site that notes a neutered frame, and nowhere else.
            cf.out_of_scope = n48_cp_scope_out((wf && wf->asked && wf->op == kVmidOpenOk) ? wf->vm.root : 0ull,
                                               (wf && wf->asked) ? wf->wsRoot : 0ull,
                                               (wf && wf->asked) ? wf->ownerPid : -1,
                                               (wf && wf->asked) ? wf->wsPid : -1);
            cf.ntgt = hHeld < N48_CP_TGT_MAX ? hHeld : N48_CP_TGT_MAX;
            for (uint32_t q = 0; q < cf.ntgt; q++) cf.tgt[q] = hVa[q];
            const uint32_t oneIb = (f.nib == 1u && f.reader_ok && f.ib[0].got && f.ib[0].len &&
                                    f.ib[0].got == f.ib[0].len && f.ib[0].walk == f.ib[0].len) ? 1u : 0u;
            const uint32_t walkOk = oneIb ? n48_cp_scan_frame(gXdIb, f.ib[0].got, &cf) : 0u;
            uint32_t pgmOk = (f.npgm && f.npgm <= N48_XV_MAX_PGMS) ? 1u : 0u;
            for (uint32_t q = 0; q < f.npgm && q < N48_XV_MAX_PGMS; q++)
                if (f.pgm[q].key_class == N48_XV_PGM_KEY_UNKNOWN) pgmOk = 0u;
            if (tgtN > hHeld) cf.ntgt = N48_CP_TGT_MAX + 1u;   // OUR cap truncated the target list: not a known write-set
            // 0.0.391: `!scanOverFrame` is the 64-item gcap cap, folded in. Without it a frame
            // whose item list the gather truncated could still be `complete`, which is's "scan <= 64 items"
            // asked of nothing - the fail-OPEN named as gap A and confirmed.
            cf.complete = (walkOk && pgmOk && !scanOverFrame && !cf.has_dispatch && cf.ntgt <= N48_CP_TGT_MAX) ? 1u : 0u;
            n48_cp_note(&gXpRing, &cf);
            gXp.noted++;
            // 0.0.395 (R5-REDESIGN.md v2 "R5′" and the three code facts; ): THE NEW RULE'S OWN PER-FRAME
            // RECORD. 0.0.396 ( binding fix 3): it was ALREADY BUILT, IB by IB, from the bodies the read loop
            // above read (no second read); here the recorded destination VAs are resolved through THIS frame's vm and keyed
            // by PHYSICAL page, and the frame is noted. The instruments fill whether or not the new switch (30) is on - the
            // memo's "with 30 OFF the new instruments do move, by design" - and only 30 decides whether n48_dep_check reads
            // the BLIND bucket. `r5f` is zero when the descriptor path is off and BLIND by construction, never empty-clean.
            {
                r5f.out_of_scope = cf.out_of_scope;
                R5Ctx r5c { &vm };
                n48_r5_resolve(&r5f, r5_resolve_cb, &r5c);
                if (r5ShortRead) r5f.ib_ok = 0u;
                if (c80_mode()) c80_heldback(&r5f, tgtN > hHeld ? 1u : 0u, fctx);   // build 0.0.525 (switch 80, C3)
                r3_id_pre();   // build 0.0.550 (log-only): the hazard set's row count and scope BEFORE this note
                n48_r5_note_counted(&gR5Ring, gXpScopeSeq, &r5f, gXdC.judged + 1u,
                                    r5ShortRead ? 1u : 0u, r5ScanOver ? 1u : 0u, r5MaxItems);
                r3_id_post(pid, key, tgtN ? tgtVa : 0ull, f.ib[0].len, f.nib, verdict);   // build 0.0.550: the namer's identity
                r5w_first_blind(&r5f, &f, n, pid, pname, shapeOk, r5ShortRead);   // build 0.0.547 item 2: log-only, every mode
                gR5Ring.raced = gGn.raced;
            }
        }
        // build 0.0.525 (switch 80, C3): switch 28 OFF - no R5' record for this held-back frame: every layer an unknown.
        if (c80_mode() && !gXpOn) c80_heldback(nullptr, 1u, 0ull);
    }
    // 0.0.363: THE PER-FRAME KEY AND TIME, for the first N48_WSF_LINES WindowServer frames after each (re)bind. Until now the key
    // came only from the periodic tally (under the frame's FIRST unknown program) and no verdict line carried a time, so "which
    // program stopped frame #19, and when" had to be reconstructed from log order (the early-window analysis). One short line per
    // frame (N48_WSF_LINE_FMT, bounded under the 512-byte cap by tests/f3_reader_test.cpp): the verdict's own key when it names a
    // program, else the first unknown / no-translation / not-substituted program the frame reads (n48_f3_frame_key), and mach
    // uptime stamped HERE. Read-only; the binding is WindowServer's create # (wf->wsSeq), copied under gWsLock by ws_classify.
    {
        static uint32_t wsLineSeq = 0, wsLineBind = 0, wsLineN = 0;   // under gXdLock
        if (shapeOk && wf && wf->wsState == N48_WS_BOUND) {
            if (wf->wsSeq != wsLineSeq) { wsLineSeq = wf->wsSeq; wsLineBind++; wsLineN = 0; }
            // build 0.0.474 item 1 (10B-COVERAGE.md Q4 item 4 contract (1)) — the boot-total nseg-0 cause
            // counters move on EVERY bound WindowServer frame this is true for, not only the first N48_WSF_LINES
            // kept per bind below, so the gfxneuter report's totals are never capped by this line's own window.
            const uint32_t nseg0 = (verdict == N48_XV_SEG_POLICY && f.nseg == 0u) ? 1u : 0u;
            if (nseg0) {
                if (xvNsegCause == N48_WSF_NSEG_SAMPLED) gXdNseg0.sampled++;
                else if (xvNsegCause == N48_WSF_NSEG_ZERO_SEG) gXdNseg0.zeroSeg++;
                else gXdNseg0.notEligible++;
            }
            if (wsLineN < N48_WSF_LINES) {
                wsLineN++;
                uint32_t kc = 0;
                const uint64_t fk = n48_f3_frame_key(&f, verdict, key, &kc);
                const uint64_t up = latch_now_us();
                // 0.0.370: WHICH RECOGNISER CARRIED THIS FRAME. gXdBuild.kind describes the LAST frame the
                // policy ran for, so it is read here only when the policy ran for THIS one; otherwise the frame declared no
                // kind and the line says UNSET. Reading a stale ENCODER onto a frame nobody classified is exactly the
                // confusion had to leave SUSPECTED.
                HWLOG(N48_WSF_LINE_FMT, (unsigned long long)(gXdC.judged + 1u), wsLineN, wsLineBind,
                      (unsigned long long)(up / 1000000ull), (unsigned long long)(up % 1000000ull), pid, stampNow, n,
                      n48_xv_reason_name(verdict), (unsigned long long)fk, n48_f3_key_class_name(kc),
                      n48_cm_kind_name(ranPolicy ? gXdBuild.kind : (uint32_t)N48_CM_KIND_UNSET), n48_sd_action_name(action),
                      // build 0.0.474 item 1: the cause (or "-" when this frame's own nseg is not 0 / its
                      // verdict is not segment-policy) and the ZERO-SEG class (or "-" otherwise). The class name is
                      // THIS file's own n48_mib_start_name (gfx_mib.h, already included above) - f3_reader.h does
                      // not include gfx_mib.h itself (see N48_WSF_LINE_FMT's own comment).
                      nseg0 ? n48_wsf_nseg_cause_name(xvNsegCause) : "-",
                      (nseg0 && xvNsegCause == N48_WSF_NSEG_ZERO_SEG) ? n48_mib_start_name(xvNsegClass) : "-",
                      // build 0.0.481: " units" when THIS frame's policy pass formed switch-55
                      // units (read only when the policy ran for it, exactly like seg_kind above), "" otherwise.
                      n48_mib_units_mark(ranPolicy ? gXdBuild.units : 0u));
            }
        }
    }
    // 0.0.379 — THE PER-JUDGED-FRAME DESCRIPTOR-LEDGER READOUT, so an N=2 run can be SCORED. item 7: a run
    // that printed only `gXdDpEpoch` and `clears` would print "the lifetime was fine" over a ledger nothing ever fed, and the
    // negative would be read as "the carry failed". One line, N48_DL_LINE_FMT (gfx_desc_port.h, worst case bounded by
    // tests/gfx_desc_port_test.cpp group D under the 491-byte body cap), carrying the sync half, the feed half, the
    // classification of WHY the ledger is in the state it is in, and - the field nobody printed - the dependency reading THE
    // COMMIT GATE ITSELF TOOK on this frame: reason, detail, observer set and the raw source-neuter class count.
    // COST. Nothing here runs unless the descriptor path is ON, and nothing in this function runs at all unless something is
    // armed (the N48_SD_ARM_OFF return at the top). On an unarmed boot, and on an armed boot with `gfxneuter 10` never thrown,
    // this is ZERO lines. With the path on it is capped at kXdDpLines for the boot: arm8 judged 205 frames and logged 30,060
    // lines, so 256 is under 1% of a run's budget and still five times's F1..F22 window.
    // READ-ONLY: it reads our own counters and calls two pure namers. No register, no packet, no gXdLed write, no verdict.
    {
        static constexpr uint32_t kXdDpLines = 256u;
        static constexpr uint32_t kXdDpLines80 = 1024u;   // build 0.0.525 (X4): only while armed and switch 80 is ON or SHADOW
        static uint32_t dpLines = 0;   // under gXdLock, like everything else in this function
        static uint32_t dpWinEpoch = 0;   // build 0.0.544 (switch 103, M 6): a re-opened window gives the cap again
        if (dpWinEpoch != gSt103Win.epoch) { dpWinEpoch = gSt103Win.epoch; dpLines = 0u; }
        if (dp && dpLines < ((c80_mode() && hw_cm_armed()) ? kXdDpLines80 : kXdDpLines)) {
            dpLines++;
            const uint32_t depFresh = (gXdGateDep.frame == gXdC.judged + 1u) ? 1u : 0u;
            HWLOG(N48_DL_LINE_FMT, (unsigned long long)(gXdC.judged + 1u), arm, dpEp, ledBefore, ledAfter,
                  (unsigned long long)gXdLed.clears, (unsigned long long)gXdLed.feeds, (unsigned long long)gXdLed.fedOk,
                  (unsigned long long)gXdLed.added, dlFed, n48_cm_reason_name(dlGate), n48_xv_reason_name(verdict), dlAdded,
                  (unsigned long long)gXdLed.refusedGate, (unsigned long long)gXdLed.refusedCtx,
                  n48_dl_why_name(n48_dl_empty_why(&gXdLed)),
                  depFresh ? n48_dep_reason_name(gXdGateDep.reason) : "GATE-NOT-RUN",
                  (unsigned long long)(depFresh ? gXdGateDep.detail : 0ull), depFresh ? gXdGateDep.observers : 0u,
                  (unsigned long long)(depFresh ? gXdGateDep.rawSubs : 0ull),
                  (unsigned long long)(depFresh ? gXdGateDep.srcNeuters : 0ull),
                  (unsigned long long)(depFresh ? gXdGateDep.forgiven : 0ull),
                  (unsigned long long)gXdLed.reFeedDropped);
        }
    }
    gXdC.judged++;
    if (gXdC.logged < kXdLogFrames && shapeOk) {
        gXdC.logged++;
        HWLOG("gfx-xlat: frame %llu pid %d (%s) stamp %#x %u IB(s) - VERDICT %s%s (detail %#x), IB0 len %u got %u walk %u "
              "non-system pages %u, %u program(s), colour target in VRAM %u -> %s; xlat extra flags %#x rsrc3_gs %#x "
              "(`gfxneuter 27` %s)",
              (unsigned long long)gXdC.judged, pid, pname[0] ? pname : "unknown", stampNow, n,
              n48_xv_reason_name(verdict), key ? " key" : "", detail, f.ib[0].len, f.ib[0].got, f.ib[0].walk,
              f.ib[0].vram_pages, f.npgm, f.target_vram, n48_sd_action_name(action),
              n48_ra_flags(gRaOn, XLAT12_EXTRA_RASTER), n48_ra_rsrc3(gRaOn, XLAT12_RSRC3_GS_CU_EN),
              gRaOn ? "ON" : "OFF");
        if (key) HWLOG("gfx-xlat:   the program the verdict names: key %#018llx", (unsigned long long)key);
        // 0.0.352: THIS frame's own colour target, not the global deduplicated table's. `target-in-vram` has
        // fired 5 times on a population of six distinct VRAM addresses while the display shim presents three, and until now
        // nothing tied a frame to one of them. Read-only.
        HWLOG("gfx-xlat:   FRAME TARGET: %u colour target(s); the first is VA %#llx -> VRAM offset %#llx (%s), resolved %u, "
              "host memory %u. A frame refused at target-in-vram is refused BECAUSE of this address.",
              tgtN, (unsigned long long)tgtVa, (unsigned long long)tgtVoff,
              tgtVoffOk ? "converted" : (tgtSys ? "host memory, no VRAM offset" : "NOT CONVERTIBLE - do not compare"),
              tgtOk, tgtSys);
    }
    IOLockUnlock(gXdLock);
    return action;
}

// 0.0.358 -> 0.0.363: WHAT A NOPed NOT-WINDOWSERVER FRAME WOULD HAVE WRITTEN, read through the SUBMITTER'S OWN root,
// compared with the page WindowServer's F3 texture 0x400006000 resolves to through WINDOWSERVER'S OWN root. READ-ONLY: register
// reads, page-table and IB reads through the MM window, our own tables, log lines. Nothing here writes a register, a page or an IB,
// and nothing here is an input to any verdict, route or action.
// History: 0.0.358 chose the root by probing live contexts (hp1: NOT UNIQUE); 0.0.359 took it from GCVM_CONTEXTn_PAGE_TABLE_BASE
// of the frame's own VMID, cross-checked by the owning record and a PM4 header at IB 0; 0.0.362 resolved the reference
// through WindowServer's own root, by owner. hp4 still could not settle F3: 1 of SecurityAgent's 14 frames read,
// 3 of 4 full reads overflowed the 64-item capture scan, 327 frames skipped because the DECISION's IB buffer was busy, and the
// per-frame line cut at 512 bytes where the reference was printed.
// 0.0.363 (f3_reader.h, tests/f3_reader_test.cpp):
//   - its OWN buffer (gF3Ib) and its OWN lock, taken with IOLockLock: a frame is never skipped because another path is busy,
//     and nothing is sampled - EVERY NOT-WindowServer frame of the proven shape is read and compared;
//   - n48_f3_cb_scan: every colour target bound at every draw (and at the end of the walk) plus every DMA_DATA memory destination,
//     bounded by the IB's length; the one cap (N48_F3_TGT_CAP distinct targets per IB) is LOGGED when hit and the frame is then
//     UNSETTLED, never NO;
//   - the verdict on its OWN short line (`f3-writer: frame #N ... == WS 0x400006000 page ...? YES/NO/UNSETTLED`), bounded by the test;
//   - every resolved target page is kept (n48_f3_pages) and compared RETROSPECTIVELY when the reference first resolves or changes,
//     so frames that ran before WindowServer was bound are compared too (a retro match is SUSPECTED: pages can be reused);
//   - the SDMA watch (f3_sdma_watch, from the drain): the destination of every COPY / WRITE / CONST_FILL in a drained IB, compared
//     as a VRAM offset with the reference's.
static constexpr uint64_t kF3WindowTexVa = N48_F3_TEX_VA;
static constexpr uint32_t kF3LinesPerVmid = 64u, kF3TgtLinesPerVmid = 24u, kF3HeadLinesPerVmid = 4u, kF3AnomalyLines = 64u,
                          kF3RetroLines = 16u, kF3SdmaLines = 32u;
static IOLock   *gF3Lock { nullptr };
static uint32_t *gF3Ib { nullptr };           // the reader's OWN IB buffer (kXdIbDwords), allocated by `gfxneuter 14 | 1 << 8`
// 0.0.370 — THE READER'S RUNTIME SWITCH, OFF BY DEFAULT AND OFF AT BOOT. Through 0.0.369 the reader had no off
// switch at all: `accel gfxneuter 3` allocated its buffer and f3_reader.h's gate read "allocated" as "armed", so arming the
// DECISION armed a 128 ms-per-frame instrument on Apple's own submit thread with no way back short of a reboot. An
// ARMED run must not pay that, so the reader now costs nothing unless a run asks for it BY NAME.
static uint32_t gF3Read { N48_F3_READ_DEFAULT };
// The one place the reader's three entry points ask whether they may run. Read-only either way; `allocated` is the second
// input, so turning the switch on without buffers still reads nothing.
static inline uint32_t f3_reader_on() {
    return n48_f3_should_read(gF3Read, (gF3Lock && gF3Ib) ? 1u : 0u, 0u, 0u);
}
static n48_f3_pages gF3Pages {}, gF3SPages {}; // GFX target pages (PTE form); SDMA destination pages (VRAM-offset form)
static n48_f3_ref gF3Ref {};                  // the current reference, PTE form, under gF3Lock
static n48_f3_ref gF3RefV {};                 // the same, as a VRAM offset (the SDMA comparison's form)
static const char *gF3RefWhy { nullptr };
static struct {
    uint32_t frames, notArmed, refused, headBad, targets, matches, unresolved, capHits, partialIbs, nestedIbs, anomalyLines;
    uint32_t refChanges, retroMatches, retroLines, refRefresh, refRefreshBusy;
    uint32_t v[N48_F3_V_COUNT];
    struct { uint32_t frames, v[N48_F3_V_COUNT], lines, tgtLines, headLines; int32_t pid; char name[20]; } vm[16];
    uint64_t usTotal, usMax;
    uint32_t sIbs, sDsts, sBeyondCap, sCompared, sMatches, sOutside, sUnres, sStops, sLines;
} gF3 {};
static const char *f3_kind_name(uint32_t sys, uint32_t ok) { return !ok ? "UNRESOLVED" : sys ? "HOST" : "VRAM"; }

// The reference, recomputed through WindowServer's OWN root (bound by owner, on its recorded VMID, and only while that VMID's
// hardware base still names its root). Caller holds gF3Lock. On a change (first resolution or a different page) every page held
// so far is compared retrospectively and each match is printed.
static void f3_ref_update_locked(uint32_t wsState, uint32_t wsVmid, uint64_t wsRoot, uint32_t wsSeq, int32_t wsPid) {
    GfxcVm ws {};
    uint64_t page = 0; bool sys = false, ok = false;
    const char *why = "WindowServer NOT IDENTIFIED by owner";
    if (wsState == N48_WS_BOUND && !wsVmid) why = "WindowServer's VMID not yet recorded (no judged frame yet)";
    else if (wsState == N48_WS_BOUND) {
        uint32_t c1 = 0, c2 = 0;
        if (gfxc_vm_open_vmid(ws, wsVmid, c1, c2) != kVmidOpenOk) why = "WindowServer's VMID context not openable";
        else if (ws.root != wsRoot) why = "WindowServer's VMID no longer names its root";
        else if (!(ok = gfxc_page(ws, kF3WindowTexVa, page, sys))) why = "NOT MAPPED in WindowServer's root";
        else why = "resolved";
    }
    n48_f3_ref now {};
    now.ok = ok ? 1u : 0u; now.sys = sys ? 1u : 0u; now.page = ok ? page : 0u;
    n48_f3_ref nowV {};
    if (ok && !sys) {
        bool vok = false;
        const uint64_t voff = vmib_to_vram_off(page, ws.fbStart, ws.vramSize, vok);
        nowV.ok = vok ? 1u : 0u; nowV.page = vok ? (voff & ~0xfffull) : 0u;
    }
    gF3RefWhy = why;
    if (n48_f3_ref_changed(&gF3Ref, &now)) {
        gF3.refChanges++;
        uint32_t idx[kF3RetroLines] = { 0 }, idxS[kF3RetroLines] = { 0 };
        const uint32_t m = n48_f3_pages_retro(&gF3Pages, &now, idx, kF3RetroLines);
        const uint32_t mS = n48_f3_pages_retro(&gF3SPages, &nowV, idxS, kF3RetroLines);
        gF3.retroMatches += m + mS;
        HWLOG("f3-writer: REFERENCE #%u: WS %#llx -> %s page %#llx (VRAM offset %#llx) via create #%u pid %d VMID %u; was %s %#llx",
              gF3.refChanges, (unsigned long long)kF3WindowTexVa, f3_kind_name(now.sys, 1u), (unsigned long long)now.page,
              (unsigned long long)nowV.page, wsSeq, wsPid, wsVmid, f3_kind_name(gF3Ref.sys, gF3Ref.ok), (unsigned long long)gF3Ref.page);
        HWLOG("f3-writer: RETRO pass #%u over %u GFX page(s) and %u SDMA page(s) held: %u + %u MATCH(ES)", gF3.refChanges,
              gF3Pages.used, gF3SPages.used, m, mS);
        for (uint32_t j = 0; j < m && j < kF3RetroLines && gF3.retroLines < 4u * kF3RetroLines; j++, gF3.retroLines++) {
            const n48_f3_page &e = gF3Pages.p[idx[j]];
            HWLOG("f3-writer: RETRO YES (SUSPECTED: page reuse possible) - frame #%u pid %d VMID %u %s VA %#llx -> page %#llx, seen %u",
                  e.frame, e.pid, e.vmid, e.kind == N48_F3_T_DMA ? "DMA dst" : "CB", (unsigned long long)e.va,
                  (unsigned long long)e.page, e.hits);
        }
        for (uint32_t j = 0; j < mS && j < kF3RetroLines && gF3.retroLines < 4u * kF3RetroLines; j++, gF3.retroLines++) {
            const n48_f3_page &e = gF3SPages.p[idxS[j]];
            HWLOG("f3-writer: RETRO YES (SUSPECTED: page reuse possible) - SDMA IB #%u VMID %u dst %#llx -> VRAM offset %#llx, seen %u",
                  e.frame, e.vmid, (unsigned long long)e.va, (unsigned long long)e.page, e.hits);
        }
    }
    gF3Ref = now;
    gF3RefV = nowV;
}

// From WindowServer's own judged frames (hook_gfxCommitIB): keeps the reference current when no other client submits. Try-lock:
// a refresh that finds the reader busy is simply the reader's own refresh, which runs on every frame it reads.
static void f3_ref_refresh(const WsFrame &wf) {
    if (!f3_reader_on()) return;                  // 0.0.370: the reader's reference is the reader's; off means off
    if (!IOLockTryLock(gF3Lock)) { gF3.refRefreshBusy++; return; }
    if (!gF3Ref.ok || (gF3.refRefresh++ % 16u) == 0u) f3_ref_update_locked(wf.wsState, wf.wsVmid, wf.wsRoot, wf.wsSeq, wf.wsPid);
    IOLockUnlock(gF3Lock);
}

static void gfxsrc_other_vmid_targets(const uint8_t *info, uint32_t n, const WsFrame &wf) {
    if (!n || n > N48_SCB_MAX_IBS) return;
    if (!f3_reader_on()) {
        if (__atomic_fetch_add(&gF3.notArmed, 1u, __ATOMIC_RELAXED) == 0u)
            HWLOG("f3-writer: NOT ARMED (0.0.370, : OFF BY DEFAULT) - `accel gfxneuter 14 | 1 << 8` turns the reader "
                  "on and allocates its buffer; NOT-WindowServer frames are not read until then. It costs up to 128 ms per frame "
                  "on Apple's own submit thread, so an ARMED run leaves it off.");
        return;
    }
    const uint64_t t0 = latch_now_us();
    IOLockLock(gF3Lock);                          // its OWN lock: never skipped because the decision is busy
    const uint32_t fno = ++gF3.frames;
    const uint32_t vmid = n48_rd32(info, N48_SCB_VMID) & 0xFu, stamp = n48_rd32(info, N48_SCB_STAMP);
    const uint64_t va0 = (uint64_t)n48_rd32(info, N48_SCB_ENTRY0 + N48_SCB_ENTRY_VA) |
                         ((uint64_t)n48_rd32(info, N48_SCB_ENTRY0 + N48_SCB_ENTRY_VA + 4u) << 32);
    // NOT_WS is routed only for the proven shape, and every such submission was classified: wf is this frame's.
    const GfxcVm own = wf.vm;
    const uint32_t op = wf.asked ? wf.op : (uint32_t)kVmidOpenVmid;
    uint32_t owners = 0, ownSeq = 0; int32_t ownPid = -1; const char *ownName = "none";
    if (op == kVmidOpenOk)
        for (unsigned i = 0; i < kVmCtxSlots; i++) {
            VmCtxObs &e = gVmCtx[i];
            if (e.state != 1) continue;
            uint64_t r = 0; const char *why = "ok";
            if (!vmctx_read_root(e, r, &why) || (r & 0x0000FFFFFFFFF000ull) != own.root) continue;
            owners++; ownPid = (int32_t)e.pid; ownName = e.pname; ownSeq = e.seq;
        }
    f3_ref_update_locked(wf.wsState, wf.wsVmid, wf.wsRoot, wf.wsSeq, wf.wsPid);
    auto &pv = gF3.vm[vmid];
    pv.frames++;
    pv.pid = ownPid;
    for (unsigned k = 0; k + 1 < sizeof(pv.name); k++) { pv.name[k] = ownName[k]; pv.name[k + 1] = 0; if (!ownName[k]) break; }
    uint32_t head[2] = { 0, 0 };
    const uint32_t headGot = (op == kVmidOpenOk && va0) ? gfxc_read(own, va0, head, 2, nullptr) : 0u;
    const bool headOk = headGot == 2u && (head[0] >> 30) == 3u;
    if (pv.headLines < kF3HeadLinesPerVmid) {
        pv.headLines++;
        HWLOG("gfx-src: NOT-WindowServer frame #%u (VMID %u, stamp %#x): root from the HARDWARE - GCVM_CONTEXT%u_PAGE_TABLE_BASE "
              "%#llx, START VA %#llx, CNTL %#x (CONTEXT2's %#x) -> %s; live recorded context(s) owning that root: %u%s (create #%u "
              "pid %d '%s'); IB 0 VA %#llx read THROUGH it: %u dw, head %#010x %#010x -> %s", fno, vmid, stamp, vmid,
              (unsigned long long)own.root, (unsigned long long)own.startVa, wf.cntl, wf.cntl2, gfxc_vmid_open_name(op), owners,
              owners == 1u ? " (UNIQUE)" : owners ? " (NOT UNIQUE)" : " (NONE - owner unknown)", ownSeq, ownPid, ownName,
              (unsigned long long)va0, headGot, head[0], head[1],
              headOk ? "a PM4 type-3 header: this root maps the submitter's IB" : "NOT a PM4 header - targets NOT read");
    }
    n48_f3_frame fr {};
    fr.head_ok = (op == kVmidOpenOk && headOk) ? 1u : 0u;
    fr.ref_ok = gF3Ref.ok;
    // The target the verdict line shows: the first MATCH, else the first target seen.
    uint64_t shVa = 0, shPage = 0; uint32_t shKind = 0, shSlot = 0, shOk = 0, shSys = 0, shMatch = 0;
    if (op != kVmidOpenOk) gF3.refused++;
    else if (!headOk) gF3.headBad++;
    else {
        static n48_f3_tgt tg[N48_F3_TGT_CAP];     // under gF3Lock
        fr.ibs = n;
        for (uint32_t k = 0; k < n; k++) {
            const uint32_t off = N48_SCB_ENTRY0 + N48_SCB_ENTRY_SIZE * k;
            const uint32_t len = n48_rd32(info, off) & 0xFFFFFu;
            const uint64_t va = (uint64_t)n48_rd32(info, off + N48_SCB_ENTRY_VA) |
                                ((uint64_t)n48_rd32(info, off + N48_SCB_ENTRY_VA + 4u) << 32);
            const uint32_t want = len < kXdIbDwords ? len : kXdIbDwords;
            const uint32_t got = (va && want) ? gfxc_read(own, va, gF3Ib, want, nullptr) : 0u;
            n48_f3_scan sc {};
            (void)n48_f3_cb_scan(gF3Ib, got, tg, N48_F3_TGT_CAP, &sc);
            const bool ibFull = len && got == len && sc.walked == got;
            if (ibFull) fr.ibs_full++; else gF3.partialIbs++;
            fr.capped += sc.capped; fr.nested += sc.nested;
            if (sc.capped) gF3.capHits++;
            gF3.nestedIbs += sc.nested;
            const bool anomaly = !ibFull || sc.capped || sc.nested;
            if (pv.tgtLines < kF3TgtLinesPerVmid || (anomaly && gF3.anomalyLines < kF3AnomalyLines)) {
                if (pv.tgtLines < kF3TgtLinesPerVmid) pv.tgtLines++; else gF3.anomalyLines++;
                HWLOG("f3-writer:   frame #%u IB %u VA %#llx: len %u read %u walked %u, %u draw(s), %u target(s)%s%s%s", fno, k,
                      (unsigned long long)va, len, got, sc.walked, sc.draws, sc.total,
                      ibFull ? " (IN FULL)" : " (NOT IN FULL - coverage PARTIAL)",
                      sc.capped ? " - SAFETY CAP HIT: targets past the cap NOT compared" : "",
                      sc.nested ? " - nested IB(s) NOT followed" : "");
            }
            for (uint32_t i = 0; i < sc.stored; i++) {
                const n48_f3_tgt &t = tg[i];
                uint64_t page = 0; bool isSys = false;
                const bool ok = gfxc_page(own, t.va & ~0xfffull, page, isSys);
                const uint32_t c = n48_f3_cmp(&gF3Ref, ok ? 1u : 0u, isSys ? 1u : 0u, page);
                fr.targets++; gF3.targets++;
                if (!ok) { fr.unresolved++; gF3.unresolved++; }
                if (c == N48_F3_CMP_YES) { fr.matches++; gF3.matches++; }
                const uint32_t fresh = ok ? n48_f3_pages_note(&gF3Pages, page, isSys ? 1u : 0u, t.kind, t.va, fno, vmid, ownPid) : 0u;
                if ((!shVa && !shMatch) || (c == N48_F3_CMP_YES && !shMatch)) {
                    shVa = t.va; shPage = page; shKind = t.kind; shSlot = t.slot; shOk = ok ? 1u : 0u; shSys = isSys ? 1u : 0u;
                    shMatch = c == N48_F3_CMP_YES ? 1u : 0u;
                }
                if (c == N48_F3_CMP_YES || pv.tgtLines < kF3TgtLinesPerVmid || (fresh && gF3.anomalyLines < kF3AnomalyLines)) {
                    if (c != N48_F3_CMP_YES) { if (pv.tgtLines < kF3TgtLinesPerVmid) pv.tgtLines++; else gF3.anomalyLines++; }
                    HWLOG("f3-writer:   frame #%u IB %u %s%u VA %#llx -> %s page %#llx%s%s", fno, k,
                          t.kind == N48_F3_T_DMA ? "DMA dst " : "CB", t.kind == N48_F3_T_DMA ? 0u : t.slot,
                          (unsigned long long)t.va, f3_kind_name(isSys ? 1u : 0u, ok ? 1u : 0u), (unsigned long long)page,
                          fresh ? " (new page)" : "", c == N48_F3_CMP_YES ? " - THE SAME PAGE as WS 0x400006000 NOW" : "");
                }
            }
        }
    }
    const uint32_t v = n48_f3_frame_verdict(&fr);
    gF3.v[v]++; pv.v[v]++;
    if (pv.lines < kF3LinesPerVmid || v == N48_F3_V_YES || (v != N48_F3_V_NO && gF3.anomalyLines < kF3AnomalyLines)) {
        if (pv.lines < kF3LinesPerVmid) pv.lines++; else if (v != N48_F3_V_YES) gF3.anomalyLines++;
        char shown[24];
        if (!shVa) snprintf(shown, sizeof(shown), "no target;");
        else snprintf(shown, sizeof(shown), "%s %s%u", shMatch ? "MATCH" : "first", shKind == N48_F3_T_DMA ? "DMA" : "CB",
                      shKind == N48_F3_T_DMA ? 0u : shSlot);
        const char *why = v == N48_F3_V_UNSETTLED ? n48_f3_unsettled_why(&fr) : v == N48_F3_V_NOREF ? gF3RefWhy
                        : v == N48_F3_V_UNREAD ? (op != kVmidOpenOk ? "context not openable" : "IB 0 not a PM4 header") : "";
        HWLOG(N48_F3_LINE_FMT, fno, ownPid, ownName, vmid, fr.targets, fr.ibs && fr.ibs_full == fr.ibs && !fr.capped && !fr.nested
              ? "FULL" : "PARTIAL", shown, (unsigned long long)shVa, f3_kind_name(shSys, shOk), (unsigned long long)shPage,
              (unsigned long long)kF3WindowTexVa, f3_kind_name(gF3Ref.sys, gF3Ref.ok), (unsigned long long)gF3Ref.page,
              n48_f3_verdict_name(v), why[0] ? " - " : "", why);
    }
    const uint64_t dt = latch_now_us() - t0;
    gF3.usTotal += dt;
    if (dt > gF3.usMax) gF3.usMax = dt;
    IOLockUnlock(gF3Lock);
}

// The SDMA watch, from drain_translate_ib (under gDrainLock) over the IB's ORIGINAL dwords, before any translation. Read-only.
// A destination is compared as a VRAM offset page: VMID 0 addresses inside the FB aperture convert directly (the same converter
// the page walk uses); a non-zero VMID is walked through that VMID's own hardware root; anything else is counted, not compared.
static void f3_sdma_watch(uint32_t chanId, uint64_t ib, const uint32_t *d, uint32_t dw, uint32_t vmid) {
    if (!f3_reader_on() || !d || !dw) return;     // 0.0.370: the same switch as the frame reader, read once per drained IB
    static n48_f3_sdst ds[N48_F3_SDMA_CAP];       // under gDrainLock (the caller's): the scan is CPU-only
    n48_f3_sscan ss {};
    (void)n48_f3_sdma_scan(d, dw, ds, N48_F3_SDMA_CAP, &ss);
    __atomic_fetch_add(&gF3.sIbs, 1u, __ATOMIC_RELAXED);
    if (ss.stopped) __atomic_fetch_add(&gF3.sStops, 1u, __ATOMIC_RELAXED);
    if (!ss.total) return;                        // a page-table IB with no memory destination: gF3Lock is never taken
    IOLockLock(gF3Lock);
    const uint32_t ibNo = gF3.sIbs;
    gF3.sDsts += ss.total;
    if (ss.total > ss.stored) gF3.sBeyondCap += ss.total - ss.stored;
    uint64_t fbStart = 0, vramSize = 0;
    const bool ap = navi48_vram_aperture(fbStart, vramSize);
    for (uint32_t i = 0; i < ss.stored; i++) {
        const uint64_t dva = ds[i].va & ~0xfffull;
        uint64_t voff = 0; bool vok = false, sys = false;
        if (vmid == 0u) {
            if (ap && fbStart && dva >= fbStart) voff = vmib_to_vram_off(dva, fbStart, vramSize, vok);
            if (!vok) { gF3.sOutside++; continue; }
        } else {
            GfxcVm vm {}; uint32_t c1 = 0, c2 = 0; uint64_t page = 0;
            if (gfxc_vm_open_vmid(vm, vmid, c1, c2) != kVmidOpenOk || !gfxc_page(vm, dva, page, sys) || sys) { gF3.sUnres++; continue; }
            voff = vmib_to_vram_off(page, vm.fbStart, vm.vramSize, vok);
            if (!vok) { gF3.sUnres++; continue; }
        }
        voff &= ~0xfffull;
        gF3.sCompared++;
        const uint32_t c = n48_f3_cmp(&gF3RefV, 1u, 0u, voff);
        const uint32_t fresh = n48_f3_pages_note(&gF3SPages, voff, 0u, N48_F3_T_SDMA, ds[i].va, ibNo, vmid, -1);
        if (c == N48_F3_CMP_YES) gF3.sMatches++;
        if (c == N48_F3_CMP_YES || (fresh && gF3.sLines < kF3SdmaLines)) {
            if (c != N48_F3_CMP_YES) gF3.sLines++;
            HWLOG("f3-writer: SDMA chan %u IB %#llx (#%u) dword %u op %u/%u VMID %u dst %#llx -> VRAM offset %#llx == WS 0x400006000 "
                  "(VRAM offset %#llx)? %s", chanId, (unsigned long long)ib, ibNo, ds[i].at, ds[i].op, ds[i].sub, vmid,
                  (unsigned long long)ds[i].va, (unsigned long long)voff, (unsigned long long)gF3RefV.page,
                  c == N48_F3_CMP_YES ? "YES" : c == N48_F3_CMP_NO ? "NO" : "NO-REFERENCE (kept for the retro pass)");
        }
    }
    IOLockUnlock(gF3Lock);
}

// The reader's totals, printed by the verb's read.
static void gfxsrc_other_vmid_report() {
    // 0.0.370: the SWITCH's state on the line the reader already prints, so no reading of a run has to infer
    // from "0 frames" whether the reader was off or simply had nothing to read.
    HWLOG("f3-writer: REPORT: switch `gfxneuter 14` is %s (default OFF), buffers %s: %u NOT-WindowServer frame(s) read (EVERY "
          "one: own buffer, own lock, no sample), %u skipped while OFF; %u context not openable, %u IB 0 not PM4; verdicts YES "
          "%u NO %u UNSETTLED %u NO-REFERENCE %u UNREAD %u",
          gF3Read ? "ON" : "OFF", (gF3Lock && gF3Ib) ? "allocated" : "not allocated", gF3.frames,
          gF3.notArmed, gF3.refused, gF3.headBad, gF3.v[N48_F3_V_YES], gF3.v[N48_F3_V_NO], gF3.v[N48_F3_V_UNSETTLED],
          gF3.v[N48_F3_V_NOREF], gF3.v[N48_F3_V_UNREAD]);
    HWLOG("f3-writer: REPORT: %u target(s) compared, %u MATCH(ES) now, %u RETRO match(es); safety cap hits %u, IBs not in full %u, "
          "nested IBs %u, unresolved targets %u; reader time %llu us total, %llu us max per frame", gF3.targets, gF3.matches,
          gF3.retroMatches, gF3.capHits, gF3.partialIbs, gF3.nestedIbs, gF3.unresolved, (unsigned long long)gF3.usTotal,
          (unsigned long long)gF3.usMax);
    HWLOG("f3-writer: REFERENCE now: WS %#llx -> %s page %#llx (VRAM offset %#llx) [%s]; changes %u; pages held GFX %u (over %u), "
          "SDMA %u (over %u); refreshes %u (busy %u)", (unsigned long long)kF3WindowTexVa, f3_kind_name(gF3Ref.sys, gF3Ref.ok),
          (unsigned long long)gF3Ref.page, (unsigned long long)gF3RefV.page, gF3RefWhy ? gF3RefWhy : "never computed",
          gF3.refChanges, gF3Pages.used, gF3Pages.over, gF3SPages.used, gF3SPages.over, gF3.refRefresh, gF3.refRefreshBusy);
    HWLOG("f3-writer: SDMA watch: %u IB(s) scanned, %u destination(s) (%u beyond the per-IB cap), %u compared, %u MATCH(ES), "
          "%u VMID-0 outside VRAM, %u unresolved, %u walk stop(s)", gF3.sIbs, gF3.sDsts, gF3.sBeyondCap, gF3.sCompared,
          gF3.sMatches, gF3.sOutside, gF3.sUnres, gF3.sStops);
    for (uint32_t v = 0; v < 16u; v++) {
        const auto &t = gF3.vm[v];
        if (!t.frames) continue;
        HWLOG("f3-writer:   VMID %u (last owner pid %d '%s'): %u frame(s): YES %u NO %u UNSETTLED %u NO-REFERENCE %u UNREAD %u", v,
              t.pid, t.name, t.frames, t.v[N48_F3_V_YES], t.v[N48_F3_V_NO], t.v[N48_F3_V_UNSETTLED], t.v[N48_F3_V_NOREF],
              t.v[N48_F3_V_UNREAD]);
    }
    for (uint32_t j = 0; j < gF3Pages.used && j < 24u; j++)
        HWLOG("f3-writer:   page %u: frame #%u pid %d VMID %u %s VA %#llx -> %s page %#llx, seen %u", j, gF3Pages.p[j].frame,
              gF3Pages.p[j].pid, gF3Pages.p[j].vmid, gF3Pages.p[j].kind == N48_F3_T_DMA ? "DMA dst" : "CB",
              (unsigned long long)gF3Pages.p[j].va, f3_kind_name(gF3Pages.p[j].sys, 1u), (unsigned long long)gF3Pages.p[j].page,
              gF3Pages.p[j].hits);
}

// =====================================================================================================================
// 0.0.373 — X10: THE ROOT KEYSTONE, ARMED AT THE COMMIT GATE, BEFORE APPLE'S DOORBELL.
// =====================================================================================================================
// THE ORDERING DEFECT arm3 FOUND. arm3's committed frame ran, and the GE faulted WRITING VA
// 0x23f0580000 — which is `gRingMap.vaBase + XLAT12_GE_RING_POS_OFF` (0x00580000, xlat12_ib.h:217): THE GE POSITION
// RING BASE OUR OWN TRANSLATED STREAM PROGRAMS (GE_POS_RING_BASE 0x309a0 = (ring_va + 0x580000) >> 16). Not a
// mistranslated address — an address whose mapping, root[511] in WindowServer's own page table, was never armed.
// Byte-for-byte r96 (AppleHardwareHook.cpp:7383: "the GE had already walked the empty slot and NACKed").
//
// THE FIX IS AN ORDERING ONE. proved all four existing paths are shut on an ARMED recipe; the one that writes the
// right slot in the right context at the right instant — render_drain_keystone() at writeTail — is gated
// `gGfxNeuter != 1u`, which every armed run must hold the other way. This is that write, moved to the COMMIT gate:
// the ONE place that runs on Apple's submit thread, with the root live, after the frame has been judged WindowServer's
// BY OWNER, after the one-shot's token has matched THIS submission, and BEFORE Apple's original writes the
// INDIRECT_BUFFER packet (and so before writeTail and before the doorbell). The rule is gfx_keystone.h's and is pure;
// everything here is the GATHER that feeds it, the one existing write path it calls, and the proof it demands after.
//
// NOTHING NEW IS WRITTEN AND NO NEW WRITE MACHINERY EXISTS. The write is `rootwrite_arm_context` — the single path
// both the verb and the mapVA hook use, with G1..G6 and G8 unchanged and every review change intact — called
// exactly as render_drain_keystone() calls it, on the same thread, at the same phase of the same frame. What is new
// is WHO it is allowed to write (the context ws_ident has BOUND, re-validated at the instant, never CONTEXT2 and
// never "VMID 2") and WHAT MUST BE TRUE AFTERWARDS (both required VAs resolve through that context's own root, or the
// arm REFUSES and the frame is neutered).
//
// INERT BY CONSTRUCTION: the first line of n48_ks_eval is `arm_now != arm_commit -> NOT_ARMED`, and the caller below
// takes that exit before it touches a lock or a register. With COMMIT never armed this function reads nothing,
// writes nothing and logs nothing.
// 0.0.374. Until 0.0.373 this asserted `N48_KS_INVALIDATED_VMID == 2u` - the header's constant against
// the 2 written into rootwrite_arm_context's invalidate. That coupling is gone: the VMID is now threaded through
// RootArmExtra::tlbVmid, so the write path invalidates whatever the keystone bound. What is left to pin is the range
// the invalidate can serve. navi48_gmc_flush_tlb_vmid (Navi48Bringup.cpp:3033) refuses `vmid > 15`, because
// gmc_flush_gpu_tlb sets PER_VMID_INVALIDATE_REQ to `1u << vmid` in a 16-bit field (amd/gmc_v12_0.cpp:1658). That 15
// is a literal in another translation unit, so this assert cannot reach it; it pins THIS side of the pair and names
// the other, and the test suite checks the clause from both directions.
static_assert(N48_KS_MAX_INVALIDATE_VMID == 15u,
              "gfx_keystone.h's VMID cap must match navi48_gmc_flush_tlb_vmid's `vmid > 15` refusal");

// The VAs that must resolve through the committing context's own root before that frame may run. Bits 0 and 1 are the
// pair  requires — the attribute-ring base (SPI_ATTRIBUTE_RING_BASE) and arm3's own fault address, the GE
// POSITION ring base. Bits 2 and 3 are the other two addresses the SAME 15-dword NGG ring block programs, gated too:
// a frame that resolves the first two and faults on the third has learned nothing and cost a panic.
static constexpr uint64_t kKsWalkOff[4] = {
    0ull,                                    // SPI_ATTRIBUTE_RING_BASE
    (uint64_t)XLAT12_GE_RING_POS_OFF,        // GE_POS_RING_BASE  <- arm3's fault VA, 0x23f0580000
    (uint64_t)XLAT12_GE_RING_PRIM_OFF,       // GE_PRIM_RING_BASE
    (uint64_t)XLAT12_GE_RING_DESC_OFF,       // the attribute-ring descriptor the merged GS stage loads
};
static const char *const kKsWalkName[4] = { "SPI_ATTRIBUTE_RING_BASE", "GE_POS_RING_BASE (arm3's fault VA)",
                                            "GE_PRIM_RING_BASE", "the attribute-ring descriptor page" };
static constexpr uint32_t kKsWalkNeed = 0xFu;

static uint32_t gKsAttempts { 0 }, gKsWrites { 0 }, gKsNoops { 0 }, gKsPermits { 0 }, gKsBlocked { 0 };
// 0.0.410 / 0.0.411: records that claimed `wrote && !withdrawn` while the LIVE
// root[511] said otherwise. 0.0.410 re-armed each; withdrew that write, so each is now a fail-closed REC_MISMATCH
// refusal, and this counter tallies exactly those refusals. Counted on the keystone report, never on a per-frame line.
static uint32_t gKsStale { 0 };
// 0.0.411: keystone refusals caused by a withdrawal in progress -- either the marker was set when
// n48_ks_eval ran (verdict N48_KS_WITHDRAWING), or it was set/root[511] changed across the four walks (arm reason
// N48_KSA_WITHDRAWN, when that is what decided the refusal). Counted here and printed on the keystone report line;
// never a per-frame line.
static uint32_t gKsWithdrawing { 0 };
static uint32_t gKsVerdicts[N48_KS_REASONS] {};
struct KsResult {
    uint32_t verdict, guard, status, walkBits, permitted, bracketOk, seq, vmid;
    uint64_t root;
    uint32_t tlbAck;      // 0.0.374: the invalidate for THIS VMID was acknowledged for the standing entry
    uint32_t armReason;   // 0.0.374: n48_ks_arm_reason's - so a refusal after the write has a name too
};
static KsResult gKsLast {};

// Re-run the WHOLE ws_ident selection NOW and copy the binding out. This is the re-validation the rule demands; it is
// the same three calls ws_classify makes, in the same order, under the same lock. It is deliberately NOT the copy
// ws_classify already left in `wf`: a cached decision is not evidence about the instant of the write.
static void ks_revalidate(n48_ws &w, uint32_t &complete) {
    w = n48_ws {}; complete = 0u;
    if (!gWsLock) return;
    WsLive L;
    ws_liveness(L);                          // proc_name, outside our lock
    IOLockLock(gWsLock);
    WsFrame tmp {};
    static n48_ws_rec recsK[kVmCtxSlots];    // under gWsLock, like ws_classify's and ws_vmid_is_ws_now's
    const uint32_t n = ws_snapshot(recsK, 0ull, tmp, L, &complete);
    (void)n48_ws_update_table(&gWs, recsK, n, complete);
    wc98_ws_gen_note();   // build 0.0.541 (switch 98): a moved binding bumps the walk cache's generation
    w = gWs;
    IOLockUnlock(gWsLock);
}

// ═══════════════════════════════════════════════════════════════════════════════════════════════════════════════════════
// build 0.0.497 ( (A) and (B)) — SWITCH 64: KEYSTONE LIVENESS. `gfxneuter 64 | M << 8`: M 1 ON (= 320), M 2
// OFF (= 576, the default and the boot value), bare `64` reads and changes nothing. OFF AT BOOT; joins the continuous
// mid-arm guard (n48_cm_cont_switch_refused). hook_gfxCommitIB LATCHES it ONCE per pass (`ks64`) and hands the same value
// to both halves:
//   (A) commit_keystone_arm, before ANY of its evidence is gathered, polls the frame's judged context's withdrawal marker
//       for at most ~2 ms (gfx_keystone.h n48_ks_wait_run); then every check runs UNCHANGED. A timeout is today's VERDICT 15.
//   (B) the keystone's refusal branch RETIRES the reserved fill member it withdrew (gfx_fillset.h n48_fs_retire_withdrawn),
//       so the window is re-evaluated; the member is NEVER counted committed.
// It writes no register, no page table and nothing of Apple's: (A) only reads the marker and the clock, (B) only moves
// our own fill-set bookkeeping.
//
// THE LOCKS AT THE WAIT (the brief's deadlock question, established from this file):
//   HELD BY THE WAITER: none of ours. gfxsrc_decide_frame takes gXdLock with IOLockTryLock and releases it before it returns
//   (`IOLockUnlock(gXdLock);\n    return action;`), and hook_gfxCommitIB calls the keystone only after that; the wait runs
//   BEFORE ks_revalidate, the only place commit_keystone_arm takes gWsLock (and releases it). gcap_submission's gGcapLock and
//   f3_ref_refresh's gF3Lock are try-locked and released inside those calls. The MM window's lock (gVramMmLock, inside
//   navi48_vram_read_mm) is taken per call and released; the wait makes no MM read. Apple's own locks on the submit thread
//   (the caller of commitIndirectCommandBuffer) are held here as they already are across the keystone's own up-to-100 ms TLB
//   ACK poll (rootwrite_arm_context).
//   TAKEN BY THE UNMAP PATH (hook_unmapVA): gXdLock only by IOLockTryLock (gfxsrc_desc_unmap - never blocks), gVramMmLock
//   (navi48_vram_read_mm / navi48_vram_write_mm), gWsLock via ws_note_gone only when Apple freed the root, and whatever
//   Apple's unmapVA takes. RUN F's own log (run10k driverlog-stream 10410-10413) shows the unmap that held f1's marker log
//   its RETURN - after Apple's unmapVA - between the keystone's VERDICT line 1 and line 2, i.e. while the submit thread was
//   inside commit_keystone_arm: that unmap needed no lock the submit thread held (CONFIRMED for that call; SUSPECTED for
//   every unmap class). The bound makes the worst case ~2 ms and today's refusal, never a deadlock.
static uint32_t gKsWaitOn { 0u };   // switch 64; OFF at boot
static struct {
    uint64_t asked, noRecord, notHeld, released, timeout, maxUs, lastUs, retired;
    uint32_t lastOutcome, lastPolls;
} gKsW {};
static void kswait_report_line(const char *how)
{
    const uint32_t b81 = n48_ks81_wait_bound_us(__atomic_load_n(&gKs81Mode, __ATOMIC_RELAXED));   // build 0.0.526: in use
    HWLOG(N48_KS_WAIT_REPORT_FMT, gKsWaitOn ? "ON" : "OFF (default)", how,
          (unsigned long long)gKsW.asked, (unsigned long long)gKsW.noRecord, (unsigned long long)gKsW.notHeld,
          (unsigned long long)gKsW.released, (unsigned long long)gKsW.timeout, b81, n48_ks81_wait_max_polls(b81),
          (unsigned long long)gKsW.maxUs, n48_ks_wait_name(gKsW.lastOutcome), (unsigned long long)gKsW.lastUs,
          gKsW.lastPolls, (unsigned long long)gKsW.retired);
}
// Item 2: hook_gfxCommitIB's withdrawal branch, AFTER switch 73's WITHDRAWN final (seq, 0). Today's note unless 81 keeps flip mode
// through a KEYSTONE withdrawal (gfx_ks81.h n48_ks81_note_withdrawal: token matched, the guard passed, 73 ON).
static __attribute__((noinline)) void ks81_fm_withdrawal(uint32_t tokMatch, uint32_t guardOk)
{
    if (n48_ks81_note_withdrawal(__atomic_load_n(&gKs81Mode, __ATOMIC_RELAXED), tokMatch, guardOk, 0u, gP73On ? 1u : 0u)) {
        __atomic_fetch_add(&gKs81.noted, 1ull, __ATOMIC_RELAXED);
        navi48_fm_note_withdrawal();
        return;
    }
    __atomic_fetch_add(&gKs81.kept, 1ull, __ATOMIC_RELAXED);
    if (navi48_fm_on()) __atomic_fetch_add(&gKs81.keptOn, 1ull, __ATOMIC_RELAXED);
}
static __attribute__((noinline)) void ks81_report_line(const char *how)
{
    const uint32_t m81 = __atomic_load_n(&gKs81Mode, __ATOMIC_RELAXED);
    const uint32_t b = n48_ks81_wait_bound_us(m81);
    HWLOG(N48_KS81_REPORT_FMT, n48_ks81_mode_name(m81), how, (unsigned long long)gKs81.kept, (unsigned long long)gKs81.keptOn,
          (unsigned long long)gKs81.noted, b, n48_ks81_wait_max_polls(b), n48_ks81_skip_yield(m81) ? "SKIPPED (M4)" : "as today",
          (unsigned long long)gKw.skips, (unsigned long long)gMkh.overflow);
}
// The three callbacks n48_ks_wait_run polls through. The marker read is the SAME full-barrier load hook_unmapVA's
// fetch_add and ks_withdraw_leave_atomic pair with; the clock is drain_now_us (clock_get_uptime); the pause is a 5 us
// busy-wait (IODelay), never a sleep and never a lock.
static uint32_t ks_wait_cb_marker(void *c)
{
    const VmCtxObs *rw = static_cast<const VmCtxObs *>(c);
    return __atomic_load_n(&rw->ksWithdrawing, __ATOMIC_SEQ_CST);
}
static uint64_t ks_wait_cb_now(void *) { return drain_now_us(); }
static void ks_wait_cb_pause(void *) { IODelay(N48_KS_WAIT_POLL_US); }
// (A). Called by commit_keystone_arm after its inert exit and BEFORE ks_revalidate. The record it waits on is the frame's
// JUDGED context (wf.wsSeq AND wf.wsCtx, the same pair clause 6 later requires the re-validation to equal); a frame whose
// binding moved is refused at clause 6 whatever this did. Nothing it reads is handed to the checks: they re-read everything.
__attribute__((noinline)) static void ks_wait_marker_bounded(const WsFrame &wf, uint32_t on, uint32_t gateSeq)
{
    if (!on) return;
    VmCtxObs *rw = nullptr;
    for (unsigned i = 0; i < kVmCtxSlots; i++) {
        VmCtxObs &c = gVmCtx[i];
        if (c.state != 1 || c.seq != wf.wsSeq || reinterpret_cast<uint64_t>(c.ctx) != wf.wsCtx) continue;
        rw = &c; break;
    }
    const n48_ks_wait_io io { &ks_wait_cb_marker, &ks_wait_cb_now, &ks_wait_cb_pause, rw };
    uint32_t polls = 0u;
    uint64_t us = 0ull;
    // build 0.0.526 item 3: the bound in use - 5000 us / 1000 polls at switch 81 M3, else 0.0.497's 2000 us / 400 polls. The
    // wait still decides nothing: every check after it re-reads the marker and the root (fail-closed at any bound).
    const uint32_t bUs = n48_ks81_wait_bound_us(__atomic_load_n(&gKs81Mode, __ATOMIC_RELAXED));
    const uint32_t o = n48_ks_wait_run_b(1u, rw ? 1u : 0u, &io, bUs, n48_ks81_wait_max_polls(bUs), &polls, &us);
    gKsW.asked++;
    if (o == N48_KSW_NO_RECORD) gKsW.noRecord++;
    else if (o == N48_KSW_NOT_HELD) gKsW.notHeld++;
    else if (o == N48_KSW_RELEASED) gKsW.released++;
    else if (o == N48_KSW_TIMEOUT) gKsW.timeout++;
    gKsW.lastOutcome = o; gKsW.lastUs = us; gKsW.lastPolls = polls;
    if (us > gKsW.maxUs) gKsW.maxUs = us;
    if ((o == N48_KSW_RELEASED || o == N48_KSW_TIMEOUT) && xd_cont_line(o == N48_KSW_TIMEOUT))
        HWLOG(N48_KS_WAIT_LINE_FMT, wf.wsSeq, gateSeq, n48_ks_wait_name(o), polls, (unsigned long long)us,
              bUs, n48_ks81_wait_max_polls(bUs));
}

// Arm the keystone for THIS committing frame. Returns true only when the committed frame may run: the mapping is
// claimed (written and verified, or already standing) AND every required VA resolves through that context's own root
// AND the binding did not move across the write. Everything else returns false, which neuters the frame.
// build 0.0.497: `ksWait` is switch 64 as hook_gfxCommitIB latched it for this pass ((A) above).
static bool commit_keystone_arm(const WsFrame &wf, uint32_t tokenMatched, uint32_t gateSeq, KsResult &kr, uint32_t ksWait) {
    kr = KsResult {};
    n48_ks_in k {};
    k.arm_now = xd_arm_now();
    k.arm_commit = (uint32_t)N48_SD_ARM_COMMIT;
    // THE INERT EXIT. Before any lock, any register read, any log line.
    if (k.arm_now != k.arm_commit) {
        kr.verdict = n48_ks_eval(&k);
        return false;
    }
    k.token_matched = tokenMatched; k.gate_seq = gateSeq;
    k.frame_verdict = wf.verdict; k.frame_vmid = wf.vmid;
    k.frame_ws_seq = wf.wsSeq; k.frame_ws_ctx = wf.wsCtx; k.frame_ws_root = wf.wsRoot;

    // build 0.0.497 (A), switch 64 — THE BOUNDED WAIT, BEFORE ANY EVIDENCE IS GATHERED. OFF it returns at once.
    ks_wait_marker_bounded(wf, ksWait, gateSeq);
    n48_ws w {};
    uint32_t complete = 0;
    ks_revalidate(w, complete);
    k.now_complete = complete; k.now_state = w.state; k.now_seq = w.seq; k.now_vmid = w.vmid;
    k.now_ctx = w.ctx; k.now_root = w.root;
    if (w.state == N48_WS_BOUND && w.vmid) {
        GfxcVm v {};
        uint32_t c1 = 0, c2 = 0;
        k.now_hw_ok = (gfxc_vm_open_vmid(v, w.vmid, c1, c2) == kVmidOpenOk) ? 1u : 0u;
        k.now_hw_root = k.now_hw_ok ? v.root : 0ull;
    }

    // The record we would hand to the write: the one whose create # AND object pointer are the bound context's.
    VmCtxObs *e = nullptr;
    for (unsigned i = 0; i < kVmCtxSlots; i++) {
        VmCtxObs &c = gVmCtx[i];
        if (c.state != 1 || c.seq != w.seq || reinterpret_cast<uint64_t>(c.ctx) != w.ctx) continue;
        e = &c; break;
    }
    if (e) {
        uint64_t rootNow = 0; const char *why = "ok";
        k.rec_found = 1u; k.rec_live = (e->state == 1u) ? 1u : 0u; k.rec_seq = e->seq;
        k.rec_ctx = reinterpret_cast<uint64_t>(e->ctx);
        k.rec_id_ok = vmctx_read_root(*e, rootNow, &why) ? 1u : 0u;
        k.rec_root = k.rec_id_ok ? rootNow : 0ull;
        k.rec_wrote = e->wrote; k.rec_withdrawn = e->withdrawn;
        // 0.0.411 — THE WITHDRAWAL MARKER, read here with the SAME full barrier hook_unmapVA sets it
        // under. If set, n48_ks_eval refuses outright (no write, no wait): this call must not run inside the window
        // between hook_unmapVA's clear of root[511] and its re-arm. The marker is re-read after the walks, below.
        k.rec_withdrawing = __atomic_load_n(&e->ksWithdrawing, __ATOMIC_SEQ_CST);
        // 0.0.410 — THE LIVE root[511], read only when the record claims an entry is standing, through
        // the SAME MM window read object (navi48_vram_read_mm) that rootwrite_arm_context's G4 and hook_unmapVA's
        // withdrawal already use at THIS offset. No new mechanism, no new write: this read decides whether the ALREADY
        // verdict may be returned, or whether the record DISAGREES with the hardware. The bound root is the page the
        // walks below walk, so the read and the walks cannot disagree about which page they mean.
        if (e->wrote && !e->withdrawn) {
            uint64_t fbS = 0, vrS = 0;
            bool offOk = false;
            k.rec_written = e->rootWritten;
            if (navi48_vram_aperture(fbS, vrS)) {
                const uint64_t rootOff = vmib_to_vram_off(w.root, fbS, vrS, offOk);
                uint32_t d[2] = { 0, 0 };
                if (offOk && navi48_vram_read_mm(rootOff + (uint64_t)kRingRootSlot * 8u, d, 2)) {
                    k.rec_slot_ok = 1u;
                    k.rec_slot_live = ((uint64_t)d[1] << 32) | d[0];
                }
            }
        }
    }
    k.attempts = gKsAttempts;
    k.ringmap_built = gRingMap.built ? 1u : 0u;
    k.armed_contexts = gArmed; k.armed_cap = (uint32_t)kArmMaxContexts;

    const uint32_t v = n48_ks_eval(&k);
    kr.verdict = v; kr.seq = w.seq; kr.vmid = w.vmid; kr.root = w.root;
    gKsVerdicts[v < N48_KS_REASONS ? v : 0u]++;
    // 0.0.411 — THE RECORD-CORRECTION WRITE 0.0.410 ADDED IS GONE. A record that claims an entry the
    // live root[511] does not show is now REFUSED as REC_MISMATCH by n48_ks_eval (clause 10), never re-armed; this
    // counter survives only as the tally of that specific refusal, printed on the report line. The verdict is computed
    // above, before this, so the count and the verdict cannot disagree.
    if (v == N48_KS_REC_MISMATCH && k.rec_wrote && !k.rec_withdrawn && k.rec_slot_ok &&
        (k.rec_written == 0u || k.rec_slot_live != k.rec_written))
        gKsStale++;
    // 0.0.411: the marker was set when the rule ran, so the arm was refused before any write. This and
    // the post-walk refusal below are the two ways a withdrawal in progress is counted on the report line.
    if (v == N48_KS_WITHDRAWING) gKsWithdrawing++;
    // NOTE (0.0.411, F1): this per-commit line already exceeds the logger's body cap in its tail (measured; see the
    // report's own bounded formats above it), so F1 deliberately adds NOTHING to it. The withdrawal-in-progress
    // refusal is named by the verdict (%s) and counted on the report line; the marker's value is on the POST-WALK line.
    // 0.0.426 (review follow-up, Part B2): SPLIT so each line is under the logger's 512-byte body cap at realistic
    // widths. Through 0.0.425 this was ONE line whose tail (the record half and `attempts`) was silently cut on a long
    // verdict name -'s failure mode. NO FIELD IS DROPPED: line 1 carries the verdict, the arm/token identity
    // and the frame; line 2 carries the re-validation, the record and the boot counters.
    // build 0.0.473 item 2 — THE KEYSTONE'S LINES UNDER A CONTINUOUS ARM: every line below is printed in full
    // for the arm's first K commits (this commit's own `commitFull`, taken at its spend); past them a REFUSAL's lines
    // come from the arm's refusal budget and a routine pass's lines are counted, not printed. A one-shot (`cont` 0)
    // prints every one of them, as 0.0.472 did. The root WRITE's own lines (ARMING and rootwrite_arm_context's) are
    // never capped: they print per write, not per commit.
    const bool ksRefusedV = !n48_ks_mapping_claimed(v);
    const bool ksVLines = xd_cont_line(ksRefusedV);
    if (ksVLines)
    HWLOG(N48_KS_VERDICT_L1_FMT,
          v, n48_ks_name(v), k.arm_now, k.token_matched, k.gate_seq, k.frame_verdict, k.frame_vmid, k.frame_ws_seq,
          (unsigned long long)k.frame_ws_ctx, (unsigned long long)k.frame_ws_root);
    if (ksVLines)
    HWLOG(N48_KS_VERDICT_L2_FMT,
          k.now_state, k.now_complete, k.now_seq, (unsigned long long)k.now_ctx, (unsigned long long)k.now_root,
          k.now_vmid, (unsigned long long)k.now_hw_root, k.now_hw_ok, k.rec_found, k.rec_live, k.rec_id_ok, k.rec_seq,
          (unsigned long long)k.rec_root, k.rec_wrote, k.rec_withdrawn, k.attempts, k.ringmap_built);
    if (ksVLines)
    HWLOG("keystone:   armed contexts %u of at most %u (the same blast-radius bound render_drain_keystone honours).",
          k.armed_contexts, k.armed_cap);
    if (!n48_ks_mapping_claimed(v)) { gKsLast = kr; gKsBlocked++; return false; }

    if (n48_ks_write_needed(v)) {
        gKsAttempts++;                       // counted BEFORE the write: a write that faults is still an attempt
        // 0.0.411 — NO CORRECTION WRITE HERE. 0.0.410 cleared the record's `wrote` and re-armed when
        // the live root[511] disagreed; withdrew that: n48_ks_eval now returns REC_MISMATCH for that case and
        // n48_ks_write_needed is false, so this branch is reached only with a record whose live slot equals what it
        // claims, or with no prior entry at all. The only writers stay the first arm and hook_unmapVA's own re-arm.
        // rootwrite_arm_context's guards are therefore always the unchanged first-arm set (G1 sees alreadyWrote as the
        // record truthfully has it); no path here clears `wrote`, so nothing can bypass G1.
        RootArmExtra ex;
        memset(&ex, 0, sizeof(ex));
        // The owner evidence is ws_ident's own selection: BOUND means exactly one candidate survived
        // (created by WindowServer, that pid alive now under that name, object re-validated, root present).
        ex.ownerRequired = 1u; ex.ownerOk = (w.ncand == 1u) ? 1u : 0u;
        // CONTEXT2 is kept as a VETO only, exactly as the verb keeps it - it is not the selector here.
        const uint32_t gcb0 = navi48_gc_base();
        const uint64_t ctx2 = gcb0 ? ((((uint64_t)navi48_reg_read32(gcb0 + 0x1694) << 32) |
                                       navi48_reg_read32(gcb0 + 0x1693))) & 0x0000FFFFFFFFF000ull : 0ull;
        ex.ctx2Required = 1u; ex.ctx2Agrees = (ctx2 && ctx2 == w.root) ? 1u : 0u;
        ex.measurePower = 1u;
        // 0.0.374: THE INVALIDATE IS FOR THE VMID WE ARMED. `w.vmid` is k.now_vmid - the VMID the
        // re-validation read at this instant, which clause 7 has already proven equals the frame's AND names
        // `w.root` in GCVM_CONTEXTn_PAGE_TABLE_BASE, and which clause 8 has already proven the invalidate can
        // serve. It is also the exact field the post-write bracket below re-reads and compares (w2.vmid ==
        // w.vmid), so the VMID we invalidate, the VMID we armed and the VMID we re-validate are one value.
        ex.tlbVmid = w.vmid;
        HWLOG("keystone: ARMING create #%u root %#llx for the COMMITTING frame - on Apple's submit thread, BEFORE its "
              "INDIRECT_BUFFER packet and before the doorbell. CONTEXT2 names %#llx (%s, veto only); owner evidence "
              "%u (candidates %u). Through rootwrite_arm_context, every guard G1..G6 and G8 unchanged. The "
              "post-write GFXHUB invalidate is for VMID %u - threaded, not hard-coded.",
              e->seq, (unsigned long long)w.root, (unsigned long long)ctx2,
              ex.ctx2Agrees ? "AGREES" : "DOES NOT AGREE", ex.ownerOk, w.ncand, ex.tlbVmid);
        kr.guard = rootwrite_arm_context(e, w.root, /*perform=*/true, /*fromHook=*/false, &ex);
        kr.status = gLastArm.status;
        // 0.0.374: THE INVALIDATE'S OWN ACKNOWLEDGEMENT, read in the same breath as the status so
        // nothing can land in gLastArm between. `tlb` is navi48_gmc_flush_tlb_vmid's return, which is
        // gmc_flush_gpu_tlb's 100 ms poll of the GFXHUB engine-17 ACK register for bit (1 << vmid) - a hardware
        // acknowledgement, not "we wrote the request". It counts only if it was issued for the VMID WE ARMED.
        kr.tlbAck = (gLastArm.tlb && gLastArm.tlbVmid == w.vmid) ? 1u : 0u;
        if (kr.guard == kRootWriteOk && kr.status == 2u) { gArmed++; gKsWrites++; }
    } else {
        gKsNoops++;
        // 0.0.374: AN IDEMPOTENT RE-ARM ISSUES NO INVALIDATE. Nothing is written here and nothing is
        // flushed, so there is no ACK from this call to look at - and gLastArm's would be another call's, quite
        // possibly another context's and another VMID's. The ack we are entitled to believe is the one RECORDED ON
        // THIS ENTRY by whichever write left it standing, and only if that invalidate was for the VMID we are
        // arming on. An entry with nothing recorded gives 0 and REFUSES, which is the fail-closed direction and is
        // the whole reason the gate is not made OK-only: hook_unmapVA's re-arm rewrites the entry behind a flush of
        // its own, and until that flush was a hard-coded VMID 2.
        kr.tlbAck = (e && e->tlbAckAtWrite && e->tlbVmidAtWrite == w.vmid) ? 1u : 0u;
        if (xd_cont_line(false))
        HWLOG("keystone: NO-OP (idempotent) - create #%u already carries our entry; nothing is written a second time, "
              "and nothing is invalidated here either. The entry's OWN record says its invalidate was for VMID %u and "
              "%s; we are arming on VMID %u. The walks below still have to prove the mapping before the frame may run.",
              k.rec_seq, e ? e->tlbVmidAtWrite : 0u,
              (e && e->tlbAckAtWrite) ? "WAS ACKNOWLEDGED" : "was NOT acknowledged (or was never recorded)", w.vmid);
        kr.guard = kRootWriteOk; kr.status = 0u;
    }

    // THE PROOF, IN THE SAME BREATH AS THE WRITE. Both required VAs (and the other two the same ring block programs)
    // walked through THIS context's own root. READ-ONLY.
    const uint32_t gcBase = navi48_gc_base();
    uint64_t fbStart = 0, vramSize = 0;
    if (gcBase && navi48_vram_aperture(fbStart, vramSize) && gRingMap.vaBase) {
        const uint64_t startVa = ((((uint64_t)navi48_reg_read32(gcBase + 0x16b4) << 32) |
                                   navi48_reg_read32(gcBase + 0x16b3))) << 12;
        for (uint32_t i = 0; i < 4u; i++) {
            const uint64_t va = gRingMap.vaBase + kKsWalkOff[i];
            // 0.0.473 item 2: both of this walk's lines (this one and rootwrite_walk_one's) print or are counted together.
            const bool walkLog = xd_cont_line(false);
            if (walkLog)
            HWLOG("keystone: WALK %u of 4 - %s at VA %#llx", i, kKsWalkName[i], (unsigned long long)va);
            else gXdContLog.suppressed++;   // rootwrite_walk_one's own line, skipped below
            if (rootwrite_walk_one(w.root, va, startVa, fbStart, vramSize, "AFTER the keystone", walkLog))
                kr.walkBits |= (1u << i);
        }
    } else if (xd_cont_line(true)) {
        HWLOG("keystone: the walk CANNOT RUN (GC base %u, VRAM aperture %s, ring VA base %#llx) - every walk bit stays "
              "clear, which refuses exactly as a walk that did not resolve does.", gcBase,
              vramSize ? "resolved" : "UNRESOLVED", (unsigned long long)gRingMap.vaBase);
    }

    // ═══════════════════════════════════════════════════════════════════════════════════════════════════════════════
    // 0.0.411 — THE POST-WALK RE-CHECK. The walks above read VRAM through the MM window and can take
    // real time; hook_unmapVA on the client's thread can set the marker the instant after the pre-write read, and a
    // withdrawal that COMPLETES during the walks leaves root[511] zero or re-armed to another value. So BOTH are
    // re-read now, with the same full barrier, and either change WITHDRAWS the arm and neuters the frame. This is what
    // makes a write that slipped through the pre-write check unable to let the frame RUN, and it is the second half of
    // F1's rule. READ-ONLY: no write, no wait. The comparison `expected` is e->rootWritten -- the entry this arm is
    // standing on (what rootwrite_arm_context just wrote, or what the ALREADY path's record already claims).
    uint32_t postWithdrawn = 0u;
    if (e) {
        // The MARKER re-read needs nothing but the record, so it is unconditional; the root[511] re-read needs the
        // aperture, and when that is unavailable `pOk` stays 0 - which n48_ks_post_walk_withdrawn treats as fail-closed.
        const uint32_t mk = __atomic_load_n(&e->ksWithdrawing, __ATOMIC_SEQ_CST);
        uint32_t pOk = 0u;
        uint64_t pLive = 0ull;
        if (gcBase && vramSize) {
            bool offOkP = false;
            const uint64_t rootOffP = vmib_to_vram_off(w.root, fbStart, vramSize, offOkP);
            uint32_t dP[2] = { 0, 0 };
            if (offOkP && navi48_vram_read_mm(rootOffP + (uint64_t)kRingRootSlot * 8u, dP, 2)) {
                pOk = 1u;
                pLive = ((uint64_t)dP[1] << 32) | dP[0];
            }
        }
        postWithdrawn = n48_ks_post_walk_withdrawn(mk, pOk, pLive, e->rootWritten);
        if (postWithdrawn && xd_cont_line(true)) {
            HWLOG("keystone: POST-WALK RE-CHECK - a withdrawal in progress was observed after the four walks (marker "
                  "%u, root[511] %s %#018llx vs the entry this arm stands on %#018llx). The arm is WITHDRAWN and the "
                  "frame is NEUTERED: a committed frame never runs while its root mapping is being taken down.",
                  mk, pOk ? "reads" : "COULD NOT BE READ", (unsigned long long)pLive, (unsigned long long)e->rootWritten);
        }
    }

    // THE BRACKET: the binding must still be the same one after the write as it was before it. rootwrite_arm_context
    // can block up to 100 ms waiting for the invalidate ACK, and state observed before a wait is not evidence about
    // the state after it.
    n48_ws w2 {};
    uint32_t complete2 = 0;
    ks_revalidate(w2, complete2);
    kr.bracketOk = (complete2 && w2.state == N48_WS_BOUND && w2.seq == w.seq && w2.ctx == w.ctx &&
                    w2.root == w.root && w2.vmid == w.vmid) ? 1u : 0u;

    kr.armReason = n48_ks_arm_reason(v, kr.guard, kr.status, kr.tlbAck, kr.walkBits, kKsWalkNeed);
    // 0.0.411: the post-walk re-check is decisive only where the arm would otherwise be permitted -
    // it cannot mask a guard or walk refusal that already has its own name. Applied HERE, after armReason is computed.
    if (postWithdrawn && kr.armReason == N48_KSA_OK) { kr.armReason = N48_KSA_WITHDRAWN; gKsWithdrawing++; }
    kr.permitted = (kr.armReason == N48_KSA_OK && kr.bracketOk) ? 1u : 0u;
    if (kr.permitted) gKsPermits++; else gKsBlocked++;
    // 0.0.411: the post-walk refusal gets its own line, as every other refusal in this header does.
    if (kr.armReason == N48_KSA_WITHDRAWN && xd_cont_line(true))   // 0.0.473 item 2: a refusal line
        HWLOG("keystone: THE ARM IS WITHDRAWN AFTER THE WALKS - the withdrawal marker or the live root[511] moved while "
              "the mapping was being proven (create #%u, VMID %u). The walk bits above may well be full and the "
              "read-back clean; neither is evidence about a slot being taken down underneath us. No frame runs on it.",
              w.seq, w.vmid);
    // 0.0.374: the new clause gets its own line, as every other refusal in this header does.
    if (kr.armReason == N48_KSA_TLB_NOACK && xd_cont_line(true))   // 0.0.473 item 2: a refusal line
        HWLOG("keystone: THE GFXHUB TLB INVALIDATE FOR VMID %u WAS NOT ACKNOWLEDGED - the entry is in Apple's page "
              "table and reads back clean, and the walks may well resolve, but NONE OF THAT READS THE TLB. The "
              "walker may still be serving the cached EMPTY root[511] that NACKed arm3. The arm is "
              "WITHDRAWN and the frame is NEUTERED: the keystone exists to guarantee this write is visible to the "
              "GPU, and an unacknowledged invalidate means it may not be.", w.vmid);
    if (xd_cont_line(!kr.permitted))   // 0.0.473 item 2: routine when PERMITTED, a refusal line when not
    HWLOG("keystone: THE ARM IS %s - verdict %u, guard %u, write status %u (2 = written and read back byte-identical), "
          "invalidate for VMID %u acknowledged %u, walk bits %#x of %#x required (bit 0 attribute ring, bit 1 GE POS = "
          "arm3's fault VA, bit 2 GE PRIM, bit 3 descriptor page), binding unchanged across the write %u. ARM REASON "
          "%u - %s. %s",
          kr.permitted ? "PERMITTED: the committed frame may run" : "REFUSED: the frame will be NEUTERED",
          v, kr.guard, kr.status, w.vmid, kr.tlbAck, kr.walkBits, kKsWalkNeed, kr.bracketOk,
          kr.armReason, n48_ks_arm_name(kr.armReason),
          kr.permitted ? "Every VA the translated stream's NGG ring block programs resolves through the committing "
                         "context's own root."
                       : "A committed frame NEVER runs against an unproven mapping (: that cost a hung "
                         "channel, six failed GPU restarts and a watchdog panic).");
    gKsLast = kr;
    return kr.permitted != 0u;
}

static void keystone_report() {
    // 0.0.410: the two LONG reason names are split onto their own line. The pre-0.0.410 single line
    // measured ~603 bytes at its widest arguments even before the STALE count - over both the brief's 480-byte cap and
    // the logger's own N48_LOG_CAP_BODY - so its tail was being cut silently. Counts first; the names next.
    // 0.0.411: the STALE parenthetical is replaced by two named counters, so the new
    // withdrawal-in-progress refusal is counted on THIS line without growing it past the 480-byte body cap.
    HWLOG(N48_KS_REPORT_FMT,
          gKsAttempts, gKsWrites, gKsNoops, gKsPermits, gKsBlocked, gKsStale, gKsWithdrawing, gKsLast.verdict,
          gKsLast.guard, gKsLast.status, gKsLast.tlbAck, gKsLast.walkBits, kKsWalkNeed, gKsLast.bracketOk,
          gKsLast.seq, gKsLast.vmid, (unsigned long long)gKsLast.root, gKsLast.armReason);
    HWLOG(N48_KS_REPORT_NAMES_FMT,
          n48_ks_name(gKsLast.verdict), n48_ks_arm_name(gKsLast.armReason));
    for (uint32_t i = 0; i < N48_KS_REASONS; i++)
        if (gKsVerdicts[i])
            HWLOG(N48_KS_REPORT_TALLY_FMT, i, gKsVerdicts[i], n48_ks_name(i));
}

// build 0.0.531 item 4: noinline, so the timed entry below (hook_gfxCommitIB_timed, the one installed in the vtable) adds its own
// small frame ON TOP of this unchanged one instead of this frame growing.
static __attribute__((noinline)) uint64_t hook_gfxCommitIB(void *self, void *info);
static uint64_t hook_gfxCommitIB(void *self, void *info) {
    typedef uint64_t (*Fn)(void *, void *);
    const Fn orig = reinterpret_cast<Fn>(gOrigCommitIB);
    if (!orig) return 0;
    gGs.calls++;
    // 0.0.410: only THIS call's gate may set the reserved-fill commit; a stale one from any earlier call
    // is cleared here so it can never be consumed by a later frame's keystone.
    gFsPend.active = 0u;
    gFsPlanePend = 0u;   // 0.0.420 (P1): the same for the second window's plane reservation
    gFs85.s3_pend = 0u;  // build 0.0.530 (S3): and for an admitted source fill
    // build 0.0.517: only a GFX-channel submission starts a p73 call. Through 0.0.516 a submission on
    // another channel cleared judged/pend_seq in the middle of a GFX one. Kept BEFORE the disarmed pass (not moved after
    // it) because that pass's own GFX branch asks p73_after_decide, which reads the `judged` this clears.
    if (gP73On && self == gPm4GfxChan) n48_p73_call_begin(&gP73);   // build 0.0.516 (switch 73): nothing judged yet
    if (c80_mode() && self == gPm4GfxChan) c80_call_begin();   // build 0.0.525 (switch 80): nothing judged yet
    if (gGfxNeuter != 1u || self != gPm4GfxChan || reinterpret_cast<uintptr_t>(info) < kKernelHalfBase) {
        gGs.passDisarmed++;
        if (gP73On && self == gPm4GfxChan) p73_after_decide();   // build 0.0.516: an unjudged GFX frame: every plane UNKNOWN
        if (c80_mode() && self == gPm4GfxChan) c80_after_decide();   // build 0.0.525: unjudged - every layer an unknown
        if (gXdDescPort) __atomic_fetch_add(&gXdDpEpoch, 1u, __ATOMIC_RELAXED);   // M4-DESC-KEXT-PORT: untranslated -> ledger void
        const uint64_t pfO = pf_t0();   // build 0.0.540 (switch 96, T2): each orig call; OFF one load
        const uint64_t rvP = orig(self, info);
        pf_note(N48_PF_T_ORIG_PASS, pfO);
        return rvP;
    }
    void *tp = *reinterpret_cast<void *const *>(reinterpret_cast<const char *>(self) + kPm4GfxTemplateOff);
    uint32_t n = 0, why = N48_SRC_ARG, route = N48_ROUTE_PASS;
    // 0.0.358 closed the VMID escape; 0.0.362 takes WHOSE frame it is from the OWNER of its VM
    // context, not from the VMID number (hp3,: VMID 2 was the draw client's, WindowServer drew on VMID 3). A submission of
    // the proven shape is asked of ws_classify (ws_ident.h): DECIDE only if it is WindowServer's by owner, NOT_WS - neutered,
    // never judged - for every other client and for every frame while WindowServer is unidentified or ambiguous. PASS is the
    // same set 0.0.361 passed (tests/gfx_neuter_test.cpp, owner property).
    WsFrame wf {};
    wf.verdict = N48_WSF_NONE; wf.wsPid = -1; wf.ownerPid = -1;
    if (reinterpret_cast<uintptr_t>(tp) >= kKernelHalfBase) {
        uint32_t shapeN = 0;
        const uint32_t shape = n48_gfxsrc_shape(reinterpret_cast<const uint8_t *>(info), reinterpret_cast<const uint32_t *>(tp),
                                                &shapeN);
        if (shape == N48_SRC_OK) {
            const uint64_t pfW = pf_t0();   // build 0.0.540 (switch 96, T2); OFF one load
            ws_classify(reinterpret_cast<const uint8_t *>(info), wf);
            pf_note(N48_PF_T_WSCLASS, pfW);
        }
        route = n48_gfxsrc_route_owner(reinterpret_cast<const uint8_t *>(info), reinterpret_cast<const uint32_t *>(tp),
                                       (shape == N48_SRC_OK && wf.asked && wf.verdict == N48_WSF_JUDGE) ? 1u : 0u, &n, &why);
    }
    // 0.0.282: READ-ONLY capture of the submission as Apple handed it to us, before any verdict or neuter.
    const uint64_t pfG = pf_t0();   // build 0.0.540 (switch 96, T2); OFF one load
    gcap_submission(self, reinterpret_cast<const uint8_t *>(info), why);
    pf_note(N48_PF_T_GCAP, pfG);
    // step 3: the translate-or-neuter decision. Off unless `accel gfxneuter 3` armed it; at DECIDE it computes and counts
    // the verdict and still returns NEUTER, so the ring behaviour is identical to 0.0.301's. Its inputs are exactly 0.0.357's:
    // shape OK only for N48_SRC_OK, and the count only then.
    const uint64_t wtDecide0 = wt_ticks();   // build 0.0.531 item 4 (log-only): the judge's wall time
    const uint32_t xdAction = gfxsrc_decide_frame(reinterpret_cast<const uint8_t *>(info), why == N48_SRC_OK ? 1u : 0u,
                                                  why == N48_SRC_OK ? n : 0u, &wf);
    wt_note_since(&gWtDecide, wtDecide0);
    if (pf_on()) pf_note_slow(N48_PF_T_JUDGE, wtDecide0);   // build 0.0.540 (switch 96, T2): the judge; OFF one load
    if (wf.asked && wf.verdict == N48_WSF_JUDGE) f3_ref_refresh(wf);   // 0.0.363: F3's reference, read-only (try-lock)
    // build 0.0.516 (switch 73): a WindowServer IB frame the judge never saw (busy lock, arm OFF; no frame cap since 0.0.517) may have been a P,
    // so every plane is UNKNOWN (held) until its next committed P. Other clients' frames are neutered below and draw nothing.
    if (gP73On && route == N48_ROUTE_DECIDE) p73_after_decide();
    if (c80_mode() && route == N48_ROUTE_DECIDE) c80_after_decide();   // build 0.0.525 (switch 80, C3): unjudged
    if (route == N48_ROUTE_NOT_WS) {
        // THE ACTION ON THIS CLASS IS NEUTER, today. A translate path for other clients' frames, when one exists, decides HERE,
        // over the submitter's own root (the reader gfxsrc_other_vmid_targets finds); nothing upstream of this branch changes.
        gfxsrc_other_vmid_targets(reinterpret_cast<const uint8_t *>(info), n, wf);   // read-only, before the entries are zeroed
        uint32_t savedO[N48_SCB_MAX_IBS] = { 0 };
        n48_gfxsrc_zero(reinterpret_cast<uint8_t *>(info), n, savedO);
        if (gGs.otherLogged < 16u) {
            gGs.otherLogged++;
            char nm[20] = { 0 };
            proc_selfname(nm, (int)sizeof(nm));
            const uint8_t *ib = reinterpret_cast<const uint8_t *>(info);
            HWLOG("gfx-src: submission NEUTERED AT THE SOURCE - NOT WINDOWSERVER'S BY OWNER (%s): VMID %u, whose page-table base "
                  "%#llx is owned by create #%u pid %d '%s' (%u record(s)); WindowServer: %s create #%u pid %d VMID %u. flags %#x "
                  "count %u stamp %#x, first IB VA %#llx len %u, thread pid %d (%s); it is never judged, never translated; "
                  "CP_RB0_RPTR %#x WPTR %#x (line %llu of at most 16)",
                  n48_ws_frame_name(wf.verdict), n48_rd32(ib, N48_SCB_VMID) & 0xFu,
                  (unsigned long long)(wf.op == kVmidOpenOk ? wf.vm.root : 0ull), wf.ownerSeq, wf.ownerPid, wf.ownerName,
                  wf.owners, wf.wsState == N48_WS_BOUND ? "BOUND" : n48_ws_state_name(wf.wsState), wf.wsSeq, wf.wsPid,
                  wf.wsVmid, n48_rd32(ib, N48_SCB_FLAGS), n, n48_rd32(ib, N48_SCB_STAMP),
                  (unsigned long long)((uint64_t)n48_rd32(ib, N48_SCB_ENTRY0 + N48_SCB_ENTRY_VA) |
                                       ((uint64_t)n48_rd32(ib, N48_SCB_ENTRY0 + N48_SCB_ENTRY_VA + 4u) << 32)),
                  savedO[0] & 0xFFFFFu, proc_selfpid(), nm, navi48_reg_read32(kRegCpRb0Rptr),
                  navi48_reg_read32(kRegCpRb0Wptr), (unsigned long long)gGs.otherLogged);
        }
        hg_pend_exit();   // build 0.0.510 (switch 72) EXIT 1 of 4: NOT WindowServer's - never committed
        const uint64_t pfO = pf_t0();   // build 0.0.540 (switch 96, T2); OFF one load
        const uint64_t rvO = orig(self, info);
        pf_note(N48_PF_T_ORIG_NOTWS, pfO);
        n48_gfxsrc_restore(reinterpret_cast<uint8_t *>(info), n, savedO);
        gGs.neuteredOtherSubs++;
        gGs.neuteredOtherIbs += n;
        // 0.0.372: X9-F's census, AFTER the counter it partitions, under the same lock the bind takes.
        if (gWsLock) {
            IOLockLock(gWsLock);
            fg_note_drop_locked(wf, 0u, gGs.neuteredSubs + gGs.neuteredOtherSubs);
            IOLockUnlock(gWsLock);
        } else {
            gFgLive.total++; gFgLive.unattributed++; gFgLive.incomplete++;
        }
        return rvO;
    }
    if (why != N48_SRC_OK) {
        gGs.refused[why < 6u ? why : 5u]++;
        if (gXdDescPort) __atomic_fetch_add(&gXdDpEpoch, 1u, __ATOMIC_RELAXED);   // M4-DESC-KEXT-PORT: untranslated -> ledger void
        if (gGs.refusedLogged < 16u) {
            gGs.refusedLogged++;
            char nm[20] = { 0 };
            proc_selfname(nm, (int)sizeof(nm));
            const uint8_t *ib = reinterpret_cast<const uint8_t *>(info);
            HWLOG("gfx-src: submission NOT neutered at the source (reason %u: 1 not an IB-list frame, 3 IB count, 4 template not "
                  "padding, 5 no template; 2 is no longer a pass reason since 0.0.362 - the shape ignores the VMID) - "
                  "flags %#x vmid-field %#x count %u stamp %#x, thread pid %d (%s); the writeTail walk NOPs its INDIRECT_BUFFER "
                  "packets of ANY VMID (0.0.358)", why, n48_rd32(ib, N48_SCB_FLAGS), n48_rd32(ib, N48_SCB_VMID),
                  n48_rd32(ib, N48_SCB_COUNT), n48_rd32(ib, N48_SCB_STAMP), proc_selfpid(), nm);
        }
        hg_pend_exit();   // build 0.0.510 (switch 72) EXIT 2 of 4: a refused shape - never committed
        const uint64_t pfO = pf_t0();   // build 0.0.540 (switch 96, T2); OFF one load
        const uint64_t rvR = orig(self, info);
        pf_note(N48_PF_T_ORIG_REFUSED, pfO);
        return rvR;
    }
    // 0.0.352 — X1: THE TRANSLATE BRANCH, AND WHAT IT NOW INSTALLS.
    // Until 0.0.351 this line passed Apple's UNREWRITTEN IB: `orig` writes an INDIRECT_BUFFER packet naming the entry's own VA,
    // and the bytes at that VA were still Apple's gfx10 stream. That is precisely why arming COMMIT was refused - the branch
    // would have handed the CP an untranslated IB, the shape that hung the engine and killed the accelerator in `live2`.
    // It is correct now for one reason and one reason only: gfxsrc_decide_frame cannot return TRANSLATE unless n48_cm_gate
    // answered COMMIT, which requires the rewrite to have been written into THOSE pages and read back byte for byte. So the
    // bytes at the VA are ours, `orig` points the CP at them, and nothing here needs to copy anything.
    // The identity check is the second half of it: the gate ran on a frame, this hook runs on a frame, and "some frame was
    // rewritten" must never be read as "this frame was rewritten". A token that does not match THIS submission block, its
    // stamp, its IB count and IB 0's VA and length falls through to the neuter - the fallback, which works.
    if (xdAction == N48_SD_ACT_TRANSLATE) {
        const uint8_t *ib = reinterpret_cast<const uint8_t *>(info);
        const uint64_t va0 = (uint64_t)n48_rd32(ib, N48_SCB_ENTRY0 + N48_SCB_ENTRY_VA) |
                             ((uint64_t)n48_rd32(ib, N48_SCB_ENTRY0 + N48_SCB_ENTRY_VA + 4u) << 32);
        // 0.0.426 (MIB-COMMIT B7): the frame's identity is built from EVERY entry of `info` when the rewrite's token says the
        // frame was a concatenation, so an IB 1..3 that differs from the rewritten frame withdraws the COMMIT at the hook.
        // OFF (gXdCmToken.mib 0) this is exactly 0.0.425's five-field token and the arrays are never read.
        n48_cm_token here {};
        here.info = info; here.va = va0; here.stamp = n48_rd32(ib, N48_SCB_STAMP);
        here.n = n48_rd32(ib, N48_SCB_ENTRY0) & 0xFFFFFu; here.nib = n; here.seq = gXdCmToken.seq;
        here.mib = gXdCmToken.mib;
        if (here.mib)
            for (uint32_t k = 0; k < n && k < N48_XV_MAX_IBS; k++) {
                const uint32_t eoff = N48_SCB_ENTRY0 + N48_SCB_ENTRY_SIZE * k;
                here.ib_va[k] = (uint64_t)n48_rd32(ib, eoff + N48_SCB_ENTRY_VA) |
                                ((uint64_t)n48_rd32(ib, eoff + N48_SCB_ENTRY_VA + 4u) << 32);
                here.ib_n[k] = n48_rd32(ib, eoff) & 0xFFFFFu;
            }
        // 0.0.373 — X10: THE KEYSTONE, HERE, BEFORE APPLE'S ORIGINAL. The token match is the frame's
        // identity; the keystone is the frame's MAPPING. arm3 had the first and not the second, and the CP
        // faulted writing the GE position ring base our own stream programs. A frame may pass this line only if
        // root[511] is armed in the committing context AND every VA that ring block names resolves through that
        // context's own root. A refusal falls through to the neuter below - the same fallback a token mismatch takes,
        // which works - so the worst case of this change is a boot that commits nothing.
        const bool tokMatch = n48_cm_token_match(&gXdCmToken, &here) != 0;
        // 0.0.444 (an internal review note (B) item 5(ii)) — NO ENTRY, NO KEYSTONE, NO RUN. The push at the gate stamp
        // (gfxsrc_commit_try, above) is this frame's ONLY route to a ring entry; if it is not still PENDING here -
        // never pushed at all (unreachable when tokMatch holds, since the token and the push share one commit's
        // token seq), or already taken by a concurrent free (Q2's SUSPECTED gap: another thread's token-mismatch
        // free racing on the shared `gXdCmToken.seq` before 0.0.444's PENDING -> NOT_RUN fix, or any other free) -
        // there is nowhere left for this commit's flight to be tracked, so the keystone must not run for it. This
        // folds into `ksOk` exactly where `tokMatch` already does, so the keystone-refusal branch below (which frees
        // this frame's OWN entry by seq) still runs unchanged - freeing an already-absent PENDING entry is its own
        // documented no-op.
        // 0.0.446 ( fix (4)): the SAME predicate 0.0.444 wrote inline (`tokMatch && n48_fr_find(...) &&
        // state == PENDING`), now answered by the pure n48_fr_keystone_guard so the refusal below can say WHICH of
        // the two refused - the guard (the keystone never ran) or the keystone itself - on its own line.
        uint32_t frGuardState = N48_FR_STATES;
        const uint32_t frGuard = n48_fr_keystone_guard(&gKsRing, tokMatch ? 1u : 0u, here.seq, &frGuardState);
        const bool frHasPendingEntry = (frGuard == N48_FR_GUARD_OK);
        KsResult kr {};
        // build 0.0.497 — SWITCH 64, LATCHED ONCE FOR THIS PASS: the keystone's bounded wait (A) and the refusal
        // branch's fill-member retirement (B) below both read this one value, never the switch's global again.
        const uint32_t ks64 = gKsWaitOn ? 1u : 0u;
        const bool ksOk = frHasPendingEntry && commit_keystone_arm(wf, 1u, gXdCmGateSeq, kr, ks64);
        if (!(tokMatch && ksOk)) cy515_withdraw_queue(here.seq);   // build 0.0.515 (read-only): its writes never ran
        if (gP73On && !(tokMatch && ksOk)) p73_final(here.seq, 0u);   // build 0.0.516: token/guard/keystone -> WITHDRAWN
        if (c80_mode() && !(tokMatch && ksOk)) c80_writer_lost(here.seq);   // build 0.0.525 (switch 80, C4): lost after the gate
        // build 0.0.518 (switch 74): a flag; the next present restores A. build 0.0.526 (switch 81): AFTER 73's final above,
        // and a KEYSTONE withdrawal (token matched, the guard passed) with 73 ON keeps flip mode at 81 M1/M3/M4; otherwise today's.
        if (!(tokMatch && ksOk)) ks81_fm_withdrawal(tokMatch ? 1u : 0u, frHasPendingEntry ? 1u : 0u);
        // C5 part 2 (Q3) — "keystone written/no-op/refused" and "walk-bits OK", this arm. ONLY counted when
        // `frHasPendingEntry` - i.e. commit_keystone_arm actually RAN and `kr` is its real answer, not the
        // zero-valued default a guard refusal leaves it at (the exact liar  fix (4) named: a
        // zero-valued KsResult reads as "verdict 0 = N48_KS_OK", which is why the guard has its own separate
        // refusal line rather than sharing this one). A guard refusal is counted as "refused" too - the frame's
        // keystone step did not succeed either way - but never as "written".
        if (gXdShot.cont) {
            if (frHasPendingEntry) {
                if (kr.verdict == N48_KS_OK) gXdContLog.ksWritten++;
                else if (kr.verdict == N48_KS_ALREADY) gXdContLog.ksNoOp++;
                else gXdContLog.ksRefused++;
                if (kr.walkBits == kKsWalkNeed) gXdContLog.walkBitsOk++;
            } else {
                gXdContLog.ksRefused++;
            }
        }
        if (tokMatch && !ksOk) {
            // C5 part 1 (an internal design note Q1, gfx_flightring.h item 2) — A REFUSAL FREES ONLY ITS OWN
            // ENTRY. This REPLACES 0.0.431's stash/restore of the single `gKsFlight` record: that fix existed
            // ONLY because ONE shared record could be stamped by commit B over commit A's still-executing flight, so
            // B's refusal had to RESTORE A's record rather than clear it. With the ring, B's push and A's push are
            // TWO SEPARATE ENTRIES; freeing B's own entry (by its own seq) never touches A's, which is still
            // PENDING/COMMITTED/NOT_RUN exactly as it was before this refusal. There is nothing left to restore.
            // `here.seq` is a straight copy of `gXdCmToken.seq` (see its assignment above), so this frees the SAME
            // entry the push above created. A refusal on an entry that is not PENDING (already COMMITTED by an
            // EARLIER keystone pass on the same seq — unreachable in this build, since each seq's keystone arm runs
            // at most once) is a safe no-op (gfx_flightring.h's own fail-closed shape).
            (void)n48_fr_free_by_seq(&gKsRing, here.seq);
            // build 0.0.522 (switch 76): the keystone refused THIS frame (its own seq: tokMatch) - it is neutered at the source
            // and never runs, so its spill slice may be freed (applied under gXdLock at the next pass top).
            (void)n48_sp_request(&gSpill, here.seq, N48_SP_REQ_KS_REFUSED);
            // C5 part 1 (hygiene, an internal design note Q4) — THE LEDGER UN-FEED. This frame's gate answered
            // OK (it reached this branch only because `tokMatch` held and the KEYSTONE then withdrew it), so
            // n48_dl_feed may already have recorded entries for it (gfxsrc_decide_frame feeds the ledger from the
            // gate's OWN answer, before the keystone ever runs). Those entries describe pixels this frame never
            // drew; remove exactly the ones IT fed, by its own token seq, and nothing else.
            // 0.0.444 (item 9a) — QUEUED, not applied here: this call site holds no gXdLock, and applying it
            // directly can race gfxsrc_desc_unmap's locked compaction. gfxsrc_decide_frame drains the queue under
            // the lock at the top of the next judged frame.
            if (gXdDescPort) n48_dl_unfeed_queue(&gXdLedUnfeedQ, here.seq);
            gXdCm.byReason[N48_CM_TOKEN]++;
            // 0.0.410: the keystone WITHDREW this frame, so its reserved member is NOT committed - the
            // commit never reached the ring. The record was only RECORDED at the gate; dropping it here leaves the
            // member uncommitted and the reservation's own expiry/retirement decides what happens next.
            // 0.0.415 (Q4): a frame the keystone withdraws is NEUTERED at source, so its fence candidate is dropped. The
            // committed frame's record and its latch are NOT touched here - an earlier committed frame still in flight
            // keeps its watch, which 0.0.413's promotion-at-the-gate reset would have destroyed.
            if (gXdF828GateOk) {
                gXdF828GateOk = 0u;
                if (xd_cont_line(true))   // 0.0.473 item 2: a refusal line
                HWLOG("fence828: NOT COMMITTED - the keystone withdrew this frame, so its fence candidate is dropped. "
                      "The committed record and its latch are untouched; an earlier committed frame still in flight "
                      "keeps its watch.");
            }
            // build 0.0.497 (B), switch 64 (latched `ks64`) — FILL-SET LIVENESS. The gate RECORDED a reserved fill
            // member for this frame (gFsPend) and the keystone has now withdrawn it: RETIRE that member (by the gate's own
            // recorded CB0) so the window is re-evaluated and a later frame can be judged - its own rungs and the keystone
            // still apply to it. The member is RETIRED, never committed: n48_fs_commit is not called and committed_n does
            // not move. The recorded reason is SOURCE-NEUTER because that is what happened to the frame (it is neutered at
            // the source below). OFF (ks64 0), or no reserved member recorded, this is one test and 0.0.496's branch.
            // gFs is mutated here outside gXdLock exactly as n48_fs_commit already is in the commit branch below.
            // build 0.0.530 (S1): through n48_fs85_retire_withdrawn (85 not in force: n48_fs_retire_withdrawn, verbatim).
            if (ks64 && gFsPend.active && n48_fs85_retire_withdrawn(&gFs, &gFs85, gFsPend.cb0, (uint32_t)N48_DEP_SOURCE_NEUTER)) {
                gKsW.retired++;
                if (xd_cont_line(true))
                HWLOG("kswait64: fill MEMBER %#llx RETIRED AT THE KEYSTONE - token seq %u was handed COMMIT as its "
                      "reserved fill and the keystone withdrew it (%s), so it is NOT committed and never will be "
                      "counted so; the window is re-evaluated (retired %u, committed %u of %u).",
                      (unsigned long long)gFsPend.cb0, here.seq,
                      frGuard == N48_FR_GUARD_OK ? n48_ks_name(kr.verdict) : "the flight-ring guard: the keystone did not run",
                      gFs.retired_n, gFs.committed_n, gFs.members);
            }
            gFsPend.active = 0u;
            gFsPlanePend = 0u;   // 0.0.420 (P1): a withdrawn plane reservation is not a commit; the window stays open
            gFs85.s3_pend = 0u;  // build 0.0.530 (S3): a withdrawn source fill is not committed (its cap stays used)
            // 0.0.446 ( fix (4)) — TWO REFUSERS, TWO LINES. When the flight-ring guard refused, the keystone
            // never ran and `kr` is still its zero value, so the keystone line below would print "keystone verdict 0
            // (OK - the keystone is written)" - a keystone write that never happened ('s named liar). The guard
            // gets its own line (N48_FR_GUARD_REFUSED_FMT) that says the keystone did not run; the keystone line is
            // printed, unchanged, only when the keystone itself ran and refused.
            // build 0.0.473 item 2: both are refusal lines (xd_cont_line with refusal true): in full for a continuous arm's
            // first K commits, then from its refusal budget; always in full for a one-shot.
            if (frGuard != N48_FR_GUARD_OK) {
                if (xd_cont_line(true))
                HWLOG(N48_FR_GUARD_REFUSED_FMT, here.seq, n48_fr_guard_name(frGuard),
                      frGuardState < N48_FR_STATES ? n48_fr_state_name(frGuardState) : "none");
            } else if (xd_cont_line(true)) {
            HWLOG("gfx-commit: COMMIT WITHDRAWN AT THE KEYSTONE - the frame's identity matched, but the root keystone "
                  "was not proven for it: keystone verdict %u (%s), guard %u, write status %u, walk bits %#x of %#x, "
                  "binding unchanged %u. NEUTERING: the CP will not run this stream, because a stream whose GE ring "
                  "bases do not resolve is the one arm3 hung the channel with.",
                  kr.verdict, n48_ks_name(kr.verdict), kr.guard, kr.status, kr.walkBits, kKsWalkNeed, kr.bracketOk);
            }
            gXdCmToken = n48_cm_token {};
            gXdCmGateSeq = 0u;
        }
        if (tokMatch && ksOk) {
            gGs.translated++;
            const uint32_t seq = gXdCmToken.seq, gateSeq = gXdCmGateSeq;
            // C5 part 1 (an internal design note Q1, gfx_flightring.h) — PENDING -> COMMITTED. The keystone has
            // just proved this frame will run; its own ring entry (pushed at the gate stamp, above) now counts as an
            // in-flight commit for the withdrawal decision. A no-op (0) if the entry is not PENDING - unreachable
            // here in this build (this branch runs at most once per seq), kept fail-closed regardless.
            // 0.0.446 ( fix (1)): AND THIS IS WHERE gKsLastFlightSeq ("the newest flight" every
            // kstone-defer line names, and the `flight` the fence828 promotion just below stamps) is set - only when
            // the PENDING -> COMMITTED mark itself succeeded, never at the push. Names only; nothing decides on it.
            (void)n48_fr_commit_mark(&gKsRing, seq, &gKsLastFlightSeq);
            // 0.0.415 (Q4) — THE FENCE'S COMMIT PROMOTION, AND ITS ONLY WATCH RESET. The gate RECORDED the candidate;
            // the keystone has now PROVEN the frame will run, which is the one instant the committed record and its
            // latch may be written - the same instant commits a reserved fill just below. A frame the keystone
            // withdrew never reaches this line (the branch above dropped the candidate), so an earlier committed frame
            // still in flight keeps its watch. The reset is here and NOWHERE else: not at the candidate site (where
            // 0.0.413 wiped an in-flight frame's watch, Q4) and not at the gate (where the keystone can still refuse).
            // 0.0.418 (E2): this is also where the committed record's `flight` is stamped — the CURRENT
            // gKsLastFlightSeq (C5 part 1: the most recent flight's own identity, replacing gKsFlight.seq), so a
            // later flight whose fence is refused can never be answered by this frame's sticky latch.
            if (gXdF828GateOk && gXdF828GateSeq == seq) {
                // 0.0.418 (E2): the committed record carries the flight it was promoted on, so gXdF828's own eop reading can
                // refuse to answer end-of-pipe for a LATER flight whose own fence was refused.
                n48_f828_commit_promote(&gXdF828.frame, &gXdF828Cand, &gXdF828.watch, 1u, gKsLastFlightSeq);
                gXdF828.committed = 1u;
                gXdF828.root = wf.wsRoot;
                gXdF828GateOk = 0u;
                if (xd_cont_line(false))   // 0.0.473 item 2: a routine line of this commit
                HWLOG("fence828: COMMITTED - the un-NOPed RELEASE_MEM is in the client's IB at VA %#llx (token seq %u) "
                      "and the keystone has proved the frame may run. It writes %#x to OUR owned slot %u VA %#llx "
                      "(vram+%#llx) at end of pipe; that slot read %#x before the commit and Apple's own DATA_LO there "
                      "was %#x. The next %u judged frames re-read it by VRAM offset - see the `fence828: POLL` lines.",
                      (unsigned long long)va0, seq, gXdF828.frame.want, gXdF828.frame.slot,
                      (unsigned long long)gXdF828.frame.slot_va, (unsigned long long)gXdF828.frame.vram_off,
                      gXdF828.frame.pre, gXdF828.frame.old_data, kXdF828Polls);
            }
            // 0.0.410 — THE FILL-SET COMMIT, AT THE TRANSLATED POINT AND ONLY HERE. The gate recorded a
            // reserved member's intent; the keystone has now PROVEN the arm, so the member is committed and its token
            // seq recorded. A member whose keystone withdrew never reaches this line (the branch above cleared the
            // intent) and stays uncommitted. OFF, `gFsPend.active` is 0 and this is one test.
            // build 0.0.530 (S1): through n48_fs85_commit (85 not in force: n48_fs_commit, verbatim; in force, member 1
            // matches any twin and records the twin it committed as).
            if (gFsPend.active) { (void)n48_fs85_commit(&gFs, &gFs85, gFsPend.cb0, seq); gFsPend.active = 0u; }
            // 0.0.420 (STEP10-PLAN P1) — THE SECOND WINDOW'S COMMIT, at the same proved instant. A plane frame the
            // keystone withdrew never reaches this line (the branch above cleared the intent), so the window stays open
            // for the next plane frame or its own 60-frame expiry. OFF, `gFsPlanePend` is 0 and this is one test.
            if (gFsPlanePend) { (void)n48_fs_plane_commit(&gFs); gFsPlanePend = 0u; }
            // build 0.0.530 (S3): an admitted source fill commits here, at the same proved instant; the window stays open.
            if (gFs85.s3_pend) (void)n48_fs85_s3_commit(&gFs85, seq);
            gXdCmToken = n48_cm_token {};   // one token, one frame: it can never authorise a second submission
            gXdCmGateSeq = 0u;              // one gate answer, one frame
            // 0.0.359: THE RING EXEMPTION RECORD. Until 0.0.358 the line below said the CP would now run OUR
            // stream; it could not, because the writeTail walk NOPed every IB while gGfxNeuter == 1 (the ninth lying string).
            // The record lives only for the duration of Apple's original on this thread; the walk spares the IB only if
            // n48_gfxn_exempt_why answers SPARED (gfx_neuter.h: arm, token, gate, one use, one IB, thread, position, VA, len).
            bool rec = false;
            uint32_t expectPos = 0u, posKnown = 0u;
            if (gRenderDrainLock && gGfxRingHooked) {
                IOLockLock(gRenderDrainLock);
                const char *rr = reinterpret_cast<const char *>(gGfxRingHooked);
                const uint32_t rsz = *reinterpret_cast<const uint32_t *>(rr + kRingSizeOff);
                const uint64_t rw = *reinterpret_cast<const volatile uint64_t *>(rr + 0x58);
                if (rsz) { expectPos = (uint32_t)((rw + N48_TMPL_IB0_DWORD) % rsz); posKnown = 1u; }
                gCmx = n48_gfxn_exempt_t {};
                gCmx.inflight = 1u; gCmx.seq = seq; gCmx.gate_seq = gateSeq; gCmx.nib = n;
                gCmx.pos_known = posKnown; gCmx.expect_pos = expectPos;
                gCmx.va = va0; gCmx.len = here.n; gCmx.stamp = here.stamp;
                // 0.0.426 (B8): with `mib` the record carries EVERY IB's VA and length, so the walk must find all nib of them
                // (at expect_pos + 4k, each with its own identity) before it spares any - all or none.
                gCmx.mib = here.mib;
                if (here.mib) for (uint32_t k = 0; k < n && k < N48_GFXN_EX_MAX_IBS; k++) { gCmx.va_k[k] = here.ib_va[k]; gCmx.len_k[k] = here.ib_n[k]; }
                gCmx.vmid = wf.vmid;   // 0.0.362: the VMID this frame was judged WindowServer's on (ws_classify), not "2"
                gCmxRoot = wf.wsRoot;  // M4-WS-VMID-VALID: condition (10) compares the base at the walk with THIS root
                gWsvLastCommitVa = va0;
                gCmxThread = current_thread();
                gCmxLastWhy = N48_GFXN_EX_NONE; gCmxSparedAt = 0xFFFFFFFFu;
                gCmxWn = n48_wn75_rec {};   // build 0.0.519 (switch 75): no proof yet for this record
                IOLockUnlock(gRenderDrainLock);
                rec = true;
            }
            if (xd_cont_line(false))   // 0.0.473 item 2: a routine line of this commit
            HWLOG("gfx-commit: TRANSLATED AT THE SOURCE - the IB at VA %#llx (%u dw, stamp %#x, token seq %u, gate seq %u) was "
                  "rewritten in place and read back clean. Apple's original now writes its INDIRECT_BUFFER; whether the CP runs it "
                  "is the ring walk's exemption's answer (record %s, IB 0 expected at ring dword %#x) - see the RING EXEMPTION line.",
                  (unsigned long long)va0, here.n, here.stamp, seq, gateSeq, rec ? "IN FLIGHT" : "NOT SET (no ring lock)",
                  expectPos);
            const uint64_t pfO = pf_t0();   // build 0.0.540 (switch 96, T2); OFF one load
            const uint64_t rvT = orig(self, info);
            pf_note(N48_PF_T_ORIG_XLAT, pfO);
            uint32_t exWhy = N48_GFXN_EX_NONE, exAt = 0xFFFFFFFFu;
            n48_wn75_rec wnRec {};   // build 0.0.519 (switch 75): the walk's proof for this record (12 bytes)
            if (rec) {
                IOLockLock(gRenderDrainLock);
                exWhy = gCmxLastWhy; exAt = gCmxSparedAt;
                wnRec = gCmxWn;
                gCmxWn = n48_wn75_rec {};
                gCmx = n48_gfxn_exempt_t {};
                gCmxThread = nullptr;
                IOLockUnlock(gRenderDrainLock);
            }
            // build 0.0.532 (switch 72 M3, item 5): THE ONE PROMOTE/CLEAR DECISION, keyed on the walk's answer: SPARED with a
            // fence -> LIVE; SPARED fence-less -> cleared (counted); anything else -> cleared. hg_pend_exit below is then a no-op.
            if (hg_pend_m3()) hg_pend_exit3(seq, exWhy);
            // build 0.0.532 item 11 (a): a committed fill member whose flight the walk NOPed is marked (report only).
            if (exWhy != N48_GFXN_EX_SPARED && gFs.on) fs_note_walk_nopped(seq);
            // build 0.0.510 (switch 72) EXIT 3 of 4: Apple's original returned and the record is torn down. The walk cleared
            // the flag when it answered (SPARED or refused); an un-walked frame (EX_NONE: the next walk NOPs it) is cleared here.
            hg_pend_exit();
            // 0.0.426 (B8): the line names HOW MANY of the frame's IBs were spared - "spared k of nib" - because a multi-IB
            // frame is spared whole or not at all. OFF n is 1, so this reads exactly as before.
            const uint32_t sparedN = (exWhy == N48_GFXN_EX_SPARED) ? n : 0u;
            // build 0.0.516 (switch 73): THE FINAL OUTCOME - COMMITTED only when the walk SPARED the IB, else WITHDRAWN.
            if (gP73On) p73_final(seq, exWhy == N48_GFXN_EX_SPARED ? 1u : 0u);
            // build 0.0.525 (switch 80, C4): the walk did not spare it (NOPed: switch 75's retire-at-once and 77's forgiveness
            // are this same NOP) - its writes never ran.
            if (c80_mode() && exWhy != N48_GFXN_EX_SPARED) c80_writer_lost(seq);
            // C5 part 1 (item 1, an internal design note Q1) — COMMITTED -> NOT_RUN. The ring-walk exemption
            // did NOT spare this IB, so it was NOPed and never reached the CP: this commit's own flight is still
            // deferred to its own bound (gfx_flightring.h's n48_fr_poll_entry never retires a NOT_RUN entry - nothing
            // will ever write its fence slot), but it is no longer reported as a running commit.
            // C5 part 1 (hygiene, Q4) — AND THE LEDGER UN-FEED: this frame's IB never ran, so any ledger entries it
            // fed (gfxsrc_decide_frame feeds from the gate's answer alone, before this exemption is even known) are
            // taken back, by its own token seq.
            // build 0.0.519 (; gfx_walknop75.h): SWITCH 75. OFF the plan is exactly the two calls above (NOT_RUN,
            // un-feed). ON, a frame the walk refused and PROVED NOPed in full before the doorbell (spared 0 of N, never spared, the
            // walk's own proof for THIS seq) is retired AT ONCE as NOPED: it leaves "live", so no unmap defers behind it, it never
            // expires NOT_RUN and no withdrawal happens while it shows live. The un-feed is asked exactly as today either way.
            const n48_wn75_plan_t wnPlan = n48_wn75_plan(gWn75On ? 1u : 0u, seq, exWhy, sparedN, n, exAt, &wnRec);
            if (sparedN == 0u) {
                uint32_t wnDone = 0u;
                if (wnPlan.action == N48_WN75_RETIRE) {
                    wnDone = n48_fr_retire_nopped(&gKsRing, seq);
                    __atomic_thread_fence(__ATOMIC_RELEASE);   // the ring's writer discipline: publish the new `state`
                    if (wnDone) gWn75.retired++; else gWn75.notRetiredInRing++;
                } else if (gWn75On) {
                    gWn75.kept++;
                }
                if (!wnDone) (void)n48_fr_mark_not_run(&gKsRing, seq);   // today's NOT_RUN (a no-op on a NOPED entry)
                // build 0.0.522 (switch 76, fix pass M1): NO spill free here. `!wnDone` covers 75 OFF (no proof), a FAILED 75
                // proof (the CP may have fetched) and a SPARED frame whose record a later walk overwrote: a RUNNING frame's slice
                // could be freed. Only a PROVEN NOP frees (NOPED, from the ring's state in n48_sp_sync); every other NOT_RUN waits
                // for its flight's own end (EXPIRED -> quarantine until disarm).
                // 0.0.444 (item 9a) — queued; see the keystone-withdrawn site's comment above.
                if (wnPlan.unfeed) { if (gXdDescPort) n48_dl_unfeed_queue(&gXdLedUnfeedQ, seq); }
                // build 0.0.523 (switch 77): a flight switch 75 PROVED NOPed and retired is QUEUED for the next judged
                // frame's drain. NO GRANT HERE: gRn.forgiven is written only by the drain (under gXdLock), after the un-feed.
                if (wnDone && gRnOn) { n48_rn_queue(&gRnQ, &gRn, seq, n); gRn.retiredIbs += n; }
                if (wnDone && xd_cont_line(true))
                    HWLOG(N48_WN75_LINE_FMT, seq, n, n48_wn75_why_name(wnPlan.why), n48_gfxn_ex_name(exWhy));
            }
            if (xd_cont_line(exWhy != N48_GFXN_EX_SPARED))   // 0.0.473 item 2: routine if SPARED, else a refusal line
            HWLOG("gfx-commit: RING EXEMPTION for token seq %u: %s - spared %u of %u IB(s) - %s (ring dword %#x)",
                  seq, n48_gfxn_ex_name(exWhy), sparedN, n,
                  exWhy == N48_GFXN_EX_SPARED ? "the committed frame was NOT NOPed: the CP runs OUR rewritten stream"
                  : exWhy == N48_GFXN_EX_NONE ? "no writeTail walked this frame during the call; the next walk NOPs its IB, so "
                                                "COMMIT did NOT draw"
                  : "the walk refused the exemption and NOPed the IB as 0.0.358 did, so COMMIT did NOT draw (X9 counts it)",
                  exAt);
            // 0.0.371: the committed frame has been submitted and the exemption record is torn down, so the
            // arm level may go back to DECIDE. This is the ONE-SHOT's normal end; everything the level was still needed
            // for is behind us.
            xd_shot_finish("the committed frame's submission returned");
            return rvT;
        }
        if (!tokMatch) {   // 0.0.373: the keystone refusal above has already logged and cleared its own withdrawal
            gXdCm.byReason[N48_CM_TOKEN]++;
            gFsPend.active = 0u;   // 0.0.410: an identity mismatch is not a commit; the member stays uncommitted
            gFsPlanePend = 0u;     // 0.0.420 (P1): the same for a plane reservation whose identity did not match
            gFs85.s3_pend = 0u;    // build 0.0.530 (S3): the same for an admitted source fill
            gXdF828GateOk = 0u;    // 0.0.415 (Q4): an identity mismatch is not a commit; the candidate is dropped, untouched latch
            // 0.0.444 (an internal review note (B) item 4) — PENDING -> NOT_RUN, NOT FREE. A token mismatch never reaches
            // `commit_keystone_arm` (tokMatch gates it above), so this frame's own ring entry is still PENDING from
            // the gate stamp, pushed at the SAME instant KEYSTONE-A-PRIME's ordering depends on. 0.0.443 freed it
            // here - but n48_fr_free_by_seq frees BY THE SHARED `gXdCmToken.seq`, so under concurrent hook calls
            // (the review's Q2, SUSPECTED) this could free a DIFFERENT frame's still-PENDING entry, letting
            // hook_unmapVA withdraw while that other frame might still be in flight - earlier than 0.0.442 ever
            // allowed. NOT_RUN keeps the entry LIVE, deferred to its own bound exactly as 0.0.442's single-flight
            // timing did for an exemption refusal, and is idempotent/fail-closed on anything else exactly as the
            // free it replaces was (a no-op unless the entry is still PENDING, gfx_flightring.h's own shape).
            (void)n48_fr_mark_not_run(&gKsRing, gXdCmToken.seq);
            // C5 part 1 (hygiene, Q4) — THE LEDGER UN-FEED for the third of the brief's three cases: keystone-withdrawn,
            // token-mismatched (this one) and NOPed (never run).
            // 0.0.444 (item 9a) — queued; see the keystone-withdrawn site's comment above.
            if (gXdDescPort) n48_dl_unfeed_queue(&gXdLedUnfeedQ, gXdCmToken.seq);
            if (xd_cont_line(true))   // 0.0.473 item 2: a refusal line
            HWLOG("gfx-commit: TRANSLATE WITHDRAWN AT THE HOOK - the verified rewrite names VA %#llx stamp %#x len %u, this "
                  "submission is VA %#llx stamp %#x len %u. NEUTERING.", (unsigned long long)gXdCmToken.va, gXdCmToken.stamp,
                  gXdCmToken.n, (unsigned long long)va0, here.stamp, here.n);
            gXdCmToken = n48_cm_token {};
        }
    }
    // build 0.0.510 (switch 72) EXIT 4 of 4: the frame is neutered at the source - a keystone withdrawal, a token mismatch,
    // or a verdict that was not TRANSLATE. Its IB never reaches the ring, so no copy has anything to wait for.
    hg_pend_exit();
    uint32_t saved[N48_SCB_MAX_IBS] = { 0 };
    n48_gfxsrc_zero(reinterpret_cast<uint8_t *>(info), n, saved);
    if (gGs.logged < 24u) {
        gGs.logged++;
        char nm[20] = { 0 };
        proc_selfname(nm, (int)sizeof(nm));
        const uint8_t *ib = reinterpret_cast<const uint8_t *>(info);
        const uint64_t va0 = (uint64_t)n48_rd32(ib, N48_SCB_ENTRY0 + N48_SCB_ENTRY_VA) |
                             ((uint64_t)n48_rd32(ib, N48_SCB_ENTRY0 + N48_SCB_ENTRY_VA + 4u) << 32);
        HWLOG("gfx-src: submission #%llu NEUTERED AT THE SOURCE on the thread of pid %d (%s): stamp %#x, %u IB(s) (first VA %#llx "
              "len %u%s%s%s) - Apple will write the frame with padding where the INDIRECT_BUFFER packets go; CP_RB0_RPTR %#x WPTR %#x",
              (unsigned long long)(gGs.neuteredSubs + 1u), proc_selfpid(), nm, n48_rd32(ib, N48_SCB_STAMP), n,
              (unsigned long long)va0, saved[0] & 0xFFFFFu, n > 1u ? ", more" : "", "", "",
              navi48_reg_read32(kRegCpRb0Rptr), navi48_reg_read32(kRegCpRb0Wptr));
    }
    const uint64_t pfO = pf_t0();   // build 0.0.540 (switch 96, T2); OFF one load
    const uint64_t rv = orig(self, info);
    pf_note(N48_PF_T_ORIG_NEUTER, pfO);
    n48_gfxsrc_restore(reinterpret_cast<uint8_t *>(info), n, saved);
    gGs.neuteredSubs++;
    gGs.neuteredIbs += n;
    // 0.0.372: X9-F's census. A drop of the COMMITTING context lands here, and gFgLive.own is what makes
    // gfx_forgive.h's clause 4 refuse it - a forgiveness may never cover the compositor's own dropped frames.
    if (gWsLock) {
        IOLockLock(gWsLock);
        fg_note_drop_locked(wf, 1u, gGs.neuteredSubs + gGs.neuteredOtherSubs);
        IOLockUnlock(gWsLock);
    } else {
        gFgLive.total++; gFgLive.unattributed++; gFgLive.incomplete++;
    }
    // 0.0.371: the other end of the one-shot. A spend whose frame then lost its identity at the hook
    // (TRANSLATE WITHDRAWN) falls through to here, and the arm must not be left standing because a token did not match.
    xd_shot_finish("the spent frame was neutered at the hook instead");
    return rv;
}

// Find the PM4 graphics channel whose ring is the render drain's GFX ring and hook its slot 95 through a per-object vtable copy.
// build 0.0.531 item 4 ( item 4; log-only): the installed entry - Apple's GFX-channel commitIndirectCommandBuffer
// reaches this, which times hook_gfxCommitIB (entry to return) for the GFX channel's submissions and changes nothing else.
// build 0.0.540 (switch 96, T1): ON, the call's idle gap, caller class and wall time share this wrapper's t0 (OFF: one load).
static uint64_t hook_gfxCommitIB_timed(void *self, void *info) {
    const Hm100Scope hmScope;   // build 0.0.543 item A (switch 100): FIRST; the call's host-page map cache, closed on every return
    const uint64_t t0 = wt_ticks();
    const uint32_t pfTok = pf_on() ? pf_hook_enter(t0) : 0u;
    const uint64_t rv = hook_gfxCommitIB(self, info);
    if (self == gPm4GfxChan) wt_note_since(&gWtCommitIB, t0);
    if (pfTok) pf_hook_exit(t0, pfTok);
    return rv;
}
static uint32_t gfxsrc_install() {
    if (gGs.installState == 1u) return 1u;
    gGs.installState = 2u;
    // 0.0.362: WindowServer's identity lock, before the hook can run. Without it ws_classify judges NOTHING (every
    // frame of the proven shape is dropped as not WindowServer's), so a failed allocation fails closed, not open.
    if (!gWsLock) gWsLock = IOLockAlloc();
    if (!gWsLock) HWLOG("gfx-src: WindowServer identity lock NOT allocated - every GFX frame will be dropped, none judged");
    const uintptr_t slide = reinterpret_cast<uintptr_t>(gOrigRingWriteTail) - kStaticRingWriteTail;
    if (!gOrigRingWriteTail || (slide & 0xFFFu) || !gHardware || !gGfxRingHooked) {
        HWLOG("gfx-src: install REFUSED - slide %#lx from writeTail %p, hardware %p, GFX ring %p", (unsigned long)slide,
              gOrigRingWriteTail, gHardware, gGfxRingHooked);
        return 2u;
    }
    void **channels = reinterpret_cast<void **>(reinterpret_cast<char *>(gHardware) + kHardwareChannelsOff);
    for (unsigned id = 0; id < kMaxChannels; id++) {
        void *chan = channels[id];
        if (reinterpret_cast<uintptr_t>(chan) < kKernelHalfBase) continue;
        void **vt = *reinterpret_cast<void ***>(chan);
        if (reinterpret_cast<uintptr_t>(vt) < kKernelHalfBase) continue;
        const uintptr_t d1 = reinterpret_cast<uintptr_t>(vt[0]), cm = reinterpret_cast<uintptr_t>(vt[kPm4GfxCommitSlot]);
        if (d1 - slide != kStaticPm4GfxChanD1 || cm - slide != kStaticPm4GfxCommitIB) continue;
        void *ring = *reinterpret_cast<void **>(reinterpret_cast<char *>(chan) + kChannelRingOff);
        HWLOG("gfx-src: channel slot %u %p is an AMDGFX10PM4GraphicsChannel (D1 %#lx, slot 95 %#lx minus slide %#lx); its ring %p %s "
              "the render drain's GFX ring %p", id, chan, (unsigned long)(d1 - slide), (unsigned long)(cm - slide),
              (unsigned long)slide, ring, ring == gGfxRingHooked ? "IS" : "is NOT", gGfxRingHooked);
        if (ring != gGfxRingHooked) continue;
        const size_t bytes = (kPm4GfxChanSlots + kVtHeaderWords) * sizeof(void *);
        void **copy = static_cast<void **>(IOMalloc(bytes));
        if (!copy) { HWLOG("gfx-src: IOMalloc of the vtable copy failed - REFUSING"); return 2u; }
        memcpy(copy, vt - kVtHeaderWords, bytes);
        gOrigCommitIB = vt[kPm4GfxCommitSlot];
        copy[kVtHeaderWords + kPm4GfxCommitSlot] = reinterpret_cast<void *>(&hook_gfxCommitIB_timed);   // 0.0.531: the timed entry
        gPm4GfxVtCopy = copy;
        gPm4GfxChan = chan;
        __asm__ __volatile__("sfence" ::: "memory");
        *reinterpret_cast<void ***>(chan) = copy + kVtHeaderWords;
        const bool back = *reinterpret_cast<void ***>(chan) == copy + kVtHeaderWords;
        gGs.installState = back ? 1u : 2u;
        HWLOG("gfx-src: INSTALLED on channel %p - commitIndirectCommandBuffer (slot 95) now ours through a %u-slot copy, read-back %s",
              chan, kPm4GfxChanSlots, back ? "ok" : "MISMATCH");
        return gGs.installState;
    }
    HWLOG("gfx-src: no AMDGFX10PM4GraphicsChannel on the GFX ring among the %u hardware channel slots - NOT installed; the writeTail "
          "neuter stays the only one", kMaxChannels);
    return 2u;
}

// build 0.0.484 (an internal design note Q2 K7 and the substitution cap) — THE IDENTITY-CAP BOOT GUARD. Once per boot,
// from gfx_protect_arm (the boot chain's [10], or the first `accel gfxneuter 1`), before any frame is judged. Read-only:
// it asks xlat12's identity table and opens its own read-only view of the embedded shader cache; nothing is written,
// allocated beyond this file's statics, or armed. Three facts a run log must carry, each of which was silent before:
//   (1) xlat12_shader_id_over_cap(N48_PGMID_CAP): identity rows the head-first read can never reach. MUST be 0 - a row
//       over it is unmatchable under every switch-38 mode. It "exists so the caller names what it cannot reach" and had
//       no kext caller outside the render suite (GLASS.md K7).
//   (2) xlat12_shader_id_over_cap(kXdIdDwords): rows beyond mode OFF/SHADOW's window (K5 left at 512) - with r18 these
//       are the two glass programs, identifiable only under switch 38 mode T/T+M. Named, up to 8.
//   (3) the substitution cap: how many substitutable entries the blob holds against kXdSubstMax, and how many the pool
//       would DROP (never render, so never recognise as ours) - n48_xd_subst_build's census (pool NULL: nothing
//       rendered, no 672 KiB allocation at boot). The pool's real build repeats the exact count on its open line.
// NOINLINE and its census counts file-scope: inlined, its locals grew gfx_protect_arm's frame by 0x50 (stack.sh, over the
// +0x40 rule); out of line its frame exists only for the one call per boot.
static bool     gXdIdcapReported { false };
static sc_cache gXdScBoot {};
static n48_xd_subst_counts gXdSubstCensus {};
static __attribute__((noinline)) void gfxsrc_idcap_boot_report() {
    if (gXdIdcapReported) return;
    gXdIdcapReported = true;
    const char *onm = nullptr; uint32_t ondw = 0;
    const uint32_t overPgmId = xlat12_shader_id_over_cap(N48_PGMID_CAP, 0, &onm, &ondw);
    HWLOG("idcap: %u identity row(s), longest %u dwords; %u over the %u-dword head-first cap N48_PGMID_CAP%s%s%s",
          xlat12_shader_id_count(), xlat12_shader_id_max_ndw(), overPgmId, N48_PGMID_CAP,
          overPgmId ? " - MUST BE 0, the first unreachable under every mode is '" : " (0, as it must be)",
          overPgmId ? (onm ? onm : "?") : "", overPgmId ? "'" : "");
    // build 0.0.504: the read-set table's size and pointer cap, so a run log names the build's D4'
    // rows (5 = ws_J_VfxXghb's five pointers walk in full). Read-only, like every line here.
    HWLOG("idcap: rsptrmax %u pointers per read-set row, %u read-set row(s)", xlat12_readset_ptr_max(), xlat12_readset_count());
    const uint32_t overId = xlat12_shader_id_over_cap(kXdIdDwords, 0, nullptr, nullptr);
    HWLOG("idcap: %u identity row(s) exceed mode OFF/SHADOW's %u-dword window kXdIdDwords - each is identified ONLY under "
          "switch 38 mode T/T+M (`gfxneuter 38 | 1 << 8` or `| 2 << 8`)", overId, kXdIdDwords);
    for (uint32_t i = 0; i < overId && i < 8u; i++) {
        const char *nm = nullptr; uint32_t ndw = 0;
        (void)xlat12_shader_id_over_cap(kXdIdDwords, i, &nm, &ndw);
        HWLOG("idcap:   beyond kXdIdDwords: '%s' at %u dwords", nm ? nm : "?", ndw);
    }
    const int st = sc_open(&gXdScBoot, fw_shadercache, fw_shadercache_size);
    if (st != SC_OK) {
        HWLOG("idcap: substitution census NOT taken - sc_open of the embedded %lu-byte shader cache refused (%d %s)",
              (unsigned long)fw_shadercache_size, st, sc_status_name(st));
        return;
    }
    const uint32_t wouldRender = n48_xd_subst_build(&gXdScBoot, nullptr, nullptr, kXdSubstMax, &gXdSubstCensus);
    HWLOG("idcap: shader cache %u entries, %u substitutable against the %u-entry recognition cap: %u fit, %u DROPPED past "
          "the cap%s", sc_entry_count(&gXdScBoot), gXdSubstCensus.substitutable, kXdSubstMax, wouldRender,
          gXdSubstCensus.dropped, gXdSubstCensus.dropped ? " - those programs can never be recognised as ours (raise kXdSubstMax)" : "");
}

// THE GFX PROTECTIONS' ARM (ctx_latch.h n48_gfxprot_plan), one function for the boot chain's [10] and for `accel gfxneuter 1`.
// The plan is computed from the protections' own state, so a second call - the recipe's `gfxneuter-1` step after the chain has
// armed at [10] - finds an EMPTY plan and changes nothing (tests/ctx_latch_test.cpp C8). Same order as the verb always used:
// the ring neuter first, then the source hook. Returns the plan (N48_GP_REFUSE when the render drain does not hold the ring).
static uint32_t gfx_protect_arm(const char *who) {
    gfxsrc_idcap_boot_report();   // build 0.0.484 (GLASS.md K7): once per boot, read-only, before anything is armed
    const uint32_t p = n48_gfxprot_plan(gRenderDrainState, gGfxNeuter, gGs.installState);
    if (!(p & N48_GP_REFUSE)) {
        if (p & N48_GP_SET_NEUTER) gGfxNeuter = 1;
        if (p & N48_GP_INSTALL_SRC) (void)gfxsrc_install();
        __asm__ __volatile__("mfence" ::: "memory");
    }
    const uint64_t t = latch_now_us();
    HWLOG("gfx-protect: [up %llu.%06llu s] %s: plan %#x -> %s; ring neuter %s, source hook install state %u (1 installed)",
          t / 1000000ull, t % 1000000ull, who, p,
          (p & N48_GP_REFUSE) ? "REFUSED (the render drain does not hold Apple's GFX ring this boot)"
          : p == 0 ? "NOTHING TO DO - both were already armed; this call is a no-op"
          : (p & N48_GP_SET_NEUTER) && (p & N48_GP_INSTALL_SRC) ? "armed the ring neuter and installed the source hook"
          : (p & N48_GP_SET_NEUTER) ? "armed the ring neuter (the source hook was already installed)"
                                    : "retried the source hook install (the ring neuter was already armed)",
          gGfxNeuter == 1u ? "ARMED" : "off", gGs.installState);
    return p;
}

// The four protections, each read from ITS OWN state - never from a chain step counter - and, for the two that live in a
// vtable copy, checked on the object itself: the object must still carry our copy right now (a read, nothing written).
static uint32_t latch_live_mask() {
    uint32_t m = 0;
    if (gDrainState == kDrainLive && gDrainMapped) m |= N48_LP_SDMA_DRAIN;
    if ((gRenderDrainState == 1u || gRenderDrainState == 2u) && gGfxRingVtRender &&
        reinterpret_cast<uintptr_t>(gGfxRingHooked) >= kKernelHalfBase &&
        *reinterpret_cast<void ***>(gGfxRingHooked) == gGfxRingVtRender + kVtHeaderWords)
        m |= N48_LP_RENDER;
    if (gGs.installState == 1u && gPm4GfxVtCopy && reinterpret_cast<uintptr_t>(gPm4GfxChan) >= kKernelHalfBase &&
        *reinterpret_cast<void ***>(gPm4GfxChan) == gPm4GfxVtCopy + kVtHeaderWords)
        m |= N48_LP_SRC_HOOK;
    if (gGfxNeuter == 1u) m |= N48_LP_NEUTER;
    return m;
}

// [11] THE LATCH'S ONLY OPENING: at the chain's end, on one sample of all four. Anything less FAILS it for the boot, and
// every waiter is woken to be refused rather than left to its deadline.
static void latch_chain_end() {
    if (!gLatch.enforced) return;
    const uint32_t live = latch_live_mask();
    uint32_t st = gLatch.state;
    if (gLatchLock) {
        IOLockLock(gLatchLock);
        st = n48_latch_chain_end(&gLatch, live);
        if (st == N48_LATCH_OPEN) gLatchStats.openAtUs = latch_now_us();
        IOLockWakeup(gLatchLock, &gLatch, false);
        IOLockUnlock(gLatchLock);
    }
    CHAINLOG("[11] context latch -> %s: live %#x = SDMA drain %s, render drain %s, source hook %s, ring neuter %s. %s", 
             n48_latch_state_name(st), live, (live & N48_LP_SDMA_DRAIN) ? "LIVE" : "NOT live",
             (live & N48_LP_RENDER) ? "ARMED" : "NOT armed", (live & N48_LP_SRC_HOOK) ? "INSTALLED" : "NOT installed",
             (live & N48_LP_NEUTER) ? "ARMED" : "off",
             st == N48_LATCH_OPEN ? "Every waiting client is woken and calls Apple's createVMContext now."
             : st == N48_LATCH_FAILED ? "FAILED FOR THIS BOOT: every waiting and later client is PARKED (never NULL, never admitted) until the boot ends."
                                      : "(unchanged)");
    if (st == N48_LATCH_FAILED)
        CHAINLOG("[11] context latch failure: %s", n48_latch_fail_name(gLatch.fail_why));
}

static void latch_fail(uint32_t why) {
    if (!gLatch.enforced) return;
    uint32_t st = gLatch.state;
    if (gLatchLock) {
        IOLockLock(gLatchLock);
        n48_latch_fail(&gLatch, why);
        st = gLatch.state;
        IOLockWakeup(gLatchLock, &gLatch, false);
        IOLockUnlock(gLatchLock);
    }
    CHAINLOG("context latch -> %s (%s): every waiting and later client is PARKED (never NULL, never admitted) for the rest of this boot",
             n48_latch_state_name(st), n48_latch_fail_name(gLatch.fail_why));
}

// The publish instrument: what the CP had been told, and what the ring's two write-back pages held, when the writeTail hook
// began and when Apple's writeTail returned. `publishedEarly` counts entries where CP_RB0_WPTR already lay beyond what the
// hook had walked.
static struct { uint64_t entries, publishedEarly, loggedEarly, loggedCalls; } gPub {};

// 0.0.358 — X9 v2's GATHER. Raw counters by index and raw install states; NO mapping (that is n48_dep_fill's). The
// ring counters (and the stall detector, sampled here with a fresh read of the CP's pointers) are read under gRenderDrainLock,
// the drain's under gDrainLock, each with IOLockTryLock: on Apple's submit path this never waits, and a lock it cannot take
// leaves `snap_ok` 0, which refuses (N48_DEP_ID_SNAPSHOT) - never a torn read taken as a clean one. The verb may wait briefly.
static void gfxsrc_dep_gather(n48_dep_src &s, uint32_t inflight, bool mayWait) {
    s = n48_dep_src {};
    uint64_t *v = s.v;
    s.src_install = gGs.installState;
    s.ring_state = gRenderDrainState;
    s.ring_hooked = gGfxRingHooked ? 1u : 0u;
    s.sdma_state = gDrainState;
    s.inflight = inflight;
    v[N48_DEPC_SRC_CALLS] = gGs.calls;
    v[N48_DEPC_SRC_NEUTERED] = gGs.neuteredSubs;
    v[N48_DEPC_SRC_NEUTERED_OTHER] = gGs.neuteredOtherSubs;
    v[N48_DEPC_SRC_TRANSLATED] = gGs.translated;
    v[N48_DEPC_SRC_PASS_DISARMED] = gGs.passDisarmed;
    v[N48_DEPC_SRC_REFUSED1] = gGs.refused[1]; v[N48_DEPC_SRC_REFUSED2] = gGs.refused[2];
    v[N48_DEPC_SRC_REFUSED3] = gGs.refused[3]; v[N48_DEPC_SRC_REFUSED4] = gGs.refused[4];
    v[N48_DEPC_SRC_REFUSED5] = gGs.refused[5];
    v[N48_DEPC_WT_UNRESOLVED] = gXdDep.unresolved; v[N48_DEPC_WT_OVER] = gXdDep.over; v[N48_DEPC_WT_TRUNC] = gXdDepTrunc;
    // 0.0.390 — THE RULE'S REQUEST. Exactly the arrangement X9-F has: the gather assembles it, the fill
    // copies it, and the RULE that produced it is gfx_dep.h's n48_cp_eval, already run for this frame. Nothing here can
    // invent a provenance, and with `cp_enabled` 0 - the boot value and the default - every field below is inert.
    // The ARM-SCOPED witness's three counts are handed over as SCALARS, never through v[]: they are re-based at each
    // arm and a re-based counter in v[] would latch N48_DEP_NONMONOTONE for the rest of the boot.
    s.cp_enabled = gXpOn ? 1u : 0u;
    s.cp_enumerated = gXp.lastEnum;
    s.cp_clause = gXp.lastClause;
    s.cp_unproven = gXp.lastUnproven;
    s.cp_unknown_ws = gXp.lastUnknown;
    s.cp_stale = gXp.lastStale;
    // 0.0.395 (R5-REDESIGN.md v2 "Switch and identity"): the new switch's answer. It needs BOTH switches: 28 to feed the
    // rule at all, 30 to let the check read it. With 30 OFF (or 28 OFF) `r5_mode` is 0 and `r5_blind` is 0, so the
    // identity check below cannot fire and n48_dep_check is 0.0.394's.
    s.r5_mode = (gR5On && gXpOn) ? 1u : 0u;
    // build 0.0.547 (switch 104): n48_r5w_blind is n48_r5_unknown(&gR5Ring) OFF and SHADOW; ON the count only within K frames.
    s.r5_blind = (gR5On && gXpOn) ? n48_r5w_blind(&gR5Ring, __atomic_load_n(&gR5wMode, __ATOMIC_RELAXED), gR5wK, gXdC.judged + 1u) : 0ull;
    s.cp_scoped = (gXpOn && gXdDepArm.arm_seq != 0u && gXdDepArm.arm_seq == gXpScopeSeq) ? 1u : 0u;
    s.cp_wt_unresolved = gXdDepArm.unresolved;
    s.cp_wt_over = gXdDepArm.over;
    s.cp_wt_trunc = gXdDepArmTrunc;
    // build 0.0.541 item 6 (switch 99): the switch's mode and THIS frame's evaluator's row-freedom. OFF: 0 and whatever; the
    // world's wo_mode is then OFF and n48_dep_check is 0.0.540's.
    s.wo_mode = n48_wo_world_mode(__atomic_load_n(&gWo99Mode, __ATOMIC_RELAXED));
    s.cp_rows_free = gXp.lastRowsFree;
    // D4' (D4-PRIME.md item 6) — the accounting-identity guard's own two fields, exactly the r5_mode pattern above:
    // `d4_enumerated` is gXpD4.lastEnum, THIS frame's D4' answer (0 unless gfxsrc_cprov_eval's D4' branch actually
    // ran); it may be 1 only while `d4_enabled` (the switch) is also 1.
    s.d4_enabled = gD4On ? 1u : 0u;
    s.d4_enumerated = gXpD4.st.lastEnum;
    // build 0.0.523 (switch 77, gfx_rnforgive.h): the forgiveness's switch, its boot-monotone amount (written only by the
    // drain) and the verdict over it. SCALARS, never v[]. OFF and never ON this boot: all three are 0 - 0.0.522's world.
    s.rn_enabled = gRnOn ? 1u : 0u;
    s.rn_forgive = gRn.forgiven;
    s.rn_clause = n48_rn_verdict(gRn.forgiven, gRn.grantedIbs, gRn.retiredIbs);
    // 0.0.367 — C13, THE ENGINE-QUEUE CENSUS. `q_hook_live` is positive on two things at once: our TTL is bound
    // to the running bring-up instance, and slot 36 has actually been entered this boot. The second is what makes it an
    // observation rather than an assumption - if Apple's queue starts did not come through us, `starts` is 0 and X9 refuses.
    // Slots 41 (sendRequestToMES) and 20 (submitFrame) both answer UNSUPPORTED, so each call is a route to an engine that we
    // turned away and cannot see the content of; neither has ever been called in a logged boot.
    {
        const Navi48Ttl::QueueCensus qc = gNavi48Ttl.queueCensus();
        s.q_hook_live = (gNavi48Ttl.bound() && qc.starts > 0u) ? 1u : 0u;
        s.q_tally_ok = qc.tallyOk;
        v[N48_DEPC_Q_STARTS] = qc.starts;
        v[N48_DEPC_Q_KNOWN_TYPE] = qc.known;
        v[N48_DEPC_Q_UNKNOWN_TYPE] = qc.unknown;
        v[N48_DEPC_Q_MES_REQUESTS] = gNavi48Ttl.callCount(41);
        v[N48_DEPC_Q_TTL_SUBMITS] = gNavi48Ttl.callCount(20);
        v[N48_DEPC_Q_KIQ_COMPUTE] = gGfxComputeMaps;
        v[N48_DEPC_Q_KIQ_UNKNOWN] = gGfxKiqUnknown;
    }
    // 0.0.367 — C16, THE GPU VM FAULT. One read of GCVM_L2_PROTECTION_FAULT_STATUS_LO32 through the ONE reader this kext
    // has (vm_fault_read, shared with the M4-WS-VMID-VALID instrument line); nothing is written and nothing is cleared.
    // The latch is monotone, so a `faultclear` after a fault cannot walk the refusal back.
    {
        uint32_t fLo = 0u;
        s.fault_read_ok = vm_fault_read(&fLo, nullptr, nullptr, nullptr);
        v[N48_DEPC_VM_FAULTS] = gVmFaultLatched;
    }
    bool ringOk = false, drainOk = false;
    for (unsigned t = 0; t < (mayWait ? 50u : 1u) && !ringOk; t++) {
        if (gRenderDrainLock && IOLockTryLock(gRenderDrainLock)) {
            const uint32_t cpw = navi48_reg_read32(kRegCpRb0Wptr), cpr = navi48_reg_read32(kRegCpRb0Rptr);
            if (gStall.armed) n48_stall_note(&gStall, cpr, cpw, drain_now_us(), kStallUs);
            s.stall_armed = gStall.armed;
            s.stall_read_ok = (cpr != 0xFFFFFFFFu && cpw != 0xFFFFFFFFu) ? 1u : 0u;
            s.pre_walked = gRd.preWalked; s.pre_wrapped = gRd.preWrapped; s.pre_stopped = gRd.preStopped; s.pre_ibs = gRd.preIbs;
            // 0.0.368: RULE E1's verdict, as render_drain_arm latched it. It is read from gRd, never
            // recomputed here: E1 judges ARM-TIME state, and arm time is the only moment that state can be read.
            s.pre_e1 = gRd.preE1; s.pre_e1_clause = gRd.preE1Clause;
            v[N48_DEPC_RING_IBS_FOUND] = gRd.ibsFound; v[N48_DEPC_RING_IBS_ARMED] = gRd.ibsArmed;
            v[N48_DEPC_RING_IBS_NATIVE] = gRd.ibsNative; v[N48_DEPC_RING_FRAMES_NEUTERED] = gRd.framesNeutered;
            v[N48_DEPC_RING_WALK_STOPS] = gRd.walkStops; v[N48_DEPC_RING_UNUSABLE] = gRd.unusable;
            v[N48_DEPC_RING_BACKWARDS] = gRd.backwards; v[N48_DEPC_RING_PUBLISHED_EARLY] = gPub.publishedEarly;
            v[N48_DEPC_GN_FRAMES] = gGn.frames; v[N48_DEPC_GN_IBS] = gGn.ibs; v[N48_DEPC_GN_MISMATCH] = gGn.mismatches;
            v[N48_DEPC_GN_NOT_IB] = gGn.notIb; v[N48_DEPC_GN_OVER] = gGn.overCap; v[N48_DEPC_GN_WALK_STOP] = gGn.walkStopFrames;
            v[N48_DEPC_GN_RACED] = gGn.raced;
            v[N48_DEPC_GN_EXEMPT] = gGn.exempted;   // 0.0.359
            v[N48_DEPC_STALL_SAMPLES] = gStall.samples; v[N48_DEPC_STALLS] = gStall.stalls;
            v[N48_DEPC_STALL_UNREADABLE] = gStall.unreadable;
            IOLockUnlock(gRenderDrainLock);
            ringOk = true;
        } else if (mayWait) IOSleep(1);
    }
    for (unsigned t = 0; t < (mayWait ? 50u : 1u) && !drainOk; t++) {
        if (gDrainLock && IOLockTryLock(gDrainLock)) {
            v[N48_DEPC_DX_IBS] = gDx.ibs; v[N48_DEPC_DX_CHANGED] = gDx.ibsChanged; v[N48_DEPC_DX_UNCHANGED] = gDx.ibsUnchanged;
            v[N48_DEPC_DX_REFUSED] = gDx.ibsRefused; v[N48_DEPC_DX_UNREADABLE] = gDx.ibsUnreadable;
            v[N48_DEPC_DX_OVERCAP] = gDx.ibsOverCap; v[N48_DEPC_DX_WRITE_FAIL] = gDx.writeFails;
            v[N48_DEPC_DX_VERIFY_BAD] = gDx.verifyBad; v[N48_DEPC_DX_BEYOND_CAP] = gDx.ringIbsBeyondCap;
            v[N48_DEPC_DX_OVERRUNS] = gDx.overruns; v[N48_DEPC_DX_POLLS_NEUTERED] = gDx.pollsNeutered;
            v[N48_DEPC_DX_POLLS_KEPT] = gDx.pollsKept; v[N48_DEPC_DX_BACKWARDS] = gDx.backwards;
            IOLockUnlock(gDrainLock);
            drainOk = true;
        } else if (mayWait) IOSleep(1);
    }
    s.snap_ok = (ringOk && drainOk) ? 1u : 0u;
    // 0.0.372 — X9-F. The gather assembles gfx_forgive.h's request and hands the RULE its own monotone
    // latch; what reaches n48_dep_fill is only the verdict and the amount, so the fill cannot invent a forgiveness and
    // this function cannot grant one (gfx_forgive.h is where every clause lives, and tests/gfx_forgive_test.cpp runs
    // exactly that code). With the switch OFF - the default, and the boot value - the rule answers `switch-OFF`, the
    // amount is 0, and the fill's arithmetic is 0.0.371's byte for byte.
    {
        n48_fg_in f {};
        n48_rb_in b {};                 // 0.0.381: the running budget's request, filled from the SAME reads
        f.gathered = 1u;
        f.enabled = gXdForgive ? 1u : 0u;
        b.gathered = 1u;
        b.budget = gXdRunBudget;        // 0 at boot and by default: the rule answers DISABLED and grants nothing
        f.now_total = v[N48_DEPC_SRC_NEUTERED] + v[N48_DEPC_SRC_NEUTERED_OTHER];
        // Clause 10's classes, from THIS gather's own (locked) reads. Monotone, so 0 here implies 0 at the baseline.
        f.other_classes = v[N48_DEPC_GN_IBS] + v[N48_DEPC_GN_WALK_STOP] + v[N48_DEPC_GN_RACED] +
                          v[N48_DEPC_WT_UNRESOLVED] + v[N48_DEPC_WT_OVER] + v[N48_DEPC_WT_TRUNC];
        b.now_total = f.now_total;      // the same sum, from the same v[], so the socket's own guard cannot disagree
        b.other_classes = f.other_classes;
        // The context table's own completeness. A table that overflowed holds no record of some context, and a recycled
        // ctx POINTER makes "which record is this" doubtful - both refuse, because an owner-keyed forgiveness cannot be
        // safer than the identity of its owners (notes/M4-PREARM-FORGIVENESS.md, SUSPECTED S3).
        f.ctx_table_complete = (gVmCtxOverflow == 0u && gVmCtxPtrReuse == 0u) ? 1u : 0u;
        uint32_t wsOk = 0u, recsOk = 1u;
        if (gWsLock && IOLockTryLock(gWsLock)) {
            // A TRY lock, never a wait: this runs on Apple's submit path, and a lock we could not take leaves
            // `census_complete` 0, which refuses. Never a torn read taken as a clean one (the gather's own rule).
            wsOk = 1u;
            f.ws_bound = (gWs.state == N48_WS_BOUND) ? 1u : 0u;
            f.ws_seq = gWs.seq;
            f.binds = gWs.binds; f.rebinds = gWs.rebinds; f.unbinds = gWs.unbinds; f.gone = gWs.gone;
            f.base_valid = gFgBase.valid;
            f.base_ctx_seq = gFgBase.ctxSeq;
            f.base_total = gFgBase.c.srcTotal;
            f.base_own = gFgBase.c.own;
            f.base_binds = gFgBase.binds; f.base_rebinds = gFgBase.rebinds;
            f.base_unbinds = gFgBase.unbinds; f.base_gone = gFgBase.gone;
            f.rows = gFgBase.c.rows <= N48_FG_ROWS ? gFgBase.c.rows : N48_FG_ROWS;
            f.census_over = gFgBase.c.over;
            f.attributed = gFgBase.c.attributed;
            f.unattributed = gFgBase.c.unattributed;
            for (uint32_t i = 0; i < f.rows; i++) {
                n48_fg_row &r = f.row[i];
                r.seq = gFgBase.c.c[i].seq;
                r.drops = gFgBase.c.c[i].drops;
                // The owner's lifetime NOW, from our OWN records and nothing else. `state == 2` is releaseVMContext
                // having run for it; `rootAtRelease == 0` is the extra observation that its root was already gone by
                // then. A record we cannot find at all is not evidence of anything, so it refuses (recsOk).
                uint32_t found = 0u;
                for (unsigned k = 0; k < kVmCtxSlots; k++) {
                    const VmCtxObs &e = gVmCtx[k];
                    if (e.state == 0u || e.seq != r.seq) continue;
                    found = 1u;
                    if (e.state == 2u) {
                        r.dead = 1u;
                        r.dead_evidence = N48_FG_DEAD_RELEASED | (e.rootAtRelease == 0u ? N48_FG_DEAD_ROOT_FREED : 0u);
                        r.creates_at_release = e.createsAtRelease;
                    }
                    break;   // `seq` is unique per record, so the first match is the record
                }
                if (!found) recsOk = 0u;
            }
            // 0.0.381 — THE RUNNING BUDGET'S OWN INPUTS, read in the SAME critical section so its world and
            // X9-F's are one world. Clause 2 and clause 3 come from the same reads above; what is new is THE PRICE.
            b.base_valid = f.base_valid;
            b.base_ctx_seq = f.base_ctx_seq;
            b.base_total = f.base_total;
            b.base_binds = f.base_binds; b.base_rebinds = f.base_rebinds;
            b.base_unbinds = f.base_unbinds; b.base_gone = f.base_gone;
            b.ws_bound = f.ws_bound; b.ws_seq = f.ws_seq;
            b.binds = f.binds; b.rebinds = f.rebinds; b.unbinds = f.unbinds; b.gone = f.gone;
            // THE PRICE, MEASURED AT CONTEXT GRANULARITY - which is .1's one unmeasured number, and it falls
            // out of the census that is already being kept. `own_proc` is gFgLive.own, which is gGs.neuteredSubs, which
            // is `dpled841`'s `ns`: WindowServer at PROCESS granularity. `own_ctx` is the census ROW belonging to the
            // context bound right now, which is the granularity the rule is stated in. Neither ever refuses on its
            // value; `own_known` refuses on their ABSENCE, so no grant is ever made without them.
            b.own_proc = gFgLive.own;
            b.own_ctx = 0u;
            for (uint32_t i = 0; i < gFgLive.rows && i < N48_FG_ROWS; i++)
                if (gFgLive.c[i].seq == gWs.seq) { b.own_ctx = gFgLive.c[i].drops; break; }
            b.own_known = 1u;
            IOLockUnlock(gWsLock);
        }
        f.census_complete = (wsOk && recsOk && gFgBase.c.incomplete == 0u && gWsSnapIncomplete == 0u) ? 1u : 0u;
        uint64_t grant = 0u;
        const uint32_t clause = n48_fg_step(&gFgLatch, &f, &grant);
        gFgIn = f;                      // the request the verb prints, exactly as the rule was asked it

        // 0.0.381 — THE SECOND GRANT SOURCE. Asked on every gather, exactly like X9-F, so that its clause
        // and its census are readable on an UNARMED boot with N still 0 and nothing enabled - which is how the reviewer's
        // own question (.1, the per-CONTEXT split) gets answered without arming anything.
        uint64_t rbGrant = 0u;
        const uint32_t rbClause = n48_rb_step(&gRbLatch, &b, &rbGrant);
        gRbIn = b;
        gRbClause = rbClause;

        // EXACTLY ONE SOURCE MAY FILL THE SOCKET, AND X9-F WINS. The two rules are disjoint by construction - X9-F needs
        // `now_total == base_total` and the running budget exists only for `now_total > base_total` - but the tie is
        // broken HERE, explicitly, rather than left resting on that argument: a later change to either rule cannot
        // silently make both fire, and an operator reading the log is never left guessing which one paid.
        // WITH BOTH OFF THIS IS 0.0.380 BYTE FOR BYTE: `f.enabled` 0, clause `switch-OFF`, amount 0.
        if (clause == N48_FG_PASS && grant != 0u) {
            s.fg_enabled = 1u; s.fg_clause = N48_FG_PASS; s.fg_forgive = grant; gXdFgSource = 1u;
        } else if (rbClause == N48_RB_PASS && rbGrant != 0u) {
            s.fg_enabled = 1u; s.fg_clause = N48_FG_PASS; s.fg_forgive = rbGrant; gXdFgSource = 2u;
            gRbForgiven++;
            if (rbGrant > gRbForgivenMax) gRbForgivenMax = rbGrant;
        } else {
            s.fg_enabled = f.enabled; s.fg_clause = clause; s.fg_forgive = 0u; gXdFgSource = 0u;
        }
    }
    s.gathered = 1u;
}
