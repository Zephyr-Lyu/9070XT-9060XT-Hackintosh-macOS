// navi48_dcn_scan.inc — part of navi48_dcn.cpp: the scan owner of the main display: the scan_* helpers (format sync, the pair, poll), scanIrq, the console restore and its watchdog, scanQuery / scanAcquire / scanPresent / scanSlotFormat / scanStatus / scanBoGone and the S3 replay.
// ---- build 0.0.603: native scanout (S2a). The plane is taken only while a native N48N client holds it ------------------------------
//
// WHAT THIS WRITES: HUBP0's flip registers through dcn41_hubp_program_flip (the sequence proven at, addresses confined to
// the console and the registered slots by n48scan::flip_target_ok on top of dcn41's window), and the VUPDATE_NO_LOCK enable/ack bits of the
// lit OTG through dcn41_irq_set / dcn41_irq_ack (the allowlist gates all of it). Nothing else.
//
// THE CONSOLE IS RESTORED BY ONE FUNCTION, scanRestore, shared by: ScanoutRelease, the N48N close / clientDied / stop path, a BoFree of a
// buffer the hardware is showing, `dcnflip 0` (scanEscape), and the watchdog thread (5 s idle, a rate-guard trip requested from the IRQ
// handler). It programs the console address, waits for the latch by POLLING (no interrupt needed), verifies, and only then drops the state.
//
// LOCKS: see ScanState. Every function here that takes gScan.lock does register I/O only under it; the waits are outside it.
static IOLock *scan_lock() {
	if (gScan.lock == nullptr) {
		IOLock *l = IOLockAlloc();
		if (l != nullptr && !OSCompareAndSwapPtr(nullptr, l, (void *volatile *)&gScan.lock)) IOLockFree(l);
	}
	return gScan.lock;
}

// (HDR stage 3) the scanned format of the DP desktop plane(s). HUBPn DCSURF_SURFACE_CONFIG.SURFACE_PIXEL_FORMAT and the
// DPPn CNVC_SURFACE_PIXEL_FORMAT (Linux hubp2_program_pixel_format / dpp3_cnv_setup: ARGB8888 = 8, ARGB2101010 = 10; FORMAT_CONTROL is the
// same for both). `pair`: pipes 0 and 3 (the 120/144/160 Hz ODM pair), else pipe 0 only (pipe 3's clock is off at 4K60). Caller holds the
// scan lock. Returns true when every pipe reads back `want`.
// `force` writes even when the registers already read `want` (they may show the value in use while another one is pending).
static bool scan_fmt_sync_locked(uint32_t want, bool pair, const char *why, bool force = false) {
	if ((want != 8u && want != 10u) || !gDcn.armed) return false;
	const uint32_t pipes[2] = { 0u, 3u };
	bool ok = true, changed = false;
	for (uint32_t i = 0; i < (pair ? 2u : 1u); ++i) {
		const uint32_t p = pipes[i];
		const uint32_t ha = hubp_reg(kOffSurfConfig, p);
		const uint32_t ca = gDcn.seg[2] + 0x0ccfu + 0x16bu * p;     // CNVC_CFGn_CNVC_SURFACE_PIXEL_FORMAT, DPP stride 0x16b
		const uint32_t h = dcn_rreg(&gDcn, ha), c = dcn_rreg(&gDcn, ca);
		if (h == UINT32_MAX || c == UINT32_MAX) { ok = false; continue; }
		const bool same = (h & 0x7Fu) == want && (c & 0x7Fu) == want;
		if (same && !(force && gScanFmtEver10)) continue;
		const char *saved = gDcn.tag; gDcn.tag = "scanfmt";
		if (same || (c & 0x7Fu) != want) dcn_wreg(&gDcn, ca, (c & ~0x7Fu) | want);
		if (same || (h & 0x7Fu) != want) dcn_wreg(&gDcn, ha, (h & ~0x7Fu) | want);
		gDcn.tag = saved;
		if (!same) changed = true;
		ok = ok && (dcn_rreg(&gDcn, ha) & 0x7Fu) == want && (dcn_rreg(&gDcn, ca) & 0x7Fu) == want;
	}
	if (changed) {
		const uint64_t n = ++gScanFmtSwitches;
		if (n <= 16u || (n & 255u) == 0u)
			N48LOG("n48scan: desktop plane now %s (%s, %s pipe%s); switch %llu%s", want == 10u ? "ARGB2101010 (10 bpc)" : "ARGB8888 (8 bpc)", why,
			       pair ? "both" : "one", pair ? "s" : "", (unsigned long long)n, ok ? "" : " - READ-BACK DIFFERS");
		dpWantKick();
	}
	return ok;
}
// The format a Present of `want` scans now (scan lock held): 8 while a hold is up. The caller records `want` in gScanFmtLast
// only after its flip / submit succeeded (the resume must describe the buffer really on screen).
static uint32_t scan_fmt_effective_locked(uint32_t want) {
	if (__atomic_load_n(&gScanFmtDead, __ATOMIC_ACQUIRE)) return 8u;
	return (__atomic_load_n(&gScanFmtHold, __ATOMIC_ACQUIRE) || __atomic_load_n(&gScanFmtBootHold, __ATOMIC_ACQUIRE)) ? 8u : want;
}
// What a Present of `slot` asks for: 10 when the call itself says so (flags bit 0 / reserved0 bit 0, root tools) or the bundle
// noted the slot as ARGB2101010; 8 otherwise and after the 10-bit path latched off.
static uint32_t scan_slot_fmt_locked(uint32_t slot, bool flag10) {
	if (__atomic_load_n(&gScanFmtDead, __ATOMIC_ACQUIRE)) return 8u;
	return (flag10 || (slot < 3u && gScanSlotFmt[slot] == 10u)) ? 10u : 8u;
}
// A Present is NEVER refused for the format (a refused Present makes the bundle fail closed and the desktop is gone). A plane
// that does not take ARGB2101010 latches the 10-bit path off for the boot and goes back to 8: wrong colours at worst, never no picture.
// The verdict is taken over kFmtMissMax Presents in a row, not one read-back: should these double-buffered registers show the value in
// use until the next VUPDATE, the first read-back after a write differs and the next Present finds 10.
static void scan_fmt_apply_locked(uint32_t want, bool pair, const char *why) {
	constexpr uint32_t kFmtMissMax = 8u;
	if (want == 10u) gScanFmtEver10 = 1u;
	if (scan_fmt_sync_locked(want, pair, why)) { if (want == 10u) gScanFmtMiss = 0u; return; }
	if (want != 10u || ++gScanFmtMiss < kFmtMissMax) return;
	if (!__atomic_exchange_n(&gScanFmtDead, 1u, __ATOMIC_ACQ_REL))
		N48LOG("n48scan: the desktop plane did not take ARGB2101010 in %u Presents (%s): 10-bit scanout is OFF for this boot, the plane stays ARGB8888", kFmtMissMax, why);
	(void)scan_fmt_sync_locked(8u, pair, "10-bit latched off", true);
}
struct ScanGeom { uint32_t w, h, pitchPx, fmt, sw; bool dcc; };
// HUBP0's plane geometry, read from the hardware (5 register reads). Caller holds the lock or is single-threaded.
static void scan_read_geom(ScanGeom *g) {
	const uint32_t dim   = dcn_rreg(&gDcn, hubp_reg(kOffViewportDim,  0u));
	const uint32_t pitch = dcn_rreg(&gDcn, hubp_reg(kOffSurfPitch,    0u));
	const uint32_t cfg   = dcn_rreg(&gDcn, hubp_reg(kOffSurfConfig,   0u));
	const uint32_t tile  = dcn_rreg(&gDcn, hubp_reg(kOffTilingConfig, 0u));
	const uint32_t ctl   = dcn_rreg(&gDcn, hubp_reg(kOffSurfControl,  0u));
	g->w = dim & 0xFFFFu; g->h = (dim >> 16) & 0xFFFFu;
	g->pitchPx = (pitch & 0xFFFFu) + 1u;        /* hubp401 writes surface_pitch - 1 */
	g->fmt = cfg & 0x7Fu; g->sw = tile & 0x1Fu;
	g->dcc = (ctl & 0x2u) != 0u;                /* HUBPREQ0_DCSURF_SURFACE_CONTROL.PRIMARY_SURFACE_DCC_EN */
}

// The four fields that make the restore exact (n48scan::restore_exact). Acquire only.
struct ScanExact { uint32_t vmid; bool tmz; uint32_t flipType; uint32_t vpStart; };
static void scan_read_exact(ScanExact *x) {
	x->vmid     = dcn_rreg(&gDcn, hubp_reg(kOffVmidSettings, 0u)) & 0xFu;                 /* HUBPREQ0_VMID_SETTINGS_0.VMID */
	x->tmz      = (dcn_rreg(&gDcn, hubp_reg(kOffSurfControl, 0u)) & 0x1u) != 0u;          /* DCSURF_SURFACE_CONTROL.PRIMARY_SURFACE_TMZ */
	x->flipType = (dcn_rreg(&gDcn, hubp_reg(kOffFlipControl, 0u)) >> 1) & 0x1u;           /* DCSURF_FLIP_CONTROL.SURFACE_FLIP_TYPE */
	x->vpStart  = dcn_rreg(&gDcn, hubp_reg(kOffViewportStart, 0u));                       /* HUBP0_DCSURF_PRI_VIEWPORT_START (x and y) */
}

// The paired path preserves logical3840 width while each physical viewport is1920.
// No allocation geometry is inferred from the half-width HUBP registers.
static bool scan_pair_geometry_locked() {
    if(gScan.width!=3840 || gScan.height!=2160 || gScan.pitchPx<3840)return false;
    for(uint32_t k=0;k<2;++k) {
        const uint32_t pipe=k?3u:0u;
        const uint32_t dim=dcn_rreg(&gDcn,hubp_reg(kOffViewportDim,pipe));
        const uint32_t pitch=dcn_rreg(&gDcn,hubp_reg(kOffSurfPitch,pipe));
        const uint32_t cfg=dcn_rreg(&gDcn,hubp_reg(kOffSurfConfig,pipe));
        const uint32_t tile=dcn_rreg(&gDcn,hubp_reg(kOffTilingConfig,pipe));
        const uint32_t ctl=dcn_rreg(&gDcn,hubp_reg(kOffSurfControl,pipe));
        const uint32_t vmid=dcn_rreg(&gDcn,hubp_reg(kOffVmidSettings,pipe));
        const uint32_t flip=dcn_rreg(&gDcn,hubp_reg(kOffFlipControl,pipe));
        const uint32_t start=dcn_rreg(&gDcn,hubp_reg(kOffViewportStart,pipe));
        if(dim!=((2160u<<16)|1920u) || (pitch&0xffffu)+1u!=gScan.pitchPx ||
            ((cfg&0x7fu)!=8u&&(cfg&0x7fu)!=10u) || (tile&0x1fu)!=0 || (ctl&3u)!=0 ||   /* 0.0.996: 8 or 10 bpc ARGB */
            (vmid&0xfu)!=0 || (flip&2u)!=0 || start!=(pipe==3u?1920u:0u))return false;
    }
    return true;
}
static void scan_pair_fault_locked(n48dppair::Fault why) {
    n48dm::observe_suspend(gScan.observationScope,0,gScan.gen,true);
    n48dppair::fail(gScan.dpPair,why);
    n48dpscan::fault(gScan.dpHold,n48dpscan::Transition);
    gScan.restoreFailed=true;
}
static bool scan_pair_poll_locked(bool byIrq) {
// VCN50-BEGIN
    // dal_dp_clock_held validates the entire VCN50 window, including during
    // its writer. No thermal-style blanket skip is used for a VCN bracket.
// VCN50-END
    if(!gScan.dpPair.live || gScan.dpHold.faulted)return false;
    if(gScan.dpPrivateTable){
        // roadmap-4k160 886: a temperature reading holds the clock lock and moves the traffic serial for a few milliseconds; a "not held"
        // that overlaps one says nothing about the clock (n48tmon::reading_overlaps). 885 took it for a fault and froze the 4K display.
        const uint32_t e1=amdgpu::dal_dp_thermal_monitor_epoch();
        const bool held=amdgpu::dal_dp_clock_held(gScan.dpLeaseToken);
        const uint32_t e2=amdgpu::dal_dp_thermal_monitor_epoch();
// VCN50-BEGIN
        if(!held&&n48vcn50::window()){
            n48vcn50::requestFault(uint32_t(n48dpclock::Readback));
            scan_pair_fault_locked(n48dppair::Fault::Readback);return false;
        }
// VCN50-END
        if(!held&&!n48tmon::reading_overlaps(e1,e2)){
            scan_pair_fault_locked(n48dppair::Fault::Readback);return false;
        }
    }
    if(!gHdmiLease.presentation_owner(gScan.dpLeaseToken) ||
        !amdgpu::dal_hdmi_owned(gScan.dpLeaseToken) || !scan_pair_geometry_locked()) {
        scan_pair_fault_locked(n48dppair::Fault::Mismatch);return false;
    }
    const bool latched=n48dppair::poll(gScan.dpPair,gDcn.d,gScan.fc,gScan.tbl,now_ns());
    if(n48dppair::failed(gScan.dpPair))scan_pair_fault_locked(gScan.dpPair.first);
    if(latched) {
        n48dm::observe_latch(gScan.observationScope,0,gScan.gen,9u); // one logical DP, HUBP0+3
        const uint64_t t=now_ns();if(!gScan.firstLatchNs)gScan.firstLatchNs=t;
        gScan.lastLatchNs=t;if(byIrq)++gScan.latchIrq;else ++gScan.latchPoll;
    }
    return latched;
}

// One observation of HUBP0: resolves a pending Present into a latch. Caller holds gScan.lock. The latch is the RAW DCSURF_FLIP_CONTROL.SURFACE_FLIP_PENDING
// bit clearing (a VUPDATE accepted the address); EARLIEST_INUSE is read too but only feeds the reuse rule (see n48scan::latch_observe).
static bool scan_poll_locked(bool byIrq) {
	if (gScan.dpPair.live) return scan_pair_poll_locked(byIrq);
	if (n48dpscan::blocks(gScan.dpHold)) return false; // never infer a two-pipe latch from HUBP0
	uint32_t raw = 0;
	const uint64_t fcNow = dcn41_otg_get_frame_count(&gDcn.d, 0u, &raw) == DCN41_OK ? n48scan::fc_extend(gScan.fc, raw) : gScan.fc.v;
	if (!gScan.tbl.pendActive) return false;
	const uint32_t fcr = dcn_rreg(&gDcn, hubp_reg(kOffFlipControl, 0u));
	if (fcr == 0xFFFFFFFFu) return false;                               // a dead read is "still pending", never a latch
	if (!n48scan::latch_observe(gScan.tbl, (fcr & 0x100u) != 0u, fcNow)) return false;
	const uint64_t t = now_ns();
	if (gScan.firstLatchNs == 0) gScan.firstLatchNs = t;
	gScan.lastLatchNs = t;
	if (byIrq) gScan.latchIrq++; else gScan.latchPoll++;
	n48dm::observe_latch(gScan.observationScope,0,gScan.gen,1u);
	return true;
}

// The interrupt path (see the declaration before ihEntry). VUPDATE_NO_LOCK: one per frame; here it is the latch witness and the rate guard's input.
static bool scanIrq(const struct dcn41_irq &irq, uint64_t nowNs, int *ar) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){return false;}

	IOLock *l = gScan.lock;
	if (l == nullptr) return false;
	IOLockLock(l);
	if (!gScan.acquired) { IOLockUnlock(l); return false; }        // released between the caller's test and the lock: the caller acks
	gDcn.tag = "irqack";
	*ar = dcn41_irq_ack(&gDcn.d, irq);
	if (n48scan::storm_note(gScan.storm, nowNs)) {
		// Disable what we enabled; the restore itself sleeps, so the WATCHDOG THREAD performs it (never this handler).
		struct dcn41_irq off { gDcn.srcKind, gDcn.srcInst };
		gDcn.tag = "stormoff";
		(void)dcn41_irq_set(&gDcn.d, off, false);
		gDcn.srcEnabled = false;
		gDcn.stormTripped = true;
		gScan.stormTrips++;
        n48dm::observe_suspend(gScan.observationScope,0,gScan.gen,true);
		if (n48dpscan::blocks_stop(gScan.dpHold)) {
			n48dpscan::fault(gScan.dpHold, n48dpscan::IrqStorm);
			gScan.restoreFailed = true;
		}
		gScan.wantRestore = true; gScan.wantWhy = "IRQ storm guard (rate)";
		N48LOG("n48scan: STORM GUARD - more than %u DCE interrupts in %llu ms; source disabled by the handler, console restore requested from the watchdog",
		       n48scan::kStormLimit, (unsigned long long)(n48scan::kStormWindowNs / 1000000ull));
	}
	if (irq.kind == DCN41_IRQ_VUPDATE_NO_LOCK && irq.inst == 0u) {
		gScan.vupdates++;
		vrr_vupdate_locked();
		if (!gScan.restoring && !scan_poll_locked(true)) n48scan::note_vupdate_no_latch(gScan.tbl);
	}
	IOLockUnlock(l);
	return true;
}

// Restore the console plane. Idempotent. `force`: also act when nothing is acquired but HUBP0 is not on the console recorded earlier
// (the `dcnflip 0` escape after a restore that failed). `expectGen` nonzero: only if that acquisition is still the current one.
// out[0] = verified (1/0), out[1] = HUBP0's programmed address after. Returns 0.
static uint32_t scan_restore(const char *why, bool force, uint32_t expectGen, uint64_t *out) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){gDisplayTopology.invalidate(); if(out){out[0]=0;out[1]=0;} return n48scan::kBusy;}

	using namespace n48scan;
	IOLock *l = gScan.lock;
	if (l == nullptr) { if (out) { out[0] = 1; out[1] = 0; } return 0; }
	IOLockLock(l);
	if (expectGen != 0u && gScan.gen != expectGen) { IOLockUnlock(l); if (out) { out[0] = 1; out[1] = 0; } return 0; }
    n48dm::observe_suspend(gScan.observationScope,0,gScan.gen,true);
	if (n48dpscan::blocks_stop(gScan.dpHold)) {
		n48dpscan::fault(gScan.dpHold, n48dpscan::OwnerRelease);
		gScan.restoreFailed = true;
		IOLockUnlock(l);
		if (out) { out[0] = 0; out[1] = 0; }
		return n48scan::kNotReady; // no automatic flip/teardown; native owner retains allocation
	}
	if (gScan.restoring) {
		// Another thread is restoring: wait for it (the lock is dropped around every wait), bounded at 2 s.
		for (uint32_t i = 0; i < 2000u && gScan.restoring; i++) { IOLockUnlock(l); IOSleep(1); IOLockLock(l); }
		uint64_t cur = 0;
		const bool ok = !gScan.restoring && gDcn.armed && dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &cur) == DCN41_OK && cur == gScan.consoleMc;
		IOLockUnlock(l);
		if (out) { out[0] = ok ? 1u : 0u; out[1] = cur; }
		return 0;
	}
	uint64_t plane = 0;
	const bool planeOk = gDcn.armed && dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &plane) == DCN41_OK;
	const bool need = gScan.acquired || (force && gScan.haveConsole && planeOk && plane != gScan.consoleMc);
	if (!need) {
		// Nothing to do. The verdict is still honest: a console learned earlier that the plane is NOT on (a failed restore, or a stray
		// flip) reads as NOT verified, so an idempotent second Release never turns a failure into a success.
		const bool ok = !gScan.haveConsole || (planeOk && plane == gScan.consoleMc);
		if (gScan.haveConsole && planeOk) gScan.restoreFailed = !ok;
		IOLockUnlock(l);
		if (out) { out[0] = ok ? 1u : 0u; out[1] = planeOk ? plane : 0; }
		return 0;
	}
	gScan.restoring = true;
	(void)scan_fmt_sync_locked(8u, gScan.dpPair.live, "console restore", true);   // The console buffer is ARGB8888
	gScanFmtLast = 8u;
	gScanSlotFmt[0] = gScanSlotFmt[1] = gScanSlotFmt[2] = 8u;   // The bundle notes a 10-bit slot again before each of its Presents
	const uint64_t consoleMc = gScan.consoleMc;
	const uint64_t t0 = now_ns();
	uint64_t pres = gScan.tbl.presents, lat = gScan.tbl.latched, rep = gScan.tbl.replaced, rpt = gScan.tbl.repeats;
	bool verified = false;
	// The machine (n48scan::restore_next) decides every step; this loop only performs them. The lock is held for register I/O only and is
	// dropped around every sleep, so the interrupt handler can never wait on a sleeper.
	RestoreSm sm;
	restore_begin(sm, consoleMc);
	RestoreAct act = restore_next(sm, false, 0ull, 0ull, true);
	while (act != kActDone) {
		if (act == kActProgram) {
			gDcn.tag = "scanback";
			const int pr = dcn41_hubp_program_flip(&gDcn.d, 0u, consoleMc, 0u, false, false);
			if (pr != DCN41_OK) N48LOG("n48scan: RESTORE attempt %u: programming the console %#llx returned %d", sm.attempts, (unsigned long long)consoleMc, pr);
			act = kActPoll;
			continue;
		}
		IOLockUnlock(l);
		IOSleep(1);                       // a VUPDATE latches within one frame; polled, never waited for by interrupt
		IOLockLock(l);
		bool pend = true; uint64_t early = 0, cur = 0;
		const bool rd = dcn41_hubp_is_flip_pending(&gDcn.d, 0u, &pend, &early) == DCN41_OK && dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &cur) == DCN41_OK;
		act = restore_next(sm, rd, cur, early, pend);
	}
	const uint32_t attempts = sm.attempts;
	// (3) verification read and the state teardown, under the lock
	bool pend = true; uint64_t early = 0, cur = 0;
	const bool rd = dcn41_hubp_is_flip_pending(&gDcn.d, 0u, &pend, &early) == DCN41_OK && dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &cur) == DCN41_OK;
	verified = rd && restore_verified(cur, early, pend, consoleMc);
	if (gDcn.srcEnabled && gDcn.srcKind == (uint8_t)DCN41_IRQ_VUPDATE_NO_LOCK && gDcn.srcInst == 0u) {
		struct dcn41_irq off { gDcn.srcKind, gDcn.srcInst };
		gDcn.tag = "scanirqoff";
		(void)dcn41_irq_set(&gDcn.d, off, false);
		gDcn.srcEnabled = false;
	}
	table_init(gScan.tbl, consoleMc, gScan.consoleBytes);
	gScan.acquired = false;
	gScan.wantRestore = false; gScan.wantWhy = nullptr;
	gScan.restores++;
	if (!verified) gScan.restoreFailures++;
	gScan.restoreFailed = !verified;
	__atomic_store_n(&gScan.active, 0u, __ATOMIC_RELEASE);
	gScan.restoring = false;
	N48LOG("n48scan: RESTORE (%s) -> console %#llx: plane reads %#llx, EARLIEST_INUSE %#llx, pending %d -> %s after %u attempt(s) in %llu us; "
	       "this session: presents %llu latched %llu replaced %llu repeats %llu",
	       why, (unsigned long long)consoleMc, (unsigned long long)cur, (unsigned long long)early, pend ? 1 : 0,
	       verified ? "VERIFIED" : "*** NOT VERIFIED - run `dcnflip 0` again, then reboot if it persists ***", attempts,
	       (unsigned long long)((now_ns() - t0) / 1000ull), (unsigned long long)pres, (unsigned long long)lat, (unsigned long long)rep, (unsigned long long)rpt);
	IOLockUnlock(l);
	if (out) { out[0] = verified ? 1u : 0u; out[1] = cur; }
	return 0;
}

