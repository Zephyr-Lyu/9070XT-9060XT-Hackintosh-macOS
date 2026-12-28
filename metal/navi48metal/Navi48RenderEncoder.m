//
//  Navi48RenderEncoder.m — MTLRenderCommandEncoder.
//  Part of the Navi48Metal bundle; shared declarations: Navi48Internal.h.
//
#include "Navi48Internal.h"

static BOOL n48_layered202_on(void) {
    static _Atomic int v = -1;
    int x = atomic_load_explicit(&v, memory_order_relaxed);
    if (x < 0) { x = access("/private/tmp/n48m-nolayered", F_OK) != 0 ? 1 : 0; atomic_store_explicit(&v, x, memory_order_relaxed); }
    return x == 1;
}
static BOOL n48_zero284_on(void) {
    static _Atomic int v = -1;
    int x = atomic_load_explicit(&v, memory_order_relaxed);
    if (x < 0) { x = access("/private/tmp/n48m-nozero284", F_OK) != 0 ? 1 : 0; atomic_store_explicit(&v, x, memory_order_relaxed); }
    return x == 1;
}

@implementation N48RenderEncoder
- (instancetype)initWithCommandBuffer:(id)cb descriptor:(MTLRenderPassDescriptor *)d {
    self = [super initWithCommandBuffer:cb];
    if (!self) return nil;
    _cb = cb; _devU = [cb device]; n48_rt_gpu_encoder(cb); [_cb n48M77BeginEncoder]; n48ctr_begin(self,cb,d,0); _wind = MTLWindingClockwise;
    _gl92Live = atomic_load_explicit(&n48gl_live, memory_order_relaxed); _gl92Raster = N48GL_NORESTART; _gl92Width = 1;
    _glBindings = N48DO.glBindings && _gl92Live;
    if (_gl92Live) {
        n48gl108_descriptor(d,"pass");
        if (n48gl92_uint(d,@"ditherEnabled")) N48_ONCE("GL dither has no Vulkan core equivalent; shader quantization/dither unimplemented");
        // GL PointCoord is lowered per pipeline from isPointCoordLowerLeft (M94).
    }
    _dcOn = N48DO.on; if (_dcOn) n48dc_enc_init(&_dc);
    _tmOn = _dcOn && N48DO.texMemo;
    // n48_setcache.h: only this very class (the Metal 4, parallel and mesh encoders have steps of their own before a draw)
    const BOOL plainEnc = _dcOn && object_getClass(self) == [N48RenderEncoder class];
    _ksOn = plainEnc && N48KS.on; _pdOn = plainEnc && N48DO.plainDraw; _pbOn = _pdOn ? n48pb_on() : YES;
    VkImageView views[9]; uint32_t na = 0; _dsi = n48_dsinfo_default();
    VkImageLayout prevLay[9]; uint32_t nSaved = 0;
    // Layered rendering. A pass with renderTargetArrayLength > 1 attaches every attachment as a 2D-array view of that many layers (depth planes of a
    // 3D render target) and gets a framebuffer of that many layers, so [[render_target_array_index]] (BuiltIn Layer) picks the layer. Until Metal 201 every
    // draw went to the first layer. An attachment that cannot be attached so keeps the old single-layer view and the pass the old one-layer framebuffer.
    const NSUInteger rtal202 = ([d respondsToSelector:@selector(renderTargetArrayLength)] && n48_layered202_on()) ? d.renderTargetArrayLength : 0;
    BOOL layeredOK = rtal202 > 1 && rtal202 <= N48R.lim.maxFramebufferLayers;
    VkImageView one202[9];   // the single-layer view of each attachment (what Metal 201 attached), the fallback when the pass cannot be layered
    for (NSUInteger i = 0; i < 8; i++) {
        MTLRenderPassColorAttachmentDescriptor *ca = d.colorAttachments[i];
        if (_gl92Live && n48gl92_uint(ca,@"yInvert")) N48_ONCE("GL resolve yInvert needs an oriented blit; resolve remains unflipped");
        N48Texture *t = (N48Texture *)ca.texture;
        if (!t) continue;
        if (![t isKindOfClass:[N48Texture class]]) { N48LOG("render pass: attachment %lu is not an N48Texture", (unsigned long)i); goto fail; }
        if ([t n48IsBC]) { [_cb n48Fail:@"BC render attachments are unsupported"]; goto fail; }
        NSUInteger tsm = [t n48Samples];   // bundle 10: every attachment of a pass has the same sample count
        if (_encSamples && tsm != _encSamples) { N48LOG("render pass: attachment %lu has %lu samples, the others %u; refused", (unsigned long)i, (unsigned long)tsm, _encSamples); goto fail; }
        _encSamples = (unsigned)tsm;
        // m11h9: a mip level of a 2D texture can be the attachment (the compositor renders into the base level of mipmapped textures and generates the rest)
        NSUInteger lvl = ca.level;
        const BOOL plane3d = [t n48Rt3D] && ca.depthPlane < MAX((NSUInteger)1, [t depth] >> lvl);   // A depth plane of a 3D render target
        if (lvl >= [t mipmapLevelCount] || ca.slice >= [t n48SliceCount] || (ca.depthPlane != 0 && !plane3d)) { N48LOG("render pass: attachment %lu level %lu slice %lu depthPlane %lu outside the texture (%lu level(s)); refused", (unsigned long)i, (unsigned long)lvl, (unsigned long)ca.slice, (unsigned long)ca.depthPlane, (unsigned long)[t mipmapLevelCount]); goto fail; }
        if (na == 0) { _w = (uint32_t)MAX((NSUInteger)1, t.width >> lvl); _h = (uint32_t)MAX((NSUInteger)1, t.height >> lvl); }
        [_cb n48SHInRP:YES];   // A shadow attachment that loads its contents is written back by the rows its draws cover
        n48_ios_use(_cb, t, ca.loadAction != MTLLoadActionClear, YES);   // 11h.6: IOSurface contents are never discarded (only Clear skips the upload)
        [_cb n48SHInRP:NO];
        if (![_cb n48HeadBarrierDone] && n48_linopt_on()) {
            N48Texture *tb = [t n48Base];
            if ([tb n48IsIOS] && [tb n48IOSLinear] && ![tb n48Shadow] && ![tb n48HostBuf]) { n48_full_barrier([_cb vk]); [_cb n48MarkHeadBarrier]; }
        }
        [_cb n48DispNote:t bits:(N48DF_W_PASS | (ca.loadAction == MTLLoadActionClear ? N48DF_W_CLEAR : 0)) pso:nil];   // native #12 P1
        BOOL load = (ca.loadAction == MTLLoadActionLoad || ([[t n48Base] n48IsIOS] && ca.loadAction != MTLLoadActionClear)) && [t layout] != VK_IMAGE_LAYOUT_UNDEFINED;
        // The layout of a texture is tracked for the WHOLE image. A render pass only transitions its attachment's level, so a multi-level texture is moved to the attachment layout
        // explicitly (outside any pass: the previous encoder has ended) and the pass then starts from that layout.
        // A 3D texture too. Its pass covers one depth plane, so a first pass that CLEARS left every other plane with
        // whatever the recycled memory held and marked the texture as written: no fresh clear ever came. Rise of the Tomb Raider opens its
        // three 160x90x64 fog volumes that way (a pass with no draws); the fog kernels then read stale memory as their history, the NaNs in
        // it never left, and the whole picture went black (menu on the snowy ridge). As a whole image it passes through n48_tex_to, which
        // clears a never-written texture.
        BOOL wholeImg = [t n48Levels] > 1 || [t n48Layers] > 1 || [t depth] > 1;   // bundle 9: a layered texture is moved as a whole too (the pass only transitions its one layer)
        // (n48_fresh_clear_ok) a never-written plain attachment whose pass LOADS starts from zeros, not from whatever the memory held
        // The same when the pass says DontCare. On the macOS drivers DontCare leaves the (zero-filled) memory of a new texture as it
        // is, and RenderBox opens the brand-new coverage attachment of a shadow's shape pass that way: here it accumulated on top of whatever the
        // recycled memory held and the shadow was lost (Microsoft Edge's icon). Only the FIRST use of a texture; later DontCare passes are unchanged.
        // A multisample attachment too (n48_fresh.h): its first pass that loads or does not care starts from zeros by the pass's own clear.
        const BOOL firstLoad = !wholeImg && (ca.loadAction == MTLLoadActionLoad || ca.loadAction == MTLLoadActionDontCare) && [t layout] == VK_IMAGE_LAYOUT_UNDEFINED;
        const BOOL freshAtt = firstLoad && n48_fresh_att_ok(t);
        if (firstLoad && !freshAtt) n48_fresh_missed(t, 1, "first pass");
        if (wholeImg) n48_tex_to([_cb vk], t, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        // storeOp is always STORE: a pass may be split (a texture bound mid-encoder needs a layout change outside the pass) and the
        // continuation LOADs what the first part stored.
        _ads[na] = (VkAttachmentDescription){ .format = [t vkFormat], .samples = (VkSampleCountFlagBits)tsm,
            .loadOp = (ca.loadAction == MTLLoadActionClear || freshAtt) ? VK_ATTACHMENT_LOAD_OP_CLEAR : load ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE,
            .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
            .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
            .initialLayout = wholeImg ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : load ? [t layout] : VK_IMAGE_LAYOUT_UNDEFINED, .finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
        if (ca.loadAction == MTLLoadActionClear) _clrm |= 1u << na;
        {   // Layered (n layers / planes) or one plane of a 3D render target; otherwise the view as before
            const uint32_t ly0 = [t n48Rt3D] ? (uint32_t)ca.depthPlane : (uint32_t)ca.slice;
            VkImageView lv202 = layeredOK ? [t n48AttViewLevel:(uint32_t)lvl layer:ly0 count:(uint32_t)rtal202] : VK_NULL_HANDLE;
            if (rtal202 > 1 && !lv202) layeredOK = NO;
            one202[na] = [t n48AttViewLevel:(uint32_t)lvl layer:ly0];
            views[na] = lv202 ? lv202 : one202[na];
        }
        _views[na] = views[na]; _tex[na] = t; _sf.att[na] = t;
        _fdLvl[na] = (uint8_t)lvl; _fdSlc[na] = (uint16_t)ca.slice;
        MTLClearColor c = ca.clearColor;
        if ([t n48IsUInt]) {   // bundle 19: an integer attachment is cleared through .uint32 with Metal's conversion (truncate, saturate; measured on an Apple-silicon Mac, n48_intfmt.h); .float32 would put float bits in the texture
            const unsigned cb_ = n48if2_bits([t n48FmtFlags]), ab_ = n48if2_alpha_bits([t n48FmtFlags]);   // The format's own channel widths (16 for RG16Uint, as before)
            _cvs[na] = (VkClearValue){ .color = { .uint32 = { n48if_clear_u(c.red, cb_), n48if_clear_u(c.green, cb_), n48if_clear_u(c.blue, cb_), n48if_clear_u(c.alpha, ab_) } } };
        } else if ([t n48IsSInt]) {   // Signed integers through .int32
            const unsigned cb_ = n48if2_bits([t n48FmtFlags]);
            _cvs[na] = (VkClearValue){ .color = { .int32 = { n48if_clear_s(c.red, cb_), n48if_clear_s(c.green, cb_), n48if_clear_s(c.blue, cb_), n48if_clear_s(c.alpha, cb_) } } };
        } else
        _cvs[na] = (VkClearValue){ .color = { .float32 = { (float)c.red, (float)c.green, (float)c.blue, (float)c.alpha } } };
        if (freshAtt) { _cvs[na] = (VkClearValue){ .color = { .uint32 = { 0u, 0u, 0u, 0u } } }; n48_fresh_counted(t, ca.loadAction == MTLLoadActionLoad ? "first pass loads" : "first pass does not care"); }
        // A LAYERED pass (renderTargetArrayLength) that clears, clears every layer / depth plane of the level, not only the one the
        // attachment view covers (layered drawing itself is still missing: draws go to the first layer). A 3D texture is cleared this way in
        // every clearing pass: its image cannot be a Vulkan attachment here (no 3D render targets yet; the game passes one created without
        // render-target usage), so the pass's own clear never reached it, and Vulkan cannot clear one depth plane alone: all planes of the
        // level take the clear colour.
        const BOOL layeredPass = [d respondsToSelector:@selector(renderTargetArrayLength)] && d.renderTargetArrayLength > 1;
        // Not for a 3D render target: its pass attaches the plane(s) themselves and the load action clears exactly those (Metal's rule)
        if (ca.loadAction == MTLLoadActionClear && wholeImg && tsm <= 1 && vkCmdClearColorImage && ![t n48Rt3D] && ([t depth] > 1 || (layeredPass && [t n48Layers] > 1))) {
            n48_tex_to([_cb vk], t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            const VkImageSubresourceRange lr = { VK_IMAGE_ASPECT_COLOR_BIT, (uint32_t)lvl + [t n48ViewLevel], 1, [t n48ViewSlice], [t n48Layers] };
            vkCmdClearColorImage([_cb vk], [t vkImage], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &_cvs[na].color, 1, &lr);
            n48_tex_to([_cb vk], t, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            N48_ONCE("Metal 166: a clearing pass on a 3D or layered attachment: every depth plane / layer of the level is cleared (first: %lux%lux%lu pf %lu, %s)", (unsigned long)t.width, (unsigned long)t.height, (unsigned long)[t depth], (unsigned long)[t pixelFormat], layeredPass ? "layered pass" : "plain pass");
        }
        prevLay[na] = [t layout]; nSaved = na + 1;
        [t setLayout:VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL];
        [_cb n48Retain:t]; [_cb n48CanonNote:t];
        // bundle 10: store action / multisample resolve.  The attachment itself is always stored; a resolve texture receives vkCmdResolveImage at endEncoding (a pass may be split, so never inside it).
        _slvl[na] = (uint32_t)lvl; _sslice[na] = (uint32_t)ca.slice; _sact[na] = (NSUInteger)ca.storeAction; _rtex[na] = ca.resolveTexture; _rlvl[na] = (uint32_t)ca.resolveLevel; _rslice[na] = (uint32_t)ca.resolveSlice;
        { n48sa_t sat; if (!n48sa_map((unsigned long)ca.storeAction, ca.resolveTexture != nil, tsm > 1, &sat)) { N48LOG("render pass: attachment %lu: %s; refused", (unsigned long)i, sat.why); goto fail; }
          if (sat.resolve && ![self n48CheckResolve:na]) goto fail; }
        na++;
    }
    if (d.depthAttachment.texture || d.stencilAttachment.texture) {   // bundle 10: the depth / stencil attachment (one Vulkan attachment: one texture, depth and/or stencil aspect)
        id dtI = d.depthAttachment.texture, stI = d.stencilAttachment.texture;
        MTLRenderPassDepthAttachmentDescriptor *da = d.depthAttachment; MTLRenderPassStencilAttachmentDescriptor *sa = d.stencilAttachment;
        if (dtI && stI && dtI != stI) { N48LOG("render pass: separate depth and stencil textures are not supported (use one Depth32Float_Stencil8 texture); refused"); goto fail; }
        id ti = dtI ? dtI : stI;
        if (![ti isKindOfClass:[N48Texture class]]) { N48LOG("render pass: the depth/stencil attachment is not an N48Texture"); goto fail; }
        N48Texture *dt = ti; unsigned asp = [dt n48Aspects];
        if (![dt n48IsDS]) { N48LOG("render pass: the depth/stencil attachment texture has a colour pixel format; refused"); goto fail; }
        if ((dtI && !(asp & N48DP_ASP_DEPTH)) || (stI && !(asp & N48DP_ASP_STENCIL))) { N48LOG("render pass: the %s attachment texture (pixel format %lu) has no %s aspect; refused", dtI ? "depth" : "stencil", (unsigned long)dt.pixelFormat, dtI ? "depth" : "stencil"); goto fail; }
        if ([dt n48IsView] && asp != n48dp_view_aspect(asp) && ![dt n48AttViewLevel:(uint32_t)(dtI ? da.level : sa.level) layer:(uint32_t)(dtI ? da.slice : sa.slice)]) { N48LOG("render pass: a view of a combined depth/stencil texture: no attachment view with both aspects; refused"); goto fail; }
        if (dtI && stI && (da.level != sa.level || da.slice != sa.slice)) { N48LOG("render pass: the depth and stencil attachments name different levels / slices; refused"); goto fail; }
        NSUInteger lvl = dtI ? da.level : sa.level, slc = dtI ? da.slice : sa.slice, dpl = dtI ? da.depthPlane : sa.depthPlane;
        if (lvl >= [dt mipmapLevelCount] || slc >= [dt n48SliceCount] || dpl != 0) { N48LOG("render pass: the depth/stencil attachment level %lu slice %lu depthPlane %lu is outside the texture; refused", (unsigned long)lvl, (unsigned long)slc, (unsigned long)dpl); goto fail; }
        NSUInteger tsm = [dt n48Samples];
        if (_encSamples && tsm != _encSamples) { N48LOG("render pass: the depth/stencil attachment has %lu samples, the colour attachments %u; refused", (unsigned long)tsm, _encSamples); goto fail; }
        _encSamples = (unsigned)tsm;
        uint32_t dw = (uint32_t)MAX((NSUInteger)1, dt.width >> lvl), dh = (uint32_t)MAX((NSUInteger)1, dt.height >> lvl);
        if (na == 0) { _w = dw; _h = dh; }
        else if (dw < _w || dh < _h) { N48LOG("render pass: the depth/stencil attachment (%ux%u) is smaller than the colour attachments (%ux%u); refused", dw, dh, _w, _h); goto fail; }
        { n48sa_t sat; const char *rw = NULL;
          if (dtI && !n48sa_map((unsigned long)da.storeAction, da.resolveTexture != nil, tsm > 1, &sat)) { N48LOG("render pass: depth attachment: %s; refused", sat.why); goto fail; }
          if (dtI && sat.resolve) { (void)n48sa_target_ok(dw, dh, [dt vkFormat], asp, dw, dh, [dt vkFormat], 1, &rw); N48LOG("render pass: depth attachment resolve: %s; refused", rw); goto fail; }
          if (stI && !n48sa_map((unsigned long)sa.storeAction, sa.resolveTexture != nil, tsm > 1, &sat)) { N48LOG("render pass: stencil attachment: %s; refused", sat.why); goto fail; }
          if (stI && sat.resolve) { (void)n48sa_target_ok(dw, dh, [dt vkFormat], asp, dw, dh, [dt vkFormat], 1, &rw); N48LOG("render pass: stencil attachment resolve: %s; refused", rw); goto fail; } }
        // A never-written depth / stencil texture of our own memory that this pass loads starts from zeros (n48_depth.h n48rp_ds_fresh)
        n48rp_ds2_t ops2; n48rp_ds_fresh(asp, dtI != nil, (unsigned)da.loadAction, stI != nil, (unsigned)sa.loadAction, [dt layout] == VK_IMAGE_LAYOUT_UNDEFINED, n48_fresh_ds_ok(dt), &ops2);
        const n48rp_ds_t ops = ops2.ops;
        BOOL wholeImg = [dt n48Levels] > 1 || [dt n48Layers] > 1;
        if (wholeImg) n48_tex_to([_cb vk], dt, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        _ads[na] = (VkAttachmentDescription){ .format = [dt vkFormat], .samples = (VkSampleCountFlagBits)tsm,
            .loadOp = (VkAttachmentLoadOp)ops.depthLoad, .storeOp = (VkAttachmentStoreOp)ops.depthStore, .stencilLoadOp = (VkAttachmentLoadOp)ops.stencilLoad, .stencilStoreOp = (VkAttachmentStoreOp)ops.stencilStore,
            .initialLayout = wholeImg ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : ops.undefinedInitial ? VK_IMAGE_LAYOUT_UNDEFINED : [dt layout], .finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
        _cvs[na] = (VkClearValue){ .depthStencil = { ops2.depthZero ? 0.0f : (float)da.clearDepth, ops2.stencilZero ? 0u : (uint32_t)sa.clearStencil } };
        if (ops2.depthZero || ops2.stencilZero) n48_fresh_counted(dt, ops2.depthZero && ops2.stencilZero ? "first pass loads depth + stencil" : ops2.stencilZero ? "first pass loads stencil" : "first pass loads depth");
        { VkImageView lv202 = layeredOK ? [dt n48AttViewLevel:(uint32_t)lvl layer:(uint32_t)slc count:(uint32_t)rtal202] : VK_NULL_HANDLE;
          if (rtal202 > 1 && !lv202) layeredOK = NO;
          one202[na] = [dt n48AttViewLevel:(uint32_t)lvl layer:(uint32_t)slc];
          views[na] = lv202 ? lv202 : one202[na]; }
        _views[na] = views[na]; _tex[na] = dt; _dsVkFmt = [dt vkFormat]; _nd = 1;
        prevLay[na] = [dt layout]; nSaved = na + 1;
        [dt setLayout:VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL];
        [_cb n48Retain:dt]; [_cb n48CanonNote:dt];
        N48LOGR("render pass: depth/stencil attachment %p pixel format %lu (vk %d) aspects 0x%x level %lu slice %lu, %lu sample(s), depth load %u store %u, stencil load %u store %u", (__bridge void *)dt, (unsigned long)dt.pixelFormat, [dt vkFormat], asp,
                (unsigned long)lvl, (unsigned long)slc, (unsigned long)tsm, ops.depthLoad, ops.depthStore, ops.stencilLoad, ops.stencilStore);
    }
    if (!_encSamples) _encSamples = 1;
    if (n48sp_on) {   // Positions in [0, 1) quantised to 1/16 (Metal's own granularity); used only when their count is the pass's sample count
        // Metal asserts unless count is 0 (ask) or exactly the programmed count, so ask first, then read that many.
        MTLSamplePosition sp[16]; NSUInteger spn = [d getSamplePositions:NULL count:0];
        if (spn && spn == _encSamples && spn <= 8) {
            [d getSamplePositions:sp count:spn];
            for (NSUInteger i = 0; i < spn; i++) {
                int qx = (int)floorf(sp[i].x * 16.0f), qy = (int)floorf(sp[i].y * 16.0f);
                qx = qx < 0 ? 0 : qx > 15 ? 15 : qx; qy = qy < 0 ? 0 : qy > 15 ? 15 : qy;
                _n48sp |= (uint64_t)(qx | (qy << 4)) << (8 * i);
            }
            _n48spn = (uint32_t)spn;
        } else if (spn) N48LOG("Metal 257: %lu sample positions for a %u-sample pass ignored", (unsigned long)spn, _encSamples);
    }
    if (!na && !_nd) { N48LOG("render pass: no colour or depth/stencil attachments"); goto fail; }
    _na = na;
    for (uint32_t i = 0; i < na + _nd; i++) _curLay[i] = _ads[i].initialLayout;
    _rp1 = n48_mk_rp_c(_ads, na, _nd, NO, &_rp1c); if (!_rp1) { [_cb n48Fail:@"render pass: cannot create VkRenderPass"]; goto fail; }
    if (rtal202 > 1 && !layeredOK) {   // An attachment could not be attached layered: every view goes back to one layer (a framebuffer's views must all hold its layer count)
        for (uint32_t i = 0; i < na + _nd; i++) { views[i] = one202[i]; _views[i] = one202[i]; }
        N48_ONCE("Metal 202: a layered pass (renderTargetArrayLength %lu) has an attachment that cannot be attached layered: draws go to the first layer, as before", (unsigned long)rtal202);
    }
    _fbLayers = layeredOK ? (uint32_t)rtal202 : 1;
    uint64_t fbUids[9];
    for (uint32_t i = 0; i < na + _nd; i++) fbUids[i] = _tex[i] ? [_tex[i] uniqueIdentifier] : 0;
    BOOL fbcached = NO; VkResult r = VK_SUCCESS;
    _fb = n48_fb_get(_rp1, _rp1c, _w, _h, _fbLayers, na + _nd, views, fbUids, &fbcached, &r);
    if (!_fb) { N48LOG("render pass: vkCreateFramebuffer = %d", r); [_cb n48Fail:[NSString stringWithFormat:@"render pass: vkCreateFramebuffer = %d", r]]; goto fail; }
    if (!_rp1c || !fbcached) [_cb keepRenderPass:_rp1c ? VK_NULL_HANDLE : _rp1 framebuffer:fbcached ? VK_NULL_HANDLE : _fb];
    // Metal's default viewport = the attachment, y down; translated shaders do not flip clip Y (F6): the viewport is emitted with a negative height.
    _vp = (MTLViewport){ 0, 0, _w, _h, 0, 1 }; _sr = (MTLScissorRect){ 0, 0, _w, _h };
    N48LOGR("N48RenderEncoder %p: %u x %u, %u attachment(s); the Vulkan render pass begins at the first draw (or at endEncoding)", (__bridge void *)self, _w, _h, na);
    _ptq = n48pt_begin(_cb) + 1u;   // Query index + 1, 0 = off (the flag file is absent)
    [self n48OccInit:d];   // build 18 (P2): outside any render pass (the previous encoder has ended), so the query reset is legal
    if (_gl92Live && n48gl92_line) n48gl92_line([_cb vk], 1.0f);
    _n48Made = YES;
    return self;
fail:
    for (uint32_t j = 0; j < nSaved; j++) if (_tex[j]) [_tex[j] setLayout:prevLay[j]];
    if (_rp1 && !_rp1c) vkDestroyRenderPass(N48R.dev, _rp1, NULL);
    _rp1 = VK_NULL_HANDLE; _fb = VK_NULL_HANDLE;
    return nil;
}
// A refused render pass returns nil from the init above; ARC then releases the half-made encoder and -[_MTLCommandEncoder dealloc]
// stops the process with "Command encoder released without endEncoding" (card probe m3view2 L5, 13 Nov). The base class is told that this encoder has
// ended, so the application gets the nil it can test for. An encoder that WAS made and is released without endEncoding still asserts, as Metal does.
- (void)dealloc {
    if (!_n48Made && !_ended) {
        _ended = YES;
        N48LOGR("N48RenderEncoder %p: cleaning up refused/failed render pass in dealloc", (__bridge void *)self);
        [super endEncoding];
    }
}
N48_DNR(N48RenderEncoder)
// ---- build 18 (P2): occlusion queries (n48_occ.h has the model and the measured Metal semantics) ----
// Called at the end of the encoder's init. A pass with a visibility result buffer gets N48OCC_MAXQ query indices from the command buffer's pool, reset HERE (a reset is illegal inside a render pass).
- (void)n48OccInit:(MTLRenderPassDescriptor *)d {
    id vb = d.visibilityResultBuffer;
    if (!vb) return;
    if (![vb isKindOfClass:[N48Buffer class]] || ![(N48Buffer *)vb contents]) { N48_ONCE("occlusion: the visibility result buffer is not a CPU-mapped N48Buffer; its offsets are not written"); return; }
    int acc = 0;
    if ([d respondsToSelector:@selector(visibilityResultType)]) acc = (long)[(id)d visibilityResultType] == 1;   // MTLVisibilityResultTypeAccumulate
    n48occ *o = [_cb n48OccNew:(N48Buffer *)vb accumulate:acc pool:&_qp base:&_qbase];
    if (!o) return;
    _occ = o;
    if (_qp != VK_NULL_HANDLE) vkCmdResetQueryPool([_cb vk], _qp, _qbase, N48OCC_MAXQ);
    N48LOGR("occlusion: pass with a visibility buffer (%lu bytes, %s)", (unsigned long)[vb length], acc ? "Accumulate" : "Reset");
}
- (void)n48OccEndQuery {   // the open interval ends here: always BEFORE the render pass it began in ends
    uint32_t q;
    if (_occ && n48occ_end(_occ, &q)) vkCmdEndQuery([_cb vk], _qp, _qbase + q);
}
- (void)n48OccDraw {   // inside the render pass, right before a draw is recorded
    uint32_t q; int precise = 0;
    if (_occ && n48occ_draw(_occ, &q, &precise)) vkCmdBeginQuery([_cb vk], _qp, _qbase + q, (precise && N48R.occPrecise) ? VK_QUERY_CONTROL_PRECISE_BIT : 0);
}
- (void)n48EndPass {   // THE one place a Vulkan render pass of this encoder ends (the pass is split by layout changes, uploads, barriers, framebuffer fetch; each part is a new query interval)
    if (!_inPass) return;
    [self n48OccEndQuery];
    vkCmdEndRenderPass([_cb vk]); _inPass = NO;
}
// ---- build 18: the VETTED list (void / scalar selectors only; everything else keeps today's crash, logged first by N48_DNR) ----
// V1 setFragmentVisibleFunctionTable:atBufferIndex: (named by the P3 evidence: RenderBox's __TEXT carries this selector). Safe value: NO-OP. Why that is safe: a fragment function that CALLS through a visible
// function table uses the air.get_function_pointer_visible_function_table intrinsics, which the translator accepts only inside a linkage translation (air_intrinsics.rs "StaticLinkage"); this bundle's pipeline
// creation never supplies a table linkage, so such a pipeline is refused at creation and can never read the binding; for every other pipeline the binding is irrelevant. (SUSPECTED, not run on a real app.)
- (void)setFragmentVisibleFunctionTable:(id)t atBufferIndex:(NSUInteger)i { if(n48_m3_status()==N48M3_ENABLED){n48v_bind(self,_cb,t,i,1);return;} (void)t; (void)i; N48_ONCE("setFragmentVisibleFunctionTable:atBufferIndex: ignored (vetted no-op: pipelines that call through a function table are refused at creation)"); }
- (void)setVisibilityResultMode:(NSUInteger)mode offset:(NSUInteger)offset {
    if (!_occ) { N48_ONCE("setVisibilityResultMode:offset: on a pass without a (usable) visibility result buffer: ignored"); return; }
    int endq = 0; int rc = n48occ_set(_occ, mode, offset, &endq);
    if (endq) vkCmdEndQuery([_cb vk], _qp, _qbase + _occ->activeQ);   // n48occ_set closed the interval; activeQ names its query
    if (rc) N48LOG("setVisibilityResultMode:%lu offset:%lu REJECTED (mode > 2, offset not a multiple of 8 or past the %llu-byte buffer): treated as Disabled", (unsigned long)mode, (unsigned long)offset, (unsigned long long)_occ->buflen);
}
- (NSString *)label { return _lbl; }
- (void)setLabel:(NSString *)l { _lbl = [l copy]; }
- (NSUInteger)getType { return 1; }

// ---- bundle 10: multisample resolve ----
// 1 when colour attachment i's resolve texture is usable (a 2D / layered-2D single-sample texture or view of the attachment's size and format); logs and returns 0 otherwise.
- (BOOL)n48CheckResolve:(uint32_t)i {
    N48Texture *src = _tex[i]; id r = _rtex[i];
    if (![r isKindOfClass:[N48Texture class]]) { N48LOG("render pass: attachment %u: the resolve texture is not an N48Texture; refused", i); return NO; }
    N48Texture *dst = r;
    const MTLTextureType dtt = [dst textureType];
    if ([dst n48Base] == [src n48Base] || dtt == MTLTextureType3D || dtt == MTLTextureType1D || dtt == MTLTextureType1DArray) { N48LOG("render pass: attachment %u: the resolve texture aliases the attachment or is a 1D/3D texture; refused", i); return NO; }
    if (_rlvl[i] >= [dst mipmapLevelCount] || _rslice[i] >= [dst n48SliceCount]) { N48LOG("render pass: attachment %u: resolve level %u slice %u is outside the resolve texture; refused", i, _rlvl[i], _rslice[i]); return NO; }
    unsigned sw = (unsigned)MAX((NSUInteger)1, src.width >> _slvl[i]), sh = (unsigned)MAX((NSUInteger)1, src.height >> _slvl[i]), dw = (unsigned)MAX((NSUInteger)1, dst.width >> _rlvl[i]), dh = (unsigned)MAX((NSUInteger)1, dst.height >> _rlvl[i]);
    const char *why = NULL;
    if (!n48sa_target_ok(sw, sh, (unsigned)[src vkFormat], [src n48Aspects], dw, dh, (unsigned)[dst vkFormat], (unsigned)[dst n48Samples], &why)) { N48LOG("render pass: attachment %u: %s; refused", i, why); return NO; }
    return YES;
}
// At endEncoding (after the last vkCmdEndRenderPass): every colour attachment whose FINAL store action resolves is resolved into its resolve texture.
- (void)n48ResolveAll {
    VkCommandBuffer cmd = [_cb vk];
    for (uint32_t i = 0; i < _na; i++) {
        if (!_rtex[i]) continue;
        n48sa_t sat; N48Texture *src = _tex[i];
        if (!n48sa_map((unsigned long)_sact[i], YES, [src n48Samples] > 1, &sat)) { [_cb n48Fail:[NSString stringWithFormat:@"attachment %u: %s", i, sat.why]]; continue; }
        if (!sat.resolve) continue;
        if (![self n48CheckResolve:i]) { [_cb n48Fail:[NSString stringWithFormat:@"attachment %u: the resolve texture is unusable (see the log)", i]]; continue; }
        N48Texture *dst = _rtex[i]; [_cb n48Retain:dst];
        n48_ios_usek(_cb, dst, NO, YES, N48DF_W_BLIT);
        n48_tex_to(cmd, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL); n48_tex_to(cmd, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkImageResolve rg = { .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, _slvl[i], _sslice[i], 1 }, .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, _rlvl[i], _rslice[i], 1 },
            .extent = { (uint32_t)MAX((NSUInteger)1, src.width >> _slvl[i]), (uint32_t)MAX((NSUInteger)1, src.height >> _slvl[i]), 1 } };
        rg.srcSubresource.mipLevel += [src n48ViewLevel]; rg.srcSubresource.baseArrayLayer += [src n48ViewSlice];
        rg.dstSubresource.mipLevel += [dst n48ViewLevel]; rg.dstSubresource.baseArrayLayer += [dst n48ViewSlice];
        if ([[dst n48Base] n48IOSLinear]) {
            // RADV forces radv_compute_resolve_image (STORAGE_IMAGE store) whenever dst is VK_IMAGE_TILING_LINEAR,
            // which drops writes when the linear IOSurface image lacks VK_IMAGE_USAGE_STORAGE_BIT or uses sRGB.
            // Resolve into a pooled 1x OPTIMAL staging image (radv_gfx_resolve_image) and copy to the linear IOSurface.
            MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:[src pixelFormat] width:rg.extent.width height:rg.extent.height mipmapped:NO];
            td.storageMode = MTLStorageModePrivate; td.usage = MTLTextureUsageRenderTarget;
            NSError *re = nil;
            N48Texture *stg = [[N48Texture alloc] initWithDevice:_devU descriptor:td error:&re];
            if (!stg) { [_cb n48Fail:[NSString stringWithFormat:@"attachment %u: linear IOSurface resolve staging failed (%@)", i, re.localizedDescription]]; continue; }
            [_cb n48Retain:stg];
            VkImageMemoryBarrier sb0 = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = 0, .dstAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = [stg vkImage], .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1, &sb0);
            [stg setLayout:VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL];
            VkImageResolve rg0 = { .srcSubresource = rg.srcSubresource, .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .extent = rg.extent };
            vkCmdResolveImage(cmd, [src vkImage], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, [stg vkImage], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &rg0);
            n48_tex_to(cmd, stg, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            VkImageCopy icp = { .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .dstSubresource = rg.dstSubresource, .extent = rg.extent };
            vkCmdCopyImage(cmd, [stg vkImage], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, [dst vkImage], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &icp);
        } else {
            vkCmdResolveImage(cmd, [src vkImage], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, [dst vkImage], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &rg);
        }
        N48LOGR("render pass: attachment %u (%lu samples) resolved into texture %p level %u slice %u", i, (unsigned long)[src n48Samples], (__bridge void *)dst, rg.dstSubresource.mipLevel, rg.dstSubresource.baseArrayLayer);
    }
}
// ---- pass management ----
- (void)n48BeginPass {
    if (_inPass) return;
    if (_dcOn) n48dc_enc_reset_bound(&_dc);   // P5b: a new Vulkan render pass starts: forget the bound pipeline and the cached descriptor sets
    VkRenderPass rp = _rp1; VkFramebuffer fb = _fb; uint32_t ncv = _begun ? 0 : _na + _nd;
    BOOL rpc = _rp1c;
    if (_begun || _fetch) {   // continuation and/or framebuffer-fetch pass: built on demand from the attachments' CURRENT layouts (destroyed with the command buffer)
        VkAttachmentDescription a2[9];
        for (uint32_t i = 0; i < _na; i++) {
            a2[i] = _ads[i]; a2[i].initialLayout = _curLay[i];
            if (_begun) a2[i].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            a2[i].finalLayout = _fetch ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        }
        if (_nd) {   // bundle 10: the depth/stencil attachment continues with what the first part stored
            a2[_na] = _ads[_na]; a2[_na].initialLayout = _curLay[_na]; a2[_na].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            if (_begun) { a2[_na].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; a2[_na].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_LOAD; }
        }
        rp = n48_mk_rp_c(a2, _na, _nd, _fetch, &rpc);
        if (!rp) { [_cb n48Fail:@"cannot create the continuation / framebuffer-fetch render pass"]; return; }
        if (_fetch) {
            if (!_fbf) {   // the fetch framebuffer: same views, a fetch-shaped (input-attachment) render pass for compatibility
                uint64_t fbUids[9];
                // uid 0 = not cached: the cache keys a framebuffer by its textures and drops it when they die, which is only right for the textures' own views
                for (uint32_t i = 0; i < _na + _nd; i++) fbUids[i] = (_tex[i] && !_fbNoCache) ? [_tex[i] uniqueIdentifier] : 0;
                BOOL fbcached = NO; VkResult r = VK_SUCCESS;
                _fbf = n48_fb_get(rp, rpc, _w, _h, _fbLayers ? _fbLayers : 1, _na + _nd, _views, fbUids, &fbcached, &r);
                if (!_fbf) { if (!rpc) vkDestroyRenderPass(N48R.dev, rp, NULL); [_cb n48Fail:[NSString stringWithFormat:@"vkCreateFramebuffer (fetch) = %d", r]]; return; }
                if (!rpc || !fbcached) [_cb keepRenderPass:rpc ? VK_NULL_HANDLE : rp framebuffer:fbcached ? VK_NULL_HANDLE : _fbf];
            } else if (!rpc) [_cb keepRenderPass:rp framebuffer:VK_NULL_HANDLE];
            fb = _fbf;
        } else if (!rpc) [_cb keepRenderPass:rp framebuffer:VK_NULL_HANDLE];
    }
    for (uint32_t i = 0; i < _na; i++) { _curLay[i] = _fetch ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL; [_tex[i] setLayout:_curLay[i]]; }
    if (_nd) { _curLay[_na] = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL; [_tex[_na] setLayout:_curLay[_na]]; }
    VkRenderPassBeginInfo rbi = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = rp, .framebuffer = fb,
        .renderArea = { { 0, 0 }, { _w, _h } }, .clearValueCount = ncv, .pClearValues = _cvs };
    vkCmdBeginRenderPass([_cb vk], &rbi, VK_SUBPASS_CONTENTS_INLINE);
    _inPass = YES; _begun = YES;
}
- (void)n48Need:(N48Texture *)t layout:(VkImageLayout)l {
    if (l == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) l = n48_m3_sample_layout(t);
    if ([t layout] == l) return;
    if (_inPass && l == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL && [t layout] == VK_IMAGE_LAYOUT_PREINITIALIZED) {
        N48Texture *b = [t n48Base];
        if ([b n48IsIOS] && [b n48IOSLinear] && ![b n48Shadow] && ![b n48HostBuf] && [_cb n48HeadBarrierDone] && n48_linopt_on()) {
            [t setLayout:l];
            return;
        }
    }
    if (_inPass) { [self n48EndPass]; N48LOGR("render pass split: texture %p needs layout %d (was %d)", (__bridge void *)t, l, [t layout]); }
    n48_tex_to([_cb vk], t, l);
}

// ---- state ----
- (void)setRenderPipelineState:(id)pso {
    if (![pso isKindOfClass:[N48RenderPipelineState class]]) {
        N48LOG("setRenderPipelineState: not an N48RenderPipelineState");
        if (!n48_is_ws()) {   // (n48_psodiag.h) what was passed and by whom
            static _Atomic uint64_t n193; const uint64_t k = atomic_fetch_add(&n193, 1);
            if (n48pd_take(k, 24, 256)) { char w[160], f[820]; n48pd_what((__bridge const void *)pso, w, sizeof w); n48pd_frames(f, sizeof f, 1, 7);
                N48LOG("Metal 193 PSO-DIAG set #%llu encoder %p: %s; callers: %s", (unsigned long long)k, (__bridge void *)self, w, f); }
        }
        return;
    }
    if (_gl92Live) {
        _gl92Draw = [pso n48GL92]; [self setCullMode:_cull];
        if (_gl92Draw && n48gl92_line) n48gl92_line([_cb vk], _gl92Width); // restore after a builtin pipeline with static line width
    }
    _pso = pso; [_cb n48Retain:pso];
}
- (void)setCullMode:(MTLCullMode)m {
    _cull = m;
    _vkCull = m == MTLCullModeFront ? VK_CULL_MODE_FRONT_BIT : m == MTLCullModeBack ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
    if (_gl92Live && _gl92Draw) _vkCull |= _gl92Raster;
    else if (!_gl92Live) _vkCull |= _m145Raster;
}
- (void)setFrontFacingWinding:(MTLWinding)w { _wind = w; }
- (void)setViewport:(MTLViewport)v { _vp = v; _amp263nvp = 0; }
- (void)setViewports:(const MTLViewport *)v count:(NSUInteger)n { if (n) _vp = v[0]; _amp263nvp = MIN(n, 16u); if (v) memcpy(_amp263vps, v, _amp263nvp * sizeof *v); if (n > 1 && _amp263n < 2) N48LOG("setViewports: %lu viewports, only the first is used", (unsigned long)n); }
- (void)setScissorRect:(MTLScissorRect)r { _sr = r; _amp263nsr = 0; }
- (void)setScissorRects:(const MTLScissorRect *)r count:(NSUInteger)n { if (n) _sr = r[0]; _amp263nsr = MIN(n, 16u); if (r) memcpy(_amp263srs, r, _amp263nsr * sizeof *r); if (n > 1 && _amp263n < 2) N48LOG("setScissorRects: %lu rects, only the first is used", (unsigned long)n); }
- (void)setBlendColorRed:(float)r green:(float)g blue:(float)b alpha:(float)a { _blend[0] = r; _blend[1] = g; _blend[2] = b; _blend[3] = a; }
- (void)setTriangleFillMode:(MTLTriangleFillMode)m {
    if (_gl92Live && n48gl92_features.fillModeNonSolid && m <= 2) { _gl92Raster = (_gl92Raster & ~(N48GL_LINE | N48GL_POINT)) | (m == 1 ? N48GL_LINE : m == 2 ? N48GL_POINT : 0); [self setCullMode:_cull]; return; }
    // (tests/card/suite cull_winding_fill) the same pipeline variant the OpenGL path uses, for every application. The device feature
    // fillModeNonSolid is enabled for applications at device creation (n48_gl92_device.inc); the variant key travels in the cull value's high bits.
    if (!_gl92Live && n48gl92_features.fillModeNonSolid && m <= 1) { _m145Raster = (_m145Raster & ~(unsigned)N48GL_LINE) | (m == 1 ? N48GL_LINE : 0); [self setCullMode:_cull]; return; }
    if (m != MTLTriangleFillModeFill) N48_ONCE("setTriangleFillMode: non-solid mode unavailable");
}
- (void)setDepthClipMode:(NSUInteger)m {
    if (_gl92Live && n48gl92_features.depthClamp) { _gl92Raster = (_gl92Raster & ~N48GL_CLAMP) | (m ? N48GL_CLAMP : 0); [self setCullMode:_cull]; return; }
    // (tests/card/suite depth_clip_clamp) depth clamp for every application (shadow passes use it), see setTriangleFillMode:.
    if (!_gl92Live && n48gl92_features.depthClamp && m <= 1) { _m145Raster = (_m145Raster & ~(unsigned)N48GL_CLAMP) | (m ? N48GL_CLAMP : 0); [self setCullMode:_cull]; return; }
    if (m) N48_ONCE("setDepthClipMode: Clamp unavailable");
}
- (void)setDepthBias:(float)a slopeScale:(float)b clamp:(float)c { _bias[0] = a; _bias[1] = N48R.dbClamp ? c : 0.0f; _bias[2] = b; if (c != 0.0f && !N48R.dbClamp) N48_ONCE("setDepthBias: a non-zero clamp is ignored (the device lacks depthBiasClamp)"); }   // bundle 10
- (void)setStencilReferenceValue:(uint32_t)v { _sref[0] = _sref[1] = v; }
- (void)setDepthStencilState:(id)s {   // bundle 10: recorded; read at every draw of a pipeline that has a depth/stencil attachment (a colour-only pipeline never looks at it)
    if (!s) { _dsi = n48_dsinfo_default(); return; }
    if (![s isKindOfClass:[N48DepthStencilState class]]) { N48LOG("setDepthStencilState: not an N48DepthStencilState"); return; }
    _dsi = [(N48DepthStencilState *)s n48Info]; [_cb n48Retain:s];
}
// ---- gap census: barriers, fences, residency, store actions (QuartzCore sends -memoryBarrierWithScope:afterStages:beforeStages: 6369 times in 45 s) ----
// A barrier between draws of one encoder = end the Vulkan render pass (the next draw starts a LOADing continuation pass; the pass-split machinery already
// exists for layout changes) plus a full memory barrier, which orders everything before it against everything after it.
- (void)n48Barrier:(const char *)what {
    if (_ended) return;
    if (_inPass) { [self n48EndPass]; }
    n48_full_barrier([_cb vk]);
    N48_ONCE("render encoder %s: render pass split + full barrier", what);
}
- (void)memoryBarrierWithScope:(NSUInteger)sc afterStages:(NSUInteger)a beforeStages:(NSUInteger)b { (void)sc; (void)a; (void)b; [self n48Barrier:"memoryBarrierWithScope:"]; }
- (void)memoryBarrierWithResources:(const id __unsafe_unretained *)r count:(NSUInteger)n afterStages:(NSUInteger)a beforeStages:(NSUInteger)b { (void)r; (void)n; (void)a; (void)b; [self n48Barrier:"memoryBarrierWithResources:"]; }
- (void)textureBarrier { [self n48Barrier:"textureBarrier"]; }
- (void)updateFence:(id)f afterStages:(NSUInteger)st { (void)f; (void)st; N48_ONCE("render updateFence: ordered by submission order; ignored"); }
- (void)waitForFence:(id)f beforeStages:(NSUInteger)st { (void)f; (void)st; N48_ONCE("render waitForFence: ordered by submission order; ignored"); }
- (void)setColorStoreAction:(NSUInteger)a atIndex:(NSUInteger)i { if (i < _na) _sact[i] = a; else N48_ONCE("setColorStoreAction: index past the colour attachments; ignored"); }   // bundle 10: only a resolve changes anything (colour attachments are always stored)
- (void)setColorStoreActionOptions:(NSUInteger)a atIndex:(NSUInteger)i { (void)a; (void)i; }
- (void)setDepthStoreAction:(NSUInteger)a { (void)a; }
- (void)setDepthStoreActionOptions:(NSUInteger)a { (void)a; }
- (void)setStencilStoreAction:(NSUInteger)a { (void)a; }
- (void)setStencilStoreActionOptions:(NSUInteger)a { (void)a; }
- (void)setStencilFrontReferenceValue:(uint32_t)f backReferenceValue:(uint32_t)b { _sref[0] = f; _sref[1] = b; }
N48_ENCODER_NOOPS
- (void)pushDebugGroup:(NSString *)s { (void)s; }
- (void)popDebugGroup {}
- (void)insertDebugSignpost:(NSString *)s { (void)s; }

- (N48StageState *)n48Stage:(BOOL)frag { return frag ? &_sf : &_sv; }
- (void)n48SetBuffer:(__unsafe_unretained id)buf offset:(NSUInteger)off index:(NSUInteger)i frag:(BOOL)f {
    // GLD owns the argument during this call. A new binding still enters _refs
    // before returning. Preserve a strong local if unbinding a function table.
    __attribute__((objc_precise_lifetime)) id hold = _glBindings && N48DO.glBorrow && !n48v_active() ? nil : buf;
    (void)hold;
    if (i >= 31) { [_cb n48Fail:[NSString stringWithFormat:@"buffer index %lu >= 31", (unsigned long)i]]; return; }
    N48BufSlot *slot = &(f ? &_sf : &_sv)->buf[i];
    // GLD binds one interleaved VBO at successive attribute slots, and keeps
    // rebinding the same UBO with a new offset. Both are already held by _cb.
    if (_pdOn && slot->b == buf) {   // This encoder put it there: it is an N48Buffer and the command buffer holds it
        if (n48v_active()) n48v_unbind(self,i,f?1:0);
        slot->off = off; return;
    }
    if (_glBindings && (slot->b == buf || _glLastBuffer == buf)) {
        if (n48v_active()) n48v_unbind(self,i,f?1:0);
        *slot = (N48BufSlot){buf,off};
        return;
    }
    if (buf && ![buf isKindOfClass:[N48Buffer class]]) { [_cb n48Fail:@"setBuffer: not an N48Buffer"]; return; }
    if (n48v_active()) n48v_unbind(self,i,f?1:0);
    *slot = (N48BufSlot){buf,off}; [_cb n48Retain:buf];
    if (_glBindings) _glLastBuffer = buf;
}
- (void)n48SetBytes:(const void *)p length:(NSUInteger)n index:(NSUInteger)i frag:(BOOL)f {
    if (i >= 31 || !p) { [_cb n48Fail:[NSString stringWithFormat:@"setBytes: index %lu / bytes %p", (unsigned long)i, p]]; return; }
    if (_glBindings && N48DO.glBorrow && !n48v_active()) {
        [_cb n48RingBytes:p length:n slot:&(f ? &_sf : &_sv)->buf[i]];
        return;
    }
    N48Buffer *b = nil; NSUInteger off = 0;
    if ([_cb n48Bytes:p length:n buffer:&b offset:&off]) [self n48SetBuffer:b offset:off index:i frag:f];
}
- (void)n48SetTexture:(id)t index:(NSUInteger)i frag:(BOOL)f {
    if (i >= 128) { [_cb n48Fail:@"texture index >= 128"]; return; }
    if ((_glBindings || _pdOn) && (f ? &_sf : &_sv)->tex[i] == t) return;
    if (t && ![t isKindOfClass:[N48Texture class]]) { [_cb n48Fail:@"setTexture: not an N48Texture"]; return; }
    [self n48Stage:f]->tex[i] = t; [_cb n48Retain:t];
}
- (void)n48SetSampler:(id)s index:(NSUInteger)i frag:(BOOL)f {
    if (i >= 16) { [_cb n48Fail:@"sampler index >= 16"]; return; }
    if ((_glBindings || _pdOn) && (f ? &_sf : &_sv)->smp[i] == s) return;
    if (s && ![s isKindOfClass:[N48SamplerState class]]) { [_cb n48Fail:@"setSamplerState: not an N48SamplerState"]; return; }
    [self n48Stage:f]->smp[i] = s; [_cb n48Retain:s];
}
- (void)setVertexBuffer:(id)b offset:(NSUInteger)o atIndex:(NSUInteger)i { [self n48SetBuffer:b offset:o index:i frag:NO]; }
- (void)setFragmentBuffer:(id)b offset:(NSUInteger)o atIndex:(NSUInteger)i { [self n48SetBuffer:b offset:o index:i frag:YES]; }
- (void)setVertexBufferOffset:(NSUInteger)o atIndex:(NSUInteger)i { if (i < 31) _sv.buf[i].off = o; }
- (void)setFragmentBufferOffset:(NSUInteger)o atIndex:(NSUInteger)i { if (i < 31) _sf.buf[i].off = o; }
- (void)setVertexBuffers:(const id __unsafe_unretained *)b offsets:(const NSUInteger *)o withRange:(NSRange)r { for (NSUInteger k = 0; k < r.length; k++) [self n48SetBuffer:b[k] offset:o[k] index:r.location + k frag:NO]; }
- (void)setFragmentBuffers:(const id __unsafe_unretained *)b offsets:(const NSUInteger *)o withRange:(NSRange)r { for (NSUInteger k = 0; k < r.length; k++) [self n48SetBuffer:b[k] offset:o[k] index:r.location + k frag:YES]; }
- (void)setVertexBytes:(const void *)p length:(NSUInteger)n atIndex:(NSUInteger)i { [self n48SetBytes:p length:n index:i frag:NO]; }
- (void)setFragmentBytes:(const void *)p length:(NSUInteger)n atIndex:(NSUInteger)i { [self n48SetBytes:p length:n index:i frag:YES]; }
- (void)setVertexTexture:(id)t atIndex:(NSUInteger)i { [self n48SetTexture:t index:i frag:NO]; }
- (void)setFragmentTexture:(id)t atIndex:(NSUInteger)i { [self n48SetTexture:t index:i frag:YES]; }
- (void)setVertexTextures:(const id __unsafe_unretained *)t withRange:(NSRange)r { for (NSUInteger k = 0; k < r.length; k++) [self n48SetTexture:t[k] index:r.location + k frag:NO]; }
- (void)setFragmentTextures:(const id __unsafe_unretained *)t withRange:(NSRange)r { for (NSUInteger k = 0; k < r.length; k++) [self n48SetTexture:t[k] index:r.location + k frag:YES]; }
- (void)setVertexSamplerState:(id)s atIndex:(NSUInteger)i { [self n48SetSampler:s index:i frag:NO]; }
- (void)setFragmentSamplerState:(id)s atIndex:(NSUInteger)i { [self n48SetSampler:s index:i frag:YES]; }
- (void)setVertexSamplerState:(id)s lodMinClamp:(float)a lodMaxClamp:(float)b atIndex:(NSUInteger)i { if (_gl92Live && [s isKindOfClass:[N48SamplerState class]]) s = [s n48GLMin:a max:b]; [self n48SetSampler:s index:i frag:NO]; }
// Protocol methods the census listed as missing (an application that sends one got "unrecognized selector" = a crash).
- (void)setVertexSamplerStates:(const id __unsafe_unretained *)s lodMinClamps:(const float *)a lodMaxClamps:(const float *)b withRange:(NSRange)r {
    for (NSUInteger k = 0; s && k < r.length; k++) [self setVertexSamplerState:s[k] lodMinClamp:a ? a[k] : 0.0f lodMaxClamp:b ? b[k] : FLT_MAX atIndex:r.location + k]; }
- (void)setFragmentSamplerStates:(const id __unsafe_unretained *)s lodMinClamps:(const float *)a lodMaxClamps:(const float *)b withRange:(NSRange)r {
    for (NSUInteger k = 0; s && k < r.length; k++) [self setFragmentSamplerState:s[k] lodMinClamp:a ? a[k] : 0.0f lodMaxClamp:b ? b[k] : FLT_MAX atIndex:r.location + k]; }
- (void)setDepthTestMinBound:(float)lo maxBound:(float)hi { if (lo > 0.0f || hi < 1.0f) N48_ONCE("setDepthTestMinBound:maxBound: %g..%g: the depth bounds test is not implemented in this encoder; ignored", (double)lo, (double)hi); }
// Vertex amplification by replay: every draw runs once per view with a pipeline made for that view (amplification_id and
// _count as constants, the view's render-target-array-index offset added to the layer); the view's viewport-array-index offset selects
// the viewport / scissor of that draw. Up to 2 views (the Mac2 limit); off with /private/tmp/n48m-noamp263 (then one view is drawn, as before).
- (void)setVertexAmplificationCount:(NSUInteger)n viewMappings:(const MTLVertexAmplificationViewMapping *)m {
    if (n > 1 && (!n48amp263_on() || n48_is_ws())) { N48_ONCE("setVertexAmplificationCount: %lu: vertex amplification is switched off; one view is drawn", (unsigned long)n); _amp263n = 1; return; }
    if (n > 2) { [_cb n48Fail:@"Metal 263: vertex amplification count above 2"]; return; }
    _amp263n = n;
    for (NSUInteger i = 0; i < n && i < 8; i++) { _amp263layer[i] = m ? m[i].renderTargetArrayIndexOffset : 0; _amp263vp[i] = m ? m[i].viewportArrayIndexOffset : 0; }
}
- (void)n48Amp263Replay:(void (^)(void))draw {
    N48RenderPipelineState *base = _pso;
    if (!base) { draw(); return; }
    { N48RenderPipelineState *r = [base n48Real]; if (r) { base = r; _pso = r; [_cb n48Retain:r]; } }
    if (!objc_getAssociatedObject(base, &n48amp263_key)) {   // the pipeline did not ask for amplification (Metal's validation would refuse the draw): one view
        N48_ONCE("Metal 263: amplified draw with a pipeline whose maxVertexAmplificationCount is 1; one view is drawn"); draw(); return;
    }
    const MTLViewport vp0 = _vp; const MTLScissorRect sr0 = _sr;
    _amp263in = YES;
    for (NSUInteger i = 0; i < _amp263n && ![_cb n48Error]; i++) {
        if (_amp263layer[i] && !n48amp263_layer) { [_cb n48Fail:@"Metal 263: render-target-array-index offsets need shaderOutputLayer"]; break; }
        NSError *err = nil;
        N48RenderPipelineState *p = n48amp263_pipeline(base, (uint32_t)_amp263n, (uint32_t)i, _amp263layer[i], &err);
        if (!p) { [_cb n48Fail:[NSString stringWithFormat:@"Metal 263: amplified view %lu: %@", (unsigned long)i, err.localizedDescription ?: @"no pipeline"]]; break; }
        _pso = p; [_cb n48Retain:p];
        const uint32_t v = _amp263vp[i];
        _vp = v < _amp263nvp ? _amp263vps[v] : vp0; _sr = v < _amp263nsr ? _amp263srs[v] : sr0;
        draw();
    }
    _amp263in = NO; _pso = base; _vp = vp0; _sr = sr0;
}
- (void)setThreadgroupMemoryLength:(NSUInteger)len offset:(NSUInteger)off atIndex:(NSUInteger)i { (void)len; (void)off; (void)i; N48_ONCE("render setThreadgroupMemoryLength: tile shading is not available; ignored"); }
- (void)setFragmentSamplerState:(id)s lodMinClamp:(float)a lodMaxClamp:(float)b atIndex:(NSUInteger)i { if (_gl92Live && [s isKindOfClass:[N48SamplerState class]]) s = [s n48GLMin:a max:b]; [self n48SetSampler:s index:i frag:YES]; }
- (void)setVertexSamplerStates:(const id __unsafe_unretained *)s withRange:(NSRange)r { for (NSUInteger k = 0; k < r.length; k++) [self n48SetSampler:s[k] index:r.location + k frag:NO]; }
- (void)setFragmentSamplerStates:(const id __unsafe_unretained *)s withRange:(NSRange)r { for (NSUInteger k = 0; k < r.length; k++) [self n48SetSampler:s[k] index:r.location + k frag:YES]; }

// ---- P5b helpers (only reached when the n48m-drawopt switch is ON) ----
- (void)n48NeedTex:(N48Texture *)t layout:(VkImageLayout)l {   // the body of needTex in n48PrepareDraw, verbatim
    if ([[t n48Base] n48IsIOS]) (void)n48_ios_touch(_cb, [t n48Base], YES, l == VK_IMAGE_LAYOUT_GENERAL, ^{   // A view is touched as its root   // 11h.6 / build 16 (P1): upload / flush outside the render pass (splits it if one is open)
        if (self->_inPass) { [self n48EndPass]; N48LOGR("render pass split: IOSurface texture %p uploaded", (__bridge void *)t); } });
    [_cb n48CBRead:t];
    if ([t n48DispImgOnly]) (void)[_cb n48IOFirstTouch:t];   // P6: retained for the command buffer, nothing to upload
    if (([[t n48Base] n48IsIOS] || [t n48DispImgOnly]) && l == VK_IMAGE_LAYOUT_GENERAL) { [_cb n48IOWritten:t]; [_cb n48DispNote:t bits:N48DF_W_COMPUTE pso:nil]; }
    [self n48Need:t layout:l];
}
_Static_assert(__builtin_types_compatible_p(VkImageLayout, unsigned) && sizeof(VkImageLayout) == 4, "n48_texmemo.h reads a VkImageLayout through an unsigned pointer");
_Static_assert(sizeof(((N48StageState *)0)->tex) / sizeof(void *) == N48TM_SLOTS, "one entry per texture slot");
- (void)n48EachTex:(const N48PB *)pb n:(uint32_t)n state:(const N48StageState *)st dev:(id)dev {   // n48_each_tex, with the callback inlined
    for (uint32_t i = 0; i < n; i++) {
        if (pb[i].type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE && pb[i].binding >= 32 && pb[i].binding < 160) {
            for (uint32_t k = 0; k < pb[i].count; k++) {
                uint32_t ix = pb[i].binding - 32 + k;
                // A regular GL binding is held by the command buffer. Check the live
                // layout even on a hit: an alias or attachment may have changed it.
                if (_glBindings && _gl92Draw && !pb[i].embedded.kind && ix < 128 && st->tex[ix]) {
                    __unsafe_unretained N48Texture *t = st->tex[ix];
                    unsigned stage = st == &_sf;
                    if (_glSample[stage] == t && [t layout] == _glSampleLayout[stage]) continue;
                    [self n48NeedTex:t layout:VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL];
                    VkImageLayout layout = [t n48GLCacheableLayout];
                    if (layout != VK_IMAGE_LAYOUT_UNDEFINED) {
                        _glSample[stage] = t;
                        _glSampleLayout[stage] = layout;
                    }
                    continue;
                }
                // n48_texmemo.h: the same visits in the same order, less those that would find the image in its layout and return.
                if (_tmOn && !_gl92Draw && !pb[i].embedded.kind && ix < N48TM_SLOTS) {
                    __unsafe_unretained N48Texture *u = st->tex[ix];
                    if (!u) { if (!_tmDummy) _tmDummy = n48_dummy_texture(dev); u = _tmDummy; if (!u) continue; }   // the dummy is never freed
                    n48tm_ent *e = &_tm[st == &_sf][ix];
                    const void *key = (__bridge const void *)u;
                    if (n48tm_current(e, key)) { _tmSkipped++; continue; }
                    if (!n48tm_known(e, key)) {
                        VkImageLayout want = VK_IMAGE_LAYOUT_UNDEFINED; const VkImageLayout *live = [u n48PlainSampleLayout:&want];
                        n48tm_note(e, key, live, want, (uint64_t)(uintptr_t)[u vkView]);
                    }
                    _tmVisited++;
                    [self n48NeedTex:u layout:VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL];
                    continue;
                }
                N48Texture *t = pb[i].embedded.kind ? n48eb_object(st, &pb[i], k) : (ix < 128 ? st->tex[ix] : nil);
                if (!t) t = n48_dummy_texture(dev); if (t) [self n48NeedTex:t layout:VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL]; }
        } else if (pb[i].type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE && pb[i].binding >= 480 && pb[i].binding < 608) {
            for (uint32_t k = 0; k < pb[i].count; k++) { uint32_t ix = pb[i].binding - 480 + k; N48Texture *t = pb[i].embedded.kind ? n48eb_object(st, &pb[i], k) : (ix < 128 ? st->tex[ix] : nil); if (t) [self n48NeedTex:t layout:VK_IMAGE_LAYOUT_GENERAL]; }
        }
    }
}
// Draw-local only. The vertex stage precedes the fragment stage, so Vulkan's
// dynamic offset order is the concatenation of the two reflected lists.
typedef struct {
    VkDescriptorSet sets[2];
    uint32_t first, count, ndyn, offsets[2 * N48DC_MAX_DYNAMIC];
} N48GLBinds;
// A snapshot is usable only with the still-bound, immutable set. Compare the
// real encoder slots (also covers indirect setters), not just calls to setBuffer:.
// Texture preparation and layout checks have already run for this draw.
static inline BOOL n48gl_try_stage(const N48GLDrawInfo *gl, unsigned s, const N48StageState *st,
                                   N48GLStageSnapshot *snap, n48dc_stage *bound, N48GLBinds *out) {
    const N48GLStagePlan *p = &gl->stage[s];
    if (snap->plan != p || !bound->valid || snap->set != bound->set) return NO;
    if (gl->sample[s] >= 0 && snap->texture != st->tex[gl->sample[s]]) return NO;
    if (p->sampler >= 0 && snap->sampler != st->smp[p->sampler]) return NO;
    uint32_t *offsets = out->offsets + out->ndyn;
    unsigned n = 0;
    BOOL changed = NO;
    for (unsigned i = 0; i < p->count; i++) {
        N48BufSlot sl = st->buf[p->slots[i]];
        if (snap->buffers[i] != sl.b) return NO;
        if (p->dynamic & (1u << i)) {
            if (sl.off > snap->limits[i] || (sl.off & (N48R.lim.minStorageBufferOffsetAlignment - 1))) return NO;
            changed |= bound->offsets[n] != sl.off;
            offsets[n++] = (uint32_t)sl.off;
        } else if (snap->limits[i] != sl.off) return NO;
    }
    if (changed) {
        if (!out->count) out->first = s;
        out->sets[out->count++] = (VkDescriptorSet)(uintptr_t)bound->set;
        out->ndyn += n;
        memcpy(bound->offsets, offsets, n * sizeof *offsets);
        bound->offsetRebinds++;
    }
    return YES;
}
static void n48gl_note_stage(const N48GLDrawInfo *gl, unsigned s, const N48StageState *st,
                              N48GLStageSnapshot *snap, const n48dc_stage *bound) {
    snap->plan = NULL;
    const N48GLStagePlan *p = &gl->stage[s];
    if (!bound->valid || !p->enabled || bound->ndyn != (unsigned)__builtin_popcount(p->dynamic)) return;
    if (gl->sample[s] >= 0) {
        snap->texture = st->tex[gl->sample[s]];
        if (!snap->texture || [snap->texture n48GLCacheableLayout] == VK_IMAGE_LAYOUT_UNDEFINED) return;
    }
    if (p->sampler >= 0) snap->sampler = st->smp[p->sampler];
    for (unsigned i = 0; i < p->count; i++) {
        N48BufSlot sl = st->buf[p->slots[i]];
        if (![sl.b n48GLStableBuffer]) return; // no heap activation or pending imports
        snap->buffers[i] = sl.b;
        if (p->dynamic & (1u << i)) {
            NSUInteger length = [sl.b length];
            if (length < p->ranges[i]) return;
            snap->limits[i] = MIN(length - p->ranges[i], UINT32_MAX);
        } else snap->limits[i] = sl.off;
    }
    snap->set = bound->set;
    snap->plan = p;
}
// One stage (idx 0 = vertex set, 1 = fragment set): reuse equal descriptor contents.
// A change to a dynamic offset only requires another vkCmdBindDescriptorSets.
// Decision (RADV, radv_cmd_buffer.c): radv_mark_descriptors_dirty() only does `descriptors_state->dirty |= descriptors_state->valid`: bound sets stay valid across vkCmdBindPipeline and are
// re-flushed by the next draw, so a skipped vkCmdBindDescriptorSets after a pipeline bind leaves RADV with valid state (and radv_bind_descriptor_sets itself skips an already-bound valid set).
// The key of this stage's set (n48_setcache.h), NO = this set is not kept. Every object in a slot is held by the command buffer since it was set.
- (BOOL)n48Key:(n48sc_key *)k stage:(int)idx pb:(const N48PB *)pb n:(uint32_t)n state:(const N48StageState *)st {
    if (n48rt_live) return NO;
    if (_piFor != _pso) { _pi = [_pso n48Info]; _piFor = _pso; }
    if (!_pi->plain || _pi->pb[idx] != pb) return NO;
    const uint64_t al = N48R.lim.minStorageBufferOffsetAlignment | N48R.lim.minUniformBufferOffsetAlignment; n48sc_begin(k, _pi->stage[idx]);
    for (uint32_t i = 0; i < n; i++) {
        const N48PB *p = &pb[i];
        if (p->embedded.kind) return NO;
        switch (p->type) {
        case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC: if (!p->moving) return NO; __attribute__((fallthrough));
        case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER: case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
            if (p->binding + p->count > 31u) return NO;   // Also the address table: it depends on every bound buffer
            for (uint32_t c = 0; c < p->count; c++) {
                const N48BufSlot sl = st->buf[p->binding + c]; if (!sl.b) { n48sc_push(k, 0); n48sc_push(k, 0); continue; }
                const uint64_t id = [sl.b n48KeyId]; if (!id || (sl.off & (al - 1))) return NO;   // An import still running, or an offset that needs an aligned copy
                n48sc_push(k, id); n48sc_push(k, p->moving && n48sc_moves(sl.off, [sl.b length], N48R.lim.minStorageBufferOffsetAlignment, N48R.lim.maxStorageBufferRange) ? N48SC_MOVES : (uint64_t)sl.off);
            }
            break;
        case VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
            if (p->binding < 32 || p->binding + p->count > 160u) return NO;
            for (uint32_t c = 0; c < p->count; c++) { __unsafe_unretained N48Texture *t = st->tex[p->binding - 32 + c]; n48sc_push(k, t ? [t uniqueIdentifier] : 0); }
            break;
        case VK_DESCRIPTOR_TYPE_SAMPLER:
            if (p->stat) break;   // Belongs to the pipeline
            if (p->binding < 160 || p->binding + p->count > 176u) return NO;
            for (uint32_t c = 0; c < p->count; c++) { __unsafe_unretained N48SamplerState *s = st->smp[p->binding - 160 + c]; n48sc_push(k, s ? [s n48KeyId] : 0); }
            break;
        default: return NO;   // Storage images, input attachments, texel buffers, acceleration structures
        }
    }
    n48sc_end(k); return !k->over;
}
- (BOOL)n48DcStage:(int)idx pb:(const N48PB *)pb n:(uint32_t)n state:(const N48StageState *)st dsl:(VkDescriptorSetLayout)dsl name:(const char *)nm cmd:(VkCommandBuffer)cmd pending:(N48GLBinds *)pending {
    n48dc_psig sig; n48dc_psig_begin(&sig, &_dc.st[idx], _dc.layout, (uint64_t)(uintptr_t)dsl);   // Built in the stage's spare buffer
    for (uint32_t i = 0; i < n; i++) {
        const N48PB *p = &pb[i];
        // Even an uncached set needs every dynamic slot, all before the textures.
        if (sig.over && p->binding >= N48DC_MAX_DYNAMIC) break;
        switch (p->type) {
        case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC: {
            N48BufSlot sl = st->buf[p->binding];  // GL reflection selects single bindings in 0..30
            if (p->moving) {   // n48_setcache.h. The same decision as in n48FillSet: the offset is in the set (and in the signature) or it goes with the bind
                const BOOL mv = _ksOn && sl.b && n48sc_moves(sl.off, [sl.b length], N48R.lim.minStorageBufferOffsetAlignment, N48R.lim.maxStorageBufferRange);
                n48dc_psig_push(&sig, sl.b ? (uint64_t)(uintptr_t)[sl.b vkBuffer] : 0); n48dc_psig_push(&sig, !sl.b ? 0 : mv ? N48SC_MOVES : (uint64_t)sl.off);
                if (sig.ndyn < N48DC_MAX_DYNAMIC) sig.offsets[sig.ndyn++] = mv ? (uint32_t)sl.off : 0;
                break;
            }
            n48dc_psig_dynamic(&sig, (uint64_t)(uintptr_t)[sl.b vkBuffer], sl.off, [sl.b length],
                               p->dynamicRange, N48R.lim.minStorageBufferOffsetAlignment);
            break;
        }
        case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER: case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
            // Metal 52 BEGIN sig_table: step E. A set with the address table depends on every bound buffer: it is never re-used.
            if (p->binding >= N48M3H_TABLE_FIRST) { sig.over = 1; break; }
            // Metal 52 END sig_table
            for (uint32_t k = 0; k < p->count; k++) { uint32_t ix = p->binding + k; N48BufSlot sl = ix < 31 ? st->buf[ix] : (N48BufSlot){ nil, 0 };
                n48dc_psig_push(&sig, sl.b ? (uint64_t)(uintptr_t)[sl.b vkBuffer] : 0); n48dc_psig_push(&sig, sl.b ? (uint64_t)sl.off : 0); }
            break;
        case VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER:
            for (uint32_t k=0;k<p->count;k++) {
                uint32_t ix=p->binding-480+k;
                N48Texture *t=p->embedded.kind ? n48eb_object(st,p,k) : (ix<128 ? st->tex[ix] : nil);
                n48dc_psig_push(&sig,(uint64_t)(uintptr_t)[t n48StorageBufferView]);
            }
            break;
        case VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER:
            for (uint32_t k=0;k<p->count;k++) { uint32_t ix=p->binding-32+k; N48Texture *t=ix<128 ? st->tex[ix] : nil;
                n48dc_psig_push(&sig,(uint64_t)(uintptr_t)[t n48GLBufferView]); }
            break;
        case VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
            if (_tmOn && !_gl92Draw && !p->embedded.kind) {   // The same words, without a reference and a message per texture (n48_texmemo.h: the view is fixed at creation)
                for (uint32_t k = 0; k < p->count; k++) { uint32_t ix = p->binding - 32 + k; __unsafe_unretained N48Texture *u = (p->binding >= 32 && ix < N48TM_SLOTS) ? st->tex[ix] : nil;
                    const void *key = (__bridge const void *)u; const n48tm_ent *e = u ? &_tm[idx][ix] : NULL;
                    n48dc_psig_push(&sig, (uint64_t)(uintptr_t)key); n48dc_psig_push(&sig, !u ? 0 : n48tm_known(e, key) ? e->view : (uint64_t)(uintptr_t)[u vkView]); }
                break;
            }
            for (uint32_t k = 0; k < p->count; k++) { uint32_t ix = p->binding - 32 + k; N48Texture *t = p->embedded.kind ? n48eb_object(st, p, k) : ((p->binding >= 32 && ix < 128) ? st->tex[ix] : nil);
                n48dc_psig_push(&sig, (uint64_t)(uintptr_t)(__bridge void *)t); n48dc_psig_push(&sig, t ? (uint64_t)(uintptr_t)[t vkView] : 0); }
            break;
        case VK_DESCRIPTOR_TYPE_SAMPLER:
            n48dc_psig_push(&sig, (uint64_t)(uintptr_t)p->stat);
            if (_tmOn && !_gl92Draw && !p->embedded.kind) {
                for (uint32_t k = 0; k < p->count; k++) { uint32_t ix = p->binding - 160 + k; __unsafe_unretained N48SamplerState *u = (p->binding >= 160 && ix < 16) ? st->smp[ix] : nil;
                    n48dc_psig_push(&sig, u ? (uint64_t)(uintptr_t)[u vkSampler] : 0); }
                break;
            }
            for (uint32_t k = 0; k < p->count; k++) { uint32_t ix = p->binding - 160 + k; N48SamplerState *sm = p->embedded.kind ? n48eb_object(st, p, k) : ((p->binding >= 160 && ix < 16) ? st->smp[ix] : nil);
                n48dc_psig_push(&sig, sm ? (uint64_t)(uintptr_t)[sm vkSampler] : 0); }
            break;
        case VK_DESCRIPTOR_TYPE_STORAGE_IMAGE: case VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT: {
            BOOL inp = p->type == VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
            for (uint32_t k = 0; k < p->count; k++) { uint32_t ix = p->binding - (inp ? 192 : 480) + k; N48Texture *t = !inp && p->embedded.kind ? n48eb_object(st, p, k) : ((p->binding >= (inp ? 192u : 480u) && ix < (inp ? 8u : 128u)) ? (inp ? st->att[ix] : st->tex[ix]) : nil);
                n48dc_psig_push(&sig, (uint64_t)(uintptr_t)(__bridge void *)t); n48dc_psig_push(&sig, t ? (uint64_t)(uintptr_t)(inp ? [t n48AttViewLevel:0] : [t n48StorageView]) : 0); }
            break; }
        default: sig.over = 1; break;   // unsupported type: let n48FillSet refuse it as before
        }
    }
    uint64_t set; int alreadyBound = 0;
    VkDescriptorSet s;
    if (n48dc_stage_lookup_p(&_dc.st[idx], &sig, &set, &alreadyBound)) {
        _dc.setsReused++;
        if (alreadyBound) return YES;
        s = (VkDescriptorSet)(uintptr_t)set;
    } else {
        s = VK_NULL_HANDLE; n48sc_key key; uint64_t gen = 0; BOOL own = NO;
        if (_ksOn && !sig.over && !_gl92Draw && [self n48Key:&key stage:idx pb:pb n:n state:st]) {
            [_cb n48Ser243];   // The fence serial first: from here on no pool of the cache can come back while this command buffer is alive
            s = n48ks_find(&key);
            if (s) _ksFound++; else { s = n48ks_new(dsl, &gen); own = s != VK_NULL_HANDLE; }
        }
        if (!s || own) {
            if (own) _ksBuilt++; else { s = [_cb n48AllocSet:dsl]; _ksOther++; }
            if (!s || ![_cb n48FillSet:s bindings:pb count:n state:st stage:nm moving:_ksOn]) { n48dc_stage_reset(&_dc.st[idx]); return NO; }
            if (own) n48ks_keep(&key, gen, s);
        }
        n48dc_stage_store_p(&_dc.st[idx], &sig, (uint64_t)(uintptr_t)s);
        _dc.setsAllocated++;
    }
    if (pending) {
        if (!pending->count) pending->first = (uint32_t)idx;
        pending->sets[pending->count++] = s;
        if (sig.ndyn) memcpy(pending->offsets + pending->ndyn, sig.offsets, sig.ndyn * sizeof(uint32_t));
        pending->ndyn += sig.ndyn;
    } else vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, [_pso layout], (uint32_t)idx, 1, &s, sig.ndyn, sig.offsets);
    return YES;
}
// A set filled without `moving:` has every offset in it; the bind still has to give one (zero) for each moving slot.
static const uint32_t n48ks_zero[N48DC_MAX_DYNAMIC];
static uint32_t n48ks_zeros(const N48PB *pb, uint32_t n) { uint32_t c = 0; for (uint32_t i = 0; i < n; i++) c += pb[i].moving; return c; }
// ---- draws ----
- (BOOL)n48PrepareDraw:(VkPrimitiveTopology)topo {
    const BOOL ok = [self n48PrepareDraw1:topo];
    if (n48dl_on()) [self n48DlDraw:ok];
    return ok;
}
- (void)n48DlDraw:(BOOL)ok {   // one line of the draw list
    char a[600] = "", t[5000] = "";
    for (uint32_t k = 0; k < _na + _nd && k < 9; k++) n48dl_tex(a, sizeof a, k < _na ? 'A' : 'D', (int)k, _tex[k]);
    for (int i = 0; i < 128; i++) n48dl_tex(t, sizeof t, 'f', i, _sf.tex[i]);
    for (int i = 0; i < 128; i++) n48dl_tex(t, sizeof t, 'v', i, _sv.tex[i]);
    const char *fn = _pso ? [_pso n48fdFrag] : "-", *vn = _pso ? [_pso n48VName] : "-";
    n48dl_put("D %05lx %d %s|%s n%lu%s ds%lu/%d st%lu/%lu%lu%lu m%x/%x r%u b%g/%g c%lu w%lu vp%g,%g,%gx%g,%g..%g %s%s\n", (unsigned long)(((uintptr_t)self >> 4) & 0xfffff), ok, fn, vn, (unsigned long)_dvc, a,
        _dsi.cmp, _dsi.write, _dsi.f.cmp, _dsi.f.fail, _dsi.f.dfail, _dsi.f.pass, _dsi.fRead, _dsi.fWrite, _sref[0], (double)_bias[0], (double)_bias[2], (unsigned long)_cull, (unsigned long)_wind,
        _vp.originX, _vp.originY, _vp.width, _vp.height, _vp.znear, _vp.zfar, _pso ? [_pso n48DlBlend].UTF8String : "", t);
}
- (BOOL)n48PrepareDraw1:(VkPrimitiveTopology)topo {
    // M65 (reviewer): NO pass split / barrier per draw for command buffers that use heap resources. Ordering accesses to aliased ranges of an
    // untracked heap is the application's job in Metal too, and every encoder here ends with a full memory barrier.
    // The checks below up to n48v_prepare, and those marked `!pi`, do nothing for a plain pipeline (N48PsoInfo).
    const N48PsoInfo *pi = NULL;
    if (_pdOn && _pso && !_ended && topo != VK_PRIMITIVE_TOPOLOGY_PATCH_LIST && !n48rt_live && !n48v_active()) {
        if (_piFor != _pso) { _pi = [_pso n48Info]; _piFor = _pso; }
        if (_pi->plain) pi = _pi;
    }
    if (pi) { if ([_cb n48Error]) return NO; }
    else {
    if (n48_m3_status() == N48M3_ENABLED && !n48_mesh_draw_allowed(self, _pso)) { [_cb n48Fail:@"Metal 60: mesh pipeline requires a mesh draw"]; return NO; }
    if (n48_m3_status() == N48M3_ENABLED && !n48_tess_draw_allowed(_pso,topo)) { [_cb n48Fail:@"Metal 67: patch draw/pipeline mismatch"]; return NO; }
    if (_ended) { [_cb n48Fail:@"draw after endEncoding"]; return NO; }
    if ([_cb n48Error]) return NO;
    if (!_pso) { [_cb n48Fail:@"draw without a render pipeline state"]; return NO; }
    { N48RenderPipelineState *r = [_pso n48Real];   // hot-swap: switch to the real pipeline BETWEEN draws; every accessor below then reads one coherent object
      if (r) { _pso = r; [_cb n48Retain:r]; N48LOGR("HOT-SWAP: render encoder now uses the real pipeline %p", (__bridge void *)r); } }
    if (n48v_active() && (!n48v_prepare(self,_pso,_cb,&_sv,0) || !n48v_prepare(self,_pso,_cb,&_sf,1))) return NO;
    }
    VkCullModeFlags cull = _vkCull;   // M92: mapped at state setters, no extra per-draw GL work
    VkFrontFace front = _wind == MTLWindingCounterClockwise ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE;   // both are window-space (y down) senses
    const N48GLDrawInfo *gl = _dcOn && _glBindings && _gl92Draw ? [_pso n48GLDrawInfo] : NULL;
    const BOOL plain = gl && N48DO.glBorrow;
    if (pi ? pi->dsVk != _dsVkFmt || pi->samples != _encSamples : [_pso n48DSVk] != _dsVkFmt || [_pso n48SampleCount] != _encSamples) {   // bundle 10: the pipeline's attachments must be the pass's (Metal validation; a Vulkan render-pass compatibility rule)
        [_cb n48Fail:[NSString stringWithFormat:@"the render pipeline's depth/stencil format (vk %d) or sample count (%u) differs from the pass's (vk %d, %u)", (int)[_pso n48DSVk], [_pso n48SampleCount], (int)_dsVkFmt, _encSamples]]; return NO; }
    uint32_t dk = [_pso n48DSKey:&_dsi];   // bundle 10: 0 for a colour-only pipeline
    uint32_t fkey = (uint32_t)front | (dk << 1);   // the last-answer cache compares (topology, cull, front, pso): the depth/stencil variant rides in the front word
    VkPipeline vkp;
    if (_n48spn) vkp = [_pso pipelineForTopology:topo cull:cull front:front ds:dk sp:_n48sp n:_n48spn];
    else if (_dcOn) {   // P5b item 3: the last (topology, cull, front, pso) -> VkPipeline answer skips pipelineForTopology's NSNumber / NSLock / NSDictionary
        uint64_t pp;
        if (n48dc_enc_pc_get(&_dc, (uint32_t)topo, (uint32_t)cull, fkey, (__bridge const void *)_pso, &pp)) vkp = (VkPipeline)(uintptr_t)pp;
        else { vkp = [_pso pipelineForTopology:topo cull:cull front:front ds:dk]; n48dc_enc_pc_put(&_dc, (uint32_t)topo, (uint32_t)cull, fkey, (__bridge const void *)_pso, (uint64_t)(uintptr_t)vkp); }
    } else vkp = [_pso pipelineForTopology:topo cull:cull front:front ds:dk];
    if (!vkp) { [_cb n48Fail:@"cannot build a pipeline variant for this draw"]; return NO; }
    const uint32_t *need = gl ? gl->need : pi ? pi->need : [_pso needBindings]; uint32_t nn = gl ? gl->nneed : pi ? pi->nneed : [_pso nNeed];
    for (uint32_t i = 0; i < nn; i++) if (need[i] != 31 && !_sv.buf[need[i]].b) {
        // LoL draws with a borrowed-layout pipeline (282/283) without binding that layout's buffers; failing the
        // whole command buffer lost every draw of the frame. For a borrowed layout: log what IS bound (first 40) and read zeros instead.
        if ([_pso n48Borrowed284] && n48_zero284_on()) {
            static _Atomic int told284; if (atomic_fetch_add(&told284, 1) < 40) {
                char m[512]; int o = 0;
                for (int q = 0; q < 31 && o < 480; q++) if (_sv.buf[q].b) o += snprintf(m + o, sizeof m - o, " %d:%lu+%lu", q, (unsigned long)[(id<MTLBuffer>)_sv.buf[q].b length], (unsigned long)_sv.buf[q].off);
                char nd[128]; int p = 0; for (uint32_t k = 0; k < nn && p < 110; k++) p += snprintf(nd + p, sizeof nd - p, " %u", need[k]);
                N48LOG("Metal 284: borrowed-layout draw: buffer %u not bound; layout needs:%s; bound vertex-stage buffers:%s", need[i], nd, o ? m : " none");
            }
            continue;
        }
        [_cb n48Fail:[NSString stringWithFormat:@"vertex buffer at index %u is read by the vertex descriptor but never bound", need[i]]]; return NO; }
    if (!pi && (!n48_rt_check(_pso,&_sv,0,_cb) || !n48_rt_check(_pso,&_sf,1,_cb))) return NO; // M72
    if (!pi && n48_rt_has_pipeline(_pso)) _dcOn=_ksOn=NO; // mutable table snapshots must be refreshed
    if (gl || pi) { // no embedded bindings in either stage of this PSO
        _sv.embedded = _sf.embedded = nil;
    } else if (![_cb n48ResolveEmbedded:[_pso pbV] count:[_pso npbV] state:&_sv] ||
               ![_cb n48ResolveEmbedded:[_pso pbF] count:[_pso npbF] state:&_sf]) return NO;
    __unsafe_unretained id dev = _devU;   // No retain / release of the device per draw (see _devU)
    if (gl) {
        for (unsigned s = 0; s < 2; ++s) {
            const int slot = gl->sample[s];
            if (slot == -1) continue;
            const N48StageState *st = s ? &_sf : &_sv;
            __unsafe_unretained N48Texture *t = slot >= 0 ? st->tex[slot] : nil;
            if (t && t == _glSample[s] && [t layout] == _glSampleLayout[s]) continue;
            [self n48EachTex:gl->pb[s] n:gl->n[s] state:st dev:dev];
        }
    } else if (pi) {
        [self n48EachTex:pi->pb[0] n:pi->n[0] state:&_sv dev:dev];
        [self n48EachTex:pi->pb[1] n:pi->n[1] state:&_sf dev:dev];
    } else if (_dcOn) {   // P5b item 5: the same visit as n48_each_tex, as a plain loop (no heap-copied block)
        [self n48EachTex:[_pso pbV] n:[_pso npbV] state:&_sv dev:dev];
        [self n48EachTex:[_pso pbF] n:[_pso npbF] state:&_sf dev:dev];
    } else {
    // The block is made only on this path. Defined at function scope it was copied to the heap (ARC: objc_retainBlock) and released
    // on EVERY draw although the P5b path never calls it: _Block_copy / _Block_release were 17 % of n48PrepareDraw in Euro Truck Simulator 2.
    void (^needTex)(N48Texture *, VkImageLayout) = ^(N48Texture *t, VkImageLayout l) {
        if ([[t n48Base] n48IsIOS]) (void)n48_ios_touch(self->_cb, [t n48Base], YES, l == VK_IMAGE_LAYOUT_GENERAL, ^{   // A view is touched as its root   // 11h.6 / build 16 (P1): upload / flush outside the render pass (splits it if one is open)
            if (self->_inPass) { [self n48EndPass]; N48LOGR("render pass split: IOSurface texture %p uploaded", (__bridge void *)t); } });
        [self->_cb n48CBRead:t];   // Stage 0b: sampled (or storage-accessed) by a render draw
        if ([t n48DispImgOnly]) (void)[self->_cb n48IOFirstTouch:t];   // P6: retained for the command buffer, nothing to upload
        if (([[t n48Base] n48IsIOS] || [t n48DispImgOnly]) && l == VK_IMAGE_LAYOUT_GENERAL) { [self->_cb n48IOWritten:t]; [self->_cb n48DispNote:t bits:N48DF_W_COMPUTE pso:nil]; }   // a storage-image write from a render pass
        [self n48Need:t layout:l];
    };
    n48_each_tex([_pso pbV], [_pso npbV], &_sv, dev, needTex);
    n48_each_tex([_pso pbF], [_pso npbF], &_sf, dev, needTex);
    }
    // M58: indirect resources have no stage binding to visit. Re-prepare every declared texture at every draw.
    // End the pass before barriers even for GENERAL -> GENERAL: shader writes need memory dependencies too.
    if ((!pi || _m3Uses) && n48_m3_status() == N48M3_ENABLED && ([_pso n48Heap] || _m3Uses.count)) {
        // Reviewer: only a declared shader WRITE needs the pass ended and a memory dependency before every draw. Read-only declarations
        // split the pass only where a layout really changes (n48Need:layout:), so ordinary heap draws stay in one render pass.
        if (_m3Write) { if (_inPass) [self n48EndPass]; n48_full_barrier([_cb vk]); }
        const BOOL prep = _m3Dirty || _m3Write; _m3Dirty = NO;
        if (prep) for (id r in _m3Uses) if ([r isKindOfClass:[N48Texture class]]) {
            N48Texture *t = r; BOOL att = NO;
            for (uint32_t i = 0; i < _na + _nd; i++) if ([t n48Base] == [_tex[i] n48Base]) att = YES;
            if (att) { N48_ONCE("Metal 3 heap texture aliases an active render attachment; feedback is unsupported, the declaration is skipped"); continue; }
            VkImageLayout l = ([[_m3Uses objectForKey:r] unsignedIntegerValue] & MTLResourceUsageWrite) ? VK_IMAGE_LAYOUT_GENERAL : n48_m3_sample_layout(t);
            [self n48NeedTex:t layout:l];
        }
        if ([_cb n48Error]) return NO;
    }
    if ((pi ? NO : [_pso fetch]) != _fetch) {   // 11e-2: framebuffer-fetch draws need the input-attachment render-pass shape; a change of shape is a pass split (LOAD continuation)
        if ([_pso fetch] && [_pso fetchMax] >= _na) { [_cb n48Fail:[NSString stringWithFormat:@"pipeline reads [[color(%u)]] but the encoder has %u colour attachment(s)", [_pso fetchMax], _na]]; return NO; }
        if (_inPass) { [self n48EndPass]; N48LOGR("render pass split: framebuffer fetch %s", [_pso fetch] ? "on" : "off"); }
        _fetch = [_pso fetch];
    }
    if (!pi || !_inPass) [self n48BeginPass];
    if ([_cb n48Error]) return NO;
    if (!pi || _occ) [self n48OccDraw];   // build 18 (P2): the first draw after a visibility mode / offset change (or pass split) begins its query interval
    // Whether an attachment has a shadow or is a display surface is fixed when the texture is made, and the attachments when the encoder is
    if (!_attState) { _attState = 1; for (uint32_t i = 0; i < _na; i++) if ([_tex[i] n48Shadow] || [_tex[i] n48IsDisp]) _attState = 2; }
    if (!pi || _attState != 1) {
    for (uint32_t i = 0; i < _na; i++) {   // The rows this draw can write in a shadow attachment (viewport x scissor)
        struct n48sh_e *se_ = [_tex[i] n48Shadow];
        if (se_) { const n48df_rect_t rs_ = n48df_draw_rect(_vp.originX, _vp.originY, _vp.width, _vp.height, (int64_t)_sr.x, (int64_t)_sr.y, (int64_t)_sr.width, (int64_t)_sr.height, _w, _h); [_cb n48SHRows:se_ y0:rs_.y0 y1:rs_.y1]; }
    }
    {   // native #12 P1/D1: this draw writes a display surface; GPUPass = CoreDisplay's final display pass, ColorFill = a fill, anything else a SkyLight composite
        BOOL anyd = NO; for (uint32_t i = 0; i < _na; i++) if ([_tex[i] n48IsDisp]) anyd = YES;
        if (anyd) {
            N48Texture *src = nil;   // the first IOSurface texture this draw samples in the fragment stage
            const N48PB *pbf = [_pso pbF]; uint32_t npf = [_pso npbF];
            for (uint32_t i = 0; i < npf && !src; i++) if (pbf[i].type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE && pbf[i].binding >= 32 && pbf[i].binding < 160)
                for (uint32_t k = 0; k < pbf[i].count && !src; k++) { uint32_t ix = pbf[i].binding - 32 + k; N48Texture *tt = ix < 128 ? _sf.tex[ix] : nil; if (tt && [[tt n48Base] n48IsIOS]) src = [tt n48Base]; }
            uint32_t bits = n48df_draw_bits([_pso n48FName]);
            n48df_rect_t rc = n48df_draw_rect(_vp.originX, _vp.originY, _vp.width, _vp.height, (int64_t)_sr.x, (int64_t)_sr.y, (int64_t)_sr.width, (int64_t)_sr.height, _w, _h);
            for (uint32_t i = 0; i < _na; i++) if ([_tex[i] n48IsDisp]) {
                BOOL clr = (_clrm >> i) & 1u; if (clr && (bits & (N48DF_W_DRAW_FINAL | N48DF_W_DRAW_COMP))) _clrm &= ~(1u << i); else clr = NO;
                [_cb n48DispNote:_tex[i] bits:bits pso:_pso];
                [_cb n48DispDraw:_tex[i] bits:bits rect:rc w:_w h:_h clear:clr src:src vp:_vp sc:_sr];
            }
            static _Atomic int vlog;   // D1 sample of the first 30 display draws: viewport, scissor, vertex count, and the first 32 bytes of the first bound vertex-stage buffer (the extents may live in vertex data)
            if (atomic_load(&vlog) < 30 && atomic_fetch_add(&vlog, 1) < 30) {
                const uint8_t *vb = NULL; uint32_t vbi = 0;
                for (uint32_t i = 0; i < 31 && !vb; i++) if (_sv.buf[i].b) { const uint8_t *c = (const uint8_t *)[_sv.buf[i].b contents]; if (c) { vb = c + _sv.buf[i].off; vbi = i; } }
                char hx[200]; hx[0] = 0; if (vb) for (int k = 0; k < 8; k++) { float f; uint32_t u; memcpy(&u, vb + 4 * k, 4); memcpy(&f, &u, 4); size_t l = strlen(hx); snprintf(hx + l, sizeof hx - l, "%s%08x(%g)", k ? " " : "", u, (double)f); }
                N48LOG("scanout: DRAW sample #%d: %s/%s count %lu viewport %.1f,%.1f %.1fx%.1f scissor %lu,%lu %lux%lu -> rect [%d,%d)-[%d,%d); source texture: %s id %u %lux%lu; vertex buffer %u words: %s",
                    atomic_load(&vlog), [_pso n48VName], [_pso n48FName], (unsigned long)_dvc, _vp.originX, _vp.originY, _vp.width, _vp.height, (unsigned long)_sr.x, (unsigned long)_sr.y, (unsigned long)_sr.width, (unsigned long)_sr.height,
                    rc.x0, rc.y0, rc.x1, rc.y1, src ? ([src n48IsDisp] ? "display surface" : "IOSurface") : "none", src && [src n48IOSRef] ? IOSurfaceGetID([src n48IOSRef]) : 0, src ? (unsigned long)src.width : 0UL, src ? (unsigned long)src.height : 0UL, vbi, vb ? hx : "(none or private)");
            }
        }
    }
    }
    VkCommandBuffer cmd = [_cb vk];
    if (_fetch) {   // earlier draws' colour writes must be visible to this draw's input-attachment reads (self-dependency of the pass)
        VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_INPUT_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT };
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                             VK_DEPENDENCY_BY_REGION_BIT, 1, &mb, 0, NULL, 0, NULL);
    }
    VkBuffer packedVB = VK_NULL_HANDLE;
    NSUInteger base = 0;
    if (_dcOn && gl && gl->packed && !_n48spn) {
        N48GLPacked *pack = gl->packed;
        __unsafe_unretained N48Buffer *b = _sv.buf[need[0]].b;
        base = _sv.buf[need[0]].off;
        uint32_t i = 1;
        for (; i < nn; i++) {
            N48BufSlot sl = _sv.buf[need[i]];
            if (sl.b != b) break;
            base = MIN(base, sl.off);
        }
        if (i == nn && (packedVB = [b n48GLStableBuffer])) {
            if (!atomic_load_explicit(&pack->ready, memory_order_acquire)) {
                uint32_t delta[N48_GL_SLOTS];
                for (i = 0; i < nn; i++) {
                    NSUInteger d = _sv.buf[need[i]].off - base;
                    if (d >= gl->packStride) break;
                    delta[i] = (uint32_t)d;
                }
                if (i == nn) [_pso n48Pack:delta original:vkp topo:topo cull:cull front:front ds:dk];
                else packedVB = VK_NULL_HANDLE;
            }
            if (packedVB && pack->original == vkp && pack->pipeline) {
                for (i = 0; i < nn; i++) if (_sv.buf[need[i]].off - base != pack->delta[i]) break;
                if (i == nn) vkp = pack->pipeline;
                else packedVB = VK_NULL_HANDLE;
            } else packedVB = VK_NULL_HANDLE;
        }
    }
    if (_dcOn) {   // P5b item 2: RADV's radv_CmdBindPipeline re-marks descriptors dirty and re-binds dynamic state even for the same pipeline; viewport / scissor / blend are set below every draw anyway
        _dc.draws++;
        if (!n48dc_enc_pipe_same(&_dc, (uint64_t)(uintptr_t)vkp)) vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vkp);
    } else
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vkp);
    VkViewport vp = { (float)_vp.originX, (float)(_vp.originY + _vp.height), (float)_vp.width, -(float)_vp.height, (float)_vp.znear, (float)_vp.zfar };
    VkRect2D sc = { { (int32_t)_sr.x, (int32_t)_sr.y }, { (uint32_t)_sr.width, (uint32_t)_sr.height } };
    // Dynamic state and vertex buffers are set only when they differ from what this render pass last set (the cache
    // is forgotten with the bound pipeline: new pass, barrier, meta operation; stencil/bias also when another pipeline is bound). Euro Truck
    // Simulator 2 sends ~3800 draws a frame with mostly the same viewport, scissor, blend constants and vertex buffers; every vkCmdSet* made
    // RADV re-emit the graphics state. Off: /private/tmp/n48m-nodyncache (latched per process).
    const BOOL dyc = _dcOn && n48_dyncache_on();
    { const float vpf[6] = { vp.x, vp.y, vp.width, vp.height, vp.minDepth, vp.maxDepth }; const int32_t scv[4] = { sc.offset.x, sc.offset.y, (int32_t)sc.extent.width, (int32_t)sc.extent.height };
      if (!dyc || n48dc_dyn_changed(&_dc, vpf, scv, _blend)) { vkCmdSetViewport(cmd, 0, 1, &vp); vkCmdSetScissor(cmd, 0, 1, &sc); vkCmdSetBlendConstants(cmd, _blend); } }
    if (plain ? gl->hasDS : pi ? pi->hasDS : [_pso n48HasDS]) {   // bundle 10: the dynamic depth/stencil state (masks and reference per face; the bias when the pipeline has depth)
        const uint32_t dsv[6] = { _dsi.fRead, _dsi.bRead, _dsi.fWrite, _dsi.bWrite, _sref[0], _sref[1] };
        if (!dyc || n48dc_ds_changed(&_dc, dsv)) {
        vkCmdSetStencilCompareMask(cmd, VK_STENCIL_FACE_FRONT_BIT, _dsi.fRead); vkCmdSetStencilCompareMask(cmd, VK_STENCIL_FACE_BACK_BIT, _dsi.bRead);
        vkCmdSetStencilWriteMask(cmd, VK_STENCIL_FACE_FRONT_BIT, _dsi.fWrite); vkCmdSetStencilWriteMask(cmd, VK_STENCIL_FACE_BACK_BIT, _dsi.bWrite);
        vkCmdSetStencilReference(cmd, VK_STENCIL_FACE_FRONT_BIT, _sref[0]); vkCmdSetStencilReference(cmd, VK_STENCIL_FACE_BACK_BIT, _sref[1]);
        }
        if ((plain ? gl->hasDepth : pi ? pi->hasDepth : [_pso n48HasDepth]) && (!dyc || n48dc_bias_changed(&_dc, _bias))) vkCmdSetDepthBias(cmd, _bias[0], _bias[1], _bias[2]);
    }
    // GLD often uses four consecutive slots for attributes of one packed VBO.
    // Coalesce only runs of changed bindings; never cover a hole or a cache hit.
    if (packedVB) {
        _glPackedDraws++; _glPackedSlots += nn - 1;
        if (_ptq) _ptVB[[_sv.buf[need[0]].b n48PTDomain]] += _dvc * nn;
        if (!dyc || n48dc_vb_changed(&_dc, need[0], (uint64_t)(uintptr_t)packedVB, base)) {
            VkDeviceSize offset = base;
            vkCmdBindVertexBuffers(cmd, need[0], 1, &packedVB, &offset);
        }
        nn = 0;
    }
    const BOOL batchVB = _glBindings && _gl92Draw && nn > 1;
    VkBuffer buffers[32]; VkDeviceSize offsets[32]; uint32_t first = 0, count = 0;
    __unsafe_unretained N48Buffer *last = nil;
    VkBuffer stable = VK_NULL_HANDLE;
    for (uint32_t i = 0; i < nn; i++) {
        __unsafe_unretained N48Buffer *b; NSUInteger off;
        if (need[i] == 31) { b = n48_dummy_buffer(dev); off = 0; if (!b) { [_cb n48Fail:@"no dummy buffer"]; return NO; } [_cb n48Retain:b]; }
        else if (!_sv.buf[need[i]].b) { b = n48_zero284(dev); off = 0; if (!b) { [_cb n48Fail:@"no zero buffer (284)"]; return NO; } [_cb n48Retain:b]; }   // borrowed layout only, checked above
        else { b = _sv.buf[need[i]].b; off = _sv.buf[need[i]].off; }
        if (batchVB && last != b) { last = b; stable = [b n48GLStableBuffer]; }
        VkBuffer vb = stable ?: [b vkBuffer]; VkDeviceSize vo = off;
        if (_ptq && _gl92Draw) _ptVB[[b n48PTDomain]] += _dvc;
        if (dyc && !n48dc_vb_changed(&_dc, need[i], (uint64_t)(uintptr_t)vb, (uint64_t)vo)) continue;
        if (!batchVB) { vkCmdBindVertexBuffers(cmd, need[i], 1, &vb, &vo); continue; }
        if (count && (need[i] != first + count || count == 32)) {
            vkCmdBindVertexBuffers(cmd, first, count, buffers, offsets); count = 0;
        }
        if (!count) first = need[i];
        buffers[count] = vb; offsets[count++] = vo;
    }
    if (count) vkCmdBindVertexBuffers(cmd, first, count, buffers, offsets);
    // Metal 52 BEGIN draw_heap: step E. A pipeline that reads the heap gets the device's heap set as set 2.
    if (!pi && [_pso n48Heap]) { const VkDescriptorSet hs_ = N48M3H.set; vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, [_pso layout], N48M3H_SET, 1, &hs_, 0, NULL); }
    // Metal 52 END draw_heap
    if (_dcOn) {   // P5b item 1: re-use the stage's descriptor set while the slots its layout reads are unchanged
        if (gl) {
            n48dc_enc_layout(&_dc, (uint64_t)(uintptr_t)gl->layout);
            N48GLBinds binds; binds.count = binds.ndyn = 0;
            N48GLBinds *pending = N48DO.glRecord && gl->n[0] && gl->n[1] ? &binds : NULL;
            for (unsigned s = 0; s < 2; s++) {
                if (!gl->n[s]) continue;
                const N48StageState *st = s ? &_sf : &_sv;
                BOOL fast = pending && gl->stage[s].enabled && !n48v_active();
                unsigned before = binds.count;
                if (fast && n48gl_try_stage(gl, s, st, &_glStages[s], &_dc.st[s], pending)) {
                    _dc.setsReused++;
                    _glStageHits++;
                    _glStageClean += before == binds.count;
                    continue;
                }
                if (![self n48DcStage:s pb:gl->pb[s] n:gl->n[s] state:st dsl:gl->dsl[s]
                                 name:s ? "fragment" : "vertex" cmd:cmd pending:pending]) return NO;
                if (fast) n48gl_note_stage(gl, s, st, &_glStages[s], &_dc.st[s]);
            }
            if (binds.count) {
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, gl->layout, binds.first, binds.count, binds.sets, binds.ndyn, binds.offsets);
                _glCombined += binds.count == 2;
            }
            return YES;
        }
        if (pi) {
            n48dc_enc_layout(&_dc, (uint64_t)(uintptr_t)pi->layout);
            if (pi->n[0] && ![self n48DcStage:0 pb:pi->pb[0] n:pi->n[0] state:&_sv dsl:pi->dsl[0] name:"vertex" cmd:cmd pending:NULL]) return NO;
            if (pi->n[1] && ![self n48DcStage:1 pb:pi->pb[1] n:pi->n[1] state:&_sf dsl:pi->dsl[1] name:"fragment" cmd:cmd pending:NULL]) return NO;
            return YES;
        }
        n48dc_enc_layout(&_dc, (uint64_t)(uintptr_t)[_pso layout]);
        if ([_pso npbV] && ![self n48DcStage:0 pb:[_pso pbV] n:[_pso npbV] state:&_sv dsl:[_pso dsl:0] name:"vertex" cmd:cmd pending:NULL]) return NO;
        if ([_pso npbF] && ![self n48DcStage:1 pb:[_pso pbF] n:[_pso npbF] state:&_sf dsl:[_pso dsl:1] name:"fragment" cmd:cmd pending:NULL]) return NO;
        return YES;
    }
    if ([_pso npbV]) {
        VkDescriptorSet s = [_cb n48AllocSet:[_pso dsl:0]]; if (!s || ![_cb n48FillSet:s bindings:[_pso pbV] count:[_pso npbV] state:&_sv stage:"vertex"]) return NO;
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, [_pso layout], 0, 1, &s, n48ks_zeros([_pso pbV], [_pso npbV]), n48ks_zero);
    }
    if ([_pso npbF]) {
        VkDescriptorSet s = [_cb n48AllocSet:[_pso dsl:1]]; if (!s || ![_cb n48FillSet:s bindings:[_pso pbF] count:[_pso npbF] state:&_sf stage:"fragment"]) return NO;
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, [_pso layout], 1, 1, &s, n48ks_zeros([_pso pbF], [_pso npbF]), n48ks_zero);
    }
    return YES;
}
// M59: no argument readback, no guessed CPU counts, including zero-count GPU commands.
- (void)drawPrimitives:(MTLPrimitiveType)t indirectBuffer:(id)buffer indirectBufferOffset:(NSUInteger)offset {
    if (_amp263n > 1 && !_amp263in) { [self n48Amp263Replay:^{ [self drawPrimitives:t indirectBuffer:buffer indirectBufferOffset:offset]; }]; return; }
    if (_ended || [_cb n48Error]) { if (_ended) [_cb n48Fail:@"indirect draw after endEncoding"]; return; }
    if (!n48_indirect_buffer(_cb,buffer,offset,0)) return;
    N48RenderPipelineState *real=[_pso n48Real]; if (real) { _pso=real; [_cb n48Retain:real]; }
    if (![_pso n48IndirectReady]) { [_cb n48Fail:@"indirect draw requires a real render pipeline with no unprovided push constants"]; return; }
    if (n48i_draw((unsigned)t,N48R.indirectFirstInstance,n48_DrawIndirect!=NULL,1)!=N48I_GPU || (NSUInteger)t>4) {
        [_cb n48Fail:@"indirect draw needs a public primitive type, drawIndirectFirstInstance and the Vulkan entry point"]; return;
    }
    // Reviewer: no pass split and no barrier per indirect draw. Whatever wrote the arguments did so in an earlier encoder, and every
    // encoder ends with a full memory barrier (shader / transfer writes -> INDIRECT_COMMAND_READ); inside a render pass nothing can.
    _dvc=0; // GPU count unknown: instrumentation only; never a draw skip decision
    if ([self n48PrepareDraw:n48_topo(t)]) n48_DrawIndirect([_cb vk],[(N48Buffer *)buffer vkBuffer],offset,1,sizeof(VkDrawIndirectCommand));
}
- (void)drawIndexedPrimitives:(MTLPrimitiveType)t indexType:(MTLIndexType)it indexBuffer:(id)ib indexBufferOffset:(NSUInteger)off indirectBuffer:(id)buffer indirectBufferOffset:(NSUInteger)offset {
    if (_amp263n > 1 && !_amp263in) { [self n48Amp263Replay:^{ [self drawIndexedPrimitives:t indexType:it indexBuffer:ib indexBufferOffset:off indirectBuffer:buffer indirectBufferOffset:offset]; }]; return; }
    if (_ended || [_cb n48Error]) { if (_ended) [_cb n48Fail:@"indirect indexed draw after endEncoding"]; return; }
    if (!n48_indirect_buffer(_cb,buffer,offset,1)) return;
    N48RenderPipelineState *real=[_pso n48Real]; if (real) { _pso=real; [_cb n48Retain:real]; }
    if (![_pso n48IndirectReady]) { [_cb n48Fail:@"indirect draw requires a real render pipeline with no unprovided push constants"]; return; }
    if (![ib isKindOfClass:[N48Buffer class]] || [ib device]!=[_cb device] || (NSUInteger)it>1 || !n48i_index([ib length],off,(unsigned)it)) {
        [_cb n48Fail:@"indirect indexed draw needs this device's index buffer and a bounded index-aligned offset/type"]; return;
    }
    if (n48i_draw((unsigned)t,N48R.indirectFirstInstance,n48_DrawIndexedIndirect!=NULL,1)!=N48I_GPU || (NSUInteger)t>4) {
        [_cb n48Fail:@"indirect indexed draw needs a public primitive type, drawIndirectFirstInstance and the Vulkan entry point"]; return;
    }
    [_cb n48Retain:ib];
    _dvc=0;   // reviewer: no pass split per indirect draw (see the non-indexed variant)
    if (![self n48PrepareDraw:n48_topo(t)]) return;
    vkCmdBindIndexBuffer([_cb vk],[(N48Buffer *)ib vkBuffer],off,it==MTLIndexTypeUInt32?VK_INDEX_TYPE_UINT32:VK_INDEX_TYPE_UINT16);
    n48_DrawIndexedIndirect([_cb vk],[(N48Buffer *)buffer vkBuffer],offset,1,sizeof(VkDrawIndexedIndirectCommand));
}
- (void)drawPrimitives:(MTLPrimitiveType)t vertexStart:(NSUInteger)s vertexCount:(NSUInteger)c instanceCount:(NSUInteger)ic baseInstance:(NSUInteger)bi {
    if (_amp263n > 1 && !_amp263in) { [self n48Amp263Replay:^{ [self drawPrimitives:t vertexStart:s vertexCount:c instanceCount:ic baseInstance:bi]; }]; return; }
    _dvc = c * (ic ? ic : 1);
    if ([self n48PrepareDraw:n48_topo(t)]) { vkCmdDraw([_cb vk], (uint32_t)c, (uint32_t)ic, (uint32_t)s, (uint32_t)bi); if (_pbOn) [self n48Probe]; }
}
// The pixel probe after one draw (see n48pb_on). The pass is ended; the next draw continues it (loads what was stored).
- (void)n48Probe {
    if (!n48pb_on() || _ended || !_inPass || [_cb n48Error] || !_na || !_tex[0] || _w < 1280u) return;
    const char *fn = _pso ? [_pso n48fdFrag] : "-";
    const BOOL sel = n48pb_fs[0] != 0;
    if (sel) { const char *q = strstr(fn, "_main_"); q = q ? q + 6 : fn; if (strncmp(q, n48pb_fs, strlen(n48pb_fs)) != 0) return; }
    [self n48EndPass];
    NSString *lb = [NSString stringWithFormat:@"D:%s|%s:draw=%u", fn, _pso ? [_pso n48VName] : "-", (unsigned)_dc.draws];
    // The raster / depth state of a selected draw, in the log (what the game asked for: compare function, depth write, bias, cull, winding)
    if (sel) N48LOG("probe state: draw %u %s | %s: depth compare %lu write %d, bias %g clamp %g slope %g, cull %lu winding %lu raster 0x%x, viewport %g,%g %gx%g z %g..%g, scissor %lu,%lu %lux%lu, stencil ref %u/%u, vertices %lu",
        (unsigned)_dc.draws, fn, _pso ? [_pso n48VName] : "-", _dsi.cmp, _dsi.write, (double)_bias[0], (double)_bias[1], (double)_bias[2], (unsigned long)_cull, (unsigned long)_wind, (unsigned)_m145Raster,
        _vp.originX, _vp.originY, _vp.width, _vp.height, _vp.znear, _vp.zfar, (unsigned long)_sr.x, (unsigned long)_sr.y, (unsigned long)_sr.width, (unsigned long)_sr.height, _sref[0], _sref[1], (unsigned long)_dvc);
    n48fd_dump_x(_cb, _tex[0], _fdLvl[0], _fdSlc[0], 'a', 0, lb, n48pb_rc, YES);
    if (sel) for (int i = 0; i < 128; i++) { N48Texture *ft = _sf.tex[i]; if (!ft) continue; BOOL att = NO; for (uint32_t k = 0; k < _na + _nd && k < 9; k++) att |= (_tex[k] == ft);
        if (!att) { n48fd_dump_x(_cb, ft, 0, 0, 't', i, lb, NULL, YES); n48pb_depthdump(_cb, ft, i, lb); } }
    if (sel) { n48_full_barrier([_cb vk]);
        for (int i = 0; i < 31; i++) { n48pb_bufdump(_cb, _sv.buf[i].b, _sv.buf[i].off, 'v', i, lb); n48pb_bufdump(_cb, _sf.buf[i].b, _sf.buf[i].off, 'f', i, lb); } }
    n48_full_barrier([_cb vk]);
}
- (void)drawPrimitives:(MTLPrimitiveType)t vertexStart:(NSUInteger)s vertexCount:(NSUInteger)c { [self drawPrimitives:t vertexStart:s vertexCount:c instanceCount:1 baseInstance:0]; }
- (void)drawPrimitives:(MTLPrimitiveType)t vertexStart:(NSUInteger)s vertexCount:(NSUInteger)c instanceCount:(NSUInteger)ic { [self drawPrimitives:t vertexStart:s vertexCount:c instanceCount:ic baseInstance:0]; }
- (void)drawIndexedPrimitives:(MTLPrimitiveType)t indexCount:(NSUInteger)c indexType:(MTLIndexType)it indexBuffer:(id)ib indexBufferOffset:(NSUInteger)off instanceCount:(NSUInteger)ic baseVertex:(NSInteger)bv baseInstance:(NSUInteger)bi {
    if (_amp263n > 1 && !_amp263in) { [self n48Amp263Replay:^{ [self drawIndexedPrimitives:t indexCount:c indexType:it indexBuffer:ib indexBufferOffset:off instanceCount:ic baseVertex:bv baseInstance:bi]; }]; return; }
    if (![ib isKindOfClass:[N48Buffer class]]) { [_cb n48Fail:@"drawIndexedPrimitives: index buffer is not an N48Buffer"]; return; }
    NSUInteger isz = it == MTLIndexTypeUInt32 ? 4 : 2;
    if (off % isz) { [_cb n48Fail:@"index buffer offset is not a multiple of the index size"]; return; }
    _dvc = c * (ic ? ic : 1);
    if (![self n48PrepareDraw:n48_topo(t)]) return;
    { VkBuffer ivb = [(N48Buffer *)ib vkBuffer];   // The same index buffer at the same offset is neither retained nor bound again in this pass
      if (_ptq && _gl92Draw) _ptIB[[(N48Buffer *)ib n48PTDomain]] += _dvc;
      if (!(_dcOn && n48_dyncache_on()) || n48dc_ib_changed(&_dc, (uint64_t)(uintptr_t)ivb, (uint64_t)off, (uint32_t)it)) {
          [_cb n48Retain:ib];
          vkCmdBindIndexBuffer([_cb vk], ivb, off, it == MTLIndexTypeUInt32 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16); } }
    vkCmdDrawIndexed([_cb vk], (uint32_t)c, (uint32_t)ic, 0, (int32_t)bv, (uint32_t)bi);
    if (_pbOn) [self n48Probe];
}
- (void)drawIndexedPrimitives:(MTLPrimitiveType)t indexCount:(NSUInteger)c indexType:(MTLIndexType)it indexBuffer:(id)ib indexBufferOffset:(NSUInteger)off instanceCount:(NSUInteger)ic {
    [self drawIndexedPrimitives:t indexCount:c indexType:it indexBuffer:ib indexBufferOffset:off instanceCount:ic baseVertex:0 baseInstance:0];
}
- (void)drawIndexedPrimitives:(MTLPrimitiveType)t indexCount:(NSUInteger)c indexType:(MTLIndexType)it indexBuffer:(id)ib indexBufferOffset:(NSUInteger)off {
    [self drawIndexedPrimitives:t indexCount:c indexType:it indexBuffer:ib indexBufferOffset:off instanceCount:1 baseVertex:0 baseInstance:0];
}
- (void)endEncoding {
    if (_ended) return;
    if (!_begun && ![_cb n48Error]) [self n48BeginPass];   // a clear-only encoder still has to run its load action
    _ended = YES;
    if (_dcOn) {   // P5b: fold this encoder's counters into the device totals
        if (_ksOn) { atomic_fetch_add_explicit(&N48KS.found, _ksFound, memory_order_relaxed); atomic_fetch_add_explicit(&N48KS.built, _ksBuilt, memory_order_relaxed); atomic_fetch_add_explicit(&N48KS.other, _ksOther, memory_order_relaxed); }
        if (_tmOn) { atomic_fetch_add_explicit(&N48DO.texSkipped, _tmSkipped, memory_order_relaxed); atomic_fetch_add_explicit(&N48DO.texVisited, _tmVisited, memory_order_relaxed); }
        atomic_fetch_add(&N48DO.draws, _dc.draws); atomic_fetch_add(&N48DO.setsReused, _dc.setsReused); atomic_fetch_add(&N48DO.setsAlloc, _dc.setsAllocated);
        uint64_t rebinds = _dc.st[0].offsetRebinds + _dc.st[1].offsetRebinds;
        if (rebinds) atomic_fetch_add(&N48DO.offsetRebinds, rebinds);
        if (_glCombined) atomic_fetch_add_explicit(&N48DO.combinedBinds, _glCombined, memory_order_relaxed);
        if (_glStageHits) {
            atomic_fetch_add_explicit(&N48DO.stageHits, _glStageHits, memory_order_relaxed);
            atomic_fetch_add_explicit(&N48DO.stageClean, _glStageClean, memory_order_relaxed);
        }
        if (_glPackedDraws) {
            atomic_fetch_add_explicit(&N48DO.packedDraws, _glPackedDraws, memory_order_relaxed);
            atomic_fetch_add_explicit(&N48DO.packedSlots, _glPackedSlots, memory_order_relaxed);
        }
        atomic_fetch_add(&N48DO.pipesSkipped, _dc.pipesSkipped); atomic_fetch_add(&N48DO.pipesBound, _dc.pipesBound); atomic_fetch_add(&N48DO.pcHits, _dc.pcHits);
    }
    if (_inPass) { [self n48EndPass]; }
    if (n48dl_on()) { char a[600] = "", l[64] = ""; for (uint32_t k = 0; k < _na + _nd && k < 9; k++) { n48dl_tex(a, sizeof a, k < _na ? 'A' : 'D', (int)k, _tex[k]); snprintf(l + strlen(l), sizeof l - strlen(l), " %u/%u", (unsigned)_ads[k].loadOp, (unsigned)_ads[k].storeOp); }
        n48dl_put("E %05lx %ux%u%s load/store%s\n", (unsigned long)(((uintptr_t)self >> 4) & 0xfffff), _w, _h, a, l); }
    n48dl_poll();
    [self n48ResolveAll];   // bundle 10: multisample resolve, outside the pass
    n48_full_barrier([_cb vk]);
    [_cb n48MarkHeadBarrier];
    // Probe keyword "zpass" (in place of a fragment prefix): the depth attachment of every depth-only pass (a shadow map) when it ends
    if (n48pb_on() && !strcmp(n48pb_fs, "zpass") && !_na && _nd && _tex[0] && ![_cb n48Error])
        n48pb_depthdump(_cb, _tex[0], 99, [NSString stringWithFormat:@"Z:%s|%s:draws=%u", _pso ? [_pso n48fdFrag] : "-", _pso ? [_pso n48VName] : "-", (unsigned)_dc.draws]);
    if (n48fd_on() && ![_cb n48Error]) {   // Metal 146 / 148 (no-op unless the flag file exists)
        NSString *lb = [NSString stringWithFormat:@"R:%s|%s:draws=%u", _pso ? [_pso n48fdFrag] : "-", _pso ? [_pso n48VName] : "-", (unsigned)_dc.draws];   // Fragment | vertex function names of the LAST pipeline
        for (uint32_t i = 0; i < _na && i < 8; i++) n48fd_dump(_cb, _tex[i], _fdLvl[i], _fdSlc[i], 'a', (int)i, lb);
        for (int i = 0; i < 128; i++) { N48Texture *ft = _sf.tex[i]; if (!ft) continue; BOOL att = NO; for (uint32_t k = 0; k < _na && k < 9; k++) att |= (_tex[k] == ft);
            if (!att) n48fd_dump(_cb, ft, 0, 0, 'f', i, lb); }
    }
    if (_ptq) {
        NSString *label = [NSString stringWithFormat:@"R:%s|%s:draws=%u:%ux%u", _pso ? [_pso n48fdFrag] : "-", _pso ? [_pso n48VName] : "-", (unsigned)_dc.draws, _w, _h];
        if (_gl92Live) label = [label stringByAppendingFormat:@":vb=%llu/%llu/%llu:ib=%llu/%llu/%llu",
                                _ptVB[1], _ptVB[2], _ptVB[0], _ptIB[1], _ptIB[2], _ptIB[0]];
        n48pt_end(_cb, _ptq - 1u, label);
    }
    n48ctr_end(self,_cb); // M77 descriptor end samples, outside render pass
    N48LOGR("N48RenderEncoder endEncoding (render pass ended)");
    [super endEncoding];
}
@end

