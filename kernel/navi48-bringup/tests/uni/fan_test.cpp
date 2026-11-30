// Host test for the Zero RPM (fan) logic: n48odprobe::capture (table reads) and n48zero::apply (the one OverDrive upload).
// A mock firmware stands in for the SMU mailbox + the VRAM table window. Pure templates only: no kernel, no hardware.
//   clang++ -std=c++17 -Wall -Wextra -fsanitize=address,undefined -Isrc/amd tests/uni/fan_test.cpp -o fan_test && ./fan_test
#include "../../src/amd/smu_zero_rpm_apply.h"
#include <cstdio>
#include <cstring>
#include <vector>

static int checks = 0, fails = 0;
#define CHECK(c, what) do { ++checks; if (!(c)) { ++fails; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, what); } } while (0)

// The mock card. Its fan state lives in `od`; table 1 = the combo PPTable, table 8 = the OverDrive table.
struct Card {
    uint8_t combo[n48zero::ComboBytes];
    uint8_t od[n48zero::OdBytes];
    uint8_t window[n48odprobe::RawBytes];     // the VRAM transfer window the driver poisons, the firmware writes, the driver copies
    uint64_t clock = 1000, serial = 1;
    bool owner = true;
    // fault injection
    uint32_t answer = 1;                       // mailbox response for every message (1 OK, 0xfe UnknownCmd, 0 = no answer)
    int failReadAt = -1, reads = 0;            // read number that returns a short (wrong-length) table
    bool rejectUpload = false, ignoreUpload = false, hdpOk = true;
    int uploads = 0;
    std::vector<uint32_t> traffic;             // tables read (positive) / uploaded (+1000)
    Card() { std::memcpy(combo, n48zero::KnownCombo, sizeof combo); std::memcpy(od, n48zero::KnownOd, sizeof od); }
};

struct IO {
    Card &c;
    uint64_t epoch = 7;
    bool staged = false;
    uint8_t pending[n48zero::OdBytes]{};
    uint64_t now() { return c.clock += 50; }   // 50 us per call: the budgets are 1 s
    uint64_t serial() { return c.serial; }
    bool owns(uint64_t e) { return c.owner && e == epoch; }
    bool pause(uint64_t us, uint64_t deadline) { c.clock += us; return c.clock < deadline; }
    bool prepare(uint32_t byte, uint32_t bytes) {
        if (bytes != n48odprobe::RawBytes) return false;
        std::memset(c.window, int(byte), bytes); return true;
    }
    bool transfer(uint32_t table, uint64_t end, n48board::Reply &out) {
        out = {}; out.sent = 1; c.traffic.push_back(table);
        if (now() >= end) return false;
        ++c.serial; out.response = c.answer;
        if (c.answer != 1) return c.answer == 0xfe;
        const int n = c.reads++;
        const uint8_t *src = table == 1 ? c.combo : c.od;
        uint32_t len = table == 1 ? n48zero::ComboBytes : n48zero::OdBytes;
        if (n == c.failReadAt) len -= 4;
        std::memcpy(c.window, src, len);
        return true;
    }
    bool copy(uint8_t *dst, uint32_t bytes) { std::memcpy(dst, c.window, bytes); return true; }
    // apply() only
    bool available() { return c.hdpOk; }
    bool stage(const uint8_t *src, uint32_t bytes) {
        if (staged || bytes != n48zero::OdBytes) return false;
        std::memcpy(pending, src, bytes); staged = true; return true;
    }
    bool upload(uint64_t end, n48board::Reply &out) {
        out = {}; const bool ok = staged; staged = false;
        if (!ok || now() >= end) return false;
        out.sent = 1; ++c.serial; ++c.uploads; c.traffic.push_back(1008);
        if (c.rejectUpload) { out.response = 0xfe; return true; }
        out.response = 1;
        if (!c.ignoreUpload && (pending[0] | pending[1] << 8 | pending[2] << 16 | uint32_t(pending[3]) << 24) == n48zero::ZeroMask)
            c.od[60] = pending[60];   // the firmware applies the masked field only
        return true;
    }
};

static n48board::Profile navi48(uint64_t epoch = 7) { return {0x685000, 0x33, 0x40000000, 1u << 29, 0, 0, epoch}; }

static bool run_capture(Card &c, n48odprobe::Report &r, n48board::Profile p) { IO io{c}; return n48odprobe::capture(io, r, p); }

