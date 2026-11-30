// roadmap-4k160 UNI (18 Nov): the GENERIC fan upload (any board), next to n48zero::apply (the exact-board Zero RPM switch of 0.0.969,
// kept byte for byte for the board it was captured on). Same protocol, same guards: owner, time budget, traffic serial, poisoned window,
// one upload, two readbacks 200 ms apart that must both show the request in force. Pure template; host test tests/uni/fan_generic_test.cpp.
#pragma once
#include "smu_zero_rpm_apply.h"
#include "n48_fan_pure.h"

namespace n48fan {

// The capture (three reads) is usable for a generic setting: complete, in order, recent, the two OverDrive reads agree.
inline n48zero::Reason qualifyGeneric(const n48odprobe::Report &r) {
    using n48zero::Reason;
    if (r.version != 1 || r.bytes != sizeof(r) || r.state != n48odprobe::State::Captured ||
        r.reason != n48odprobe::Reason::None || r.count != 3 || r.attempted != 1 || r.reserved[0] || r.reserved[1]) return Reason::Capture;
    const auto &p = r.profile;
    if (!p.epoch || p.epoch == UINT64_MAX || !(p.featuresLo & (1u << 29)) || p.reserved) return Reason::Profile;
    if (!r.startUs || r.startUs > UINT64_MAX - n48odprobe::BudgetUs || r.endUs < r.startUs ||
        r.endUs >= r.startUs + n48odprobe::BudgetUs || !r.serialStart || r.serialStart > UINT64_MAX - 3 ||
        r.serialEnd != r.serialStart + 3) return Reason::Capture;
    uint64_t previous = r.startUs;
    for (uint32_t i = 0; i < 3; ++i) {
        const auto &s = r.samples[i];
        const bool sizeOk = i ? s.changedEnd == OdBytes : (s.changedEnd >= 2 * LimitsBytes && s.changedEnd <= n48odprobe::RawBytes - 4);
        if (s.table != (i ? 8u : 1u) || s.poison != (i == 2 ? 0x5au : 0xa5u) || !sizeOk ||
            s.reserved || s.reply.reserved || s.reply.sent != 1 || s.reply.response != 1 || s.reply.value ||
            s.serial != r.serialStart + i + 1 || s.sentUs < previous || s.copiedUs < s.sentUs || s.copiedUs > r.endUs ||
            !n48zero::tail(s.raw, s.changedEnd, uint8_t(s.poison))) return Reason::Capture;
        if (i == 2 && s.sentUs - previous < n48odprobe::SeparationUs) return Reason::Capture;
        previous = s.copiedUs;
    }
    for (uint32_t i = 0; i < OdBytes; ++i)
        if (!dynamicField(i) && r.samples[1].raw[i] != r.samples[2].raw[i]) return Reason::Layout;
    if (!plausibleOd(r.samples[1].raw) || !plausibleOd(r.samples[2].raw)) return Reason::Layout;
    return Reason::None;
}

// IO needs: now, serial, owns, pause, prepare, transfer, copy, available, stage(payload), upload.
template<class IO> bool apply(IO &io, n48zero::Report &r, const n48odprobe::Report &capture, const uint8_t *payload) {
    using n48zero::State; using n48zero::Reason;
    if (r.state != State::Absent || !payload) return false;
    r.profile = capture.profile;
    const auto reason = qualifyGeneric(capture);
    if (reason != Reason::None) { r.state = State::Skipped; r.reason = reason; return true; }
    r.state = State::Applying; r.startUs = io.now(); r.serialStart = io.serial();
    auto fail = [&](Reason why) { r.state = State::Fault; r.reason = why; r.endUs = io.now(); r.serialEnd = io.serial(); return false; };
    if (!r.startUs || r.startUs > UINT64_MAX - n48zero::BudgetUs || r.startUs < capture.endUs ||
        r.startUs - capture.endUs >= n48zero::QueryUs) return fail(Reason::Time);
    if (r.serialStart != capture.serialEnd || r.serialStart > UINT64_MAX - 3) return fail(Reason::Serial);
    const auto deadline = r.startUs + n48zero::BudgetUs;
    uint64_t last = r.startUs, serial = r.serialStart;
    auto guard = [&]() {
        const auto now = io.now(); if (now < last || now >= deadline) return fail(Reason::Time); last = now;
        if (!io.owns(r.profile.epoch)) return fail(Reason::Owner);
        const auto after = io.now(); if (after < last || after >= deadline) return fail(Reason::Time); last = after;
        if (io.serial() != serial) return fail(Reason::Serial); return true;
    };
    auto finish = [&](State state, Reason why) { r.endUs = io.now(); r.serialEnd = io.serial(); r.state = state; r.reason = why; return true; };
    if (!guard()) return false;
    for (uint32_t i = 0; i < OdBytes; ++i) { r.baseline[i] = capture.samples[2].raw[i]; r.payload[i] = payload[i]; }
    // Nothing to change (the request is already what the firmware does): no upload.
    {   // the baseline's mask is 0 (qualifyGeneric: plausibleOd), so this compares the requested fields only
        bool same = true;
        for (uint32_t i = 4; i < OdBytes; ++i) if (!dynamicField(i) && r.baseline[i] != r.payload[i]) same = false;
        if (same) return finish(State::AlreadyOff, Reason::None);
    }
    const bool available = io.available(); if (!guard()) return false;
    if (!available) return finish(State::Skipped, Reason::Coherency);
    if (!io.stage(r.payload, OdBytes)) return fail(Reason::Stage);
    if (!guard()) return false;
    r.uploadAttempted = 1;
    const auto start = io.now(); if (start < last || start >= deadline) return fail(Reason::Time); last = start;
    const auto until = deadline - start < n48zero::QueryUs ? deadline : start + n48zero::QueryUs;
    if (!io.upload(until, r.upload)) return fail(Reason::Upload);
    if (io.serial() != serial + 1 || r.upload.sent != 1) return fail(Reason::Serial); ++serial;
    if (!guard()) return false;
    if (r.upload.response == 0xfe) return finish(State::Rejected, Reason::Unsupported);
    if (r.upload.response != 1 || r.upload.value || r.upload.reserved) return fail(Reason::Upload);
    for (uint32_t i = 0; i < 2; ++i) {
        auto &s = r.readbacks[i]; s.table = 8; s.poison = i ? 0x5a : 0xa5;
        if (!guard()) return false;
        if (!io.prepare(s.poison, n48odprobe::RawBytes)) return fail(Reason::Stage);
        if (!guard()) return false;
        s.sentUs = io.now(); if (s.sentUs < last || s.sentUs >= deadline) return fail(Reason::Time); last = s.sentUs;
        const auto end = deadline - s.sentUs < n48zero::QueryUs ? deadline : s.sentUs + n48zero::QueryUs;
        if (!io.transfer(8, end, s.reply)) return fail(Reason::Read);
        s.serial = io.serial(); if (s.serial != serial + 1 || s.reply.sent != 1) return fail(Reason::Serial); ++serial;
        if (!guard()) return false;
        if (s.reply.response != 1 || s.reply.value || s.reply.reserved) return fail(Reason::Read);
        if (!io.copy(s.raw, n48odprobe::RawBytes)) return fail(Reason::Copy);
        if (!guard()) return false;
        s.copiedUs = io.now();
        for (uint32_t n = 0; n < n48odprobe::RawBytes; ++n) if (s.raw[n] != s.poison) s.changedEnd = n + 1;
        ++r.count;
        if (s.changedEnd != OdBytes || !n48zero::tail(s.raw, OdBytes, uint8_t(s.poison)) || !inForce(r.payload, s.raw)) return fail(Reason::Readback);
        if (!i && !io.pause(n48zero::SeparationUs, deadline)) return fail(Reason::Time);
    }
    if (!guard()) return false;
    return finish(State::Applied, Reason::None);
}

// What is in force after a generic apply (for the registry / the fan policy readout).
inline bool confirmed(const n48zero::Report &r) {
    return r.state == n48zero::State::AlreadyOff || (r.state == n48zero::State::Applied && r.count == 2);
}

} // namespace n48fan
