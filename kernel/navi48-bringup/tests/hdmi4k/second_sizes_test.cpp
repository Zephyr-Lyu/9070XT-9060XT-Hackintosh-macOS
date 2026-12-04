// 0.1.112: the second display lists the EDID's smaller resolutions. Host test with the REAL display model (../dml) and a GB-2717FF's HDMI EDID.
//  (1) a table of other sizes (the HDMI row) takes the base block's standard / established timings (VESA DMT), one per size, nearest 60 Hz;
//      the rows it had before keep their ids; the main display's table (capBytes 0) is unchanged;
//  (2) the smaller DRAWING sizes (1600x900, 1280x720 on a 1080p plane) are listed after the rows, never a size the table has as a real mode.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "navi48_dp2_hdmi_rate_pure.h"
#include "navi48_dp2_modes_pure.h"
static int checks = 0, bad = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; if (bad < 40) std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
using namespace n48dp2r;
static void *al(unsigned long n) { return std::calloc(1, n); }
static void fr(void *p, unsigned long) { std::free(p); }
static bool model_plan(const Edid::DetailedTiming &t, Image &img) {      // the kernel's model_plan (navi48_dp2_model.inc), as hdmi4k_test.cpp
    n48dml_stream s[2]; n48dml_clocks c{};
    s[0] = n48dml_stream{ 3840u, 2160u, 4000u, 2222u, 48u, 3u, 32u, 533250u, 1u, 0u, 0u, 10u, 2u };
    s[1] = n48dml_stream{ t.hActive, t.vActive, t.hTotal(), t.vTotal(), t.hSyncOffset, t.vSyncOffset, t.hSyncWidth, t.pixelClockKHz, 1u, 0u, 0u, 8u, 2u };
    c = n48dml_clocks{ 600000u, { 600000u, 600000u } };
    static n48dml_out o; const n48dml_mem mem = { al, fr };
    if (n48dml_run(s, 2u, &c, &mem, &o) != N48DML_OK || !image_from_model(o.stream[1], t, img)) return false;
    c.det_kb[0] = kPipe1DetKb; c.det_kb[1] = kPipe1DetKb;
    if (n48dml_run(s, 2u, &c, &mem, &o) != N48DML_OK || !top_ok(o.stream[1])) return false;
    s[0] = n48dml_stream{ 3840u, 2160u, 3936u, 2230u, 48u, 3u, 32u, 1404370u, 1u, 1u, 1u, 10u, 3u };
    c = n48dml_clocks{ 750000u, { 750000u, 600000u }, { 448u, kPipe1DetKb } };
    return n48dml_run(s, 2u, &c, &mem, &o) == N48DML_OK && top_ok(o.stream[1]);
}
static const uint8_t kGb[256] = {
0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00, 0x34, 0x81, 0x70, 0x02, 0x01, 0x00, 0x00, 0x00,
0x0b, 0x21, 0x01, 0x03, 0x80, 0x3c, 0x22, 0x78, 0x2a, 0x7a, 0x01, 0xb3, 0x4a, 0x35, 0xb8, 0x25,
0x0e, 0x50, 0x54, 0xa5, 0xcb, 0x00, 0x81, 0x80, 0x81, 0x8f, 0x95, 0x00, 0xa9, 0xc0, 0xb3, 0x00,
0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x02, 0x3a, 0x80, 0x18, 0x71, 0x38, 0x2d, 0x40, 0x58, 0x2c,
0x45, 0x00, 0x55, 0x50, 0x21, 0x00, 0x00, 0x1a, 0x00, 0x00, 0x00, 0xff, 0x00, 0x0a, 0x20, 0x20,
0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x00, 0x00, 0x00, 0xfd, 0x00, 0x30,
0xa5, 0x1e, 0xc3, 0x29, 0x00, 0x0a, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x00, 0x00, 0x00, 0xfc,
0x00, 0x47, 0x42, 0x2d, 0x32, 0x37, 0x31, 0x37, 0x46, 0x46, 0x0a, 0x20, 0x20, 0x20, 0x01, 0x7e,
0x02, 0x03, 0x40, 0xf1, 0x4a, 0x01, 0x03, 0x12, 0x13, 0x04, 0x14, 0x05, 0x1f, 0x90, 0x40, 0x23,
0x09, 0x07, 0x07, 0x83, 0x01, 0x00, 0x00, 0x67, 0x03, 0x0c, 0x00, 0x10, 0x00, 0xb8, 0x44, 0x67,
0xd8, 0x5d, 0xc4, 0x01, 0x78, 0x80, 0x00, 0x6d, 0x1a, 0x00, 0x00, 0x02, 0x01, 0x30, 0xa5, 0xe6,
0x00, 0x00, 0x00, 0x00, 0x00, 0xe3, 0x05, 0xe3, 0x01, 0xe6, 0x06, 0x07, 0x00, 0x60, 0x60, 0x00,
0xcf, 0x70, 0x80, 0xa0, 0x70, 0x38, 0x4d, 0x40, 0x30, 0x20, 0x35, 0x00, 0x55, 0x50, 0x21, 0x00,
0x00, 0x1e, 0x4b, 0x80, 0x80, 0x78, 0x70, 0x38, 0x26, 0x40, 0x18, 0x20, 0x35, 0x00, 0x55, 0x50,
0x21, 0x00, 0x00, 0x1e, 0x4c, 0x98, 0x80, 0xa0, 0x70, 0x38, 0x38, 0x40, 0x30, 0x2c, 0x35, 0x00,
0x55, 0x50, 0x21, 0x00, 0x00, 0x1a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3a
};
static const Mode *find(const Table &tb, uint32_t w, uint32_t h) { for (uint32_t i = 0; i < tb.n; ++i) if (tb.m[i].t.hActive == w && tb.m[i].t.vActive == h) return &tb.m[i]; return nullptr; }
int main() {
    const uint32_t lk = n48dp2hr::link_khz_for(600000u);
    const uint64_t big = (n48dp2m::frame_bytes(3840u, 2160u) + 0xFFFFull) & ~0xFFFFull;
    Table t0{}, t1{};
    n48dp2m::build_modes_base(kGb, 256u, kBootTiming, lk, model_plan, t0);
    n48dp2m::build_modes_base(kGb, 256u, kBootTiming, lk, model_plan, t1, big);
    // (1) main / one size: no DMT rows
    for (uint32_t i = 0; i < t0.n; ++i) CHECK(t0.m[i].source != kSrcStandard && t0.m[i].t.hActive == 1920u);
    CHECK(t0.n == 6u);
    // the HDMI row: the 9 rows of 0.1.111 first, ids unchanged
    const uint32_t old[9][3] = { {1920,1080,60}, {1920,1080,120}, {1920,1080,144}, {1920,1080,165}, {1920,1080,50}, {1920,1080,100}, {640,480,59}, {1280,720,50}, {1280,720,60} };
    CHECK(t1.n >= 9u);
    for (uint32_t i = 0; i < 9u && i < t1.n; ++i) CHECK(t1.m[i].id == i + 1u && t1.m[i].t.hActive == old[i][0] && t1.m[i].t.vActive == old[i][1] && t1.m[i].t.refreshMilliHz() / 1000u == old[i][2] && t1.m[i].source != kSrcStandard);
    // 1680x1050 (standard timing, CVT-RB 119 MHz; DMT 146.25 MHz alike) is NOT a row: the display model answers UNSUPPORTED for a 1680-wide second stream
    CHECK(find(t1, 1680u, 1050u) == nullptr);
    const uint32_t want[5][2] = { {1600,900}, {1440,900}, {1280,1024}, {1024,768}, {800,600} };
    for (auto &w : want) { const Mode *m = find(t1, w[0], w[1]); CHECK(m != nullptr); if (m) { CHECK(m->source == kSrcStandard && m->id > 9u); const uint32_t hz = m->t.refreshMilliHz(); CHECK(hz > 59000u && hz < 61000u); } }
    CHECK(t1.n == 14u && t1.n <= kMaxModes);
    { const Mode *m = find(t1, 1280u, 1024u); CHECK(m && m->t.pixelClockKHz == 108000u && m->t.hTotal() == 1688u && m->t.vTotal() == 1066u); }      // DMT 1280x1024@60
    { const Mode *m = find(t1, 800u, 600u); CHECK(m && m->t.pixelClockKHz == 40000u); }
    // (2) the mode list on the 1080p snapshot
    N48DispSnap s{}; s.w = 1920u; s.h = 1080u; s.pitchBytes = 7680u; s.aperLen = 8294400ull; s.refresh1616 = 60u << 16; s.pixHz = 148500000ull;
    N48DispMode4 r{};
    uint32_t rows = 0; while (n48dp2m::row_x(t1, s, false, rows, &r, big, true)) { CHECK(r.w <= 1920u); ++rows; }
    CHECK(rows == t1.n);      // 1600x900 and 1280x720 are real modes here: no drawing row repeats them
    for (uint32_t i = 0; i < t1.n; ++i) { CHECK(n48dp2m::row_x(t1, s, false, i, &r, big, true)); CHECK(r.w == t1.m[i].t.hActive && r.h == t1.m[i].t.vActive); }
    // a display that lists its own size only (the DisplayPort row of 0.1.111): the drawing sizes come after the rows
    Table td{}; n48dp2m::build_modes_base(kGb, 256u, kBootTiming, lk, model_plan, td);
    uint32_t n900 = 0, n720 = 0, ord = td.n; uint32_t id900 = 0;
    while (n48dp2m::row_x(td, s, false, ord, &r, 0u, true)) {
        CHECK(r.flags == N48_DM4_VALID && r.pitchBytes == r.w * 4u && (uint64_t)r.pitchBytes * r.h <= s.aperLen && n48dp2m::size_of(r.id) >= n48dp2m::kDownFirst);
        if (r.w == 1600u && r.h == 900u) { ++n900; if (n48dp2m::rate_of(r.id) == 1u) id900 = r.id; }
        if (r.w == 1280u && r.h == 720u) ++n720;
        ++ord;
    }
    CHECK(n900 == td.n && n720 == td.n && ord == 3u * td.n);
    CHECK(id900 == (1u | (n48dp2m::kDownFirst << 8)));
    CHECK(n48dp2m::offered_x(td, s, false, id900, 0u, true) && !n48dp2m::offered_x(td, s, false, id900, 0u, false) && !n48dp2m::offered_x(td, s, true, id900));
    CHECK(!n48dp2m::row_x(td, s, false, td.n, &r, 0u, false));      // switched off: the rows alone
    CHECK(!n48dp2m::offered_x(t1, s, false, 1u | (n48dp2m::kDownFirst << 8), big, true));      // 1600x900 is real on the HDMI row: no drawing id
    // the sizes for other planes
    auto d = [](uint32_t w, uint32_t h, uint32_t i) { return n48dp2m::down_size(w, h, i); };
    CHECK(d(2560, 1440, 0).w == 2048u && d(2560, 1440, 1).w == 1920u && d(2560, 1440, 2).w == 1600u && d(2560, 1440, 3).w == 1280u);
    CHECK(d(3840, 2160, 0).w == 0u && d(1920, 1200, 0).w == 1680u && d(1920, 1200, 1).w == 1440u && d(1920, 1200, 2).w == 1280u && d(1920, 1200, 3).w == 1024u);
    CHECK(d(1280, 1024, 0).w == 0u || (d(1280, 1024, 0).w < 1280u));
    // the larger HiDPI steps (884) are unchanged on a 2560 plane
    N48DispSnap q{}; q.w = 2560u; q.h = 1440u;
    CHECK(n48dp2m::step_size(td, 2560u, 1440u, 3u, true, false).w == n48dp2m::draw_size(2560u, 1440u, 3u).w && n48dp2m::step_size(td, 2560u, 1440u, 3u, false, true).w == 0u);
    std::printf("second sizes: %d checks, %d failed (%u rows on the HDMI row, %u on one size)\n", checks, bad, t1.n, td.n);
    return bad ? 1 : 0;
}
