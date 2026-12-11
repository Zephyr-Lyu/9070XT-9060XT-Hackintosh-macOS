// Host unit tests for generalized private mode V2 protocol (Navi48DpMode2.h)
// and coordinator frame-rate verification (navi48_dp160_coordinator.h) across 120/144/160/165/170 Hz.
#include <cstdio>
#include <cstdint>
#include "Navi48DpMode2.h"
#include "dcn/navi48_dp160_coordinator.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)

int main() {
    n48fbw::Message owner{};
    owner.lease = 7u; owner.generation = 2u; owner.count = 3u;
    for (unsigned i = 0; i < 3u; ++i) {
        owner.ranges[i] = { 0x10000000ull + i * 0x4000000ull, 3840ull * 2160ull * 4ull };
    }

    const uint32_t rates[] = { 120u, 144u, 160u, 165u, 170u };
    for (uint32_t hz : rates) {
        n48fbw::Gate gate;
        gate.ready();
        CHECK(gate.begin());
        n48dpmode2::Control ctrl;
        CHECK(ctrl.bind(owner));

        // Publish high rate with matching 1 s OTG frame counts succeeds.
        n48dpmode2::Request pub{};
        pub.op = n48dpmode2::Publish160;
        pub.owner = owner;
        pub.milliHz = hz * 1000u;
        pub.windowUs = 1000000u;
        pub.measuredAtNs = 5000000000ull;
        pub.mainDelta = hz;
        pub.hdmiDelta = 165u;
        CHECK(ctrl.apply(pub, 5100000000ull, gate));
        CHECK(ctrl.phase() == n48dpmode2::Live160 && ctrl.milliHz() == hz * 1000u);

        // Coordinator rate() agrees for the same window.
        CHECK(n48dp160::rate(1000u, 1000u + hz, 1000000u, hz));
        CHECK(!n48dp160::rate(1000u, 1000u + hz + 5u, 1000000u, hz));

        // Return to 60 Hz with measured 60 frames succeeds.
        n48dpmode2::Request ret{};
        ret.op = n48dpmode2::Publish60;
        ret.owner = owner;
        ret.milliHz = 60000u;
        ret.windowUs = 1000000u;
        ret.measuredAtNs = 8000000000ull;
        ret.mainDelta = 60u;
        ret.hdmiDelta = 165u;
        CHECK(ctrl.apply(ret, 8100000000ull, gate));
        CHECK(ctrl.phase() == n48dpmode2::Returned60 && ctrl.milliHz() == 60000u);
    }

    // Rejections: mismatched delta, stale timestamp, out-of-bounds rate (90 Hz, 300 Hz), unmeasured.
    {
        n48fbw::Gate gate; gate.ready(); CHECK(gate.begin());
        n48dpmode2::Control ctrl; CHECK(ctrl.bind(owner));
        n48dpmode2::Request bad{};
        bad.op = n48dpmode2::Publish160; bad.owner = owner;
        bad.milliHz = 170000u; bad.windowUs = 1000000u; bad.measuredAtNs = 5000000000ull;
        bad.mainDelta = 160u; bad.hdmiDelta = 165u; // claims 170 but measured 160
        CHECK(!ctrl.apply(bad, 5100000000ull, gate));

        bad.mainDelta = 170u;
        CHECK(!ctrl.apply(bad, 8000000000ull, gate)); // stale (> 2 s)

        bad.milliHz = 90000u; bad.mainDelta = 90u;
        CHECK(!ctrl.apply(bad, 5100000000ull, gate)); // below 100 Hz

        bad.milliHz = 300000u; bad.mainDelta = 300u;
        CHECK(!ctrl.apply(bad, 5100000000ull, gate)); // above 240 Hz
    }

    std::printf("dp_mode2_test: %s\n", fails ? "FAILED" : "ok");
    return fails ? 1 : 0;
}
