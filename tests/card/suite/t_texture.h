// t_texture.h: texture creation, uploads, copies, sampling.
static BOOL UP(id<MTLTexture> t, NSUInteger level, NSUInteger slice, const void *bytes, NSUInteger w, NSUInteger h, NSUInteger rowBytes, NSUInteger total, const char *T) {
    id<MTLBuffer> b = [D newBufferWithBytes:bytes length:total options:MTLResourceStorageModeShared];
    id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
    [bl copyFromBuffer:b sourceOffset:0 sourceBytesPerRow:rowBytes sourceBytesPerImage:total sourceSize:MTLSizeMake(w, h, 1) toTexture:t destinationSlice:slice destinationLevel:level destinationOrigin:MTLOriginMake(0, 0, 0)];
    [bl endEncoding]; return COMMIT(cb, T);
}
static void FILL4(uint8_t *p, NSUInteger n, int r, int g, int b, int a) { for (NSUInteger i = 0; i < n; i++) { p[i * 4] = (uint8_t)r; p[i * 4 + 1] = (uint8_t)g; p[i * 4 + 2] = (uint8_t)b; p[i * 4 + 3] = (uint8_t)a; } }
// renders fragment function `fs` (which sees textures 0.. and samplers 0.. and four floats in buffer 0) over an RGBA8 target; out = pixel (30, 30)
static BOOL RUNF(id<MTLLibrary> l, NSString *fs, NSArray *tex, NSArray *smp, const float prm[4], uint8_t out[4], const char *T) {
    id<MTLTexture> c = RT(); id<MTLRenderPipelineState> p = RP(l, @"fsq", fs, MTLPixelFormatRGBA8Unorm, nil, T);
    if (!p) return NO;
    static const float zero[4] = { 0, 0, 0, 0 };
    if (!DRAW(PASSD(c, 0.1, 0.1, 0.1, 0.1), ^(id<MTLRenderCommandEncoder> e) {
        [e setRenderPipelineState:p]; [e setFragmentBytes:prm ? prm : zero length:16 atIndex:0];
        for (NSUInteger i = 0; i < tex.count; i++) [e setFragmentTexture:tex[i] atIndex:i];
        for (NSUInteger i = 0; i < smp.count; i++) [e setFragmentSamplerState:smp[i] atIndex:i];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }, T)) return NO;
    NSData *d = READ(c, 0, 0, 4, T); if (!d) return NO;
    memcpy(out, (const uint8_t *)d.bytes + (30 * W + 30) * 4, 4); return YES;
}
static BOOL EXP(const uint8_t o[4], int r, int g, int b, int tol, const char *T, const char *what) {
    if (abs(o[0] - r) > tol || abs(o[1] - g) > tol || abs(o[2] - b) > tol) { printf("  [%s] %s: got %d,%d,%d, expected %d,%d,%d\n", T, what, o[0], o[1], o[2], r, g, b); return NO; }
    return YES;
}
#define RUNX(fs, texs, smps, prm, r, g, b, tol, what) do { uint8_t o_[4]; if (!RUNF(l, fs, texs, smps, prm, o_, T)) { printf("  [%s] %s: did not run\n", T, what); ok = NO; } else ok &= EXP(o_, r, g, b, tol, T, what); } while (0)