// ---------------------------------------------------------------------------------------------------------------
// N48ComputeEncoder (11e R2)
// ---------------------------------------------------------------------------------------------------------------
// ---- Metal 163 (21 Nov 2026): [[stage_in]] of a compute kernel ----
// A kernel may take per-thread inputs through a MTLStageInputOutputDescriptor on its pipeline descriptor (attribute -> buffer index, offset,
// format; layout -> stride, step function) and -setStageInRegion: (which elements the dispatch reads). The translator lowers every such
// attribute to a storage buffer of 16-byte elements at the binding of the attribute's index, read at the thread's x position; the bundle
// ignored the descriptor and the region and bound whatever sat in the encoder's buffer slot of that number. Rise of the Tomb Raider runs
// its vertex + geometry stages as kernels this way (vertex_main_... reads two stage-in attributes, geometry_main_... emit the triangles a
// "postgs" draw then rasterises): the kernels read the wrong vertices and the draws now and then covered the picture with one huge
// triangle (frame dumps of the Geothermal Valley: G-buffer, shadow mask and lighting of such a frame are different pictures).
// Now each attribute is bound as the kernel expects it: straight from the application's buffer when the layout already is 16-byte float4 /
// int4 / uint4 elements stepped by the thread's x position (offset = layout + attribute offset + region origin * 16), else through a
// converted copy made on the CPU from the buffer's contents (any stride, the vertex formats below, the indexed step function through the
// index buffer). Not handled (left as before, said once): the y / constant step functions, a source buffer without CPU contents.
const void *kN48SinKey = &kN48SinKey;
// The descriptor's linked functions stay with the pipeline for the threadgroup specialisation (n48_m4tg104.inc).
// MPS / MPSGraph link their prefix / postfix hooks as privateFunctions into every NDArray kernel; the specialisation only saw the bare
// entry (n48tg195_keep records a one-function descriptor), the translator refused it ("unsupported Metal visible function reference") and
// the dispatch ran without its threadgroup memory: softmax, mean, normalization and several convolutions wrote zeros (lol-test/mlops),
// Geekbench 7 Background Blur / Face Tracking / Super Resolution failed validation. Kill file /private/tmp/n48m-notg209 (read once).
const void *kN48TG209LinksKey = &kN48TG209LinksKey;
BOOL n48tg209_off(void) { static int v = -1; if (v < 0) v = access("/private/tmp/n48m-notg209", F_OK) == 0 ? 1 : 0; return v == 1; }
id n48sin_keep(id pso, MTLComputePipelineDescriptor *d) {
    MTLStageInputOutputDescriptor *sd = d.stageInputDescriptor;
    if (pso && sd) objc_setAssociatedObject(pso, kN48SinKey, [sd copy], OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    MTLLinkedFunctions *lf = d.linkedFunctions;
    if (pso && lf && !n48tg209_off() && (lf.functions.count || lf.privateFunctions.count || lf.groups.count || lf.binaryFunctions.count))
        objc_setAssociatedObject(pso, kN48TG209LinksKey, [lf copy], OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    return pso;
}
// One element of `fmt` at p -> four 32-bit words for a shader attribute of kind 'f' / 'u' / 'i'. Missing components are 0, 0, 0, 1. NO = a format this does not know.
BOOL n48sin_decode(MTLAttributeFormat fmt, const uint8_t *p, char kind, uint32_t out[4]) {
    double v[4] = { 0, 0, 0, 1 }; int n = 0, norm = 0, sz = 0, sgn = 0, flt = 0;
    switch (fmt) {
    case MTLAttributeFormatFloat: n = 1; sz = 4; flt = 1; break; case MTLAttributeFormatFloat2: n = 2; sz = 4; flt = 1; break;
    case MTLAttributeFormatFloat3: n = 3; sz = 4; flt = 1; break; case MTLAttributeFormatFloat4: n = 4; sz = 4; flt = 1; break;
    case MTLAttributeFormatHalf: n = 1; sz = 2; flt = 1; break; case MTLAttributeFormatHalf2: n = 2; sz = 2; flt = 1; break;
    case MTLAttributeFormatHalf3: n = 3; sz = 2; flt = 1; break; case MTLAttributeFormatHalf4: n = 4; sz = 2; flt = 1; break;
    case MTLAttributeFormatUChar: n = 1; sz = 1; break; case MTLAttributeFormatUChar2: n = 2; sz = 1; break; case MTLAttributeFormatUChar3: n = 3; sz = 1; break; case MTLAttributeFormatUChar4: n = 4; sz = 1; break;
    case MTLAttributeFormatChar: n = 1; sz = 1; sgn = 1; break; case MTLAttributeFormatChar2: n = 2; sz = 1; sgn = 1; break; case MTLAttributeFormatChar3: n = 3; sz = 1; sgn = 1; break; case MTLAttributeFormatChar4: n = 4; sz = 1; sgn = 1; break;
    case MTLAttributeFormatUCharNormalized: n = 1; sz = 1; norm = 1; break; case MTLAttributeFormatUChar2Normalized: n = 2; sz = 1; norm = 1; break;
    case MTLAttributeFormatUChar3Normalized: n = 3; sz = 1; norm = 1; break; case MTLAttributeFormatUChar4Normalized: n = 4; sz = 1; norm = 1; break;
    case MTLAttributeFormatCharNormalized: n = 1; sz = 1; norm = 1; sgn = 1; break; case MTLAttributeFormatChar2Normalized: n = 2; sz = 1; norm = 1; sgn = 1; break;
    case MTLAttributeFormatChar3Normalized: n = 3; sz = 1; norm = 1; sgn = 1; break; case MTLAttributeFormatChar4Normalized: n = 4; sz = 1; norm = 1; sgn = 1; break;
    case MTLAttributeFormatUShort: n = 1; sz = 2; break; case MTLAttributeFormatUShort2: n = 2; sz = 2; break; case MTLAttributeFormatUShort3: n = 3; sz = 2; break; case MTLAttributeFormatUShort4: n = 4; sz = 2; break;
    case MTLAttributeFormatShort: n = 1; sz = 2; sgn = 1; break; case MTLAttributeFormatShort2: n = 2; sz = 2; sgn = 1; break; case MTLAttributeFormatShort3: n = 3; sz = 2; sgn = 1; break; case MTLAttributeFormatShort4: n = 4; sz = 2; sgn = 1; break;
    case MTLAttributeFormatUShortNormalized: n = 1; sz = 2; norm = 1; break; case MTLAttributeFormatUShort2Normalized: n = 2; sz = 2; norm = 1; break;
    case MTLAttributeFormatUShort3Normalized: n = 3; sz = 2; norm = 1; break; case MTLAttributeFormatUShort4Normalized: n = 4; sz = 2; norm = 1; break;
    case MTLAttributeFormatShortNormalized: n = 1; sz = 2; norm = 1; sgn = 1; break; case MTLAttributeFormatShort2Normalized: n = 2; sz = 2; norm = 1; sgn = 1; break;
    case MTLAttributeFormatShort3Normalized: n = 3; sz = 2; norm = 1; sgn = 1; break; case MTLAttributeFormatShort4Normalized: n = 4; sz = 2; norm = 1; sgn = 1; break;
    case MTLAttributeFormatUInt: n = 1; sz = 4; break; case MTLAttributeFormatUInt2: n = 2; sz = 4; break; case MTLAttributeFormatUInt3: n = 3; sz = 4; break; case MTLAttributeFormatUInt4: n = 4; sz = 4; break;
    case MTLAttributeFormatInt: n = 1; sz = 4; sgn = 1; break; case MTLAttributeFormatInt2: n = 2; sz = 4; sgn = 1; break; case MTLAttributeFormatInt3: n = 3; sz = 4; sgn = 1; break; case MTLAttributeFormatInt4: n = 4; sz = 4; sgn = 1; break;
    case MTLAttributeFormatUChar4Normalized_BGRA: { v[0] = p[2] / 255.0; v[1] = p[1] / 255.0; v[2] = p[0] / 255.0; v[3] = p[3] / 255.0; n = -1; break; }
    default: return NO;
    }
    for (int i = 0; i < n; i++) {
        const uint8_t *q = p + i * sz;
        if (flt) { if (sz == 4) { float f; memcpy(&f, q, 4); v[i] = f; } else { uint16_t h; memcpy(&h, q, 2); v[i] = n48fd_half(h); } }
        else if (sz == 1) v[i] = sgn ? (norm ? fmax((double)(int8_t)q[0] / 127.0, -1.0) : (double)(int8_t)q[0]) : (norm ? q[0] / 255.0 : (double)q[0]);
        else if (sz == 2) { uint16_t h; memcpy(&h, q, 2); v[i] = sgn ? (norm ? fmax((double)(int16_t)h / 32767.0, -1.0) : (double)(int16_t)h) : (norm ? h / 65535.0 : (double)h); }
        else { uint32_t u; memcpy(&u, q, 4); v[i] = sgn ? (double)(int32_t)u : (double)u; }
    }
    for (int i = 0; i < 4; i++) {
        if (kind == 'f') { const float f = (float)v[i]; memcpy(&out[i], &f, 4); }
        else if (kind == 'i') { const int32_t x = (int32_t)v[i]; memcpy(&out[i], &x, 4); }
        else out[i] = (uint32_t)(v[i] < 0 ? 0 : v[i]);
    }
    return YES;
}
uint32_t n48sin_fmt_bytes(MTLAttributeFormat fmt) {   // the bytes one element of fmt occupies (0 = unknown)
    switch (fmt) {
    case MTLAttributeFormatUChar: case MTLAttributeFormatChar: case MTLAttributeFormatUCharNormalized: case MTLAttributeFormatCharNormalized: return 1;
    case MTLAttributeFormatUChar2: case MTLAttributeFormatChar2: case MTLAttributeFormatUChar2Normalized: case MTLAttributeFormatChar2Normalized: case MTLAttributeFormatUShort: case MTLAttributeFormatShort:
    case MTLAttributeFormatUShortNormalized: case MTLAttributeFormatShortNormalized: case MTLAttributeFormatHalf: return 2;
    case MTLAttributeFormatUChar3: case MTLAttributeFormatChar3: case MTLAttributeFormatUChar3Normalized: case MTLAttributeFormatChar3Normalized: return 3;
    case MTLAttributeFormatUChar4: case MTLAttributeFormatChar4: case MTLAttributeFormatUChar4Normalized: case MTLAttributeFormatChar4Normalized: case MTLAttributeFormatUChar4Normalized_BGRA:
    case MTLAttributeFormatUShort2: case MTLAttributeFormatShort2: case MTLAttributeFormatUShort2Normalized: case MTLAttributeFormatShort2Normalized: case MTLAttributeFormatHalf2:
    case MTLAttributeFormatFloat: case MTLAttributeFormatUInt: case MTLAttributeFormatInt: return 4;
    case MTLAttributeFormatUShort3: case MTLAttributeFormatShort3: case MTLAttributeFormatUShort3Normalized: case MTLAttributeFormatShort3Normalized: case MTLAttributeFormatHalf3: return 6;
    case MTLAttributeFormatUShort4: case MTLAttributeFormatShort4: case MTLAttributeFormatUShort4Normalized: case MTLAttributeFormatShort4Normalized: case MTLAttributeFormatHalf4:
    case MTLAttributeFormatFloat2: case MTLAttributeFormatUInt2: case MTLAttributeFormatInt2: return 8;
    case MTLAttributeFormatFloat3: case MTLAttributeFormatUInt3: case MTLAttributeFormatInt3: return 12;
    case MTLAttributeFormatFloat4: case MTLAttributeFormatUInt4: case MTLAttributeFormatInt4: return 16;
    default: return 0;
    }
}
// OpenCL on Metal. Apple's OpenCL (AppleMetalOpenGLRenderer, "GLD") makes its compute pipelines with
// -setOpenCLModeEnabled:YES and, when the vendor compiler returns no linker-script plist (pluginReturnData nil, as here), binds
// GLDQueueRec::executeKernel's way: buffer 0 = 16 bytes of global offset / work_dim, 1 = printf buffer, 2 = image-type buffer, then
// every __global/__constant pointer and by-value argument at 3, 4, ... in argument order (by-values with setBytes); __local, images
// and samplers at 0, 1, ... of their own kind. Our translations keep the AIR location indices, which are those ordinals without the
// +3, so while an OpenCL-mode pipeline is bound the compute encoder moves buffer indices down by 3 and drops 0-2 (no kernel of ours
// reads them). GLDKernelRec::initWithConfig reads reflection.arguments[1] and [2] (printf, image types): placeholders, inactive.
// Kill file /private/tmp/n48m-nocl219 (latched per process).
const char n48cl219_key = 0;
void n48cl222_mark_seen(void) {
    if (n48_is_ws() || atomic_exchange(&n48cl222_seen, 1)) return;
    N48LOG("Metal 222: this process uses OpenCL: unbatched submission + fence polling (/private/tmp/n48m-nocl221 off), big recycling (/private/tmp/n48m-nobigpool off)");
    if (N48P.on && access("/private/tmp/n48m-nobigpool", F_OK) != 0) {
        pthread_mutex_lock(&N48P.mu);
        if (N48P.p.recMax < (256ULL << 20)) { N48P.p.recMax = 256ULL << 20; N48P.p.recCap = 3ULL << 30; N48P.p.deferMax = 3ULL << 30; }
        pthread_mutex_unlock(&N48P.mu);
    }
}
BOOL n48cl219_on(void) {
    static int v = -1;
    if (v < 0) { struct stat sb; v = stat("/private/tmp/n48m-nocl219", &sb) != 0; N48_ONCE("Metal 219 OpenCL binding model: %s", v ? "ON" : "off (kill file)"); }
    return v != 0;
}
BOOL n48cl219_mode(MTLComputePipelineDescriptor *d) {
    SEL s = sel_registerName("openCLModeEnabled");
    return n48cl219_on() && [d respondsToSelector:s] && ((BOOL (*)(id, SEL))objc_msgSend)(d, s);
}
