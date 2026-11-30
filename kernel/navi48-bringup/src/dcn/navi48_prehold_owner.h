#pragma once
#include <stdint.h>
// roadmap-4k160 Option A: one HDMI/DAL owner for the whole boot. Pure decisions.
//
// The pre-desktop DP160 hold (navi48_dp160_prehold.h) reserves the HDMI lease
// AND the DAL clock reservation (n48dal::HdmiReservation, single owner). After
// its memory policy the reservation can never be released (smu_dal.cpp
// dal_hdmi_release refuses), so the later login-window HDMI165 trial and the
// desktop 160 trial must ADOPT that token instead of reserving a new one.
// When no hold is published every decision below reports Inactive and the
// callers keep their original code path byte-for-byte.
namespace n48preown {
enum class Mode : uint32_t { Inactive, Adopt, Refuse };
struct View {
    bool published = false;   // hold Sequencer reached Published
    bool dead = false;        // a later user left an unverified mutation
    uint32_t token = 0;       // published hold token
    bool gateOwner = false;   // gHdmiLease.owns(token)
    bool gateOpen = false;    // !gHdmiLease.blocked()
    bool dalOwned = false;    // dal_hdmi_owned(token)
};
// Who may start a mutation now (HDMI trial, DP160 trial).
inline Mode begin(const View &v) {
    if (!v.published) return Mode::Inactive;
    if (v.dead || !v.token || !v.gateOwner || !v.gateOpen || !v.dalOwned) return Mode::Refuse;
    return Mode::Adopt;
}
// How an adopted user ends. Never release the owner or the DAL reservation.
enum class End : uint32_t { Handoff, KeepOpen, RetainBarrier };
inline End finish(bool verified, bool mutationAttempted) {
    if (verified) return End::Handoff;               // gate.handoff_verified
    if (!mutationAttempted) return End::KeepOpen;    // gate.keep_open_before_mutation
    return End::RetainBarrier;                       // unknown display state: stay closed, hold dead
}
// Shared by the kernel and the host test, so the test runs the real logic.
// Env: View view(); uint32_t beginNormal(); bool close(uint32_t); bool ready(uint32_t);
//      bool buffersOk(uint32_t); void touch(); bool handoff(uint32_t); bool keepOpen(uint32_t);
//      bool dalOwned(uint32_t); uint32_t published(); void markDead(); void refused(const View&);
template <class Env> uint32_t beginForTrial(Env &e, bool *adopted) {
    if (adopted) *adopted = false;
    const View v = e.view();
    switch (begin(v)) {
    case Mode::Inactive: return e.beginNormal();
    case Mode::Refuse: e.refused(v); return 0;
    case Mode::Adopt: break;
    }
    if (!e.close(v.token)) { e.refused(v); return 0; }
    if (adopted) *adopted = true;
    return v.token;
}
template <class Env> bool endAdopted(Env &e, uint32_t token, bool verified, bool mutationAttempted) {
    if (!token || token != e.published()) return false;
    switch (finish(verified, mutationAttempted)) {
    case End::Handoff:
        if (!e.ready(token) || !e.buffersOk(token)) break;
        e.touch();
        if (e.handoff(token) && e.dalOwned(token)) return true;
        break;
    case End::KeepOpen:
        if (e.keepOpen(token)) return true;
        break;
    case End::RetainBarrier: break;
    }
    e.markDead();   // fail closed: no later adoption this boot
    return false;
}
}
