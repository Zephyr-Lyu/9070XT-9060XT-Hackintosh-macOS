/* M109: a linear image may alias a buffer only when Vulkan's actual byte
 * layout matches the requested layout. No rounding or staging fallback. */
#ifndef N48_M4ALIAS109_H
#define N48_M4ALIAS109_H
#include <stdint.h>
typedef struct {
    uint64_t length,offset,width,height,row,allocation,base;
    uint64_t imageSize,alignment,layoutOffset,layoutSize,rowPitch;
    uint32_t memoryType,memoryBits;
    int dedicated;
} n48m109_alias;
static inline int n48m109_alias_plan(n48m109_alias p,uint64_t *binding) {
    if(!binding || !p.width || !p.height || p.width>UINT32_MAX || p.height>UINT32_MAX ||
       !p.alignment || p.memoryType>=32 || !(p.memoryBits&(UINT32_C(1)<<p.memoryType)) || p.dedicated ||
       p.width>UINT64_MAX/4 || p.row<p.width*4 || (p.row&3) || p.row!=p.rowPitch || p.layoutOffset ||
       p.offset>p.length || p.imageSize>p.length-p.offset || !p.imageSize ||
       p.offset>p.allocation || p.imageSize>p.allocation-p.offset || p.layoutSize>p.imageSize ||
       p.height-1>UINT64_MAX/p.row || (p.height-1)*p.row>UINT64_MAX-p.width*4 ||
       (p.height-1)*p.row+p.width*4>p.layoutSize || p.offset>UINT64_MAX-p.base ||
       (p.base+p.offset)%p.alignment) return 0;
    *binding=p.base+p.offset;return 1;
}
#endif
