/* M67: host-only tessellation policy and checked arithmetic. */
#ifndef N48_TESS_H
#define N48_TESS_H
#include <stdint.h>
#include <string.h>
#include <math.h>
#define N48T_ERROR 167
#define N48T_FACTOR 27u
#define N48T_PATCH 28u
#define N48T_INDEX 29u
#define N48T_PARAMS 30u
#define N48T_WORDS 43u
static inline int n48t_checked_add(uint64_t a,uint64_t b,uint64_t *r) { if(b>UINT64_MAX-a)return 0;*r=a+b;return 1; }
static inline int n48t_mul(uint64_t a,uint64_t b,uint64_t *r) { if(a && b>UINT64_MAX/a)return 0;*r=a*b;return 1; }
static inline int n48t_range(uint64_t o,uint64_t n,uint64_t len) { return o<=len && n<=len-o; }
/* Instance here is the draw-local ordinal; baseInstance is a shader/attribute ID. */
static inline int n48t_factor_offset(unsigned step,int quad,uint64_t offset,uint64_t stride,uint64_t patch,uint64_t instance,uint64_t length,uint64_t *out) {
    uint64_t p=0,i=0,n=quad?12:8;
    if(step>3 || offset%4 || stride%4)return 0;
    if((step&1) && !n48t_mul(patch,n,&p))return 0;
    if((step&2) && !n48t_mul(instance,stride,&i))return 0;
    return n48t_checked_add(offset,p,out) && n48t_checked_add(*out,i,out) && n48t_range(*out,n,length);
}
static inline float n48t_half(uint16_t h) {
    uint32_t s=(uint32_t)(h&0x8000)<<16,e=(h>>10)&31,m=h&1023,b;
    if(!e) { if(!m)b=s;else { int exp=-14;while(!(m&1024)){m<<=1;exp--;}b=s|((uint32_t)(exp+127)<<23)|((m&1023)<<13); } }
    else b=s|((e==31?255:e+112)<<23)|(m<<13);
    float f;memcpy(&f,&b,4);return f;
}
static inline float n48t_level(uint16_t half,float scale,float maximum,unsigned partition) {
    float x=n48t_half(half)*scale;if(!(x>0))return 0;if(x>maximum)x=maximum;
    if(partition==0) {float y=1;while(y<x && y<64)y*=2;x=y;}return x;
}
static inline int n48t_descriptor(uint64_t cp,uint64_t max,unsigned format,unsigned index,unsigned step,unsigned partition,unsigned winding,uint64_t deviceMax,uint64_t deviceCP) {
    if(cp>32 || (cp?cp:1)>deviceCP || !max || max>64 || max>deviceMax || format!=0 || index>2 || step>3 || partition>3 || winding>1)return 0;
    /* Metal's pow2 maximum must itself be representable by this partition. */
    return partition!=0 || !(max&(max-1));
}
static inline int n48t_draw(uint64_t cp,uint64_t start,uint64_t count,uint64_t instances,uint64_t base,uint32_t *vertices) {
    uint64_t end,n;
    if(cp>32 || !n48t_checked_add(start,count,&end) || end>UINT32_MAX || !n48t_checked_add(base,instances,&end) || end>UINT32_MAX || !n48t_mul(cp?cp:1,count,&n) || n>UINT32_MAX)return 0;
    *vertices=(uint32_t)n;return 1;
}
static inline int n48t_index_range(uint64_t offset,uint64_t start,uint64_t count,unsigned width,uint64_t length) {
    uint64_t o,n;if((width!=2 && width!=4)||offset%width || !n48t_mul(start,width,&o)||!n48t_checked_add(offset,o,&o)||!n48t_mul(count,width,&n))return 0;
    return n48t_range(o,n,length);
}
static inline int n48t_buffer(uint64_t length,uint64_t offset,uint64_t alignment,uint64_t maximum) {return alignment && offset<=length && offset<=UINT32_MAX-2047 && !(offset%alignment) && length>=4 && !(length%4) && length<=maximum;}
static inline int n48t_scale_valid(float scale) {return isfinite(scale) && scale>=0;}
static inline int n48t_draw_kind(int patchPipeline,int patchDraw) {return !!patchPipeline==!!patchDraw;}
static inline int n48t_index_kind(unsigned type,int indexed,uint64_t cp) {return type<=2 && (indexed?(type!=0 && cp!=0):type==0);}
/* Metal patch indirect has patchCount/instanceCount/patchStart/baseInstance.
 * Vulkan needs vertexCount=patchCount*max(cp,1) plus GPU draw parameters. */
static inline int n48t_indirect_supported(void) {return 0;}
#endif
