// 0.1.110 (HDMI rates on the RX 9060 XT, steps 1 / 2): the HDMI row's back end as a route (dcn/navi48_dp2_hdmi_pure.h Route). Host test.
// Proven: with kRouteD every register step is what the constants gave before (restated here from the DIG3 / SYMCLKD macros); with kRouteC the
// lists are the proven `disp2 connect` / `disp2 off` lists of instance 1 (DIG2 / SYMCLKC), the VBIOS command fields are firmware templates
// 3 / 5 / 7 (what lights the RX 9060 XT's HDMI monitor today), the rate plan writes DIG2 and never DIG3, and SCDC goes to the route's line.
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "navi48_dp2_hdmi_rate_pure.h"
#include "navi48_dmubcmd.h"
#include "navi48_dispread.h"
#include "navi48_scdc_trial.h"
static int checks = 0, bad = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; if (bad < 40) std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
using namespace n48dp2h;
static ModeSet::Plan scratch; static n48dp2r::Plan pd, pc, pdef;
int main() {
    // ---- 1. UNIPHY_D: the lists as they were
    {   const Step was[kConnectSteps] = {
            { N48D2_SYMCLKD_CLOCK_ENABLE, N48D2_SYMCLK_FE_MASK, N48D2_SYMCLKD_FE_VALUE, "" }, { N48D2_DIG3_FE_CNTL, N48D2_DIG_SOURCE_SELECT_MASK, N48D2_OTG1_INST, "" },
            { N48D2_OTG1_CONTROL, N48D2_OTG_OUT_MUX_MASK, 0u, "" }, { N48D2_DIG3_FE_CNTL, N48D2_DIG_STEREOSYNC_SEL_MASK, N48D2_OTG1_INST << 4, "" },
            { N48D2_DIG3_FE_CNTL, N48D2_DIG_STEREOSYNC_GATE_MASK, N48D2_DIG_STEREOSYNC_GATE_MASK, "" }, { N48D2_DIG3_CLOCK_PATTERN, N48D2_DIG_CLOCK_PATTERN_MASK, 0x1Fu, "" },
            { N48D2_DIG3_HDMI_CONTROL, N48D2_TMDS_PIXEL_ENCODING_MASK, 0u, "" }, { N48D2_DIG3_HDMI_CONTROL, N48D2_TMDS_COLOR_FORMAT_MASK, 0u, "" },
            { N48D2_DIG3_BE_CNTL, N48D2_BE_FE3_BIT, N48D2_BE_FE3_BIT, "" }, { N48D2_DIG3_FE_CLK_CNTL, N48D2_DIG_FE_MODE_MASK, N48D2_DVI_MODE, "" },
            { N48D2_DIG3_FE_CLK_CNTL, N48D2_DIG_FE_CLK_EN_MASK, N48D2_DIG_FE_CLK_EN_MASK, "" }, { N48D2_DIG3_FE_EN_CNTL, N48D2_DIG_FE_ENABLE_MASK, 1u, "" },
            { N48D2_DIG3_STREAM_MAPPER, N48D2_MAPPER_LINK_MASK, N48D2_LINK_UNIPHY_D, "" }, { N48D2_DIG3_FIFO_CTRL0, N48D2_FIFO_PIX_PER_CYCLE_MASK, 0u, "" },
            { N48D2_DIG3_FIFO_CTRL0, N48D2_FIFO_READ_START_MASK, 7u << 2, "" }, { N48D2_DIG3_FE_CLK_CNTL, N48D2_DIG_FE_CLK_EN_MASK, N48D2_DIG_FE_CLK_EN_MASK, "" },
            { N48D2_DIG3_FE_EN_CNTL, N48D2_DIG_FE_ENABLE_MASK, 1u, "" }, { N48D2_DIG3_FIFO_CTRL0, N48D2_FIFO_RESET_MASK, N48D2_FIFO_RESET_MASK, "" },
            { N48D2_DIG3_FIFO_CTRL0, N48D2_FIFO_RESET_MASK, 0u, "" }, { N48D2_DIG3_FIFO_CTRL0, N48D2_FIFO_ENABLE_MASK, 1u, "" } };
        Step a[kConnectSteps], b[kConnectSteps]; connect_steps(a); connect_steps(b, kRouteD);
        for (uint32_t i = 0; i < kConnectSteps; ++i) { CHECK(a[i].abs == was[i].abs && a[i].mask == was[i].mask && a[i].val == was[i].val); CHECK(b[i].abs == a[i].abs && b[i].mask == a[i].mask && b[i].val == a[i].val); }
        const Step off[kOffSteps] = {
            { N48D2_DIG3_FIFO_CTRL0, N48D2_FIFO_ENABLE_MASK, 0u, "" }, { N48D2_DIG3_FE_EN_CNTL, N48D2_DIG_FE_ENABLE_MASK, 0u, "" }, { N48D2_DIG3_FE_CLK_CNTL, N48D2_DIG_FE_CLK_EN_MASK, 0u, "" },
            { N48D2_DIG3_FIFO_CTRL0, N48D2_FIFO_PIX_PER_CYCLE_MASK, 0u, "" }, { N48D2_DIG3_FE_EN_CNTL, N48D2_DIG_FE_ENABLE_MASK, 0u, "" }, { N48D2_DIG3_FE_CLK_CNTL, N48D2_DIG_FE_CLK_EN_MASK, 0u, "" },
            { N48D2_DIG3_BE_CNTL, N48D2_BE_FE3_BIT, 0u, "" }, { N48D2_SYMCLKD_CLOCK_ENABLE, N48D2_SYMCLK_FE_MASK, 0u, "" }, { N48D2_DIG3_STREAM_MAPPER, N48D2_MAPPER_LINK_MASK, 0u, "" } };
        Step o[kOffSteps]; off_steps(o);
        for (uint32_t i = 0; i < kOffSteps; ++i) CHECK(o[i].abs == off[i].abs && o[i].mask == off[i].mask && o[i].val == off[i].val);
        CHECK(kRouteD.beEnCntl == N48D2_DIG3_BE_EN_CNTL && kRouteD.feEnCntl == N48D2_DIG3_FE_EN_CNTL && kRouteD.fifoCtrl0 == N48D2_DIG3_FIFO_CTRL0 && kRouteD.feClkCntl == N48D2_DIG3_FE_CLK_CNTL);
        CHECK(kRouteD.phy == 3u && kRouteD.hpdSel == 4u && kRouteD.hpdByte == 3u && kRouteD.dig == 3u && kRouteD.pll == 0x17u && kRouteD.connObj == 0x0Cu && kRouteD.encObj == 0x20u && kRouteD.crtc == 1u && kRouteD.ddcLine == 3u);
        CHECK(hpd_high(0x01000000u) && hpd_high(0x01000000u, kRouteD) && !hpd_high(0x00010000u, kRouteD));
    }
    // ---- 2. UNIPHY_C: the proven instance-1 lists (n48d2_build_connect / the DIG2 + SYMCLKC part of n48d2_build_off), in their order
    {   n48d2_step ref[N48D2_MAX_STEPS + 2]; uint32_t rn = n48d2_build_connect(ref);
        Step s[kConnectSteps]; connect_steps(s, kRouteC);
        uint32_t k = 0;
        for (uint32_t i = 0; i < rn && i <= N48D2_MAX_STEPS; ++i) {
            if (ref[i].kind != N48D2_K_UPD) continue;      // the two FIFO reset waits are the engine's
            CHECK(k < kConnectSteps); if (k >= kConnectSteps) break;
            CHECK(s[k].abs == ref[i].abs && s[k].mask == ref[i].mask && s[k].val == ref[i].val);
            ++k;
        }
        CHECK(k == kConnectSteps);
        rn = n48d2_build_off(ref);
        Step o[kOffSteps]; off_steps(o, kRouteC);
        k = 0;
        for (uint32_t i = 0; i < rn && i <= N48D2_MAX_STEPS; ++i) {
            const n48d2_step &r = ref[i];
            const bool dig = (r.abs >= N48D2_DIG2_FE_CNTL && r.abs <= N48D2_DIG2_BE_EN_CNTL) || r.abs == N48D2_SYMCLKC_CLOCK_ENABLE || r.abs == N48D2_DIG2_STREAM_MAPPER;
            if (!dig || r.kind != N48D2_K_UPD) continue;      // DPG1 / ODM1 / OTG1 off are the pipe's: the HDMI row keeps the pipe
            CHECK(k < kOffSteps); if (k >= kOffSteps) break;
            CHECK(o[k].abs == r.abs && o[k].mask == r.mask && o[k].val == r.val);
            ++k;
        }
        CHECK(k == kOffSteps);
        for (uint32_t i = 0; i < kConnectSteps; ++i) CHECK(!(s[i].abs >= N48D2_DIG3_FE_CNTL && s[i].abs <= N48D2_DIG3_BE_EN_CNTL) && s[i].abs != N48D2_SYMCLKD_CLOCK_ENABLE && s[i].abs != N48D2_DIG3_STREAM_MAPPER);
        CHECK(kRouteC.beEnCntl == N48D2_DIG2_BE_EN_CNTL && hpd_high(0x00010000u, kRouteC) && !hpd_high(0x01000000u, kRouteC) && !hpd_high(0xffffffffu, kRouteC));
    }
    // ---- 3. UNIPHY_C's command fields = the firmware templates that light the RX 9060 XT's HDMI monitor (pclk-otg1-on 3, phyc-enable-dvi 5, digc-setup-dvi 7)
    {   const n48dm_tpl *pc3 = n48dm_tpl_get(N48DM_TPL_PCLK_OTG1_ON), *tx = n48dm_tpl_get(N48DM_TPL_PHYC_ENABLE_DVI), *dg = n48dm_tpl_get(N48DM_TPL_DIGC_SETUP_DVI);
        CHECK(pc3 && tx && dg);
        if (pc3 && tx && dg) {
            CHECK((pc3->dw[2] & 0xffu) == kRouteC.pll); CHECK(((pc3->dw[2] >> 8) & 0xffu) == kRouteC.encObj); CHECK(((pc3->dw[2] >> 16) & 0xffu) == kDviMode); CHECK(pc3->dw[3] == kRouteC.crtc);
            CHECK((tx->dw[1] & 0xffu) == kRouteC.phy); CHECK(((tx->dw[1] >> 8) & 0xffu) == kActEnable); CHECK(((tx->dw[1] >> 16) & 0xffu) == kDviMode); CHECK(((tx->dw[1] >> 24) & 0xffu) == kLanes);
            CHECK((tx->dw[3] & 0xffu) == kRouteC.hpdSel); CHECK(((tx->dw[3] >> 16) & 0xffu) == kRouteC.connObj);
            CHECK((dg->dw[1] & 0xffu) == kRouteC.dig); CHECK(((dg->dw[1] >> 8) & 0xffu) == kActStreamSetup); CHECK(((dg->dw[1] >> 16) & 0xffu) == kDviMode);
        }
    }
    // ---- 4. the rate plan: UNIPHY_D by default (bit for bit), UNIPHY_C writes DIG2 and never DIG3; the SCDC step names the route's line
    {   using namespace n48dp2r;
        Table tb{}; fixed_table(tb);
        struct Case { uint32_t to, from; bool scdc; uint32_t limit; };
        for (const Case &c : { Case{ 3u, 2u, false, 340000u }, Case{ 4u, 3u, true, 600000u }, Case{ 3u, 4u, true, 600000u } }) {
            CHECK(n48dp2hr::build(tb, c.to, c.from, nullptr, c.scdc, c.limit, scratch, pdef) == Why::Ok);
            CHECK(n48dp2hr::build(tb, c.to, c.from, nullptr, c.scdc, c.limit, scratch, pd, nullptr, 0u, kRouteD) == Why::Ok);
            CHECK(n48dp2hr::build(tb, c.to, c.from, nullptr, c.scdc, c.limit, scratch, pc, nullptr, 0u, kRouteC) == Why::Ok);
            CHECK(pdef.count == pd.count && pd.count == pc.count && pdef.pix_khz == pd.pix_khz);
            bool same = true, dig2 = false, dig3c = false, dig3d = false, otg1 = false; uint32_t scdcLineC = 0, scdcLineD = 0, differ = 0;
            for (unsigned i = 0; i < pd.count && i < pc.count; ++i) {
                const ModeSet::Step &a = pdef.steps[i].op, &b = pd.steps[i].op, &x = pc.steps[i].op;
                same = same && a.op == b.op && a.seg == b.seg && a.dword == b.dword && a.mask == b.mask && a.value == b.value && a.arg == b.arg && std::memcmp(&pdef.steps[i], &pd.steps[i], sizeof(pd.steps[i])) == 0;
                CHECK(b.op == x.op);
                if (b.op == ModeSet::Op::Scdc) { scdcLineD = b.arg; scdcLineC = x.arg; CHECK(b.value == x.value); continue; }
                if (b.op == ModeSet::Op::Dmub || b.op == ModeSet::Op::Delay || b.op == ModeSet::Op::WaitFrames) { CHECK(b.arg == x.arg); continue; }
                const uint32_t ad = address(b), ac = address(x);
                if (ad >= 0x58bfu && ad <= 0x58e9u) dig3d = true;
                if (ac >= 0x58bfu && ac <= 0x58e9u) dig3c = true;
                if (ac >= 0x579bu && ac <= 0x57c5u) dig2 = true;
                if (ac >= 0x5060u && ac < 0x50e0u) otg1 = true;
                if (ad != ac || b.mask != x.mask || b.value != x.value) { ++differ; CHECK(ad != ac || b.value != x.value); }
                else CHECK(!(ad >= 0x579bu && ad <= 0x58e9u));      // a step both routes share is not a DIG register
            }
            CHECK(same); CHECK(dig3d && !dig3c && dig2 && otg1 && differ != 0u);
            if (c.scdc && pd.pix_khz > 340000u) CHECK(scdcLineD == 3u && scdcLineC == 2u);
        }
    }
    // ---- 5. SCDC / EDID transport: the route's line only (2 or 3), the same two offsets
    {   n48dr_plan a, b;
        CHECK(n48scdc::write_plan(3u, 0x20u, 3u, &a) == N48DR_OK && n48scdc::write_plan_route(2u, 0x20u, 3u, &b) == N48DR_OK && std::memcmp(&a, &b, sizeof(a)) == 0);
        CHECK(n48scdc::write_plan_route(3u, 0x20u, 3u, &b) == N48DR_OK && std::memcmp(&a, &b, sizeof(a)) == 0);
        CHECK(n48scdc::write_plan_route(1u, 0x20u, 3u, &b) != N48DR_OK && n48scdc::write_plan_route(4u, 0x20u, 3u, &b) != N48DR_OK && n48scdc::write_plan_route(2u, 0x21u, 3u, &b) != N48DR_OK);
        CHECK(n48scdc::write_plan(2u, 0x20u, 3u, &b) != N48DR_OK);      // every other caller: line 3 only, as before
        CHECK(n48dr_ddc_line_ok(kRouteC.ddcLine) && n48dr_ddc_line_ok(kRouteD.ddcLine));
    }
    std::printf("hdmi route: %d checks, %d failed\n", checks, bad);
    return bad ? 1 : 0;
}
