// t_metal3.h (5 Dec 2026): what the Metal 3 family promises, run on the card and read back.
// The driver answers supportsFamily(Metal3) YES, argumentBuffersSupport Tier2, supportsRaytracing / supportsFunctionPointers YES:
// every test here checks one of those promises with a real result, not with the device's own answer.
#import <MetalFX/MetalFX.h>

static id<MTLComputePipelineState> CP3(id<MTLLibrary> l, NSString *n, const char *T) {
    if (!l) return nil;
    id<MTLFunction> f = [l newFunctionWithName:n]; if (!f) { printf("  [%s] function %s not in the library\n", T, n.UTF8String); return nil; }
    NSError *e = nil; id<MTLComputePipelineState> p = [D newComputePipelineStateWithFunction:f error:&e];
    if (!p) printf("  [%s] compute pipeline %s failed: %s\n", T, n.UTF8String, e.localizedDescription.UTF8String);
    return p;
}
static BOOL RUN3(void (^enc)(id<MTLComputeCommandEncoder> e), const char *T) {
    id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
    enc(e); [e endEncoding]; return COMMIT(cb, T);
}

// the families and limits as the device answers them (information; never fails)
static void t_m3_report(const char *T) {
    printf("  [%s] Metal3 %s  Metal4 %s  Apple7 %s  Mac2 %s  argumentBuffers tier%lu  raytracing %d  functionPointers %d  dynamicLibraries %d  "
           "barycentrics %d  maxArgumentBufferSamplerCount %lu\n", T,
           [D supportsFamily:MTLGPUFamilyMetal3] ? "YES" : "NO", [D supportsFamily:(MTLGPUFamily)5002] ? "YES" : "NO",
           [D supportsFamily:MTLGPUFamilyApple7] ? "YES" : "NO", [D supportsFamily:MTLGPUFamilyMac2] ? "YES" : "NO",
           (unsigned long)D.argumentBuffersSupport + 1, D.supportsRaytracing, D.supportsFunctionPointers, D.supportsDynamicLibraries,
           D.supportsShaderBarycentricCoordinates, (unsigned long)D.maxArgumentBufferSamplerCount);
    PASS("");
}

// Tier 2 argument buffer written by the CPU: a device pointer (gpuAddress) and a texture (gpuResourceID) in a plain struct
static void t_m3_argbuf_address(const char *T) {
    id<MTLLibrary> l = LIB(@"struct AB { device const uint *p; texture2d<float> t; uint k; };\n"
        "kernel void kab(uint g [[thread_position_in_grid]], constant AB &a [[buffer(0)]], device uint *o [[buffer(1)]]) {\n"
        "    float4 c = a.t.read(uint2(g, 0)); o[g] = a.p[g] * a.k + uint(c.r * 255.0 + 0.5); }\n", T);
    id<MTLComputePipelineState> p = CP3(l, @"kab", T); NEED(p, "no pipeline");
    enum { N = 8 };
    uint32_t src[N]; uint8_t px[N * 4]; for (int i = 0; i < N; i++) { src[i] = 1000u + (uint32_t)i * 7u; px[i * 4] = (uint8_t)(i * 10); px[i * 4 + 1] = px[i * 4 + 2] = 0; px[i * 4 + 3] = 255; }
    id<MTLBuffer> data = [D newBufferWithBytes:src length:sizeof src options:MTLResourceStorageModeShared];
    id<MTLTexture> tex = TEXFILL(MTLPixelFormatRGBA8Unorm, N, 1, px, 4, T); NEED(tex, "no texture");
    NEED(data.gpuAddress != 0, "gpuAddress is 0");
    struct { uint64_t p; uint64_t t; uint32_t k; uint32_t pad; } ab = { data.gpuAddress, tex.gpuResourceID._impl, 3u, 0u };
    id<MTLBuffer> abuf = [D newBufferWithBytes:&ab length:sizeof ab options:MTLResourceStorageModeShared];
    id<MTLBuffer> out = [D newBufferWithLength:N * 4 options:MTLResourceStorageModeShared]; memset(out.contents, 0xcd, N * 4);
    BOOL ok = RUN3(^(id<MTLComputeCommandEncoder> e) {
        [e setComputePipelineState:p]; [e setBuffer:abuf offset:0 atIndex:0]; [e setBuffer:out offset:0 atIndex:1];
        [e useResource:data usage:MTLResourceUsageRead]; [e useResource:tex usage:MTLResourceUsageRead];
        [e dispatchThreads:MTLSizeMake(N, 1, 1) threadsPerThreadgroup:MTLSizeMake(N, 1, 1)]; }, T);
    NEED(ok, "command buffer failed");
    const uint32_t *o = out.contents;
    for (int i = 0; i < N; i++) if (o[i] != src[i] * 3u + (uint32_t)(i * 10)) FAIL("element %d is %u (0x%x), expected %u", i, o[i], o[i], src[i] * 3u + (uint32_t)(i * 10));
    PASS("");
}

// Metal 295: an encoder made by the DEVICE from MTLArgumentDescriptors (what MoltenVK does for every descriptor set; Minecraft and
// other Vulkan games crashed in -newArgumentEncoderWithArguments:). Struct with [[id(n)]] members as SPIRV-Cross writes it.
static MTLArgumentDescriptor *AD(MTLDataType t, NSUInteger index, NSUInteger count) {
    MTLArgumentDescriptor *d = [MTLArgumentDescriptor argumentDescriptor]; d.dataType = t; d.index = index; d.arrayLength = count;
    if (t == MTLDataTypeTexture) d.textureType = MTLTextureType2D;
    return d;
}
static void t_m3_argenc_device(const char *T) {
    id<MTLLibrary> l = LIB(@"struct DS0 { texture2d<float> tex [[id(0)]]; sampler smp [[id(1)]]; device const uint *data [[id(2)]]; uint k [[id(3)]]; };\n"
        "kernel void kenc(uint g [[thread_position_in_grid]], constant DS0 &s [[buffer(0)]], device uint *o [[buffer(1)]]) {\n"
        "    float4 c = s.tex.sample(s.smp, float2((float(g) + 0.5) / 8.0, 0.5)); o[g] = s.data[g] * s.k + uint(c.r * 255.0 + 0.5); }\n"
        "struct DS1 { array<texture2d<float>, 4> t [[id(0)]]; device uint *out [[id(4)]]; };\n"
        "kernel void kenc2(uint g [[thread_position_in_grid]], constant DS1 &s [[buffer(0)]]) {\n"
        "    s.out[g] = uint(s.t[g & 3u].read(uint2(0, 0)).g * 255.0 + 0.5); }\n", T);
    id<MTLComputePipelineState> p = CP3(l, @"kenc", T), p2 = CP3(l, @"kenc2", T); NEED(p && p2, "no pipeline");
    // 1: texture, sampler, pointer, inline uint
    id<MTLArgumentEncoder> e1 = [D newArgumentEncoderWithArguments:@[ AD(MTLDataTypeTexture, 0, 0), AD(MTLDataTypeSampler, 1, 0), AD(MTLDataTypePointer, 2, 0), AD(MTLDataTypeUInt, 3, 0) ]];
    NEED(e1, "the device made no encoder");
    printf("  [%s] encoder 1: %lu bytes, alignment %lu\n", T, (unsigned long)e1.encodedLength, (unsigned long)e1.alignment);
    NEED(e1.encodedLength >= 28, "encoded length %lu is shorter than the struct", (unsigned long)e1.encodedLength);
    enum { N = 8 };
    uint32_t src[N]; uint8_t px[N * 4]; for (int i = 0; i < N; i++) { src[i] = 500u + (uint32_t)i * 11u; px[i * 4] = (uint8_t)(i * 20); px[i * 4 + 1] = px[i * 4 + 2] = 0; px[i * 4 + 3] = 255; }
    id<MTLBuffer> data = [D newBufferWithBytes:src length:sizeof src options:MTLResourceStorageModeShared];
    id<MTLTexture> tex = TEXFILL(MTLPixelFormatRGBA8Unorm, N, 1, px, 4, T); NEED(tex, "no texture");
    MTLSamplerDescriptor *sd = [MTLSamplerDescriptor new]; sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterNearest; sd.supportArgumentBuffers = YES;
    id<MTLSamplerState> smp = [D newSamplerStateWithDescriptor:sd]; NEED(smp, "no sampler");
    id<MTLBuffer> ab = [D newBufferWithLength:e1.encodedLength options:MTLResourceStorageModeShared];
    [e1 setArgumentBuffer:ab offset:0]; [e1 setTexture:tex atIndex:0]; [e1 setSamplerState:smp atIndex:1]; [e1 setBuffer:data offset:0 atIndex:2];
    uint32_t *k = [e1 constantDataAtIndex:3]; NEED(k, "no constant data for index 3"); *k = 5u;
    id<MTLBuffer> out = [D newBufferWithLength:N * 4 options:MTLResourceStorageModeShared]; memset(out.contents, 0xcd, N * 4);
    BOOL ok = RUN3(^(id<MTLComputeCommandEncoder> e) {
        [e setComputePipelineState:p]; [e setBuffer:ab offset:0 atIndex:0]; [e setBuffer:out offset:0 atIndex:1];
        [e useResource:data usage:MTLResourceUsageRead]; [e useResource:tex usage:MTLResourceUsageRead];
        [e dispatchThreads:MTLSizeMake(N, 1, 1) threadsPerThreadgroup:MTLSizeMake(N, 1, 1)]; }, T);
    NEED(ok, "command buffer 1 failed");
    const uint32_t *o = out.contents;
    for (int i = 0; i < N; i++) if (o[i] != src[i] * 5u + (uint32_t)(i * 20)) FAIL("set 1 element %d is %u (0x%x), expected %u", i, o[i], o[i], src[i] * 5u + (uint32_t)(i * 20));
    // 2: an array of four textures (indices 0..3) and a writable pointer at index 4, written with setTextures:withRange:
    id<MTLArgumentEncoder> e2 = [D newArgumentEncoderWithArguments:@[ AD(MTLDataTypePointer, 4, 0), AD(MTLDataTypeTexture, 0, 4) ]];
    NEED(e2, "the device made no encoder for set 2");
    printf("  [%s] encoder 2: %lu bytes, alignment %lu\n", T, (unsigned long)e2.encodedLength, (unsigned long)e2.alignment);
    id<MTLTexture> ts[4]; for (int i = 0; i < 4; i++) { uint8_t q[4] = { 0, (uint8_t)(30 + i * 60), 0, 255 }; ts[i] = TEXFILL(MTLPixelFormatRGBA8Unorm, 1, 1, q, 4, T); NEED(ts[i], "no texture %d", i); }
    NSArray<id<MTLTexture>> *tl = @[ ts[0], ts[1], ts[2], ts[3] ];
    id<MTLBuffer> out2 = [D newBufferWithLength:16 * 4 options:MTLResourceStorageModeShared]; memset(out2.contents, 0xcd, 16 * 4);
    id<MTLBuffer> ab2 = [D newBufferWithLength:e2.encodedLength * 2 options:MTLResourceStorageModeShared];
    [e2 setArgumentBuffer:ab2 startOffset:0 arrayElement:1];   // the second element of an array of argument buffers
    [e2 setTextures:ts withRange:NSMakeRange(0, 4)]; [e2 setBuffer:out2 offset:0 atIndex:4];
    ok = RUN3(^(id<MTLComputeCommandEncoder> e) {
        [e setComputePipelineState:p2]; [e setBuffer:ab2 offset:e2.encodedLength atIndex:0];
        [e useResource:out2 usage:MTLResourceUsageWrite]; for (id<MTLTexture> x in tl) [e useResource:x usage:MTLResourceUsageRead];
        [e dispatchThreads:MTLSizeMake(16, 1, 1) threadsPerThreadgroup:MTLSizeMake(16, 1, 1)]; }, T);
    NEED(ok, "command buffer 2 failed");
    const uint32_t *o2 = out2.contents;
    for (uint32_t g = 0; g < 16; g++) if (o2[g] != 30u + (g & 3u) * 60u) FAIL("set 2 thread %u read %u, expected %u", g, o2[g], 30u + (g & 3u) * 60u);
    PASS("");
}

// Metal 295: texture buffers (texture_buffer<>) inside an argument buffer, served from heap binding 3: MoltenVK's uniform texel
// buffers (Minecraft 26.x terrain). One set written by a device-made encoder, one struct of two written directly with gpuResourceID.
// (An ARRAY of texture buffers indexed per thread is refused by the translator: NonUniform without its texel-buffer capability.)
static void t_m3_argbuf_texbuf(const char *T) {
    id<MTLLibrary> l = LIB(@"struct TB { texture_buffer<float> tb [[id(0)]]; device uint *out [[id(1)]]; };\n"
        "kernel void ktb(uint g [[thread_position_in_grid]], constant TB &s [[buffer(0)]]) { s.out[g] = uint(s.tb.read(g).r + 0.5); }\n"
        "struct TA { texture_buffer<float> t0; texture_buffer<float> t1; };\n"
        "kernel void kta(uint g [[thread_position_in_grid]], constant TA &a [[buffer(0)]], device uint *o [[buffer(1)]]) {\n"
        "    float v = (g & 1u) ? a.t1.read(g >> 1).g : a.t0.read(g >> 1).g; o[g] = uint(v + 0.5); }\n", T);
    id<MTLComputePipelineState> p = CP3(l, @"ktb", T), p2 = CP3(l, @"kta", T); NEED(p && p2, "no pipeline");
    enum { N = 16 };
    float v[N * 4]; for (int i = 0; i < N; i++) { v[i * 4] = (float)(i * 3 + 1); v[i * 4 + 1] = (float)(100 + i); v[i * 4 + 2] = 0; v[i * 4 + 3] = 1; }
    id<MTLBuffer> vb = [D newBufferWithBytes:v length:sizeof v options:MTLResourceStorageModeShared];
    MTLTextureDescriptor *td = [MTLTextureDescriptor textureBufferDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float width:N resourceOptions:MTLResourceStorageModeShared usage:MTLTextureUsageShaderRead];
    id<MTLTexture> tb = [vb newTextureWithDescriptor:td offset:0 bytesPerRow:N * 16]; NEED(tb, "no texture buffer");
    id<MTLArgumentEncoder> enc = [D newArgumentEncoderWithArguments:@[ AD(MTLDataTypeTexture, 0, 0), AD(MTLDataTypePointer, 1, 0) ]];
    NEED(enc, "the device made no encoder");
    id<MTLBuffer> out = [D newBufferWithLength:N * 4 options:MTLResourceStorageModeShared]; memset(out.contents, 0xcd, N * 4);
    id<MTLBuffer> ab = [D newBufferWithLength:enc.encodedLength options:MTLResourceStorageModeShared];
    [enc setArgumentBuffer:ab offset:0]; [enc setTexture:tb atIndex:0]; [enc setBuffer:out offset:0 atIndex:1];
    BOOL ok = RUN3(^(id<MTLComputeCommandEncoder> e) {
        [e setComputePipelineState:p]; [e setBuffer:ab offset:0 atIndex:0];
        [e useResource:tb usage:MTLResourceUsageRead]; [e useResource:vb usage:MTLResourceUsageRead]; [e useResource:out usage:MTLResourceUsageWrite];
        [e dispatchThreads:MTLSizeMake(N, 1, 1) threadsPerThreadgroup:MTLSizeMake(N, 1, 1)]; }, T);
    NEED(ok, "command buffer 1 failed");
    const uint32_t *o = out.contents;
    for (int i = 0; i < N; i++) if (o[i] != (uint32_t)(i * 3 + 1)) FAIL("encoder set: element %d is %u (0x%x), expected %u", i, o[i], o[i], (uint32_t)(i * 3 + 1));
    // two texture buffers over two halves of the buffer, chosen per thread, IDs written by the CPU
    MTLTextureDescriptor *th = [MTLTextureDescriptor textureBufferDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float width:N / 2 resourceOptions:MTLResourceStorageModeShared usage:MTLTextureUsageShaderRead];
    id<MTLTexture> h0 = [vb newTextureWithDescriptor:th offset:0 bytesPerRow:N / 2 * 16], h1 = [vb newTextureWithDescriptor:th offset:N / 2 * 16 bytesPerRow:N / 2 * 16];
    NEED(h0 && h1, "no half texture buffers");
    uint64_t ids[2] = { h0.gpuResourceID._impl, h1.gpuResourceID._impl };
    id<MTLBuffer> ab2 = [D newBufferWithBytes:ids length:sizeof ids options:MTLResourceStorageModeShared];
    id<MTLBuffer> o2b = [D newBufferWithLength:N * 4 options:MTLResourceStorageModeShared]; memset(o2b.contents, 0xcd, N * 4);
    ok = RUN3(^(id<MTLComputeCommandEncoder> e) {
        [e setComputePipelineState:p2]; [e setBuffer:ab2 offset:0 atIndex:0]; [e setBuffer:o2b offset:0 atIndex:1];
        [e useResource:h0 usage:MTLResourceUsageRead]; [e useResource:h1 usage:MTLResourceUsageRead]; [e useResource:vb usage:MTLResourceUsageRead];
        [e dispatchThreads:MTLSizeMake(N, 1, 1) threadsPerThreadgroup:MTLSizeMake(N, 1, 1)]; }, T);
    NEED(ok, "command buffer 2 failed");
    const uint32_t *o2 = o2b.contents;
    for (uint32_t g = 0; g < N; g++) { uint32_t want = 100u + (g & 1u) * (N / 2) + (g >> 1); if (o2[g] != want) FAIL("array: thread %u read %u, expected %u", g, o2[g], want); }
    PASS("");
}

