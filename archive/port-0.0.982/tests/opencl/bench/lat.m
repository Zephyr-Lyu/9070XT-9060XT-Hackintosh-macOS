// lat.m: Metal submit -> completion latency of a tiny compute command buffer. Modes: waitUntilCompleted; completion handler + semaphore
// (what Apple's OpenCL does); commit only, back to back (throughput). Binary must be named Resolve.
#import <Metal/Metal.h>
#include <mach/mach_time.h>
static double now_us(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e3; }
int main(int argc, char **argv) { @autoreleasepool { int only = argc > 1 ? atoi(argv[1]) : -1; int nn = argc > 2 ? atoi(argv[2]) : 2000;
    id<MTLDevice> d = MTLCreateSystemDefaultDevice(); id<MTLCommandQueue> q = [d newCommandQueue];
    NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\nkernel void k(device float *a [[buffer(0)]], uint i [[thread_position_in_grid]]) { a[i] += 1.0f; }\n";
    NSError *e = nil; id<MTLLibrary> lib = [d newLibraryWithSource:src options:nil error:&e]; id<MTLComputePipelineState> p = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:@"k"] error:&e];
    id<MTLBuffer> b = [d newBufferWithLength:4096 * 4 options:MTLResourceStorageModePrivate];
    void (^enc)(id<MTLCommandBuffer>) = ^(id<MTLCommandBuffer> cb) { id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder]; [ce setComputePipelineState:p]; [ce setBuffer:b offset:0 atIndex:0]; [ce dispatchThreads:MTLSizeMake(4096, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; [ce endEncoding]; };
    for (int mode = 0; mode < 5; mode++) { if (only >= 0 && mode != only) continue;
        int n = nn; dispatch_semaphore_t s = dispatch_semaphore_create(0); double t0 = 0;
        for (int i = -50; i < n; i++) {
            if (i == 0) t0 = now_us();
            id<MTLCommandBuffer> cb = [q commandBuffer];
            if (mode == 3) {} else if (mode == 4) { id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder]; [be fillBuffer:b range:NSMakeRange(0, 4096) value:1]; [be endEncoding]; } else enc(cb);
            if (mode == 1) [cb addCompletedHandler:^(id<MTLCommandBuffer> c) { (void)c; dispatch_semaphore_signal(s); }];
            [cb commit];
            if (mode == 0 || mode >= 3) [cb waitUntilCompleted];
            else if (mode == 1) dispatch_semaphore_wait(s, DISPATCH_TIME_FOREVER);
            else if (i == n - 1) [cb waitUntilCompleted];
        }
        printf("%s: %.1f us per command buffer\n", mode == 0 ? "commit + waitUntilCompleted" : mode == 1 ? "commit + completion handler + semaphore" : mode == 2 ? "commit back to back" : mode == 3 ? "EMPTY cb + waitUntilCompleted" : "blit fill cb + waitUntilCompleted", (now_us() - t0) / n);
    }
} return 0; }
