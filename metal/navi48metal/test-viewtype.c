// Host test of n48_viewtype.h: which texture views exist, and that every caller asks the SAME question about the root image of a cube view.
//   cc -std=c11 -Wall -Wextra -Werror -O2 test-viewtype.c -o /tmp/test-viewtype && /tmp/test-viewtype [source-dir]
#include "n48_viewtype.h"
#include "n48_gl94.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int bad;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL %s (line %d)\n", m, __LINE__); bad++; } } while (0)
static char *slurp(const char *dir, const char *name) {
    char p[1024]; snprintf(p, sizeof p, "%s/%s", dir, name); FILE *f = fopen(p, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); const long n = ftell(f); rewind(f); char *b = malloc((size_t)n + 1); if (b) b[fread(b, 1, (size_t)n, f)] = 0; fclose(f); return b;
}
int main(int argc, char **argv) {
    n48td_t t; n48vt_t v, w;
    // Shadow of the Tomb Raider: a cube view of a square 2D array of six slices (here also of the second cube of twelve slices)
    for (unsigned long al = 6; al <= 12; al += 6) {
        CHECK(n48td_map(N48TD_MTL_2DARRAY, 128, 128, 1, al, 1, 8, 1, &t) && t.kind == N48TD_K_2DARRAY && (t.flags & N48TD_VK_CREATE_CUBE_COMPATIBLE), "a square array of 6n slices is made cube-compatible");
        const int cube = n48vt_cube_root(t.kind, (t.flags & N48TD_VK_CREATE_CUBE_COMPATIBLE) != 0);
        CHECK(cube, "its image can carry a cube view");
        for (unsigned long s = 0; s < al; s += 6) {
            CHECK(n48vt_map(t.kind, al, 8, cube, N48TD_MTL_CUBE, 0, 8, s, 6, &v) == N48VT_OK && v.kind == N48TD_K_CUBE && v.vkViewType == N48TD_VK_VIEW_CUBE && v.layerCount == 6 && v.layersIvar == 6, "cube view: the Metal path");
            CHECK(n48gl94_view(t.kind, al, 8, cube, N48TD_MTL_CUBE, 0, 8, s, 6, &w) == N48VT_OK && !memcmp(&v, &w, sizeof v), "cube view: the path of a process that also uses OpenGL answers the same");
        }
        CHECK(n48vt_map(t.kind, al, 8, cube, N48TD_MTL_CUBE, 0, 1, 1, 6, &v) == (al == 6 ? N48VT_SLICES : N48VT_OK), "the first slice of a cube view is free, its range is checked");
    }
    // Shadow of the Tomb Raider's light probes: 170 cubes with 7 levels and 341 cubes with one level, kept in 2D arrays and sampled as cube arrays
    static const struct { unsigned long size, slices, levels; } probe[] = { { 64, 1020, 7 }, { 8, 2046, 1 } };
    for (unsigned i = 0; i < 2; i++) {
        const unsigned long al = probe[i].slices, lv = probe[i].levels;
        CHECK(n48td_map(N48TD_MTL_2DARRAY, probe[i].size, probe[i].size, 1, al, 1, lv, 1, &t) && t.layers == al && t.kind == N48TD_K_2DARRAY, "the probe array is a 2D array");
        const int cube = n48vt_cube_root(t.kind, (t.flags & N48TD_VK_CREATE_CUBE_COMPATIBLE) != 0);
        CHECK(n48vt_map(t.kind, al, lv, cube, N48TD_MTL_CUBEARRAY, 0, lv, 0, al, &v) == N48VT_OK && v.kind == N48TD_K_CUBEARRAY && v.vkViewType == N48TD_VK_VIEW_CUBE_ARRAY && v.layerCount == al && v.layersIvar == al, "all its cubes as a cube array");
        CHECK(n48gl94_view(t.kind, al, lv, cube, N48TD_MTL_CUBEARRAY, 0, lv, 0, al, &w) == N48VT_OK && !memcmp(&v, &w, sizeof v), "the same answer in a process that also uses OpenGL");
        CHECK(n48td_mtl_type(v.kind) == N48TD_MTL_CUBEARRAY && n48td_array_length(v.kind, v.layersIvar) == al / 6, "it reports MTLTextureTypeCubeArray and the number of cubes");
        CHECK(n48vt_map(t.kind, al, lv, cube, N48TD_MTL_CUBEARRAY, 0, lv, 6, 12, &v) == N48VT_OK && v.layerCount == 12, "a part of it: two cubes");
        CHECK(n48vt_map(t.kind, al, lv, cube, N48TD_MTL_CUBEARRAY, 0, lv, 0, 7, &v) == N48VT_CUBE_SIX, "not whole cubes");
        CHECK(n48vt_map(t.kind, al, lv, 0, N48TD_MTL_CUBEARRAY, 0, lv, 0, al, &v) == N48VT_CUBE_IMAGE, "an image without the cube flag");
        CHECK(n48vt_map(t.kind, al, lv, cube, N48TD_MTL_CUBEARRAY, 0, lv, 6, al, &v) == N48VT_SLICES && n48vt_map(t.kind, al, lv, cube, N48TD_MTL_CUBEARRAY, 0, lv + 1, 0, al, &v) == N48VT_LEVELS, "ranges are checked first");
    }
    CHECK(n48vt_map(N48TD_K_CUBE, 6, 3, 1, N48TD_MTL_CUBEARRAY, 0, 3, 0, 6, &v) == N48VT_OK && v.kind == N48TD_K_CUBEARRAY && v.layerCount == 6, "a cube as a cube array of one");
    CHECK(n48vt_map(N48TD_K_CUBEARRAY, 24, 1, 1, N48TD_MTL_CUBEARRAY, 0, 1, 6, 12, &v) == N48VT_OK && n48vt_map(N48TD_K_CUBEARRAY, 24, 1, 1, N48TD_MTL_CUBEARRAY, 0, 1, 3, 12, &v) == N48VT_CUBE_SIX, "a cube-array parent: as before");
    CHECK(n48vt_map(N48TD_K_2D, 1, 1, 0, N48TD_MTL_CUBEARRAY, 0, 1, 0, 1, &v) == N48VT_CUBE_SIX, "a 2D texture has no cube-array view");
    // a multisample texture as an array of one, and back
    CHECK(n48gl94_view(N48TD_K_2DMS, 1, 1, 0, N48TD_MTL_2DMSARRAY, 0, 1, 0, 1, &v) == N48VT_OK && v.kind == N48TD_K_2DMSARRAY && v.vkViewType == N48TD_VK_VIEW_2D_ARRAY && v.layerCount == 1 && v.layersIvar == 0 && n48td_mtl_type(v.kind) == N48TD_MTL_2DMSARRAY, "2DMultisample -> 2DMultisampleArray");
    CHECK(n48gl94_view(N48TD_K_2DMSARRAY, 1, 1, 0, N48TD_MTL_2DMS, 0, 1, 0, 1, &v) == N48VT_OK && v.kind == N48TD_K_2DMS && v.vkViewType == N48TD_VK_VIEW_2D, "2DMultisampleArray -> 2DMultisample");
    CHECK(n48gl94_view(N48TD_K_2DMS, 1, 1, 0, N48TD_MTL_2DMS, 0, 1, 0, 1, &v) == N48VT_OK && v.kind == N48TD_K_2DMS && v.vkViewType == N48TD_VK_VIEW_2D && v.layerCount == 1, "2DMultisample -> 2DMultisample as before");
    CHECK(n48gl94_view(N48TD_K_2DMS, 1, 1, 0, N48TD_MTL_2DARRAY, 0, 1, 0, 1, &v) == N48VT_TYPE && n48gl94_view(N48TD_K_2DMS, 1, 1, 0, N48TD_MTL_2D, 0, 1, 0, 1, &v) == N48VT_TYPE && n48gl94_view(N48TD_K_2DMS, 1, 1, 0, N48TD_MTL_2DMSARRAY, 0, 1, 0, 2, &v) == N48VT_SLICES, "a multisample texture has no single-sample view and one slice");
    CHECK(n48gl94_view(N48TD_K_3D, 1, 1, 0, N48TD_MTL_2DMSARRAY, 0, 1, 0, 1, &v) == N48VT_TYPE && n48gl94_view(N48TD_K_3D, 1, 1, 0, N48TD_MTL_3D, 0, 1, 0, 1, &v) == N48VT_OK && v.vkViewType == N48TD_VK_VIEW_3D, "3D: as before");
    // what must stay refused
    CHECK(n48td_map(N48TD_MTL_2DARRAY, 128, 64, 1, 6, 1, 1, 1, &t) && !n48vt_cube_root(t.kind, (t.flags & N48TD_VK_CREATE_CUBE_COMPATIBLE) != 0), "not square: no cube view");
    CHECK(n48td_map(N48TD_MTL_2DARRAY, 64, 64, 1, 5, 1, 1, 1, &t) && !n48vt_cube_root(t.kind, (t.flags & N48TD_VK_CREATE_CUBE_COMPATIBLE) != 0), "five slices: no cube view");
    CHECK(n48vt_map(N48TD_K_2DARRAY, 6, 1, 0, N48TD_MTL_CUBE, 0, 1, 0, 6, &v) == N48VT_CUBE_IMAGE && n48gl94_view(N48TD_K_2DARRAY, 6, 1, 0, N48TD_MTL_CUBE, 0, 1, 0, 6, &v) == N48VT_CUBE_IMAGE, "an image that is not cube-compatible is refused on both paths");
    CHECK(n48vt_cube_root(N48TD_K_CUBE, 0) && n48vt_cube_root(N48TD_K_CUBEARRAY, 0), "cubes and cube arrays as before");
    CHECK(!n48vt_cube_root(N48TD_K_2D, 1) && !n48vt_cube_root(N48TD_K_3D, 1) && !n48vt_cube_root(N48TD_K_2DMS, 1), "no other kind, whatever the flag says");
    // the callers: both ask n48vt_cube_root, none spells the rule out again
    char *m = slurp(argc > 1 ? argv[1] : ".", "Navi48TextureClass.m");
    if (!m) { printf("FAIL cannot read Navi48TextureClass.m\n"); return 1; }
    int n = 0; for (const char *p = m; (p = strstr(p, "n48vt_cube_root(root->_tdk, root->_cubeOK)")) != NULL; p++) n++;
    CHECK(n == 3, "n48View and both paths of initViewOf use n48vt_cube_root");
    CHECK(!strstr(m, "root->_tdk == N48TD_K_CUBE || root->_tdk == N48TD_K_CUBEARRAY"), "the rule is not written out a second time");
    free(m);
    if (bad) { printf("%d FAILED\n", bad); return 1; }
    printf("test-viewtype: all passed\n"); return 0;
}
