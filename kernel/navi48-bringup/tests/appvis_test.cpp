// appvis_test.cpp (0.1.174): the non-WindowServer visible-VRAM cap (amd/native_g4_pure.h appvis_cap_bytes) and its sessstat
// encoding (amd/native_g2_pure.h appvis_bits). The default follows the visible pool: 64 MiB on a 256 MiB BAR (~217 MiB visible),
// 256 MiB on a 1 GiB ReBAR (~968 MiB visible); boot-arg navi48-appvis 16..512, never leaving WindowServer less than 256 MiB above
// the old 128 MiB maximum.
// Build: clang++ -std=c++17 -Wall -Wextra -Isrc -Isrc/amd tests/appvis_test.cpp -o /tmp/appvis_test
#include "native_g4_pure.h"
#include <cstdio>
using namespace n48native::g4;
static unsigned long checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
static constexpr uint64_t MiB(uint64_t n) { return n << 20; }

int main() {
    CHECK(kAppVisMinMiB == 16u && kAppVisMaxMiB == 512u && kAppVisDefaultMiB == 64u);

    // pool unknown (0): exactly the 0.0.641 rule
    CHECK(appvis_cap_bytes(false, 0u) == MiB(64));
    CHECK(appvis_cap_bytes(true, 16u) == MiB(16) && appvis_cap_bytes(true, 128u) == MiB(128));
    CHECK(appvis_cap_bytes(true, 15u) == MiB(64));          // below the range: default
    CHECK(appvis_cap_bytes(true, 256u) == MiB(128));         // above the old maximum, pool unknown: the old maximum

    // 256 MiB BAR (~217 MiB visible): unchanged
    const uint64_t small = MiB(217);
    CHECK(appvis_default_mib(small) == 64u);
    CHECK(appvis_cap_bytes(false, 0u, small) == MiB(64));
    CHECK(appvis_cap_bytes(true, 100u, small) == MiB(100));
    CHECK(appvis_cap_bytes(true, 512u, small) == MiB(128));  // clamped to the old maximum
    CHECK(appvis_cap_bytes(true, 513u, small) == MiB(64));   // out of range: default
    CHECK(appvis_cap_bytes(false, 0u, MiB(511)) == MiB(64)); // just below the large-pool threshold

    // 1 GiB ReBAR (~968 MiB visible)
    const uint64_t big = MiB(968);
    CHECK(appvis_default_mib(big) == 256u);
    CHECK(appvis_cap_bytes(false, 0u, big) == MiB(256));
    CHECK(appvis_cap_bytes(true, 64u, big) == MiB(64));      // an explicit smaller cap is honoured
    CHECK(appvis_cap_bytes(true, 512u, big) == MiB(512));
    CHECK(appvis_cap_bytes(true, 600u, big) == MiB(256));    // out of range: the pool's default
    CHECK(big - appvis_cap_bytes(true, 512u, big) >= kAppVisWsKeepBytes);

    // threshold pool: the large default still leaves WindowServer its share; explicit caps clamp to it
    CHECK(appvis_cap_bytes(false, 0u, MiB(512)) == MiB(256));
    CHECK(appvis_cap_bytes(true, 512u, MiB(512)) == MiB(256));
    for (uint64_t pool = MiB(64); pool <= MiB(4096); pool += MiB(32))
        for (uint32_t arg = 0; arg <= 600u; arg += 8u) {
            const uint64_t cap = appvis_cap_bytes(arg != 0u, arg, pool);
            CHECK(cap >= MiB(kAppVisMinMiB) && cap <= MiB(kAppVisMaxMiB));
            if (pool >= kAppVisWsKeepBytes + MiB(kAppVisLegacyMaxMiB)) CHECK(pool - cap >= kAppVisWsKeepBytes);
            else CHECK(cap <= MiB(kAppVisLegacyMaxMiB));   // small pools never exceed the 0.0.641 maximum
        }

    // the gate itself is unchanged: WindowServer and apps OFF pass, others stop at the cap
    CHECK(appvis_ok(true, false, MiB(200), MiB(56), MiB(256)) && !appvis_ok(true, false, MiB(200), MiB(57), MiB(256)));
    CHECK(appvis_ok(true, true, MiB(900), MiB(100), MiB(256)) && appvis_ok(false, false, MiB(900), MiB(100), MiB(64)));

    // sessstat: the cap's MiB saturate at 255 instead of wrapping (256 & 0xFF = 0 would read as apps OFF)
    CHECK(((n48native::g2::appvis_bits(0, 64u) >> 56) & 0xFFu) == 64u);
    CHECK(((n48native::g2::appvis_bits(0, 255u) >> 56) & 0xFFu) == 255u);
    CHECK(((n48native::g2::appvis_bits(0, 256u) >> 56) & 0xFFu) == 255u);
    CHECK(((n48native::g2::appvis_bits(0, 512u) >> 56) & 0xFFu) == 255u);
    CHECK(((n48native::g2::appvis_bits(MiB(300), 512u) >> 36) & 0xFFFFFu) == (MiB(300) >> 10));

    std::printf("appvis_test: %lu checks, %lu failed\n", checks, fails);
    return fails ? 1 : 0;
}
