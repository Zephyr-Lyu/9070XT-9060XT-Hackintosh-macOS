// 0.1.145: variable refresh (DisplayPort Adaptive-Sync) EXPERIMENT on the main DisplayPort display (OTG0), selector 37.
// The register steps are amdgpu's on DCN 4.01 (dcn10_set_drr -> optc1_set_vtotal_min_max, optc401_setup_manual_trigger,
// optc1_set_static_screen_control; after a flip optc2_program_manual_trigger), as RX4Darwin's pipegen captured them from Linux
// (AMDRadeonRDNA4.kext src/drr_linux.inc, BSD-3). Nothing runs unless root asks: op 1 turns it on for 1..120 s, then it turns
// itself off at the next VUPDATE (or op 2 at once). While on, every DP frame the kernel latches (scan present) ends the
// stretched blank with the manual trigger, so the display refreshes when a frame arrives, between the mode's rate and minHz.
// 0.1.146: before the range is programmed the sink is told to ignore the MSA timing (DPCD 0x107 DOWNSPREAD_CTRL bit 7, Linux's
// enable_stream_features for a variable stream) over the main connector's AUX1 (the engine the cold light uses: raw BAR5, delta 0),
// and the old 0x107 byte is written back at op 2. 0.1.145 without it: the XG27UCS went black / flickered while the range was on.
// The auto-off at VUPDATE only restores the OTG registers (no AUX in the interrupt path); the byte stays until op 2 (harmless with a
// fixed timing).
// 0.1.148: the PERMANENT path. RDNA4FB 0.0.58 lists Variable copies of its 160 Hz modes; when macOS selects one, the DP-want tick
// (navi48_dp_want_runtime.inc, dpVrrTick) turns the range on with no time limit while the link is live at the mode's rate and nothing
// moves the link, and off when macOS selects a fixed mode. dpHdrSuspend (before every operation that may move the link, the system
// sleep included) turns it off first (vrrSuspend); the tick turns it on again after the HDR hold. A cursor move on a still desktop
// ends the stretched blank too (the cursor engine's step). The sink must announce DPCD 0x007 bit 6 (its own VRR switch on).
// Boot-arg navi48-vrr=0 = never on (the selector 37 experiment stays).
// 0.1.149: GENERIC. Every DisplayPort monitor that announces Adaptive-Sync gets it, not only the qualified XG27UCS: the state is per
// pipe (gVrrP[0] = OTG0, the main display, whichever monitor it is; gVrrP[1] = OTG1, the second DisplayPort display), the OTG registers
// are the pipe's (+0x80 per OTG instance) and the AUX line is the pipe's virtual connector through the exchanging accessors (the main
// display = virtual connector 1, so a board whose monitor sits on another connector is addressed right). The decision of each pipe
// (navi48_vrr_tick.inc) runs on its own 500 ms tick; every display operation turns the range off first (vrrOpBegin from
// vrrSuspendPipe at the second display's and the foreign monitor's operations, dpHdrSuspend before the main link moves and at the system
// sleep) after waiting for a look that is programming (gVrrProg) to end; dpOperationAcquire waits for such a look too.
#include "dcn41_aux1.h"
namespace {
constexpr uint32_t kVrrPipes = 2u;
struct VrrState {
	uint32_t on;                 // 1 while the OTG's V total range is programmed
	uint32_t vt, vmin, vmax;     // register values (lines - 1)
	uint32_t savedMin, savedMax, savedCtl, savedStatic;
	uint64_t deadlineNs, triggers, onCount;
	uint32_t dpcd107Saved, dpcd107Now, dpcdRc, msaSet;
	uint32_t perm;               // 0.1.148: on because macOS selected a Variable mode (no time limit)
	uint64_t permOns, permOffs, suspends, sinkRefusals, msaRepairs;
	uint64_t sinkRetryNs, msaCheckNs;
	uint32_t auxDelta;           // 0.1.149: the pipe's virtual connector's AUX offset (0 = virtual connector 1, the main display)
	uint32_t minHz, modeMilliHz; // 0.1.149: what is programmed
	uint64_t holdUntilNs;        // 0.1.149: after a suspension: no new range before this
};
VrrState gVrrP[kVrrPipes];
VrrState &gVrr = gVrrP[0];
volatile uint32_t gVrrProg = 0;  // 0.1.149: a look of the VRR tick is reading the state / using AUX / programming (vrrOpBegin waits for it)
constexpr uint32_t kVrrOtgStride = 0x80u;
inline uint32_t vrr_reg(uint32_t p, uint32_t off) { return N48D2_R(off + kVrrOtgStride * p); }
constexpr uint32_t kOffVTotal = 0x1b2fu, kOffVMin = 0x1b30u, kOffVMax = 0x1b31u, kOffVCtl = 0x1b33u, kOffTrig = 0x1b3cu, kOffStatic = 0x1b80u, kOffFrames = 0x1b4du;
constexpr uint32_t kVrrVTotal  = N48D2_R(0x1b2fu);   // OTG0_OTG_V_TOTAL
constexpr uint32_t kVrrVMin    = N48D2_R(0x1b30u);   // OTG0_OTG_V_TOTAL_MIN
constexpr uint32_t kVrrVMax    = N48D2_R(0x1b31u);   // OTG0_OTG_V_TOTAL_MAX
constexpr uint32_t kVrrVCtl    = N48D2_R(0x1b33u);   // OTG0_OTG_V_TOTAL_CONTROL
constexpr uint32_t kVrrStatic  = N48D2_R(0x1b80u);   // OTG0_OTG_STATIC_SCREEN_CONTROL
constexpr uint32_t kVrrFrames  = N48D2_R(0x1b4du);   // OTG0_OTG_FRAME_COUNT
struct VrrAux { dcn41_aux1_io io; dcn41_aux1_state st; uint32_t delta; };
inline bool vrr_dw_ok(uint32_t dw) { return gDcn.dev && gDcn.dev->rmmio && (size_t)dw * 4u + 4u <= gDcn.dev->rmmioSize; }
// 0.1.149: through the exchanging accessors (n48_portswap): virtual connector 1 is the main display's REAL AUX line on every board
bool vrrAuxRead(void *p, uint32_t off, uint32_t *v) { const uint32_t dw = 0x34c0u + off + static_cast<VrrAux *>(p)->delta; if (!vrr_dw_ok(dw)) return false; *v = amdgpu::RREG32(*gDcn.dev, dw); return *v != 0xffffffffu; }
bool vrrAuxWrite(void *p, uint32_t off, uint32_t v) { const uint32_t dw = 0x34c0u + off + static_cast<VrrAux *>(p)->delta; if (!vrr_dw_ok(dw)) return false; amdgpu::WREG32(*gDcn.dev, dw, v); return true; }
bool vrrAuxGuard(void *) { return true; }
void vrrAuxDelay(void *, uint32_t us) { if (us >= 1000u) IOSleep((us + 999u) / 1000u); else IODelay(us); }
// One DPCD byte over the pipe's AUX line. Returns the AUX result (0 = OK). NOT under gScan.lock (it sleeps).
int vrr_dpcd(uint32_t p, bool write, uint32_t addr, uint8_t *b) {
	VrrAux a {}; a.delta = gVrrP[p].auxDelta; a.io = dcn41_aux1_io{ &a, vrrAuxRead, vrrAuxWrite, vrrAuxGuard, vrrAuxDelay };
	return (int)dcn41_aux1_transfer(&a.io, &a.st, true, write, addr, b, 1u);
}
constexpr uint32_t kVrrCtlMask = 0xffff0013u, kVrrCtlOn = 0x00020003u, kVrrStaticOn = 0x00020800u;
}

