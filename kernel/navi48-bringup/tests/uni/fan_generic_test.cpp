// Host test for the GENERIC fan settings (src/amd/n48_fan_pure.h, n48_fan_apply.h): board limits located by structure, the curve text,
// the driver's safety floor, and the full read / upload / readback protocol against a mock firmware. Also proves that on the board of
// 0.0.969 the generic Zero RPM upload is byte for byte the exact-board one.
//   clang++ -std=c++17 -Wall -Wextra -fsanitize=address,undefined -Isrc/amd tests/uni/fan_generic_test.cpp -o t && ./t
#include "../../src/amd/n48_fan_apply.h"
#include <cstdio>
#include <cstring>
#include <vector>

static int checks = 0, fails = 0;
#define CHECK(c, what) do { ++checks; if (!(c)) { ++fails; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, what); } } while (0)
using namespace n48fan;

struct Card {
    uint8_t combo[n48zero::ComboBytes]; uint32_t comboBytes = n48zero::ComboBytes;
    uint8_t od[OdBytes];
    uint8_t window[n48odprobe::RawBytes];
    uint64_t clock = 1000, serial = 1;
    bool owner = true, ignoreUpload = false;
    int uploads = 0;
    uint8_t lastUpload[OdBytes]{};
    Card() { std::memcpy(combo, n48zero::KnownCombo, sizeof combo); std::memcpy(od, n48zero::KnownOd, sizeof od); }
};
struct IO {
    Card &c; uint64_t epoch = 7; bool staged = false; uint8_t pending[OdBytes]{};
    uint64_t now() { return c.clock += 50; }
    uint64_t serial() { return c.serial; }
    bool owns(uint64_t e) { return c.owner && e == epoch; }
    bool pause(uint64_t us, uint64_t deadline) { c.clock += us; return c.clock < deadline; }
    bool prepare(uint32_t byte, uint32_t bytes) { if (bytes != n48odprobe::RawBytes) return false; std::memset(c.window, int(byte), bytes); return true; }
    bool transfer(uint32_t table, uint64_t end, n48board::Reply &out) {
        out = {}; out.sent = 1; if (now() >= end) return false; ++c.serial; out.response = 1;
        if (table == 1) std::memcpy(c.window, c.combo, c.comboBytes); else std::memcpy(c.window, c.od, OdBytes);
        return true;
    }
    bool copy(uint8_t *dst, uint32_t bytes) { std::memcpy(dst, c.window, bytes); return true; }
    bool available() { return true; }
    bool stage(const uint8_t *src, uint32_t bytes) { if (staged || bytes != OdBytes) return false; std::memcpy(pending, src, bytes); staged = true; return true; }
    bool upload(uint64_t end, n48board::Reply &out) {
        out = {}; const bool ok = staged; staged = false; if (!ok || now() >= end) return false;
        out.sent = 1; ++c.serial; ++c.uploads; out.response = 1; std::memcpy(c.lastUpload, pending, OdBytes);
        if (c.ignoreUpload) return true;
        const uint32_t m = u32(pending);            // the firmware applies the masked fields
        if ((m >> BitZeroFan) & 1u) c.od[OdZero] = pending[OdZero];
        if ((m >> BitFanCurve) & 1u) { c.od[OdFanMode] = pending[OdFanMode]; std::memcpy(c.od + OdPwm, pending + OdPwm, 12); }
        return true;
    }
};
static n48board::Profile navi48() { return {0x685000, 0x33, 0x40000000, 1u << 29, 0, 0, 7}; }
static n48odprobe::Report capture(Card &c) { n48odprobe::Report r; IO io{c}; n48odprobe::capture(io, r, navi48()); return r; }
static bool parse(const char *s, Request &r) { return parseCurve(s, std::strlen(s), r) == Reason::None; }

