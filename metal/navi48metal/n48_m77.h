#ifndef N48_M77_H
#define N48_M77_H
#include <stdint.h>
/* Replay supports real direct pipelines, including their host push constants. */
static inline int n48m77_icb_pipeline(int requested,int fallback) { return requested && !fallback; }
/* CPU snapshots cannot prove absence of writes after any earlier encoder or
 * dispatch. Conservative refusal also covers opaque argument-buffer stores. */
static inline int n48m77_cpu_indirect(uint64_t encoders,int dispatched,int external_write) { return encoders==1 && !dispatched && !external_write; }
#define N48M77_PATCH 4u
#define N48M77_INDEXED_PATCH 8u
#define N48M77_MESH_GROUPS 128u
#define N48M77_MESH_THREADS 256u
static inline uint64_t n48m77_icb_base_types(uint64_t t) {
    const uint64_t added=4|8|128|256;
    return (t&~added)|((t&added)?1:0);
}
/* Exact indirect record and whole-group grid arithmetic before legacy narrowing. */
static inline int n48m77_range_buffer(uint64_t length,uint64_t offset) { return !(offset&3) && offset<=length && length-offset>=8; }
static inline int n48m77_grid(const uint32_t groups[3],const uint64_t local[3],const uint32_t limit[3]) {
    if(!groups||!local||!limit)return 0;
    for(unsigned i=0;i<3;i++)if(!local[i] || local[i]>UINT32_MAX || groups[i]>limit[i] || groups[i]>(UINT32_MAX-local[i]+1)/local[i])return 0;
    return 1;
}
#endif
