// Host unit tests for high-refresh paired DP cursor polling, VRR submit unstall,
// and live pixel clock CURSOR_DST_OFFSET scaling (fix/dp-cursor-high-hz-poll).
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "Navi48DpCursor.h"
#include "navi48_dp_cursor_poll_pure.h"
#include "../../dcn41/dcn41_dp_cursor.h"
#include "../../dcn41/dcn41_dp_target.h"

static int gFails = 0;
#define CHECK(cond) do { \
	if (!(cond)) { \
		fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		++gFails; \
	} \
} while (0)

struct FakeRegs {
	uint32_t seg1[0x100]{};
	uint32_t seg2[0x2000]{};
	uint32_t writes = 0;

	FakeRegs() {
		seg1[0x70u] = 0x1186a0u;
		seg1[0x7bu] = 0x120264u;
		seg2[0x527u] = 0x1002u;
		seg2[0x1b4du] = 100u;
	}
};

static bool fake_guard(void *) { return true; }
static void fake_delay(void *, uint32_t) {}

static bool fake_read(void *ctx, uint32_t seg, uint32_t off, uint32_t *out) {
	auto &r = *static_cast<FakeRegs *>(ctx);
	if (seg == 1u && off < 0x100u) { *out = r.seg1[off]; return true; }
	if (seg == 2u && off < 0x2000u) { *out = r.seg2[off]; return true; }
	return false;
}

static bool fake_write(void *ctx, uint32_t seg, uint32_t off, uint32_t val) {
	auto &r = *static_cast<FakeRegs *>(ctx);
	if (seg != 2u || off >= 0x2000u) return false;
	++r.writes;
	if (off == 0x1b89u) {
		// Mirror OTG_MASTER_UPDATE_LOCK REQUEST (bit 0) into STATUS (bit 8).
		r.seg2[off] = (val & 1u) ? 0x101u : 0u;
		return true;
	}
	r.seg2[off] = val;
	return true;
}

static void test_adaptive_sleep_ms() {
	using namespace n48cursorpoll;
	const uint64_t t0 = 5000000000ull; // 5 s

	// Non-private mode always sleeps 50 ms regardless of pending or recency.
	CHECK(sleep_ms(false, false, t0, 0u) == 50u);
	CHECK(sleep_ms(false, true, t0, t0) == 50u);

	// Private mode, idle before any move -> 8 ms.
	CHECK(sleep_ms(true, false, t0, 0u) == 8u);

	// Private mode with pending hardware latch (hw.state == 4) -> 2 ms even if stale.
	CHECK(sleep_ms(true, true, t0, 0u) == 2u);
	CHECK(sleep_ms(true, true, t0 + 1000000000ull, t0) == 2u);

	// Private mode within 100 ms of last move -> 2 ms.
	CHECK(sleep_ms(true, false, t0, t0) == 2u);
	CHECK(sleep_ms(true, false, t0 + 50000000ull, t0) == 2u);
	CHECK(sleep_ms(true, false, t0 + kActiveWindowNs - 1ull, t0) == 2u);

	// Private mode at/past 100 ms stationary -> backs off to 8 ms.
	CHECK(sleep_ms(true, false, t0 + kActiveWindowNs, t0) == 8u);
	CHECK(sleep_ms(true, false, t0 + 500000000ull, t0) == 8u);

	// Defensive non-monotonic timestamp -> 8 ms.
	CHECK(sleep_ms(true, false, t0 - 1ull, t0) == 8u);
}

