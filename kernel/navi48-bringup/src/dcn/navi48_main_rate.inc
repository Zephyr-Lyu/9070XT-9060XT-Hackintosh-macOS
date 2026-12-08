// 0.1.5 (global monitor modes, step 2b): the refresh rate of the MAIN display when its monitor is NOT the qualified one, on any RDNA4 card.
// 0.1.108: ON by default on every card (NVRAM navi48-nomainrates=1 = off; before: only with NVRAM navi48-mainrates=1). Read once by the native boot. Included after navi48_dp2_model.inc, inside n48dcn.
//
// What it is: the second display's engine (navi48_dp2_rate.inc, proven at 120 / 144 / 165 Hz) run for PIPE 0. The step list is
// n48dp2r::build(..., pipe 0, lanes) (host test tests/g1: the pipe-1 plans are unchanged, the pipe-0 plans name no pipe-1 register);
// the writer, the executor and the allow-list are dp2e's; only the pipe's own registers differ: OTG0 (frame counter, control), HUBP0,
// DP DTO0, and the main connector (virtual connector 1: the register accessors exchange it with the real one, n48_portswap).
// The mode table is the monitor's own (n48dp2m::build_modes_base on its EDID, boot mode = id 1 = the EDID timing OTG0 scans: 0.1.108,
// n48dp2m::scanned_base; before, only the preferred one), each row with the display model's image for pipe 0 at the clocks the card runs NOW.
// The link is never retrained (the firmware's link stays): only rates the trained link carries are offered.
// Nothing here runs for the qualified monitor (dpMainForeign() false) or without the switch.
// 0.1.116 (navi48_main_depth_pure.h): "the trained link carries" counts the depth the firmware's stream REALLY has (a 10 bpc stream on
// HBR2 x 4 carries 576000 kHz, not 720000): a rate that fits only at 8 bpc is listed and its change sets the stream to 8 bpc (the way back
// and every later change to a rate that fits set the firmware's depth again). NVRAM navi48-mainnodepth=1 = such rates are not listed.
namespace {
struct MainRates {
    uint32_t on = 0, ready = 0, rate = 0;           // switch, table published, the id OTG0 is verified to scan (0 = unknown)
    uint32_t linkKhz = 0, lanes = 0, dppKhz = 0, dispKhz = 0;
    uint32_t seenChanges = 0, tries = 0; uint64_t nextAtNs = 0;
    uint32_t changes = 0, failures = 0, gaveUp = 0;
    n48dp2r::Table tb{};
    n48dp2r::Image boot{};                           // pipe 0's 40 model fields at the boot mode, captured before the first change
    Edid::DetailedTiming base{};
    uint32_t fwBpc = 0, depthMixed = 0, s3Depth = 0;              // 0.1.116: the firmware stream's depth (0 = not understood); 1 = some row runs at another depth
    uint8_t bpc[n48mainrates::kMaxRows + 1u] = {};   // per rate id: the depth its stream runs at
};
MainRates gMain;
uint32_t gMainLower = 1u;                            // 0.1.116: a rate that fits the link only at 8 bpc is listed (NVRAM navi48-mainnodepth=1 = 0)
volatile uint32_t gMainBusy = 0;                     // a change is running: no vblank sample of the main display, no second change
thread_call_t gMainCall = nullptr;
volatile uint32_t gMainClosing = 0;
volatile uint32_t gMainS3Hold = 0;                   // 0.1.152: a system sleep / resume runs: the tick changes nothing (mainS3Hold)
uint32_t gMainS3ClockLow = 0;                        // 0.1.152: after a resume the display clocks came back lower than at boot: the boot mode stays
constexpr uint32_t kMainConn = 1u;                   // the main display's VIRTUAL connector (n48_portswap exchanges it with the real one)
constexpr uint32_t kOtg0Control = 0x1b43u, kOtg0Frame = 0x1b4du, kHubp0Cntl = 0x05f4u, kDto0Modulo = 0x82u;
inline n48dp2::Regs mainRegs() { return n48dp2::regs(kMainConn); }
bool mRegOwned(void *) { return gDcn.dev && gDcn.armed; }
bool mRegRead(void *, uint32_t a, uint32_t *w) { if (!gDcn.dev || uint64_t(a) >= gDcn.dev->rmmioSize / 4) return false; *w = dcn_rreg(&gDcn, a); return *w != UINT32_MAX; }
// The display / DPP clocks the card runs now (DFS / DENTIST readback, the prehold's snapshot). false = not readable or not settled.
bool mainClocks(uint32_t &dispKhz, uint32_t &dppKhz) {
    dispKhz = dppKhz = 0u;
    if (!gDcn.dev) return false;
    const n48shared::Registers r{nullptr, gDcn.seg[1], gDcn.dev->rmmioSize / 4, mRegOwned, mRegRead, nullptr};
    n48shared::Snapshot s{};
    if (!r.snapshot(s) || !s.clock.ok || !s.clock.dentAgree || !s.clock.chgDone) return false;
    dispKhz = s.clock.dispKhz; dppKhz = s.clock.dppKhz;
    return dispKhz != 0u && dppKhz != 0u;
}
// The model's image for a timing on pipe 0: the main display alone, or beside the second display at the rate it scans now.
bool main_plan(const Edid::DetailedTiming &t, n48dp2r::Image &img) {
    n48dml_stream s[2]; n48dml_clocks c{};
    unsigned n = 1u;
    s[0] = n48dml_stream{ t.hActive, t.vActive, t.hTotal(), t.vTotal(), t.hSyncOffset, t.vSyncOffset, t.hSyncWidth, t.pixelClockKHz, 1u, 0u, 0u, 8u, 2u };
    Edid::DetailedTiming t2{};
    if (dp2e::slot_up() && dp2e::gRateMode && n48dp2r::timing(dp2e::gModes, dp2e::gRateMode, t2)) {      // 0.1.111: also the adopted HdmiC display
        s[1] = n48dml_stream{ t2.hActive, t2.vActive, t2.hTotal(), t2.vTotal(), t2.hSyncOffset, t2.vSyncOffset, t2.hSyncWidth, t2.pixelClockKHz, 1u, 0u, 0u, 8u, 2u };
        n = 2u;
    } else if (dpSecondPipe1()) {      // 0.1.93: pipe 1 holds the HDMI monitor on PHY C (RX 9060 XT), always the 1080p60 raster (VIC 16)
        s[1] = n48dml_stream{ 1920u, 1080u, 2200u, 1125u, 88u, 4u, 44u, 148500u, 1u, 0u, 0u, 8u, 2u };
        n = 2u;
    }
    c = n48dml_clocks{ gMain.dispKhz, { gMain.dppKhz, n == 2u ? n48dp2r::kPipe1DppKhz : gMain.dppKhz } };
    n48dml_out *o = (n48dml_out *)IOMalloc(sizeof(n48dml_out));
    if (!o) return false;
    const n48dml_mem mem = { dp2e::dml_alloc, dp2e::dml_release };
    int rc = n48dml_run(s, n, &c, &mem, o);
    bool ok = rc == N48DML_OK && n48dp2r::image_from_model(o->stream[0], t, img, gMain.dppKhz);
    if (ok) {      // support with the detile buffer pipe 0 really has at boot (192 KiB, DET0_CTRL 0x303), as the second display's run 2
        c.det_kb[0] = n48dp2r::kPipe1DetKb; c.det_kb[1] = n48dp2r::kPipe1DetKb;
        rc = n48dml_run(s, n, &c, &mem, o);
        ok = rc == N48DML_OK && n48dp2r::top_ok(o->stream[0], gMain.dppKhz);
    }
    IOFree(o, sizeof(n48dml_out));
    return ok;
}
// pipe 0's 40 model fields, read twice (they must not move). They describe the boot mode as the card's FIRMWARE programmed it.
// 0.1.100: on an RX 9060 XT the first change ever asked for stopped here (rc 19 reason 41, nothing written): the firmware's raster fields are not
// all what this driver would write for the EDID's preferred timing. What decides now:
//   the totals (H_TOTAL, V_TOTAL) must be the boot mode's: anything else is refused as before (how 12);
//   every raster field as the driver writes it: the captured image is the boot image (how 1);
//   only V_TOTAL_MIN / V_TOTAL_MAX differ (the firmware does not use a variable refresh range): those two are set to V_TOTAL (how 2);
//   anything else: the boot image is the display model's image of the boot timing, as for every other row of the table (how 3). The way back
//   to the boot rate is then the driver's own programming of that timing, measured and checked like every change.
// Property Navi48,MainRatesBoot carries what was read, for the next card.
struct MainBoot { uint32_t how, where, mask, raw[16], want[12], dtoPhase, dtoModulo; };
MainBoot gMainBoot;
bool main_capture(n48dp2r::Image &img) {
    n48dp2r::Image a{}, b{};
    gMainBoot = MainBoot{};
    auto done = [&](uint32_t how, bool ok) {
        MainBoot &m = gMainBoot; m.how = how;
        char t[460];
        snprintf(t, sizeof(t), "how %u (where %#x), differing fields %#x; read: H_TOTAL %u V_TOTAL %u V_MIN %u V_MAX %u HSYNC %u-%u VSYNC %u-%u HBLANK %u-%u VBLANK %u-%u, "
                 "polarity %u/%u, VTG %u/%u; expected: %u %u %u %u %u-%u %u-%u %u-%u %u-%u; DP DTO0 phase %u modulo %u",
                 m.how, m.where, m.mask, m.raw[0], m.raw[1], m.raw[2], m.raw[3], m.raw[4], m.raw[5], m.raw[6], m.raw[7], m.raw[8], m.raw[9], m.raw[10], m.raw[11],
                 m.raw[12], m.raw[13], m.raw[14], m.raw[15], m.want[0], m.want[1], m.want[2], m.want[3], m.want[4], m.want[5], m.want[6], m.want[7], m.want[8], m.want[9],
                 m.want[10], m.want[11], m.dtoPhase, m.dtoModulo);
        if (gDcn.owner) gDcn.owner->setProperty("Navi48,MainRatesBoot", t);
        N48LOG("main rates: boot image of pipe 0: %s", t);
        return ok;
    };
    for (int pass = 0; pass < 2; ++pass) {
        n48dp2r::Image &v = pass ? b : a;
        for (unsigned i = 0; i < n48dp2r::kFields; ++i) {
            const n48dp2r::Field f = n48dp2r::field_p(0u, i);
            const uint32_t r = dp2e::rd(f.reg);
            if (r == 0xffffffffu) { gMainBoot.where = ((uint32_t)pass << 8) | i; return done(10u, false); }
            v.bits[i] = r & f.mask;
        }
        v.valid = true;
    }
    for (unsigned i = 0; i < n48dp2r::kFields; ++i) if (a.bits[i] != b.bits[i]) { gMainBoot.where = i; return done(11u, false); }
    const Edid::DetailedTiming &t = gMain.base;
    auto f = [&](unsigned i) { return a.bits[i] >> n48dp2r::field(i).shift; };
    const uint32_t ht = t.hTotal(), vt = t.vTotal();
    const uint32_t want[12] = { ht - 1u, vt - 1u, vt - 1u, vt - 1u, 0u, (uint32_t)t.hSyncWidth, 0u, (uint32_t)t.vSyncWidth,
                                ht - t.hSyncOffset, ht - t.hSyncOffset - t.hActive, vt - t.vSyncOffset, vt - t.vSyncOffset - t.vActive };
    for (unsigned i = 0; i < 12u; ++i) { gMainBoot.raw[i] = f(24u + i); gMainBoot.want[i] = want[i]; if (gMainBoot.raw[i] != want[i]) gMainBoot.mask |= 1u << i; }
    for (unsigned i = 12u; i < 16u; ++i) gMainBoot.raw[i] = f(24u + i);
    gMainBoot.dtoPhase = dp2e::rd(dp2e::abs1(kDto0Modulo - 1u)); gMainBoot.dtoModulo = dp2e::rd(dp2e::abs1(kDto0Modulo));
    if (gMainBoot.mask & 3u) return done(12u, false);                                     // OTG0 is not at the boot mode's totals
    if (!gMainBoot.mask && n48dp2r::image_matches(a, t)) { img = a; return done(1u, true); }
    if (!(gMainBoot.mask & ~0xcu)) {                                                       // V_TOTAL_MIN / V_TOTAL_MAX alone
        a.bits[26] = (vt - 1u) << n48dp2r::field(26).shift; a.bits[27] = (vt - 1u) << n48dp2r::field(27).shift;
        if (n48dp2r::image_matches(a, t)) { img = a; return done(2u, true); }
    }
    n48dp2r::Image m{};
    if (main_plan(t, m) && n48dp2r::image_matches(m, t)) { img = m; return done(3u, true); }
    return done(13u, false);
}
// The main RDNA4FB service (exactly one, on our PCI device), retained; nullptr when none.
IOService *main_fb() {
    if (!gDcn.owner) return nullptr;
    auto *pci = gDcn.owner->getProvider(); if (!pci) return nullptr;
    auto *it = pci->getChildIterator(gIOServicePlane); if (!it) return nullptr;
    IOService *fb = nullptr; unsigned found = 0;
    while (auto *o = it->getNextObject()) if (auto *s = OSDynamicCast(IOService, o)) if (s->metaCast("RDNA4FB")) { ++found; if (!fb) { fb = s; fb->retain(); } }
    it->release();
    if (found != 1u || !fb || fb->isInactive() || fb->getProvider() != pci) { if (fb) fb->release(); return nullptr; }
    return fb;
}
bool main_call(n48mainrates::Msg &q, n48mainrates::Msg &r) {
    IOService *fb = main_fb(); if (!fb) return false;
    bool ok = false;
    if (const OSSymbol *sym = OSSymbol::withCString(N48_MAIN_RATES_FUNCTION)) {
        r = n48mainrates::Msg{};
        ok = fb->callPlatformFunction(sym, false, gDcn.owner, &q, &r, nullptr) == kIOReturnSuccess && r.version == n48mainrates::kVersion && r.size == sizeof(r);
        sym->release();
    }
    fb->release();
    return ok;
}
void main_publish_now(uint32_t id, uint32_t milliHz) {
    auto *q = IONew(n48mainrates::Msg, 1), *r = IONew(n48mainrates::Msg, 1);
    if (q && r) { *q = n48mainrates::Msg{}; q->op = n48mainrates::OpNow; q->now = id; q->nowMilliHz = milliHz; (void)main_call(*q, *r); }
    if (q) IODelete(q, n48mainrates::Msg, 1);
    if (r) IODelete(r, n48mainrates::Msg, 1);
}
}  // namespace

