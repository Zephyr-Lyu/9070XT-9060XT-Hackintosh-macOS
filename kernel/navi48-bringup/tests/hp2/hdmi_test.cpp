// roadmap-4k160 hp2 (stage P3 / H1): the second-display slot's HDMI row (dcn/navi48_dp2_hdmi_pure.h + the kext glue).
// Proven here: the watcher's HDMI line (debounce, busy / failure, never while a DisplayPort link is live), the raster limit, that the register lists ARE the proven
// `disp2 connect` / `disp2 off` lists of instance 2 with OTG1 in place of OTG2 (the DIG3 / SYMCLKD / FIFO steps byte for byte, Linux's order), the VBIOS command
// fields against the 0.0.633 templates, and the glue by a source scan.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include "../source_text.h"
#include "navi48_dp2_hdmi_pure.h"
#include "navi48_dmubcmd.h"
static int checks = 0, bad = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; if (bad < 40) std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
static std::string slurp(const std::string &p) { std::ifstream f(p); std::stringstream s; s << f.rdbuf(); return s.str(); }
static size_t count(const std::string &t, const char *n) { size_t c = 0, i = 0; while ((i = t.find(n, i)) != std::string::npos) { ++c; i += std::strlen(n); } return c; }
// The driver's src folder: argv[1] when given; else looked for from the folder the test is run in (the kext's folder, as run_tests.sh runs it, or the test's own).
static std::string src_dir(int argc, char **argv) {
    if (argc > 1) return argv[1];
    for (const char *d : { "src", "../../src" }) if (std::ifstream(std::string(d) + "/Navi48Dp2ABI.h").good()) return d;
    return "src";
}
using namespace n48dp2h;
static uint32_t n48dp2r_link_max(uint32_t k) { return (uint32_t)((uint64_t)k * 4u * 8u / 24u); }      // n48dp2r::link_max_khz(k, 4), restated
int main(int argc, char **argv) {
    const std::string src = src_dir(argc, argv);
    // ---- 1. the HDMI line
    {   State s{};
        for (unsigned i = 0; i < 50; ++i) CHECK(tick(s, true, true, false, false) == Act::None);
        CHECK(tick(s, true, true, false, true) == Act::None); CHECK(tick(s, true, true, false, true) == Act::None);
        CHECK(tick(s, true, true, false, true) == Act::Up);                                   // 1.5 s of sink
        up_result(s, false, true); CHECK(tick(s, true, true, false, true) == Act::Up);         // busy: asked again at once
        up_result(s, true, false);
        for (unsigned i = 0; i < 50; ++i) CHECK(tick(s, true, true, true, true) == Act::None); // live, sink stays
        CHECK(tick(s, true, true, true, false) == Act::None); CHECK(tick(s, true, true, true, true) == Act::None);   // one low sample: nothing
        CHECK(tick(s, true, true, true, false) == Act::None); CHECK(tick(s, true, true, true, false) == Act::Down);
    }
    {   State s{};      // never while the slot carries a DisplayPort link, never with the switch off
        for (unsigned i = 0; i < 20; ++i) { CHECK(tick(s, true, false, false, true) == Act::None); }
        for (unsigned i = 0; i < 20; ++i) { CHECK(tick(s, false, true, false, true) == Act::None); }
    }
    {   State s{};      // a failed up backs off kBackoffTicks, then needs the sink kHighTicks again
        for (unsigned i = 0; i < 3; ++i) (void)tick(s, true, true, false, true);
        up_result(s, false, false);
        for (unsigned i = 0; i < kBackoffTicks; ++i) CHECK(tick(s, true, true, false, true) == Act::None);
        CHECK(tick(s, true, true, false, true) == Act::Up);
    }
    {   Kick k{};      // hp4 (968): the redraw request
        CHECK(!kick_tick(k, false, true));                                     // not armed: never
        kick_arm(k); for (unsigned i = 0; i + 1 < kKickTicks; ++i) CHECK(!kick_tick(k, false, true));
        CHECK(kick_tick(k, false, true)); CHECK(!kick_tick(k, false, true));  // once, after kKickTicks
        kick_arm(k); CHECK(!kick_tick(k, true, true)); for (unsigned i = 0; i < 20; ++i) CHECK(!kick_tick(k, false, true));   // a frame arrived: never
        kick_arm(k); CHECK(!kick_tick(k, false, false)); for (unsigned i = 0; i < 20; ++i) CHECK(!kick_tick(k, false, true));  // offline: never
    }
    {   Yield y{};      // hp5: the request for a VCN bracket's display lock
        CHECK(!yield_tick(y, false));
        CHECK(yield_tick(y, true));                                                       // a refusal: ask at once
        for (unsigned i = 1; i < kHoldTicks; ++i) CHECK(yield_tick(y, false));            // held 3 s after the last refusal
        CHECK(!yield_tick(y, false));                                                     // then released
        Yield z{}; unsigned on = 0; for (unsigned i = 0; i < 100; ++i) on += yield_tick(z, true) ? 1u : 0u;   // a bracket that never yields
        CHECK(on <= 60u && on >= 30u);                                                    // at most 10 s on, 10 s off
        Yield p{}; for (unsigned i = 0; i < kYieldTicks - 1; ++i) (void)yield_tick(p, true); CHECK(!yield_tick(p, true)); for (unsigned i = 0; i < kYieldTicks; ++i) CHECK(!yield_tick(p, true)); CHECK(yield_tick(p, true));
    }
    CHECK(hpd_high(0x01000000u)); CHECK(!hpd_high(0x00010101u)); CHECK(!hpd_high(0xffffffffu)); CHECK(hpd_high(0x01010100u));
    CHECK(raster_ok(1u, 148500u)); CHECK(raster_ok(1u, 165000u)); CHECK(!raster_ok(1u, 165001u)); CHECK(!raster_ok(4u, 148500u)); CHECK(!raster_ok(1u, 0u));
    CHECK(n48dp2r_link_max(kAdoptLinkKhz) == kMaxDviKhz);      // 966: the HDMI row's limit as a link rate
    CHECK(hdmi_free(0u, 0u)); CHECK(!hdmi_free(1u, 0u)); CHECK(!hdmi_free(0u, 1u)); CHECK(!hdmi_free(0xffffffffu, 0u));
    // ---- 2. the register lists against the proven lists of instance 2
    {   n48d2_step ref[N48D2_MAX_STEPS + 2]; const uint32_t rn = n48d2_build_connect2(ref);
        Step s[kConnectSteps]; connect_steps(s);
        uint32_t k = 0;
        for (uint32_t i = 0; i < rn; ++i) {
            const n48d2_step &r = ref[i];
            if (r.kind != N48D2_K_UPD) { CHECK(r.kind == N48D2_K_WAITIF); continue; }      // the two FIFO reset waits: done by the engine after steps kResetSetStep / kResetClearStep
            CHECK(k < kConnectSteps); if (k >= kConnectSteps) break;
            uint32_t abs = r.abs, val = r.val;
            if (abs == N48D2_OTG2_CONTROL) abs = N48D2_OTG1_CONTROL;                                      // the only pipe register of the list
            if (abs == N48D2_DIG3_FE_CNTL && r.mask == N48D2_DIG_SOURCE_SELECT_MASK) { CHECK(val == N48D2_OTG2_INST); val = N48D2_OTG1_INST; }
            if (abs == N48D2_DIG3_FE_CNTL && r.mask == N48D2_DIG_STEREOSYNC_SEL_MASK) { CHECK(val == (N48D2_OTG2_INST << 4)); val = N48D2_OTG1_INST << 4; }
            CHECK(s[k].abs == abs); CHECK(s[k].mask == r.mask); CHECK(s[k].val == val);
            if (r.kind == N48D2_K_UPD && i + 1 < rn && ref[i + 1].kind == N48D2_K_WAITIF) CHECK(k == kResetSetStep || k == kResetClearStep);
            ++k;
        }
        CHECK(k == kConnectSteps);
    }
    {   n48d2_step ref[N48D2_MAX_STEPS + 2]; const uint32_t rn = n48d2_build_off2(ref);
        Step s[kOffSteps]; off_steps(s);
        uint32_t k = 0;
        for (uint32_t i = 0; i < rn && k < kOffSteps; ++i) {      // the DIG3 / SYMCLKD part, in its order (DPG2 / ODM2 / OTG2 steps are pipe 2's and not ours)
            const n48d2_step &r = ref[i];
            const bool dig = (r.abs >= N48D2_DIG3_FE_CNTL && r.abs <= N48D2_DIG3_BE_EN_CNTL) || r.abs == N48D2_SYMCLKD_CLOCK_ENABLE || r.abs == N48D2_DIG3_STREAM_MAPPER;
            if (!dig) continue;
            CHECK(r.kind == N48D2_K_UPD); CHECK(s[k].abs == r.abs); CHECK(s[k].mask == r.mask); CHECK(s[k].val == r.val);
            ++k;
        }
        CHECK(k == kOffSteps);
    }
    // ---- 3. the VBIOS command fields against the 0.0.633 templates (pclk-otg2-on 8, phyd-enable-dvi 10, digd-setup-dvi 12): the same fields, crtc 1 instead of 2
    {   const n48dm_tpl *pc = n48dm_tpl_get(N48DM_TPL_PCLK_OTG2_ON), *tx = n48dm_tpl_get(N48DM_TPL_PHYD_ENABLE_DVI), *dg = n48dm_tpl_get(N48DM_TPL_DIGD_SETUP_DVI);
        CHECK(pc && tx && dg);
        CHECK((pc->dw[2] & 0xffu) == kPll); CHECK(((pc->dw[2] >> 8) & 0xffu) == kEncObj); CHECK(((pc->dw[2] >> 16) & 0xffu) == kDviMode); CHECK(pc->dw[3] == 2u && kCrtc == 1u);
        CHECK((tx->dw[1] & 0xffu) == kPhy); CHECK(((tx->dw[1] >> 8) & 0xffu) == kActEnable); CHECK(((tx->dw[1] >> 16) & 0xffu) == kDviMode); CHECK(((tx->dw[1] >> 24) & 0xffu) == kLanes);
        CHECK((tx->dw[3] & 0xffu) == kHpdSel); CHECK(((tx->dw[3] >> 16) & 0xffu) == kConnObj);
        CHECK((dg->dw[1] & 0xffu) == kDig); CHECK(((dg->dw[1] >> 8) & 0xffu) == kActStreamSetup); CHECK(((dg->dw[1] >> 16) & 0xffu) == kDviMode); CHECK(((dg->dw[1] >> 24) & 0xffu) == kLanes);
        CHECK(tx->dw[2] == 148500u / 10u && dg->dw[2] == 148500u / 10u);
    }
    // ---- 4. the glue
    const std::string dp2 = slurp(src + "/dcn/navi48_dp2.inc"), hdmi = slurp(src + "/dcn/navi48_dp2_hdmi.inc"), hp = slurp(src + "/dcn/navi48_dp2_hotplug.inc"),
                      live = slurp(src + "/dcn/navi48_dp2_live.inc"), rate = slurp(src + "/dcn/navi48_dp2_rate.inc"), br = n48test::source_with_parts(src + "/Navi48Bringup.cpp"),
                      abi = slurp(src + "/Navi48Dp2ABI.h"), dcn = n48test::source_with_parts(src + "/dcn/navi48_dcn.cpp"), edid = slurp(src + "/dcn/navi48_hdmiedid.inc");
    CHECK(!dp2.empty() && !hdmi.empty() && !hp.empty() && !live.empty() && !rate.empty() && !br.empty() && !abi.empty() && !dcn.empty() && !edid.empty());
    CHECK(count(abi, "N48DP2_OP_HDMIUP = 31,") == 1u && count(abi, "N48DP2_OP_HDMIDOWN = 49,") == 1u && count(abi, "N48DP2_OP_LAST = 66 };") == 1u);
    CHECK(count(dp2, "else if (op == N48DP2_OP_HDMIUP) ok = run_hdmi_up(*c);") == 1u);
    CHECK(count(dp2, "if (gHdmiLive) return stop(c, N48DP2_STATE, 60, 0, 2u);") == 1u);      // relink refuses under HDMI
    CHECK(count(dp2, "if (gHdmiLive) return stop(c, N48DP2_STATE, 70, 0, 2u);") == 1u);      // unlink too
    CHECK(count(rate, "if (gHdmiLive) { dp2HdmiRateSet(mode, waitMs, out); return; }") == 1u);                                       // hp3: the DTO engine never under HDMI: the HDMI row's own modeset
    // The row's switch is NVRAM navi48-dp2hdmi=1, and it stays off in a boot whose HDMI display is the third display (both use PHY D / DIG3 / PLL3).
    // One place sets it, after the third display is decided.
    {   const size_t d3 = br.find("bool hdmi3 = hdmiParked && dp2 &&"), set = br.find("if (dp2) n48dcn::dp2SetHdmiAllowed(nb_nvram_u32(\"navi48-dp2hdmi\") == 1u && !hdmi3);");
        CHECK(d3 != std::string::npos && set != std::string::npos && d3 < set);
        CHECK(count(br, "bool hdmi3 = ") == 1u && count(br, "hdmi3 = ") == 2u);
        CHECK(count(br, "bool hdmi3 = hdmiParked && dp2 && amdgpu::card_profile_for_device(0x7550) == &amdgpu::card()") == 1u);
        const size_t gate = br.find("amdgpu::card().kind == amdgpu::CardKind::Navi44 && !hdmi3");
        const size_t route = br.find("if (plug && edid) { hdmi3 = true; ::n48d2_monb_on_c = 1u;");
        CHECK(d3 < gate && gate < route && route < set);
        size_t calls = 0;
        for (const char *part : { "/Navi48Bringup.cpp", "/Navi48BringupScanout.cpp", "/Navi48BringupVram.cpp", "/Navi48BringupSdma.cpp" }) calls += count(n48test::source_with_parts(src + part), "dp2SetHdmiAllowed(");
        CHECK(calls == 1u);
    }
    CHECK(count(hdmi, "if (!gHdmiAllowed) return stop(c, N48DP2_OFF, 130);") == 1u);
    // every refusal of run_hdmi_up comes before its first write: the first send is the pixel clock, after the EDID read
    {   const size_t a = hdmi.find("bool run_hdmi_up(Ctx &c) {"), e1 = hdmi.find("n48dcn::hdmiEdidReadNow(gHdmiEdid, &len, hr().ddcLine)", a), w1 = hdmi.find("if (!hdmi_cmd_pclk(c, c.pixKhz)) return false;", a);
        CHECK(a != std::string::npos && e1 != std::string::npos && w1 != std::string::npos && a < e1 && e1 < w1);
        // 0.1.114: the firmware's leftover on the HDMI encoder is taken down (off values only) after every other refusal, right before that first send
        const size_t rl = hdmi.find("if (leftover) {", a), rs = hdmi.find("n48dp2h::raster_ok(gRateMode, c.pixKhz)", a);
        CHECK(rl != std::string::npos && rs != std::string::npos && e1 < rs && rs < rl && rl < w1);
        const std::string pre = (a != std::string::npos && rl != std::string::npos && a < rl) ? hdmi.substr(a, rl - a) : hdmi;      // a marker missing (reported above): the whole file is judged, never a throw
        for (const char *w : { "upd(", "wr(", "send(", "hdmi_cmd_", "hdmi_steps(" }) CHECK(count(pre, w) == 0u);
        // the pixel clock comes BEFORE the DTO is taken off (Linux: program_pix_clk, then set_dp_dto)
        const size_t pk = hdmi.find("hdmi_cmd_pclk(c, c.pixKhz)", a), dto = hdmi.find("upd(c, abs1(kRateCntl), kRateDtoEnable | kRateSrcSel, 0u)", a);
        CHECK(a != std::string::npos && pk != std::string::npos && dto != std::string::npos && pk < dto);
        // down: the DTO comes back BEFORE the PLL is released
        const size_t d = hdmi.find("bool run_hdmi_down(Ctx &c) {"), back = hdmi.find("stage_clock(c)", d), rel = hdmi.find("hdmi_cmd_pclk(c, 0u)", d);
        CHECK(d != std::string::npos && back != std::string::npos && rel != std::string::npos && back < rel);
    }
    CHECK(count(hp, "n48dp2h::tick(gHdmiHp, true, !gLinkLive, gHdmiLive != 0u, hdmi_sense())") == 1u);
    CHECK(count(hp, "if ((gLinkLive || gHdmiLive) && gLiveWant != 0u) {") == 1u);
    CHECK(count(hp, "if (gHdmiLive) { gLive.absent = 0u; gLive.slept = 0u; }") == 1u);
    CHECK(count(hp, "else if (n48dp2l::tick(gLive, gLinkLive != 0u, ::n48fb_dp2_power_on(), live_offline_on()))") == 1u);
    CHECK(count(live, "if (gBaseOnly && !(hdmi && gDedicatedD)) n48dp2r::fixed_table(w->next, base);") == 1u);      // hp3: HDMI takes its EDID's modes
    CHECK(count(live, "n48dp2hr::link_khz_for(") == 1u && count(live, "pick_plane_base(e, el, pw, ph, lk,") == 1u);
    CHECK(count(live, "n48dp2l::pipe_action(base, hrun) != n48dp2l::Pipe::Keep") == 1u);
    CHECK(count(edid, "uint32_t hdmiEdidReadNow(uint8_t out[256], uint32_t *len, uint32_t line = 3u) {") == 1u);
    CHECK(count(edid, "n48hdmilease::Admission admission(gHdmiLease, true, true);") == 2u);      // EDID read + hp3 SCDC write      // 965: the presentation admission (964 card trial: rc 12)
    {   const size_t ih = dcn.find("#include \"navi48_dp2_hdmi.inc\""), id = dcn.find("#include \"navi48_dp2.inc\"");
        CHECK(ih != std::string::npos && id != std::string::npos && ih > id);
    }
    CHECK(count(hp, "if (n48dp2h::kick_tick(gKick, gSX[1].acquired,") == 1u && count(live, "if (gLive.online) n48dp2h::kick_arm(gKick); else gKick.ticks = 0u;") == 1u);
    CHECK(count(hp, "const bool want = n48dp2h::yield_tick(gYield, busyVcn);") == 1u && count(dp2, "if (vcnHoldsDisplay()) dp2e::gOpBusyVcn = 1u;") == 1u && count(live, "if (vcnHoldsDisplay()) gOpBusyVcn = 1u;") == 1u);
    std::printf("hp2 hdmi row: %d checks, %d failed\n", checks, bad);
    return bad ? 1 : 0;
}
