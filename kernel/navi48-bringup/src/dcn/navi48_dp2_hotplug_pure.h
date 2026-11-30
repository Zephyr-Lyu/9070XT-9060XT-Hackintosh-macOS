// roadmap-4k160 866: the hot-plug watcher of the second DisplayPort display: what one 500 ms tick decides. Pure. No I/O.
// The watcher only LOOKS (hot-plug sense bits) and asks the link engine for one of two ops; everything that touches the card is the engine's.
//   * a live link whose connector reads "no sink" on kLowTicks ticks in a row -> UNLINK (a DisplayPort sink pulses the line low for a millisecond
//     to ask for attention: one low sample is never an unplug);
//   * no live link: the first allowed connector that reads "sink" on kHighTicks ticks in a row -> RELINK there (a monitor needs about a second
//     from the first contact to an answering AUX channel);
//   * a relink that failed is not tried again before kBackoffTicks ticks, and its connector must show "sink" for kHighTicks ticks again.
#ifndef N48_DP2_HOTPLUG_PURE_H
#define N48_DP2_HOTPLUG_PURE_H
#include <stdint.h>
namespace n48dp2hp {
constexpr uint32_t kConnectors = 3u, kTickMs = 500u, kLowTicks = 2u, kHighTicks = 3u, kBackoffTicks = 10u;
enum class Act : uint32_t { None = 0, Unlink = 1, Relink = 2 };
struct State { uint32_t low; uint32_t high[kConnectors]; uint32_t backoff; };
struct Decision { Act act; uint32_t connector; };
// sense[i]: connector i reads "sink present"; allowed[i]: the second link may use connector i (never the main display's).
constexpr Decision tick(State &s, bool linkLive, uint32_t liveConnector, const bool sense[kConnectors], const bool allowed[kConnectors]) {
    if (linkLive) {
        for (uint32_t i = 0; i < kConnectors; ++i) s.high[i] = 0u;
        s.backoff = 0u;
        if (liveConnector >= kConnectors) return { Act::None, 0u };
        s.low = sense[liveConnector] ? 0u : s.low + 1u;
        if (s.low >= kLowTicks) { s.low = 0u; return { Act::Unlink, liveConnector }; }
        return { Act::None, 0u };
    }
    s.low = 0u;
    for (uint32_t i = 0; i < kConnectors; ++i) s.high[i] = (allowed[i] && sense[i]) ? (s.high[i] < 1000u ? s.high[i] + 1u : s.high[i]) : 0u;
    if (s.backoff) { --s.backoff; return { Act::None, 0u }; }
    for (uint32_t i = 0; i < kConnectors; ++i) if (s.high[i] >= kHighTicks) return { Act::Relink, i };
    return { Act::None, 0u };
}
// What the watcher does with the engine's answer to a relink: busy = ask again at the next tick; anything else that is not "done" = back off.
constexpr void relink_result(State &s, uint32_t connector, bool done, bool busy) {
    if (done) { for (uint32_t i = 0; i < kConnectors; ++i) s.high[i] = 0u; s.backoff = 0u; return; }
    if (busy) return;
    if (connector < kConnectors) s.high[connector] = 0u;
    s.backoff = kBackoffTicks;
}
}   // namespace n48dp2hp
#endif
