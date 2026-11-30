// Is the fixed ~40 us per submission the wake-up of an idle queue, or work the GPU does for every submission (preamble)?
// A = a long job (~LONG kernel), B = a tiny job, sent as two SEPARATE submissions (waitUntilScheduled after each commit).
//   busy:  B is submitted while A still runs  -> time from A's completion to B's completion = what B costs on an already busy queue
//   idle:  B is submitted after A has completed -> B's whole round trip on an idle queue
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <mach/mach_time.h>
static double now_us(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e3; }
static int cmp(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
int main(void) { @autoreleasepool {
  id<MTLDevice> D = MTLCreateSystemDefaultDevice(); id<MTLCommandQueue> Q = [D newCommandQueue]; NSError *e = nil;
  id<MTLLibrary> l = [D newLibraryWithSource:@"#include <metal_stdlib>\nusing namespace metal;\n"
    "kernel void tiny(device uint *o [[buffer(0)]], uint i [[thread_position_in_grid]]) { o[i] = i; }\n"
    "kernel void heavy(device uint *o [[buffer(0)]], constant uint &n [[buffer(1)]], uint i [[thread_position_in_grid]]) { uint x = i; for (uint k = 0; k < n; k++) x = x * 1664525u + 1013904223u; o[i] = x; }\n" options:nil error:&e];
  id<MTLComputePipelineState> pt = [D newComputePipelineStateWithFunction:[l newFunctionWithName:@"tiny"] error:&e], ph = [D newComputePipelineStateWithFunction:[l newFunctionWithName:@"heavy"] error:&e];
  id<MTLBuffer> b = [D newBufferWithLength:1 << 22 options:MTLResourceStorageModePrivate]; uint32_t n = getenv("LOOPS") ? atoi(getenv("LOOPS")) : 20000;
  id<MTLCommandBuffer> (^mk)(BOOL) = ^(BOOL heavy) { id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
    [ce setComputePipelineState:heavy ? ph : pt]; [ce setBuffer:b offset:0 atIndex:0]; if (heavy) [ce setBytes:&n length:4 atIndex:1];
    [ce dispatchThreads:MTLSizeMake(heavy ? 65536 : 1024, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; [ce endEncoding]; return cb; };
  enum { R = 300 }; static double dA[R], dBusy[R], dIdle[R], dAlone[R];
  for (int r = 0; r < R; r++) { @autoreleasepool {
    __block double ta = 0, tb = 0; id<MTLCommandBuffer> A = mk(YES), B = mk(NO);
    [A addCompletedHandler:^(id<MTLCommandBuffer> x) { (void)x; ta = now_us(); }]; [B addCompletedHandler:^(id<MTLCommandBuffer> x) { (void)x; tb = now_us(); }];
    double t0 = now_us(); [A commit]; [A waitUntilScheduled]; [B commit]; [B waitUntilScheduled]; [B waitUntilCompleted];
    dA[r] = ta - t0; dBusy[r] = tb - ta;
    id<MTLCommandBuffer> C = mk(NO); __block double tc = 0; [C addCompletedHandler:^(id<MTLCommandBuffer> x) { (void)x; tc = now_us(); }];
    double t1 = now_us(); [C commit]; [C waitUntilScheduled]; [C waitUntilCompleted]; dIdle[r] = tc - t1;
    id<MTLCommandBuffer> E = mk(NO); __block double te = 0; [E addCompletedHandler:^(id<MTLCommandBuffer> x) { (void)x; te = now_us(); }];
    double t2 = now_us(); [E commit]; [E waitUntilCompleted]; dAlone[r] = te - t2; } }
  qsort(dA, R, 8, cmp); qsort(dBusy, R, 8, cmp); qsort(dIdle, R, 8, cmp); qsort(dAlone, R, 8, cmp);
  printf("long job A, commit -> completed:                     median %7.1f us (p10 %6.1f)\n", dA[R/2], dA[R/10]);
  printf("tiny B on a BUSY queue, A completed -> B completed:  median %7.1f us (p10 %6.1f, p90 %6.1f)\n", dBusy[R/2], dBusy[R/10], dBusy[R*9/10]);
  printf("tiny C on an IDLE queue, commit -> completed:        median %7.1f us (p10 %6.1f, p90 %6.1f)\n", dIdle[R/2], dIdle[R/10], dIdle[R*9/10]);
  printf("tiny E on an IDLE queue (no waitUntilScheduled):     median %7.1f us (p10 %6.1f, p90 %6.1f)\n", dAlone[R/2], dAlone[R/10], dAlone[R*9/10]);
}}
