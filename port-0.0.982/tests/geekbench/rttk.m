// K tiny command buffers committed back to back, then waitUntilCompleted on the last one: time per round and per command buffer.
// Shows whether the fixed ~55 us is paid per submission or per command buffer. Variants: empty CB, 1 dispatch, 20 dispatches.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <mach/mach_time.h>
static double now_us(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e3; }
int main(void) { @autoreleasepool {
  id<MTLDevice> D = MTLCreateSystemDefaultDevice(); id<MTLCommandQueue> Q = [D newCommandQueue]; NSError *e = nil;
  id<MTLLibrary> l = [D newLibraryWithSource:@"#include <metal_stdlib>\nusing namespace metal;\nkernel void k(device uint *o [[buffer(0)]], uint i [[thread_position_in_grid]]) { o[i] = i; }\n" options:nil error:&e];
  id<MTLComputePipelineState> p = [D newComputePipelineStateWithFunction:[l newFunctionWithName:@"k"] error:&e]; id<MTLBuffer> b = [D newBufferWithLength:65536 options:MTLResourceStorageModePrivate];
  const int nd[3] = { 0, 1, 20 }; const char *nm[3] = { "empty", "1 dispatch", "20 dispatches" };
  for (int v = 0; v < 3; v++) for (int K = 1; K <= 32; K *= 2) { double best = 1e9, sum = 0; const int R = 400;
    for (int r = 0; r < R; r++) { @autoreleasepool { id<MTLCommandBuffer> last = nil; double t0 = now_us();
      for (int k = 0; k < K; k++) { id<MTLCommandBuffer> cb = [Q commandBuffer];
        if (nd[v]) { id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder]; [ce setComputePipelineState:p]; [ce setBuffer:b offset:0 atIndex:0]; for (int i = 0; i < nd[v]; i++) [ce dispatchThreads:MTLSizeMake(1024, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; [ce endEncoding]; }
        [cb commit]; last = cb; }
      [last waitUntilCompleted]; double t = now_us() - t0; sum += t; if (t < best) best = t; } }
    printf("%-14s K=%2d: round %7.1f us (min %6.1f)  per command buffer %6.1f us\n", nm[v], K, sum / R, best, sum / R / K); }
}}