bool mainRateBusy() { return __atomic_load_n(&gMainBusy, __ATOMIC_ACQUIRE) != 0u; }
// 0.1.154 (navi48_dcn.hpp): read only. The depth comes from the stream's own registers (DP_PIXEL_FORMAT + MSA), whatever set it last.
bool mainHdrLook(uint32_t *bpc, bool *onePipe) {
    using namespace dp2e;
    if (bpc) *bpc = 0u;
    if (onePipe) *onePipe = gMain.ready != 0u;
    if (!dpMainForeign() || !gDcn.dev || !gDcn.armed) return false;
    if (mainRateBusy() || __atomic_load_n(&gMainS3Hold, __ATOMIC_ACQUIRE)) return false;
    const n48dp2::Regs R0 = mainRegs();
    const uint32_t fmt = rd(abs2(R0.kPixelFormat)), col = rd(abs2(R0.kMsaColorimetry));
    const uint32_t b = (fmt == UINT32_MAX || col == UINT32_MAX) ? n48maindepth::kUnknown : n48maindepth::stream_bpc(fmt, col);
    if (bpc && b != n48maindepth::kUnknown) *bpc = b;
    return true;
}

// The change. Everything in the report (the second display's report type: its rate_* fields). out->rc 0 = OTG0 scans `mode`.
void mainRateSet(uint32_t mode, struct ::Navi48Dp2Report *out) {
    using namespace dp2e;
    const uint64_t t0 = us_now();
    *out = {}; out->version = 1; out->connector = kMainConn;
    out->rate_want = mode; out->rate_from = gMain.rate; out->rate_now = gMain.rate; out->stage = 50;
    if (!gMain.ready || !dpMainForeign() || !n48dp2r::find(gMain.tb, mode)) { out->rc = N48DP2_BAD_ARG; out->reason = 50; return; }
    if (mode == gMain.rate) { out->rc = N48DP2_OK; return; }
    if (__atomic_exchange_n(&gMainBusy, 1u, __ATOMIC_ACQ_REL)) { out->rc = N48DP2_BUSY; out->reason = 1; return; }
    // 0.1.152: the Dekker pair of mainS3Hold (it raises the hold, then waits for busy to fall; this raises busy, then reads the hold)
    if (__atomic_load_n(&gMainS3Hold, __ATOMIC_SEQ_CST) || gMainS3ClockLow) { __atomic_store_n(&gMainBusy, 0u, __ATOMIC_RELEASE); out->rc = N48DP2_BUSY; out->reason = gMainS3ClockLow ? 4u : 3u; return; }
    if (!dpOperationAcquire()) { __atomic_store_n(&gMainBusy, 0u, __ATOMIC_RELEASE); out->rc = N48DP2_BUSY; out->reason = 2; return; }
    struct Unlock { ~Unlock() { __atomic_store_n(&gDpLtBusy, 0u, __ATOMIC_RELEASE); __atomic_store_n(&gMainBusy, 0u, __ATOMIC_RELEASE); } } unlock;
    vrrSuspendPipe(0u, "a foreign monitor's rate change");   // 0.1.149
    // 0.1.154: the HDR packet (a secondary stream) off before the stream stops, as before every rate transition of the qualified monitor;
    // the HDR look sends it again when the change is over and the hold has passed. Nothing is written while HDR is off.
    { dcn41_dp_hdr_state hs {};
      if (dcn41_dp_hdr_read(&kHdrIo, &hs) == 0 && hs.gsp3_on) {
          dpHdrOffLocked("a foreign monitor's rate change");
          __atomic_store_n(&gHdrHoldUntil, ::now_ns() + kHdrHoldNs, __ATOMIC_RELEASE);
      } else vividBypass("a foreign monitor's rate change"); }
    const n48dp2::Regs R0 = mainRegs();
    RateRun x{ out, t0 + 6000000ull, false, false, 0u };
    const uint32_t otg = rd(abs2(kOtg0Control)), vs = rd(abs2(R0.kVidStream));
    if (gMain.rate == 0u || (otg & 0x10001u) != 0x10001u || (vs & 0x10001u) != 0x10001u) { out->rc = N48DP2_STATE; out->reason = 54; out->reg = abs2(R0.kVidStream); out->value = vs; out->expect = otg; return; }
    if (!gMain.boot.valid) {
        if (gMain.rate != 1u || !main_capture(gMain.boot)) { out->rc = N48DP2_STATE; out->reason = 41; N48LOG("main rates: the boot mode's image could not be captured from pipe 0 (is OTG0 at the boot mode?)"); return; }
        N48LOG("main rates: boot image of pipe 0 captured (%u fields)", n48dp2r::kFields);
    }
    const uint32_t modulo = rd(abs1(kDto0Modulo));
    struct Work { ModeSet::Plan scratch; n48dp2r::Plan plan, back; };
    Work *w = static_cast<Work *>(IOMalloc(sizeof(Work)));
    if (!w) { out->rc = N48DP2_STATE; out->reason = 55; return; }
    const uint32_t from = gMain.rate;
    out->stage = 52;
    const n48dp2r::Why why = n48dp2r::build(gMain.tb, mode, from, modulo, gMain.linkKhz, &gMain.boot, kMainConn, w->scratch, w->plan, nullptr, 0u, 0u, gMain.lanes);
    const n48dp2r::Why whyBack = why == n48dp2r::Why::Ok ? n48dp2r::build(gMain.tb, from, mode, modulo, gMain.linkKhz, &gMain.boot, kMainConn, w->scratch, w->back, nullptr, 0u, 0u, gMain.lanes) : why;
    if (why != n48dp2r::Why::Ok || whyBack != n48dp2r::Why::Ok) {
        out->rc = N48DP2_RATE; out->reason = 60u + (uint32_t)(why != n48dp2r::Why::Ok ? why : whyBack); out->reg = abs1(kDto0Modulo); out->value = modulo; out->expect = gMain.linkKhz;
        N48LOG("main rates: mode %u -> %u: no plan (reason %u; DTO0 modulo %u, link %u kHz x %u lanes)", from, mode, out->reason, modulo, gMain.linkKhz, gMain.lanes);
        IOFree(w, sizeof(Work)); return;
    }
    // 0.1.116: the depth of the target's stream (and of the mode the way back returns to), written while the stream is off. Only for a table in
    // which some rate runs at another depth than the firmware's: every other monitor's plans are the ones of before, step for step.
    if ((gMain.depthMixed || gMain.s3Depth) && !(mode <= n48mainrates::kMaxRows && from <= n48mainrates::kMaxRows &&
                              n48maindepth::depth_steps(w->plan, kMainConn, gMain.bpc[mode]) && n48maindepth::depth_steps(w->back, kMainConn, gMain.bpc[from]))) {
        out->rc = N48DP2_RATE; out->reason = 68;
        N48LOG("main rates: mode %u -> %u: the plan has no place for the stream's depth (%u -> %u bpc): refused, nothing written", from, mode,
               from <= n48mainrates::kMaxRows ? gMain.bpc[from] : 0u, mode <= n48mainrates::kMaxRows ? gMain.bpc[mode] : 0u);
        IOFree(w, sizeof(Work)); return;
    }
    out->stage = 53;
    for (int k = 0; k < 2 && !out->rc; ++k) {                                                                       // both directions judged by the allow-list before the first write
        const n48dp2r::Plan &p = k ? w->back : w->plan;
        for (unsigned i = 0; i < p.count; ++i) {
            const ModeSet::Step &s = p.steps[i].op;
            if (s.op != ModeSet::Op::Write && s.op != ModeSet::Op::Update) continue;
            const char *whyNot = nullptr;
            if (dcn41_allow_classify(n48dp2r::address(s), gDcn.allow.mmio_dwords, nullptr, &whyNot) != DCN41_ALLOW_OK) { out->rc = N48DP2_ALLOW; out->reason = 70; out->reg = n48dp2r::address(s); out->rate_step = i; break; }
        }
    }
    if (out->rc) { N48LOG("main rates: mode %u -> %u refused by the write allow-list (step %u, reg 0x%x)", from, mode, out->rate_step, out->reg); IOFree(w, sizeof(Work)); return; }
    N48LOG("main rates: mode %u -> %u (%u kHz, %u x %u total, %u.%03u Hz); %u steps; DP DTO0 reference %u Hz, link %u kHz x %u lanes", from, mode, w->plan.pix_khz, w->plan.htotal, w->plan.vtotal,
           n48dp2r::milli_hz(w->plan.pix_khz, w->plan.htotal, w->plan.vtotal) / 1000u, n48dp2r::milli_hz(w->plan.pix_khz, w->plan.htotal, w->plan.vtotal) % 1000u, w->plan.count, modulo, gMain.linkKhz, gMain.lanes);
    if (gMain.depthMixed || gMain.s3Depth) N48LOG("main rates: mode %u -> %u: the stream's depth %u -> %u bpc (the firmware's: %u bpc)", from, mode, gMain.bpc[from], gMain.bpc[mode], gMain.fwBpc);
    auto measure = [&](const n48dp2r::Plan &p, uint32_t stage, RateRun &run) -> bool {
        const uint32_t expect = n48dp2r::milli_hz(p.pix_khz, p.htotal, p.vtotal);
        IOSleep(30);
        const uint64_t a = us_now(); const uint32_t f0 = rd(abs2(kOtg0Frame));
        IOSleep(300);
        const uint64_t b = us_now(); const uint32_t f1 = rd(abs2(kOtg0Frame));
        const uint32_t frames = (f1 - f0) & 0xffffffu;
        run.r->rate_frames = frames; run.r->rate_window_us = (uint32_t)(b - a); run.r->rate_expect_mhz = expect; run.r->rate_mhz = n48dp2r::measured_mhz(frames, b - a);
        if (f0 == 0xffffffffu || f1 == 0xffffffffu) return rate_stop(run, stage, 20, abs2(kOtg0Frame), f1);
        return n48dp2r::rate_ok(expect, frames, b - a) || rate_stop(run, stage, 21, abs2(kOtg0Frame), run.r->rate_mhz, expect);
    };
    auto check = [&](RateRun &run) -> bool {
        const uint32_t v = rd(abs2(R0.kVidStream));
        run.r->rate_stream = v; run.r->rate_fifo = rd(abs2(R0.kFifo0)); run.r->rate_hubp = rd(abs2(kHubp0Cntl));
        return ((v & 0x10000u) && (v & 1u)) || rate_stop(run, 56, 30, abs2(R0.kVidStream), v, 0x10001);
    };
    const uint64_t p0 = us_now();
    bool ok = rate_execute(x, w->plan, 54);
    out->rate_plan_us = (uint32_t)(us_now() - p0);
    ok = ok && measure(w->plan, 55, x) && check(x);
    if (ok) { gMain.rate = mode; ++gMain.changes; }
    else {
        ++gMain.failures;
        N48LOG("main rates: mode %u -> %u STOPPED at stage %u reason %u step %u of %u (reg 0x%x value 0x%x expect 0x%x); written %u", from, mode, out->stage, out->reason, out->rate_step, out->rate_steps,
               out->reg, out->value, out->expect, x.mutated ? 1u : 0u);
        if (x.mutated) {
            Navi48Dp2Report *br = IONew(Navi48Dp2Report, 1);
            bool back = false;
            if (br) {
                memset(br, 0, sizeof(*br));
                RateRun y{ br, us_now() + 2500000ull, false, false, 0u };
                back = rate_execute(y, w->back, 57) && measure(w->back, 58, y) && check(y);
                N48LOG("main rates: the way back to mode %u %s (stage %u reason %u step %u; measured %u mHz, expected %u)", from, back ? "is verified" : "FAILED", br->stage, br->reason, br->rate_step, br->rate_mhz, br->rate_expect_mhz);
                IODelete(br, Navi48Dp2Report, 1);
            }
            out->rate_restored = back ? 1u : 0u;
            if (!back) gMain.rate = 0u;      // unknown: every later request is refused
        }
    }
    out->rate_mutated = x.mutated ? 1u : 0u; out->rate_now = gMain.rate;
    if (x.mutated) {      // the main scanout's frame counter and the main vblank sample start again from the new raster
        if (IOLock *l = scan_lock()) { IOLockLock(l); uint32_t raw = 0; if (dcn41_otg_get_frame_count(&gDcn.d, 0u, &raw) == DCN41_OK) (void)n48scan::fc_rebase(gScan.fc, raw); IOLockUnlock(l); }
        gVbl.valid = 0u;
    }
    if (ok) out->rc = N48DP2_OK;
    out->us = us_now() - t0;
    N48LOG("main rates: rc %u; OTG0 scans mode %u (%u frames in %u us = %u mHz, plan %u mHz); stream 0x%08x FIFO 0x%08x HUBP0 0x%08x; steps took %u us, %u optional wait(s) missed; %llu us",
           out->rc, out->rate_now, out->rate_frames, out->rate_window_us, out->rate_mhz, out->rate_expect_mhz, out->rate_stream, out->rate_fifo, out->rate_hubp, out->rate_plan_us, out->rate_soft, (unsigned long long)out->us);
    IOFree(w, sizeof(Work));
}

