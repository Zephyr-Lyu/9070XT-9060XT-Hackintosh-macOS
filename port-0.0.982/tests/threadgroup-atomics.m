// atom.m: a compute kernel that does what a tiled light-culling kernel does with threadgroup atomics: per group, the minimum and maximum
// of the inputs (atomic min / max on threadgroup uint[1]), a counter (atomic add), a mask (atomic or on uint[2]) and a list filled through
// the counter; results written to a device buffer. The CPU computes the same and compares.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
static NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\n"
 "struct U { uint groups; uint perGroup; };\n"
 "kernel void k(uint tid [[thread_index_in_threadgroup]], uint3 gid [[threadgroup_position_in_grid]], constant U& u [[buffer(0)]],\n"
 "              const device float *in [[buffer(11)]], device uint *out [[buffer(20)]]) {\n"
 "  threadgroup atomic_uint zmin[1]; threadgroup atomic_uint zmax[1]; threadgroup atomic_uint cnt[1]; threadgroup atomic_uint mask[2]; threadgroup uint list[64];\n"
 "  if (tid == 0) { atomic_store_explicit(&zmin[0], 0x7f7fffffu, memory_order_relaxed); atomic_store_explicit(&zmax[0], 0u, memory_order_relaxed);\n"
 "                  atomic_store_explicit(&cnt[0], 0u, memory_order_relaxed); atomic_store_explicit(&mask[0], 0u, memory_order_relaxed); atomic_store_explicit(&mask[1], 0u, memory_order_relaxed); }\n"
 "  threadgroup_barrier(mem_flags::mem_threadgroup);\n"
 "  float v = in[gid.x * u.perGroup + tid];\n"
 "  uint bits = as_type<uint>(v);\n"
 "  atomic_fetch_max_explicit(&zmax[0], bits, memory_order_relaxed);\n"
 "  atomic_fetch_min_explicit(&zmin[0], bits, memory_order_relaxed);\n"
 "  atomic_fetch_or_explicit(&mask[tid & 1u], 1u << (tid % 32u), memory_order_relaxed);\n"
 "  if (v > 0.5f) { uint i = atomic_fetch_add_explicit(&cnt[0], 1u, memory_order_relaxed); if (i < 64u) list[i] = tid; }\n"
 "  threadgroup_barrier(mem_flags::mem_threadgroup);\n"
 "  if (tid == 0) { uint b = gid.x * 8u; uint n = atomic_load_explicit(&cnt[0], memory_order_relaxed);\n"
 "    out[b] = atomic_load_explicit(&zmin[0], memory_order_relaxed); out[b + 1] = atomic_load_explicit(&zmax[0], memory_order_relaxed); out[b + 2] = n;\n"
 "    out[b + 3] = atomic_load_explicit(&mask[0], memory_order_relaxed); out[b + 4] = atomic_load_explicit(&mask[1], memory_order_relaxed);\n"
 "    uint s = 0u; for (uint i = 0u; i < min(n, 64u); i++) s += list[i]; out[b + 5] = s; }\n"
 "}\n";
int main(void) { @autoreleasepool {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); if (!dev) return 1;
    NSError *e = nil; id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&e]; if (!lib) { printf("library: %s\n", e.description.UTF8String); return 1; }
    id<MTLComputePipelineState> p = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"k"] error:&e];
    if (!p) { printf("pipeline: NIL %s\n", e.description.UTF8String); return 2; }
    const uint32_t groups = 16, per = 64; struct { uint32_t g, p; } u = { groups, per };
    id<MTLBuffer> ub = [dev newBufferWithBytes:&u length:sizeof u options:0], in = [dev newBufferWithLength:groups * per * 4 options:0], out = [dev newBufferWithLength:groups * 8 * 4 options:0];
    float *f = in.contents; srand(7); for (uint32_t i = 0; i < groups * per; i++) f[i] = (float)(rand() % 1000) / 1000.0f + 0.001f;
    memset(out.contents, 0xee, out.length);
    id<MTLCommandQueue> q = [dev newCommandQueue]; id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
    [ce setComputePipelineState:p]; [ce setBuffer:ub offset:0 atIndex:0]; [ce setBuffer:in offset:0 atIndex:11]; [ce setBuffer:out offset:0 atIndex:20];
    [ce dispatchThreadgroups:MTLSizeMake(groups, 1, 1) threadsPerThreadgroup:MTLSizeMake(per, 1, 1)]; [ce endEncoding]; [cb commit]; [cb waitUntilCompleted];
    printf("command buffer status %lu error %s\n", (unsigned long)cb.status, cb.error ? cb.error.localizedDescription.UTF8String : "none");
    const uint32_t *o = out.contents; int bad = 0;
    for (uint32_t g = 0; g < groups; g++) {
        uint32_t mn = 0x7f7fffff, mx = 0, n = 0, m0 = 0, m1 = 0, s = 0;
        for (uint32_t t = 0; t < per; t++) { float v = f[g * per + t]; uint32_t b; memcpy(&b, &v, 4); if (b < mn) mn = b; if (b > mx) mx = b; if (t & 1) m1 |= 1u << (t % 32); else m0 |= 1u << (t % 32); if (v > 0.5f) { n++; s += t; } }
        const uint32_t *r = o + g * 8; const int ok = r[0] == mn && r[1] == mx && r[2] == n && r[3] == m0 && r[4] == m1 && r[5] == s;
        if (!ok) { bad++; if (bad <= 3) printf("group %u: got min %08x max %08x n %u m %08x %08x sum %u | want %08x %08x %u %08x %08x %u\n", g, r[0], r[1], r[2], r[3], r[4], r[5], mn, mx, n, m0, m1, s); }
    }
    printf("%s: %u groups, %d wrong\n", bad ? "FAIL" : "PASS", groups, bad);
} return 0; }
