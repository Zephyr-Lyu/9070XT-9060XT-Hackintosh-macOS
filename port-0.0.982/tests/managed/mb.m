// mb.m: where the time goes when a compute kernel reads a 4K RGBA32Float texture and writes bytes to a buffer (Premiere's
// PixelFormatConvert_BGRA_4444_32f_To_YUV_420 during export). Variants: texture = buffer-backed (linear, Managed buffer) or plain private;
// output buffer = Managed (system memory) or Private. Wall time per command buffer (commit + waitUntilCompleted), average of N.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <mach/mach_time.h>
static NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\n"
 "kernel void wr(texture2d<float, access::write> t [[texture(0)]], uint2 g [[thread_position_in_grid]]) {\n"
 "  if (g.x >= t.get_width() || g.y >= t.get_height()) return; t.write(float4(float(g.x & 255) / 255.0, float(g.y & 255) / 255.0, 0.5, 1.0), g); }\n"
 "kernel void r2b(texture2d<float, access::read> t [[texture(0)]], device uchar *out [[buffer(0)]], uint2 g [[thread_position_in_grid]]) {\n"
 "  uint w = t.get_width(), h = t.get_height(); if (g.x >= w || g.y >= h) return;\n"
 "  float4 c = t.read(g); out[g.y * w + g.x] = uchar(clamp(c.r * 0.2126 + c.g * 0.7152 + c.b * 0.0722, 0.0, 1.0) * 255.0);\n"
 "  if (((g.x | g.y) & 1) == 0) { uint o = w * h + (g.y / 2) * w + g.x; out[o] = uchar(c.b * 255.0); out[o + 1] = uchar(c.r * 255.0); } }\n";
static double now_ms(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e6; }
int main(int argc, char **argv) { @autoreleasepool {
    const int N = argc > 1 ? atoi(argv[1]) : 20; const NSUInteger W = 3840, H = 2160;
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); NSError *e = nil;
    id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&e]; if (!lib) { printf("library: %s\n", e.description.UTF8String); return 1; }
    id<MTLComputePipelineState> pw = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"wr"] error:&e], pr = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"r2b"] error:&e];
    if (!pw || !pr) { printf("pipeline NIL\n"); return 2; }
    id<MTLCommandQueue> q = [dev newCommandQueue];
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float width:W height:H mipmapped:NO];
    td.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; td.storageMode = MTLStorageModeManaged;
    id<MTLBuffer> back = [dev newBufferWithLength:W * H * 16 options:MTLResourceStorageModeManaged];
    id<MTLTexture> tlin = [back newTextureWithDescriptor:td offset:0 bytesPerRow:W * 16];
    td.storageMode = MTLStorageModePrivate; id<MTLTexture> tprv = [dev newTextureWithDescriptor:td];
    id<MTLBuffer> omg = [dev newBufferWithLength:W * H * 3 / 2 options:MTLResourceStorageModeManaged], opr = [dev newBufferWithLength:W * H * 3 / 2 options:MTLResourceStorageModePrivate];
    printf("linear texture %s, private texture %s\n", tlin ? "ok" : "NIL", tprv ? "ok" : "NIL");
    double (^run)(id<MTLComputePipelineState>, id<MTLTexture>, id<MTLBuffer>, BOOL) = ^double(id<MTLComputePipelineState> p, id<MTLTexture> t, id<MTLBuffer> o, BOOL sync) {
        double t0 = now_ms();
        for (int i = 0; i < N; i++) { id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
            [ce setComputePipelineState:p]; [ce setTexture:t atIndex:0]; if (o) [ce setBuffer:o offset:0 atIndex:0];
            [ce dispatchThreadgroups:MTLSizeMake(W / 16, H / 16, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)]; [ce endEncoding];
            if (sync && o) { id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder]; [b synchronizeResource:o]; [b endEncoding]; }
            [cb commit]; [cb waitUntilCompleted]; if (cb.status != MTLCommandBufferStatusCompleted) { printf("cb error %s\n", cb.error.description.UTF8String); return -1; } }
        return (now_ms() - t0) / N; };
    for (id<MTLTexture> t in @[ tprv, tlin ]) { if (!t) continue; (void)run(pw, t, nil, NO); }   // warm up + contents
    printf("write texture: private %.2f ms, linear(Managed buffer) %.2f ms\n", run(pw, tprv, nil, NO), tlin ? run(pw, tlin, nil, NO) : -1);
    printf("read private texture -> Private buffer: %.2f ms\n", run(pr, tprv, opr, NO));
    printf("read private texture -> Managed buffer: %.2f ms (+synchronizeResource: %.2f ms)\n", run(pr, tprv, omg, NO), run(pr, tprv, omg, YES));
    if (tlin) { printf("read linear  texture -> Private buffer: %.2f ms\n", run(pr, tlin, opr, NO));
                printf("read linear  texture -> Managed buffer: %.2f ms\n", run(pr, tlin, omg, NO)); }
    const uint8_t *o = omg.contents; printf("check: out[100*W+77] = %u (want %u)\n", o[100 * W + 77], (unsigned)((77 / 255.0 * 0.2126 + 100 / 255.0 * 0.7152 + 0.5 * 0.0722) * 255.0));
} return 0; }
