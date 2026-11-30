/* Metal 51: pure pending/committed residency membership and logical footprint.
 * The caller owns/retains objects identified by these integer tokens and serializes
 * access. Heap bytes are the driver's existing budget accounting, not physical VRAM.
 * Texture views share a backing token; membership remains unique by object identity.
 */
#ifndef N48_M4RES_H
#define N48_M4RES_H
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* Metal 51: allocation hooks permit deterministic host tests of atomic failures. */
#ifndef N48M4RES_MALLOC
#define N48M4RES_MALLOC malloc
#endif
#ifndef N48M4RES_FREE
#define N48M4RES_FREE free
#endif

enum n48m4res_result {
    N48M4RES_OK = 0,
    N48M4RES_INVALID,
    N48M4RES_NOMEM,
    N48M4RES_OVERFLOW
};
typedef struct {
    uint64_t identity, backing, heap, bytes;
    int is_heap;
} n48m4res_entry;
typedef struct {
    n48m4res_entry *pending, *committed;
    size_t count, capacity, committed_count;
    uint64_t allocated_size;
    int residency_requested;
} n48m4res;

/* Metal 51: reserve publishes only a successful replacement, preserving all state
 * on overflow or allocation failure. Initial capacity is an allocation hint only. */
static inline enum n48m4res_result n48m4res_reserve(n48m4res *s, size_t capacity) {
    if (!s) return N48M4RES_INVALID;
    if (capacity <= s->capacity) return N48M4RES_OK;
    if (capacity > SIZE_MAX / sizeof(n48m4res_entry)) return N48M4RES_OVERFLOW;
    n48m4res_entry *p = (n48m4res_entry *)N48M4RES_MALLOC(capacity * sizeof(*p));
    if (!p) return N48M4RES_NOMEM;
    if (s->count) memcpy(p, s->pending, s->count * sizeof(*p));
    N48M4RES_FREE(s->pending);
    s->pending = p; s->capacity = capacity;
    return N48M4RES_OK;
}
static inline enum n48m4res_result n48m4res_init(n48m4res *s, size_t initial_capacity) {
    if (!s) return N48M4RES_INVALID;
    memset(s, 0, sizeof(*s));
    return n48m4res_reserve(s, initial_capacity);
}
static inline void n48m4res_destroy(n48m4res *s) {
    if (!s) return;
    N48M4RES_FREE(s->pending); N48M4RES_FREE(s->committed);
    memset(s, 0, sizeof(*s));
}
/* Metal 51: indices preserve insertion order and match the shell's ownership array. */
static inline size_t n48m4res_find(const n48m4res *s, uint64_t identity) {
    if (s && identity) for (size_t i = 0; i < s->count; i++)
        if (s->pending[i].identity == identity) return i;
    return SIZE_MAX;
}
static inline int n48m4res_contains(const n48m4res *s, uint64_t identity) {
    return n48m4res_find(s, identity) != SIZE_MAX;
}
static inline enum n48m4res_result n48m4res_add(n48m4res *s, n48m4res_entry entry) {
    if (!s || !entry.identity || !entry.backing ||
        (entry.is_heap != 0 && entry.is_heap != 1) || (entry.is_heap && entry.heap))
        return N48M4RES_INVALID;
    if (n48m4res_contains(s, entry.identity)) return N48M4RES_OK;
    if (s->count == SIZE_MAX) return N48M4RES_OVERFLOW;
    if (s->count == s->capacity) {
        size_t capacity = s->capacity ? s->capacity : 8;
        if (capacity <= s->count) {
            if (capacity > SIZE_MAX / 2) capacity = s->count + 1;
            else capacity *= 2;
        }
        enum n48m4res_result r = n48m4res_reserve(s, capacity);
        if (r != N48M4RES_OK) return r;
    }
    s->pending[s->count++] = entry;
    return N48M4RES_OK;
}
static inline enum n48m4res_result n48m4res_remove(n48m4res *s, uint64_t identity) {
    if (!s || !identity) return N48M4RES_INVALID;
    size_t i = n48m4res_find(s, identity);
    if (i == SIZE_MAX) return N48M4RES_OK;
    if (i + 1 < s->count)
        memmove(s->pending + i, s->pending + i + 1, (s->count - i - 1) * sizeof(*s->pending));
    s->count--;
    return N48M4RES_OK;
}
static inline void n48m4res_remove_all(n48m4res *s) {
    if (s) s->count = 0;
}

