// M65: Vulkan-independent placement policy. All intervals are half-open.
#ifndef N48_HEAP_MEMORY_H
#define N48_HEAP_MEMORY_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
typedef struct { uint64_t off, size, id; int active; } n48hm_block;
typedef struct { uint64_t size, next; n48hm_block *blocks; size_t count, capacity; } n48hm_heap;
static inline int n48hm_pow2(uint64_t a) { return a && !(a & (a - 1)); }
static inline int n48hm_round(uint64_t n, uint64_t a, uint64_t *out) {
    if (!n48hm_pow2(a) || n > UINT64_MAX - (a - 1)) return 0;
    *out = (n + a - 1) & ~(a - 1); return 1;
}
// Padding both size and alignment prevents linear/optimal resources sharing a
// bufferImageGranularity page. The query and the allocator use this same answer.
static inline int n48hm_requirements(uint64_t size, uint64_t align, uint64_t gran,
                                    uint64_t *bytes, uint64_t *alignment) {
    if (!size || !n48hm_pow2(align) || !n48hm_pow2(gran)) return 0;
    *alignment = align > gran ? align : gran;
    return n48hm_round(size, *alignment, bytes);
}
static inline int n48hm_fits(uint64_t heap, uint64_t off, uint64_t size, uint64_t al) {
    return size && n48hm_pow2(al) && !(off & (al - 1)) && off <= heap && size <= heap - off;
}
// Metal enum values are pinned with static assertions in the Objective-C adapter.
static inline int n48hm_descriptor(uint64_t size, unsigned storage, unsigned cache, unsigned hazard,
                                   unsigned type, uint64_t *bytes) {
    return (type == 0 || type == 1) && (storage == 0 || storage == 2) && cache <= 1 && hazard <= 2 && size &&
        n48hm_round(size, 16384, bytes) && *bytes <= UINT64_C(0x300000000);
}
static inline int n48hm_options(unsigned storage, unsigned cache, unsigned hazard, uint64_t options) {
    unsigned st = (unsigned)((options >> 4) & 15), cc = (unsigned)(options & 15), hz = (unsigned)((options >> 8) & 3);
    return st == storage && cc == cache && (!hz || hz == hazard);
}
static inline int n48hm_texture_fields(uint64_t w, uint64_t h, uint64_t d, uint64_t layers, uint64_t levels, uint64_t samples) {
    return w && w <= UINT32_MAX && h && h <= UINT32_MAX && d && d <= UINT32_MAX &&
        layers && layers <= UINT32_MAX && levels && levels <= UINT32_MAX && samples && samples <= UINT32_MAX;
}
static inline int n48hm_type(uint32_t bits, uint32_t type) { return type < 32 && (bits & (UINT32_C(1) << type)) != 0; }
static inline int n48hm_overlap(n48hm_block a, n48hm_block b) {
    return a.off < b.off + b.size && b.off < a.off + a.size;
}
static inline uint64_t n48hm_available(const n48hm_heap *h, uint64_t al) {
    if (!al) al = 1;
    if (!n48hm_pow2(al)) { uint64_t p = 1; while (p < al && p <= UINT64_MAX / 2) p *= 2; if (p < al) return 0; al = p; }
    uint64_t end = 0, best = 0, at;
    for (size_t i = 0; i <= h->count; ++i) {
        uint64_t limit = i < h->count ? h->blocks[i].off : h->size;
        if (n48hm_round(end, al, &at) && at < limit && limit - at > best) best = limit - at;
        if (i < h->count && h->blocks[i].off + h->blocks[i].size > end) end = h->blocks[i].off + h->blocks[i].size;
    }
    return best;
}
static inline uint64_t n48hm_used(const n48hm_heap *h) {
    uint64_t end = 0, used = 0;
    for (size_t i = 0; i < h->count; ++i) {
        n48hm_block b = h->blocks[i]; uint64_t e = b.off + b.size;
        if (e > end) { used += e - (b.off > end ? b.off : end); end = e; }
    }
    return used; // union, including overlapping placement resources only once
}
static inline int n48hm_place(n48hm_heap *h, uint64_t size, uint64_t al, int placement,
                             uint64_t requested, uint64_t *offset, uint64_t *id) {
    uint64_t at = requested;
    if (!placement) {
        uint64_t end = 0; int found = 0;
        for (size_t i = 0; i <= h->count; ++i) {
            uint64_t limit = i < h->count ? h->blocks[i].off : h->size;
            if (n48hm_round(end, al, &at) && at <= limit && size <= limit - at) { found = 1; break; }
            if (i < h->count && h->blocks[i].off + h->blocks[i].size > end) end = h->blocks[i].off + h->blocks[i].size;
        }
        if (!found) return 0;
    }
    if (!n48hm_fits(h->size, at, size, al) || h->next == UINT64_MAX) return 0;
    if (h->count == h->capacity) {
        size_t cap = h->capacity ? h->capacity * 2 : 16;
        if (cap < h->capacity || cap > SIZE_MAX / sizeof(*h->blocks)) return 0;
        void *p = realloc(h->blocks, cap * sizeof(*h->blocks)); if (!p) return 0;
        h->blocks = p; h->capacity = cap;
    }
    size_t pos = 0; while (pos < h->count && h->blocks[pos].off <= at) ++pos;
    memmove(h->blocks + pos + 1, h->blocks + pos, (h->count - pos) * sizeof(*h->blocks));
    *id = ++h->next; *offset = at;
    h->blocks[pos] = (n48hm_block){at, size, *id, 0}; ++h->count; return 1;
}
static inline void n48hm_release(n48hm_heap *h, uint64_t id) {
    for (size_t i = 0; i < h->count; ++i) if (h->blocks[i].id == id) {
        memmove(h->blocks + i, h->blocks + i + 1, (--h->count - i) * sizeof(*h->blocks)); return;
    }
}
// Encode-time activation: switching between overlapping placed objects discards
// the old image contents/layout. Repeated use of the same object preserves them.
static inline int n48hm_activate_any(n48hm_heap *h, uint64_t id, int *any) {   // *any = the state of some block changed
    for (size_t i = 0; i < h->count; ++i) if (h->blocks[i].id == id) {
        int changed = !h->blocks[i].active;
        for (size_t j = 0; j < h->count; ++j)
            if (i != j && n48hm_overlap(h->blocks[i], h->blocks[j]) && h->blocks[j].active) { h->blocks[j].active = 0; *any = 1; }
        h->blocks[i].active = 1; if (changed) *any = 1;
        return changed;
    }
    return 0; // released/aliasable objects are no longer valid for new GPU work
}
static inline int n48hm_activate(n48hm_heap *h, uint64_t id) { int any = 0; return n48hm_activate_any(h, id, &any); }
#endif