// The watchdog thread: started by Acquire, one per acquisition. IRQ-INDEPENDENT: it polls the plane itself every 50 ms (which also keeps the
// Status counters honest when no interrupt arrives), restores after 5 s without a scanout call, and performs the restores the IRQ handler
// requests. It ends when its acquisition ends. (The pattern is the kext's other pollers: kernel_thread_start, IOSleep, fall off the end.)
static bool dpCursorPoll(uint32_t generation, uint32_t *sleepMsOut); // paired cursor consumer; runs without gScan.lock
// (S3 resume) the scan watchdogs stand still from the sleep notice to the end of the resume. Their polls read registers that are
// fenced or reset meanwhile (a live pair would be declared faulted: sticky), and their 5 s idle rule would hand the display back to the
// console while the sessions wait at the door. scanS3Hold(false) stamps every activity clock before the polls run again.
static volatile uint32_t gScanS3Hold;
static void scan_watchdog_loop(uint32_t myGen) {
	uint32_t sleepMs=50;
	for (;;) {
		IOSleep(sleepMs);
		if (__atomic_load_n(&gScanS3Hold, __ATOMIC_ACQUIRE)) continue;
		n48topology::Admission topologyAdmission(gDisplayTopology);
		if(!topologyAdmission)continue;
		IOLock *l = gScan.lock;
		if (l == nullptr) break;
		IOLockLock(l);
		if (!gScan.acquired || gScan.gen != myGen) { IOLockUnlock(l); break; }
		if (n48dpscan::blocks_stop(gScan.dpHold)) {
			if (gScan.dpHold.faulted) { IOLockUnlock(l); break; }
			if(gScan.dpHold.reserved)(void)scan_poll_locked(false);
			else if(gScan.dpPair.live)(void)scan_pair_poll_locked(false);
			if (gScan.dpHold.faulted) { IOLockUnlock(l); break; }
			bool drainGeometryBad=false;
			if(gScan.dpHold.reserved) {
				ScanGeom g{};scan_read_geom(&g);
				drainGeometryBad=n48scan::geom_check(g.w,g.h,g.pitchPx,g.fmt,g.sw,g.dcc)!=n48scan::kGeomOk ||
					g.w!=gScan.width || g.h!=gScan.height || g.pitchPx!=gScan.pitchPx;
			}
			// A static private desktop need not submit another frame. Pair polling
			// already requires a progressing OTG and retires pending flips within
			// their deadline; provider/session closure is separately sticky.
			const bool movingPrivate=gScan.dpPrivateTable&&gScan.dpPair.live;
			if (gScan.wantRestore || drainGeometryBad || (!movingPrivate&&n48scan::idle_expired(now_ns(), gScan.lastActivityNs))) {
				n48dpscan::fault(gScan.dpHold, n48dpscan::Watchdog);
				gScan.restoreFailed = true; IOLockUnlock(l); break;
			}
			IOLockUnlock(l);
			// Cursor-only moves must reach both halves on an otherwise static
			// desktop. The consumer owns its lock and takes gScan only for the
			// short, common OTG latch sequence shared with paired plane flips.
			if(movingPrivate){
				sleepMs=n48cursorpoll::kIdleMs;
				if(!dpCursorPoll(myGen,&sleepMs))break;
			}else{
				sleepMs=n48cursorpoll::kNonPrivateMs;
			}
			continue;
		}
		if (gScan.restoring) { IOLockUnlock(l); continue; }
		(void)scan_poll_locked(false);
		// The live plane must still be the one acquired (covers --hold, where no Present would notice): every 50 ms.
		ScanGeom g {};
		scan_read_geom(&g);
		const bool geomBad = n48scan::geom_check(g.w, g.h, g.pitchPx, g.fmt, g.sw, g.dcc) != n48scan::kGeomOk || g.w != gScan.width || g.h != gScan.height || g.pitchPx != gScan.pitchPx;
		const char *why = nullptr;
		if (gScan.wantRestore) why = gScan.wantWhy ? gScan.wantWhy : "requested";
		else if (geomBad) why = "live plane geometry changed";
		else if (n48scan::idle_expired(now_ns(), gScan.lastActivityNs)) why = "idle watchdog: 5 s without a scanout call";
		if (why) gScan.wdRestores++;
		IOLockUnlock(l);
		if (why) { N48LOG("n48scan: WATCHDOG restoring the console: %s", why); (void)scan_restore(why, false, myGen, nullptr); break; }
	}
}
static void scan_watchdog(void *arg, wait_result_t) {
	scan_watchdog_loop((uint32_t)(uintptr_t)arg);
	__atomic_fetch_sub(&gScan.watchdogAlive, 1u, __ATOMIC_RELEASE);   // the thread touches nothing of ours after this
}

uint32_t scanGeneration() { return gScan.gen; }
bool scanActive() { return __atomic_load_n(&gScan.active, __ATOMIC_ACQUIRE) != 0u; }

// Retain the acquisition before REQUESTED. Healthy legacy completion/status
// remains usable until ACK; restore/unpin/stop is already forbidden. The caller
// owns the closed, drained and mutation-marked shared lease throughout.
bool scanDpPauseReserve(uint32_t generation,uint32_t leaseToken) {
    IOLock*l=gScan.lock;if(!l||!gDcn.armed||!hdmiLeaseReady(leaseToken))return false;
    IOLockLock(l);
    const bool ok=!__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&hdmiLeaseReady(leaseToken)&&
        !n48dpscan::blocks_stop(gScan.dpHold)&&gScan.acquired&&!gScan.restoring&&
        generation==gScan.gen&&!gScan.wantRestore&&!gScan.restoreFailed&&!gScan.storm.tripped&&
        !gDcn.stormTripped&&!gDcn.flipPrepared&&!gDcn.flipHeld&&!gScan.dpPair.prepared&&!gScan.dpPair.live&&
        n48dpscan::reserve(gScan.dpHold,generation,gScan.gen,gScan.acquired,gScan.restoring,gScan.width,gScan.height);
    if(ok){gScan.dpLeaseToken=leaseToken;gScan.lastActivityNs=now_ns();}
    IOLockUnlock(l);return ok;
}
// Promote after ACK + native WB drain, before any clock/register/AUX operation.
// A coherent pending flip may settle during the caller's bounded wait. All
// other refusal causes stay hard failures; no restore or automatic retry here.
bool scanDpHoldBegin(uint32_t generation, uint32_t leaseToken,bool *pendingOnly,bool round) {
    if(pendingOnly)*pendingOnly=false;
    IOLock *l = gScan.lock; if (!l || !gDcn.armed) return false;
    if(!hdmiLeaseReady(leaseToken))return false; // caller closed and drained shared admission before the scan lock
    IOLockLock(l);
    if(__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)||!hdmiLeaseReady(leaseToken)||n48dpscan::blocks(gScan.dpHold)||
       (gScan.dpHold.reserved&&(gScan.dpHold.generation!=generation||gScan.dpLeaseToken!=leaseToken))||
       !gScan.acquired||gScan.restoring||generation!=gScan.gen||gDcn.flipPrepared||gDcn.flipHeld||
       gScan.storm.tripped||gDcn.stormTripped) { IOLockUnlock(l);return false; }
    // roadmap-4k160 827 (D1b-2): a ROUND takes the hold again from the completed return of the same owner (the table and every
    // pin never left); it has no reservation step, so for the settle logic below "returned" stands where "reserved" stood.
    const bool reround=round&&n48rounds::scan_rehold_ok(gScan.dpOriginal.matches(generation,leaseToken),gScan.dpOriginal.restored,gScan.dpPrivateTable,
        gScan.dpPair.live,gScan.dpPair.prepared,gScan.dpLeaseToken==leaseToken)&&gScan.dpHold.returned;
    if(round&&!reround){IOLockUnlock(l);return false;}
    if(gScan.dpHold.reserved||reround)(void)scan_poll_locked(false); // software retirement only, from real flip/frame reads
    ScanGeom geom {}; scan_read_geom(&geom);
    uint64_t cur=0, early=0; bool pending=true;
    const bool observed = !gScan.wantRestore && !gScan.restoreFailed &&
        __atomic_load_n(&gMt.busy, __ATOMIC_SEQ_CST)==0u &&
        n48scan::geom_check(geom.w,geom.h,geom.pitchPx,geom.fmt,geom.sw,geom.dcc)==n48scan::kGeomOk &&
        geom.w==gScan.width && geom.h==gScan.height && geom.pitchPx==gScan.pitchPx &&
        dcn41_hubp_read_primary_addr(&gDcn.d,0,&cur)==DCN41_OK &&
        dcn41_hubp_is_flip_pending(&gDcn.d,0,&pending,&early)==DCN41_OK && cur!=0 && early!=0;
    const uint64_t requiredBytes=(uint64_t)gScan.pitchPx*4ull*gScan.height;
    bool knownAllocation=cur==gScan.consoleMc && gScan.consoleBytes>=requiredBytes;
    bool knownEarliest=early==gScan.consoleMc && gScan.consoleBytes>=requiredBytes;
    for(uint32_t i=0;i<n48scan::kMaxSlots;++i)
        if(gScan.tbl.s[i].used && gScan.tbl.s[i].bytes>=requiredBytes) {
            if(gScan.tbl.s[i].mc==cur)knownAllocation=true;
            if(gScan.tbl.s[i].mc==early)knownEarliest=true;
        }
    const bool settling=pending||gScan.tbl.pendActive;
    if(pendingOnly&&(gScan.dpHold.reserved||reround)&&observed&&knownAllocation&&knownEarliest&&settling)
        *pendingOnly=true;
    const bool ok = observed && knownAllocation && knownEarliest && !pending && cur==early && !gScan.tbl.pendActive &&
        (reround ? n48dpscan::rehold_returned(gScan.dpHold,generation)
                 : n48dpscan::begin(gScan.dpHold,generation,gScan.gen,gScan.acquired,gScan.restoring,gScan.tbl.pendActive,gScan.width,gScan.height));
    if(ok&&reround){gScan.dpOriginal=n48dpscanreturn::Original{};gScan.dpPair=n48dppair::Runtime{};}   // 827: the finished round's return record and pair are forgotten WITH the re-hold
    if(ok) { gScan.dpLeaseToken=leaseToken;gScan.lastActivityNs=now_ns();
        n48dm::observe_suspend(gScan.observationScope,0,gScan.gen,false); }
    IOLockUnlock(l);return ok;
}
bool scanDpHoldMarkMutation(uint32_t generation) {
    IOLock *l=gScan.lock;if(!l)return false;IOLockLock(l);
    const bool ok=hdmiLeaseReady(gScan.dpLeaseToken) &&
        n48dpscan::mark_mutation(gScan.dpHold,generation);
    if(ok && !gHdmiLease.mark_mutating(gScan.dpLeaseToken)) {
        n48dpscan::fault(gScan.dpHold,n48dpscan::Transition);gScan.restoreFailed=true;IOLockUnlock(l);return false;
    }
    IOLockUnlock(l);return ok;
}
bool scanDpHoldHealthy(uint32_t generation) {
    IOLock *l=gScan.lock;if(!l)return false;IOLockLock(l);
    const bool lease=hdmiLeaseReady(gScan.dpLeaseToken) ||
        ((gScan.dpPair.live||gScan.dpOriginal.returning) && gHdmiLease.presentation_owner(gScan.dpLeaseToken) && amdgpu::dal_hdmi_owned(gScan.dpLeaseToken));
    const bool ok=lease && gScan.dpHold.held && !gScan.dpHold.faulted && gScan.dpHold.generation==generation && !gScan.wantRestore;
    if(ok)gScan.lastActivityNs=now_ns();
    IOLockUnlock(l);return ok;
}
bool scanDpSnapshotCurrent(uint32_t generation,uint64_t leaseToken,uint64_t mc,
                           uint32_t pitch,uint32_t width,uint32_t height) {
    if(!leaseToken||leaseToken>UINT32_MAX||!mc||mc>=(1ull<<48)||(mc&0xffffu)||
       pitch!=15360u||width!=3840u||height!=2160u)return false;
    IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
    const uint32_t lease=(uint32_t)leaseToken;
    bool ok=gDcn.armed&&!__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&
        generation==gScan.gen&&generation==gScan.dpHold.generation&&
        lease==gScan.dpLeaseToken&&gScan.dpHold.held&&gScan.dpHold.touched&&
        !gScan.dpHold.faulted&&!gScan.restoring&&!gScan.wantRestore&&!gScan.restoreFailed&&
        gScan.pitchPx==width&&gScan.width==width&&gScan.height==height&&
        (hdmiLeaseReady(lease)||gHdmiLease.presentation_owner(lease))&&
        amdgpu::dal_hdmi_owned(lease)&&scan_pair_geometry_locked();
    const unsigned halves[2]={0,3};
    for(unsigned i=0;ok&&i<2;++i){
        const unsigned p=halves[i];uint64_t current=0,early=0;bool pending=true;
        if(gDcn.d.hubp_power_gated[p]){ok=false;break;}
        // Tell the pending reader the expected address after the modeset's
        // direct writes. This bookkeeping is NOT evidence: both register
        // addresses and hardware pending must independently agree below.
        gDcn.d.hubp_request_addr[p]=mc;gDcn.d.hubp_request_valid[p]=true;
        ok=dcn41_hubp_read_primary_addr(&gDcn.d,p,&current)==DCN41_OK&&
           dcn41_hubp_is_flip_pending(&gDcn.d,p,&pending,&early)==DCN41_OK&&
           !pending&&current==mc&&early==mc;
    }
    if(ok)gScan.lastActivityNs=now_ns();
    IOLockUnlock(l);return ok;
}
// Internal only: producer/CPU/cursor owner must be quiesced, full mode writes
// verified, and the common OTG0 group latch independently qualified by caller.
// No public selector or mode hook invokes Prepare/Activate.
bool scanDpPairPrepare(uint32_t generation,uint32_t leaseToken,uint64_t mc,bool groupQualified) {
    IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
    bool ok=!__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE) && groupQualified &&
        generation==gScan.gen && generation==gScan.dpHold.generation &&
        gScan.dpHold.held && gScan.dpHold.touched && !gScan.dpHold.faulted &&
        leaseToken==gScan.dpLeaseToken && hdmiLeaseReady(leaseToken) &&
        !gScan.restoring && !gScan.wantRestore && !gScan.restoreFailed && scan_pair_geometry_locked();
    if(ok)ok=n48dppair::prepare(gScan.dpPair,gDcn.d,gScan.fc,gScan.tbl,mc,gScan.pitchPx,groupQualified);
    if(n48dppair::failed(gScan.dpPair))scan_pair_fault_locked(gScan.dpPair.first);
    if(ok)gScan.lastActivityNs=now_ns();
    IOLockUnlock(l);return ok;
}
bool scanDpPairActivate(uint32_t generation,uint32_t leaseToken) {
    IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
    bool ok=!__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE) &&
        generation==gScan.gen && generation==gScan.dpHold.generation &&
        gScan.dpHold.held && gScan.dpHold.touched && !gScan.dpHold.faulted &&
        leaseToken==gScan.dpLeaseToken && hdmiLeaseReady(leaseToken) &&
        !gScan.wantRestore && !gScan.restoreFailed && scan_pair_geometry_locked();
    if(ok)ok=n48dppair::activate(gScan.dpPair,gDcn.d,gScan.fc);
    if(ok && !gHdmiLease.open_present_again(leaseToken)) {scan_pair_fault_locked(n48dppair::Fault::Closed);ok=false;}   // 827: a round reopens
    if(n48dppair::failed(gScan.dpPair))scan_pair_fault_locked(gScan.dpPair.first);
    if(ok)gScan.lastActivityNs=now_ns();
    // Keeps DP hold, provider/BO pins and DAL reservation; only Present/Status
    // and read-only watchdog polls regain admission. Never hdmiLeaseFinish().
    IOLockUnlock(l);return ok;
}
bool scanDpPairHealthy(uint32_t generation,uint32_t leaseToken) {
    IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
    bool ok=generation==gScan.gen && generation==gScan.dpHold.generation &&
        leaseToken==gScan.dpLeaseToken && gScan.dpPair.live &&
        gScan.dpHold.held && !gScan.dpHold.faulted && !gScan.wantRestore &&
        gHdmiLease.presentation_owner(leaseToken) && amdgpu::dal_hdmi_owned(leaseToken);
    if(ok){(void)scan_pair_poll_locked(false);ok=!gScan.dpHold.faulted;}
    if(ok)gScan.lastActivityNs=now_ns();
    IOLockUnlock(l);return ok;
}
// Caller has proven the native three-allocation ownership and group route.
// Switch only table metadata: actual paired addresses were programmed and
// checked by the mode executor. Retain this table on any later failure.
bool scanDpPrivatePrepare(uint32_t generation,uint32_t lease,const uint64_t mc[3],uint32_t initialSlot){
 if(!mc||initialSlot>=3)return false;
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 bool ok=gDcn.armed&&gScan.acquired&&!gScan.dpPrivateTable&&!gScan.dpPair.prepared&&!gScan.dpPair.live&&
  !__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&generation==gScan.gen&&
  generation==gScan.dpHold.generation&&lease==gScan.dpLeaseToken&&hdmiLeaseReady(lease)&&
  gScan.dpHold.held&&gScan.dpHold.touched&&!gScan.dpHold.faulted&&!gScan.tbl.pendActive&&
  !gScan.restoring&&!gScan.wantRestore&&!gScan.restoreFailed&&scan_pair_geometry_locked();
 const uint64_t bytes=3840ull*2160*4;
 for(unsigned i=0;ok&&i<3;++i){
  ok=gScan.tbl.s[i].used&&mc[i]&&!(mc[i]&65535u)&&mc[i]<(1ull<<48)-bytes;
  for(unsigned j=0;ok&&j<i;++j)ok=mc[i]+bytes<=mc[j]||mc[j]+bytes<=mc[i];
 }
 if(ok){
  n48scan::Table table=gScan.tbl; n48scan::FcExt fc=gScan.fc; n48dppair::Runtime pair=gScan.dpPair;
  for(unsigned i=0;i<3;++i){table.s[i].mc=mc[i];table.s[i].bytes=bytes;}
  // roadmap-4k160 788: the mode executor restarted OTG0; re-anchor the frame extension on the new counter (read only).
  {uint32_t raw=0;if(dcn41_otg_get_frame_count(&gDcn.d,0u,&raw)==DCN41_OK)(void)n48scan::fc_rebase(fc,raw);else ok=false;}
  if(ok)ok=n48dppair::prepare(pair,gDcn.d,fc,table,mc[initialSlot],gScan.pitchPx,true);
  // Publish metadata only after the actual current/EARLIEST reads agree on
  // both halves. An ambiguous read retains the old table and faults the hold.
  if(ok)ok=gScan.dpOriginal.capture(gScan.tbl,generation,lease,gScan.pitchPx);
  if(ok){gScan.tbl=table;gScan.fc=fc;gScan.dpPair=pair;gScan.dpPrivateTable=true;}
  else scan_pair_fault_locked(n48dppair::failed(pair)?pair.first:n48dppair::Fault::Mismatch);
 }
 IOLockUnlock(l);return ok;
}
bool scanDpPrivateActivate(uint32_t generation,uint32_t lease){
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 const bool ready=gScan.dpPrivateTable&&!gScan.dpOriginal.returning&&gScan.dpPair.prepared&&!gScan.dpHold.faulted&&
  generation==gScan.gen&&generation==gScan.dpHold.generation&&lease==gScan.dpLeaseToken;
 IOLockUnlock(l);
 return ready&&scanDpPairActivate(generation,lease); // rechecks owner/close under the same scan lock
}
bool scanDpPrivateHealthy(uint32_t generation,uint32_t lease){
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 bool ok=gDcn.armed&&gScan.acquired&&gScan.dpPrivateTable&&gScan.dpPair.live&&
  !__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&generation==gScan.gen&&
  generation==gScan.dpHold.generation&&lease==gScan.dpLeaseToken&&
  gScan.dpHold.held&&gScan.dpHold.touched&&!gScan.dpHold.faulted&&
  !gScan.restoring&&!gScan.wantRestore&&!gScan.restoreFailed&&
  gHdmiLease.presentation_owner(lease)&&amdgpu::dal_hdmi_owned(lease);
 if(ok){(void)scan_pair_poll_locked(false);ok=!gScan.dpHold.faulted;}
 if(ok)gScan.lastActivityNs=now_ns();
 IOLockUnlock(l);return ok;
}
// roadmap-4k160 804 (A1/K1): WHICH health condition failed, read only (no poll, no fault, no write). Called by the native
// side only after a private-frame request already failed, to name the reason in the log. Bits: see N48DPH_* in the header;
// bits 24..31 carry the pair's first recorded fault (n48dppair::Fault, 0 = none).
uint32_t scanDpPrivateHealthMask(uint32_t generation,uint32_t lease){
 IOLock*l=gScan.lock;if(!l)return 1u<<23;IOLockLock(l);
 uint32_t m=0;
 if(!gDcn.armed)m|=1u<<0; if(!gScan.acquired)m|=1u<<1; if(!gScan.dpPrivateTable)m|=1u<<2; if(!gScan.dpPair.live)m|=1u<<3;
 if(__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE))m|=1u<<4; if(generation!=gScan.gen)m|=1u<<5;
 if(generation!=gScan.dpHold.generation)m|=1u<<6; if(lease!=gScan.dpLeaseToken)m|=1u<<7;
 if(!gScan.dpHold.held)m|=1u<<8; if(!gScan.dpHold.touched)m|=1u<<9; if(gScan.dpHold.faulted)m|=1u<<10;
 if(gScan.restoring)m|=1u<<11; if(gScan.wantRestore)m|=1u<<12; if(gScan.restoreFailed)m|=1u<<13;
 if(!gHdmiLease.presentation_owner(lease))m|=1u<<14; if(!amdgpu::dal_hdmi_owned(lease))m|=1u<<15;
 if(gScan.dpOriginal.returning)m|=1u<<16; if(n48dppair::failed(gScan.dpPair))m|=1u<<17;
