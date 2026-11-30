/* M72: native Vulkan build policy and Metal -> Vulkan instance wire format.
 * No Metal/Vulkan dependencies; shared by the adapter and host tests. */
#ifndef N48_RT_H
#define N48_RT_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>
#define N48RT_MAX_PRIMITIVES 1048576u
#define N48RT_MAX_INSTANCES 65536u
#define N48RT_MAX_GEOMETRIES 256u
#define N48RT_MAX_TABLE 65536u
#define N48RT_MAX_BYTES (512ull*1024*1024)
#define N48RT_OPAQUE_ID UINT64_C(0x8000000000000001)
typedef struct { float matrix[12]; uint32_t custom_mask, offset_flags; uint64_t address; } n48rt_instance;
_Static_assert(sizeof(n48rt_instance)==64, "Vulkan instance ABI");
static inline int n48rt_range(uint64_t off,uint64_t size,uint64_t length) { return off<=length && size<=length-off; }
static inline int n48rt_span(uint64_t off,uint64_t count,uint64_t stride,uint64_t element,uint64_t length) {
    if(!element || stride<element || off>length)return 0;
    return !count || (element<=length-off && count-1<=(length-off-element)/stride);
}
static inline int n48rt_align(uint64_t n,uint64_t a,uint64_t *out) {
    if(!out || !a || (a&(a-1)) || n>UINT64_MAX-(a-1))return 0;
    *out=(n+a-1)&~(a-1);return 1;
}
static inline int n48rt_features(int gate,int as,int rq,int deferred,int bda,int as_feature,int rq_feature) {
    return gate && as && rq && deferred && bda && as_feature && rq_feature;
}
/* Accept row-major 3x4 or Metal's column-major packed 4x3. Reject singular or
 * nonfinite transforms before asking Vulkan to consume them. */
static inline int n48rt_matrix(float out[12],const void *bytes,unsigned row) {
    if(!out || !bytes)return 0;
    float m[12];memcpy(m,bytes,sizeof m);if(row>1)return 0;
    for(unsigned r=0;r<3;r++)for(unsigned c=0;c<4;c++) {
        float v=m[row?r*4+c:c*3+r];if(!isfinite(v))return 0;out[r*4+c]=v;
    }
    double d=(double)out[0]*(out[5]*(double)out[10]-out[6]*(double)out[9])
        -(double)out[1]*(out[4]*(double)out[10]-out[6]*(double)out[8])
        +(double)out[2]*(out[4]*(double)out[9]-out[5]*(double)out[8]);
    return isfinite(d) && d!=0;
}
static inline int n48rt_pack(n48rt_instance *out,const void *matrix,unsigned row,
                            uint32_t options,uint32_t mask,uint32_t table,uint32_t uid,uint64_t address) {
    if(!out || !matrix)return 0;
    n48rt_instance v={0};
    if(options&~15u || (options&12u)==12u || mask>255 || table>=N48RT_MAX_TABLE || !address || (address&7) || !n48rt_matrix(v.matrix,matrix,row))return 0;
    v.custom_mask=(uid&0xffffffu)|(mask<<24);
    /* Metal winding CW default agrees with Vulkan's default instance flag.
     * Geometry-ID addition is encoded in the high bit of the 24-bit SBT offset. */
    v.offset_flags=table|0x800000u|(options<<24);v.address=address;*out=v;return 1;
}
static inline uint64_t n48rt_vertex_count(uint64_t length,uint64_t off,uint64_t stride,uint64_t element) {
    if(!element || !stride || stride<element || !n48rt_range(off,element,length))return 0;
    return 1+(length-off-element)/stride;
}
/* M78: empty/opaque-only tables cannot dereference callback buffers. */
static inline int n48rt_table_calls(const uint64_t *ids,size_t count) {
    for(size_t i=0;i<count;i++)if(ids[i] && ids[i]!=N48RT_OPAQUE_ID)return 1;
    return 0;
}
#endif
