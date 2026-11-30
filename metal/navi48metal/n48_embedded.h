#ifndef N48_EMBEDDED_H
#define N48_EMBEDDED_H
/* M57: fixed descriptor arrays contain consecutive 8-byte resource IDs.
 * No pointers from the argument buffer are dereferenced here. */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
enum { N48EB_TEXTURE = 1, N48EB_SAMPLER = 2, N48EB_STORAGE = 3 };
typedef struct { uint64_t buffer_index, field_offset; uint32_t count, kind; } n48eb_source;
static inline int n48eb_metadata(n48eb_source *out, uint64_t kind, uint64_t set,
    uint64_t binding, uint64_t count, uint64_t buffer_index, uint64_t field_offset) {
    uint64_t first = kind == N48EB_TEXTURE ? 32 : kind == N48EB_SAMPLER ? 160 : 480;
    uint64_t limit = kind == N48EB_SAMPLER ? 32 : 128;
    if (!out || kind < N48EB_TEXTURE || kind > N48EB_STORAGE || set != 0 || buffer_index >= 31 ||
        !count || count > limit || binding < first || binding >= first + limit ||
        field_offset > UINT64_MAX - 8 * count) return 0;
    /* count is VkDescriptorSetLayoutBinding.descriptorCount, NOT a span of bindings. */
    *out = (n48eb_source){buffer_index, field_offset, (uint32_t)count, (uint32_t)kind};
    return 1;
}
static inline int n48eb_read(const n48eb_source *s, const void *bytes, size_t length,
    size_t bound_offset, uint32_t element, uint64_t *handle) {
    if (handle) *handle = 0;
    if (!s || !handle || !bytes || s->buffer_index >= 31 || !s->count ||
        s->count > (s->kind == N48EB_SAMPLER ? 32u : 128u) ||
        s->kind < N48EB_TEXTURE || s->kind > N48EB_STORAGE || element >= s->count ||
        bound_offset > length || s->field_offset > length - bound_offset) return 0;
    size_t at = bound_offset + (size_t)s->field_offset;
    size_t delta = (size_t)element * 8;
    if (delta > length - at) return 0;
    at += delta;
    if (8 > length - at) return 0;
    memcpy(handle, (const unsigned char *)bytes + at, 8); /* unaligned bytes are legal */
    return 1;
}
#endif