// VCN50-BEGIN
 // VCN50: the diagnostic uses the same complete clock check as IRQ/watchdog.
// VCN50-END
 if(gScan.dpPrivateTable&&!amdgpu::dal_dp_clock_held(gScan.dpLeaseToken))m|=1u<<18;
 if(gScan.presentSeq==UINT64_MAX)m|=1u<<19;
 m|=((uint32_t)gScan.dpPair.first&0xffu)<<24;
 IOLockUnlock(l);return m;
}
uint32_t scanDpPrivatePresent(uint32_t generation,uint32_t lease,uint32_t slot,uint64_t out[3],uint32_t fmt){
 if(!out||slot>=3||(fmt!=0u&&fmt!=8u&&fmt!=10u))return n48scan::kBadArg;
 IOLock*l=gScan.lock;if(!l)return n48scan::kNotReady;IOLockLock(l);
 const uint32_t reqFmt=scan_slot_fmt_locked(slot,fmt==10u);fmt=scan_fmt_effective_locked(reqFmt);   // The slot's noted format   // 0.0.996: 8 while a rate-engine hold is up (accepted, never refused)
 uint32_t rc=n48scan::kNotReady;
 if(gDcn.armed&&gScan.acquired&&gScan.dpPrivateTable&&!gScan.dpOriginal.returning&&generation==gScan.gen&&generation==gScan.dpHold.generation&&
    lease==gScan.dpLeaseToken&&gScan.dpPair.live&&gScan.dpHold.held&&gScan.dpHold.touched&&!gScan.dpHold.faulted&&
    !__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&!gScan.wantRestore&&!gScan.restoring&&!gScan.restoreFailed&&
    gHdmiLease.presentation_owner(lease)&&amdgpu::dal_hdmi_owned(lease)){
  (void)scan_pair_poll_locked(false);
  if(!gScan.dpHold.faulted&&gScan.presentSeq!=UINT64_MAX){
   scan_fmt_apply_locked(fmt,true,"DP frame");   // Both pipes take the slot's format first; 0.0.997: never a refusal
   uint64_t target=0;const uint64_t id=gScan.presentSeq+1;
   rc=n48dppair::submit(gScan.dpPair,gDcn.d,gScan.fc,gScan.tbl,slot,gScan.pitchPx,id,now_ns(),target);
   if(n48dppair::failed(gScan.dpPair))scan_pair_fault_locked(gScan.dpPair.first);
   if(rc==n48scan::kOk){vrr_frame_locked();gScan.presentSeq=id;gScan.lastActivityNs=now_ns();out[0]=id;out[1]=target;out[2]=gScan.vupdates;gScanFmtLast=reqFmt;}
   else if(fmt!=scan_fmt_effective_locked(gScanFmtLast))(void)scan_fmt_sync_locked(scan_fmt_effective_locked(gScanFmtLast),true,"DP frame not submitted",true);   // The buffer on screen keeps its format
  }
 }
 IOLockUnlock(l);return rc;
}
// The ownership half of scanDpPrivateHealthy WITHOUT its register poll (same conditions, same lock, no IO).
static bool scan_dp_private_owner(uint32_t generation,uint32_t lease){
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 const bool ok=gDcn.armed&&gScan.acquired&&gScan.dpPrivateTable&&gScan.dpPair.live&&
  !__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&generation==gScan.gen&&
  generation==gScan.dpHold.generation&&lease==gScan.dpLeaseToken&&
  gScan.dpHold.held&&gScan.dpHold.touched&&!gScan.dpHold.faulted&&
  !gScan.restoring&&!gScan.wantRestore&&!gScan.restoreFailed&&
  gHdmiLease.presentation_owner(lease)&&amdgpu::dal_hdmi_owned(lease);
 IOLockUnlock(l);return ok;
}
// 0.0.951 (card, 16 Nov 2026, root spindump of WindowServer: 206 of 339 on-CPU samples inside this kext were the DP frame call,
// 8 % of a core, and a STATUS call was on the CPU for its whole length): this function ran the pair's register poll THREE times
// (scanDpPrivateHealthy before, scanStatus's own poll, scanDpPrivateHealthy after); each poll verifies the DP clock, the lease,
// the geometry of both pipes and their flip state through register reads. A PRESENT calls this at least three times and then
// presents (one more poll): ten polls a frame, up to 160 frames a second. Now ONE poll per call: the ownership conditions are
// checked before and after without IO, and scanStatus's poll is the health check (a failed poll faults the hold under the same
// lock, which both scanStatus and the second ownership check see).
uint32_t scanDpPrivateStatus(uint32_t generation,uint32_t lease,struct n48n_scan_status*out){
 if(!out)return n48scan::kBadArg;
 bzero(out,sizeof *out);
 if(!scan_dp_private_owner(generation,lease))return n48scan::kNotReady;
 // The private table is sticky, but close/owner loss may race the independent
 // status lock. Revalidate before returning any usable allocation flags.
 const uint32_t rc=scanStatus(out);
 if(rc!=n48scan::kOk||!scan_dp_private_owner(generation,lease)){
  bzero(out,sizeof *out);return n48scan::kNotReady;
 }
 return n48scan::kOk;
}
// Native caller closes copy/present admission and drains its busy reservation
// BEFORE End. Every wait happens outside all native/scan locks. No mode IO,
// provider handback or pin release is performed by these internal adapters.
static bool scan_dp_return_owner_locked(uint32_t generation,uint32_t lease){
 return gDcn.armed&&gDcn.dev&&gScan.acquired&&gScan.dpOriginal.matches(generation,lease)&&
  generation==gScan.gen&&generation==gScan.dpHold.generation&&lease==gScan.dpLeaseToken&&
  !__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&gScan.dpHold.held&&gScan.dpHold.touched&&
  !gScan.dpHold.faulted&&!gScan.restoring&&!gScan.wantRestore&&!gScan.restoreFailed&&
  !n48dppair::failed(gScan.dpPair)&&gHdmiLease.presentation_owner(lease)&&amdgpu::dal_hdmi_owned(lease);
}
bool scanDpPrivateReturnEnd(uint32_t generation,uint32_t lease,bool*pending){
 if(!pending)return false;*pending=false;
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 bool ok=scan_dp_return_owner_locked(generation,lease)&&gScan.dpPrivateTable;
 if(ok&&gScan.dpPair.live){(void)scan_pair_poll_locked(false);ok=!gScan.dpHold.faulted;}
 if(ok){
  ok=gScan.dpOriginal.end(gScan.dpPair,gDcn.d,gScan.fc,gScan.tbl,generation,lease);
  if(!ok&&n48dppair::failed(gScan.dpPair))scan_pair_fault_locked(gScan.dpPair.first);
  else if(!ok&&gScan.dpPair.live)*pending=true;
 }
 if(ok)gScan.lastActivityNs=now_ns();
 IOLockUnlock(l);return ok;
}
bool scanDpPrivateReturnOwned(uint32_t generation,uint32_t lease){
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 const bool ok=scan_dp_return_owner_locked(generation,lease)&&gScan.dpOriginal.returning&&
  !gScan.dpPair.live&&!gScan.tbl.pendActive&&(gScan.dpPair.ended||gScan.dpOriginal.restored);
 if(ok)gScan.lastActivityNs=now_ns();
 IOLockUnlock(l);return ok;
}
bool scanDpPrivateResumeSingle(uint32_t generation,uint32_t lease,uint64_t mc,uint32_t pitchBytes){
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 bool ok=pitchBytes==15360u&&scan_dp_return_owner_locked(generation,lease)&&gScan.dpPrivateTable;
 if(ok)(void)scan_fmt_sync_locked(8u,false,"return to 60 Hz",true);   // The restored single pipe scans the 8-bit plane the engine expects
 if(ok){
  ScanGeom geom{};ScanExact exact{};scan_read_geom(&geom);scan_read_exact(&exact);
  ok=geom.w==3840u&&geom.h==2160u&&geom.pitchPx==3840u&&geom.fmt==8u&&geom.sw==0u&&!geom.dcc&&
   exact.vmid==0u&&!exact.tmz&&exact.flipType==0u&&exact.vpStart==0u;
 }
 if(ok){
  ok=gScan.dpOriginal.resume(gScan.dpPair,gDcn.d,gScan.tbl,generation,lease,mc,pitchBytes/4u);
  if(ok){
   gScan.dpPrivateTable=false;gScan.lastActivityNs=now_ns();
   // roadmap-4k160 788: the 60 Hz restore restarted OTG0 again; same re-anchoring for the single-pipe path.
   uint32_t raw=0;if(dcn41_otg_get_frame_count(&gDcn.d,0u,&raw)==DCN41_OK)(void)n48scan::fc_rebase(gScan.fc,raw);
  }
  else if(n48dppair::failed(gScan.dpPair))scan_pair_fault_locked(gScan.dpPair.first);
 }
 IOLockUnlock(l);return ok;
}
// Opening single-pipe Presents does not release stop/BO reservations. The
// original producer remains ACKed until the outer provider handback completes.
bool scanDpReturnAdmission(uint32_t generation,uint32_t lease){
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 bool ok=scan_dp_return_owner_locked(generation,lease)&&gScan.dpOriginal.restored&&
  !gScan.dpPrivateTable&&!gScan.dpPair.live&&!gScan.tbl.pendActive&&hdmiLeaseReady(lease);
 if(ok){ok=n48dpscan::return_single(gScan.dpHold,generation);if(ok)gScan.lastActivityNs=now_ns();}
 IOLockUnlock(l);return ok;
}
bool scanDpReturnedHealthy(uint32_t generation,uint32_t lease){
 IOLock*l=gScan.lock;if(!l)return false;IOLockLock(l);
 const bool ok=gDcn.armed&&gDcn.dev&&gScan.acquired&&generation==gScan.gen&&
  gScan.dpOriginal.matches(generation,lease)&&gScan.dpOriginal.restored&&
  generation==gScan.dpHold.generation&&lease==gScan.dpLeaseToken&&gScan.dpHold.returned&&
  !gScan.dpHold.held&&!gScan.dpHold.faulted&&!gScan.dpPrivateTable&&!gScan.dpPair.live&&
  !gScan.wantRestore&&!gScan.restoring&&!gScan.restoreFailed&&
  !__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)&&
  gHdmiLease.presentation_owner(lease)&&amdgpu::dal_hdmi_owned(lease);
 if(ok)gScan.lastActivityNs=now_ns();IOLockUnlock(l);return ok;
}
// roadmap-4k160 787: read-only scan/pair evidence for the pair_live diagnostic.
// out: [0] flags (1 armed,2 acquired,4 privateTable,8 prepared,16 live,32 holdHeld,64 holdTouched,128 holdFaulted,
//      256 returning,512 closing,1024 restoring,2048 wantRestore,4096 restoreFailed,8192 pendActive,
//      16384 gen ok,32768 lease ok,65536 hdmiLeaseReady,131072 presentation owner,262144 dal hdmi owned,524288 geometry)
//      [1] pair.first [2] pair.stage [3] pair.qualified|haveProgress<<1|ended<<2 [4] vupdates
void scanDpPairDiag(uint32_t generation,uint32_t lease,uint32_t out[5]){
 for(unsigned i=0;i<5;++i)out[i]=0xffffffffu;
 IOLock*l=gScan.lock;if(!l)return;IOLockLock(l);
 uint32_t f=0;
 f|=gDcn.armed?1u:0u;f|=gScan.acquired?2u:0u;f|=gScan.dpPrivateTable?4u:0u;f|=gScan.dpPair.prepared?8u:0u;
 f|=gScan.dpPair.live?16u:0u;f|=gScan.dpHold.held?32u:0u;f|=gScan.dpHold.touched?64u:0u;f|=gScan.dpHold.faulted?128u:0u;
 f|=gScan.dpOriginal.returning?256u:0u;f|=__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE)?512u:0u;
 f|=gScan.restoring?1024u:0u;f|=gScan.wantRestore?2048u:0u;f|=gScan.restoreFailed?4096u:0u;f|=gScan.tbl.pendActive?8192u:0u;
 f|=(generation==gScan.gen&&generation==gScan.dpHold.generation)?16384u:0u;f|=(lease==gScan.dpLeaseToken)?32768u:0u;
 f|=hdmiLeaseReady(lease)?65536u:0u;f|=gHdmiLease.presentation_owner(lease)?131072u:0u;
 f|=amdgpu::dal_hdmi_owned(lease)?262144u:0u;f|=scan_pair_geometry_locked()?524288u:0u;
 out[0]=f;out[1]=(uint32_t)gScan.dpPair.first;out[2]=gScan.dpPair.stage;
 out[3]=(gScan.dpPair.qualified?1u:0u)|(gScan.dpPair.haveProgress?2u:0u)|(gScan.dpPair.ended?4u:0u);
 out[4]=(uint32_t)gScan.vupdates;
 IOLockUnlock(l);
}
uint32_t scanDpPairState(uint32_t generation,uint32_t leaseToken) {
    IOLock*l=gScan.lock;if(!l)return 0;IOLockLock(l);
    uint32_t state=0;
    if(generation==gScan.gen && generation==gScan.dpHold.generation &&
       leaseToken==gScan.dpLeaseToken && gScan.dpHold.held && gHdmiLease.owns(leaseToken))
        state=gScan.dpHold.faulted || n48dppair::failed(gScan.dpPair)?4u:
              gScan.dpPair.live?3u:gScan.dpPair.prepared?2u:1u;
    IOLockUnlock(l);return state;
}
bool scanDpHoldCancelUnwritten(uint32_t generation) {
    IOLock *l=gScan.lock;if(!l)return false;IOLockLock(l);
    const bool ok=n48dpscan::cancel_unwritten(gScan.dpHold,generation);
    if(ok){gScan.dpLeaseToken=0;gScan.lastActivityNs=now_ns();}
    IOLockUnlock(l);return ok;
}
// roadmap-4k160 852 (H2, "160 Hz with ONE display"). The 60 <-> 160 Hz transition engines were written for two displays: the
// DisplayPort monitor on pipes 0 (+3) and a second display (HDMI) on pipe 2 that keeps running through the transition. With no second
// display (the native boot activated ONE display: Navi48Bringup::nativeBoot, 850) the parts that only exist FOR that second display
// have nothing to act on. They are made vacuous in ONE place each instead of at their ~170 call sites:
//   * the plan's second-display rows (OTG2 raster, HDMI mode): reported as the qualified values (dplt_live)
//   * the second display's presentation-buffer snapshot (hdmiBuffers*): nothing to snapshot, the owner's lease is still checked
//   * the second OTG's frame counter, which the engines measure at 165 Hz before / after each step: a counter derived from the clock
//     at exactly that rate (dpSecondaryFrames), so every rate check holds and the framebuffer driver's publication gets its 165
//   * the mode-switch profile's pipe-2 rows and the SECONDARY_SYNC stage: skipped (work/dcn41/dcn41_dp_secondary.h)
//   * the shared clock plan: no HDMI pipe (Plan::noSecondary)
// The owner's lease, the DAL / SMU ownership, the producer pause, the link, the clocks of the DisplayPort pipes and every check on
// them are unchanged. With two displays (the default) nothing here is taken.
static uint32_t gDpOneDisplay=0;
bool dpOneDisplay(){return __atomic_load_n(&gDpOneDisplay,__ATOMIC_ACQUIRE)!=0u;}
// 859 (C3 M-D): the second display runs on pipe 1 over the second DisplayPort link (set by the native boot's DisplayPort layout before any
// transition): the profiles' three "pipe 1 is unused" rows are vacuous (dcn41_dp_secondary.h) and the rounds no longer refuse under its plane.
static uint32_t gDpSecondPipe1=0;
bool dpSecondPipe1(){return __atomic_load_n(&gDpSecondPipe1,__ATOMIC_ACQUIRE)!=0u;}
// DP51-BEGIN
static const char *dp51Variant() {
 if(dpOneDisplay())return n48dp51::name(n48dp51::layout(true,dpSecondPipe1(),0,0));
 if(!gDcn.dev||!__atomic_load_n(&gDcn.armed,__ATOMIC_ACQUIRE))return n48dp51::name(n48dp51::Unknown);
 const uint32_t h=dcn_rreg(&gDcn,gDcn.seg[2]+0x1c2au),v=dcn_rreg(&gDcn,gDcn.seg[2]+0x1c2fu);
 if(h==UINT32_MAX||v==UINT32_MAX)return n48dp51::name(n48dp51::Unknown);
 return n48dp51::name(n48dp51::layout(false,dpSecondPipe1(),h&0x7fffu,v&0x7fffu));
}
// DP51-END
// 861: ONE source for the clock plan's owner mask (the clock connection builds its plan from it) and a read-only look at the DPP pipes that are
// enabled right now (DPPCLK_CTRL, segment 1 + 0xa8, bit 3n = pipe n; the same bits the clock snapshot uses). The shared clock controller refuses
// a raise when an enabled pipe is not one of the plan's owners; 860 found that out AFTER the 4K's presentation had been paused (the 4K froze).
// Asked before anything is paused, an unknown enabled pipe is a harmless "not ready".
uint32_t dpClockPlanOwners(){return dpOneDisplay()?(dpSecondPipe1()?11u:9u):15u;}
bool dpClockOwnersOk(uint32_t*enabledOut){
 if(!gDcn.dev||!__atomic_load_n(&gDcn.armed,__ATOMIC_ACQUIRE))return false;
 const uint32_t c=dcn_rreg(&gDcn,gDcn.seg[1]+0xa8u);uint32_t m=0;
 for(unsigned n=0;n<4u;++n)if(c&(1u<<(3u*n)))m|=1u<<n;
 if(enabledOut)*enabledOut=m;
 return c!=0xffffffffu&&!(m&~dpClockPlanOwners());
}
void dpSetSecondPipe1(bool on){__atomic_store_n(&gDpSecondPipe1,on?1u:0u,__ATOMIC_RELEASE);dcn41_dp_set_pipe1_secondary(on);
 N48LOG("DP transitions: second display on pipe 1 (DisplayPort): %s",on?"yes: pipe 1 keeps its buffer share and plane through every transition":"no");}
// 879: the display on pipe 0 is NOT the one the rate engines are qualified on (amd/n48_role_pure.h): no transition of theirs may start.
static uint32_t gDpMainForeign=0;
bool dpMainForeign(){return __atomic_load_n(&gDpMainForeign,__ATOMIC_ACQUIRE)!=0u;}
void dpSetMainForeign(bool on){__atomic_store_n(&gDpMainForeign,on?1u:0u,__ATOMIC_RELEASE);
 N48LOG("DP transitions: main display %s",on?"FOREIGN (not the qualified raster): every rate operation is refused in this boot":"qualified");}
void dpSetOneDisplay(bool one){
    __atomic_store_n(&gDpOneDisplay,one?1u:0u,__ATOMIC_RELEASE);
    dcn41_dp_set_no_secondary(one);
    N48LOG("DP transitions: %s",one?"ONE display: the second display's rows, buffers, frame counter and sync stage are vacuous":"two displays (the qualified layout)");
}
// The second (HDMI) OTG's frame counter as the engines read it: the register with two displays, a 165 Hz clock-derived count with one.
uint32_t dpSecondaryFrames(uint32_t raw){
    if(!dpOneDisplay())return raw;
    return static_cast<uint32_t>((::now_ns()/1000ull)*165ull/1000000ull)&0xffffffu;
}
#include "navi48_dp_scan_abort.inc"
void scanDpHoldFault(uint32_t generation) {
    IOLock *l=gScan.lock;if(!l)return;IOLockLock(l);
    if(n48dpscan::blocks_stop(gScan.dpHold) && gScan.dpHold.generation==generation) { n48dpscan::fault(gScan.dpHold,n48dpscan::Transition);gScan.restoreFailed=true; }
    IOLockUnlock(l);
}
void scanDpHoldClose() {
    // Set before taking the scan lock in BlocksStop: a concurrent Begin either
    // observes this and refuses, or completes under that lock and is detected.
    // A refused/cancelled termination deliberately does not reopen admission.
    __atomic_store_n(&gScan.dpClosing,1u,__ATOMIC_RELEASE);
}
bool scanDpHoldBlocksStop() {
    IOLock *l=gScan.lock;if(!l)return false;IOLockLock(l);
    const bool held=n48dpscan::blocks_stop(gScan.dpHold);
    IOLockUnlock(l);return held;
}
// The DP160 hold after a COMPLETED return to the saved 60 Hz mode and nothing else: the table and pins are kept for a later
// forward round (rehold_returned), no hold, reservation, fault or cancellation, no restore wanted or running, no termination.
bool scanDpHoldReturnedOnly() {
    IOLock *l=gScan.lock;if(!l)return false;IOLockLock(l);
    const auto &h=gScan.dpHold;
    const bool r=h.returned&&!h.held&&!h.reserved&&!h.faulted&&!h.aborted&&!gScan.restoring&&!gScan.wantRestore&&
                 !gScan.restoreFailed&&!gScan.dpOriginal.returning&&!__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE);
    IOLockUnlock(l);return r;
}


