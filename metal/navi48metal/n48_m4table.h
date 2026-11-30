/* Metal 51: pure fixed argument-table state. Tokens are registry values resolved
 * by the Objective-C shell, which retains the corresponding objects separately.
 * Counts are the installed MTL4ArgumentTableDescriptor limits, not Metal3 Tier 2.
 */
#ifndef N48_M4TABLE_H
#define N48_M4TABLE_H
#include <stdint.h>
#include <string.h>

#define N48M4TABLE_BUFFERS 31u
#define N48M4TABLE_TEXTURES 128u
#define N48M4TABLE_SAMPLERS 16u
enum n48m4table_kind {
    N48M4TABLE_BUFFER = 1, N48M4TABLE_TEXTURE, N48M4TABLE_SAMPLER
};
enum n48m4table_error {
    N48M4TABLE_OK = 0,
    N48M4TABLE_BAD_COUNTS,
    N48M4TABLE_BOUNDS,
    N48M4TABLE_UNKNOWN_ADDRESS,
    N48M4TABLE_STALE_ID,
    N48M4TABLE_WRONG_DEVICE,
    N48M4TABLE_ATTRIBUTE_STRIDES,
    N48M4TABLE_RESOURCE_BUFFER,
    N48M4TABLE_INVALID_VALUE
};
typedef struct {
    uint64_t token, offset;
    int initialized;
} n48m4table_slot;
typedef struct {
    uint32_t buffer_count, texture_count, sampler_count;
    n48m4table_slot buffers[N48M4TABLE_BUFFERS];
    n48m4table_slot textures[N48M4TABLE_TEXTURES];
    n48m4table_slot samplers[N48M4TABLE_SAMPLERS];
    enum n48m4table_error error;
} n48m4table;

/* Metal 51: preserve the first failure; a table cannot silently recover and later
 * submit partial bindings. Creating a new table is the recovery path. */
static inline enum n48m4table_error n48m4table_fail(n48m4table *s, enum n48m4table_error error) {
    if (!s) return N48M4TABLE_INVALID_VALUE;
    if (error < N48M4TABLE_OK || error > N48M4TABLE_INVALID_VALUE) error = N48M4TABLE_INVALID_VALUE;
    if (s->error == N48M4TABLE_OK && error != N48M4TABLE_OK) s->error = error;
    return s->error;
}
static inline const char *n48m4table_reason(enum n48m4table_error error) {
    switch (error) {
        case N48M4TABLE_OK: return "valid argument table";
        case N48M4TABLE_BAD_COUNTS: return "argument table binding counts exceed the SDK limits (31/128/16)";
        case N48M4TABLE_BOUNDS: return "argument table binding index is outside its descriptor range";
        case N48M4TABLE_UNKNOWN_ADDRESS: return "argument table buffer address is unknown, retired or out of range";
        case N48M4TABLE_STALE_ID: return "argument table resource ID is unknown, stale or the wrong resource kind";
        case N48M4TABLE_WRONG_DEVICE: return "argument table resource belongs to another device";
        case N48M4TABLE_ATTRIBUTE_STRIDES: return "argument table dynamic attribute strides have no legacy equivalent";
        case N48M4TABLE_RESOURCE_BUFFER: return "argument table resource IDs in buffer slots have no legacy equivalent";
        default: return "invalid argument table value";
    }
}
/* Metal 51: default uninitialized bindings remain distinguishable from explicit
 * nil bindings. Both store zero bits so adapters can deterministically clear unused
 * legacy slots. They do not poison readiness merely because a shader may not use them. */
static inline enum n48m4table_error n48m4table_init(n48m4table *s, uint64_t buffers,
                                                  uint64_t textures, uint64_t samplers,
                                                  int initialize_bindings, int support_attribute_strides) {
    if (!s) return N48M4TABLE_INVALID_VALUE;
    memset(s, 0, sizeof(*s));
    if (buffers > N48M4TABLE_BUFFERS || textures > N48M4TABLE_TEXTURES || samplers > N48M4TABLE_SAMPLERS)
        return n48m4table_fail(s, N48M4TABLE_BAD_COUNTS);
    if (support_attribute_strides) return n48m4table_fail(s, N48M4TABLE_ATTRIBUTE_STRIDES);
    s->buffer_count = (uint32_t)buffers;
    s->texture_count = (uint32_t)textures;
    s->sampler_count = (uint32_t)samplers;
    for (uint32_t i = 0; i < s->buffer_count; i++) s->buffers[i].initialized = !!initialize_bindings;
    for (uint32_t i = 0; i < s->texture_count; i++) s->textures[i].initialized = !!initialize_bindings;
    for (uint32_t i = 0; i < s->sampler_count; i++) s->samplers[i].initialized = !!initialize_bindings;
    return N48M4TABLE_OK;
}
/* Metal 51: all index validation precedes either a pure-slot or shell-array access. */
static inline enum n48m4table_error n48m4table_check(n48m4table *s, enum n48m4table_kind kind, uint64_t index) {
    if (!s) return N48M4TABLE_INVALID_VALUE;
    if (s->error != N48M4TABLE_OK) return s->error;
    uint32_t count;
    switch (kind) {
        case N48M4TABLE_BUFFER: count = s->buffer_count; break;
        case N48M4TABLE_TEXTURE: count = s->texture_count; break;
        case N48M4TABLE_SAMPLER: count = s->sampler_count; break;
        default: return n48m4table_fail(s, N48M4TABLE_INVALID_VALUE);
    }
    if (index >= count) return n48m4table_fail(s, N48M4TABLE_BOUNDS);
    return N48M4TABLE_OK;
}
static inline enum n48m4table_error n48m4table_set_buffer(n48m4table *s, uint64_t index,
                                                        uint64_t token, uint64_t offset) {
    enum n48m4table_error error = n48m4table_check(s, N48M4TABLE_BUFFER, index);
    if (error != N48M4TABLE_OK) return error;
    if (!token && offset) return n48m4table_fail(s, N48M4TABLE_INVALID_VALUE);
    s->buffers[index] = (n48m4table_slot){token, offset, 1};
    return N48M4TABLE_OK;
}
static inline enum n48m4table_error n48m4table_set_texture(n48m4table *s, uint64_t index, uint64_t token) {
    enum n48m4table_error error = n48m4table_check(s, N48M4TABLE_TEXTURE, index);
    if (error != N48M4TABLE_OK) return error;
    s->textures[index] = (n48m4table_slot){token, 0, 1};
    return N48M4TABLE_OK;
}
static inline enum n48m4table_error n48m4table_set_sampler(n48m4table *s, uint64_t index, uint64_t token) {
    enum n48m4table_error error = n48m4table_check(s, N48M4TABLE_SAMPLER, index);
    if (error != N48M4TABLE_OK) return error;
    s->samplers[index] = (n48m4table_slot){token, 0, 1};
    return N48M4TABLE_OK;
}
/* Metal 51: the containing struct is a value snapshot; no pointer aliases exist. */
static inline int n48m4table_ready(const n48m4table *s) { return s && s->error == N48M4TABLE_OK; }
#endif