namespace {
void mainRatesTick(thread_call_param_t, thread_call_param_t) {
    if (__atomic_load_n(&gMainClosing, __ATOMIC_ACQUIRE) || !gMain.ready) return;
    uint32_t delayMs = 500u;
    const bool held = __atomic_load_n(&gMainS3Hold, __ATOMIC_ACQUIRE) != 0u;      // 0.1.152: registers fenced or the resume runs
    auto *q = held ? nullptr : IONew(n48mainrates::Msg, 1), *r = held ? nullptr : IONew(n48mainrates::Msg, 1);
    if (q && r) {
        *q = n48mainrates::Msg{}; q->op = n48mainrates::OpWant;
        if (main_call(*q, *r) && r->wanted >= 1u && r->wanted <= n48mainrates::kMaxRows) {
            const uint64_t now = ::now_ns();
            if (r->changes != gMain.seenChanges) { gMain.seenChanges = r->changes; gMain.tries = 0u; gMain.nextAtNs = 0u; gMain.gaveUp = 0u; }
            const bool settled = now >= r->changedAtNs && now - r->changedAtNs >= n48mainrates::SettleNs && now >= gMain.nextAtNs;
            if (r->wanted != gMain.rate && gMain.rate != 0u && !gMain.gaveUp && !gMainS3ClockLow && settled && n48dp2r::find(gMain.tb, r->wanted)) {
                Navi48Dp2Report *rep = IONew(Navi48Dp2Report, 1);
                if (rep) {
                    N48LOG("main rates: macOS selected mode %u (change %u); OTG0 scans %u: changing", r->wanted, r->changes, gMain.rate);
                    mainRateSet(r->wanted, rep);
                    ++gMain.tries;
                    if (rep->rc == N48DP2_OK) main_publish_now(gMain.rate, rep->rate_mhz);
                    else {
                        if (rep->rate_mutated || gMain.tries >= n48mainrates::MaxTries) gMain.gaveUp = 1u;   // undone (or tried enough): not again for this request
                        gMain.nextAtNs = now + n48mainrates::RetryNs;
                        main_publish_now(gMain.rate, 0u);                                                     // RDNA4FB reports what really scans
                    }
                    char text[300];
                    snprintf(text, sizeof(text), "wanted %u, scans %u: rc %u reason %u (%u mHz measured, %u expected); changes %u, failures %u; stage %u step %u of %u, reg 0x%x value 0x%x expect 0x%x, "
                             "written %u, undone %u; stream 0x%08x", r->wanted, gMain.rate, rep->rc, rep->reason, rep->rate_mhz, rep->rate_expect_mhz, gMain.changes, gMain.failures,
                             rep->stage, rep->rate_step, rep->rate_steps, rep->reg, rep->value, rep->expect, rep->rate_mutated, rep->rate_restored, rep->rate_stream);
                    if (gDcn.owner) gDcn.owner->setProperty("Navi48,MainRates", text);
                    IODelete(rep, Navi48Dp2Report, 1);
                }
            }
        } else delayMs = 2000u;
    }
    if (q) IODelete(q, n48mainrates::Msg, 1);
    if (r) IODelete(r, n48mainrates::Msg, 1);
    if (__atomic_load_n(&gMainClosing, __ATOMIC_ACQUIRE) || gMain.rate == 0u) return;
    uint64_t deadline = 0; clock_interval_to_deadline(delayMs, kMillisecondScale, &deadline);
    thread_call_enter_delayed(gMainCall, deadline);
}
}  // namespace

