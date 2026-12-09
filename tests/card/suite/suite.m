// suite.m: a small functional sweep of the Metal features games use, run on the card against the Navi48Metal bundle.
// Every test renders or computes something tiny (64x64), reads it back and compares with the value Metal defines.
//   ./Resolve list            the test names
//   ./Resolve <name>...       run these tests (one process per test is best: a crash then costs one test)
//   ./Resolve all             run everything in this process
// The binary must be named Resolve (a name on the driver's allow-list). Build:
//   clang -fobjc-arc -O1 -framework Foundation -framework Metal -framework IOKit -framework MetalPerformanceShaders -framework MetalPerformanceShadersGraph -framework MetalFX -o Resolve suite.m
#import <Foundation/Foundation.h>
#import <objc/message.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
@interface NSObject (N48Staged)
- (instancetype)initWithAcceleratorPort:(uint32_t)port;
@end

static id<MTLDevice> D; static id<MTLCommandQueue> Q; static int gFails, gPass; static __unused int gSkip;
#define FAIL(fmt, ...) do { printf("FAIL %s: " fmt "\n", T, ##__VA_ARGS__); gFails++; return; } while (0)
#define PASS(fmt, ...) do { printf("PASS %s" fmt "\n", T, ##__VA_ARGS__); gPass++; return; } while (0)
#define SKIP(fmt, ...) do { printf("SKIP %s: " fmt "\n", T, ##__VA_ARGS__); gSkip++; return; } while (0)
#define NEED(x, fmt, ...) do { if (!(x)) FAIL(fmt, ##__VA_ARGS__); } while (0)
enum { W = 64, H = 64 };

static NSString *const kPre = @"#include <metal_stdlib>\nusing namespace metal;\n"
    "struct V { float4 p [[position]]; float2 uv; };\n"
    "static V mk(uint vid) { float2 q = float2((vid << 1) & 2, vid & 2); V o; o.p = float4(q * 2 - 1, 0, 1); o.uv = float2(q.x, 1 - q.y); return o; }\n"
    "vertex V fsq(uint vid [[vertex_id]]) { return mk(vid); }\n"
    "struct U { float z; float4 c; };\n"
    "vertex V vz(uint vid [[vertex_id]], constant U &u [[buffer(0)]]) { V o = mk(vid); o.p.z = u.z; return o; }\n"
    "fragment float4 fc(V i [[stage_in]], constant U &u [[buffer(0)]]) { return u.c; }\n";
