// 0.1.114: an HDMI display that is there AT BOOT is lit on the second display's slot (its HDMI row: the EDID's rates and sizes) instead of the boot
// HDMI stage on pipe 2 (1920x1080@60 only, the main display held at 60 Hz). Host test: the decision (n48dp2i::hdmi_on_slot), the rule that a slot
// which never had a display is lit only when an aux framebuffer watches (n48dp2i::first_light_ok), the watcher's HDMI line with a sink that is
// high from the start, and where the source uses them.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include "../source_text.h"
#include "navi48_dp2_hdmi_rate_pure.h"
#include "navi48_dp2_idle_pure.h"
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
using namespace n48dp2i;
int main(int argc, char **argv) {
    const std::string src = src_dir(argc, argv);
    // ---- 1. the decision: every combination; true only for the one case
    unsigned yes = 0;
    for (unsigned m = 0; m < 512u; ++m) {
        const bool hdmi = m & 1u, searched = m & 2u, dp2Sink = m & 4u, idle = m & 8u, allowed = m & 16u, foreign = m & 32u, row = m & 64u, routeD = m & 128u, old = m & 256u;
        const bool got = hdmi_on_slot(hdmi, searched, dp2Sink, idle ? 1u : 0u, allowed, foreign, row, routeD, old);
        const bool want = hdmi && searched && !dp2Sink && idle && allowed && !foreign && row && routeD && !old;
        CHECK(got == want);
        if (got) { ++yes; CHECK(wanted(idle ? 1u : 0u, allowed, foreign, false, dp2Sink)); }      // exactly a boot that gets the idle slot once HDMI is not "the second display"
    }
    CHECK(yes == 1u);
    CHECK(!hdmi_on_slot(true, true, false, 2u, true, false, true, true, false));      // the idle switch is 1, nothing else
    CHECK(!hdmi_on_slot(true, false, false, 1u, true, false, true, true, false));     // navi48-hdmi2nd=1 (no search for a DisplayPort sink): the stage of before
    CHECK(!hdmi_on_slot(true, true, false, 1u, true, false, true, true, true));       // NVRAM navi48-hdmiboot=1
    // ---- 2. first light: a slot macOS knows is lit at once; a slot that never had a display waits for the watcher
    CHECK(first_light_ok(true, false) && first_light_ok(true, true) && first_light_ok(false, true) && !first_light_ok(false, false));
    CHECK(relinked(false, false, true, false) == Relinked::Hold && relinked(false, false, true, true) == Relinked::Adopt);      // why: without a watcher the first display is never adopted
    // ---- 3. the watcher's HDMI line with a sink that is high from the first tick (the monitor was there at boot): Up after kHighTicks, and Up again
    //         at every tick while the engine is not asked (the wait for the watcher) or answers busy
    {   n48dp2h::State s{};
        for (uint32_t i = 1; i < n48dp2h::kHighTicks; ++i) CHECK(n48dp2h::tick(s, true, true, false, true) == n48dp2h::Act::None);
        for (int i = 0; i < 40; ++i) CHECK(n48dp2h::tick(s, true, true, false, true) == n48dp2h::Act::Up);      // waiting: asked again, never lost
        n48dp2h::up_result(s, false, true);                                                                        // busy
        CHECK(n48dp2h::tick(s, true, true, false, true) == n48dp2h::Act::Up);
        n48dp2h::up_result(s, true, false);                                                                        // done: HDMI is live from here on
        CHECK(n48dp2h::tick(s, true, true, true, true) == n48dp2h::Act::None);
    }
    // ---- 4. the source
    const std::string br = n48test::source_with_parts(src + "/Navi48Bringup.cpp"), hp = slurp(src + "/dcn/navi48_dp2_hotplug.inc"), dp2 = slurp(src + "/dcn/navi48_dp2.inc"), hpp = slurp(src + "/dcn/navi48_dcn.hpp");
    CHECK(!br.empty() && !hp.empty() && !dp2.empty() && !hpp.empty());
    const size_t parked = br.find("if (n48role::second(true, dp2, false) == n48role::Second::Dp2) { hdmi = false; hdmiParked = true; }"),
                 slot = br.find("if (n48dcn::dp2HdmiOnSlot(hdmi, hdmiSearched, dp2, nb_nvram_u32(\"navi48-dp2idle\"), dp2Allowed, foreign, nb_nvram_u32(\"navi48-dp2hdmi\") == 1u,"),
                 prop = br.find("setProperty(\"Navi48,HdmiAtBoot\""), idle = br.find("if (n48dcn::dp2IdleWanted(nb_nvram_u32(\"navi48-dp2idle\"), dp2Allowed, foreign, hdmi, dp2)) {"),
                 stage = br.find("if (hdmi || hdmic) {   // 850");
    CHECK(parked != std::string::npos && slot != std::string::npos && prop != std::string::npos && idle != std::string::npos && stage != std::string::npos);
    CHECK(parked < slot && slot < prop && prop < idle && idle < stage);      // after the search for a DisplayPort sink, before the idle slot is decided and before the HDMI stage
    CHECK(count(br, "hdmi = false; hdmiSlot = true;") == 1u && count(br, "findDp2(); hdmiSearched = true;") == 1u);
    CHECK(count(br, "nb_nvram_u32(\"navi48-hdmiboot\") == 1u") == 1u);
    CHECK(count(br, "amdgpu::card_profile_for_device(0x7550) == &amdgpu::card(), nb_nvram_u32(\"navi48-hdmiboot\") == 1u)) {") == 1u);      // the row's route: RX 9070 / 9070 XT only
    CHECK(count(dp2, "return n48dp2i::hdmi_on_slot(hdmiEdid, searched, dp2Sink, idleNvram, dp2Allowed, foreign, hdmiRow, routeD, oldStage) && dp2IdleConnector() != n48dp2i::kNone;") == 1u);
    CHECK(count(hpp, "bool dp2HdmiOnSlot(") == 1u);
    const size_t tick = hp.find("n48dp2h::Act ha = n48dp2h::tick(gHdmiHp, true, !gLinkLive, gHdmiLive != 0u, hdmi_sense());"),
                 gate = hp.find("if (ha == n48dp2h::Act::Up && !n48dp2i::first_light_ok(slot_known(), live_swap_on())) {"), act = hp.find("if (ha != n48dp2h::Act::None) {");
    CHECK(tick != std::string::npos && gate != std::string::npos && act != std::string::npos && tick < gate && gate < act);
    CHECK(count(hp, "ha = n48dp2h::Act::None;") == 1u);      // the wait changes nothing else: a DisplayPort sink is still looked for below
    const std::string hdmi = slurp(src + "/dcn/navi48_dp2_hdmi.inc");
    const size_t up = hdmi.find("bool run_hdmi_up(Ctx &c) {"), rel = hdmi.find("if (leftover && !gHdmiBootRelease) return stop(c, N48DP2_NOT_IDLE, 135", up), ed = hdmi.find("hdmiEdidReadNow(gHdmiEdid, &len, hr().ddcLine)", up),
                 ras = hdmi.find("n48dp2h::raster_ok(gRateMode, c.pixKhz)", up), blk = hdmi.find("if (leftover) {", up), once = hdmi.find("gHdmiBootRelease = 0u;", blk),
                 again = hdmi.find("if (!n48dp2h::hdmi_free(be2, fe2)) return stop(c, N48DP2_NOT_IDLE, 135", blk), pll = hdmi.find("if (!hdmi_cmd_pclk(c, c.pixKhz)) return false;", up);
    CHECK(up != std::string::npos && rel != std::string::npos && ed != std::string::npos && ras != std::string::npos && blk != std::string::npos && once != std::string::npos && again != std::string::npos && pll != std::string::npos);
    CHECK(up < rel && rel < ed && ed < ras && ras < blk && blk < once && once < again && again < pll);      // refused without the boot's word; taken down once, after every other refusal, judged again
    CHECK(count(br, "if (dp2) n48dcn::dp2SetHdmiBootRelease(hdmiSlot);") == 1u);      // only in a boot that chose the slot for the HDMI display
    std::printf("hp2 hdmi at boot on the slot: %d checks, %d failed\n", checks, bad);
    return bad ? 1 : 0;
}