int main() {
    // 1. The 9070 XT board this was written for: three reads, qualified, then exactly one upload and two readbacks with Zero RPM off.
    {
        Card c; n48odprobe::Report r; const bool ok = run_capture(c, r, navi48());
        CHECK(ok && r.state == n48odprobe::State::Captured && r.count == 3, "known board: capture completes");
        CHECK(n48zero::qualification(r) == n48zero::Reason::None, "known board: qualifies");
        CHECK(n48zero::kept_on(r.samples[2].raw), "known board: firmware default is Zero RPM ON");
        n48zero::Report z; IO io{c}; const bool applied = n48zero::apply(io, z, r);
        CHECK(applied && z.state == n48zero::State::Applied && z.count == 2 && n48zero::confirmedOff(z), "known board: Zero RPM switched off and read back twice");
        CHECK(c.od[60] == 0 && c.uploads == 1, "known board: exactly one upload, field 60 now 0");
        CHECK(z.payload[60] == 0 && (z.payload[0] | z.payload[1] << 8) == n48zero::ZeroMask, "payload = mask bit 11 + FanZeroRpmEnable 0");
        bool onlyField = true;
        for (uint32_t i = 4; i < n48zero::OdBytes; ++i) if (i != 60 && z.payload[i] != n48zero::KnownOd[i]) onlyField = false;
        CHECK(onlyField, "payload changes nothing but the mask and FanZeroRpmEnable (fan curve, temps, PPT, clocks untouched)");
        CHECK(c.traffic.size() == 6 && c.traffic[0] == 1 && c.traffic[1] == 8 && c.traffic[2] == 8 && c.traffic[3] == 1008, "traffic: read 1, 8, 8, upload 8, read 8, 8");
        n48zero::Report again; IO io2{c};   // a NEW report from the SAME capture after the first apply: refused (too old, and the serial moved)
        const bool second = n48zero::apply(io2, again, r);
        CHECK(!second && again.state == n48zero::State::Fault && (again.reason == n48zero::Reason::Time || again.reason == n48zero::Reason::Serial) && c.uploads == 1,
              "a used capture never uploads again");
        CHECK(!n48zero::apply(io, z, r), "the same report is never applied twice");
    }
    // 2. Navi 44 / any other firmware: nothing is read or written.
    for (uint32_t fw : {0x664700u, 0x685100u, 0u}) {
        Card c; n48odprobe::Report r; auto p = navi48(); p.firmware = fw;
        const bool ok = run_capture(c, r, p);
        CHECK(ok && r.state == n48odprobe::State::Unavailable && r.reason == n48odprobe::Reason::Profile, "other firmware: unavailable");
        CHECK(c.traffic.empty() && r.attempted == 0, "other firmware: no SMU traffic at all");
        n48zero::Report z; IO io{c};
        CHECK(n48zero::apply(io, z, r) && z.state == n48zero::State::Skipped && c.uploads == 0, "other firmware: apply skips, no upload");
    }
    {   // other interface version / automatic fan not running
        Card c; n48odprobe::Report r; auto p = navi48(); p.driverIf = 0x2e;
        CHECK(run_capture(c, r, p) && r.state == n48odprobe::State::Unavailable && c.traffic.empty(), "IF 0x2e: no traffic");
        Card d; n48odprobe::Report q; auto pq = navi48(); pq.featuresLo = 0;
        CHECK(run_capture(d, q, pq) && q.state == n48odprobe::State::Unavailable && d.traffic.empty(), "firmware fan control off: no traffic");
    }
    // 3. Another RX 9070 XT board with the SAME firmware but its own tables: reads only, then skipped (no upload).
    {
        Card c; c.combo[100] ^= 0x10; n48odprobe::Report r;
        CHECK(run_capture(c, r, navi48()) && r.state == n48odprobe::State::Captured, "other board: reads complete");
        CHECK(n48zero::qualification(r) == n48zero::Reason::Layout, "other board combo table: Layout");
        n48zero::Report z; IO io{c};
        CHECK(n48zero::apply(io, z, r) && z.state == n48zero::State::Skipped && c.uploads == 0, "other board: no upload");
        Card d; d.od[58] = 90; n48odprobe::Report q;   // a different fan target temperature
        run_capture(d, q, navi48());
        CHECK(n48zero::qualification(q) == n48zero::Reason::Layout, "other OD fan values: Layout, no upload");
    }
    // 4. Fan already turning (Zero RPM off in the board's own table): nothing uploaded.
    {
        Card c; c.od[60] = 0; n48odprobe::Report r; run_capture(c, r, navi48());
        n48zero::Report z; IO io{c};
        CHECK(n48zero::apply(io, z, r) && z.state == n48zero::State::AlreadyOff && c.uploads == 0, "already off: no upload");
        CHECK(n48zero::confirmedOff(z), "already off counts as off");
    }
    // 5. Firmware says UnknownCmd to the table read: unavailable, not retried, not a fault.
    {
        Card c; c.answer = 0xfe; n48odprobe::Report r;
        CHECK(run_capture(c, r, navi48()) && r.state == n48odprobe::State::Unavailable && r.reason == n48odprobe::Reason::Unsupported, "UnknownCmd: unavailable");
        CHECK(c.traffic.size() == 1, "UnknownCmd: one message, no retry");
    }
    // 6. A short (truncated) table read: the capture is captured but never qualifies -> no upload.
    {
        Card c; c.failReadAt = 2; n48odprobe::Report r; run_capture(c, r, navi48());
        CHECK(n48zero::qualification(r) != n48zero::Reason::None, "truncated third read: does not qualify");
        n48zero::Report z; IO io{c};
        CHECK(n48zero::apply(io, z, r) && z.state == n48zero::State::Skipped && c.uploads == 0, "truncated read: no upload");
    }
    // 7. No answer at all: a fault (the kernel then quarantines the SMU path).
    {
        Card c; c.answer = 0; n48odprobe::Report r;
        CHECK(!run_capture(c, r, navi48()) && r.state == n48odprobe::State::Fault && r.reason == n48odprobe::Reason::Transfer, "no answer: fault");
    }
    // 8. Ownership lost in the middle: fault, nothing uploaded.
    {
        Card c; n48odprobe::Report r; run_capture(c, r, navi48());
        c.owner = false; n48zero::Report z; IO io{c};
        CHECK(!n48zero::apply(io, z, r) && z.state == n48zero::State::Fault && z.reason == n48zero::Reason::Owner && c.uploads == 0, "lost owner: no upload");
    }
    // 9. Another message slipped in between the reads and the upload (serial moved): no upload.
    {
        Card c; n48odprobe::Report r; run_capture(c, r, navi48());
        ++c.serial; n48zero::Report z; IO io{c};
        CHECK(!n48zero::apply(io, z, r) && z.reason == n48zero::Reason::Serial && c.uploads == 0, "foreign traffic: no upload");
    }
    // 10. HDP flush path not established: skipped without a write.
    {
        Card c; c.hdpOk = false; n48odprobe::Report r; run_capture(c, r, navi48());
        n48zero::Report z; IO io{c};
        CHECK(n48zero::apply(io, z, r) && z.state == n48zero::State::Skipped && z.reason == n48zero::Reason::Coherency && c.uploads == 0, "no HDP remap: no upload");
    }
    // 11. Firmware rejects the upload (UnknownCmd): Rejected, no readback claim of "off".
    {
        Card c; c.rejectUpload = true; n48odprobe::Report r; run_capture(c, r, navi48());
        n48zero::Report z; IO io{c};
        CHECK(n48zero::apply(io, z, r) && z.state == n48zero::State::Rejected && !n48zero::confirmedOff(z), "upload rejected: not reported as off");
    }
    // 12. Firmware acknowledges but does not apply: the readback catches it (fault, not "off").
    {
        Card c; c.ignoreUpload = true; n48odprobe::Report r; run_capture(c, r, navi48());
        n48zero::Report z; IO io{c};
        CHECK(!n48zero::apply(io, z, r) && z.reason == n48zero::Reason::Readback && !n48zero::confirmedOff(z), "ack without effect: readback fault");
    }
    // 13. Apply too late after the capture (> 100 ms): refused before any write.
    {
        Card c; n48odprobe::Report r; run_capture(c, r, navi48());
        c.clock += 150000; n48zero::Report z; IO io{c};
        CHECK(!n48zero::apply(io, z, r) && z.reason == n48zero::Reason::Time && c.uploads == 0, "stale capture: no upload");
    }
    // 14. The dynamic fields (GfxclkFmaxVmax / its temperature) may move between reads; a value above the board maximum may not.
    {
        Card c; n48odprobe::Report r; run_capture(c, r, navi48());
        CHECK(n48zero::qualification(r) == n48zero::Reason::None, "baseline");
        uint8_t odv[n48zero::OdBytes]; std::memcpy(odv, n48zero::KnownOd, sizeof odv);
        odv[84] = 0x10; odv[85] = 0x0d;            // 3344 MHz: allowed (<= 3450)
        CHECK(n48zero::knownOd(odv), "GfxclkFmaxVmax 3344 accepted");
        odv[84] = 0xa0; odv[85] = 0x0d;            // 3488 MHz: above the board's 3450
        CHECK(!n48zero::knownOd(odv), "GfxclkFmaxVmax 3488 refused");
        std::memcpy(odv, n48zero::KnownOd, sizeof odv); odv[86] = 111;   // above MaxOpTemp 110
        CHECK(!n48zero::knownOd(odv), "FmaxVmax temperature above MaxOpTemp refused");
        std::memcpy(odv, n48zero::KnownOd, sizeof odv); odv[60] = 2;
        CHECK(!n48zero::knownOd(odv), "FanZeroRpmEnable 2 refused");
    }
    std::printf("fan: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