typedef struct { float z, pad[3]; float c[4]; } U;
static void SOLID(id<MTLRenderCommandEncoder> e, float z, float r, float g, float b, float a) {
    U u = { z, {0, 0, 0}, { r, g, b, a } };
    [e setVertexBytes:&u length:sizeof u atIndex:0]; [e setFragmentBytes:&u length:sizeof u atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
}

static id<MTLLibrary> LIB(NSString *src, const char *T) {
    NSError *e = nil; id<MTLLibrary> l = [D newLibraryWithSource:[kPre stringByAppendingString:src] options:nil error:&e];
    if (!l) printf("  [%s] shader compile failed: %s\n", T, e.localizedDescription.UTF8String);
    return l;
}
static id<MTLTexture> TEXD(MTLTextureDescriptor *d) { return [D newTextureWithDescriptor:d]; }
static id<MTLTexture> TEX(MTLPixelFormat f, NSUInteger w, NSUInteger h, MTLTextureUsage u) {
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:f width:w height:h mipmapped:NO];
    d.usage = u; d.storageMode = MTLStorageModePrivate; return TEXD(d);
}
static BOOL COMMIT(id<MTLCommandBuffer> cb, const char *T) {
    [cb commit]; [cb waitUntilCompleted];
    if (cb.status != MTLCommandBufferStatusCompleted) { printf("  [%s] command buffer status %lu error %s\n", T, (unsigned long)cb.status, cb.error.localizedDescription.UTF8String ?: "none"); return NO; }
    return YES;
}
// reads one level / slice of a texture into bytes (through a blit into a shared buffer)
static NSData *READ(id<MTLTexture> t, NSUInteger level, NSUInteger slice, NSUInteger bpp, const char *T) {
    NSUInteger w = MAX(1u, t.width >> level), h = MAX(1u, t.height >> level);
    id<MTLBuffer> b = [D newBufferWithLength:w * h * bpp options:MTLResourceStorageModeShared];
    id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
    [bl copyFromTexture:t sourceSlice:slice sourceLevel:level sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(w, h, 1) toBuffer:b destinationOffset:0 destinationBytesPerRow:w * bpp destinationBytesPerImage:w * h * bpp];
    [bl endEncoding];
    if (!COMMIT(cb, T)) return nil;
    return [NSData dataWithBytes:b.contents length:b.length];
}
// one RGBA8 / BGRA8 pixel against an expected value; r,g,b,a are in RGBA order whatever the format
static BOOL PX(NSData *d, NSUInteger w, NSUInteger x, NSUInteger y, int r, int g, int b, int a, int tol, BOOL bgra, const char *T, const char *what) {
    if (!d) return NO;
    const uint8_t *p = (const uint8_t *)d.bytes + (y * w + x) * 4;
    int R = bgra ? p[2] : p[0], G = p[1], B = bgra ? p[0] : p[2], A = p[3];
    if (abs(R - r) > tol || abs(G - g) > tol || abs(B - b) > tol || (a >= 0 && abs(A - a) > tol)) {
        printf("  [%s] %s: pixel %lu,%lu is %d,%d,%d,%d, expected %d,%d,%d,%d\n", T, what, (unsigned long)x, (unsigned long)y, R, G, B, A, r, g, b, a); return NO; }
    return YES;
}
typedef void (^Enc)(id<MTLRenderCommandEncoder> e);
static id<MTLRenderPipelineState> RP(id<MTLLibrary> l, NSString *vs, NSString *fs, MTLPixelFormat cf, void (^cfg)(MTLRenderPipelineDescriptor *d), const char *T) {
    if (!l) return nil;
    MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new];
    d.vertexFunction = [l newFunctionWithName:vs]; d.fragmentFunction = fs ? [l newFunctionWithName:fs] : nil;
    if (!d.vertexFunction || (fs && !d.fragmentFunction)) { printf("  [%s] function %s / %s not in the library\n", T, vs.UTF8String, fs.UTF8String); return nil; }
    d.colorAttachments[0].pixelFormat = cf;
    if (cfg) cfg(d);
    NSError *e = nil; id<MTLRenderPipelineState> p = [D newRenderPipelineStateWithDescriptor:d error:&e];
    if (!p) printf("  [%s] render pipeline failed: %s\n", T, e.localizedDescription.UTF8String);
    return p;
}
static MTLRenderPassDescriptor *PASSD(id<MTLTexture> c, double r, double g, double b, double a) {
    MTLRenderPassDescriptor *p = [MTLRenderPassDescriptor renderPassDescriptor];
    p.colorAttachments[0].texture = c; p.colorAttachments[0].loadAction = MTLLoadActionClear; p.colorAttachments[0].storeAction = MTLStoreActionStore;
    p.colorAttachments[0].clearColor = MTLClearColorMake(r, g, b, a); return p;
}
static BOOL DRAW(MTLRenderPassDescriptor *p, Enc enc, const char *T) {
    id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:p];
    if (!e) { printf("  [%s] no render encoder\n", T); return NO; }
    enc(e); [e endEncoding]; return COMMIT(cb, T);
}
static id<MTLTexture> RT(void) { return TEX(MTLPixelFormatRGBA8Unorm, W, H, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead); }
// a 2D RGBA8 texture filled from bytes (through a shared buffer and a blit)
static id<MTLTexture> TEXFILL(MTLPixelFormat f, NSUInteger w, NSUInteger h, const void *bytes, NSUInteger bpp, const char *T) {
    id<MTLTexture> t = TEX(f, w, h, MTLTextureUsageShaderRead);
    if (!t) return nil;
    id<MTLBuffer> b = [D newBufferWithBytes:bytes length:w * h * bpp options:MTLResourceStorageModeShared];
    id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
    [bl copyFromBuffer:b sourceOffset:0 sourceBytesPerRow:w * bpp sourceBytesPerImage:w * h * bpp sourceSize:MTLSizeMake(w, h, 1) toTexture:t destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
    [bl endEncoding];
    return COMMIT(cb, T) ? t : nil;
}
static id<MTLSamplerState> SAMP(void (^cfg)(MTLSamplerDescriptor *d)) { MTLSamplerDescriptor *d = [MTLSamplerDescriptor new]; if (cfg) cfg(d); return [D newSamplerStateWithDescriptor:d]; }

#include "t_render.h"
#include "t_texture.h"
#include "t_compute.h"
#include "t_mps.h"
#include "t_metal3.h"
#include "t_mppbench.h"

typedef void (*TestFn)(const char *T);
static const struct { const char *name; TestFn fn; } kTests[] = {
#define X(n) { #n, t_##n },
    RENDER_TESTS TEXTURE_TESTS COMPUTE_TESTS MPS_TESTS METAL3_TESTS
#undef X
    { "bench_mpp", t_bench_mpp },   // keep last: not listed, not part of "all"
};
int main(int argc, char **argv) {
    @autoreleasepool {
        const int n = (int)(sizeof kTests / sizeof kTests[0]);
        if (argc < 2 || !strcmp(argv[1], "list")) { for (int i = 0; i < n - 1; i++) puts(kTests[i].name); return 0; }
        // N48_BUNDLE=<path to a staged Navi48Metal.bundle>: run against that bundle instead of the installed one (no install needed).
        // The installed bundle must not get loaded into the same process (two copies of the classes).
        const char *staged = getenv("N48_BUNDLE");
        if (staged) {
            NSBundle *b = [NSBundle bundleWithPath:@(staged)]; NSError *err = nil;
            if (![b loadAndReturnError:&err]) { printf("FAIL device: staged bundle did not load: %s\n", err.description.UTF8String); return 2; }
            io_service_t svc = IOServiceGetMatchingService(0, IOServiceMatching("Navi48Accelerator"));
            Class c = NSClassFromString(@"Navi48Device");
            if (!svc || !c) { printf("FAIL device: no accelerator service / device class\n"); return 2; }
            D = [(id)[c alloc] initWithAcceleratorPort:svc];
            fprintf(stderr, "staged bundle %s (version %s): device %s\n", staged, [[b objectForInfoDictionaryKey:@"CFBundleVersion"] description].UTF8String, D ? D.name.UTF8String : "nil");
            Q = [D newCommandQueue];
        } else { D = MTLCreateSystemDefaultDevice(); Q = [D newCommandQueue]; }
        if (!D || !Q) { printf("FAIL device: no Metal device\n"); return 2; }
        for (int a = 1; a < argc; a++) for (int i = 0; i < n; i++) {
            if (strcmp(argv[a], kTests[i].name) && (strcmp(argv[a], "all") || i == n - 1)) continue;
            @autoreleasepool { @try { kTests[i].fn(kTests[i].name); } @catch (NSException *ex) { printf("FAIL %s: exception %s: %s\n", kTests[i].name, ex.name.UTF8String, ex.reason.UTF8String); gFails++; } }
            fflush(stdout);
        }
        return gFails ? 1 : 0;
    }
}
