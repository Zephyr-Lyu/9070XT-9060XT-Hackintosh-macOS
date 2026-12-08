// roadmap-4k160 hp3 (stage P3 / H2): the HDMI row's rate change plan (dcn/navi48_dp2_hdmi_rate_pure.h) on the typed pipe-1 plans (their images are the ones the DP
// engine ran at 120 / 144 / 165 Hz). Proven: the plan's shape (four firmware commands in order, SCDC only above 340 MHz with a SCDC sink, the model image once, no
// DisplayPort / pipe-2 register), the sink limits, refusals, and the glue.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include "navi48_dp2_hdmi_rate_pure.h"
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
using namespace n48dp2r;
static ModeSet::Plan scratch; static Plan plan;
int main(int argc, char **argv) {
    const std::string src = src_dir(argc, argv);
    Table tb{}; fixed_table(tb);
    CHECK(tb.n >= 4u);
    // limits
    CHECK(n48dp2hr::sink_limit_khz(false, 0u, false) == 165000u);
    CHECK(n48dp2hr::sink_limit_khz(true, 0u, false) == 340000u);
    CHECK(n48dp2hr::sink_limit_khz(true, 600000u, false) == 340000u);
    CHECK(n48dp2hr::sink_limit_khz(true, 600000u, true) == 600000u);
    CHECK(n48dp2hr::sink_limit_khz(true, 900000u, true) == 600000u);
    for (uint32_t k : { 165000u, 340000u, 389880u, 600000u }) CHECK(link_max_khz(n48dp2hr::link_khz_for(k), 4u) >= k && link_max_khz(n48dp2hr::link_khz_for(k), 4u) < k + 4u);
    struct Case { uint32_t to, from; bool scdc; uint32_t limit; bool ok; bool wantScdc; };
    const Case cases[] = { { 3u, 2u, false, 340000u, true, false }, { 2u, 3u, false, 340000u, true, false }, { 4u, 3u, false, 340000u, false, false },
                           { 4u, 3u, true, 600000u, true, true }, { 3u, 4u, true, 600000u, true, true }, { 4u, 2u, true, 340000u, false, false }, { 2u, 2u, false, 340000u, false, false } };
    for (const Case &k : cases) {
        const Why w = n48dp2hr::build(tb, k.to, k.from, nullptr, k.scdc, k.limit, scratch, plan);
        CHECK((w == Why::Ok) == k.ok);
        if (w != Why::Ok) continue;
        uint32_t dmub = 0, scdc = 0, model = 0, frames = 0; bool order = true, foreign = false, otg1 = false, dig3 = false;
        for (unsigned i = 0; i < plan.count; ++i) {
            const ModeSet::Step &s = plan.steps[i].op;
            if (s.op == ModeSet::Op::Dmub) { order = order && s.arg == dmub; ++dmub; continue; }
            if (s.op == ModeSet::Op::Scdc) { ++scdc; CHECK(s.value == (plan.pix_khz > 340000u ? 3u : 0u)); CHECK(s.arg == 3u); continue; }
            if (s.op == ModeSet::Op::WaitFrames) { ++frames; continue; }
            if (s.op == ModeSet::Op::Delay) continue;
            if (s.what && !std::strcmp(s.what, "model field")) ++model;
            const uint32_t a = address(s);
            if (a >= 0x50e0u && a < 0x5160u) foreign = true;                  // OTG2
            if (a >= 0x5060u && a < 0x50e0u) otg1 = true;                     // OTG1
            if (a >= 0x58bfu && a <= 0x58e9u) dig3 = true;                    // DIG3 front / back end
        }
        CHECK(dmub == 4u && order); CHECK(scdc == (k.wantScdc ? 1u : 0u)); CHECK(model == kFields); CHECK(frames >= 1u);
        CHECK(!foreign); CHECK(otg1); CHECK(dig3);
        CHECK(plan.pix_khz == find(tb, k.to)->t.pixelClockKHz);
    }
    for (uint32_t a = 0; a < 6u; ++a) CHECK((uint32_t)n48dp2hr::cmd_role(a) == (a < 4u ? a : 4u));
    // the glue
    const std::string hd = slurp(src + "/dcn/navi48_dp2_hdmi.inc"), dp2 = slurp(src + "/dcn/navi48_dp2.inc"), abi = slurp(src + "/Navi48Dp2ABI.h"), ed = slurp(src + "/dcn/navi48_hdmiedid.inc");
    CHECK(count(abi, "N48DP2_OP_HDMIRATE_BASE = 50,") == 1u && count(abi, "N48DP2_OP_LAST = 66 };") == 1u);
    CHECK(count(dp2, "else if (op > N48DP2_OP_HDMIRATE_BASE && op <= N48DP2_OP_LAST) ok = run_hdmi_rate(*c, op - N48DP2_OP_HDMIRATE_BASE);") == 1u);
    {   const size_t a = hd.find("bool run_hdmi_rate(Ctx &c, uint32_t mode) {"), w1 = hd.find("bool ok = hdmi_plan_run(c, w->plan, 151)", a), al = hd.find("dcn41_allow_classify(", a);
        CHECK(a != std::string::npos && w1 != std::string::npos && al < w1);      // both directions judged before the first write
        const std::string pre = (a != std::string::npos && w1 != std::string::npos && a < w1) ? hd.substr(a, w1 - a) : hd;      // a marker missing (reported above): the whole file is judged, never a throw
        for (const char *w : { "wr(", "upd(", "send(", "hdmi_plan_cmd(" }) CHECK(count(pre, w) == 0u);
    }
    CHECK(count(hd, "if (rc != N48DR_OK && s.value != 0u) return stop(c, N48DP2_AUX, 261, 0x20u, rc, s.value);") == 1u);      // no scrambled link the sink was not told about
    CHECK(count(ed, "n48scdc::write_plan_route(line, offset, value, &p)") == 1u && count(ed, "uint32_t hdmiScdcWrite(uint32_t offset, uint32_t value, uint32_t line = 3u) {") == 1u);
    {   const size_t base = hd.find("if (gHdmiLive && gRateMode != 1u && gRateMode != 0u) {"), off = hd.find("n48dp2h::Step s[n48dp2h::kOffSteps]; n48dp2h::off_steps(s, hr());");
        CHECK(base != std::string::npos && off != std::string::npos && base < off);      // down: base raster first
    }
    std::printf("hp3 hdmi rate: %d checks, %d failed\n", checks, bad);
    return bad ? 1 : 0;
}
