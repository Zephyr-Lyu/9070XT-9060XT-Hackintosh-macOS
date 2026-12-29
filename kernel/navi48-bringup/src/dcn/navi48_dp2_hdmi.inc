// roadmap-4k160 hp2 (live hot-plug, stage P3 / H1): the second-display slot's HDMI row (navi48_dp2_hdmi_pure.h decides; this file executes).
// Called only through the engine's op dispatcher (ops HDMIUP / HDMIDOWN) with both engine flags held and the firmware ring owned or borrowed (dp2(), navi48_dp2.inc).
// Everything is refused BEFORE the first write unless: the switch (NVRAM navi48-dp2hdmi=1), the slot is up with no DisplayPort link, it scans its base mode at a
// single-link DVI pixel clock, OTG1 runs, the HDMI connector reports a sink, DIG3 is unused and the monitor's EDID reads valid over DDC3.
namespace dp2e {
uint32_t gHdmiAudioWanted = 0;      // NVRAM navi48-hdmi3audio=1: bring up dual-display HDMI in HDMI mode when the sink EDID advertises HDMI audio
uint8_t gHdmiUpMode = n48dp2h::kDviMode;      // transient mode for hdmi_cmd_pclk() during run_hdmi_up() (keeps call site compatible with source-pin tests)
bool hdmi_sense() { return n48dp2h::hpd_high(rd(abs2(n48port::kHpdY)), hr()); }

bool hdmi_steps(Ctx &c, const n48dp2h::Step *s, uint32_t n, bool bestEffort, uint32_t stageBase) {
    bool all = true;
    for (uint32_t i = 0; i < n; ++i) {
        c.r->stage = stageBase + i;
        const bool ok = bestEffort ? upd_soft(c, s[i].abs, s[i].mask, s[i].val) : upd(c, s[i].abs, s[i].mask, s[i].val);
        if (!ok) {
            N48LOG("DP2 HDMI: step %u (%s) at 0x%x refused or did not stick", i, s[i].what, s[i].abs);
            if (!bestEffort) return false;
            all = false; c.faulted = false;
        }
        if (!bestEffort && (i == n48dp2h::kResetSetStep || i == n48dp2h::kResetClearStep)) {      // enc35_reset_fifo: REG_WAIT on FIFO_RESET_DONE (only while the front end's symbol clock runs)
            const uint32_t want = i == n48dp2h::kResetSetStep ? N48D2_FIFO_RESET_DONE_MASK : 0u;
            if (rd(hr().feClkCntl) & N48D2_DIG_FE_SYMCLK_ON_MASK) (void)wait_soft(c, hr().fifoCtrl0, N48D2_FIFO_RESET_DONE_MASK, want, 500u, 10u);
        }
    }
    return all;
}
bool hdmi_cmd_pclk(Ctx &c, uint32_t pixKhz) {      // VBIOS SET_PIXEL_CLOCK v1.7: crtc 1 (OTG1) on PLL3, UNIPHY_D (pixKhz 0 = release the PLL)
    const uint8_t mode = pixKhz ? gHdmiUpMode : (uint8_t)gHdmiMode;
    dcn41_dmub_cmd cmd; dcn41_dmub_build_set_pixel_clock(&cmd, pixKhz * 10u, hr().pll, hr().encObj, mode, 0u, hr().crtc, 0u);
    return send(c, cmd, 250);
}
bool hdmi_cmd_xmit(Ctx &c, uint8_t action, uint32_t pixKhz, uint8_t digMode = n48dp2h::kDviMode) {      // VBIOS TRANSMITTER_CONTROL v1.7 on PHY D (the 0.0.633 phyd templates' fields in DVI mode)
    dcn41_dmub_cmd cmd; dcn41_dmub_build_transmitter_control_raw(&cmd, hr().phy, action, digMode, n48dp2h::kLanes, pixKhz, hr().hpdSel, 0, hr().connObj, 0, 0);
    return send(c, cmd, action ? 251 : 252);
}
bool hdmi_cmd_setup(Ctx &c, uint32_t pixKhz, uint8_t digMode = n48dp2h::kDviMode) {      // VBIOS DIGX_ENCODER_CONTROL v1.5 STREAM_SETUP on DIG3 (template 12's fields in DVI mode)
    dcn41_dmub_cmd cmd; dcn41_dmub_build_encoder_control(&cmd, hr().dig, n48dp2h::kActStreamSetup, digMode, n48dp2h::kLanes, pixKhz, 0u, digMode == n48dp2h::kHdmiMode);
    return send(c, cmd, 253);
}
bool hdmi_counting(Ctx &c, uint32_t reason) {
    const uint32_t f0 = rd(abs2(kOtgFrame)); IOSleep(40); const uint32_t f1 = rd(abs2(kOtgFrame));
    return f1 != f0 || stop(c, N48DP2_TIMING, reason, abs2(kOtgFrame), f1, f0);
}
// The reverse, best effort; leaves the slot as an unlinked DisplayPort slot (the DP DTO runs OTG1 again). Returns true when every step held.
bool run_hdmi_down(Ctx &c) {
    bool all = true;
    if (gHdmiLive && gRateMode != 1u && gRateMode != 0u) {      // hp3: the slot goes back to its base raster first (the next HDMI up and every DP relink start from mode 1)
        if (!run_hdmi_rate(c, 1u)) { all = false; N48LOG("DP2 HDMI down: the way back to mode 1 failed (mode %u stays)", gRateMode); }
        c.faulted = false;
    }
    n48dp2h::Step s[n48dp2h::kOffSteps]; n48dp2h::off_steps(s, hr());
    if (!hdmi_steps(c, s, n48dp2h::kOffSteps, true, 140)) all = false;
    c.faulted = false;
    if ((rd(hr().beEnCntl) & N48D2_BE_ENABLE_MASK) && !hdmi_cmd_xmit(c, n48dp2h::kActDisable, 0u, (uint8_t)gHdmiMode)) { all = false; c.faulted = false; }
    if (!(ctx_mode(c, gRateMode ? gRateMode : 1u) && stage_clock(c))) { all = false; c.faulted = false; }      // the DP DTO back first: OTG1 keeps a clock
    if (!hdmi_cmd_pclk(c, 0u)) { all = false; c.faulted = false; }
    if (!hdmi_counting(c, 149)) { all = false; c.faulted = false; }
    gHdmiLive = 0; gHdmiMode = n48dp2h::kDviMode; ++gHdmiDowns;
    N48LOG("DP2 HDMI down: %s; OTG1 on the DP DTO again (OTG1_PIXEL_RATE_CNTL 0x%08x), DIG3 front end 0x%08x, back end 0x%08x", all ? "done" : "done with a failed step",
           rd(abs1(kRateCntl)), rd(hr().feEnCntl), rd(hr().beEnCntl));
    return all;
}
bool run_hdmi_up(Ctx &c) {
    c.r->stage = 130;
    if (!gHdmiAllowed) return stop(c, N48DP2_OFF, 130);
    if (!gUp || gLinkLive || gHdmiLive) return stop(c, N48DP2_STATE, 131, 0, gLinkLive, gHdmiLive);
    const uint32_t otg = rd(abs2(kOtgControl));
    if ((otg & 0x10001u) != 0x10001u) return stop(c, N48DP2_STATE, 133, abs2(kOtgControl), otg, 0x10001);
    if (!hdmi_sense()) return stop(c, N48DP2_NO_SINK, 134, abs2(n48port::kHpdY), rd(abs2(n48port::kHpdY)));
    const uint32_t beEn = rd(hr().beEnCntl), feEn = rd(hr().feEnCntl);
    // In a boot that gave the HDMI display to the slot (no boot HDMI stage on pipe 2), an encoder that is still on is what the firmware
    // left behind: it is taken down below, after every other refusal, right before the first command.
    const bool leftover = !n48dp2h::hdmi_free(beEn, feEn);
    if (leftover && !gHdmiBootRelease) return stop(c, N48DP2_NOT_IDLE, 135, hr().beEnCntl, beEn, feEn);
    // the monitor first (reads only): nothing is changed for a sink that does not answer on DDC3
    uint32_t len = 0;
    const uint32_t er = n48dcn::hdmiEdidReadNow(gHdmiEdid, &len, hr().ddcLine);
    if (er != N48DR_OK || len < 128u) return stop(c, N48DP2_AUX, 136, 0, er, len);
    gHdmiEdidLen = len;
    const uint8_t initMode = n48dp2h::init_dig_mode(gHdmiAudioWanted != 0u, n48audpath::edid_hdmi_audio(gHdmiEdid, gHdmiEdidLen));
    {   // hp3 (H2): the monitor's HDMI 2.0 promises (HF-VSDB): the table may carry up to this pixel clock; above 340 MHz only with SCDC
        const Edid::Hdmi2Caps hc = Edid::hdmi2Caps(gHdmiEdid, len);
        gHdmiScdc = hc.scdc ? 1u : 0u;
        gHdmiLimitKhz = n48dp2hr::sink_limit_khz(hc.scdc || hc.maxTmdsKHz != 0u, hc.maxTmdsKHz, hc.scdc);
        N48LOG("DP2 HDMI: the monitor's HDMI 2.0 block: SCDC %u, max TMDS %u kHz -> table limit %u kHz", gHdmiScdc, hc.maxTmdsKHz, gHdmiLimitKhz);
    }
    if (!ring_reserve(c, 8u, 267)) return false;      // The bring-up's firmware commands and its take-down, reserved before the first write
    // The DisplayPort display left while the slot scanned another mode (165 Hz): back to the base raster first. Only here, after the sink
    // answered on its DDC line, so that nothing moves for a connector that cannot be lit after all.
    if (gRateMode >= 2u) {
        if (!run_idle_base(c)) return false;
        c.r->rc = N48DP2_OK; c.r->stage = 130;
    }
    if (!ctx_mode(c, gRateMode) || !n48dp2h::raster_ok(gRateMode, c.pixKhz)) return stop(c, N48DP2_CAPS, 132, 0, gRateMode, c.pixKhz);
    if (leftover) {      // once per boot: the row's own off list (every step an update to the off value), then judged again
        gHdmiBootRelease = 0u;
        N48LOG("DP2 HDMI up: the HDMI encoder is on although nothing of this boot drives it (back end 0x%08x, front end 0x%08x): the firmware's leftover is taken down first", beEn, feEn);
        n48dp2h::Step off[n48dp2h::kOffSteps]; n48dp2h::off_steps(off, hr());
        (void)hdmi_steps(c, off, n48dp2h::kOffSteps, true, 140); c.faulted = false;
        if ((rd(hr().beEnCntl) & N48D2_BE_ENABLE_MASK) && !hdmi_cmd_xmit(c, n48dp2h::kActDisable, 0u)) c.faulted = false;
        const uint32_t be2 = rd(hr().beEnCntl), fe2 = rd(hr().feEnCntl);
        c.r->stage = 130;
        if (!n48dp2h::hdmi_free(be2, fe2)) return stop(c, N48DP2_NOT_IDLE, 135, hr().beEnCntl, be2, fe2);
    }
    // 1. PLL3 at the running pixel clock for OTG1 (OTG1 still runs on the DP DTO: PIPE_DTO_SRC_SEL is set)
    c.r->stage = 137;
    {   struct UpModeGuard { uint8_t &v; ~UpModeGuard() { v = n48dp2h::kDviMode; } } upModeGuard{ gHdmiUpMode };
        gHdmiUpMode = initMode;
        if (!hdmi_cmd_pclk(c, c.pixKhz)) return false;
    }
    gHdmiMode = initMode;
    // 2. OTG1 onto the PHY PLL (Linux dccg401_set_dp_dto for a TMDS signal: DP_DTO_ENABLE and PIPE_DTO_SRC_SEL cleared); it must keep counting
    c.r->stage = 138;
    bool ok = upd(c, abs1(kRateCntl), kRateDtoEnable | kRateSrcSel, 0u) && hdmi_counting(c, 139);
    // 3. the transmitter, 4. the stream setup, 5. the register list of `disp2 connect` with OTG1 as DIG3's source
    if (ok) { c.r->stage = 140; ok = hdmi_cmd_xmit(c, n48dp2h::kActEnable, c.pixKhz, initMode); }
    if (ok) { c.r->stage = 141; ok = hdmi_cmd_setup(c, c.pixKhz, initMode); }
    if (ok) { n48dp2h::Step s[n48dp2h::kConnectSteps]; n48dp2h::connect_steps(s, hr(), initMode); ok = hdmi_steps(c, s, n48dp2h::kConnectSteps, false, 100); }
    // 6. verify: OTG1 counts, DIG3's front end and FIFO are on, its back end is enabled
    if (ok) {
        c.r->stage = 142;
        const uint32_t fe = rd(hr().feEnCntl), fifo = rd(hr().fifoCtrl0), be = rd(hr().beEnCntl);
        ok = hdmi_counting(c, 143) && ((fe & N48D2_DIG_FE_ENABLE_MASK) || stop(c, N48DP2_STREAM, 144, hr().feEnCntl, fe)) &&
             ((fifo & N48D2_FIFO_ENABLE_MASK) || stop(c, N48DP2_STREAM, 145, hr().fifoCtrl0, fifo)) && ((be & N48D2_BE_ENABLE_MASK) || stop(c, N48DP2_STREAM, 146, hr().beEnCntl, be));
    }
    if (!ok) {      // leave nothing half-lit: the reverse, best effort; the first failure stays in the report
        const Navi48Dp2Report keep = *c.r; c.faulted = false;
        (void)run_hdmi_down(c);
        const uint32_t cmds = c.r->commands; *c.r = keep; c.r->commands = cmds; c.faulted = true;
        N48LOG("DP2 HDMI up FAILED at stage %u reason %u (reg 0x%x value 0x%x): taken back to the idle DisplayPort slot", c.r->stage, c.r->reason, c.r->reg, c.r->value);
        return false;
    }
    gHdmiLive = 1; ++gHdmiUps; gHdmiMode = initMode;
    N48LOG("DP2 HDMI up: OTG1 drives the HDMI connector (%s, %s) at %u kHz; EDID %u bytes; OTG1_PIXEL_RATE_CNTL 0x%08x, OTG1_PHYPLL 0x%08x",
           hr().name, initMode == n48dp2h::kHdmiMode ? "HDMI" : "DVI", c.pixKhz, gHdmiEdidLen, rd(abs1(kRateCntl)), rd(N48D2_OTG1_PHYPLL_PIXEL_RATE_CNTL));
    return true;
}
}   // namespace dp2e

