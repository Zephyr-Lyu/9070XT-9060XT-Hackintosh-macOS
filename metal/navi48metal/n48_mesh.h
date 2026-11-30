/* Metal 60: bounded compute-backed mesh arithmetic; no platform dependencies. */
#ifndef N48_MESH_H
#define N48_MESH_H
#include <stdint.h>
#include <stddef.h>
#define N48MESH_ERROR 160
#define N48MESH_MAX_GROUPS 1024u
#define N48MESH_MAX_THREADS 1024u
#define N48MESH_MAX_BYTES (128u * 1024u * 1024u)
typedef struct { uint32_t nv,np,k,vs,ps,idx_off,block,record_stride,cap; int linked; } n48mesh_layout;
typedef struct { uint32_t groups[3], count, vertices, instances; uint64_t bytes; } n48mesh_plan;
static inline int n48mesh_range(uint64_t start,uint64_t count,uint64_t limit) { return start<=limit && count<=limit-start; }
static inline int n48mesh_product(const uint64_t v[3],uint64_t limit,uint64_t *out) {
    if (!v[0] || !v[1] || !v[2]) { *out=0; return 1; }
    uint64_t n=1;
    for (int i=0;i<3;i++) { if(v[i]>limit/n) return 0; n*=v[i]; }
    *out=n; return 1;
}
static inline int n48mesh_local(const uint64_t t[3],const uint32_t axes[3],uint32_t max,uint32_t promised) {
    uint64_t n;
    for(int i=0;i<3;i++) if(!t[i] || t[i]>axes[i]) return 0;
    return n48mesh_product(t,max,&n) && n<=promised;
}
static inline int n48mesh_layout_ok(const n48mesh_layout *l) {
    if (!l->nv || l->nv>256 || !l->np || l->np>256 || l->k!=3 || l->vs<16 || l->vs>512 || l->ps>512 || (l->vs|l->ps)&15) return 0;
    uint64_t idx=16+(uint64_t)l->nv*l->vs+(uint64_t)l->np*l->ps;
    uint64_t block=(idx+(uint64_t)l->np*12+15)&~UINT64_C(15);
    return l->idx_off==idx && l->block==block && (!l->linked || (l->record_stride>=16 && l->record_stride<=16400 && !(l->record_stride&15) && l->cap && l->cap<=N48MESH_MAX_GROUPS));
}
/* exact mesh-only grids round DOWN per MTLRenderCommandEncoder.h. Object grids
 * round up, with boundary local sizes handled by the existing region dispatcher. */
static inline int n48mesh_plan_draw(const n48mesh_layout *l,const uint64_t grid[3],const uint64_t local[3],int exact,const uint32_t axes[3],uint64_t maxbytes,n48mesh_plan *p) {
    if(!n48mesh_layout_ok(l)) return 0;
    uint64_t g[3],n;
    for(int i=0;i<3;i++) {
        if(!local[i] || local[i]>UINT32_MAX || grid[i]>UINT32_MAX) return 0;
        g[i]=exact ? grid[i]/local[i]+(l->linked && grid[i]%local[i]!=0) : grid[i];
        if(g[i]>axes[i] || g[i]>UINT32_MAX/local[i]) return 0;
        p->groups[i]=(uint32_t)g[i];
    }
    if(!n48mesh_product(g,UINT32_MAX,&n)) return 0;
    p->count=(uint32_t)n; p->instances=l->linked?(uint32_t)n:1;
    uint64_t slots=l->linked?l->cap:n;
    uint64_t vc=slots*l->np*l->k;
    uint64_t bytes=l->linked ? 64+l->block+n*l->record_stride+n*l->cap*l->block : n*l->block;
    if(vc>UINT32_MAX || bytes>maxbytes || bytes>N48MESH_MAX_BYTES || bytes>INT32_MAX || (l->linked && (n>axes[1] || l->cap>axes[0]))) return 0;
    p->vertices=(uint32_t)vc; p->bytes=bytes; return 1;
}
#endif
