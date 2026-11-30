// GPU clock ramp after idle: pressure_solver x50 per command buffer, 12 command buffers back to back, after 5 s idle; time of each.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <mach/mach_time.h>
static double now_ms(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e6; }
int main(void) { @autoreleasepool {
  id<MTLDevice> D = MTLCreateSystemDefaultDevice(); id<MTLCommandQueue> Q = [D newCommandQueue]; NSError *e = nil;
  id<MTLLibrary> lib = [D newLibraryWithSource:[@"#include <metal_stdlib>\n" stringByAppendingString:[NSString stringWithContentsOfFile:@"../gbsrc/f00.metal" encoding:4 error:nil]] options:nil error:&e];
  id<MTLComputePipelineState> ps = [D newComputePipelineStateWithFunction:[lib newFunctionWithName:@"pressure_solver"] error:&e];
  const int W = 1216, H = 896; id<MTLBuffer> a = [D newBufferWithLength:W*H*4 options:MTLResourceStorageModePrivate], b = [D newBufferWithLength:W*H*4 options:MTLResourceStorageModePrivate], c = [D newBufferWithLength:W*H*4 options:MTLResourceStorageModePrivate];
  for (int round = 0; round < 3; round++) {
    sleep(5); printf("after 5 s idle:");
    for (int k = 0; k < 12; k++) { id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder]; [ce setComputePipelineState:ps];
      for (int i = 0; i < 50; i++) { [ce setBuffer:a offset:0 atIndex:0]; [ce setBuffer:(i&1)?c:b offset:0 atIndex:1]; [ce setBuffer:(i&1)?b:c offset:0 atIndex:2]; [ce setBytes:&H length:4 atIndex:3]; [ce setBytes:&W length:4 atIndex:4];
        [ce dispatchThreadgroups:MTLSizeMake(5, 448, 1) threadsPerThreadgroup:MTLSizeMake(256, 2, 1)]; }
      [ce endEncoding]; double t0 = now_ms(); [cb commit]; [cb waitUntilCompleted]; printf(" %.2f", now_ms() - t0); }
    printf(" ms\n"); }
}}