// (V1) the vblank timing sample (see navi48_dcn.hpp). Reads only: OTG_CONTROL / H,V_TOTAL / OTG_STATUS_POSITION / OTG_V_BLANK_START_END / DP_DTO0, through gLr (its write callback writes nothing).
// The raster constants are cached for 250 ms (a mode change shows within that, and an incoherent position - outside the cached raster - refuses the sample on its own). The cache words are
// plain 32/64-bit stores: perform runs on one thread at a time and a torn cache can only fail the coherence checks.
namespace {
// roadmap-4k160 797: the DP vblank-clock fix; selector 33 (op 3 / op 4) switches it on / off by hand. Off, the sampler behaves
// exactly as in 796. 798: it is ON by default (797 live: macOS DP frame clock 30 -> 60 Hz at boot raster, 160 Hz after op 6, no
// freeze). It changes how macOS paces the DP desktop, so the boot can still start with it off: boot-arg navi48-dpvbl=0, or a
// safe boot (-x). The default is resolved once, on first use (2 = not resolved yet); op 3 / op 4 override it until restart.
uint32_t gDpVblClockFix = 2u;
inline bool dp_vbl_clock_fix() {
	uint32_t v = __atomic_load_n(&gDpVblClockFix, __ATOMIC_ACQUIRE);
	if (v == 2u) {
		uint32_t arg = 1u, safe = 0u;
		const bool argPresent = PE_parse_boot_argn("navi48-dpvbl", &arg, sizeof(arg));
		const bool safeBoot = PE_parse_boot_argn("-x", &safe, sizeof(safe));
		const uint32_t def = n48timingkeys::fix_default(argPresent, arg, safeBoot) ? 1u : 0u;
		uint32_t expect = 2u;   // a switch (op 3 / op 4) that got in first wins
		__atomic_compare_exchange_n(&gDpVblClockFix, &expect, def, false, __ATOMIC_RELEASE, __ATOMIC_ACQUIRE);
		v = __atomic_load_n(&gDpVblClockFix, __ATOMIC_ACQUIRE);
	}
	return v != 0u;
}
struct VblCache { uint64_t atNs; uint64_t periodNs; uint32_t otg, hTot, vTot, valid; };
VblCache gVbl {};
constexpr uint64_t kVblCacheNs = 250ull * 1000000ull;
// The paired CTA120 mode uses DTO integer1 plus a468MHz remainder. The old
// phase-only fallback would report47Hz. Accept the full clock only from the
// live private-pair owner and the actual target DTO fields, never from a menu.
bool vbl_private_pair_clock(uint32_t hTot,uint32_t vTot,bool&held,uint64_t&pixelHz) {
    held=false;
    IOLock*l=gScan.lock;if(!l)return true;
    IOLockLock(l);
    held=n48dpscan::blocks(gScan.dpHold);
    bool ok=true;
    if(held) {
        const bool pairLive=gScan.acquired&&gScan.dpPrivateTable&&gScan.dpPair.live&&
            !gScan.dpHold.faulted&&!gScan.wantRestore&&!gScan.restoreFailed&&
            !__atomic_load_n(&gScan.dpClosing,__ATOMIC_ACQUIRE);
        if(pairLive&&dp4kActive()) {
            const uint32_t ctl=dcn_rreg(&gDcn,gDcn.seg[1]+0x80u);
            const uint32_t phase=dcn_rreg(&gDcn,gDcn.seg[1]+0x81u);
            const uint32_t modulo=dcn_rreg(&gDcn,gDcn.seg[1]+0x82u);
            const uint32_t div=dcn_rreg(&gDcn,gDcn.seg[1]+0x6fu);
            ok=dp4kMatchLiveRaster(hTot,vTot,ctl,div,phase,modulo,pixelHz);
        } else {
            ok=pairLive&&((hTot==4400u&&vTot==2250u)||(dp_vbl_clock_fix()&&n48timingkeys::pair_phase(hTot,vTot)!=0u));   // roadmap-4k160 797: with the fix on, the 4K160 raster too
            if(ok) {
                const uint32_t ctl=dcn_rreg(&gDcn,gDcn.seg[1]+0x80u);
                const uint32_t phase=dcn_rreg(&gDcn,gDcn.seg[1]+0x81u);
                const uint32_t modulo=dcn_rreg(&gDcn,gDcn.seg[1]+0x82u);
                const uint32_t div=dcn_rreg(&gDcn,gDcn.seg[1]+0x6fu);
                ok=ctl!=UINT32_MAX&&div!=UINT32_MAX&&(ctl&0x1010u)==0x1010u&&
                    (div&0x1eu)==2u&&phase==n48timingkeys::pair_phase(hTot,vTot)&&modulo==720000000u;
                if(ok)pixelHz=uint64_t((div>>1)&0xfu)*modulo+phase;
            }
        }
    }
    IOLockUnlock(l);return ok;
}
// roadmap-4k160 795: the raster read (register READS only) split from the cache update, so selector 33 can read the same
// totals and pixel clock without touching the vblank sampler's cache. The body is the previous vbl_refresh, unchanged.
bool vbl_raster(uint32_t *otgOut, uint32_t *hTotOut, uint32_t *vTotOut, uint64_t *pixHzOut) {
	struct dcn41_dev *d = &gLr.d;
	int otg = -1;
	for (uint32_t i = 0; i < DCN41_NUM_PIPES; i++) {
		bool en = false; uint32_t w = 0u, h = 0u;
		if (dcn41_otg_get_active_size(d, i, &en, &w, &h) != DCN41_OK) return false;
		if (en) { otg = (int)i; break; }
	}
	if (otg < 0) return false;
	uint32_t ht1 = 0u, vt1 = 0u;
	if (dcn41_otg_get_totals(d, (uint32_t)otg, &ht1, &vt1) != DCN41_OK) return false;
	const uint32_t hTot = ht1 + 1u, vTot = vt1 + 1u;
	// The pixel clock: the EDID row whose totals equal the OTG's (liveRaster's rule) first; else DP_DTO0's phase (scanQuery's rule: OTG0 only, enable bit 4).
	uint64_t pixHz = 0ull;
	bool privateHeld=false;
	if(!vbl_private_pair_clock(hTot,vTot,privateHeld,pixHz))return false;
	uint32_t ha, va, ht, vt, hf, hs, vf, vs; uint64_t pc = 0;
	if (!privateHeld && n48lr_live(&gLr, &ha, &va, &ht, &vt, &hf, &hs, &vf, &vs, &pc) != 0u && ht == hTot && vt == vTot) pixHz = pc;
	// roadmap-4k160 797: this fallback went through dcn41_abs, which refuses BASE_IDX 1 (DCCG) since 0.0.628, so it never
	// produced a clock: every DP vblank sample at the 4K60 boot raster (which matches no EDID row) failed ("no coherent OTG
	// timing sample"), and macOS got no vblank stamps for the DP. Read the DTO directly (register READS, the accessor
	// vbl_private_pair_clock uses) and take it only when it is a plausible timing for this raster.
	if (pixHz == 0ull && otg == 0 && !privateHeld && dp_vbl_clock_fix()) {
		const uint64_t hz = n48timingkeys::dto_pixel_hz(dcn_rreg(&gDcn, gDcn.seg[1] + 0x80u), dcn_rreg(&gDcn, gDcn.seg[1] + 0x6fu),
		                                               dcn_rreg(&gDcn, gDcn.seg[1] + 0x81u), dcn_rreg(&gDcn, gDcn.seg[1] + 0x82u));
		if (n48timingkeys::acceptable(hTot, vTot, hz)) pixHz = hz;
	}
	*otgOut = (uint32_t)otg; *hTotOut = hTot; *vTotOut = vTot; *pixHzOut = pixHz;
	return true;
}
bool vbl_refresh(uint64_t nowNs) {
	gVbl.valid = 0u;
	uint32_t otg = 0u, hTot = 0u, vTot = 0u; uint64_t pixHz = 0ull;
	if (!vbl_raster(&otg, &hTot, &vTot, &pixHz)) return false;
	const uint64_t p = n48disp::vbl_period_ns(hTot, vTot, pixHz);
	if (p == 0ull) return false;
	gVbl.otg = otg; gVbl.hTot = hTot; gVbl.vTot = vTot; gVbl.periodNs = p; gVbl.atNs = nowNs; gVbl.valid = 1u;
	return true;
}
}  // namespace

// roadmap-4k160 795 (selector 33, Navi48DpTimingKeys.h): report / set / remove IOFBCurrentPixelClock and IOFBCurrentPixelCount
// on the RDNA4FB service from the live main raster. IORegistry properties only; register reads only.
namespace {
uint32_t timing_keys_read(IOService *fb, uint64_t *clock, uint64_t *count) {
	uint32_t present = 0u; *clock = 0ull; *count = 0ull;
	if (OSObject *o = fb->copyProperty("IOFBCurrentPixelClock")) { if (auto *n = OSDynamicCast(OSNumber, o)) { *clock = n->unsigned64BitValue(); present |= 1u; } o->release(); }
	if (OSObject *o = fb->copyProperty("IOFBCurrentPixelCount")) { if (auto *n = OSDynamicCast(OSNumber, o)) { *count = n->unsigned64BitValue(); present |= 2u; } o->release(); }
	return present;
}
}
uint32_t dpTimingKeys(uint32_t op, uint64_t magic, Navi48DpTimingKeysReport *out) {
	if (!out || op > 4u) return 1;
	*out = {}; out->version = 1; out->size = sizeof(*out); out->op = op;
	if (op && magic != NAVI48_DP_TIMING_KEYS_MAGIC) { out->rc = 1; return 0; }
	if (!gDcn.dev || !gDcn.armed || !gDcn.owner || !gDcn.owner->getProvider()) { out->rc = 2; return 0; }
	IOService *fb = nullptr;
	if (auto *it = gDcn.owner->getProvider()->getChildIterator(gIOServicePlane)) {
		while (auto *o = it->getNextObject()) if (auto *sv = OSDynamicCast(IOService, o)) if (sv->metaCast("RDNA4FB")) { ++out->fbCount; if (!fb) { fb = sv; fb->retain(); } }
		it->release();
	}
	if (out->fbCount != 1u || !fb) { if (fb) fb->release(); out->rc = 3; return 0; }
	out->beforePresent = timing_keys_read(fb, &out->beforeClock, &out->beforeCount) | (dp_vbl_clock_fix() ? 4u : 0u);
	const bool rasterOk = gLr.state == N48LR_READY && !modeTrialBusy() && vbl_raster(&out->otg, &out->hTot, &out->vTot, &out->pixHz);
	// roadmap-4k160 796: live 795 read the raster but a pixel clock of 0: vbl_raster's DP_DTO0 fallback goes through dcn41_abs,
	// which refuses BASE_IDX 1 (DCCG), and the boot raster matches no EDID row. Read the DTO here directly (four register READS,
	// the same accessor vbl_private_pair_clock uses). vbl_raster and the vblank sampler stay as they were.
	if (rasterOk && out->pixHz == 0ull && out->otg == 0u)
		out->pixHz = n48timingkeys::dto_pixel_hz(dcn_rreg(&gDcn, gDcn.seg[1] + 0x80u), dcn_rreg(&gDcn, gDcn.seg[1] + 0x6fu),
		                                         dcn_rreg(&gDcn, gDcn.seg[1] + 0x81u), dcn_rreg(&gDcn, gDcn.seg[1] + 0x82u));
	if (rasterOk) { out->pixelCount = n48timingkeys::pixel_count(out->hTot, out->vTot); out->periodNs = n48disp::vbl_period_ns(out->hTot, out->vTot, out->pixHz); }
	if (op == 1u) {
		if (!rasterOk) out->rc = 2;
		else if (!n48timingkeys::acceptable(out->hTot, out->vTot, out->pixHz) || !out->periodNs) out->rc = 4;
		else if (!fb->setProperty("IOFBCurrentPixelClock", out->pixHz, 64) || !fb->setProperty("IOFBCurrentPixelCountReal", out->pixelCount, 64) ||
		         !fb->setProperty("IOFBCurrentPixelCount", out->pixelCount, 64)) out->rc = 5;
	} else if (op == 2u) {
		fb->removeProperty("IOFBCurrentPixelClock"); fb->removeProperty("IOFBCurrentPixelCountReal"); fb->removeProperty("IOFBCurrentPixelCount");
	}
	if (op == 3u || op == 4u) {   // 797: the DP vblank-clock fix switch; the sampler's cache is dropped so the next sample re-reads the raster
		__atomic_store_n(&gDpVblClockFix, op == 3u ? 1u : 0u, __ATOMIC_RELEASE);
		gVbl.valid = 0u;
	}
	out->afterPresent = timing_keys_read(fb, &out->afterClock, &out->afterCount) | (dp_vbl_clock_fix() ? 4u : 0u);
	N48LOG("DP timing keys op %u rc %u: fb %u otg %u raster %ux%u clock %llu Hz count %llu period %llu ns; before %u (%llu / %llu) after %u (%llu / %llu)",
	       op, out->rc, out->fbCount, out->otg, out->hTot, out->vTot, (unsigned long long)out->pixHz, (unsigned long long)out->pixelCount, (unsigned long long)out->periodNs,
	       out->beforePresent, (unsigned long long)out->beforeClock, (unsigned long long)out->beforeCount, out->afterPresent, (unsigned long long)out->afterClock, (unsigned long long)out->afterCount);
	fb->release();
	return 0;
}

bool vblSample(uint64_t *periodNs, uint64_t *delayNs, uint64_t *nowAbs) {
	if (!periodNs || !delayNs || !nowAbs || gLr.state != N48LR_READY) return false;
	if (modeTrialBusy()) return false;                                  // the raster is being reprogrammed: nothing coherent to read
	if (mainRateBusy()) return false;                                    // The foreign main display's rate is being changed (navi48_main_rate.inc)
	const uint64_t nowNs = now_ns();
	// During a DP hold do not reuse the pre-transition60Hz cache, or serve a
	// timing sample until the paired scanout is actually active.
	if (scanDpHoldBlocksStop() || !gVbl.valid || nowNs - gVbl.atNs > kVblCacheNs || nowNs < gVbl.atNs) { if (!vbl_refresh(nowNs)) return false; }
	uint32_t vbs = 0, vbe = 0, h = 0, v = 0;
	const uint64_t abs0 = mach_absolute_time();
	if (dcn41_otg_get_scanoutpos(&gLr.d, gVbl.otg, &vbs, &vbe, &h, &v) != DCN41_OK) return false;
	uint64_t delay = 0;
	if (!n48disp::vbl_delay_ns(v, h, vbs, gVbl.hTot, gVbl.vTot, gVbl.periodNs, &delay)) { gVbl.valid = 0u; return false; }   // incoherent (a mode change?): re-read the raster next time
	*periodNs = gVbl.periodNs; *delayNs = delay; *nowAbs = abs0;
	return true;
}   // (K6) lock-free

// (M6 Stage 1a) the vblank sample of ONE non-DP display, from THAT display's own OTG (inst 1 = the monitor A = OTG1, inst 2 = the monitor B = OTG2; n48m6::otg_of_inst), with its own cache (gVbl per instance).
// The raster must be lit with exactly the display's active size (the geometry table's w x h); the period comes from the OTG's totals and the table's pixel clock. Reads only (the same registers as vblSample).
// The DP's sample stays vblSample above, byte for byte.
namespace {
VblCache gVblX[2] {};          // [inst - 1]
}
uint64_t dp2PixHzForRaster(uint32_t hTot, uint32_t vTot);   // navi48_dp2_rate.inc (869)
namespace {
volatile uint32_t gDp2Resizing = 0;   // 919: instance 1's plane changes size (navi48_dp2_rate.inc): its Acquire answers busy
volatile uint32_t gDp2RateBusy = 0;   // 864: the second DisplayPort display's raster is being reprogrammed (navi48_dp2_rate.inc): no vblank sample of instance 1
// (T1) the acceptance rule (lit, and EXACTLY the display's active size) is n48m6::raster_flow, host-tested over a fake of these two accessors.
struct InstRasterEnv {
	bool active_size(uint32_t otg, bool *en, uint32_t *aw, uint32_t *ah) { return dcn41_otg_get_active_size(&gLr.d, otg, en, aw, ah) == DCN41_OK; }
	bool totals(uint32_t otg, uint32_t *ht1, uint32_t *vt1) { return dcn41_otg_get_totals(&gLr.d, otg, ht1, vt1) == DCN41_OK; }
};
bool vbl_refresh_inst(VblCache &c, uint32_t otg, uint32_t w, uint32_t h, uint64_t pixHz, uint64_t nowNs) {
	c.valid = 0u;
	InstRasterEnv renv; uint32_t hTot = 0u, vTot = 0u;
	if (!n48m6::raster_flow(renv, otg, w, h, &hTot, &vTot)) return false;
	// roadmap-4k160 794: a high-refresh plan's own pixel clock when the live raster is that plan (navi48_hdmi_vbl_clock.h).
	// 869: the second DisplayPort display's own modes first (its run-time table), then the fixed plan table, then the geometry table's clock
	const uint64_t dp2Hz = otg == 1u ? dp2PixHzForRaster(hTot, vTot) : 0ull;
	const uint64_t p = n48disp::vbl_period_ns(hTot, vTot, dp2Hz ? dp2Hz : n48vblclock::pix_hz_for_raster(w, h, hTot, vTot, pixHz));
	if (p == 0ull) return false;
	c.otg = otg; c.hTot = hTot; c.vTot = vTot; c.periodNs = p; c.atNs = nowNs; c.valid = 1u;
	return true;
}
}  // namespace

bool vblSampleInst(uint32_t inst, uint32_t w, uint32_t h, uint64_t pixHz, uint64_t *periodNs, uint64_t *delayNs, uint64_t *nowAbs) {
	if ((inst != n48m6::kInstMonA && inst != n48m6::kInstMonB) || !periodNs || !delayNs || !nowAbs || gLr.state != N48LR_READY) return false;
	if (modeTrialBusy()) return false;
	if (inst == n48m6::kInstMonA && __atomic_load_n(&gDp2RateBusy, __ATOMIC_ACQUIRE) != 0u) return false;   // 864
	VblCache &c = gVblX[inst - 1u];
	const uint32_t otg = n48m6::otg_of_inst(inst);
	const uint64_t nowNs = now_ns();
	if (!c.valid || c.otg != otg || nowNs - c.atNs > kVblCacheNs || nowNs < c.atNs) { if (!vbl_refresh_inst(c, otg, w, h, pixHz, nowNs)) return false; }
	uint32_t vbs = 0, vbe = 0, hh = 0, v = 0;
	const uint64_t abs0 = mach_absolute_time();
	if (dcn41_otg_get_scanoutpos(&gLr.d, c.otg, &vbs, &vbe, &hh, &v) != DCN41_OK) return false;
	uint64_t delay = 0;
	if (!n48disp::vbl_delay_ns(v, hh, vbs, c.hTot, c.vTot, c.periodNs, &delay)) { c.valid = 0u; return false; }
	*periodNs = c.periodNs; *delayNs = delay; *nowAbs = abs0;
	return true;
}

void scanEscape(const char *why) {
	if (gScan.lock == nullptr) return;
	(void)scan_restore(why, true, 0u, nullptr);
}

void scanLogState() {
	if (gScan.acquires == 0) return;
	N48LOG("dcn-state: n48scan acquires %llu restores %llu (failed %llu) acquired %d gen %u console %#llx; this session presents %llu latched %llu replaced %llu "
	       "repeats %llu vupdates %llu (latched by irq %llu poll %llu) refused %llu geom-refused %llu watchdog restores %llu storm trips %llu",
	       (unsigned long long)gScan.acquires, (unsigned long long)gScan.restores, (unsigned long long)gScan.restoreFailures, gScan.acquired ? 1 : 0, gScan.gen,
	       (unsigned long long)gScan.consoleMc, (unsigned long long)gScan.tbl.presents, (unsigned long long)gScan.tbl.latched, (unsigned long long)gScan.tbl.replaced,
	       (unsigned long long)gScan.tbl.repeats, (unsigned long long)gScan.vupdates, (unsigned long long)gScan.latchIrq, (unsigned long long)gScan.latchPoll,
	       (unsigned long long)gScan.refused, (unsigned long long)gScan.geomRefused, (unsigned long long)gScan.wdRestores, (unsigned long long)gScan.stormTrips);
}

// ScanoutQuery: read-only, valid before Acquire. 0 or an IOReturn.
uint32_t scanQuery(struct n48n_scan_query *o) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){return n48scan::kBusy;}

	using namespace n48scan;
	if (!gDcn.armed) return kNotReady;
	IOLock *l = scan_lock();
	if (l == nullptr) return kNoResources;
	IOLockLock(l);
	bzero(o, sizeof(*o));
	const int otg = lit_otg();
	ScanGeom g {};
	scan_read_geom(&g);
	uint32_t flags = 0;
	if (otg >= 0) flags |= N48N_SCANQ_LIT;
	if (amdgpu::native_s1b_state().gate == n48native::kGateOn) flags |= N48N_SCANQ_NATIVE;
	if (gScan.acquired) flags |= N48N_SCANQ_ACQUIRED;
	if (otg == 0 && geom_check(g.w, g.h, g.pitchPx, g.fmt, g.sw, g.dcc) == kGeomOk) flags |= N48N_SCANQ_GEOM_OK;
	struct dcn41_otg_timing tm {};
	struct dcn41_timing_decoded td {};
	if (otg >= 0 && dcn41_otg_read_timing(&gDcn.d, (uint32_t)otg, &tm) == DCN41_OK) {
		dcn41_otg_timing_decode(&tm, &td);
		o->h_active = td.h_active; o->v_active = td.v_active; o->h_total = td.h_total; o->v_total = td.v_total;
	}
	// The pixel clock: DP_DTO0 (OTG0_PIXEL_RATE_CNTL.DP_DTO0_ENABLE and DP_DTO0_PHASE, dcn_4_1_0_offset.h BASE_IDX 1: 0x80 / 0x81; the
	// census read 0x00011090 and phase 241,500,000). The DPDTO0_INT term of the dcn401 formula is taken as 0 (the review's reading of this
	// card); the check against the EDID row below is what says whether that held.
	const uint32_t prc = dcn_rreg(&gDcn, gDcn.seg[1] + 0x80u);
	const uint32_t phase = dcn_rreg(&gDcn, gDcn.seg[1] + 0x81u);
	uint64_t pixHz = ((prc & 0x10u) != 0u && otg == 0) ? phase : 0ull;
	if (pixHz != 0ull) flags |= N48N_SCANQ_DTO_VALID;
	else {
		uint32_t ha, va, ht, vt, hf, hs, vf, vs; uint64_t pc = 0;
		if (otg >= 0 && liveRaster(&ha, &va, &ht, &vt, &hf, &hs, &vf, &vs, &pc) != 0u) pixHz = pc;
	}
	if (n48m6_latched_on()) flags |= N48N_SCANQ_M6;       // The bundle's second channel for the latch (the nub property is the first)
	if (n48m6_latched_on() && n48m6flip_latched_on() && n48m6flip1_latched_on()) flags |= N48N_SCANQ_M6FLIP1;   // (Stage 2) navi48-m6flip1=1 as well: ABI 1.12's instance 1 (the monitor A) is live
	if (n48m6_latched_on() && n48m6flip_latched_on()) flags |= N48N_SCANQ_M6FLIP;   // (M6 Stage 1b) navi48-m6flip=1 (with navi48-m6=1) is latched ON: ABI 1.11's selectors 22..26 (instance 2) are live
	o->pix_clk_khz = (uint32_t)(pixHz / 1000ull);
	o->refresh_mhz = (uint32_t)refresh_mhz(pixHz, td.h_total, td.v_total);
	o->pitch_px = g.pitchPx; o->hubp_format = g.fmt; o->sw_mode = g.sw; o->otg = otg >= 0 ? (uint32_t)otg : 0xFFFFFFFFu;
	o->dcc_en = g.dcc ? 1u : 0u;
	o->flags = flags;
	uint32_t raw = 0;
	const bool haveFc = dcn41_otg_get_frame_count(&gDcn.d, 0u, &raw) == DCN41_OK;
	o->frame_count = gScan.acquired ? (haveFc ? fc_extend(gScan.fc, raw) : gScan.fc.v) : (uint64_t)raw;
	uint64_t plane = 0, early = 0; bool pend = false;
	(void)dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &plane);
	(void)dcn41_hubp_is_flip_pending(&gDcn.d, 0u, &pend, &early);
	o->console_mc = gScan.haveConsole ? gScan.consoleMc : plane;
	o->plane_mc = plane; o->earliest_mc = early;
	o->acquired = gScan.acquired ? 1u : 0u;
	o->plane_w = g.w; o->plane_h = g.h;
    if(gScan.dpPair.live) {
        if(gScan.dpHold.faulted || !scan_pair_geometry_locked()){IOLockUnlock(l);return kNotReady;}
        (void)scan_pair_poll_locked(false);
        if(gScan.dpHold.faulted){IOLockUnlock(l);return kNotReady;}
        o->plane_w=gScan.width;o->plane_h=gScan.height;o->pitch_px=gScan.pitchPx;
        o->flags|=N48N_SCANQ_GEOM_OK;
        // Actual mode coordinator verifies full DTO INT/phase/modulo before handoff.
        // The legacy phase-only formula above cannot represent this INT=1 mode.
        o->pix_clk_khz=1188000u;o->refresh_mhz=120000u;
        o->plane_mc=gScan.dpPair.observed.address0;o->earliest_mc=gScan.dpPair.observed.earliest0;
        o->frame_count=gScan.dpPair.observed.frame;
    }
	IOLockUnlock(l);
	return kOk;
}

