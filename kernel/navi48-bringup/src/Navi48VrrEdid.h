#pragma once
#include <stdint.h>
#include <stddef.h>
// 0.1.149: the Adaptive-Sync rules CoreDisplay applies to a monitor's EDID (RDNA4FB src/vrrmodes.hpp, the same rules), for the second
// DisplayPort display's Variable rows (Navi48DisplayNub.cpp) and the aux framebuffer that lists them. Pure; host-tested with RDNA4FB's test.
namespace n48vrredid {
constexpr uint32_t kRowBit = 0x1000u;        // a Variable row of the second display = its fixed row's id | kRowBit (ids keep rate | step << 8 below it)
struct Range { uint32_t minHz, maxHz; };
// digital DisplayPort (byte 20 & 0x8f == 0x85), continuous frequency (byte 24 bit 0), a range limits descriptor (0xfd) with its rates
inline bool edid_range(const uint8_t *e, size_t len, Range *out) {
	if (!e || len < 128 || !out) return false;
	if (e[0] != 0x00 || e[1] != 0xff || e[7] != 0x00) return false;
	if ((e[20] & 0x8fu) != 0x85u) return false;
	if (!(e[24] & 0x01u)) return false;
	for (size_t d = 54; d + 18 <= 126; d += 18) {
		const uint8_t *p = e + d;
		if (p[0] || p[1] || p[2] || p[3] != 0xfd) continue;
		const uint8_t flags = p[4];
		const uint32_t vmin = p[5] + ((flags & 0x01u) ? 255u : 0u), vmax = p[6] + ((flags & 0x02u) ? 255u : 0u);
		if (vmin < 24u || vmax <= vmin) return false;
		*out = Range{vmin, vmax};
		return true;
	}
	return false;
}
// a fixed rate at the top of the range (CoreDisplay: within 1 Hz)
inline bool copy_rate(uint32_t modeHz, const Range &r) { return modeHz > r.minHz && modeHz <= r.maxHz + 1u && modeHz + 1u >= r.maxHz; }
// the blanking extension (lines) of a fixed timing down to minHz
inline uint32_t extension(uint64_t pixelHz, uint32_t hTotal, uint32_t vTotal, uint32_t minHz) {
	if (!pixelHz || !hTotal || !vTotal || !minHz) return 0;
	const uint64_t lines = pixelHz / (static_cast<uint64_t>(hTotal) * minHz);
	return lines > vTotal ? static_cast<uint32_t>(lines - vTotal) : 0u;
}
}
