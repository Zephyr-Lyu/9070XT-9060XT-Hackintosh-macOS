// 0.1.110: the wider EDID reading of the main display's rate list (navi48_edid_wide_pure.h): DisplayID Type I / VII timings and the CTA blocks
// after the first. Host test. The second-DisplayPort path (wide = false) must keep the table it had.
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <initializer_list>
#include "navi48_dp2_modes_pure.h"
static int checks = 0, bad = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; std::printf("FAIL %d %s\n", __LINE__, #x); } } while (0)
static void sum(uint8_t *b) { uint8_t s = 0; for (int i = 0; i < 127; ++i) s += b[i]; b[127] = (uint8_t)(0u - s); }
static void dtd(uint8_t *d, uint32_t khz, uint32_t ha, uint32_t hb, uint32_t va, uint32_t vb, uint32_t hfp, uint32_t hs, uint32_t vfp, uint32_t vs) {
    const uint32_t c = khz / 10u;
    d[0] = c & 0xff; d[1] = c >> 8; d[2] = ha & 0xff; d[3] = hb & 0xff; d[4] = (uint8_t)(((ha >> 8) << 4) | (hb >> 8));
    d[5] = va & 0xff; d[6] = vb & 0xff; d[7] = (uint8_t)(((va >> 8) << 4) | (vb >> 8));
    d[8] = hfp & 0xff; d[9] = hs & 0xff; d[10] = (uint8_t)(((vfp & 15u) << 4) | (vs & 15u));
    d[11] = (uint8_t)(((hfp >> 8) << 6) | ((hs >> 8) << 4) | ((vfp >> 4) << 2) | (vs >> 4));
    d[12] = 0x55; d[13] = 0x50; d[14] = 0x21; d[17] = 0x1e;
}
// one 20-byte DisplayID timing (all fields minus one); hpos / vpos = sync polarity
static void did(uint8_t *d, bool type7, uint32_t khz, uint32_t ha, uint32_t hb, uint32_t va, uint32_t vb, uint32_t hfp, uint32_t hs, uint32_t vfp, uint32_t vs, bool hpos, bool vpos, bool lace = false) {
    const uint32_t c = (type7 ? khz : khz / 10u) - 1u;
    auto p = [&](int i, uint32_t v) { d[i] = (v - 1u) & 0xff; d[i + 1] = ((v - 1u) >> 8) & 0xff; };
    d[0] = c & 0xff; d[1] = (c >> 8) & 0xff; d[2] = (c >> 16) & 0xff; d[3] = (uint8_t)(0x80u | (lace ? 0x10u : 0u));
    p(4, ha); p(6, hb); p(8, hfp); p(10, hs); p(12, va); p(14, vb); p(16, vfp); p(18, vs);
    if (hpos) d[9] |= 0x80; if (vpos) d[17] |= 0x80;
}
// a DisplayID extension block holding `n` timings of one type
static void didBlock(uint8_t *x, uint8_t version, bool type7, const uint8_t *timings, unsigned n) {
    std::memset(x, 0, 128); x[0] = 0x70; x[1] = version; x[2] = (uint8_t)(3u + 20u * n); x[3] = 0; x[4] = 0;
    x[5] = type7 ? 0x22 : 0x03; x[6] = 0; x[7] = (uint8_t)(20u * n); std::memcpy(x + 8, timings, 20u * n);
    uint8_t s = 0; for (unsigned i = 1; i < 5u + x[2]; ++i) s += x[i]; x[5 + x[2]] = (uint8_t)(0u - s);
    sum(x);
}
static void baseBlock(uint8_t *e, unsigned ext) {
    std::memset(e, 0, 128);
    const uint8_t hdr[8] = { 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0 };
    std::memcpy(e, hdr, 8); e[8] = 0x1e; e[9] = 0x6d; e[18] = 1; e[19] = 4; e[20] = 0xb5; e[21] = 60; e[22] = 34; e[24] = 0x0a;
    dtd(e + 54, 241500u, 2560u, 160u, 1440u, 41u, 48u, 32u, 3u, 5u);                 // preferred: 59.951 Hz, 2720 x 1481
    for (int k = 1; k < 4; ++k) e[54 + 18 * k + 3] = 0x10;
    e[126] = (uint8_t)ext; sum(e);
}
static uint32_t mOf(uint32_t pixKhz, uint32_t linkKhz) { return (uint32_t)((uint64_t)pixKhz * 0x8000u / linkKhz); }
// the kernel's main_plan (navi48_main_rate.inc) for a main display alone, at given display clocks (DISPCLK = DPPCLK = clkKhz)
static void *al(unsigned long n) { return std::calloc(1, n); }
static void fr(void *p, unsigned long) { std::free(p); }
static bool plan_at(const Edid::DetailedTiming &t, n48dp2r::Image &img, uint32_t clkKhz) {
    n48dml_stream s[2]; n48dml_clocks c{};
    s[0] = n48dml_stream{ t.hActive, t.vActive, t.hTotal(), t.vTotal(), t.hSyncOffset, t.vSyncOffset, t.hSyncWidth, t.pixelClockKHz, 1u, 0u, 0u, 8u, 2u };
    c = n48dml_clocks{ clkKhz, { clkKhz, clkKhz } };
    static n48dml_out o; const n48dml_mem mem = { al, fr };
    if (n48dml_run(s, 1u, &c, &mem, &o) != N48DML_OK || !n48dp2r::image_from_model(o.stream[0], t, img, clkKhz)) return false;
    c.det_kb[0] = n48dp2r::kPipe1DetKb; c.det_kb[1] = n48dp2r::kPipe1DetKb;
    return n48dml_run(s, 1u, &c, &mem, &o) == N48DML_OK && n48dp2r::top_ok(o.stream[0], clkKhz);
}
static bool has(const n48dp2r::Table &tb, uint32_t khz) { for (uint32_t i = 0; i < tb.n; ++i) if (tb.m[i].t.pixelClockKHz == khz) return true; return false; }
int main() {
    using namespace n48dp2m;
    // --- the field decoding ---
    uint8_t d[20]; Edid::DetailedTiming t{};
    did(d, false, 995520u, 2560u, 160u, 1440u, 85u, 48u, 32u, 3u, 5u, true, false);
    CHECK(n48edidw::did_timing(d, false, t) && t.pixelClockKHz == 995520u && t.hActive == 2560u && t.hBlank == 160u && t.vActive == 1440u && t.vBlank == 85u && t.hSyncOffset == 48u &&
          t.hSyncWidth == 32u && t.vSyncOffset == 3u && t.vSyncWidth == 5u && t.hSyncPositive && !t.vSyncPositive && !t.interlaced && t.hTotal() == 2720u && t.vTotal() == 1525u);
    CHECK(t.refreshMilliHz() >= 239990u && t.refreshMilliHz() <= 240010u);
    did(d, true, 1318127u, 3840u, 160u, 2160u, 128u, 48u, 32u, 3u, 5u, false, true);     // Type VII: 1 kHz steps
    CHECK(n48edidw::did_timing(d, true, t) && t.pixelClockKHz == 1318127u && t.hActive == 3840u && t.vActive == 2160u && !t.hSyncPositive && t.vSyncPositive);
    did(d, false, 995520u, 2560u, 160u, 1440u, 85u, 48u, 32u, 3u, 5u, true, false, true);
    CHECK(n48edidw::did_timing(d, false, t) && t.interlaced);
    did(d, false, 995520u, 2560u, 80u, 1440u, 85u, 48u, 32u, 3u, 5u, true, false);       // front porch + sync = the whole blank
    CHECK(!n48edidw::did_timing(d, false, t));

    // --- base + CTA (144 Hz) + DisplayID 1.3 (240 Hz, 200 Hz) + a second CTA block (165 Hz) ---
    static uint8_t e[512]; std::memset(e, 0, sizeof(e));
    baseBlock(e, 3u);
    uint8_t *x = e + 128; x[0] = 2; x[1] = 3; x[2] = 4; x[3] = 0;
    dtd(x + 4, 604250u, 2560u, 160u, 1440u, 103u, 48u, 32u, 3u, 5u);                 // 143.97 Hz, 2720 x 1543
    sum(x);
    uint8_t two[60];
    did(two, false, 995520u, 2560u, 160u, 1440u, 85u, 48u, 32u, 3u, 5u, true, false);          // 240 Hz, 2720 x 1525
    did(two + 20, false, 829600u, 2560u, 160u, 1440u, 85u, 48u, 32u, 3u, 5u, true, false);     // 200 Hz
    did(two + 40, false, 414800u, 2560u, 160u, 1440u, 85u, 48u, 32u, 3u, 5u, true, false);     // 100 Hz
    didBlock(e + 256, 0x13, false, two, 3u);
    uint8_t *y = e + 384; y[0] = 2; y[1] = 3; y[2] = 4; y[3] = 0;
    dtd(y + 4, 645000u, 2560u, 80u, 1440u, 41u, 8u, 32u, 3u, 5u);                    // 2640 x 1481, 164.97 Hz
    sum(y);
    Edid::DetailedTiming base{}; uint32_t src = 9u; const uint32_t N = 0x8000u;
    // the firmware lit the DisplayID 240 Hz timing: only the wide reading knows it
    CHECK(!scanned_base(e, 512u, 2560, 1440, 2720, 1525, mOf(995520, 810000), N, 240000u, base, &src) && src == 0u);
    CHECK(scanned_base(e, 512u, 2560, 1440, 2720, 1525, mOf(995520, 810000), N, 240000u, base, &src, true) && src == 7u && base.pixelClockKHz == 995520u);
    // 200 and 240 Hz share the totals: the measured rate decides
    CHECK(!scanned_base(e, 512u, 2560, 1440, 2720, 1525, mOf(995520, 810000), N, 200000u, base, &src, true));      // 240 Hz is too far from the measurement; 200 Hz at this M / N = a 675 MHz link: not a link clock
    CHECK(scanned_base(e, 512u, 2560, 1440, 2720, 1525, mOf(829600, 810000), N, 200000u, base, &src, true) && src == 7u && base.pixelClockKHz == 829600u);
    CHECK(scanned_base(e, 512u, 2560, 1440, 2640, 1481, mOf(645000, 810000), N, 165000u, base, &src, true) && src == 5u && base.pixelClockKHz == 645000u);
    CHECK(!scanned_base(e, 512u, 2560, 1440, 2640, 1481, mOf(645000, 810000), N, 165000u, base, &src));
    CHECK(scanned_base(e, 512u, 2560, 1440, 2720, 1481, mOf(241500, 540000), N, 60000u, base, &src, true) && src == 1u);      // the preferred one stays first
    // for_each_more: the order and the sources
    uint32_t seen[8] = {}, from[8] = {}, k = 0;
    n48edidw::for_each_more(e, 512u, [&](const Edid::DetailedTiming &tt, uint32_t f, uint32_t) { if (k < 8u) { seen[k] = tt.pixelClockKHz; from[k] = f; ++k; } });
    CHECK(k == 4u && seen[0] == 995520u && from[0] == 7u && seen[1] == 829600u && from[1] == 7u && seen[2] == 414800u && from[2] == 7u && seen[3] == 645000u && from[3] == 5u);
    // a shorter read (2 blocks) or a smaller announced count: nothing more
    k = 0; n48edidw::for_each_more(e, 256u, [&](const Edid::DetailedTiming &, uint32_t, uint32_t) { ++k; }); CHECK(k == 0u);
    k = 0; n48edidw::for_each_more(e, 128u, [&](const Edid::DetailedTiming &, uint32_t, uint32_t) { ++k; }); CHECK(k == 0u);
    k = 0; n48edidw::for_each_more(nullptr, 512u, [&](const Edid::DetailedTiming &, uint32_t, uint32_t) { ++k; }); CHECK(k == 0u);
    { uint8_t c[512]; std::memcpy(c, e, 512); c[126] = 2; sum(c); k = 0; n48edidw::for_each_more(c, 512u, [&](const Edid::DetailedTiming &, uint32_t, uint32_t) { ++k; }); CHECK(k == 3u); }
    // a wrong block checksum / a wrong section checksum / a data block longer than the section: skipped, the rest still read
    { uint8_t c[512]; std::memcpy(c, e, 512); c[256 + 127] ^= 1; k = 0; n48edidw::for_each_more(c, 512u, [&](const Edid::DetailedTiming &, uint32_t, uint32_t) { ++k; }); CHECK(k == 1u); }
    { uint8_t c[512]; std::memcpy(c, e, 512); c[256 + 5 + c[256 + 2]] ^= 1; sum(c + 256); k = 0; n48edidw::for_each_more(c, 512u, [&](const Edid::DetailedTiming &, uint32_t, uint32_t) { ++k; }); CHECK(k == 1u); }
    { uint8_t c[512]; std::memcpy(c, e, 512); c[256 + 7] = 120; { uint8_t s = 0; c[256 + 5 + c[256 + 2]] = 0; for (unsigned i = 1; i < 5u + c[256 + 2]; ++i) s += c[256 + i]; c[256 + 5 + c[256 + 2]] = (uint8_t)(0u - s); } sum(c + 256);
      k = 0; n48edidw::for_each_more(c, 512u, [&](const Edid::DetailedTiming &, uint32_t, uint32_t) { ++k; }); CHECK(k == 1u); }
    { uint8_t c[512]; std::memcpy(c, e, 512); c[256 + 2] = 122; sum(c + 256); k = 0; n48edidw::for_each_more(c, 512u, [&](const Edid::DetailedTiming &, uint32_t, uint32_t) { ++k; }); CHECK(k == 1u); }

    // --- DisplayID 2.0 as the FIRST extension (no CTA block at all), Type VII ---
    static uint8_t g[256]; baseBlock(g, 1u);
    uint8_t one[20]; did(one, true, 586589u, 2560u, 80u, 1440u, 103u, 8u, 32u, 3u, 5u, true, true);     // 2640 x 1543: 144.0 Hz
    didBlock(g + 128, 0x20, true, one, 1u);
    CHECK(!scanned_base(g, 256u, 2560, 1440, 2640, 1543, mOf(586589, 810000), N, 144000u, base, &src));
    CHECK(scanned_base(g, 256u, 2560, 1440, 2640, 1543, mOf(586589, 810000), N, 144000u, base, &src, true) && src == 7u && base.pixelClockKHz == 586589u && base.vSyncPositive);
    k = 0; n48edidw::for_each_more(g, 256u, [&](const Edid::DetailedTiming &, uint32_t f, uint32_t) { if (f == 7u) ++k; }); CHECK(k == 1u);

    // --- the builder: wide = false keeps the table bit for bit; wide = true adds the rows (a plan that accepts everything the model type allows) ---
    {
        auto yes = [](const Edid::DetailedTiming &tt, n48dp2r::Image &img) { return plan_at(tt, img, 1200000u); };
        n48dp2r::Table a{}, b{}, c{};
        Edid::DetailedTiming b60{}; CHECK(scanned_base(e, 512u, 2560, 1440, 2720, 1481, mOf(241500, 540000), N, 60000u, b60, &src));
        build_modes_base(e, 512u, b60, 810000u, yes, a);
        build_modes_base(e, 256u, b60, 810000u, yes, b, 0u, true);      // two blocks read: wide finds nothing more
        build_modes_base(e, 512u, b60, 810000u, yes, c, 0u, true);
        CHECK(a.n == b.n && std::memcmp(&a, &b, sizeof(a)) == 0);
        CHECK(a.n == 2u && has(a, 604250u) && !has(a, 995520u) && !has(a, 645000u));
        // 240 / 200 Hz (995 / 830 MHz) are beyond what the model gives ONE pipe: not rows; 100 Hz (DisplayID) and 165 Hz (the second CTA block) are
        CHECK(c.n == 4u && has(c, 604250u) && has(c, 414800u) && has(c, 645000u) && !has(c, 995520u) && !has(c, 829600u));
        CHECK(c.m[0].id == 1u && c.m[1].t.pixelClockKHz == 604250u && c.m[2].t.pixelClockKHz == 414800u && c.m[3].t.pixelClockKHz == 645000u);      // the old rows keep their ids
        // the display clocks decide (main_plan runs the model at the clocks the card has NOW): the RX 9060 XT's 600 MHz floors give 620.689 MHz
        { Edid::DetailedTiming q = c.m[1].t; n48dp2r::Image im{};
          CHECK(plan_at(q, im, 620689u) && !plan_at(q, im, 600000u));                                   // 2560x1440 at 144 Hz, 604.25 MHz
          q = c.m[3].t; CHECK(!plan_at(q, im, 620689u) && !plan_at(q, im, 642857u) && plan_at(q, im, 666666u) && plan_at(q, im, 720000u)); }      // 165 Hz, 645 MHz
        // HBR2 (540 MHz x 4 lanes = 720 MHz of pixels at 24 bit): 240 and 200 Hz do not fit the link
        n48dp2r::Table h{}; build_modes_base(e, 512u, b60, 540000u, yes, h, 0u, true);
        CHECK(has(h, 604250u) && has(h, 645000u) && has(h, 414800u) && h.n == 4u);
        n48dp2r::Table r{}; build_modes_base(e, 512u, b60, 270000u, yes, r, 0u, true);      // HBR: 360 MHz of pixels
        CHECK(r.n == 1u);
    }
    std::printf("%d checks, %d failed\n", checks, bad);
    return bad ? 1 : 0;
}
