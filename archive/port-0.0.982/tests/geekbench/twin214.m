// Metal 214 check (run as "Resolve", not an Adobe name): a process that calls -didModifyRange: on a Managed buffer gets twins for its
// later Managed buffers >= 1 MiB. Prints: the pressure_solver speed on Managed buffers before and after the mark, and a correctness
// check of the Managed contract (CPU write + didModifyRange -> GPU kernel -> synchronizeResource -> CPU read) on both kinds of buffer.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <mach/mach_time.h>
static double now_ms(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e6; }
static id<MTLDevice> D; static id<MTLCommandQueue> Q; static id<MTLComputePipelineState> PS, KX;
static double speed(void) {
  const int W = 1216, H = 896, N = 1000; double t = 0;
  id<MTLBuffer> div = [D newBufferWithLength:W * H * 4 options:MTLResourceStorageModeManaged], p0 = [D newBufferWithLength:W * H * 4 options:MTLResourceStorageModeManaged], p1 = [D newBufferWithLength:W * H * 4 options:MTLResourceStorageModeManaged];
  for (int pass = 0; pass < 2; pass++) { id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder]; [ce setComputePipelineState:PS];
    for (int i = 0; i < N; i++) { [ce setBuffer:div offset:0 atIndex:0]; [ce setBuffer:(i & 1) ? p1 : p0 offset:0 atIndex:1]; [ce setBuffer:(i & 1) ? p0 : p1 offset:0 atIndex:2]; [ce setBytes:&H length:4 atIndex:3]; [ce setBytes:&W length:4 atIndex:4];
      [ce dispatchThreadgroups:MTLSizeMake((W + 255) / 256, (H + 1) / 2, 1) threadsPerThreadgroup:MTLSizeMake(256, 2, 1)]; }
    [ce endEncoding]; double t0 = now_ms(); [cb commit]; [cb waitUntilCompleted]; t = (now_ms() - t0) / N; }
  return t;
}
static int contract(const char *what) {
  const NSUInteger n = 1 << 20; id<MTLBuffer> in = [D newBufferWithLength:n * 4 options:MTLResourceStorageModeManaged], out = [D newBufferWithLength:n * 4 options:MTLResourceStorageModeManaged];
  for (int round = 0; round < 3; round++) {
    uint32_t *a = in.contents; for (NSUInteger i = 0; i < n; i++) a[i] = (uint32_t)(i * 7 + round); [in didModifyRange:NSMakeRange(0, n * 4)];
    id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder]; [ce setComputePipelineState:KX]; [ce setBuffer:in offset:0 atIndex:0]; [ce setBuffer:out offset:0 atIndex:1];
    [ce dispatchThreads:MTLSizeMake(n, 1, 1) threadsPerThreadgroup:MTLSizeMake(256, 1, 1)]; [ce endEncoding];
    id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder]; [be synchronizeResource:out]; [be endEncoding]; [cb commit]; [cb waitUntilCompleted];
    const uint32_t *o = out.contents; NSUInteger bad = 0; for (NSUInteger i = 0; i < n; i++) bad += o[i] != (uint32_t)(i * 7 + round) * 2 + 1;
    printf("%s contract round %d: %s (%lu of %lu wrong)\n", what, round, bad ? "FAIL" : "PASS", (unsigned long)bad, (unsigned long)n); if (bad) return 1; }
  return 0;
}
int main(void) { @autoreleasepool {
  D = MTLCreateSystemDefaultDevice(); Q = [D newCommandQueue]; NSError *e = nil;
  id<MTLLibrary> lib = [D newLibraryWithSource:[@"#include <metal_stdlib>\n" stringByAppendingString:[NSString stringWithContentsOfFile:@"../gbsrc/f00.metal" encoding:4 error:nil]] options:nil error:&e];
  PS = [D newComputePipelineStateWithFunction:[lib newFunctionWithName:@"pressure_solver"] error:&e];
  id<MTLLibrary> l2 = [D newLibraryWithSource:@"#include <metal_stdlib>\nusing namespace metal;\nkernel void kx(device const uint *a [[buffer(0)]], device uint *b [[buffer(1)]], uint i [[thread_position_in_grid]]) { b[i] = a[i] * 2 + 1; }" options:nil error:&e];
  KX = [D newComputePipelineStateWithFunction:[l2 newFunctionWithName:@"kx"] error:&e];
  if (!PS || !KX) { printf("FAIL pipelines: %s\n", e.description.UTF8String); return 1; }
  printf("before the mark: Managed pressure_solver %.3f ms per dispatch (no twin expected, ~0.44)\n", speed());
  int f = contract("before the mark (first didModifyRange marks the process)");
  printf("after the mark:  Managed pressure_solver %.3f ms per dispatch (Metal 214 twin expected, ~0.015)\n", speed());
  f |= contract("after the mark (twins)");
  printf("%s\n", f ? "FAIL twin214" : "PASS twin214"); return f;
}}
