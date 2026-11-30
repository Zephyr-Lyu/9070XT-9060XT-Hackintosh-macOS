#ifndef N48_M4AS99_POLICY_H
#define N48_M4AS99_POLICY_H
#include "n48_rt.h"
/* Wire records have 12 matrix words, flags/mask/table/user, then a 64-bit ID.
 * SDK permits 4-byte record alignment, including a 4-byte-aligned resource ID. */
static inline int n48m99_instance_range(uint64_t offset,uint64_t length,uint64_t count,uint64_t stride) {
    return !(offset&3) && !(stride&3) && count<=N48RT_MAX_INSTANCES && n48rt_span(0,count,stride,72,length) && stride/4<=UINT32_MAX && (!count || count-1<=(UINT32_MAX-17)/(stride/4));
}
static inline int n48m99_index_range(uint64_t offset,uint64_t bound,uint64_t length,unsigned width) {
    return (width==2 || width==4) && offset<length && !(offset%width) && !(bound%width) && bound<=length-offset;
}
#endif
