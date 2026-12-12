// (S3 step 2, cold light levels 3..5) pipe 0 and the main monitor's DisplayPort link lit by us on a display core that
// nobody set up in this power cycle (after S3: card power was cut, our ladder ran, our DAL firmware start ran, AUX answers).
//
// WHAT RUNS, in this order (the order RX4Darwin's coldStart uses after S3, src/device.cpp):
//   1. the DCHUB global timer as the firmware had it (captured at boot), if it differs
//   2. dcn401_init_hw as Linux does it on hardware with nothing running (n48coldplan::kInit, 168 recorded steps)
//   3. the IP request window open
//   4. Linux's own steps for lighting pipe 0 at 3840x2160 / 533.25 MHz through the main connector's encoder
//      (n48coldplan::kPipe0Dig<n>, 481 recorded steps; the part before the "sleep" mark), cut in three:
//        level 3 = the raster (clocks, timing generator, pattern generator, OTG on)          -> OTG0 counts frames
//        level 4 = the encoder, the link (transmitter ENABLE by the DAL firmware + training), the stream -> monitor locks
//        level 5 = the plane on the firmware's console surface                                -> a picture
// The register lists are data (tools/gen-coldplan.py, from RX4Darwin's recordings of Linux; BSD-3 / MIT). The link itself (sink
// capabilities, transmitter ENABLE, 8b/10b training, training exit) is this driver's own proven sequence of the second
// DisplayPort link (navi48_dp2.inc), run here for the MAIN connector with its real numbers.
// Raw register access on purpose (the display layer's write allowlist belongs to the second-display engine); the firmware
// command ring goes through that engine's own `send`. Reached only in the late start with NVRAM navi48-s3light >= 3.
// LIMITS of this first version: the plan's values are Linux's for this one mode (the reference monitor's firmware mode); the
// firmware's captured words are used for the timer and the surface address and for the REPORT (how far the result is from the
// firmware-lit state), not yet for the steps. The console memory is not written: after S3 it holds whatever it holds.
// navi48_coldplan_table.h and navi48_bootcap.h are included at file scope by navi48_dcn.cpp (this file sits inside a namespace)
namespace dp2e { namespace cold {
using n48coldplan::Step;
constexpr uint32_t kPlanPixKhz = 533250u;
struct Stat { uint32_t run, writes, waits, timeouts, aux, auxFail, fwWords; int32_t failStep; char failOp; uint32_t failReg, failGot, failWant; };
// Foreign = a foreign DisplayPort main display (dpMainForeign): its own boot mode instead of the plan's 3840x2160. pixKhz = the
// pixel clock of the mode lit (the plan's for the reference monitor), dpgDim = its active size for the pattern generator, fwLinkKhz /
// fwLanes = the link the firmware trained (report only: the link here is trained at HBR2 x 4, the rate engine is told what it got).
struct Exec { Ctx *c; Regs r; uint32_t conn; Stat st; uint64_t surface; bool haveSurface, hpdSeen, foreign; uint32_t pixKhz, dpgDim, fwLinkKhz, fwLanes, fgn, fgnMiss; };
Exec *gX;      // single flight: the late start runs once
// Role swap (dcn/navi48_roleswap_pure.h, NVRAM navi48-roleswap=1): the boot capture is ANOTHER display's (the 1080p the firmware lit), so
// no step takes a word from it but the global timer, the console surface and the idle pipes' words: the plan's own values (Linux's for
// 3840x2160) everywhere else. And the plan for DIG2, which nothing recorded: the DIG1 plan through the connector exchange (p = 2).
bool gPlanOnly = false;
bool gClearIdleTtu = false;   // true ONLY for boot-time roleSwapLight / promote4kLight; NEVER on S3 wake
const dcn41_dp_promote60_overlay *gPromote60 = nullptr;   // dp4k same-connector 4K60 promote overlay
Step *gDig2 = nullptr;
const Step *planFor(uint32_t conn) {
    if (conn == 0u) return n48coldplan::kPipe0Dig0;
    if (conn == 1u) return n48coldplan::kPipe0Dig1;
    if (conn != 2u) return nullptr;
    if (!gDig2) {
        Step *d = (Step *)IOMalloc(sizeof(Step) * n48coldplan::kSteps);
        if (!d) return nullptr;
        for (uint32_t i = 0; i < n48coldplan::kSteps; i++) d[i] = n48swap::move_step(n48coldplan::kPipe0Dig1[i], 2u, gDcn.seg[1], gDcn.seg[2]);
        gDig2 = d;      // kept for the boot (a few KiB)
    }
    return gDig2;
}
uint32_t gColdLinkKhz = 0;      // The link the last cold light trained (x 4 lanes); 0 = none
inline uint32_t A(uint32_t seg, uint32_t off) { return gDcn.seg[seg] + off; }
// RAW register access. Everything in this file is written for the REAL main connector (main_real, the plan of that
// connector, regs(conn), the raw boot capture, the _raw firmware commands). The driver's ordinary accessors exchange connector 1 with
// the monitor's connector when the monitor is not on connector 1 (amdgpu_regs.h, "virtual port"): through them every per-connector
// write of this file landed on the OTHER connector's registers and the AUX read asked a line with no monitor (tester RX 9060 XT,
// monitor on connector 0: "DPCD 0x000 not readable", black after the wake). With the monitor on connector 1 the exchange is off
// and both accessors are the same two lines: nothing changes there.
inline uint32_t R32(uint32_t a) { return amdgpu::RREG32_raw(*gDcn.dev, a); }
inline void W32(uint32_t a, uint32_t v) { amdgpu::WREG32_raw(*gDcn.dev, a, v); }
inline void U32(uint32_t a, uint32_t mask, uint32_t bits) { W32(a, (R32(a) & ~mask) | (bits & mask)); }
bool capWord(uint32_t seg, uint32_t off, uint32_t &v) {      // the firmware-lit word of this boot, from the witness's boot capture
    const auto &st = n48bootcap::gStore;
    if (!(st.colValid & (1u << n48bootcap::ColArm))) return false;
    for (uint32_t i = 0; i < n48bootcap::kCensusRows; i++)
        if (n48bootcap::kCensus[i].seg == seg && n48bootcap::kCensus[i].off == off) { v = st.col[n48bootcap::ColArm][i]; return v != 0xffffffffu; }
    return false;
}
// ---- AUX of the main connector, raw ----
bool cAuxRead(void *, uint32_t off, uint32_t *v) { *v = R32(A(2, off + gX->r.kAuxDelta)); return *v != 0xffffffffu; }
bool cAuxWrite(void *, uint32_t off, uint32_t v) { W32(A(2, off + gX->r.kAuxDelta), v); return true; }
bool cAuxGuard(void *p) { return alive(*static_cast<Ctx *>(p)); }
void cAuxDelay(void *, uint32_t us) { pause_us(us); }
// ---- training callbacks (the second link's, with the main connector's registers and real PHY / hot-plug numbers) ----
bool cPattern(void *p, unsigned tps) {
    Ctx &c = *static_cast<Ctx *>(p); const uint32_t sel = pattern_sel(tps);
    if (sel == 0xffffffffu) return stop(c, N48DP2_TRAINING, 300, tps);
    W32(A(2, gX->r.kPatternSel), sel); U32(A(2, gX->r.kLinkCntl), 0x10u, 0u); U32(A(2, gX->r.kDphyCntl), 0x10000u, 0u); U32(A(2, gX->r.kPrbs), 1u, 0u);
    return alive(c);
}
bool cLanes(void *p, uint8_t v, uint8_t e) {
    Ctx &c = *static_cast<Ctx *>(p);
    for (unsigned lane = 0; lane < 4; ++lane) {
        dcn41_dmub_cmd cmd; dcn41_dmub_build_transmitter_control_raw(&cmd, (uint8_t)gX->conn, 11, (uint8_t)(v | (e << 3)), 4, c.plan.link_khz, (uint8_t)(gX->conn + 1u), 0, 0x13, 0xf6, 0);
        if (!send(c, cmd, 230u + lane)) return false;
    }
    return true;
}
bool cWait(void *p, uint32_t us) { pause_us(us); return alive(*static_cast<Ctx *>(p)); }
bool cHealthy(void *p) { return alive(*static_cast<Ctx *>(p)) && (!gX->hpdSeen || (R32(A(2, gX->r.kHpdStatus)) & 2u) != 0u); }

// The sink's wake. After a real S3 the monitor has been without a source for the whole sleep and may still be in its own
// standby when the link is due: its first AUX replies do not come. One probe read with a state of its own (a failed transfer poisons
// its state; the link's own state stays clean); a monitor that answers it costs nothing more. One that does not is asked again every
// 100 ms for at most 5 s, each time after a DPCD 0x600 = 1 (D0) write as the wake request (Linux: wake_up_aux_channel). The time spent
// here is added to the cold light's deadline. false = it never answered: the caller's own read then fails and reports as before.
bool sinkWake(Exec &x) {
    Ctx &c = *x.c; const Regs &r = x.r;
    const uint64_t t0 = us_now(), d0 = c.deadline; uint32_t tries = 0; int shown = -1;
    for (;;) {
        c.deadline = d0 + (us_now() - t0);
        dcn41_aux1_state probe{}; uint8_t caps[16] = {};
        if (tries) { dcn41_aux1_state w{}; uint8_t d0v = 1; (void)dcn41_aux1_transfer(&c.link.aux_io, &w, true, true, 0x600u, &d0v, 1); pause_us(1000); }
        const int rc = (int)dcn41_aux1_transfer(&c.link.aux_io, &probe, true, false, 0x000u, caps, 16); tries++;
        const uint32_t ms = (uint32_t)((us_now() - t0) / 1000ull), hpd = R32(A(2, r.kHpdStatus));
        if (rc == DCN41_AUX_OK) {
            if (tries > 1u) N48LOG("cold link: the sink answers after %u ms (%u tries): DPCD rev 0x%02x; hot-plug status 0x%08x", ms, tries, caps[0], hpd);
            c.deadline = d0 + (us_now() - t0); return true;
        }
        if ((int)probe.last_class != shown) {
            shown = (int)probe.last_class;
            N48LOG("cold link: the sink does not answer (try %u at %u ms): AUX result %d class %u status 0x%08x stage %u; hot-plug status 0x%08x; AUX_CONTROL 0x%08x; asking again for up to 5 s",
                   tries, ms, rc, (unsigned)probe.last_class, probe.status, probe.stage, hpd, R32(A(2, r.kAuxControl)));
        }
        if (us_now() - t0 >= 5000000ull) { N48LOG("cold link: the sink did not answer in %u ms (%u tries)", ms, tries); c.deadline = d0 + (us_now() - t0); return false; }
        IOSleep(100);
    }
}
// The link: sink capabilities, lanes, transmitter ENABLE, sink setup, training, training exit. The plan's 't' step.
bool link(Exec &x) {
    Ctx &c = *x.c; const Regs &r = x.r;
    (void)sinkWake(x);
    const uint32_t hpd = R32(A(2, r.kHpdStatus));
    x.hpdSeen = hpd != 0xffffffffu && (hpd & 2u) != 0u;
    if (!dpcd_read(c, 0x000, c.r->dpcd, 16)) { N48LOG("cold link: DPCD 0x000 not readable (AUX rc in reason %u)", c.r->reason); return false; }
    Caps caps = decode(c.r->dpcd);
    if (caps.extended) { if (!dpcd_read(c, 0x2200, c.r->ext, 16)) return false; c.r->have_ext = 1; caps = decode(c.r->ext); }
    c.plan = plan(caps);
    if (x.foreign) N48LOG("cold link: foreign main display: the firmware had trained %u kHz x %u lanes; this light trains %u kHz x 4 (plan ok %u)", x.fwLinkKhz, x.fwLanes, c.plan.link_khz, c.plan.ok);
    N48LOG("cold link: connector %u (PHY %u, hot-plug select %u, hot-plug status 0x%08x%s): DPCD rev 0x%02x max rate 0x%02x lanes %u TPS3 %u TPS4 %u; plan ok %u, %u kHz, TPS%u",
           x.conn, x.conn, x.conn + 1u, hpd, x.hpdSeen ? "" : " NOT sensed: not required during training", caps.rev, caps.rate, caps.lanes, caps.tps3, caps.tps4, c.plan.ok, c.plan.link_khz, c.plan.eq_pattern);
    if (!c.plan.ok) return stop(c, N48DP2_CAPS, 1, 0x80000000u, ((uint32_t)caps.rev << 16) | (caps.rate << 8) | caps.lanes);
    W32(A(2, r.kConfig), 3u);                                    // four lanes
    U32(A(2, r.kScram), 0x10u, 0x10u);                           // DPHY_SCRAMBLER_ADVANCE
    { dcn41_dmub_cmd cmd; dcn41_dmub_build_transmitter_control_raw(&cmd, (uint8_t)x.conn, 1, 0, 4, c.plan.link_khz, (uint8_t)(x.conn + 1u), 0, 0, 0xf4, 0);
      if (!send(c, cmd, 220)) { N48LOG("cold link: transmitter ENABLE refused (rc %u reason %u reg 0x%x value 0x%x expect 0x%x)", c.r->rc, c.r->reason, c.r->reg, c.r->value, c.r->expect); return false; } }
    const uint32_t be = R32(A(2, r.kBeEn)); uint32_t sc = R32(A(1, r.kSymclk));
    N48LOG("cold link: transmitter ENABLE consumed (firmware mode %u); DIG back end enable 0x%x, SYMCLK 0x%08x", c.mode, be, sc);
    if (!(be & 1u)) return stop(c, N48DP2_FIRMWARE, 250, A(2, r.kBeEn), be, 1);
    if (!(sc & kSymclkRootEnable)) U32(A(1, r.kSymclk), kSymclkRootEnable, kSymclkRootEnable);
    if (!dpcd_set(c, 0x600, 1)) return false;
    IOSleep(2);
    if (!dpcd_set(c, 0x102, 0)) return false;
    if (caps.rev >= 0x14u && !dpcd_set(c, 0x120, 0)) return false;
    if (!dpcd_set(c, 0x108, 1) || !dpcd_set(c, 0x107, (uint8_t)c.plan.downspread_ctrl) || !dpcd_set(c, 0x101, (uint8_t)c.plan.lane_count_set) || !dpcd_set(c, 0x100, (uint8_t)c.plan.bw)) return false;
    c.link.source_ctx = &c; c.link.pattern = cPattern; c.link.lanes = cLanes; c.link.wait = cWait; c.link.healthy = cHealthy;
    const dcn41_dp_training_config cfg{ true, caps.cr_us, caps.eq_us, c.plan.eq_pattern };
    const auto e = dcn41_dp_link_train(&c.link, &cfg);
    const auto &t = c.link.training;
    N48LOG("cold link: training result %u stage %u iteration %u first %u; lane status %02x %02x align %02x adjust %02x %02x; voltage %u pre-emphasis %u; AUX transfers %u, firmware commands %u",
           (unsigned)e, t.stage, t.iteration, (unsigned)t.first_error, t.status[0], t.status[1], t.status[2], t.status[4], t.status[5], t.voltage, t.preemphasis, c.link.aux.transfers, c.r->commands);
    if (e != DCN41_DP_TRAIN_OK) return stop(c, N48DP2_TRAINING, 1000u + (uint32_t)e, 0, t.stage, t.iteration);
    // training exit: sink out of training, source to video idle (stage_exit)
    if (!dpcd_write(c, 0x102, 0)) return false;
    W32(A(2, r.kDphyInternal), 0u);
    U32(A(2, r.kFraming), 0x0003ffffu | 0x01000000u | 0x10000000u, 0x2000u | ((c.plan.lane_count_set & 0x80u) ? 0x10000000u : 0u));
    U32(A(2, r.kScram), 0x0003ff00u, 0x1ffu << 8); U32(A(2, r.kLinkCntl), 0x10u, 0x10u); U32(A(2, r.kDphyCntl), 0x10000u, 0u); U32(A(2, r.kPrbs), 1u, 0u);
    IOSleep(5);
    uint8_t s[3] = {};
    if (!dpcd_read(c, 0x202, s, 3)) return false;
    N48LOG("cold link: after the training exit: lane status %02x %02x align %02x", s[0], s[1], s[2]);
    return ((s[0] & 0x77) == 0x77 && (s[1] & 0x77) == 0x77 && (s[2] & 1) && s[0] != 255) || stop(c, N48DP2_TRAINING, 2, 0x80000202u, ((uint32_t)s[0] << 16) | ((uint32_t)s[1] << 8) | s[2]);
}

// A plan step whose value belongs to the reference monitor's 3840x2160 mode, on a foreign main display. The plan already takes
// the firmware's word for the timing generator's totals / blanking / sync, the pixel clock DTO, the hub's request parameters and the
// surface ('X' / 'Y' steps); these few still carry Linux's numbers for 4K: the global sync (VSTARTUP / VUPDATE / VREADY, P-state, the
// vertical timing generator, interrupt 2 position: a VSTARTUP of 61 lines does not fit a 1440p blanking of 41), V_TOTAL_MIN / MAX while
// the timing is programmed, the DP stream's MSA timing words, and the pattern generator's size. Each is written as the firmware had it
// in this boot (the boot capture, under the step's own mask); the pattern generator gets the mode's active size. A register the
// capture does not hold keeps the plan's value (counted; coldForeignCheck refuses to arm such a display). true = handled here.
// NOT taken from the firmware: the stream's depth. The plan's DP_PIXEL_FORMAT (8 bpc) and MSA MISC0 (8 bpc) stay as recorded, one
// consistent pair (a firmware depth of 10 bpc with the plan's MISC0 of 8 would be a stream the monitor reads wrongly); the rate engine
// writes the row's own depth with its next change (mainS3Hold). And VID_N stays the plan's 0x8000, the N this file's VID_M is computed for.
bool nameHas(const char *n, const char *w) {      // no strstr in the kernel's headers
    if (!n) return false;
    for (; *n; ++n) { const char *p = n, *q = w; while (*p && *q && *p == *q) { ++p; ++q; } if (!*q) return true; }
    return false;
}
bool foreignStep(Exec &x, const Step &e, uint32_t a) {
    if (e.seg != 2u) return false;
    if (e.op == 'Y' && nameHas(e.name, "_DP_VID_N")) { U32(a, e.mask, e.value); x.st.writes++; x.fgn++; return true; }
    if (!(e.op == 'W' || e.op == 'U' || e.op == 'M')) return false;
    if (e.off == 0x1856u) { W32(a, x.dpgDim); x.st.writes++; x.fgn++; return true; }      // DPG0_DPG_DIMENSIONS: (width << 16) | height
    bool mode = false;
    switch (e.off) {
    case 0x1b30u: case 0x1b31u: mode = e.value != 0u; break;                              // OTG0_OTG_V_TOTAL_MIN / MAX with the plan's 4K total
    case 0x1b85u: case 0x1b86u: case 0x1b87u: case 0x1b9fu: case 0x1b63u: mode = true; break;   // VSTARTUP / VUPDATE / VREADY / PSTATE / VINT2
    case 0x0530u: mode = (e.mask & 0x7fff7fffu) == 0x7fff7fffu; break;                    // VTG0_CONTROL's timing fields
    default: mode = nameHas(e.name, "_DP_MSA_TIMING_PARAM"); break;
    }
    if (!mode) return false;
    uint32_t fw = 0;
    if (!capWord(e.seg, e.off, fw)) { x.fgnMiss++; return false; }
    if (e.op == 'U') W32(a, (R32(a) & ~e.mask) | (fw & e.mask)); else W32(a, fw);
    x.st.writes++; x.st.fwWords++; x.fgn++;
    return true;
}
// One list, steps [from, to). init: 'C' copies a register of the same segment (the init recording); in the plan 'C' copies from
// another lit pipe and is left out (there is none). A failed require, an unknown step or a failed link stops the run.
bool run(Exec &x, const Step *s, uint32_t from, uint32_t to, bool init, const char *what) {
    static const uint8_t kOui[3] = { 0x00, 0x00, 0x1a }, k303[9] = { 0, 0, 0, 0, 0, 0, 0x1f, 0, 0 };
    Stat &st = x.st;
    for (uint32_t i = from; i < to; i++) {
        const Step &e = s[i];
        const bool reg = e.seg >= 1u && e.seg <= 3u;
        const uint32_t a = reg ? A(e.seg, e.off) : 0u;
        if (reg && a >= gDcn.dev->rmmioSize / 4) { st.failStep = (int32_t)i; st.failOp = e.op; st.failReg = a; return false; }
        if (!alive(*x.c)) { st.failStep = (int32_t)i; st.failOp = '!'; return false; }
        st.run++;
        if (gPromote60 && !init && reg) {
            if (e.op == 'M' && e.arg < 4u) { W32(a, gPromote60->msa[e.arg]); st.writes++; continue; }
            if (e.op == 'W' || e.op == 'K' || e.op == 'X' || e.op == 'Y' || e.op == 'U') {
                const bool skipZeroVmm = (e.seg == 2u && (e.off == 0x1b30u || e.off == 0x1b31u) && e.value == 0u);
                uint32_t pv = 0;
                if (!skipZeroVmm && dcn41_dp_promote60_lookup(gPromote60, e.seg, e.off, e.mask, &pv)) {
                    if (e.op == 'U' || e.op == 'Y') {
                        const uint32_t cur = R32(a);
                        if (cur == 0xffffffffu) { st.failStep = (int32_t)i; st.failOp = e.op; st.failReg = a; st.failGot = cur; return false; }
                        W32(a, (cur & ~e.mask) | (pv & e.mask));
                    } else W32(a, pv);
                    st.writes++;
                    continue;
                }
            }
        }
        if (x.foreign && foreignStep(x, e, a)) continue;      // 0.1.152
        switch (e.op) {
        case '1': case '2': case '3': case 'O': break;
        case 'R': { const uint32_t v = R32(a); if (v == 0xffffffffu || (v & e.mask) != e.value) { st.failStep = (int32_t)i; st.failOp = 'R'; st.failReg = a; st.failGot = v; st.failWant = e.value;
                        N48LOG("cold %s: step %u REQUIRE failed: %s: reads 0x%08x, mask 0x%08x, wanted 0x%08x", what, i, e.name, v, e.mask, e.value); return false; } break; }
        case 'W': case 'K': case 'M': W32(a, e.value); st.writes++; break;
        case 'X': { uint32_t fw = 0; const bool cap = !gPlanOnly && capWord(e.seg, e.off, fw); W32(a, cap ? fw : e.value); st.writes++; if (cap) st.fwWords++; break; }      // Written once = the firmware's word
        case 'Y': { uint32_t fw = 0; const bool cap = !gPlanOnly && capWord(e.seg, e.off, fw); const uint32_t v = R32(a);
                    if (v == 0xffffffffu) { st.failStep = (int32_t)i; st.failOp = 'Y'; st.failReg = a; st.failGot = v; return false; }
                    W32(a, (v & ~e.mask) | ((cap ? fw : e.value) & e.mask)); st.writes++; if (cap) st.fwWords++; break; }
        case 'U': { const uint32_t v = R32(a); if (v == 0xffffffffu) { st.failStep = (int32_t)i; st.failOp = 'U'; st.failReg = a; st.failGot = v; return false; } W32(a, (v & ~e.mask) | e.value); st.writes++; break; }
        case 'm': { const uint32_t m = vid_m(x.pixKhz, x.c->plan.link_khz); U32(a, e.mask, m); st.writes++; break; }
        case 'T': { uint32_t v = 0, t = 0; st.waits++;
                    for (;; t += 10u) { v = R32(a); if ((v & e.mask) == e.value) break; if (t >= e.arg) { if (st.timeouts++ < 6u) N48LOG("cold %s: step %u wait timed out after %u us: %s: reads 0x%08x, mask 0x%08x, wanted 0x%08x (continuing, as Linux does)", what, i, e.arg, e.name, v, e.mask, e.value); break; } dcn_udelay(nullptr, 10); }
                    break; }
        case 'D': pause_us(e.arg); break;
        case 'C': if (init) { W32(a, R32(A(e.seg, e.arg))); st.writes++; }
                  else { uint32_t fw = 0; if (!gPlanOnly && capWord(e.seg, e.off, fw)) { W32(a, fw); st.writes++; } }      // "as the lit pipe has it": there is no lit pipe; the firmware-lit word of this boot instead
                  break;
        case 'H': if (!x.haveSurface) { st.failStep = (int32_t)i; st.failOp = 'H'; return false; } W32(a, (uint32_t)(x.surface >> 32)); st.writes++; break;
        case 'L': if (!x.haveSurface) { st.failStep = (int32_t)i; st.failOp = 'L'; return false; } W32(a, (uint32_t)x.surface); st.writes++; break;
        case 'a': { uint8_t b[9]; const bool oui = (e.arg & 1u) == 0u; const unsigned n = oui ? 3u : 9u; memcpy(b, oui ? kOui : k303, n); st.aux++;
                    if ((int)dcn41_aux1_transfer(&x.c->link.aux_io, &x.c->link.aux, true, true, oui ? 0x300u : 0x303u, b, n) != DCN41_AUX_OK) st.auxFail++;
                    break; }
        case 't': if (!link(x)) { st.failStep = (int32_t)i; st.failOp = 't'; return false; } break;
        default: st.failStep = (int32_t)i; st.failOp = e.op; N48LOG("cold %s: step %u has an op this build does not know ('%c')", what, i, e.op); return false;
        }
    }
    return true;
}
// How far the registers the plan wrote are from the firmware-lit capture (report only).
void report(const Step *s, uint32_t to, const char *what) {
    uint32_t rows = 0, differ = 0, noCap = 0, shown = 0;
    for (uint32_t i = 0; i < to; i++) {
        const Step &e = s[i];
        if (!(e.op == 'W' || e.op == 'U' || e.op == 'X' || e.op == 'Y' || e.op == 'K' || e.op == 'M' || e.op == 'm' || e.op == 'H' || e.op == 'L') || e.seg < 1u || e.seg > 3u) continue;
        bool first = true; uint32_t mask = 0;
        for (uint32_t j = 0; j < to; j++) if (s[j].seg == e.seg && s[j].off == e.off && (s[j].op == 'W' || s[j].op == 'U' || s[j].op == 'X' || s[j].op == 'Y' || s[j].op == 'K' || s[j].op == 'M' || s[j].op == 'm' || s[j].op == 'H' || s[j].op == 'L')) {
            if (j < i) { first = false; break; }
            mask |= (s[j].op == 'U' || s[j].op == 'Y' || s[j].op == 'm') ? s[j].mask : 0xffffffffu;
        }
        if (!first) continue;
        rows++;
        uint32_t fw = 0; if (!capWord(e.seg, e.off, fw)) { noCap++; continue; }
        const uint32_t now = R32(A(e.seg, e.off));
        if ((now & mask) != (fw & mask)) { differ++; if (shown++ < 14u) N48LOG("cold %s: differs from the firmware: seg %u off 0x%04x now 0x%08x firmware 0x%08x under mask 0x%08x (%s)", what, e.seg, e.off, now, fw, mask, e.name); }
    }
    N48LOG("cold %s: of %u registers written, %u differ from the firmware-lit capture under the written masks, %u are not in the capture", what, rows, differ, noCap);
}
// (levels 6 / 7) Linux's init list power-gates pipes 1..3, which resets their registers, while the firmware leaves them
// powered with its own idle words (each hub's timing-generator select = its number, DET 3 segments each, the idle pipe-1 words the
// second display's plane step checks). Power them on as the firmware had them and write those words back from the boot capture.
// Rows written back from the boot capture under their masks (the hub's global arbiter after the init list)
void restoreRows(const Step *rows, uint32_t n, const char *what) {
    uint32_t wrote = 0, same = 0, miss = 0;
    for (uint32_t i = 0; i < n; i++) {
        const Step &e = rows[i]; uint32_t fw = 0;
        if (!capWord(e.seg, e.off, fw)) { miss++; continue; }
        const uint32_t a = A(e.seg, e.off), cur = R32(a), want = (cur & ~e.mask) | (fw & e.mask);
        if (cur == 0xffffffffu) { miss++; continue; }
        if (cur != want) { W32(a, want); wrote++; } else same++;
    }
    N48LOG("cold %s: %u words written back from the capture, %u already equal, %u not in the capture", what, wrote, same, miss);
}
void idleRestore() {
    static const uint16_t kPg[6] = { 0x82u, 0x84u, 0x86u, 0x8bu, 0x8du, 0x8fu };      // DOMAIN1..3 (HUBP), DOMAIN17..19 (DPP) PG_CONFIG
    uint32_t pgOn = 0, pgMiss = 0, pgSlow = 0, wrote = 0, same = 0, miss = 0;
    for (uint32_t i = 0; i < 6u; i++) {
        uint32_t fw = 0, fwSt = 0;
        if (!capWord(2u, kPg[i], fw)) { pgMiss++; continue; }
        (void)capWord(2u, kPg[i] + 1u, fwSt);
        if (R32(A(2, kPg[i])) != fw) W32(A(2, kPg[i]), fw);
        uint32_t t = 0, st = 0;
        for (; t < 1000u; t++) { st = R32(A(2, kPg[i] + 1u)); if ((st & 0xc0000000u) == (fwSt & 0xc0000000u)) break; dcn_udelay(nullptr, 10); }
        if (t >= 1000u) { pgSlow++; N48LOG("cold idle: DOMAIN PG_CONFIG 0x%x: status 0x%08x did not reach the firmware's 0x%08x in 10 ms", kPg[i], st, fwSt); } else pgOn++;
    }
    for (uint32_t i = 0; i < n48coldplan::kIdleSteps; i++) {
        const Step &e = n48coldplan::kIdle[i]; uint32_t fw = 0;
        if (!capWord(e.seg, e.off, fw)) { miss++; continue; }
        const uint32_t a = A(e.seg, e.off), cur = R32(a), want = (cur & ~e.mask) | (fw & e.mask);
        if (cur == 0xffffffffu) { miss++; continue; }
        if (cur != want) { W32(a, want); wrote++; } else same++;
    }
    // HUBP_TTU_DISABLE (DCHUBP_CNTL bit 12; hubp2_set_blank_regs writes it with BLANK_EN): the power gating above reset it to 1 on pipes
    // 1..3, the firmware leaves it 0 (a pipe the second display takes then gets no urgency: ODM underflow, the 9 Dec 2026 swap boot).
    // ONLY in the role swap's own run (n48swap::idle_hubp_cntl). 0.1.159 cleared it in every run, so in every wake from sleep too: the
    // second display was relit with TTU on, the power firmware gave no answer to the first clock floor after the wake (DAL 0x9, 2 s), the
    // policy was not held and every 160 Hz round after it was refused: no desktop after a wake (10 Dec 2026; 0.1.158 keeps the bit and wakes).
    uint32_t ttu = 0, hc[4] = {};
    for (uint32_t h = 1; h < 4u; h++) {
        const uint32_t a = A(2, 0x5f4u + 0xdcu * h), v = R32(a), w = n48swap::idle_hubp_cntl(gClearIdleTtu, v);
        if (w != v) { W32(a, w); ttu++; }
        hc[h] = w;
    }
    if (ttu) N48LOG("cold idle: HUBP_TTU_DISABLE cleared on %u idle pipe(s), as the firmware leaves them (boot light)", ttu);
    else if (!gClearIdleTtu) N48LOG("cold idle: HUBP_TTU_DISABLE kept as the power gating left it (a wake from sleep): HUBP1..3_DCHUBP_CNTL 0x%08x 0x%08x 0x%08x", hc[1], hc[2], hc[3]);
    uint32_t detSlow = 0;
    for (uint32_t d = 0; d < 4u; d++) {
        const uint32_t a = A(2, 0x4bbu + d); uint32_t v = R32(a), t = 0;
        for (; t < 10000u && ((v >> 8) & 0x1fu) != (v & 0x1fu); t++) { dcn_udelay(nullptr, 10); v = R32(a); }
        if (t >= 10000u) detSlow++;
    }
    N48LOG("cold idle: power domains on %u (not in the capture %u, slow %u); %u idle words written back from the capture, %u already equal, %u not in the capture; DET0..3 0x%x 0x%x 0x%x 0x%x (%u not settled); HUBP1_DCHUBP_CNTL 0x%08x",
           pgOn, pgMiss, pgSlow, wrote, same, miss, R32(A(2, 0x4bbu)), R32(A(2, 0x4bcu)), R32(A(2, 0x4bdu)), R32(A(2, 0x4beu)), detSlow, R32(A(2, 0x6d0u)));
}
} }   // namespace dp2e::cold

