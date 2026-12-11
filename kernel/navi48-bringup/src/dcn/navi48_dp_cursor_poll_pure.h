#pragma once
// Pure decision helpers for the high-refresh paired DP hardware cursor consumer
// (navi48_dcn_scan.inc / navi48_dp_cursor_runtime.inc). Host-tested with no kernel headers.
#include <stdint.h>

namespace n48cursorpoll {

// Adaptive watchdog sleep intervals for the paired DP cursor consumer:
// - 2 ms while a cursor move/submit is in flight (hw.state == 4) or occurred within
//   the last 100 ms, so the consumer wakes within ~2-2.5 ms of every 160/165/170 Hz
//   VUPDATE (5.88-6.25 ms frame period) instead of beating against an 8 ms poll.
// - 8 ms once stationary for >= 100 ms (preserves idle CPU/power parity).
// - 50 ms when not driving the private ODM 2:1 high-refresh cursor path.
static constexpr uint32_t kActiveMs       = 2u;
static constexpr uint32_t kIdleMs         = 8u;
static constexpr uint32_t kNonPrivateMs   = 50u;
static constexpr uint64_t kActiveWindowNs = 100000000ull; // 100 ms

static constexpr uint32_t kFrameMask      = 0xffffffu;
static constexpr uint32_t kFrameBackwards = 0x800000u;

static inline uint32_t sleep_ms(bool movingPrivate, bool pending, uint64_t nowNs, uint64_t lastMoveNs) {
	if (!movingPrivate) return kNonPrivateMs;
	if (pending) return kActiveMs;
	if (lastMoveNs != 0u && nowNs >= lastMoveNs && (nowNs - lastMoveNs) < kActiveWindowNs)
		return kActiveMs;
	return kIdleMs;
}

// While a full cursor submit (position_only == false, e.g. shape change or ODM 2:1
// center-seam crossing) is waiting in hw.state == 4 for delta >= 2 OTG frames, VRR
// (Adaptive-Sync) only received a manual trigger on the submit frame (delta == 0).
// Once OTG advances to delta >= 1, fire one manual trigger per distinct OTG frame so
// frame 2 does not stretch down to the VRR floor (e.g. 48 Hz / 20.83 ms).
static inline bool should_vrr_unstall(
	unsigned hwState,
	bool positionOnly,
	bool vrrOn,
	uint32_t startFrame,
	uint32_t curFrame,
	uint64_t hwSequence,
	uint64_t lastUnstallSeq,
	uint32_t lastUnstallFrame) {
	if (hwState != 4u || positionOnly || !vrrOn || hwSequence == 0u) return false;
	const uint32_t cur = curFrame & kFrameMask;
	const uint32_t delta = (cur - (startFrame & kFrameMask)) & kFrameMask;
	if (delta == 0u || delta >= kFrameBackwards) return false;
	if (lastUnstallSeq == hwSequence && lastUnstallFrame == cur) return false;
	return true;
}

// Per-pipe hardware cursor placement for ODM 2:1 3840x2160 (Pipe 0 = [0, 1920),
// Pipe 3 = [1920, 3840), height = [0, 2160)). Uses DCN 4.01 hardware
// CURSOR_HOT_SPOT (hotX in [23:16], hotY in [7:0]) and hardware right/bottom
// viewport clipping so the uncropped w x h bitmap stays invariant across x = 1920
// and all 4 screen edges (eliminating software-crop VRAM uploads during moves).
struct PipePlace {
	uint32_t x;
	uint32_t y;
	uint32_t hotX;
	uint32_t hotY;
	bool visible;
};

static inline bool place_odm2(int32_t x, int32_t y, uint32_t w, uint32_t h, bool want, PipePlace out[2]) {
	if (!out || !w || !h || w > 128u || h > 128u) return false;
	out[0] = PipePlace{ 0u, 0u, 0u, 0u, false };
	out[1] = PipePlace{ 0u, 0u, 0u, 0u, false };
	if (!want) return true;
	for (unsigned i = 0u; i < 2u; ++i) {
		const int64_t start = i ? 1920 : 0;
		const int64_t lx = (int64_t)x - start;
		const int64_t ly = (int64_t)y;
		uint32_t px = 0u, py = 0u, hx = 0u, hy = 0u;
		if (lx < 0) {
			if (-lx >= (int64_t)w) continue;
			hx = (uint32_t)(-lx);
		} else {
			if (lx >= 1920) continue;
			px = (uint32_t)lx;
		}
		if (ly < 0) {
			if (-ly >= (int64_t)h) continue;
			hy = (uint32_t)(-ly);
		} else {
			if (ly >= 2160) continue;
			py = (uint32_t)ly;
		}
		out[i] = PipePlace{ px, py, hx, hy, true };
	}
	return true;
}

static inline bool can_move_only(
	unsigned activeSet,
	uint64_t loadedImgSeq,
	uint32_t loadedW,
	uint32_t loadedH,
	uint64_t frameImgSeq,
	uint32_t frameW,
	uint32_t frameH) {
	return activeSet < 2u && loadedImgSeq != 0u && loadedImgSeq == frameImgSeq &&
	       loadedW == frameW && loadedH == frameH;
}

} // namespace n48cursorpoll
