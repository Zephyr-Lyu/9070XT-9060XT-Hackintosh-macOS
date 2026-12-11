// Included in n48dcn right before navi48_dp_transport.inc. Option 4, stage 4c (second half): the 160 Hz engine's three producer boundaries.
//
// The engine (navi48_dp_linktest.inc, navi48_dp160_trial.inc, navi48_dp_clock_connection.inc, navi48_dp_commit.inc, navi48_dp_abort_runtime.inc,
// navi48_dp_return_hardware.inc, navi48_dp_cursor_runtime.inc, navi48_dp_fb_owner.inc) calls its producer (amdgpu::n1c_dp_*) and the main
// display's scan hold / pair (scanDp*) ONLY through dpprod:: below. With the main display as the target (every boot today) each call is
// forwarded unchanged. With the second display as the target (dpprod::second(): latched by dp160TrialRate when dp2EngineTarget() holds) the
// producer is the in-kernel machine of instance 1 (n48eprod::Producer, navi48_dp2_engine_producer_pure.h) and the scan calls judge instance 1's
// plane (HUBP1 + HUBP3 under OTG1). The framebuffer owner (RDNA4FB) has its own switch in navi48_dp_fb_owner.inc (virt).

// Defined further down in navi48_dcn.cpp (the instance-1 helpers of the scanx glue).
bool sxEngineTakeBack(uint64_t *a, uint64_t *alloc, uint32_t *why);
bool sxEnginePaired(bool on);
void sxEngineRelease();
bool sxEngineHeld();
bool sxEngineAcquired();
bool sxEngineRetake();
bool sxEngineSingleOn(uint64_t a);

// Stage 5: an engine-frame register read / write OUTSIDE the transport (pre-checks, measurements, the AUX probe). The same view as
// DpTransport::readAbs / writeAbs: `a` is the engine's absolute address; with the view off these are dcn_rreg / WREG32 unchanged.
// NOT for the shared clock controller: its registers and its plan are in the hardware's frame (dpvClockPlan below).
inline uint32_t dpvRead(uint32_t a) {
    if (!gDcn.dev || (uint64_t)a >= gDcn.dev->rmmioSize / 4) return 0xffffffffu;
    if (gDpView.on && amdgpu::gPortSwap.on) return 0xffffffffu;
    const uint32_t h = n48view::hw_addr(gDpView, a);
    if ((uint64_t)h >= gDcn.dev->rmmioSize / 4) return 0xffffffffu;
    return n48view::engine_word(gDpView, a, dcn_rreg(&gDcn, h));
}
inline bool dpvWrite(uint32_t a, uint32_t v) {
    if (!gDcn.dev || (uint64_t)a >= gDcn.dev->rmmioSize / 4 || (gDpView.on && amdgpu::gPortSwap.on)) return false;
    amdgpu::WREG32(*gDcn.dev, n48view::hw_addr(gDpView, a), n48view::hw_word(gDpView, a, v));
    return true;
}
// The shared clock plan names HARDWARE pipes; the engine's plan (pipes 0 + 3 the pair, pipe 1 the other display) through the view.
template <class P> inline void dpvClockPlan(P &p) {
    p.ownerMask = n48view::pipe_mask(gDpView, p.ownerMask); p.mainMask = n48view::pipe_mask(gDpView, p.mainMask);
    p.hdmiMask = n48view::pipe_mask(gDpView, p.hdmiMask); n48view::pipe_table(gDpView, p.requiredKHz);
}
// The EDID of the display the engine drives: the main display's, or with the view on the one RDNA4FB read over the 4K's AUX line.
inline const char *dpvEdidKey() {
    static const char *const k[3] = { "EDID,AUX0", "EDID,AUX1", "EDID,AUX2" };
    return gDpView.on && gDpView.aux < 3u ? k[gDpView.aux] : amdgpu::dp_edid_key();
}

// Stage 6: the clock hold the native boot made beside a FOREIGN main display (navi48_foreign_clock.inc), when it is held: its owner token
// (the HDMI / DAL owner, reserved, presentation open, never mutated), its memory policy and its DCF pin. The engine's first transaction of
// such a boot runs under THAT owner (one owner per boot: the memory policy holds it), see Dp160Trial::adopt_foreign.
static bool dpForeignHold(uint32_t *token, n48dpmem::State *memory, n48fixed::State *policy);
static void dpForeignHoldRefresh(const n48dpmem::State &memory, const n48fixed::State &policy);

