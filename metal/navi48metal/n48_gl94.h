// M94: GL-only texture view and texel-buffer decisions, no API headers.
#ifndef N48_GL94_H
#define N48_GL94_H
#include "n48_viewtype.h"
#include <stdint.h>
static inline unsigned n48gl94_slices(unsigned kind, unsigned layers) {
    return kind == N48TD_K_1DARRAY ? layers : n48vt_slices(kind, layers);
}
static inline int n48gl94_view(unsigned kind, unsigned long slices, unsigned long levels, int cube,
    unsigned long type, unsigned long l, unsigned long nl, unsigned long s, unsigned long ns, n48vt_t *o) {
    const int ms = kind == N48TD_K_2DMS || kind == N48TD_K_2DMSARRAY;
    if (kind != N48TD_K_3D && kind != N48TD_K_1D && kind != N48TD_K_1DARRAY && !ms)
        return n48vt_map(kind,slices,levels,cube,type,l,nl,s,ns,o);
    if (!nl || l >= levels || nl > levels-l) return N48VT_LEVELS;
    if (!ns || s >= slices || ns > slices-s) return N48VT_SLICES;
    unsigned want = kind == N48TD_K_3D ? N48TD_MTL_3D : kind == N48TD_K_1D ? N48TD_MTL_1D : kind == N48TD_K_1DARRAY ? N48TD_MTL_1DARRAY : N48TD_MTL_2DMS;
    // A multisample texture seen as an array of one (Shadow of the Tomb Raider: MTLTextureType2DMultisampleArray views of 2DMultisample textures)
    if (ms && (type == N48TD_MTL_2DMSARRAY || type == N48TD_MTL_2DMS)) kind = type == N48TD_MTL_2DMSARRAY ? N48TD_K_2DMSARRAY : N48TD_K_2DMS;
    else if (type != want) return N48VT_TYPE;
    if (ms && (l || nl != 1)) return N48VT_LEVELS;
    if (kind != N48TD_K_1DARRAY && (s || ns != 1)) return N48VT_SLICES;
    *o = (n48vt_t){kind, kind == N48TD_K_1DARRAY ? (unsigned)ns : 0,
        kind == N48TD_K_3D ? N48TD_VK_VIEW_3D : kind == N48TD_K_1D ? N48TD_VK_VIEW_1D : kind == N48TD_K_1DARRAY ? N48TD_VK_VIEW_1D_ARRAY : kind == N48TD_K_2DMSARRAY ? N48TD_VK_VIEW_2D_ARRAY : N48TD_VK_VIEW_2D, (unsigned)ns};
    return N48VT_OK;
}
// GL 4.1 texture-buffer formats represented by the bundle. No sRGB/depth/BC/packed formats.
static inline int n48gl94_buffer_format(unsigned pf) {
    switch(pf) {
    case 10: case 13: case 14: case 20: case 23: case 24: case 25:
    case 30: case 33: case 34: case 53: case 54: case 55:
    case 60: case 63: case 64: case 65: case 70: case 73: case 74:
    case 90: case 103: case 104: case 105: case 110: case 113: case 114: case 115:
    case 123: case 124: case 125: return 1;
    default: return 0;
    }
}
static inline int n48gl94_buffer_range(uint64_t count, uint64_t bpp, uint64_t off, uint64_t length, uint64_t alignment, uint64_t limit) {
    return count && bpp && count <= limit && off <= length && count <= (length-off)/bpp &&
        off % bpp == 0 && (!alignment || off % alignment == 0);
}
#endif
