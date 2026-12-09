// Wake penalty vs. idle gap, fine-grained. Tiny jobs are submitted at a fixed period P (commit + waitUntilScheduled, no completion wait);
// completion times come from the completed handlers. For each job: gap = its submit time - previous job's completion (negative = the
// queue was still busy), latency = its completion - max(its submit, previous completion). Jobs are binned by gap.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <mach/mach_time.h>
static double now_us(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e3; }
enum { N = 3000 }; static double ts[N], td[N];
int main(void) { @autoreleasepool {
  id<MTLDevice> D = MTLCreateSystemDefaultDevice(); id<MTLCommandQueue> Q = [D newCommandQueue]; NSError *e = nil;
  id<MTLLibrary> l = [D newLibraryWithSource:@"#include <metal_stdlib>\nusing namespace metal;\nkernel void tiny(device uint *o [[buffer(0)]], uint i [[thread_position_in_grid]]) { o[i] = i; }\n" options:nil error:&e];
  id<MTLComputePipelineState> pt = [D newComputePipelineStateWithFunction:[l newFunctionWithName:@"tiny"] error:&e]; id<MTLBuffer> b = [D newBufferWithLength:65536 options:MTLResourceStorageModePrivate];
  const double edges[] = { -1e9, -5, 0, 5, 10, 15, 20, 30, 40, 60, 80, 120, 200, 1e9 }; enum { NB = 13 }; static double sum[NB]; static int cnt[NB];
  for (int P = 20; P <= 260; P += 12) {
    id<MTLCommandBuffer> last = nil;
    for (int i = 0; i < N; i++) { @autoreleasepool { id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder]; [ce setComputePipelineState:pt]; [ce setBuffer:b offset:0 atIndex:0];
      [ce dispatchThreads:MTLSizeMake(1024, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; [ce endEncoding]; double *slot = &td[i]; [cb addCompletedHandler:^(id<MTLCommandBuffer> x) { (void)x; *slot = now_us(); }];
      double t0 = now_us(); [cb commit]; [cb waitUntilScheduled]; ts[i] = now_us(); last = cb; while (now_us() - t0 < P) { } } }
    [last waitUntilCompleted]; usleep(2000);
    for (int i = 1; i < N; i++) { double gap = ts[i] - td[i - 1], lat = td[i] - (gap > 0 ? ts[i] : td[i - 1]);
      for (int k = 0; k < NB; k++) if (gap >= edges[k] && gap < edges[k + 1]) { sum[k] += lat; cnt[k]++; break; } }
  }
  printf("idle gap before the job (us)   jobs   latency to completion (us)\n");
  for (int k = 0; k < NB; k++) if (cnt[k] > 20) printf("  %6.0f .. %-6.0f           %6d   %6.1f\n", edges[k] < -1e8 ? -999 : edges[k], edges[k + 1] > 1e8 ? 999 : edges[k + 1], cnt[k], sum[k] / cnt[k]);
}}
