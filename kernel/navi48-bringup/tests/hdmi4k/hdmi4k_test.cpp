// 0.1.106: HDMI 4K60 on the second-display slot's HDMI row (RX 9070 / 9070 XT). Host test with the REAL display model (../dml):
// the table lists 3840x2160@60 (CTA VIC 97, 594 MHz) only with the plane's buffers as the cap; the mode list shows it only with the buffers;
// the HDMI plan 1080p60 -> 4K60 carries the four plane-size steps, scrambling + SCDC, and the way back carries the 1080p sizes.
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
static int runs = 0;
// the kernel's model_plan (navi48_dp2_model.inc), the same three runs
static bool model_plan(const Edid::DetailedTiming &t, Image &img) {
    n48dml_stream s[2]; n48dml_clocks c{};
    s[0] = n48dml_stream{ 3840u, 2160u, 4000u, 2222u, 48u, 3u, 32u, 533250u, 1u, 0u, 0u, 10u, 2u };
    s[1] = n48dml_stream{ t.hActive, t.vActive, t.hTotal(), t.vTotal(), t.hSyncOffset, t.vSyncOffset, t.hSyncWidth, t.pixelClockKHz, 1u, 0u, 0u, 8u, 2u };
    c = n48dml_clocks{ 600000u, { 600000u, 600000u } };
    static n48dml_out o; const n48dml_mem mem = { al, fr };
    ++runs;
    if (n48dml_run(s, 2u, &c, &mem, &o) != N48DML_OK || !image_from_model(o.stream[1], t, img)) return false;
    c.det_kb[0] = kPipe1DetKb; c.det_kb[1] = kPipe1DetKb;
    if (n48dml_run(s, 2u, &c, &mem, &o) != N48DML_OK || !top_ok(o.stream[1])) return false;
    s[0] = n48dml_stream{ 3840u, 2160u, 3936u, 2230u, 48u, 3u, 32u, 1404370u, 1u, 1u, 1u, 10u, 3u };
    c = n48dml_clocks{ 750000u, { 750000u, 600000u }, { 448u, kPipe1DetKb } };
    return n48dml_run(s, 2u, &c, &mem, &o) == N48DML_OK && top_ok(o.stream[1]);
}
static void checksum(uint8_t *b) { uint8_t s = 0; for (int i = 0; i < 127; ++i) s += b[i]; b[127] = (uint8_t)(0u - s); }
// an HDMI 2.0 monitor: preferred 1080p60, CTA video codes 16 (1080p60), 4 (720p60), 97 (2160p60), 95 (2160p30)
static uint32_t make_edid(uint8_t e[256]) {
    std::memset(e, 0, 256);
    const uint8_t hdr[8] = { 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0 };
    std::memcpy(e, hdr, 8); e[8] = 0x06; e[9] = 0xb3; e[10] = 0x34; e[11] = 0x12; e[18] = 1; e[19] = 3; e[20] = 0x80; e[21] = 60; e[22] = 34; e[24] = 0x0a;
    const uint8_t dtd[18] = { 0x02, 0x3a, 0x80, 0x18, 0x71, 0x38, 0x2d, 0x40, 0x58, 0x2c, 0x45, 0x00, 0x56, 0x50, 0x21, 0x00, 0x00, 0x1e };
    std::memcpy(e + 54, dtd, 18);
    for (int d = 1; d < 4; ++d) { uint8_t *p = e + 54 + 18 * d; p[3] = 0x10; }
    e[126] = 1; checksum(e);
    uint8_t *x = e + 128;
    x[0] = 0x02; x[1] = 3; x[3] = 0x40;
    const uint8_t vdb[] = { (2u << 5) | 4u, 16, 4, 97, 95 };
    std::memcpy(x + 4, vdb, sizeof vdb); x[2] = (uint8_t)(4 + sizeof vdb);
    checksum(x);
    return 256u;
}
static ModeSet::Plan scratch; static Plan plan, back;
int main() {
    uint8_t e[256]; const uint32_t el = make_edid(e);
    const uint32_t lk = n48dp2hr::link_khz_for(600000u);
    const uint64_t big = (n48dp2m::frame_bytes(3840u, 2160u) + 0xFFFFull) & ~0xFFFFull;
    CHECK(big == 0x1FB0000ull);
    Table t0{}, t1{}, t8{};
    n48dp2m::build_modes_base(e, el, kBootTiming, lk, model_plan, t0);
    n48dp2m::build_modes_base(e, el, kBootTiming, lk, model_plan, t1, big);
    n48dp2m::build_modes_base(e, el, kBootTiming, lk, model_plan, t8, 8323072ull);      // the 1080p buffers (0.1.105 idle slot): no 4K
    auto find4k = [](const Table &tb, uint32_t hz) -> const Mode * { for (uint32_t i = 0; i < tb.n; ++i) if (tb.m[i].t.hActive == 3840u && tb.m[i].t.vActive == 2160u && tb.m[i].t.refreshMilliHz() / 1000u == hz) return &tb.m[i]; return nullptr; };
    CHECK(find4k(t0, 60) == nullptr); CHECK(find4k(t8, 60) == nullptr);
    const Mode *m4 = find4k(t1, 60);
    CHECK(m4 != nullptr);
    if (!m4) { std::printf("hdmi4k: %d checks, %d failed (no 4K60 row, %u rows, %d model runs)\n", checks, bad, t1.n, runs); return 1; }
    CHECK(m4->t.pixelClockKHz == 594000u && m4->t.hTotal() == 4400u && m4->t.vTotal() == 2250u && m4->vic == 97u);
    CHECK(find4k(t1, 30) != nullptr);
    CHECK(t1.m[0].id == 1u && t1.m[0].t.hActive == 1920u);
    for (uint32_t i = 0; i < t0.n; ++i) CHECK(t1.m[i].id == t0.m[i].id && same_raster(t1.m[i].t, t0.m[i].t));      // the 1080p rows keep their ids
    // the mode list macOS reads: a 1080p snapshot (aperture = one 1080p frame)
    N48DispSnap s{}; s.w = 1920u; s.h = 1080u; s.pitchBytes = 7680u; s.aperLen = 8294400ull; s.refresh1616 = 60u << 16; s.pixHz = 148500000ull;
    uint32_t ord4 = 0xffffffffu;
    for (uint32_t i = 0; i < t1.n; ++i) if (t1.m[i].id == m4->id) ord4 = i;
    N48DispMode4 r{};
    CHECK(!n48dp2m::row_x(t1, s, true, ord4, &r));                       // without the buffers: not listed (0.1.105)
    CHECK(n48dp2m::row_x(t1, s, true, ord4, &r, big));
    CHECK(r.w == 3840u && r.h == 2160u && r.pitchBytes == 15360u && r.flags == N48_DM4_VALID && r.pixHz == 594000000ull);
    // the aux framebuffer's rule for a row larger than the snapshot (acc019 n48accel_pure.h fb4_is_draw_row): same aspect, <= twice as wide, 4 bytes a pixel
    CHECK(r.w > s.w && r.h > s.h && r.w <= 2u * s.w && (uint64_t)r.w * s.h == (uint64_t)r.h * s.w && r.pitchBytes == r.w * 4u);
    CHECK(!n48dp2m::offered_x(t1, s, true, m4->id) && n48dp2m::offered_x(t1, s, true, m4->id, big));
    CHECK(n48dp2m::offered_x(t1, s, true, 1u, big));
    // the plan 1080p60 -> 4K60 on the HDMI row, with the plane's new size
    Image b60{}; CHECK(model_plan(kBootTiming, b60));
    n48d1_geom ng{}, og{};
    CHECK(mode_geom(t1, m4->id, &b60, ng) && ng.surf.w == 3840u && ng.surf.h == 2160u && ng.frame_bytes <= big && ng.surf.pitch_px == 3839u);
    CHECK(mode_geom(t1, 1u, &b60, og) && og.surf.w == 1920u);
    ModeSet::Step ex[kSizeSteps], exb[kSizeSteps];
    const uint32_t nex = size_steps(ng, ex), nexb = size_steps(og, exb);
    CHECK(size_differs(t1, m4->id, 1u));
    CHECK(n48dp2hr::build(t1, m4->id, 1u, &b60, true, 600000u, scratch, plan) == Why::Ok);      // as before: without the size steps
    const uint32_t nPlain = plan.count;
    CHECK(n48dp2hr::build(t1, m4->id, 1u, &b60, false, 600000u, scratch, plan, ex, nex) == Why::Clock);      // no SCDC: no 594 MHz
    CHECK(n48dp2hr::build(t1, m4->id, 1u, &b60, true, 340000u, scratch, plan, ex, nex) == Why::Clock);       // a sink promising 340 MHz
    CHECK(n48dp2hr::build(t1, m4->id, 1u, &b60, true, 600000u, scratch, plan, ex, nex) == Why::Ok);
    CHECK(plan.count == nPlain + kSizeSteps && plan.pix_khz == 594000u && plan.htotal == 4400u && plan.vtotal == 2250u);
    uint32_t scdc = 0, sz = 0, lockAt = 0, unlockAt = 0, pitchV = 0;
    for (unsigned i = 0; i < plan.count; ++i) {
        const ModeSet::Step &st = plan.steps[i].op;
        if (st.op == ModeSet::Op::Scdc) { ++scdc; CHECK(st.value == 3u); }
        if (st.what && !std::strcmp(st.what, "update lock")) lockAt = i;
        if (st.what && !std::strcmp(st.what, "update unlock")) unlockAt = i;
        if (st.what && std::strstr(st.what, "(new size)")) { ++sz; CHECK(i > lockAt && lockAt != 0u); if (address(st) == N48D2_HUBPREQ1_DCSURF_SURFACE_PITCH) pitchV = st.value; }
    }
    CHECK(scdc == 1u && sz == kSizeSteps && unlockAt > lockAt && pitchV == 3839u);
    for (unsigned i = 0; i < plan.count; ++i) if (plan.steps[i].op.what && std::strstr(plan.steps[i].op.what, "(new size)")) CHECK(i < unlockAt);
    CHECK(n48dp2hr::build(t1, 1u, m4->id, &b60, true, 600000u, scratch, back, exb, nexb) == Why::Ok);
    uint32_t pitchB = 0, scdcB = 0;
    for (unsigned i = 0; i < back.count; ++i) { const ModeSet::Step &st = back.steps[i].op; if (st.op == ModeSet::Op::Scdc) { ++scdcB; CHECK(st.value == 0u); } if (st.what && std::strstr(st.what, "(new size)") && address(st) == N48D2_HUBPREQ1_DCSURF_SURFACE_PITCH) pitchB = st.value; }
    CHECK(pitchB == 1919u && scdcB == 1u && back.pix_khz == 148500u);
    // the display clock the model asks for 4K60 on one pipe (the rate path's guard: 1.045 x the pixel clock)
    CHECK((594000ull * 1045ull + 999ull) / 1000ull == 620730ull && 620730ull > 600000ull && 620730ull < 750000ull);
    CHECK((389880ull * 1045ull + 999ull) / 1000ull < 600000ull);      // the 1080p rates never meet the guard
    std::printf("hdmi4k: %d checks, %d failed (%u rows with the buffers, %u without; %d model runs)\n", checks, bad, t1.n, t0.n, runs);
    return bad ? 1 : 0;
}