static void t_formats_create(const char *T) {
    static const struct { MTLPixelFormat f; const char *n; int rt, wr, depth, bc; } F[] = {
        { MTLPixelFormatR8Unorm, "R8Unorm", 1, 1 }, { MTLPixelFormatRG8Unorm, "RG8Unorm", 1, 1 }, { MTLPixelFormatRGBA8Unorm, "RGBA8Unorm", 1, 1 }, { MTLPixelFormatRGBA8Unorm_sRGB, "RGBA8Unorm_sRGB", 1, 0 },
        { MTLPixelFormatBGRA8Unorm, "BGRA8Unorm", 1, 0 }, { MTLPixelFormatBGRA8Unorm_sRGB, "BGRA8Unorm_sRGB", 1, 0 }, { MTLPixelFormatRGB10A2Unorm, "RGB10A2Unorm", 1, 1 }, { MTLPixelFormatBGR10A2Unorm, "BGR10A2Unorm", 1, 0 },
        { MTLPixelFormatRG11B10Float, "RG11B10Float", 1, 1 }, { MTLPixelFormatRGB9E5Float, "RGB9E5Float", 0, 0 }, { MTLPixelFormatR16Float, "R16Float", 1, 1 }, { MTLPixelFormatRG16Float, "RG16Float", 1, 1 },
        { MTLPixelFormatRGBA16Float, "RGBA16Float", 1, 1 }, { MTLPixelFormatR32Float, "R32Float", 1, 1 }, { MTLPixelFormatRG32Float, "RG32Float", 1, 1 }, { MTLPixelFormatRGBA32Float, "RGBA32Float", 1, 1 },
        { MTLPixelFormatR16Unorm, "R16Unorm", 1, 1 }, { MTLPixelFormatRG16Unorm, "RG16Unorm", 1, 1 }, { MTLPixelFormatRGBA16Unorm, "RGBA16Unorm", 1, 1 }, { MTLPixelFormatR8Snorm, "R8Snorm", 1, 1 }, { MTLPixelFormatRGBA8Snorm, "RGBA8Snorm", 1, 1 },
        { MTLPixelFormatR8Uint, "R8Uint", 1, 1 }, { MTLPixelFormatR16Uint, "R16Uint", 1, 1 }, { MTLPixelFormatR32Uint, "R32Uint", 1, 1 }, { MTLPixelFormatRG32Uint, "RG32Uint", 1, 1 }, { MTLPixelFormatRGBA32Uint, "RGBA32Uint", 1, 1 },
        { MTLPixelFormatRGBA8Uint, "RGBA8Uint", 1, 1 }, { MTLPixelFormatRGBA16Uint, "RGBA16Uint", 1, 1 }, { MTLPixelFormatR32Sint, "R32Sint", 1, 1 }, { MTLPixelFormatRGBA16Sint, "RGBA16Sint", 1, 1 }, { MTLPixelFormatA8Unorm, "A8Unorm", 1, 0 },
        { MTLPixelFormatDepth16Unorm, "Depth16Unorm", 1, 0, 1 }, { MTLPixelFormatDepth32Float, "Depth32Float", 1, 0, 1 }, { MTLPixelFormatDepth32Float_Stencil8, "Depth32Float_Stencil8", 1, 0, 1 },
        { MTLPixelFormatDepth24Unorm_Stencil8, "Depth24Unorm_Stencil8", 1, 0, 1 }, { MTLPixelFormatStencil8, "Stencil8", 1, 0, 1 },
        { MTLPixelFormatBC1_RGBA, "BC1_RGBA", 0, 0, 0, 1 }, { MTLPixelFormatBC1_RGBA_sRGB, "BC1_RGBA_sRGB", 0, 0, 0, 1 }, { MTLPixelFormatBC2_RGBA, "BC2_RGBA", 0, 0, 0, 1 }, { MTLPixelFormatBC3_RGBA, "BC3_RGBA", 0, 0, 0, 1 }, { MTLPixelFormatBC3_RGBA_sRGB, "BC3_RGBA_sRGB", 0, 0, 0, 1 },
        { MTLPixelFormatBC4_RUnorm, "BC4_RUnorm", 0, 0, 0, 1 }, { MTLPixelFormatBC5_RGUnorm, "BC5_RGUnorm", 0, 0, 0, 1 }, { MTLPixelFormatBC6H_RGBUfloat, "BC6H_RGBUfloat", 0, 0, 0, 1 }, { MTLPixelFormatBC6H_RGBFloat, "BC6H_RGBFloat", 0, 0, 0, 1 },
        { MTLPixelFormatBC7_RGBAUnorm, "BC7_RGBAUnorm", 0, 0, 0, 1 }, { MTLPixelFormatBC7_RGBAUnorm_sRGB, "BC7_RGBAUnorm_sRGB", 0, 0, 0, 1 } };
    static const struct { MTLTextureType t; const char *n; } Ty[] = { { MTLTextureType2D, "2D" }, { MTLTextureType2DArray, "2DArray" }, { MTLTextureTypeCube, "Cube" }, { MTLTextureTypeCubeArray, "CubeArray" }, { MTLTextureType3D, "3D" }, { MTLTextureType2DMultisample, "2DMS4" } };
    int bad = 0, total = 0; NSMutableString *s = [NSMutableString string];
    for (size_t i = 0; i < sizeof F / sizeof F[0]; i++) for (size_t k = 0; k < sizeof Ty / sizeof Ty[0]; k++) for (int u = 0; u < 3; u++) {
        MTLTextureType ty = Ty[k].t;
        if (u == 1 && !F[i].rt) continue;                       // render target
        if (u == 2 && (!F[i].wr || F[i].depth)) continue;       // shader write
        if (ty == MTLTextureType2DMultisample && (F[i].bc || u != 1)) continue;
        if (ty == MTLTextureType3D && (F[i].depth || (F[i].bc && F[i].f != MTLPixelFormatBC1_RGBA))) continue;
        if (F[i].f == MTLPixelFormatDepth24Unorm_Stencil8 && !D.isDepth24Stencil8PixelFormatSupported) continue;
        MTLTextureDescriptor *d = [MTLTextureDescriptor new]; d.pixelFormat = F[i].f; d.textureType = ty; d.width = 16; d.height = 16; d.mipmapLevelCount = ty == MTLTextureType2DMultisample ? 1 : 3;
        d.depth = ty == MTLTextureType3D ? 4 : 1; d.arrayLength = (ty == MTLTextureType2DArray || ty == MTLTextureTypeCubeArray) ? 2 : 1; d.sampleCount = ty == MTLTextureType2DMultisample ? 4 : 1;
        d.usage = MTLTextureUsageShaderRead | (u == 1 ? MTLTextureUsageRenderTarget : 0) | (u == 2 ? MTLTextureUsageShaderWrite : 0); d.storageMode = MTLStorageModePrivate;
        total++;
        id<MTLTexture> t = nil; @try { t = TEXD(d); } @catch (NSException *ex) { t = nil; }
        if (!t) { bad++; [s appendFormat:@" %s/%s/%s", F[i].n, Ty[k].n, u == 0 ? "read" : u == 1 ? "target" : "write"]; }
    }
    if (bad) FAIL("%d of %d format / type / usage combinations give no texture:%s", bad, total, s.UTF8String);
    PASS(" (%d combinations)", total);
}
static void t_sample_filter_mips(const char *T) {
    BOOL ok = YES;
    id<MTLLibrary> l = LIB(@"struct P { float4 v; };\n"
        "fragment float4 f_s(V i [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]], constant P &p [[buffer(0)]]) { return t.sample(s, p.v.xy); }\n"
        "fragment float4 f_lod(V i [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]], constant P &p [[buffer(0)]]) { return t.sample(s, p.v.xy, level(p.v.z)); }\n"
        "fragment float4 f_bias(V i [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]], constant P &p [[buffer(0)]]) { return t.sample(s, i.uv * p.v.w, bias(p.v.z)); }\n"
        "fragment float4 f_read(V i [[stage_in]], texture2d<float> t [[texture(0)]], constant P &p [[buffer(0)]]) { return t.read(uint2(p.v.xy), uint(p.v.z)); }\n"
        "fragment float4 f_size(V i [[stage_in]], texture2d<float> t [[texture(0)]]) { return float4(t.get_width() / 255.0, t.get_height(1) / 255.0, t.get_num_mip_levels() / 255.0, 1.0); }\n"
        "fragment float4 f_gather(V i [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.gather(s, float2(0.5, 0.5), int2(0), component::x); }\n", T);
    NEED(l, "no library");
    // 2x2: red, green / blue, white
    const uint8_t q[16] = { 255, 0, 0, 255,  0, 255, 0, 255,  0, 0, 255, 255,  255, 255, 255, 255 };
    id<MTLTexture> t2 = TEXFILL(MTLPixelFormatRGBA8Unorm, 2, 2, q, 4, T); NEED(t2, "no 2x2 texture");
    id<MTLSamplerState> near = SAMP(nil), lin = SAMP(^(MTLSamplerDescriptor *d) { d.minFilter = d.magFilter = MTLSamplerMinMagFilterLinear; });
    const float c00[4] = { 0.25f, 0.25f, 0, 0 }, c11[4] = { 0.75f, 0.75f, 0, 0 }, mid[4] = { 0.5f, 0.5f, 0, 0 };
    RUNX(@"f_s", @[t2], @[near], c00, 255, 0, 0, 1, "nearest, texel 0,0");
    RUNX(@"f_s", @[t2], @[near], c11, 255, 255, 255, 1, "nearest, texel 1,1");
    RUNX(@"f_s", @[t2], @[lin], mid, 128, 128, 128, 2, "linear at the centre (average of four)");
    RUNX(@"f_gather", @[t2], @[near], NULL, 0, 255, 0, 1, "gather red channel (order: 0,1  1,1  1,0  0,0)");   // texels (0,1)=blue r=0, (1,1)=white r=255, (1,0)=green r=0, (0,0)=red r=255 -> x=0, y=255, z=0, w=255
    // an 8x8 texture with 4 levels: red, green, blue, white
    MTLTextureDescriptor *md = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:8 height:8 mipmapped:YES]; md.usage = MTLTextureUsageShaderRead; md.storageMode = MTLStorageModePrivate;
    id<MTLTexture> tm = TEXD(md); NEED(tm && tm.mipmapLevelCount == 4, "no mipmapped texture");
    static const int lc[4][3] = { { 255, 0, 0 }, { 0, 255, 0 }, { 0, 0, 255 }, { 255, 255, 255 } };
    for (NSUInteger lv = 0; lv < 4; lv++) { uint8_t b[256]; NSUInteger w = 8u >> lv; FILL4(b, w * w, lc[lv][0], lc[lv][1], lc[lv][2], 255); NEED(UP(tm, lv, 0, b, w, w, w * 4, w * w * 4, T), "mip upload"); }
    id<MTLSamplerState> mipn = SAMP(^(MTLSamplerDescriptor *d) { d.mipFilter = MTLSamplerMipFilterNearest; }), mipl = SAMP(^(MTLSamplerDescriptor *d) { d.mipFilter = MTLSamplerMipFilterLinear; }),
        clampd = SAMP(^(MTLSamplerDescriptor *d) { d.mipFilter = MTLSamplerMipFilterNearest; d.lodMinClamp = 2; }), aniso = SAMP(^(MTLSamplerDescriptor *d) { d.mipFilter = MTLSamplerMipFilterLinear; d.minFilter = d.magFilter = MTLSamplerMinMagFilterLinear; d.maxAnisotropy = 16; });
    NEED(aniso, "a sampler with maxAnisotropy 16 could not be created");
    for (int lv = 0; lv < 4; lv++) { const float p[4] = { 0.5f, 0.5f, (float)lv, 0 }; char w[40]; snprintf(w, sizeof w, "explicit level %d", lv); RUNX(@"f_lod", @[tm], @[mipn], p, lc[lv][0], lc[lv][1], lc[lv][2], 1, w); }
    { const float p[4] = { 0.5f, 0.5f, 0.5f, 0 }; RUNX(@"f_lod", @[tm], @[mipl], p, 128, 128, 0, 3, "level 0.5 with a linear mip filter"); }
    { const float p[4] = { 0.5f, 0.5f, 0, 0 }; RUNX(@"f_lod", @[tm], @[clampd], p, 0, 0, 255, 1, "lodMinClamp 2"); }
    { const float p[4] = { 0, 0, 0, 8.0f }; RUNX(@"f_bias", @[tm], @[mipn], p, 255, 0, 0, 1, "implicit LOD, one texel per pixel (level 0)"); }
    { const float p[4] = { 0, 0, 0, 16.0f }; RUNX(@"f_bias", @[tm], @[mipn], p, 0, 255, 0, 1, "implicit LOD, two texels per pixel (level 1)"); }
    { const float p[4] = { 0, 0, 2, 8.0f }; RUNX(@"f_bias", @[tm], @[mipn], p, 0, 0, 255, 1, "LOD bias +2"); }
    { const float p[4] = { 0, 0, 0, 4.0f }; RUNX(@"f_bias", @[tm], @[aniso], p, 255, 0, 0, 1, "anisotropic sampler, magnified (level 0)"); }
    { const float p[4] = { 1, 1, 1, 0 }; RUNX(@"f_read", @[tm], @[], p, 0, 255, 0, 1, "read() of level 1"); }
    RUNX(@"f_size", @[tm], @[], NULL, 8, 4, 4, 0, "get_width / get_height(1) / get_num_mip_levels");
    CHECK(ok); PASS("");
}
static void t_address_modes(const char *T) {
    BOOL ok = YES;
    id<MTLLibrary> l = LIB(@"struct P { float4 v; };\n fragment float4 f_s(V i [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]], constant P &p [[buffer(0)]]) { return t.sample(s, p.v.xy); }\n", T);
    // 4x1: red, green, blue, white
    const uint8_t q[16] = { 255, 0, 0, 255,  0, 255, 0, 255,  0, 0, 255, 255,  255, 255, 255, 255 };
    id<MTLTexture> t = TEXFILL(MTLPixelFormatRGBA8Unorm, 4, 1, q, 4, T); NEED(l && t, "no library / texture");
    const float p[4] = { 1.125f, 0.5f, 0, 0 }, pm[4] = { -0.125f, 0.5f, 0, 0 };
    RUNX(@"f_s", @[t], @[SAMP(^(MTLSamplerDescriptor *d) { d.sAddressMode = MTLSamplerAddressModeRepeat; })], p, 255, 0, 0, 1, "repeat");
    RUNX(@"f_s", @[t], @[SAMP(^(MTLSamplerDescriptor *d) { d.sAddressMode = MTLSamplerAddressModeClampToEdge; })], p, 255, 255, 255, 1, "clamp to edge");
    RUNX(@"f_s", @[t], @[SAMP(^(MTLSamplerDescriptor *d) { d.sAddressMode = MTLSamplerAddressModeMirrorRepeat; })], p, 255, 255, 255, 1, "mirror repeat");
    RUNX(@"f_s", @[t], @[SAMP(^(MTLSamplerDescriptor *d) { d.sAddressMode = MTLSamplerAddressModeClampToZero; })], p, 0, 0, 0, 1, "clamp to zero");
    RUNX(@"f_s", @[t], @[SAMP(^(MTLSamplerDescriptor *d) { d.sAddressMode = MTLSamplerAddressModeClampToBorderColor; d.borderColor = MTLSamplerBorderColorOpaqueWhite; })], pm, 255, 255, 255, 1, "border colour opaque white");
    RUNX(@"f_s", @[t], @[SAMP(^(MTLSamplerDescriptor *d) { d.sAddressMode = MTLSamplerAddressModeMirrorClampToEdge; })], pm, 255, 0, 0, 1, "mirror clamp to edge");
    CHECK(ok); PASS("");
}
static void t_cube_array_3d(const char *T) {
    BOOL ok = YES;
    id<MTLLibrary> l = LIB(@"struct P { float4 v; };\n"
        "fragment float4 f_cube(V i [[stage_in]], texturecube<float> t [[texture(0)]], sampler s [[sampler(0)]], constant P &p [[buffer(0)]]) { return t.sample(s, p.v.xyz); }\n"
        "fragment float4 f_arr(V i [[stage_in]], texture2d_array<float> t [[texture(0)]], sampler s [[sampler(0)]], constant P &p [[buffer(0)]]) { return t.sample(s, p.v.xy, uint(p.v.z)); }\n"
        "fragment float4 f_3d(V i [[stage_in]], texture3d<float> t [[texture(0)]], sampler s [[sampler(0)]], constant P &p [[buffer(0)]]) { return t.sample(s, p.v.xyz); }\n"
        "fragment float4 f_cubea(V i [[stage_in]], texturecube_array<float> t [[texture(0)]], sampler s [[sampler(0)]], constant P &p [[buffer(0)]]) { return t.sample(s, p.v.xyz, uint(p.v.w)); }\n", T);
    NEED(l, "no library");
    id<MTLSamplerState> s = SAMP(nil);
    static const int fc[6][3] = { { 255, 0, 0 }, { 0, 255, 0 }, { 0, 0, 255 }, { 255, 255, 0 }, { 0, 255, 255 }, { 255, 0, 255 } };   // +X -X +Y -Y +Z -Z
    static const float dir[6][4] = { { 1, 0, 0, 0 }, { -1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, -1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, -1, 0 } };
    MTLTextureDescriptor *cd = [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm size:4 mipmapped:NO]; cd.usage = MTLTextureUsageShaderRead; cd.storageMode = MTLStorageModePrivate;
    id<MTLTexture> cube = TEXD(cd);
    if (!cube) { printf("  [%s] no cube texture\n", T); ok = NO; }
    else for (int f = 0; f < 6; f++) { uint8_t b[64]; FILL4(b, 16, fc[f][0], fc[f][1], fc[f][2], 255); ok &= UP(cube, 0, f, b, 4, 4, 16, 64, T); char w[32]; snprintf(w, sizeof w, "cube face %d", f); RUNX(@"f_cube", @[cube], @[s], dir[f], fc[f][0], fc[f][1], fc[f][2], 1, w); }
    MTLTextureDescriptor *ad = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:4 height:4 mipmapped:NO]; ad.textureType = MTLTextureType2DArray; ad.arrayLength = 3; ad.usage = MTLTextureUsageShaderRead; ad.storageMode = MTLStorageModePrivate;
    id<MTLTexture> arr = TEXD(ad);
    if (!arr) { printf("  [%s] no 2D array texture\n", T); ok = NO; }
    else for (int k = 0; k < 3; k++) { uint8_t b[64]; FILL4(b, 16, fc[k][0], fc[k][1], fc[k][2], 255); ok &= UP(arr, 0, k, b, 4, 4, 16, 64, T); const float p[4] = { 0.5f, 0.5f, (float)k, 0 }; char w[32]; snprintf(w, sizeof w, "array slice %d", k); RUNX(@"f_arr", @[arr], @[s], p, fc[k][0], fc[k][1], fc[k][2], 1, w); }
    MTLTextureDescriptor *td = [MTLTextureDescriptor new]; td.textureType = MTLTextureType3D; td.pixelFormat = MTLPixelFormatRGBA8Unorm; td.width = td.height = 4; td.depth = 4; td.usage = MTLTextureUsageShaderRead; td.storageMode = MTLStorageModePrivate;
    id<MTLTexture> t3 = TEXD(td);
    if (!t3) { printf("  [%s] no 3D texture\n", T); ok = NO; }
    else {
        uint8_t b[256]; for (int z = 0; z < 4; z++) FILL4(b + z * 64, 16, fc[z][0], fc[z][1], fc[z][2], 255);
        id<MTLBuffer> bb = [D newBufferWithBytes:b length:256 options:MTLResourceStorageModeShared]; id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
        [bl copyFromBuffer:bb sourceOffset:0 sourceBytesPerRow:16 sourceBytesPerImage:64 sourceSize:MTLSizeMake(4, 4, 4) toTexture:t3 destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)]; [bl endEncoding]; ok &= COMMIT(cb, T);
        for (int z = 0; z < 4; z++) { const float p[4] = { 0.5f, 0.5f, (z + 0.5f) / 4, 0 }; char w[32]; snprintf(w, sizeof w, "3D slice %d", z); RUNX(@"f_3d", @[t3], @[s], p, fc[z][0], fc[z][1], fc[z][2], 1, w); }
    }
    MTLTextureDescriptor *cad = [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm size:4 mipmapped:NO]; cad.textureType = MTLTextureTypeCubeArray; cad.arrayLength = 2; cad.usage = MTLTextureUsageShaderRead; cad.storageMode = MTLStorageModePrivate;
    id<MTLTexture> ca = TEXD(cad);
    if (!ca) { printf("  [%s] no cube array texture\n", T); ok = NO; }
    else { uint8_t b[64]; FILL4(b, 16, 10, 200, 90, 255); ok &= UP(ca, 0, 6 + 3, b, 4, 4, 16, 64, T); const float p[4] = { 0, -1, 0, 1 }; RUNX(@"f_cubea", @[ca], @[s], p, 10, 200, 90, 1, "cube array: cube 1, face -Y"); }
    CHECK(ok); PASS("");
}
static void t_depth_sampling(const char *T) {
    BOOL ok = YES;
    id<MTLTexture> z = TEX(MTLPixelFormatDepth32Float, W, H, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead), c = RT();
    id<MTLRenderPipelineState> p = SOLIDP(MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float; }, T); NEED(z && p, "no depth texture / pipeline");
    MTLRenderPassDescriptor *pd = PASSD(c, 0, 0, 0, 1); pd.depthAttachment.texture = z; pd.depthAttachment.loadAction = MTLLoadActionClear; pd.depthAttachment.clearDepth = 1; pd.depthAttachment.storeAction = MTLStoreActionStore;
    id<MTLDepthStencilState> ds = DS(MTLCompareFunctionAlways, YES);
    CHECK(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:p]; [e setDepthStencilState:ds]; SOLID(e, 0.5, 1, 1, 1, 1); }, T));
    id<MTLLibrary> l = LIB(@"struct P { float4 v; };\n"
        "fragment float4 f_d(V i [[stage_in]], depth2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) { float d = t.sample(s, float2(0.5, 0.5)); return float4(d, d, d, 1.0); }\n"
        "fragment float4 f_cmp(V i [[stage_in]], depth2d<float> t [[texture(0)]], sampler s [[sampler(0)]], constant P &p [[buffer(0)]]) { float d = t.sample_compare(s, float2(0.5, 0.5), p.v.x); return float4(d, d, d, 1.0); }\n", T);
    id<MTLSamplerState> s = SAMP(nil), sc = SAMP(^(MTLSamplerDescriptor *d) { d.compareFunction = MTLCompareFunctionLess; d.minFilter = d.magFilter = MTLSamplerMinMagFilterLinear; }); NEED(l && sc, "no library / compare sampler");
    const float lo[4] = { 0.3f, 0, 0, 0 }, hi[4] = { 0.7f, 0, 0, 0 };
    RUNX(@"f_d", @[z], @[s], NULL, 128, 128, 128, 1, "depth read as a float");
    RUNX(@"f_cmp", @[z], @[sc], lo, 255, 255, 255, 1, "sample_compare, reference 0.3 < 0.5");
    RUNX(@"f_cmp", @[z], @[sc], hi, 0, 0, 0, 1, "sample_compare, reference 0.7 < 0.5");
    CHECK(ok); PASS("");
}
static void t_replace_get_bytes(const char *T) {
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:8 height:8 mipmapped:NO]; d.usage = MTLTextureUsageShaderRead; d.storageMode = MTLStorageModeManaged;
    id<MTLTexture> t = TEXD(d); NEED(t, "no managed texture");
    uint8_t in[256], out[256]; for (int i = 0; i < 256; i++) in[i] = (uint8_t)(i * 7 + 3);
    [t replaceRegion:MTLRegionMake2D(0, 0, 8, 8) mipmapLevel:0 withBytes:in bytesPerRow:32];
    uint8_t sub[16]; FILL4(sub, 4, 9, 8, 7, 6); [t replaceRegion:MTLRegionMake2D(2, 4, 2, 2) mipmapLevel:0 withBytes:sub bytesPerRow:8];
    memcpy(in + (4 * 8 + 2) * 4, sub, 8); memcpy(in + (5 * 8 + 2) * 4, sub, 8);
    memset(out, 0, sizeof out); [t getBytes:out bytesPerRow:32 fromRegion:MTLRegionMake2D(0, 0, 8, 8) mipmapLevel:0];
    if (memcmp(in, out, 256)) FAIL("replaceRegion + getBytes do not round-trip (first bytes %d %d %d %d, expected %d %d %d %d)", out[0], out[1], out[2], out[3], in[0], in[1], in[2], in[3]);
    NSData *g = READ(t, 0, 0, 4, T); if (!g || memcmp(g.bytes, in, 256)) FAIL("the GPU copy differs from what replaceRegion wrote");
    PASS("");
}
static void t_copy_texture(const char *T) {
    uint8_t a[256]; for (int i = 0; i < 64; i++) { a[i * 4] = (uint8_t)(i * 4); a[i * 4 + 1] = (uint8_t)(255 - i * 4); a[i * 4 + 2] = 77; a[i * 4 + 3] = 255; }
    id<MTLTexture> src = TEXFILL(MTLPixelFormatRGBA8Unorm, 8, 8, a, 4, T), dst = TEX(MTLPixelFormatRGBA8Unorm, 16, 16, MTLTextureUsageShaderRead); NEED(src && dst, "no textures");
    uint8_t z[1024]; memset(z, 0, sizeof z); NEED(UP(dst, 0, 0, z, 16, 16, 64, 1024, T), "clear upload");
    id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
    [bl copyFromTexture:src sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(2, 1, 0) sourceSize:MTLSizeMake(4, 3, 1) toTexture:dst destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(5, 9, 0)];
    [bl endEncoding]; CHECK(COMMIT(cb, T));
    NSData *g = READ(dst, 0, 0, 4, T); NEED(g, "no read-back"); const uint8_t *o = g.bytes;
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        const BOOL in = x >= 5 && x < 9 && y >= 9 && y < 12; const uint8_t *e = in ? a + ((y - 9 + 1) * 8 + (x - 5 + 2)) * 4 : z;
        if (memcmp(o + (y * 16 + x) * 4, e, 4)) FAIL("texel %d,%d is %d,%d,%d,%d, expected %d,%d,%d,%d", x, y, o[(y * 16 + x) * 4], o[(y * 16 + x) * 4 + 1], o[(y * 16 + x) * 4 + 2], o[(y * 16 + x) * 4 + 3], e[0], e[1], e[2], e[3]);
    }
    PASS("");
}
// BC1: 8 bytes per 4x4 block; colour0 == colour1 with zero indices is one solid colour
static void BC1(uint8_t *p, NSUInteger blocks, uint16_t c565) { for (NSUInteger i = 0; i < blocks; i++) { p[i * 8] = p[i * 8 + 2] = (uint8_t)(c565 & 255); p[i * 8 + 1] = p[i * 8 + 3] = (uint8_t)(c565 >> 8); memset(p + i * 8 + 4, 0, 4); } }
static id<MTLTexture> BCTEX(NSUInteger size, BOOL mips) {
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBC1_RGBA width:size height:size mipmapped:mips]; d.usage = MTLTextureUsageShaderRead; d.storageMode = MTLStorageModePrivate; return TEXD(d);
}
static const uint16_t kBC[4] = { 0xf800, 0x07e0, 0x001f, 0xffff }; static const int kBCrgb[4][3] = { { 255, 0, 0 }, { 0, 255, 0 }, { 0, 0, 255 }, { 255, 255, 255 } };
static BOOL bc_fill(id<MTLTexture> t, const char *T) {   // level n gets colour n
    for (NSUInteger lv = 0; lv < t.mipmapLevelCount; lv++) { NSUInteger w = MAX(1u, t.width >> lv), bw = (w + 3) / 4; uint8_t b[64 * 8]; BC1(b, bw * bw, kBC[lv & 3]); if (!UP(t, lv, 0, b, w, w, bw * 8, bw * bw * 8, T)) return NO; }
    return YES;
}
static BOOL bc_levels_ok(id<MTLLibrary> l, id<MTLTexture> t, const char *T, const char *what) {
    BOOL ok = YES; id<MTLSamplerState> s = SAMP(^(MTLSamplerDescriptor *d) { d.mipFilter = MTLSamplerMipFilterNearest; });
    for (NSUInteger lv = 0; lv < t.mipmapLevelCount; lv++) { const float p[4] = { 0.5f, 0.5f, (float)lv, 0 }; char w[80]; snprintf(w, sizeof w, "%s, level %lu", what, (unsigned long)lv); RUNX(@"f_lod", @[t], @[s], p, kBCrgb[lv & 3][0], kBCrgb[lv & 3][1], kBCrgb[lv & 3][2], 1, w); }
    return ok;
}
static NSString *const kLod = @"struct P { float4 v; };\n fragment float4 f_lod(V i [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]], constant P &p [[buffer(0)]]) { return t.sample(s, p.v.xy, level(p.v.z)); }\n";
static void t_bc_upload(const char *T) {
    id<MTLLibrary> l = LIB(kLod, T); id<MTLTexture> t = BCTEX(16, YES); NEED(l && t && t.mipmapLevelCount == 5, "no BC1 texture");
    CHECK(bc_fill(t, T)); CHECK(bc_levels_ok(l, t, T, "uploaded BC1")); PASS("");
}
static void bc_copy(const char *T, BOOL rounded) {
    id<MTLLibrary> l = LIB(kLod, T); id<MTLTexture> a = BCTEX(16, YES), b = BCTEX(16, YES); NEED(l && a && b, "no BC1 textures");
    CHECK(bc_fill(a, T));
    id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
    for (NSUInteger lv = 0; lv < 5; lv++) { NSUInteger w = MAX(1u, 16u >> lv); if (rounded) w = (w + 3) & ~3u;   // rounded: 4x4 for the 2x2 and 1x1 levels, as a Direct3D-style engine passes it
        [bl copyFromTexture:a sourceSlice:0 sourceLevel:lv sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(w, w, 1) toTexture:b destinationSlice:0 destinationLevel:lv destinationOrigin:MTLOriginMake(0, 0, 0)]; }
    [bl endEncoding]; CHECK(COMMIT(cb, T));
    CHECK(bc_levels_ok(l, b, T, rounded ? "BC1 copied with block-rounded sizes" : "BC1 copied level by level")); PASS("");
}
static void t_bc_copy_levels(const char *T) { bc_copy(T, NO); }
static void t_bc_copy_rounded_small_levels(const char *T) { bc_copy(T, YES); }
static void t_generate_mipmaps(const char *T) {
    BOOL ok = YES; id<MTLLibrary> l = LIB(kLod, T);
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:8 height:8 mipmapped:YES]; d.usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget; d.storageMode = MTLStorageModePrivate;
    id<MTLTexture> t = TEXD(d); NEED(l && t, "no texture");
    uint8_t b[256]; for (int i = 0; i < 64; i++) { const int v = ((i % 8) ^ (i / 8)) & 1 ? 255 : 0; b[i * 4] = b[i * 4 + 1] = b[i * 4 + 2] = (uint8_t)v; b[i * 4 + 3] = 255; }
    CHECK(UP(t, 0, 0, b, 8, 8, 32, 256, T));
    id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder]; [bl generateMipmapsForTexture:t]; [bl endEncoding]; CHECK(COMMIT(cb, T));
    id<MTLSamplerState> s = SAMP(^(MTLSamplerDescriptor *sd) { sd.mipFilter = MTLSamplerMipFilterNearest; });
    for (int lv = 1; lv < 4; lv++) { const float p[4] = { 0.5f, 0.5f, (float)lv, 0 }; char w[40]; snprintf(w, sizeof w, "generated level %d of a checkerboard", lv); RUNX(@"f_lod", @[t], @[s], p, 128, 128, 128, 3, w); }
    CHECK(ok); PASS("");
}
static void t_srgb_and_views(const char *T) {
    BOOL ok = YES;
    id<MTLLibrary> l = LIB(@"fragment float4 f_s(V i [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.sample(s, float2(0.5, 0.5)); }\n"
                            "fragment float4 f_a(V i [[stage_in]], texture2d_array<float> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.sample(s, float2(0.5, 0.5), 0); }\n", T); NEED(l, "no library");
    id<MTLSamplerState> s = SAMP(nil);
    // 0.5 linear written into an sRGB target is stored as 188
    id<MTLTexture> sr = TEX(MTLPixelFormatRGBA8Unorm_sRGB, W, H, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead); id<MTLRenderPipelineState> p = SOLIDP(MTLPixelFormatRGBA8Unorm_sRGB, nil, T);
    if (!sr || !p) { printf("  [%s] no sRGB render target\n", T); ok = NO; }
    else { ok &= DRAW(PASSD(sr, 0, 0, 0, 1), ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:p]; SOLID(e, 0, 0.5, 0.5, 0.5, 1); }, T);
        ok &= PX(READ(sr, 0, 0, 4, T), W, 30, 30, 188, 188, 188, 255, 2, NO, T, "linear 0.5 stored in an sRGB target");
        RUNX(@"f_s", @[sr], @[s], NULL, 128, 128, 128, 2, "sRGB texture sampled back to linear"); }
    // views: the sRGB twin of a UNORM texture, and one slice + level of an array
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:4 height:4 mipmapped:NO]; d.usage = MTLTextureUsageShaderRead | MTLTextureUsagePixelFormatView; d.storageMode = MTLStorageModePrivate;
    id<MTLTexture> u = TEXD(d); uint8_t b[64]; FILL4(b, 16, 188, 188, 188, 255);
    if (!u || !UP(u, 0, 0, b, 4, 4, 16, 64, T)) { printf("  [%s] no view-capable texture\n", T); ok = NO; }
    else { id<MTLTexture> v = [u newTextureViewWithPixelFormat:MTLPixelFormatRGBA8Unorm_sRGB];
        if (!v) { printf("  [%s] no sRGB view of a UNORM texture\n", T); ok = NO; } else RUNX(@"f_s", @[v], @[s], NULL, 128, 128, 128, 2, "sRGB view of a UNORM texture"); }
    MTLTextureDescriptor *ad = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:8 height:8 mipmapped:YES]; ad.textureType = MTLTextureType2DArray; ad.arrayLength = 3; ad.usage = MTLTextureUsageShaderRead | MTLTextureUsagePixelFormatView; ad.storageMode = MTLStorageModePrivate;
    id<MTLTexture> arr = TEXD(ad); FILL4(b, 16, 20, 40, 60, 255);
    if (!arr || !UP(arr, 1, 2, b, 4, 4, 16, 64, T)) { printf("  [%s] no array texture for the view test\n", T); ok = NO; }
    else { id<MTLTexture> v = [arr newTextureViewWithPixelFormat:MTLPixelFormatRGBA8Unorm textureType:MTLTextureType2D levels:NSMakeRange(1, 1) slices:NSMakeRange(2, 1)];
        if (!v) { printf("  [%s] no level / slice view of an array\n", T); ok = NO; } else RUNX(@"f_s", @[v], @[s], NULL, 20, 40, 60, 1, "2D view of slice 2, level 1 of an array"); }
    CHECK(ok); PASS("");
}
// every renderable colour format: render 0.25, 0.5, 0.75, 1 into it, sample it back into RGBA8
static void t_format_roundtrip(const char *T) {
    static const struct { MTLPixelFormat f; const char *n; int ch; } F[] = { { MTLPixelFormatRGBA8Unorm, "RGBA8Unorm", 4 }, { MTLPixelFormatBGRA8Unorm, "BGRA8Unorm", 4 }, { MTLPixelFormatRGB10A2Unorm, "RGB10A2Unorm", 4 }, { MTLPixelFormatBGR10A2Unorm, "BGR10A2Unorm", 4 },
        { MTLPixelFormatRG11B10Float, "RG11B10Float", 3 }, { MTLPixelFormatRGBA16Float, "RGBA16Float", 4 }, { MTLPixelFormatRGBA32Float, "RGBA32Float", 4 }, { MTLPixelFormatRGBA16Unorm, "RGBA16Unorm", 4 },
        { MTLPixelFormatR8Unorm, "R8Unorm", 1 }, { MTLPixelFormatRG8Unorm, "RG8Unorm", 2 }, { MTLPixelFormatR16Float, "R16Float", 1 }, { MTLPixelFormatRG16Float, "RG16Float", 2 }, { MTLPixelFormatR32Float, "R32Float", 1 }, { MTLPixelFormatRG32Float, "RG32Float", 2 },
        { MTLPixelFormatR16Unorm, "R16Unorm", 1 }, { MTLPixelFormatRG16Unorm, "RG16Unorm", 2 } };
    BOOL ok = YES; id<MTLLibrary> l = LIB(@"fragment float4 f_s(V i [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.sample(s, float2(0.5, 0.5)); }\n", T); NEED(l, "no library");
    id<MTLSamplerState> s = SAMP(nil);
    for (size_t i = 0; i < sizeof F / sizeof F[0]; i++) {
        id<MTLTexture> t = TEX(F[i].f, W, H, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead); id<MTLRenderPipelineState> p = t ? SOLIDP(F[i].f, nil, T) : nil;
        if (!t || !p) { printf("  [%s] %s: no render target / pipeline\n", T, F[i].n); ok = NO; continue; }
        if (!DRAW(PASSD(t, 0, 0, 0, 0), ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:p]; SOLID(e, 0, 0.25, 0.5, 0.75, 1); }, T)) { ok = NO; continue; }
        RUNX(@"f_s", @[t], @[s], NULL, 64, F[i].ch > 1 ? 128 : 0, F[i].ch > 2 ? 191 : 0, 2, F[i].n);
    }
    CHECK(ok); PASS("");
}
static void t_msaa_texture_read(const char *T) {
    BOOL ok = YES;
    MTLTextureDescriptor *md = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:H mipmapped:NO];
    md.textureType = MTLTextureType2DMultisample; md.sampleCount = 4; md.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead; md.storageMode = MTLStorageModePrivate;
    id<MTLTexture> ms = TEXD(md); NEED(ms, "no readable 4x MSAA texture");
    id<MTLRenderPipelineState> p = SOLIDP(MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.rasterSampleCount = 4; }, T); NEED(p, "no pipeline");
    MTLRenderPassDescriptor *pd = PASSD(ms, 0, 0, 0, 1); pd.colorAttachments[0].storeAction = MTLStoreActionStore;
    CHECK(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:p]; SOLID(e, 0, 0.2, 0.4, 0.6, 1); }, T));
    id<MTLLibrary> l = LIB(@"fragment float4 f_ms(V i [[stage_in]], texture2d_ms<float> t [[texture(0)]]) { float4 a = float4(0.0); for (uint k = 0; k < t.get_num_samples(); k++) a += t.read(uint2(30, 30), k); return a / float(t.get_num_samples()); }\n", T);
    RUNX(@"f_ms", @[ms], @[], NULL, 51, 102, 153, 2, "texture2d_ms read of all samples");
    CHECK(ok); PASS("");
}
// depth 2D arrays and depth cubes (shadow maps): render every slice / face, then sample and compare
static void t_depth_array_cube(const char *T) {
    BOOL ok = YES;
    id<MTLLibrary> l = LIB(@"struct P { float4 v; };\n"
        "fragment float4 f_da(V i [[stage_in]], depth2d_array<float> t [[texture(0)]], sampler s [[sampler(0)]], constant P &p [[buffer(0)]]) { float d = t.sample(s, float2(0.5, 0.5), uint(p.v.x)); return float4(d, d, d, 1.0); }\n"
        "fragment float4 f_dac(V i [[stage_in]], depth2d_array<float> t [[texture(0)]], sampler s [[sampler(0)]], constant P &p [[buffer(0)]]) { float d = t.sample_compare(s, float2(0.5, 0.5), uint(p.v.x), p.v.y); return float4(d, d, d, 1.0); }\n"
        "fragment float4 f_dc(V i [[stage_in]], depthcube<float> t [[texture(0)]], sampler s [[sampler(0)]], constant P &p [[buffer(0)]]) { float d = t.sample(s, p.v.xyz); return float4(d, d, d, 1.0); }\n", T);
    NEED(l, "no library");
    id<MTLRenderPipelineState> p = SOLIDP(MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float; }, T); NEED(p, "no pipeline");
    id<MTLDepthStencilState> ds = DS(MTLCompareFunctionAlways, YES); id<MTLTexture> c = RT();
    id<MTLSamplerState> s = SAMP(nil), sc = SAMP(^(MTLSamplerDescriptor *d) { d.compareFunction = MTLCompareFunctionLess; });
    for (int kind = 0; kind < 2; kind++) {
        MTLTextureDescriptor *d = kind == 0 ? [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:W height:H mipmapped:NO] : [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatDepth32Float size:W mipmapped:NO];
        if (kind == 0) { d.textureType = MTLTextureType2DArray; d.arrayLength = 3; }
        d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead; d.storageMode = MTLStorageModePrivate;
        id<MTLTexture> z = TEXD(d);
        if (!z) { printf("  [%s] no depth %s texture\n", T, kind == 0 ? "2D array" : "cube"); ok = NO; continue; }
        const int n = kind == 0 ? 3 : 6;
        for (int k = 0; k < n; k++) {
            MTLRenderPassDescriptor *pd = PASSD(c, 0, 0, 0, 1); pd.depthAttachment.texture = z; pd.depthAttachment.slice = (NSUInteger)k; pd.depthAttachment.loadAction = MTLLoadActionClear; pd.depthAttachment.clearDepth = 1; pd.depthAttachment.storeAction = MTLStoreActionStore;
            const float zv = kind == 0 ? 0.2f + 0.2f * k : 0.1f * (k + 1);
            ok &= DRAW(pd, ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:p]; [e setDepthStencilState:ds]; SOLID(e, zv, 1, 1, 1, 1); }, T);
        }
        if (kind == 0) {
            for (int k = 0; k < 3; k++) { const float q[4] = { (float)k, 0, 0, 0 }; const int e = (int)lroundf((0.2f + 0.2f * k) * 255); char w[40]; snprintf(w, sizeof w, "depth array slice %d", k); RUNX(@"f_da", @[z], @[s], q, e, e, e, 1, w); }
            const float lo[4] = { 1, 0.3f, 0, 0 }, hi[4] = { 1, 0.5f, 0, 0 };
            RUNX(@"f_dac", @[z], @[sc], lo, 255, 255, 255, 1, "depth array compare, 0.3 < 0.4");
            RUNX(@"f_dac", @[z], @[sc], hi, 0, 0, 0, 1, "depth array compare, 0.5 < 0.4");
        } else {
            static const float dir[6][4] = { { 1, 0, 0, 0 }, { -1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, -1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, -1, 0 } };
            for (int f = 0; f < 6; f++) { const int e = (int)lroundf(0.1f * (f + 1) * 255); char w[40]; snprintf(w, sizeof w, "depth cube face %d", f); RUNX(@"f_dc", @[z], @[s], dir[f], e, e, e, 1, w); }
        }
    }
    CHECK(ok); PASS("");
}
#define TEXTURE_TESTS X(formats_create) X(sample_filter_mips) X(address_modes) X(cube_array_3d) X(depth_sampling) X(replace_get_bytes) X(copy_texture) X(bc_upload) X(bc_copy_levels) X(bc_copy_rounded_small_levels) \
    X(generate_mipmaps) X(srgb_and_views) X(format_roundtrip) X(msaa_texture_read) X(depth_array_cube)
