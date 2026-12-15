// ws_hifirst_test.cpp (0.0.976, updated 0.1.178 Batch 3B1):
// WindowServer 4 MiB hi-pool split (kWsHiFirstBytes = 4 MiB, kAppVisLargeDefaultMiB = 256u unchanged)
// and [4 MiB, 16 MiB) hi_first diversion/fallback/fragmentation telemetry (amd/native_g4_pure.h).
// Build: c++ -std=c++17 -Wall -Wextra -Isrc -Isrc/amd -Itests tests/ws_hifirst_test.cpp -o /tmp/ws_hifirst_test
#include "native_g4_pure.h"
#include "amdgpu_vram.h"
#include "source_text.h"
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>

using namespace n48native::g4;

static unsigned long checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static constexpr uint64_t KiB(uint64_t n) { return n << 10; }
static constexpr uint64_t MiB(uint64_t n) { return n << 20; }

enum SimPool : uint32_t { kPlacedNone = 0u, kPlacedVis = 1u, kPlacedHi = 2u };

// Mirrors n1c_bo_create's exact VRAM pool selection + [4 MiB, 16 MiB) telemetry recording.
static SimPool sim_bo_create(amdgpu::VRAMBumpAllocator &vis,
                             amdgpu::VRAMBumpAllocator &hi,
                             WsMidHiTelemetry &tel,
                             bool appsOn,
                             bool isWs,
                             bool hiOk,
                             uint64_t size,
                             uint64_t align,
                             uint64_t simAllocNs,
                             amdgpu::VRAMAllocation *outAlloc = nullptr) {
    amdgpu::VRAMAllocation a{};
    bool got = false;
    const bool wsMidBand = ws_mid_hi_eligible(appsOn, isWs, hiOk, size);
    const bool hiDone = hi_first(appsOn, isWs, hiOk, size) && hi.is_inited() && hi.alloc(size, align, &a);
    if (!hiDone) {
        got = vis.is_inited() && vis.alloc(size, align, &a);
    }
    SimPool where = kPlacedNone;
    if (got) {
        where = kPlacedVis;
    } else if (hiDone || (hiOk && hi.is_inited() && hi.alloc(size, align, &a))) {
        where = kPlacedHi;
    } else {
        if (wsMidBand) {
            ws_mid_hi_record(tel, appsOn, isWs, hiOk, size, false, false, simAllocNs,
                             vis.is_inited() ? vis.largest_free() : 0ull,
                             hi.is_inited() ? hi.largest_free() : 0ull);
        }
        return kPlacedNone;
    }
    if (wsMidBand) {
        ws_mid_hi_record(tel, appsOn, isWs, hiOk, size, where == kPlacedHi, where == kPlacedVis, simAllocNs,
                         vis.is_inited() ? vis.largest_free() : 0ull,
                         hi.is_inited() ? hi.largest_free() : 0ull);
    }
    if (outAlloc != nullptr) *outAlloc = a;
    return where;
}

