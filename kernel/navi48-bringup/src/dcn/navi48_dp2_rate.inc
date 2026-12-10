// roadmap-4k160 864 (C3 S2b): the refresh rate of the SECOND DisplayPort display, changed while its plane is scanned by macOS.
// The step list is navi48_dp2_rate_pure.h's (black, stream off, timing generator stopped, pixel-rate DTO, new raster + the model's image, stream on,
// picture back); this file executes it and proves the result. The link stays trained: no firmware command, no AUX write (two AUX reads at the end).
//
// Single flight with everything else that touches the display core: the second link's own flag and the 4K transitions' flag are both held for the
// whole call (a 4K rate change waits for us and we wait for it). The scanout of this display keeps running: the present path writes only the plane
// address, which the pipe latches at the first update after the timing generator is back.
// A step that fails after the first write is followed by ONE run of the way back (the plan of the rate we came from, absolute: it does not depend
// on where the first run stopped) and its measurement. Only when that fails too is the state "unknown": every later request is refused.
namespace dp2e {
// gRateMode (what the second display is verified to scan; 0 = unknown) is defined in navi48_dp2.inc: a relink needs it
n48dp2r::Image gBoot60{};            // the pipe's 40 model fields at 60 Hz, captured before the first change of this boot
uint32_t gRateChanges = 0, gRateFailures = 0;

struct RateRun { Navi48Dp2Report *r; uint64_t deadline; bool faulted, mutated; uint32_t soft; };
bool rate_stop(RateRun &x, uint32_t stage, uint32_t reason, uint32_t reg = 0, uint32_t value = 0, uint32_t expect = 0) {
    if (!x.faulted) { x.faulted = true; x.r->rc = N48DP2_RATE; x.r->stage = stage; x.r->reason = reason; x.r->reg = reg; x.r->value = value; x.r->expect = expect; }
    return false;
}
bool rate_alive(RateRun &x) { return !x.faulted && us_now() < x.deadline && gDcn.dev && __atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE); }
// THE writer of this file
bool rate_wr(RateRun &x, uint32_t stage, uint32_t a, uint32_t v) {
    if (!rate_alive(x)) return rate_stop(x, stage, 1, a, v);
    if (!dcn41_allow_write(&gDcn.allow, a, v, "dp2-rate")) return rate_stop(x, stage, 2, a, v);
    x.mutated = true;
    amdgpu::WREG32(*gDcn.dev, a, v);
    return true;
}
void rate_pause(uint32_t us) { if (us >= 2000u) IOSleep((us + 999u) / 1000u); else dcn_udelay(nullptr, us); }
// One pass over the plan. stage = 54 (the change) or 57 (the way back).
bool rate_execute(RateRun &x, const n48dp2r::Plan &p, uint32_t stage) {
    x.r->rate_steps = p.count;
    for (unsigned i = 0; i < p.count; ++i) {
        x.r->rate_step = i;
        const ModeSet::Step &s = p.steps[i].op;
        if (s.op == ModeSet::Op::Delay) { rate_pause(s.arg); if (!rate_alive(x)) return rate_stop(x, stage, 3); continue; }
        const uint32_t a = n48dp2r::address(s);
        if (s.op == ModeSet::Op::Write) { if (!rate_wr(x, stage, a, s.value & ~p.steps[i].write_zero)) return false; continue; }
        uint32_t v = rd(a);
        if (v == 0xffffffffu) return rate_stop(x, stage, 4, a, v);
        if (s.op == ModeSet::Op::Update) { if (!rate_wr(x, stage, a, ((v & ~s.mask) | s.value) & ~p.steps[i].write_zero)) return false; continue; }
        if (s.op != ModeSet::Op::WaitSet && s.op != ModeSet::Op::WaitClear) return rate_stop(x, stage, 5, a, (uint32_t)s.op);
        const uint32_t want = s.op == ModeSet::Op::WaitSet ? s.mask : 0u;
        const uint64_t end = us_now() + s.arg;
        while ((v & s.mask) != want && us_now() < end && rate_alive(x)) { rate_pause(s.arg >= 20000u ? 1000u : 10u); v = rd(a); }
        if ((v & s.mask) == want) continue;
        if (!rate_alive(x)) return rate_stop(x, stage, 6, a, v, want);
        if (!s.optional) return rate_stop(x, stage, 7, a, v, want);
        ++x.soft; ++x.r->rate_soft;
        N48LOG("DP2 rate: optional wait '%s' (0x%x mask 0x%x) not met in %u us, reads 0x%08x; continuing", s.what ? s.what : "?", a, s.mask, s.arg, v);
    }
    x.r->rate_step = p.count;
    return true;
}
// The timing generator must count frames at the plan's rate. ~300 ms.
bool rate_measure(RateRun &x, const n48dp2r::Plan &p, uint32_t stage) {
    const uint32_t expect = n48dp2r::milli_hz(p.pix_khz, p.htotal, p.vtotal);
    IOSleep(30);                                                   // the first frames after the start
    const uint64_t t0 = us_now(); const uint32_t f0 = rd(abs2(kOtgFrame));
    IOSleep(300);
    const uint64_t t1 = us_now(); const uint32_t f1 = rd(abs2(kOtgFrame));
    const uint32_t frames = (f1 - f0) & 0xffffffu;
    x.r->rate_frames = frames; x.r->rate_window_us = (uint32_t)(t1 - t0); x.r->rate_expect_mhz = expect; x.r->rate_mhz = n48dp2r::measured_mhz(frames, t1 - t0);
    if (f0 == 0xffffffffu || f1 == 0xffffffffu) return rate_stop(x, stage, 20, abs2(kOtgFrame), f1);
    return n48dp2r::rate_ok(expect, frames, t1 - t0) || rate_stop(x, stage, 21, abs2(kOtgFrame), x.r->rate_mhz, expect);
}
// After a change: the video stream reports ON, and the sink still has the link (two AUX reads; an AUX failure is reported, not judged).
bool rate_check(RateRun &x) {
    const uint32_t vs = rd(abs2(R.kVidStream));
    x.r->rate_stream = vs; x.r->rate_fifo = rd(abs2(R.kFifo0)); x.r->rate_hubp = rd(N48D2_HUBP1_DCHUBP_CNTL);
    for (unsigned i = 0; i < 4; ++i) x.r->rate_sink[i] = 0xffu;
    if (!(vs & 0x10000u) || !(vs & 1u)) return rate_stop(x, 56, 30, abs2(R.kVidStream), vs, 0x10001);
    Ctx *c = IONew(Ctx, 1);
    if (c) {
        Navi48Dp2Report *tmp = IONew(Navi48Dp2Report, 1);
        if (tmp) {
            memset((void *)c, 0, sizeof(*c)); memset(tmp, 0, sizeof(*tmp));
            c->r = tmp; c->start = us_now(); c->deadline = c->start + 500000ull; c->faulted = false;
            aux_init(*c);
            uint8_t st[4] = {};
            if (dpcd_read(*c, 0x202, st, 4)) for (unsigned i = 0; i < 4; ++i) x.r->rate_sink[i] = st[i];
            else N48LOG("DP2 rate: the sink's link status could not be read (AUX rc %u reason %u); the change is judged by the measurement", tmp->rc, tmp->reason);
            IODelete(tmp, Navi48Dp2Report, 1);
        }
        IODelete(c, Ctx, 1);
    }
    if (x.r->rate_sink[0] != 0xffu) {
        const uint32_t a = x.r->rate_sink[0], b = x.r->rate_sink[1], al = x.r->rate_sink[2];
        if ((a & 0x77u) != 0x77u || (b & 0x77u) != 0x77u || !(al & 1u)) return rate_stop(x, 56, 31, 0x80000202u, (a << 16) | (b << 8) | al);   // the link dropped: only a new `up` brings it back
    }
    return true;
}
bool rate_capture60(RateRun &x) {
    n48dp2r::Image a{}, b{};
    for (int pass = 0; pass < 2; ++pass) {
        n48dp2r::Image &v = pass ? b : a;
        for (unsigned i = 0; i < n48dp2r::kFields; ++i) {
            const uint32_t r = rd(n48dp2r::field(i).reg);
            if (r == 0xffffffffu) return rate_stop(x, 51, 40, n48dp2r::field(i).reg, r);
            v.bits[i] = r & n48dp2r::field(i).mask;
        }
        v.valid = true;
    }
    Edid::DetailedTiming t{};
    if (memcmp(a.bits, b.bits, sizeof a.bits) != 0 || !n48dp2r::timing(gModes, 1u, t) || !n48dp2r::image_matches(a, t)) return rate_stop(x, 51, 41, n48dp2r::field(24).reg, a.bits[24]);
    gBoot60 = a;
    N48LOG("DP2 rate: 60 Hz image captured (%u fields; VSTARTUP %u, VUPDATE %u + %u, DST_Y_PREFETCH %u)", n48dp2r::kFields, a.bits[19], a.bits[20], a.bits[21] >> 16, a.bits[4] >> 24);
    return true;
}
}   // namespace dp2e

