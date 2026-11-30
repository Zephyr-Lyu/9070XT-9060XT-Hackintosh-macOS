// Stress probe: imitates Premiere's export loop to look for a video-memory leak. Several threads; each iteration creates a texture over a pooled Managed
// 4K float buffer, writes it on the GPU (compute), synchronizes it, commits, and releases the texture at once (before the command buffer completes).
// Build as "Adobe Premiere Pro 2026". Usage: <threads> <iterations per thread> <buffers per thread>
#import <Metal/Metal.h>
#import <Foundation/Foundation.h>
#include <stdlib.h>
#include <pthread.h>
static void vram(const char *what) { printf("%-40s ", what); fflush(stdout); system("$HOME/rdna4-build/lol-test/vram/Resolve | sed -E 's/ \\| cap.*//'"); }
static NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\n"
 "kernel void k(texture2d<float, access::read> a [[texture(0)]], texture2d<float, access::write> o [[texture(1)]], uint2 g [[thread_position_in_grid]]) {"
 " if (g.x >= o.get_width() || g.y >= o.get_height()) return; o.write(a.read(g) + float4(0.001), g); }";
int main(int argc, char **argv) {
    @autoreleasepool {
        const int T = argc > 1 ? atoi(argv[1]) : 4, IT = argc > 2 ? atoi(argv[2]) : 200, NB = argc > 3 ? atoi(argv[3]) : 2;
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); id<MTLCommandQueue> q = [dev newCommandQueue]; NSError *e = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&e]; if (!lib) { printf("lib: %s\n", e.description.UTF8String); return 1; }
        id<MTLComputePipelineState> pso = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"k"] error:&e]; if (!pso) { printf("pso: %s\n", e.description.UTF8String); return 1; }
        const NSUInteger W = 3840, H = 2160, len = W * H * 16;
        vram("start");
        dispatch_group_t g = dispatch_group_create(); __block _Atomic long nilTex = 0, nilBuf = 0;
        for (int t = 0; t < T; t++) dispatch_group_async(g, dispatch_get_global_queue(0, 0), ^{
            NSMutableArray *bufs = [NSMutableArray array];
            for (int i = 0; i < NB; i++) { id<MTLBuffer> b = [dev newBufferWithLength:len options:MTLResourceStorageModeManaged]; if (b) [bufs addObject:b]; else nilBuf++; }
            if (bufs.count < 2) return;
            MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float width:W height:H mipmapped:NO];
            d.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; d.storageMode = MTLStorageModeManaged;
            for (int i = 0; i < IT; i++) @autoreleasepool {
                id<MTLBuffer> sb = bufs[i % bufs.count], db = bufs[(i + 1) % bufs.count];
                id<MTLTexture> st = [sb newTextureWithDescriptor:d offset:0 bytesPerRow:W * 16], dt = [db newTextureWithDescriptor:d offset:0 bytesPerRow:W * 16];
                if (!st || !dt) { nilTex++; continue; }
                id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> c = [cb computeCommandEncoder];
                [c setComputePipelineState:pso]; [c setTexture:st atIndex:0]; [c setTexture:dt atIndex:1];
                [c dispatchThreadgroups:MTLSizeMake((W + 15) / 16, (H + 15) / 16, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)]; [c endEncoding];
                if (i % 3 == 0) { id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder]; [be synchronizeResource:dt]; [be endEncoding]; }
                [cb commit];
                if (i % 16 == 15) [cb waitUntilCompleted];
            }
            id<MTLCommandBuffer> cb = [q commandBuffer]; [cb commit]; [cb waitUntilCompleted];
        });
        dispatch_group_wait(g, DISPATCH_TIME_FOREVER);
        printf("nil textures %ld, nil buffers %ld\n", (long)nilTex, (long)nilBuf);
        vram("threads done (buffers released)"); sleep(3); vram("+3 s"); sleep(6); vram("+9 s");
        printf("currentAllocatedSize %lu MiB\n", (unsigned long)(dev.currentAllocatedSize >> 20));
    }
    return 0;
}
