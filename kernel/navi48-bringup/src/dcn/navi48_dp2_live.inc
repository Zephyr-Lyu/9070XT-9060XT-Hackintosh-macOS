// roadmap-4k160 917 (live swap, stage L2): the display macOS has follows the display on the second DisplayPort link. The decisions are
// navi48_dp2_live_pure.h's; this file executes them. Everything that touches the card is the rate engine's own machinery (navi48_dp2_rate.inc:
// the same writer, allow-list judgement of BOTH directions before the first write, measurement, one way back).
//   live_adopt: the relink found a display that is not the one macOS knows -> its timing of the plane's size, its mode table, the pipe taken to
//               that timing, the nub's snapshot (EDID, refresh of mode 1), then the generation moves and the aux framebuffer raises IOFramebuffer's
//               connect-change interrupt (Navi48DisplayNub.cpp n48fb_dp2_notify -> the watcher the aux kext registered through ABI 5).
//   The plane (size, pitch, buffers) never changes here. A display without a timing of the plane's size is refused BEFORE anything is written and
//   stage L1's mode change (gSwapWant) is what remains for it.
// Called from the hot-plug watcher thread only. Without an aux framebuffer that watches (aux < 0.0.13) nothing here runs.
namespace dp2e {
bool hdmic_plan(const Edid::DetailedTiming &, n48dp2r::Image &);
bool live_swap_on() { return (gLiveOff & n48dp2l::kOffNoSwap) == 0u && ::n48fb_dp2_watched(); }
bool live_offline_on() { return (gLiveOff & n48dp2l::kOffNoOffline) == 0u && ::n48fb_dp2_watched(); }
void live_publish(const char *what) {
    char text[160];
    snprintf(text, sizeof(text), "generation %u, %s; %u display change(s) adopted, %u refused; aux watcher %s, off switch %u; last: %s", gLive.gen, gLive.online ? "online" : "OFFLINE", gLiveAdopts, gLiveRefused,
             ::n48fb_dp2_watched() ? "registered" : "none", gLiveOff, what ? what : "-");
    if (gDcn.owner) gDcn.owner->setProperty("Navi48,SecondLive", text);
}
// The generation moved: macOS is told (the aux framebuffer's watcher runs here, in this thread)
void live_notify(const char *what) {
    if (gLive.online) n48dp2h::kick_arm(gKick); else gKick.ticks = 0u;      // hp4 (968): watch for the display's first frame
    N48LOG("DP2 live: %s -> generation %u, %s; the aux framebuffer is told", what, gLive.gen, gLive.online ? "online" : "OFFLINE");
    live_publish(what);
    ::n48fb_dp2_notify(gLive.gen, gLive.online ? (uint32_t)N48_DCS_ONLINE : 0u);
}
void live_adopt(Navi48Dp2Report *out) {
    const uint64_t t0 = us_now();
    memset(out, 0, sizeof(*out));
    out->version = 1; out->connector = gConnReal; out->stage = 90; out->rate_from = gRateMode; out->rate_now = gRateMode;
    if (__atomic_exchange_n(&gBusy, 1u, __ATOMIC_ACQ_REL)) { out->rc = N48DP2_BUSY; out->reason = 1; return; }
    if (!dpOperationAcquire()) { __atomic_store_n(&gBusy, 0u, __ATOMIC_RELEASE); out->rc = N48DP2_BUSY; out->reason = 2; if (vcnHoldsDisplay()) gOpBusyVcn = 1u; return; }   // a 4K transition (or its plan) is running; hp5: or a VCN bracket
    struct Unlock { ~Unlock() { __atomic_store_n(&gDpLtBusy, 0u, __ATOMIC_RELEASE); __atomic_store_n(&dp2e::gBusy, 0u, __ATOMIC_RELEASE); } } unlock;
    vrrSuspendPipe(1u, "a second-display live swap");   // 0.1.149
    out->rate_from = gRateMode; out->rate_now = gRateMode;
    RateRun x{ out, t0 + 5000000ull, false, false, 0u };
    const uint32_t hpd = rd(abs2(R.kHpdStatus)), be = rd(abs2(R.kBeEn)), otg = rd(abs2(kOtgControl)), vs = rd(abs2(R.kVidStream));
    const bool hdmi = gHdmiLive != 0u;      // hp2 (stage P3 / H1): the slot's HDMI row: its EDID came over DDC3, its pipe runs on PLL3 (nothing may move the DP DTO)
    if (!gUp || !dp2PlaneActive() || !(gLinkLive || hdmi) || !gRateMode) { out->rc = N48DP2_STATE; out->reason = 91; return; }
    if (!hdmi && (hpd == 0xffffffffu || !(hpd & 2u))) { out->rc = N48DP2_NO_SINK; out->reason = 92; out->reg = abs2(R.kHpdStatus); out->value = hpd; return; }
    if (hdmi ? (otg & 0x10001u) != 0x10001u : (!(be & 1u) || (otg & 0x10001u) != 0x10001u || (vs & 0x10001u) != 0x10001u)) { out->rc = N48DP2_STATE; out->reason = 93; out->reg = abs2(R.kVidStream); out->value = vs; out->expect = otg; return; }
    // the display on the link (the test switch: its own base block under another serial, no extension, and another name)
    const uint8_t *e = hdmi ? gHdmiEdid : gEdid; uint32_t el = hdmi ? gHdmiEdidLen : gEdidLen;
    if (!hdmi && gFakeSink) { el = n48dp2m::fake_sink(gEdid, gEdidLen, gFakeEdid); e = gFakeEdid; }
    const uint32_t snapLen = n48dp2l::snap_edid(e, el, gLiveEdid);
    if (snapLen == 0u) { out->rc = N48DP2_AUX; out->reason = 94; out->value = el; return; }                         // no usable EDID: nothing to tell macOS
    if (gFakeSink) (void)n48dp2l::fake_name(gLiveEdid);
    struct Work { ModeSet::Plan scratch; n48dp2r::Plan plan, back; n48dp2r::Table next, tx; };
    Work *w = static_cast<Work *>(IOMalloc(sizeof(Work)));                                                          // never on a kernel stack
    if (!w) { out->rc = N48DP2_STATE; out->reason = 95; return; }
    struct Free { Work *w; ~Free() { IOFree(w, sizeof(Work)); } } freeWork{ w };
    const uint32_t pw = gD1Geom.surf.w, ph = gD1Geom.surf.h;
    Edid::DetailedTiming base{}, run{};
    n48dp2r::Image baseImg{};
    gModelRuns = 0; gModelFails = 0;
    const uint32_t lk = hdmi ? n48dp2hr::link_khz_for(gHdmiLimitKhz > n48dp2h::kMaxDviKhz ? gHdmiLimitKhz : n48dp2h::kMaxDviKhz) : gLinkKhz;      // 966 / hp3: the HDMI row's limit (the monitor's HDMI 2.0 promise) in the form the timing rules take
    auto &sinkPlan = hdmi && gDedicatedD ? hdmic_plan : model_plan;
    const bool picked = hdmi ? n48dp2l::pick_plane_base(e, el, pw, ph, lk, sinkPlan, base, baseImg) : n48dp2l::pick_plane_base(e, el, pw, ph, gLinkKhz, model_plan, base, baseImg);
    if (!picked) {
        out->rc = N48DP2_CAPS; out->reason = 96; out->value = pw; out->expect = ph;
        N48LOG("DP2 live: the display on the link lists no timing of the plane's size (%ux%u) that the pipe can scan: macOS keeps the display it knows (stage L1 decides the mode)", pw, ph);
        return;
    }
    Edid::DetailedTiming hrun{};
    if (hdmi && (!n48dp2r::timing(gModes, gRateMode, hrun) || n48dp2l::pipe_action(base, hrun) != n48dp2l::Pipe::Keep)) {      // hp2: H1 carries only the raster the pipe scans
        out->rc = N48DP2_CAPS; out->reason = 99; out->value = base.pixelClockKHz;
        N48LOG("DP2 live: the HDMI monitor's base timing on this plane (%u kHz) is not the raster the slot scans: not adopted in stage H1 (picture stays, macOS is not told)", base.pixelClockKHz);
        return;
    }
    if (gBaseOnly && !(hdmi && gDedicatedD)) n48dp2r::fixed_table(w->next, base);                                                             // 879: beside a foreign main the table is the base mode alone (hp3: HDMI takes its EDID's modes)
    else n48dp2m::build_modes_base(e, el, base, lk, sinkPlan, w->next, (hdmi && gHdmiSizes) ? (uint64_t)gD1Geom.surf.buf_bytes : 0ull);      // HDMI also lists the sizes the buffers hold (4K60)
    if (w->next.n == 0u || !n48dp2r::timing(gModes, gRateMode, run)) { out->rc = N48DP2_STATE; out->reason = 97; return; }
    const n48dp2l::Pipe act = n48dp2l::pipe_action(base, run);
    N48LOG("DP2 live: the display on the link is not the one macOS knows; its base timing on this plane: %ux%u %u.%03u Hz, %u kHz (totals %ux%u); %u mode(s), %u model run(s); the pipe scans mode %u (%u kHz) -> %s",
           base.hActive, base.vActive, base.refreshMilliHz() / 1000u, base.refreshMilliHz() % 1000u, base.pixelClockKHz, base.hTotal(), base.vTotal(), w->next.n, gModelRuns, gRateMode, run.pixelClockKHz,
           act == n48dp2l::Pipe::Keep ? "the same raster: nothing is programmed" : "the pipe is taken to it");
    n48dp2r::Image liveImg = baseImg; bool haveLive = true;
    if (act == n48dp2l::Pipe::Keep) {
        if (gRateMode == 1u) { liveImg = gBoot60; haveLive = gBoot60.valid; }
        else liveImg = n48dp2r::find(gModes, gRateMode)->image;
    } else {
        if (gRateMode == 1u && !gBoot60.valid && !rate_capture60(x)) return;
        const n48dp2r::Image runImg = gRateMode == 1u ? gBoot60 : n48dp2r::find(gModes, gRateMode)->image;
        n48dp2l::swap_table(base, run, runImg, w->tx);
        const uint32_t modulo = rd(abs1(kDtoModulo));
        out->stage = 98;
        const n48dp2r::Why why = n48dp2r::build(w->tx, 1u, 2u, modulo, gLinkKhz, &baseImg, R.conn, w->scratch, w->plan);
        const n48dp2r::Why whyBack = why == n48dp2r::Why::Ok ? n48dp2r::build(w->tx, 2u, 1u, modulo, gLinkKhz, &baseImg, R.conn, w->scratch, w->back) : why;
        if (why != n48dp2r::Why::Ok || whyBack != n48dp2r::Why::Ok) {
            out->rc = N48DP2_RATE; out->reason = 60u + (uint32_t)(why != n48dp2r::Why::Ok ? why : whyBack); out->reg = abs1(kDtoModulo); out->value = modulo; out->expect = gLinkKhz;
            return;
        }
        for (int k = 0; k < 2 && !out->rc; ++k) {                                                                   // BOTH directions are judged by the allow-list before the first write
            const n48dp2r::Plan &p = k ? w->back : w->plan;
            for (unsigned i = 0; i < p.count; ++i) {
                const ModeSet::Step &s = p.steps[i].op;
                if (s.op != ModeSet::Op::Write && s.op != ModeSet::Op::Update) continue;
                const char *whyNot = nullptr;
                if (dcn41_allow_classify(n48dp2r::address(s), gDcn.allow.mmio_dwords, nullptr, &whyNot) != DCN41_ALLOW_OK) { out->rc = N48DP2_ALLOW; out->reason = 70; out->reg = n48dp2r::address(s); out->rate_step = i; break; }
            }
        }
        if (out->rc) return;
        __atomic_store_n(&gDp2RateBusy, 1u, __ATOMIC_RELEASE);                                                      // no vblank sample of this display while its raster moves
        const uint64_t p0 = us_now();
        bool ok = rate_execute(x, w->plan, 54);
        out->rate_plan_us = (uint32_t)(us_now() - p0);
        ok = ok && rate_measure(x, w->plan, 55) && rate_check(x);
        if (!ok) {
            ++gRateFailures;
            N48LOG("DP2 live: the change to the new display's timing STOPPED at stage %u reason %u step %u of %u (reg 0x%x value 0x%x expect 0x%x); written %u", out->stage, out->reason, out->rate_step, out->rate_steps,
                   out->reg, out->value, out->expect, x.mutated ? 1u : 0u);
            if (x.mutated) {
                Navi48Dp2Report *br = IONew(Navi48Dp2Report, 1);
                bool back = false;
                if (br) {
                    memset(br, 0, sizeof(*br));
                    RateRun y{ br, us_now() + 2500000ull, false, false, 0u };
                    back = rate_execute(y, w->back, 57) && rate_measure(y, w->back, 58) && rate_check(y);
                    N48LOG("DP2 live: the way back to mode %u %s (stage %u reason %u step %u; measured %u mHz, expected %u)", gRateMode, back ? "is verified" : "FAILED", br->stage, br->reason, br->rate_step, br->rate_mhz, br->rate_expect_mhz);
                    IODelete(br, Navi48Dp2Report, 1);
                }
                out->rate_restored = back ? 1u : 0u;
                if (!back) gRateMode = 0u;
                IOLock *l = gSXLock[1];
                if (l) { IOLockLock(l); if (gSX[1].acquired) (void)n48scan::fc_rebase(gSX[1].fc, rd(N48D2_OTG1_FRAME_COUNT)); IOLockUnlock(l); }
                gVblX[0].valid = 0u;
            }
            out->rate_mutated = x.mutated ? 1u : 0u; out->rate_now = gRateMode;
            __atomic_store_n(&gDp2RateBusy, 0u, __ATOMIC_RELEASE);
            return;
        }
        ++gRateChanges;
    }
    // ---- the commit: table, base, snapshot. Readers outside the flags (the aux framebuffer's mode_at / snapshot) see the sequence odd and answer "not now";
    // the vblank sampler (it reads the table for the pixel clock) stays away as during a rate change.
    __atomic_store_n(&gDp2RateBusy, 1u, __ATOMIC_RELEASE);
    __atomic_add_fetch(&gLiveSeq, 1u, __ATOMIC_ACQ_REL);
    gModes = w->next; gBase = base;
    if (haveLive) gBoot60 = liveImg;
    gRateMode = 1u;
    gSinkMask = n48dp2m::kMaskAll; gSinkState = 0u; gSwapWant = 0u; gSwapBefore = 0u;
    if (gIdleStart && !gEdidBootValid && gEdidLen >= 128u) { memcpy(gEdidBoot, gEdid, 128u); gEdidBootValid = 1u; }      // hp1: the idle slot's first display is its "boot display" from here on (stage L1's comparisons)
    memcpy(gEdidPub, e, 128u); gEdidPubValid = 1u;
    ::n48fb_dp2_snap_update(gLiveEdid, snapLen, n48dp2l::snap_refresh1616(base), (uint64_t)base.pixelClockKHz * 1000ull);
    __atomic_add_fetch(&gLiveSeq, 1u, __ATOMIC_ACQ_REL);
    if (x.mutated) {      // the scanout's frame counter and the vblank sample start again from the new raster
        IOLock *l = gSXLock[1];
        if (l) { IOLockLock(l); if (gSX[1].acquired) (void)n48scan::fc_rebase(gSX[1].fc, rd(N48D2_OTG1_FRAME_COUNT)); IOLockUnlock(l); }
        gVblX[0].valid = 0u;
    }
    __atomic_store_n(&gDp2RateBusy, 0u, __ATOMIC_RELEASE);
    ++gLiveAdopts;
    out->rate_mutated = x.mutated ? 1u : 0u; out->rate_now = gRateMode; out->rate_want = 1u;
    out->rc = N48DP2_OK;
    report_regs(out);
    out->us = us_now() - t0;
    N48LOG("DP2 live: ADOPTED: %u mode(s) from the new display's EDID (%u bytes; the snapshot carries %u), mode 1 = %u.%03u Hz; the pipe %s (%u frames in %u us = %u mHz); %llu us", gModes.n, el, snapLen,
           base.refreshMilliHz() / 1000u, base.refreshMilliHz() % 1000u, x.mutated ? "was taken there" : "was left as it scans", out->rate_frames, out->rate_window_us, out->rate_mhz, (unsigned long long)out->us);
    for (uint32_t i = 0; i < gModes.n; ++i) {
        const n48dp2r::Mode &m = gModes.m[i];
        N48LOG("DP2 mode %u: %ux%u %u.%03u Hz, %u kHz, total %ux%u", m.id, m.t.hActive, m.t.vActive, m.t.refreshMilliHz() / 1000u, m.t.refreshMilliHz() % 1000u, m.t.pixelClockKHz, m.t.hTotal(), m.t.vTotal());
    }
}
}   // namespace dp2e

// 917: the off switch (NVRAM navi48-dp2liveoff), set by the boot path before the watcher starts
void dp2SetLiveOff(uint32_t bits) { dp2e::gLiveOff = bits & 3u; }
// what the aux framebuffer's hooks check around a read of the snapshot / the mode table: odd = they are changing
uint32_t dp2LiveSeq() { return __atomic_load_n(&dp2e::gLiveSeq, __ATOMIC_ACQUIRE); }
