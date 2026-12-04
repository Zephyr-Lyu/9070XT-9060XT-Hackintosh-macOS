// 0.1.118: the adopted HdmiC display's OWN sizes (dcn/navi48_hdmic_why.h, navi48_dp2_hdmic.inc). Host test with the real display model:
// a 3840x2400 (16:10) HDMI monitor on PHY C beside the RX 9060 XT tester's main displays, at the clocks the tester's log shows
// (DISPCLK / DPPCLK 620689 kHz). What must hold: with the big plane's buffers the table lists the monitor's own sizes, every such row has a
// plane geometry that fits the buffers and a route-C plan both ways, the aux framebuffer's own row rule takes them when the aperture is the
// buffer, and nothing of this exists without the buffers.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include "navi48_dp2_hdmic_pure.h"
#include "navi48_dp2_hdmi_rate_pure.h"
#include "navi48_dp2_modes_pure.h"
#include "navi48_hdmic_why.h"
static int checks = 0, bad = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; if (bad < 40) std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
using namespace n48dp2r;
static void *al(unsigned long n) { return std::calloc(1, n); }
static void fr(void *p, unsigned long) { std::free(p); }
static Image raster(const Edid::DetailedTiming &t) {
    Image v{}; v.valid = true;
    auto put = [&](unsigned i, uint32_t x) { v.bits[i] = (x << field(i).shift) & field(i).mask; };
    const uint32_t ht = t.hTotal(), vt = t.vTotal();
    put(24, ht - 1u); put(25, vt - 1u); put(26, vt - 1u); put(27, vt - 1u); put(28, 0u); put(29, t.hSyncWidth); put(30, 0u); put(31, t.vSyncWidth);
    put(32, ht - t.hSyncOffset); put(33, ht - t.hSyncOffset - t.hActive); put(34, vt - t.vSyncOffset); put(35, vt - t.vSyncOffset - t.vActive);
    return v;
}
// the kernel's hdmic_plan
static Edid::DetailedTiming gMain; static uint32_t gDisp = 620689u, gDpp = 620689u;
static bool plan(const Edid::DetailedTiming &t, Image &img) {
    if (!n48dp2hr::disp_carries(t.pixelClockKHz, true, gDisp)) return false;      // 0.1.118: the model does not judge the clock it is given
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
static const Mode *find_size(const Table &tb, uint32_t w, uint32_t h) { for (uint32_t i = 0; i < tb.n; ++i) if (tb.m[i].t.hActive == w && tb.m[i].t.vActive == h) return &tb.m[i]; return nullptr; }
int main() {
    const uint64_t big = n48hdmic::big_bytes(), frame1080 = n48dp2m::frame_bytes(1920u, 1080u);
    // ---- 1. the arithmetic
    CHECK(big == 0x2330000ull && big >= n48dp2m::frame_bytes(3840u, 2400u) && big >= n48dp2m::frame_bytes(3840u, 2160u) && frame1080 == 8294400ull);
    CHECK(n48dp2m::size_ok(3840u, 2400u, big) && n48dp2m::size_ok(1920u, 1200u, big) && n48dp2m::size_ok(2560u, 1600u, big));
    CHECK(!n48dp2m::size_ok(3840u, 2400u, n48dp2m::frame_bytes(3840u, 2160u)));      // the RX 9070 XT's 4K buffers (0.1.105) do not hold it
    CHECK(!n48dp2m::size_ok(3840u, 2408u, ~0ull) && !n48dp2m::size_ok(5120u, 1440u, ~0ull));      // the plane layer's bounds
    CHECK(n48hdmic::size_cap(true, frame1080, big) == big && n48hdmic::size_cap(false, frame1080, big) == 0u && n48hdmic::size_cap(true, frame1080, 8323072u) == 0u);
    CHECK(n48hdmic::aper_len(frame1080, big, true) == big && n48hdmic::aper_len(frame1080, big, false) == frame1080 && n48hdmic::aper_len(frame1080, 0u, true) == frame1080);
    // ---- 2. the plane layer builds a 2400-line plane (and still refuses a taller one)
    {   n48d2_timing t{}; n48d1_ovr ovr[N48D1_OVR_MAX]; n48d1_geom g{};
        for (unsigned i = 0; i < N48D1_OVR_MAX; ++i) ovr[i] = n48d1_ovr{ 0x1000u + i, 0xffu, 1u };
        t = n48d1_geom_1080p60.t; t.pix_clk_10khz = 59250u; t.h_active = 3840u; t.h_blank = 160u; t.h_total = 4000u; t.h_fp = 48u; t.h_sync = 32u; t.h_bp = 80u; t.h_pos = 1u;
        t.v_active = 2400u; t.v_blank = 69u; t.v_total = 2469u; t.v_fp = 3u; t.v_sync = 6u; t.v_bp = 60u; t.v_pos = 0u;
        const uint32_t rc = n48d1_geom_make(&t, ovr, N48D1_OVR_MAX, &g);
        CHECK(rc == N48D1_GM_OK && g.surf.w == 3840u && g.surf.h == 2400u && g.frame_bytes == 36864000u && g.surf.buf_bytes == big && g.view_dim == ((2400u << 16) | 3840u));
        t.v_active = 2408u; t.v_total = 2477u;
        CHECK(n48d1_geom_make(&t, ovr, N48D1_OVR_MAX, &g) == N48D1_GM_SIZE);
    }
    // ---- 3. the monitor: preferred 3840x2400@60 (CVT-RB, 592.5 MHz: what the tester's log shows on PHY C), 1920x1200@60 in the base block;
    //         a CTA block with the video codes 16 (1080p60) and 97 (2160p60) and a 2560x1600@60 detailed timing
    static uint8_t e[256]; std::memset(e, 0, sizeof(e));
    const uint8_t hdr[8] = { 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0 };
    std::memcpy(e, hdr, 8); e[8] = 0x1e; e[9] = 0x6d; e[18] = 1; e[19] = 3; e[20] = 0x80; e[21] = 60; e[22] = 37; e[24] = 0x0a;
    dtd(e + 54, 592500u, 3840u, 160u, 2400u, 69u, 48u, 32u, 3u, 6u);
    dtd(e + 72, 154000u, 1920u, 160u, 1200u, 35u, 48u, 32u, 3u, 6u);
    for (int k = 2; k < 4; ++k) e[54 + 18 * k + 3] = 0x10;
    e[126] = 1; sum(e);
    uint8_t *x = e + 128; x[0] = 2; x[1] = 3; x[2] = 7; x[3] = 0; x[4] = 0x42; x[5] = 16; x[6] = 97;
    dtd(x + 7, 268500u, 2560u, 160u, 1600u, 46u, 48u, 32u, 3u, 6u);
    sum(x);
    const uint32_t lk = n48dp2hr::link_khz_for(n48dp2hr::sink_limit_khz(true, 600000u, true));
    const Edid::DetailedTiming mains[2] = { Edid::DetailedTiming{ 241500u, 2560, 160, 48, 32, 1440, 41, 3, 5, true, false, false },      // the tester's main on PHY B at 60 Hz
                                            Edid::DetailedTiming{ 302130u, 2560, 160, 48, 32, 1440, 51, 3, 5, true, false, false } };    // ... at 75 Hz
    for (const Edid::DetailedTiming &m : mains) {
        gMain = m;
        Table t0{}; n48dp2m::build_modes_base(e, 256u, kBootTiming, lk, plan, t0, 0u, true);
        CHECK(t0.n == 1u);      // without the buffers: 1920x1080@60 alone, as 0.1.117
        Table tb{}; n48dp2m::build_modes_base(e, 256u, kBootTiming, lk, plan, tb, n48hdmic::size_cap(true, frame1080, big), true);
        std::printf("main %u kHz, clocks %u/%u: %u rows:", m.pixelClockKHz, gDisp, gDpp, tb.n);
        for (uint32_t i = 0; i < tb.n; ++i) std::printf(" [%u] %ux%u@%u.%03u %ukHz", tb.m[i].id, tb.m[i].t.hActive, tb.m[i].t.vActive, tb.m[i].t.refreshMilliHz() / 1000u, tb.m[i].t.refreshMilliHz() % 1000u, tb.m[i].t.pixelClockKHz);
        std::printf("\n");
        CHECK(tb.m[0].id == 1u && tb.m[0].source == kSrcBoot && tb.m[0].t.hActive == 1920u && tb.m[0].t.vActive == 1080u);
        const Mode *native = find_size(tb, 3840u, 2400u), *half = find_size(tb, 1920u, 1200u), *wq = find_size(tb, 2560u, 1600u);
        CHECK(native != nullptr); CHECK(half != nullptr); CHECK(wq != nullptr);
        // the aux framebuffer: the snapshot it is told, and its own row rule (Navi48DisplayOps.h)
        N48DispSnap sn{}; sn.w = 1920u; sn.h = 1080u; sn.pitchBytes = 7680u; sn.refresh1616 = 60u << 16; sn.pixHz = 148500000ull;
        N48DispSnap small = sn; small.aperLen = frame1080;                                   // what 0.1.117 told
        sn.aperLen = n48hdmic::aper_len(frame1080, big, true);
        Image b60 = raster(kBootTiming);
        static ModeSet::Plan scratch; static Plan p, back;
        uint32_t rows = 0, other = 0, down = 0;
        N48DispMode4 r{};
        while (n48dp2m::row_x(tb, sn, false, rows, &r, big, true)) {
            if (rows == 0u) CHECK(r.id == 1u && r.w == 1920u && r.h == 1080u && n48disp_mode4_is_live(&sn, &r));
            else if (n48dp2m::size_of(r.id) != 0u) { ++down; CHECK(r.w < 1920u && r.w * 9u == r.h * 16u); }      // 0.1.112's smaller drawing sizes, still listed
            else if (r.w != 1920u || r.h != 1080u) {
                ++other;
                CHECK(n48disp_mode4_ok(&sn, &r));          // an ordinary row for the aux framebuffer: taken
                CHECK(!n48disp_mode4_ok(&small, &r) || (uint64_t)r.pitchBytes * r.h <= frame1080);      // with one frame as the aperture a larger row was dropped
                CHECK(n48dp2m::offered_x(tb, sn, false, r.id, big, true));
                n48d1_geom ng{}, og{};
                CHECK(mode_geom(tb, r.id, &b60, ng) && ng.surf.w == r.w && ng.surf.h == r.h && ng.surf.pitch_bytes == r.pitchBytes && ng.frame_bytes <= big);
                CHECK(mode_geom(tb, 1u, &b60, og) && og.surf.w == 1920u && og.surf.h == 1080u);
                ModeSet::Step ex[kSizeSteps], exb[kSizeSteps];
                const uint32_t nex = size_steps(ng, ex), nexb = size_steps(og, exb);
                CHECK(size_differs(tb, r.id, 1u));
                const Why w = n48dp2hr::build(tb, r.id, 1u, &b60, true, 600000u, scratch, p, ex, nex, n48dp2h::kRouteC);
                CHECK(w == Why::Ok);
                CHECK(n48dp2hr::build(tb, 1u, r.id, &b60, true, 600000u, scratch, back, exb, nexb, n48dp2h::kRouteC) == Why::Ok);
                if (w == Why::Ok) {
                    bool dig2 = false, dig3 = false;
                    for (unsigned i = 0; i < p.count; ++i) { const uint32_t a = address(p.steps[i].op); if (a >= 0x579bu && a <= 0x57c5u) dig2 = true; if (a >= 0x58bfu && a <= 0x58e9u) dig3 = true; }
                    CHECK(dig2 && !dig3);                  // route C's encoder, never route D's
                    CHECK(p.pix_khz == tb.m[r.id - 1u].t.pixelClockKHz);
                }
                // a sink without SCDC (340 MHz) never gets a row above it
                if (tb.m[r.id - 1u].t.pixelClockKHz > 340000u) CHECK(n48dp2hr::build(tb, r.id, 1u, &b60, false, 340000u, scratch, p, ex, nex, n48dp2h::kRouteC) == Why::Clock);
            }
            ++rows; if (rows > 64u) break;
        }
        CHECK(other >= 3u && down >= 2u);
        // the same table through the old aperture (one 1080p frame) and no buffers: no row of a larger size is listed at all
        uint32_t rows2 = 0, larger = 0;
        while (n48dp2m::row_x(tb, small, false, rows2, &r, 0u, true)) { if (n48dp2m::size_of(r.id) == 0u && (uint64_t)r.pitchBytes * r.h > frame1080) ++larger; ++rows2; if (rows2 > 64u) break; }
        CHECK(larger == 0u);
    }
    // ---- 4. a monitor that promises 340 MHz only (no SCDC): 3840x2400@60 is not in the table, 1920x1200 is
    {   gMain = mains[0];
        Table tb{}; n48dp2m::build_modes_base(e, 256u, kBootTiming, n48dp2hr::link_khz_for(340000u), plan, tb, big, true);
        CHECK(find_size(tb, 3840u, 2400u) == nullptr && find_size(tb, 1920u, 1200u) != nullptr && find_size(tb, 2560u, 1600u) != nullptr);
    }
    // ---- 5. the display clock rule (n48dp2hr::disp_need_khz): the model's OWN choice of DISPCLK (clocks 0) is the first quarter step of the 4500 MHz VCO at or
    //         above x 1.015 of the fastest stream, for every pair here; and the running clock decides what the adoption lists
    {   const Edid::DetailedTiming secs[5] = { { 592500u, 3840, 160, 48, 32, 2400, 69, 3, 6, true, false, false }, { 594000u, 3840, 560, 176, 88, 2160, 90, 8, 10, true, true, false },
                                               { 268500u, 2560, 160, 48, 32, 1600, 46, 3, 6, true, false, false }, { 154000u, 1920, 160, 48, 32, 1200, 35, 3, 6, true, false, false }, kBootTiming };
        for (const Edid::DetailedTiming &m : mains) for (const Edid::DetailedTiming &t : secs) {
            n48dml_stream s[2]; n48dml_clocks c{};
            s[0] = n48dml_stream{ m.hActive, m.vActive, m.hTotal(), m.vTotal(), m.hSyncOffset, m.vSyncOffset, m.hSyncWidth, m.pixelClockKHz, 1u, 0u, 0u, 8u, 2u };
            s[1] = n48dml_stream{ t.hActive, t.vActive, t.hTotal(), t.vTotal(), t.hSyncOffset, t.vSyncOffset, t.hSyncWidth, t.pixelClockKHz, 1u, 0u, 0u, 8u, 2u };
            static n48dml_out o; const n48dml_mem mem = { al, fr };
            CHECK(n48dml_run(s, 2u, &c, &mem, &o) == N48DML_OK && o.supported && o.dispclk_khz != 0u);
            const uint32_t fast = t.pixelClockKHz > m.pixelClockKHz ? t.pixelClockKHz : m.pixelClockKHz, need = n48dp2hr::disp_need_khz(fast);
            const uint32_t q = (uint32_t)((4500000ull * 4ull + o.dispclk_khz / 2u) / o.dispclk_khz), below = (uint32_t)(4500000ull * 4ull / (q + 1u));      // the divider in quarters; the next step down
            CHECK(o.dispclk_khz + 1u >= need);      // the model's step carries the need (the step's kHz is rounded down)
            CHECK(below < need);                    // ... and the step under it does not: x 1.015 is the need, not more
            if (o.dispclk_khz + 1u < need || below >= need) std::printf("main %u + %u kHz: the model's DISPCLK %u, need %u, the step below %u\n", m.pixelClockKHz, t.pixelClockKHz, o.dispclk_khz, need, below);
        }
        const uint32_t keepD = gDisp, keepP = gDpp;
        gMain = mains[0];
        for (const Edid::DetailedTiming &q : { secs[0], secs[1] }) {
            Image img{};
            gDisp = 620689u; gDpp = 620689u; CHECK(plan(q, img));      // the RX 9060 XT's raised clock carries 592.5 and 594 MHz
            gDisp = 600000u; gDpp = 600000u; CHECK(!plan(q, img));     // the firmware's 600 MHz does not (the RX 9070 XT beside its main at 60 Hz: reason 159)
        }
        gDisp = 272727u; gDpp = 272727u;      // the RX 9060 XT when its clock floor was not taken: nothing above ~268 MHz is listed
        Table tl{}; n48dp2m::build_modes_base(e, 256u, kBootTiming, lk, plan, tl, big, true);
        CHECK(find_size(tl, 3840u, 2400u) == nullptr && find_size(tl, 3840u, 2160u) == nullptr && find_size(tl, 1920u, 1200u) != nullptr && find_size(tl, 2560u, 1600u) != nullptr);
        gDisp = keepD; gDpp = keepP;
        CHECK(n48dp2hr::disp_need_khz(594000u) == 602910u && n48dp2hr::disp_carries(594000u, true, 620689u) && !n48dp2hr::disp_carries(594000u, false, 750000u));
        CHECK(n48dp2hr::disp_carries(399670u, false, 0u) && n48dp2hr::disp_carries(399670u, true, 600000u) && !n48dp2hr::disp_carries(285500u, true, 272727u));
    }
    std::printf("hdmic sizes: %d checks, %d failed\n", checks, bad);
    return bad ? 1 : 0;
}
