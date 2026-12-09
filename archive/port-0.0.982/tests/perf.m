// perf.m: how long does a compute dispatch take? A trivial kernel (one write per group), with and without threadgroup memory + barrier,
// for several group counts and threads per group. Prints GPU time per dispatch.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
static NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\n"
 "kernel void plain(uint tid [[thread_index_in_threadgroup]], uint3 gid [[threadgroup_position_in_grid]], device uint *out [[buffer(20)]]) { if (tid == 0u) out[gid.x + gid.y * 256u] = gid.x; }\n"
 "kernel void tg(uint tid [[thread_index_in_threadgroup]], uint3 gid [[threadgroup_position_in_grid]], device uint *out [[buffer(20)]]) {\n"
 "  threadgroup atomic_uint c[1]; if (tid == 0u) atomic_store_explicit(&c[0], 0u, memory_order_relaxed); threadgroup_barrier(mem_flags::mem_threadgroup);\n"
 "  atomic_fetch_add_explicit(&c[0], 1u, memory_order_relaxed); threadgroup_barrier(mem_flags::mem_threadgroup);\n"
 "  if (tid == 0u) out[gid.x + gid.y * 256u] = atomic_load_explicit(&c[0], memory_order_relaxed); }\n"
 "kernel void loop(uint tid [[thread_index_in_threadgroup]], uint3 gid [[threadgroup_position_in_grid]], device uint *out [[buffer(20)]], constant uint& n [[buffer(0)]]) {\n"
 "  float s = 0.0f; for (uint i = tid; i < n; i += 64u) s += sqrt(float(i) + float(gid.x)); if (tid == 0u) out[gid.x + gid.y * 256u] = uint(s); }\n";
int main(void) { @autoreleasepool {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); if (!dev) return 1; id<MTLCommandQueue> q = [dev newCommandQueue];
    NSError *e = nil; id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&e]; if (!lib) { printf("library: %s\n", e.description.UTF8String); return 1; }
    id<MTLBuffer> out = [dev newBufferWithLength:256 * 256 * 4 options:0]; uint32_t n = 300; id<MTLBuffer> nb = [dev newBufferWithBytes:&n length:4 options:0];
    if (getenv("N")) {   // throughput: the loop kernel with N iterations per thread
        id<MTLComputePipelineState> p = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"loop"] error:&e];
        for (int rep = 0; rep < 3; rep++) { n = (uint32_t)atoi(getenv("N")) * 64u; memcpy(nb.contents, &n, 4);
            id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder]; [ce setComputePipelineState:p]; [ce setBuffer:out offset:0 atIndex:20]; [ce setBuffer:nb offset:0 atIndex:0];
            [ce dispatchThreadgroups:MTLSizeMake(200, 113, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; [ce endEncoding];
            const CFAbsoluteTime t0 = CFAbsoluteTimeGetCurrent(); [cb commit]; [cb waitUntilCompleted]; const double ms = (CFAbsoluteTimeGetCurrent() - t0) * 1000.0;
            printf("loop 200x113x64 threads, %d iterations each (%.2e sqrt+add): %.2f ms -> %.1f billion iterations / s (status %lu)\n", atoi(getenv("N")), 1446400.0 * atoi(getenv("N")), ms, 1446400.0 * atoi(getenv("N")) / ms / 1e6, (unsigned long)cb.status); }
        return 0;
    }
    for (NSString *name in @[@"plain", @"tg", @"loop"]) {
        id<MTLComputePipelineState> p = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:name] error:&e]; if (!p) { printf("%s: pipeline NIL %s\n", name.UTF8String, e.localizedDescription.UTF8String); continue; }
        const int cfg[][3] = { {1, 1, 64}, {16, 16, 64}, {200, 113, 64}, {200, 113, 1}, {256, 256, 64} };
        for (unsigned k = 0; k < sizeof cfg / sizeof cfg[0]; k++) {
            double best = 1e9; unsigned long st = 0;
            for (int rep = 0; rep < 3; rep++) {
                id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder]; [ce setComputePipelineState:p]; [ce setBuffer:out offset:0 atIndex:20]; [ce setBuffer:nb offset:0 atIndex:0];
                [ce dispatchThreadgroups:MTLSizeMake(cfg[k][0], cfg[k][1], 1) threadsPerThreadgroup:MTLSizeMake(cfg[k][2], 1, 1)]; [ce endEncoding];
                const CFAbsoluteTime t0 = CFAbsoluteTimeGetCurrent(); [cb commit]; [cb waitUntilCompleted]; const double ms = (CFAbsoluteTimeGetCurrent() - t0) * 1000.0; if (ms < best) best = ms; st = cb.status;
            }
            printf("%-5s %3dx%-3d groups x %2d threads: %8.2f ms (best of 3, status %lu)\n", name.UTF8String, cfg[k][0], cfg[k][1], cfg[k][2], best, st);
        }
    }
} return 0; }
