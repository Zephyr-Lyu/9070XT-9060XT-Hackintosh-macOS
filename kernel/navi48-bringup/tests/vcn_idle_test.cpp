// vcn_idle_test.cpp (0.0.975): the VCN idle power-down rule of amd/vcn_runtime_pure.h + amd/vcn_admission.h.
// Build: c++ -std=c++17 -Isrc/amd tests/vcn_idle_test.cpp -o /tmp/vcn_idle_test
#include "vcn_runtime_pure.h"
#include "vcn_admission.h"
#include <cstdio>
using namespace n48vcnrt;
static unsigned long checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
int main() {
    static_assert(kIdleUs == 120000000ull, "the VCN stays powered two minutes after its last use");
    static_assert(kIdleLateUs == 1000000ull, "a refused idle power-down is tolerated for one second, as before 0.0.975");
    const uint64_t t0 = 5000000000ull;
    State s{}; s.enabled = true; s.powered = true; s.quarantined = false; s.lastUs = t0;
    // not due at the old 10 s, nor anywhere up to and including kIdleUs; due right after
    CHECK(!idleDue(s, t0)); CHECK(!idleDue(s, t0 + 10000001ull)); CHECK(!idleDue(s, t0 + 60000000ull));
    CHECK(!idleDue(s, t0 + kIdleUs)); CHECK(idleDue(s, t0 + kIdleUs + 1ull));
    // a use moves the due time (a browser returning to its video tab within two minutes never meets a powered-down VCN)
    s.lastUs = t0 + 119000000ull; CHECK(!idleDue(s, t0 + kIdleUs + 1ull)); CHECK(idleDue(s, s.lastUs + kIdleUs + 1ull)); s.lastUs = t0;
    // never due when off, not enabled or quarantined, or with a clock that went backwards
    { State x = s; x.powered = false; CHECK(!idleDue(x, t0 + 2 * kIdleUs)); }
    { State x = s; x.enabled = false; CHECK(!idleDue(x, t0 + 2 * kIdleUs)); }
    { State x = s; x.quarantined = true; CHECK(!idleDue(x, t0 + 2 * kIdleUs)); }
    CHECK(!idleDue(s, t0 - 1ull));
    // overdue = still powered kIdleLateUs past the due time (the quarantine rule of the idle tick)
    CHECK(!idleOverdue(s, t0 + kIdleUs + 1ull)); CHECK(!idleOverdue(s, t0 + kIdleUs + kIdleLateUs));
    CHECK(idleOverdue(s, t0 + kIdleUs + kIdleLateUs + 1ull));
    { State x = s; x.powered = false; CHECK(!idleOverdue(x, t0 + 3 * kIdleUs)); }
    // the service rule: never while a session is in the firmware
    CHECK(serviceIdleDue(s, 0u, t0 + kIdleUs + 1ull)); CHECK(!serviceIdleDue(s, 1u, t0 + kIdleUs + 1ull)); CHECK(!serviceIdleDue(s, 0u, t0 + kIdleUs));
    // a model of the idle tick (every 250 ms): one decode burst, then silence: exactly one power-down, between kIdleUs and kIdleUs + 250 ms after the last use
    { State m = s; uint64_t downAt = 0; unsigned downs = 0;
      for (uint64_t t = t0; t < t0 + 3 * kIdleUs; t += 250000ull) {
          if (t < t0 + 20000000ull) m.lastUs = t;                    // decoding for 20 s
          if (serviceIdleDue(m, 0u, t)) { m.powered = false; downs++; downAt = t; }
      }
      CHECK(downs == 1); CHECK(downAt > m.lastUs + kIdleUs && downAt <= m.lastUs + kIdleUs + 250000ull); }
    // a tab switched away and back every 30 s for 10 minutes (decode 5 s, hidden 25 s): no power-down at all (the old 10 s rule: one per round)
    { State m = s; unsigned downs = 0, oldDowns = 0; State o = s;
      for (uint64_t t = t0; t < t0 + 600000000ull; t += 250000ull) {
          const bool decoding = ((t - t0) % 30000000ull) < 5000000ull;
          if (decoding) { m.lastUs = t; m.powered = true; o.lastUs = t; o.powered = true; }
          if (serviceIdleDue(m, 0u, t)) { m.powered = false; downs++; }
          if (o.powered && t - o.lastUs > 10000000ull) { o.powered = false; oldDowns++; }
      }
      CHECK(downs == 0); CHECK(oldDowns == 20); }
    if (fails) { std::printf("vcn_idle_test: %lu of %lu checks FAILED\n", fails, checks); return 1; }
    std::printf("vcn_idle_test: %lu checks ok\n", checks); return 0;
}
