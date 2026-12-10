// Host test of dcn/navi48_engine_view_pure.h: the 4K engine's view (connector exchange 1 <-> p composed with pipe exchange 0 <-> 1).
#include <cstdio>
#include <cstdint>
#include "dcn/navi48_engine_view_pure.h"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)
constexpr uint32_t S1 = 0xc0u, S2 = 0x34c0u, S3 = 0x9000u;     // this card's segment bases

int main() {
    using namespace n48view;
    const View off{};
    const View v = second_display(2u, 2u, S1, S2, S3);          // the 4K on connector 2 (regular board), pipe 1

    // 1. Off: the identity.
    CHECK(hw_addr(off, S2 + 0x1b43u) == S2 + 0x1b43u && hw_word(off, S2 + 0x21b7u, 0u) == 0u && engine_word(off, S2 + 0x21b7u, 1u) == 1u);

    // 2. Pipe registers go to pipe 1, connector registers to connector 2.
    CHECK(hw_addr(v, S2 + 0x1b43u) == S2 + 0x1bc3u);            // OTG0_OTG_CONTROL -> OTG1
    CHECK(hw_addr(v, S2 + 0x5f4u) == S2 + 0x6d0u);              // HUBP0 -> HUBP1_DCHUBP_CNTL
    CHECK(hw_addr(v, S2 + 0x888u) == S2 + 0x888u);              // HUBP3 stays (the ODM partner)
    CHECK(hw_addr(v, S3 + 0x2u) == S3 + 0x17u);                 // MPCC0_OPP_ID -> MPCC1
    CHECK(hw_addr(v, S1 + 0x81u) == S1 + 0x85u);                // DP_DTO0_PHASE -> DP_DTO1
    CHECK(hw_addr(v, S2 + 0x21b7u) == S2 + 0x21b7u + 0x124u);   // DIG1_DIG_FE_CNTL -> DIG2
    CHECK(hw_addr(v, S2 + 0x16ceu) == S2 + 0x16ceu + 0x1cu);    // AUX1 -> AUX2
    CHECK(hw_addr(v, S1 + 0xa1u) == S1 + 0xa2u);                // SYMCLKB_CLOCK_ENABLE -> SYMCLKC
    // Stage 4: the engine's own registers outside the plans. The pipe-1 cursor addresses are the ones the second display's own
    // cursor code (dcn/navi48_dp2_cursor.inc) already programs: CURSOR0_1 0x755, CM_CUR1 0xe5c.
    CHECK(hw_addr(v, S2 + 0x679u) == S2 + 0x755u && hw_addr(v, S2 + 0x680u) == S2 + 0x75cu);
    CHECK(hw_addr(v, S2 + 0xcf1u) == S2 + 0xe5cu && hw_addr(v, S2 + 0x90du) == S2 + 0x90du);   // HUBP3's cursor stays
    CHECK(hw_addr(v, S2 + 0x1b4du) == S2 + 0x1bcdu && hw_addr(v, S2 + 0x1b9eu) == S2 + 0x1c1eu); // OTG0 counter / status -> OTG1
    CHECK(hw_addr(v, S2 + 0x1c4du) == S2 + 0x1c4du);            // OTG2 (HDMI) is not the engine's to move

    // 3. The front end's source: the engine writes and reads OTG0, the hardware holds OTG1.
    CHECK(hw_word(v, S2 + 0x21b7u, 0x00000100u) == 0x00000101u);
    CHECK(engine_word(v, S2 + 0x21b7u, 0x00000101u) == 0x00000100u);
    CHECK(engine_word(v, S2 + 0x21b7u, 0x00000102u) == 0x00000102u);   // OTG2 is not ours: kept
    // The back end's front-end select (one bit per front end): the engine's FE1 is the hardware's FE2.
    CHECK(hw_word(v, S2 + 0x21e0u, 0x00000200u) == 0x00000400u);
    // Plan values that name pipes.
    CHECK(hw_word(v, S2 + 0x1acbu, 0x00300001u) == 0x00310001u);       // ODM segments OPP0 + OPP3 -> OPP1 + OPP3
    CHECK(hw_word(v, S2 + 0x888u, 0x00000000u) == 0x00000010u);        // HUBP3's VTG_SEL: OTG0 -> OTG1
    CHECK(hw_word(v, S1 + 0xa8u, 0x00000201u) == 0x00000208u);         // DPPCLK_CTRL: pipe 0 + 3 enables -> pipe 1 + 3
    CHECK(hw_word(v, S1 + 0x68u, 0x00000004u) == 0x00000020u);         // DTBCLK_P0 -> P1
    // All-ones (no device) is never rewritten.
    CHECK(engine_word(v, S2 + 0x21b7u, 0xffffffffu) == 0xffffffffu);

    // 4. The view is its own inverse over the whole display window: every address, and every word through write-then-read.
    unsigned moved = 0;
    for (uint32_t a = S1; a < S2 + 0x2c00u; ++a) {
        const uint32_t h = hw_addr(v, a);
        CHECK(hw_addr(v, h) == a);
        if (h != a) ++moved;
    }
    for (uint32_t a = S3; a < S3 + 0x400u; ++a) CHECK(hw_addr(v, hw_addr(v, a)) == a);
    static const uint32_t words[] = {0u, 1u, 0x10u, 0x100u, 0x201u, 0x00300001u, 0x12345678u, 0x7fffffffu, 0x0e000400u};
    for (uint32_t a = S1; a < S2 + 0x2c00u; a += 1u)
        for (uint32_t w : words) CHECK(engine_word(v, a, hw_word(v, a, w)) == w);
    for (unsigned i = 0; i < n48ps::kPairCount; ++i) {
        const auto &p = n48ps::kPairs[i];
        const uint32_t a = v.seg[p.seg] + p.a;
        for (uint32_t w : words) CHECK(engine_word(v, a, hw_word(v, a, w)) == w);
    }
    // Stage 5: the shared clock plan's pipe masks and per-pipe table through the view (pipes 0 and 1 change places; its own inverse).
    {
        n48view::View on{}; on.on = true; on.pipes = true; n48view::View off{};
        CHECK(n48view::pipe_mask(on, 9u) == 10u && n48view::pipe_mask(on, 11u) == 11u && n48view::pipe_mask(on, 15u) == 15u && n48view::pipe_mask(on, 4u) == 4u);
        CHECK(n48view::pipe_mask(on, 1u) == 2u && n48view::pipe_mask(on, 2u) == 1u && n48view::pipe_mask(off, 9u) == 9u);
        for (uint32_t m = 0; m < 16u; ++m) CHECK(n48view::pipe_mask(on, n48view::pipe_mask(on, m)) == m);
        uint32_t req[4] = { 705882u, 0u, 0u, 705882u };
        n48view::pipe_table(on, req);
        CHECK(req[0] == 0u && req[1] == 705882u && req[2] == 0u && req[3] == 705882u);      // the 4K's pipes 1 + 3 are raised, the main display's pipe 0 keeps its clock
        n48view::pipe_table(off, req);
        CHECK(req[1] == 705882u);
    }
    std::printf("%s (%u addresses of the display window moved)\n", fails ? "FAILED" : "engine view: ok", moved);
    return fails ? 1 : 0;
}