uint32_t scanAcquire(uint64_t out[2], uint32_t sess) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){return n48scan::kBusy;}

	using namespace n48scan;
	if (!gDcn.armed) return kNotReady;
	if (amdgpu::native_s1b_state().gate != n48native::kGateOn) return kNotReady;      // native boots only
	IOLock *l = scan_lock();
	if (l == nullptr) return kNoResources;
	IOLockLock(l);
	uint32_t rc = kOk;
	bool irqOn = false;
	do {
		if (n48dpscan::blocks_stop(gScan.dpHold) || gScan.acquired || gScan.restoring) { rc = kBusy; break; }
		if (__atomic_load_n(&gMt.busy, __ATOMIC_SEQ_CST) != 0u && !n48mt::hold_allows_acquire(gMt, sess)) { N48LOG("n48scan: Acquire refused: a mode trial is running"); rc = kBusy; break; }   // 0.0.605; 0.0.609: except while a row-120 hold is UP and this session may take it (atomic words only, never the trial engine lock)
		if (gDcn.flipHeld || gDcn.srcEnabled) { N48LOG("n48scan: Acquire refused: dcnflip's pattern or a DCN interrupt source is already in use"); rc = kBusy; break; }
		if (lit_otg() != 0) { N48LOG("n48scan: Acquire refused: OTG0 is not the lit OTG"); rc = kNotReady; break; }
		ScanGeom g {};
		scan_read_geom(&g);
		const uint32_t gw = geom_check(g.w, g.h, g.pitchPx, g.fmt, g.sw, g.dcc);
		if (gw != kGeomOk) {
			N48LOG("n48scan: Acquire refused: plane %ux%u pitch %u px fmt %u SW_MODE %u DCC_EN %d fails the geometry check (reason %u: 1 dims 2 format 3 tiling 4 DCC 5 pitch)",
			       g.w, g.h, g.pitchPx, g.fmt, g.sw, g.dcc ? 1 : 0, gw);
			rc = kUnsupported; break;
		}
		ScanExact ex {};
		scan_read_exact(&ex);
		if (!restore_exact(ex.vmid, ex.tmz, ex.flipType, ex.vpStart)) {
			N48LOG("n48scan: Acquire refused: the console plane is not restorable exactly (VMID %u, TMZ %d, FLIP_TYPE %u, PRI_VIEWPORT_START %#x; all must be 0)", ex.vmid, ex.tmz ? 1 : 0, ex.flipType, ex.vpStart);
			rc = kUnsupported; break;
		}
		if (gDcn.d.scanout_hi == 0ull) { N48LOG("n48scan: Acquire refused: no frame-buffer window was read at bind (fail closed)"); rc = kNotReady; break; }
		uint64_t cur = 0;
		if (dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &cur) != DCN41_OK || cur == 0ull) { N48LOG("n48scan: Acquire refused: HUBP0's primary address is unreadable (%#llx)", (unsigned long long)cur); rc = kNotReady; break; }
		if (cur < gDcn.d.scanout_lo || cur >= gDcn.d.scanout_hi) { N48LOG("n48scan: Acquire refused: the console %#llx is outside the flip window, so it could not be restored", (unsigned long long)cur); rc = kNotReady; break; }
		if (gScan.haveConsole && cur != gScan.consoleMc) {
			N48LOG("n48scan: Acquire refused: HUBP0 reads %#llx, not the console %#llx learned earlier - run `dcnflip 0` first", (unsigned long long)cur, (unsigned long long)gScan.consoleMc);
			rc = kBusy; break;
		}
		// HUBP0 must be showing what it was last told, with nothing pending: seed the request record from the programmed address (as fmSetExact).
		gDcn.d.hubp_request_addr[0] = cur; gDcn.d.hubp_request_valid[0] = 1;
		bool pend = true; uint64_t early = 0;
		if (dcn41_hubp_is_flip_pending(&gDcn.d, 0u, &pend, &early) != DCN41_OK || pend || early != cur) {
			N48LOG("n48scan: Acquire refused: a flip is pending or HUBP0 is not fetching its programmed address (pending %d, EARLIEST_INUSE %#llx, programmed %#llx)",
			       pend ? 1 : 0, (unsigned long long)early, (unsigned long long)cur);
			rc = kBusy; break;
		}
		// The VUPDATE source (the latch witness). One source at a time, as dcnvbl.
		struct dcn41_irq on { (uint8_t)DCN41_IRQ_VUPDATE_NO_LOCK, 0u };
		gDcn.tag = "scanirq";
		if (dcn41_irq_set(&gDcn.d, on, true) != DCN41_OK) { N48LOG("n48scan: Acquire refused: enabling VUPDATE_NO_LOCK on OTG0 failed"); rc = kNotReady; break; }
		irqOn = true;
		gDcn.srcEnabled = true; gDcn.srcKind = on.kind; gDcn.srcInst = on.inst;
		gDcn.enabledAtNs = now_ns(); gDcn.entriesAtEnable = gDcn.dceEntries; gDcn.stormTripped = false;
		gDcn.firstEntryNs = 0; gDcn.lastEntryNs = 0; gDcn.logBudget = kDceLogBudget;

		gScan.haveConsole = true;
		gScan.consoleMc = cur;
		gScan.consoleBytes = (uint64_t)g.pitchPx * 4ull * g.h;
		gScan.width = g.w; gScan.height = g.h; gScan.pitchPx = g.pitchPx;
		table_init(gScan.tbl, cur, gScan.consoleBytes);
		gScan.fc = FcExt{ 0, false, 0 };
		gScan.storm = Storm{ 0, 0, false };
		gScan.presentSeq = 0; gScan.vupdates = 0; gScan.latchIrq = 0; gScan.latchPoll = 0; gScan.refused = 0; gScan.geomRefused = 0;
		gScanSlotFmt[0] = gScanSlotFmt[1] = gScanSlotFmt[2] = 8u; gScanFmtLast = 8u; gScanFmtMiss = 0u;   // A new acquisition starts at ARGB8888
		if (!gScanFmtBootQueryNs) gScanFmtBootQueryNs = now_ns();   // The boot hold's 90 s limit counts from the first acquisition
		gScan.wdRestores = 0; gScan.stormTrips = 0;
		gScan.firstLatchNs = 0; gScan.lastLatchNs = 0; gScan.geomWarned = false;
		gScan.wantRestore = false; gScan.wantWhy = nullptr;
		uint32_t raw = 0;
		if (dcn41_otg_get_frame_count(&gDcn.d, 0u, &raw) == DCN41_OK) (void)fc_extend(gScan.fc, raw);
		gScan.lastActivityNs = now_ns();
		gScan.restoreFailed = false;
		gScan.gen++;
		gScan.acquires++;
		gScan.acquired = true;
		__atomic_store_n(&gScan.active, 1u, __ATOMIC_RELEASE);
		thread_t th = nullptr;
		__atomic_fetch_add(&gScan.watchdogAlive, 1u, __ATOMIC_ACQ_REL);
		const kern_return_t kr = kernel_thread_start(&scan_watchdog, (void *)(uintptr_t)gScan.gen, &th);
		if (kr != KERN_SUCCESS) {
			__atomic_fetch_sub(&gScan.watchdogAlive, 1u, __ATOMIC_ACQ_REL);
			N48LOG("n48scan: Acquire refused: the watchdog thread did not start (kr %#x)", kr);
			gScan.acquired = false;
			__atomic_store_n(&gScan.active, 0u, __ATOMIC_RELEASE);
			rc = kNotReady; break;
		}
		thread_deallocate(th);
        gScan.observationScope={reinterpret_cast<uintptr_t>(gDcn.dev),__atomic_load_n(&gDcn.dev->smuMetrics.generation,__ATOMIC_ACQUIRE)};
        n48dm::observe_prepare(gScan.observationScope,0,gScan.gen,1u);
		irqOn = false;   // owned by the acquisition now
		n48mt::hold_take_owner(gMt, sess);   // A HANDOFF hold with no owner passes to this session (atomic words only); a no-op when no hold is up
		out[0] = cur; out[1] = gScan.fc.v;
		N48LOG("n48scan: ACQUIRED gen %u: plane %ux%u pitch %u px ARGB8888 linear, console %#llx (%llu bytes), window [%#llx, %#llx), VUPDATE_NO_LOCK enabled on OTG0, frame %llu",
		       gScan.gen, g.w, g.h, g.pitchPx, (unsigned long long)cur, (unsigned long long)gScan.consoleBytes,
		       (unsigned long long)gDcn.d.scanout_lo, (unsigned long long)gDcn.d.scanout_hi, (unsigned long long)gScan.fc.v);
	} while (false);
	if (rc != kOk && irqOn) {
		struct dcn41_irq off { (uint8_t)DCN41_IRQ_VUPDATE_NO_LOCK, 0u };
		gDcn.tag = "scanirqoff";
		(void)dcn41_irq_set(&gDcn.d, off, false);
		gDcn.srcEnabled = false;
	}
	IOLockUnlock(l);
	return rc;
}

uint32_t scanRegister(bool boVis, uint64_t boMc, uint64_t boSize, uint64_t offset, uint32_t pitchBytes, uint32_t width, uint32_t height,
                      uint32_t format, uint64_t out[2]) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){return n48scan::kBusy;}

	using namespace n48scan;
	IOLock *l = gScan.lock;
	if (l == nullptr) return kNotReady;
	IOLockLock(l);
	uint32_t rc = kOk;
	do {
		if (n48dpscan::blocks_stop(gScan.dpHold) || !gScan.acquired || gScan.restoring || gScan.wantRestore) { rc = kNotReady; break; }
		gScan.lastActivityNs = now_ns();
		ScanGeom g {};
		scan_read_geom(&g);
		if (geom_check(g.w, g.h, g.pitchPx, g.fmt, g.sw, g.dcc) != kGeomOk || g.w != gScan.width || g.h != gScan.height || g.pitchPx != gScan.pitchPx) { rc = kNotReady; break; }
		if (width != g.w || format != kFmtArgb8888) { rc = kBadArg; break; }
		const Fb fb { gDcn.d.scanout_lo, gDcn.d.scanout_hi, gScan.consoleMc, gScan.consoleBytes };
		uint64_t mc = 0, bytes = 0;
		rc = reg_bounds(BoRef{ boVis, boMc, boSize }, offset, pitchBytes, height, g.pitchPx * 4u, g.h, fb, &mc, &bytes);
		if (rc != kOk) break;
		if (n48m6_latched_on() && n48m6flip_latched_on() && scanXClash(mc, bytes)) { N48LOG("n48scan: REGISTER refused: MC %#llx overlaps an HDMI display's buffers or slots (0.0.661 the monitor B's; 0.0.662 also the monitor A's with navi48-m6flip1)", (unsigned long long)mc); rc = kBadArg; break; }   // An instance-0 slot never aliases the monitor B's memory (with the latches OFF this line is not reached: 0.0.660's path)
		uint32_t slot = kNoSlot;
		rc = slot_register(gScan.tbl, mc, bytes, &slot);
		if (rc != kOk) break;
		out[0] = slot; out[1] = mc;
		N48LOG("n48scan: REGISTER slot %u = MC %#llx (%llu bytes, BO offset %#llx)", slot, (unsigned long long)mc, (unsigned long long)bytes, (unsigned long long)offset);
	} while (false);
	IOLockUnlock(l);
	return rc;
}

// The refusals of scanPresent that count nowhere (30 Nov: after a wake WindowServer keeps calling, presents stand still, "refused 0").
// why: 1 topology busy, 2 private table, 3 pair not ready, 4 hold blocks, 5 not acquired, 6 restoring, 7 geometry, 8 slot unused, 9 flip target, 10 flip layer
static uint64_t gScanWhy[11]; static uint64_t gScanWhyLogNs;
static uint64_t gScanPresentCalls;   // every scanPresent entry
static void scanPresentWhy(uint32_t why, uint32_t rc) {
	if (why < 11u) gScanWhy[why]++;
	const uint64_t now = ::now_ns();
	if (now - gScanWhyLogNs < 2000000000ull) return;
	gScanWhyLogNs = now;
	N48LOG("n48scan: Present NOT taken: why %u rc %u (1 topology 2 private-table 3 pair 4 hold 5 not-acquired 6 restoring 7 geometry 8 slot 9 target 10 flip); totals %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu; hold held %u faulted %u reserved %u returned %u touched %u gen %u first %u; acquired %u restoring %u wantRestore %u pair live %u private %u",
	       why, rc, (unsigned long long)gScanWhy[1], (unsigned long long)gScanWhy[2], (unsigned long long)gScanWhy[3], (unsigned long long)gScanWhy[4], (unsigned long long)gScanWhy[5],
	       (unsigned long long)gScanWhy[6], (unsigned long long)gScanWhy[7], (unsigned long long)gScanWhy[8], (unsigned long long)gScanWhy[9], (unsigned long long)gScanWhy[10],
	       (unsigned)gScan.dpHold.held, (unsigned)gScan.dpHold.faulted, (unsigned)gScan.dpHold.reserved, (unsigned)gScan.dpHold.returned, (unsigned)gScan.dpHold.touched, gScan.dpHold.generation, (unsigned)gScan.dpHold.first,
	       (unsigned)gScan.acquired, (unsigned)gScan.restoring, (unsigned)gScan.wantRestore, (unsigned)gScan.dpPair.live, (unsigned)gScan.dpPrivateTable);
}
uint32_t scanPresent(uint64_t slotIn, uint64_t flags, uint64_t out[3]) {
    gScanPresentCalls++;
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){scanPresentWhy(1u,n48scan::kBusy);return n48scan::kBusy;}

 firstFaultSample(n48firstfault::BeforePresent,0,slotIn,0,0);
	using namespace n48scan;
	// (HDR stage 3) flags bit 0 = the slot holds ARGB2101010 (the bundle's 10-bit display surface); the plane(s) are switched
	// to the slot's format right before its flip (format 8 while a rate-engine hold is up: never refused for it).
	if ((flags & ~1ull) != 0ull || slotIn >= kMaxSlots) return kBadArg;
	IOLock *l = gScan.lock;
	if (l == nullptr) return kNotReady;
	IOLockLock(l);
	uint32_t rc = kOk;
	const uint32_t reqFmt = scan_slot_fmt_locked((uint32_t)slotIn, (flags & 1ull) != 0ull);   // The slot's noted format
	const uint32_t wantFmt = scan_fmt_effective_locked(reqFmt);
	do {
        if(gScan.dpPrivateTable){rc=kNotReady;scanPresentWhy(2u,rc);break;} // typed final-copy is the only private Present authority
        if(gScan.dpPair.live) {
            n48hdmilease::Admission presentAdmission(gHdmiLease,true,true);
            if(!presentAdmission || gScan.dpHold.faulted || !gScan.acquired || gScan.wantRestore){rc=kNotReady;scanPresentWhy(3u,rc);break;}
            (void)scan_pair_poll_locked(false);
            if(gScan.dpHold.faulted){rc=kNotReady;break;}
            uint64_t target=0;const uint64_t id=gScan.presentSeq+1;
            scan_fmt_apply_locked(wantFmt,true,"pair present");   // 0.0.996; 0.0.997: never a refusal
            gDcn.tag="dp-pair-flip";
            rc=n48dppair::submit(gScan.dpPair,gDcn.d,gScan.fc,gScan.tbl,(uint32_t)slotIn,gScan.pitchPx,id,now_ns(),target);
            if(n48dppair::failed(gScan.dpPair))scan_pair_fault_locked(gScan.dpPair.first);
            if(rc==kOk){vrr_frame(0u);gScan.presentSeq=id;gScan.lastActivityNs=now_ns();out[0]=id;out[1]=target;out[2]=gScan.vupdates;gScanFmtLast=reqFmt;}
            else{++gScan.refused;if(wantFmt!=scan_fmt_effective_locked(gScanFmtLast))(void)scan_fmt_sync_locked(scan_fmt_effective_locked(gScanFmtLast),true,"pair present not submitted",true);}
            break;
        }
		if (n48dpscan::blocks(gScan.dpHold) || !gScan.acquired) { rc = kNotReady; scanPresentWhy(n48dpscan::blocks(gScan.dpHold) ? 4u : 5u, rc); break; }
		if (gScan.restoring || gScan.wantRestore) { gScan.refused++; rc = kNotReady; scanPresentWhy(6u, rc); break; }
		gScan.lastActivityNs = now_ns();
		ScanGeom g {};
		scan_read_geom(&g);
		if (geom_check(g.w, g.h, g.pitchPx, g.fmt, g.sw, g.dcc) != kGeomOk || g.w != gScan.width || g.h != gScan.height || g.pitchPx != gScan.pitchPx) {
			gScan.geomRefused++; gScan.refused++;
			if (!gScan.geomWarned) { gScan.geomWarned = true; N48LOG("n48scan: Present refused: the live plane %ux%u pitch %u fmt %u SW_MODE %u DCC %d is no longer the acquired geometry", g.w, g.h, g.pitchPx, g.fmt, g.sw, g.dcc ? 1 : 0); }
			rc = kNotReady; break;
		}
		(void)scan_poll_locked(false);                      // resolve the previous Present first: a latch that the IRQ has not delivered yet is not "replaced"
		if (!gScan.tbl.s[slotIn].used) { rc = kNotFound; scanPresentWhy(8u, rc); break; }
		const Table saved = gScan.tbl;
		uint32_t raw = 0;
		const uint64_t fcNow = dcn41_otg_get_frame_count(&gDcn.d, 0u, &raw) == DCN41_OK ? fc_extend(gScan.fc, raw) : gScan.fc.v;
		const uint64_t id = gScan.presentSeq + 1ull;
		const uint64_t target = fcNow + 1ull;
		const uint64_t mc = present_begin(gScan.tbl, (uint32_t)slotIn, id, target);
		if (mc == 0ull || !flip_target_ok(gScan.tbl, mc)) { gScan.tbl = saved; gScan.refused++; rc = kBadArg; break; }
		scan_fmt_apply_locked(wantFmt, false, "present");   // 0.0.996; 0.0.997: never a refusal
		gDcn.tag = "scanflip";
		const int fr = dcn41_hubp_program_flip(&gDcn.d, 0u, mc, 0u, false, false);
		if (fr != DCN41_OK) { gScan.tbl = saved; gScan.refused++; N48LOG("n48scan: Present of slot %llu refused by the flip layer (%d)", (unsigned long long)slotIn, fr);
			if (wantFmt != scan_fmt_effective_locked(gScanFmtLast)) (void)scan_fmt_sync_locked(scan_fmt_effective_locked(gScanFmtLast), false, "present not flipped", true);   // The buffer on screen keeps its format
			rc = kNotReady; break; }
		vrr_frame(0u);   // A variable range ends its stretched blank here too (a foreign main monitor's frames)
		gScan.presentSeq = id;
		gScanFmtLast = reqFmt;   // What is on screen from now
		out[0] = id; out[1] = target; out[2] = gScan.vupdates;
	} while (false);
	IOLockUnlock(l);
	firstFaultSample(n48firstfault::AfterPresent,0,slotIn,rc==0?out[0]:0,rc);
	return rc;
}

