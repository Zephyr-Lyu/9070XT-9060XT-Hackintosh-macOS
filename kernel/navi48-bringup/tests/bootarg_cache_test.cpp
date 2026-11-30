// 0.0.948 host test: the boot-argument cache (amd/n48_bootarg_cache_pure.h) against a model of PE_parse_boot_argn.
#include "n48_bootarg_cache_pure.h"
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
using namespace n48bootarg;
static int fails;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
static std::map<std::string, uint64_t> gArgs;   // the "boot-args line"
static unsigned long gRealCalls;
static bool real(const char *n, void *v, int s) {   // writes s bytes of the value when present, nothing otherwise
    gRealCalls++;
    auto it = gArgs.find(n);
    if (it == gArgs.end()) return false;
    if (v) std::memcpy(v, &it->second, (size_t)(s < 8 ? s : 8));   // the model holds 8 bytes per value
    return true;
}
static bool cached(Entry *t, const char *n, void *v, int s) {
    return parse(t, n, v, s, real,
        [](volatile uint32_t *st) { if (*st != kEmpty) return false; *st = kFilling; return true; },
        [](volatile uint32_t *st) { *st = kReady; },
        [](volatile uint32_t *st) -> uint32_t { return *st; });
}
int main() {
    static Entry table[kSlots];
    gArgs = { {"navi48-userq", 3}, {"navi48-dalsmc", 1}, {"-x", 1}, {"navi48-idle-clamp", 1}, {"navi48-big", 0x1122334455667788ull} };
    // 1. the same answers as the real call, for present and absent names, 4 and 8 bytes; an absent name leaves the buffer alone
    for (int round = 0; round < 3; round++) {
        uint32_t v = 0xAAAAAAAAu; CHECK(cached(table, "navi48-userq", &v, 4) && v == 3u);
        v = 0xAAAAAAAAu; CHECK(!cached(table, "navi48-absent", &v, 4) && v == 0xAAAAAAAAu);
        v = 7u; CHECK(cached(table, "-x", &v, 4) && v == 1u);
        uint64_t w = 0; CHECK(cached(table, "navi48-big", &w, 8) && w == 0x1122334455667788ull);
        uint32_t lo = 0; CHECK(cached(table, "navi48-big", &lo, 4) && lo == 0x55667788u);   // the same name with another size: its own entry
    }
    CHECK(gRealCalls == 5);   // five distinct (name, size) pairs, each read once in three rounds
    // 2. keyed by the name's TEXT, not its address: a reused buffer with another name is another key
    char buf[32];
    std::strcpy(buf, "navi48-dalsmc"); uint32_t v = 0; CHECK(cached(table, buf, &v, 4) && v == 1u);
    std::strcpy(buf, "navi48-idle-clamp"); v = 9; CHECK(cached(table, buf, &v, 4) && v == 1u);
    std::strcpy(buf, "navi48-nothing"); v = 9; CHECK(!cached(table, buf, &v, 4) && v == 9u);
    std::string other("navi48-dalsmc"); v = 0; const unsigned long before = gRealCalls;
    CHECK(cached(table, other.c_str(), &v, 4) && v == 1u && gRealCalls == before);          // another address, same text: a hit
    // 3. what is not cached goes to the real call every time and still answers right
    char longName[80]; std::memset(longName, 'a', 60); longName[60] = 0; gArgs[longName] = 5;
    for (int i = 0; i < 3; i++) { v = 0; CHECK(cached(table, longName, &v, 4) && v == 5u); }
    uint8_t big[16] = {}; const unsigned long b3 = gRealCalls;
    CHECK(cached(table, "navi48-userq", big, 16)); CHECK(cached(table, "navi48-userq", big, 16)); CHECK(gRealCalls == b3 + 2);
    CHECK(!cached(table, "", &v, 4));                              // an empty name: straight to the real call
    { const unsigned long b4 = gRealCalls; CHECK(cached(table, "navi48-userq", nullptr, 4) && gRealCalls == b4 + 1); }   // no buffer: not cached
    // 4. many names: every one answered right, each read once; a FULL table falls back to the real call
    std::vector<std::string> names;
    for (int i = 0; i < 600; i++) { names.push_back("navi48-arg-" + std::to_string(i)); if (i % 3) gArgs[names.back()] = (uint64_t)i * 7u + 1u; }
    for (int round = 0; round < 2; round++)
        for (int i = 0; i < 600; i++) {
            uint32_t x = 0xDEADBEEFu; const bool p = cached(table, names[i].c_str(), &x, 4);
            CHECK(p == (i % 3 != 0) && x == (p ? (uint32_t)(i * 7 + 1) : 0xDEADBEEFu));
        }
    uint32_t ready = 0; for (uint32_t i = 0; i < kSlots; i++) if (table[i].state == kReady) ready++;
    CHECK(ready == kSlots);
    // 5. a slot someone else is still filling is skipped, not read
    static Entry t2[kSlots]; uint32_t h = 0; const uint32_t len = name_len_hash("navi48-userq", &h); CHECK(len == 12u);
    t2[h & (kSlots - 1u)].state = kFilling;
    v = 0; CHECK(cached(t2, "navi48-userq", &v, 4) && v == 3u && t2[(h + 1u) & (kSlots - 1u)].state == kReady);
    std::printf("%lu real calls in all; %s\n", gRealCalls, fails ? "FAILED" : "ALL PASSED");
    return fails ? 1 : 0;
}