// Called with gScan.lock held.
static void vrr_off_locked(uint32_t p, const char *why) {
	VrrState &v = gVrrP[p];
	if (!v.on) return;
	const uint32_t ctl = dcn_rreg(&gDcn, vrr_reg(p, kOffVCtl));
	dcn_wreg(&gDcn, vrr_reg(p, kOffVCtl), (ctl & ~kVrrCtlMask) | (v.savedCtl & kVrrCtlMask));
	dcn_wreg(&gDcn, vrr_reg(p, kOffVMax), v.savedMax);
	dcn_wreg(&gDcn, vrr_reg(p, kOffVMin), v.savedMin);
	dcn_wreg(&gDcn, vrr_reg(p, kOffStatic), v.savedStatic);
	__atomic_store_n(&v.on, 0u, __ATOMIC_RELEASE);
	N48LOG("vrr: OFF OTG%u (%s): V total min/max/control/static back to %#x/%#x/%#x/%#x after %llu triggers", p, why,
	       v.savedMin, v.savedMax, v.savedCtl, v.savedStatic, (unsigned long long)v.triggers);
}

// After a frame was submitted on the pipe (or a cursor step): end the stretched blank. Lock-free (one register write); a write that
// races an OFF lands on a fixed timing, where the manual trigger does nothing.
static inline void vrr_frame(uint32_t p) {
	if (p >= kVrrPipes || !__atomic_load_n(&gVrrP[p].on, __ATOMIC_ACQUIRE)) return;
	dcn_wreg(&gDcn, vrr_reg(p, kOffTrig), 1u);
	__atomic_fetch_add(&gVrrP[p].triggers, 1ull, __ATOMIC_RELAXED);
}
static inline void vrr_frame_locked() { vrr_frame(0u); }

