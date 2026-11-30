// roadmap-4k160 885: the temperature / fan READING on request (pure: no kernel, no IO; host test tests/tmon_test.cpp).
//
// Until 884 the card's metrics table (temperatures, fan speed, power) was exported only twice per boot, as the thermal qualification
// of a DisplayPort clock operation (smu_dp_thermal.h). Nothing could say afterwards how warm the card is or whether its fans turn.
// This is the same export under the same owner (the DisplayPort memory owner kept for the boot), as a READING:
//   - it never feeds the qualification state (a warm card must not stop a later clock operation because someone looked);
//   - it sends three messages (running features low / high, the metrics export) and nothing else, at most once a second;
//   - every refusal sends nothing; only an unanswered message is a fault, handled exactly like the qualification's.
#pragma once
#include <stdint.h>
#include "smu_board_probe.h"
namespace n48tmon {
constexpr uint64_t MinGapUs = 1000000;       // between two readings
constexpr uint64_t SamplerGapUs = 200000;    // after a qualification sample (n48thermal::MinSeparationUs)
constexpr uint32_t Messages = 3;
constexpr uint32_t FanControlBit = 29;       // FEATURE_FAN_CONTROL in the running feature mask (the firmware's automatic fan)
enum class Refusal : uint32_t {
    None, Argument, NoDevice, Busy, NoOwner, AdoptPending, Owner, Interference, TooSoon, Policy, Faulted, Transport, Layout
};
inline const char *refusal_name(Refusal r) {
    switch (r) {
    case Refusal::None: return "none"; case Refusal::Argument: return "argument"; case Refusal::NoDevice: return "no-device";
    case Refusal::Busy: return "busy"; case Refusal::NoOwner: return "no-owner"; case Refusal::AdoptPending: return "adopt-pending";
    case Refusal::Owner: return "owner"; case Refusal::Interference: return "interference"; case Refusal::TooSoon: return "too-soon";
    case Refusal::Policy: return "policy"; case Refusal::Faulted: return "faulted"; case Refusal::Transport: return "transport";
    case Refusal::Layout: return "layout";
    }
    return "?";
}
// What the kernel knows before it sends anything. Every field is a fact read on the CPU.
struct Gate {
    bool owner = false;            // a DisplayPort memory owner is kept (token != 0)
    bool owned = false;            // ... and it is the complete owner chain (dal_dp_thermal_owned)
    bool phaseHeld = false;        // the memory policy is Qualified or Held
    bool serialMatches = false;    // no firmware traffic since the owner's last receipt
    bool samplerFaulted = false;   // an earlier export was not answered (the mailbox is uncertain)
    bool policyKnown = false;      // the boot's fan policy records are the ones this export was qualified with
    uint64_t nowUs = 0, lastReadUs = 0, lastSampleUs = 0;
};
inline Refusal admit(const Gate &g) {
    if (!g.owner) return Refusal::NoOwner;
    if (!g.owned || !g.phaseHeld) return Refusal::Owner;
    if (g.samplerFaulted) return Refusal::Faulted;
    if (!g.serialMatches) return Refusal::Interference;
    if (!g.policyKnown) return Refusal::Policy;
    if (!g.nowUs) return Refusal::Argument;
    if (g.lastReadUs && (g.nowUs < g.lastReadUs || g.nowUs - g.lastReadUs < MinGapUs)) return Refusal::TooSoon;
    if (g.lastSampleUs && (g.nowUs < g.lastSampleUs || g.nowUs - g.lastSampleUs < SamplerGapUs)) return Refusal::TooSoon;
    return Refusal::None;
}
// The hold of a DisplayPort 160 Hz start is adopted by the desktop only while no firmware message was sent since it
// (n48prehold::adopt, Refusal::Traffic). A reading in that window would spend it, so it waits until the hold is adopted or too old.
inline bool adopt_pending(bool preholdHeld, bool adopted, uint64_t heldUs, uint64_t nowUs, uint64_t maxAgeUs) {
    if (!preholdHeld || adopted) return false;
    if (!heldUs || nowUs < heldUs) return true;
    return nowUs - heldUs <= maxAgeUs;
}
struct Reading {
    uint32_t refusal = 0;                  // Refusal
    uint32_t featuresLo = 0, featuresHi = 0, changedEnd = 0;
    uint32_t zeroRpmOn = 0;                // 886: the firmware's Zero RPM is in force in this boot (kept by NVRAM navi48-zero-rpm=1)
    uint64_t sentUs = 0, copiedUs = 0, exportUs = 0, serialStart = 0, serialEnd = 0;
    n48board::Values values{};
    uint8_t raw[n48board::ExternalBytes]{};
};
// The copied table is a reading only when the firmware rewrote exactly the external part and the values are possible ones.
inline Refusal decode(Reading &r) {
    if (r.changedEnd != n48board::ExternalBytes) return Refusal::Layout;
    r.values = n48board::project(r.raw);
    return n48board::plausible(r.values) ? Refusal::None : Refusal::Layout;
}
// roadmap-4k160 886: 885's reading FROZE the 4K display (12 Nov 17:07, "dp pause RETAINED: fault 3"): while the 160 Hz pair is live the scan
// path checks at every poll that the clock is held (dal_dp_clock_held), and that check answers "no" while a clock WRITER holds the lock or
// while the traffic serial is ahead of the owner's receipt, which is exactly what a reading does for a few milliseconds. The pair was
// declared faulted and the DisplayPort producer stopped. A reading is therefore announced with an epoch counter: odd while one runs,
// incremented at its start (before the lock) and at its end (after the receipt moved and the lock was released). A poll reads the epoch
// before and after its check; a "no" that overlaps a reading says nothing about the clock and is not a fault.
inline bool reading_overlaps(uint32_t epochBefore, uint32_t epochAfter) {
    return (epochBefore & 1u) || (epochAfter & 1u) || epochBefore != epochAfter;
}
inline bool automatic_fan(const Reading &r) { return (r.featuresLo >> FanControlBit) & 1u; }
// After the three messages the traffic serial moved by exactly three; anything else is not this reading's traffic.
inline bool serial_ok(uint64_t before, uint64_t after, bool sentAny) {
    if (!sentAny) return after == before;
    return before <= UINT64_MAX - Messages && after == before + Messages;
}
} // namespace n48tmon
