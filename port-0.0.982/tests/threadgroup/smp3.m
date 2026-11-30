#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
static NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\n"
 "constexpr sampler ps(coord::pixel, filter::nearest, address::clamp_to_edge);\n"
 "kernel void kp(texture2d<float, access::sample> src [[texture(0)]], texture2d<float, access::write> dst [[texture(1)]], uint2 gp [[thread_position_in_grid]]) {\n"
 "  dst.write(src.sample(ps, float2(gp) + 0.5), gp);\n"
 "}\n"
 "kernel void kr(texture2d<float, access::read> src [[texture(0)]], texture2d<float, access::write> dst [[texture(1)]], uint2 gp [[thread_position_in_grid]]) {\n"
 "  dst.write(src.read(gp), gp);\n"
 "}\n";
int main(void) { @autoreleasepool {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); NSError *e = nil;
    id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&e]; if (!lib) { printf("library: %s\n", e.description.UTF8String); return 1; }
    const int W = 256;
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:W mipmapped:NO];
    td.usage = MTLTextureUsageShaderRead; id<MTLTexture> s = [dev newTextureWithDescriptor:td];
    uint32_t *px = malloc(W * W * 4); for (int y = 0; y < W; y++) for (int x = 0; x < W; x++) px[y * W + x] = 0xff000000u | (uint32_t)x | ((uint32_t)y << 8);
    [s replaceRegion:MTLRegionMake2D(0, 0, W, W) mipmapLevel:0 withBytes:px bytesPerRow:W * 4];
    MTLTextureDescriptor *od = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:W mipmapped:NO]; od.usage = MTLTextureUsageShaderWrite | MTLTextureUsageShaderRead;
    for (NSString *name in @[ @"kr", @"kp" ]) {
        id<MTLComputePipelineState> p = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:name] error:&e];
        id<MTLTexture> dst = [dev newTextureWithDescriptor:od];
        id<MTLCommandQueue> q = [dev newCommandQueue]; id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
        [ce setComputePipelineState:p]; [ce setTexture:s atIndex:0]; [ce setTexture:dst atIndex:1];
        [ce dispatchThreadgroups:MTLSizeMake(W / 16, W / 16, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)]; [ce endEncoding]; [cb commit]; [cb waitUntilCompleted];
        [dst getBytes:px bytesPerRow:W * 4 fromRegion:MTLRegionMake2D(0, 0, W, W) mipmapLevel:0];
        printf("%s:", name.UTF8String); int xs[] = {0, 1, 2, 10, 100, 200, 255}; for (int i = 0; i < 7; i++) { uint32_t v = px[50 * W + xs[i]]; printf(" (%d,50)->(%u,%u)", xs[i], v & 255, (v >> 8) & 255); } printf("\n");
    }
} return 0; }
