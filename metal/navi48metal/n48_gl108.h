// M108: checked D32S8 buffer-copy planning. No framework or driver calls.
#ifndef N48_GL108_H
#define N48_GL108_H
#include <stdint.h>
#include <stddef.h>
typedef struct { uint64_t row, span; unsigned bytes, aspect, packed; } n48gl108_copy;
static inline int n48gl108_copy_plan(unsigned pf, unsigned option, uint64_t width,
    uint64_t height, uint64_t depth, uint64_t row, uint64_t image,
    uint64_t offset, uint64_t length, n48gl108_copy *out) {
    if (!out || (pf != 260 && pf != 261) || option > 2 ||
        (pf == 261 && option == 1) || !width || !height || depth != 1 ||
        width > INT32_MAX || height > INT32_MAX || offset % 4 || offset > length) return 0;
    unsigned bytes = option == 1 ? 4 : option == 2 || pf == 261 ? 1 : 8;
    if (width > UINT64_MAX / bytes || row < width * bytes || row % bytes || row % 4 ||
        (height-1 && row > (UINT64_MAX - width * bytes) / (height-1))) return 0;
    uint64_t span = (height-1) * row + width * bytes;
    if (span > length-offset || (image && (height > UINT64_MAX / row || image < row * height))) return 0;
    *out = (n48gl108_copy){row,span,bytes,bytes == 4 ? 2u : bytes == 1 ? 4u : 6u,bytes == 8};
    return 1;
}
// Only this compatible aspect view is added; the VkFormat remains D32_SFLOAT_S8_UINT.
static inline int n48gl108_stencil_view(int gl, unsigned root, unsigned view) {
    return gl && root == 260 && view == 261;
}
#endif
