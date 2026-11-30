// roadmap-4k160 880 (route J stage 2a): the display / DPP clock floor when the firmware lit a FOREIGN display. Pure: no I/O.
//
// Measured 12 Nov 2026 (c4/j/m-foreign-144235): with the 1080p lit, the firmware leaves DISPCLK = DPPCLK = 163.6 MHz (VCO 4.5 GHz, DID 0x57);
// with the qualified 4K lit it leaves 600 MHz. A 4K60 (533.25 MHz) on one pipe beside the foreign display needs more than 163.6. The only
// clock requests the firmware's command shape allows are DISPCLK / DPPCLK hard minimums of 600 or 720 MHz (amd/smu_dp_shared_policy.h),
// and the only sender that may issue them is the owned chain the qualified prehold uses (HDMI lease + DAL owner, the DP memory policy,
// two thermal samples, the DCF pin; dcn/navi48_dp160_prehold.h). This sequence is that chain with the 4K-specific parts removed:
//   * no HDMI lease close / buffer capture / OTG2 frames (there is no HDMI pipe), no DTO re-plan (every enabled pipe keeps its ratio:
//     the measured DTO words are 0x00ff00ff = ratio 1, so a pipe just gets the faster reference), no return (the floor stays for the
//     boot: 720 MHz is what the qualified layout's rounds hold for minutes; the owner cannot be released after the memory policy anyway);
//   * every step before the first floor sends only what the prehold sends; the floors are DISPCLK first, then DPPCLK, each verified by
//     the DFS / DENTIST readback and by the displays still counting frames at their rate.
// It runs inside the native boot, before the Metal nub and the restart window (the PMFW stops answering clock messages after the native
// WindowServer start), never in the qualified layout, and only with its trial switch. A refusal or failure never fails the boot.
#ifndef N48_FOREIGN_CLOCK_PURE_H
#define N48_FOREIGN_CLOCK_PURE_H
#include <stdint.h>
namespace n48fclk {
constexpr uint64_t BudgetUs = 12000000;            // the prehold's budget
constexpr uint32_t kFloorMhz = 720u;               // an allowed shape (600 / 720); 720 = the qualified rounds' held value
constexpr uint32_t kMinBaseKhz = 100000u, kMaxBaseKhz = 720000u;
constexpr uint32_t kClkDisp = 6u, kClkDpp = 7u;    // PPCLK_DISPCLK / PPCLK_DPPCLK
// What PMFW gives for a 720 MHz floor: exactly 720000 kHz (DID 25) or one DFS step up, 750000 (DID 24).
constexpr bool floor_khz(uint32_t k) { return k == 720000u || k == 750000u; }

struct Clocks {
    bool ok = false;                 // two coherent samples, DFS decodable, DENTIST agreeing, CHG_DONE set
    uint32_t vcoKhz = 0, dispKhz = 0, dppKhz = 0, dcfKhz = 0, dprefKhz = 0, dtbKhz = 0;
    uint32_t dto[4]{};
    uint32_t enabledMask = 0;        // DPP clock enables (DPPCLK_CTRL)
};
inline bool same_rest(const Clocks &a, const Clocks &b) {      // everything a floor must NOT change
    if (a.vcoKhz != b.vcoKhz || a.dcfKhz != b.dcfKhz || a.dprefKhz != b.dprefKhz || a.dtbKhz != b.dtbKhz || a.enabledMask != b.enabledMask) return false;
    for (unsigned n = 0; n < 4; ++n) if (a.dto[n] != b.dto[n]) return false;
    return true;
}
inline bool same(const Clocks &a, const Clocks &b) { return a.ok && b.ok && same_rest(a, b) && a.dispKhz == b.dispKhz && a.dppKhz == b.dppKhz; }
// The start: readable, both clocks in [100, 720] MHz, at least one pipe's DPP clock enabled, nothing outside pipes 0..3.
inline bool baseline_ok(const Clocks &c) {
    return c.ok && c.vcoKhz != 0u && c.dispKhz >= kMinBaseKhz && c.dispKhz <= kMaxBaseKhz && c.dppKhz >= kMinBaseKhz && c.dppKhz <= kMaxBaseKhz &&
           c.enabledMask != 0u && (c.enabledMask & ~15u) == 0u;
}
// After the DISPCLK floor: DISPCLK at the floor (or already above it and unchanged), DPPCLK and everything else untouched.
inline bool after_disp(const Clocks &base, const Clocks &now) {
    return now.ok && same_rest(base, now) && now.dppKhz == base.dppKhz && (floor_khz(now.dispKhz) || (base.dispKhz >= 720000u && now.dispKhz == base.dispKhz));
}
// After the DPPCLK floor: DPPCLK at the floor (or already above and unchanged), DISPCLK as the previous step left it, the rest untouched.
inline bool after_dpp(const Clocks &prev, const Clocks &now) {
    return now.ok && same_rest(prev, now) && now.dispKhz == prev.dispKhz && (floor_khz(now.dppKhz) || (prev.dppKhz >= 720000u && now.dppKhz == prev.dppKhz));
}
// A display still counts frames at its rate: `frames` in `us` against the reference window (refFrames in refUs, taken at the baseline).
// 883: the counter is whole frames, so a window of half a second at 60 Hz (30 frames) moves by 3.3 % with ONE frame; 882's "+-2 % of the
// rate" refused a perfectly steady display at the fourth measurement (12 Nov, "failed at verify" with both floors verified). The rule is
// the expected count for this window, +-1 frame of quantisation at each end (2 frames) and +-2 % on top.
constexpr bool frames_ok(uint32_t refFrames, uint64_t refUs, uint32_t frames, uint64_t us) {
    if (refFrames == 0u || refUs == 0u || us == 0u || refUs > 10000000ull || us > 10000000ull || refFrames > 100000u || frames > 100000u) return false;
    // |frames * refUs - refFrames * us| <= (2 frames + 2 % of the expected count) * refUs, with expected = refFrames * us / refUs
    const uint64_t a = uint64_t(frames) * refUs, b = uint64_t(refFrames) * us, diff = a > b ? a - b : b - a;
    return diff * 100ull <= 200ull * refUs + 2ull * b;
}
// A plausible display rate for a reference window: 20 .. 250 Hz.
constexpr bool rate_plausible(uint32_t frames, uint64_t us) { return us != 0u && uint64_t(frames) * 1000000ull >= 20ull * us && uint64_t(frames) * 1000000ull <= 250ull * us; }
// The firmware's reply to a hard minimum is the clock it set, in kHz (IF33): it must equal the readback.
inline bool reply_matches(uint32_t raw, uint32_t readKhz) { return raw == readKhz; }

enum class Phase : uint32_t { Idle, Admission, MemoryQuery, Memory, ThermalFirst, ThermalWait, ThermalSecond, Policy, Baseline, FloorDisp, FloorDpp, Verify, Done };
enum class Result : uint32_t { Fresh, Running, Refused, Failed, Held };
struct Receipt {
    Result result = Result::Fresh;
    Phase phase = Phase::Idle, first = Phase::Idle;
    Clocks before{}, after{};
    uint32_t messages = 0, rawDisp = 0, rawDpp = 0;
    bool mutationPossible = false;   // a firmware message was attempted (the memory policy is the first)
    bool floorAttempted = false;     // a clock floor was attempted (DISPCLK / DPPCLK may have moved)
};
constexpr const char *phase_name(Phase p) {
    return p == Phase::Admission ? "admission" : p == Phase::MemoryQuery ? "memory-query" : p == Phase::Memory ? "memory" : p == Phase::ThermalFirst ? "thermal-1" :
           p == Phase::ThermalWait ? "thermal-wait" : p == Phase::ThermalSecond ? "thermal-2" : p == Phase::Policy ? "dcf-pin" : p == Phase::Baseline ? "baseline" :
           p == Phase::FloorDisp ? "floor-disp" : p == Phase::FloorDpp ? "floor-dpp" : p == Phase::Verify ? "verify" : p == Phase::Done ? "done" : "idle";
}
constexpr const char *result_name(Result r) {
    return r == Result::Running ? "running" : r == Result::Refused ? "refused" : r == Result::Failed ? "failed" : r == Result::Held ? "held" : "fresh";
}

// IO contract (all bounded by the deadline passed in):
//   uint64_t now(); bool abort(); bool desktopNotStarted();
//   bool admitted();                                            // fresh SMU lifetime, no other owner (the prehold's admission)
//   bool memoryQuery(uint64_t end, uint32_t &msgs); bool memoryAcquire(uint64_t end, uint32_t &msgs);
//   bool thermal(bool second, uint64_t end, uint32_t &msgs);    // first: one sample, not qualified yet; second: qualified with the protect features
//   bool separate(uint64_t end); bool pinDcf(uint64_t end, uint32_t &msgs);
//   bool readClocks(Clocks &out);                               // DFS / DENTIST / DTO, two coherent samples
//   bool framesOk(uint64_t end);                                // every running display still counts frames at its rate
//   bool floor(uint32_t clk, uint64_t end, uint32_t &raw, uint32_t &msgs, bool &attempted);   // ONE hard minimum of kFloorMhz + its completion
//   void retain(const Receipt &);                               // sticky record of a failure: no retry, no restore
template <class IO> class Sequencer {
    IO &io; Receipt r{}; uint64_t last = 0, end = 0;
    bool fail() {
        if (r.result != Result::Failed) { r.first = r.phase; r.result = Result::Failed; io.retain(r); }
        return false;
    }
    bool guard() {
        const uint64_t t = io.now();
        if (t < last || t >= end || io.abort() || !io.desktopNotStarted()) return false;
        last = t; return true;
    }
    template <class F> bool step(Phase p, F f) { r.phase = p; return (guard() && f() && guard()) || fail(); }
    template <class F> bool counted(F f) { uint32_t m = 0; const bool ok = f(m); r.messages += m; if (m) r.mutationPossible = true; return ok; }
public:
    explicit Sequencer(IO &i) : io(i) {}
    const Receipt &receipt() const { return r; }
    bool run() {
        if (r.result != Result::Fresh) return false;
        last = io.now();
        if (last > UINT64_MAX - BudgetUs || io.abort() || !io.desktopNotStarted()) { r.result = Result::Refused; return false; }
        end = last + BudgetUs;
        r.phase = Phase::Admission;
        if (!io.admitted()) { r.result = Result::Refused; return false; }
        r.result = Result::Running;
        // the prehold's chain, unchanged
        if (!step(Phase::MemoryQuery, [&] { return counted([&](uint32_t &m) { return io.memoryQuery(end, m); }); }) ||
            !step(Phase::Memory, [&] { return counted([&](uint32_t &m) { return io.memoryAcquire(end, m); }); }) ||
            !step(Phase::ThermalFirst, [&] { return counted([&](uint32_t &m) { return io.thermal(false, end, m); }); }) ||
            !step(Phase::ThermalWait, [&] { return io.separate(end); }) ||
            !step(Phase::ThermalSecond, [&] { return counted([&](uint32_t &m) { return io.thermal(true, end, m); }); }) ||
            !step(Phase::Policy, [&] { return counted([&](uint32_t &m) { return io.pinDcf(end, m); }); }))
            return false;
        // the start, after the DCF pin (the pin may move DCF; the floors must not)
        Clocks b2{};
        if (!step(Phase::Baseline, [&] { return io.readClocks(r.before) && io.readClocks(b2) && same(r.before, b2) && baseline_ok(r.before) && io.framesOk(end); }))
            return false;
        // DISPCLK first (Linux's order), then DPPCLK; each verified before the next
        Clocks d{}, p{};
        if (!step(Phase::FloorDisp, [&] {
                bool att = false;
                const bool ok = counted([&](uint32_t &m) { return io.floor(kClkDisp, end, r.rawDisp, m, att); });
                r.floorAttempted = r.floorAttempted || att;
                return ok && io.readClocks(d) && after_disp(r.before, d) && reply_matches(r.rawDisp, d.dispKhz) && io.framesOk(end); }))
            return false;
        if (!step(Phase::FloorDpp, [&] {
                bool att = false;
                const bool ok = counted([&](uint32_t &m) { return io.floor(kClkDpp, end, r.rawDpp, m, att); });
                r.floorAttempted = r.floorAttempted || att;
                return ok && io.readClocks(p) && after_dpp(d, p) && reply_matches(r.rawDpp, p.dppKhz) && io.framesOk(end); }))
            return false;
        Clocks v{};
        if (!step(Phase::Verify, [&] { return io.readClocks(r.after) && io.readClocks(v) && same(r.after, v) && same(r.after, p) && io.framesOk(end); }))
            return false;
        r.phase = Phase::Done; r.result = Result::Held;
        return true;
    }
};
}   // namespace n48fclk
#endif