static void test_vrr_unstall_rules() {
	using namespace n48cursorpoll;

	// Only active on hw.state == 4, !position_only, vrrOn, non-zero seq.
	CHECK(!should_vrr_unstall(3u, false, true, 100u, 101u, 1u, 0u, 0u));
	CHECK(!should_vrr_unstall(5u, false, true, 100u, 101u, 1u, 0u, 0u));
	CHECK(!should_vrr_unstall(4u, true,  true, 100u, 101u, 1u, 0u, 0u));
	CHECK(!should_vrr_unstall(4u, false, false, 100u, 101u, 1u, 0u, 0u));
	CHECK(!should_vrr_unstall(4u, false, true, 100u, 101u, 0u, 0u, 0u));

	// Frame 0 (same frame as submit, line 209 already fired) -> do not duplicate.
	CHECK(!should_vrr_unstall(4u, false, true, 100u, 100u, 10u, 0u, 0u));

	// Frame +1 -> fire once, then suppress repeat polls on the same frame.
	CHECK(should_vrr_unstall(4u, false, true, 100u, 101u, 10u, 0u, 0u));
	CHECK(!should_vrr_unstall(4u, false, true, 100u, 101u, 10u, 10u, 101u));

	// Frame +2 if latch is still pending -> allowed once for the new frame.
	CHECK(should_vrr_unstall(4u, false, true, 100u, 102u, 10u, 10u, 101u));
	CHECK(!should_vrr_unstall(4u, false, true, 100u, 102u, 10u, 10u, 102u));

	// New submit sequence at frame 102 -> delta 0 blocked, delta 1 fires.
	CHECK(!should_vrr_unstall(4u, false, true, 102u, 102u, 11u, 10u, 102u));
	CHECK(should_vrr_unstall(4u, false, true, 102u, 103u, 11u, 10u, 102u));

	// 24-bit OTG frame counter wraparound (0xffffff -> 0x000000).
	CHECK(should_vrr_unstall(4u, false, true, 0xffffffu, 0x000000u, 20u, 0u, 0u));
	CHECK(!should_vrr_unstall(4u, false, true, 0xffffffu, 0x000000u, 20u, 20u, 0u));

	// Upper bits outside 24-bit counter are masked cleanly.
	CHECK(should_vrr_unstall(4u, false, true, 0x1000100u, 0x2000101u, 21u, 0u, 0u));

	// Backwards frame counter (delta >= 0x800000) -> refused.
	CHECK(!should_vrr_unstall(4u, false, true, 100u, 99u, 22u, 0u, 0u));
}