// At VUPDATE (IRQ path, lock held): the experiment's time limit (OTG0 only).
static inline void vrr_vupdate_locked() {
	if (__atomic_load_n(&gVrr.on, __ATOMIC_ACQUIRE) && now_ns() >= gVrr.deadlineNs) vrr_off_locked(0u, "time limit");
}

// Program the range (lock held). minHz = the range's bottom, modeMilliHz = the fixed rate the OTG scans now (the range's top).
// 0 = on, 3 = already on, 4 = bad arguments / not armed, 5 = the OTG's V total is not usable.
static uint32_t vrr_program_locked(uint32_t p, uint32_t a, uint32_t modeMilliHz, uint64_t deadlineNs, bool perm) {
	VrrState &v = gVrrP[p];
	if (v.on) return 3u;
	if (p >= kVrrPipes || a < 24u || a > 200u || modeMilliHz < 24000u || modeMilliHz > 500000u || (uint64_t)a * 1000u >= modeMilliHz || !gDcn.armed) return 4u;
	const uint32_t vt = dcn_rreg(&gDcn, vrr_reg(p, kOffVTotal));
	const uint64_t lines = (uint64_t)(vt + 1u) * modeMilliHz / ((uint64_t)a * 1000u);
	if (vt == 0xffffffffu || vt < 400u || lines > 0x7fffu || lines <= (uint64_t)vt + 1u) return 5u;
	v.savedMin = dcn_rreg(&gDcn, vrr_reg(p, kOffVMin)); v.savedMax = dcn_rreg(&gDcn, vrr_reg(p, kOffVMax));
	v.savedCtl = dcn_rreg(&gDcn, vrr_reg(p, kOffVCtl)); v.savedStatic = dcn_rreg(&gDcn, vrr_reg(p, kOffStatic));
	v.vt = vt; v.vmin = vt; v.vmax = static_cast<uint32_t>(lines) - 1u;
	v.triggers = 0; v.onCount++; v.perm = perm ? 1u : 0u; v.minHz = a; v.modeMilliHz = modeMilliHz;
	v.deadlineNs = deadlineNs;
	dcn_wreg(&gDcn, vrr_reg(p, kOffVMax), v.vmax);
	dcn_wreg(&gDcn, vrr_reg(p, kOffVMin), v.vmin);
	dcn_wreg(&gDcn, vrr_reg(p, kOffVCtl), (v.savedCtl & ~kVrrCtlMask) | kVrrCtlOn);
	dcn_wreg(&gDcn, vrr_reg(p, kOffStatic), kVrrStaticOn);
	__atomic_store_n(&v.on, 1u, __ATOMIC_RELEASE);
	N48LOG("vrr: ON OTG%u #%llu (%s): V total %u lines, range %u..%u (%u..%u.%03u Hz); saved min/max/control/static %#x/%#x/%#x/%#x",
	       p, (unsigned long long)v.onCount, perm ? "macOS selected a Variable mode" : "selector 37 experiment", vt + 1u, vt + 1u, v.vmax + 1u, a,
	       modeMilliHz / 1000u, modeMilliHz % 1000u, v.savedMin, v.savedMax, v.savedCtl, v.savedStatic);
	return 0u;
}

