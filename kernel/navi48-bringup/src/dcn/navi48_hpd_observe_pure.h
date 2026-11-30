// roadmap-4k160 hp1 (live hot-plug): what the hot-plug lines of ALL four connectors do while the machine runs - observed and written down, nothing else. Pure. No I/O.
// The watcher of the second display (866) acts on the free DisplayPort connectors only. The main display's connector and the HDMI connector have no handler yet
// (stages P3 / P4); before one is written, the ring log and one registry property say what the card saw at each cable move: which line changed, to what, how often.
// A level is recorded when it has held for kStable watcher ticks (a DisplayPort sink pulses its line low for about a millisecond to ask for attention; one sample
// is never a plug or an unplug). The first tick records the levels as they are and reports no change.
#ifndef N48_HPD_OBSERVE_PURE_H
#define N48_HPD_OBSERVE_PURE_H
#include <stdint.h>
namespace n48hpo {
constexpr uint32_t kLines = 4u;        // connectors 0..2 DisplayPort, 3 HDMI
constexpr uint32_t kHdmi = 3u;
constexpr uint32_t kStable = 2u;       // watcher ticks (500 ms) a new level must hold
struct State { uint32_t init; uint32_t level[kLines]; uint32_t run[kLines]; uint32_t changes[kLines]; };
// One tick. sense[i]: line i reads "sink present" now. Returns the bit mask of the lines whose RECORDED level changed with this tick (their new level is level[i]).
constexpr uint32_t tick(State &s, const bool sense[kLines]) {
    if (!s.init) { for (uint32_t i = 0; i < kLines; ++i) { s.level[i] = sense[i] ? 1u : 0u; s.run[i] = 0u; s.changes[i] = 0u; } s.init = 1u; return 0u; }
    uint32_t mask = 0u;
    for (uint32_t i = 0; i < kLines; ++i) {
        const uint32_t now = sense[i] ? 1u : 0u;
        if (now == s.level[i]) { s.run[i] = 0u; continue; }
        if (++s.run[i] < kStable) continue;
        s.level[i] = now; s.run[i] = 0u;
        if (s.changes[i] < 0xffffffffu) ++s.changes[i];
        mask |= 1u << i;
    }
    return mask;
}
// What a connector is to the driver right now (for the log line): 0 = the main display's, 1 = the second display's link, 2 = a free DisplayPort connector, 3 = HDMI.
constexpr uint32_t role(uint32_t line, uint32_t mainReal, bool secondUp, uint32_t secondReal) {
    return line >= kHdmi ? 3u : line == mainReal ? 0u : (secondUp && line == secondReal) ? 1u : 2u;
}
constexpr const char *role_name(uint32_t r) { return r == 0u ? "the MAIN display's" : r == 1u ? "the second display's" : r == 2u ? "a free DisplayPort" : "the HDMI"; }
// Does anything act on this change today? Only the second display's machinery, on DisplayPort connectors that are not the main display's.
constexpr bool handled(uint32_t r) { return r == 1u || r == 2u; }
}   // namespace n48hpo
#endif
