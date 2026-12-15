// Host unit tests for event-driven dpWantTick re-arm rules (Navi48DpWant.h & dcn/navi48_dp4k_pure.h).
#include <cstdio>
#include <cstdint>
#include "Navi48DpWant.h"
#include "dcn/navi48_dp4k_pure.h"
#include "amd/native_s1c_pure.h"

static int gChecks = 0, gFails = 0;
#define CHECK(c) do { ++gChecks; if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++gFails; } } while (0)

int main() {
	// 1. Steady-state idle: rate settled (or ended/dropped) and HDR idle -> 0 ms (do NOT re-arm!).
	CHECK(n48dpwant::tick_rearm_delay_ms(false, false, false, false, false, false, 0u) == 0u);
	// Closing or S3 hold -> 0 ms (woken event-driven on S3 release).
	CHECK(n48dpwant::tick_rearm_delay_ms(true, false, true, true, true, false, 500u) == 0u);
	CHECK(n48dpwant::tick_rearm_delay_ms(false, true, true, true, true, false, 500u) == 0u);

	// 2. Pending rate transition or boot high-rate plan -> 500 ms.
	CHECK(n48dpwant::tick_rearm_delay_ms(false, false, false, true, false, false, 0u) == 500u);
	CHECK(n48dpwant::tick_rearm_delay_ms(false, false, false, false, true, false, 0u) == 500u);
	// No-sink wait pauses polling until HPD watcher fires dpWantRetrain().
	CHECK(n48dpwant::tick_rearm_delay_ms(false, false, false, false, true, true, 0u) == 0u);
	// Early RDNA4FB boot discovery retry -> 1000 ms.
	CHECK(n48dpwant::tick_rearm_delay_ms(false, false, true, false, false, false, 0u) == 1000u);

	// 3. Active HDR 2s SDR notice or post-transition HDR hold -> re-arms for HDR even after rate ended!
	CHECK(n48dpwant::tick_rearm_delay_ms(false, false, false, false, false, false, 750u) == 750u);
	CHECK(n48dpwant::tick_rearm_delay_ms(false, false, false, false, false, false, 150u) == 150u);
	// Both rate and HDR pending -> picks the shorter deadline.
	CHECK(n48dpwant::tick_rearm_delay_ms(false, false, false, false, true, false, 200u) == 200u);
	CHECK(n48dpwant::tick_rearm_delay_ms(false, false, false, false, true, false, 1000u) == 500u);

	// 4. n48dpwant::Reconciler::pending() stops once live matches wanted, or after ended()/dropped().
	{
		n48dpwant::Reconciler rec;
		n48dpwant::Want w{};
		w.active = 1u; w.milliHz = 160000u; w.changes = 1u; w.changedAtNs = 1000ull;
		CHECK(!rec.pending(w, n48dpwant::Link::Live160)); // Steady 160 Hz -> 0 Hz idle!
		CHECK(rec.pending(w, n48dpwant::Link::Live120));  // Needs Return60 -> Round160
		CHECK(rec.pending(w, n48dpwant::Link::Returned60));
		CHECK(rec.pending(w, n48dpwant::Link::Busy));

		w.milliHz = 60000u; w.changes = 2u;
		CHECK(!rec.pending(w, n48dpwant::Link::Returned60)); // Steady 60 Hz -> 0 Hz idle!
		CHECK(!rec.pending(w, n48dpwant::Link::Boot60));

		// Terminal failure rc=3 (ended) stops polling permanently for this boot.
		w.milliHz = 160000u; w.changes = 3u;
		const auto act = rec.decide(w, n48dpwant::Link::Returned60, 5000000000ull);
		CHECK(act == n48dpwant::Act::Round160);
		rec.result(act, 3u, 5000000000ull);
		CHECK(rec.ended());
		CHECK(!rec.pending(w, n48dpwant::Link::Returned60));
	}

	// 5. n48dp4k::Reconciler::pending() stops once liveId == wantId, or after ended()/dropped().
	{
		n48dp4k::Reconciler rec;
		CHECK(!rec.pending(3u, n48dp4k::LinkState::LiveHigh, 3u)); // Steady 4K 170 Hz -> 0 Hz idle!
		CHECK(rec.pending(2u, n48dp4k::LinkState::LiveHigh, 3u));  // Wants different high rate
		CHECK(rec.pending(1u, n48dp4k::LinkState::LiveHigh, 3u));  // Wants 60 Hz return
		CHECK(!rec.pending(1u, n48dp4k::LinkState::Returned60, 1u)); // Steady 4K 60 Hz -> 0 Hz idle!
		CHECK(rec.pending(3u, n48dp4k::LinkState::Returned60, 1u));  // Wants 4K 170 Hz round
	}

	// 6. WindowServer close scanout zeroing must run ONLY on actual system halt/power-off/restart,
	//    never on user-space WindowServer crash or logout.
	{
		using n48native::s1c::ws_close_should_zero_scanout;
		CHECK(!ws_close_should_zero_scanout(true, false, false)); // WS crash / logout -> NO zero!
		CHECK(ws_close_should_zero_scanout(true, false, true));   // Actual shutdown -> zero once
		CHECK(!ws_close_should_zero_scanout(true, true, true));   // Already blanked -> idempotent
		CHECK(!ws_close_should_zero_scanout(false, false, true)); // Non-WS app close -> NO zero
	}

	std::printf("dp_want_tick_test: %d checks, %d failed\n", gChecks, gFails);
	return gFails ? 1 : 0;
}
