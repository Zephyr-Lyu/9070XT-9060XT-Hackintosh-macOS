// ca.m: what a game does with its drawable. CAMetalLayer (BGRA8Unorm_sRGB, framebufferOnly NO) -> nextDrawable -> render a clear colour
// (A) straight into the drawable texture, (B) into a BGRA8Unorm VIEW of it (Feral's Rise of the Tomb Raider) -> commit -> read the IOSurface.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#import <IOSurface/IOSurface.h>
static void peek(const char *what, IOSurfaceRef s) {
    if (!s) { printf("   %s: NO IOSurface\n", what); return; }
    IOSurfaceLock(s, kIOSurfaceLockReadOnly, NULL);
    const uint8_t *p = IOSurfaceGetBaseAddress(s); size_t bpr = IOSurfaceGetBytesPerRow(s), w = IOSurfaceGetWidth(s), h = IOSurfaceGetHeight(s);
    const uint8_t *m = p + bpr * (h / 2) + 4 * (w / 2);
    printf("   %s: surface id %u %zux%zu, pixel(0,0) BGRA %02x %02x %02x %02x, centre %02x %02x %02x %02x\n", what, IOSurfaceGetID(s), w, h, p[0], p[1], p[2], p[3], m[0], m[1], m[2], m[3]);
    IOSurfaceUnlock(s, kIOSurfaceLockReadOnly, NULL);
}
static void pass(id<MTLCommandQueue> q, id<MTLTexture> target, MTLClearColor c, const char *what, id<MTLTexture> root) {
    if (!target) { printf("%s: target is NIL\n", what); return; }
    MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = target; rp.colorAttachments[0].loadAction = MTLLoadActionClear; rp.colorAttachments[0].storeAction = MTLStoreActionStore; rp.colorAttachments[0].clearColor = c;
    id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp]; [e endEncoding];
    [cb commit]; [cb waitUntilCompleted];
    printf("%s: command buffer status %lu error %s\n", what, (unsigned long)cb.status, cb.error ? cb.error.localizedDescription.UTF8String : "none");
    peek("after", root.iosurface);
}
int main(int argc, char **argv) { @autoreleasepool {
    const BOOL srgb = !(argc > 1 && !strcmp(argv[1], "unorm"));
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); if (!dev) return 1;
    id<MTLCommandQueue> q = [dev newCommandQueue];
    CAMetalLayer *layer = [CAMetalLayer layer]; layer.device = dev; layer.pixelFormat = srgb ? MTLPixelFormatBGRA8Unorm_sRGB : MTLPixelFormatBGRA8Unorm; layer.framebufferOnly = NO; layer.drawableSize = CGSizeMake(getenv("W") ? atoi(getenv("W")) : 640, getenv("H") ? atoi(getenv("H")) : 360);
    for (int round = 0; round < 2; round++) {
        id<CAMetalDrawable> d = [layer nextDrawable]; if (!d) { printf("nextDrawable: NIL\n"); return 1; }
        id<MTLTexture> t = d.texture;
        printf("drawable %d: texture %s pf %lu usage 0x%lx %lux%lu framebufferOnly %d iosurface %s\n", round, object_getClassName(t), (unsigned long)t.pixelFormat, (unsigned long)t.usage, (unsigned long)t.width, (unsigned long)t.height, (int)t.isFramebufferOnly, t.iosurface ? "yes" : "NO");
        peek("before", t.iosurface);
        if (round == 0) pass(q, t, MTLClearColorMake(1, 0, 0, 1), "A direct, clear RED", t);
        else {
            id<MTLTexture> v = [t newTextureViewWithPixelFormat:(srgb ? MTLPixelFormatBGRA8Unorm : MTLPixelFormatBGRA8Unorm_sRGB)];
            printf("view: %s pf %lu parent %s\n", v ? object_getClassName(v) : "NIL", v ? (unsigned long)v.pixelFormat : 0ul, v.parentTexture == t ? "= drawable texture" : "other");
            pass(q, v, MTLClearColorMake(0, 1, 0, 1), "B through the view, clear GREEN", t);
        }
        [d present];
    }
} return 0; }