static void test_dcn41_cursor_dst_offset_and_vrr_lifecycle() {
	FakeRegs regs;
	dcn41_dp_cursor hw{};
	dcn41_dp_cursor_io io{ &regs, fake_read, fake_write, fake_guard, fake_delay };
	const uint64_t mc[4] = {
		0x8001000000ull, 0x8001010000ull,
		0x8001020000ull, 0x8001030000ull,
	};

	CHECK(dcn41_dp_cursor_capture_disabled(&hw, &io, mc));
	CHECK(hw.state == 1u && hw.pixel_khz == 0u);

	uint64_t nowUs = 1000000ull;
	CHECK(dcn41_dp_cursor_disable_old(&hw, nowUs));
	CHECK(hw.state == 2u);
	regs.seg2[0x1b4du] = 102u;
	nowUs += 12000ull;
	CHECK(dcn41_dp_cursor_poll(&hw, nowUs));
	CHECK(hw.state == 3u && hw.old_retired);

	// 1. Default pixel_khz == 0 falls back to DCN41_DP_TARGET_PIXEL_KHZ (1097750 kHz).
	const dcn41_dp_cursor_image set0[2] = {
		{ mc[0], 1919u, 500u, 1u, 64u, true },
		{ mc[1], 1000u, 500u, 64u, 64u, true },
	};
	nowUs += 2000ull;
	CHECK(dcn41_dp_cursor_submit(&hw, 0u, set0, 1u, nowUs));
	CHECK(hw.state == 4u && !hw.position_only && hw.frame == 102u);
	CHECK(regs.seg2[0x680u] == (uint32_t)((uint64_t)1919u * 50000u / DCN41_DP_TARGET_PIXEL_KHZ)); // 87
	CHECK(regs.seg2[0x914u] == (uint32_t)((uint64_t)1000u * 50000u / DCN41_DP_TARGET_PIXEL_KHZ)); // 45
	CHECK(regs.seg2[0x680u] == 87u && regs.seg2[0x914u] == 45u);

	// 2. End-to-end VRR unstall across the 2-frame submit wait.
	uint64_t unstallSeq = 0u;
	uint32_t unstallFrame = 0u;
	// Poll at delta == 0: still state 4, no unstall trigger.
	nowUs += 2000ull;
	CHECK(!dcn41_dp_cursor_poll(&hw, nowUs) && hw.state == 4u);
	CHECK(!n48cursorpoll::should_vrr_unstall(
		hw.state, hw.position_only, true, hw.frame, regs.seg2[0x1b4du], hw.sequence, unstallSeq, unstallFrame));

	// Advance OTG0 by 1 frame (delta == 1): poll stays state 4, VRR unstall fires ONCE.
	regs.seg2[0x1b4du] = 103u;
	nowUs += 4000ull;
	CHECK(!dcn41_dp_cursor_poll(&hw, nowUs) && hw.state == 4u);
	CHECK(n48cursorpoll::should_vrr_unstall(
		hw.state, hw.position_only, true, hw.frame, regs.seg2[0x1b4du], hw.sequence, unstallSeq, unstallFrame));
	unstallSeq = hw.sequence;
	unstallFrame = regs.seg2[0x1b4du] & n48cursorpoll::kFrameMask;
	// Repeat 2 ms poll still in frame 103 -> suppressed.
	nowUs += 2000ull;
	CHECK(!dcn41_dp_cursor_poll(&hw, nowUs) && hw.state == 4u);
	CHECK(!n48cursorpoll::should_vrr_unstall(
		hw.state, hw.position_only, true, hw.frame, regs.seg2[0x1b4du], hw.sequence, unstallSeq, unstallFrame));

	// Advance OTG0 to frame 104 (delta == 2): poll completes -> state 3 (idle).
	regs.seg2[0x1b4du] = 104u;
	nowUs += 4000ull;
	CHECK(dcn41_dp_cursor_poll(&hw, nowUs) && hw.state == 3u && hw.active_set == 0u);

	// 3. Live pixel clock at reference 4K@160 Hz (1404370 kHz) on cursor move.
	hw.pixel_khz = 1404370u;
	nowUs += 2000ull;
	CHECK(dcn41_dp_cursor_move(&hw, set0, 2u, nowUs));
	CHECK(hw.state == 4u && hw.position_only);
	CHECK(regs.seg2[0x680u] == 68u && regs.seg2[0x914u] == 35u);
	// Move completes in 1 frame (delta == 1) and never triggers submit unstall.
	regs.seg2[0x1b4du] = 105u;
	nowUs += 6000ull;
	CHECK(dcn41_dp_cursor_poll(&hw, nowUs) && hw.state == 3u);

	// 4. Live pixel clock at 4K@170 Hz (1499400 kHz) on BOTH submit and move.
	hw.pixel_khz = 1499400u;
	const dcn41_dp_cursor_image set1[2] = {
		{ mc[2], 1919u, 600u, 1u, 64u, true },
		{ mc[3], 1000u, 600u, 64u, 64u, true },
	};
	nowUs += 2000ull;
	CHECK(dcn41_dp_cursor_submit(&hw, 1u, set1, 3u, nowUs));
	CHECK(regs.seg2[0x680u] == 63u && regs.seg2[0x914u] == 33u);
	regs.seg2[0x1b4du] = 107u;
	nowUs += 12000ull;
	CHECK(dcn41_dp_cursor_poll(&hw, nowUs) && hw.state == 3u && hw.active_set == 1u);

	nowUs += 2000ull;
	CHECK(dcn41_dp_cursor_move(&hw, set1, 4u, nowUs));
	CHECK(regs.seg2[0x680u] == 63u && regs.seg2[0x914u] == 33u);
	regs.seg2[0x1b4du] = 108u;
	nowUs += 6000ull;
	CHECK(dcn41_dp_cursor_poll(&hw, nowUs) && hw.state == 3u);

	// 5. Below-baseline pixel_khz clamps up to DCN41_DP_TARGET_PIXEL_KHZ (never late / div0).
	hw.pixel_khz = 533250u;
	nowUs += 2000ull;
	CHECK(dcn41_dp_cursor_move(&hw, set1, 5u, nowUs));
	CHECK(regs.seg2[0x680u] == 87u && regs.seg2[0x914u] == 45u);
	regs.seg2[0x1b4du] = 109u;
	nowUs += 6000ull;
	CHECK(dcn41_dp_cursor_poll(&hw, nowUs) && hw.state == 3u);
}