int main() {
    // 1. 3B1 constants: keep kAppVisLargeDefaultMiB = 256u untouched, lower kWsHiFirstBytes 16 MiB -> 4 MiB.
    CHECK(kAppVisLargeDefaultMiB == 256u);
    CHECK(appvis_cap_bytes(false, 0u, MiB(968)) == MiB(256));
    CHECK(kWsHiFirstBytes == MiB(4));
    CHECK(kWsHiFirstLegacyBytes == MiB(16));

    // 2. Sweep every size from 4 KiB to 128 MiB in 64 KiB steps + exact byte edges across all 8 flag combinations.
    for (uint64_t size = 4096ull; size <= MiB(128); size += 65536ull) {
        for (int m = 0; m < 8; m++) {
            const bool apps = (m & 1) != 0, ws = (m & 2) != 0, hiOk = (m & 4) != 0;
            const bool wantHiFirst = apps && hiOk && (!ws || size >= MiB(4));
            const bool wantMidBand = apps && ws && hiOk && size >= MiB(4) && size < MiB(16);
            CHECK(hi_first(apps, ws, hiOk, size) == wantHiFirst);
            CHECK(ws_mid_hi_eligible(apps, ws, hiOk, size) == wantMidBand);
            if (!ws) CHECK(hi_first(apps, ws, hiOk, size) == (apps && hiOk));
            if (ws && size < kWsHiFirstBytes) CHECK(!hi_first(apps, ws, hiOk, size) && !ws_mid_hi_eligible(apps, ws, hiOk, size));
            if (ws && size >= kWsHiFirstLegacyBytes) CHECK(!ws_mid_hi_eligible(apps, ws, hiOk, size));
        }
    }
    for (uint64_t edge : { MiB(4) - 1ull, MiB(4), MiB(4) + 1ull, MiB(16) - 1ull, MiB(16), MiB(16) + 1ull }) {
        CHECK(hi_first(true, true, true, edge) == (edge >= MiB(4)));
        CHECK(ws_mid_hi_eligible(true, true, true, edge) == (edge >= MiB(4) && edge < MiB(16)));
    }

    // Real card shadow sizes (62..77 MiB) remain hi_first; 33 MiB CPU-visible scanout BO stays visible-first.
    for (uint64_t s : { 0x3b20000ull, 0x429c000ull, 0x4680000ull, 0x494d000ull }) {
        CHECK(hi_first(true, true, true, s) && !ws_mid_hi_eligible(true, true, true, s));
    }
    CHECK(!hi_first(true, true, false, 0x1fe0000ull) && !ws_mid_hi_eligible(true, true, false, 0x1fe0000ull));

    // 3. Two-pool model: < 4 MiB only -> visible pool first, telemetry stays "not_triggered" (v3 review line 107).
    {
        amdgpu::VRAMBumpAllocator vis, hi;
        vis.init(0x100000000ull, MiB(216));
        hi.init(0x200000000ull, MiB(64));
        WsMidHiTelemetry tel{};
        ws_mid_hi_sample_pools(tel, vis.largest_free(), hi.largest_free());

        CHECK(!ws_mid_hi_triggered(tel));
        CHECK(sim_bo_create(vis, hi, tel, true, true, true, KiB(16), KiB(16), 3000ull) == kPlacedVis);
        CHECK(sim_bo_create(vis, hi, tel, true, true, true, MiB(2), KiB(16), 4000ull) == kPlacedVis);
        CHECK(sim_bo_create(vis, hi, tel, true, true, true, MiB(4) - KiB(16), KiB(16), 5000ull) == kPlacedVis);

        CHECK(hi.bytes_used() == 0ull);
        CHECK(vis.bytes_used() == KiB(16) + MiB(2) + (MiB(4) - KiB(16)));
        CHECK(!ws_mid_hi_triggered(tel));
        CHECK(tel.eligibleCount == 0ull && tel.hiHitCount == 0ull && tel.visFallbackCount == 0ull && tel.unplacedCount == 0ull);

        char buf[384]{};
        const size_t n = ws_mid_hi_format(tel, buf, sizeof(buf));
        CHECK(n > 0u && std::string(buf).find("status=not_triggered") != std::string::npos);
        CHECK(std::string(buf).find("未触发优化") != std::string::npos);
        CHECK(std::string(buf).find("threshold_kib=4096 appvis_large_mib=256") != std::string::npos);
    }

    // 4. Two-pool model: [4 MiB, 16 MiB) hi_first hits, fragmentation/full visible-pool fallback, both-full unplaced, and >= 16 MiB / app / CPU-visible exclusions.
    {
        amdgpu::VRAMBumpAllocator vis, hi;
        vis.init(0x100000000ull, MiB(64));
        hi.init(0x200000000ull, MiB(32));   // 32 MiB hi pool so we can test hits, fragmentation fallback, and full fallback
        WsMidHiTelemetry tel{};

        // (a) [4 MiB, 16 MiB) hits in hi pool: 4 MiB + 8 MiB + (16 MiB - 16 KiB) = 28 MiB - 16 KiB in hi, 0 B in vis!
        amdgpu::VRAMAllocation h0{}, h1{}, h2{};
        CHECK(sim_bo_create(vis, hi, tel, true, true, true, MiB(4), KiB(16), 12000ull, &h0) == kPlacedHi);
        CHECK(sim_bo_create(vis, hi, tel, true, true, true, MiB(8), KiB(16), 18000ull, &h1) == kPlacedHi);
        CHECK(sim_bo_create(vis, hi, tel, true, true, true, MiB(16) - KiB(16), KiB(16), 30000ull, &h2) == kPlacedHi);

        const uint64_t hitBytes = MiB(4) + MiB(8) + (MiB(16) - KiB(16));
        CHECK(vis.bytes_used() == 0ull);
        CHECK(hi.bytes_used() == hitBytes);
        CHECK(ws_mid_hi_triggered(tel));
        CHECK(tel.eligibleCount == 3ull && tel.hiHitCount == 3ull && tel.visFallbackCount == 0ull && tel.unplacedCount == 0ull);
        CHECK(tel.eligibleBytes == hitBytes && tel.hiHitBytes == hitBytes);
        CHECK(tel.totalAllocNs == 60000ull && tel.maxAllocNs == 30000ull);
        CHECK(tel.visLargestFreeBytes == MiB(64) && tel.hiLargestFreeBytes == MiB(32) - hitBytes);

        // (b) Fragment hi pool: free h0 (4 MiB at offset 0), keep h1 (8 MiB) pinned in middle, leaving [0, 4 MiB) and [28 MiB - 16 KiB, 32 MiB) (~4.015 MiB):
        //     hi.bytes_free() == 8 MiB + 16 KiB, but hi.largest_free() == 4 MiB + 16 KiB!
        //     A 6 MiB WS device-only request ([4 MiB, 16 MiB)) cannot fit in either 4 MiB hole -> falls back cleanly to visible pool!
        hi.free(h0);
        CHECK(hi.bytes_free() == MiB(8) + KiB(16));
        CHECK(hi.largest_free() == MiB(4) + KiB(16));

        amdgpu::VRAMAllocation fb0{};
        CHECK(sim_bo_create(vis, hi, tel, true, true, true, MiB(6), KiB(16), 4200000ull, &fb0) == kPlacedVis);
        CHECK(vis.bytes_used() == MiB(6));
        CHECK(tel.eligibleCount == 4ull && tel.hiHitCount == 3ull && tel.visFallbackCount == 1ull && tel.unplacedCount == 0ull);
        CHECK(tel.visFallbackBytes == MiB(6));
        CHECK(tel.hiLargestFreeBytes == MiB(4) + KiB(16));
        CHECK(tel.visLargestFreeBytes == MiB(58) && tel.minVisLargestFreeBytes == MiB(58));
        CHECK(tel.maxAllocNs == 4200000ull);

        // (c) Fill remaining hi holes completely (4 MiB + 4 MiB), then request 5 MiB WS device-only -> falls back to visible pool.
        amdgpu::VRAMAllocation h3{}, h4{};
        CHECK(sim_bo_create(vis, hi, tel, true, true, true, MiB(4), KiB(16), 10000ull, &h3) == kPlacedHi);
        CHECK(sim_bo_create(vis, hi, tel, true, true, true, MiB(4), KiB(16), 10000ull, &h4) == kPlacedHi);
        CHECK(hi.largest_free() == KiB(16));
        CHECK(sim_bo_create(vis, hi, tel, true, true, true, MiB(5), KiB(16), 3500000ull) == kPlacedVis);
        CHECK(tel.eligibleCount == 7ull && tel.hiHitCount == 5ull && tel.visFallbackCount == 2ull && tel.unplacedCount == 0ull);
        CHECK(tel.minHiLargestFreeBytes == KiB(16));

        // (d) Excluded requests do NOT touch [4 MiB, 16 MiB) counters:
        const WsMidHiTelemetry beforeExcl = tel;
        //   - WS CPU-mappable (hiOk == false) 8 MiB -> visible pool
        amdgpu::VRAMAllocation cpuBo{};
        CHECK(sim_bo_create(vis, hi, tel, true, true, false, MiB(8), KiB(16), 9000ull, &cpuBo) == kPlacedVis);
        //   - WS appsOn == false 8 MiB -> visible pool
        amdgpu::VRAMAllocation offBo{};
        CHECK(sim_bo_create(vis, hi, tel, false, true, true, MiB(8), KiB(16), 9000ull, &offBo) == kPlacedVis);
        //   - Non-WS app [4 MiB, 16 MiB) (hi full -> falls back to vis in sim)
        amdgpu::VRAMAllocation appBo{};
        CHECK(sim_bo_create(vis, hi, tel, true, false, true, MiB(8), KiB(16), 9000ull, &appBo) == kPlacedVis);
        //   - WS >= 16 MiB (16 MiB, hi full -> falls back to vis)
        amdgpu::VRAMAllocation largeWsBo{};
        CHECK(sim_bo_create(vis, hi, tel, true, true, true, MiB(16), KiB(16), 9000ull, &largeWsBo) == kPlacedVis);
        CHECK(std::memcmp(&tel, &beforeExcl, sizeof(tel)) == 0);

        // (e) Free largeWsBo + h2 + h4 ([12 MiB, 32 MiB) == 20 MiB contiguous in hi), verify WS >= 16 MiB (20 MiB) hits hi pool without changing [4 MiB, 16 MiB) counters!
        vis.free(largeWsBo);
        hi.free(h2);
        hi.free(h4);
        CHECK(hi.largest_free() == MiB(20));
        CHECK(sim_bo_create(vis, hi, tel, true, true, true, MiB(20), KiB(16), 15000ull, &largeWsBo) == kPlacedHi);
        CHECK(std::memcmp(&tel, &beforeExcl, sizeof(tel)) == 0);

        // (f) Exhaust remaining visible pool (64 - (6+5+8+8+8) = 29 MiB free -> take 24 MiB, leaving 5 MiB; hi has 0 B free),
        //     then request 12 MiB WS device-only ([4 MiB, 16 MiB)): neither pool can place it -> unplacedCount++!
        amdgpu::VRAMAllocation visFill{};
        CHECK(vis.alloc(MiB(24), KiB(16), &visFill));
        CHECK(vis.largest_free() == MiB(5) && hi.largest_free() == 0ull);
        CHECK(sim_bo_create(vis, hi, tel, true, true, true, MiB(12), KiB(16), 7000ull) == kPlacedNone);
        CHECK(tel.eligibleCount == 8ull && tel.hiHitCount == 5ull && tel.visFallbackCount == 2ull && tel.unplacedCount == 1ull);
        CHECK(tel.eligibleCount == tel.hiHitCount + tel.visFallbackCount + tel.unplacedCount);

        char buf[384]{};
        const size_t n = ws_mid_hi_format(tel, buf, sizeof(buf));
        const std::string formatted(buf, n);
        CHECK(formatted.find("status=triggered") != std::string::npos);
        CHECK(formatted.find("eligible=8(") != std::string::npos);
        CHECK(formatted.find("hi_hit=5(") != std::string::npos);
        CHECK(formatted.find("vis_fallback=2(") != std::string::npos);
        CHECK(formatted.find("unplaced=1 ") != std::string::npos);
    }

    // 5. Publish throttle check + kernel source wiring pin check.
    {
        WsMidHiTelemetry t{};
        t.eligibleCount = 1ull; t.hiHitCount = 1ull;
        CHECK(ws_mid_hi_should_publish(t, kWsMidHiHitHi, 0ull));         // first 16 hits publish immediately
        t.eligibleCount = 17ull; t.hiHitCount = 17ull;
        CHECK(!ws_mid_hi_should_publish(t, kWsMidHiHitHi, 1000ull));     // throttled within 1s
        CHECK(ws_mid_hi_should_publish(t, kWsMidHiHitHi, 1000000000ull)); // >= 1s publishes
        t.visFallbackCount = 1ull;
        CHECK(ws_mid_hi_should_publish(t, kWsMidHiVisFallback, 1000ull)); // early fallbacks publish immediately
        t.visFallbackCount = 20ull;
        CHECK(!ws_mid_hi_should_publish(t, kWsMidHiVisFallback, 1000ull)); // fallback storm stays bounded

        const std::string s1c = n48test::read_file("src/amd/native_s1c.cpp");
        const size_t bc = s1c.find("IOReturn n1c_bo_create(");
        CHECK(bc != std::string::npos);
        CHECK(s1c.find("n48native::g4::ws_mid_hi_eligible(appsNow, s->ws, p.hiOk, p.size)", bc) != std::string::npos);
        CHECK(s1c.find("ws_mid_hi_note_locked(appsNow, s->ws, p.hiOk, p.size, false, false,", bc) != std::string::npos);
        CHECK(s1c.find("ws_mid_hi_note_locked(appsNow, s->ws, p.hiOk, p.size, b.kind == kBoHi, b.kind == kBoVis,", bc) != std::string::npos);
        CHECK(s1c.find("n48native::g4::kWsMidHiPropKey") != std::string::npos);
    }

    if (fails) { std::printf("ws_hifirst_test: %lu of %lu checks FAILED\n", fails, checks); return 1; }
    std::printf("ws_hifirst_test: %lu checks ok\n", checks);
    return 0;
}
