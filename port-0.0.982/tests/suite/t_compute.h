// t_compute.h: compute kernels.
static id<MTLComputePipelineState> CP(id<MTLLibrary> l, NSString *fn, const char *T) {
    if (!l) return nil;
    id<MTLFunction> f = [l newFunctionWithName:fn]; if (!f) { printf("  [%s] kernel %s not in the library\n", T, fn.UTF8String); return nil; }
    NSError *e = nil; id<MTLComputePipelineState> p = [D newComputePipelineStateWithFunction:f error:&e];
    if (!p) printf("  [%s] compute pipeline failed: %s\n", T, e.localizedDescription.UTF8String);
    return p;
}
typedef void (^CEnc)(id<MTLComputeCommandEncoder> e);
static BOOL COMPUTE(CEnc enc, const char *T) { id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder]; enc(e); [e endEncoding]; return COMMIT(cb, T); }

static void t_compute_buffers(const char *T) {
    id<MTLLibrary> l = LIB(@"struct C { uint n; uint mul; };\n"
        "kernel void kb(uint3 g [[thread_position_in_grid]], constant C &c [[buffer(0)]], const device uint *in [[buffer(1)]], device uint *out [[buffer(2)]]) { if (g.x < c.n) out[g.x] = in[g.x] * c.mul + 1u; }\n"
        "kernel void katom(uint3 g [[thread_position_in_grid]], device atomic_uint *ctr [[buffer(0)]]) { atomic_fetch_add_explicit(ctr, g.x + 1u, memory_order_relaxed); }\n"
        "kernel void ktg(uint3 g [[thread_position_in_grid]], uint li [[thread_index_in_threadgroup]], uint3 gp [[threadgroup_position_in_grid]], device uint *out [[buffer(0)]]) {\n"
        "    threadgroup uint tmp[64]; tmp[li] = g.x * 2u + 1u; threadgroup_barrier(mem_flags::mem_threadgroup); if (li == 0) { uint s = 0; for (uint i = 0; i < 64; i++) s += tmp[i]; out[gp.x] = s; } }\n", T);
    id<MTLComputePipelineState> pb = CP(l, @"kb", T), pa = CP(l, @"katom", T), pt = CP(l, @"ktg", T); NEED(pb && pa && pt, "no compute pipeline");
    enum { N = 1000 };
    uint32_t in[1024], c[2] = { N, 3 }; const uint32_t *cp = c; for (int i = 0; i < 1024; i++) in[i] = (uint32_t)i * 2654435761u;
    id<MTLBuffer> bi = [D newBufferWithBytes:in length:sizeof in options:MTLResourceStorageModeShared], bo = [D newBufferWithLength:4096 + 64 options:MTLResourceStorageModeShared];
    id<MTLBuffer> bc = [D newBufferWithLength:16 options:MTLResourceStorageModeShared], bt = [D newBufferWithLength:64 options:MTLResourceStorageModeShared], ind = [D newBufferWithLength:32 options:MTLResourceStorageModeShared];
    memset(bo.contents, 0xcd, bo.length); memset(bc.contents, 0, 16); memset(bt.contents, 0, 64);
    ((uint32_t *)ind.contents)[4] = 4; ((uint32_t *)ind.contents)[5] = 1; ((uint32_t *)ind.contents)[6] = 1;   // indirect arguments at offset 16: 4 x 1 x 1 groups
    CHECK(COMPUTE(^(id<MTLComputeCommandEncoder> e) {
        [e setComputePipelineState:pb]; [e setBytes:cp length:8 atIndex:0]; [e setBuffer:bi offset:0 atIndex:1]; [e setBuffer:bo offset:32 atIndex:2];
        [e dispatchThreadgroups:MTLSizeMake(16, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
        [e setComputePipelineState:pa]; [e setBuffer:bc offset:0 atIndex:0]; [e dispatchThreads:MTLSizeMake(100, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)];   // non-uniform: 100 threads
        [e setComputePipelineState:pt]; [e setBuffer:bt offset:0 atIndex:0]; [e dispatchThreadgroupsWithIndirectBuffer:ind indirectBufferOffset:16 threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; }, T));
    const uint32_t *o = (const uint32_t *)((const char *)bo.contents + 32);
    for (int i = 0; i < N; i++) if (o[i] != in[i] * 3u + 1u) FAIL("buffer kernel: element %d is %u, expected %u", i, o[i], in[i] * 3u + 1u);
    if (o[N] != 0xcdcdcdcdu || o[-1] != 0xcdcdcdcdu) FAIL("buffer kernel wrote outside its range");
    if (*(const uint32_t *)bc.contents != 5050) FAIL("atomic counter over 100 threads (dispatchThreads) is %u, expected 5050", *(const uint32_t *)bc.contents);
    for (uint32_t g = 0; g < 4; g++) { uint32_t s = 0; for (uint32_t i = 0; i < 64; i++) s += (g * 64 + i) * 2 + 1; if (((const uint32_t *)bt.contents)[g] != s) FAIL("threadgroup memory + barrier (indirect dispatch): group %u gives %u, expected %u", g, ((const uint32_t *)bt.contents)[g], s); }
    if (((const uint32_t *)bt.contents)[4] != 0) FAIL("indirect dispatch ran more groups than the buffer says");
    PASS("");
}
static void t_compute_textures(const char *T) {
    id<MTLLibrary> l = LIB(@"kernel void kw(uint2 g [[thread_position_in_grid]], texture2d<float, access::write> o [[texture(0)]], texture2d<float, access::write> f [[texture(1)]], texture2d<float, access::write> h [[texture(2)]]) {\n"
        "    if (g.x >= o.get_width() || g.y >= o.get_height()) return; o.write(float4(g.x / 255.0, g.y / 255.0, 0.5, 1.0), g); f.write(float4(g.x + g.y * 100.0), g); h.write(float4(0.5, -2.0, float(g.x), 1.0), g); }\n"
        "kernel void krw(uint2 g [[thread_position_in_grid]], texture2d<float, access::read_write> f [[texture(0)]]) { if (g.x >= f.get_width() || g.y >= f.get_height()) return; f.write(f.read(g) * 2.0 + 1.0, g); }\n"
        "kernel void ks(uint2 g [[thread_position_in_grid]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]], texture2d<float, access::write> o [[texture(1)]]) {\n"
        "    if (g.x >= o.get_width() || g.y >= o.get_height()) return; o.write(t.sample(s, (float2(g) + 0.5) / float2(o.get_width(), o.get_height()), level(0)), g); }\n", T);
    id<MTLComputePipelineState> pw = CP(l, @"kw", T), prw = CP(l, @"krw", T), ps = CP(l, @"ks", T); NEED(pw && prw && ps, "no compute pipeline");
    const MTLTextureUsage rw = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    id<MTLTexture> o = TEX(MTLPixelFormatRGBA8Unorm, 40, 24, rw), f = TEX(MTLPixelFormatR32Float, 40, 24, rw), h = TEX(MTLPixelFormatRGBA16Float, 40, 24, rw), o2 = TEX(MTLPixelFormatRGBA8Unorm, 40, 24, rw);
    NEED(o && f && h && o2, "no writable textures");
    id<MTLSamplerState> s = SAMP(nil);
    CHECK(COMPUTE(^(id<MTLComputeCommandEncoder> e) {
        [e setComputePipelineState:pw]; [e setTexture:o atIndex:0]; [e setTexture:f atIndex:1]; [e setTexture:h atIndex:2]; [e dispatchThreadgroups:MTLSizeMake(5, 3, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
        [e setComputePipelineState:prw]; [e setTexture:f atIndex:0]; [e dispatchThreadgroups:MTLSizeMake(5, 3, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
        [e setComputePipelineState:ps]; [e setTexture:o atIndex:0]; [e setSamplerState:s atIndex:0]; [e setTexture:o2 atIndex:1]; [e dispatchThreadgroups:MTLSizeMake(5, 3, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)]; }, T));
    NSData *d = READ(o, 0, 0, 4, T), *df = READ(f, 0, 0, 4, T), *dh = READ(h, 0, 0, 8, T), *d2 = READ(o2, 0, 0, 4, T); NEED(d && df && dh && d2, "no read-back");
    for (int y = 0; y < 24; y++) for (int x = 0; x < 40; x++) {
        const uint8_t *p = (const uint8_t *)d.bytes + (y * 40 + x) * 4, *q = (const uint8_t *)d2.bytes + (y * 40 + x) * 4;
        if (p[0] != x || p[1] != y || abs(p[2] - 128) > 1 || p[3] != 255) FAIL("RGBA8 write: texel %d,%d is %d,%d,%d,%d", x, y, p[0], p[1], p[2], p[3]);
        if (memcmp(p, q, 4)) FAIL("sample in a kernel: texel %d,%d is %d,%d,%d,%d, expected %d,%d,%d,%d", x, y, q[0], q[1], q[2], q[3], p[0], p[1], p[2], p[3]);
        const float v = ((const float *)df.bytes)[y * 40 + x], ev = (x + y * 100.0f) * 2 + 1;
        if (v != ev) FAIL("R32Float write then read_write: texel %d,%d is %g, expected %g", x, y, v, ev);
        const uint16_t *hh = (const uint16_t *)dh.bytes + (y * 40 + x) * 4;
        if (hh[0] != 0x3800 || hh[1] != 0xc000 || hh[3] != 0x3c00) FAIL("RGBA16Float write: texel %d,%d is %04x %04x %04x %04x", x, y, hh[0], hh[1], hh[2], hh[3]);
    }
    PASS("");
}
// integer and control-flow code against the same code on the CPU
static uint32_t ref_mix(uint32_t x) {
    uint32_t h = x * 2654435761u; h ^= h >> 15; uint32_t acc = 0;
    for (uint32_t i = 0; i < 12; i++) {
        if ((h >> i) & 1u) { if (i % 3 == 0) continue; acc += h >> (i & 7); } else { acc ^= (h << (i & 5)) | i; if (acc > 0xf0000000u) break; }
        switch ((acc + i) & 3u) { case 0: acc += 7; break; case 1: acc = (acc << 3) | (acc >> 29); break; case 2: acc -= i * 5; break; default: acc ^= 0x9e3779b9u; }
    }
    int32_t s = (int32_t)(h ^ acc); s = s / 7 + s % 5; acc += (uint32_t)(s >> 3);
    acc += (uint32_t)__builtin_popcount(h) + (h ? (uint32_t)__builtin_clz(h) : 32u) + (uint32_t)(((uint64_t)h * 0x100000001b3ull) >> 32);
    return acc + (h < x ? h : x) + (h > x ? 3u : 5u);
}
static void t_compute_control_flow(const char *T) {
    id<MTLLibrary> l = LIB(@"static uint mixf(uint x) {\n"
        "    uint h = x * 2654435761u; h ^= h >> 15; uint acc = 0;\n"
        "    for (uint i = 0; i < 12; i++) {\n"
        "        if ((h >> i) & 1u) { if (i % 3 == 0) continue; acc += h >> (i & 7); } else { acc ^= (h << (i & 5)) | i; if (acc > 0xf0000000u) break; }\n"
        "        switch ((acc + i) & 3u) { case 0: acc += 7; break; case 1: acc = (acc << 3) | (acc >> 29); break; case 2: acc -= i * 5; break; default: acc ^= 0x9e3779b9u; }\n"
        "    }\n"
        "    int s = int(h ^ acc); s = s / 7 + s % 5; acc += uint(s >> 3);\n"
        "    acc += popcount(h) + clz(h) + uint((ulong(h) * 0x100000001b3ul) >> 32);\n"
        "    return acc + min(h, x) + (h > x ? 3u : 5u);\n}\n"
        "kernel void kc(uint3 g [[thread_position_in_grid]], device uint *out [[buffer(0)]]) { out[g.x] = mixf(g.x * 977u + 13u); }\n", T);
    id<MTLComputePipelineState> p = CP(l, @"kc", T); NEED(p, "no compute pipeline");
    id<MTLBuffer> b = [D newBufferWithLength:4096 options:MTLResourceStorageModeShared]; memset(b.contents, 0, 4096);
    CHECK(COMPUTE(^(id<MTLComputeCommandEncoder> e) { [e setComputePipelineState:p]; [e setBuffer:b offset:0 atIndex:0]; [e dispatchThreadgroups:MTLSizeMake(16, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; }, T));
    int bad = 0, first = -1; for (uint32_t i = 0; i < 1024; i++) if (((const uint32_t *)b.contents)[i] != ref_mix(i * 977u + 13u)) { bad++; if (first < 0) first = (int)i; }
    if (bad) FAIL("%d of 1024 results differ from the CPU (first: input %d gives %u, expected %u)", bad, first, ((const uint32_t *)b.contents)[first], ref_mix((uint32_t)first * 977u + 13u));
    PASS("");
}
// A compute kernel's [[stage_in]]: per-thread inputs fetched by Metal from buffers through a MTLStageInputOutputDescriptor (format, offset,
// stride, step function) and -setStageInRegion: (the first element). Engines run vertex / geometry stages as kernels this way.
static void t_kernel_stage_in(const char *T) {
    id<MTLLibrary> l = LIB(@"struct KI { float3 p [[attribute(0)]]; float4 c [[attribute(1)]]; };\n"
        "kernel void ksi(KI i [[stage_in]], uint3 g [[thread_position_in_grid]], device float4 *out [[buffer(2)]]) { out[g.x] = float4(i.p.x + i.p.y * 10.0 + i.p.z * 100.0, i.c.r, i.c.g + i.c.b * 2.0, i.c.a); }\n", T);
    NEED(l, "no library");
    MTLComputePipelineDescriptor *d = [MTLComputePipelineDescriptor new]; d.computeFunction = [l newFunctionWithName:@"ksi"];
    MTLStageInputOutputDescriptor *sd = [MTLStageInputOutputDescriptor stageInputOutputDescriptor];
    sd.attributes[0].format = MTLAttributeFormatFloat3; sd.attributes[0].offset = 4; sd.attributes[0].bufferIndex = 5;
    sd.attributes[1].format = MTLAttributeFormatUChar4Normalized; sd.attributes[1].offset = 16; sd.attributes[1].bufferIndex = 5;
    sd.layouts[5].stride = 20; sd.layouts[5].stepFunction = MTLStepFunctionThreadPositionInGridX; sd.layouts[5].stepRate = 1;
    d.stageInputDescriptor = sd;
    NSError *e = nil; id<MTLComputePipelineState> ps = [D newComputePipelineStateWithDescriptor:d options:0 reflection:nil error:&e];
    NEED(ps, "no compute pipeline: %s", e.localizedDescription.UTF8String);
    enum { N = 40, FIRST = 7, COUNT = 16 };
    uint8_t vb[8 + N * 20]; memset(vb, 0xee, sizeof vb);   // the layout starts 8 bytes into the buffer (bound with offset 8)
    for (int i = 0; i < N; i++) { float p3[3] = { (float)i, (float)(i % 3), (float)(i % 5) }; uint8_t *q = vb + 8 + i * 20; memcpy(q + 4, p3, 12); q[16] = (uint8_t)(i * 5); q[17] = 255; q[18] = 0; q[19] = (uint8_t)(255 - i); }
    id<MTLBuffer> bv = [D newBufferWithBytes:vb length:sizeof vb options:MTLResourceStorageModeShared], bo = [D newBufferWithLength:(COUNT + 2) * 16 options:MTLResourceStorageModeShared];
    memset(bo.contents, 0, bo.length);
    CHECK(COMPUTE(^(id<MTLComputeCommandEncoder> en) {
        [en setComputePipelineState:ps]; [en setBuffer:bv offset:8 atIndex:5]; [en setBuffer:bo offset:0 atIndex:2];
        [en setStageInRegion:MTLRegionMake1D(FIRST, COUNT)];
        [en dispatchThreads:MTLSizeMake(COUNT, 1, 1) threadsPerThreadgroup:MTLSizeMake(8, 1, 1)]; }, T));
    const float *o = (const float *)bo.contents;
    for (int k = 0; k < COUNT; k++) {
        const int i = FIRST + k; const float x0 = (float)i + (float)(i % 3) * 10.0f + (float)(i % 5) * 100.0f, x1 = (float)(uint8_t)(i * 5) / 255.0f, x2 = 1.0f, x3 = (float)(255 - i) / 255.0f;
        if (fabsf(o[k * 4] - x0) > 0.01f || fabsf(o[k * 4 + 1] - x1) > 0.003f || fabsf(o[k * 4 + 2] - x2) > 0.003f || fabsf(o[k * 4 + 3] - x3) > 0.003f)
            FAIL("thread %d (element %d): got %.3f %.3f %.3f %.3f, expected %.3f %.3f %.3f %.3f", k, i, o[k * 4], o[k * 4 + 1], o[k * 4 + 2], o[k * 4 + 3], x0, x1, x2, x3);
    }
    PASS("");
}
// The same with a source the CPU cannot see (a Private buffer filled by a blit) and two float4 attributes interleaved in 32-byte elements:
// what a renderer does when one kernel's output is the next kernel's stage input.
static void t_kernel_stage_in_gpu(const char *T) {
    id<MTLLibrary> l = LIB(@"struct KG { float4 a [[attribute(0)]]; float4 b [[attribute(1)]]; };\n"
        "kernel void ksg(KG i [[stage_in]], uint3 g [[thread_position_in_grid]], device float4 *out [[buffer(2)]]) { out[g.x] = i.a + i.b * 1000.0; }\n", T);
    NEED(l, "no library");
    MTLComputePipelineDescriptor *d = [MTLComputePipelineDescriptor new]; d.computeFunction = [l newFunctionWithName:@"ksg"];
    MTLStageInputOutputDescriptor *sd = [MTLStageInputOutputDescriptor stageInputOutputDescriptor];
    sd.attributes[0].format = MTLAttributeFormatFloat4; sd.attributes[0].offset = 0; sd.attributes[0].bufferIndex = 30;
    sd.attributes[1].format = MTLAttributeFormatFloat4; sd.attributes[1].offset = 16; sd.attributes[1].bufferIndex = 30;
    sd.layouts[30].stride = 32; sd.layouts[30].stepFunction = MTLStepFunctionThreadPositionInGridX; sd.layouts[30].stepRate = 1;
    d.stageInputDescriptor = sd;
    NSError *e = nil; id<MTLComputePipelineState> ps = [D newComputePipelineStateWithDescriptor:d options:0 reflection:nil error:&e];
    NEED(ps, "no compute pipeline: %s", e.localizedDescription.UTF8String);
    enum { N = 64, FIRST = 5, COUNT = 32 };
    float src[N * 8]; for (int i = 0; i < N; i++) for (int c = 0; c < 4; c++) { src[i * 8 + c] = (float)(i * 4 + c); src[i * 8 + 4 + c] = (float)(i + c) * 0.5f; }
    id<MTLBuffer> bs = [D newBufferWithBytes:src length:sizeof src options:MTLResourceStorageModeShared], bp = [D newBufferWithLength:sizeof src options:MTLResourceStorageModePrivate];
    id<MTLBuffer> bo = [D newBufferWithLength:COUNT * 16 options:MTLResourceStorageModeShared]; memset(bo.contents, 0, bo.length);
    { id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder]; [bl copyFromBuffer:bs sourceOffset:0 toBuffer:bp destinationOffset:0 size:sizeof src]; [bl endEncoding]; CHECK(COMMIT(cb, T)); }
    CHECK(COMPUTE(^(id<MTLComputeCommandEncoder> en) {
        [en setComputePipelineState:ps]; [en setBuffer:bp offset:0 atIndex:30]; [en setBuffer:bo offset:0 atIndex:2];
        [en setStageInRegion:MTLRegionMake1D(FIRST, COUNT)];
        [en dispatchThreads:MTLSizeMake(COUNT, 1, 1) threadsPerThreadgroup:MTLSizeMake(16, 1, 1)]; }, T));
    const float *o = (const float *)bo.contents;
    for (int k = 0; k < COUNT; k++) for (int c = 0; c < 4; c++) {
        const int i = FIRST + k; const float x = (float)(i * 4 + c) + (float)(i + c) * 0.5f * 1000.0f;
        if (fabsf(o[k * 4 + c] - x) > 0.01f) FAIL("thread %d component %d: got %.2f, expected %.2f (element %d of a Private buffer, stride 32)", k, c, o[k * 4 + c], x, i);
    }
    PASS("");
}


// A texture that was never written reads as zeros (Metal clears new textures; an engine's temporal volumes rely on it: the fog volume of Rise
// of the Tomb Raider started from stale memory and its NaNs never left). Twelve rounds: a 3D / 2D / 2D-array texture is filled with a large
// value by a kernel and released, then a new one of the same description is read by a kernel that sums |texel| over the depth / layers.
static void t_fresh_texture_zero(const char *T) {
    id<MTLLibrary> l = LIB(@"kernel void fill3(uint3 g [[thread_position_in_grid]], texture3d<float, access::write> o [[texture(0)]]) { if (g.x < o.get_width() && g.y < o.get_height() && g.z < o.get_depth()) o.write(float4(7000.0), g); }\n"
        "kernel void sum3(uint2 g [[thread_position_in_grid]], texture3d<float> t [[texture(0)]], texture2d<float, access::write> o [[texture(1)]]) {\n"
        "    if (g.x >= o.get_width() || g.y >= o.get_height()) return; float s = 0.0; for (uint z = 0; z < t.get_depth(); z++) { float4 v = t.read(uint3(g, z)); s += (v.x != 0.0 || v.y != 0.0 || v.z != 0.0) ? 1.0 : 0.0; } o.write(float4(s), g); }\n"
        "kernel void fill2(uint2 g [[thread_position_in_grid]], texture2d<float, access::write> o [[texture(0)]]) { if (g.x < o.get_width() && g.y < o.get_height()) o.write(float4(7000.0), g); }\n"
        "kernel void sum2(uint2 g [[thread_position_in_grid]], texture2d<float> t [[texture(0)]], texture2d<float, access::write> o [[texture(1)]]) {\n"
        "    if (g.x >= o.get_width() || g.y >= o.get_height()) return; float4 v = t.read(g); o.write(float4((v.x != 0.0 || v.y != 0.0 || v.z != 0.0) ? 1.0 : 0.0), g); }\n", T);
    id<MTLComputePipelineState> f3 = CP(l, @"fill3", T), s3 = CP(l, @"sum3", T), f2 = CP(l, @"fill2", T), s2 = CP(l, @"sum2", T); NEED(f3 && s3 && f2 && s2, "no compute pipeline");
    const MTLTextureUsage rw = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    static const struct { MTLPixelFormat f; const char *n; } F[] = { { MTLPixelFormatRG11B10Float, "RG11B10Float" }, { MTLPixelFormatRGBA16Float, "RGBA16Float" } };
    unsigned bad3 = 0, bad2 = 0; char first[160] = "";
    for (int round = 0; round < 12; round++) for (int fi = 0; fi < 2; fi++) {
        MTLTextureDescriptor *d3 = [MTLTextureDescriptor new]; d3.textureType = MTLTextureType3D; d3.pixelFormat = F[fi].f; d3.width = 160; d3.height = 90; d3.depth = 64; d3.usage = rw; d3.storageMode = MTLStorageModePrivate;
        MTLTextureDescriptor *d2 = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:F[fi].f width:320 height:180 mipmapped:NO]; d2.usage = rw; d2.storageMode = MTLStorageModePrivate;
        @autoreleasepool {   // dirty: two textures filled by a kernel, then released
            id<MTLTexture> a3 = TEXD(d3), a2 = TEXD(d2); NEED(a3 && a2, "no texture");
            CHECK(COMPUTE(^(id<MTLComputeCommandEncoder> e) {
                [e setComputePipelineState:f3]; [e setTexture:a3 atIndex:0]; [e dispatchThreadgroups:MTLSizeMake(20, 12, 8) threadsPerThreadgroup:MTLSizeMake(8, 8, 8)];
                [e setComputePipelineState:f2]; [e setTexture:a2 atIndex:0]; [e dispatchThreadgroups:MTLSizeMake(40, 23, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)]; }, T));
        }
        id<MTLTexture> b3 = TEXD(d3), b2 = TEXD(d2), o3 = TEX(MTLPixelFormatR32Float, 160, 90, rw), o2 = TEX(MTLPixelFormatR32Float, 320, 180, rw); NEED(b3 && b2 && o3 && o2, "no texture");
        CHECK(COMPUTE(^(id<MTLComputeCommandEncoder> e) {
            [e setComputePipelineState:s3]; [e setTexture:b3 atIndex:0]; [e setTexture:o3 atIndex:1]; [e dispatchThreadgroups:MTLSizeMake(20, 12, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
            [e setComputePipelineState:s2]; [e setTexture:b2 atIndex:0]; [e setTexture:o2 atIndex:1]; [e dispatchThreadgroups:MTLSizeMake(40, 23, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)]; }, T));
        NSData *r3 = READ(o3, 0, 0, 4, T), *r2 = READ(o2, 0, 0, 4, T); NEED(r3 && r2, "no read-back");
        unsigned n3 = 0, n2 = 0; for (int i = 0; i < 160 * 90; i++) n3 += (unsigned)((const float *)r3.bytes)[i]; for (int i = 0; i < 320 * 180; i++) n2 += (unsigned)((const float *)r2.bytes)[i];
        if ((n3 || n2) && !first[0]) snprintf(first, sizeof first, "round %d %s: %u of 921600 3D texels and %u of 57600 2D texels are not zero", round, F[fi].n, n3, n2);
        bad3 += n3; bad2 += n2;
    }
    if (bad3 || bad2) FAIL("a new texture is not empty (%s)", first);
    PASS("");
}

// The same for a 3D texture whose FIRST use is a render pass that clears (to zero, no draws): the pass covers one depth plane, the others
// must still read as zeros (Rise of the Tomb Raider opens its fog volumes this way; Metal 166). Plain and layered (renderTargetArrayLength).
static void t_fresh_3d_attachment(const char *T) {
    id<MTLLibrary> l = LIB(@"kernel void fill3(uint3 g [[thread_position_in_grid]], texture3d<float, access::write> o [[texture(0)]]) { if (g.x < o.get_width() && g.y < o.get_height() && g.z < o.get_depth()) o.write(float4(7000.0), g); }\n"
        "kernel void sum3(uint2 g [[thread_position_in_grid]], texture3d<float> t [[texture(0)]], texture2d<float, access::write> o [[texture(1)]]) {\n"
        "    if (g.x >= o.get_width() || g.y >= o.get_height()) return; float s = 0.0; for (uint z = 0; z < t.get_depth(); z++) { float4 v = t.read(uint3(g, z)); s += (v.x != 0.0 || v.y != 0.0 || v.z != 0.0) ? 1.0 : 0.0; } o.write(float4(s), g); }\n"
        "kernel void chk3(uint2 g [[thread_position_in_grid]], texture3d<float> t [[texture(0)]], texture2d<float, access::write> o [[texture(1)]]) {\n"
        "    if (g.x >= o.get_width() || g.y >= o.get_height()) return; float s = 0.0; for (uint z = 0; z < t.get_depth(); z++) { float4 v = t.read(uint3(g, z)); s += (abs(v.x - 0.5) > 0.02 || abs(v.y - 0.25) > 0.02 || abs(v.z - 2.0) > 0.1) ? 1.0 : 0.0; } o.write(float4(s), g); }\n", T);
    id<MTLComputePipelineState> f3 = CP(l, @"fill3", T), s3 = CP(l, @"sum3", T), h3 = CP(l, @"chk3", T); NEED(f3 && s3 && h3, "no compute pipeline");
    const MTLTextureUsage rw = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    unsigned bad = 0; char first[160] = "";
    for (int round = 0; round < 8; round++) for (int layered = 0; layered < 2; layered++) {
        MTLTextureDescriptor *d3 = [MTLTextureDescriptor new]; d3.textureType = MTLTextureType3D; d3.pixelFormat = MTLPixelFormatRG11B10Float; d3.width = 160; d3.height = 90; d3.depth = 64;
        d3.usage = rw; d3.storageMode = MTLStorageModePrivate;   // no render-target usage: that is how the game creates them (3D render targets are a gap of this driver)
        @autoreleasepool {
            id<MTLTexture> a3 = TEXD(d3); NEED(a3, "no 3D texture with render target usage");
            CHECK(COMPUTE(^(id<MTLComputeCommandEncoder> e) { [e setComputePipelineState:f3]; [e setTexture:a3 atIndex:0]; [e dispatchThreadgroups:MTLSizeMake(20, 12, 8) threadsPerThreadgroup:MTLSizeMake(8, 8, 8)]; }, T));
        }
        id<MTLTexture> b3 = TEXD(d3), o3 = TEX(MTLPixelFormatR32Float, 160, 90, rw); NEED(b3 && o3, "no texture");
        MTLRenderPassDescriptor *p = [MTLRenderPassDescriptor renderPassDescriptor];
        p.colorAttachments[0].texture = b3; p.colorAttachments[0].loadAction = MTLLoadActionClear; p.colorAttachments[0].storeAction = MTLStoreActionStore; p.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
        if (layered) p.renderTargetArrayLength = 64;
        id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLRenderCommandEncoder> re = [cb renderCommandEncoderWithDescriptor:p]; NEED(re, "no render encoder for a 3D attachment (%s)", layered ? "layered" : "plain");
        [re endEncoding]; CHECK(COMMIT(cb, T));
        CHECK(COMPUTE(^(id<MTLComputeCommandEncoder> e) { [e setComputePipelineState:s3]; [e setTexture:b3 atIndex:0]; [e setTexture:o3 atIndex:1]; [e dispatchThreadgroups:MTLSizeMake(20, 12, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)]; }, T));
        NSData *r3 = READ(o3, 0, 0, 4, T); NEED(r3, "no read-back");
        unsigned n3 = 0; for (int i = 0; i < 160 * 90; i++) n3 += (unsigned)((const float *)r3.bytes)[i];
        if (n3 && !first[0]) snprintf(first, sizeof first, "round %d, %s pass: %u of 921600 texels are not zero", round, layered ? "layered" : "plain", n3);
        bad += n3;
        if (layered) {   // a second layered pass with a colour: every depth plane takes it
            p.colorAttachments[0].clearColor = MTLClearColorMake(0.5, 0.25, 2.0, 1);
            cb = [Q commandBuffer]; re = [cb renderCommandEncoderWithDescriptor:p]; NEED(re, "no render encoder for the second layered pass"); [re endEncoding]; CHECK(COMMIT(cb, T));
            CHECK(COMPUTE(^(id<MTLComputeCommandEncoder> e) { [e setComputePipelineState:h3]; [e setTexture:b3 atIndex:0]; [e setTexture:o3 atIndex:1]; [e dispatchThreadgroups:MTLSizeMake(20, 12, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)]; }, T));
            r3 = READ(o3, 0, 0, 4, T); NEED(r3, "no read-back"); n3 = 0; for (int i = 0; i < 160 * 90; i++) n3 += (unsigned)((const float *)r3.bytes)[i];
            if (n3 && !first[0]) snprintf(first, sizeof first, "round %d, layered clear to 0.5, 0.25, 2: %u of 921600 texels differ", round, n3);
            bad += n3;
        }
    }
    if (bad) FAIL("a 3D texture opened by a clearing pass is not empty (%s)", first);
    PASS("");
}

// Bit tricks on float bits, as a Direct3D-bytecode port writes them (Rise of the Tomb Raider's character vertex shader: "the value if it is
// finite, else 0", built from an all-ones mask that travels through float registers as a NaN with every bit set). The bits must survive.
static void t_float_bit_masks(const char *T) {
    id<MTLLibrary> l = LIB(@"kernel void k(uint g [[thread_position_in_grid]], const device float4 *in [[buffer(0)]], device uint4 *out [[buffer(1)]]) {\n"
        "    float4 x = in[g];\n"
        "    uint4 fin = uint4((as_type<uint4>(x) & uint4(0x7f800000u)) != uint4(0x7f800000u)) * uint4(0xffffffffu);\n"   // all ones where x is finite
        "    float4 r2 = as_type<float4>(fin);\n"
        "    if (as_type<uint>(r2.x) != 0u) r2.x = as_type<float>(0xffffffffu);\n"
        "    if (as_type<uint>(r2.y) != 0u) r2.y = as_type<float>(0xffffffffu);\n"
        "    if (as_type<uint>(r2.z) != 0u) r2.z = as_type<float>(0xffffffffu);\n"
        "    if (as_type<uint>(r2.w) != 0u) r2.w = as_type<float>(0xffffffffu);\n"
        "    out[g * 2u] = as_type<uint4>(r2) & as_type<uint4>(x);\n"
        "    float4 m = as_type<float4>(uint4(0xffffffffu, 0x7fffffffu, 0x80000000u, 0x00ffffffu));\n"   // masks held in a float vector
        "    float4 sel = (in[g].x > 100.0) ? m.yxwz : m;\n"
        "    out[g * 2u + 1u] = as_type<uint4>(sel) & as_type<uint4>(x); }\n", T);
    id<MTLComputePipelineState> p = CP(l, @"k", T); NEED(p, "no compute pipeline");
    static const uint32_t in[4][4] = { { 0x3e99999au, 0x3f800000u, 0x7fc00000u, 0x7f800000u },      // 0.3, 1, NaN, +Inf
                                       { 0x00000000u, 0xbf000000u, 0xff800000u, 0xffffffffu },      // 0, -0.5, -Inf, NaN (all ones)
                                       { 0x3f666666u, 0x00000001u, 0x7f7fffffu, 0x7fa00000u },      // 0.9, a denormal, FLT_MAX, a signalling NaN
                                       { 0x42f00000u, 0x3dcccccdu, 0x7f800001u, 0xc1200000u } };    // 120 (takes the other mask order), 0.1, NaN, -10
    id<MTLBuffer> bi = [D newBufferWithBytes:in length:sizeof in options:MTLResourceStorageModeShared], bo = [D newBufferWithLength:4 * 2 * 16 options:MTLResourceStorageModeShared];
    CHECK(COMPUTE(^(id<MTLComputeCommandEncoder> e) { [e setComputePipelineState:p]; [e setBuffer:bi offset:0 atIndex:0]; [e setBuffer:bo offset:0 atIndex:1]; [e dispatchThreadgroups:MTLSizeMake(4, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)]; }, T));
    const uint32_t *o = (const uint32_t *)bo.contents;
    static const uint32_t mk[4] = { 0xffffffffu, 0x7fffffffu, 0x80000000u, 0x00ffffffu }, mk2[4] = { 0x7fffffffu, 0xffffffffu, 0x00ffffffu, 0x80000000u };
    for (int g = 0; g < 4; g++) for (int c = 0; c < 4; c++) {
        const uint32_t x = in[g][c], want = ((x & 0x7f800000u) != 0x7f800000u) ? x : 0u, got = o[g * 8 + c];
        if (got != want) FAIL("finite-or-zero of %08x is %08x, expected %08x (row %d component %d)", x, got, want, g, c);
        const uint32_t want2 = x & (g == 3 ? mk2[c] : mk[c]), got2 = o[g * 8 + 4 + c];
        if (got2 != want2) FAIL("mask from a float vector: %08x & mask is %08x, expected %08x (row %d component %d)", x, got2, want2, g, c);
    }
    PASS("");
}

// A new buffer reads as zeros (Metal zero-fills -newBufferWithLength:; an engine that leaves part of a per-frame buffer unwritten relies on
// it). Rounds of: buffers of several sizes filled with a pattern (shared: by the CPU, private: by a blit) and released, then new buffers of
// the same sizes checked byte by byte (private ones through a blit into a shared buffer).
static void t_fresh_buffer_zero(const char *T) {
    static const NSUInteger Sz[] = { 256, 4096, 65536, 262144, 1048576, 4194304 };
    unsigned long bad = 0; char first[160] = "";
    for (int round = 0; round < 6; round++) for (unsigned si = 0; si < sizeof Sz / sizeof Sz[0]; si++) {
        const NSUInteger n = Sz[si];
        @autoreleasepool {
            id<MTLBuffer> a = [D newBufferWithLength:n options:MTLResourceStorageModeShared], ap = [D newBufferWithLength:n options:MTLResourceStorageModePrivate]; NEED(a && ap, "no buffer");
            memset(a.contents, 0xAB, n);
            id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
            [bl copyFromBuffer:a sourceOffset:0 toBuffer:ap destinationOffset:0 size:n]; [bl endEncoding]; CHECK(COMMIT(cb, T));
        }
        id<MTLBuffer> b = [D newBufferWithLength:n options:MTLResourceStorageModeShared], bp = [D newBufferWithLength:n options:MTLResourceStorageModePrivate], rd = [D newBufferWithLength:n options:MTLResourceStorageModeShared];
        NEED(b && bp && rd, "no buffer");
        unsigned long nz = 0, nzp = 0; const uint8_t *p = (const uint8_t *)b.contents; for (NSUInteger i = 0; i < n; i++) nz += p[i] != 0;
        memset(rd.contents, 0x5A, n);
        id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
        [bl copyFromBuffer:bp sourceOffset:0 toBuffer:rd destinationOffset:0 size:n]; [bl endEncoding]; CHECK(COMMIT(cb, T));
        p = (const uint8_t *)rd.contents; for (NSUInteger i = 0; i < n; i++) nzp += p[i] != 0;
        if ((nz || nzp) && !first[0]) snprintf(first, sizeof first, "round %d, %lu bytes: %lu bytes of the shared and %lu bytes of the private buffer are not zero", round, (unsigned long)n, nz, nzp);
        bad += nz + nzp;
    }
    if (bad) FAIL("a new buffer is not empty (%s)", first);
    PASS("");
}
#define COMPUTE_TESTS X(compute_buffers) X(compute_textures) X(compute_control_flow) X(kernel_stage_in) X(kernel_stage_in_gpu) X(fresh_texture_zero) X(fresh_3d_attachment) X(float_bit_masks) X(fresh_buffer_zero)
