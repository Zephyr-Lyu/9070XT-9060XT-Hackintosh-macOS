/* Metal 51: generation-safe driver resource IDs, not shader-visible descriptors.
 * Low 32 bits are slot+1, high 32 bits the generation. Zero never names a resource.
 * The caller serializes access and owns the represented objects separately.
 */
#ifndef N48_M4ID_H
#define N48_M4ID_H
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#ifndef N48M4ID_MALLOC
#define N48M4ID_MALLOC malloc
#endif
#ifndef N48M4ID_FREE
#define N48M4ID_FREE free
#endif

enum n48m4id_result {
    N48M4ID_OK = 0, N48M4ID_INVALID, N48M4ID_STALE, N48M4ID_NOMEM, N48M4ID_OVERFLOW
};
enum n48m4id_kind { N48M4ID_TEXTURE = 1, N48M4ID_SAMPLER = 2 };
typedef struct {
    uint64_t identity;
    uint32_t generation, kind;
    int live, quarantined;
} n48m4id_entry;
typedef struct {
    n48m4id_entry *entries;
    size_t count, capacity; /* Metal 51: count is the slot high-water mark, not live count. */
} n48m4id;

static inline void n48m4id_init(n48m4id *s) { if (s) memset(s, 0, sizeof(*s)); }
static inline void n48m4id_destroy(n48m4id *s) {
    if (s) { N48M4ID_FREE(s->entries); memset(s, 0, sizeof(*s)); }
}
static inline enum n48m4id_result n48m4id_reserve(n48m4id *s, size_t capacity) {
    if (!s) return N48M4ID_INVALID;
    if (capacity <= s->capacity) return N48M4ID_OK;
    if (capacity > UINT32_MAX || capacity > SIZE_MAX / sizeof(n48m4id_entry)) return N48M4ID_OVERFLOW;
    n48m4id_entry *p = (n48m4id_entry *)N48M4ID_MALLOC(capacity * sizeof(*p));
    if (!p) return N48M4ID_NOMEM;
    if (s->count) memcpy(p, s->entries, s->count * sizeof(*p));
    N48M4ID_FREE(s->entries); s->entries = p; s->capacity = capacity;
    return N48M4ID_OK;
}
/* Metal 51: encoding is shared by export/lookup, with no object pointer bits in IDs. */
static inline uint64_t n48m4id_value(size_t index, uint32_t generation) {
    if (index >= UINT32_MAX || !generation) return 0;
    return ((uint64_t)generation << 32) | ((uint64_t)index + 1);
}
/* Metal 51: only the two implemented resource classes may enter this registry.
 * Re-registering a live identity is stable only when its kind is unchanged. */
static inline enum n48m4id_result n48m4id_add(n48m4id *s, uint64_t identity,
                                            uint32_t kind, uint64_t *id) {
    if (!s || !identity || (kind != N48M4ID_TEXTURE && kind != N48M4ID_SAMPLER) || !id)
        return N48M4ID_INVALID;
    size_t slot = SIZE_MAX;
    for (size_t i = 0; i < s->count; i++) {
        const n48m4id_entry *e = s->entries + i;
        if (e->live && e->identity == identity) {
            if (e->kind != kind) return N48M4ID_INVALID;
            *id = n48m4id_value(i, e->generation); return N48M4ID_OK;
        }
        if (!e->live && !e->quarantined && slot == SIZE_MAX) slot = i;
    }
    if (slot == SIZE_MAX) {
        if (s->count >= UINT32_MAX) return N48M4ID_OVERFLOW;
        if (s->count == s->capacity) {
            size_t capacity = s->capacity ? s->capacity : 8;
            if (capacity <= s->count)
                capacity = capacity > UINT32_MAX / 2 ? s->count + 1 : capacity * 2;
            enum n48m4id_result r = n48m4id_reserve(s, capacity);
            if (r != N48M4ID_OK) return r;
        }
        slot = s->count++;
        s->entries[slot] = (n48m4id_entry){ .generation = 1 };
    }
    n48m4id_entry *e = s->entries + slot;
    e->identity = identity; e->kind = kind; e->live = 1;
    *id = n48m4id_value(slot, e->generation);
    return N48M4ID_OK;
}
/* Metal 51: retired generations are invalid immediately. A generation at the
 * maximum is quarantined forever instead of wrapping and resurrecting stale IDs. */
static inline enum n48m4id_result n48m4id_retire(n48m4id *s, uint64_t id) {
    uint32_t low = (uint32_t)id, generation = (uint32_t)(id >> 32);
    if (!s || !low || !generation) return N48M4ID_INVALID;
    size_t slot = (size_t)low - 1;
    if (slot >= s->count) return N48M4ID_STALE;
    n48m4id_entry *e = s->entries + slot;
    if (!e->live || e->generation != generation) return N48M4ID_STALE;
    e->live = 0; e->identity = 0; e->kind = 0;
    if (e->generation == UINT32_MAX) e->quarantined = 1;
    else e->generation++;
    return N48M4ID_OK;
}
static inline enum n48m4id_result n48m4id_lookup(const n48m4id *s, uint64_t id,
                                               uint32_t kind, uint64_t *identity) {
    uint32_t low = (uint32_t)id, generation = (uint32_t)(id >> 32);
    if (!s || !low || !generation || (kind != N48M4ID_TEXTURE && kind != N48M4ID_SAMPLER) || !identity)
        return N48M4ID_INVALID;
    size_t slot = (size_t)low - 1;
    if (slot >= s->count) return N48M4ID_STALE;
    const n48m4id_entry *e = s->entries + slot;
    if (!e->live || e->generation != generation) return N48M4ID_STALE;
    if (e->kind != kind) return N48M4ID_INVALID;
    *identity = e->identity; return N48M4ID_OK;
}
#endif
