// t_render.h: rasterisation state, depth / stencil, blending, MSAA, draw calls.
static id<MTLRenderPipelineState> SOLIDP(MTLPixelFormat cf, void (^cfg)(MTLRenderPipelineDescriptor *d), const char *T) { return RP(LIB(@"", T), @"vz", @"fc", cf, cfg, T); }
static id<MTLDepthStencilState> DS(MTLCompareFunction f, BOOL write) {
    MTLDepthStencilDescriptor *d = [MTLDepthStencilDescriptor new]; d.depthCompareFunction = f; d.depthWriteEnabled = write; return [D newDepthStencilStateWithDescriptor:d];
}
#define CHECK(x) do { if (!(x)) { printf("FAIL %s\n", T); gFails++; return; } } while (0)

static void t_clear(const char *T) {
    id<MTLTexture> c = RT(); NEED(c, "no render target");
    CHECK(DRAW(PASSD(c, 0.25, 0.5, 0.75, 1), ^(id<MTLRenderCommandEncoder> e) {}, T));
    CHECK(PX(READ(c, 0, 0, 4, T), W, 10, 10, 64, 128, 191, 255, 2, NO, T, "clear"));
    PASS("");
}
static void t_solid_and_uv(const char *T) {
    id<MTLTexture> c = RT(); id<MTLLibrary> l = LIB(@"fragment float4 fuv(V i [[stage_in]]) { return float4(i.uv, 0, 1); }\n", T);
    id<MTLRenderPipelineState> p = RP(l, @"fsq", @"fuv", MTLPixelFormatRGBA8Unorm, nil, T); NEED(p, "no pipeline");
    CHECK(DRAW(PASSD(c, 0, 0, 0, 1), ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:p]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }, T));
    NSData *d = READ(c, 0, 0, 4, T);
    CHECK(PX(d, W, 0, 0, 2, 2, 0, 255, 2, NO, T, "top-left") & PX(d, W, 63, 0, 253, 2, 0, 255, 2, NO, T, "top-right") & PX(d, W, 0, 63, 2, 253, 0, 255, 2, NO, T, "bottom-left"));
    PASS("");
}
static void t_bgra_target(const char *T) {
    id<MTLTexture> c = TEX(MTLPixelFormatBGRA8Unorm, W, H, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead);
    id<MTLRenderPipelineState> p = SOLIDP(MTLPixelFormatBGRA8Unorm, nil, T); NEED(c && p, "no target / pipeline");
    CHECK(DRAW(PASSD(c, 0, 0, 0, 1), ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:p]; SOLID(e, 0, 1, 0.5, 0.25, 1); }, T));
    CHECK(PX(READ(c, 0, 0, 4, T), W, 30, 30, 255, 128, 64, 255, 2, YES, T, "bgra"));
    PASS("");
}
static void t_viewport_scissor(const char *T) {
    id<MTLTexture> c = RT(); id<MTLRenderPipelineState> p = SOLIDP(MTLPixelFormatRGBA8Unorm, nil, T); NEED(p, "no pipeline");
    CHECK(DRAW(PASSD(c, 0, 0, 0, 1), ^(id<MTLRenderCommandEncoder> e) {
        [e setRenderPipelineState:p];
        [e setViewport:(MTLViewport){ 32, 0, 32, 64, 0, 1 }]; SOLID(e, 0, 1, 1, 1, 1);                      // right half white
        [e setViewport:(MTLViewport){ 0, 0, 64, 64, 0, 1 }]; [e setScissorRect:(MTLScissorRect){ 0, 0, 64, 16 }]; SOLID(e, 0, 0, 1, 0, 1);   // top quarter green
    }, T));
    NSData *d = READ(c, 0, 0, 4, T);
    CHECK(PX(d, W, 10, 40, 0, 0, 0, 255, 1, NO, T, "left stays clear") & PX(d, W, 50, 40, 255, 255, 255, 255, 1, NO, T, "viewport half") & PX(d, W, 10, 5, 0, 255, 0, 255, 1, NO, T, "scissor band") & PX(d, W, 10, 20, 0, 0, 0, 255, 1, NO, T, "below the scissor"));
    PASS("");
}
static void t_depth_test(const char *T) {
    id<MTLTexture> c = RT(), z = TEX(MTLPixelFormatDepth32Float, W, H, MTLTextureUsageRenderTarget);
    id<MTLRenderPipelineState> p = SOLIDP(MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float; }, T);
    NEED(z && p, "no depth texture / pipeline");
    MTLRenderPassDescriptor *pd = PASSD(c, 0, 0, 0, 1); pd.depthAttachment.texture = z; pd.depthAttachment.loadAction = MTLLoadActionClear; pd.depthAttachment.clearDepth = 1; pd.depthAttachment.storeAction = MTLStoreActionDontCare;
    id<MTLDepthStencilState> ds = DS(MTLCompareFunctionLess, YES);
    CHECK(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) {
        [e setRenderPipelineState:p]; [e setDepthStencilState:ds];
        [e setViewport:(MTLViewport){ 0, 0, 64, 64, 0, 1 }];
        SOLID(e, 0.5, 1, 0, 0, 1);                                                     // red at 0.5 everywhere
        [e setScissorRect:(MTLScissorRect){ 0, 0, 32, 64 }]; SOLID(e, 0.7, 0, 1, 0, 1);   // green behind it on the left: must lose
        [e setScissorRect:(MTLScissorRect){ 32, 0, 32, 64 }]; SOLID(e, 0.3, 0, 0, 1, 1);  // blue in front on the right: must win
    }, T));
    NSData *d = READ(c, 0, 0, 4, T);
    CHECK(PX(d, W, 10, 30, 255, 0, 0, 255, 1, NO, T, "farther fragment rejected") & PX(d, W, 50, 30, 0, 0, 255, 255, 1, NO, T, "nearer fragment accepted"));
    PASS("");
}
static void t_depth_clip_clamp(const char *T) {
    id<MTLTexture> c = RT(); id<MTLRenderPipelineState> p = SOLIDP(MTLPixelFormatRGBA8Unorm, nil, T); NEED(p, "no pipeline");
    CHECK(DRAW(PASSD(c, 0, 0, 0, 1), ^(id<MTLRenderCommandEncoder> e) {
        [e setRenderPipelineState:p];
        [e setScissorRect:(MTLScissorRect){ 0, 0, 32, 64 }]; SOLID(e, 1.5, 1, 0, 0, 1);                                              // beyond the far plane, clipped
        [e setScissorRect:(MTLScissorRect){ 32, 0, 32, 64 }]; [e setDepthClipMode:MTLDepthClipModeClamp]; SOLID(e, 1.5, 0, 1, 0, 1);   // clamped: drawn
    }, T));
    NSData *d = READ(c, 0, 0, 4, T);
    CHECK(PX(d, W, 10, 30, 0, 0, 0, 255, 1, NO, T, "clip mode Clip must drop z > 1") & PX(d, W, 50, 30, 0, 255, 0, 255, 1, NO, T, "clip mode Clamp must keep z > 1"));
    PASS("");
}
static void t_stencil(const char *T) {
    MTLPixelFormat sf = MTLPixelFormatDepth32Float_Stencil8;
    id<MTLTexture> c = RT(), z = TEX(sf, W, H, MTLTextureUsageRenderTarget);
    id<MTLRenderPipelineState> p = SOLIDP(MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.depthAttachmentPixelFormat = sf; d.stencilAttachmentPixelFormat = sf; }, T);
    NEED(z && p, "no depth-stencil texture / pipeline");
    MTLRenderPassDescriptor *pd = PASSD(c, 0, 0, 0, 1);
    pd.depthAttachment.texture = z; pd.depthAttachment.loadAction = MTLLoadActionClear; pd.depthAttachment.clearDepth = 1;
    pd.stencilAttachment.texture = z; pd.stencilAttachment.loadAction = MTLLoadActionClear; pd.stencilAttachment.clearStencil = 0;
    MTLDepthStencilDescriptor *w = [MTLDepthStencilDescriptor new]; w.depthCompareFunction = MTLCompareFunctionAlways;
    MTLStencilDescriptor *sw = [MTLStencilDescriptor new]; sw.stencilCompareFunction = MTLCompareFunctionAlways; sw.depthStencilPassOperation = MTLStencilOperationReplace;
    w.frontFaceStencil = sw; w.backFaceStencil = sw;
    MTLDepthStencilDescriptor *r = [MTLDepthStencilDescriptor new]; r.depthCompareFunction = MTLCompareFunctionAlways;
    MTLStencilDescriptor *sr = [MTLStencilDescriptor new]; sr.stencilCompareFunction = MTLCompareFunctionEqual;
    r.frontFaceStencil = sr; r.backFaceStencil = sr;
    id<MTLDepthStencilState> dw = [D newDepthStencilStateWithDescriptor:w], dr = [D newDepthStencilStateWithDescriptor:r]; NEED(dw && dr, "no depth-stencil state");
    CHECK(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) {
        [e setRenderPipelineState:p]; [e setStencilReferenceValue:1];
        [e setDepthStencilState:dw]; [e setScissorRect:(MTLScissorRect){ 0, 0, 32, 64 }]; SOLID(e, 0, 0.5, 0.5, 0.5, 1);   // stencil = 1 on the left half
        [e setDepthStencilState:dr]; [e setScissorRect:(MTLScissorRect){ 0, 0, 64, 64 }]; SOLID(e, 0, 0, 1, 0, 1);         // green where stencil == 1
    }, T));
    NSData *d = READ(c, 0, 0, 4, T);
    CHECK(PX(d, W, 10, 30, 0, 255, 0, 255, 1, NO, T, "stencil equal passes") & PX(d, W, 50, 30, 0, 0, 0, 255, 1, NO, T, "stencil equal fails"));
    PASS("");
}
static void blend_case(const char *T, const char *what, void (^cfg)(MTLRenderPipelineColorAttachmentDescriptor *a), float cr, float cg, float cb, float ca, float sr, float sg, float sb, float sa, int er, int eg, int eb, int ea, BOOL *ok) {
    id<MTLTexture> c = RT(); id<MTLRenderPipelineState> p = SOLIDP(MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.colorAttachments[0].blendingEnabled = YES; cfg(d.colorAttachments[0]); }, T);
    if (!p) { *ok = NO; return; }
    if (!DRAW(PASSD(c, cr, cg, cb, ca), ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:p]; SOLID(e, 0, sr, sg, sb, sa); }, T)) { *ok = NO; return; }
    *ok &= PX(READ(c, 0, 0, 4, T), W, 30, 30, er, eg, eb, ea, 2, NO, T, what);
}
static void t_blend(const char *T) {
    BOOL ok = YES;
    blend_case(T, "srcAlpha / oneMinusSrcAlpha", ^(MTLRenderPipelineColorAttachmentDescriptor *a) {
        a.sourceRGBBlendFactor = a.sourceAlphaBlendFactor = MTLBlendFactorSourceAlpha; a.destinationRGBBlendFactor = a.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha; },
        0, 0, 1, 1, 1, 0, 0, 0.5, 128, 0, 128, 191, &ok);
    blend_case(T, "one / one", ^(MTLRenderPipelineColorAttachmentDescriptor *a) {
        a.sourceRGBBlendFactor = a.sourceAlphaBlendFactor = MTLBlendFactorOne; a.destinationRGBBlendFactor = a.destinationAlphaBlendFactor = MTLBlendFactorOne; },
        0.2, 0.2, 0.2, 0.2, 0.3, 0.4, 0.5, 0.3, 128, 153, 179, 128, &ok);
    blend_case(T, "max", ^(MTLRenderPipelineColorAttachmentDescriptor *a) {
        a.rgbBlendOperation = a.alphaBlendOperation = MTLBlendOperationMax; a.sourceRGBBlendFactor = a.sourceAlphaBlendFactor = MTLBlendFactorOne; a.destinationRGBBlendFactor = a.destinationAlphaBlendFactor = MTLBlendFactorOne; },
        0.2, 0.8, 0.5, 1, 0.6, 0.4, 0.5, 0.5, 153, 204, 128, 255, &ok);
    blend_case(T, "write mask (red only)", ^(MTLRenderPipelineColorAttachmentDescriptor *a) {
        a.sourceRGBBlendFactor = a.sourceAlphaBlendFactor = MTLBlendFactorOne; a.destinationRGBBlendFactor = a.destinationAlphaBlendFactor = MTLBlendFactorZero; a.writeMask = MTLColorWriteMaskRed; },
        0.2, 0.2, 0.2, 0.2, 1, 1, 1, 1, 255, 51, 51, 51, &ok);
    blend_case(T, "blend colour constant", ^(MTLRenderPipelineColorAttachmentDescriptor *a) {
        a.sourceRGBBlendFactor = a.sourceAlphaBlendFactor = MTLBlendFactorBlendColor; a.destinationRGBBlendFactor = a.destinationAlphaBlendFactor = MTLBlendFactorZero; },
        0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, &ok);   // the default blend colour is 0,0,0,0
    CHECK(ok); PASS("");
}
static void t_mrt_independent_blend(const char *T) {
    id<MTLTexture> c0 = RT(), c1 = RT(), c2 = TEX(MTLPixelFormatRGBA16Float, W, H, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead);
    id<MTLLibrary> l = LIB(@"struct O { float4 a [[color(0)]]; float4 b [[color(1)]]; float4 c [[color(2)]]; };\n"
                            "fragment O fm(V i [[stage_in]]) { O o; o.a = float4(0.5); o.b = float4(0.5); o.c = float4(2.0, -1.0, 0.25, 1.0); return o; }\n", T);
    id<MTLRenderPipelineState> p = RP(l, @"fsq", @"fm", MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) {
        d.colorAttachments[1].pixelFormat = MTLPixelFormatRGBA8Unorm; d.colorAttachments[2].pixelFormat = MTLPixelFormatRGBA16Float;
        d.colorAttachments[1].blendingEnabled = YES; d.colorAttachments[1].sourceRGBBlendFactor = d.colorAttachments[1].sourceAlphaBlendFactor = MTLBlendFactorOne;
        d.colorAttachments[1].destinationRGBBlendFactor = d.colorAttachments[1].destinationAlphaBlendFactor = MTLBlendFactorOne; }, T);
    NEED(p && c2, "no pipeline / float target");
    MTLRenderPassDescriptor *pd = PASSD(c0, 0.25, 0.25, 0.25, 0.25);
    for (int i = 1; i < 3; i++) { pd.colorAttachments[i].texture = i == 1 ? c1 : c2; pd.colorAttachments[i].loadAction = MTLLoadActionClear; pd.colorAttachments[i].storeAction = MTLStoreActionStore; pd.colorAttachments[i].clearColor = MTLClearColorMake(0.25, 0.25, 0.25, 0.25); }
    CHECK(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:p]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }, T));
    BOOL ok = PX(READ(c0, 0, 0, 4, T), W, 30, 30, 128, 128, 128, 128, 2, NO, T, "attachment 0 (no blending)") & PX(READ(c1, 0, 0, 4, T), W, 30, 30, 191, 191, 191, 191, 2, NO, T, "attachment 1 (additive)");
    NSData *f = READ(c2, 0, 0, 8, T);
    if (f) { const uint16_t *h = (const uint16_t *)f.bytes + (30 * W + 30) * 4;   // half floats: 2.0 = 0x4000, -1.0 = 0xbc00, 0.25 = 0x3400, 1.0 = 0x3c00
        if (h[0] != 0x4000 || h[1] != 0xbc00 || h[2] != 0x3400 || h[3] != 0x3c00) { printf("  [%s] attachment 2 (RGBA16Float): %04x %04x %04x %04x, expected 4000 bc00 3400 3c00\n", T, h[0], h[1], h[2], h[3]); ok = NO; } } else ok = NO;
    CHECK(ok); PASS("");
}
static void t_dual_source_blend(const char *T) {
    id<MTLTexture> c = RT();
    id<MTLLibrary> l = LIB(@"struct O { float4 a [[color(0), index(0)]]; float4 b [[color(0), index(1)]]; };\n"
                            "fragment O fd(V i [[stage_in]]) { O o; o.a = float4(0.2, 0.0, 0.0, 1.0); o.b = float4(0.5, 0.25, 0.0, 1.0); return o; }\n", T);
    id<MTLRenderPipelineState> p = RP(l, @"fsq", @"fd", MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) {
        MTLRenderPipelineColorAttachmentDescriptor *a = d.colorAttachments[0]; a.blendingEnabled = YES;
        a.sourceRGBBlendFactor = a.sourceAlphaBlendFactor = MTLBlendFactorOne; a.destinationRGBBlendFactor = MTLBlendFactorSource1Color; a.destinationAlphaBlendFactor = MTLBlendFactorZero; }, T);
    NEED(p, "no pipeline");
    CHECK(DRAW(PASSD(c, 1, 1, 1, 1), ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:p]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }, T));
    CHECK(PX(READ(c, 0, 0, 4, T), W, 30, 30, 179, 64, 0, 255, 2, NO, T, "src0 + dst * src1"));
    PASS("");
}
static void t_msaa_resolve(const char *T) {
    MTLTextureDescriptor *md = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:H mipmapped:NO];
    md.textureType = MTLTextureType2DMultisample; md.sampleCount = 4; md.usage = MTLTextureUsageRenderTarget; md.storageMode = MTLStorageModePrivate;
    id<MTLTexture> ms = TEXD(md), c = RT(); NEED(ms, "no 4x MSAA texture");
    id<MTLLibrary> l = LIB(@"struct O { float4 c [[color(0)]]; uint m [[sample_mask]]; };\n"
                            "fragment O fmask(V i [[stage_in]]) { O o; o.c = float4(1.0); o.m = i.uv.x < 0.5 ? 0x3u : 0xfu; return o; }\n", T);
    id<MTLRenderPipelineState> p = RP(l, @"fsq", @"fmask", MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.rasterSampleCount = 4; }, T); NEED(p, "no pipeline");
    MTLRenderPassDescriptor *pd = PASSD(ms, 0, 0, 0, 1); pd.colorAttachments[0].resolveTexture = c; pd.colorAttachments[0].storeAction = MTLStoreActionMultisampleResolve;
    CHECK(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:p]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }, T));
    NSData *d = READ(c, 0, 0, 4, T);
    CHECK(PX(d, W, 10, 30, 128, 128, 128, 255, 3, NO, T, "2 of 4 samples (sample mask) resolved") & PX(d, W, 50, 30, 255, 255, 255, 255, 1, NO, T, "4 of 4 samples resolved"));
    PASS("");
}
// Metal 250: a NEW multisample render target whose first pass does not care (or loads) reads as zeros, as on the macOS drivers, also when
// its memory was used before. Each round: a new 4x target, a pass with no draws that does not care, resolve, read (must be zeros); then
// the same target is cleared to opaque white and released, so that the next rounds get used memory.
static void t_msaa_fresh(const char *T) {
    id<MTLTexture> c = RT();
    int stale = 0, first = -1; uint8_t seen[4] = { 0, 0, 0, 0 };
    for (int k = 0; k < 24; k++) @autoreleasepool {
        MTLTextureDescriptor *md = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:H mipmapped:NO];
        md.textureType = MTLTextureType2DMultisample; md.sampleCount = 4; md.usage = MTLTextureUsageRenderTarget; md.storageMode = MTLStorageModePrivate;
        id<MTLTexture> ms = TEXD(md); NEED(ms, "no 4x MSAA texture");
        MTLRenderPassDescriptor *pd = PASSD(ms, 0, 0, 0, 0); pd.colorAttachments[0].loadAction = (k & 1) ? MTLLoadActionLoad : MTLLoadActionDontCare;
        pd.colorAttachments[0].resolveTexture = c; pd.colorAttachments[0].storeAction = MTLStoreActionStoreAndMultisampleResolve;
        CHECK(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) { (void)e; }, T));
        NSData *d = READ(c, 0, 0, 4, T); NEED(d, "no read-back");
        const uint8_t *b = d.bytes;
        for (int i = 0; i < W * H * 4; i++) if (b[i]) { if (!stale) { first = k; memcpy(seen, b + (i & ~3), 4); } stale++; break; }
        MTLRenderPassDescriptor *wd = PASSD(ms, 1, 1, 1, 1); wd.colorAttachments[0].storeAction = MTLStoreActionStore;
        CHECK(DRAW(wd, ^(id<MTLRenderCommandEncoder> e) { (void)e; }, T));
        usleep(20000);
    }
    if (stale) FAIL("%d of 24 new multisample targets did not start from zeros (first in round %d: %u %u %u %u)", stale, first, seen[0], seen[1], seen[2], seen[3]);
    PASS(" (24 new targets, all zeros)");
}
static void t_alpha_to_coverage(const char *T) {
    MTLTextureDescriptor *md = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:H mipmapped:NO];
    md.textureType = MTLTextureType2DMultisample; md.sampleCount = 4; md.usage = MTLTextureUsageRenderTarget; md.storageMode = MTLStorageModePrivate;
    id<MTLTexture> ms = TEXD(md), c = RT(); NEED(ms, "no 4x MSAA texture");
    id<MTLRenderPipelineState> p = SOLIDP(MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.rasterSampleCount = 4; d.alphaToCoverageEnabled = YES; }, T); NEED(p, "no pipeline");
    MTLRenderPassDescriptor *pd = PASSD(ms, 0, 0, 0, 0); pd.colorAttachments[0].resolveTexture = c; pd.colorAttachments[0].storeAction = MTLStoreActionMultisampleResolve;
    CHECK(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:p]; SOLID(e, 0, 1, 1, 1, 0.5); }, T));
    NSData *d = READ(c, 0, 0, 4, T); NEED(d, "no read-back");
    int r = ((const uint8_t *)d.bytes)[(30 * W + 30) * 4];
    if (r < 40 || r > 215) FAIL("alpha 0.5 with alpha-to-coverage resolved to %d (expected partial coverage, about 128)", r);
    PASS(" (resolved %d)", r);
}
static void t_instancing(const char *T) {
    id<MTLTexture> c = RT();
    id<MTLLibrary> l = LIB(@"struct I { float2 off; float4 col; };\n struct VO { float4 p [[position]]; float4 c; };\n"
        "vertex VO vi(uint vid [[vertex_id]], uint iid [[instance_id]], const device I *inst [[buffer(1)]]) { float2 q = float2(vid & 1, vid >> 1); VO o; o.p = float4(q * 0.5 + inst[iid].off, 0, 1); o.c = inst[iid].col; return o; }\n"
        "fragment float4 fi(VO i [[stage_in]]) { return i.c; }\n", T);
    id<MTLRenderPipelineState> p = RP(l, @"vi", @"fi", MTLPixelFormatRGBA8Unorm, nil, T); NEED(p, "no pipeline");
    struct { float off[2], pad[2]; float col[4]; } inst[5] = { { { 9, 9 }, { 0, 0 }, { 1, 1, 1, 1 } },   // instance 0 is skipped by baseInstance
        { { -0.75f, 0.25f }, { 0, 0 }, { 1, 0, 0, 1 } }, { { 0.25f, 0.25f }, { 0, 0 }, { 0, 1, 0, 1 } }, { { -0.75f, -0.75f }, { 0, 0 }, { 0, 0, 1, 1 } }, { { 0.25f, -0.75f }, { 0, 0 }, { 1, 1, 0, 1 } } };
    id<MTLBuffer> ib = [D newBufferWithBytes:inst length:sizeof inst options:MTLResourceStorageModeShared];
    CHECK(DRAW(PASSD(c, 0, 0, 0, 1), ^(id<MTLRenderCommandEncoder> e) {
        [e setRenderPipelineState:p]; [e setVertexBuffer:ib offset:0 atIndex:1];
        [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:4 baseInstance:1]; }, T));
    NSData *d = READ(c, 0, 0, 4, T);   // NDC y up: off.y = 0.25 is the upper half of the picture
    CHECK(PX(d, W, 16, 16, 255, 0, 0, 255, 1, NO, T, "instance 1") & PX(d, W, 48, 16, 0, 255, 0, 255, 1, NO, T, "instance 2") & PX(d, W, 16, 48, 0, 0, 255, 255, 1, NO, T, "instance 3") & PX(d, W, 48, 48, 255, 255, 0, 255, 1, NO, T, "instance 4") & PX(d, W, 32, 32, 0, 0, 0, 255, 1, NO, T, "gap"));
    PASS("");
}
// a vertex buffer through a vertex descriptor (float2 position, normalised uchar4 colour), 16- and 32-bit indices, base vertex, indirect draws
static void t_indexed_and_indirect(const char *T) {
    id<MTLTexture> c = RT();
    id<MTLLibrary> l = LIB(@"struct VI { float2 p [[attribute(0)]]; float4 c [[attribute(1)]]; };\n struct VO { float4 p [[position]]; float4 c; };\n"
        "vertex VO vv(VI i [[stage_in]]) { VO o; o.p = float4(i.p, 0, 1); o.c = i.c; return o; }\n fragment float4 fv(VO i [[stage_in]]) { return i.c; }\n", T);
    MTLVertexDescriptor *vd = [MTLVertexDescriptor vertexDescriptor];
    vd.attributes[0].format = MTLVertexFormatFloat2; vd.attributes[0].offset = 0; vd.attributes[0].bufferIndex = 3;
    vd.attributes[1].format = MTLVertexFormatUChar4Normalized; vd.attributes[1].offset = 8; vd.attributes[1].bufferIndex = 3;
    vd.layouts[3].stride = 12; vd.layouts[3].stepFunction = MTLVertexStepFunctionPerVertex;
    id<MTLRenderPipelineState> p = RP(l, @"vv", @"fv", MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.vertexDescriptor = vd; }, T); NEED(p, "no pipeline");
    #pragma pack(push, 1)
    struct Vx { float x, y; uint8_t c[4]; };
    #pragma pack(pop)
    #define QUAD(x0, y0, r, g, b) { x0, y0, { r, g, b, 255 } }, { x0 + 1.0f, y0, { r, g, b, 255 } }, { x0, y0 + 1.0f, { r, g, b, 255 } }, { x0 + 1.0f, y0 + 1.0f, { r, g, b, 255 } }
    struct Vx v[16] = { QUAD(-1, 0, 255, 0, 0), QUAD(0, 0, 0, 255, 0), QUAD(-1, -1, 0, 0, 255), QUAD(0, -1, 255, 0, 255) };   // upper-left red, upper-right green, lower-left blue, lower-right magenta
    const uint16_t i16[6] = { 0, 1, 2, 2, 1, 3 }; const uint32_t i32[6] = { 0, 1, 2, 2, 1, 3 };
    id<MTLBuffer> vb = [D newBufferWithBytes:v length:sizeof v options:MTLResourceStorageModeShared], b16 = [D newBufferWithBytes:i16 length:sizeof i16 options:MTLResourceStorageModeShared], b32 = [D newBufferWithBytes:i32 length:sizeof i32 options:MTLResourceStorageModeShared];
    MTLDrawIndexedPrimitivesIndirectArguments ia = { 6, 1, 0, 8, 0 }; MTLDrawPrimitivesIndirectArguments da = { 4, 1, 12, 0 };
    id<MTLBuffer> bi = [D newBufferWithLength:64 options:MTLResourceStorageModeShared]; memcpy(bi.contents, &ia, sizeof ia); memcpy((char *)bi.contents + 32, &da, sizeof da);
    CHECK(DRAW(PASSD(c, 0, 0, 0, 1), ^(id<MTLRenderCommandEncoder> e) {
        [e setRenderPipelineState:p]; [e setVertexBuffer:vb offset:0 atIndex:3];
        [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:6 indexType:MTLIndexTypeUInt16 indexBuffer:b16 indexBufferOffset:0];                                       // quad 0
        [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:6 indexType:MTLIndexTypeUInt32 indexBuffer:b32 indexBufferOffset:0 instanceCount:1 baseVertex:4 baseInstance:0];   // quad 1
        [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexType:MTLIndexTypeUInt16 indexBuffer:b16 indexBufferOffset:0 indirectBuffer:bi indirectBufferOffset:0];               // quad 2
        [e drawPrimitives:MTLPrimitiveTypeTriangleStrip indirectBuffer:bi indirectBufferOffset:32]; }, T));                                                                           // quad 3
    NSData *d = READ(c, 0, 0, 4, T);
    CHECK(PX(d, W, 16, 16, 255, 0, 0, 255, 1, NO, T, "16-bit indices") & PX(d, W, 48, 16, 0, 255, 0, 255, 1, NO, T, "32-bit indices + base vertex") & PX(d, W, 16, 48, 0, 0, 255, 255, 1, NO, T, "indexed indirect") & PX(d, W, 48, 48, 255, 0, 255, 255, 1, NO, T, "indirect"));
    PASS("");
}
static void t_points_lines_restart(const char *T) {
    id<MTLTexture> c = RT();
    id<MTLLibrary> l = LIB(@"struct VO { float4 p [[position]]; float s [[point_size]]; };\n"
        "vertex VO vp(uint vid [[vertex_id]], const device float2 *pos [[buffer(0)]]) { VO o; o.p = float4(pos[vid], 0, 1); o.s = 8.0; return o; }\n fragment float4 fw(VO i [[stage_in]]) { return float4(1.0); }\n"
        "struct VL { float4 p [[position]]; };\n vertex VL vl(uint vid [[vertex_id]], const device float2 *pos [[buffer(0)]]) { VL o; o.p = float4(pos[vid], 0, 1); return o; }\n fragment float4 fl(VL i [[stage_in]]) { return float4(0.0, 1.0, 0.0, 1.0); }\n", T);
    id<MTLRenderPipelineState> pp = RP(l, @"vp", @"fw", MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.inputPrimitiveTopology = MTLPrimitiveTopologyClassPoint; }, T);
    id<MTLRenderPipelineState> pl = RP(l, @"vl", @"fl", MTLPixelFormatRGBA8Unorm, nil, T); NEED(pp && pl, "no pipeline");
    // pixel centres: x = -0.484375 is pixel 16.5, y = 0.5 is row 16 (boundary 16.0)
    const float pos[] = { -0.5f, 0.5f,                               // one point at pixel (16, 16)
                          0.0f, -0.484375f, 0.9f, -0.484375f,        // a horizontal line on row 47
                          -0.9f, -0.9f, -0.6f, -0.9f, -0.9f, -0.6f, -0.6f, -0.6f,   -0.3f, -0.9f, 0.0f, -0.9f, -0.3f, -0.6f, 0.0f, -0.6f };   // two quads for the restart strip
    const uint16_t idx[] = { 3, 4, 5, 6, 0xffff, 7, 8, 9, 10 };
    id<MTLBuffer> vb = [D newBufferWithBytes:pos length:sizeof pos options:MTLResourceStorageModeShared], ib = [D newBufferWithBytes:idx length:sizeof idx options:MTLResourceStorageModeShared];
    CHECK(DRAW(PASSD(c, 0, 0, 0, 1), ^(id<MTLRenderCommandEncoder> e) {
        [e setVertexBuffer:vb offset:0 atIndex:0];
        [e setRenderPipelineState:pp]; [e drawPrimitives:MTLPrimitiveTypePoint vertexStart:0 vertexCount:1];
        [e setRenderPipelineState:pl]; [e drawPrimitives:MTLPrimitiveTypeLine vertexStart:1 vertexCount:2];
        [e drawIndexedPrimitives:MTLPrimitiveTypeTriangleStrip indexCount:9 indexType:MTLIndexTypeUInt16 indexBuffer:ib indexBufferOffset:0]; }, T));
    NSData *d = READ(c, 0, 0, 4, T);
    BOOL ok = PX(d, W, 16, 16, 255, 255, 255, 255, 1, NO, T, "point centre") & PX(d, W, 19, 14, 255, 255, 255, 255, 1, NO, T, "point size 8 (3 px from the centre)") & PX(d, W, 23, 16, 0, 0, 0, 255, 1, NO, T, "outside the point")
            & PX(d, W, 45, 47, 0, 255, 0, 255, 1, NO, T, "line") & PX(d, W, 45, 44, 0, 0, 0, 255, 1, NO, T, "beside the line")
            & PX(d, W, 8, 56, 0, 255, 0, 255, 1, NO, T, "strip, first quad") & PX(d, W, 27, 56, 0, 255, 0, 255, 1, NO, T, "strip, second quad") & PX(d, W, 17, 56, 0, 0, 0, 255, 1, NO, T, "primitive restart gap");
    CHECK(ok); PASS("");
}
static void t_cull_winding_fill(const char *T) {
    id<MTLTexture> c = RT(); id<MTLRenderPipelineState> p = SOLIDP(MTLPixelFormatRGBA8Unorm, nil, T); NEED(p, "no pipeline");
    // the full-screen triangle is counter-clockwise on screen: back-facing under Metal's default (clockwise = front)
    CHECK(DRAW(PASSD(c, 0, 0, 0, 1), ^(id<MTLRenderCommandEncoder> e) {
        [e setRenderPipelineState:p];
        [e setScissorRect:(MTLScissorRect){ 0, 0, 16, 64 }]; [e setCullMode:MTLCullModeBack]; SOLID(e, 0, 1, 0, 0, 1);                                                     // culled
        [e setScissorRect:(MTLScissorRect){ 16, 0, 16, 64 }]; [e setFrontFacingWinding:MTLWindingCounterClockwise]; SOLID(e, 0, 0, 1, 0, 1);                               // now front: drawn
        [e setScissorRect:(MTLScissorRect){ 32, 0, 16, 64 }]; [e setCullMode:MTLCullModeFront]; SOLID(e, 0, 0, 0, 1, 1);                                                    // front culled
        [e setScissorRect:(MTLScissorRect){ 48, 0, 16, 64 }]; [e setCullMode:MTLCullModeNone]; [e setTriangleFillMode:MTLTriangleFillModeLines]; SOLID(e, 0, 1, 1, 1, 1); }, T));   // outline only
    NSData *d = READ(c, 0, 0, 4, T);
    CHECK(PX(d, W, 8, 30, 0, 0, 0, 255, 1, NO, T, "cull back, default winding") & PX(d, W, 24, 30, 0, 255, 0, 255, 1, NO, T, "cull back, CCW front") & PX(d, W, 40, 30, 0, 0, 0, 255, 1, NO, T, "cull front, CCW front") & PX(d, W, 56, 40, 0, 0, 0, 255, 1, NO, T, "fill mode Lines leaves the interior"));
    PASS("");
}
static void t_fragment_features(const char *T) {
    id<MTLTexture> c = RT(), z = TEX(MTLPixelFormatDepth32Float, W, H, MTLTextureUsageRenderTarget);
    id<MTLLibrary> l = LIB(@"fragment float4 fdis(V i [[stage_in]]) { if (i.uv.x < 0.25) discard_fragment(); return float4(1.0, 0.0, 0.0, 1.0); }\n"
        "struct OD { float4 c [[color(0)]]; float d [[depth(any)]]; };\n fragment OD fdep(V i [[stage_in]]) { OD o; o.c = float4(0.0, 0.0, 0.0, 1.0); o.d = i.uv.y < 0.5 ? 0.2 : 0.8; return o; }\n"
        "fragment float4 fder(V i [[stage_in]], bool ff [[front_facing]]) { float dx = dfdx(i.uv.x) * 64.0, dy = dfdy(i.uv.y) * 64.0; return float4(dx * 0.5, dy * 0.5, ff ? 1.0 : 0.0, 1.0); }\n"
        "fragment float4 fpos(V i [[stage_in]]) { return float4(i.p.x / 64.0, i.p.y / 64.0, i.p.z, 1.0); }\n", T);
    void (^zf)(MTLRenderPipelineDescriptor *) = ^(MTLRenderPipelineDescriptor *d) { d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float; };
    id<MTLRenderPipelineState> pdis = RP(l, @"fsq", @"fdis", MTLPixelFormatRGBA8Unorm, zf, T), pdep = RP(l, @"fsq", @"fdep", MTLPixelFormatRGBA8Unorm, zf, T), pder = RP(l, @"fsq", @"fder", MTLPixelFormatRGBA8Unorm, zf, T),
        ppos = RP(l, @"fsq", @"fpos", MTLPixelFormatRGBA8Unorm, zf, T), ps = SOLIDP(MTLPixelFormatRGBA8Unorm, zf, T);
    NEED(pdis && pdep && pder && ppos && ps && z, "no pipeline");
    MTLRenderPassDescriptor *pd = PASSD(c, 0, 0, 0, 1); pd.depthAttachment.texture = z; pd.depthAttachment.loadAction = MTLLoadActionClear; pd.depthAttachment.clearDepth = 1;
    id<MTLDepthStencilState> dsw = DS(MTLCompareFunctionAlways, YES), dsl = DS(MTLCompareFunctionLess, NO), dsn = DS(MTLCompareFunctionAlways, NO);
    CHECK(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) {
        [e setScissorRect:(MTLScissorRect){ 0, 0, 32, 32 }]; [e setDepthStencilState:dsn]; [e setRenderPipelineState:pdis]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [e setScissorRect:(MTLScissorRect){ 32, 0, 32, 64 }]; [e setDepthStencilState:dsw]; [e setRenderPipelineState:pdep]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [e setDepthStencilState:dsl]; [e setRenderPipelineState:ps]; SOLID(e, 0.5, 0, 1, 0, 1);      // green where the written depth is 0.8 (lower half)
        [e setScissorRect:(MTLScissorRect){ 0, 32, 16, 32 }]; [e setDepthStencilState:dsn]; [e setRenderPipelineState:pder]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [e setScissorRect:(MTLScissorRect){ 16, 32, 16, 32 }]; [e setRenderPipelineState:ppos]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }, T));
    NSData *d = READ(c, 0, 0, 4, T);
    BOOL ok = PX(d, W, 8, 10, 0, 0, 0, 255, 1, NO, T, "discard_fragment") & PX(d, W, 24, 10, 255, 0, 0, 255, 1, NO, T, "not discarded")
            & PX(d, W, 48, 10, 0, 0, 0, 255, 1, NO, T, "fragment depth 0.2 hides z 0.5") & PX(d, W, 48, 50, 0, 255, 0, 255, 1, NO, T, "fragment depth 0.8 shows z 0.5")
            & PX(d, W, 8, 48, 128, 128, 0, 255, 3, NO, T, "dfdx / dfdy / front_facing (false for this triangle)") & PX(d, W, 24, 48, 98, 193, 0, 255, 2, NO, T, "fragment [[position]] (pixel centre)");
    CHECK(ok); PASS("");
}
static void t_clip_distance(const char *T) {
    id<MTLTexture> c = RT();
    id<MTLLibrary> l = LIB(@"struct VC { float4 p [[position]]; float cd [[clip_distance]] [1]; };\n"
        "vertex VC vc(uint vid [[vertex_id]]) { V v = mk(vid); VC o; o.p = v.p; o.cd[0] = v.p.x; return o; }\n fragment float4 fcd() { return float4(1.0); }\n", T);
    id<MTLRenderPipelineState> p = RP(l, @"vc", @"fcd", MTLPixelFormatRGBA8Unorm, nil, T); NEED(p, "no pipeline");
    CHECK(DRAW(PASSD(c, 0, 0, 0, 1), ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:p]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }, T));
    NSData *d = READ(c, 0, 0, 4, T);
    CHECK(PX(d, W, 10, 30, 0, 0, 0, 255, 1, NO, T, "clip distance < 0 clipped") & PX(d, W, 50, 30, 255, 255, 255, 255, 1, NO, T, "clip distance > 0 kept"));
    PASS("");
}
static void t_layered_rendering(const char *T) {
    MTLTextureDescriptor *ad = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:H mipmapped:NO];
    ad.textureType = MTLTextureType2DArray; ad.arrayLength = 3; ad.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead; ad.storageMode = MTLStorageModePrivate;
    id<MTLTexture> a = TEXD(ad); NEED(a, "no 2D array render target");
    id<MTLLibrary> l = LIB(@"struct VL { float4 p [[position]]; uint layer [[render_target_array_index]]; float4 c; };\n"
        "vertex VL vlay(uint vid [[vertex_id]], uint iid [[instance_id]]) { V v = mk(vid); VL o; o.p = v.p; o.layer = iid; o.c = float4(float(iid == 0), float(iid == 1), float(iid == 2), 1.0); return o; }\n fragment float4 flay(VL i [[stage_in]]) { return i.c; }\n", T);
    id<MTLRenderPipelineState> p = RP(l, @"vlay", @"flay", MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.inputPrimitiveTopology = MTLPrimitiveTopologyClassTriangle; }, T); NEED(p, "no pipeline");
    MTLRenderPassDescriptor *pd = PASSD(a, 0, 0, 0, 1); pd.renderTargetArrayLength = 3;
    CHECK(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:p]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3 instanceCount:3]; }, T));
    CHECK(PX(READ(a, 0, 0, 4, T), W, 30, 30, 255, 0, 0, 255, 1, NO, T, "layer 0") & PX(READ(a, 0, 1, 4, T), W, 30, 30, 0, 255, 0, 255, 1, NO, T, "layer 1") & PX(READ(a, 0, 2, 4, T), W, 30, 30, 0, 0, 255, 255, 1, NO, T, "layer 2"));
    PASS("");
}
// Metal 202: the things formats_create only creates, used for real. One depth plane of a 3D texture (z of a copy) as bytes.
static NSData *READZ(id<MTLTexture> t, NSUInteger z, NSUInteger bpp, const char *T) {
    id<MTLBuffer> b = [D newBufferWithLength:t.width * t.height * bpp options:MTLResourceStorageModeShared];
    id<MTLCommandBuffer> cb = [Q commandBuffer]; id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
    [bl copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, z) sourceSize:MTLSizeMake(t.width, t.height, 1) toBuffer:b destinationOffset:0 destinationBytesPerRow:t.width * bpp destinationBytesPerImage:t.width * t.height * bpp];
    [bl endEncoding];
    if (!COMMIT(cb, T)) return nil;
    return [NSData dataWithBytes:b.contents length:b.length];
}
// An A8Unorm render target takes the fragment's ALPHA (blended too), and sampling it gives (0, 0, 0, a).
static void t_a8_target(const char *T) {
    id<MTLTexture> a = TEX(MTLPixelFormatA8Unorm, W, H, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead); NEED(a, "no A8Unorm render target");
    id<MTLRenderPipelineState> p = SOLIDP(MTLPixelFormatA8Unorm, nil, T), pb = SOLIDP(MTLPixelFormatA8Unorm, ^(MTLRenderPipelineDescriptor *d) {
        d.colorAttachments[0].blendingEnabled = YES; d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorOne; d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne; }, T);
    NEED(p && pb, "no A8Unorm pipeline");
    MTLRenderPassDescriptor *pd = PASSD(a, 0, 0, 0, 0.25);
    CHECK(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:p]; [e setScissorRect:(MTLScissorRect){ 0, 0, 32, 64 }]; SOLID(e, 0.5, 0.9, 0.8, 0.7, 0.5);
        [e setRenderPipelineState:pb]; [e setScissorRect:(MTLScissorRect){ 32, 0, 16, 64 }]; SOLID(e, 0.5, 1, 1, 1, 0.25); }, T));
    NSData *d = READ(a, 0, 0, 1, T); NEED(d, "no read-back");
    const uint8_t *px = d.bytes; const int left = px[30 * W + 10], mid = px[30 * W + 40], right = px[30 * W + 60];
    if (abs(left - 128) > 1 || abs(mid - 128) > 1 || abs(right - 64) > 1) FAIL("A8 bytes: drawn %d (expected 128), blended 64 + 64 = %d (expected 128), cleared %d (expected 64)", left, mid, right);
    id<MTLTexture> c = RT();
    id<MTLLibrary> l = LIB(@"fragment float4 fa8(V i [[stage_in]], texture2d<float> t [[texture(0)]]) { return t.read(uint2(i.p.xy)); }\n", T);
    id<MTLRenderPipelineState> ps = RP(l, @"fsq", @"fa8", MTLPixelFormatRGBA8Unorm, nil, T); NEED(ps, "no sampling pipeline");
    CHECK(DRAW(PASSD(c, 1, 1, 1, 1), ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:ps]; [e setFragmentTexture:a atIndex:0]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }, T));
    CHECK(PX(READ(c, 0, 0, 4, T), W, 10, 30, 0, 0, 0, 128, 1, NO, T, "A8 render target read in a shader"));
    PASS("");
}
// A 3D texture as a render target: every depth plane is its own attachment (a pass clears and draws only its plane).
static void t_rt3d_plane(const char *T) {
    MTLTextureDescriptor *td = [MTLTextureDescriptor new]; td.textureType = MTLTextureType3D; td.pixelFormat = MTLPixelFormatRGBA8Unorm; td.width = W; td.height = H; td.depth = 4;
    td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead; td.storageMode = MTLStorageModePrivate;
    id<MTLTexture> t = TEXD(td); NEED(t, "no 3D render target");
    id<MTLRenderPipelineState> p = SOLIDP(MTLPixelFormatRGBA8Unorm, nil, T); NEED(p, "no pipeline");
    for (NSUInteger z = 0; z < 4; z++) { MTLRenderPassDescriptor *pd = PASSD(t, z * 60 / 255.0, 0, 0, 1); pd.colorAttachments[0].depthPlane = z; CHECK(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) { (void)e; }, T)); }
    MTLRenderPassDescriptor *pd = PASSD(t, 0, 0, 0, 1); pd.colorAttachments[0].depthPlane = 2; pd.colorAttachments[0].loadAction = MTLLoadActionLoad;
    CHECK(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:p]; [e setScissorRect:(MTLScissorRect){ 0, 0, 32, 64 }]; SOLID(e, 0.5, 0, 0, 1, 1); }, T));
    CHECK(PX(READZ(t, 0, 4, T), W, 10, 30, 0, 0, 0, 255, 1, NO, T, "plane 0 (cleared)") & PX(READZ(t, 1, 4, T), W, 10, 30, 60, 0, 0, 255, 1, NO, T, "plane 1 (cleared)") &
          PX(READZ(t, 2, 4, T), W, 10, 30, 0, 0, 255, 255, 1, NO, T, "plane 2 (drawn)") & PX(READZ(t, 2, 4, T), W, 50, 30, 120, 0, 0, 255, 1, NO, T, "plane 2 (cleared, kept by the load)") &
          PX(READZ(t, 3, 4, T), W, 10, 30, 180, 0, 0, 255, 1, NO, T, "plane 3 (cleared)"));
    PASS("");
}
// Layered rendering into the depth planes of a 3D texture ([[render_target_array_index]] = plane).
static void t_layered_3d(const char *T) {
    MTLTextureDescriptor *td = [MTLTextureDescriptor new]; td.textureType = MTLTextureType3D; td.pixelFormat = MTLPixelFormatRGBA8Unorm; td.width = W; td.height = H; td.depth = 3;
    td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead; td.storageMode = MTLStorageModePrivate;
    id<MTLTexture> t = TEXD(td); NEED(t, "no 3D render target");
    id<MTLLibrary> l = LIB(@"struct VL { float4 p [[position]]; uint layer [[render_target_array_index]]; float4 c; };\n"
        "vertex VL vlay(uint vid [[vertex_id]], uint iid [[instance_id]]) { V v = mk(vid); VL o; o.p = v.p; o.layer = iid; o.c = float4(float(iid == 0), float(iid == 1), float(iid == 2), 1.0); return o; }\n fragment float4 flay(VL i [[stage_in]]) { return i.c; }\n", T);
    id<MTLRenderPipelineState> p = RP(l, @"vlay", @"flay", MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.inputPrimitiveTopology = MTLPrimitiveTopologyClassTriangle; }, T); NEED(p, "no pipeline");
    MTLRenderPassDescriptor *pd = PASSD(t, 0, 0, 0, 1); pd.renderTargetArrayLength = 3;
    CHECK(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:p]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3 instanceCount:3]; }, T));
    CHECK(PX(READZ(t, 0, 4, T), W, 30, 30, 255, 0, 0, 255, 1, NO, T, "plane 0") & PX(READZ(t, 1, 4, T), W, 30, 30, 0, 255, 0, 255, 1, NO, T, "plane 1") & PX(READZ(t, 2, 4, T), W, 30, 30, 0, 0, 255, 255, 1, NO, T, "plane 2"));
    PASS("");
}
static void t_occlusion_query(const char *T) {
    id<MTLTexture> c = RT(), z = TEX(MTLPixelFormatDepth32Float, W, H, MTLTextureUsageRenderTarget);
    id<MTLRenderPipelineState> p = SOLIDP(MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float; }, T); NEED(p && z, "no pipeline");
    id<MTLBuffer> vis = [D newBufferWithLength:32 options:MTLResourceStorageModeShared]; memset(vis.contents, 0xee, 32);
    MTLRenderPassDescriptor *pd = PASSD(c, 0, 0, 0, 1); pd.depthAttachment.texture = z; pd.depthAttachment.loadAction = MTLLoadActionClear; pd.depthAttachment.clearDepth = 1; pd.visibilityResultBuffer = vis;
    id<MTLDepthStencilState> ds = DS(MTLCompareFunctionLess, YES);
    CHECK(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) {
        [e setRenderPipelineState:p]; [e setDepthStencilState:ds];
        [e setVisibilityResultMode:MTLVisibilityResultModeCounting offset:0]; SOLID(e, 0.5, 1, 0, 0, 1);    // 64 x 64 samples pass
        [e setVisibilityResultMode:MTLVisibilityResultModeBoolean offset:8]; SOLID(e, 0.9, 0, 1, 0, 1);     // all behind: nothing passes
        [e setVisibilityResultMode:MTLVisibilityResultModeBoolean offset:16]; [e setScissorRect:(MTLScissorRect){ 0, 0, 8, 8 }]; SOLID(e, 0.1, 0, 0, 1, 1);   // some pass
        [e setVisibilityResultMode:MTLVisibilityResultModeDisabled offset:0]; }, T));
    const uint64_t *r = (const uint64_t *)vis.contents;
    if (r[0] != 4096 || r[1] != 0 || r[2] == 0) FAIL("visibility results: counting %llu (expected 4096), hidden %llu (expected 0), boolean %llu (expected non-zero)", r[0], r[1], r[2]);
    PASS("");
}
static void t_load_store_and_offsets(const char *T) {
    id<MTLTexture> c = RT(); id<MTLRenderPipelineState> p = SOLIDP(MTLPixelFormatRGBA8Unorm, nil, T); NEED(p, "no pipeline");
    CHECK(DRAW(PASSD(c, 1, 0, 0, 1), ^(id<MTLRenderCommandEncoder> e) {}, T));
    MTLRenderPassDescriptor *pd = PASSD(c, 0, 0, 1, 1); pd.colorAttachments[0].loadAction = MTLLoadActionLoad;
    U u[3] = { { 0, {0}, { 0, 0, 0, 1 } }, { 0, {0}, { 0, 1, 0, 1 } }, { 0, {0}, { 0, 0, 1, 1 } } };
    id<MTLBuffer> b = [D newBufferWithBytes:u length:sizeof u options:MTLResourceStorageModeShared];
    CHECK(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) {
        [e setRenderPipelineState:p]; [e setScissorRect:(MTLScissorRect){ 0, 0, 16, 64 }];
        [e setVertexBuffer:b offset:sizeof(U) atIndex:0]; [e setFragmentBuffer:b offset:sizeof(U) atIndex:0]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];   // green
        [e setScissorRect:(MTLScissorRect){ 16, 0, 16, 64 }]; [e setFragmentBufferOffset:2 * sizeof(U) atIndex:0]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }, T));   // blue
    NSData *d = READ(c, 0, 0, 4, T);
    CHECK(PX(d, W, 8, 30, 0, 255, 0, 255, 1, NO, T, "buffer bound at an offset") & PX(d, W, 24, 30, 0, 0, 255, 255, 1, NO, T, "setFragmentBufferOffset") & PX(d, W, 50, 30, 255, 0, 0, 255, 1, NO, T, "load action Load keeps the first pass"));
    PASS("");
}
// [[base_vertex]] / [[base_instance]]: a full-screen triangle from (vertex_id - base_vertex), the way Rise of the Tomb Raider's post-process
// passes build it; drawn with a non-zero vertexStart, with an indexed base vertex, and instanced with a base instance
static void t_base_vertex_instance(const char *T) {
    id<MTLTexture> c = RT();
    id<MTLLibrary> l = LIB(@"struct VB { float4 p [[position]]; float4 c; };\n"
        "vertex VB vbv(uint vid [[vertex_id]], uint base [[base_vertex]], uint iid [[instance_id]], uint bi [[base_instance]]) {\n"
        "    uint k = vid - base; float2 q = float2((k << 1) & 2, k & 2); VB o; o.p = float4(q * 2 - 1, 0, 1);\n"
        "    o.c = float4(float(base) / 255.0, float(iid - bi) / 255.0, float(bi) / 255.0, 1.0); return o; }\n"
        "fragment float4 fbv(VB i [[stage_in]]) { return i.c; }\n", T);
    id<MTLRenderPipelineState> p = RP(l, @"vbv", @"fbv", MTLPixelFormatRGBA8Unorm, nil, T); NEED(p, "no pipeline");
    const uint16_t idx[3] = { 0, 1, 2 }; id<MTLBuffer> ib = [D newBufferWithBytes:idx length:sizeof idx options:MTLResourceStorageModeShared];
    CHECK(DRAW(PASSD(c, 0, 0, 0, 1), ^(id<MTLRenderCommandEncoder> e) {
        [e setRenderPipelineState:p];
        [e setScissorRect:(MTLScissorRect){ 0, 0, 16, 64 }]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];                                                   // base 0
        [e setScissorRect:(MTLScissorRect){ 16, 0, 16, 64 }]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:7 vertexCount:3];                                                  // base 7
        [e setScissorRect:(MTLScissorRect){ 32, 0, 16, 64 }]; [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:3 indexType:MTLIndexTypeUInt16 indexBuffer:ib indexBufferOffset:0 instanceCount:1 baseVertex:5 baseInstance:0];   // base 5
        [e setScissorRect:(MTLScissorRect){ 48, 0, 16, 64 }]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:9 vertexCount:3 instanceCount:1 baseInstance:4]; }, T));          // base 9, base instance 4
    NSData *d = READ(c, 0, 0, 4, T);
    CHECK(PX(d, W, 8, 30, 0, 0, 0, 255, 0, NO, T, "vertexStart 0") & PX(d, W, 24, 30, 7, 0, 0, 255, 0, NO, T, "vertexStart 7: base_vertex must be 7 and the triangle must cover the target")
        & PX(d, W, 40, 30, 5, 0, 0, 255, 0, NO, T, "indexed, baseVertex 5") & PX(d, W, 56, 30, 9, 0, 4, 255, 0, NO, T, "vertexStart 9, baseInstance 4"));
    PASS("");
}
// Metal links a vertex output to a fragment input by its NAME ([[user(x)]]), not by its position in the struct: a fragment function may read
// a subset of the outputs, in any order (engines that convert HLSL do this all the time: every pixel shader lists only the TEXCOORDs it uses).
static void t_varying_by_name(const char *T) {
    id<MTLTexture> c = RT();
    id<MTLLibrary> l = LIB(@"struct VN { float4 p [[position]]; float4 a [[user(va)]]; float4 b [[user(vb)]]; float4 cc [[user(vc)]]; };\n"
        "vertex VN vvn(uint vid [[vertex_id]]) { float2 q = float2((vid << 1) & 2, vid & 2); VN o; o.p = float4(q * 2 - 1, 0, 1);\n"
        "    o.a = float4(1, 0, 0, 1); o.b = float4(0, 1, 0, 1); o.cc = float4(0, 0, 1, 1); return o; }\n"
        "struct F1 { float4 b [[user(vb)]]; };\n"
        "fragment float4 f_only_b(F1 i [[stage_in]]) { return i.b; }\n"
        "struct F2 { float4 cc [[user(vc)]]; float4 a [[user(va)]]; };\n"
        "fragment float4 f_c_then_a(F2 i [[stage_in]]) { return float4(i.a.r, 0, i.cc.b * 0.5, 1); }\n"
        "struct F3 { float4 p [[position]]; float4 cc [[user(vc)]]; };\n"
        "fragment float4 f_pos_c(F3 i [[stage_in]]) { return i.cc; }\n"
        "fragment float4 f_all(VN i [[stage_in]]) { return float4(i.a.r, i.b.g, i.cc.b, 1); }\n", T);
    id<MTLRenderPipelineState> p1 = RP(l, @"vvn", @"f_only_b", MTLPixelFormatRGBA8Unorm, nil, T), p2 = RP(l, @"vvn", @"f_c_then_a", MTLPixelFormatRGBA8Unorm, nil, T),
        p3 = RP(l, @"vvn", @"f_pos_c", MTLPixelFormatRGBA8Unorm, nil, T), p4 = RP(l, @"vvn", @"f_all", MTLPixelFormatRGBA8Unorm, nil, T);
    NEED(p1 && p2 && p3 && p4, "no pipeline");
    CHECK(DRAW(PASSD(c, 0, 0, 0, 0), ^(id<MTLRenderCommandEncoder> e) {
        [e setRenderPipelineState:p1]; [e setScissorRect:(MTLScissorRect){ 0, 0, 16, 64 }]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [e setRenderPipelineState:p2]; [e setScissorRect:(MTLScissorRect){ 16, 0, 16, 64 }]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [e setRenderPipelineState:p3]; [e setScissorRect:(MTLScissorRect){ 32, 0, 16, 64 }]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [e setRenderPipelineState:p4]; [e setScissorRect:(MTLScissorRect){ 48, 0, 16, 64 }]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }, T));
    NSData *d = READ(c, 0, 0, 4, T);
    CHECK(PX(d, W, 8, 30, 0, 255, 0, 255, 1, NO, T, "the fragment reads only the SECOND output (vb, green)") & PX(d, W, 24, 30, 255, 0, 128, 255, 1, NO, T, "the fragment reads the third then the first output")
        & PX(d, W, 40, 30, 0, 0, 255, 255, 1, NO, T, "the fragment reads the position and the third output") & PX(d, W, 56, 30, 255, 255, 255, 255, 1, NO, T, "the fragment reads all three"));
    PASS("");
}


