// Opt-in HDMI-mode initial bring-up for the dual-display HDMI row (dp2e).
// Verifies init_dig_mode() and connect_steps() for kDviMode (regression guard) and kHdmiMode (mode bits == 3).
#include <cstdio>
#include <cstring>
#include "navi48_dp2_hdmi_pure.h"
#include "navi48_dp2_hdmi_rate_pure.h"

static int checks = 0, bad = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)

int main() {
    using namespace n48dp2h;
    CHECK(kHdmiMode == 3u);
    CHECK(kHdmiMode == n48dp2hr::kHdmiMode);
    CHECK(kDviMode == 2u);

    // Truth table: HDMI mode only when both opt-in and EDID HDMI audio are true.
    CHECK(init_dig_mode(false, false) == kDviMode);
    CHECK(init_dig_mode(false, true) == kDviMode);
    CHECK(init_dig_mode(true, false) == kDviMode);
    CHECK(init_dig_mode(true, true) == kHdmiMode);

    const Route *routes[] = { &kRouteD, &kRouteC, &kRouteB };
    for (const Route *r : routes) {
        Step def[kConnectSteps]{}, dvi[kConnectSteps]{}, hdmi[kConnectSteps]{}, badMode[kConnectSteps]{};
        connect_steps(def, *r);
        connect_steps(dvi, *r, kDviMode);
        connect_steps(hdmi, *r, kHdmiMode);
        connect_steps(badMode, *r, 0u);

        uint32_t modeDiffs = 0u;
        for (uint32_t i = 0; i < kConnectSteps; ++i) {
            // Default, explicit kDviMode, and invalid mode must match step-for-step.
            CHECK(def[i].abs == dvi[i].abs && def[i].mask == dvi[i].mask && def[i].val == dvi[i].val && std::strcmp(def[i].what, dvi[i].what) == 0);
            CHECK(def[i].abs == badMode[i].abs && def[i].mask == badMode[i].mask && def[i].val == badMode[i].val && std::strcmp(def[i].what, badMode[i].what) == 0);

            // kHdmiMode differs ONLY in DIG_FE_CLK_CNTL.DIG_FE_MODE (2 -> 3).
            CHECK(hdmi[i].abs == dvi[i].abs && hdmi[i].mask == dvi[i].mask && std::strcmp(hdmi[i].what, dvi[i].what) == 0);
            if (hdmi[i].val != dvi[i].val) {
                ++modeDiffs;
                CHECK(hdmi[i].abs == r->feClkCntl);
                CHECK(hdmi[i].mask == N48D2_DIG_FE_MODE_MASK);
                CHECK(dvi[i].val == N48D2_DVI_MODE);
                CHECK(hdmi[i].val == 3u);
            }
        }
        CHECK(modeDiffs == 1u);
    }

    std::printf("dp2 hdmi audio: %d checks, %d failed\n", checks, bad);
    return bad ? 1 : 0;
}
