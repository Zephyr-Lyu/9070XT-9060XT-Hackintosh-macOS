// oob.m: a compute kernel that READS a device buffer far past its end (what a game does when it reads a light list without a bounds check),
// then a second, ordinary command buffer on the same queue. Reports both statuses: a real driver survives the first and runs the second.
//   oob <elements past the end>      (0 = in bounds)
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
static NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\nstruct U { uint base; uint n; };\n"
 "kernel void k(uint3 gid [[thread_position_in_grid]], constant U& u [[buffer(0)]], const device float *in [[buffer(11)]], device float *out [[buffer(20)]]) {\n"
 "  float s = 0.0f; for (uint i = 0u; i < u.n; i++) s += in[u.base + gid.x + i]; out[gid.x] = s + 1.0f; }\n";
int main(int argc, char **argv) { @autoreleasepool {
    const uint32_t past = argc > 1 ? (uint32_t)strtoul(argv[1], NULL, 0) : 0;
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); if (!dev) return 1;
    NSError *e = nil; id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&e]; if (!lib) { printf("library: %s\n", e.description.UTF8String); return 1; }
    id<MTLComputePipelineState> p = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"k"] error:&e]; if (!p) { printf("pipeline NIL %s\n", e.description.UTF8String); return 2; }
    struct { uint32_t base, n; } u = { past, 4 };
    id<MTLBuffer> ub = [dev newBufferWithBytes:&u length:sizeof u options:0], in = [dev newBufferWithLength:4096 options:0], out = [dev newBufferWithLength:4096 options:0];
    float *f = in.contents; for (int i = 0; i < 1024; i++) f[i] = 1.0f;
    id<MTLCommandQueue> q = [dev newCommandQueue];
    for (int round = 0; round < 2; round++) {
        if (round == 1) { u.base = 0; memcpy(ub.contents, &u, sizeof u); memset(out.contents, 0, 4096); }
        id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
        [ce setComputePipelineState:p]; [ce setBuffer:ub offset:0 atIndex:0]; [ce setBuffer:in offset:0 atIndex:11]; [ce setBuffer:out offset:0 atIndex:20];
        [ce dispatchThreadgroups:MTLSizeMake(4, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; [ce endEncoding]; [cb commit]; [cb waitUntilCompleted];
        const float *o = out.contents;
        printf("%s: status %lu error %s; out[0] = %g\n", round == 0 ? (past ? "read PAST the end" : "read in bounds") : "second, in-bounds command buffer", (unsigned long)cb.status, cb.error ? cb.error.localizedDescription.UTF8String : "none", o[0]);
    }
} return 0; }
