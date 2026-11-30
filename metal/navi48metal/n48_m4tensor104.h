#ifndef N48_M4TENSOR104_H
#define N48_M4TENSOR104_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
typedef struct {uint32_t rank,bytes;uint64_t dimensions[16],strides[16],span,count;} n48m104_tensor_layout;
static inline int n48m104_tensor_layout_make(n48m104_tensor_layout *out,unsigned rank,unsigned bytes,const uint64_t *dimensions,const uint64_t *strides,int ml) {
    if(!out || rank>16 || (bytes!=1 && bytes!=2 && bytes!=4) || (rank&&!dimensions))return 0;
    n48m104_tensor_layout p={.rank=rank,.bytes=bytes,.span=bytes,.count=1};uint64_t last=0,packed=1;
    for(unsigned i=0;i<rank;i++) {
        uint64_t d=dimensions[i],s=strides?strides[i]:packed;
        if(!strides && (ml&1) && i==1){uint64_t a=64/bytes;if(s>UINT64_MAX-(a-1))return 0;s=(s+a-1)/a*a;}
        if(!d || !s || (!(ml&2)&&!i&&s!=1) || ((ml&1)&&i==1&&s%(64/bytes)) || ((ml&1)&&i>1&&s!=packed))return 0;
        if(d>UINT64_MAX/p.count || d>UINT64_MAX/s || (d-1)>(UINT64_MAX-last)/s)return 0;
        p.count*=d;last+=(d-1)*s;packed=d*s;p.dimensions[i]=d;p.strides[i]=s;
    }
    if(last>=UINT64_MAX/bytes)return 0;p.span=(last+1)*bytes;*out=p;return 1;
}
static inline int n48m104_tensor_slice(const n48m104_tensor_layout *p,const uint64_t *origin,const uint64_t *dimensions,uint64_t *start,uint64_t *count) {
    if(!p || !start || !count || (p->rank&&(!origin||!dimensions)))return 0;
    uint64_t at=0,n=1;
    for(unsigned i=0;i<p->rank;i++){
        if(origin[i]>p->dimensions[i] || dimensions[i]>p->dimensions[i]-origin[i] || (dimensions[i] && n>UINT64_MAX/dimensions[i]))return 0;
        n*=dimensions[i];
    }
    if(n)for(unsigned i=0;i<p->rank;i++)at+=origin[i]*p->strides[i];
    *start=at*p->bytes;*count=n;return 1;
}
static inline uint64_t n48m104_tensor_element(const n48m104_tensor_layout *p,const uint64_t dimensions[16],uint64_t index) {
    uint64_t offset=0;for(unsigned i=0;i<p->rank;i++){offset+=(index%dimensions[i])*p->strides[i];index/=dimensions[i];}return offset*p->bytes;
}
static inline int n48m104_tensor_copy_aligned(const n48m104_tensor_layout *p,const uint64_t dims[16],uint64_t start,uint64_t count) {
    if(!count)return 1;
    uint64_t width=p->rank?dims[0]:1;
    if(start%4 || (width*p->bytes)%4 || count/width>(1u<<20))return 0;
    for(unsigned i=1;i<p->rank;i++)if(dims[i]>1 && (p->strides[i]*p->bytes)%4)return 0;
    return 1;
}
#endif