// From the native boot, once, after a FOREIGN main display went ACTIVE. edid = the main display's EDID as RDNA4FB read it.
// 0 = the table was handed to RDNA4FB and the rate follows macOS; anything else = not started (the reason is logged and in
// Navi48,MainRates). Nothing is written to the card here.
uint32_t mainRatesInit(const uint8_t *edid, uint32_t len) {
    using namespace dp2e;
    if (gMain.ready || !dpMainForeign()) return 1u;
    auto note = [&](uint32_t rc, const char *why) { char t[160]; snprintf(t, sizeof(t), "not started: %s", why); if (gDcn.owner) gDcn.owner->setProperty("Navi48,MainRates", t); N48LOG("main rates: %s", t); return rc; };
    // 0.1.94: every register below goes through the display layer's device context. With ONE monitor nothing had bound it at this point
    // (bind() ran only for a second display): the first read faulted on a null pointer = panic at boot on an RX 9060 XT (0.1.93, 3 Dec 2026).
    if (!gDcn.dev || !gDcn.dev->rmmio || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) return note(13u, "the display layer is not bound");
    if (!edid || len < 128u) return note(2u, "no EDID of the main display");
    // 0.1.108: the base (mode 1) is the timing OTG0 REALLY scans: the EDID's preferred one when the firmware lit that, else whichever of the monitor's
    // own timings has OTG0's active size and totals and gives a standard link clock with the stream's M / N (n48dp2m::scanned_base). Before, a
    // firmware that lit another rate than the preferred one (an LG 2560 x 1440 at 120 Hz on an XFX RX 9070 XT, 4 Dec 2026) meant "not started".
    uint32_t ht1 = 0, vt1 = 0; bool en = false; uint32_t aw = 0, ah = 0;
    if (dcn41_otg_get_active_size(&gLr.d, 0u, &en, &aw, &ah) != DCN41_OK || !en || !aw || !ah) return note(4u, "OTG0 is not scanning");
    if (dcn41_otg_get_totals(&gLr.d, 0u, &ht1, &vt1) != DCN41_OK) return note(5u, "OTG0's totals are not readable");
    // the link the firmware trained: symbol clock from the stream's M / N (M = N x pixel clock / symbol clock), lanes from DP_CONFIG
    const n48dp2::Regs R0 = mainRegs();
    const uint32_t m = rd(abs2(R0.kVidM)) & 0xffffffu, n = rd(abs2(R0.kVidN)) & 0xffffffu, cfg = rd(abs2(R0.kConfig));
    if (!m || !n || m == 0xffffffu || cfg == 0xffffffffu) return note(6u, "the stream's M / N are not readable");
    // the frame rate OTG0 counts now (300 ms, as every rate change measures): it decides between two timings on the same totals
    uint32_t nowMhz = 0u;
    {
        const uint64_t a = us_now(); const uint32_t f0 = rd(abs2(kOtg0Frame));
        IOSleep(300);
        const uint64_t b = us_now(); const uint32_t f1 = rd(abs2(kOtg0Frame));
        if (f0 != 0xffffffffu && f1 != 0xffffffffu && b > a) nowMhz = n48dp2r::measured_mhz((f1 - f0) & 0xffffffu, b - a);
    }
    Edid::DetailedTiming base{}; uint32_t baseSrc = 0u;
    if (!n48dp2m::scanned_base(edid, len, aw, ah, ht1 + 1u, vt1 + 1u, m, n, nowMhz, base, &baseSrc, true)) {
        char t[150]; snprintf(t, sizeof(t), "OTG0 scans %ux%u (total %ux%u, M %u / N %u, %u mHz): none of the EDID's timings", aw, ah, ht1 + 1u, vt1 + 1u, m, n, nowMhz);
        return note(3u, t);
    }
    N48LOG("main rates: OTG0 scans %ux%u, total %ux%u, %u mHz measured = the EDID's %s (%u kHz, %u.%03u Hz)", aw, ah, ht1 + 1u, vt1 + 1u, nowMhz,
           baseSrc == 1u ? "preferred timing" : baseSrc == 2u ? "detailed timing (not the preferred one)" : baseSrc == 3u || baseSrc == 5u ? "CTA detailed timing" : baseSrc == 7u ? "DisplayID timing" : "CTA video code",
           base.pixelClockKHz, base.refreshMilliHz() / 1000u, base.refreshMilliHz() % 1000u);
    const uint32_t linkKhz = (uint32_t)((uint64_t)base.pixelClockKHz * n / m);
    const uint32_t lanesField = cfg & 3u, lanes = lanesField == 3u ? 4u : lanesField == 1u ? 2u : lanesField == 0u ? 1u : 0u;
    const uint32_t link = n48dp2m::std_link_khz(linkKhz);
    if (!link || !lanes) { char t[96]; snprintf(t, sizeof(t), "link not understood (%u kHz from M %u / N %u, lanes field %u)", linkKhz, m, n, lanesField); return note(7u, t); }
    uint32_t dispKhz = 0, dppKhz = 0;
    if (!mainClocks(dispKhz, dppKhz)) return note(8u, "the display clocks are not readable / not settled");
    // 0.1.110: with DisplayID timings read, the firmware's mode can be one that ONE pipe cannot scan (2560x1440 at 240 Hz = 995 MHz: two pipes, ODM).
    // The rate engine programs one pipe: such a display keeps its one mode, as before this version (where its timing was not found at all).
    if (!n48dp2m::one_pipe_base(base.pixelClockKHz, dppKhz)) { char t[120]; snprintf(t, sizeof(t), "the firmware scans %u kHz on more than one pipe (DPPCLK %u kHz)", base.pixelClockKHz, dppKhz); return note(14u, t); }
    gMain.linkKhz = link; gMain.lanes = lanes; gMain.dispKhz = dispKhz; gMain.dppKhz = dppKhz; gMain.base = base;
    // 0.1.116: the depth of the firmware's stream decides what the link carries. Understood only as plain RGB whose MSA names the same depth, and
    // only when the mode the firmware lit fits at it by this rule (else the rule is not this link's: the 24 bpp rule of before, no depth step).
    const uint32_t fmt0 = rd(abs2(R0.kPixelFormat)), col0 = rd(abs2(R0.kMsaColorimetry));
    uint32_t fwBpc = n48maindepth::stream_bpc(fmt0, col0);
    if (fwBpc != n48maindepth::kUnknown && n48maindepth::row_bpc(base.pixelClockKHz, link, lanes, fwBpc, false) != fwBpc) fwBpc = n48maindepth::kUnknown;
    const bool lower = __atomic_load_n(&gMainLower, __ATOMIC_ACQUIRE) != 0u;
    if (fwBpc != n48maindepth::kUnknown)
        N48LOG("main rates: the firmware's stream is RGB %u bpc (DP_PIXEL_FORMAT 0x%08x, MISC0 0x%02x): this link carries %u kHz at that depth, %u kHz at 8 bpc%s", fwBpc, fmt0, col0 >> 24,
               n48maindepth::link_max_khz(link, lanes, fwBpc), n48maindepth::link_max_khz(link, lanes, 8u), lower ? "" : " (NVRAM navi48-mainnodepth=1: no rate at a lower depth)");
    else N48LOG("main rates: the firmware's stream depth is not understood (DP_PIXEL_FORMAT 0x%08x, MSA colorimetry 0x%08x): the 24 bpp rule of before, the depth is never written", fmt0, col0);
    uint8_t bpcOf[n48mainrates::kMaxRows + 1u] = {}; uint32_t mixed = 0u, dropped = 0u;
    // the table: the monitor's own timings of this size that the link carries and the model plans for pipe 0
    n48dp2r::Table *tb = (n48dp2r::Table *)IOMalloc(sizeof(n48dp2r::Table));
    if (!tb) return note(9u, "no memory");
    n48dp2m::build_modes_base(edid, len, base, link, main_plan, *tb, 0u, true);      // 0.1.110: wide = DisplayID + every CTA block
    auto *q = IONew(n48mainrates::Msg, 1), *r = IONew(n48mainrates::Msg, 1);
    uint32_t rc = 0u;
    if (!q || !r) rc = note(9u, "no memory");
    else {
        *q = n48mainrates::Msg{}; q->op = n48mainrates::OpTable;
        for (uint32_t i = 0; i < tb->n && q->count < n48mainrates::kMaxRows; ++i) {
            const n48dp2r::Mode &md = tb->m[i];
            if (md.id > n48mainrates::kMaxRows || md.t.hActive != base.hActive || md.t.vActive != base.vActive) continue;
            const uint32_t rb = n48maindepth::row_bpc(md.t.pixelClockKHz, link, lanes, fwBpc, lower);      // 0.1.116: what this link carries at the stream's depth (before: 24 bpp, whatever the stream)
            if (rb == n48maindepth::kNotListed) {
                ++dropped;
                N48LOG("main rates: %u.%03u Hz (%u kHz) is not listed: the link carries %u kHz at %u bpc", md.t.refreshMilliHz() / 1000u, md.t.refreshMilliHz() % 1000u, md.t.pixelClockKHz,
                       fwBpc != n48maindepth::kUnknown ? n48maindepth::link_max_khz(link, lanes, lower ? 8u : fwBpc) : n48dp2r::link_max_khz(link, lanes), fwBpc != n48maindepth::kUnknown ? (lower ? 8u : fwBpc) : 8u);
                continue;
            }
            bpcOf[md.id] = (uint8_t)rb; if (rb != fwBpc) mixed = 1u;
            n48mainrates::Row &row = q->rows[q->count++];
            row.id = md.id; row.milliHz = md.t.refreshMilliHz(); row.pixKhz = md.t.pixelClockKHz; row.hTotal = md.t.hTotal(); row.vTotal = md.t.vTotal();
            row.width = md.t.hActive; row.height = md.t.vActive;
        }
        N48LOG("main rates: link %u kHz x %u lanes, clocks disp %u / dpp %u kHz; %u mode(s) of %ux%u from the EDID (%u in the table)", link, lanes, dispKhz, dppKhz, q->count, base.hActive, base.vActive, tb->n);
        for (uint32_t i = 0; i < q->count; ++i) {
            if (fwBpc != n48maindepth::kUnknown) N48LOG("main rates: mode %u: %u.%03u Hz, %u kHz, total %ux%u, %u bpc%s", q->rows[i].id, q->rows[i].milliHz / 1000u, q->rows[i].milliHz % 1000u, q->rows[i].pixKhz, q->rows[i].hTotal, q->rows[i].vTotal,
                                                        bpcOf[q->rows[i].id], bpcOf[q->rows[i].id] != fwBpc ? " (the link does not carry it at the firmware's depth)" : "");
            else N48LOG("main rates: mode %u: %u.%03u Hz, %u kHz, total %ux%u", q->rows[i].id, q->rows[i].milliHz / 1000u, q->rows[i].milliHz % 1000u, q->rows[i].pixKhz, q->rows[i].hTotal, q->rows[i].vTotal);
        }
        if (q->count < 2u) rc = note(10u, "the monitor offers no other rate this link carries");
        else if (!n48mainrates::table_ok(*q)) rc = note(11u, "the table is not well formed");
        else if (!main_call(*q, *r) || !r->accepted) rc = note(12u, "RDNA4FB did not take the list (switch off there, or macOS already asked for its modes)");
        else {
            gMain.tb = *tb; gMain.rate = 1u; gMain.ready = 1u;
            gMain.fwBpc = fwBpc; gMain.depthMixed = (fwBpc != n48maindepth::kUnknown) ? mixed : 0u; memcpy(gMain.bpc, bpcOf, sizeof(gMain.bpc));
            if (gDcn.owner) {
                char dt[160];
                if (fwBpc == n48maindepth::kUnknown) snprintf(dt, sizeof(dt), "firmware stream depth not understood (DP_PIXEL_FORMAT 0x%08x): 24 bpp rule, depth never written", fmt0);
                else snprintf(dt, sizeof(dt), "firmware stream %u bpc: link carries %u kHz at it, %u kHz at 8 bpc; %s; %u rate(s) not listed", fwBpc, n48maindepth::link_max_khz(link, lanes, fwBpc),
                              n48maindepth::link_max_khz(link, lanes, 8u), mixed ? "some rate(s) run at 8 bpc" : "every listed rate at the firmware's depth", dropped);
                gDcn.owner->setProperty("Navi48,MainRatesDepth", dt);
            }
            gMainCall = thread_call_allocate_with_options(mainRatesTick, nullptr, THREAD_CALL_PRIORITY_KERNEL, THREAD_CALL_OPTIONS_ONCE);
            if (gMainCall) { uint64_t deadline = 0; clock_interval_to_deadline(1000, kMillisecondScale, &deadline); thread_call_enter_delayed(gMainCall, deadline); }
            char t[96]; snprintf(t, sizeof(t), "ready: %u modes, link %u kHz x %u, scans mode 1", q->count, link, lanes);
            if (gDcn.owner) gDcn.owner->setProperty("Navi48,MainRates", t);
            N48LOG("main rates: %s", t);
        }
    }
    if (q) IODelete(q, n48mainrates::Msg, 1);
    if (r) IODelete(r, n48mainrates::Msg, 1);
    IOFree(tb, sizeof(n48dp2r::Table));
    return rc;
}
// 0.1.152 (S3 resume of a foreign main display): what the cold light needs to light pipe 0 in the monitor's own boot mode (the EDID
// timing OTG0 scanned at boot = rate id 1, the link the firmware trained). false = mainRatesInit did not get as far as understanding
// the boot timing and the link. A monitor with ONE mode has both (the rate engine itself is then not ready: nothing follows the light).
bool mainS3BootTiming(Edid::DetailedTiming &t, uint32_t &linkKhz, uint32_t &lanes) {
    if (!gMain.linkKhz || !gMain.lanes || !gMain.base.pixelClockKHz || !gMain.base.hActive || !gMain.base.vActive) return false;
    t = gMain.base; linkKhz = gMain.linkKhz; lanes = gMain.lanes;
    return true;
}
uint32_t coldForeignCheck(const Edid::DetailedTiming &t, char *why, size_t cap);   // navi48_coldlight.inc
// May the resume be armed for this foreign main display? Every reason for a no is logged (and published) once, here.
//  - the boot timing and link are understood (mainS3BootTiming);
//  - the firmware's link is HBR2 x 4 lanes, the one the cold light trains (every listed rate then fits the link after the wake as before);
//  - the boot capture is complete and is that timing (coldForeignCheck).
bool mainS3Ready() {
    char why[200] = ""; Edid::DetailedTiming t{}; uint32_t l = 0, n = 0;
    if (!dpMainForeign()) snprintf(why, sizeof why, "the main display is the reference monitor");
    else if (!mainS3BootTiming(t, l, n)) snprintf(why, sizeof why, "the boot timing / link of the main display is not understood (HDMI, or see Navi48,MainRates)");
    else if (l != 540000u || n != 4u) snprintf(why, sizeof why, "the firmware's link is %u kHz x %u lanes; the resume trains 540000 kHz x 4", l, n);
    else if (amdgpu::gPortsIrregular) snprintf(why, sizeof why, "this board gives a DisplayPort connector an AUX line of another number; the resume addresses AUX by connector");
    else (void)coldForeignCheck(t, why, sizeof why);
    const bool ok = why[0] == 0;
    char text[280]; snprintf(text, sizeof text, "NOT ready: %s", why);
    if (ok) snprintf(text, sizeof text, "ready: boot mode %ux%u, %u kHz, link %u kHz x %u, %s", t.hActive, t.vActive, t.pixelClockKHz, l, n, gMain.ready ? "rates follow macOS after the wake" : "one mode");
    if (gDcn.owner) gDcn.owner->setProperty("Navi48,S3Foreign", text);
    N48LOG("s3resume: foreign main display: %s", text);
    return ok;
}
// 0.1.152: the sleep notice (on = true): no rate change from here to the end of the resume; a change that is running finishes first.
// After the resume (on = false, lit = true): the cold light lit pipe 0 in the boot mode (id 1) on the link it trained (linkKhz x lanes),
// so that is what scans now; the tick then sees macOS's rate differ and changes to it as after any mode change.
void mainS3Hold(bool on, bool lit, uint32_t linkKhz, uint32_t lanes) {
    if (on) {
        __atomic_store_n(&gMainS3Hold, 1u, __ATOMIC_SEQ_CST);
        if (gMain.ready) vrrSuspendPipe(0u, "the system sleep");      // the OTG0 range off before the registers are fenced (the VRR tick programs it again)
        uint32_t waited = 0;
        while (__atomic_load_n(&gMainBusy, __ATOMIC_ACQUIRE) && waited < 3000u) { IOSleep(10); waited += 10u; }
        N48LOG("main rates: S3 hold ON at rate %u (a running change %s after %u ms)", gMain.rate, __atomic_load_n(&gMainBusy, __ATOMIC_ACQUIRE) ? "STILL RUNS" : "is done", waited);
        return;
    }
    if (gMain.ready && lit) {
        const uint32_t before = gMain.rate, oldLink = gMain.linkKhz, oldLanes = gMain.lanes;
        if (linkKhz && lanes) { gMain.linkKhz = linkKhz; gMain.lanes = lanes; }
        gMain.rate = 1u;
        gMain.seenChanges = 0u; gMain.tries = 0u; gMain.nextAtNs = 0u; gMain.gaveUp = 0u;
        // The cold light's stream is 8 bpc (the plan's own consistent pair). With a firmware depth above that, every change from here on
        // writes its row's depth (the 0.1.116 steps), so the first change after the wake brings the depth of before the sleep back.
        if (gMain.fwBpc != n48maindepth::kUnknown && (gMain.fwBpc != 8u || gMain.depthMixed)) gMain.s3Depth = 1u;
        // The display clocks belong to a new PMFW start. The table's images were modelled at the boot's clocks: lower clocks now (more than
        // 5 %) = no rate change in this boot after this wake; the boot mode the cold light lit stays (a restart brings the rates back).
        uint32_t disp = 0, dpp = 0; const bool ck = mainClocks(disp, dpp);
        gMainS3ClockLow = (!ck || (uint64_t)disp * 100ull < (uint64_t)gMain.dispKhz * 95ull || (uint64_t)dpp * 100ull < (uint64_t)gMain.dppKhz * 95ull) ? 1u : 0u;
        N48LOG("main rates: after the resume: clocks disp %u / dpp %u kHz (%s; boot %u / %u): %s; depth: firmware %u bpc, lit 8 bpc, changes %s", disp, dpp, ck ? "read" : "NOT readable",
               gMain.dispKhz, gMain.dppKhz, gMainS3ClockLow ? "LOWER than at boot: the boot mode stays, no rate change until a restart" : "rate changes allowed", gMain.fwBpc, (gMain.depthMixed || gMain.s3Depth) ? "write the row's depth" : "leave the depth");
        if (gMainS3ClockLow && gDcn.owner) gDcn.owner->setProperty("Navi48,MainRates", "after a wake the display clocks are lower than at boot: the boot mode stays until a restart");
        N48LOG("main rates: after the resume pipe 0 scans the boot mode (rate 1, was %u before the sleep); link %u kHz x %u (boot %u kHz x %u); macOS's rate follows by the tick",
               before, gMain.linkKhz, gMain.lanes, oldLink, oldLanes);
    }
    __atomic_store_n(&gMainS3Hold, 0u, __ATOMIC_RELEASE);
}
void mainRatesSetLower(bool on) { __atomic_store_n(&gMainLower, on ? 1u : 0u, __ATOMIC_RELEASE); }      // 0.1.116: before mainRatesInit
void mainRatesClose() {
    __atomic_store_n(&gMainClosing, 1u, __ATOMIC_RELEASE);
    if (gMainCall) (void)thread_call_cancel_wait(gMainCall);
}
