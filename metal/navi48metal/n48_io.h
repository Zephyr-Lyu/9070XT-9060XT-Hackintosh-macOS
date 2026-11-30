#ifndef N48_IO_H
#define N48_IO_H
#include <stdint.h>
#include <stddef.h>
#include <limits.h>
static inline int n48io_range(uint64_t total,uint64_t offset,uint64_t size) { return offset<=total && size<=total-offset; }
static inline int n48io_file_range(uint64_t total,uint64_t offset,uint64_t size) { return n48io_range(total,offset,size) && offset<=INT64_MAX && size<=(uint64_t)INT64_MAX-offset; }
static inline int n48io_mul(uint64_t a,uint64_t b,uint64_t *r) { if(b && a>UINT64_MAX/b)return 0; *r=a*b; return 1; }
static inline int n48io_add(uint64_t a,uint64_t b,uint64_t *r) { if(a>UINT64_MAX-b)return 0; *r=a+b; return 1; }
/* Minimal source span (no trailing padding required). Pitches must also be
   representable by Vulkan bufferRowLength/bufferImageHeight. */
static inline int n48io_pitch(uint64_t w,uint64_t h,uint64_t d,uint64_t bpp,uint64_t row,uint64_t image,uint64_t *span) {
    uint64_t tight,plane,a,b;
    if(!w || !h || !d || !bpp || !n48io_mul(w,bpp,&tight) || row<tight || row%bpp || row/bpp>UINT32_MAX || !n48io_mul(row,h,&plane))return 0;
    if(d>1 && (image<plane || image%row || image/row>UINT32_MAX))return 0;
    return n48io_mul(d-1,image,&a) && n48io_mul(h-1,row,&b) && n48io_add(a,b,&a) && n48io_add(a,tight,span) && *span<=SIZE_MAX;
}
enum { N48IO_PENDING=0,N48IO_CANCELLED=1,N48IO_ERROR=2,N48IO_COMPLETE=3 };
typedef struct { unsigned committed,cancelled,done,status; } n48io_state;
static inline int n48io_commit(n48io_state *s) { if(s->committed || s->done)return 0; s->committed=1; return 1; }
static inline void n48io_cancel(n48io_state *s) { if(!s->done)s->cancelled=1; }
static inline int n48io_finish(n48io_state *s,int error) {
    if(!s->committed || s->done)return 0;
    s->status=error?N48IO_ERROR:s->cancelled?N48IO_CANCELLED:N48IO_COMPLETE; s->done=1; return 1;
}
#endif
