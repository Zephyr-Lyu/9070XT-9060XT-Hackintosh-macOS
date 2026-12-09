// fill.m: raw GPU throughput on the card, in numbers that can be compared with what the hardware should do.
//   1. fill:    N full-screen triangles with a constant colour into a 3840x2160 RGBA8 target (no blending, no depth)  -> pixels / s
//   2. blend:   the same with alpha blending (reads the target)                                                     -> pixels / s
//   3. texture: N full-screen triangles sampling a 4K texture bilinearly                                             -> pixels / s
//   4. alu:     one full-screen triangle whose fragment shader runs K iterations of float arithmetic per pixel       -> iterations / s
//   5. compute: a kernel with K iterations per thread, 3840x2160 threads                                             -> iterations / s
// Every command buffer is sized to stay far below one second of GPU time (the kernel driver cancels a job after about 1.5 s).
// The binary must be named Resolve. Build: clang -fobjc-arc -O1 -framework Foundation -framework Metal -o Resolve fill.m
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
static NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\n"
 "struct V { float4 p [[position]]; float2 uv; };\n"
 "vertex V vs(uint vid [[vertex_id]]) { float2 q = float2((vid << 1) & 2, vid & 2); V o; o.p = float4(q * 2 - 1, 0, 1); o.uv = q; return o; }\n"
 "fragment float4 f_const(V i [[stage_in]]) { return float4(0.25, 0.5, 0.75, 0.5); }\n"
 "fragment float4 f_tex(V i [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.sample(s, i.uv * 0.999 + 0.0003); }\n"
 "fragment float4 f_alu(V i [[stage_in]], constant uint &k [[buffer(0)]]) { float a = i.uv.x, b = i.uv.y; for (uint n = 0; n < k; n++) { a = a * 1.0001 + b * 0.37; b = b * 0.9999 - a * 0.11; } return float4(a, b, 0, 1); }\n"
 "kernel void k_alu(uint2 g [[thread_position_in_grid]], constant uint &k [[buffer(0)]], texture2d<float, access::write> o [[texture(0)]]) {\n"
 "  float a = float(g.x) / 3840.0, b = float(g.y) / 2160.0; for (uint n = 0; n < k; n++) { a = a * 1.0001 + b * 0.37; b = b * 0.9999 - a * 0.11; } o.write(float4(a, b, 0, 1), g); }\n";
static double run(id<MTLCommandBuffer> cb) { const CFAbsoluteTime t0 = CFAbsoluteTimeGetCurrent(); [cb commit]; [cb waitUntilCompleted]; const double w = CFAbsoluteTimeGetCurrent() - t0;
    if (cb.status != MTLCommandBufferStatusCompleted) { printf("  command buffer status %lu %s\n", (unsigned long)cb.status, cb.error.localizedDescription.UTF8String ?: ""); return -1; } return w; }
