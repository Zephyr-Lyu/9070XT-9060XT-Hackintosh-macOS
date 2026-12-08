// 0.1.154: HDR on the SECOND DisplayPort display (OTG1, the dp2 engine's connector). The nub (Navi48DisplayNub.cpp) lists an HDR10 twin of every row
// for a DisplayPort monitor whose EDID offers HDR10 (and only for an aux kext that answers them, aux 0.0.24); when macOS selects one it records the
// wish and the packet (dp2HdrWant). The VRR tick (navi48_vrr_tick.inc) looks here every 500 ms inside its quiet bracket (gVrrProg raised, no display
// operation holds the display): the HDR Static Metadata SDP (+ the VSC SDP with BT.2020 colorimetry when the sink lists it, DPCD 0x2210 bit 3) goes on
// the second stream while the link is up as DisplayPort, no rate change runs and the pipe's hold has passed; off when macOS leaves HDR.
// The packet layer is the main display's (../../dcn41/dcn41_dp_hdr.c, hard-wired to DP1/VPG1): its offsets get the stream encoder's distance from
// virtual connector 1 (0x124 per instance; the accessors exchange connectors on a board whose main monitor is elsewhere, so the VIRTUAL one is used).
// Every second-display operation calls vrrSuspendPipe(1, ...) first; that calls dp2HdrSuspend, which turns the packet off (after vrrOpWait: no look
// runs) and the hold keeps it off until 5 s after. A failed step latches the path off for the boot (Navi48,HDR2 says why).
namespace {
volatile uint32_t gHdr2Want = 0, gHdr2Changes = 0, gHdr2Dead = 0;
uint8_t gHdr2Sdp[n48dphdr::SdpBytes] = {};
uint8_t gHdr2On[n48dphdr::SdpBytes] = {};   // the packet now sent
uint64_t gHdr2SdrUntil = 0;   // 0.1.155: the SDR notice is being sent until then; 0 = none
uint32_t gHdr2SdrNotices = 0;
uint32_t gHdr2Vsc = 0, gHdr2VscBpc = 0, gHdr2Ons = 0, gHdr2Offs = 0, gHdr2Logs = 0;
IOLock *gHdr2Lock = nullptr;                 // gHdr2Sdp / gHdr2Want against the nub's writer
IOLock *hdr2LockGet() {
	IOLock *l = __atomic_load_n(&gHdr2Lock, __ATOMIC_ACQUIRE);
	if (l) return l;
	IOLock *n = IOLockAlloc(); if (!n) return nullptr;
	IOLock *exp = nullptr;
	if (__atomic_compare_exchange_n(&gHdr2Lock, &exp, n, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return n;
	IOLockFree(n); return exp;
}
inline uint32_t hdr2Delta() { return dp2e::R.kVidStream - n48dp2::regs(1u).kVidStream; }
bool hdr2Read(void *, uint32_t off, uint32_t *v) { return hdrRead(nullptr, off + hdr2Delta(), v); }
bool hdr2Write(void *, uint32_t off, uint32_t v) { return hdrWrite(nullptr, off + hdr2Delta(), v); }
const dcn41_dp_hdr_io kHdr2Io { nullptr, hdr2Read, hdr2Write, hdrWait };
void hdr2Publish(const char *text) {
	if (gDcn.owner) gDcn.owner->setProperty("Navi48,HDR2", text);
	if (gHdr2Logs++ < 48u) N48LOG("HDR2: %s", text);
}
bool hdr2Up() { return dp2e::gUp != 0u && dp2e::gLinkLive != 0u && !dp2e::gHdmiLive && !__atomic_load_n(&dp2e::gHdmic, __ATOMIC_ACQUIRE); }
void hdr2Fail(const char *what, int rc) {
	__atomic_store_n(&gHdr2Dead, 1u, __ATOMIC_RELEASE);
	char t[180]; snprintf(t, sizeof(t), "stopped for this boot: %s failed at step %d (1 read, 2 write, 3 wait, 4 VPG asleep, 5 VPG conflict, 6 read-back, 8 no video)", what, rc);
	hdr2Publish(t);
}
void hdr2OffNow(const char *why) {
	if (!__atomic_load_n(&gHdr2Lock, __ATOMIC_ACQUIRE)) return;   // never wanted in this boot: nothing was sent, no register is read
	gHdr2SdrUntil = 0;   // 0.1.155: whatever was being sent ends here
	if (!gDcn.dev || !gDcn.armed || __atomic_load_n(&gHdr2Dead, __ATOMIC_ACQUIRE) || !dp2e::gUp) return;
	dcn41_dp_hdr_state st {};
	if (dcn41_dp_hdr_read(&kHdr2Io, &st) != 0 || !st.gsp3_on) return;
	const int rc = dcn41_dp_hdr_off(&kHdr2Io);
	if (rc) { hdr2Fail("turning the packet off", rc); return; }
	++gHdr2Offs;
	char t[160]; snprintf(t, sizeof(t), "off (%s); on %u / off %u times this boot", why, gHdr2Ons, gHdr2Offs); hdr2Publish(t);
}
// The VRR tick's look (gVrrProg raised, vrrQuiet true, after vrrLookDp2: gVrrP[1].auxDelta is the link's).
void hdr2Look() {
	IOLock *l = __atomic_load_n(&gHdr2Lock, __ATOMIC_ACQUIRE);   // no lock yet = macOS never selected an HDR10 row: nothing to do
	if (!l || __atomic_load_n(&gHdr2Dead, __ATOMIC_ACQUIRE) || !gDcn.dev || !gDcn.armed) return;
	const bool up = hdr2Up();
	uint8_t sdp[n48dphdr::SdpBytes];
	IOLockLock(l);
	const bool want = gHdr2Want != 0u; memcpy(sdp, gHdr2Sdp, sizeof(sdp));
	IOLockUnlock(l);
	if (!up) { if (want && gHdr2Logs < 8u) hdr2Publish("wanted, waiting: the second link is not up as DisplayPort"); return; }
	dcn41_dp_hdr_state st {};
	if (dcn41_dp_hdr_read(&kHdr2Io, &st) != 0) return;
	const uint64_t now = ::now_ns(), hold = __atomic_load_n(&gVrrP[1].holdUntilNs, __ATOMIC_SEQ_CST);
	const bool stable = !__atomic_load_n(&gDpWantS3Hold, __ATOMIC_ACQUIRE) && !dp2RateBusy() && st.video_on;
	const bool same = memcmp(sdp, gHdr2On, sizeof(sdp)) == 0;
	const auto act = n48dphdr::decide(want && n48dphdr::sdp_ok(sdp), st.gsp3_on, same, stable, now, hold);
	if (act == n48dphdr::Act::None) return;
	if (act == n48dphdr::Act::Off) {
		// 0.1.155: macOS selected an SDR row on a stable link: the SDR notice for 2 s first (Navi48DpHdr.h), then the packet stops
		const bool after = gHdr2SdrUntil != 0u;
		if (!want && stable && hdrSdrNoticeOn()) {
			if (after && now < gHdr2SdrUntil) return;   // the notice is on the wire: wait
			if (!after) {
				uint8_t sdr[n48dphdr::SdpBytes]; n48dphdr::build_sdr(sdr);
				if (dcn41_dp_hdr_on(&kHdr2Io, sdr, nullptr) == 0) {   // slot 3 = the notice, the VSC SDP off, the colorimetry back in MISC0
					memcpy(gHdr2On, sdr, sizeof(sdr)); gHdr2Vsc = 0u; gHdr2VscBpc = 0u; gHdr2SdrUntil = now + n48dphdr::kSdrNoticeNs; ++gHdr2SdrNotices;
					char t[160]; snprintf(t, sizeof(t), "leaving HDR: SDR notice (EOTF 0) for 2 s, then the packet stops; notice %u, on %u / off %u times this boot", gHdr2SdrNotices, gHdr2Ons, gHdr2Offs);
					hdr2Publish(t); return;
				}
			}
		}
		hdr2OffNow(want ? "the link is not stable" : after ? "macOS selected an SDR mode, after the SDR notice" : "macOS selected an SDR mode"); return;
	}
	gHdr2SdrUntil = 0;   // on / reload: HDR again
	// On / Reload: the VSC SDP when the sink lists BT.2020 RGB colorimetry over VSC (DPCD 0x2210 bit 3), at the stream's real depth
	gVrrP[1].auxDelta = dp2e::R.kAuxDelta;   // the link's AUX line (vrrLookDp2 sets the same; it does not run inside a video hold)
	uint8_t b2210 = 0; const bool sinkVsc = vrr_dpcd(1u, false, 0x2210u, &b2210) == DCN41_AUX_OK && (b2210 & 0x08u);
	const uint32_t fmt = dp2e::rd(dp2e::abs2(dp2e::R.kPixelFormat)), col = dp2e::rd(dp2e::abs2(dp2e::R.kMsaColorimetry));
	const uint32_t bpc0 = (fmt == UINT32_MAX || col == UINT32_MAX) ? n48maindepth::kUnknown : n48maindepth::stream_bpc(fmt, col);
	const bool depthOk = bpc0 == 8u || bpc0 == 10u || bpc0 == 12u;   // a depth that is not understood = no VSC SDP (the main display's rule)
	const uint32_t bpc = depthOk ? bpc0 : 0u;
	const bool vsc = sinkVsc && depthOk;
	uint8_t vscPkt[n48dphdr::SdpBytes]; n48dphdr::build_vsc(vscPkt, bpc);
	const int rc = dcn41_dp_hdr_on(&kHdr2Io, sdp, vsc ? vscPkt : nullptr);
	if (rc == 8) return;   // the video went away between the read and the write: the next look
	if (rc) { hdr2Fail("turning the packet on", rc); (void)dcn41_dp_hdr_off(&kHdr2Io); return; }   // as the main display: nothing half-sent stays
	memcpy(gHdr2On, sdp, sizeof(sdp)); gHdr2Vsc = vsc ? 1u : 0u; gHdr2VscBpc = bpc; ++gHdr2Ons;
	char t[200]; snprintf(t, sizeof(t), "ON: HDR static metadata (max %u cd/m2) on connector %u%s%s; on %u / off %u times this boot", (unsigned)(sdp[4 + 2 + 18] | (sdp[4 + 2 + 19] << 8)),
	                      dp2e::R.conn, vsc ? ", VSC SDP BT.2020 RGB " : sinkVsc ? " (no VSC SDP: the stream's depth is not understood)" : " (the sink lists no VSC colorimetry)", vsc ? (bpc == 8u ? "8 bpc" : bpc == 10u ? "10 bpc" : "12 bpc") : "", gHdr2Ons, gHdr2Offs);
	hdr2Publish(t);
}
// 0.1.144's rule for the second display: a powered video engine keeps the display operation lock through its whole bracket, so the VRR tick is
// never "quiet" while a video plays; without this the packet could not follow macOS's HDR switch until the video ends (PQ on an SDR monitor =
// washed out, the 6 Dec bug of the main display). The packet is stream-encoder registers of the SECOND link only (no DMUB command, no link or
// clock change); every operation of that link raises dp2e::gBusy first and suspends the pipe, the connector move raises gMt.busy.
bool hdr2InsideVideoHold() {
	return hdrInsideVideoHold() && __atomic_load_n(&dp2e::gBusy, __ATOMIC_SEQ_CST) == 0u && __atomic_load_n(&gMainBusy, __ATOMIC_SEQ_CST) == 0u &&
	       !__atomic_load_n(&gMt.busy, __ATOMIC_SEQ_CST);
}
}
// vrrSuspendPipe(1, why) (navi48_vrr.inc), after vrrOpWait: before every operation of the second display and at the system sleep.
void dp2HdrSuspend(const char *why) { hdr2OffNow(why); }
// The nub: macOS selected an HDR10 twin (on, with its packet) or an SDR row of the second display, or the display changed (off).
void dp2HdrWant(bool on, const uint8_t *sdp) {
	if (!on && !__atomic_load_n(&gHdr2Lock, __ATOMIC_ACQUIRE)) return;   // never wanted: nothing to forget
	IOLock *l = hdr2LockGet();
	if (!l) return;
	const bool ok = on && sdp && n48dphdr::sdp_ok(sdp);
	IOLockLock(l);
	const bool was = gHdr2Want != 0u;
	if (ok) memcpy(gHdr2Sdp, sdp, sizeof(gHdr2Sdp)); else memset(gHdr2Sdp, 0, sizeof(gHdr2Sdp));
	__atomic_store_n(&gHdr2Want, ok ? 1u : 0u, __ATOMIC_RELEASE);
	IOLockUnlock(l);
	__atomic_fetch_add(&gHdr2Changes, 1u, __ATOMIC_ACQ_REL);
	if (was != ok || ok) N48LOG("HDR2: second DisplayPort display: macOS selected %s", ok ? "an HDR10 mode (the packet goes on at the next quiet look)" : "an SDR mode (or the display changed)");
}
bool dp2HdrWanted() { return __atomic_load_n(&gHdr2Want, __ATOMIC_ACQUIRE) != 0u; }
