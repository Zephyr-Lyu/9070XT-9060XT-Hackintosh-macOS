// Host test of amd/n48_idle_detail_pure.h (issue #37): the register list, the all / any record, the sampling and the text.
#include "../src/amd/n48_idle_detail_pure.h"
#include "../src/amd/n48_idlex_pure.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace n48idledet;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main()
{
    // The list: no register twice, nothing that changes by being read (CP_MES_HEADER_DUMP 0x280d, base 1), the word the driver knew is in it.
    std::vector<uint32_t> seen;
    bool stat2 = false, stat1 = false;
    for (const Reg *t : { kBits, kPcs }) for (uint32_t i = 0; i < (t == kBits ? kNumBits : kNumPcs); i++) {
        const uint32_t k = (uint32_t(t[i].bidx) << 16) | t[i].off;
        for (uint32_t x : seen) CHECK(x != k);
        seen.push_back(k);
        CHECK(t[i].bidx <= 1u && k != 0x1280du && t[i].name != nullptr && std::strlen(t[i].name) < 20u);
        stat2 |= k == 0x0e33u; stat1 |= k == n48idlex::kRegCpCpfBusyStat;
    }
    CHECK(stat1 && stat2 && kBits[1].off == 0x0e33u);      // shown() names CP_CPF_BUSY_STAT2 by its place

    // take(): every register once, in order.
    std::vector<uint32_t> asked;
    Sample s {};
    take(s, [&](uint32_t off, uint32_t b) { asked.push_back((b << 16) | off); return off + b; });
    CHECK(asked == seen && s.bits[1] == 0x0e33u && s.pcs[0] == 0x2814u);

    // The record: "all" is what never went away, "any" is what showed at least once; a moving counter is counted.
    Record r; clear(r);
    Sample a {}, b {};
    a.bits[1] = 0x40040000u; b.bits[1] = 0x40000000u; a.bits[9] = 0x100u; a.pcs[0] = 5u; b.pcs[0] = 6u; a.pcs[1] = b.pcs[1] = 9u;
    add(r, a); add(r, b); add(r, a);
    CHECK(r.n == 3u && r.all[1] == 0x40000000u && r.any[1] == 0x40040000u && r.all[9] == 0u && r.any[9] == 0x100u);
    CHECK(r.moved[0] == 2u && r.pc[0] == 5u && r.moved[1] == 0u);
    CHECK(!report_now(r, 0u)); add(r, b); CHECK(report_now(r, 0u) && !report_now(r, kMaxReports));
    clear(r); CHECK(r.n == 0u && r.any[1] == 0u && r.moved[0] == 0u && r.ticks == 0u);

    // Sampling: at once, then every 64th tick; one full interval of the state is 79 samples, not 5000.
    uint32_t taken = 0;
    for (uint32_t t = 0; t < n48idlex::kPokeStatsEveryTicks; t++) if (due(r)) { taken++; if (t < 64u) CHECK(t == 0u); }
    CHECK(taken == 79u);
    clear(r); CHECK(due(r) && !due(r));

    // The text: every piece fits a log line, nothing is lost with all words at their longest, and a 0 in CP_CPF_BUSY_STAT2 is still shown.
    std::vector<std::string> out;
    auto emit = [&](const char *t) { out.push_back(t); };
    Sample full; std::memset(&full, 0xff, sizeof(full));
    print(full, std::snprintf, emit);
    std::string all; for (auto &x : out) { CHECK(x.size() < kPiece && x.size() + 110u < 511u && !x.empty()); all += x; }
    for (uint32_t i = 0; i < kNumBits; i++) CHECK(all.find(std::string(" ") + kBits[i].name + "=0xffffffff") != std::string::npos);
    for (uint32_t i = 0; i < kNumPcs; i++) CHECK(all.find(std::string(" ") + kPcs[i].name + "=0xffffffff") != std::string::npos);
    Record big; std::memset(&big, 0xff, sizeof(big)); out.clear(); all.clear();
    print(big, std::snprintf, emit);
    for (auto &x : out) { CHECK(x.size() < kPiece); all += x; }
    for (uint32_t i = 0; i < kNumBits; i++) CHECK(all.find(std::string(" ") + kBits[i].name + "=0xffffffff/0xffffffff") != std::string::npos);
    for (uint32_t i = 0; i < kNumPcs; i++) CHECK(all.find(std::string(" ") + kPcs[i].name + "=0xffffffff(4294967295)") != std::string::npos);
    out.clear(); print(Sample {}, std::snprintf, emit);
    CHECK(out.size() == 1u && out[0] == " CPF_BUSY_STAT2=0 MES_PC=0 MEC_PC=0 GFX_PC0=0 GFX_PC1=0");
    out.clear(); clear(r); add(r, a); add(r, b); print(r, std::snprintf, emit);
    CHECK(out.size() == 1u && out[0] == " CPF_BUSY_STAT2=0x40000000/0x40040000 GRBM_STATUS3=0/0x100 MES_PC=0x6(1) MEC_PC=0x9(0) GFX_PC0=0(0) GFX_PC1=0(0)");

    std::printf(fails ? "idle_detail_test: %d FAILED\n" : "idle_detail_test: all passed\n", fails);
    return fails ? 1 : 0;
}
