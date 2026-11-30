#ifndef N48_PARALLEL_H
#define N48_PARALLEL_H
#include <stdint.h>
#include <stddef.h>
/* Creation index is the replay index, never completion order. Caller locks. */
typedef struct { size_t created, ended; int closed, failed; } n48pr_order;
static inline int n48pr_create(n48pr_order *s, size_t *index) {
    if (s->closed || s->created == SIZE_MAX) { s->failed=1; return 0; }
    *index=s->created++; return 1;
}
static inline int n48pr_end_child(n48pr_order *s, int *ended) {
    if (s->closed || *ended) { s->failed=1; return 0; }
    *ended=1; ++s->ended; return 1;
}
static inline int n48pr_close(n48pr_order *s) {
    if (s->closed || s->created!=s->ended) s->failed=1;
    s->closed=1; return !s->failed;
}
static inline int n48pr_bytes(size_t count,size_t stride,size_t *bytes) {
    if (stride && count>SIZE_MAX/stride) return 0;
    *bytes=count*stride; return *bytes<=64u*1024u*1024u;
}
#endif