// The entry: level 3, 4 or 5. Returns 0 when the level's proof holds; the text is for the registry.
uint32_t coldLightRun(uint32_t level, char *note, size_t cap) {
    using namespace dp2e; using namespace dp2e::cold;
    if (note && cap) note[0] = 0;
    auto say = [&](uint32_t rc, const char *fmt, ...) -> uint32_t { if (note && cap) { va_list ap; va_start(ap, fmt); vsnprintf(note, cap, fmt, ap); va_end(ap); N48LOG("coldlight: %s", note); } return rc; };
    if (level < 3u || level > 7u) return say(1, "level %u is not one of 3..7", level);
    const uint32_t asked = level;
    if (level > 5u) level = 5u;      // 6 and 7 = all of 5, then the idle pipes and the native activation (Navi48Bringup.cpp)
    if (!gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) return say(2, "the display layer is not armed");
    const uint32_t conn = main_real(amdgpu::gPortSwap.on != 0u, amdgpu::gPortSwap.port);
    const Step *plan = (conn == 2u && !gPlanOnly) ? nullptr : planFor(conn);      // DIG2's derived plan only for the role swap (stage 1)
    if (!plan) return say(3, "no recorded plan for the main connector %u (plans exist for DIG0 and DIG1)", conn);
    uint32_t iEnc = 0, iPlane = 0, iSleep = 0;
    const Regs rr = regs(conn);
    for (uint32_t i = 0; i < n48coldplan::kSteps; i++) {
        if (!iEnc && plan[i].op == 'U' && plan[i].seg == 2u && plan[i].off == rr.kFeCntl) iEnc = i;
        if (!iPlane && plan[i].op == '3') iPlane = i;
        if (!iSleep && plan[i].op == '4') iSleep = i;
    }
    if (!iEnc || iPlane <= iEnc || iSleep <= iPlane) return say(4, "the plan's marks are not where expected (%u / %u / %u)", iEnc, iPlane, iSleep);
    Ctx *c = IONew(Ctx, 1); Navi48Dp2Report *rep = IONew(Navi48Dp2Report, 1); Exec *x = IONew(Exec, 1);
    if (!c || !rep || !x) { if (c) IODelete(c, Ctx, 1); if (rep) IODelete(rep, Navi48Dp2Report, 1); if (x) IODelete(x, Exec, 1); return say(5, "no memory"); }
    memset((void *)c, 0, sizeof(*c)); bzero(rep, sizeof *rep); bzero(x, sizeof *x);
    c->r = rep; c->start = us_now(); c->deadline = c->start + 8000000ull; c->faulted = false;
    x->c = c; x->r = rr; x->conn = conn; x->st.failStep = -1; gX = x;
    x->pixKhz = gPromote60 ? gPromote60->pixel_khz : kPlanPixKhz; x->dpgDim = (3840u << 16) | 2160u;
    if (!gPlanOnly && dpMainForeign()) {      // The monitor's own boot mode (NVRAM navi48-s3foreign=1 armed this resume)
        Edid::DetailedTiming bt{}; uint32_t lk = 0, ln = 0;
        if (!mainS3BootTiming(bt, lk, ln)) { gX = nullptr; IODelete(c, Ctx, 1); IODelete(rep, Navi48Dp2Report, 1); IODelete(x, Exec, 1); return say(6, "foreign main display without a boot timing from the rate engine: not lit"); }
        x->foreign = true; x->pixKhz = bt.pixelClockKHz; x->dpgDim = ((uint32_t)bt.hActive << 16) | bt.vActive; x->fwLinkKhz = lk; x->fwLanes = ln;
        N48LOG("coldlight: foreign main display: boot mode %ux%u, %u kHz (totals %u x %u); the firmware's link %u kHz x %u", bt.hActive, bt.vActive, bt.pixelClockKHz, bt.hTotal(), bt.vTotal(), lk, ln);
    }
    c->link.aux_io = dcn41_aux1_io{ c, cAuxRead, cAuxWrite, cAuxGuard, cAuxDelay };
    uint32_t lo = 0, hi = 0;
    if (capWord(2u, 0x060au, lo) && capWord(2u, 0x060bu, hi)) {
        x->surface = ((uint64_t)(hi & 0xffffu) << 32) | lo;
        const uint64_t fbBase = (uint64_t)(R32(A(2, 0x475u)) & 0xffffffu) << 24, fbTop = ((uint64_t)(R32(A(2, 0x476u)) & 0xffffffu) + 1ull) << 24;
        x->haveSurface = x->surface >= fbBase && x->surface < fbTop;
        N48LOG("coldlight: the firmware's console surface 0x%llx (frame-buffer window 0x%llx..0x%llx): %s", (unsigned long long)x->surface, (unsigned long long)fbBase, (unsigned long long)fbTop, x->haveSurface ? "usable" : "OUTSIDE the window, the plane will not be programmed");
    } else N48LOG("coldlight: the boot capture has no console surface address: the plane will not be programmed");
    uint32_t rc = 0; const char *where = "";
    do {
        // 1. the global timer as the firmware had it
        { uint32_t fw = 0; const uint32_t a = A(2, 0x527u), now = R32(a);
          if (capWord(2u, 0x527u, fw)) { if ((now & 0x100fu) != (fw & 0x100fu)) { W32(a, (now & ~0x100fu) | (fw & 0xfu)); W32(a, (R32(a) & ~0x100fu) | (fw & 0x100fu)); }
              N48LOG("coldlight: DCHUB global timer 0x%08x -> 0x%08x (firmware 0x%08x)", now, R32(a), fw); }
          else N48LOG("coldlight: DCHUB global timer reads 0x%08x; not in the boot capture, left as it is", now); }
        // 2. + 3. dcn401_init_hw, the IP request window
        where = "init";
        if (!run(*x, n48coldplan::kInit, 0u, n48coldplan::kInitSteps, true, where)) { rc = 10; break; }
        W32(A(2, 0x00a0u), R32(A(2, 0x00a0u)) | 1u);
        if (!gPlanOnly) restoreRows(n48coldplan::kHub, n48coldplan::kHubSteps, "hub arbiter");      // 0.1.27 (the role swap keeps Linux's: the firmware's are for the 1080p)
        // 3b. the main connector's AUX again (the init list sets up the link encoders; the pads and the engine as level 2 left them)
        { const uint32_t mA = A(2, rr.kDdcMask), cA = A(2, kAuxCtrl5), eA = A(2, rr.kAuxControl); const uint32_t m0 = R32(mA), c0 = R32(cA), e0 = R32(eA); uint32_t fw = 0;
          if (!(m0 & kPadAuxMode)) W32(mA, m0 | kPadAuxMode);
          if (c0 & rr.kPadI2cBit) W32(cA, c0 & ~rr.kPadI2cBit);
          const uint32_t want = (!gPlanOnly && capWord(2u, rr.kAuxControl, fw)) ? fw : ((e0 & ~kAuxHpdSelMask) | (conn << 20) | kAuxEngineBits);
          if (e0 != want) W32(eA, want);
          N48LOG("coldlight: main AUX after the init list: DDC mask 0x%08x -> 0x%08x, AUX_CTRL_5 0x%08x -> 0x%08x, AUX_CONTROL 0x%08x -> 0x%08x", m0, R32(mA), c0, R32(cA), e0, R32(eA)); }
        N48LOG("coldlight: init: %u steps, %u writes, %u waits (%u timed out); IP request 0x%08x; OTG0 control 0x%08x", x->st.run, x->st.writes, x->st.waits, x->st.timeouts, R32(A(2, 0x00a0u)), R32(A(2, 0x1b43u)));
        // 4a. level 3: the raster
        where = "raster";
        if (!run(*x, plan, 0u, iEnc, false, where)) { rc = 20; break; }
        { const uint32_t f0 = R32(A(2, 0x1b4du)); IOSleep(500); const uint32_t f1 = R32(A(2, 0x1b4du));
          N48LOG("coldlight: raster: plan steps 0..%u done (%u writes so far, %u waits, %u timed out); OTG0 control 0x%08x; OTG0 frames in 500 ms: %u (0x%x -> 0x%x; 60 Hz = 30)",
                 iEnc - 1u, x->st.writes, x->st.waits, x->st.timeouts, R32(A(2, 0x1b43u)), (f1 - f0) & 0xffffffu, f0, f1);
          if (f1 == f0) { rc = 21; break; } }
        if (level == 3u) { report(plan, iEnc, where); break; }
        // 4b. level 4: encoder, link, stream
        where = "link";
        if (!run(*x, plan, iEnc, iPlane, false, where)) { rc = 30; break; }
        { IOSleep(50); uint8_t s[4] = {}; const bool ok = dpcd_read(*c, 0x202, s, 4);
          const uint32_t vs = R32(A(2, rr.kVidStream));
          N48LOG("coldlight: link: plan steps %u..%u done; sink lane status %02x %02x align %02x sink status %02x (read %u); VID_STREAM 0x%08x VID_M 0x%x; AUX writes of the plan %u (%u failed)",
                 iEnc, iPlane - 1u, s[0], s[1], s[2], s[3], (unsigned)ok, vs, R32(A(2, rr.kVidM)), x->st.aux, x->st.auxFail);
          if (!ok || (s[0] & 0x77) != 0x77 || (s[1] & 0x77) != 0x77 || !(s[2] & 1)) { rc = 31; break; }
          if (!(vs & 0x10000u)) { rc = 32; break; } }
        if (level == 4u) { report(plan, iPlane, where); break; }
        // 4c. level 5: the plane
        where = "plane";
        if (!x->haveSurface) { rc = 40; break; }
        if (!run(*x, plan, iPlane, iSleep, false, where)) { rc = 41; break; }
        { IOSleep(100); const uint32_t f0 = R32(A(2, 0x1b4du)); IOSleep(500); const uint32_t f1 = R32(A(2, 0x1b4du));
          uint8_t s[4] = {}; const bool ok = dpcd_read(*c, 0x202, s, 4);
          N48LOG("coldlight: plane: plan steps %u..%u done; surface 0x%08x%08x; OTG0 frames in 500 ms: %u; sink lane status %02x %02x align %02x sink status %02x (read %u)",
                 iPlane, iSleep - 1u, R32(A(2, 0x060bu)), R32(A(2, 0x060au)), (f1 - f0) & 0xffffffu, s[0], s[1], s[2], s[3], (unsigned)ok);
          if (f1 == f0) { rc = 42; break; } }
        report(plan, iSleep, where);
        if (asked >= 6u) { where = "idle pipes"; idleRestore(); }
    } while (false);
    const Stat st = x->st;
    char fgnNote[120] = "";
    if (x->foreign) snprintf(fgnNote, sizeof fgnNote, "; foreign mode: %u step(s) as the firmware had them, %u not in the capture; trained %u kHz", x->fgn, x->fgnMiss, c->plan.link_khz);
    gColdLinkKhz = c->plan.ok ? c->plan.link_khz : 0u;
    const uint32_t r0 = rep->rc, r1 = rep->reason, r2 = rep->reg, r3 = rep->value, r4 = rep->expect;
    gX = nullptr; IODelete(c, Ctx, 1); IODelete(rep, Navi48Dp2Report, 1); IODelete(x, Exec, 1);
    if (rc) return say(rc, "level %u FAILED in '%s' (code %u): step %d op '%c' register 0x%x read 0x%08x wanted 0x%08x; link engine rc %u reason %u reg 0x%x value 0x%x expect 0x%x; %u steps run, %u writes, %u waits (%u timed out)",
                       level, where, rc, st.failStep, st.failOp ? st.failOp : '-', st.failReg, st.failGot, st.failWant, r0, r1, r2, r3, r4, st.run, st.writes, st.waits, st.timeouts);
    return say(0, "level %u reached ('%s'): %u steps run, %u writes (%u firmware words), %u waits (%u timed out), main connector %u%s", level, where, st.run, st.writes, st.fwWords, st.waits, st.timeouts, conn,
               fgnNote);
}

