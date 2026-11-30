// Compile Geekbench's Path Tracer kernels (gbsrc/f05.metal) and print their names in order, so RADV_DEBUG=shaderstats output can be matched.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
int main(void) { @autoreleasepool {
  id<MTLDevice> D = MTLCreateSystemDefaultDevice(); NSError *e = nil;
  id<MTLLibrary> lib = [D newLibraryWithSource:[@"#include <metal_stdlib>\n" stringByAppendingString:[NSString stringWithContentsOfFile:@"../gbsrc/f05.metal" encoding:4 error:nil]] options:nil error:&e];
  if (!lib) { printf("lib: %s\n", e.description.UTF8String); return 1; }
  for (NSString *k in @[ @"generate_rays", @"trace_bvh", @"miss", @"hit_surface", @"trace_bvh_shadow", @"accumulate_direct_samples", @"resolve_radiance" ]) {
    id<MTLFunction> f = [lib newFunctionWithName:k]; if (!f) { printf("no %s\n", k.UTF8String); continue; }
    fprintf(stderr, "\n#### KERNEL %s\n", k.UTF8String);
    id p = [D newComputePipelineStateWithFunction:f error:&e]; fprintf(stderr, "#### END %s %s\n", k.UTF8String, p ? "ok" : e.description.UTF8String);
  }
}}
