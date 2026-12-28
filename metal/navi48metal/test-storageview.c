// Host unit test of n48vt_storage (n48_viewtype.h): a shader writes every layer of a cube, cube array or 2D array.
//   cc -O1 -Wall -Wextra -Werror -o /tmp/test-storageview test-storageview.c && /tmp/test-storageview
#include "n48_viewtype.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "n48_test_source.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static int is(unsigned kind, unsigned layers, unsigned samples, unsigned wantLayers, unsigned wantType) {
    unsigned vt = 99; const unsigned n = n48vt_storage(kind, layers, samples, &vt); return n == wantLayers && vt == wantType;
}

int main(int argc, char **argv) {
    // layered textures: every layer, in the view type a shader of that texture type declares
    CHECK(is(N48TD_K_CUBE, 6, 1, 6, N48TD_VK_VIEW_CUBE));
    CHECK(is(N48TD_K_CUBEARRAY, 6, 1, 6, 6)); CHECK(is(N48TD_K_CUBEARRAY, 24, 1, 24, 6));
    CHECK(is(N48TD_K_2DARRAY, 2, 1, 2, N48TD_VK_VIEW_2D_ARRAY)); CHECK(is(N48TD_K_2DARRAY, 6, 1, 6, N48TD_VK_VIEW_2D_ARRAY)); CHECK(is(N48TD_K_2DARRAY, 2048, 1, 2048, N48TD_VK_VIEW_2D_ARRAY));
    // one layer: the attachment view, as before
    CHECK(is(N48TD_K_2DARRAY, 1, 1, 1, N48TD_VK_VIEW_2D)); CHECK(is(N48TD_K_2DARRAY, 0, 1, 1, N48TD_VK_VIEW_2D));
    // every other texture, whatever its layer count says, and a multisampled one
    const unsigned other[] = { N48TD_K_2D, N48TD_K_1D, N48TD_K_1DARRAY, N48TD_K_3D, N48TD_K_2DMS };
    for (unsigned i = 0; i < sizeof other / sizeof *other; i++) for (unsigned n = 0; n < 9; n++) CHECK(is(other[i], n, 1, 1, N48TD_VK_VIEW_2D));
    CHECK(is(N48TD_K_2DARRAY, 4, 4, 1, N48TD_VK_VIEW_2D));

    // how the bundle uses it: the descriptor and both cache signatures name the same view
    char *src = n48_bundle_source(argc > 1 ? argv[1] : "."); CHECK(src);
    if (src) {
        CHECK(strstr(src, "[t n48StorageView], VK_IMAGE_LAYOUT_GENERAL };   // storage images"));
        CHECK(strstr(src, "n48ch_sig(sc, t ? (uint64_t)(uintptr_t)[t n48StorageView] : 0); n48ch_sig(sc, (uint64_t)VK_IMAGE_LAYOUT_GENERAL);"));
        CHECK(strstr(src, "(inp ? [t n48AttViewLevel:0] : [t n48StorageView])"));
        CHECK(strstr(src, "if (n < 2 || !N48DO.layerWrite) return [self n48AttViewLevel:0];"));
    }
    free(src);
    printf("%s: %d checks, %d failed\n", fails ? "FAIL" : "ok", checks, fails);
    return fails != 0;
}
