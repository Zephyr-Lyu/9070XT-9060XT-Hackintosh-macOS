/* n48_icb.h — roadmap-4k160 "Metal 61": indirect command buffers (MTLIndirectCommandBuffer), pure policy and arithmetic.
 *
 * An indirect command buffer here is a CPU-side array of recorded commands. The application encodes them through
 * MTLIndirectRenderCommand / MTLIndirectComputeCommand; `executeCommandsInBuffer:` REPLAYS a range of them at encode time through the
 * encoder's own direct draw / dispatch methods. Consequences, by design:
 *   - what the application encoded on the CPU before calling executeCommandsInBuffer is what runs (Metal's normal use);
 *   - commands that a SHADER writes into the buffer (command_buffer in an argument buffer) are never seen: such a buffer has no
 *     resource ID here (gpuResourceID answers 0) and cannot be placed in an argument buffer;
 *   - the execution range read from a GPU buffer (executeCommandsInBuffer:indirectBuffer:indirectBufferOffset:) is the buffer's CPU
 *     contents at encode time.
 * Everything in this file is plain C so that it can be tested on the host (tests/test-m61icb.c).
 */
#ifndef N48_ICB_H
#define N48_ICB_H
#include <stdint.h>
#include <string.h>

#define N48ICB_MAX_COMMANDS 16384u       /* Metal's own limit for maxCommandCount */
#define N48ICB_MAX_BUFFERS 31u           /* buffer slots per stage of this bundle */

/* MTLIndirectCommandType bits */
#define N48ICB_T_DRAW 1u
#define N48ICB_T_DRAW_INDEXED 2u
#define N48ICB_T_DRAW_PATCHES 4u
#define N48ICB_T_DRAW_INDEXED_PATCHES 8u
#define N48ICB_T_DISPATCH 32u
#define N48ICB_T_DISPATCH_THREADS 64u
#define N48ICB_T_MESH_GROUPS 128u
#define N48ICB_T_MESH_THREADS 256u
#define N48ICB_T_RENDER (N48ICB_T_DRAW | N48ICB_T_DRAW_INDEXED)
#define N48ICB_T_COMPUTE (N48ICB_T_DISPATCH | N48ICB_T_DISPATCH_THREADS)

enum n48icb_kind { N48ICB_EMPTY = 0, N48ICB_DRAW, N48ICB_DRAW_INDEXED, N48ICB_DISPATCH_GROUPS, N48ICB_DISPATCH_THREADS };
enum n48icb_class { N48ICB_NONE = 0, N48ICB_RENDER = 1, N48ICB_COMPUTE = 2 };

/* Which kind of buffer the descriptor's command types make: render, compute, or refused (why says it). */
static inline enum n48icb_class n48icb_classify(uint64_t types, const char **why) {
    const char *w = NULL; enum n48icb_class c = N48ICB_NONE;
    if (!types) w = "the descriptor names no command type";
    else if (types & (N48ICB_T_DRAW_PATCHES | N48ICB_T_DRAW_INDEXED_PATCHES)) w = "patch draws (tessellation) are not implemented";
    else if (types & (N48ICB_T_MESH_GROUPS | N48ICB_T_MESH_THREADS)) w = "mesh draws in indirect command buffers are not implemented";
    else if (types & ~(uint64_t)(N48ICB_T_RENDER | N48ICB_T_COMPUTE)) w = "an unknown command type";
    else if ((types & N48ICB_T_RENDER) && (types & N48ICB_T_COMPUTE)) w = "render and compute command types cannot be mixed";
    else c = (types & N48ICB_T_RENDER) ? N48ICB_RENDER : N48ICB_COMPUTE;
    if (why) *why = w;
    return c;
}
static inline uint64_t n48icb_kind_bit(enum n48icb_kind k) {
    switch (k) {
    case N48ICB_DRAW: return N48ICB_T_DRAW;
    case N48ICB_DRAW_INDEXED: return N48ICB_T_DRAW_INDEXED;
    case N48ICB_DISPATCH_GROUPS: return N48ICB_T_DISPATCH;
    case N48ICB_DISPATCH_THREADS: return N48ICB_T_DISPATCH_THREADS;
    default: return 0;
    }
}
/* A command of kind k may be encoded into a buffer created for `types`. */
static inline int n48icb_kind_allowed(uint64_t types, enum n48icb_kind k) { const uint64_t b = n48icb_kind_bit(k); return b && (types & b) != 0; }
static inline int n48icb_count_ok(uint64_t n) { return n >= 1 && n <= N48ICB_MAX_COMMANDS; }
/* [loc, loc + len) lies inside a buffer of `count` commands (an empty range is fine). */
static inline int n48icb_range_ok(uint64_t count, uint64_t loc, uint64_t len) { return loc <= count && len <= count - loc; }
static inline int n48icb_index_ok(uint64_t count, uint64_t i) { return i < count; }
/* A buffer bind of a command: inside the descriptor's bind count and inside the bundle's slots. */
static inline int n48icb_bind_ok(uint64_t index, uint64_t maxBind) { return index < maxBind && index < N48ICB_MAX_BUFFERS; }
/* The descriptor's bind count as used here (clamped to the bundle's slots). */
static inline uint32_t n48icb_bind_count(uint64_t maxBind) { return maxBind > N48ICB_MAX_BUFFERS ? N48ICB_MAX_BUFFERS : (uint32_t)maxBind; }
static inline int n48icb_copy_ok(uint64_t srcCount, uint64_t srcLoc, uint64_t len, uint64_t dstCount, uint64_t dstIndex) {
    return n48icb_range_ok(srcCount, srcLoc, len) && n48icb_range_ok(dstCount, dstIndex, len);
}
/* MTLIndirectCommandBufferExecutionRange { uint32 location; uint32 length; } read from a buffer's CPU contents. 1 = read. */
static inline int n48icb_exec_range(const void *contents, uint64_t bufLen, uint64_t off, uint32_t *loc, uint32_t *len) {
    uint32_t v[2];
    if (!contents || off > bufLen || bufLen - off < sizeof v) return 0;
    memcpy(v, (const char *)contents + off, sizeof v);
    if (loc) *loc = v[0];
    if (len) *len = v[1];
    return 1;
}
/* Index type size and the offset rule of the direct indexed draw. */
static inline int n48icb_index_offset_ok(uint64_t off, int uint32Indices) { return off % (uint32Indices ? 4u : 2u) == 0; }
#endif