// bindless: an array of textures in an argument buffer, indexed per thread (non-uniform)
static void t_m3_bindless_array(const char *T) {
    id<MTLLibrary> l = LIB(@"struct AT { array<texture2d<float>, 4> t; };\n"
        "kernel void kat(uint g [[thread_position_in_grid]], constant AT &a [[buffer(0)]], device uint *o [[buffer(1)]]) {\n"
        "    o[g] = uint(a.t[(g * 3u + 1u) & 3u].read(uint2(0, 0)).g * 255.0 + 0.5); }\n"
        "kernel void katu(uint g [[thread_position_in_grid]], constant AT &a [[buffer(0)]], constant uint &k [[buffer(2)]], device uint *o [[buffer(1)]]) {\n"
        "    o[g] = uint(a.t[k].read(uint2(0, 0)).g * 255.0 + 0.5); }\n", T);
    id<MTLComputePipelineState> p = CP3(l, @"kat", T); NEED(p, "no pipeline");
    NSMutableArray<id<MTLTexture>> *t = [NSMutableArray array]; uint64_t ids[4];
    for (int i = 0; i < 4; i++) { uint8_t px[4] = { 0, (uint8_t)(40 + i * 50), 0, 255 }; id<MTLTexture> ti = TEXFILL(MTLPixelFormatRGBA8Unorm, 1, 1, px, 4, T); NEED(ti, "no texture %d", i); [t addObject:ti]; ids[i] = ti.gpuResourceID._impl; }
    id<MTLBuffer> abuf = [D newBufferWithBytes:ids length:sizeof ids options:MTLResourceStorageModeShared];
    id<MTLBuffer> out = [D newBufferWithLength:64 * 4 options:MTLResourceStorageModeShared];
    BOOL ok = RUN3(^(id<MTLComputeCommandEncoder> e) {
        [e setComputePipelineState:p]; [e setBuffer:abuf offset:0 atIndex:0]; [e setBuffer:out offset:0 atIndex:1];
        for (int i = 0; i < 4; i++) [e useResource:t[i] usage:MTLResourceUsageRead];
        [e dispatchThreads:MTLSizeMake(64, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; }, T);
    NEED(ok, "command buffer failed");
    const uint32_t *o = out.contents;
    printf("  [%s] non-uniform index, threads 0..7 read: %u %u %u %u %u %u %u %u\n", T, o[0], o[1], o[2], o[3], o[4], o[5], o[6], o[7]);
    id<MTLComputePipelineState> pu = CP3(l, @"katu", T);
    if (pu) for (uint32_t k = 0; k < 4; k++) {
        id<MTLBuffer> ou = [D newBufferWithLength:16 options:MTLResourceStorageModeShared];
        RUN3(^(id<MTLComputeCommandEncoder> e) { [e setComputePipelineState:pu]; [e setBuffer:abuf offset:0 atIndex:0]; [e setBuffer:ou offset:0 atIndex:1]; [e setBytes:&k length:4 atIndex:2];
            for (id<MTLTexture> x in t) [e useResource:x usage:MTLResourceUsageRead];
            [e dispatchThreads:MTLSizeMake(4, 1, 1) threadsPerThreadgroup:MTLSizeMake(4, 1, 1)]; }, T);
        printf("  [%s] uniform index %u read %u (expected %u)\n", T, k, ((const uint32_t *)ou.contents)[0], 40u + k * 50u);
    }
    for (uint32_t g = 0; g < 64; g++) { uint32_t want = 40u + ((g * 3u + 1u) & 3u) * 50u; if (o[g] != want) FAIL("thread %u read %u, expected %u (texture %u)", g, o[g], want, (g * 3u + 1u) & 3u); }
    PASS("");
}

// argument buffer in a fragment shader (a material: colour buffer pointer + texture)
static void t_m3_argbuf_fragment(const char *T) {
    id<MTLLibrary> l = LIB(@"struct MAT { device const float4 *tint; texture2d<float> t; };\n"
        "fragment float4 fab(V i [[stage_in]], constant MAT &m [[buffer(0)]]) { return m.tint[0] * m.t.read(uint2(0, 0)); }\n", T);
    id<MTLRenderPipelineState> rp = RP(l, @"fsq", @"fab", MTLPixelFormatRGBA8Unorm, nil, T); NEED(rp, "no pipeline");
    float tint[4] = { 1.0f, 0.5f, 0.25f, 1.0f };
    id<MTLBuffer> tb = [D newBufferWithBytes:tint length:sizeof tint options:MTLResourceStorageModeShared];
    uint8_t px[4] = { 200, 200, 200, 255 }; id<MTLTexture> tx = TEXFILL(MTLPixelFormatRGBA8Unorm, 1, 1, px, 4, T); NEED(tx, "no texture");
    uint64_t m[2] = { tb.gpuAddress, tx.gpuResourceID._impl };
    id<MTLBuffer> mb = [D newBufferWithBytes:m length:sizeof m options:MTLResourceStorageModeShared];
    id<MTLTexture> rt = RT();
    BOOL ok = DRAW(PASSD(rt, 0, 0, 0, 1), ^(id<MTLRenderCommandEncoder> e) {
        [e setRenderPipelineState:rp]; [e setFragmentBuffer:mb offset:0 atIndex:0];
        [e useResource:tb usage:MTLResourceUsageRead stages:MTLRenderStageFragment]; [e useResource:tx usage:MTLResourceUsageRead stages:MTLRenderStageFragment];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }, T);
    NEED(ok, "command buffer failed");
    NSData *d = READ(rt, 0, 0, 4, T);
    if (!PX(d, W, 32, 32, 200, 100, 50, 255, 2, NO, T, "material colour")) FAIL("wrong colour");
    PASS("");
}

// mesh shader: a mesh-only pipeline draws a rectangle over the left half
static void t_m3_mesh(const char *T) {
    id<MTLLibrary> l = LIB(@"struct MV { float4 p [[position]]; };\n"
        "using MM = metal::mesh<MV, void, 4, 2, metal::topology::triangle>;\n"
        "[[mesh]] void msh(MM m, uint tid [[thread_index_in_threadgroup]]) {\n"
        "    if (tid != 0) return; m.set_primitive_count(2);\n"
        "    MV v; v.p = float4(-1, -1, 0, 1); m.set_vertex(0, v); v.p = float4(0, -1, 0, 1); m.set_vertex(1, v);\n"
        "    v.p = float4(-1, 1, 0, 1); m.set_vertex(2, v); v.p = float4(0, 1, 0, 1); m.set_vertex(3, v);\n"
        "    m.set_index(0, 0); m.set_index(1, 1); m.set_index(2, 2); m.set_index(3, 1); m.set_index(4, 3); m.set_index(5, 2); }\n"
        "fragment float4 mfs(MV i [[stage_in]]) { return float4(0, 1, 0, 1); }\n", T);
    NEED(l, "no library");
    MTLMeshRenderPipelineDescriptor *md = [MTLMeshRenderPipelineDescriptor new];
    md.meshFunction = [l newFunctionWithName:@"msh"]; md.fragmentFunction = [l newFunctionWithName:@"mfs"];
    md.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
    NSError *err = nil;
    id<MTLRenderPipelineState> rp = [D newRenderPipelineStateWithMeshDescriptor:md options:MTLPipelineOptionNone reflection:nil error:&err];
    NEED(rp, "mesh pipeline failed: %s", err.localizedDescription.UTF8String);
    id<MTLTexture> rt = RT();
    BOOL ok = DRAW(PASSD(rt, 1, 0, 0, 1), ^(id<MTLRenderCommandEncoder> e) {
        [e setRenderPipelineState:rp];
        [e drawMeshThreadgroups:MTLSizeMake(1, 1, 1) threadsPerObjectThreadgroup:MTLSizeMake(1, 1, 1) threadsPerMeshThreadgroup:MTLSizeMake(1, 1, 1)]; }, T);
    NEED(ok, "command buffer failed");
    NSData *d = READ(rt, 0, 0, 4, T);
    if (!PX(d, W, 8, 32, 0, 255, 0, 255, 1, NO, T, "inside the mesh") || !PX(d, W, 56, 32, 255, 0, 0, 255, 1, NO, T, "outside the mesh")) FAIL("wrong coverage");
    PASS("");
}

// mesh shader fed by an object shader (payload decides the colour)
static void t_m3_mesh_object(const char *T) {
    id<MTLLibrary> l = LIB(@"struct MV { float4 p [[position]]; };\n struct PP { float4 c [[flat]]; };\n struct PL { float g; };\n"
        "using MM = metal::mesh<MV, PP, 3, 1, metal::topology::triangle>;\n"
        "[[object]] void obj(object_data PL &pl [[payload]], mesh_grid_properties mg, uint tid [[thread_index_in_threadgroup]]) {\n"
        "    if (tid == 0) { pl.g = 0.5; mg.set_threadgroups_per_grid(uint3(1, 1, 1)); } }\n"
        "[[mesh]] void msh(MM m, const object_data PL &pl [[payload]], uint tid [[thread_index_in_threadgroup]]) {\n"
        "    if (tid != 0) return; m.set_primitive_count(1);\n"
        "    MV v; v.p = float4(-1, -1, 0, 1); m.set_vertex(0, v); v.p = float4(3, -1, 0, 1); m.set_vertex(1, v); v.p = float4(-1, 3, 0, 1); m.set_vertex(2, v);\n"
        "    m.set_index(0, 0); m.set_index(1, 1); m.set_index(2, 2); PP pp; pp.c = float4(0, pl.g, 1, 1); m.set_primitive(0, pp); }\n"
        "struct FI { PP pp; };\n"
        "fragment float4 mfs(FI i [[stage_in]]) { return i.pp.c; }\n", T);
    NEED(l, "no library");
    MTLMeshRenderPipelineDescriptor *md = [MTLMeshRenderPipelineDescriptor new];
    md.objectFunction = [l newFunctionWithName:@"obj"]; md.meshFunction = [l newFunctionWithName:@"msh"]; md.fragmentFunction = [l newFunctionWithName:@"mfs"];
    md.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm; md.payloadMemoryLength = 16;
    NSError *err = nil;
    id<MTLRenderPipelineState> rp = [D newRenderPipelineStateWithMeshDescriptor:md options:MTLPipelineOptionNone reflection:nil error:&err];
    NEED(rp, "object + mesh pipeline failed: %s", err.localizedDescription.UTF8String);
    id<MTLTexture> rt = RT();
    BOOL ok = DRAW(PASSD(rt, 1, 0, 0, 1), ^(id<MTLRenderCommandEncoder> e) {
        [e setRenderPipelineState:rp];
        [e drawMeshThreadgroups:MTLSizeMake(1, 1, 1) threadsPerObjectThreadgroup:MTLSizeMake(1, 1, 1) threadsPerMeshThreadgroup:MTLSizeMake(1, 1, 1)]; }, T);
    NEED(ok, "command buffer failed");
    NSData *d = READ(rt, 0, 0, 4, T);
    if (!PX(d, W, 32, 32, 0, 128, 255, 255, 2, NO, T, "payload colour")) FAIL("wrong colour");
    PASS("");
}

// ray tracing: one triangle in a primitive acceleration structure, an 8x8 grid of rays
static void t_m3_raytrace(const char *T) {
    NEED(D.supportsRaytracing, "supportsRaytracing is NO");
    id<MTLLibrary> l = LIB(@"#include <metal_raytracing>\nusing namespace raytracing;\n"
        "kernel void krt(uint2 g [[thread_position_in_grid]], primitive_acceleration_structure as [[buffer(0)]], device uint *o [[buffer(1)]]) {\n"
        "    ray r; r.origin = float3((g.x + 0.5) / 4.0 - 1.0, (g.y + 0.5) / 4.0 - 1.0, -1.0); r.direction = float3(0, 0, 1); r.min_distance = 0; r.max_distance = 10;\n"
        "    intersector<triangle_data> it; auto h = it.intersect(r, as);\n"
        "    o[g.y * 8 + g.x] = h.type == intersection_type::triangle ? 1000u + uint(h.distance * 100.0 + 0.5) : 0u; }\n", T);
    id<MTLComputePipelineState> p = CP3(l, @"krt", T); NEED(p, "no pipeline");
    float v[9] = { -1, -1, 0,   1.1f, -1, 0,   -1, 1.1f, 0 };   // edges at x + y = 0.1: no ray of the grid lies on one
    id<MTLBuffer> vb = [D newBufferWithBytes:v length:sizeof v options:MTLResourceStorageModeShared];
    MTLAccelerationStructureTriangleGeometryDescriptor *g = [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
    g.vertexBuffer = vb; g.vertexStride = 12; g.triangleCount = 1; g.opaque = YES;
    MTLPrimitiveAccelerationStructureDescriptor *ad = [MTLPrimitiveAccelerationStructureDescriptor descriptor]; ad.geometryDescriptors = @[ g ];
    MTLAccelerationStructureSizes sz = [D accelerationStructureSizesWithDescriptor:ad];
    NEED(sz.accelerationStructureSize > 0, "acceleration structure size 0");
    id<MTLAccelerationStructure> as = [D newAccelerationStructureWithSize:sz.accelerationStructureSize];
    id<MTLBuffer> scratch = [D newBufferWithLength:MAX(sz.buildScratchBufferSize, 256u) options:MTLResourceStorageModePrivate];
    NEED(as && scratch, "no acceleration structure / scratch");
    id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLAccelerationStructureCommandEncoder> ae = [cb accelerationStructureCommandEncoder];
    NEED(ae, "no acceleration structure encoder");
    [ae buildAccelerationStructure:as descriptor:ad scratchBuffer:scratch scratchBufferOffset:0]; [ae endEncoding];
    NEED(COMMIT(cb, T), "build failed");
    id<MTLBuffer> out = [D newBufferWithLength:64 * 4 options:MTLResourceStorageModeShared]; memset(out.contents, 0xcd, 256);
    BOOL ok = RUN3(^(id<MTLComputeCommandEncoder> e) {
        [e setComputePipelineState:p]; [e setAccelerationStructure:as atBufferIndex:0]; [e setBuffer:out offset:0 atIndex:1];
        [e useResource:as usage:MTLResourceUsageRead];
        [e dispatchThreads:MTLSizeMake(8, 8, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)]; }, T);
    NEED(ok, "trace failed");
    const uint32_t *o = out.contents; int hits = 0;
    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) {
        float px = (x + 0.5f) / 4.0f - 1.0f, py = (y + 0.5f) / 4.0f - 1.0f; BOOL in = px + py <= 0.1f;
        uint32_t want = in ? 1100u : 0u;
        if (o[y * 8 + x] != want) FAIL("ray %d,%d returned %u, expected %u (%s)", x, y, o[y * 8 + x], want, in ? "hit at distance 1" : "miss");
        hits += in;
    }
    PASS(" (%d hits, 64 rays)", hits);
}

// function pointers: a visible function table with two functions, picked per thread
static void t_m3_function_table(const char *T) {
    NEED(D.supportsFunctionPointers, "supportsFunctionPointers is NO");
    id<MTLLibrary> l = LIB(@"[[visible]] uint fa(uint x) { return x * 2u; }\n[[visible]] uint fb(uint x) { return x + 100u; }\n"
        "kernel void kft(uint g [[thread_position_in_grid]], visible_function_table<uint(uint)> t [[buffer(0)]], device uint *o [[buffer(1)]]) { o[g] = t[g & 1u](g); }\n", T);
    NEED(l, "no library");
    id<MTLFunction> fa = [l newFunctionWithName:@"fa"], fb = [l newFunctionWithName:@"fb"];
    MTLComputePipelineDescriptor *cd = [MTLComputePipelineDescriptor new]; cd.computeFunction = [l newFunctionWithName:@"kft"];
    MTLLinkedFunctions *lf = [MTLLinkedFunctions linkedFunctions]; lf.functions = @[ fa, fb ]; cd.linkedFunctions = lf;
    NSError *err = nil;
    id<MTLComputePipelineState> p = [D newComputePipelineStateWithDescriptor:cd options:MTLPipelineOptionNone reflection:nil error:&err];
    NEED(p, "pipeline with linked functions failed: %s", err.localizedDescription.UTF8String);
    MTLVisibleFunctionTableDescriptor *td = [MTLVisibleFunctionTableDescriptor visibleFunctionTableDescriptor]; td.functionCount = 2;
    id<MTLVisibleFunctionTable> vt = [p newVisibleFunctionTableWithDescriptor:td]; NEED(vt, "no visible function table");
    id<MTLFunctionHandle> ha = [p functionHandleWithFunction:fa], hb = [p functionHandleWithFunction:fb]; NEED(ha && hb, "no function handles");
    [vt setFunction:ha atIndex:0]; [vt setFunction:hb atIndex:1];
    id<MTLBuffer> out = [D newBufferWithLength:64 * 4 options:MTLResourceStorageModeShared];
    BOOL ok = RUN3(^(id<MTLComputeCommandEncoder> e) {
        [e setComputePipelineState:p]; [e setVisibleFunctionTable:vt atBufferIndex:0]; [e setBuffer:out offset:0 atIndex:1];
        [e dispatchThreads:MTLSizeMake(64, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; }, T);
    NEED(ok, "command buffer failed");
    const uint32_t *o = out.contents;
    for (uint32_t g = 0; g < 64; g++) { uint32_t want = (g & 1u) ? g + 100u : g * 2u; if (o[g] != want) FAIL("thread %u: %u, expected %u", g, o[g], want); }
    PASS("");
}

// MetalFX spatial upscaling 32x32 -> 64x64 of a two-colour image (left half / right half)
static void t_m3_metalfx_spatial(const char *T) {
    if (![MTLFXSpatialScalerDescriptor supportsDevice:D]) FAIL("MTLFXSpatialScalerDescriptor supportsDevice: NO");
    MTLFXSpatialScalerDescriptor *sd = [MTLFXSpatialScalerDescriptor new];
    sd.inputWidth = 32; sd.inputHeight = 32; sd.outputWidth = 64; sd.outputHeight = 64;
    sd.colorTextureFormat = MTLPixelFormatRGBA8Unorm; sd.outputTextureFormat = MTLPixelFormatRGBA8Unorm; sd.colorProcessingMode = MTLFXSpatialScalerColorProcessingModePerceptual;
    id<MTLFXSpatialScaler> sc = [sd newSpatialScalerWithDevice:D]; NEED(sc, "no spatial scaler");
    uint8_t px[32 * 32 * 4];
    for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) { uint8_t *q = px + (y * 32 + x) * 4; q[0] = x < 16 ? 200 : 20; q[1] = 60; q[2] = x < 16 ? 20 : 220; q[3] = 255; }
    MTLTextureDescriptor *id_ = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:32 height:32 mipmapped:NO];
    id_.usage = sc.colorTextureUsage | MTLTextureUsageShaderRead; id_.storageMode = MTLStorageModePrivate;
    id<MTLTexture> in = TEXD(id_);
    MTLTextureDescriptor *od = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:64 height:64 mipmapped:NO];
    od.usage = sc.outputTextureUsage | MTLTextureUsageShaderRead; od.storageMode = MTLStorageModePrivate;
    id<MTLTexture> outT = TEXD(od); NEED(in && outT, "no textures");
    id<MTLBuffer> b = [D newBufferWithBytes:px length:sizeof px options:MTLResourceStorageModeShared];
    id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
    [bl copyFromBuffer:b sourceOffset:0 sourceBytesPerRow:32 * 4 sourceBytesPerImage:sizeof px sourceSize:MTLSizeMake(32, 32, 1) toTexture:in destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
    [bl endEncoding];
    sc.colorTexture = in; sc.outputTexture = outT; sc.inputContentWidth = 32; sc.inputContentHeight = 32;
    [sc encodeToCommandBuffer:cb];
    NEED(COMMIT(cb, T), "command buffer failed");
    NSData *d = READ(outT, 0, 0, 4, T);
    if (!PX(d, 64, 8, 32, 200, 60, 20, 255, 12, NO, T, "left half") || !PX(d, 64, 56, 32, 20, 60, 220, 255, 12, NO, T, "right half")) FAIL("wrong colours");
    PASS("");
}

// fast resource loading: MTLIOCommandQueue reads a file straight into a buffer
static void t_m3_io_load(const char *T) {
    NSString *path = [NSTemporaryDirectory() stringByAppendingPathComponent:@"n48-m3io.bin"];
    enum { N = 1 << 16 }; NSMutableData *src = [NSMutableData dataWithLength:N];
    uint32_t *w = src.mutableBytes; for (int i = 0; i < N / 4; i++) w[i] = (uint32_t)i * 2654435761u;
    NEED([src writeToFile:path atomically:YES], "cannot write %s", path.UTF8String);
    NSError *err = nil;
    MTLIOCommandQueueDescriptor *qd = [MTLIOCommandQueueDescriptor new];
    id<MTLIOCommandQueue> iq = [D newIOCommandQueueWithDescriptor:qd error:&err]; NEED(iq, "no IO queue: %s", err.localizedDescription.UTF8String);
    id<MTLIOFileHandle> fh = [D newIOFileHandleWithURL:[NSURL fileURLWithPath:path] error:&err]; NEED(fh, "no IO file handle: %s", err.localizedDescription.UTF8String);
    id<MTLBuffer> b = [D newBufferWithLength:N + 64 options:MTLResourceStorageModeShared]; memset(b.contents, 0xcd, b.length);
    id<MTLIOCommandBuffer> icb = [iq commandBuffer];
    [icb loadBuffer:b offset:64 size:N sourceHandle:fh sourceHandleOffset:0];
    [icb commit]; [icb waitUntilCompleted];
    [[NSFileManager defaultManager] removeItemAtPath:path error:nil];
    NEED(icb.status == MTLIOStatusComplete, "IO command buffer status %ld error %s", (long)icb.status, icb.error.localizedDescription.UTF8String ?: "none");
    if (memcmp((const char *)b.contents + 64, src.bytes, N)) FAIL("the loaded bytes differ from the file");
    if (((const uint8_t *)b.contents)[63] != 0xcd) FAIL("wrote before its offset");
    PASS("");
}

// [[barycentric_coord]] in a fragment shader: the coordinates themselves at two pixels, and against the same weights interpolated from the vertices
static void t_m3_barycentric(const char *T) {
    printf("  [%s] device answers supportsShaderBarycentricCoordinates %d\n", T, D.supportsShaderBarycentricCoordinates);
    id<MTLLibrary> l = LIB(@"struct VB { float4 p [[position]]; float3 c; };\n"
        "vertex VB vbary(uint vid [[vertex_id]]) { V v = mk(vid); VB o; o.p = v.p; o.c = float3(vid == 0, vid == 1, vid == 2); return o; }\n"
        "fragment float4 fbary(VB i [[stage_in]], float3 b [[barycentric_coord]]) { return float4(b, 1); }\n"
        "fragment float4 fbdiff(VB i [[stage_in]], float3 b [[barycentric_coord]]) { return float4(saturate(abs(b - i.c) * 255.0), 1); }\n"
        "struct VW { float4 p [[position]]; float3 c; float3 n [[center_no_perspective]]; };\n"
        "vertex VW vbw(uint vid [[vertex_id]]) { V v = mk(vid); VW o; float w = vid == 0 ? 1.0 : (vid == 1 ? 3.0 : 0.5); o.p = v.p * w; o.c = float3(vid == 0, vid == 1, vid == 2); o.n = o.c; return o; }\n"
        "fragment float4 fbw(VW i [[stage_in]], float3 b [[barycentric_coord]]) { return float4(saturate(abs(b - i.c) * 255.0), 1); }\n"
        "fragment float4 fbwn(VW i [[stage_in]], float3 b [[barycentric_coord, center_no_perspective]]) { return float4(saturate(abs(b - i.n) * 255.0), 1); }\n", T);
    NEED(l, "no library (the compiler refused [[barycentric_coord]])");
    id<MTLRenderPipelineState> rp = RP(l, @"vbary", @"fbary", MTLPixelFormatRGBA8Unorm, nil, T); NEED(rp, "no pipeline");
    id<MTLRenderPipelineState> rd = RP(l, @"vbary", @"fbdiff", MTLPixelFormatRGBA8Unorm, nil, T); NEED(rd, "no pipeline (diff)");
    id<MTLTexture> rt = RT(), rt2 = RT();
    BOOL ok = DRAW(PASSD(rt, 0, 0, 1, 1), ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:rp]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }, T)
           && DRAW(PASSD(rt2, 0, 0, 1, 1), ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:rd]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }, T);
    NEED(ok, "command buffer failed");
    NSData *d = READ(rt, 0, 0, 4, T), *d2 = READ(rt2, 0, 0, 4, T);
    // triangle (-1,-1) (3,-1) (-1,3): b1 = (x + 1) / 4, b2 = (y + 1) / 4 in NDC; pixel (32,32) -> 0.5 0.254 0.246, pixel (8,56) -> 0.875 0.066 0.059
    BOOL good = PX(d, W, 32, 32, 128, 65, 63, 255, 2, NO, T, "coordinates at the centre") && PX(d, W, 8, 56, 223, 17, 15, 255, 2, NO, T, "coordinates near a corner");
    int worst = 0;
    const uint8_t *q = d2.bytes;
    for (NSUInteger i = 0; d2 && i < (NSUInteger)W * H; i++) for (int c = 0; c < 3; c++) if (q[i * 4 + c] > worst) worst = q[i * 4 + c];
    printf("  [%s] largest difference to the interpolated weights: %d / 255 of 1/255\n", T, worst);
    // perspective (w 1 / 3 / 0.5): [[barycentric_coord]] against a perspective varying, center_no_perspective against a no-perspective one
    int worstP[2] = { 0, 0 };
    NSString *fs[2] = { @"fbw", @"fbwn" };
    for (int k = 0; k < 2; k++) {
        id<MTLRenderPipelineState> pk = RP(l, @"vbw", fs[k], MTLPixelFormatRGBA8Unorm, nil, T); NEED(pk, "no pipeline (%s)", fs[k].UTF8String);
        id<MTLTexture> rk = RT();
        NEED(DRAW(PASSD(rk, 0, 0, 1, 1), ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:pk]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }, T), "command buffer failed");
        NSData *dk = READ(rk, 0, 0, 4, T); const uint8_t *qk = dk.bytes; int covered = 0;
        for (NSUInteger i = 0; dk && i < (NSUInteger)W * H; i++) { if (qk[i * 4 + 2] == 255 && qk[i * 4] == 0 && qk[i * 4 + 1] == 0) continue; covered++; for (int c = 0; c < 3; c++) if (qk[i * 4 + c] > worstP[k]) worstP[k] = qk[i * 4 + c]; }
        printf("  [%s] %s: largest difference %d / 255 of 1/255 over %d covered pixels\n", T, k ? "center_no_perspective" : "perspective", worstP[k], covered);
    }
    if (!good) FAIL("wrong coordinates");
    if (worst > 2) FAIL("coordinates differ from the interpolated weights (%d)", worst);
    if (worstP[0] > 2 || worstP[1] > 2) FAIL("perspective coordinates differ (%d / %d)", worstP[0], worstP[1]);
    PASS("");
}

// dynamic libraries: a dynamic library with a helper, an executable library compiled against it, linked at pipeline time
// (preloaded, kept alive in the process, written to a file and read back), and a fragment shader calling it
static void t_m3_dynamic_library(const char *T) {
    printf("  [%s] device answers supportsDynamicLibraries %d supportsRenderDynamicLibraries %d\n", T, D.supportsDynamicLibraries, D.supportsRenderDynamicLibraries);
    NEED(D.supportsDynamicLibraries, "supportsDynamicLibraries is NO");
    NSError *err = nil;
    NSString *dir = NSTemporaryDirectory(), *path = [dir stringByAppendingPathComponent:@"n48-m3dyn.metallib"];
    MTLCompileOptions *dopt = [MTLCompileOptions new]; dopt.libraryType = MTLLibraryTypeDynamic; dopt.installName = path;
    id<MTLLibrary> dl = [D newLibraryWithSource:@"#include <metal_stdlib>\nusing namespace metal;\n"
        "static uint triple(uint x) { return x * 3u; }\n"
        "uint dyn_f(uint x) { return triple(x) + 10u; }\n"
        "float4 dyn_colour(float2 uv) { return float4(uv.x, 0.25, 1.0 - uv.x, 1.0); }\n" options:dopt error:&err];
    NEED(dl, "dynamic library compile failed: %s", err.localizedDescription.UTF8String);
    id<MTLDynamicLibrary> dyn = [D newDynamicLibrary:dl error:&err];
    NEED(dyn, "newDynamicLibrary failed: %s", err.localizedDescription.UTF8String);
    MTLCompileOptions *xopt = [MTLCompileOptions new]; xopt.libraries = @[ dyn ];
    NSString *decl = @"#include <metal_stdlib>\nusing namespace metal;\nuint dyn_f(uint x);\nfloat4 dyn_colour(float2 uv);\n";
    id<MTLLibrary> xl = [D newLibraryWithSource:[decl stringByAppendingString:@"kernel void kdyn(uint g [[thread_position_in_grid]], device uint *o [[buffer(0)]]) { o[g] = dyn_f(g); }\n"] options:xopt error:&err];
    NEED(xl, "executable library compile failed: %s", err.localizedDescription.UTF8String);
    id<MTLFunction> k = [xl newFunctionWithName:@"kdyn"]; NEED(k, "no kdyn");
    // three ways to the library: preloaded, found in the process, read back from the file
    NEED([dyn serializeToURL:[NSURL fileURLWithPath:path] error:&err], "serializeToURL failed: %s", err.localizedDescription.UTF8String);
    id<MTLDynamicLibrary> back = [D newDynamicLibraryWithURL:[NSURL fileURLWithPath:path] error:&err];
    NEED(back, "newDynamicLibraryWithURL failed: %s", err.localizedDescription.UTF8String);
    NSArray *ways = @[ @[ dyn ], @[], @[ back ] ];
    const char *names[3] = { "preloaded", "in process", "from file" };
    for (int w = 0; w < 3; w++) {
        MTLComputePipelineDescriptor *cd = [MTLComputePipelineDescriptor new]; cd.computeFunction = k; cd.preloadedLibraries = ways[w];
        id<MTLComputePipelineState> p = [D newComputePipelineStateWithDescriptor:cd options:MTLPipelineOptionNone reflection:nil error:&err];
        NEED(p, "%s: pipeline failed: %s", names[w], err.localizedDescription.UTF8String);
        id<MTLBuffer> out = [D newBufferWithLength:256 * 4 options:MTLResourceStorageModeShared]; memset(out.contents, 0, out.length);
        NEED(RUN3(^(id<MTLComputeCommandEncoder> e) { [e setComputePipelineState:p]; [e setBuffer:out offset:0 atIndex:0];
            [e dispatchThreads:MTLSizeMake(256, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; }, T), "%s: command buffer failed", names[w]);
        const uint32_t *o = out.contents;
        for (uint32_t g = 0; g < 256; g++) if (o[g] != g * 3u + 10u) FAIL("%s: thread %u: %u, expected %u", names[w], g, o[g], g * 3u + 10u);
        printf("  [%s] %s: 256 threads right\n", T, names[w]);
    }
    [[NSFileManager defaultManager] removeItemAtPath:path error:nil];
    if (!D.supportsRenderDynamicLibraries) PASS(" (compute only: supportsRenderDynamicLibraries NO)");
    id<MTLLibrary> rl = [D newLibraryWithSource:[[kPre stringByAppendingString:@"float4 dyn_colour(float2 uv);\n"] stringByAppendingString:@"fragment float4 fdyn(V i [[stage_in]]) { return dyn_colour(i.uv); }\n"] options:xopt error:&err];
    NEED(rl, "render library compile failed: %s", err.localizedDescription.UTF8String);
    id<MTLRenderPipelineState> rp = RP(rl, @"fsq", @"fdyn", MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.fragmentPreloadedLibraries = @[ dyn ]; }, T);
    NEED(rp, "no render pipeline");
    id<MTLTexture> rt = RT();
    NEED(DRAW(PASSD(rt, 0, 0, 0, 1), ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:rp]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }, T), "command buffer failed");
    NSData *d = READ(rt, 0, 0, 4, T);
    // uv.x = (x + 0.5) / 64: pixel 8 -> 0.133, pixel 56 -> 0.883
    if (!PX(d, W, 8, 32, 34, 64, 221, 255, 3, NO, T, "left") || !PX(d, W, 56, 32, 225, 64, 30, 255, 3, NO, T, "right")) FAIL("wrong colours from the dynamic library");
    PASS("");
}

// raster order groups: 64 overlapping full-screen triangles in one draw, each adding 1 to a read-write texture texel
// (read, add, write); ordered by [[raster_order_group(0)]] every texel ends at exactly 64
static void t_m3_raster_order_groups(const char *T) {
    printf("  [%s] device answers areRasterOrderGroupsSupported %d\n", T, D.rasterOrderGroupsSupported);
    if (!getenv("N48T_FORCE")) NEED(D.rasterOrderGroupsSupported, "areRasterOrderGroupsSupported is NO");
    id<MTLLibrary> l = LIB(@"fragment float4 frog(V i [[stage_in]], texture2d<uint, access::read_write> t [[texture(0), raster_order_group(0)]]) {\n"
        "  uint2 p = uint2(i.p.xy); uint v = t.read(p).x; t.write(uint4(v + 1u, 0, 0, 0), p); return float4(0); }\n", T);
    NEED(l, "no library");
    id<MTLRenderPipelineState> rp = RP(l, @"fsq", @"frog", MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.colorAttachments[0].writeMask = MTLColorWriteMaskNone; }, T);
    NEED(rp, "no pipeline");
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Uint width:W height:H mipmapped:NO];
    td.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; td.storageMode = MTLStorageModeShared;
    id<MTLTexture> acc = TEXD(td); NEED(acc, "no texture");
    uint32_t zero[W * H]; memset(zero, 0, sizeof zero); [acc replaceRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0 withBytes:zero bytesPerRow:W * 4];
    id<MTLTexture> rt = RT();
    NEED(DRAW(PASSD(rt, 0, 0, 0, 1), ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:rp]; [e setFragmentTexture:acc atIndex:0];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3 instanceCount:64]; }, T), "command buffer failed");
    uint32_t got[W * H]; [acc getBytes:got bytesPerRow:W * 4 fromRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0];
    int bad = 0; uint32_t lo = 999, hi = 0;
    for (int i = 0; i < W * H; i++) { if (got[i] != 64) bad++; if (got[i] < lo) lo = got[i]; if (got[i] > hi) hi = got[i]; }
    printf("  [%s] texels %d..%u..%u, %d of %d not 64\n", T, 0, lo, hi, bad, W * H);
    if (bad) FAIL("%d texels lost updates (min %u)", bad, lo);
    PASS("");
}

