/* M77: tiny integer-only Vulkan compute resolver. Generated at pipeline creation
 * for the reported period/bits; no shader compiler or translator ABI change.
 * Two storage buffers: (timestamp,availability) pairs and uint64 results.
 * LocalSize=1. Push word is output base in uint64 elements. */
#ifndef N48_COUNTER_SPV_H
#define N48_COUNTER_SPV_H
#include "n48_counter.h"
#include <stdarg.h>
typedef struct { uint32_t w[1024],n,id; } n48ctr_spv;
static inline void n48ctr_op(n48ctr_spv *b,uint32_t op,unsigned n,...) {
    b->w[b->n++]=((n+1)<<16)|op;va_list ap;va_start(ap,n);for(unsigned i=0;i<n;i++)b->w[b->n++]=va_arg(ap,uint32_t);va_end(ap);
}
static inline uint32_t n48ctr_const(n48ctr_spv *b,uint32_t type,uint64_t v,int wide) {
    uint32_t id=++b->id;if(wide)n48ctr_op(b,43,4,type,id,(uint32_t)v,(uint32_t)(v>>32));else n48ctr_op(b,43,3,type,id,(uint32_t)v);return id;
}
static inline uint32_t n48ctr_binary(n48ctr_spv *b,uint32_t op,uint32_t type,uint32_t a,uint32_t c) {
    uint32_t id=++b->id;n48ctr_op(b,op,4,type,id,a,c);return id;
}
static inline uint32_t n48ctr_select(n48ctr_spv *b,uint32_t type,uint32_t cond,uint32_t a,uint32_t c) {
    uint32_t id=++b->id;n48ctr_op(b,169,5,type,id,cond,a,c);return id;
}
static inline int n48ctr_shader(n48ctr_spv *b,float period,uint32_t bits) {
    uint32_t m;int shift;if(!b || !bits || bits>64 || !n48ctr_period(period,&m,&shift))return 0;
    memset(b,0,sizeof *b);b->n=5;b->id=30;b->w[0]=0x07230203;b->w[1]=0x00010300;
    /* IDs 1 void,2 function,3 u32,4 u64,5 bool,6 v3u32,7 input ptr,
     * 8 gid,9 runtime array,10 buffer struct,11 buffer ptr,12 raw,13 dst,
     * 14 u64 ptr,15 push struct,16 push ptr,17 push,18 push-u32 ptr,19 main. */
    n48ctr_op(b,17,1,1u);n48ctr_op(b,17,1,11u); // Shader, Int64
    n48ctr_op(b,14,2,0u,1u);
    n48ctr_op(b,15,5,5u,19u,0x6e69616du,0u,8u);
    n48ctr_op(b,16,5,19u,17u,1u,1u,1u);
    n48ctr_op(b,71,3,8u,11u,28u); // GlobalInvocationId
    n48ctr_op(b,71,3,9u,6u,8u);
    n48ctr_op(b,71,2,10u,2u);n48ctr_op(b,72,4,10u,0u,35u,0u);
    n48ctr_op(b,71,3,12u,34u,0u);n48ctr_op(b,71,3,12u,33u,0u);
    n48ctr_op(b,71,3,13u,34u,0u);n48ctr_op(b,71,3,13u,33u,1u);
    n48ctr_op(b,71,2,15u,2u);n48ctr_op(b,72,4,15u,0u,35u,0u);
    n48ctr_op(b,19,1,1u);n48ctr_op(b,33,2,2u,1u);
    n48ctr_op(b,21,3,3u,32u,0u);n48ctr_op(b,21,3,4u,64u,0u);n48ctr_op(b,20,1,5u);
    n48ctr_op(b,23,3,6u,3u,3u);n48ctr_op(b,32,3,7u,1u,6u);n48ctr_op(b,59,3,7u,8u,1u);
    n48ctr_op(b,29,2,9u,4u);n48ctr_op(b,30,2,10u,9u);n48ctr_op(b,32,3,11u,12u,10u);
    n48ctr_op(b,59,3,11u,12u,12u);n48ctr_op(b,59,3,11u,13u,12u);n48ctr_op(b,32,3,14u,12u,4u);
    n48ctr_op(b,30,2,15u,3u);n48ctr_op(b,32,3,16u,9u,15u);n48ctr_op(b,59,3,16u,17u,9u);n48ctr_op(b,32,3,18u,9u,3u);
    uint32_t z=n48ctr_const(b,3,0,0),one=n48ctr_const(b,3,1,0),two=n48ctr_const(b,3,2,0);
    uint32_t z64=n48ctr_const(b,4,0,1),o64=n48ctr_const(b,4,1,1),err=n48ctr_const(b,4,UINT64_MAX,1);
    uint32_t mask=n48ctr_const(b,4,bits==64?UINT64_MAX:(UINT64_C(1)<<bits)-1,1),mul=n48ctr_const(b,4,m,1);
    uint32_t lowmask=n48ctr_const(b,4,UINT32_MAX,1),s32=n48ctr_const(b,3,32,0);
    unsigned s=shift<0?(unsigned)-shift:(unsigned)shift;
    uint32_t sh=n48ctr_const(b,3,s%64,0),inv=n48ctr_const(b,3,(64-s%64)%64,0);
    n48ctr_op(b,54,4,1u,19u,0u,2u);n48ctr_op(b,248,1,++b->id);
    uint32_t v=++b->id;n48ctr_op(b,61,3,6u,v,8u);uint32_t ix=++b->id;n48ctr_op(b,81,4,3u,ix,v,0u);
    uint32_t i2=n48ctr_binary(b,132,3,ix,two),ia=n48ctr_binary(b,128,3,i2,one);
    uint32_t ptr=++b->id;n48ctr_op(b,65,5,14u,ptr,12u,z,i2);uint32_t raw=++b->id;n48ctr_op(b,61,3,4u,raw,ptr);
    ptr=++b->id;n48ctr_op(b,65,5,14u,ptr,12u,z,ia);uint32_t avail=++b->id;n48ctr_op(b,61,3,4u,avail,ptr);
    raw=n48ctr_binary(b,199,4,raw,mask);
    uint32_t a=n48ctr_binary(b,199,4,raw,lowmask),c=n48ctr_binary(b,194,4,raw,s32);
    uint32_t x=n48ctr_binary(b,132,4,a,mul),y=n48ctr_binary(b,132,4,c,mul);
    uint32_t lo=n48ctr_binary(b,128,4,x,n48ctr_binary(b,196,4,y,s32));
    uint32_t carry=n48ctr_select(b,4,n48ctr_binary(b,176,5,lo,x),o64,z64);
    uint32_t hi=n48ctr_binary(b,128,4,n48ctr_binary(b,194,4,y,s32),carry),result=lo,overflow=hi;
    if(shift<0) {
        if(s>=128){result=z64;overflow=z64;}
        else if(s>=64){result=s==64?hi:n48ctr_binary(b,194,4,hi,sh);overflow=z64;}
        else {result=n48ctr_binary(b,197,4,n48ctr_binary(b,194,4,lo,sh),n48ctr_binary(b,196,4,hi,inv));overflow=n48ctr_binary(b,194,4,hi,sh);}
    } else if(s) {
        if(s>=64){result=z64;overflow=n48ctr_binary(b,197,4,lo,hi);}
        else {result=n48ctr_binary(b,196,4,lo,sh);overflow=n48ctr_binary(b,197,4,hi,n48ctr_binary(b,194,4,lo,inv));}
    }
    uint32_t bad=n48ctr_binary(b,171,5,overflow,z64),missing=n48ctr_binary(b,170,5,avail,z64);
    bad=n48ctr_binary(b,166,5,bad,missing);result=n48ctr_select(b,4,bad,err,result);
    ptr=++b->id;n48ctr_op(b,65,4,18u,ptr,17u,z);uint32_t base=++b->id;n48ctr_op(b,61,3,3u,base,ptr);
    uint32_t oi=n48ctr_binary(b,128,3,ix,base);ptr=++b->id;n48ctr_op(b,65,5,14u,ptr,13u,z,oi);n48ctr_op(b,62,2,ptr,result);
    n48ctr_op(b,253,0);n48ctr_op(b,56,0);b->w[3]=b->id+1;return 1;
}
#endif
