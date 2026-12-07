#pragma once
#include <stdint.h>
#include <stddef.h>
// RDNA4FB 0.0.58: Variable modes (DisplayPort Adaptive-Sync). Pure; host-tested (tests/vrrmodes_test.cpp).
//
// CoreDisplay (Tahoe) counts a display Adaptive-Sync capable when the EDID's base block says digital DisplayPort (byte 20 & 0x8f ==
// 0x85) with continuous frequency (byte 24 bit 0) and the framebuffer's IOFBTimingRange has kIORangeSupportsVRR (0x10 in
// supportedSyncFlags); a mode is Variable when its timing carries verticalBlankingExtension (lines down to the range's bottom).
// CoreDisplay installs no variable timings of its own on a display it counts as HDR-capable (RX4Darwin's finding, docs/freesync-plan.md),
// so the driver lists its own: a copy of every 160 Hz mode (each drawing size) with kVrrBit set, and, with the HDR twins, an HDR10
// twin of each copy (kVrrBit | kHdrTwinBit). The copies come FIRST in the list: CoreDisplay restores a saved mode by what it looks
// like, and a copy looks like its fixed mode. Selecting a copy runs its fixed mode; the bring-up kext turns the variable range on
// (Navi48DpVrr.h) while the link is live at 160 Hz.
namespace rdna4vrr {
constexpr uint32_t kVrrBit = 0x200u;            // above the HDR twin bit (0x100) of hdrcaps.hpp
constexpr uint32_t kRangeSupportsVRR = 0x10u;   // IOFBTimingRange supportedSyncFlags (not in the public SDK)
inline bool is_vrr(uint32_t id) { return (id & 0x80000000u) == 0u && (id & kVrrBit) != 0u; }
inline uint32_t strip(uint32_t id) { return is_vrr(id) ? (id & ~kVrrBit) : id; }
struct Range { uint32_t minHz, maxHz; };
// The EDID's display range limits descriptor (tag 0xfd) and the base-block rules CoreDisplay checks. false = not Adaptive-Sync.
inline bool edid_range(const uint8_t *e, size_t len, Range *out) {
	if (!e || len < 128 || !out) return false;
	if (e[0] != 0x00 || e[1] != 0xff || e[7] != 0x00) return false;
	if ((e[20] & 0x8fu) != 0x85u) return false;    // digital, DisplayPort
	if (!(e[24] & 0x01u)) return false;             // continuous frequency
	for (size_t d = 54; d + 18 <= 126; d += 18) {
		const uint8_t *p = e + d;
		if (p[0] || p[1] || p[2] || p[3] != 0xfd) continue;
		const uint8_t flags = p[4];
		const uint32_t vmin = p[5] + ((flags & 0x01u) ? 255u : 0u);   // EDID 1.4: +255 offsets for the vertical rates
		const uint32_t vmax = p[6] + ((flags & 0x02u) ? 255u : 0u);
		if (vmin < 24u || vmax <= vmin) return false;
		*out = Range{vmin, vmax};
		return true;
	}
	return false;
}
// The blanking extension (lines) for a fixed timing down to minHz: what verticalBlankingExtension carries.
inline uint32_t extension(uint64_t pixelHz, uint32_t hTotal, uint32_t vTotal, uint32_t minHz) {
	if (!pixelHz || !hTotal || !vTotal || !minHz) return 0;
	const uint64_t lines = pixelHz / (static_cast<uint64_t>(hTotal) * minHz);
	return lines > vTotal ? static_cast<uint32_t>(lines - vTotal) : 0u;
}
// A mode at `modeHz` gets a Variable copy when the range reaches it (CoreDisplay's own rule: within 1 Hz of the range's top).
inline bool copy_rate(uint32_t modeHz, const Range &r) { return modeHz > r.minHz && modeHz <= r.maxHz + 1u && modeHz + 1u >= r.maxHz; }
}
