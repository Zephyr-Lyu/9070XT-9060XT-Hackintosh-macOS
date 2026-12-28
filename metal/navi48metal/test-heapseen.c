// Host test of the shortcut in n48_heap_touch_seen (n48_heap_memory.inc): activating a placed object is skipped while nothing changed in any heap
// since that object was last seen active. Two copies of the same heaps, one always activated, one with the shortcut: every answer and every
// block must stay the same while objects are placed, released and used in random order.
#include "n48_heap_memory.h"
#include "n48_test_source.h"
#include <stdio.h>
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
static uint64_t R = 88172645463325252ull; static uint32_t rnd(uint32_t n) { R ^= R << 13; R ^= R >> 7; R ^= R << 17; return (uint32_t)((R >> 11) % n); }
static uint64_t epoch = 1, walks;
static int touch(n48hm_heap *h, uint64_t id, uint64_t *seen) {   // n48_heap_touch_seen
    const uint64_t e = epoch; if (*seen == e) return 0;
    int any = 0; const int r = n48hm_activate_any(h, id, &any); if (any) epoch++;
    walks++; *seen = e; return r;
}
int main(int argc, char **argv) {
    enum { H = 3, N = 40 }; n48hm_heap a[H] = { { 0 } }, b[H] = { { 0 } }; struct { uint64_t id, seen; int heap; } o[N] = { { 0 } }; uint64_t uses = 0, changed = 0;
    for (int i = 0; i < H; i++) a[i].size = b[i].size = 1u << 20;
    for (uint32_t step = 0; step < 400000; step++) {
        const uint32_t i = rnd(rnd(4) ? 8 : N);
        if (!o[i].id || rnd(400) == 0) {   // placed anew, over whatever is there
            if (o[i].id) { n48hm_release(&a[o[i].heap], o[i].id); n48hm_release(&b[o[i].heap], o[i].id); }
            const uint64_t off = (uint64_t)rnd(60) << 14, size = (uint64_t)(1 + rnd(4)) << 14; uint64_t at, x, y; const int h = (int)rnd(H);
            CHECK(n48hm_place(&a[h], size, 16384, 1, off, &at, &x) && n48hm_place(&b[h], size, 16384, 1, off, &at, &y) && x == y);
            o[i].id = x; o[i].heap = h; o[i].seen = 0;
        } else if (rnd(900) == 0) { n48hm_release(&a[o[i].heap], o[i].id); n48hm_release(&b[o[i].heap], o[i].id); }   // makeAliasable: the object stays and is used again
        const int h = o[i].heap; for (uint32_t k = 1 + rnd(6); k; k--) { const int p = n48hm_activate(&a[h], o[i].id), q = touch(&b[h], o[i].id, &o[i].seen); CHECK(p == q); uses++; changed += (uint64_t)p; }
        CHECK(a[h].count == b[h].count); for (size_t j = 0; j < a[h].count; j++) CHECK(a[h].blocks[j].id == b[h].blocks[j].id && a[h].blocks[j].active == b[h].blocks[j].active);
    }
    CHECK(changed > 1000 && walks < uses);
    char *src = n48_bundle_source(argc > 1 ? argv[1] : "."); CHECK(src);
    if (!strstr(src, "n48_heap_touch_seen(_hpHeap, _hpId, &_hpSeen)")) { printf("FAIL: the bundle does not use the shortcut\n"); return 1; }
    free(src); printf("test-heapseen: PASS (%llu uses, %llu changed something, %llu walks)\n", (unsigned long long)uses, (unsigned long long)changed, (unsigned long long)walks); return 0;
}
