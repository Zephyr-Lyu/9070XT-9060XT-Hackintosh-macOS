#pragma once
#include <stdint.h>
// Pre-desktop 160 Hz clock hold (roadmap-4k160 Faz 1.1-1.3). Pure: no MMIO,
// lock, boot-arg or firmware access here; IO adapters supply all of that.
//
// Why: after the native WindowServer start the PMFW stops answering clock/DPM
// messages (728/739 GetDpmFreqByIndex, 736 NumOfDisplays, 727/730 TABLE5) while
// before it every TABLE5/DAL request completes. Every SMU-bound 160 step
// (memory policy, two thermal samples, DCF pin, DISP/DPP 720 floors) therefore
// runs ONCE here, before the desktop, and ends in a lease-independent receipt.
// The desktop trial later adopts that receipt and sends NO SMU message.
// Option A: the hold keeps the HDMI lease / DAL reservation owner for the whole
// boot (it cannot be released after memory policy); later users adopt it
// (navi48_prehold_owner.h).
//
// The receipt is NOT a thermal qualification for the later trial: it records
// a bounded pre-desktop admission. Whether, and for how long, the desktop trial
// may rely on it is an explicit opt-in policy (maxAgeUs); 0 refuses adoption.
namespace n48prehold {

constexpr uint64_t BudgetUs = 12000000;          // whole pre-desktop sequence
constexpr uint64_t MaxPolicyAgeUs = 1800000000;  // hard cap: 30 minutes
constexpr uint32_t ProtectFeatures = (1u << 23) | (1u << 28) | (1u << 29); // THROTTLERS, FW_CTF, FAN_CONTROL
constexpr uint32_t HeldKHz = 720000;

enum class Phase : uint32_t {
    Idle, Admission, MemoryQuery, Memory, ThermalFirst, ThermalWait, ThermalSecond,
    Policy, Clock, Verify, Retain, Published
};
enum class Result : uint32_t { Fresh, Running, Refused, Failed, Held };

// Physical readback, never a firmware ACK or a planned value.
struct Clocks {
    uint32_t dispKHz = 0, dppKHz = 0, dcfKHz = 0, dprefKHz = 0, dtbKHz = 0;
    uint32_t dto[4]{};
    uint32_t enabledMask = 0;
};
// E2: DCF may read 750000 only when the boot opted in (PMFW rounding of the 720 floor).
inline bool held(const Clocks &c, bool dcf750 = false) {
    return c.dispKHz == HeldKHz && c.dppKHz == HeldKHz &&
           (c.dcfKHz == HeldKHz || (dcf750 && c.dcfKHz == 750000u)) &&
           c.dprefKHz == HeldKHz && c.dtbKHz == HeldKHz && c.enabledMask && !(c.enabledMask & ~15u);
}
inline bool sameClocks(const Clocks &a, const Clocks &b) {
    if (a.dispKHz != b.dispKHz || a.dppKHz != b.dppKHz || a.dcfKHz != b.dcfKHz ||
        a.dprefKHz != b.dprefKHz || a.dtbKHz != b.dtbKHz) return false;
    for (unsigned n = 0; n < 4; ++n) if (a.dto[n] != b.dto[n]) return false;
    return true;
}

// Identity of the SMU lifetime the receipt belongs to.
struct Identity {
    uint64_t bootEpoch = 0, smuGeneration = 0;
    uint32_t firmware = 0, driverIf = 0;
};
inline bool same(const Identity &a, const Identity &b) {
    return a.bootEpoch == b.bootEpoch && a.smuGeneration == b.smuGeneration &&
           a.firmware == b.firmware && a.driverIf == b.driverIf;
}
inline bool valid(const Identity &i) {
    return i.bootEpoch && i.bootEpoch != UINT64_MAX && i.smuGeneration &&
           i.smuGeneration != UINT64_MAX && i.firmware == 0x685000u && i.driverIf == 0x33u;
}

// Thermal facts copied from the qualified pre-desktop n48thermal::State.
struct Thermal {
    bool qualified = false;
    uint32_t samples = 0, featuresLo = 0;
    uint32_t edgeC = 0, hotspotC = 0, memoryC = 0, socketW = 0, fanRPM = 0;
    uint64_t firstUs = 0, lastUs = 0;
};

struct Receipt {
    uint32_t version = 1;
    Result result = Result::Fresh;
    Phase phase = Phase::Idle, first = Phase::Idle;
    Identity owner{};
    Thermal thermal{};
    Clocks clocks{};            // readback after the DISP/DPP 720 bridge
    uint64_t heldUs = 0;        // time of the verified readback
    uint64_t serialStart = 0, serialEnd = 0;
    uint32_t messages = 0;      // SMU messages actually attempted by the sequence
    uint32_t token = 0;         // HDMI lease + DAL reservation owner, kept for the boot (Option A)
    bool mutationPossible = false, ownerRetainedOpen = false;
    bool dcf750 = false;        // E2 opt-in in effect for this receipt
};

// ---------------------------------------------------------------------------
// Pre-desktop sequencer. IO contract (all bounded by the given deadline):
//   uint64_t now();  bool abort();
//   bool desktopNotStarted();   // native WindowServer client never admitted
//   bool admitted(Identity&);   // fresh boot, no quarantine, no other owner
//   bool memoryQuery(uint64_t end, uint32_t &msgs);
//   bool memoryAcquire(uint64_t end, uint32_t &msgs);
//   bool thermalSample(bool second, uint64_t end, Thermal &out, uint32_t &msgs);
//   bool separate(uint64_t end);              // n48thermal::MinSeparationUs
//   bool pinDcf(uint64_t end, uint32_t &msgs);
//   bool raiseShared(uint64_t end, uint32_t &msgs);   // n48shared::Controller::raise
//   bool readClocks(Clocks &out);                       // two coherent DCN samples
//   uint32_t retainOpen();      // Option A: keep owner + floors, reopen presentation;
//                               // returns the owner token (0 = failed)
//   uint64_t serial();
//   bool dcf750();               // E2: boot opted into DCF 750 (CPU-only)
//   void retain(const Receipt&); // sticky failure, no retry/restore
// ---------------------------------------------------------------------------
template <class IO> class Sequencer {
    IO &io; Receipt r{}; uint64_t last = 0, end = 0;
    bool fail() {
        if (r.result != Result::Failed) { r.first = r.phase; r.result = Result::Failed; io.retain(r); }
        return false;
    }
    bool guard() {
        const auto t = io.now();
        if (t < last || t >= end || io.abort() || !io.desktopNotStarted()) return false;
        last = t; return true;
    }
    template <class F> bool step(Phase p, F f) { r.phase = p; return (guard() && f() && guard()) || fail(); }
public:
    explicit Sequencer(IO &i) : io(i) {}
    const Receipt &receipt() const { return r; }
    bool run() {
        if (r.result != Result::Fresh) return false;
        last = io.now();
        if (last > UINT64_MAX - BudgetUs || io.abort() || !io.desktopNotStarted()) { r.result = Result::Refused; return false; }
        end = last + BudgetUs;
        r.phase = Phase::Admission;
        Identity id{};
        if (!io.admitted(id) || !valid(id)) { r.result = Result::Refused; return false; }
        r.owner = id; r.result = Result::Running; r.serialStart = io.serial(); r.dcf750 = io.dcf750();
        auto counted = [&](auto &&fn) { uint32_t m = 0; const bool ok = fn(m); r.messages += m; if (m) r.mutationPossible = true; return ok; };
        Thermal a{}, b{};
        if (!step(Phase::MemoryQuery, [&] { return counted([&](uint32_t &m) { return io.memoryQuery(end, m); }); }) ||
            !step(Phase::Memory, [&] { return counted([&](uint32_t &m) { return io.memoryAcquire(end, m); }); }) ||
            !step(Phase::ThermalFirst, [&] { return counted([&](uint32_t &m) { return io.thermalSample(false, end, a, m); }) &&
                                                    !a.qualified && a.samples == 1; }) ||
            !step(Phase::ThermalWait, [&] { return io.separate(end); }) ||
            !step(Phase::ThermalSecond, [&] { return counted([&](uint32_t &m) { return io.thermalSample(true, end, b, m); }) &&
                                                     b.qualified && b.samples == 2 &&
                                                     (b.featuresLo & ProtectFeatures) == ProtectFeatures; }) ||
            !step(Phase::Policy, [&] { return counted([&](uint32_t &m) { return io.pinDcf(end, m); }); }) ||
            !step(Phase::Clock, [&] { return counted([&](uint32_t &m) { return io.raiseShared(end, m); }); }))
            return false;
        Clocks c1{}, c2{};
        if (!step(Phase::Verify, [&] { return io.readClocks(c1) && io.readClocks(c2) && held(c1, r.dcf750) && sameClocks(c1, c2); }))
            return false;
        r.thermal = b; r.clocks = c1; r.heldUs = io.now();
        if (!step(Phase::Retain, [&] { r.token = io.retainOpen(); r.ownerRetainedOpen = r.token != 0; return r.ownerRetainedOpen; }))
            return false;
        r.serialEnd = io.serial();
        r.phase = Phase::Published; r.result = Result::Held;
        return true;
    }
};

// ---------------------------------------------------------------------------
// Desktop adoption. CPU + readback only. Every refusal sends nothing.
// ---------------------------------------------------------------------------
enum class Refusal : uint32_t {
    None, NotHeld, Policy, Identity, Quarantine, Age, Thermal, Clocks, Traffic, Owner
};
struct Current {
    Identity owner{};
    bool smuOnline = false, quarantined = false;
    uint64_t serial = 0;      // SMU traffic serial now
    Clocks clocks{};          // fresh physical readback
    uint32_t ownerToken = 0;  // current gate owner (the adopting trial's lease)
    bool dalOwned = false;    // dal_hdmi_owned(ownerToken)
};
// User thermal-policy decision (boot-arg navi48-dp160-prehold-age-s). Absent,
// zero or above the 30-minute cap -> 0, which adopt() refuses (no clamping).
inline uint64_t policyAgeUs(bool present, uint32_t seconds) {
    if (!present || !seconds || uint64_t(seconds) * 1000000u > MaxPolicyAgeUs) return 0;
    return uint64_t(seconds) * 1000000u;
}
inline Refusal adopt(const Receipt &r, const Current &now, uint64_t nowUs, uint64_t policyMaxAgeUs) {
    if (r.result != Result::Held || r.phase != Phase::Published || !r.ownerRetainedOpen || !r.token) return Refusal::NotHeld;
    if (now.ownerToken != r.token || !now.dalOwned) return Refusal::Owner;
    if (!policyMaxAgeUs || policyMaxAgeUs > MaxPolicyAgeUs) return Refusal::Policy;
    if (!valid(r.owner) || !same(r.owner, now.owner)) return Refusal::Identity;
    if (!now.smuOnline || now.quarantined) return Refusal::Quarantine;
    if (!r.heldUs || nowUs < r.heldUs || nowUs - r.heldUs > policyMaxAgeUs) return Refusal::Age;
    const auto &t = r.thermal;
    if (!t.qualified || t.samples != 2 || (t.featuresLo & ProtectFeatures) != ProtectFeatures ||
        t.lastUs > r.heldUs) return Refusal::Thermal;
    if (!held(now.clocks, r.dcf750) || !sameClocks(now.clocks, r.clocks)) return Refusal::Clocks;
    // A later managed message would have its own receipt; the desktop trial
    // must not reuse a receipt that a newer SMU transaction may have changed.
    if (now.serial != r.serialEnd) return Refusal::Traffic;
    return Refusal::None;
}
} // namespace n48prehold
