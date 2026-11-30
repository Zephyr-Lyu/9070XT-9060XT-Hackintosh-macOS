// n48_intfmt2.h (Metal 82, reviewer): the rest of Metal's ordinary integer colour formats. Until Metal 81 the table had ONE integer format
// (RG16Uint, bundle 19); R32Uint and the others returned nil ("pixel format 53 not supported": first seen by the Metal 4 feature probe).
// Pure C, host-tested by tests/test-m82.c. The unsigned rule is n48_intfmt.h's (measured on an Apple GPU); the SIGNED rule below is the
// same rule mirrored (truncate toward zero, saturate, NaN -> 0) and is NOT measured on Apple hardware.
#ifndef N48_INTFMT2_H
#define N48_INTFMT2_H
#include <stdint.h>
#include "n48_intfmt.h"
// N48Fmt.flags: bit 2 = unsigned integer (N48F_UINT, bundle 19), bit 4 = signed integer, bits 8..15 = bits per colour channel
// (0 = 16, the only width before Metal 82), bits 16..23 = bits of the alpha channel when it differs (RGB10A2Uint: 10 / 2).
#define N48IF2_SINT 16u
#define N48IF2_BITS(n) ((uint32_t)(n) << 8)
#define N48IF2_ABITS(n) ((uint32_t)(n) << 16)
static inline unsigned n48if2_bits(uint32_t flags) { const unsigned b = (flags >> 8) & 0xFFu; return b ? b : 16u; }
static inline unsigned n48if2_alpha_bits(uint32_t flags) { const unsigned a = (flags >> 16) & 0xFFu; return a ? a : n48if2_bits(flags); }
// One MTLClearColor channel for a signed-integer attachment of `bits` bits per channel (2..32).
static inline int32_t n48if_clear_s(double v, unsigned bits) {
    const int64_t mx = bits >= 32 ? 2147483647ll : (int64_t)((1ull << (bits - 1)) - 1ull), mn = -mx - 1;
    if (v != v) return 0;                       // NaN
    if (v >= (double)mx) return (int32_t)mx;
    if (v <= (double)mn) return (int32_t)mn;
    return (int32_t)v;                          // truncate toward zero
}
#endif
