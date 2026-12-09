// smp.m: compute-kernel texture sampling (Metal: LOD 0 in a kernel) from a texture WITH mipmaps whose small levels hold a different colour.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
static NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\n"
 "kernel void k(texture2d<float, access::sample> src [[texture(0)]], texture2d<float, access::write> dst [[texture(1)]], sampler s [[sampler(0)]], uint2 gp [[thread_position_in_grid]]) {\n"
 "  float2 uv = (float2(gp) + 0.5) / float2(dst.get_width(), dst.get_height());\n"
 "  dst.write(src.sample(s, uv), gp);\n"
 "}\n"
 "constexpr sampler ps(coord::pixel, filter::linear, address::clamp_to_edge);\n"
 "kernel void kp(texture2d<float, access::sample> src [[texture(0)]], texture2d<float, access::write> dst [[texture(1)]], uint2 gp [[thread_position_in_grid]]) {\n"
 "  dst.write(src.sample(ps, float2(gp) + 0.5), gp);\n"
 "}\n";
int main(void) { @autoreleasepool {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); NSError *e = nil;
    id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&e]; if (!lib) { printf("library: %s\n", e.description.UTF8String); return 1; }
    const int W = 256;
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:W mipmapped:YES];
    td.usage = MTLTextureUsageShaderRead; id<MTLTexture> src = [dev newTextureWithDescriptor:td];
    for (NSUInteger l = 0; l < src.mipmapLevelCount; l++) { NSUInteger w = MAX(1, W >> l); uint32_t *px = malloc(w * w * 4);
        for (NSUInteger i = 0; i < w * w; i++) px[i] = l == 0 ? (((i % w) < w / 2) ? 0xff0000ffu : 0xff00ff00u) : 0xffff0000u;   // level 0: left red / right green; others blue
        [src replaceRegion:MTLRegionMake2D(0, 0, w, w) mipmapLevel:l withBytes:px bytesPerRow:w * 4]; free(px); }
    MTLTextureDescriptor *od = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:W mipmapped:NO]; od.usage = MTLTextureUsageShaderWrite | MTLTextureUsageShaderRead;
    MTLSamplerDescriptor *sd = [MTLSamplerDescriptor new]; sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterLinear; sd.mipFilter = MTLSamplerMipFilterLinear; id<MTLSamplerState> ss = [dev newSamplerStateWithDescriptor:sd];
    int fails = 0;
    for (NSString *name in @[ @"k", @"kp" ]) {
        id<MTLComputePipelineState> p = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:name] error:&e]; if (!p) { printf("%s pipeline NIL\n", name.UTF8String); return 2; }
        id<MTLTexture> dst = [dev newTextureWithDescriptor:od];
        id<MTLCommandQueue> q = [dev newCommandQueue]; id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
        [ce setComputePipelineState:p]; [ce setTexture:src atIndex:0]; [ce setTexture:dst atIndex:1]; [ce setSamplerState:ss atIndex:0];
        [ce dispatchThreadgroups:MTLSizeMake(W / 16, W / 16, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)]; [ce endEncoding]; [cb commit]; [cb waitUntilCompleted];
        uint32_t px[4]; [dst getBytes:&px[0] bytesPerRow:W * 4 fromRegion:MTLRegionMake2D(10, 10, 1, 1) mipmapLevel:0]; [dst getBytes:&px[1] bytesPerRow:W * 4 fromRegion:MTLRegionMake2D(W - 10, 10, 1, 1) mipmapLevel:0];
        const int ok = px[0] == 0xff0000ffu && px[1] == 0xff00ff00u; fails += !ok;
        printf("%s: left %08x right %08x -> %s\n", name.UTF8String, px[0], px[1], ok ? "PASS (level 0)" : "FAIL (want ff0000ff / ff00ff00; ffff0000 = a smaller mip)");
    }
    return fails;
} }