// DPCD 0x107 bit 7 (MSA timing ignored) on, read back. Not under gScan.lock (AUX sleeps). Returns the AUX result.
static int vrr_msa_set(uint32_t p) {
	VrrState &v = gVrrP[p];
	uint8_t d107 = 0; int rc = vrr_dpcd(p, false, 0x107u, &d107);
	if (rc == DCN41_AUX_OK) {
		if (!v.msaSet) v.dpcd107Saved = d107 & 0x7fu;
		uint8_t w = (uint8_t)(d107 | 0x80u); rc = (d107 & 0x80u) ? DCN41_AUX_OK : vrr_dpcd(p, true, 0x107u, &w);
		uint8_t back = 0; if (rc == DCN41_AUX_OK) rc = vrr_dpcd(p, false, 0x107u, &back);
		v.dpcd107Now = back; if (rc == DCN41_AUX_OK && (back & 0x80u)) v.msaSet = 1u; else if (rc == DCN41_AUX_OK) rc = 100;
	}
	v.dpcdRc = (uint32_t)rc;
	return rc;
}

// The old 0x107 byte back (not under gScan.lock).
static int vrr_msa_restore(uint32_t p) {
	VrrState &v = gVrrP[p];
	if (!v.msaSet) return 0;
	uint8_t w = (uint8_t)v.dpcd107Saved; const int rc = vrr_dpcd(p, true, 0x107u, &w);
	uint8_t back = 0xffu; if (rc == DCN41_AUX_OK) (void)vrr_dpcd(p, false, 0x107u, &back);
	if (rc == DCN41_AUX_OK) v.msaSet = 0u;
	v.dpcd107Now = back; v.dpcdRc = (uint32_t)rc;
	N48LOG("vrr: OTG%u DPCD 0x107 restored to %#x: rc %d, reads %#x", p, v.dpcd107Saved, rc, back);
	return rc;
}

// 0.1.149: a look of the VRR tick that is reading the state / using AUX / programming ends first. Every display operation waits here
// (dpOperationAcquire, after it holds the display): the tick takes no display admission itself (an operation that found it held would
// fail BUSY); it raises gVrrProg and THEN checks that no operation holds the display (vrrQuiet), so an AUX transfer of a look never
// runs beside an operation's.
static void vrrOpWait() {
	for (uint32_t i = 0; i < 400u && __atomic_load_n(&gVrrProg, __ATOMIC_SEQ_CST); ++i) IOSleep(1);
}
// Before an operation that may move a link: the OTG registers back, no AUX (the link is retrained anyway). No display lock held.
// The hold is stored before gVrrProg is read and the tick reads it after raising gVrrProg (a Dekker pair): either the look sees the
// hold and programs nothing, or this waits for the look and turns off what it turned on.
void dp2HdrSuspend(const char *why);   // 0.1.154: navi48_dp2_hdr.inc (the second display's HDR packet off before its operations)
static void vrrSuspendPipe(uint32_t p, const char *why) {
	if (p >= kVrrPipes || !gScan.lock) return;
	VrrState &v = gVrrP[p];
	__atomic_store_n(&v.holdUntilNs, now_ns() + 5000000000ull, __ATOMIC_SEQ_CST);
	vrrOpWait();
	if (p == 1u) dp2HdrSuspend(why);   // 0.1.154: no look runs now and the hold keeps the packet off
	if (!__atomic_load_n(&v.on, __ATOMIC_ACQUIRE)) return;
	IOLockLock(gScan.lock);
	if (v.on) { char t[80]; snprintf(t, sizeof(t), "suspended: %s", why ? why : "?"); vrr_off_locked(p, t); v.suspends++; }
	IOLockUnlock(gScan.lock);
}
static void vrrSuspend(const char *why) { for (uint32_t p = 0; p < kVrrPipes; ++p) vrrSuspendPipe(p, why); }

static bool vrrKillSwitch() {
	static uint32_t cached = 0;   // 0 unread, 1 allowed, 2 off by boot-arg
	if (!cached) { uint32_t v = 1; cached = (PE_parse_boot_argn("navi48-vrr", &v, sizeof(v)) && v == 0u) ? 2u : 1u;
		N48LOG("vrr: permanent path %s", cached == 1u ? "allowed (boot-arg navi48-vrr absent)" : "OFF (boot-arg navi48-vrr=0)"); }
	return cached == 2u;
}

static void vrrPublish(uint32_t p, const char *text) {
	static char last[kVrrPipes][200];
	if (!text || p >= kVrrPipes || !strncmp(last[p], text, sizeof(last[p]) - 1)) return;
	strlcpy(last[p], text, sizeof(last[p]));
	if (gDcn.owner) gDcn.owner->setProperty(p == 0u ? "Navi48,Vrr" : "Navi48,Vrr2", text);
	N48LOG("vrr: OTG%u: %s", p, text);
}

