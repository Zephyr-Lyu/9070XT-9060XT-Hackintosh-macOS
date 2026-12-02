// appallow_test.cpp (0.1.92): the application allow-list of the kernel (amd/native_g4_pure.h, 1024 entries since 0.1.92) and the early
// NVRAM list it is seeded from at the start of a boot (amd/n48_applist_pure.h, 128 keys).
// Build: clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined -Isrc -Isrc/amd tests/appallow_test.cpp -o /tmp/appallow_test -pthread
#include "native_g4_pure.h"
#include "n48_applist_pure.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <set>
#include <thread>
#include <vector>
using namespace n48native::g4;
static unsigned long checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint64_t list_arg(uint64_t page) { return n48a_arg(N48A_OP_LIST, page); }

int main() {
    // ---- sizes
    CHECK(kMaxEntries == 1024u);
    CHECK(kListPerPage == 9u && kListPages == 114u);
    CHECK(sizeof(uint64_t) * kMaxEntries == 8192u);                   // 8 KiB of kext data
    CHECK(n48applist::kMaxKeys == 128u && n48applist::kMaxKeys <= kMaxEntries);
    CHECK(n48applist::kMaxText == 128u * 16u);

    // ---- fill the whole table, one more is FULL
    static uint64_t l[kMaxEntries];
    uint64_t o[kOutN];
    for (uint64_t k = 1; k <= kMaxEntries; k++) CHECK(al_add(l, 0x1000 + k) == kAllowOk);
    CHECK(al_count(l) == kMaxEntries);
    CHECK(al_add(l, 0x9999999) == kAllowFull);
    CHECK(al_add(l, 0x1000 + 1) == kAllowExists);                      // a present key is never FULL
    CHECK(al_contains(l, 0x1000 + kMaxEntries) && !al_contains(l, 0x9999999));
    // the verb reports the real size in o[3] (apps2.py reads it as "of N")
    CHECK(verb_run(true, l, n48a_arg(N48A_OP_ADD, 0x9999999), o) == kAllowFull && o[0] == kAllowFull && o[1] == kMaxEntries && o[3] == 1024u);
    CHECK(verb_run(false, l, list_arg(0), o) == kAllowOff && o[3] == 1024u);

    // ---- every page 0..113 is accepted and together they return every entry exactly once; page 114 is a bad argument
    {
        std::set<uint64_t> seen; unsigned n = 0;
        for (uint64_t pg = 0; pg < kListPages; pg++) {
            CHECK(args_ok(kActAppAllow, list_arg(pg)));
            CHECK(verb_run(true, l, list_arg(pg), o) == kAllowOk && o[2] == N48A_OP_LIST && o[1] == kMaxEntries);
            for (uint32_t i = 0; i < kListPerPage; i++) if (o[4 + i]) { seen.insert(o[4 + i]); n++; }
        }
        CHECK(n == kMaxEntries && seen.size() == kMaxEntries);
        // the last page holds 1024 - 113 * 9 = 7 entries and two empty slots (no read past the table)
        verb_run(true, l, list_arg(kListPages - 1), o);
        CHECK(o[4 + 6] == 0x1000 + kMaxEntries && o[4 + 7] == 0 && o[4 + 8] == 0);
        CHECK(!args_ok(kActAppAllow, list_arg(kListPages)) && verb_run(true, l, list_arg(kListPages), o) == kAllowBadArg);
        CHECK(!native_exempt(true, kActAppAllow, list_arg(kListPages)) && native_exempt(true, kActAppAllow, list_arg(kListPages - 1)));
    }

    // ---- remove frees a slot anywhere in the table (also beyond the old 128)
    CHECK(al_remove(l, 0x1000 + 900) == kAllowOk && al_count(l) == kMaxEntries - 1);
    CHECK(al_add(l, 0x9999999) == kAllowOk && al_contains(l, 0x9999999) && l[899] == 0x9999999);
    CHECK(al_add(l, 0x7777777) == kAllowFull);
    std::memset(l, 0, sizeof(l));

    // ---- concurrent adders: 8 threads, 1024 distinct keys plus duplicates; every key once, nothing lost
    {
        std::vector<std::thread> t;
        for (int w = 0; w < 8; w++)
            t.emplace_back([w] { for (uint64_t k = 0; k < kMaxEntries; k++) if ((k + (uint64_t)w) % 2 == 0 || w == 0) (void)al_add(l, 0x50000 + k); });
        for (auto &x : t) x.join();
        std::set<uint64_t> s; unsigned nz = 0;
        for (uint32_t i = 0; i < kMaxEntries; i++) if (l[i]) { s.insert(l[i]); nz++; }
        CHECK(nz == kMaxEntries && s.size() == kMaxEntries);
        std::memset(l, 0, sizeof(l));
    }

    // ---- the early list: 128 keys parse, 129 are refused (all or nothing), duplicates dropped, then the preload loop's bound
    {
        std::string text;
        for (unsigned i = 1; i <= 128; i++) { char b[24]; std::snprintf(b, sizeof(b), "%s%x", i > 1 ? "," : "", 0xabc000 + i); text += b; }
        static uint64_t keys[n48applist::kMaxKeys];
        CHECK(text.size() <= n48applist::kMaxText);
        CHECK(n48applist::parse(text.data(), text.size(), keys) == 128u && keys[0] == 0xabc001 && keys[127] == 0xabc080);
        std::string dup = text + ",abc001";                              // a duplicate is dropped, not counted
        CHECK(n48applist::parse(dup.data(), dup.size(), keys) == 128u);
        std::string more = text + ",abcfff";
        CHECK(n48applist::parse(more.data(), more.size(), keys) == 0u);
        CHECK(n48applist::parse("0", 1, keys) == 0u && n48applist::parse("1,,2", 4, keys) == 0u && n48applist::parse("1000000000000000", 16, keys) == 0u);
        // the 128 early keys take 128 of the 1024 slots: 896 stay free for the service's list
        n48applist::parse(text.data(), text.size(), keys);
        for (unsigned i = 0; i < 128; i++) CHECK(al_add(l, keys[i]) == kAllowOk);
        unsigned added = 0;
        for (uint64_t k = 1; k <= kMaxEntries; k++) if (al_add(l, 0x70000 + k) == kAllowOk) added++;
        CHECK(added == kMaxEntries - 128u && al_count(l) == kMaxEntries);
    }

    // ---- the key is the one nb/applist.py and apps2 compute (FNV-1a 60-bit of the first 16 characters)
    CHECK(n48a_comm_key("Google Chrome Helper (GPU)") == n48a_comm_key("Google Chrome He"));
    CHECK(n48a_comm_key("") == (0xcbf29ce484222325ull & N48A_KEY_MASK));

    std::printf("appallow_test: %lu checks, %lu failures\n", checks, fails);
    return fails ? 1 : 0;
}
