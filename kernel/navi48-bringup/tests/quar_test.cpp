// Host test of src/amd/n48_quar_pure.h (0.1.125 wide quarantine). clang++ -std=c++17 -Isrc/amd tests/quar_test.cpp
#include "n48_quar_pure.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
using namespace n48quar;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
int main() {
    // narrow = 0.1.124 exactly
    CHECK(hold_ns(false) == 5000000000ull && max_ent(false) == 1024u && max_bytes(false) == (512ull << 20) && canary_max(false) == (16ull << 20));
    CHECK(wanted(true, false) && !wanted(true, true) && !wanted(false, false));          // default argument = narrow
    CHECK(wanted(true, false, false) && !wanted(true, true, false));
    // wide
    CHECK(hold_ns(true) == 15000000000ull && max_ent(true) == 4096u && max_bytes(true) == (3ull << 30) && canary_max(true) == (32ull << 20));
    CHECK(wanted(true, true, true) && wanted(true, false, true) && !wanted(false, true, true));   // never without the application role
    // room: the narrow cap releases what the wide one keeps
    CHECK(!room(1024u, 0, 4096, max_ent(false), max_bytes(false)) && room(1024u, 0, 4096, max_ent(true), max_bytes(true)));
    CHECK(!room(10u, 600ull << 20, 4096, max_ent(false), max_bytes(false)) && room(10u, 600ull << 20, 4096, max_ent(true), max_bytes(true)));
    CHECK(!room(10u, 3ull << 30, 4096, max_ent(true), max_bytes(true)));
    CHECK(room(0u, 0, 8ull << 30, max_ent(true), max_bytes(true)));                       // one buffer always taken
    // canary size limit
    CHECK(!canary_wanted(true, true, 1u, 20ull << 20) && canary_wanted(true, true, 1u, 20ull << 20, canary_max(true)));
    CHECK(!canary_wanted(true, true, 1u, 40ull << 20, canary_max(true)) && !canary_wanted(true, true, 2u, 4096, canary_max(true)));
    // 0.1.174: the canary sweep is opt-in (boot-arg navi48-quarcanary=1 only)
    CHECK(!canary_opted_in(false, 0u) && !canary_opted_in(false, 1u) && !canary_opted_in(true, 0u) && !canary_opted_in(true, 2u) && canary_opted_in(true, 1u));
    // canary detects one changed word and where
    std::vector<uint64_t> buf(1024);
    canary_fill(buf.data(), buf.size() * 8u);
    uint64_t first = 0;
    CHECK(canary_changed(buf.data(), buf.size() * 8u, &first) == 0u);
    buf[77] = 0; buf[900] = 1;
    CHECK(canary_changed(buf.data(), buf.size() * 8u, &first) == 2u && first == 77u * 8u);
    // ring with the wide storage, used with the narrow limit (a late switch never re-indexes)
    CHECK(ring_at(4095u, 1u, kMaxEntWide) == 0u && ring_tail(4000u, 200u, kMaxEntWide) == 104u);
    std::printf(fails ? "quar_test: %d FAILED\n" : "quar_test: all passed\n", fails);
    return fails ? 1 : 0;
}
