/* M59: BC block arithmetic and GPU-indirect policy. No Metal/Vulkan dependency. */
#ifndef N48_M59_H
#define N48_M59_H
#include <stdint.h>
#include <stddef.h>
static inline unsigned n48bc_bytes(uint64_t f) {
    switch (f) {
    case 130: case 131: case 140: case 141: return 8;
    case 132: case 133: case 134: case 135: case 142: case 143:
    case 150: case 151: case 152: case 153: return 16;
    default: return 0;
    }
}
static inline int n48bc_mul(uint64_t a, uint64_t b, uint64_t *out) {
    if (b && a > UINT64_MAX / b) return 0;
    *out = a * b; return 1;
}
static inline int n48bc_add(uint64_t a, uint64_t b, uint64_t *out) {
    if (a > UINT64_MAX - b) return 0;
    *out = a + b; return 1;
}
static inline uint64_t n48bc_level(uint64_t n, uint64_t level) {
    return level >= 64 || !(n >> level) ? 1 : n >> level;
}
/* Only the bundle's 2D, 2D-array, cube and 3D types; read/view usage only.
 * IOSurface/buffer aliases, storage, attachments, MSAA and memoryless are refused. */
static inline int n48bc_desc(uint64_t type, uint64_t usage, uint64_t samples, uint64_t storage, int external) {
    return !external && (type == 2 || type == 3 || type == 5 || type == 7) &&
        !(usage & ~UINT64_C(17)) && samples == 1 && storage <= 2;
}
static inline int n48bc_axis(uint64_t limit, uint64_t origin, uint64_t size, int block) {
    return size && origin <= limit && size <= limit-origin &&
        (!block || (!(origin % 4) && (!(size % 4) || size == limit-origin)));
}
static inline int n48bc_region(const uint64_t level[3], const uint64_t origin[3], const uint64_t size[3]) {
    for (unsigned i=0; i<3; i++) if (!n48bc_axis(level[i],origin[i],size[i],i<2)) return 0;
    return 1;
}
typedef struct { uint64_t tight_row, rows, row, image, span, tight_size; uint32_t vk_row, vk_height; } n48bc_pitch;
/* zero pitches mean tight block rows/images. GPU image pitch must be expressible
 * as an integral number of block rows. span excludes trailing row/image padding. */
static inline int n48bc_pitches(unsigned bytes, uint64_t w, uint64_t h, uint64_t d,
                               uint64_t row, uint64_t image, int gpu, n48bc_pitch *p) {
    if ((bytes != 8 && bytes != 16) || !w || !h || !d || w>UINT32_MAX || h>UINT32_MAX || d>UINT32_MAX) return 0;
    p->tight_row = ((w+3)/4)*bytes; p->rows = (h+3)/4;
    p->row = row ? row : p->tight_row;
    uint64_t minimum, tail, slices;
    if (p->row < p->tight_row || p->row % bytes || !n48bc_mul(p->row,p->rows,&minimum)) return 0;
    p->image = image ? image : minimum;
    if (d>1 && p->image<minimum) return 0;
    if (!n48bc_mul(p->rows-1,p->row,&tail) || !n48bc_add(tail,p->tight_row,&tail) ||
        !n48bc_mul(d-1,p->image,&slices) || !n48bc_add(slices,tail,&p->span) ||
        !n48bc_mul(p->tight_row,p->rows,&tail) || !n48bc_mul(tail,d,&p->tight_size)) return 0;
    p->vk_row = 0; p->vk_height = 0;
    if (gpu) {
        if (p->row/bytes > UINT32_MAX/4 || (d>1 && (p->image%p->row || p->image/p->row>UINT32_MAX/4))) return 0;
        p->vk_row = (uint32_t)(p->row/bytes*4);
        p->vk_height = d>1 ? (uint32_t)(p->image/p->row*4) : 0;
    }
    return 1;
}
static inline int n48bc_range(uint64_t length, uint64_t offset, uint64_t span, unsigned align) {
    return align && !(offset%align) && offset<=length && span<=length-offset;
}
static inline int n48bc_heap(unsigned bytes, uint64_t w, uint64_t h, uint64_t d, uint64_t levels, uint64_t layers, uint64_t *total) {
    if (!w || !h || !d || !levels || levels>32 || !layers || layers>UINT32_MAX) return 0;
    uint64_t max=w>h?w:h; if (d>max) max=d;
    if (levels>1 && n48bc_level(max,levels-2)==1) return 0;
    *total=0;
    for (uint64_t i=0; i<levels; i++) {
        n48bc_pitch p; uint64_t size;
        if (!n48bc_pitches(bytes,n48bc_level(w,i),n48bc_level(h,i),n48bc_level(d,i),0,0,0,&p) ||
            !n48bc_mul(p.tight_size,layers,&size) || !n48bc_add(*total,size,total)) return 0;
    }
    return n48bc_add(*total,255,total) && ((*total &= ~UINT64_C(255)),1);
}
enum { N48I_REFUSE=0, N48I_GPU=1, N48I_CPU=2 }; /* CPU is deliberately never selected. */
static inline int n48i_render_contract(unsigned push_size, int placeholder) {
    return !push_size && !placeholder;
}
static inline int n48i_draw(unsigned primitive, int first_instance, int entry, int buffer_usage) {
    return primitive<=4 && first_instance && entry && buffer_usage ? N48I_GPU : N48I_REFUSE;
}
// Full threadgroups, zero base. The shader derives the grid from NumWorkgroups.
static inline void n48i_grid_words(uint32_t words[12], const uint32_t local[3]) {
    for (unsigned i=0;i<3;i++) {
        words[i]=0x80000000u | local[i];
        words[i+3]=words[i+6]=0;
        words[i+9]=0x80000000u;
    }
}
static inline int n48i_dispatch(int mode, unsigned push_size, int placeholder, int entry, int buffer_usage) {
    return mode==0 && !push_size && !placeholder && entry && buffer_usage ? N48I_GPU : N48I_REFUSE;
}
static inline int n48i_bounds(uint64_t length, uint64_t offset, unsigned kind) {
    static const unsigned sizes[]={16,20,12};
    return kind<3 && n48bc_range(length,offset,sizes[kind],4);
}
static inline int n48i_index(uint64_t length, uint64_t offset, unsigned type) {
    return type<=1 && offset<length && !(offset%(type?4:2)) && length-offset>=(type?4u:2u);
}
#endif
