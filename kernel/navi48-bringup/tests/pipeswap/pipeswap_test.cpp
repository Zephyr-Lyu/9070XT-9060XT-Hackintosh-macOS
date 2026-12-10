// Host test of dcn/navi48_pipeswap_pure.h: the pipe 0 <-> pipe 1 exchange of the 4K high-rate register plans (option 4, stage 1).
#include <cstdio>
#include <cstdint>
#include "dcn/navi48_pipeswap_pure.h"
namespace p160 {
#include "../../../dcn41/dcn41_dp160_modeset_profile.h"
}
namespace p144 {
#include "../../../dcn41/dcn41_dp144_modeset_profile.h"
}
namespace p120 {
#include "../../../dcn41/dcn41_dp120_modeset_profile.h"
}
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)
using n48ps::Row;
static bool same(const Row &a, const Row &b) { return a.seg == b.seg && a.off == b.off && a.mask == b.mask && a.value == b.value; }
static Row M(uint32_t seg, uint32_t off, uint32_t mask, uint32_t value) { return n48ps::map(Row{seg, off, mask, value}); }

// Every table of one plan: the exchange is its own inverse, and the rows it moves land on distinct addresses.
template <class Step, class Check, size_t NS, size_t NC, size_t NP, size_t NR>
static void plan(const char *name, const Step (&steps)[NS], const Check (&checks)[NC], const Check (&pairs)[NP], const Check (&snaps)[NR]) {
    unsigned moved = 0, total = 0;
    auto one = [&](uint32_t seg, uint32_t off, uint32_t mask, uint32_t value) {
        const Row r{seg, off, mask, value}, m = n48ps::map(r);
        CHECK(same(n48ps::map(m), r));
        if (!same(m, r)) ++moved;
        ++total;
    };
    for (const auto &s : steps) one(s.segment, s.offset, s.mask, s.value);
    for (const auto &c : checks) one(c.segment, c.offset, c.mask, c.value);
    for (const auto &c : pairs) one(c.segment, c.offset, c.mask, c.value);
    for (const auto &c : snaps) one(c.segment, c.offset, c.mask, c.value);
    std::printf("%s: %u of %u rows exchanged\n", name, moved, total);
    CHECK(moved > 200u && moved < total);
}

