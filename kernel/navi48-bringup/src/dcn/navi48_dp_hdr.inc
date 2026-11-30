// HDR stage 2 (0.0.994; 0.0.995 adds the VSC SDP with the BT.2020 colorimetry when RDNA4FB says the sink supports it): the HDR Static Metadata SDP on the main DisplayPort stream (../../dcn41/dcn41_dp_hdr.c, rules ../Navi48DpHdr.h).
// Included inside n48dcn after navi48_dp_linktest.inc (dpOperationAcquire) and before navi48_dp160_trial.inc (whose mutating
// operations call dpHdrSuspend first). The decision runs from the DP-want tick (navi48_dp_want_runtime.inc, dpHdrTick).
//
// Rules: the packet is written and enabled only under the display operation lock (gDpLtBusy, the one every rate transition and link
// test holds), only while the link is stable, and it is turned OFF before every transition: dcn41_dp_stop refuses a stream with a
// secondary stream and the 60 Hz profile check requires DP_SEC_STREAM_ENABLE 0. After a suspension it stays off for kHdrHoldNs, so a
// tool's operation that took the lock right after cannot meet a re-enabled packet. A write the allowlist refuses or a read-back that
// differs latches the HDR path off for the boot (Navi48,HDR says why); nothing else depends on it.
namespace {
constexpr uint64_t kHdrHoldNs = 5000000000ull;
// gHdrHoldUntil lives beside gScan (0.0.996: navi48_dcn.cpp) so the scan code sees it too
static uint32_t gHdrDead = 0, gHdrOns = 0, gHdrOffs = 0, gHdrSeenChanges = 0, gHdrLogged = 0;
static uint8_t gHdrSdp[n48dphdr::SdpBytes] = {};
static uint32_t gHdrVsc = 0;   // 0.0.995: the VSC SDP was sent with the packet now on
static bool hdrAbs(uint32_t off, uint32_t &a) {
 if (!gDcn.dev || !gDcn.armed) return false;
 a = gDcn.seg[2] + off;
 return uint64_t(a) < gDcn.dev->rmmioSize / 4;
}
static bool hdrRead(void *, uint32_t off, uint32_t *v) { uint32_t a; if (!hdrAbs(off, a)) return false; *v = dcn_rreg(&gDcn, a); return *v != UINT32_MAX; }
static bool hdrWrite(void *, uint32_t off, uint32_t v) {
 uint32_t a; if (!hdrAbs(off, a)) return false;
 const char *saved = gDcn.tag; gDcn.tag = "dphdr";
 dcn_wreg(&gDcn, a, v);   // a refused write is logged by the gate; the layer's read-back then fails the step
 gDcn.tag = saved; return true;
}
static bool hdrWait(void *, uint32_t us) { IODelay(us); return true; }
static const dcn41_dp_hdr_io kHdrIo { nullptr, hdrRead, hdrWrite, hdrWait };
static void dpHdrPublish(const char *text) {
 if (gDcn.owner) gDcn.owner->setProperty("Navi48,HDR", text);
 N48LOG("HDR: %s", text);
}
static void dpHdrFail(const char *what, int rc) {
 __atomic_store_n(&gHdrDead, 1u, __ATOMIC_RELEASE);
 char text[160]; snprintf(text, sizeof(text), "stopped for this boot: %s failed at step %d (1 read, 2 write, 3 wait, 4 VPG asleep, 5 VPG conflict, 6 read-back, 8 no video)", what, rc);
 dpHdrPublish(text);
}
// The lock is held. Off if on; records the hold.
static void dpHdrOffLocked(const char *why) {
 dcn41_dp_hdr_state st {};
 if (dcn41_dp_hdr_read(&kHdrIo, &st) != 0) return;
 if (!st.gsp3_on) return;
 const int rc = dcn41_dp_hdr_off(&kHdrIo);
 if (rc) { dpHdrFail("turning the packet off", rc); return; }
 ++gHdrOffs;
 char text[160]; snprintf(text, sizeof(text), "off (%s); on %u / off %u times this boot", why, gHdrOns, gHdrOffs);
 dpHdrPublish(text);
}
// Before every operation that may move the link: the packet off (taking the lock for it), then the hold.
void dpHdrSuspend(const char *why) {
 __atomic_store_n(&gHdrHoldUntil, ::now_ns() + kHdrHoldNs, __ATOMIC_RELEASE);
 if (!gDcn.dev || !gDcn.armed) return;
 dcn41_dp_hdr_state st {};
 if (dcn41_dp_hdr_read(&kHdrIo, &st) != 0 || !st.gsp3_on) return;   // the common case: nothing to do, no lock
 if (!dpOperationAcquire()) return;   // busy: whoever holds it is an operation that already ran this suspension
 struct Unlock { ~Unlock() { __atomic_store_n(&gDpLtBusy, 0u, __ATOMIC_RELEASE); } } unlock;
 dpHdrOffLocked(why);
 __atomic_store_n(&gHdrHoldUntil, ::now_ns() + kHdrHoldNs, __ATOMIC_RELEASE);
}
}
