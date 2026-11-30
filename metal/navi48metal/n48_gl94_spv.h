// M94 GL pipeline post-pass. Only the bundle's direct-global builtin ABI is accepted.
// No cache/translator bytes change. Caller owns the malloc result, including unchanged copies.
#ifndef N48_GL94_SPV_H
#define N48_GL94_SPV_H
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
static inline int n48gl94_spv(const uint32_t *w, size_t n, int vertex, int flip,
                            uint32_t **out, size_t *nout) {
    *out=NULL; *nout=0;
    if (!w || n<5 || w[0]!=0x07230203 || !w[3] || w[3]>1000000 || n>16000000) return 0;
    uint32_t coord=0, point=0, f32=0, vec2=0, entry=0, entries=0, coordPtr=0;
    size_t firstFn=0, annotation=0, loads=0;
    // Require a well-framed module before any mutation or indexed inspection.
    for (size_t i=5;i<n;) { unsigned wc=w[i]>>16, op=w[i]&65535;
        if (!wc || wc>n-i) return 0;
        if (op==15) { if(wc<4 || w[i+1]!=(vertex?0u:4u)) return 0; entry=w[i+2]; entries++; }
        if (op==71 && wc==4 && w[i+2]==11) { if(w[i+3]==16)coord=w[i+1]; if(w[i+3]==1)point=w[i+1]; }
        // Member builtins need a different pass. Reject rather than append a duplicate builtin.
        if(op==72 && wc>=5 && w[i+3]==11 && (w[i+4]==1 || w[i+4]==16)) return 0;
        if(op==22 && wc==3 && w[i+2]==32)f32=w[i+1];
        if(!annotation && op>=19 && op<=39)annotation=i;
        if(!firstFn && op==54)firstFn=i;
        i+=wc;
    }
    if(entries!=1 || !firstFn || !annotation) return 0;
    for (size_t i=5;i<n;) { unsigned wc=w[i]>>16, op=w[i]&65535;
        if(op==23 && wc==4 && w[i+2]==f32 && w[i+3]==2)vec2=w[i+1];
        if(op==59 && wc>=4 && w[i+2]==coord) { if(w[i+3]!=1)return 0; coordPtr=w[i+1]; }
        i+=wc;
    }
    for (size_t i=5;i<n;) { unsigned wc=w[i]>>16, op=w[i]&65535;
        if(coord && flip) {
            if(op==32 && wc==4 && w[i+1]==coordPtr && (w[i+2]!=1 || w[i+3]!=vec2))return 0;
            if(op==61 && wc>=4 && w[i+3]==coord) { if(w[i+1]!=vec2)return 0; loads++; }
            if((op==65 || op==66 || op==67) && wc>=4 && w[i+3]==coord)return 0;
            if(op==83 && wc>=4 && w[i+3]==coord)return 0;
        }
        i+=wc;
    }
    int add=vertex && !point;
    if(!add && !(flip && coord && loads)) { *out=malloc(n*4); if(!*out)return 0; memcpy(*out,w,n*4); *nout=n; return 1; }
    if(!f32 || (flip && coord && (!vec2 || !coordPtr)))return 0;
    // At most three instructions per load and one store per original instruction.
    size_t cap=4*n+32+loads*16; uint32_t *r=malloc(cap*4); if(!r)return 0;
    memcpy(r,w,20); size_t k=5; uint32_t next=w[3], one=next++, ptr=0, var=0;
    if(add) { ptr=next++; var=next++; }
#define N48G94_EMIT(...) do { const uint32_t a[]={__VA_ARGS__}; memcpy(r+k,a,sizeof a); k+=sizeof a/4; } while(0)
    uint32_t fn=0;
    for(size_t i=5;i<n;) { unsigned wc=w[i]>>16,op=w[i]&65535;
        if(add && i==annotation) N48G94_EMIT((4u<<16)|71,var,11,1);
        if(i==firstFn) {
            N48G94_EMIT((4u<<16)|43,f32,one,0x3f800000);
            if(add) { N48G94_EMIT((4u<<16)|32,ptr,3,f32); N48G94_EMIT((4u<<16)|59,ptr,var,3); }
        }
        if(op==54 && wc>=5)fn=w[i+2];
        if(op==56)fn=0;
        if(add && op==253 && fn==entry) N48G94_EMIT((3u<<16)|62,var,one);
        if(add && op==15) {
            if(wc==65535){free(r);return 0;}
            memcpy(r+k,w+i,wc*4);r[k]=((wc+1)<<16)|15;k+=wc;r[k++]=var;
        } else if(flip && coord && op==61 && wc>=4 && w[i+3]==coord) {
            uint32_t raw=next++, y=next++, inv=next++;
            memcpy(r+k,w+i,wc*4);r[k+2]=raw;k+=wc;
            N48G94_EMIT((5u<<16)|81,f32,y,raw,1);
            N48G94_EMIT((5u<<16)|131,f32,inv,one,y);
            N48G94_EMIT((6u<<16)|82,vec2,w[i+2],inv,raw,1);
        } else { memcpy(r+k,w+i,wc*4);k+=wc; }
        i+=wc;
    }
#undef N48G94_EMIT
    r[3]=next;*out=r;*nout=k;return 1;
}
#endif
