// 0.1.5 (global monitor modes, step 2a): the DP2 rate plan builder with the PIPE as a parameter (dcn/navi48_dp2_rate_pure.h).
// Proven: (1) pipe 1 (every name without _p, and build() without the new arguments) is the 0.1.3 header bit for bit: fields, owned masks,
// twins, and every plan of the fixed table step by step; (2) a pipe-0 plan is built for the same changes and never names a pipe-1 OTG / HUBP /
// VTG register, and its model fields are exactly the pipe-1 fields moved by one OTG / HUBP stride.
#include <cstdio>
#include <cstring>
#include "/tmp/n44t/rate_pure_old.h"
#include "navi48_dp2_rate_pure.h"
static int checks = 0, bad = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; if (bad < 40) std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
static ModeSet::Plan s1, s2; static n48dp2r::Plan a; static n48dp2r_old::Plan b; static n48dp2r::Plan c;
static bool in_pipe1(uint32_t r) { return (r >= 0x5060u && r < 0x50e0u) || (r >= 0x3c00u - 0xdcu && r < 0x3d00u - 0xdcu) || r == 0x39f1u; }
int main() {
    using namespace n48dp2r;
    for (unsigned i = 0; i < kFields; ++i) {
        const auto x = field(i); const auto y = n48dp2r_old::field(i);
        CHECK(x.reg == y.reg && x.mask == y.mask && x.shift == y.shift && x.write_zero == y.write_zero);
        const auto z = field_p(0, i);
        CHECK(z.mask == x.mask && z.shift == x.shift && z.write_zero == x.write_zero);
        CHECK(z.reg != 0u && z.reg != x.reg);
        CHECK(z.reg == x.reg - kHubpStride || z.reg == x.reg - kOtgStride || (x.reg == kVtg1 && z.reg == vtg(0)));
        CHECK(!in_pipe1(z.reg));
    }
    for (uint32_t r = 0x3000u; r < 0x6000u; ++r) { CHECK(twin(r) == n48dp2r_old::twin(r)); if (owned(r) != n48dp2r_old::owned(r)) CHECK(false); }
    CHECK(twin_p(3u, 0x3c10u) == 0u);
    Table tb{}; fixed_table(tb);
    n48dp2r_old::Table to{}; n48dp2r_old::fixed_table(to);
    CHECK(tb.n == to.n && tb.n >= 4u);
    unsigned plans = 0, p0 = 0;
    for (uint32_t m = 2; m <= 4; ++m) for (uint32_t f = 1; f <= 4; ++f) {
        if (m == f) continue;
        const Why w = build(tb, m, f, 720000000u, 540000u, nullptr, 2u, s1, a);
        const n48dp2r_old::Why wo = n48dp2r_old::build(to, m, f, 720000000u, 540000u, nullptr, 2u, s2, b);
        CHECK((uint32_t)w == (uint32_t)wo);
        if (w != Why::Ok) continue;
        ++plans;
        CHECK(a.count == b.count && a.mode == b.mode && a.from == b.from && a.pix_khz == b.pix_khz && a.vid_m == b.vid_m && a.dto_phase == b.dto_phase);
        for (unsigned i = 0; i < a.count && i < b.count; ++i) {
            const auto &x = a.steps[i]; const auto &y = b.steps[i];
            if (!(x.op.op == y.op.op && x.op.seg == y.op.seg && x.op.dword == y.op.dword && x.op.mask == y.op.mask && x.op.value == y.op.value &&
                  x.op.arg == y.op.arg && x.write_zero == y.write_zero)) { CHECK(false); break; }
        }
        // pipe 0, same change
        const Why w0 = build(tb, m, f, 720000000u, 540000u, nullptr, 0u, s1, c, nullptr, 0u, 0u, 4u);
        CHECK(w0 == Why::Ok);
        if (w0 != Why::Ok) continue;
        ++p0;
        unsigned fieldSteps = 0;
        for (unsigned i = 0; i < c.count; ++i) {
            const auto &s = c.steps[i].op;
            if (s.op == ModeSet::Op::Delay) continue;
            const uint32_t r = address(s);
            CHECK(!in_pipe1(r));
            if (s.what && !std::strcmp(s.what, "model field")) ++fieldSteps;
        }
        CHECK(fieldSteps == kFields);
    }
    CHECK(plans >= 6u); CHECK(p0 == plans);
    // lanes: a 2-lane link refuses what 4 lanes carry
    CHECK(build(tb, 4u, 2u, 720000000u, 270000u, nullptr, 2u, s1, c, nullptr, 0u, 0u, 2u) == Why::Clock);
    CHECK(build(tb, 4u, 2u, 720000000u, 540000u, nullptr, 2u, s1, c, nullptr, 0u, 2u, 4u) == Why::Mode);   // pipe 2: not a pipe this engine drives
    std::printf("g1 pipe parameter: %d checks, %d failed (%u pipe-1 plans identical to 0.1.3, %u pipe-0 plans)\n", checks, bad, plans, p0);
    return bad != 0;
}
