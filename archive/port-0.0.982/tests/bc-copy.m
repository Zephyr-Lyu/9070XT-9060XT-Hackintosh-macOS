// bc.m: texture-to-texture copies between BC textures the way a streaming engine does them. Reports each command buffer's status.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
static id<MTLTexture> mk(id<MTLDevice> d, MTLPixelFormat pf, MTLTextureType tt, NSUInteger w, NSUInteger mips, NSUInteger arr) {
    MTLTextureDescriptor *td = [MTLTextureDescriptor new]; td.pixelFormat = pf; td.textureType = tt; td.width = td.height = w; td.mipmapLevelCount = mips; td.arrayLength = arr;
    td.usage = MTLTextureUsageShaderRead; td.storageMode = MTLStorageModePrivate; return [d newTextureWithDescriptor:td];
}
static void run(id<MTLCommandQueue> q, const char *what, id<MTLTexture> a, id<MTLTexture> b, NSUInteger ds) {
    if (!a || !b) { printf("%-58s: a texture is NIL (a %d b %d)\n", what, a != nil, b != nil); return; }
    id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder];
    [e copyFromTexture:a sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0) sourceSize:MTLSizeMake(a.width, a.height, 1) toTexture:b destinationSlice:ds destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
    [e endEncoding]; [cb commit]; [cb waitUntilCompleted];
    printf("%-58s: status %lu %s\n", what, (unsigned long)cb.status, cb.error ? cb.error.localizedDescription.UTF8String : "ok");
}
int main(void) { @autoreleasepool {
    id<MTLDevice> d = MTLCreateSystemDefaultDevice(); if (!d) return 1; id<MTLCommandQueue> q = [d newCommandQueue];
    run(q, "BC1 2D -> BC1 2D (same format)", mk(d, MTLPixelFormatBC1_RGBA, MTLTextureType2D, 256, 1, 1), mk(d, MTLPixelFormatBC1_RGBA, MTLTextureType2D, 256, 9, 1), 0);
    run(q, "BC1 2D -> BC1_sRGB 2D (sRGB twin)", mk(d, MTLPixelFormatBC1_RGBA, MTLTextureType2D, 256, 1, 1), mk(d, MTLPixelFormatBC1_RGBA_sRGB, MTLTextureType2D, 256, 9, 1), 0);
    run(q, "BC3_sRGB 2D -> BC3 2D", mk(d, MTLPixelFormatBC3_RGBA_sRGB, MTLTextureType2D, 256, 1, 1), mk(d, MTLPixelFormatBC3_RGBA, MTLTextureType2D, 256, 1, 1), 0);
    run(q, "BC1 2D -> BC1 2DArray slice 2", mk(d, MTLPixelFormatBC1_RGBA, MTLTextureType2D, 256, 1, 1), mk(d, MTLPixelFormatBC1_RGBA, MTLTextureType2DArray, 256, 1, 4), 2);
    run(q, "BC1 2D -> BC1 cube face 3", mk(d, MTLPixelFormatBC1_RGBA, MTLTextureType2D, 256, 1, 1), mk(d, MTLPixelFormatBC1_RGBA, MTLTextureTypeCube, 256, 1, 1), 3);
    run(q, "BC5 2D -> BC5 snorm 2D", mk(d, MTLPixelFormatBC5_RGUnorm, MTLTextureType2D, 256, 1, 1), mk(d, MTLPixelFormatBC5_RGSnorm, MTLTextureType2D, 256, 1, 1), 0);
    run(q, "BC7 2D -> BC7_sRGB 2D", mk(d, MTLPixelFormatBC7_RGBAUnorm, MTLTextureType2D, 256, 1, 1), mk(d, MTLPixelFormatBC7_RGBAUnorm_sRGB, MTLTextureType2D, 256, 1, 1), 0);
    { id<MTLTexture> a = mk(d, MTLPixelFormatBC3_RGBA, MTLTextureType2D, 256, 9, 1), b = mk(d, MTLPixelFormatBC3_RGBA_sRGB, MTLTextureType2D, 256, 9, 1);
      id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder]; [e copyFromTexture:a toTexture:b]; [e endEncoding]; [cb commit]; [cb waitUntilCompleted];
      printf("%-58s: status %lu %s\n", "BC3 -> BC3_sRGB whole texture (9 mips)", (unsigned long)cb.status, cb.error ? cb.error.localizedDescription.UTF8String : "ok"); }
    run(q, "BC1 2D -> BC3 2D (different class: must be skipped)", mk(d, MTLPixelFormatBC1_RGBA, MTLTextureType2D, 256, 1, 1), mk(d, MTLPixelFormatBC3_RGBA, MTLTextureType2D, 256, 1, 1), 0);
    run(q, "RGBA8 2D -> BC1 2D (not BC both: must be skipped)", mk(d, MTLPixelFormatRGBA8Unorm, MTLTextureType2D, 64, 1, 1), mk(d, MTLPixelFormatBC1_RGBA, MTLTextureType2D, 256, 1, 1), 0);
} return 0; }
