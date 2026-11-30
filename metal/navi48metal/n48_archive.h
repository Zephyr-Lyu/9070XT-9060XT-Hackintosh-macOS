#ifndef N48_ARCHIVE_H
#define N48_ARCHIVE_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#define N48AR_MAX_KEYS 16384u
#define N48AR_HEADER 24u
#define N48AR_KEY 32u
static inline uint64_t n48ar_read(const uint8_t *p,unsigned n) { uint64_t x=0; for(unsigned i=0;i<n;i++) x|=(uint64_t)p[i]<<(8*i); return x; }
static inline void n48ar_write(uint8_t *p,uint64_t x,unsigned n) { for(unsigned i=0;i<n;i++) p[i]=(uint8_t)(x>>(8*i)); }
static inline uint64_t n48ar_checksum(const uint8_t *p,size_t n) { uint64_t h=UINT64_C(14695981039346656037); for(size_t i=0;i<n;i++) h=(h^p[i])*UINT64_C(1099511628211); return h; }
/* No unaligned reads, struct layout, executable data or allocation from file lengths. */
static inline int n48ar_parse(const void *data,size_t size,uint32_t *count) {
    const uint8_t *p=data; *count=0;
    if (!p || size<N48AR_HEADER || memcmp(p,"N48AR068",8)) return 1;
    if (n48ar_read(p+8,4)!=1) return 2;
    uint64_t n=n48ar_read(p+12,4);
    if(n>N48AR_MAX_KEYS || size!=N48AR_HEADER+n*N48AR_KEY) return 1;
    if(n48ar_read(p+16,8)!=n48ar_checksum(p+N48AR_HEADER,size-N48AR_HEADER)) return 1;
    for(uint64_t i=1;i<n;i++) if(memcmp(p+N48AR_HEADER+(i-1)*N48AR_KEY,p+N48AR_HEADER+i*N48AR_KEY,N48AR_KEY)>=0) return 2;
    *count=(uint32_t)n; return 0;
}
static inline void n48ar_seal(uint8_t *p,uint32_t count) {
    memcpy(p,"N48AR068",8); n48ar_write(p+8,1,4); n48ar_write(p+12,count,4);
    n48ar_write(p+16,n48ar_checksum(p+N48AR_HEADER,(size_t)count*N48AR_KEY),8);
}
#endif
