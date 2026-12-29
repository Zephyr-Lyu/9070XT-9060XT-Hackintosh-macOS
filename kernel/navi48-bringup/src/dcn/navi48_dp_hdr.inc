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
static uint32_t gHdrVsc = 0;   // The VSC SDP was sent with the packet now on
static uint64_t gHdrSdrUntil = 0;   // The SDR notice (Navi48DpHdr.h build_sdr) is being sent until then; 0 = none
static uint32_t gHdrSdrNotices = 0;
static uint32_t gHdrVscBpc = 10u;   // The depth that VSC SDP names (the qualified monitor: always 10)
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
// (HDR vividness) SDR content in macOS's HDR mode looks pale on an HDR400 panel (sRGB placed correctly inside BT.2020, no SDR
// boost: CoreDisplay's HDRScalingFactor is 1.0 and can only dim). While the HDR packet is on, the post-blend gamut remap of the desktop's
// MPCC(s) (MPCC_OGAM<n> gamut remap: COEF_FORMAT = MODE - 1, set A = MODE + 1..6, set B = MODE + 7..12, S2.13 coefficients, MODE 0 bypass /
// 1 A / 2 B; MPCC_OGAM0 MODE seg3 0x00c9, stride 0x5e: OGAM3 0x01e3 as the census table lists) holds a saturation matrix around the BT.2020
// luma (level % : 100 = identity). Level: gHdrVividWant (selector 24 word 0x10000 | level from the bundle), else kVividDefault.
// Bypassed before every operation that may move the link (with the packet: dpHdrOffLocked / dpHdrSuspend) and when HDR goes off; the
// DP-want tick puts it back when the link is stable again. A register that does not read back what was written latches it off for the boot.
constexpr uint32_t kVividDefault = 100u;
static uint32_t gVividApplied = 0, gVividSet = 0, gVividMask = 0, gVividDead = 0, gVividFails = 0, gVividLogs = 0;
static inline uint32_t vividModeReg(uint32_t mpcc) { return gDcn.seg[3] + 0x00c9u + 0x5eu * mpcc; }
// The key = saturation | brightness gain << 16 (100 | 100 << 16 = identity)
static uint32_t vividLevel() {
 uint32_t w = __atomic_load_n(&gHdrVividWant, __ATOMIC_ACQUIRE), g = __atomic_load_n(&gHdrVividGain, __ATOMIC_ACQUIRE);
 if (!w) w = kVividDefault;
 if (!g) g = 100u;
 w = w < 50u ? 50u : w > 200u ? 200u : w; g = g < 70u ? 70u : g > 200u ? 200u : g;
 return w | (g << 16);
}
constexpr uint32_t kVividIdentity = 100u | (100u << 16);
static void vividPublish(const char *text) {
 if (gDcn.owner) gDcn.owner->setProperty("Navi48,HDRVivid", text);
 if (gVividLogs++ < 24u) N48LOG("HDR vivid: %s", text);
}
// coefficient pairs of the saturation matrix M = s*I + (1-s)*1*w^T (w = BT.2020 luma 0.2627 0.6780 0.0593), S2.13, offsets 0
static void vividCoefs(uint32_t key, uint32_t co[6]) {
 static const int64_t w[3] = { 2627, 6780, 593 };
 const int64_t level = key & 0xffffu, gain = key >> 16;   // The whole matrix times gain/100 (a PQ code gain: SDR white higher)
 int32_t c[3][4] = {};
 for (int r = 0; r < 3; ++r)
  for (int j = 0; j < 3; ++j) {
   const int64_t v = ((r == j ? level * 10000 : 0) + (100 - level) * w[j]) * 8192 * gain;   // x 1e8
   c[r][j] = int32_t((v >= 0 ? v + 50000000 : v - 50000000) / 100000000);
  }
 auto pack = [](int32_t a, int32_t b) { return uint32_t(uint16_t(int16_t(a))) | (uint32_t(uint16_t(int16_t(b))) << 16); };
 co[0] = pack(c[0][0], c[0][1]); co[1] = pack(c[0][2], c[0][3]); co[2] = pack(c[1][0], c[1][1]);
 co[3] = pack(c[1][2], c[1][3]); co[4] = pack(c[2][0], c[2][1]); co[5] = pack(c[2][2], c[2][3]);
}
static void vividBypass(const char *why) {
 if (!gVividApplied || !gDcn.dev || !gDcn.armed) return;
 const char *saved = gDcn.tag; gDcn.tag = "hdrvivid";
 for (uint32_t m = 0; m < 4u; ++m) if (gVividMask & (1u << m)) {
  const uint32_t a = vividModeReg(m), v = dcn_rreg(&gDcn, a);
  if (v != UINT32_MAX && (v & 3u)) dcn_wreg(&gDcn, a, v & ~3u);
 }
 gDcn.tag = saved;
 gVividApplied = 0; gVividMask = 0;
 char t[120]; snprintf(t, sizeof(t), "bypassed (%s)", why); vividPublish(t);
}
// The display operation lock is held, the link is stable and the HDR packet is on.
static void vividApplyLocked(bool pair) {
 if (gVividDead || !gDcn.dev || !gDcn.armed) return;
 const uint32_t level = vividLevel(), mask = pair ? 0x9u : 0x1u;
 if (level == kVividIdentity) { vividBypass("saturation and gain 100"); return; }
 {dcn41_dp_hdr_state st {};   // under the lock again: an operation's suspension may have turned the packet off since the tick looked
  if (dcn41_dp_hdr_read(&kHdrIo, &st) != 0 || !st.gsp3_on) return;}
 if (gVividApplied == level && gVividMask == mask) {
  bool intact = true;
  for (uint32_t m = 0; m < 4u; ++m) if (mask & (1u << m)) { const uint32_t v = dcn_rreg(&gDcn, vividModeReg(m)); if (v == UINT32_MAX || (v & 3u) != gVividSet) intact = false; }
  if (intact) return;
 }
 uint32_t co[6]; vividCoefs(level, co);
 const uint32_t set = (gVividApplied && gVividSet == 1u) ? 2u : 1u;   // a live change goes to the other set, then MODE switches at once
 bool ok = true; char seen[96] = "";
 const char *saved = gDcn.tag; gDcn.tag = "hdrvivid";
 for (uint32_t m = 0; m < 4u && ok; ++m) if (mask & (1u << m)) {
  const uint32_t a = vividModeReg(m), mode = dcn_rreg(&gDcn, a), fmt = dcn_rreg(&gDcn, a - 1u);
  if (!seen[0]) snprintf(seen, sizeof(seen), "MPCC%u MODE %08x COEF_FORMAT %08x", m, mode, fmt);
  if (mode == UINT32_MAX || fmt == UINT32_MAX || (mode & ~0x3ffu) || (fmt & ~0x3u)) { ok = false; break; }   // not the register expected
  if (fmt & 1u) dcn_wreg(&gDcn, a - 1u, fmt & ~1u);                                                         // S2.13
  const uint32_t base = a + (set == 1u ? 1u : 7u);
  for (uint32_t i = 0; i < 6u; ++i) dcn_wreg(&gDcn, base + i, co[i]);
  for (uint32_t i = 0; i < 6u && ok; ++i) ok = dcn_rreg(&gDcn, base + i) == co[i];
  if (ok) { dcn_wreg(&gDcn, a, (mode & ~3u) | set); ok = (dcn_rreg(&gDcn, a) & 3u) == set; }
 }
 gDcn.tag = saved;
 char t[200];
 if (!ok) {
  gVividApplied = level; gVividMask = mask; vividBypass("a register did not read back");
  if (++gVividFails >= 3u) { gVividDead = 1u; snprintf(t, sizeof(t), "OFF for this boot: the gamut remap registers did not take the matrix (%s)", seen); vividPublish(t); }
  return;
 }
 const bool first = !gVividApplied;
 gVividApplied = level; gVividSet = set; gVividMask = mask; gVividFails = 0;
 snprintf(t, sizeof(t), "saturation %u%% gain %u%% on MPCC %s (set %c; C11 %04x C12 %04x C13 %04x)%s; before: %s", level & 0xffffu, level >> 16, pair ? "0+3" : "0", set == 1u ? 'A' : 'B',
          co[0] & 0xffffu, co[0] >> 16, co[1] & 0xffffu, first ? "" : " re-applied", seen);
 vividPublish(t);
}
// The lock is held. Off if on; records the hold.
static void dpHdrOffLocked(const char *why) {
 vividBypass(why);   // 0.1.139
 gHdrSdrUntil = 0;   // Whatever was being sent ends here
 dcn41_dp_hdr_state st {};
 if (dcn41_dp_hdr_read(&kHdrIo, &st) != 0) return;
 if (!st.gsp3_on) return;
 int rc = 0;
 { AudioSecGuard ag; rc = dcn41_dp_hdr_off(&kHdrIo); }
 if (rc) { dpHdrFail("turning the packet off", rc); return; }
 ++gHdrOffs;
 char text[160]; snprintf(text, sizeof(text), "off (%s); on %u / off %u times this boot", why, gHdrOns, gHdrOffs);
 dpHdrPublish(text);
}
// Before every operation that may move the link: the packet off (taking the lock for it), then the hold.
void dpHdrSuspend(const char *why, bool mayStart = false) {
 vrrSuspendPipe(0u, why);   // The variable range off before the link may move (0.1.149: the main display's only; the second display's
                           // own operations suspend OTG1, the system sleep both: navi48_dp_want_runtime.inc)
 // The 4K engine on the SECOND display: the link this operation moves is OTG1's, so ITS packet must be off (dcn41_dp_profile60_check refuses a 60 Hz stream
 // with DP_SEC_STREAM_ENABLE set: plan rc 1 pre 10 for as long as HDR was on, 21 Dec 2026) and must be sent again after the round.
 if (dp2EngineTarget()) vrrSuspendPipe(1u, why, mayStart);
 __atomic_store_n(&gHdrHoldUntil, ::now_ns() + kHdrHoldNs, __ATOMIC_RELEASE);
 if (!gDcn.dev || !gDcn.armed) return;
 vividBypass(why);   // Before the operation, lock or not (the operation has not started yet)
 dcn41_dp_hdr_state st {};
 if (dcn41_dp_hdr_read(&kHdrIo, &st) != 0 || !st.gsp3_on) return;   // the common case: nothing to do, no lock
 if (!dpOperationAcquire()) return;   // busy: whoever holds it is an operation that already ran this suspension
 struct Unlock { ~Unlock() { __atomic_store_n(&gDpLtBusy, 0u, __ATOMIC_RELEASE); } } unlock;
 dpHdrOffLocked(why);
 __atomic_store_n(&gHdrHoldUntil, ::now_ns() + kHdrHoldNs, __ATOMIC_RELEASE);
}
}
