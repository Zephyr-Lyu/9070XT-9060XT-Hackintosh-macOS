// 0.1.111: the HdmiC adoption's pure half (dcn/navi48_dp2_hdmic_pure.h). Host test: the raster fields of an image turn back into the timing
// they were written for (every row of the fixed table, an RX 9060 XT tester's 2560x1440 timings), the boot raster is recognised exactly,
// and a 1080p monitor's EDID gives a route-C table whose rate plans write DIG2 (the real display model as the plan).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include "navi48_dp2_hdmic_pure.h"
#include "navi48_dp2_hdmi_rate_pure.h"
#include "navi48_dp2_modes_pure.h"
static int checks = 0, bad = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; if (bad < 40) std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
using namespace n48dp2r;
static void *al(unsigned long n) { return std::calloc(1, n); }
static void fr(void *p, unsigned long) { std::free(p); }
// the raster fields as image_matches wants them (the rest of the image stays 0)
static Image raster(const Edid::DetailedTiming &t) {
    Image v{}; v.valid = true;
    auto put = [&](unsigned i, uint32_t x) { v.bits[i] = (x << field(i).shift) & field(i).mask; };
    const uint32_t ht = t.hTotal(), vt = t.vTotal();
    put(24, ht - 1u); put(25, vt - 1u); put(26, vt - 1u); put(27, vt - 1u); put(28, 0u); put(29, t.hSyncWidth); put(30, 0u); put(31, t.vSyncWidth);
    put(32, ht - t.hSyncOffset); put(33, ht - t.hSyncOffset - t.hActive); put(34, vt - t.vSyncOffset); put(35, vt - t.vSyncOffset - t.vActive);
    return v;
}
static bool same(const Edid::DetailedTiming &a, const Edid::DetailedTiming &b) {
    return a.hActive == b.hActive && a.vActive == b.vActive && a.hBlank == b.hBlank && a.vBlank == b.vBlank && a.hSyncOffset == b.hSyncOffset && a.hSyncWidth == b.hSyncWidth &&
           a.vSyncOffset == b.vSyncOffset && a.vSyncWidth == b.vSyncWidth;
}
// the kernel's hdmic_plan: the second stream beside the main as OTG0 scans it, at the clocks running now
static Edid::DetailedTiming gMain; static uint32_t gDisp = 620689u, gDpp = 620689u;
static bool plan(const Edid::DetailedTiming &t, Image &img) {
    n48dml_stream s[2]; n48dml_clocks c{};
    s[0] = n48dml_stream{ gMain.hActive, gMain.vActive, gMain.hTotal(), gMain.vTotal(), gMain.hSyncOffset, gMain.vSyncOffset, gMain.hSyncWidth, gMain.pixelClockKHz, 1u, 0u, 0u, 8u, 2u };
    s[1] = n48dml_stream{ t.hActive, t.vActive, t.hTotal(), t.vTotal(), t.hSyncOffset, t.vSyncOffset, t.hSyncWidth, t.pixelClockKHz, 1u, 0u, 0u, 8u, 2u };
    c = n48dml_clocks{ gDisp, { gDpp, kPipe1DppKhz } };
    static n48dml_out o; const n48dml_mem mem = { al, fr };
    if (n48dml_run(s, 2u, &c, &mem, &o) != N48DML_OK || !image_from_model(o.stream[1], t, img)) return false;
    c.det_kb[0] = kPipe1DetKb; c.det_kb[1] = kPipe1DetKb;
    return n48dml_run(s, 2u, &c, &mem, &o) == N48DML_OK && top_ok(o.stream[1]);
}
static void sum(uint8_t *b) { uint8_t s = 0; for (int i = 0; i < 127; ++i) s += b[i]; b[127] = (uint8_t)(0u - s); }
static void dtd(uint8_t *d, uint32_t khz, uint32_t ha, uint32_t hb, uint32_t va, uint32_t vb, uint32_t hfp, uint32_t hs, uint32_t vfp, uint32_t vs) {
    const uint32_t c = khz / 10u;
    d[0] = c & 0xff; d[1] = c >> 8; d[2] = ha & 0xff; d[3] = hb & 0xff; d[4] = (uint8_t)(((ha >> 8) << 4) | (hb >> 8));
    d[5] = va & 0xff; d[6] = vb & 0xff; d[7] = (uint8_t)(((va >> 8) << 4) | (vb >> 8));
    d[8] = hfp & 0xff; d[9] = hs & 0xff; d[10] = (uint8_t)(((vfp & 15u) << 4) | (vs & 15u));
    d[11] = (uint8_t)(((hfp >> 8) << 6) | ((hs >> 8) << 4) | ((vfp >> 4) << 2) | (vs >> 4));
    d[12] = 0x55; d[13] = 0x50; d[14] = 0x21; d[17] = 0x1e;
}
int main() {
    // ---- 1. the inverse of the raster fields
    {   Table tb{}; fixed_table(tb);
        for (uint32_t i = 0; i < tb.n; ++i) {
            const Edid::DetailedTiming &t = tb.m[i].t; Edid::DetailedTiming r{};
            CHECK(n48hdmic::timing_from_image(raster(t), t.refreshMilliHz(), r) && same(r, t));
            CHECK(r.pixelClockKHz + 20u >= t.pixelClockKHz && r.pixelClockKHz <= t.pixelClockKHz + 20u);
            CHECK(image_matches(raster(r), r));
        }
        const Edid::DetailedTiming q1440{ 241500u, 2560, 160, 48, 32, 1440, 41, 3, 5, true, false, false }, q75{ 302130u, 2560, 160, 48, 32, 1440, 51, 3, 5, true, false, false };
        for (const Edid::DetailedTiming &t : { q1440, q75 }) { Edid::DetailedTiming r{}; CHECK(n48hdmic::timing_from_image(raster(t), t.refreshMilliHz(), r) && same(r, t) && r.pixelClockKHz / 100u == t.pixelClockKHz / 100u); }
        Edid::DetailedTiming r{};
        Image nv = raster(q1440); nv.valid = false; CHECK(!n48hdmic::timing_from_image(nv, 60000u, r));
        CHECK(!n48hdmic::timing_from_image(raster(q1440), 0u, r) && !n48hdmic::timing_from_image(raster(q1440), 600000u, r));
        Image z{}; z.valid = true; CHECK(!n48hdmic::timing_from_image(z, 60000u, r));
    }
    // ---- 2. the boot raster: exactly the typed 1080p60, at a measured 60 Hz
    {   CHECK(n48hdmic::boot_raster(raster(kBootTiming), 60000u)); CHECK(n48hdmic::boot_raster(raster(kBootTiming), 59940u));
        CHECK(!n48hdmic::boot_raster(raster(kBootTiming), 50000u)); CHECK(!n48hdmic::boot_raster(raster(kBootTiming), 120000u));
        Edid::DetailedTiming o = kBootTiming; o.hSyncOffset = 80; o.hBlank = 280;
        CHECK(!n48hdmic::boot_raster(raster(o), 60000u));
        Edid::DetailedTiming p = kBootTiming; p.vBlank = 46; CHECK(!n48hdmic::boot_raster(raster(p), 60000u));
        CHECK(std::strcmp(n48hdmic::why_name(n48hdmic::kOk), "adopted") == 0 && std::strlen(n48hdmic::why_name(n48hdmic::kMemory)) > 0);
    }
    // ---- 3. a 1080p HDMI monitor (60 / 120 / 144 / 165 Hz detailed timings) beside the tester's 2560x1440 main at 60 and at 75 Hz: the route-C table and its plans
    {   static uint8_t e[256]; std::memset(e, 0, sizeof(e));
        const uint8_t hdr[8] = { 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0 };
        std::memcpy(e, hdr, 8); e[8] = 0x1e; e[9] = 0x6d; e[18] = 1; e[19] = 3; e[20] = 0x80; e[21] = 53; e[22] = 30; e[24] = 0x0a;
        dtd(e + 54, 148500u, 1920u, 280u, 1080u, 45u, 88u, 44u, 4u, 5u);
        for (int k = 1; k < 4; ++k) e[54 + 18 * k + 3] = 0x10;
        e[126] = 1; sum(e);
        uint8_t *x = e + 128; x[0] = 2; x[1] = 3; x[2] = 4; x[3] = 0;
        dtd(x + 4, 285500u, 1920u, 160u, 1080u, 64u, 48u, 32u, 3u, 5u);      // 120 Hz (CVT-RB: 2080 x 1144)
        dtd(x + 22, 346500u, 1920u, 160u, 1080u, 77u, 48u, 32u, 3u, 5u);     // 144 Hz (2080 x 1157)
        dtd(x + 40, 399670u, 1920u, 160u, 1080u, 85u, 48u, 32u, 3u, 5u);     // 165 Hz-ish (2080 x 1165)
        sum(x);
        const uint32_t lk = n48dp2hr::link_khz_for(n48dp2hr::sink_limit_khz(true, 600000u, true));
        for (const Edid::DetailedTiming &m : { Edid::DetailedTiming{ 241500u, 2560, 160, 48, 32, 1440, 41, 3, 5, true, false, false }, Edid::DetailedTiming{ 302130u, 2560, 160, 48, 32, 1440, 51, 3, 5, true, false, false } }) {
            gMain = m;
            Table tb{}; n48dp2m::build_modes_base(e, 256u, kBootTiming, lk, plan, tb, 0u, true);
            std::printf("main %u kHz: %u rows:", m.pixelClockKHz, tb.n); for (uint32_t i = 0; i < tb.n; ++i) std::printf(" %u.%03u", tb.m[i].t.refreshMilliHz() / 1000u, tb.m[i].t.refreshMilliHz() % 1000u); std::printf("\n");
            CHECK(tb.n == 4u && tb.m[0].id == 1u && tb.m[0].source == kSrcBoot);
            for (uint32_t i = 0; i < tb.n; ++i) CHECK(tb.m[i].t.hActive == 1920u && tb.m[i].t.vActive == 1080u);
            static ModeSet::Plan scratch; static Plan p;
            Image b60 = raster(kBootTiming);      // stands for the captured mode-1 image: only its raster fields are compared
            for (uint32_t id = 2u; id <= tb.n; ++id) {
                const Why w = n48dp2hr::build(tb, id, 1u, &b60, true, 600000u, scratch, p, nullptr, 0u, n48dp2h::kRouteC);
                CHECK(w == Why::Ok);
                if (w != Why::Ok) continue;
                bool dig2 = false, dig3 = false;
                for (unsigned i = 0; i < p.count; ++i) { const uint32_t a = address(p.steps[i].op); if (a >= 0x579bu && a <= 0x57c5u) dig2 = true; if (a >= 0x58bfu && a <= 0x58e9u) dig3 = true; }
                CHECK(dig2 && !dig3);
                CHECK(n48dp2hr::build(tb, 1u, id, &b60, true, 600000u, scratch, p, nullptr, 0u, n48dp2h::kRouteC) == Why::Ok);      // the way back
            }
        }
        gMain = Edid::DetailedTiming{ 241500u, 2560, 160, 48, 32, 1440, 41, 3, 5, true, false, false };
        Table t2{}; n48dp2m::build_modes_base(e, 256u, kBootTiming, n48dp2hr::link_khz_for(165000u), plan, t2, 0u, true);      // a DVI-only sink (165 MHz): 60 Hz alone
        CHECK(t2.n == 1u);
        Table t3{}; n48dp2m::build_modes_base(e, 128u, kBootTiming, lk, plan, t3, 0u, true);      // the base block alone: 60 Hz alone
        CHECK(t3.n == 1u);
        // ---- 0.1.117 (tester report of 4 Dec 2026: the second HDMI monitor "1080p only"): one rate is a table when the smaller sizes are listed
        CHECK(n48hdmic::table_ok(4u, true) && n48hdmic::table_ok(4u, false) && n48hdmic::table_ok(2u, false));
        CHECK(n48hdmic::table_ok(1u, true) && !n48hdmic::table_ok(1u, false) && !n48hdmic::table_ok(0u, true) && !n48hdmic::table_ok(0u, false));
        N48DispSnap sn{}; sn.w = 1920u; sn.h = 1080u; sn.pitchBytes = 7680u; sn.aperLen = 8294400ull; sn.refresh1616 = 60u << 16; sn.pixHz = 148500000ull;
        for (const Table *one : { &t2, &t3 }) {
            N48DispMode4 r{}; uint32_t rows = 0, got900 = 0, got720 = 0;
            while (n48dp2m::row_x(*one, sn, false, rows, &r, 0u, true)) {
                if (rows == 0u) CHECK(r.id == 1u && r.w == 1920u && r.h == 1080u);      // the row macOS starts in: the plane's own size
                else {
                    CHECK(n48dp2m::rate_of(r.id) == 1u && n48dp2m::size_of(r.id) >= n48dp2m::kDownFirst && n48dp2m::size_of(r.id) < n48dp2m::kStepEnd);
                    CHECK(r.w < 1920u && r.h < 1080u && r.w * 9u == r.h * 16u && r.pitchBytes == r.w * 4u && r.refresh1616 == (60u << 16));
                    CHECK(n48dp2m::offered_x(*one, sn, false, r.id, 0u, true));         // macOS may select it
                    CHECK(!n48dp2m::offered_x(*one, sn, false, r.id, 0u, false));       // ... never with the smaller sizes off
                    if (r.w == 1600u && r.h == 900u) ++got900;
                    if (r.w == 1280u && r.h == 720u) ++got720;
                }
                ++rows; if (rows > 64u) break;
            }
            CHECK(rows >= 3u && rows <= 1u + n48dp2m::kDownSteps && got900 == 1u && got720 == 1u);
            CHECK(!n48dp2m::row_x(*one, sn, false, 1u, &r, 0u, false));                // smaller sizes off: the one row alone (the adoption then refuses, table_ok)
            CHECK(n48dp2m::offered_x(*one, sn, false, 1u, 0u, true) && !n48dp2m::offered_x(*one, sn, false, n48dp2m::mode_id(2u, n48dp2m::kDownFirst), 0u, true));
        }
    }
    std::printf("hdmic adopt: %d checks, %d failed\n", checks, bad);
    return bad ? 1 : 0;
}
