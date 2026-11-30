// kern.m: loads a metallib holding ONE kernel (built around a dumped bitcode module), makes a compute pipeline and dispatches it with
// zero-filled inputs of the sizes its metadata states. Reports the command buffer's status.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
int main(int argc, char **argv) { @autoreleasepool {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); if (!dev) return 1;
    NSData *nd = [NSData dataWithContentsOfFile:@(argv[1])]; dispatch_data_t dd = dispatch_data_create(nd.bytes, nd.length, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
    NSError *e = nil; id<MTLLibrary> lib = [dev newLibraryWithData:dd error:&e]; if (!lib) { printf("library: %s\n", e.description.UTF8String); return 1; }
    printf("functions: %s\n", [[lib.functionNames description] UTF8String]);
    id<MTLFunction> fn = [lib newFunctionWithName:lib.functionNames.firstObject]; if (!fn) { printf("function NIL\n"); return 1; }
    id<MTLComputePipelineState> p = [dev newComputePipelineStateWithFunction:fn error:&e]; if (!p) { printf("pipeline NIL: %s\n", e.description.UTF8String); return 2; }
    const NSUInteger gx = argc > 2 ? atoi(argv[2]) : 4, gy = argc > 3 ? atoi(argv[3]) : 4, big = argc > 4 ? atoi(argv[4]) : 0;
    id<MTLBuffer> idx = [dev newBufferWithLength:16 options:0], cb0 = [dev newBufferWithLength:1376 options:0], cb7 = [dev newBufferWithLength:16 options:0];
    id<MTLBuffer> r3 = [dev newBufferWithLength:(big ? 1 << 20 : 4096) options:0], r4 = [dev newBufferWithLength:(big ? 1 << 20 : 4096) options:0], u0 = [dev newBufferWithLength:(big ? 64 << 20 : 4096) options:0];
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:gx * 8 height:gy * 8 mipmapped:NO]; td.usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget; td.storageMode = MTLStorageModePrivate;
    id<MTLTexture> depth = [dev newTextureWithDescriptor:td]; printf("depth texture %s\n", depth ? "ok" : "NIL");
    id<MTLCommandQueue> q = [dev newCommandQueue];
    { MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor]; rp.depthAttachment.texture = depth; rp.depthAttachment.loadAction = MTLLoadActionClear; rp.depthAttachment.clearDepth = 1.0; rp.depthAttachment.storeAction = MTLStoreActionStore;
      id<MTLCommandBuffer> c0 = [q commandBuffer]; [[c0 renderCommandEncoderWithDescriptor:rp] endEncoding]; [c0 commit]; [c0 waitUntilCompleted]; printf("depth clear: status %lu\n", (unsigned long)c0.status); }
    id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
    [ce setComputePipelineState:p]; [ce setBuffer:idx offset:0 atIndex:15]; [ce setBuffer:cb0 offset:0 atIndex:0]; [ce setBuffer:cb7 offset:0 atIndex:7];
    [ce setTexture:depth atIndex:9]; [ce setBuffer:r3 offset:0 atIndex:11]; [ce setBuffer:r4 offset:0 atIndex:12]; [ce setBuffer:u0 offset:0 atIndex:20];
    [ce dispatchThreadgroups:MTLSizeMake(gx, gy, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; [ce endEncoding];
    [cb commit]; [cb waitUntilCompleted];
    printf("light kernel %lux%lu groups: command buffer status %lu error %s\n", (unsigned long)gx, (unsigned long)gy, (unsigned long)cb.status, cb.error ? cb.error.localizedDescription.UTF8String : "none");
    const uint32_t *o = u0.contents; printf("u0[0..7] = %u %u %u %u %u %u %u %u\n", o[0], o[1], o[2], o[3], o[4], o[5], o[6], o[7]);
} return 0; }
