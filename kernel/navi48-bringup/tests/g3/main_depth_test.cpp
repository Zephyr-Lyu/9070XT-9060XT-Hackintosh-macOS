// 0.1.116: what the main display's link carries at the stream's real depth (src/dcn/navi48_main_depth_pure.h). Host test; argv[1] = the src directory.
#include <cstdio>
#include <cstring>
#include <string>
#include <fstream>
#include <sstream>
#include <map>
#include "../source_text.h"
#include "navi48_main_depth_pure.h"
static int checks = 0, bad = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; if (bad < 40) std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
static std::string slurp(const std::string &p) { std::ifstream f(p); std::stringstream b; b << f.rdbuf(); return b.str(); }
static ModeSet::Plan scratch; static n48dp2r::Plan a, b, c;
static bool same(const n48dp2r::Plan &x, unsigned i, const n48dp2r::Plan &y, unsigned j) {
    const auto &p = x.steps[i]; const auto &q = y.steps[j];
    return p.op.op == q.op.op && p.op.seg == q.op.seg && p.op.dword == q.op.dword && p.op.mask == q.op.mask && p.op.value == q.op.value && p.op.arg == q.op.arg && p.write_zero == q.write_zero;
}
// run the plan's writes on a register file (Update = read-modify-write, as dp2e::rate_execute does)
static void run(const n48dp2r::Plan &p, std::map<uint32_t, uint32_t> &reg) {
    for (unsigned i = 0; i < p.count; ++i) {
        const auto &s = p.steps[i].op;
        if (s.op == ModeSet::Op::Write) reg[n48dp2r::address(s)] = s.value & ~p.steps[i].write_zero;
        else if (s.op == ModeSet::Op::Update) reg[n48dp2r::address(s)] = ((reg[n48dp2r::address(s)] & ~s.mask) | s.value) & ~p.steps[i].write_zero;
    }
}
int main(int argc, char **argv) {
    using namespace n48maindepth;
    // ---- the stream's depth ----
    CHECK(stream_bpc(0x00000200u, 0x40000000u) == 10u);                    // the firmware's 10 bpc stream (navi48_dp2_pure.h: "0x200 = 10 bpc", MISC0 0x40)
    CHECK(stream_bpc(0x00000100u, 0x20000000u) == 8u);                     // what dp2e::stage_attributes writes (kPixelFormat8, kMisc0Rgb8)
    CHECK(stream_bpc(n48dp2::kPixelFormat8, n48dp2::kMisc0Rgb8) == 8u);
    CHECK(stream_bpc(0x00000000u, 0x00000000u) == 6u && stream_bpc(0x00000300u, 0x60000000u) == 12u && stream_bpc(0x00000400u, 0x80000000u) == 16u);
    CHECK(stream_bpc(0x00000200u, 0x41abcdefu) == 10u);                    // MISC0's other bits and the colorimetry fields below it do not matter
    CHECK(stream_bpc(0xfffe0200u & ~kFmtKnown | 0x200u, 0x40000000u) == 10u);   // bits outside the known fields do not matter
    CHECK(stream_bpc(0x00000200u, 0x20000000u) == kUnknown);               // MISC0 names another depth
    CHECK(stream_bpc(0x00010200u, 0x40000000u) == kUnknown);               // compressed
    CHECK(stream_bpc(0x00000210u, 0x40000000u) == kUnknown && stream_bpc(0x00000220u, 0x40000000u) == kUnknown);   // not RGB
    CHECK(stream_bpc(0x00000201u, 0x40000000u) == kUnknown);               // another encoding type
    CHECK(stream_bpc(0x00000500u, 0xa0000000u) == kUnknown && stream_bpc(0x00000700u, 0xe0000000u) == kUnknown);   // depth codes nobody defines
    CHECK(stream_bpc(0xffffffffu, 0x40000000u) == kUnknown && stream_bpc(0x00000200u, 0xffffffffu) == kUnknown);
    for (uint32_t bpc : { 6u, 8u, 10u, 12u, 16u }) CHECK(bpc_of_code(code_of_bpc(bpc)) == bpc);
    CHECK(code_of_bpc(9u) > 4u && code_of_bpc(0u) > 4u && bpc_of_code(5u) == 0u);
    // ---- what the link carries ----
    CHECK(link_max_khz(540000u, 4u, 8u) == 720000u && link_max_khz(540000u, 4u, 8u) == n48dp2r::link_max_khz(540000u, 4u));   // the rule of before IS the 8 bpc rule
    CHECK(link_max_khz(540000u, 4u, 10u) == 576000u);                      // HBR2 x 4 at 10 bpc: 17.28 Gbit/s / 30
    CHECK(link_max_khz(810000u, 4u, 10u) == 864000u && link_max_khz(270000u, 4u, 10u) == 288000u && link_max_khz(540000u, 2u, 10u) == 288000u);
    CHECK(link_max_khz(540000u, 4u, 0u) == 0u);
    for (uint32_t link : { 162000u, 270000u, 540000u, 810000u }) for (uint32_t lanes : { 1u, 2u, 4u })
        CHECK(link_max_khz(link, lanes, 8u) == n48dp2r::link_max_khz(link, lanes) && link_max_khz(link, lanes, 10u) < link_max_khz(link, lanes, 8u) && link_max_khz(link, lanes, 6u) > link_max_khz(link, lanes, 8u));
    // ---- the report of 4 Dec 2026: LG 2560 x 1440, firmware 120 Hz at 10 bpc on HBR2 x 4; list 119.997 / 143.973 / 59.950 / 99.946 Hz ----
    const uint32_t k120 = 497750u, k144 = 604250u, k60 = 241500u, k100 = 410500u;
    CHECK(row_bpc(k120, 540000u, 4u, 10u, true) == 10u && row_bpc(k100, 540000u, 4u, 10u, true) == 10u && row_bpc(k60, 540000u, 4u, 10u, true) == 10u);
    CHECK(row_bpc(k144, 540000u, 4u, 10u, true) == 8u);                    // 18.1 Gbit/s at 30 bpp does not fit 17.28: 8 bpc (14.5 Gbit/s)
    CHECK(row_bpc(k144, 540000u, 4u, 10u, false) == kNotListed);           // NVRAM navi48-mainnodepth=1
    CHECK(row_bpc(k144, 810000u, 4u, 10u, true) == 10u);                   // on HBR3 nothing changes
    CHECK(row_bpc(k144, 540000u, 4u, 8u, true) == 8u && row_bpc(k144, 540000u, 4u, 8u, false) == 8u);   // a firmware stream at 8 bpc: as before
    CHECK(row_bpc(k144, 540000u, 4u, 12u, true) == 8u && row_bpc(k120, 540000u, 4u, 12u, true) == 8u && row_bpc(k60, 540000u, 4u, 12u, true) == 12u);
    CHECK(row_bpc(k144, 540000u, 4u, 6u, true) == 6u);                     // never raised
    CHECK(row_bpc(k144, 540000u, 4u, kUnknown, true) == kUnknown && row_bpc(k144, 540000u, 4u, kUnknown, false) == kUnknown);   // not understood: listed by the 24 bpp rule, depth untouched
    CHECK(row_bpc(730000u, 540000u, 4u, kUnknown, true) == kNotListed && row_bpc(730000u, 540000u, 4u, 10u, true) == kNotListed && row_bpc(730000u, 540000u, 4u, 8u, true) == kNotListed);
    CHECK(row_bpc(576000u, 540000u, 4u, 10u, true) == 10u && row_bpc(576010u, 540000u, 4u, 10u, true) == 8u && row_bpc(720000u, 540000u, 4u, 10u, true) == 8u && row_bpc(720010u, 540000u, 4u, 10u, true) == kNotListed);
    // the firmware's own mode must fit at its depth, or the rule is not this link's (the caller falls back to kUnknown)
    CHECK(row_bpc(k120, 540000u, 4u, 10u, false) == 10u && row_bpc(k144, 540000u, 4u, 10u, false) != 10u);
    // this Mac's GB-2717FF alone (1920 x 1080 at 165 Hz, about 400 MHz): every rate at the firmware's depth, whatever it is
    for (uint32_t fw : { 8u, 10u }) for (uint32_t khz : { 148500u, 297000u, 325080u, 399900u }) CHECK(row_bpc(khz, 540000u, 4u, fw, true) == fw);
    // never a depth above the firmware's, never one that does not fit
    for (uint32_t fw : { 6u, 8u, 10u, 12u, 16u }) for (uint32_t link : { 270000u, 540000u, 810000u }) for (uint32_t lanes : { 2u, 4u }) for (uint32_t khz = 100000u; khz <= 1200000u; khz += 12500u)
        for (int lower = 0; lower < 2; ++lower) {
            const uint32_t r = row_bpc(khz, link, lanes, fw, lower != 0);
            if (r == kNotListed) { CHECK(khz > link_max_khz(link, lanes, (lower && fw > 8u) ? 8u : fw)); continue; }
            CHECK(r == fw || (lower && r == 8u && fw > 8u));
            CHECK(khz <= link_max_khz(link, lanes, r));
            CHECK(r == fw ? true : khz > link_max_khz(link, lanes, fw));
        }

    // ---- the depth steps in REAL plans (the builder's, pipe 0) ----
    n48dp2r::Table tb{}; n48dp2r::fixed_table(tb);
    unsigned plans = 0;
    for (uint32_t dig = 0; dig < 3u; ++dig) for (uint32_t m = 2; m <= 4; ++m) for (uint32_t f = 2; f <= 4; ++f) {
        if (m == f) continue;
        if (n48dp2r::build(tb, m, f, 720000000u, 540000u, nullptr, dig, scratch, a, nullptr, 0u, 0u, 4u) != n48dp2r::Why::Ok) { CHECK(false); continue; }
        ++plans;
        b = a;
        CHECK(depth_steps(b, dig, 8u));
        CHECK(b.count == a.count + 3u && b.mode == a.mode && b.from == a.from && b.pix_khz == a.pix_khz && b.vid_m == a.vid_m);
        const n48dp2::Regs R = n48dp2::regs(dig);
        unsigned at = b.count;
        for (unsigned i = 0; i < b.count; ++i) if (b.steps[i].op.what && !std::strcmp(b.steps[i].op.what, "dp component depth")) { at = i; break; }
        CHECK(at + 2u < b.count);
        if (at + 2u >= b.count) continue;
        // everything else is the builder's plan, in its order
        bool rest = true;
        for (unsigned i = 0; i < at; ++i) rest = rest && same(b, i, a, i);
        for (unsigned i = at; i < a.count; ++i) rest = rest && same(b, i + 3u, a, i);
        CHECK(rest);
        const auto &s0 = b.steps[at].op, &s1 = b.steps[at + 1u].op, &s2 = b.steps[at + 2u].op;
        CHECK(s0.op == ModeSet::Op::Update && s0.seg == 2u && s0.dword == R.kPixelFormat && s0.mask == 0x700u && s0.value == 0x100u);
        CHECK(s1.op == ModeSet::Op::Update && s1.seg == 2u && s1.dword == R.kMsaColorimetry && s1.mask == 0xe0000000u && s1.value == 0x20000000u);
        CHECK(s2.op == ModeSet::Op::Update && s2.seg == 2u && s2.dword == R.kPixelFormatDb && s2.mask == 1u && s2.value == 1u);
        CHECK((s0.value & n48dp2::kPixelFormat8) == n48dp2::kPixelFormat8 && s1.value == n48dp2::kMisc0Rgb8);      // the values the second display's proven bring-up writes
        CHECK(n48dp2r::enc_step(s0, dig) && n48dp2r::enc_step(s1, dig) && n48dp2r::enc_step(s2, dig));              // this connector's encoder block, nothing else
        for (uint32_t other = 0; other < 3u; ++other) if (other != dig) CHECK(!n48dp2r::enc_step(s0, other));
        // placed while the stream is off: after the first "stream off", before the first "stream on", right before the MSA
        unsigned off = b.count, on = b.count;
        for (unsigned i = 0; i < b.count; ++i) {
            const auto &s = b.steps[i].op;
            if (s.op != ModeSet::Op::Update || s.seg != 2u || s.dword != R.kVidStream || !(s.mask & 1u)) continue;
            if (!(s.value & 1u) && off == b.count) off = i;
            if ((s.value & 1u) && on == b.count) on = i;
        }
        CHECK(off < at && at + 2u < on);
        CHECK(b.steps[at + 3u].op.dword == R.kMsa1 && b.steps[at + 3u].op.op == ModeSet::Op::Write);
        // a second time: refused (the plan already writes the depth), and the plan is untouched
        c = b; CHECK(!depth_steps(c, dig, 10u) && c.count == b.count);
        // refusals
        c = a; CHECK(!depth_steps(c, dig, 9u) && !depth_steps(c, dig, 0u) && !depth_steps(c, 3u, 8u) && c.count == a.count);
        c = a; { unsigned n = 0; for (unsigned i = 0; i < c.count; ++i) { if (c.steps[i].op.op == ModeSet::Op::Write && c.steps[i].op.seg == 2u && c.steps[i].op.dword == R.kMsa1) continue; c.steps[n++] = c.steps[i]; } c.count = n; }
        CHECK(!depth_steps(c, dig, 8u));                                   // no MSA write: no place
        c = a; c.count = n48dp2r::kMaxSteps - 2u; CHECK(!depth_steps(c, dig, 8u));      // no room
        if (dig != 1u) { c = a; CHECK(!depth_steps(c, dig == 0u ? 2u : 0u, 8u)); }    // a plan of another connector: its stream steps are not found
        // on a register file: 10 bpc -> the plan at 8 bpc -> a plan at 10 bpc again; the other bits of both registers stay
        std::map<uint32_t, uint32_t> reg;
        const uint32_t aFmt = n48dp2r::kSeg2 + R.kPixelFormat, aCol = n48dp2r::kSeg2 + R.kMsaColorimetry, aDb = n48dp2r::kSeg2 + R.kPixelFormatDb;
        reg[aFmt] = 0x00000200u; reg[aCol] = 0x40123456u; reg[aDb] = 0u;
        CHECK(stream_bpc(reg[aFmt], reg[aCol]) == 10u);
        run(b, reg);
        CHECK(reg[aFmt] == 0x00000100u && reg[aCol] == 0x20123456u && (reg[aDb] & 1u) && stream_bpc(reg[aFmt], reg[aCol]) == 8u);
        c = a; CHECK(depth_steps(c, dig, 10u));
        reg[aDb] = 0u; run(c, reg);
        CHECK(reg[aFmt] == 0x00000200u && reg[aCol] == 0x40123456u && (reg[aDb] & 1u) && stream_bpc(reg[aFmt], reg[aCol]) == 10u);
        // the builder's own plan never writes the three registers (so a table without mixed depths leaves the stream's depth alone)
        for (unsigned i = 0; i < a.count; ++i) { const auto &s = a.steps[i].op; if (s.op == ModeSet::Op::Delay || s.seg != 2u) continue; CHECK(s.dword != R.kPixelFormat && s.dword != R.kMsaColorimetry && s.dword != R.kPixelFormatDb); }
    }
    CHECK(plans == 18u);

    // ---- the glue (source order) ----
    if (argc > 1) {
        const std::string src = argv[1];
        const std::string mr = slurp(src + "/dcn/navi48_main_rate.inc"), nb = n48test::source_with_parts(src + "/Navi48Bringup.cpp"), dcn = n48test::source_with_parts(src + "/dcn/navi48_dcn.cpp");
        CHECK(!mr.empty() && !nb.empty() && !dcn.empty());
        auto at = [&](const std::string &s, const char *t, size_t from = 0) { return s.find(t, from); };
        const size_t np = std::string::npos;
        // the list: the depth rule replaced the 24 bpp line, after the link is known and before the rows are made
        const size_t init = at(mr, "uint32_t mainRatesInit("), link = at(mr, "gMain.linkKhz = link;", init), fw = at(mr, "uint32_t fwBpc = n48maindepth::stream_bpc(fmt0, col0);", init);
        const size_t guard = at(mr, "n48maindepth::row_bpc(base.pixelClockKHz, link, lanes, fwBpc, false) != fwBpc) fwBpc = n48maindepth::kUnknown;", init);
        const size_t row = at(mr, "n48maindepth::row_bpc(md.t.pixelClockKHz, link, lanes, fwBpc, lower);", init), call = at(mr, "main_call(*q, *r)", init), keep = at(mr, "memcpy(gMain.bpc, bpcOf, sizeof(gMain.bpc));", init);
        CHECK(init != np && link != np && fw != np && guard != np && row != np && call != np && keep != np);
        CHECK(link < fw && fw < guard && guard < row && row < call && call < keep);
        CHECK(at(mr, "if (md.t.pixelClockKHz > n48dp2r::link_max_khz(link, lanes)) continue;") == np);      // the old line is gone
        // the change: depth steps after both plans exist, before the allow-list judges them and before anything is written.
        // They run when the rows differ in depth, and also when the depth was taken over across a sleep (s3Depth).
        const size_t set = at(mr, "void mainRateSet("), bld = at(mr, "const n48dp2r::Why whyBack", set), dep = at(mr, "if ((gMain.depthMixed || gMain.s3Depth) && !(", set), allow = at(mr, "out->stage = 53;", set), exec = at(mr, "rate_execute(x, w->plan, 54)", set);
        CHECK(set != np && bld != np && dep != np && allow != np && exec != np && set < bld && bld < dep && dep < allow && allow < exec);
        CHECK(at(mr, "n48maindepth::depth_steps(w->plan, kMainConn, gMain.bpc[mode]) && n48maindepth::depth_steps(w->back, kMainConn, gMain.bpc[from])", dep) < allow);
        // the switch is set before the list is built
        const size_t sw = at(nb, "n48dcn::mainRatesSetLower(nb_nvram_u32(\"navi48-mainnodepth\") != 1u);"), mi = at(nb, "n48dcn::mainRatesInit(ed, n)");
        CHECK(sw != np && mi != np && sw < mi);
        CHECK(at(dcn, "#include \"navi48_main_depth_pure.h\"") != np && at(dcn, "#include \"navi48_main_depth_pure.h\"") < at(dcn, "#include \"navi48_main_rate.inc\""));
    }
    std::printf("g3 main depth: %d checks, %d failed (%u plans)\n", checks, bad, plans);
    return bad != 0;
}