// programmable sample positions: a 4x MSAA rectangle whose right edge runs through the middle of pixel column 32 (x = 32.5);
// all four samples at x = 1/16 cover that pixel fully, at x = 15/16 not at all, the standard positions half
static void t_m3_sample_positions(const char *T) {
    printf("  [%s] device answers areProgrammableSamplePositionsSupported %d\n", T, D.programmableSamplePositionsSupported);
    MTLSamplePosition def[4]; [D getDefaultSamplePositions:def count:4];
    printf("  [%s] default 4x: (%.3f %.3f) (%.3f %.3f) (%.3f %.3f) (%.3f %.3f)\n", T, def[0].x, def[0].y, def[1].x, def[1].y, def[2].x, def[2].y, def[3].x, def[3].y);
    NEED(D.programmableSamplePositionsSupported, "areProgrammableSamplePositionsSupported is NO");
    id<MTLLibrary> l = LIB(@"vertex float4 vsp(uint vid [[vertex_id]]) { const float2 q[6] = { float2(-1, -1), float2(0.015625, -1), float2(-1, 1), float2(-1, 1), float2(0.015625, -1), float2(0.015625, 1) }; return float4(q[vid], 0, 1); }\n"
        "fragment float4 fsp() { return float4(1, 0, 0, 1); }\n", T);
    NEED(l, "no library");
    id<MTLRenderPipelineState> rp = RP(l, @"vsp", @"fsp", MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.rasterSampleCount = 4; }, T); NEED(rp, "no pipeline");
    MTLTextureDescriptor *md = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:H mipmapped:NO];
    md.textureType = MTLTextureType2DMultisample; md.sampleCount = 4; md.usage = MTLTextureUsageRenderTarget; md.storageMode = MTLStorageModePrivate;
    const float xs[3] = { 1.0f / 16.0f, 15.0f / 16.0f, -1 };
    const int want[3] = { 255, 0, 128 }; const char *what[3] = { "all at x 1/16", "all at x 15/16", "standard" };
    for (int k = 0; k < 3; k++) {
        id<MTLTexture> ms = TEXD(md), rt = RT(); NEED(ms && rt, "no textures");
        MTLRenderPassDescriptor *pd = PASSD(ms, 0, 0, 0, 1); pd.colorAttachments[0].resolveTexture = rt; pd.colorAttachments[0].storeAction = MTLStoreActionMultisampleResolve;
        if (xs[k] >= 0) { MTLSamplePosition p[4]; for (int i = 0; i < 4; i++) p[i] = MTLSamplePositionMake(xs[k], (i * 4 + 2) / 16.0f); [pd setSamplePositions:p count:4]; }
        NEED(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:rp]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6]; }, T), "command buffer failed");
        NSData *d = READ(rt, 0, 0, 4, T); const uint8_t *q = d.bytes;
        printf("  [%s] %s: pixel 31 = %u, pixel 32 = %u, pixel 33 = %u (want 255, %d, 0)\n", T, what[k], q[(10 * W + 31) * 4], q[(10 * W + 32) * 4], q[(10 * W + 33) * 4], want[k]);
        if (q[(10 * W + 31) * 4] != 255 || q[(10 * W + 33) * 4] != 0 || abs((int)q[(10 * W + 32) * 4] - want[k]) > 2) FAIL("%s: wrong coverage of pixel 32 (%u)", what[k], q[(10 * W + 32) * 4]);
    }
    PASS("");
}

// programmable sample positions and DEPTH: pass 1 writes depth 0.25 into the left rect (edge x = 32.5) of a 4x depth texture
// (stored), pass 2 loads it and draws a full-screen quad at depth 0.5 (Less, no write). Pixel 32 keeps red where its samples
// were inside the rect in pass 1: all at x 1/16 -> red 255, all at x 15/16 -> green 255, standard -> half/half.
static void t_m3_sample_positions_depth(const char *T) {
    NEED(D.programmableSamplePositionsSupported, "areProgrammableSamplePositionsSupported is NO");
    id<MTLLibrary> l = LIB(@"struct VD { float4 p [[position]]; float4 c; };\n"
        "vertex VD vspd(uint vid [[vertex_id]], constant float4 &k [[buffer(0)]]) { const float2 q[6] = { float2(-1, -1), float2(1, -1), float2(-1, 1), float2(-1, 1), float2(1, -1), float2(1, 1) };\n"
        "  float2 v = q[vid]; if (k.x > 0 && v.x > 0) v.x = 0.015625; VD o; o.p = float4(v, k.y, 1); o.c = k.x > 0 ? float4(1, 0, 0, 1) : float4(0, 1, 0, 1); return o; }\n"
        "fragment float4 fspd(VD i [[stage_in]]) { return i.c; }\n", T);
    NEED(l, "no library");
    id<MTLRenderPipelineState> rp = RP(l, @"vspd", @"fspd", MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.rasterSampleCount = 4; d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float; }, T); NEED(rp, "no pipeline");
    id<MTLDepthStencilState> dw = DS(MTLCompareFunctionLess, YES), dr = DS(MTLCompareFunctionLess, NO); NEED(dw && dr, "no depth state");
    MTLTextureDescriptor *md = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:H mipmapped:NO];
    md.textureType = MTLTextureType2DMultisample; md.sampleCount = 4; md.usage = MTLTextureUsageRenderTarget; md.storageMode = MTLStorageModePrivate;
    MTLTextureDescriptor *zd = [md copy]; zd.pixelFormat = MTLPixelFormatDepth32Float;
    const float xs[3] = { 1.0f / 16.0f, 15.0f / 16.0f, -1 };
    const int wantR[3] = { 255, 0, 128 }; const char *what[3] = { "all at x 1/16", "all at x 15/16", "standard" };
    int bad = 0;
    for (int k = 0; k < 3; k++) {
        id<MTLTexture> ms = TEXD(md), z = TEXD(zd), rt = RT(); NEED(ms && z && rt, "no textures");
        MTLSamplePosition p[4]; for (int i = 0; i < 4; i++) p[i] = MTLSamplePositionMake(xs[k], (i * 4 + 2) / 16.0f);
        MTLRenderPassDescriptor *p1 = PASSD(ms, 0, 0, 0, 1);
        p1.depthAttachment.texture = z; p1.depthAttachment.loadAction = MTLLoadActionClear; p1.depthAttachment.clearDepth = 1; p1.depthAttachment.storeAction = MTLStoreActionStore;
        if (xs[k] >= 0) [p1 setSamplePositions:p count:4];
        static const float kr[4] = { 1, 0.25f, 0, 0 }, kf[4] = { 0, 0.5f, 0, 0 };
        NEED(DRAW(p1, ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:rp]; [e setDepthStencilState:dw]; [e setVertexBytes:kr length:16 atIndex:0]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6]; }, T), "pass 1 failed");
        MTLRenderPassDescriptor *p2 = PASSD(ms, 0, 0, 0, 1); p2.colorAttachments[0].loadAction = MTLLoadActionLoad;
        p2.colorAttachments[0].resolveTexture = rt; p2.colorAttachments[0].storeAction = MTLStoreActionMultisampleResolve;
        p2.depthAttachment.texture = z; p2.depthAttachment.loadAction = MTLLoadActionLoad; p2.depthAttachment.storeAction = MTLStoreActionDontCare;
        if (xs[k] >= 0) [p2 setSamplePositions:p count:4];
        NEED(DRAW(p2, ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:rp]; [e setDepthStencilState:dr]; [e setVertexBytes:kf length:16 atIndex:0]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6]; }, T), "pass 2 failed");
        NSData *d = READ(rt, 0, 0, 4, T); const uint8_t *q = d.bytes; const uint8_t *a = q + (10 * W + 31) * 4, *b = q + (10 * W + 32) * 4, *c = q + (10 * W + 33) * 4;
        printf("  [%s] %s: pixel 31 = %u,%u pixel 32 = %u,%u pixel 33 = %u,%u (red,green; want 255,0 / %d,%d / 0,255)\n", T, what[k], a[0], a[1], b[0], b[1], c[0], c[1], wantR[k], 255 - wantR[k]);
        if (a[0] != 255 || a[1] != 0 || c[0] != 0 || c[1] != 255 || abs((int)b[0] - wantR[k]) > 2 || abs((int)b[1] - (255 - wantR[k])) > 2) bad++;
    }
    if (bad) FAIL("%d of 3 cases wrong at the depth edge", bad);
    PASS("");
}

// pull-model interpolation: u = window x / 64 across the target, read back as (value * 64 - pixel x):
// at_center 0.5, at_offset(0, 0) 0 (Metal offsets start at the pixel's upper-left corner), at_offset(0.75, 0.25) 0.75,
// at_sample(1) of a 4x pass 0.875 (standard position), at_centroid of a covered pixel 0.5, no_perspective at_center 0.5
static void t_m3_pull_model(const char *T) {
    printf("  [%s] device answers supportsPullModelInterpolation %d\n", T, D.supportsPullModelInterpolation);
    if (!getenv("N48T_FORCE")) NEED(D.supportsPullModelInterpolation, "supportsPullModelInterpolation is NO");
    id<MTLLibrary> l = LIB(@"struct VP { float4 p [[position]]; float u; float v [[center_no_perspective]]; };\n"
        "vertex VP vpm(uint vid [[vertex_id]]) { V v = mk(vid); VP o; o.p = v.p; o.u = v.uv.x; o.v = v.uv.x; return o; }\n"
        "struct FP { float4 p [[position]]; interpolant<float, interpolation::perspective> u; interpolant<float, interpolation::no_perspective> v; };\n"
        "fragment half4 fpm(FP i [[stage_in]]) { float x = floor(i.p.x);\n"
        "  return half4(i.u.interpolate_at_center() * 64 - x, i.u.interpolate_at_offset(float2(0, 0)) * 64 - x, i.u.interpolate_at_offset(float2(0.75, 0.25)) * 64 - x, i.v.interpolate_at_center() * 64 - x); }\n"
        "fragment half4 fpm4(FP i [[stage_in]]) { float x = floor(i.p.x);\n"
        "  return half4(i.u.interpolate_at_sample(1) * 64 - x, i.u.interpolate_at_centroid() * 64 - x, i.u.interpolate_at_sample(2) * 64 - x, 1); }\n", T);
    NEED(l, "no library");
    id<MTLRenderPipelineState> p1 = RP(l, @"vpm", @"fpm", MTLPixelFormatRGBA16Float, nil, T); NEED(p1, "no pipeline");
    id<MTLRenderPipelineState> p4 = RP(l, @"vpm", @"fpm4", MTLPixelFormatRGBA16Float, ^(MTLRenderPipelineDescriptor *d) { d.rasterSampleCount = 4; }, T); NEED(p4, "no 4x pipeline");
    id<MTLTexture> r1 = TEX(MTLPixelFormatRGBA16Float, W, H, MTLTextureUsageRenderTarget), r4 = TEX(MTLPixelFormatRGBA16Float, W, H, MTLTextureUsageRenderTarget);
    MTLTextureDescriptor *md = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float width:W height:H mipmapped:NO];
    md.textureType = MTLTextureType2DMultisample; md.sampleCount = 4; md.usage = MTLTextureUsageRenderTarget; md.storageMode = MTLStorageModePrivate;
    id<MTLTexture> ms = TEXD(md); NEED(r1 && r4 && ms, "no textures");
    MTLRenderPassDescriptor *pd4 = PASSD(ms, 0, 0, 0, 0); pd4.colorAttachments[0].resolveTexture = r4; pd4.colorAttachments[0].storeAction = MTLStoreActionMultisampleResolve;
    NEED(DRAW(PASSD(r1, 0, 0, 0, 0), ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:p1]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }, T)
         && DRAW(pd4, ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:p4]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }, T), "command buffer failed");
    NSData *d1 = READ(r1, 0, 0, 8, T), *d4 = READ(r4, 0, 0, 8, T); NEED(d1 && d4, "no read-back");
    const __fp16 *a = d1.bytes, *b = d4.bytes;
    const float want1[4] = { 0.5f, 0.0f, 0.75f, 0.5f }, want4[3] = { 0.875f, 0.5f, 0.125f };
    const char *n1[4] = { "at_center", "at_offset(0,0)", "at_offset(0.75,0.25)", "no_perspective at_center" }, *n4[3] = { "at_sample(1)", "at_centroid", "at_sample(2)" };
    float worst = 0; int bad = 0;
    for (int px = 4; px < 60; px += 9) {
        const __fp16 *q1 = a + (size_t)(20 * W + px) * 4, *q4 = b + (size_t)(20 * W + px) * 4;
        if (px == 4) printf("  [%s] pixel 4: %s %.3f, %s %.3f, %s %.3f, %s %.3f | %s %.3f, %s %.3f, %s %.3f\n", T, n1[0], (float)q1[0], n1[1], (float)q1[1], n1[2], (float)q1[2], n1[3], (float)q1[3], n4[0], (float)q4[0], n4[1], (float)q4[1], n4[2], (float)q4[2]);
        for (int c = 0; c < 4; c++) { float e = fabsf((float)q1[c] - want1[c]); if (e > worst) worst = e; if (e > 0.07f) bad++; }
        for (int c = 0; c < 3; c++) { float e = fabsf((float)q4[c] - want4[c]); if (e > worst) worst = e; if (e > 0.07f) bad++; }
    }
    printf("  [%s] largest error %.3f pixel\n", T, worst);
    if (bad) FAIL("%d values off by more than 0.07 pixel (largest %.3f)", bad, worst);
    PASS("");
}

// Metal 4 placement sparse buffer (Metal 260): a 16-tile buffer (64 KiB tiles) on a 4-tile Placement heap.
// step 1: tiles 1, 3 -> heap tiles 0, 1; fill the whole buffer with 0xA0 (unmapped tiles drop the writes) -> 1, 3 = A0, rest 0.
// step 2: unmap tile 1, tile 5 -> heap tile 0 (still holds A0) -> 3, 5 = A0, 1 = 0.
// step 3: copyBufferMappings tile 3 of the buffer -> tile 0 of a second buffer -> second buffer tile 0 = A0, tile 1 = 0.
static BOOL m4ps_run(id<MTL4CommandQueue> q, id<MTLSharedEvent> ev, uint64_t *val, void (^enc)(id<MTL4ComputeCommandEncoder> e), const char *T) API_AVAILABLE(macos(26.0)) {
    id<MTL4CommandAllocator> al = [D newCommandAllocator]; id<MTL4CommandBuffer> cb = [D newCommandBuffer];
    if (!al || !cb) { printf("  [%s] no MTL4 allocator / command buffer\n", T); return NO; }
    [cb beginCommandBufferWithAllocator:al]; id<MTL4ComputeCommandEncoder> e = [cb computeCommandEncoder];
    if (!e) { printf("  [%s] no MTL4 compute encoder\n", T); return NO; }
    enc(e); [e endEncoding]; [cb endCommandBuffer];
    id<MTL4CommandBuffer> a[1] = { cb }; [q commit:a count:1]; *val += 1; [q signalEvent:ev value:*val];
    if (![ev waitUntilSignaledValue:*val timeoutMS:5000]) { printf("  [%s] event %llu not signalled in 5 s\n", T, *val); return NO; }
    return YES;
}
static void t_m4_placement_sparse(const char *T) {
    if (@available(macOS 26.4, *)) {
        printf("  [%s] device answers supportsPlacementSparse %d\n", T, D.supportsPlacementSparse);
        NEED(D.supportsPlacementSparse, "supportsPlacementSparse is NO");
        const NSUInteger P = 65536, N = 16;
        id<MTL4CommandQueue> q = [D newMTL4CommandQueue]; NEED(q, "no MTL4 queue");
        MTLHeapDescriptor *hd = [MTLHeapDescriptor new]; hd.type = MTLHeapTypePlacement; hd.storageMode = MTLStorageModePrivate; hd.size = 4 * P;
        hd.maxCompatiblePlacementSparsePageSize = MTLSparsePageSize64;
        id<MTLHeap> heap = [D newHeapWithDescriptor:hd]; NEED(heap, "no placement heap");
        id<MTLBuffer> sb = [D newBufferWithLength:N * P options:MTLResourceStorageModePrivate placementSparsePageSize:MTLSparsePageSize64];
        id<MTLBuffer> sb2 = [D newBufferWithLength:2 * P options:MTLResourceStorageModePrivate placementSparsePageSize:MTLSparsePageSize64];
        id<MTLBuffer> rb = [D newBufferWithLength:N * P options:MTLResourceStorageModeShared];
        NEED(sb && sb2 && rb, "no sparse / readback buffer");
        MTLResidencySetDescriptor *rd = [MTLResidencySetDescriptor new]; NSError *err = nil;
        id<MTLResidencySet> rs = [D newResidencySetWithDescriptor:rd error:&err];
        if (rs) { [rs addAllocation:sb]; [rs addAllocation:sb2]; [rs addAllocation:rb]; [rs addAllocation:heap]; [rs commit]; [q addResidencySet:rs]; }
        id<MTLSharedEvent> ev = [D newSharedEvent]; uint64_t val = 0; NEED(ev, "no shared event");
        int bad = 0;
        const char *names[3] = { "step 1 (map 1, 3; fill)", "step 2 (unmap 1, map 5)", "step 3 (copy mapping to a 2nd buffer)" };
        for (int step = 0; step < 3; step++) {
            if (step == 0) { MTL4UpdateSparseBufferMappingOperation o[2] = { { MTLSparseTextureMappingModeMap, NSMakeRange(1, 1), 0 }, { MTLSparseTextureMappingModeMap, NSMakeRange(3, 1), 1 } };
                [q updateBufferMappings:sb heap:heap operations:o count:2]; }
            if (step == 1) { MTL4UpdateSparseBufferMappingOperation o[2] = { { MTLSparseTextureMappingModeUnmap, NSMakeRange(1, 1), 0 }, { MTLSparseTextureMappingModeMap, NSMakeRange(5, 1), 0 } };
                [q updateBufferMappings:sb heap:heap operations:o count:2]; }
            if (step == 2) { MTL4CopySparseBufferMappingOperation c[1] = { { NSMakeRange(3, 1), 0 } }; [q copyBufferMappingsFromBuffer:sb toBuffer:sb2 operations:c count:1]; }
            memset(rb.contents, 0x55, N * P);
            id<MTLBuffer> src = step == 2 ? sb2 : sb; const NSUInteger n = step == 2 ? 2 : N;
            NEED(m4ps_run(q, ev, &val, ^(id<MTL4ComputeCommandEncoder> e) {
                if (step == 0) { [e fillBuffer:sb range:NSMakeRange(0, N * P) value:0xA0]; [e barrierAfterEncoderStages:MTLStageBlit beforeEncoderStages:MTLStageBlit visibilityOptions:MTL4VisibilityOptionDevice]; }
                [e copyFromBuffer:src sourceOffset:0 toBuffer:rb destinationOffset:0 size:n * P]; }, T), "command buffer failed");
            const uint8_t *r = rb.contents; printf("  [%s] %s:", T, names[step]);
            for (NSUInteger t = 0; t < n; t++) {
                const uint8_t v = r[t * P + 77]; BOOL mixed = NO; for (NSUInteger k = 0; k < P; k += 4096) mixed |= r[t * P + k] != v;
                const BOOL on = (step == 0 && (t == 1 || t == 3)) || (step == 1 && (t == 3 || t == 5)) || (step == 2 && t == 0);
                printf(" %lu=%02x%s", (unsigned long)t, v, mixed ? "*" : ""); if (v != (on ? 0xA0 : 0) || mixed) bad++;
            }
            printf("\n");
        }
        if (bad) FAIL("%d tile(s) wrong", bad);
        PASS("");
    } else { SKIP("needs macOS 26.4"); }
}

// Metal 4 placement sparse texture (Metal 261): 512x512 RGBA8, 10 levels, 64 KiB pages (128x128 tiles, mip tail from level 3 on this GPU).
// Map level-0 tiles (0,0), (2,1) and the mip tail; fill level 0 and the tail levels by blit (unmapped tiles drop the writes);
// a kernel then sparse_sample()s and sparse_read()s every level-0 tile centre, level 1 (unmapped), level 4 and level 9 (tail):
// mapped = colour + resident, unmapped = 0 + not resident. Last: unmap tile (2,1) -> it reads 0 / not resident again.
static void t_m4_placement_sparse_texture(const char *T) {
    if (@available(macOS 26.4, *)) {
        NEED(D.supportsPlacementSparse, "supportsPlacementSparse is NO");
        const NSUInteger P = 65536, S = 512;
        const MTLSize ts = [D sparseTileSizeWithTextureType:MTLTextureType2D pixelFormat:MTLPixelFormatRGBA8Unorm sampleCount:1 sparsePageSize:MTLSparsePageSize64];
        printf("  [%s] tile for RGBA8 2D, 64 KiB pages: %lux%lux%lu\n", T, (unsigned long)ts.width, (unsigned long)ts.height, (unsigned long)ts.depth);
        NEED(ts.width == 128 && ts.height == 128 && ts.depth == 1, "unexpected tile size");
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:S height:S mipmapped:YES];
        td.storageMode = MTLStorageModePrivate; td.usage = MTLTextureUsageShaderRead; td.placementSparsePageSize = MTLSparsePageSize64;
        id<MTLTexture> t = [D newTextureWithDescriptor:td]; NEED(t, "no placement sparse texture");
        printf("  [%s] texture: sparseTextureTier %ld, isSparse %d, firstMipmapInTail %lu, tailSizeInBytes %lu, levels %lu\n", T, (long)t.sparseTextureTier, t.isSparse,
               (unsigned long)t.firstMipmapInTail, (unsigned long)t.tailSizeInBytes, (unsigned long)t.mipmapLevelCount);
        const NSUInteger tl = t.firstMipmapInTail;
        NEED(tl >= 2 && tl <= 4 && t.tailSizeInBytes > 0 && t.tailSizeInBytes <= P, "unexpected mip tail");
        id<MTL4CommandQueue> q = [D newMTL4CommandQueue]; NEED(q, "no MTL4 queue");
        MTLHeapDescriptor *hd = [MTLHeapDescriptor new]; hd.type = MTLHeapTypePlacement; hd.storageMode = MTLStorageModePrivate; hd.size = 4 * P;
        hd.maxCompatiblePlacementSparsePageSize = MTLSparsePageSize64;
        id<MTLHeap> heap = [D newHeapWithDescriptor:hd]; NEED(heap, "no placement heap");
        id<MTLSharedEvent> ev = [D newSharedEvent]; uint64_t val = 0; NEED(ev, "no shared event");
        MTL4UpdateSparseTextureMappingOperation o[3] = {
            { MTLSparseTextureMappingModeMap, MTLRegionMake2D(0, 0, 1, 1), 0, 0, 0 },
            { MTLSparseTextureMappingModeMap, MTLRegionMake2D(2, 1, 1, 1), 0, 0, 1 },
            { MTLSparseTextureMappingModeMap, MTLRegionMake2D(0, 0, 1, 1), tl, 0, 2 } };
        [q updateTextureMappings:t heap:heap operations:o count:3];
        NEED(m4ps_run(q, ev, &val, ^(id<MTL4ComputeCommandEncoder> e) { (void)e; }, T), "mapping command buffer failed");
        // fill: level 0 = (204,102,51,255), levels 4..9 = (51,153,255,255)
        id<MTLBuffer> src = [D newBufferWithLength:S * S * 4 options:MTLResourceStorageModeShared]; NEED(src, "no fill buffer");
        uint32_t *px = src.contents; for (NSUInteger i = 0; i < S * S; i++) px[i] = 0xFF3366CCu;
        id<MTLBuffer> src2 = [D newBufferWithLength:128 * 128 * 4 options:MTLResourceStorageModeShared]; NEED(src2, "no tail fill buffer");
        px = src2.contents; for (NSUInteger i = 0; i < 128 * 128; i++) px[i] = 0xFFFF9933u;
        id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
        [bl copyFromBuffer:src sourceOffset:0 sourceBytesPerRow:S * 4 sourceBytesPerImage:S * S * 4 sourceSize:MTLSizeMake(S, S, 1) toTexture:t destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
        for (NSUInteger lv = tl; lv < 10; lv++) { const NSUInteger e = S >> lv;
            [bl copyFromBuffer:src2 sourceOffset:0 sourceBytesPerRow:e * 4 sourceBytesPerImage:e * e * 4 sourceSize:MTLSizeMake(e, e, 1) toTexture:t destinationSlice:0 destinationLevel:lv destinationOrigin:MTLOriginMake(0, 0, 0)]; }
        [bl endEncoding]; NEED(COMMIT(cb, T), "fill failed");
        id<MTLLibrary> l = LIB(@"kernel void kst(texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]], device float4 *o [[buffer(0)]], device uint *r [[buffer(1)]], uint g [[thread_position_in_grid]]) {\n"
            "  uint lv = g < 16 ? 0 : (g == 16 ? 1 : (g == 17 ? 4 : 9)); uint sz = 512 >> lv;\n"
            "  uint2 p = g < 16 ? uint2((g & 3) * 128 + 64, (g >> 2) * 128 + 64) : uint2(sz / 2, sz / 2);\n"
            "  sparse_color<float4> a = t.sparse_sample(s, (float2(p) + 0.5) / float(sz), level(float(lv)));\n"
            "  sparse_color<float4> b = t.sparse_read(p, lv);\n"
            "  o[g * 2] = a.value(); o[g * 2 + 1] = b.value(); r[g] = (a.resident() ? 1u : 0u) | (b.resident() ? 2u : 0u); }\n", T);
        NEED(l, "no library");
        id<MTLComputePipelineState> cp = CP(l, @"kst", T); NEED(cp, "no pipeline");
        id<MTLSamplerState> sm = SAMP(^(MTLSamplerDescriptor *d) { d.minFilter = d.magFilter = MTLSamplerMinMagFilterNearest; d.mipFilter = MTLSamplerMipFilterNearest; });
        id<MTLBuffer> ob = [D newBufferWithLength:19 * 2 * 16 options:MTLResourceStorageModeShared], rb = [D newBufferWithLength:19 * 4 options:MTLResourceStorageModeShared];
        NEED(ob && rb && sm, "no output buffers / sampler");
        int bad = 0;
        for (int round = 0; round < 2; round++) {
            if (round == 1) {
                MTL4UpdateSparseTextureMappingOperation u[1] = { { MTLSparseTextureMappingModeUnmap, MTLRegionMake2D(2, 1, 1, 1), 0, 0, 0 } };
                [q updateTextureMappings:t heap:heap operations:u count:1];
                NEED(m4ps_run(q, ev, &val, ^(id<MTL4ComputeCommandEncoder> e) { (void)e; }, T), "unmap command buffer failed");
            }
            memset(ob.contents, 0x7F, ob.length); memset(rb.contents, 0xEE, rb.length);
            NEED(COMPUTE(^(id<MTLComputeCommandEncoder> e) { [e setComputePipelineState:cp]; [e setTexture:t atIndex:0]; [e setSamplerState:sm atIndex:0];
                [e setBuffer:ob offset:0 atIndex:0]; [e setBuffer:rb offset:0 atIndex:1]; [e dispatchThreads:MTLSizeMake(19, 1, 1) threadsPerThreadgroup:MTLSizeMake(19, 1, 1)]; }, T), "kernel failed");
            const float *f = ob.contents; const uint32_t *r = rb.contents;
            printf("  [%s] %s resident bits (sample|read<<1), level-0 tiles row by row:", T, round ? "after unmapping (2,1):" : "mapped (0,0), (2,1), tail:");
            for (int g = 0; g < 19; g++) {
                const BOOL on = g == 0 || (g == 6 && round == 0) || g >= 17;
                const float *a = f + g * 8, *b = f + g * 8 + 4;
                const float wr = g >= 17 ? 0.2f : 0.8f, wg = g >= 17 ? 0.6f : 0.4f;
                BOOL ok = r[g] == (on ? 3u : 0u);
                for (int k = 0; k < 2; k++) { const float *c = k ? b : a;
                    if (on) ok &= fabsf(c[0] - wr) < 0.01f && fabsf(c[1] - wg) < 0.01f && fabsf(c[3] - 1) < 0.01f;
                    else ok &= c[0] == 0 && c[1] == 0 && c[2] == 0 && c[3] == 0; }
                printf("%s%u%s", g == 16 ? " | level 1: " : g == 17 ? " | level 4: " : g == 18 ? " | level 9: " : g == 0 ? " " : (g % 4 == 0 ? " / " : ""), r[g], ok ? "" : "!");
                if (!ok) { bad++; if (bad <= 4) printf("\n  [%s]   slot %d: sample %.3f,%.3f,%.3f,%.3f read %.3f,%.3f,%.3f,%.3f resident bits %u (want %s)\n  ", T, g, a[0], a[1], a[2], a[3], b[0], b[1], b[2], b[3], r[g], on ? "3, colour" : "0, zeros"); }
            }
            printf("\n");
        }
        if (bad) FAIL("%d slot(s) wrong", bad);
        PASS("");
    } else { SKIP("needs macOS 26.4"); }
}

