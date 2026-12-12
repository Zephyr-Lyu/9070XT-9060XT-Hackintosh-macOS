// sysscale_test.cpp (0.1.167): the system memory applications may hold for the card follows the Mac's RAM
// (amd/native_s1c_pure.h gtt_cap_app_ram, amd/native_g2_pure.h sys_global_cap_ram).
// Build: c++ -std=c++17 -Isrc -Isrc/amd tests/sysscale_test.cpp -o /tmp/sysscale_test   (run from kernel/navi48-bringup)
#include "native_s1c_pure.h"
#include "native_g2_pure.h"
#include "source_text.h"
#include <cstdio>
#include <string>
using namespace n48native;
static unsigned long checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

int main() {
    const uint64_t G = 1ull << 30, M = 1ull << 20;
    // 32 GiB and more: exactly the limits of 0.1.166 (the machine they were chosen on). An unknown size, or the scaling switched off: the same.
    for (uint64_t ram : { 32 * G, 48 * G, 64 * G, 128 * G, 0ull }) {
        CHECK(s1c::gtt_cap_app_ram(ram) == s1c::kGttCapApp && g2::sys_global_cap_ram(ram) == g2::kSysGlobalCap);
        CHECK(s1c::gtt_cap_ram(false, ram) == s1c::gtt_cap(false) && s1c::gtt_cap_ram(true, ram) == s1c::gtt_cap(true) && s1c::gtt_max_bo_ram(false, ram) == s1c::kGttMaxBo);
    }
    // smaller machines: 3/16 of the RAM for one application, 5/16 for all of them
    CHECK(s1c::gtt_cap_app_ram(16 * G) == 3 * G && g2::sys_global_cap_ram(16 * G) == 5 * G);
    CHECK(s1c::gtt_cap_app_ram(24 * G) == 4608 * M && g2::sys_global_cap_ram(24 * G) == 7680 * M);
    CHECK(s1c::gtt_cap_app_ram(8 * G) == 1536 * M && g2::sys_global_cap_ram(8 * G) == 2560 * M);
    CHECK(s1c::gtt_cap_app_ram(4 * G) == 1 * G && g2::sys_global_cap_ram(4 * G) == 2 * G);                 // the lower bounds
    // never more than half the RAM in all on a machine that can run macOS with this card (8 GiB and up), and both figures grow with the RAM
    uint64_t prevA = 0, prevG = 0;
    for (uint64_t ram = 4 * G; ram <= 256 * G; ram += G) {
        const uint64_t a = s1c::gtt_cap_app_ram(ram), g = g2::sys_global_cap_ram(ram);
        CHECK(a >= prevA && g >= prevG && a < g && a >= s1c::kGttCapAppMin && a <= s1c::kGttCapApp && g >= g2::kSysGlobalCapMin && g <= g2::kSysGlobalCap);
        if (ram >= 8 * G) CHECK(g <= ram / 2 && a <= ram / 4);
        CHECK(s1c::gtt_max_bo_ram(false, ram) <= a && s1c::gtt_max_bo_ram(false, ram) <= s1c::kGttMaxBo && s1c::gtt_max_bo_ram(true, ram) == s1c::kGttMaxBo);
        prevA = a; prevG = g;
    }
    // WindowServer: its own cap, never the applications' figures, never refused by the total
    CHECK(s1c::gtt_cap_ram(true, 8 * G) == s1c::kGttCap && g2::sys_budget_ok_cap(true, true, 100 * G, G, 5 * G));
    // the total: what goes past the scaled cap is refused, what fits is not; one session = no cap
    CHECK(g2::sys_budget_ok_cap(true, false, 4 * G, G, g2::sys_global_cap_ram(16 * G)) && !g2::sys_budget_ok_cap(true, false, 4 * G, G + 1, g2::sys_global_cap_ram(16 * G)));
    CHECK(g2::sys_budget_ok_cap(false, false, 100 * G, G, 5 * G));
    CHECK(g2::sys_budget_ok_cap(true, false, 9 * G, G, g2::sys_global_cap_ram(32 * G)) == g2::sys_budget_ok(true, false, 9 * G, G) &&
          g2::sys_budget_ok_cap(true, false, 9 * G, G + 1, g2::sys_global_cap_ram(32 * G)) == g2::sys_budget_ok(true, false, 9 * G, G + 1));   // 32 GiB: the old rule, bit for bit

    // The driver really uses the scaled figures everywhere the fixed ones stood, and reads the RAM from the boot information only.
    const std::string s = n48test::source_with_parts("src/amd/native_s1c.cpp");
    CHECK(s.find("gtt_cap(s->ws)") == std::string::npos && s.find("n48native::g2::kSysGlobalCap >> 20") == std::string::npos);
    CHECK(s.find("n48native::g2::sys_budget_ok(multi") == std::string::npos && s.find("o->gtt_max_bo = kGttMaxBo;") == std::string::npos);
    CHECK(s.find("static inline uint64_t gtt_cap_now(const Session *s) { return gtt_cap_ram(s->ws, sys_ram()); }") != std::string::npos &&
          s.find("static inline uint64_t sys_cap_now() { return n48native::g2::sys_global_cap_ram(sys_ram()); }") != std::string::npos);
    CHECK(s.find("n48native::g2::sys_budget_ok_cap(multi, s->ws, gSysHeld, p.size, sys_cap_now())") != std::string::npos &&
          s.find("n48native::g2::sys_budget_ok_cap(multi_on(), s->ws, gSysHeld, size, sys_cap_now())") != std::string::npos);
    CHECK(s.find("would_exceed(s->gttUsed, p.size, gtt_cap_now(s))") != std::string::npos && s.find("o->gtt_max_bo = gtt_max_bo_ram(s->ws, sys_ram());") != std::string::npos);
    const size_t f = s.find("static uint64_t sys_ram() {"), e = s.find("\n}\n", f);
    CHECK(f != std::string::npos && e != std::string::npos);
    const std::string body = s.substr(f, e - f);
    CHECK(body.find("PE_state.bootArgs") != std::string::npos && body.find("ba->PhysicalMemorySize") != std::string::npos && body.find("PE_parse_boot_argn(\"navi48-sysscale\"") != std::string::npos);
    CHECK(body.find("max_mem") == std::string::npos && body.find("mem_size") == std::string::npos && body.find("sysctl") == std::string::npos);   // no symbol outside the KPIs
    CHECK(body.find("if (ram < (1ull << 30) || ram > (4096ull << 30)) ram = 0ull;") != std::string::npos);                                       // a size nobody believes = unknown = the fixed limits

    if (fails) { std::printf("sysscale_test: %lu of %lu checks FAILED\n", fails, checks); return 1; }
    std::printf("sysscale_test: %lu checks ok\n", checks); return 0;
}