void dp2SetHdmiAllowed(bool on) { dp2e::gHdmiAllowed = on ? 1u : 0u; }
void dp2SetHdmiAudioWanted(bool on) { dp2e::gHdmiAudioWanted = on ? 1u : 0u; }
void dp2SetHdmiBootRelease(bool on) { dp2e::gHdmiBootRelease = on ? 1u : 0u; }      // 0.1.114
void dp2SetRingCarryOff(bool off) { dp2e::gRingCarryOff = off ? 1u : 0u; }      // 0.1.122
uint32_t dp2RingCarries() { return dp2e::gRingCarries | (dp2e::gRingCarryFails << 16); }
void dp2SetHdmiSizes(bool on) { dp2e::gHdmiSizes = on ? 1u : 0u; dp2e::gIdleBig = on ? 1u : 0u; }
bool dp2HdmiLive() { return dp2e::gHdmiLive != 0u; }

// ---- hp3 (stage P3 / H2): a rate change of the slot while it drives the HDMI connector (navi48_dp2_hdmi_rate_pure.h builds the plan) ----------------------------------
namespace dp2e {
// The firmware command of a plan step, rebuilt with the builders H1 proved (the plan's own bytes are not sent). mode: atom digmode of the TARGET.
bool hdmiTen(uint32_t pix) {
    return gHdmiLive && n48depth::hdmiFits(pix,gHdmiLimitKhz,gHdmiScdc) &&
        n48depth::hdmi(gHdmiEdid,gHdmiEdidLen);
}
bool hdmi_plan_cmd(Ctx &c, uint32_t arg, uint32_t newKhz) {
    const bool ten=hdmiTen(newKhz);
    dcn41_dmub_cmd cmd;
    switch (n48dp2hr::cmd_role(arg)) {
    case n48dp2hr::Cmd::XmitDisable: dcn41_dmub_build_transmitter_control_raw(&cmd, hr().phy, n48dp2h::kActDisable, (uint8_t)gHdmiMode, n48dp2h::kLanes, 0u, hr().hpdSel, 0, hr().connObj, 0, 0); return send(c, cmd, 254);
    case n48dp2hr::Cmd::PixelClock: dcn41_dmub_build_set_pixel_clock(&cmd, newKhz * 10u, hr().pll, hr().encObj, n48dp2hr::kHdmiMode, 0u, hr().crtc, ten?1u:0u); return send(c, cmd, 255);
    case n48dp2hr::Cmd::StreamSetup: dcn41_dmub_build_encoder_control(&cmd, hr().dig, n48dp2h::kActStreamSetup, n48dp2hr::kHdmiMode, n48dp2h::kLanes, newKhz, ten?3u:0u, true); return send(c, cmd, 256);
    case n48dp2hr::Cmd::XmitEnable: dcn41_dmub_build_transmitter_control_raw(&cmd, hr().phy, n48dp2h::kActEnable, n48dp2hr::kHdmiMode, n48dp2h::kLanes, ten?n48depth::tmds(newKhz):newKhz, hr().hpdSel, 0, hr().connObj, 0, 0);
        if (!send(c, cmd, 257)) return false;
        gHdmiMode = n48dp2hr::kHdmiMode; return true;
    default: return stop(c, N48DP2_STATE, 258, 0, arg);
    }
}
// One plan, step by step, inside the engine (its flags, its firmware ring). Every write was judged by the allow-list before the first one.
bool hdmi_plan_run(Ctx &c, const n48dp2r::Plan &p, uint32_t stageBase) {
    const bool ten=hdmiTen(p.pix_khz);
    const bool scramble=(ten?n48depth::tmds(p.pix_khz):p.pix_khz)>340000u;
    c.r->rate_steps = p.count;
    for (unsigned i = 0; i < p.count; ++i) {
        c.r->rate_step = i; c.r->stage = stageBase;
        ModeSet::Step s = p.steps[i].op;
        if (!alive(c)) return stop(c, N48DP2_STATE, 260, 0, i);
        switch (s.op) {
        case ModeSet::Op::Delay: if (s.arg >= 2000u) IOSleep((s.arg + 999u) / 1000u); else dcn_udelay(nullptr, s.arg); continue;
        case ModeSet::Op::Dmub: if (!hdmi_plan_cmd(c, s.arg, p.pix_khz)) return false; continue;
        case ModeSet::Op::Scdc: {
            s.value = scramble ? 3u : 0u;
            const uint32_t rc = n48dcn::hdmiScdcWrite(0x20u, s.value, hr().ddcLine);
            if (rc != N48DR_OK && s.value != 0u) return stop(c, N48DP2_AUX, 261, 0x20u, rc, s.value);      // a scrambled link the sink was not told about stays black
            if (rc != N48DR_OK) soft_note(c, 0x20u, rc, s.value);
            continue;
        }
        case ModeSet::Op::WaitFrames: {
            const uint32_t f0 = rd(abs2(kOtgFrame)); const uint64_t end = us_now() + 60000ull * (s.arg ? s.arg : 1u);
            while (((rd(abs2(kOtgFrame)) - f0) & 0xffffffu) < s.arg && us_now() < end && alive(c)) IOSleep(1);
            continue;      // a stopped OTG is judged by the measurement afterwards
        }
        default: break;
        }
        const uint32_t a = n48dp2r::address(s);
        if (s.op == ModeSet::Op::Write) { if (!wr(c, a, s.value & ~p.steps[i].write_zero)) return false; continue; }
        uint32_t v = rd(a);
        if (v == 0xffffffffu) return stop(c, N48DP2_STATE, 262, a, v);
        if (s.op==ModeSet::Op::Update && a==hr().hdmiControl && s.mask==6u) {
            const uint32_t target=(v&~0x31000106u)|(ten?0x11000000u:0u)|(scramble?6u:0u);
            if(!wr(c,a,target)) return false;
            continue;
        }
        if (s.op == ModeSet::Op::Update) { if (!wr(c, a, ((v & ~s.mask) | s.value) & ~p.steps[i].write_zero)) return false; continue; }
        if (s.op == ModeSet::Op::Require) { if ((v & s.mask) != s.value) return stop(c, N48DP2_STATE, 263, a, v, s.value); continue; }
        if (s.op != ModeSet::Op::WaitSet && s.op != ModeSet::Op::WaitClear && s.op != ModeSet::Op::WaitValue) return stop(c, N48DP2_STATE, 264, a, (uint32_t)s.op);
        const uint32_t want = s.op == ModeSet::Op::WaitSet ? s.mask : s.op == ModeSet::Op::WaitClear ? 0u : s.value;
        const uint64_t end = us_now() + s.arg;
        while ((v & s.mask) != want && us_now() < end && alive(c)) { if (s.arg >= 20000u) IOSleep(1); else dcn_udelay(nullptr, 10); v = rd(a); }
        if ((v & s.mask) == want) continue;
        if (!s.optional) return stop(c, N48DP2_STREAM, 265, a, v, want);
        soft_note(c, a, v, want);
    }
    c.r->rate_step = p.count;
    return true;
}
// The frame rate OTG1 counts must be the plan's (+-0.5 %), measured over ~300 ms.
bool hdmi_measure(Ctx &c, const n48dp2r::Plan &p, uint32_t reason) {
    const uint32_t expect = n48dp2r::milli_hz(p.pix_khz, p.htotal, p.vtotal);
    const uint32_t f0 = rd(abs2(kOtgFrame)); const uint64_t t0 = us_now(); IOSleep(300);
    const uint32_t f1 = rd(abs2(kOtgFrame)); const uint64_t t1 = us_now();
    const uint32_t frames = (f1 - f0) & 0xffffffu, us = (uint32_t)(t1 - t0), mhz = us ? (uint32_t)((uint64_t)frames * 1000000000ull / us) : 0u;
    c.r->rate_frames = frames; c.r->rate_window_us = us; c.r->rate_mhz = mhz; c.r->rate_expect_mhz = expect;
    const uint32_t tol = expect / 200u + 2000u;      // the window holds a fraction of a frame: 2 Hz of slack plus 0.5 %
    return (mhz + tol >= expect && mhz <= expect + tol) || stop(c, N48DP2_RATE, reason, abs2(kOtgFrame), mhz, expect);
}
bool run_hdmi_rate(Ctx &c, uint32_t mode) {
    c.r->stage = 150; c.r->rate_want = mode; c.r->rate_from = gRateMode; c.r->rate_now = gRateMode;
    if (!gHdmiAllowed) return stop(c, N48DP2_OFF, 150);
    if (!slot_up() || !gHdmiLive || !dp2PlaneActive() || !gRateMode) return stop(c, N48DP2_STATE, 151, 0, gHdmiLive, gRateMode);      // Or the adopted HdmiC display
    if (!n48dp2r::find(gModes, mode)) return stop(c, N48DP2_BAD_ARG, 152, 0, mode);
    if (mode == gRateMode) return true;
    const bool resize = n48dp2r::size_differs(gModes, mode, gRateMode);      // A change of size (4K60) only with gHdmiSizes (RX 9070 / 9070 XT)
    if (resize && !gHdmiSizes) return stop(c, N48DP2_RATE, 153, 0, mode);
    if (gRateMode == 1u && !gBoot60.valid) {      // the image of mode 1 (the way back) is read from the registers once, as the DP engine does
        RateRun x{ c.r, us_now() + 1000000ull, false, false, 0u };
        if (!rate_capture60(x)) { c.faulted = true; return false; }
    }
    struct Work { ModeSet::Plan scratch; n48dp2r::Plan plan, back; n48d1_geom ng, og; ModeSet::Step ex[n48dp2r::kSizeSteps], exb[n48dp2r::kSizeSteps]; };
    Work *w = static_cast<Work *>(IOMalloc(sizeof(Work)));
    if (!w) return stop(c, N48DP2_STATE, 154);
    struct Free { Work *w; ~Free() { IOFree(w, sizeof(Work)); } } freeWork{ w };
    const uint32_t from = gRateMode;
    const n48dp2r::Image *b60 = gBoot60.valid ? &gBoot60 : nullptr;
    {   // The display clock. The model wants DISPCLK >= ~1.045 x the pixel clock for one pipe (4K60 594 MHz: 620.7 MHz). The firmware runs 600 MHz
        // beside the main display at 60 Hz and 750 MHz beside it at 160 Hz: a mode above 600 MHz of DISPCLK is taken only while the clock that runs carries it.
        Edid::DetailedTiming tt{};
        // The need is the model's x 1.015 (n48dp2hr::disp_need_khz; x 1.045 before, the divider's step), and it is asked of EVERY mode whose clock is
        // readable: the RX 9060 XT's display clock is 272 MHz when its floor request was not taken, and nothing above ~268 MHz may then be programmed.
        const uint32_t need = n48dp2r::timing(gModes, mode, tt) ? n48dp2hr::disp_need_khz(tt.pixelClockKHz) : 0u;
        if (need != 0u) {
            const n48dal::Decoded d = n48dal::decode_clocks(amdgpu::RREG32(*gDcn.dev, n48dal::kRegPllReq), amdgpu::RREG32(*gDcn.dev, n48dal::kRegDfs0),
                                                            amdgpu::RREG32(*gDcn.dev, n48dal::kRegDfs1), amdgpu::RREG32(*gDcn.dev, n48dal::kRegDentist));
            if (!n48dp2hr::disp_carries(tt.pixelClockKHz, d.ok, d.dispKhz)) {
                N48LOG("DP2 HDMI rate: mode %u (%u kHz) needs DISPCLK >= %u kHz, it runs %u kHz (read %u): refused (1.015 x the pixel clock; on the RX 9070 XT the main display at its high rate raises the clock)", mode, tt.pixelClockKHz, need, d.dispKhz, d.ok ? 1u : 0u);
                return stop(c, N48DP2_RATE, 159, 0, d.dispKhz, need);
            }
        }
    }
    uint32_t nex = 0u, nexb = 0u;
    if (resize) {      // 919's way, on the HDMI row: the plane's size on the same buffers; the way back is the geometry in force now
        w->og = gD1Geom;
        const bool haveNew = (mode == 1u && gD1BaseValid) ? (w->ng = gD1Base, true) : n48dp2r::mode_geom(gModes, mode, b60, w->ng);
        if (!haveNew || w->ng.frame_bytes > gD1Geom.surf.buf_bytes) {
            N48LOG("DP2 HDMI rate: mode %u -> %u is a change of SIZE: refused (%s; frame %u bytes, buffers %u)", from, mode, haveNew ? "its frame does not fit the plane's buffers" : "no plane geometry for it",
                   haveNew ? w->ng.frame_bytes : 0u, gD1Geom.surf.buf_bytes);
            return stop(c, N48DP2_RATE, haveNew ? 158u : 157u, 0, haveNew ? w->ng.frame_bytes : 0u, gD1Geom.surf.buf_bytes);
        }
        nex = n48dp2r::size_steps(w->ng, w->ex); nexb = n48dp2r::size_steps(w->og, w->exb);
    }
    const n48dp2r::Why why = n48dp2hr::build(gModes, mode, from, b60, gHdmiScdc != 0u, gHdmiLimitKhz, w->scratch, w->plan, resize ? w->ex : nullptr, nex, hr());
    const n48dp2r::Why whyBack = why == n48dp2r::Why::Ok ? n48dp2hr::build(gModes, from, mode, b60, gHdmiScdc != 0u, gHdmiLimitKhz, w->scratch, w->back, resize ? w->exb : nullptr, nexb, hr()) : why;
    if (why != n48dp2r::Why::Ok || whyBack != n48dp2r::Why::Ok) return stop(c, N48DP2_RATE, 160u + (uint32_t)(why != n48dp2r::Why::Ok ? why : whyBack), 0, mode, gHdmiLimitKhz);
    for (int k = 0; k < 2; ++k) {      // BOTH directions are judged by the allow-list before the first write
        const n48dp2r::Plan &p = k ? w->back : w->plan;
        for (unsigned i = 0; i < p.count; ++i) {
            const ModeSet::Step &s = p.steps[i].op;
            if (s.op != ModeSet::Op::Write && s.op != ModeSet::Op::Update) continue;
            const char *whyNot = nullptr;
            if (dcn41_allow_classify(n48dp2r::address(s), gDcn.allow.mmio_dwords, nullptr, &whyNot) != DCN41_ALLOW_OK) return stop(c, N48DP2_ALLOW, 170, n48dp2r::address(s), i, (uint32_t)k);
        }
    }
    {   // The firmware commands of the change AND of its way back are reserved in the ring before the first write (reason 266)
        uint32_t cmds = 0u;
        for (int k = 0; k < 2; ++k) { const n48dp2r::Plan &p = k ? w->back : w->plan; for (unsigned i = 0; i < p.count; ++i) if (p.steps[i].op.op == ModeSet::Op::Dmub) ++cmds; }
        if (!ring_reserve(c, cmds, 266)) {
            N48LOG("DP2 HDMI rate: mode %u -> %u refused before its first write (the firmware ring, reason %u): the HDMI display keeps mode %u", from, mode, c.r->reason, from);
            return false;
        }
    }
    N48LOG("DP2 HDMI rate: mode %u -> %u (%u kHz, %u x %u, %u mHz); %u steps; sink SCDC %u, limit %u kHz", from, mode, w->plan.pix_khz, w->plan.htotal, w->plan.vtotal,
           n48dp2r::milli_hz(w->plan.pix_khz, w->plan.htotal, w->plan.vtotal), w->plan.count, gHdmiScdc, gHdmiLimitKhz);
    if (resize) {      // 919: the bundle's scan-out of this display is taken back first (the plane goes to A); it acquires again on the new geometry
        if (!gD1BaseValid) { gD1Base = gD1Geom; gD1BaseValid = 1u; }
        __atomic_store_n(&gDp2Resizing, 1u, __ATOMIC_RELEASE);
        (void)d1ClearConsole(w->og.frame_bytes > w->ng.frame_bytes ? w->og.frame_bytes : w->ng.frame_bytes);      // Black, not the stale picture read with another pitch
        (void)scanXRevoke(1u);
        N48LOG("DP2 HDMI rate: mode %u -> %u changes the SIZE %ux%u -> %ux%u (pitch %u -> %u bytes; the buffers stay, %u bytes)", from, mode, w->og.surf.w, w->og.surf.h, w->ng.surf.w, w->ng.surf.h,
               w->og.surf.pitch_bytes, w->ng.surf.pitch_bytes, gD1Geom.surf.buf_bytes);
    }
    __atomic_store_n(&gDp2RateBusy, 1u, __ATOMIC_RELEASE);      // no vblank sample of this display while its raster moves
    c.r->rate_mutated = 1u;
    bool ok = hdmi_plan_run(c, w->plan, 151) && hdmi_measure(c, w->plan, 155);
    if (ok && resize && !d1GeomResize(w->ng)) N48LOG("DP2 HDMI rate: the plane runs %ux%u but the geometry could not be recorded (the bundle's acquire will refuse until a restart)", w->ng.surf.w, w->ng.surf.h);
    if (resize) __atomic_store_n(&gDp2Resizing, 0u, __ATOMIC_RELEASE);
    if (ok) gRateMode = mode;
    else {
        const Navi48Dp2Report keep = *c.r; c.faulted = false;
        N48LOG("DP2 HDMI rate: mode %u -> %u STOPPED at step %u (reason %u reg 0x%x value 0x%x expect 0x%x): the way back", from, mode, keep.rate_step, keep.reason, keep.reg, keep.value, keep.expect);
        const bool back = hdmi_plan_run(c, w->back, 152) && hdmi_measure(c, w->back, 156);
        const uint32_t cmds = c.r->commands; *c.r = keep; c.r->commands = cmds; c.faulted = true;
        c.r->rate_restored = back ? 1u : 0u;
        if (!back) gRateMode = 0u;
        N48LOG("DP2 HDMI rate: the way back to mode %u %s", from, back ? "is verified" : "FAILED (unplug and plug the HDMI cable: the DVI bring-up starts over)");
    }
    {   IOLock *l = gSXLock[1];
        if (l) { IOLockLock(l); if (gSX[1].acquired) (void)n48scan::fc_rebase(gSX[1].fc, rd(N48D2_OTG1_FRAME_COUNT)); IOLockUnlock(l); }
        gVblX[0].valid = 0u; }
    __atomic_store_n(&gDp2RateBusy, 0u, __ATOMIC_RELEASE);
    c.r->rate_now = gRateMode;
    N48LOG("DP2 HDMI rate: %s; the HDMI display scans mode %u (%u frames in %u us = %u mHz, plan %u mHz)", ok ? "done" : "not done", gRateMode, c.r->rate_frames, c.r->rate_window_us, c.r->rate_mhz, c.r->rate_expect_mhz);
    return ok;
}
}   // namespace dp2e

// set_mode under HDMI (op4_set_mode -> dp2RateSet -> here): the engine op, asked again while "busy" for up to waitMs
void dp2HdmiRateSet(uint32_t mode, uint32_t waitMs, struct ::Navi48Dp2Report *out) {
    for (uint32_t waited = 0;; waited += 5u) {
        const uint32_t bad = dp2((uint32_t)N48DP2_OP_HDMIRATE_BASE + mode, N48DP2_MAGIC, out, nullptr);
        if (bad || out->rc != N48DP2_BUSY || waited >= waitMs) return;
        IOSleep(5);
    }
}