static void test_odm2_hotspot_placement() {
	using namespace n48cursorpoll;
	PipePlace pl[2]{};

	// Invalid dimensions rejected.
	CHECK(!place_odm2(0, 0, 0u, 64u, true, pl));
	CHECK(!place_odm2(0, 0, 64u, 0u, true, pl));
	CHECK(!place_odm2(0, 0, 129u, 64u, true, pl));
	CHECK(!place_odm2(0, 0, 64u, 129u, true, pl));
	CHECK(!place_odm2(0, 0, 64u, 64u, true, nullptr));

	// Hidden cursor disables both pipes.
	CHECK(place_odm2(500, 400, 64u, 64u, false, pl));
	CHECK(!pl[0].visible && !pl[1].visible);

	// Left-only (x < 1920 - w).
	CHECK(place_odm2(500, 400, 64u, 64u, true, pl));
	CHECK(pl[0].visible && pl[0].x == 500u && pl[0].y == 400u && pl[0].hotX == 0u && pl[0].hotY == 0u);
	CHECK(!pl[1].visible);

	// Touching left of seam (x = 1856, w = 64 -> cols 1856..1919): Pipe 0 only.
	CHECK(place_odm2(1856, 400, 64u, 64u, true, pl));
	CHECK(pl[0].visible && pl[0].x == 1856u && pl[0].hotX == 0u);
	CHECK(!pl[1].visible);

	// Straddling seam by 1 px into Pipe 3 (x = 1857, w = 64).
	CHECK(place_odm2(1857, 400, 64u, 64u, true, pl));
	CHECK(pl[0].visible && pl[0].x == 1857u && pl[0].hotX == 0u);
	CHECK(pl[1].visible && pl[1].x == 0u && pl[1].hotX == 63u && pl[1].y == 400u && pl[1].hotY == 0u);

	// Straddling seam centered (x = 1888, y = 1048, w = 64).
	CHECK(place_odm2(1888, 1048, 64u, 64u, true, pl));
	CHECK(pl[0].visible && pl[0].x == 1888u && pl[0].y == 1048u && pl[0].hotX == 0u && pl[0].hotY == 0u);
	CHECK(pl[1].visible && pl[1].x == 0u && pl[1].y == 1048u && pl[1].hotX == 32u && pl[1].hotY == 0u);

	// Straddling seam with 1 px left in Pipe 0 (x = 1919, w = 64).
	CHECK(place_odm2(1919, 400, 64u, 64u, true, pl));
	CHECK(pl[0].visible && pl[0].x == 1919u && pl[0].hotX == 0u);
	CHECK(pl[1].visible && pl[1].x == 0u && pl[1].hotX == 1u);

	// Wholly in right half (x = 1920 and x = 2500).
	CHECK(place_odm2(1920, 400, 64u, 64u, true, pl));
	CHECK(!pl[0].visible);
	CHECK(pl[1].visible && pl[1].x == 0u && pl[1].y == 400u && pl[1].hotX == 0u && pl[1].hotY == 0u);

	CHECK(place_odm2(2500, 400, 64u, 64u, true, pl));
	CHECK(!pl[0].visible);
	CHECK(pl[1].visible && pl[1].x == 580u && pl[1].y == 400u && pl[1].hotX == 0u && pl[1].hotY == 0u);

	// All 4 screen edges + off-screen bounds.
	CHECK(place_odm2(-20, 100, 64u, 64u, true, pl));
	CHECK(pl[0].visible && pl[0].x == 0u && pl[0].hotX == 20u && !pl[1].visible);
	CHECK(place_odm2(-63, 100, 64u, 64u, true, pl));
	CHECK(pl[0].visible && pl[0].x == 0u && pl[0].hotX == 63u && !pl[1].visible);
	CHECK(place_odm2(-64, 100, 64u, 64u, true, pl));
	CHECK(!pl[0].visible && !pl[1].visible);

	CHECK(place_odm2(3820, 100, 64u, 64u, true, pl));
	CHECK(!pl[0].visible && pl[1].visible && pl[1].x == 1900u && pl[1].hotX == 0u);
	CHECK(place_odm2(3839, 100, 64u, 64u, true, pl));
	CHECK(!pl[0].visible && pl[1].visible && pl[1].x == 1919u && pl[1].hotX == 0u);
	CHECK(place_odm2(3840, 100, 64u, 64u, true, pl));
	CHECK(!pl[0].visible && !pl[1].visible);

	CHECK(place_odm2(1900, -10, 64u, 64u, true, pl));
	CHECK(pl[0].visible && pl[0].x == 1900u && pl[0].y == 0u && pl[0].hotX == 0u && pl[0].hotY == 10u);
	CHECK(pl[1].visible && pl[1].x == 0u && pl[1].y == 0u && pl[1].hotX == 20u && pl[1].hotY == 10u);
	CHECK(place_odm2(1900, -64, 64u, 64u, true, pl));
	CHECK(!pl[0].visible && !pl[1].visible);

	CHECK(place_odm2(2500, 2130, 64u, 64u, true, pl));
	CHECK(!pl[0].visible && pl[1].visible && pl[1].x == 580u && pl[1].y == 2130u && pl[1].hotY == 0u);
	CHECK(place_odm2(2500, 2160, 64u, 64u, true, pl));
	CHECK(!pl[0].visible && !pl[1].visible);

	// Extreme signed int32 bounds must never overflow.
	CHECK(place_odm2(INT32_MIN, INT32_MIN, 64u, 64u, true, pl) && !pl[0].visible && !pl[1].visible);
	CHECK(place_odm2(INT32_MAX, INT32_MAX, 64u, 64u, true, pl) && !pl[0].visible && !pl[1].visible);

	// can_move_only stays true whenever imageSequence & uncropped w x h match.
	CHECK(can_move_only(0u, 7u, 64u, 64u, 7u, 64u, 64u));
	CHECK(can_move_only(1u, 7u, 64u, 64u, 7u, 64u, 64u));
	CHECK(!can_move_only(2u, 7u, 64u, 64u, 7u, 64u, 64u));
	CHECK(!can_move_only(0u, 0u, 64u, 64u, 0u, 64u, 64u));
	CHECK(!can_move_only(0u, 7u, 64u, 64u, 8u, 64u, 64u));
	CHECK(!can_move_only(0u, 7u, 64u, 64u, 7u, 32u, 64u));
	CHECK(!can_move_only(0u, 7u, 64u, 64u, 7u, 64u, 32u));
}

