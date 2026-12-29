// The VRR decision for every DisplayPort monitor, on its own 500 ms tick (the DP-want tick runs only for the qualified monitor's
// rate rounds and may end for a boot). Included inside n48dcn after the second display's and the foreign monitor's engines, whose state it
// reads; the hardware steps are navi48_vrr.inc's.
//   OTG0, the main display, whichever monitor it is: macOS's answer comes from RDNA4FB (Navi48DpVrr.h). The qualified monitor's link must be
//     live at the Variable mode's rate (as in 0.1.148); a foreign monitor's OTG0 must scan the Variable mode's row (n48mainrates, gMain).
//   OTG1, the second DisplayPort display: macOS's answer comes from this kext's own display nub (a Variable row of its mode list, recorded
//     at set_mode: dp2VrrWant); its DisplayPort link must be live at the row's rate, never the HDMI row or the HdmiC display.
// The monitor must announce Adaptive-Sync itself (DPCD 0x007 bit 6) before anything is programmed; the range's bottom is its EDID's.
// Each look runs under gVrrProg and first checks that no display operation holds the display (see vrrOpBegin).
namespace {
thread_call_t gVrrCall = nullptr;
IOLock *gVrrLookLock = nullptr;      // one user of the gVrrProg bracket at a time: the tick, or a DDC phase of the second display (navi48_dp2_i2c.inc)
volatile uint32_t gVrrClosing = 0, gVrrArmed = 0;
volatile uint32_t gVrr2Want = 0, gVrr2MinHz = 0, gVrr2Rate = 0, gVrr2Changes = 0;   // set by the nub (dp2VrrWant)
uint64_t gVrrLooks = 0, gVrrBusyLooks = 0;
// No display operation holds the display or one of the engines (read after gVrrProg is raised: the Dekker pair of vrrOpBegin)
bool vrrQuiet() {
	return __atomic_load_n(&gDpLtBusy, __ATOMIC_SEQ_CST) == 0u && __atomic_load_n(&dp2e::gBusy, __ATOMIC_SEQ_CST) == 0u &&
	       __atomic_load_n(&gMainBusy, __ATOMIC_SEQ_CST) == 0u && !__atomic_load_n(&gMt.busy, __ATOMIC_SEQ_CST);
}
void vrrLookMain() {
	gVrrP[0].auxDelta = n48dp2::regs(1u).kAuxDelta;   // virtual connector 1 = the main display (the accessors exchange it on such a board)
	n48dpvrr::State s{}; const bool have = dpVrrQuery(&s);
	const bool foreign = dpMainForeign();
	const char *who = foreign ? "main display (a foreign monitor)" : "main display";
	if (!have || s.wanted != 1u) { vrrPermTick(0u, false, 0u, 0u, true, have ? "macOS runs a fixed mode" : "RDNA4FB offers no Variable mode", who); return; }
	n48dphdr::State h{};
	if (!vrrWithHdr() && dpHdrQuery(&h) && h.wanted == 1u) { vrrPermTick(0u, false, 0u, 0u, true, kVrrHdrWhy, who); return; }
	const uint32_t mhz = n48dpvrr::milli(s);
	const char *why = nullptr;
	if (__atomic_load_n(&gDpWantS3Hold, __ATOMIC_ACQUIRE)) why = "the system sleeps";
	else if (::now_ns() < __atomic_load_n(&gHdrHoldUntil, __ATOMIC_ACQUIRE)) why = "the hold after a link change";
	else if (!foreign) {
		const auto link = dpWantLink();
		const uint32_t liveHz = link == n48dpwant::Link::Live160 ? 160u : link == n48dpwant::Link::Live144 ? 144u : link == n48dpwant::Link::Live120 ? 120u : 0u;
		const bool bootPending = __atomic_load_n(&gDpBootArmed, __ATOMIC_ACQUIRE) && !gDpBootDone;
		if (s.rateId != 0u) why = "a foreign monitor's mode, but the qualified monitor is on";
		else if (bootPending || __atomic_load_n(&gDp160Operation, __ATOMIC_ACQUIRE) == 1u) why = "a rate transition runs or may start";
		else if (!liveHz) why = "the link is not live at a high rate";
		else if (liveHz * 1000u != mhz) why = "the link runs another rate than the Variable mode";
	} else if (dp4kActive()) {
		const bool bootPending = __atomic_load_n(&gDpBootArmed, __ATOMIC_ACQUIRE) && !gDpBootDone;
		const uint32_t liveId = dp4kLiveRateId();
		if (bootPending || __atomic_load_n(&gDp160Operation, __ATOMIC_ACQUIRE) == 1u) why = "a rate transition runs or may start";
		else if (!__atomic_load_n(&gDpLiveHz, __ATOMIC_ACQUIRE) || s.rateId < 2u || s.rateId != liveId) why = "the link is not live at the Variable mode's rate";
	} else {
		if (!gMain.ready) why = "the foreign monitor's rates are not ready";
		else if (s.rateId == 0u || gMain.rate != s.rateId) why = "OTG0 does not scan the Variable mode's row yet";
		else if (mainRateBusy()) why = "a rate change runs";
	}
	vrrPermTick(0u, true, s.minHz, mhz, why == nullptr, why, who);
}
void vrrLookDp2() {
	const char *who = "second DisplayPort display";
	const bool up = dp2e::gUp != 0u && dp2e::gLinkLive != 0u && !dp2e::gHdmiLive && !__atomic_load_n(&dp2e::gHdmic, __ATOMIC_ACQUIRE);
	if (up) gVrrP[1].auxDelta = dp2e::R.kAuxDelta; else gVrrP[1].msaSet = 0u;     // no link: the sink is gone or retrained (its 0x107 is new)
	const uint32_t want = __atomic_load_n(&gVrr2Want, __ATOMIC_ACQUIRE), rate = __atomic_load_n(&gVrr2Rate, __ATOMIC_ACQUIRE);
	const uint32_t minHz = __atomic_load_n(&gVrr2MinHz, __ATOMIC_ACQUIRE);
	if (!want) { vrrPermTick(1u, false, 0u, 0u, up && !dp2RateBusy(), up ? "macOS runs a fixed mode" : "no DisplayPort monitor on the second link", who); return; }
	if (!vrrWithHdr() && dp2HdrWanted()) { vrrPermTick(1u, false, 0u, 0u, up && !dp2RateBusy(), kVrrHdrWhy, who); return; }
	const n48dp2r::Mode *m = up ? n48dp2r::find(dp2e::gModes, rate) : nullptr;
	const uint32_t mhz = m ? m->t.refreshMilliHz() : 0u;
	const char *why = nullptr;
	if (!up) why = "the second link is not up (or runs HDMI)";
	else if (__atomic_load_n(&gDpWantS3Hold, __ATOMIC_ACQUIRE)) why = "the system sleeps";
	else if (dp2RateBusy()) why = "a rate change runs";
	else if (dp2e::gRateMode != rate || !m || !mhz) why = "OTG1 does not scan the Variable mode's rate yet";
	vrrPermTick(1u, true, minHz, mhz, why == nullptr, why, who);
}
// HDR switched on while a video plays: the video engine keeps the display operation lock through its whole bracket, so no look above runs until it ends, and HDR
// and a variable range flickered together that long. Only the OFF: four OTG registers under the scan lock, no AUX and no link step. The sink's MSA bit goes back,
// and after HDR the range comes back, at the first quiet look.
void vrrHdrInsideVideoHold() {
	if (vrrWithHdr()) return;
	n48dphdr::State h{};
	const bool hdr[kVrrPipes] = { dpHdrQuery(&h) && h.wanted == 1u, dp2HdrWanted() };
	for (uint32_t p = 0; p < kVrrPipes; ++p) {
		VrrState &v = gVrrP[p];
		if (!hdr[p] || !v.perm || !__atomic_load_n(&v.on, __ATOMIC_ACQUIRE) || !gScan.lock) continue;
		IOLockLock(gScan.lock);
		if (v.on) { vrr_off_locked(p, "HDR is on (a video plays)"); v.permOffs++; }
		IOLockUnlock(gScan.lock);
		vrrPublish(p, kVrrHdrWhy);
	}
}
void audioLook();      // navi48_audio_path.inc
void vrrTick(thread_call_param_t, thread_call_param_t) {
	if (__atomic_load_n(&gVrrClosing, __ATOMIC_ACQUIRE)) return;
	if (gDcn.dev && gDcn.armed && amdgpu::native_s1b_state().gate == n48native::kGateOn) {
		IOLockLock(gVrrLookLock);
		__atomic_store_n(&gVrrProg, 1u, __ATOMIC_SEQ_CST);
		if (vrrQuiet()) { ++gVrrLooks; vrrLookMain(); vrrLookDp2(); hdr2Look(); audioLook(); }   // Hdr2Look = the second display's HDR packet; audioLook = the sound of a DisplayPort monitor
		else { ++gVrrBusyLooks;    // an operation holds the display: it turns the ranges off itself; next look
			if (hdr2InsideVideoHold()) { vrrHdrInsideVideoHold(); hdr2Look(); } }   // The holder is the video engine: the second display's HDR packet still follows macOS
		__atomic_store_n(&gVrrProg, 0u, __ATOMIC_SEQ_CST);
		IOLockUnlock(gVrrLookLock);
		// HDR on a foreign main monitor. The DP-want tick (the qualified monitor's) may end for a boot; this one never does. Outside the
		// VRR bracket: the HDR look takes the display operation lock itself and decides "stable" from the foreign rate engine's state.
		// Also when the DP-want tick was never armed for this boot (three displays: no rate round; the rates switched off): without it nobody
		// looked at the main display's HDR wish at all (no packet on, none off). The link is the boot link there, which the look counts as stable.
		if (((dpMainForeign() && !dp4kActive()) || !__atomic_load_n(&gDpWantArmed, __ATOMIC_ACQUIRE)) && !__atomic_load_n(&gDpWantS3Hold, __ATOMIC_ACQUIRE)) dpHdrTick(false);
	}
	if (__atomic_load_n(&gVrrClosing, __ATOMIC_ACQUIRE)) return;
	uint64_t deadline = 0; clock_interval_to_deadline(hdr2TickMs(), kMillisecondScale, &deadline);   // 500; 100 while HDR frames wait for their packet
	thread_call_enter_delayed(gVrrCall, deadline);
}
}
// A look as soon as the thread call runs (macOS switched HDR, a round ended); the call re-arms itself as after every look.
static void vrrKick() {
	if (!gVrrCall || !__atomic_load_n(&gVrrArmed, __ATOMIC_ACQUIRE) || __atomic_load_n(&gVrrClosing, __ATOMIC_ACQUIRE)) return;
	uint64_t deadline = 0; clock_interval_to_deadline(5, kMillisecondScale, &deadline);
	thread_call_enter_delayed(gVrrCall, deadline);
}
// The nub (Navi48DisplayNub.cpp op4_set_mode): macOS selected a Variable row (on) or a fixed one of the second display.
void dp2VrrWant(bool on, uint32_t minHz, uint32_t rate) {
	__atomic_store_n(&gVrr2MinHz, on ? minHz : 0u, __ATOMIC_RELEASE);
	__atomic_store_n(&gVrr2Rate, on ? rate : 0u, __ATOMIC_RELEASE);
	__atomic_store_n(&gVrr2Want, on ? 1u : 0u, __ATOMIC_RELEASE);
	__atomic_fetch_add(&gVrr2Changes, 1u, __ATOMIC_ACQ_REL);
	N48LOG("vrr: second DisplayPort display: macOS selected %s (rate mode %u, range bottom %u Hz)", on ? "a Variable mode" : "a fixed mode", rate, minHz);
}
bool dp2VrrWanted() { return __atomic_load_n(&gVrr2Want, __ATOMIC_ACQUIRE) != 0u; }
// The native boot, once the display layer is active. Idempotent.
void vrrArm() {
	if (__atomic_exchange_n(&gVrrArmed, 1u, __ATOMIC_ACQ_REL)) return;
	__atomic_store_n(&gVrrLookLock, IOLockAlloc(), __ATOMIC_RELEASE);
	__atomic_store_n(&gAudioLock, IOLockAlloc(), __ATOMIC_RELEASE);
	if (!gVrrLookLock) { N48LOG("vrr: no lock (variable refresh stays off in this boot)"); return; }
	gVrrCall = thread_call_allocate_with_options(vrrTick, nullptr, THREAD_CALL_PRIORITY_KERNEL, THREAD_CALL_OPTIONS_ONCE);
	if (!gVrrCall) { N48LOG("vrr: no deferred call (variable refresh stays off in this boot)"); return; }
	uint64_t deadline = 0; clock_interval_to_deadline(2000, kMillisecondScale, &deadline);
	thread_call_enter_delayed(gVrrCall, deadline);
	N48LOG("vrr: tick armed (every DisplayPort monitor that announces Adaptive-Sync, when macOS selects a Variable mode)");
}
// The kext's stop path: no new look, a running one is joined; every range off.
void vrrClose() {
	__atomic_store_n(&gVrrClosing, 1u, __ATOMIC_RELEASE);
	if (gVrrCall) (void)thread_call_cancel_wait(gVrrCall);
	vrrSuspend("the driver stops");
}