/* Metal 51: count each backing once; a present heap covers its member resources.
 * Same-backing aliases use the largest reported extent, independent of insertion
 * order. These are logical allocatedSize bytes; private driver copies and pool
 * slabs are not a physical-memory census. Committed size never wraps silently. */
static inline enum n48m4res_result n48m4res_footprint(const n48m4res_entry *entries,
                                                    size_t count, uint64_t *bytes) {
    if (!bytes || (count && !entries)) return N48M4RES_INVALID;
    uint64_t total = 0;
    for (size_t i = 0; i < count; i++) {
        int seen = 0, covered = 0;
        uint64_t extent = entries[i].bytes;
        for (size_t j = 0; j < i; j++)
            if (entries[j].backing == entries[i].backing) { seen = 1; break; }
        if (seen) continue;
        for (size_t j = 0; j < count; j++) {
            if (entries[j].backing == entries[i].backing && entries[j].bytes > extent)
                extent = entries[j].bytes;
            if (!entries[i].is_heap && entries[i].heap && entries[j].is_heap &&
                entries[j].identity == entries[i].heap) covered = 1;
        }
        if (covered) continue;
        if (extent > UINT64_MAX - total) return N48M4RES_OVERFLOW;
        total += extent;
    }
    *bytes = total;
    return N48M4RES_OK;
}
/* Metal 51: callers may retain a copied committed snapshot across future commits.
 * Outputs are unchanged on failure; release a successful nonempty copy with FREE. */
static inline enum n48m4res_result n48m4res_snapshot(const n48m4res *s,
                                                   n48m4res_entry **entries, size_t *count) {
    if (!s || !entries || !count) return N48M4RES_INVALID;
    n48m4res_entry *copy = NULL;
    if (s->committed_count) {
        if (s->committed_count > SIZE_MAX / sizeof(*copy)) return N48M4RES_OVERFLOW;
        copy = (n48m4res_entry *)N48M4RES_MALLOC(s->committed_count * sizeof(*copy));
        if (!copy) return N48M4RES_NOMEM;
        memcpy(copy, s->committed, s->committed_count * sizeof(*copy));
    }
    *entries = copy; *count = s->committed_count;
    return N48M4RES_OK;
}
/* Metal 51: prepare bytes and storage first; failed commits preserve old residency. */
static inline enum n48m4res_result n48m4res_commit(n48m4res *s) {
    if (!s) return N48M4RES_INVALID;
    uint64_t bytes;
    enum n48m4res_result r = n48m4res_footprint(s->pending, s->count, &bytes);
    if (r != N48M4RES_OK) return r;
    n48m4res_entry *copy = NULL;
    if (s->count) {
        if (s->count > SIZE_MAX / sizeof(*copy)) return N48M4RES_OVERFLOW;
        copy = (n48m4res_entry *)N48M4RES_MALLOC(s->count * sizeof(*copy));
        if (!copy) return N48M4RES_NOMEM;
        memcpy(copy, s->pending, s->count * sizeof(*copy));
    }
    N48M4RES_FREE(s->committed);
    s->committed = copy; s->committed_count = s->count; s->allocated_size = bytes;
    return N48M4RES_OK;
}
/* Metal 51: requests are tracked without evicting always-resident legacy memory. */
static inline void n48m4res_request(n48m4res *s) { if (s) s->residency_requested = 1; }
static inline void n48m4res_end(n48m4res *s) { if (s) s->residency_requested = 0; }
#endif
