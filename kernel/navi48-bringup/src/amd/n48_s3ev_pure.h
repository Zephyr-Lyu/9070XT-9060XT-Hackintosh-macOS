// n48_s3ev_pure.h - S3 step 1 (0.1.12): the evidence record of the power messages a driver gets around a system sleep. Pure: no kernel
// headers, host-tested by tests/s3ev_test.cpp. The includer provides snprintf (libkern in the kext, <cstdio> on the host).
// Nothing here touches hardware; the kext side is src/s3_witness.inc.
#ifndef N48_S3EV_PURE_H
#define N48_S3EV_PURE_H
#include <stdint.h>
#include <stddef.h>
namespace n48s3ev {
constexpr uint32_t kSlots = 64;                 // the ring keeps the newest 64 events
constexpr uint32_t kUnread = 0xFFFFFFFFu;       // "this register was not read for this event"
constexpr size_t   kNvramMax = 384;             // the NVRAM text never exceeds this (terminator included)
enum Kind : uint32_t { Arm = 0, Message = 1, Capability = 2, PowerState = 3 };
// IOKit/IOMessage.h values (the kext static_asserts them against the SDK)
constexpr uint32_t kMsgWillPowerOff = 0xe0000250u, kMsgPagingOff = 0xe0000255u, kMsgCanSleep = 0xe0000270u, kMsgWillSleep = 0xe0000280u,
                   kMsgWillNotSleep = 0xe0000290u, kMsgHasPoweredOn = 0xe0000300u, kMsgWillRestart = 0xe0000310u,
                   kMsgWillPowerOn = 0xe0000320u, kMsgCapabilityChange = 0xe0000340u;
struct Event {
    uint32_t seq;        // 1.. in arrival order
    uint32_t kind;       // Kind
    uint32_t message;    // Message / Capability: the IOKit message
    uint32_t flags;      // Capability: changeFlags (1 = will change, 2 = did change)
    uint32_t from, to;   // Capability: the capability sets; PowerState: to = the state ordinal
    uint32_t pmcsr;      // the card's PCI power management control / status register, or kUnread
    uint32_t id;         // the card's PCI vendor / device word, or kUnread (all ones also = the card does not answer)
    uint64_t upNs;       // uptime: does NOT advance while the machine sleeps
    uint64_t utcSec;     // calendar time: does advance; the difference of the two across a sleep is the time asleep
    uint32_t utcUsec;
};
struct Ring { Event e[kSlots]; uint32_t count; };   // count = events ever added (zero-initialise the whole struct)

inline Event &add(Ring &r) {
    Event &ev = r.e[r.count % kSlots];
    ev = Event{};
    ev.seq = ++r.count; ev.pmcsr = kUnread; ev.id = kUnread;
    return ev;
}
inline uint32_t stored(const Ring &r) { return r.count < kSlots ? r.count : kSlots; }
// i = 0 is the oldest stored event
inline const Event &at(const Ring &r, uint32_t i) { return r.e[(r.count - stored(r) + i) % kSlots]; }

inline const char *message_name(uint32_t m, bool compact) {
    switch (m) {
    case kMsgCanSleep:         return compact ? "CS" : "CanSystemSleep";
    case kMsgWillSleep:        return compact ? "WS" : "SystemWillSleep";
    case kMsgWillNotSleep:     return compact ? "WN" : "SystemWillNotSleep";
    case kMsgWillPowerOn:      return compact ? "WO" : "SystemWillPowerOn";
    case kMsgHasPoweredOn:     return compact ? "HP" : "SystemHasPoweredOn";
    case kMsgWillPowerOff:     return compact ? "OF" : "SystemWillPowerOff";
    case kMsgWillRestart:      return compact ? "RS" : "SystemWillRestart";
    case kMsgPagingOff:        return compact ? "PG" : "SystemPagingOff";
    case kMsgCapabilityChange: return compact ? "CC" : "SystemCapabilityChange";
    default:                   return nullptr;
    }
}
// Which events are written to NVRAM at once (each write is a forced sync, so not every event): the ones that say how far a sleep or
// a wake got. cpuBit = kIOPMSystemCapabilityCPU. sawDown = a power state 0 was already recorded (so a later state is the way back).
inline bool persist_worthy(uint32_t kind, uint32_t message, uint32_t from, uint32_t to, uint32_t cpuBit, bool sawDown) {
    if (kind == Message) return message == kMsgWillSleep || message == kMsgWillNotSleep || message == kMsgWillPowerOn || message == kMsgHasPoweredOn;
    if (kind == Capability) return ((from ^ to) & cpuBit) != 0u;
    if (kind == PowerState) return to == 0u || sawDown;
    return false;
}
// One event as text. Returns the length written (0 = it did not fit; out is then an empty string). Never writes past cap.
inline size_t format_event(const Event &ev, char *out, size_t cap, bool compact) {
    if (!out || cap == 0) return 0;
    char what[64]; int w = 0;
    const char *name = message_name(ev.message, compact);
    if (ev.kind == Arm) w = snprintf(what, sizeof what, compact ? "A" : "armed");
    else if (ev.kind == PowerState) w = snprintf(what, sizeof what, compact ? "P%u" : "setPowerState(%u)", ev.to);
    else if (ev.kind == Capability)
        w = snprintf(what, sizeof what, compact ? "C%s%x>%x" : "CapabilityChange %s %#x->%#x",
                     ev.flags == 1u ? (compact ? "w" : "will") : ev.flags == 2u ? (compact ? "d" : "did") : ev.flags == 0u ? (compact ? "s" : "snapshot") : (compact ? "?" : "flags?"),
                     ev.from, ev.to);
    else if (name) w = snprintf(what, sizeof what, "%s", name);
    else w = snprintf(what, sizeof what, compact ? "M%x" : "message %#x", ev.message);
    if (w < 0 || static_cast<size_t>(w) >= sizeof what) { out[0] = 0; return 0; }
    const unsigned long long ms = ev.upNs / 1000000ull;
    int n;
    if (compact) {
        if (ev.pmcsr != kUnread) n = snprintf(out, cap, "%u:%s@%llu/%x", ev.seq, what, ms, ev.pmcsr);
        else n = snprintf(out, cap, "%u:%s@%llu", ev.seq, what, ms);
    } else {
        char reg[48]; reg[0] = 0;
        if (ev.pmcsr != kUnread || ev.id != kUnread) snprintf(reg, sizeof reg, " pmcsr=%#06x id=%#010x", ev.pmcsr & 0xFFFFu, ev.id);
        n = snprintf(out, cap, "#%u up=%llu.%03llus utc=%llu.%06u %s%s", ev.seq, ms / 1000ull, ms % 1000ull,
                     static_cast<unsigned long long>(ev.utcSec), ev.utcUsec, what, reg);
    }
    if (n < 0 || static_cast<size_t>(n) >= cap) { out[0] = 0; return 0; }
    return static_cast<size_t>(n);
}
// Every stored event, oldest first, "; " between them. An event that does not fit ends the text (never cut in the middle).
inline size_t format_all(const Ring &r, char *out, size_t cap) {
    if (!out || cap == 0) return 0;
    size_t used = 0; out[0] = 0;
    for (uint32_t i = 0; i < stored(r); i++) {
        char one[160];
        const size_t n = format_event(at(r, i), one, sizeof one, false);
        const size_t sep = used ? 2 : 0;
        if (n == 0 || used + sep + n + 1 > cap) break;
        if (sep) { out[used++] = ';'; out[used++] = ' '; }
        for (size_t k = 0; k < n; k++) out[used++] = one[k];
        out[used] = 0;
    }
    return used;
}
// The NVRAM text: "v1 b=<boot time> n=<events ever> " + the NEWEST events that fit, oldest of them first, one space between.
// The newest event is always there (it is what a bad wake leaves behind). cap is clamped to kNvramMax.
inline size_t format_nvram(const Ring &r, uint64_t bootSec, char *out, size_t cap) {
    if (!out || cap == 0) return 0;
    if (cap > kNvramMax) cap = kNvramMax;
    int h = snprintf(out, cap, "v1 b=%llu n=%u", static_cast<unsigned long long>(bootSec), r.count);
    if (h < 0 || static_cast<size_t>(h) >= cap) { out[0] = 0; return 0; }
    size_t used = static_cast<size_t>(h);
    const uint32_t have = stored(r);
    uint32_t first = have; size_t need = 0;
    for (uint32_t i = have; i > 0; i--) {      // newest backwards: how many fit
        char one[64];
        const size_t n = format_event(at(r, i - 1), one, sizeof one, true);
        if (n == 0 || used + need + 1 + n + 1 > cap) break;
        need += 1 + n; first = i - 1;
    }
    for (uint32_t i = first; i < have; i++) {
        char one[64];
        const size_t n = format_event(at(r, i), one, sizeof one, true);
        out[used++] = ' ';
        for (size_t k = 0; k < n; k++) out[used++] = one[k];
    }
    out[used] = 0;
    return used;
}
}  // namespace n48s3ev
#endif