static void test_dcn41_hotspot_move_across_seam_and_edges() {
	using namespace n48cursorpoll;
	FakeRegs regs;
	dcn41_dp_cursor hw{};
	dcn41_dp_cursor_io io{ &regs, fake_read, fake_write, fake_guard, fake_delay };
	const uint64_t mc[4] = {
		0x8002000000ull, 0x8002010000ull,
		0x8002020000ull, 0x8002030000ull,
	};

	CHECK(dcn41_dp_cursor_capture_disabled(&hw, &io, mc));
	hw.pixel_khz = 1499400u;
	uint64_t nowUs = 2000000ull;
	CHECK(dcn41_dp_cursor_disable_old(&hw, nowUs));
	regs.seg2[0x1b4du] = 102u;
	nowUs += 12000ull;
	CHECK(dcn41_dp_cursor_poll(&hw, nowUs) && hw.state == 3u);

	auto make_images = [&](unsigned set, int32_t x, int32_t y, uint32_t w, uint32_t h, bool vis, dcn41_dp_cursor_image out[2]) {
		PipePlace pl[2]{};
		CHECK(place_odm2(x, y, w, h, vis, pl));
		for (unsigned i = 0u; i < 2u; ++i)
			out[i] = { mc[set * 2u + i], pl[i].x, pl[i].y, w, h, pl[i].visible, pl[i].hotX, pl[i].hotY };
	};

	// Initial submit in left half (64x64 uncropped on both pipes; Pipe 0 on, Pipe 3 off).
	dcn41_dp_cursor_image img[2]{};
	make_images(0u, 500, 400, 64u, 64u, true, img);
	nowUs += 2000ull;
	CHECK(dcn41_dp_cursor_submit(&hw, 0u, img, 1u, nowUs));
	CHECK((regs.seg2[0x679u] & 1u) == 1u && (regs.seg2[0xcf1u] & 1u) == 1u);
	CHECK((regs.seg2[0x90du] & 1u) == 0u && (regs.seg2[0x1132u] & 1u) == 0u);
	CHECK(regs.seg2[0x67eu] == 0u && regs.seg2[0x912u] == 0u);
	regs.seg2[0x1b4du] = 104u;
	nowUs += 12000ull;
	CHECK(dcn41_dp_cursor_poll(&hw, nowUs) && hw.state == 3u && hw.active_set == 0u);

	// Move across center seam + top edge (x = 1900, y = -10): stays moveOnly (position_only = true, 1 frame!).
	make_images(0u, 1900, -10, 64u, 64u, true, img);
	nowUs += 2000ull;
	CHECK(dcn41_dp_cursor_move(&hw, img, 2u, nowUs));
	CHECK(hw.state == 4u && hw.position_only);
	CHECK(regs.seg2[0x67du] == (1900u << 15));
	CHECK(regs.seg2[0x67eu] == 10u);
	CHECK(regs.seg2[0x911u] == 0u);
	CHECK(regs.seg2[0x912u] == ((20u << 16) | 10u));
	CHECK((regs.seg2[0x679u] & 1u) == 1u && (regs.seg2[0xcf1u] & 1u) == 1u);
	CHECK((regs.seg2[0x90du] & 1u) == 1u && (regs.seg2[0x1132u] & 1u) == 1u);
	regs.seg2[0x1b4du] = 105u;
	nowUs += 6000ull;
	CHECK(dcn41_dp_cursor_poll(&hw, nowUs) && hw.state == 3u);

	// Move wholly into right half + bottom edge (x = 2500, y = 2130): Pipe 0 off, Pipe 3 on, hotspot cleared.
	make_images(0u, 2500, 2130, 64u, 64u, true, img);
	nowUs += 2000ull;
	CHECK(dcn41_dp_cursor_move(&hw, img, 3u, nowUs));
	CHECK(hw.state == 4u && hw.position_only);
	CHECK((regs.seg2[0x679u] & 1u) == 0u && (regs.seg2[0xcf1u] & 1u) == 0u);
	CHECK((regs.seg2[0x90du] & 1u) == 1u && (regs.seg2[0x1132u] & 1u) == 1u);
	CHECK(regs.seg2[0x911u] == ((580u << 15) | 2130u));
	CHECK(regs.seg2[0x67eu] == 0u && regs.seg2[0x912u] == 0u);
	regs.seg2[0x1b4du] = 106u;
	nowUs += 6000ull;
	CHECK(dcn41_dp_cursor_poll(&hw, nowUs) && hw.state == 3u);

	// Move to right screen edge (x = 3820, y = 100): hardware right-clips (1900 + 64 > 1920 allowed!).
	make_images(0u, 3820, 100, 64u, 64u, true, img);
	nowUs += 2000ull;
	CHECK(dcn41_dp_cursor_move(&hw, img, 4u, nowUs));
	CHECK(regs.seg2[0x911u] == ((1900u << 15) | 100u));
	regs.seg2[0x1b4du] = 107u;
	nowUs += 6000ull;
	CHECK(dcn41_dp_cursor_poll(&hw, nowUs) && hw.state == 3u);

	// Out-of-bounds hot_x / hot_y rejected before touching hardware.
	dcn41_dp_cursor_image badImg[2] = { img[0], img[1] };
	badImg[1].hot_x = 64u;
	CHECK(!dcn41_dp_cursor_move(&hw, badImg, 5u, nowUs + 2000ull) && hw.state == 3u);
	badImg[1].hot_x = 0u;
	badImg[1].hot_y = 64u;
	CHECK(!dcn41_dp_cursor_move(&hw, badImg, 5u, nowUs + 2000ull) && hw.state == 3u);
}