int main() {
    // 1. Every row of the three plans.
    plan("160", p160::dcn41_dp_ms_steps, p160::dcn41_dp_ms_checks, p160::dcn41_dp_ms_pair_checks, p160::dcn41_dp_ms_snapshot_regs);
    plan("144", p144::dcn41_dp_ms_steps, p144::dcn41_dp_ms_checks, p144::dcn41_dp_ms_pair_checks, p144::dcn41_dp_ms_snapshot_regs);
    plan("120", p120::dcn41_dp_ms_steps, p120::dcn41_dp_ms_checks, p120::dcn41_dp_ms_pair_checks, p120::dcn41_dp_ms_snapshot_regs);

    // 2. Addresses the driver already knows for pipe 1 (navi48_disp2.h / navi48_dp2_pure.h, written from AMD's header).
    CHECK(M(2, 0x530, 0x80000000u, 0).off == 0x531);           // VTG0 -> VTG1_CONTROL
    CHECK(M(2, 0x1acb, 0xffff0003u, 0xffff0000u).off == 0x1adb);  // ODM0 -> ODM1_OPTC_DATA_SOURCE_SELECT
    CHECK(M(2, 0x1b43, 1, 0).off == 0x1bc3);                    // OTG0 -> OTG1_OTG_CONTROL
    CHECK(M(2, 0x607, 0xffff, 0xeff).off == 0x6e3);             // HUBPREQ0 -> HUBPREQ1_DCSURF_SURFACE_PITCH
    CHECK(M(2, 0x5f4, 0x2, 0x2).off == 0x6d0);                  // HUBP0 -> HUBP1_DCHUBP_CNTL
    CHECK(M(2, 0x5f5, 1, 1).off == 0x6d1);                      // HUBP0 -> HUBP1_HUBP_CLK_CNTL (the pipe-1 variant's row)
    CHECK(M(2, 0x4bb, 0x1f, 7).off == 0x4bc);                   // DET0 -> DET1
    CHECK(M(3, 0x2, 0xf, 0).off == 0x17);                       // MPCC0 -> MPCC1_MPCC_OPP_ID
    CHECK(M(3, 0x2f3, ~0u, 0).off == 0x2f7);                    // MPC_OUT1_DENORM_CONTROL (0x92f7 absolute)
    CHECK(M(3, 0x30b, ~0u, 0).off == 0x318);                    // MPC_OUT1_CSC_MODE (0x9318 absolute)
    CHECK(M(1, 0x80, 0x1010, 0x1010).off == 0x84);              // OTG1_PIXEL_RATE_CNTL
    CHECK(M(1, 0x81, ~0u, 0).off == 0x85 && M(1, 0x82, ~0u, 0).off == 0x86);   // DP_DTO1 phase / modulo (kDtoPhase / kDtoModulo for OTG 1)
    // Pipes 2 and 3 and global registers keep their addresses.
    CHECK(M(2, 0x888, 0x2, 0x2).off == 0x888);                  // HUBP3_DCHUBP_CNTL
    CHECK(M(2, 0x4be, 0x1f, 7).off == 0x4be);                   // DET3
    CHECK(M(2, 0x4ba, ~0u, 0).off == 0x4ba);                    // DCHUBBUB_COMPBUF_CTRL
    CHECK(M(3, 0x2b3, ~0u, 0).off == 0x2b3);                    // MPC_SOFT_RESET

    // 3. Values that name an instance.
    { const Row r = M(2, 0x1acb, ~0u, 0x00300001u); CHECK(r.value == 0x00310001u); }       // ODM segments OPP0 + OPP3 -> OPP1 + OPP3
    { const Row r = M(2, 0x1acb, 0x000f0000u, 0); CHECK(r.off == 0x1adb && r.value == 0x00010000u); }   // segment 0 = OPP0 -> OPP1
    { const Row r = M(2, 0x1ad1, ~0u, 0x41u); CHECK(r.off == 0x1ae1 && r.value == 0x44u); } // ODM memory: OPP0 + OPP3 -> OPP1 + OPP3
    { const Row r = M(3, 0x0, 0xf, 0); CHECK(r.off == 0x15 && r.value == 1u); }            // MPCC1_TOP_SEL = DPP1
    { const Row r = M(3, 0x1, 0xf, 0xf); CHECK(r.off == 0x16 && r.value == 0xfu); }        // BOT_SEL none stays none
    { const Row r = M(3, 0x41, 0xf, 3); CHECK(r.off == 0x41 && r.value == 3u); }           // MPCC3_OPP_ID = OPP3 stays
    { const Row r = M(3, 0x2f2, 0x007ffb0fu, 0x100u); CHECK(r.off == 0x2f6 && r.value == 0x101u); }   // MPC_OUT1 mux = MPCC1
    { const Row r = M(3, 0x2fe, 0x007ffb0fu, 0x103u); CHECK(r.off == 0x2fe && r.value == 0x103u); }   // MPC_OUT3 mux = MPCC3 stays
    { const Row r = M(2, 0x1a64, ~0u, 0x01u); CHECK(r.off == 0x1a65 && r.value == 0x11u); } // DSCRM1: DSC1 -> OPP1
    { const Row r = M(2, 0x1a67, ~0u, 0x31u); CHECK(r.off == 0x1a67 && r.value == 0x31u); } // DSCRM3: DSC3 -> OPP3 stays
    { const Row r = M(2, 0x888, 0x10f1u, 0x0u); CHECK(r.off == 0x888 && r.value == 0x10u); } // HUBP3's VTG_SEL: OTG0 -> OTG1
    { const Row r = M(2, 0x5f4, 0x10f1u, 0x1u); CHECK(r.off == 0x6d0 && r.value == 0x11u); } // HUBP1's VTG_SEL = OTG1
    { const Row r = M(2, 0x1b90, 0x0e000400u, 0); CHECK(r.off == 0x1c10 && r.value == 0x02000000u); }   // OTG1's lock select = OTG1
    { const Row r = M(2, 0x1c90, 0x0e000000u, 0x04000000u); CHECK(r.off == 0x1c90 && r.value == 0x04000000u); } // OTG2 keeps select 2
    // A value outside the row's mask is not touched.
    { const Row r = M(2, 0x888, 0x00001000u, 0x0u); CHECK(r.value == 0u); }

    // 4. Shared registers: the instance's fields move, mask with value.
    { const Row r = M(1, 0x6f, 0x1e, 0x2); CHECK(r.off == 0x6f && r.mask == 0x3c0u && r.value == 0x40u); }   // OTG1_PIXEL_RATE_DIVK2 (kDpDto1IntMask)
    { const Row r = M(1, 0x68, 0x7, 0x4); CHECK(r.mask == 0x38u && r.value == 0x20u); }    // DTBCLK_P1 source + enable (kDtbclkP1SrcMask | kDtbclkP1En)
    { const Row r = M(1, 0x69, 0x1, 0x1); CHECK(r.mask == 0x2u && r.value == 0x2u); }      // DTBCLK_P1_GATE_DISABLE (kGate5Bit)
    { const Row r = M(1, 0xa8, 0x1, 0x1); CHECK(r.mask == 0x8u && r.value == 0x8u); }      // DPPCLK1_EN
    { const Row r = M(1, 0xa8, 0x200, 0x200); CHECK(r.mask == 0x200u && r.value == 0x200u); } // DPPCLK3_EN stays
    { const Row r = M(1, 0xa7, 0x9, 0x9); CHECK(r.mask == 0xau && r.value == 0xau); }      // DSCCLK0 + 3 -> DSCCLK1 + 3
    { const Row r = M(2, 0x5a, 0x00300300u, 0x00300300u); CHECK(r.mask == 0x00c00c00u && r.value == 0x00c00c00u); }  // SYMCLK32 SE1 / LE1 (kGate3Bits)

    // 5. The absolute form (this card's segment bases) agrees with the row form, and is its own inverse.
    const uint32_t bases[] = {0x12u, 0xc0u, 0x34c0u, 0x9000u};
    CHECK(n48ps::map_absolute(0x34c0u + 0x1b43u, bases, 4) == 0x34c0u + 0x1bc3u);
    CHECK(n48ps::map_absolute(0x9000u + 0x2u, bases, 4) == 0x9000u + 0x17u);
    CHECK(n48ps::map_absolute(0xc0u + 0x81u, bases, 4) == 0xc0u + 0x85u);
    CHECK(n48ps::map_absolute(0x34c0u + 0x888u, bases, 4) == 0x34c0u + 0x888u);
    for (unsigned i = 0; i < n48ps::kPairCount; ++i) {
        const auto &p = n48ps::kPairs[i];
        const uint32_t a = bases[p.seg] + p.a;
        CHECK(n48ps::map_absolute(n48ps::map_absolute(a, bases, 4), bases, 4) == a);
        CHECK(n48ps::map_absolute(a, bases, 4) == bases[p.seg] + p.b);
    }
    std::printf("%s (%u pairs, %u shared fields)\n", fails ? "FAILED" : "pipeswap: ok", n48ps::kPairCount, n48ps::kSharedCount);
    return fails ? 1 : 0;
}