// One look for one pipe. wanted/minHz/modeMilliHz = macOS's answer (a Variable mode, the EDID range's bottom, the fixed rate);
// ready = the link is live at that rate and nothing moves it. Runs on the VRR tick's thread under gVrrProg (may sleep), no display
// lock held. `who` names the monitor in the published text.
static void vrrPermTick(uint32_t p, bool wanted, uint32_t minHz, uint32_t modeMilliHz, bool ready, const char *why, const char *who) {
	if (p >= kVrrPipes || !gScan.lock || !gDcn.dev || !gDcn.dev->rmmio) return;
	VrrState &v = gVrrP[p];
	const bool on = __atomic_load_n(&v.on, __ATOMIC_ACQUIRE) != 0u;
	char t[200];
	if (!wanted || vrrKillSwitch()) {
		if (on && v.perm) { IOLockLock(gScan.lock); vrr_off_locked(p, "macOS selected a fixed mode"); IOLockUnlock(gScan.lock); v.permOffs++; }
		if (v.msaSet && !__atomic_load_n(&v.on, __ATOMIC_ACQUIRE) && ready) (void)vrr_msa_restore(p);
		snprintf(t, sizeof(t), "%s: off: %s; on %llu / off %llu / suspended %llu times", who, vrrKillSwitch() ? "boot-arg navi48-vrr=0" : why ? why : "macOS runs a fixed mode",
		         (unsigned long long)v.permOns, (unsigned long long)v.permOffs, (unsigned long long)v.suspends);
		vrrPublish(p, t);
		return;
	}
	if (on && !v.perm) return;   // the selector 37 experiment runs: left alone
	if (on) {
		if (!ready || v.minHz != minHz || v.modeMilliHz != modeMilliHz) {
			IOLockLock(gScan.lock); vrr_off_locked(p, ready ? "another range" : why ? why : "the link is not ready"); IOLockUnlock(gScan.lock); v.permOffs++;
			snprintf(t, sizeof(t), "%s: waiting: %s", who, ready ? "another range" : why ? why : "the link is not ready"); vrrPublish(p, t);
			return;
		}
		// still programmed? (a wake or another writer may have put the OTG back)
		IOLockLock(gScan.lock);
		const uint32_t ctl = dcn_rreg(&gDcn, vrr_reg(p, kOffVCtl)), mx = dcn_rreg(&gDcn, vrr_reg(p, kOffVMax));
		const bool lost = ctl == 0xffffffffu || (ctl & kVrrCtlMask) != kVrrCtlOn || mx != v.vmax;
		if (lost) { __atomic_store_n(&v.on, 0u, __ATOMIC_RELEASE); N48LOG("vrr: the OTG%u range was lost (control %#x max %#x): programmed again at the next look", p, ctl, mx); }
		IOLockUnlock(gScan.lock);
		const uint64_t now = now_ns();
		if (!lost && now >= v.msaCheckNs) {   // the sink's MSA-ignore bit, every 2 s (a link retrain clears it)
			v.msaCheckNs = now + 2000000000ull;
			uint8_t d = 0; const int rc = vrr_dpcd(p, false, 0x107u, &d);
			if (rc == DCN41_AUX_OK && !(d & 0x80u)) { v.msaRepairs++; v.msaSet = 0u; (void)vrr_msa_set(p);
				N48LOG("vrr: OTG%u DPCD 0x107 had lost bit 7 (%#x): written again (%llu repairs)", p, d, (unsigned long long)v.msaRepairs); }
		}
		return;
	}
	if (!ready) { snprintf(t, sizeof(t), "%s: waiting: %s", who, why ? why : "the link is not ready"); vrrPublish(p, t); return; }
	const uint64_t now = now_ns();
	if (now < v.sinkRetryNs || now < __atomic_load_n(&v.holdUntilNs, __ATOMIC_SEQ_CST)) { snprintf(t, sizeof(t), "%s: waiting: %s", who, now < v.sinkRetryNs ? "the next try of the monitor" : "the hold after a display operation"); vrrPublish(p, t); return; }
	uint8_t caps = 0; int rc = vrr_dpcd(p, false, 0x007u, &caps);
	if (rc != DCN41_AUX_OK || !(caps & 0x40u)) {
		v.sinkRetryNs = now + 5000000000ull; v.sinkRefusals++;
		snprintf(t, sizeof(t), "%s: waiting: the monitor does not announce Adaptive-Sync (DPCD 0x007 = %#x, AUX %d): its own VRR switch off?", who, caps, rc);
		vrrPublish(p, t);
		return;
	}
	rc = vrr_msa_set(p);
	if (rc != DCN41_AUX_OK) {
		v.sinkRetryNs = now + 5000000000ull;
		snprintf(t, sizeof(t), "%s: waiting: DPCD 0x107 MSA ignore not taken (rc %d, reads %#x)", who, rc, v.dpcd107Now); vrrPublish(p, t);
		return;
	}
	IOLockLock(gScan.lock);
	const uint32_t bad = vrr_program_locked(p, minHz, modeMilliHz, UINT64_MAX, true);
	IOLockUnlock(gScan.lock);
	if (bad) { v.sinkRetryNs = now + 5000000000ull; snprintf(t, sizeof(t), "%s: waiting: the range was refused (%u)", who, bad); vrrPublish(p, t); return; }
	v.permOns++; v.msaCheckNs = now + 2000000000ull;
	snprintf(t, sizeof(t), "%s: ON: %u..%u Hz (OTG%u V total %u..%u lines, DPCD 0x107 %#x); on %llu / off %llu / suspended %llu times",
	         who, minHz, (modeMilliHz + 500u) / 1000u, p, v.vmin + 1u, v.vmax + 1u, v.dpcd107Now, (unsigned long long)v.permOns, (unsigned long long)v.permOffs,
	         (unsigned long long)v.suspends);
	vrrPublish(p, t);
}

