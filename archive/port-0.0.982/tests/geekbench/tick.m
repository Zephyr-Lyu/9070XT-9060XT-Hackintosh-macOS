// Is an idle queue's doorbell served on a periodic tick? After a tiny job completes, spin d microseconds, then submit the next tiny job
// and measure commit -> completed. A periodic tick of T us shows as a sawtooth of period T in latency(d); a fixed wake cost is flat.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <mach/mach_time.h>
static double now_us(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e3; }
static int cmp(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
int main(void) { @autoreleasepool {
  id<MTLDevice> D = MTLCreateSystemDefaultDevice(); id<MTLCommandQueue> Q = [D newCommandQueue]; NSError *e = nil;
  id<MTLLibrary> l = [D newLibraryWithSource:@"#include <metal_stdlib>\nusing namespace metal;\nkernel void tiny(device uint *o [[buffer(0)]], uint i [[thread_position_in_grid]]) { o[i] = i; }\n" options:nil error:&e];
  id<MTLComputePipelineState> pt = [D newComputePipelineStateWithFunction:[l newFunctionWithName:@"tiny"] error:&e]; id<MTLBuffer> b = [D newBufferWithLength:65536 options:MTLResourceStorageModePrivate];
  enum { R = 300 }; static double v[R];
  for (int d = 0; d <= 160; d += 8) {
    for (int r = 0; r < R; r++) { @autoreleasepool {
      id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder]; [ce setComputePipelineState:pt]; [ce setBuffer:b offset:0 atIndex:0];
      [ce dispatchThreads:MTLSizeMake(1024, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; [ce endEncoding];
      double s = now_us(); while (now_us() - s < d) { }            // idle gap of d us after the previous completion
      double t0 = now_us(); [cb commit]; [cb waitUntilCompleted]; v[r] = now_us() - t0; } }
    qsort(v, R, 8, cmp); int bar = (int)(v[R/2] / 2);
    printf("gap %3d us: commit->completed median %6.1f  p10 %6.1f  p90 %6.1f  %.*s\n", d, v[R/2], v[R/10], v[R*9/10], bar, "##################################################################################");
  }
}}