uint32_t coldLinkKhz() { return dp2e::cold::gColdLinkKhz; }

// May the resume light THIS foreign main display? Asked once, when the sleep is armed (nothing is written). 0 = yes:
// the main connector has a recorded plan, the boot capture holds the firmware's word for every step the foreign light takes from it
// (all but the one register no card reads back, HUBP0_DCHUBP_MCACHEID_CONFIG), and that capture IS the boot timing the rate engine
// found in the EDID: totals, pixel clock, the stream's MSA totals and active size, and a console surface.
uint32_t coldForeignCheck(const Edid::DetailedTiming &t, char *why, size_t cap) {
    using namespace dp2e; using namespace dp2e::cold;
    auto no = [&](uint32_t rc, const char *fmt, ...) -> uint32_t { if (why && cap) { va_list ap; va_start(ap, fmt); vsnprintf(why, cap, fmt, ap); va_end(ap); } return rc; };
    if (why && cap) why[0] = 0;
    if (!gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) return no(1, "the display layer is not armed");
    if (!(n48bootcap::gStore.colValid & (1u << n48bootcap::ColArm))) return no(2, "no boot capture of the firmware-lit display");
    const uint32_t conn = main_real(amdgpu::gPortSwap.on != 0u, amdgpu::gPortSwap.port);
    const Step *plan = conn == 0u ? n48coldplan::kPipe0Dig0 : conn == 1u ? n48coldplan::kPipe0Dig1 : nullptr;
    if (!plan) return no(3, "no recorded plan for the main connector %u", conn);
    const Regs rr = regs(conn);
    uint32_t ht = 0, vt = 0, ph = 0, m1 = 0, m4 = 0, lo = 0, hi = 0;
    if (!capWord(2u, 0x1b2au, ht) || !capWord(2u, 0x1b2fu, vt) || !capWord(1u, 0x0081u, ph) || !capWord(2u, rr.kMsa1, m1) || !capWord(2u, rr.kMsa4, m4) ||
        !capWord(2u, 0x060au, lo) || !capWord(2u, 0x060bu, hi)) return no(4, "the boot capture lacks a timing word (totals, pixel clock, MSA or surface)");
    if (ht != t.hTotal() - 1u || vt != t.vTotal() - 1u) return no(5, "the firmware's totals %u x %u are not the boot timing's %u x %u", ht + 1u, vt + 1u, t.hTotal(), t.vTotal());
    if ((uint64_t)ph != (uint64_t)t.pixelClockKHz * 1000ull) return no(6, "the firmware's pixel clock %u Hz is not the boot timing's %u kHz", ph, t.pixelClockKHz);
    if (m1 != ((t.hTotal() << 16) | t.vTotal()) || m4 != (((uint32_t)t.hActive << 16) | t.vActive))
        return no(7, "the firmware stream's MSA (totals 0x%08x, active 0x%08x) is not the boot timing %ux%u in %ux%u", m1, m4, t.hActive, t.vActive, t.hTotal(), t.vTotal());
    uint32_t miss = 0, firstSeg = 0, firstOff = 0;
    for (uint32_t i = 0; i < n48coldplan::kSteps; i++) {
        const Step &e = plan[i];
        if (e.seg < 1u || e.seg > 3u || (e.seg == 2u && e.off == 0x05fbu)) continue;
        bool need = e.op == 'X' || e.op == 'Y' || e.op == 'C';
        if (!need && e.seg == 2u && (e.op == 'W' || e.op == 'U' || e.op == 'M'))
            need = (e.off == 0x1b30u || e.off == 0x1b31u) ? e.value != 0u : (e.off == 0x1b85u || e.off == 0x1b86u || e.off == 0x1b87u || e.off == 0x1b9fu || e.off == 0x1b63u) ? true :
                   e.off == 0x0530u ? (e.mask & 0x7fff7fffu) == 0x7fff7fffu : nameHas(e.name, "_DP_MSA_TIMING_PARAM");
        uint32_t fw = 0;
        if (need && !capWord(e.seg, e.off, fw)) { if (!miss) { firstSeg = e.seg; firstOff = e.off; } miss++; }
    }
    if (miss) return no(8, "%u plan step(s) have no firmware word in the boot capture (first: seg %u off 0x%04x)", miss, firstSeg, firstOff);
    return 0u;
}

