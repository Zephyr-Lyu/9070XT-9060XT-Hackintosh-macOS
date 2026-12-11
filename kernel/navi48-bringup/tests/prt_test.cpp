// Host test of the 0.1.126 PRT / CLEAR / REPLACE helpers (native_s1c_pure.h). clang++ -std=c++17 -Isrc/amd tests/prt_test.cpp
#include <cstdio>
#include <cstring>
#include <map>
#include "native_s1c_pure.h"
using namespace n48native; using namespace n48native::s1c;
static int fails = 0;
#define T(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
struct Mem { std::map<uint64_t, uint64_t> w; uint64_t next = 0x100000;
    uint64_t rd(uint64_t pa, uint32_t i) { auto it = w.find(pa + i * 8ull); return it == w.end() ? 0 : it->second; }
    void wr(uint64_t pa, uint32_t i, uint64_t v) { w[pa + i * 8ull] = v; }
    uint64_t alloc_page() { uint64_t p = next; next += 4096; return p; } };
static VaReq chk(uint32_t op, uint32_t h, uint32_t fl, uint64_t off, bool prt) { return gemva_check(op, h, 0, fl, 0x800000000ull, off, 0x20000, 0, 0, 0, 0, prt); }
int main() {
    const uint32_t P = N48N_VM_PAGE_PRT, RW = N48N_VM_PAGE_READABLE | N48N_VM_PAGE_WRITEABLE;
    // old rules unchanged without prtOk
    T(chk(N48N_VA_OP_MAP, 0, P, 0, false).rc == kUnsupported); T(chk(N48N_VA_OP_CLEAR, 0, 0, 0, false).rc == kUnsupported);
    T(chk(N48N_VA_OP_REPLACE, 3, RW, 0, false).rc == kUnsupported); T(chk(N48N_VA_OP_MAP, 3, RW, 0, false).rc == kOk);
    // new rules
    T(chk(N48N_VA_OP_MAP, 0, P, 0, true).rc == kOk); T(chk(N48N_VA_OP_REPLACE, 0, P, 0, true).rc == kOk);
    T(chk(N48N_VA_OP_REPLACE, 3, RW, 0x1000, true).rc == kOk); T(chk(N48N_VA_OP_CLEAR, 0, 0, 0, true).rc == kOk);
    T(chk(N48N_VA_OP_CLEAR, 3, 0, 0, true).rc == kBadArg); T(chk(N48N_VA_OP_UNMAP, 0, P, 0, true).rc == kBadArg);
    T(chk(N48N_VA_OP_MAP, 3, P, 0, true).rc == kBadArg); T(chk(N48N_VA_OP_MAP, 0, RW, 0, true).rc == kUnsupported);
    T(chk(N48N_VA_OP_MAP, 0, P, 0x1000, true).rc == kBadArg); T(chk(N48N_VA_OP_UNMAP, 3, RW, 0, true).rc == kOk);
    // carve
    VaEnt t[8] = {}; t[0] = VaEnt{ 0x10000, 0x40000, 0, 0, P };   // PRT 0x10000..0x50000
    T(va_carve_need(t, 1, 0x20000, 0x10000) == 1);
    uint32_t sl[2]; T(va_free_slots(t, 8, 2, sl) == 2 && sl[0] == 1 && sl[1] == 2);
    va_carve(t, 1, 0x20000, 0x10000, sl[0]); t[sl[1]] = VaEnt{ 0x20000, 0x10000, 0x5000, 7, RW };
    T(t[0].start == 0x10000 && t[0].size == 0x10000); T(t[1].start == 0x30000 && t[1].size == 0x20000 && t[1].handle == 0);
    T(va_overlap(t, 3, 0x20000, 0x10000) == 2);
    // REPLACE the BO page back to PRT: carve removes it whole
    T(va_carve_need(t, 3, 0x20000, 0x10000) == 0); va_carve(t, 3, 0x20000, 0x10000, 0xFFFFFFFFu); T(!va_ent_used(t[2]));
    // edge carve keeps BO offset in step
    VaEnt u[4] = {}; u[0] = VaEnt{ 0x100000, 0x30000, 0x2000, 5, RW };
    va_carve(u, 1, 0xF0000, 0x20000, 0xFFFFFFFFu); T(u[0].start == 0x110000 && u[0].size == 0x20000 && u[0].off == 0x12000);
    va_carve(u, 1, 0x120000, 0x20000, 0xFFFFFFFFu); T(u[0].start == 0x110000 && u[0].size == 0x10000 && u[0].off == 0x12000);
    VaEnt v[4] = {}; v[0] = VaEnt{ 0x100000, 0x30000, 0x2000, 5, RW }; va_carve(v, 1, 0x110000, 0x10000, 1);
    T(v[0].size == 0x10000 && v[1].start == 0x120000 && v[1].size == 0x10000 && v[1].off == 0x22000 && v[1].handle == 5);
    // CLEAR across two entries
    va_carve(v, 2, 0x0, 0x200000, 0xFFFFFFFFu); T(!va_ent_used(v[0]) && !va_ent_used(v[1]));
    // pt_fill: PRT word, 600 pages across a PTB boundary
    Mem m; const uint64_t root = m.alloc_page(); const uint64_t pte = pte_encode(0, kPrtLeafFlags);
    T(pte == (kPtePrt | kPteSystem | kPteSnooped | kPteIsPte)); T((pte & kPteValid) == 0);
    T(pt_fill(root, 0x800000000ull - 0x100000, 600, pte, m) == kOk);
    uint64_t leaf = 0; (void)pt_walk(root, 0x800000000ull - 0x100000 + 599 * 4096ull, m, &leaf); T(leaf == pte);
    (void)pt_walk(root, 0x800000000ull - 0x100000 + 600 * 4096ull, m, &leaf);
    pt_unmap(root, 0x800000000ull - 0x100000, 600, m); (void)pt_walk(root, 0x800000000ull - 0x100000, m, &leaf); T(leaf == 0);
    // pt_unmap over a huge, mostly empty range (what a CLEAR may name): it must skip missing tables whole and still clear every
    // leaf that exists, wherever it sits in the range
    { struct Counted : Mem { uint64_t reads = 0; uint64_t rd(uint64_t pa, uint32_t i) { reads++; return Mem::rd(pa, i); } } c;
      const uint64_t r2 = c.alloc_page(); const uint64_t first = 0x10000ull, all = ((1ull << 47) - first) / 4096ull;
      pt_unmap(r2, first, all, c); T(c.reads <= 256);                          // empty root: one read per 512 GiB slot
      const uint64_t far[3] = { first, 0x7654321F000ull, (1ull << 47) - 4096ull };   // first page, an unaligned middle, last page
      for (uint64_t a : far) T(pt_fill(r2, a, 1, pte, c) == kOk);
      c.reads = 0; pt_unmap(r2, first, all, c); T(c.reads < 8192);
      for (uint64_t a : far) { leaf = 1; (void)pt_walk(r2, a, c, &leaf); T(leaf == 0); }
      // a clear that starts and ends inside one table touches only its own leaves
      T(pt_fill(r2, 0x200000ull, 512, pte, c) == kOk); pt_unmap(r2, 0x200000ull + 4096ull, 510, c);
      (void)pt_walk(r2, 0x200000ull, c, &leaf); T(leaf == pte); (void)pt_walk(r2, 0x200000ull + 511 * 4096ull, c, &leaf); T(leaf == pte);
      (void)pt_walk(r2, 0x200000ull + 4096ull, c, &leaf); T(leaf == 0); (void)pt_walk(r2, 0x200000ull + 510 * 4096ull, c, &leaf); T(leaf == 0); }
    printf("%s (%d failures)\n", fails ? "FAIL" : "PASS", fails); return fails != 0;
}
