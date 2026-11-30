// RDNA4FB 0.0.33: HiDPI drawing sizes for ANY panel (any monitor, any RDNA4 card). Pure; host-tested (tests/hidpigen_test.cpp).
//
// Until 0.0.32 the main display's drawing sizes were a fixed table for ONE panel (modelist.hpp draw_size: 5120x2880, 6016x3384,
// 6720x3780 for the qualified 3840x2160 monitor), so every other monitor - and every RX 9060 XT - had no HiDPI ("scaled") choices.
// The second display already computes its sizes for any plane (bring-up kext n48dp2m::draw_size, roadmap 884); this is the same idea
// for the main display, with steps that also exist on 1920 / 2560 wide panels.
//
// What a drawing size is: macOS draws that many pixels ("looks like" half of it at 2x) and the presentation path (the Metal bundle)
// brings them down to the panel. Nothing of the link, the timing or the panel changes. The consumers' rules (aux kext 0.0.11, Metal
// bundle 50, the same ones n48dp2m follows): the panel's exact aspect ratio, strictly larger than the panel, at most twice as wide,
// 4 bytes per pixel, at most 128 MiB, at most 7680 x 4320.
//
// The steps: "looks like" widths near 2/3, 3/4, 5/6 and 7/8 of the panel width, each the nearest one (in 8-pixel steps) that gives a
// WHOLE height of the panel's aspect and passes the rules above. The qualified 3840 x 2160 monitor keeps modelist.hpp's fixed table.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace rdna4hidpi {

constexpr unsigned kMaxSizes = 4u;                     // extra drawing sizes at most (ids: rate | index << 4, index 1..4)
constexpr uint64_t kCapBytes = 128ull << 20;           // 128 MiB per drawing (aux kext / Metal bundle rule)
constexpr uint32_t kMaxW = 7680u, kMaxH = 4320u;
// 0.0.42: no steps below 3840 wide. On a 1920 x 1080 monitor macOS lists these drawings as plain resolutions LARGER than the panel
// (3392 x 1908 ... 2560 x 1440 on a 1080p LG, tester screenshot 28 Nov); a real Mac offers scaled sizes only on 4K-class panels.
// Owner: "the monitor's own list" - every narrower panel keeps exactly its EDID modes.
constexpr uint32_t kMinPanelW = 3840u;

struct Size { uint32_t width, height; };
struct Sizes { unsigned count; Size size[kMaxSizes]; };

// The drawing size for a "looks like" width lw on a w x h panel; {0,0} when it breaks a rule.
constexpr Size draw_for(uint32_t w, uint32_t h, uint32_t lw) {
	if (!w || !h || !lw) return Size{0u, 0u};
	const uint64_t lhNum = (uint64_t)lw * h;
	if (lhNum % w) return Size{0u, 0u};                  // the panel's exact aspect ratio: a whole "looks like" height
	const uint64_t lh = lhNum / w, dw = 2ull * lw, dh = 2ull * lh;
	if (dw <= w || dh <= h) return Size{0u, 0u};         // strictly larger than the panel
	if (dw > 2ull * w || dw > kMaxW || dh > kMaxH) return Size{0u, 0u};
	if (lw % 16u || lh % 2u) return Size{0u, 0u};        // a "looks like" size of round numbers (width / 16, even height), as macOS lists them
	if (dw * dh * 4ull > kCapBytes) return Size{0u, 0u};
	return Size{(uint32_t)dw, (uint32_t)dh};
}

// The valid "looks like" width nearest to num/den of the panel width (searching outward in steps of 8 pixels), 0 = none within 1/16 of w.
constexpr uint32_t nearest_lw(uint32_t w, uint32_t h, uint32_t num, uint32_t den) {
	const uint32_t target = (uint32_t)(((uint64_t)w * num + den / 2u) / den) & ~7u;
	const uint32_t reach = w / 16u;
	for (uint32_t d = 0; d <= reach; d += 8u) {
		if (draw_for(w, h, target + d).width) return target + d;
		if (d && target > d && draw_for(w, h, target - d).width) return target - d;
	}
	return 0u;
}

// The steps for a w x h panel, ascending, without duplicates.
inline Sizes sizes_for(uint32_t w, uint32_t h) {
	Sizes s{0u, {}};
	if (w < kMinPanelW || !h) return s;
	static const uint32_t num[] = {2u, 3u, 5u, 7u}, den[] = {3u, 4u, 6u, 8u};
	for (unsigned i = 0; i < 4u && s.count < kMaxSizes; ++i) {
		const uint32_t lw = nearest_lw(w, h, num[i], den[i]);
		if (!lw) continue;
		const Size d = draw_for(w, h, lw);
		if (!d.width || (s.count && d.width <= s.size[s.count - 1u].width)) continue;
		s.size[s.count++] = d;
	}
	return s;
}

// The largest size (the aperture is allocated for it); {0,0} when there is none.
inline Size largest(const Sizes &s) { return s.count ? s.size[s.count - 1u] : Size{0u, 0u}; }
// Size of index 1..count (index 0 = the panel itself).
inline Size at(const Sizes &s, uint32_t w, uint32_t h, uint32_t index) {
	return (index >= 1u && index <= s.count) ? s.size[index - 1u] : Size{w, h};
}

}  // namespace rdna4hidpi
