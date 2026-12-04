// 0.1.112 (the second display lists the EDID's smaller resolutions): the base block's ESTABLISHED and STANDARD timings, mapped to VESA DMT.
// Pure. No I/O.
// WHY: 4 Dec 2026, a GB-2717FF on the RX 9070 XT's HDMI row listed 1080p (six rates), 720p and 640x480 only: the timings the EDID names in
// its established (bytes 35..37) and standard (bytes 38..53) sections - 1680x1050, 1600x900, 1440x900, 1280x1024, 1024x768, 800x600 - never
// became modes, while a real Mac lists them (owner: "HDMI'de de göstersin, tüm monitörlerde"). n48dp2m::build_modes_core takes them when it
// builds a table of OTHER sizes too (capBytes != 0: the HDMI row, the DisplayPort row with navi48-dp2sizes=1); the main display's rate list
// (one size) is unchanged.
// One timing per active size: the one nearest 60 Hz (a tie: the higher rate), so a monitor's many old rates do not fill the table.
#ifndef N48_EDID_DMT_PURE_H
#define N48_EDID_DMT_PURE_H
#include <stdint.h>
#include <stddef.h>
#include "../vendor/rx4darwin/edid.hpp"
namespace n48edidd {
constexpr uint32_t kMax = (uint32_t)(Edid::StandardCount + Edid::EstablishedCount);
constexpr uint32_t dist60(uint32_t mhz) { return mhz > 60000u ? mhz - 60000u : 60000u - mhz; }
// a beats b (same size): nearer 60 Hz, then the higher rate
constexpr bool better(uint32_t a, uint32_t b) { return dist60(a) < dist60(b) || (dist60(a) == dist60(b) && a > b); }
// fn(timing) for every size the two sections name, in the order the size first appears (standard timings first: the larger sizes)
template <class Fn>
inline void for_each_dmt(const Edid::BaseInfo &b, Fn fn) {
    Edid::DetailedTiming c[kMax]; uint32_t n = 0u;
    for (size_t i = 0; i < Edid::StandardCount && n < kMax; ++i) { Edid::DetailedTiming t{}; if (Edid::standardTiming(b, i, t) && !t.interlaced) c[n++] = t; }
    for (size_t i = 0; i < Edid::EstablishedCount && n < kMax; ++i) { Edid::DetailedTiming t{}; if (Edid::establishedTiming(b, i, t) && !t.interlaced) c[n++] = t; }
    bool used[kMax] = {};
    for (uint32_t i = 0; i < n; ++i) {
        if (used[i]) continue;
        uint32_t best = i;
        for (uint32_t j = i + 1u; j < n; ++j)
            if (!used[j] && c[j].hActive == c[i].hActive && c[j].vActive == c[i].vActive) { used[j] = true; if (better(c[j].refreshMilliHz(), c[best].refreshMilliHz())) best = j; }
        fn(c[best]);
    }
}
}
#endif
