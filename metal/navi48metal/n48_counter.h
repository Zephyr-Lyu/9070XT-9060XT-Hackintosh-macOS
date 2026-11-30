/* M77 timestamp policy. No Metal/Vulkan dependencies. Error is never a time. */
#ifndef N48_COUNTER_H
#define N48_COUNTER_H
#include <stdint.h>
#include <string.h>
#define N48CTR_MAX_SAMPLES 4096u
#define N48CTR_QUERY_COUNT 16384u
#define N48CTR_ERROR UINT64_MAX
#define N48CTR_RESOLVE_ALIGNMENT 256u /* bundle constant-buffer offset convention */
static inline int n48ctr_range(uint64_t count,uint64_t off,uint64_t len) { return off<=count && len<=count-off; }
static inline int n48ctr_count(uint64_t n) { return n && n<=N48CTR_MAX_SAMPLES; }
static inline int n48ctr_destination(uint64_t bytes,uint64_t off,uint64_t n) { return !(off&(N48CTR_RESOLVE_ALIGNMENT-1)) && off<=bytes && n<=(bytes-off)/8; }
static inline int n48ctr_index(uint64_t count,uint64_t i) { return i==UINT64_MAX ? 0 : i<count ? 1 : -1; }
static inline int n48ctr_query(uint32_t used,uint32_t *out) { if(used>=N48CTR_QUERY_COUNT || !out)return 0;*out=used;return 1; }
static inline int n48ctr_point(int ready,uint64_t p) { return ready && (p==0 || p==1 || p==2 || p==4); }
/* Positive binary32 period = mantissa * 2^shift, including subnormals. */
static inline int n48ctr_period(float period,uint32_t *mantissa,int *shift) {
    if(!mantissa || !shift)return 0;
    uint32_t b;memcpy(&b,&period,4);uint32_t e=(b>>23)&255,m=b&0x7fffff;
    if((b>>31)||e==255||(!e&&!m))return 0;
    *mantissa=e?m|0x800000:m;*shift=e?(int)e-150:-149;return 1;
}
static inline uint64_t n48ctr_scale(uint64_t raw,uint32_t bits,float period,int available) {
    uint32_t m;int s;
    if(!available || !bits || bits>64 || !n48ctr_period(period,&m,&s))return N48CTR_ERROR;
    if(bits<64)raw&=(UINT64_C(1)<<bits)-1;
    __uint128_t p=(__uint128_t)raw*m;
    if(s>=0) { if(s>=128)return p?N48CTR_ERROR:0; if(p>(((__uint128_t)UINT64_MAX-1)>>s))return N48CTR_ERROR;p<<=s; }
    else p=(-s>=128)?0:p>>(-s);
    return p>=UINT64_MAX?N48CTR_ERROR:(uint64_t)p;
}
/* Publish both clocks or neither; zero is the public unavailable sentinel. */
static inline int n48ctr_pair(uint64_t before,uint64_t after,uint64_t ns,uint64_t *cpu,uint64_t *gpu) {
    if(cpu)*cpu=0;if(gpu)*gpu=0;
    if(!before || after<before || !ns || ns==N48CTR_ERROR)return 0;
    uint64_t midpoint=before+(after-before)/2;
    if(cpu)*cpu=midpoint;if(gpu)*gpu=ns;return 1;
}
#endif
