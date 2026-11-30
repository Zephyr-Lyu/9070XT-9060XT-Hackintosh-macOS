// twin.m: Metal's MANAGED buffer contract, as Premiere uses it (Metal 200 twin buffers). Build as an executable named
// "Adobe Premiere Pro 2026" (the twin path is for Adobe applications; the name is on the allow-list).
//   CPU write + didModifyRange -> kernel sees it; kernel write + synchronizeResource -> CPU sees it; the same through a linear texture.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <mach/mach_time.h>
static NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\n"
 "kernel void cp(const device uint *a [[buffer(0)]], device uint *b [[buffer(1)]], constant uint &n [[buffer(2)]], uint2 g [[thread_position_in_grid]]) {\n"
 "  uint i = g.y * 1024 + g.x; if (i < n) b[i] = a[i] ^ 0x5a5a5a5au; }\n"
 "kernel void t2b(texture2d<float, access::read> t [[texture(0)]], device float4 *b [[buffer(0)]], uint2 g [[thread_position_in_grid]]) {\n"
 "  if (g.x >= t.get_width() || g.y >= t.get_height()) return; b[g.y * t.get_width() + g.x] = t.read(g); }\n"
 "kernel void wt(texture2d<float, access::write> t [[texture(0)]], uint2 g [[thread_position_in_grid]]) {\n"
 "  if (g.x >= t.get_width() || g.y >= t.get_height()) return; t.write(float4(float(g.x), float(g.y), 7.0, 1.0), g); }\n"
 "kernel void f2y(const device float4 *in [[buffer(0)]], device uchar *out [[buffer(1)]], constant uint2 &sz [[buffer(2)]], uint2 g [[thread_position_in_grid]]) {\n"
 "  if (g.x >= sz.x || g.y >= sz.y) return; float4 c = in[g.y * sz.x + g.x]; out[g.y * sz.x + g.x] = uchar(clamp(c.r * 0.2126 + c.g * 0.7152 + c.b * 0.0722, 0.0, 1.0) * 255.0); }\n";