// Depth bias (-setDepthBias:slopeScale:clamp:), the thing that keeps a shadow map from shadowing its own surface: constant units and slope
// scale, on Depth32Float and Depth16Unorm, and a change of the bias between two draws of one pipeline. The depth that was written is read
// back through a fragment shader. Units: Depth16Unorm 1 / 65536 per unit; Depth32Float 2^(exponent of z - 23) per unit (2^-24 at z = 0.5).
static void t_depth_bias(const char *T) {
    id<MTLLibrary> l = LIB(@"struct UB { float z; float k; };\n"
        "vertex V vzk(uint vid [[vertex_id]], constant UB &u [[buffer(0)]]) { V o = mk(vid); o.p.z = u.z + u.k * float((vid << 1) & 2); return o; }\n"
        "fragment float4 fnone(V i [[stage_in]]) { return float4(1.0); }\n"
        "fragment float4 fdepth(V i [[stage_in]], depth2d<float> d [[texture(0)]]) { return float4(d.read(uint2(i.p.xy)), 0.0, 0.0, 1.0); }\n", T);
    NEED(l, "no library");
    static const struct { MTLPixelFormat f; const char *n; double unit; } F[] = { { MTLPixelFormatDepth32Float, "Depth32Float", 1.0 / 16777216.0 }, { MTLPixelFormatDepth16Unorm, "Depth16Unorm", 1.0 / 65536.0 },
        { MTLPixelFormatDepth32Float_Stencil8, "Depth32Float_Stencil8", 1.0 / 16777216.0 } };   // the format games use for the scene depth
    BOOL ok = YES;
    for (int fi = 0; fi < 3; fi++) {
        const MTLPixelFormat df = F[fi].f;
        id<MTLRenderPipelineState> p = RP(l, @"vzk", @"fnone", MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.depthAttachmentPixelFormat = df; if (df == MTLPixelFormatDepth32Float_Stencil8) d.stencilAttachmentPixelFormat = df; }, T);
        id<MTLRenderPipelineState> pr = RP(l, @"fsq", @"fdepth", MTLPixelFormatR32Float, nil, T);
        id<MTLDepthStencilState> ds = DS(MTLCompareFunctionAlways, YES);
        NEED(p && pr && ds, "no pipeline");
        // each case: left half one bias, right half another, same pipeline; z = z0 + k * x / 64
        static const struct { float z0, k, biasL, slopeL, biasR, slopeR; const char *what; } C[] = {
            { 0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, "no bias" },
            { 0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, "constant bias, right half only" },      // biasR is scaled per format below
            { 0.5f, 0.0f, 1.0f, 0.0f, -1.0f, 0.0f, "constant bias, positive left and negative right" },
            { 0.25f, 0.25f, 0.0f, 0.0f, 0.0f, 2.0f, "slope scale 2, right half only" },
            { 0.25f, 0.25f, 0.0f, 3.0f, 1.0f, 1.0f, "slope 3 left, constant + slope 1 right" } };
        const float units = fi != 1 ? 10000.0f : 100.0f;   // a constant bias of about 6e-4 (float) / 1.5e-3 (16 bit)
        for (unsigned ci = 0; ci < sizeof C / sizeof C[0]; ci++) {
            id<MTLTexture> c = RT(), z = TEX(df, W, H, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead), o = TEX(MTLPixelFormatR32Float, W, H, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead);
            NEED(c && z && o, "no textures");
            MTLRenderPassDescriptor *pd = PASSD(c, 0, 0, 0, 1); pd.depthAttachment.texture = z; pd.depthAttachment.loadAction = MTLLoadActionClear; pd.depthAttachment.clearDepth = 1; pd.depthAttachment.storeAction = MTLStoreActionStore;
            if (df == MTLPixelFormatDepth32Float_Stencil8) { pd.stencilAttachment.texture = z; pd.stencilAttachment.loadAction = MTLLoadActionClear; pd.stencilAttachment.storeAction = MTLStoreActionStore; }
            struct { float z, k; } ubs = { C[ci].z0, C[ci].k }; const void *ub = &ubs; const NSUInteger ubn = sizeof ubs;
            CHECK(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) {
                [e setRenderPipelineState:p]; [e setDepthStencilState:ds]; [e setViewport:(MTLViewport){ 0, 0, 64, 64, 0, 1 }]; [e setVertexBytes:ub length:ubn atIndex:0];
                [e setScissorRect:(MTLScissorRect){ 0, 0, 32, 64 }]; [e setDepthBias:C[ci].biasL * units slopeScale:C[ci].slopeL clamp:0]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                [e setScissorRect:(MTLScissorRect){ 32, 0, 32, 64 }]; [e setDepthBias:C[ci].biasR * units slopeScale:C[ci].slopeR clamp:0]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            }, T));
            CHECK(DRAW(PASSD(o, 0, 0, 0, 0), ^(id<MTLRenderCommandEncoder> e) { [e setRenderPipelineState:pr]; [e setFragmentTexture:z atIndex:0]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }, T));
            NSData *d = READ(o, 0, 0, 4, T); NEED(d, "no read-back");
            for (int side = 0; side < 2; side++) {
                const int x = side ? 48 : 16, y = 32; const float got = ((const float *)d.bytes)[y * W + x];
                const double zf = C[ci].z0 + C[ci].k * ((x + 0.5) / 64.0), slope = C[ci].k / 64.0;
                const double zmax = C[ci].z0 + 2.0 * C[ci].k;   // the triangle's largest depth (its far corner is off screen): float formats take the unit from it
                const double unit = fi != 1 ? ldexp(1.0, (int)floor(log2(zmax)) - 23) : F[fi].unit;
                const double want = zf + (side ? C[ci].biasR : C[ci].biasL) * units * unit + (side ? C[ci].slopeR : C[ci].slopeL) * slope;
                const double tol = fi != 1 ? 3e-5 : 6e-5;
                if (fabs(got - want) > tol) { printf("  [%s] %s, %s, %s half: depth %.6f, expected %.6f (unbiased %.6f)\n", T, F[fi].n, C[ci].what, side ? "right" : "left", got, want, zf); ok = NO; }
            }
        }
    }
    if (!ok) { printf("FAIL %s\n", T); gFails++; return; }
    PASS("");
}