// Metal 262: primitive motion blur. One triangle moving between two keyframes (z 0 -> 2, x 0 -> +1 over time 0..2), an 8x8 grid
// of rays at four times (before the start, two inside, after the end); distance, barycentrics and facing against the analytic
// answer and a static triangle; a vanishing end border; the same structure as an instance next to a static one.
static id<MTLAccelerationStructure> mb_build(MTLAccelerationStructureDescriptor *ad, const char *T) {
    MTLAccelerationStructureSizes sz = [D accelerationStructureSizesWithDescriptor:ad];
    if (!sz.accelerationStructureSize) return nil;
    id<MTLAccelerationStructure> as = [D newAccelerationStructureWithSize:sz.accelerationStructureSize];
    id<MTLBuffer> scratch = [D newBufferWithLength:MAX(sz.buildScratchBufferSize, 256u) options:MTLResourceStorageModePrivate];
    if (!as || !scratch) return nil;
    id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLAccelerationStructureCommandEncoder> ae = [cb accelerationStructureCommandEncoder];
    if (!ae) return nil;
    [ae buildAccelerationStructure:as descriptor:ad scratchBuffer:scratch scratchBufferOffset:0]; [ae endEncoding];
    return COMMIT(cb, T) ? as : nil;
}
static void t_m3_motion_blur(const char *T) {
    NEED(D.supportsRaytracing, "supportsRaytracing is NO");
    NEED(D.supportsPrimitiveMotionBlur, "supportsPrimitiveMotionBlur is NO");
#define MB_RAY "    ray r; r.origin = float3((g.x + 0.5) / 4.0 - 1.0, (g.y + 0.5) / 4.0 - 1.0, -1.0); r.direction = float3(0, 0, 1); r.min_distance = 0; r.max_distance = 10;\n" \
               "    float time = float(g.z) * 1.2 - 1.0; uint i = (g.z * 8 + g.y) * 8 + g.x;\n"
    id<MTLLibrary> l = LIB(@"#include <metal_raytracing>\nusing namespace raytracing;\n"
        "kernel void kmb(uint3 g [[thread_position_in_grid]], acceleration_structure<primitive_motion> as [[buffer(0)]], device uint *o [[buffer(1)]], device float2 *bc [[buffer(2)]]) {\n"
        MB_RAY
        "    intersector<triangle_data, primitive_motion> it; auto h = it.intersect(r, as, time);\n"
        "    bool hit = h.type == intersection_type::triangle;\n"
        "    o[i] = hit ? 1000u + uint(h.distance * 100.0 + 0.5) + (h.triangle_front_facing ? 10000u : 0u) : 0u; bc[i] = hit ? h.triangle_barycentric_coord : float2(-1.0); }\n"
        "kernel void kms(uint3 g [[thread_position_in_grid]], primitive_acceleration_structure as [[buffer(0)]], device uint *o [[buffer(1)]], device float2 *bc [[buffer(2)]]) {\n"
        MB_RAY
        "    intersector<triangle_data> it; auto h = it.intersect(r, as); time = 0;\n"
        "    bool hit = h.type == intersection_type::triangle;\n"
        "    o[i] = hit ? 1000u + uint(h.distance * 100.0 + 0.5) + (h.triangle_front_facing ? 10000u : 0u) : 0u; bc[i] = hit ? h.triangle_barycentric_coord : float2(-1.0); }\n"
        "kernel void kmi(uint3 g [[thread_position_in_grid]], acceleration_structure<instancing, primitive_motion> as [[buffer(0)]], device uint *o [[buffer(1)]]) {\n"
        MB_RAY
        "    intersector<triangle_data, instancing, primitive_motion> it; auto h = it.intersect(r, as, 0xFF, time);\n"
        "    o[i] = h.type == intersection_type::triangle ? 1000u + uint(h.distance * 100.0 + 0.5) + 10000u * (h.instance_id + 1u) : 0u; }\n", T);
#undef MB_RAY
    id<MTLComputePipelineState> pm = CP3(l, @"kmb", T), ps = CP3(l, @"kms", T), pi = CP3(l, @"kmi", T); NEED(pm && ps && pi, "no pipeline");
    // vertex 0 is unused: the triangles are indexed 1, 2, 3
    float k0[12] = { 9, 9, 9,   -1, -1, 0,   1.1f, -1, 0,   -1, 1.1f, 0 }, k1[12] = { 9, 9, 9,   0, -1, 2,   2.1f, -1, 2,   0, 1.1f, 2 };
    uint16_t ix[3] = { 1, 2, 3 };
    id<MTLBuffer> b0 = [D newBufferWithBytes:k0 length:sizeof k0 options:MTLResourceStorageModeShared], b1 = [D newBufferWithBytes:k1 length:sizeof k1 options:MTLResourceStorageModeShared];
    id<MTLBuffer> ib = [D newBufferWithBytes:ix length:sizeof ix options:MTLResourceStorageModeShared];
    MTLMotionKeyframeData *d0 = [MTLMotionKeyframeData data], *d1 = [MTLMotionKeyframeData data]; d0.buffer = b0; d1.buffer = b1;
    MTLAccelerationStructureMotionTriangleGeometryDescriptor *mg = [MTLAccelerationStructureMotionTriangleGeometryDescriptor descriptor];
    mg.vertexBuffers = @[ d0, d1 ]; mg.vertexStride = 12; mg.triangleCount = 1; mg.indexBuffer = ib; mg.indexType = MTLIndexTypeUInt16; mg.opaque = YES;
    MTLPrimitiveAccelerationStructureDescriptor *md = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
    md.geometryDescriptors = @[ mg ]; md.motionKeyframeCount = 2; md.motionStartTime = 0; md.motionEndTime = 2;
    id<MTLAccelerationStructure> am = mb_build(md, T); NEED(am, "motion build failed");
    md.motionEndBorderMode = MTLMotionBorderModeVanish;
    id<MTLAccelerationStructure> av = mb_build(md, T); NEED(av, "motion build (vanish) failed");
    // three keyframes: the third one at z = 6 with the x of the second
    float k2[12] = { 9, 9, 9,   0, -1, 6,   2.1f, -1, 6,   0, 1.1f, 6 };
    id<MTLBuffer> b2 = [D newBufferWithBytes:k2 length:sizeof k2 options:MTLResourceStorageModeShared];
    MTLMotionKeyframeData *d2 = [MTLMotionKeyframeData data]; d2.buffer = b2;
    mg.vertexBuffers = @[ d0, d1, d2 ]; md.motionKeyframeCount = 3; md.motionEndBorderMode = MTLMotionBorderModeClamp;
    id<MTLAccelerationStructure> a3 = mb_build(md, T); NEED(a3, "motion build (3 keyframes) failed");
    MTLAccelerationStructureTriangleGeometryDescriptor *sg = [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
    sg.vertexBuffer = b0; sg.vertexStride = 12; sg.triangleCount = 1; sg.indexBuffer = ib; sg.indexType = MTLIndexTypeUInt16; sg.opaque = YES;
    MTLPrimitiveAccelerationStructureDescriptor *sd = [MTLPrimitiveAccelerationStructureDescriptor descriptor]; sd.geometryDescriptors = @[ sg ];
    id<MTLAccelerationStructure> ast = mb_build(sd, T); NEED(ast, "static build failed");
    // instance 0: the static triangle pushed back to z = 5; instance 1: the motion triangle shifted by x - 0.5
    MTLAccelerationStructureInstanceDescriptor inst[2]; memset(inst, 0, sizeof inst);
    for (int i = 0; i < 2; i++) { inst[i].transformationMatrix.columns[0].x = 1; inst[i].transformationMatrix.columns[1].y = 1; inst[i].transformationMatrix.columns[2].z = 1; inst[i].mask = 0xFF; inst[i].options = MTLAccelerationStructureInstanceOptionOpaque; inst[i].accelerationStructureIndex = (uint32_t)i; }
    inst[0].transformationMatrix.columns[3].z = 5; inst[1].transformationMatrix.columns[3].x = -0.5f;
    id<MTLBuffer> instb = [D newBufferWithBytes:inst length:sizeof inst options:MTLResourceStorageModeShared];
    MTLInstanceAccelerationStructureDescriptor *id2 = [MTLInstanceAccelerationStructureDescriptor descriptor];
    id2.instancedAccelerationStructures = @[ ast, am ]; id2.instanceCount = 2; id2.instanceDescriptorBuffer = instb;
    id<MTLAccelerationStructure> ai = mb_build(id2, T); NEED(ai, "instance build failed");

    id<MTLBuffer> out = [D newBufferWithLength:256 * 4 options:MTLResourceStorageModeShared], bc = [D newBufferWithLength:256 * 8 options:MTLResourceStorageModeShared];
    BOOL (^trace)(id<MTLComputePipelineState>, id<MTLAccelerationStructure>, NSArray *) = ^BOOL(id<MTLComputePipelineState> p, id<MTLAccelerationStructure> as, NSArray *kids) {
        memset(out.contents, 0xcd, out.length); memset(bc.contents, 0xcd, bc.length);
        return RUN3(^(id<MTLComputeCommandEncoder> e) {
            [e setComputePipelineState:p]; [e setAccelerationStructure:as atBufferIndex:0]; [e setBuffer:out offset:0 atIndex:1]; if (p != pi) [e setBuffer:bc offset:0 atIndex:2];
            [e useResource:as usage:MTLResourceUsageRead]; for (id k in kids) [e useResource:k usage:MTLResourceUsageRead];
            [e dispatchThreads:MTLSizeMake(8, 8, 4) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)]; }, T);
    };
    const uint32_t *o = out.contents; const float *uv = bc.contents;
    // the static triangle says what "front facing" is for this winding
    NEED(trace(ps, ast, nil), "static trace failed");
    NEED(o[0] % 10000 == 1100, "static triangle: ray 0,0 returned %u", o[0]);
    const uint32_t face = o[0] / 10000 * 10000;
    static const float S[4] = { 0, 0.1f, 0.7f, 1 };   // the times -1, 0.2, 1.4, 2.6 inside 0..2, clamped
    static const float SH3[4] = { 0, 0.2f, 1, 1 }, DZ3[4] = { 0, 0.4f, 3.6f, 6 };   // three keyframes: 0.1 -> 0.2 of the first span, 0.7 -> 0.4 of the second
    static const char *const PASSES[3] = { "clamp", "vanish", "3 keyframes" };
    for (int pass = 0; pass < 3; pass++) {
        NEED(trace(pm, pass == 0 ? am : pass == 1 ? av : a3, nil), "motion trace failed");
        int hits = 0;
        for (int z = 0; z < 4; z++) for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) {
            const float px = (x + 0.5f) / 4.0f - 1.0f, py = (y + 0.5f) / 4.0f - 1.0f, sh = pass == 2 ? SH3[z] : S[z], dz = pass == 2 ? DZ3[z] : 2 * S[z], qx = px - sh; const int i = (z * 8 + y) * 8 + x;
            BOOL in = qx >= -1 && qx + py <= 0.1f && !(pass == 1 && z == 3);
            uint32_t want = in ? 1000u + (uint32_t)((1 + dz) * 100 + 0.5f) + face : 0u;
            if (o[i] != want) FAIL("%s: ray %d,%d time %d returned %u, expected %u", PASSES[pass], x, y, z, o[i], want);
            if (in) { const float u = (qx + 1) / 2.1f, v = (py + 1) / 2.1f; hits++;
                if (fabsf(uv[i * 2] - u) > 2e-3f || fabsf(uv[i * 2 + 1] - v) > 2e-3f) FAIL("%s: ray %d,%d time %d barycentrics %.4f,%.4f, expected %.4f,%.4f", PASSES[pass], x, y, z, uv[i * 2], uv[i * 2 + 1], u, v); }
        }
        NEED(hits > 40, "only %d hits", hits);
    }
    NEED(trace(pi, ai, @[ ast, am ]), "instance trace failed");
    int moving = 0, still = 0;
    for (int z = 0; z < 4; z++) for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) {
        const float px = (x + 0.5f) / 4.0f - 1.0f, py = (y + 0.5f) / 4.0f - 1.0f, s = S[z], qx = px + 0.5f - s; const int i = (z * 8 + y) * 8 + x;
        const BOOL m = qx >= -1 && qx + py <= 0.1f, st = px + py <= 0.1f;
        uint32_t want = m ? 21000u + (uint32_t)((1 + 2 * s) * 100 + 0.5f) : st ? 11600u : 0u;
        if (o[i] != want) FAIL("instances: ray %d,%d time %d returned %u, expected %u", x, y, z, o[i], want);
        moving += m; still += !m && st;
    }
    PASS(" (facing %s, %d moving + %d static instance hits)", face ? "front" : "back", moving, still);
}

// Metal 263: vertex amplification (two views). A: one draw into a 2-layer target, view i to layer i (render-target-array-index
// offsets); B: an indexed draw into one target, view i to viewport / scissor i (left / right half). The views tell themselves
// apart by [[amplification_id]] in both stages; [[amplification_count]] must read 2.
static void t_m3_vertex_amplification(const char *T) {
    NEED([D supportsVertexAmplificationCount:2], "supportsVertexAmplificationCount:2 is NO");
    id<MTLLibrary> l = LIB(@"struct VA { float4 p [[position]]; float4 c; };\n"
        "vertex VA vamp(uint vid [[vertex_id]], uint amp [[amplification_id]], uint cnt [[amplification_count]]) { V v = mk(vid); VA o; o.p = v.p;\n"
        "    o.c = float4(amp == 0 ? 1.0 : 0.0, amp == 1 ? 1.0 : 0.0, cnt == 2 ? 1.0 : 0.0, 1.0); return o; }\n"
        "fragment float4 famp(VA i [[stage_in]], uint amp [[amplification_id]]) { return float4(i.c.rgb, amp == 0 ? 1.0 : 0.5); }\n", T);
    id<MTLRenderPipelineState> p = RP(l, @"vamp", @"famp", MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) {
        d.maxVertexAmplificationCount = 2; d.inputPrimitiveTopology = MTLPrimitiveTopologyClassTriangle; }, T);
    NEED(p, "no pipeline");
    MTLTextureDescriptor *ad = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:H mipmapped:NO];
    ad.textureType = MTLTextureType2DArray; ad.arrayLength = 2; ad.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead; ad.storageMode = MTLStorageModePrivate;
    id<MTLTexture> a = TEXD(ad); NEED(a, "no 2D array render target");
    MTLRenderPassDescriptor *pd = PASSD(a, 0, 0, 0, 0); pd.renderTargetArrayLength = 2;
    CHECK(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) {
        MTLVertexAmplificationViewMapping m[2] = { { .viewportArrayIndexOffset = 0, .renderTargetArrayIndexOffset = 0 }, { .viewportArrayIndexOffset = 0, .renderTargetArrayIndexOffset = 1 } };
        [e setRenderPipelineState:p]; [e setVertexAmplificationCount:2 viewMappings:m]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }, T));
    CHECK(PX(READ(a, 0, 0, 4, T), W, 30, 30, 255, 0, 255, 255, 1, NO, T, "layers: view 0 -> layer 0") & PX(READ(a, 0, 1, 4, T), W, 30, 30, 0, 255, 255, 128, 1, NO, T, "layers: view 1 -> layer 1"));
    id<MTLTexture> c = RT();
    uint16_t ix[3] = { 0, 1, 2 }; id<MTLBuffer> ib = [D newBufferWithBytes:ix length:sizeof ix options:MTLResourceStorageModeShared];
    CHECK(DRAW(PASSD(c, 0, 0, 0, 0), ^(id<MTLRenderCommandEncoder> e) {
        MTLViewport vp[2] = { { 0, 0, W / 2, H, 0, 1 }, { W / 2, 0, W / 2, H, 0, 1 } }; MTLScissorRect sr[2] = { { 0, 0, W / 2, H }, { W / 2, 0, W / 2, H } };
        MTLVertexAmplificationViewMapping m[2] = { { .viewportArrayIndexOffset = 0, .renderTargetArrayIndexOffset = 0 }, { .viewportArrayIndexOffset = 1, .renderTargetArrayIndexOffset = 0 } };
        [e setRenderPipelineState:p]; [e setViewports:vp count:2]; [e setScissorRects:sr count:2]; [e setVertexAmplificationCount:2 viewMappings:m];
        [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:3 indexType:MTLIndexTypeUInt16 indexBuffer:ib indexBufferOffset:0]; }, T));
    NSData *d = READ(c, 0, 0, 4, T);
    CHECK(PX(d, W, 10, 30, 255, 0, 255, 255, 1, NO, T, "viewports: view 0 -> left") & PX(d, W, 50, 30, 0, 255, 255, 128, 1, NO, T, "viewports: view 1 -> right"));
    PASS("");
}

// Metal 264: buffers above 1 GiB. maxBufferLength follows the kernel's largest GTT BO (0.1.127: 3.5 GiB). A Private and a Shared buffer
// of maxBufferLength each: a kernel reads and writes words at the start, the middle and the LAST word; the Shared one is checked by the
// CPU both ways. With an older kernel maxBufferLength stays 1 GiB and the same checks run at 1 GiB.
static void t_m3_large_buffer(const char *T) {
    const NSUInteger L = D.maxBufferLength, words = L / 4;
    NEED(L >= (1ull << 30), "maxBufferLength %lu MiB below 1 GiB", (unsigned long)(L >> 20));
    id<MTLLibrary> l = LIB(@"kernel void kbig(device uint *b [[buffer(0)]], constant uint *ix [[buffer(1)]], device uint *o [[buffer(2)]], uint t [[thread_position_in_grid]]) {\n"
        "    o[t] = b[ix[t]]; b[ix[t]] = 0xA0000000u + t; }\n", T);
    id<MTLComputePipelineState> p = CP3(l, @"kbig", T); NEED(p, "no pipeline");
    const uint32_t ix[4] = { 0, (uint32_t)(words / 2 + 3), (uint32_t)(words - 2), (uint32_t)(words - 1) };
    id<MTLBuffer> ib = [D newBufferWithBytes:ix length:sizeof ix options:MTLResourceStorageModeShared], ob = [D newBufferWithLength:16 options:MTLResourceStorageModeShared];
    BOOL (^run)(id<MTLBuffer>) = ^BOOL(id<MTLBuffer> b) { return RUN3(^(id<MTLComputeCommandEncoder> e) {
        [e setComputePipelineState:p]; [e setBuffer:b offset:0 atIndex:0]; [e setBuffer:ib offset:0 atIndex:1]; [e setBuffer:ob offset:0 atIndex:2];
        [e dispatchThreads:MTLSizeMake(4, 1, 1) threadsPerThreadgroup:MTLSizeMake(4, 1, 1)]; }, T); };
    const uint32_t *o = ob.contents;
    @autoreleasepool {   // Private: write, then read back what was written
        id<MTLBuffer> pb = [D newBufferWithLength:L options:MTLResourceStorageModePrivate]; NEED(pb, "no Private buffer of %lu MiB", (unsigned long)(L >> 20));
        NEED(run(pb) && run(pb), "Private dispatch failed");
        for (int t = 0; t < 4; t++) if (o[t] != 0xA0000000u + t) FAIL("Private %lu MiB: word %u read %08x, expected %08x", (unsigned long)(L >> 20), ix[t], o[t], 0xA0000000u + t);
    }
    @autoreleasepool {   // Shared: CPU -> GPU -> CPU
        id<MTLBuffer> sb = [D newBufferWithLength:L options:MTLResourceStorageModeShared]; NEED(sb && sb.contents, "no Shared buffer of %lu MiB", (unsigned long)(L >> 20));
        uint32_t *w = sb.contents; for (int t = 0; t < 4; t++) w[ix[t]] = 0x5000u + t;
        NEED(run(sb), "Shared dispatch failed");
        for (int t = 0; t < 4; t++) {
            if (o[t] != 0x5000u + t) FAIL("Shared %lu MiB: GPU read word %u as %08x, expected %08x", (unsigned long)(L >> 20), ix[t], o[t], 0x5000u + t);
            if (w[ix[t]] != 0xA0000000u + t) FAIL("Shared %lu MiB: CPU read word %u as %08x, expected %08x", (unsigned long)(L >> 20), ix[t], w[ix[t]], 0xA0000000u + t);
        }
    }
    PASS(" (maxBufferLength %lu MiB: Private + Shared, last word included)", (unsigned long)(L >> 20));
}

