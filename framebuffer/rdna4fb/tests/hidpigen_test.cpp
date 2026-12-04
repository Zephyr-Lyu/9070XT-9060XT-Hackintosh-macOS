// Host test of src/hidpigen.hpp: clang++ -std=c++17 -fsanitize=address,undefined -I src tests/hidpigen_test.cpp && ./a.out
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include "hidpigen.hpp"
using namespace rdna4hidpi;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)
static void rules(uint32_t w, uint32_t h, const Sizes &s) {
	for (unsigned i = 0; i < s.count; ++i) {
		const Size d = s.size[i];
		CHECK((uint64_t)d.width * h == (uint64_t)d.height * w);        // same aspect
		if (w >= kMinPanelW) {                                          // HiDPI steps: larger
			CHECK(d.width > w && d.height > h);
			CHECK(d.width <= 2u * w && d.width <= kMaxW && d.height <= kMaxH);
			CHECK(d.width % 32u == 0u && d.height % 4u == 0u);
		} else {                                                        // 0.0.47: plain smaller resolutions
			CHECK(d.width < w && d.height < h && d.width * 3u >= w && d.width >= 1024u && d.height >= 600u);
			CHECK(d.width % 4u == 0u && d.height % 2u == 0u);
		}
		CHECK((uint64_t)d.width * d.height * 4u <= kCapBytes);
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
	// 0.0.47: below 3840 wide = the usual smaller resolutions of the panel's aspect (no drawings larger than the panel: 0.0.42 stays)
	auto is = [](const Sizes &s, std::initializer_list<Size> want) { if (s.count != want.size()) return false; unsigned i = 0; for (const Size &x : want) { if (s.size[i].width != x.width || s.size[i].height != x.height) return false; ++i; } return true; };
	CHECK(is(sizes_for(2560, 1440), {{1280, 720}, {1600, 900}, {1920, 1080}, {2048, 1152}}));
	CHECK(is(sizes_for(1920, 1080), {{1280, 720}, {1600, 900}}));
	CHECK(is(sizes_for(1920, 1200), {{1024, 640}, {1280, 800}, {1440, 900}, {1680, 1050}}));
	CHECK(is(sizes_for(2560, 1600), {{1280, 800}, {1440, 900}, {1680, 1050}, {1920, 1200}}));
	CHECK(is(sizes_for(3440, 1440), {{1720, 720}, {2580, 1080}}));
	CHECK(is(sizes_for(2560, 1080), {{1920, 810}}));
	CHECK(is(sizes_for(1600, 900), {{1280, 720}}));
	CHECK(sizes_for(1280, 720).count == 0);
	CHECK(sizes_for(1366, 768).count == 0 || largest(sizes_for(1366, 768)).width < 1366);
	CHECK(!down_ok(2560, 1440, 2560, 1440) && !down_ok(2560, 1440, 3200, 1800) && !down_ok(2560, 1440, 1024, 576) && down_ok(2560, 1440, 1920, 1080) && !down_ok(2560, 1440, 1920, 1200));
	CHECK(down_sizes_for(3840, 2160).count == 0 && down_sizes_for(0, 0).count == 0);
	{ Sizes s = sizes_for(3840, 2160); CHECK(s.count >= 1); }
	{ Sizes s = sizes_for(3840, 2160); CHECK(s.count >= 3); CHECK(s.size[0].width == 5120 && s.size[0].height == 2880); CHECK(largest(s).width == 6720); }
	{ CHECK(sizes_for(0, 0).count == 0); CHECK(sizes_for(1, 1).count == 0); }
	{ Sizes s = sizes_for(3840, 2160); CHECK(at(s, 3840, 2160, 0).width == 3840); CHECK(at(s, 3840, 2160, 1).width == s.size[0].width); CHECK(at(s, 3840, 2160, 9).width == 3840); }
	{ Sizes s = sizes_for(2560, 1440); CHECK(at(s, 2560, 1440, 1).width == 1280 && at(s, 2560, 1440, 4).width == 2048 && at(s, 2560, 1440, 5).width == 2560 && at(s, 2560, 1440, 0).width == 2560); }
	CHECK(draw_for(1920, 1080, 1920).width == 3840);   // twice the panel is the upper bound (allowed); the steps never reach it
	CHECK(draw_for(1920, 1080, 1928).width == 0);       // above twice the panel
	CHECK(draw_for(1920, 1080, 960).width == 0);        // not larger than the panel
	printf(fails ? "FAILED %d\n" : "all passed\n", fails);
	return fails ? 1 : 0;
}
