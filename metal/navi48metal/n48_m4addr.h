/* Metal 51: driver-only buffer addresses. These tokens are not Vulkan addresses
 * and must never be advertised as pointers that shader code can dereference.
 * The caller serializes access and owns the resources represented by identities.
 */
#ifndef N48_M4ADDR_H
#define N48_M4ADDR_H
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#ifndef N48M4ADDR_MALLOC
#define N48M4ADDR_MALLOC malloc
#endif
#ifndef N48M4ADDR_FREE
#define N48M4ADDR_FREE free
#endif

#define N48M4ADDR_PAGE UINT64_C(4096)
enum n48m4addr_result {
    N48M4ADDR_OK = 0, N48M4ADDR_INVALID, N48M4ADDR_UNKNOWN,
    N48M4ADDR_NOMEM, N48M4ADDR_OVERFLOW
};
typedef struct { uint64_t identity, base, length; } n48m4addr_entry;
typedef struct {
    n48m4addr_entry *entries;
    size_t count, capacity;
    uint64_t next;
} n48m4addr;

/* Metal 51: one allocator must live for the process lifetime. Retiring a range
 * removes its mapping without ever rewinding next, including after all users die. */
static inline void n48m4addr_init(n48m4addr *s) {
    if (s) { memset(s, 0, sizeof(*s)); s->next = N48M4ADDR_PAGE; }
}
static inline void n48m4addr_destroy(n48m4addr *s) {
    if (s) { N48M4ADDR_FREE(s->entries); memset(s, 0, sizeof(*s)); }
}
static inline enum n48m4addr_result n48m4addr_reserve(n48m4addr *s, size_t capacity) {
    if (!s) return N48M4ADDR_INVALID;
    if (capacity <= s->capacity) return N48M4ADDR_OK;
    if (capacity > SIZE_MAX / sizeof(n48m4addr_entry)) return N48M4ADDR_OVERFLOW;
    n48m4addr_entry *p = (n48m4addr_entry *)N48M4ADDR_MALLOC(capacity * sizeof(*p));
    if (!p) return N48M4ADDR_NOMEM;
    if (s->count) memcpy(p, s->entries, s->count * sizeof(*p));
    N48M4ADDR_FREE(s->entries); s->entries = p; s->capacity = capacity;
    return N48M4ADDR_OK;
}
/* Metal 51: reserve page-rounded space plus a full unmapped guard page, while
 * only the exact requested length maps. Even a zero-span lookup must be inside it.
 * Re-registering a live identity returns its existing base only for the same length. */
static inline enum n48m4addr_result n48m4addr_add(n48m4addr *s, uint64_t identity,
                                                uint64_t length, uint64_t *base) {
    if (!s || !identity || !length || !base || !s->next || s->next % N48M4ADDR_PAGE)
        return N48M4ADDR_INVALID;
    for (size_t i = 0; i < s->count; i++) if (s->entries[i].identity == identity) {
        if (s->entries[i].length != length) return N48M4ADDR_INVALID;
        *base = s->entries[i].base; return N48M4ADDR_OK;
    }
    if (length > UINT64_MAX - (N48M4ADDR_PAGE - 1)) return N48M4ADDR_OVERFLOW;
    uint64_t rounded = (length + N48M4ADDR_PAGE - 1) & ~(N48M4ADDR_PAGE - 1);
    if (s->next > UINT64_MAX - N48M4ADDR_PAGE ||
        rounded > UINT64_MAX - N48M4ADDR_PAGE - s->next) return N48M4ADDR_OVERFLOW;
    uint64_t next = s->next + rounded + N48M4ADDR_PAGE;
    if (s->count == SIZE_MAX) return N48M4ADDR_OVERFLOW;
    if (s->count == s->capacity) {
        size_t capacity = s->capacity ? s->capacity : 8;
        if (capacity <= s->count)
            capacity = capacity > SIZE_MAX / 2 ? s->count + 1 : capacity * 2;
        enum n48m4addr_result r = n48m4addr_reserve(s, capacity);
        if (r != N48M4ADDR_OK) return r;
    }
    s->entries[s->count++] = (n48m4addr_entry){identity, s->next, length};
    *base = s->next; s->next = next;
    return N48M4ADDR_OK;
}
static inline enum n48m4addr_result n48m4addr_retire(n48m4addr *s, uint64_t base) {
    if (!s || !base) return N48M4ADDR_INVALID;
    for (size_t i = 0; i < s->count; i++) if (s->entries[i].base == base) {
        if (i + 1 < s->count)
            memmove(s->entries + i, s->entries + i + 1, (s->count - i - 1) * sizeof(*s->entries));
        s->count--; return N48M4ADDR_OK;
    }
    return N48M4ADDR_UNKNOWN;
}
/* Metal 51: subtraction checks reject out-of-range spans without overflow. The
 * shell must take a strong resource reference before releasing its registry lock. */
static inline enum n48m4addr_result n48m4addr_lookup(const n48m4addr *s, uint64_t address,
                                                   uint64_t span, uint64_t *identity, uint64_t *offset) {
    if (!s || !address || !identity || !offset) return N48M4ADDR_INVALID;
    for (size_t i = 0; i < s->count; i++) {
        const n48m4addr_entry *e = s->entries + i;
        if (address < e->base) continue;
        uint64_t off = address - e->base;
        if (off >= e->length || span > e->length - off) continue;
        *identity = e->identity; *offset = off; return N48M4ADDR_OK;
    }
    return N48M4ADDR_UNKNOWN;
}
#endif
