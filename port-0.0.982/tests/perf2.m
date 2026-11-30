// perf2.m: which construct of a light-culling kernel is slow? Each kernel uses one construct; 200x113 groups x 64 threads; best of 3.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
static NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\n"
 "#define ARGS uint tid [[thread_index_in_threadgroup]], uint3 gid [[threadgroup_position_in_grid]], device uint *out [[buffer(20)]]\n"
 "#define OUT(v) if (tid == 0u) out[gid.x + gid.y * 256u] = (v)\n"
 "kernel void a_plain(ARGS) { OUT(gid.x); }\n"
 "kernel void b_barrier(ARGS) { threadgroup_barrier(mem_flags::mem_threadgroup); threadgroup_barrier(mem_flags::mem_threadgroup); OUT(gid.x); }\n"
 "kernel void c_tgarray(ARGS) { threadgroup uint list[64]; list[tid] = tid; threadgroup_barrier(mem_flags::mem_threadgroup); OUT(list[(tid + 1u) & 63u]); }\n"
 "kernel void d_atomic(ARGS) { threadgroup atomic_uint c; if (tid == 0u) atomic_store_explicit(&c, 0u, memory_order_relaxed); threadgroup_barrier(mem_flags::mem_threadgroup);\n"
 "  atomic_fetch_add_explicit(&c, 1u, memory_order_relaxed); atomic_fetch_max_explicit(&c, tid, memory_order_relaxed); threadgroup_barrier(mem_flags::mem_threadgroup); OUT(atomic_load_explicit(&c, memory_order_relaxed)); }\n"
 "kernel void e_depth(ARGS, depth2d<float> d [[texture(9)]]) { constexpr sampler s(coord::pixel, filter::nearest); float2 p = float2(gid.xy * 8u) + float2(tid & 7u, tid >> 3u);\n"
 "  float z = d.sample(s, p, level(0)) + d.sample(s, p + float2(1, 0), level(0)) + d.sample(s, p + float2(0, 1), level(0)); OUT(as_type<uint>(z)); }\n"
 "kernel void f_size(ARGS, depth2d<float> d [[texture(9)]]) { OUT(d.get_width() + d.get_height()); }\n";
int main(void) { @autoreleasepool {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); if (!dev) return 1; id<MTLCommandQueue> q = [dev newCommandQueue];
    NSError *e = nil; id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&e]; if (!lib) { printf("library: %s\n", e.description.UTF8String); return 1; }
    id<MTLBuffer> out = [dev newBufferWithLength:256 * 256 * 4 options:0];
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:1600 height:900 mipmapped:NO]; td.usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget; td.storageMode = MTLStorageModePrivate;
    id<MTLTexture> depth = [dev newTextureWithDescriptor:td];
    { MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor]; rp.depthAttachment.texture = depth; rp.depthAttachment.loadAction = MTLLoadActionClear; rp.depthAttachment.clearDepth = 1.0; rp.depthAttachment.storeAction = MTLStoreActionStore;
      id<MTLCommandBuffer> c0 = [q commandBuffer]; [[c0 renderCommandEncoderWithDescriptor:rp] endEncoding]; [c0 commit]; [c0 waitUntilCompleted]; }
    for (NSString *name in [lib.functionNames sortedArrayUsingSelector:@selector(compare:)]) {
        id<MTLComputePipelineState> p = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:name] error:&e]; if (!p) { printf("%-10s pipeline NIL %s\n", name.UTF8String, e.localizedDescription.UTF8String); continue; }
        double best = 1e9, gpu = 0; unsigned long st = 0;
        for (int rep = 0; rep < 3; rep++) {
            memset(out.contents, 0xee, 16);
            id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder]; [ce setComputePipelineState:p]; [ce setBuffer:out offset:0 atIndex:20]; [ce setTexture:depth atIndex:9];
            [ce dispatchThreadgroups:MTLSizeMake(200, 113, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; [ce endEncoding];
            const CFAbsoluteTime t0 = CFAbsoluteTimeGetCurrent(); [cb commit]; [cb waitUntilCompleted]; const double ms = (CFAbsoluteTimeGetCurrent() - t0) * 1000.0; if (ms < best) { best = ms; gpu = (cb.GPUEndTime - cb.GPUStartTime) * 1000.0; } st = cb.status;
        }
        const uint32_t *o = out.contents;
        printf("%-10s %8.2f ms (gpu %7.2f) status %lu out[1] = 0x%08x %s\n", name.UTF8String, best, gpu, st, o[1], o[1] == 0xeeeeeeee ? "(NOT WRITTEN: placeholder kernel?)" : "");
    }
} return 0; }
