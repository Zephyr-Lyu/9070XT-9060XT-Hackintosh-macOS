#pragma once
#include <stdint.h>
// CPU-only checks for client-backed Metal resources. Never extend a no-copy
// buffer beyond the caller's range; only IOSurface imports may round to pages.
static inline int n48hm_import_range(uintptr_t base,uint64_t bytes,uint64_t alignment,
                                     int round_pages,uint64_t *allocation) {
    if(!base||!bytes||!alignment||(alignment&(alignment-1))||(base&(alignment-1)))return 0;
    uint64_t size=bytes;
    if(round_pages){
        if(bytes>UINT64_MAX-(alignment-1))return 0;
        size=(bytes+alignment-1)&~(alignment-1);
    }else if(bytes&(alignment-1))return 0;
    if(size>UINTPTR_MAX || base>UINTPTR_MAX-(uintptr_t)size)return 0;
    if(allocation)*allocation=size;
    return 1;
}
static inline int n48hm_binding_fits(uint64_t required,uint64_t allocated,
                                    uint32_t allowed_types,uint32_t memory_type) {
    return required>0 && required<=allocated && memory_type<32 &&
           (allowed_types&(UINT32_C(1)<<memory_type))!=0;
}
// Metal's last row need not include trailing padding. All tests below precede
// arithmetic that could overflow and every dimension/row length fits Vulkan.
static inline int n48hm_texture_range(uint64_t width,uint64_t height,uint64_t bpp,
                                      uint64_t offset,uint64_t row_bytes,uint64_t length) {
    if(!width||!height||!bpp||width>UINT32_MAX||height>UINT32_MAX)return 0;
    if(width>UINT64_MAX/bpp)return 0;
    const uint64_t row=width*bpp;
    if(row_bytes<row||row_bytes%bpp||row_bytes/bpp>UINT32_MAX)return 0;
    if(offset%4||offset%bpp||offset>length||row>length-offset)return 0;
    return height-1 <= (length-offset-row)/row_bytes;
}