// The bundle's note "DP slot `slot` holds ARGB2101010 / ARGB8888" (word = 0x100 | 1 for 10 bpc). Changes nothing on the
// hardware: the next Present of that slot programs the plane(s). Reset to 8 by the console restore. out: [0] the format a Present of the
// slot scans from now (8 after the latch-off) [1] notes that changed an entry [2] 1 = 10-bit latched off for this boot.
uint32_t scanSlotFormat(uint64_t slot, uint64_t word, uint64_t out[3]) {
	using namespace n48scan;
	// Word 0x200 = a QUESTION only (nothing is noted): may a 10-bit frame go to the DP plane now? out[0] 10 = yes, 8 = copy ARGB8888;
	// out[2] bits: 1 latched off, 2 a format hold (rate operation / boot), 4 the pre-hold of a rate operation. A note keeps its 0.0.997 answer.
	const bool query = word == 0x200ull;
	if (out && ((word >> 16) == 1ull || (word >> 16) == 2ull)) {   // 0.1.139 saturation / 0.1.140 brightness gain (navi48_dp_hdr.inc); applied by the DP-want tick
		const bool gain = (word >> 16) == 2ull;
		const uint32_t lv = uint32_t(word & 0xffffull);
		if (lv < (gain ? 70u : 50u) || lv > 200u) return kBadArg;
		const uint32_t was = __atomic_exchange_n(gain ? &gHdrVividGain : &gHdrVividWant, lv, __ATOMIC_ACQ_REL);
		if (was != lv) {
			N48LOG("HDR vivid: the bundle asks for %s %u%% (was %u)", gain ? "brightness gain" : "saturation", lv, was);
			dpWantKick();
		}
		out[0] = lv; out[1] = was; out[2] = 0; return kOk;
	}
	if (!out || slot >= kMaxSlots || (!query && (word & ~1ull) != 0x100ull)) return kBadArg;
	IOLock *l = gScan.lock;
	if (l == nullptr) return kNotReady;
	bool bootExpired = false, noteChanged = false;
	IOLockLock(l);
	uint32_t rc = kOk;
	if (!gScan.acquired || gScan.restoring) rc = kNotReady;
	else if (query) {
		// the boot hold ends with the boot's first rate transition (navi48_dp_want_runtime.inc); should that never be decided, 90 s after the
		// first scan acquisition at the latest (checked here and at every note)
		const uint64_t t = now_ns();
		if (!gScanFmtBootQueryNs) gScanFmtBootQueryNs = t;
		bootExpired = __atomic_load_n(&gScanFmtBootHold, __ATOMIC_ACQUIRE) && t - gScanFmtBootQueryNs > 90000000000ull;
		const uint32_t dead = __atomic_load_n(&gScanFmtDead, __ATOMIC_ACQUIRE);
		const uint32_t hold = (__atomic_load_n(&gScanFmtHold, __ATOMIC_ACQUIRE) || (__atomic_load_n(&gScanFmtBootHold, __ATOMIC_ACQUIRE) && !bootExpired)) ? 1u : 0u;
		const uint32_t pre = __atomic_load_n(&gScanFmtPreHold, __ATOMIC_ACQUIRE);
		out[0] = (dead || hold || pre) ? 8u : 10u; out[1] = gScanFmtNotes; out[2] = (dead ? 1u : 0u) | (hold ? 2u : 0u) | (pre ? 4u : 0u);
	} else {
		const uint64_t t = now_ns();
		if (!gScanFmtBootQueryNs) gScanFmtBootQueryNs = t;
		bootExpired = __atomic_load_n(&gScanFmtBootHold, __ATOMIC_ACQUIRE) && t - gScanFmtBootQueryNs > 90000000000ull;
		const uint8_t f = (word & 1ull) ? 10u : 8u;
		if (gScanSlotFmt[slot] != f) {
			gScanSlotFmt[slot] = f;
			noteChanged = true;
			const uint64_t n = ++gScanFmtNotes;
			if (n <= 12u) N48LOG("n48scan: slot %llu noted as %s (note %llu)", (unsigned long long)slot, f == 10u ? "ARGB2101010 (10 bpc)" : "ARGB8888", (unsigned long long)n);
		}
		const uint32_t dead = __atomic_load_n(&gScanFmtDead, __ATOMIC_ACQUIRE);
		out[0] = dead ? 8u : f; out[1] = gScanFmtNotes; out[2] = dead;
	}
	IOLockUnlock(l);
	if (bootExpired) scanFmtBootHold(false, "90 s after the first scan acquisition without a decided boot transition");
	if (noteChanged) dpWantKick();
	return rc;
}

uint32_t scanStatus(struct n48n_scan_status *o) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){return n48scan::kBusy;}

	using namespace n48scan;
	IOLock *l = gScan.lock;
	if (l == nullptr || !gDcn.armed) return kNotReady;
	IOLockLock(l);
	bzero(o, sizeof(*o));
    const bool paired=gScan.dpPair.live;
    if(n48dpscan::blocks(gScan.dpHold) && !paired){IOLockUnlock(l);return kNotReady;}
    // Under gScan.lock no transition can switch the pair mode during this call.
    if(paired && (gScan.dpHold.faulted || !gHdmiLease.presentation_owner(gScan.dpLeaseToken))){IOLockUnlock(l);return kNotReady;}
    if (gScan.acquired && !gScan.restoring) { gScan.lastActivityNs = now_ns(); (void)scan_poll_locked(false); }
    if(paired && gScan.dpHold.faulted){IOLockUnlock(l);return kNotReady;}
    uint64_t plane=0,early=0;bool pend=false,earlyOk=false;uint32_t raw=0;bool haveFc=false;
    if(paired){
        const n48dppair::Sample&ps=gScan.dpPair.observed;
        plane=ps.address0;early=ps.earliest0;pend=ps.pending0||ps.pending3;
        earlyOk=ps.valid; // per-slot reuse below checks BOTH current/EARLIEST values
    }else{
        earlyOk=dcn41_hubp_is_flip_pending(&gDcn.d,0u,&pend,&early)==DCN41_OK;
        (void)dcn41_hubp_read_primary_addr(&gDcn.d,0u,&plane);
        haveFc=dcn41_otg_get_frame_count(&gDcn.d,0u,&raw)==DCN41_OK;
    }
	o->acquired = gScan.acquired ? 1u : 0u;
	o->flags = (gScan.restoring ? N48N_SCANST_RESTORING : 0u) | (gScan.storm.tripped ? N48N_SCANST_STORM : 0u) | (gScan.wantRestore ? N48N_SCANST_WANT_RESTORE : 0u);
	o->front_slot = gScan.tbl.front;
	o->pending_slot = gScan.tbl.pendActive ? gScan.tbl.pendSlot : kNoSlot;
	o->frame_count = gScan.acquired ? (haveFc ? fc_extend(gScan.fc, raw) : gScan.fc.v) : (uint64_t)raw;
	o->console_mc = gScan.haveConsole ? gScan.consoleMc : plane; o->plane_mc = plane; o->earliest_mc = early;
	o->presents = gScan.tbl.presents; o->latched = gScan.tbl.latched; o->replaced = gScan.tbl.replaced; o->repeats = gScan.tbl.repeats;
	o->vupdates = gScan.vupdates; o->latch_irq = gScan.latchIrq; o->latch_poll = gScan.latchPoll; o->refused = gScan.refused;
	o->first_latch_ns = gScan.firstLatchNs; o->last_latch_ns = gScan.lastLatchNs;
	const uint64_t t = now_ns();
	o->idle_ms = (gScan.acquired && t >= gScan.lastActivityNs) ? (t - gScan.lastActivityNs) / 1000000ull : 0ull;
	o->watchdog_restores = gScan.wdRestores; o->storm_trips = gScan.stormTrips; o->geom_refused = gScan.geomRefused;
	for (uint32_t i = 0; i < kMaxSlots; i++) {
		const Slot &s = gScan.tbl.s[i];
		n48n_scan_slot &d = o->slot[i];
		d.mc = s.mc; d.latched_frame = s.latchedFrame; d.used = s.used ? 1u : 0u; d.presents = s.presents; d.latches = s.latches;
		if (!s.used) continue;
		d.flags = ((gScan.tbl.pendActive && gScan.tbl.pendSlot == i) ? N48N_SCANSLOT_PENDING : 0u) | ((earlyOk && (early == s.mc || (paired && gScan.dpPair.observed.earliest3==s.mc))) ? N48N_SCANSLOT_INUSE : 0u) |
		          ((paired ? n48dppair::reusable(gScan.tbl,i,gScan.dpPair.observed,gScan.dpHold.faulted) : slot_reusable(gScan.tbl,i,early,earlyOk)) ? N48N_SCANSLOT_REUSABLE : 0u);
	}
	IOLockUnlock(l);
	return kOk;
}

uint32_t scanRelease(const char *why, uint64_t out[2]) { return scan_restore(why, false, 0u, out); }
// (HDR stage 3) the rate-engine format hold. Begin: counted, then the DP plane(s) to ARGB8888 under the scan lock (a Present that
// took the lock first is overwritten here; every later one sees the hold). End: when the last hold is gone, the plane(s) take the format of
// the last Present again.
static void scan_fmt_resume(const char *why) {
	IOLock *l = gScan.lock;
	if (l == nullptr || !gDcn.armed) return;
	IOLockLock(l);
	if (!__atomic_load_n(&gScanFmtHold, __ATOMIC_ACQUIRE) && !__atomic_load_n(&gScanFmtBootHold, __ATOMIC_ACQUIRE) &&
	    gScan.acquired && !gScan.restoring && !gScan.restoreFailed && !gScan.dpHold.faulted && gScanFmtLast == 10u && !__atomic_load_n(&gScanFmtDead, __ATOMIC_ACQUIRE))
		(void)scan_fmt_sync_locked(10u, gScan.dpPair.live, why);
	IOLockUnlock(l);
}
static void scan_fmt_to8(const char *why) {
	IOLock *l = gScan.lock;
	if (l == nullptr || !gDcn.armed) return;
	IOLockLock(l);
	if (gScan.acquired && !gScan.restoring) (void)scan_fmt_sync_locked(8u, gScan.dpPair.live, why, true);   // Written, not compared (a 10 may be pending)
	IOLockUnlock(l);
}
void scanFmtHoldBegin(const char *why) { __atomic_add_fetch(&gScanFmtHold, 1u, __ATOMIC_ACQ_REL); __atomic_store_n(&gScanFmtPreHold, 0u, __ATOMIC_RELEASE); scan_fmt_to8(why); }
// Before a rate operation takes the hold: when the frame on the screen is 10-bit, ask the bundle for ARGB8888 frames (scanSlotFormat
// answers 8 with bit 4) and wait up to 300 ms for one to be presented, so the plane goes to 8 under an 8-bit frame. No new frame in that time
// (a still screen): the operation goes on as before (wrong colours until the next frame or the end of the operation). Called without locks.
void scanFmtPreHold(const char *why) {
	if (__atomic_load_n(&gScanFmtDead, __ATOMIC_ACQUIRE) || __atomic_load_n(&gScanFmtHold, __ATOMIC_ACQUIRE) || __atomic_load_n(&gScanFmtBootHold, __ATOMIC_ACQUIRE)) return;
	if (__atomic_load_n(&gScanFmtLast, __ATOMIC_ACQUIRE) != 10u) return;
	static uint64_t lastMissNs = 0;   // a wait that saw no frame: callers that retry (busy / not ready, the sleep return) do not wait again for 10 s
	const uint64_t t0 = now_ns(), miss = __atomic_load_n(&lastMissNs, __ATOMIC_ACQUIRE);
	if (miss && t0 - miss < 10000000000ull) return;
	__atomic_store_n(&gScanFmtPreHold, 1u, __ATOMIC_RELEASE);
	while (__atomic_load_n(&gScanFmtLast, __ATOMIC_ACQUIRE) == 10u && now_ns() - t0 < 300000000ull) IOSleep(5);
	const bool ok = __atomic_load_n(&gScanFmtLast, __ATOMIC_ACQUIRE) != 10u;
	__atomic_store_n(&lastMissNs, ok ? 0ull : now_ns(), __ATOMIC_RELEASE);
	static uint32_t logged = 0;
	if (logged++ < 16u) N48LOG("n48scan: %s: %s after %llu ms", why, ok ? "an ARGB8888 frame is on the screen before the format hold" :
	                       "no ARGB8888 frame came (a still screen): the 10-bit frame is scanned as 8 until the next frame", (unsigned long long)((now_ns() - t0) / 1000000ull));
}
void scanFmtHoldEnd(const char *why) {
	__atomic_store_n(&gScanFmtPreHold, 0u, __ATOMIC_RELEASE);
	uint32_t v = __atomic_load_n(&gScanFmtHold, __ATOMIC_ACQUIRE);
	while (v && !__atomic_compare_exchange_n(&gScanFmtHold, &v, v - 1u, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {}
	if (v == 1u) scan_fmt_resume(why);
}
void scanFmtBootHold(bool on, const char *why) {
	// The boot hold starts ON (gScanFmtBootHold = 1) and, once ended, never comes back in this boot: "on" changes nothing (no race
	// between the tick and the 90 s limit), "off" ends it exactly once.
	if (on) return;
	const uint32_t was = __atomic_exchange_n(&gScanFmtBootHold, 0u, __ATOMIC_ACQ_REL);
	if (was) { N48LOG("n48scan: boot format hold off (%s)", why); scan_fmt_resume(why); }
}

// A BO hosting scanout slots is going away (BoFree, the HUNG leak, the close of the session). n48scan::unpin_plan decides: alwaysFull (leak / close)
// or ANY slot that is shown (EARLIEST_INUSE) or pending forces the full restore FIRST, otherwise the slots are just dropped. pinGen is the
// scanGeneration() the pins were recorded under; a stale pin (an earlier acquisition) is a no-op. Returns 1 when the console was restored here.
// out (may be null) receives the restore's [verified, plane] when it ran.
uint32_t scanBoGone(uint32_t pinMask, uint32_t pinGen, bool alwaysFull, uint64_t *out) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){gDisplayTopology.invalidate(); if(out){out[0]=0;out[1]=0;} return 2u;}

	using namespace n48scan;
	IOLock *l = gScan.lock;
	if (l == nullptr) return 0u;
	IOLockLock(l);
	if (n48dpscan::blocks_stop(gScan.dpHold)) {
		n48dpscan::fault(gScan.dpHold, n48dpscan::BufferRelease);
		gScan.restoreFailed = true; IOLockUnlock(l);
		if (out) { out[0] = 0; out[1] = 0; }
		return 2u; // native_s1c scan_unpin retains/leaks instead of freeing any possibly scanned BO
	}
	bool full = false;
	uint32_t rc = 0u;
	if (!gScan.acquired && gScan.gen == pinGen && gScan.restoreFailed) rc = 2u;   // an earlier restore did not verify: the plane may still scan this BO
	if (gScan.acquired && gScan.gen == pinGen) {
		uint64_t early = 0; bool pend = false;
		const bool ok = !gScan.restoring && dcn41_hubp_is_flip_pending(&gDcn.d, 0u, &pend, &early) == DCN41_OK;
		const UnpinPlan plan = unpin_plan(gScan.tbl, (uint8_t)pinMask, alwaysFull || gScan.restoring, early, ok);
		full = plan.fullRelease;
		if (!full) {
			for (uint32_t i = 0; i < kMaxSlots; i++) {
				if (((plan.dropMask >> i) & 1u) == 0u) continue;
				(void)slot_unregister(gScan.tbl, i, early, ok);
				if (i < 3u) gScanSlotFmt[i] = 8u;
				N48LOG("n48scan: slot %u unregistered (its BO was freed while neither shown nor pending)", i);
			}
		}
	}
	IOLockUnlock(l);
	if (!full) return rc;
	uint64_t r[2] = { 1, 0 };
	(void)scan_restore("a BO with a scanout slot is being released", false, pinGen, r);
	if (out) { out[0] = r[0]; out[1] = r[1]; }
	return r[0] != 0ull ? 1u : 2u;
}

// ---- build 0.0.605 (native S2d): the timed mode trial - the kext half ------------------------------------------------------------------------------
//
// WHAT THIS WRITES: through n48mt::Hw.wr = mt_wr = dcn41_allow_write + WREG32, i.e. THROUGH THE DCN ALLOWLIST, exactly the registers of navi48_modetrial_tables.h (kCap): the DP DTO
// trio, the OTG timing + global sync set, the DP1 MSA timing, and for row 120 the HUBP0 DLG/TTU/prefetch set. Nothing else, and never a clock: the clocks are only READ (DFS / DENTIST,
// decoded with the C1 DID table), and a row whose DML needs more than the readback says is DENIED. Every decision and every sequence (deny gate, plan, Linux write order, dwell, THE
// restore, the watchdog body, the latch) is in dcn/navi48_modetrial_pure.h and is driven by tests/native_s2d_test.cpp; this block only supplies the hardware.
static bool mt_ensure_lock() {
	if (gMtLock == nullptr) {
		IOLock *l = IOLockAlloc();
		if (l != nullptr && !OSCompareAndSwapPtr(nullptr, l, (void *volatile *)&gMtLock)) IOLockFree(l);
	}
	return gMtLock != nullptr;
}
static void mt_lock(void *) { IOLockLock(gMtLock); }
static void mt_unlock(void *) { IOLockUnlock(gMtLock); }
static uint32_t mt_rd(void *, uint32_t abs) {
	if (!gDcn.armed || gDcn.dev == nullptr) return 0xFFFFFFFFu;
	return dcn_rreg(&gDcn, abs);
}
// The allowlisted write, with the answer dcn_wreg does not give: false = the allowlist refused it (nothing reached the hardware).
static bool mt_wr(void *, uint32_t abs, uint32_t v) {
	if (!gDcn.armed || gDcn.dev == nullptr) return false;
	gDcn.tag = "modetrial";
	if (!dcn41_allow_write(&gDcn.allow, abs, v, gDcn.tag)) {
		const char *why = nullptr;
		const int reason = dcn41_allow_classify(abs, gDcn.allow.mmio_dwords, nullptr, &why);
		N48LOG("mode-trial: REFUSED write %#010x = %#010x - allowlist says %s: %s", abs, v, dcn41_allow_reason_name(reason), why ? why : "(no text)");
		return false;
	}
	amdgpu::WREG32(*gDcn.dev, abs, v);
	return true;
}
static void mt_sleep(void *, uint32_t ms) { /*nolock*/ IOSleep(ms); }   // never called with the scanout lock held; 0.0.606: the resync's msleep(60) runs under gMtLock (see the lock rank above)
static void mt_delay_us(void *, uint32_t us) { IODelay(us); }         // The polls of the sequences (a few us to 200 us each)
static uint64_t mt_now_us(void *) { return now_ns() / 1000ull; }
static bool mt_frame(void *, uint32_t *fc) { return gDcn.armed && dcn41_otg_get_frame_count(&gDcn.d, 0u, fc) == DCN41_OK; }
static bool mt_gate_ok(void *) {
	const amdgpu::NativeS1bState &s = amdgpu::native_s1b_state();
	return s.gate == n48native::kGateOn && s.positivePass;
}
static bool mt_armed(void *) { return gDcn.armed && gDcn.dev != nullptr; }
static bool mt_plane_acquired(void *) {
	IOLock *l = scan_lock();
	if (l == nullptr) return true;    // fail closed
	IOLockLock(l);
	const bool a = gScan.acquired || gScan.restoring;
	IOLockUnlock(l);
	return a;
}
static bool mt_in_use(void *) { return gDcn.flipHeld || gDcn.srcEnabled || amdgpu::dal_busy(); }   // A running DAL step counts as "in use"
// OTG0 is the ONLY lit OTG, and HUBP0 scans the 2560x1440 linear ARGB8888 plane the DML goldens were computed for.
static bool mt_otg_ok(void *) {
	if (!gDcn.armed) return false;
	uint32_t lit = 0, mask = 0;
	for (uint32_t i = 0; i < DCN41_NUM_PIPES; i++) {
		bool en = false; uint32_t w = 0, h = 0;
		if (dcn41_otg_get_active_size(&gDcn.d, i, &en, &w, &h) == DCN41_OK && en) { lit++; mask |= 1u << i; }
	}
	if (lit != 1u || mask != 1u) return false;
	ScanGeom g {};
	scan_read_geom(&g);
	return g.w == 2560u && g.h == 1440u && g.pitchPx == 2560u && n48scan::geom_check(g.w, g.h, g.pitchPx, g.fmt, g.sw, g.dcc) == n48scan::kGeomOk;
}
static bool mt_clocks(void *, n48dal::Decoded *d) {
	if (gDcn.dev == nullptr) return false;
	*d = n48dal::decode_clocks(amdgpu::RREG32(*gDcn.dev, n48dal::kRegPllReq), amdgpu::RREG32(*gDcn.dev, n48dal::kRegDfs0),
	                           amdgpu::RREG32(*gDcn.dev, n48dal::kRegDfs1), amdgpu::RREG32(*gDcn.dev, n48dal::kRegDentist));
	return true;
}
static void mt_log(void *, uint32_t code, uint64_t a, uint64_t b, uint64_t c, uint64_t d);
static bool mt_start_watchdog(void *, uint32_t trialId);
// 0.0.607, P4: the clock hold. These four talk to the PMFW through the amd/ layer and SLEEP: they are called by the trial thread, `dcnmode 0` and the kext stop with NO lock held (not gMtLock, not the scanout
// lock), never by the watchdog. They take no lock of this file and reference neither (the host test pins that).
static uint32_t mt_hold_pre(void *) { return amdgpu::dal_hold_pre(); }
static uint32_t mt_hold_raise(void *, uint32_t needDispKhz, uint32_t needDppKhz, n48dal::HoldRep *rep, n48dal::Decoded *after) {
	if (gDcn.dev == nullptr) return n48dal::kHrNoIo;
	return amdgpu::dal_hold_raise(*gDcn.dev, needDispKhz, needDppKhz, rep, after);
}
static uint32_t mt_hold_release(void *, bool restoreBad, n48dal::HoldRep *rep) {
	if (gDcn.dev == nullptr) return n48dal::kRlNotHeld;
	return amdgpu::dal_hold_release(*gDcn.dev, restoreBad, rep);
}
static uint32_t mt_hold_state(void *) { return amdgpu::dal_hold_state(); }
// The scanout plane back to the console before a hold's timing is restored. scan_restore takes the scan lock itself and sleeps with it dropped; called with NO lock held (the pure engine guarantees it).
// 0 = nothing was acquired and the console is on the plane, 1 = acquired and the console is back and VERIFIED, 2 = the console is NOT verified back (this put-back, or an earlier one that failed).
static uint32_t mt_scan_release(void *) {
	const bool acq = mt_plane_acquired(nullptr);
	uint64_t o[2] = { 1, 0 };
	(void)scan_restore("row-120 hold ending", true, 0u, o);   // force: also acts when an EARLIER put-back (owner close, idle watchdog) failed and left acquired false with the plane off the console
	return o[0] != 1ull ? 2u : (acq ? 1u : 0u);
}
static const n48mt::Hw kMtHw = { nullptr, mt_rd, mt_wr, mt_sleep, mt_now_us, mt_frame, mt_lock, mt_unlock, mt_gate_ok, mt_armed, mt_plane_acquired, mt_in_use, mt_otg_ok, mt_clocks,
                                 mt_start_watchdog, mt_log, mt_delay_us, mt_hold_pre, mt_hold_raise, mt_hold_release, mt_hold_state, mt_scan_release };