bool dp2RateBusy() { return __atomic_load_n(&gDp2RateBusy, __ATOMIC_ACQUIRE) != 0u; }
uint32_t dp2RateMode() { return dp2e::gRateMode; }
uint32_t dp2LinkKhz() { return dp2e::gUp ? dp2e::gLinkKhz : 0u; }
// 869 (S3b): the run-time mode table as the display nub and the vblank sampler need it
// While the HDMI row runs with gHdmiSizes, rows of another size are judged against the plane's buffers (4K60 behind a 1080p snapshot)
uint64_t dp2RowBufBytes() { return (dp2e::gHdmiLive && dp2e::gHdmiSizes) ? (uint64_t)gD1Geom.surf.buf_bytes : 0ull; }
bool dp2ModeRow(const struct N48DispSnap *s, uint32_t ordinal, struct N48DispMode4 *out) { return s && n48dp2m::row_x(dp2e::gModes, *s, dp2e::gDrawSizes != 0u, ordinal, out, dp2RowBufBytes(), dp2e::gDownSizes != 0u); }      // 884: + the drawing sizes
bool dp2ModeOffered(const struct N48DispSnap *s, uint32_t id) { return s && n48dp2m::offered_x(dp2e::gModes, *s, dp2e::gDrawSizes != 0u, id, dp2RowBufBytes(), dp2e::gDownSizes != 0u) && n48dp2m::offered_by_sink(dp2e::gModes, dp2e::gSinkMask, n48dp2m::rate_of(id)); }
// 884: the drawing-size step macOS selected for the second display (0 = the plane's size); the switch that lists the steps. Nothing is programmed by either.
uint32_t dp2DrawSize() { return dp2e::gDrawSize; }
void dp2SetDrawSize(uint32_t step) { dp2e::gDrawSize = step < n48dp2m::kStepEnd ? step : 0u; }      // Also the smaller steps
void dp2SetDrawSizes(bool on) { dp2e::gDrawSizes = on ? 1u : 0u; }
void dp2SetDownSizes(bool on) { dp2e::gDownSizes = on ? 1u : 0u; }      // 0.1.112
void dp2SetSizes(bool on) { dp2e::gSizes = on ? 1u : 0u; }      // 919: read by the next `up` (the table) and by every size change      // 876: and the display on the link now lists it
uint64_t dp2PixHzForRaster(uint32_t hTot, uint32_t vTot) {
    // 870: two modes may share their totals and differ only in the pixel clock (869 live: 1080p50 and 1080p100 are both 2640 x 1125, and the
    // first match made macOS's frame clock 50 Hz while the display scanned 100). The mode that is SCANNING decides; the table is only a fallback.
    return n48dp2r::pix_hz_for_raster(dp2e::gModes, dp2e::gRateMode, hTot, vTot);
}
// The rate change. mode 1..4. waitMs: how long to wait for the two flags (0 = one try). Everything is in the report; out->rc 0 = the display scans `mode`.
void dp2HdmiRateSet(uint32_t mode, uint32_t waitMs, struct ::Navi48Dp2Report *out);      // hp3: navi48_dp2_hdmi.inc
void dp2RateCore(dp2e::RateRun &x, struct ::Navi48Dp2Report *out, uint32_t mode, uint64_t t0, bool idle);
void dp2RateSet(uint32_t mode, uint32_t waitMs, struct ::Navi48Dp2Report *out) {
    using namespace dp2e;
    const uint64_t t0 = us_now();
    out->rate_want = mode; out->rate_from = gRateMode; out->rate_now = gRateMode; out->stage = 50;
    if (gHdmiLive) { dp2HdmiRateSet(mode, waitMs, out); return; }      // hp3 (H2): under HDMI OTG1 runs on PLL3: the HDMI row's own TMDS modeset (the DTO engine never runs there)
    auto take = [&](volatile uint32_t *flag) {
        for (uint32_t waited = 0;; waited += 5u) { if (!__atomic_exchange_n(flag, 1u, __ATOMIC_ACQ_REL)) return true; if (waited >= waitMs) return false; IOSleep(5); }
    };
    if (!n48dp2r::find(gModes, mode)) { out->rc = N48DP2_BAD_ARG; out->reason = 50; return; }      // 869: a mode of the run-time table
    if (dp2EngineOwnsLink()) { out->rc = N48DP2_BUSY; out->reason = 3; return; }      // stage 5: the 4K engine has this link
    if (!take(&dp2e::gBusy)) { out->rc = N48DP2_BUSY; out->reason = 1; return; }
    // A powered video engine keeps the display lock for its whole bracket, so every rate change macOS asked for on the second display
    // was refused ("set_mode 4 -> answer 2 (engine rc 4 stage 50 reason 2)") for as long as any video session stayed open: the display
    // stayed at 60 Hz and macOS re-laid out both screens after each refusal. Ask the engine to yield the display, as the main display's
    // rate rounds (navi48_dp_want_runtime.inc) and the sleep path do: it ends its bracket through its ordinary power-down, its sessions
    // stay open and it powers up again at its next job. Wait up to 3 s; the request is released after the lock below (reverse order).
    bool yielded = false;
    if (mode != gRateMode && (n48vcnrt::powerReserved() || vcnHoldsDisplay())) {      // the same mode again needs no lock (answered below)
        // The request is one flag, not a count: when the hot-plug watcher already asked (hpYieldSet), it keeps owning it and this change
        // only waits; otherwise this change asks and releases it.
        if (!vcnDisplayYieldWanted()) { vcnDisplayYield(true); yielded = true; }
        uint32_t waited = 0u;
        while ((n48vcnrt::powerReserved() || vcnHoldsDisplay()) && waited < 3000u) { IOSleep(10); waited += 10u; }
        N48LOG("DP2 rate: video engine %s after %u ms (display yield requested for the second display's change to mode %u)",
               (n48vcnrt::powerReserved() || vcnHoldsDisplay()) ? "STILL HOLDS THE DISPLAY" : "down", waited, mode);
    }
    struct YieldRelease { bool on; ~YieldRelease() { if (on) vcnDisplayYield(false); } } yieldRelease{ yielded };   // the VCN also expires a forgotten request after 15 s
    if (!dpOperationAcquire()) { __atomic_store_n(&dp2e::gBusy, 0u, __ATOMIC_RELEASE); out->rc = N48DP2_BUSY; out->reason = 2; return; }   // a 4K transition (or its plan) is running
    struct Unlock { ~Unlock() { __atomic_store_n(&gDpLtBusy, 0u, __ATOMIC_RELEASE); __atomic_store_n(&dp2e::gBusy, 0u, __ATOMIC_RELEASE); } } unlock;
    vrrSuspendPipe(1u, "a second-display rate change");   // 0.1.149
    out->rate_from = gRateMode; out->rate_now = gRateMode;
    RateRun x{ out, t0 + (uint64_t)waitMs * 1000ull + 2500000ull, false, false, 0u };
    const uint32_t hpd = rd(abs2(R.kHpdStatus)), be = rd(abs2(R.kBeEn)), otg = rd(abs2(kOtgControl)), vs = rd(abs2(R.kVidStream));
    if (!gUp || !dp2PlaneActive()) { out->rc = N48DP2_STATE; out->reason = 51; return; }                         // the link is not up, or no plane is shown on it
    if (!gLinkLive) { out->rc = N48DP2_NO_SINK; out->reason = 56; return; }                                        // 866: the sink left (hot-plug): the rate changes when it is back
    if (!gRateMode) { out->rc = N48DP2_STATE; out->reason = 52; return; }                                          // an earlier change left the display in an unknown state
    if (mode == gRateMode) { out->rc = N48DP2_OK; out->us = us_now() - t0; return; }
    if (hpd == 0xffffffffu || !(hpd & 2u)) { out->rc = N48DP2_NO_SINK; out->reason = 53; out->reg = abs2(R.kHpdStatus); out->value = hpd; return; }
    if (!(be & 1u) || (otg & 0x10001u) != 0x10001u || (vs & 0x10001u) != 0x10001u) { out->rc = N48DP2_STATE; out->reason = 54; out->reg = abs2(R.kVidStream); out->value = vs; out->expect = otg; return; }
    dp2RateCore(x, out, mode, t0, false);
}
// The change itself (both engine flags held by the caller). idle = the slot has NO link (the DisplayPort cable left while it scanned another
// mode): the plan loses its encoder steps (n48dp2r::idle_plan) and nothing is asked of a stream or a sink; the measurement of the timing generator decides.
void dp2RateCore(dp2e::RateRun &x, struct ::Navi48Dp2Report *out, uint32_t mode, uint64_t t0, bool idle) {
    using namespace dp2e;
    if (gRateMode == 1u && !gBoot60.valid && !rate_capture60(x)) return;
    const uint32_t modulo = rd(abs1(kDtoModulo));
    const uint32_t linkKhz = gLinkKhz ? gLinkKhz : idle ? n48dp2r::kIdleLinkKhz : 0u;
    struct Work { ModeSet::Plan scratch; n48dp2r::Plan plan, back; n48d1_geom ng, og; ModeSet::Step ex[n48dp2r::kSizeSteps], exb[n48dp2r::kSizeSteps]; };
    Work *w = static_cast<Work *>(IOMalloc(sizeof(Work)));                                                          // ~20 KiB: never on a kernel stack
    if (!w) { out->rc = N48DP2_STATE; out->reason = 55; return; }
    const uint32_t from = gRateMode;
    out->stage = 52;
    // 919 (resolution change): a mode of another size reprograms the plane's size on the same buffers (n48dp2r::size_steps), then the geometry follows
    // (d1GeomResize). The way back is the geometry in force now. Only with the switch (NVRAM navi48-dp2sizes=1: the table lists such modes only then).
    const bool resize = n48dp2r::size_differs(gModes, mode, from);
    uint32_t nex = 0u, nexb = 0u;
    if (resize) {
        w->og = gD1Geom;
        const bool haveNew = (mode == 1u && gD1BaseValid) ? (w->ng = gD1Base, true) : n48dp2r::mode_geom(gModes, mode, gBoot60.valid ? &gBoot60 : nullptr, w->ng);
        if (!gSizes || !haveNew || w->ng.frame_bytes > gD1Geom.surf.buf_bytes) {
            out->rc = N48DP2_RATE; out->reason = 80u + (!gSizes ? 0u : !haveNew ? 1u : 2u); out->value = haveNew ? w->ng.frame_bytes : 0u; out->expect = gD1Geom.surf.buf_bytes;
            N48LOG("DP2 rate: mode %u -> %u is a change of SIZE: refused (reason %u: %s)", from, mode, out->reason, !gSizes ? "the switch navi48-dp2sizes is off" : !haveNew ? "no plane geometry for it" : "its frame does not fit the plane's buffers");
            IOFree(w, sizeof(Work)); return;
        }
        nex = n48dp2r::size_steps(w->ng, w->ex); nexb = n48dp2r::size_steps(w->og, w->exb);
    }
    const n48dp2r::Why why = n48dp2r::build(gModes, mode, from, modulo, linkKhz, gBoot60.valid ? &gBoot60 : nullptr, R.conn, w->scratch, w->plan, resize ? w->ex : nullptr, nex);
    const n48dp2r::Why whyBack = why == n48dp2r::Why::Ok ? n48dp2r::build(gModes, from, mode, modulo, linkKhz, gBoot60.valid ? &gBoot60 : nullptr, R.conn, w->scratch, w->back, resize ? w->exb : nullptr, nexb) : why;
    if (idle && why == n48dp2r::Why::Ok && whyBack == n48dp2r::Why::Ok) {
        const uint32_t cut = n48dp2r::idle_plan(w->plan, R.conn), cutBack = n48dp2r::idle_plan(w->back, R.conn);
        N48LOG("DP2 rate (no link): %u + %u encoder step(s) left out of the plan and of its way back", cut, cutBack);
    }
    if (why != n48dp2r::Why::Ok || whyBack != n48dp2r::Why::Ok) {
        out->rc = N48DP2_RATE; out->reason = 60u + (uint32_t)(why != n48dp2r::Why::Ok ? why : whyBack); out->reg = abs1(kDtoModulo); out->value = modulo; out->expect = linkKhz;
        IOFree(w, sizeof(Work)); return;
    }
    out->stage = 53;
    for (int k = 0; k < 2 && !out->rc; ++k) {                                                                       // BOTH directions are judged by the allow-list before the first write
        const n48dp2r::Plan &p = k ? w->back : w->plan;
        for (unsigned i = 0; i < p.count; ++i) {
            const ModeSet::Step &s = p.steps[i].op;
            if (s.op != ModeSet::Op::Write && s.op != ModeSet::Op::Update) continue;
            const char *whyNot = nullptr;
            if (dcn41_allow_classify(n48dp2r::address(s), gDcn.allow.mmio_dwords, nullptr, &whyNot) != DCN41_ALLOW_OK) { out->rc = N48DP2_ALLOW; out->reason = 70; out->reg = n48dp2r::address(s); out->rate_step = i; break; }
        }
    }
    if (out->rc) { IOFree(w, sizeof(Work)); return; }
    N48LOG("DP2 rate%s: mode %u -> %u (%u kHz, %u x %u total, %u.%03u Hz); %u steps; DP DTO reference %u Hz, link %u kHz", idle ? " (no link)" : "", from, mode, w->plan.pix_khz, w->plan.htotal, w->plan.vtotal,
           n48dp2r::milli_hz(w->plan.pix_khz, w->plan.htotal, w->plan.vtotal) / 1000u, n48dp2r::milli_hz(w->plan.pix_khz, w->plan.htotal, w->plan.vtotal) % 1000u, w->plan.count, modulo, linkKhz);
    if (resize) {      // 919: the bundle's scan-out of this display is taken back first (the plane goes to A); it acquires again on the new geometry
        if (!gD1BaseValid) { gD1Base = gD1Geom; gD1BaseValid = 1u; }
        __atomic_store_n(&gDp2Resizing, 1u, __ATOMIC_RELEASE);      // from here until the geometry is recorded, an Acquire of instance 1 answers busy
        (void)d1ClearConsole(w->og.frame_bytes > w->ng.frame_bytes ? w->og.frame_bytes : w->ng.frame_bytes);      // Black, not the stale picture read with another pitch
        (void)scanXRevoke(1u);
        N48LOG("DP2 rate: mode %u -> %u changes the SIZE %ux%u -> %ux%u (pitch %u -> %u bytes; the buffers stay, %u bytes)", from, mode, w->og.surf.w, w->og.surf.h, w->ng.surf.w, w->ng.surf.h,
               w->og.surf.pitch_bytes, w->ng.surf.pitch_bytes, gD1Geom.surf.buf_bytes);
    }
    __atomic_store_n(&gDp2RateBusy, 1u, __ATOMIC_RELEASE);                                                          // no vblank sample of this display while its raster moves
    const uint64_t p0 = us_now();
    bool ok = rate_execute(x, w->plan, 54);
    out->rate_plan_us = (uint32_t)(us_now() - p0);
    ok = ok && rate_measure(x, w->plan, 55) && (idle || rate_check(x));
    if (ok && resize && !d1GeomResize(w->ng)) N48LOG("DP2 rate: the plane runs %ux%u but the geometry could not be recorded (the bundle's acquire will refuse until a restart)", w->ng.surf.w, w->ng.surf.h);
    if (resize) __atomic_store_n(&gDp2Resizing, 0u, __ATOMIC_RELEASE);
    if (ok) { gRateMode = mode; ++gRateChanges; }
    else {
        ++gRateFailures;
        N48LOG("DP2 rate: mode %u -> %u STOPPED at stage %u reason %u step %u of %u (reg 0x%x value 0x%x expect 0x%x); written %u", from, mode, out->stage, out->reason, out->rate_step, out->rate_steps,
               out->reg, out->value, out->expect, x.mutated ? 1u : 0u);
        if (x.mutated) {
            // the way back, once: its own report; the FIRST failure stays what the caller reads
            Navi48Dp2Report *br = IONew(Navi48Dp2Report, 1);
            bool back = false;
            if (br) {
                memset(br, 0, sizeof(*br));
                RateRun y{ br, us_now() + 2500000ull, false, false, 0u };
                back = rate_execute(y, w->back, 57) && rate_measure(y, w->back, 58) && (idle || rate_check(y));
                N48LOG("DP2 rate: the way back to mode %u %s (stage %u reason %u step %u; measured %u mHz, expected %u)", from, back ? "is verified" : "FAILED", br->stage, br->reason, br->rate_step, br->rate_mhz, br->rate_expect_mhz);
                IODelete(br, Navi48Dp2Report, 1);
            }
            out->rate_restored = back ? 1u : 0u;
            if (!back) gRateMode = 0u;
        }
    }
    out->rate_mutated = x.mutated ? 1u : 0u; out->rate_now = gRateMode;
    // the scanout's frame counter and the vblank sample start again from the new raster
    if (x.mutated) {
        IOLock *l = gSXLock[1];
        if (l) { IOLockLock(l); if (gSX[1].acquired) (void)n48scan::fc_rebase(gSX[1].fc, rd(N48D2_OTG1_FRAME_COUNT)); IOLockUnlock(l); }
        gVblX[0].valid = 0u;
    }
    __atomic_store_n(&gDp2RateBusy, 0u, __ATOMIC_RELEASE);
    if (ok) out->rc = N48DP2_OK;
    report_regs(out);
    out->us = us_now() - t0;
    N48LOG("DP2 rate: rc %u; the display scans mode %u (%u frames in %u us = %u mHz, plan %u mHz); stream 0x%08x FIFO 0x%08x HUBP1 0x%08x; sink %02x %02x %02x %02x; steps took %u us, %u optional wait(s) missed; %llu us",
           out->rc, out->rate_now, out->rate_frames, out->rate_window_us, out->rate_mhz, out->rate_expect_mhz, out->rate_stream, out->rate_fifo, out->rate_hubp,
           out->rate_sink[0], out->rate_sink[1], out->rate_sink[2], out->rate_sink[3], out->rate_plan_us, out->rate_soft, (unsigned long long)out->us);
    IOFree(w, sizeof(Work));
}

