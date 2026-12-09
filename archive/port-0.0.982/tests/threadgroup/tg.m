// tg.m: dynamic threadgroup memory (setThreadgroupMemoryLength) - each of 64 threads writes 16 floats into threadgroup(0), barrier, then reads the
// mirror slot and writes it out. Wrong results = the dynamic threadgroup allocation is too small / ignored.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
static NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\n"
 "kernel void k(uint tid [[thread_index_in_threadgroup]], uint3 gid [[threadgroup_position_in_grid]], device float *out [[buffer(0)]],\n"
 "              threadgroup float *tg [[threadgroup(0)]], threadgroup float4 *tg2 [[threadgroup(1)]]) {\n"
 "  for (uint i = 0; i < 16; i++) tg[tid * 16 + i] = float(gid.x * 10000 + tid * 16 + i);\n"
 "  tg2[tid] = float4(tid, gid.x, 1, 2);\n"
 "  threadgroup_barrier(mem_flags::mem_threadgroup);\n"
 "  uint m = 63 - tid;\n"
 "  for (uint i = 0; i < 16; i++) out[(gid.x * 64 + tid) * 17 + i] = tg[m * 16 + i];\n"
 "  out[(gid.x * 64 + tid) * 17 + 16] = tg2[m].x + tg2[m].y * 1000;\n"
 "}\n";
int main(void) { @autoreleasepool {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
    NSError *e = nil; id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&e]; if (!lib) { printf("library: %s\n", e.description.UTF8String); return 1; }
    id<MTLComputePipelineState> p = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"k"] error:&e];
    if (!p) { printf("pipeline: NIL %s\n", e.description.UTF8String); return 2; }
    const uint32_t groups = 8; id<MTLBuffer> out = [dev newBufferWithLength:groups * 64 * 17 * 4 options:0]; memset(out.contents, 0xff, out.length);
    id<MTLCommandQueue> q = [dev newCommandQueue]; id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
    [ce setComputePipelineState:p]; [ce setBuffer:out offset:0 atIndex:0];
    [ce setThreadgroupMemoryLength:64 * 16 * 4 atIndex:0]; [ce setThreadgroupMemoryLength:64 * 16 atIndex:1];
    [ce dispatchThreadgroups:MTLSizeMake(groups, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; [ce endEncoding]; [cb commit]; [cb waitUntilCompleted];
    printf("status %lu error %s\n", (unsigned long)cb.status, cb.error ? cb.error.localizedDescription.UTF8String : "none");
    const float *o = out.contents; int bad = 0;
    for (uint32_t g = 0; g < groups; g++) for (uint32_t t = 0; t < 64; t++) { uint32_t m = 63 - t;
        for (uint32_t i = 0; i < 16; i++) { float want = g * 10000 + m * 16 + i, got = o[(g * 64 + t) * 17 + i]; if (got != want) { if (bad++ < 4) printf("g%u t%u i%u got %g want %g\n", g, t, i, got, want); } }
        float w2 = m + g * 1000, g2 = o[(g * 64 + t) * 17 + 16]; if (g2 != w2) { if (bad++ < 6) printf("g%u t%u tg2 got %g want %g\n", g, t, g2, w2); } }
    printf("%s: %d wrong of %u\n", bad ? "FAIL" : "PASS", bad, groups * 64 * 17);
} return 0; }
