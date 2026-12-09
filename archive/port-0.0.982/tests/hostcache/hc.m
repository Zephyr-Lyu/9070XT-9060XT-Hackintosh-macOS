// Metal 205 host-import cache correctness: the GPU must always read what the application's memory holds NOW.
// (1) reuse: the same 12.5 MB malloc'd block, refilled with a new value each round, wrapped / released every round
// (2) remap: an mmap'd block wrapped, released, unmapped and mapped again AT THE SAME ADDRESS (a new VM object) with a new value
// (3) churn: posix_memalign + free every round (the allocator may hand back the same address)
// Each round a compute kernel reads 4 words spread over the buffer into a result buffer, which is checked. Build as "Adobe Premiere Pro 2026".
#import <Metal/Metal.h>
#import <Foundation/Foundation.h>
#include <sys/mman.h>
#include <stdlib.h>
static id<MTLDevice> D; static id<MTLCommandQueue> Q; static id<MTLComputePipelineState> P;
static int check(void *mem, size_t len, uint32_t want, const char *what, int round) {
    id<MTLBuffer> b = [D newBufferWithBytesNoCopy:mem length:len options:MTLResourceStorageModeShared deallocator:nil];
    if (!b) { printf("FAIL %s round %d: no buffer\n", what, round); return 1; }
    id<MTLBuffer> r = [D newBufferWithLength:16 options:MTLResourceStorageModeShared];
    id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
    [e setComputePipelineState:P]; [e setBuffer:b offset:0 atIndex:0]; [e setBuffer:r offset:0 atIndex:1]; uint32_t n = (uint32_t)(len / 4); [e setBytes:&n length:4 atIndex:2];
    [e dispatchThreads:MTLSizeMake(4, 1, 1) threadsPerThreadgroup:MTLSizeMake(4, 1, 1)]; [e endEncoding]; [cb commit]; [cb waitUntilCompleted];
    const uint32_t *o = r.contents; int bad = 0;
    for (int i = 0; i < 4; i++) if (o[i] != want) bad = 1;
    if (bad) printf("FAIL %s round %d: GPU read %08x %08x %08x %08x, memory holds %08x\n", what, round, o[0], o[1], o[2], o[3], want);
    return bad;
}
int main(void) {
    @autoreleasepool {
        D = MTLCreateSystemDefaultDevice(); Q = [D newCommandQueue]; NSError *err = nil;
        id<MTLLibrary> l = [D newLibraryWithSource:@"kernel void k(device const uint *b [[buffer(0)]], device uint *r [[buffer(1)]], constant uint &n [[buffer(2)]], uint i [[thread_position_in_grid]]) { r[i] = b[(n - 1) * i / 3]; }" options:nil error:&err];
        P = [D newComputePipelineStateWithFunction:[l newFunctionWithName:@"k"] error:&err]; if (!P) { printf("pso: %s\n", err.description.UTF8String); return 1; }
        const size_t len = 12550144; int fails = 0, same = 0;
        uint32_t *blk = NULL; posix_memalign((void **)&blk, 16384, len);
        for (int r = 0; r < 200; r++) { uint32_t v = 0xA0000000u | r; for (size_t i = 0; i < len / 4; i++) blk[i] = v; fails += check(blk, len, v, "reuse", r); }
        free(blk);
        void *fixed = NULL;
        for (int r = 0; r < 60; r++) {
            void *m = mmap(fixed, len, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE | (fixed ? MAP_FIXED : 0), -1, 0);
            if (m == MAP_FAILED) { printf("mmap failed\n"); return 1; }
            if (fixed && m == fixed) same++;
            fixed = m; uint32_t v = 0xB0000000u | r; for (size_t i = 0; i < len / 4; i++) ((uint32_t *)m)[i] = v;
            fails += check(m, len, v, "remap", r);
            munmap(m, len);
        }
        void *last = NULL; int reused = 0;
        for (int r = 0; r < 200; r++) {
            uint32_t *m = NULL; posix_memalign((void **)&m, 16384, len); if ((void *)m == last) reused++; last = m;
            uint32_t v = 0xC0000000u | r; for (size_t i = 0; i < len / 4; i++) m[i] = v;
            fails += check(m, len, v, "churn", r); free(m);
        }
        printf("%s: %d failures (remap at the same address %d of 59, churn reused the address %d of 199)\n", fails ? "FAIL" : "PASS", fails, same, reused);
    }
    return 0;
}