// Selector 37 (OTG0, the main display). op 0 status, op 1 on (a = minHz 24..200, b = the mode's Hz 24..500, c = seconds 1..120), op 2 off.
// out: [0] on, [1] V_TOTAL, [2] V_TOTAL_MIN, [3] V_TOTAL_MAX, [4] V_TOTAL_CONTROL, [5] STATIC_SCREEN_CONTROL, [6] frame count, [7] triggers
uint32_t vrrExperiment(uint32_t op, uint32_t a, uint32_t b, uint32_t c, uint64_t out[8]) {
	if (op > 2u) return 1u;
	IOLock *l = gScan.lock;
	if (!l || !gDcn.dev || !gDcn.dev->rmmio) return 2u;
	uint32_t bad = 0u;
	if (op == 1u && !__atomic_load_n(&gVrr.on, __ATOMIC_ACQUIRE)) {   // 0.1.146: the sink ignores the MSA timing first
		const int rc = vrr_msa_set(0u);
		N48LOG("vrr: DPCD 0x107 (MSA timing ignored): rc %d, was %#x, now %#x", rc, gVrr.dpcd107Saved, gVrr.dpcd107Now);
		if (rc != DCN41_AUX_OK) return 6u;
	}
	IOLockLock(l);
	if (op == 1u) {
		bad = (c < 1u || c > 120u || b > 500u) ? 4u : vrr_program_locked(0u, a, b * 1000u, now_ns() + (uint64_t)c * 1000000000ull, false);
	} else if (op == 2u) {
		vrr_off_locked(0u, "selector 37 op 2");
	} else if (gVrr.on && now_ns() >= gVrr.deadlineNs) {
		vrr_off_locked(0u, "time limit (status)");
	}
	out[0] = gVrr.on; out[1] = dcn_rreg(&gDcn, kVrrVTotal); out[2] = dcn_rreg(&gDcn, kVrrVMin); out[3] = dcn_rreg(&gDcn, kVrrVMax);
	out[4] = dcn_rreg(&gDcn, kVrrVCtl); out[5] = dcn_rreg(&gDcn, kVrrStatic); out[6] = dcn_rreg(&gDcn, kVrrFrames); out[7] = gVrr.triggers;
	out[0] = gVrr.on | (gVrr.dpcd107Saved << 8) | (gVrr.dpcd107Now << 16) | ((gVrr.dpcdRc & 0xffu) << 24);
	IOLockUnlock(l);
	if (op == 2u && gVrr.msaSet) {   // 0.1.146: the old 0x107 byte back
		const int rc = vrr_msa_restore(0u);
		out[0] = (out[0] & ~0xffff0000ull) | ((uint64_t)gVrr.dpcd107Now << 16) | ((uint64_t)(rc & 0xff) << 24);
	}
	return bad;
}
