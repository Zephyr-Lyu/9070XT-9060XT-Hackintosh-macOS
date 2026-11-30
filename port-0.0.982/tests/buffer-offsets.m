// off.m: does a compute kernel see the right data when its buffers are bound the ways a game binds them?
//   constant buffer with an offset, device buffer with an offset, setBytes, setBufferOffset, setBuffers:offsets:withRange:
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
static NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\nstruct C7 { uint4 n; };\nstruct C0 { float4 v[4]; };\n"
 "kernel void k(uint3 gid [[thread_position_in_grid]], constant C0& c0 [[buffer(0)]], constant C7& c7 [[buffer(7)]], const device float *in [[buffer(11)]], device uint *out [[buffer(20)]]) {\n"
 "  if (gid.x == 0u) { out[0] = c7.n.x; out[1] = c7.n.y; out[2] = c7.n.z; out[3] = c7.n.w; out[4] = as_type<uint>(c0.v[1].x); out[5] = as_type<uint>(in[0]); out[6] = as_type<uint>(in[1]); } }\n";
static id<MTLComputePipelineState> P; static id<MTLCommandQueue> Q; static id<MTLDevice> D;
static void run(const char *what, void (^bind)(id<MTLComputeCommandEncoder> ce), id<MTLBuffer> out) {
    memset(out.contents, 0xee, 64);
    id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder]; [ce setComputePipelineState:P]; bind(ce); [ce setBuffer:out offset:0 atIndex:20];
    [ce dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(8, 1, 1)]; [ce endEncoding]; [cb commit]; [cb waitUntilCompleted];
    const uint32_t *o = out.contents; float c0, i0, i1; memcpy(&c0, o + 4, 4); memcpy(&i0, o + 5, 4); memcpy(&i1, o + 6, 4);
    const int ok = o[0] == 11 && o[1] == 22 && o[2] == 33 && o[3] == 44 && c0 == 5.0f && i0 == 7.0f && i1 == 8.0f;
    printf("%-52s: %s  c7 = %u %u %u %u, c0.v[1].x = %g, in[0..1] = %g %g (status %lu)\n", what, ok ? "ok   " : "WRONG", o[0], o[1], o[2], o[3], c0, i0, i1, (unsigned long)cb.status);
}
int main(void) { @autoreleasepool {
    D = MTLCreateSystemDefaultDevice(); if (!D) return 1; Q = [D newCommandQueue];
    NSError *e = nil; id<MTLLibrary> lib = [D newLibraryWithSource:src options:nil error:&e]; if (!lib) { printf("library: %s\n", e.description.UTF8String); return 1; }
    P = [D newComputePipelineStateWithFunction:[lib newFunctionWithName:@"k"] error:&e]; if (!P) { printf("pipeline NIL %s\n", e.description.UTF8String); return 2; }
    id<MTLBuffer> out = [D newBufferWithLength:4096 options:0], big = [D newBufferWithLength:65536 options:0];
    // the same data at offset 0 and at offsets 256 / 1024 / 2048 / 4112 of one big buffer; everything else in it is 1.0f (0x3f800000 = 1065353216 as an integer)
    float *bf = big.contents; for (int i = 0; i < 16384; i++) bf[i] = 1.0f;
    static uint32_t c7[4] = { 11, 22, 33, 44 }; static float c0[16]; for (int i = 0; i < 16; i++) c0[i] = 3.0f; c0[4] = 5.0f; static float in[2] = { 7.0f, 8.0f };
    const uint32_t *c7p = c7; const float *c0p = c0;
    id<MTLBuffer> b7 = [D newBufferWithBytes:c7 length:16 options:0], b0 = [D newBufferWithBytes:c0 length:64 options:0], bin = [D newBufferWithBytes:in length:8 options:0];
    memcpy((uint8_t *)big.contents + 256, c7, 16); memcpy((uint8_t *)big.contents + 1024, c0, 64); memcpy((uint8_t *)big.contents + 2048, in, 8); memcpy((uint8_t *)big.contents + 4112, c7, 16);
    run("separate buffers, offset 0", ^(id<MTLComputeCommandEncoder> ce) { [ce setBuffer:b0 offset:0 atIndex:0]; [ce setBuffer:b7 offset:0 atIndex:7]; [ce setBuffer:bin offset:0 atIndex:11]; }, out);
    run("one buffer, offsets 1024 / 256 / 2048", ^(id<MTLComputeCommandEncoder> ce) { [ce setBuffer:big offset:1024 atIndex:0]; [ce setBuffer:big offset:256 atIndex:7]; [ce setBuffer:big offset:2048 atIndex:11]; }, out);
    run("constant buffer at offset 4112 (16-aligned, not 256)", ^(id<MTLComputeCommandEncoder> ce) { [ce setBuffer:big offset:1024 atIndex:0]; [ce setBuffer:big offset:4112 atIndex:7]; [ce setBuffer:big offset:2048 atIndex:11]; }, out);
    run("setBuffer at 0, then setBufferOffset", ^(id<MTLComputeCommandEncoder> ce) { [ce setBuffer:big offset:0 atIndex:0]; [ce setBuffer:big offset:0 atIndex:7]; [ce setBuffer:big offset:0 atIndex:11]; [ce setBufferOffset:1024 atIndex:0]; [ce setBufferOffset:256 atIndex:7]; [ce setBufferOffset:2048 atIndex:11]; }, out);
    run("setBytes for the constant buffers", ^(id<MTLComputeCommandEncoder> ce) { [ce setBytes:c0p length:64 atIndex:0]; [ce setBytes:c7p length:16 atIndex:7]; [ce setBuffer:bin offset:0 atIndex:11]; }, out);
    run("setBuffers:offsets:withRange: (7..7) + singles", ^(id<MTLComputeCommandEncoder> ce) { id<MTLBuffer> bs[1] = { big }; NSUInteger os[1] = { 256 }; [ce setBuffers:bs offsets:os withRange:NSMakeRange(7, 1)]; [ce setBuffer:big offset:1024 atIndex:0]; [ce setBuffer:big offset:2048 atIndex:11]; }, out);
} return 0; }
