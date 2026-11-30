#ifndef N48_M4TG104_H
#define N48_M4TG104_H
#include <stdint.h>
static inline int n48m104_threadgroup_set(uint64_t length,uint64_t index,uint64_t limit) {
    return index<31 && !(length&15) && length<=UINT32_MAX && length<=limit;
}
static inline int n48m104_threadgroup_total(const uint32_t lengths[31],uint64_t static_bytes,uint64_t limit) {
    if(!lengths || static_bytes>limit)return 0;
    uint64_t total=static_bytes;
    for(unsigned i=0;i<31;i++){if(lengths[i]&15 || lengths[i]>limit-total)return 0;total+=lengths[i];}
    return 1;
}
#endif
