// 0.0.47: the hardware cursor while macOS draws SMALLER than the panel (cursorscale.hpp with num > den). clang++ -std=c++17 -I src
#include <cstdio>
#include <cstring>
#include "cursorscale.hpp"
using namespace rdna4cursor;
static int fails = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { printf("FAIL %d %s\n", __LINE__, #c); ++fails; } } while (0)
int main() {
	// ratios: panel / drawing
	{ Ratio r = ratio(2560, 1920); CHECK(r.num == 4 && r.den == 3 && scaling(r)); }
	{ Ratio r = ratio(2560, 1280); CHECK(r.num == 2 && r.den == 1); }
	{ Ratio r = ratio(1920, 1600); CHECK(r.num == 6 && r.den == 5); }
	{ Ratio r = ratio(3840, 5120); CHECK(r.num == 3 && r.den == 4); }                    // the HiDPI case, as before
	{ Ratio r = ratio(2560, 2560); CHECK(!scaling(r)); r = ratio(2560, 800); CHECK(!scaling(r)); r = ratio(0, 5); CHECK(!scaling(r)); r = ratio(1920, 3848); CHECK(!scaling(r)); }
	// positions: drawing pixels -> panel pixels
	{ const Ratio r{4, 3}; CHECK(position(1919, r) == 2558 && position(0, r) == 0 && position(-3, r) == -4 && position(-1, r) == -2 && position(3, r) == 4); }
	// an image twice as large: every texel becomes 2 x 2 of itself (an area average of one texel is that texel)
	{
		uint32_t src[4 * 3], dst[64 * 64]; for (unsigned i = 0; i < 12; ++i) src[i] = 0xff000000u | (i * 0x111111u);
		uint32_t ow = 0, oh = 0;
		CHECK(image(src, 4, 3, Ratio{2, 1}, dst, 64, &ow, &oh) && ow == 8 && oh == 6);
		bool same = true; for (unsigned y = 0; y < 6; ++y) for (unsigned x = 0; x < 8; ++x) if (dst[y * 8 + x] != src[(y / 2) * 4 + x / 2]) same = false;
		CHECK(same);
	}
	// 4/3: 3 texels -> 4; a uniform image stays uniform, the size is ceil(n * 4 / 3), edges keep full weight where the source covers them
	{
		uint32_t src[32 * 32], dst[128 * 128]; for (unsigned i = 0; i < 32 * 32; ++i) src[i] = 0x80402010u;
		uint32_t ow = 0, oh = 0;
		CHECK(image(src, 32, 32, Ratio{4, 3}, dst, 128, &ow, &oh) && ow == 43 && oh == 43);
		bool uni = true; for (unsigned y = 0; y < 42; ++y) for (unsigned x = 0; x < 42; ++x) if (dst[y * 43 + x] != 0x80402010u) uni = false;
		CHECK(uni);
		CHECK((dst[42] >> 24) <= 0x80u);                                 // the last column is partly outside the source: never brighter
	}
	// the cap: an enlarged image that does not fit is refused (the caller then answers "unsupported": macOS draws the pointer itself)
	{ static uint32_t src[100 * 100], dst[128 * 128]; uint32_t ow = 0, oh = 0; CHECK(!image(src, 100, 100, Ratio{2, 1}, dst, 128, &ow, &oh)); CHECK(image(src, 64, 64, Ratio{2, 1}, dst, 128, &ow, &oh) && ow == 128); }
	{ uint32_t s1 = 0, d1[16]; uint32_t ow = 0, oh = 0; CHECK(!image(&s1, 1, 1, Ratio{4, 1}, d1, 4, &ow, &oh)); }      // beyond 3x: refused
	// a reduction is exactly what it was
	{ uint32_t src[16], dst[16]; for (unsigned i = 0; i < 16; ++i) src[i] = 0xff000000u | i; uint32_t ow = 0, oh = 0; CHECK(image(src, 4, 4, Ratio{3, 4}, dst, 4, &ow, &oh) && ow == 3 && oh == 3); }
	printf("cursor scale up: %d checks, %d failed\n", checks, fails);
	return fails != 0;
}
