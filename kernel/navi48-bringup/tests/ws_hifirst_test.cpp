// ws_hifirst_test.cpp (0.0.976): which VRAM pool a BoCreate tries first (amd/native_g4_pure.h hi_first).
// Build: c++ -std=c++17 -Isrc -Isrc/amd tests/ws_hifirst_test.cpp -o /tmp/ws_hifirst_test
#include "native_g4_pure.h"
#include <cstdio>
#include <initializer_list>
using namespace n48native::g4;
static unsigned long checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
int main() {
    CHECK(kWsHiFirstBytes == (16ull << 20));
    // every size from 4 KiB to 128 MiB in 64 KiB steps, all eight flag combinations, against the rule written out
    for (uint64_t size = 4096ull; size <= (128ull << 20); size += 65536ull)
        for (int m = 0; m < 8; m++) {
            const bool apps = m & 1, ws = m & 2, hiOk = m & 4;
            const bool want = apps && hiOk && (!ws || size >= (16ull << 20));
            CHECK(hi_first(apps, ws, hiOk, size) == want);
            if (!ws) CHECK(hi_first(apps, ws, hiOk, size) == (apps && hiOk));              // applications: unchanged since 0.0.641
            if (ws && size < kWsHiFirstBytes) CHECK(!hi_first(apps, ws, hiOk, size));      // WindowServer below 16 MiB: unchanged (visible pool first)
        }
    // the sizes seen on the card: WindowServer's shadow BOs (62 .. 77 MiB) now start in the hi pool; the 33 MiB scan-out slots are CPU-visible (hiOk false) and stay
    for (uint64_t s : { 0x3b20000ull, 0x429c000ull, 0x4680000ull, 0x494d000ull }) CHECK(hi_first(true, true, true, s));
    CHECK(!hi_first(true, true, false, 0x1fe0000ull));
    if (fails) { std::printf("ws_hifirst_test: %lu of %lu checks FAILED\n", fails, checks); return 1; }
    std::printf("ws_hifirst_test: %lu checks ok\n", checks); return 0;
}
