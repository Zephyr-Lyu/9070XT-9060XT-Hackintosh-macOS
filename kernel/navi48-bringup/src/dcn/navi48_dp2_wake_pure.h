// The second DisplayPort link and a monitor that sleeps when its link is due (issue #29, haxnz-commits: an MSI MAG 274UPF E2 in standby at power-on). What is
// tried again, how often, and when the boot parks the slot instead of giving up. Pure: the AUX transfer, the clock and the hot-plug sense come from the caller.
//
// One rule for all of it: only a reply TIMEOUT whose AUX engine was released, with the monitor still plugged in, is tried again. A NACK, a register fault, a held
// engine or a lost hot-plug line ends the op as before. Every try has an AUX state of its own, so a failed one never has to be "un-poisoned". A monitor that is
// awake answers the first try: for it the wire carries one more 1-byte read of DPCD 0x000 and otherwise the transfers of before.
#ifndef N48_DP2_WAKE_PURE_H
#define N48_DP2_WAKE_PURE_H
#include <stdint.h>
#include "dcn41_aux1.h"
namespace n48dp2w {
constexpr unsigned kWakeTries = 12u, kSetTries = 4u;
constexpr uint32_t kWakeGapUs = 50000u, kSetGapUs = 20000u, kSlowPowerUs = 100000u;
enum class Got : uint32_t { Ok = 0, Asleep = 1, Fault = 2 };
enum class Set : uint32_t { Confirmed = 0, Unconfirmed = 1, Asleep = 2, Fault = 3 };

// Env: int xfer(dcn41_aux1_state &, bool write, uint32_t address, uint8_t *, unsigned); bool plugged(); bool left(uint32_t us); void sleep(uint32_t us)
template <class Env> bool again(Env &e, const dcn41_aux1_state &s, int rc) { return rc == DCN41_AUX_TIMEOUT && !s.engine_held && e.plugged(); }

// Reads only: DPCD 0x000 until the receiver answers (Linux drm_dp_dpcd_access asks a sleeping receiver again too).
template <class Env> Got wake(Env &e, dcn41_aux1_state &last, unsigned &tries) {
    for (tries = 0u;;) {
        uint8_t rev = 0; last = dcn41_aux1_state{};
        const int rc = e.xfer(last, false, 0x000u, &rev, 1u); ++tries;
        if (rc == DCN41_AUX_OK) return Got::Ok;
        if (!again(e, last, rc)) return Got::Fault;
        if (tries >= kWakeTries || !e.left(2u * kWakeGapUs)) return Got::Asleep;
        e.sleep(kWakeGapUs);
    }
}
// A block of capabilities. This receiver answers 1-byte reads right after power-on while longer replies time out: then the block is read byte by byte.
template <class Env> Got block(Env &e, dcn41_aux1_state &last, uint32_t address, uint8_t *out, unsigned n, bool &bytes) {
    bytes = false; last = dcn41_aux1_state{};
    int rc = e.xfer(last, false, address, out, n);
    if (rc == DCN41_AUX_OK) return Got::Ok;
    if (n < 2u || !again(e, last, rc)) return again(e, last, rc) ? Got::Asleep : Got::Fault;
    bytes = true;
    for (unsigned i = 0; i < n; ++i) {
        last = dcn41_aux1_state{};
        rc = e.xfer(last, false, address + i, out + i, 1u);
        if (rc != DCN41_AUX_OK) return again(e, last, rc) ? Got::Asleep : Got::Fault;
    }
    return Got::Ok;
}
// One link-setup register: write, read back. ACKed but reading back another value after the last try = Unconfirmed: the caller goes on to the training, which
// judges the link (Linux does not read these registers back at all). A write nobody ACKed is never Unconfirmed.
template <class Env> Set set(Env &e, dcn41_aux1_state &last, uint32_t address, uint8_t v, unsigned &tries, uint8_t &back) {
    bool acked = false;
    for (tries = 0u;;) {
        uint8_t b = v; back = 0u; last = dcn41_aux1_state{};
        int rc = e.xfer(last, true, address, &b, 1u); ++tries;
        if (rc == DCN41_AUX_OK) {
            acked = true; last = dcn41_aux1_state{};
            rc = e.xfer(last, false, address, &back, 1u);
            if (rc == DCN41_AUX_OK && back == v) return Set::Confirmed;
        }
        if (rc != DCN41_AUX_OK && !again(e, last, rc)) return Set::Fault;
        if (tries >= kSetTries || !e.left(2u * kSetGapUs)) return acked ? Set::Unconfirmed : Set::Asleep;
        e.sleep(kSetGapUs);
    }
}

// The boot: `up` failed. Until now that ended the whole native boot (no acceleration at all). When it was the MONITOR that did not answer or did not train, the
// slot is parked instead - the state a boot without a second display has - and the hot-plug watcher lights the monitor when it answers. A fault of the card's
// side (clock, route, firmware command, register guard, AUX engine) still ends the native boot.
enum class Park : uint32_t { No = 0, Idle = 1, DownThenIdle = 2 };
constexpr bool monitor_silent(uint32_t reason, uint32_t asleep) {
    return reason == asleep || reason == 100u + DCN41_AUX_TIMEOUT || reason == 100u + DCN41_AUX_HPD || reason == 120u + DCN41_AUX_TIMEOUT || reason == 120u + DCN41_AUX_HPD;
}
struct Rc { uint32_t aux, training, stream, asleep; };      // N48DP2_AUX, N48DP2_TRAINING, N48DP2_STREAM, N48DP2_WHY_ASLEEP
constexpr Park park(bool allowed, uint32_t rc, uint32_t stage, uint32_t reason, const Rc &k) {
    if (!allowed) return Park::No;
    if (rc == k.aux && monitor_silent(reason, k.asleep)) return stage <= 3u ? Park::Idle : stage >= 8u && stage <= 13u ? Park::DownThenIdle : Park::No;
    if (rc == k.training && (stage == 9u || stage == 10u)) return Park::DownThenIdle;
    if (rc == k.stream && stage == 13u && reason == 11u) return Park::DownThenIdle;      // the stream runs, the monitor lost the link
    return Park::No;
}
}   // namespace n48dp2w
#endif
