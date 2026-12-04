// 0.1.108: the main display's base timing = the EDID timing OTG0 really scans (n48dp2m::scanned_base). Host test.
// The case: an LG 2560 x 1440 144 Hz monitor lit at 120 Hz by the firmware (XFX RX 9070 XT, 4 Dec 2026): preferred 60 Hz, 144 and 120 Hz in the CTA block.
#include <cstdio>
#include <cstring>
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
// same60: a second base-block timing on the 120 Hz timing's totals at half the pixel clock (60 Hz: 270 MHz link with the same M / N)
static uint32_t make(uint8_t e[256], bool same60) {
    std::memset(e, 0, 256);
    const uint8_t hdr[8] = { 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0 };
    std::memcpy(e, hdr, 8); e[8] = 0x1e; e[9] = 0x6d; e[18] = 1; e[19] = 4; e[20] = 0xb5; e[21] = 60; e[22] = 34; e[24] = 0x0a;
    dtd(e + 54, 241500u, 2560u, 160u, 1440u, 41u, 48u, 32u, 3u, 5u);                 // preferred: 59.951 Hz, 2720 x 1481
    if (same60) dtd(e + 72, 248870u, 2560u, 160u, 1440u, 85u, 48u, 32u, 3u, 5u);     // 59.99 Hz on 2720 x 1525
    for (int k = same60 ? 2 : 1; k < 4; ++k) e[54 + 18 * k + 3] = 0x10;
    e[126] = 1; sum(e);
    uint8_t *x = e + 128; x[0] = 2; x[1] = 3; x[2] = 4; x[3] = 0;
    dtd(x + 4, 604250u, 2560u, 160u, 1440u, 103u, 48u, 32u, 3u, 5u);                 // 143.97 Hz, 2720 x 1543
    dtd(x + 22, 497750u, 2560u, 160u, 1440u, 85u, 48u, 32u, 3u, 5u);                 // 119.998 Hz, 2720 x 1525
    sum(x);
    return 256u;
}
static uint32_t mOf(uint32_t pixKhz, uint32_t linkKhz) { return (uint32_t)((uint64_t)pixKhz * 0x8000u / linkKhz); }
int main() {
    using namespace n48dp2m;
    CHECK(std_link_khz(540000) == 540000u && std_link_khz(535000) == 540000u && std_link_khz(530000) == 0u && std_link_khz(810003) == 810000u && std_link_khz(162000) == 162000u && std_link_khz(270001) == 270000u && std_link_khz(0) == 0u);
    uint8_t e[256]; uint32_t n = make(e, false);
    Edid::DetailedTiming t{}; uint32_t src = 9;
    const uint32_t N = 0x8000u;
    // the firmware lit 120 Hz on an HBR2 link
    CHECK(scanned_base(e, n, 2560, 1440, 2720, 1525, mOf(497750, 540000), N, 120000u, t, &src) && src == 3u && t.pixelClockKHz == 497750u && t.refreshMilliHz() / 1000u == 119u);
    // ... on an HBR3 link
    CHECK(scanned_base(e, n, 2560, 1440, 2720, 1525, mOf(497750, 810000), N, 119700u, t, &src) && src == 3u && t.pixelClockKHz == 497750u);
    // the preferred timing (what 0.1.107 needed)
    CHECK(scanned_base(e, n, 2560, 1440, 2720, 1481, mOf(241500, 540000), N, 60000u, t, &src) && src == 1u && t.pixelClockKHz == 241500u);
    // 144 Hz
    CHECK(scanned_base(e, n, 2560, 1440, 2720, 1543, mOf(604250, 810000), N, 144100u, t, &src) && src == 3u && t.pixelClockKHz == 604250u);
    // totals nobody lists; another size; an M / N that gives no standard link; no M
    CHECK(!scanned_base(e, n, 2560, 1440, 2720, 1500, mOf(497750, 540000), N, 120000u, t, &src) && src == 0u);
    CHECK(!scanned_base(e, n, 1920, 1080, 2720, 1525, mOf(497750, 540000), N, 120000u, t, &src));
    CHECK(!scanned_base(e, n, 2560, 1440, 2720, 1525, mOf(497750, 600000), N, 120000u, t, &src));
    CHECK(!scanned_base(e, n, 2560, 1440, 2720, 1525, 0u, N, 120000u, t, &src));
    // the measured rate must be the timing's: a pipe counting 60 Hz on the 120 Hz timing's totals is not that timing
    CHECK(!scanned_base(e, n, 2560, 1440, 2720, 1525, mOf(497750, 540000), N, 60000u, t, &src));
    // not measured: the totals and the link decide
    CHECK(scanned_base(e, n, 2560, 1440, 2720, 1525, mOf(497750, 540000), N, 0u, t, &src) && t.pixelClockKHz == 497750u);
    // two timings on the same totals, both a standard link with this M / N (60 Hz = 270 MHz, 120 Hz = 540 MHz): the measured rate decides
    n = make(e, true);
    const uint32_t m = mOf(497750, 540000);
    CHECK(std_link_khz((uint64_t)248870u * N / m) == 270000u && std_link_khz((uint64_t)497750u * N / m) == 540000u);
    CHECK(scanned_base(e, n, 2560, 1440, 2720, 1525, m, N, 120000u, t, &src) && src == 3u && t.pixelClockKHz == 497750u);
    CHECK(scanned_base(e, n, 2560, 1440, 2720, 1525, m, N, 60000u, t, &src) && src == 2u && t.pixelClockKHz == 248870u);
    CHECK(scanned_base(e, n, 2560, 1440, 2720, 1525, m, N, 0u, t, &src) && src == 2u);      // not measured: the first listed
    // a one-block EDID: the base block alone
    e[126] = 0; sum(e);
    CHECK(scanned_base(e, 128u, 2560, 1440, 2720, 1481, mOf(241500, 540000), N, 60000u, t, &src) && src == 1u);
    CHECK(!scanned_base(e, 128u, 2560, 1440, 2720, 1543, mOf(604250, 810000), N, 144000u, t, &src));
    CHECK(!scanned_base(nullptr, 0u, 2560, 1440, 2720, 1481, 1u, N, 0u, t, &src) && !scanned_base(e, 64u, 2560, 1440, 2720, 1481, 1u, N, 0u, t, &src));
    std::printf("scanned base: %d checks, %d failed\n", checks, bad);
    return bad != 0;
}
