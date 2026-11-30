// tg2.m: like tg.m but a 2D threadgroup (16x16 and 32x32) and thread_position_in_threadgroup as uint2 - Premiere's kernels dispatch 32x32.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
static NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\n"
 "kernel void k(uint2 tid [[thread_position_in_threadgroup]], uint2 tpg [[threads_per_threadgroup]], uint2 gid [[threadgroup_position_in_grid]], uint2 gp [[thread_position_in_grid]],\n"
 "              device float *out [[buffer(0)]], constant uint &W [[buffer(1)]], threadgroup float *tg [[threadgroup(0)]]) {\n"
 "  uint li = tid.y * tpg.x + tid.x; uint n = tpg.x * tpg.y;\n"
 "  tg[li] = float(gp.y * W + gp.x);\n"
 "  threadgroup_barrier(mem_flags::mem_threadgroup);\n"
 "  out[gp.y * W + gp.x] = tg[n - 1 - li];\n"
 "}\n";
int main(void) { @autoreleasepool {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); NSError *e = nil;
    id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&e]; if (!lib) { printf("library: %s\n", e.description.UTF8String); return 1; }
    id<MTLComputePipelineState> p = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"k"] error:&e]; if (!p) { printf("pipeline NIL\n"); return 2; }
    int fails = 0;
    for (int t = 8; t <= 32; t *= 2) {
        const uint32_t W = 128, H = 64; id<MTLBuffer> out = [dev newBufferWithLength:W * H * 4 options:0]; memset(out.contents, 0xff, out.length);
        id<MTLCommandQueue> q = [dev newCommandQueue]; id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
        [ce setComputePipelineState:p]; [ce setBuffer:out offset:0 atIndex:0]; [ce setBytes:&W length:4 atIndex:1];
        [ce setThreadgroupMemoryLength:t * t * 4 atIndex:0];
        [ce dispatchThreadgroups:MTLSizeMake(W / t, H / t, 1) threadsPerThreadgroup:MTLSizeMake(t, t, 1)]; [ce endEncoding]; [cb commit]; [cb waitUntilCompleted];
        const float *o = out.contents; int bad = 0;
        for (uint32_t y = 0; y < H; y++) for (uint32_t x = 0; x < W; x++) {
            uint32_t gx = x / t, gy = y / t, lx = x % t, ly = y % t, li = ly * t + lx, mi = t * t - 1 - li, mx = mi % t, my = mi / t;
            float want = (float)((gy * t + my) * W + gx * t + mx); if (o[y * W + x] != want) { if (bad++ < 3) printf("t%d (%u,%u) got %g want %g\n", t, x, y, o[y * W + x], want); } }
        printf("%dx%d: %s (%d wrong of %u)\n", t, t, bad ? "FAIL" : "PASS", bad, W * H); fails += bad != 0;
    }
    return fails;
} }
