// Host test of src/hidpigen.hpp: clang++ -std=c++17 -fsanitize=address,undefined -I src tests/hidpigen_test.cpp && ./a.out
#include <cstdio>
#include <cstdlib>
#include "hidpigen.hpp"
using namespace rdna4hidpi;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)
static void rules(uint32_t w, uint32_t h, const Sizes &s) {
	for (unsigned i = 0; i < s.count; ++i) {
		const Size d = s.size[i];
		CHECK((uint64_t)d.width * h == (uint64_t)d.height * w);        // same aspect
		CHECK(d.width > w && d.height > h);                             // strictly larger
		CHECK(d.width <= 2u * w && d.width <= kMaxW && d.height <= kMaxH);
		CHECK((uint64_t)d.width * d.height * 4u <= kCapBytes);
		CHECK(d.width % 32u == 0u && d.height % 4u == 0u);
		if (i) CHECK(d.width > s.size[i - 1].width);                    // ascending, no duplicates
	}
}
int main() {
	struct P { uint32_t w, h; } panels[] = {
		{1920,1080},{2560,1440},{3840,2160},{2560,1080},{3440,1440},{1920,1200},{2560,1600},{5120,2880},{1680,1050},
		{1600,900},{1440,900},{1280,720},{3840,1600},{5120,1440},{2880,1800},{3024,1964},{7680,4320},{1366,768},{1,1},{0,0}};
	for (const P &p : panels) {
		const Sizes s = sizes_for(p.w, p.h);
		rules(p.w, p.h, s);
		printf("%5ux%-5u -> %u steps:", p.w, p.h, s.count);
		for (unsigned i = 0; i < s.count; ++i) printf(" %ux%u (looks like %ux%u)", s.size[i].width, s.size[i].height, s.size[i].width / 2, s.size[i].height / 2);
		printf("\n");
	}
	// pinned expectations
	{ Sizes s = sizes_for(1920, 1080); CHECK(s.count == 0); }   // 0.0.42: no drawings larger than a 1080p panel
	{ Sizes s = sizes_for(1920, 1200); CHECK(s.count == 0); }
	{ Sizes s = sizes_for(2560, 1440); CHECK(s.count == 0); }   // the monitor's own list below 4K
	{ Sizes s = sizes_for(3440, 1440); CHECK(s.count == 0); }
	{ Sizes s = sizes_for(3840, 2160); CHECK(s.count >= 1); }
	{ Sizes s = sizes_for(3840, 2160); CHECK(s.count >= 3); CHECK(s.size[0].width == 5120 && s.size[0].height == 2880); CHECK(largest(s).width == 6720); }
	{ CHECK(sizes_for(1440, 900).count == 0); CHECK(sizes_for(0, 0).count == 0); CHECK(sizes_for(1, 1).count == 0); }
	{ Sizes s = sizes_for(3840, 2160); CHECK(at(s, 3840, 2160, 0).width == 3840); CHECK(at(s, 3840, 2160, 1).width == s.size[0].width); CHECK(at(s, 3840, 2160, 9).width == 3840); }
	{ Sizes s = sizes_for(2560, 1440); CHECK(at(s, 2560, 1440, 1).width == 2560); }   // no steps: every index is the panel
	CHECK(draw_for(1920, 1080, 1920).width == 3840);   // twice the panel is the upper bound (allowed); the steps never reach it
	CHECK(draw_for(1920, 1080, 1928).width == 0);       // above twice the panel
	CHECK(draw_for(1920, 1080, 960).width == 0);        // not larger than the panel
	printf(fails ? "FAILED %d\n" : "all passed\n", fails);
	return fails ? 1 : 0;
}
