/* M108: reserve contiguous texture IDs in the existing generation registry.
 * Only pool creation calls this; ordinary resource registration is unchanged.
 * The caller holds the registry lock and owns the identity storage until retire.
 */
#ifndef N48_M4VIEW108_H
#define N48_M4VIEW108_H
#include "n48_m4id.h"

static inline int n48m108_view_range(uint64_t capacity,uint64_t first,uint64_t count) {
    return first<=capacity && count<=capacity-first;
}
static inline enum n48m4id_result n48m108_view_reserve(n48m4id *s,size_t count,size_t limit,
                                                     uint64_t identity,size_t stride,uint64_t *base) {
    if(!s || !base || !identity || !stride || !count || count>limit || limit>=UINT32_MAX ||
       count-1>(UINT64_MAX-identity)/stride)return N48M4ID_INVALID;
    size_t first=0,run=0;uint32_t generation=1;
    for(size_t i=0;i<limit;i++) {
        const n48m4id_entry *e=i<s->count?s->entries+i:NULL;
        if(e && (e->live || e->quarantined)){first=i+1;run=0;generation=1;continue;}
        if(e && e->generation>generation)generation=e->generation;
        if(++run==count)break;
    }
    if(run<count)return N48M4ID_OVERFLOW;
    size_t end=first+count;
    enum n48m4id_result r=n48m4id_reserve(s,end>s->capacity?end:s->capacity);
    if(r!=N48M4ID_OK)return r;
    /* All slots use the maximum generation in this free run. Lower generations
     * cannot alias old handles when a differently shaped pool reuses the run. */
    for(size_t i=0;i<count;i++)s->entries[first+i]=(n48m4id_entry){
        .identity=identity+i*stride,.generation=generation,.kind=N48M4ID_TEXTURE,.live=1};
    if(end>s->count)s->count=end;
    *base=n48m4id_value(first,generation);return N48M4ID_OK;
}
#endif