// (S3 resume) the main monitor back to D0 before the return to 60 Hz that runs at the sleep notice. By then macOS has put the
// displays to sleep and RDNA4FB has sent DPCD SET_POWER = D3: the sink still answers AUX reads but takes no link training (0.1.31: the
// return's DPCD 0x102 write got no reply, rc 3). One raw AUX write of 0x600 = 1 on the main connector, repeated until acknowledged
// (a sink leaving D3 may need tens of ms), then a short settle. 0 = acknowledged.
uint32_t coldSinkWake(char *note, size_t cap) {
    using namespace dp2e; using namespace dp2e::cold;
    if (note && cap) note[0] = 0;
    if (!gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) { if (note) snprintf(note, cap, "display layer not armed"); return 2u; }
    const uint32_t conn = main_real(amdgpu::gPortSwap.on != 0u, amdgpu::gPortSwap.port);
    Ctx *c = IONew(Ctx, 1); Navi48Dp2Report *rep = IONew(Navi48Dp2Report, 1); Exec *x = IONew(Exec, 1);
    if (!c || !rep || !x) { if (c) IODelete(c, Ctx, 1); if (rep) IODelete(rep, Navi48Dp2Report, 1); if (x) IODelete(x, Exec, 1); if (note) snprintf(note, cap, "no memory"); return 5u; }
    memset((void *)c, 0, sizeof(*c)); bzero(rep, sizeof *rep); bzero(x, sizeof *x);
    c->r = rep; c->start = us_now(); c->deadline = c->start + 2000000ull; c->faulted = false;
    x->c = c; x->r = regs(conn); x->conn = conn; x->st.failStep = -1;
    Exec *const before = gX; gX = x;
    c->link.aux_io = dcn41_aux1_io{ c, cAuxRead, cAuxWrite, cAuxGuard, cAuxDelay };
    uint32_t tries = 0; int last = -1; uint8_t back = 0xff, st[3] = { 0, 0, 0 };
    for (; tries < 25u; tries++) {
        uint8_t one = 1;
        last = (int)dcn41_aux1_transfer(&c->link.aux_io, &c->link.aux, true, true, 0x600u, &one, 1);
        if (last == DCN41_AUX_OK) break;
        IOSleep(20);
    }
    if (last == DCN41_AUX_OK) {
        IOSleep(60);
        (void)dcn41_aux1_transfer(&c->link.aux_io, &c->link.aux, true, false, 0x600u, &back, 1);
        (void)dcn41_aux1_transfer(&c->link.aux_io, &c->link.aux, true, false, 0x202u, st, 3);
    }
    // The registers the return's guard wants unchanged (n48dpboot::stable), and the hot-plug sense for 600 ms after the wake: a
    // monitor leaving its sleep may pulse hot-plug, and the return stops at the first guard call that sees it low (0.1.31 and 0.1.41 both
    // stopped at the DPCD 0x102 access right after the return's own D0 write).
    {
        static const uint16_t kStable[] = { 0x21b7, 0x21e0, 0x16ce, 0x16d7, 0x16d8, 0x16d9, 0x28d4, 0x291d, 0x28f7, 0x1762, 0x1764 };
        uint32_t v0[11]; for (unsigned i = 0; i < 11u; i++) v0[i] = dcn_rreg(&gDcn, gDcn.seg[2] + kStable[i]);
        uint32_t low = 0, firstLowMs = 0, lastLowMs = 0, changes = 0, prev = v0[9];
        for (uint32_t ms = 0; ms < 600u; ms += 5u) {
            const uint32_t h = dcn_rreg(&gDcn, gDcn.seg[2] + 0x1762);
            if ((h & 0x12u) != 0x12u) { if (!low) firstLowMs = ms; lastLowMs = ms; low++; }
            if (h != prev) { changes++; prev = h; }
            IOSleep(5);
        }
        uint32_t v1[11]; for (unsigned i = 0; i < 11u; i++) v1[i] = dcn_rreg(&gDcn, gDcn.seg[2] + kStable[i]);
        N48LOG("s3resume: before the sleep: hot-plug sense over 600 ms after the wake: low in %u of 120 samples (first at %u ms, last at %u ms), %u value changes, now 0x%08x",
               low, firstLowMs, lastLowMs, changes, prev);
        N48LOG("s3resume: before the sleep: guard registers at the wake / 600 ms later: 21b7 %x/%x 21e0 %x/%x 16ce %x/%x 16d7 %x/%x 16d8 %x/%x 16d9 %x/%x 28d4 %x/%x 291d %x/%x 28f7 %x/%x 1762 %x/%x 1764 %x/%x",
               v0[0], v1[0], v0[1], v1[1], v0[2], v1[2], v0[3], v1[3], v0[4], v1[4], v0[5], v1[5], v0[6], v1[6], v0[7], v1[7], v0[8], v1[8], v0[9], v1[9], v0[10], v1[10]);
    }
    const uint32_t aux = c->link.aux.transfers;
    gX = before; IODelete(c, Ctx, 1); IODelete(rep, Navi48Dp2Report, 1); IODelete(x, Exec, 1);
    if (note) snprintf(note, cap, "sink wake on connector %u: DPCD 0x600 = 1 %s after %u repeat(s) (AUX rc %d), reads back 0x%02x, lane status %02x %02x align %02x, %u AUX transfer(s)",
                       conn, last == DCN41_AUX_OK ? "acknowledged" : "NOT acknowledged", tries, last, back, st[0], st[1], st[2], aux);
    N48LOG("s3resume: before the sleep: %s", note ? note : "sink wake");
    return last == DCN41_AUX_OK ? 0u : 1u;
}