int main(void) { @autoreleasepool {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); if (!dev) return 1; id<MTLCommandQueue> q = [dev newCommandQueue];
    NSError *e = nil; id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&e]; if (!lib) { printf("library: %s\n", e.description.UTF8String); return 1; }
    const NSUInteger W = 3840, H = 2160; const double px = (double)W * H;
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:H mipmapped:NO]; td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; td.storageMode = MTLStorageModePrivate;
    id<MTLTexture> rt = [dev newTextureWithDescriptor:td], tex = [dev newTextureWithDescriptor:td];
    id<MTLRenderPipelineState> (^mk)(NSString *, BOOL) = ^id<MTLRenderPipelineState>(NSString *fs, BOOL blend) {
        MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new]; d.vertexFunction = [lib newFunctionWithName:@"vs"]; d.fragmentFunction = [lib newFunctionWithName:fs]; d.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
        if (blend) { d.colorAttachments[0].blendingEnabled = YES; d.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha; d.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha; }
        NSError *pe = nil; id<MTLRenderPipelineState> p = [dev newRenderPipelineStateWithDescriptor:d error:&pe]; if (!p) printf("pipeline %s: %s\n", fs.UTF8String, pe.description.UTF8String); return p; };
    id<MTLRenderPipelineState> pc = mk(@"f_const", NO), pb = mk(@"f_const", YES), pt = mk(@"f_tex", NO), pa = mk(@"f_alu", NO);
    id<MTLComputePipelineState> ck = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"k_alu"] error:&e];
    if (!pc || !pb || !pt || !pa || !ck) return 1;
    MTLSamplerDescriptor *sd = [MTLSamplerDescriptor new]; sd.minFilter = MTLSamplerMinMagFilterLinear; sd.magFilter = MTLSamplerMinMagFilterLinear; id<MTLSamplerState> smp = [dev newSamplerStateWithDescriptor:sd];
    MTLRenderPassDescriptor *(^pass)(id<MTLTexture>) = ^(id<MTLTexture> t) { MTLRenderPassDescriptor *p = [MTLRenderPassDescriptor renderPassDescriptor]; p.colorAttachments[0].texture = t; p.colorAttachments[0].loadAction = MTLLoadActionClear; p.colorAttachments[0].storeAction = MTLStoreActionStore; return p; };
    { id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLRenderCommandEncoder> en = [cb renderCommandEncoderWithDescriptor:pass(tex)]; [en setRenderPipelineState:pc]; [en drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; [en endEncoding];
      en = [cb renderCommandEncoderWithDescriptor:pass(rt)]; [en setRenderPipelineState:pc]; [en drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; [en endEncoding]; run(cb); }   // warm-up: memory, pipelines
    struct { const char *name; id<MTLRenderPipelineState> p; } rs[] = { { "fill   ", pc }, { "blend  ", pb }, { "texture", pt } };
    for (int k = 0; k < 3; k++) for (int n = 8; n <= 128; n *= 4) {
        double best = 1e9, gbest = 1e9;
        for (int rep = 0; rep < 4; rep++) {
            id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLRenderCommandEncoder> en = [cb renderCommandEncoderWithDescriptor:pass(rt)]; [en setRenderPipelineState:rs[k].p];
            [en setFragmentTexture:tex atIndex:0]; [en setFragmentSamplerState:smp atIndex:0];
            for (int i = 0; i < n; i++) [en drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [en endEncoding]; const double w = run(cb); if (w < 0) return 1; if (w < best) best = w; const double g = cb.GPUEndTime - cb.GPUStartTime; if (g > 0 && g < gbest) gbest = g;
            if (w > 0.4) break;
        }
        printf("%s %3d layers at 3840x2160: %7.2f ms wall (gpu %7.2f ms)  -> %6.1f Gpixel/s\n", rs[k].name, n, best * 1e3, gbest < 1e8 ? gbest * 1e3 : -1.0, px * n / best / 1e9);
        if (best > 0.25) break;
    }
    for (uint32_t k = 16; k <= 1024; k *= 4) {
        double best = 1e9;
        for (int rep = 0; rep < 3; rep++) {
            id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLRenderCommandEncoder> en = [cb renderCommandEncoderWithDescriptor:pass(rt)]; [en setRenderPipelineState:pa]; [en setFragmentBytes:&k length:4 atIndex:0];
            [en drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; [en endEncoding]; const double w = run(cb); if (w < 0) return 1; if (w < best) best = w; if (w > 0.4) break;
        }
        printf("alu fragment %4u iterations/pixel: %7.2f ms -> %6.1f G iterations/s (4 mul + 2 add each)\n", k, best * 1e3, px * k / best / 1e9);
        if (best > 0.2) break;
    }
    for (uint32_t k = 16; k <= 1024; k *= 4) {
        double best = 1e9;
        for (int rep = 0; rep < 3; rep++) {
            id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder]; [ce setComputePipelineState:ck]; [ce setBytes:&k length:4 atIndex:0]; [ce setTexture:rt atIndex:0];
            [ce dispatchThreadgroups:MTLSizeMake(W / 8, H / 8, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)]; [ce endEncoding]; const double w = run(cb); if (w < 0) return 1; if (w < best) best = w; if (w > 0.4) break;
        }
        printf("alu compute  %4u iterations/thread: %7.2f ms -> %6.1f G iterations/s\n", k, best * 1e3, px * k / best / 1e9);
        if (best > 0.2) break;
    }
} return 0; }
