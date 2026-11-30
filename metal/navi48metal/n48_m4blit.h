/* Metal 51: checked adapter copy geometry; no Objective-C or Vulkan dependencies. */
#ifndef N48_M4BLIT_H
#define N48_M4BLIT_H
#include <stdint.h>
#include <limits.h>
typedef struct { uint64_t w,h,d,levels,layers,bpp,samples,format,identity; int dimension; } n48m4blit_tex;
typedef struct { uint64_t x,y,z; } n48m4blit_xyz;
typedef struct { uint64_t source_level,destination_level,levels,slices; } n48m4blit_whole;
typedef struct { uint64_t source_level,source_slice,destination_level,destination_slice; } n48m4blit_surface;
static inline int n48m4blit_add(uint64_t a,uint64_t b,uint64_t *out) { if (b>UINT64_MAX-a) return 0; *out=a+b; return 1; }
static inline int n48m4blit_mul(uint64_t a,uint64_t b,uint64_t *out) { if (a && b>UINT64_MAX/a) return 0; *out=a*b; return 1; }
static inline int n48m4blit_range(uint64_t length,uint64_t off,uint64_t size) { return off<=length && size<=length-off; }
/* Metal 51: imported wrappers can name overlapping storage despite different objects. */
static inline int n48m4blit_host_disjoint(uint64_t sp,uint64_t so,uint64_t dp,uint64_t off,uint64_t size) {
    uint64_t s,d,end;
    if(!size) return 1;
    if(!sp||!dp||!n48m4blit_add(sp,so,&s)||!n48m4blit_add(dp,off,&d)||!n48m4blit_add(s,size,&end)||!n48m4blit_add(d,size,&end)) return 0;
    return s<=d ? size<=d-s : size<=s-d;
}
static inline int n48m4blit_surface_at(uint64_t sl,uint64_t ss,uint64_t dl,uint64_t ds,uint64_t level,uint64_t slice,n48m4blit_surface *out) {
    n48m4blit_surface p;
    if(!out||!n48m4blit_add(sl,level,&p.source_level)||!n48m4blit_add(ss,slice,&p.source_slice)||!n48m4blit_add(dl,level,&p.destination_level)||!n48m4blit_add(ds,slice,&p.destination_slice)) return 0;
    *out=p; return 1;
}
static inline int n48m4blit_copy(uint64_t sl,uint64_t so,uint64_t dl,uint64_t doff,uint64_t size,int same) {
    if (size && ((so|doff|size)&3)) return 0;
    if (!n48m4blit_range(sl,so,size)||!n48m4blit_range(dl,doff,size)) return 0;
    return !same || !size || (so<=doff ? size<=doff-so : size<=so-doff);
}
/* Metal 51: the existing Vk fill only implements complete 32-bit words. */
static inline int n48m4blit_fill(uint64_t length,uint64_t off,uint64_t size) { return size && !(off&3) && !(size&3) && n48m4blit_range(length,off,size); }
static inline uint64_t n48m4blit_mip(uint64_t n,uint64_t level) { return level>=64 || !(n>>level) ? 1 : n>>level; }
static inline n48m4blit_xyz n48m4blit_size(n48m4blit_tex t,uint64_t level) { return (n48m4blit_xyz){n48m4blit_mip(t.w,level),n48m4blit_mip(t.h,level),t.dimension==3?n48m4blit_mip(t.d,level):1}; }
static inline int n48m4blit_region(n48m4blit_tex t,uint64_t level,uint64_t slice,n48m4blit_xyz o,n48m4blit_xyz z) {
    if (t.dimension<1 || t.dimension>3 || level>=t.levels || slice>=t.layers || !z.x || !z.y || !z.z || (t.dimension==3 && slice)) return 0;
    n48m4blit_xyz d=n48m4blit_size(t,level);
    return o.x<=INT32_MAX && o.y<=INT32_MAX && o.z<=INT32_MAX && z.x<=UINT32_MAX && z.y<=UINT32_MAX && z.z<=UINT32_MAX &&
        n48m4blit_range(d.x,o.x,z.x) && n48m4blit_range(d.y,o.y,z.y) && n48m4blit_range(d.z,o.z,z.z);
}
static inline int n48m4blit_texture_copy(n48m4blit_tex s,uint64_t sl,uint64_t ss,n48m4blit_xyz so,n48m4blit_tex d,uint64_t dl,uint64_t ds,n48m4blit_xyz od,n48m4blit_xyz z) {
    return s.identity!=d.identity && s.format==d.format && s.samples==d.samples && s.dimension==d.dimension &&
        n48m4blit_region(s,sl,ss,so,z) && n48m4blit_region(d,dl,ds,od,z);
}
static inline int n48m4blit_buffer_texture(n48m4blit_tex t,uint64_t level,uint64_t slice,n48m4blit_xyz o,n48m4blit_xyz z,uint64_t bl,uint64_t off,uint64_t row,uint64_t image) {
    uint64_t tight,rows,span,tail; int tight_row=!row;
    if (!n48m4blit_region(t,level,slice,o,z)||!t.bpp||t.samples!=1||off%t.bpp || (off&3) || !n48m4blit_mul(z.x,t.bpp,&tight)) return 0;
    if (!row) row=tight;
    if (row<tight || row%t.bpp || row/t.bpp>UINT32_MAX || !n48m4blit_mul(z.y-1,row,&rows) || !n48m4blit_add(rows,tight,&span)) return 0;
    if (z.z>1) {
        if (!n48m4blit_mul(row,z.y,&tail)||(tight_row && image!=tail)||image<tail||image%row||image/row>UINT32_MAX||!n48m4blit_mul(z.z-1,image,&tail)||!n48m4blit_add(tail,span,&span)) return 0;
    }
    return n48m4blit_range(bl,off,span);
}
static inline int n48m4blit_surfaces(n48m4blit_tex s,uint64_t sl,uint64_t ss,n48m4blit_tex d,uint64_t dl,uint64_t ds,uint64_t levels,uint64_t slices) {
    n48m4blit_xyz a=n48m4blit_size(s,sl),b=n48m4blit_size(d,dl);
    return levels && slices && s.identity!=d.identity && s.format==d.format && s.samples==d.samples && s.dimension==d.dimension && a.x==b.x && a.y==b.y && a.z==b.z &&
        n48m4blit_range(s.levels,sl,levels)&&n48m4blit_range(d.levels,dl,levels)&&n48m4blit_range(s.layers,ss,slices)&&n48m4blit_range(d.layers,ds,slices);
}
/* Metal 51: SDK whole-copy convenience copies every common surface, not only mip 0. */
static inline int n48m4blit_whole_plan(n48m4blit_tex s,n48m4blit_tex d,n48m4blit_whole *out) {
    if (!out || s.levels>64 || d.levels>64) return 0;
    for (uint64_t sl=0;sl<s.levels;sl++) for(uint64_t dl=0;dl<d.levels;dl++) {
        if(sl && dl) continue;
        uint64_t levels=s.levels-sl<d.levels-dl?s.levels-sl:d.levels-dl,slices=s.layers<d.layers?s.layers:d.layers;
        if(n48m4blit_surfaces(s,sl,0,d,dl,0,levels,slices)) { *out=(n48m4blit_whole){sl,dl,levels,slices}; return 1; }
    }
    return 0;
}
/* Metal 51: all implemented blits serialize; alias visibility is not claimed. */
static inline int n48m4blit_barrier(uint64_t visibility) { return visibility<=1; }
/* Metal 51: step e adds Dispatch (SDK bit 27) to Blit (bit 28) encoder barriers. */
static inline int n48m4blit_encoder_stages(uint64_t a,uint64_t b) { return !((a|b)&~((UINT64_C(1)<<27)|(UINT64_C(1)<<28))); }
#endif