namespace dpprod {
static uint32_t gSecond = 0;   // sticky for the boot once an operation ran for the second display (a running pair must keep its producer)
inline bool second() { return __atomic_load_n(&gSecond, __ATOMIC_ACQUIRE) != 0u; }
inline void latch(bool target) { if (target) __atomic_store_n(&gSecond, 1u, __ATOMIC_RELEASE); }

// ---- the instance-1 environment of the producer machine ----
struct Env2 {
    bool take_back(uint64_t *a, uint64_t *n) { uint32_t why = 0; return sxEngineTakeBack(a, n, &why); }
    bool held() const { return sxEngineHeld(); }
    bool acquired() const { return sxEngineAcquired(); }
    bool paired(bool on) { return sxEnginePaired(on); }
    void release() { sxEngineRelease(); }
    n48eprod::Live pair_live() const {
        struct dcn41_pair_sample raw{};
        if (dcn41_pair_sample(&gDcn.d, 1u, 1u, 3u, &raw) != DCN41_OK) return n48eprod::Live::Invalid;
        return n48eprod::pair_live(n48eprod::Pair{ raw.valid, { raw.pending[0], raw.pending[1] }, { raw.current[0], raw.current[1] },
                                                   { raw.earliest[0], raw.earliest[1] } }, gSurfaceA);
    }
    // Both halves readable under OTG1 (the pair while the bundle presents its own slots on it: the addresses are the bundle's).
    bool pair_valid() const { struct dcn41_pair_sample raw{}; return dcn41_pair_sample(&gDcn.d, 1u, 1u, 3u, &raw) == DCN41_OK && raw.valid; }
    bool single_on(uint64_t a) const { return sxEngineSingleOn(a); }
    bool retake() { return sxEngineRetake(); }
    static uint64_t gSurfaceA;
};
uint64_t Env2::gSurfaceA = 0;
static Env2 gEnv2;
static n48eprod::Producer<Env2> gProd2{ gEnv2 };
inline uint64_t surfaceA() { return gProd2.surface(); }       // instance 1's surface A and its allocation, after the take-back
inline uint64_t allocA() { return gProd2.allocation(); }
constexpr uint32_t kRef2Slot = 0xFFFFu;   // the instance-1 producer's reference (no N1C session has this slot)
inline amdgpu::N1cRef ref2() { return amdgpu::N1cRef{ kRef2Slot, (uint32_t)n48eprod::kSession }; }
inline bool is2(const amdgpu::N1cRef &r) { return second() && r.slot == kRef2Slot && r.id == (uint32_t)n48eprod::kSession; }
inline IOReturn rc(bool ok) { return ok ? kIOReturnSuccess : kIOReturnNotReady; }

// ---- the producer (amdgpu::n1c_dp_*) ----
inline IOReturn n1c_dp_pause_owner(uint32_t gen, amdgpu::N1cRef *ref, n48dp_msg *tok) {
    if (!second()) return amdgpu::n1c_dp_pause_owner(gen, ref, tok);
    if (!ref || !tok) return kIOReturnBadArgument;
    *ref = ref2();
    return rc(gProd2.owner(gen, tok));
}
inline IOReturn n1c_dp_pause_request(const amdgpu::N1cRef &r, const n48dp_msg *owner, uint64_t deadlineNs, n48dp_msg *out) {
    if (!is2(r)) return amdgpu::n1c_dp_pause_request(r, owner, deadlineNs, out);
    if (!owner || !out) return kIOReturnBadArgument;
    const bool ok = gProd2.request(*owner, ::now_ns(), deadlineNs, out);
    Env2::gSurfaceA = gProd2.surface();
    return rc(ok);
}
inline bool n1c_dp_pause_drained(const amdgpu::N1cRef &r, const n48dp_msg &t) { return is2(r) ? gProd2.drained(t) : amdgpu::n1c_dp_pause_drained(r, t); }
inline IOReturn n1c_dp_pause_control(const amdgpu::N1cRef &r, uint64_t op, const n48dp_msg *in, n48dp_msg *out, IOService *provider) {
    if (!is2(r)) return amdgpu::n1c_dp_pause_control(r, op, in, out, provider);
    if (!in || !out) return kIOReturnBadArgument;
    if (op == N48DP_FAULT) { gProd2.fault(in->fault); *out = gProd2.msg(); return kIOReturnSuccess; }
    if (op == N48DP_POLL) return rc(gProd2.poll(*in, out));
    return kIOReturnUnsupported;
}
inline IOReturn n1c_dp_pause_resume(const amdgpu::N1cRef &r, const n48dp_msg *t, n48dp_msg *out) {
    if (!is2(r)) return amdgpu::n1c_dp_pause_resume(r, t, out);
    return t && out ? rc(gProd2.resume(*t, out)) : kIOReturnBadArgument;
}
inline bool n1c_dp_abort_begin(const amdgpu::N1cRef &r, const n48dp_msg &t, uint32_t lease, uint64_t endUs) {
    return is2(r) ? gProd2.abort_owned(t) : amdgpu::n1c_dp_abort_begin(r, t, lease, endUs);
}
inline bool n1c_dp_abort_owned(const amdgpu::N1cRef &r, const n48dp_msg &t, uint32_t lease) { return is2(r) ? gProd2.abort_owned(t) : amdgpu::n1c_dp_abort_owned(r, t, lease); }
inline bool n1c_dp_abort_resume(const amdgpu::N1cRef &r, const n48dp_msg &t, uint32_t lease) { return is2(r) ? gProd2.abort_resume(t) : amdgpu::n1c_dp_abort_resume(r, t, lease); }
inline bool n1c_dp_pause_diagnose(const amdgpu::N1cRef &r, const n48dp_msg &t, amdgpu::N1cDpPauseDiag *d) {
    if (!is2(r)) return amdgpu::n1c_dp_pause_diagnose(r, t, d);
    if (!d) return false;
    *d = amdgpu::N1cDpPauseDiag{};
    d->phase = gProd2.msg().phase; d->fault = gProd2.msg().fault; d->generation = gProd2.msg().generation; d->request = gProd2.msg().request;
    d->mask = (uint32_t)gProd2.phase() << 24;      // the machine's phase (n48eprod::Phase) in the top byte
    return true;
}
inline IOReturn n1c_dp_protected_ranges(const amdgpu::N1cRef &r, const n48dp_msg &t, amdgpu::N1cDpRange out[3], uint32_t *count) {
    if (!is2(r)) return amdgpu::n1c_dp_protected_ranges(r, t, out, count);
    if (!out || !count || !gProd2.drained(t)) return kIOReturnNotReady;
    out[0] = amdgpu::N1cDpRange{ gProd2.surface(), gProd2.allocation() }; *count = 1u;
    return kIOReturnSuccess;
}
inline IOReturn n1c_dp_snapshot_prepare(const amdgpu::N1cRef &r, const n48dp_msg &t, uint64_t src, uint32_t pitch, uint32_t w, uint32_t h, amdgpu::N1cDpSnapshot *s) {
    if (!is2(r)) return amdgpu::n1c_dp_snapshot_prepare(r, t, src, pitch, w, h, s);
    if (!s) return kIOReturnBadArgument;
    n48eprod::Range rg{}; uint64_t img = 0;
    if (!gProd2.snapshot(t, src, pitch, w, h, &rg, &img)) return kIOReturnNotReady;
    *s = amdgpu::N1cDpSnapshot{};
    s->range = amdgpu::N1cDpRange{ rg.mc, rg.bytes }; s->sourceMC = src; s->imageBytes = img;
    s->epoch = t.epoch; s->session = t.session; s->request = t.request; s->generation = (uint32_t)t.generation; s->pitch = pitch; s->width = w; s->height = h;
    return kIOReturnSuccess;
}
// No copy for instance 1: the engine scans A itself (the caller skips its SDMA copy, navi48_dp_linktest.inc capture).
inline IOReturn n1c_dp_snapshot_mark_copy(const amdgpu::N1cRef &r, const n48dp_msg &t, const amdgpu::N1cDpSnapshot &s) {
    return is2(r) ? rc(gProd2.snapshot_healthy(t) && s.range.mc == gProd2.surface()) : amdgpu::n1c_dp_snapshot_mark_copy(r, t, s);
}
inline IOReturn n1c_dp_snapshot_seal(const amdgpu::N1cRef &r, const n48dp_msg &t, const amdgpu::N1cDpSnapshot &s, const ::Navi48DpSnapshotCopyReport &c) {
    return is2(r) ? rc(gProd2.snapshot_healthy(t) && s.range.mc == gProd2.surface()) : amdgpu::n1c_dp_snapshot_seal(r, t, s, c);
}
inline IOReturn n1c_dp_snapshot_activate(const amdgpu::N1cRef &r, const n48dp_msg &t, const amdgpu::N1cDpSnapshot &s, uint64_t hold) {
    return is2(r) ? rc(gProd2.snapshot_healthy(t) && s.range.mc == gProd2.surface()) : amdgpu::n1c_dp_snapshot_activate(r, t, s, hold);
}
inline bool n1c_dp_snapshot_healthy(const amdgpu::N1cRef &r, const n48dp_msg &t, const amdgpu::N1cDpSnapshot &s) {
    return is2(r) ? gProd2.snapshot_healthy(t) && s.range.mc == gProd2.surface() : amdgpu::n1c_dp_snapshot_healthy(r, t, s);
}
inline IOReturn n1c_dp_frame_prepare(const amdgpu::N1cRef &r, const n48dp_msg &t, const amdgpu::N1cDpSnapshot &s, amdgpu::N1cDpFramePool *p) {
    if (!is2(r)) return amdgpu::n1c_dp_frame_prepare(r, t, s, p);
    if (!p) return kIOReturnBadArgument;
    n48eprod::Range rg[3]{};
    if (!gProd2.pool(t, rg)) return kIOReturnNotReady;
    *p = amdgpu::N1cDpFramePool{};
    for (unsigned i = 0; i < 3u; ++i) { p->range[i] = amdgpu::N1cDpRange{ rg[i].mc, rg[i].bytes }; p->stagingMC[i] = 0u; }
    p->epoch = t.epoch; p->session = t.session; p->request = t.request; p->generation = (uint32_t)t.generation;
    p->pitch = s.pitch; p->width = s.width; p->height = s.height; p->initialSlot = 0u;
    return kIOReturnSuccess;
}
inline IOReturn n1c_dp_frame_activate(const amdgpu::N1cRef &r, const n48dp_msg &t, const amdgpu::N1cDpFramePool &p, uint64_t hold) {
    return is2(r) ? rc(p.range[0].mc == gProd2.surface() && gProd2.activate(t)) : amdgpu::n1c_dp_frame_activate(r, t, p, hold);
}
inline bool n1c_dp_frame_healthy(const amdgpu::N1cRef &r, const n48dp_msg &t, const amdgpu::N1cDpFramePool &p) {
    return is2(r) ? p.range[0].mc == gProd2.surface() && gProd2.frame_healthy(t) : amdgpu::n1c_dp_frame_healthy(r, t, p);
}
inline IOReturn n1c_dp_frame_return_begin(const amdgpu::N1cRef &r, const n48dp_msg &t, uint64_t deadlineNs) {
    return is2(r) ? rc(gProd2.return_begin(t)) : amdgpu::n1c_dp_frame_return_begin(r, t, deadlineNs);
}
inline bool n1c_dp_frame_return_owned(const amdgpu::N1cRef &r, const n48dp_msg &t) { return is2(r) ? gProd2.return_owned(t) : amdgpu::n1c_dp_frame_return_owned(r, t); }
inline bool n1c_dp_frame_return_ready(const amdgpu::N1cRef &r, const n48dp_msg &t) { return is2(r) ? gProd2.return_owned(t) : amdgpu::n1c_dp_frame_return_ready(r, t); }
inline IOReturn n1c_dp_frame_return_resume(const amdgpu::N1cRef &r, const n48dp_msg &t) { return is2(r) ? rc(gProd2.return_resume(t)) : amdgpu::n1c_dp_frame_return_resume(r, t); }
inline IOReturn n1c_dp_round_rearm(const amdgpu::N1cRef &r) { return is2(r) ? rc(gProd2.phase() == n48eprod::Phase::Owned) : amdgpu::n1c_dp_round_rearm(r); }
// The cursor engine is not the second display's yet (stage 4d): its storage is refused, so the engine's cursor stays off there.
inline IOReturn n1c_dp_cursor_prepare(const amdgpu::N1cRef &r, const n48dp_msg &t, amdgpu::N1cDpCursorStorage *s) {
    return is2(r) ? kIOReturnUnsupported : amdgpu::n1c_dp_cursor_prepare(r, t, s);
}
inline bool n1c_dp_cursor_upload(const amdgpu::N1cRef &r, const n48dp_msg &t, const amdgpu::N1cDpCursorStorage &s, unsigned set, const uint32_t *img) {
    return is2(r) ? false : amdgpu::n1c_dp_cursor_upload(r, t, s, set, img);
}

// ---- the scan hold and pair (scanDp*): instance 1 under the producer machine ----
// The hold of instance 1 is the producer's: taken in pause_request, released by activate / resume / return_resume.
inline bool held2() { return gProd2.phase() != n48eprod::Phase::Faulted && sxEngineHeld() && !sxEngineAcquired(); }
inline bool scanDpPauseReserve(uint32_t g, uint32_t l) { return second() ? true : n48dcn::scanDpPauseReserve(g, l); }
inline bool scanDpHoldBegin(uint32_t g, uint32_t l, bool *pendingOnly, bool round) {
    if (!second()) return n48dcn::scanDpHoldBegin(g, l, pendingOnly, round);
    if (pendingOnly) *pendingOnly = false;
    return held2() && gProd2.phase() == n48eprod::Phase::Held;
}
inline bool scanDpHoldMarkMutation(uint32_t g) { return second() ? held2() : n48dcn::scanDpHoldMarkMutation(g); }
inline bool scanDpHoldHealthy(uint32_t g) {
    if (!second()) return n48dcn::scanDpHoldHealthy(g);
    const n48eprod::Phase p = gProd2.phase();
    return p == n48eprod::Phase::Active ? !sxEngineHeld() : held2();      // after the pair: the bundle presents (no hold); before: held
}
inline void scanDpHoldFault(uint32_t g) { if (second()) gProd2.fault(N48DP_F_GPU_UNKNOWN); else n48dcn::scanDpHoldFault(g); }
inline bool scanDpHoldCancelUnwritten(uint32_t g) {
    if (!second()) return n48dcn::scanDpHoldCancelUnwritten(g);
    n48dp_msg out{};
    return gProd2.phase() == n48eprod::Phase::Held && gProd2.resume(gProd2.msg(), &out);
}
// The round fact "the scan table is still protected (returned, not released)". The main display's hold keeps blocking a stop after a
// return. The second display's producer has given the single plane back to the bundle by then and is Owned (its gate attached, no
// transaction open): that is the state a second round starts from (Producer::request). First second round tried 10 Dec 2026: this was
// the only wanted fact missing (facts 0x43ca7f).
inline bool scanDpRoundKept() { return second() ? gProd2.phase() == n48eprod::Phase::Owned : n48dcn::scanDpHoldBlocksStop(); }
inline bool scanDpHoldBlocksStop() { return second() ? gProd2.phase() != n48eprod::Phase::Idle && gProd2.phase() != n48eprod::Phase::Owned : n48dcn::scanDpHoldBlocksStop(); }
// The mode executor wrote A into both halves with checked register IO, not the flip helper: associate the expected address with HUBP1
// and HUBP3 (as n48dppair::prepare does for the main pair), so the pending test compares EARLIEST_INUSE against it. Bookkeeping only:
// the readback (pair_live) decides. The plane is held (no Present of the bundle touches these fields).
inline bool pairExpect2(uint64_t a) {
    if (!held2() || a == 0u || a != gProd2.surface()) return false;
    gDcn.d.hubp_request_addr[1] = a; gDcn.d.hubp_request_addr[3] = a; gDcn.d.hubp_request_valid[1] = 1; gDcn.d.hubp_request_valid[3] = 1;
    return true;
}
inline bool scanDpPrivatePrepare(uint32_t g, uint32_t l, const uint64_t mc[3], uint32_t slot) {
    return second() ? mc && slot == 0u && pairExpect2(mc[0]) : n48dcn::scanDpPrivatePrepare(g, l, mc, slot);
}
// 3 = the pair is live, 2 = not settled yet (poll), 0 = wrong.
// Stage 6 (first return trial, 10 Dec 2026: facts 0xe3e, "return not ready"): once the engine is live (Active) the bundle presents its OWN
// slots on the pair, so "both halves scan A" (pair_live) can no longer hold. The live pair is healthy then when the producer is Active,
// the engine holds nothing and both halves read back; "on A, settled" is the rule before the activation and after the return's take-back.
inline uint32_t pairState2() {
    if (gProd2.phase() == n48eprod::Phase::Active) return !sxEngineHeld() && gEnv2.pair_valid() ? 3u : 0u;
    switch (gEnv2.pair_live()) { case n48eprod::Live::Ok: return 3u; case n48eprod::Live::Pending: return 2u; default: return 0u; }
}
// As the main pair's activation (scanDpPairActivate): once both halves scan A settled, the presentation admission of the lease opens again
// (the engine's producer_resume requires its owner). Polled by the engine while the pair is still settling (state 2): nothing changes then.
inline bool pairActivate2(uint32_t l) {
    if (!held2() || !gProd2.pair_ready()) return false;
    return gHdmiLease.presentation_owner(l) || gHdmiLease.open_present_again(l);
}
// The engine's producer is live on the pair (its "original source" is surface A, which the bundle never writes while it presents slots).
inline bool frameLive2(const n48dp_msg &t) { return second() && gProd2.frame_healthy(t); }
inline bool scanDpPrivateActivate(uint32_t g, uint32_t l) { return second() ? pairActivate2(l) : n48dcn::scanDpPrivateActivate(g, l); }
inline uint32_t scanDpPairState(uint32_t g, uint32_t l) { return second() ? pairState2() : n48dcn::scanDpPairState(g, l); }
inline void scanDpPairDiag(uint32_t g, uint32_t l, uint32_t out[5]) {
    if (!second()) { n48dcn::scanDpPairDiag(g, l, out); return; }
    out[0] = (uint32_t)gProd2.phase(); out[1] = pairState2(); out[2] = sxEngineHeld() ? 1u : 0u; out[3] = sxEngineAcquired() ? 1u : 0u; out[4] = 0u;
}
inline bool scanDpPairPrepare(uint32_t g, uint32_t l, uint64_t mc, bool q) { return second() ? q && pairExpect2(mc) : n48dcn::scanDpPairPrepare(g, l, mc, q); }
inline bool scanDpPairActivate(uint32_t g, uint32_t l) { return second() ? pairActivate2(l) : n48dcn::scanDpPairActivate(g, l); }
inline bool scanDpPairHealthy(uint32_t g, uint32_t l) { return second() ? pairState2() == 3u : n48dcn::scanDpPairHealthy(g, l); }
inline bool scanDpPrivateResumeSingle(uint32_t g, uint32_t l, uint64_t mc, uint32_t pitch) {
    return second() ? gProd2.phase() == n48eprod::Phase::Returning && held2() && mc == gProd2.surface() && pitch == 15360u && sxEngineSingleOn(mc)
                    : n48dcn::scanDpPrivateResumeSingle(g, l, mc, pitch);
}
inline bool scanDpReturnAdmission(uint32_t g, uint32_t l) { return second() ? gProd2.phase() == n48eprod::Phase::Returning && held2() : n48dcn::scanDpReturnAdmission(g, l); }
inline bool scanDpReturnedHealthy(uint32_t g, uint32_t l) { return second() ? gProd2.phase() == n48eprod::Phase::Owned : n48dcn::scanDpReturnedHealthy(g, l); }
inline bool scanDpAbortObserve(uint32_t g, uint32_t l, uint64_t src) { return second() ? held2() && src == gProd2.surface() : n48dcn::scanDpAbortObserve(g, l, src); }
inline bool scanDpAbortAdmission(uint32_t g, uint32_t l, uint64_t src) { return second() ? held2() && src == gProd2.surface() : n48dcn::scanDpAbortAdmission(g, l, src); }
}  // namespace dpprod
