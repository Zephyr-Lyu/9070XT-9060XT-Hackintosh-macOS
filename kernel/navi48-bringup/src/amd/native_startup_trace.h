#pragma once
#include <stdint.h>

// CPU-only, bounded startup evidence. Caller serialization is required:
// admit under gCliLock before session publication; all later operations under
// that session's existing lock. Never observe this state from retired_now().
namespace n48native { namespace startuptrace {
constexpr uint32_t MaxSessions = 4;
enum Event : uint32_t { Submit = 1, Kick = 2, KickReported = 4, Close = 8 };
struct State {
    uint32_t ordinal, seen;
    uint64_t kickBeginUs, kickEndUs, kickSeq;
};
inline void admit(State &s, uint32_t &bootCount, bool ws) {
    s = {};
    if (ws && bootCount < MaxSessions) s.ordinal = ++bootCount;
}
inline bool claim(State &s, Event event) {
    const uint32_t bit = static_cast<uint32_t>(event);
    if (!s.ordinal || s.ordinal > MaxSessions || !bit || (bit & (bit - 1)) ||
        bit > Close || (s.seen & bit)) return false;
    s.seen |= bit;
    return true;
}
inline bool report_kick(State &s) {
    return (s.seen & Kick) && claim(s, KickReported);
}
} }
