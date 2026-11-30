// Leak probe for Metal 200 twins: creates and releases Managed 4K float buffers (and textures over them) in steps, printing free VRAM after each step.
// Build as "Adobe Premiere Pro 2026" (twins are only on for Adobe apps).
#import <Metal/Metal.h>
#import <Foundation/Foundation.h>
#include <stdlib.h>
static void vram(const char *what) { printf("%-46s ", what); fflush(stdout); system("$HOME/rdna4-build/lol-test/vram/Resolve | sed -E 's/ \\| cap.*//'"); }
int main(int argc, char **argv) {
    @autoreleasepool {
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); id<MTLCommandQueue> q = [dev newCommandQueue];
        const NSUInteger W = 3840, H = 2160, len = W * H * 16; const int N = argc > 1 ? atoi(argv[1]) : 12;
        printf("device %s\n", dev.name.UTF8String); vram("start");
        for (int mode = 0; mode < 5; mode++) {
            @autoreleasepool {
                NSMutableArray *keep = [NSMutableArray array];
                for (int i = 0; i < N; i++) {
                    id<MTLBuffer> b = [dev newBufferWithLength:len options:MTLResourceStorageModeManaged];
                    if (!b) { printf("buffer %d nil\n", i); break; }
                    [keep addObject:b];
                    if (mode >= 1) { memset(b.contents, 1, 4096); [b didModifyRange:NSMakeRange(0, len)]; }
                    id<MTLTexture> t = nil;
                    if (mode >= 2) {
                        MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float width:W height:H mipmapped:NO];
                        d.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; d.storageMode = MTLStorageModeManaged;
                        t = [b newTextureWithDescriptor:d offset:0 bytesPerRow:W * 16];
                        if (!t) { printf("texture %d nil\n", i); } else [keep addObject:t];
                    }
                    if (mode >= 3 && t) {   // a blit that writes the texture, then synchronize
                        id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder];
                        if (i > 0) { id<MTLTexture> prev = keep[keep.count - 3]; if ([prev conformsToProtocol:@protocol(MTLTexture)]) [e copyFromTexture:prev sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0) sourceSize:MTLSizeMake(W,H,1) toTexture:t destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)]; }
                        if (mode >= 4) [e synchronizeResource:t];
                        [e endEncoding]; [cb commit]; [cb waitUntilCompleted];
                    }
                }
                char w[80]; snprintf(w, sizeof w, "mode %d: %d live", mode, N); vram(w);
            }
            usleep(1500000);
            char w[80]; snprintf(w, sizeof w, "mode %d: released + 1.5 s", mode); vram(w);
        }
        sleep(7); vram("end + 7 s");
    }
    return 0;
}
