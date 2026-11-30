// 0.0.952 host test: leaf page-table entries written in fenced RUNS (native_s1c_pure.h pt_wr_leaf / pt_sync) give exactly the
// tree the one-fence-per-store code gave, never read an entry that is still unfenced, and leave nothing unfenced behind.
#include "native_hostimport_pure.h"
#include <cstdio>
#include <cstdint>
#include <map>
#include <vector>
using namespace n48native::s1c;
static int fails;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
// The old memory: every store visible at once.
struct Plain {
    std::map<uint64_t, uint64_t> mem; uint64_t next = 0x100000ull; uint64_t stores = 0;
    uint64_t rd(uint64_t pa, uint32_t idx) { auto it = mem.find(pa + idx * 8ull); return it == mem.end() ? 0ull : it->second; }
    void wr(uint64_t pa, uint32_t idx, uint64_t v) { mem[pa + idx * 8ull] = v; stores++; }
    uint64_t alloc_page() { const uint64_t p = next; next += 4096ull; return p; }
};
// A write-combining memory: wr_nf stores are NOT visible to rd until sync(); a read of a pending address is an error.
struct Combining : Plain {
    std::map<uint64_t, uint64_t> pending; uint64_t fences = 0, staleReads = 0, maxPending = 0;
    uint64_t rd(uint64_t pa, uint32_t idx) { if (pending.count(pa + idx * 8ull)) staleReads++; return Plain::rd(pa, idx); }
    void wr(uint64_t pa, uint32_t idx, uint64_t v) { sync(); Plain::wr(pa, idx, v); fences++; }   // a fenced store also flushes what is pending
    void wr_nf(uint64_t pa, uint32_t idx, uint64_t v) { pending[pa + idx * 8ull] = v; stores++; if (pending.size() > maxPending) maxPending = pending.size(); }
    void sync() { for (auto &kv : pending) mem[kv.first] = kv.second; pending.clear(); fences++; }
};
int main() {
    const uint64_t flags = 0x73ull;   // any non-zero leaf flag word the encoder takes
    struct Case { uint64_t va, pages; } cases[] = { { 0x800000000ull, 1 }, { 0x800001000ull, 511 }, { 0x8001ff000ull, 2 }, { 0x900000000ull, 15872 }, { 0x9100ff000ull, 32768 } };
    for (const Case &c : cases) {
        Plain a; Combining b; const uint64_t rootA = a.alloc_page(), rootB = b.alloc_page();
        std::vector<uint64_t> pa(c.pages); for (uint64_t i = 0; i < c.pages; i++) pa[i] = 0x40000000ull + ((i * 7919ull) % 1000003ull) * 4096ull;
        // a host import (scattered pages) and a contiguous range
        const uint32_t ra = pt_map_pages(rootA, c.va, c.pages, pa.data(), flags, a), rb = pt_map_pages(rootB, c.va, c.pages, pa.data(), flags, b);
        CHECK(ra == kOk && rb == kOk && b.pending.empty() && b.staleReads == 0);
        CHECK(a.mem == b.mem);
        const uint64_t runs = (c.pages + (c.va / 4096ull % 512ull) + 511ull) / 512ull;
        CHECK(b.maxPending <= 512);
        std::printf("map %llu pages: plain memory %llu fenced stores; combining memory %llu fences for %llu stores (%llu runs)\n", (unsigned long long)c.pages,
                    (unsigned long long)a.stores, (unsigned long long)b.fences, (unsigned long long)b.stores, (unsigned long long)runs);
        CHECK(b.fences <= runs + 3 * runs + 8);   // one per run + the directory entries of new tables
        uint64_t leaf = 0;
        for (uint64_t i = 0; i < c.pages; i += (c.pages > 64 ? c.pages / 61 : 1)) { CHECK(pt_walk(rootB, c.va + i * 4096ull, b, &leaf) == pa[i]); }
        CHECK(pt_walk(rootB, c.va + (c.pages - 1) * 4096ull, b, &leaf) == pa[c.pages - 1]);
        // unmap: everything gone in both, nothing pending
        const uint64_t f0 = b.fences;
        pt_unmap(rootA, c.va, c.pages, a); pt_unmap(rootB, c.va, c.pages, b);
        CHECK(b.pending.empty() && b.staleReads == 0 && a.mem == b.mem && b.fences - f0 <= runs);
        CHECK(pt_walk(rootB, c.va, b, &leaf) == 0ull && pt_walk(rootB, c.va + (c.pages - 1) * 4096ull, b, &leaf) == 0ull);
        // the contiguous mapper
        Plain a2; Combining b2; const uint64_t r2a = a2.alloc_page(), r2b = b2.alloc_page();
        CHECK(pt_map(r2a, c.va, c.pages, 0x80000000ull, flags, a2) == kOk && pt_map(r2b, c.va, c.pages, 0x80000000ull, flags, b2) == kOk);
        CHECK(a2.mem == b2.mem && b2.pending.empty() && b2.staleReads == 0);
        CHECK(pt_walk(r2b, c.va + (c.pages - 1) * 4096ull, b2, &leaf) == 0x80000000ull + (c.pages - 1) * 4096ull);
    }
    std::printf("%s\n", fails ? "FAILED" : "ALL PASSED");
    return fails ? 1 : 0;
}
