// cursorscale.hpp — 0.0.15 (roadmap-4k160 B2a): the hardware cursor while macOS draws LARGER than the panel.
//
// With a drawing size above the panel (5120 x 2880 on 3840 x 2160) the desktop is brought down to the panel in the
// presentation path (Metal 44). The hardware cursor does not go through that path: macOS hands the driver the cursor
// image and its position in DRAWING pixels, and the cursor plane works in PANEL pixels. Both are therefore scaled by
// panel / drawing (3/4) at the driver's entry, before anything stores or programs them:
//   position: floor(v * num / den), signed (the hotspot-adjusted top-left may be negative at the top / left edge);
//   image:    an exact area (box) average. Destination pixel d covers the source span [d*den/num, (d+1)*den/num);
//             every source texel contributes by its overlap, per channel. The data is premultiplied ARGB (cursor mode
//             2), so averaging channels independently is the correct resampling; outside the source is transparent.
// Pure integer code, no kernel types: host-tested by tests-host/cursorscale_test.cpp.
#pragma once
#include <stdint.h>

namespace rdna4cursor {

struct Ratio { uint32_t num, den; };   // panel / drawing; {1,1} = no scaling

// The ratio for a drawing width over a panel width. Anything that is not a real reduction (or is beyond 1/2, which the
// mode list never publishes) is no scaling.
// 0.0.47: a drawing SMALLER than the panel (a plain lower resolution, hidpigen.hpp down_sizes_for; never below a third of the panel) is an
// enlargement: num > den. The position and the image code below are the same arithmetic (an area average is exact in both directions).
inline Ratio ratio(uint32_t panelWidth, uint32_t drawWidth) {
	if (panelWidth == 0 || drawWidth == 0 || drawWidth == panelWidth || drawWidth > panelWidth * 2u || drawWidth * 3u < panelWidth) return Ratio{1, 1};
	uint32_t a = panelWidth, b = drawWidth;
	while (b) { const uint32_t t = a % b; a = b; b = t; }   // reduce: 3840 / 5120 -> 3 / 4
	return Ratio{panelWidth / a, drawWidth / a};
}
inline bool scaling(Ratio r) { return r.num != r.den; }

inline int32_t position(int32_t v, Ratio r) {
	const int64_t p = static_cast<int64_t>(v) * static_cast<int64_t>(r.num), d = static_cast<int64_t>(r.den);
	int64_t q = p / d;
	if ((p % d) != 0 && p < 0) q--;                          // floor, not truncation toward zero
	return static_cast<int32_t>(q);
}
// ceil(n * num / den), at least 1 for a non-empty source
inline uint32_t length(uint32_t n, Ratio r) {
	if (n == 0) return 0;
	const uint64_t v = (static_cast<uint64_t>(n) * r.num + r.den - 1u) / r.den;
	return v ? static_cast<uint32_t>(v) : 1u;
}

// src: w x h tightly packed ARGB. dst: capacity cap x cap texels, written tightly packed at (*ow) x (*oh).
// Returns false (nothing written) when the result would not fit or the input is empty.
inline bool image(const uint32_t *src, uint32_t w, uint32_t h, Ratio r, uint32_t *dst, uint32_t cap, uint32_t *ow, uint32_t *oh) {
	if (!src || !dst || !ow || !oh || w == 0 || h == 0 || r.num == 0 || r.den == 0 || r.num > 3u * r.den) return false;      // 0.0.47: also an enlargement (up to 3x)
	const uint32_t dw = length(w, r), dh = length(h, r);
	if (dw > cap || dh > cap) return false;
	// Work in units of 1/num source texel: source texel s spans [s*num, (s+1)*num), destination d spans [d*den, (d+1)*den).
	const uint64_t total = static_cast<uint64_t>(r.den) * r.den;
	for (uint32_t dy = 0; dy < dh; dy++) {
		const uint64_t y0 = static_cast<uint64_t>(dy) * r.den, y1 = y0 + r.den;
		for (uint32_t dx = 0; dx < dw; dx++) {
			const uint64_t x0 = static_cast<uint64_t>(dx) * r.den, x1 = x0 + r.den;
			uint64_t acc[4] = {0, 0, 0, 0};
			for (uint64_t sy = y0 / r.num; sy * r.num < y1 && sy < h; sy++) {
				const uint64_t a = sy * r.num, b = a + r.num;
				const uint64_t wy = (b < y1 ? b : y1) - (a > y0 ? a : y0);
				for (uint64_t sx = x0 / r.num; sx * r.num < x1 && sx < w; sx++) {
					const uint64_t c = sx * r.num, e = c + r.num;
					const uint64_t wt = wy * ((e < x1 ? e : x1) - (c > x0 ? c : x0));
					const uint32_t px = src[sy * w + sx];
					acc[0] += wt * (px & 0xffu); acc[1] += wt * ((px >> 8) & 0xffu);
					acc[2] += wt * ((px >> 16) & 0xffu); acc[3] += wt * (px >> 24);
				}
			}
			uint32_t out = 0;
			for (int ch = 0; ch < 4; ch++) out |= static_cast<uint32_t>((acc[ch] + total / 2u) / total) << (8 * ch);
			dst[dy * dw + dx] = out;
		}
	}
	*ow = dw; *oh = dh;
	return true;
}

} // namespace rdna4cursor
