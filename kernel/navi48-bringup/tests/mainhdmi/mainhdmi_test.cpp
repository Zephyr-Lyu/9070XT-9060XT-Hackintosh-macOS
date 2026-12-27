// 0.1.115: an HDMI monitor as the main display (src/amd/n48_mainhdmi_pure.h). Host test; argv[1] = the src directory.
#include <cstdio>
#include <cstring>
#include <string>
#include <fstream>
#include <sstream>
#include "../source_text.h"
#include "amd/n48_mainhdmi_pure.h"
static int gChecks = 0, gFails = 0;
#define EXPECT(c) do { ++gChecks; if (!(c)) { ++gFails; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
static std::string slurp(const std::string &p) { std::ifstream f(p); std::stringstream b; b << f.rdbuf(); return b.str(); }
int main(int argc, char **argv) {
    using namespace n48mainhdmi;
    using n48ports::parse;
    // the tester's Sapphire RX 9060 XT (reports of 4 Dec 2026): DP on PHY A, HDMI on PHY B (DDC1, pin 2), HDMI on PHY C (DDC2, pin 3)
    const auto n44 = parse("DisplayPort/3113/211e/0/1,HDMI-A/320c/221e/1/2,HDMI-A/330c/2120/2/3");
    // the reference RX 9070 XT: three DisplayPort connectors, HDMI on the fourth transmitter
    const auto n48 = parse("DisplayPort/3113/211e/0/1,DisplayPort/3213/221e/1/2,DisplayPort/3313/2120/2/3,HDMI-A/340c/2220/3/4");
    EXPECT(n44.ok && n44.count == 3u && n48.ok && n48.count == 4u);
    // boot of 19:45 / 19:12: back ends 0/0/1, hot-plug pins 0x10000 (pin 3 high), discovery named connector 2
    EXPECT(ddc_line(n44, 2u, 0x4u, 0x00010000u) == 2u);
    // boot of 19:10: back ends 0/1/0, pins 2 and 3 high, discovery stayed home (1)
    EXPECT(ddc_line(n44, 1u, 0x2u, 0x00010100u) == 1u);
    // boots of 19:08 / 19:14: DisplayPort on PHY A lit (back ends 1/0/0), HDMI on PHY C plugged beside it: a DisplayPort main display, as before
    EXPECT(ddc_line(n44, 0u, 0x1u, 0x00010001u) == kNone);
    // every DisplayPort layout of the reference card: never
    for (uint32_t t = 0; t < 3u; ++t) for (uint32_t hpd = 0; hpd < 16u; ++hpd) {
        const uint32_t y = (hpd & 1u) | ((hpd >> 1 & 1u) << 8) | ((hpd >> 2 & 1u) << 16) | ((hpd >> 3 & 1u) << 24);
        for (uint32_t lit = 0; lit < 8u; ++lit) EXPECT(ddc_line(n48, t, lit, y) == kNone);
    }
    // HDMI alone on the reference card: the fourth transmitter is not in the exchange -> nothing lit among 0..2, discovery stays home
    EXPECT(ddc_line(n48, 1u, 0x0u, 0x01000000u) == kNone);
    EXPECT(ddc_line(n48, 3u, 0x8u, 0x01000000u) == kNone);      // and transmitter 3 is refused by name
    // 0.1.130: the same boot through the fourth-transmitter rule (boot of 5 Dec 20:05: HDMI alone, HPD_Y 0x01000000, no native boot before)
    EXPECT(ddc_line_fourth(n48, 0x8u, 0x01000000u) == 3u);
    EXPECT(ddc_line_fourth(n48, 0x2u, 0x01000000u) == 3u);      // whichever back end the firmware took for PHY D
    EXPECT(ddc_line_fourth(n48, 0x0u, 0x01000000u) == kNone);   // none lit
    EXPECT(ddc_line_fourth(n48, 0xau, 0x01000000u) == kNone);   // two lit
    EXPECT(ddc_line_fourth(n48, 0x10u, 0x01000000u) == kNone);  // no such back end
    EXPECT(ddc_line_fourth(n48, 0x8u, 0x01000100u) == kNone);   // a DisplayPort monitor plugged beside it: the firmware lit that one
    EXPECT(ddc_line_fourth(n48, 0x2u, 0x01000100u) == kNone);   // (the 5 Dec 20:06 boot: DP on connector 1 + HDMI)
    EXPECT(ddc_line_fourth(n48, 0x8u, 0x00000000u) == kNone);   // HDMI pin low
    EXPECT(ddc_line_fourth(n48, 0x8u, 0xffffffffu) == kNone);   // hot-plug word unreadable
    EXPECT(ddc_line_fourth(n48ports::Table{}, 0x8u, 0x01000000u) == kNone);
    for (uint32_t lit = 0; lit < 32u; ++lit) for (uint32_t hpd = 0; hpd < 16u; ++hpd) {
        const uint32_t y = (hpd & 1u) | ((hpd >> 1 & 1u) << 8) | ((hpd >> 2 & 1u) << 16) | ((hpd >> 3 & 1u) << 24);
        const bool one = lit != 0u && lit <= 0xfu && (lit & (lit - 1u)) == 0u;
        EXPECT(ddc_line_fourth(n48, lit, y) == ((one && hpd == 8u) ? 3u : kNone));
        EXPECT(ddc_line_fourth(n44, lit, y) == kNone);           // the tester's card has no connector on PHY D
    }
    {   // two connectors on PHY D, or a DisplayPort one there: refused
        const auto twoD = parse("DisplayPort/3113/211e/0/1,HDMI-A/340c/2220/3/4,HDMI-A/350c/2220/3/5");
        EXPECT(twoD.ok && ddc_line_fourth(twoD, 0x8u, 0x01000000u) == kNone);
        const auto dpD = parse("DisplayPort/3113/211e/0/1,DisplayPort/3413/2220/3/4");
        EXPECT(dpD.ok && ddc_line_fourth(dpD, 0x8u, 0x01000000u) == kNone);
    }
    // the refusals on the tester's card, one fact wrong at a time
    EXPECT(ddc_line(n44, 2u, 0x4u, 0xffffffffu) == kNone);      // hot-plug word unreadable
    EXPECT(ddc_line(n44, 2u, 0x4u, 0x00000000u) == kNone);      // the connector's pin low
    EXPECT(ddc_line(n44, 2u, 0x4u, 0x00000100u) == kNone);      // another connector's pin
    EXPECT(ddc_line(n44, 2u, 0x0u, 0x00010000u) == kNone);      // no back end lit
    EXPECT(ddc_line(n44, 2u, 0x6u, 0x00010100u) == kNone);      // two lit
    EXPECT(ddc_line(n44, 2u, 0x2u, 0x00010100u) == kNone);      // another one lit
    EXPECT(ddc_line(n44, 1u, 0x4u, 0x00010100u) == kNone);
    EXPECT(ddc_line(n48, 2u, 0x4u, 0x00010000u) == kNone);      // that transmitter is a DisplayPort connector
    EXPECT(ddc_line(n48ports::Table{}, 2u, 0x4u, 0x00010000u) == kNone);      // no route table
    EXPECT(ddc_line(parse("garbage"), 2u, 0x4u, 0x00010000u) == kNone);
    // every combination on the tester's card: an answer only for a lit HDMI transmitter with its own pin high, and then its DDC line
    for (uint32_t t = 0; t < 5u; ++t) for (uint32_t lit = 0; lit < 16u; ++lit) for (uint32_t hpd = 0; hpd < 16u; ++hpd) {
        const uint32_t y = (hpd & 1u) | ((hpd >> 1 & 1u) << 8) | ((hpd >> 2 & 1u) << 16) | ((hpd >> 3 & 1u) << 24);
        const bool want = (t == 1u || t == 2u) && lit == (1u << t) && ((hpd >> t) & 1u);
        EXPECT(ddc_line(n44, t, lit, y) == (want ? t : kNone));
    }
    // two connectors on one transmitter (a table this driver does not understand): refused
    const auto twin = parse("HDMI-A/320c/221e/1/2,HDMI-A/330c/221e/2/3");
    EXPECT(twin.ok && ddc_line(twin, 1u, 0x2u, 0x00010100u) == kNone);
    // a DDC line above 3 has no key
    const auto far = parse("HDMI-A/320c/221e/5/2");
    EXPECT(far.ok && ddc_line(far, 1u, 0x2u, 0x00000100u) == kNone);
    // the keys = the names RDNA4FB publishes (n48ports::edid_key)
    for (unsigned i = 0; i < n44.count; ++i) if (n44.port[i].kind == n48ports::Kind::HDMI) {
        char k[16]; n48ports::edid_key(n44.port[i], k, sizeof(k));
        EXPECT(edid_key(n44.port[i].ddc) && !strcmp(edid_key(n44.port[i].ddc), k));
    }
    EXPECT(!strcmp(edid_key(0u), "EDID,DDC0") && !strcmp(edid_key(3u), "EDID,DDC3") && edid_key(4u) == nullptr && edid_key(kNone) == nullptr);
    // the role: never the qualified display; everything else unchanged
    using n48role::Main; using n48role::Boot;
    EXPECT(kind(Main::Typed, true) == Main::Foreign && kind(Main::Typed, false) == Main::Typed);
    EXPECT(kind(Main::Foreign, true) == Main::Foreign && kind(Main::Foreign, false) == Main::Foreign);
    EXPECT(kind(Main::Unknown, true) == Main::Unknown && kind(Main::Unknown, false) == Main::Unknown);
    EXPECT(n48role::decide(true, kind(Main::Typed, true), 1u, false, true) == Boot::NativeForeign);      // the tester's boot with the EDID found
    EXPECT(n48role::decide(true, kind(Main::Foreign, true), 1u, false, true) == Boot::NativeForeign);
    EXPECT(n48role::decide(true, kind(Main::Foreign, true), 1u, false, false) == Boot::RefuseForeign);   // boot-arg navi48-foreign=0
    // the rate list: a DisplayPort foreign display only
    EXPECT(main_rates(true, true, false) && !main_rates(true, true, true) && !main_rates(true, false, false) && !main_rates(false, true, false) && !main_rates(false, true, true));
    // the 4K typed timing over HDMI would classify Typed without the rule: make sure the constant the rule guards is the one classify() uses
    { n48role::Info i{ n48role::kMainW, n48role::kMainH, n48role::kMainHTotal, n48role::kMainVTotal, n48role::kMainKhz }; EXPECT(n48role::typed(i)); }

    // d33: the monitor on DDC line 3 is the main display itself, not a second one
    EXPECT(is_main(3u, 3u) && !is_main(kNone, 3u) && !is_main(1u, 3u) && !is_main(kNone, kNone));

    // d34: the clock floor is skipped only for an HDMI main display that is alone; a DisplayPort main display and every pair keep it
    EXPECT(!floor_needed(true, false) && floor_needed(true, true) && floor_needed(false, false) && floor_needed(false, true));

    // ---- the glue (source order) ----
    if (argc > 1) {
        const std::string src = argv[1];
        const std::string nb = n48test::source_with_parts(src + "/Navi48Bringup.cpp"), regs = slurp(src + "/amd/amdgpu_regs.h");
        EXPECT(!nb.empty() && !regs.empty());
        auto at = [&](const char *t, size_t from = 0) { return nb.find(t, from); };
        const size_t fn = at("void Navi48Bringup::nativeBoot()"), res = at("auto resolveMainHdmi = [&]()", fn), setv = at("amdgpu::gMainHdmiDdc = line;", res);
        const size_t wait1 = at("resolveAux(); resolveMainHdmi(); if (!(ready =", res), wait2 = at("resolveAux(); resolveMainHdmi(); if ((fb =", res);
        const size_t cls = at("mainKind = n48role::classify(ed, n, mainInfo)", fn), knd = at("mainKind = n48mainhdmi::kind(mainKind, mainHdmi);", fn), dec = at("n48role::decide(switchOn, mainKind", fn);
        const size_t accel = at("OSKextLoadKextWithIdentifier(\"com.navi48.accelprobe\")", fn), rates = at("if (n48mainhdmi::main_rates(foreign, mainRates, mainHdmi) && !hdmiMainOff && pci)", fn);      // (issue #27) not beside the HDMI stage
        const size_t arm = at("else if (mainHdmi) { }", rates), bootArm = at("n48dcn::dpWantBootArm(", rates);
        EXPECT(fn != std::string::npos && res != std::string::npos && setv != std::string::npos && wait1 != std::string::npos && wait2 != std::string::npos);
        EXPECT(res < setv && setv < wait1 && wait1 < wait2);                       // resolved before either wait for the EDID
        EXPECT(wait2 < cls && cls < knd && knd < dec && dec < accel);              // classified, forced foreign, decided - all before the first request
        EXPECT(rates != std::string::npos && arm != std::string::npos && bootArm != std::string::npos && rates < arm && arm < bootArm);   // no boot arming with an HDMI main display
        EXPECT(nb.find("nb_nvram_u32(\"navi48-nohdmimain\") == 1u", res) < setv);  // the off switch comes before the set
        EXPECT(nb.find("namespace amdgpu { uint32_t gMainHdmiDdc = 0xffffffffu; }") != std::string::npos);   // ONE definition, default = not HDMI
        // the back-end mask is taken in resolvePortSwap from the same raw reads as the discovery
        const size_t rps = at("void Navi48Bringup::resolvePortSwap()"), disc = at("n48port::discover(be, hpd)", rps), mask = at("gBootBeLit |= 1u << i;", rps), rpsEnd = at("dcn41_dmub_set_port(found);", rps);
        EXPECT(rps != std::string::npos && rps < disc && disc < mask && mask < rpsEnd);
        size_t n = 0; for (size_t p = nb.find("gBootBeLit"); p != std::string::npos; p = nb.find("gBootBeLit", p + 1)) ++n;
        EXPECT(n == 8u && nb.find("spare<3 && gBootBeLit==active") != std::string::npos); // #35 adds one read.
                                                          // definition, the one write, the two rules' arguments, the log line's argument, (issue #15) route B's argument and log argument: no other writer
        EXPECT(nb.find("gBootBeLit =") == nb.find("gBootBeLit = 0u;") && nb.find("gBootBeLit = 0u;", nb.find("gBootBeLit = 0u;") + 1) == std::string::npos);   // still ONE plain assignment
        // 0.1.130: the fourth-transmitter rule only after the first one failed, behind its own switch, before the off switch and the set
        const size_t r1 = at("n48mainhdmi::ddc_line(table, real, gBootBeLit, hpdY)", res), off4 = at("nb_nvram_u32(\"navi48-nohdmid\") != 1u", res),
                     r4 = at("n48mainhdmi::ddc_line_fourth(table, gBootBeLit, hpdY)", res), offAll = at("nb_nvram_u32(\"navi48-nohdmimain\") == 1u", res);
        EXPECT(r1 < off4 && off4 < r4 && r4 < offAll && offAll < setv);
        const size_t be3 = at("regRead32((seg2 + n48port::kDigBeEn0 + n48port::kEncStride * 3u) * 4u)", rps);
        EXPECT(be3 != std::string::npos && disc < be3 && be3 < mask);
        // d33: the HDMI stage beside a foreign main display never for the main display's own monitor
        const size_t own = at("const bool mainIsHdmiD = n48mainhdmi::is_main(amdgpu::gMainHdmiDdc, 3u);", fn), stage = at("const bool foreignHdmi = foreign && !mainIsHdmiD && n48role::hdmi_stage_allowed(", fn);
        EXPECT(own != std::string::npos && stage != std::string::npos && knd < own && own < stage);
        const size_t need = at("const bool clkFloor = n48mainhdmi::floor_needed(mainHdmi, dp2 || hdmi || hdmiSlot || hdmic || hdmi3 || third != 0u);", stage);
        EXPECT(need != std::string::npos && at("if (foreign && !dp2 && clkFloor && nb_switch_on(\"navi48-foreign-clk\")) {", need) != std::string::npos);
        // the key: HDMI first, then the DisplayPort names exactly as before
        const size_t key = regs.find("static inline const char *dp_edid_key()"), h = regs.find("if (h != 0xffffffffu) return", key), dp = regs.find("return p == 0u ? \"EDID,AUX0\" : p == 2u ? \"EDID,AUX2\" : \"EDID,AUX1\";", key);
        EXPECT(key != std::string::npos && h != std::string::npos && dp != std::string::npos && key < h && h < dp);
        EXPECT(regs.find("extern uint32_t gMainHdmiDdc;") != std::string::npos && regs.find("extern uint32_t gMainHdmiDdc;") < key);
    }
    printf("mainhdmi: %d checks, %d failed\n", gChecks, gFails);
    return gFails ? 1 : 0;
}