// Metal 265: Metal 4 machine learning. A network from an .mtlpackage (MetalFX's own denoiser net, a system file) runs through
// MTL4MachineLearningPipelineState + MTL4MachineLearningCommandEncoder with tensors bound by resource ID; the result must equal a
// direct MPSGraph run of the same package. Phase B: compute fill -> network -> compute copy in ONE command buffer (order holds).
static uint32_t m4ml_hash(const void *b, NSUInteger bytes) { const uint16_t *h = b; uint32_t s = 0; for (NSUInteger k = 0; k < bytes / 2; k++) s = s * 31 + h[k]; return s; }
static BOOL m4ml_reference(NSURL *pkg, NSString *fn, NSArray *shape, uint16_t half, uint32_t *hash, const char *T) {
    @try {
        MPSGraphCompilationDescriptor *cd = [MPSGraphCompilationDescriptor new]; cd.waitForCompilationCompletion = YES;
        MPSGraphExecutable *e = [[MPSGraphExecutable alloc] initWithMPSGraphPackageAtURL:pkg compilationDescriptor:cd];
        MPSGraphDevice *gd = [MPSGraphDevice deviceWithMTLDevice:D];
        NSArray *is = ((id (*)(id, SEL, id))objc_msgSend)(e, NSSelectorFromString(@"getInputShapesForFunction:"), fn);
        if (shape) is = @[ [[MPSGraphShapedType alloc] initWithShape:shape dataType:((MPSGraphShapedType *)is[0]).dataType] ];
        id entry = ((id (*)(id, SEL, id, id))objc_msgSend)([NSClassFromString(@"MPSGraphExecutableEntryPoint") alloc], NSSelectorFromString(@"initWithEntryFunctionName:inputTypes:"), fn, is);
        NSError *err = nil; (void)((BOOL (*)(id, SEL, id, id, id, NSError **))objc_msgSend)(e, NSSelectorFromString(@"specializeWithDevice:entryPoints:compilationDescriptor:error:"), gd, @[ entry ], cd, &err);
        NSMutableArray *in = [NSMutableArray array];
        for (MPSGraphShapedType *t in is) { NSUInteger n = 1; for (NSNumber *x in t.shape) n *= x.unsignedIntegerValue; NSMutableData *d = [NSMutableData dataWithLength:n * 2]; uint16_t *h = d.mutableBytes; for (NSUInteger k = 0; k < n; k++) h[k] = half;
            [in addObject:[[MPSGraphTensorData alloc] initWithDevice:gd data:d shape:t.shape dataType:t.dataType]]; }
        NSArray<MPSGraphTensorData *> *r = [e runWithMTLCommandQueue:Q inputsArray:in resultsArray:nil executionDescriptor:nil];
        if (r.count != 1) { printf("  [%s] reference run returned %lu results\n", T, (unsigned long)r.count); return NO; }
        NSUInteger n = 1; for (NSNumber *x in r[0].shape) n *= x.unsignedIntegerValue; NSMutableData *o = [NSMutableData dataWithLength:n * 2]; [[r[0] mpsndarray] readBytes:o.mutableBytes strideBytes:nil];
        *hash = m4ml_hash(o.bytes, n * 2); return YES;
    } @catch (NSException *x) { printf("  [%s] reference run threw: %s\n", T, x.reason.UTF8String); return NO; }
}
static void t_m4_machine_learning(const char *T) {
    if (@available(macOS 26.0, *)) {
        NSURL *u = [NSURL fileURLWithPath:getenv("N48_MLPKG") ? @(getenv("N48_MLPKG")) : @"/System/Library/Frameworks/MetalFX.framework/Versions/A/Resources/dbf.mtlpackage"];
        NEED([[NSFileManager defaultManager] fileExistsAtPath:u.path], "no sample .mtlpackage (MetalFX dbf)");
        NSError *err = nil; id<MTLLibrary> lib = [D newLibraryWithURL:u error:&err]; NEED(lib.functionNames.count, "no machine-learning library: %s", err.localizedDescription.UTF8String ?: "?");
        NSString *fn = lib.functionNames[0];
        id<MTL4Compiler> comp = [D newCompilerWithDescriptor:[MTL4CompilerDescriptor new] error:&err]; NEED(comp, "no MTL4 compiler");
        MTL4LibraryFunctionDescriptor *fd = [MTL4LibraryFunctionDescriptor new]; fd.name = fn; fd.library = lib;
        MTL4MachineLearningPipelineDescriptor *pd = [MTL4MachineLearningPipelineDescriptor new]; pd.machineLearningFunctionDescriptor = fd;
        id<MTL4MachineLearningPipelineState> ps = [comp newMachineLearningPipelineStateWithDescriptor:pd error:&err]; NEED(ps, "no machine-learning pipeline: %s", err.localizedDescription.UTF8String ?: "?");
        NSArray<id<MTLBinding>> *bs = ps.reflection.bindings; NEED(bs.count == 2, "reflection has %lu bindings, expected 2", (unsigned long)bs.count);
        id<MTLBuffer> buf[3] = { nil, nil, nil }; id<MTLTensor> ten[2] = { nil, nil }; NSUInteger bytes[2] = { 0, 0 };
        for (int i = 0; i < 2; i++) {
            id<MTLTensorBinding> tb = (id<MTLTensorBinding>)bs[i]; NEED(tb.type == MTLBindingTypeTensor && tb.index == (NSUInteger)i && tb.dimensions.rank > 1 && tb.tensorDataType == MTLTensorDataTypeFloat16, "binding %d is not a float16 tensor at index %d", i, i);
            NSUInteger rank = tb.dimensions.rank; NSInteger st[16]; NSUInteger n = 1; for (NSUInteger k = 0; k < rank; k++) { st[k] = (NSInteger)n; n *= (NSUInteger)[tb.dimensions extentAtDimensionIndex:k]; }
            bytes[i] = n * 2; buf[i] = [D newBufferWithLength:bytes[i] options:MTLResourceStorageModeShared];
            MTLTensorDescriptor *td = [MTLTensorDescriptor new]; td.dimensions = tb.dimensions; td.strides = [[MTLTensorExtents alloc] initWithRank:rank values:st]; td.dataType = MTLTensorDataTypeFloat16; td.usage = MTLTensorUsageMachineLearning;
            ten[i] = [buf[i] newTensorWithDescriptor:td offset:0 error:&err]; NEED(ten[i], "no tensor %d: %s", i, err.localizedDescription.UTF8String ?: "?");
        }
        buf[2] = [D newBufferWithLength:bytes[1] options:MTLResourceStorageModeShared];
        MTL4ArgumentTableDescriptor *ad = [MTL4ArgumentTableDescriptor new]; ad.maxBufferBindCount = 2;
        id<MTL4ArgumentTable> table = [D newArgumentTableWithDescriptor:ad error:&err]; NEED(table, "no argument table");
        for (int i = 0; i < 2; i++) [table setResource:ten[i].gpuResourceID atBufferIndex:(NSUInteger)i];
        MTLHeapDescriptor *hd = [MTLHeapDescriptor new]; hd.size = MAX(ps.intermediatesHeapSize, (NSUInteger)65536); hd.type = MTLHeapTypePlacement; hd.storageMode = MTLStorageModePrivate;
        id<MTLHeap> heap = [D newHeapWithDescriptor:hd]; NEED(heap, "no intermediates heap of %lu bytes", (unsigned long)hd.size);
        id<MTL4CommandQueue> q = [D newMTL4CommandQueue]; NEED(q, "no MTL4 queue");
        id<MTLSharedEvent> ev = [D newSharedEvent]; uint64_t val = 0;
        uint32_t refA = 0, refB = 0; NSURL *pkg = [u URLByAppendingPathComponent:@"library.mpsgraphpackage"];
        NEED(m4ml_reference(pkg, fn, nil, 0x3800, &refA, T) && m4ml_reference(pkg, fn, nil, 0x3838, &refB, T) && refA != refB, "no MPSGraph reference");
        for (int phase = 0; phase < 2; phase++) {
            uint16_t *h = buf[0].contents; for (NSUInteger k = 0; k < bytes[0] / 2; k++) h[k] = 0x3800; memset(buf[1].contents, 0, bytes[1]); memset(buf[2].contents, 0, bytes[1]);
            id<MTL4CommandAllocator> al = [D newCommandAllocator]; id<MTL4CommandBuffer> cb = [D newCommandBuffer]; NEED(al && cb, "no MTL4 allocator / command buffer");
            [cb beginCommandBufferWithAllocator:al];
            if (phase) { id<MTL4ComputeCommandEncoder> e = [cb computeCommandEncoder]; [e fillBuffer:buf[0] range:NSMakeRange(0, bytes[0]) value:0x38]; [e endEncoding]; }
            id<MTL4MachineLearningCommandEncoder> ml = [cb machineLearningCommandEncoder]; NEED(ml, "no machine-learning encoder");
            [ml setPipelineState:ps]; [ml setArgumentTable:table]; [ml dispatchNetworkWithIntermediatesHeap:heap]; [ml endEncoding];
            if (phase) { id<MTL4ComputeCommandEncoder> e = [cb computeCommandEncoder]; [e copyFromBuffer:buf[1] sourceOffset:0 toBuffer:buf[2] destinationOffset:0 size:bytes[1]]; [e endEncoding]; }
            [cb endCommandBuffer];
            id<MTL4CommandBuffer> a[1] = { cb }; [q commit:a count:1]; val += 1; [q signalEvent:ev value:val];
            NEED([ev waitUntilSignaledValue:val timeoutMS:60000], "phase %d: event not signalled in 60 s", phase);
            const uint32_t got = m4ml_hash(buf[phase ? 2 : 1].contents, bytes[1]), want = phase ? refB : refA;
            if (got != want) FAIL("phase %d (%s): output hash %08x, MPSGraph reference %08x", phase, phase ? "fill -> network -> copy" : "network alone", got, want);
        }
        // Phase C: a network with dynamic height / width (MetalFX ubf, 1 x 5 x H x W): -setInputDimensions:, tensors the DEVICE allocates
        // (machine-learning usage: rows aligned to 64 bytes, here 200 -> 256), CPU access through the slice calls.
        NSURL *u2 = [NSURL fileURLWithPath:@"/System/Library/Frameworks/MetalFX.framework/Versions/A/Resources/ubf.mtlpackage"]; BOOL dyn = NO;
        if (!getenv("N48_MLPKG") && [[NSFileManager defaultManager] fileExistsAtPath:u2.path]) {
            id<MTLLibrary> lib2 = [D newLibraryWithURL:u2 error:&err]; NEED(lib2.functionNames.count, "no ubf library");
            MTL4LibraryFunctionDescriptor *fd2 = [MTL4LibraryFunctionDescriptor new]; fd2.name = lib2.functionNames[0]; fd2.library = lib2;
            MTL4MachineLearningPipelineDescriptor *pd2 = [MTL4MachineLearningPipelineDescriptor new]; pd2.machineLearningFunctionDescriptor = fd2;
            const NSInteger W = 96, H = 64, C = 5; NSInteger idim[4] = { W, H, C, 1 };
            [pd2 setInputDimensions:[[MTLTensorExtents alloc] initWithRank:4 values:idim] atBufferIndex:0];
            id<MTL4MachineLearningPipelineState> ps2 = [comp newMachineLearningPipelineStateWithDescriptor:pd2 error:&err]; NEED(ps2, "no dynamic pipeline: %s", err.localizedDescription.UTF8String ?: "?");
            NSArray<id<MTLBinding>> *b2 = ps2.reflection.bindings; NEED(b2.count == 2, "dynamic reflection has %lu bindings", (unsigned long)b2.count);
            id<MTLTensor> t2[2]; MTLTensorExtents *dm[2], *st2[2], *zero[2]; NSUInteger n2[2];
            for (int i = 0; i < 2; i++) {
                id<MTLTensorBinding> tb = (id<MTLTensorBinding>)b2[i]; dm[i] = tb.dimensions; NEED(dm[i].rank == 4 && tb.tensorDataType == MTLTensorDataTypeFloat16, "dynamic binding %d: rank %lu", i, (unsigned long)dm[i].rank);
                NSInteger st[4], z[4] = { 0, 0, 0, 0 }; NSUInteger n = 1; for (NSUInteger k = 0; k < 4; k++) { st[k] = (NSInteger)n; n *= (NSUInteger)[dm[i] extentAtDimensionIndex:k]; }
                n2[i] = n; st2[i] = [[MTLTensorExtents alloc] initWithRank:4 values:st]; zero[i] = [[MTLTensorExtents alloc] initWithRank:4 values:z];
                MTLTensorDescriptor *td = [MTLTensorDescriptor new]; td.dimensions = dm[i]; td.dataType = MTLTensorDataTypeFloat16; td.usage = MTLTensorUsageMachineLearning; td.storageMode = MTLStorageModeShared;
                t2[i] = [D newTensorWithDescriptor:td error:&err]; NEED(t2[i], "no device tensor %d: %s", i, err.localizedDescription.UTF8String ?: "?");
            }
            NEED([dm[0] extentAtDimensionIndex:0] == W && [dm[0] extentAtDimensionIndex:1] == H, "dynamic input binding is not %ld x %ld", (long)W, (long)H);
            NSMutableData *ind = [NSMutableData dataWithLength:n2[0] * 2], *outd = [NSMutableData dataWithLength:n2[1] * 2]; uint16_t *hh = ind.mutableBytes; for (NSUInteger k = 0; k < n2[0]; k++) hh[k] = 0x3800;
            [t2[0] replaceSliceOrigin:zero[0] sliceDimensions:dm[0] withBytes:ind.bytes strides:st2[0]];
            id<MTL4ArgumentTable> tab2 = [D newArgumentTableWithDescriptor:ad error:&err]; for (int i = 0; i < 2; i++) [tab2 setResource:t2[i].gpuResourceID atBufferIndex:(NSUInteger)i];
            uint32_t refC = 0; NEED(m4ml_reference([u2 URLByAppendingPathComponent:@"library.mpsgraphpackage"], fd2.name, @[ @1, @(C), @(H), @(W) ], 0x3800, &refC, T), "no dynamic MPSGraph reference");
            id<MTL4CommandAllocator> al = [D newCommandAllocator]; id<MTL4CommandBuffer> cb = [D newCommandBuffer]; [cb beginCommandBufferWithAllocator:al];
            id<MTL4MachineLearningCommandEncoder> ml = [cb machineLearningCommandEncoder]; [ml setPipelineState:ps2]; [ml setArgumentTable:tab2]; [ml dispatchNetworkWithIntermediatesHeap:heap]; [ml endEncoding]; [cb endCommandBuffer];
            id<MTL4CommandBuffer> a[1] = { cb }; [q commit:a count:1]; val += 1; [q signalEvent:ev value:val];
            NEED([ev waitUntilSignaledValue:val timeoutMS:60000], "dynamic: event not signalled in 60 s");
            [t2[1] getBytes:outd.mutableBytes strides:st2[1] fromSliceOrigin:zero[1] sliceDimensions:dm[1]];
            const uint32_t got = m4ml_hash(outd.bytes, n2[1] * 2);
            if (got != refC) FAIL("dynamic %ld x %ld (device tensors, aligned rows): output hash %08x, MPSGraph reference %08x", (long)W, (long)H, got, refC);
            dyn = YES;
        }
        PASS(" (%s: network alone + fill -> network -> copy in one command buffer%s, equal to MPSGraph)", fn.UTF8String, dyn ? " + dynamic 96x64 on device tensors" : "");
    } else SKIP("needs macOS 26");
}

// Metal 266: Metal 4 tensors inside a shader (MSL tensor<>): bound through the argument table and through an argument buffer (resource ID).
static uint16_t m4t_half(float f) { uint32_t u; memcpy(&u, &f, 4); if (f == 0) return 0; const int e = (int)((u >> 23) & 255) - 127 + 15; return (uint16_t)(((u >> 31) << 15) | ((uint32_t)e << 10) | ((u >> 13) & 0x3ff)); }
static float m4t_float(uint16_t h) { if (!(h & 0x7fff)) return 0; const uint32_t u = ((uint32_t)(h >> 15) << 31) | ((((uint32_t)(h >> 10) & 31) - 15 + 127) << 23) | ((uint32_t)(h & 0x3ff) << 13); float f; memcpy(&f, &u, 4); return f; }
static void t_m4_shader_tensor(const char *T) {
    if (@available(macOS 26.0, *)) {
        NSString *src = @"#include <metal_stdlib>\n#include <metal_tensor>\nusing namespace metal;\n"
            "struct Args { tensor<device float, dextents<int, 3>> t; device float *out; };\n"
            "kernel void tk(tensor<device half, dextents<int, 2>> a [[buffer(0)]], tensor<device half, dextents<int, 2>> b [[buffer(1)]],\n"
            "               tensor<constant float, dextents<uint, 1>> c [[buffer(2)]], device Args &args [[buffer(3)]], uint2 g [[thread_position_in_grid]]) {\n"
            "    int w = a.get_extent(0), h = a.get_extent(1);\n"
            "    if ((int)g.x >= w || (int)g.y >= h) return;\n"
            "    b[g.x, g.y] = a[g.x, g.y] * half(2) + half(c[g.x % c.get_extent(0)]);\n"
            "    if (g.x == 0 && g.y == 0) {\n"
            "        for (int i = 0; i < 3; i++) args.out[i] = args.t.get_extent(i);\n"
            "        args.out[3] = args.t.get_stride(1); args.out[4] = args.t.get_stride(2); args.out[5] = args.t[1, 2, 1];\n"
            "        args.out[6] = is_null_tensor(args.t) ? 1 : 0; args.out[7] = a.get_stride(1); args.t[0, 1, 1] = 77;\n"
            "    }\n}\n";
        NSError *err = nil; id<MTLLibrary> lib = [D newLibraryWithSource:src options:nil error:&err]; NEED(lib, "tensor shader does not compile: %s", err.localizedDescription.UTF8String ?: "?");
        id<MTL4Compiler> comp = [D newCompilerWithDescriptor:[MTL4CompilerDescriptor new] error:&err]; NEED(comp, "no MTL4 compiler");
        MTL4LibraryFunctionDescriptor *fd = [MTL4LibraryFunctionDescriptor new]; fd.name = @"tk"; fd.library = lib;
        MTL4ComputePipelineDescriptor *pd = [MTL4ComputePipelineDescriptor new]; pd.computeFunctionDescriptor = fd;
        id<MTLComputePipelineState> ps = [comp newComputePipelineStateWithDescriptor:pd compilerTaskOptions:nil error:&err]; NEED(ps, "no pipeline for the tensor shader: %s", err.localizedDescription.UTF8String ?: "?");
        enum { W = 5, H = 3, ROW = 8 };
        // a: a view of a buffer with a row pitch of 8 elements (strides 1, 8); b: device tensor; c: 4 floats; t: 2 x 3 x 2 floats, device tensor.
        id<MTLBuffer> abuf = [D newBufferWithLength:ROW * H * 2 options:MTLResourceStorageModeShared]; uint16_t *ah = abuf.contents;
        for (int y = 0; y < H; y++) for (int x = 0; x < ROW; x++) ah[y * ROW + x] = x < W ? m4t_half((float)(x + 10 * y)) : 0x7c00;
        NSInteger ad2[2] = { W, H }, as2[2] = { 1, ROW }, z3[3] = { 0, 0, 0 }, cd1[1] = { 4 }, td3[3] = { 2, 3, 2 }, ts3[3] = { 1, 2, 6 }, one[1] = { 1 };
        MTLTensorDescriptor *d = [MTLTensorDescriptor new]; d.dimensions = [[MTLTensorExtents alloc] initWithRank:2 values:ad2]; d.strides = [[MTLTensorExtents alloc] initWithRank:2 values:as2]; d.dataType = MTLTensorDataTypeFloat16; d.usage = MTLTensorUsageCompute;
        id<MTLTensor> a = [abuf newTensorWithDescriptor:d offset:0 error:&err]; NEED(a, "no tensor a: %s", err.localizedDescription.UTF8String ?: "?");
        d = [MTLTensorDescriptor new]; d.dimensions = [[MTLTensorExtents alloc] initWithRank:2 values:ad2]; d.dataType = MTLTensorDataTypeFloat16; d.usage = MTLTensorUsageCompute; d.storageMode = MTLStorageModeShared;
        id<MTLTensor> b = [D newTensorWithDescriptor:d error:&err]; NEED(b, "no tensor b: %s", err.localizedDescription.UTF8String ?: "?");
        d = [MTLTensorDescriptor new]; d.dimensions = [[MTLTensorExtents alloc] initWithRank:1 values:cd1]; d.dataType = MTLTensorDataTypeFloat32; d.usage = MTLTensorUsageCompute; d.storageMode = MTLStorageModeShared;
        id<MTLTensor> c = [D newTensorWithDescriptor:d error:&err]; NEED(c, "no tensor c: %s", err.localizedDescription.UTF8String ?: "?");
        const float cv[4] = { 1, 2, 3, 4 }; [c replaceSliceOrigin:[[MTLTensorExtents alloc] initWithRank:1 values:z3] sliceDimensions:d.dimensions withBytes:cv strides:[[MTLTensorExtents alloc] initWithRank:1 values:one]];
        d = [MTLTensorDescriptor new]; d.dimensions = [[MTLTensorExtents alloc] initWithRank:3 values:td3]; d.dataType = MTLTensorDataTypeFloat32; d.usage = MTLTensorUsageCompute; d.storageMode = MTLStorageModeShared;
        id<MTLTensor> t = [D newTensorWithDescriptor:d error:&err]; NEED(t, "no tensor t: %s", err.localizedDescription.UTF8String ?: "?");
        float tv[12]; for (int i = 0; i < 12; i++) tv[i] = (float)(100 + i);
        MTLTensorExtents *tz = [[MTLTensorExtents alloc] initWithRank:3 values:z3], *tst = [[MTLTensorExtents alloc] initWithRank:3 values:ts3];
        [t replaceSliceOrigin:tz sliceDimensions:d.dimensions withBytes:tv strides:tst];
        id<MTLBuffer> out = [D newBufferWithLength:8 * 4 options:MTLResourceStorageModeShared], args = [D newBufferWithLength:16 options:MTLResourceStorageModeShared];
        memset(out.contents, 0xff, 32); uint64_t *aw = args.contents; aw[0] = t.gpuResourceID._impl; aw[1] = out.gpuAddress;
        NEED(aw[0] && aw[1], "no resource ID / address for the argument buffer");
        MTL4ArgumentTableDescriptor *atd = [MTL4ArgumentTableDescriptor new]; atd.maxBufferBindCount = 4;
        id<MTL4ArgumentTable> table = [D newArgumentTableWithDescriptor:atd error:&err]; NEED(table, "no argument table");
        [table setResource:a.gpuResourceID atBufferIndex:0]; [table setResource:b.gpuResourceID atBufferIndex:1]; [table setResource:c.gpuResourceID atBufferIndex:2]; [table setAddress:args.gpuAddress atIndex:3];
        id<MTL4CommandQueue> q = [D newMTL4CommandQueue]; NEED(q, "no MTL4 queue");
        MTLResidencySetDescriptor *rd = [MTLResidencySetDescriptor new]; id<MTLResidencySet> rs = [D newResidencySetWithDescriptor:rd error:&err];
        if (rs) { for (id x in @[ abuf, a, b, c, t, out, args ]) [rs addAllocation:x]; [rs commit]; [q addResidencySet:rs]; }
        id<MTL4CommandAllocator> al = [D newCommandAllocator]; id<MTL4CommandBuffer> cb = [D newCommandBuffer]; NEED(al && cb, "no MTL4 allocator / command buffer");
        [cb beginCommandBufferWithAllocator:al];
        id<MTL4ComputeCommandEncoder> e = [cb computeCommandEncoder]; [e setComputePipelineState:ps]; [e setArgumentTable:table];
        [e dispatchThreads:MTLSizeMake(8, 4, 1) threadsPerThreadgroup:MTLSizeMake(8, 4, 1)]; [e endEncoding]; [cb endCommandBuffer];
        id<MTLSharedEvent> ev = [D newSharedEvent]; id<MTL4CommandBuffer> list[1] = { cb }; [q commit:list count:1]; [q signalEvent:ev value:1];
        NEED([ev waitUntilSignaledValue:1 timeoutMS:60000], "event not signalled in 60 s");
        uint16_t bh[W * H]; NSInteger bs2[2] = { 1, W }; [b getBytes:bh strides:[[MTLTensorExtents alloc] initWithRank:2 values:bs2] fromSliceOrigin:[[MTLTensorExtents alloc] initWithRank:2 values:z3] sliceDimensions:[[MTLTensorExtents alloc] initWithRank:2 values:ad2]];
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { const float want = 2 * (float)(x + 10 * y) + cv[x % 4], got = m4t_float(bh[y * W + x]);
            if (got != want) FAIL("b[%d, %d] = %g, expected %g (a through strides 1, %d; c constant)", x, y, got, want, ROW); }
        const float *o = out.contents; const float want[8] = { 2, 3, 2, 2, 6, 100 + 1 + 2 * 2 + 1 * 6, 0, ROW };
        for (int i = 0; i < 8; i++) if (o[i] != want[i]) FAIL("argument-buffer tensor: out[%d] = %g, expected %g", i, o[i], want[i]);
        float back[12]; [t getBytes:back strides:tst fromSliceOrigin:tz sliceDimensions:[[MTLTensorExtents alloc] initWithRank:3 values:td3]];
        if (back[0 + 1 * 2 + 1 * 6] != 77) FAIL("store through the argument-buffer tensor: element [0, 1, 1] = %g, expected 77", back[8]);
        PASS(" (tensor<> in a kernel: extents / strides / load / store, bound by the argument table and inside an argument buffer)");
    } else SKIP("needs macOS 26");
}