// A depth pre-pass and a colour pass with depth compare Equal, drawn with two DIFFERENT vertex functions that compute the same position
// (the second one also computes varyings from the same intermediate values). Every pixel of the pre-pass must pass the Equal test: the
// positions must be bit-identical (Metal 172: positions are invariant; Rise of the Tomb Raider's trousers had blotches without it).
static void t_position_invariance(const char *T) {
    id<MTLLibrary> l = LIB(@"struct IU { float4x4 vp; float4 bones[12]; float4 w; };\n"
        "static float3 skin(float3 p, constant IU &u) {\n"
        "    float3 a = float3(dot(u.bones[0], float4(p, 1)), dot(u.bones[1], float4(p, 1)), dot(u.bones[2], float4(p, 1)));\n"
        "    float3 b = float3(dot(u.bones[3], float4(p, 1)), dot(u.bones[4], float4(p, 1)), dot(u.bones[5], float4(p, 1)));\n"
        "    float3 c = float3(dot(u.bones[6], float4(p, 1)), dot(u.bones[7], float4(p, 1)), dot(u.bones[8], float4(p, 1)));\n"
        "    float3 d = float3(dot(u.bones[9], float4(p, 1)), dot(u.bones[10], float4(p, 1)), dot(u.bones[11], float4(p, 1)));\n"
        "    return a * u.w.x + b * u.w.y + c * u.w.z + d * u.w.w; }\n"
        "static float3 grid(uint vid) { uint q = vid / 6u, k = vid % 6u; float2 c = float2(q % 24u, q / 24u); float2 o = float2((k == 1u || k == 4u || k == 5u) ? 1.0 : 0.0, (k == 2u || k == 3u || k == 5u) ? 1.0 : 0.0);\n"
        "    float2 g = (c + o) / 24.0; return float3(g * 2.0 - 1.0, 0.31 * sin(g.x * 9.1) * cos(g.y * 7.3) + 0.17 * g.x * g.y); }\n"
        "struct VA { float4 p [[position]]; };\n"
        "struct VB { float4 p [[position]]; float4 n; float4 t; float4 uv; };\n"
        "vertex VA va(uint vid [[vertex_id]], constant IU &u [[buffer(0)]]) { VA o; float3 w = skin(grid(vid), u); o.p = u.vp * float4(w, 1.0); return o; }\n"
        "vertex VB vb(uint vid [[vertex_id]], constant IU &u [[buffer(0)]]) { VB o; float3 g = grid(vid); float3 w = skin(g, u); o.p = u.vp * float4(w, 1.0);\n"
        "    o.n = float4(normalize(w * 1.7 + g.zxy * u.w.xyz), dot(w, u.bones[2].xyz)); o.t = u.vp * float4(w * 0.5 + g, 1.0) + o.p * 0.25; o.uv = float4(w.xy * u.w.zw + g.xy, o.p.z * o.p.w, fma(w.x, u.w.x, w.y)); return o; }\n"
        "fragment float4 fb(VB i [[stage_in]]) { return float4(1.0, 0.25 + 0.0 * (i.n.x + i.t.x + i.uv.x), 0.0, 1.0); }\n"
        "fragment float4 fa(VA i [[stage_in]]) { return float4(0.0, 0.0, 1.0, 1.0); }\n", T);
    NEED(l, "no library");
    id<MTLRenderPipelineState> pa = RP(l, @"va", @"fa", MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float; d.colorAttachments[0].writeMask = MTLColorWriteMaskNone; }, T);
    id<MTLRenderPipelineState> pb = RP(l, @"vb", @"fb", MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float; }, T);
    id<MTLDepthStencilState> dsw = DS(MTLCompareFunctionLess, YES), dse = DS(MTLCompareFunctionEqual, NO);
    NEED(pa && pb && dsw && dse, "no pipeline");
    unsigned long miss = 0, total = 0; char first[120] = "";
    for (int round = 0; round < 6; round++) {
        struct { float vp[16]; float bones[12][4]; float w[4]; } u; memset(&u, 0, sizeof u);
        const float a = 0.37f + 0.21f * round, ca = cosf(a), sa = sinf(a), f = 1.3f, zn = 0.1f, zf = 40.0f;
        // a perspective * rotation matrix (column major) and four "bones" that are slightly different affine transforms
        const float rot[16] = { ca, 0, -sa, 0,  0.13f * sa, 0.99f, 0.13f * ca, 0,  sa, 0, ca, 0,  0.02f, -0.03f, 3.1f + 0.4f * round, 1 };
        const float prj[16] = { f, 0, 0, 0,  0, f, 0, 0,  0, 0, zf / (zf - zn), 1,  0, 0, -zn * zf / (zf - zn), 0 };
        for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) { float s = 0; for (int k = 0; k < 4; k++) s += prj[k * 4 + r] * rot[c * 4 + k]; u.vp[c * 4 + r] = s; }
        for (int b = 0; b < 4; b++) for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++)
            u.bones[b * 3 + r][c] = (r == c ? 1.0f + 0.013f * b + 0.007f * round : 0.0f) + 0.011f * (float)((b * 7 + r * 3 + c * 5 + round) % 9 - 4) * (c == 3 ? 3.0f : 1.0f);
        u.w[0] = 0.41f; u.w[1] = 0.27f; u.w[2] = 0.19f; u.w[3] = 0.13f;
        id<MTLTexture> c = RT(), z = TEX(MTLPixelFormatDepth32Float, W, H, MTLTextureUsageRenderTarget);
        NEED(c && z, "no textures");
        MTLRenderPassDescriptor *pd = PASSD(c, 0, 0, 0, 1); pd.depthAttachment.texture = z; pd.depthAttachment.loadAction = MTLLoadActionClear; pd.depthAttachment.clearDepth = 1; pd.depthAttachment.storeAction = MTLStoreActionStore;
        const void *up = &u; const NSUInteger un = sizeof u;
        CHECK(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) {
            [e setViewport:(MTLViewport){ 0, 0, 64, 64, 0, 1 }]; [e setVertexBytes:up length:un atIndex:0];
            [e setRenderPipelineState:pa]; [e setDepthStencilState:dsw]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:24 * 24 * 6];
            [e setRenderPipelineState:pb]; [e setDepthStencilState:dse]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:24 * 24 * 6];
        }, T));
        // reference: the same with the SAME vertex function twice (what is covered at all)
        id<MTLTexture> c2 = RT(), z2 = TEX(MTLPixelFormatDepth32Float, W, H, MTLTextureUsageRenderTarget);
        MTLRenderPassDescriptor *pd2 = PASSD(c2, 0, 0, 0, 1); pd2.depthAttachment.texture = z2; pd2.depthAttachment.loadAction = MTLLoadActionClear; pd2.depthAttachment.clearDepth = 1; pd2.depthAttachment.storeAction = MTLStoreActionStore;
        id<MTLRenderPipelineState> pbz = RP(l, @"vb", @"fb", MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float; }, T);
        CHECK(DRAW(pd2, ^(id<MTLRenderCommandEncoder> e) {
            [e setViewport:(MTLViewport){ 0, 0, 64, 64, 0, 1 }]; [e setVertexBytes:up length:un atIndex:0];
            [e setRenderPipelineState:pbz]; [e setDepthStencilState:dsw]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:24 * 24 * 6];
            [e setDepthStencilState:dse]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:24 * 24 * 6];
        }, T));
        NSData *d = READ(c, 0, 0, 4, T), *d2 = READ(c2, 0, 0, 4, T); NEED(d && d2, "no read-back");
        for (int i = 0; i < W * H; i++) { const uint8_t *p = (const uint8_t *)d.bytes + i * 4, *q = (const uint8_t *)d2.bytes + i * 4;
            if (q[0] == 255) { total++; if (p[0] != 255) { miss++; if (!first[0]) snprintf(first, sizeof first, "round %d pixel %d,%d", round, i % W, i / W); } } }
    }
    if (!total) FAIL("the reference drew nothing");
    if (miss) FAIL("%lu of %lu covered pixels were rejected by the Equal test after a pre-pass with another vertex function (first: %s)", miss, total, first);
    PASS("");
}
// The same pair, but the pre-pass writes the position with fused multiply-adds (M3 + fma(z, M2, fma(x, M0, y * M1))) and the colour pass with
// separate products and sums (((M1 * y + M0 * x) + M2 * z) + M3), on a mesh far from the origin (Metal 175: Rise of the Tomb Raider's far
// terrain is drawn like this; a fused product is not rounded, so the depths differed in the last bits and whole triangles stayed black).
static void t_position_fma_pair(const char *T) {
    id<MTLLibrary> l = LIB(@"struct IU { float4 m[4]; float4 org; };\n"
        "static float3 grid(uint vid, constant IU &u) { uint q = vid / 6u, k = vid % 6u; float2 c = float2(q % 24u, q / 24u); float2 o = float2((k == 1u || k == 4u || k == 5u) ? 1.0 : 0.0, (k == 2u || k == 3u || k == 5u) ? 1.0 : 0.0);\n"
        "    float2 g = (c + o) / 24.0; return u.org.xyz + float3((g.x * 2.0 - 1.0) * u.org.w, 0.21 * u.org.w * sin(g.x * 9.1) * cos(g.y * 7.3), (g.y * 2.0 - 1.0) * u.org.w); }\n"
        "struct VA { float4 p [[position]]; };\n"
        "struct VB { float4 p [[position]]; float4 n; };\n"
        "vertex VA va(uint vid [[vertex_id]], constant IU &u [[buffer(0)]]) { VA o; float3 v = grid(vid, u); o.p = u.m[3] + fma(v.zzzz, u.m[2], fma(v.xxxx, u.m[0], v.yyyy * u.m[1])); return o; }\n"
        "vertex VB vb(uint vid [[vertex_id]], constant IU &u [[buffer(0)]]) { VB o; float3 v = grid(vid, u); o.p = ((u.m[1] * v.yyyy + u.m[0] * v.xxxx) + u.m[2] * v.zzzz) + u.m[3];\n"
        "    o.n = float4(normalize(v.zxy + u.m[2].xyz), o.p.z * 0.5); return o; }\n"
        "fragment float4 fb(VB i [[stage_in]]) { return float4(1.0, 0.25 + 0.0 * i.n.x, 0.0, 1.0); }\n"
        "fragment float4 fa(VA i [[stage_in]]) { return float4(0.0, 0.0, 1.0, 1.0); }\n", T);
    NEED(l, "no library");
    id<MTLRenderPipelineState> pa = RP(l, @"va", @"fa", MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float; d.colorAttachments[0].writeMask = MTLColorWriteMaskNone; }, T);
    id<MTLRenderPipelineState> pb = RP(l, @"vb", @"fb", MTLPixelFormatRGBA8Unorm, ^(MTLRenderPipelineDescriptor *d) { d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float; }, T);
    id<MTLDepthStencilState> dsw = DS(MTLCompareFunctionLessEqual, YES), dse = DS(MTLCompareFunctionEqual, NO);
    NEED(pa && pb && dsw && dse, "no pipeline");
    unsigned long miss = 0, total = 0; char first[120] = "";
    for (int round = 0; round < 6; round++) {
        struct { float m[4][4]; float org[4]; } u; memset(&u, 0, sizeof u);
        // a camera at (cx, cy, cz) looking along +z with a slight turn; the mesh is a patch of terrain 2400 units wide, 2500 units ahead and 600 below
        const float a = 0.05f + 0.03f * round, ca = cosf(a), sa = sinf(a), f = 1.7f, zn = 0.5f, zf = 20000.0f, cx = 15321.7f + 311.3f * round, cy = 874.3f, cz = -9123.9f;
        const float view[16] = { ca, 0, -sa, 0,  0, 1, 0, 0,  sa, 0, ca, 0,  -(ca * cx + sa * cz), -cy, -(-sa * cx + ca * cz), 1 };
        const float prj[16] = { f, 0, 0, 0,  0, f, 0, 0,  0, 0, zf / (zf - zn), 1,  0, 0, -zn * zf / (zf - zn), 0 };
        for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) { float s = 0; for (int k = 0; k < 4; k++) s += prj[k * 4 + r] * view[c * 4 + k]; u.m[c][r] = s; }
        u.org[0] = cx + 2500.0f * sa; u.org[1] = cy - 600.0f; u.org[2] = cz + 2500.0f * ca; u.org[3] = 1200.0f;
        id<MTLTexture> c = RT(), z = TEX(MTLPixelFormatDepth32Float, W, H, MTLTextureUsageRenderTarget);
        NEED(c && z, "no textures");
        MTLRenderPassDescriptor *pd = PASSD(c, 0, 0, 0, 1); pd.depthAttachment.texture = z; pd.depthAttachment.loadAction = MTLLoadActionClear; pd.depthAttachment.clearDepth = 1; pd.depthAttachment.storeAction = MTLStoreActionStore;
        const void *up = &u; const NSUInteger un = sizeof u;
        CHECK(DRAW(pd, ^(id<MTLRenderCommandEncoder> e) {
            [e setViewport:(MTLViewport){ 0, 0, 64, 64, 0, 1 }]; [e setVertexBytes:up length:un atIndex:0];
            [e setRenderPipelineState:pa]; [e setDepthStencilState:dsw]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:24 * 24 * 6];
            [e setRenderPipelineState:pb]; [e setDepthStencilState:dse]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:24 * 24 * 6];
        }, T));
        id<MTLTexture> c2 = RT(), z2 = TEX(MTLPixelFormatDepth32Float, W, H, MTLTextureUsageRenderTarget);
        MTLRenderPassDescriptor *pd2 = PASSD(c2, 0, 0, 0, 1); pd2.depthAttachment.texture = z2; pd2.depthAttachment.loadAction = MTLLoadActionClear; pd2.depthAttachment.clearDepth = 1; pd2.depthAttachment.storeAction = MTLStoreActionStore;
        CHECK(DRAW(pd2, ^(id<MTLRenderCommandEncoder> e) {
            [e setViewport:(MTLViewport){ 0, 0, 64, 64, 0, 1 }]; [e setVertexBytes:up length:un atIndex:0];
            [e setRenderPipelineState:pb]; [e setDepthStencilState:dsw]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:24 * 24 * 6];
            [e setDepthStencilState:dse]; [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:24 * 24 * 6];
        }, T));
        NSData *d = READ(c, 0, 0, 4, T), *d2 = READ(c2, 0, 0, 4, T); NEED(d && d2, "no read-back");
        for (int i = 0; i < W * H; i++) { const uint8_t *p = (const uint8_t *)d.bytes + i * 4, *q = (const uint8_t *)d2.bytes + i * 4;
            if (q[0] == 255) { total++; if (p[0] != 255) { miss++; if (!first[0]) snprintf(first, sizeof first, "round %d pixel %d,%d", round, i % W, i / W); } } }
    }
    if (total < 500) FAIL("the reference drew too little (%lu pixels)", total);
    if (miss) FAIL("%lu of %lu covered pixels were rejected by the Equal test after a pre-pass written with fma (first: %s)", miss, total, first);
    PASS("");
}
#define RENDER_TESTS X(clear) X(solid_and_uv) X(bgra_target) X(viewport_scissor) X(depth_test) X(depth_clip_clamp) X(stencil) X(blend) X(mrt_independent_blend) X(dual_source_blend) \
    X(msaa_resolve) X(msaa_fresh) X(alpha_to_coverage) X(instancing) X(indexed_and_indirect) X(points_lines_restart) X(cull_winding_fill) X(fragment_features) X(clip_distance) X(layered_rendering) X(a8_target) X(rt3d_plane) X(layered_3d) \
    X(occlusion_query) X(load_store_and_offsets) X(base_vertex_instance) X(varying_by_name) X(depth_bias) X(position_invariance) X(position_fma_pair)
