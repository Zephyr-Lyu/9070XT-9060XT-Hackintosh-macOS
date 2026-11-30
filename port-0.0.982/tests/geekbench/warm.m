// Does the GPU clock follow the load? WARM ms of heavy work, then 400 tiny round trips back to back: latency of each, by time since the heavy work ended.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <mach/mach_time.h>
static double now_us(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e3; }
int main(void) { @autoreleasepool {
  id<MTLDevice> D = MTLCreateSystemDefaultDevice(); id<MTLCommandQueue> Q = [D newCommandQueue]; NSError *e = nil;
  id<MTLLibrary> l = [D newLibraryWithSource:@"#include <metal_stdlib>\nusing namespace metal;\n"
    "kernel void tiny(device uint *o [[buffer(0)]], uint i [[thread_position_in_grid]]) { o[i] = i; }\n"
    "kernel void heavy(device uint *o [[buffer(0)]], constant uint &n [[buffer(1)]], uint i [[thread_position_in_grid]]) { uint x = i; for (uint k = 0; k < n; k++) x = x * 1664525u + 1013904223u; o[i] = x; }\n" options:nil error:&e];
  id<MTLComputePipelineState> pt = [D newComputePipelineStateWithFunction:[l newFunctionWithName:@"tiny"] error:&e], ph = [D newComputePipelineStateWithFunction:[l newFunctionWithName:@"heavy"] error:&e];
  id<MTLBuffer> b = [D newBufferWithLength:1 << 24 options:MTLResourceStorageModePrivate]; uint32_t n = 4000;
  const int warm_ms = getenv("WARM") ? atoi(getenv("WARM")) : 150; enum { N = 400 }; static double lat[N], at[N];
  for (int round = 0; round < 3; round++) {
    double w0 = now_us();
    while (now_us() - w0 < warm_ms * 1000.0) { @autoreleasepool { id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder]; [ce setComputePipelineState:ph]; [ce setBuffer:b offset:0 atIndex:0]; [ce setBytes:&n length:4 atIndex:1];
      [ce dispatchThreads:MTLSizeMake(1 << 22, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; [ce endEncoding]; [cb commit]; [cb waitUntilCompleted]; } }
    double t0 = now_us();
    for (int i = 0; i < N; i++) { @autoreleasepool { id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder]; [ce setComputePipelineState:pt]; [ce setBuffer:b offset:0 atIndex:0];
      [ce dispatchThreads:MTLSizeMake(1024, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; [ce endEncoding]; double a = now_us(); [cb commit]; [cb waitUntilCompleted]; lat[i] = now_us() - a; at[i] = a - t0; } }
    printf("round %d (after %d ms of heavy work): tiny round trip #1..8:", round, warm_ms); for (int i = 0; i < 8; i++) printf(" %.0f", lat[i]);
    printf(" us\n   by time since the heavy work: ");
    const double edges[] = { 0, 1000, 3000, 6000, 10000, 15000, 22000, 1e9 }; 
    for (int k = 0; k < 7; k++) { double s = 0; int c = 0; for (int i = 0; i < N; i++) if (at[i] >= edges[k] && at[i] < edges[k + 1]) { s += lat[i]; c++; } if (c) printf("[%g-%g ms: %.0f us x%d] ", edges[k] / 1000, edges[k + 1] > 1e8 ? 999 : edges[k + 1] / 1000, s / c, c); }
    printf("\n"); }
}}