// Metal 267: thread-local (inline) tensors + MetalPerformancePrimitives matmul2d (device / threadgroup / thread operands).
static void t_m4_tensor_ops(const char *T) {
    if (@available(macOS 26.0, *)) {
        NSString *src = @"#include <metal_stdlib>\n#include <metal_tensor>\n#include <MetalPerformancePrimitives/MetalPerformancePrimitives.h>\nusing namespace metal;\nusing namespace mpp::tensor_ops;\n"
            // 1: device tensors, slices per threadgroup, 4 SIMD-groups, C = A * B (multiply)
            "kernel void mm1(tensor<device half, dextents<int32_t, 2>> A [[buffer(0)]], tensor<device half, dextents<int32_t, 2>> B [[buffer(1)]],\n"
            "                tensor<device float, dextents<int32_t, 2>> C [[buffer(2)]], uint2 tgid [[threadgroup_position_in_grid]]) {\n"
            "    constexpr auto d = matmul2d_descriptor(64, 32, static_cast<int>(dynamic_extent));\n"
            "    matmul2d<d, execution_simdgroups<4>> op;\n"
            "    auto mA = A.slice(0, tgid.y * 64); auto mB = B.slice(tgid.x * 32, 0); auto mC = C.slice(tgid.x * 32, tgid.y * 64);\n"
            "    op.run(mA, mB, mC);\n}\n"
            // 2: threadgroup inline tensors, B transposed, C += A * B^T (multiply_accumulate), 1 SIMD-group
            "kernel void mm2(device const half *a [[buffer(0)]], device const half *b [[buffer(1)]], device float *c [[buffer(2)]], uint t [[thread_index_in_threadgroup]]) {\n"
            "    threadgroup half ta[16 * 16]; threadgroup half tb[16 * 8]; threadgroup float tc[8 * 16];\n"
            "    for (uint i = t; i < 256; i += 32) ta[i] = a[i]; for (uint i = t; i < 128; i += 32) { tb[i] = b[i]; tc[i] = 1.0f; }\n"
            "    threadgroup_barrier(mem_flags::mem_threadgroup);\n"
            "    tensor<threadgroup half, extents<int32_t, 16, 16>, tensor_inline> TA(ta, extents<int32_t, 16, 16>());\n"
            "    tensor<threadgroup half, extents<int32_t, 16, 8>, tensor_inline> TB(tb, extents<int32_t, 16, 8>());\n"
            "    tensor<threadgroup float, extents<int32_t, 8, 16>, tensor_inline> TC(tc, extents<int32_t, 8, 16>());\n"
            "    constexpr auto d = matmul2d_descriptor(16, 8, 16, false, true, false, matmul2d_descriptor::mode::multiply_accumulate);\n"
            "    matmul2d<d, execution_simdgroups<1>> op; op.run(TA, TB, TC);\n"
            "    threadgroup_barrier(mem_flags::mem_threadgroup);\n"
            "    for (uint i = t; i < 128; i += 32) c[i] = tc[i];\n}\n"
            // 3: one thread, a 2 x 2 thread-private destination, plus a plain inline tensor over a thread array
            "kernel void mm3(tensor<device half, dextents<int32_t, 2>> A [[buffer(0)]], tensor<device half, dextents<int32_t, 2>> B [[buffer(1)]],\n"
            "                device float *c [[buffer(2)]], uint g [[thread_position_in_grid]]) {\n"
            "    float cd[4] = { 0, 0, 0, 0 };\n"
            "    tensor<thread float, extents<int32_t, 2, 2>, tensor_inline> TC(cd, extents<int32_t, 2, 2>());\n"
            "    constexpr auto d = matmul2d_descriptor(2, 2, static_cast<int>(dynamic_extent));\n"
            "    matmul2d<d, execution_thread> op;\n"
            "    auto mA = A.slice(0, (int)g * 2); auto mB = B.slice((int)g * 2, 0);\n"
            "    op.run(mA, mB, TC);\n"
            "    for (int i = 0; i < 4; i++) c[g * 4 + i] = TC[i % 2, i / 2] + (TC.get_extent(0) == 2 ? 0.0f : 100.0f);\n}\n";
        NSError *err = nil; id<MTLLibrary> lib = [D newLibraryWithSource:src options:nil error:&err]; NEED(lib, "tensor-ops source does not compile: %s", err.localizedDescription.UTF8String ?: "?");
        id<MTL4Compiler> comp = [D newCompilerWithDescriptor:[MTL4CompilerDescriptor new] error:&err]; NEED(comp, "no MTL4 compiler");
        id<MTLComputePipelineState> (^pipe)(NSString *) = ^id<MTLComputePipelineState>(NSString *n) { MTL4LibraryFunctionDescriptor *fd = [MTL4LibraryFunctionDescriptor new]; fd.name = n; fd.library = lib; MTL4ComputePipelineDescriptor *pd = [MTL4ComputePipelineDescriptor new]; pd.computeFunctionDescriptor = fd; NSError *e2 = nil; id<MTLComputePipelineState> r = [comp newComputePipelineStateWithDescriptor:pd compilerTaskOptions:nil error:&e2]; if (!r) printf("  %s: %s\n", n.UTF8String, e2.localizedDescription.UTF8String ?: "?"); return r; };
        id<MTLComputePipelineState> p1 = pipe(@"mm1"); NEED(p1, "no pipeline mm1 (device matmul2d)");
        id<MTLComputePipelineState> p2 = pipe(@"mm2"); NEED(p2, "no pipeline mm2 (threadgroup matmul2d)");
        id<MTLComputePipelineState> p3 = pipe(@"mm3"); NEED(p3, "no pipeline mm3 (single-thread matmul2d)");
        enum { M = 70, N = 40, K = 20 };
        id<MTLBuffer> ab = [D newBufferWithLength:M * K * 2 options:MTLResourceStorageModeShared], bb = [D newBufferWithLength:K * N * 2 options:MTLResourceStorageModeShared], cb = [D newBufferWithLength:M * N * 4 options:MTLResourceStorageModeShared];
        uint16_t *ah = ab.contents, *bh = bb.contents; float av[M * K], bv[K * N];
        for (int m = 0; m < M; m++) for (int k = 0; k < K; k++) { av[m * K + k] = (float)((m + 2 * k) % 7 - 3); ah[m * K + k] = m4t_half(av[m * K + k]); }   // A[k, m]: dim 0 = k
        for (int k = 0; k < K; k++) for (int n = 0; n < N; n++) { bv[k * N + n] = (float)((3 * k + n) % 5 - 2); bh[k * N + n] = m4t_half(bv[k * N + n]); }   // B[n, k]: dim 0 = n
        memset(cb.contents, 0x7f, M * N * 4);
        MTLTensorDescriptor *(^td)(NSInteger, NSInteger, MTLTensorDataType) = ^(NSInteger d0, NSInteger d1, MTLTensorDataType ty) { MTLTensorDescriptor *x = [MTLTensorDescriptor new]; NSInteger dd[2] = { d0, d1 }, ss[2] = { 1, d0 }; x.dimensions = [[MTLTensorExtents alloc] initWithRank:2 values:dd]; x.strides = [[MTLTensorExtents alloc] initWithRank:2 values:ss]; x.dataType = ty; x.usage = MTLTensorUsageCompute; return x; };
        id<MTLTensor> tA = [ab newTensorWithDescriptor:td(K, M, MTLTensorDataTypeFloat16) offset:0 error:&err], tB = [bb newTensorWithDescriptor:td(N, K, MTLTensorDataTypeFloat16) offset:0 error:&err], tC = [cb newTensorWithDescriptor:td(N, M, MTLTensorDataTypeFloat32) offset:0 error:&err];
        NEED(tA && tB && tC, "no buffer tensors: %s", err.localizedDescription.UTF8String ?: "?");
        // mm2 / mm3 inputs
        id<MTLBuffer> a2 = [D newBufferWithLength:512 options:MTLResourceStorageModeShared], b2 = [D newBufferWithLength:256 options:MTLResourceStorageModeShared], c2 = [D newBufferWithLength:512 options:MTLResourceStorageModeShared], c3 = [D newBufferWithLength:4 * 4 * 8 options:MTLResourceStorageModeShared];
        float a2v[256], b2v[128]; for (int i = 0; i < 256; i++) { a2v[i] = (float)(i % 5 - 2); ((uint16_t *)a2.contents)[i] = m4t_half(a2v[i]); if (i < 128) { b2v[i] = (float)((i * 3) % 7 - 3); ((uint16_t *)b2.contents)[i] = m4t_half(b2v[i]); } }
        MTL4ArgumentTableDescriptor *atd = [MTL4ArgumentTableDescriptor new]; atd.maxBufferBindCount = 3;
        id<MTL4ArgumentTable> t1 = [D newArgumentTableWithDescriptor:atd error:&err], t2 = [D newArgumentTableWithDescriptor:atd error:&err], t3 = [D newArgumentTableWithDescriptor:atd error:&err]; NEED(t1 && t2 && t3, "no argument tables");
        [t1 setResource:tA.gpuResourceID atBufferIndex:0]; [t1 setResource:tB.gpuResourceID atBufferIndex:1]; [t1 setResource:tC.gpuResourceID atBufferIndex:2];
        [t2 setAddress:a2.gpuAddress atIndex:0]; [t2 setAddress:b2.gpuAddress atIndex:1]; [t2 setAddress:c2.gpuAddress atIndex:2];
        [t3 setResource:tA.gpuResourceID atBufferIndex:0]; [t3 setResource:tB.gpuResourceID atBufferIndex:1]; [t3 setAddress:c3.gpuAddress atIndex:2];
        id<MTL4CommandQueue> q = [D newMTL4CommandQueue]; NEED(q, "no MTL4 queue");
        id<MTLResidencySet> rs = [D newResidencySetWithDescriptor:[MTLResidencySetDescriptor new] error:&err];
        if (rs) { for (id x in @[ ab, bb, cb, a2, b2, c2, c3, tA, tB, tC ]) [rs addAllocation:x]; [rs commit]; [q addResidencySet:rs]; }
        id<MTL4CommandAllocator> al = [D newCommandAllocator]; id<MTL4CommandBuffer> cmd = [D newCommandBuffer]; NEED(al && cmd, "no MTL4 allocator / command buffer");
        [cmd beginCommandBufferWithAllocator:al]; id<MTL4ComputeCommandEncoder> e = [cmd computeCommandEncoder];
        [e setComputePipelineState:p1]; [e setArgumentTable:t1]; [e dispatchThreadgroups:MTLSizeMake((N + 31) / 32, (M + 63) / 64, 1) threadsPerThreadgroup:MTLSizeMake(128, 1, 1)];
        [e setComputePipelineState:p2]; [e setArgumentTable:t2]; [e dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)];
        [e setComputePipelineState:p3]; [e setArgumentTable:t3]; [e dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(8, 1, 1)];
        [e endEncoding]; [cmd endCommandBuffer];
        id<MTLSharedEvent> ev = [D newSharedEvent]; id<MTL4CommandBuffer> list[1] = { cmd }; [q commit:list count:1]; [q signalEvent:ev value:1];
        NEED([ev waitUntilSignaledValue:1 timeoutMS:60000], "event not signalled in 60 s");
        const float *c = cb.contents; int bad = 0;
        for (int m = 0; m < M; m++) for (int n = 0; n < N; n++) { float w = 0; for (int k = 0; k < K; k++) w += av[m * K + k] * bv[k * N + n]; if (c[m * N + n] != w && bad++ < 3) printf("  mm1 C[%d, %d] = %g, expected %g\n", n, m, c[m * N + n], w); }
        if (bad) FAIL("mm1 (device matmul2d 64x32 tiles, %d x %d x %d): %d wrong elements", M, N, K, bad);
        // mm2: TA[k, m] 16 x 16 (dim 0 = k), TB transposed: TB[k, n] 16 x 8 (dim 0 = k), TC[n, m] 8 x 16, C = 1 + A * B
        const float *cc = c2.contents;
        for (int m = 0; m < 16; m++) for (int n = 0; n < 8; n++) { float w = 1; for (int k = 0; k < 16; k++) w += a2v[m * 16 + k] * b2v[n * 16 + k]; if (cc[m * 8 + n] != w && bad++ < 3) printf("  mm2 C[%d, %d] = %g, expected %g\n", n, m, cc[m * 8 + n], w); }
        if (bad) FAIL("mm2 (threadgroup inline tensors, transpose right, multiply-accumulate): %d wrong elements", bad);
        const float *c3v = c3.contents;
        for (int g = 0; g < 8; g++) for (int i = 0; i < 4; i++) { int n = i % 2, m = i / 2; float w = 0; for (int k = 0; k < K; k++) w += av[(g * 2 + m) * K + k] * bv[k * N + g * 2 + n]; if (c3v[g * 4 + i] != w && bad++ < 3) printf("  mm3 g %d C[%d, %d] = %g, expected %g\n", g, n, m, c3v[g * 4 + i], w); }
        if (bad) FAIL("mm3 (single thread, thread-private inline destination): %d wrong elements", bad);
        PASS(" (matmul2d: device tensors 4 SIMD-groups, threadgroup inline + transpose + accumulate, single thread into a thread tensor)");
    } else SKIP("needs macOS 26");
}

// Metal 268: MetalPerformancePrimitives convolution2d (own portable implementation linked by the translator)
static void t_m4_conv2d(const char *T) {
    if (@available(macOS 26.0, *)) {
        NSString *src = @"#include <metal_stdlib>\n#include <metal_tensor>\n#include <MetalPerformancePrimitives/MetalPerformancePrimitives.h>\nusing namespace metal;\nusing namespace mpp::tensor_ops;\n"
            // 1: device tensors, a 4 x 4 destination tile per threadgroup (slice + set_offsets), stride 2, 4 SIMD-groups
            "kernel void cv1(tensor<device half, dextents<int32_t, 4>> A [[buffer(0)]], tensor<device half, dextents<int32_t, 4>> W [[buffer(1)]],\n"
            "                tensor<device float, dextents<int32_t, 4>> D [[buffer(2)]], uint2 tg [[threadgroup_position_in_grid]]) {\n"
            "    constexpr auto d = convolution2d_descriptor(int4(8, 4, 4, 2), int4(3, 12, 10, 2), int2(3, 3), convolution2d_activation_layout::nhwc,\n"
            "        convolution2d_weights_layout::hwio, int2(2, 2), int2(1, 1), 1, false, convolution2d_descriptor::mode::multiply);\n"
            "    convolution2d<d, execution_simdgroups<4>> op;\n"
            "    auto Ds = D.slice(0, (int)tg.x * 4, (int)tg.y * 4, 0);\n"
            "    op.set_offsets(int2((int)tg.x * 8, (int)tg.y * 8));\n"
            "    op.run(A, W, Ds);\n}\n"
            // 2: threadgroup inline activation, device inline destination, dilation 2, multiply_accumulate, 1 SIMD-group
            "kernel void cv2(device const float *a [[buffer(0)]], tensor<device float, dextents<int32_t, 4>> W [[buffer(1)]], device float *dd [[buffer(2)]], uint t [[thread_index_in_threadgroup]]) {\n"
            "    threadgroup float ta[2 * 6 * 6]; for (uint i = t; i < 72; i += 32) ta[i] = a[i];\n"
            "    threadgroup_barrier(mem_flags::mem_threadgroup);\n"
            "    tensor<threadgroup float, extents<int32_t, 2, 6, 6, 1>, tensor_inline> TA(ta, extents<int32_t, 2, 6, 6, 1>());\n"
            "    tensor<device float, extents<int32_t, 4, 6, 6, 1>, tensor_inline> TD(dd, extents<int32_t, 4, 6, 6, 1>());\n"
            "    constexpr auto d = convolution2d_descriptor(int4(4, 6, 6, 1), int4(2, 6, 6, 1), int2(3, 3), convolution2d_activation_layout::nhwc,\n"
            "        convolution2d_weights_layout::hwio, int2(1, 1), int2(2, 2), 1, false, convolution2d_descriptor::mode::multiply_accumulate);\n"
            "    convolution2d<d, execution_simdgroups<1>> op; op.run(TA, W, TD);\n}\n";
        NSError *err = nil; id<MTLLibrary> lib = [D newLibraryWithSource:src options:nil error:&err]; NEED(lib, "convolution2d source does not compile: %s", err.localizedDescription.UTF8String ?: "?");
        id<MTL4Compiler> comp = [D newCompilerWithDescriptor:[MTL4CompilerDescriptor new] error:&err]; NEED(comp, "no MTL4 compiler");
        id<MTLComputePipelineState> (^pipe)(NSString *) = ^id<MTLComputePipelineState>(NSString *n) { MTL4LibraryFunctionDescriptor *fd = [MTL4LibraryFunctionDescriptor new]; fd.name = n; fd.library = lib; MTL4ComputePipelineDescriptor *pd = [MTL4ComputePipelineDescriptor new]; pd.computeFunctionDescriptor = fd; NSError *e2 = nil; id<MTLComputePipelineState> r = [comp newComputePipelineStateWithDescriptor:pd compilerTaskOptions:nil error:&e2]; if (!r) printf("  %s: %s\n", n.UTF8String, e2.localizedDescription.UTF8String ?: "?"); return r; };
        id<MTLComputePipelineState> p1 = pipe(@"cv1"); NEED(p1, "no pipeline cv1 (device convolution2d)");
        id<MTLComputePipelineState> p2 = pipe(@"cv2"); NEED(p2, "no pipeline cv2 (threadgroup convolution2d)");
        MTLTensorDescriptor *(^td)(const NSInteger *, MTLTensorDataType) = ^(const NSInteger *dm, MTLTensorDataType ty) { MTLTensorDescriptor *x = [MTLTensorDescriptor new]; NSInteger ss[4] = { 1, dm[0], dm[0] * dm[1], dm[0] * dm[1] * dm[2] }; x.dimensions = [[MTLTensorExtents alloc] initWithRank:4 values:dm]; x.strides = [[MTLTensorExtents alloc] initWithRank:4 values:ss]; x.dataType = ty; x.usage = MTLTensorUsageCompute; return x; };
        // cv1: A [C 3, W 12, H 10, N 2] half, W [O 8, I 3, KW 3, KH 3] half, D [O 8, W 6, H 5, N 2] float
        enum { C = 3, IW = 12, IH = 10, NB = 2, O = 8, KW = 3, KH = 3, OW = 6, OH = 5 };
        const NSInteger da[4] = { C, IW, IH, NB }, dw[4] = { O, C, KW, KH }, dd[4] = { O, OW, OH, NB };
        id<MTLBuffer> ab = [D newBufferWithLength:C * IW * IH * NB * 2 options:MTLResourceStorageModeShared], wb = [D newBufferWithLength:O * C * KW * KH * 2 options:MTLResourceStorageModeShared], db = [D newBufferWithLength:O * OW * OH * NB * 4 options:MTLResourceStorageModeShared];
        static float av[C * IW * IH * NB], wv[O * C * KW * KH];
        for (int i = 0; i < C * IW * IH * NB; i++) { av[i] = (float)((i * 7) % 9 - 4); ((uint16_t *)ab.contents)[i] = m4t_half(av[i]); }
        for (int i = 0; i < O * C * KW * KH; i++) { wv[i] = (float)((i * 5) % 7 - 3); ((uint16_t *)wb.contents)[i] = m4t_half(wv[i]); }
        memset(db.contents, 0x7f, O * OW * OH * NB * 4);
        id<MTLTensor> tA = [ab newTensorWithDescriptor:td(da, MTLTensorDataTypeFloat16) offset:0 error:&err], tW = [wb newTensorWithDescriptor:td(dw, MTLTensorDataTypeFloat16) offset:0 error:&err], tD = [db newTensorWithDescriptor:td(dd, MTLTensorDataTypeFloat32) offset:0 error:&err];
        NEED(tA && tW && tD, "no buffer tensors: %s", err.localizedDescription.UTF8String ?: "?");
        // cv2: a [2, 6, 6, 1] float (threadgroup copy), W2 [O 4, I 2, 3, 3] float, d2 [4, 6, 6, 1] float prefilled 0.5
        const NSInteger dw2[4] = { 4, 2, 3, 3 };
        id<MTLBuffer> a2 = [D newBufferWithLength:72 * 4 options:MTLResourceStorageModeShared], w2 = [D newBufferWithLength:72 * 4 options:MTLResourceStorageModeShared], d2 = [D newBufferWithLength:144 * 4 options:MTLResourceStorageModeShared];
        float *a2v = a2.contents, *w2v = w2.contents, *d2v = d2.contents;
        for (int i = 0; i < 72; i++) { a2v[i] = (float)(i % 5) - 2.0f; w2v[i] = (float)((i * 3) % 4) - 1.5f; }
        for (int i = 0; i < 144; i++) d2v[i] = 0.5f;
        id<MTLTensor> tW2 = [w2 newTensorWithDescriptor:td(dw2, MTLTensorDataTypeFloat32) offset:0 error:&err]; NEED(tW2, "no weights tensor 2");
        MTL4ArgumentTableDescriptor *atd = [MTL4ArgumentTableDescriptor new]; atd.maxBufferBindCount = 3;
        id<MTL4ArgumentTable> t1 = [D newArgumentTableWithDescriptor:atd error:&err], t2 = [D newArgumentTableWithDescriptor:atd error:&err]; NEED(t1 && t2, "no argument tables");
        [t1 setResource:tA.gpuResourceID atBufferIndex:0]; [t1 setResource:tW.gpuResourceID atBufferIndex:1]; [t1 setResource:tD.gpuResourceID atBufferIndex:2];
        [t2 setAddress:a2.gpuAddress atIndex:0]; [t2 setResource:tW2.gpuResourceID atBufferIndex:1]; [t2 setAddress:d2.gpuAddress atIndex:2];
        id<MTL4CommandQueue> q = [D newMTL4CommandQueue]; NEED(q, "no MTL4 queue");
        id<MTLResidencySet> rs = [D newResidencySetWithDescriptor:[MTLResidencySetDescriptor new] error:&err];
        if (rs) { for (id x in @[ ab, wb, db, a2, w2, d2, tA, tW, tD, tW2 ]) [rs addAllocation:x]; [rs commit]; [q addResidencySet:rs]; }
        id<MTL4CommandAllocator> al = [D newCommandAllocator]; id<MTL4CommandBuffer> cmd = [D newCommandBuffer]; NEED(al && cmd, "no MTL4 allocator / command buffer");
        [cmd beginCommandBufferWithAllocator:al]; id<MTL4ComputeCommandEncoder> e = [cmd computeCommandEncoder];
        [e setComputePipelineState:p1]; [e setArgumentTable:t1]; [e dispatchThreadgroups:MTLSizeMake((OW + 3) / 4, (OH + 3) / 4, 1) threadsPerThreadgroup:MTLSizeMake(128, 1, 1)];
        [e setComputePipelineState:p2]; [e setArgumentTable:t2]; [e dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)];
        [e endEncoding]; [cmd endCommandBuffer];
        id<MTLSharedEvent> ev = [D newSharedEvent]; id<MTL4CommandBuffer> list[1] = { cmd }; [q commit:list count:1]; [q signalEvent:ev value:1];
        NEED([ev waitUntilSignaledValue:1 timeoutMS:60000], "event not signalled in 60 s");
        int bad = 0; const float *dv = db.contents;
        // padding = -((kernel - 1) * dilation + 1) / 2 (C division): -1 for cv1, -2 for cv2
        for (int n = 0; n < NB; n++) for (int y = 0; y < OH; y++) for (int x = 0; x < OW; x++) for (int o = 0; o < O; o++) {
            float w = 0; for (int ky = 0; ky < KH; ky++) for (int kx = 0; kx < KW; kx++) { int sx = x * 2 - 1 + kx, sy = y * 2 - 1 + ky; if (sx < 0 || sy < 0 || sx >= IW || sy >= IH) continue;
                for (int c = 0; c < C; c++) w += av[((n * IH + sy) * IW + sx) * C + c] * wv[((ky * KW + kx) * C + c) * O + o]; }
            float g = dv[((n * OH + y) * OW + x) * O + o]; if (g != w && bad++ < 3) printf("  cv1 D[o %d, x %d, y %d, n %d] = %g, expected %g\n", o, x, y, n, g, w); }
        if (bad) FAIL("cv1 (device tensors, tiles via slice + set_offsets, stride 2): %d wrong elements", bad);
        for (int y = 0; y < 6; y++) for (int x = 0; x < 6; x++) for (int o = 0; o < 4; o++) {
            float w = 0.5f; for (int ky = 0; ky < 3; ky++) for (int kx = 0; kx < 3; kx++) { int sx = x - 2 + 2 * kx, sy = y - 2 + 2 * ky; if (sx < 0 || sy < 0 || sx >= 6 || sy >= 6) continue;
                for (int c = 0; c < 2; c++) w += a2v[(sy * 6 + sx) * 2 + c] * w2v[((ky * 3 + kx) * 2 + c) * 4 + o]; }
            float g = d2v[(y * 6 + x) * 4 + o]; if (fabsf(g - w) > 1e-4f && bad++ < 3) printf("  cv2 D[o %d, x %d, y %d] = %g, expected %g\n", o, x, y, g, w); }
        if (bad) FAIL("cv2 (threadgroup inline activation, dilation 2, multiply_accumulate): %d wrong elements", bad);
        PASS(" (convolution2d: device tiles with slice + set_offsets + stride 2, threadgroup inline + dilation 2 + accumulate)");
    } else SKIP("needs macOS 26");
}

