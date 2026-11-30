// M92: pure GL raster variant encoding; bits 0..1 remain VkCullModeFlags.
#ifndef N48_GL92_H
#define N48_GL92_H
#include <stdint.h>
#include <math.h>
enum { N48GL_LAST=4, N48GL_LINE=8, N48GL_POINT=16, N48GL_CLAMP=32, N48GL_NORESTART=64 };
// Inverse of glr's _glLogicOpTable at 0x62e40; private Metal values are NOT Vulkan values.
static inline unsigned n48gl92_logic(unsigned metal) {
    static const unsigned vk[16] = {0,15,3,12,5,10,1,14,7,8,6,9,2,4,11,13};
    return vk[metal & 15];
}
static inline unsigned n48gl92_polygon(unsigned key) { return key & N48GL_POINT ? 2 : key & N48GL_LINE ? 1 : 0; }
static inline unsigned n48gl92_restart(unsigned key, unsigned strip) { return strip && !(key & N48GL_NORESTART); }
static inline float n48gl92_width(float w, float lo, float hi, int wide) {
    if (!isfinite(w) || w <= 0 || !wide) return 1;
    return w < lo ? lo : w > hi ? hi : w;
}
static inline uint32_t n48gl92_sample_mask(unsigned samples, float coverage, int invert, uint32_t mask) {
    if (!samples || samples > 32) return 0;
    if (!(coverage >= 0)) coverage = 0;
    if (coverage > 1) coverage = 1;
    unsigned count = (unsigned)(coverage * samples + .5f);
    uint32_t active = samples == 32 ? UINT32_MAX : (1u << samples) - 1;
    uint32_t covered = count == 32 ? UINT32_MAX : (1u << count) - 1;
    return (invert ? ~covered : covered) & active & mask;
}
#include "n48_texdesc.h"
// Only called for a GL cube-array descriptor. All existing descriptors use n48td_map unchanged.
static inline int n48gl92_cube(unsigned long w, unsigned long h, unsigned long depth, unsigned long cubes,
    unsigned long samples, unsigned long levels, unsigned long usage, n48td_t *o) {
    if (w != h || !w || !cubes || cubes > UINT32_MAX / 6) { o->why = "invalid cube-array dimensions/layers"; return 0; }
    if (!n48td_map(N48TD_MTL_2DARRAY,w,h,depth,cubes*6,samples,levels,usage,o)) return 0;
    o->kind = N48TD_K_CUBEARRAY; o->flags = N48TD_VK_CREATE_CUBE_COMPATIBLE; o->viewType = 6;
    return 1;
}
// Shared renderer usage 0x17 includes capabilities it never uses for these sampled images.
static inline unsigned long n48gl92_usage(unsigned long usage, unsigned long type, int bc, unsigned long format) {
    if (bc) return usage & ~6ul;
    if (type == N48TD_MTL_3D || format == 93) return usage & ~4ul;
    return usage;
}
#endif
