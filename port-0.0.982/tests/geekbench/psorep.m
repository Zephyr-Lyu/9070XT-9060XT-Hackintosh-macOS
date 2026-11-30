// Repeated compute pipeline creation cost (Geekbench Photo Filter re-creates ~11 pipelines every iteration):
// same MTLFunction object, and a new MTLFunction from the same library each time; 2 kernels (small, larger).
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <mach/mach_time.h>
static double now_us(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e3; }
int main(void) { @autoreleasepool {
  id<MTLDevice> D = MTLCreateSystemDefaultDevice(); NSError *e = nil;
  id<MTLLibrary> lib = [D newLibraryWithSource:[@"#include <metal_stdlib>\n" stringByAppendingString:[NSString stringWithContentsOfFile:@"../gbsrc/part02.metal" encoding:4 error:nil]] options:nil error:&e];
  if (!lib) { printf("library: %s\n", e.description.UTF8String); return 1; }
  for (NSString *k in @[ @"find_min_and_max", @"pixel_filter", @"convolve_2d" ]) {
    id<MTLFunction> f = [lib newFunctionWithName:k]; if (!f) { printf("no %s\n", k.UTF8String); continue; }
    double t0 = now_us(); id p = [D newComputePipelineStateWithFunction:f error:&e]; double first = now_us() - t0;
    double same = 0, fresh = 0; const int N = 40;
    for (int i = 0; i < N; i++) { @autoreleasepool { t0 = now_us(); id q = [D newComputePipelineStateWithFunction:f error:&e]; same += now_us() - t0; (void)q; } }
    for (int i = 0; i < N; i++) { @autoreleasepool { id<MTLFunction> g = [lib newFunctionWithName:k]; t0 = now_us(); id q = [D newComputePipelineStateWithFunction:g error:&e]; fresh += now_us() - t0; (void)q; } }
    printf("%-18s first %7.0f us   same function %6.0f us   new function object %6.0f us  %s\n", k.UTF8String, first, same / N, fresh / N, p ? "" : "FAILED");
  }
}}
