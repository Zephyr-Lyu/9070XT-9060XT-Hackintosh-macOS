// Compile one kernel of a Geekbench source file and let RADV print what it built (RADV_DEBUG=shaders,shaderstats on stderr).
// usage: Resolve <file.metal> <kernel>
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
int main(int argc, char **argv) { @autoreleasepool {
  if (argc < 3) return 2;
  id<MTLDevice> D = MTLCreateSystemDefaultDevice(); NSError *e = nil;
  id<MTLLibrary> lib = [D newLibraryWithSource:[@"#include <metal_stdlib>\n" stringByAppendingString:[NSString stringWithContentsOfFile:@(argv[1]) encoding:4 error:nil]] options:nil error:&e];
  if (!lib) { printf("lib: %s\n", e.description.UTF8String); return 1; }
  id<MTLFunction> f = [lib newFunctionWithName:@(argv[2])]; if (!f) { printf("no kernel\n"); return 1; }
  fprintf(stderr, "\n#### KERNEL %s\n", argv[2]);
  id p = [D newComputePipelineStateWithFunction:f error:&e]; fprintf(stderr, "#### END %s\n", p ? "ok" : e.description.UTF8String);
}}