// The timing table. Row 120 stays DENIED (kProd.row120 = false) unless the boot-arg navi48-row120=1 is present.
static n48mt::Timing mt_timing() {
	n48mt::Timing t = n48mt::kProd;
	uint32_t v = 0;
	t.row120 = PE_parse_boot_argn("navi48-row120", &v, sizeof(v)) && v == 1u;
	return t;
}
static void mt_watchdog(void *arg, wait_result_t) {
	n48mt::watchdog_body(kMtHw, gMt, mt_timing(), (uint32_t)(uintptr_t)arg);
	__atomic_fetch_sub(&gMtWdAlive, 1u, __ATOMIC_RELEASE);      // the thread touches nothing of ours after this
}
static bool mt_start_watchdog(void *, uint32_t trialId) {
	thread_t th = nullptr;
	__atomic_fetch_add(&gMtWdAlive, 1u, __ATOMIC_ACQ_REL);
	const kern_return_t kr = kernel_thread_start(&mt_watchdog, (void *)(uintptr_t)trialId, &th);
	if (kr != KERN_SUCCESS) {
		__atomic_fetch_sub(&gMtWdAlive, 1u, __ATOMIC_ACQ_REL);
		N48LOG("mode-trial: the watchdog thread did not start (kr %#x): the trial is refused", kr);
		return false;
	}
	thread_deallocate(th);
	return true;
}
static void mt_log(void *, uint32_t code, uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
	using namespace n48mt;
	switch (code) {
	case kLogWrite:    N48LOG("mode-trial: WRITE   %#010x %#010x -> %#010x %s", (uint32_t)a, (uint32_t)b, (uint32_t)c, d ? "ok" : "*** REFUSED ***"); break;
	case kLogRestore:  N48LOG("mode-trial: RESTORE %#010x %#010x -> %#010x %s", (uint32_t)a, (uint32_t)b, (uint32_t)c, d ? "ok" : "*** REFUSED ***"); break;
	case kLogDeny:     N48LOG("mode-trial: DENIED row %llu, reason %llu (nothing written)", (unsigned long long)b, (unsigned long long)a); break;
	case kLogWatchdog: N48LOG("mode-trial: *** WATCHDOG restored %llu registers (mismatch %llu, %llu pass(es)) ***", (unsigned long long)a, (unsigned long long)b, (unsigned long long)c); break;
	case kLogVerdict:  N48LOG("mode-trial: verdict %llu flags %#llx mismatch %llu trial rate %llu mHz", (unsigned long long)a, (unsigned long long)b, (unsigned long long)c, (unsigned long long)d); break;
	case kLogSeq:      N48LOG("mode-trial: SEQ     %#010x %#010x -> %#010x %s", (uint32_t)a, (uint32_t)b, (uint32_t)c, d ? "ok" : "*** REFUSED ***"); break;
	case kLogSeqEnd: {  // which: 1 blank 2 unblank 3 lock 4 unlock 5 pending 6 latch 7 drr 8 uf-clear 9 stuck-lock 10 resync
		static const char *const kSeqName[] = { "?", "blank", "unblank", "lock", "unlock", "pending", "latch", "drr", "uf-clear", "stuck-lock", "resync" };
		N48LOG("mode-trial: %s: rc %llu in %llu us (%llu)", a < 11ull ? kSeqName[a] : "?", (unsigned long long)b, (unsigned long long)c, (unsigned long long)d);
		break;
	}
	default: break;
	}
}

// Bind time (native boots only): the full golden copy. Read-only. Never after a write (golden_take refuses), never over an earlier copy.
static void mt_golden_at_bind() {
	if (amdgpu::native_s1b_state().gate != n48native::kGateOn || !mt_ensure_lock()) return;
	if (n48mt::golden_take(kMtHw, gMt, true)) N48LOG("dcn: GOLDEN mode-trial register copy taken at bind on a native boot (%u registers, before any native write)", n48mt::kCapN);
	else N48LOG("dcn: the mode-trial golden copy was NOT taken at bind (a register read as all-ones, or a write already happened); the first trial retries it read-only");
	pstateWatch("bind", 0);   // roadmap-4k160 E5: reference snapshot (TABLE5 still works at this time)
}
// (S3 cold light level 6) bind ran on a dark display core (late start after S3), so its golden copies hold the dark
// registers; after our cold light re-created pipe 0 they are taken again, read-only, from the lit state (only when no mode trial
// ever wrote: golden_take refuses then). Without this a later `dcnmode 0` or a trial's restore would put the dark words back.
uint32_t coldLightGoldenRetake() {
	uint32_t r = 0;
	const int otg = lit_otg();
	if (otg >= 0 && dcn41_otg_read_timing(&gDcn.d, (uint32_t)otg, &gDcn.golden) == DCN41_OK) { gDcn.goldenValid = true; r |= 1u; }
	if (mt_ensure_lock()) {
		bool again = false;
		kMtHw.lock(kMtHw.ctx);
		if (!gMt.everWrote) { gMt.goldenValid = false; again = true; }
		kMtHw.unlock(kMtHw.ctx);
		if (again && n48mt::golden_take(kMtHw, gMt, true)) r |= 2u;
	}
	N48LOG("dcn: cold light: golden copies taken again from the re-created pipe: timing %s (OTG %d), mode-trial copy %s", (r & 1u) ? "yes" : "NO", otg, (r & 2u) ? "yes" : "NO");
	return r;
}
// (S3 resume) after the cold light pipe 0 scans the console surface with a restarted timing generator. The scan owner's frame
// counter extension is re-anchored (as after every OTG restart, roadmap-4k160 788) and its request record is seeded from the programmed
// address (as Acquire does), so the next present is an ordinary flip. Reports what pipe 0 shows next to what the owner believed.
// Every display register of segments 2 and 3, once in the WORKING returned-60 state right before the sleep and once after the
// resume while WindowServer presents again; the difference is the list of what the cold light + replay did not put back (0.1.44: frames
// are presented and latch after the resume, the monitor shows one flat blue).
// NOT every address of the two segments (0.1.45 did that: the read of the stretches between the display blocks stalled the
// machine during the save, IPI timeout panic 28 Nov 04:58). Only the display blocks of pipe 0's picture path, by their absolute BAR5
// dword ranges from the write allowlist table (dcn41_allow_ranges.h), and the snapshot gives up at the first slow read.
static const struct { uint32_t lo, hi; const char *name; } kS3DcnRanges[] = {
	{ 0x0000392fu, 0x00003de1u, "DCHUBBUB..CURSOR0" }, { 0x00004185u, 0x00004288u, "DPP..CM0" }, { 0x00004cfcu, 0x00004e63u, "FMT0..OPP" },
	{ 0x00004f8au, 0x000051e1u, "ODM0..OTG3" }, { 0x00009000u, 0x000091efu, "MPCC0..MPCC" }, { 0x000092b2u, 0x0000935cu, "MPC..MPC" },
	{ 0x00009453u, 0x0000970bu, "MPCC" },
};
static const uint32_t kS3DcnMax = 4096u;
static uint32_t gS3DcnSnap[2][kS3DcnMax];
static uint32_t gS3DcnCount[2];
static bool gS3DcnHave[2];
void s3DcnSnapshot(uint32_t which) {
	if (which > 1u || !gDcn.dev) return;
	const uint64_t t0 = ::now_ns();
	uint32_t n = 0, slowAt = 0; uint64_t slowNs = 0;
	for (const auto &r : kS3DcnRanges) {
		for (uint32_t a = r.lo; a <= r.hi && n < kS3DcnMax; a++) {
			const uint64_t t = ::now_ns();
			gS3DcnSnap[which][n++] = dcn_rreg(&gDcn, a);
			const uint64_t d = ::now_ns() - t;
			if (d > 200000ull) { slowAt = a; slowNs = d; break; }
		}
		if (slowAt) break;
	}
	gS3DcnCount[which] = n;
	gS3DcnHave[which] = !slowAt;
	if (slowAt) N48LOG("s3resume: dcn: snapshot %u GIVEN UP at absolute dword %#x: that read took %llu us (%u registers read)", which, slowAt, (unsigned long long)(slowNs / 1000ull), n);
	else N48LOG("s3resume: dcn: snapshot %u (%s) of %u display registers in %llu us", which, which ? "after the resume" : "before the sleep, returned 60 Hz", n, (unsigned long long)((::now_ns() - t0) / 1000ull));
}
void s3DcnDiff() {
	if (!gS3DcnHave[0] || !gS3DcnHave[1] || gS3DcnCount[0] != gS3DcnCount[1]) { N48LOG("s3resume: dcn: no difference list (snapshots %u %u)", gS3DcnHave[0] ? 1u : 0u, gS3DcnHave[1] ? 1u : 0u); return; }
	uint32_t n = 0; for (uint32_t i = 0; i < gS3DcnCount[0]; i++) if (gS3DcnSnap[0][i] != gS3DcnSnap[1][i]) n++;
	N48LOG("s3resume: dcn: %u of %u display registers differ between the working state before the sleep and the state after the resume (absolute dword:before>after; segment 2 base 0x34c0, segment 3 base 0x9000)", n, gS3DcnCount[0]);
	static char line[400]; size_t at = 0; uint32_t onLine = 0, i = 0;
	for (const auto &r : kS3DcnRanges) {
		for (uint32_t a = r.lo; a <= r.hi && i < gS3DcnCount[0]; a++, i++) {
			if (gS3DcnSnap[0][i] == gS3DcnSnap[1][i]) continue;
			at += (size_t)snprintf(line + at, sizeof line - at, " %04x:%08x>%08x", a, gS3DcnSnap[0][i], gS3DcnSnap[1][i]);
			if (++onLine == 8u) { N48LOG("s3resume: dcndiff:%s", line); at = 0; onLine = 0; line[0] = 0; }
		}
	}
	if (onLine) N48LOG("s3resume: dcndiff:%s", line);
}
// Pipe 0's DPP (format converter, scaler, colour management) and its FMT output format back to the values of the working
// 60 Hz desktop before the sleep. 0.1.46 measured the difference: the cold plan leaves DSCL0_SCL_HORZ/VERT_FILTER_SCALE_RATIO = 0
// (was 0x01000000 = 1.0) and INIT = 1.0, so the scaler stretches ONE source pixel over the whole screen: the user's flat light blue
// is exactly the top-left pixel of WindowServer's surface (ff6e96b2), the earlier black the top-left of the console. Also
// CNVC_CFG0_FORMAT_CONTROL (alpha / expansion), FMT0 clamp / dither / expansion. Only registers that differ are written, each through
// the display allowlist, and read back.
uint32_t s3DcnRestorePipe0() {
	if (!gS3DcnHave[0] || !gDcn.dev) { N48LOG("s3resume: dcn: pipe 0 restore SKIPPED: no snapshot of the working state (return before the sleep failed?)"); return 0u; }
	static const struct { uint32_t lo, hi; } kRestore[] = { { 0x00004185u, 0x00004288u }, { 0x00004cfcu + (0x183fu - 0x183cu), 0x00004cfcu + (0x1845u - 0x183cu) } };
	uint32_t written = 0, held = 0, i = 0;
	const char *savedTag = gDcn.tag; gDcn.tag = "s3dpp0";
	for (const auto &r : kS3DcnRanges) {
		for (uint32_t a = r.lo; a <= r.hi && i < gS3DcnCount[0]; a++, i++) {
			bool want = false;
			for (const auto &w : kRestore) if (a >= w.lo && a <= w.hi) want = true;
			if (!want) continue;
			const uint32_t now = dcn_rreg(&gDcn, a), before = gS3DcnSnap[0][i];
			if (now == before) continue;
			dcn_wreg(&gDcn, a, before);
			written++;
			const uint32_t back = dcn_rreg(&gDcn, a);
			if (back == before) held++;
			N48LOG("s3resume: dcn: pipe 0 restore %04x (seg2 %04x): %08x -> %08x, reads %08x", a, a - 0x34c0u, now, before, back);
		}
	}
	gDcn.tag = savedTag;
	N48LOG("s3resume: dcn: pipe 0 restore: %u register(s) written back from the working state, %u read back as written", written, held);
	return written;
}

// The main display's hardware cursor (HUBP0 CURSOR0 seg2 0x679..0x682, DPP0 CNVC cursor seg2 0xcf0..0xcff) back from the working
// state before the sleep. 0.1.58: at +5 s after the resume these read 0 (address high, size, enable), and RDNA4FB refuses a round's
// Begin unless the legacy cursor is programmed as before (address = its cursor buffer, size = its frame, CNVC mode 0x20). The cursor
// buffer itself is in VRAM (restored) at the same MC address. Controls (0x679, 0xcf1) are written after the address / size words.
uint32_t s3DcnRestoreCursor0(char *note, size_t cap) {
	if (note && cap) note[0] = 0;
	if (!gS3DcnHave[0] || !gDcn.dev) { if (note) snprintf(note, cap, "no snapshot of the working state"); return 0u; }
	static const struct { uint32_t lo, hi; } kRestore[] = { { 0x34c0u + 0x679u, 0x34c0u + 0x682u }, { 0x34c0u + 0xcf0u, 0x34c0u + 0xcffu } };
	const uint32_t ctl[2] = { 0x34c0u + 0x679u, 0x34c0u + 0xcf1u };
	uint32_t written = 0, held = 0;
	const char *savedTag = gDcn.tag; gDcn.tag = "s3cur0";
	for (unsigned pass = 0; pass < 2u; pass++) {
		uint32_t i = 0;
		for (const auto &r : kS3DcnRanges) {
			for (uint32_t a = r.lo; a <= r.hi && i < gS3DcnCount[0]; a++, i++) {
				bool want = false;
				for (const auto &w : kRestore) if (a >= w.lo && a <= w.hi) want = true;
				if (!want) continue;
				const bool isCtl = a == ctl[0] || a == ctl[1];
				if ((pass == 0u) == isCtl) continue;   // pass 0: data words, pass 1: the two controls
				// The two controls come back ENABLED (bit 0: CURSOR0_CONTROL.CURSOR_ENABLE, CNVC_CUR0_CONTROL.CUR0_ENABLE). The working
				// state before the sleep is taken right after the return to 60 Hz, with the cursor off (03010204 / a4), but RDNA4FB's cached
				// visibility (hwCursorVisible) is not updated while the 160 Hz engine holds its writers, so after the wake it still believes
				// the cursor is shown and never writes the enable again: no pointer on the 4K until macOS hides and shows it (30 Nov 15:10,
				// also at 60 Hz). macOS hiding it later still works: RDNA4FB writes the disable on the next visibility change.
				const uint32_t now = dcn_rreg(&gDcn, a), before = gS3DcnSnap[0][i] | (isCtl ? 1u : 0u);
				if (now == before) continue;
				dcn_wreg(&gDcn, a, before);
				written++;
				const uint32_t back = dcn_rreg(&gDcn, a);
				if (back == before) held++;
				N48LOG("s3resume: dcn: cursor 0 restore %04x (seg2 %04x): %08x -> %08x, reads %08x", a, a - 0x34c0u, now, before, back);
			}
		}
	}
	gDcn.tag = savedTag;
	const uint32_t lo = dcn_rreg(&gDcn, 0x34c0u + 0x67au), hi = dcn_rreg(&gDcn, 0x34c0u + 0x67bu), sz = dcn_rreg(&gDcn, 0x34c0u + 0x67cu), cm = dcn_rreg(&gDcn, 0x34c0u + 0xcf1u);
	if (note) snprintf(note, cap, "%u register(s) written, %u read back; now address %x:%08x size %08x CNVC %08x (mode bits %x, want 20)", written, held, hi, lo, sz, cm, cm & 0x10070u);
	N48LOG("s3resume: dcn: cursor 0 restore: %s", note ? note : "");
	return written;
}

// What the scan owner counts, for the minute after a resume (does WindowServer present, do the frames latch, do interrupts come?)
void s3ScanTrace(const char *when) {
	IOLock *l = scan_lock(); if (!l) return;
	IOLockLock(l);
	uint64_t cur = 0; (void)dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &cur);
	uint32_t raw = 0; (void)dcn41_otg_get_frame_count(&gDcn.d, 0u, &raw);
	const uint64_t now = ::now_ns();
	uint32_t px[3] = { 0, 0, 0 };
	if (gDcn.dev && cur >= gDcn.dev->vramMcBase && (cur - gDcn.dev->vramMcBase) + 3840ull * 2160ull * 4ull <= gDcn.dev->bar0Size) {
		const uint64_t o = cur - gDcn.dev->vramMcBase, mid = 3840ull * 4ull * 1080ull + 1920ull * 4ull;
		px[0] = amdgpu::RBAR0_32(*gDcn.dev, o + 64u); px[1] = amdgpu::RBAR0_32(*gDcn.dev, o + mid); px[2] = amdgpu::RBAR0_32(*gDcn.dev, o + 40ull * 3840ull * 4ull + 3000ull * 4ull);
	}
	N48LOG("s3resume: scan trace [%s]: pixels of the surface on pipe 0: top-left %08x centre %08x menu-bar right %08x; plane format last %u, slots %u %u %u",
	       when, px[0], px[1], px[2], (unsigned)gScanFmtLast, (unsigned)gScanSlotFmt[0], (unsigned)gScanSlotFmt[1], (unsigned)gScanSlotFmt[2]);
	N48LOG("s3resume: scan trace [%s]: CNVC_CFG0_FORMAT_CONTROL %08x, HUBP0_DCHUBP_CNTL %08x, HUBP1_DCHUBP_CNTL %08x, DOMAIN16_PG_STATUS %08x",
	       when, dcn_rreg(&gDcn, gDcn.seg[2] + 0xcd0u), dcn_rreg(&gDcn, gDcn.seg[2] + 0x5f4u), dcn_rreg(&gDcn, gDcn.seg[2] + 0x6d0u), dcn_rreg(&gDcn, gDcn.seg[2] + 0x8au));
	N48LOG("s3resume: scan trace [%s]: present calls %llu, not taken by reason 1..10: %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu; hold held %u faulted %u reserved %u returned %u",
	       when, (unsigned long long)gScanPresentCalls, (unsigned long long)gScanWhy[1], (unsigned long long)gScanWhy[2], (unsigned long long)gScanWhy[3], (unsigned long long)gScanWhy[4], (unsigned long long)gScanWhy[5],
	       (unsigned long long)gScanWhy[6], (unsigned long long)gScanWhy[7], (unsigned long long)gScanWhy[8], (unsigned long long)gScanWhy[9], (unsigned long long)gScanWhy[10],
	       (unsigned)gScan.dpHold.held, (unsigned)gScan.dpHold.faulted, (unsigned)gScan.dpHold.reserved, (unsigned)gScan.dpHold.returned);
	N48LOG("s3resume: scan trace [%s]: acquired %u pair %u; presents %llu vupdates %llu latches irq %llu poll %llu refused %llu; last scanout call %llu ms ago; interrupt entries %llu; pipe 0 at %#llx, OTG0 frame %u",
	       when, gScan.acquired ? 1u : 0u, gScan.dpPair.live ? 1u : 0u, (unsigned long long)gScan.presentSeq, (unsigned long long)gScan.vupdates,
	       (unsigned long long)gScan.latchIrq, (unsigned long long)gScan.latchPoll, (unsigned long long)gScan.refused,
	       (unsigned long long)(now >= gScan.lastActivityNs ? (now - gScan.lastActivityNs) / 1000000ull : 0ull),
	       (unsigned long long)gDcn.dceEntries, (unsigned long long)cur, raw);
	IOLockUnlock(l);
}
uint32_t s3ScanReplay(char *note, size_t cap, bool flipLast) {
	(void)s3DcnRestorePipe0();
	IOLock *l = scan_lock();
	if (!l) { if (note) snprintf(note, cap, "no scan lock"); return 1u; }
	// (test of this stage) is there LIGHT on the monitor after the cold light at all? Eight colour bars, 400 rows high, written by
	// the CPU into the middle of the surface pipe 0 shows now (the firmware's console, all black so far) and left there for 4 s before the
	// flip below. Bars seen = link, stream and plane work and only the content was missing; no bars = the output itself is dark.
	if (gDcn.dev) {
		uint64_t c = 0;
		if (!dpMainForeign() &&      // The bars assume the reference monitor's 3840-pixel rows
		    dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &c) == DCN41_OK && c >= gDcn.dev->vramMcBase &&
		    (c - gDcn.dev->vramMcBase) + 3840ull * 2160ull * 4ull <= gDcn.dev->bar0Size) {
			static const uint32_t kBars[8] = { 0xffffffffu, 0xffffff00u, 0xff00ffffu, 0xff00ff00u, 0xffff00ffu, 0xffff0000u, 0xff0000ffu, 0xff404040u };
			const uint64_t off = c - gDcn.dev->vramMcBase;
			for (uint32_t y = 880u; y < 1280u; y++) {
				const uint64_t row = off + (uint64_t)y * 3840ull * 4ull;
				for (uint32_t x = 0; x < 3840u; x++) amdgpu::WBAR0_32(*gDcn.dev, row + (uint64_t)x * 4ull, kBars[x / 480u]);
			}
			const uint32_t back = amdgpu::RBAR0_32(*gDcn.dev, off + 1080ull * 3840ull * 4ull + 100ull * 4ull);
			N48LOG("s3resume: scan: TEST PATTERN: 8 colour bars in rows 880..1279 of the surface on pipe 0 (%#llx), reads back 0x%08x; %s", (unsigned long long)c, back,
			       flipLast ? "shown for 2 s, then the desktop's surface" : "LEFT ON (the return before the sleep failed: nobody presents on this pipe)");
			if (flipLast) IOSleep(2000);
		} else N48LOG("s3resume: scan: test pattern not drawn (pipe 0 surface %#llx not readable or outside BAR0)", (unsigned long long)c);
	}
	IOLockLock(l);
	ScanGeom g {}; scan_read_geom(&g);
	uint64_t cur = 0; const bool rd = dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &cur) == DCN41_OK;
	uint32_t raw = 0; const bool fc = dcn41_otg_get_frame_count(&gDcn.d, 0u, &raw) == DCN41_OK;
	if (fc) (void)n48scan::fc_rebase(gScan.fc, raw);
	const uint64_t believed = gDcn.d.hubp_request_addr[0]; const bool valid = gDcn.d.hubp_request_valid[0];
	if (rd && cur) { gDcn.d.hubp_request_addr[0] = cur; gDcn.d.hubp_request_valid[0] = 1; }
	// The scan owner's interrupt source again. Acquire enabled VUPDATE_NO_LOCK on OTG0 (the latch witness and the frame clock
	// WindowServer's presents are paced by); that enable is a display register, gone with the sleep, and the cold light replays the
	// firmware's plan, which has no interrupt in it (0.1.43: the picture of the last frame stood, no new frame ever followed it).
	if (gScan.acquired && gDcn.srcEnabled) {
		struct dcn41_irq on { (uint8_t)gDcn.srcKind, (uint8_t)gDcn.srcInst };
		const char *savedTag = gDcn.tag; gDcn.tag = "s3irq";
		const int irqRc = dcn41_irq_set(&gDcn.d, on, true);
		gDcn.tag = savedTag;
		N48LOG("s3resume: scan: interrupt source kind %u on OTG%u enabled again: rc %d (interrupt entries so far %llu, vupdates %llu)",
		       (unsigned)on.kind, (unsigned)on.inst, irqRc, (unsigned long long)gDcn.dceEntries, (unsigned long long)gScan.vupdates);
	} else N48LOG("s3resume: scan: no interrupt source to enable again (acquired %u, source enabled %u)", gScan.acquired ? 1u : 0u, gDcn.srcEnabled ? 1u : 0u);
	// The picture of the last present before the sleep instead of the (empty) console: the surface the owner had asked for is in
	// the restored video memory, has the cold light's geometry (3840 x 2160, pitch 3840) and lies in the flip window. One ordinary flip.
	int flipRc = -1;
	if (flipLast && rd && valid && believed != 0ull && believed != cur && believed >= gDcn.d.scanout_lo && believed < gDcn.d.scanout_hi &&
	    g.w == 3840u && g.h == 2160u && g.pitchPx == 3840u) {
		const char *savedTag = gDcn.tag; gDcn.tag = "s3resume";
		flipRc = dcn41_hubp_program_flip(&gDcn.d, 0u, believed, 0u, false, false);
		gDcn.tag = savedTag;
		N48LOG("s3resume: scan: pipe 0 flipped to the last surface before the sleep %#llx: rc %d", (unsigned long long)believed, flipRc);
	}
	const bool acquired = gScan.acquired, pair = gScan.dpPair.live;
	IOLockUnlock(l);
	if (flipRc == 0) {      // Did the flip land, and is there a picture in that surface? (three pixels each of the console and the surface)
		IOSleep(50);
		uint64_t now = 0, early = 0; bool pend = true;
		(void)dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &now);
		(void)dcn41_hubp_is_flip_pending(&gDcn.d, 0u, &pend, &early);
		uint32_t px[6] = { 0, 0, 0, 0, 0, 0 };
		if (gDcn.dev) {
			const uint64_t c0 = cur - gDcn.dev->vramMcBase, s0 = believed - gDcn.dev->vramMcBase, mid = 3840ull * 4ull * 1080ull + 1920ull * 4ull;
			if (s0 + 3840ull * 2160ull * 4ull <= gDcn.dev->bar0Size && c0 + 3840ull * 2160ull * 4ull <= gDcn.dev->bar0Size) {
				px[0] = amdgpu::RBAR0_32(*gDcn.dev, c0 + 64u); px[1] = amdgpu::RBAR0_32(*gDcn.dev, c0 + mid); px[2] = amdgpu::RBAR0_32(*gDcn.dev, c0 + mid * 2u - 64u);
				px[3] = amdgpu::RBAR0_32(*gDcn.dev, s0 + 64u); px[4] = amdgpu::RBAR0_32(*gDcn.dev, s0 + mid); px[5] = amdgpu::RBAR0_32(*gDcn.dev, s0 + mid * 2u - 64u);
			}
		}
		N48LOG("s3resume: scan: 50 ms after the flip: programmed %#llx, in use %#llx, pending %u; pixels console %08x %08x %08x, surface %08x %08x %08x",
		       (unsigned long long)now, (unsigned long long)early, pend ? 1u : 0u, px[0], px[1], px[2], px[3], px[4], px[5]);
	}
	if (note) snprintf(note, cap, "pipe 0 shows %#llx (%ux%u, pitch %u px, %u-bit, read %u); the scan owner (acquired %u, pair live %u) had asked for %#llx (valid %u); frame counter %s (raw %u)",
	                   (unsigned long long)cur, g.w, g.h, g.pitchPx, g.fmt, rd ? 1u : 0u, acquired ? 1u : 0u, pair ? 1u : 0u, (unsigned long long)believed, valid ? 1u : 0u, fc ? "re-anchored" : "NOT read", raw);
	N48LOG("s3resume: scan: pipe 0 shows %#llx (%ux%u, pitch %u px, %u-bit); owner acquired %u, pair live %u, last request %#llx (valid %u); frame counter %s (raw %u)",
	       (unsigned long long)cur, g.w, g.h, g.pitchPx, g.fmt, acquired ? 1u : 0u, pair ? 1u : 0u, (unsigned long long)believed, valid ? 1u : 0u, fc ? "re-anchored" : "NOT read", raw);
	return rd && fc ? 0u : 2u;
}

