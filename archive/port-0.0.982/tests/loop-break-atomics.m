// brk.m: the control-flow shape of a tiled light-culling kernel (a loop left by a `break` from nested ifs, an atomic counter and a list
// in threadgroup memory), with a CPU reference. A group's count must match; its list sum must match when the list did not overflow.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
static NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\nstruct U { uint n; uint pad; };\n"
 "kernel void brk(uint tid [[thread_index_in_threadgroup]], uint3 gid [[threadgroup_position_in_grid]], constant U& u [[buffer(0)]], const device float *in [[buffer(11)]], device uint *out [[buffer(20)]]) {\n"
 "  threadgroup atomic_uint cnt[1]; threadgroup uint list[64];\n"
 "  if (tid == 0u) atomic_store_explicit(&cnt[0], 0u, memory_order_relaxed);\n  threadgroup_barrier(mem_flags::mem_threadgroup);\n"
 "  uint i = tid;\n  while (i < u.n) {\n    float v = in[gid.x * u.n + i];\n"
 "    if (v > 0.5f) { uint idx = atomic_fetch_add_explicit(&cnt[0], 1u, memory_order_relaxed); if (idx >= 64u) break; list[idx] = i; }\n    i += 64u;\n  }\n"
 "  threadgroup_barrier(mem_flags::mem_threadgroup);\n"
 "  if (tid == 0u) { uint c = min(atomic_load_explicit(&cnt[0], memory_order_relaxed), 64u); uint s = 0u; for (uint k = 0u; k < c; k++) s += list[k]; out[gid.x * 2u] = c; out[gid.x * 2u + 1u] = s; }\n}\n";
int main(void) { @autoreleasepool {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); if (!dev) { printf("no device\n"); return 1; }
    NSError *e = nil; id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&e]; if (!lib) { printf("library: %s\n", e.description.UTF8String); return 1; }
    id<MTLComputePipelineState> p = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"brk"] error:&e]; if (!p) { printf("pipeline NIL %s\n", e.description.UTF8String); return 2; }
    const uint32_t groups = 512, n = 192; struct { uint32_t n, pad; } u = { n, 0 };
    id<MTLBuffer> ub = [dev newBufferWithBytes:&u length:sizeof u options:0], in = [dev newBufferWithLength:groups * n * 4 options:0], out = [dev newBufferWithLength:groups * 8 options:0];
    float *f = in.contents; srand(11);
    for (uint32_t g = 0; g < groups; g++) { const int pct = g % 8 == 7 ? 90 : 5 + (int)(g % 7) * 4;   // every 8th group overflows its 64-entry list
        for (uint32_t i = 0; i < n; i++) f[g * n + i] = (rand() % 100) < pct ? 0.9f : 0.1f; }
    memset(out.contents, 0xee, out.length);
    id<MTLCommandQueue> q = [dev newCommandQueue]; id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
    [ce setComputePipelineState:p]; [ce setBuffer:ub offset:0 atIndex:0]; [ce setBuffer:in offset:0 atIndex:11]; [ce setBuffer:out offset:0 atIndex:20];
    [ce dispatchThreadgroups:MTLSizeMake(groups, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; [ce endEncoding];
    const CFAbsoluteTime t0 = CFAbsoluteTimeGetCurrent(); [cb commit]; [cb waitUntilCompleted];
    printf("command buffer status %lu error %s, %.2f ms\n", (unsigned long)cb.status, cb.error ? cb.error.localizedDescription.UTF8String : "none", (CFAbsoluteTimeGetCurrent() - t0) * 1000.0);
    const uint32_t *o = out.contents; int bad = 0, over = 0;
    for (uint32_t g = 0; g < groups; g++) { uint32_t m = 0, s = 0; for (uint32_t i = 0; i < n; i++) if (f[g * n + i] > 0.5f) { m++; s += i; }
        const uint32_t wc = m < 64 ? m : 64; const int ok = o[g * 2] == wc && (m > 64 || o[g * 2 + 1] == s); over += m > 64;
        if (!ok) { bad++; if (bad <= 3) printf("group %u: got count %u sum %u | want count %u sum %u (hits %u)\n", g, o[g * 2], o[g * 2 + 1], wc, s, m); } }
    printf("%s: %u groups (%d with an overflowing list), %d wrong\n", bad ? "FAIL" : "PASS", groups, over, bad);
} return 0; }
