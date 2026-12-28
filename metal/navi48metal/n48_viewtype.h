// n48_viewtype.h (Metal 71, reviewer): which texture views exist, as a pure decision (no Metal / Vulkan headers; host-tested by tests/test-m71views.c).
// Metal's compatibility table for newTextureViewWithPixelFormat:textureType:levels:slices: is
//   2D <-> 2D, 2DArray;   2DArray / Cube <-> 2D, 2DArray, Cube, CubeArray;   1D, 3D, 2DMultisample only to themselves.
// What exists here: a parent that is a 2D, cube or 2D-array texture (or a view of one), and a view that is
//   2D       one slice, a level range
//   2DArray  a slice range, a level range
//   Cube     exactly six slices of a parent whose IMAGE is cube-compatible (a cube root: Vulkan needs VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT at creation)
//   CubeArray  a multiple of six slices of such a parent
// Refused: a cube / cube-array view of a 2D-array root that is not cube-compatible, 1D / 3D / multisample parents (n48_gl94.h has the rules for those).
#ifndef N48_VIEWTYPE_H
#define N48_VIEWTYPE_H
#include "n48_texdesc.h"

enum { N48VT_OK = 0, N48VT_PARENT = 1, N48VT_LEVELS = 2, N48VT_SLICES = 3, N48VT_TYPE = 4, N48VT_2D_ONE = 5, N48VT_CUBE_SIX = 6, N48VT_CUBE_IMAGE = 7 };
typedef struct { unsigned kind, layersIvar, vkViewType, layerCount; } n48vt_t;

// parentKind: N48TD_K_* of the object the view is made from; parentSlices / parentLevels: what is addressable THROUGH it (a view names a part of its root).
// rootCube: the root image was created cube-compatible.  Returns N48VT_OK and fills *o, else the reason.
static inline int n48vt_map(unsigned parentKind, unsigned long parentSlices, unsigned long parentLevels, int rootCube, unsigned long tt,
                            unsigned long lvLoc, unsigned long lvLen, unsigned long slLoc, unsigned long slLen, n48vt_t *o) {
    o->kind = N48TD_K_2D; o->layersIvar = 0; o->vkViewType = N48TD_VK_VIEW_2D; o->layerCount = 1;
    if (!(parentKind == N48TD_K_2D || parentKind == N48TD_K_CUBE || parentKind == N48TD_K_2DARRAY || parentKind == N48TD_K_CUBEARRAY)) return N48VT_PARENT;
    if (lvLen < 1 || lvLoc >= parentLevels || lvLen > parentLevels - lvLoc) return N48VT_LEVELS;
    if (slLen < 1 || slLoc >= parentSlices || slLen > parentSlices - slLoc) return N48VT_SLICES;
    if (tt == N48TD_MTL_2D) { if (slLen != 1) return N48VT_2D_ONE; return N48VT_OK; }
    if (tt == N48TD_MTL_2DARRAY) { o->kind = N48TD_K_2DARRAY; o->layersIvar = (unsigned)slLen; o->vkViewType = N48TD_VK_VIEW_2D_ARRAY; o->layerCount = (unsigned)slLen; return N48VT_OK; }
    // Shadow of the Tomb Raider makes two 2D arrays (170 cubes with 7 levels, 341 cubes with one level) and asks for cube-array views of them.
    // Until this rule only a cube-array PARENT had such views: the game got nil, and the shaders that read them an empty texture.
    if (tt == N48TD_MTL_CUBEARRAY) {
        if (slLen % N48TD_CUBE_FACES || (parentKind == N48TD_K_CUBEARRAY && slLoc % N48TD_CUBE_FACES)) return N48VT_CUBE_SIX;
        if (!rootCube) return N48VT_CUBE_IMAGE;
        o->kind=N48TD_K_CUBEARRAY; o->layersIvar=(unsigned)slLen; o->vkViewType=N48TD_VK_VIEW_CUBE_ARRAY; o->layerCount=(unsigned)slLen; return N48VT_OK;
    }
    if (tt == N48TD_MTL_CUBE) {
        if (slLen != N48TD_CUBE_FACES) return N48VT_CUBE_SIX;
        if (!rootCube) return N48VT_CUBE_IMAGE;
        o->kind = N48TD_K_CUBE; o->layersIvar = N48TD_CUBE_FACES; o->vkViewType = N48TD_VK_VIEW_CUBE; o->layerCount = N48TD_CUBE_FACES; return N48VT_OK;
    }
    return N48VT_TYPE;
}
// Can a cube view be made of this root image? A cube, a cube array, or a 2D array whose image was created cube-compatible (n48_texdesc.h: square,
// a multiple of six slices). ONE rule for every place that asks: -n48View: knew the third case and -initViewOf: (its path for a process that also
// uses OpenGL) did not, so Shadow of the Tomb Raider got nil for a cube view of an RGBA32Float array and its light shaders read an empty texture.
static inline int n48vt_cube_root(unsigned rootKind, int cubeCompatible) {
    return rootKind == N48TD_K_CUBE || rootKind == N48TD_K_CUBEARRAY || (rootKind == N48TD_K_2DARRAY && cubeCompatible);
}
static inline const char *n48vt_why(int r) {
    switch (r) {
    case N48VT_OK: return "ok";
    case N48VT_PARENT: return "views exist only of 2D, cube and 2D-array textures";
    case N48VT_LEVELS: return "the level range is outside the texture";
    case N48VT_SLICES: return "the slice range is outside the texture";
    case N48VT_2D_ONE: return "a 2D view names exactly one slice";
    case N48VT_CUBE_SIX: return "a cube view names exactly six slices, a cube-array view a multiple of six";
    case N48VT_CUBE_IMAGE: return "a cube view needs a cube root (the image of a 2D-array texture is not cube-compatible)";
    default: return "a texture of this type has no view of that type";
    }
}
// The slices addressable through a texture object: a view's own count, a root's layers when it is a cube / 2D array, else 1.
static inline unsigned n48vt_slices(unsigned kind, unsigned layersIvar) { return n48td_is_layered2d(kind) ? n48td_nlayers(layersIvar) : 1; }
// What a shader writes a cube, cube array or 2D array through: it picks the face / layer itself (texturecube.write(texel, xy, face)), and the
// card drops a write to a layer the view does not name. Returns the number of layers the view must name and its Vulkan type; 1 = the
// one-layer attachment view does (every other texture, and a layered one with a single layer).
static inline unsigned n48vt_storage(unsigned kind, unsigned layersIvar, unsigned samples, unsigned *vkViewType) {
    const unsigned n = samples > 1 ? 1 : n48vt_slices(kind, layersIvar);
    *vkViewType = n < 2 ? N48TD_VK_VIEW_2D : kind == N48TD_K_CUBE && n == N48TD_CUBE_FACES ? N48TD_VK_VIEW_CUBE
                : kind == N48TD_K_CUBEARRAY && n % N48TD_CUBE_FACES == 0 ? 6 /* CUBE_ARRAY */ : N48TD_VK_VIEW_2D_ARRAY;
    return n;
}
// A view of a view samples through both swizzles: channel c of the child reads the parent's channel p[c] (MTLTextureSwizzle: 0 Zero, 1 One, 2 R, 3 G, 4 B, 5 A).
static inline unsigned n48vt_swz1(unsigned pr, unsigned pg, unsigned pb, unsigned pa, unsigned c) { return c == 2 ? pr : c == 3 ? pg : c == 4 ? pb : c == 5 ? pa : c; }
#endif
