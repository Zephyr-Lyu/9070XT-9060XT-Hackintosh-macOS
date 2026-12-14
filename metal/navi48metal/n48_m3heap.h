/* roadmap-4k160 Metal 53 (Metal 3 groundwork, step E, second design): the resource heap the SHIPPED translator reads.
 *
 * The translator in the bundle (work/m2v-nmcore, reflection version 56) does not give a texture or sampler that an application stored
 * in an argument buffer a binding of its own. It reads the 64-bit handle from buffer memory, keeps the low word, masks it and indexes one
 * device-wide array with it:
 *     textures : descriptor set 2, binding 0, a runtime array of sampled images, slot = low word & (131072 - 1)
 *     samplers : descriptor set 2, binding 1, a runtime array of samplers,        slot = low word & (2048 - 1)
 *     (binding 2 storage images and, Metal 295, binding 3 uniform texel buffers share the texture slots; 4 storage texel buffers remain refused)
 * and it reads device addresses of the directly bound buffers from a table it declares itself in the stage's own set:
 *     binding 640..671 ("synthetic"), a runtime array of 64-bit words: [i] and [32 + i] = address of the buffer bound at index i
 *     (0 = none), [64 + n] = resource ID of the texture bound at index n (only with the translator's "bindless all", which is off).
 * This header is the arithmetic of that contract (pure: no Objective-C, no Vulkan; host test tests/test-m53heap.c).
 */
#ifndef N48_M3HEAP_H
#define N48_M3HEAP_H
#include <stdint.h>
#include <string.h>

#define N48M3H_SET 2u
#define N48M3H_BIND_TEX 0u
#define N48M3H_BIND_SMP 1u
#define N48M3H_BIND_STORAGE 2u
#define N48M3H_BINDINGS 5u               /* 0 .. 4 are the heap's bindings; anything else in set 2 is not the heap */
#define N48M3H_TEX_SLOTS 131072u
#define N48M3H_SMP_SLOTS 2048u
#define N48M3H_TABLE_FIRST 640u
#define N48M3H_TABLE_LAST 672u           /* exclusive */
#define N48M3H_TABLE_SELF 32u
#define N48M3H_TABLE_TEX 64u
#define N48M3H_TABLE_WORDS 192u          /* 64 buffer words + 128 texture words */
#define N48M3H_BUFFERS 31u               /* [[buffer(0..30)]] */

/* VkDescriptorType values, as integers */
#define N48M3H_VK_SAMPLER 0u
#define N48M3H_VK_SAMPLED_IMAGE 2u
#define N48M3H_VK_STORAGE_IMAGE 3u
#define N48M3H_VK_UNIFORM_TEXEL_BUFFER 4u
#define N48M3H_BIND_UTEXEL 3u
#define N48M3H_ERROR 158

/* Formatless partial writes may read preserved lanes: require BOTH directions.
 * Inputs are actual enabled features and queried limits, never advertised Metal usage alone. */
static inline const char *n48m3h_storage_reason(int nonuniform, int update, int read, int write,
                                              int vertex, int fragment, int format_query,
                                              uint32_t per_stage, uint32_t per_set, uint32_t resources, uint32_t pool) {
    if (!nonuniform) return "heap binding 2 needs storage-image non-uniform indexing";
    if (!update) return "heap binding 2 needs storage-image update-after-bind";
    if (!read || !write) return "heap binding 2 needs formatless storage-image read and write";
    if (!vertex || !fragment) return "heap binding 2 needs vertex and fragment stores";
    if (!format_query) return "heap binding 2 needs format-feature-flags2 queries";
    if (per_stage < N48M3H_TEX_SLOTS || per_set < N48M3H_TEX_SLOTS ||
        resources < 2u * N48M3H_TEX_SLOTS + N48M3H_SMP_SLOTS ||
        pool < 2u * N48M3H_TEX_SLOTS + N48M3H_SMP_SLOTS)
        return "heap binding 2 exceeds update-after-bind descriptor limits";
    return NULL;
}
static inline int n48m3h_storage_texture(int shader_write, int image_storage, int format_storage,
                                       int read_without_format, int write_without_format, int single_sample, int color) {
    return shader_write && image_storage && format_storage && read_without_format && write_without_format && single_sample && color;
}
/* Vulkan GENERAL = 1, SHADER_READ_ONLY_OPTIMAL = 5. A view follows its ROOT's usage. */
static inline uint32_t n48m3h_sample_layout(int enabled, int root_shader_write) {
    return enabled && root_shader_write ? 1u : 5u;
}
/* Use 64-bit sums: reflected descriptor counts are untrusted 32-bit values. */
static inline int n48m3h_limit(uint32_t limit, uint64_t heap, uint64_t stage) {
    return heap <= limit && stage <= (uint64_t)limit - heap;
}
static inline int n48m3h_hard_error(int enabled, int code) { return enabled && code == N48M3H_ERROR; }