static void test_cursor_meta_snapshot_fast_path() {
	n48cursor::Store store{};
	uint32_t img[4 * 4];
	for (unsigned i = 0; i < 16; ++i) img[i] = 0xff112233u + i;
	CHECK(store.image(img, 4u, 4u));
	CHECK(store.position(1900, 500, true));

	n48cursor::Snapshot snap{};
	snap.frame.pixels[0] = 0xdeadbeefu;
	snap.frame.pixels[n48cursor::Pixels - 1u] = 0xcafebabeu;

	n48cursor::MetaSnapshot meta{};
	meta.oldMc = 0x8000100000ull;
	meta.hardwareReady = 1u;
	meta.hardwareMode = 2u;
	meta.oldWidth = 64u;
	meta.oldHeight = 64u;
	meta.storageDisjoint = 1u;
	meta.source = n48cursor::LegacyHardware;
	meta.ownership = n48cursor::PrivateHardware;
	n48cursor::fill_meta(meta.frame, store.frame);
	n48cursor::apply_meta(snap, meta);

	// Metadata fields updated, 64 KiB pixel buffer completely untouched.
	CHECK(snap.version == n48cursor::Version && snap.size == sizeof(snap));
	CHECK(snap.oldMc == 0x8000100000ull && snap.storageDisjoint == 1u);
	CHECK(snap.source == n48cursor::LegacyHardware && snap.ownership == n48cursor::PrivateHardware);
	CHECK(snap.frame.sequence == 2u && snap.frame.imageSequence == 1u);
	CHECK(snap.frame.x == 1900 && snap.frame.y == 500 && snap.frame.width == 4u && snap.frame.height == 4u);
	CHECK(snap.frame.visible == 1u && snap.frame.valid == 1u);
	CHECK(snap.frame.pixels[0] == 0xdeadbeefu && snap.frame.pixels[n48cursor::Pixels - 1u] == 0xcafebabeu);

	// Position-only change keeps imageSequence invariant -> moveOnly == true (skips full 64 KiB pull).
	CHECK(n48cursorpoll::can_move_only(0u, 1u, 4u, 4u, snap.frame.imageSequence, snap.frame.width, snap.frame.height));

	// Show/hide toggle keeps imageSequence invariant -> still moveOnly == true.
	CHECK(store.position(1900, 500, false));
	n48cursor::fill_meta(meta.frame, store.frame);
	n48cursor::apply_meta(snap, meta);
	CHECK(snap.frame.sequence == 3u && snap.frame.imageSequence == 1u && snap.frame.visible == 0u);
	CHECK(n48cursorpoll::can_move_only(0u, 1u, 4u, 4u, snap.frame.imageSequence, snap.frame.width, snap.frame.height));

	// New cursor shape advances imageSequence -> moveOnly == false (triggers full 64 KiB pull).
	CHECK(store.image(img, 4u, 4u));
	n48cursor::fill_meta(meta.frame, store.frame);
	n48cursor::apply_meta(snap, meta);
	CHECK(snap.frame.sequence == 4u && snap.frame.imageSequence == 4u);
	CHECK(!n48cursorpoll::can_move_only(0u, 1u, 4u, 4u, snap.frame.imageSequence, snap.frame.width, snap.frame.height));
}

int main() {
	test_adaptive_sleep_ms();
	test_vrr_unstall_rules();
	test_dcn41_cursor_dst_offset_and_vrr_lifecycle();
	test_odm2_hotspot_placement();
	test_dcn41_hotspot_move_across_seam_and_edges();
	test_cursor_meta_snapshot_fast_path();
	if (gFails) {
		fprintf(stderr, "dp_cursor_poll_test: %d failure(s)\n", gFails);
		return 1;
	}
	printf("dp_cursor_poll_test: all checks passed\n");
	return 0;
}
