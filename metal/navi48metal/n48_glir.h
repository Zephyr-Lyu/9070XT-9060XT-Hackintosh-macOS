// M84: pure GLIR type-3 framing checks. No loading, allocation, or graphics APIs.
#ifndef N48_GLIR_H
#define N48_GLIR_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#define N48GLIR_MAX_BYTES (4u * 1024u * 1024u)
#define N48GLIR_HEADER_BYTES 28u
static inline uint32_t n48glir_u32(const void *p) {
    const uint8_t *b = (const uint8_t *)p;
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}
// A single header comparison on the ordinary AIR path (raw or wrapped bitcode).
// Metal 90 (reviewer): kinds 1 and 2 are the fixed-function vertex / fragment STATE blobs of the same service (OBS's first pipeline,
// card: 01 00 00 00 ... vertex, 02 00 00 00 ... 76 bytes fragment); kind 3 is serialized GLSL IR. LLVM bitcode starts 'BC' 0xC0DE or
// the 0x0B17C0DE wrapper, so a little-endian first word of 1, 2 or 3 cannot be bitcode.
static inline int n48glir_is(const void *bytes, size_t n) {
    return bytes && n >= 4 && n48glir_u32(bytes) >= 1 && n48glir_u32(bytes) <= 3;
}
// Returns NULL for a supported header. Counts are NOT section offsets/lengths.
// This is a framing check, not a validator of Apple's private opcode language.
// Only framework-authored GLIR is supported; malformed payloads can abort in Apple code.
static inline const char *n48glir_validate(const void *bytes, size_t n) {
    if (!n48glir_is(bytes, n)) return "GLIR: expected type 1, 2 or 3";
    if (n48glir_u32(bytes) != 3) return (n < 8 || n > 65536u) ? "GLIR: fixed-function state size outside 8 bytes .. 64 KiB" : NULL;   // Metal 90: state blobs have no opcode header
    if (n <= N48GLIR_HEADER_BYTES || n > N48GLIR_MAX_BYTES) return "GLIR: size outside 29 bytes .. 4 MiB";
    const uint8_t *b = (const uint8_t *)bytes;
    size_t payload = n - N48GLIR_HEADER_BYTES;
    uint32_t operations = n48glir_u32(b + 4);
    if (!operations || operations > payload) return "GLIR: operation count exceeds payload";
    // Three pointer tables, each including the null sentinel at index zero.
    for (size_t off = 8; off <= 16; off += 4) {
        uint32_t count = n48glir_u32(b + off);
        if (!count || count > operations + 1) return "GLIR: invalid reference-table count";
    }
    if (n48glir_u32(b + 20) & ~3u) return "GLIR: unsupported flags";
    if (n48glir_u32(b + 24)) return "GLIR: unsupported reserved header word";
    return NULL;
}
#endif