// Role swap, stage 1 (dcn/navi48_roleswap_pure.h; NVRAM navi48-roleswap=1, one boot). The firmware lit `from` (a foreign display) on pipe 0;
// the reference 4K is on `to`. Called after this driver's DAL firmware runs and after the display clock floor is held: the firmware's
// stream and link on `from` off (the pattern of the second link's own stop: video stream, front end, the firmware's transmitter DISABLE,
// back end), OTG0 stopped, the exchange moved to `to`, then the cold light of the 4K on pipe 0 with the plan's own values (levels 3..5 and
// the idle pipes). Raw accessors throughout (the REAL connectors). 0 = the 4K is lit; the text says how far it came.
// Role swap: DISPCLK / DPPCLK to 600 MHz (the firmware's values when it lights the 4K itself) through the resume's rest floors: two
// hard minimums with no lease, no DP memory policy, no DCF pin, so the boot's 160 Hz round later starts from the qualified boot's state.
uint32_t roleSwapClocks(char *note, size_t cap) {
    if (note && cap) note[0] = 0;
    if (!gDcn.dev) return 9u;
    const uint32_t rc = amdgpu::dal_dp_s3_rest_floors(*gDcn.dev, note, cap);
    if (rc == 0u) {
        char rb[200]; const bool ok = amdgpu::dal_dp_shared_clock_boot_rebase(*gDcn.dev, gDcn.seg[1], rb, sizeof(rb));
        N48LOG("roleswap: the 160 Hz round's rest clocks %s: %s", ok ? "rebased" : "NOT rebased (the round may refuse its start clocks)", rb);
    }
    return rc;
}
// Role swap, after the light: what the qualified boot's firmware leaves and the 160 Hz round checks (the same gaps the S3 resume
// closes in s3RoundPrep, there from its own capture). The power domains the cold light gates (DOMAIN0, DSC 16 / 22 / 25) on as the
// boot capture had them; the main AUX's boot-proof words (n48dpboot stable rules 0x16ce..0x16d9: the timings the firmware used on
// its own AUX) on the 4K's AUX. Then the round's own checks are run read-only and every failing row is logged.
void roleSwapRoundPrep() {
    using namespace dp2e; using namespace dp2e::cold;
    static const uint16_t kPg[4] = { 0x80u, 0x89u, 0x92u, 0x98u };
    for (uint32_t i = 0; i < 4u; i++) {
        uint32_t fw = 0, fwSt = 0;
        if (!capWord(2u, kPg[i], fw)) continue;
        (void)capWord(2u, kPg[i] + 1u, fwSt);
        const uint32_t before = R32(A(2, kPg[i])), stBefore = R32(A(2, kPg[i] + 1u));
        if (before != fw) W32(A(2, kPg[i]), fw);
        uint32_t t = 0, st = 0;
        for (; t < 1000u; t++) { st = R32(A(2, kPg[i] + 1u)); if ((st & 0xc0000000u) == (fwSt & 0xc0000000u)) break; dcn_udelay(nullptr, 10); }
        N48LOG("roleswap: power domain PG_CONFIG 0x%x 0x%08x -> 0x%08x (capture), status 0x%08x -> 0x%08x (capture 0x%08x)%s", kPg[i], before, fw, stBefore, st, fwSt, t >= 1000u ? " NOT reached" : "");
    }
    for (const auto &r : n48dpboot::stable) {
        if (r.off < 0x16ceu || r.off > 0x16d9u) continue;      // the AUX block only (exchanged to the 4K's AUX by the accessor)
        const uint32_t a = gDcn.seg[2] + r.off, v = dplt_rd2(r.off);
        if (v == 0xffffffffu || n48dpboot::rule(r, v)) continue;
        const uint32_t want = (v & ~r.mask) | r.value;
        dcn_wreg(&gDcn, a, want);
        N48LOG("roleswap: boot-proof seg2+0x%x 0x%08x -> 0x%08x (read back 0x%08x)", r.off, v, want, dplt_rd2(r.off));
    }
    uint32_t off = 0, val = 0;
    const int bad = n48dpboot::first_failing_rule([](uint32_t o) { return dplt_rd2(o); }, off, val);
    N48LOG("roleswap: boot-proof rules: %s (rule %d seg2+0x%x = 0x%08x)", bad < 0 ? "all pass" : "one FAILS", bad, off, val);
    const auto readSeg = [](void *, unsigned seg, uint32_t o, uint32_t *v) {
        if (seg < 1 || seg > 3 || !gDcn.dev) return false;
        const uint64_t a = (uint64_t)gDcn.seg[seg] + o; if (a >= gDcn.dev->rmmioSize / 4) return false;
        *v = dcn_rreg(&gDcn, (uint32_t)a); return *v != 0xffffffffu; };
    // Pipe 0's front end as the firmware leaves it when it lights the 4K itself (the preflight's configuration rows, reasons 1 and 2:
    // surface, format, colour bypass, the 1:1 scaler, the blender). The cold light programmed Linux's equivalent (scaler bypassed);
    // the picture is the same. Power / reset rows (reason 4) are never written here.
    {
        dcn41_dp_ms_precheck fix[64]{};
        const unsigned n = dcn41_dp160_modeset_precheck_all(nullptr, readSeg, fix, 64);
        unsigned wrote = 0, skipped = 0;
        for (unsigned i = 0; i < n && i < 64u; ++i) {
            const auto &r = fix[i];
            if ((r.reason != 1u && r.reason != 2u) || r.segment < 1u || r.segment > 3u ||
                n48rounds::tolerated_row(r.segment, r.offset, r.mask, r.expected)) { skipped++; continue; }
            const uint32_t a = gDcn.seg[r.segment] + r.offset, cur = dcn_rreg(&gDcn, a);
            if (cur == 0xffffffffu) { skipped++; continue; }
            dcn_wreg(&gDcn, a, (cur & ~r.mask) | (r.expected & r.mask));
            wrote++;
        }
        N48LOG("roleswap: pipe 0 front end to the firmware's 4K values: %u failing row(s), %u written, %u left alone", n, wrote, skipped);
    }
    dcn41_dp_ms_precheck rows[8]{};
    const unsigned failing = dcn41_dp160_modeset_precheck_all(nullptr, readSeg, rows, 8);
    N48LOG("roleswap: the 160 Hz round's front-end preflight: %u failing row(s)", failing);
    for (unsigned i = 0; i < failing && i < 8u; ++i)
        N48LOG("roleswap:   row %u reason %u seg%u+0x%x mask 0x%08x expected 0x%08x observed 0x%08x%s", rows[i].index, rows[i].reason, rows[i].segment,
               rows[i].offset, rows[i].mask, rows[i].expected, rows[i].observed,
               n48rounds::tolerated_row(rows[i].segment, rows[i].offset, rows[i].mask, rows[i].expected) ? " (tolerated)" : "");
}
uint32_t roleSwapLight(uint32_t from, uint32_t to, char *note, size_t cap) {
    using namespace dp2e; using namespace dp2e::cold;
    if (note && cap) note[0] = 0;
    auto say = [&](uint32_t rc, const char *fmt, ...) -> uint32_t { if (note && cap) { va_list ap; va_start(ap, fmt); vsnprintf(note, cap, fmt, ap); va_end(ap); N48LOG("roleswap: %s", note); } return rc; };
    if (from >= n48port::kDpConnectors || to >= n48port::kDpConnectors || from == to) return say(1, "connectors %u -> %u are not two DisplayPort connectors", from, to);
    if (!gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE) || gDcn.seg[1] == 0u || gDcn.seg[2] == 0u) return say(2, "the display layer is not armed");
    if (amdgpu::gPortSwap.on && amdgpu::gPortSwap.port == to) {
        // The native boot already turned the exchange to the 4K's connector (its EDID, its rates); the firmware's display is still on `from`.
        // Back to the lit layout for the steps that turn it off (every register and firmware command below means the REAL `from`);
        // step 4 turns the exchange to `to` again.
        __atomic_store_n(&amdgpu::gPortSwap.on, 0u, __ATOMIC_RELEASE);
        amdgpu::gPortSwap.port = from; amdgpu::gPortSwap.aux = from; amdgpu::gPortSwap.edidPort = from;
        dcn41_dmub_set_port(from);
        if (n48port::active(from)) __atomic_store_n(&amdgpu::gPortSwap.on, 1u, __ATOMIC_RELEASE);
        N48LOG("roleswap: the exchange is back on the lit connector %u for the firmware display's off steps", from);
    }
    if (amdgpu::gPortSwap.on && amdgpu::gPortSwap.port != from) return say(3, "the exchange already names connector %u, not the lit %u", amdgpu::gPortSwap.port, from);
    const Regs ro = regs(from);
    const uint32_t otgA = A(2, 0x1b43u);
    N48LOG("roleswap: before: OTG0 control 0x%08x; connector %u: video stream 0x%08x, front end 0x%08x, back end 0x%08x, hot-plug 0x%08x; connector %u: back end 0x%08x, hot-plug 0x%08x",
           R32(otgA), from, R32(A(2, ro.kVidStream)), R32(A(2, ro.kFeEn)), R32(A(2, ro.kBeEn)), R32(A(2, ro.kHpdStatus)), to, R32(A(2, regs(to).kBeEn)), R32(A(2, regs(to).kHpdStatus)));
    // 1. the stream: DP_VID_STREAM_ENABLE off, wait for its status (bit 16) to drop; the front end off
    U32(A(2, ro.kVidStream), 1u, 0u);
    uint32_t t = 0; for (; t < 50u && (R32(A(2, ro.kVidStream)) & 0x10000u); t++) IOSleep(1);
    U32(A(2, ro.kFeEn), 1u, 0u);
    // 2. the link: the firmware's transmitter DISABLE on the REAL phy / hot-plug numbers, then the back end
    Ctx *c = IONew(Ctx, 1); Navi48Dp2Report *rep = IONew(Navi48Dp2Report, 1);
    if (!c || !rep) { if (c) IODelete(c, Ctx, 1); if (rep) IODelete(rep, Navi48Dp2Report, 1); return say(5, "no memory (the stream of connector %u is already off)", from); }
    memset((void *)c, 0, sizeof(*c)); bzero(rep, sizeof *rep);
    c->r = rep; c->start = us_now(); c->deadline = c->start + 2000000ull; c->faulted = false;
    dcn41_dmub_cmd cmd; dcn41_dmub_build_transmitter_control_raw(&cmd, (uint8_t)from, 0, 0, 0, 0, (uint8_t)(from + 1u), 0, 0x13, 0xf4, 0);
    const bool txOff = send(*c, cmd, 241);
    const uint32_t txRc = rep->rc, txReason = rep->reason;
    IODelete(c, Ctx, 1); IODelete(rep, Navi48Dp2Report, 1);
    if (R32(A(2, ro.kBeEn)) & 1u) U32(A(2, ro.kBeEn), 1u, 0u);
    // 3. pipe 0's timing generator off (the plan's first REQUIRE: not running), at most 100 ms for the frame to end
    U32(otgA, 1u, 0u);
    for (t = 0; t < 100u && (R32(otgA) & 0x00010001u); t++) IOSleep(1);
    N48LOG("roleswap: firmware display off: transmitter DISABLE %s (rc %u reason %u); video stream 0x%08x front end 0x%08x back end 0x%08x; OTG0 control 0x%08x after %u ms",
           txOff ? "consumed" : "REFUSED", txRc, txReason, R32(A(2, ro.kVidStream)), R32(A(2, ro.kFeEn)), R32(A(2, ro.kBeEn)), R32(otgA), t);
    if (R32(otgA) & 0x00010001u) return say(10, "OTG0 did not stop (control 0x%08x): the 4K is not lit; connector %u's stream is off", R32(otgA), from);
    // 4. the exchange: from here on "connector 1" of every engine is the 4K's connector
    amdgpu::gPortSwap.seg1 = gDcn.seg[1]; amdgpu::gPortSwap.seg2 = gDcn.seg[2];
    amdgpu::gPortSwap.lo = gDcn.seg[1] + n48port::kWindowLo1; amdgpu::gPortSwap.hi = gDcn.seg[2] + n48port::kWindowHi2;
    amdgpu::gPortSwap.port = to; amdgpu::gPortSwap.aux = to; amdgpu::gPortSwap.edidPort = to;
    dcn41_dmub_set_port(to);
    __atomic_store_n(&amdgpu::gPortSwap.on, n48port::active(to) ? 1u : 0u, __ATOMIC_RELEASE);
    if (gDcn.owner) gDcn.owner->setProperty("Navi48,DpConnector", (uint64_t)to, 32);
    // 5. the 4K on pipe 0
    static char cnote[420];
    gPlanOnly = true;
    gClearIdleTtu = true;
    const uint32_t crc = coldLightRun(6u, cnote, sizeof cnote);
    gClearIdleTtu = false;
    gPlanOnly = false;
    if (crc) return say(20 + crc, "the cold light of the 4K on connector %u stopped (code %u): %s", to, crc, cnote);
    return say(0, "the 4K on connector %u is lit on pipe 0 (the firmware's display on connector %u is off): %s", to, from, cnote);
}

