/* M106: identical reduction body in the GPU kernel and pure C oracle tests.
 * Each invocation owns one 64-bit slot. No shaderInt64 or atomics required.
 * raw contains 64-bit query result / availability pairs; owners maps each
 * query to a slot in this batch (UINT32_MAX means another batch). */
#ifndef N48_M4VISIBILITY106_H
#define N48_M4VISIBILITY106_H
#include <stdint.h>
#define N48M106_QUERY_CHUNK 256u
#define N48M106_REDUCE_BODY \
    if(tid<cfg[1]) { \
        uint32_t lo=0,hi=0,any=0; \
        for(uint32_t q=0;q<cfg[0];q++) if(owners[q]==tid) { \
            uint32_t available=raw[4*q+2]|raw[4*q+3]; \
            uint32_t v=available?raw[4*q]:1u; \
            any|=v|(available?raw[4*q+1]:0u); \
            uint32_t next=lo+v; \
            hi+=(available?raw[4*q+1]:0u)+(next<lo);lo=next; \
        } \
        if(modes[tid]) { \
            uint32_t old=out[2*tid],next=old+lo; \
            out[2*tid]=next;out[2*tid+1]+=hi+(next<old); \
        } else out[2*tid]|=any!=0; \
    }
#define N48M106_STRING_INNER(...) #__VA_ARGS__
#define N48M106_STRING(...) N48M106_STRING_INNER(__VA_ARGS__)
static inline void n48m106_reduce(const uint32_t *raw,const uint32_t *owners,
    uint32_t *out,const uint32_t *modes,const uint32_t *cfg,uint32_t tid) {
    N48M106_REDUCE_BODY
}
#endif