/* The slot the shader computes from a handle. */
static inline uint32_t n48m3h_slot(uint64_t handle, int sampler) {
    return (uint32_t)handle & ((sampler ? N48M3H_SMP_SLOTS : N48M3H_TEX_SLOTS) - 1u);
}
/* A handle may be handed to an application only when the shader's slot is the handle's own low word (no two live handles share a slot),
 * the slot is not 0 (0 is "no resource" and holds the dummy) and it carries a generation. */
static inline int n48m3h_handle_ok(uint64_t handle, int sampler) {
    const uint32_t low = (uint32_t)handle;
    return low != 0 && low < (sampler ? N48M3H_SMP_SLOTS : N48M3H_TEX_SLOTS) && (uint32_t)(handle >> 32) != 0;
}

/* What a stage's SPIR-V does with descriptor sets above its own. */
enum n48m3h_use { N48M3H_REFUSED = -1, N48M3H_NONE = 0, N48M3H_OK = 1 };
/* maxset: the highest set the stage uses; ownset: the stage's own set (0 vertex / kernel, 1 fragment);
 * between: a binding is used in a set strictly between ownset and the heap set; stray: set 2 uses a binding >= N48M3H_BINDINGS;
 * used / type: the five heap bindings (type = VkDescriptorType). */
static inline enum n48m3h_use n48m3h_stage(int maxset, int ownset, int between, int stray, const int *used, const uint32_t *type, int storage, int texel, const char **why) {
    const char *w = NULL;
    if (maxset <= ownset) { if (why) *why = NULL; return N48M3H_NONE; }
    if (maxset != (int)N48M3H_SET || ownset >= (int)N48M3H_SET) w = "a descriptor set that is neither the stage's own nor the resource heap";
    else if (between) w = "a descriptor set between the stage's own and the resource heap";
    else if (stray) w = "a binding of set 2 that is not part of the resource heap";
    else if (used[0] && type[0] != N48M3H_VK_SAMPLED_IMAGE) w = "heap binding 0 is not a sampled image array";
    else if (used[1] && type[1] != N48M3H_VK_SAMPLER) w = "heap binding 1 is not a sampler array";
    else if (used[2] && type[2] != N48M3H_VK_STORAGE_IMAGE) w = "heap binding 2 is not a storage image array";
    else if (used[2] && !storage) w = "heap binding 2 is unavailable on this device";
    else if (used[3] && type[3] != N48M3H_VK_UNIFORM_TEXEL_BUFFER) w = "heap binding 3 is not a uniform texel buffer array";
    else if (used[3] && !texel) w = "texture buffers in argument buffers (heap binding 3) are unavailable on this device";
    else if (used[4]) w = "writable texture buffers in argument buffers (heap binding 4) are not served yet";
    else if (!used[0] && !used[1] && !used[2] && !used[3]) w = "set 2 is declared without a heap binding";
    if (why) *why = w;
    return w ? N48M3H_REFUSED : N48M3H_OK;
}

/* The address table of one stage. addr[i] = device address of what the shader sees at [[buffer(i)]] (the buffer's address plus the
 * bound offset), 0 when nothing with an address is bound there. */
static inline void n48m3h_table_fill(uint64_t *w, const uint64_t *addr) {
    memset(w, 0, N48M3H_TABLE_WORDS * sizeof *w);
    for (uint32_t i = 0; i < N48M3H_BUFFERS; i++) { w[i] = addr[i]; w[N48M3H_TABLE_SELF + i] = addr[i]; }
}
static inline uint64_t n48m3h_bound_address(uint64_t base, uint64_t offset) {
    if (!base || offset > UINT64_MAX - base) return 0;
    return base + offset;
}

/* Which generation each slot's descriptor was last written for (0 = the dummy). The caller serializes access. */
typedef struct { uint32_t *gen; uint32_t slots; int sampler; } n48m3h_pub;
/* 1 = the slot must be written for this handle, 0 = it already holds it, -1 = the handle cannot live in the heap. */
static inline int n48m3h_pub_need(const n48m3h_pub *p, uint64_t handle) {
    if (!p || !p->gen || !n48m3h_handle_ok(handle, p->sampler) || n48m3h_slot(handle, p->sampler) >= p->slots) return -1;
    return p->gen[n48m3h_slot(handle, p->sampler)] == (uint32_t)(handle >> 32) ? 0 : 1;
}
static inline void n48m3h_pub_set(n48m3h_pub *p, uint64_t handle) {
    if (n48m3h_pub_need(p, handle) >= 0) p->gen[n48m3h_slot(handle, p->sampler)] = (uint32_t)(handle >> 32);
}
/* 1 = the slot held exactly this handle and is now marked as the dummy (the caller rewrites the descriptor), 0 = nothing to do. */
static inline int n48m3h_pub_clear(n48m3h_pub *p, uint64_t handle) {
    if (n48m3h_pub_need(p, handle) != 0) return 0;
    p->gen[n48m3h_slot(handle, p->sampler)] = 0;
    return 1;
}
#endif