// Same-connector 4K60 promote for non-reference 4K DSC monitors whose GOP booted at a lower resolution (e.g. 1024x768).
uint32_t promote4kLight(uint32_t conn, const dcn41_dp_promote60_overlay &ov60, char *note, size_t cap) {
    using namespace dp2e; using namespace dp2e::cold;
    if (note && cap) note[0] = 0;
    auto say = [&](uint32_t rc, const char *fmt, ...) -> uint32_t {
        if (note && cap) { va_list ap; va_start(ap, fmt); vsnprintf(note, cap, fmt, ap); va_end(ap); N48LOG("dp4k promote light: %s", note); }
        return rc;
    };
    if (conn >= n48port::kDpConnectors || !ov60.valid) return say(1, "invalid connector %u or overlay", conn);
    if (!gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE) || gDcn.seg[1] == 0u || gDcn.seg[2] == 0u)
        return say(2, "the display layer is not armed");
    const Regs ro = regs(conn);
    const uint32_t otgA = A(2, 0x1b43u);
    U32(A(2, ro.kVidStream), 1u, 0u);
    uint32_t t = 0; for (; t < 50u && (R32(A(2, ro.kVidStream)) & 0x10000u); t++) IOSleep(1);
    U32(A(2, ro.kFeEn), 1u, 0u);
    Ctx *c = IONew(Ctx, 1); Navi48Dp2Report *rep = IONew(Navi48Dp2Report, 1);
    if (!c || !rep) { if (c) IODelete(c, Ctx, 1); if (rep) IODelete(rep, Navi48Dp2Report, 1); return say(5, "out of memory"); }
    memset((void *)c, 0, sizeof(*c)); bzero(rep, sizeof *rep);
    c->r = rep; c->start = us_now(); c->deadline = c->start + 2000000ull; c->faulted = false;
    dcn41_dmub_cmd cmd; dcn41_dmub_build_transmitter_control_raw(&cmd, (uint8_t)conn, 0, 0, 0, 0, (uint8_t)(conn + 1u), 0, 0x13, 0xf4, 0);
    (void)send(*c, cmd, 241);
    IODelete(c, Ctx, 1); IODelete(rep, Navi48Dp2Report, 1);
    if (R32(A(2, ro.kBeEn)) & 1u) U32(A(2, ro.kBeEn), 1u, 0u);
    U32(otgA, 1u, 0u);
    for (t = 0; t < 100u && (R32(otgA) & 0x00010001u); t++) IOSleep(1);
    if (R32(otgA) & 0x00010001u) return say(10, "OTG0 did not stop (0x%08x)", R32(otgA));
    static char cnote[420]; cnote[0] = 0;
    gPlanOnly = true;
    gClearIdleTtu = true;
    gPromote60 = &ov60;
    const uint32_t crc = coldLightRun(6u, cnote, sizeof cnote);
    gPromote60 = nullptr;
    gClearIdleTtu = false;
    gPlanOnly = false;
    if (crc) return say(20u + crc, "coldLightRun failed on connector %u (rc %u): %s", conn, crc, cnote);
    return say(0, "4K60 lit on connector %u (%ux%u @ %u kHz): %s", conn, (unsigned)ov60.htotal_m1 + 1u, (unsigned)ov60.vtotal_m1 + 1u, ov60.pixel_khz, cnote);
}