int main() {
    // --- limits on the real RX 9070 XT combo table (IF 0x33 layout) ---
    const Limits L = locateLimits(n48zero::KnownCombo, n48zero::ComboBytes);
    CHECK(L.valid && L.candidates == 1 && L.offset == 4092, "9070 XT: one limits pair at 4092");
    CHECK(L.tempMin == 25 && L.tempMax == 100 && L.pwmMin == 30 && L.pwmMax == 100 && L.zeroMax == 1 && L.maxOpMax == 110, "9070 XT limits 25..100 C, 30..100 %");
    CHECK(L.curve() && L.zero(), "9070 XT supports fan curve and zero RPM");
    {   // the same pair at the Linux IF 0x2e place (2748), anywhere else empty
        std::vector<uint8_t> t(4468, 0); std::memcpy(t.data() + 2748, n48zero::KnownCombo + 4092, 2 * LimitsBytes);
        const Limits l = locateLimits(t.data(), uint32_t(t.size()));
        CHECK(l.valid && l.offset == 2748, "IF 0x2e layout: found at 2748");
        std::memcpy(t.data() + 400, n48zero::KnownCombo + 4092, 2 * LimitsBytes);
        CHECK(!locateLimits(t.data(), uint32_t(t.size())).valid && locateLimits(t.data(), uint32_t(t.size())).candidates == 2, "two pairs: ambiguous, refused");
        std::vector<uint8_t> z(4468, 0);
        CHECK(!locateLimits(z.data(), uint32_t(z.size())).valid, "no pair: refused");
        std::vector<uint8_t> b(t.begin(), t.end()); std::memset(b.data() + 400, 0, 2 * LimitsBytes);
        b[2748 + LimPwm] = 120;   // min above max
        CHECK(!locateLimits(b.data(), uint32_t(b.size())).valid, "min > max: refused");
        b[2748 + LimPwm] = 30; b[2748 + LimitsBytes + LimZero] = 2;
        CHECK(!locateLimits(b.data(), uint32_t(b.size())).valid, "zero RPM max 2: refused");
        CHECK(!locateLimits(nullptr, 0).valid && !locateLimits(z.data(), 100).valid, "null / short: refused");
    }
    // --- curve text ---
    Request q;
    CHECK(parse("40:30,55:40,65:55,75:75,85:100", q) && q.curve && q.temp[4] == 85 && q.pwm[0] == 30, "five points parse");
    { const char s[] = "40:30,55:40,65:55,75:75,85:100"; Request r2; CHECK(parseCurve(s, sizeof s, r2) == Reason::None, "trailing NUL accepted"); }
    for (const char *bad : {"40:30,55:40,65:55,75:75", "40:30,55:40,65:55,75:75,85:100,95:100", "40:30, 55:40,65:55,75:75,85:100",
                            "40:30,55:40,65:55,75:75,85:1000", "40-30,55:40,65:55,75:75,85:100", "", "40:30,55:40,65:55,75:75,85:100x",
                            "40:,55:40,65:55,75:75,85:100", "256:30,55:40,65:55,75:75,85:100"}) {
        Request r3; CHECK(parseCurve(bad, std::strlen(bad), r3) != Reason::None && !r3.curve, "malformed curve refused");
    }
    // --- validation against the board limits + the driver's floor ---
    const uint8_t *od = n48zero::KnownOd;
    { Request r; CHECK(validate(r, L, od) == Reason::NoRequest, "no request"); }
    { Request r; r.zero = 0; CHECK(validate(r, L, od) == Reason::None, "zero RPM off ok"); r.zero = 2; CHECK(validate(r, L, od) == Reason::Unsupported, "zero 2 refused"); }
    { Request r; parse("40:30,55:40,65:55,75:75,85:100", r); CHECK(validate(r, L, od) == Reason::None, "sane curve ok"); }
    { Request r; parse("20:30,55:40,65:55,75:75,85:100", r); CHECK(validate(r, L, od) == Reason::Range, "temp below board min"); }
    { Request r; parse("40:20,55:40,65:55,75:75,85:100", r); CHECK(validate(r, L, od) == Reason::Range, "pwm below board min (30 %)"); }
    { Request r; parse("40:30,55:40,55:55,75:75,85:100", r); CHECK(validate(r, L, od) == Reason::Order, "equal temperatures refused"); }
    { Request r; parse("40:30,55:60,65:55,75:75,85:100", r); CHECK(validate(r, L, od) == Reason::Order, "falling speed refused"); }
    { Request r; parse("40:30,50:35,60:40,70:45,80:45", r); CHECK(validate(r, L, od) == Reason::Safety, "last point under 50 % refused"); }
    { Request r; parse("40:30,55:40,65:55,75:75,98:100", r); CHECK(validate(r, L, od) == Reason::Safety, "last point above 95 C refused"); }
    { Request r; parse("40:30,55:40,65:55,75:75,85:100", r); Limits nl = L; nl.mask &= ~(1u << BitFanCurve); CHECK(validate(r, nl, od) == Reason::Unsupported, "board without fan curve"); }
    { Request r; r.zero = 0; Limits nl = L; nl.zeroMax = 0; CHECK(validate(r, nl, od) == Reason::Unsupported, "board without zero RPM"); }
    { Request r; r.zero = 0; CHECK(validate(r, Limits{}, od) == Reason::Limits, "no limits: nothing"); }
    { Request r; r.zero = 0; uint8_t bad[OdBytes]; std::memcpy(bad, od, OdBytes); bad[OdZero] = 3; CHECK(validate(r, L, bad) == Reason::Od, "implausible OD refused"); }
    // --- payload ---
    {
        Request r; r.zero = 0; uint8_t out[OdBytes];
        CHECK(build(r, od, out), "zero payload built");
        uint8_t exact[OdBytes]; std::memcpy(exact, od, OdBytes); exact[0] = 0; exact[1] = 8; exact[2] = exact[3] = 0; exact[60] = 0;   // = n48zero::apply's payload
        CHECK(std::memcmp(out, exact, OdBytes) == 0, "generic Zero RPM payload == 0.0.969's exact-board payload, byte for byte");
        CHECK(n48zero::payloadFor(od, out), "the exact-board checker accepts the generic payload");
        Request c; parse("40:30,55:40,65:55,75:75,85:100", c); uint8_t cp[OdBytes]; build(c, od, cp);
        CHECK(u32(cp) == (1u << BitFanCurve) && cp[OdFanMode] == ModeManualLinear && cp[OdTemp] == 40 && cp[OdPwm + 4] == 100 && cp[OdTemp + 5] == od[OdTemp + 5], "curve payload: mask bit 4, manual linear, 5 points, 6th untouched");
        bool rest = true; for (uint32_t i = 4; i < OdBytes; ++i) if (!(i >= OdPwm && i < OdPwm + 12) && i != OdFanMode && cp[i] != od[i]) rest = false;
        CHECK(rest, "curve payload changes nothing else (target temp, minimum PWM, zero RPM, clocks, voltages)");
    }
    // --- full protocol, owner's board: generic Zero RPM off ---
    {
        Card c; auto cap = capture(c); CHECK(qualifyGeneric(cap) == n48zero::Reason::None, "owner board capture qualifies generically");
        Request r; r.zero = 0; uint8_t p[OdBytes]; build(r, cap.samples[2].raw, p);
        n48zero::Report z; IO io{c};
        CHECK(apply(io, z, cap, p) && confirmed(z) && z.state == n48zero::State::Applied && c.od[OdZero] == 0 && c.uploads == 1, "owner board: zero RPM off applied");
        uint8_t exact[OdBytes]; std::memcpy(exact, n48zero::KnownOd, OdBytes); exact[1] = 8; exact[60] = 0;
        CHECK(std::memcmp(c.lastUpload, exact, OdBytes) == 0, "owner board: uploaded bytes identical to 0.0.969");
    }
    // --- another RX 9070 XT brand: different board table, different fan target: exact path skips, generic applies ---
    {
        Card c; c.combo[100] ^= 0x10; c.od[OdTargetT] = 90; auto cap = capture(c);
        n48zero::Report ex; IO io0{c};
        CHECK(n48zero::apply(io0, ex, cap) && ex.state == n48zero::State::Skipped, "other brand: exact path skipped (as in 969)");
        Card d; d.combo[100] ^= 0x10; d.od[OdTargetT] = 90; auto cap2 = capture(d);
        Request r; r.zero = 0; uint8_t p[OdBytes]; CHECK(validate(r, locateLimits(cap2.samples[0].raw, cap2.samples[0].changedEnd), cap2.samples[2].raw) == Reason::None, "other brand: request valid");
        build(r, cap2.samples[2].raw, p); n48zero::Report z; IO io{d};
        CHECK(apply(io, z, cap2, p) && z.state == n48zero::State::Applied && d.od[OdZero] == 0 && d.od[OdTargetT] == 90, "other brand: zero RPM off applied, its own fan target kept");
    }
    // --- curve ---
    {
        Card c; auto cap = capture(c); Request r; parse("40:30,55:40,65:55,75:75,85:100", r);
        CHECK(validate(r, locateLimits(cap.samples[0].raw, cap.samples[0].changedEnd), cap.samples[2].raw) == Reason::None, "curve valid on the owner board");
        uint8_t p[OdBytes]; build(r, cap.samples[2].raw, p); n48zero::Report z; IO io{c};
        CHECK(apply(io, z, cap, p) && z.state == n48zero::State::Applied && c.od[OdFanMode] == 1 && c.od[OdPwm + 4] == 100, "curve applied and read back twice");
    }
    {   // firmware acknowledges the curve but keeps its own: caught
        Card c; c.ignoreUpload = true; auto cap = capture(c); Request r; parse("40:30,55:40,65:55,75:75,85:100", r);
        uint8_t p[OdBytes]; build(r, cap.samples[2].raw, p); n48zero::Report z; IO io{c};
        CHECK(!apply(io, z, cap, p) && z.reason == n48zero::Reason::Readback && !confirmed(z), "ignored curve: readback fault, not confirmed");
    }
    {   // already in the requested state: no upload
        Card c; c.od[OdZero] = 0; auto cap = capture(c); Request r; r.zero = 0; uint8_t p[OdBytes]; build(r, cap.samples[2].raw, p);
        n48zero::Report z; IO io{c};
        CHECK(apply(io, z, cap, p) && z.state == n48zero::State::AlreadyOff && c.uploads == 0 && confirmed(z), "already as requested: no upload");
    }
    {   // a broken capture (combo read too short): skipped, no upload
        Card c; c.comboBytes = 100; auto cap = capture(c); Request r; r.zero = 0; uint8_t p[OdBytes]; build(r, cap.samples[2].raw, p);
        n48zero::Report z; IO io{c};
        CHECK(apply(io, z, cap, p) && z.state == n48zero::State::Skipped && c.uploads == 0, "short combo table: skipped");
    }
    {   // owner lost / foreign traffic: no upload
        Card c; auto cap = capture(c); Request r; r.zero = 0; uint8_t p[OdBytes]; build(r, cap.samples[2].raw, p);
        c.owner = false; n48zero::Report z; IO io{c};
        CHECK(!apply(io, z, cap, p) && z.reason == n48zero::Reason::Owner && c.uploads == 0, "lost owner: no upload");
        Card d; auto cap2 = capture(d); build(r, cap2.samples[2].raw, p); ++d.serial; n48zero::Report z2; IO io2{d};
        CHECK(!apply(io2, z2, cap2, p) && z2.reason == n48zero::Reason::Serial && d.uploads == 0, "foreign traffic: no upload");
    }
    // --- the presets of faz1-uni/installer/n48-settings.sh ("Sessiz", "Serin") must pass the rules on a stock 9070 XT ---
    for (const char *preset : {"45:30,60:35,70:45,80:60,90:80", "40:35,55:50,65:65,75:80,85:100"}) {
        Request r; CHECK(parse(preset, r) && validate(r, L, n48zero::KnownOd) == Reason::None, "settings preset valid on the 9070 XT");
        Request z = r; z.zero = 0; CHECK(validate(z, L, n48zero::KnownOd) == Reason::None, "preset + fans always turn valid");
    }
    std::printf("fan generic: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