// Metal 270: cooperative destination tensors (matmul2d + convolution2d): thread-private results, post-processing in place
// (bias from a rank-2 and a rank-1 tensor, relu, coordinates), store; partial edge tiles; accumulate mode; one-thread scope.
static void t_m4_coop_tensor(const char *T) {
    if (@available(macOS 26.0, *)) {
        NSString *src = @"#include <metal_stdlib>\n#include <metal_tensor>\n#include <MetalPerformancePrimitives/MetalPerformancePrimitives.h>\nusing namespace metal;\nusing namespace mpp::tensor_ops;\n"
            "kernel void co1(tensor<device half, dextents<int32_t, 2>> A [[buffer(0)]], tensor<device half, dextents<int32_t, 2>> B [[buffer(1)]],\n"
            "                tensor<device float, dextents<int32_t, 2>> C [[buffer(2)]], tensor<device float, dextents<int32_t, 2>> B2 [[buffer(3)]],\n"
            "                tensor<device float, dextents<int32_t, 1>> B1 [[buffer(4)]], uint2 tgid [[threadgroup_position_in_grid]]) {\n"
            "    constexpr auto d = matmul2d_descriptor(64, 32, static_cast<int>(dynamic_extent));\n"
            "    matmul2d<d, execution_simdgroups<4>> op;\n"
            "    auto mA = A.slice(0, tgid.y * 64); auto mB = B.slice(tgid.x * 32, 0); auto mC = C.slice(tgid.x * 32, tgid.y * 64);\n"
            "    auto cT = op.get_destination_cooperative_tensor<decltype(mA), decltype(mB), float>();\n"
            "    for (uint16_t i = 0; i < cT.get_capacity(); ++i) { if (cT.is_valid_element(i)) cT[i] = 0; }\n"
            "    op.run(mA, mB, cT);\n"
            "    auto b2 = op.get_destination_cooperative_tensor<decltype(mA), decltype(mB), float>(); b2.load(B2.slice(tgid.x * 32, tgid.y * 64));\n"
            "    auto b1 = op.get_destination_cooperative_tensor<decltype(mA), decltype(mB), float>(); b1.load(B1.slice(tgid.x * 32));\n"
            "    for (uint16_t i = 0; i < cT.get_capacity(); ++i) {\n"
            "        if (cT.is_valid_element(i)) { auto idx = cT.get_multidimensional_index(i); cT[i] = max(cT[i] + b2[i] + b1[i], 0.0f) + float(idx[0] - idx[1]); }\n"
            "    }\n"
            "    cT.store(mC);\n}\n"
            "kernel void co2(device const half *a [[buffer(0)]], device const half *b [[buffer(1)]], device float *c [[buffer(2)]], uint t [[thread_index_in_threadgroup]]) {\n"
            "    threadgroup half ta[16 * 16]; threadgroup half tb[16 * 8]; threadgroup float tc[8 * 16]; threadgroup float tb2[8 * 16];\n"
            "    for (uint i = t; i < 256; i += 32) ta[i] = a[i]; for (uint i = t; i < 128; i += 32) { tb[i] = b[i]; tc[i] = -7.0f; tb2[i] = float(i % 5); }\n"
            "    threadgroup_barrier(mem_flags::mem_threadgroup);\n"
            "    tensor<threadgroup half, extents<int32_t, 16, 16>, tensor_inline> TA(ta, extents<int32_t, 16, 16>());\n"
            "    tensor<threadgroup half, extents<int32_t, 16, 8>, tensor_inline> TB(tb, extents<int32_t, 16, 8>());\n"
            "    tensor<threadgroup float, extents<int32_t, 8, 16>, tensor_inline> TC(tc, extents<int32_t, 8, 16>());\n"
            "    tensor<threadgroup float, extents<int32_t, 8, 16>, tensor_inline> TB2(tb2, extents<int32_t, 8, 16>());\n"
            "    constexpr auto d = matmul2d_descriptor(16, 8, 16, false, true, false, matmul2d_descriptor::mode::multiply_accumulate);\n"
            "    matmul2d<d, execution_simdgroups<1>> op;\n"
            "    auto cT = op.get_destination_cooperative_tensor<decltype(TA), decltype(TB), float>();\n"
            "    cT.load(TB2); op.run(TA, TB, cT); cT.store(TC);\n"
            "    threadgroup_barrier(mem_flags::mem_threadgroup);\n"
            "    for (uint i = t; i < 128; i += 32) c[i] = tc[i];\n}\n"
            "kernel void co3(tensor<device half, dextents<int32_t, 2>> A [[buffer(0)]], tensor<device half, dextents<int32_t, 2>> B [[buffer(1)]],\n"
            "                device float *c [[buffer(2)]]) {\n"
            "    constexpr auto d = matmul2d_descriptor(8, 16, static_cast<int>(dynamic_extent));\n"
            "    matmul2d<d, execution_simdgroup> op;\n"
            "    auto cT = op.get_destination_cooperative_tensor<decltype(A), decltype(B), float>();\n"
            "    op.run(A, B, cT);\n"
            "    for (auto it = cT.begin(); it != cT.end(); it++) { if (cT.is_valid_element(it)) { auto idx = it.get_multidimensional_index(); c[idx[1] * 16 + idx[0]] = *it + float(cT.get_capacity()); } }\n}\n"
            "kernel void cv3(tensor<device half, dextents<int32_t, 4>> A [[buffer(0)]], tensor<device half, dextents<int32_t, 4>> W [[buffer(1)]],\n"
            "                tensor<device float, dextents<int32_t, 4>> D [[buffer(2)]], tensor<device float, dextents<int32_t, 1>> bias [[buffer(3)]], uint2 tg [[threadgroup_position_in_grid]]) {\n"
            "    constexpr auto d = convolution2d_descriptor(int4(8, 4, 4, 2), int4(3, 12, 10, 2), int2(3, 3), convolution2d_activation_layout::nhwc,\n"
            "        convolution2d_weights_layout::hwio, int2(2, 2), int2(1, 1), 1, false, convolution2d_descriptor::mode::multiply);\n"
            "    convolution2d<d, execution_simdgroups<2>> op;\n"
            "    auto Ds = D.slice(0, (int)tg.x * 4, (int)tg.y * 4, 0);\n"
            "    op.set_offsets(int2((int)tg.x * 8, (int)tg.y * 8));\n"
            "    auto cT = op.get_destination_cooperative_tensor<decltype(A), decltype(W), float>();\n"
            "    op.run(A, W, cT);\n"
            "    auto bT = op.get_destination_cooperative_tensor<decltype(A), decltype(W), float>(); bT.load(bias);\n"
            "    for (auto it = cT.begin(); it != cT.end(); it++) {\n"
            "        if (cT.is_valid_element(it)) { auto idx = it.get_multidimensional_index(); *it = max(*it + bT[it - cT.begin()], 0.0f) + float(idx[1] + 10 * idx[2] + 100 * idx[3]); }\n"
            "    }\n"
            "    cT.store(Ds);\n}\n";
        NSError *err = nil; id<MTLLibrary> lib = [D newLibraryWithSource:src options:nil error:&err]; NEED(lib, "cooperative-tensor source does not compile: %s", err.localizedDescription.UTF8String ?: "?");
        id<MTL4Compiler> comp = [D newCompilerWithDescriptor:[MTL4CompilerDescriptor new] error:&err]; NEED(comp, "no MTL4 compiler");
        id<MTLComputePipelineState> (^pipe)(NSString *) = ^id<MTLComputePipelineState>(NSString *n) { MTL4LibraryFunctionDescriptor *fd = [MTL4LibraryFunctionDescriptor new]; fd.name = n; fd.library = lib; MTL4ComputePipelineDescriptor *pd = [MTL4ComputePipelineDescriptor new]; pd.computeFunctionDescriptor = fd; NSError *e2 = nil; id<MTLComputePipelineState> r = [comp newComputePipelineStateWithDescriptor:pd compilerTaskOptions:nil error:&e2]; if (!r) printf("  %s: %s\n", n.UTF8String, e2.localizedDescription.UTF8String ?: "?"); return r; };
        id<MTLComputePipelineState> p1 = pipe(@"co1"); NEED(p1, "no pipeline co1 (cooperative matmul2d, device tensors)");
        id<MTLComputePipelineState> p2 = pipe(@"co2"); NEED(p2, "no pipeline co2 (cooperative matmul2d, threadgroup tensors)");
        id<MTLComputePipelineState> p3 = pipe(@"co3"); NEED(p3, "no pipeline co3 (cooperative matmul2d, one SIMD group)");
        id<MTLComputePipelineState> p4 = pipe(@"cv3"); NEED(p4, "no pipeline cv3 (cooperative convolution2d)");
        enum { M = 70, N = 40, K = 20 };
        id<MTLBuffer> ab = [D newBufferWithLength:M * K * 2 options:MTLResourceStorageModeShared], bb = [D newBufferWithLength:K * N * 2 options:MTLResourceStorageModeShared], cb = [D newBufferWithLength:M * N * 4 options:MTLResourceStorageModeShared];
        id<MTLBuffer> b2b = [D newBufferWithLength:M * N * 4 options:MTLResourceStorageModeShared], b1b = [D newBufferWithLength:N * 4 options:MTLResourceStorageModeShared];
        uint16_t *ah = ab.contents, *bh = bb.contents; static float av[M * K], bv[K * N]; float *b2v = b2b.contents, *b1v = b1b.contents;
        for (int m = 0; m < M; m++) for (int k = 0; k < K; k++) { av[m * K + k] = (float)((m + 2 * k) % 7 - 3); ah[m * K + k] = m4t_half(av[m * K + k]); }
        for (int k = 0; k < K; k++) for (int n = 0; n < N; n++) { bv[k * N + n] = (float)((3 * k + n) % 5 - 2); bh[k * N + n] = m4t_half(bv[k * N + n]); }
        for (int i = 0; i < M * N; i++) b2v[i] = (float)((i * 3) % 11 - 5);
        for (int n = 0; n < N; n++) b1v[n] = (float)(n % 4) * 2.0f - 3.0f;
        memset(cb.contents, 0x7f, M * N * 4);
        MTLTensorDescriptor *(^td)(NSInteger, NSInteger, MTLTensorDataType) = ^(NSInteger d0, NSInteger d1, MTLTensorDataType ty) { MTLTensorDescriptor *x = [MTLTensorDescriptor new]; NSInteger dd[2] = { d0, d1 }, ss[2] = { 1, d0 }; x.dimensions = [[MTLTensorExtents alloc] initWithRank:d1 ? 2 : 1 values:dd]; x.strides = [[MTLTensorExtents alloc] initWithRank:d1 ? 2 : 1 values:ss]; x.dataType = ty; x.usage = MTLTensorUsageCompute; return x; };
        id<MTLTensor> tA = [ab newTensorWithDescriptor:td(K, M, MTLTensorDataTypeFloat16) offset:0 error:&err], tB = [bb newTensorWithDescriptor:td(N, K, MTLTensorDataTypeFloat16) offset:0 error:&err], tC = [cb newTensorWithDescriptor:td(N, M, MTLTensorDataTypeFloat32) offset:0 error:&err];
        id<MTLTensor> tB2 = [b2b newTensorWithDescriptor:td(N, M, MTLTensorDataTypeFloat32) offset:0 error:&err], tB1 = [b1b newTensorWithDescriptor:td(N, 0, MTLTensorDataTypeFloat32) offset:0 error:&err];
        NEED(tA && tB && tC && tB2 && tB1, "no buffer tensors: %s", err.localizedDescription.UTF8String ?: "?");
        id<MTLBuffer> a2 = [D newBufferWithLength:512 options:MTLResourceStorageModeShared], b2 = [D newBufferWithLength:256 options:MTLResourceStorageModeShared], c2 = [D newBufferWithLength:512 options:MTLResourceStorageModeShared], c3 = [D newBufferWithLength:8 * 16 * 4 options:MTLResourceStorageModeShared];
        float a2v[256], bb2v[128]; for (int i = 0; i < 256; i++) { a2v[i] = (float)(i % 5 - 2); ((uint16_t *)a2.contents)[i] = m4t_half(a2v[i]); if (i < 128) { bb2v[i] = (float)((i * 3) % 7 - 3); ((uint16_t *)b2.contents)[i] = m4t_half(bb2v[i]); } }
        // convolution: A [C 3, W 12, H 10, N 2] half, W [O 8, I 3, KW 3, KH 3] half, D [O 8, W 6, H 5, N 2] float, bias [O]
        enum { C = 3, IW = 12, IH = 10, NB = 2, O = 8, KW = 3, KH = 3, OW = 6, OH = 5 };
        MTLTensorDescriptor *(^td4)(const NSInteger *, MTLTensorDataType) = ^(const NSInteger *dm, MTLTensorDataType ty) { MTLTensorDescriptor *x = [MTLTensorDescriptor new]; NSInteger ss[4] = { 1, dm[0], dm[0] * dm[1], dm[0] * dm[1] * dm[2] }; x.dimensions = [[MTLTensorExtents alloc] initWithRank:4 values:dm]; x.strides = [[MTLTensorExtents alloc] initWithRank:4 values:ss]; x.dataType = ty; x.usage = MTLTensorUsageCompute; return x; };
        const NSInteger da[4] = { C, IW, IH, NB }, dw[4] = { O, C, KW, KH }, dd[4] = { O, OW, OH, NB };
        id<MTLBuffer> cab = [D newBufferWithLength:C * IW * IH * NB * 2 options:MTLResourceStorageModeShared], cwb = [D newBufferWithLength:O * C * KW * KH * 2 options:MTLResourceStorageModeShared], cdb = [D newBufferWithLength:O * OW * OH * NB * 4 options:MTLResourceStorageModeShared], cbb = [D newBufferWithLength:O * 4 options:MTLResourceStorageModeShared];
        static float cav[C * IW * IH * NB], cwv[O * C * KW * KH]; float *cbv = cbb.contents;
        for (int i = 0; i < C * IW * IH * NB; i++) { cav[i] = (float)((i * 7) % 9 - 4); ((uint16_t *)cab.contents)[i] = m4t_half(cav[i]); }
        for (int i = 0; i < O * C * KW * KH; i++) { cwv[i] = (float)((i * 5) % 7 - 3); ((uint16_t *)cwb.contents)[i] = m4t_half(cwv[i]); }
        for (int o = 0; o < O; o++) cbv[o] = (float)(o * 3 - 10);
        memset(cdb.contents, 0x7f, O * OW * OH * NB * 4);
        id<MTLTensor> tcA = [cab newTensorWithDescriptor:td4(da, MTLTensorDataTypeFloat16) offset:0 error:&err], tcW = [cwb newTensorWithDescriptor:td4(dw, MTLTensorDataTypeFloat16) offset:0 error:&err], tcD = [cdb newTensorWithDescriptor:td4(dd, MTLTensorDataTypeFloat32) offset:0 error:&err], tcB = [cbb newTensorWithDescriptor:td(O, 0, MTLTensorDataTypeFloat32) offset:0 error:&err];
        NEED(tcA && tcW && tcD && tcB, "no convolution tensors: %s", err.localizedDescription.UTF8String ?: "?");
        MTL4ArgumentTableDescriptor *atd = [MTL4ArgumentTableDescriptor new]; atd.maxBufferBindCount = 5;
        id<MTL4ArgumentTable> t1 = [D newArgumentTableWithDescriptor:atd error:&err], t2 = [D newArgumentTableWithDescriptor:atd error:&err], t3 = [D newArgumentTableWithDescriptor:atd error:&err], t4 = [D newArgumentTableWithDescriptor:atd error:&err]; NEED(t1 && t2 && t3 && t4, "no argument tables");
        [t1 setResource:tA.gpuResourceID atBufferIndex:0]; [t1 setResource:tB.gpuResourceID atBufferIndex:1]; [t1 setResource:tC.gpuResourceID atBufferIndex:2]; [t1 setResource:tB2.gpuResourceID atBufferIndex:3]; [t1 setResource:tB1.gpuResourceID atBufferIndex:4];
        [t2 setAddress:a2.gpuAddress atIndex:0]; [t2 setAddress:b2.gpuAddress atIndex:1]; [t2 setAddress:c2.gpuAddress atIndex:2];
        [t3 setResource:tA.gpuResourceID atBufferIndex:0]; [t3 setResource:tB.gpuResourceID atBufferIndex:1]; [t3 setAddress:c3.gpuAddress atIndex:2];
        [t4 setResource:tcA.gpuResourceID atBufferIndex:0]; [t4 setResource:tcW.gpuResourceID atBufferIndex:1]; [t4 setResource:tcD.gpuResourceID atBufferIndex:2]; [t4 setResource:tcB.gpuResourceID atBufferIndex:3];
        id<MTL4CommandQueue> q = [D newMTL4CommandQueue]; NEED(q, "no MTL4 queue");
        id<MTLResidencySet> rs = [D newResidencySetWithDescriptor:[MTLResidencySetDescriptor new] error:&err];
        if (rs) { for (id x in @[ ab, bb, cb, b2b, b1b, a2, b2, c2, c3, cab, cwb, cdb, cbb, tA, tB, tC, tB2, tB1, tcA, tcW, tcD, tcB ]) [rs addAllocation:x]; [rs commit]; [q addResidencySet:rs]; }
        id<MTL4CommandAllocator> al = [D newCommandAllocator]; id<MTL4CommandBuffer> cmd = [D newCommandBuffer]; NEED(al && cmd, "no MTL4 allocator / command buffer");
        [cmd beginCommandBufferWithAllocator:al]; id<MTL4ComputeCommandEncoder> e = [cmd computeCommandEncoder];
        [e setComputePipelineState:p1]; [e setArgumentTable:t1]; [e dispatchThreadgroups:MTLSizeMake((N + 31) / 32, (M + 63) / 64, 1) threadsPerThreadgroup:MTLSizeMake(128, 1, 1)];
        [e setComputePipelineState:p2]; [e setArgumentTable:t2]; [e dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)];
        [e setComputePipelineState:p3]; [e setArgumentTable:t3]; [e dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)];
        [e setComputePipelineState:p4]; [e setArgumentTable:t4]; [e dispatchThreadgroups:MTLSizeMake((OW + 3) / 4, (OH + 3) / 4, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
        [e endEncoding]; [cmd endCommandBuffer];
        id<MTLSharedEvent> ev = [D newSharedEvent]; id<MTL4CommandBuffer> list[1] = { cmd }; [q commit:list count:1]; [q signalEvent:ev value:1];
        NEED([ev waitUntilSignaledValue:1 timeoutMS:60000], "event not signalled in 60 s");
        const float *c = cb.contents; int bad = 0;
        for (int m = 0; m < M; m++) for (int n = 0; n < N; n++) { float w = 0; for (int k = 0; k < K; k++) w += av[m * K + k] * bv[k * N + n];
            w += b2v[m * N + n] + b1v[n]; if (w < 0) w = 0; w += (float)(n % 32 - m % 64);
            if (c[m * N + n] != w && bad++ < 3) printf("  co1 C[%d, %d] = %g, expected %g\n", n, m, c[m * N + n], w); }
        if (bad) FAIL("co1 (cooperative matmul2d 64x32 tiles, two bias loads, relu, coordinates, store): %d wrong elements", bad);
        const float *cc = c2.contents;
        for (int m = 0; m < 16; m++) for (int n = 0; n < 8; n++) { float w = (float)((m * 8 + n) % 5); for (int k = 0; k < 16; k++) w += a2v[m * 16 + k] * bb2v[n * 16 + k]; if (cc[m * 8 + n] != w && bad++ < 3) printf("  co2 C[%d, %d] = %g, expected %g\n", n, m, cc[m * 8 + n], w); }
        if (bad) FAIL("co2 (cooperative matmul2d, threadgroup load / store, transpose right, accumulate): %d wrong elements", bad);
        const float *c3v = c3.contents;
        for (int m = 0; m < 8; m++) for (int n = 0; n < 16; n++) { float w = 4; for (int k = 0; k < K; k++) w += av[m * K + k] * bv[k * N + n]; if (c3v[m * 16 + n] != w && bad++ < 3) printf("  co3 C[%d, %d] = %g, expected %g\n", n, m, c3v[m * 16 + n], w); }
        if (bad) FAIL("co3 (cooperative matmul2d, one SIMD group, iterators, capacity 4): %d wrong elements", bad);
        const float *dv = cdb.contents;
        for (int n = 0; n < NB; n++) for (int y = 0; y < OH; y++) for (int x = 0; x < OW; x++) for (int o = 0; o < O; o++) {
            float w = 0; for (int ky = 0; ky < KH; ky++) for (int kx = 0; kx < KW; kx++) { int sx = x * 2 - 1 + kx, sy = y * 2 - 1 + ky; if (sx < 0 || sy < 0 || sx >= IW || sy >= IH) continue;
                for (int ch = 0; ch < C; ch++) w += cav[((n * IH + sy) * IW + sx) * C + ch] * cwv[((ky * KW + kx) * C + ch) * O + o]; }
            w += cbv[o]; if (w < 0) w = 0; w += (float)(x % 4 + 10 * (y % 4) + 100 * n);
            float g = dv[((n * OH + y) * OW + x) * O + o]; if (g != w && bad++ < 3) printf("  cv3 D[o %d, x %d, y %d, n %d] = %g, expected %g\n", o, x, y, n, g, w); }
        if (bad) FAIL("cv3 (cooperative convolution2d, rank-1 bias, relu, coordinates, store): %d wrong elements", bad);
        PASS(" (cooperative tensors: matmul2d device / threadgroup / one SIMD group, convolution2d; load, store, coordinates, iterators)");
    } else SKIP("needs macOS 26");
}
static void t_m4_coop_reduce(const char *T) {
    if (@available(macOS 26.0, *)) {
        NSString *src = @"#include <metal_stdlib>\n#include <metal_tensor>\n#include <MetalPerformancePrimitives/MetalPerformancePrimitives.h>\nusing namespace metal;\nusing namespace mpp::tensor_ops;\n"
            "kernel void rd1(tensor<device half, dextents<int32_t, 2>> A [[buffer(0)]], tensor<device half, dextents<int32_t, 2>> B [[buffer(1)]],\n"
            "                tensor<device float, dextents<int32_t, 1>> R [[buffer(2)]], tensor<device float, dextents<int32_t, 1>> Cc [[buffer(3)]],\n"
            "                tensor<device float, dextents<int32_t, 1>> start [[buffer(4)]], device int *flag [[buffer(5)]], uint t [[thread_index_in_threadgroup]]) {\n"
            "    constexpr auto desc = matmul2d_descriptor(16, 32, static_cast<int>(dynamic_extent));\n"
            "    matmul2d<desc, execution_simdgroup> op;\n"
            "    auto cT = op.get_destination_cooperative_tensor<decltype(A), decltype(B), float>();\n"
            "    op.run(A, B, cT);\n"
            "    auto rT = op.get_row_reduction_destination_cooperative_tensor<decltype(A), decltype(B), float>();\n"
            "    reduce_rows(cT, rT, reduction_operation::sum, 0.0f);\n"
            "    auto cc = op.get_column_reduction_destination_cooperative_tensor<decltype(A), decltype(B), float>();\n"
            "    cc.load(start);\n"
            "    reduce_columns(cT, cc, reduction_operation::max, -1000.0f);\n"
            "    for (auto it = rT.begin(); it != rT.end(); it++) { if (rT.is_valid_element(it)) { auto idx = it.get_multidimensional_index(); *it += float(idx[0]); } }\n"
            "    if (t == 0) flag[0] = is_iterator_compatible(cT, rT) ? 1 : 0;\n"
            "    rT.store(R);\n"
            "    cc.store(Cc);\n}\n"
            "kernel void in1(tensor<device half, dextents<int32_t, 2>> A [[buffer(0)]], tensor<device half, dextents<int32_t, 2>> B [[buffer(1)]],\n"
            "                tensor<device half, dextents<int32_t, 2>> B2 [[buffer(2)]], tensor<device float, dextents<int32_t, 2>> C [[buffer(3)]],\n"
            "                device int *flag [[buffer(4)]], uint t [[thread_index_in_threadgroup]]) {\n"
            "    constexpr auto d1 = matmul2d_descriptor(16, 32, static_cast<int>(dynamic_extent));\n"
            "    matmul2d<d1, execution_simdgroup> op1;\n"
            "    auto c1 = op1.get_destination_cooperative_tensor<decltype(A), decltype(B), float>();\n"
            "    op1.run(A, B, c1);\n"
            "    constexpr auto d2 = matmul2d_descriptor(16, 16, 32);\n"
            "    matmul2d<d2, execution_simdgroup> op2;\n"
            "    bool ok = op2.is_compatible_as_left_input<float, half, float>(c1);\n"
            "    auto l = op2.get_left_input_cooperative_tensor<float, half, float>(c1);\n"
            "    auto c2 = op2.get_destination_cooperative_tensor<decltype(l), decltype(B2), float>();\n"
            "    op2.run(l, B2, c2);\n"
            "    if (t == 0) flag[1] = ok ? 1 : 0;\n"
            "    c2.store(C);\n}\n"
            "kernel void in2(tensor<device float, dextents<int32_t, 2>> R3 [[buffer(0)]], tensor<device float, dextents<int32_t, 2>> C3 [[buffer(1)]]) {\n"
            "    constexpr auto d3 = matmul2d_descriptor(16, 32, 16);\n"
            "    matmul2d<d3, execution_simdgroup> op3;\n"
            "    auto l3 = op3.get_left_input_cooperative_tensor<float, float, float>();\n"
            "    auto r3 = op3.get_right_input_cooperative_tensor<float, float, float>();\n"
            "    for (auto it = l3.begin(); it != l3.end(); it++) { if (l3.is_valid_element(it)) { auto idx = it.get_multidimensional_index(); *it = float(idx[0] + 2 * idx[1]); } }\n"
            "    r3.load(R3);\n"
            "    op3.run(l3, r3, C3);\n}\n";
        NSError *err = nil; id<MTLLibrary> lib = [D newLibraryWithSource:src options:nil error:&err]; NEED(lib, "reduction / input source does not compile: %s", err.localizedDescription.UTF8String ?: "?");
        id<MTL4Compiler> comp = [D newCompilerWithDescriptor:[MTL4CompilerDescriptor new] error:&err]; NEED(comp, "no MTL4 compiler");
        id<MTLComputePipelineState> (^pipe)(NSString *) = ^id<MTLComputePipelineState>(NSString *n) { MTL4LibraryFunctionDescriptor *fd = [MTL4LibraryFunctionDescriptor new]; fd.name = n; fd.library = lib; MTL4ComputePipelineDescriptor *pd = [MTL4ComputePipelineDescriptor new]; pd.computeFunctionDescriptor = fd; NSError *e2 = nil; id<MTLComputePipelineState> r = [comp newComputePipelineStateWithDescriptor:pd compilerTaskOptions:nil error:&e2]; if (!r) printf("  %s: %s\n", n.UTF8String, e2.localizedDescription.UTF8String ?: "?"); return r; };
        id<MTLComputePipelineState> p1 = pipe(@"rd1"); NEED(p1, "no pipeline rd1 (reduce_rows / reduce_columns)");
        id<MTLComputePipelineState> p2 = pipe(@"in1"); NEED(p2, "no pipeline in1 (destination as the next left input)");
        id<MTLComputePipelineState> p3 = pipe(@"in2"); NEED(p3, "no pipeline in2 (both inputs cooperative)");
        enum { M = 16, N = 32, K = 20, N2 = 16 };
        MTLTensorDescriptor *(^td)(NSInteger, NSInteger, MTLTensorDataType) = ^(NSInteger d0, NSInteger d1, MTLTensorDataType ty) { MTLTensorDescriptor *x = [MTLTensorDescriptor new]; NSInteger dd[2] = { d0, d1 }, ss[2] = { 1, d0 }; x.dimensions = [[MTLTensorExtents alloc] initWithRank:d1 ? 2 : 1 values:dd]; x.strides = [[MTLTensorExtents alloc] initWithRank:d1 ? 2 : 1 values:ss]; x.dataType = ty; x.usage = MTLTensorUsageCompute; return x; };
        id<MTLBuffer> ab = [D newBufferWithLength:M * K * 2 options:MTLResourceStorageModeShared], bb = [D newBufferWithLength:K * N * 2 options:MTLResourceStorageModeShared], b2b = [D newBufferWithLength:N * N2 * 2 options:MTLResourceStorageModeShared];
        id<MTLBuffer> rb = [D newBufferWithLength:M * 4 options:MTLResourceStorageModeShared], ccb = [D newBufferWithLength:N * 4 options:MTLResourceStorageModeShared], sb = [D newBufferWithLength:N * 4 options:MTLResourceStorageModeShared];
        id<MTLBuffer> fb = [D newBufferWithLength:16 options:MTLResourceStorageModeShared], cb = [D newBufferWithLength:M * N2 * 4 options:MTLResourceStorageModeShared];
        id<MTLBuffer> r3b = [D newBufferWithLength:16 * N * 4 options:MTLResourceStorageModeShared], c3b = [D newBufferWithLength:M * N * 4 options:MTLResourceStorageModeShared];
        static float av[M * K], bv[K * N], b2v[N * N2]; float *sv = sb.contents, *r3v = r3b.contents;
        for (int i = 0; i < M * K; i++) { av[i] = (float)((i * 3) % 7 - 3); ((uint16_t *)ab.contents)[i] = m4t_half(av[i]); }
        for (int i = 0; i < K * N; i++) { bv[i] = (float)((i * 5) % 9 - 4); ((uint16_t *)bb.contents)[i] = m4t_half(bv[i]); }
        for (int i = 0; i < N * N2; i++) { b2v[i] = (float)(i % 5 - 2); ((uint16_t *)b2b.contents)[i] = m4t_half(b2v[i]); }
        for (int n = 0; n < N; n++) sv[n] = 999.0f;
        for (int i = 0; i < 16 * N; i++) r3v[i] = (float)((i * 7) % 11 - 5);
        memset(rb.contents, 0x7f, M * 4); memset(ccb.contents, 0x7f, N * 4); memset(cb.contents, 0x7f, M * N2 * 4); memset(c3b.contents, 0x7f, M * N * 4); memset(fb.contents, 0xff, 16);
        id<MTLTensor> tA = [ab newTensorWithDescriptor:td(K, M, MTLTensorDataTypeFloat16) offset:0 error:&err], tB = [bb newTensorWithDescriptor:td(N, K, MTLTensorDataTypeFloat16) offset:0 error:&err];
        id<MTLTensor> tB2 = [b2b newTensorWithDescriptor:td(N2, N, MTLTensorDataTypeFloat16) offset:0 error:&err], tC = [cb newTensorWithDescriptor:td(N2, M, MTLTensorDataTypeFloat32) offset:0 error:&err];
        id<MTLTensor> tR = [rb newTensorWithDescriptor:td(M, 0, MTLTensorDataTypeFloat32) offset:0 error:&err], tCc = [ccb newTensorWithDescriptor:td(N, 0, MTLTensorDataTypeFloat32) offset:0 error:&err], tS = [sb newTensorWithDescriptor:td(N, 0, MTLTensorDataTypeFloat32) offset:0 error:&err];
        id<MTLTensor> tR3 = [r3b newTensorWithDescriptor:td(N, 16, MTLTensorDataTypeFloat32) offset:0 error:&err], tC3 = [c3b newTensorWithDescriptor:td(N, M, MTLTensorDataTypeFloat32) offset:0 error:&err];
        NEED(tA && tB && tB2 && tC && tR && tCc && tS && tR3 && tC3, "no buffer tensors: %s", err.localizedDescription.UTF8String ?: "?");
        MTL4ArgumentTableDescriptor *atd = [MTL4ArgumentTableDescriptor new]; atd.maxBufferBindCount = 6;
        id<MTL4ArgumentTable> t1 = [D newArgumentTableWithDescriptor:atd error:&err], t2 = [D newArgumentTableWithDescriptor:atd error:&err], t3 = [D newArgumentTableWithDescriptor:atd error:&err]; NEED(t1 && t2 && t3, "no argument tables");
        [t1 setResource:tA.gpuResourceID atBufferIndex:0]; [t1 setResource:tB.gpuResourceID atBufferIndex:1]; [t1 setResource:tR.gpuResourceID atBufferIndex:2]; [t1 setResource:tCc.gpuResourceID atBufferIndex:3]; [t1 setResource:tS.gpuResourceID atBufferIndex:4]; [t1 setAddress:fb.gpuAddress atIndex:5];
        [t2 setResource:tA.gpuResourceID atBufferIndex:0]; [t2 setResource:tB.gpuResourceID atBufferIndex:1]; [t2 setResource:tB2.gpuResourceID atBufferIndex:2]; [t2 setResource:tC.gpuResourceID atBufferIndex:3]; [t2 setAddress:fb.gpuAddress atIndex:4];
        [t3 setResource:tR3.gpuResourceID atBufferIndex:0]; [t3 setResource:tC3.gpuResourceID atBufferIndex:1];
        id<MTL4CommandQueue> q = [D newMTL4CommandQueue]; NEED(q, "no MTL4 queue");
        id<MTLResidencySet> rs = [D newResidencySetWithDescriptor:[MTLResidencySetDescriptor new] error:&err];
        if (rs) { for (id x in @[ ab, bb, b2b, rb, ccb, sb, fb, cb, r3b, c3b, tA, tB, tB2, tC, tR, tCc, tS, tR3, tC3 ]) [rs addAllocation:x]; [rs commit]; [q addResidencySet:rs]; }
        id<MTL4CommandAllocator> al = [D newCommandAllocator]; id<MTL4CommandBuffer> cmd = [D newCommandBuffer]; NEED(al && cmd, "no MTL4 allocator / command buffer");
        [cmd beginCommandBufferWithAllocator:al]; id<MTL4ComputeCommandEncoder> e = [cmd computeCommandEncoder];
        const char *only = getenv("N48_CR_ONLY");   // debugging: dispatch one kernel (rd1 / in1 / in2)
        if (!only || strstr(only, "rd1")) { [e setComputePipelineState:p1]; [e setArgumentTable:t1]; [e dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)]; }
        [e barrierAfterEncoderStages:MTLStageDispatch beforeEncoderStages:MTLStageDispatch visibilityOptions:MTL4VisibilityOptionDevice];
        if (!only || strstr(only, "in1")) { [e setComputePipelineState:p2]; [e setArgumentTable:t2]; [e dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)]; }
        if (!only || strstr(only, "in2")) { [e setComputePipelineState:p3]; [e setArgumentTable:t3]; [e dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)]; }
        [e endEncoding]; [cmd endCommandBuffer];
        id<MTLSharedEvent> ev = [D newSharedEvent]; id<MTL4CommandBuffer> list[1] = { cmd }; [q commit:list count:1]; [q signalEvent:ev value:1];
        NEED([ev waitUntilSignaledValue:1 timeoutMS:60000], "event not signalled in 60 s");
        static float cm[M * N]; for (int m = 0; m < M; m++) for (int n = 0; n < N; n++) { float w = 0; for (int k = 0; k < K; k++) w += av[m * K + k] * bv[k * N + n]; cm[m * N + n] = w; }
        const float *r = rb.contents, *ccv = ccb.contents; const int *flag = fb.contents; int bad = 0;
        for (int m = 0; m < M; m++) { float w = 0; for (int n = 0; n < N; n++) w += cm[m * N + n]; w += (float)m; if (r[m] != w && bad++ < 3) printf("  rd1 rows[%d] = %g, expected %g\n", m, r[m], w); }
        for (int n = 0; n < N; n++) { float w = -1000.0f; for (int m = 0; m < M; m++) if (cm[m * N + n] > w) w = cm[m * N + n]; if (ccv[n] != w && bad++ < 3) printf("  rd1 columns[%d] = %g, expected %g\n", n, ccv[n], w); }
        if (bad) FAIL("rd1 (reduce_rows sum + coordinates, reduce_columns max over a loaded start): %d wrong elements", bad);
        if (flag[0] != 0 && flag[0] != 1) FAIL("rd1: is_iterator_compatible flag not written (%d)", flag[0]);
        if (flag[1] != 1) FAIL("in1: is_compatible_as_left_input = %d, expected 1", flag[1]);
        const float *c = cb.contents;
        for (int m = 0; m < M; m++) for (int n = 0; n < N2; n++) { float w = 0; for (int k = 0; k < N; k++) w += cm[m * N + k] * b2v[k * N2 + n]; if (c[m * N2 + n] != w && bad++ < 3) printf("  in1 C[%d, %d] = %g, expected %g\n", n, m, c[m * N2 + n], w); }
        if (bad) FAIL("in1 (a destination as the next left input, then matmul2d into a cooperative destination): %d wrong elements", bad);
        const float *c3 = c3b.contents;
        for (int m = 0; m < M; m++) for (int n = 0; n < N; n++) { float w = 0; for (int k = 0; k < 16; k++) w += (float)(k + 2 * m) * r3v[k * N + n]; if (c3[m * N + n] != w && bad++ < 3) printf("  in2 C[%d, %d] = %g, expected %g\n", n, m, c3[m * N + n], w); }
        if (bad) FAIL("in2 (both inputs cooperative: iterator fill + load, destination a tensor): %d wrong elements", bad);
        PASS(" (reduce_rows / reduce_columns, destination as left input, both inputs cooperative; is_iterator_compatible = %d)", flag[0]);
    } else SKIP("needs macOS 26");
}
// Metal 271: matmul2d element types beyond 270: int4 / uint4 right inputs (MTLTensorDataTypeInt4 / UInt4 tensors, two elements per
// byte, low 4 bits first), uint8 cooperative inputs (left loaded + lane-read, right gathered), bfloat on the fast kernel (4 SIMD groups).
static float m4t_h2f(uint16_t h) { const int e = (h >> 10) & 31, m = h & 1023; float v = e ? ldexpf((float)(m | 1024), e - 25) : ldexpf((float)m, -24); return (h & 0x8000) ? -v : v; }
static void t_m4_mpp_types(const char *T) {
    if (@available(macOS 26.0, *)) {
        NSString *src = @"#include <metal_stdlib>\n#include <metal_tensor>\n#include <MetalPerformancePrimitives/MetalPerformancePrimitives.h>\nusing namespace metal;\nusing namespace mpp::tensor_ops;\n"
            "#define T2(t) tensor<device t, dextents<int32_t, 2>>\n"
            "kernel void ty1(T2(half) A [[buffer(0)]], T2(int4b_format) B [[buffer(1)]], T2(half) C [[buffer(2)]]) {\n"
            "    constexpr auto d = matmul2d_descriptor(16, 32, static_cast<int>(dynamic_extent));\n"
            "    matmul2d<d, execution_simdgroup> op; op.run(A, B, C);\n}\n"
            "kernel void ty2(T2(half) A [[buffer(0)]], T2(uint4b_format) B [[buffer(1)]], T2(float) C [[buffer(2)]]) {\n"
            "    constexpr auto d = matmul2d_descriptor(16, 32, static_cast<int>(dynamic_extent));\n"
            "    matmul2d<d, execution_simdgroup> op;\n"
            "    auto cT = op.get_destination_cooperative_tensor<decltype(A), decltype(B), float>(); op.run(A, B, cT);\n"
            "    for (uint16_t i = 0; i < cT.get_capacity(); ++i) if (cT.is_valid_element(i)) cT[i] += 0.5f;\n"
            "    cT.store(C);\n}\n"
            "kernel void ty3(T2(uchar) L [[buffer(0)]], T2(uchar) B [[buffer(1)]], T2(int) C [[buffer(2)]], T2(uchar) R [[buffer(3)]], T2(int) C2 [[buffer(4)]], T2(uchar) A2 [[buffer(5)]]) {\n"
            "    constexpr auto d = matmul2d_descriptor(16, 32, 16);\n"
            "    matmul2d<d, execution_simdgroup> op;\n"
            "    auto l = op.get_left_input_cooperative_tensor<uchar, uchar, int>(); l.load(L);\n"
            "    auto cT = op.get_destination_cooperative_tensor<decltype(l), decltype(B), int>(); op.run(l, B, cT); cT.store(C);\n"
            "    auto r = op.get_right_input_cooperative_tensor<uchar, uchar, int>(); r.load(R);\n"
            "    op.run(A2, r, C2);\n}\n"
            "kernel void ty4(T2(int8_t) A [[buffer(0)]], T2(int4b_format) B [[buffer(1)]], T2(int) C [[buffer(2)]]) {\n"
            "    constexpr auto d = matmul2d_descriptor(16, 32, static_cast<int>(dynamic_extent));\n"
            "    matmul2d<d, execution_simdgroup> op; op.run(A, B, C);\n}\n"
            "kernel void ty5(T2(bfloat) A [[buffer(0)]], T2(bfloat) B [[buffer(1)]], T2(float) C [[buffer(2)]], uint2 tgid [[threadgroup_position_in_grid]]) {\n"
            "    constexpr auto d = matmul2d_descriptor(64, 32, static_cast<int>(dynamic_extent));\n"
            "    matmul2d<d, execution_simdgroups<4>> op;\n"
            "    auto mA = A.slice(0, tgid.y * 64); auto mB = B.slice(tgid.x * 32, 0); auto mC = C.slice(tgid.x * 32, tgid.y * 64);\n"
            "    op.run(mA, mB, mC);\n}\n";
        NSError *err = nil; id<MTLLibrary> lib = [D newLibraryWithSource:src options:nil error:&err]; NEED(lib, "type source does not compile: %s", err.localizedDescription.UTF8String ?: "?");
        id<MTL4Compiler> comp = [D newCompilerWithDescriptor:[MTL4CompilerDescriptor new] error:&err]; NEED(comp, "no MTL4 compiler");
        id<MTLComputePipelineState> (^pipe)(NSString *) = ^id<MTLComputePipelineState>(NSString *n) { MTL4LibraryFunctionDescriptor *fd = [MTL4LibraryFunctionDescriptor new]; fd.name = n; fd.library = lib; MTL4ComputePipelineDescriptor *pd = [MTL4ComputePipelineDescriptor new]; pd.computeFunctionDescriptor = fd; NSError *e2 = nil; id<MTLComputePipelineState> r = [comp newComputePipelineStateWithDescriptor:pd compilerTaskOptions:nil error:&e2]; if (!r) printf("  %s: %s\n", n.UTF8String, e2.localizedDescription.UTF8String ?: "?"); return r; };
        NSArray *names = @[ @"ty1", @"ty2", @"ty3", @"ty4", @"ty5" ]; NSMutableArray *pipes = [NSMutableArray array];
        for (NSString *n in names) { id<MTLComputePipelineState> p = pipe(n); NEED(p, "no pipeline %s", n.UTF8String); [pipes addObject:p]; }
        NSMutableArray *keep = [NSMutableArray array];
        // a buffer + its rank-2 tensor [d0, d1] (dimension 0 innermost); bytes for 4-bit types = elements / 2
        id<MTLTensor> (^ten)(NSInteger, NSInteger, NSInteger, id<MTLBuffer> __strong *) = ^id<MTLTensor>(NSInteger d0, NSInteger d1, NSInteger ty, id<MTLBuffer> __strong *buf) {
            const NSInteger es = (ty == MTLTensorDataTypeFloat32 || ty == MTLTensorDataTypeInt32) ? 8 : (ty == MTLTensorDataTypeFloat16 || ty == MTLTensorDataTypeBFloat16) ? 4 : (ty == 143 || ty == 144) ? 1 : 2;
            *buf = [D newBufferWithLength:d0 * d1 * es / 2 options:MTLResourceStorageModeShared]; memset((*buf).contents, 0x7f, d0 * d1 * es / 2);
            MTLTensorDescriptor *x = [MTLTensorDescriptor new]; NSInteger dd[2] = { d0, d1 }, ss[2] = { 1, d0 }; x.dimensions = [[MTLTensorExtents alloc] initWithRank:2 values:dd]; x.strides = [[MTLTensorExtents alloc] initWithRank:2 values:ss]; x.dataType = (MTLTensorDataType)ty; x.usage = MTLTensorUsageCompute;
            NSError *e3 = nil; id<MTLTensor> t = [*buf newTensorWithDescriptor:x offset:0 error:&e3]; if (!t) printf("  tensor type %ld: %s\n", (long)ty, e3.localizedDescription.UTF8String ?: "?");
            if (t) { [keep addObject:*buf]; [keep addObject:t]; } return t; };
        enum { M = 16, N = 32, K1 = 64, K3 = 16, M5 = 128, N5 = 64, K5 = 48 };
        // ty1 / ty2 / ty4: A [K1, M], B [N, K1] 4-bit
        id<MTLBuffer> a1, b1, c1, a2, b2, c2, l3, b3, c3, r3, c32, a32, a4, b4, c4, a5, b5, c5;
        id<MTLTensor> tA1 = ten(K1, M, MTLTensorDataTypeFloat16, &a1), tB1 = ten(N, K1, 143, &b1), tC1 = ten(N, M, MTLTensorDataTypeFloat16, &c1);
        id<MTLTensor> tA2 = ten(K1, M, MTLTensorDataTypeFloat16, &a2), tB2 = ten(N, K1, 144, &b2), tC2 = ten(N, M, MTLTensorDataTypeFloat32, &c2);
        id<MTLTensor> tL3 = ten(K3, M, MTLTensorDataTypeUInt8, &l3), tB3 = ten(N, K3, MTLTensorDataTypeUInt8, &b3), tC3 = ten(N, M, MTLTensorDataTypeInt32, &c3);
        id<MTLTensor> tR3 = ten(N, K3, MTLTensorDataTypeUInt8, &r3), tC32 = ten(N, M, MTLTensorDataTypeInt32, &c32), tA32 = ten(K3, M, MTLTensorDataTypeUInt8, &a32);
        id<MTLTensor> tA4 = ten(K1, M, MTLTensorDataTypeInt8, &a4), tB4 = ten(N, K1, 143, &b4), tC4 = ten(N, M, MTLTensorDataTypeInt32, &c4);
        id<MTLTensor> tA5 = ten(K5, M5, MTLTensorDataTypeBFloat16, &a5), tB5 = ten(N5, K5, MTLTensorDataTypeBFloat16, &b5), tC5 = ten(N5, M5, MTLTensorDataTypeFloat32, &c5);
        NEED(tA1 && tB1 && tC1 && tA2 && tB2 && tC2 && tL3 && tB3 && tC3 && tR3 && tC32 && tA32 && tA4 && tB4 && tC4 && tA5 && tB5 && tC5, "a tensor could not be made (int4 / uint4 tensors?)");
        static float A1[M * K1], A4[M * K1], A5[M5 * K5], B5[K5 * N5]; static int B1[K1 * N], B2[K1 * N], B4[K1 * N], L3[M * K3], B3[K3 * N], R3[K3 * N], A3[M * K3];
        for (int i = 0; i < M * K1; i++) { A1[i] = (float)((i * 3) % 5 - 2); ((uint16_t *)a1.contents)[i] = m4t_half(A1[i]); ((uint16_t *)a2.contents)[i] = m4t_half(A1[i]); A4[i] = (float)((i * 7) % 15 - 7); ((int8_t *)a4.contents)[i] = (int8_t)A4[i]; }
        memset(b1.contents, 0, K1 * N / 2); memset(b2.contents, 0, K1 * N / 2); memset(b4.contents, 0, K1 * N / 2);
        for (int i = 0; i < K1 * N; i++) { B1[i] = (i * 5) % 16 - 8; B2[i] = (i * 11) % 16; B4[i] = (i * 13) % 16 - 8;
            ((uint8_t *)b1.contents)[i / 2] |= (uint8_t)((B1[i] & 15) << ((i & 1) * 4)); ((uint8_t *)b2.contents)[i / 2] |= (uint8_t)((B2[i] & 15) << ((i & 1) * 4)); ((uint8_t *)b4.contents)[i / 2] |= (uint8_t)((B4[i] & 15) << ((i & 1) * 4)); }
        for (int i = 0; i < M * K3; i++) { L3[i] = (i * 37) % 256; ((uint8_t *)l3.contents)[i] = (uint8_t)L3[i]; A3[i] = (i * 53) % 256; ((uint8_t *)a32.contents)[i] = (uint8_t)A3[i]; }
        for (int i = 0; i < K3 * N; i++) { B3[i] = (i * 29) % 256; ((uint8_t *)b3.contents)[i] = (uint8_t)B3[i]; R3[i] = (i * 71) % 256; ((uint8_t *)r3.contents)[i] = (uint8_t)R3[i]; }
        for (int i = 0; i < M5 * K5; i++) { A5[i] = (float)((i * 3) % 9 - 4); uint32_t u; memcpy(&u, &A5[i], 4); ((uint16_t *)a5.contents)[i] = (uint16_t)(u >> 16); }
        for (int i = 0; i < K5 * N5; i++) { B5[i] = (float)((i * 7) % 5 - 2); uint32_t u; memcpy(&u, &B5[i], 4); ((uint16_t *)b5.contents)[i] = (uint16_t)(u >> 16); }
        MTL4ArgumentTableDescriptor *atd = [MTL4ArgumentTableDescriptor new]; atd.maxBufferBindCount = 6;
        NSArray *binds = @[ @[ tA1, tB1, tC1 ], @[ tA2, tB2, tC2 ], @[ tL3, tB3, tC3, tR3, tC32, tA32 ], @[ tA4, tB4, tC4 ], @[ tA5, tB5, tC5 ] ];
        id<MTL4CommandQueue> q = [D newMTL4CommandQueue]; NEED(q, "no MTL4 queue");
        id<MTLResidencySet> rs = [D newResidencySetWithDescriptor:[MTLResidencySetDescriptor new] error:&err];
        if (rs) { for (id x in keep) [rs addAllocation:x]; [rs commit]; [q addResidencySet:rs]; }
        id<MTL4CommandAllocator> al = [D newCommandAllocator]; id<MTL4CommandBuffer> cmd = [D newCommandBuffer]; NEED(al && cmd, "no MTL4 allocator / command buffer");
        [cmd beginCommandBufferWithAllocator:al]; id<MTL4ComputeCommandEncoder> e = [cmd computeCommandEncoder];
        NSMutableArray *tables = [NSMutableArray array];
        for (NSUInteger i = 0; i < pipes.count; i++) {
            id<MTL4ArgumentTable> t = [D newArgumentTableWithDescriptor:atd error:&err]; NEED(t, "no argument table"); [tables addObject:t];
            NSArray *b = binds[i]; for (NSUInteger j = 0; j < b.count; j++) [t setResource:((id<MTLTensor>)b[j]).gpuResourceID atBufferIndex:j];
            [e setComputePipelineState:pipes[i]]; [e setArgumentTable:t];
            if (i == 4) [e dispatchThreadgroups:MTLSizeMake(N5 / 32, M5 / 64, 1) threadsPerThreadgroup:MTLSizeMake(128, 1, 1)];
            else [e dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)];
        }
        [e endEncoding]; [cmd endCommandBuffer];
        id<MTLSharedEvent> ev = [D newSharedEvent]; id<MTL4CommandBuffer> list[1] = { cmd }; [q commit:list count:1]; [q signalEvent:ev value:1];
        NEED([ev waitUntilSignaledValue:1 timeoutMS:60000], "event not signalled in 60 s");
        int bad1 = 0, bad2 = 0, bad3 = 0, bad32 = 0, bad4 = 0, bad5 = 0;
        for (int m = 0; m < M; m++) for (int n = 0; n < N; n++) {
            float w1 = 0, w2 = 0; int w4 = 0; for (int k = 0; k < K1; k++) { w1 += A1[m * K1 + k] * (float)B1[k * N + n]; w2 += A1[m * K1 + k] * (float)B2[k * N + n]; w4 += (int)A4[m * K1 + k] * B4[k * N + n]; }
            const float g1 = m4t_h2f(((uint16_t *)c1.contents)[m * N + n]); if (g1 != w1 && bad1++ < 3) printf("  ty1 (half x int4) C[%d, %d] = %g, expected %g\n", n, m, g1, w1);
            const float g2 = ((float *)c2.contents)[m * N + n]; if (g2 != w2 + 0.5f && bad2++ < 3) printf("  ty2 (half x uint4, cooperative) C[%d, %d] = %g, expected %g\n", n, m, g2, w2 + 0.5f);
            const int g4 = ((int *)c4.contents)[m * N + n]; if (g4 != w4 && bad4++ < 3) printf("  ty4 (int8 x int4) C[%d, %d] = %d, expected %d\n", n, m, g4, w4);
            int w3 = 0, w32 = 0; for (int k = 0; k < K3; k++) { w3 += L3[m * K3 + k] * B3[k * N + n]; w32 += A3[m * K3 + k] * R3[k * N + n]; }
            const int g3 = ((int *)c3.contents)[m * N + n], g32 = ((int *)c32.contents)[m * N + n];
            if (g3 != w3 && bad3++ < 3) printf("  ty3 (uint8 cooperative left input) C[%d, %d] = %d, expected %d\n", n, m, g3, w3);
            if (g32 != w32 && bad32++ < 3) printf("  ty3 (uint8 cooperative right input) C2[%d, %d] = %d, expected %d\n", n, m, g32, w32);
        }
        for (int m = 0; m < M5; m++) for (int n = 0; n < N5; n++) { float w = 0; for (int k = 0; k < K5; k++) w += A5[m * K5 + k] * B5[k * N5 + n];
            const float g = ((float *)c5.contents)[m * N5 + n]; if (g != w && bad5++ < 3) printf("  ty5 (bfloat) C[%d, %d] = %g, expected %g\n", n, m, g, w); }
        if (bad1 + bad2 + bad3 + bad32 + bad4 + bad5) FAIL("wrong elements: half x int4 %d, half x uint4 cooperative %d, uint8 cooperative left %d / right %d, int8 x int4 %d, bfloat %d", bad1, bad2, bad3, bad32, bad4, bad5);
        PASS(" (half x int4, half x uint4 into a cooperative destination, int8 x int4, uint8 cooperative left / right inputs, bfloat 4 SIMD groups)");
    } else SKIP("needs macOS 26");
}
#define METAL3_TESTS X(m3_report) X(m3_argbuf_address) X(m3_argenc_device) X(m3_argbuf_texbuf) X(m3_bindless_array) X(m3_argbuf_fragment) X(m3_mesh) X(m3_mesh_object) X(m3_raytrace) X(m3_function_table) X(m3_metalfx_spatial) X(m3_io_load) X(m3_barycentric) X(m3_dynamic_library) X(m3_raster_order_groups) X(m3_sample_positions) X(m3_sample_positions_depth) X(m3_pull_model) X(m4_placement_sparse) X(m4_placement_sparse_texture) X(m3_motion_blur) X(m3_vertex_amplification) X(m3_large_buffer) X(m4_machine_learning) X(m4_shader_tensor) X(m4_tensor_ops) X(m4_conv2d) X(m4_coop_tensor) X(m4_coop_reduce) X(m4_mpp_types)
