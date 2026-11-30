#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/message.h>
static NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\n"
 "struct U { float4 a; float4x4 m; float3 k; };\nstruct VIn { float2 p [[attribute(0)]]; float4 c [[attribute(3)]]; float2 t [[attribute(8)]]; };\n"
 "struct VOut { float4 pos [[position]]; float4 c; float2 t; };\n"
 "vertex VOut vs(VIn in [[stage_in]], constant U& UIPerPassVS [[buffer(4)]]) { VOut o; o.pos = UIPerPassVS.m * float4(in.p,0,1); o.c = in.c + UIPerPassVS.a; o.t = in.t; return o; }\n"
 "fragment float4 fs(VOut in [[stage_in]], constant U& Globals [[buffer(17)]], texture2d<float> Diffuse [[texture(0)]], sampler Smp [[sampler(0)]]) { return Diffuse.sample(Smp, in.t) * in.c + Globals.a; }\n";
static void show(const char *what, NSArray *bs) {
    printf("%s: %lu\n", what, (unsigned long)bs.count);
    for (id b in bs) {
        NSUInteger type = [b respondsToSelector:@selector(type)] ? (NSUInteger)[(id<MTLBinding>)b type] : 99;
        printf("   name=%s type=%lu index=%lu used=%d", [[b name] UTF8String], (unsigned long)type, (unsigned long)[(id<MTLBinding>)b index], (int)[(id<MTLBinding>)b isUsed]);
        if (type == MTLBindingTypeBuffer && [b respondsToSelector:@selector(bufferDataSize)]) { id<MTLBufferBinding> bb = b; printf(" size=%lu align=%lu members=%lu", (unsigned long)bb.bufferDataSize, (unsigned long)bb.bufferAlignment, (unsigned long)bb.bufferStructType.members.count);
            for (MTLStructMember *m in bb.bufferStructType.members) printf(" [%s@%lu]", m.name.UTF8String, (unsigned long)m.offset); }
        printf("\n");
    }
}
int main(void) { @autoreleasepool {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice(); printf("device: %s (%s)\n", dev.name.UTF8String, object_getClassName(dev)); if (!dev) return 1;
    NSError *e = nil; id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&e]; if (!lib) { printf("library: %s\n", e.description.UTF8String); return 1; }
    id<MTLFunction> vf = [lib newFunctionWithName:@"vs"], ff = [lib newFunctionWithName:@"fs"];
    printf("function class %s; vertexAttributes: ", object_getClassName(vf));
    for (MTLVertexAttribute *a in vf.vertexAttributes) printf("%s@%lu(type %lu) ", a.name.UTF8String, (unsigned long)a.attributeIndex, (unsigned long)a.attributeType); printf("\n");
    MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new]; d.vertexFunction = vf; d.fragmentFunction = ff; d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    MTLVertexDescriptor *vd = [MTLVertexDescriptor new]; vd.attributes[0].format = MTLVertexFormatFloat2; vd.attributes[3].format = MTLVertexFormatFloat4; vd.attributes[3].offset = 8; vd.attributes[8].format = MTLVertexFormatFloat2; vd.attributes[8].offset = 24; vd.layouts[0].stride = 32; d.vertexDescriptor = vd;
    MTLRenderPipelineReflection *r = nil; e = nil;
    id<MTLRenderPipelineState> p = [dev newRenderPipelineStateWithDescriptor:d options:(MTLPipelineOptionBindingInfo | MTLPipelineOptionBufferTypeInfo) reflection:&r error:&e];
    printf("pipeline %s, reflection %s (%s) err %s\n", p ? "ok" : "NIL", r ? "present" : "NIL", r ? object_getClassName(r) : "-", e ? e.localizedDescription.UTF8String : "-");
    if (r) { show("pipeline vertexBindings", r.vertexBindings); show("pipeline fragmentBindings", r.fragmentBindings); }
    for (id f in @[vf, ff]) {
        id rd = [f respondsToSelector:NSSelectorFromString(@"reflectionData")] ? ((id (*)(id, SEL))objc_msgSend)(f, NSSelectorFromString(@"reflectionData")) : nil;
        printf("reflectionData: %s len %lu\n", rd ? object_getClassName(rd) : "NIL", rd ? (unsigned long)[(NSData *)rd length] : 0ul);
        id lr = ((id (*)(id, SEL, id))objc_msgSend)(lib, NSSelectorFromString(@"reflectionForFunctionWithName:"), [f name]);
        printf("lib reflectionForFunctionWithName: %s\n", lr ? object_getClassName(lr) : "NIL");
        if (lr) { show("  lib bindings", [lr valueForKey:@"bindings"]); }
        Class C = NSClassFromString(@"MTLFunctionReflectionInternal");
        if (rd && C) {
            id fr = ((id (*)(id, SEL, id, id, NSUInteger))objc_msgSend)([C alloc], NSSelectorFromString(@"initWithDevice:libReflectionData:functionType:"), dev, rd, (NSUInteger)[f functionType]);
            printf("initWithDevice:libReflectionData: %s\n", fr ? "ok" : "NIL");
            if (fr) { show("  bindings", [fr valueForKey:@"bindings"]); NSArray *args = [fr valueForKey:@"arguments"]; printf("  arguments: %lu", (unsigned long)args.count); for (MTLArgument *a in args) printf(" %s@%lu(t%lu,active %d)", a.name.UTF8String, (unsigned long)a.index, (unsigned long)a.type, (int)a.isActive); printf("\n"); }
        }
    }
    {   // Metal 140: cube arrays and a copy into a texture that could not be created
        MTLTextureDescriptor *td = [MTLTextureDescriptor new]; td.textureType = MTLTextureTypeCubeArray; td.pixelFormat = MTLPixelFormatRGBA32Float; td.width = td.height = 1; td.arrayLength = 1; td.usage = MTLTextureUsageShaderRead; td.storageMode = MTLStorageModePrivate;
        id<MTLTexture> ca = [dev newTextureWithDescriptor:td]; printf("cube array RGBA32F 1x1: %s (type %lu, arrayLength %lu)\n", ca ? "ok" : "NIL", ca ? (unsigned long)ca.textureType : 0ul, ca ? (unsigned long)ca.arrayLength : 0ul);
        td.pixelFormat = MTLPixelFormatBC1_RGBA; td.width = td.height = 128; td.arrayLength = 4; td.mipmapLevelCount = 8;
        id<MTLTexture> cb = [dev newTextureWithDescriptor:td]; printf("cube array BC1 128x128 x4 mips 8: %s\n", cb ? "ok" : "NIL");
        td.textureType = MTLTextureTypeCube; td.pixelFormat = MTLPixelFormatDepth32Float; td.width = td.height = 1; td.arrayLength = 1; td.mipmapLevelCount = 1;
        id<MTLTexture> dc = [dev newTextureWithDescriptor:td]; printf("depth cube 1x1: %s\n", dc ? "ok" : "NIL (still refused)");
        id<MTLCommandQueue> q = [dev newCommandQueue]; id<MTLBuffer> b = [dev newBufferWithLength:96 options:0]; memset(b.contents, 0x3f, 96);
        id<MTLCommandBuffer> c = [q commandBuffer]; id<MTLBlitCommandEncoder> be = [c blitCommandEncoder];
        for (NSUInteger face = 0; ca && face < 6; face++) [be copyFromBuffer:b sourceOffset:0 sourceBytesPerRow:16 sourceBytesPerImage:16 sourceSize:MTLSizeMake(1,1,1) toTexture:ca destinationSlice:face destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
        [be copyFromBuffer:b sourceOffset:0 sourceBytesPerRow:4 sourceBytesPerImage:4 sourceSize:MTLSizeMake(1,1,1) toTexture:dc destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
        [be endEncoding]; [c commit]; [c waitUntilCompleted];
        printf("command buffer with a cube-array upload and a copy into %s: status %lu error %s\n", dc ? "the depth cube" : "a nil texture", (unsigned long)c.status, c.error ? c.error.localizedDescription.UTF8String : "none");
    }
    SEL s = NSSelectorFromString(@"reflectionWithOptions:");
    for (id f in @[vf, ff]) {
        if (![f respondsToSelector:s]) { printf("function has no reflectionWithOptions:\n"); continue; }
        id fr = ((id (*)(id, SEL, NSUInteger))objc_msgSend)(f, s, (NSUInteger)(MTLPipelineOptionBindingInfo | MTLPipelineOptionBufferTypeInfo));
        printf("function reflection: %s\n", fr ? object_getClassName(fr) : "NIL");
        if (fr) { show("  bindings", [fr valueForKey:@"bindings"]); NSArray *args = [fr valueForKey:@"arguments"]; printf("  arguments: %lu", (unsigned long)args.count); for (MTLArgument *a in args) printf(" %s@%lu(t%lu,active %d)", a.name.UTF8String, (unsigned long)a.index, (unsigned long)a.type, (int)a.isActive); printf("\n"); }
    }
} return 0; }
