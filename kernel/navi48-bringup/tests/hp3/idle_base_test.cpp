// 0.1.113: the UNLINKED second-display slot goes back to its base raster before the HDMI row comes up. Host test.
// Seen on 4 Dec 2026: the DisplayPort cable was pulled while the slot scanned 165 Hz, the monitor went to the HDMI connector, op HDMIUP refused
// (stage 130 reason 132) and the screen stayed black. Proven here: the ordinary rate plan, with its encoder steps taken out (n48dp2r::idle_plan),
// writes nothing in the DIG2 / DP stream-encoder block, keeps every other step in order (pattern generator, timing generator, DTO, the 40 model
// fields, the plane), in both directions; and the source runs it only after the HDMI sink answered, before the raster check.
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
static bool starts(const char *s, const char *p) { return s && std::strncmp(s, p, std::strlen(p)) == 0; }
// an encoder step by its NAME in the builder (modeset.cpp): the stream encoder, its FIFOs, the MSA - never the DTO
static bool enc_name(const ModeSet::Step &s) {
    if (s.op == ModeSet::Op::Delay) return false;
    return (starts(s.what, "dp ") && !starts(s.what, "dp dto")) || starts(s.what, "msa ") || starts(s.what, "dig fifo") || starts(s.what, "dig source");
}
static ModeSet::Plan scratch;
static Plan full, cut;
int main(int argc, char **argv) {
    const std::string src = src_dir(argc, argv);
    Table tb{}; fixed_table(tb);
    CHECK(tb.n == 4u);
    // the 60 Hz image: mode 2's model fields with the boot raster (what rate_capture60 reads from the registers)
    const Mode *m2 = find(tb, 2u);
    CHECK(m2 != nullptr);
    if (!m2) { std::printf("hp3 idle base: the fixed table has no mode 2, nothing else can be checked (%d checks, %d failed)\n", checks, bad); return 1; }
    Image boot = m2->image;
    {   const Edid::DetailedTiming &t = kBootTiming;
        const uint32_t v[12] = { t.hTotal() - 1u, t.vTotal() - 1u, t.vTotal() - 1u, t.vTotal() - 1u, 0u, t.hSyncWidth, 0u, t.vSyncWidth,
                                 (uint32_t)(t.hTotal() - t.hSyncOffset), (uint32_t)(t.hTotal() - t.hSyncOffset - t.hActive), (uint32_t)(t.vTotal() - t.vSyncOffset), (uint32_t)(t.vTotal() - t.vSyncOffset - t.vActive) };
        for (unsigned i = 0; i < 12u; ++i) boot.bits[24u + i] = v[i] << field(24u + i).shift;
        boot.valid = true;
        CHECK(image_matches(boot, kBootTiming));
    }
    const uint32_t modulo = 675000000u, dig = 2u;
    const uint32_t lo = kSeg2 + kDigBlock0 + dig * kDigBlockStride, hi = lo + kDigBlockStride;
    CHECK(lo == 0x579bu && hi == 0x58bfu);      // DIG2's block as the HDMI route test names it (0x579b .. ), DIG3 starts at 0x58bf
    struct Case { uint32_t to, from; };
    for (const Case c : { Case{ 1u, 4u }, Case{ 4u, 1u }, Case{ 1u, 2u }, Case{ 1u, 3u }, Case{ 2u, 4u } }) {
        CHECK(build(tb, c.to, c.from, modulo, 540000u, &boot, dig, scratch, full) == Why::Ok);
        cut = full;
        unsigned named = 0, inBlock = 0;
        for (unsigned i = 0; i < full.count; ++i) {
            const ModeSet::Step &s = full.steps[i].op;
            const bool blk = s.op != ModeSet::Op::Delay && address(s) >= lo && address(s) < hi;
            if (enc_name(s)) ++named;
            if (blk) ++inBlock;
            CHECK(enc_name(s) == blk);                 // the block IS the encoder steps, by name and by address
            CHECK(enc_step(s, dig) == blk);
            CHECK(!enc_step(s, 1u) || blk == false);   // another encoder's block never matches a DIG2 step ...
            if (blk) { CHECK(!enc_step(s, 1u) && !enc_step(s, 3u) && !enc_step(s, 0u)); }
        }
        CHECK(named >= 20u && named == inBlock);
        const uint32_t n = idle_plan(cut, dig);
        CHECK(n == named && cut.count == full.count - named);
        CHECK(cut.mode == full.mode && cut.from == full.from && cut.pix_khz == full.pix_khz && cut.htotal == full.htotal && cut.vtotal == full.vtotal);
        // what remains: the same steps in the same order, none in the block
        unsigned j = 0, fields = 0, dto = 0, vtgOn = 0, dpg = 0, waits = 0;
        for (unsigned i = 0; i < full.count; ++i) {
            if (enc_step(full.steps[i].op, dig)) continue;
            CHECK(j < cut.count && std::memcmp(&full.steps[i], &cut.steps[j], sizeof(Step)) == 0);
            ++j;
        }
        CHECK(j == cut.count);
        for (unsigned i = 0; i < cut.count; ++i) {
            const ModeSet::Step &s = cut.steps[i].op;
            if (s.op == ModeSet::Op::Delay) continue;
            CHECK(!(address(s) >= lo && address(s) < hi));
            CHECK(!(address(s) >= kSeg2 + 0x2093u && address(s) < kSeg2 + 0x2093u + 4u * 0x124u));      // no encoder of any DIG at all
            if (starts(s.what, "model field")) ++fields;
            if (starts(s.what, "dp dto")) ++dto;
            if (starts(s.what, "dpg ")) ++dpg;
            if (address(s) == vtg(1u) && (s.value & 0x80000000u)) ++vtgOn;
            if (s.op == ModeSet::Op::WaitSet || s.op == ModeSet::Op::WaitClear) ++waits;
        }
        CHECK(fields == kFields && dto == 3u && vtgOn == 1u && dpg >= 6u && waits >= 2u);
        CHECK(idle_plan(cut, dig) == 0u);      // idempotent
    }
    // a slot that never trained a link has no link rate: the plan needs one (kIdleLinkKhz), the step that would use it is left out
    CHECK(build(tb, 1u, 4u, modulo, 0u, &boot, dig, scratch, full) == Why::Clock);
    CHECK(build(tb, 1u, 4u, modulo, kIdleLinkKhz, &boot, dig, scratch, full) == Why::Ok);
    CHECK(kBootTiming.pixelClockKHz <= link_max_khz(kIdleLinkKhz, 4u));
    // without the 60 Hz image there is no way to mode 1 (the engine refuses before the first write)
    CHECK(build(tb, 1u, 4u, modulo, 540000u, nullptr, dig, scratch, full) == Why::Image);

    // ---- the source: where it runs
    const std::string hdmi = slurp(src + "/dcn/navi48_dp2_hdmi.inc"), rate = slurp(src + "/dcn/navi48_dp2_rate.inc"), dp2 = slurp(src + "/dcn/navi48_dp2.inc");
    CHECK(!hdmi.empty() && !rate.empty() && !dp2.empty());
    const size_t up = hdmi.find("bool run_hdmi_up(Ctx &c) {"), edid = hdmi.find("hdmiEdidReadNow(gHdmiEdid, &len, hr().ddcLine)", up), idle = hdmi.find("if (!run_idle_base(c)) return false;", up),
                 raster = hdmi.find("n48dp2h::raster_ok(gRateMode, c.pixKhz)", up), pll = hdmi.find("if (!hdmi_cmd_pclk(c, c.pixKhz)) return false;", up), sense = hdmi.find("if (!hdmi_sense()) return stop(c, N48DP2_NO_SINK, 134", up);
    CHECK(up != std::string::npos && sense != std::string::npos && edid != std::string::npos && idle != std::string::npos && raster != std::string::npos && pll != std::string::npos);
    CHECK(up < sense && sense < edid && edid < idle && idle < raster && raster < pll);      // the sink and its EDID first, then the way back, then the raster check, then the first command
    CHECK(count(hdmi, "run_idle_base(c)") == 1u && count(hdmi, "if (gRateMode >= 2u) {") == 1u);
    CHECK(count(rate, "if (!gUp || gLinkLive || gHdmiLive || gRateMode < 2u) return stop(c, N48DP2_STATE, 128") == 1u);      // only the unlinked slot, only from another mode
    CHECK(count(rate, "if (!dp2PlaneActive() || !gBoot60.valid) return stop(c, N48DP2_STATE, 129") == 1u);
    CHECK(count(rate, "dp2RateCore(x, c.r, 1u, us_now(), true);") == 1u && count(rate, "dp2RateCore(x, out, mode, t0, false);") == 1u);
    CHECK(count(rate, "rate_measure(x, w->plan, 55) && (idle || rate_check(x))") == 1u && count(rate, "rate_measure(y, w->back, 58) && (idle || rate_check(y))") == 1u);
    CHECK(count(rate, "n48dp2r::idle_plan(w->plan, R.conn), cutBack = n48dp2r::idle_plan(w->back, R.conn)") == 1u);
    // the linked path is what it was: the link checks stay in dp2RateSet, before the core
    const size_t set = rate.find("void dp2RateSet(uint32_t mode, uint32_t waitMs, struct ::Navi48Dp2Report *out) {"), core = rate.find("void dp2RateCore(dp2e::RateRun &x, struct ::Navi48Dp2Report *out, uint32_t mode, uint64_t t0, bool idle) {"),
                 nolink = rate.find("if (!gLinkLive) { out->rc = N48DP2_NO_SINK; out->reason = 56; return; }");
    CHECK(set != std::string::npos && core != std::string::npos && nolink != std::string::npos && set < nolink && nolink < core);
    CHECK(count(dp2, "bool run_idle_base(Ctx &c);") == 1u);
    std::printf("hp3 idle base: %d checks, %d failed\n", checks, bad);
    return bad ? 1 : 0;
}
