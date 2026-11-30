/* M105: logical attachment validation; callable without Metal or Vulkan. */
#ifndef N48_M4MAP105_H
#define N48_M4MAP105_H
#include <stdint.h>
#include <stddef.h>
static inline int n48m105_map_valid(const uint32_t map[8]) {
    if(!map)return 0;
    for(unsigned i=0;i<8;i++)if(map[i]>=8)return 0;
    return 1;
}
static inline int n48m105_map_identity(const uint32_t map[8]) {
    for(unsigned i=0;i<8;i++)if(map[i]!=i)return 0;
    return 1;
}
static inline int n48m105_map_formats(const uint64_t logical[8],const uint64_t physical[8],const uint32_t map[8]) {
    if(!logical || !physical || !n48m105_map_valid(map))return 0;
    unsigned used=0;
    for(unsigned i=0;i<8;i++)if(logical[i]) {
        unsigned p=map[i];
        if(logical[i]!=physical[p] || (used&(1u<<p)))return 0;
        used|=1u<<p;
    }
    return used!=0;
}
#endif
