#ifndef N48_GL108_VK_H
#define N48_GL108_VK_H
#include "n48_gl108.h"
#include <vulkan/vulkan.h>
static inline VkBufferImageCopy n48gl108_region(const n48gl108_copy *p, uint64_t off,
    uint32_t x, uint32_t y, uint32_t aspect, uint32_t width, uint32_t ox, uint32_t oy,
    uint32_t level, uint32_t slice) {
    return (VkBufferImageCopy){ .bufferOffset=off+y*p->row+(p->packed?(uint64_t)x*8+(aspect==4?4:0):0),
        .imageSubresource={aspect,level,slice,1},.imageOffset={(int32_t)(ox+x),(int32_t)(oy+y),0},
        .imageExtent={p->packed?1:width,1,1} };
}
#endif
