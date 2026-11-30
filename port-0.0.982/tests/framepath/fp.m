// Premiere's per-frame Metal pattern during export (22 Nov 2026 sample): register a decoded 4K NV12 frame (12,550,144 bytes of the app's own
// memory) as a no-copy buffer, make a 4K RGBA32Float texture over a (reused) Managed buffer, run a compute pass that reads the one and writes
// the other, commit (3 frames in flight), release both. Prints frames/s and the CPU time of each step on the producing thread.
// Build as "Adobe Premiere Pro 2026" (the Adobe-only paths). usage: <frames>
#import <Metal/Metal.h>
#import <Foundation/Foundation.h>
#include <stdlib.h>
#include <mach/mach_time.h>
static double ms(uint64_t t) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)t * tb.numer / tb.denom / 1e6; }
int main(int argc, char **argv) {
    @autoreleasepool {
        const int N = argc > 1 ? atoi(argv[1]) : 300;
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); id<MTLCommandQueue> q = [dev newCommandQueue]; NSError *e = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:@"#include <metal_stdlib>\nusing namespace metal;\nkernel void k(device const uchar *y [[buffer(0)]], texture2d<float, access::write> o [[texture(0)]], uint2 g [[thread_position_in_grid]]) {"
            " if (g.x >= o.get_width() || g.y >= o.get_height()) return; float v = float(y[g.y * 3840 + g.x]) / 255.0; o.write(float4(v, v, v, 1), g); }" options:nil error:&e];
        id<MTLComputePipelineState> pso = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"k"] error:&e]; if (!pso) { printf("pso %s\n", e.description.UTF8String); return 1; }
        const NSUInteger W = 3840, H = 2160, nv12 = 12550144, tlen = W * H * 16;
        NSMutableArray *mb = [NSMutableArray array]; for (int i = 0; i < 4; i++) [mb addObject:[dev newBufferWithLength:tlen options:MTLResourceStorageModeManaged]];
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float width:W height:H mipmapped:NO];
        td.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; td.storageMode = MTLStorageModeManaged;
        dispatch_semaphore_t inflight = dispatch_semaphore_create(3);
        double tReg = 0, tTex = 0, tEnc = 0, tRel = 0; int fails = 0;
        const uint64_t t0 = mach_absolute_time();
        // Premiere's order: the frame's memory is registered first (prepare stage), filled by the decoder, and used on the GPU later:
        // frame i is registered while frame i - AHEAD is rendered ("ahead" argument, default 2; 0 = register and use at once).
        const int AHEAD = argc > 2 ? atoi(argv[2]) : 2; NSMutableArray *pend = [NSMutableArray array];
        for (int i = 0; i < N + AHEAD; i++) @autoreleasepool {
            if (i < N) {
                void *host = NULL; posix_memalign(&host, 16384, nv12);
                uint64_t a = mach_absolute_time();
                id<MTLBuffer> nb = [dev newBufferWithBytesNoCopy:host length:nv12 options:MTLResourceStorageModeShared deallocator:^(void *p, NSUInteger l) { (void)l; free(p); }];
                tReg += ms(mach_absolute_time() - a);
                if (!nb) { fails++; free(host); } else { memset(host, (i * 7) & 255, nv12); [pend addObject:nb]; }   // "decode": fill after registering
            }
            if (i < AHEAD || !pend.count) continue;
            dispatch_semaphore_wait(inflight, DISPATCH_TIME_FOREVER);
            id<MTLBuffer> b = pend[0]; [pend removeObjectAtIndex:0];
            uint64_t c = mach_absolute_time();
            id<MTLTexture> t = [mb[i % 4] newTextureWithDescriptor:td offset:0 bytesPerRow:W * 16];
            uint64_t d = mach_absolute_time(); tTex += ms(d - c);
            if (!t) { fails++; dispatch_semaphore_signal(inflight); continue; }
            id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
            [ce setComputePipelineState:pso]; [ce setBuffer:b offset:0 atIndex:0]; [ce setTexture:t atIndex:0];
            [ce dispatchThreads:MTLSizeMake(W, H, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)]; [ce endEncoding];
            [cb addCompletedHandler:^(id<MTLCommandBuffer> x) { (void)x; dispatch_semaphore_signal(inflight); }];
            [cb commit];
            uint64_t f = mach_absolute_time(); tEnc += ms(f - d);
            b = nil; t = nil; cb = nil; ce = nil;
        }
        for (int i = 0; i < 3; i++) dispatch_semaphore_wait(inflight, DISPATCH_TIME_FOREVER); for (int i = 0; i < 3; i++) dispatch_semaphore_signal(inflight);
        const double total = ms(mach_absolute_time() - t0);
        printf("%d frames in %.0f ms = %.0f frames/s; per frame: register %.2f ms, texture %.2f ms, encode+commit %.2f ms, failures %d\n", N, total, N * 1000.0 / total, tReg / N, tTex / N, tEnc / N, fails);
        (void)tRel; fflush(stdout);
    }
    return 0;
}