// The UNLINKED slot back to its base raster (mode 1). Seen on 4 Dec 2026: the DisplayPort cable of the second display was pulled while it
// scanned 165 Hz, then the monitor was plugged into the HDMI connector: op HDMIUP refused (stage 130 reason 132: the HDMI row starts from mode 1 only)
// and the screen stayed black until the DisplayPort display came back. The pipe keeps running across an unlink, so the ordinary rate plan carries it
// back: without its encoder steps, judged by the timing generator's frame count. Called inside an op (both engine flags held).
namespace dp2e {
bool run_idle_base(Ctx &c) {
    c.r->stage = 128;
    if (!gUp || gLinkLive || gHdmiLive || gRateMode < 2u) return stop(c, N48DP2_STATE, 128, 0, gLinkLive, gRateMode);
    if (!dp2PlaneActive() || !gBoot60.valid) return stop(c, N48DP2_STATE, 129, 0, gBoot60.valid ? 1u : 0u);
    const uint32_t otg = rd(abs2(kOtgControl));
    if ((otg & 0x10001u) != 0x10001u) return stop(c, N48DP2_STATE, 133, abs2(kOtgControl), otg, 0x10001);
    const uint32_t from = gRateMode;
    RateRun x{ c.r, c.deadline, false, false, 0u };
    dp2RateCore(x, c.r, 1u, us_now(), true);
    const bool ok = gRateMode == 1u && c.r->rc == N48DP2_OK;
    N48LOG("DP2 idle slot: mode %u -> 1 with no link: %s (now mode %u; %u mHz measured, plan %u mHz)", from, ok ? "done" : "NOT done", gRateMode, c.r->rate_mhz, c.r->rate_expect_mhz);
    if (!ok) { if (!c.r->rc) { c.r->rc = N48DP2_RATE; c.r->reason = 127; } c.faulted = true; return false; }
    ++gIdleBase;
    return true;
}
}   // namespace dp2e
