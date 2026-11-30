// n48_gl_impl.inc (Metal 83, reviewer): the private selectors macOS's OpenGL-on-Metal renderer (AppleMetalOpenGLRenderer.bundle) sends to a
// Metal driver's objects. Since Navi48Accel 0.0.12 names that renderer on the accelerator, CGL loads it for every OpenGL application; its
// gldCreateDevice sent -[Navi48Device singleFPConfig], which did not exist, and the uncaught exception stopped the process in
// CGLQueryRendererInfo (card, 13 Nov, c4/gl/gl/mtl). The list below is every selector the renderer references (c4/gl/glr-selectors.txt, 410)
// that Metal's own Tools / Debug / base classes implement and no class of this bundle did (c4/gl/sel/mtl). Type encodings were read from the
// framework's classes at run time (c4/gl/enc). What cannot be honoured is accepted and logged once: OpenGL calls these on every pass.
@implementation Navi48Device (Metal83GL)
// OpenCL-style floating-point capability bits (denormals, inf / NaN, round to nearest / zero / infinity, FMA): what an AMD GPU reports.
- (NSUInteger)singleFPConfig { atomic_store_explicit(&n48gl_live, 1, memory_order_relaxed); n48gl109_legacy_marker(); return 0x3F; }   // Metal 85: marks a process that uses the GL renderer
@end
@implementation N48DepthStencilState (Metal83GL)
- (BOOL)readsDepth { return _info.cmp != MTLCompareFunctionAlways; }
- (BOOL)writesDepth { return _info.write != 0; }
- (BOOL)readsStencil { return _info.f.cmp != MTLCompareFunctionAlways || _info.b.cmp != MTLCompareFunctionAlways; }
- (BOOL)writesStencil {
    return (_info.fWrite && (_info.f.fail != MTLStencilOperationKeep || _info.f.dfail != MTLStencilOperationKeep || _info.f.pass != MTLStencilOperationKeep)) ||
           (_info.bWrite && (_info.b.fail != MTLStencilOperationKeep || _info.b.dfail != MTLStencilOperationKeep || _info.b.pass != MTLStencilOperationKeep));
}
@end
@implementation N48RenderEncoder (Metal83GL)
// A resolve target named after the encoder was created: the same slots the pass descriptor fills (the store action comes through setColorStoreAction:atIndex:).
- (void)setColorResolveTexture:(id)t slice:(NSUInteger)s depthPlane:(NSUInteger)dp level:(NSUInteger)l atIndex:(NSUInteger)i {
    (void)dp;
    if (i >= _na) { N48_ONCE("GL setColorResolveTexture: index past the colour attachments; ignored"); return; }
    if (t && ![t isKindOfClass:[N48Texture class]]) { [_cb n48Fail:@"GL setColorResolveTexture: not a texture of this driver"]; return; }
    _rtex[i] = t; _rslice[i] = (uint32_t)s; _rlvl[i] = (uint32_t)l;
}
- (void)setColorResolveTexture:(id)t slice:(NSUInteger)s depthPlane:(NSUInteger)dp level:(NSUInteger)l yInvert:(BOOL)y atIndex:(NSUInteger)i {
    if (y) N48_ONCE("GL setColorResolveTexture: yInvert asked; the resolve is not flipped here");
    [self setColorResolveTexture:t slice:s depthPlane:dp level:l atIndex:i];
}
- (void)setDepthResolveTexture:(id)t slice:(NSUInteger)s depthPlane:(NSUInteger)dp level:(NSUInteger)l { (void)s; (void)dp; (void)l; if (t) N48_ONCE("GL setDepthResolveTexture: depth resolve is not implemented; ignored"); }
- (void)setDepthResolveTexture:(id)t slice:(NSUInteger)s depthPlane:(NSUInteger)dp level:(NSUInteger)l yInvert:(BOOL)y { (void)y; [self setDepthResolveTexture:t slice:s depthPlane:dp level:l]; }
- (void)setStencilResolveTexture:(id)t slice:(NSUInteger)s depthPlane:(NSUInteger)dp level:(NSUInteger)l { (void)s; (void)dp; (void)l; if (t) N48_ONCE("GL setStencilResolveTexture: stencil resolve is not implemented; ignored"); }
- (void)setStencilResolveTexture:(id)t slice:(NSUInteger)s depthPlane:(NSUInteger)dp level:(NSUInteger)l yInvert:(BOOL)y { (void)y; [self setStencilResolveTexture:t slice:s depthPlane:dp level:l]; }
- (void)setDepthCleared {}     // hints that the attachment was cleared by the renderer itself
- (void)setStencilCleared {}
- (void)setLineWidth:(float)w {
    if (_gl92Live) {
        _gl92Width = n48gl92_width(w, N48R.lim.lineWidthRange[0], N48R.lim.lineWidthRange[1], n48gl92_features.wideLines);
        if (n48gl92_line) n48gl92_line([_cb vk], _gl92Width);
    }
    if (w != 1 && !n48gl92_features.wideLines) N48_ONCE("GL wide lines unavailable");
}
- (void)setPointSize:(float)sz { (void)sz; N48_ONCE("GL setPointSize: the point size comes from the vertex function here; ignored"); }
- (void)setPrimitiveRestartEnabled:(BOOL)on index:(NSUInteger)idx {
    if (_gl92Live) { _gl92Raster = (_gl92Raster & ~N48GL_NORESTART) | (on ? 0 : N48GL_NORESTART); [self setCullMode:_cull]; }
    if (on && idx != UINT32_MAX && idx != UINT16_MAX) N48_ONCE("GL custom restart index needs index rewriting; only fixed sentinel on strips supported");
}
- (void)setProvokingVertexMode:(NSUInteger)m {
    if (_gl92Live && n48gl92_provoking) { _gl92Raster = (_gl92Raster & ~N48GL_LAST) | (m ? N48GL_LAST : 0); [self setCullMode:_cull]; }
    else if (m) N48_ONCE("GL last provoking vertex unavailable: extension/feature/per-pipeline property required");
}
- (void)setViewportTransformEnabled:(BOOL)on { if (!on) N48_ONCE("GL setViewportTransformEnabled:NO is not implemented; ignored"); }
- (void)setCommandDataCorruptModeSPI:(NSUInteger)m { (void)m; }
@end
@implementation N48ComputeEncoder (Metal83GL)
- (void)enableNullBufferBinds:(BOOL)on { (void)on; }
- (void)setStageInRegionWithIndirectBuffer:(id)b indirectBufferOffset:(NSUInteger)o { (void)b; (void)o; N48_ONCE("setStageInRegionWithIndirectBuffer: stage-in regions are not implemented; ignored"); }
@end