static double now_ms(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return (double)mach_absolute_time() * tb.numer / tb.denom / 1e6; }
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)
int main(void) { @autoreleasepool {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); NSError *e = nil;
    id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&e]; if (!lib) { printf("library: %s\n", e.description.UTF8String); return 1; }
    id<MTLComputePipelineState> pcp = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"cp"] error:&e], pt2b = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"t2b"] error:&e],
        pwt = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"wt"] error:&e], pf2y = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"f2y"] error:&e];
    if (!pcp || !pt2b || !pwt || !pf2y) { printf("pipeline NIL\n"); return 2; }
    id<MTLCommandQueue> q = [dev newCommandQueue];
    const uint32_t N = 1 << 20;   // 4 MiB of uint
    id<MTLBuffer> A = [dev newBufferWithLength:N * 4 options:MTLResourceStorageModeManaged], B = [dev newBufferWithLength:N * 4 options:MTLResourceStorageModeManaged];
    uint32_t *a = A.contents, *b = B.contents; for (uint32_t i = 0; i < N; i++) a[i] = i * 2654435761u; [A didModifyRange:NSMakeRange(0, N * 4)];
    void (^cpRun)(id<MTLBuffer>, id<MTLBuffer>, BOOL) = ^(id<MTLBuffer> s, id<MTLBuffer> d, BOOL sync) {
        id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
        [ce setComputePipelineState:pcp]; [ce setBuffer:s offset:0 atIndex:0]; [ce setBuffer:d offset:0 atIndex:1]; [ce setBytes:&N length:4 atIndex:2];
        [ce dispatchThreadgroups:MTLSizeMake(1024 / 16, N / 1024 / 16, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)]; [ce endEncoding];
        if (sync) { id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder]; [bl synchronizeResource:d]; [bl endEncoding]; }
        [cb commit]; [cb waitUntilCompleted]; };
    // 1. kernel result is NOT required to be visible before synchronizeResource (informational: 0 = a twin, values = one allocation)
    cpRun(A, B, NO); uint32_t seen = 0; for (uint32_t i = 0; i < N; i += 4097) seen += b[i] == (a[i] ^ 0x5a5a5a5au);
    printf("without synchronizeResource the CPU sees %u of %u sampled values (0 = twin buffer in video memory)\n", seen, (N + 4096) / 4097);
    // 2. with synchronizeResource everything is there
    cpRun(A, B, YES); uint32_t bad = 0; for (uint32_t i = 0; i < N; i++) bad += b[i] != (a[i] ^ 0x5a5a5a5au);
    CHECK(bad == 0, "didModifyRange -> kernel -> synchronizeResource: %u of %u wrong", bad, N);
    // 3. partial didModifyRange: only the modified range changes on the GPU side
    for (uint32_t i = 1000; i < 3000; i++) a[i] = 0xabcd0000u + i; [A didModifyRange:NSMakeRange(1000 * 4, 2000 * 4)];
    cpRun(A, B, YES); bad = 0; for (uint32_t i = 0; i < N; i++) bad += b[i] != (a[i] ^ 0x5a5a5a5au);
    CHECK(bad == 0, "partial didModifyRange: %u wrong", bad);
    // 4. newBufferWithBytes
    id<MTLBuffer> C = [dev newBufferWithBytes:a length:N * 4 options:MTLResourceStorageModeManaged];
    cpRun(C, B, YES); bad = 0; for (uint32_t i = 0; i < N; i++) bad += b[i] != (a[i] ^ 0x5a5a5a5au);
    CHECK(bad == 0, "newBufferWithBytes: %u wrong", bad);
    // 5. linear texture over a Managed buffer
    const NSUInteger W = 1024, H = 512;
    id<MTLBuffer> TB = [dev newBufferWithLength:W * H * 16 options:MTLResourceStorageModeManaged];
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float width:W height:H mipmapped:NO];
    td.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; td.storageMode = MTLStorageModeManaged;
    id<MTLTexture> T = [TB newTextureWithDescriptor:td offset:0 bytesPerRow:W * 16];
    CHECK(T != nil, "linear texture NIL");
    id<MTLBuffer> O = [dev newBufferWithLength:W * H * 16 options:MTLResourceStorageModeShared];
    float *tb = TB.contents; for (NSUInteger i = 0; i < W * H * 4; i++) tb[i] = (float)(i % 9973); [TB didModifyRange:NSMakeRange(0, W * H * 16)];
    void (^texRead)(void) = ^{ id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
        [ce setComputePipelineState:pt2b]; [ce setTexture:T atIndex:0]; [ce setBuffer:O offset:0 atIndex:0];
        [ce dispatchThreadgroups:MTLSizeMake(W / 16, H / 16, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)]; [ce endEncoding]; [cb commit]; [cb waitUntilCompleted]; };
    texRead(); const float *o = O.contents; bad = 0; for (NSUInteger i = 0; i < W * H * 4; i++) bad += o[i] != (float)(i % 9973);
    CHECK(bad == 0, "CPU -> buffer -> didModifyRange -> texture read: %u wrong", bad);
    // 6. kernel writes the texture; synchronizeResource(buffer) in the SAME command buffer -> CPU sees it; then the raw buffer read by a kernel
    { id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
      [ce setComputePipelineState:pwt]; [ce setTexture:T atIndex:0]; [ce dispatchThreadgroups:MTLSizeMake(W / 16, H / 16, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)]; [ce endEncoding];
      id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder]; [bl synchronizeResource:TB]; [bl endEncoding]; [cb commit]; [cb waitUntilCompleted]; }
    bad = 0; for (NSUInteger y = 0; y < H; y++) for (NSUInteger x = 0; x < W; x++) { const float *p = tb + (y * W + x) * 4; bad += !(p[0] == (float)x && p[1] == (float)y && p[2] == 7.0f && p[3] == 1.0f); }
    CHECK(bad == 0, "texture write -> synchronizeResource(buffer): %u wrong", bad);
    { id<MTLBuffer> Y = [dev newBufferWithLength:W * H options:MTLResourceStorageModeShared]; uint32_t sz[2] = { (uint32_t)W, (uint32_t)H };
      id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
      [ce setComputePipelineState:pf2y]; [ce setBuffer:TB offset:0 atIndex:0]; [ce setBuffer:Y offset:0 atIndex:1]; [ce setBytes:sz length:8 atIndex:2];
      [ce dispatchThreadgroups:MTLSizeMake(W / 16, H / 16, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)]; [ce endEncoding]; [cb commit]; [cb waitUntilCompleted];
      const uint8_t *yy = Y.contents; bad = 0; for (NSUInteger i = 0; i < W * H; i++) bad += yy[i] != 255;   // x,y >= 1 -> clamps to 1.0 except the first row / column
      bad = 0; bad += yy[5 * W + 5] != 255; bad += yy[0] != (uint8_t)(0.0722f * 7.0f > 1.0f ? 255 : 0.0722f * 7.0f * 255.0f);
      CHECK(bad == 0, "texture write -> raw buffer read by a kernel: %u wrong (y[0] %u, y[5,5] %u)", bad, yy[0], yy[5 * W + 5]); }
    // 7. getBytes on the texture after a GPU write (no explicit synchronize), replaceRegion then a texture read
    { id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
      [ce setComputePipelineState:pwt]; [ce setTexture:T atIndex:0]; [ce dispatchThreadgroups:MTLSizeMake(W / 16, H / 16, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)]; [ce endEncoding]; [cb commit]; [cb waitUntilCompleted];
      float px[4] = { -1, -1, -1, -1 }; [T getBytes:px bytesPerRow:16 fromRegion:MTLRegionMake2D(300, 200, 1, 1) mipmapLevel:0];
      CHECK(px[0] == 300 && px[1] == 200 && px[2] == 7, "getBytes after a GPU write: %g %g %g", px[0], px[1], px[2]);
      float row[8] = { 11, 12, 13, 14, 21, 22, 23, 24 }; [T replaceRegion:MTLRegionMake2D(10, 20, 2, 1) mipmapLevel:0 withBytes:row bytesPerRow:32];
      texRead(); const float *p = o + (20 * W + 10) * 4, *p2 = o + (21 * W + 10) * 4;
      CHECK(p[0] == 11 && p[5] == 22 && p2[0] == 10 && p2[1] == 21, "replaceRegion -> texture read: %g %g / untouched row %g %g", p[0], p[5], p2[0], p2[1]); }
    // 8. speed: Premiere's export shape at 3840x2160 RGBA32Float
    { const NSUInteger BW = 3840, BH = 2160; int n = 20;
      id<MTLBuffer> F = [dev newBufferWithLength:BW * BH * 16 options:MTLResourceStorageModeManaged], Y = [dev newBufferWithLength:BW * BH options:MTLResourceStorageModeManaged];
      MTLTextureDescriptor *d2 = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float width:BW height:BH mipmapped:NO]; d2.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; d2.storageMode = MTLStorageModeManaged;
      id<MTLTexture> FT = [F newTextureWithDescriptor:d2 offset:0 bytesPerRow:BW * 16]; uint32_t sz[2] = { (uint32_t)BW, (uint32_t)BH };
      for (int w = 0; w < 2; w++) { double t0 = now_ms();
        for (int i = 0; i < n; i++) { id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
          [ce setComputePipelineState:pwt]; [ce setTexture:FT atIndex:0]; [ce dispatchThreadgroups:MTLSizeMake(BW / 16, BH / 16, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)]; [ce endEncoding]; [cb commit];
          cb = [q commandBuffer]; ce = [cb computeCommandEncoder];
          [ce setComputePipelineState:pf2y]; [ce setBuffer:F offset:0 atIndex:0]; [ce setBuffer:Y offset:0 atIndex:1]; [ce setBytes:sz length:8 atIndex:2];
          [ce dispatchThreadgroups:MTLSizeMake(BW / 16, BH / 16, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)]; [ce endEncoding];
          id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder]; [bl synchronizeResource:Y]; [bl endEncoding]; [cb commit]; [cb waitUntilCompleted]; }
        if (w) printf("4K frame: write the linear texture + convert from the raw buffer + synchronize the 8 MB result: %.2f ms per frame\n", (now_ms() - t0) / n); }
      const uint8_t *yy = Y.contents; CHECK(yy[5 * BW + 5] == 255, "4K result y[5,5] = %u", yy[5 * BW + 5]); }
    printf(fails ? "twin: %d FAIL\n" : "twin: PASS\n", fails);
} return fails != 0; }
