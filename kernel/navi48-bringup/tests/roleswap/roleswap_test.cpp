// Host test of dcn/navi48_roleswap_pure.h: the DIG2 cold-light plan derived through the connector exchange, and the role-swap decision.
#include <cstdio>
#include <cstring>
#include "dcn/navi48_coldplan_table.h"
#include "dcn/navi48_roleswap_pure.h"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)
using n48coldplan::Step;
constexpr uint32_t kSeg1 = 0xc0u, kSeg2 = 0x34c0u;      // this card's DCN segment bases (amd/n48_portswap_pure.h)
static bool same(const Step &a, const Step &b) { return a.op == b.op && a.seg == b.seg && a.off == b.off && a.mask == b.mask && a.value == b.value && a.arg == b.arg; }
int main() {
    // 1. The exchange with p = 0 turns the DIG1 plan into the RECORDED DIG0 plan, every step.
    unsigned differ = 0;
    for (uint32_t i = 0; i < n48coldplan::kSteps; ++i) {
        const Step m = n48swap::move_step(n48coldplan::kPipe0Dig1[i], 0u, kSeg1, kSeg2);
        if (!same(m, n48coldplan::kPipe0Dig0[i])) {
            if (differ++ < 8) std::printf("step %u: moved %c %u 0x%04x 0x%08x 0x%08x, recorded %c %u 0x%04x 0x%08x 0x%08x (%s)\n", i, m.op, m.seg, m.off, m.mask, m.value,
                n48coldplan::kPipe0Dig0[i].op, n48coldplan::kPipe0Dig0[i].seg, n48coldplan::kPipe0Dig0[i].off, n48coldplan::kPipe0Dig0[i].mask, n48coldplan::kPipe0Dig0[i].value, n48coldplan::kPipe0Dig0[i].name);
        }
    }
    CHECK(differ == 0u);
    // 2. p = 1 changes nothing; p = 2 moves exactly the steps p = 0 moves, into connector 2's blocks.
    unsigned moved0 = 0, moved2 = 0, enc2 = 0;
    for (uint32_t i = 0; i < n48coldplan::kSteps; ++i) {
        const Step &e = n48coldplan::kPipe0Dig1[i];
        CHECK(same(n48swap::move_step(e, 1u, kSeg1, kSeg2), e));
        const Step a = n48swap::move_step(e, 0u, kSeg1, kSeg2), b = n48swap::move_step(e, 2u, kSeg1, kSeg2);
        if (!same(a, e)) ++moved0;
        if (!same(b, e)) ++moved2;
        CHECK(same(a, e) == same(b, e));
        // the encoder block of instance 1 (0x218c..0x22af) goes to instance 2 (0x22b0..0x23d3), never elsewhere
        if (e.seg == 2u && e.off >= 0x2068u + 0x124u && e.off < 0x2068u + 0x248u) { CHECK(b.off == e.off + 0x124u); ++enc2; }
        // an exchanged step is its own inverse
        CHECK(same(n48swap::move_step(b, 2u, kSeg1, kSeg2), e));
    }
    CHECK(moved0 > 20u && moved0 == moved2 && enc2 > 20u);
    // the back end's front-end select: DIG1 plan bit 9 (front end 1) -> bit 10 (front end 2), the hot-plug field left alone under a narrow mask
    { Step s{ 'U', 2, 0x21e0, 0x200u, 0x200u, 0, "" }; const Step m = n48swap::move_step(s, 2u, kSeg1, kSeg2); CHECK(m.off == 0x2304 && m.mask == 0x400u && m.value == 0x400u); }
    { Step s{ 'W', 2, 0x21e0, 0xffffffffu, 0x10000200u, 0, "" }; const Step m = n48swap::move_step(s, 2u, kSeg1, kSeg2); CHECK(m.value == 0x20000400u); }
    // 3. The decision.
    using n48swap::Why;
    const bool t12[3] = { false, false, true }, s12[3] = { false, true, true }, none[3] = { false, false, false }, two[3] = { true, false, true }, all[3] = { true, true, true };
    CHECK(n48swap::decide(true, true, false, false, 1u, true, t12, s12).why == Why::Go);
    CHECK(n48swap::decide(true, true, false, false, 1u, true, t12, s12).from == 1u && n48swap::decide(true, true, false, false, 1u, true, t12, s12).to == 2u);
    CHECK(n48swap::decide(false, true, false, false, 1u, true, t12, s12).why == Why::NotArmed);
    CHECK(n48swap::decide(true, false, false, false, 1u, true, t12, s12).why == Why::NoNative);
    CHECK(n48swap::decide(true, true, true, false, 1u, true, t12, s12).why == Why::HdmiMain);
    CHECK(n48swap::decide(true, true, false, true, 1u, true, t12, s12).why == Why::Irregular);
    CHECK(n48swap::decide(true, true, false, false, 1u, false, t12, s12).why == Why::LitQualified);
    CHECK(n48swap::decide(true, true, false, false, 1u, true, none, s12).why == Why::NoQualified);
    CHECK(n48swap::decide(true, true, false, false, 1u, true, t12, none).why == Why::NoQualified);      // EDID left over, nothing plugged
    CHECK(n48swap::decide(true, true, false, false, 1u, true, two, all).why == Why::TwoQualified);
    CHECK(n48swap::decide(true, true, false, false, 7u, true, t12, s12).why == Why::LitUnknown);
    CHECK(n48swap::decide(true, true, false, false, 0u, true, t12, s12).to == 2u);
    // 4. The idle pipes' HUBP_TTU_DISABLE: cleared in the role swap's run only. A wake from sleep keeps the word the power gating left
    //    (0x000f101b is HUBP1 in the wake that works, kernel 0.1.158; 0.1.159 wrote 0x000f001b there and the desktop did not come back).
    CHECK(n48swap::idle_hubp_cntl(false, 0x000f101bu) == 0x000f101bu);
    CHECK(n48swap::idle_hubp_cntl(false, 0x000f103bu) == 0x000f103bu);
    CHECK(n48swap::idle_hubp_cntl(true, 0x000f101bu) == 0x000f001bu);
    CHECK(n48swap::idle_hubp_cntl(true, 0x000f001bu) == 0x000f001bu);
    CHECK(n48swap::idle_hubp_cntl(true, 0xffffffffu) == 0xffffffffu);      // not readable: nothing is written
    std::printf("roleswap: %u steps checked, DIG1 -> DIG0 differences %u, steps the exchange moves %u%s\n", n48coldplan::kSteps, differ, moved0, fails ? "" : ": OK");
    return fails ? 1 : 0;
}