// Post-S3 cold light for generic 4K DP DSC (navi48-dp4k): uses the 4K60 promote overlay + plan (incl. DIG2)
// while keeping HUBP_TTU_DISABLE as power-gating left it (gClearIdleTtu = false) to avoid PMFW DAL timeouts on wake.
uint32_t coldLightDp4kWake(uint32_t conn, const dcn41_dp_promote60_overlay &ov60, char *note, size_t cap) {
    using namespace dp2e::cold;
    if (note && cap) note[0] = 0;
    if (conn >= n48port::kDpConnectors || !ov60.valid) {
        if (note && cap) snprintf(note, cap, "invalid connector %u or 4K60 overlay", conn);
        return 1u;
    }
    gPlanOnly = true;
    gClearIdleTtu = false;
    gPromote60 = &ov60;
    const uint32_t crc = coldLightRun(6u, note, cap);
    gPromote60 = nullptr;
    gPlanOnly = false;
    return crc;
}

// Clean Linux / dcn41_dp_stream_dsc_off60 + dcn41_dp_stop shutdown blanking before SMU unload / GPU reset:
// suspends HDR/VRR, blanks active DP streams at VBLANK first, disables DSC/PPS/HDR/VSC packets + DPCD 0x160=0
// while the sink is still in D0, resets DP_STEER_FIFO, puts active DP sinks into D3 (DPCD 0x600=2 on power off),
// disables active DP PHY transmitters via DMUB DIG1_TRANSMITTER_CONTROL disable (borrowing ring_owner() or the
// idle DAL ring at shutdown), disables FEC + DPCD 0x120=0, clears DIG_FE_EN_CNTL, and stops active OTGs.
bool shutdownBlankDisplays(const char *why, bool powerOff) {
    using namespace dp2e;
    using namespace dp2e::cold;
    const uint32_t armed = __atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE);
    const uint32_t noHw = __atomic_load_n(&amdgpu::gN48NoHwAccess, __ATOMIC_ACQUIRE);
    if (!gDcn.dev || !armed || noHw || gDcn.seg[2] == 0u) return false;
    const size_t needBytes = static_cast<size_t>(A(2, 0x2500u)) * 4u + 4u;
    if (!gDcn.dev->rmmio || needBytes > gDcn.dev->rmmioSize) return false;
    __atomic_store_n(&gDpWantS3Hold, 1u, __ATOMIC_RELEASE);
    vrrSuspendPipe(0u, why);
    vrrSuspendPipe(1u, why);
    __atomic_store_n(&gHdrHoldUntil, ::now_ns() + kHdrHoldNs, __ATOMIC_RELEASE);
    bool heldDpOp = false;
    for (unsigned w = 0u; w < 50u; w++) {
        if (dpOperationAcquire()) { heldDpOp = true; break; }
        IOSleep(10);
    }
    constexpr uint32_t kDpVid0 = 0x2122u, kDpSec0 = 0x2141u, kDpSec2_0 = 0x2169u, kDpGsp11_0 = 0x2177u;
    constexpr uint32_t kFeEn0 = 0x2095u, kBeEn0 = 0x20bdu, kEncStride = 0x124u;
    constexpr uint32_t kOtgCtl0 = 0x1b43u, kOtgStride = 0x80u;
    uint32_t dpOff = 0u, dscOff = 0u, dpD3 = 0u, dpPhy = 0u, fecOff = 0u, dpBeClr = 0u, otgOff = 0u;
    uint32_t dmFailRc = 0u, dmFailReason = 0u;
    unsigned dpWait = 0u, otgWait = 0u;
    auto auxWriteByte = [&](uint32_t conn, uint32_t addr, uint8_t val) -> bool {
        const uint32_t auxConn = (amdgpu::gPortSwap.on && conn == amdgpu::gPortSwap.port) ? amdgpu::gPortSwap.aux : conn;
        struct ShutAux { uint32_t delta; } auxCtx{ regs(auxConn).kAuxDelta };
        const dcn41_aux1_io io{
            &auxCtx,
            [](void *p, uint32_t off, uint32_t *v) -> bool { *v = R32(A(2, off + static_cast<ShutAux *>(p)->delta)); return *v != 0xffffffffu; },
            [](void *p, uint32_t off, uint32_t v) -> bool { W32(A(2, off + static_cast<ShutAux *>(p)->delta), v); return true; },
            [](void *) -> bool { return gDcn.dev && !amdgpu::gN48NoHwAccess; },
            [](void *, uint32_t us) { IODelay(us); }
        };
        dcn41_aux1_state st{};
        if (dcn41_aux1_transfer(&io, &st, true, true, addr, &val, 1u) == DCN41_AUX_OK) return true;
        if (st.engine_held) {
            const uint32_t arb = R32(A(2, 0x16d0u + auxCtx.delta));
            if (arb != 0xffffffffu) W32(A(2, 0x16d0u + auxCtx.delta), (arb & ~0x30000u) | 0x20000u);
        }
        return false;
    };
    // 1. VBLANK-clean DP stream blank across encoders 0..3 first (so no active frame is scanned out without DSC/HDR).
    for (uint32_t n = 0; n < 4u; n++) {
        const uint32_t r = A(2, kDpVid0 + kEncStride * n), v = R32(r);
        if (v != 0xffffffffu && (v & 1u)) {
            const uint32_t defer = (v & ~0x300u) | 0x200u;
            W32(r, defer);
            W32(r, defer & ~1u);
            dpOff |= 1u << n;
        }
    }
    for (; dpOff && dpWait < 100u; dpWait++) {
        bool active = false;
        for (uint32_t n = 0; n < 4u; n++)
            if ((dpOff & (1u << n)) && (R32(A(2, kDpVid0 + kEncStride * n)) & 0x10001u)) active = true;
        if (!active) break;
        IODelay(1000);
    }
    // 2. With DP_VID_STREAM_CNTL blanked, bypass MPCC vivid matrix and disable DSC/PPS/HDR/VSC packets while sink is in D0.
    vividBypass(why);
    gHdrSdrUntil = 0ull;
    for (uint32_t conn = 0; conn < n48port::kDpConnectors; conn++) {
        const Regs ro = regs(conn);
        const uint32_t be = R32(A(2, ro.kBeEn));
        if ((be == 0xffffffffu || !(be & 1u)) && !(dpOff & (1u << conn))) continue;
        U32(A(2, kDpGsp11_0 + kEncStride * conn), 0x10u, 0u);          // DP_SEC_GSP11_ENABLE = 0
        U32(A(2, kDpSec2_0 + kEncStride * conn), 0x10000000u, 0u);     // DP_SEC_GSP11_PPS = 0
        W32(A(2, kDpSec0 + kEncStride * conn), 0u);                    // DP_SEC_STREAM_ENABLE = 0 (HDR/VSC/PPS off)
        const uint32_t pix = R32(A(2, ro.kPixelFormat));
        if (pix != 0xffffffffu && (pix & 0x10001u)) {
            U32(A(2, ro.kPixelFormat), 0x10001u, 0u);                  // PIXEL_ENCODING_TYPE=0, COMPRESSED_PIXEL_FORMAT=0
            if (auxWriteByte(conn, 0x160u, 0u)) dscOff |= 1u << conn;  // sink DSC_ENABLE = 0 while sink is in D0
        }
    }
    for (uint32_t n = 0; n < 4u; n++) {
        if (!(dpOff & (1u << n))) continue;
        U32(A(2, kDpVid0 + 1u + kEncStride * n), 2u, 2u);   // DP_STEER_FIFO reset (strictly after STATUS==0; keep DIG_FE_EN until after PHY off)
    }
    if (dpOff) for (unsigned ms = 0; ms < 60u; ms++) IODelay(1000);   // dce110_blank_stream idle-pattern settle
    // 3. Acquire DMUB ring (own, borrow from idle 4K transport, or force-idle at permanent shutdown).
    dcn41_dmub_ring *lender = nullptr;
    bool ownFlag = false, forceRing = false;
    if (!__atomic_exchange_n(&gDmBusy, 1u, __ATOMIC_ACQ_REL)) ownFlag = true;
    else lender = ring_owner();
    const uint32_t hwRp = rd(abs2(DCN41_DMCUB_INBOX1_RPTR)), hwWp = rd(abs2(DCN41_DMCUB_INBOX1_WPTR));
    if (!ownFlag && !lender && heldDpOp && dmubMode() != n48dmubmode::Replaced && hwRp == hwWp) forceRing = true;
    const char *ringMode = ownFlag ? "own" : lender ? "borrowed" : forceRing ? "force-idle" : "busy";
    Ctx *c = nullptr;
    Navi48Dp2Report *rep = nullptr;
    if (ownFlag || lender || forceRing) {
        c = IONew(Ctx, 1);
        rep = IONew(Navi48Dp2Report, 1);
        if (c && rep) {
            memset((void *)c, 0, sizeof(*c));
            bzero(rep, sizeof *rep);
            c->r = rep;
        }
    }
    // 4. Exact dcn41_dp_stop order per active DP connector: D3 -> DMUB PHY disable -> BE poll -> link cleanup -> FEC disable -> FE off.
    for (uint32_t conn = 0; conn < n48port::kDpConnectors; conn++) {
        const Regs ro = regs(conn);
        const uint32_t be = R32(A(2, ro.kBeEn));
        if (be == 0xffffffffu || !(be & 1u)) continue;
        const uint32_t oldfec = R32(A(2, ro.kDphyCntl));
        if (powerOff && auxWriteByte(conn, 0x600u, 2u)) dpD3 |= 1u << conn;
        if (c && rep) {
            c->start = us_now();
            c->deadline = c->start + 500000ull;
            c->faulted = false;
            rep->rc = 0u; rep->reason = 0u; rep->reg = 0u; rep->value = 0u; rep->expect = 0u;
            dcn41_dmub_cmd cmd;
            dcn41_dmub_build_transmitter_control_raw(&cmd, (uint8_t)conn, 0, 0, 0, 0, (uint8_t)(conn + 1u), 0, 0x13, 0xf4, 0);
            if (ring_reserve(*c, 1u, 241u) && send(*c, cmd, 241u)) dpPhy |= 1u << conn;
            else if (!dmFailRc) { dmFailRc = rep->rc; dmFailReason = rep->reason; }
        }
        for (unsigned ms = 0; ms < 25u && (R32(A(2, ro.kBeEn)) & 1u); ms++) IODelay(1000);
        if (R32(A(2, ro.kBeEn)) & 1u) { U32(A(2, ro.kBeEn), 1u, 0u); dpBeClr |= 1u << conn; }
        W32(A(2, ro.kPatternSel), 0u);
        U32(A(2, ro.kLinkCntl), 0x10u, 0u);
        W32(A(2, ro.kDphyInternal), 0u);
        if (oldfec != 0xffffffffu && (oldfec & 0x70u)) {
            if (oldfec & 0x50u) {
                U32(A(2, ro.kDphyCntl), 0x10u, 0u);
                for (unsigned ms = 0; ms < 10u && (R32(A(2, ro.kDphyCntl)) & 0x50u); ms++) IODelay(1000);
            }
            (void)auxWriteByte(conn, 0x120u, 0u);
            U32(A(2, ro.kDphyCntl), 0x20u, 0u);
            fecOff |= 1u << conn;
        }
        U32(A(2, ro.kFeEn), 1u, 0u);
    }
    if (c && lender && c->ringReady) {
        const uint32_t rp = rd(abs2(DCN41_DMCUB_INBOX1_RPTR)), wp = rd(abs2(DCN41_DMCUB_INBOX1_WPTR));
        if (rp == c->ring.wptr && wp == c->ring.wptr && c->ring.wptr < c->ring.capacity &&
            lender->capacity == c->ring.capacity && lender->ring_addr == c->ring.ring_addr) {
            lender->wptr = c->ring.wptr;
            lender->rptr = c->ring.wptr;
        }
    }
    if (c) IODelete(c, Ctx, 1);
    if (rep) IODelete(rep, Navi48Dp2Report, 1);
    if (ownFlag) __atomic_store_n(&gDmBusy, 0u, __ATOMIC_RELEASE);
    if (heldDpOp) __atomic_store_n(&gDpLtBusy, 0u, __ATOMIC_RELEASE);
    for (uint32_t n = 0; n < 4u; n++)
        if (dpOff & (1u << n)) U32(A(2, kFeEn0 + kEncStride * n), 1u, 0u);
    const bool hdmiOn = (R32(A(2, kBeEn0 + kEncStride * 3u)) & 1u) != 0u;
    if (!hdmiOn && (dpOff || dpPhy || dpBeClr)) {
        for (uint32_t n = 0; n < 4u; n++) {
            const uint32_t otgA = A(2, kOtgCtl0 + kOtgStride * n), v = R32(otgA);
            if (v != 0xffffffffu && (v & 0x00010001u)) {
                U32(otgA, 1u, 0u);
                otgOff |= 1u << n;
            }
        }
        for (; otgOff && otgWait < 100u; otgWait++) {
            bool active = false;
            for (uint32_t n = 0; n < 4u; n++)
                if ((otgOff & (1u << n)) && (R32(A(2, kOtgCtl0 + kOtgStride * n)) & 0x00010001u)) active = true;
            if (!active) break;
            IODelay(1000);
        }
    }
    if (dpPhy || dpBeClr || dpD3 || otgOff) for (unsigned ms = 0; ms < 80u; ms++) IODelay(1000);
    unsigned dpgWait = 0u;
    if (!dpOff || hdmiOn) {
        constexpr uint32_t kDpg0 = 0x1854u, kDpgStride = 0x5au;
        for (uint32_t n = 0; n < 4u; n++) {
            const uint32_t b = A(2, kDpg0 + kDpgStride * n), ctl = R32(b);
            if (ctl == 0xffffffffu) continue;
            W32(b + 5u, 0u); W32(b + 4u, 0u); W32(b + 3u, 0u);
            W32(b, (ctl & ~0x71u) | 0x41u);
        }
        for (; dpgWait < 50u; dpgWait++) {
            bool pending = false;
            for (uint32_t n = 0; n < 4u; n++) if (R32(A(2, kDpg0 + kDpgStride * n + 7u)) & 1u) pending = true;
            if (!pending) break;
            IODelay(1000);
        }
    }
    N48LOG("shutdown-blank (%s): DP streams %#x (%u ms), DSC off %#x, sink D3 %#x, PHY off %#x (ring %s, fail rc %u/%u, BE fallback %#x), FEC off %#x, OTG off %#x (%u ms), dpOp %u; HDMI %u (DPG %u ms)",
           why, dpOff, dpWait, dscOff, dpD3, dpPhy, ringMode, dmFailRc, dmFailReason, dpBeClr, fecOff, otgOff, otgWait, (unsigned)heldDpOp, (unsigned)hdmiOn, dpgWait);
    return true;
}
