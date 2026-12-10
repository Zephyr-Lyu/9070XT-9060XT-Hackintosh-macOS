// Option 4, stage 4d: the second display's cursor on both halves (navi48_dp2_cursor_pair_pure.h).
#include "../../src/dcn/navi48_dp2_cursor_pair_pure.h"
#include <cstdio>
using namespace n48d2c;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { ++fails; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
int main() {
    // Pipe 1's registers are the ones navi48_dp2_cursor.inc always wrote; pipe 3's the 4K engine's (dcn41_dp_cursor.c base/cm/settings/mall).
    constexpr Regs p1 = regs(1u), p3 = regs(3u);
    CHECK(p1.ctl == 0x755u && p1.addr == 0x756u && p1.addrHi == 0x757u && p1.size == 0x758u && p1.pos == 0x759u && p1.hot == 0x75au && p1.dst == 0x75cu);
    CHECK(p1.set == 0x72fu && p1.mall == 0x6d3u && p1.cm == 0xe5cu && p1.fpG == 0xe5fu && p1.fpRB == 0xe60u && p1.mat == 0xe61u);
    CHECK(p3.ctl == 0x90du && p3.dst == 0x90du + 7u && p3.set == 0x8e7u && p3.mall == 0x88bu && p3.cm == 0x1132u && p3.fpG == 0x1135u && p3.mat == 0x1137u);
    CHECK(has(p3, 0x90eu) && !has(p3, 0x755u) && !has(p1, 0x90du) && !has(p1, 0x75bu));   // 0x75b (stereo) is never written

    // Single: the whole plane on pipe 1, the same arithmetic as before 4d.
    constexpr Layout s = layout(false, 3840u);
    CHECK(s.count == 1u && s.pipe[0] == 1u && s.width[0] == 3840u);
    Place a = place(100, 200, 32u, 32u, 2160u, 0u, 3840u, true, 600000u);
    CHECK(a.visible && a.pos == ((200u) | (100u << 15)) && a.hot == 0u && a.dst == 100u * 100000u / 600000u);
    a = place(-10, -5, 32u, 32u, 2160u, 0u, 3840u, true, 600000u);
    CHECK(a.visible && a.pos == 0u && a.hot == ((10u << 16) | 5u));
    CHECK(!place(-32, 0, 32u, 32u, 2160u, 0u, 3840u, true, 600000u).visible);
    CHECK(!place(3840, 0, 32u, 32u, 2160u, 0u, 3840u, true, 600000u).visible);
    CHECK(!place(10, 2160, 32u, 32u, 2160u, 0u, 3840u, true, 600000u).visible);
    CHECK(!place(10, 10, 32u, 32u, 2160u, 0u, 3840u, false, 600000u).visible);
    CHECK(!place(10, 10, 0u, 32u, 2160u, 0u, 3840u, true, 600000u).visible);

    // Paired: pipe 1 the left half, pipe 3 the right half, each in its own coordinates.
    constexpr Layout d = layout(true, 3840u);
    CHECK(d.count == 2u && d.pipe[0] == 1u && d.pipe[1] == 3u && d.start[1] == 1920u && d.width[0] == 1920u && d.width[1] == 1920u);
    CHECK(layout(true, 3841u).count == 1u && layout(true, 0u).count == 1u);
    auto both = [&](int32_t x, int32_t y, Place &l, Place &r) {
        l = place(x, y, 64u, 64u, 2160u, d.start[0], d.width[0], true, 600000u);
        r = place(x, y, 64u, 64u, 2160u, d.start[1], d.width[1], true, 600000u);
    };
    Place l{}, r{};
    both(100, 50, l, r);   // in the left half only
    CHECK(l.visible && l.pos == (50u | (100u << 15)) && !r.visible);
    both(2000, 50, l, r);  // in the right half only: pipe 3 at 80
    CHECK(!l.visible && r.visible && r.pos == (50u | (80u << 15)) && r.hot == 0u && r.dst == 80u * 100000u / 600000u);
    both(1900, 50, l, r);  // across the seam: the left pipe at 1900 (clipped by its own width), the right pipe at 0 with 20 hidden
    CHECK(l.visible && l.pos == (50u | (1900u << 15)) && r.visible && r.pos == 50u && r.hot == (20u << 16));
    both(1920 - 64, 0, l, r);   // ends exactly at the seam: nothing on the right
    CHECK(l.visible && !r.visible);
    both(1919, -3, l, r);   // one column on the left, the rest on the right, partly above the top
    CHECK(l.visible && l.hot == 3u && r.visible && r.hot == ((1u << 16) | 3u) && r.pos == 0u);
    both(3839, 0, l, r);
    CHECK(!l.visible && r.visible && r.pos == (1919u << 15));
    both(3840, 0, l, r);
    CHECK(!l.visible && !r.visible);
    // Every column of the plane lands on exactly one pipe for a 1-pixel-wide cursor.
    unsigned bad = 0;
    for (int32_t x = -1; x <= 3840; ++x) {
        const bool L = place(x, 0, 1u, 1u, 2160u, 0u, 1920u, true, 600000u).visible, R = place(x, 0, 1u, 1u, 2160u, 1920u, 1920u, true, 600000u).visible;
        const bool on = x >= 0 && x < 3840;
        if ((L + R) != (on ? 1 : 0) || (on && L != (x < 1920))) ++bad;
    }
    CHECK(bad == 0u);

    CHECK(change(false, false) == Change::None && change(true, true) == Change::None);
    CHECK(change(false, true) == Change::Reprogram && change(true, false) == Change::OffRight);
    std::printf("%s\n", fails ? "FAILED" : "d2 cursor pair: ok");
    return fails ? 1 : 0;
}
