// steps.m: where an empty / tiny command buffer's round trip goes: commandBuffer, encode, commit, commit -> completed handler,
// handler -> waitUntilCompleted returns. Binary must be named Resolve.  usage: Resolve [n] [compute 0/1]
#import <Metal/Metal.h>
#include <mach/mach_time.h>
#include <stdatomic.h>
static double now_us(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e3; }
int main(int argc, char **argv) { @autoreleasepool {
    int n = argc > 1 ? atoi(argv[1]) : 5000, comp = argc > 2 ? atoi(argv[2]) : 1;
    id<MTLDevice> d = MTLCreateSystemDefaultDevice(); id<MTLCommandQueue> q = [d newCommandQueue];
    NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\nkernel void k(device float *a [[buffer(0)]], uint i [[thread_position_in_grid]]) { a[i] += 1.0f; }\n";
    NSError *e = nil; id<MTLLibrary> lib = [d newLibraryWithSource:src options:nil error:&e]; id<MTLComputePipelineState> p = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:@"k"] error:&e];
    id<MTLBuffer> b = [d newBufferWithLength:4096 * 4 options:MTLResourceStorageModePrivate];
    double sCreate = 0, sEnc = 0, sCommit = 0, sToHandler = 0, sToReturn = 0, sTot = 0; __block double tHandler = 0;
    for (int i = -100; i < n; i++) @autoreleasepool {
        double t0 = now_us(); id<MTLCommandBuffer> cb = [q commandBuffer]; double t1 = now_us();
        if (comp) { id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder]; [ce setComputePipelineState:p]; [ce setBuffer:b offset:0 atIndex:0]; [ce dispatchThreads:MTLSizeMake(4096, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; [ce endEncoding]; }
        [cb addCompletedHandler:^(id<MTLCommandBuffer> c) { (void)c; tHandler = now_us(); }];
        double t2 = now_us(); [cb commit]; double t3 = now_us(); [cb waitUntilCompleted]; double t4 = now_us();
        if (i >= 0) { sCreate += t1 - t0; sEnc += t2 - t1; sCommit += t3 - t2; sToHandler += tHandler - t3; sToReturn += t4 - tHandler; sTot += t4 - t0; }
    }
    printf("%s: commandBuffer %.1f  encode %.1f  commit %.1f  commit->handler %.1f  handler->wait returns %.1f  total %.1f us\n", comp ? "compute" : "empty", sCreate / n, sEnc / n, sCommit / n, sToHandler / n, sToReturn / n, sTot / n);
} return 0; }