// `dcnmode 0` on a native boot: end a running trial (it restores and answers ABORT), then put every register of the golden set that differs back. True when it acted (a golden copy exists).
static bool mt_emergency_restore(const char *why) {
	if (amdgpu::native_s1b_state().gate != n48native::kGateOn || !mt_ensure_lock() || !gDcn.armed) return false;
	n48mt::request_abort(kMtHw, gMt);
	n48mt::hold_abort_scan(kMtHw, gMt);    // A running hold's scanout plane goes back FIRST (no lock held here)
	const bool idle = n48mt::wait_idle(kMtHw, gMt, 20000u, 50u);
	if (!gMt.everWrote) {                  // 0.0.605 review: no trial ever wrote anything this boot, so there is nothing of ours to put back (as mt_shutdown)
		// But a hold raised by a trial that died before its first write is still HELD: nothing was written, the display is at 60 Hz, so it comes off after 3 s of the 60 Hz rate reads back.
		uint32_t prc0 = 0u;
		const bool healthy0 = n48mt::health_now(kMtHw, &prc0);
		const uint32_t rel0 = n48mt::emergency_release(kMtHw, gMt, mt_timing(), idle, 0u, healthy0, 3000u);
		if (rel0 != n48dal::kRlNotHeld) N48LOG("mode-trial: %s: clock hold release (nothing written) -> %u; hold state %s", why, rel0, n48dal::hold_state_name(amdgpu::dal_hold_state()));
		return false;
	}
	n48mt::Recover rc {};
	n48mt::emergency_recover(kMtHw, gMt, &rc);   // The golden restore, then the DP1 resync when the display back end is unhealthy
	N48LOG("mode-trial: %s: full golden restore - %s, %u register(s) written, %u still differ, trial %s", why, rc.have ? "copy present" : "NO COPY (nothing touched)", rc.restored, rc.bad, idle ? "idle" : "STILL RUNNING");
	// (P4 caller `dcnmode 0`) a clock hold a dead trial left HELD is released after the golden restore + resync VERIFIED, including 3 s of the 60 Hz rate. A restore that did not verify never releases.
	if (rc.have) {
		const uint32_t rel = n48mt::emergency_release(kMtHw, gMt, mt_timing(), idle, rc.bad, rc.healthyAfter, 3000u);
		if (rel != n48dal::kRlNotHeld) N48LOG("mode-trial: %s: clock hold release -> %u (%s); hold state %s", why, rel, rel == n48dal::kRlOk ? "released" : rel == n48dal::kRlBadRestore ? "NOT released: the restore did not verify" : "FAILED", n48dal::hold_state_name(amdgpu::dal_hold_state()));
	}
	if (rc.have) N48LOG("mode-trial: %s: display back end %s before; resync %s (rc %u); %s after, DIO_ERROR_COUNT growth %u since", why, rc.healthyBefore ? "healthy" : "UNHEALTHY", rc.resynced ? "ran" : "not needed", rc.rc, rc.healthyAfter ? "healthy" : "STILL UNHEALTHY", rc.dioGrowth);
	return rc.have;
}

// The selector body (n1c_mode_trial). Success unless the arguments are malformed; the verdict is inside *o.
uint32_t modeTrial(uint64_t row, uint64_t dwellMs, uint64_t flags, struct n48n_mode_result *o) {
	n48hdmilease::Admission hdmiAdmission(gHdmiLease);
	if (!hdmiAdmission) { if(o)n48mt::detail::zero(o); return n48scan::kBusy; }
	if (o == nullptr || !mt_ensure_lock()) return n48scan::kNoResources;
	n48mt::run_trial(kMtHw, gMt, mt_timing(), row > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)row, dwellMs > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)dwellMs, flags > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)flags, o);
	N48LOG("mode-trial: row %u dwell %u ms -> %s (verdict %u, deny %u, flags %#x): wrote %u, skipped %u; watchdog %u; latched %u",
	       o->row, o->dwell_req_ms, o->verdict == N48N_MODE_V_PASS ? "PASS" : o->verdict == N48N_MODE_V_DENIED ? "DENIED" : "FAILED", o->verdict, o->deny, o->flags, o->nwrite, o->nskip, o->wd_fired, o->latched);
	N48LOG("mode-trial: OTG %u -> %u mHz (expected %u), after %u mHz; DIO fifo %u -> %u count %u -> %u; registers still differing %u",
	       o->rate_before_mhz, o->rate_trial_mhz, o->rate_expect_mhz, o->rate_after_mhz, o->fifo_before, o->fifo_after, o->errcnt_before, o->errcnt_after, o->mismatch);
	N48LOG("mode-trial: underflow HUBP %#x/%#x/%#x OPTC %#x/%#x/%#x (before/settle/after), max status %u timeout %u, %u samples, %u clears, first at %u ms",
	       o->ext.uf_hubp_before, o->ext.uf_hubp_settle, o->ext.uf_hubp_after, o->ext.uf_optc_before, o->ext.uf_optc_settle, o->ext.uf_optc_after, o->ext.uf_hubp_max, o->ext.uf_timeout_max, o->ext.uf_samples, o->ext.uf_clears, o->ext.uf_first_ms);
	N48LOG("mode-trial: resync runs %u attempts %u rc %u/%u blank %u us unblank %u us DIO growth %u restore rc %u / %u; lock rc %u wait %u us pending %#x vert max %u db %#x/%#x/%#x drr %u/%u/%u",
	       o->ext.rs_runs, o->ext.rs_attempts, o->ext.rs_rc_first, o->ext.rs_rc_last, o->ext.rs_blank_us, o->ext.rs_unblank_us, o->ext.rs_dio_errs, o->ext.rs_restore_rc, o->ext.rs_restore_dio_errs,
	       o->ext.lk_rc, o->ext.lk_wait_us, o->ext.lk_pending_seen, o->ext.lk_vert_max, o->ext.lk_db_before, o->ext.lk_db_during, o->ext.lk_db_after, o->ext.lk_drr_before, o->ext.lk_drr_during, o->ext.lk_drr_after);
	if (o->row == N48N_MODE_ROW_120 || o->ext.hold_state != 0u || o->ext.hold_pre != 0u)
		N48LOG("mode-trial: clock hold %s: raise rc %u (pre %u) in %u ms, DFS %u/%u kHz; release rc %u in %u ms, DFS %u/%u kHz; %u DAL msgs; sampled %u (lost %u), lowest %u/%u kHz; flags %#x",
		       n48dal::hold_state_name(o->ext.hold_state), o->ext.hold_rc, o->ext.hold_pre, o->ext.hold_raise_ms, o->ext.hold_khz_raised[0], o->ext.hold_khz_raised[1], o->ext.hold_rel_rc, o->ext.hold_release_ms,
		       o->ext.hold_khz_released[0], o->ext.hold_khz_released[1], o->ext.hold_msgs, o->ext.hold_samples, o->ext.hold_lost, o->ext.hold_dfs_min[0], o->ext.hold_dfs_min[1], o->ext.hold_flags);
	return n48scan::kOk;
}

bool modeTrialBusy() { return __atomic_load_n(&gMt.busy, __ATOMIC_SEQ_CST) != 0u; }

// ---- 0.0.609: the HELD mode (row 120): the launcher, the runner thread, the release and the session hook -----------------------------------------------------------------------------------------
// The whole trial runs on ONE kernel thread (mt_hold_runner) with a HoldCfg; the selector's caller only starts it and waits for the entry snapshot (or the end, when the trial was denied or failed). Nothing here
// takes a lock but through mt_lock / mt_unlock (the copies of the result buffers); the waits are IOSleep with nothing held.
static n48mt::HoldCfg gMtHoldCfg { 0u, 0u };
static void mt_hold_runner(void *, wait_result_t) {
	const n48mt::HoldCfg cfg = gMtHoldCfg;
	// The runner owns its own admission across all sleeps and restoration.
	// If closure raced launch, finish the launch bookkeeping without any trial.
	n48hdmilease::Admission hdmiAdmission(gHdmiLease);
	if (!hdmiAdmission) {
		n48mt::detail::zero(&gMt.heldFinal);
		n48mt::detail::deny(kMtHw,gMt,&gMt.heldFinal,N48N_MODE_D_BUSY);
		n48mt::hold_runner_done(gMt);
		__atomic_fetch_sub(&gMtHoldAlive,1u,__ATOMIC_RELEASE);
		return;
	}
	n48mt::run_trial(kMtHw, gMt, mt_timing(), N48N_MODE_ROW_120, cfg.maxMs, 0u, &gMt.heldFinal, &cfg);
	N48LOG("mode-hold: ENDED verdict %u (end %u, flags %#x, hold_flags %#x): held %u ms, %u register(s) still differ, latched %u", gMt.heldFinal.verdict, gMt.heldFinal.hold_end, gMt.heldFinal.flags, gMt.heldFinal.hold_flags,
	       gMt.heldFinal.dwell_done_ms, gMt.heldFinal.mismatch, gMt.heldFinal.latched);
	n48mt::hold_runner_done(gMt);                                   // the result buffer is final; the hold slot is free
	__atomic_fetch_sub(&gMtHoldAlive, 1u, __ATOMIC_RELEASE);        // the thread touches nothing of ours after this
}
static void mt_result_denied(struct n48n_mode_result *o, uint32_t why) {
	n48mt::detail::zero(o);
	o->row = N48N_MODE_ROW_120;
	n48mt::detail::deny(kMtHw, gMt, o, why);
}
static void mt_copy_result(struct n48n_mode_result *o, const struct n48n_mode_result &src) { mt_lock(nullptr); *o = src; mt_unlock(nullptr); }
uint32_t modeHold(uint32_t sess, uint64_t maxMs, uint64_t flags, struct n48n_mode_result *o) {
	n48hdmilease::Admission hdmiAdmission(gHdmiLease);
	if (!hdmiAdmission) { if(o)n48mt::detail::zero(o); return n48scan::kBusy; }
	if (o == nullptr || !mt_ensure_lock()) return n48scan::kNoResources;
	const uint64_t want = maxMs == 0ull ? (uint64_t)N48N_MODE_DEFAULT_HOLD_MS : maxMs;
	const n48mt::HoldCfg cfg { want > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)want, flags > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)flags };
	if (!n48mt::hold_cfg_ok(cfg)) { mt_result_denied(o, N48N_MODE_D_BAD_DWELL); return n48scan::kOk; }
	if (!n48mt::hold_launch_claim(gMt)) { mt_result_denied(o, N48N_MODE_D_BUSY); return n48scan::kOk; }   // one hold at a time, from the claim until its runner is done
	n48mt::hold_launch_prepare(gMt, sess, cfg);
	gMtHoldCfg = cfg;
	__atomic_fetch_add(&gMtHoldAlive, 1u, __ATOMIC_ACQ_REL);
	thread_t th = nullptr;
	const kern_return_t kr = kernel_thread_start(&mt_hold_runner, nullptr, &th);
	if (kr != KERN_SUCCESS) {
		__atomic_fetch_sub(&gMtHoldAlive, 1u, __ATOMIC_ACQ_REL);
		n48mt::hold_runner_done(gMt);
		N48LOG("mode-hold: the hold thread did not start (kr %#x)", kr);
		mt_result_denied(o, N48N_MODE_D_WATCHDOG);
		return n48scan::kOk;
	}
	thread_deallocate(th);
	N48LOG("mode-hold: STARTED by session %u: max %u ms, flags %#x (HANDOFF %d)", sess, cfg.maxMs, cfg.flags, (cfg.flags & N48N_HOLD_F_HANDOFF) != 0u ? 1 : 0);
	// Wait (bounded, ~90 s: the pre-hold phases take ~12 s) for the hold to be UP or for the trial to have ended without one.
	for (uint32_t i = 0; i < 9000u; i++) {
		if (n48mt::ld(gMt.held) != 0u) { mt_copy_result(o, gMt.heldEntry); return n48scan::kOk; }
		if (n48mt::ld(gMt.runnerDone) != 0u) { mt_copy_result(o, gMt.heldFinal); return n48scan::kOk; }
		/*nolock*/ IOSleep(10);
	}
	N48LOG("mode-hold: the hold neither entered nor ended in 90 s (it continues on its own; the watchdog bounds it)");
	return n48scan::kBusy;
}
// ModeRelease: end a running hold (unless QUERY), wait for the whole end sequence, hand back the FINAL result; DENIED (not held) when no hold ever ran this boot.
uint32_t modeRelease(uint64_t flags, struct n48n_mode_result *o) {
	if (o == nullptr || !mt_ensure_lock()) return n48scan::kNoResources;
	if ((flags & ~(uint64_t)N48N_REL_F_MASK) != 0ull) return n48scan::kBadArg;
	const bool query = (flags & N48N_REL_F_QUERY) != 0ull;
	if (n48mt::ld(gMt.held) != 0u && query) { mt_copy_result(o, gMt.heldEntry); return n48scan::kOk; }
	if (n48mt::ld(gMt.launching) == 0u) {                            // no hold is running: the last one's final result, if there was one
		if (gMt.heldFinal.verdict == 0u) { mt_result_denied(o, N48N_MODE_D_NOT_HELD); return n48scan::kOk; }
		mt_copy_result(o, gMt.heldFinal);
		return n48scan::kOk;
	}
	if (query) { mt_result_denied(o, N48N_MODE_D_NOT_HELD); return n48scan::kOk; }   // a hold is starting but is not up yet
	if (n48mt::hold_request_release(gMt)) N48LOG("mode-hold: RELEASE requested");
	for (uint32_t i = 0; i < 4000u; i++) {                           // the end sequence is ~10 s at the worst
		if (n48mt::ld(gMt.runnerDone) != 0u && n48mt::ld(gMt.launching) == 0u) { mt_copy_result(o, gMt.heldFinal); return n48scan::kOk; }
		/*nolock*/ IOSleep(10);
	}
	return n48scan::kBusy;
}
// The native client's close (n1c_close, AFTER its scanout plane was put back, under the client lock): atomic words only.
void modeHoldSessionClosed(uint32_t sess) { n48mt::hold_session_closed(kMtHw, gMt, sess); }
bool modeHoldActive() { return n48mt::ld(gMt.launching) != 0u || n48mt::ld(gMt.held) != 0u; }

// Kext stop: end a running trial (restore + ABORT), put the golden set back, wait (bounded) for the watchdog threads. Called first thing in scanShutdown, before the registers are unmapped.
static void mt_shutdown() {
	if (gMtLock == nullptr) return;
	n48mt::request_abort(kMtHw, gMt);
	n48mt::hold_abort_scan(kMtHw, gMt);    // As in mt_emergency_restore
	const bool idle = n48mt::wait_idle(kMtHw, gMt, 20000u, 50u);
	if (gMt.everWrote) {
		uint32_t restored = 0; bool have = false;
		const uint32_t bad = n48mt::restore_from_golden(kMtHw, gMt, &restored, &have);
		// (P4 caller: the kext stop) after a VERIFIED golden restore (registers equal and the back end healthy) a clock hold still HELD is released; otherwise it stays (STUCK).
		uint32_t prc = 0u;
		const bool healthy = n48mt::health_now(kMtHw, &prc);
		if (have) (void)n48mt::emergency_release(kMtHw, gMt, mt_timing(), idle, bad, healthy, 0u);
	}
	for (uint32_t i = 0; i < 2000u && (__atomic_load_n(&gMtWdAlive, __ATOMIC_ACQUIRE) != 0u || __atomic_load_n(&gMtHoldAlive, __ATOMIC_ACQUIRE) != 0u); i++) /*nolock*/ IOSleep(1);
	if (__atomic_load_n(&gMtWdAlive, __ATOMIC_ACQUIRE) != 0u) N48LOG("mode-trial: kext stop: a watchdog thread is still alive after 2 s");
	if (__atomic_load_n(&gMtHoldAlive, __ATOMIC_ACQUIRE) != 0u) N48LOG("mode-trial: kext stop: a hold thread is still alive after 2 s");
}

// Kext stop: restore the console (idempotent) and wait, bounded at 2 s, for every watchdog thread to finish before the caller unmaps the registers.
void dp2HotplugStop();   // navi48_dp2_hotplug.inc
void scanShutdown() {
	dp2HotplugStop();        // 866: the watcher thread ends before anything is unmapped
	bool dpHeld = false;
	if (gScan.lock) {
		IOLockLock(gScan.lock); dpHeld = n48dpscan::blocks_stop(gScan.dpHold);
		if (dpHeld) { n48dpscan::fault(gScan.dpHold, n48dpscan::Shutdown); gScan.restoreFailed = true; }
		IOLockUnlock(gScan.lock);
	}
	if (!dpHeld) mt_shutdown();                           // The mode trial ends and the golden set is put back first (before the scan-lock early return: a trial needs no scan lock)
	scanXShutdown();                        // (M6 Stage 1b) instance 2's A is restored (and its watchdog waited for) before the registers go away; inert when the latches are OFF
	if (gScan.lock == nullptr) return;
	uint64_t r[2] = { 1, 0 };
	(void)scan_restore("kext stop", true, 0u, r);
	for (uint32_t i = 0; i < 2000u && __atomic_load_n(&gScan.watchdogAlive, __ATOMIC_ACQUIRE) != 0u; i++) /*nolock*/ IOSleep(1);
	if (__atomic_load_n(&gScan.watchdogAlive, __ATOMIC_ACQUIRE) != 0u) N48LOG("n48scan: kext stop: a watchdog thread is still alive after 2 s");
}
